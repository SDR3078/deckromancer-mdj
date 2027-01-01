/* mdj_draw.h — what is drawn into a frame: boxes, pictures, text; and the frame's way onto the panel, copied or
 * flipped. mdj_fb.h includes it at its end. */

/* ---- drawing. Every primitive takes the frame's own coordinates (upright); with turn (two buffers on a panel that
 * scans its frames turned) pixel (x,y) lands at (w-1-x, h-1-y), so a rectangle lands as the rectangle (w-x-w', h-y-h').
 * Inside the tint window (mdj_fb_tint_on) the colour is blended as it is written. No primitive reads the frame. ---- */
static inline uint32_t mdj_fb_c32(uint16_t c) {
  uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
  return ((r << 3) << 16) | ((g << 2) << 8) | (b << 3);
}

/* the tint's blend of one RGB565 colour: (tr,tg,tb) at ta/256, per channel */
static inline uint16_t mdj_fb_blend(const mdj_fb_t *f, uint16_t c) {
  int cr = (c >> 11) & 31, cg = (c >> 5) & 63, cb = c & 31, a = f->ta;
  cr += ((f->tr >> 3) - cr) * a >> 8;
  cg += ((f->tg >> 2) - cg) * a >> 8;
  cb += ((f->tb >> 3) - cb) * a >> 8;
  return (uint16_t)((cr << 11) | (cg << 5) | cb);
}

static inline void mdj_fb_pixel(mdj_fb_t *f, int x, int y, uint16_t c565) {
  if ((unsigned)x >= (unsigned)f->w || (unsigned)y >= (unsigned)f->h)
    return;
  if (f->ta && x >= f->tx0 && x < f->tx1 && y >= f->ty0 && y < f->ty1)
    c565 = mdj_fb_blend(f, c565);
  if (f->turn) {
    x = f->w - 1 - x;
    y = f->h - 1 - y;
  }
  uint8_t *row = mdj_fb_backbuf(f) + (size_t)y * f->stride;
  if (f->bpp == 16) {
    ((uint16_t *)row)[x] = c565;
  } else if (f->bpp == 32) {
    ((uint32_t *)row)[x] = mdj_fb_c32(c565);
  }
}

/* a rectangle already clipped to the frame, in one colour, where it lands (turned when turn is set; no tint window
 * here) */
__attribute__((noinline, unused)) static void mdj_fb_fill0(mdj_fb_t *f, int x, int y, int w, int h, uint16_t c) {
  if (w <= 0 || h <= 0)
    return;
  if (f->turn) {
    x = f->w - x - w;
    y = f->h - y - h;
  }
  if (f->bpp == 16) {
    uint32_t cc = ((uint32_t)c << 16) | c;
    uint8_t *base = mdj_fb_backbuf(f) + (size_t)y * f->stride + (size_t)x * 2;
    for (int yy = 0; yy < h; yy++, base += f->stride) {
      uint16_t *row = (uint16_t *)base;
      int n = w;
      /* up to a word's boundary first, then two pixels a store. A write does not bring a line into the ARM926's cache:
       * each store goes out through the write buffer, so fewer and wider ones are faster */
      if (((uintptr_t)row & 2) && n) {
        *row++ = c;
        n--;
      }
      uint32_t *rw = (uint32_t *)row;
      int n2 = n >> 1;
      while (n2 >= 8) {
        rw[0] = cc;
        rw[1] = cc;
        rw[2] = cc;
        rw[3] = cc;
        rw[4] = cc;
        rw[5] = cc;
        rw[6] = cc;
        rw[7] = cc;
        rw += 8;
        n2 -= 8;
      }
      while (n2-- > 0)
        *rw++ = cc;
      if (n & 1)
        *(uint16_t *)rw = c;
    }
  } else if (f->bpp == 32) {
    uint32_t c32 = mdj_fb_c32(c);
    for (int yy = y; yy < y + h; yy++) {
      uint32_t *row = (uint32_t *)(mdj_fb_backbuf(f) + (size_t)yy * f->stride);
      for (int xx = x; xx < x + w; xx++)
        row[xx] = c32;
    }
  }
}

