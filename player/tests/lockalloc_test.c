/* lockalloc_test — nothing is allocated or freed while the deck lock is held (release A59's second step, FINDINGS
 * Addendum 82 §10; the ninth review's player-1, Addendum 58 §19; DECISIONS Q49, Q57, Q157, Q196). The audio thread
 * takes the deck lock every period, a priority-inheriting mutex: a holder that called the allocator while another
 * thread sat preempted inside zig's spinning allocator lock spun there at the audio thread's priority, and the audio
 * stalled until the kernel's RT throttle let that thread run (1.1-2.2 s on the ninth review's verifier's model). The
 * player (src/mdj_player.c included whole, its main renamed) is built here with two hooks:
 *  - its one mutex, the deck lock: every pthread_mutex_lock, _trylock (when it takes the lock) and _unlock keeps a
 *    count, per thread, of the locks the thread holds (the 1 ms reader's and the jog recorder's through their mutex
 *    pointer, mdj_reader.h, mdj_jogrec.h);
 *  - its allocator: every call its own sources make (malloc, calloc, realloc, free, strdup, fopen, fdopen, fopencookie,
 *    fclose, opendir, closedir, realpath, mmap, munmap, pthread_create, pthread_join: stdio's FILE, a folder's stream,
 *    a thread's stack are the allocator's too) is counted, and the ones made by a thread holding the deck lock counted
 *    apart, the first eight with their file and line. (What the C library allocates inside a function it does not show,
 *    printf on musl none, is not seen.)
 *   lockalloc_test --unit TESTDATA_DIR  the paths the ninth review's verifier named, one by one, on the synthetic track
 *                                       and libraries made in memory (no stick): [0] the hooks count (an allocation and
 *                                       a free under the lock, the test's own) and reach the player (its loads lock and
 *                                       allocate); [1] a track unloaded by the next load and at the end (app_unload:
 *                                       the deck and its stretcher's buffers); [2] the LINK library arriving over the
 *                                       one browsed, and arriving unchanged (app_link_poll: the old copy, the browser's
 *                                       reset, the log line's /proc read); [3] the stick pulled with its library and a
 *                                       playlist open (app_stick_gone); [4] the drain's keys: BROWSE into a playlist
 *                                       (its list's index the first time), BACK, SORT, then BACK and MENU out of the
 *                                       LINK player's list (app_link_leave); [5] the LINK player falling silent while
 *                                       its list is browsed (app_sync_step's leave) — in each, no allocator call under
 *                                       the lock, and the work done (the frees made after it);
 *                                       [6] the playlist's index cannot be allocated (the hook's calloc of
 *                                       MDJ_BROWSE_MAX entries fails): BROWSE refused, its line said once and with the
 *                                       deck lock let go (release A59's fourth step, FINDINGS Addendum 82 §23: stdio's
 *                                       lock has no priority inheritance; the line is the one print under the deck lock
 *                                       the second step had added, the second independent check's low)
 *                                       [7] (test player 6g, FINDINGS Addendum 90 §2; DECISIONS Q199's second item) the
 *                                       main loop's lines made with the deck lock held: MASTER TEMPO on, the hot cue
 *                                       bank flipped, TEMPO RANGE's toast and MASTER TEMPO off, each acted on under the
 *                                       lock: their lines out in order, none printed with the lock held (every stdio
 *                                       output call of the player's sources hooked), none written from the player's
 *                                       shared buffer after the unlock (a copy made under the lock is); and none in
 *                                       [1]-[6]
 *                                       [8] (test player 6i, FINDINGS Addendum 96 §6; DECISIONS Q274) no library sorted
 *                                       with the deck lock held over [2]-[6] (qsort hooked as the allocator is: the
 *                                       second unit's xrun came with the other player's library, sorted under the lock
 *                                       as it arrived, longer than the audio buffer holds); since test player 6i [2]
 *                                       the library arriving while the LINK source is picked (a job never picks it),
 *                                       [4] BACK twice to the source's top, BROWSE into TRACK, SORT, then BACK and MENU
 *                                       staying on the LINK player's stick and USB leaving it (app_src), [5] the LINK
 *                                       player silent: the source stays, the library kept, a probe unanswered makes it
 *                                       LINK LOST (app_link_auto) — 17 checks (16 until 6i)
 *   lockalloc_test --sim ARGS...        the player's own main on --sim and these arguments (a sim session: its loads,
 *                                       LINK, USB, keys, shots, cue events, its end), then the counts: no allocator
 *                                       call under the lock, since test player 6g no stdio print with it held, since
 *                                       test player 6i no library sorted with it held (the LINK session's library:
 *                                       app_link_poll sorted it under the lock before), the session's exit 0
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1. Before this
 * round's fix: [1]-[5] and every sim session fail (app_unload, app_link_poll, app_link_leave, app_stick_gone, the
 * drain's BROWSE, the sim's SHOT, HOT, MEM and JOGFILE). */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdarg.h>
