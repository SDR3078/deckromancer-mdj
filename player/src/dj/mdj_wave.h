/* mdj_wave.h — rekordbox's waveforms, read out of a track's analysis files and drawn: the overview of the whole track,
 * and the detail that scrolls past the playhead.
 *
 * The player works out no waveform itself. A track that has none in the export gets a plain bar (mdj_wave_draw_bar).
 * rekordbox has 150 entries for each second of the track, of three kinds:
 *   PWV5   colour, in the .EXT. u16 big-endian: red in bits 15-13, green 12-10, blue 9-7, the height 6-2 (0 to 31). Red
 *          is the bass, green the middle, blue the treble
 *   PWV3   blue, in the .DAT and the .EXT. u8: the height in bits 4-0, how white it is in 7-5
 *   PWV7   3 bands, in the .2EX. Three bytes, low, mid and high, 0 to 127: about in proportion to the peak in 20 to 200
 *          Hz, 200 Hz to 2 kHz and 2 to 16 kHz, as measured on real files
 *   PWV6   3 bands for the overview alone, in the .2EX: 1200 entries, each band with a scale of its own. It is taken
 *          only where there is no PWV7
 *
 * The overview's 480 columns are worked out once, as the track is loaded. The detail is drawn anew for every picture;
 * at the usual 6 s that is about two entries a column. Whole numbers only; drawn through mdj_draw.h. FINDINGS Addendum
 * 27 */
#ifndef MDJ_WAVE_H
#define MDJ_WAVE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../common/mdj_fb.h"
#include "../common/mdj_parts.h"

#define MDJ_OV_W 480 /* the overview's columns: the screen is as wide */

typedef struct {
  /* the detail: PWV5 as it is, or PWV3 where there is no PWV5 */
  uint16_t *det;
  uint32_t det_n;
  int det_is_colour;
  uint32_t det_per_sec; /* 150 */
  /* the overview. ov_h: the height of a column; ov_i: its highest entry, whose colour is looked up as it is drawn, for
   * the mode may have changed */
  uint8_t ov_h[MDJ_OV_W];
  uint32_t ov_i[MDJ_OV_W];
  int have_ov;
  /* the 3 bands: b3_n entries of three bytes, and the overview's columns. (The tag PWVC has three numbers near 100,
   * perhaps a gain for each band in percent: nothing uses them) */
  uint8_t *b3;
  uint32_t b3_n;
  uint8_t ov3[MDJ_OV_W][3];
  int have_b3, have_ov3;
  /* PWV3 out of the .DAT beside the colours of PWV5: mode 2 takes from there how white an entry is */
  uint8_t *mono;
  uint32_t mono_n;
  int mode; /* 0: RGB. 1: 3 bands, or RGB where the track has none. 2: blue */
  /* the detail's playhead at a quarter of the strip and not in the middle (WAVEFORM CURRENT POSITION = LEFT) */
  int pos_left;
  int overview_half; /* the overview grows from the bottom and not from the middle (OVERVIEW WAVEFORM TYPE = HALF) */
} mdj_wave_t;

/* the detail's zooms, in ms across the strip of 480 columns; the second at first. 3.2 s is the least that makes sense:
 * one entry a column */
#define MDJ_ZOOM_N       4
#define MDJ_ZOOM_DEFAULT 1
static const int MDJ_ZOOM_MS[MDJ_ZOOM_N] = {8000, 6000, 4000, 3200};

/* the colour of a PWV5 entry, as rekordbox and a CDJ draw it: its strongest band at full, the two others in proportion.
 * For the height alone says how loud it is, and the colour what it is made of: red is bass alone, orange and yellow
 * bass with the middle, blue treble, white all of it */
static inline uint16_t mdj_wave_colour565_calc(uint16_t v) {
  uint32_t r = (v >> 13) & 7, g = (v >> 10) & 7, b = (v >> 7) & 7;
  uint32_t m = r;
  if (g > m)
    m = g;
  if (b > m)
    m = b;
  /* silence: grey-blue */
  if (m == 0)
    return mdj_rgb565(70, 70, 90);
  uint32_t R = (r * 255) / m, G = (g * 255) / m, B = (b * 255) / m;
  return mdj_rgb565((uint8_t)R, (uint8_t)G, (uint8_t)B);
}

/* the same out of a table, which is made at the first use: the unit's core has no division, and a column needs one
 * here */
static inline uint16_t mdj_wave_colour565(uint16_t v) {
  static uint16_t tab[512];
  static int ready;
  if (!ready) {
    for (int i = 0; i < 512; i++)
      tab[i] = mdj_wave_colour565_calc((uint16_t)(i << 7));
    ready = 1;
  }
  return tab[(v >> 7) & 511];
}

