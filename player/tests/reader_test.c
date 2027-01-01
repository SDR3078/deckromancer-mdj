/* reader_test — the 1 ms reader (src/dj/mdj_reader.h; FINDINGS Addendum 78 §1; DECISIONS Q113, Q145). No hardware: the
 * driver's own ways of reporting are modelled from its decompiled code (work/ghidra_out, outside the tree), as the DJ
 * review's skeptic read them.
 *   [1] the mailbox keeps the order: a key read while another waits for the main loop waits behind it, deck-only or not
 *       (10,000 random edges, random passes of the main loop: every action in the order read); mdj_rd_open is what
 *       keeps it (a reader that acted at once on every deck-only key would not)
 *   [2] no key is lost: every edge posted is taken; a full mailbox (MDJ_RD_NEV) counts what it could not take, and
 *       stays consistent
 *   [3] the BROWSE knob's turns: summed into the turn still waiting while SHIFT is the same, never across a key or a
 *       SHIFT change
 *   [4] the jog's feed: every count read reaches the model, summed, whatever the main loop does (random closed
 *       stretches); fed every MDJ_RD_FEED_US of reads (4 reads of 1 ms) and at once when the touch line changes;
 *       nothing fed while a key waits; and since test player 6b the nudge's (mdj_rd_nudge): every read's count and time
 *       while open, summed while closed, none of either lost
 *   [5] the nudge (test player 6b, mdj_nudge.h): a push of the platter's side at 120, 180 and 270 degrees a second, its
 *       count sampled every 6 ms as the driver does, through the deck: fed by the reader (every read, mdj_rd_nudge) the
 *       nudge's mean is the main loop's (passes of 2.6 ms, a 12 ms frame pass every 34.5 ms: the first unit's mean
 *       pass, FINDINGS Addendum 78 §1) within 3 %, and fed at every 1 ms read the same within 1 %: it measures the
 *       speed from when the counts come, so it does not grow with the calls (the old one added speed/8 a call: the DJ
 *       review's PLATTER-9); the scratch's tracking of a baby scratch printed for the three feeds
 *   [6] when the jog's counts arrive: with the sensor every 6 ms, one 1 ms read in six carries a count, and the
 *       reader's intervals between counts average 6 ms; a pause is not an interval
 *   [7] the touch line through the driver's keyboard_read_touchwheel: a touch is seen three reads after it (3-4 ms at 1
 *       kHz); a glitch one read catches comes out as a pulse of exactly three reads, which the reader counts; the false
 *       grabs a glitch gives at 1 kHz and at the main loop's old passes, measured and printed (no debounce: FINDINGS
 *       Addendum 78 §1)
 *   [8] the BROWSE knob's reversal filter at the reader's cadence (rotary_test's knob, read every 1 ms, a read now and
 *       then held up by the audio thread's render): a turn never moves the list back, keeps most of its counts; single
 *       clicks and a turn round are exact
 *   [9] the LED record the reader writes is the one mdj_out_write writes, byte for byte, the stick's mux field in each
 *       (never 0)
 *  [10] the thread (mdj_rd_loop on a stand-in device): every read and every LED record on the reader's own thread,
 *       never the caller's; the state the main side posts written once, then its changes; a record the driver refuses
 *       tried again after MDJ_RD_LED_RETRY_US, not at every read; stop ends the loop; about one read a millisecond
 *       (checked but with --no-timing); no read and no LED record while the reader holds the deck lock (its owner
 *       tracked: such a loop fails here, it does not deadlock)
 *  [11] the guard (DECISIONS Q157; FINDINGS Addendum 78 §11): the reader never waits for the deck lock. Another thread
 *       holding it 60 ms, each hold begun right after a step (test player 6d, FINDINGS Addendum 81 §6; 6a's holds began
 *       anywhere, and one that began between the reader's read and its step found a record in hand, its periods kept,
 *       not skipped: the check failed ~2 % of runs; since 6g's fix round, its independent check's L8, the reader parked
 *       in its sleep after that step until the test's thread holds the lock, through the loop's own cns hook, so that
 *       under load its next period cannot read before the hold begins): since test player 6g (DECISIONS Q200's fourth
 *       item; 6a's check, its follow-up's low 3) the reader reads first — in each of five holds it reads the device at
 *       its next period, keeps that record whole through the hold (its periods counted as kept), and
 *       steps it after with that read's own time, within a period of the hold's start: in the reader's first period of
 *       the hold, counted by its own clock readings (in every build; the read's time after the hold's start printed,
 *       not checked: one gap of a thread, HANDOVER §10); Q157's probe first read nothing in such a hold; in every hold
 *       its periods are counted, going on through the hold (checked but with --no-timing), never a second read;
 *       on a stand-in of the driver (the jog's count added up until a read takes it, a key's word up for the whole
 *       press: 120 ms here) with the lock held at random for 1-20 ms, no jog count and no key edge lost; a record read
 *       just before another thread took the lock (forced) is kept whole and stepped first when the lock is free,
 *       nothing of it lost; every record, a kept one too, stepped with its own read's time (its period's clock reading)
 *       and the time since the record before (release A59)
 *  [12] the wait: one reading of the clock a period; an absolute sleep refused (clock_nanosleep failing with EINVAL)
 *       becomes a period's relative sleep, never a spin (at most 3 periods a millisecond: a spin does thousands)
 *  [13] the pace (test player 6b, DECISIONS Q160): on a stand-in of the driver (the jog's count added up until a read
 *       takes it, sampled every 6 ms; a key's word up for the whole press, 35-80 ms; the touch line through
 *       keyboard_read_touchwheel's three-read hold) a session of idle stretches, turns, touches and presses: every jog
 *       count, every press down and up and every touch change reaches the step across the changes of pace; idle, a read
 *       every MDJ_RD_SLOW_US (checked but with --no-timing); a turn or a touch brings the 1 ms reads back at once —
 *       counted as the reader counts its own periods (release A59, FINDINGS Addendum 82 §4; 6b's check timed one gap,
 *       the next read within 2.5 ms, and failed when the test's ordinary thread was held off the CPU 4.75 ms beside
 *       busy loops): the read that shows the turn's first count, and the one that shows the touch, each followed by a 1
 *       ms period and the one before by a slow one; every read stepped once, the count shown at the first read after
 *       the driver's sample and the touch at the fourth from the line's change (the driver's hold); and (release A59,
 *       step 1's independent check's finding 6) the reader asking for the next read 1 ms after each of those reads, the
 *       read before them 4 ms: the deadlines it hands clock_nanosleep, read through its cns and now hooks against its
 *       own clock readings, so the gap after the read is bounded as the reader asks for it, whenever the test's thread
 *       is woken; then at least 25 reads in the 50 ms after each (the slow pace gives at most 13; checked but with
 *       --no-timing); they go on MDJ_RD_ACTIVE_US after the last count or touch, then the slow pace again
 *  [14] (test player 6g, DECISIONS Q199's third item; 6b's check, its low 1) a key waiting for the main loop during a
 *       push of the side at 180 degrees a second: waits of 70, 93 and 35 ms at three phases of the nudge's 60 ms
 *       blocks; in the 100 ms after each the deck's nudge is the same deck's without the wait at every read, and never
 *       0 — the reads that waited fed one by one (mdj_rd_nudge_next); 6b's summed feed, run beside it for the record,
 *       drops the bend to 0 after the wait (its closed block counted none of the summed count)
 *  [15] (release A63's first step; 6k's independent check L4) the main loop taking a browser's key out from behind a
 *       key that waits for a load (mdj_rd_peek_at, mdj_rd_take_at): eight keys across the ring's end, the 4th and then
 *       the 6th taken out, each the one asked for, the other six left in their order; the reader held while keys wait,
 *       free once all are done
 * A run that does not end in 240 s (a deadlock) fails, saying so. usage: reader_test [--no-timing] */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>
#include <sys/syscall.h>
#include "common/mdj_thread.h" /* MDJ_LOAD, MDJ_STORE (release A63 step 2: the one pair) */
/* the deck lock's owner, tracked for [10]-[12] (the reader's loop takes it through these): a device call made while the
 * caller holds it is seen and fails a check, instead of deadlocking the stand-in device */
static pthread_mutex_t *g_deck_mx;
static int g_owner;

static int tid_now(void) {
  return (int)syscall(SYS_gettid);
}

static int tr_trylock(pthread_mutex_t *m) {
  int r = (pthread_mutex_trylock)(m);
  if (!r && m == g_deck_mx)
    MDJ_STORE(g_owner, tid_now());
  return r;
}

static int tr_lock(pthread_mutex_t *m) {
  int r = (pthread_mutex_lock)(m);
  if (!r && m == g_deck_mx)
    MDJ_STORE(g_owner, tid_now());
  return r;
}

static int tr_unlock(pthread_mutex_t *m) {
  if (m == g_deck_mx)
    MDJ_STORE(g_owner, 0);
  return (pthread_mutex_unlock)(m);
}

static int held_by_me(void) {
  return g_deck_mx && MDJ_LOAD(g_owner) == tid_now();
}

#define pthread_mutex_trylock(m) tr_trylock(m)
#define pthread_mutex_lock(m)    tr_lock(m)
#define pthread_mutex_unlock(m)  tr_unlock(m)
#include "dj/mdj_deck.h"
#include "common/mdj_keymap.h"
#include "common/mdj_rotary.h"
#include "dj/mdj_reader.h"
#include "only_tests.h"
#include "check.h"

static uint32_t rng = 20261123u;

static uint32_t rnd(uint32_t n) {
  rng = rng * 1103515245u + 12345u;
  return (rng >> 8) % n;
}

/* ---- [1], [2], [3]: the mailbox, as the player's app_rd_step and app_input_drain use it ---- */
/* the player's rule (app_rd_step): a deck-only key acts at once only while nothing of the keys waits; else it is
 * posted */
static int g_order[20000], g_no;

static void act(int id) {
  if (g_no < 20000)
    g_order[g_no++] = id;
}

static void rd_key(mdj_rd_t *r, int id, int deck_only, int64_t t) {
  if (mdj_rd_open(r) && deck_only)
    act(id);
  else
    mdj_rd_push_key(r, id, id, 1, 0, t, 1000);
}

static void drain(mdj_rd_t *r) {
  mdj_rd_ev_t e;
  while (mdj_rd_take_at(r, 0, &e))
    if (e.kind == MDJ_RD_EV_KEY) {
      act(e.key);
      mdj_rd_key_done(r);
    }
}

/* ---- [5]: the jog model and the nudge on a deck, as the player feeds them ---- */
#define RATE  44100
#define BLOCK 256
static int16_t *g_src;
static uint32_t g_F;

static mdj_deck_t *new_deck(int vinyl) {
  mdj_grid_t g = {0, 0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, g_src, g_F, RATE, g);
  d->ticks_per_rev = 3840;
  d->vinyl = vinyl;
  d->clk.playing = 1;
  d->quantize = 0;
  mdj_clock_seek(&d->clk, 10 * RATE);
  return d;
}

static const double REV_S = (33.0 + 1.0 / 3.0) / 60.0;

/* the platter's angle (turns) for a profile: kind 0 a gentle push of the side at v x nominal for 1 s from 0.2 s, kind 1
 * a 3 Hz baby scratch */
static double theta(int kind, double v, double t) {
  if (kind == 0) {
    if (t < 0.2)
      return 0;
    if (t > 1.2)
      t = 1.2;
    return v * REV_S * (t - 0.2);
  }
  if (t > 2.0)
    t = 2.0;
  return 0.08 * sin(2 * M_PI * 3.0 * t);
}

