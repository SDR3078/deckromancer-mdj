/* loadoff_test — test player 6k (FINDINGS Addendum 98 §2, §3; DECISIONS Q285, Q284): a track's load off the main loop,
 * and BACK held. The player's own functions (src/mdj_player.c included whole, its main renamed), the device's way (no
 * sim: the loader thread; the decoder thread a stand-in that returns at once, so that ThreadSanitizer sees the loader
 * thread, the main loop's functions and this test's threads only — the window's lock-free decoder/audio split left out,
 * as rdmain_test leaves it), and the main loop's pass as main makes it (lt_pass: the input pass with the 1 ms reader
 * off, the track's end, the network step, the LINK job's poll, a frame drawn and flipped to a model of fb0, the jog
 * display, the cue tick, the audio thread's lines, the decoder's kick), on loopback: the player's LINK socket (our
 * beacons heard by the other player, a thread of this test that sends its own), our Pro DJ Link status decided every
 * 200 ms as on the unit (a player number taken as claimed, no socket: the player's MDJ_STATUS_HOOK), the other player's
 * file service over a synthetic stick (tests/synth_stick.py --long 120: its last track the long one), the own stick the
 * same stick; the reads of its audio (fopen of Contents/ wrapped) and the file service's slowed to 1 MB/s.
 *   [1] a load from the own stick that held the main loop for seconds before (6i: the long MP3's frame index read on
 *       it, the network going on 0 times meanwhile): the main loop goes on — its passes and frames (the LOADING screen)
 *       all through it, the network step in each, the other player hearing our beacons (no gap over 1.5 s), our status
 *       decided every 200 ms (no gap over 0.5 s), a turn of BROWSE acted on during it; the track then in place at its
 *       cue point, the load's line naming the main loop's longest pass
 *   [2] the same from the other player's stick (its file service slowed); the network step never on another thread than
 *       the main loop's
 *   [3] keys during a load: PLAY and HOT CUE 1 pressed while it runs wait, and act on the new track once it is there,
 *       in their order (it plays; its hot cue A set); the jog turned meanwhile: its counts dropped, the track at its
 *       cue point
 *   [4] a newer load while one runs: the one under way stops where it is (its frame index's scan told to stop), the
 *       newer one loads; the main loop never waits; the reader held from the one stopped to the newer one's start (no
 *       key acted at once on the empty deck between)
 *   [5] the stick pulled during a load from it: that load stops, no track; a load from the other player's stick goes on
 *       through a pull
 *   [6] a load that fails (the row's file is not audio): no track, the toast, the keys that waited acted (on no track),
 *       the main loop on; a newer load refused at its start (an AAC row) while one runs: the one under way stopped, no
 *       track, the reader free again
 *   [7] CONTINUE's next track loads off the main loop and plays once it is there; TRACK SEARCH's likewise, the list
 *       kept
 *   [8] BACK held (DECISIONS Q284; 6i's check L6): held 1 s with its press and its release taken in one pass (a
 *       stall's), the deck screen, the browser kept where it was (6i: one level up, the release's read time unread);
 *       held 0.5 s, one level up; held on 1 s, the deck screen while it is still down, and its release then nothing
 *       more; BACK on the deck screen, the browser where it was; during a load, BACK's release waiting behind a key
 *       that waits for the track: no hold taken meanwhile (the reads' clock ran on), a short press after
 * [9] to [15] are release A63's first step's (each says what it is as it runs), [16] to [20] its fix round's (its
 * review's findings 1, 2, 4 and 5 and its second review's L4; FINDINGS Addendum 99 §5), and with them [6] and [12] look
 * for the message of a load that failed on every screen, by its pixels (lt_msg_screens), and [12] has the other player
 * gone at each file of a load. [21] is release A64's (FINDINGS Addendum 102 §5; the review of that fix round, its
 * findings 3 and 6): a WAV's rate read over LINK and broken off midway, the buttons while it is read, and picks that
 * cannot be played;
 * [22] is too: the lights of an empty deck.
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1; 2 for a usage
 * error.
 * usage: loadoff_test STICK WORK_DIR [--only21 | sync] (STICK: tests/synth_stick.py --long 120; WORK_DIR: the player's
 * log, loadoff.log, goes there;
 *        --only21: [21] and [22] alone, for a quick look;
 *        sync: test player 6l's part alone (FINDINGS Addendum 100 §9; DECISIONS Q298): the MASTER's track ends, or the
 *        DJ changes it, while another player follows in sync: that player is MASTER from then on, and our next track
 *        starts on its beat, wherever that is as the load ends (Addendum 108 §16)) */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <math.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/mount.h>
#include <netinet/in.h>
#include <arpa/inet.h>
/* every thread started (mdj_thread.h's MDJ_THREAD_CREATE), defined before mdj_thread.h is first included (for MDJ_LOAD,
 * MDJ_STORE: release A63 step 2): the decoder's replaced by a stand-in */
static int lt_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *name);
#define MDJ_THREAD_CREATE(t, attr, fn, arg, name) lt_create(t, attr, fn, arg, name)
#include "common/mdj_thread.h"

static int64_t lt_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* the slow stick: the reads of a file under Contents/ (its audio) and the file service's reads (pread) wait bytes/rate
 * while lt_bps is set */
static volatile int lt_bps;

static void lt_wait_bytes(size_t n) {
  int b = MDJ_LOAD(lt_bps);
  if (b > 0 && n >= 4096)
    usleep((useconds_t)((int64_t)n * 1000000 / b));
}

/* (release A63's fix round; its second review's L4) the file service's reads of its stick failing: lt_srv_bad, all of
 * them; lt_srv_scan, those after a file was read to its end twice (its last 128 bytes, then its frame index: what comes
 * next is AUTO CUE's scan) */
static volatile int lt_srv_bad, lt_srv_scan;
static int lt_srv_ends;
static volatile int lt_srv_left = -1; /* (release A64) 0 or more: so many of its reads still work, then none */

static int lt_srv_fails(int fd, size_t n, off_t o) {
  if (MDJ_LOAD(lt_srv_bad))
    return 1;
  int left = MDJ_LOAD(lt_srv_left);
  if (left == 0)
    return 1;
  if (left > 0)
    MDJ_STORE(lt_srv_left, left - 1);
  if (!MDJ_LOAD(lt_srv_scan))
    return 0;
  struct stat st;
  if (lt_srv_ends >= 2)
    return 1;
  if (fstat(fd, &st) == 0 && o + (off_t)n >= st.st_size)
    lt_srv_ends++;
  return 0;
}

static ssize_t lt_pread(int fd, void *b, size_t n, off_t o) {
  if (lt_srv_fails(fd, n, o)) {
    errno = EIO;
    return -1;
  }
  ssize_t r = pread(fd, b, n, o);
  if (r > 0)
    lt_wait_bytes((size_t)r);
  return r;
}

/* (release A63's first step) the reads of Contents/ failing once lt_fail_after bytes are read (a stick going bad
 * mid-file) */
static volatile long lt_fail_after, lt_read_bytes;

static ssize_t lt_ck_read(void *c, char *b, size_t n) {
  size_t r = fread(b, 1, n, (FILE *)c);
  if (r > 0)
    lt_wait_bytes(r);
  long f = MDJ_LOAD(lt_fail_after);
  if (f > 0 && __atomic_add_fetch(&lt_read_bytes, (long)r, __ATOMIC_RELAXED) > f) {
    errno = EIO;
    return -1;
  }
  return (ssize_t)r;
}
#ifdef __GLIBC__
typedef off64_t lt_off_t; /* (the cookie's seek takes glibc's off64_t, musl's off_t) */
#else
typedef off_t lt_off_t;
#endif
static int lt_ck_seek(void *c, lt_off_t *o, int w) {
  if (fseeko((FILE *)c, (off_t)*o, w))
    return -1;
  *o = (lt_off_t)ftello((FILE *)c);
  return 0;
}

/* (release A64) 1: no memory for the loader thread; and a file's close leaves another errno, as it may */
static volatile int lt_no_mem;

static int lt_ck_close(void *c) {
  const int r = fclose((FILE *)c);
  if (MDJ_LOAD(lt_no_mem))
    errno = EBADF;
  return r;
}

/* (release A63's first step) the files the player opens: those whose name holds lt_watch counted (lt_nwatch) once
 * lt_watch_on, and an open whose name ends in lt_hold_at held (lt_held_open set, then waited out until lt_hold_go: a
 * newer load asked for meanwhile, as at that file's read) */
static char lt_watch[600], lt_hold_at[16];
static volatile int lt_watch_on, lt_nwatch, lt_held_open, lt_hold_go;

static void lt_open_seen(const char *p) {
  if (__atomic_load_n(&lt_watch_on, __ATOMIC_ACQUIRE) && lt_watch[0] && strstr(p, lt_watch))
    __atomic_fetch_add(&lt_nwatch, 1, __ATOMIC_RELAXED);
  size_t l = strlen(p), h = strlen(lt_hold_at);
  if (__atomic_load_n(&lt_held_open, __ATOMIC_ACQUIRE) == 0 && h && l >= h && !strcmp(p + l - h, lt_hold_at) &&
      (!lt_watch[0] || strstr(p, lt_watch))) {
    __atomic_store_n(&lt_held_open, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < 20000 && !__atomic_load_n(&lt_hold_go, __ATOMIC_ACQUIRE); i++)
      usleep(1000);
  }
}

static volatile int lt_open_bad; /* (release A64) 1: the stick opens none of its audio files any more, an error */

static FILE *lt_fopen(const char *p, const char *m) {
  lt_open_seen(p);
  if (MDJ_LOAD(lt_open_bad) && strstr(p, "/Contents/")) {
    errno = EIO;
    return 0;
  }
  FILE *f = (fopen)(p, m);
  if (!f || m[0] != 'r' || !strstr(p, "/Contents/"))
    return f;
  cookie_io_functions_t io = {lt_ck_read, 0, lt_ck_seek, lt_ck_close};
  FILE *c = fopencookie(f, "rb", io);
  if (!c) {
    fclose(f);
    return 0;
  }
  return c;
}

/* (release A63's first step) the decoder's thread joined at an unload held lt_join_us more (its stand-in's thread id
 * kept at its start): the old track's unload slow, as a decoder in a LINK read waits for its deadline (6k's check L1);
 * and a job held past its last look at its stop (MDJ_LD_END_HOOK) until lt_end_go (6k's check, its mutant M6) */
static pthread_t lt_dec_th;
static int lt_dec_have;
static volatile int lt_join_us, lt_end_arm, lt_end_at, lt_end_go;
/* (release A63's fix round) the 1 ms reader's step with PLAY down, made as the old track's decoder is joined: [16] */
static void lt_join_reader(void);
static volatile int lt_join_key;

static int lt_join(pthread_t t, void **r) {
  int h = MDJ_LOAD(lt_join_us);
  if (lt_join_key && lt_dec_have && pthread_equal(t, lt_dec_th))
    lt_join_reader();
  if (h > 0 && lt_dec_have && pthread_equal(t, lt_dec_th))
    usleep((useconds_t)h);
  return pthread_join(t, r);
}

static void lt_end_hook(void) {
  if (!__atomic_load_n(&lt_end_arm, __ATOMIC_ACQUIRE))
    return;
  MDJ_STORE(lt_end_arm, 0);
  __atomic_store_n(&lt_end_at, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < 20000 && !__atomic_load_n(&lt_end_go, __ATOMIC_ACQUIRE); i++)
    usleep(1000);
}

/* the hooks the player's source offers (each a no-op in its builds): every key acted on (act_key), every network step
 * and its thread, every Pro DJ Link status decided; and every thread started (MDJ_THREAD_CREATE, above) */
typedef struct {
  int key, down, deck, loading;
} lt_act_t;

static lt_act_t lt_acts[4096];
static int lt_nact;
static void lt_act(void *av, int key, int down);
static pthread_t lt_main;
static volatile int lt_steps_other;
static int lt_steps;

/* done once, as the main loop's network step begins and before it looks at the clock (lt_starts_after) */
static void (*lt_once_at_the_step)(void);

static void lt_step(void) {
  if (!pthread_equal(pthread_self(), lt_main)) {
    __atomic_fetch_add(&lt_steps_other, 1, __ATOMIC_RELAXED);
    return;
  }
  lt_steps++;
  void (*once)(void) = lt_once_at_the_step;
  lt_once_at_the_step = 0;
  if (once)
    once();
}

static int64_t lt_st[8192];
static int lt_nst;

static void lt_status(int64_t t) {
  if (lt_nst < 8192)
    lt_st[lt_nst++] = t;
}

/* each load begun, and whether the reader was held then (it could act on no key) */
static void lt_begin(void *av);
static int lt_nbegin, lt_held[64];

static void *lt_malloc(size_t n) {
  if (MDJ_LOAD(lt_no_mem) && !pthread_equal(pthread_self(), lt_main)) {
    errno = ENOMEM;
    return 0;
  }
  return (malloc)(n);
}

#define malloc(n)          lt_malloc(n)
/* (before mdj_deck.h: since release A64 it brings in mdj_parts.h, which reads the analysis files) */
#define fopen(p, m)        lt_fopen(p, m)
#define pread(fd, b, n, o) lt_pread(fd, b, n, o)
/* before the player: the jog model's feed is wrapped below around the real mdj_jog (rdmain_test's way) */
#include "dj/mdj_deck.h"
/* the counts fed to the jog model while lt_jog_on */
static volatile int lt_jog_on;
static int lt_jog_sum;

static void lt_jog(mdj_deck_t *d, int16_t delta, uint32_t dt_us, int touched) {
  if (lt_jog_on)
    lt_jog_sum += delta < 0 ? -delta : delta;
  (mdj_jog)(d, delta, dt_us, touched);
}

/* the stick's mount let go: nothing is mounted here. (The test set a->simu.sim for the pull, which leaves the umount
 * out, while the loader's thread was running: the loader reads that word, and ThreadSanitizer said so on a slow
 * machine. Release A64, FINDINGS Addendum 102 §12) */
static int lt_umount2(const char *p, int how) {
  (void)p;
  (void)how;
  return 0;
}

#define umount2(p, how)                   lt_umount2(p, how)
#define mdj_jog(d, x, t, h)               lt_jog(d, x, t, h)
#define MDJ_ACT_HOOK(a, key, down, shift) lt_act(a, key, down)
#define MDJ_STEP_HOOK(a)                  lt_step()
#define MDJ_STATUS_HOOK(a, t)             lt_status(t)
#define MDJ_LOAD_HOOK(a)                  lt_begin(a)
#define MDJ_LD_END_HOOK(a)                lt_end_hook()
#define pthread_join(t, r)                lt_join(t, r)
#define main                              mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#include "only_tests.h"
#undef main
#undef pread
#undef fopen
#undef pthread_join
#include "check.h"

static void *lt_dec_stub(void *u) {
  (void)u;
  return 0;
}

static void lt_begin(void *av) {
  app_t *a = av;
  pthread_mutex_lock(&a->dk.mx);
  if (lt_nbegin < 64)
    lt_held[lt_nbegin] = !mdj_rd_may_act(&a->inp.rd);
  lt_nbegin++;
  pthread_mutex_unlock(&a->dk.mx);
}

static int lt_dec_started;

static int lt_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *name) {
  int dec = !strcmp(name, "dec_thread");
  /* (the boot record mdj_thread_start_ made: its function replaced) */
  if (dec) {
    ((mdj_thread_boot_t *)arg)->fn = lt_dec_stub;
    lt_dec_started++;
  }
  int r = pthread_create(t, at, fn, arg);
  /* (its id: lt_join; the main loop's thread both) */
  if (dec && !r) {
    lt_dec_th = *t;
    lt_dec_have = 1;
  }
  return r;
}

static void lt_act(void *av, int key, int down) {
  app_t *a = av;
  if (lt_nact < 4096) {
    lt_acts[lt_nact].key = key;
    lt_acts[lt_nact].down = down;
    lt_acts[lt_nact].deck = a->dk.deck != 0;
    lt_acts[lt_nact].loading = a->load.loading;
    lt_nact++;
  }
}

/* (release A63's first step) the other player's file service closed as the job opens a DAT over LINK (lt_kill_dat; 6k's
 * check L3), and every LINK open seen as lt_fopen sees the local ones (lt_open_seen) */
static mdj_link_t *lt_srvp;
static volatile int lt_kill_dat;
/* (its fix round; its second review's L4) ... or as it opens the lt_kill_n-th file whose name ends in lt_kill_sfx; with
 * lt_kill_bad that file opens, and every read of the service's fails from then on; the files asked for after it counted
 * (lt_kill_after) */
static char lt_kill_sfx[8];
static volatile int lt_kill_n, lt_kill_bad, lt_kill_after, lt_killed;

static FILE *lt_link_hook(const char *p, const char *m) {
  lt_open_seen(p);
  int bad = 0;
  if (__atomic_load_n(&lt_killed, __ATOMIC_ACQUIRE))
    __atomic_fetch_add(&lt_kill_after, 1, __ATOMIC_RELAXED);
  if (__atomic_load_n(&lt_kill_dat, __ATOMIC_ACQUIRE) && strstr(p, ".DAT")) {
    MDJ_STORE(lt_kill_dat, 0);
    mdj_link_close(lt_srvp);
  }
  if (__atomic_load_n(&lt_kill_n, __ATOMIC_ACQUIRE) > 0) {
    size_t l = strlen(p), k = strlen(lt_kill_sfx);
    if (l >= k && !strcmp(p + l - k, lt_kill_sfx) && __atomic_fetch_add(&lt_kill_n, -1, __ATOMIC_ACQ_REL) == 1) {
      __atomic_store_n(&lt_killed, 1, __ATOMIC_RELEASE);
      if (!MDJ_LOAD(lt_kill_bad))
        mdj_link_close(lt_srvp);
      else
        bad = 1;
    }
  }
  FILE *f = mdj_link_fopen_hook(p, m);
  if (bad)
    MDJ_STORE(lt_srv_bad, 1);
  return f;
}

/* (release A63's first step) a WAV file: rate Hz, 16-bit stereo, n frames, the first sil of them silent, the rest a
 * square wave at a quarter of full scale (the AUTO CUE scan's long silence, 6k's check L5 M7; a rate the player refuses
 * and one it plays, its L2) */