static inline uint8_t mdj_wave_height(const mdj_wave_t *w, uint32_t i) {
  if (i >= w->det_n)
    return 0;
  return w->det_is_colour ? (uint8_t)((w->det[i] >> 2) & 31) : (uint8_t)(w->det[i] & 31);
}

/* the blue waveform's colour, from blue to white: wh 0 to 7 */
static inline uint16_t mdj_wave_blue565(uint8_t wh) {
  return mdj_rgb565((uint8_t)(60 + wh * 25), (uint8_t)(120 + wh * 18), 255);
}

static inline uint16_t mdj_wave_col(const mdj_wave_t *w, uint32_t i) {
  if (i >= w->det_n)
    return mdj_rgb565(40, 40, 50);
  if (w->det_is_colour) {
    if (w->mode != 2)
      return mdj_wave_colour565(w->det[i]);
    /* mode 2: how white it is, says the .DAT */
    if (w->mono && i < w->mono_n)
      return mdj_wave_blue565((uint8_t)(w->mono[i] >> 5));
    return mdj_wave_blue565((uint8_t)((w->det[i] >> 7) & 7)); /* (no .DAT: the treble stands for it) */
  }
  return mdj_wave_blue565((uint8_t)((w->det[i] >> 5) & 7));
}

/* the most entries of a detail that are taken: as many as the longest .EXT has that the player reads, with 3 bytes for
 * each in PWV3 and PWV5 together. That is 5 hours. In memory an entry of PWV3 takes two bytes, so without this a
 * damaged file full of them would take twice its own size */
#define MDJ_WAVE_MAX (MDJ_EXT_MAX / 3)

/* how many entries the waveform tag t has, `size` bytes each: as many as it says, but no more than are in it, nor than
 * MDJ_WAVE_MAX */
static inline uint32_t mdj_wave_entries(const mdj_part_t *t, uint32_t size) {
  uint32_t n = mdj_be32(t->p + 0x10);
  uint64_t have = (t->len - t->head) / size;
  if (n > have)
    n = (uint32_t)have;
  return n > MDJ_WAVE_MAX ? MDJ_WAVE_MAX : n;
}

/* the detail in an analysis file: where its entries are, how many (0: it has none), and of which kind (colour 1: PWV5,
 * else PWV3) */
typedef struct {
  const uint8_t *p;
  uint32_t n;
  int colour;
} mdj_wave_in_t;

static inline mdj_wave_in_t mdj_wave_find(const uint8_t *d, uint64_t n) {
  mdj_wave_in_t colour = {0, 0, 1}, blue = {0, 0, 0};
  mdj_walk_t tags;
  mdj_part_t t;
  if (!mdj_walk_tags(&tags, d, n))
    return blue;
  while (mdj_walk_next(&tags, &t)) {
    /* (a waveform tag says in its head how large an entry is, @0x0c, and how many there are, @0x10) */
    if (t.head < 0x18)
      continue;
    if (!memcmp(t.p, "PWV5", 4)) {
      colour.n = mdj_wave_entries(&t, 2);
      colour.p = t.p + t.head;
    } else if (!memcmp(t.p, "PWV3", 4)) {
      blue.n = mdj_wave_entries(&t, 1);
      blue.p = t.p + t.head;
    }
  }
  return colour.n ? colour : blue;
}

/* the detail and the overview out of an analysis file: the .EXT, or for want of it the .DAT. 0; -1: it has no
 * waveform */
static inline int mdj_wave_load(mdj_wave_t *w, const uint8_t *d, uint64_t n) {
  const mdj_wave_in_t in = mdj_wave_find(d, n);
  if (!in.n)
    return -1;
  w->det = (uint16_t *)malloc((size_t)in.n * 2);
  if (!w->det)
    return -1;
  for (uint32_t i = 0; i < in.n; i++)
    w->det[i] = in.colour ? mdj_be16(in.p + i * 2) : in.p[i];
  w->det_n = in.n;
  w->det_is_colour = (uint8_t)in.colour;
  w->det_per_sec = 150;
  /* the overview: each column has the height of the highest of its entries */
  for (int x = 0; x < MDJ_OV_W; x++) {
    uint32_t a = (uint32_t)((uint64_t)x * w->det_n / MDJ_OV_W), b = (uint32_t)((uint64_t)(x + 1) * w->det_n / MDJ_OV_W);
    if (b <= a)
      b = a + 1;
    uint8_t hmax = 0;
    uint32_t imax = a;
    for (uint32_t i = a; i < b && i < w->det_n; i++) {
      uint8_t h = mdj_wave_height(w, i);
      if (h > hmax) {
        hmax = h;
        imax = i;
      }
    }
    w->ov_h[x] = hmax;
    w->ov_i[x] = imax;
  }
  /* (its first use makes the table of the colours, with three divisions for each of 512: here, on the loader's thread,
   * and not with the first frame that is drawn) */
  if (w->det_is_colour)
    mdj_wave_colour565(0);
  w->have_ov = 1;
  return 0;
}

