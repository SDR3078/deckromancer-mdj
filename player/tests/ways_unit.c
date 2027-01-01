/* ways_unit.c — a pretend unit around the player's real main, for tests/ways_test.py: the buttons, the screen, the
 * sound card, a stick and the network port of an MDJ-900.
 *
 * It is linked with the player and has the C library's own names. So each call that the player makes for the world
 * outside comes here, on this computer, as 32-bit code and under qemu-arm alike. It is written down in UNIT_DIR/calls,
 * a line each in their order, behind the number of the thread that made it: 0 the main one, the others as they began.
 *
 * Nothing real is touched. All files lie in the run's folder, UNIT_DIR, which stands for the unit's /tmp as well. Any
 * other path is not there, not even to be read, but for /proc/self/status. No node is made and nothing is mounted, no
 * packet leaves, no memory is locked and no priority is given. (ways_test.py --asks looks that the player asks the C
 * library for nothing else that could reach a device.)
 *
 *   in UNIT_DIR       keyb, vfd, fb0, fbuf, tty0, pcm: the devices. record: what /dev/keyb gives, 43 bytes
 *                     stick: where the stick is mounted; what is on it lies in on_the_stick, and is seen while it is
 *   UNIT_FBUF=1       the panel driver's second buffer is there: /dev/fbuf is the file fbuf
 *   UNIT_ERR_NAME=N   this device (keyb, fb0, pcm ...) does not open, with that errno
 *   UNIT_NO_SOUND=1   the sound card opens and then refuses every format
 *   UNIT_NO_THREAD=N  the N-th thread cannot be started: 1 the audio thread, 2 the LINK file service, 3 the 1 ms reader
 *   UNIT_NO_LOCK=1    memory cannot be locked
 *   UNIT_MOUNTED=1    the run before has left its mount behind
 *   UNIT_TAKEN=1      the checker has just taken the heartbeat's file away, whenever the player looks for it */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sound/asound.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

/* (the two C libraries declare these two differently) */
#ifdef __GLIBC__
typedef unsigned long request_t;
typedef __priority_which_t which_t;
#else
typedef int request_t;
typedef int which_t;
#endif

/* the stick's node, which exists here alone */
#define STICK_NODE "/dev/sdzz1"
#define PATHS      800
#define RECORD     43 /* what one read of /dev/keyb gives */

/* the program ends with the test that started it, also with one that is killed */
__attribute__((constructor)) static void with_its_test(void) {
  prctl(PR_SET_PDEATHSIG, SIGKILL);
  if (!getenv("UNIT_DIR")) {
    fputs("this player runs on a pretend unit alone: tests/ways_test.py starts it\n", stderr);
    exit(2);
  }
}

/* ---- what is written down ---- */
static __thread int g_me = -1;
static int g_threads, g_mounted = -1;

static int me(void) {
  if (g_me < 0)
    g_me = syscall(SYS_gettid) == getpid() ? 0 : 99;
  return g_me;
}

