/* one_unit.h — one unit for a test: the player's own functions (src/mdj_player.c included whole, its main renamed), and
 * what surrounds them on the unit stood in for. A test includes this once, calls unit_begins, and then has the main
 * loop make its passes (app_unit_pass) one by one:
 *   - the clock moves only while a pass rests (usleep), so a pass takes 2,000 us to the microsecond; and for as long as
 *     the main loop itself waits for the stick;
 *   - the sound: the deck is rendered for the time that a rest takes, as the audio thread would; no such thread runs;
 *   - /dev/keyb is a pair of sockets: 43 bytes a record, and the LED records of 14 come back on it;
 *   - the screen is a frame of 480 x 272 in memory, one page, as on a unit without the panel driver's second buffer.
 *     Where the refresh is measured that buffer is there as well;
 *   - the jog's ring is a file;
 *   - the stick is a folder, `stick`. It is in while the test's /sys/block lists it (stick_is), and mounted when the
 *     player has mounted it. An fsync takes g_fsync_us there. Read-only it takes no write, pulled it answers EIO, and
 *     not mounted nothing of it is found;
 *   - a job's thread works in no time, and waits by this clock: a rest of the main loop lasts until each such thread
 *     waits for a later moment, or has ended. So a run repeats itself, job or not. What passes between the threads for
 *     that are single words that order nothing, so ThreadSanitizer sees the player's own hand-over alone. (While g_real
 *     is set they run as they like);
 *   - /tmp is the test's own folder, for the player's files there (their names begin with /tmp/mdj_);
 *   - the log is a file, which the test reads; the player cuts it as it does on the unit.
 *
 * tests/pass_test.c, tests/savejob_test.c */
#ifndef ONE_UNIT_H
#define ONE_UNIT_H
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#include <sanitizer/common_interface_defs.h>
#endif

/* (every thread of the player starts here: common/mdj_thread.h) */
static int t_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *name);
#define MDJ_THREAD_CREATE(t, attr, fn, arg, name) t_create(t, attr, fn, arg, name)
#include "common/mdj_thread.h"

/* ---- what stands in for the unit ---- */
static pthread_t g_main;
#define T0_US 1000000000
static int64_t g_now = T0_US; /* the clock, us */
static int g_rests;           /* the main thread's rests, and how long they were */
static int64_t g_rested;
static int g_real;        /* another thread is at work (a load): the clock moves, and real time passes too */
static int g_silent;      /* the audio thread renders nothing: the deck stays as it was put */
static int g_flag_looks;  /* how often the pass looked for the jog recorder's flag */
static int g_flips;       /* the panel driver's flips, */
static int64_t g_flip_at; /* the last one's time, */
static int g_waits;       /* the waits for its next refresh, */
static int g_wait_first;  /* and whether the first of them came in the moment of a flip */
static int g_draw_us;     /* how long a frame takes to draw: the clock is so much further at its flip */
static int g_no_stat;     /* the stick's folder cannot be asked about (EIO) */
static int g_lib_looks;   /* how often the stick's library was looked for */

static struct {
  int n, tid, nice;
} g_prio; /* the last level given to the decoder's thread */

static void (*g_on_rest)(void); /* what the test does at each rest of the main loop */
static int g_held;              /* how often the pass waited for something with the deck lock in its hand */

static void world_goes_on(int64_t us);
static void a_wait(void);

/* ---- the clock, and the threads by it ---- */
static uint32_t g_us; /* the clock once more, us since the test began: the word that the other threads read */

static int on_main(void) {
  return pthread_equal(pthread_self(), g_main);
}

static void time_goes(int64_t us) {
  g_now += us;
  MDJ_STORE(g_us, (uint32_t)(g_now - T0_US));
}

enum { T_MOST = 64 };

static struct {
  uint32_t wakes; /* the moment that a thread waits for; one that is over: it works */
  int over;
} g_thr[T_MOST];