/* the .DAT's blue waveform kept beside the colours, for mode 2. -1: it has none, or the detail is that one itself */
static inline int mdj_wave_load_mono(mdj_wave_t *w, const uint8_t *d, uint64_t n) {
  mdj_walk_t tags;
  mdj_part_t t;
  if (!w->det_is_colour || !mdj_walk_tags(&tags, d, n))
    return -1;
  while (mdj_walk_next(&tags, &t)) {
    if (t.head < 0x18 || memcmp(t.p, "PWV3", 4))
      continue;
    uint32_t n3 = mdj_wave_entries(&t, 1);
    if (!n3)
      return -1;
    free(w->mono);
    w->mono = (uint8_t *)malloc(n3);
    if (!w->mono)
      return -1;
    memcpy(w->mono, t.p + t.head, n3);
    w->mono_n = n3;
    return 0;
  }
  return -1;
}

/* the 3 bands' overview: a column has the peak of each band over those of the n entries at e that fall into it, times
 * `scale`. 127 at most, for the strip is drawn through a table that ends there */
__attribute__((noinline, unused)) static void mdj_wave_overview3(mdj_wave_t *w, const uint8_t *e, uint32_t n,
                                                                 int scale) {
  for (uint32_t x = 0; x < MDJ_OV_W; x++) {
    uint32_t from = (uint32_t)((uint64_t)x * n / MDJ_OV_W);
    uint32_t to = (uint32_t)((uint64_t)(x + 1) * n / MDJ_OV_W);
    if (to <= from)
      to = from + 1;
    uint8_t peak[3] = {0, 0, 0};
    for (uint32_t i = from; i < to && i < n; i++)
      for (int k = 0; k < 3; k++)
        if (e[i * 3 + k] > peak[k])
          peak[k] = e[i * 3 + k];
    for (int k = 0; k < 3; k++) {
      int v = peak[k] * scale;
      w->ov3[x][k] = (uint8_t)(v > 127 ? 127 : v);
    }
  }
  w->have_ov3 = 1;
}

/* the 3 bands out of a .2EX, n bytes at d; after mdj_wave_load. The block at d is taken over: the waveform stays in it,
 * moved to its front, and the rest is given back. So the file is in memory once, not twice, which for a long track is
 * megabytes. FINDINGS Addendum 102 §1 */
static inline int mdj_wave_take3(mdj_wave_t *w, uint8_t *d, uint64_t n) {
  mdj_walk_t tags;
  mdj_part_t t;
  const uint8_t *p7 = 0, *p6 = 0;
  uint32_t n7 = 0, n6 = 0;
  int tagged = mdj_walk_tags(&tags, d, n);
  while (tagged && mdj_walk_next(&tags, &t)) {
    if (t.head < 0x14)
      continue;
    else if (!memcmp(t.p, "PWV7", 4)) {
      n7 = mdj_wave_entries(&t, 3);
      p7 = t.p + t.head;
    } else if (!memcmp(t.p, "PWV6", 4)) {
      n6 = mdj_wave_entries(&t, 3);
      p6 = t.p + t.head;
    }
  }
  if (p7 && n7) {
    /* (the overview from PWV7 too, so that both have one scale) */
    mdj_wave_overview3(w, p7, n7, 1);
    memmove(d, p7, (size_t)n7 * 3);
    free(w->b3);
    w->b3 = d;
    void *fit = realloc(w->b3, (size_t)n7 * 3);
    /* (if that is refused, the block stays as it was) */
    if (fit)
      w->b3 = (uint8_t *)fit;
    w->b3_n = n7;
    w->have_b3 = 1;
    return 0;
  }
  /* (its values go up to about 63 only, so they are doubled. Its bands have scales of their own, the treble's about
   * twice as high) */
  if (p6 && n6)
    mdj_wave_overview3(w, p6, n6, 2);
  free(d);
  return -1;
}

/* the 3 bands given up, so that RGB is drawn: how many bytes that frees */
static inline uint64_t mdj_wave_drop3(mdj_wave_t *w) {
  const uint64_t had = (uint64_t)w->b3_n * 3;
  free(w->b3);
  w->b3 = 0;
  w->b3_n = 0;
  w->have_b3 = 0;
  return had;
}

/* how many bytes a track's waveforms take */
static inline uint64_t mdj_wave_ram(const mdj_wave_t *w) {
  return (uint64_t)w->det_n * 2 + w->mono_n + (uint64_t)w->b3_n * 3;
}