static void said(const char *fmt, ...) {
  static int log = -1;
  const int e = errno;
  char line[PATHS + 200], path[PATHS];
  if (log < 0) {
    snprintf(path, sizeof path, "%s/calls", getenv("UNIT_DIR"));
    const int fd = (int)syscall(SYS_openat, AT_FDCWD, path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    log = fcntl(fd, F_DUPFD_CLOEXEC, 900); /* (out of the player's way) */
    syscall(SYS_close, fd);
  }
  va_list ap;
  int n = snprintf(line, sizeof line, "%d ", me());
  va_start(ap, fmt);
  n += vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
  va_end(ap);
  if (n > (int)sizeof line - 2)
    n = (int)sizeof line - 2;
  line[n++] = '\n';
  if (syscall(SYS_write, log, line, (size_t)n) < 0)
    abort();
  errno = e;
}

/* ---- the paths ---- */
enum { PLAIN, KEYB, VFD, FB, FBUF, TTY, PCM, SOCK };

static const char *const KIND[] = {"", "keyb", "vfd", "fb0", "fbuf", "tty0", "pcm", "socket"};
static unsigned char g_kind[1024];

static int kind_of_fd(int fd) {
  return fd >= 0 && fd < 1024 ? g_kind[fd] : PLAIN;
}

/* the path within UNIT_DIR; 0: it lies outside */
static const char *within(const char *p) {
  const char *dir = getenv("UNIT_DIR");
  const size_t n = strlen(dir);
  return !strncmp(p, dir, n) && p[n] == '/' && !strstr(p, "/..") ? p + n + 1 : 0;
}

static int is_mounted(void) {
  if (g_mounted < 0)
    g_mounted = getenv("UNIT_MOUNTED") != 0;
  return g_mounted;
}

/* where this path leads to here, in b, and which device that is; 0: it is not there */
static const char *leads_to(const char *p, char b[PATHS], int *kind) {
  const char *dir = getenv("UNIT_DIR"), *in = within(p), *up = strstr(p, "/..");
  *kind = PLAIN;
  /* (FOLDER/.., by which the player tells a mount: the folder that it stands in) */
  if (up && !up[3] && (size_t)(up - p) > strlen(dir) && !strncmp(p, dir, strlen(dir))) {
    snprintf(b, PATHS, "%.*s", (int)(up - p), p);
    *strrchr(b, '/') = 0;
    return b;
  }
  if (in) {
    for (int k = KEYB; k <= PCM; k++)
      if (k != FBUF && !strcmp(in, KIND[k]))
        *kind = k;
    const int mount = !strncmp(in, "stick", 5) && (in[5] == '/' || !in[5]) && is_mounted();
    snprintf(b, PATHS, "%s/%s%s", dir, mount ? "on_the_" : "", in);
    return b;
  }
  if (!strcmp(p, "/dev/fbuf") && getenv("UNIT_FBUF")) {
    *kind = FBUF;
    snprintf(b, PATHS, "%s/fbuf", dir);
    return b;
  }
  if (!strncmp(p, P_tmpdir "/", sizeof P_tmpdir) && !strstr(p, "/..")) {
    snprintf(b, PATHS, "%s%s", dir, p);
    return b;
  }
  return 0;
}

/* the name that the lines have for it */
static const char *name_of(const char *p, int kind) {
  const char *in = within(p);
  return kind ? KIND[kind] : in ? in : p;
}

/* does this device not open? Its errno; 0: it does */
static int refused(int kind) {
  char name[40];
  snprintf(name, sizeof name, "UNIT_ERR_%s", KIND[kind]);
  const char *e = kind ? getenv(name) : 0;
  return e ? atoi(e) : 0;
}

static int opened(const char *p, int flags, mode_t mode) {
  char b[PATHS];
  int kind;
  const char *to = leads_to(p, b, &kind);
  if (!strcmp(p, "/proc/self/status") && (flags & O_ACCMODE) == O_RDONLY)
    return (int)syscall(SYS_openat, AT_FDCWD, p, flags, 0);
  const char *what = (flags & O_ACCMODE) == O_RDONLY ? "" : " to write";
  const int e = to ? refused(kind) : ENOENT;
  if (e) {
    said("open %s%s -> %s", name_of(p, kind), what, to ? strerror(e) : "not here");
    errno = e;
    return -1;
  }
  const int fd = (int)syscall(SYS_openat, AT_FDCWD, to, flags | O_LARGEFILE, mode);
  said("open %s%s -> %s", name_of(p, kind), what, fd < 0 ? strerror(errno) : "ok");
  if (fd >= 0 && fd < 1024)
    g_kind[fd] = (unsigned char)kind;
  return fd;
}

/* ---- files and folders ---- */
int open(const char *p, int flags, ...) {
  mode_t mode = 0;
  if (flags & O_CREAT) {
    va_list ap;
    va_start(ap, flags);
    mode = (mode_t)va_arg(ap, int);
    va_end(ap);
  }
  return opened(p, flags, mode);
}

FILE *fopen(const char *p, const char *mode) {
  const int both = strchr(mode, '+') != 0;
  const int flags = *mode == 'r'   ? both ? O_RDWR : O_RDONLY
                    : *mode == 'a' ? O_CREAT | O_APPEND | (both ? O_RDWR : O_WRONLY)
                                   : O_CREAT | O_TRUNC | (both ? O_RDWR : O_WRONLY);
  const int fd = opened(p, flags, 0666);
  return fd < 0 ? 0 : fdopen(fd, mode);
}

DIR *opendir(const char *p) {
  const int fd = opened(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0);
  return fd < 0 ? 0 : fdopendir(fd);
}

int close(int fd) {
  const int kind = kind_of_fd(fd);
  if (kind)
    said("close %s", KIND[kind]);
  if (fd >= 0 && fd < 1024)
    g_kind[fd] = PLAIN;
  return (int)syscall(SYS_close, fd);
}

static void as_a_device(int kind, struct stat *st) {
  static const struct {
    int major, minor;
  } NUMBER[] = {[KEYB] = {251, 1}, [VFD] = {251, 2}, [FB] = {29, 0}, [FBUF] = {252, 0}};

  if (kind < KEYB || kind > FBUF)
    return;
  st->st_mode = S_IFCHR | 0666;
  st->st_rdev = makedev((unsigned)NUMBER[kind].major, (unsigned)NUMBER[kind].minor);
}

static int looked_at(const char *p, struct stat *st, int flags) {
  char b[PATHS];
  int kind;
  if (!strcmp(p, STICK_NODE)) {
    memset(st, 0, sizeof *st);
    st->st_mode = S_IFBLK | 0600;
    st->st_rdev = makedev(8, 17);
    return 0;
  }
  const char *to = leads_to(p, b, &kind);
  if (!to) {
    errno = ENOENT;
    return -1;
  }
  const int r = fstatat(AT_FDCWD, to, st, flags);
  as_a_device(r ? PLAIN : kind, st);
  /* (where something is mounted there begins another device) */
  const char *in = within(p);
  if (!r && in && !strcmp(in, "stick") && is_mounted())
    st->st_dev++;
  return r;
}

int stat(const char *p, struct stat *st) {
  return looked_at(p, st, 0);
}

int lstat(const char *p, struct stat *st) {
  return looked_at(p, st, AT_SYMLINK_NOFOLLOW);
}

int fstat(int fd, struct stat *st) {
  const int r = fstatat(fd, "", st, AT_EMPTY_PATH);
  as_a_device(r ? PLAIN : kind_of_fd(fd), st);
  return r;
}

int access(const char *p, int mode) {
  char b[PATHS];
  int kind;
  const char *to = leads_to(p, b, &kind);
  if (to && !(getenv("UNIT_TAKEN") && !strcmp(name_of(p, PLAIN), "heartbeat")))
    return faccessat(AT_FDCWD, to, mode, 0);
  errno = ENOENT;
  return -1;
}

/* a stick of 8 GB, half full */
int statvfs(const char *p, struct statvfs *v) {
  char b[PATHS];
  int kind;
  if (!leads_to(p, b, &kind)) {
    errno = ENOENT;
    return -1;
  }
  memset(v, 0, sizeof *v);
  v->f_bsize = v->f_frsize = 4096;
  v->f_blocks = 2000000;
  v->f_bfree = v->f_bavail = 1000000;
  return 0;
}

int unlink(const char *p) {
  char b[PATHS];
  int kind;
  const char *to = leads_to(p, b, &kind);
  errno = ENOENT;
  const int r = to ? unlinkat(AT_FDCWD, to, 0) : -1;
  said("unlink %s -> %s", name_of(p, PLAIN), r ? strerror(errno) : "ok");
  return r;
}

int remove(const char *p) {
  return unlink(p);
}

int rename(const char *from, const char *to) {
  char a[PATHS], b[PATHS];
  int kind;
  const char *f = leads_to(from, a, &kind), *t = leads_to(to, b, &kind);
  errno = ENOENT;
  const int r = f && t ? renameat(AT_FDCWD, f, AT_FDCWD, t) : -1;
  said("rename %s %s -> %s", name_of(from, PLAIN), name_of(to, PLAIN), r ? strerror(errno) : "ok");
  return r;
}

int mkdir(const char *p, mode_t mode) {
  char b[PATHS];
  int kind;
  const char *to = leads_to(p, b, &kind);
  errno = ENOENT;
  const int r = to ? mkdirat(AT_FDCWD, to, mode) : -1;
  said("mkdir %s -> %s", name_of(p, PLAIN), r ? strerror(errno) : "ok");
  return r;
}

int fsync(int fd) {
  (void)fd;
  said("fsync");
  return 0;
}

/* ---- what needs root ---- */
int mknod(const char *p, mode_t mode, dev_t dev) {
  (void)mode;
  said("mknod %s %u:%u (not made)", name_of(p, PLAIN), major(dev), minor(dev));
  return 0;
}

int mount(const char *node, const char *dir, const char *kind, unsigned long flags, const void *data) {
  (void)data;
  const int again = (flags & MS_REMOUNT) != 0;
  const int right = again ? is_mounted() : !strcmp(node, STICK_NODE) && !strcmp(kind, "vfat");
  said("%s %s %s %s -> %s", again ? "remount" : "mount", flags & MS_RDONLY ? "ro" : "rw", again ? "-" : node,
       name_of(dir, PLAIN), right ? "ok" : "no");
  if (!right) {
    errno = again ? EINVAL : ENODEV;
    return -1;
  }
  g_mounted = 1;
  return 0;
}

int umount2(const char *dir, int flags) {
  (void)flags;
  said("umount %s", name_of(dir, PLAIN));
  g_mounted = 0;
  return 0;
}

int mlockall(int flags) {
  const int no = getenv("UNIT_NO_LOCK") != 0;
  said("mlockall %d -> %s", flags, no ? "no" : "ok");
  if (no)
    errno = ENOMEM;
  return no ? -1 : 0;
}

int setpriority(which_t which, id_t who, int nice) {
  (void)which;
  (void)who;
  said("setpriority %d", nice);
  return 0;
}

int pthread_setschedparam(pthread_t t, int policy, const struct sched_param *sp) {
  (void)t;
  said("schedparam %d %d", policy, sp->sched_priority);
  return 0;
}

int klogctl(int type, char *b, int n) {
  (void)type;
  (void)b;
  (void)n;
  errno = EPERM;
  return -1;
}

/* ---- the devices ---- */
/* /dev/keyb gives the record that lies in the folder just now, as often as it is read. Who has read a new one is
 * written down: the test waits for that */
static ssize_t a_record(void *b, size_t n) {
  static unsigned char last[RECORD];
  char path[PATHS];
  snprintf(path, sizeof path, "%s/record", getenv("UNIT_DIR"));
  const int fd = (int)syscall(SYS_openat, AT_FDCWD, path, O_RDONLY | O_CLOEXEC, 0);
  const long got = n < RECORD ? -1 : syscall(SYS_read, fd, b, RECORD);
  syscall(SYS_close, fd);
  if (got == RECORD && memcmp(last, b, RECORD)) {
    memcpy(last, b, RECORD);
    said("read keyb: a new record");
  }
  return got == RECORD ? RECORD : -1;
}

ssize_t read(int fd, void *b, size_t n) {
  return kind_of_fd(fd) == KEYB ? a_record(b, n) : (ssize_t)syscall(SYS_read, fd, b, n);
}

ssize_t write(int fd, const void *b, size_t n) {
  static int vfd;
  const int kind = kind_of_fd(fd);
  if (kind == KEYB || (kind == VFD && vfd++ < 3) || kind == TTY)
    said("write %s %zu", KIND[kind], n);
  return kind == KEYB || kind == VFD ? (ssize_t)n : (ssize_t)syscall(SYS_write, fd, b, n);
}

/* the control device: which unit this is, and yes to all else */
static int keyb_ioctl(unsigned long q, long arg) {
  said("ioctl keyb 0x%lx %ld", q, arg);
  return q == 0x4004FA00ul ? 0x0d : 0;
}

/* the panel is 480 x 272, one page, and has a refresh every 18.68 ms. The driver answers a wait for it with how much of
 * its own patience was left */
static int panel_ioctl(unsigned long q, void *arg) {
  static int waits;
  if (q == FBIOGET_VSCREENINFO) {
    struct fb_var_screeninfo *v = arg;
    memset(v, 0, sizeof *v);
    v->xres = v->xres_virtual = 480;
    v->yres = v->yres_virtual = 272;
    v->bits_per_pixel = 16;
    return 0;
  }
  if (q == FBIOGET_FSCREENINFO) {
    struct fb_fix_screeninfo *x = arg;
    memset(x, 0, sizeof *x);
    snprintf(x->id, sizeof x->id, "mxs");
    x->smem_len = 0x3fc00;
    x->line_length = 960;
    return 0;
  }
  said("ioctl fb0 0x%lx", q);
  if (q == FBIO_WAITFORVSYNC && waits++) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_nsec += 18680000 - (long)((t.tv_sec % 1000 * 1000000000LL + t.tv_nsec) % 18680000);
    t.tv_sec += t.tv_nsec / 1000000000;
    t.tv_nsec %= 1000000000;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, 0);
  }
  return q == FBIO_WAITFORVSYNC ? 9 : 0;
}

