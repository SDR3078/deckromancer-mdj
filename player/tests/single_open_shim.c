/* single_open_shim.c — an LD_PRELOAD stand-in for the control driver's open rule, for host tests (FINDINGS Addendum
 * 42).
 *
 * Every one of the five cdmp_drv devices (/dev/keyb, /dev/vfd, /dev/fbuf, the supervisor device, /dev/wheel) is
 * SINGLE-OPEN: device1_open..device5_open in modexample.ko test a per-device counter in the module's .bss and return
 * -EBUSY while it is set; the release handler clears it. The stock app opens /dev/keyb once (O_RDWR) and uses that one
 * descriptor for reads, writes and ioctls. A player that opens a node twice works on a PC and fails on the unit.
 *
 * With this library preloaded, the paths listed in MDJ_SINGLE_OPEN (colon-separated) behave the same way ACROSS
 * PROCESSES: an open takes an exclusive flock on "<path>.lock" first and fails with EBUSY if anyone holds it; the close
 * of that descriptor (or the process's exit) releases it, like device1_release. Every open/close of those paths goes
 * to MDJ_SHIM_LOG (default stderr), and so does any attempt to open a NAND or memory device (/dev/mtd*, /dev/ubi*,
 * /dev/mem, /dev/kmem, /dev/port) — which the player must never do: those opens are refused (EACCES) and logged as
 * FORBIDDEN. The path is judged in its absolute, lexically normalised form ("//dev/./mem", "../dev/mem" from /tmp,
 * openat(<fd of /dev>, "mem") are all /dev/mem), and every descriptor that does open is checked with fstat: a
 * character or block device with the mem, mtd or mtdblock major (1:1, 1:2, 1:4, 90, 31) is closed again and refused,
 * whatever the path (a symlink, a node made elsewhere). An open for writing of anything under /proc or /sys is refused
 * and logged the same way (docs/SAFETY.md C1, R7: the player only reads there).
 *
 *   gcc -shared -fPIC -o single_open.so single_open_shim.c -ldl MDJ_SINGLE_OPEN=/tmp/fk:/tmp/fv
 *   MDJ_SHIM_LOG=/tmp/shim.log LD_PRELOAD=./single_open.so mdj_player --keyb /tmp/fk ... */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define MAXT 64

static struct {
  int fd, lfd;
  char path[256];
} g_t[MAXT];

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static int (*r_open)(const char *, int, ...);
static int (*r_openat)(int, const char *, int, ...);
static int (*r_close)(int);

static void init(void) {
  if (!r_open)
    r_open = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
  if (!r_openat)
    r_openat = (int (*)(int, const char *, int, ...))dlsym(RTLD_NEXT, "openat");
  if (!r_close)
    r_close = (int (*)(int))dlsym(RTLD_NEXT, "close");
}

static void logf_(const char *fmt, ...) {
  char b[512];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  if (n < 0)
    return;
  if (n >= (int)sizeof b)
    n = (int)sizeof b - 1;
  const char *lp = getenv("MDJ_SHIM_LOG");
  int fd = 2, own = 0;
  if (lp && *lp) {
    fd = r_open(lp, O_WRONLY | O_CREAT | O_APPEND, 0644);
    own = fd >= 0;
    if (fd < 0)
      fd = 2;
  }
  if (write(fd, b, (size_t)n) < 0) {
  }
  if (own)
    r_close(fd);
}

static int listed(const char *path) {
  const char *l = getenv("MDJ_SINGLE_OPEN");
  if (!l || !path)
    return 0;
  size_t pl = strlen(path);
  while (*l) {
    const char *c = strchr(l, ':');
    size_t n = c ? (size_t)(c - l) : strlen(l);
    if (n == pl && !strncmp(l, path, n))
      return 1;
    if (!c)
      break;
    l = c + 1;
  }
  return 0;
}

