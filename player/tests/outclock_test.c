/* outclock_test — where the DAC is (mdj_outclock.h, Addendum 55 review finding 4), against a simulated output with
 * ALSA's semantics: a DAC that takes frames from a queue of `periods` x `period` at 44.1 kHz (started at the start
 * threshold, stopped by an underrun); an audio thread that renders a period (some CPU time), then blocks in its write
 * until a period of room frees (and wakes a little late), records the period and publishes after it what DELAY says; a
 * main loop that asks at any moment between two writes — seeing only what was published by then. Every frame written
 * carries the source frame it came from, so the frame at the DAC at any moment is known exactly, and the estimate is
 * held to it. Cases: plain playback at two tempos and four geometries; loops a beat long and shorter than the buffer,
 * wrapping inside a period; jumps with and without the rewind (audio_rewind) giving queued frames back; a thread that
 * wakes up to 10 ms late; an xrun; a track load (another deck generation); the lead (how long a seek made now takes to
 * be heard). The old constant ((periods - 1/2) periods behind the render) is measured too. [9]: the times the output
 * clock is given run slow, as the unit's kernel clock does (mdj_tclk.h; FINDINGS Addendum 100 §3).
 *   outclock_test   -> "PASSED: 0 failure(s)"; exit code 1 when a check fails */
#include "common/mdj_outclock.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "check.h"

enum { RATE = 44100, MAXF = 1 << 22, MAXP = 2048 };

static uint64_t rng = 0x9e3779b97f4a7c15ull;

static double rnd(void) {
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return (double)(rng >> 11) / 9007199254740992.0;
}

static int64_t src_of[MAXF]; /* every frame ever written (index = ALSA's appl position): its source frame */

typedef struct {
  /* the DAC plays frame played_base + (t - t_base) x RATE, while it has frames */
  unsigned P, periods, B;
  int64_t appended, played_base;
  double t_base;
  int running;
  /* the deck */
  double pos;
  int32_t sf;
  int loop;
  uint32_t ls, le;
  uint32_t gen;
  double seek_to;
  int has_seek;
  int rewind;
  mdj_oc_t oc;
  /* the audio thread's clock (us) */
  double t;
  int xruns;
  /* the period in hand */
  uint32_t blk[MAXP];
  uint32_t h0;
  int32_t bsf;
  int bloop;
  uint32_t bls, ble, bgen;
  double t_done;
  /* the kernel's clock: its share of true time; the frames of a kernel second the output clock is told */
  double runs;
  uint32_t rate;
} sim_t;

/* a true time as the kernel's clock shows it */
static int64_t kernel_us(const sim_t *s, double t) {
  return (int64_t)(t * s->runs);
}

static int64_t played_at(const sim_t *s, double t) {
  if (!s->running)
    return s->played_base;
  int64_t p = s->played_base + (int64_t)floor((t - s->t_base) * RATE / 1e6);
  return p > s->appended ? s->appended : p;
}

static int64_t queued_at(const sim_t *s, double t) {
  return s->appended - played_at(s, t);
}

/* the source frame at the DAC */
static int64_t truth_at(const sim_t *s, double t) {
  int64_t p = played_at(s, t);
  if (!s->running || p >= s->appended)
    return -1;
  return src_of[p];
}

static void sim_init(sim_t *s, unsigned P, unsigned periods) {
  memset(s, 0, sizeof *s);
  s->P = P;
  s->periods = periods;
  s->B = P * periods;
  s->sf = 65536;
  s->pos = 100000;
  s->t = 1e6;
  s->gen = 1;
  s->runs = 1;
  s->rate = RATE;
  mdj_oc_reset(&s->oc, 0);
}

/* the audio thread renders the next period (the deck under the lock, a seek made before this moment applied) and waits
 * in its write: returns when the write will complete (s->t_done); nothing is published yet */
