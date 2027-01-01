/* resample_test — the two interpolators of mdj_engine.h against an analytic reference (host only:
 * the reference uses doubles; the interpolators under test are the integer ones the box runs).
 *   [1] bit-transparency at 0.00% (phase 0 = unit impulse)
 *   [2] SNR of a multitone (1/5/10/15 kHz) resampled at +8% / -8% / +40% (scratch-ish) by Catmull-Rom vs sinc
 *   [3] a 15 kHz tone at +8%: the windowed sinc keeps the image/alias products far below Catmull-Rom's
 *   [4] the clock renderer falls back to 4 taps at the buffer edges and still stops at the end
 *   [5] the anti-aliasing banks (Addendum 52): above |rate| 1.25 the sinc switches to a lower cutoff — a tone that
 *       would fold back into the band is attenuated, a tone inside the band keeps its level, and up to 1.25 nothing
 *       changes at all */
#include "dj/mdj_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <string.h>
#include "check.h"
#define FS 44100
#define N  (FS * 2)
static const double TONES[4] = {1000, 5000, 10000, 15000};

static double sig(double x, int ntone) {
  double v = 0;
  for (int i = 0; i < ntone; i++)
    v += 0.2 * sin(2 * M_PI * TONES[i] * x / FS + 0.3 * i);
  return v;
}

static int16_t *make(int ntone) {
  int16_t *s = malloc(N * 4);
  for (int i = 0; i < N; i++) {
    int v = (int)lrint(sig(i, ntone) * 32767);
    s[i * 2] = s[i * 2 + 1] = (int16_t)v;
  }
  return s;
}