#include <signal.h>
#include <dirent.h>
#include <limits.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* ---- the hooks: the deck lock held per thread, the allocator's calls counted ---- */
static __thread int la_held;                   /* the deck locks this thread holds */
static int la_n, la_calls, la_locks, la_frees; /* (atomic) under the lock; all calls; locks taken; frees anywhere */
static char la_first[8][120];

static void la_note(const char *what, const char *file, int line) {
  __atomic_fetch_add(&la_calls, 1, __ATOMIC_RELAXED);
  if (la_held > 0) {
    int k = __atomic_fetch_add(&la_n, 1, __ATOMIC_RELAXED);
    if (k < 8)
      snprintf(la_first[k], sizeof la_first[k], "%s at %s:%d", what, file, line);
  }
}

static int la_lock(pthread_mutex_t *m) {
  int r = pthread_mutex_lock(m);
  if (!r) {
    la_held++;
    __atomic_fetch_add(&la_locks, 1, __ATOMIC_RELAXED);
  }
  return r;
}

static int la_trylock(pthread_mutex_t *m) {
  int r = pthread_mutex_trylock(m);
  if (!r) {
    la_held++;
    __atomic_fetch_add(&la_locks, 1, __ATOMIC_RELAXED);
  }
  return r;
}

static int la_unlock(pthread_mutex_t *m) {
  la_held--;
  return pthread_mutex_unlock(m);
}

static void *la_malloc(size_t n, const char *f, int l) {
  la_note("malloc", f, l);
  return malloc(n);
}

static size_t la_fail_n;             /* [6]: a calloc of this many entries fails */
static int la_oom_said, la_oom_held; /* [6]: the browser's no-memory line, said; said with the deck lock held */

static void *la_calloc(size_t n, size_t m, const char *f, int l) {
  la_note("calloc", f, l);
  return la_fail_n && n == la_fail_n ? NULL : calloc(n, m);
}

/* (test player 6g; DECISIONS Q199's second item) every stdio output call of the player's sources — fprintf, vfprintf,
 * fwrite, fputs, fputc, putc, puts, printf, perror: its lines buffered under the deck lock and written once it is let
 * go (mdj_player.c's app_fprintf) reach these too — counted, the ones made by a thread holding the deck lock counted
 * apart, the first eight with their file and line; their text kept for [6] and [7] */
static int la_pn, la_pcalls;
static char la_pfirst[8][120];
static char la_out[1 << 16];
static size_t la_on;
static pthread_mutex_t la_omx = PTHREAD_MUTEX_INITIALIZER;

static void la_print(const char *what, const char *txt, size_t n, const char *f, int l) {
  __atomic_fetch_add(&la_pcalls, 1, __ATOMIC_RELAXED);
  if (la_held > 0) {
    int k = __atomic_fetch_add(&la_pn, 1, __ATOMIC_RELAXED);
    if (k < 8)
      snprintf(la_pfirst[k], sizeof la_pfirst[k], "%s at %s:%d", what, f, l);
  }
  if (txt) {
    pthread_mutex_lock(&la_omx);
    if (n > sizeof la_out - 1 - la_on)
      n = sizeof la_out - 1 - la_on;
    memcpy(la_out + la_on, txt, n);
    la_on += n;
    la_out[la_on] = 0;
    pthread_mutex_unlock(&la_omx);
  }
  if (txt && memmem(txt, n, "no memory for a playlist's list", 31)) {
    __atomic_fetch_add(&la_oom_said, 1, __ATOMIC_RELAXED);
    if (la_held > 0)
      __atomic_fetch_add(&la_oom_held, 1, __ATOMIC_RELAXED);
  }
}

static int la_vfprintf(FILE *s, const char *fmt, va_list ap, const char *f, int l) {
  char b[1024];
  va_list aq;
  va_copy(aq, ap);
  int n = vsnprintf(b, sizeof b, fmt, aq);
  va_end(aq);
  la_print("vfprintf", b, n < 0 ? 0 : (size_t)n < sizeof b ? (size_t)n : sizeof b - 1, f, l);
  return vfprintf(s, fmt, ap);
}

static int la_fprintf(const char *f, int l, FILE *s, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = la_vfprintf(s, fmt, ap, f, l);
  va_end(ap);
  return r;
}

static int la_printf(const char *f, int l, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = la_vfprintf(stdout, fmt, ap, f, l);
  va_end(ap);
  return r;
}

/* (the player's buffer of those lines, declared again: [7] counts the writes made from it after the lock was let go,
 * where the next holder could overwrite it: none, a copy is written) */