__attribute__((noinline, unused)) static void mdj_fb_fill(mdj_fb_t *f, int x, int y, int w, int h, uint16_t c) {
  if (x < 0) {
    w += x;
    x = 0;
  }
  if (y < 0) {
    h += y;
    y = 0;
  }
  if (x + w > f->w)
    w = f->w - x;
  if (y + h > f->h)
    h = f->h - y;
  if (w <= 0 || h <= 0)
    return;
  if (f->ta) {
    /* the part in the tint window */
    int ix0 = x > f->tx0 ? x : f->tx0, ix1 = x + w < f->tx1 ? x + w : f->tx1, iy0 = y > f->ty0 ? y : f->ty0,
        iy1 = y + h < f->ty1 ? y + h : f->ty1;
    if (ix0 < ix1 && iy0 < iy1) {
      mdj_fb_fill0(f, x, y, w, iy0 - y, c);
      mdj_fb_fill0(f, x, iy1, w, y + h - iy1, c);
      mdj_fb_fill0(f, x, iy0, ix0 - x, iy1 - iy0, c);
      mdj_fb_fill0(f, ix1, iy0, x + w - ix1, iy1 - iy0, c);
      mdj_fb_fill0(f, ix0, iy0, ix1 - ix0, iy1 - iy0, mdj_fb_blend(f, c));
      return;
    }
  }
  mdj_fb_fill0(f, x, y, w, h, c);
}

/* vertical 1-pixel line, y0..y0+h-1 (the waveform strips are made of these) */
__attribute__((noinline, unused)) static void mdj_fb_vline(mdj_fb_t *f, int x, int y, int h, uint16_t c) {
  if (x < 0 || x >= f->w)
    return;
  if (y < 0) {
    h += y;
    y = 0;
  }
  if (y + h > f->h)
    h = f->h - y;
  if (h <= 0)
    return;
  /* (in the tint window: the fill splits it) */
  if (f->bpp != 16 || (f->ta && x >= f->tx0 && x < f->tx1 && y < f->ty1 && y + h > f->ty0)) {
    mdj_fb_fill(f, x, y, 1, h, c);
    return;
  }
  if (f->turn) {
    x = f->w - 1 - x;
    y = f->h - y - h;
  }
  uint8_t *p = mdj_fb_backbuf(f) + (size_t)y * f->stride + (size_t)x * 2;
  int st = f->stride;
  while (h >= 4) {
    *(uint16_t *)p = c;
    *(uint16_t *)(p + st) = c;
    *(uint16_t *)(p + 2 * st) = c;
    *(uint16_t *)(p + 3 * st) = c;
    p += 4 * st;
    h -= 4;
  }
  while (h-- > 0) {
    *(uint16_t *)p = c;
    p += st;
  }
}

__attribute__((noinline, unused)) static void mdj_fb_clear(mdj_fb_t *f, uint16_t c) {
  mdj_fb_fill(f, 0, 0, f->w, f->h, c);
}

/* the tint window: colour (r,g,b) is blended at a/256 into everything drawn inside the rectangle, from here to
 * mdj_fb_tint_off. It is for the band of the active loop (mdj_ui.h, mdj_wave.h): switched on before the strip under the
 * band is drawn and off after it. The strip's own background covers the band, so each of its pixels is blended as it is
 * written. Nothing reads the frame back for it. With two buffers the frame is drawn in the panel's memory, where a read
 * is slow (fb0, write-combined) or would leave lines in the cache that must be cleaned before the flip (fb1, write-back
 * cached). display_safety_test [9] compares the pixels with those of a blend that reads back */
static inline void mdj_fb_tint_on(mdj_fb_t *f, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, int a) {
  f->tx0 = x;
  f->ty0 = y;
  f->tx1 = x + w;
  f->ty1 = y + h;
  f->tr = r;
  f->tg = g;
  f->tb = b;
  f->ta = a;
}

