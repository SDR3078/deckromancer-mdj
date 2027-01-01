/* mdj_keylock.h — the keylock (MASTER TEMPO, and what KEY SHIFT needs of it): SoundTouch's TDStretch in integer C. The
 * tempo changes, and the pitch stays.
 *
 * How it works. The input is cut into sequences of `seq` frames, 40 to 90 ms by the tempo. Each is played as it is, so
 * the pitch stays. The next one begins where the input has moved on by the tempo times the frames played. From there on
 * it looks through `seek` frames, 15 to 20 ms by the tempo, for the place whose first `ovl` frames are most like the
 * end of the sequence before: the normalized cross-correlation, with more weight towards the middle. The two are faded
 * into each other over these `ovl` frames, 256 at 44.1 kHz.
 *
 * That search is dear: 3.3 to 3.5 M instructions, 9 ms of the unit's core at one a cycle, and an audio period has 5.8.
 * So it is spread over the periods that play the sequence before (mdj_kl_pull; DECISIONS Q127). The sound is the same
 * bit for bit. The deck's audio thread runs all this (mdj_deck_render.h): nothing is allocated after mdj_kl_init, there
 * is no lock, and there are whole numbers only (SAFETY D5).
 *
 * Licence (SoundTouch's TDStretch.cpp, kept as it is there; the licence's full text is player/src/COPYING.soundtouch):
 *
 *   SoundTouch audio processing library
 *   Copyright (c) Olli Parviainen
 *
 *   This library is free software; you can redistribute it and/or
 *   modify it under the terms of the GNU Lesser General Public
 *   License as published by the Free Software Foundation; either
 *   version 2.1 of the License, or (at your option) any later version.
 *
 *   This library is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *   Lesser General Public License for more details.
 *
 *   You should have received a copy of the GNU Lesser General Public
 *   License along with this library; if not, write to the Free Software
 *   Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * This file is a work based on SoundTouch 2.4.1 (Author: Copyright (c) Olli Parviainen, oparviai 'at' iki.fi,
 * http://www.surina.net/soundtouch; codeberg.org/soundtouch/soundtouch, commit
 * f738b1132ec1fd56efc90367898244cf52d9e6a5): its source/SoundTouch/TDStretch.cpp and FIFOSampleBuffer.cpp, under the
 * same licence (LGPL-2.1-or-later). The player that includes it is GPL-2.0-or-later as a whole (it links libmad), which
 * LGPL-2.1 §3 allows.
 *
 * Changes (LGPL-2.1 §2a), with their dates:
 *   2026-11-17  C++ to C, and whole numbers only. It is the library's build for whole-number samples
 *               (SOUNDTOUCH_INTEGER_SAMPLES), stereo, with its default settings: the lengths by the tempo
 *               (TDStretch::calcSeqParameters), an overlap of 8 ms rounded to a power of two, the full seek. The
 *               library has double and float in some places, which the unit's core would have to emulate. Here the
 *               tempo, nominalSkip and skipFract are in Q16; calcSeqParameters' rules are exact fractions, rounded as
 *               there; the score of a candidate, (corr / sqrt(norm) + 0.1) * (1 - 0.25 tmp^2), is in 64 bits (corr /
 *               sqrt(norm) in Q12 by an integer square root and one division, the weight as the whole number 4L^2 -
 *               (2i - L)^2; the first best wins, as there); adaptNormalizer's average is in Q8; overlapStereo's
 *               division by its length is the shift that rounds toward zero. The FIFOs are allocated once, for tempos
 *               0.1 to 4. Sums of 32 bits wrap as the library's `long` does on the ARM. The sound was compared bit for
 *               bit with the library's own build, on the host and on the ARMv5.
 *   2026-11-21  The search is made candidate by candidate while the sequence before plays, where the library makes it
 *               whole as the next one begins. A candidate's value depends on the input behind the skip, on the end of
 *               the sequence before and on the normalizer's bits. All of them are fixed until the next sequence is
 *               made, and the tempo sets none. So the values are kept (s_c, s_mn), and the best is picked as the
 *               library picks it, over the seek of that moment; if the tempo has made that longer meanwhile, the rest
 *               is worked out then. tests/keylock_test.c holds it against the whole search at once (`spread` 0). The
 *               sums that wrap are written in unsigned numbers. A stereo frame is read as one word of 32 bits in the
 *               correlations. The square root is made bit by bit. An unchanged tempo returns at once. Added: which
 *               frame is heard (mdj_kl_heard, mdj_kl_heard_nom_q16). Left out: the quick seek.
 *   2026-12-24  Added: mdj_kl_tail, the frames that follow a sequence which is played out. */
