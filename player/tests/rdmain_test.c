/* rdmain_test — the player's own input path, its real functions (src/mdj_player.c included whole, its main renamed;
 * FINDINGS Addendum 78 §11-§14; DECISIONS Q147, Q157). A socketpair stands in for /dev/keyb (a 43-byte record a read,
 * the player's end non-blocking as the device's, the LED records written back on it); the deck is loaded from the
 * synthetic track without its decoder thread, and no audio thread runs, so that ThreadSanitizer sees the 1 ms reader,
 * the main loop's functions and this test's threads only (the window's lock-free decoder/audio split, which it reports
 * on its own, is left out, as the independent check of test player 6a advised).
 *   [1] (it had a switch that kept the reader off, until release A65)
 *   [2] the main loop with the reader off, against test player 5.1: a scripted session read once a pass by
 *       app_input_pass, as main runs it: every key edge acted on in the pass that read it, in 5.1's order (the buttons'
 *       order within a read); the jog model fed once a pass with that read's own count, time and touch, mdj_jog's
 *       arguments exactly as 5.1's main loop gave them; the fader in its pass; the hatch's two prompts and its
 *       hand-over in the passes 5.1's handler (mdj_hatch_buttons) gives them; nothing left waiting after a pass; the
 *       LED records app_leds writes, every fourth pass, the very bytes 5.1's writer (leds_of_51) writes for the same
 *       states, a record the driver refuses tried again with the next state by both
 *   [3] the real reader thread (app_reader, started as main starts it) beside the device main loop's own functions
 *       (app_input_pass, app_leds, app_draw, app_jog, app_cue_tick, app_track_ended, app_sync_step, app_minute_log,
 *       app_jogrec_poll), a feeder pressing every key the MDJ-900's map gives but the browser's and the loads' (since
 *       test player 6i the source buttons, USB and LINK, among the browser's: FINDINGS Addendum 96 §1), turning the
 *       jog, the knob and the fader, then the hatch: TEMPO RANGE acted on by the main loop, never the reader; every
 *       edge acted on once, in the order made; on the reader's thread only the deck-only keys (this test's own list,
 *       test player 6a's: FINDINGS Addendum 78 §1); nothing lost; every LED record 14 bytes with the stick's mux; the
 *       hand-over arrives; the main loop holding the deck lock 30 ms: the reader does not wait for it (the player's
 *       count, DECISIONS Q157) and goes on; since test player 6f2, with a per-frame record running (g_fr_on), the
 *       reader's own counts read in its tick and stored (app_fr_ru: its voluntary context switches counted)
 *   [4] the order across a key that lets the lock go (the check's X6): BROWSE's push loads a track whose file blocks (a
 *       FIFO) while the drain has the lock released; a HOT CUE read meanwhile is not acted on until that key is done
 *   [5] CONTINUE's load (the check's finding 3): the track ends and the next one's file blocks; a HOT CUE read
 *       meanwhile is not acted on during the load (the reader holds off, as during a key's load), and is acted on after
 *       it (that file turns out to be no track: since release A64 CONTINUE then looks for another one with the main
 *       loop's next pass, and the key waits for that too)
 *   [6] (release A59, FINDINGS Addendum 82 §2: the independent check of 6a's follow-up found the reader's no-allocation
 *       rule pinned only by reading the source) over [3]-[5], no allocator call (malloc, calloc, realloc, free, strdup:
 *       the player's own calls, counted by thread) on the reader's thread once its function runs — its step, the
 *       deck-only keys it acts on and every callee of theirs
 *   [7] (test player 6g's fix round, its independent check's L6: SAFETY D5's "nothing is printed with the deck lock
 *       held" rested for the reader on verify.sh's lexical leg, which reads no callee) over [3]-[5], no stdio call on
 *       the reader's thread (fprintf, vfprintf, printf, fwrite, fputs, fputc, putc, putchar, puts, perror, fflush:
 *       every one the player's sources and headers make, hooked before the first of them is included), with the deck
 *       lock or without it — its step, the deck-only keys it acts on and every callee of theirs — and nothing said
 *       there even through the player's fprintf (its count of the lines that thread said, 0); and a line said on the
 *       real reader's thread through the player's fprintf (from act_deck_key's hook, a key acted on in the reader)
 *       is not printed — no stdio call there — but counted, and the main loop's own app_rd_say says so once; and every
 *       deck-only key (this test's list) acted on as the reader acts on one (act_deck_key under the deck lock) on a
 *       thread named as the reader, down and up, unshifted and with SHIFT, from four states of the deck
 *       (playing in CDJ mode, paused the CDJ's way, standing on its cue point, VINYL with SLIP on and a loop running):
 *       no stdio call there, nothing said through the player's fprintf, and no allocator call either ([6]'s count)
 *   [8] (release A65) which keys the reader may act on, asked of the player's own app_key_deck_only for every key there
 *       is: this test's list and no other, and PLAY not while the deck follows another one (BEAT SYNC on and not
 *       master); each AUTO LOOP key has its own length and name; and each of these keys does something to the deck, in
 *       one of three states of it. Which keys are timed (the latency probe, and the other players told at once), and
 *       which are the browser's. What SHIFT makes of BEAT JUMP, whose size is the reader's own copy of the setting, and
 *       of MEMORY. And a LOOP ROLL that is let go on another track than it was pressed on leaves that one's loop alone
 * A run that does not end in 300 s fails, saying so. usage: rdmain_test TESTDATA_DIR WORK_DIR */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <stdarg.h>
#include "common/mdj_thread.h" /* MDJ_LOAD, MDJ_STORE (release A63 step 2: the one pair) */
/* the reader's thread, as it names itself in hm_reader ([6], [7]) */
static pthread_t g_rd_self;
static int g_rd_self_set;

/* (atomic: a thread started in [3] may look while [4]'s reader names itself) */
static int hm_on_rd(void) {
  return __atomic_load_n(&g_rd_self_set, __ATOMIC_ACQUIRE) && pthread_equal(pthread_self(), MDJ_LOAD(g_rd_self));
}

/* [7] (test player 6g's fix round): every stdio output call of the player's sources and headers (hooked before the
 * first of them is included), counted when the reader's thread makes it, the first one's name kept; the text written to
 * stderr kept, for the main loop's line */
static int g_rd_stdio;
static char g_rd_stdio_first[32];
static char g_err[1 << 16];
static size_t g_errn;
static pthread_mutex_t g_err_mx = PTHREAD_MUTEX_INITIALIZER;

static void hm_stdio(const char *w) {
  if (hm_on_rd() && __atomic_fetch_add(&g_rd_stdio, 1, __ATOMIC_RELAXED) == 0)
    snprintf(g_rd_stdio_first, sizeof g_rd_stdio_first, "%s", w);
}

static size_t err_len(void) {
  pthread_mutex_lock(&g_err_mx);
  size_t n = g_errn;
  pthread_mutex_unlock(&g_err_mx);
  return n;
}

static void hm_err(FILE *f, const char *s, size_t n) {
  if (f != stderr || !s)
    return;
  pthread_mutex_lock(&g_err_mx);
  if (n > sizeof g_err - 1 - g_errn)
    n = sizeof g_err - 1 - g_errn;
  memcpy(g_err + g_errn, s, n);
  g_errn += n;
  g_err[g_errn] = 0;
  pthread_mutex_unlock(&g_err_mx);
}

static int hm_vfprintf(FILE *f, const char *fmt, va_list ap) {
  hm_stdio("vfprintf");
  char b[700];
  va_list c;
  va_copy(c, ap);
  int n = vsnprintf(b, sizeof b, fmt, c);
  va_end(c);
  if (n > 0)
    hm_err(f, b, (size_t)n < sizeof b ? (size_t)n : sizeof b - 1);
  return vfprintf(f, fmt, ap);
}

__attribute__((format(printf, 2, 3))) static int hm_fprintf(FILE *f, const char *fmt, ...) {
  hm_stdio("fprintf");
  va_list ap;
  va_start(ap, fmt);
  char b[700];
  va_list c;
  va_copy(c, ap);
  int n = vsnprintf(b, sizeof b, fmt, c);
  va_end(c);
  if (n > 0)
    hm_err(f, b, (size_t)n < sizeof b ? (size_t)n : sizeof b - 1);
  int r = vfprintf(f, fmt, ap);
  va_end(ap);
  return r;
}

__attribute__((format(printf, 1, 2))) static int hm_printf(const char *fmt, ...) {
  hm_stdio("printf");
  va_list ap;
  va_start(ap, fmt);
  int r = vprintf(fmt, ap);
  va_end(ap);
  return r;
}

static void hm_perror(const char *s) {
  hm_stdio("perror");
  perror(s);
}

static int hm_fputs(const char *s, FILE *f) {
  hm_stdio("fputs");
  hm_err(f, s, strlen(s));
  return fputs(s, f);
}

static int hm_puts(const char *s) {
  hm_stdio("puts");
  return puts(s);
}

static int hm_fputc(int c, FILE *f) {
  hm_stdio("fputc");
  return fputc(c, f);
}

static int hm_putchar(int c) {
  hm_stdio("putchar");
  return putchar(c);
}

static size_t hm_fwrite(const void *p, size_t n, size_t m, FILE *f) {
  hm_stdio("fwrite");
  hm_err(f, (const char *)p, n * m);
  return fwrite(p, n, m, f);
}

static int hm_fflush(FILE *f) {
  hm_stdio("fflush");
  return fflush(f);
}