static void lt_le(uint8_t *p, uint32_t v, int n) {
  for (int i = 0; i < n; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}

static int lt_wav(const char *path, uint32_t rate, uint32_t n, uint32_t sil) {
  FILE *f = fopen(path, "wb");
  if (!f)
    return -1;
  uint8_t h[44];
  uint32_t db = n * 4;
  memcpy(h, "RIFF", 4);
  lt_le(h + 4, 36 + db, 4);
  memcpy(h + 8, "WAVEfmt ", 8);
  lt_le(h + 16, 16, 4);
  lt_le(h + 20, 1, 2);
  lt_le(h + 22, 2, 2);
  lt_le(h + 24, rate, 4);
  lt_le(h + 28, rate * 4, 4);
  lt_le(h + 32, 4, 2);
  lt_le(h + 34, 16, 2);
  memcpy(h + 36, "data", 4);
  lt_le(h + 40, db, 4);
  fwrite(h, 1, 44, f);
  static int16_t b[2 * 4096];
  for (uint32_t i = 0; i < n;) {
    uint32_t k = n - i > 4096 ? 4096 : n - i;
    for (uint32_t j = 0; j < k; j++) {
      int16_t v = i + j < sil ? 0 : (((i + j) / 50) & 1) ? 8192 : -8192;
      b[2 * j] = b[2 * j + 1] = v;
    }
    fwrite(b, 4, k, f);
    i += k;
  }
  return fclose(f);
}

/* the LED the player's state asks for (the reader's record's bit, mdj_lights.h) */
static int lt_led(app_t *a, int id) {
  pthread_mutex_lock(&a->dk.mx);
  app_led_state(a);
  uint32_t w = a->ui.out.want;
  pthread_mutex_unlock(&a->dk.mx);
  return mdj_led_bit[id] >= 0 && (w >> mdj_led_bit[id]) & 1;
}

/* pixels of one colour on the panel's model (the last frame flipped) */
static int lt_pix(app_t *a, uint16_t c) {
  int n = 0;
  const uint16_t *m = (const uint16_t *)a->ui.fb.map;
  for (size_t i = 0; i < a->ui.fb.len / 2; i++)
    n += m[i] == c;
  return n;
}

/* (release A63's fix round, its review's finding 4) the player's message on the screen shown: the pixels of its colour
 * in the frame as the player draws it now, and the first and last row that differ from the same frame without it */
static int lt_msg(app_t *a, int *y0, int *y1) {
  static uint16_t w[480 * 272];
  app_draw(a, &a->ui.fb);
  mdj_fb_flip(&a->ui.fb);
  int n = lt_pix(a, mdj_rgb565(255, 220, 80));
  memcpy(w, a->ui.fb.map, sizeof w);
  uint32_t k = a->ui.toast_until_ms, m = a->trk.meta.toast_until_ms;
  a->ui.toast_until_ms = a->trk.meta.toast_until_ms = 0;
  app_draw(a, &a->ui.fb);
  mdj_fb_flip(&a->ui.fb);
  a->ui.toast_until_ms = k;
  a->trk.meta.toast_until_ms = m;
  *y0 = 272;
  *y1 = -1;
  const uint16_t *f = (const uint16_t *)a->ui.fb.map;
  for (int i = 0; i < 480 * 272; i++)
    if (f[i] != w[i]) {
      if (i / 480 < *y0)
        *y0 = i / 480;
      *y1 = i / 480;
    }
  return n;
}

/* the message now up, on the deck screen as it stands and on each of the browser's screens: how many of the six show
 * it, each where it hides no row (the browser's: the top bar, rows 0-15; the deck's: below the waveforms, 206-221);
 * what is wrong in w */
static int lt_msg_screens(app_t *a, char *w, size_t cap) {
  static const char *const nm[6] = {"the deck screen", "the categories", "a track list",
                                    "the playlists",   "the info",       "a source without a library"};
  int ok = 0, scr = a->ui.screen, rem = a->nav.browse_remote, hr = a->lnk.have_rlib;
  mdj_browse_t br = a->nav.br;
  size_t l = 0;
  w[0] = 0;
  for (int k = 0; k < 6; k++) {
    a->ui.screen = k ? SCREEN_BROWSE : SCREEN_DECK;
    if (k) {
      a->nav.browse_remote = 0;
      app_browse_reset(a, 0);
    }
    if (k == 2) {
      app_br_enter(a, 0);
      a->nav.br.sel = 0;
    } else if (k == 3)
      app_br_enter(a, 1);
    else if (k == 4)
      app_br_up(a);
    else if (k == 5) {
      a->nav.browse_remote = 1;
      a->lnk.have_rlib = 0;
    }
    int y0, y1, n = lt_msg(a, &y0, &y1), good = n > 100 && y1 >= y0 && y0 >= (k ? 0 : 206) && y1 <= (k ? 15 : 221);
    ok += good;
    if (!good && l < cap)
      l += (size_t)snprintf(w + l, cap - l, "; %s: %d pixels, rows %d-%d", nm[k], n, y0, y1);
    a->lnk.have_rlib = hr;
  }
  a->nav.browse_remote = rem;
  a->nav.br = br;
  a->ui.screen = scr;
  return ok;
}

#define P_PLAYER 27531 /* the player's LINK socket (UDP) */
#define P_PEER   27532 /* the other player's (UDP) */
#define P_FILES  27533 /* its file service (TCP) */
#define LO       0x7f000001u

/* ---- the other player: its beacons once a second, and ours as they arrive (linkhold_test's) ---- */
static int lt_sock = -1;
static volatile int lt_stop;
static int64_t lt_rx[8192];
static volatile int lt_nrx;
static pthread_t lt_th;

static void lt_send_one(void) {
  mdj_beacon_t b;
  memset(&b, 0, sizeof b);
  b.id = 0x7777;
  b.serving = 1;
  snprintf(b.name, sizeof b.name, "MDJ peer");
  uint8_t o[MDJ_LINK_BEACON_LEN];
  mdj_link_beacon_encode(&b, o);
  struct sockaddr_in to;
  memset(&to, 0, sizeof to);
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(LO);
  to.sin_port = htons(P_PLAYER);
  sendto(lt_sock, o, sizeof o, 0, (struct sockaddr *)&to, sizeof to);
}

static void *lt_peer(void *u) {
  (void)u;
  int64_t next = 0;
  while (!MDJ_LOAD(lt_stop)) {
    uint8_t p[256];
    for (;;) {
      ssize_t n = recv(lt_sock, p, sizeof p, MSG_DONTWAIT);
      if (n < 4)
        break;
      if (!memcmp(p, "MDJB", 4)) {
        int k = MDJ_LOAD(lt_nrx);
        if (k < 8192) {
          lt_rx[k] = mdj_now_us();
          __atomic_store_n(&lt_nrx, k + 1, __ATOMIC_RELEASE);
        }
      }
    }
    int64_t t = mdj_now_us();
    if (t >= next) {
      lt_send_one();
      next = t + 1000000;
    }
    usleep(20000);
  }
  return 0;
}

/* the longest gap in times[0..n) between t0 and t1 (from t0 to the first, between them, from the last to t1) */
static int64_t lt_gap(const int64_t *v, int n, int64_t t0, int64_t t1) {
  int64_t last = t0, g = 0;
  for (int i = 0; i < n; i++) {
    if (v[i] < t0 || v[i] > t1)
      continue;
    if (v[i] - last > g)
      g = v[i] - last;
    last = v[i];
  }
  return t1 - last > g ? t1 - last : g;
}

static int lt_count(const int64_t *v, int n, int64_t t0, int64_t t1) {
  int k = 0;
  for (int i = 0; i < n; i++)
    k += v[i] >= t0 && v[i] <= t1;
  return k;
}

/* the player's log: its stderr into a file, read back from an offset */
static char lt_logp[600];
static long lt_off;

static char *lt_log(void) {
  static char b[1 << 18];
  fflush(stderr);
  FILE *f = fopen(lt_logp, "r");
  size_t n = 0;
  if (f) {
    fseek(f, lt_off, SEEK_SET);
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
  }
  b[n] = 0;
  return b;
}

static void lt_mark(void) {
  fflush(stderr);
  struct stat st;
  lt_off = stat(lt_logp, &st) == 0 ? (long)st.st_size : 0;
}

static int lt_cnt(const char *s, const char *w) {
  int n = 0;
  for (const char *c = s; (c = strstr(c, w)); c++)
    n++;
  return n;
}

/* (the log's "loaded" lines, whatever the stick's path: release A63's first step) */
static int lt_nloaded(const char *s) {
  return lt_cnt(s, "\nloaded ") + (strncmp(s, "loaded ", 7) == 0);
}

/* the own stick's library read, as its mount reads it */
static void lt_relib(app_t *a, const char *stick) {
  char pdb[700];
  snprintf(pdb, sizeof pdb, "%s/PIONEER/rekordbox/export.pdb", stick);
  struct stat st;
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (mdj_lib_load(&a->nav.lib, pdb) <= 0 || stat(pdb, &st)) {
    printf("the synthetic stick's library: not read\n");
    exit(2);
  }
  a->nav.have_lib = 1;
  a->nav.lib_mt = (int64_t)st.st_mtime;
  a->usb.stick_present = 1;
  a->usb.km_read = 1;
  a->usb.hatch_checked = 1;
  a->nav.lib_srt = 0xff;
  app_lib_sorted(a, 0);
  a->nav.br.rows = 18;
  a->nav.br.mode = MDJ_BR_TOP;
}

/* an app as main sets one up for the device (a->simu.sim 0), the MDJ-900's keymap, a screen of RAM, the own stick's
 * library, its LINK socket on loopback (the other player at P_PEER, its files at P_FILES), Pro DJ Link's number taken
 * as claimed (no socket: the status only decided) */
static mdj_fb_t lt_fbm;

static app_t *lt_app(const char *stick) {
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
  a->cfg.set.prolink = 1;
  a->cfg.set.auto_cue = 1;
  a->cfg.set.quantize = 0;
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  app_apply_settings(a);
  mdj_sync_init(&a->net.sync, 0);
  mdj_pl_init(&a->net.pl, "MDJ", a->cfg.set.player_number);
  a->net.pl_state_was = MDJ_PL_ST_DONE;
  a->simu.sp.mh = 0xff;
  a->net.bt.idx = INT64_MIN;
  a->dk.fader_q16 = 65536;
  /* (a number taken: our status decided every 200 ms; no socket opened) */
  a->net.pl.state = MDJ_PL_ST_DONE;
  a->net.pl.num = 2;
  a->net.pln_retry_us = INT64_MAX / 2;
  a->inp.unit_type = 0x0d;
  a->inp.npads = mdj_unit_pads(a->inp.unit_type);
  mdj_keymap_unit(&a->inp.km, a->inp.unit_type);
  mdj_led_unit(a->inp.unit_type);
  a->ui.out.keyb_fd = -1;
  a->ui.out.vfd_fd = -1;
  /* (mdj_link_fopen_hook, its LINK opens seen: release A63's first step) */
  mdj_fopen_hook = lt_link_hook;
  /* (as main sets them) */
  a->proc.main_th = pthread_self();
  g_link_app = a;
  mdj_link_wait_hook = app_link_wait;
  mdj_mp3_stop_hook = app_mp3_stop;
  a->nav.lib_srt = a->lnk.rlib_srt = 0xff;
  if (mdj_link_open(&a->net.link, P_PLAYER, 0, "/nonexistent", 0x6161, "MDJ test") != 0) {
    printf("the player's LINK socket: %s\n", strerror(errno));
    exit(2);
  }
  a->net.link.port.no_ifconfig = 1;
  a->net.link.tx_port = P_PEER;
  a->net.link.port.bcast = LO;
  a->net.link_open = 1;
  mdj_link_client_port = P_FILES;
  memset(&lt_fbm, 0, sizeof lt_fbm);
  lt_fbm.w = 480;
  lt_fbm.h = 272;
  lt_fbm.bpp = 16;
  lt_fbm.stride = 960;
  lt_fbm.pages = 1;
  lt_fbm.len = 480 * 272 * 2;
  lt_fbm.fd = -1;
  /* (a model of fb0, as the sim's MDJ_SIM_FPS frames: drawn off screen, flipped into map) */
  lt_fbm.map = calloc(lt_fbm.len, 1);
  mdj_fb_offscreen(&lt_fbm);
  a->ui.fb = lt_fbm;
  a->ui.have_fb = 1;
  lt_relib(a, stick);
  return a;
}

static int lt_serve(mdj_link_t *s, const char *stick) {
  if (mdj_link_open(s, 0, P_FILES, "/nonexistent", 0x7777, "srv") != 0 || mdj_link_serve_start(s, stick) != 0)
    return -1;
  mdj_link_serve_on(s, 1);
  return 0;
}

/* the main loop's pass, as main makes it (the device's: the 1 ms reader off, no /dev/keyb: the reader's mailbox filled
 * by the test), its time and each frame's kept */
static int64_t lt_pt[200000], lt_ft[200000];
static int lt_npt, lt_nft;
static int64_t lt_last, lt_last_ui;
static int lt_frame;
/* (release A64) the 1 ms reader free to act in the middle of a pass although a track was awaited */
static int lt_loose;

static void lt_mid_pass(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  lt_loose += app_ld_awaited(a) && mdj_rd_may_act(&a->inp.rd);
  pthread_mutex_unlock(&a->dk.mx);
}

/* There is no sound card here. But a deck that waits for the master's beat counts its silence in the periods it renders
 * (release A65, DECISIONS Q312): so while it does, they are rendered as time goes, and where and when it sets out is
 * remembered. (Of a deck that starts at once its place and time stay as they are). at_us: the time the deck is rendered
 * up to; quiet: the silence it had left then */
#define LT_FRAME_US (1e6 / 44100)

static struct {
  double at_us, begun_us;
  uint32_t from, quiet;
} lt_sound;

static void lt_renders(app_t *a) {
  static int16_t out[256 * 2];
  pthread_mutex_lock(&a->dk.mx);
  mdj_deck_t *d = a->dk.deck;
  while (d && mdj_deck_waits(d) && lt_sound.at_us) {
    int64_t due = (int64_t)(((double)mdj_now_us() - lt_sound.at_us) / LT_FRAME_US);
    uint32_t n = due < 256 ? (uint32_t)(due > 0 ? due : 0) : 256, left = d->quiet;
    if (!n)
      break;
    lt_sound.from = mdj_pos(d);
    mdj_deck_render(d, out, n);
    if (!mdj_deck_waits(d))
      lt_sound.begun_us = lt_sound.at_us + left * LT_FRAME_US;
    lt_sound.at_us += n * LT_FRAME_US;
  }
  lt_sound.quiet = d ? d->quiet : 0;
  if (!lt_sound.quiet)
    lt_sound.at_us = 0;
  pthread_mutex_unlock(&a->dk.mx);
}

/* a pass that has timed the wait (anew): from the moment it reckoned with, which it leaves behind with the one from
 * which our beat may be judged (app_sync_moved) */
static void lt_renders_from_here(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck && mdj_deck_waits(a->dk.deck) && a->dk.deck->quiet != lt_sound.quiet) {
    double lead_us = (double)app_out_lead_at(a, mdj_now_us()) * 1e6 / mdj_tclk_rate(&a->net.tclk);
    lt_sound.at_us = (double)a->net.judge.from_us - MDJ_SYNC_HEARD_US - lead_us;
    lt_sound.begun_us = 0;
  }
  pthread_mutex_unlock(&a->dk.mx);
}

/* the sync part (lt_sync): the decoder's steps, two a pass, in the main loop's own thread as the simulator has them;
 * its thread decodes nothing here (lt_dec_stub). A deck that starts on the beat waits until its first sound is decoded
 * (app_sync_start) */
static int lt_decodes;

static void lt_pass(app_t *a) {
  for (int i = 0; lt_decodes && MDJ_LOAD(a->dec.dec_run) && i < 2; i++)
    mdj_pcm_fill_step(&a->dec.win);
  lt_renders(a);
  int64_t t = mdj_now_us();
  if (lt_npt < 200000)
    lt_pt[lt_npt++] = t;
  app_input_pass(a, -1, t, &lt_last);
  lt_mid_pass(a);
  app_track_ended(a);
  app_sync_step(a, t);
  lt_renders_from_here(a);
  app_link_poll(a);
  if (a->ui.have_fb && mdj_fb_due(&a->ui.fb, t, lt_last_ui)) {
    lt_last_ui = t;
    app_draw(a, &a->ui.fb);
    mdj_fb_flip(&a->ui.fb);
    lt_frame++;
    if (lt_nft < 200000)
      lt_ft[lt_nft++] = t;
  }
  if (t - a->ui.last_jog_us > 40000) {
    a->ui.last_jog_us = t;
    app_jog(a, t);
  }
  if ((lt_frame & 15) == 0)
    app_cue_tick(a, t);
  app_au_take();
  if (MDJ_LOAD(a->dec.dec_run))
    mdj_decprio_kick(&a->dec.dprio, a->dec.win.seek_req, a->dec.win.want, a->dec.win.base, a->dec.win.len,
                     a->dec.win.total);
  usleep(2000);
}

static int lt_passes_until(app_t *a, int (*done)(app_t *), int64_t max_us) {
  int64_t t0 = mdj_now_us();
  int n = 0;
  while (!done(a) && mdj_now_us() - t0 < max_us) {
    lt_pass(a);
    n++;
  }
  return done(a);
}

/* [16] as the reader's step runs beside a slow unload: PLAY goes down (bank 2 at 2: the MDJ-900's), and is it acted on
 * at once, on the old track? */
static app_t *lt_ap;
static int lt_join_n, lt_join_free;

static void lt_join_reader(void) {
  app_t *a = lt_ap;
  mdj_input_t in;
  mdj_input_idle(&in);
  int64_t t = mdj_now_us();
  pthread_mutex_lock(&a->dk.mx);
  lt_join_n++;
  lt_join_free += mdj_rd_may_act(&a->inp.rd);
  app_rd_step(a, &in, t, 1000);
  in.keys[2] = (2u << 16) | 2;
  app_rd_step(a, &in, t + 1000, 1000);
  mdj_input_idle(&in);
  app_rd_step(a, &in, t + 40000, 39000);
  pthread_mutex_unlock(&a->dk.mx);
}

static int lt_playing(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  int p = a->dk.deck && a->dk.deck->clk.playing;
  pthread_mutex_unlock(&a->dk.mx);
  return p;
}

static void lt_play(app_t *a, int on) {
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck)
    a->dk.deck->clk.playing = on;
  pthread_mutex_unlock(&a->dk.mx);
}

/* (walk: TRACK SEARCH's or CONTINUE's next try comes with the next pass) */
static int lt_idle(app_t *a) {
  return !a->load.loading && !a->load.ld_chk && !a->load.walk.dir;
}

static int lt_nochk(app_t *a) {
  return !a->load.ld_chk;
}

static int lt_rlib(app_t *a) {
  return a->lnk.have_rlib && !a->lnk.ljob.running;
}

/* SHIFT alone, down for 0.1 s, by the reader's own step */
static void lt_shift_tap(app_t *a, int64_t t) {
  mdj_input_t in;
  mdj_input_idle(&in);
  pthread_mutex_lock(&a->dk.mx);
  app_rd_step(a, &in, t, 1000);
  in.shift_down = 1;
  app_rd_step(a, &in, t + 10000, 1000);
  in.shift_down = 0;
  app_rd_step(a, &in, t + 110000, 1000);
  pthread_mutex_unlock(&a->dk.mx);
}

/* a key edge as the 1 ms reader posts one (under the lock, the read's time t), or a BROWSE turn */
static void lt_key(app_t *a, int key, int down, int64_t t) {
  pthread_mutex_lock(&a->dk.mx);
  mdj_rd_push_key(&a->inp.rd, key, key, down, 0, t, 1000);
  if (t > a->inp.rd.t_last)
    a->inp.rd.t_last = t;
  pthread_mutex_unlock(&a->dk.mx);
}

static void lt_turn(app_t *a, int rot) {
  pthread_mutex_lock(&a->dk.mx);
  mdj_rd_push_rot(&a->inp.rd, rot, 0, mdj_now_us(), 1000);
  pthread_mutex_unlock(&a->dk.mx);
}

static const mdj_track_t *lt_track(mdj_lib_t *L, uint32_t id) {
  for (uint32_t i = 0; i < L->n; i++)
    if (L->t[i].id == id)
      return &L->t[i];
  return 0;
}