#ifndef MDJ_KEYLOCK_H
#define MDJ_KEYLOCK_H
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

/* the most frames that the deck pushes at once: the input FIFO has room for them above the largest sampleReq */
#define MDJ_KL_MAX_PUSH  4096
#define MDJ_KL_TEMPO_MIN 6554        /* 0.1 */
#define MDJ_KL_TEMPO_MAX (4 * 65536) /* 4.0 */

typedef struct {
  int rate;
  int ovl, ovl_bits;  /* overlapLength, a power of two, and which one */
  int bits;           /* overlapDividerBitsNorm (adaptNormalizer moves it) */
  int seq, seek, req; /* seekWindowLength, seekLength, sampleReq: by the tempo */
  int32_t tempo_q16;
  int64_t nom_skip_q16, skip_fract_q16;
  uint32_t maxnorm;
  int64_t maxnormf_q8;
  int beginning; /* isBeginning: the first sequence after a reset has no splice */
  int16_t *mid;  /* the end of the last sequence, which the next one fades in over */
  /* the input FIFO: frames in[in_beg .. in_beg+in_n). in_abs: how many frames since the reset came before in[in_beg] */
  int16_t *in;
  int in_cap, in_beg, in_n;
  int64_t in_abs;
  /* the output FIFO: what is left of the sequence that plays */
  int16_t *ob;
  int ob_cap, ob_beg, ob_n;
  /* the search for the next sequence's place, made while this one plays */
  /* 1: spread, the deck's. 0: whole as the sequence is made, the library's order (keylock_test) */
  int spread;
  int s_done;     /* candidates 0 .. s_done-1 are made, on the input from in_abs on */
  int64_t s_norm; /* the sliding norm after candidate s_done-1 */
  /* for each candidate: corr / sqrt(norm) in Q12, and what it gives the normalizer's maximum */
  int64_t *s_c;
  uint32_t *s_mn;
  int s_cap;
  /* the sequence that plays, for the question which frame is heard */
  int have_seq, seq_len;
  int64_t seq_s, seq_nom_q16;
  int32_t seq_tempo_q16;
  uint32_t nseq, ncand; /* sequences made and candidates worked out since init (the tests') */
} mdj_kl_t;

/* TDStretch::calcSeqParameters with its automatic settings: seq = 320/3 - 100/3 t ms, 40 to 90; seek = 65/3 - 10/3 t
 * ms, 15 to 20; each (int)(x + 0.5). With t = q / 65536 these are exact fractions */
static inline void mdj_kl__calc_seq(mdj_kl_t *b) {
  int64_t q = b->tempo_q16, u = 65536;
  int64_t s3 = 320 * u - 100 * q; /* 3 * 65536 * seq */
  int seq_ms = s3 < 40 * 3 * u ? 40 : s3 > 90 * 3 * u ? 90 : (int)((2 * s3 + 3 * u) / (6 * u));
  int64_t k3 = 65 * u - 10 * q; /* 3 * 65536 * seek */
  int seek_ms = k3 < 15 * 3 * u ? 15 : k3 > 20 * 3 * u ? 20 : (int)((2 * k3 + 3 * u) / (6 * u));
  b->seq = (b->rate * seq_ms) / 1000;
  if (b->seq < 2 * b->ovl)
    b->seq = 2 * b->ovl;
  b->seek = (b->rate * seek_ms) / 1000;
}