static void sim_begin(sim_t *s, double late_us) {
  int jumped = s->has_seek;
  if (s->has_seek) {
    s->pos = s->seek_to;
    s->has_seek = 0;
  }
  s->h0 = (uint32_t)floor(s->pos);
  s->bsf = s->sf;
  s->bloop = s->loop;
  s->bls = s->ls;
  s->ble = s->le;
  s->bgen = s->gen;
  /* the render: a loop wraps keeping the overshoot */
  for (unsigned i = 0; i < s->P; i++) {
    s->blk[i] = (uint32_t)floor(s->pos);
    s->pos += s->sf / 65536.0;
    if (s->loop && s->pos >= s->le)
      s->pos -= (s->le - s->ls);
  }
  double t = s->t + 150 + rnd() * 1200; /* its CPU time */
  if (jumped && s->rewind && s->running) {
    /* after the render, with the margin of app_au_take_back (app_auout.h) */
    int64_t q = queued_at(s, t), margin = s->P + s->P / 2;
    if (s->periods > 3 && (int64_t)(s->periods - 2) * s->P > margin)
      margin = (int64_t)(s->periods - 2) * s->P;
    if (q > margin) {
      int64_t r = q - margin;
      s->appended -= r;
      mdj_oc_rewound(&s->oc, (uint32_t)r);
    }
  }
  /* blocked until a period of room, then woken */
  if (s->running && queued_at(s, t) > (int64_t)(s->B - s->P)) {
    int64_t need = queued_at(s, t) - (int64_t)(s->B - s->P);
    t = s->t_base + ((double)(played_at(s, t) + need - s->played_base)) * 1e6 / RATE;
    t += 20 + rnd() * 250;
  }
  s->t_done = t + late_us;
}

/* the write completes: the frames enter the queue (after an underrun: recovered, the DAC restarts at the start
 * threshold), the period is recorded and DELAY published */
static void sim_commit(sim_t *s) {
  s->t = s->t_done;
  if (s->running && queued_at(s, s->t) <= 0) {
    s->xruns++;
    s->running = 0;
    s->played_base = s->appended;
    mdj_oc_reset(&s->oc, s->periods);
  }
  for (unsigned i = 0; i < s->P; i++)
    src_of[s->appended++] = s->blk[i];
  if (!s->running && queued_at(s, s->t) >= (int64_t)(s->B - s->P)) {
    s->running = 1;
    s->t_base = s->t;
    s->played_base = s->appended - queued_at(s, s->t);
  }
  mdj_oc_block(&s->oc, s->h0, s->bsf, s->P, s->bloop, s->bls, s->ble, s->bgen);
  mdj_oc_written(&s->oc, queued_at(s, s->t), s->P, kernel_us(s, s->t));
}

static void sim_period(sim_t *s, double late) {
  sim_begin(s, late);
  sim_commit(s);
}

/* the estimate at time t against the truth, in source frames (a loop: the nearer way round); *ok = known. The estimator
 * counts whole microseconds: at the very frame where a jump reaches the DAC it may still say the frame before, so the
 * truth is taken at t and 50 us either side (two frames) and the nearest counts */
static int64_t est_err(sim_t *s, double t, int *ok) {
  uint32_t p = 0;
  *ok = mdj_oc_dac(&s->oc, s->gen, kernel_us(s, t), s->rate, &p);
  int64_t tr = truth_at(s, t);
  if (!*ok || tr < 0) {
    *ok = 0;
    return 0;
  }
  /* (the consumer folds a position extrapolated past the loop's end) */
  if (s->loop && s->le > s->ls && p >= s->le)
    p = s->ls + (p - s->ls) % (s->le - s->ls);
  int64_t best = 0;
  int have = 0;
  for (int k = -1; k <= 1; k++) {
    int64_t x = truth_at(s, t + 50.0 * k);
    if (x < 0)
      continue;
    int64_t e = (int64_t)p - x;
    if (s->loop && s->le > s->ls) {
      int64_t L = s->le - s->ls;
      if (e > L / 2)
        e -= L;
      if (e < -L / 2)
        e += L;
    }
    if (!have || (e < 0 ? -e : e) < (best < 0 ? -best : best)) {
      best = e;
      have = 1;
    }
  }
  return best;
}

/* n periods; between each two writes the main loop asks once, at a random moment; the worst |error| in source frames */
static int64_t run(sim_t *s, int n, double late_p, double late_max, int64_t *n_ok, double *old_mean,
                   double *old_spread) {
  int64_t worst = 0;
  double osum = 0, omin = 1e18, omax = -1e18;
  int64_t on = 0;
  for (int k = 0; k < n; k++) {
    double t0 = s->t;
    sim_begin(s, rnd() < late_p ? rnd() * late_max : 0);
    double tq = t0 + rnd() * (s->t_done - t0);
    int ok;
    int64_t e = est_err(s, tq, &ok);
    if (ok) {
      if (e < 0)
        e = -e;
      if (e > worst)
        worst = e;
      (*n_ok)++;
      if (!s->loop) {
        /* the old constant: the deck's position (this period rendered) minus (periods - 1/2) */
        int64_t tr = truth_at(s, tq);
        double rendered = s->pos;
        double old = rendered - (s->periods - 0.5) * s->P * s->sf / 65536.0, d = (old - (double)tr) * 65536.0 / s->sf;
        osum += d;
        on++;
        if (d < omin)
          omin = d;
        if (d > omax)
          omax = d;
      }
    }
    sim_commit(s);
  }
  if (old_mean)
    *old_mean = on ? osum / on : 0;
  if (old_spread)
    *old_spread = on ? omax - omin : 0;
  return worst;
}

