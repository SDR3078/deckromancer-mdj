/* aulog_test — the real-time audio thread never calls stdio: its lines go to the main loop (release A59, FINDINGS Addendum 82 §3;
 * test player 6c's report, Addendum 80 §6: musl's stdio lock has no priority inheritance, so a lower thread inside a print could hold
 * the SCHED_FIFO audio thread up). src/mdj_player.c included whole, its main renamed. This test stands in, by name, for the calls the
 * player's sources make: every stdio print and the allocator (counted by thread: the audio thread's are the ones that must not happen),
 * the thread's priority (recorded, not set; granted, or refused in [5]), and open, close and ioctl of two PCM paths (a model of the 2.6.31 PCM's queue: blocking
 * writes paced at MDJ_T_SPEED times the rate, DELAY, REWIND, DROP, PREPARE; a write made to fail with EPIPE or EIO; a geometry
 * refused). Every other call goes through.
 *   [1] the ring (mdj_aulog.h): lines taken once, in order; a full ring drops the line at once and counts it, the count said once
 *       with the next lines; a line longer than a slot is cut, its newline kept; one producer and one consumer thread, 20,000 lines:
 *       none lost but those counted, none repeated, in order
 *   [2] the player's audio_thread (src/mdj_player.c) started as main starts it, on the stand-in PCM with a mirror, and driven as the
 *       main loop drives it: its start (the settle signal, the mirror's open, the geometry line), a timed key (the latency line), the
 *       outputs going live, an xrun while live, the step-up (a reopen with 5 periods: first on a node the device guard refuses, the
 *       reopen failing and tried again a second later, then on the PCM), one the driver refuses (6), a write that fails
 *       (the thread ends), its end (the latency summary): no stdio call and no allocator call on its thread (since test player 6f2 with a
 *       per-frame record running all along: its renders counted and its own getrusage once a second, app_fr_ru); every line it made
 *       written by the main loop's own function (app_au_take, on this thread), in the order made, in the words of before (perror's
 *       text for the two failures)
 *   [3] mdj_audio.h's lines on any other thread printed at once, as before (the main thread's open at the start, a line said while
 *       the audio thread runs); since test player 6h the main loop's pass also runs its readers of the words the audio thread writes
 *       (app_out_lead, app_audio_step: au_lat_frames, au_periods_now, au_xrun_seq), every pass, as the main loop does: under
 *       ThreadSanitizer (the whole test, verify.sh's leg 885) their relaxed atomics, where a plain word was a race
 *   [4] a crash (release A59: the independent check's finding 7 on the round's first step, FINDINGS Addendum 82 §19): a child with the
 *       player's crash handler installed as main installs it (app_crash_install, on a stand-in of the control device) and three lines
 *       in the ring, not taken, dies of SIGSEGV: its stderr has the mute's mark first, then the three lines in order, and it died of
 *       the signal (before, the lines were lost: the handler only muted); since test player 6g's fix round (its independent check's L5)
 *       the same child with a line also said under the deck lock (the player's app_mx_lock and app_fprintf: buffered, the lock still
 *       held at the crash): that line after the ring's three, written by the crash handler (app_au_crash)
 *   and since that fix round, once the audio thread of [2] has ended, the deck lock's holder record (mdj_player.c's app_mx_lock,
 *       app_mx_trylock, app_mx_unlock: g_ml_held, g_ml_owner, the buffer g_ml_buf) clear: no holder, nothing waiting; this test's own
 *       locks (cap_from, find, fpcm_fail) take its mutexes with the real calls, not through those wrappers, which keep one record for
 *       the one lock they guard (through them, [5]'s line was lost under qemu-arm in 4 runs of 8: the second trimmed run's one new failure)
 *   [5] (release A60's review, its low L2) the audio thread's SCHED_FIFO refused: thread_prio_audio on a thread standing in for it, the
 *       stand-in's answer EPERM (a run without root): the refusal kept in its word (g_au_fifo, which the device's decoder thread gives its
 *       window: preroll_test [13]), no stdio and no allocator call on it; the main loop's own app_au_rt_say says it once, on its own thread
 *       (twice called). And in [2] the grant kept (1), nothing said
 * usage: aulog_test WORK_DIR [--ring]   (--ring: [1] alone, the ThreadSanitizer leg's run) */
#define _GNU_SOURCE 1                                     /* (as mdj_player.c defines it) */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <assert.h>
#include <time.h>
#include <sched.h>
#include <signal.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <wchar.h>
#include <endian.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/klog.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <linux/fb.h>
#include <sound/asound.h>

#define T_PCM "/aulog_test/pcm_main"                    /* the two PCM paths this test answers for */
#define T_MIR "/aulog_test/pcm_mirror"
#define T_BAD "/aulog_test/pcm_bad"                   /* opens /dev/null, a memory device: the device guard refuses it */
#define MDJ_T_SPEED 8                                   /* the stand-in PCM plays this many times faster than the rate */

