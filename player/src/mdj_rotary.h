/* mdj_rotary.h — the BROWSE knob's counts, the false ones dropped (FINDINGS Addendum 75, test player 4).
 * The driver gives the knob's turn as a delta it clears on every read of /dev/keyb (mdj_input.h's rotary); the player reads it once
 * a main-loop pass, 2.5 ms to ~90 ms apart. On the MDJ-900 (unit 0x0d, test player 3's session: mdj_input_test reading ~60,700 times
 * a second) a fast turn to the right (negative counts) also gives bursts the other way: +3 to +6 in all, spread over 1-4 consecutive
 * reads 16-80 us apart (no hand moves a knob that fast), 0.016 to 20.4 ms after a true count; the first was after the third of three
 * slow clicks. Turned left, one stray -1 came 3.3 ms after a +1. Summed into the player's reads they moved the list back up. Gemini's
 * own app stays steady on fast turns.
 * The rule: a count against the direction last accepted is dropped while the read it came in began less than MDJ_ROT_HOLD_US after
 * that count was read. A read begins where the one before it ended (t_us - dt_us), and a burst comes at most ~20 ms after the true
 * count it follows, so it is always in a read that began within 20.4 ms of that count's read, whatever the pass's length; a hand takes
 * well over 100 ms to turn the knob round, so a real reversal comes in a read that begins later than that (in reads 2.5-10 ms long, as
 * the main loop's are, all of it; after a pass of up to 90 ms, from its second read on). 50 ms: two and a half times the longest gap
 * seen, half the time a hand needs to turn round. A count the way the knob is going is always taken, and so is any count after a
 * pause: slow single clicks are exact, either way. A read that sums a true count and its burst counts the sum's way: right after an
 * accepted count that is dropped whole (the true count with it), so a fast turn moves the list a little less, never back; after a
 * pause it would be taken, but a slow click's burst (20.4 ms after it in the recording) falls in a later read unless a pass runs
 * that long. tests/rotary_test.c. */
#ifndef MDJ_ROTARY_H
#define MDJ_ROTARY_H
#include <stdint.h>
#ifndef MDJ_ROT_HOLD_US
#define MDJ_ROT_HOLD_US 50000                    /* (tests/rotary_test.c builds it with 0, no hold, to show what the knob did before) */
#endif
typedef struct { int dir; int64_t t_acc; uint32_t dropped, drops; } mdj_rot_t;   /* zeroed: nothing accepted yet; dropped counts, in drops reads */
/* one read: delta (this read's count), t_us (when it was read) and dt_us (since the read before it); the count to act on */
static inline int mdj_rot_filter(mdj_rot_t*f,int delta,int64_t t_us,int64_t dt_us){
  if(!delta) return 0;
  int dir=delta>0?1:-1;
  if(f->dir&&dir!=f->dir&&t_us-dt_us-f->t_acc<MDJ_ROT_HOLD_US){ f->dropped+=(uint32_t)(delta>0?delta:-delta); f->drops++; return 0; }
  f->dir=dir; f->t_acc=t_us; return delta; }
#endif