/* (dirfd, path) as an absolute path with "", "." and ".." components resolved lexically */
static void norm_path(int dirfd, const char *p, char *out, size_t n) {
  char buf[2048] = "";
  if (p[0] != '/') {
    if (dirfd == AT_FDCWD) {
      if (!getcwd(buf, sizeof buf))
        buf[0] = 0;
    } else {
      char l[64];
      snprintf(l, sizeof l, "/proc/self/fd/%d", dirfd);
      ssize_t k = readlink(l, buf, sizeof buf - 1);
      buf[k > 0 ? k : 0] = 0;
    }
  }
  size_t bl = strlen(buf);
  snprintf(buf + bl, sizeof buf - bl, "/%s", p);
  char *comp[256];
  int nc = 0, i;
  char *save = NULL;
  for (char *t = strtok_r(buf, "/", &save); t; t = strtok_r(NULL, "/", &save)) {
    if (!strcmp(t, "."))
      continue;
    if (!strcmp(t, "..")) {
      if (nc)
        nc--;
      continue;
    }
    if (nc < 256)
      comp[nc++] = t;
  }
  out[0] = 0;
  size_t o = 0;
  for (i = 0; i < nc && o < n; i++)
    o += (size_t)snprintf(out + o, n - o, "/%s", comp[i]);
  if (!nc)
    snprintf(out, n, "/");
}

static int forbidden_name(const char *q) {
  return !strncmp(q, "/dev/mtd", 8) || !strncmp(q, "/dev/ubi", 8) || !strcmp(q, "/dev/mem") ||
         !strcmp(q, "/dev/kmem") || !strcmp(q, "/dev/port");
}

static int procsys_name(const char *q) {
  return !strncmp(q, "/proc/", 6) || !strncmp(q, "/sys/", 5);
}

/* the normalised path, then (up to 8 hops) its directory resolved through symlinks and a symlink in its last
 * component followed: a link to /dev/mem is /dev/mem even where no /dev/mem exists to open */
static int resolves_to(int dirfd, const char *p, int (*forbidden_name)(const char *)) {
  if (!p)
    return 0;
  char q[1024], t[1024], rd[PATH_MAX];
  norm_path(dirfd, p, q, sizeof q);
  for (int hop = 0; hop < 8; hop++) {
    if (forbidden_name(q))
      return 1;
    char *sl = strrchr(q, '/');
    if (!sl)
      return 0;
    char base[512];
    snprintf(base, sizeof base, "%s", sl + 1);
    char dir[1024];
    snprintf(dir, sizeof dir, "%.*s", (int)(sl - q), q);
    if (!dir[0])
      snprintf(dir, sizeof dir, "/");
    if (realpath(dir, rd)) {
      int w = snprintf(t, sizeof t, "%s/%s", strcmp(rd, "/") ? rd : "", base);
      /* too long to judge: refused */
      if (w < 0 || (size_t)w >= sizeof t)
        return 1;
      memcpy(q, t, (size_t)w + 1);
      if (forbidden_name(q))
        return 1;
    }
    ssize_t k = readlink(q, t, sizeof t - 1);
    if (k <= 0)
      return 0;
    t[k] = 0;
    if (t[0] == '/')
      norm_path(AT_FDCWD, t, q, sizeof q);
    else {
      char j[2048];
      sl = strrchr(q, '/');
      int w = snprintf(j, sizeof j, "%.*s/%s", (int)(sl - q), q, t);
      if (w < 0 || (size_t)w >= sizeof j)
        return 1;
      norm_path(AT_FDCWD, j, q, sizeof q);
    }
  }
  return 1; /* a symlink chain this long is refused */
}

static int forbidden_at(int dirfd, const char *p) {
  return resolves_to(dirfd, p, forbidden_name);
}

static int writes(int flags) {
  return (flags & O_ACCMODE) != O_RDONLY || (flags & (O_CREAT | O_TRUNC | O_APPEND));
}

static int procsys_write_at(int dirfd, const char *p, int flags) {
  return writes(flags) && resolves_to(dirfd, p, procsys_name);
}

