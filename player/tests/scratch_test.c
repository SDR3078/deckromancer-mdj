/* scratch_test — the scratch feel, measured (FINDINGS Addendum 52). Host only; no hardware.
 *
 * A quantized platter encoder is simulated the way the unit delivers it: the hand's angle theta(t) in revolutions
 * becomes an integer tick count floor(theta * ticks_per_rev), and every 2 ms poll (the player's 500 Hz input loop)
 * hands the deck the tick DELTA since the previous poll (mdj_jog). The deck renders the way the device audio thread
 * does, in 256-frame blocks (5.8 ms). For each block the achieved rate — source frames per output frame, from the clock
 * — is compared with the hand's true velocity (x nominal, 33 1/3 rpm) at the block's middle.
 *
 *   drags     a slow steady pull at 0.25x and 0.10x: rate JITTER (std of the error, % of the speed) and BIAS over the
 *             steady part — the slow-scratch warble; and the PURITY of a 1 kHz tone rendered through it (the tone
 *             should come out as one line at 250 / 100 Hz; everything else is the warble, in dB below the tone)
 *   baby      a 3 Hz back-and-forth of +-0.08 rev for 2 s: LAG between the hand's velocity and the audio's (ms, by
 *             cross-correlation over the blocks) and the position DRIFT at the end (ms of audio: where the audio is vs
 *             where the hand left it — the velocity model integrates its own errors, position tracking cannot drift)
 *   release   the hand comes off at nominal speed: both models return to 1.0x
 * Both scratch models (mdj_deck.h: 0 velocity-per-poll + IIR, 1 position tracking), encoder resolutions 256..4096.
 *
 * The CHECKs pin what the simulation can promise: position tracking never jitters more than the velocity model, never
 * drifts, tracks a 3 Hz baby scratch within a few tens of ms, and both models still stop dead, rewind and resume. The
 * real platter's resolution (one turn under mdj_input_test) picks the row of the table that applies. */
#include "dj/mdj_deck.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "check.h"
#define RATE    44100
#define BLOCK   256
#define POLL_US 2000

static const double RPM = 33.0 + 1.0 / 3.0, REV_S = RPM / 60.0; /* nominal platter revolutions per second */

typedef struct {
  double jitter_pct, bias_pct, coherence_db, lag_ms, drift_ms;
} res_t;

/* theta(t) [rev] and its derivative [rev/s] for the profiles */
/* kind 0: drag at v x nominal (0 -> v over 100 ms); 1: baby scratch */
typedef struct {
  int kind;
  double v;
} prof_t;

#define BABY_S 2.0 /* the baby scratch moves for 2 s, then the hand holds still */

static double theta(const prof_t *p, double t) {
  if (p->kind == 0) {
    double ramp = 0.1;
    if (t < ramp)
      return p->v * REV_S * (t * t / (2 * ramp));
    return p->v * REV_S * (ramp / 2 + (t - ramp));
  }
  if (t > BABY_S)
    t = BABY_S;
  return 0.08 * sin(2 * M_PI * 3.0 * t);
}

static double dtheta(const prof_t *p, double t) {
  if (p->kind == 0) {
    double ramp = 0.1;
    if (t < ramp)
      return p->v * REV_S * (t / ramp);
    return p->v * REV_S;
  }
  if (t > BABY_S)
    return 0;
  return 0.08 * 2 * M_PI * 3.0 * cos(2 * M_PI * 3.0 * t);
}

/* run one profile: returns per-block (true velocity x nominal, achieved rate), the rendered audio, frames rendered */
static int run_profile(mdj_deck_t *d, const prof_t *p, uint32_t tpr, double secs, double *vtrue, double *rate, int cap,
                       int16_t *audio, uint32_t *nframes) {
  d->ticks_per_rev = tpr;
  d->vinyl = 1;
  d->clk.playing = 1;
  long prev_count = 0;
  double t = 0, acc = 0;
  uint32_t rendered = 0;
  int nb = 0;
  int64_t pos_before = d->clk.pos;
  double tblock = 0;
  int polls = (int)(secs * 1e6 / POLL_US);
  for (int k = 0; k <= polls; k++) {
    t = k * POLL_US / 1e6;
    long count = (long)floor(theta(p, t) * tpr);
    int delta = (int)(count - prev_count);
    prev_count = count;
    mdj_jog(d, (int16_t)delta, POLL_US, 1);
    acc += POLL_US * 1e-6 * RATE;
    while (acc >= BLOCK) {
      acc -= BLOCK;
      int16_t buf[BLOCK * 2];
      int64_t p0 = d->clk.pos;
      mdj_deck_render(d, buf, BLOCK);
      int64_t p1 = d->clk.pos;
      double tmid = tblock + BLOCK / 2.0 / RATE;
      tblock += (double)BLOCK / RATE;
      if (nb < cap) {
        vtrue[nb] = dtheta(p, tmid) / REV_S;
        rate[nb] = (double)(p1 - p0) / 4294967296.0 / BLOCK;
        nb++;
      }
      if (audio)
        memcpy(audio + rendered * 2, buf, BLOCK * 4);
      rendered += BLOCK;
    }
  }
  (void)pos_before;
  if (nframes)
    *nframes = rendered;
  return nb;
}