static double dtheta(int kind, double v, double t) {
  if (kind == 0)
    return t >= 0.2 && t <= 1.2 ? v * REV_S : 0;
  if (t > 2.0)
    return 0;
  return 0.08 * 2 * M_PI * 3.0 * cos(2 * M_PI * 3.0 * t);
}

/* the driver's count, sampled every 6 ms (wheel_getacc_scratch: every third TIMER2 interrupt) */
static long sensor(int kind, double v, double t) {
  double ts = floor(t / 0.006) * 0.006;
  return (long)floor(theta(kind, v, ts) * 3840);
}

/* feed: 0 the main loop's passes (2.6 ms, a 12 ms frame pass every 34.5 ms; the jog model and the nudge each pass), 1
 * the reader (1 ms reads: mdj_rd_jog, mdj_rd_nudge), 2 every 1 ms read (both). Renders 256-frame blocks on the 44.1 kHz
 * clock. Returns the mean nudge (x nominal - 1) and its peak over the push, or for the baby scratch the rms of
 * (achieved rate - hand's speed) over the blocks */
static void run_feed(int feed, int kind, double v, int vinyl, double *mean, double *peak) {
  mdj_deck_t *d = new_deck(vinyl);
  mdj_rd_t r;
  mdj_rd_init(&r);
  double t = 0, tblock = 0, sum = 0, pk = 0, se = 0;
  int nb = 0, ne = 0;
  long prev = 0;
  int touched = kind == 1;
  double next_frame = 0.0345;
  double secs = kind == 0 ? 1.6 : 2.0;
  while (t < secs) {
    double dt = feed == 0 ? (t + 0.0026 >= next_frame ? (next_frame += 0.0345, 0.012) : 0.0026) : 0.001;
    t += dt;
    long c = sensor(kind, v, t);
    int delta = (int)(c - prev);
    prev = c;
    if (feed == 1) {
      int16_t fd;
      uint32_t fdt;
      int ft;
      int32_t nc;
      int64_t ndt;
      mdj_rd_count(&r, (int64_t)(t * 1e6), delta);
      if (mdj_rd_jog(&r, delta, (int64_t)(dt * 1e6 + 0.5), touched, d->touched, 1, &fd, &fdt, &ft))
        mdj_jog(d, fd, fdt, ft);
      if (mdj_rd_nudge(&r, delta, (int64_t)(dt * 1e6 + 0.5), 1, &nc, &ndt))
        mdj_deck_nudge_read(d, nc, ndt);
    } else {
      mdj_jog(d, (int16_t)delta, (uint32_t)(dt * 1e6 + 0.5), touched);
      mdj_deck_nudge_read(d, delta, (int64_t)(dt * 1e6 + 0.5));
    }
    while (tblock + (double)BLOCK / RATE <= t) {
      int16_t buf[BLOCK * 2];
      int64_t p0 = d->clk.pos;
      mdj_deck_render(d, buf, BLOCK);
      int64_t p1 = d->clk.pos;
      double rate = (double)(p1 - p0) / 4294967296.0 / BLOCK, tm = tblock + BLOCK / 2.0 / RATE;
      tblock += (double)BLOCK / RATE;
      if (kind == 0) {
        if (tm >= 0.2 && tm <= 1.2) {
          sum += rate - 1.0;
          nb++;
          if (rate - 1.0 > pk)
            pk = rate - 1.0;
        }
      } else if (tm > 0.1 && tm < 2.0) {
        double e = rate - dtheta(kind, v, tm) / REV_S;
        se += e * e;
        ne++;
      }
    }
  }
  *mean = kind == 0 ? (nb ? sum / nb : 0) : sqrt(ne ? se / ne : 0);
  *peak = pk;
  mdj_deck_free(d);
  free(d);
}

/* ---- [7]: the driver's touch line (modexample.ko's keyboard_read_touchwheel, as decompiled): a change is reported
 * three reads late; the read that sees a one-read glitch stores it, and the next read, back at the old level, reports
 * the glitch's level for three reads ---- */
typedef struct {
  int old, num;
} drv_touch_t;

static int drv_touch_read(drv_touch_t *s, int raw) {
  int g = raw ? 1 : 0;
  if (g != s->old) {
    s->old = g;
    s->num = 0;
    return g ^ 1;
  }
  s->old = g;
  int r = s->num + 1 < 3 ? g ^ 1 : g;
  s->num++;
  return r;
}

/* ---- [8]: rotary_test's knob (the MDJ-900's bursts), read at the reader's cadence ---- */
typedef struct {
  int64_t t;
  int c;
} kev_t;

static kev_t E[4096];
static int nE;

static void kadd(int64_t t, int c) {
  if (nE < 4096) {
    E[nE].t = t;
    E[nE].c = c;
    nE++;
  }
}

static int kcmp(const void *a, const void *b) {
  const kev_t *x = a, *y = b;
  return x->t < y->t ? -1 : x->t > y->t;
}

static void kburst(int64_t t, int dir, int64_t after) {
  int n = 1 + (int)rnd(4), left = 3 + (int)rnd(4);
  int64_t u = t + after;
  for (int i = 0; i < n && left > 0; i++) {
    int c = i == n - 1 ? left : 1 + (int)rnd(3);
    if (c > left)
      c = left;
    kadd(u, -dir * c);
    left -= c;
    u += 16 + rnd(65);
  }
}

static int64_t kturn(int64_t t0, int dir, int k, int gmin, int gmax, int b, int *true_sum) {
  int64_t t = t0;
  for (int i = 0; i < k; i++) {
    int c = rnd(5) ? 1 : 2;
    kadd(t, dir * c);
    *true_sum += dir * c;
    if (b && i % b == b - 1)
      kburst(t, dir, i == b - 1 ? 20400 : 16 + (int64_t)rnd(20400 - 16));
    t += gmin + rnd((uint32_t)(gmax - gmin + 1));
  }
  return t;
}

/* read every 1 ms, a read held up 2-5 ms one in 50 (the audio thread rendering a period first); each read's count
 * through the filter */
static int kread(int64_t t0, int64_t t1, int dir, int *acc, int *sum, int *back) {
  mdj_rot_t f;
  memset(&f, 0, sizeof f);
  qsort(E, (size_t)nE, sizeof *E, kcmp);
  int i = 0, n = 0;
  int64_t t = t0, prev = t0 - 1000;
  *sum = 0;
  *back = 0;
  while (t <= t1 + 100000) {
    int d = 0;
    while (i < nE && E[i].t <= t) {
      d += E[i].c;
      i++;
    }
    int a = mdj_rot_filter(&f, d, t, t - prev);
    if (a) {
      if (n < 4096)
        acc[n++] = a;
      *sum += a;
      if (dir && (a > 0 ? 1 : -1) != dir)
        *back = 1;
    }
    prev = t;
    t += rnd(50) ? 1000 : 2000 + rnd(3001);
  }
  return n;
}

/* ---- [10]: the thread on a stand-in device ---- */
typedef struct {
  /* mx: the deck lock; bk: the device's own */
  pthread_mutex_t mx, bk;
  mdj_out_t out;
  int stop;
  int64_t reads;
  pid_t rd_tid[8];
  int nrd_tid;
  pid_t wr_tid[8];
  int nwr_tid;
  uint8_t recs[64][MDJ_LED_BYTES];
  int nrec;
  int refuse;
  int led_post, posted;
  uint32_t want;
  int steps;
  int64_t t_first, t_last;
  int keys_in, keys_seen;
  int rd_locked, wr_locked; /* device calls made while the caller held the deck lock */
} dev_t_;

static dev_t_ g_dev;

static void tid_add(pid_t *l, int *n, pid_t t) {
  for (int i = 0; i < *n; i++)
    if (l[i] == t)
      return;
  if (*n < 8)
    l[(*n)++] = t;
}

static ssize_t dev_rd(int fd, void *b, size_t n) {
  (void)fd;
  pid_t t = (pid_t)syscall(SYS_gettid);
  int lk = held_by_me();
  pthread_mutex_lock(&g_dev.bk);
  tid_add(g_dev.rd_tid, &g_dev.nrd_tid, t);
  int64_t k = g_dev.reads++;
  g_dev.rd_locked += lk;
  pthread_mutex_unlock(&g_dev.bk);
  uint8_t rec[MDJ_KEYB_REC];
  memset(rec, 0, sizeof rec);
  memset(rec, 0xff, 12);
  rec[30] = 1;
  rec[32] = 1;
  /* (the top touched: the jog active, reads every 1 ms) */
  rec[34] = 1;
  /* a ladder reading every tenth read: a "key" for the step to post */
  if (k % 10 == 5) {
    rec[0] = 0x2b;
    rec[1] = 0x07;
    rec[2] = 0;
    rec[3] = 0;
  }
  memcpy(b, rec, n < sizeof rec ? n : sizeof rec);
  return (ssize_t)(n < sizeof rec ? n : sizeof rec);
}

static ssize_t dev_wr(int fd, const void *b, size_t n) {
  (void)fd;
  pid_t t = (pid_t)syscall(SYS_gettid);
  int lk = held_by_me();
  pthread_mutex_lock(&g_dev.bk);
  tid_add(g_dev.wr_tid, &g_dev.nwr_tid, t);
  g_dev.wr_locked += lk;
  int refuse = g_dev.refuse > 0;
  if (refuse)
    g_dev.refuse--;
  else if (g_dev.nrec < 64 && n == MDJ_LED_BYTES)
    memcpy(g_dev.recs[g_dev.nrec++], b, n);
  pthread_mutex_unlock(&g_dev.bk);
  if (refuse) {
    errno = EIO;
    return -1;
  }
  return (ssize_t)n;
}

static mdj_rd_t g_rd;

static void dev_step(void *ctx, const mdj_input_t *in, int64_t t, int64_t dt) {
  /* (called under g_dev.mx) */
  (void)ctx;
  (void)dt;
  dev_t_ *d = &g_dev;
  if (!d->steps++)
    d->t_first = t;
  d->t_last = t;
  if (in->keys[0] != 0xFFFFFFFFu && g_rd.prev.keys[0] == 0xFFFFFFFFu) {
    mdj_rd_push_key(&g_rd, K_HOT1, K_HOT1, 1, 0, t, dt);
    d->keys_in++;
  }
  g_rd.prev = *in;
}

static int dev_led(void *ctx, uint32_t *w) {
  (void)ctx;
  if (!g_dev.led_post)
    return 0;
  g_dev.led_post = 0;
  *w = g_dev.want;
  return 1;
}

static int dev_stop(void *ctx) {
  (void)ctx;
  return g_dev.stop;
}

static void *dev_thread(void *arg) {
  mdj_rd_loop((mdj_rd_dev_t *)arg);
  return 0;
}

/* ---- [11]: the guard, on a stand-in of the driver as a read sees it (modexample.ko, docs/HARDWARE-ABI.md): the jog's
 * count adds up between reads and a read takes it whole (wheel_getacc: Cnt, read and cleared); a key's word is up for
 * the whole press (keyboard_read: a key seen is latched 30 ms besides). The hand: the platter turned at 7 counts a
 * millisecond, HOT CUE 1 (bank 0, ADC 1835) down 120 ms, up 120 ms. Each record carries its read's number in the
 * fader's field, so the steps show every record stepped once, in order ---- */