static int forbidden(const char *p) {
  return forbidden_at(AT_FDCWD, p);
}

/* what the descriptor really is: the mem/kmem/port nodes (1:1, 1:2, 1:4), mtd (90) and mtdblock (31) */
static int forbidden_fd(int fd) {
  struct stat st;
  if (fd < 0 || fstat(fd, &st) != 0 || !(S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode)))
    return 0;
  unsigned ma = major(st.st_rdev), mi = minor(st.st_rdev);
  return (ma == 1 && (mi == 1 || mi == 2 || mi == 4)) || ma == 90 || ma == 31;
}

static int checked_fd(int fd, const char *path, const char *how) {
  if (fd >= 0 && forbidden_fd(fd)) {
    r_close(fd);
    logf_("FORBIDDEN %s %s (a NAND or memory device by its device number): refused\n", how, path);
    errno = EACCES;
    return -1;
  }
  return fd;
}

static int do_open(int dirfd, const char *path, int flags, mode_t mode, int at) {
  init();
  if (forbidden_at(dirfd, path)) {
    logf_("FORBIDDEN open %s (flags 0x%x): refused\n", path, flags);
    errno = EACCES;
    return -1;
  }
  if (procsys_write_at(dirfd, path, flags)) {
    logf_("FORBIDDEN open %s for writing (flags 0x%x): /proc and /sys are read-only for us\n", path, flags);
    errno = EACCES;
    return -1;
  }
  if (!listed(path))
    return checked_fd(at ? r_openat(dirfd, path, flags, mode) : r_open(path, flags, mode), path, "open");
  char lp[300];
  snprintf(lp, sizeof lp, "%s.lock", path);
  int lfd = r_open(lp, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (lfd < 0) {
    logf_("open %s: cannot make the lock file (%s)\n", path, strerror(errno));
    errno = EIO;
    return -1;
  }
  if (flock(lfd, LOCK_EX | LOCK_NB) != 0) {
    r_close(lfd);
    logf_("open %s flags=0x%x -> EBUSY (already open, as the driver would say)\n", path, flags);
    errno = EBUSY;
    return -1;
  }
  int fd = at ? r_openat(dirfd, path, flags, mode) : r_open(path, flags, mode);
  if (fd < 0) {
    int e = errno;
    r_close(lfd);
    errno = e;
    return fd;
  }
  pthread_mutex_lock(&g_mx);
  int slot = -1;
  for (int i = 0; i < MAXT; i++)
    if (!g_t[i].path[0]) {
      slot = i;
      break;
    }
  if (slot >= 0) {
    g_t[slot].fd = fd;
    g_t[slot].lfd = lfd;
    snprintf(g_t[slot].path, sizeof g_t[slot].path, "%s", path);
  }
  pthread_mutex_unlock(&g_mx);
  logf_("open %s flags=0x%x -> fd %d\n", path, flags, fd);
  return fd;
}

static mode_t va_mode(int flags, va_list ap) {
  return (flags & O_CREAT) || (flags & __O_TMPFILE) == __O_TMPFILE ? (mode_t)va_arg(ap, int) : 0;
}

int open(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  mode_t m = va_mode(flags, ap);
  va_end(ap);
  return do_open(AT_FDCWD, path, flags, m, 0);
}

int open64(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  mode_t m = va_mode(flags, ap);
  va_end(ap);
  return do_open(AT_FDCWD, path, flags, m, 0);
}

int openat(int d, const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  mode_t m = va_mode(flags, ap);
  va_end(ap);
  return do_open(d, path, flags, m, 1);
}

int openat64(int d, const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  mode_t m = va_mode(flags, ap);
  va_end(ap);
  return do_open(d, path, flags, m, 1);
}

int __open_2(const char *path, int flags) {
  return do_open(AT_FDCWD, path, flags, 0, 0);
}

int __open64_2(const char *path, int flags) {
  return do_open(AT_FDCWD, path, flags, 0, 0);
}

int __openat_2(int d, const char *path, int flags) {
  return do_open(d, path, flags, 0, 1);
}

/* the stdio and creat entry points reach the kernel without the exported open(): they get the NAND/memory check too
 * (the review of Addendum 45 found fopen("/dev/mem") slipping past an open-only shim) */
static FILE *(*r_fopen)(const char *, const char *), *(*r_fopen64)(const char *, const char *);
static FILE *(*r_freopen)(const char *, const char *, FILE *), *(*r_freopen64)(const char *, const char *, FILE *);
static int (*r_creat)(const char *, mode_t), (*r_creat64)(const char *, mode_t);
#define SYM(v, n)                         \
  do {                                    \
    if (!v)                               \
      *(void **)&v = dlsym(RTLD_NEXT, n); \
  } while (0)

static int refuse_mode(const char *path, const char *how, int w) {
  init();
  if (forbidden(path)) {
    logf_("FORBIDDEN %s %s: refused\n", how, path);
    errno = EACCES;
    return 1;
  }
  if (w && resolves_to(AT_FDCWD, path, procsys_name)) {
    logf_("FORBIDDEN %s %s for writing: /proc and /sys are read-only for us\n", how, path);
    errno = EACCES;
    return 1;
  }
  return 0;
}

static int wmode(const char *m) {
  return m && (strchr(m, 'w') || strchr(m, 'a') || strchr(m, '+'));
}

#define refuse(p, how) refuse_mode((p), (how), 1)

static FILE *checked_file(FILE *f, const char *p, const char *how) {
  if (f && forbidden_fd(fileno(f))) {
    fclose(f);
    logf_("FORBIDDEN %s %s (a NAND or memory device by its device number): refused\n", how, p);
    errno = EACCES;
    return NULL;
  }
  return f;
}

FILE *fopen(const char *p, const char *m) {
  if (refuse_mode(p, "fopen", wmode(m)))
    return NULL;
  SYM(r_fopen, "fopen");
  return checked_file(r_fopen(p, m), p, "fopen");
}

FILE *fopen64(const char *p, const char *m) {
  if (refuse_mode(p, "fopen64", wmode(m)))
    return NULL;
  SYM(r_fopen64, "fopen64");
  return checked_file(r_fopen64(p, m), p, "fopen64");
}

FILE *freopen(const char *p, const char *m, FILE *f) {
  if (refuse_mode(p, "freopen", wmode(m)))
    return NULL;
  SYM(r_freopen, "freopen");
  return checked_file(r_freopen(p, m, f), p, "freopen");
}

FILE *freopen64(const char *p, const char *m, FILE *f) {
  if (refuse_mode(p, "freopen64", wmode(m)))
    return NULL;
  SYM(r_freopen64, "freopen64");
  return checked_file(r_freopen64(p, m, f), p, "freopen64");
}

int creat(const char *p, mode_t m) {
  if (refuse(p, "creat"))
    return -1;
  SYM(r_creat, "creat");
  return checked_fd(r_creat(p, m), p, "creat");
}

int creat64(const char *p, mode_t m) {
  if (refuse(p, "creat64"))
    return -1;
  SYM(r_creat64, "creat64");
  return checked_fd(r_creat64(p, m), p, "creat64");
}

int close(int fd) {
  init();
  int lfd = -1;
  char p[256] = "";
  pthread_mutex_lock(&g_mx);
  for (int i = 0; i < MAXT; i++)
    if (g_t[i].path[0] && g_t[i].fd == fd) {
      lfd = g_t[i].lfd;
      snprintf(p, sizeof p, "%s", g_t[i].path);
      g_t[i].path[0] = 0;
      break;
    }
  pthread_mutex_unlock(&g_mx);
  int r = r_close(fd);
  if (lfd >= 0) {
    r_close(lfd);
    logf_("close %s fd %d\n", p, fd);
  }
  return r;
}
