/* knob_test — the START and STOP TIME knobs on the CDJ-2000NXS2's scale (test player 6c; src/dj/mdj_knob.h; DECISIONS
 * W46, Q180, and Q181 since its follow-up: two knobs, like the CDJ; FINDINGS Addendum 80 §5, §10 here; the CDJ's knob
 * times measured on its own firmware, the main tree's Addendum 70: work/cdj_backspin/REPORT.md's "Knob time T(v)" and
 * cdjbackspin.py's step table, written again here, not taken from the header).
 *   [1] T(v): the CDJ's steps — T = 3 ms x 2^20 / step at each byte of its table (0-10 instant, 12-24 10 ms, 64 60 ms,
 *       128 330 ms, 192 1,411 ms, 255 5,548 ms ...), within 0.06 ms; linear in between (25 12.5 ms, 100 175.0 ms), 11
 *       instant; never falling as v grows
 *   [2] the scale: v = 255 k / 254, rounded, held to 255 (FINDINGS Addendum 81 §5: 0 and 254 are the ends both knobs
 *       read on the unit, 2026-11-29)
 *   [3] each knob is instant fully left and 5,548 ms fully right at the unit's 254
 *   [4] the units with the knobs: 0x01, 0x05, 0x09, 0x0d (the MDJ-1000 and MDJ-900 types), not 0x11, 0x15 (MDJ-600,
 *       MDJ-500) or 0
 * usage: knob_test */
#include "dj/mdj_knob.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "check.h"

/* the CDJ's steps per 3 ms pass, Q20 of nominal speed, by panel byte (cdjbackspin.py's STEP_Q20, read off the
 * firmware's speed commands) */
static const int SV[37] = {0,   10,  12,  16,  20,  24,  28,  32,  40,  48,  56,  64,  72,
                           80,  88,  96,  104, 112, 120, 128, 136, 144, 152, 160, 168, 176,
                           184, 192, 200, 208, 216, 224, 232, 240, 248, 252, 255};
static const int SS[37] = {0x100000, 0x100000, 0x4cccb, 0x4cccb, 0x4cccb, 0x4cccb, 0x26664, 0x26664, 0x19998, 0x13332,
                           0xf5c1,   0xcccc,   0x8886,  0x6fb4,  0x5e83,  0x51ea,  0x3d6e,  0x3333,  0x2be0,  0x253b,
                           0x1d40,   0x1818,   0x14d3,  0x11cd,  0xe1f,   0xbd0,   0xa26,   0x8b5,   0x6f9,   0x5d0,
                           0x501,    0x44d,    0x378,   0x2e5,   0x27c,   0x252,   0x237};

static double t_ms(int i) {
  return SS[i] >= 0x100000 ? 0.0 : 3.0 * 1048576.0 / SS[i];
}

int main(void) {
  printf("[1] T(v), the CDJ's knob times\n");
  {
    int ok = 1;
    double worst = 0;
    for (int i = 0; i < 37; i++) {
      double got = mdj_knob_t_us(SV[i]) / 1000.0, d = fabs(got - t_ms(i));
      if (d > worst)
        worst = d;
      if (d > 0.06) {
        ok = 0;
        printf("  (%d: %.3f ms, the CDJ's %.3f)\n", SV[i], got, t_ms(i));
      }
    }
    CHECK(
        ok,
        "at each byte of the CDJ's table, its time within 0.06 ms (worst %.3f): 64 -> %.1f ms, 128 -> %.1f, 192 -> %.1f, 255 -> %.1f",
        worst, mdj_knob_t_us(64) / 1000.0, mdj_knob_t_us(128) / 1000.0, mdj_knob_t_us(192) / 1000.0,
        mdj_knob_t_us(255) / 1000.0);
    int mono = 1;
    uint32_t last = 0;
    for (int v = 0; v <= 255; v++) {
      uint32_t t = mdj_knob_t_us(v);
      if (t < last)
        mono = 0;
      last = t;
    }
    CHECK(mdj_knob_t_us(0) == 0 && mdj_knob_t_us(10) == 0 && mdj_knob_t_us(11) == 0 &&
              fabs(mdj_knob_t_us(25) / 1000.0 - 12.5) < 0.06 && fabs(mdj_knob_t_us(100) / 1000.0 - 175.0) < 0.06 &&
              mono,
          "linear in between: 25 -> %.2f ms (12.5), 100 -> %.2f (175.0); 0 up to 11; never falling as v grows",
          mdj_knob_t_us(25) / 1000.0, mdj_knob_t_us(100) / 1000.0);
  }
  printf("[2] the scale\n");
  {
    int id = 1;
    for (int k = 0; k < 256; k++) {
      int w = (int)floor(255.0 * k / 254.0 + 0.5);
      if (w > 255)
        w = 255;
      if (mdj_knob_v(k) != w)
        id = 0;
    }
    CHECK(
        id && mdj_knob_v(127) == 128 && mdj_knob_v(254) == 255 && mdj_knob_v(255) == 255,
        "0-254, the ends the unit reads (2026-11-29): v = 255 k / 254 rounded at every k (127 -> 128, 254 -> 255; a 255 held at 255)");
  }
  printf("[3] a knob's ends\n");
  CHECK(mdj_knob_t_us(mdj_knob_v(0)) == 0 && mdj_knob_t_us(mdj_knob_v(254)) == 5548000,
        "fully left (0) instant, fully right (254, the unit's end) 5,548 ms");
  printf("[4] the units with the knobs\n");
  {
    CHECK(
        mdj_knob_unit(0x01) && mdj_knob_unit(0x05) && mdj_knob_unit(0x09) && mdj_knob_unit(0x0d) &&
            !mdj_knob_unit(0x11) && !mdj_knob_unit(0x15) && !mdj_knob_unit(0) && !mdj_knob_unit(0x03),
        "0x01, 0x05, 0x09, 0x0d (MDJ-1000, MDJ-900): the knob; 0x11, 0x15 (MDJ-600, MDJ-500), 0 and 0x03: the settings' times");
  }
  return verdict();
}
