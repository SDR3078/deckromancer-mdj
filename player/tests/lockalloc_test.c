/* lockalloc_test — nothing is allocated or freed while the deck lock is held (release A59's second step, FINDINGS Addendum 82 §10; the
 * ninth review's player-1, Addendum 58 §19; DECISIONS Q49, Q57, Q157, Q196). The audio thread takes the deck lock every period, a
 * priority-inheriting mutex: a holder that called the allocator while another thread sat preempted inside zig's spinning allocator lock
 * spun there at the audio thread's priority, and the audio stalled until the kernel's RT throttle let that thread run (1.1-2.2 s on the
 * ninth review's verifier's model). The player (src/mdj_player.c included whole, its main renamed) is built here with two hooks:
 *  - its one mutex, the deck lock: every pthread_mutex_lock, _trylock (when it takes the lock) and _unlock keeps a count, per thread,
 *    of the locks the thread holds (the 1 ms reader's and the jog recorder's through their mutex pointer, mdj_reader.h, mdj_jogrec.h);
 *  - its allocator: every call its own sources make (malloc, calloc, realloc, free, strdup, fopen, fdopen, fopencookie, fclose, opendir,
 *    closedir, realpath, mmap, munmap, pthread_create, pthread_join: stdio's FILE, a folder's stream, a thread's stack are the
 *    allocator's too) is counted, and the ones made by a thread holding the deck lock counted apart, the first eight with their
 *    file and line. (What the C library allocates inside a function it does not show, printf on musl none, is not seen.)
 *   lockalloc_test --unit TESTDATA_DIR  the paths the ninth review's verifier named, one by one, on the synthetic track and libraries
 *                                       made in memory (no stick): [0] the hooks count (an allocation and a free under the lock, the
 *                                       test's own) and reach the player (its loads lock and allocate); [1] a track unloaded by the
 *                                       next load and at the end (app_unload: the deck and its stretcher's buffers); [2] the LINK
 *                                       library arriving over the one browsed, and arriving unchanged (app_link_poll: the old copy,
 *                                       the browser's reset, the log line's /proc read); [3] the stick pulled with its library and a
 *                                       playlist open (app_stick_gone); [4] the drain's keys: BROWSE into a playlist (its list's
 *                                       index the first time), BACK, SORT, then BACK and MENU out of the LINK player's list
 *                                       (app_link_leave); [5] the LINK player falling silent while its list is browsed (app_sync_step's
 *                                       leave) — in each, no allocator call under the lock, and the work done (the frees made after it);
 *                                       [6] the playlist's index cannot be allocated (the hook's calloc of MDJ_BROWSE_MAX entries fails):
 *                                       BROWSE refused, its line said once and with the deck lock let go (release A59's fourth step,
 *                                       FINDINGS Addendum 82 §23: stdio's lock has no priority inheritance; the line is the one print
 *                                       under the deck lock the second step had added, the second independent check's low)
 *                                       [7] (test player 6g, FINDINGS Addendum 90 §2; DECISIONS Q199's second item) the main loop's lines
 *                                       made with the deck lock held: MASTER TEMPO on, the hot cue bank flipped, TEMPO RANGE's toast and
 *                                       MASTER TEMPO off, each acted on under the lock: their lines out in order, none printed with the
 *                                       lock held (every stdio output call of the player's sources hooked), none written from the
 *                                       player's shared buffer after the unlock (a copy made under the lock is); and none in [1]-[6]
 *   lockalloc_test --sim ARGS...        the player's own main on --sim and these arguments (a sim session: its loads, LINK, USB, keys, shots,
 *                                       cue events, its end), then the counts: no allocator call under the lock, since test player 6g no
 *                                       stdio print with it held, the session's exit 0
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1. Before this round's fix: [1]-[5]
 * and every sim session fail (app_unload, app_link_poll, app_link_leave, app_stick_gone, the drain's BROWSE, the sim's SHOT, HOT, MEM,
 * JOGFILE and MYSETTINGS_SAVE). */
