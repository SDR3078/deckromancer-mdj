/* nudge_test — the jog's nudge as the CDJ-2000NXS2's own firmware does it (test player 6b; src/dj/mdj_nudge.h,
 * src/dj/mdj_deck.h; DECISIONS Q154-Q156, Q170, and Q174 since test player 6c: level A only; FINDINGS Addendum 79 here,
 * §1 and §6, and Addendum 80 §2; the measurement in the main tree's Addendum 68 with its recheck, §5,
 * work/cdj_nudge/REPORT.md and RECHECK.md). No hardware: the jog's counts as the MDJ-900's driver gives them (3840 a
 * turn, its sum taken every 6 ms: wheel_getacc_scratch), read every 1 ms. The firmware's rule is written here, from the
 * measurement, and not taken from the header: every pass, pct = (277780 / P + 5) / 10 with P = 55556 / degrees a second
 * (rounded), 0 up to 50, then 12 x (pct - 50) hundredths of a percent, at most 42 %, added to the tempo; only while the
 * counter's change over the last fixed 60 ms block is at least 42 of its 3240 counts a turn. Levels B and C (6b's blind
 * comparison) are gone (Q174).
 *   [1] the rule: the CDJ's measured figures exactly (REPORT §2's 110 -> 0.60 % ... 720 -> 37.32; the recheck's P
 *       545-550 -> 0.12 %, P 551-556 -> 0; 42 % from about 805 degrees a second), the rule at every eighth of a degree
 *       a second from 0 to 1500 both ways; and its table through the estimator: a steady turn at each speed, its bend
 *       averaged over the turn and over six phases of the 6 ms sample — no bend at any read below the zero, the mean
 *       within 0.1 points of the rule, a turn back as much back, the clamp at 42 %; every read's bend a whole number of
 *       0.12 % steps; the bend steady read by read
 *   [2] the engage and the release: the first bend exactly at the first read after the end of the first 60 ms block
 *       whose counts came to the check (135-360 degrees a second, six phases of the block each); a push of 7.6 degrees
 *       that a block's end splits into two halves under the check never bends (a sliding 60 ms check would: 6b's first
 *       build), the same push inside one block bends at its end; a quick push of less never bends; after the last count
 *       the bend holds while the next is not late (8 ms), then falls to exactly 0 within 28 ms of it and stays there
 *       (no tail); the check's threshold (a block of 50 counts opens it, 49 not); the blocks running on through a pause
 *       in the counts (a second push 65 ms after the first bends at once), not through reads away for more than a
 *       block; the counter's change with its sign (a tremble forward and back in one block opens nothing)
 *   [3] the deck: a push makes the rate the bend's (keylock off); no nudge under a hand in VINYL mode, in CDJ mode the
 *       same push under the hand does; none on a paused deck; after a grab, of 0.3 s or 20 ms, let go at 0.9x (faster
 *       than the tempo it would coast since test player 6c), the nudge starts afresh (the scratch's counts are no
 *       nudge); with no read after the push the render's own clock ends it within 28 ms of the last count, the rate
 *       exactly 1.0 again; the bend added to the tempo, a share of nominal speed (at +-6 % the CDJ's 1.06 + 0.102, not
 *       1.06 x 1.102); the clamps, 42 % and 0-2x overall
 *   [4] the keylock (DECISIONS Q155): a 1 kHz sine through the deck at a 10.2 % nudge comes out at 1 kHz with MASTER
 *       TEMPO on while the track runs 10.2 % faster (at +6 %: 1.162x, the key still kept), and at 1.102 kHz without it
 *   [5] one level (DECISIONS Q174): the header's rule is the CDJ's — its zero at 50 %, 0.12 % a percent, the check 42
 *       of 3240 counts a block — and there is no other: no level table, no level argument, no switch (the level
 *       switch's file read and parse are gone)
 *   [6] SEARCH held takes no nudge: a playing deck scanning at 4x while the jog pushes moves at exactly 4x, with MASTER
 *       TEMPO and without
 *   [7] the bounds: a read carrying 2^30 - 1 counts (the reader's waiting sum at its clamp) bends +42 %, backwards -42
 *       %: nothing wraps
 * usage: nudge_test [DIR] (DIR, test player 6b's folder for the switch's files, is no longer used). A run that does not
 * end in 120 s fails, saying so. */
#define _GNU_SOURCE
#include "dj/mdj_deck.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include "check.h"
#define RATE 44100
#define CPT  3840

static void on_alarm(int s) {
  (void)s;
  static const char m[] = "  FAIL the run did not end in 120 s\nFAILED: timed out\n";
  if (write(1, m, sizeof m - 1) < 0) {
  }
  _exit(1);
}

/* the firmware's rule, written here (RECHECK §D), not taken from the header: the platter's percentage up to which the
 * bend is 0, the bend in 1/100 % for each whole percent above it, the movement check in the CDJ's counts (3240 a turn)
 * per fixed block of BLOCK us; the clamp 42 % of nominal speed */
static const int RULE[3] = {50, 12, 42};
#define BLOCK 60000
#define CLAMP 4200

