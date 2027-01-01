/* axis_test — does the player's MP3 time axis (mdj_mp3.h, MDJ_MP3_TRIM_REKORDBOX) match rekordbox's?
 * For each (track.mp3, ANLZ .EXT) pair: decode the first 120 s through mdj_mp3, build the same
 * peak-per-millisecond envelope mp3_align uses, correlate it with rekordbox's PWV5 waveform
 * (150 entries/s) over lags -80..+80 ms and require the best lag to be 0 ±2 ms. Also prints the
 * file's case (A/B/C/D), whether the control frame was kept, and the other candidates' r.
 * usage: axis_test track.mp3 ANLZ.EXT [track.mp3 ANLZ.EXT ...]   (host only: doubles in the test code) */
#include "dj/mdj_mp3.h"
#include "dj/mdj_anlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "check.h"

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n > 0 ? *n : 1);
  if (!d || fread(d, 1, *n, f) != (size_t)*n) {
    fclose(f);
    free(d);
    return 0;
  }
  fclose(f);
  return d;
}

static int pwv5(const uint8_t *d, long n, uint8_t *h, int max) {
  uint32_t off = mdj_be32(d + 4);
  while (off + 12 <= (uint32_t)n) {
    const uint8_t *t = d + off;
    uint32_t hl = mdj_be32(t + 4), tl = mdj_be32(t + 8);
    if (tl < 12 || off + tl > (uint32_t)n)
      break;
    if (!memcmp(t, "PWV5", 4)) {
      uint32_t cnt = mdj_be32(t + 0x10);
      if (hl + 2 * cnt > tl)
        cnt = (tl - hl) / 2;
      int k = 0;
      for (uint32_t i = 0; i < cnt && k < max; i++)
        h[k++] = (uint8_t)((mdj_be16(t + hl + i * 2) >> 2) & 31);
      return k;
    }
    off += tl;
  }
  return 0;
}

static double corr(const uint8_t *rb, int nr, const float *ours, int nms, double lag) {
  double sx = 0, sy = 0, sxy = 0, sxx = 0, syy = 0;
  int c = 0;
  for (int k = 0; k < nr; k++) {
    double tt = k * 1000.0 / 150.0 + lag;
    int t = (int)floor(tt);
    if (t < 0 || t + 1 >= nms)
      continue;
    double fr = tt - t, y = ours[t] * (1 - fr) + ours[t + 1] * fr, x = rb[k];
    sx += x;
    sy += y;
    sxy += x * y;
    sxx += x * x;
    syy += y * y;
    c++;
  }
  if (c < 1000)
    return -1;
  double cov = sxy - sx * sy / c, vx = sxx - sx * sx / c, vy = syy - sy * sy / c;
  return cov / sqrt(vx * vy + 1e-9);
}

int main(int argc, char **argv) {
  if (argc < 3 || (argc - 1) % 2) {
    fprintf(stderr, "usage: axis_test track.mp3 ANLZ.EXT [...]\n");
    return 2;
  }
  for (int a = 1; a + 1 < argc; a += 2) {
    mdj_mp3_t m;
    if (mdj_mp3_open(&m, argv[a], MDJ_MP3_TRIM_REKORDBOX)) {
      CHECK(0, "open %s", argv[a]);
      continue;
    }
    printf("[%s] case %c (Xing %s, LAME %s, CRC %s, enc_delay %d), control frame %s, %u frames, %u Hz\n", argv[a],
           m.kase, m.has_xing ? "yes" : "no", m.has_lame ? "yes" : "no", m.lame_crc_ok ? "ok" : "-", m.enc_delay,
           m.has_xing ? (m.ctrl_skipped ? "SKIPPED" : "KEPT (decoded as silence)") : "none", m.nframes, m.rate);
    uint32_t sr = m.rate;
    uint32_t want = sr * 120;
    int16_t *pcm = malloc((size_t)want * 4);
    uint32_t got = 0;
    while (got < want) {
      uint32_t n = mdj_mp3_decode(&m, pcm + got * 2, want - got);
      if (!n)
        break;
      got += n;
    }
    int nms = (int)((uint64_t)got * 1000 / sr);
    float *ours = calloc(nms + 2, sizeof(float));
    for (int t = 0; t < nms; t++) {
      uint64_t x0 = (uint64_t)t * sr / 1000, x1 = x0 + sr * 20 / 3000;
      if (x1 > got)
        x1 = got;
      int pk = 0;
      for (uint64_t i = x0; i < x1; i++) {
        int v = ((int)pcm[i * 2] + pcm[i * 2 + 1]) >> 1;
        if (v < 0)
          v = -v;
        if (v > pk)
          pk = v;
      }
      ours[t] = (float)pk;
    }
    long en;
    uint8_t *ext = slurp(argv[a + 1], &en);
    static uint8_t rb[200000];
    int nr = ext ? pwv5(ext, en, rb, 200000) : 0;
    if (nr > 150 * 118)
      nr = 150 * 118;
    double best = -2, bl = 0;
    for (double lag = -80; lag <= 80; lag += 1) {
      double r = corr(rb, nr, ours, nms, lag);
      if (r > best) {
        best = r;
        bl = lag;
      }
    }
    double fb = best, fl = bl;
    for (double lag = bl - 1.5; lag <= bl + 1.5; lag += 0.1) {
      double r = corr(rb, nr, ours, nms, lag);
      if (r > fb) {
        fb = r;
        fl = lag;
      }
    }
    double fr = 1152000.0 / sr;
    printf("        best lag %+.1f ms (r=%.3f); r at 0: %.3f, at %+.1f (one frame): %.3f, at %+.1f: %.3f\n", fl, fb,
           corr(rb, nr, ours, nms, 0), fr, corr(rb, nr, ours, nms, fr), -fr, corr(rb, nr, ours, nms, -fr));
    CHECK(nr > 1000 && fb > 0.8 && fabs(fl) <= 2.0,
          "player time axis == rekordbox waveform axis (lag %+.1f ms, r=%.3f)", fl, fb);
    free(pcm);
    free(ours);
    free(ext);
    mdj_mp3_close(&m);
  }
  return verdict();
}