#define _GNU_SOURCE 1                                     /* (as mdj_player.c defines it) */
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

/* ---- the hooks: the deck lock held per thread, the allocator's calls counted ---- */
static __thread int la_held;                              /* the deck locks this thread holds */
static int la_n, la_calls, la_locks, la_frees;            /* (atomic) under the lock; all calls; locks taken; frees anywhere */
static char la_first[8][120];
static void la_note(const char *what, const char *file, int line) {
  __atomic_fetch_add(&la_calls, 1, __ATOMIC_RELAXED);
  if (la_held > 0) { int k = __atomic_fetch_add(&la_n, 1, __ATOMIC_RELAXED); if (k < 8) snprintf(la_first[k], sizeof la_first[k], "%s at %s:%d", what, file, line); } }
static int la_lock(pthread_mutex_t *m) { int r = pthread_mutex_lock(m); if (!r) { la_held++; __atomic_fetch_add(&la_locks, 1, __ATOMIC_RELAXED); } return r; }
static int la_trylock(pthread_mutex_t *m) { int r = pthread_mutex_trylock(m); if (!r) { la_held++; __atomic_fetch_add(&la_locks, 1, __ATOMIC_RELAXED); } return r; }
static int la_unlock(pthread_mutex_t *m) { la_held--; return pthread_mutex_unlock(m); }
static void *la_malloc(size_t n, const char *f, int l) { la_note("malloc", f, l); return malloc(n); }
static size_t la_fail_n;                                  /* [6]: a calloc of this many entries fails */
static int la_oom_said, la_oom_held;                      /* [6]: the browser's no-memory line, said; said with the deck lock held */
static void *la_calloc(size_t n, size_t m, const char *f, int l) { la_note("calloc", f, l); return la_fail_n && n == la_fail_n ? NULL : calloc(n, m); }
/* (test player 6g; DECISIONS Q199's second item) every stdio output call of the player's sources — fprintf, vfprintf, fwrite, fputs, fputc, putc,
 * puts, printf, perror: its lines buffered under the deck lock and written once it is let go (mdj_player.c's app_fprintf) reach these too — counted,
 * the ones made by a thread holding the deck lock counted apart, the first eight with their file and line; their text kept for [6] and [7] */
static int la_pn, la_pcalls; static char la_pfirst[8][120];
static char la_out[1 << 16]; static size_t la_on; static pthread_mutex_t la_omx = PTHREAD_MUTEX_INITIALIZER;
static void la_print(const char *what, const char *txt, size_t n, const char *f, int l) {
  __atomic_fetch_add(&la_pcalls, 1, __ATOMIC_RELAXED);
  if (la_held > 0) { int k = __atomic_fetch_add(&la_pn, 1, __ATOMIC_RELAXED); if (k < 8) snprintf(la_pfirst[k], sizeof la_pfirst[k], "%s at %s:%d", what, f, l); }
  if (txt) { pthread_mutex_lock(&la_omx); if (n > sizeof la_out - 1 - la_on) n = sizeof la_out - 1 - la_on; memcpy(la_out + la_on, txt, n); la_on += n; la_out[la_on] = 0; pthread_mutex_unlock(&la_omx); }
  if (txt && memmem(txt, n, "no memory for a playlist's list", 31)) { __atomic_fetch_add(&la_oom_said, 1, __ATOMIC_RELAXED); if (la_held > 0) __atomic_fetch_add(&la_oom_held, 1, __ATOMIC_RELAXED); } }
static int la_vfprintf(FILE *s, const char *fmt, va_list ap, const char *f, int l) { char b[1024]; va_list aq; va_copy(aq, ap); int n = vsnprintf(b, sizeof b, fmt, aq); va_end(aq);
  la_print("vfprintf", b, n < 0 ? 0 : (size_t)n < sizeof b ? (size_t)n : sizeof b - 1, f, l); return vfprintf(s, fmt, ap); }
