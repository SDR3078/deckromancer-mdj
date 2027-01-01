/* flac_make.h — a FLAC of a made-up sound, written here (release A64; FINDINGS Addendum 102 §12). Every frame of it is
 * known, its place in the track and its bytes in the file, and so is every sample a reader must give: so a test can
 * damage it and say what must be heard.
 *
 *   fm_make(&f, kind)      a FLAC of that kind, its sound, and where each of its frames stands; fm_free(&f)
 *
 * The frames take turns with what the format has: channels by themselves, left and side, side and right, mid and side;
 * constant, verbatim, fixed predictors of every order and a linear one; one part of residual or four. No sample pair of
 * the sound is (0, 0): silence is never the track's. */
#ifndef FLAC_MAKE_H
#define FLAC_MAKE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  int channels, bits;
  uint32_t block; /* how many of the track's frames each of its frames has (the last one may have fewer) */
  /* 1: the blocks change their size, and a header gives the place of its first frame instead of its own number */
  int changing;
  uint32_t total;  /* the track's frames, at 44.1 kHz */
  uint64_t number; /* what its first frame calls itself: 0, but in a piece cut out of a longer file */
  uint32_t seed;   /* another seed, another sound */
  /* 1 (16 bits, mono): in every 16th frame the samples themselves look like the header of the frame before it */
  int trap;
  /* what few encoders write, or none by the rules; 1: */
  int steady;  /* (changing:) the blocks all have one size, and the headers give places all the same */
  int lying;   /* the bit in its headers that says which of the two their numbers are is the wrong one */
  int larger;  /* its own header names blocks of twice the size */
  int longest; /* its frames' headers are as long as can be: size and rate written out behind them */
} fm_kind_t;

typedef struct {
  fm_kind_t k;
  uint8_t *b; /* the file */
  size_t n, room;
  int frames;
  size_t *off;           /* where each of its frames begins; off[frames] is the file's end */
  uint32_t *at;          /* and its place in the track; at[frames] is the track's end */
  int16_t *song;         /* what a reader gives for it: 16 bits, two channels */
  int32_t *raw;          /* (its samples, channel after channel) */
  uint32_t bit, bits_in; /* (the byte that is being written) */
} fm_t;

/* ---- bits and checksums ---- */
static void fm_byte(fm_t *f, uint32_t v) {
  if (f->n == f->room) {
    f->room = f->room * 2 + 4096;
    f->b = realloc(f->b, f->room);
    if (!f->b)
      abort();
  }
  f->b[f->n++] = (uint8_t)v;
}

static void fm_bits(fm_t *f, uint32_t v, int n) {
  for (int i = n - 1; i >= 0; i--) {
    f->bit = f->bit << 1 | (v >> i & 1);
    if (++f->bits_in < 8)
      continue;
    fm_byte(f, f->bit & 255);
    f->bits_in = 0;
  }
}

static void fm_align(fm_t *f) {
  while (f->bits_in)
    fm_bits(f, 0, 1);
}

static uint32_t fm_crc(const uint8_t *b, size_t n, uint32_t poly, int width) {
  const uint32_t top = 1u << (width - 1), all = (top << 1) - 1;
  uint32_t c = 0;
  while (n--) {
    c ^= (uint32_t)*b++ << (width - 8);
    for (int i = 0; i < 8; i++)
      c = (c & top ? c << 1 ^ poly : c << 1) & all;
  }
  return c;
}

/* ---- the sound ---- */
static uint32_t fm_noise(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  return x ^ x >> 16;
}

static int32_t fm_triangle(uint32_t phase, int32_t height) {
  int32_t p = (int32_t)(phase >> 16);
  if (p > 32767)
    p = 65535 - p;
  return (int32_t)((int64_t)(p - 16384) * height / 16384);
}

/* the sample of channel c at frame t, in the kind's width */
static int32_t fm_sample(const fm_kind_t *k, uint32_t t, int c) {
  int32_t v = fm_triangle(t * (3000000u + k->seed * 77777u + (uint32_t)c * 1111111u), 9000) +
              fm_triangle(t * (k->seed * 191u + 700001u), 4000);
  v += (int32_t)(fm_noise(t * 8u + (uint32_t)c + k->seed * 1000003u) & 127) - 64;
  if (!v)
    v = 1;
  if (k->bits == 8) {
    v >>= 8;
    return v ? v : 1;
  }
  if (k->bits == 16)
    return v;
  return (int32_t)((uint32_t)v << (k->bits - 16)) | (int32_t)(fm_noise(t + 99u) & ((1u << (k->bits - 16)) - 1));
}

static int16_t fm_s16(const fm_kind_t *k, int32_t v) {
  return (int16_t)((int32_t)((uint32_t)v << (32 - k->bits)) >> 16);
}