static struct {
  /* mx: the deck lock; bk, cv: the stand-in's own, and the holder's; scv: a step done (under mx) */
  pthread_mutex_t mx, bk;
  pthread_cond_t cv, scv;
  /* under bk (gen_prev, jog_out, reads: the reader's side of the device) */
  int64_t t0, t_quiet;
  long gen_prev, jog_out, reads;
  int stop, quiet;
  /* under mx: what the steps and busy saw */
  long jog_in, seq_next, seq_bad;
  int downs, ups, was_down, steps;
  uint32_t kept;
  /* under bk: the holder's work */
  int race_every;
  long race_req, race_done, race_lost;
  int random_on, holder_stop, holds;
  long now_calls; /* atomic: the reader's clock readings */
  /* the reader's side (its thread): its period's clock reading, each read's (by the read's number), and the steps'
   * times against them (release A59) */
  int64_t last_now;
  int64_t t_read[8192];
  long t_bad, t_checked, dt_bad;
  long nc_read[8192]; /* (test player 6g) the reader's clock readings so far at each read, by its number */
  /* (6g's fix round) step_seq: steps, atomic (the reader's sleep reads it); gate, gate_step: under bk, the reader
   * parked in its sleep after a step past gate_step until gate is 0 */
  long step_seq;
  int gate;
  long gate_step;
} g_drv;

static int drv_hand_down(int64_t t) {
  return ((t - g_drv.t0) / 120000) % 2 == 0;
}

static ssize_t drv_rd(int fd, void *b, size_t n) {
  (void)fd;
  uint8_t rec[MDJ_KEYB_REC];
  memset(rec, 0, sizeof rec);
  memset(rec, 0xff, 12);
  rec[30] = 1;
  rec[32] = 1;
  int64_t t = mdj_now_us();
  long race = 0;
  pthread_mutex_lock(&g_drv.bk);
  long gen = (long)(((g_drv.quiet ? g_drv.t_quiet : t) - g_drv.t0) * 7 / 1000);
  /* (added up since the last read) */
  int jog = (int)(gen - g_drv.gen_prev);
  g_drv.gen_prev = gen;
  g_drv.jog_out += jog;
  long seq = g_drv.reads++;
  /* (the period that reads it: its now, and how many periods the reader had begun) */
  if (seq < 8192) {
    g_drv.t_read[seq] = g_drv.last_now;
    g_drv.nc_read[seq] = MDJ_LOAD(g_drv.now_calls);
  }
  /* bank 0, ADC 1835 */
  if (!g_drv.quiet && drv_hand_down(t)) {
    rec[0] = 0x2b;
    rec[1] = 0x07;
    rec[2] = 0;
    rec[3] = 0;
  }
  if (g_drv.race_every && seq % g_drv.race_every == g_drv.race_every - 1) {
    /* another thread takes the lock now: this record is read */
    race = ++g_drv.race_req;
    pthread_cond_broadcast(&g_drv.cv);
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 1;
    /* (a reader holding the lock across its read: the other thread cannot take it; no more races, [10] says why) */
    while (g_drv.race_done < race && !g_drv.holder_stop)
      if (pthread_cond_timedwait(&g_drv.cv, &g_drv.bk, &dl) == ETIMEDOUT) {
        g_drv.race_every = 0;
        g_drv.race_lost++;
        break;
      }
  }
  pthread_mutex_unlock(&g_drv.bk);
  /* the read's number (the fader's field) */
  rec[12] = (uint8_t)seq;
  rec[13] = (uint8_t)(seq >> 8);
  rec[14] = (uint8_t)(seq >> 16);
  rec[15] = (uint8_t)(seq >> 24);
  rec[41] = (uint8_t)(jog & 0xff);
  rec[42] = (uint8_t)((jog >> 8) & 0xff);
  memcpy(b, rec, n < sizeof rec ? n : sizeof rec);
  return (ssize_t)(n < sizeof rec ? n : sizeof rec);
}

static void drv_step(void *ctx, const mdj_input_t *in, int64_t t, int64_t dt) {
  /* (under g_drv.mx) */
  (void)ctx;
  if ((long)(uint32_t)in->pitch != (g_drv.seq_next & 0xffffffffL))
    g_drv.seq_bad++;
  g_drv.seq_next = (long)(uint32_t)in->pitch + 1;
  {
    /* each record stepped with its own read's time, and the time since the record before (release A59, FINDINGS
     * Addendum 82 §2: the independent check of 6a's follow-up stepped kept records with the period's time instead,
     * mutation G8b, and every leg passed) */
    long sq = (long)(uint32_t)in->pitch;
    static int64_t t_prev = -1;
    if (sq < 8192) {
      g_drv.t_checked++;
      if (t != g_drv.t_read[sq])
        g_drv.t_bad++;
    }
    if (t_prev >= 0 && dt != t - t_prev)
      g_drv.dt_bad++;
    t_prev = t;
  }
  g_drv.jog_in += in->jog;
  int down = in->keys[0] != 0xFFFFFFFFu;
  if (down && !g_drv.was_down)
    g_drv.downs++;
  if (!down && g_drv.was_down)
    g_drv.ups++;
  g_drv.was_down = down;
  g_drv.steps++;
  __atomic_store_n(&g_drv.step_seq, (long)g_drv.steps, __ATOMIC_RELEASE);
  pthread_cond_broadcast(&g_drv.scv);
}

/* (test player 6g's fix round, its independent check's L8) the reader's sleep, [11]'s holds: armed (gate), a reader
 * that has stepped a record since the arming waits here, with no record in hand and no lock held, until the test's
 * thread has taken the deck lock and lets it go on; then the sleep as asked. So each hold begins right after a step
 * with nothing read since, whenever the test's thread is woken (under load the reader's next period could read before
 * it took the lock: the hold then began with a record in hand, and the check failed) */
static int drv_cns(clockid_t c, int f, const struct timespec *ts, struct timespec *rm) {
  pthread_mutex_lock(&g_drv.bk);
  while (g_drv.gate && __atomic_load_n(&g_drv.step_seq, __ATOMIC_ACQUIRE) > g_drv.gate_step)
    pthread_cond_wait(&g_drv.cv, &g_drv.bk);
  pthread_mutex_unlock(&g_drv.bk);
  return clock_nanosleep(c, f, ts, rm);
}

static int drv_led(void *ctx, uint32_t *w) {
  (void)ctx;
  (void)w;
  return 0;
}

static int drv_stop(void *ctx) {
  (void)ctx;
  return g_drv.stop;
}

static void drv_busy(void *ctx, uint32_t k) {
  (void)ctx;
  g_drv.kept += k;
}

/* (the reader's thread) */
static int64_t drv_now(void) {
  __atomic_fetch_add(&g_drv.now_calls, 1, __ATOMIC_RELAXED);
  int64_t t = mdj_now_us();
  g_drv.last_now = t;
  return t;
}

static void sleep_us(long us) {
  struct timespec r;
  r.tv_sec = us / 1000000;
  r.tv_nsec = (us % 1000000) * 1000;
  while (nanosleep(&r, &r) != 0 && errno == EINTR) {
  }
}

/* the other thread: takes the deck lock right after a read when asked (the race), and, when on, holds it 1-20 ms every
 * 5-40 ms */
static void *drv_holder(void *arg) {
  (void)arg;
  uint32_t hr = 4711;
  int64_t next_hold = mdj_now_us() + 5000;
  for (;;) {
    pthread_mutex_lock(&g_drv.bk);
    if (g_drv.holder_stop) {
      pthread_cond_broadcast(&g_drv.cv);
      pthread_mutex_unlock(&g_drv.bk);
      return 0;
    }
    long rq = g_drv.race_req;
    int on = g_drv.random_on;
    if (rq > g_drv.race_done) {
      pthread_mutex_unlock(&g_drv.bk);
      pthread_mutex_lock(&g_drv.mx);
      pthread_mutex_lock(&g_drv.bk);
      g_drv.race_done = rq;
      pthread_cond_broadcast(&g_drv.cv);
      pthread_mutex_unlock(&g_drv.bk);
      sleep_us(3000);
      pthread_mutex_unlock(&g_drv.mx);
      continue;
    }
    if (!on || mdj_now_us() < next_hold) {
      struct timespec ts;
      clock_gettime(CLOCK_REALTIME, &ts);
      ts.tv_nsec += 500000;
      if (ts.tv_nsec >= 1000000000) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000;
      }
      pthread_cond_timedwait(&g_drv.cv, &g_drv.bk, &ts);
      pthread_mutex_unlock(&g_drv.bk);
      continue;
    }
    g_drv.holds++;
    pthread_mutex_unlock(&g_drv.bk);
    hr = hr * 1103515245u + 12345u;
    long hold = 1000 + (long)((hr >> 8) % 19001);
    hr = hr * 1103515245u + 12345u;
    long gap = 5000 + (long)((hr >> 8) % 35001);
    pthread_mutex_lock(&g_drv.mx);
    sleep_us(hold);
    pthread_mutex_unlock(&g_drv.mx);
    next_hold = mdj_now_us() + gap;
  }
}

static void *drv_thread(void *arg) {
  mdj_rd_loop((mdj_rd_dev_t *)arg);
  return 0;
}

/* ---- [13]: the pace (DECISIONS Q160) on a stand-in of the driver over a scripted session, in ms from its start: turns
 * of the platter (3 counts a ms, the driver's sum taken every 6 ms, a read takes what was added up), touches of the top
 * (the line through keyboard_read_touchwheel's three-read hold) and presses of a key (its word up while it is
 * held) ---- */
static const int PC_TURN[2][2] = {{900, 1200}, {3300, 3500}}, PC_TOUCH[2][2] = {{2100, 2400}, {3300, 3500}};
static const int PC_PRESS[6][2] = {{1000, 1050}, {2700, 2738}, {3000, 3060}, {3150, 3195}, {3350, 3400}, {4000, 4080}};
#define PC_END 4400
#define PC_MAX 9000

static struct {
  pthread_mutex_t mx, bk;
  int stop;
  int64_t t0;
  long gen_prev, jog_out;
  drv_touch_t touch;
  int line_prev, line_changes;
  /* (n .. slow: under mx, the steps') */
  int n;
  int64_t t[PC_MAX];
  int16_t jog[PC_MAX];
  uint8_t key[PC_MAX], tch[PC_MAX];
  uint32_t fast, slow;
  /* (under mx) the periods the reader counted with each step: its pace, as it counts it */
  uint32_t pf_now, ps_now;
  uint8_t pf[PC_MAX], ps[PC_MAX];
  /* (under bk) each read: its time and the touch line's raw level */
  int nr;
  int64_t rus[PC_MAX];
  uint8_t rline[PC_MAX];
} g_pc;

static int pc_in(const int (*w)[2], int nw, int64_t ms) {
  for (int i = 0; i < nw; i++)
    if (ms >= w[i][0] && ms < w[i][1])
      return 1;
  return 0;
}

static long pc_gen(int64_t us) {
  /* the counts made up to the driver's last sample */
  int64_t s = us / 6000 * 6000;
  long c = 0;
  for (int i = 0; i < 2; i++) {
    int64_t a = (int64_t)PC_TURN[i][0] * 1000, b = (int64_t)PC_TURN[i][1] * 1000;
    if (s > a)
      c += (long)(3 * ((s < b ? s : b) - a) / 1000);
  }
  return c;
}