static inline void mdj_fb_tint_off(mdj_fb_t *f) {
  f->ta = 0;
}

/* copy a w x h RGB565 image (row-major, stride w) to (x,y) */
static inline void mdj_fb_blit565(mdj_fb_t *f, int x, int y, int w, int h, const uint16_t *src) {
  for (int yy = 0; yy < h; yy++) {
    if ((unsigned)(y + yy) >= (unsigned)f->h)
      continue;
    if (f->bpp == 16 && x >= 0 && x + w <= f->w && !f->turn && !f->ta) {
      memcpy((uint16_t *)(mdj_fb_backbuf(f) + (size_t)(y + yy) * f->stride) + x, src + (size_t)yy * w, (size_t)w * 2);
    } else
      for (int xx = 0; xx < w; xx++)
        mdj_fb_pixel(f, x + xx, y + yy, src[(size_t)yy * w + xx]);
  }
}

/* the panel's way round: the MDJ-900 (unit type 0x0d, the 36-LED ring) scans fb0 turned 180 degrees — measured on the
 * first unit, whose stock app stores its frame that way (FINDINGS Addendum 60). 0x05, the MDJ-900 with the segment LCD
 * jog, is assumed to have the same panel: not measured. The other units: upright until one shows otherwise.
 * MDJ_KEYMAP.txt's ROTATE=0|180 overrides it. */
static inline int mdj_fb_unit_rot(int unit_type) {
  return mdj_unit_is_900(unit_type) ? 180 : 0;
}

/* 180 (turned) or 0; anything else is 0. Takes effect at the next flip, which then copies the whole frame (fb0 holds
 * the last one the other way round); with two buffers at the next frame drawn, which is drawn whole anyway. A frame
 * drawn live (one page, no RAM for the off-screen frame) cannot be turned: it stays upright */
static inline void mdj_fb_set_rot(mdj_fb_t *f, int deg) {
  int r = deg == 180 ? 180 : 0;
  if (r != f->rot)
    f->last_ok = 0;
  f->rot = r;
  f->turn = f->fb1 && r;
}

/* src's frame turned 180 degrees into dst (dst == src: in place): row y becomes row h-1-y, its pixels in reverse order.
 * For RGB565 with stride = width x 2 that is the frame's pixels in reverse order; two pixels a word, the word's halves
 * swapped */
__attribute__((noinline, unused)) static void mdj_fb_rot180(uint8_t *dst, const uint8_t *src, int w, int h, int stride,
                                                            int bpp) {
  if (dst == src) {
    /* (in place: pairs swapped) */
    for (int y = 0; y < (h + 1) / 2; y++) {
      uint8_t *a = dst + (size_t)y * stride, *b = dst + (size_t)(h - 1 - y) * stride;
      int n = a == b ? w / 2 : w;
      if (bpp == 32)
        for (int x = 0; x < n; x++) {
          uint32_t t = ((uint32_t *)a)[x];
          ((uint32_t *)a)[x] = ((uint32_t *)b)[w - 1 - x];
          ((uint32_t *)b)[w - 1 - x] = t;
        }
      else
        for (int x = 0; x < n; x++) {
          uint16_t t = ((uint16_t *)a)[x];
          ((uint16_t *)a)[x] = ((uint16_t *)b)[w - 1 - x];
          ((uint16_t *)b)[w - 1 - x] = t;
        }
    }
    return;
  }
  for (int y = 0; y < h; y++) {
    const uint8_t *s = src + (size_t)y * stride;
    uint8_t *d = dst + (size_t)(h - 1 - y) * stride;
    if (bpp == 32) {
      const uint32_t *i = (const uint32_t *)s + w;
      uint32_t *o = (uint32_t *)d;
      for (int n = w; n > 0; n--)
        *o++ = *--i;
    } else if (!(w & 1) && !(((uintptr_t)s | (uintptr_t)d) & 3)) {
      const uint32_t *i = (const uint32_t *)(s + (size_t)w * 2);
      uint32_t *o = (uint32_t *)d;
      int n = w >> 1;
      for (; n >= 4; n -= 4, o += 4) {
        /* (four words a step: the stores to the panel's memory go out as bursts) */
        i -= 4;
        uint32_t a0 = i[3], a1 = i[2], a2 = i[1], a3 = i[0];
        o[0] = a0 >> 16 | a0 << 16;
        o[1] = a1 >> 16 | a1 << 16;
        o[2] = a2 >> 16 | a2 << 16;
        o[3] = a3 >> 16 | a3 << 16;
      }
      for (; n > 0; n--) {
        uint32_t v = *--i;
        *o++ = v >> 16 | v << 16;
      }
    } else {
      const uint16_t *i = (const uint16_t *)s + w;
      uint16_t *o = (uint16_t *)d;
      for (int n = w; n > 0; n--)
        *o++ = *--i;
    }
  }
}