static char g_ml_buf[8192];
static int la_shared;

static size_t la_fwrite(const void *p, size_t sz, size_t nm, FILE *s, const char *f, int l) {
  la_print("fwrite", (const char *)p, s == stderr || s == stdout ? sz * nm : 0, f, l);
  if ((const char *)p >= g_ml_buf && (const char *)p < g_ml_buf + sizeof g_ml_buf)
    __atomic_fetch_add(&la_shared, 1, __ATOMIC_RELAXED);
  return fwrite(p, sz, nm, s);
}

static int la_fputs(const char *t, FILE *s, const char *f, int l) {
  la_print("fputs", t, strlen(t), f, l);
  return fputs(t, s);
}

static int la_fputc(int c, FILE *s, const char *f, int l) {
  char b = (char)c;
  la_print("fputc", &b, 1, f, l);
  return fputc(c, s);
}

static int la_puts(const char *t, const char *f, int l) {
  la_print("puts", t, strlen(t), f, l);
  return puts(t);
}

static void la_perror(const char *t, const char *f, int l) {
  la_print("perror", t, t ? strlen(t) : 0, f, l);
  perror(t);
}

static void *la_realloc(void *p, size_t n, const char *f, int l) {
  la_note("realloc", f, l);
  return realloc(p, n);
}

static void la_free(void *p, const char *f, int l) {
  la_note("free", f, l);
  __atomic_fetch_add(&la_frees, 1, __ATOMIC_RELAXED);
  free(p);
}

static char *la_strdup(const char *s, const char *f, int l) {
  la_note("strdup", f, l);
  return strdup(s);
}

static FILE *la_fopen(const char *p, const char *m, const char *f, int l) {
  la_note("fopen", f, l);
  return fopen(p, m);
}

static FILE *la_fdopen(int fd, const char *m, const char *f, int l) {
  la_note("fdopen", f, l);
  return fdopen(fd, m);
}

static FILE *la_fopencookie(void *c, const char *m, cookie_io_functions_t io, const char *f, int l) {
  la_note("fopencookie", f, l);
  return fopencookie(c, m, io);
}

static int la_fclose(FILE *s, const char *f, int l) {
  la_note("fclose", f, l);
  return fclose(s);
}

static DIR *la_opendir(const char *p, const char *f, int l) {
  la_note("opendir", f, l);
  return opendir(p);
}

static int la_closedir(DIR *d, const char *f, int l) {
  la_note("closedir", f, l);
  return closedir(d);
}

static char *la_realpath(const char *p, char *o, const char *f, int l) {
  la_note("realpath", f, l);
  return realpath(p, o);
}

static void *la_mmap(void *a, size_t n, int pr, int fl, int fd, off_t o, const char *f, int l) {
  la_note("mmap", f, l);
  return mmap(a, n, pr, fl, fd, o);
}

static int la_munmap(void *a, size_t n, const char *f, int l) {
  la_note("munmap", f, l);
  return munmap(a, n);
}

static int la_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *f,
                             int l) {
  la_note("pthread_create", f, l);
  return pthread_create(t, at, fn, arg);
}

static int la_pthread_join(pthread_t t, void **r, const char *f, int l) {
  la_note("pthread_join", f, l);
  return pthread_join(t, r);
}

/* (test player 6i, FINDINGS Addendum 96 §6) every qsort of the player's (a library's sort, the stick walk's): counted,
 * the ones made by a thread holding the deck lock apart, the first eight with their file and line */
static int la_sn, la_scalls;
static char la_sfirst[8][120];

static void la_qsort(void *b, size_t n, size_t sz, int (*cmp)(const void *, const void *), const char *f, int l) {
  __atomic_fetch_add(&la_scalls, 1, __ATOMIC_RELAXED);
  if (la_held > 0) {
    int k = __atomic_fetch_add(&la_sn, 1, __ATOMIC_RELAXED);
    if (k < 8)
      snprintf(la_sfirst[k], sizeof la_sfirst[k], "qsort at %s:%d", f, l);
  }
  qsort(b, n, sz, cmp);
}

