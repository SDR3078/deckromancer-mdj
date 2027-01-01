/* mdj_knob.h — the START and STOP TIME knobs of the MDJ-900 and MDJ-1000, on the CDJ-2000NXS2's scale.
 *
 *   the knobs        the driver's record has three knob bytes (mdj_input_t's knob[], bytes 37 to 39). START moves
 *                    knob[0] and STOP knob[1], each from 0 to 254: measured on a unit, and the stock app reads them so.
 *                    knob[2] is FILTER, which the player leaves alone
 *   what they do     START is how long the platter takes to its speed after PLAY, after it has coasted out, and after a
 *                    hand that let go of it at rest. STOP is how long it takes to stand after PAUSE, and under a hand
 *                    that rests on it. Fully left is at once (DECISIONS Q181). VINYL SPEED ADJUST does nothing on these
 *                    units, for the CDJ has no such setting. On the others the settings say it all: brake_ms, start_ms,
 *                    vsa_mode (app_ramp_frames)
 *   the scale        the knob's byte, 0 to 254, gives the CDJ's v from 0 to 255, and that gives the CDJ's time: none up
 *                    to v 11, 60 ms at 64, 330 at 128, 1,411 at 192, 5,548 at 255. The table was read off a CDJ's
 *                    firmware, which moves the platter by a step every 3 ms (FINDINGS Addendum 80 §5)
 *
 * Integers only, no allocation, no system call. tests/knob_test.c */
#ifndef MDJ_KNOB_H
#define MDJ_KNOB_H
#include <stdint.h>
#include "../common/mdj_unit.h"

/* the CDJ's times, in tenths of a millisecond, at these values of v; linear in between */
static const uint8_t MDJ_KNOB_V[37] = {0,   10,  12,  16,  20,  24,  28,  32,  40,  48,  56,  64,  72,
                                       80,  88,  96,  104, 112, 120, 128, 136, 144, 152, 160, 168, 176,
                                       184, 192, 200, 208, 216, 224, 232, 240, 248, 252, 255};
static const uint16_t MDJ_KNOB_T[37] = {0,     0,     100,   100,   100,   100,   200,   200,   300,   400,
                                        500,   600,   900,   1100,  1300,  1500,  2000,  2400,  2801,  3301,
                                        4201,  5100,  5901,  6903,  8702,  10403, 12108, 14113, 17623, 21141,
                                        24557, 28572, 35425, 42452, 49461, 52958, 55480};

/* T(v) in microseconds; 0 is at once */
static inline uint32_t mdj_knob_t_us(int v) {
  if (v <= 0)
    return 0;
  if (v >= 255)
    return (uint32_t)MDJ_KNOB_T[36] * 100;
  int i = 0;
  while (MDJ_KNOB_V[i + 1] < v)
    i++;
  int a = MDJ_KNOB_V[i], b = MDJ_KNOB_V[i + 1];
  uint32_t ta = (uint32_t)MDJ_KNOB_T[i] * 100, tb = (uint32_t)MDJ_KNOB_T[i + 1] * 100;
  /* (nothing was measured between 10 and 12: up to 11 is at once) */
  if (v == b)
    return tb;
  if (!ta)
    return 0;
  return ta + (uint32_t)(((uint64_t)(tb - ta) * (uint32_t)(v - a) + (uint32_t)(b - a) / 2) / (uint32_t)(b - a));
}

#define MDJ_KNOB_MOST 254 /* a knob's byte fully right; fully left it is 0 */

/* the raw byte k as the CDJ's v: 255 k / MDJ_KNOB_MOST, rounded, and held to 255 */
static inline int mdj_knob_v(int k) {
  int v = (255 * k + MDJ_KNOB_MOST / 2) / MDJ_KNOB_MOST;
  return v > 255 ? 255 : v;
}

/* has this unit the knobs? The MDJ-1000 and the MDJ-900 types */
static inline int mdj_knob_unit(int unit_type) {
  return mdj_unit_is_big(unit_type);
}
#endif