#define MDJ_FB_REFRESH 128 /* every 128th flip (5 s at the player's 25 a second) writes the whole frame */

/* one page: the frame that was drawn (ram) goes to fb0 (map), and only what changed.
 *
 * Row by row, in spans of 16 bytes (8 pixels, 4 words): each one that differs from the frame shown before (last) is
 * copied into last and written to fb0, four words a store. With rot 180 it is turned as mdj_fb_rot180 does it: row y
 * goes to row h-1-y, span k of the row's n to span n-1-k, its words in reverse order and the halves of each swapped.
 *
 * Every MDJ_FB_REFRESH-th flip writes every span all the same, so that other drawing on fb0 does not stay. The whole
 * frame goes at the first flip, after a change of rot, when there is no last, and when a row is not whole spans of
 * 16-bit pixels.
 *
 * Counted are the rows and spans written, the flips that wrote nothing, and the whole ones */
__attribute__((noinline, unused)) static void mdj_fb_copy(mdj_fb_t *f) {
  const int h = f->h, st = f->stride, n = f->w / 8; /* 16-byte spans a row */
  if (!f->last || !f->last_ok || f->bpp != 16 || f->w % 8 || st % 4 || ((uintptr_t)f->ram | (uintptr_t)f->map) % 4) {
    if (f->rot)
      mdj_fb_rot180(f->map, f->ram, f->w, h, st, f->bpp);
    else
      memcpy(f->map, f->ram, (size_t)st * (size_t)h);
    if (f->last) {
      memcpy(f->last, f->ram, (size_t)st * (size_t)h);
      f->last_ok = 1;
    }
    f->since = 0;
    f->whole++;
    f->rows += (uint64_t)h;
    f->spans += (uint64_t)h * (uint64_t)n;
    return;
  }
  /* the refresh: every span, last kept as it is */
  int all = ++f->since >= MDJ_FB_REFRESH;
  if (all) {
    f->since = 0;
    f->whole++;
  }
  uint32_t rows = 0, spans = 0;
  for (int y = 0; y < h; y++) {
    const uint32_t *s = (const uint32_t *)(f->ram + (size_t)y * st);
    uint32_t *l = (uint32_t *)(f->last + (size_t)y * st);
    /* the row's first span that differs (a tighter loop than the one below: most rows do not change) */
    int k = 0;
    if (!all)
      for (; k < n; k++, s += 4, l += 4)
        if ((s[0] ^ l[0]) | (s[1] ^ l[1]) | (s[2] ^ l[2]) | (s[3] ^ l[3]))
          break;
    if (k == n)
      continue;
    uint32_t *d = (uint32_t *)(f->map + (size_t)(f->rot ? h - 1 - y : y) * st);
    uint32_t was = spans;
    for (; k < n; k++, s += 4, l += 4) {
      uint32_t a0 = s[0], a1 = s[1], a2 = s[2], a3 = s[3];
      if ((a0 ^ l[0]) | (a1 ^ l[1]) | (a2 ^ l[2]) | (a3 ^ l[3])) {
        l[0] = a0;
        l[1] = a1;
        l[2] = a2;
        l[3] = a3;
      } else if (!all)
        /* the same 8 pixels as on the panel */
        continue;
      spans++;
      if (f->rot) {
        uint32_t *o = d + 4 * (n - 1 - k);
        o[0] = a3 >> 16 | a3 << 16;
        o[1] = a2 >> 16 | a2 << 16;
        o[2] = a1 >> 16 | a1 << 16;
        o[3] = a0 >> 16 | a0 << 16;
      } else {
        uint32_t *o = d + 4 * k;
        o[0] = a0;
        o[1] = a1;
        o[2] = a2;
        o[3] = a3;
      }
    }
    rows += spans != was;
  }
  f->rows += rows;
  f->spans += spans;
  f->idle += !spans;
}