/* the lead: a seek made at a random moment between two writes; the first frame of the new position is heard when the
 * DAC reaches it */
static void lead_case(int *n, int *exact, int64_t *worst) {
  sim_t *s = calloc(1, sizeof *s);
  sim_init(s, 256, 4);
  for (int i = 0; i < 10; i++)
    sim_period(s, 0);
  *n = 0;
  *exact = 0;
  *worst = 0;
  for (int k = 0; k < 300; k++) {
    for (int i = 0; i < 3; i++)
      sim_period(s, 0);
    /* the period in hand was rendered at t0: the seek lands in the next */
    double t0 = s->t;
    sim_begin(s, 0);
    double ts = t0 + rnd() * (s->t_done - t0);
    int64_t lead = mdj_oc_lead(&s->oc, (int64_t)ts, RATE, -1);
    sim_commit(s);
    double to = 4000000.0 + k * 30000.0;
    s->seek_to = to;
    s->has_seek = 1;
    sim_begin(s, 0);
    int64_t first = s->appended + (int64_t)0;
    sim_commit(s);
    /* `first` was where the new period started: it is heard when the DAC reaches it */
    double heard = s->t_base + ((double)(first - s->played_base)) * 1e6 / RATE;
    int64_t truth = (int64_t)llround((heard - ts) * RATE / 1e6);
    if (src_of[first] != (int64_t)floor(to)) {
      printf("        (the new period is not where it was expected)\n");
    }
    if (lead >= 0) {
      (*n)++;
      int64_t e = lead - truth;
      if (e < 0)
        e = -e;
      if (e > *worst)
        *worst = e;
      if (e <= 3)
        (*exact)++;
    }
  }
  free(s);
}

/* [9]: a kernel clock that shows 0.9766 s for a true second, the output clock told `rate` frames for each of its
 * seconds */
static sim_t *slow_unit(uint32_t rate) {
  sim_t *s = calloc(1, sizeof *s);
  sim_init(s, 256, 4);
  s->runs = 32000.0 / 32768.0;
  s->rate = rate;
  for (int i = 0; i < 8; i++)
    sim_period(s, 0);
  return s;
}

/* the worst error, us of kernel time, of when a frame up to 40 ms ahead of the DAC is said to be heard (as the player
 * times its beats) */
static double beat_err(sim_t *s, int n) {
  double worst = 0;
  for (int k = 0; k < n; k++) {
    double t0 = s->t;
    sim_begin(s, 0);
    double tq = t0 + rnd() * (s->t_done - t0);
    mdj_oc_seg_t sg[3];
    int64_t now = kernel_us(s, tq);
    if (mdj_oc_segments(&s->oc, now, s->rate, sg)) {
      int64_t ahead = (int64_t)(rnd() * 0.040 * RATE); /* frames to the beat */
      int64_t due = now + ahead * 1000000 / s->rate;   /* the player's sum */
      double heard = tq + (double)(sg[0].pos + ahead - truth_at(s, tq)) * 1e6 / RATE;
      double e = fabs((double)due - heard * s->runs);
      if (e > worst)
        worst = e;
    }
    sim_commit(s);
  }
  return worst;
}

static void slow_clock(void) {
  printf(
      "[9] the unit's slow kernel clock (0.9766 s for a true second): a kernel second holds 45,158 frames, not 44,100\n");
  sim_t *s = slow_unit(45158);
  int64_t nok = 0;
  int64_t w = run(s, 3000, 0.1, 10000, &nok, 0, 0);
  CHECK(nok > 2900 && w <= 3, "where the DAC is, the writer up to 10 ms late: worst %lld source frames", (long long)w);
  double e = beat_err(s, 3000);
  CHECK(e < 100, "when a beat up to 40 ms ahead is heard: within %.0f us", e);
  free(s);
  s = slow_unit(RATE);
  double raw = beat_err(s, 3000);
  CHECK(raw > 700 && raw < 1100, "told 44,100 instead, up to %.0f us late (what 0.9 ms of the beats' lateness was)",
        raw);
  free(s);
}

