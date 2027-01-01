/* devstart_shim.c — an LD_PRELOAD stand-in for the unit's devices, for tests/devstart_test.py (Addendum 58 review F9,
 * F29, F30, G4). A PC has no /dev/keyb, no panel and no stick. This library puts regular files in their places for the
 * player's real device path, and logs, in order, what the player does to them:
 *   MDJ_FAKE_KEYB=FILE   the control device: each ioctl on it is logged and answered (unit type 0x01, or
 *                        MDJ_SHIM_UNIT's; 0 for the four audio ioctls); the 14-byte LED records go into the file
 *   MDJ_FAKE_FB=FILE     fb0, a file of 0x3fc00 bytes: the stock fbdev's 480x272 on one page; FBIOPAN_DISPLAY is
 *                        logged, and so is FBIO_WAITFORVSYNC (0x40044620, test player 5), answered as the stock
 *                        kernel's mxsfb_ioctl does on a panel whose VSYNC edge comes every MDJ_SHIM_VSYNC_US (default
 *                        19116, the boot stream's 52.3 Hz) on the monotonic clock: the first wait ends at once (the
 *                        status latched since boot), each later one at the next edge, answering the ticks left (1-10);
 *                        MDJ_SHIM_VSYNC=timeout: every wait ends after 0.1 s with ETIMEDOUT. Each is logged with the
 *                        word its argument points at and the time (t=)
 *   MDJ_SHIM_TTY0=PATH   tty0 (the test's pty slave): its opens and writes are logged
 *   MDJ_SHIM_WATCH=P:P   more paths whose opens, writes and ioctls are logged (the memory devices of G4's run); an
 *                        fopen of one is logged too (glibc's fopen opens below the open() this library replaces)
 *   MDJ_SHIM_CRASH=TEXT  an open or fopen of a path containing TEXT is logged, then crashes (a store to a PROT_NONE
 *                        page): a parser crash on the stick, after a takeover
 *   MDJ_SHIM_STICKDEV=P  a block node that exists only here (stat: block 8:17) and that mounts anywhere (the mount is
 *                        logged, nothing is mounted). Every other mount, and every umount, is logged and not done: the
 *                        host's own disks are never touched
 *   MDJ_FAKE_FBUF=FILE   the panel driver's node (FINDINGS Addendum 74): an open of the player's fixed path /dev/fbuf
 *                        gets FILE instead (0x40000 bytes: fb1); fstat says char 252:0 (or
 *                        MDJ_SHIM_FBUF_RDEV=MAJ:MIN's), and fb0 char 29:0; each ioctl, mmap and munmap on it is logged
 *                        with the monotonic time in microseconds (t=), and answered as the driver does (the flip, any
 *                        other ioctl: 0; the mapping: FILE's pages)
 *   MDJ_SHIM_LOG=FILE    the log (appended), one line per event
 *   gcc -shared -fPIC -o devstart_shim.so devstart_shim.c -ldl */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <linux/fb.h>

enum { K_NONE, K_KEYB, K_FB, K_TTY0, K_WATCH, K_FBUF };

static const char *const kname[] = {"", "keyb", "fb", "tty0", "watched", "fbuf"};
static unsigned char g_kind[1024];
static char g_path[1024][64];
static int (*r_open)(const char *, int, ...), (*r_close)(int), (*r_ioctl)(int, unsigned long, ...);
static ssize_t (*r_write)(int, const void *, size_t);
static FILE *(*r_fopen)(const char *, const char *);
static int (*r_stat)(const char *, struct stat *);

static void init(void) {
  if (!r_open)
    r_open = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
  if (!r_close)
    r_close = (int (*)(int))dlsym(RTLD_NEXT, "close");
  if (!r_ioctl)
    r_ioctl = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
  if (!r_write)
    r_write = (ssize_t (*)(int, const void *, size_t))dlsym(RTLD_NEXT, "write");
  if (!r_fopen)
    r_fopen = (FILE * (*)(const char *, const char *)) dlsym(RTLD_NEXT, "fopen");
  if (!r_stat)
    r_stat = (int (*)(const char *, struct stat *))dlsym(RTLD_NEXT, "stat");
}

