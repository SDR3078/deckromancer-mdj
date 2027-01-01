/* lateness.h — how late a master's beat packets are: the models that tests/two_units.h and tests/beatclk_test.c share
 * (FINDINGS Addendum 100 §7).
 *
 *   LATE_REALTIME   this player since test player 6l, its beat thread at SCHED_FIFO 45: it waits for the audio thread's
 *                   own render only (modelled)
 *   LATE_ORDINARY   a unit up to release A63: as the two units measured it on 21 December 2026 (16.5 % more than 2 ms
 *                   late, the latest 15-17 ms)
 *   LATE_BURSTS     the same, but one stretch of twelve beats in ten is much worse (invented, to be worse than anything
 *                   measured)
 *   LATE_CDJ        a CDJ-2000nexus: it sends on a raster of about 3 ms, so up to that late, a little more or less each
 *                   beat, then a step (measured in Deep Symmetry's public captures S06, S13 and S15b:
 *                   tests/beatclk_test.c replays those too, where they are)
 * Everything is drawn from seeds: a run repeats to the last bit. */
#ifndef LATENESS_H
#define LATENESS_H
#include <math.h>
#include <stdint.h>

static inline uint64_t late_mix(uint64_t x) {
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

/* the k-th number of a stream, 0 to 1: the same for the same seed, whatever else is drawn */
static inline double late_chance(uint64_t seed, uint64_t stream, uint64_t k) {
  uint64_t s = late_mix(seed * 0x9e3779b97f4a7c15ull + stream);
  return (double)(late_mix(s + k * 0xd1342543de82ef95ull) >> 11) * (1.0 / 9007199254740992.0);
}

enum { LATE_REALTIME = 0, LATE_ORDINARY, LATE_BURSTS, LATE_CDJ };

#define LATE_RASTER_US 3004.0

/* a few very late: a decaying tail beyond 5 ms, never more than 20 */
static inline double late_tail(double mean_us, double v) {
  double x = 5000 - mean_us * log(1 - v * 0.9999);
  return x > 20000 ? 20000 : x;
}

/* how late the k-th beat's packet leaves, us, when its beat is at at_us (only the CDJ's depends on that) */
static inline double late_us(int how, uint64_t seed, uint64_t k, double at_us) {
  double u = late_chance(seed, 30, k), v = late_chance(seed, 31, k), w = late_chance(seed, 32, k);
  if (how == LATE_CDJ)
    return ceil(at_us / LATE_RASTER_US) * LATE_RASTER_US + 150 * v - at_us;
  if (how == LATE_REALTIME) {
    double render = 700 + 800 * w, late = 60 + 60 * v;
    /* (the audio thread renders for 0.7-1.5 ms in every period of 5.8) */
    if (u < render / 5805)
      late += v * render;
    return late;
  }
  int busy = how == LATE_BURSTS && late_chance(seed, 33, k / 12) < 0.10;
  if (busy) {
    if (u < 0.35)
      return 60 + 900 * v;
    if (u < 0.55)
      return 1000 + 1000 * v;
    if (u < 0.85)
      return 2000 + 3000 * v;
    return late_tail(3500, v);
  }
  if (u < 0.58)
    return 60 + 440 * v * v;
  if (u < 0.72)
    return 500 + 500 * v;
  if (u < 0.835)
    return 1000 + 1000 * v;
  if (u < 0.965)
    return 2000 + 3000 * v;
  return late_tail(2500, v);
}
#endif