int main(void) {
  printf("[1] plain playback, 256 x 4 (the default), the main loop asking at random moments\n");
  {
    sim_t *s = calloc(1, sizeof *s);
    sim_init(s, 256, 4);
    int64_t nok = 0;
    double om = 0, os = 0;
    for (int i = 0; i < 8; i++)
      sim_period(s, 0);
    int64_t w = run(s, 4000, 0, 0, &nok, &om, &os);
    CHECK(nok > 3900 && w <= 3, "x1.0: %lld estimates, worst %lld source frames from the frame at the DAC (%.3f ms)",
          (long long)nok, (long long)w, w * 1000.0 / RATE);
    CHECK(
        om > 0.6 * 256 && om < 1.4 * 256 && os > 0.6 * 256,
        "the old constant (periods - 1/2 behind the render): %.0f frames ahead of the DAC on average (%.1f ms early), a sawtooth of %.0f frames",
        om, om * 1000.0 / RATE, os);
    s->sf = (int32_t)(65536 * 1.062);
    nok = 0;
    w = run(s, 2000, 0, 0, &nok, 0, 0);
    CHECK(nok > 1900 && w <= 3, "+6.2 %%: worst %lld source frames", (long long)w);
    free(s);
  }
  printf("[2] other geometries: 64 x 2, 512 x 8, 2048 x 16\n");
  {
    static const unsigned G[3][2] = {{64, 2}, {512, 8}, {2048, 16}};
    for (int g = 0; g < 3; g++) {
      sim_t *s = calloc(1, sizeof *s);
      sim_init(s, G[g][0], G[g][1]);
      int64_t nok = 0;
      for (unsigned i = 0; i < G[g][1] * 2; i++)
        sim_period(s, 0);
      int64_t w = run(s, 1500, 0, 0, &nok, 0, 0);
      CHECK(nok > 1400 && w <= 3, "%u x %u: worst %lld source frames", G[g][0], G[g][1], (long long)w);
      free(s);
    }
  }
  printf(
      "[3] loops wrapping inside a period: a beat (21533 frames: 122.9 BPM) and 700 frames (shorter than the buffer)\n");
  {
    static const uint32_t L[2] = {21533, 700};
    for (int k = 0; k < 2; k++) {
      sim_t *s = calloc(1, sizeof *s);
      sim_init(s, 256, 4);
      for (int i = 0; i < 8; i++)
        sim_period(s, 0);
      s->loop = 1;
      s->ls = (uint32_t)floor(s->pos) + 300;
      s->le = s->ls + L[k];
      for (int i = 0; i < 8; i++)
        sim_period(s, 0);
      int64_t nok = 0;
      int64_t w = run(s, 3000, 0, 0, &nok, 0, 0);
      CHECK(nok > 2900 && w <= 3,
            "loop of %u frames: worst %lld source frames (folded into the loop as the render wraps)", L[k],
            (long long)w);
      free(s);
    }
  }
  printf("[4] jumps (hot cues) with and without the rewind; a thread that wakes up to 10 ms late\n");
  {
    for (int rw = 0; rw < 2; rw++) {
      sim_t *s = calloc(1, sizeof *s);
      sim_init(s, 256, 4);
      s->rewind = rw;
      for (int i = 0; i < 8; i++)
        sim_period(s, 0);
      int64_t worst = 0, nok = 0;
      for (int k = 0; k < 200; k++) {
        int64_t n = 0;
        int64_t w = run(s, 15, 0.1, 10000, &n, 0, 0);
        nok += n;
        if (w > worst)
          worst = w;
        s->seek_to = 50000 + rnd() * 2000000;
        s->has_seek = 1;
      }
      CHECK(nok > 2500 && worst <= 3 && !s->xruns, "%s: 200 jumps, %lld estimates, worst %lld source frames",
            rw ? "rewind on" : "rewind off", (long long)nok, (long long)worst);
      free(s);
    }
  }
  printf(
      "[5] an xrun (the thread held 40 ms): no position claimed while the queue is not what was recorded, then exact again\n");
  {
    sim_t *s = calloc(1, sizeof *s);
    sim_init(s, 256, 4);
    for (int i = 0; i < 20; i++)
      sim_period(s, 0);
    sim_begin(s, 40000);
    double tmid = s->t_done - 1000;
    int64_t tr = truth_at(s, tmid);
    uint32_t p;
    int dry = mdj_oc_dac(&s->oc, s->gen, (int64_t)tmid, RATE, &p);
    sim_commit(s);
    int after = mdj_oc_dac(&s->oc, s->gen, (int64_t)s->t, RATE, &p);
    for (int i = 0; i < 6; i++)
      sim_period(s, 0);
    int64_t nok = 0;
    int64_t w = run(s, 500, 0, 0, &nok, 0, 0);
    CHECK(
        s->xruns == 1 && tr < 0 && !dry && !after && nok > 450 && w <= 3,
        "one xrun: while the DAC is dry nothing is claimed (%s), nor right after the recovery (%s); then worst %lld source frames",
        dry ? "claimed" : "none", after ? "claimed" : "none", (long long)w);
    free(s);
  }
  printf("[6] a load: the next deck's generation is not placed until its own periods reach the DAC\n");
  {
    sim_t *s = calloc(1, sizeof *s);
    sim_init(s, 256, 4);
    for (int i = 0; i < 10; i++)
      sim_period(s, 0);
    s->gen = 2;
    s->pos = 0;
    sim_period(s, 0);
    uint32_t p;
    int early = mdj_oc_dac(&s->oc, 2, (int64_t)s->t, RATE, &p);
    for (int i = 0; i < 6; i++)
      sim_period(s, 0);
    int later = mdj_oc_dac(&s->oc, 2, (int64_t)s->t, RATE, &p);
    int old = mdj_oc_dac(&s->oc, 1, (int64_t)s->t, RATE, &p);
    CHECK(
        !early && later && !old,
        "right after the load: not placed (the old deck's audio is at the DAC); 6 periods on: placed; the old generation: no longer");
    free(s);
  }
  printf(
      "[7] PLAY after a pause: the paused periods still queued are held, then the DAC moves on from where it stopped\n");
  {
    sim_t *s = calloc(1, sizeof *s);
    sim_init(s, 256, 4);
    for (int i = 0; i < 10; i++)
      sim_period(s, 0);
    /* paused */
    int32_t keep = s->sf;
    s->sf = 0;
    for (int i = 0; i < 10; i++)
      sim_period(s, 0);
    s->sf = keep;
    int64_t nok = 0, worst = 0;
    mdj_oc_seg_t sg[3];
    int nseg = 0, held = 0;
    for (int k = 0; k < 12; k++) {
      double t0 = s->t;
      sim_begin(s, 0);
      for (int r = 0; r < 4; r++) {
        double tq = t0 + (r + 0.5) / 4 * (s->t_done - t0);
        int ok;
        int64_t e = est_err(s, tq, &ok);
        if (ok) {
          nok++;
          if (e < 0)
            e = -e;
          if (e > worst)
            worst = e;
        }
      }
      if (k == 0) {
        nseg = mdj_oc_segments(&s->oc, (int64_t)t0, RATE, sg);
        held = nseg >= 1 && sg[0].sf == 0;
      }
      sim_commit(s);
    }
    CHECK(nok >= 40 && worst <= 3, "through the start: %lld estimates, worst %lld source frames", (long long)nok,
          (long long)worst);
    sim_begin(s, 0);
    sim_commit(s);
    s->sf = 0;
    sim_begin(s, 0);
    sim_commit(s);
    nseg = mdj_oc_segments(&s->oc, (int64_t)s->t, RATE, sg);
    CHECK(
        held && nseg == 2 && sg[0].sf > 0 && sg[1].sf == 0 && sg[0].len > 0,
        "the stretches as the start is queued: holding first; as a pause is queued: moving for %lld frames, then holding",
        (long long)(nseg == 2 ? sg[0].len : -1));
    free(s);
  }
  printf(
      "[8] the lead: a seek made at a random moment is first heard mdj_oc_lead() output frames later (the period in hand goes out first)\n");
  {
    int n, ex;
    int64_t w;
    lead_case(&n, &ex, &w);
    CHECK(n == 300 && ex == n && w <= 3,
          "%d seeks, the lead within 3 frames of when the new position is heard for %d (worst %lld)", n, ex,
          (long long)w);
  }
  slow_clock();
  return verdict();
}