static inline void mdj_wave_free(mdj_wave_t *w) {
  free(w->det);
  free(w->b3);
  free(w->mono);
  memset(w, 0, sizeof *w);
}

/* the 3 bands' colours, as a CDJ-3000 has them */
#define MDJ_B3_LOW  mdj_rgb565(40, 90, 255)
#define MDJ_B3_MID  mdj_rgb565(255, 160, 40)
#define MDJ_B3_HIGH mdj_rgb565(255, 255, 255)

/* the height in pixels for each value of a band, worked out once a strip: the unit's core has no division, and one
 * costs about 200 instructions (FINDINGS Addendum 29) */
static inline void mdj_wave_htab(int half, uint8_t tab[128]) {
  for (int v = 0; v < 128; v++)
    tab[v] = (uint8_t)(v * half / 127);
}

/* a vertical line, cut off where it leaves the strip [ylo,yhi]. (In the half-high overview the columns stand on the
 * strip's bottom row) */
static inline void mdj_wave_vline(mdj_fb_t *f, int x, int y, int h, uint16_t c, int ylo, int yhi) {
  if (y < ylo) {
    h -= ylo - y;
    y = ylo;
  }
  if (y + h - 1 > yhi)
    h = yhi - y + 1;
  if (h > 0)
    mdj_fb_vline(f, x, y, h, c);
}

/* a column in 3 bands, from the middle line `mid` up and down: the low band's bar, the mid one over it, the high one on
 * top, so high as hl, hm and hh say. Each pixel is written once. dim: it has been played */
static inline void mdj_wave_col3h(mdj_fb_t *f, int x, int mid, int hl, int hm, int hh, int dim, int ylo, int yhi) {
  uint16_t cl = MDJ_B3_LOW, cm = MDJ_B3_MID, ch = MDJ_B3_HIGH;
  if (dim) {
    cl = mdj_rgb565(16, 36, 100);
    cm = mdj_rgb565(100, 64, 16);
    ch = mdj_rgb565(110, 110, 110);
  }
  if (hl < 0)
    hl = 0;
  if (hm < 0)
    hm = 0;
  if (hh < 0)
    hh = 0;
  int hmax = hl;
  if (hm > hmax)
    hmax = hm;
  if (hh > hmax)
    hmax = hh;
  if (hmax <= 0)
    return;
  /* from the middle line outwards: up to t1 high, then up to t2 mid, then up to hmax low */
  int t1 = hh, t2 = hm > t1 ? hm : t1;
  if (hh > 0)
    mdj_wave_vline(f, x, mid - t1, 2 * t1 + 1, ch, ylo, yhi);
  else if (hm > 0)
    mdj_wave_vline(f, x, mid, 1, cm, ylo, yhi);
  else
    mdj_wave_vline(f, x, mid, 1, cl, ylo, yhi);
  if (t2 > t1) {
    int n = t2 - t1;
    mdj_wave_vline(f, x, mid - t2, n, cm, ylo, yhi);
    mdj_wave_vline(f, x, mid + t1 + 1, n, cm, ylo, yhi);
  }
  if (hmax > t2) {
    int n = hmax - t2;
    mdj_wave_vline(f, x, mid - hmax, n, cl, ylo, yhi);
    mdj_wave_vline(f, x, mid + t2 + 1, n, cl, ylo, yhi);
  }
}

/* a column in colour, as a CDJ shades it: a dark bar of height h, and a bright one of 3/4 h in it */
static inline void mdj_wave_colrgb(mdj_fb_t *f, int x, int mid, int h, uint16_t c, int ylo, int yhi) {
  uint16_t cd = mdj_rgb565((uint8_t)(((c >> 11) & 31) * 5), (uint8_t)(((c >> 5) & 63) * 2), (uint8_t)((c & 31) * 5));
  if (h < 0)
    return;
  int hc = (h * 3) >> 2;
  mdj_wave_vline(f, x, mid - hc, 2 * hc + 1, c, ylo, yhi);
  if (h > hc) {
    int n = h - hc;
    mdj_wave_vline(f, x, mid - h, n, cd, ylo, yhi);
    mdj_wave_vline(f, x, mid + hc + 1, n, cd, ylo, yhi);
  }
}

/* the playhead's column in a detail that is wd wide */
static inline int mdj_wave_px(const mdj_wave_t *w, int wd) {
  return w->pos_left ? wd / 4 : wd / 2;
}

/* With which entry does a column begin? floor(((pos * wd + (x - px) * span) * per_sec) / (rate * wd)). From one column
 * to the next that grows by the same step, so its quotient and its remainder are carried on, and no column costs a
 * division */
