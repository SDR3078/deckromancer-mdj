/* mdj_deck_sync.h — what BEAT SYNC does to the deck: a start kept silent until the beat, and the skip onto it. A piece
 * of mdj_deck.h, which alone includes it. */

/* ---- BEAT SYNC times the deck (DECISIONS Q309) ----
 * Where the deck is to be, and when, the main loop works out (app_beatsync.h). The deck does its part:
 *   - the skip: a deck that plays goes on from another place, with the CDJ's soft edge;
 *   - a silence before a start that is timed, to the output frame: PLAY, or the next track by itself. The deck stands
 *     meanwhile, like a paused one;
 *   - a short silence as a hand or a key starts the deck from a stand, until the main loop has come by and aimed it. A
 *     CDJ sounds from the right place at once. Without the silence ours would first sound from the wrong one */
__attribute__((noinline, unused)) static int64_t mdj_ramp_cost(const mdj_deck_t *d);       /* below */
__attribute__((noinline, unused)) static uint32_t mdj_deck_heard_pos(const mdj_deck_t *d); /* below */

/* the deck runs by itself: it plays forwards at its tempo, or spins up to it. No hand holds the platter and it does not
 * spin on, and there is no SEARCH, no REV, no preview and no brake. Only such a deck can be on somebody's beat */
static inline int mdj_deck_by_itself(const mdj_deck_t *d) {
  return d->clk.playing && d->ramp_dir >= 0 && !mdj_deck_held(d) && !d->scan && !d->reverse && !d->cue_held;
}

/* is the loop a whole number of beats long, by the beat grid, to a fiftieth of a beat? Only through such a loop the
 * deck's beat goes on evenly */
#define MDJ_LOOP_EVEN_Q16 1311

__attribute__((noinline, unused)) static int mdj_loop_even(mdj_deck_t *d) {
  uint16_t bpm = 0;
  uint8_t beat = 0;
  const uint32_t in = mdj_grid_phase_q16(&d->grid, d->loop_in, &bpm, &beat, d->rate);
  const uint32_t out = mdj_grid_phase_q16(&d->grid, d->loop_out, &bpm, &beat, d->rate);
  const uint32_t apart = (out - in) & 0xffff; /* how much further on in its beat the end is */
  const int even = apart <= MDJ_LOOP_EVEN_Q16 || apart >= 65536 - MDJ_LOOP_EVEN_Q16;
  return even && d->loop_out - d->loop_in > mdj_beatlen_at(d, d->loop_in) / 2;
}

/* a loop runs whose length is not whole beats: in it the deck cannot be held to a beat */
static inline int mdj_loop_uneven(mdj_deck_t *d) {
  return mdj_deck_loops(d) && d->loop_out > d->loop_in && !mdj_loop_even(d);
}

/* the track comes back out of silence: it fades in, a millisecond from here. That is the second half of the CDJ's soft
 * edge */
static inline void mdj_dip_fade_in(mdj_deck_t *d) {
  d->dip_hlen = 0;
  d->dip_in = 1;
  d->dip_land = d->clk.pos;
  d->dip_gen = d->jump_gen;
}

static int32_t mdj_slip_beside(mdj_deck_t *d); /* below */

/* a slip that this start has begun sets out with the deck. PLAY's (a loop or REV was set on the paused deck) from the
 * same place: so leaving the loop or REV lands where the track, started in phase, would have been. DECISIONS Q121. The
 * deck is aimed further on than the beat, by what its spin-up costs. The shadow has none, and sets out on the beat. A
 * hot cue's shadow has a place of its own, and goes to the nearest one that stands in its beat as the cue does */
static inline void mdj_slip_sets_out(mdj_deck_t *d) {
  if (!d->slipping || !d->slip_at_play)
    return;
  d->rev_end = MDJ_NOWHERE; /* (REV counts from there, too) */
  if (!d->slip_pad) {
    d->slip_pos = d->clk.pos - mdj_ramp_cost(d) * ((int64_t)1 << 32);
    return;
  }
  const int64_t beat = mdj_beatlen_at(d, mdj_frame_at(d->slip_pos));
  const int64_t to = d->slip_pos + mdj_slip_beside(d) * beat * 65536;
  d->slip_pos = to < 0 ? 0 : to;
}

/* BEAT SYNC puts the deck to frame `to`, elsewhere in its beat, but for the active loops the deck plays on. One that
 * begins in what the deck goes over does begin, and with SLIP on the shadow sets out there. One that the deck has
 * passed, and is now put back before, does not */