/* TDStretch::setTempo. The deck sets the tempo before every block, so an unchanged one returns at once */
static inline void mdj_kl_set_tempo_q16(mdj_kl_t *b, int32_t q) {
  if (q < MDJ_KL_TEMPO_MIN)
    q = MDJ_KL_TEMPO_MIN;
  else if (q > MDJ_KL_TEMPO_MAX)
    q = MDJ_KL_TEMPO_MAX;
  if (q == b->tempo_q16)
    return;
  b->tempo_q16 = q;
  mdj_kl__calc_seq(b);
  b->nom_skip_q16 = (int64_t)q * (b->seq - b->ovl);
  int intskip = (int)((b->nom_skip_q16 + 32768) >> 16);
  int a = intskip + b->ovl;
  if (a < b->seq)
    a = b->seq;
  b->req = a + b->seek;
}

/* TDStretch::calculateOverlapLength (integer build): the power of two nearest rate*8ms, (int)(log2(x) + 0.5) - 1
 * clamped to 3..9, the overlap 2^(that + 1). n = round(log2 x) is the largest n with 2^(2n-1) <= x^2, i.e. 2^(2n-1) *
 * 10^6 <= (rate*8)^2 */
static inline void mdj_kl__calc_overlap(mdj_kl_t *b) {
  int64_t x1000 = (int64_t)b->rate * 8, x2 = x1000 * x1000;
  int n = 0;
  while (n < 25 && ((int64_t)1 << (2 * (n + 1) - 1)) * 1000000 <= x2)
    n++;
  int pure = n - 1;
  if (pure > 9)
    pure = 9;
  if (pure < 3)
    pure = 3;
  b->ovl_bits = pure + 1;
  b->ovl = 1 << b->ovl_bits;
  b->bits = pure;
}

/* TDStretch::clearInput and clear, and what is kept for the search and for the frame that is heard: after a seek, when
 * the sound begins to come through here, when SLIP comes back */
__attribute__((noinline, unused)) static void mdj_kl_reset(mdj_kl_t *b) {
  b->in_beg = b->in_n = 0;
  b->ob_beg = b->ob_n = 0;
  memset(b->mid, 0, (size_t)b->ovl * 4);
  b->beginning = 1;
  b->maxnorm = 0;
  b->maxnormf_q8 = (int64_t)100000000 * 256;
  b->skip_fract_q16 = 0;
  b->in_abs = 0;
  b->s_done = 0;
  b->s_norm = 0;
  b->have_seq = 0;
  b->seq_len = 0;
  b->seq_s = 0;
  b->seq_nom_q16 = 0;
  b->seq_tempo_q16 = b->tempo_q16;
}

static inline void mdj_kl_free(mdj_kl_t *b) {
  free(b->mid);
  free(b->in);
  free(b->ob);
  free(b->s_c);
  free(b->s_mn);
  b->mid = 0;
  b->in = 0;
  b->ob = 0;
  b->s_c = 0;
  b->s_mn = 0;
}

/* allocates all that it uses, once: 73 KB at 44.1 kHz, the output's rate, at which the deck runs it. -1: no memory */
static inline int mdj_kl_init(mdj_kl_t *b, uint32_t rate) {
  memset(b, 0, sizeof *b);
  b->rate = (int)rate;
  b->spread = 1;
  mdj_kl__calc_overlap(b);
  /* the largest sampleReq at any tempo: a sequence of 40 ms at 4.0, or one of 90 ms at the bottom, with a seek of 20
   * ms */
  int swmax = (int)rate * 90 / 1000, skmax = (int)rate * 20 / 1000, sw40 = (int)rate * 40 / 1000;
  int reqmax = (int)(((int64_t)MDJ_KL_TEMPO_MAX * (sw40 - b->ovl) + 32768) >> 16) + b->ovl;
  if (reqmax < swmax)
    reqmax = swmax;
  reqmax += skmax;
  b->in_cap = reqmax + MDJ_KL_MAX_PUSH + 64;
  b->ob_cap = swmax + 64;
  b->s_cap = skmax + 1;
  b->mid = (int16_t *)calloc((size_t)b->ovl * 2, 2);
  b->in = (int16_t *)calloc((size_t)b->in_cap * 2, 2);
  b->ob = (int16_t *)calloc((size_t)b->ob_cap * 2, 2);
  b->s_c = (int64_t *)calloc((size_t)b->s_cap, sizeof(int64_t));
  b->s_mn = (uint32_t *)calloc((size_t)b->s_cap, sizeof(uint32_t));
  /* (all looked at before any is used) */
  if (!b->mid || !b->in || !b->ob || !b->s_c || !b->s_mn) {
    mdj_kl_free(b);
    return -1;
  }
  mdj_kl_set_tempo_q16(b, 65536);
  mdj_kl_reset(b);
  return 0;
}