typedef struct {
  void *(*fn)(void *);
  void *arg;
  int place;
} t_start_t;

static void the_others(void);
static int g_nthr;
static int g_no_thread;   /* none can be started */
static int g_child_first; /* a new thread runs before the one that has started it goes on, as on the unit's kernel */
static int g_no_decoder;  /* the decoder's thread does nothing: the window has what the load has put there, */
static int g_decodes;     /* or the test does that work itself just now: what it reads is not the main loop's */
static __thread int g_me = -1;

static void *does_nothing(void *arg) {
  return arg;
}

static void *t_thread(void *arg) {
  t_start_t s = *(t_start_t *)arg;
  free(arg);
  g_me = s.place;
  void *r = s.fn(s.arg);
  MDJ_STORE(g_thr[g_me].over, 1);
  return r;
}

static int t_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *name) {
  t_start_t *s = malloc(sizeof *s);
  int i = 0;
  while (i < g_nthr && !MDJ_LOAD(g_thr[i].over)) /* (the place of one that has ended is free) */
    i++;
  if (g_no_decoder && !strcmp(name, "dec_thread"))
    ((mdj_thread_boot_t *)arg)->fn = does_nothing;
  *s = (t_start_t){fn, arg, i};
  MDJ_STORE(g_thr[i].wakes, g_us);
  MDJ_STORE(g_thr[i].over, 0);
  const int r = g_no_thread || i == T_MOST - 1 ? EAGAIN : pthread_create(t, at, t_thread, s);
  if (r) {
    free(s);
    MDJ_STORE(g_thr[i].over, 1);
  }
  g_nthr += i == g_nthr;
  if (g_child_first)
    the_others();
  return r;
}

/* a thread waits for so long, by the clock */
static void thread_waits(int64_t us) {
  const uint32_t till = MDJ_LOAD(g_us) + (uint32_t)us;
  MDJ_STORE(g_thr[g_me].wakes, till);
  while ((int32_t)(MDJ_LOAD(g_us) - till) < 0)
    usleep(20);
}

/* the main loop rests until each of the others waits for a later moment, or has ended */
static void the_others(void) {
  for (int i = 0; i < g_nthr; i++)
    while (!MDJ_LOAD(g_thr[i].over) && (int32_t)(MDJ_LOAD(g_thr[i].wakes) - g_us) <= 0)
      usleep(20);
}

static int t_clock_gettime(clockid_t c, struct timespec *ts) {
  (void)c;
  const int64_t now = on_main() ? g_now : T0_US + (int64_t)MDJ_LOAD(g_us);
  ts->tv_sec = (time_t)(now / 1000000);
  ts->tv_nsec = (long)(now % 1000000) * 1000;
  return 0;
}

static int t_usleep(useconds_t us) {
  if (!on_main()) {
    if (g_real)
      return usleep(us);
    thread_waits(us);
    return 0;
  }
  a_wait();
  if (g_on_rest)
    g_on_rest();
  g_rests++;
  g_rested += us;
  time_goes(us);
  world_goes_on(us);
  if (g_real)
    return usleep(1000);
  the_others();
  return 0;
}

/* ---- the stick ---- */
static int g_mounted;           /* its folder is a mount point */
static int g_writable;          /* ... mounted read-write */
static int g_pulled;            /* it is out, and its mount is still there */
static int g_mounts, g_umounts; /* the mounts tried, and those taken away, */
static int g_umounts_rw;        /* ... and that while it was writable */
static int g_fsync_us;          /* what an fsync on it takes */
static int g_fsyncs;            /* those that have begun: a test waits for the one at which something is to happen */
static int g_fsync_fails;       /* so many of the next ones fail, for once (EIO) */
static int g_ro_refused;        /* it cannot be made read-only: somebody has a file open that was replaced (EBUSY) */
static int g_locked;            /* the kernel has found its FAT damaged: read-only by itself */
static int g_protected;         /* it cannot be made writable (EACCES), as with its switch on read-only */
static int g_left_writable; /* its mount was taken away while it was writable. It stays so for the kernel while a file
                             * of it is open, and a read-only mount is refused (EBUSY: get_sb_bdev) */