/* the browser on the TRACK list of the source shown, its cursor on the track with this id */
static void lt_cursor(app_t *a, uint32_t id) {
  app_br_enter(a, 0);
  mdj_lib_t *L = app_lib(a);
  for (int i = 0; i < (int)L->n; i++) {
    const mdj_track_t *t = mdj_browse_track(&a->nav.br, L, i);
    if (t && t->id == id) {
      a->nav.br.sel = i;
      break;
    }
  }
  a->ui.screen = SCREEN_BROWSE;
}

/* a load as BROWSE's push asks for it on that row (the drain, its key's action), then the main loop's pass that takes
 * the key */
static int64_t lt_t0, lt_t1;

static void lt_push(app_t *a, uint32_t id) {
  lt_cursor(a, id);
  int64_t t = mdj_now_us();
  lt_key(a, K_BROWSE_PUSH, 1, t);
  lt_key(a, K_BROWSE_PUSH, 0, t + 1000);
}

static void lt_push_load(app_t *a, uint32_t id) {
  lt_push(a, id);
  lt_pass(a);
}

/* (the key taken, the load under way not looked at: what waits still waits after it, however slow the build) */
static void lt_pick(app_t *a, uint32_t id) {
  lt_push(a, id);
  app_input_pass(a, -1, mdj_now_us(), &lt_last);
}

/* ---- [21] (release A64) ---- */
/* the row with this id, of the own stick or the other's, now names another file */
static void lt_row(mdj_lib_t *L, uint32_t id, const char *path) {
  mdj_track_t *t = (mdj_track_t *)lt_track(L, id);
  if (t)
    snprintf(t->path, sizeof t->path, "%s", path);
}

/* a file of n bytes under the stick's Contents/SYNTH/ */
static int lt_put(const char *stick, const char *name, const void *b, size_t n) {
  char p[700];
  snprintf(p, sizeof p, "%s/Contents/SYNTH/%s", stick, name);
  FILE *f = (fopen)(p, "wb");
  if (!f)
    return -1;
  size_t w = fwrite(b, 1, n, f);
  return fclose(f) || w != n;
}

static int lt_kept(app_t *a, uint32_t id) {
  return a->trk.have_track && a->dk.deck && a->trk.cur_track_id == id && !a->load.loading && !a->load.ld_chk;
}

static void lt_a64(app_t *a, const char *stick, uint32_t longid) {
  printf(
      "[21] (release A64) a WAV's rate read over LINK and broken off midway; the buttons while it is read; picks of files that cannot be played\n");
  char p[700];
  snprintf(p, sizeof p, "%s/Contents/SYNTH/a64_44k.wav", stick);
  int made = lt_wav(p, 44100, 44100, 0) == 0;
  app_src(a, 1);
  int got = lt_passes_until(a, lt_rlib, 20000000);
  lt_row(&a->lnk.rlib, 7, "/Contents/SYNTH/a64_44k.wav");

  /* the read broken off: the file opens and no read of it works (k 0), or the first one does, 64 KB, and the sound
   * begins after them (k 1) */
  static uint8_t late[200000];
  memcpy(late, "RIFF\x38\x0d\x03\0WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0LIST", 40);
  lt_le(late + 40, 150000, 4);
  memcpy(late + 150044, "data", 4);
  lt_le(late + 150048, sizeof late - 150052, 4);
  made &= !lt_put(stick, "a64_late.wav", late, sizeof late);
  int chk = 0, y0, y1, n = 0, right = 0;
  char *lg;
  for (int k = 0; k < 2; k++) {
    lt_row(&a->lnk.rlib, 7, k ? "/Contents/SYNTH/a64_late.wav" : "/Contents/SYNTH/a64_44k.wav");
    lt_push_load(a, 6);
    lt_passes_until(a, lt_idle, 20000000);
    lt_play(a, 1);
    a->ui.toast_until_ms = 0;
    MDJ_STORE(lt_srv_left, k);
    lt_mark();
    lt_push_load(a, 7);
    chk = a->load.ld_chk;
    lt_passes_until(a, lt_nochk, 20000000);
    int loads = a->load.loading;
    lt_passes_until(a, lt_idle, 20000000);
    MDJ_STORE(lt_srv_left, -1);
    n = lt_msg(a, &y0, &y1);
    lg = lt_log();
    right += chk && !loads && lt_kept(a, 6) && lt_playing(a) &&
             strstr(lg, "did not answer as its sample rate was read: not loaded, the track in place kept") &&
             !strcmp(a->ui.toast, "LINK: READ FAILED, NOT LOADED") && n > 100;
  }
  lt_row(&a->lnk.rlib, 7, "/Contents/SYNTH/a64_late.wav");
  lt_push_load(a, 7);
  int whole = lt_passes_until(a, lt_idle, 20000000) && lt_kept(a, 7);
  lt_row(&a->lnk.rlib, 7, "/Contents/SYNTH/a64_44k.wav");
  lt_push_load(a, 6);
  lt_passes_until(a, lt_idle, 20000000);
  lt_play(a, 1);
  CHECK(
      made && got && right == 2 && whole,
      "track 6 of the other stick playing, a WAV picked, the read of its rate broken off after the file was opened, or after its first 64 KB: track 6 plays on, and the screen says why (%d of 2); read whole, that WAV loads",
      right);

  /* the buttons while a rate is read: live, on the track that plays */
  MDJ_STORE(lt_bps, 131072);
  lt_push_load(a, 7);
  chk = a->load.ld_chk;
  int passes = 0, free_ = 0, paused = 0;
  while (a->load.ld_chk && passes < 100000) {
    if (passes == 5) {
      int64_t t = mdj_now_us();
      lt_key(a, K_PLAY, 1, t);
      lt_key(a, K_PLAY, 0, t + 1000);
    }
    pthread_mutex_lock(&a->dk.mx);
    free_ += mdj_rd_may_act(&a->inp.rd);
    pthread_mutex_unlock(&a->dk.mx);
    passes++;
    lt_pass(a);
    if (a->load.ld_chk && passes == 10)
      paused = !lt_playing(a);
  }
  MDJ_STORE(lt_bps, 0);
  int d = lt_passes_until(a, lt_idle, 20000000);
  /* (not in the pass that has PLAY waiting in its mailbox: keys go in order) */
  CHECK(
      chk && passes > 20 && free_ >= passes - 2 && paused && d && lt_kept(a, 7),
      "while a WAV's rate is read over LINK the 1 ms reader may act (in %d of %d passes), and PLAY pressed then pauses the playing track at once; the WAV then loads",
      free_, passes);

  /* its header read, and damaged: known before the track in place is unloaded */
  static const uint8_t bad_wav[64] = {'R', 'I', 'F', 'F', 56, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 2};
  int put = lt_put(stick, "a64_bad.wav", bad_wav, sizeof bad_wav);
  lt_row(&a->lnk.rlib, 8, "/Contents/SYNTH/a64_bad.wav");
  lt_push_load(a, 6);
  lt_passes_until(a, lt_idle, 20000000);
  lt_play(a, 1);
  lt_mark();
  lt_push_load(a, 8);
  chk = a->load.ld_chk;
  lt_passes_until(a, lt_idle, 20000000);
  n = lt_msg(a, &y0, &y1);
  CHECK(
      !put && chk && lt_kept(a, 6) && lt_playing(a) && !strcmp(a->ui.toast, "CANNOT LOAD THIS TRACK") && n > 100 &&
          strstr(lt_log(), "a64_bad.wav (damaged, or a kind the player does not play)"),
      "a WAV of the other stick with a damaged header picked: track %u kept, playing, and the screen says it (%d pixels; unloaded before)",
      a->trk.cur_track_id, n);
  app_src(a, 0);

  /* the own stick: five files that cannot be played, picked while the long track loads, and again with it in place */
  static const uint8_t aifc[54] = {'F',  'O',  'R',  'M',  0,   0,   0, 46, 'A', 'I', 'F',  'C', 'C', 'O',
                                   'M',  'M',  0,    0,    0,   24,  0, 2,  0,   0,   0x10, 0,   0,   16,
                                   0x40, 0x0e, 0xac, 0x44, 0,   0,   0, 0,  0,   0,   'i',  'm', 'a', '4',
                                   0,    0,    'S',  'S',  'N', 'D', 0, 0,  0,   0,   0,    0};
  put = lt_put(stick, "a64_ima4.aif", aifc, sizeof aifc) | lt_put(stick, "a64_empty.flac", "", 0);
  static const char *const name[5] = {"gone.wav", "gone.mp3", "a64_bad.wav", "a64_ima4.aif", "a64_empty.flac"};
  lt_relib(a, stick);
  for (uint32_t k = 0; k < 5; k++) {
    snprintf(p, sizeof p, "/Contents/SYNTH/%s", name[k]);
    lt_row(&a->nav.lib, 2 + k, p);
  }
  lt_mark();
  MDJ_STORE(lt_bps, 400000);
  lt_push_load(a, longid);
  for (int i = 0; i < 30; i++)
    lt_pass(a);
  int kept[2] = {0, 0}, seen[2] = {0, 0};
  for (uint32_t k = 0; k < 5; k++) {
    a->ui.toast_until_ms = 0;
    lt_push_load(a, 2 + k);
    kept[0] += a->load.loading && !a->load.ld_have_next && a->ldr.ld.id == longid && !mdj_job_stopped(&a->load.ldj);
    a->ui.screen = SCREEN_DECK;
    seen[0] += lt_msg(a, &y0, &y1) > 100 && !strcmp(a->ui.toast, "CANNOT LOAD THIS TRACK");
  }
  MDJ_STORE(lt_bps, 0);
  d = lt_passes_until(a, lt_idle, 60000000);
  int in_place = lt_kept(a, longid);
  CHECK(
      !put && kept[0] == 5 && seen[0] == 5 && d && in_place && !strstr(lt_log(), ": stopped (a newer load"),
      "a file that is not there (a WAV, an MP3), a damaged WAV, a compressed AIFF and an empty FLAC of the own stick, each picked while the long track loads: refused at once, seen on LOADING (%d of 5), and the load goes on (%d of 5; before, each stopped it and left the deck empty)",
      seen[0], kept[0]);
  lt_play(a, 1);
  for (uint32_t k = 0; k < 5; k++) {
    a->ui.toast_until_ms = 0;
    lt_push_load(a, 2 + k);
    lt_passes_until(a, lt_idle, 20000000);
    kept[1] += lt_kept(a, longid) && lt_playing(a);
    a->ui.screen = SCREEN_DECK;
    seen[1] += lt_msg(a, &y0, &y1) > 100 && !strcmp(a->ui.toast, "CANNOT LOAD THIS TRACK");
  }
  CHECK(
      kept[1] == 5 && seen[1] == 5,
      "the same five picked with the long track playing: it plays on (%d of 5; unloaded before), and the screen says why (%d of 5)",
      kept[1], seen[1]);

  /* a stick that does not answer says nothing about the track: the load goes its way, and fails, as before */
  lt_row(&a->nav.lib, 9, "/Contents/SYNTH/a64_44k.wav");
  MDJ_STORE(lt_read_bytes, 0);
  MDJ_STORE(lt_fail_after, 1);
  lt_mark();
  lt_push_load(a, 9);
  d = lt_passes_until(a, lt_idle, 20000000);
  MDJ_STORE(lt_fail_after, 0);
  lg = lt_log();
  CHECK(
      d && !a->trk.have_track && strstr(lg, "a64_44k.wav (a read of it failed)") &&
          !strcmp(a->ui.toast, "CANNOT LOAD THIS TRACK"),
      "a good WAV of the own stick whose first read fails: not judged by that, the load says that a read failed, as before");
  lt_relib(a, stick);
}

/* ---- [22] (release A64): the lights ---- */
/* what the board has lit once the main loop has said what the player's state asks for (app_leds: the bits of the last
 * record, mdj_lights.h) */
static uint32_t lt_lights(app_t *a) {
  a->ui.have_out = 1; /* (no device: the record is made, and goes nowhere) */
  app_leds(a);
  a->ui.have_out = 0;
  return a->ui.out.have;
}

static uint32_t lt_bit(int id) {
  return mdj_led_bit[id] < 0 ? 0 : 1u << mdj_led_bit[id];
}

/* a track on the deck, playing, with a hot cue, a loop and MASTER TEMPO: its lights */
static uint32_t lt_busy_deck(app_t *a, uint32_t id) {
  lt_push_load(a, id);
  lt_passes_until(a, lt_idle, 20000000);
  pthread_mutex_lock(&a->dk.mx);
  mdj_deck_t *d = a->dk.deck;
  if (d) {
    d->clk.playing = 1;
    d->hot[0] = 1000;
    d->loop_in = 2000;
    d->loop_out = 30000;
    d->master_tempo = 1;
  }
  pthread_mutex_unlock(&a->dk.mx);
  return lt_lights(a);
}

static void lt_a64_lights(app_t *a, const char *stick, uint32_t longid) {
  printf("[22] (release A64) the lights of an empty deck\n");
  const uint32_t usb = lt_bit(LED_USB), all = lt_bit(LED_PLAY) | lt_bit(LED_HOT1) | lt_bit(LED_LOOP_IN) |
                                              lt_bit(LED_LOOP_OUT) | lt_bit(LED_MT) | lt_bit(LED_VINYL);
  app_src(a, 0);
  lt_relib(a, stick);
  a->cfg.set.vinyl = 1;
  app_push_settings(a);
  uint32_t before = lt_busy_deck(a, 3);
  /* a row whose file is not audio: known only once it loads, and then the deck is empty */
  lt_row(&a->nav.lib, 2, "/PIONEER/rekordbox/export.pdb");
  lt_push_load(a, 2);
  int loading = a->load.loading;
  uint32_t during = lt_lights(a);
  lt_passes_until(a, lt_idle, 20000000);
  uint32_t after = lt_lights(a);
  CHECK(
      (before & all) == all && (before & usb) && loading && during == before,
      "track 3 playing, a hot cue, a loop, MASTER TEMPO and VINYL on: its lights (0x%06x); a track picked: they stay while it loads (0x%06x)",
      before, during);
  CHECK(
      !a->trk.have_track && !a->dk.deck && after == usb,
      "its load fails, the deck is empty: every light of the old track is out, USB alone is lit (0x%06x; before, all of them stayed on)",
      after);
  lt_push_load(a, 4);
  lt_passes_until(a, lt_idle, 20000000);
  uint32_t next = lt_lights(a);
  CHECK(a->trk.cur_track_id == 4 && (next & lt_bit(LED_CUE)) && (next & lt_bit(LED_VINYL)) &&
            !(next & (lt_bit(LED_HOT1) | lt_bit(LED_LOOP_IN))),
        "track 4 loaded then: its own lights (0x%06x)", next);
  /* the same where a load ends for another reason: the stick pulled in the middle of it */
  before = lt_busy_deck(a, 3);
  MDJ_STORE(lt_bps, 1000000);
  lt_push_load(a, longid);
  for (int i = 0; i < 50 && a->load.loading; i++)
    lt_pass(a);
  app_stick_gone(a);
  lt_passes_until(a, lt_idle, 60000000);
  MDJ_STORE(lt_bps, 0);
  after = lt_lights(a);
  CHECK((before & all) == all && !a->dk.deck && after == usb,
        "the stick pulled while a track loads from it: the deck empty, USB alone lit (0x%06x)", after);
  lt_relib(a, stick);
}

/* ---- "sync" (test player 6l) ---- */
/* the other player, number 1 (we are 2): it plays 124.00 BPM in sync, takes MASTER when our status names it, and gives
 * it when we ask */
static struct {
  int64_t origin_us, status_us, next_beat;
  int master;
  uint8_t mh;
} lt_o;

#define LT_O_BPM100  12400
#define LT_O_BEAT_US (6000000000.0 / LT_O_BPM100)

static void lt_other_status(app_t *a, int64_t now) {
  mdj_pl_status_t st;
  memset(&st, 0, sizeof st);
  st.dev = 1;
  st.track_dev = 1;
  st.track_slot = 3;
  st.track_type = 1;
  st.play_state = 3;
  st.flags = (uint8_t)(MDJ_PL_F_PLAY | MDJ_PL_F_SYNC | (lt_o.master ? MDJ_PL_F_MASTER : 0));
  st.pitch1 = st.pitch2 = st.pitch3 = st.pitch4 = 0x100000;
  st.bpm100 = LT_O_BPM100;
  st.mm = lt_o.master ? 1 : 0;
  st.mh = lt_o.mh;
  lt_o.status_us = now;
  app_pl_status_in(a, &st, LO, "OTHER", now);
}

static void lt_other(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  int64_t now = mdj_now_us();
  pthread_mutex_lock(&a->dk.mx);
  if (s->master && s->mh == 1 && !lt_o.master) { /* named: it takes MASTER */
    lt_o.master = 1;
    lt_o.status_us = 0;
  } else if (s->req_to == 1 && lt_o.master && lt_o.mh != 2) { /* asked: it yields and names us */
    mdj_sync_resp_rx(s, 1, 1);
    lt_o.mh = 2;
    lt_o.status_us = 0;
  } else if (s->master && lt_o.master && lt_o.mh == 2) { /* we have it: it lets go */
    lt_o.master = 0;
    lt_o.mh = 0xff;
    lt_o.status_us = 0;
  }
  if (now - lt_o.status_us >= 200000)
    lt_other_status(a, now);
  while (lt_o.origin_us + (int64_t)((double)lt_o.next_beat * LT_O_BEAT_US) <= now) {
    int64_t at = lt_o.origin_us + (int64_t)((double)lt_o.next_beat * LT_O_BEAT_US);
    app_pl_beat_in(a, 1, LT_O_BPM100, at);
    lt_o.next_beat++;
  }
  pthread_mutex_unlock(&a->dk.mx);
}

static void lt_both(app_t *a, int64_t us) {
  int64_t until = mdj_now_us() + us;
  while (mdj_now_us() < until) {
    lt_pass(a);
    lt_other(a);
  }
}

/* the track that just started by itself: how far its beat is off the other player's as it reaches the DAC, ms */
static double lt_started_off(app_t *a) {
  mdj_deck_t *d = a->dk.deck;
  uint16_t bpm = 0;
  uint8_t beat = 0;
  if (!d)
    return 999;
  int waited = lt_sound.begun_us != 0;
  double ours = mdj_grid_phase_q16(&d->grid, waited ? lt_sound.from : mdj_pos(d), &bpm, &beat, a->trk.rate) / 65536.0;
  double heard =
      (waited ? lt_sound.begun_us : (double)a->net.sync.lined_us) + (double)a->au.au_lat_frames / 44.1 * 1000;
  double theirs = (heard - (double)lt_o.origin_us) / LT_O_BEAT_US;
  double off = ours - (theirs - floor(theirs));
  return (off - floor(off + 0.5)) * LT_O_BEAT_US / 1000;
}

/* Is that start on the beat? One that waited for it is so to the sample. One whose beat was there up to 3 ms ago as its
 * sound was ready begins at once, that much late (MDJ_SYNC_NEAR_US): never early, and never later than that */
static int lt_on_the_beat(double off) {
  return lt_sound.begun_us ? fabs(off) < 0.2 : off < 0.1 && off > -3.1;
}

/* where a frame of the deck's track lies in its beat, 0 to 1 */
static double lt_place(const app_t *a, uint32_t frame) {
  uint16_t bpm = 0;
  uint8_t beat = 0;
  return mdj_grid_phase_q16(&a->dk.deck->grid, frame, &bpm, &beat, a->trk.rate) / 65536.0;
}

/* in so many ms the master's beat is where a deck stands at this place of its own, if that starts now: half a beat at
 * most, and below 0 it was there already */
