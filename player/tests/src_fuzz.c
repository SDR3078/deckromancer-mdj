/* src_fuzz — a corrupt or truncated audio file on a DJ's stick must never crash the player, only be rejected or
 * play as garbage (FINDINGS Addendum 41). Mutates WAV / AIFF / FLAC / ID3-prefixed seeds and drives the REAL
 * source layer the player uses: mdj_src_open (content sniff + ID3 skip) -> mdj_src_decode -> random mdj_src_seek
 * -> decode -> close. Also hammers the header-only functions (mdj_src_sniff, mdj_src_id3_len) with random bytes.
 * Build with -fsanitize=address,undefined (and as a 32-bit binary for the ILP32 target). A clean run = no OOB,
 * no UB, no crash on any mutation; the reader may return an error or wrong audio, it may not fault.
 * Since release A63's fix round (its review's finding 1; FINDINGS Addendum 99 §5.1) every file has an alarm: a read
 * that does not end fails the run. And --lengths: each seed also gets lengths near 2^31 and 2^32, in both byte orders,
 * at every second byte of its header region (the mutations above never hit the ones that kept a chunk walk of the
 * 32-bit build in one place for ever). verify.sh runs that as a 32-bit binary, the build whose long is the unit's, and
 * under the sanitizers with -DNDEBUG, as zig builds the unit's (dr_flac's assertions, which a damaged metadata length
 * breaks, are not in it).
 * usage: src_fuzz [--lengths] SEED1 [SEED2 ...] ITERS (seeds: the synth_src.{wav,flac} + synth_src24.aiff fixtures;
 * with --lengths also the MP3s) */
#define _GNU_SOURCE
#include "dj/mdj_src.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f) {
    perror(p);
    exit(2);
  }
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n ? *n : 1);
  if (fread(d, 1, *n, f) != (size_t)*n)
    exit(2);
  fclose(f);
  return d;
}

static uint32_t rs = 0xC0FFEE;

static uint32_t rnd(void) {
  rs = rs * 1103515245u + 12345u;
  return rs >> 8;
}

static void drive(const uint8_t *d, long n) {
  /* write the mutated bytes to a temp file and run the real open/decode/seek path */
  const char *td = getenv("TMPDIR");
  char path[600];
  snprintf(path, sizeof path, "%s/srcfuzz.XXXXXX", td && *td ? td : "/tmp");
  int fd = mkstemp(path);
  if (fd < 0) {
    perror(path);
    exit(2);
  }
  FILE *f = fdopen(fd, "wb");
  if (!f) {
    close(fd);
    return;
  }
  if (n > 0)
    fwrite(d, 1, n, f);
  fclose(f);
  mdj_src_t s;
  int16_t buf[4096 * 2];
  alarm(30); /* (a file is read in ms: SIGALRM ends the run, and fails it) */
  if (mdj_src_open(&s, path, 0) == 0) {
    int64_t total = s.total;
    for (int d2 = 0; d2 < 8; d2++) {
      uint32_t got = mdj_src_decode(&s, buf, 4096);
      if (!got)
        break;
    }
    for (int k = 0; k < 12; k++) {
      int64_t tgt = total > 0 ? (int64_t)(rnd() % (uint32_t)(total + 1)) : (int64_t)rnd();
      mdj_src_seek(&s, tgt);
      mdj_src_decode(&s, buf, 1 + (rnd() % 4096));
    }
    mdj_src_close(&s);
  }
  (void)mdj_src_rate_of(path); /* (the player asks it before a load) */
  alarm(0);
  remove(path);
}

int main(int argc, char **argv) {
  int lengths = argc > 1 && !strcmp(argv[1], "--lengths");
  if (lengths) {
    argv++;
    argc--;
  }
  if (argc < 3) {
    fprintf(stderr, "usage: src_fuzz [--lengths] SEED... ITERS\n");
    return 2;
  }
  int iters = atoi(argv[argc - 1]);
  int nseeds = argc - 2;

  /* 1. header-only functions with fully random 16-byte buffers (no file): must never read out of bounds */
  for (int it = 0; it < iters * 4; it++) {
    uint8_t h[16];
    for (int i = 0; i < 16; i++)
      h[i] = (uint8_t)rnd();
    volatile int k = mdj_src_sniff(h);
    (void)k;
    volatile long l = mdj_src_id3_len(h);
    (void)l;
  }
  /* an ID3 length that points past EOF, a syncsafe size with the top bits set, etc. are exercised by the
   * random buffers above and by the mutated real files below. */

  for (int si = 0; si < nseeds; si++) {
    long n;
    uint8_t *orig = slurp(argv[1 + si], &n);
    drive(orig, n); /* the intact seed opens and plays */
    for (int it = 0; it < iters; it++) {
      long m = n;
      uint8_t *d = malloc(n ? n : 1);
      memcpy(d, orig, n);
      switch (it % 6) {
      /* truncate anywhere */
      case 0:
        m = (long)(rnd() % (uint32_t)(n + 1));
        break;
      /* scattered byte flips */
      case 1:
        for (int k = 0; k < 16; k++)
          d[rnd() % n] = (uint8_t)rnd();
        break;
      /* absurd length/size fields */
      case 2:
        for (int k = 0; k < 6; k++) {
          long o = (long)(rnd() % (uint32_t)(n > 4 ? n - 4 : 1));
          uint32_t v = (rnd() & 1) ? 0xffffffffu : rnd();
          memcpy(d + o, &v, 4);
        }
        break;
      /* trash the header region (chunk sizes, fmt, STREAMINFO) */
      case 3: {
        int hn = n < 128 ? (int)n : 128;
        for (int k = 0; k < hn; k++)
          d[k] = (uint8_t)rnd();
      } break;
      /* claim a huge ID3 tag in front */
      case 4: {
        static const uint8_t id3[10] = {'I', 'D', '3', 4, 0, 0, 0x7f, 0x7f, 0x7f, 0x7f};
        int cp = n < 10 ? (int)n : 10;
        memcpy(d, id3, cp);
      } break;
      /* a 64-byte garbage block mid-file */
      case 5: {
        long o = (long)(rnd() % (uint32_t)(n > 64 ? n - 64 : 1));
        for (int k = 0; k < 64; k++)
          d[o + k] = (uint8_t)rnd();
      } break;
      }
      drive(d, m);
      free(d);
    }
    if (lengths) {
      static const uint32_t LN[] = {0xfffffff8u, 0xfffffff7u, 0x7ffffff8u, 0xffffffffu};
      int nl = 0;
      long h0 = n > 12 ? mdj_src_id3_len(orig) : 0;
      if (h0 > n - 140)
        h0 = 0;
      for (long o = h0; o < h0 + 132 && o + 4 <= n; o += 2)
        for (unsigned i = 0; i < 2 * sizeof LN / sizeof *LN; i++, nl++) {
          uint8_t *d = malloc(n);
          memcpy(d, orig, n);
          uint32_t v = LN[i / 2];
          for (int k = 0; k < 4; k++)
            d[o + k] = (uint8_t)(v >> (i & 1 ? 24 - 8 * k : 8 * k));
          drive(d, n);
          free(d);
        }
      printf("  seed %s: %d lengths near 2^31 and 2^32, no crash, each file's reading ended\n", argv[1 + si], nl);
    }
    free(orig);
    printf("  seed %s: %d mutations, no crash\n", argv[1 + si], iters);
  }
  printf("SRC FUZZ OK\n");
  return 0;
}
