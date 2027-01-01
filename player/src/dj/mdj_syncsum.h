/* mdj_syncsum.h — how well we follow the master: measured all the time, said in one line of the log every ten seconds.
 *
 * What the line says, and why:
 *   the packets     how many of the master's beats came, how many did not
 *   their lateness  each packet against our clock of the master's beat (mdj_beatclk.h), in classes, with the earliest
 *                   and the latest. A punctual master shows here, and so does a network that is not
 *   the length      how long the master's beat really is, against the tempo it states. Two right clocks give 0.000 %.
 *                   Without this figure a clock that runs wrong stays hidden: the unit's own kernel clock runs 2.3 %
 *                   slow (FINDINGS Addendum 100 §2)
 *   the clock       how often a packet moved it, how often it jumped, and what kind of master it takes this one for
 *   our beat        as we hear it, against that clock, at every pass: the least, the most, the rms
 *   the correction  what the deck's tempo was off the match for it, and the match
 *
 * It reads what the sync worked out and changes nothing of it. Figures, and a player's number and name: nothing of a
 * library, ever. The main loop's, under the deck lock. tests/beatclk_test.c alone, tests/syncsum_check.py in the sim.
 * FINDINGS Addendum 100 §8 */
#ifndef MDJ_SYNCSUM_H
#define MDJ_SYNCSUM_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "mdj_beatclk.h"
#include "mdj_keylock.h" /* mdj_kl__isqrt64: the player's one square root */

#define MDJ_SS_US        10000000 /* a line every ten seconds */
#define MDJ_SS_RUN_LEAST 8        /* the length is said from this many packets on */

enum { MDJ_SS_EARLY = 0, MDJ_SS_ON, MDJ_SS_TO1, MDJ_SS_TO2, MDJ_SS_TO5, MDJ_SS_LATER, MDJ_SS_CLASSES };

/* A straight line through the packets of one run. A packet belongs to the run when it came a whole number of beats
 * after the one before it, at the tempo the run began with, give or take 25 ms. That is asked of the packets alone, not
 * of our clock: the length must be right just when the clock is not */
#define MDJ_SS_OFF_US 25000

typedef struct {
  uint32_t bpm100; /* the run's stated tempo */
  int32_t n;       /* its packets */
  /* the last one's beat, counted from the first; and how far it was from when it was due by the first, us */
  int64_t k, u;
  int64_t sum_k, sum_u, sum_kk, sum_ku;
} mdj_ss_run_t;

typedef struct {
  int64_t since_us; /* when the window began */
  int64_t last_us;  /* the packet before (0: none), of this window or the one before it */
  uint32_t packets, missed, moves, jumps;
  uint32_t late[MDJ_SS_CLASSES];
  int32_t late_least, late_most; /* us; least above most: no packet to judge */
  mdj_ss_run_t run, best;        /* the run under way; the window's longest */
  uint32_t passes;
  int32_t err_least, err_most; /* our beat against the clock, us */
  int64_t err_sq;
  int32_t corr_least, corr_most; /* the deck's tempo off the match, Q16 */
} mdj_syncsum_t;

/* another master: from the start */
static inline void mdj_ss_begin(mdj_syncsum_t *m, int64_t now_us) {
  memset(m, 0, sizeof *m);
  m->since_us = now_us;
  m->late_least = m->err_least = m->corr_least = INT32_MAX;
  m->late_most = m->err_most = m->corr_most = INT32_MIN;
}

/* the next ten seconds of the same master */
static inline void mdj_ss_next(mdj_syncsum_t *m, int64_t now_us) {
  int64_t last = m->last_us;
  mdj_ss_begin(m, now_us);
  m->last_us = last;
}

static inline void mdj_ss_range(int32_t *least, int32_t *most, int32_t v) {
  if (v < *least)
    *least = v;
  if (v > *most)
    *most = v;
}

static inline int mdj_ss_class(int32_t late_us) {
  if (late_us < -500)
    return MDJ_SS_EARLY;
  if (late_us <= 500)
    return MDJ_SS_ON;
  if (late_us <= 1000)
    return MDJ_SS_TO1;
  if (late_us <= 2000)
    return MDJ_SS_TO2;
  if (late_us <= 5000)
    return MDJ_SS_TO5;
  return MDJ_SS_LATER;
}

/* ---- the beats missed, and the beat's length ---- */
static inline void mdj_ss_run_begins(mdj_syncsum_t *m, uint32_t bpm100) {
  if (m->run.n > m->best.n)
    m->best = m->run;
  memset(&m->run, 0, sizeof m->run);
  m->run.bpm100 = bpm100;
  m->run.n = 1;
}

static inline void mdj_ss_run_goes_on(mdj_syncsum_t *m, int64_t beats, int64_t off_us) {
  mdj_ss_run_t *r = &m->run;
  r->n++;
  r->k += beats;
  r->u += off_us;
  r->sum_k += r->k;
  r->sum_u += r->u;
  r->sum_kk += r->k * r->k;
  r->sum_ku += r->k * r->u;
}