static int la_fprintf(const char *f, int l, FILE *s, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = la_vfprintf(s, fmt, ap, f, l); va_end(ap); return r; }
static int la_printf(const char *f, int l, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = la_vfprintf(stdout, fmt, ap, f, l); va_end(ap); return r; }
static char g_ml_buf[8192]; static int la_shared;           /* (the player's buffer of those lines, declared again: [7] counts the writes made from it
                                                             * after the lock was let go, where the next holder could overwrite it: none, a copy is written) */
static size_t la_fwrite(const void *p, size_t sz, size_t nm, FILE *s, const char *f, int l) { la_print("fwrite", (const char *)p, s == stderr || s == stdout ? sz * nm : 0, f, l);
  if ((const char *)p >= g_ml_buf && (const char *)p < g_ml_buf + sizeof g_ml_buf) __atomic_fetch_add(&la_shared, 1, __ATOMIC_RELAXED); return fwrite(p, sz, nm, s); }
static int la_fputs(const char *t, FILE *s, const char *f, int l) { la_print("fputs", t, strlen(t), f, l); return fputs(t, s); }
static int la_fputc(int c, FILE *s, const char *f, int l) { char b = (char)c; la_print("fputc", &b, 1, f, l); return fputc(c, s); }
static int la_puts(const char *t, const char *f, int l) { la_print("puts", t, strlen(t), f, l); return puts(t); }
static void la_perror(const char *t, const char *f, int l) { la_print("perror", t, t ? strlen(t) : 0, f, l); perror(t); }
static void *la_realloc(void *p, size_t n, const char *f, int l) { la_note("realloc", f, l); return realloc(p, n); }
static void la_free(void *p, const char *f, int l) { la_note("free", f, l); __atomic_fetch_add(&la_frees, 1, __ATOMIC_RELAXED); free(p); }
static char *la_strdup(const char *s, const char *f, int l) { la_note("strdup", f, l); return strdup(s); }
static FILE *la_fopen(const char *p, const char *m, const char *f, int l) { la_note("fopen", f, l); return fopen(p, m); }
static FILE *la_fdopen(int fd, const char *m, const char *f, int l) { la_note("fdopen", f, l); return fdopen(fd, m); }
static FILE *la_fopencookie(void *c, const char *m, cookie_io_functions_t io, const char *f, int l) { la_note("fopencookie", f, l); return fopencookie(c, m, io); }
static int la_fclose(FILE *s, const char *f, int l) { la_note("fclose", f, l); return fclose(s); }
static DIR *la_opendir(const char *p, const char *f, int l) { la_note("opendir", f, l); return opendir(p); }
static int la_closedir(DIR *d, const char *f, int l) { la_note("closedir", f, l); return closedir(d); }
static char *la_realpath(const char *p, char *o, const char *f, int l) { la_note("realpath", f, l); return realpath(p, o); }
static void *la_mmap(void *a, size_t n, int pr, int fl, int fd, off_t o, const char *f, int l) { la_note("mmap", f, l); return mmap(a, n, pr, fl, fd, o); }
static int la_munmap(void *a, size_t n, const char *f, int l) { la_note("munmap", f, l); return munmap(a, n); }
static int la_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *f, int l) { la_note("pthread_create", f, l); return pthread_create(t, at, fn, arg); }
static int la_pthread_join(pthread_t t, void **r, const char *f, int l) { la_note("pthread_join", f, l); return pthread_join(t, r); }
#define pthread_mutex_lock(m) la_lock(m)
#define pthread_mutex_trylock(m) la_trylock(m)
#define pthread_mutex_unlock(m) la_unlock(m)
#define malloc(n) la_malloc(n, __FILE__, __LINE__)
#define calloc(n, m) la_calloc(n, m, __FILE__, __LINE__)
#define realloc(p, n) la_realloc(p, n, __FILE__, __LINE__)
#define free(p) la_free(p, __FILE__, __LINE__)
#define strdup(s) la_strdup(s, __FILE__, __LINE__)
#define fopen(p, m) la_fopen(p, m, __FILE__, __LINE__)
#define fdopen(d, m) la_fdopen(d, m, __FILE__, __LINE__)
#define fopencookie(c, m, io) la_fopencookie(c, m, io, __FILE__, __LINE__)
#define fclose(s) la_fclose(s, __FILE__, __LINE__)
#define opendir(p) la_opendir(p, __FILE__, __LINE__)
#define closedir(d) la_closedir(d, __FILE__, __LINE__)
#define realpath(p, o) la_realpath(p, o, __FILE__, __LINE__)
#define mmap(a, n, p, fl, fd, o) la_mmap(a, n, p, fl, fd, o, __FILE__, __LINE__)
#define munmap(a, n) la_munmap(a, n, __FILE__, __LINE__)
#define pthread_create(t, at, fn, arg) la_pthread_create(t, at, fn, arg, __FILE__, __LINE__)
#define pthread_join(t, r) la_pthread_join(t, r, __FILE__, __LINE__)
#define fprintf(...) la_fprintf(__FILE__, __LINE__, __VA_ARGS__)
#define vfprintf(s, fmt, ap) la_vfprintf(s, fmt, ap, __FILE__, __LINE__)
#define printf(...) la_printf(__FILE__, __LINE__, __VA_ARGS__)
#define fwrite(p, sz, nm, s) la_fwrite(p, sz, nm, s, __FILE__, __LINE__)
#define fputs(t, s) la_fputs(t, s, __FILE__, __LINE__)
#define fputc(c, s) la_fputc(c, s, __FILE__, __LINE__)
#define putc(c, s) la_fputc(c, s, __FILE__, __LINE__)
#define puts(t) la_puts(t, __FILE__, __LINE__)
#define perror(t) la_perror(t, __FILE__, __LINE__)
#define main mdj_player_main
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
#undef fprintf
#undef vfprintf
#undef printf
#undef fwrite
#undef fputs
#undef fputc
#undef putc
#undef puts
#undef perror