typedef struct {
  int64_t q, r, den, qs, rs;
} mdj_colstep_t;

static inline void mdj_colstep_init(mdj_colstep_t *c, int64_t num0, int64_t step, int64_t den) {
  c->den = den;
  c->q = num0 / den;
  c->r = num0 % den;
  if (c->r < 0) {
    c->q--;
    c->r += den;
  }
  c->qs = step / den;
  c->rs = step % den;
}

static inline void mdj_colstep_next(mdj_colstep_t *c) {
  c->q += c->qs;
  c->r += c->rs;
  if (c->r >= c->den) {
    c->q++;
    c->r -= c->den;
  }
}

static inline int mdj_wave_use3(const mdj_wave_t *w) {
  return w->mode == 1 && w->have_b3;
}

/* ---- drawing ---- */
/* a track without a waveform: a plain bar as long as the track, and the playhead goes along it. What was played is
 * dark, what is still to come bright. px: the playhead's column. FINDINGS Addendum 104 §1 */
#define MDJ_OV_BAR 8 /* the bar's height */

static inline void mdj_wave_draw_bar(mdj_fb_t *f, int x0, int y0, int wd, int ht, int px) {
  const int y = y0 + (ht - MDJ_OV_BAR) / 2;
  mdj_fb_fill(f, x0, y, wd, MDJ_OV_BAR, mdj_rgb565(110, 110, 135));
  mdj_fb_fill(f, x0, y, px < wd ? px : wd, MDJ_OV_BAR, mdj_rgb565(40, 40, 54));
}

/* the overview: the whole track, darker where it was played, with the loop, the CUE point and the playhead */
static inline void mdj_wave_draw_overview(mdj_fb_t *f, const mdj_wave_t *w, int x0, int y0, int wd, int ht,
                                          uint32_t pos_frame, uint32_t total_frames, uint32_t cue_frame,
                                          uint32_t loop_in, uint32_t loop_out) {
  /* the loop's tint is mixed in as the strip is drawn (mdj_fb_tint_on) */
  int lp = total_frames && loop_out != 0xffffffffu && loop_in < loop_out, lx = 0, rx = 0;
  if (lp) {
    lx = (int)((uint64_t)loop_in * wd / total_frames);
    rx = (int)((uint64_t)loop_out * wd / total_frames);
    if (rx <= lx)
      rx = lx + 1;
    mdj_fb_tint_on(f, x0 + lx, y0, rx - lx, ht, 255, 150, 0, 90);
  }
  mdj_fb_fill(f, x0, y0, wd, ht, mdj_rgb565(12, 12, 16));
  if (!total_frames)
    return;
  /* HALF: the columns grow from the bottom row, and the strip cuts off their lower half */
  int half = w->overview_half;
  int mid = half ? y0 + ht - 1 : y0 + ht / 2;
  int hmaxpx = half ? ht - 2 : ht / 2 - 1;
  int px = (int)((uint64_t)pos_frame * wd / total_frames);
  int ylo = y0, yhi = y0 + ht - 1;
  int sx = 0, sacc = 0; /* (sx: x * MDJ_OV_W / wd, without a division) */
  if (!w->have_ov)
    mdj_wave_draw_bar(f, x0, y0, wd, ht, px);
  else if (mdj_wave_use3(w) && w->have_ov3) { /* 3 bands */
    uint8_t ht3[128];
    mdj_wave_htab(hmaxpx, ht3);
    for (int x = 0; x < wd; x++) {
      mdj_wave_col3h(f, x0 + x, mid, ht3[w->ov3[sx][0]], ht3[w->ov3[sx][1]], ht3[w->ov3[sx][2]], x < px, ylo, yhi);
      sacc += MDJ_OV_W;
      while (sacc >= wd) {
        sx++;
        sacc -= wd;
      }
    }
  } else {
    uint8_t h31[32];
    for (int v = 0; v < 32; v++)
      h31[v] = (uint8_t)(v * hmaxpx / 31);
    for (int x = 0; x < wd; x++) {
      int h = h31[w->ov_h[sx] & 31];
      uint16_t c = mdj_wave_col(w, w->ov_i[sx]);
      if (x < px) { /* (played: darker) */
        c = mdj_rgb565((uint8_t)(((c >> 11) & 31) * 4), (uint8_t)(((c >> 5) & 63) * 2), (uint8_t)((c & 31) * 4));
      }
      mdj_wave_vline(f, x0 + x, mid - h, 2 * h + 1, c, ylo, yhi);
      sacc += MDJ_OV_W;
      while (sacc >= wd) {
        sx++;
        sacc -= wd;
      }
    }
  }
  mdj_fb_tint_off(f);
  if (lp) {
    mdj_fb_fill(f, x0 + lx, y0, 1, ht, mdj_rgb565(255, 140, 0));
    mdj_fb_fill(f, x0 + rx, y0, 1, ht, mdj_rgb565(255, 140, 0));
  }
  if (cue_frame) {
    int cx = (int)((uint64_t)cue_frame * wd / total_frames);
    mdj_fb_fill(f, x0 + cx, y0, 1, ht, mdj_rgb565(255, 80, 80));
  }
  mdj_fb_fill(f, x0 + px, y0, 1, ht, mdj_rgb565(255, 255, 255));
}

