/* slowclock — make this kernel's clock run as slow as the unit's: 32,000 of its ticks counted as 32,768 (root; runs in
 * the emulated machine). The kernel's own way to correct its clock does it: each tick of 10,000 us adds 9,765.625 us
 * instead. CLOCK_MONOTONIC_RAW is not touched. */
#include <stdio.h>
#include <string.h>
#include <sys/timex.h>

#define TICK_US  9766    /* 10,000 x 32,000 / 32,768 = 9,765.625, ... */
#define REST_PPM (-38.4) /* ... and what is left of it */

int main(void) {
  struct timex t;
  memset(&t, 0, sizeof t);
  t.modes = ADJ_TICK | ADJ_FREQUENCY;
  t.tick = TICK_US;
  t.freq = (long)(REST_PPM * 65536);
  if (adjtimex(&t) < 0) {
    perror("adjtimex");
    return 1;
  }
  printf("slowclock: a tick of 10000 us counts %ld us, %.1f ppm more\n", t.tick, t.freq / 65536.0);
  return 0;
}