static int g_main_waited;   /* how often the main loop itself wrote to it, or waited for an fsync, */
static int g_main_read;     /* ... or read from it while a save was at work there */
static int g_not_ours;      /* it was mounted, or its mount taken away, while a save was at work there */
static void (*g_on_mount)(void);         /* a stick is about to be mounted: which one it is */
static void (*g_on_read)(const char *p); /* a file is about to be read by another thread than the main one */
static int g_nice[8], g_nices;           /* the levels that a job has given itself */

static int saving(void);
static int holds_a_file(void);

/* is this a name on the stick? Then 1, or 0 with the errno that it has for it. w: it is to be written */
static int stick_says(const char *p, int w) {
  if (strncmp(p, "stick", 5) || (p[5] && p[5] != '/'))
    return 1;
  if (on_main() && w)
    g_main_waited++;
  else if (on_main() && saving() && !g_decodes)
    g_main_read++;
  errno = !MDJ_LOAD(g_mounted)         ? (p[5] ? ENOENT : 0)
          : MDJ_LOAD(g_pulled)         ? EIO
          : w && !MDJ_LOAD(g_writable) ? EROFS
                                       : 0;
  return !errno;
}

static int t_access(const char *p, int mode);
static int t_open(const char *p, int flags, ...);
static int t_stat(const char *p, struct stat *st);

static FILE *t_fopen(const char *p, const char *mode) {
  if (g_on_read && !on_main() && *mode == 'r')
    g_on_read(p);
  return stick_says(p, *mode != 'r') ? fopen(p, mode) : 0;
}

static int t_rename(const char *from, const char *to) {
  return stick_says(from, 1) && stick_says(to, 1) ? rename(from, to) : -1;
}

static int t_mkdir(const char *p, mode_t mode) {
  return stick_says(p, strcmp(p, "stick") != 0) ? mkdir(p, mode) : -1;
}

static int t_remove(const char *p) {
  return stick_says(p, 1) ? remove(p) : -1;
}

/* (an fsync by the main loop itself holds it: the clock moves, and no pass comes) */
static int t_fsync(int fd) {
  const int us = MDJ_LOAD(g_fsync_us);
  MDJ_STORE(g_fsyncs, MDJ_LOAD(g_fsyncs) + 1);
  if (on_main()) {
    g_main_waited++;
    time_goes(us);
  } else if (us && !g_real)
    thread_waits(us);
  const int fails = MDJ_LOAD(g_fsync_fails);
  if (fails)
    MDJ_STORE(g_fsync_fails, fails - 1);
  if (MDJ_LOAD(g_pulled) || fails) {
    errno = EIO;
    return -1;
  }
  (void)fd; /* (this computer's disk is not asked) */
  return 0;
}

static int t_mount(const char *node, const char *dir, const char *kind, unsigned long flags, const void *data) {
  (void)dir;
  (void)data;
  if (on_main())
    a_wait();
  if (flags & MS_REMOUNT) {
    const int ro = flags & MS_RDONLY;
    errno = !MDJ_LOAD(g_mounted) ? EINVAL : ro && MDJ_LOAD(g_ro_refused) ? EBUSY : !ro && g_protected ? EACCES : 0;
    if (errno)
      return -1;
    MDJ_STORE(g_writable, !(flags & MS_RDONLY));
    return 0;
  }
  g_mounts++;
  g_not_ours += saving();
  if (!strstr(node, "sda") || strcmp(kind, "vfat") || g_mounted) {
    errno = g_mounted ? EBUSY : ENODEV;
    return -1;
  }
  if (g_left_writable && holds_a_file()) {
    errno = EBUSY;
    return -1;
  }
  g_left_writable = 0;
  if (g_on_mount)
    g_on_mount();
  MDJ_STORE(g_pulled, 0);
  MDJ_STORE(g_writable, 0);
  MDJ_STORE(g_mounted, 1);
  return 0;
}