#define fprintf(...)  hm_fprintf(__VA_ARGS__)
#define printf(...)   hm_printf(__VA_ARGS__)
#define vfprintf(...) hm_vfprintf(__VA_ARGS__)
#define perror(s)     hm_perror(s)
#define fputs(s, f)   hm_fputs(s, f)
#define puts(s)       hm_puts(s)
#undef putc
#undef fputc
#undef putchar
#define putc(c, f)         hm_fputc(c, f)
#define fputc(c, f)        hm_fputc(c, f)
#define putchar(c)         hm_putchar(c)
#define fwrite(p, n, m, f) hm_fwrite(p, n, m, f)
#define fflush(f)          hm_fflush(f)
/* the player's allocator calls, counted when the reader's thread makes them ([6]; the thread names itself in hm_reader,
 * after the start trampoline has freed its boot record, which mdj_thread.h does before the thread's function runs, by
 * design: SAFETY D5) */
static int g_rd_alloc;
static char g_rd_alloc_first[32];

static void hm_alloc_note(const char *w) {
  if (hm_on_rd() && __atomic_fetch_add(&g_rd_alloc, 1, __ATOMIC_RELAXED) == 0)
    snprintf(g_rd_alloc_first, sizeof g_rd_alloc_first, "%s", w);
}

static void *hm_malloc(size_t n) {
  hm_alloc_note("malloc");
  return malloc(n);
}

static void *hm_calloc(size_t n, size_t m) {
  hm_alloc_note("calloc");
  return calloc(n, m);
}

static void *hm_realloc(void *p, size_t n) {
  hm_alloc_note("realloc");
  return realloc(p, n);
}

static void hm_free_(void *p) {
  hm_alloc_note("free");
  free(p);
}

static char *hm_strdup(const char *x) {
  hm_alloc_note("strdup");
  return strdup(x);
}

#define malloc(n)     hm_malloc(n)
#define calloc(n, m)  hm_calloc(n, m)
#define realloc(p, n) hm_realloc(p, n)
#define free(p)       hm_free_(p)
#define strdup(x)     hm_strdup(x)
#include "dj/mdj_deck.h" /* before the player: the jog model's feed is wrapped below around the real mdj_jog */
static void hm_jog(mdj_deck_t *d, int16_t delta, uint32_t dt_us, int touched);
#define mdj_jog(d, x, t, h) hm_jog(d, x, t, h)
static void hm_act(int key, int down);
#define MDJ_ACT_HOOK(a, key, down, shift) hm_act(key, down)
#define main                              mdj_player_main
#include "mdj_player.c"
#include "only_tests.h"
#undef main
#undef malloc
#undef calloc
#undef realloc
#undef free
#undef strdup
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
#include "check.h"

/* app_reader, as main starts it */
static void *hm_reader(void *a) {
  MDJ_STORE(g_rd_self, pthread_self());
  __atomic_store_n(&g_rd_self_set, 1, __ATOMIC_RELEASE);
  return app_reader(a);
}

static pid_t g_main_tid;

static int tid(void) {
  return (int)syscall(SYS_gettid);
}

static void sleep_us(long us) {
  struct timespec r;
  r.tv_sec = us / 1000000;
  r.tv_nsec = (us % 1000000) * 1000;
  while (nanosleep(&r, &r) != 0 && errno == EINTR) {
  }
}

/* the deck-only keys, test player 6a's list (FINDINGS Addendum 78 §1), this test's own copy: the only keys the reader
 * may act on (PLAY but with BEAT SYNC on and not master: no sync runs here) */
static const int DECK_ONLY[] = {
    K_PLAY,           K_CUE,           K_HOT1,        K_HOT2,        K_HOT3,         K_HOT4,          K_HOT5,
    K_HOT6,           K_HOT7,          K_HOT8,        K_LOOP_IN,     K_LOOP_OUT,     K_RELOOP,        K_LOOP_HALF,
    K_LOOP_DOUBLE,    K_AUTOLOOP,      K_CALL_PREV,   K_CALL_NEXT,   K_SLIP,         K_DIR_REVERSE,   K_BEAT_LOOP,
    K_BEAT_JUMP_BACK, K_BEAT_JUMP_FWD, K_MEMORY,      K_DELETE,      K_SEARCH_BACK,  K_SEARCH_FWD,    K_PITCH_BEND_DOWN,
    K_PITCH_BEND_UP,  K_AUTO_LOOP_2,   K_AUTO_LOOP_4, K_AUTO_LOOP_8, K_AUTO_LOOP_16, K_AUTO_LOOP_1_8, K_AUTO_LOOP_1_4,
    K_AUTO_LOOP_1_2,  K_AUTO_LOOP_1,   K_LOOP_ROLL};
static uint8_t g_deck_only[K__N];

/* every key acted on (its callers hold the deck lock: the log is written under it) */
typedef struct {
  int16_t key;
  uint8_t down, by_reader;
  int pass;
} act_t;

#define NACT 200000
static act_t g_act[NACT];
static int g_nact, g_viol, g_viol_key = -1, g_viol_load;
static int g_pass, g_in_load; /* atomics: [2]'s pass; [4]/[5]: the blocking load under way */
static int g_say_on_rd; /* (atomic) [7]: the next key the reader acts on says a line through the player's fprintf */
static uint8_t g_rd_keys[K__N];      /* [7]: the keys the reader acted on, over [3]-[5] (its thread only writes them) */
static int16_t g_sweep_buf[256 * 2]; /* [7]: the sweep's renders */

static void hm_act(int key, int down) {
  int rd = tid() != g_main_tid;
  if (rd && key >= 0 && key < K__N)
    g_rd_keys[key] = 1;
  /* (app_fprintf) */
  if (rd && down && __atomic_exchange_n(&g_say_on_rd, 0, __ATOMIC_RELAXED))
    fprintf(stderr, "rdmain: a line said on the reader's thread (%s)\n",
            key >= 0 && key < K__N ? mdj_key_names[key] : "?");
  if (rd && (key < 0 || key >= K__N || !g_deck_only[key])) {
    g_viol++;
    g_viol_key = key;
  }
  if (rd && MDJ_LOAD(g_in_load))
    g_viol_load++;
  if (g_nact < NACT) {
    g_act[g_nact].key = (int16_t)key;
    g_act[g_nact].down = (uint8_t)!!down;
    g_act[g_nact].by_reader = (uint8_t)rd;
    g_act[g_nact].pass = MDJ_LOAD(g_pass);
    g_nact++;
  }
}

/* every feed of the jog model (its callers hold the deck lock too) */
typedef struct {
  int16_t delta;
  uint32_t dt;
  uint8_t touched, by_reader;
  int pass;
} jog_t;

#define NJOG 200000
static jog_t g_jog[NJOG];
static int g_njog;

static void hm_jog(mdj_deck_t *d, int16_t delta, uint32_t dt_us, int touched) {
  if (g_njog < NJOG) {
    g_jog[g_njog].delta = delta;
    g_jog[g_njog].dt = dt_us;
    g_jog[g_njog].touched = (uint8_t)!!touched;
    g_jog[g_njog].by_reader = (uint8_t)(tid() != g_main_tid);
    g_jog[g_njog].pass = MDJ_LOAD(g_pass);
    g_njog++;
  }
  (mdj_jog)(d, delta, dt_us, touched);
}

/* a 43-byte record as device1_read fills it */
static void put32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

static void rec_make(uint8_t *b, const uint32_t bank[3], int shift, int eject, int touched, int rot, int jog,
                     int32_t pitch) {
  memset(b, 0, MDJ_KEYB_REC);
  for (int i = 0; i < 3; i++)
    put32(b + 4 * i, bank[i]);
  put32(b + 12, (uint32_t)pitch);
  b[16] = (uint8_t)(rot & 0xff);
  b[17] = (uint8_t)((rot >> 8) & 0xff);
  b[30] = (uint8_t)!eject;
  b[32] = (uint8_t)!shift;
  b[34] = (uint8_t)!!touched;
  b[41] = (uint8_t)(jog & 0xff);
  b[42] = (uint8_t)((jog >> 8) & 0xff);
}

static uint32_t pos_of(const app_t *a, int k) {
  return ((uint32_t)a->inp.km.bank[k] << 16) | a->inp.km.centre[k];
}

/* an app as main sets one up for the device (the MDJ-900, unit type 0x0d), its /dev/keyb a socketpair: sv[0] the
 * player's */
static app_t *hm_app(const char *stick, int sv[2]) {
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
  a->inp.unit_type = 0x0d;
  a->inp.npads = mdj_unit_pads(a->inp.unit_type);
  mdj_keymap_unit(&a->inp.km, a->inp.unit_type);
  mdj_led_unit(a->inp.unit_type);
  mdj_jog_attach(&a->ui.jog, -1, a->inp.unit_type);
  if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv)) {
    perror("socketpair");
    exit(2);
  }
  fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);
  fcntl(sv[1], F_SETFL, fcntl(sv[1], F_GETFL) | O_NONBLOCK);
  /* (as mdj_out_open) */
  memset(&a->ui.out, 0, sizeof a->ui.out);
  a->ui.out.keyb_fd = sv[0];
  a->ui.out.vfd_fd = -1;
  a->ui.out.usb = MDJ_USB_MSD;
  a->ui.out.have_valid = 0;
  a->ui.out.dirty = 1;
  a->ui.out.muted = 1;
  a->ui.have_out = 1;
  return a;
}

