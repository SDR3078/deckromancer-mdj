/* sinc_table_test — the resampler's windowed-sinc banks, made when the program starts (half of them mirrored),
 * (src/dj/mdj_sinc.h, mdj_sinc_init), are gen/mksinc.py's tables: all 5,200 entries of src/dj/mdj_sinc_table.h
 * (MDJ_SINC and the four MDJ_SINC_AA banks), bit for bit, read back from the arrays mdj_engine.h's resampler reads, as
 * the constructor left them before main(). Run on the host, as 32-bit x86 binaries (SSE doubles and the x87's extended
 * precision) and, under qemu-arm, as the unit runs it (software doubles).
 *   build: cc -Isrc tests/sinc_table_test.c   -> "ALL SINC TABLE TESTS PASSED" */
#include "dj/mdj_sinc.h" /* the tables the resampler reads (mdj_engine.h includes it) */
#include <stdio.h>
#define MDJ_SINC    MDJ_SINC_REF /* mksinc.py's tables under other names */
#define MDJ_SINC_AA MDJ_SINC_AA_REF
#include "dj/mdj_sinc_table.h"
#undef MDJ_SINC
#undef MDJ_SINC_AA
#include "check.h"

int main(void) {
  int bad = 0, fb = 0, fp = 0, fk = 0;
  for (int b = 0; b <= MDJ_SINC_AA_BANKS; b++)
    for (int p = 0; p <= MDJ_SINC_PHASES; p++)
      for (int k = 0; k < MDJ_SINC_TAPS; k++) {
        int got = b ? MDJ_SINC_AA[b - 1][p][k] : MDJ_SINC[p][k],
            ref = b ? MDJ_SINC_AA_REF[b - 1][p][k] : MDJ_SINC_REF[p][k];
        if (got != ref && !bad++) {
          fb = b;
          fp = p;
          fk = k;
        }
      }
  CHECK(!bad, "all 5200 entries == mdj_sinc_table.h (MDJ_SINC and MDJ_SINC_AA[0..3], 65 phases x 16 taps)");
  if (bad)
    printf("       (%d differ; the first: bank %d phase %d tap %d = %d, the table %d)\n", bad, fb, fp, fk,
           fb ? MDJ_SINC_AA[fb - 1][fp][fk] : MDJ_SINC[fp][fk],
           fb ? MDJ_SINC_AA_REF[fb - 1][fp][fk] : MDJ_SINC_REF[fp][fk]);
  /* what the resampler relies on, stated once more: phase 0 of MDJ_SINC is the unit impulse, every phase sums to
   * 16384 */
  {
    int ok = MDJ_SINC[0][7] == 16384, sums = 0;
    for (int k = 0; k < MDJ_SINC_TAPS; k++)
      if (k != 7 && MDJ_SINC[0][k])
        ok = 0;
    for (int b = 0; b <= MDJ_SINC_AA_BANKS; b++)
      for (int p = 0; p <= MDJ_SINC_PHASES; p++) {
        int s = 0;
        for (int k = 0; k < MDJ_SINC_TAPS; k++)
          s += b ? MDJ_SINC_AA[b - 1][p][k] : MDJ_SINC[p][k];
        if (s != 16384)
          sums++;
      }
    CHECK(ok && !sums, "MDJ_SINC phase 0 is the unit impulse; all 325 phases sum to 16384");
    if (!ok || sums)
      printf("       (phase 0 %s the unit impulse; %d phases do not sum to 16384)\n", ok ? "is" : "is not", sums);
  }
  if (fails)
    return verdict();
  printf("ALL SINC TABLE TESTS PASSED\n"); /* verify.sh asks for this line */
  return 0;
}
