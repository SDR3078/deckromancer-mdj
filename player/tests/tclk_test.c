/* tclk_test — true time from the kernel's clock (src/common/mdj_tclk.h; FINDINGS Addendum 100 §3).
 *
 * A modelled unit: a DAC that plays 44,100 frames in a true second; a kernel clock that runs at `runs` of true time
 * (0.9766 on the unit) and moves in the unit's steps of 1/32,768 s; an audio thread that writes a period whenever one
 * has room and publishes through the player's own output clock (src/common/mdj_outclock.h); a main loop that looks at
 * it every 2 ms, as the player's app_clock_step does.
 *
 *   tclk_test        every part
 *   tclk_test N      part N alone
 * It prints a line a check; the exit code is 1 when one fails. */
#include "common/mdj_outclock.h"
#include "common/mdj_tclk.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "check.h"

enum { PERIOD = 256, PERIODS = 4 };

#define UNIT_RUNS (32000.0 / 32768.0)
static const double FRAMES_PER_US = 0.0441;

typedef struct {
  double runs;         /* the kernel's clock: its share of true time */
  double kernel_start; /* what it shows at true time 0, us */
  double t;            /* true time, us */
  double dac_stood;    /* the true time the DAC has stood still in all, us */
  int64_t written;     /* frames in the queue's count */
  int late_periods;    /* the next publication's reading of the DAC is this many periods old (one reading) */
  int miscount;        /* frames counted with every period that nobody wrote */
  mdj_oc_t oc;
  mdj_tclk_t clock;
  int looks;
  double worst_step; /* the largest jump of the true time where the loss changed, us */
} unit_t;

static int64_t kernel_us(const unit_t *u) {
  double shows = u->kernel_start + u->t * u->runs;
  double ticks = floor(shows * 0.032768);
  return (int64_t)(ticks / 0.032768);
}

static int64_t played(const unit_t *u) {
  return (int64_t)floor((u->t - u->dac_stood) * FRAMES_PER_US);
}

static unit_t *unit_new(double runs, int32_t assumed, double kernel_start) {
  unit_t *u = calloc(1, sizeof *u);
  if (!u)
    exit(99);
  u->runs = runs;
  u->kernel_start = kernel_start;
  u->written = PERIOD * PERIODS;
  mdj_oc_reset(&u->oc, 0);
  mdj_tclk_init(&u->clock, assumed, kernel_us(u));
  return u;
}

/* the audio thread: every period that has room is written and published */
static void audio(unit_t *u) {
  while (u->written - played(u) <= PERIOD * (PERIODS - 1)) {
    mdj_oc_block(&u->oc, 1000, 65536, PERIOD, 0, 0, 0, 1);
    u->oc.wrote += (uint32_t)u->miscount;
    u->written += PERIOD;
    int64_t queued = u->written - played(u) + u->late_periods * PERIOD;
    u->late_periods = 0;
    mdj_oc_written(&u->oc, queued, PERIOD, kernel_us(u));
  }
}

/* the main loop's look, as app_clock_step makes it */
static void look(unit_t *u) {
  int64_t now = kernel_us(u);
  if (!mdj_tclk_due(&u->clock, now))
    return;
  u->looks++;
  int64_t at_us;
  uint32_t frames, run;
  if (!mdj_oc_played(&u->oc, &at_us, &frames, &run))
    return;
  int64_t before = mdj_tclk_us(&u->clock, at_us);
  int32_t was = u->clock.loss;
  mdj_tclk_take(&u->clock, at_us, frames, run);
  double step = fabs((double)(mdj_tclk_us(&u->clock, at_us) - before));
  if (u->clock.loss != was && step > u->worst_step)
    u->worst_step = step;
}

static void run_s(unit_t *u, double seconds) {
  double end = u->t + seconds * 1e6;
  while (u->t < end) {
    u->t += 2000;
    audio(u);
    look(u);
  }
}

/* the DAC stands for this long, as in an xrun or a reopen: the queue is lost and the output clock told, as
 * app_au_queue_gone does (app_auperiod.h) */
static void dac_stops(unit_t *u, double us) {
  u->t += us;
  u->dac_stood += us;
  u->written = played(u);
  mdj_oc_reset(&u->oc, PERIODS);
}