__attribute__((noinline, unused)) static void mdj_sync_seek(mdj_deck_t *d, uint32_t to) {
  const int slips = d->slipping;
  const uint32_t at = mdj_pos(d);
  /* (the DJ has put it there, and it has not played since: a loop that begins in this very place is still to come) */
  const int put = d->al_jump_gen != d->jump_gen;
  const uint32_t passed = put ? at - 1 : at > d->al_from ? at : d->al_from;
  mdj_deck_seek(d, to);
  d->jump_soft = 1;
  d->al_jump_gen = d->jump_gen;
  if (mdj_active_loop_check(d, passed) >= 0 && !slips)
    d->slip_at_play = 1;
  d->al_from = passed;
}

/* a start in phase, further on: a relocation right after PLAY, out of silence, and the shadow comes along. (Any other
 * relocation leaves it where it is.) If the deck stood on a loop, after RELOOP or CALL, and now stands before it, it
 * plays into it, as into a new one of AUTO LOOP's */
static inline void mdj_deck_seek_in_phase(mdj_deck_t *d, uint32_t frame) {
  mdj_sync_seek(d, frame);
  mdj_slip_sets_out(d);
  mdj_dip_fade_in(d);
  if (!mdj_deck_loops(d) || frame >= d->loop_in)
    return;
  const uint32_t beat = mdj_beatlen_at(d, d->loop_in);
  if (d->loop_in - frame <= beat)
    mdj_loop_arm(d, frame, beat);
}

/* The silence, and what comes after it (quiet_start, one of MDJ_QUIET_*):
 *   AIM_SKIP   the deck plays, and keeps silent until it is aimed: a hand has let go of it, and it goes on from the
 *              nearest beat (app_sync_line_up). Faded in
 *   AIM_PLAY   ... a key has started it, a hot cue or SEARCH let go: never from before its place, as with PLAY
 *              (app_sync_start)
 *   AIM_LOOP   ... RELOOP has: it never waits either, for in a loop there is always a place further on
 *   PLAY       the deck stands: then it plays
 *   SPIN       ... and spins up (VINYL's START TIME) */
#define MDJ_QUIET_AIM_MOST 2646 /* 60 ms; the main loop comes by every 2 to 30 */
/* 6 % of the nominal speed: a platter that is slower stands, as on the CDJ (mdj_coast_check) */
#define MDJ_STILL_Q16      3932

/* it plays, silent, until it is aimed; and that after a key */
static inline int mdj_quiet_aims(const mdj_deck_t *d) {
  return d->quiet && d->quiet_start < MDJ_QUIET_PLAY;
}

static inline int mdj_quiet_by_key(const mdj_deck_t *d) {
  return mdj_quiet_aims(d) && d->quiet_start != MDJ_QUIET_AIM_SKIP;
}

/* the deck sets out from where the clock stands, now */
__attribute__((noinline, unused)) static void mdj_quiet_over(mdj_deck_t *d) {
  const int start = d->quiet_start;
  mdj_quiet_none(d);
  if (start < MDJ_QUIET_PLAY) {
    mdj_dip_fade_in(d);
    return;
  }
  d->clk.playing = 1;
  d->strayed = 0;
  d->stut = 0;
  d->stut_cue = 0;
  if (start == MDJ_QUIET_SPIN) {
    d->ramp_q16 = 0;
    d->ramp_dir = 1;
  }
  mdj_slip_sets_out(d);
}

/* a deck that is to run by itself from now on, from a stand, keeps silent until the main loop has aimed it, if it
 * follows a master's beat. how: MDJ_QUIET_AIM_* */
static inline void mdj_quiet_aim(mdj_deck_t *d, enum mdj_quiet_e how) {
  if (!d->follows || d->reverse || d->scan || d->cue_held)
    return;
  mdj_sound_ends(d);
  d->quiet = MDJ_QUIET_AIM_MOST;
  d->quiet_start = (uint8_t)how;
}

/* a deck that was just told to play first stands for so many output frames, 1 at least. It stands as on a cue point:
 * there it is silent in CDJ mode too, and the jog does nothing. (In VINYL mode the jog moves it, and that is heard, as
 * on every deck that stands) */
static inline void mdj_quiet_wait(mdj_deck_t *d, uint32_t frames) {
  const int spins = d->ramp_dir > 0, slips = d->slipping;
  const int64_t shadow = d->slip_pos;
  const uint8_t pad = d->slip_pad;
  mdj_deck_stop(d, MDJ_STANDS_ON_CUE);
  if (slips) { /* (one that this start has begun waits as well, and one from before runs on: mdj_slip_waits) */
    d->slipping = 1;
    d->slip_pos = shadow;
    d->slip_pad = pad;
  }
  d->quiet = frames;
  d->quiet_start = spins ? MDJ_QUIET_SPIN : MDJ_QUIET_PLAY;
}

