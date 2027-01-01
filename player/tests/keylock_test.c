/* keylock_test — the keylock (src/dj/mdj_keylock.h: SoundTouch 2.4.1's TDStretch in integer C, its search spread over
 * the audio periods; FINDINGS Addendum 76 §1), driven as the deck drives it (mdj_deck.h: a block at a time, push while
 * need() > 0, at most MDJ_KL_MAX_PUSH a push, then pull what the block still needs).
 *   keylock_test TEMPO [OUT.raw]   the checks at that tempo (Addenda 29 and 41): 6 s of a 440 + 1320 Hz two-tone signal
 *                                  through it; the duration scales by 1/r (within 2 %), the pitch stays 440 Hz, and the
 *                                  splices: since Sander's decision of 2026-11-21 (DECISIONS Q131, FINDINGS Addendum 76
 *                                  §9) the whole output is SoundTouch 2.4.1's own on these tones, bit for bit (its
 *                                  length and hash pinned in KT_PIN), and the measure of Addendum 29 (the worst 0.5 s
 *                                  block against a fit of the two tones) holds that ratio's measured level — the
 *                                  WSOLA's 30 dB floor replaced; a tempo without a pin fails; at 1.0 the output is the
 *                                  input (at least 30 dB); its CPU time is printed
 *   keylock_test splice            those checks at every pinned ratio: 0.94, 0.98, 1.0, 1.02, 1.06, 1.08, 1.10 and 1.16
 *                                  (verify.sh's two-tone splice legs, host and 32-bit)
 *   keylock_test                   the checks at 1.08, then [1] to [6] (FINDINGS Addendum 76 §1), each check a line of
 *                                  its own:
 *     [1] SoundTouch bit for bit: 4 s of integer synthetic material (a kick, a snare, hats, a held chord and a bass;
 *         the same samples on every build) at +2, +6 and -6 %, in 256-frame blocks, hashed: the hashes the keylock
 *         bench's candidate B (work/keylock_bench/src/cand_b.c, itself bit-identical to the library's own build) gives
 *         on the same input;
 *     [2] the spread search gives what the library's order gives (spread 0: the whole search when a sequence is made),
 *         bit for bit, in blocks of 64, 1000 and 4096 frames at those tempos, and with the tempo moving every 37 blocks
 *         of 256 frames across the seek's and the sequence's steps (1.0, +2, +6, -6 %, 1.3, 0.8, 1.5, 0.6, 2.0, 0.5, +8
 *         %, -6 %);
 *     [3] the search is spread: in 256-frame periods no period makes more than its share of the seek's candidates (the
 *         seek over the shortest sequence's frames less the period that made it, a period's worth) plus two; the
 *         library's order makes a whole search, 793-837, in one;
 *     [4] the read positions the deck uses: on a ramp naming its frames, before every pull the input frame heard next
 *         (mdj_kl_heard) is the frame that comes out (outside a crossfade every frame is an input frame), and the
 *         nominal one (mdj_kl_heard_nom_q16) stays within half the seek and the sequence's drift of it and moves on by
 *         exactly the tempo times the frames out;
 *     [5] the KEY SHIFT's extremes, tempo 0.5 and 2.0 (-12 and +12 semitones with keylock off): duration and pitch as
 *         above; and the tempo moving, 1.0, 1.25, 0.8 for 2 s each: the input used per frame out follows each within 1
 *         %;
 *     [6] the integer square root against the bench's digit-by-digit one (any exact floor gives the same output).
 * KEYLOCK_TEST_NO_MAIN: the material, the drivers, the two-tone test's tones and measure, and the pins only (the
 * scratch tools that ran candidate B and SoundTouch's own build through the same code). */
#include "dj/mdj_keylock.h"
#include "only_tests.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "check.h"
#define RATE 44100

/* ---- the deck's pattern ---- */
typedef struct {
  const int16_t *src;
  int64_t n, fed;
} kt_feed_t;

static int16_t kt_zero[MDJ_KL_MAX_PUSH * 2];

/* a block of n frames out of the stretcher, fed from f (silence past its end); the frames out (n, or fewer only when a
 * push is refused or a pull gives nothing) */
