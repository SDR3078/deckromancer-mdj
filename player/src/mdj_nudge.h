/* mdj_nudge.h — the jog's nudge as the CDJ-2000NXS2's own firmware does it (test player 6b; DECISIONS Q154-Q156, Q170, Q171, and Q174 since
 * test player 6c; FINDINGS Addendum 79 here, §1 and §6, and Addendum 80 §2; the measurement in the main tree's Addendum 68 with its recheck, §5, work/cdj_nudge/REPORT.md, RECHECK.md
 * and its model, cdjmodel.py). Pioneer's firmware (v1.87, in the emulator) does this every 2.95 ms pass, from the jog's pulse period P
 * (in 2 us units: P = 55556 / degrees a second) and its counter (3240 counts a turn):
 *   - the bend applies only while the counter's change over the decoder's last sample, a fixed block of 60 ms, is at least 42 counts
 *     (4.67 degrees; the recheck's trace: the change is taken every 60.0 ms, a median 60.1 ms of counts each);
 *   - the platter's speed in whole percent of 33 1/3 rpm, pct = (277780 / P + 5) / 10, in integer arithmetic; up to 50 the bend is
 *     exactly 0, above it 12 x (pct - 50) hundredths of a percent: steps of 0.12 % (0.06 % for each degree a second above 100 is the line
 *     through them), added to the tempo going forwards and taken off it going backwards — a fixed share of nominal speed at any tempo —
 *     the pitch clamped to the tempo +-42.00 % and to +-100 % overall;
 *   - no smoothing, no creep, no other path; nothing on a paused deck.
 * Here, from the MDJ-900's counts (3840 a turn; the driver adds a count to its sum only about every 6 ms, wheel_getacc_scratch, so most
 * 1 ms reads carry none), on the reads' own clock (the times the reads give, added up):
 *   speed   the rim's degrees a second over the last MDJ_NUDGE_W_US of counts — the CDJ's P is a pulse's own period; these counts come
 *           6 ms apart. Each read that carried a count is kept with its time, the count spread over the time since the read before that
 *           carried one — the driver's sample period, or however long the reads were away (the main loop's frame pass, a stall: what they
 *           find was turned meanwhile) — unless reads found no count for MDJ_NUDGE_LATE_US after it: then the platter stood, and the count
 *           starts a movement, spread over the time since the read before it, at least MDJ_NUDGE_FIRST_US (the driver's period). The
 *           window ends at the last count — or, once no count has come for MDJ_NUDGE_LATE_US (the driver's 6 ms and the reads' jitter),
 *           MDJ_NUDGE_LATE_US before now: so a steady turn reads the same between two counts as at one (no sawtooth), and when the counts
 *           stop the speed falls to 0 within MDJ_NUDGE_LATE_US + MDJ_NUDGE_W_US = 28 ms of the last one, with no tail (the CDJ: a step to
 *           0, a median 24 ms and 0-60 ms after a stop)
 *   check   the counts read in each fixed block of MDJ_NUDGE_BLOCK_US of that clock, summed with their sign (the counter's change); the
 *           bend applies only while the last whole block's change, either way, comes to the gate in the CDJ's counts (42 of 3240 a
 *           turn, which is 49.8 of 3840: 50). So a push engages at the end of the first block that held enough of it, as the
 *           CDJ's does (17-89 ms after its first count, a median 51 ms: the main tree's Addendum 68 §2), and a tremble never bends
 *   bend    the speed as the CDJ's P (rounded, as its panel gives it), its pct with the firmware's own rounding, 0.12 % for each whole
 *           percent above 50, at most MDJ_NUDGE_CLAMP_X100 (42 %), with the turn's sign: in Q16 of NOMINAL speed.
 *           mdj_deck.h adds it to the tempo (mdj_nudge_rel_q16: +-100 % overall), as the CDJ does
 * Not reproduced: the firmware keeps a bend it has set while a block's change is under the gate but not 0 (a slow turn right after a fast
 * one), until a block without any change; here the bend is 0 under the gate, as in cdjmodel.py — on Sander's 44 recorded pushes the two
 * give the same shift to the microsecond (FINDINGS Addendum 79 §6).
 * One level, exactly the CDJ (DECISIONS Q174, after the blind comparison of test player 6b's three, Q170; test player 6c, FINDINGS
 * Addendum 80 §2): 0.12 % a percent of platter speed above 50 % (100 degrees a second), the check 42 CDJ counts a block, at most 42 %.
 * Levels B and C and the file in /tmp that switched among them are gone.
 * Everything here is integer (the speed's window capped at a count a microsecond, 93,750 degrees a second at 3840 a turn, so that its 64-bit
 * products cannot overflow whatever a read carries: the reader's waiting sum reaches 2^30), allocates nothing and makes no system call: the
 * deck calls it under the deck lock from the 1 ms reader and the audio thread (SAFETY D5). Test player 6c's backspin keeps a second one as
 * the platter's speed meter (mdj_deck.h, plat), with mdj_nudge_pct. tests/nudge_test.c. */
