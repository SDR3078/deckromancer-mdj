/* mdj_nudge.h — the jog's nudge as the CDJ-2000NXS2's own firmware does it: the tempo bends by how fast the rim turns.
 *
 * What the CDJ does, measured on its firmware 1.87 in the emulator (DECISIONS Q174):
 *   - The bend is a share of the nominal speed, whatever the fader says: 0.12 % for each whole percent of platter speed
 *     above 50, and 42 % at most. (100 % is 33 1/3 rpm, so 50 % is 100 degrees a second.) Up to 50 there is none.
 *   - It bends only when the platter has really moved: by 42 of its 3240 counts a turn, 4.67 degrees, in the last whole
 *     block of 60 ms. So a tremble never bends, and a push takes hold at the end of the first block that has enough: 17
 *     to 89 ms after its first count, in the middle 51.
 *   - Nothing is smoothed and nothing creeps: when the rim stops the bend is over, within 60 ms, in the middle
 *     after 24. A paused deck has no nudge.
 *
 * What is made of the MDJ-900's counts, 3840 a turn, here. Its driver brings new ones only about every 6 ms, so most of
 * the reads, one a millisecond, have none. The clock is the reads' own: the times that they give, added up.
 *   speed   the counts of the last 20 ms. Those of a read are spread over the time since the last one that had any, for
 *           the platter turned all that while. When none has come for 8 ms the platter stands: the speed falls to 0
 *           within 28 ms of the last count. Until then a steady turn has the same speed between two counts as at one
 *   check   the counts of each block of 60 ms, added up with their signs: 50 of ours are the CDJ's 42
 *   bend    the CDJ's own sums and its rounding (mdj_nudge_cdj_x100). The deck adds the bend to its tempo
 *           (mdj_nudge_rel_q16)
 * One thing is not done here: the CDJ keeps a bend while a block has some counts, but fewer than 42, as in a slow turn
 * right after a fast one. For 44 recorded pushes it made no difference (FINDINGS Addendum 79 §6).
 *
 * The deck has a second one of these as the platter's speed meter, for the backspin (plat in mdj_deck_state.h).
 * The 1 ms reader and the audio thread run it under the deck's lock: whole numbers, no allocation, no system call
 * (SAFETY D5). The sums stay in 64 bits whatever a read brings, for the speed counts as one count a microsecond at
 * most. tests/nudge_test.c */
#ifndef MDJ_NUDGE_H
#define MDJ_NUDGE_H
#include <stdint.h>
#include <string.h>

/* so many reads with counts are kept (a power of two), more than the 20 ms can hold */
#define MDJ_NUDGE_HIST       64
#define MDJ_NUDGE_W_US       20000 /* the speed is that of the last 20 ms */
/* no count for so long: the platter stands. It is the driver's 6 ms and what the reads can be late */
#define MDJ_NUDGE_LATE_US    8000
#define MDJ_NUDGE_BLOCK_US   60000 /* the block of the movement check, as long as the CDJ's */
/* no count for so long: those that are kept are forgotten, and an idle deck has nothing to work out */
#define MDJ_NUDGE_IDLE_US    60000
/* the first count of a movement is spread over the driver's period, at least */
#define MDJ_NUDGE_FIRST_US   6000
#define MDJ_NUDGE_CDJ_CPT    3240 /* the CDJ's counts a turn: the check's 42 are of these */
/* the most that the CDJ bends: 42.00 % */
#define MDJ_NUDGE_CLAMP_X100 4200
/* the CDJ's numbers: no bend up to so many percent of 33 1/3 rpm; for each whole percent above it so many hundredths of
 * a percent; and so many counts in a block, or no bend */
#define MDJ_NUDGE_ZERO_PCT   50
#define MDJ_NUDGE_STEP_X100  12
#define MDJ_NUDGE_GATE_CDJ   42

typedef struct {
  int64_t now; /* the clock, in us: the reads' own times added up */
  /* each read that had counts: when it was, and from when on its counts ran */
  int64_t t[MDJ_NUDGE_HIST], s[MDJ_NUDGE_HIST];
  /* ... its counts a microsecond over that time, Q20. (The one division of a read: the unit's core has none) */
  int64_t q[MDJ_NUDGE_HIST];
  int32_t c[MDJ_NUDGE_HIST]; /* ... its counts, below 0 backwards (JOG_DIR= is in it) */
  uint32_t head, n;          /* the newest is [(head - 1) & mask], n of them kept */
  /* the movement check: when the block ends (a multiple of MDJ_NUDGE_BLOCK_US), its counts so far with their signs, and
   * how much the whole block before it moved, either way */
  int64_t blk_end, blk_net, blk_last;
  /* the last bend, and what it came from. With no new count, and the window's end where it was, the speed is the same:
   * so the reads between two counts, five in six, need no division */
  int64_t k_end;
  uint32_t k_head, k_cpt;
  int32_t k_bend;
  uint8_t k_ok;
} mdj_nudge_t;