/* shows the frame that was drawn:
 *   two buffers  the panel flips to the buffer just drawn, and the other one is handed out. No store goes into that
 *                before the flip has settled (mdj_fb_backbuf). With nothing drawn after the last flip there is none:
 *                the hidden buffer is two frames old. The time counted is from a buffer's handing out to its flip
 *   two pages    a pan to the page just drawn, which is turned in place first when rot is 180
 *   one page     what changed goes from RAM to fb0 (mdj_fb_copy). Without that RAM there is nothing to do: the frame
 *                was drawn live
 * The time of the copy, or of the turn, is counted */
static inline void mdj_fb_flip(mdj_fb_t *f) {
  if (f->fb1) {
    if (f->pend)
      return;
    /* refused: the panel keeps its frame, the next one is drawn here again */
    if (mdj_fbuf_flip(f) < 0) {
      f->flip_fail++;
      return;
    }
    int64_t t = mdj_now_us();
    uint32_t d = (uint32_t)(t - f->draw_us);
    f->flips++;
    f->copy_sum_us += d;
    if (d > f->copy_max_us)
      f->copy_max_us = d;
    if (d > f->iv_max_us)
      f->iv_max_us = d;
    f->odd ^= 1;
    f->mem = f->odd ? f->map : f->fb1;
    f->flip_us = t;
    f->pend = 1;
    return;
  }
  if (f->pages == 2) {
    if (f->rot) {
      int64_t t0 = mdj_now_us();
      uint8_t *p = mdj_fb_backbuf(f);
      mdj_fb_rot180(p, p, f->w, f->h, f->stride, f->bpp);
      t0 = mdj_now_us() - t0;
      f->flips++;
      f->copy_sum_us += (uint64_t)t0;
      if (t0 > f->copy_max_us)
        f->copy_max_us = (uint32_t)t0;
      if (t0 > f->iv_max_us)
        f->iv_max_us = (uint32_t)t0;
    }
    f->var.yoffset = f->back ? (unsigned)f->h : 0;
    f->var.activate = FB_ACTIVATE_VBL;
    if (mdj_fb_pan(f, &f->var) < 0) { /* driver may not pan: fall back to single page */
      f->pages = 1;
      f->back = 0;
      return;
    }
    f->back ^= 1;
  } else if (f->ram && f->map) {
    int64_t t0 = mdj_now_us();
    uint32_t i0 = f->idle, w0 = f->whole;
    mdj_fb_copy(f);
    t0 = mdj_now_us() - t0;
    f->flips++;
    f->copy_sum_us += (uint64_t)t0;
    if (t0 > f->copy_max_us)
      f->copy_max_us = (uint32_t)t0;
    if (t0 > f->iv_max_us)
      f->iv_max_us = (uint32_t)t0;
    if (f->idle != i0)
      f->idle_us += (uint64_t)t0;
    if (f->whole != w0)
      f->whole_us += (uint64_t)t0;
  }
}

/* ---- the bitmap fonts: two for text, 6x12 and 8x16, with the same letters, and a big one for the BPM and the time,
 * 16x32 (gen/mkfonts.py) ---- */
#include "mdj_text.h"