/* floor(sqrt(v)), bit by bit from its top one */
static inline uint64_t mdj_kl__isqrt64(uint64_t v) {
  if (!v)
    return 0;
  /* (that is sqrt(v) < 2^(floor(log2 v)/2 + 1)) */
  uint32_t r = 0, bit = 1u << ((63 - __builtin_clzll(v)) >> 1);
  for (; bit; bit >>= 1) {
    uint32_t t = r | bit;
    if ((uint64_t)t * t <= v)
      r = t;
  }
  return r;
}

/* corr / sqrt(norm) in Q12 (a norm <= 0 counts as 1, as the library's `norm < 1e-9 ? 1.0 : norm`) */
static inline int64_t mdj_kl__cnorm_q12(int32_t corr, int64_t norm) {
  if (norm <= 0)
    return (int64_t)corr * 4096;
  uint64_t den =
      norm < ((int64_t)1 << 38) ? mdj_kl__isqrt64((uint64_t)norm << 24) : mdj_kl__isqrt64((uint64_t)norm) << 12;
  if (!den)
    den = 1;
  int64_t x = ((int64_t)corr * 16777216) / (int64_t)den;
  const int64_t lim = (int64_t)1 << 37;
  return x > lim ? lim : x < -lim ? -lim : x;
}

/* (c + 0.1) * weight with c in Q12: (10 c + 4096) * W, where W = 4L^2 - (2i - L)^2 is the weight times 4L^2 (exact) */
static inline int64_t mdj_kl__score(int64_t c_q12, int64_t W) {
  return (10 * c_q12 + 4096) * W;
}

/* the sum over `frames` stereo frames of (m.L*c.L + m.R*c.R) >> bits. The pair's sum and the sum of those wrap as the
 * library's int and long do on the ARM. A frame is read as one word of 32 bits: the FIFOs and the mid buffer are
 * aligned for it, and the unit's core multiplies the halves with SMULBB and SMLATT. Which half comes first makes no
 * difference */
typedef uint32_t __attribute__((may_alias, aligned(4))) mdj_kl_frame_t;

static inline uint32_t mdj_kl__dot(const int16_t *m, const int16_t *c, int frames, int bits) {
  const mdj_kl_frame_t *pm = (const mdj_kl_frame_t *)(const void *)m, *pc = (const mdj_kl_frame_t *)(const void *)c;
  uint32_t acc = 0;
  for (int i = 0; i < frames; i++) {
    uint32_t a = pm[i], d = pc[i];
    uint32_t p =
        (uint32_t)((int32_t)(int16_t)a * (int16_t)d) + (uint32_t)((int32_t)(int16_t)(a >> 16) * (int16_t)(d >> 16));
    acc += (uint32_t)((int32_t)p >> bits);
  }
  return acc;
}

/* TDStretch::calcCrossCorr (integer): the first candidate. *mn: what it gives the normalizer's maximum (lnorm) */
static inline int32_t mdj_kl__xcorr(const mdj_kl_t *b, const int16_t *m, int64_t *norm, uint32_t *mn) {
  int frames = ((2 * b->ovl) & -8) / 2;
  uint32_t corr = mdj_kl__dot(m, b->mid, frames, b->bits), lnorm = mdj_kl__dot(m, m, frames, b->bits);
  *mn = lnorm;
  *norm = (int64_t)lnorm;
  return (int32_t)corr;
}