/* the sound card takes what it is given, at its own pace */
static int pcm_ioctl(unsigned long q, void *arg) {
  static int writes;
  if (q == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
    struct snd_xferi *x = arg;
    const struct timespec t = {0, (long)(x->frames * 22676)};
    if (!writes++)
      said("pcm the first write");
    nanosleep(&t, 0);
    x->result = (snd_pcm_sframes_t)x->frames;
    return 0;
  }
  if (q == SNDRV_PCM_IOCTL_HW_REFINE && getenv("UNIT_NO_SOUND")) {
    said("pcm refuses");
    errno = EINVAL;
    return -1;
  }
  if (q == SNDRV_PCM_IOCTL_HW_PARAMS) {
    struct snd_pcm_hw_params *h = arg;
    struct snd_interval *of = h->intervals - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;
    of[SNDRV_PCM_HW_PARAM_BUFFER_SIZE].min =
        of[SNDRV_PCM_HW_PARAM_PERIOD_SIZE].min * of[SNDRV_PCM_HW_PARAM_PERIODS].min;
  }
  if (q == SNDRV_PCM_IOCTL_DELAY)
    *(snd_pcm_sframes_t *)arg = 768;
  if (q == SNDRV_PCM_IOCTL_REWIND)
    *(snd_pcm_uframes_t *)arg = 0;
  return 0;
}