static int t_umount2(const char *dir, int flags) {
  (void)dir;
  (void)flags;
  g_umounts++;
  g_umounts_rw += MDJ_LOAD(g_writable);
  g_not_ours += saving();
  MDJ_STORE(g_mounted, 0);
  MDJ_STORE(g_writable, 0);
  return 0;
}

/* ---- the panel ---- */
/* the panel driver: a flip, and the wait for the next refresh, which comes after 16.6 ms and is answered with what was
 * left of the driver's own patience */
static int t_ioctl(int fd, unsigned long cmd, ...) {
  (void)fd;
  if (cmd == FBIO_WAITFORVSYNC) {
    a_wait();
    if (!g_waits++)
      g_wait_first = g_now == g_flip_at;
    g_now += 16600;
    return 9;
  }
  g_now += g_draw_us;
  g_flips++;
  g_flip_at = g_now;
  return 0;
}

static int t_mknod(const char *p, mode_t mode, dev_t dev) {
  (void)p;
  (void)mode;
  (void)dev;
  return 0;
}

/* (a job's own level: that of the thread that asks) */
static int t_setpriority(int nice) {
  const int n = MDJ_LOAD(g_nices);
  if (n < 8)
    MDJ_STORE(g_nice[n], nice);
  MDJ_STORE(g_nices, n + 1);
  return 0;
}

static int t_setprio(int tid, int nice) {
  g_prio.n++;
  g_prio.tid = tid;
  g_prio.nice = nice;
  return 0;
}

#define clock_gettime(c, ts)       t_clock_gettime(c, ts)
#define usleep(us)                 t_usleep(us)
#define access(p, mode)            t_access(p, mode)
#define open(...)                  t_open(__VA_ARGS__)
#define stat(p, st)                t_stat(p, st)
#define fopen(p, mode)             t_fopen(p, mode)
#define rename(a, b)               t_rename(a, b)
#define mkdir(p, mode)             t_mkdir(p, mode)
#define remove(p)                  t_remove(p)
#define fsync(fd)                  t_fsync(fd)
#define mount(a, b, c, d, e)       t_mount(a, b, c, d, e)
#define umount2(d, f)              t_umount2(d, f)
#define mknod(p, m, d)             t_mknod(p, m, d)
#define ioctl(...)                 t_ioctl(__VA_ARGS__)
#define MDJ_DEC_SETPRIO(tid, nice) t_setprio((int)(tid), (nice))
#define setpriority(of, who, nice) t_setpriority(nice)
#ifndef ONE_UNIT_EXIT
#define ONE_UNIT_EXIT(code) _exit(code)
#endif
#define _exit(code) ONE_UNIT_EXIT(code)
#define main        mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "mdj_player.c"
#endif
#include PLAYER_C
#undef main
#undef _exit
#undef clock_gettime
#undef usleep
#undef access
#undef open
#undef stat
#undef fopen
#undef rename
#undef mkdir
#undef remove
#undef fsync
#undef setpriority
#undef mount
#undef umount2
#undef mknod
#undef ioctl
#undef fprintf
#undef pthread_mutex_lock
#undef pthread_mutex_unlock
#undef pthread_mutex_trylock
#include "check.h"

/* a file of the player's in /tmp is one in the test's folder. All their names begin as the jog recorder's flag does,
 * with the same nine letters */
static const char *t_path(const char *p, char b[600]) {
  if (strncmp(p, MDJ_JR_FLAG, 9))
    return p;
  snprintf(b, 600, "tmp_%s", p + 9);
  return b;
}