/* TDStretch::calcCrossCorrAccumulate (integer): the next candidates, the norm moved on by a frame. *mn: what it gives
 * the normalizer's maximum, the norm held to 0 .. 2^32-1 (the library: `if (norm > maxnorm) maxnorm = (unsigned
 * long)norm`) */
static inline int32_t mdj_kl__xcorr_acc(const mdj_kl_t *b, const int16_t *m, int64_t *norm, uint32_t *mn) {
  int bits = b->bits, il = (2 * b->ovl) & -8;
  uint32_t ln = 0;
  int i;
  for (i = 1; i <= 2; i++)
    ln -= (uint32_t)((m[-i] * m[-i]) >> bits);
  uint32_t corr = mdj_kl__dot(m, b->mid, il / 2, bits);
  i = il;
  for (int j = 0; j < 2; j++) {
    i--;
    ln += (uint32_t)((m[i] * m[i]) >> bits);
  }
  *norm += (int32_t)ln;
  *mn = *norm <= 0 ? 0 : *norm > 0xFFFFFFFFLL ? 0xFFFFFFFFu : (uint32_t)*norm;
  return (int32_t)corr;
}

/* the search for the next sequence's place: up to k candidates more, as far as the seek goes and the FIFO has them.
 * (Candidate i reads the frames i-1 .. i+ovl-1 from in_abs on) */
static inline void mdj_kl__search(mdj_kl_t *b, int k) {
  /* (looked up each time, for a push may have moved the FIFO to the front) */
  const int16_t *ref = b->in + (size_t)b->in_beg * 2;
  int L = b->seek < b->s_cap ? b->seek : b->s_cap;
  while (k > 0 && b->s_done < L && b->s_done + b->ovl <= b->in_n) {
    int i = b->s_done;
    int64_t norm = b->s_norm;
    uint32_t mn;
    int32_t corr = i ? mdj_kl__xcorr_acc(b, ref + 2 * i, &norm, &mn) : mdj_kl__xcorr(b, ref, &norm, &mn);
    b->s_c[i] = mdj_kl__cnorm_q12(corr, norm);
    b->s_mn[i] = mn;
    b->s_norm = norm;
    b->s_done++;
    b->ncand++;
    k--;
  }
}

/* TDStretch::adaptNormalizer: maxnormf = 0.9 maxnormf + 0.1 maxnorm (Q8 here, float there) */
static inline void mdj_kl__adapt(mdj_kl_t *b) {
  if (b->maxnorm > 1000 || b->maxnormf_q8 > (int64_t)40000000 * 256) {
    b->maxnormf_q8 = (9 * b->maxnormf_q8 + (int64_t)b->maxnorm * 256 + 5) / 10;
    if (b->maxnorm > 800000000u && b->bits < 16) {
      b->bits++;
      if (b->maxnorm > 1600000000u)
        b->bits++;
    } else if (b->maxnormf_q8 < (int64_t)1000000 * 256 && b->bits > 0)
      b->bits--;
  }
  b->maxnorm = 0;
}

/* TDStretch::seekBestOverlapPositionFull: the candidates that are not made yet, then the first best of [0, seek),
 * and the normalizer with the maximum over them. (The library's running maximum is the largest of what each one
 * gives it) */
static inline int mdj_kl__seek_best(mdj_kl_t *b) {
  /* (that many frames are in the FIFO, for sampleReq is seek + ovl at least) */
  int L = b->seek;
  mdj_kl__search(b, L);
  int64_t L4 = 4 * (int64_t)L * L, best = mdj_kl__score(b->s_c[0], L4 - (int64_t)L * L);
  int bo = 0;
  uint32_t mx = b->s_mn[0];
  for (int i = 1; i < L; i++) {
    int64_t dd = 2 * i - L, s = mdj_kl__score(b->s_c[i], L4 - dd * dd);
    if (s > best) {
      best = s;
      bo = i;
    }
    if (b->s_mn[i] > mx)
      mx = b->s_mn[i];
  }
  if (mx > b->maxnorm)
    b->maxnorm = mx;
  mdj_kl__adapt(b);
  return bo;
}