/* the counts that are kept are forgotten: the next one begins a movement. The clock and the check's blocks go on */
static inline void mdj_nudge_forget(mdj_nudge_t *g) {
  g->n = 0;
  g->k_ok = 0;
}

/* ... and the block's counts too: after a grab in VINYL mode, whose counts were the scratch's, the nudge begins as from
 * a platter at rest */
static inline void mdj_nudge_reset(mdj_nudge_t *g) {
  mdj_nudge_forget(g);
  g->blk_net = 0;
  g->blk_last = 0;
}

/* ends the block when it is over at time `at`. If more than one has ended, the last of them had no read, and nothing
 * moved in it */
static inline void mdj_nudge_block(mdj_nudge_t *g, int64_t at) {
  if (at < g->blk_end)
    return;
  int64_t next = g->blk_end + MDJ_NUDGE_BLOCK_US;
  if (at < next) {
    g->blk_last = g->blk_net < 0 ? -g->blk_net : g->blk_net;
    g->blk_end = next;
  } else {
    g->blk_last = 0;
    g->blk_end = (at / MDJ_NUDGE_BLOCK_US + 1) * MDJ_NUDGE_BLOCK_US;
  }
  g->blk_net = 0;
}

/* how much the last whole block moved, at time `at` (the last read or later). Changes nothing */
static inline int64_t mdj_nudge_change(const mdj_nudge_t *g, int64_t at) {
  if (at < g->blk_end)
    return g->blk_last;
  if (at < g->blk_end + MDJ_NUDGE_BLOCK_US)
    return g->blk_net < 0 ? -g->blk_net : g->blk_net;
  return 0;
}

/* a read: dt us since the one before, whatever the reader's pace, and the counts that it brought (0: none). When all
 * places are taken the oldest goes. (One copy in the image, for the nudge and for the speed meter) */
__attribute__((noinline, unused)) static void mdj_nudge_read(mdj_nudge_t *g, int32_t count, int64_t dt) {
  int64_t prev = g->now;
  g->now += dt > 0 ? dt : 0;
  mdj_nudge_block(g, g->now);
  if (!count)
    return;
  g->blk_net += count;
  uint32_t i = g->head & (MDJ_NUDGE_HIST - 1), p = (g->head - 1) & (MDJ_NUDGE_HIST - 1);
  int64_t from = g->n && prev - g->t[p] < MDJ_NUDGE_LATE_US
                     ? g->t[p]
                     : g->now - (g->now - prev > MDJ_NUDGE_FIRST_US ? g->now - prev : MDJ_NUDGE_FIRST_US);
  /* (two at one time: a microsecond apart) */
  if (from >= g->now)
    from = g->now - 1;
  g->t[i] = g->now;
  g->s[i] = from;
  g->c[i] = count;
  g->q[i] = (int64_t)count * 1048576 / (g->now - from);
  g->head++;
  if (g->n < MDJ_NUDGE_HIST)
    g->n++;
}

/* forgets the counts of a platter that has stood for MDJ_NUDGE_IDLE_US. The check's blocks go on, as they do in the
 * CDJ */
static inline void mdj_nudge_expire(mdj_nudge_t *g, int64_t at) {
  if (g->n && at - g->t[(g->head - 1) & (MDJ_NUDGE_HIST - 1)] > MDJ_NUDGE_IDLE_US)
    mdj_nudge_forget(g);
}

/* where the speed's 20 ms end: at the last count, or MDJ_NUDGE_LATE_US before `at` where that is later */
static inline int64_t mdj_nudge_end(const mdj_nudge_t *g, int64_t at) {
  int64_t last = g->t[(g->head - 1) & (MDJ_NUDGE_HIST - 1)];
  return at - MDJ_NUDGE_LATE_US > last ? at - MDJ_NUDGE_LATE_US : last;
}

/* the rim's speed at time `at` (the last read or later), in thousandths of a degree a second, below 0 backwards; cpt:
 * the counts a turn. It takes the counts of the 20 ms, each read's spread evenly over its time, and one a microsecond
 * at most. That is far beyond a bend of 42 %, and keeps the products below 2^59 */