static double lt_beat_in(const app_t *a, double place) {
  const double heard = (double)mdj_now_us() + (double)a->au.au_lat_frames / 44.1 * 1000;
  const double part = place - (heard - (double)lt_o.origin_us) / LT_O_BEAT_US;
  return (part - floor(part + 0.5)) * LT_O_BEAT_US / 1000;
}

/* the main loop stands still until the beat is `ms` away (below 0: until it was there so long ago). The other player
 * goes on */
static void lt_still_until(app_t *a, double place, double ms) {
  double more = lt_beat_in(a, place) - ms;
  if (more < 0)
    more += LT_O_BEAT_US / 1000;
  const int64_t moment = mdj_now_us() + (int64_t)(more * 1000);
  while (moment - mdj_now_us() > 1000) {
    lt_other(a);
    usleep(500);
  }
  while (mdj_now_us() < moment) {
  }
}

/* the track is loaded, and the main loop has not taken it in yet */
static int lt_is_loaded(app_t *a) {
  return a->load.loading && a->load.ldj.running && !mdj_job_busy(&a->load.ldj);
}

/* our track is replaced (its end with CONTINUE, or TRACK SEARCH) while we are MASTER with SYNC lit or not, or follow;
 * the load slowed, as a big file's. It is taken in as the master's beat is `part` of a beat away from the place where
 * the next track will stand (below 0: gone by). So far from it the start is always one that is timed. (The synthetic
 * tracks all begin alike, so the one on the deck says where the next one will stand) */
enum { LT_ENDS, LT_SEARCHED };

static void lt_change(app_t *a, int how, int synced, int as_master, double part) {
  mdj_sync_t *s = &a->net.sync;
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck)
    a->dk.deck->clk.playing = 1;
  if (as_master != s->master)
    app_master_press(a);
  pthread_mutex_unlock(&a->dk.mx);
  lt_both(a, 1200000);
  pthread_mutex_lock(&a->dk.mx);
  if (synced != (s->master ? s->sync_wanted : s->sync))
    app_sync_press(a);
  pthread_mutex_unlock(&a->dk.mx);
  lt_both(a, 1200000);
  int ready = s->master == as_master && lt_o.master != as_master;
  uint32_t was = a->trk.cur_track_id;
  int32_t had = a->dk.pitch_q16;
  const double place = lt_place(a, a->dk.deck->cue);
  memset(&lt_sound, 0, sizeof lt_sound);
  lt_mark();
  MDJ_STORE(lt_bps, 1500000);
  if (how == LT_ENDS) {
    pthread_mutex_lock(&a->dk.mx);
    a->dk.deck->clk.ended = 1;
    pthread_mutex_unlock(&a->dk.mx);
  } else {
    int64_t k = mdj_now_us();
    lt_key(a, K_TRACK_SEARCH_BACK, 1, k);
    lt_key(a, K_TRACK_SEARCH_BACK, 0, k + 1000);
  }
  int moved = 0, n = 0;
  int64_t give_up = mdj_now_us() + 60000000;
  lt_pass(a);
  while (!lt_idle(a) && mdj_now_us() < give_up) {
    if (lt_is_loaded(a))
      lt_still_until(a, place, part * LT_O_BEAT_US / 1000);
    lt_other(a);
    lt_pass(a);
    moved |= lt_o.master && !s->master;
    n++;
  }
  int64_t there = mdj_now_us();
  while (!lt_playing(a) && mdj_now_us() - there < 1000000) { /* (it waits for the beat, a whole one at most) */
    lt_other(a);
    lt_pass(a);
  }
  double off = lt_started_off(a), waited = (double)(mdj_now_us() - there) / 1000;
  int32_t tempo = s->target_q16;
  MDJ_STORE(lt_bps, 0);
  int plays = a->dk.deck && a->dk.deck->clk.playing && a->trk.cur_track_id != was;
  lt_both(a, 300000);
  int32_t match = (int32_t)(((int64_t)LT_O_BPM100 << 16) / 12800), pitch = a->dk.deck ? a->dk.deck->clk.pitch_q16 : 0;
  /* (there is no sound card here: the deck stands where it started, so the sync's correction of it says nothing. The
   * match does) */
  char *lg = lt_log();
  const char *what = how == LT_ENDS ? "its track ends (CONTINUE)" : "TRACK SEARCH";
  if (as_master && synced)
    CHECK(ready && plays && n > 20 && moved && lt_o.master && !s->master && s->sync &&
              strstr(lg, "sync: master moved to player 1 (OTHER): our SYNC is on, we follow it"),
          "MASTER with SYNC lit, %s: the other player is MASTER while the next track loads (%d passes), we follow it",
          what, n);
  else if (as_master)
    CHECK(
        ready && plays && moved && lt_o.master && !s->master && !s->sync && pitch == had &&
            !strstr(lg, "PLAY in phase"),
        "MASTER with SYNC off, %s: the other player is MASTER, our next track plays free, at the tempo the deck had (%+.2f %%)",
        what, (pitch - 65536) / 655.36);
  else
    CHECK(ready && plays && lt_o.master && !s->master && s->sync, "following, %s: the other player keeps MASTER", what);
  if (synced) {
    CHECK(
        lt_on_the_beat(off) && waited < 600 && strstr(lg, "sync: PLAY in phase with player 1 (OTHER): "),
        "... and our next track starts on its beat: %.2f ms off (A63: anywhere, up to half a beat, 242 ms), %.0f ms after it was there",
        off, waited);
    CHECK(tempo == match, "... at its tempo (%+.3f %%, the match %+.3f)", (tempo - 65536) / 655.36,
          (match - 65536) / 655.36);
  }
}

/* CONTINUE needs a next track: at the end of the list, back to its start first */
static void lt_not_the_last(app_t *a) {
  if (app_track_row(&a->nav.lib, a->trk.cur_track_id) < (int)a->nav.lib.n - 1)
    return;
  lt_push_load(a, 3);
  lt_passes_until(a, lt_idle, 20000000);
}

/* The main loop goes on until the master's beat is where a track that starts now has to go back by `part` of a beat: it
 * cannot, so it waits. (The synthetic tracks all begin alike, so the one on the deck says how the next one does) */
static void lt_until_a_wait(app_t *a, int how, double part) {
  if (how == LT_ENDS)
    lt_not_the_last(a);
  uint16_t bpm = 0;
  uint8_t beat = 0;
  double first = mdj_grid_phase_q16(&a->dk.deck->grid, 1, &bpm, &beat, a->trk.rate) / 65536.0;
  double heard = (double)mdj_now_us() + (double)a->au.au_lat_frames / 44.1 * 1000;
  double theirs = (heard - (double)lt_o.origin_us) / LT_O_BEAT_US;
  double more = first - part - theirs;
  lt_both(a, (int64_t)((more - floor(more)) * LT_O_BEAT_US));
}

/* our track is replaced, the load as fast as the disk; 1 when the next one then stands and waits for the beat */
static int lt_next_waits(app_t *a, int how) {
  if (how == LT_ENDS) {
    pthread_mutex_lock(&a->dk.mx);
    a->dk.deck->clk.playing = 1;
    a->dk.deck->clk.ended = 1;
    pthread_mutex_unlock(&a->dk.mx);
  } else {
    int64_t k = mdj_now_us();
    lt_key(a, K_TRACK_SEARCH_BACK, 1, k);
    lt_key(a, K_TRACK_SEARCH_BACK, 0, k + 1000);
  }
  int64_t give_up = mdj_now_us() + 20000000;
  lt_pass(a);
  while (!lt_idle(a) && mdj_now_us() < give_up) {
    lt_other(a);
    lt_pass(a);
  }
  pthread_mutex_lock(&a->dk.mx);
  int waits = a->dk.deck && mdj_deck_waits(a->dk.deck);
  pthread_mutex_unlock(&a->dk.mx);
  return waits;
}

/* is the sound decoded from which the deck would start? */
static int lt_can_sound(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  const int can = app_sync_room(a->dk.deck, mdj_deck_heard_pos(a->dk.deck));
  pthread_mutex_unlock(&a->dk.mx);
  return can;
}

/* the standing still that lt_starts_after puts into a pass, right before the network step looks at the clock: so the
 * time that this computer takes for the pass is not in the way */
static struct {
  app_t *a;
  double place, ago;
} lt_stands;

static void lt_stand_still(void) {
  lt_still_until(lt_stands.a, lt_stands.place, -lt_stands.ago);
}

/* CONTINUE, and as the next track's sound is ready the master's beat was there `ago` ms ago: 1 when the track starts at
 * once then, 0 when it waits. *off: how far from the beat it starts. The decoder is held back until just before that
 * moment, and the main loop stands still from there to it. -1: the moment has passed (this computer stood still) */
static int lt_starts_after(app_t *a, double ago, double *off) {
  lt_both(a, 300000);
  lt_not_the_last(a);
  memset(&lt_sound, 0, sizeof lt_sound);
  lt_decodes = 0;
  lt_next_waits(a, LT_ENDS);
  const double place = lt_place(a, mdj_deck_heard_pos(a->dk.deck));
  for (int n = 0; n < 2000 && !(lt_beat_in(a, place) > 30 && lt_beat_in(a, place) < 90); n++) {
    lt_other(a);
    lt_pass(a);
  }
  int steps = 0;
  for (; steps < 1000 && !lt_can_sound(a); steps++)
    mdj_pcm_fill_step(&a->dec.win);
  const int missed = !steps || lt_beat_in(a, place) < 5;
  lt_stands.a = a;
  lt_stands.place = place;
  lt_stands.ago = ago;
  if (!missed)
    lt_once_at_the_step = lt_stand_still;
  lt_pass(a);
  lt_decodes = 1;
  const int at_once = lt_playing(a) && !lt_sound.begun_us;
  for (int64_t there = mdj_now_us(); !lt_playing(a) && mdj_now_us() - there < 1000000;) {
    lt_other(a);
    lt_pass(a);
  }
  *off = lt_started_off(a);
  return missed ? -1 : at_once;
}

/* The next track's sound is ready just after the master's beat: 1.5 ms, and it starts at once, late by as much as the
 * beat is gone then; 4 ms, and it waits for the next one. (A computer that stands still at that moment lets it pass, so
 * there are more tries) */
static void lt_just_missed(app_t *a) {
  int began = 0, waited = 0, wrong = 0;
  double latest = 0, most = 0, off = 0;
  for (int i = 0; i < 30 && began < 2; i++) {
    const int at_once = lt_starts_after(a, 1.5, &off);
    wrong += !lt_on_the_beat(off);
    if (at_once != 1)
      continue;
    began++;
    wrong += off > -1.4;
    latest = fmax(latest, -off);
  }
  CHECK(
      began == 2 && !wrong,
      "following, the beat was there 1.5 ms before the next track's sound is ready, twice (%d): it starts at once, %.2f "
      "ms late at most",
      began, latest);
  wrong = 0;
  for (int i = 0; i < 30 && waited < 2; i++) {
    const int at_once = lt_starts_after(a, 4, &off);
    waited += at_once == 0;
    wrong += at_once == 1 || !lt_on_the_beat(off);
    most = fmax(most, fabs(off));
  }
  CHECK(waited == 2 && !wrong, "... 4 ms before it, twice (%d): it waits for the next beat, %.2f ms off at most",
        waited, most);
}

/* one count of the jog, as the 1 ms reader gives it, and two periods of the audio thread after it */
static void lt_jog_count(app_t *a) {
  static int16_t out[256 * 2];
  pthread_mutex_lock(&a->dk.mx);
  mdj_jog(a->dk.deck, 1, 1000, 0);
  mdj_deck_nudge_read(a->dk.deck, 1, 1000);
  for (int i = 0; i < 2; i++)
    mdj_deck_render(a->dk.deck, out, 256);
  pthread_mutex_unlock(&a->dk.mx);
}

/* The next track waits for the beat, a whole one at most, and the DJ does something meanwhile: one count of the jog, or
 * TRACK SEARCH once more. Both have been told to play, so both do. The change is made where the next track has to wait
 * (lt_until_a_wait); a computer that stands still just then lets that moment pass, so there are more tries than waits
 * asked for */
static void lt_hand(app_t *a) {
  static const char *const WHAT[3] = {"TRACK SEARCH, one count of the jog while the next track waits for the beat",
                                      "CONTINUE, the same", "TRACK SEARCH once more while the next track waits"};
  for (int k = 0; k < 3; k++) {
    int waits = 0, plays = 0, right = 0;
    double most = 0;
    for (int i = 0; i < 30 && waits < 3; i++) {
      int how = k == 1 ? LT_ENDS : LT_SEARCHED;
      if (!lt_playing(a))
        lt_play(a, 1);
      lt_until_a_wait(a, how, 0.25 + 0.07 * (i % 3));
      if (!lt_next_waits(a, how))
        continue;
      waits++;
      if (k < 2)
        lt_jog_count(a);
      else
        lt_next_waits(a, LT_SEARCHED);
      int64_t there = mdj_now_us();
      for (int n = 0; !lt_playing(a) && (n < 200 || mdj_now_us() - there < 600000); n++) {
        lt_other(a);
        lt_pass(a);
      }
      plays += lt_playing(a);
      const double off = lt_started_off(a);
      right += lt_on_the_beat(off);
      most = fmax(most, fabs(off));
    }
    CHECK(waits == 3 && plays == 3 && right == 3,
          "%s, three times (%d): it plays all the same (%d), %.2f ms off the beat at most", WHAT[k], waits, plays,
          most);
  }
  /* a LOAD from the browser on a deck that waits, AUTO CUE off, in CDJ mode: as on any deck that plays, the new track
   * stands. (From a deck that stands on its cue point it would play at once: test player 6h, app_ld_finish) */
  int waits = 0, stands = 0;
  a->cfg.set.auto_cue = 0;
  a->cfg.set.vinyl = 0;
  app_push_settings(a);
  for (int i = 0; i < 30 && waits < 2; i++) {
    if (!lt_playing(a))
      lt_play(a, 1);
    lt_until_a_wait(a, LT_SEARCHED, 0.35);
    if (!lt_next_waits(a, LT_SEARCHED))
      continue;
    waits++;
    int cdj = !a->dk.deck->vinyl;
    lt_push_load(a, 3 + (uint32_t)i % 2);
    lt_passes_until(a, lt_idle, 20000000);
    lt_both(a, 500000);
    stands += cdj && a->trk.cur_track_id == 3 + (uint32_t)i % 2 && !lt_playing(a);
  }
  a->cfg.set.auto_cue = 1;
  a->cfg.set.vinyl = 1;
  app_push_settings(a);
  CHECK(
      waits == 2 && stands == 2,
      "a LOAD while the next track waits, AUTO CUE off, CDJ mode, twice (%d): the new track stands, as on a deck that plays (%d)",
      waits, stands);
}

/* A deck the DJ has stopped, though it still sounds: PAUSE brakes it, CUE is held for a preview. TRACK SEARCH to
 * another track leaves that one standing at its start, SYNC on or off */
static void lt_stopped(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  for (int synced = 1; synced >= 0; synced--) {
    int loaded = 0, stands = 0;
    pthread_mutex_lock(&a->dk.mx);
    if (synced != s->sync)
      app_sync_press(a);
    pthread_mutex_unlock(&a->dk.mx);
    for (int i = 0; i < 6; i++) {
      if (!lt_playing(a))
        lt_play(a, 1);
      lt_both(a, 300000);
      pthread_mutex_lock(&a->dk.mx);
      mdj_deck_t *d = a->dk.deck;
      if (i % 3)
        d->cue_held = 1;
      else
        d->ramp_dir = -1;
      pthread_mutex_unlock(&a->dk.mx);
      uint32_t was = a->trk.cur_track_id;
      int64_t k = mdj_now_us();
      int key = i % 2 ? K_TRACK_SEARCH_BACK : K_TRACK_SEARCH_FWD;
      lt_key(a, key, 1, k);
      lt_key(a, key, 0, k + 1000);
      lt_pass(a);
      lt_passes_until(a, lt_idle, 20000000);
      lt_both(a, 500000);
      loaded += a->trk.cur_track_id != was;
      stands += !lt_playing(a);
    }
    CHECK(loaded == 6 && stands == 6 && s->sync == synced,
          "SYNC %s, TRACK SEARCH while PAUSE brakes the deck, or CUE is held (%d): the next track stands (%d)",
          synced ? "on" : "off", loaded, stands);
  }
}

/* The end of the track, play mode CONTINUE. A deck that plays goes on with the next one, though the main loop may look
 * only some periods later. One the DJ has stopped stands at its end, however it came there: PAUSE still braked it, CUE
 * is held for a preview, or it is paused and SEARCH is held */
static void lt_at_the_end(app_t *a) {
  static int16_t out[256 * 2];
  int goes_on[4] = {0, 0, 0, 0}, stands[4] = {0, 0, 0, 0}, brakes = 0;
  for (int what = 0; what < 4; what++)
    for (int i = 0; i < 2; i++) {
      lt_push_load(a, 3);
      lt_passes_until(a, lt_idle, 20000000);
      lt_play(a, what != 3);
      pthread_mutex_lock(&a->dk.mx);
      mdj_deck_t *d = a->dk.deck;
      mdj_deck_seek(d, d->clk.src_frames - 2);
      if (what == 1) { /* (VINYL, a STOP TIME of 465 ms: PAUSE brakes) */
        d->vinyl = 1;
        d->brake_frames = (int)(0.465 * 44100);
        act_key(a, K_PLAY, 1, 0);
        brakes += d->clk.playing && d->ramp_dir < 0;
      }
      if (what == 2)
        d->cue_held = 1;
      if (what == 3)
        d->scan = 1;
      for (int k = 0; k < 4; k++)
        mdj_deck_render(d, out, 256);
      d->scan = 0;
      pthread_mutex_unlock(&a->dk.mx);
      lt_pass(a);
      lt_passes_until(a, lt_idle, 20000000);
      lt_both(a, 300000);
      goes_on[what] += a->trk.cur_track_id != 3 && lt_playing(a);
      stands[what] += a->trk.cur_track_id == 3 && !lt_playing(a);
    }
  CHECK(goes_on[0] == 2, "CONTINUE, the end of a track that plays, twice: the next one plays (%d)", goes_on[0]);
  CHECK(
      brakes == 2 && stands[1] == 2 && stands[2] == 2 && stands[3] == 2,
      "... the end reached while PAUSE brakes the deck (%d), CUE is held (%d), or SEARCH moves the paused deck (%d): it stands there",
      stands[1], stands[2], stands[3]);
  lt_push_load(a, 4); /* (a fresh deck for what comes next, which sets the end by hand) */
  lt_passes_until(a, lt_idle, 20000000);
}

static void lt_sync(app_t *a, uint32_t longid) {
  lt_decodes = 1;
  lt_push_load(a, longid - 1);
  lt_passes_until(a, lt_idle, 20000000);
  a->cfg.set.play_mode = 0;
  a->au.au_lat_frames = 1152; /* (no sound card here: four periods and a half, as on the unit) */
  a->dk.fader_q16 = 65536 + 655;
  memset(&lt_o, 0, sizeof lt_o);
  lt_o.mh = 0xff;
  lt_o.origin_us = mdj_now_us() + 20000;
  lt_both(a, 1500000);
  printf("[sync] the MASTER's track changes while another player follows in sync (DECISIONS Q298)\n");
  lt_change(a, LT_ENDS, 1, 1, 0.25);
  lt_change(a, LT_SEARCHED, 1, 1, -0.25);
  lt_change(a, LT_ENDS, 1, 0, 0.25);
  lt_change(a, LT_SEARCHED, 1, 0, -0.25);
  lt_just_missed(a);
  lt_hand(a);
  lt_stopped(a);
  lt_at_the_end(a);
  lt_change(a, LT_ENDS, 0, 1, 0.25);
  lt_decodes = 0;
}