/* TDStretch::overlapStereo (integer): (in*i + mid*(L-i)) / L, L a power of two: the shift that rounds toward zero */
static inline void mdj_kl__overlap(const mdj_kl_t *b, int16_t *o, const int16_t *in) {
  int L = b->ovl, sh = b->ovl_bits;
  int32_t rnd = L - 1;
  for (int i = 0; i < L; i++) {
    int32_t t = L - i;
    int c2 = 2 * i;
    int32_t v0 = in[c2] * i + b->mid[c2] * t, v1 = in[c2 + 1] * i + b->mid[c2 + 1] * t;
    o[c2] = (int16_t)((v0 + ((v0 >> 31) & rnd)) >> sh);
    o[c2 + 1] = (int16_t)((v1 + ((v1 >> 31) & rnd)) >> sh);
  }
}

/* one pass of the loop in TDStretch::processSamples: a sequence into the output FIFO, which is empty. The next search
 * begins on the input from the new in_abs on. The mid buffer and the normalizer stay as they are until it is used */
static inline int mdj_kl__process(mdj_kl_t *b) {
  if (b->in_n < b->req)
    return 0;
  const int16_t *ib = b->in + (size_t)b->in_beg * 2;
  int offset = 0, L = b->ovl;
  b->ob_beg = 0;
  b->ob_n = 0;
  /* where the input stands by the tempo alone, before this sequence's skip (Q16) */
  int64_t x_q16 = b->in_abs * 65536 + b->skip_fract_q16;
  if (!b->beginning) {
    offset = mdj_kl__seek_best(b);
    mdj_kl__overlap(b, b->ob, ib + 2 * offset);
    b->ob_n = L;
    b->seq_s = b->in_abs + offset;
    /* (the middle of the seek: the first skip, below, aims there) */
    b->seq_nom_q16 = x_q16 + (int64_t)b->seek * 32768;
    offset += L;
  } else {
    b->beginning = 0;
    /* tempo*overlapLength + 0.5*seekLength + 0.5 */
    int skip = (int)(((int64_t)b->tempo_q16 * L + (int64_t)32768 * b->seek + 32768) >> 16);
    b->skip_fract_q16 -= (int64_t)skip * 65536;
    if (b->skip_fract_q16 <= -b->nom_skip_q16)
      b->skip_fract_q16 = -b->nom_skip_q16;
    b->seq_s = b->in_abs;
    b->seq_nom_q16 = x_q16;
  }
  b->have_seq = 1;
  b->seq_len = b->ob_n;
  b->seq_tempo_q16 = b->tempo_q16;
  /* (the library's "just in case, shouldn't really happen": sampleReq is enough for it) */
  if (b->in_n < offset + b->seq - L)
    return 0;
  int temp = b->seq - 2 * L;
  memcpy(b->ob + (size_t)b->ob_n * 2, ib + (size_t)offset * 2, (size_t)temp * 4);
  b->ob_n += temp;
  b->seq_len = b->ob_n;
  memcpy(b->mid, ib + (size_t)(offset + temp) * 2, (size_t)L * 4);
  b->skip_fract_q16 += b->nom_skip_q16;
  /* (int) truncates */
  int ovlskip = (int)(b->skip_fract_q16 >= 0 ? (b->skip_fract_q16 >> 16) : -((-b->skip_fract_q16) >> 16));
  b->skip_fract_q16 -= (int64_t)ovlskip * 65536;
  if (ovlskip > b->in_n)
    ovlskip = b->in_n;
  b->in_beg += ovlskip;
  b->in_n -= ovlskip;
  b->in_abs += ovlskip;
  b->nseq++;
  b->s_done = 0;
  b->s_norm = 0;
  /* the library's order: the whole search. (It makes it as the next sequence begins; the values are the same) */
  if (!b->spread)
    mdj_kl__search(b, b->seek);
  return b->ob_n;
}