#ifndef MDJ_NUDGE_H
#define MDJ_NUDGE_H
#include <stdint.h>
#include <string.h>

#define MDJ_NUDGE_HIST 64                 /* reads that carried a count, kept (a power of two): more than the speed's window holds at 1 kHz */
#define MDJ_NUDGE_W_US 20000              /* the speed's window: the counts of about the last 20 ms */
#define MDJ_NUDGE_LATE_US 8000            /* a count this late is still the platter's sample, not a stop: the driver's ~6 ms and the reads' jitter; reads
                                           * without a count for this long after one: the platter stood */
#define MDJ_NUDGE_BLOCK_US 60000          /* the movement check's fixed block: the CDJ decoder's sample, 60 ms */
#define MDJ_NUDGE_IDLE_US 60000           /* no count for this long: the speed's history let go (an idle deck's render does not look at it) */
#define MDJ_NUDGE_FIRST_US 6000           /* the first count of a movement: what the platter turned over the driver's period before it, at least */
#define MDJ_NUDGE_CDJ_CPT 3240            /* the CDJ's counts a turn: the movement check's unit */
#define MDJ_NUDGE_CLAMP_X100 4200         /* the bend at most 42.00 % of nominal speed: the CDJ's clamp of the pitch to the tempo +-42 % */
/* the CDJ's rule: the platter's percentage (of 33 1/3 rpm) up to which the bend is 0, the bend in 1/100 % for each whole percent above it,
 * the movement check in the CDJ's counts (3240 a turn) a block */
#define MDJ_NUDGE_ZERO_PCT 50
#define MDJ_NUDGE_STEP_X100 12
#define MDJ_NUDGE_GATE_CDJ 42

typedef struct {
  int64_t now;                            /* the nudge's clock, us: the reads' own times added up (mdj_nudge_read) */
  int64_t t[MDJ_NUDGE_HIST], s[MDJ_NUDGE_HIST];   /* each read that carried a count: when (t), and from when its count ran (s) */
  int64_t q[MDJ_NUDGE_HIST];              /* ... its count a microsecond over that span, Q20 (the one division a count: the ARM926 divides in software) */
  int32_t c[MDJ_NUDGE_HIST];              /* ... its count, signed (JOG_DIR= applied) */
  uint32_t head, n;                       /* the newest is [(head - 1) & mask], n of them kept */
  /* the movement check: the block that ends at blk_end on the clock above (a multiple of MDJ_NUDGE_BLOCK_US), its counts so far, signed, and the
   * change over the whole block before it, either way (int32 counts from reads at least a microsecond apart: under 2^47) */
  int64_t blk_end, blk_net, blk_last;
  /* the last bend worked out, and what it depends on but the movement check: no new count, the same window's end and counts a turn
   * give the same speed, so the reads between two counts (five in six at 1 kHz) cost a check and no division */
  int64_t k_end; uint32_t k_head, k_cpt; int32_t k_bend; uint8_t k_ok;
} mdj_nudge_t;

/* the speed's history let go: the next count starts a movement; the clock and the movement check's blocks run on (an idle deck) */
static inline void mdj_nudge_forget(mdj_nudge_t *g) { g->n = 0; g->k_ok = 0; }
/* ... and the blocks' counts too (a grab in VINYL mode: the hand's counts are the scratch's, and the nudge starts afresh after it, as a push
 * from still); the clock and the blocks' places on it stay */
static inline void mdj_nudge_reset(mdj_nudge_t *g) { mdj_nudge_forget(g); g->blk_net = 0; g->blk_last = 0; }
/* the blocks up to time `at` of the clock: a block ended meanwhile is the last whole one (its change), or, if more than one ended, the last
 * of them held no read and changed nothing */