/* the CDJ's bend for a speed of mdps thousandths of a degree a second: P = 55556 / degrees a second, rounded (its
 * panel's pulse period, 2 us units), pct = (277780 / P + 5) / 10 in integers, the step over the zero, at most 42 %;
 * hundredths of a percent, signed */
static long rule_x100(long long mdps) {
  long long a = mdps < 0 ? -mdps : mdps;
  if (!a)
    return 0;
  long long P = (long long)floor(55556000.0 / (double)a + 0.5);
  if (P < 1)
    P = 1;
  long long pct = (277780 / P + 5) / 10;
  if (pct <= RULE[0])
    return 0;
  long long b = (long long)RULE[1] * (pct - RULE[0]);
  if (b > CLAMP)
    b = CLAMP;
  return (long)(mdps < 0 ? -b : b);
}

/* the check in the MDJ's counts: the CDJ's 42 of 3240 a turn is 49.8 of 3840, so 50 */
static long gate_counts(void) {
  return (RULE[2] * CPT + 3239) / 3240;
}

/* a steady turn as the driver reports it: dps degrees a second (signed) from 0 to dur us, the counts summed until the
 * driver's sample every 6 ms (phase ph us) and handed to the first read after it */
typedef struct {
  int dps;
  int64_t dur;
  int ph;
  int64_t done;
} push_t;

static int32_t push_read(push_t *p, int64_t t) {
  int64_t s = t < p->ph ? 0 : (t - p->ph) / 6000 * 6000 + p->ph;
  if (s > p->dur)
    s = p->dur;
  if (s < 0)
    s = 0;
  int64_t v = p->dps < 0 ? -(int64_t)p->dps : p->dps, c = v * CPT * s / 360000000;
  if (p->dps < 0)
    c = -c;
  int32_t d = (int32_t)(c - p->done);
  p->done = c;
  return d;
}

static double pct(int32_t q) {
  return q * 100.0 / 65536.0;
}

/* [1]: a steady turn of 1 s, read every 1 ms; the bend over 0.2-0.99 s (its mean, smallest and largest), six phases of
 * the sample; *steps 0 if a read's bend was not a whole number of 0.12 % steps */
static void steady(int dps, double *mean, double *mn, double *mx, int *any, int *steps) {
  double sum = 0;
  long n = 0;
  *mn = 1e9;
  *mx = -1e9;
  *any = 0;
  for (int ph = 0; ph < 6000; ph += 1000) {
    mdj_nudge_t g;
    memset(&g, 0, sizeof g);
    push_t p = {dps, 1000000, ph, 0};
    for (int64_t t = 1000; t <= 1300000; t += 1000) {
      mdj_nudge_read(&g, push_read(&p, t), 1000);
      int32_t b = mdj_nudge_bend_q16(&g, g.now, CPT);
      if (b)
        *any = 1;
      long k = lround(b * 10000.0 / 65536.0 / RULE[1]);
      if (b != (int32_t)lround(k * RULE[1] * 65536.0 / 10000.0))
        *steps = 0;
      if (t >= 200000 && t <= 990000) {
        double v = pct(b);
        sum += v;
        n++;
        if (v < *mn)
          *mn = v;
        if (v > *mx)
          *mx = v;
      }
    }
  }
  *mean = sum / n;
}

/* [2]: a push read every 1 ms from `off` us of the nudge's clock (zero reads before it); the first read that bends, and
 * the first read at or after the end of the first BLOCK whose counts (by when they were read) came to the check, from
 * the counts fed here */
static void engage(int dps, int64_t dur, int64_t off, int64_t until, int64_t *te, int64_t *tg, int64_t *tf) {
  mdj_nudge_t g;
  memset(&g, 0, sizeof g);
  if (off)
    mdj_nudge_read(&g, 0, off);
  push_t p = {dps, dur, 0, 0};
  int64_t blk = off / BLOCK, sum = 0, open_at = -1;
  *te = -1;
  *tg = -1;
  *tf = -1;
  for (int64_t t = 1000; t <= until; t += 1000) {
    int64_t now = off + t;
    int32_t c = push_read(&p, t);
    if (c && *tf < 0)
      *tf = now;
    if (now / BLOCK != blk) {
      if (open_at < 0 && (sum < 0 ? -sum : sum) >= gate_counts() && now / BLOCK == blk + 1)
        open_at = (blk + 1) * BLOCK;
      blk = now / BLOCK;
      sum = 0;
    }
    sum += c;
    mdj_nudge_read(&g, c, 1000);
    if (*tg < 0 && open_at >= 0 && now >= open_at)
      *tg = now;
    if (*te < 0 && mdj_nudge_bend_q16(&g, g.now, CPT))
      *te = now;
  }
}

/* [3], [4], [6]: a deck on a sine (or silence), 44.1 kHz, playing; reads every 1 ms of a push and 256-frame blocks as
 * the audio thread renders them */
static int16_t *g_src;
static uint32_t g_F;

static void make_sine(double hz) {
  g_F = RATE * 20;
  g_src = malloc((size_t)g_F * 4);
  for (uint32_t i = 0; i < g_F; i++) {
    int v = (int)lrint(0.5 * sin(2 * M_PI * hz * i / RATE) * 32767);
    g_src[i * 2] = g_src[i * 2 + 1] = (int16_t)v;
  }
}