/* ---- one frame ---- */
/* the residual of n samples behind the first `order` of them, Rice-coded, in one part or in four */
static void fm_residual(fm_t *f, const int64_t *r, uint32_t n, uint32_t order) {
  const uint32_t parts = n % 4 == 0 && n / 4 > order && n >= 64 ? 4 : 1;
  int wide = 0;
  uint32_t k[4];
  for (uint32_t p = 0; p < parts; p++) {
    uint64_t sum = 0;
    const uint32_t from = p ? p * (n / parts) : order, to = (p + 1) * (n / parts);
    for (uint32_t i = from; i < to; i++)
      sum += (uint64_t)(r[i] < 0 ? -r[i] : r[i]);
    uint64_t mean = to > from ? sum * 2 / (to - from) : 0;
    for (k[p] = 0; k[p] < 30 && (mean >> k[p]) > 1; k[p]++) {
    }
    if (k[p] > 14)
      wide = 1;
  }
  fm_bits(f, (uint32_t)wide, 2);
  fm_bits(f, parts == 4 ? 2 : 0, 4);
  for (uint32_t p = 0; p < parts; p++) {
    const uint32_t from = p ? p * (n / parts) : order, to = (p + 1) * (n / parts);
    fm_bits(f, k[p], wide ? 5 : 4);
    for (uint32_t i = from; i < to; i++) {
      uint64_t u = r[i] < 0 ? (uint64_t)(-r[i]) * 2 - 1 : (uint64_t)r[i] * 2;
      for (uint64_t q = u >> k[p]; q; q--)
        fm_bits(f, 0, 1);
      fm_bits(f, 1, 1);
      if (k[p])
        fm_bits(f, (uint32_t)(u & ((1ull << k[p]) - 1)), (int)k[p]);
    }
  }
}

/* one channel's n samples, `bits` wide each, in the way that is `turn`'s */
static void fm_subframe(fm_t *f, const int64_t *x, uint32_t n, int bits, uint32_t turn) {
  static int64_t r[65536];
  int same = 1;
  for (uint32_t i = 1; i < n && same; i++)
    same = x[i] == x[0];
  if (same) { /* a constant */
    fm_bits(f, 0, 8);
    fm_bits(f, (uint32_t)x[0], bits);
    return;
  }
  if (turn % 16 == 7 || n < 8) { /* the samples as they are */
    fm_bits(f, 1 << 1, 8);
    for (uint32_t i = 0; i < n; i++)
      fm_bits(f, (uint32_t)x[i], bits);
    return;
  }
  const int linear = turn % 8 == 3;
  const uint32_t order = linear ? 2 : turn % 5;
  for (uint32_t i = order; i < n; i++) {
    static const int C[5][4] = {{0}, {1}, {2, -1}, {3, -3, 1}, {4, -6, 4, -1}};
    int64_t guess = 0;
    for (uint32_t j = 0; j < order; j++)
      guess += C[order][j] * x[i - 1 - j];
    r[i] = x[i] - guess;
  }
  fm_bits(f, (linear ? 0x20 | (order - 1) : 0x08 | order) << 1, 8);
  for (uint32_t i = 0; i < order; i++)
    fm_bits(f, (uint32_t)x[i], bits);
  if (linear) { /* its coefficients: 2 and -1, 4 bits each, no shift */
    fm_bits(f, 3, 4);
    fm_bits(f, 0, 5);
    fm_bits(f, 2, 4);
    fm_bits(f, 15, 4);
  }
  fm_residual(f, r, n, order);
}

static void fm_number(fm_t *f, uint64_t v) { /* as UTF-8 does, up to 36 bits */
  if (v < 128) {
    fm_byte(f, (uint32_t)v);
    return;
  }
  int more = 1;
  while (more < 6 && v >> (6 * more + 6 - more))
    more++;
  fm_byte(f, (0xffu << (7 - more) & 255) | (uint32_t)(v >> (6 * more)));
  while (more--)
    fm_byte(f, 0x80 | (uint32_t)(v >> (6 * more) & 63));
}