static inline void mdj_nudge_block(mdj_nudge_t *g, int64_t at) {
  if (at < g->blk_end) return;
  int64_t next = g->blk_end + MDJ_NUDGE_BLOCK_US;
  if (at < next) { g->blk_last = g->blk_net < 0 ? -g->blk_net : g->blk_net; g->blk_end = next; }
  else { g->blk_last = 0; g->blk_end = (at / MDJ_NUDGE_BLOCK_US + 1) * MDJ_NUDGE_BLOCK_US; }
  g->blk_net = 0; }
/* the change over the last whole block at time `at` (>= the last read), as mdj_nudge_block would leave it, without changing anything */
static inline int64_t mdj_nudge_change(const mdj_nudge_t *g, int64_t at) {
  if (at < g->blk_end) return g->blk_last;
  if (at < g->blk_end + MDJ_NUDGE_BLOCK_US) return g->blk_net < 0 ? -g->blk_net : g->blk_net;
  return 0; }
/* one read: dt us since the read before (the reader's own time: any cadence), the count it carried (0: none). Kept for the window and
 * the check; the oldest goes when all MDJ_NUDGE_HIST are taken (at 1 kHz, 64 ms of reads that all carried a count) */
__attribute__((noinline, unused)) static void mdj_nudge_read(mdj_nudge_t *g, int32_t count, int64_t dt) {   /* (one copy: the nudge's and, since test
                                                                                * player 6c, the platter's meter's, mdj_deck.h) */
  int64_t prev = g->now; g->now += dt > 0 ? dt : 0;
  mdj_nudge_block(g, g->now);
  if (!count) return;
  g->blk_net += count;
  uint32_t i = g->head & (MDJ_NUDGE_HIST - 1), p = (g->head - 1) & (MDJ_NUDGE_HIST - 1);
  int64_t from = g->n && prev - g->t[p] < MDJ_NUDGE_LATE_US ? g->t[p] : g->now - (g->now - prev > MDJ_NUDGE_FIRST_US ? g->now - prev : MDJ_NUDGE_FIRST_US);
  if (from >= g->now) from = g->now - 1;  /* (two counts at one time: a microsecond's span) */
  g->t[i] = g->now; g->s[i] = from; g->c[i] = count; g->q[i] = (int64_t)count * 1048576 / (g->now - from); g->head++; if (g->n < MDJ_NUDGE_HIST) g->n++; }
/* no count read for longer than MDJ_NUDGE_IDLE_US: the speed's history let go (the next count starts a movement), so that an idle deck's
 * render does not look at it; the blocks run on, as the CDJ's decoder does */
static inline void mdj_nudge_expire(mdj_nudge_t *g, int64_t at) {
  if (g->n && at - g->t[(g->head - 1) & (MDJ_NUDGE_HIST - 1)] > MDJ_NUDGE_IDLE_US) mdj_nudge_forget(g); }
/* the speed's window ends at the last count's time, or MDJ_NUDGE_LATE_US before `at` if that is later */
static inline int64_t mdj_nudge_end(const mdj_nudge_t *g, int64_t at) { int64_t last = g->t[(g->head - 1) & (MDJ_NUDGE_HIST - 1)]; return at - MDJ_NUDGE_LATE_US > last ? at - MDJ_NUDGE_LATE_US : last; }
/* the rim's speed at time `at` (>= the last read), thousandths of a degree a second, signed, for cpt counts a turn: the counts over the
 * window [end - W, end], each count spread evenly over its span — at most a count a microsecond on average (MDJ_NUDGE_W_US of them: far
 * past the 42 % clamp), so that the products below stay under 2^59 whatever a read carried (each term is at most its count, < 2^51) */
__attribute__((noinline, unused)) static int64_t mdj_nudge_speed_mdps(const mdj_nudge_t *g, int64_t at, uint32_t cpt) {
  if (!g->n || !cpt) return 0;
  int64_t end = mdj_nudge_end(g, at), beg = end - MDJ_NUDGE_W_US, mc = 0;
  for (uint32_t k = 0; k < g->n; k++) { uint32_t i = (g->head - 1 - k) & (MDJ_NUDGE_HIST - 1);
    if (g->t[i] <= beg) break;           /* (older ones end before the window: the times only grow) */
    int64_t a = g->s[i] > beg ? g->s[i] : beg, b = g->t[i] < end ? g->t[i] : end;
    if (b > a) mc += g->q[i] * (b - a); }   /* (counts, Q20) */
  if (mc > (int64_t)MDJ_NUDGE_W_US << 20) mc = (int64_t)MDJ_NUDGE_W_US << 20; else if (mc < -((int64_t)MDJ_NUDGE_W_US << 20)) mc = -((int64_t)MDJ_NUDGE_W_US << 20);
  return mc * 360000 / ((int64_t)MDJ_NUDGE_W_US * cpt) * 1000000 / 1048576; }   /* (degrees a second x 1000: counts x 1e6 / W x 360 / cpt) */