static int fails = 0;
#define CHECK(cond, msg, ...) do { if (cond) printf("  ok   " msg "\n", ##__VA_ARGS__); else { printf("  FAIL " msg "\n", ##__VA_ARGS__); fails++; } } while (0)
static void la_preset(void) { __atomic_store_n(&la_pn, 0, __ATOMIC_RELAXED); __atomic_store_n(&la_pcalls, 0, __ATOMIC_RELAXED); memset(la_pfirst, 0, sizeof la_pfirst); pthread_mutex_lock(&la_omx); la_on = 0; la_out[0] = 0; pthread_mutex_unlock(&la_omx); }
static const char *la_psay(void) { static char s[1100]; s[0] = 0; int n = __atomic_load_n(&la_pn, __ATOMIC_RELAXED);
  for (int i = 0; i < n && i < 8; i++) { size_t l = strlen(s); snprintf(s + l, sizeof s - l, "%s%s", i ? "; " : "", la_pfirst[i]); }
  if (!n) snprintf(s, sizeof s, "none"); return s; }
static void la_reset(void) { __atomic_store_n(&la_n, 0, __ATOMIC_RELAXED); __atomic_store_n(&la_calls, 0, __ATOMIC_RELAXED); __atomic_store_n(&la_locks, 0, __ATOMIC_RELAXED);
  __atomic_store_n(&la_frees, 0, __ATOMIC_RELAXED); memset(la_first, 0, sizeof la_first); }
static const char *la_say(void) { static char s[1100]; s[0] = 0; int n = __atomic_load_n(&la_n, __ATOMIC_RELAXED);
  for (int i = 0; i < n && i < 8; i++) { size_t l = strlen(s); snprintf(s + l, sizeof s - l, "%s%s", i ? "; " : "", la_first[i]); }
  if (!n) snprintf(s, sizeof s, "none"); return s; }