static int t_access(const char *p, int mode) {
  char b[600];
  if (on_main())
    g_flag_looks += !strcmp(p, MDJ_JR_FLAG);
  if (!strcmp(p, "stick") && mode == W_OK && MDJ_LOAD(g_locked)) {
    errno = EROFS;
    return -1;
  }
  return stick_says(p, 0) ? access(t_path(p, b), mode) : -1;
}

static int t_open(const char *p, int flags, ...) {
  char b[600];
  va_list ap;
  va_start(ap, flags);
  const mode_t mode = flags & O_CREAT ? va_arg(ap, mode_t) : 0;
  va_end(ap);
  return stick_says(p, flags & (O_CREAT | O_WRONLY | O_RDWR)) ? open(t_path(p, b), flags, mode) : -1;
}

/* the stick's folder has another device than the folder it is in as long as it is mounted */
static int t_stat(const char *p, struct stat *st) {
  char b[600];
  if (on_main())
    g_lib_looks += strstr(p, "/export.pdb") != 0;
  if (g_no_stat && !strncmp(p, "stick", 5)) {
    errno = EIO;
    return -1;
  }
  if (strcmp(p, "stick") && strcmp(p, "stick/..") && !stick_says(p, 0))
    return -1;
  const int r = stat(t_path(p, b), st);
  if (!r && MDJ_LOAD(g_mounted) && !strcmp(p, "stick"))
    st->st_dev++;
  return r;
}

/* ---- the cases' tools ---- */
static app_t *A;
static app_loop_t L;
static int g_keyb[2]; /* [0]: the player's end */

/* is a save at work on the stick? */
static int saving(void) {
  return A && A->sv.job.running && mdj_job_busy(&A->sv.job);
}

/* does the player hold a file of the stick open: a track's, on the deck or as it loads? */
static int holds_a_file(void) {
  return A && (A->trk.have_track || A->load.loading);
}

/* the audio thread wants the deck lock every 2.9 ms: whoever waits for the panel or the stick must not hold it. (While
 * a track loads another thread may have it) */
static void a_wait(void) {
  if (!A || g_real)
    return;
  if (pthread_mutex_trylock(&A->dk.mx))
    g_held++;
  else
    pthread_mutex_unlock(&A->dk.mx);
}

/* the audio thread's work for so long */
static void world_goes_on(int64_t us) {
  static int64_t owed;
  static int16_t sound[4096 * 2];
  if (!A || g_real || g_silent)
    return;
  owed += us * 441;
  app_mx_lock(&A->dk.mx);
  while (owed >= 10000) {
    uint32_t n = (uint32_t)(owed / 10000);
    n = n > 4096 ? 4096 : n;
    if (A->dk.deck)
      mdj_deck_render(A->dk.deck, sound, n);
    owed -= (int64_t)n * 10000;
  }
  app_mx_unlock(&A->dk.mx);
}

static void passes(int n) {
  while (n-- > 0)
    app_unit_pass(A, &L);
}

static void put(const char *name, const char *text) {
  FILE *f = fopen(name, "w");
  if (!f)
    return;
  fputs(text, f);
  fclose(f);
}

static int there(const char *name) {
  return access(name, F_OK) == 0;
}

/* the lines of the log that have these words, from the place that log_from gives */
static long log_from(void) {
  struct stat st;
  fflush(stderr);
  return fstat(2, &st) ? 0 : (long)st.st_size;
}

static int log_has(long from, const char *words) {
  char line[2000];
  int n = 0;
  fflush(stderr);
  FILE *f = fopen("log.txt", "r");
  if (!f)
    return -1;
  fseek(f, from, SEEK_SET);
  while (fgets(line, sizeof line, f))
    n += strstr(line, words) != 0;
  fclose(f);
  return n;
}

/* the deck plays, with a good part of the track before it */
static void deck_plays(void) {
  app_mx_lock(&A->dk.mx);
  mdj_deck_search(A->dk.deck, 44100);
  A->dk.deck->clk.playing = 1;
  A->dk.deck->clk.ended = 0;
  app_mx_unlock(&A->dk.mx);
}