/* resample `src` from frame 64 at `rate` for `n` output frames with the clock, return SNR vs the analytic signal */
static double snr(const int16_t *src, int ntone, double rate, int interp, int n, double *peak_err) {
  /* [2] measures the interpolator itself: no anti-aliasing bank ([5] covers those) */
  mdj_clock_t c;
  mdj_clock_init(&c, src, N, FS);
  c.interp = interp;
  c.no_aa = 1;
  c.playing = 1;
  c.rate_q32 = (int64_t)llround(rate * 4294967296.0);
  mdj_clock_seek(&c, 64);
  int16_t *out = malloc((size_t)n * 4);
  uint32_t got = mdj_clock_render(&c, out, (uint32_t)n);
  double se = 0, ss = 0, pe = 0;
  for (uint32_t i = 0; i < got; i++) {
    double x = 64 + i * rate;
    double ref = sig(x, ntone) * 32767;
    double e = out[i * 2] - ref;
    se += e * e;
    ss += ref * ref;
    if (fabs(e) > pe)
      pe = fabs(e);
  }
  free(out);
  if (peak_err)
    *peak_err = pe;
  return 10 * log10(ss / (se + 1e-9));
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "bench")) {
    int16_t *s = make(4);
    int16_t *out = malloc(4096 * 4);
    double rate = 1.08;
    for (int interp = 0; interp < 2; interp++) {
      mdj_clock_t c;
      mdj_clock_init(&c, s, N, FS);
      c.interp = interp;
      c.playing = 1;
      c.rate_q32 = (int64_t)llround(rate * 4294967296.0);
      struct timespec a, b;
      clock_gettime(CLOCK_MONOTONIC, &a);
      long frames = 0;
      for (int it = 0; it < 200; it++) {
        mdj_clock_seek(&c, 64);
        for (int k = 0; k < 16; k++)
          frames += mdj_clock_render(&c, out, 4096);
      }
      clock_gettime(CLOCK_MONOTONIC, &b);
      double sec = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
      printf("%s: %.1f ns/frame (%.2f%% of real time at 44.1 kHz)\n", interp ? "sinc16" : "Catmull-Rom",
             sec / frames * 1e9, sec / (frames / 44100.0) * 100);
    }
    free(s);
    free(out);
    return 0;
  }
  printf("[1] bit-transparent at rate 1.0\n");
  {
    int16_t *s = make(4);
    mdj_clock_t c;
    mdj_clock_init(&c, s, N, FS);
    c.interp = 1;
    c.playing = 1;
    mdj_clock_seek(&c, 100);
    int16_t out[1024 * 2];
    uint32_t got = mdj_clock_render(&c, out, 1024);
    int same = got == 1024;
    for (int i = 0; i < 1024 && same; i++)
      same = out[i * 2] == s[(100 + i) * 2] && out[i * 2 + 1] == s[(100 + i) * 2 + 1];
    CHECK(same, "sinc at 0.00%% reproduces the source bit-exactly (1024 frames)");
    mdj_clock_init(&c, s, N, FS);
    c.interp = 0;
    c.playing = 1;
    mdj_clock_seek(&c, 100);
    got = mdj_clock_render(&c, out, 1024);
    same = got == 1024;
    for (int i = 0; i < 1024 && same; i++)
      same = out[i * 2] == s[(100 + i) * 2];
    CHECK(same, "Catmull-Rom at 0.00%% is bit-exact too");
    free(s);
  }

  printf("[2] multitone 1/5/10/15 kHz SNR vs the analytic signal (higher is better)\n");
  {
    int16_t *s = make(4);
    double rates[3] = {1.08, 0.92, 1.40};
    double worst_gain = 99;
    for (int r = 0; r < 3; r++) {
      double pcr, psi;
      double cr = snr(s, 4, rates[r], 0, 20000, &pcr), si = snr(s, 4, rates[r], 1, 20000, &psi);
      printf("        rate %.2f: Catmull-Rom %5.1f dB (peak err %4.0f)   sinc16 %5.1f dB (peak err %4.0f)\n", rates[r],
             cr, pcr, si, psi);
      if (si - cr < worst_gain)
        worst_gain = si - cr;
      CHECK(si >= cr + 12 && si >= 55, "rate %.2f: sinc >= 55 dB and >= 12 dB above Catmull-Rom", rates[r]);
    }
    free(s);
  }

  printf("[3] 15 kHz tone at +8%%: image rejection\n");
  {
    /* only tone[0] used -> make with ntone=1 gives 1 kHz; build a 15 kHz one explicitly */
    int16_t *s = make(1);
    for (int i = 0; i < N; i++) {
      int v = (int)lrint(0.5 * sin(2 * M_PI * 15000.0 * i / FS) * 32767);
      s[i * 2] = s[i * 2 + 1] = (int16_t)v;
    }
    mdj_clock_t c;
    int16_t *out = malloc(32768 * 4);
    double lvl[2];
    for (int interp = 0; interp < 2; interp++) {
      mdj_clock_init(&c, s, N, FS);
      c.interp = interp;
      c.playing = 1;
      c.rate_q32 = (int64_t)llround(1.08 * 4294967296.0);
      mdj_clock_seek(&c, 64);
      mdj_clock_render(&c, out, 32768);
      /* residual = block minus the least-squares fit of the wanted tone at 15 kHz*1.08 (everything else: images, alias,
       * rounding) */
      double w = 2 * M_PI * 15000.0 * 1.08 / FS, cc = 0, ss = 0, cs = 0, xc = 0, xs = 0;
      for (int i = 0; i < 32768; i++) {
        double co = cos(w * i), si = sin(w * i), x = out[i * 2];
        cc += co * co;
        ss += si * si;
        cs += co * si;
        xc += x * co;
        xs += x * si;
      }
      double det = cc * ss - cs * cs, a = (xc * ss - xs * cs) / det, b = (xs * cc - xc * cs) / det;
      double err = 0, tone = 0;
      for (int i = 0; i < 32768; i++) {
        double fit = a * cos(w * i) + b * sin(w * i);
        double e = out[i * 2] - fit;
        err += e * e;
        tone += fit * fit;
      }
      lvl[interp] = 10 * log10((err + 1e-9) / (tone + 1e-9));
    }
    printf("        residual (images+alias) relative to the tone: Catmull-Rom %.1f dB, sinc16 %.1f dB\n", lvl[0],
           lvl[1]);
    CHECK(lvl[1] < lvl[0] - 15 && lvl[1] < -45, "sinc residual at least 15 dB below Catmull-Rom and under -45 dB");
    free(out);
    free(s);
  }

  printf("[4] edges: 4-tap fallback near the start, stop at the end\n");
  {
    int16_t *s = make(2);
    mdj_clock_t c;
    mdj_clock_init(&c, s, N, FS);
    c.interp = 1;
    c.playing = 1;
    c.rate_q32 = (int64_t)llround(1.05 * 4294967296.0);
    mdj_clock_seek(&c, 1);
    int16_t out[64 * 2];
    uint32_t got = mdj_clock_render(&c, out, 64);
    CHECK(got == 64, "renders from frame 1 (sinc needs ip>=8: the first frames use Catmull-Rom)");
    mdj_clock_seek(&c, N - 40);
    got = mdj_clock_render(&c, out, 64);
    CHECK(got < 64 && !c.playing, "stops at the end of the buffer (%u of 64 frames)", got);
    free(s);
  }
  printf("[5] anti-aliasing banks above |rate| 1.25 (Addendum 52)\n");
  { /* one tone at `hz`, read at `rate`, with or without the banks: RMS level of the output block */
    int16_t *s = malloc(N * 4);
    int16_t *out = malloc(32768 * 4);
#define TONE(hz)                                                     \
  for (int i = 0; i < N; i++) {                                      \
    int v = (int)lrint(0.5 * sin(2 * M_PI * (hz) * i / FS) * 32767); \
    s[i * 2] = s[i * 2 + 1] = (int16_t)v;                            \
  }
#define LEVEL(rate, noaa, db)                             \
  do {                                                    \
    mdj_clock_t c;                                        \
    mdj_clock_init(&c, s, N, FS);                         \
    c.interp = 1;                                         \
    c.no_aa = (noaa);                                     \
    c.playing = 1;                                        \
    c.rate_q32 = (int64_t)llround((rate) * 4294967296.0); \
    mdj_clock_seek(&c, 64);                               \
    uint32_t got = mdj_clock_render(&c, out, 32768);      \
    double p = 0;                                         \
    for (uint32_t i = 0; i < got; i++)                    \
      p += (double)out[i * 2] * out[i * 2];               \
    (db) = 10 * log10(p / (got ? got : 1) + 1e-9);        \
  } while (0)
    double a, b;
    TONE(15000.0);
    LEVEL(2.0, 1, a);
    LEVEL(2.0, 0, b);
    printf(
        "        15 kHz read at 2.0x (folds to 14.1 kHz): without banks %.1f dB, with %.1f dB -> %.1f dB taken out\n",
        a, b, a - b);
    CHECK(a - b >= 10, "a tone that folds back at 2.0x is attenuated by at least 10 dB (%.1f)", a - b);
    TONE(8000.0);
    LEVEL(4.0, 1, a);
    LEVEL(4.0, 0, b);
    printf("        8 kHz read at 4.0x (folds to 12.1 kHz): without %.1f dB, with %.1f dB -> %.1f dB taken out\n", a, b,
           a - b);
    CHECK(a - b >= 10, "a tone that folds back at 4.0x is attenuated by at least 10 dB (%.1f)", a - b);
    TONE(5000.0);
    LEVEL(2.0, 1, a);
    LEVEL(2.0, 0, b);
    printf("        5 kHz read at 2.0x (in band, 10 kHz out): without %.1f dB, with %.1f dB\n", a, b);
    CHECK(fabs(a - b) <= 1.0, "a tone inside the band at 2.0x keeps its level within 1 dB (%.2f)", a - b);
    TONE(15000.0);
    {
      int same = 1;
      for (int k = 0; k < 2 && same; k++) {
        double rate = k ? 1.25 : 1.08;
        mdj_clock_t c1, c2;
        int16_t *o2 = malloc(4096 * 4);
        mdj_clock_init(&c1, s, N, FS);
        c1.interp = 1;
        c1.no_aa = 1;
        c1.playing = 1;
        c1.rate_q32 = (int64_t)llround(rate * 4294967296.0);
        mdj_clock_seek(&c1, 64);
        mdj_clock_render(&c1, out, 4096);
        mdj_clock_init(&c2, s, N, FS);
        c2.interp = 1;
        c2.no_aa = 0;
        c2.playing = 1;
        c2.rate_q32 = (int64_t)llround(rate * 4294967296.0);
        mdj_clock_seek(&c2, 64);
        mdj_clock_render(&c2, o2, 4096);
        same = memcmp(out, o2, 4096 * 4) == 0;
        free(o2);
      }
      CHECK(same, "up to 1.25x the output is bit-identical with and without the banks (the full-band interpolator)");
    }
    {
      mdj_clock_t c;
      mdj_clock_init(&c, s, N, FS);
      c.interp = 1;
      c.playing = 1;
      int16_t o[64 * 2];
      int trail[6];
      double rates[6] = {1.0, 1.30, 1.24, 1.26, 1.22, 2.5};
      for (int k = 0; k < 6; k++) {
        c.rate_q32 = (int64_t)llround(rates[k] * 4294967296.0);
        mdj_clock_seek(&c, 64);
        mdj_clock_render(&c, o, 64);
        trail[k] = c.aa_bank;
      }
      CHECK(
          trail[0] == 0 && trail[1] == 1 && trail[2] == 1 && trail[3] == 1 && trail[4] == 0 && trail[5] == 3,
          "bank hysteresis: 1.0x -> 0, 1.30x -> 1, back to 1.24x stays 1, 1.26x stays 1, 1.22x -> 0, 2.5x -> 3 (got %d %d %d %d %d %d)",
          trail[0], trail[1], trail[2], trail[3], trail[4], trail[5]);
      c.rate_q32 = -(int64_t)llround(1.4 * 4294967296.0);
      mdj_clock_seek(&c, 2000);
      mdj_clock_render(&c, o, 64);
      CHECK(c.aa_bank == 1, "a reverse rate picks the bank by its magnitude (-1.4x -> 1, got %d)", c.aa_bank);
    }
#undef TONE
#undef LEVEL
    free(out);
    free(s);
  }
  return verdict();
}
