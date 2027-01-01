/* mdj_now.h — the player's one clock.
 * mdj_now_us() is CLOCK_MONOTONIC in microseconds. Whoever wants to know the time asks it. The one other clock is the
 * kernel's, of the stamps on what comes in from the network, and mdj_plnet.h turns those into this one. What must also
 * run in the simulator asks app_now(): there the time is that of the sound rendered so far. It is kept out of line, for
 * many ask it, and one copy in the image is enough. DECISIONS Q290 */
#ifndef MDJ_CLOCK_H
#define MDJ_CLOCK_H
#include <stdint.h>
#include <time.h>

__attribute__((noinline, unused)) static int64_t mdj_now_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
#endif