/* how far the clock's seconds are from true ones, in parts of a million, over the next `seconds` */
static double off_ppm(unit_t *u, double seconds) {
  double t0 = u->t;
  int64_t a = mdj_tclk_us(&u->clock, kernel_us(u));
  run_s(u, seconds);
  int64_t b = mdj_tclk_us(&u->clock, kernel_us(u));
  return ((double)(b - a) / (u->t - t0) - 1) * 1e6;
}

/* ---------- the parts ---------- */
static void part1(void) {
  printf("[1] the unit's clock, 0.9766 of true time\n");
  unit_t *u = unit_new(UNIT_RUNS, mdj_tclk_assumed("2.6.31-207-g7286c01"), 5e6);
  CHECK(u->clock.loss == MDJ_TCLK_UNIT, "its kernel is known: 1.024 from the first moment (loss %d)", u->clock.loss);
  double off = off_ppm(u, 60);
  CHECK(fabs(off) < 2 && u->clock.loss == MDJ_TCLK_UNIT,
        "a minute on, measured, still exactly that; its seconds are true within 2 ppm (%+.2f; the raw clock %+.0f)",
        off, (UNIT_RUNS - 1) * 1e6);
  CHECK(mdj_tclk_rate(&u->clock) == 45158, "the DAC plays 45,158 frames in one of its seconds (%u)",
        mdj_tclk_rate(&u->clock));
  CHECK(mdj_tclk_kernel_span(&u->clock, 20000) == 19531, "20 ms of true time are 19.531 ms of its own (%lld us)",
        (long long)mdj_tclk_kernel_span(&u->clock, 20000));
  free(u);
  u = unit_new(UNIT_RUNS, 0, 5e6);
  run_s(u, 9);
  CHECK(u->clock.loss == MDJ_TCLK_UNIT,
        "a kernel not known, taken for right at the start: exactly 1.024 after two windows (loss %d)", u->clock.loss);
  free(u);
}

static void part2(void) {
  printf("[2] a kernel clock that runs right\n");
  unit_t *u = unit_new(1.0, mdj_tclk_assumed("2.6.31"), 7e6);
  run_s(u, 9);
  CHECK(u->clock.loss == 0, "taken for the unit's at the start: exactly none after two windows (loss %d)",
        u->clock.loss);
  double off = off_ppm(u, 60);
  CHECK(fabs(off) < 2, "and its seconds are true from then on (%+.2f ppm)", off);
  CHECK(mdj_tclk_rate(&u->clock) == 44100, "44,100 frames a second (%u)", mdj_tclk_rate(&u->clock));
  free(u);
  u = unit_new(1.0, mdj_tclk_assumed("7.0.14"), 7e6);
  run_s(u, 30);
  int64_t now = kernel_us(u);
  CHECK(u->clock.loss == 0 && mdj_tclk_us(&u->clock, now) == now,
        "an ordinary kernel: its own time back, to the microsecond");
  free(u);
  mdj_tclk_t zeros;
  memset(&zeros, 0, sizeof zeros);
  CHECK(mdj_tclk_us(&zeros, 123456789012345) == 123456789012345 && mdj_tclk_rate(&zeros) == 44100,
        "a state that is all zeros is a right clock too");
}

static void part3(void) {
  printf("[3] a clock nobody has met: 0.9900 of true time, and 1.0300\n");
  static const double RUNS[2] = {0.9900, 1.0300};
  for (int i = 0; i < 2; i++) {
    unit_t *u = unit_new(RUNS[i], 0, 5e6);
    run_s(u, 9);
    double off = off_ppm(u, 60);
    CHECK(fabs(off) < 200, "%.4f: taken as measured, its seconds true within 0.02 %% (%+.0f ppm; the raw clock %+.0f)",
          RUNS[i], off, (RUNS[i] - 1) * 1e6);
    free(u);
  }
}

static void part4(void) {
  printf("[4] the true time goes on where the loss changes\n");
  static const double RUNS[3] = {UNIT_RUNS, 1.0, 0.99};
  static const int32_t ASSUMED[3] = {0, MDJ_TCLK_UNIT, MDJ_TCLK_UNIT};
  for (int i = 0; i < 3; i++) {
    unit_t *u = unit_new(RUNS[i], ASSUMED[i], 5e6);
    int64_t last = mdj_tclk_us(&u->clock, kernel_us(u));
    int back = 0;
    for (int k = 0; k < 10000; k++) {
      run_s(u, 0.002);
      int64_t now = mdj_tclk_us(&u->clock, kernel_us(u));
      if (now < last)
        back++;
      last = now;
    }
    CHECK(u->clock.loss != ASSUMED[i] && u->worst_step <= 1 && !back,
          "%.4f: it changed (%d to %d), the time by at most %.0f us there, never backwards", RUNS[i], ASSUMED[i],
          u->clock.loss, u->worst_step);
    free(u);
  }
}