/* the synthetic track loaded as the device loads one, but for its decoder thread (the sim's way: no thread) */
static int hm_load(app_t *a, const char *td) {
  char m[600], d[600], e[600];
  snprintf(m, sizeof m, "%s/synth_caseD_lame.mp3", td);
  snprintf(d, sizeof d, "%s/synth_caseD.DAT", td);
  snprintf(e, sizeof e, "%s/synth_caseD.EXT", td);
  a->simu.sim = 1;
  int r = app_load_files(a, m, d, e, 0);
  a->simu.sim = 0;
  return r;
}

/* a library of two tracks on the stick: "/a.mp3" (the one loaded, id 1) and "/b.mp3" (id 2, a FIFO here: its load
 * blocks) */
static void hm_lib(app_t *a) {
  mdj_lib_t *L = &a->nav.lib;
  memset(L, 0, sizeof *L);
  L->t = calloc(2, sizeof(mdj_track_t));
  L->n = 2;
  L->cap_t = 2;
  for (int i = 0; i < 2; i++) {
    L->t[i].id = (uint32_t)(i + 1);
    snprintf(L->t[i].title, sizeof L->t[i].title, "track %d", i + 1);
    snprintf(L->t[i].path, sizeof L->t[i].path, "/%c.mp3", 'a' + i);
    snprintf(L->t[i].anlz, sizeof L->t[i].anlz, "/%c.DAT", 'a' + i);
  }
  a->nav.have_lib = 1;
  a->nav.br.mode = 0;
  a->nav.br.rows = 18;
  a->trk.cur_track_id = 1;
  a->trk.track_remote = 0;
  a->nav.browse_remote = 0;
}

static void hm_reader_stop(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  MDJ_STORE(a->inp.rd.stop, 1);
  pthread_mutex_unlock(&a->dk.mx);
  pthread_join(a->inp.rd_th, 0);
  a->inp.rd_thread = 0;
  __atomic_store_n(&g_rd_self_set, 0, __ATOMIC_RELEASE);
}

static void hm_free(app_t *a, int sv[2]) {
  if (a->trk.have_track) {
    a->trk.cue_write = 0;
    app_unload(a);
  }
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  close(sv[0]);
  close(sv[1]);
  free(a);
}

/* [3]'s feeder: the hammer of the independent check of test player 6a, made a test */
typedef struct {
  int key, bank, shifted;
  uint32_t centre;
} btn_t;

static btn_t BTN[K__N];
static int nbtn;
/* the feeder's own, read by main after the join */
static act_t g_edge[NACT];
static int g_nedge;
static long g_sent, g_led_recs, g_led_badmux, g_led_badlen;
static int g_sv[2], g_nrec = 4000;
static app_t *g_a;
static uint32_t g_rng = 20261123u;

static uint32_t rnd(uint32_t n) {
  g_rng = g_rng * 1103515245u + 12345u;
  return (g_rng >> 8) % n;
}

static void leds_take(void) {
  uint8_t b[64];
  ssize_t n;
  while ((n = recv(g_sv[1], b, sizeof b, MSG_DONTWAIT)) > 0) {
    g_led_recs++;
    if (n != MDJ_LED_BYTES)
      g_led_badlen++;
    else if (b[12] != MDJ_USB_MSD || b[13])
      g_led_badmux++;
  }
}

static void feed(const uint32_t *banks, int shift, int eject, int32_t pitch, int rot, int jog, int touched) {
  uint8_t r[MDJ_KEYB_REC];
  rec_make(r, banks, shift, eject, touched, rot, jog, pitch);
  while (send(g_sv[1], r, sizeof r, 0) < 0) {
    if (errno != EINTR && errno != EAGAIN)
      break;
    sleep_us(500);
  }
  g_sent++;
  leds_take();
}

static void edge(int key, int down) {
  if (g_nedge < NACT) {
    g_edge[g_nedge].key = (int16_t)key;
    g_edge[g_nedge].down = (uint8_t)down;
    g_nedge++;
  }
}

static void pause_(void) {
  uint32_t p = rnd(100);
  if (p < 70)
    sleep_us(1000);
  else if (p < 90) {
  } else
    sleep_us(3000 + rnd(17000));
}

static void *feeder(void *arg) {
  (void)arg;
  const uint32_t idle = MDJ_LADDER_NONE;
  uint32_t banks[3] = {idle, idle, idle};
  int held[3] = {-1, -1, -1}, touched = 0;
  int32_t pitch = 0;
  for (int i = 0; i < g_nrec; i++) {
    int rot = 0, jog = 0;
    uint32_t act = rnd(100);
    if (act < 45) {
      int b = (int)rnd(3);
      if (held[b] >= 0) {
        edge(BTN[held[b]].key, 0);
        banks[b] = idle;
        held[b] = -1;
      } else {
        int c[K__N], nc = 0;
        for (int k = 0; k < nbtn; k++)
          if (BTN[k].bank == b && !BTN[k].shifted)
            c[nc++] = k;
        if (nc) {
          int k = c[rnd((uint32_t)nc)];
          held[b] = k;
          banks[b] = ((uint32_t)b << 16) | BTN[k].centre;
          edge(BTN[k].key, 1);
        }
      }
    } else if (act < 50 && held[0] < 0 && held[1] < 0 && held[2] < 0) {
      int c[K__N], nc = 0;
      for (int k = 0; k < nbtn; k++)
        if (BTN[k].shifted)
          c[nc++] = k;
      if (nc) {
        int k = c[rnd((uint32_t)nc)], b = BTN[k].bank;
        uint32_t bk[3] = {idle, idle, idle};
        feed(bk, 1, 0, pitch, 0, 0, touched);
        pause_();
        bk[b] = ((uint32_t)b << 16) | BTN[k].centre;
        edge(BTN[k].key, 1);
        feed(bk, 1, 0, pitch, 0, 0, touched);
        pause_();
        bk[b] = idle;
        edge(BTN[k].key, 0);
        feed(bk, 1, 0, pitch, 0, 0, touched);
        pause_();
      }
    } else if (act < 60)
      rot = (rnd(2) ? 1 : -1) * (int)(1 + rnd(3));
    else if (act < 75)
      jog = (int)rnd(41) - 20;
    else if (act < 77)
      touched = !touched;
    else if (act < 80)
      pitch = (int32_t)rnd(801) - 400;
    feed(banks, 0, 0, pitch, rot, jog, touched);
    pause_();
  }
  for (int b = 0; b < 3; b++)
    if (held[b] >= 0) {
      edge(BTN[held[b]].key, 0);
      banks[b] = idle;
      held[b] = -1;
      feed(banks, 0, 0, pitch, 0, 0, touched);
      sleep_us(1000);
    }
  /* the hatch: SHIFT+EJECT held 3.3 s, then let go */
  for (int i = 0; i < 3300; i++) {
    feed(banks, 1, 1, pitch, 0, 0, 0);
    sleep_us(1000);
  }
  for (int i = 0; i < 200; i++) {
    feed(banks, 0, 0, pitch, 0, 0, 0);
    sleep_us(1000);
  }
  return 0;
}

/* [4], [5]: the FIFO's other end. Its open returns when the player's load opens the file: the load is under way, the
 * deck lock released; then a HOT CUE 1 press is sent, read by the reader (the read that takes a record steps it, acting
 * on it or posting it) and given 5 ms more, and the FIFO closed (the load then fails: EOF) */
static struct {
  const char *fifo;
  long reads_after;
  int done, sent_hot;
} g_fs;

static void *fifo_server(void *arg) {
  app_t *a = arg;
  /* (blocks until the load opens it) */
  int fd = open(g_fs.fifo, O_WRONLY);
  if (fd < 0) {
    __atomic_store_n(&g_fs.done, -1, __ATOMIC_RELEASE);
    return 0;
  }
  MDJ_STORE(g_in_load, 1);
  pthread_mutex_lock(&a->dk.mx);
  long r0 = a->inp.rd.reads;
  pthread_mutex_unlock(&a->dk.mx);
  const uint32_t idle = MDJ_LADDER_NONE;
  uint32_t banks[3] = {idle, idle, idle};
  banks[a->inp.km.bank[K_HOT1]] = pos_of(a, K_HOT1);
  uint8_t r[MDJ_KEYB_REC];
  rec_make(r, banks, 0, 0, 0, 0, 0, 0);
  if (send(g_sv[1], r, sizeof r, 0) == (ssize_t)sizeof r)
    g_fs.sent_hot = 1;
  long now_reads = r0;
  for (int i = 0; i < 2000 && now_reads < r0 + 1; i++) {
    sleep_us(1000);
    pthread_mutex_lock(&a->dk.mx);
    now_reads = a->inp.rd.reads;
    pthread_mutex_unlock(&a->dk.mx);
  }
  g_fs.reads_after = now_reads - r0;
  sleep_us(5000);
  MDJ_STORE(g_in_load, 0);
  close(fd);
  __atomic_store_n(&g_fs.done, 1, __ATOMIC_RELEASE);
  return 0;
}

/* [7]: every deck-only key acted on as the reader acts on one (act_deck_key under the deck lock), on a thread named as
 * the reader both here and in the player (g_rdt: as app_reader names its own), each down and up, unshifted and with
 * SHIFT, from four states of the deck: playing in CDJ mode, paused the CDJ's way, standing on its cue point, and VINYL
 * with SLIP on and a loop running */