static int kt_block(mdj_kl_t *k, kt_feed_t *f, int16_t *out, int n) {
  int done = 0;
  while (done < n) {
    int need;
    while ((need = mdj_kl_need(k)) > 0) {
      if (need > MDJ_KL_MAX_PUSH)
        need = MDJ_KL_MAX_PUSH;
      const int16_t *p = kt_zero;
      if (f->fed < f->n) {
        if (need > f->n - f->fed)
          need = (int)(f->n - f->fed);
        p = f->src + f->fed * 2;
      }
      if (!mdj_kl_push(k, p, need))
        return done;
      f->fed += need;
    }
    int got = mdj_kl_pull(k, out + done * 2, n - done);
    if (!got)
      return done;
    done += got;
  }
  return done;
}

/* ---- integer synthetic material: the same samples on every build (no floating point) ---- */
static uint32_t kt_rnd;

static int32_t kt_noise(void) {
  kt_rnd = kt_rnd * 1664525u + 1013904223u;
  return (int32_t)(kt_rnd >> 16) - 32768;
}

/* a sine by the "magic circle" (x += e y, y -= e x, e = 2 sin(pi f / 44100) in Q16): integer, its amplitude steady */
typedef struct {
  int32_t x, y, e;
} kt_osc_t;

static int32_t kt_osc(kt_osc_t *o) {
  o->x += (int32_t)(((int64_t)o->e * o->y) >> 16);
  o->y -= (int32_t)(((int64_t)o->e * o->x) >> 16);
  return o->x;
}

/* 128 BPM from 0.5 s: a kick every beat (120 Hz falling to 48), a snare every second beat, hats every 16th; a held A
 * minor chord (220, 261.6, 329.6 Hz) and a 55 Hz bass; the hats a little wider in the left channel */