static void part5(void) {
  printf("[5] the DAC stops: an xrun of 200 ms every 4.2 s, for a minute\n");
  unit_t *u = unit_new(UNIT_RUNS, MDJ_TCLK_UNIT, 5e6);
  int changed = 0;
  for (int i = 0; i < 14; i++) {
    run_s(u, 4.2);
    dac_stops(u, 200000);
    if (u->clock.loss != MDJ_TCLK_UNIT)
      changed++;
  }
  CHECK(
      !changed,
      "no gap is ever measured: the loss stays (changed %d times; counted through, each window would say 4.8 %% more)",
      changed);
  run_s(u, 9);
  int64_t span;
  mdj_tclk_measured(&u->clock, &span);
  CHECK(u->clock.loss == MDJ_TCLK_UNIT && span >= 4000000,
        "and the measuring goes on after the last (%.1f s measured since)", span / 1e6);
  free(u);
}

/* the frames the window that is open began with, against the truth: a bad reading shows here */
static int64_t win_off(const unit_t *u) {
  double true_us = ((double)u->clock.win_us - u->kernel_start) / u->runs;
  return (int64_t)u->clock.win_frames - (int64_t)(true_us * FRAMES_PER_US);
}

static void part6(void) {
  printf("[6] a bad reading of the DAC's place at the end of a window: the pointer three periods (17 ms) old\n");
  unit_t *u = unit_new(UNIT_RUNS, MDJ_TCLK_UNIT, 5e6);
  int changed = 0, bad = 0;
  int64_t good = 0;
  run_s(u, 5);
  good = win_off(u);
  for (int i = 0; i < 20; i++) {
    while (kernel_us(u) - u->clock.win_us < 3900000)
      run_s(u, 0.002);
    int64_t was = u->clock.win_us;
    while (u->clock.win_us == was) {   /* until that window has ended */
      u->late_periods = i % 2 ? 0 : 3; /* every other one on a bad reading */
      run_s(u, 0.002);
    }
    if (win_off(u) < good - 2 * PERIOD)
      bad++;
    if (u->clock.loss != MDJ_TCLK_UNIT)
      changed++;
  }
  CHECK(bad == 10, "ten windows of twenty ended on one (%d)", bad);
  CHECK(!changed,
        "each makes two windows wrong, by +0.4 and -0.4 %%, never two the same: the loss never moved (%d times)",
        changed);
  free(u);
}

static void part7(void) {
  printf("[7] a count that is no clock: 25 %% too many frames, steadily\n");
  unit_t *u = unit_new(UNIT_RUNS, MDJ_TCLK_UNIT, 5e6);
  u->miscount = PERIOD / 4;
  run_s(u, 60);
  int64_t span;
  double says = (double)mdj_tclk_measured(&u->clock, &span) / MDJ_TCLK_ONE;
  CHECK(says > 0.25 && span > 50000000, "it is measured as a clock that loses %.0f %%, window after window",
        says * 100);
  CHECK(u->clock.loss == MDJ_TCLK_UNIT, "beyond 10 %% nothing is believed: the loss stays (%d)", u->clock.loss);
  free(u);
}

static void part8(void) {
  printf("[8] the count of frames wraps at 2^32 (after 27 hours)\n");
  unit_t *u = unit_new(UNIT_RUNS, 0, 5e6);
  u->oc.wrote = 0xffffffffu - 50000; /* wraps about a second from now */
  run_s(u, 9);
  CHECK(u->oc.wrote < 1000000 && u->clock.loss == MDJ_TCLK_UNIT,
        "measured across it: exactly 1.024 (the count at %u now)", u->oc.wrote);
  free(u);
}

static void part9(void) {
  printf("[9] audio_rewind: a hot cue four times a second gives two periods back each time\n");
  unit_t *u = unit_new(UNIT_RUNS, 0, 5e6);
  for (int i = 0; i < 40; i++) {
    run_s(u, 0.25);
    int64_t give = u->written - played(u) - PERIOD;
    if (give > 2 * PERIOD)
      give = 2 * PERIOD;
    if (give < 0)
      give = 0;
    u->written -= give;
    mdj_oc_rewound(&u->oc, (uint32_t)give);
  }
  CHECK(u->clock.loss == MDJ_TCLK_UNIT, "the frames given back are not counted as played: exactly 1.024 (loss %d)",
        u->clock.loss);
  free(u);
}