int ioctl(int fd, request_t request, ...) {
  va_list ap;
  va_start(ap, request);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  const unsigned long q = (unsigned)request;
  switch (kind_of_fd(fd)) {
  case KEYB:
    return keyb_ioctl(q, (long)arg);
  case FB:
    return panel_ioctl(q, arg);
  case FBUF:
    said("ioctl fbuf 0x%lx", q);
    return 0;
  case PCM:
    return pcm_ioctl(q, arg);
  case SOCK: /* (there is no network port here) */
    errno = ENODEV;
    return -1;
  default:
    said("ioctl %d 0x%lx -> not here", fd, q);
    errno = ENOTTY;
    return -1;
  }
}

/* ---- the network: sockets that nobody else can reach, and that send nothing ---- */
int socket(int domain, int type, int protocol) {
  const int fd = (int)syscall(SYS_socket, domain, type, protocol);
  said("socket %d", type & 15);
  if (fd >= 0 && fd < 1024)
    g_kind[fd] = SOCK;
  return fd;
}

int bind(int fd, const struct sockaddr *at, socklen_t n) {
  (void)n; /* (any port of the loopback, whatever is asked for) */
  const struct sockaddr_in mine = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  said("bind %u", ntohs(((const struct sockaddr_in *)at)->sin_port));
  return (int)syscall(SYS_bind, fd, &mine, sizeof mine);
}