/* an app as main sets one up for the sim (no device; the sim's way: no decoder thread, no umount) */
static app_t *la_app(const char *stick) {
  app_t *a = calloc(1, sizeof *a); a->run = 1;
  { pthread_mutexattr_t at; pthread_mutexattr_init(&at);
#if defined(PTHREAD_PRIO_INHERIT) || defined(__GLIBC__)
    pthread_mutexattr_setprotocol(&at, PTHREAD_PRIO_INHERIT);
#endif
    if (pthread_mutex_init(&a->mx, &at) != 0) pthread_mutex_init(&a->mx, 0); pthread_mutexattr_destroy(&at); }
  a->pitch_q16 = 65536; a->t0_us = now_us(); a->ev_key = -1; mdj_rd_init(&a->rd); mdj_knob_cal_default(a->kcal); a->deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->set); snprintf(a->stick, sizeof a->stick, "%s", stick); mdj_keymap_default(&a->km);
  mdj_input_idle(&a->in); a->prev = a->in; app_apply_settings(a);
  mdj_sync_init(&a->sync, 0); mdj_pl_init(&a->pl, "MDJ", a->set.player_number); a->pl_state_was = MDJ_PL_ST_OFF; a->sp.mh = 0xff; a->bt.idx = INT64_MIN; a->fader_q16 = 65536;
  a->out.keyb_fd = -1; a->out.vfd_fd = -1; a->sim = 1; return a; }
/* a library made in memory, as mdj_lib_load leaves one: `n` tracks (ids base+1..base+n), two playlists of two tracks each */
static void la_lib(mdj_lib_t *L, uint32_t base, int n) { memset(L, 0, sizeof *L);
  L->t = calloc((size_t)n, sizeof *L->t); L->n = L->cap_t = (uint32_t)n;
  for (int i = 0; i < n; i++) { L->t[i].id = base + 1 + (uint32_t)i; snprintf(L->t[i].title, sizeof L->t[i].title, "%c track", 'A' + (n - 1 - i) % 26); snprintf(L->t[i].key, sizeof L->t[i].key, "%dA", i % 12 + 1);
    L->t[i].bpm100 = 12000 + (uint32_t)i; snprintf(L->t[i].path, sizeof L->t[i].path, "/Contents/%u.mp3", L->t[i].id); }
  L->pl = calloc(2, sizeof *L->pl); L->npl = L->cap_pl = 2;
  for (int i = 0; i < 2; i++) { L->pl[i].id = 10 + (uint32_t)i; L->pl[i].sort = (uint32_t)i; snprintf(L->pl[i].name, sizeof L->pl[i].name, "list %d", i + 1); }
  L->ple = calloc(4, sizeof *L->ple); L->nple = L->cap_ple = 4;
  for (int i = 0; i < 4; i++) { L->ple[i].idx = (uint32_t)(i % 2); L->ple[i].track_id = base + 1 + (uint32_t)(i % n); L->ple[i].playlist_id = 10 + (uint32_t)(i / 2); } }
/* the synthetic track, loaded as the sim loads one (no decoder thread) */
static int la_load(app_t *a, const char *td) { char m[700], d[700], e[700];
  snprintf(m, sizeof m, "%s/synth_caseD_lame.mp3", td); snprintf(d, sizeof d, "%s/synth_caseD.DAT", td); snprintf(e, sizeof e, "%s/synth_caseD.EXT", td);
  return app_load_files(a, m, d, e, 0); }
/* a key through the reader's mailbox, as the 1 ms reader posts one (under the lock), then the main loop's pass over it */
static void la_key(app_t *a, int key) { int64_t t = now_us();
  la_lock(&a->mx); mdj_rd_push_key(&a->rd, key, key, 1, 0, t, 1000); mdj_rd_push_key(&a->rd, key, key, 0, 0, t + 1000, 1000); la_unlock(&a->mx);
  app_input_drain(a); }