static void *sweep(void *arg) {
  app_t *a = arg;
  int n = 0;
  MDJ_STORE(g_rd_self, pthread_self());
  __atomic_store_n(&g_rd_self_set, 1, __ATOMIC_RELEASE);
  g_rdt = pthread_self();
  __atomic_store_n(&g_rdt_set, 1, __ATOMIC_RELEASE);
  for (int st = 0; st < 4; st++) {
    pthread_mutex_lock(&a->dk.mx);
    mdj_deck_t *d = a->dk.deck;
    if (d) {
      mdj_vinyl_set(d, st == 3);
      d->clk.playing = 1;
      mdj_deck_render(d, g_sweep_buf, 256);
      if (st == 1)
        mdj_play_pause(d);
      else if (st == 2) {
        mdj_play_pause(d);
        mdj_cue_press(d);
        mdj_cue_release(d);
      } else if (st == 3) {
        mdj_slip_set(d, 1);
        mdj_auto_loop(d, 4);
      }
      mdj_deck_render(d, g_sweep_buf, 256);
      for (size_t i = 0; i < sizeof DECK_ONLY / sizeof *DECK_ONLY; i++)
        for (int sh = 0; sh < 2; sh++) {
          int k = DECK_ONLY[i];
          act_deck_key(a, k, 1, sh);
          act_deck_key(a, k, 0, sh);
          n++;
          mdj_deck_render(d, g_sweep_buf, 64);
        }
    }
    pthread_mutex_unlock(&a->dk.mx);
  }
  __atomic_store_n(&g_rdt_set, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&g_rd_self_set, 0, __ATOMIC_RELEASE);
  return (void *)(intptr_t)n;
}

/* how often key k was acted on, down, by the main loop (0) or the reader (1), since act-log index from */
static int acted(int from, int k, int by_reader) {
  int n = 0;
  for (int i = from; i < g_nact; i++)
    if (g_act[i].key == k && g_act[i].down && g_act[i].by_reader == by_reader)
      n++;
  return n;
}

/* [8]: how many keys app_key_deck_only gives to the wrong one of the two, with BEAT SYNC and MASTER so */
static int keys_given_wrong(app_t *a, int sync, int master) {
  const int follows = sync && !master;
  int wrong = 0;
  a->net.sync.sync = sync;
  a->net.sync.master = master;
  for (int k = 0; k < K__N; k++) {
    const int readers = g_deck_only[k] && !(k == K_PLAY && follows);
    if (!!app_key_deck_only(a, k) == readers)
      continue;
    printf("  (%s: it should be the %s's)\n", mdj_key_names[k], readers ? "reader" : "main loop");
    wrong++;
  }
  return wrong;
}

static int is_one_of(int key, const int *keys, size_t many) {
  for (size_t i = 0; i < many; i++)
    if (keys[i] == key)
      return 1;
  return 0;
}

#define ONE_OF(key, keys) is_one_of((key), (keys), sizeof(keys) / sizeof *(keys))

/* how many keys the player times that it should not, or the other way round: the reader's are timed, but for those that
 * do not move what is heard */
static int keys_timed_wrong(void) {
  static const int UNHEARD[] = {K_SLIP, K_PITCH_BEND_DOWN, K_PITCH_BEND_UP, K_MEMORY, K_DELETE};
  int wrong = 0;
  for (int k = 0; k < K__N; k++)
    wrong += !!app_key_is(k, KEY_TIMED) != (g_deck_only[k] && !ONE_OF(k, UNHEARD));
  return wrong;
}

/* ... and how many it takes wrongly for the browser's and the two sources', or does not. MENU with SHIFT is none: it
 * reads rekordbox's settings, and those reach the deck */
static int lists_keys_wrong(void) {
  static const int LISTS[] = {K_BROWSE_PUSH, K_BACK, K_SORT, K_USB, K_LINK, K_MENU};
  int wrong = 0;
  for (int k = 0; k < K__N; k++) {
    const int theirs = ONE_OF(k, LISTS);
    wrong += !!app_key_browser(k, 0) != theirs;
    wrong += !!app_key_browser(k, 1) != (theirs && k != K_MENU);
  }
  return wrong;
}

/* the AUTO LOOP keys: a row in two tables goes by their order, that of their lengths and that of the names in the
 * log */
static int auto_loops_wrong(void) {
  static const struct {
    int key, beats;
    const char *name;
  } LOOPS[] = {{K_AUTO_LOOP_2, 2, "AUTO_LOOP_2"},      {K_AUTO_LOOP_4, 4, "AUTO_LOOP_4"},
               {K_AUTO_LOOP_8, 8, "AUTO_LOOP_8"},      {K_AUTO_LOOP_16, 16, "AUTO_LOOP_16"},
               {K_AUTO_LOOP_1_8, -8, "AUTO_LOOP_1_8"}, {K_AUTO_LOOP_1_4, -4, "AUTO_LOOP_1_4"},
               {K_AUTO_LOOP_1_2, -2, "AUTO_LOOP_1_2"}, {K_AUTO_LOOP_1, 1, "AUTO_LOOP_1"}};

  int wrong = 0;
  for (size_t i = 0; i < sizeof LOOPS / sizeof *LOOPS; i++) {
    const int key = LOOPS[i].key;
    wrong += AUTO_LOOP_BEATS[key - K_AUTO_LOOP_2] != LOOPS[i].beats || strcmp(mdj_key_names[key], LOOPS[i].name);
  }
  return wrong;
}

/* the deck as a key may find it, made anew from the loaded one: playing in a loop, playing on a memory cue, paused away
 * from its cue point */
enum { IN_A_LOOP, ON_A_MEMORY_CUE, PAUSED, DECK_STATES };

static void deck_in_state(app_t *a, const mdj_deck_t *loaded, int state) {
  mdj_deck_t *d = a->dk.deck;
  memcpy(d, loaded, sizeof *d);
  a->dk.roll = 0;
  mdj_deck_seek(d, d->clk.src_frames / 3);
  d->clk.playing = state != PAUSED;
  if (state == IN_A_LOOP)
    mdj_auto_loop(d, 4);
  if (state == ON_A_MEMORY_CUE) {
    d->cue = mdj_pos(d);
    mdj_mem_store(d);
  }
}

/* does this key change anything in the deck, pressed or let go, from one of these states? The deck is compared byte for
 * byte */
static int does_something(app_t *a, const mdj_deck_t *loaded, mdj_deck_t *before, int key) {
  for (int state = 0; state < DECK_STATES; state++) {
    deck_in_state(a, loaded, state);
    for (int down = 1; down >= 0; down--) {
      memcpy(before, a->dk.deck, sizeof *before);
      act_deck_key(a, key, down, 0);
      if (memcmp(before, a->dk.deck, sizeof *before))
        return 1;
    }
  }
  return 0;
}

/* how many of the reader's keys do nothing, each with its name */
static int keys_without_action(app_t *a, const mdj_deck_t *loaded) {
  mdj_deck_t *before = malloc(sizeof *before);
  int without = 0;
  for (int k = 0; k < K__N; k++) {
    if (!g_deck_only[k] || does_something(a, loaded, before, k))
      continue;
    printf("  (%s does nothing)\n", mdj_key_names[k]);
    without++;
  }
  free(before);
  return without;
}

/* so many beats BEAT JUMP takes a paused deck on, in hundredths */
static int beats_jumped(app_t *a, const mdj_deck_t *loaded, int key, int shift) {
  mdj_deck_t *d = a->dk.deck;
  deck_in_state(a, loaded, PAUSED);
  d->quantize = 0;
  const int64_t from = mdj_pos(d);
  act_deck_key(a, key, 1, shift);
  return (int)llround((double)(mdj_pos(d) - from) * 100 / mdj_beatlen_at(d, (uint32_t)from));
}

/* so many memory cues there are more once MEMORY was pressed, on one that is there and with the cue point elsewhere */
static int memory_cues_more(app_t *a, const mdj_deck_t *loaded, int shift) {
  mdj_deck_t *d = a->dk.deck;
  deck_in_state(a, loaded, ON_A_MEMORY_CUE);
  const int had = d->mem_n;
  d->cue += 2 * d->rate;
  act_deck_key(a, K_MEMORY, 1, shift);
  return d->mem_n - had;
}

/* LOOP ROLL pressed, and let go: does a loop run then? `other`: in between another track has come, and plays in a loop
 * of its own. -1: the roll itself did not begin or end */
static int loops_after_a_roll(app_t *a, const mdj_deck_t *loaded, int other) {
  mdj_deck_t *d = a->dk.deck;
  deck_in_state(a, loaded, ON_A_MEMORY_CUE);
  act_deck_key(a, K_LOOP_ROLL, 1, 0);
  const int held = d->loop_active ? a->dk.roll : 0;
  if (other) {
    deck_in_state(a, loaded, IN_A_LOOP);
    a->dk.roll = held;
    a->dk.load_gen++;
  }
  act_deck_key(a, K_LOOP_ROLL, 0, 0);
  return held && !a->dk.roll ? d->loop_active : -1;
}

