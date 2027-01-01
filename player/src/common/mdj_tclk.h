/* mdj_tclk.h — true time: the kernel's clock, corrected by the sound chip's.
 *
 * On the unit a true second shows as 0.9766 s on the kernel's clock: its 2.6.31 counts a 32,000 Hz timer as 32,768 Hz.
 * The sound chip is right: it plays 44,100 frames in a true second. BEAT SYNC compares the two, so it takes its times
 * from here:
 *   mdj_tclk_us(c, kernel time)   the true time, us
 *   mdj_tclk_rate(c)              the frames the DAC plays in a kernel second (45,158 on the unit, 44,100 where the
 *                                 clock is right)
 *
 * How much the kernel's clock loses is assumed at the start and then measured, for as long as the output clock
 * (mdj_outclock.h) says how many frames the DAC has played. It changes only when two windows in a row say the same: one
 * bad reading of the DAC's place changes nothing. A unit whose kernel clock is right measures no loss and gets its own
 * times back; so does a state that is all zeros.
 *
 * The main loop's alone. Integers; no allocation, no lock, no system call, no print. tests/tclk_test.c; FINDINGS
 * Addendum 100 §3 */
#ifndef MDJ_TCLK_H
#define MDJ_TCLK_H
#include <stdint.h>
#include <string.h>

#define MDJ_TCLK_FRAMES    44100   /* the DAC's frames in a true second (mdj_engine.h's MDJ_OUT_RATE) */
#define MDJ_TCLK_ONE       1048576 /* 1 in Q20 */
#define MDJ_TCLK_UNIT      25166   /* 0.024: the unit's loss, 32,768 / 32,000 - 1 */
/* 0.2 %: this near to the unit's loss, or to none, it is that. One crystal drives both clocks: the ratio is exact */
#define MDJ_TCLK_SNAP      2097
#define MDJ_TCLK_SAME      210     /* 0.02 %: two windows this near say the same */
#define MDJ_TCLK_MOST      104858  /* 10 %: a loss or gain beyond it is a wrong count, not a clock */
#define MDJ_TCLK_WINDOW_US 4000000 /* a window is at least this long (kernel us) */
#define MDJ_TCLK_LOOK_US   250000  /* the output clock is looked at this often */

typedef struct {
  int32_t loss;           /* the share of true time the kernel's clock loses, Q20 */
  int64_t kernel0, true0; /* one moment on both clocks: the start, then wherever the loss changed */
  int64_t looked_us;      /* the last look at the output clock (kernel us) */
  int open;               /* a window is open: */
  int64_t win_us;         /* ... from this kernel time, */
  uint32_t win_frames;    /* ... with this many frames played by then, */
  uint32_t run;           /* ... in this run of the output clock (a new one begins where the DAC may have stopped) */
  int said;               /* the window before said something: */
  int32_t said_loss;      /* ... this */
  int64_t log_us;         /* the log's own, longer span: from when, */
  uint32_t log_frames;    /* ... and the frames played by then */
} mdj_tclk_t;

/* the loss to start with, for a kernel of this release (uname) */
static inline int32_t mdj_tclk_assumed(const char *release) {
  return strncmp(release, "2.6.31", 6) == 0 ? MDJ_TCLK_UNIT : 0;
}

/* from kernel time now_us on; both clocks show the same at that moment */
static inline void mdj_tclk_init(mdj_tclk_t *c, int32_t loss, int64_t now_us) {
  memset(c, 0, sizeof *c);
  c->loss = loss;
  c->kernel0 = now_us;
  c->true0 = now_us;
  c->looked_us = now_us - MDJ_TCLK_LOOK_US;
}

/* a kernel time as a true time. (Only the share lost is multiplied: nothing comes near 2^63 in years) */
static inline int64_t mdj_tclk_us(const mdj_tclk_t *c, int64_t kernel_us) {
  int64_t since = kernel_us - c->kernel0;
  int64_t lost = since * c->loss / MDJ_TCLK_ONE;
  return c->true0 + since + lost;
}

/* a true span as the kernel's clock counts it */
static inline int64_t mdj_tclk_kernel_span(const mdj_tclk_t *c, int64_t true_span_us) {
  return true_span_us * MDJ_TCLK_ONE / (MDJ_TCLK_ONE + c->loss);
}