#define pthread_mutex_lock(m)          la_lock(m)
#define pthread_mutex_trylock(m)       la_trylock(m)
#define pthread_mutex_unlock(m)        la_unlock(m)
#define malloc(n)                      la_malloc(n, __FILE__, __LINE__)
#define calloc(n, m)                   la_calloc(n, m, __FILE__, __LINE__)
#define realloc(p, n)                  la_realloc(p, n, __FILE__, __LINE__)
#define free(p)                        la_free(p, __FILE__, __LINE__)
#define strdup(s)                      la_strdup(s, __FILE__, __LINE__)
#define fopen(p, m)                    la_fopen(p, m, __FILE__, __LINE__)
#define fdopen(d, m)                   la_fdopen(d, m, __FILE__, __LINE__)
#define fopencookie(c, m, io)          la_fopencookie(c, m, io, __FILE__, __LINE__)
#define fclose(s)                      la_fclose(s, __FILE__, __LINE__)
#define opendir(p)                     la_opendir(p, __FILE__, __LINE__)
#define closedir(d)                    la_closedir(d, __FILE__, __LINE__)
#define realpath(p, o)                 la_realpath(p, o, __FILE__, __LINE__)
#define mmap(a, n, p, fl, fd, o)       la_mmap(a, n, p, fl, fd, o, __FILE__, __LINE__)
#define munmap(a, n)                   la_munmap(a, n, __FILE__, __LINE__)
#define pthread_create(t, at, fn, arg) la_pthread_create(t, at, fn, arg, __FILE__, __LINE__)
#define pthread_join(t, r)             la_pthread_join(t, r, __FILE__, __LINE__)
#define qsort(b, n, sz, cmp)           la_qsort(b, n, sz, cmp, __FILE__, __LINE__)
#define fprintf(...)                   la_fprintf(__FILE__, __LINE__, __VA_ARGS__)
#define vfprintf(s, fmt, ap)           la_vfprintf(s, fmt, ap, __FILE__, __LINE__)
#define printf(...)                    la_printf(__FILE__, __LINE__, __VA_ARGS__)
#define fwrite(p, sz, nm, s)           la_fwrite(p, sz, nm, s, __FILE__, __LINE__)
#define fputs(t, s)                    la_fputs(t, s, __FILE__, __LINE__)
#define fputc(c, s)                    la_fputc(c, s, __FILE__, __LINE__)
#define putc(c, s)                     la_fputc(c, s, __FILE__, __LINE__)
#define puts(t)                        la_puts(t, __FILE__, __LINE__)
#define perror(t)                      la_perror(t, __FILE__, __LINE__)
#define main                           mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#undef main
#undef pthread_mutex_lock
#undef pthread_mutex_trylock
#undef pthread_mutex_unlock
#undef malloc
#undef calloc
#undef realloc
#undef free
#undef strdup
#undef fopen
#undef fdopen
#undef fopencookie
#undef fclose
#undef opendir
#undef closedir
#undef realpath
#undef mmap
#undef munmap
#undef pthread_create
#undef pthread_join
#undef qsort
#undef fprintf
#undef vfprintf
#undef printf
#undef fwrite
#undef fputs
#undef fputc
#undef putc
#undef puts
#undef perror
#include "check.h"

static void la_preset(void) {
  MDJ_STORE(la_pn, 0);
  MDJ_STORE(la_pcalls, 0);
  memset(la_pfirst, 0, sizeof la_pfirst);
  pthread_mutex_lock(&la_omx);
  la_on = 0;
  la_out[0] = 0;
  pthread_mutex_unlock(&la_omx);
}

static const char *la_psay(void) {
  static char s[1100];
  s[0] = 0;
  int n = MDJ_LOAD(la_pn);
  for (int i = 0; i < n && i < 8; i++) {
    size_t l = strlen(s);
    snprintf(s + l, sizeof s - l, "%s%s", i ? "; " : "", la_pfirst[i]);
  }
  if (!n)
    snprintf(s, sizeof s, "none");
  return s;
}

static const char *la_ssay(void) {
  static char s[1100];
  s[0] = 0;
  int n = MDJ_LOAD(la_sn);
  for (int i = 0; i < n && i < 8; i++) {
    size_t l = strlen(s);
    snprintf(s + l, sizeof s - l, "%s%s", i ? "; " : "", la_sfirst[i]);
  }
  if (!n)
    snprintf(s, sizeof s, "none");
  return s;
}

static void la_reset(void) {
  MDJ_STORE(la_n, 0);
  MDJ_STORE(la_calls, 0);
  MDJ_STORE(la_locks, 0);
  MDJ_STORE(la_frees, 0);
  memset(la_first, 0, sizeof la_first);
}

static const char *la_say(void) {
  static char s[1100];
  s[0] = 0;
  int n = MDJ_LOAD(la_n);
  for (int i = 0; i < n && i < 8; i++) {
    size_t l = strlen(s);
    snprintf(s + l, sizeof s - l, "%s%s", i ? "; " : "", la_first[i]);
  }
  if (!n)
    snprintf(s, sizeof s, "none");
  return s;
}