static void logf_(const char *fmt, ...) {
  init();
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
  if (!lp || !*lp)
    return;
  int fd = r_open(lp, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0)
    return;
  if (r_write(fd, b, (size_t)n) < 0) {
  }
  r_close(fd);
}

static int is(const char *env, const char *path) {
  const char *e = getenv(env);
  return e && *e && path && !strcmp(e, path);
}

static int watched(const char *path) {
  const char *l = getenv("MDJ_SHIM_WATCH");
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

static void crash_check(const char *how, const char *path) {
  const char *c = getenv("MDJ_SHIM_CRASH");
  if (!c || !*c || !path || !strstr(path, c))
    return;
  logf_("crash at %s %s\n", how, path);
  volatile int *p = (volatile int *)mmap(0, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  /* a real fault: SIGSEGV */
  if (p != (volatile int *)MAP_FAILED)
    *p = 1;
  abort();
}

static int track(int fd, const char *path, int flags) {
  if (fd < 0 || fd >= 1024)
    return fd;
  int k = is("MDJ_FAKE_KEYB", path)   ? K_KEYB
          : is("MDJ_FAKE_FB", path)   ? K_FB
          : is("MDJ_SHIM_TTY0", path) ? K_TTY0
          : watched(path)             ? K_WATCH
                                      : K_NONE;
  g_kind[fd] = (unsigned char)k;
  snprintf(g_path[fd], sizeof g_path[fd], "%s", path);
  if (k)
    logf_("open %s %s flags=0x%x -> fd %d\n", kname[k], path, flags, fd);
  return fd;
}

static long long now_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* FBIO_WAITFORVSYNC on fb0 (test player 5): the edges every MDJ_SHIM_VSYNC_US on the monotonic clock; the first wait at
 * once */
static int g_vsync_waits;

static int fb_vsync(void *arg) {
  long long t0 = now_us();
  const char *m = getenv("MDJ_SHIM_VSYNC"), *p = getenv("MDJ_SHIM_VSYNC_US");
  long long per = p && *p ? atoll(p) : 19116;
  if (per < 1000)
    per = 1000;
  if (!arg) {
    logf_("ioctl fb vsync arg=NULL t=%lld\n", t0);
    errno = EINVAL;
    return -1;
  }
  unsigned w = *(const unsigned *)arg;
  g_vsync_waits++;
  if (m && !strcmp(m, "timeout")) {
    usleep(100000);
    logf_("ioctl fb vsync arg=%u t=%lld timed out\n", w, now_us());
    errno = ETIMEDOUT;
    return -1;
  }
  if (g_vsync_waits > 1) {
    long long next = (t0 / per + 1) * per;
    struct timespec ts = {(time_t)(next / 1000000), (long)(next % 1000000) * 1000};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, 0) == EINTR) {
    }
  }
  long long t1 = now_us();
  int left = 10 - (int)((t1 - t0) / 10000);
  logf_("ioctl fb vsync arg=%u t=%lld\n", w, t1);
  return left < 1 ? 1 : left;
}

static int do_open(const char *path, int flags, mode_t mode) {
  init();
  crash_check("open", path);
  const char *fb1 = getenv("MDJ_FAKE_FBUF");
  if (fb1 && *fb1 && path && !strcmp(path, "/dev/fbuf")) { /* the player's fixed path: the stand-in file instead */
    int fd = r_open(fb1, flags, mode);
    if (fd >= 0 && fd < 1024) {
      g_kind[fd] = K_FBUF;
      snprintf(g_path[fd], sizeof g_path[fd], "%s", path);
    }
    logf_("open fbuf %s flags=0x%x -> fd %d\n", path, flags, fd);
    return fd;
  }
  return track(r_open(path, flags, mode), path, flags);
}

static mode_t va_mode(int flags, va_list ap) {
  return (flags & O_CREAT) || (flags & __O_TMPFILE) == __O_TMPFILE ? (mode_t)va_arg(ap, int) : 0;
}

int open(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  mode_t m = va_mode(flags, ap);
  va_end(ap);
  return do_open(path, flags, m);
}

int open64(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  mode_t m = va_mode(flags, ap);
  va_end(ap);
  return do_open(path, flags, m);
}

/* the _FORTIFY_SOURCE entry points */
int __open_2(const char *path, int flags) {
  return do_open(path, flags, 0);
}

int __open64_2(const char *path, int flags) {
  return do_open(path, flags, 0);
}