static int16_t *kt_synth(int n) {
  int16_t *s = malloc((size_t)n * 4);
  if (!s)
    return 0;
  kt_rnd = 12345u;
  kt_osc_t bass = {0, 6000, 513}, c1 = {0, 2600, 2054}, c2 = {0, 2600, 2443}, c3 = {0, 2600, 3078}, kick = {0, 0, 1120};
  int32_t ke = 0, se = 0, he = 0, hp = 0;
  const int beat = 20672, step = beat / 4;
  for (int i = 0; i < n; i++) {
    int k = i - RATE / 2;
    if (k >= 0) {
      if (k % beat == 0) {
        kick.x = 0;
        kick.y = 15000;
        kick.e = 1120;
        ke = 65536;
        if ((k / beat) & 1)
          se = 65536;
      }
      if (k % step == 0)
        he = 65536;
    }
    kick.e -= (kick.e - 448) >> 9;
    int32_t kv = (int32_t)(((int64_t)kt_osc(&kick) * ke) >> 16);
    ke -= ke >> 12;
    int32_t nz = kt_noise(), sv = (int32_t)(((int64_t)(nz >> 2) * se) >> 16);
    se -= se >> 11;
    int32_t hv = (int32_t)(((int64_t)((nz - hp) >> 3) * he) >> 16);
    hp = nz;
    he -= he >> 9;
    int32_t tonal = kt_osc(&bass) + kt_osc(&c1) + kt_osc(&c2) + kt_osc(&c3);
    int32_t l = tonal + kv + sv + hv, r = tonal + kv + sv - hv / 2;
    s[i * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
    s[i * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
  }
  return s;
}

/* FNV-1a over the samples' bytes, low byte first (the same on any byte order) */
static uint64_t kt_fnv(uint64_t h, const int16_t *p, int frames) {
  for (int i = 0; i < frames * 2; i++) {
    uint16_t v = (uint16_t)p[i];
    h = (h ^ (v & 0xffu)) * 1099511628211ull;
    h = (h ^ (v >> 8)) * 1099511628211ull;
  }
  return h;
}

#define KT_FNV0 1469598103934665603ull
/* [1]: candidate B's hashes on that material, 4 s out at +2, +6 and -6 % in 256-frame blocks (computed with the bench's
 * cand_b.c through this file's pattern: FINDINGS Addendum 76 §1) */
#define KT_B_P2 0xcb1a9b31fbcf9f3full
#define KT_B_P6 0x721a85719c0ac9eeull
#define KT_B_M6 0xfc6b2094b6c7cc58ull
/* [2]'s tempo moves: every 37 blocks of 256 frames the next of these */
static const int32_t KT_SCHED[12] = {65536, 66847, 69468,  61604, 85197, 52429,
                                     98304, 39322, 131072, 32768, 70779, 61604};

/* `frames` frames out of src at tempo tq (0: KT_SCHED's moves) in blocks of blk, spread or not (-1: as mdj_kl_init sets
 * the stretcher up, the deck's); their hash (0: the stretcher could not be set up or a block came out short). *cmax:
 * the most candidates one block made */
static uint64_t kt_run(const int16_t *src, int n, int32_t tq, int blk, int spread, int frames, uint32_t *cmax) {
  mdj_kl_t k;
  if (mdj_kl_init(&k, RATE))
    return 0;
  if (spread >= 0)
    k.spread = spread;
  kt_feed_t f = {src, n, 0};
  static int16_t out[4096 * 2];
  uint64_t h = KT_FNV0;
  uint32_t mx = 0;
  for (int done = 0; done < frames;) {
    int m = frames - done < blk ? frames - done : blk;
    mdj_kl_set_tempo_q16(&k, tq ? tq : KT_SCHED[(done / 256 / 37) % 12]);
    uint32_t c0 = k.ncand;
    int got = kt_block(&k, &f, out, m);
    if (k.ncand - c0 > mx)
      mx = k.ncand - c0;
    if (got < m) {
      mdj_kl_free(&k);
      return 0;
    }
    h = kt_fnv(h, out, m);
    done += m;
  }
  if (cmax)
    *cmax = mx;
  mdj_kl_free(&k);
  return h;
}

/* ---- the two-tone test (Addenda 29 and 41): its tones, the run over them and the splice measure, as they were;
 * outside the main so that the scratch harness that took SoundTouch's own output on these tones (FINDINGS Addendum 76
 * §9) runs this very code ---- */
/* N frames of 440 + 1320 Hz, the same in both channels */
static int16_t *kt_tones(int N) {
  int16_t *src = malloc((size_t)N * 4);
  if (!src)
    return 0;
  for (int i = 0; i < N; i++) {
    double t = (double)i / RATE;
    int16_t v = (int16_t)(0.4 * 32767 * sin(2 * M_PI * 440 * t) + 0.15 * 32767 * sin(2 * M_PI * 1320 * t));
    src[i * 2] = src[i * 2 + 1] = v;
  }
  return src;
}

/* everything the input makes through w (no silence after it): push what need() asks (at most MDJ_KL_MAX_PUSH), pull 256
 * at a time, at most cap frames; the frames out */
static int kt_stretch_all(mdj_kl_t *w, const int16_t *src, int N, int16_t *st, int cap) {
  int stlen = 0, fed = 0;
  for (;;) {
    int need = mdj_kl_need(w);
    if (need > 0) {
      if (fed >= N)
        break;
      if (need > N - fed)
        need = N - fed;
      if (need > MDJ_KL_MAX_PUSH)
        need = MDJ_KL_MAX_PUSH;
      if (!mdj_kl_push(w, src + fed * 2, need))
        break;
      fed += need;
      continue;
    }
    if (stlen + 256 > cap)
      break;
    int got = mdj_kl_pull(w, st + stlen * 2, 256);
    if (!got)
      break;
    stlen += got;
  }
  return stlen;
}

/* the splice measure: the output must be the same two-tone signal (pitch kept), so a least-squares fit of the two tones
 * over 0.5 s blocks (from 1 s on) leaves only the splices' artefacts; the worst block's SNR in dB (Addendum 29's
 * measure) */
static double kt_splice_worst(const int16_t *st, int stlen) {
  double worst = 99;
  int blk_n = RATE / 2;
  for (int b0 = RATE; b0 + blk_n <= stlen; b0 += blk_n) {
    double A[4][4] = {{0}}, B[4] = {0};
    double ws[2] = {2 * M_PI * 440 / RATE, 2 * M_PI * 1320 / RATE};
    for (int i = 0; i < blk_n; i++) {
      double x = st[(b0 + i) * 2];
      double f[4] = {cos(ws[0] * i), sin(ws[0] * i), cos(ws[1] * i), sin(ws[1] * i)};
      for (int a = 0; a < 4; a++) {
        B[a] += f[a] * x;
        for (int c = 0; c < 4; c++)
          A[a][c] += f[a] * f[c];
      }
    }
    /* solve A k = B (Gaussian elimination) */
    double k[4];
    {
      double M[4][5];
      for (int a = 0; a < 4; a++) {
        for (int c = 0; c < 4; c++)
          M[a][c] = A[a][c];
        M[a][4] = B[a];
      }
      for (int c = 0; c < 4; c++) {
        int pv = c;
        for (int a = c + 1; a < 4; a++)
          if (fabs(M[a][c]) > fabs(M[pv][c]))
            pv = a;
        for (int j = 0; j < 5; j++) {
          double t = M[c][j];
          M[c][j] = M[pv][j];
          M[pv][j] = t;
        }
        for (int a = 0; a < 4; a++)
          if (a != c) {
            double g = M[a][c] / M[c][c];
            for (int j = 0; j < 5; j++)
              M[a][j] -= g * M[c][j];
          }
      }
      for (int a = 0; a < 4; a++)
        k[a] = M[a][4] / M[a][a];
    }
    double sig = 0, err = 0;
    for (int i = 0; i < blk_n; i++) {
      double x = st[(b0 + i) * 2];
      double fit = k[0] * cos(ws[0] * i) + k[1] * sin(ws[0] * i) + k[2] * cos(ws[1] * i) + k[3] * sin(ws[1] * i);
      sig += fit * fit;
      err += (x - fit) * (x - fit);
    }
    double snr = 10 * log10(sig / (err + 1e-9));
    if (snr < worst)
      worst = snr;
  }
  return worst;
}

/* The two-tone test pinned to SoundTouch (Sander's decision of 2026-11-21, DECISIONS Q131, "Pin SoundTouch exactly";
 * FINDINGS Addendum 76 §9): at each ratio its splice measure was taken at for him (Addendum 76 §5) and at 1.0, the
 * keylock's whole output on these tones is SoundTouch 2.4.1's own, bit for bit — the frames out and their kt_fnv hash
 * below, which the library's own TDStretch (its integer build: the keylock bench's build/st_orig objects, fed the same
 * tones and read to the end) and this keylock both give — and the splice measure holds its measured level
 * (kt_splice_worst in 0.01 dB, rounded down). Any change to the output fails the hash; a re-pin that lowered the
 * splices' quality fails the level. Addendum 29's 30 dB floor was the WSOLA's (41-47 dB); SoundTouch's weighting of its
 * search towards the seek's middle puts these tones at 21.9-44.7 dB. */
/* level_c: the level in dB x 100 */
typedef struct {
  double r;
  int32_t q16;
  int frames;
  uint64_t hash;
  int level_c;
} kt_pin_t;

static const kt_pin_t KT_PIN[] = {
    {0.94, 61603, 280436, 0x333d349d2fcc1e77ull, 2197}, {0.98, 64225, 267367, 0x6c9d08469bc28503ull, 3121},
    {1.00, 65536, 263451, 0xcbf95d2f2c3ead13ull, 8971}, {1.02, 66846, 257525, 0x0370f0c9e55399c3ull, 3159},
    {1.06, 69468, 246994, 0x2f9fca271fc99193ull, 2188}, {1.08, 70778, 244119, 0x634b0a2ff6c718afull, 2532},
    {1.10, 72089, 237548, 0x9115538b4c62a09full, 2676}, {1.16, 76021, 227330, 0x00ec50eac5feb723ull, 4469}};
#define KT_NPIN ((int)(sizeof KT_PIN / sizeof KT_PIN[0]))

#ifndef KEYLOCK_TEST_NO_MAIN
/* ---- the checks at one tempo (the WSOLA's keylock_test, Addenda 29 and 41, on this stretcher) ---- */
static void kt_tempo(double r, const char *outf, int splice) {
  int N = RATE * 6;
  int16_t *src = kt_tones(N);
  if (!src) {
    CHECK(0, "no memory");
    return;
  }
  mdj_kl_t w;
  if (mdj_kl_init(&w, RATE)) {
    CHECK(0, "the stretcher could not be set up");
    free(src);
    return;
  }
  mdj_kl_set_tempo_q16(&w, (int32_t)(r * 65536));
  int cap = (int)(N / r) + RATE * 2;
  int16_t *st = malloc((size_t)cap * 4);
  int stlen = 0;
  struct timespec t0, t1;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  /* everything the input makes (no silence after it): pull 256 at a time */
  if (st)
    stlen = kt_stretch_all(&w, src, N, st, cap);
  clock_gettime(CLOCK_MONOTONIC, &t1);
  double sec = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
  if (outf) {
    FILE *f = fopen(outf, "wb");
    if (f) {
      fwrite(st, 4, stlen, f);
      fclose(f);
    }
  }
  printf(
      "tempo r=%.3f: %d -> %d frames = %.3fs (expect %.3fs)   keylock CPU %.4fs for 6s = %.2f%% realtime (this host)\n",
      r, N, stlen, (double)stlen / RATE, (double)N / RATE / r, sec, 100 * sec / 6.0);
  /* duration within 2 % (the input left in the FIFO when it runs out is not played: up to a sequence and a seek) */
  double dur_err = fabs((double)stlen * r / N - 1.0);
  CHECK(dur_err < 0.02, "duration error %.2f%%", 100 * dur_err);
  /* pitch preserved: zero-crossing frequency of the 440 Hz fundamental (1320 Hz partial is -8.5 dB, crossings follow
   * the fundamental) */
  {
    int zc = 0;
    for (int i = RATE; i < stlen - 1; i++)
      if ((st[i * 2] < 0) != (st[(i + 1) * 2] < 0))
        zc++;
    double f = (double)zc / 2.0 / ((double)(stlen - 1 - RATE) / RATE);
    CHECK(fabs(f - 440) < 5, "output pitch %.1f Hz (input 440 Hz)", f);
  }
  /* the splices (Addendum 29's measure): SoundTouch's own output bit for bit, and the measure at its level, both pinned
   * for this ratio (KT_PIN; DECISIONS Q131): a tempo without a pin fails, as nothing says what its output should be */
  if (splice) {
    double worst = kt_splice_worst(st, stlen);
    int32_t q = (int32_t)(r * 65536);
    const kt_pin_t *p = 0;
    uint64_t h = kt_fnv(KT_FNV0, st, stlen);
    for (int i = 0; i < KT_NPIN; i++)
      if (KT_PIN[i].q16 == q)
        p = &KT_PIN[i];
    if (!p) {
      CHECK(
          0,
          "no pinned SoundTouch output at r=%.3f (q16 %d): the two-tone test is pinned at 0.94, 0.98, 1.0, 1.02, 1.06, 1.08, 1.10 and 1.16 (DECISIONS Q131); %d frames out, hash %016llx, splice measure %.2f dB",
          r, q, stlen, (unsigned long long)h, worst);
    } else {
      CHECK(
          stlen == p->frames && h == p->hash,
          "the two tones out bit for bit as SoundTouch 2.4.1 gives them: %d frames, hash %016llx (its own TDStretch: %d, %016llx; DECISIONS Q131)",
          stlen, (unsigned long long)h, p->frames, (unsigned long long)p->hash);
      CHECK(
          worst * 100 >= p->level_c,
          "splice artefacts: worst 0.5 s block SNR %.2f dB vs the two-tone fit, at its measured level (>= %d.%02d dB at r=%.2f, DECISIONS Q131; Addendum 29's 30 dB floor was the WSOLA's)",
          worst, p->level_c / 100, p->level_c % 100, p->r);
    }
  }
  /* identity: at r=1.0 the stretcher must reproduce the input (every splice lands on the frame that follows) */
  if (fabs(r - 1.0) < 1e-6) {
    double num = 0, den = 0;
    int from = w.ovl;
    for (int i = from; i < stlen && i < N; i++) {
      double x = src[i * 2], e = (double)st[i * 2] - x;
      num += x * x;
      den += e * e;
    }
    double snr = 10 * log10(num / (den + 1e-9));
    CHECK(snr >= 30, "identity SNR %.1f dB (r=1.0)", snr);
  }
  /* leak-clean: the test runs under LeakSanitizer and exercises mdj_kl_free */
  free(src);
  free(st);
  mdj_kl_free(&w);
}

/* [6]: the bench's (cand_b.c's) integer square root, digit by digit in 64-bit steps */
static uint64_t kt_isqrt_bench(uint64_t v) {
  uint64_t r = 0, bit = (uint64_t)1 << 62;
  while (bit > v)
    bit >>= 2;
  while (bit) {
    if (v >= r + bit) {
      v -= r + bit;
      r = (r >> 1) + bit;
    } else
      r >>= 1;
    bit >>= 2;
  }
  return r;
}

/* the last line where nothing failed is this test's own: verify.sh asks for it */
static int over(void) {
  if (fails)
    return verdict();
  printf("KEYLOCK TEST PASSED\n");
  return 0;
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "splice")) { /* the two-tone test at every pinned ratio (DECISIONS Q131) */
    printf(
        "KEYLOCK SPLICE (DECISIONS Q131, FINDINGS Addendum 76 §9): the two-tone test at each pinned ratio: the output SoundTouch 2.4.1's own bit for bit, the splice measure at its measured level\n");
    for (int i = 0; i < KT_NPIN; i++)
      kt_tempo(KT_PIN[i].r, 0, 1);
    printf("KEYLOCK SPLICE: %d ratios, %d failure(s)\n", KT_NPIN, fails);
    return over();
  }
  double r = argc > 1 ? atof(argv[1]) : 1.08;
  const char *outf = argc > 2 ? argv[2] : 0;
  /* a bogus CLI arg must not overflow cap below (Addendum 41) */
  if (r < 0.1 || r > 4.0) {
    fprintf(stderr, "tempo r must be in [0.1,4.0] (the player clamps the same way); got %g\n", r);
    return 2;
  }
  kt_tempo(r, outf, 1);
  if (argc > 1)
    return over();
  int f0 = fails;
  printf(
      "KEYLOCK [1] to [6] (test player 5, FINDINGS Addendum 76 §1) follow; the checks above are the tempo's, as they were\n");
  int N = RATE * 8;
  int16_t *syn = kt_synth(N);
  if (!syn) {
    CHECK(0, "no memory");
    return over();
  }
  static const int32_t TQ[3] = {66847, 69468, 61604};
  static const char *TN[3] = {"+2 %", "+6 %", "-6 %"};
  printf(
      "[1] SoundTouch bit for bit: 4 s of the synthetic material at +2, +6 and -6 %%, 256-frame blocks, hashed, against candidate B's hashes\n");
  {
    /* candidate B (cand_b.c) on this input, the same pattern (FINDINGS Addendum 76 §1) */
    static const uint64_t B[3] = {KT_B_P2, KT_B_P6, KT_B_M6};
    for (int i = 0; i < 3; i++) {
      uint64_t h = kt_run(syn, N, TQ[i], 256, -1, 4 * RATE, 0);
      CHECK(h == B[i], "%s: %016llx (candidate B: %016llx)", TN[i], (unsigned long long)h, (unsigned long long)B[i]);
    }
  }
  printf(
      "[2] the spread search gives the library's order (spread 0) bit for bit: blocks of 64, 1000 and 4096 frames; the tempo moving\n");
  for (int i = 0; i < 3; i++) {
    uint64_t ref = kt_run(syn, N, TQ[i], 256, 0, 4 * RATE, 0);
    static const int bl[3] = {64, 1000, 4096};
    int same = ref != 0;
    uint64_t h[3];
    for (int j = 0; j < 3; j++) {
      h[j] = kt_run(syn, N, TQ[i], bl[j], 1, 4 * RATE, 0);
      if (h[j] != ref)
        same = 0;
    }
    CHECK(same,
          "%s: in blocks of 64, 1000 and 4096 frames, spread: %016llx %016llx %016llx; the library's order: %016llx",
          TN[i], (unsigned long long)h[0], (unsigned long long)h[1], (unsigned long long)h[2], (unsigned long long)ref);
  }
  {
    uint64_t a = kt_run(syn, N, 0, 256, 0, 7 * RATE, 0), b = kt_run(syn, N, 0, 256, 1, 7 * RATE, 0);
    CHECK(
        a && a == b,
        "the tempo moving every 37 blocks for 7 s (1.0 .. 2.0 .. 0.5: the seek 15 to 20 ms, the sequence 40 to 90 ms): spread %016llx, the library's order %016llx",
        (unsigned long long)b, (unsigned long long)a);
  }
  printf("[3] the search is spread over the periods: the most candidates one 256-frame period makes\n");
  for (int i = 0; i < 3; i++) {
    uint32_t m1 = 0, m0 = 0;
    mdj_kl_t k;
    if (mdj_kl_init(&k, RATE)) {
      CHECK(0, "%s: the stretcher could not be set up", TN[i]);
      continue;
    }
    mdj_kl_set_tempo_q16(&k, TQ[i]);
    /* (the first sequence, the shortest, gives the most a period; the period that makes a sequence takes no share, the
     * rest of it a little more) */
    int L = k.seek, sh = k.seq - 2 * k.ovl, share = (L * 256 + sh - 257) / (sh - 256) + 2;
    mdj_kl_free(&k);
    /* (the stretcher as the deck gets it: mdj_kl_init's setting) */
    uint64_t h1 = kt_run(syn, N, TQ[i], 256, -1, 4 * RATE, &m1), h0 = kt_run(syn, N, TQ[i], 256, 0, 4 * RATE, &m0);
    CHECK(
        h1 && h0 && m1 > 0 && (int)m1 <= share && (int)m0 >= L,
        "%s, set up as the deck has it: %u candidates at most in a period (its share of the seek's %d over the shortest sequence's %d frames less a period, plus two: %d); the library's order %u in one",
        TN[i], m1, L, sh, share, m0);
  }
  printf(
      "[4] the read positions: on a ramp naming its frames, the frame heard next is the one that comes out; the nominal one near it, moving by the tempo\n");
  {
    int n = RATE * 6;
    int16_t *ramp = malloc((size_t)n * 4);
    if (!ramp) {
      CHECK(0, "no memory");
      goto r5;
    }
    for (int i = 0; i < n; i++) {
      ramp[i * 2] = (int16_t)((int32_t)(i & 0xffff) - 32768);
      ramp[i * 2 + 1] = (int16_t)(i >> 16);
    }
    for (int t = 0; t < 3; t++) {
      mdj_kl_t k;
      if (mdj_kl_init(&k, RATE)) {
        CHECK(0, "%s: the stretcher could not be set up", TN[t]);
        continue;
      }
      mdj_kl_set_tempo_q16(&k, TQ[t]);
      kt_feed_t f = {ramp, n, 0};
      static int16_t o[256 * 2];
      long checked = 0, wrong = 0, before = 0, bwrong = 0, steps = 0, uneven = 0;
      int64_t worst = 0, prev = -1;
      /* half the seek, the tempo's drift over a sequence, two frames (the skip's fraction, the nominal one's floor) */
      int64_t drift = (int64_t)(k.seek + 1) / 2 +
                      ((int64_t)llabs((long long)(65536 - TQ[t])) * (k.seq - k.ovl) + 65535) / 65536 + 2;
      for (int p = 0; p < 4 * RATE / 256; p++) {
        for (int done = 0; done < 256;) {
          int need;
          while ((need = mdj_kl_need(&k)) > 0) {
            if (need > MDJ_KL_MAX_PUSH)
              need = MDJ_KL_MAX_PUSH;
            if (need > n - f.fed)
              need = (int)(n - f.fed);
            if (need <= 0 || !mdj_kl_push(&k, ramp + f.fed * 2, need))
              break;
            f.fed += need;
          }
          int64_t hb = mdj_kl_heard(&k), nb = mdj_kl_heard_nom_q16(&k) >> 16;
          int ob = k.ob_n;
          int got = mdj_kl_pull(&k, o + done * 2, 256 - done);
          if (!got) {
            CHECK(0, "%s: a pull gives nothing", TN[t]);
            break;
          }
          /* (a pull takes from one sequence: its frames at .. at+got-1) */
          int at = mdj_kl_seq_pos(&k) - got, first = k.nseq == 1;
          int64_t h0 = mdj_kl_heard(&k) - got;
          /* the deck's reading between pulls */
          if (ob > 0) {
            before++;
            if (hb != h0)
              bwrong++;
            int64_t e = llabs((long long)(nb - hb));
            if (e > worst)
              worst = e;
          }
          /* (outside a crossfade every frame out IS an input frame) */
          for (int j = 0; j < got; j++)
            if (first || at + j >= k.ovl) {
              int64_t v = (int64_t)(o[(done + j) * 2] + 32768) + ((int64_t)o[(done + j) * 2 + 1] << 16);
              checked++;
              if (v != h0 + j)
                wrong++;
            }
          done += got;
        }
        int64_t nm = mdj_kl_heard_nom_q16(&k);
        /* (exact in Q16 but across the first splice, where the library rounds its first skip) */
        if (prev >= 0) {
          steps++;
          if (llabs((long long)((nm - prev) - (int64_t)TQ[t] * 256)) > (k.nseq <= 2 ? 32768 : 0))
            uneven++;
        }
        prev = nm;
      }
      CHECK(
          checked > 100000 && !wrong && before > 100 && !bwrong && worst <= drift && !uneven,
          "%s: every frame out of a crossfade is the input frame named (%ld of %ld), and so is the frame heard next read between pulls (%ld of %ld); the nominal one within %lld frames of it (half the seek, the drift and a frame: %lld), moving by exactly the tempo period after period (%ld of %ld)",
          TN[t], checked - wrong, checked, before - bwrong, before, (long long)worst, (long long)drift, steps - uneven,
          steps);
      mdj_kl_free(&k);
    }
    free(ramp);
  }
r5:
  printf(
      "[5] the KEY SHIFT's extremes, tempo 0.5 and 2.0 (duration and pitch as above); the tempo moving 1.0, 1.25, 0.8\n");
  kt_tempo(0.5, 0, 0);
  kt_tempo(2.0, 0, 0);
  {
    mdj_kl_t k;
    if (mdj_kl_init(&k, RATE)) {
      CHECK(0, "the stretcher could not be set up");
      goto r6;
    }
    kt_feed_t f = {syn, N, 0};
    static int16_t o[256 * 2];
    static const int32_t T[3] = {65536, 81920, 52429};
    double used[3];
    for (int ph = 0; ph < 3; ph++) {
      /* (half a second on the new tempo first) */
      mdj_kl_set_tempo_q16(&k, T[ph]);
      for (int p = 0; p < RATE / 256 / 2; p++)
        kt_block(&k, &f, o, 256);
      /* the input pushed after each period, its least-squares slope (the FIFO's content swings by a sequence's input,
       * which two readings would carry) */
      double sx = 0, sy = 0, sxx = 0, sxy = 0, m = 0;
      int per = (int)(1.5 * RATE / 256);
      for (int p = 1; p <= per; p++) {
        kt_block(&k, &f, o, 256);
        double x = p * 256.0, y = (double)f.fed;
        m++;
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
      }
      used[ph] = (m * sxy - sx * sy) / (m * sxx - sx * sx);
    }
    mdj_kl_free(&k);
    CHECK(fabs(used[0] - 1.0) < 0.01 && fabs(used[1] / 1.25 - 1) < 0.01 && fabs(used[2] / 0.8 - 1) < 0.01,
          "the input used per frame out (1.5 s after half a second at each): %.4f at 1.0, %.4f at 1.25, %.4f at 0.8",
          used[0], used[1], used[2]);
  }
r6:
  printf("[6] the integer square root against the bench's digit-by-digit one\n");
  {
    long bad = 0, n6 = 0;
    uint64_t x = 88172645463325252ull;
    for (int b = 0; b < 64; b++) {
      uint64_t p = (uint64_t)1 << b, v[3] = {p - 1, p, p + 1};
      for (int j = 0; j < 3; j++) {
        n6++;
        if (mdj_kl__isqrt64(v[j]) != kt_isqrt_bench(v[j]))
          bad++;
      }
    }
    for (uint64_t q = 1; q < 4294967296ull; q += q / 3 + 1) {
      uint64_t v[3] = {q * q - 1, q * q, q * q + 1};
      for (int j = 0; j < 3; j++) {
        n6++;
        if (mdj_kl__isqrt64(v[j]) != kt_isqrt_bench(v[j]))
          bad++;
      }
    }
    {
      uint64_t v[3] = {0, ~0ull, ~0ull - 1};
      for (int j = 0; j < 3; j++) {
        n6++;
        if (mdj_kl__isqrt64(v[j]) != kt_isqrt_bench(v[j]))
          bad++;
      }
    }
    for (int i = 0; i < 200000; i++) {
      x ^= x << 13;
      x ^= x >> 7;
      x ^= x << 17;
      uint64_t v = x >> (i % 64);
      n6++;
      if (mdj_kl__isqrt64(v) != kt_isqrt_bench(v))
        bad++;
    }
    CHECK(
        !bad,
        "%ld values (powers of two and their neighbours, squares and theirs up to 2^64, 0 and 2^64-1, 200000 random of every size): %ld differ",
        n6, bad);
  }
  free(syn);
  /* (no word PASSED here: the leg of the tempo's checks greps for it) */
  printf("KEYLOCK [1] to [6]: %d failure(s)\n", fails - f0);
  return over();
}
#endif
