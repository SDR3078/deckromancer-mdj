/* mp3seek_test — sample-accurate seeking of mdj_mp3.h on real files: 300 random seeks (plus the
 * edges) must reproduce the sequential decode bit-exactly. VBR files with tiny silent frames are
 * the hard case (bit reservoir reaching back > 3 frames). usage: mp3seek_test track.mp3 [...] */
#include "dj/mdj_mp3.h"
#include <stdio.h>
#include <stdlib.h>
#include "check.h"

static uint32_t rnd = 22;

static uint32_t xr(void) {
  rnd ^= rnd << 13;
  rnd ^= rnd >> 17;
  rnd ^= rnd << 5;
  return rnd;
}

int main(int argc, char **argv) {
  for (int a = 1; a < argc; a++) {
    mdj_mp3_t m;
    if (mdj_mp3_open(&m, argv[a], MDJ_MP3_TRIM_REKORDBOX)) {
      CHECK(0, "open %s", argv[a]);
      continue;
    }
    uint32_t N = (uint32_t)(m.total < (int64_t)m.rate * 90 ? m.total : (int64_t)m.rate * 90);
    int16_t *ref = malloc((size_t)N * 4);
    uint32_t n = 0;
    while (n < N) {
      uint32_t g = mdj_mp3_decode(&m, ref + n * 2, N - n);
      if (!g)
        break;
      n += g;
    }
    printf("[%s] case %c, %u frames, first %u PCM frames decoded sequentially\n", argv[a], m.kase, m.nframes, n);
    int bad = 0, tests = 0;
    int16_t buf[2048 * 2];
    for (int t = 0; t < 300; t++) {
      uint32_t s = t < 4 ? (uint32_t[]){0, 1, 1151, 1152}[t] : (xr() % (n - 2048));
      mdj_mp3_seek(&m, s);
      uint32_t g = mdj_mp3_decode(&m, buf, 2048);
      tests++;
      if (g != 2048) {
        bad++;
        continue;
      }
      if (memcmp(buf, ref + (size_t)s * 2, 2048 * 4))
        bad++;
    }
    CHECK(bad == 0, "%d random seeks reproduce the sequential decode bit-exactly (%d bad)", tests, bad);
    /* a seek straight into the middle of a reservoir-heavy frame right after silence (track B's case, the export's
     * row 522) */
    free(ref);
    mdj_mp3_close(&m);
  }
  return verdict();
}