static void tune(mdj_deck_t *d) {
  const char *e;
  if ((e = getenv("SC_K")))
    d->sc_window = (uint32_t)atoi(e);
  if ((e = getenv("SC_TAUMAX")))
    d->sc_tau_max_us = (uint32_t)atoi(e) * 1000;
  if ((e = getenv("SC_CORR")))
    d->sc_corr_us = (uint32_t)atoi(e) * 1000;
  if ((e = getenv("SC_TAUMIN")))
    d->sc_tau_us = (uint32_t)atoi(e) * 1000;
}

static res_t measure(int model, uint32_t tpr, const int16_t *src, uint32_t F) {
  res_t r;
  memset(&r, 0, sizeof r);
  mdj_grid_t g = {0, 0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  static double vt[4096], ra[4096];
  static int16_t audio[RATE * 3 * 2];
  /* [drag 0.25x] jitter, bias, tone coherence over the steady part (0.4 .. 1.2 s) */
  {
    mdj_deck_init(d, src, F, RATE, g);
    d->scratch_model = model;
    tune(d);
    mdj_clock_seek(&d->clk, 10 * RATE);
    d->quantize = 0;
    mdj_jog(d, 0, POLL_US, 0); /* a poll before the grab: the model sees the touch transition */
    prof_t p = {0, 0.25};
    uint32_t nf = 0;
    int nb = run_profile(d, &p, tpr, 1.2, vt, ra, 4096, audio, &nf);
    double se = 0, sb = 0, n = 0;
    int b0 = (int)(0.4 * RATE / BLOCK);
    for (int i = b0; i < nb; i++) {
      double e = (ra[i] - vt[i]) / p.v;
      sb += e;
      se += e * e;
      n++;
    }
    double mean = sb / n;
    r.bias_pct = mean * 100;
    r.jitter_pct = sqrt(se / n - mean * mean) * 100;
    /* coherence: the 1 kHz source tone read at 0.25x is a 250 Hz tone; a least-squares fit of ONE steady sinusoid over
     * 0.8 s of the output, in dB against the residual. A comparative pin, not a warble power: a random walk of the
     * phase (every rate kick shifts the tone's phase a little) breaks the fit, so the number goes negative at coarse
     * encoders even when the tone is only slightly warbled; higher is steadier */
    uint32_t f0 = (uint32_t)(0.4 * RATE), f1 = nf;
    double w = 2 * M_PI * 1000.0 * p.v / RATE, cc = 0, ss = 0, cs = 0, xc = 0, xs = 0;
    for (uint32_t i = f0; i < f1; i++) {
      double co = cos(w * i), si = sin(w * i), x = audio[i * 2];
      cc += co * co;
      ss += si * si;
      cs += co * si;
      xc += x * co;
      xs += x * si;
    }
    double det = cc * ss - cs * cs, a = (xc * ss - xs * cs) / det, b = (xs * cc - xc * cs) / det, err = 0, tone = 0;
    for (uint32_t i = f0; i < f1; i++) {
      double fit = a * cos(w * i) + b * sin(w * i), e = audio[i * 2] - fit;
      err += e * e;
      tone += fit * fit;
    }
    r.coherence_db = 10 * log10((tone + 1e-9) / (err + 1e-9));
  }
  /* [baby scratch] lag and drift */
  {
    mdj_deck_init(d, src, F, RATE, g);
    d->scratch_model = model;
    tune(d);
    mdj_clock_seek(&d->clk, 10 * RATE);
    d->quantize = 0;
    mdj_jog(d, 0, POLL_US, 0);
    /* 2 s of scratching, then 0.3 s with the hand still */
    int64_t grab = d->clk.pos;
    prof_t p = {1, 0};
    run_profile(d, &p, tpr, BABY_S + 0.3, vt, ra, 4096, 0, 0);
    double best = -1e300;
    int bestlag = 0;
    int nmove = (int)(BABY_S * RATE / BLOCK);
    for (int lag = 0; lag <= 12; lag++) {
      double c = 0;
      for (int i = lag; i < nmove; i++)
        c += vt[i - lag] * ra[i];
      if (c > best) {
        best = c;
        bestlag = lag;
      }
    }
    r.lag_ms = bestlag * BLOCK * 1000.0 / RATE;
    double hand_rev = theta(&p, BABY_S + 0.3);
    /* 1 rev = 1.8 s of audio */
    double audio_rev = (double)(d->clk.pos - grab) / 4294967296.0 / (RATE / REV_S);
    r.drift_ms = (audio_rev - hand_rev) / REV_S * 1000.0;
  }
  mdj_deck_free(d);
  free(d);
  return r;
}

int main(void) {
  uint32_t F = RATE * 30;
  int16_t *src = malloc((size_t)F * 4);
  for (uint32_t i = 0; i < F; i++) {
    int v = (int)lrint(0.5 * sin(2 * M_PI * 1000.0 * i / RATE) * 32767);
    src[i * 2] = src[i * 2 + 1] = (int16_t)v;
  }
  static const uint32_t TPR[5] = {256, 512, 1024, 2048, 4096};
  printf(
      "scratch models on a quantized encoder, 500 Hz polls, 256-frame blocks (drag 0.25x: jitter/bias %% of the speed, coherence of a 1 kHz tone in dB; baby scratch 3 Hz: lag ms, drift ms, both at the 5.8 ms block resolution)\n");
  printf("  ticks/rev   model      jitter   bias   coherence   lag    drift\n");
  res_t R[5][2];
  for (int t = 0; t < 5; t++)
    for (int m = 0; m < 2; m++) {
      R[t][m] = measure(m, TPR[t], src, F);
      printf("  %5u       %-9s %6.2f%% %6.2f%% %7.1f dB %6.1f %7.2f\n", TPR[t], m ? "position" : "velocity",
             R[t][m].jitter_pct, R[t][m].bias_pct, R[t][m].coherence_db, R[t][m].lag_ms, R[t][m].drift_ms);
    }
  printf("[1] position tracking never jitters more than the velocity model, and never drifts\n");
  for (int t = 0; t < 5; t++) {
    CHECK(R[t][1].jitter_pct <= R[t][0].jitter_pct + 0.01, "%u ticks/rev: jitter position %.2f%% <= velocity %.2f%%",
          TPR[t], R[t][1].jitter_pct, R[t][0].jitter_pct);
    CHECK(fabs(R[t][1].drift_ms) <= 2.0, "%u ticks/rev: position tracking drift %.2f ms (velocity model: %.2f ms)",
          TPR[t], R[t][1].drift_ms, R[t][0].drift_ms);
    CHECK(R[t][1].coherence_db >= R[t][0].coherence_db - 0.5,
          "%u ticks/rev: tone coherence position %.1f dB >= velocity %.1f dB", TPR[t], R[t][1].coherence_db,
          R[t][0].coherence_db);
  }
  printf("[2] both models follow a 3 Hz baby scratch within 40 ms, the position model within 25 ms\n");
  for (int t = 0; t < 5; t++) {
    CHECK(R[t][0].lag_ms <= 40 && R[t][1].lag_ms <= 25, "%u ticks/rev: lag velocity %.1f ms, position %.1f ms", TPR[t],
          R[t][0].lag_ms, R[t][1].lag_ms);
  }
  printf(
      "[3] at 2048 ticks/rev the position model's slow-drag jitter stays under 5%% and its bias under 1%% (the velocity model: ~14%%)\n");
  CHECK(R[3][1].jitter_pct < 5.0 && fabs(R[3][1].bias_pct) < 1.0, "2048: jitter %.2f%%, bias %.2f%%",
        R[3][1].jitter_pct, R[3][1].bias_pct);
  printf(
      "[4] CDJ basics hold for both models: hand still = stopped dead, backwards = rewinds, release = back to 1.0x\n");
  for (int m = 0; m < 2; m++) {
    mdj_grid_t g = {0, 0};
    mdj_deck_t *d = calloc(1, sizeof *d);
    mdj_deck_init(d, src, F, RATE, g);
    d->scratch_model = m;
    d->vinyl = 1;
    d->clk.playing = 1;
    mdj_clock_seek(&d->clk, 10 * RATE);
    int16_t buf[BLOCK * 2];
    mdj_jog(d, 0, POLL_US, 0);
    uint32_t p0 = mdj_pos(d);
    for (int i = 0; i < 40; i++) {
      mdj_jog(d, 0, POLL_US, 1);
      mdj_deck_render(d, buf, 88);
    }
    CHECK(mdj_pos(d) == p0, "model %d: hand on, still: position holds", m);
    for (int i = 0; i < 50; i++) {
      mdj_jog(d, -5, POLL_US, 1);
      mdj_deck_render(d, buf, 88);
    }
    CHECK(mdj_pos(d) < p0, "model %d: hand backwards: rewinds (%u < %u)", m, mdj_pos(d), p0);
    uint32_t p1 = mdj_pos(d);
    for (int i = 0; i < 200; i++) {
      mdj_jog(d, 0, POLL_US, 0);
      mdj_deck_render(d, buf, 88);
    }
    CHECK(mdj_pos(d) > p1 && d->jog_vel_q16 == 65536 && d->clk.jog_q16 == 65536, "model %d: released: plays on at 1.0x",
          m);
    mdj_deck_free(d);
    free(d);
  }
  free(src);
  return verdict();
}