/* the CDJ's platter speed in whole percent of 33 1/3 rpm for a rim speed (thousandths of a degree a second, either sign): its P from the
 * speed, rounded as its panel gives it, then pct = (277780 / P + 5) / 10, the firmware's rounding (about half the degrees a second); 0 for none */
static inline int32_t mdj_nudge_pct(int64_t w) {
  int64_t a64 = w < 0 ? -w : w; if (!a64) return 0;
  uint32_t a = a64 > 0x7fffffff ? 0x7fffffffu : (uint32_t)a64, P = (55556000u + a / 2) / a; if (P < 1) P = 1;   /* (in 32 bits: the speed meter's at most 93,750,000 at
                                                                                * 3840 a turn, and 55556000 + a / 2 < 2^32 whatever a is) */
  return (int32_t)((277780u / P + 5) / 10); }
/* the CDJ's bend for a rim speed (thousandths of a degree a second, signed): its whole percent (mdj_nudge_pct), 0.12 % for each above 50, at
 * most 42 %; hundredths of a percent of nominal speed, with the turn's sign */
static inline int32_t mdj_nudge_cdj_x100(int64_t w) {
  int64_t pct = mdj_nudge_pct(w);
  if (pct <= MDJ_NUDGE_ZERO_PCT) return 0;
  int64_t b = (int64_t)MDJ_NUDGE_STEP_X100 * (pct - MDJ_NUDGE_ZERO_PCT); if (b > MDJ_NUDGE_CLAMP_X100) b = MDJ_NUDGE_CLAMP_X100;
  return (int32_t)(w < 0 ? -b : b); }
/* the bend at time `at`, Q16 of NOMINAL speed (65536 = 100 %), signed as the turn: 0 unless the last whole block's change came to the check */
static inline int32_t mdj_nudge_bend_q16(mdj_nudge_t *g, int64_t at, uint32_t cpt) {
  if (!g->n || mdj_nudge_change(g, at) * MDJ_NUDGE_CDJ_CPT < (int64_t)MDJ_NUDGE_GATE_CDJ * cpt) return 0;
  int64_t end = mdj_nudge_end(g, at);
  if (g->k_ok && g->k_head == g->head && g->k_end == end && g->k_cpt == cpt) return g->k_bend;   /* (the speed as before) */
  int32_t b = mdj_nudge_cdj_x100(mdj_nudge_speed_mdps(g, at, cpt));
  int32_t q = (int32_t)(((int64_t)b * 65536 + (b < 0 ? -5000 : 5000)) / 10000);   /* (1/100 % to Q16, rounded) */
  g->k_ok = 1; g->k_head = g->head; g->k_end = end; g->k_cpt = cpt; g->k_bend = q;
  return q; }
/* the CDJ adds its bend to the tempo (a fixed share of nominal speed whatever the fader says) and clamps the sum to +-100 %: as the term of
 * the rate's multiplier at the tempo `pitch` (Q16, 65536 = 0 %) the deck plays it as, (pitch + bend, at least 0 and at most 2x) / pitch - 1.
 * Under a tempo of 1/64 (WIDE, below -98.4 %: the clock's own floor, mdj_deck.h's 1024) the deck all but stands: 0 */
static inline int32_t mdj_nudge_rel_q16(int32_t bend, int32_t pitch) {
  if (!bend || pitch < 1024) return 0;
  int64_t s = (int64_t)pitch + bend; if (s < 0) s = 0; if (s > 131072) s = 131072;
  if (pitch == 65536) return (int32_t)(s - 65536);   /* (at 0 % the bend as it is) */
  return (int32_t)(((s - pitch) * 65536) / pitch); }   /* (|s - pitch| <= 2x: at most 2^23, whatever the bend) */

#endif