static mdj_deck_t *new_deck(int vinyl, int mt) {
  mdj_grid_t g = {0, 0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, g_src, g_F, RATE, g);
  d->ticks_per_rev = CPT;
  d->vinyl = vinyl;
  d->quantize = 0;
  mdj_clock_seek(&d->clk, 2 * RATE);
  d->clk.playing = 1;
  if (mt)
    mdj_master_tempo(d, 1);
  return d;
}

static void set_pitch(mdj_deck_t *d, double pct_) {
  d->clk.pitch_q16 = (int32_t)lround(65536.0 * (1.0 + pct_ / 100.0));
  mdj_clock_update_rate(&d->clk);
}

static void free_deck(mdj_deck_t *d) {
  mdj_deck_free(d);
  free(d);
}

/* run: the push p read every 1 ms (touched: the touch line's level; reads stop at t_reads), the deck rendered in
 * 256-frame blocks up to t_end; the output's left channel kept from out_from (frames) into o (cap frames), the clock's
 * position and the frame heard at frames at_a and at_b; SEARCH pressed forward at search_at us (0: never) */
typedef struct {
  int16_t *o;
  uint32_t cap, n, from;
  int64_t pos_a, pos_b, at_a, at_b, heard_a, heard_b, search_at;
  int32_t nudge_max, nudge_any_touched;
} run_t;

static void run(mdj_deck_t *d, push_t *p, int touched, int64_t t_reads, int64_t t_end, run_t *r) {
  int16_t b[256 * 2];
  uint64_t fr = 0;
  int64_t t = 0;
  while (t < t_end) {
    t += 1000;
    if (r->search_at && t == r->search_at)
      mdj_search(d, 1);
    if (t <= t_reads) {
      int32_t c = push_read(p, t);
      if (touched != d->touched)
        mdj_jog(d, 0, 1000, touched);
      mdj_deck_nudge_read(d, c, 1000);
      if (d->nudge_q16 > r->nudge_max)
        r->nudge_max = d->nudge_q16;
      if (touched && d->nudge_q16)
        r->nudge_any_touched = 1;
    }
    while ((int64_t)(fr * 1000000 / RATE) < t) {
      if (fr == (uint64_t)r->at_a) {
        r->pos_a = d->clk.pos;
        r->heard_a = mdj_deck_heard_pos(d);
      }
      if (fr == (uint64_t)r->at_b) {
        r->pos_b = d->clk.pos;
        r->heard_b = mdj_deck_heard_pos(d);
      }
      mdj_deck_render(d, b, 256);
      for (int i = 0; i < 256; i++)
        if (fr + i >= r->from && r->n < r->cap)
          r->o[r->n++] = b[i * 2];
      fr += 256;
    }
  }
}

static void window(run_t *r, double a_s, double b_s) {
  r->at_a = (int64_t)(RATE * a_s);
  r->at_b = (int64_t)(RATE * b_s);
  r->at_a -= r->at_a % 256;
  r->at_b -= r->at_b % 256;
}

static double clock_ratio(const run_t *r) {
  return (double)(r->pos_b - r->pos_a) / 4294967296.0 / (double)(r->at_b - r->at_a);
}

static double heard_ratio(const run_t *r) {
  return (double)(r->heard_b - r->heard_a) / (double)(r->at_b - r->at_a);
}

/* the frequency of a sine from its rising zero crossings (each placed between its two samples) */
static double freq(const int16_t *o, uint32_t n) {
  double first = -1, last = -1;
  long k = 0;
  for (uint32_t i = 0; i + 1 < n; i++)
    if (o[i] < 0 && o[i + 1] >= 0) {
      double x = i + (double)-o[i] / (double)(o[i + 1] - o[i]);
      if (first < 0)
        first = x;
      last = x;
      k++;
    }
  return k > 1 ? (k - 1) * (double)RATE / (last - first) : 0;
}

/* a deck at `pitch_pct` (keylock `mt`) pushed at dps for 1.5 s: the clock's rate and the frame heard's over 0.4-1.4
 * s */