/* an app as main sets one up for the sim (no device; the sim's way: no decoder thread, no umount) */
static app_t *la_app(const char *stick) {
  app_t *a = calloc(1, sizeof *a);
  a->au.run = 1;
  {
    pthread_mutexattr_t at;
    pthread_mutexattr_init(&at);
#if defined(PTHREAD_PRIO_INHERIT) || defined(__GLIBC__)
    pthread_mutexattr_setprotocol(&at, PTHREAD_PRIO_INHERIT);
#endif
    if (pthread_mutex_init(&a->dk.mx, &at) != 0)
      pthread_mutex_init(&a->dk.mx, 0);
    pthread_mutexattr_destroy(&at);
  }
  a->dk.pitch_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  mdj_rd_init(&a->inp.rd);
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->cfg.set);
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  app_apply_settings(a);
  mdj_sync_init(&a->net.sync, 0);
  mdj_pl_init(&a->net.pl, "MDJ", a->cfg.set.player_number);
  a->net.pl_state_was = MDJ_PL_ST_OFF;
  a->simu.sp.mh = 0xff;
  a->net.bt.idx = INT64_MIN;
  a->dk.fader_q16 = 65536;
  a->ui.out.keyb_fd = -1;
  a->ui.out.vfd_fd = -1;
  a->simu.sim = 1;
  return a;
}

/* a library made in memory, as mdj_lib_load leaves one: `n` tracks (ids base+1..base+n), two playlists of two tracks
 * each */
static void la_lib(mdj_lib_t *L, uint32_t base, int n) {
  memset(L, 0, sizeof *L);
  L->t = calloc((size_t)n, sizeof *L->t);
  L->n = L->cap_t = (uint32_t)n;
  for (int i = 0; i < n; i++) {
    L->t[i].id = base + 1 + (uint32_t)i;
    snprintf(L->t[i].title, sizeof L->t[i].title, "%c track", 'A' + (n - 1 - i) % 26);
    snprintf(L->t[i].key, sizeof L->t[i].key, "%dA", i % 12 + 1);
    L->t[i].bpm100 = 12000 + (uint32_t)i;
    snprintf(L->t[i].path, sizeof L->t[i].path, "/Contents/%u.mp3", L->t[i].id);
  }
  L->pl = calloc(2, sizeof *L->pl);
  L->npl = L->cap_pl = 2;
  for (int i = 0; i < 2; i++) {
    L->pl[i].id = 10 + (uint32_t)i;
    L->pl[i].sort = (uint32_t)i;
    snprintf(L->pl[i].name, sizeof L->pl[i].name, "list %d", i + 1);
  }
  L->ple = calloc(4, sizeof *L->ple);
  L->nple = L->cap_ple = 4;
  for (int i = 0; i < 4; i++) {
    L->ple[i].idx = (uint32_t)(i % 2);
    L->ple[i].track_id = base + 1 + (uint32_t)(i % n);
    L->ple[i].playlist_id = 10 + (uint32_t)(i / 2);
  }
}

/* the synthetic track, loaded as the sim loads one (no decoder thread) */
static int la_load(app_t *a, const char *td) {
  char m[700], d[700], e[700];
  snprintf(m, sizeof m, "%s/synth_caseD_lame.mp3", td);
  snprintf(d, sizeof d, "%s/synth_caseD.DAT", td);
  snprintf(e, sizeof e, "%s/synth_caseD.EXT", td);
  return app_load_files(a, m, d, e, 0);
}

/* a key through the reader's mailbox, as the 1 ms reader posts one (under the lock), then the main loop's pass over
 * it */
static void la_key(app_t *a, int key) {
  int64_t t = mdj_now_us();
  la_lock(&a->dk.mx);
  mdj_rd_push_key(&a->inp.rd, key, key, 1, 0, t, 1000);
  mdj_rd_push_key(&a->inp.rd, key, key, 0, 0, t + 1000, 1000);
  la_unlock(&a->dk.mx);
  app_input_drain(a);
}

