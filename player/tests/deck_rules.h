/* deck_rules.h — what holds of the deck at any moment, whatever was pressed before: what a deck that plays may be in,
 * and what one that has stopped may still hold. tests/deckplay_test.c asks after every key and every block of sound.
 *
 * To be included after dj/mdj_deck.h. FINDINGS Addendum 108 §8 */
#ifndef DECK_RULES_H
#define DECK_RULES_H

/* when the deck is asked: right after a key, or after a block of sound. That sees to what a key has left to it. (A deck
 * that has stopped in the middle of a block has still what the next one takes away) */
enum deck_when_e { AFTER_A_KEY, STOPPED_IN_A_BLOCK, AFTER_A_BLOCK };

/* the first rule that this deck breaks, in words, or 0 */
static const char *deck_breaks(const mdj_deck_t *d, enum deck_when_e when) {
#define HOLDS(rule, is) \
  if (!(is))            \
  return rule

  const int stands = !d->clk.playing, rendered = when == AFTER_A_BLOCK, stood = rendered && stands;
  /* a deck that has stopped (mdj_deck_stop) */
  HOLDS("a deck that stands keeps no ramp", !stands || !d->ramp_dir);
  HOLDS("the platter spins on only on a deck that plays", !stands || !d->coast);
  HOLDS("only a deck that plays is silent until it is aimed", !stands || !mdj_quiet_aims(d));
  HOLDS("a deck that stands is paused, or on a cue point, or neither: not both", !(d->stut && d->stut_cue));
  HOLDS("a slip ends with the deck, but SLIP PAUSE and one that waits with PLAY",
        !stands || !d->slipping || d->slip_paused || mdj_deck_waits(d));
  /* ... and the block after that */
  HOLDS("no jump waits on a deck that stands", !stood || d->jump.what == MDJ_JUMP_NONE);
  HOLDS("a deck that stands is not nudged", !stood || !d->nudge_q16);
  /* one that plays */
  HOLDS("a deck that plays is neither paused nor on a cue point, unless PAUSE brakes",
        !rendered || stands || d->ramp_dir < 0 || !(d->stut || d->stut_cue));
  HOLDS("a deck that plays waits for no start", !rendered || stands || !d->quiet || mdj_quiet_aims(d));
  /* its place, and those that it keeps. (The last frames of a block can go past the end, or a dip in which the clock
   * runs on; the next block sees to that) */
  const uint32_t end = (uint32_t)(mdj_clock_end(&d->clk) >> 32);
  const int64_t behind = d->clk.pos - mdj_clock_end(&d->clk);
  HOLDS("the deck is not before its track", (int32_t)mdj_clock_frame(&d->clk) >= 1);
  HOLDS("the deck is not behind its track's end", behind <= (int64_t)(d->rate / 10) << 32);
  HOLDS("... and never stands there", !stands || d->scan || mdj_deck_held(d) || d->pj || behind <= 0);
  HOLDS("the CUE point is in the track", d->cue <= end);
  HOLDS("a loop is in the track",
        (d->loop_in == MDJ_NOCUE || d->loop_in <= end) && (d->loop_out == MDJ_NOCUE || d->loop_out <= end));
  HOLDS("a loop is shorter than its size only where the track's end cuts it, or leaves no room for one",
        !d->loop_cut || d->loop_out == MDJ_NOCUE || d->loop_out == end || d->loop_out == d->loop_in);
  /* PLAY's and PAUSE's ramp, the hand's brake */
  HOLDS("a ramp goes from a stand to the tempo", d->ramp_q16 >= 0 && d->ramp_q16 <= 65536);
  HOLDS("the hand's brake needs a hand", !d->tb || d->touched);
  HOLDS("a deck that a hand has taken back from the track's end is still in that hand",
        !d->from_end || mdj_deck_held(d));
  /* SLIP */
  HOLDS("SLIP PAUSE is a slip", !d->slip_paused || d->slipping);
  HOLDS("a slip needs SLIP", !d->slipping || d->slip);
  HOLDS("a hot cue is held in SLIP alone", !d->slip_pad || d->slip);
  HOLDS("a slip lasts as long as something holds it", !rendered || !d->slipping || mdj_slip_held(d));
  /* the loop */
  HOLDS("a loop that runs has two ends", !d->loop_active || (d->loop_in != MDJ_NOCUE && d->loop_out != MDJ_NOCUE));
  HOLDS("an end of a loop is in his hand only while the loop plays", !rendered || !d->adjusts || mdj_adjusts(d));
  HOLDS("... and the hand has no part in the music then", !rendered || !d->adjusts || !(d->touched || d->nudge_q16));
  HOLDS("LOOP IN moves the loop's start by 0.4 s at most",
        d->adjusts != MDJ_ADJUST_IN || (d->loop_in + (uint64_t)d->rate * 2 / 5 >= d->adjust_from &&
                                        d->loop_in <= d->adjust_from + (uint64_t)d->rate * 2 / 5));
  /* REV */
  HOLDS("a deck plays the way that REV's key says, but for a turn that waits",
        !rendered || d->reverse == d->rev_asked || d->jump.what != MDJ_JUMP_NONE);
  HOLDS("REV in SLIP is over where its beats are, unless a hand or SEARCH moves the music there",
        !rendered || !d->reverse || !d->rev_asked || !d->slipping || d->rev_end == MDJ_NOWHERE || mdj_deck_held(d) ||
            d->scan || d->slip_pos - mdj_stretch_held_lag(d) < d->rev_end);
  /* the jump that waits */
  HOLDS("the render knows of a jump that waits", d->jump.what == MDJ_JUMP_NONE || d->jump.busy);
  HOLDS("a sound that is down comes up again", !d->jump.down || d->jump.busy);
#undef HOLDS
  return 0;
}
#endif