/* how many frames the detail shows for a zoom of span_ms, wd columns wide: at least one entry for each column */
__attribute__((noinline, unused)) static int64_t mdj_wave_span_frames(const mdj_wave_t *w, int wd, uint32_t rate,
                                                                      int span_ms) {
  uint32_t best_ps = w->det_per_sec ? w->det_per_sec : 150;
  int64_t span = ((int64_t)span_ms * rate) / 1000, min_span = ((int64_t)wd * rate) / best_ps;
  return span < min_span ? min_span : span;
}

/* the detail: span_ms of the track around the playhead. A column shows the highest of all the entries that fall into
 * it, and not just any one: so a short peak is seen at every zoom. beat_frames, beat_nums: the beats in view, and which
 * of the bar each is */
static inline void mdj_wave_draw_detail(mdj_fb_t *f, const mdj_wave_t *w, int x0, int y0, int wd, int ht,
                                        uint32_t pos_frame, uint32_t rate, int span_ms, const uint32_t *beat_frames,
                                        uint32_t nbeats, const uint8_t *beat_nums) {
  mdj_fb_fill(f, x0, y0, wd, ht, mdj_rgb565(8, 8, 12));
  int mid = y0 + ht / 2;
  int half = ht / 2 - 1;
  const int columns = w->det_n ? wd : 0;                     /* (no waveform: the beats and the playhead alone) */
  int64_t span = mdj_wave_span_frames(w, wd, rate, span_ms); /* so many frames across the strip */
  /* (ia: the first entry of column x, ib: that of the next one) */
  uint32_t ps = w->det_per_sec ? w->det_per_sec : 150;
  mdj_colstep_t cs;
  int px = mdj_wave_px(w, wd);
  int ylo = y0, yhi = y0 + ht - 1;
  mdj_colstep_init(&cs, ((int64_t)pos_frame * wd - (int64_t)px * span) * ps, span * ps, (int64_t)rate * wd);
  uint8_t ht3[128];
  if (mdj_wave_use3(w))
    mdj_wave_htab(half, ht3);
  uint8_t h31[32];
  for (int v = 0; v < 32; v++)
    h31[v] = (uint8_t)(v * half / 31);
  for (int x = 0; x < columns; x++) {
    int64_t ia = cs.q;
    mdj_colstep_next(&cs);
    int64_t ib = cs.q;
    if (ib <= ia)
      ib = ia + 1;
    if (ib <= 0)
      continue;
    if (mdj_wave_use3(w)) { /* 3 bands: the peak of each over the column's entries */
      int lo = 0, mi = 0, hi = 0, any = 0;
      for (int64_t i = ia; i < ib; i++) {
        if (i < 0 || i >= (int64_t)w->b3_n)
          continue;
        const uint8_t *e = w->b3 + (size_t)i * 3;
        if (e[0] > lo)
          lo = e[0];
        if (e[1] > mi)
          mi = e[1];
        if (e[2] > hi)
          hi = e[2];
        any = 1;
      }
      if (!any)
        continue;
      mdj_wave_col3h(f, x0 + x, mid, ht3[lo & 127], ht3[mi & 127], ht3[hi & 127], 0, ylo, yhi);
      continue;
    }
    if (w->det_n) { /* the height and the colour of the highest entry */
      uint8_t hm = 0;
      uint32_t im = 0;
      int any = 0;
      for (int64_t i = ia; i < ib; i++) {
        if (i < 0 || i >= (int64_t)w->det_n)
          continue;
        uint8_t hh = mdj_wave_height(w, (uint32_t)i);
        if (!any || hh > hm) {
          hm = hh;
          im = (uint32_t)i;
          any = 1;
        }
      }
      if (!any)
        continue;
      mdj_wave_colrgb(f, x0 + x, mid, h31[hm & 31], mdj_wave_col(w, im), ylo, yhi);
    }
  }
  /* the beats: the first of a bar white and over the whole height, the others short and grey */
  for (uint32_t bi = 0; bi < nbeats; bi++) {
    int64_t dx = (((int64_t)beat_frames[bi] - (int64_t)pos_frame) * wd) / span + px;
    if (dx < 0 || dx >= wd)
      continue;
    int tall = (beat_nums && beat_nums[bi] == 1);
    mdj_fb_fill(f, x0 + (int)dx, y0, 1, tall ? ht : ht / 5,
                tall ? mdj_rgb565(255, 255, 255) : mdj_rgb565(140, 140, 160));
  }
  mdj_fb_fill(f, x0 + px, y0, 2, ht, mdj_rgb565(255, 60, 60)); /* playhead */
}