static int unit_part(const char *td) {
  char stick[64]; snprintf(stick, sizeof stick, "/nonexistent/lockalloc");   /* (a sim app: nothing is mounted or written there) */
  app_t *a = la_app(stick);

  printf("[0] the hooks count, and reach the player\n");
  { la_preset(); la_lock(&a->mx); la_fprintf("lockalloc_test.c", __LINE__, stderr, "lockalloc: a print with the deck lock held (the test's own)\n"); la_unlock(&a->mx);
    CHECK(la_pn == 1 && la_pcalls == 1 && la_held == 0, "(test player 6g) the print hooks count: the test's own print under the deck lock counted under it (%d of %d)", la_pn, la_pcalls); la_preset();
    la_reset(); la_lock(&a->mx); void *p = la_malloc(16, "lockalloc_test.c", __LINE__); la_free(p, "lockalloc_test.c", __LINE__); la_unlock(&a->mx);
    int n0 = la_n, h0 = la_held; la_reset(); int r = la_load(a, td);
    CHECK(n0 == 2 && h0 == 0, "the test's own malloc and free under the deck lock: %d counted under it (want 2), the lock let go (%d held)", n0, h0);
    CHECK(r == 0 && a->deck && la_locks > 0 && la_calls > 10, "the synthetic track loads through the hooked player: %d lock(s) taken, %d allocator call(s) (%s)", la_locks, la_calls, r == 0 ? "loaded" : "NOT loaded"); }

  printf("[1] a track unloaded by the next load and at the end (app_unload: the deck and its stretcher's buffers)\n");
  { int kl = a->deck && a->deck->kl_ready; la_reset(); int r = la_load(a, td); int n1 = la_n, f1 = la_frees; const char *w1 = la_say();
    CHECK(kl && r == 0 && n1 == 0 && f1 >= 6, "the second load: no allocator call under the deck lock (%s); the old deck and its stretcher freed after it (%d frees)", w1, f1);
    la_reset(); a->cue_write = 0; app_unload(a); int n2 = la_n, f2 = la_frees;
    CHECK(!a->deck && !a->have_track && n2 == 0 && f2 >= 6, "the unload: no allocator call under the deck lock (%s); %d frees after it", la_say(), f2); }

  printf("[2] the LINK library arriving over the one browsed, then unchanged (app_link_poll)\n");
  { la_lib(&a->rlib, 100, 3); a->have_rlib = 1; a->rlib_ip = 0x7f000001u; a->sim_link = 1; a->peer_ip = 0x7f000001u;
    memset(&a->lj, 0, sizeof a->lj); la_lib(&a->lj.lib, 200, 5); a->lj.ip = 0x7f000001u; snprintf(a->lj.name, sizeof a->lj.name, "MDJ sim"); a->lj.bytes = 4096; a->lj.screen = a->screen;
    a->lj_running = 1; a->lj_thread = 0; MDJ_LINK_SET(a->lj_state, LJ_OK);
    la_reset(); int r = app_link_poll(a); int n1 = la_n, f1 = la_frees; const char *w1 = la_say();
    CHECK(r == 1 && a->have_rlib && a->rlib.n == 5 && a->rlib.t[0].id > 200 && a->browse_remote && n1 == 0 && f1 >= 7,
          "the new library browsed (%u tracks): no allocator call under the deck lock (%s); the old one freed after it (%d frees)", a->rlib.n, w1, f1);
    a->lj_running = 1; MDJ_LINK_SET(a->lj_state, LJ_SAME); la_reset(); r = app_link_poll(a);
    CHECK(r == 1 && a->rlib.n == 5 && la_n == 0, "unchanged since our copy (LJ_SAME): kept, browsed again, no allocator call under the deck lock (%s)", la_say()); }

  printf("[3] the stick pulled with its library and a playlist open (app_stick_gone)\n");
  { a->browse_remote = 0; la_lib(&a->lib, 300, 4); a->have_lib = 1; a->stick_present = 1; a->screen = SCREEN_BROWSE; a->br.mode = 1; a->br.sel = 1;
    int op = mdj_browse_open_selected(&a->br, &a->lib);                          /* (a playlist open: its list's index allocated, the test's own call) */
    la_reset(); app_stick_gone(a); int n1 = la_n, f1 = la_frees;
    CHECK(op && !a->have_lib && !a->stick_present && a->screen == SCREEN_DECK && n1 == 0 && f1 >= 7,
          "the library dropped: no allocator call under the deck lock (%s); freed after it (%d frees)", la_say(), f1); }

  printf("[4] the drain's keys: BROWSE into a playlist, BACK, SORT, then BACK and MENU out of the LINK player's list\n");
  { free(a->br.idx); a->br.idx = 0; la_lib(&a->lib, 400, 6); a->have_lib = 1; a->stick_present = 1; a->browse_remote = 0;
    a->screen = SCREEN_BROWSE; a->br.mode = 1; a->br.sel = 0; a->br.rows = 18;
    la_reset(); la_key(a, K_BROWSE_PUSH); int n1 = la_n; const char *w1 = la_say();
    CHECK(a->br.mode == 2 && a->br.idx && a->br.nidx == 2 && n1 == 0, "BROWSE on a playlist: opened (%d rows), its list's index allocated with the lock let go; no allocator call under it (%s)", a->br.nidx, w1);
    la_reset(); la_key(a, K_BACK); la_key(a, K_BACK); int m0 = a->br.mode; uint32_t first = a->lib.t[0].id; la_key(a, K_SORT); int n2 = la_n;
    CHECK(m0 == 0 && a->br.sort == 1 && a->lib.t[0].id != first && n2 == 0, "BACK twice to the track list, SORT (by artist: resorted): no allocator call under the deck lock (%s)", la_say());
    if (a->have_rlib) mdj_lib_free(&a->rlib); la_lib(&a->rlib, 500, 3); a->have_rlib = 1; a->rlib_ip = 0x7f000001u; a->browse_remote = 1; a->screen = SCREEN_BROWSE; a->br.mode = 0;
    la_reset(); la_key(a, K_BACK); int n3 = la_n; int left = !a->browse_remote; a->browse_remote = 1; a->screen = SCREEN_BROWSE; a->br.mode = 0;
    la_key(a, K_MENU); int n4 = la_n;
    CHECK(left && !a->browse_remote && a->br.idx && n3 == 0 && n4 == 0, "BACK and MENU out of the LINK player's list (app_link_leave): no allocator call under the deck lock (%s)", la_say()); }

  printf("[5] the LINK player falling silent while its list is browsed (app_sync_step's leave)\n");
  { a->browse_remote = 1; a->have_rlib = 1; a->rlib_ip = 0x0a000002u; a->sim_link = 0; a->link_open = 0; a->screen = SCREEN_BROWSE;
    la_reset(); app_sync_step(a, now_us());
    CHECK(!a->browse_remote && a->br.idx && la_n == 0, "back to our own library: no allocator call under the deck lock (%s)", la_say()); }

  printf("[6] the playlist's index cannot be allocated: BROWSE refused, its line said with the deck lock let go\n");
  { free(a->br.idx); a->br.idx = 0; a->browse_remote = 0; a->screen = SCREEN_BROWSE; a->br.mode = 1; a->br.sel = 0; a->br.rows = 18;
    la_fail_n = MDJ_BROWSE_MAX; la_oom_said = la_oom_held = 0; la_reset(); la_key(a, K_BROWSE_PUSH); la_fail_n = 0;
    CHECK(a->br.mode != 2 && !a->br.idx && la_oom_said == 1 && la_oom_held == 0 && la_n == 0,
          "refused (mode %d, index %s); the no-memory line said %d time(s), %d with the deck lock held (want 1 and 0); no allocator call under the lock (%s)",
          a->br.mode, a->br.idx ? "made" : "none", la_oom_said, la_oom_held, la_say()); }

  printf("[7] (test player 6g, DECISIONS Q199's second item) the main loop's lines made with the deck lock held: written once it is let go, in order\n");
  { int pn0 = la_pn; int r = la_load(a, td); la_preset(); a->screen = SCREEN_DECK;
    la_key(a, K_MASTER_TEMPO);                                                    /* act_key under the lock: "keylock: MASTER TEMPO on" */
    la_lock(&a->mx); a->rd.bank_flips++; a->rd.bank_now = 1; la_unlock(&a->mx); app_input_drain(a);   /* the hot cue bank's toast and line, under the lock */
    la_key(a, K_TEMPO_RANGE);                                                     /* a toast under the lock */
    la_key(a, K_MASTER_TEMPO);                                                    /* "... off" */
    const char *o = la_out, *k1 = strstr(o, "keylock: MASTER TEMPO on"), *b1 = k1 ? strstr(k1, "hot cue bank: the buttons now drive E-H") : 0, *t1 = b1 ? strstr(b1, "toast: TEMPO RANGE") : 0, *k2 = t1 ? strstr(t1, "keylock: MASTER TEMPO off") : 0;
    CHECK(r == 0 && k1 && b1 && t1 && k2, "MASTER TEMPO on, the hot cue bank flipped (its toast and line), TEMPO RANGE (a toast), MASTER TEMPO off, each acted on with the deck lock held: their lines out, in that order");
    CHECK(la_pn == 0 && la_pcalls >= 4 && la_shared == 0, "... none of them printed with the lock held (%d of %d prints: %s): each buffered, copied while the lock was held and written as it was let go (%d written from the shared buffer, which the next holder could overwrite) (before test player 6g each was a print under the lock)", la_pn, la_pcalls, la_psay(), la_shared);
    CHECK(pn0 == 0, "[1] to [6]: no stdio print made with the deck lock held (%d)", pn0);
    a->cue_write = 0; app_unload(a); }

  if (a->have_lib) mdj_lib_free(&a->lib); if (a->have_rlib) mdj_lib_free(&a->rlib); free(a->br.idx); free(a->deck_snap); free(a);
  return 0; }