typedef struct {
  const uint8_t *glyphs; /* the drawings: h rows each, bpr bytes a row, the leftmost pixel first */
  int w, h, bpr;
  const char *only; /* a font of these characters alone, in this order; 0: every letter mdj_text.h numbers */
} mdj_font_t;

static const mdj_font_t MDJ_F_SMALL = {(const uint8_t *)font_6x12, FONT_6X12_W, FONT_6X12_H, FONT_6X12_BPR, 0};
static const mdj_font_t MDJ_F_MED = {(const uint8_t *)font_8x16, FONT_8X16_W, FONT_8X16_H, FONT_8X16_BPR, 0};
static const mdj_font_t MDJ_F_BIG = {(const uint8_t *)font_16x32, FONT_16X32_W, FONT_16X32_H, FONT_16X32_BPR,
                                     FONT_BIG_HAS};

/* One letter, by its number (mdj_text_glyph), at (x,y): its ink alone, nothing behind it. Where all of it is on the
 * frame, with 16 bpp and no tint window, its pixels are stored from one address a row (turned: from the bottom row up,
 * each right to left); else each is filled by itself. The same pixels either way (display_safety_test [9]) */
__attribute__((noinline, unused)) static void mdj_fb_glyph(mdj_fb_t *f, const mdj_font_t *F, int x, int y, int glyph,
                                                           uint16_t c) {
  if (F->only) {
    const char *at = glyph < FONT_ASCII ? strchr(F->only, glyph + 0x20) : 0;
    /* (a character this font does not have: a blank) */
    if (!at)
      return;
    glyph = (int)(at - F->only);
  }
  const int whole = f->bpp == 16 && !f->ta && x >= 0 && y >= 0 && x + F->w <= f->w && y + F->h <= f->h;
  const uint8_t *row = F->glyphs + (size_t)glyph * (size_t)(F->h * F->bpr);
  uint16_t *pixel = 0;                 /* the letter's first pixel on the frame */
  int right = 1, down = f->stride / 2; /* to the next pixel, to the next row */
  if (whole) {
    const int first = y * down + x; /* (counted from the frame's first one) */
    pixel = (uint16_t *)mdj_fb_backbuf(f) + first;
    if (f->turn) {
      pixel += (f->h - 1) * down + f->w - 1 - 2 * first; /* (as far from the frame's last one) */
      right = -1;
      down = -down;
    }
  }
  for (int i = 0; i < F->h; i++) {
    uint32_t ink = (uint32_t)row[0] << 24; /* the row's ink, its leftmost pixel in the top bit */
    if (F->bpr > 1)
      ink |= (uint32_t)row[1] << 16;
    while (ink) {
      const int col = __builtin_clz(ink);
      ink &= ~(0x80000000u >> col);
      if (whole)
        pixel[i * down + col * right] = c;
      else
        mdj_fb_fill(f, x + col, y + i, 1, 1, c);
    }
    row += F->bpr;
  }
}

/* draw text; returns x after the last letter. maxw>0 clips (for list columns) */
__attribute__((noinline, unused)) static int mdj_fb_print(mdj_fb_t *f, const mdj_font_t *F, int x, int y, const char *s,
                                                          uint16_t c, int maxw) {
  const int x0 = x;
  for (uint32_t letter; (letter = mdj_text_letter(&s)); x += F->w) {
    if (maxw > 0 && x + F->w > x0 + maxw)
      break;
    mdj_fb_glyph(f, F, x, y, mdj_text_glyph(letter), c);
  }
  return x;
}

__attribute__((noinline, unused)) static int mdj_fb_textw(const mdj_font_t *F, const char *s) {
  return mdj_text_len(s) * F->w;
}

/* right-aligned helper */
__attribute__((noinline, unused)) static void mdj_fb_print_r(mdj_fb_t *f, const mdj_font_t *F, int xr, int y,
                                                             const char *s, uint16_t c) {
  mdj_fb_print(f, F, xr - mdj_fb_textw(F, s), y, s, c, 0);
}