static FILE *do_fopen(const char *path, const char *mode) {
  init();
  crash_check("fopen", path);
  if (watched(path))
    logf_("fopen watched %s %s\n", path, mode ? mode : "-");
  return r_fopen(path, mode);
}

FILE *fopen(const char *path, const char *mode) {
  return do_fopen(path, mode);
}

FILE *fopen64(const char *path, const char *mode) {
  return do_fopen(path, mode);
}

int close(int fd) {
  init();
  if (fd >= 0 && fd < 1024 && g_kind[fd]) {
    logf_("close %s %s fd %d\n", kname[g_kind[fd]], g_path[fd], fd);
    g_kind[fd] = K_NONE;
  }
  return r_close(fd);
}

ssize_t write(int fd, const void *b, size_t n) {
  init();
  if (fd >= 0 && fd < 1024 && g_kind[fd] && g_kind[fd] != K_KEYB)
    logf_("write %s %s %zu\n", kname[g_kind[fd]], g_path[fd], n);
  return r_write(fd, b, n);
}

int ioctl(int fd, unsigned long req, ...) {
  init();
  va_list ap;
  va_start(ap, req);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  int k = fd >= 0 && fd < 1024 ? g_kind[fd] : K_NONE;
  if (k == K_KEYB) {
    logf_("ioctl keyb 0x%lx %lu\n", req, (unsigned long)arg);
    /* unit type: an MDJ-1000 */
    if (req == 0x4004FA00ul) {
      const char *u = getenv("MDJ_SHIM_UNIT");
      return u && *u ? (int)strtol(u, 0, 0) : 0x01;
    }
    if (req == 0x4004E600ul || req == 0x4004DF00ul || req == 0x4004FE00ul || req == 0x4004FD00ul)
      return 0;
    errno = ENOTTY;
    return -1;
  }
  if (k == K_FB) {
    if (req == FBIOGET_VSCREENINFO) {
      struct fb_var_screeninfo *v = arg;
      memset(v, 0, sizeof *v);
      v->xres = v->xres_virtual = 480;
      v->yres = v->yres_virtual = 272;
      v->bits_per_pixel = 16;
      return 0;
    }
    if (req == FBIOGET_FSCREENINFO) {
      struct fb_fix_screeninfo *x = arg;
      memset(x, 0, sizeof *x);
      snprintf(x->id, sizeof x->id, "mxs");
      x->smem_len = 0x3fc00;
      x->line_length = 960;
      return 0;
    }
    if (req == FBIOPAN_DISPLAY) {
      const struct fb_var_screeninfo *v = arg;
      logf_("ioctl fb pan xoffset=%u yoffset=%u\n", v->xoffset, v->yoffset);
      return 0;
    }
    /* FBIO_WAITFORVSYNC (mxsfb_ioctl) */
    if (req == 0x40044620ul)
      return fb_vsync(arg);
    logf_("ioctl fb 0x%lx (not one the player sends)\n", req);
    errno = ENOTTY;
    return -1;
  }
  /* device3_ioctl: the flip, or "unknown ioctl"; 0 */
  if (k == K_FBUF) {
    logf_("ioctl fbuf 0x%lx t=%lld\n", req, now_us());
    return 0;
  }
  if (k)
    logf_("ioctl %s %s 0x%lx\n", kname[k], g_path[fd], req);
  return r_ioctl(fd, req, arg);
}

/* the panel driver's node and fb0 as the unit has them (only with MDJ_FAKE_FBUF: the other runs keep the plain files'
 * numbers) */
static void fake_rdev(int fd, struct stat *st) {
  if (!getenv("MDJ_FAKE_FBUF") || fd < 0 || fd >= 1024)
    return;
  if (g_kind[fd] == K_FB) {
    st->st_mode = S_IFCHR | 0666;
    st->st_rdev = makedev(29, 0);
  }
  if (g_kind[fd] == K_FBUF) {
    unsigned ma = 252, mi = 0;
    const char *r = getenv("MDJ_SHIM_FBUF_RDEV");
    if (r && *r)
      sscanf(r, "%u:%u", &ma, &mi);
    st->st_mode = S_IFCHR | 0644;
    st->st_rdev = makedev(ma, mi);
  }
}