static ssize_t pc_rd(int fd, void *b, size_t n) {
  (void)fd;
  uint8_t rec[MDJ_KEYB_REC];
  memset(rec, 0, sizeof rec);
  memset(rec, 0xff, 12);
  rec[30] = 1;
  rec[32] = 1;
  int64_t us = mdj_now_us() - g_pc.t0;
  pthread_mutex_lock(&g_pc.bk);
  long g = pc_gen(us);
  int jog = (int)(g - g_pc.gen_prev);
  g_pc.gen_prev = g;
  g_pc.jog_out += jog;
  int line = pc_in(PC_TOUCH, 2, us / 1000);
  if (line != g_pc.line_prev) {
    g_pc.line_changes++;
    g_pc.line_prev = line;
  }
  int tv = drv_touch_read(&g_pc.touch, line);
  if (g_pc.nr < PC_MAX) {
    g_pc.rus[g_pc.nr] = us;
    g_pc.rline[g_pc.nr] = (uint8_t)line;
    g_pc.nr++;
  }
  pthread_mutex_unlock(&g_pc.bk);
  /* bank 0, ADC 1835 */
  if (pc_in(PC_PRESS, 6, us / 1000)) {
    rec[0] = 0x2b;
    rec[1] = 0x07;
    rec[2] = 0;
    rec[3] = 0;
  }
  rec[34] = (uint8_t)tv;
  rec[41] = (uint8_t)(jog & 0xff);
  rec[42] = (uint8_t)((jog >> 8) & 0xff);
  memcpy(b, rec, n < sizeof rec ? n : sizeof rec);
  return (ssize_t)(n < sizeof rec ? n : sizeof rec);
}

static void pc_step(void *ctx, const mdj_input_t *in, int64_t t, int64_t dt) {
  /* (under g_pc.mx) */
  (void)ctx;
  (void)dt;
  if (g_pc.n < PC_MAX) {
    int i = g_pc.n++;
    g_pc.t[i] = t - g_pc.t0;
    g_pc.jog[i] = in->jog;
    g_pc.key[i] = in->keys[0] != 0xFFFFFFFFu;
    g_pc.tch[i] = in->touched;
    g_pc.pf[i] = (uint8_t)(g_pc.pf_now > 255 ? 255 : g_pc.pf_now);
    g_pc.ps[i] = (uint8_t)(g_pc.ps_now > 255 ? 255 : g_pc.ps_now);
  }
  g_pc.pf_now = g_pc.ps_now = 0;
}

static int pc_led(void *ctx, uint32_t *w) {
  (void)ctx;
  (void)w;
  return 0;
}

static int pc_stop(void *ctx) {
  (void)ctx;
  return g_pc.stop;
}

/* (just before the step) */
static void pc_pace(void *ctx, uint32_t f, uint32_t s) {
  (void)ctx;
  g_pc.fast += f;
  g_pc.slow += s;
  g_pc.pf_now += f;
  g_pc.ps_now += s;
}

/* the reader's own clock readings and the deadlines it hands clock_nanosleep (release A59: the independent check's
 * finding 6 on step 1, FINDINGS Addendum 82 §19), recorded by its now and cns hooks on its thread: the period it sleeps
 * after a read, worked out from them, bounds the gap to the next read as the reader asks for it, whenever its thread is
 * woken */
static int64_t g_pc_now[PC_MAX + 8], g_pc_dl[PC_MAX + 8];
static int g_pc_nnow, g_pc_ndl;

static int64_t pc_now(void) {
  int64_t t = mdj_now_us();
  if (g_pc_nnow < PC_MAX + 8)
    g_pc_now[g_pc_nnow++] = t;
  return t;
}

static int pc_cns(clockid_t c, int f, const struct timespec *ts, struct timespec *rem) {
  int64_t v = (int64_t)ts->tv_sec * 1000000 + ts->tv_nsec / 1000;
  /* (a retry after EINTR asks the same deadline) */
  if (g_pc_ndl < PC_MAX + 8 && (!g_pc_ndl || g_pc_dl[g_pc_ndl - 1] != v))
    g_pc_dl[g_pc_ndl++] = v;
  return clock_nanosleep(c, f, ts, rem);
}

/* the period mdj_rd_wait slept after the period whose read is read k (one read a period here: the check's `once`), 1 ms
 * or the slow pace: the one whose rule gives the deadline it asked — on its grid, the deadline before it plus the
 * period; when it woke more than a period late, a new grid from that period's clock reading (mdj_rd_wait). -1: neither
 * period, or both, give it */
static int64_t pc_period(int k) {
  if (k < 0 || k >= g_pc_ndl || k + 1 >= g_pc_nnow)
    return -1;
  int64_t t = g_pc_now[k + 1], d = g_pc_dl[k], d0 = k ? g_pc_dl[k - 1] : g_pc_now[0],
          ps[2] = {MDJ_RD_PERIOD_US, MDJ_RD_SLOW_US}, r = -1;
  for (int i = 0; i < 2; i++) {
    int64_t p = ps[i];
    if ((d0 + p >= t - p && d == d0 + p) || (d0 + p < t - p && d == t + p)) {
      if (r >= 0)
        return -1;
      r = p;
    }
  }
  return r;
}

static void *pc_thread(void *arg) {
  mdj_rd_loop((mdj_rd_dev_t *)arg);
  return 0;
}

/* the median gap between the steps in [a, b) ms (us), and how many steps there */
static int64_t pc_med(int64_t a, int64_t b, int *cnt) {
  static int64_t gg[PC_MAX];
  int k = 0;
  for (int i = 1; i < g_pc.n; i++)
    if (g_pc.t[i - 1] >= a * 1000 && g_pc.t[i] < b * 1000)
      gg[k++] = g_pc.t[i] - g_pc.t[i - 1];
  for (int x = 1; x < k; x++) {
    int64_t y = gg[x];
    int z = x;
    while (z > 0 && gg[z - 1] > y) {
      gg[z] = gg[z - 1];
      z--;
    }
    gg[z] = y;
  }
  *cnt = k;
  return k ? gg[k / 2] : 0;
}

/* ---- [12]: the wait ---- */
static int g_cns_einval;

static int cns_refuse(clockid_t c, int f, const struct timespec *ts, struct timespec *rem) {
  (void)c;
  (void)f;
  (void)ts;
  (void)rem;
  __atomic_fetch_add(&g_cns_einval, 1, __ATOMIC_RELAXED);
  return EINVAL;
}

/* a run that never ends (a deadlock) fails, saying so: a thread of its own (a signal would wait, under ThreadSanitizer,
 * for a thread blocked in a lock to reach a point where it can run its handler) */
static void *watchdog(void *arg) {
  (void)arg;
  sleep_us(240000000L);
  static const char m[] =
      "  FAIL the run did not end in 240 s: a deadlock (a device call made under the deck lock?)\nFAILED: timed out\n";
  if (write(1, m, sizeof m - 1) < 0) {
  }
  _exit(1);
  return 0;
}