/* the silence at the start of a block of n frames: how many of them it wrote at out. A deck that stands renders all the
 * same, so that its jog works, but for the block in which it sets out. A key or a hand that has taken the deck over
 * ends the silence */
__attribute__((noinline, unused)) static uint32_t mdj_quiet_pre(mdj_deck_t *d, int16_t *out, uint32_t n) {
  d->quiet_was = 0;
  if (!d->quiet || !n)
    return 0;
  const int stands = !d->clk.playing;
  const int timed = !mdj_quiet_aims(d);
  if (timed ? !stands : !mdj_deck_by_itself(d)) {
    mdj_quiet_none(d);
    return 0;
  }
  const uint32_t k = d->quiet < n ? d->quiet : n;
  const int slips = mdj_slip_waits(d);
  d->quiet -= k;
  if (stands && d->quiet)
    return 0;
  memset(out, 0, (size_t)k * 4);
  d->quiet_was = k;
  if (slips)
    mdj_slip_runs_on(d, k);
  if (!d->quiet)
    mdj_quiet_over(d);
  return k;
}

/* where is the deck when it goes `by` frames on, or back, from the frame that is heard? In a loop that runs it stays in
 * the loop. (The clock is asked about that: with the stretcher in, the ear can still be before the last turn) */
__attribute__((noinline, unused)) static int64_t mdj_deck_moved(const mdj_deck_t *d, int64_t by) {
  const int64_t clock = mdj_clock_frame(&d->clk);
  const int64_t in = d->loop_in, out = d->loop_out;
  const int64_t to = mdj_deck_heard_pos(d) + by;
  const int inside = mdj_deck_loops(d) && clock >= in && clock < out;
  return inside ? mdj_loop_fold(to, in, out - in) : to;
}

/* with SLIP: how much further on in its beat is the deck than the shadow? Q16, half a beat at most. A loop of whole
 * beats leaves them together. One of uneven length, or a scratch in a loop, does not */
__attribute__((noinline, unused)) static int32_t mdj_slip_beside(mdj_deck_t *d) {
  uint16_t bpm = 0;
  uint8_t beat = 0;
  const uint32_t here = mdj_grid_phase_q16(&d->grid, mdj_pos(d), &bpm, &beat, d->rate);
  const uint32_t track = mdj_grid_phase_q16(&d->grid, mdj_frame_at(d->slip_pos), &bpm, &beat, d->rate);
  return (int16_t)(here - track);
}

/* a skip puts the deck on the beat, `by` frames from where it is, with what its spin-up has still to cost. How far has
 * the shadow to go, to its own nearest beat? It does not spin up */
static inline int64_t mdj_slip_skips(mdj_deck_t *d, int64_t by) {
  const int64_t beat = mdj_beatlen_at(d, mdj_frame_at(d->slip_pos));
  const int64_t on = (by - mdj_ramp_cost(d) + mdj_slip_beside(d) * beat / 65536) % beat;
  if (on > beat / 2)
    return on - beat;
  if (on < -beat / 2)
    return on + beat;
  return on;
}

/* THE SKIP: a deck that plays goes on from the frame `to`, which is `by` frames from the one that is heard
 * (mdj_deck_moved). The edge is the CDJ's: the frame that was heard last is held and faded over a millisecond, two
 * frames of silence follow, and the track fades in over a millisecond, while the clock runs on (mdj_dip_jump). A deck
 * that has kept silent for it comes in with the second half of that. The shadow goes to the beat too, for it is where
 * the track would have been, and the deck comes back there */
__attribute__((noinline, unused)) static void mdj_deck_skip(mdj_deck_t *d, uint32_t to, int64_t by) {
  const int fades = d->stut_fade > 0; /* (the sound is ending already: nothing is held after that) */
  const int16_t last[2] = {fades ? 0 : d->last_out[0], fades ? 0 : d->last_out[1]};
  const int slips = d->slipping && !d->slip_at_play;
  const int64_t track_by = slips ? mdj_slip_skips(d, by) : 0;
  mdj_sync_seek(d, to);
  if (slips) {
    const int64_t behind = d->slip_pos + track_by * ((int64_t)1 << 32);
    d->slip_pos = behind < 0 ? 0 : behind; /* (at the very start of the track) */
  } else
    mdj_slip_sets_out(d);
  mdj_dip_jump(d, 44, 2, 1);
  d->dip_v[0] = last[0];
  d->dip_v[1] = last[1];
  mdj_quiet_none(d);
  mdj_jump_again(d);
}
