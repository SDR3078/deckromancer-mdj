/* clockreal_test — the player's true time (src/common/mdj_tclk.h) on a kernel whose clock really runs slow.
 *
 * On the unit a true second shows as 0.9766 s on the kernel's clock. Here the old kernel is told to run that slow
 * (slowclock.c), and its raw clock, which that does not touch, plays the sound chip: 44,100 frames in each of its
 * seconds. So the player's own code measures a real clock, with a real kernel's sleeps and a real processor's delays
 * between two readings.
 *
 * It passes when the clock is as slow as the unit's to begin with, when the player finds that loss from either start
 * (told so, or told the clock is right), and when its true time then stays within 1 ms of the raw clock for ten
 * seconds. */
#include <stdio.h>
#include <stdint.h>
#include <time.h>
#include "common/mdj_tclk.h"

#define CLOCK_RAW 4 /* CLOCK_MONOTONIC_RAW, since 2.6.28 */
#define UNIT_LOSS 0.024

static int fails;

static int64_t now_us(int clock) {
  struct timespec t;
  if (clock_gettime(clock, &t) != 0)
    return -1;
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void check(int ok, const char *what, double got) {
  printf("  %s %s: %.6f\n", ok ? "ok  " : "FAIL", what, got);
  if (!ok)
    fails++;
}

static void nap(int ms) {
  struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
  nanosleep(&t, 0);
}

/* both clocks, read as close together as they come */
static void both(int64_t *kernel, int64_t *raw) {
  int64_t least = 1 << 30;
  for (int i = 0; i < 20; i++) {
    int64_t a = now_us(CLOCK_MONOTONIC), r = now_us(CLOCK_RAW), b = now_us(CLOCK_MONOTONIC);
    if (b - a >= least)
      continue;
    least = b - a;
    *kernel = a + (b - a) / 2;
    *raw = r;
  }
}

static double kernel_loss(int seconds) {
  int64_t k0 = 0, r0 = 0, k1 = 0, r1 = 0;
  both(&k0, &r0);
  nap(seconds * 1000);
  both(&k1, &r1);
  return (double)(r1 - r0) / (double)(k1 - k0) - 1;
}

/* the player's clock from this first guess: the loss it settles on, and how far its true time strays from the raw clock
 * after that */
static void follow(const char *name, int32_t guess) {
  int64_t k = 0, r = 0, raw0 = 0;
  both(&k, &raw0);
  mdj_tclk_t c;
  mdj_tclk_init(&c, guess, k);
  for (int i = 0; i < 60; i++) { /* 15 s: three windows and more */
    nap(250);
    both(&k, &r);
    mdj_tclk_take(&c, k, (uint32_t)((r - raw0) * MDJ_TCLK_FRAMES / 1000000), 1);
  }
  char what[96];
  snprintf(what, sizeof what, "%s: the share of true time the kernel's clock loses", name);
  check(c.loss == MDJ_TCLK_UNIT, what, (double)c.loss / MDJ_TCLK_ONE);
  int64_t apart0 = mdj_tclk_us(&c, k) - r, most = 0;
  for (int i = 0; i < 40; i++) {
    nap(250);
    both(&k, &r);
    int64_t apart = mdj_tclk_us(&c, k) - r - apart0;
    if (apart < 0)
      apart = -apart;
    if (apart > most)
      most = apart;
  }
  snprintf(what, sizeof what, "%s: its true time against the raw clock over 10 s, ms at most", name);
  check(most <= 1000, what, most / 1000.0);
}

int main(void) {
  double loss = kernel_loss(5);
  check(loss > UNIT_LOSS - 0.0005 && loss < UNIT_LOSS + 0.0005, "this kernel's clock is as slow as the unit's (0.024)",
        loss);
  follow("told at the start", MDJ_TCLK_UNIT);
  follow("told the clock is right", 0);
  printf(fails ? "FAILED: %d failure(s)\n" : "PASSED: %d failure(s)\n", fails);
  return fails != 0;
}