static int unit_part(const char *td) {
  /* (a sim app: nothing is mounted or written there) */
  char stick[64];
  snprintf(stick, sizeof stick, "/nonexistent/lockalloc");
  app_t *a = la_app(stick);

  printf("[0] the hooks count, and reach the player\n");
  {
    la_preset();
    la_lock(&a->dk.mx);
    la_fprintf("lockalloc_test.c", __LINE__, stderr, "lockalloc: a print with the deck lock held (the test's own)\n");
    la_unlock(&a->dk.mx);
    CHECK(
        la_pn == 1 && la_pcalls == 1 && la_held == 0,
        "(test player 6g) the print hooks count: the test's own print under the deck lock counted under it (%d of %d)",
        la_pn, la_pcalls);
    la_preset();
    la_reset();
    la_lock(&a->dk.mx);
    void *p = la_malloc(16, "lockalloc_test.c", __LINE__);
    la_free(p, "lockalloc_test.c", __LINE__);
    la_unlock(&a->dk.mx);
    int n0 = la_n, h0 = la_held;
    la_reset();
    int r = la_load(a, td);
    CHECK(n0 == 2 && h0 == 0,
          "the test's own malloc and free under the deck lock: %d counted under it (want 2), the lock let go (%d held)",
          n0, h0);
    CHECK(r == 0 && a->dk.deck && la_locks > 0 && la_calls > 10,
          "the synthetic track loads through the hooked player: %d lock(s) taken, %d allocator call(s) (%s)", la_locks,
          la_calls, r == 0 ? "loaded" : "NOT loaded");
  }

  printf("[1] a track unloaded by the next load and at the end (app_unload: the deck and its stretcher's buffers)\n");
  {
    int kl = a->dk.deck && a->dk.deck->kl_ready;
    la_reset();
    int r = la_load(a, td);
    int n1 = la_n, f1 = la_frees;
    const char *w1 = la_say();
    CHECK(
        kl && r == 0 && n1 == 0 && f1 >= 6,
        "the second load: no allocator call under the deck lock (%s); the old deck and its stretcher freed after it (%d frees)",
        w1, f1);
    la_reset();
    a->trk.cue_write = 0;
    app_unload(a);
    int n2 = la_n, f2 = la_frees;
    CHECK(!a->dk.deck && !a->trk.have_track && n2 == 0 && f2 >= 6,
          "the unload: no allocator call under the deck lock (%s); %d frees after it", la_say(), f2);
  }

  printf("[2] the LINK library arriving over the one browsed, then unchanged (app_link_poll)\n");
  {
    la_lib(&a->lnk.rlib, 100, 3);
    a->lnk.have_rlib = 1;
    a->lnk.rlib_ip = 0x7f000001u;
    a->simu.sim_link = 1;
    a->lnk.peer_ip = 0x7f000001u;
    /* (the LINK source picked: test player 6i) */
    a->nav.browse_remote = 1;
    memset(&a->lnk.lj, 0, sizeof a->lnk.lj);
    la_lib(&a->lnk.lj.lib, 200, 5);
    a->lnk.lj.ip = 0x7f000001u;
    snprintf(a->lnk.lj.name, sizeof a->lnk.lj.name, "MDJ sim");
    a->lnk.lj.bytes = 4096;
    a->lnk.lj.screen = a->ui.screen;
    /* (a job done: mdj_job.h since release A63's second step) */
    a->lnk.ljob.running = 1;
    a->lnk.ljob.thread = 0;
    a->lnk.lj.st = LJ_OK;
    mdj_job_done(&a->lnk.ljob);
    la_reset();
    int r = app_link_poll(a);
    int n1 = la_n, f1 = la_frees;
    const char *w1 = la_say();
    CHECK(
        r == 1 && a->lnk.have_rlib && a->lnk.rlib.n == 5 && a->lnk.rlib.t[0].id > 200 && a->nav.browse_remote &&
            n1 == 0 && f1 >= 7,
        "the new library browsed (%u tracks): no allocator call under the deck lock (%s); the old one freed after it (%d frees)",
        a->lnk.rlib.n, w1, f1);
    a->lnk.ljob.running = 1;
    a->lnk.lj.st = LJ_SAME;
    mdj_job_done(&a->lnk.ljob);
    la_reset();
    r = app_link_poll(a);
    CHECK(r == 1 && a->lnk.rlib.n == 5 && la_n == 0,
          "unchanged since our copy (LJ_SAME): kept, browsed again, no allocator call under the deck lock (%s)",
          la_say());
  }

  printf("[3] the stick pulled with its library and a playlist open (app_stick_gone)\n");
  {
    a->nav.browse_remote = 0;
    la_lib(&a->nav.lib, 300, 4);
    a->nav.have_lib = 1;
    a->usb.stick_present = 1;
    a->ui.screen = SCREEN_BROWSE;
    mdj_browse_open_folder(&a->nav.br, &a->nav.lib, 0);
    a->nav.br.sel = 1;
    /* (a playlist open: its list's index allocated, the test's own call) */
    int op = mdj_browse_open_selected(&a->nav.br, &a->nav.lib);
    la_reset();
    app_stick_gone(a);
    int n1 = la_n, f1 = la_frees;
    CHECK(op && !a->nav.have_lib && !a->usb.stick_present && a->ui.screen == SCREEN_DECK && n1 == 0 && f1 >= 7,
          "the library dropped: no allocator call under the deck lock (%s); freed after it (%d frees)", la_say(), f1);
  }

  printf(
      "[4] the drain's keys: BROWSE into a playlist, BACK twice to the top, BROWSE into TRACK, SORT, then BACK and MENU on the LINK player's list (they stay on it), USB\n");
  {
    free(a->nav.br.idx);
    a->nav.br.idx = 0;
    la_lib(&a->nav.lib, 400, 6);
    a->nav.have_lib = 1;
    a->nav.lib_srt = 0xff;
    a->usb.stick_present = 1;
    a->nav.browse_remote = 0;
    a->ui.screen = SCREEN_BROWSE;
    mdj_browse_open_folder(&a->nav.br, &a->nav.lib, 0);
    a->nav.br.rows = 18;
    la_reset();
    la_key(a, K_BROWSE_PUSH);
    int n1 = la_n;
    const char *w1 = la_say();
    CHECK(
        a->nav.br.mode == 2 && a->nav.br.idx && a->nav.br.nidx == 2 && n1 == 0,
        "BROWSE on a playlist: opened (%d rows), its list's index allocated with the lock let go; no allocator call under it (%s)",
        a->nav.br.nidx, w1);
    la_reset();
    la_key(a, K_BACK);
    la_key(a, K_BACK);
    int m0 = a->nav.br.mode;
    /* (the knob on TRACK) */
    a->nav.br.sel = 0;
    int q0 = la_scalls;
    la_key(a, K_BROWSE_PUSH);
    int m1 = a->nav.br.mode, q1 = la_scalls;
    la_key(a, K_SORT);
    int n2 = la_n, q2 = la_scalls;
    CHECK(
        m0 == MDJ_BR_TOP && m1 == 0 && q1 == q0 + 1 && a->nav.br.sort == 1 && q2 == q1 + 1 && a->nav.lib_srt == 1 &&
            n2 == 0,
        "BACK twice to the source's top (test player 6i), BROWSE into TRACK (sorted as it opens: by title), SORT (by artist: resorted): no allocator call under the deck lock (%s)",
        la_say());
    if (a->lnk.have_rlib)
      mdj_lib_free(&a->lnk.rlib);
    la_lib(&a->lnk.rlib, 500, 3);
    a->lnk.have_rlib = 1;
    a->lnk.rlib_ip = 0x7f000001u;
    a->nav.browse_remote = 1;
    a->ui.screen = SCREEN_BROWSE;
    a->nav.br.mode = 0;
    la_reset();
    la_key(a, K_BACK);
    int n3 = la_n;
    la_key(a, K_MENU);
    int stay = a->nav.browse_remote;
    int n4 = la_n;
    la_key(a, K_USB);
    int n5 = la_n;
    CHECK(
        stay && !a->nav.browse_remote && a->nav.br.mode == MDJ_BR_TOP && a->nav.br.idx && n3 == 0 && n4 == 0 && n5 == 0,
        "BACK and MENU stay on the LINK player's stick, USB picks the own one, at its top (test player 6i: app_src): no allocator call under the deck lock (%s)",
        la_say());
  }

  printf(
      "[5] the LINK player silent while its list is browsed: the source stays LINK, the library kept; asked, no answer: LINK LOST (test player 6i)\n");
  {
    int cs = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in ca;
    socklen_t cl = sizeof ca;
    memset(&ca, 0, sizeof ca);
    ca.sin_family = AF_INET;
    ca.sin_addr.s_addr = htonl(0x7f000001u);
    uint16_t port0 = mdj_link_client_port;
    if (cs >= 0 && bind(cs, (struct sockaddr *)&ca, sizeof ca) == 0 &&
        getsockname(cs, (struct sockaddr *)&ca, &cl) == 0)
      mdj_link_client_port = ntohs(ca.sin_port);
    if (cs >= 0)
      close(cs);
    /* (test player 6k, 6i's check L8: the probe dialled 10.0.0.2, which some hosts answer or drop for the 2-s connect;
     * now this host's own address on a port just let go, nothing listening: refused at once) */
    a->nav.browse_remote = 1;
    a->lnk.have_rlib = 1;
    a->lnk.rlib_ip = 0x7f000001u;
    a->simu.sim_link = 0;
    a->net.link_open = 0;
    a->ui.screen = SCREEN_BROWSE;
    a->lnk.link_lost = 0;
    a->lnk.link_try_us = 0;
    a->simu.sim_now_us = 20000000;
    la_reset();
    app_sync_step(a, a->simu.sim_now_us);
    CHECK(
        a->nav.browse_remote && a->lnk.have_rlib && a->lnk.link_lost && !a->lnk.ljob.running && a->nav.br.idx &&
            la_n == 0,
        "the source still LINK, its library kept, a probe made and unanswered: LINK LOST (app_link_auto, its job's thread started with the lock let go); no allocator call under the deck lock (%s)",
        la_say());
    mdj_link_client_port = port0;
  }

  printf("[6] the playlist's index cannot be allocated: BROWSE refused, its line said with the deck lock let go\n");
  {
    free(a->nav.br.idx);
    a->nav.br.idx = 0;
    a->nav.browse_remote = 0;
    a->ui.screen = SCREEN_BROWSE;
    mdj_browse_open_folder(&a->nav.br, &a->nav.lib, 0);
    a->nav.br.rows = 18;
    la_fail_n = MDJ_BROWSE_MAX;
    la_oom_said = la_oom_held = 0;
    la_reset();
    la_key(a, K_BROWSE_PUSH);
    la_fail_n = 0;
    CHECK(
        a->nav.br.mode != 2 && !a->nav.br.idx && la_oom_said == 1 && la_oom_held == 0 && la_n == 0,
        "refused (mode %d, index %s); the no-memory line said %d time(s), %d with the deck lock held (want 1 and 0); no allocator call under the lock (%s)",
        a->nav.br.mode, a->nav.br.idx ? "made" : "none", la_oom_said, la_oom_held, la_say());
  }

  printf(
      "[7] (test player 6g, DECISIONS Q199's second item) the main loop's lines made with the deck lock held: written once it is let go, in order\n");
  {
    int pn0 = la_pn;
    int r = la_load(a, td);
    la_preset();
    a->ui.screen = SCREEN_DECK;
    la_key(a, K_MASTER_TEMPO); /* act_key under the lock: "keylock: MASTER TEMPO on" */
    /* the hot cue bank's toast and line, under the lock */
    la_lock(&a->dk.mx);
    a->inp.rd.bank_flips++;
    a->inp.rd.bank_now = 1;
    la_unlock(&a->dk.mx);
    app_input_drain(a);
    la_key(a, K_TEMPO_RANGE);  /* a toast under the lock */
    la_key(a, K_MASTER_TEMPO); /* "... off" */
    const char *o = la_out, *k1 = strstr(o, "keylock: MASTER TEMPO on"),
               *b1 = k1 ? strstr(k1, "hot cue bank: the buttons now drive E-H") : 0,
               *t1 = b1 ? strstr(b1, "toast: TEMPO RANGE") : 0, *k2 = t1 ? strstr(t1, "keylock: MASTER TEMPO off") : 0;
    CHECK(
        r == 0 && k1 && b1 && t1 && k2,
        "MASTER TEMPO on, the hot cue bank flipped (its toast and line), TEMPO RANGE (a toast), MASTER TEMPO off, each acted on with the deck lock held: their lines out, in that order");
    CHECK(
        la_pn == 0 && la_pcalls >= 4 && la_shared == 0,
        "... none of them printed with the lock held (%d of %d prints: %s): each buffered, copied while the lock was held and written as it was let go (%d written from the shared buffer, which the next holder could overwrite) (before test player 6g each was a print under the lock)",
        la_pn, la_pcalls, la_psay(), la_shared);
    CHECK(pn0 == 0, "[1] to [6]: no stdio print made with the deck lock held (%d)", pn0);
    a->trk.cue_write = 0;
    app_unload(a);
  }

  printf("[8] (test player 6i, FINDINGS Addendum 96 §6) no library sorted with the deck lock held in [2] to [6]\n");
  CHECK(la_sn == 0 && la_scalls >= 3,
        "%d library sort(s) made (the LINK library's, SORT's, the own one's for USB), %d with the deck lock held (%s)",
        la_scalls, la_sn, la_ssay());

  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a);
  return 0;
}

