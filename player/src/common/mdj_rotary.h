/* mdj_rotary.h — the BROWSE knob's counts, the false ones dropped.
 *
 * The driver gives the knob's turn as a count, and every read of /dev/keyb clears it (mdj_input.h's rotary). On the
 * MDJ-900 a fast turn to the right (negative counts) brings short bursts the other way as well: +3 to +6 in all, over 1
 * to 4 reads 16 to 80 us apart, 0.016 to 20.4 ms after a true count. Turned left, one stray -1 came 3.3 ms after a +1.
 * That was measured on the unit, at some 60,700 reads a second. In reads 2.5 to 90 ms apart, the main loop's, these
 * counts moved the list back up.
 *
 * The rule: a count against the direction last accepted is dropped when its read began less than MDJ_ROT_HOLD_US after
 * that count was read. A read begins where the one before it ended (t_us - dt_us). A burst comes at most 20.4 ms after
 * its true count, so it is always in such a read, however long a pass of the main loop takes. A hand takes well over
 * 100 ms to turn the knob round, so what it turns back comes in a later read. The 50 ms are two and a half times the
 * longest gap seen, and half of what a hand needs.
 *
 * A count the way the knob is going is always taken, and so is any count after a pause: slow single clicks are exact,
 * either way. A read that holds a true count and its burst counts the way of their sum. Right after an accepted count
 * it can be dropped whole, the true count with it. Then a fast turn moves the list a little less, but never back.
 * tests/rotary_test.c; FINDINGS Addendum 75 */
#ifndef MDJ_ROTARY_H
#define MDJ_ROTARY_H
#include <stdint.h>
#ifndef MDJ_ROT_HOLD_US
/* (tests/rotary_test.c builds it with 0, no hold, to show what the knob does without it) */
#define MDJ_ROT_HOLD_US 50000
#endif
/* zeroed: nothing accepted yet; dropped counts, in drops reads */
typedef struct {
  int dir;
  int64_t t_acc;
  uint32_t dropped, drops;
} mdj_rot_t;

/* one read: delta (this read's count), t_us (when it was read) and dt_us (since the read before it); the count to act
 * on */
static inline int mdj_rot_filter(mdj_rot_t *f, int delta, int64_t t_us, int64_t dt_us) {
  if (!delta)
    return 0;
  int dir = delta > 0 ? 1 : -1;
  if (f->dir && dir != f->dir && t_us - dt_us - f->t_acc < MDJ_ROT_HOLD_US) {
    f->dropped += (uint32_t)(delta > 0 ? delta : -delta);
    f->drops++;
    return 0;
  }
  f->dir = dir;
  f->t_acc = t_us;
  return delta;
}
#endif