int connect(int fd, const struct sockaddr *at, socklen_t n) {
  (void)fd;
  (void)at;
  (void)n;
  said("connect -> refused");
  errno = ECONNREFUSED;
  return -1;
}

ssize_t sendto(int fd, const void *b, size_t n, int flags, const struct sockaddr *at, socklen_t k) {
  (void)fd;
  (void)b;
  (void)flags;
  (void)at;
  (void)k;
  return (ssize_t)n;
}

/* ---- threads, rests, the end ---- */
typedef struct {
  void *(*run)(void *);
  void *arg;
  int n;
} begins_t;

static void *numbered(void *p) {
  const begins_t b = *(begins_t *)p;
  free(p);
  g_me = b.n;
  return b.run(b.arg);
}

#ifdef __GLIBC__
static int started(pthread_t *t, const pthread_attr_t *attr, void *(*run)(void *), void *arg) {
  int (*real)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
  *(void **)&real = dlsym(RTLD_NEXT, "pthread_create");
  return real(t, attr, run, arg);
}
#else
int __pthread_create(pthread_t *t, const pthread_attr_t *attr, void *(*run)(void *), void *arg);

static int started(pthread_t *t, const pthread_attr_t *attr, void *(*run)(void *), void *arg) {
  return __pthread_create(t, attr, run, arg);
}
#endif

int pthread_create(pthread_t *t, const pthread_attr_t *attr, void *(*run)(void *), void *arg) {
  const int n = __sync_add_and_fetch(&g_threads, 1);
  const char *no = getenv("UNIT_NO_THREAD");
  if (no && atoi(no) == n) {
    said("thread %d -> refused", n);
    return EAGAIN;
  }
  said("thread %d", n);
  begins_t *b = malloc(sizeof *b);
  *b = (begins_t){run, arg, n};
  return started(t, attr, numbered, b);
}

int usleep(useconds_t us) {
  const struct timespec t = {us / 1000000, (long)(us % 1000000) * 1000};
  if (me() == 0)
    said("usleep %u", us);
  return nanosleep(&t, 0);
}

void _exit(int code) {
  said("_exit %d", code);
  syscall(SYS_exit_group, code);
  __builtin_unreachable();
}