int fstat(int fd, struct stat *st) {
  init();
  static int (*r_fstat)(int, struct stat *);
  if (!r_fstat)
    r_fstat = (int (*)(int, struct stat *))dlsym(RTLD_NEXT, "fstat");
  int r = r_fstat(fd, st);
  if (r == 0)
    fake_rdev(fd, st);
  return r;
}

int fstat64(int fd, struct stat64 *st) {
  init();
  static int (*r_fstat64)(int, struct stat64 *);
  if (!r_fstat64)
    r_fstat64 = (int (*)(int, struct stat64 *))dlsym(RTLD_NEXT, "fstat64");
  int r = r_fstat64(fd, st);
  if (r == 0)
    fake_rdev(fd, (struct stat *)st);
  return r;
}

static void *g_fbuf_map;

static void *do_mmap(void *a, size_t len, int prot, int flags, int fd, off_t off, int is64) {
  init();
  static void *(*r_mmap)(void *, size_t, int, int, int, off_t), *(*r_mmap64)(void *, size_t, int, int, int, off_t);
  if (!r_mmap)
    r_mmap = (void *(*)(void *, size_t, int, int, int, off_t))dlsym(RTLD_NEXT, "mmap");
  if (!r_mmap64)
    r_mmap64 = (void *(*)(void *, size_t, int, int, int, off_t))dlsym(RTLD_NEXT, "mmap64");
  void *p = (is64 && r_mmap64 ? r_mmap64 : r_mmap)(a, len, prot, flags, fd, off);
  int k = fd >= 0 && fd < 1024 ? g_kind[fd] : K_NONE;
  if (k == K_FBUF) {
    g_fbuf_map = p;
    logf_("mmap fbuf len=0x%zx prot=%d flags=0x%x off=%lld t=%lld\n", len, prot, flags, (long long)off, now_us());
  } else if (k == K_FB)
    logf_("mmap fb len=0x%zx\n", len);
  return p;
}

void *mmap(void *a, size_t len, int prot, int flags, int fd, off_t off) {
  return do_mmap(a, len, prot, flags, fd, off, 0);
}

void *mmap64(void *a, size_t len, int prot, int flags, int fd, off_t off) {
  return do_mmap(a, len, prot, flags, fd, off, 1);
}

int munmap(void *a, size_t len) {
  init();
  static int (*r_munmap)(void *, size_t);
  if (!r_munmap)
    r_munmap = (int (*)(void *, size_t))dlsym(RTLD_NEXT, "munmap");
  if (a && a == g_fbuf_map) {
    logf_("munmap fbuf len=0x%zx t=%lld\n", len, now_us());
    g_fbuf_map = 0;
  }
  return r_munmap(a, len);
}

#define FAKE_NODE(path, st)                                                                             \
  (is("MDJ_SHIM_STICKDEV", path)                                                                        \
       ? (memset(st, 0, sizeof *st), (st)->st_mode = S_IFBLK | 0600, (st)->st_rdev = makedev(8, 17), 1) \
       : 0)

int stat(const char *path, struct stat *st) {
  init();
  if (FAKE_NODE(path, st))
    return 0;
  return r_stat(path, st);
}

int stat64(const char *path, struct stat64 *st) {
  init();
  if (FAKE_NODE(path, st))
    return 0;
  static int (*r_stat64)(const char *, struct stat64 *);
  if (!r_stat64)
    r_stat64 = (int (*)(const char *, struct stat64 *))dlsym(RTLD_NEXT, "stat64");
  return r_stat64(path, st);
}

int mount(const char *src, const char *tgt, const char *type, unsigned long flags, const void *data) {
  (void)data;
  if (is("MDJ_SHIM_STICKDEV", src)) {
    logf_("mount %s on %s (%s, flags 0x%lx): pretended\n", src, tgt, type ? type : "-", flags);
    return 0;
  }
  logf_("mount %s on %s (%s): refused\n", src ? src : "-", tgt ? tgt : "-", type ? type : "-");
  errno = EPERM;
  return -1;
}

int umount(const char *tgt) {
  logf_("umount %s: not done\n", tgt ? tgt : "-");
  return 0;
}

int umount2(const char *tgt, int flags) {
  logf_("umount2 %s 0x%x: not done\n", tgt ? tgt : "-", flags);
  return 0;
}