/* the track's frames from `at` on, n of them, as the file's frame number i */
static void fm_frame(fm_t *f, int i, uint32_t at, uint32_t n) {
  static int64_t x[2][65536];
  const fm_kind_t *k = &f->k;
  const size_t from = f->n;
  const int way = k->channels == 2 ? (const int[]){1, 8, 9, 10}[i % 4] : k->channels - 1;
  uint32_t size = 7;
  for (uint32_t c = 2; c < 6; c++)
    if (n == 576u << (c - 2))
      size = c;
  for (uint32_t c = 8; c < 16; c++)
    if (n == 256u << (c - 8))
      size = c;
  if (n == 192)
    size = 1;
  if (size == 7 && n <= 256)
    size = 6;
  if (k->longest)
    size = 7;
  fm_byte(f, 0xff);
  fm_byte(f, 0xf8 | (uint32_t)(k->changing ^ k->lying));
  fm_byte(f, size << 4 | (k->longest ? 13 : i % 2 ? 9 : 0));
  fm_byte(f, (uint32_t)way << 4 | (i % 3 ? k->bits == 8 ? 2u : k->bits == 16 ? 8u : 12u : 0u));
  fm_number(f, k->number + (k->changing ? at : (uint64_t)i));
  if (size == 6)
    fm_byte(f, n - 1);
  if (size == 7) {
    fm_byte(f, (n - 1) >> 8);
    fm_byte(f, (n - 1) & 255);
  }
  if (k->longest) {
    fm_byte(f, 44100 >> 8);
    fm_byte(f, 44100 & 255);
  }
  fm_byte(f, fm_crc(f->b + from, f->n - from, 0x07, 8));
  for (int c = 0; c < k->channels; c++) {
    int64_t *y = x[0];
    int bits = k->bits;
    for (uint32_t j = 0; j < n; j++) {
      const int64_t l = f->raw[at + j], r = k->channels > 1 ? f->raw[f->k.total + at + j] : 0;
      y[j] = way < 8    ? f->raw[(size_t)c * k->total + at + j]
             : way == 8 ? (c ? l - r : l)
             : way == 9 ? (c ? r : l - r)
             : c        ? l - r
                        : (l + r) >> 1;
    }
    /* (the difference takes a bit more) */
    if (way >= 8 && c == (way == 9 ? 0 : 1))
      bits++;
    fm_subframe(f, y, n, bits, (uint32_t)i + (uint32_t)c * 3);
  }
  fm_align(f);
  const uint32_t crc = fm_crc(f->b + from, f->n - from, 0x8005, 16);
  fm_byte(f, crc >> 8);
  fm_byte(f, crc & 255);
}

/* ---- the file ---- */
static void fm_make(fm_t *f, fm_kind_t k) {
  memset(f, 0, sizeof *f);
  f->k = k;
  /* (blocks that change: from a quarter of the largest on) */
  const uint32_t least = k.changing && !k.steady ? k.block / 4 : k.block;
  f->raw = malloc((size_t)k.total * (size_t)k.channels * sizeof *f->raw);
  f->song = malloc((size_t)k.total * 4);
  f->off = malloc((k.total / least + 3) * sizeof *f->off);
  f->at = malloc((k.total / least + 3) * sizeof *f->at);
  if (!f->raw || !f->song || !f->off || !f->at)
    abort();
  for (int c = 0; c < k.channels; c++)
    for (uint32_t t = 0; t < k.total; t++)
      f->raw[(size_t)c * k.total + t] = fm_sample(&k, t, c);
  for (uint32_t i = 7; k.trap && (i + 1) * k.block <= k.total; i += 16) {
    /* (those are the ones whose samples stand in the file as they are: fm_subframe) */
    const uint8_t h[6] = {0xff,
                          0xf8,
                          0xc9,
                          0x08,
                          (uint8_t)(i - 1),
                          (uint8_t)fm_crc((const uint8_t[]){0xff, 0xf8, 0xc9, 0x08, (uint8_t)(i - 1)}, 5, 0x07, 8)};
    for (int j = 0; j < 3; j++)
      f->raw[i * k.block + 1000 + (uint32_t)j] = (int16_t)(h[2 * j] << 8 | h[2 * j + 1]);
  }
  for (uint32_t t = 0; t < k.total; t++) {
    f->song[t * 2] = fm_s16(&k, f->raw[t]);
    f->song[t * 2 + 1] = fm_s16(&k, f->raw[k.channels > 1 ? k.total + t : t]);
  }
  static const uint8_t mark[8] = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34};
  for (int i = 0; i < 8; i++)
    fm_byte(f, mark[i]);
  fm_bits(f, least, 16);
  fm_bits(f, k.larger ? k.block * 2 : k.block, 16);
  fm_bits(f, 0, 24);
  fm_bits(f, 0, 24);
  fm_bits(f, 44100, 20);
  fm_bits(f, (uint32_t)k.channels - 1, 3);
  fm_bits(f, (uint32_t)k.bits - 1, 5);
  fm_bits(f, 0, 4);
  fm_bits(f, k.total, 32);
  for (int i = 0; i < 16; i++)
    fm_byte(f, 0);
  for (uint32_t at = 0; at < k.total; f->frames++) {
    uint32_t n = k.changing && !k.steady ? least + fm_noise((uint32_t)f->frames + 7) % (k.block - least + 1) : k.block;
    if (n > k.total - at)
      n = k.total - at;
    f->off[f->frames] = f->n;
    f->at[f->frames] = at;
    fm_frame(f, f->frames, at, n);
    at += n;
  }
  f->off[f->frames] = f->n;
  f->at[f->frames] = k.total;
}

static void fm_free(fm_t *f) {
  free(f->raw);
  free(f->song);
  free(f->off);
  free(f->at);
  free(f->b);
  memset(f, 0, sizeof *f);
}
#endif
