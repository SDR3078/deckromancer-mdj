/* mdj_sinc.h — the resampler's filter tables: windowed sinc, five banks of 65 phases with 16 taps each.
 *
 * gen/mksinc.py works them out. The program carries phases 0 to 32 of each bank (mdj_sinc_half.h) and makes the others
 * from them when it starts, before main() and before any thread. The filter is the same on both sides of its middle, so
 * phase 64-p is phase p backwards. That saves half of the 10,400 bytes in the image.
 *   MDJ_SINC      the whole band: its cutoff is half the sample rate. Phase 0 gives a whole frame back as it is
 *   MDJ_SINC_AA   cut at 1/3, 1/4, 1/6 and 1/8 of the sample rate, for a track read faster than it was recorded.
 *                 mdj_sinc_bank_index in mdj_engine.h chooses
 * tests/sinc_table_test.c compares all 5,200 numbers with mksinc.py's own (mdj_sinc_table.h). FINDINGS Addendum 52 */
#ifndef MDJ_SINC_H
#define MDJ_SINC_H
#include <stdint.h>
#include "mdj_sinc_half.h"
#define MDJ_SINC_TAPS     16
#define MDJ_SINC_PHASES   64
#define MDJ_SINC_AA_BANKS 4
static int16_t MDJ_SINC[MDJ_SINC_PHASES + 1][MDJ_SINC_TAPS],
    MDJ_SINC_AA[MDJ_SINC_AA_BANKS][MDJ_SINC_PHASES + 1][MDJ_SINC_TAPS];

__attribute__((constructor)) static void mdj_sinc_init(void) {
  for (int b = 0; b <= MDJ_SINC_AA_BANKS; b++) {
    int16_t (*q)[MDJ_SINC_TAPS] = b ? MDJ_SINC_AA[b - 1] : MDJ_SINC;
    for (int p = 0; p <= MDJ_SINC_PHASES / 2; p++)
      for (int k = 0; k < MDJ_SINC_TAPS; k++) {
        q[p][k] = MDJ_SINC_HALF[b][p][k];
        if (p < MDJ_SINC_PHASES / 2)
          q[MDJ_SINC_PHASES - p][MDJ_SINC_TAPS - 1 - k] = MDJ_SINC_HALF[b][p][k];
      }
  }
}
#endif