/* ---- who calls what: the audio thread under test, as it names itself (t_audio) ---- */
static pthread_t g_t_au; static int g_t_au_set;
static int t_on_au(void){ return __atomic_load_n(&g_t_au_set, __ATOMIC_ACQUIRE) && pthread_equal(pthread_self(), g_t_au); }
static int g_au_stdio, g_au_alloc; static char g_au_first[64];                /* calls made on the audio thread; the first one's name */
static void t_note(int *n, const char *what) { if (!t_on_au()) return; if (__atomic_fetch_add(n, 1, __ATOMIC_RELAXED) == 0 && !g_au_first[0]) snprintf(g_au_first, sizeof g_au_first, "%s", what); }
/* every line written to stderr, in order, and whether the audio thread wrote it (the test's own lock: never on a path it judges) */
#define NCAP 4096
typedef struct { char s[300]; uint8_t by_au; } cap_t;
static cap_t g_cap[NCAP]; static int g_ncap; static pthread_mutex_t g_cap_mx = PTHREAD_MUTEX_INITIALIZER;
static void cap_add(FILE *f, const char *s) { if (f != stderr) return; pthread_mutex_lock(&g_cap_mx);
  if (g_ncap < NCAP) { snprintf(g_cap[g_ncap].s, sizeof g_cap[g_ncap].s, "%s", s); g_cap[g_ncap].by_au = (uint8_t)t_on_au(); g_ncap++; } pthread_mutex_unlock(&g_cap_mx); }
static int t_vfprintf(FILE *f, const char *fmt, va_list ap) { t_note(&g_au_stdio, "vfprintf"); char b[600]; va_list c; va_copy(c, ap); vsnprintf(b, sizeof b, fmt, c); va_end(c); cap_add(f, b); return vfprintf(f, fmt, ap); }
__attribute__((format(printf, 2, 3))) static int t_fprintf(FILE *f, const char *fmt, ...) { t_note(&g_au_stdio, "fprintf"); va_list ap; va_start(ap, fmt); char b[600]; va_list c; va_copy(c, ap); vsnprintf(b, sizeof b, fmt, c); va_end(c); cap_add(f, b); int r = vfprintf(f, fmt, ap); va_end(ap); return r; }
__attribute__((format(printf, 1, 2))) static int t_printf(const char *fmt, ...) { t_note(&g_au_stdio, "printf"); va_list ap; va_start(ap, fmt); int r = vprintf(fmt, ap); va_end(ap); return r; }
static void t_perror(const char *s) { t_note(&g_au_stdio, "perror"); char b[300]; snprintf(b, sizeof b, "%s: %s\n", s, strerror(errno)); cap_add(stderr, b); perror(s); }
static int t_fputs(const char *s, FILE *f) { t_note(&g_au_stdio, "fputs"); cap_add(f, s); return fputs(s, f); }
static int t_puts(const char *s) { t_note(&g_au_stdio, "puts"); return puts(s); }
static int t_fputc(int c, FILE *f) { t_note(&g_au_stdio, "fputc"); return fputc(c, f); }
static int t_putchar(int c) { t_note(&g_au_stdio, "putchar"); return putchar(c); }
static size_t t_fwrite(const void *p, size_t n, size_t m, FILE *f) { t_note(&g_au_stdio, "fwrite"); return fwrite(p, n, m, f); }
static int t_fflush(FILE *f) { t_note(&g_au_stdio, "fflush"); return fflush(f); }
static void *t_malloc(size_t n) { t_note(&g_au_alloc, "malloc"); return malloc(n); }
static void *t_calloc(size_t n, size_t m) { t_note(&g_au_alloc, "calloc"); return calloc(n, m); }
static void *t_realloc(void *p, size_t n) { t_note(&g_au_alloc, "realloc"); return realloc(p, n); }
static void t_free(void *p) { t_note(&g_au_alloc, "free"); free(p); }
static char *t_strdup(const char *s) { t_note(&g_au_alloc, "strdup"); return strdup(s); }
static int g_prio_asked = -1, g_policy_asked = -1;          /* the priority the audio thread asks (recorded: this test runs it at its own) */
static int g_setsched_ret;                                   /* [5]: the answer (0 granted; EPERM refused, as a kernel to a run without root) */
static int t_setsched(pthread_t th, int pol, const struct sched_param *sp) { (void)th; if (t_on_au()) { g_policy_asked = pol; g_prio_asked = sp ? sp->sched_priority : -1; } return g_setsched_ret; }

/* ---- the stand-in PCM: a regular file in WORK_DIR opened for each path, its queue modelled here ---- */
static char g_work[400];
typedef struct { int on, mirror; int64_t queued_x, last_us; unsigned rate, period, bufsize; int fail_next; } fpcm_t;   /* queued_x: frames x MDJ_T_SPEED */
static fpcm_t g_fpcm[1024]; static pthread_mutex_t g_fpcm_mx = PTHREAD_MUTEX_INITIALIZER;
static int g_refuse_periods;                                 /* HW_PARAMS refuses this many periods (EINVAL); set by the main thread, read by the audio
                                                              * thread's ioctl: relaxed atomics (6g's second check's L5) */
static int64_t t_now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }
static void t_sleep_us(long us) { struct timespec r; r.tv_sec = us / 1000000; r.tv_nsec = (us % 1000000) * 1000; while (nanosleep(&r, &r) != 0 && errno == EINTR) {} }
static void fpcm_drain(fpcm_t *p) { int64_t t = t_now_us(); if (p->last_us && p->rate) { int64_t d = (t - p->last_us) * (int64_t)p->rate * MDJ_T_SPEED * MDJ_T_SPEED / 1000000; p->queued_x -= d; if (p->queued_x < 0) p->queued_x = 0; } p->last_us = t; }
static int t_open(const char *path, int flags, ...) { mode_t m = 0; if (flags & O_CREAT) { va_list ap; va_start(ap, flags); m = (mode_t)va_arg(ap, int); va_end(ap); }
  if (!strcmp(path, T_BAD)) return open("/dev/null", flags);
  int mir = !strcmp(path, T_MIR); if (!mir && strcmp(path, T_PCM)) return open(path, flags, m);
  char p[500]; snprintf(p, sizeof p, "%s/aulog_%s", g_work, mir ? "mirror" : "main");
  int fd = open(p, O_RDWR | O_CREAT | (flags & O_NONBLOCK), 0644); if (fd < 0 || fd >= 1024) return -1;
  pthread_mutex_lock(&g_fpcm_mx); memset(&g_fpcm[fd], 0, sizeof g_fpcm[fd]); g_fpcm[fd].on = 1; g_fpcm[fd].mirror = mir; pthread_mutex_unlock(&g_fpcm_mx); return fd; }
