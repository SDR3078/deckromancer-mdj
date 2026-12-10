/* src_fuzz — a corrupt or truncated audio file on a DJ's stick must never crash the player, only be rejected or
 * play as garbage (FINDINGS Addendum 41). Mutates WAV / AIFF / FLAC / ID3-prefixed seeds and drives the REAL
 * source layer the player uses: mdj_src_open (content sniff + ID3 skip) -> mdj_src_decode -> random mdj_src_seek
 * -> decode -> close. Also hammers the header-only functions (mdj_src_sniff, mdj_src_id3_len) with random bytes.
 * Build with -fsanitize=address,undefined (and as a 32-bit binary for the ILP32 target). A clean run = no OOB,
 * no UB, no crash on any mutation; the reader may return an error or wrong audio, it may not fault.
 * usage: src_fuzz SEED1 [SEED2 ...] ITERS       (seeds: the synth_src.{wav,flac} + synth_src24.aiff fixtures) */
#define _GNU_SOURCE
#include "mdj_src.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(2); }
  fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n ? *n : 1); if (fread(d, 1, *n, f) != (size_t)*n) exit(2); fclose(f); return d;
}
static uint32_t rs = 0xC0FFEE; static uint32_t rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }

static void drive(const uint8_t *d, long n) {
  /* write the mutated bytes to a temp file and run the real open/decode/seek path */
  char path[] = "/tmp/srcfuzz.XXXXXX"; int fd = mkstemp(path); if (fd < 0) return;
  FILE *f = fdopen(fd, "wb"); if (!f) { close(fd); return; }
  if (n > 0) fwrite(d, 1, n, f);
  fclose(f);
  mdj_src_t s; int16_t buf[4096 * 2];
  if (mdj_src_open(&s, path, 0) == 0) {
    int64_t total = s.total;
    for (int d2 = 0; d2 < 8; d2++) { uint32_t got = mdj_src_decode(&s, buf, 4096); if (!got) break; }
    for (int k = 0; k < 12; k++) {
      int64_t tgt = total > 0 ? (int64_t)(rnd() % (uint32_t)(total + 1)) : (int64_t)rnd();
      mdj_src_seek(&s, tgt);
      mdj_src_decode(&s, buf, 1 + (rnd() % 4096));
    }
    mdj_src_close(&s);
  }
  remove(path);
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: src_fuzz SEED... ITERS\n"); return 2; }
  int iters = atoi(argv[argc - 1]); int nseeds = argc - 2;

  /* 1. header-only functions with fully random 16-byte buffers (no file): must never read out of bounds */
  for (int it = 0; it < iters * 4; it++) {
    uint8_t h[16]; for (int i = 0; i < 16; i++) h[i] = (uint8_t)rnd();
    volatile int k = mdj_src_sniff(h); (void)k;
    volatile long l = mdj_src_id3_len(h); (void)l;
  }
  /* an ID3 length that points past EOF, a syncsafe size with the top bits set, etc. are exercised by the
   * random buffers above and by the mutated real files below. */

  for (int si = 0; si < nseeds; si++) {
    long n; uint8_t *orig = slurp(argv[1 + si], &n);
    drive(orig, n);                                        /* the intact seed opens and plays */
    for (int it = 0; it < iters; it++) {
      long m = n; uint8_t *d = malloc(n ? n : 1); memcpy(d, orig, n);
      switch (it % 6) {
        case 0: m = (long)(rnd() % (uint32_t)(n + 1)); break;                                  /* truncate anywhere */
        case 1: for (int k = 0; k < 16; k++) d[rnd() % n] = (uint8_t)rnd(); break;              /* scattered byte flips */
        case 2: for (int k = 0; k < 6; k++) { long o = (long)(rnd() % (uint32_t)(n > 4 ? n - 4 : 1)); uint32_t v = (rnd() & 1) ? 0xffffffffu : rnd(); memcpy(d + o, &v, 4); } break; /* absurd length/size fields */
        case 3: { int hn = n < 128 ? (int)n : 128; for (int k = 0; k < hn; k++) d[k] = (uint8_t)rnd(); } break;  /* trash the header region (chunk sizes, fmt, STREAMINFO) */
        case 4: { static const uint8_t id3[10] = {'I','D','3',4,0,0, 0x7f,0x7f,0x7f,0x7f}; int cp = n < 10 ? (int)n : 10; memcpy(d, id3, cp); } break; /* claim a huge ID3 tag in front */
        case 5: { long o = (long)(rnd() % (uint32_t)(n > 64 ? n - 64 : 1)); for (int k = 0; k < 64; k++) d[o + k] = (uint8_t)rnd(); } break; /* a 64-byte garbage block mid-file */
      }
      drive(d, m); free(d);
    }
    free(orig); printf("  seed %s: %d mutations, no crash\n", argv[1 + si], iters);
  }
  printf("SRC FUZZ OK\n");
  return 0;
}