static inline void mdj_ss_gap(mdj_syncsum_t *m, const mdj_beatclk_t *c) {
  int64_t gap = c->packet_us - m->last_us;
  int64_t beats = (gap + c->len_us / 2) / c->len_us;
  int64_t off = gap - beats * c->len_us;
  int fits = m->last_us && beats >= 1 && beats <= MDJ_BC_LOST_BEATS && off < MDJ_SS_OFF_US && off > -MDJ_SS_OFF_US;
  m->last_us = c->packet_us;
  if (fits)
    m->missed += (uint32_t)(beats - 1);
  if (fits && m->run.n && m->run.bpm100 == c->bpm100)
    mdj_ss_run_goes_on(m, beats, off);
  else
    mdj_ss_run_begins(m, c->bpm100);
}

/* how far off its stated length a beat of the window's longest run is, %, + longer (least squares); 0 when there are
 * too few packets to say, and *beats is 0 then */
static inline double mdj_ss_length(const mdj_syncsum_t *m, int *beats) {
  const mdj_ss_run_t *r = m->run.n > m->best.n ? &m->run : &m->best;
  *beats = 0;
  int64_t spread = (int64_t)r->n * r->sum_kk - r->sum_k * r->sum_k;
  if (r->n < MDJ_SS_RUN_LEAST || spread <= 0)
    return 0;
  *beats = (int)r->k;
  double us_a_beat = (double)((int64_t)r->n * r->sum_ku - r->sum_k * r->sum_u) / (double)spread;
  return us_a_beat * r->bpm100 / 6e9 * 100;
}

/* ---- what is measured ---- */
/* a beat packet of the master we follow, just taken in by its clock, which did this with it (MDJ_BC_*) */
static inline void mdj_ss_packet(mdj_syncsum_t *m, const mdj_beatclk_t *c, int did) {
  if (did == MDJ_BC_NONE)
    return;
  m->packets++;
  if (did == MDJ_BC_MOVED)
    m->moves++;
  if (did == MDJ_BC_JUMPED)
    m->jumps++;
  if (did != MDJ_BC_STARTED && did != MDJ_BC_JUMPED) {
    m->late[mdj_ss_class(c->late_us)]++;
    mdj_ss_range(&m->late_least, &m->late_most, c->late_us);
  }
  mdj_ss_gap(m, c);
}

/* a pass of the controller: our beat against the clock, us, and the correction it applied */
static inline void mdj_ss_pass(mdj_syncsum_t *m, int32_t err_us, int32_t corr_q16) {
  m->passes++;
  m->err_sq += (int64_t)err_us * err_us;
  mdj_ss_range(&m->err_least, &m->err_most, err_us);
  mdj_ss_range(&m->corr_least, &m->corr_most, corr_q16);
}

static inline int mdj_ss_due(const mdj_syncsum_t *m, int64_t now_us) {
  return now_us - m->since_us >= MDJ_SS_US;
}

/* ---- the line, from the seconds on (who the master is stands before it) ---- */
static inline void mdj_ss_say(const mdj_syncsum_t *m, const mdj_beatclk_t *c, int64_t now_us, int32_t match_q16,
                              char *o, size_t cap) {
  int judged = m->late_least <= m->late_most;
  int beats = 0;
  double length = mdj_ss_length(m, &beats);
  double rms = m->passes ? (double)mdj_kl__isqrt64((uint64_t)(m->err_sq / m->passes)) / 1e3 : 0;
  int n = snprintf(
      o, cap,
      "%d s: %u packets, %u beat(s) missed; against our clock of its beat %u over 0.5 ms early, %u within 0.5, %u to 1, %u to 2, %u to 5, %u later (%+.1f..%+.1f ms); ",
      (int)((now_us - m->since_us + 500000) / 1000000), m->packets, m->missed, m->late[MDJ_SS_EARLY],
      m->late[MDJ_SS_ON], m->late[MDJ_SS_TO1], m->late[MDJ_SS_TO2], m->late[MDJ_SS_TO5], m->late[MDJ_SS_LATER],
      judged ? m->late_least / 1e3 : 0.0, judged ? m->late_most / 1e3 : 0.0);
  if (n < 0 || (size_t)n >= cap)
    return;
  snprintf(
      o + n, cap - (size_t)n,
      "its beats %+.3f %% off the stated length (over %d); the clock moved %u, jumped %u, the master %s (%u); our beat against the clock %+.1f..%+.1f ms, rms %.2f; the correction %+.2f..%+.2f %%, the match %+.2f %%",
      length, beats, m->moves, m->jumps, mdj_bc_is_rough(c) ? "rough" : "punctual", c->rough,
      m->passes ? m->err_least / 1e3 : 0.0, m->passes ? m->err_most / 1e3 : 0.0, rms,
      m->passes ? m->corr_least / 655.36 : 0.0, m->passes ? m->corr_most / 655.36 : 0.0, (match_q16 - 65536) / 655.36);
}
#endif