static void part10(void) {
  printf("[10] a machine that has been up for 300 days\n");
  unit_t *u = unit_new(UNIT_RUNS, MDJ_TCLK_UNIT, 300 * 86400e6);
  double off = off_ppm(u, 30);
  CHECK(fabs(off) < 3, "its seconds are true (%+.2f ppm)", off);
  free(u);
}

static void part11(void) {
  printf("[11] what the log says, and how often the output clock is looked at\n");
  unit_t *u = unit_new(UNIT_RUNS, MDJ_TCLK_UNIT, 5e6);
  run_s(u, 5);
  mdj_tclk_logged(&u->clock);
  u->looks = 0;
  run_s(u, 60);
  int64_t span;
  double measured = 1 + (double)mdj_tclk_measured(&u->clock, &span) / MDJ_TCLK_ONE;
  CHECK(fabs(measured - 1.024) < 0.00002 && span > 50000000, "1.0240 in use, measured %.5f over %.0f s", measured,
        span / 1e6);
  CHECK(u->looks >= 200 && u->looks <= 245, "about four looks a second, not one a pass (%d in a minute)", u->looks);
  free(u);
}

static void part12(void) {
  printf("[12] the kernels known\n");
  CHECK(mdj_tclk_assumed("2.6.31") == MDJ_TCLK_UNIT && mdj_tclk_assumed("2.6.31-207-g7286c01") == MDJ_TCLK_UNIT,
        "the unit's 2.6.31, with or without its suffix: 1.024");
  CHECK(!mdj_tclk_assumed("2.6.35.3") && !mdj_tclk_assumed("5.15.0") && !mdj_tclk_assumed("2.6.3") &&
            !mdj_tclk_assumed(""),
        "any other, or none: right until measured");
}

/* a kernel clock that counts `runs` seconds in a true one, looked at by hand: the count when so many true seconds have
 * passed, in run `run` */
static int look_at(mdj_tclk_t *c, double true_s, double runs, double played_s, uint32_t run) {
  return mdj_tclk_take(c, 1000000 + (int64_t)(true_s * runs * 1e6 + 0.5), (uint32_t)(played_s * 44100 + 0.5), run);
}

static void part13(void) {
  printf("[13] two windows in a row must agree, and nothing may lie between them\n");
  mdj_tclk_t c;
  mdj_tclk_init(&c, 0, 1000000);
  look_at(&c, 0, UNIT_RUNS, 0, 1);
  look_at(&c, 5, UNIT_RUNS, 5, 1); /* one window says 1.024 */
  look_at(&c, 6, UNIT_RUNS, 6, 2); /* an xrun: a new run of the count */
  look_at(&c, 11, UNIT_RUNS, 11, 2);
  int32_t one = c.loss;
  look_at(&c, 16, UNIT_RUNS, 16, 2);
  CHECK(
      one == 0 && c.loss == MDJ_TCLK_UNIT,
      "an xrun between them: the word of the window before it is no longer one of the two (loss %d after one more, %d after two)",
      one, c.loss);
  mdj_tclk_init(&c, 0, 1000000);
  look_at(&c, 0, UNIT_RUNS, 0, 1);
  look_at(&c, 5, UNIT_RUNS, 5, 1);
  look_at(&c, 10, UNIT_RUNS, 11.5, 1); /* a window that says 33 %: a wrong count */
  look_at(&c, 15, UNIT_RUNS, 16.5, 1);
  one = c.loss;
  look_at(&c, 20, UNIT_RUNS, 21.5, 1);
  CHECK(one == 0 && c.loss == MDJ_TCLK_UNIT, "an impossible one between them: likewise (loss %d, then %d)", one,
        c.loss);
}

int main(int argc, char **argv) {
  static void (*const PART[])(void) = {part1, part2, part3,  part4,  part5,  part6, part7,
                                       part8, part9, part10, part11, part12, part13};

  enum { N = sizeof PART / sizeof PART[0] };

  int only = argc > 1 ? atoi(argv[1]) : 0;
  for (int i = 0; i < N; i++)
    if (!only || only == i + 1)
      PART[i]();
  return verdict();
}