/* the frames the DAC plays in a kernel second */
__attribute__((noinline, unused)) static uint32_t mdj_tclk_rate(const mdj_tclk_t *c) {
  int64_t more = ((int64_t)MDJ_TCLK_FRAMES * c->loss + MDJ_TCLK_ONE / 2) >> 20;
  return (uint32_t)(MDJ_TCLK_FRAMES + more);
}

/* the loss that `frames` played in span_us kernel us show, as measured, Q20 */
static inline int64_t mdj_tclk_loss(uint32_t frames, int64_t span_us) {
  int64_t true_us = (int64_t)frames * 1000000 / MDJ_TCLK_FRAMES;
  return true_us * MDJ_TCLK_ONE / span_us - MDJ_TCLK_ONE;
}

static inline int mdj_tclk_near(int64_t a, int64_t b, int64_t by) {
  int64_t apart = a > b ? a - b : b - a;
  return apart <= by;
}

/* a measured loss as the one we know when it is that near */
static inline int32_t mdj_tclk_known(int64_t loss) {
  if (mdj_tclk_near(loss, MDJ_TCLK_UNIT, MDJ_TCLK_SNAP))
    return MDJ_TCLK_UNIT;
  if (mdj_tclk_near(loss, 0, MDJ_TCLK_SNAP))
    return 0;
  return (int32_t)loss;
}

/* another loss from kernel time now_us on: the true time goes on from where it is */
static inline void mdj_tclk_change(mdj_tclk_t *c, int32_t loss, int64_t now_us) {
  c->true0 = mdj_tclk_us(c, now_us);
  c->kernel0 = now_us;
  c->loss = loss;
}

/* the measuring begins here: at the first count, and wherever the DAC may have stopped after the last one */
static inline void mdj_tclk_begin(mdj_tclk_t *c, int64_t at_us, uint32_t frames, uint32_t run) {
  c->open = 1;
  c->win_us = at_us;
  c->win_frames = frames;
  c->run = run;
  c->said = 0;
  c->log_us = at_us;
  c->log_frames = frames;
}

/* a window's answer: taken when the window before said the same */
static inline void mdj_tclk_answer(mdj_tclk_t *c, int64_t loss, int64_t at_us) {
  if (!mdj_tclk_near(loss, 0, MDJ_TCLK_MOST)) {
    c->said = 0;
    return;
  }
  int32_t now = mdj_tclk_known(loss);
  int twice = c->said && mdj_tclk_near(now, c->said_loss, MDJ_TCLK_SAME);
  if (twice && !mdj_tclk_near(now, c->loss, MDJ_TCLK_SAME))
    mdj_tclk_change(c, now, at_us);
  c->said = 1;
  c->said_loss = now;
}

/* time for a look at the output clock? */
static inline int mdj_tclk_due(mdj_tclk_t *c, int64_t now_us) {
  if (now_us - c->looked_us < MDJ_TCLK_LOOK_US)
    return 0;
  c->looked_us = now_us;
  return 1;
}

/* what the output clock says: `frames` played by kernel time at_us, in its run `run`. Returns 1 when that ended a
 * window */
static inline int mdj_tclk_take(mdj_tclk_t *c, int64_t at_us, uint32_t frames, uint32_t run) {
  if (!c->open || run != c->run) {
    mdj_tclk_begin(c, at_us, frames, run);
    return 0;
  }
  int64_t span = at_us - c->win_us;
  if (span < MDJ_TCLK_WINDOW_US)
    return 0;
  uint32_t played = frames - c->win_frames; /* (the count wraps at 2^32; the difference does not) */
  mdj_tclk_answer(c, mdj_tclk_loss(played, span), at_us);
  c->win_us = at_us;
  c->win_frames = frames;
  return 1;
}

/* the log's figure: the loss as measured after the log's last line, Q20, and over how long (*span_us 0: nothing was
 * measured) */
static inline int64_t mdj_tclk_measured(const mdj_tclk_t *c, int64_t *span_us) {
  *span_us = c->win_us - c->log_us;
  if (*span_us <= 0)
    return 0;
  return mdj_tclk_loss(c->win_frames - c->log_frames, *span_us);
}

static inline void mdj_tclk_logged(mdj_tclk_t *c) {
  c->log_us = c->win_us;
  c->log_frames = c->win_frames;
}
#endif