/* what the reader's keys do, on a deck with a track in it: under the deck lock, as the reader acts on them */
static void what_keys_do(app_t *a, int listed) {
  mdj_deck_t *loaded = malloc(sizeof *loaded);
  pthread_mutex_lock(&a->dk.mx);
  memcpy(loaded, a->dk.deck, sizeof *loaded);
  /* (the reader's copy of a setting is made by the main loop. Here the two differ) */
  app_rd_settings(a);
  a->inp.rd.beatjump = 1;  /* a beat */
  a->cfg.set.beatjump = 4; /* eight */
  CHECK(!keys_without_action(a, loaded), "each of the %d does something to the deck", listed);
  const int on = beats_jumped(a, loaded, K_BEAT_JUMP_FWD, 0), far = beats_jumped(a, loaded, K_BEAT_JUMP_FWD, 1),
            back = beats_jumped(a, loaded, K_BEAT_JUMP_BACK, 0),
            far_back = beats_jumped(a, loaded, K_BEAT_JUMP_BACK, 1);
  CHECK(on == 100 && far == 400 && back == -100 && far_back == -400,
        "BEAT JUMP goes as far as the reader's copy of the setting says, and with SHIFT four times that (%.2f, %.2f, "
        "%.2f and %.2f beats)",
        on / 100., far / 100., back / 100., far_back / 100.);
  const int stored = memory_cues_more(a, loaded, 0), deleted = memory_cues_more(a, loaded, 1);
  CHECK(stored == 1 && deleted == -1,
        "MEMORY stores the cue point, and with SHIFT deletes the memory cue here (%+d, %+d)", stored, deleted);
  const int own = loops_after_a_roll(a, loaded, 0), others = loops_after_a_roll(a, loaded, 1);
  CHECK(own == 0 && others == 1,
        "LOOP ROLL let go ends its loop, and leaves the loop of a track that has come meanwhile (%d, %d)", own, others);
  memcpy(a->dk.deck, loaded, sizeof *loaded);
  pthread_mutex_unlock(&a->dk.mx);
  free(loaded);
}

static void which_keys(const char *stick, const char *td) {
  const int listed = (int)(sizeof DECK_ONLY / sizeof *DECK_ONLY);
  int sv[2];
  app_t *a = hm_app(stick, sv);
  printf("[8] which keys are the reader's\n");
  CHECK(!keys_given_wrong(a, 0, 0) && !keys_given_wrong(a, 0, 1) && !keys_given_wrong(a, 1, 1),
        "of the %d keys these %d, and no other", (int)K__N, listed);
  CHECK(!keys_given_wrong(a, 1, 0),
        "the deck following another one: these but PLAY, whose start in phase is the main loop's");
  CHECK(!auto_loops_wrong(), "each AUTO LOOP key has its own length and its own name");
  CHECK(!keys_timed_wrong(), "timed are those of them that move what is heard, and no others");
  CHECK(!lists_keys_wrong(), "the browser's and the two sources' are the six, but not MENU with SHIFT");
  a->net.sync.sync = 0;
  if (hm_load(a, td) || !a->dk.deck)
    CHECK(0, "the track loads");
  else
    what_keys_do(a, listed);
  hm_free(a, sv);
}

/* a run that never ends fails, saying so: a thread of its own (a signal would wait, under ThreadSanitizer, for a
 * blocked thread) */
static void *watchdog(void *arg) {
  (void)arg;
  sleep_us(300000000L);
  static const char m[] =
      "  FAIL the run did not end in 300 s: a deadlock, or a load that never opened its file\nFAILED: timed out\n";
  if (write(1, m, sizeof m - 1) < 0) {
  }
  _exit(1);
  return 0;
}

/* [2]: how test player 5.1's main loop wrote the lights: the difference, or, the first time, the whole state with
 * everything else cleared */
static void leds_of_51(mdj_out_t *o) {
  if (!o->dirty)
    return;
  uint32_t set, clear;
  if (!o->have_valid) {
    set = o->want;
    clear = ~o->want;
  } else {
    set = o->want & ~o->have;
    clear = o->have & ~o->want;
  }
  if (set || clear || !o->have_valid) {
    if (mdj_out_write(o, set, clear) == 0 || o->keyb_fd < 0) {
      o->have = o->want;
      o->have_valid = 1;
      o->dirty = 0;
    }
  } else
    o->dirty = 0;
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: rdmain_test TESTDATA_DIR WORK_DIR\n");
    return 2;
  }
  const char *td = argv[1];
  char wd[600];
  snprintf(wd, sizeof wd, "%s/rdmain.XXXXXX", argv[2]);
  if (!mkdtemp(wd)) {
    perror("mkdtemp");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0); /* (whole lines, also when the watchdog ends the run) */
  {
    pthread_t wd;
    pthread_create(&wd, 0, watchdog, 0);
    pthread_detach(wd);
  }
  signal(SIGPIPE, SIG_IGN);
  g_main_tid = tid();
  for (size_t i = 0; i < sizeof DECK_ONLY / sizeof *DECK_ONLY; i++)
    g_deck_only[DECK_ONLY[i]] = 1;
  char stick[700];
  snprintf(stick, sizeof stick, "%s/stick", wd);
  mkdir(stick, 0755);

  printf("[2] the main loop with the reader off, against test player 5.1\n");
  {
    int sv[2], s5[2];
    app_t *a = hm_app(stick, sv);
    g_sv[0] = sv[0];
    g_sv[1] = sv[1];
    if (hm_load(a, td) || !a->dk.deck) {
      CHECK(0, "the synthetic track did not load");
      goto end2;
    }
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, s5)) {
      perror("socketpair");
      return 2;
    }
    fcntl(s5[1], F_SETFL, fcntl(s5[1], F_GETFL) | O_NONBLOCK);
    /* test player 5.1's writer, as mdj_out_open */
    mdj_out_t o5;
    memset(&o5, 0, sizeof o5);
    o5.keyb_fd = s5[0];
    o5.vfd_fd = -1;
    o5.usb = MDJ_USB_MSD;
    o5.dirty = 1;
    o5.muted = 1;
    int ro = open("/dev/null", O_RDONLY);
    int keep_k = dup(sv[0]), keep_5 = dup(s5[0]);

    /* the script: per pass the buttons held (keys), SHIFT, EJECT, the touch line, the jog's count, the fader; a record
     * a pass but where none */
    enum { NP = 1400 };

    static int16_t K3[NP][3];
    static int8_t SH[NP], EJ[NP], TO[NP], NOREC[NP];
    static int16_t JG[NP];
    static int32_t PI[NP];
    int np = 0;
#define PASSES(n, k0, k1, k2, sh, ej, to, jg, pi)     \
  for (int _i = 0; _i < (n) && np < NP; _i++, np++) { \
    K3[np][0] = (int16_t)(k0);                        \
    K3[np][1] = (int16_t)(k1);                        \
    K3[np][2] = (int16_t)(k2);                        \
    SH[np] = (int8_t)(sh);                            \
    EJ[np] = (int8_t)(ej);                            \
    TO[np] = (int8_t)(to);                            \
    JG[np] = (int16_t)(jg);                           \
    PI[np] = (pi);                                    \
    NOREC[np] = 0;                                    \
  }
    PASSES(8, -1, -1, -1, 0, 0, 0, 0, 0)
    PASSES(6, K_HOT1, -1, -1, 0, 0, 0, 0, 0)
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0) /* a deck-only key alone */
    PASSES(5, K_MASTER_TEMPO, K_PITCH_BEND_UP, -1, 0, 0, 0, 0, 0)
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0) /* a main-loop key before a deck-only one */
    PASSES(5, K_VINYL, -1, K_LOOP_IN, 0, 0, 0, 0, 0)
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0) /* a deck-only key before a main-loop one */
    PASSES(3, K_MASTER_TEMPO, -1, -1, 0, 0, 0, 0, 0)
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0)
    PASSES(2, -1, -1, -1, 1, 0, 0, 0, 0)
    PASSES(3, K_QUANTIZE, -1, -1, 1, 0, 0, 0, 0)
    PASSES(2, -1, -1, -1, 1, 0, 0, 0, 0)
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0) /* SHIFT's */
    PASSES(4, -1, -1, K_PLAY, 0, 0, 0, 0, 0)
    PASSES(6, -1, -1, -1, 0, 0, 0, 0, 0) /* PLAY */
    PASSES(3, -1, -1, -1, 0, 0, 0, 0, 120)
    PASSES(3, -1, -1, -1, 0, 0, 0, 0, -60)
    PASSES(3, -1, -1, -1, 0, 0, 0, 0, 0) /* the fader */
    {
      uint32_t jr = 99;
      for (int i = 0; i < 70 && np < NP; i++) {
        jr = jr * 1103515245u + 12345u;
        int jg = (int)((jr >> 8) % 31) - 15;
        int to = i >= 20 && i < 38;
        PASSES(1, -1, -1, -1, 0, 0, to, jg, 0)
        if (i % 9 == 4)
          NOREC[np - 1] = 1;
      }
    } /* the jog, CDJ mode (VINYL off above), a touch */
    PASSES(4, K_VINYL, -1, -1, 0, 0, 0, 0, 0)
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0) /* VINYL back on */
    {
      uint32_t jr = 7;
      for (int i = 0; i < 60 && np < NP; i++) {
        jr = jr * 1103515245u + 12345u;
        int jg = (int)((jr >> 8) % 41) - 20;
        int to = i >= 10 && i < 45;
        PASSES(1, -1, -1, -1, 0, 0, to, jg, 0)
      }
    } /* a scratch */
    PASSES(4, -1, -1, -1, 0, 0, 0, 0, 0)
    int hatch_at = np;
    /* SHIFT+EJECT 3.3 s, then let go: the hatch */
    PASSES(1100, -1, -1, -1, 1, 1, 0, 0, 0)
    PASSES(6, -1, -1, -1, 0, 0, 0, 0, 0)