/* the detail with the active loop on it, when there is one (`loop`), as on a CDJ: an amber band, mixed in as the strip
 * is drawn (mdj_fb_tint_on), a bar along the bottom, and a line at each end */
static inline void mdj_wave_draw_detail_loop(mdj_fb_t *f, const mdj_wave_t *w, int x0, int y0, int wd, int ht,
                                             uint32_t pos_frame, uint32_t rate, int span_ms,
                                             const uint32_t *beat_frames, uint32_t nbeats, const uint8_t *beat_nums,
                                             int loop, uint32_t loop_in, uint32_t loop_out) {
  int64_t xi = 0, xo = 0;
  int la = 0, lb = 0;
  if (loop) {
    int64_t span = mdj_wave_span_frames(w, wd, rate, span_ms);
    int px = mdj_wave_px(w, wd);
    xi = (((int64_t)loop_in - (int64_t)pos_frame) * wd) / span + px;
    xo = (((int64_t)loop_out - (int64_t)pos_frame) * wd) / span + px;
    if (xo > 0 && xi < wd) {
      la = xi < 0 ? 0 : (int)xi;
      lb = xo > wd ? wd : (int)xo;
    } else
      loop = 0;
  }
  if (loop && lb > la)
    mdj_fb_tint_on(f, x0 + la, y0, lb - la, ht, 255, 150, 0, 70);
  mdj_wave_draw_detail(f, w, x0, y0, wd, ht, pos_frame, rate, span_ms, beat_frames, nbeats, beat_nums);
  mdj_fb_tint_off(f);
  if (loop) {
    if (lb > la)
      mdj_fb_fill(f, x0 + la, y0 + ht - 4, lb - la, 4, mdj_rgb565(255, 150, 0));
    if (xi >= 0 && xi < wd)
      mdj_fb_fill(f, x0 + (int)xi, y0, 2, ht, mdj_rgb565(255, 170, 30));
    if (xo >= 0 && xo < wd)
      mdj_fb_fill(f, x0 + (int)xo - 1, y0, 2, ht, mdj_rgb565(255, 170, 30));
  }
}

/* ---- the markers, drawn over the waveforms ----
 * One for each hot cue, memory cue and loop: where it is, `out` for a loop's end (else MDJ_NOCUE), its colour, and a
 * hot cue's letter (0 for a memory cue). A hot cue is a line with its letter in a box on top. A memory cue is a line
 * with a small triangle. A loop has a bar along the bottom as well, up to a line at its end */
/* name: a memory cue's comment, shown in the detail. active: it is an active loop (mdj_cue_active) */
typedef struct {
  uint32_t frame, out;
  uint8_t r, g, b;
  char label;
  const char *name;
  uint8_t active;
} mdj_marker_t;
#ifndef MDJ_NOCUE
#define MDJ_NOCUE 0xffffffffu
#endif
static inline void mdj_marker_glyph(mdj_fb_t *f, int x, int y0, int ht, const mdj_marker_t *m, uint16_t c,
                                    int letters) {
  if (m->label && letters) {
    mdj_fb_fill(f, x - 4, y0, 9, 11, c);
    char l[2] = {m->label, 0};
    mdj_fb_print(f, &MDJ_F_SMALL, x - 2, y0, l, mdj_rgb565(0, 0, 0), 0);
  } else {
    /* triangle; an active loop: two of them */
    for (int i = 0; i < 4; i++)
      mdj_fb_fill(f, x - 3 + i, y0 + i, 7 - 2 * i, 1, c);
    if (m->active)
      for (int i = 0; i < 4; i++)
        mdj_fb_fill(f, x - 3 + i, y0 + 5 + i, 7 - 2 * i, 1, c);
  }
  (void)ht;
}