static int t_close(int fd) { if (fd >= 0 && fd < 1024) { pthread_mutex_lock(&g_fpcm_mx); g_fpcm[fd].on = 0; pthread_mutex_unlock(&g_fpcm_mx); } return close(fd); }
static struct snd_interval *iv(struct snd_pcm_hw_params *h, int k) { return &h->intervals[k - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL]; }
static int t_ioctl(int fd, unsigned long req, ...) { va_list ap; va_start(ap, req); void *arg = va_arg(ap, void *); va_end(ap);
  if (fd < 0 || fd >= 1024 || !g_fpcm[fd].on) return ioctl(fd, req, arg);
  fpcm_t *p = &g_fpcm[fd];
  if (req == SNDRV_PCM_IOCTL_HW_REFINE) return 0;
  if (req == SNDRV_PCM_IOCTL_HW_PARAMS) { struct snd_pcm_hw_params *h = arg; unsigned per = iv(h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min, n = iv(h, SNDRV_PCM_HW_PARAM_PERIODS)->min, rate = iv(h, SNDRV_PCM_HW_PARAM_RATE)->min;
    if (!p->mirror && (int)n == __atomic_load_n(&g_refuse_periods, __ATOMIC_RELAXED)) { errno = EINVAL; return -1; }
    iv(h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->max = per; iv(h, SNDRV_PCM_HW_PARAM_PERIODS)->max = n; iv(h, SNDRV_PCM_HW_PARAM_RATE)->max = rate;
    iv(h, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min = iv(h, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->max = per * n;
    pthread_mutex_lock(&g_fpcm_mx); p->rate = rate; p->period = per; p->bufsize = per * n; pthread_mutex_unlock(&g_fpcm_mx); return 0; }
  if (req == SNDRV_PCM_IOCTL_SW_PARAMS || req == SNDRV_PCM_IOCTL_HWSYNC || req == SNDRV_PCM_IOCTL_DRAIN) return 0;
  if (req == SNDRV_PCM_IOCTL_PREPARE || req == SNDRV_PCM_IOCTL_DROP) { pthread_mutex_lock(&g_fpcm_mx); p->queued_x = 0; p->last_us = 0; pthread_mutex_unlock(&g_fpcm_mx); return 0; }
  if (req == SNDRV_PCM_IOCTL_DELAY) { pthread_mutex_lock(&g_fpcm_mx); fpcm_drain(p); *(snd_pcm_sframes_t *)arg = (snd_pcm_sframes_t)(p->queued_x / MDJ_T_SPEED); pthread_mutex_unlock(&g_fpcm_mx); return 0; }
  if (req == SNDRV_PCM_IOCTL_REWIND) { snd_pcm_uframes_t *r = arg; pthread_mutex_lock(&g_fpcm_mx); fpcm_drain(p); int64_t q = p->queued_x / MDJ_T_SPEED; if ((int64_t)*r > q) *r = (snd_pcm_uframes_t)q; p->queued_x -= (int64_t)*r * MDJ_T_SPEED; pthread_mutex_unlock(&g_fpcm_mx); return 0; }
  if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) { struct snd_xferi *x = arg; int nb = (fcntl(fd, F_GETFL) & O_NONBLOCK) != 0;
    pthread_mutex_lock(&g_fpcm_mx); int f = p->fail_next; p->fail_next = 0; pthread_mutex_unlock(&g_fpcm_mx);
    if (f) { errno = f; return -1; }
    for (;;) { pthread_mutex_lock(&g_fpcm_mx); fpcm_drain(p); int room = p->bufsize && (p->queued_x / MDJ_T_SPEED) + (int64_t)x->frames <= (int64_t)p->bufsize;
      if (room) { p->queued_x += (int64_t)x->frames * MDJ_T_SPEED; x->result = (snd_pcm_sframes_t)x->frames; } pthread_mutex_unlock(&g_fpcm_mx);
      if (room) return 0;
      if (nb) { errno = EAGAIN; return -1; }
      t_sleep_us(200); } }
  errno = ENOTTY; return -1; }
static int t_out_ioctl(int fd, unsigned long cmd, unsigned long arg) { (void)fd; (void)cmd; (void)arg; return 0; }   /* the outputs' four ioctls (mdj_out_ioctl) */

#define fprintf(...) t_fprintf(__VA_ARGS__)
#define printf(...) t_printf(__VA_ARGS__)
#define vfprintf(...) t_vfprintf(__VA_ARGS__)
#define perror(s) t_perror(s)
#define fputs(s, f) t_fputs(s, f)
#define puts(s) t_puts(s)
#undef putc
#undef fputc
#undef putchar
#define putc(c, f) t_fputc(c, f)
#define fputc(c, f) t_fputc(c, f)
#define putchar(c) t_putchar(c)
#define fwrite(p, n, m, f) t_fwrite(p, n, m, f)
#define fflush(f) t_fflush(f)
#define malloc(n) t_malloc(n)
#define calloc(n, m) t_calloc(n, m)
#define realloc(p, n) t_realloc(p, n)
#define free(p) t_free(p)
#define strdup(s) t_strdup(s)
#define pthread_setschedparam(t, p, s) t_setsched(t, p, s)
#define open(...) t_open(__VA_ARGS__)
#define close(fd) t_close(fd)
#define ioctl(...) t_ioctl(__VA_ARGS__)
#define main mdj_player_main
#include "mdj_player.c"
#undef main
#undef fprintf
#undef printf
#undef vfprintf
#undef perror
#undef fputs
#undef puts
#undef putc
#undef fputc
#undef putchar
#undef fwrite
#undef fflush
#undef malloc
#undef calloc
#undef realloc
#undef free
#undef strdup
#undef open
#undef close
#undef ioctl

static int fails = 0, oks = 0;
#define CHECK(cond, msg, ...) do { if (cond) { printf("  ok   " msg "\n", ##__VA_ARGS__); oks++; } else { printf("  FAIL " msg "\n", ##__VA_ARGS__); fails++; } } while (0)

/* ---- [1] the ring ---- */
#ifdef MDJ_AULOG_H
/* (test player 6g's fix round: the test's own locks below, its captured lines' and its stand-in PCM's, are taken with the real calls,
 * (pthread_mutex_lock)(...), not through the player's deck-lock wrappers, which since 6g keep one holder record for the one lock they
 * guard: through them, this thread's lock of g_cap_mx raced the audio thread's trylock of the deck lock, a holder stayed recorded
 * once both were let go, and the main loop's later lines waited in the buffer for good, [5]'s among them, under qemu-arm 4 runs of 8) */
static int cap_from(int from, const char *s) { (pthread_mutex_lock)(&g_cap_mx); int r = -1; for (int i = from; i < g_ncap && r < 0; i++) if (strstr(g_cap[i].s, s)) r = i; (pthread_mutex_unlock)(&g_cap_mx); return r; }
static mdj_aulog_t g_r2; static volatile int g_r2_done; static long g_r2_got, g_r2_bad, g_r2_last = -1;
static void *r2_prod(void *x) { (void)x; for (long i = 0; i < 20000; i++) { mdj_aulog_put(&g_r2, "line %ld\n", i); if ((i & 255) == 0) sched_yield(); }
  __atomic_store_n(&g_r2_done, 1, __ATOMIC_RELEASE); return 0; }
static void ring_tests(void) {
  printf("[1] the ring (mdj_aulog.h)\n");
  static mdj_aulog_t l; FILE *f = stderr; int c0 = g_ncap;
  for (int i = 0; i < 5; i++) mdj_aulog_put(&l, "ring a %d\n", i);
  int n = mdj_aulog_take(&l, f), inorder = 1; for (int i = 0; i < 5; i++) { char w[32]; snprintf(w, sizeof w, "ring a %d\n", i); if (c0 + i >= g_ncap || strcmp(g_cap[c0 + i].s, w)) inorder = 0; }
  CHECK(n == 5 && g_ncap == c0 + 5 && inorder && mdj_aulog_take(&l, f) == 0, "5 lines put, taken once each and in order (%d taken)", n);
  int full = 0, refused = 0; c0 = g_ncap;
  for (int i = 0; i < 20; i++) { if (mdj_aulog_put(&l, "ring b %d\n", i) == 0) full++; else refused++; }
  n = mdj_aulog_take(&l, f); int said = cap_from(c0, "audio: 4 line(s) of the audio thread's log dropped");
  int ok16 = 1; for (int i = 0; i < 16; i++) { char w[32]; snprintf(w, sizeof w, "ring b %d\n", i); if (c0 + i >= g_ncap || strcmp(g_cap[c0 + i].s, w)) ok16 = 0; }
  int c1 = g_ncap; int n2 = mdj_aulog_take(&l, f);
  CHECK(full == (int)MDJ_AULOG_SLOTS && refused == 4 && n == 16 && ok16 && said == c0 + 16 && n2 == 0 && g_ncap == c1,
        "a full ring: 20 put without a take, 16 kept and 4 refused at once; the take writes the 16, then says 4 dropped, once (%d/%d, %d taken)", full, refused, n);
  char big[600]; memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = 0; c0 = g_ncap;
  mdj_aulog_put(&l, "%s\n", big); mdj_aulog_take(&l, f);
  size_t bl = c0 < g_ncap ? strlen(g_cap[c0].s) : 0;
  CHECK(bl == MDJ_AULOG_LEN - 1 && g_cap[c0].s[bl - 1] == '\n' && g_cap[c0].s[bl - 2] == 'x', "a line longer than a slot cut to %u bytes, its newline kept (%zu)", MDJ_AULOG_LEN - 1, bl);
  /* two threads: what the consumer takes is in order, none repeated, and taken + dropped = put */
  pthread_t th; FILE *nul = fopen("/dev/null", "w"); if (!nul) { printf("  FAIL /dev/null\n"); fails++; return; }
  pthread_create(&th, 0, r2_prod, 0);
  for (;;) { int done = __atomic_load_n(&g_r2_done, __ATOMIC_ACQUIRE);
    uint32_t tail = __atomic_load_n(&g_r2.tail, __ATOMIC_RELAXED), head = __atomic_load_n(&g_r2.head, __ATOMIC_ACQUIRE);
    for (; tail != head; tail++) { long v = -1; if (sscanf(g_r2.line[tail & (MDJ_AULOG_SLOTS - 1)], "line %ld", &v) != 1 || v <= g_r2_last) g_r2_bad++; else g_r2_last = v; g_r2_got++;
      __atomic_store_n(&g_r2.tail, tail + 1, __ATOMIC_RELEASE); }
    if (done && __atomic_load_n(&g_r2.head, __ATOMIC_ACQUIRE) == tail) break;
    if ((g_r2_got & 7) == 0) sched_yield(); }
  pthread_join(th, 0); uint32_t dr = __atomic_load_n(&g_r2.dropped, __ATOMIC_RELAXED); fclose(nul);
  CHECK(g_r2_bad == 0 && g_r2_got + (long)dr == 20000 && g_r2_got >= 16, "one producer and one consumer thread, 20,000 lines: %ld taken in order, none repeated, %u dropped and counted", g_r2_got, dr);
}
#endif

/* ---- [4]: a crash ---- */
static int crash_ioctl(int fd, unsigned long cmd, unsigned long arg) { (void)fd;    /* the control device's mute, marked on stderr */
  if (cmd == MDJ_IOCTL_EXT_MUTE && arg == 1) { ssize_t w = write(2, "mute\n", 5); (void)w; } return 0; }
static int crash_case(char *buf, size_t cap, int *how, int deck) {   /* the child's stderr in buf; 1 if it died of SIGSEGV. deck: (test player 6g's
                                                                                    * fix round) a line said under the deck lock too, not written yet */
#ifdef MDJ_CRASH_FLUSH_HOOK
  int pp[2]; buf[0] = 0; *how = 0; if (pipe(pp)) return 0;
  fflush(stdout); pid_t pid = fork(); if (pid < 0) return 0;
  if (pid == 0) { struct rlimit nocore = {0, 0}; setrlimit(RLIMIT_CORE, &nocore);   /* the crash is the test: no core file */
    dup2(pp[1], 2); close(pp[0]); close(pp[1]);
    g_au_self = pthread_self(); __atomic_store_n(&g_au_self_set, 1, __ATOMIC_RELEASE);   /* this thread stands in for the audio thread */
    app_au_say("audio: crash line 1\n"); app_au_say("audio: crash line 2 (%d)\n", 2); app_au_say("audio: crash line 3\n");
    static pthread_mutex_t dm = PTHREAD_MUTEX_INITIALIZER; if (deck) { app_mx_lock(&dm); app_fprintf(stderr, "deck: a line said under the deck lock (%d)\n", 4); }   /* (the player's
                                                                                    * own lock and print: held, the line buffered, crashed before the unlock) */
    mdj_out_t o; memset(&o, 0, sizeof o); o.keyb_fd = -1; o.vfd_fd = -1; o.ioctl_fn = crash_ioctl; app_crash_install(&o);
    raise(SIGSEGV); _exit(0); }
  close(pp[1]); size_t got = 0; ssize_t r; while (got + 1 < cap && (r = read(pp[0], buf + got, cap - 1 - got)) > 0) got += (size_t)r;
  buf[got] = 0; close(pp[0]); int st = 0; waitpid(pid, &st, 0); *how = WIFSIGNALED(st) ? WTERMSIG(st) : -WEXITSTATUS(st);
  return WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV;
#else
  (void)cap; (void)deck; buf[0] = 0; *how = 0; return 0;
#endif
}

/* ---- [2] and [3]: the player's audio thread ---- */
static void *t_audio(void *arg) { g_t_au = pthread_self(); __atomic_store_n(&g_t_au_set, 1, __ATOMIC_RELEASE); return audio_thread(arg); }
static void *t_prio(void *arg) { (void)arg; g_t_au = pthread_self(); __atomic_store_n(&g_t_au_set, 1, __ATOMIC_RELEASE); thread_prio_audio(); return 0; }   /* [5]: the audio thread's first call */
static void take(void) {
#ifdef MDJ_AULOG_H
  app_au_take();                                                     /* the main loop's own function, as it runs once a pass */
#endif
}
static int find(int from, const char *s) { (pthread_mutex_lock)(&g_cap_mx); int r = -1; for (int i = from; i < g_ncap && r < 0; i++) if (strstr(g_cap[i].s, s)) r = i; (pthread_mutex_unlock)(&g_cap_mx); return r; }
/* (test player 6h; 6g's fresh look, CHECK3_6G.md's L-b) the main loop's own readers of the words the audio thread writes, as it runs them each
 * pass: app_out_lead (au_lat_frames; au_periods_now with audio_rewind on) and app_audio_step (au_xrun_seq, au_periods_now; its step-up held off
 * by a step "just made", so its one line says so: the test's own step-up follows), on this thread while the audio thread runs (ThreadSanitizer:
 * relaxed atomics on both sides, a race before) */
static app_t *g_main_app; static int g_readers;
static void readers(void) { if (!g_main_app) return; (void)app_out_lead(g_main_app); app_audio_step(g_main_app, now_us()); g_readers++; }
/* the main loop's pass, every 2 ms, until a line with s shows after line from (or the time runs out); its index, or -1 */
static int wait_for(int from, const char *s, int ms) { for (int t = 0; t < ms; t += 2) { take(); readers(); int i = find(from, s); if (i >= 0) return i; t_sleep_us(2000); } take(); return find(from, s); }
static void fpcm_fail(int fd, int e) { (pthread_mutex_lock)(&g_fpcm_mx); g_fpcm[fd].fail_next = e; (pthread_mutex_unlock)(&g_fpcm_mx); }

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: aulog_test WORK_DIR [--ring]\n"); return 2; }
  alarm(120);                                                       /* a run that hangs (a ring that waits) ends here, failing (it takes ~2 s) */
  setvbuf(stdout, 0, _IOLBF, 0); snprintf(g_work, sizeof g_work, "%s", argv[1]);
  int ring_only = argc > 2 && !strcmp(argv[2], "--ring");
#ifdef MDJ_AULOG_H
  ring_tests();
#else
  printf("  FAIL [1] no mdj_aulog.h in this player: no hand-off\n"); fails++;
#endif
  if (ring_only) { printf(fails ? "FAILED: %d failure(s)\n" : "PASSED: %d failure(s)\n", fails); return fails ? 1 : 0; }

  printf("[2] the player's audio thread on a stand-in PCM, driven as the main loop drives it\n");
  app_t *a = calloc(1, sizeof *a); a->run = 1;
  { pthread_mutexattr_t at; pthread_mutexattr_init(&at);
#if defined(PTHREAD_PRIO_INHERIT) || defined(__GLIBC__)
    pthread_mutexattr_setprotocol(&at, PTHREAD_PRIO_INHERIT);
#endif
    if (pthread_mutex_init(&a->mx, &at) != 0) pthread_mutex_init(&a->mx, 0); pthread_mutexattr_destroy(&at); }
  mdj_settings_defaults(&a->set); a->set.audio_rewind = 1; a->set.audio_tune = 1; a->ev_key = -1;
  memset(&a->out, 0, sizeof a->out); a->out.keyb_fd = -1; a->out.vfd_fd = -1; a->out.ioctl_fn = t_out_ioctl; a->out.muted = 1; a->have_out = 1;
  snprintf(g_pcm, sizeof g_pcm, "%s", T_PCM); snprintf(g_pcm2, sizeof g_pcm2, "%s", T_MIR);
  int c0 = g_ncap;
  int op = mdj_alsa_open(&g_alsa, g_pcm, 44100, (unsigned)a->set.audio_period, (unsigned)a->set.audio_periods);   /* main's open, on this thread */
  int i_open = find(c0, "pcm: " T_PCM " rate=44100 period=256 buffer=1024 (23.2 ms latency)\n");
  CHECK(op == 0 && i_open >= 0 && !g_cap[i_open].by_au, "[3] the main thread's open says its line at once, as before: \"pcm: %s rate=44100 period=256 buffer=1024 (23.2 ms latency)\"", T_PCM);
  memset((void *)g_fr_ru, 0, sizeof g_fr_ru); __atomic_store_n(&g_fr_on, 1, __ATOMIC_RELAXED);   /* (test player 6f2: a per-frame record running) */
  a->au_step_us = now_us() + 3600000000LL; g_main_app = a;                                 /* (6h: the readers each pass; the step-up "just made") */
  int tr = mdj_thread_start(&a->au_th, t_audio, a);                                       /* as main starts it */
  int i_mir = wait_for(c0, "audio: mirror " T_MIR " open\n", 20000);
  int i_geo = wait_for(c0, "audio: 256 x 4 (23.2 ms), rewind on jumps ON, self-tuning on\n", 20000);
  int i_sayd = -1;
#ifdef MDJ_AULOG_H
  { int c1 = g_ncap; app_au_say("aulog_test: a line said on the main thread while the audio thread runs\n"); i_sayd = find(c1, "aulog_test: a line said on the main thread");   /* found before any take */ }
#endif
  CHECK(i_sayd >= 0 && !g_cap[i_sayd].by_au, "[3] a line said on the main thread while the audio thread runs is printed at once, not handed off");
  /* a timed key, as the main loop stamps one */
  pthread_mutex_lock(&a->mx); a->ev_t_us = now_us(); a->ev_gap_us = 0; a->ev_key = K_PLAY; a->ev_seq++; pthread_mutex_unlock(&a->mx);
  char lat[64]; snprintf(lat, sizeof lat, "latency: %s -> DAC ", mdj_key_names[K_PLAY]);
  int i_lat = wait_for(c0, lat, 20000);
  int i_live1 = wait_for(c0, "audio: outputs live\n", 20000);
  /* an xrun while live */
  fpcm_fail(g_alsa.fd, EPIPE);
  int i_xrun = wait_for(c0, "audio: xrun -> muted, live again after 13230 clean frames\n", 20000);
  int i_live2 = i_xrun >= 0 ? wait_for(i_xrun, "audio: outputs live\n", 20000) : -1;
  /* the main loop's step-up: one more period, first on a node the device guard refuses (its line; the reopen fails, tried again in 1 s),
   * then on the PCM (the node's name put back while the thread sleeps its second) */
  snprintf(g_pcm, sizeof g_pcm, "%s", T_BAD); __atomic_store_n(&a->au_periods_want, 5, __ATOMIC_RELAXED);   /* (as the main loop's app_audio_step writes it) */
  int i_bad = wait_for(c0, T_BAD ": char device 1:", 20000);
  int i_fail = wait_for(c0, "audio: reopen with 256 x 5 FAILED (", 20000);
  snprintf(g_pcm, sizeof g_pcm, "%s", T_PCM);
  int i_pcm5 = wait_for(c0, "pcm: " T_PCM " rate=44100 period=256 buffer=1280 (29.0 ms latency)\n", 20000);
  int i_re5 = wait_for(c0, "audio: reopened with 256 x 5 (29.0 ms)\n", 20000);
  int i_live3 = i_re5 >= 0 ? wait_for(i_re5, "audio: outputs live\n", 20000) : -1;
  /* a geometry the driver refuses */
  __atomic_store_n(&g_refuse_periods, 6, __ATOMIC_RELAXED); __atomic_store_n(&a->au_periods_want, 6, __ATOMIC_RELAXED);
  int i_hwp = wait_for(c0, "pcm hw_params: ", 20000);
  int i_ref = wait_for(c0, "audio: 6 periods refused by the driver, back on 256 x 5\n", 20000);
  int i_live4 = i_ref >= 0 ? wait_for(i_ref, "audio: outputs live\n", 20000) : -1;
  /* a write that fails: the thread ends, its summary last */
  fpcm_fail(g_alsa.fd, EIO);
  int i_wr = wait_for(c0, "pcm writei: ", 20000);
  int i_sum = wait_for(c0, "latency: 1 timed events: min ", 20000);
  if (tr == 0) pthread_join(a->au_th, 0);
  g_main_app = 0;
  { int held = g_ml_held, mine = pthread_equal(g_ml_owner, pthread_self()) != 0, none = pthread_equal(g_ml_owner, (pthread_t)0) != 0; uint32_t wn = g_ml_n, wl = g_ml_lost;
    CHECK(held == 0 && none && wn == 0 && wl == 0, "(test player 6g's fix round) the audio thread ended: the deck lock's holder record clear (held %d, a holder %s, %u bytes "
          "and %u lines waiting in its buffer), so a line the main loop says next is printed at once; the test's own locks taken with the real calls, not through "
          "the player's deck-lock wrappers (through them its find raced the audio thread's trylock and left a holder recorded under qemu-arm: [5]'s line lost, 4 runs of 8)",
          held, none ? "none" : (mine ? "this thread" : "another thread"), wn, wl); }
  __atomic_store_n(&g_fr_on, 0, __ATOMIC_RELAXED); uint32_t anv = __atomic_load_n(&g_fr_ru[1][1], __ATOMIC_RELAXED), arn = __atomic_load_n(&g_fr_au.renders, __ATOMIC_RELAXED);
  take();
  free(a);
  /* the order the events force (the latency line comes after the geometry line and before the summary; it may come before or after
   * the outputs go live, as the thread's periods and this loop's passes fall) */
  int all[] = { i_mir, i_geo, i_live1, i_xrun, i_live2, i_bad, i_fail, i_pcm5, i_re5, i_live3, i_hwp, i_ref, i_live4, i_wr, i_sum };
  const char *what[] = { "the mirror's open", "the geometry line", "outputs live", "the xrun", "live again", "the device guard's refusal",
    "the failed reopen", "the reopen's pcm line",
    "reopened with 5", "live again", "pcm hw_params' error", "6 refused", "live again", "pcm writei's error", "the latency summary" };
  int seen = i_lat >= 0, order = i_lat > i_geo && i_lat < i_sum, bymain = i_lat < 0 || !g_cap[i_lat].by_au; const char *miss = i_lat < 0 ? "the latency line" : "";
  for (unsigned k = 0; k < sizeof all / sizeof *all; k++) { if (all[k] < 0) { if (seen) miss = what[k]; seen = 0; continue; } if (g_cap[all[k]].by_au) bymain = 0; if (k && all[k - 1] >= 0 && all[k] <= all[k - 1]) order = 0; }
  int i_mpcm = find(c0, "pcm: " T_MIR " rate=44100 period=256 buffer=2048 (46.4 ms latency)\n");
  CHECK(tr == 0 && seen, "the audio thread's 16 events all made their lines: its start (the mirror, the geometry), a timed key, live, an xrun, live, the step-up to 5 (the guard's refusal, the reopen failed, then done), live, 6 refused, live, a failed write, its summary%s%s", seen ? "" : "; missing: ", miss);
  CHECK(order, "its lines in the order it made them");
  CHECK(g_au_stdio == 0, "no stdio call on the audio thread (%d%s%s)", g_au_stdio, g_au_first[0] ? ", the first: " : "", g_au_first);
  CHECK(g_au_alloc == 0, "no allocator call on the audio thread (%d)", g_au_alloc);
  CHECK(anv > 0 && arn > 0, "(test player 6f2) over all of it a per-frame record running: the audio thread's renders counted (%u) and its own counts read by it once a second after it lets the deck lock go, and stored (%u voluntary context switches so far): the two checks above over that", arn, anv);
  int nau = 0; for (int i = c0; i < g_ncap; i++) nau += g_cap[i].by_au;
  CHECK(seen && bymain && nau == 0 && i_mpcm >= 0 && !g_cap[i_mpcm].by_au, "every one of them written by the main loop's own function, none by the audio thread (%d lines written on it)", nau);
  char w_hwp[200], w_wr[200]; snprintf(w_hwp, sizeof w_hwp, "pcm hw_params: %s\n", strerror(EINVAL)); snprintf(w_wr, sizeof w_wr, "pcm writei: %s\n", strerror(EIO));
  char w_fail[200]; snprintf(w_fail, sizeof w_fail, "audio: reopen with 256 x 5 FAILED (%s), retrying in 1 s\n", strerror(EACCES));
  CHECK(i_bad >= 0 && strstr(g_cap[i_bad].s, ", a memory device: refused, nothing written to it\n") && i_fail >= 0 && !strcmp(g_cap[i_fail].s, w_fail),
        "the device guard's refusal and the failed reopen in the words of before (\"%s: char device 1:3, a memory device: refused, ...\"; the reopen's line ending \"(%s), retrying in 1 s\")", T_BAD, strerror(EACCES));   /* (no FAIL in an ok line: the leg greps for it) */
  CHECK(i_hwp >= 0 && !strcmp(g_cap[i_hwp].s, w_hwp) && i_wr >= 0 && !strcmp(g_cap[i_wr].s, w_wr),
        "the two failures in perror's words: \"pcm hw_params: %s\", \"pcm writei: %s\"", strerror(EINVAL), strerror(EIO));
  const char *lq = i_lat >= 0 ? strstr(g_cap[i_lat].s, " ms (+ up to 0.0 ms poll gap before the read; queued ") : 0; long qn = -1; char tail[16] = "";
  if (lq) sscanf(lq, " ms (+ up to 0.0 ms poll gap before the read; queued %ld%15[^\n]", &qn, tail);
  CHECK(lq && qn >= 0 && !strcmp(tail, " fr)") && i_sum >= 0 && strstr(g_cap[i_sum].s, "; 0 rewinds; 1 xruns\n"),
        "the latency line and the summary in the words of before (\"... poll gap before the read; queued N fr)\": no \"fr0)\" since release A59; \"...; 0 rewinds; 1 xruns\"): \"%s\"", tail);
  CHECK(find(c0, "line(s) of the audio thread's log dropped") < 0, "nothing dropped while the main loop took the lines every pass");
  { int i_step = find(c0, "audio: xrun while live at 256 x 4 (within 10 s of the last step)\n");
    CHECK(g_readers > 100 && i_step > i_xrun && !g_cap[i_step].by_au, "(test player 6h) the main loop's readers of the audio thread's words ran every pass meanwhile, %d passes (app_out_lead; app_audio_step, which saw the xrun "
          "and said so on this thread, its step-up held off): the race detector, the whole test under it, sees their relaxed atomics (a plain word there: its report)", g_readers); }
  CHECK(g_policy_asked == SCHED_FIFO && g_prio_asked == MDJ_AUDIO_PRIO, "the thread asked SCHED_FIFO %d as before (recorded, not set: %d %d)", MDJ_AUDIO_PRIO, g_policy_asked, g_prio_asked);
  { int c2 = g_ncap; app_au_rt_say(); int v = __atomic_load_n(&g_au_fifo, __ATOMIC_RELAXED);
    CHECK(v == 1 && find(c0, "SCHED_FIFO") < 0 && find(c2, "SCHED_FIFO") < 0, "(release A60's review, its low L2) the grant kept in the audio thread's word (%d: granted), which the device's decoder thread gives its window (dec_thread): its cue parts resized as before; the main loop's app_au_rt_say says nothing", v); }
  printf("[4] a crash: the lines the main loop has not taken, written out after the mute\n");
  { static char cb[4096]; int how = 0, died = crash_case(cb, sizeof cb, &how, 0);
    const char *want = "mute\naudio: crash line 1\naudio: crash line 2 (2)\naudio: crash line 3\n"; size_t wl = strlen(want);
    int got = !strncmp(cb, want, wl) && (!cb[wl] || !strncmp(cb + wl, "qemu: uncaught target signal 11 ", 32));   /* (qemu-user's own line when its guest dies of a signal) */
    CHECK(died && got, "a child with the player's crash handler (app_crash_install) and three lines in the ring dies of SIGSEGV (%d) with the mute first, then the three lines, in order, on its stderr (%zu bytes%s)",
          how, strlen(cb), got ? "" : (strncmp(cb, "mute\n", 5) ? ": no mute first" : ": the lines missing or out of order"));
    /* (test player 6g's fix round, its independent check's L5: the crash handler's write of the lines said under the deck lock had no test) */
    died = crash_case(cb, sizeof cb, &how, 1); const char *want2 = "mute\naudio: crash line 1\naudio: crash line 2 (2)\naudio: crash line 3\ndeck: a line said under the deck lock (4)\n"; wl = strlen(want2);
    got = !strncmp(cb, want2, wl) && (!cb[wl] || !strncmp(cb + wl, "qemu: uncaught target signal 11 ", 32));
    CHECK(died && got, "(test player 6g) the same child with a line also said under the deck lock (app_mx_lock, app_fprintf: buffered, not written yet) dies of SIGSEGV (%d) with the mute, the ring's three lines, then that line on its stderr, written by the crash handler (%zu bytes%s)",
          how, strlen(cb), got ? "" : ": the deck lock's line missing, or the order wrong"); }
  printf("[5] the audio thread's SCHED_FIFO refused (release A60's review, its low L2)\n");
  { int st0 = g_au_stdio, al0 = g_au_alloc, c3 = g_ncap; pthread_t th; g_setsched_ret = EPERM;
    int tr2 = pthread_create(&th, 0, t_prio, 0); if (tr2 == 0) pthread_join(th, 0); g_setsched_ret = 0;
    int v = __atomic_load_n(&g_au_fifo, __ATOMIC_RELAXED); int st1 = g_au_stdio - st0, al1 = g_au_alloc - al0;
    CHECK(tr2 == 0 && v == -EPERM && st1 == 0 && al1 == 0 && find(c3, "SCHED_FIFO") < 0, "thread_prio_audio on a thread standing in for the audio thread, its request refused (EPERM, as a run without root): the refusal kept in its word (%d), so the decoder frees no cue part's buffer (preroll_test [13]); no stdio (%d) and no allocator call (%d) on it, nothing said by it", v, st1, al1);
    app_au_rt_say(); app_au_rt_say();
    char want[300]; snprintf(want, sizeof want, "audio: SCHED_FIFO %d refused (%s): the cue parts stay 0.544 s, no buffer it reads is freed (SAFETY D5)\n", MDJ_AUDIO_PRIO, strerror(EPERM));
    int i = find(c3, "SCHED_FIFO"), n = 0; for (int k = c3; k < g_ncap; k++) n += strstr(g_cap[k].s, "SCHED_FIFO") != 0;
    CHECK(i >= 0 && n == 1 && !g_cap[i].by_au && !strcmp(g_cap[i].s, want), "the main loop's own function (app_au_rt_say, called twice on this thread) says it once (%d line%s), never the audio thread: \"audio: SCHED_FIFO %d refused (%s): the cue parts stay 0.544 s, ...\"", n, n == 1 ? "" : "s", MDJ_AUDIO_PRIO, strerror(EPERM)); }
  printf(fails ? "FAILED: %d failure(s)\n" : "PASSED: %d failure(s)\n", fails);
  return fails ? 1 : 0;
}