#undef PASSES
    /* run it: a pass every 2.6-4.4 ms of the script's clock (dt 4.4 ms feeds in the reader's step, the others at the
     * pass's end) */
    static const int DT[5] = {2600, 3100, 4400, 3600, 2900};
    int64_t t = 1000000, last = t - 2600, t_prev_read = last;

    typedef struct {
      int16_t key;
      uint8_t down;
      int pass;
    } exp_t;

    static exp_t EA[4096];
    int nea = 0;
    static jog_t EJG[NP];
    int nej = 0;
    int pitch_bad = 0, left = 0, ledno = 0;
    mdj_hatch_t h;
    memset(&h, 0, sizeof h);
    int hv_toast = -1, hv_ready = -1, hv_go = -1, pl_toast = -1, pl_ready = -1, pl_go = -1;
    uint64_t kd = 0;
    int32_t pitch_prev = 0;
    int have_pitch = 0, hatch_dt = 3000;
    for (int p = 0; p < np; p++) {
      MDJ_STORE(g_pass, p);
      t += p >= hatch_at ? hatch_dt : DT[p % 5];
      uint32_t banks[3] = {MDJ_LADDER_NONE, MDJ_LADDER_NONE, MDJ_LADDER_NONE};
      uint64_t now_kd = 0;
      for (int j = 0; j < 3; j++) {
        int k = K3[p][j];
        if (k < 0)
          continue;
        banks[a->inp.km.bank[k]] = pos_of(a, k);
        now_kd |= (uint64_t)1 << k;
      }
      if (!NOREC[p]) {
        uint8_t r[MDJ_KEYB_REC];
        rec_make(r, banks, SH[p], EJ[p], TO[p], 0, JG[p], PI[p]);
        if (send(sv[1], r, sizeof r, 0) != (ssize_t)sizeof r)
          CHECK(0, "send");
        /* what test player 5.1 did with this read: its keys' edges in the buttons' order, the jog fed once with the
         * read's own count, time and touch, the fader acted on when it moved, the hatch's events (mdj_hatch_buttons) */
        for (int k = 0; k < K__N; k++)
          if (((kd ^ now_kd) >> k) & 1) {
            if (nea < 4096) {
              EA[nea].key = (int16_t)k;
              EA[nea].down = (uint8_t)((now_kd >> k) & 1);
              EA[nea].pass = p;
              nea++;
            }
          }
        kd = now_kd;
        int64_t dt = t - t_prev_read;
        t_prev_read = t;
        EJG[nej].delta = (int16_t)(a->inp.km.jog_dir < 0 ? -JG[p] : JG[p]);
        EJG[nej].dt = (uint32_t)(dt > 0 ? dt : 2000);
        EJG[nej].touched = (uint8_t)TO[p];
        EJG[nej].pass = p;
        nej++;
        switch (mdj_hatch_buttons(&h, SH[p], EJ[p], t)) {
        case MDJ_HATCH_TOAST:
          hv_toast = p;
          break;
        case MDJ_HATCH_READY:
          hv_ready = p;
          break;
        case MDJ_HATCH_GO:
          hv_go = p;
          break;
        }
        int moved = !have_pitch || PI[p] != pitch_prev;
        have_pitch = 1;
        pitch_prev = PI[p];
        uint32_t pq0 = a->dk.deck ? a->dk.deck->clk.pitch_q16 : 0;
        const char *t0s = a->ui.toast[0] ? a->ui.toast : "";
        char tb[64];
        snprintf(tb, sizeof tb, "%s", t0s);
        uint32_t tu0 = a->ui.toast_until_ms;
        app_input_pass(a, sv[0], t, &last);
        if (moved && p > 0 && a->dk.deck && a->dk.deck->clk.pitch_q16 == pq0)
          pitch_bad++;
        if (!moved && a->dk.deck && a->dk.deck->clk.pitch_q16 != pq0)
          pitch_bad++;
        if (a->ui.toast_until_ms != tu0 || strcmp(tb, a->ui.toast)) {
          if (!strcmp(a->ui.toast, "KEEP HOLDING: STOCK FIRMWARE") && pl_toast < 0)
            pl_toast = p;
          if (!strcmp(a->ui.toast, "RELEASE: STOCK FIRMWARE") && pl_ready < 0)
            pl_ready = p;
        }
        if (a->proc.handover && pl_go < 0)
          pl_go = p;
      } else
        /* (nothing to read: as 5.1, nothing acted on, nothing fed) */
        app_input_pass(a, sv[0], t, &last);
      pthread_mutex_lock(&a->dk.mx);
      if (!mdj_rd_open(&a->inp.rd) || mdj_rd_waiting(&a->inp.rd))
        left++;
      pthread_mutex_unlock(&a->dk.mx);
      if (p % 4 == 3) {
        /* the LEDs every fourth pass; the sixth time the driver refuses */
        int refuse = ++ledno == 6;
        if (refuse) {
          dup2(ro, sv[0]);
          dup2(ro, s5[0]);
        }
        app_leds(a);
        if (o5.want != a->ui.out.want) {
          o5.want = a->ui.out.want;
          o5.dirty = 1;
        }
        leds_of_51(&o5);
        if (refuse) {
          dup2(keep_k, sv[0]);
          dup2(keep_5, s5[0]);
        }
      }
    }
    /* the edges acted on, against 5.1's: each in its pass, in order */
    int i_a = 0, same_keys = 1, first_bad = -1;
    for (int i = 0; i < g_nact; i++) {
      if (i_a >= nea || g_act[i].key != EA[i_a].key || g_act[i].down != EA[i_a].down || g_act[i].pass != EA[i_a].pass ||
          g_act[i].by_reader) {
        same_keys = 0;
        first_bad = i;
        break;
      }
      i_a++;
    }
    if (i_a != nea)
      same_keys = 0;
    CHECK(
        same_keys && nea >= 16 && !left,
        "every key edge acted on in the pass that read it, in test player 5.1's order (%d edges: a deck-only key and a main-loop one in either order, SHIFT's, PLAY), nothing left waiting after a pass%s",
        nea, first_bad >= 0 ? " (FIRST DIFFERENCE)" : "");
    int same_jog = g_njog == nej;
    for (int i = 0; same_jog && i < nej; i++)
      if (g_jog[i].delta != EJG[i].delta || g_jog[i].dt != EJG[i].dt || g_jog[i].touched != EJG[i].touched ||
          g_jog[i].pass != EJG[i].pass || g_jog[i].by_reader)
        same_jog = 0;
    CHECK(
        same_jog && nej > 200,
        "the jog model fed once a pass, with that read's own count, time and touch: mdj_jog's arguments as test player 5.1's main loop gave them (%d feeds, %d expected; none in a pass without a read)",
        g_njog, nej);
    CHECK(!pitch_bad, "the fader acted on in the pass that read it moved, and only then");
    CHECK(hv_toast > hatch_at && pl_toast == hv_toast && pl_ready == hv_ready && pl_go == hv_go && hv_go > hv_ready,
          "SHIFT+EJECT: its prompts and its hand-over in the passes test player 5.1's handler gives (%d, %d, %d)",
          hv_toast - hatch_at, hv_ready - hatch_at, hv_go - hatch_at);
    {
      uint8_t r1[64][MDJ_LED_BYTES], r5[64][MDJ_LED_BYTES];
      int n1 = 0, n5 = 0;
      ssize_t n;
      while (n1 < 64 && (n = recv(sv[1], r1[n1], MDJ_LED_BYTES, MSG_DONTWAIT)) > 0)
        n1++;
      while (n5 < 64 && (n = recv(s5[1], r5[n5], MDJ_LED_BYTES, MSG_DONTWAIT)) > 0)
        n5++;
      int same = n1 == n5 && n1 >= 5;
      for (int i = 0; same && i < n1; i++)
        if (memcmp(r1[i], r5[i], MDJ_LED_BYTES))
          same = 0;
      CHECK(
          same,
          "the LED records the main loop writes are test player 5.1's byte for byte (%d and %d records; the sixth state's refused by the driver and tried again with the next, by both)",
          n1, n5);
    }
    close(ro);
    close(keep_k);
    close(keep_5);
    close(s5[0]);
    close(s5[1]);
  end2:
    hm_free(a, sv);
  }

  printf("[3] the 1 ms reader thread beside the device main loop's own functions\n");
  {
    int sv[2];
    app_t *a = hm_app(stick, sv);
    g_sv[0] = sv[0];
    g_sv[1] = sv[1];
    g_a = a;
    g_nact = 0;
    g_njog = 0;
    g_viol = 0;
    if (hm_load(a, td) || !a->dk.deck)
      CHECK(0, "the synthetic track did not load");
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.playing = 1;
    pthread_mutex_unlock(&a->dk.mx);
    for (int k = 0; k < K__N; k++) {
      if (a->inp.km.bank[k] < 0)
        continue;
      /* (USB, LINK: the source buttons since test player 6i, the browser's keys too: the drain hands them to
       * app_browser_key) */
      if (k == K_BROWSE_PUSH || k == K_BACK || k == K_MENU || k == K_SORT || k == K_TRACK_SEARCH_BACK ||
          k == K_TRACK_SEARCH_FWD || k == K_USB || k == K_LINK)
        continue;
      BTN[nbtn].key = k;
      BTN[nbtn].bank = a->inp.km.bank[k];
      BTN[nbtn].centre = a->inp.km.centre[k];
      BTN[nbtn].shifted = a->inp.km.layer[k];
      nbtn++;
    }
    {
      pthread_mutex_lock(&a->dk.mx);
      app_rd_settings(a);
      pthread_mutex_unlock(&a->dk.mx);
      /* (test player 6f2: a per-frame record running) */
      memset((void *)g_fr_ru, 0, sizeof g_fr_ru);
      MDJ_STORE(g_fr_on, 1);
      int tr = mdj_thread_start(&a->inp.rd_th, hm_reader, a);
      a->inp.rd_thread = tr == 0;
      if (tr) {
        CHECK(0, "the reader did not start");
        return verdict();
      }
    }
    mdj_fb_t fb;
    memset(&fb, 0, sizeof fb);
    fb.w = 480;
    fb.h = 272;
    fb.bpp = 16;
    fb.stride = 960;
    fb.pages = 1;
    fb.len = 480 * 272 * 2;
    fb.mem = calloc(fb.len, 1);
    fb.fd = -1;
    char jr[700];
    snprintf(jr, sizeof jr, "%s/jogrec.bin", wd);
    /* TEMPO RANGE (SHIFT + PITCH BEND -) pressed with nothing waiting: the main loop's key, never the reader's */
    {
      const uint32_t idle = MDJ_LADDER_NONE;
      uint32_t bk[3] = {idle, idle, idle};
      int64_t last0 = mdj_now_us();
      feed(bk, 0, 0, 0, 0, 0, 0);
      for (int i = 0; i < 20; i++) {
        app_input_pass(a, sv[0], mdj_now_us(), &last0);
        sleep_us(1000);
      }
      feed(bk, 1, 0, 0, 0, 0, 0);
      for (int i = 0; i < 10; i++) {
        app_input_pass(a, sv[0], mdj_now_us(), &last0);
        sleep_us(1000);
      }
      bk[a->inp.km.bank[K_TEMPO_RANGE]] = pos_of(a, K_TEMPO_RANGE);
      feed(bk, 1, 0, 0, 0, 0, 0);
      for (int i = 0; i < 20; i++) {
        app_input_pass(a, sv[0], mdj_now_us(), &last0);
        sleep_us(1000);
      }
      bk[a->inp.km.bank[K_TEMPO_RANGE]] = idle;
      feed(bk, 1, 0, 0, 0, 0, 0);
      for (int i = 0; i < 10; i++) {
        app_input_pass(a, sv[0], mdj_now_us(), &last0);
        sleep_us(1000);
      }
      feed(bk, 0, 0, 0, 0, 0, 0);
      for (int i = 0; i < 20; i++) {
        app_input_pass(a, sv[0], mdj_now_us(), &last0);
        sleep_us(1000);
      }
      pthread_mutex_lock(&a->dk.mx);
      int by_main = acted(0, K_TEMPO_RANGE, 0), by_rd = acted(0, K_TEMPO_RANGE, 1);
      pthread_mutex_unlock(&a->dk.mx);
      CHECK(
          by_main == 1 && by_rd == 0,
          "TEMPO RANGE (SHIFT + PITCH BEND -), pressed with nothing waiting: acted on by the main loop, not the reader (%d, %d)",
          by_main, by_rd);
    }
    g_nact = 0;
    g_nedge = 0;
    g_sent = 0;
    g_led_recs = 0;
    pthread_t fd_th;
    pthread_create(&fd_th, 0, feeder, 0);
    int64_t t_start = mdj_now_us(), last = t_start, last_ui = 0, last_min = 0, last_jog = 0, last_jr = 0;
    int frame = 0, pass = 0, feeder_done = 0, held = 0;
    long settle = 0;
    uint32_t busy0 = 0, busy1 = 0, reads0 = 0, reads1 = 0;
    for (;;) {
      int64_t t = mdj_now_us();
      app_input_pass(a, sv[0], t, &last);
      if (t - last_jr >= 100000) {
        last_jr = t;
        app_jogrec_poll(a, ((t - t_start) / 1000000) % 5 < 2, jr);
      }
      app_track_ended(a);
      app_sync_step(a, t);
      if (t - last_ui >= 33000) {
        last_ui = t;
        app_draw(a, &fb);
        if ((frame++ & 3) == 0)
          app_leds(a);
      }
      if (t - last_min >= 500000) {
        last_min = t;
        app_minute_log(a);
      }
      /* (since test player 6f with the loop's clock: the VINYL lights' blink) */
      if (t - last_jog >= 40000) {
        last_jog = t;
        app_jog(a, t);
      }
      if ((pass++ & 15) == 0)
        app_cue_tick(a, t);
      if (!held && t - t_start > 1500000) {
        /* the main loop holds the deck lock 30 ms (a load's frees, the library's swap) */
        held = 1;
        pthread_mutex_lock(&a->dk.mx);
        busy0 = a->inp.rd.kept;
        reads0 = a->inp.rd.reads;
        sleep_us(30000);
        pthread_mutex_unlock(&a->dk.mx);
        sleep_us(20000);
        pthread_mutex_lock(&a->dk.mx);
        busy1 = a->inp.rd.kept;
        reads1 = a->inp.rd.reads;
        pthread_mutex_unlock(&a->dk.mx);
      }
      if (!feeder_done && pthread_tryjoin_np(fd_th, 0) == 0)
        feeder_done = 1;
      if (feeder_done) {
        pthread_mutex_lock(&a->dk.mx);
        long rd = a->inp.rd.reads;
        int open = mdj_rd_open(&a->inp.rd) && mdj_rd_waiting(&a->inp.rd) == 0;
        pthread_mutex_unlock(&a->dk.mx);
        if (rd >= g_sent && open) {
          if (++settle > 20)
            break;
        }
      }
      sleep_us(2000);
    }
    app_jogrec_poll(a, 0, jr);
    app_minute_log(a);
    hm_reader_stop(a);
    leds_take();
    MDJ_STORE(g_fr_on, 0);
    uint32_t rnv = MDJ_LOAD(g_fr_ru[0][1]), rniv = MDJ_LOAD(g_fr_ru[0][0]);
    int same = g_nact == g_nedge, first = -1;
    for (int i = 0; i < g_nact && i < g_nedge; i++)
      if (g_act[i].key != g_edge[i].key || g_act[i].down != g_edge[i].down) {
        same = 0;
        first = i;
        break;
      }
    int by_reader = 0;
    for (int i = 0; i < g_nact; i++)
      by_reader += g_act[i].by_reader;
    printf(
        "  (records sent %ld, reads %u, edges %d, acted on %d: %d by the reader, %d by the main loop; LED records %ld; %u periods with the lock taken)\n",
        g_sent, a->inp.rd.reads, g_nedge, g_nact, by_reader, g_nact - by_reader, g_led_recs, a->inp.rd.kept);
    CHECK(same && by_reader > 0 && by_reader < g_nact,
          "every key edge the feeder made acted on once, in the order made, by both paths (%d; first difference %d)",
          g_nedge, first);
    CHECK(!g_viol, "on the reader's thread only the deck-only keys, each with the reader's context set (%d others%s%s)",
          g_viol, g_viol ? ", the last " : "",
          g_viol && g_viol_key >= 0 && g_viol_key < K__N ? mdj_key_names[g_viol_key] : "");
    CHECK(!a->inp.rd.lost && a->inp.rd.keys_posted == a->inp.rd.keys_done &&
              a->inp.rd.fast + a->inp.rd.slow == (uint32_t)g_nedge + 2,
          "nothing lost: the mailbox lost %u, %u posted, %u done, %u + %u edges seen", a->inp.rd.lost,
          a->inp.rd.keys_posted, a->inp.rd.keys_done, a->inp.rd.fast, a->inp.rd.slow);
    CHECK(g_led_recs > 0 && !g_led_badlen && !g_led_badmux, "every LED record 14 bytes with the stick's mux (%ld)",
          g_led_recs);
    CHECK(a->proc.handover && !strcmp(a->proc.handover, "SHIFT+EJECT held 3 s"),
          "SHIFT+EJECT held 3.3 s and let go: the hand-over arrives (%s)",
          a->proc.handover ? a->proc.handover : "none");
    CHECK(
        rnv > 0,
        "(test player 6f2) a per-frame record running: the reader's own counts read in its loop's tick, after the deck lock is let go, and stored (%u voluntary and %u involuntary context switches so far); [6] counts that tick's calls too",
        rnv, rniv);
    CHECK(
        held && busy1 > busy0 && reads1 > reads0,
        "the main loop holding the deck lock 30 ms: the reader did not wait in %u periods (the player's count, DECISIONS Q157) and read on after it (%u reads)",
        busy1 - busy0, reads1 - reads0);
    free(fb.mem);
    unlink(jr);
    hm_free(a, sv);
  }

  for (int sc = 4; sc <= 5; sc++) {
    printf(sc == 4 ? "[4] the order across a key that lets the deck lock go (BROWSE's push, its load blocking)\n"
                   : "[5] CONTINUE's load (the track ends, the next one's load blocking)\n");
    int sv[2];
    app_t *a = hm_app(stick, sv);
    g_sv[0] = sv[0];
    g_sv[1] = sv[1];
    g_nact = 0;
    g_viol_load = 0;
    char fifo[800];
    snprintf(fifo, sizeof fifo, "%s/b.mp3", stick);
    unlink(fifo);
    if (mkfifo(fifo, 0644)) {
      perror("mkfifo");
      return 2;
    }
    if (hm_load(a, td) || !a->dk.deck)
      CHECK(0, "the synthetic track did not load");
    hm_lib(a);
    a->cfg.set.play_mode = 0;
    {
      pthread_mutex_lock(&a->dk.mx);
      app_rd_settings(a);
      pthread_mutex_unlock(&a->dk.mx);
      int tr = mdj_thread_start(&a->inp.rd_th, hm_reader, a);
      a->inp.rd_thread = tr == 0;
      if (tr) {
        CHECK(0, "the reader did not start");
        return verdict();
      }
    }
    memset(&g_fs, 0, sizeof g_fs);
    g_fs.fifo = fifo;
    pthread_t fs;
    pthread_create(&fs, 0, fifo_server, a);
    const uint32_t idle = MDJ_LADDER_NONE;
    uint32_t bk[3] = {idle, idle, idle};
    int64_t last = mdj_now_us();
    feed(bk, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < 20; i++) {
      app_input_pass(a, sv[0], mdj_now_us(), &last);
      sleep_us(1000);
    }
    int from = g_nact;
    if (sc == 4) {
      pthread_mutex_lock(&a->dk.mx);
      a->ui.screen = SCREEN_BROWSE;
      a->nav.br.sel = 1;
      pthread_mutex_unlock(&a->dk.mx);
      /* BROWSE pushed: its load goes on with the lock released */
      bk[a->inp.km.bank[K_BROWSE_PUSH]] = pos_of(a, K_BROWSE_PUSH);
      feed(bk, 0, 0, 0, 0, 0, 0);
      for (int i = 0; i < 3000 && !__atomic_load_n(&g_fs.done, __ATOMIC_ACQUIRE); i++) {
        app_input_pass(a, sv[0], mdj_now_us(), &last);
        sleep_us(1000);
      }
    } else {
      /* first (release A65, FINDINGS Addendum 107 §3g) the decoder meets the track's end 5,000 frames before the one
       * that the file had promised: a loop that was cut there is cut anew, and nothing is loaded for it */
      pthread_mutex_lock(&a->dk.mx);
      mdj_deck_t *d = a->dk.deck;
      const uint32_t total = d->clk.src_frames;
      mdj_loop_set(d, total - 20000, (int64_t)total + 40000);
      a->dec.win.total = total - 5000;
      pthread_mutex_unlock(&a->dk.mx);
      const int loads = app_track_ended(a);
      pthread_mutex_lock(&a->dk.mx);
      CHECK(!loads && d->clk.src_frames == total - 5000 && d->loop_out == total - 5002 && mdj_loop_size(d) == 60000,
            "a track that ends before the file said so: the loop ends with it (at %u of %u), at its old size (%d)",
            d->loop_out, d->clk.src_frames, (int)mdj_loop_size(d));
      a->dk.deck->clk.ended = 1;
      pthread_mutex_unlock(&a->dk.mx);
      app_track_ended(a); /* the main loop's call: CONTINUE loads the next track */
    }
    pthread_join(fs, 0);
    bk[0] = bk[1] = bk[2] = idle;
    feed(bk, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < 40; i++) {
      app_input_pass(a, sv[0], mdj_now_us(), &last);
      /* (the main loop's, once a pass) */
      if (sc == 5)
        app_track_ended(a);
      sleep_us(1000);
    }
    hm_reader_stop(a);
    int by_main = acted(from, K_HOT1, 0), by_rd = acted(from, K_HOT1, 1);
    CHECK(
        g_fs.done == 1 && g_fs.sent_hot && g_fs.reads_after == 1 && !g_viol_load && by_rd == 0 && by_main == 1,
        "%s: HOT CUE 1, read by the reader (%ld record) while the load waited on its file, not acted on during it; acted on after it, by the main loop (%d, %d)",
        sc == 4 ? "BROWSE's push loading a track" : "CONTINUE loading the next track", g_fs.reads_after, by_main,
        by_rd);
    unlink(fifo);
    hm_free(a, sv);
  }
  printf("[6] the reader's thread and the allocator, over [3]-[5]\n");
  CHECK(
      g_rd_alloc == 0,
      "no allocator call on the reader's thread (malloc, calloc, realloc, free, strdup; its step, the deck-only keys it acted on and their callees): %d%s%s",
      g_rd_alloc, g_rd_alloc ? ", the first " : "", g_rd_alloc_first);
  printf(
      "[7] (test player 6g's fix round, its independent check's L6) the reader's thread and stdio, over [3]-[5]; a line said there\n");
  {
    int st0 = MDJ_LOAD(g_rd_stdio);
    uint32_t un0 = MDJ_LOAD(g_rdt_unsaid);
    int nk = 0, nd = 0;
    /* (the joins of [3]-[5] order the reader's writes before this read) */
    for (size_t i = 0; i < sizeof DECK_ONLY / sizeof *DECK_ONLY; i++) {
      nd++;
      nk += g_rd_keys[DECK_ONLY[i]];
    }
    CHECK(
        st0 == 0 && un0 == 0 && nk > 0,
        "no stdio call on the reader's thread, with the deck lock held or not (fprintf, vfprintf, printf, fwrite, fputs, fputc, putc, putchar, puts, perror, fflush, the player's headers' too; its step, the deck-only keys it acted on, %d of the %d this run, and their callees): %d%s%s; none said there through the player's fprintf either (its count: %u)",
        nk, nd, st0, st0 ? ", the first " : "", g_rd_stdio_first, un0);
    int sv[2];
    app_t *a = hm_app(stick, sv);
    g_sv[0] = sv[0];
    g_sv[1] = sv[1];
    g_nact = 0;
    if (hm_load(a, td) || !a->dk.deck)
      CHECK(0, "the synthetic track did not load");
    {
      pthread_mutex_lock(&a->dk.mx);
      app_rd_settings(a);
      pthread_mutex_unlock(&a->dk.mx);
      int tr = mdj_thread_start(&a->inp.rd_th, hm_reader, a);
      a->inp.rd_thread = tr == 0;
      if (tr) {
        CHECK(0, "the reader did not start");
        return verdict();
      }
    }
    const uint32_t idle = MDJ_LADDER_NONE;
    uint32_t bk[3] = {idle, idle, idle};
    int64_t last = mdj_now_us();
    feed(bk, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < 20; i++) {
      app_input_pass(a, sv[0], mdj_now_us(), &last);
      sleep_us(1000);
    }
    MDJ_STORE(g_say_on_rd, 1);
    bk[a->inp.km.bank[K_HOT1]] = pos_of(a, K_HOT1);
    feed(bk, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < 2000 && MDJ_LOAD(g_say_on_rd); i++) {
      app_input_pass(a, sv[0], mdj_now_us(), &last);
      sleep_us(1000);
    }
    bk[0] = bk[1] = bk[2] = idle;
    feed(bk, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < 20; i++) {
      app_input_pass(a, sv[0], mdj_now_us(), &last);
      sleep_us(1000);
    }
    hm_reader_stop(a);
    int said = !MDJ_LOAD(g_say_on_rd), by_rd = acted(0, K_HOT1, 1), st1 = MDJ_LOAD(g_rd_stdio);
    uint32_t un1 = MDJ_LOAD(g_rdt_unsaid);
    size_t e0 = err_len();
    app_rd_say();
    size_t e1 = err_len();
    app_rd_say();
    size_t e2 = err_len();
    /* (the test's own lock: the real calls, not the player's deck-lock wrappers, as aulog_test's) */
    (pthread_mutex_lock)(&g_err_mx);
    int ln = strstr(g_err + e0,
                    "reader: 1 line(s) said on the 1 ms reader's thread, not printed (it never prints: SAFETY D5)\n") !=
             0,
        leak = strstr(g_err, "rdmain: a line said on the reader's thread") != 0;
    (pthread_mutex_unlock)(&g_err_mx);
    CHECK(
        said && by_rd == 1 && st1 == 0 && un1 == 1 && !leak && ln && e1 > e0 && e2 == e1,
        "a line said on the reader's thread through the player's fprintf (HOT CUE 1 acted on in the reader, act_deck_key's hook: %s): not printed, no stdio call there (%d), counted (%u); the main loop's app_rd_say says so once, on its own thread (%s)",
        said ? "said" : "NOT said", st1, un1, ln ? "said" : "NOT said");
    int st2 = MDJ_LOAD(g_rd_stdio), al2 = MDJ_LOAD(g_rd_alloc);
    uint32_t un2 = MDJ_LOAD(g_rdt_unsaid);
    pthread_t sw;
    void *sr = 0;
    int nsw = -1;
    if (pthread_create(&sw, 0, sweep, a) == 0) {
      pthread_join(sw, &sr);
      nsw = (int)(intptr_t)sr;
    }
    int st3 = MDJ_LOAD(g_rd_stdio), al3 = MDJ_LOAD(g_rd_alloc);
    uint32_t un3 = MDJ_LOAD(g_rdt_unsaid);
    CHECK(
        nsw == (int)(4 * 2 * (sizeof DECK_ONLY / sizeof *DECK_ONLY)) && st3 == st2 && un3 == un2 && al3 == al2,
        "every one of the %d deck-only keys acted on as the reader acts on one (act_deck_key under the deck lock) on a thread named as the reader, down and up, unshifted and with SHIFT, from four states (playing in CDJ mode, paused the CDJ's way, standing on its cue point, VINYL with SLIP on and a loop running; %d actions): no stdio call there (%d), none said through the player's fprintf (%u), and no allocator call either ([6]'s count: %d)%s%s",
        (int)(sizeof DECK_ONLY / sizeof *DECK_ONLY), nsw, st3 - st2, un3 - un2, al3 - al2,
        st3 != st2 ? ", the first: " : "", st3 != st2 ? g_rd_stdio_first : "");
    hm_free(a, sv);
  }
  which_keys(stick, td);
  rmdir(stick);
  rmdir(wd);
  return verdict();
}