int main(int argc, char **argv) {
  int timing = !(argc > 1 && !strcmp(argv[1], "--no-timing"));
  setvbuf(stdout, 0, _IOLBF, 0); /* (whole lines, also when the watchdog ends the run) */
  /* (a deadlock fails, saying so) */
  {
    pthread_t wd;
    pthread_create(&wd, 0, watchdog, 0);
    pthread_detach(wd);
  }
  printf("[1] the mailbox keeps the order of the keys\n");
  {
    mdj_rd_t r;
    mdj_rd_init(&r);
    g_no = 0;
    CHECK(mdj_rd_open(&r), "an empty mailbox lets the reader act");
    /* QUANTIZE (the main loop's), then a hot cue (deck-only) 1 ms later */
    rd_key(&r, 1, 0, 1000);
    rd_key(&r, 2, 1, 2000);
    CHECK(g_no == 0 && !mdj_rd_open(&r),
          "a deck-only key read while a key waits for the main loop waits behind it (nothing acted yet)");
    drain(&r);
    CHECK(g_no == 2 && g_order[0] == 1 && g_order[1] == 2 && mdj_rd_open(&r),
          "the main loop's pass acts on both in the order read, and reopens it");
    rd_key(&r, 3, 1, 3000);
    CHECK(g_no == 3 && g_order[2] == 3 && mdj_rd_waiting(&r) == 0,
          "a deck-only key with nothing waiting: acted on at once, nothing posted");
    int ok = 1, nfast = 0, nslow = 0;
    g_no = 0;
    mdj_rd_init(&r);
    rng = 7;
    for (int i = 0; i < 10000; i++) {
      int deck = rnd(3) != 0;
      int before = g_no;
      rd_key(&r, i, deck, i * 1000);
      if (g_no > before)
        nfast++;
      else
        nslow++;
      if (!rnd(4))
        drain(&r);
    }
    drain(&r);
    for (int i = 0; i < g_no; i++)
      if (g_order[i] != i) {
        ok = 0;
        break;
      }
    CHECK(
        ok && g_no == 10000,
        "10,000 random edges (two in three deck-only), the main loop passing after one read in four: every action in the order read (%d at once, %d through the main loop)",
        nfast, nslow);
    /* the same with a reader that does not look at the mailbox: its order breaks (what mdj_rd_open is there for) */
    g_no = 0;
    mdj_rd_init(&r);
    rng = 7;
    for (int i = 0; i < 10000; i++) {
      int deck = rnd(3) != 0;
      if (deck)
        act(i);
      else
        mdj_rd_push_key(&r, i, i, 1, 0, i * 1000, 1000);
      if (!rnd(4))
        drain(&r);
    }
    drain(&r);
    int out = 0;
    for (int i = 0; i < g_no; i++)
      if (g_order[i] != i)
        out++;
    CHECK(out > 0,
          "(a reader acting at once on every deck-only key, the mailbox not looked at, puts %d of 10,000 out of order)",
          out);
  }
  printf("[2] no key is lost\n");
  {
    mdj_rd_t r;
    mdj_rd_init(&r);
    int posted = 0;
    for (int i = 0; i < 300; i++)
      posted += mdj_rd_push_key(&r, i % K__N, i % K__N, i & 1, 0, i, 1);
    CHECK(posted == MDJ_RD_NEV && r.lost == 300 - MDJ_RD_NEV && r.keys_posted == (uint32_t)MDJ_RD_NEV,
          "a full mailbox takes %d of 300 edges and counts the other %u (128 presses while the main loop is away)",
          posted, r.lost);
    mdj_rd_ev_t e;
    int n = 0, seq = 1;
    while (mdj_rd_take_at(&r, 0, &e)) {
      if (e.key != n % K__N || e.down != (n & 1))
        seq = 0;
      n++;
      mdj_rd_key_done(&r);
    }
    CHECK(n == MDJ_RD_NEV && seq && mdj_rd_open(&r),
          "every edge it took comes out, in order, and the reader may act again");
    mdj_rd_init(&r);
    for (int i = 0; i < 1000; i++) {
      mdj_rd_push_key(&r, 5, 5, i & 1, 0, i, 1);
      if (i % 7 == 6) {
        while (mdj_rd_take_at(&r, 0, &e))
          mdj_rd_key_done(&r);
      }
    }
    CHECK(r.lost == 0 && r.keys_posted == 1000, "1,000 edges with the main loop passing every seventh read: none lost");
  }
  printf("[3] the BROWSE knob's turns in the mailbox\n");
  {
    mdj_rd_t r;
    mdj_rd_init(&r);
    mdj_rd_ev_t e;
    mdj_rd_push_rot(&r, -1, 0, 1, 1);
    mdj_rd_push_rot(&r, -2, 0, 2, 1);
    mdj_rd_push_rot(&r, -1, 1, 3, 1);
    int open_turns = mdj_rd_open(&r);
    mdj_rd_push_key(&r, K_BROWSE_PUSH, K_BROWSE_PUSH, 1, 0, 4, 1);
    int open_key = mdj_rd_open(&r);
    mdj_rd_push_rot(&r, 3, 0, 5, 1);
    int v[4] = {0}, sh[4] = {0}, kd[4] = {0}, n = 0;
    while (mdj_rd_take_at(&r, 0, &e) && n < 4) {
      v[n] = e.val;
      sh[n] = e.shift;
      kd[n] = e.kind;
      n++;
    }
    CHECK(
        n == 4 && kd[0] == MDJ_RD_EV_ROT && v[0] == -3 && !sh[0] && v[1] == -1 && sh[1] && kd[2] == MDJ_RD_EV_KEY &&
            kd[3] == MDJ_RD_EV_ROT && v[3] == 3 && r.merged == 1,
        "turns summed while SHIFT is the same (-1-2 = -3), a SHIFT turn apart, none summed across a key (%d events, %u summed)",
        n, r.merged);
    CHECK(open_turns && !open_key && r.keys_posted == 1,
          "turns waiting do not hold the reader back, a key does (keys posted %u)", r.keys_posted);
  }
  printf("[4] the jog's feed\n");
  {
    mdj_rd_t r;
    mdj_rd_init(&r);
    int16_t fd;
    uint32_t fdt;
    int ft;
    long sum_in = 0, sum_out = 0;
    int feeds = 0, every4 = 1, closed_fed = 0, cur = 0, t_edges = 0, edge_now = 1;
    rng = 99;
    int closed = 0;
    int64_t t = 0;
    for (int i = 0; i < 20000; i++) {
      int delta = (int)rnd(7) - 3, touched = cur;
      if (!rnd(400)) {
        touched = !cur;
        t_edges++;
      }
      if (!rnd(300))
        closed = 50 + (int)rnd(200);
      sum_in += delta;
      t += 1000;
      int open = closed == 0;
      if (closed)
        closed--;
      uint32_t acc_before = r.acc_dt;
      int got = mdj_rd_jog(&r, delta, 1000, touched, cur, open, &fd, &fdt, &ft);
      if (got) {
        sum_out += fd;
        feeds++;
        if (!open)
          closed_fed = 1;
        if (touched == cur && open && acc_before != 3000 && acc_before < 3000)
          every4 = 0;
        cur = ft;
      } else if (open && touched != cur)
        edge_now = 0;
    }
    if (mdj_rd_jog_take(&r, cur, cur, 1, &fd, &fdt, &ft))
      sum_out += fd;
    CHECK(
        sum_in == sum_out,
        "20,000 reads of random counts, the main loop away now and then for 50-250 ms: every count reaches the model (%ld in, %ld fed, %d feeds)",
        sum_in, sum_out, feeds);
    CHECK(!closed_fed && every4 && edge_now,
          "fed only while open; every 4th 1 ms read (MDJ_RD_FEED_US %d), and at once at each of %d touch changes",
          MDJ_RD_FEED_US, t_edges);
    mdj_rd_init(&r);
    int g1 = mdj_rd_jog(&r, 5, 1000, 0, 0, 1, &fd, &fdt, &ft), g2 = mdj_rd_jog(&r, 7, 1000, 1, 0, 1, &fd, &fdt, &ft);
    CHECK(!g1 && g2 && fd == 12 && fdt == 2000 && ft == 1,
          "a grab 2 ms after the last feed: fed at once with the counts so far (12 in 2000 us, touched)");
    /* the nudge's feed (test player 6b): every read while open, what came while closed summed into the first open
     * read */
    mdj_rd_init(&r);
    rng = 77;
    long nin = 0, nout = 0;
    int64_t tin = 0, tout = 0;
    int nfeeds = 0, nreads_open = 0, fed_closed = 0, every = 1;
    closed = 0;
    for (int i = 0; i < 20000; i++) {
      int delta = (int)rnd(9) - 4;
      int64_t dt = 500 + rnd(1500);
      if (!rnd(300))
        closed = 50 + (int)rnd(200);
      int open = closed == 0;
      if (closed)
        closed--;
      nin += delta;
      tin += dt;
      int32_t nc;
      int64_t ndt;
      int k = mdj_rd_nudge(&r, delta, dt, open, &nc, &ndt);
      if (k == 1) {
        nout += nc;
        tout += ndt;
        nfeeds++;
        if (!open)
          fed_closed = 1;
      } else if (k == 2) {
        while (mdj_rd_nudge_next(&r, &nc, &ndt)) {
          nout += nc;
          tout += ndt;
        }
        nfeeds++;
        if (!open)
          fed_closed = 1;
      } else if (open)
        every = 0;
      if (open)
        nreads_open++;
    }
    {
      int32_t nc;
      int64_t ndt;
      while (mdj_rd_nudge_take(&r, 1, &nc, &ndt)) {
        nout += nc;
        tout += ndt;
      }
    }
    CHECK(
        nin == nout && tin == tout && !fed_closed && every && nfeeds == nreads_open,
        "the nudge's feed: every open read fed (%d), nothing while a key waits, what came then fed at the next open one, read by read (test player 6g): every count and every microsecond (%ld, %lld us)",
        nfeeds, nout, (long long)tout);
  }
  printf("[5] the nudge and the scratch, fed by the reader (the nudge every read: test player 6b, mdj_nudge.h)\n");
  {
    g_F = RATE * 30;
    g_src = malloc((size_t)g_F * 4);
    for (uint32_t i = 0; i < g_F; i++) {
      int v = (int)lrint(0.3 * sin(2 * M_PI * 440.0 * i / RATE) * 32767);
      g_src[i * 2] = g_src[i * 2 + 1] = (int16_t)v;
    }
    /* (120, 180 and 270 degrees a second: nominal is 200) */
    static const double V[3] = {0.6, 0.9, 1.35};
    int ok = 1, same = 1;
    printf("  push of the side    the main loop's passes     the reader (1 ms)        every 1 ms read\n");
    for (int k = 0; k < 3; k++) {
      double m0, p0, m1, p1, m2, p2;
      run_feed(0, 0, V[k], 0, &m0, &p0);
      run_feed(1, 0, V[k], 0, &m1, &p1);
      run_feed(2, 0, V[k], 0, &m2, &p2);
      printf(
          "  %4.2fx               mean %+5.2f%% peak %+5.2f%%   mean %+5.2f%% peak %+5.2f%%   mean %+5.2f%% peak %+5.2f%%\n",
          V[k], m0 * 100, p0 * 100, m1 * 100, p1 * 100, m2 * 100, p2 * 100);
      if (!(m0 > 0 && m1 >= 0.97 * m0 && m1 <= 1.03 * m0))
        ok = 0;
      if (!(m2 >= 0.99 * m1 && m2 <= 1.01 * m1))
        same = 0;
    }
    CHECK(
        ok,
        "CDJ mode, a push of 120-270 degrees a second: the reader's feed gives the nudge the main loop's passes give, within 3 %%");
    CHECK(
        same,
        "... and fed at every 1 ms read the same within 1 %%, not stronger: the speed from when the counts come, whatever the calls (the old nudge grew with them: PLATTER-9)");
    double e0, x, e1, e2;
    run_feed(0, 1, 0, 1, &e0, &x);
    run_feed(1, 1, 0, 1, &e1, &x);
    run_feed(2, 1, 0, 1, &e2, &x);
    printf(
        "  (VINYL, a 3 Hz baby scratch, the rate's rms error x nominal: the main loop's passes %.3f, the reader %.3f, every 1 ms read %.3f; not checked: the scratch round's)\n",
        e0, e1, e2);
    free(g_src);
  }
  printf("[6] when the jog's counts arrive\n");
  {
    mdj_rd_t r;
    mdj_rd_init(&r);
    long prev = 0;
    int reads = 0, with = 0;
    for (int i = 1; i <= 3000; i++) {
      long c = (long)(i / 6) * 4;
      int delta = (int)(c - prev);
      prev = c;
      reads++;
      with += delta != 0;
      mdj_rd_count(&r, (int64_t)i * 1000, delta);
    }
    mdj_rd_count(&r, 3500000, 4); /* (a pause of half a second, then one count) */
    double mean = r.iv_n ? (double)r.iv_sum / r.iv_n : 0;
    CHECK(with * 6 >= reads - 6 && with * 6 <= reads + 6 && r.counts == (uint32_t)with + 1,
          "a platter turning at a steady speed, its count every 6 ms: %d of %d reads carry one", with, reads);
    CHECK(
        fabs(mean - 6000) < 50 && r.iv_min >= 5000 && r.iv_max <= 7000 && r.iv_n == (uint32_t)with - 1,
        "the reader's intervals between counts: %.0f us on average (%u-%u), %u of them; the count after a 0.5 s pause not one",
        mean, r.iv_min, r.iv_max, r.iv_n);
  }
  printf("[7] the touch line through the driver's keyboard_read_touchwheel\n");
  {
    drv_touch_t s = {0, 3};
    mdj_rd_t r;
    mdj_rd_init(&r);
    int seen = -1;
    for (int i = 0; i < 20; i++) {
      int v = drv_touch_read(&s, i >= 10);
      mdj_rd_touch(&r, v);
      if (v && seen < 0)
        seen = i;
    }
    CHECK(seen == 13 && r.tl_edges == 1 && r.tl_pulses3 == 0,
          "a hand on the platter at read 10 is reported at read %d: three reads, 3 ms at 1 kHz", seen);
    drv_touch_t s2 = {0, 3};
    mdj_rd_t r2;
    mdj_rd_init(&r2);
    int lv[12];
    for (int i = 0; i < 12; i++) {
      lv[i] = drv_touch_read(&s2, i == 5);
      mdj_rd_touch(&r2, lv[i]);
    }
    CHECK(lv[5] == 0 && lv[6] && lv[7] && lv[8] && !lv[9] && r2.tl_pulses3 == 1 && r2.tl_edges == 2,
          "a glitch on one read (5) comes out as a pulse of reads 6-8: exactly three, which the reader counts");
    /* glitches of 0.1-2 ms at random times on an untouched line: what the reads catch, at 1 kHz and at the main loop's
     * old passes */
    static const int G[4] = {100, 300, 1000, 2000};
    for (int g = 0; g < 4; g++) {
      long c1 = 0, c0 = 0, p1 = 0, p0 = 0;
      double len1 = 0, len0 = 0;
      rng = 1234 + g;
      for (int rep = 0; rep < 2000; rep++) {
        int64_t t0 = 100000 + rnd(100000);
        for (int mode = 0; mode < 2; mode++) {
          drv_touch_t st = {0, 3};
          mdj_rd_t rr;
          mdj_rd_init(&rr);
          int64_t t = 0, up = -1;
          int lvl = 0;
          double next_frame = 34500, len = 0;
          while (t < 300000) {
            int64_t dt = mode ? 1000 : (t + 2600 >= next_frame ? (next_frame += 34500, 12000) : 2600);
            t += dt;
            int v = drv_touch_read(&st, t >= t0 && t < t0 + G[g]);
            mdj_rd_touch(&rr, v);
            if (v && !lvl)
              up = t;
            if (!v && lvl && up >= 0)
              len += (double)(t - up);
            lvl = v;
          }
          if (mode) {
            c1 += rr.tl_edges > 0;
            p1 += rr.tl_pulses3;
            len1 += len;
          } else {
            c0 += rr.tl_edges > 0;
            p0 += rr.tl_pulses3;
            len0 += len;
          }
        }
      }
      printf(
          "  a %4d us glitch: at 1 kHz caught %4ld of 2000, each a false grab of %.1f ms (%ld counted as three-read pulses); at the main loop's passes %4ld, %.1f ms\n",
          G[g], c1, c1 ? len1 / c1 / 1000 : 0, p1, c0, c0 ? len0 / c0 / 1000 : 0);
      if (g == 0)
        CHECK(
            c1 > c0 && p1 == c1,
            "a 0.1 ms glitch: caught more often at 1 kHz than by the old passes, each one a three-read pulse the reader counts (%ld, %ld)",
            c1, c0);
    }
  }
  printf("[8] the BROWSE knob's filter at the reader's cadence\n");
  {
    static int acc[4096];
    int sum, back, ok = 1, kept = 0, all = 0;
    rng = 4711;
    for (int rep = 0; rep < 40; rep++) {
      int ts = 0;
      nE = 0;
      int dir = rep & 1 ? 1 : -1;
      int64_t end = kturn(0, dir, 40, 2000, 30000, 3, &ts);
      kread(-2000, end, dir, acc, &sum, &back);
      if (back || abs(sum) > abs(ts))
        ok = 0;
      kept += abs(sum);
      all += abs(ts);
    }
    CHECK(ok,
          "40 fast turns with the MDJ-900's bursts the other way, read every 1 ms: the list never moves the other way");
    CHECK(kept * 10 >= all * 8, "... and keeps %d of %d true counts", kept, all);
    {
      nE = 0;
      int64_t t = 0;
      int want = 0;
      for (int i = 0; i < 12; i++) {
        int c = i % 3 == 2 ? 1 : -1;
        kadd(t, c);
        want += c;
        t += 300000;
      }
      int n = kread(-2000, t, 0, acc, &sum, &back);
      int seq = n == nE;
      for (int i = 0; i < n && seq; i++)
        if (acc[i] != E[i].c)
          seq = 0;
      CHECK(sum == want && seq, "single clicks 300 ms apart, turned round every third: each exact");
    }
    {
      int ts = 0;
      nE = 0;
      int64_t t = kturn(0, -1, 6, 60000, 60000, 0, &ts);
      t = kturn(t + 150000 - 60000, 1, 6, 60000, 60000, 0, &ts);
      int n = kread(-2000, t, 0, acc, &sum, &back);
      int down = 0, up = 0;
      for (int i = 0; i < n; i++) {
        if (acc[i] < 0)
          down -= acc[i];
        else
          up += acc[i];
      }
      int wd = 0, wu = 0;
      for (int i = 0; i < nE; i++) {
        if (E[i].c < 0)
          wd -= E[i].c;
        else
          wu += E[i].c;
      }
      CHECK(down == wd && up == wu,
            "a turn round 150 ms after the last count: followed both ways, exactly (%d down, %d up)", down, up);
    }
  }
  printf("[9] the LED record\n");
  {
    mdj_out_t a, b;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    a.keyb_fd = b.keyb_fd = -1;
    a.usb = b.usb = MDJ_USB_MSD;
    static const uint32_t W[5] = {0x000101u, 0x000101u, 0x200005u, 0u, 0xffffffu};
    int same = 1, mux = 1, first_clear = 0;
    for (int i = 0; i < 5; i++) {
      uint32_t set, clear;
      if (!a.have_valid) {
        set = W[i];
        clear = ~W[i];
      } else {
        set = W[i] & ~a.have;
        clear = a.have & ~W[i];
      }
      uint32_t wb = b.writes;
      mdj_rd_led_flush(&b, W[i], 0);
      if (set || clear || !a.have_valid) {
        mdj_out_write(&a, set, clear);
        a.have = W[i];
        a.have_valid = 1;
        if (memcmp(a.last, b.last, MDJ_LED_BYTES))
          same = 0;
      } else if (b.writes != wb)
        same = 0;
      if (b.last[12] != MDJ_USB_MSD || b.last[13])
        mux = 0;
      if (i == 0)
        first_clear = b.last[4] == 0xfe && b.last[5] == 0xfe && b.last[7] == 0xff;
    }
    CHECK(
        same && mux && first_clear,
        "five states: the reader's records are mdj_out_write's byte for byte (the first clears every other LED; nothing written when nothing changes), each with the stick's mux (1)");
  }
  printf("[10] the thread\n");
  {
    memset(&g_dev, 0, sizeof g_dev);
    pthread_mutex_init(&g_dev.mx, 0);
    pthread_mutex_init(&g_dev.bk, 0);
    g_deck_mx = &g_dev.mx;
    mdj_rd_init(&g_rd);
    g_dev.out.keyb_fd = 3;
    g_dev.out.usb = MDJ_USB_MSD;
    mdj_rd_dev_t d;
    memset(&d, 0, sizeof d);
    d.fd = 3;
    d.mx = &g_dev.mx;
    d.ctx = &g_dev;
    d.out = &g_dev.out;
    d.step = dev_step;
    d.led = dev_led;
    d.stop = dev_stop;
    d.rd = dev_rd;
    d.wr = dev_wr;
    pthread_t th;
    pid_t me = (pid_t)syscall(SYS_gettid);
    int64_t t0 = mdj_now_us();
    pthread_create(&th, 0, dev_thread, &d);
    usleep(50000);
    pthread_mutex_lock(&g_dev.mx);
    g_dev.want = 0x000005u;
    g_dev.led_post = 1;
    pthread_mutex_unlock(&g_dev.mx);
    usleep(50000);
    pthread_mutex_lock(&g_dev.bk);
    g_dev.refuse = 1;
    pthread_mutex_unlock(&g_dev.bk);
    pthread_mutex_lock(&g_dev.mx);
    g_dev.want = 0x000105u;
    g_dev.led_post = 1;
    pthread_mutex_unlock(&g_dev.mx);
    usleep(30000);
    pthread_mutex_lock(&g_dev.bk);
    int nrec_mid = g_dev.nrec;
    int64_t reads_mid = g_dev.reads;
    pthread_mutex_unlock(&g_dev.bk);
    usleep(150000);
    /* the main side: what the step posted, taken under the lock, as app_input_drain does */
    int taken = 0;
    mdj_rd_ev_t e;
    pthread_mutex_lock(&g_dev.mx);
    while (mdj_rd_take_at(&g_rd, 0, &e)) {
      taken++;
      mdj_rd_key_done(&g_rd);
    }
    pthread_mutex_unlock(&g_dev.mx);
    pthread_mutex_lock(&g_dev.mx);
    g_dev.stop = 1;
    pthread_mutex_unlock(&g_dev.mx);
    pthread_join(th, 0);
    int64_t t1 = mdj_now_us();
    CHECK(g_dev.nrd_tid == 1 && g_dev.nwr_tid == 1 && g_dev.rd_tid[0] == g_dev.wr_tid[0] && g_dev.rd_tid[0] != me,
          "every read (%lld) and every LED record on the reader's one thread, never the caller's",
          (long long)g_dev.reads);
    CHECK(g_dev.nrec == 2 && g_dev.recs[0][0] == 0x05 && g_dev.recs[0][4] == 0xfa && g_dev.recs[1][1] == 0x01 &&
              g_dev.recs[1][0] == 0 && g_dev.recs[1][4] == 0 && g_dev.recs[0][12] == 1 && g_dev.recs[1][12] == 1,
          "the posted state written whole, then its change only (LED bit 8 on), the stick's mux in both");
    CHECK(
        nrec_mid == 1,
        "a record the driver refused is not tried at every read: still %d written 30 ms later (the retry comes %d ms after the refusal)",
        nrec_mid, MDJ_RD_LED_RETRY_US / 1000);
    CHECK(taken == g_dev.keys_in && taken > 0, "the main side took every key the step posted (%d)", taken);
    CHECK(
        !g_dev.rd_locked && !g_dev.wr_locked,
        "no read of the device and no LED record while the reader held the deck lock (%d reads, %d records under it): the read before it, the record after it",
        g_dev.rd_locked, g_dev.wr_locked);
    double per = g_dev.steps > 1 ? (double)(g_dev.t_last - g_dev.t_first) / (g_dev.steps - 1) : 0;
    printf("  (%d reads in %.0f ms, one every %.2f ms; %lld by the mid-point)\n", g_dev.steps, (t1 - t0) / 1000.0,
           per / 1000.0, (long long)reads_mid);
    if (timing)
      CHECK(per >= 900 && per <= 1500, "about one read a millisecond: every %.2f ms", per / 1000.0);
  }
  printf(
      "[11] the guard: the reader never waits for the deck lock (DECISIONS Q157), and reads first (test player 6g, DECISIONS Q200)\n");
  {
    memset(&g_drv, 0, sizeof g_drv);
    pthread_mutex_init(&g_drv.mx, 0);
    pthread_mutex_init(&g_drv.bk, 0);
    pthread_cond_init(&g_drv.cv, 0);
    pthread_cond_init(&g_drv.scv, 0);
    g_deck_mx = &g_drv.mx;
    mdj_out_t o;
    memset(&o, 0, sizeof o);
    o.keyb_fd = -1;
    o.usb = MDJ_USB_MSD;
    mdj_rd_dev_t d;
    memset(&d, 0, sizeof d);
    d.fd = 3;
    d.mx = &g_drv.mx;
    d.out = &o;
    d.step = drv_step;
    d.led = drv_led;
    d.stop = drv_stop;
    d.busy = drv_busy;
    d.rd = drv_rd;
    d.now = drv_now;
    d.cns = drv_cns; /* (6g's fix round: the holds below begin deterministically right after a step) */
    g_drv.t0 = mdj_now_us();
    pthread_t th, ho;
    pthread_create(&ho, 0, drv_holder, 0);
    pthread_create(&th, 0, drv_thread, &d);
    /* holds of 60 ms by this thread, each begun right after a step: waiting on scv, it takes the lock back as the
     * reader lets it go after stepping a record, so the reader has none in hand. Since test player 6g (Sander's
     * decision of 2026-12-01, DECISIONS Q200's fourth item; 6a's check, its follow-up's low 3) the reader reads first:
     * at its next period it reads the device, as with the lock free, and keeps that record whole through the hold — its
     * periods counted as kept, never a second read — stepping it after the hold with that read's own
     * time, which is the period's, a period or so after the hold began. Before (Q157's probe first) it skipped the
     * hold's periods without a read, and the first read after the hold carried what the platter did in it at the hold's
     * end: up to a render late with keylock on (6a's check: jog sample to read, a mean 0.96 ms against 0.59). In every
     * hold its periods are counted: it never waits */
    sleep_us(30000);
    int tries = 0, ok_read = 1, ok_all = 1;
    long min_on = 1L << 30, late_max = 0, kmax = 0;
    uint32_t kp_all = 0;
    while (tries < 5) {
      tries++;
      /* (6g's fix round: the reader parks in its sleep after the step this waits for, until the hold has begun) */
      pthread_mutex_lock(&g_drv.mx);
      int stw = g_drv.steps;
      pthread_mutex_lock(&g_drv.bk);
      g_drv.gate_step = stw;
      g_drv.gate = 1;
      pthread_mutex_unlock(&g_drv.bk);
      while (g_drv.steps == stw)
        pthread_cond_wait(&g_drv.scv, &g_drv.mx);
      MDJ_STORE(g_owner, tid_now()); /* (the wait took the lock back past the owner's tracking) */
      int64_t th0 = mdj_now_us();
      pthread_mutex_lock(&g_drv.bk);
      long r0 = g_drv.reads;
      /* (let go on: its next period is the hold's first) */
      g_drv.gate = 0;
      pthread_cond_broadcast(&g_drv.cv);
      pthread_mutex_unlock(&g_drv.bk);
      uint32_t kp0 = g_drv.kept;
      int st0 = g_drv.steps;
      long in0 = r0 - st0, nc0 = MDJ_LOAD(g_drv.now_calls);
      sleep_us(60000);
      long nc1 = MDJ_LOAD(g_drv.now_calls);
      pthread_mutex_lock(&g_drv.bk);
      long r1 = g_drv.reads;
      int64_t tr = r0 < 8192 ? g_drv.t_read[r0] : 0;
      long ncr = r0 < 8192 ? g_drv.nc_read[r0] : nc0 + 99;
      pthread_mutex_unlock(&g_drv.bk);
      pthread_mutex_unlock(&g_drv.mx);
      sleep_us(40000);
      pthread_mutex_lock(&g_drv.mx);
      uint32_t kp1 = g_drv.kept;
      int st1 = g_drv.steps;
      pthread_mutex_unlock(&g_drv.mx);
      uint32_t dk = kp1 - kp0;
      if (nc1 - nc0 < min_on)
        min_on = nc1 - nc0;
      kp_all += dk;
      /* its periods counted, a step after, never a second read */
      if (dk < 1 || st1 <= st0 || r1 - r0 > 1 || in0 != 0)
        ok_all = 0;
      /* read first: the device read once in the hold, and kept */
      if (r1 - r0 != 1 || dk < 1)
        ok_read = 0;
      else {
        /* (its read: how long after the hold began, and in which of the reader's periods since: 1 its first, 0 one
         * begun as the hold began) */
        if (tr - th0 > late_max)
          late_max = (long)(tr - th0);
        if (ncr - nc0 > kmax)
          kmax = ncr - nc0;
      }
    }
    CHECK(
        ok_read && tries == 5,
        "another thread holding the deck lock 60 ms, each hold begun right after a step: in each of five the reader read the device at its next period (read first, test player 6g: DECISIONS Q200), kept that record whole through the hold (%u periods kept in all, none skipped) and stepped it after; Q157's probe first read nothing in such a hold",
        kp_all);
    CHECK(
        ok_all,
        "... and in every hold its periods counted (never waiting), the device read once, the record stepped after the hold with that read's own time");
    CHECK(
        ok_read && kmax <= 1,
        "... each hold's read taken within a period of its start: in the reader's first period of the hold, as its own clock readings count them (%ld at most: 1 its first; a read a period late, 2; the probe first's came at the hold's end, its 60th), the read %ld us after the hold began at most (the 1 ms periods of a turning platter; printed, not checked: one gap of a thread)",
        kmax, late_max);
    if (timing)
      CHECK(
          min_on >= 5,
          "... its periods going on through each hold, never waiting in the lock: at least 5 of its clock readings in each, a waiting reader making 1 at most (the fewest %ld)",
          min_on);
    /* the lock held at random 1-20 ms every 5-40 ms, and taken right after every 97th read, for 2.4 s; then the hand
     * stops */
    pthread_mutex_lock(&g_drv.bk);
    g_drv.random_on = 1;
    g_drv.race_every = 97;
    pthread_mutex_unlock(&g_drv.bk);
    sleep_us(2400000);
    pthread_mutex_lock(&g_drv.bk);
    g_drv.random_on = 0;
    g_drv.race_every = 0;
    g_drv.quiet = 1;
    g_drv.t_quiet = mdj_now_us();
    int64_t tq = g_drv.t_quiet;
    long races = g_drv.race_done;
    int holds = g_drv.holds;
    pthread_mutex_unlock(&g_drv.bk);
    sleep_us(150000);
    pthread_mutex_lock(&g_drv.mx);
    g_drv.stop = 1;
    pthread_mutex_unlock(&g_drv.mx);
    pthread_join(th, 0);
    pthread_mutex_lock(&g_drv.bk);
    g_drv.holder_stop = 1;
    pthread_cond_broadcast(&g_drv.cv);
    long reads = g_drv.reads, jog_out = g_drv.jog_out;
    pthread_mutex_unlock(&g_drv.bk);
    pthread_join(ho, 0);
    /* the hand's presses begun, and ended, before it stopped */
    long nd_started = (long)((tq - g_drv.t0 + 239999) / 240000),
         nd_complete = (long)((tq - g_drv.t0 + 120000) / 240000);
    CHECK(
        !g_drv.seq_bad && g_drv.steps == reads - 1 && g_drv.jog_in == jog_out && g_drv.downs >= nd_complete &&
            g_drv.downs <= nd_started && g_drv.ups == g_drv.downs && nd_complete >= 8,
        "the lock held at random 1-20 ms (%d holds) for 2.4 s on a stand-in of the driver: every record read stepped once, in order (%d of %ld: the last read the stop's), every jog count (%ld of %ld), every press of the hand seen down and up (%d: %ld begun, %ld ended, before the hand stopped)",
        holds, g_drv.steps, reads, g_drv.jog_in, jog_out, g_drv.downs, nd_started, nd_complete);
    CHECK(
        races >= 5 && !g_drv.race_lost && g_drv.kept >= (uint32_t)races && !g_drv.seq_bad,
        "%ld records read just before another thread took the lock: each kept whole for the next period the lock was free (%u periods waited) and stepped there, before any other read, nothing of it lost",
        races, g_drv.kept);
    CHECK(
        !g_drv.t_bad && !g_drv.dt_bad && g_drv.t_checked >= g_drv.steps - 1 && g_drv.t_checked > 1000,
        "every record stepped with its own read's time, the kept ones too (the clock reading of the period that read it, not of the one that stepped it), and the time since the record before: %ld of %ld steps checked, %ld times and %ld spans wrong",
        g_drv.t_checked, (long)g_drv.steps, g_drv.t_bad, g_drv.dt_bad);
  }
  printf("[12] the wait\n");
  {
    memset(&g_drv, 0, sizeof g_drv);
    pthread_mutex_init(&g_drv.mx, 0);
    pthread_mutex_init(&g_drv.bk, 0);
    pthread_cond_init(&g_drv.cv, 0);
    pthread_cond_init(&g_drv.scv, 0);
    g_deck_mx = &g_drv.mx;
    mdj_out_t o;
    memset(&o, 0, sizeof o);
    o.keyb_fd = -1;
    o.usb = MDJ_USB_MSD;
    mdj_rd_dev_t d;
    memset(&d, 0, sizeof d);
    d.fd = 3;
    d.mx = &g_drv.mx;
    d.out = &o;
    d.step = drv_step;
    d.led = drv_led;
    d.stop = drv_stop;
    d.busy = drv_busy;
    d.rd = drv_rd;
    d.now = drv_now;
    g_drv.t0 = mdj_now_us();
    pthread_t th;
    pthread_create(&th, 0, drv_thread, &d);
    /* (40 periods, however slow the host) */
    for (int i = 0; i < 500; i++) {
      sleep_us(10000);
      pthread_mutex_lock(&g_drv.mx);
      int st = g_drv.steps;
      pthread_mutex_unlock(&g_drv.mx);
      if (st >= 40)
        break;
    }
    pthread_mutex_lock(&g_drv.mx);
    g_drv.stop = 1;
    pthread_mutex_unlock(&g_drv.mx);
    pthread_join(th, 0);
    long nc = MDJ_LOAD(g_drv.now_calls);
    CHECK(
        g_drv.steps >= 40 && nc >= g_drv.steps + 1 && nc <= g_drv.steps + (long)g_drv.kept + 3,
        "one reading of the clock a period: %ld for %d periods stepped (the first before the loop, the last the stop's)",
        nc, g_drv.steps);
    memset(&g_drv, 0, sizeof g_drv);
    pthread_mutex_init(&g_drv.mx, 0);
    pthread_mutex_init(&g_drv.bk, 0);
    pthread_cond_init(&g_drv.cv, 0);
    g_deck_mx = &g_drv.mx;
    d.mx = &g_drv.mx;
    d.cns = cns_refuse;
    g_drv.t0 = mdj_now_us();
    g_cns_einval = 0;
    int64_t w0 = mdj_now_us();
    pthread_create(&th, 0, drv_thread, &d);
    int st = 0;
    for (int i = 0; i < 500 && st < 40; i++) {
      sleep_us(10000);
      pthread_mutex_lock(&g_drv.mx);
      st = g_drv.steps;
      pthread_mutex_unlock(&g_drv.mx);
    }
    pthread_mutex_lock(&g_drv.mx);
    g_drv.stop = 1;
    st = g_drv.steps;
    int64_t w1 = mdj_now_us();
    pthread_mutex_unlock(&g_drv.mx);
    pthread_join(th, 0);
    int ein = MDJ_LOAD(g_cns_einval);
    double per_ms = (double)st * 1000.0 / (double)(w1 - w0 > 0 ? w1 - w0 : 1);
    CHECK(
        st >= 40 && per_ms <= 3.0 && ein >= st,
        "clock_nanosleep refused (EINVAL) at every period: a period's relative sleep instead, never a spin: %d periods in %.0f ms, %.2f a millisecond (%d refusals)",
        st, (w1 - w0) / 1000.0, per_ms, ein);
  }
  printf("[13] the pace: a read every 1 ms only while the jog is touched or turning (DECISIONS Q160)\n");
  {
    memset(&g_pc, 0, sizeof g_pc);
    pthread_mutex_init(&g_pc.mx, 0);
    pthread_mutex_init(&g_pc.bk, 0);
    g_deck_mx = &g_pc.mx;
    g_pc.touch.num = 3;
    mdj_out_t o;
    memset(&o, 0, sizeof o);
    o.keyb_fd = -1;
    o.usb = MDJ_USB_MSD;
    mdj_rd_dev_t d;
    memset(&d, 0, sizeof d);
    d.fd = 3;
    d.mx = &g_pc.mx;
    d.out = &o;
    d.step = pc_step;
    d.led = pc_led;
    d.stop = pc_stop;
    d.pace = pc_pace;
    d.rd = pc_rd;
    d.now = pc_now;
    d.cns = pc_cns;
    g_pc_nnow = g_pc_ndl = 0;
    g_pc.t0 = mdj_now_us();
    pthread_t th;
    pthread_create(&th, 0, pc_thread, &d);
    sleep_us((long)PC_END * 1000);
    pthread_mutex_lock(&g_pc.mx);
    g_pc.stop = 1;
    pthread_mutex_unlock(&g_pc.mx);
    pthread_join(th, 0);
    long jin = 0;
    int downs = 0, ups = 0, tedges = 0;
    for (int i = 0; i < g_pc.n; i++) {
      jin += g_pc.jog[i];
      if (i && g_pc.key[i] && !g_pc.key[i - 1])
        downs++;
      if (i && !g_pc.key[i] && g_pc.key[i - 1])
        ups++;
      if (i && g_pc.tch[i] != g_pc.tch[i - 1])
        tedges++;
    }
    long made = pc_gen((int64_t)PC_END * 1000);
    CHECK(jin == g_pc.jog_out && g_pc.jog_out == made && made > 0,
          "every jog count reached the step across the changes of pace: %ld of the %ld the platter made", jin, made);
    CHECK(downs == 6 && ups == 6, "every press of 38-80 ms seen down and up, at either pace: %d and %d of 6", downs,
          ups);
    CHECK(tedges == g_pc.line_changes && tedges == 4,
          "every touch change seen, three reads after it as the driver holds it: %d of the line's %d", tedges,
          g_pc.line_changes);
    int c1, c2, c3, c4;
    int64_t idle1 = pc_med(650, 890, &c1), idle2 = pc_med(1750, 2090, &c2), turn = pc_med(920, 1190, &c3),
            hold = pc_med(1210, 1650, &c4);
    int64_t first_turn = -1, next_turn = -1;
    for (int i = 0; i < g_pc.n; i++)
      if (g_pc.jog[i]) {
        first_turn = g_pc.t[i];
        if (i + 1 < g_pc.n)
          next_turn = g_pc.t[i + 1];
        break;
      }
    int64_t first_touch = -1, next_touch = -1;
    for (int i = 1; i < g_pc.n; i++)
      if (g_pc.tch[i] && !g_pc.tch[i - 1]) {
        first_touch = g_pc.t[i];
        if (i + 1 < g_pc.n)
          next_touch = g_pc.t[i + 1];
        break;
      }
    printf(
        "  (%d reads; the gaps' medians: idle %.2f and %.2f ms, turning %.2f, the 0.45 s after the turn %.2f; the turn's first count read %.2f ms after the driver's sample at 906 ms,"
        " the next read %.2f ms later; the touch seen %.2f ms after 2100 ms, the next read %.2f ms later; the reader's own count: %u periods of 1 ms, %u slow)\n",
        g_pc.n, idle1 / 1000.0, idle2 / 1000.0, turn / 1000.0, hold / 1000.0, (first_turn - 906000) / 1000.0,
        (next_turn - first_turn) / 1000.0, (first_touch - 2100000) / 1000.0, (next_touch - first_touch) / 1000.0,
        g_pc.fast, g_pc.slow);
    /* the pace as the reader counts it (release A59, FINDINGS Addendum 82 §4): no other thread takes the lock here, so
     * each read is stepped in its own period and each step comes with that period's count, 1 ms or slow, worked out
     * from the record just read */
    int i_turn = -1, i_touch = -1;
    for (int i = 0; i < g_pc.n; i++) {
      if (i_turn < 0 && g_pc.jog[i])
        i_turn = i;
      if (i_touch < 0 && i && g_pc.tch[i] && !g_pc.tch[i - 1])
        i_touch = i;
    }
    int r_sample = -1, r_line = -1;
    for (int k = 0; k < g_pc.nr; k++) {
      if (r_sample < 0 && g_pc.rus[k] >= 906000)
        r_sample = k;
      if (r_line < 0 && g_pc.rline[k])
        r_line = k;
    }
    /* (+1: the stop's read, made before it saw the stop) */
    int once = g_pc.nr == g_pc.n + 1;
    for (int i = 0; i < g_pc.n && once; i++)
      if (g_pc.pf[i] + g_pc.ps[i] != 1)
        once = 0;
    CHECK(
        once && i_turn > 0 && i_touch > 0 && i_turn == r_sample && i_touch == r_line + 3 && g_pc.pf[i_turn] == 1 &&
            g_pc.ps[i_turn - 1] == 1 && g_pc.pf[i_touch] == 1 && g_pc.ps[i_touch - 1] == 1,
        "a turn and a touch bring the 1 ms reads back at once, as the reader counts its periods: every read stepped once, in a period of its own, but the stop's (%d reads, %d steps); the turn's first count shown at the first read after the driver's sample (read %d, %d), the touch at the fourth from the line's change (read %d, the change at %d); the period after each of them 1 ms, the one before slow",
        g_pc.nr, g_pc.n, i_turn, r_sample, i_touch, r_line);
    {
      int64_t at = pc_period(i_turn), bt = pc_period(i_turn - 1), ah = pc_period(i_touch), bh = pc_period(i_touch - 1);
      CHECK(
          once && g_pc_ndl >= g_pc.n && at == MDJ_RD_PERIOD_US && bt == MDJ_RD_SLOW_US && ah == MDJ_RD_PERIOD_US &&
              bh == MDJ_RD_SLOW_US,
          "... and the reader asks for the next read 1 ms after each of those two reads, the one before them 4 ms after the read before: the deadlines it hands clock_nanosleep, against its own clock readings (%d deadlines; after the turn's read %lld us, before it %lld; after the touch's %lld, before it %lld), whenever its thread is woken (release A59: the bound on the gap after the read, which a timed gap gave and a slow one could miss)",
          g_pc_ndl, (long long)at, (long long)bt, (long long)ah, (long long)bh);
    }
    if (timing) {
      CHECK(idle1 >= 3500 && idle1 <= 5000 && idle2 >= 3500 && idle2 <= 5000 && c1 >= 40 && c2 >= 60,
            "idle, the jog untouched and still: a read every 4 ms (the medians %.2f and %.2f ms)", idle1 / 1000.0,
            idle2 / 1000.0);
      int nt = 0, nh = 0;
      for (int i = 0; i < g_pc.n; i++) {
        if (first_turn >= 0 && g_pc.t[i] > first_turn && g_pc.t[i] <= first_turn + 50000)
          nt++;
        if (first_touch >= 0 && g_pc.t[i] > first_touch && g_pc.t[i] <= first_touch + 50000)
          nh++;
      }
      CHECK(
          first_turn >= 906000 && first_touch >= 2100000 && nt >= 25 && nh >= 25,
          "... and the 1 ms reads come: at least 25 in the 50 ms after the read that shows the turn and the touch, %d and %d (the slow pace gives at most 13; the next read came %.2f and %.2f ms later)",
          nt, nh, (next_turn - first_turn) / 1000.0, (next_touch - first_touch) / 1000.0);
      CHECK(
          turn <= 1500 && hold <= 1500 && c4 >= 250,
          "turning and for 0.5 s after the last count, a read every millisecond (the medians %.2f and %.2f ms), then the slow pace again",
          turn / 1000.0, hold / 1000.0);
    }
  }
  printf(
      "[14] a key waiting for the main loop during a push: the nudge goes on (test player 6g, DECISIONS Q199's third item)\n");
  {
    /* a push of the side at 180 degrees a second (0.9 x nominal, level A's 0.12 % a percent above 50: a bend), its
     * count sampled every 6 ms, read every 1 ms by the reader and fed to the deck's nudge; at 0.6 s a key waits for the
     * main loop 70 ms (the reader may not act: its reads wait), and the same push without the wait, side by side. After
     * the wait the nudge must be the one the deck has without it: since test player 6g the reads that waited are fed
     * one by one, each with its own time (mdj_rd_nudge_next); summed into one read, as 6b fed them, they spanned the
     * nudge's fixed 60 ms blocks, the block they closed counted none of them, and the bend dropped for up to a block
     * after the wait (6b's check, its low 1) */
    /* (a silent track: the nudge is the deck's rate, not its sound) */
    g_F = RATE * 30;
    g_src = calloc((size_t)g_F * 2, sizeof *g_src);
    for (int w = 0; w < 3 && g_src; w++) {
      /* (three waits, at three phases of the blocks) */
      int64_t wait_us = w == 0 ? 70000 : w == 1 ? 93000 : 35000, wait_at = 600000 + (int64_t)w * 7000;
      mdj_deck_t *a = new_deck(0), *b = new_deck(0);
      mdj_rd_t ra, rb;
      mdj_rd_init(&ra);
      mdj_rd_init(&rb);
      int64_t t = 0;
      long prev = 0;
      int after = 0, same = 1, bent = 1, drop_old = 0;
      double tblock = 0;
      while (t < 1300000) {
        t += 1000;
        long c = sensor(0, 0.9, t / 1e6);
        int delta = (int)(c - prev);
        prev = c;
        int open = !(t > wait_at && t <= wait_at + wait_us);
        int32_t nc;
        int64_t ndt;
        int k = mdj_rd_nudge(&ra, delta, 1000, open, &nc, &ndt);
        if (k == 1)
          mdj_deck_nudge_read(a, nc, ndt);
        else if (k == 2)
          while (mdj_rd_nudge_next(&ra, &nc, &ndt))
            mdj_deck_nudge_read(a, nc, ndt);
        if (mdj_rd_nudge(&rb, delta, 1000, 1, &nc, &ndt) == 1)
          mdj_deck_nudge_read(b, nc, ndt);
        if (open && t > wait_at + wait_us && t <= wait_at + wait_us + 100000) {
          after++;
          if (a->nudge_q16 != b->nudge_q16)
            same = 0;
          if (!a->nudge_q16)
            bent = 0;
        }
        while (tblock + (double)BLOCK / RATE <= t / 1e6) {
          int16_t buf[BLOCK * 2];
          mdj_deck_render(a, buf, BLOCK);
          mdj_deck_render(b, buf, BLOCK);
          tblock += (double)BLOCK / RATE;
        }
      }
      /* the summed feed (6b's), for the record: the same wait's reads summed into the first open one */
      {
        mdj_deck_t *o = new_deck(0);
        mdj_rd_t ro;
        mdj_rd_init(&ro);
        int32_t nacc = 0;
        int64_t nacc_dt = 0;
        t = 0;
        prev = 0;
        tblock = 0;
        while (t < 1300000) {
          t += 1000;
          long c = sensor(0, 0.9, t / 1e6);
          int delta = (int)(c - prev);
          prev = c;
          int open = !(t > wait_at && t <= wait_at + wait_us);
          nacc += delta;
          nacc_dt += 1000;
          if (open) {
            mdj_deck_nudge_read(o, nacc, nacc_dt);
            nacc = 0;
            nacc_dt = 0;
            if (t > wait_at + wait_us && t <= wait_at + wait_us + 100000 && !o->nudge_q16)
              drop_old++;
          }
          while (tblock + (double)BLOCK / RATE <= t / 1e6) {
            int16_t buf[BLOCK * 2];
            mdj_deck_render(o, buf, BLOCK);
            tblock += (double)BLOCK / RATE;
          }
        }
        mdj_deck_free(o);
        free(o);
      }
      CHECK(
          same && bent && after == 100,
          "a %lld ms wait at %.3f s during a push at 180 degrees a second: in the 100 ms after it the deck's nudge the same as without the wait at every read (%s) and never 0 (%s); 6b's summed feed: 0 at %d of those reads",
          (long long)(wait_us / 1000), wait_at / 1e6, same ? "yes" : "NO", bent ? "yes" : "NO", drop_old);
      mdj_deck_free(a);
      mdj_deck_free(b);
      free(a);
      free(b);
    }
    if (!g_src)
      CHECK(0, "[14]: no memory for its track");
    free(g_src);
    g_src = 0;
  }
  printf(
      "[15] (release A63's first step; 6k's independent check L4) a browser's key taken out from behind a key that waits for a load: the rest keep their order\n");
  {
    mdj_rd_t r;
    mdj_rd_init(&r);
    mdj_rd_ev_t e;
    int ok = 1;
    /* (the ring's head 3 slots from its end) */
    for (int i = 0; i < MDJ_RD_NEV - 3; i++) {
      mdj_rd_push_key(&r, 1, 1, 1, 0, i, 1);
      mdj_rd_take_at(&r, 0, &e);
      mdj_rd_key_done(&r);
    }
    for (int i = 0; i < 8; i++)
      mdj_rd_push_key(&r, 100 + i, 100 + i, 1, 0, 1000 + i, 1);
    int t3 = mdj_rd_take_at(&r, 3, &e) && e.key == 103;
    mdj_rd_key_done(&r);
    int t5 = mdj_rd_take_at(&r, 5, &e) && e.key == 106;
    mdj_rd_key_done(&r);
    int none = !mdj_rd_take_at(&r, 6, &e) && !mdj_rd_peek_at(&r, 6, &e) && mdj_rd_peek_at(&r, 5, &e) && e.key == 107,
        open_mid = mdj_rd_open(&r);
    int want[6] = {100, 101, 102, 104, 105, 107}, n = 0;
    while (mdj_rd_take_at(&r, 0, &e)) {
      if (n >= 6 || e.key != want[n])
        ok = 0;
      n++;
      mdj_rd_key_done(&r);
    }
    CHECK(
        t3 && t5 && none && ok && n == 6,
        "eight keys waiting across the ring's end, the 4th and then the 6th taken out: each the one asked for, the other six left in their order (%d)",
        n);
    CHECK(!open_mid && mdj_rd_open(&r) && r.keys_done == r.keys_posted,
          "the reader held while keys wait (two taken out past them), free once all are done");
  }
  return verdict();
}