/* the test's start: its log, the other player (its beacons, its file service over the same stick), the app with the own
 * stick in. 0 where one of them cannot be had */
static app_t *lt_setup(const char *stick, const char *work, mdj_link_t *srv) {
  setvbuf(stdout, 0, _IOLBF, 0);
  signal(SIGPIPE, SIG_IGN);
  lt_main = pthread_self();
  snprintf(lt_logp, sizeof lt_logp, "%s/loadoff.log", work);
  int lfd = open(lt_logp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (lfd < 0) {
    perror(lt_logp);
    return 0;
  }
  dup2(lfd, 2);
  close(lfd);
  setvbuf(stderr, 0, _IONBF, 0);
  lt_sock = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in me;
  memset(&me, 0, sizeof me);
  me.sin_family = AF_INET;
  me.sin_addr.s_addr = htonl(LO);
  me.sin_port = htons(P_PEER);
  int one = 1;
  setsockopt(lt_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  if (bind(lt_sock, (struct sockaddr *)&me, sizeof me) != 0) {
    printf("the other player's socket: %s\n", strerror(errno));
    return 0;
  }
  if (lt_serve(srv, stick) != 0) {
    printf("the file service on %d: %s\n", P_FILES, strerror(errno));
    return 0;
  }
  lt_srvp = srv;
  app_t *a = lt_app(stick);
  pthread_create(&lt_th, 0, lt_peer, 0);
  /* (the other player heard, our status going) */
  for (int i = 0; i < 100; i++)
    lt_pass(a);
  return a;
}

static uint32_t lt_last_id(const app_t *a) { /* (the last track: the long one) */
  uint32_t last = 0;
  for (uint32_t i = 0; i < a->nav.lib.n; i++)
    if (a->nav.lib.t[i].id > last)
      last = a->nav.lib.t[i].id;
  return last;
}

#ifndef LOADOFF_NO_MAIN /* (tests/walk_test.c takes all above for its own) */
int main(int argc, char **argv) {
  const int only21 = argc == 4 && !strcmp(argv[3], "--only21");
  const int only_sync = argc == 4 && !strcmp(argv[3], "sync");
  if (argc != 3 && !only21 && !only_sync) {
    fprintf(stderr, "usage: loadoff_test STICK WORK_DIR [--only21 | sync]\n");
    return 2;
  }
  const char *stick = argv[1];
  mdj_link_t srv;
  app_t *a = lt_setup(stick, argv[2], &srv);
  if (!a)
    return 2;
  uint32_t longid = lt_last_id(a);
  if (only21)
    goto part21;

  if (only_sync) {
    lt_sync(a, longid);
    MDJ_STORE(lt_stop, 1);
    pthread_join(lt_th, 0);
    a->trk.cue_write = 0;
    app_unload(a); /* (its decoder's thread with it) */
    mdj_link_close(&srv);
    const int code = verdict();
    fflush(stdout);
    _exit(code); /* (the ways out of the other parts are theirs) */
  }

  printf("[1] a load from the own stick, its reads slowed (1 MB/s): the main loop goes on through it\n");
  {
    lt_mark();
    int p0 = lt_npt, f0 = lt_nft;
    MDJ_STORE(lt_bps, 1000000);
    lt_t0 = mdj_now_us();
    lt_push_load(a, longid);
    int started = a->load.loading;
    /* a turn of BROWSE 1 s into the load: acted on as it comes */
    int64_t tt = mdj_now_us();
    while (a->load.loading && mdj_now_us() - tt < 1000000)
      lt_pass(a);
    a->ui.screen = SCREEN_BROWSE;
    int sel0 = a->nav.br.sel;
    lt_turn(a, -1);
    lt_pass(a);
    int sel1 = a->nav.br.sel, turned_in = a->load.loading;
    a->ui.screen = SCREEN_DECK;
    int done = lt_passes_until(a, lt_idle, 60000000);
    lt_t1 = mdj_now_us();
    MDJ_STORE(lt_bps, 0);
    int np = lt_npt - p0, nf = lt_nft - f0, ns = lt_count(lt_st, lt_nst, lt_t0, lt_t1);
    int64_t pg = lt_gap(lt_pt, lt_npt, lt_t0, lt_t1), fg = lt_gap(lt_ft, lt_nft, lt_t0, lt_t1);
    int64_t bg = lt_gap(lt_rx, __atomic_load_n(&lt_nrx, __ATOMIC_ACQUIRE), lt_t0, lt_t1),
            sg = lt_gap(lt_st, lt_nst, lt_t0, lt_t1);
    char *lg = lt_log();
    double ls = (lt_t1 - lt_t0) / 1e6;
    CHECK(
        started && done && a->trk.have_track && a->dk.deck && a->trk.cur_track_id == longid && !a->trk.track_remote &&
            lt_t1 - lt_t0 > 2000000,
        "BROWSE's push on the long track: the load ran off the main loop for %.2f s (more than 2 s: what the test needs), the track then in place (id %u)",
        ls, a->trk.cur_track_id);
    CHECK(
        np >= 50 * ls / 4 && nf >= 10 * ls / 4 && fg < 1000000,
        "the main loop went on: %d passes and %d frames drawn (the LOADING screen) in it, the longest gap between passes %lld ms, between frames %lld ms (6i: none, the load's whole length)",
        np, nf, (long long)(pg / 1000), (long long)(fg / 1000));
    CHECK(
        bg <= 1500000 && sg <= 500000 && ns >= 5 * ls / 2,
        "the network went on: the other player heard our beacons all through it (the longest gap %lld ms), our status decided %d times (the longest gap %lld ms)",
        (long long)(bg / 1000), ns, (long long)(sg / 1000));
    CHECK(turned_in && sel1 == sel0 - 1,
          "a turn of BROWSE during the load acted on as it came (the row %d -> %d, the load still under way)", sel0,
          sel1);
    CHECK(
        a->dk.deck && mdj_pos(a->dk.deck) == a->dk.deck->cue && strstr(lg, "load: ") &&
            strstr(lg, " s on the loader thread, the source opened in ") && strstr(lg, "passes, the longest ") &&
            !strstr(lg, "LINK LOST") && !strstr(lg, "is gone"),
        "the track at its cue point (AUTO CUE); the load's line names the loader thread and the main loop's longest pass; nothing lost, no one gone");
  }

  printf(
      "[2] a load from the other player's stick, its file service slowed (1 MB/s): the main loop goes on; the network step only on its thread\n");
  {
    app_src(a, 1);
    int got = lt_passes_until(a, lt_rlib, 20000000);
    const mdj_track_t *t = got ? lt_track(&a->lnk.rlib, longid) : 0;
    CHECK(got && a->nav.browse_remote && t && strstr(t->path, "synth"),
          "LINK picked: the other stick's library fetched (%u tracks)", a->lnk.rlib.n);
    lt_mark();
    int p0 = lt_npt, f0 = lt_nft;
    int so0 = MDJ_LOAD(lt_steps_other);
    uint32_t pu0 = a->load.pumps;
    MDJ_STORE(lt_bps, 1000000);
    lt_t0 = mdj_now_us();
    lt_push_load(a, longid);
    int started = a->load.loading;
    int done = lt_passes_until(a, lt_idle, 60000000);
    lt_t1 = mdj_now_us();
    MDJ_STORE(lt_bps, 0);
    int np = lt_npt - p0, nf = lt_nft - f0, ns = lt_count(lt_st, lt_nst, lt_t0, lt_t1);
    int64_t pg = lt_gap(lt_pt, lt_npt, lt_t0, lt_t1);
    int64_t bg = lt_gap(lt_rx, __atomic_load_n(&lt_nrx, __ATOMIC_ACQUIRE), lt_t0, lt_t1),
            sg = lt_gap(lt_st, lt_nst, lt_t0, lt_t1);
    char *lg = lt_log();
    double ls = (lt_t1 - lt_t0) / 1e6;
    CHECK(started && done && a->trk.have_track && a->trk.track_remote && a->trk.cur_track_id == longid &&
              lt_t1 - lt_t0 > 2000000,
          "the long track loaded from the other stick off the main loop in %.2f s", ls);
    CHECK(
        np >= 50 * ls / 4 && nf >= 10 * ls / 4 && bg <= 1500000 && sg <= 500000 && ns >= 5 * ls / 2,
        "the main loop went on: %d passes (the longest gap %lld ms), %d frames; our beacons heard all through it (the longest gap %lld ms), our status decided %d times (the longest gap %lld ms)",
        np, (long long)(pg / 1000), nf, (long long)(bg / 1000), ns, (long long)(sg / 1000));
    CHECK(
        MDJ_LOAD(lt_steps_other) == so0 && a->load.pumps == pu0 &&
            strstr(lg, " s on the loader thread from the other player's stick, the source opened in ") &&
            !strstr(lg, "LINK LOST"),
        "the network step ran on the main loop's thread only (%d on another), none from the LINK client's requests (the main loop was not waiting: %u); the load's line from the other stick",
        MDJ_LOAD(lt_steps_other) - so0, a->load.pumps - pu0);
  }

  printf(
      "[3] keys during a load: PLAY and HOT CUE 1 wait for the new track and act on it in order; the jog's counts read meanwhile dropped; it begins with hot cues A to D, and SHIFT tapped meanwhile is its own\n");
  {
    app_src(a, 0);
    a->trk.cue_write = 0;
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    /* (a tap the main loop has not said yet as it starts the load, as it may be with CONTINUE's) */
    lt_shift_tap(a, mdj_now_us() - 300000);
    int bank_was = a->dk.hot_bank;
    app_load_track(a, lt_track(&a->nav.lib, longid), 0);
    int a0 = lt_nact, bank_new = a->dk.hot_bank;
    lt_shift_tap(a, mdj_now_us() - 150000);
    int64_t t = mdj_now_us();
    lt_key(a, K_PLAY, 1, t);
    lt_key(a, K_PLAY, 0, t + 50000);
    lt_key(a, K_HOT1, 1, t + 100000);
    lt_key(a, K_HOT1, 0, t + 150000);
    /* (the jog turned: 20 reads of the reader's step, 400 counts each) */
    {
      mdj_input_t in;
      mdj_input_idle(&in);
      in.jog = 400;
      pthread_mutex_lock(&a->dk.mx);
      for (int i = 0; i < 20; i++)
        app_rd_step(a, &in, t + 200000 + i * 1000, 1000);
      a->inp.rd.prev.jog = 0;
      pthread_mutex_unlock(&a->dk.mx);
    }
    lt_jog_sum = 0;
    MDJ_STORE(lt_jog_on, 1);
    /* (nw: the count as the load runs; 6k's message read it after the load: 6k's check L5) */
    for (int i = 0; i < 50; i++)
      lt_pass(a);
    uint32_t nw = mdj_rd_waiting(&a->inp.rd);
    int waiting = a->load.loading && nw >= 4, acted_in = 0;
    for (int i = a0; i < lt_nact; i++)
      acted_in += lt_acts[i].key == K_PLAY || lt_acts[i].key == K_HOT1;
    int done = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 5; i++)
      lt_pass(a);
    int pd = -1, hd = -1, order = 1;
    for (int i = a0; i < lt_nact; i++) {
      if (lt_acts[i].key == K_PLAY && lt_acts[i].down)
        pd = i;
      if (lt_acts[i].key == K_HOT1 && lt_acts[i].down)
        hd = i;
      if ((lt_acts[i].key == K_PLAY || lt_acts[i].key == K_HOT1) && (!lt_acts[i].deck || lt_acts[i].loading))
        order = 0;
    }
    CHECK(
        waiting && !acted_in,
        "PLAY and HOT CUE 1 pressed while the track loads: they wait in the reader's mailbox (%u events), not acted on during the load (%d)",
        nw, acted_in);
    CHECK(
        done && a->dk.deck && pd >= 0 && hd > pd && order && a->dk.deck->clk.playing && a->dk.deck->hot[0] != MDJ_NOCUE,
        "once it is there: acted on, in their order, on the new track — it plays, its hot cue A set (PLAY %d, HOT CUE 1 %d)",
        pd, hd);
    MDJ_STORE(lt_jog_on, 0);
    CHECK(
        a->dk.deck && a->dk.deck->hot[0] == a->dk.deck->cue && lt_jog_sum == 0 && bank_was == 1 && bank_new == 0 &&
            a->dk.hot_bank == 1 && lt_cnt(lt_log(), "hot cue bank: ") == 1,
        "the jog's 8,000 counts read during the load dropped (%d fed to the new track): hot cue A set at its cue point, where the load left it (A %u, the cue %u); its buttons: E to H for the old track, "
        "%s as the load begins, E to H by a tap of SHIFT during it, the one that is said (%d)",
        lt_jog_sum, a->dk.deck ? a->dk.deck->hot[0] : 0, a->dk.deck ? a->dk.deck->cue : 0,
        bank_new ? "still those" : "A to D", lt_cnt(lt_log(), "hot cue bank: "));
    a->dk.hot_bank = 0;
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.playing = 0;
    pthread_mutex_unlock(&a->dk.mx);
  }

  printf("[4] a newer load while one runs: the one under way stops, the newer one loads\n");
  {
    lt_mark();
    int p0 = lt_npt;
    MDJ_STORE(lt_bps, 1000000);
    lt_t0 = mdj_now_us();
    lt_push_load(a, longid);
    for (int i = 0; i < 100 && a->load.loading; i++)
      lt_pass(a);
    int was = a->load.loading, b0 = lt_nbegin;
    lt_push_load(a, 3);
    int done = lt_passes_until(a, lt_idle, 60000000);
    lt_t1 = mdj_now_us();
    MDJ_STORE(lt_bps, 0);
    char *lg = lt_log();
    CHECK(
        was && done && a->trk.have_track && a->trk.cur_track_id == 3 &&
            lt_cnt(lg, "\nloaded ") + (strncmp(lg, "loaded ", 7) == 0) == 1 &&
            strstr(lg, "another load asked for: the one under way stops, this one follows") &&
            strstr(lg, ": stopped (a newer load"),
        "the long track's load under way, track 3 asked for: the first stopped, track 3 loaded (one track loaded: %d)",
        lt_cnt(lg, "loaded /"));
    CHECK(lt_npt - p0 >= 100 && lt_gap(lt_pt, lt_npt, lt_t0, lt_t1) < 1000000,
          "the main loop never waited (%d passes, the longest gap %lld ms)", lt_npt - p0,
          (long long)(lt_gap(lt_pt, lt_npt, lt_t0, lt_t1) / 1000));
    const char *st = strstr(lg, ": stopped (a newer load");
    double ss = -1;
    if (st) {
      const char *l = st;
      while (l > lg && l[-1] != '\n')
        l--;
      sscanf(l, "load: %lf s on the loader thread", &ss);
    }
    CHECK(
        st && ss >= 0 && ss < 1.5,
        "the one under way stopped where it was, its frame index's scan told to stop (%.2f s after it began; the scan alone takes 3.8 s)",
        ss);
    CHECK(
        lt_nbegin - b0 == 1 && lt_held[b0],
        "track 3's load began from the stopped one with the reader held: no key read between the two acted at once on the empty deck "
        "(%d load(s) begun, the reader %s)",
        lt_nbegin - b0, lt_nbegin > b0 && lt_held[b0] ? "held" : "free to act");
  }

  printf("[5] the stick pulled during a load from it: that load stops; a load from the other player's stick goes on\n");
  {
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    for (int i = 0; i < 100 && a->load.loading; i++)
      lt_pass(a);
    int was = a->load.loading;
    app_stick_gone(a);
    int done = lt_passes_until(a, lt_idle, 60000000);
    char *lg = lt_log();
    CHECK(was && done && !a->trk.have_track && !a->dk.deck && strstr(lg, "the stick is out: the load from it stops") &&
              strstr(lg, ": stopped (a newer load, or the stick pulled)") && lt_nloaded(lg) == 0,
          "pulled 0.2 s into the load from it: the load stopped, no track");
    app_src(a, 1);
    lt_passes_until(a, lt_rlib, 20000000);
    lt_mark();
    lt_push_load(a, longid);
    for (int i = 0; i < 100 && a->load.loading; i++)
      lt_pass(a);
    was = a->load.loading;
    a->usb.stick_present = 1;
    app_stick_gone(a);
    done = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    lg = lt_log();
    CHECK(was && done && a->trk.have_track && a->trk.track_remote && a->trk.cur_track_id == longid &&
              strstr(lg, "loaded /@link/"),
          "pulled during a load from the other player's stick: that load went on, the track loaded");
    lt_relib(a, stick);
    app_src(a, 0);
  }

  printf(
      "[6] a load that fails (the row's file is not audio): no track, its toast; the keys that waited acted on no track\n");
  {
    mdj_track_t *t = (mdj_track_t *)lt_track(&a->nav.lib, 2);
    char keep[sizeof t->path];
    memcpy(keep, t->path, sizeof keep);
    snprintf(t->path, sizeof t->path, "/PIONEER/rekordbox/export.pdb");
    lt_mark();
    int a0 = lt_nact;
    lt_push_load(a, 2);
    int64_t k = mdj_now_us();
    lt_key(a, K_CUE, 1, k);
    lt_key(a, K_CUE, 0, k + 1000);
    int done = lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 5; i++)
      lt_pass(a);
    char *lg = lt_log();
    memcpy(t->path, keep, sizeof keep);
    int cue = 0;
    for (int i = a0; i < lt_nact; i++)
      cue += lt_acts[i].key == K_CUE && !lt_acts[i].deck && !lt_acts[i].loading;
    CHECK(
        done && !a->trk.have_track && !a->dk.deck && a->trk.cur_track_id == 0 &&
            strstr(lg, "toast: CANNOT LOAD THIS TRACK") && strstr(lg, ": not loaded") && cue == 2 &&
            mdj_rd_waiting(&a->inp.rd) == 0,
        "the load failed: no track, the toast, the line; CUE, pressed meanwhile, acted on after it (on no track: %d edges)",
        cue);
    char w[600];
    int ns = lt_msg_screens(a, w, sizeof w);
    CHECK(
        ns == 6 && !strcmp(a->ui.toast, "CANNOT LOAD THIS TRACK"),
        "and its message is seen, on the empty deck, the categories, a track list, the playlists, the info and a source without a library, over none of their rows: %d of 6 "
        "(release A63's fix round: until it the deck's screen alone drew one, and a failed load leaves no deck)%s",
        ns, w);
    snprintf(t->path, sizeof t->path, "/Contents/SYNTH/refused.m4a");
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    for (int i = 0; i < 100 && a->load.loading; i++)
      lt_pass(a);
    int was = a->load.loading;
    lt_push_load(a, 2);
    done = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    memcpy(t->path, keep, sizeof keep);
    pthread_mutex_lock(&a->dk.mx);
    int fr = mdj_rd_may_act(&a->inp.rd);
    pthread_mutex_unlock(&a->dk.mx);
    CHECK(
        was && done && a->trk.have_track && a->trk.cur_track_id == longid && !a->load.loading &&
            strstr(lg, "toast: AAC NOT SUPPORTED") && !strstr(lg, ": stopped (a newer load") &&
            !strstr(lg, "another load asked for") && fr,
        "the long track's load under way, an AAC row asked for: refused at once (its toast), the load goes on, the long track in place, the reader free after it (release A63's fix round, its review's finding 5: "
        "before, the load was stopped first and the deck stayed empty)");
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    for (int i = 0; i < 100 && a->load.loading; i++)
      lt_pass(a);
    was = a->load.loading;
    lt_pick(a, 3);
    int q = a->load.ld_have_next;
    /* (what waits turned into one that is refused as it begins: a pick is judged before it waits, so nothing else
     * brings it there) */
    snprintf(a->load.ld_next.mp3, sizeof a->load.ld_next.mp3, "%s/Contents/SYNTH/refused.m4a", stick);
    done = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    pthread_mutex_lock(&a->dk.mx);
    fr = mdj_rd_may_act(&a->inp.rd);
    pthread_mutex_unlock(&a->dk.mx);
    CHECK(was && q && done && !a->trk.have_track && !a->load.loading && strstr(lg, "toast: AAC NOT SUPPORTED") &&
              strstr(lg, ": stopped (a newer load") && fr,
          "one that waited refused as it begins: no track, the reader free to act again");
  }

  printf("[7] CONTINUE's next track loads off the main loop and plays once it is there; TRACK SEARCH's likewise\n");
  {
    lt_push_load(a, longid - 1);
    lt_passes_until(a, lt_idle, 20000000);
    a->cfg.set.play_mode = 0;
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    int p0 = lt_npt;
    pthread_mutex_lock(&a->dk.mx);
    int ok = a->dk.deck != 0;
    if (a->dk.deck) {
      a->dk.deck->clk.playing = 1;
      a->dk.deck->clk.ended = 1;
    }
    pthread_mutex_unlock(&a->dk.mx);
    lt_pass(a);
    int started = a->load.loading;
    int done = lt_passes_until(a, lt_idle, 60000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    char *lg = lt_log();
    CHECK(
        ok && started && done && a->trk.cur_track_id == longid && a->dk.deck && a->dk.deck->clk.playing &&
            strstr(lg, "end of track (play mode CONTINUE): next is ") && lt_npt - p0 >= 100,
        "the track before the long one ended: CONTINUE's load of the long track ran off the main loop (%d passes) and the track plays",
        lt_npt - p0);
    pthread_mutex_lock(&a->dk.mx);
    a->trk.ts_mode = 0;
    uint32_t at = a->dk.deck ? a->dk.deck->cue : 0;
    if (a->dk.deck)
      a->dk.deck->clk.playing = 1;
    pthread_mutex_unlock(&a->dk.mx);
    (void)at;
    lt_mark();
    int64_t k = mdj_now_us();
    lt_key(a, K_TRACK_SEARCH_BACK, 1, k);
    lt_key(a, K_TRACK_SEARCH_BACK, 0, k + 1000);
    lt_pass(a);
    started = a->load.loading;
    done = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    CHECK(
        started && done && a->trk.cur_track_id == longid - 1 && a->dk.deck && a->dk.deck->clk.playing &&
            a->trk.ts_mode == 0 && strstr(lg, "track search: previous "),
        "TRACK SEARCH back on the playing long track (within 3 s of its start): the track before it loaded off the main loop, playing, its list kept");
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.playing = 0;
    pthread_mutex_unlock(&a->dk.mx);
  }

  printf(
      "[8] BACK held (DECISIONS Q284): 1 s the deck screen from anywhere in the browser, by its reads' own times; 0.5 s one level up\n");
  {
    /* (a playlist open) */
    a->ui.screen = SCREEN_BROWSE;
    app_browse_reset(a, 0);
    app_br_enter(a, 1);
    a->nav.br.sel = 0;
    int o = app_browse_open(a);
    int m0 = a->nav.br.mode, pl = (int)a->nav.br.playlist_id;
    /* (its press and release taken in one pass: as after a stall) */
    int64_t t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    lt_key(a, K_BACK, 0, t + 1500000);
    app_input_drain(a);
    int s1 = a->ui.screen, m1 = a->nav.br.mode, p1 = (int)a->nav.br.playlist_id;
    /* BACK on the deck screen */
    t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    app_input_drain(a);
    int s2 = a->ui.screen, m2 = a->nav.br.mode;
    lt_key(a, K_BACK, 0, t + 100000);
    app_input_drain(a);
    CHECK(
        o && m0 == 2 && s1 == SCREEN_DECK && m1 == 2 && p1 == pl && s2 == SCREEN_BROWSE && m2 == 2,
        "BACK held 1.5 s on a playlist's tracks, its press and release in one pass: the deck screen, the browser kept there (6i: one level up); BACK on the deck screen: back to that playlist");
    t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    lt_key(a, K_BACK, 0, t + 500000);
    app_input_drain(a);
    int s3 = a->ui.screen, m3 = a->nav.br.mode;
    CHECK(s3 == SCREEN_BROWSE && m3 == 1, "BACK held 0.5 s: one level up, to the playlists (a short press)");
    t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    app_input_drain(a);
    pthread_mutex_lock(&a->dk.mx);
    a->inp.rd.t_last = t + 1100000;
    pthread_mutex_unlock(&a->dk.mx);
    app_input_drain(a);
    int s4 = a->ui.screen;
    lt_key(a, K_BACK, 0, t + 1300000);
    app_input_drain(a);
    int s5 = a->ui.screen, m5 = a->nav.br.mode;
    CHECK(
        s4 == SCREEN_DECK && s5 == SCREEN_DECK && m5 == 1,
        "BACK held on, read 1.1 s down: the deck screen while it is still down, its release then nothing more, the browser kept on the playlists");
    /* (a load under way, the browser on a playlist) */
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    app_browse_reset(a, 0);
    app_br_enter(a, 1);
    a->nav.br.sel = 0;
    app_browse_open(a);
    a->ui.screen = SCREEN_BROWSE;
    t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    lt_key(a, K_PLAY, 1, t + 50000);
    lt_key(a, K_PLAY, 0, t + 60000);
    lt_key(a, K_BACK, 0, t + 100000);
    pthread_mutex_lock(&a->dk.mx);
    a->inp.rd.t_last = t + 1200000;
    pthread_mutex_unlock(&a->dk.mx);
    lt_pass(a);
    int s6 = a->ui.screen, m6 = a->nav.br.mode, w6 = a->load.loading && mdj_rd_waiting(&a->inp.rd) == 2;
    int done = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    lt_pass(a);
    CHECK(
        w6 && s6 == SCREEN_BROWSE && m6 == 1 && done && a->ui.screen == SCREEN_BROWSE && a->nav.br.mode == 1 &&
            a->dk.deck && a->dk.deck->clk.playing,
        "during a load: BACK pressed on a playlist, PLAY, BACK let go 0.1 s later, the reads 1.2 s on: BACK, a short press by its own times, acted on during the load past PLAY, "
        "one level up, no hold taken (since release A63's first step, 6k's check L4: in 6k both waited behind PLAY until the track was there); PLAY waited, and plays the track once it is there");
  }

  printf(
      "[9] (release A63's first step; 6k's independent check M1) AUTO CUE off: a track picked while another loads takes the deck as it was before the first pick: a playing or a paused deck stays paused (DECISIONS Q253), an empty one plays at once\n");
  {
    a->cfg.set.auto_cue = 0;
    uint32_t z[3] = {3, 4, 5};
    int ok[3], pl[3], said[3];
    for (int c = 0; c < 3; c++) {
      /* (playing; paused off its cue point) */
      pthread_mutex_lock(&a->dk.mx);
      if (a->dk.deck) {
        if (c == 0)
          a->dk.deck->clk.playing = 1;
        else {
          a->dk.deck->clk.playing = 0;
          mdj_stut_here(a->dk.deck);
        }
      }
      pthread_mutex_unlock(&a->dk.mx);
      /* (empty) */
      if (c == 2) {
        a->trk.cue_write = 0;
        app_unload(a);
      }
      int had = c == 2 ? !a->trk.have_track : a->trk.have_track && a->dk.deck != 0;
      lt_mark();
      MDJ_STORE(lt_bps, 1000000);
      lt_push_load(a, longid);
      for (int i = 0; i < 100 && a->load.loading; i++)
        lt_pass(a);
      int w = a->load.loading;
      lt_push_load(a, z[c]);
      int d = lt_passes_until(a, lt_idle, 60000000);
      MDJ_STORE(lt_bps, 0);
      for (int i = 0; i < 3; i++)
        lt_pass(a);
      char *lg = lt_log();
      pthread_mutex_lock(&a->dk.mx);
      pl[c] = a->dk.deck && a->dk.deck->clk.playing;
      pthread_mutex_unlock(&a->dk.mx);
      ok[c] = had && w && d && a->trk.cur_track_id == z[c] && a->dk.deck != 0;
      said[c] = strstr(lg, "AUTO CUE off, the deck was empty: playing at once") != 0;
    }
    CHECK(
        ok[0] && !pl[0] && !said[0],
        "the deck playing; the long track picked, track 3 picked while it loads: track 3 in place, paused (6k: it played by itself, \"the deck was empty: playing at once\")");
    CHECK(ok[1] && !pl[1] && !said[1],
          "the deck paused off its cue point; the long track picked, track 4 while it loads: track 4 in place, paused");
    CHECK(
        ok[2] && pl[2] && said[2],
        "the deck empty; the long track picked, track 5 while it loads: track 5 plays at once, as a pick onto an empty deck does with AUTO CUE off");
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.playing = 0;
    pthread_mutex_unlock(&a->dk.mx);
    a->cfg.set.auto_cue = 1;
  }

  printf(
      "[10] (release A63's first step; 6k's check L1) the load's line counts the main loop held as the load begins, the old track's unload in it (here its decoder joined 0.3 s late, as a decoder in a LINK read waits out its deadline)\n");
  {
    lt_push_load(a, 2);
    lt_passes_until(a, lt_idle, 20000000);
    int had = a->trk.have_track && MDJ_LOAD(a->dec.dec_run);
    lt_mark();
    MDJ_STORE(lt_join_us, 300000);
    int64_t t0 = mdj_now_us();
    lt_push_load(a, 3);
    int64_t t1 = mdj_now_us();
    MDJ_STORE(lt_join_us, 0);
    int d = lt_passes_until(a, lt_idle, 20000000);
    char *lg = lt_log();
    const char *l = strstr(lg, " s on the loader thread");
    double tot = -1, lon = -1, h0 = -1, un = -1, h1 = -1;
    unsigned np = 0;
    if (l) {
      while (l > lg && l[-1] != '\n')
        l--;
      sscanf(
          l,
          "load: %lf s on the loader thread, the source opened in %*f s (its frame index); the main loop went on meanwhile, %u passes, the longest %lf ms; held %lf ms as it began (the old track's unload %lf ms) and %lf ms as it ended",
          &tot, &np, &lon, &h0, &un, &h1);
    }
    CHECK(
        had && d && a->trk.cur_track_id == 3 && t1 - t0 >= 300000 && h0 >= 300 && un >= 300 && un <= h0 && lon >= h0 &&
            h1 >= 0 && tot * 1000 + 5 >= h0, /* (the total to 10 ms) */
        "track 2 in place, track 3 picked: the line says the main loop held %.1f ms as the load began, the old track's unload %.1f ms of it, %.1f ms as it ended, the longest stretch %.1f ms, the load %.2f s from the pick "
        "(6k: its line began after the unload, its longest 2 ms)",
        h0, un, h1, lon, tot);
  }

  printf(
      "[11] (release A63's first step; 6k's check L2) a WAV over LINK with a track in place: its sample rate read on the loader thread, the main loop going on and the track playing on; refused above the player's rate with the track kept; a pick meanwhile takes its place\n");
  {
    char w1[700], w2[700];
    snprintf(w1, sizeof w1, "%s/Contents/SYNTH/a63_44k.wav", stick);
    snprintf(w2, sizeof w2, "%s/Contents/SYNTH/a63_384k.wav", stick);
    int wk = lt_wav(w1, 44100, 44100, 0) == 0 && lt_wav(w2, 384000, 65536, 0) == 0;
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.playing = 1;
    pthread_mutex_unlock(&a->dk.mx);
    for (int i = 0; i < 20; i++)
      lt_pass(a);
    lt_mark();
    int p0 = lt_npt;
    MDJ_STORE(lt_bps, 131072);
    int64_t t0 = mdj_now_us();
    int r1 = app_load_files(a, "/@link/Contents/SYNTH/a63_384k.wav", 0, 0, 0);
    int chk = a->load.ld_chk;
    int64_t t1 = mdj_now_us();
    int during = 1;
    while (a->load.ld_chk && mdj_now_us() - t0 < 10000000) {
      lt_pass(a);
      pthread_mutex_lock(&a->dk.mx);
      during &= a->dk.deck && a->dk.deck->clk.playing;
      pthread_mutex_unlock(&a->dk.mx);
    }
    int64_t t2 = mdj_now_us();
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    MDJ_STORE(lt_bps, 0);
    char *lg = lt_log();
    int np = lt_npt - p0;
    int64_t pg = lt_gap(lt_pt, lt_npt, t1, t2);
    pthread_mutex_lock(&a->dk.mx);
    int kept = a->dk.deck && a->dk.deck->clk.playing && a->trk.cur_track_id == 3 && !a->load.loading;
    pthread_mutex_unlock(&a->dk.mx);
    CHECK(
        wk && r1 == 0 && chk && t1 - t0 < 100000 && t2 - t1 >= 300000 && np >= 50 && pg < 100000 && during && kept &&
            strstr(lg, "its sample rate read off the main loop first") &&
            strstr(lg, "toast: SAMPLE RATE NOT SUPPORTED") && !strstr(lg, "loaded /@link/"),
        "a 384 kHz WAV of the other stick asked for with track 3 playing: its rate read on the loader thread for %lld ms, the main loop on meanwhile (%d passes, the longest gap %lld ms; 6k read it on the main loop), track 3 playing all through it; refused, track 3 kept, playing (Addendum 54's rule)",
        (long long)((t2 - t1) / 1000), np, (long long)(pg / 1000));
    a->cfg.set.play_mode = 0;
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    int r4 = app_load_files(a, "/@link/Contents/SYNTH/a63_384k.wav", 0, 0, 0);
    int chk4 = a->load.ld_chk;
    /* (the track in place at its end while the rate is read) */
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck) {
      a->dk.deck->clk.playing = 1;
      a->dk.deck->clk.ended = 1;
    }
    pthread_mutex_unlock(&a->dk.mx);
    /* (its end said only after the refusal: the log's order, below) */
    while (a->load.ld_chk && mdj_now_us() - t0 < 30000000)
      lt_pass(a);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 5; i++)
      lt_pass(a);
    int dc = lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    const char *rf = strstr(lg, "toast: SAMPLE RATE NOT SUPPORTED"),
               *ct = strstr(lg, "end of track (play mode CONTINUE): next is ");
    pthread_mutex_lock(&a->dk.mx);
    int cp = a->dk.deck && a->dk.deck->clk.playing && a->trk.cur_track_id != 3;
    pthread_mutex_unlock(&a->dk.mx);
    CHECK(
        r4 == 0 && chk4 && rf && ct && ct > rf && dc && cp,
        "the 384 kHz WAV asked for again, track 3 reaching its end while the rate is read: its end waits for the read (CONTINUE's own load would have taken "
        "the pick's place as the newer one); refused, then CONTINUE loads the next track, playing");
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    int r2 = app_load_files(a, "/@link/Contents/SYNTH/a63_44k.wav", 0, 0, 0);
    int chk2 = a->load.ld_chk;
    lt_passes_until(a, lt_nochk, 10000000);
    MDJ_STORE(lt_bps, 0);
    int d2 = lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    CHECK(r2 == 0 && chk2 && d2 && a->trk.have_track && a->trk.track_remote && strstr(a->dec.mp3_path, "a63_44k.wav") &&
              strstr(lg, "loaded /@link/Contents/SYNTH/a63_44k.wav"),
          "a 44.1 kHz WAV of the other stick: its rate read off the main loop, then loaded");
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    int r3 = app_load_files(a, "/@link/Contents/SYNTH/a63_384k.wav", 0, 0, 0);
    int chk3 = a->load.ld_chk;
    lt_push_load(a, 6);
    lt_passes_until(a, lt_nochk, 10000000);
    MDJ_STORE(lt_bps, 0);
    int d3 = lt_passes_until(a, lt_idle, 20000000);
    lg = lt_log();
    CHECK(
        r3 == 0 && chk3 && d3 && a->trk.cur_track_id == 6 && !a->trk.track_remote &&
            strstr(lg, "not loaded: another load asked for before it began") &&
            !strstr(lg, "SAMPLE RATE NOT SUPPORTED"),
        "the 384 kHz WAV asked for again, track 6 picked while its rate is read: track 6 takes its place, the WAV neither refused nor loaded");
  }

  printf(
      "[12] (release A63's first step; 6k's check L3) the other player's file service gone mid-load: no track cut short, and a clear toast\n");
  {
    app_src(a, 1);
    int got = lt_passes_until(a, lt_rlib, 20000000);
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    int64_t t0 = mdj_now_us();
    while (a->load.loading && mdj_now_us() - t0 < 700000)
      lt_pass(a);
    int w = a->load.loading;
    mdj_link_close(&srv);
    int64_t tc = mdj_now_us();
    int d = lt_passes_until(a, lt_idle, 20000000);
    int64_t te = mdj_now_us();
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    char *lg = lt_log();
    CHECK(
        got && w && d && !a->trk.have_track && !a->dk.deck && strstr(lg, "toast: LINK: READ FAILED, NOT LOADED") &&
            strstr(lg, ": not loaded") && !strstr(lg, "loaded /@link/") && te - tc < 6000000,
        "the long track loading from the other stick, its file service gone 0.7 s into it (the frame index's scan): no track (6k: 29 s of 120 loaded, its analysis gone, no word), the toast LINK: READ FAILED, NOT LOADED, %lld ms after",
        (long long)((te - tc) / 1000));
    {
      char w[600];
      int ns = lt_msg_screens(a, w, sizeof w);
      CHECK(ns == 6 && !strcmp(a->ui.toast, "LINK: READ FAILED, NOT LOADED"),
            "and the DJ sees why, on every screen: %d of 6 (release A63's fix round, its review's finding 4)%s", ns, w);
    }
    int sv = lt_serve(&srv, stick);
    for (int i = 0; i < 20; i++)
      lt_pass(a);
    /* (its frame index alone: no analysis, no AUTO CUE scan to read it after) */
    a->cfg.set.auto_cue = 0;
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    int rf = app_load_files(a, "/@link/Contents/SYNTH/synth12.mp3", 0, 0, 0);
    t0 = mdj_now_us();
    while (a->load.loading && mdj_now_us() - t0 < 700000)
      lt_pass(a);
    int wf = a->load.loading;
    mdj_link_close(&srv);
    int df = lt_passes_until(a, lt_idle, 20000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    a->cfg.set.auto_cue = 1;
    CHECK(
        rf == 0 && wf && df && !a->trk.have_track &&
            strstr(
                lg,
                "load: cannot open /@link/Contents/SYNTH/synth12.mp3 (the other player's stick could not be read)") &&
            strstr(lg, "toast: LINK: READ FAILED, NOT LOADED"),
        "the same with AUTO CUE off and no analysis, the frame index alone reading it: its scan's failed read fails the open (6k: a track cut short, as at the file's end)");
    sv = lt_serve(&srv, stick);
    for (int i = 0; i < 20; i++)
      lt_pass(a);
    char lp[700];
    snprintf(lp, sizeof lp, "%s/Contents/SYNTH/synth12.mp3", stick);
    lt_mark();
    MDJ_STORE(lt_read_bytes, 0);
    MDJ_STORE(lt_fail_after, 1000000);
    int rl = app_load_files(a, lp, 0, 0, 0);
    int dl = lt_passes_until(a, lt_idle, 20000000);
    MDJ_STORE(lt_fail_after, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    lg = lt_log();
    CHECK(
        rl == 0 && dl && !a->trk.have_track && strstr(lg, "(a read of it failed)") &&
            strstr(lg, "toast: CANNOT LOAD THIS TRACK"),
        "the long track of the own stick, its reads failing 1 MB into it (a stick going bad, pulled): no track, the line says a read failed (6k: a track cut short)");
    snprintf(lt_watch, sizeof lt_watch, ".EXT");
    MDJ_STORE(lt_nwatch, 0);
    __atomic_store_n(&lt_watch_on, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&lt_kill_dat, 1, __ATOMIC_RELEASE);
    lt_mark();
    lt_push_load(a, 3);
    int d2 = lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    __atomic_store_n(&lt_watch_on, 0, __ATOMIC_RELEASE);
    lg = lt_log();
    int ne = MDJ_LOAD(lt_nwatch), killed = !__atomic_load_n(&lt_kill_dat, __ATOMIC_ACQUIRE);
    lt_watch[0] = 0;
    CHECK(
        sv == 0 && d2 && killed && !a->trk.have_track && ne == 0 &&
            strstr(lg, "toast: LINK: READ FAILED, NOT LOADED") && strstr(lg, "could not be read"),
        "track 3 loading from the other stick, its file service gone as the job opens its DAT (after its frame index): no track, the toast, no file of it opened after (%d; 6k: the EXT, the .2EX and the phrases' EXT each tried, the track loaded without its analysis)",
        ne);
    sv = lt_serve(&srv, stick);
    for (int i = 0; i < 20; i++)
      lt_pass(a);
    {
      mdj_track_t *r3 = (mdj_track_t *)lt_track(&a->lnk.rlib, 3);

      static const struct {
        const char *sfx;
        int n, bad;
        const char *what;
      } K[5] = {{".EXT", 1, 0, "its EXT"},
                {".2EX", 1, 0, "its .2EX"},
                {".jpg", 1, 0, "its cover"},
                {".EXT", 2, 0, "its phrases"},
                {".DAT", 1, 1, "its DAT's bytes (the file opened, then broken off)"}};

      /* (track 3 given a cover: the synthetic export has none) */
      mdj_lib_t *Lr = &a->lnk.rlib;
      free(Lr->art);
      Lr->art = calloc(1, sizeof *Lr->art);
      Lr->nart_rows = Lr->cap_art_rows = Lr->art ? 1 : 0;
      if (Lr->art && r3) {
        Lr->art[0].id = 951;
        snprintf(Lr->art[0].path, sizeof Lr->art[0].path, "/PIONEER/Artwork/00001/a951.jpg");
        r3->artwork_id = 951;
      }
      int nok = 0;
      char bad[400];
      size_t bl = 0;
      bad[0] = 0;
      for (int k = 0; k < 5 && r3; k++) {
        snprintf(lt_kill_sfx, sizeof lt_kill_sfx, "%s", K[k].sfx);
        MDJ_STORE(lt_kill_bad, K[k].bad);
        MDJ_STORE(lt_killed, 0);
        MDJ_STORE(lt_kill_after, 0);
        __atomic_store_n(&lt_kill_n, K[k].n, __ATOMIC_RELEASE);
        /* (the phrases are the last file: with AUTO CUE on its scan of the audio would fail the load after them,
         * whatever became of them) */
        a->cfg.set.auto_cue = k != 3;
        lt_mark();
        lt_push_load(a, 3);
        int d5 = lt_passes_until(a, lt_idle, 30000000);
        lg = lt_log();
        a->cfg.set.auto_cue = 1;
        /* (a cover has two names: its second is tried) */
        int hit = __atomic_load_n(&lt_killed, __ATOMIC_ACQUIRE),
            g = d5 && hit && !a->trk.have_track && strstr(lg, "toast: LINK: READ FAILED, NOT LOADED") &&
                strstr(lg, "could not be read") && !strstr(lg, "loaded /@link/") && MDJ_LOAD(lt_kill_after) <= (k == 2);
        nok += g;
        if (!g && bl < sizeof bad)
          bl +=
              (size_t)snprintf(bad + bl, sizeof bad - bl, "; at %s: reached %d, a track %d, %d file(s) asked for after",
                               K[k].what, hit, a->trk.have_track, MDJ_LOAD(lt_kill_after));
        __atomic_store_n(&lt_kill_n, 0, __ATOMIC_RELEASE);
        MDJ_STORE(lt_killed, 0);
        MDJ_STORE(lt_srv_bad, 0);
        if (!K[k].bad)
          sv = lt_serve(&srv, stick);
        for (int i = 0; i < 20; i++)
          lt_pass(a);
      }
      CHECK(
          nok == 5,
          "the same as the job opens track 3's EXT, its .2EX, its cover and its phrases, and with its DAT opened and broken off mid-read: each time no track, the toast, no later file asked for (%d of 5; the second review of A63, its L4: only the DAT's was held)%s",
          nok, bad);
      char lp3[300];
      snprintf(lp3, sizeof lp3, "/@link%s", r3 ? r3->path : "");
      lt_srv_ends = 0;
      MDJ_STORE(lt_srv_scan, 1);
      lt_mark();
      int r6 = app_load_files(a, lp3, 0, 0, 0), d6 = lt_passes_until(a, lt_idle, 30000000);
      MDJ_STORE(lt_srv_scan, 0);
      lg = lt_log();
      CHECK(r6 == 0 && d6 && !a->trk.have_track && strstr(lg, "could not be read (its audio): not loaded") &&
                strstr(lg, "toast: LINK: READ FAILED, NOT LOADED"),
            "its audio read once whole (the frame index), then no more, at AUTO CUE's scan: no track, the toast");
      lt_push_load(a, 6);
      lt_passes_until(a, lt_idle, 20000000);
    }
    app_src(a, 0);
    (void)sv;
  }

  printf(
      "[13] (release A63's first step; 6k's check L4) during a load a deck key waits for the new track, and the browser's and the sources' keys after it act at once: BROWSE turned and pushed, BACK, LINK, USB; BACK held 1 s the deck screen\n");
  {
    a->ui.screen = SCREEN_BROWSE;
    app_browse_reset(a, 0);
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    for (int i = 0; i < 30 && a->load.loading; i++)
      lt_pass(a);
    int w = a->load.loading, a0 = lt_nact;
    int64_t t = mdj_now_us();
    lt_key(a, K_PLAY, 1, t);
    lt_key(a, K_PLAY, 0, t + 10000);
    lt_pass(a);
    uint32_t pw = mdj_rd_waiting(&a->inp.rd);
    a->ui.screen = SCREEN_BROWSE;
    app_browse_reset(a, 0);
    lt_turn(a, 1);
    lt_pass(a);
    int s1 = a->nav.br.sel;
    t = mdj_now_us();
    lt_key(a, K_BROWSE_PUSH, 1, t);
    lt_key(a, K_BROWSE_PUSH, 0, t + 1000);
    lt_pass(a);
    int m1 = a->nav.br.mode;
    t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    lt_key(a, K_BACK, 0, t + 100000);
    lt_pass(a);
    int m2 = a->nav.br.mode, sel2 = a->nav.br.sel;
    t = mdj_now_us();
    lt_key(a, K_LINK, 1, t);
    lt_key(a, K_LINK, 0, t + 1000);
    lt_pass(a);
    int src1 = a->nav.browse_remote;
    t = mdj_now_us();
    lt_key(a, K_USB, 1, t);
    lt_key(a, K_USB, 0, t + 1000);
    lt_pass(a);
    int src2 = a->nav.browse_remote;
    t = mdj_now_us();
    lt_key(a, K_BACK, 1, t);
    lt_pass(a);
    pthread_mutex_lock(&a->dk.mx);
    a->inp.rd.t_last = t + 1100000;
    pthread_mutex_unlock(&a->dk.mx);
    lt_pass(a);
    int sh = a->ui.screen;
    lt_key(a, K_BACK, 0, t + 1200000);
    lt_pass(a);
    int still = a->load.loading, sh2 = a->ui.screen, acted_in = 0;
    for (int i = a0; i < lt_nact; i++)
      acted_in += lt_acts[i].key == K_PLAY;
    int d = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    pthread_mutex_lock(&a->dk.mx);
    int playing = a->dk.deck && a->dk.deck->clk.playing;
    pthread_mutex_unlock(&a->dk.mx);
    CHECK(
        w && pw == 2 && s1 == 1 && m1 == 1 && m2 == MDJ_BR_TOP && sel2 == 1 && src1 == 1 && src2 == 0 && still &&
            !acted_in,
        "PLAY pressed during a load waits (%u events); after it, during the load, a turn of BROWSE, its push, BACK, LINK and USB acted on at once: the top's second row, the playlists, back to the top on PLAYLIST, "
        "the other stick, the own (6k: every one of them waited behind PLAY until the track was there)",
        pw);
    CHECK(
        sh == SCREEN_DECK && sh2 == SCREEN_DECK && still,
        "BACK held 1.1 s during the load with PLAY waiting: the deck screen while it is down, its release nothing more (6k: no hold while a key waited)");
    CHECK(d && playing, "once the track is there, PLAY acts on it: it plays");
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.playing = 0;
    pthread_mutex_unlock(&a->dk.mx);
  }

  printf(
      "[14] (release A63's first step; 6k's check L5) what its mutants left unpinned: the loading track's source lit and the LOADING screen during a load; a waiting load from the stick dropped at a pull; "
      "a finished job thrown away when a newer load or a pull came after its last look; the job's stops in AUTO CUE's scan and between its files\n");
  {
    a->trk.cue_write = 0;
    app_unload(a);
    app_src(a, 1);
    int got = lt_passes_until(a, lt_rlib, 20000000);
    const mdj_track_t *lr = got ? lt_track(&a->lnk.rlib, longid) : 0;
    /* (from the other stick; USB shown, no track) */
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    int r = lr ? app_load_track(a, lr, 1) : -9;
    app_src(a, 0);
    a->ui.screen = SCREEN_DECK;
    for (int i = 0; i < 150 && a->load.loading; i++)
      lt_pass(a);
    int w = a->load.loading, link = lt_led(a, LED_LINK), usb = lt_led(a, LED_USB),
        lp = lt_pix(a, mdj_rgb565(255, 200, 60));
    CHECK(
        got && r == 0 && w && link && usb,
        "a track loading from the other stick, USB shown, no track in place: LINK lit (the loading track's source), USB lit (the source shown) (the check's M1_ledload: LINK dark)");
    CHECK(w && lp > 100,
          "the deck screen shows LOADING while it loads (%d pixels of its colour; the check's M2_noloadscreen: none)",
          lp);
    const mdj_track_t *t3 = lt_track(&a->nav.lib, 3);
    int r2 = t3 ? app_load_track(a, t3, 0) : -9;
    int q = a->load.ld_have_next;
    app_stick_gone(a);
    int dropped = !a->load.ld_have_next;
    int d = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    char *lg = lt_log();
    CHECK(
        r2 == 0 && q && dropped && d && !a->trk.have_track && lt_nloaded(lg) == 0 &&
            !strstr(lg, "the newer load begins"),
        "track 3 of the own stick picked while it loads (it waits, the one under way told to stop), the stick then pulled: track 3 dropped, no track (the check's M3_keepnext: track 3 loaded from a stick gone)");
    lt_relib(a, stick);
    a->ui.screen = SCREEN_BROWSE;
    lt_mark();
    MDJ_STORE(lt_end_at, 0);
    MDJ_STORE(lt_end_go, 0);
    __atomic_store_n(&lt_end_arm, 1, __ATOMIC_RELEASE);
    lt_push_load(a, 2);
    int64_t t0 = mdj_now_us();
    while (!__atomic_load_n(&lt_end_at, __ATOMIC_ACQUIRE) && mdj_now_us() - t0 < 10000000)
      lt_pass(a);
    int at = __atomic_load_n(&lt_end_at, __ATOMIC_ACQUIRE);
    lt_push_load(a, 4);
    __atomic_store_n(&lt_end_go, 1, __ATOMIC_RELEASE);
    d = lt_passes_until(a, lt_idle, 20000000);
    lg = lt_log();
    CHECK(
        at && d && a->trk.cur_track_id == 4 && lt_nloaded(lg) == 1 && strstr(lg, ": stopped (a newer load"),
        "track 2's job held past its last look at its stop, track 4 picked then: track 2 thrown away when it is done (its line: stopped), track 4 loaded, one track loaded (the check's M6_nodiscard: both)");
    lt_mark();
    MDJ_STORE(lt_end_at, 0);
    MDJ_STORE(lt_end_go, 0);
    __atomic_store_n(&lt_end_arm, 1, __ATOMIC_RELEASE);
    lt_push_load(a, 5);
    t0 = mdj_now_us();
    while (!__atomic_load_n(&lt_end_at, __ATOMIC_ACQUIRE) && mdj_now_us() - t0 < 10000000)
      lt_pass(a);
    at = __atomic_load_n(&lt_end_at, __ATOMIC_ACQUIRE);
    app_stick_gone(a);
    __atomic_store_n(&lt_end_go, 1, __ATOMIC_RELEASE);
    d = lt_passes_until(a, lt_idle, 20000000);
    lg = lt_log();
    CHECK(
        at && d && !a->trk.have_track && lt_nloaded(lg) == 0,
        "track 5's job held past its last look, the stick pulled then: thrown away, no track (M6_nodiscard: track 5 from a stick gone)");
    lt_relib(a, stick);
    char sw[700];
    snprintf(sw, sizeof sw, "%s/Contents/SYNTH/a63_silent.wav", stick);
    int wk = lt_wav(sw, 44100, 44100 * 25, 44100 * 24) == 0;
    lt_mark();
    MDJ_STORE(lt_bps, 2000000);
    int r5 = app_load_files(a, sw, 0, 0, 0);
    t0 = mdj_now_us();
    while (a->load.loading && mdj_now_us() - t0 < 600000)
      lt_pass(a);
    int w5 = a->load.loading;
    int b0 = lt_nbegin;
    int64_t tq = mdj_now_us();
    lt_push_load(a, 3);
    while (lt_nbegin == b0 && mdj_now_us() - tq < 10000000)
      lt_pass(a);
    int64_t tb = mdj_now_us();
    d = lt_passes_until(a, lt_idle, 20000000);
    MDJ_STORE(lt_bps, 0);
    lg = lt_log();
    CHECK(
        wk && r5 == 0 && w5 && d && a->trk.cur_track_id == 3 && tb - tq < 400000 &&
            strstr(lg, ": stopped (a newer load"),
        "a WAV whose first 24 s are silent loading, AUTO CUE's scan under way (its reads 2 MB/s: 20 s of audio 1.8 s), track 3 picked: the scan stopped, track 3's load began %lld ms after the pick (the check's M7_acnostop: at the scan's end)",
        (long long)((tb - tq) / 1000));
    const mdj_track_t *t2 = lt_track(&a->nav.lib, 2);
    char base[600];
    snprintf(base, sizeof base, "%s", t2 ? t2->anlz : "");
    char *dot = strrchr(base, '.');
    if (dot)
      *dot = 0;
    const char *at_[2] = {".DAT", ".2EX"};
    int n0[2] = {-1, -1}, n1[2] = {-1, -1}, held[2] = {0, 0}, dd[2] = {0, 0};
    for (int k = 0; k < 2; k++) {
      snprintf(lt_watch, sizeof lt_watch, "%s", base);
      snprintf(lt_hold_at, sizeof lt_hold_at, "%s", at_[k]);
      MDJ_STORE(lt_nwatch, 0);
      if (k == 1 && t2) {
        /* (track 2 given a cover, its file named after its analysis, so that the watch sees the job ask for it: the
         * synthetic export has none) */
        mdj_lib_t *Lb = &a->nav.lib;
        free(Lb->art);
        Lb->art = calloc(1, sizeof *Lb->art);
        Lb->nart_rows = Lb->cap_art_rows = Lb->art ? 1 : 0;
        if (Lb->art) {
          Lb->art[0].id = 950;
          snprintf(Lb->art[0].path, sizeof Lb->art[0].path, "%s.jpg", base);
          ((mdj_track_t *)t2)->artwork_id = 950;
        }
      }
      MDJ_STORE(lt_held_open, 0);
      MDJ_STORE(lt_hold_go, 0);
      __atomic_store_n(&lt_watch_on, 1, __ATOMIC_RELEASE);
      lt_push_load(a, 2);
      t0 = mdj_now_us();
      while (!__atomic_load_n(&lt_held_open, __ATOMIC_ACQUIRE) && mdj_now_us() - t0 < 10000000)
        lt_pass(a);
      held[k] = __atomic_load_n(&lt_held_open, __ATOMIC_ACQUIRE);
      n0[k] = MDJ_LOAD(lt_nwatch);
      lt_push_load(a, 3);
      __atomic_store_n(&lt_hold_go, 1, __ATOMIC_RELEASE);
      dd[k] = lt_passes_until(a, lt_idle, 20000000) && a->trk.cur_track_id == 3;
      n1[k] = MDJ_LOAD(lt_nwatch);
      __atomic_store_n(&lt_watch_on, 0, __ATOMIC_RELEASE);
      lt_hold_at[0] = 0;
      lt_watch[0] = 0;
    }
    CHECK(
        t2 && held[0] && dd[0] && n1[0] == n0[0],
        "track 2's job held as it opens its DAT, track 3 picked then: it stopped after the DAT, no file of it opened after (%d; since release A63's first step a look between its files)",
        n1[0] - n0[0]);
    CHECK(
        t2 && held[1] && dd[1] && n1[1] == n0[1],
        "track 2 (given a cover) held as it opens its .2EX, track 3 picked then: it stopped before its deck, no file of it opened after (%d; the check's M8_nojobstop: its cover asked for)",
        n1[1] - n0[1]);
    lt_relib(a, stick);
  }

  printf(
      "[15] (release A63's first step; 6k's check L8) LINK pressed during a load: the other stick's library fetched and shown while the load runs\n");
  {
    app_src(a, 0);
    if (a->lnk.have_rlib) {
      mdj_lib_free(&a->lnk.rlib);
      a->lnk.have_rlib = 0;
    }
    a->lnk.rlib_srt = 0xff;
    lt_mark();
    MDJ_STORE(lt_bps, 1000000);
    lt_push_load(a, longid);
    for (int i = 0; i < 30 && a->load.loading; i++)
      lt_pass(a);
    int w = a->load.loading;
    int64_t t = mdj_now_us();
    lt_key(a, K_LINK, 1, t);
    lt_key(a, K_LINK, 0, t + 1000);
    int64_t t0 = mdj_now_us();
    lt_pass(a);
    while (a->load.loading && (a->lnk.ljob.running || !a->lnk.have_rlib) && mdj_now_us() - t0 < 10000000)
      lt_pass(a);
    int shown = a->load.loading && a->nav.browse_remote && a->lnk.have_rlib && app_have_lib(a) && !a->lnk.ljob.running;
    char *lg = lt_log();
    int toast = strstr(lg, "toast: LINK: THE OTHER PLAYER'S STICK") != 0;
    int d = lt_passes_until(a, lt_idle, 60000000);
    MDJ_STORE(lt_bps, 0);
    CHECK(
        w && shown && toast && d,
        "the long track loading, LINK pressed: the other stick's library fetched and browsed, its toast said, while the load still ran (6k: shown only once the load was done, its toast gone)");
    app_src(a, 0);
  }

  printf(
      "[16] (release A63's fix round, its review's finding 2) a WAV over LINK with a track in place, as its rate is there: the reader held from then on, LOAD LOCK asked again, the track kept where the read got no answer\n");
  {
    lt_ap = a;
    char w1[700];
    snprintf(w1, sizeof w1, "%s/Contents/SYNTH/a63_44k.wav", stick);
    int wk = lt_wav(w1, 44100, 44100, 0) == 0;
    app_src(a, 1);
    int got = lt_passes_until(a, lt_rlib, 20000000);
    /* (its track 7 a WAV) */
    mdj_track_t *r7 = got ? (mdj_track_t *)lt_track(&a->lnk.rlib, 7) : 0;
    if (r7)
      snprintf(r7->path, sizeof r7->path, "/Contents/SYNTH/a63_44k.wav");
    a->cfg.set.auto_cue = 1;
    int ok = wk && r7 != 0;
    lt_push_load(a, 6);
    lt_passes_until(a, lt_idle, 20000000);
    int had = a->trk.cur_track_id == 6 && a->trk.track_remote && MDJ_LOAD(a->dec.dec_run);
    lt_join_n = lt_join_free = 0;
    lt_join_key = 1;
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    lt_push_load(a, 7);
    int chk = a->load.ld_chk;
    lt_passes_until(a, lt_nochk, 10000000);
    lt_join_key = 0;
    MDJ_STORE(lt_bps, 0);
    int d = lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    char *lg = lt_log();
    CHECK(
        ok && had && chk && d && lt_join_n == 1 && !lt_join_free && a->trk.cur_track_id == 7 &&
            strstr(lg, "a63_44k.wav: WAV") && lt_playing(a),
        "track 6 in place, the WAV picked, its rate read; PLAY pressed while track 6 is unloaded: the reader %s then, and PLAY plays the WAV once it is there (%d)",
        lt_join_free ? "FREE to act on the old track" : "held", lt_playing(a));
    lt_push_load(a, 6);
    lt_passes_until(a, lt_idle, 20000000);
    lt_join_n = lt_join_free = 0;
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    lt_push_load(a, 7);
    chk = a->load.ld_chk;
    lt_push_load(a, 5);
    lt_join_key = 1;
    lt_passes_until(a, lt_nochk, 10000000);
    lt_join_key = 0;
    MDJ_STORE(lt_bps, 0);
    d = lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    CHECK(
        ok && chk && d && lt_join_n == 1 && !lt_join_free && a->trk.cur_track_id == 5 && lt_playing(a),
        "the same with track 5 picked while the WAV's rate is read (it takes its place): the reader held as track 6 is unloaded, PLAY plays track 5");
    lt_push_load(a, 6);
    lt_passes_until(a, lt_idle, 20000000);
    lt_play(a, 0);
    a->cfg.set.load_lock = 1;
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    lt_push_load(a, 7);
    chk = a->load.ld_chk;
    lt_play(a, 1);
    lt_passes_until(a, lt_nochk, 10000000);
    MDJ_STORE(lt_bps, 0);
    int ld = a->load.loading;
    lt_passes_until(a, lt_idle, 20000000);
    lg = lt_log();
    CHECK(
        ok && chk && !ld && a->trk.cur_track_id == 6 && lt_playing(a) && strstr(lg, "toast: LOAD LOCK: PAUSE FIRST") &&
            strstr(lg, "not loaded: LOAD LOCK is on") && !strstr(lg, "loaded /@link/"),
        "LOAD LOCK on, the deck paused, the WAV picked, the deck started while its rate is read: track %u kept, playing (before: unloaded while it played)",
        a->trk.cur_track_id);
    lt_play(a, 0);
    lt_mark();
    MDJ_STORE(lt_bps, 131072);
    lt_push_load(a, 7);
    chk = a->load.ld_chk;
    lt_pick(a, 5);
    int w5 = a->load.ld_have_next && a->load.ld_next.id == 5;
    lt_play(a, 1);
    lt_passes_until(a, lt_nochk, 10000000);
    MDJ_STORE(lt_bps, 0);
    ld = a->load.loading;
    lt_passes_until(a, lt_idle, 20000000);
    lg = lt_log();
    CHECK(
        ok && chk && w5 && !ld && a->trk.cur_track_id == 6 && lt_playing(a) &&
            strstr(lg, "synth05.mp3: not loaded: LOAD LOCK is on") && !strstr(lg, "loaded /@link/"),
        "the same with track 5 picked while the WAV's rate is read, then the deck started: track 5 not loaded either, track %u kept, playing",
        a->trk.cur_track_id);
    a->cfg.set.play_mode = 0;
    a->trk.ts_mode = 0;
    lt_mark();
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      a->dk.deck->clk.ended = 1;
    pthread_mutex_unlock(&a->dk.mx);
    lt_pass(a);
    chk = a->load.ld_chk;
    int nx = a->ldr.ld.id == 7;
    lt_passes_until(a, lt_idle, 20000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    CHECK(
        ok && chk && nx && a->trk.cur_track_id == 7 && lt_playing(a),
        "and with LOAD LOCK on CONTINUE still loads the WAV after track 6 (the lock does not stop it, a deck at its end that says it plays): track %u, playing",
        a->trk.cur_track_id);
    a->cfg.set.play_mode = 1;
    a->cfg.set.load_lock = 0;
    lt_push_load(a, 6);
    lt_passes_until(a, lt_idle, 20000000);
    lt_play(a, 1);
    mdj_link_close(&srv);
    int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(LO);
    sa.sin_port = htons(P_FILES);
    int mute = bind(ls, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(ls, 16) == 0;
    lt_mark();
    lt_push_load(a, 7);
    chk = a->load.ld_chk;
    int64_t t0 = mdj_now_us();
    lt_passes_until(a, lt_nochk, 20000000);
    int64_t t1 = mdj_now_us();
    ld = a->load.loading;
    lt_passes_until(a, lt_idle, 20000000);
    lg = lt_log();
    int y0, y1, n = lt_msg(a, &y0, &y1);
    CHECK(
        ok && mute && chk && !ld && a->trk.cur_track_id == 6 && lt_playing(a) &&
            strstr(lg, "did not answer as its sample rate was read: not loaded, the track in place kept") &&
            !strcmp(a->ui.toast, "LINK: READ FAILED, NOT LOADED") && n > 100,
        "the other player's file service stuck (it takes the connection and never answers), the WAV picked: after %.1f s track %u is still there, playing, and the screen says why (%d pixels; before: unloaded, then the load failed too)",
        (t1 - t0) / 1e6, a->trk.cur_track_id, n);
    close(ls);
    lt_serve(&srv, stick);
    for (int i = 0; i < 20; i++)
      lt_pass(a);
  }

  printf(
      "[17] (release A63's fix round, its review's finding 5) a pick refused at once keeps the load under way, and one that waits; the message is seen on LOADING; a WAV over LINK is judged only once its rate is read\n");
  {
    char w2[700];
    snprintf(w2, sizeof w2, "%s/Contents/SYNTH/a63_384k.wav", stick);
    int ok = lt_wav(w2, 384000, 65536, 0) == 0;
    app_src(a, 0);
    lt_relib(a, stick);
    mdj_track_t *l2 = (mdj_track_t *)lt_track(&a->nav.lib, 2), *l4 = (mdj_track_t *)lt_track(&a->nav.lib, 4);
    ok &= l2 && l4;
    if (ok) {
      snprintf(l2->path, sizeof l2->path, "/Contents/SYNTH/a63_384k.wav");
      snprintf(l4->path, sizeof l4->path, "/Contents/SYNTH/refused.m4a");
    }
    lt_mark();
    MDJ_STORE(lt_bps, 400000);
    lt_push_load(a, longid);
    for (int i = 0; i < 30; i++)
      lt_pass(a);
    int w = a->load.loading;
    lt_push_load(a, 2);
    int y0, y1, n = lt_msg(a, &y0, &y1), on = a->load.loading && !a->load.ld_have_next,
                lp = lt_pix(a, mdj_rgb565(255, 200, 60));
    CHECK(
        ok && w && on && !strcmp(a->ui.toast, "SAMPLE RATE NOT SUPPORTED") && n > 100 && y0 >= 206 && y1 <= 221 &&
            lp > 100,
        "the long track loading, a 384 kHz WAV of the own stick picked: refused at once, the load goes on; LOADING on the screen (%d pixels) and the message under it (%d, rows %d-%d)",
        lp, n, y0, y1);
    /* (track 3 picked, a row on, picked: one pass, so what waits is seen before the load under way has stopped) */
    lt_push(a, 3);
    lt_turn(a, 1);
    int64_t tk = mdj_now_us();
    lt_key(a, K_BROWSE_PUSH, 1, tk);
    lt_key(a, K_BROWSE_PUSH, 0, tk + 1000);
    app_input_pass(a, -1, tk, &lt_last);
    int q = a->load.loading && a->load.ld_have_next && a->load.ld_next.id == 3,
        q2 = a->nav.br.sel >= 0 && mdj_browse_track(&a->nav.br, app_lib(a), a->nav.br.sel) == l4 &&
             !strcmp(a->ui.toast, "AAC NOT SUPPORTED");
    MDJ_STORE(lt_bps, 0);
    int d = lt_passes_until(a, lt_idle, 60000000);
    for (int i = 0; i < 3; i++)
      lt_pass(a);
    char *lg = lt_log();
    CHECK(ok && q && q2 && d && a->trk.cur_track_id == 3 && strstr(lg, "toast: AAC NOT SUPPORTED") &&
              lt_nloaded(lg) == 1,
          "track 3 picked (it waits), then the AAC row below it: refused, track 3 still waits and loads (%u)",
          a->trk.cur_track_id);
    app_src(a, 1);
    int got = lt_passes_until(a, lt_rlib, 20000000);
    mdj_track_t *r8 = got ? (mdj_track_t *)lt_track(&a->lnk.rlib, 8) : 0;
    if (r8)
      snprintf(r8->path, sizeof r8->path, "/Contents/SYNTH/a63_384k.wav");
    lt_mark();
    MDJ_STORE(lt_bps, 400000);
    lt_push_load(a, longid);
    for (int i = 0; i < 30; i++)
      lt_pass(a);
    w = a->load.loading;
    lt_pick(a, 8);
    int q3 = a->load.ld_have_next;
    MDJ_STORE(lt_bps, 0);
    d = lt_passes_until(a, lt_idle, 60000000);
    lg = lt_log();
    n = lt_msg(a, &y0, &y1);
    CHECK(
        r8 && w && q3 && d && !a->trk.have_track && strstr(lg, ": stopped (a newer load") &&
            !strcmp(a->ui.toast, "SAMPLE RATE NOT SUPPORTED") && n > 100,
        "over LINK the 384 kHz WAV picked while the long track loads: its rate is not known yet, so it takes the load's place; refused then, the deck empty and the screen saying why (%d pixels)",
        n);
    lt_relib(a, stick);
    app_src(a, 0);
  }

  printf(
      "[18] (release A63's fix round) settings that arrive while a track loads reach it: My Settings loaded meanwhile\n");
  {
    lt_push_load(a, 2);
    lt_passes_until(a, lt_idle, 20000000);
    mdj_settings_t *s = &a->cfg.set;
    s->quantize = 0;
    s->quantize_beat = 0;
    s->vinyl = 1;
    s->master_tempo = 0;
    s->autoloop_beats_i = 2;
    app_push_settings(a);
    MDJ_STORE(lt_bps, 400000);
    lt_push_load(a, longid);
    for (int i = 0; i < 30; i++)
      lt_pass(a);
    int w = a->load.loading;
    /* (what SHIFT+MENU, or a stick put in, does) */
    mdj_myset_clear(&a->cfg.myset);
    a->cfg.myset.quantize = 1;
    a->cfg.myset.quantize_beat = 2;
    a->cfg.myset.jog_mode = 0;
    a->cfg.myset.master_tempo = 1;
    a->cfg.myset.waveform_position = 2;
    app_apply_myset(a);
    w &= a->load.loading;
    MDJ_STORE(lt_bps, 0);
    int d = lt_passes_until(a, lt_idle, 60000000);
    mdj_deck_t *k = a->dk.deck;
    CHECK(
        w && d && k && k->quantize == 1 && k->quantize_beat == 2 && !k->vinyl && k->master_tempo &&
            a->trk.wave.pos_left == 1,
        "QUANTIZE on at half beats, the CDJ jog mode, MASTER TEMPO, the playhead left: all on the track that was loading "
        "(quantize %d/%d, vinyl %d, master tempo %d; before: as they were when the load began)",
        k ? k->quantize : -1, k ? k->quantize_beat : -1, k ? k->vinyl : -1, k ? k->master_tempo : -1);
    s->quantize = 0;
    s->vinyl = 1;
    s->master_tempo = 0;
    app_push_settings(a);
  }

  printf(
      "[19] (the second review of A63, its L4) a load's files keep coming from the player its track is on, whatever source is shown and whoever else is heard; a file asked for while a rate is read is refused; a turn of BROWSE on the deck screen opens the browser where it was\n");
  {
    int got = 1, seen[2] = {0, 0}, kept[2] = {1, 1}, dd[2], refused = 0, same = 0;
    for (int k = 0; k < 2; k++) {
      a->lnk.peer_ip = LO;
      app_src(a, 1);
      got &= lt_passes_until(a, lt_rlib, 20000000) && a->lnk.rlib_ip == LO;
      mdj_track_t *r7 = got ? (mdj_track_t *)lt_track(&a->lnk.rlib, 7) : 0;
      if (r7)
        snprintf(r7->path, sizeof r7->path, "/Contents/SYNTH/a63_44k.wav");
      MDJ_STORE(lt_bps, k ? 131072 : 1000000);
      lt_push_load(a, k ? 7 : longid);
      app_src(a, 0);
      a->ui.screen = SCREEN_DECK;
      /* (a third player, the one LINK would take now; the own stick shown) */
      mdj_link_peer_t *x = mdj_link_peer(&a->net.link, 0x7f000002u, 1);
      if (x) {
        x->serving = 1;
        x->seen_us = mdj_now_us();
        snprintf(x->name, sizeof x->name, "MDJ third");
      }
      a->lnk.peer_ip = 0x7f000002u;
      if (k) {
        char was[512];
        snprintf(was, sizeof was, "%s", a->ldr.ld.mp3);
        refused = a->load.ld_chk && app_load_files(a, "/@link/Contents/SYNTH/a63_384k.wav", 0, 0, 0) == -1;
        same = !strcmp(was, a->ldr.ld.mp3);
      }
      while (k ? a->load.ld_chk : a->load.loading) {
        if (x)
          x->seen_us = mdj_now_us();
        lt_pass(a);
        if (k ? a->load.ld_chk : a->load.loading) {
          seen[k]++;
          kept[k] &= mdj_link_client_ip == LO;
        }
      }
      dd[k] = lt_passes_until(a, lt_idle, 30000000);
    }
    MDJ_STORE(lt_bps, 0);
    int other = 0;
    for (int i = 0; i < 5; i++) {
      mdj_link_peer_t *x = mdj_link_peer(&a->net.link, 0x7f000002u, 1);
      if (x) {
        x->serving = 1;
        x->seen_us = mdj_now_us();
      }
      lt_pass(a);
      other = mdj_link_client_ip == 0x7f000002u;
    }
    CHECK(
        got && seen[0] > 50 && kept[0] && dd[0] && seen[1] > 20 && kept[1] && dd[1] && other,
        "a load from the other stick, then a WAV's rate read from it, the own stick shown and a third player heard meanwhile: the LINK client asks the track's player all through both (%d and %d passes), the third one only after them",
        seen[0], seen[1]);
    CHECK(refused && same,
          "a file asked for while that rate is read: refused, the request under the loader's thread untouched");
    {
      mdj_link_peer_t *x = mdj_link_peer(&a->net.link, 0x7f000002u, 0);
      if (x)
        x->seen_us = 0;
      a->lnk.peer_ip = LO;
    }
    for (int i = 0; i < 20; i++)
      lt_pass(a);
    app_browse_reset(a, 0);
    app_br_enter(a, 1);
    a->nav.br.sel = 0;
    int o = app_browse_open(a);
    uint32_t pl = a->nav.br.playlist_id;
    int s0 = a->nav.br.sel;
    a->ui.screen = SCREEN_DECK;
    lt_turn(a, 1);
    lt_pass(a);
    CHECK(o && a->ui.screen == SCREEN_BROWSE && a->nav.br.mode == 2 && a->nav.br.playlist_id == pl &&
              a->nav.br.sel == s0 + 1,
          "a playlist open, the deck screen, BROWSE turned: that playlist again, one row on");
  }

  printf(
      "[20] (release A63's fix round, its review's finding 1; the last: its thread never ended) a damaged WAV over LINK, a chunk of 4,294,967,288 bytes in it\n");
  {
    char w3[700];
    snprintf(w3, sizeof w3, "%s/Contents/SYNTH/a63_damaged.wav", stick);
    int ok = lt_wav(w3, 44100, 44100, 0) == 0;
    FILE *f = ok ? (fopen)(w3, "r+b") : 0;
    if (f) {
      uint8_t q[8] = {'L', 'I', 'S', 'T', 0xf8, 0xff, 0xff, 0xff};
      fseek(f, 36, SEEK_SET);
      ok = fwrite(q, 1, 8, f) == 8;
      fclose(f);
    }
    for (int k = 0; k < 2 && ok; k++) {
      if (k) {
        a->trk.cue_write = 0;
        app_unload(a);
      } else {
        lt_push_load(a, 2);
        lt_passes_until(a, lt_idle, 20000000);
      }
      lt_mark();
      int64_t t0 = mdj_now_us();
      int r = app_load_files(a, "/@link/Contents/SYNTH/a63_damaged.wav", 0, 0, 0),
          d = lt_passes_until(a, lt_idle, 8000000);
      int64_t t1 = mdj_now_us();
      char *lg = lt_log();
      int nl = strstr(lg, "toast: CANNOT LOAD THIS TRACK") != 0;
      if (d) {
        lt_push_load(a, 3);
        lt_passes_until(a, lt_idle, 20000000);
      }
      CHECK(
          r == 0 && d && nl && a->trk.cur_track_id == 3,
          "%s: its load ends after %lld ms (on the unit it never did, and no other pick loaded any more), said on the screen; track 3 picked then: loaded",
          k ? "with no track in place" : "with a track in place, its rate read first", (long long)((t1 - t0) / 1000));
      if (!d)
        break;
    }
  }

part21:
  lt_a64(a, stick, longid);
  lt_a64_lights(a, stick, longid);
  MDJ_STORE(lt_stop, 1);
  pthread_join(lt_th, 0);
  a->trk.cue_write = 0;
  app_unload(a);
  mdj_link_close(&srv);
  mdj_link_close(&a->net.link);
  if (a->lnk.ljob.thread)
    pthread_join(a->lnk.ljob.th, 0);
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a->ui.fb.map);
  free(a->ui.fb.ram);
  free(a);
  printf("(the decoder's stand-in started %d time(s))\n", lt_dec_started);
  return verdict();
}
#endif