static inline void mdj_wave_draw_markers_overview(mdj_fb_t *f, int x0, int y0, int wd, int ht, uint32_t total_frames,
                                                  const mdj_marker_t *m, int n) {
  if (!total_frames)
    return;
  for (int i = 0; i < n; i++) {
    uint16_t c = mdj_rgb565(m[i].r, m[i].g, m[i].b);
    int x = x0 + (int)((uint64_t)m[i].frame * wd / total_frames);
    if (x >= x0 + wd)
      continue;
    if (m[i].out != MDJ_NOCUE && m[i].out > m[i].frame) {
      int xo = x0 + (int)((uint64_t)m[i].out * wd / total_frames);
      if (xo > x0 + wd)
        xo = x0 + wd;
      mdj_fb_fill(f, x, y0 + ht - 3, xo - x, 3, c);
      mdj_fb_fill(f, xo, y0, 1, ht, c);
    }
    /* (no letters in the overview) */
    mdj_fb_fill(f, x, y0, 1, ht, c);
    mdj_marker_glyph(f, x, y0, ht, &m[i], c, 0);
  }
}

/* WITH SLIP ON the overview has marks of their own for the two places, as on a CDJ (FINDINGS Addendum 107 §3g): yellow
 * where the music is, `pos`; and white where the track is that runs on behind it, `line` (no slip: the same place).
 * They lie over all the rest, and a black column on either side of each lets them stand out on every colour. The
 * music's is on top, so in a slip the track's comes out from behind it */
#define MDJ_OV_PLACE 2 /* so many columns wide */

static inline void mdj_wave_draw_place(mdj_fb_t *f, int x0, int y0, int wd, int ht, uint32_t frame,
                                       uint32_t total_frames, uint16_t c) {
  int x = (int)((uint64_t)frame * wd / total_frames);
  if (x > wd - MDJ_OV_PLACE) /* (at the track's end it stands in the last columns) */
    x = wd - MDJ_OV_PLACE;
  mdj_fb_fill(f, x0 + x - 1, y0, MDJ_OV_PLACE + 2, ht, mdj_rgb565(0, 0, 0));
  mdj_fb_fill(f, x0 + x, y0, MDJ_OV_PLACE, ht, c);
}

static inline void mdj_wave_draw_slip(mdj_fb_t *f, int x0, int y0, int wd, int ht, uint32_t pos, uint32_t line,
                                      uint32_t total_frames) {
  if (!total_frames)
    return;
  if (line != pos)
    mdj_wave_draw_place(f, x0, y0, wd, ht, line, total_frames, mdj_rgb565(255, 255, 255));
  mdj_wave_draw_place(f, x0, y0, wd, ht, pos, total_frames, mdj_rgb565(255, 255, 0));
}

#define MDJ_WAVE_NAME_W 72 /* so wide a memory cue's name may be: 12 letters */

/* so many columns at the right end belong to the zoom's words: mdj_ui.h prints "ZOOM 6s" or "ZOOM 3.2s" there, six
 * columns from the edge */
static inline int mdj_wave_zoom_w(int span_ms) {
  return 6 + (span_ms % 1000 ? 9 : 7) * 6;
}

static inline void mdj_wave_draw_markers_detail(mdj_fb_t *f, const mdj_wave_t *w, int x0, int y0, int wd, int ht,
                                                uint32_t pos_frame, uint32_t rate, int span_ms, const mdj_marker_t *m,
                                                int n) {
  int64_t span = mdj_wave_span_frames(w, wd, rate, span_ms);
  int px = mdj_wave_px(w, wd);
  for (int i = 0; i < n; i++) {
    uint16_t c = mdj_rgb565(m[i].r, m[i].g, m[i].b);
    int64_t dx = (((int64_t)m[i].frame - (int64_t)pos_frame) * wd) / span + px;
    int64_t dxo = (m[i].out != MDJ_NOCUE) ? (((int64_t)m[i].out - (int64_t)pos_frame) * wd) / span + px : dx;
    if (m[i].out != MDJ_NOCUE && m[i].out > m[i].frame && dxo > 0 && dx < wd) {
      int a = dx < 0 ? 0 : (int)dx, b = dxo > wd ? wd : (int)dxo;
      mdj_fb_fill(f, x0 + a, y0 + ht - 4, b - a, 4, c);
      if (dxo >= 0 && dxo < wd)
        mdj_fb_fill(f, x0 + (int)dxo, y0, 1, ht, c);
    }
    if (dx < 0 || dx >= wd)
      continue;
    mdj_fb_fill(f, x0 + (int)dx, y0, 1, ht, c);
    mdj_marker_glyph(f, x0 + (int)dx, y0, ht, &m[i], c, 1);
    if (m[i].name && m[i].name[0]) {
      /* a memory cue's name beside its marker, as far as the zoom's words */
      int room = wd - mdj_wave_zoom_w(span_ms) - (int)dx - 6;
      if (room > MDJ_WAVE_NAME_W)
        room = MDJ_WAVE_NAME_W;
      if (room > 0)
        mdj_fb_print(f, &MDJ_F_SMALL, x0 + (int)dx + 6, y0 + (m[i].active ? 12 : 1), m[i].name, c, room);
    }
  }
}
#endif