int main(int argc, char **argv) {
  setvbuf(stdout, 0, _IOLBF, 0);
  signal(SIGPIPE, SIG_IGN);
  if (argc >= 3 && !strcmp(argv[1], "--unit"))
    unit_part(argv[2]);
  else if (argc >= 2 && !strcmp(argv[1], "--sim")) {
    /* (--sim the player's own) */
    char **v = calloc((size_t)argc + 1, sizeof *v);
    v[0] = "mdj_player";
    for (int i = 1; i < argc; i++)
      v[i] = argv[i];
    la_reset();
    la_preset();
    int r = mdj_player_main(argc, v);
    free(v);
    printf("the session: exit %d, %d lock(s) taken, %d allocator call(s), %d under the deck lock\n", r, la_locks,
           la_calls, la_n);
    CHECK(r == 0 && la_locks > 0 && la_calls > 0, "the session ran through the hooked player (exit %d)", r);
    CHECK(la_n == 0, "no allocator call under the deck lock (%s)", la_say());
    CHECK(la_pn == 0 && la_pcalls > 0, "(test player 6g) no stdio print with the deck lock held: %d of %d prints (%s)",
          la_pn, la_pcalls, la_psay());
    CHECK(la_sn == 0, "(test player 6i) no library sorted with the deck lock held: %d of %d sorts (%s)", la_sn,
          la_scalls, la_ssay());
  } else {
    fprintf(stderr, "usage: lockalloc_test --unit TESTDATA_DIR | --sim PLAYER_ARGS...\n");
    return 2;
  }
  return verdict();
}