static void pushed_rate(double pitch_pct, int mt, int dps, double *clock, double *heard) {
  mdj_deck_t *d = new_deck(1, mt);
  set_pitch(d, pitch_pct);
  push_t p = {dps, 1500000, 0, 0};
  run_t r;
  memset(&r, 0, sizeof r);
  window(&r, 0.4, 1.4);
  run(d, &p, 0, 2000000, 1500000, &r);
  *clock = clock_ratio(&r);
  *heard = heard_ratio(&r);
  free_deck(d);
}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;
  setvbuf(stdout, 0, _IOLBF, 0);
  signal(SIGALRM, on_alarm);
  alarm(120);
  printf("[1] the rule, and its table (a steady turn of 1 s, its count every 6 ms, read every 1 ms; six phases)\n");
  {
    /* (P 545, 550, 551, 556, the dead zone, the clamp) */
    static const struct {
      long long mdps;
      long x100;
    } CDJ[] = {/* REPORT §2 (MAIN's bend, every repeat) and RECHECK (the P-level sweep, the clamp) */
               {110000, 60},   {135000, 204},  {180000, 480},  {270000, 1020}, {360000, 1560},
               {540000, 2640}, {720000, 3732}, {101937, 12},   {101007, 12},   {100828, 0},
               {99921, 0},     {100000, 0},    {805000, 4200}, {1000000, 4200}};

    int cdj_ok = 1;
    for (unsigned i = 0; i < sizeof CDJ / sizeof CDJ[0]; i++)
      for (int s = -1; s <= 1; s += 2)
        if (mdj_nudge_cdj_x100(s * CDJ[i].mdps) != s * CDJ[i].x100) {
          cdj_ok = 0;
          printf("  (%lld mdps: %d, the CDJ's %ld)\n", s * CDJ[i].mdps, mdj_nudge_cdj_x100(s * CDJ[i].mdps),
                 s * CDJ[i].x100);
        }
    CHECK(
        cdj_ok,
        "the CDJ's measured points, both ways: 110 -> 0.60 %%, 135 -> 2.04, 180 -> 4.80, 270 -> 10.20, 360 -> 15.60, 540 -> 26.40, 720 -> 37.32 (REPORT §2); P 545-550 -> 0.12, P 551-556 and 100 -> 0 (RECHECK); 805 and 1000 -> 42 (the clamp)");
    int rule_ok = 1;
    long bad = 0;
    for (long long m = -1500000; m <= 1500000; m += 125)
      if (mdj_nudge_cdj_x100(m) != rule_x100(m)) {
        rule_ok = 0;
        bad = (long)m;
      }
    CHECK(
        rule_ok,
        "the rule at every eighth of a degree a second from -1500 to 1500: the firmware's integer rounding of P and of the percentage, the step over the zero, the clamp (%ld)",
        bad);
  }
  {
    static const int T[12] = {0, 50, 90, 97, 110, 135, 180, 270, 360, 540, 720, 1000};
    int steady_ok = 1, steps = 1;
    double worst_spread = 0;
    {
      int dead_ok = 1, slope_ok = 1, cap_ok = 1, sign_ok = 1;
      double worst = 0;
      int zero_dps = RULE[0] * 2;
      printf("  the CDJ's rule:");
      for (int i = 0; i < 12; i++) {
        int v = T[i];
        double m, mn, mx;
        int any;
        steady(v, &m, &mn, &mx, &any, &steps);
        double w = rule_x100((long long)v * 1000) / 100.0;
        printf(" %d->%.2f", v, m);
        /* (under the zero, the speed's own jitter aside: never a bend) */
        if (v <= zero_dps - 3) {
          if (any)
            dead_ok = 0;
          continue;
        }
        if (fabs(m - w) > 0.1) {
          if (w >= CLAMP / 100.0)
            cap_ok = 0;
          else
            slope_ok = 0;
        }
        if (fabs(m - w) > worst)
          worst = fabs(m - w);
        if (w > 0 && w < CLAMP / 100.0 && mx - mn > 0.6)
          steady_ok = 0;
        if (w > 0 && w < CLAMP / 100.0 && mx - mn > worst_spread)
          worst_spread = mx - mn;
        if (w > 0) {
          double mn2, mx2, m2;
          steady(-v, &m2, &mn2, &mx2, &any, &steps);
          if (fabs(m2 + m) > 0.02)
            sign_ok = 0;
        }
      }
      printf("\n");
      CHECK(dead_ok, "no bend at any read up to 3 degrees a second under its zero (%d degrees a second: %d %%)",
            zero_dps, RULE[0]);
      CHECK(
          slope_ok,
          "the mean bend the rule's at every speed within 0.1 points (worst %.3f): the CDJ's 110 -> 0.6, 135 -> 2.04, 180 -> 4.8, 270 -> 10.2, 360 -> 15.6, 540 -> 26.4, 720 -> 37.32",
          worst);
      CHECK(sign_ok, "a turn back bends back as much (every speed, within 0.02 points)");
      CHECK(cap_ok, "at most 42 %% (the CDJ's clamp to the tempo +-42 %%)");
    }
    CHECK(steps, "every read's bend a whole number of 0.12 %% steps, one for each whole percent of platter speed");
    CHECK(
        steady_ok,
        "read by read the bend stays within 0.6 points while the turn is steady (the widest spread %.3f: one count in the 20 ms window)",
        worst_spread);
  }

  printf("[2] the engage and the release\n");
  {
    static const int E[4] = {135, 180, 270, 360};
    int ok_a = 1;
    double sum[4] = {0};
    for (int k = 0; k < 4; k++)
      for (int64_t off = 0; off < BLOCK; off += BLOCK / 6) {
        int64_t te, tg, tf;
        engage(E[k], 1000000, off, 400000, &te, &tg, &tf);
        if (!(te > 0 && te == tg)) {
          ok_a = 0;
          printf("  (at %d, the block's phase %lld ms: the first bend at %lld, the check at %lld)\n", E[k],
                 (long long)off / 1000, (long long)te, (long long)tg);
        }
        sum[k] += (te - tf) / 1000.0;
      }
    printf(
        "  the first bend after the push's first count, the mean over the block's six phases: at 135 %.1f ms, 180 %.1f, 270 %.1f, 360 %.1f (the CDJ's 17-89, a median 51)\n",
        sum[0] / 6, sum[1] / 6, sum[2] / 6, sum[3] / 6);
    CHECK(
        ok_a,
        "135-360 degrees a second, six phases of the block: the first bend exactly at the first read after the end of the first fixed 60 ms block whose counts came to 50 (the CDJ's 42 of 3240 a turn)");
    int64_t te1, tg1, te2, tg2, tf;
    engage(300, 24000, 47000, 300000, &te1, &tg1, &tf);
    engage(300, 24000, 30000, 300000, &te2, &tg2, &tf);
    CHECK(
        te1 < 0 && tg1 < 0 && te2 == 60000 && tg2 == 60000,
        "a push of 7.6 degrees at 300 degrees a second (76 counts in 24 ms): split by a block's end, 38 and 38, it never bends (a sliding 60 ms check would, test player 6b's first build: 76 of 51); inside one block it bends at the block's end (%lld ms)",
        (long long)te2 / 1000);
    int never = 1;
    for (int k = 0; k < 2; k++) {
      mdj_nudge_t g;
      memset(&g, 0, sizeof g);
      /* 4.2 and 2.7 degrees at 300 a second */
      push_t p = {300, k ? 9000 : 14000, 0, 0};
      for (int64_t t = 1000; t <= 300000; t += 1000) {
        mdj_nudge_read(&g, push_read(&p, t), 1000);
        if (mdj_nudge_bend_q16(&g, g.now, CPT))
          never = 0;
      }
    }
    CHECK(never, "a quick push of 4.2 or 2.7 degrees, at 300 degrees a second, never bends: the movement check");
    mdj_nudge_t g;
    memset(&g, 0, sizeof g);
    push_t p = {270, 996000, 0, 0};
    int64_t last = 0, zero = -1;
    int32_t steady_b = 0, held = 1, tail = 0;
    for (int64_t t = 1000; t <= 1400000; t += 1000) {
      int32_t c = push_read(&p, t);
      if (c)
        last = t;
      mdj_nudge_read(&g, c, 1000);
      int32_t b = mdj_nudge_bend_q16(&g, g.now, CPT);
      if (t == 900000)
        steady_b = b;
      if (t > 996000 && t <= last + 8000 && abs(b - steady_b) > 400)
        held = 0;
      if (t > 996000 && zero < 0 && b == 0)
        zero = t;
      if (zero > 0 && b)
        tail = 1;
    }
    CHECK(held, "after the last count the bend holds while the next one is not yet late (8 ms): %.2f %%",
          pct(steady_b));
    CHECK(
        zero > 0 && zero - last <= 28000 && zero - last > 8000,
        "then it falls to 0 at %lld ms after the last count (at most 28: the CDJ's a median 24, 0-60), no sooner than a count is late",
        (long long)(zero - last) / 1000);
    CHECK(!tail, "and stays exactly 0 for the 0.4 s after (no tail)");
    /* the check's threshold: the first block holds `first` counts (7 every 6 ms from 18 ms, the last read one more or
     * not), then the platter turns on at the same 7 every 6 ms; the first read of the next block bends only if the
     * first block's came to the check */
    int thr_ok = 1;
    for (int extra = 0; extra <= 1; extra++) {
      long want_n = gate_counts() - 1 + extra;
      mdj_nudge_t h;
      memset(&h, 0, sizeof h);
      long got_n = 0;
      int bent60 = 0;
      for (int64_t t = 1000; t <= 119000; t += 1000) {
        int32_t c = 0;
        if (t < BLOCK) {
          if (t >= 18000 && t % 6000 == 0 && got_n < want_n) {
            c = (int32_t)(want_n - got_n < 7 ? want_n - got_n : 7);
            if (t == 54000)
              c = (int32_t)(want_n - got_n);
          }
        } else if (t % 6000 == 0)
          c = 7;
        if (t < BLOCK)
          got_n += c;
        mdj_nudge_read(&h, c, 1000);
        if (t >= BLOCK && mdj_nudge_bend_q16(&h, h.now, CPT))
          bent60 = 1;
      }
      if (got_n != want_n || bent60 != extra) {
        thr_ok = 0;
        printf("  (%ld counts in the first block: %s)\n", got_n, bent60 ? "bent" : "no bend");
      }
    }
    CHECK(
        thr_ok,
        "the check's threshold: a block of %ld counts opens it, of %ld not (the CDJ's 42 of 3240 a turn, 49.8 of 3840)",
        gate_counts(), gate_counts() - 1);
    /* the blocks run on through a pause in the counts (the CDJ's decoder does): a push to 100 ms, no counts for 65 ms
     * (its history let go after 60), a push again from 165 ms; the last whole block saw the first push, so the second
     * bends from its second count (177 ms), before the block it began in has ended (180) */
    {
      mdj_nudge_t h;
      memset(&h, 0, sizeof h);
      push_t a = {270, 100000, 0, 0}, b2 = {270, 1000000, 0, 0};
      int64_t first2 = -1;
      for (int64_t t = 1000; t <= 260000; t += 1000) {
        int32_t c = t <= 120000 ? push_read(&a, t) : t >= 165000 ? push_read(&b2, t - 165000) : 0;
        mdj_nudge_read(&h, c, 1000);
        mdj_nudge_expire(&h, h.now); /* (as the deck looks: its history let go 60 ms after the last count) */
        if (t >= 165000 && first2 < 0 && mdj_nudge_bend_q16(&h, h.now, CPT))
          first2 = t;
      }
      /* reads away for 130 ms (a stall) while the platter turns on: the counts it turned come with the first read after
       * it, into the block that read falls in; the blocks between saw no read, so the bend waits for the end of that
       * one (360 ms), not at once (330) */
      mdj_nudge_t k;
      memset(&k, 0, sizeof k);
      push_t c3 = {270, 2000000, 0, 0};
      int64_t first3 = -1;
      for (int64_t t = 1000; t <= 500000; t += 1000) {
        if (t > 200000 && t < 330000)
          continue;
        mdj_nudge_read(&k, push_read(&c3, t), t == 330000 ? 130000 : 1000);
        if (t >= 330000 && first3 < 0 && mdj_nudge_bend_q16(&k, k.now, CPT))
          first3 = t;
      }
      CHECK(
          first2 == 177000 && first3 == 360000,
          "the blocks run on through a pause in the counts, as the CDJ's decoder does: after 65 ms without counts a second push bends from its second count (%lld ms, before its block ends); reads away 130 ms: the counts after them bend from the end of the block they fall in (%lld ms), the blocks between having seen no read",
          (long long)first2 / 1000, (long long)first3 / 1000);
    }
    /* the check takes the counter's change, with its sign: a tremble of 30 counts forward and 30 back inside the first
     * block (fast, 3 a millisecond) changes nothing, so a push in the next block bends only from that block's end (120
     * ms); 60 counts one way would open it at 60 */
    {
      int64_t fb[2] = {-1, -1};
      for (int k = 0; k < 2; k++) {
        mdj_nudge_t h;
        memset(&h, 0, sizeof h);
        push_t p2 = {270, 1000000, 0, 0};
        for (int64_t t = 1000; t <= 200000; t += 1000) {
          int32_t c = 0;
          if (t > 10000 && t <= 20000)
            c = 3;
          else if (t > 30000 && t <= 40000)
            c = k ? 3 : -3;
          else if (t > BLOCK)
            c = push_read(&p2, t - BLOCK);
          mdj_nudge_read(&h, c, 1000);
          mdj_nudge_expire(&h, h.now);
          if (fb[k] < 0 && mdj_nudge_bend_q16(&h, h.now, CPT))
            fb[k] = t;
        }
      }
      CHECK(
          fb[0] == 120000 && fb[1] >= BLOCK && fb[1] < 120000,
          "the check takes the counter's change with its sign: a tremble of 30 counts forward and 30 back in one block opens nothing (the next block's push bends from %lld ms, its own end), 60 forward would (%lld ms)",
          (long long)fb[0] / 1000, (long long)fb[1] / 1000);
    }
  }

  printf("[3] the deck\n");
  {
    make_sine(1000.0);
    mdj_deck_t *d = new_deck(1, 0);
    push_t p = {270, 1500000, 0, 0};
    run_t r;
    memset(&r, 0, sizeof r);
    /* 0.4-1.4 s: steady */
    window(&r, 0.4, 1.4);
    run(d, &p, 0, 2000000, 2000000, &r);
    double ratio = clock_ratio(&r);
    CHECK(fabs(ratio - 1.102) < 0.002,
          "VINYL mode, the rim pushed at 270 degrees a second: the track runs at %.4fx (1.102, the bend's 10.20 %%)",
          ratio);
    CHECK(d->nudge_q16 == 0 && d->clk.jog_q16 == 65536,
          "half a second after the push: the nudge 0 and the rate exactly 1.0 (no tail)");
    free_deck(d);
    d = new_deck(1, 0);
    push_t p2 = {270, 1500000, 0, 0};
    memset(&r, 0, sizeof r);
    run(d, &p2, 1, 1500000, 1600000, &r);
    int vin_touch = !r.nudge_any_touched;
    free_deck(d);
    d = new_deck(0, 0);
    push_t p3 = {270, 1500000, 0, 0};
    memset(&r, 0, sizeof r);
    window(&r, 0.4, 1.4);
    run(d, &p3, 1, 2000000, 2000000, &r);
    double ratio_cdj = clock_ratio(&r);
    free_deck(d);
    CHECK(vin_touch && fabs(ratio_cdj - 1.102) < 0.002,
          "the top under the hand: no nudge in VINYL mode (the scratch's), in CDJ mode the same push nudges (%.4fx)",
          ratio_cdj);
    d = new_deck(1, 0);
    d->clk.playing = 0;
    push_t p4 = {270, 500000, 0, 0};
    memset(&r, 0, sizeof r);
    run(d, &p4, 0, 600000, 600000, &r);
    CHECK(r.nudge_max == 0, "a paused deck: no nudge (the frame search's counts, mdj_jog)");
    free_deck(d);
    /* a grab while the platter turns, the hand off again and the platter turning on: the nudge starts afresh after the
     * release — as a reference fed nothing but the time until then (the same blocks); a grab of 0.3 s and one of 20 ms
     * (the block before it saw the push). At 180 degrees a second, 0.9x: since test player 6c a let-go faster than the
     * tempo is a coast, the CDJ's (backspin_test), and slower plays on at once */
    int64_t first[2] = {-1, -1}, first_ref[2] = {-1, -1};
    static const int64_t G0[2] = {300000, 580000};
    for (int k = 0; k < 2; k++) {
      d = new_deck(1, 0);
      mdj_nudge_t ref;
      memset(&ref, 0, sizeof ref);
      push_t p5 = {180, 2000000, 0, 0}, p5r = {180, 2000000, 0, 0};
      int16_t b[256 * 2];
      uint64_t fr = 0;
      for (int64_t t = 1000; t <= 900000; t += 1000) {
        int touch = t > G0[k] && t <= 600000;
        int32_t c = push_read(&p5, t), cr = push_read(&p5r, t);
        if (touch != d->touched)
          mdj_jog(d, 0, 1000, touch);
        mdj_deck_nudge_read(d, c, 1000);
        mdj_nudge_read(&ref, t > 600000 ? cr : 0, 1000);
        if (t > 600000) {
          if (first_ref[k] < 0 && mdj_nudge_bend_q16(&ref, ref.now, CPT))
            first_ref[k] = t;
          if (first[k] < 0 && d->nudge_q16)
            first[k] = t;
        }
        while ((int64_t)(fr * 1000000 / RATE) < t) {
          mdj_deck_render(d, b, 256);
          fr += 256;
        }
      }
      free_deck(d);
    }
    CHECK(
        first[0] > 600000 && first[0] == first_ref[0] && first[1] > 600000 && first[1] == first_ref[1],
        "after a grab of 0.3 s or of 20 ms the nudge starts afresh at the release (the platter at 0.9x: played on at once): its first bend %lld and %lld ms after it, as a push from still (the scratch's counts are no nudge, and the blocks' counts go with them)",
        (long long)(first[0] - 600000) / 1000, (long long)(first[1] - 600000) / 1000);
    /* no read after the push: the render's own clock ends it */
    d = new_deck(1, 0);
    push_t p6 = {270, 600000, 0, 0};
    int64_t lastc = 0;
    int16_t b[256 * 2];
    uint64_t fr = 0;
    int64_t zero_at = -1;
    for (int64_t t = 1000; t <= 900000; t += 1000) {
      /* (reads only during the push) */
      if (t <= 600000) {
        int32_t c = push_read(&p6, t);
        if (c)
          lastc = t;
        mdj_deck_nudge_read(d, c, 1000);
      }
      while ((int64_t)(fr * 1000000 / RATE) < t) {
        mdj_deck_render(d, b, 256);
        fr += 256;
        if (t > 600000 && zero_at < 0 && d->nudge_q16 == 0 && d->clk.jog_q16 == 65536)
          zero_at = (int64_t)(fr * 1000000 / RATE);
      }
    }
    CHECK(
        zero_at > 0 && zero_at - lastc <= 28000 + 6000,
        "no read after the push: the render's clock ends the nudge %lld ms after the last count (28 and a block at most), the rate exactly 1.0",
        (long long)(zero_at - lastc) / 1000);
    free_deck(d);
    /* the bend added to the tempo (RECHECK: a fixed share of nominal speed at any tempo) */
    double up, dn, x;
    pushed_rate(6, 0, 270, &up, &x);
    pushed_rate(-6, 0, 270, &dn, &x);
    CHECK(
        fabs(up - 1.162) < 0.002 && fabs(dn - 1.042) < 0.002,
        "the tempo at +6 %% and -6 %%, the same push: the track runs at %.4fx and %.4fx, the tempo plus 0.102 (1.162, 1.042; scaled by the tempo it would be 1.168 and 1.036)",
        up, dn);
    double c0, c80, cm80;
    pushed_rate(0, 0, 1000, &c0, &x);
    pushed_rate(80, 0, 1000, &c80, &x);
    pushed_rate(-80, 0, -1000, &cm80, &x);
    CHECK(
        fabs(c0 - 1.42) < 0.002 && fabs(c80 - 2.0) < 0.002 && fabs(cm80) < 0.002,
        "1000 degrees a second: %.4fx at 0 %% (the clamp, 42 %%); at +80 %% %.4fx (the sum's clamp, +100 %%: not 2.22); backwards at -80 %% %.4fx (-100 %%: the deck stands)",
        c0, c80, cm80);
    free(g_src);
  }

  printf("[4] the keylock: a 1 kHz sine at a 10.2 %% nudge (DECISIONS Q155)\n");
  {
    make_sine(1000.0);
    double f[3], ra[3];
    int16_t *o = malloc((size_t)RATE * 2 * sizeof *o);
    for (int k = 0; k < 3; k++) {
      mdj_deck_t *d = new_deck(1, k != 1);
      push_t p = {k == 2 ? 0 : 270, 2500000, 0, 0};
      run_t r;
      memset(&r, 0, sizeof r);
      r.o = o;
      r.cap = RATE;
      r.from = RATE / 2;
      window(&r, 0.5, 1.5);
      run(d, &p, 0, 2600000, 1600000, &r);
      f[k] = freq(o, r.n);
      ra[k] = clock_ratio(&r);
      free_deck(d);
    }
    printf("  MASTER TEMPO on: %.2f Hz, the clock %.4fx; off: %.2f Hz, %.4fx; on, no nudge: %.2f Hz, %.4fx\n", f[0],
           ra[0], f[1], ra[1], f[2], ra[2]);
    CHECK(fabs(f[0] - 1000.0) < 3.0 && fabs(f[2] - 1000.0) < 3.0,
          "MASTER TEMPO on: the sine comes out at its own frequency, %.2f Hz (no nudge %.2f): the key kept", f[0],
          f[2]);
    {
      double c, h;
      pushed_rate(0, 1, 270, &c, &h);
      CHECK(fabs(h - 1.102) < 0.01,
            "... while the track runs 10.2 %% faster: the frame heard moves %.4fx (the tempo through the stretcher)",
            h);
    }
    CHECK(fabs(f[1] - 1102.0) < 4.0 && fabs(ra[1] - 1.102) < 0.002,
          "MASTER TEMPO off: the rate changes, pitch with tempo (%.2f Hz, %.4fx), as today and as on the CDJ", f[1],
          ra[1]);
    {
      mdj_deck_t *d = new_deck(1, 1);
      set_pitch(d, 6);
      push_t p = {270, 2500000, 0, 0};
      run_t r;
      memset(&r, 0, sizeof r);
      r.o = o;
      r.cap = RATE;
      r.from = RATE / 2;
      window(&r, 0.5, 1.5);
      run(d, &p, 0, 2600000, 1600000, &r);
      double fk = freq(o, r.n), h = heard_ratio(&r);
      free_deck(d);
      CHECK(
          fabs(h - 1.162) < 0.01 && fabs(fk - 1000.0) < 3.0,
          "MASTER TEMPO at +6 %%: the frame heard moves %.4fx (the tempo plus 0.102: 1.162), the sine still at %.2f Hz",
          h, fk);
    }
    free(o);
    free(g_src);
  }

  printf("[5] one level, exactly the CDJ (DECISIONS Q174)\n");
  {
    CHECK(
        MDJ_NUDGE_ZERO_PCT == RULE[0] && MDJ_NUDGE_STEP_X100 == RULE[1] && MDJ_NUDGE_GATE_CDJ == RULE[2] &&
            MDJ_NUDGE_CLAMP_X100 == CLAMP,
        "the header's one rule is the CDJ's: the zero at %d %%, %d hundredths of a percent a percent, the check %d of 3240 counts a block, at most %d.%02d %%",
        MDJ_NUDGE_ZERO_PCT, MDJ_NUDGE_STEP_X100, MDJ_NUDGE_GATE_CDJ, MDJ_NUDGE_CLAMP_X100 / 100,
        MDJ_NUDGE_CLAMP_X100 % 100);
    int gone = 1;
#if defined(MDJ_NUDGE_LEVELS)
    gone = 0;
#endif
    CHECK(
        gone,
        "no level table: test player 6b's MDJ_NUDGE_LEVELS is gone, and the bend and the deck's read take no level (this test calls them without one; the switch's file is gone from the player: sim_nudge.txt)");
  }

  printf("[6] SEARCH held takes no nudge\n");
  {
    make_sine(1000.0);
    double sr[2];
    for (int mt = 0; mt < 2; mt++) {
      mdj_deck_t *d = new_deck(1, mt);
      push_t p = {270, 2000000, 0, 0};
      run_t r;
      memset(&r, 0, sizeof r);
      r.search_at = 300000;
      window(&r, 0.5, 1.5);
      run(d, &p, 0, 2000000, 1600000, &r);
      sr[mt] = heard_ratio(&r);
      free_deck(d);
    }
    CHECK(
        fabs(sr[0] - 4.0) < 0.005 && fabs(sr[1] - 4.0) < 0.05,
        "a playing deck scanning forward while the jog pushes at 270 degrees a second: the frame heard moves 4x, %.4fx without MASTER TEMPO and %.4fx with it (through the stretcher's look-ahead, within 0.05; the nudge in it would make it 4.41x)",
        sr[0], sr[1]);
    free(g_src);
  }

  printf("[7] the bounds\n");
  {
    int32_t got[2];
    for (int s = 0; s < 2; s++) {
      mdj_nudge_t g;
      memset(&g, 0, sizeof g);
      push_t p = {s ? -270 : 270, 300000, 0, 0};
      for (int64_t t = 1000; t <= 300000; t += 1000)
        mdj_nudge_read(&g, push_read(&p, t), 1000);
      mdj_nudge_read(&g, s ? -0x3fffffff : 0x3fffffff, 20000);
      got[s] = mdj_nudge_bend_q16(&g, g.now, CPT);
    }
    CHECK(
        got[0] == 27525 && got[1] == -27525,
        "a read carrying 2^30 - 1 counts after 20 ms away (the reader's waiting sum at its clamp): +42 %% (%.2f), backwards -42 %% (%.2f) — not wrapped round to the other way",
        pct(got[0]), pct(got[1]));
  }

  return verdict();
}
