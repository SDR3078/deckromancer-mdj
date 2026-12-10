/* mdj_sinc.h — the resampler's windowed-sinc banks (mdj_engine.h): gen/mksinc.py's tables, of which the player carries
 * phases 0..32 (src/mdj_sinc_half.h, mksinc.py --half) and makes phases 33..64 when the program starts, phase 64-p as
 * phase p reversed — the design is symmetric in t (the tap at t = k - 7 - p/64 is, for phase 64-p, the tap 15-k at -t),
 * and mksinc.py's own phases agree, all but phase 32, which is carried as it is. The image's room: half the table.
 * tests/sinc_table_test.c compares all 5,200 entries with src/mdj_sinc_table.h (mksinc.py's full output).
 * MDJ_SINC: cutoff 0.5 fs (phase 0 the unit impulse); MDJ_SINC_AA[4]: 1/3, 1/4, 1/6, 1/8 fs (Addendum 52).
 * A constructor: before main() and before any thread. 10,400 B of .bss. */
#ifndef MDJ_SINC_H
#define MDJ_SINC_H
#include <stdint.h>
#include "mdj_sinc_half.h"
#define MDJ_SINC_TAPS 16
#define MDJ_SINC_PHASES 64
#define MDJ_SINC_AA_BANKS 4
static int16_t MDJ_SINC[MDJ_SINC_PHASES+1][MDJ_SINC_TAPS], MDJ_SINC_AA[MDJ_SINC_AA_BANKS][MDJ_SINC_PHASES+1][MDJ_SINC_TAPS];
__attribute__((constructor)) static void mdj_sinc_init(void){
  for(int b=0;b<=MDJ_SINC_AA_BANKS;b++){
    int16_t (*q)[MDJ_SINC_TAPS]=b?MDJ_SINC_AA[b-1]:MDJ_SINC;
    for(int p=0;p<=MDJ_SINC_PHASES/2;p++) for(int k=0;k<MDJ_SINC_TAPS;k++){
      q[p][k]=MDJ_SINC_HALF[b][p][k];
      if(p<MDJ_SINC_PHASES/2) q[MDJ_SINC_PHASES-p][MDJ_SINC_TAPS-1-k]=MDJ_SINC_HALF[b][p][k];
    }
  }
}
#endif