__attribute__((noinline, unused)) static int64_t mdj_nudge_speed_mdps(const mdj_nudge_t *g, int64_t at, uint32_t cpt) {
  if (!g->n || !cpt)
    return 0;
  int64_t end = mdj_nudge_end(g, at), beg = end - MDJ_NUDGE_W_US, mc = 0;
  for (uint32_t k = 0; k < g->n; k++) {
    uint32_t i = (g->head - 1 - k) & (MDJ_NUDGE_HIST - 1);
    /* (the older ones all end before it) */
    if (g->t[i] <= beg)
      break;
    int64_t a = g->s[i] > beg ? g->s[i] : beg, b = g->t[i] < end ? g->t[i] : end;
    /* (counts, Q20) */
    if (b > a)
      mc += g->q[i] * (b - a);
  }
  if (mc > (int64_t)MDJ_NUDGE_W_US << 20)
    mc = (int64_t)MDJ_NUDGE_W_US << 20;
  else if (mc < -((int64_t)MDJ_NUDGE_W_US << 20))
    mc = -((int64_t)MDJ_NUDGE_W_US << 20);
  /* (counts by time, times 360 degrees by the counts a turn) */
  return mc * 360000 / ((int64_t)MDJ_NUDGE_W_US * cpt) * 1000000 / 1048576;
}

/* the platter's speed in whole percent of 33 1/3 rpm, as the CDJ has it, from the rim's in thousandths of a degree a
 * second, either way. The CDJ measures the time P between two pulses of its jog, in steps of 2 us: 55556 by the degrees
 * a second, rounded. Its firmware takes (277780 / P + 5) / 10, in whole numbers. 0: it stands */
static inline int32_t mdj_nudge_pct(int64_t w) {
  int64_t a64 = w < 0 ? -w : w;
  if (!a64)
    return 0;
  /* (in 32 bits: 55556000 + a / 2 stays below 2^32 whatever a is) */
  uint32_t a = a64 > 0x7fffffff ? 0x7fffffffu : (uint32_t)a64, P = (55556000u + a / 2) / a;
  if (P < 1)
    P = 1;
  return (int32_t)((277780u / P + 5) / 10);
}

/* the CDJ's bend for that speed: 0.12 % for each whole percent above 50, 42 % at most. In hundredths of a percent of
 * the nominal speed, below 0 backwards */
static inline int32_t mdj_nudge_cdj_x100(int64_t w) {
  int64_t pct = mdj_nudge_pct(w);
  if (pct <= MDJ_NUDGE_ZERO_PCT)
    return 0;
  int64_t b = (int64_t)MDJ_NUDGE_STEP_X100 * (pct - MDJ_NUDGE_ZERO_PCT);
  if (b > MDJ_NUDGE_CLAMP_X100)
    b = MDJ_NUDGE_CLAMP_X100;
  return (int32_t)(w < 0 ? -b : b);
}

/* the bend at time `at`, in Q16 of the NOMINAL speed (65536 is 100 %), below 0 backwards. 0 unless the last whole block
 * moved enough */
static inline int32_t mdj_nudge_bend_q16(mdj_nudge_t *g, int64_t at, uint32_t cpt) {
  if (!g->n || mdj_nudge_change(g, at) * MDJ_NUDGE_CDJ_CPT < (int64_t)MDJ_NUDGE_GATE_CDJ * cpt)
    return 0;
  int64_t end = mdj_nudge_end(g, at);
  /* (the same speed) */
  if (g->k_ok && g->k_head == g->head && g->k_end == end && g->k_cpt == cpt)
    return g->k_bend;
  int32_t b = mdj_nudge_cdj_x100(mdj_nudge_speed_mdps(g, at, cpt));
  int32_t q = (int32_t)(((int64_t)b * 65536 + (b < 0 ? -5000 : 5000)) / 10000); /* (rounded) */
  g->k_ok = 1;
  g->k_head = g->head;
  g->k_end = end;
  g->k_cpt = cpt;
  g->k_bend = q;
  return q;
}

/* the bend as the deck needs it, beside a tempo (`pitch`, Q16) that it is multiplied with: (pitch + bend) / pitch - 1.
 * The CDJ adds the bend to the tempo, and the sum stays between 0 and twice the nominal speed. Below 1/64 of the speed,
 * where the deck all but stands, 0 */
static inline int32_t mdj_nudge_rel_q16(int32_t bend, int32_t pitch) {
  if (!bend || pitch < 1024)
    return 0;
  int64_t s = (int64_t)pitch + bend;
  if (s < 0)
    s = 0;
  if (s > 131072)
    s = 131072;
  /* (at 0 % the bend itself) */
  if (pitch == 65536)
    return (int32_t)(s - 65536);
  return (int32_t)(((s - pitch) * 65536) / pitch); /* (at most 2^23) */
}

#endif
