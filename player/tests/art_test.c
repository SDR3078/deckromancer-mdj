/* art_test — the JPEG decoder (mdj_jpeg.h) and artwork scaler against reference decodes.
 *   art_test decode IN.jpg OUT.ppm           : decode to PPM (the test script compares with PIL)
 *   art_test scale  IN.jpg W H OUT.ppm       : decode + box scale to WxH (written as RGB888 PPM from the 565 result)
 *   art_test fuzz   IN.jpg N                 : N mutated copies must never crash (run under ASan)
 *   art_test bench  IN.jpg N                 : decode N times (timing on the box) */
#include "common/mdj_jpeg.h"
#include <stdio.h>
#include <time.h>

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

static int write_ppm(const char *p, const uint8_t *rgb, int w, int h) {
  FILE *f = fopen(p, "wb");
  if (!f)
    return -1;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  fwrite(rgb, 1, (size_t)w * h * 3, f);
  return fclose(f);
}

static uint32_t rnd = 12345;

static uint32_t xr(void) {
  rnd ^= rnd << 13;
  rnd ^= rnd >> 17;
  rnd ^= rnd << 5;
  return rnd;
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: see header\n");
    return 2;
  }
  long n;
  uint8_t *d = slurp(argv[2], &n);
  if (!d) {
    perror(argv[2]);
    return 1;
  }
  if (!strcmp(argv[1], "decode")) {
    uint8_t *rgb;
    int w, h;
    int r = mdj_jpeg_decode(d, n, &rgb, &w, &h);
    if (r) {
      fprintf(stderr, "decode failed: %d\n", r);
      return 1;
    }
    write_ppm(argv[3], rgb, w, h);
    printf("%dx%d\n", w, h);
    free(rgb);
  } else if (!strcmp(argv[1], "scale")) {
    uint8_t *rgb;
    int w, h;
    if (mdj_jpeg_decode(d, n, &rgb, &w, &h)) {
      fprintf(stderr, "decode failed\n");
      return 1;
    }
    int dw = atoi(argv[3]), dh = atoi(argv[4]);
    uint16_t *px = malloc((size_t)dw * dh * 2);
    mdj_img_scale_565(rgb, w, h, px, dw, dh, dw);
    uint8_t *o = malloc((size_t)dw * dh * 3);
    for (int i = 0; i < dw * dh; i++) {
      uint16_t c = px[i];
      o[i * 3] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
      o[i * 3 + 1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
      o[i * 3 + 2] = (uint8_t)((c & 31) * 255 / 31);
    }
    write_ppm(argv[5], o, dw, dh);
    printf("%dx%d -> %dx%d\n", w, h, dw, dh);
    free(rgb);
    free(px);
    free(o);
  } else if (!strcmp(argv[1], "fuzz")) {
    int N = atoi(argv[3]);
    int ok = 0, bad = 0;
    uint8_t *m = malloc(n);
    for (int i = 0; i < N; i++) {
      memcpy(m, d, n);
      long len = n;
      int k = 1 + (int)(xr() % 8);
      for (int q = 0; q < k; q++) {
        uint32_t r = xr();
        long pos = (long)(xr() % (uint32_t)n);
        switch (r & 3) {
        case 0:
          m[pos] = (uint8_t)xr();
          break;
        case 1:
          m[pos] ^= (uint8_t)(1u << (xr() & 7));
          break;
        case 2:
          len = pos > 16 ? pos : 16;
          break;
        default:
          m[pos] = 0xFF;
        }
      }
      uint8_t *rgb;
      int w, h;
      int rc = mdj_jpeg_decode(m, len, &rgb, &w, &h);
      if (rc == 0) {
        ok++;
        free(rgb);
      } else
        bad++;
    }
    printf("fuzz: %d decoded, %d rejected, no crash\n", ok, bad);
    free(m);
  } else if (!strcmp(argv[1], "bench")) {
    int N = atoi(argv[3]);
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    int w = 0, h = 0;
    for (int i = 0; i < N; i++) {
      uint8_t *rgb;
      if (mdj_jpeg_decode(d, n, &rgb, &w, &h) == 0)
        free(rgb);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    double ms = ((b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6) / N;
    printf("%dx%d: %.3f ms per decode\n", w, h, ms);
  }
  free(d);
  return 0;
}