int main(int argc, char **argv) {
  setvbuf(stdout, 0, _IOLBF, 0); signal(SIGPIPE, SIG_IGN);
  if (argc >= 3 && !strcmp(argv[1], "--unit")) unit_part(argv[2]);
  else if (argc >= 2 && !strcmp(argv[1], "--sim")) {
    char **v = calloc((size_t)argc + 1, sizeof *v); v[0] = "mdj_player"; for (int i = 1; i < argc; i++) v[i] = argv[i];   /* (--sim the player's own) */
    la_reset(); la_preset(); int r = mdj_player_main(argc, v); free(v);
    printf("the session: exit %d, %d lock(s) taken, %d allocator call(s), %d under the deck lock\n", r, la_locks, la_calls, la_n);
    CHECK(r == 0 && la_locks > 0 && la_calls > 0, "the session ran through the hooked player (exit %d)", r);
    CHECK(la_n == 0, "no allocator call under the deck lock (%s)", la_say());
    CHECK(la_pn == 0 && la_pcalls > 0, "(test player 6g) no stdio print with the deck lock held: %d of %d prints (%s)", la_pn, la_pcalls, la_psay()); }
  else { fprintf(stderr, "usage: lockalloc_test --unit TESTDATA_DIR | --sim PLAYER_ARGS...\n"); return 2; }
  if (fails) { printf("FAILED: %d failure(s)\n", fails); return 1; }
  printf("PASSED: 0 failure(s)\n"); return 0; }