/* ---- what the deck calls (mdj_deck_render.h): while need() is above 0 push that many frames, MDJ_KL_MAX_PUSH at most
 * at once; then pull ---- */
/* how many frames have to be pushed before a pull gives any. 0 while a sequence plays, then what the next one needs
 * (sampleReq) */
static inline int mdj_kl_need(const mdj_kl_t *b) {
  if (b->ob_n > 0)
    return 0;
  int n = b->req - b->in_n;
  return n > 0 ? n : 0;
}

/* how many frames were taken: all, or 0 where there is no room. The FIFO is moved to the front when its end is reached
 * (FIFOSampleBuffer's rewind) */
static inline int mdj_kl_push(mdj_kl_t *b, const int16_t *src, int n) {
  if (n <= 0)
    return 0;
  if (b->in_beg + b->in_n + n > b->in_cap) {
    if (b->in_n + n > b->in_cap)
      return 0;
    memmove(b->in, b->in + (size_t)b->in_beg * 2, (size_t)b->in_n * 4);
    b->in_beg = 0;
  }
  memcpy(b->in + (size_t)(b->in_beg + b->in_n) * 2, src, (size_t)n * 4);
  b->in_n += n;
  return n;
}

/* up to max frames of output; 0: it needs input. Each pull makes its share of the next search: as many of the
 * candidates that are left as its frames are of what is left of the sequence, rounded up, so the last pull makes the
 * rest. The pull that makes a sequence takes no share, unless it is the last as well, for the deck has rendered all the
 * input for it in the same block. FINDINGS Addendum 76 §1 */
static inline int mdj_kl_pull(mdj_kl_t *b, int16_t *out, int max) {
  if (max <= 0)
    return 0;
  int made = 0;
  if (b->ob_n == 0) {
    if (!mdj_kl__process(b))
      return 0;
    made = 1;
  }
  int n = b->ob_n < max ? b->ob_n : max;
  if (b->spread && !b->beginning && !(made && n < b->ob_n)) {
    int c = b->seek - b->s_done;
    if (c > 0)
      mdj_kl__search(b, (int)(((int64_t)c * n + b->ob_n - 1) / b->ob_n));
  }
  memcpy(out, b->ob + (size_t)b->ob_beg * 2, (size_t)n * 4);
  b->ob_beg += n;
  b->ob_n -= n;
  return n;
}

/* n frames that follow the sequence which plays, once it is played out: its own end, which is kept for the next one to
 * fade in over. So there are `ovl` of them at most. It is for a deck that goes elsewhere then and begins afresh
 * (mdj_kl_reset): nothing is used up by it */
static inline int mdj_kl_tail(const mdj_kl_t *b, int16_t *out, int n) {
  if (n > b->ovl)
    n = b->ovl;
  memcpy(out, b->mid, (size_t)n * 4);
  return n;
}

/* ---- which frame is heard, counted in the input since the reset ---- */
/* the end of what was pushed */
static inline int64_t mdj_kl_avail(const mdj_kl_t *b) {
  return b->in_abs + b->in_n;
}

/* the frame that is heard next, exactly. Frame i of a sequence is frame seq_s + i of the input. (Its first `ovl` frames
 * fade in over those that follow the sequence before.) With no sequence made since the reset, the first of the FIFO */
static inline int64_t mdj_kl_heard(const mdj_kl_t *b) {
  return b->have_seq ? b->seq_s + (b->seq_len - b->ob_n) : b->in_abs;
}

/* the same by the tempo alone (Q16): where the sequence begins by the tempo, and on from there at the tempo. This one
 * runs on smoothly from sequence to sequence. The exact one goes at 1.0 inside a sequence and jumps between two, to
 * where the search has found the best place: by half the seek at most, 7.5 to 10 ms. (When the tempo changes the seek,
 * this one jumps too, by half of the change) */
static inline int64_t mdj_kl_heard_nom_q16(const mdj_kl_t *b) {
  return b->have_seq ? b->seq_nom_q16 + (int64_t)b->seq_tempo_q16 * (b->seq_len - b->ob_n) : b->in_abs * 65536;
}
#endif
