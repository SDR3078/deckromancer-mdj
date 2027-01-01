/* parser_fuzz — mutates the real stick files (truncation, byte flips, absurd lengths, garbage blocks)
 * and feeds them to every parser; build with -fsanitize=address,undefined on the host and also as a
 * 32-bit (x86-linux-musl) binary to mimic the ARM ILP32 target. Usage: parser_fuzz EXT DAT PDB iterations */
/* parser robustness: truncated / corrupted copies of the real stick files, under ASan+UBSan */
#include "dj/mdj_wave.h"
#include "dj/mdj_cues.h"
#include "dj/mdj_anlz.h"
#include "dj/mdj_library.h"
#include "only_tests.h"
#include <stdio.h>
#include <unistd.h>
/* a mutated export, a private one's bytes, goes through a file of this run's own in $TMPDIR (else /tmp), gone at the
 * end: it was /tmp/fuzz.pdb, its open not checked and its last bytes left behind (release A63's fix round) */
static char tp[600];

static void pdb_put(const uint8_t *d, long m) {
  FILE *f = fopen(tp, "wb");
  if (!f || fwrite(d, 1, (size_t)m, f) != (size_t)m || fclose(f)) {
    perror(tp);
    exit(2);
  }
}

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n);
  if (fread(d, 1, *n, f) != (size_t)*n)
    exit(1);
  fclose(f);
  return d;
}

static uint32_t rs = 777;

static uint32_t rnd(void) {
  rs = rs * 1103515245u + 12345u;
  return rs >> 8;
}

static int zero_runs = 0;

/* the library parser on a file: no tracks must leave nothing allocated (the player retries every second: Addendum 53
 * second review) — this harness does NOT free a 0-track result, so LeakSanitizer reports any table kept */
static void lib_one(const char *path) {
  mdj_lib_t L;
  int r = mdj_lib_load(&L, path);
  if (r > 0) {
    mdj_lib_free(&L);
    return;
  }
  if (L.t || L.artists || L.albums || L.keys || L.pl || L.ple || L.art) {
    printf("FAIL: %d tracks, tables kept\n", r);
    exit(1);
  }
  if (r == 0)
    zero_runs++;
}

static void anlz_all(const uint8_t *d, long n) {
  mdj_wave_t w = {0};
  if (mdj_wave_load(&w, d, n) == 0)
    free(w.det);
  mdj_cues_t C = {0};
  mdj_cues_load(&C, d, n);
  mdj_grid_t g;
  mdj_grid_load(&g, d, n, 44100);
  free(g.b);
  char path[192];
  mdj_anlz_path(d, n, path, sizeof path);
  uint32_t v[400], ts;
  mdj_anlz_vbr(d, n, v, &ts);
}

int main(int argc, char **argv) {
  (void)argc;
  int iters = atoi(argv[4]);
  const char *td = getenv("TMPDIR");
  snprintf(tp, sizeof tp, "%s/parserfuzz.XXXXXX", td && *td ? td : "/tmp");
  int tf = mkstemp(tp);
  if (tf < 0) {
    perror(tp);
    return 2;
  }
  close(tf);
  const char *files[3] = {argv[1], argv[2], argv[3]};
  for (int fi = 0; fi < 3; fi++) {
    long n;
    uint8_t *orig = slurp(files[fi], &n);
    int ispdb = (fi == 2);
    for (int it = 0; it < iters; it++) {
      long m = n;
      uint8_t *d = malloc(n);
      memcpy(d, orig, n);
      int mode = it % 4;
      /* truncate */
      if (mode == 0) {
        m = (long)(rnd() % (uint32_t)n);
      } else if (mode == 1) {
        /* byte flips */
        for (int k = 0; k < 8; k++)
          d[rnd() % n] = (uint8_t)rnd();
      } else if (mode == 2) {
        /* huge/odd lengths */
        for (int k = 0; k < 4; k++) {
          long o = (long)(rnd() % (uint32_t)(n - 4));
          uint32_t v = (rnd() & 1) ? 0xffffffffu : (rnd() & 0xffff);
          memcpy(d + o, &v, 4);
        }
      } else {
        /* 64-byte garbage block */
        long o = (long)(rnd() % (uint32_t)(n - 64));
        for (int k = 0; k < 64; k++)
          d[o + k] = (uint8_t)rnd();
      }
      if (!ispdb)
        anlz_all(d, m);
      else {
        pdb_put(d, m);
        lib_one(tp);
      }
      free(d);
    }
    /* also the intact file */
    /* the header and one page: no tracks */
    if (ispdb) {
      pdb_put(orig, n > 8192 ? 8192 : n);
      lib_one(tp);
    }
    if (!ispdb)
      anlz_all(orig, n);
    free(orig);
    printf("file %d: %d mutations ok\n", fi, iters);
  }
  unlink(tp);
  printf(
      "library: %d export(s) parsed to no tracks (the header page alone, and any mutation that did) and kept nothing\n",
      zero_runs);
  return 0;
}