/* how many passes until `done` says so, `most` of them at most; 0: it never did */
static int passes_until(int (*done)(void), int most) {
  for (int n = 1; n <= most; n++) {
    passes(1);
    if (done())
      return n;
  }
  return 0;
}

/* the stick in the test's /sys: in, or out */
static void stick_is(int in) {
  if (!in)
    rename("sys/sda", "away");
  else if (rename("away", "sys/sda")) {
    mkdir("sys/sda", 0755);
    mkdir("sys/sda/sda1", 0755);
    put("sys/sda/dev", "8:0\n");
    put("sys/sda/sda1/dev", "8:1\n");
  }
}

static int stick_out(void) {
  return !A->usb.stick_present;
}

/* a pass that does not end, or that ends the player */
static void at_a_signal(int sig) {
  static const char late[] = "  FAIL the test has not ended in two minutes\n",
                    broken[] = "  FAIL the player has crashed\n";
  const int is_late = sig == SIGALRM;
  _exit(write(1, is_late ? late : broken, is_late ? sizeof late - 1 : sizeof broken - 1) > 0 ? 98 : 97);
}

/* the test's own folder, where it goes on: the names stay short there, as on the unit. from: the folder it was called
 * in. 0: that cannot be */
static int test_begins(const char *work, char from[300]) {
  setvbuf(stdout, 0, _IOLBF, 0);
  signal(SIGALRM, at_a_signal);
  signal(SIGSEGV, at_a_signal);
  alarm(120);
  g_main = pthread_self();
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
  __sanitizer_set_report_fd((void *)(intptr_t)dup(2)); /* (a sanitizer's report is not for the player's log) */
#endif
  mkdir(work, 0755);
  if (!getcwd(from, 300) || chdir(work) || !freopen("log.txt", "w", stderr)) {
    printf("no folder %s\n", work);
    return 0;
  }
  fcntl(2, F_SETFL, O_APPEND);
  mkdir("sys", 0755);
  setenv("MDJ_SYSBLOCK", "sys", 1);
  setenv("MDJ_NODEDIR", "nodes", 1);
  return 1;
}

/* the player as its start leaves it: with a screen, its buttons and the jog's ring, and nothing on the deck. settings:
 * a file of --settings', or 0 */
static int unit_begins(const char *settings) {
  A = app_new();
  app_call_t c = {.settings = settings};
  app_ready(A, &c);
  snprintf(A->usb.stick, sizeof A->usb.stick, "stick");
  mkdir("stick", 0755);
  snprintf(A->proc.hb_path, sizeof A->proc.hb_path, "heartbeat");
  if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, g_keyb))
    return 0;
  fcntl(g_keyb[0], F_SETFL, O_NONBLOCK);
  A->ui.out.keyb_fd = g_keyb[0];
  A->ui.out.vfd_fd = -1;
  A->ui.out.usb = MDJ_USB_MSD;
  A->ui.have_out = 1;
  A->inp.unit_type = 0x0d;
  A->inp.npads = mdj_unit_pads(0x0d);
  mdj_keymap_unit(&A->inp.km, 0x0d);
  mdj_led_unit(0x0d);
  A->inp.km_unit = 1;
  mdj_jog_attach(&A->ui.jog, open("ring", O_WRONLY | O_CREAT | O_TRUNC, 0644), 0x0d);
  mdj_fb_t *f = &A->ui.fb;
  f->w = 480;
  f->h = 272;
  f->bpp = 16;
  f->stride = 960;
  f->pages = 1;
  f->len = 480 * 272 * 2;
  f->fd = f->fbuf_fd = -1;
  f->mem = f->map = calloc(f->len, 1);
  mdj_fb_offscreen(f);
  A->ui.have_fb = 1;
  L = (app_loop_t){.kfd = g_keyb[0], .last = g_now};
  A->ui.fb_log_us = A->proc.min_log_us = g_now;
  return 1;
}
#endif
