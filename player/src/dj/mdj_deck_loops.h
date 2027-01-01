/* mdj_deck_loops.h — loops: the dip at each turn, as the CDJ has it; in, out and by beats, an end moved by the jog,
 * halved, doubled, left and taken up again; and SLIP switched. A piece of mdj_deck.h, which alone includes it. */

/* ---- the dip at a loop's turn, as the CDJ has it (DECISIONS Q252) ----
 * Each time that a loop turns round, the sound dips for 2 ms: the last millisecond of a pass goes down to silence, its
 * last frame being an exact zero, and the first millisecond of the next one comes up. It is made on what the clock
 * renders, by the place in the track. So every pass stays exactly as long as the loop, and the stretcher treats the dip
 * like the music, as on the CDJ.
 * There is none in a loop shorter than MDJ_DIP_MIN, and none with REV, which was not measured on the CDJ. LOOP IN,
 * EXIT, PLAY and a relocation are hard cuts, and so are the seams of the stutter in pause.
 * In three places the CDJ makes a jump of its own instead (mdj_dip_jump): the last value is held and faded, a little
 * silence follows, and the track fades in. It does so
 *   - at the first turn after LOOP OUT, when the playhead was past the end already;
 *   - when a loop is made shorter and its new end is behind the playhead, or just ahead of it (mdj_dip_shrunk);
 *   - when SLIP comes back from a loop.
 *
 * All fades have one curve, S(x) = 3x^2 - 2x^3. Here x is num / den: num is 32.32, and den is 255 at most (a
 * millisecond at 192 kHz has 192 frames). The answer is in Q15, 0 where num is 0 or less, 32768 where x is 1 or more,
 * and right to half a step. rcp is 0xffffffff / den, which the caller works out once: the unit's core has no division,
 * and one costs about 340 instructions, too many for each frame */
static inline int32_t mdj_dip_sr(int64_t num, int den, uint32_t rcp) {
  if (num <= 0)
    return 0;
  if (num >= ((int64_t)den << 32))
    return 32768;
  uint32_t t = (uint32_t)((((uint64_t)num >> 8) * rcp) >> 32);
  uint64_t t2 = ((uint64_t)t * t) >> 24;
  return (int32_t)((((t2 * ((3ull << 24) - 2ull * t)) >> 24) + 256) >> 9);
}

/* does the loop dip? It runs, forwards, and is long enough */
static inline int mdj_dip_loop(const mdj_deck_t *d) {
  return mdj_deck_loops(d) && d->loop_out > d->loop_in && !d->reverse &&
         (uint64_t)(d->loop_out - d->loop_in) * 44100u >= (uint64_t)MDJ_DIP_MIN * (d->rate ? d->rate : 44100u);
}

/* THE LOOP'S END GOES AWAY, or moves, while the sound is on its way down to it, in the last millisecond: from here it
 * comes up again, from as far as it had gone. Else it would be at its full level from one frame to the next, a click.
 * To be called before the loop is changed */
static inline void mdj_dip_turn(mdj_deck_t *d) {
  if (!mdj_dip_loop(d) || !d->clk.playing)
    return;
  const int64_t one = (int64_t)1 << 32, down_from = (int64_t)MDJ_DIP_N(d->rate) << 32;
  /* how far it is to the silent frame; below 0 just past it, before the turn */
  const int64_t to_last = ((int64_t)mdj_loop_end(d) << 32) - one - d->clk.pos;
  if (to_last >= down_from || to_last < -4 * one)
    return;
  int64_t up = to_last < 0 ? -to_last : to_last; /* a fade-in that is, here, as far up as the fade-out was */
  if (up < one)
    up = one;
  d->dip_in = 1;
  d->dip_land = d->clk.pos - up + one;
  d->dip_gen = d->jump_gen;
}

/* a jump as the CDJ makes it: the last frame that the clock rendered (raw_last) is held and faded over hlen - 1 output
 * frames, `zeros` frames of silence follow, and the track fades in from where the clock is (mdj_deck_render_raw). adv
 * 1: the clock runs on meanwhile */
__attribute__((noinline, unused)) static void mdj_dip_jump(mdj_deck_t *d, int hlen, int zeros, int adv) {
  d->dip_v[0] = d->raw_last[0];
  d->dip_v[1] = d->raw_last[1];
  d->dip_hlen = (uint8_t)hlen;
  d->dip_hold = (uint8_t)(hlen - 1);
  d->dip_zero = (uint8_t)zeros;
  d->dip_adv = (uint8_t)adv;
  d->dip_pre = 0;
  d->dip_in = 0;
  d->dip_first = 0;
  d->dip_gen = d->jump_gen;
}

/* below */
__attribute__((noinline, unused)) static uint32_t mdj_loop_beat_end(const mdj_deck_t *d, uint32_t old_out);

/* the deck plays its loop, forwards and by itself, and has come to its start. (Not one without a length) */
static inline int mdj_loop_plays(const mdj_deck_t *d) {
  return mdj_deck_loops(d) && d->loop_out > d->loop_in && !d->reverse && d->clk.playing && !mdj_deck_held(d) &&
         d->loop_pend != d->loop_in;
}

/* a dip's length, in frames of the track */
static inline int mdj_dip_len(const mdj_deck_t *d) {
  const int n = MDJ_DIP_N(d->rate ? d->rate : 44100u);
  return n < 1 ? 1 : n;
}

/* from here on, 32.32, it is too late for a dip at the loop's end */
static inline int64_t mdj_loop_turns_near(const mdj_deck_t *d) {
  return ((int64_t)d->loop_out - mdj_dip_len(d)) << 32;
}

/* the CDJ's jump in a loop that was made shorter. old_out is where the pass that runs would have ended. The track
 * plays on for MDJ_DIP_PRE frames and fades, the last of them is held and faded over 88 output frames, 10 of silence
 * follow, and then the clock is at `to`, 32.32 (mdj_deck_render_raw). If the old end would have dipped, that goes
 * into the fade */
static inline void mdj_loop_jump(mdj_deck_t *d, int64_t to, uint32_t old_out) {
  const int dipped = (uint64_t)(old_out - d->loop_in) * 44100u >= (uint64_t)MDJ_DIP_MIN * (d->rate ? d->rate : 44100u);
  mdj_dip_jump(d, 88, 10, 0);
  d->dip_pre = MDJ_DIP_PRE;
  d->dip_land = to;
  d->dip_oz = dipped ? ((int64_t)old_out << 32) - ((int64_t)1 << 32) : 0;
}

/* where it lands: as on the CDJ 1.6 ms into the loop, 69 of the 44 frames that a millisecond has. (The shortest loop is
 * longer than that) */
static inline int64_t mdj_loop_land(const mdj_deck_t *d) {
  return ((int64_t)d->loop_in << 32) + ((int64_t)69 * mdj_dip_len(d) << 32) / 44;
}

/* A LOOP THAT RUNS WAS MADE SHORTER, with QUANTIZE and a beat grid; old_out is where its pass would have ended. If the
 * new end is still a dip's length ahead of the playhead, the turn there is an ordinary one. Else:
 *   - The new end is behind the playhead: the music plays the beat out that runs. In a loop shorter than a beat it goes
 *     on to the old end. Then the loop repeats from its start, as on a CDJ (DECISIONS Q309).
 *   - It is ahead by less than a dip: there is no time for that, and the deck goes back at once with the CDJ's jump, in
 *     phase (MDJ_DIP_PHASE).
 * (The CDJ also jumps at every halving to 1439 frames or less, and as its shortest loop is first doubled: not done
 * here. Without QUANTIZE: mdj_loop_resize) */
static inline void mdj_dip_shrunk(mdj_deck_t *d, uint32_t old_out) {
  /* (a playhead that was in the loop stays in the shorter one) */
  const int64_t past = d->clk.pos - ((int64_t)old_out << 32);
  if (d->clk.pos >= ((int64_t)d->loop_in << 32) && past < 0)
    mdj_loop_here(d);
  if (!mdj_loop_plays(d) || d->loop_out >= old_out)
    return;
  /* (it is further ahead than that; or it has been put further on, and the render leaves the loop) */
  if (d->clk.pos <= mdj_loop_turns_near(d) || past >= (int64_t)MDJ_SEAM << 32)
    return;
  /* (the pass has just come to its end, and turns round there with the next frame) */
  d->loop_last = past < 0 ? mdj_loop_beat_end(d, old_out) : old_out;
  if (!d->loop_last)
    mdj_loop_jump(d, MDJ_DIP_PHASE, old_out);
}

/* where the beat ends that runs, for a loop that was made shorter behind the playhead: the first place, a dip's length
 * ahead at least, where the music stands in its beat as the loop's start does. Or the old end, if that comes first:
 * there the pass turns round anyway. 0: there is no such place (QUANTIZE is off, the grid says nothing there), or the
 * playhead is not behind the new end */
__attribute__((noinline, unused)) static uint32_t mdj_loop_beat_end(const mdj_deck_t *d, uint32_t old_out) {
  mdj_beatmeet_t m;
  if (!d->quantize || d->clk.pos < ((int64_t)d->loop_out << 32))
    return 0;
  const int64_t from = d->clk.pos + ((int64_t)MDJ_DIP_N(d->rate) << 32);
  if (!mdj_beat_meet(d, from, d->loop_in, 1, &m))
    return 0;
  const int64_t end = (from + m.ahead + 0xffffffff) >> 32;
  return end < old_out ? (uint32_t)end : old_out;
}

/* the dip on k frames that the clock has rendered, from the place p on, at the rate r, both 32.32, r above 0. Down to
 * the loop's silent frame zfx (INT64_MIN: no loop turns round here), up again on what comes between that and the loop's
 * end, and the fade-in from dip_land on */
__attribute__((noinline, unused)) static void mdj_dip_apply(mdj_deck_t *d, int16_t *o, uint32_t k, int64_t p, int64_t r,
                                                            int64_t zfx) {
  int N = MDJ_DIP_N(d->rate ? d->rate : 44100u);
  if (N < 1)
    N = 1;
  if (N > 255)
    N = 255;
  /* e: where the last of them is. ie: where the fade-in ends */
  int64_t one = (int64_t)1 << 32, nfx = (int64_t)N << 32, e = p + (int64_t)(k - 1) * r, ie = d->dip_land + nfx - one;
  /* (the playhead has gone back from there, under a hand or SEARCH: no fade as it comes by again) */
  if (p < d->dip_land)
    d->dip_in = 0;
  int oz = zfx != INT64_MIN && e > zfx - nfx, iz = d->dip_in && p < ie;
  uint32_t rcp = 0xffffffffu / (uint32_t)N, i0 = 0, i1 = k;
  /* (only the frames that it touches: for the stretcher there can be thousands) */
  if (oz && !iz) {
    int64_t s0 = zfx - nfx - p;
    if (s0 >= 0) {
      uint64_t q = (uint64_t)s0 / (uint64_t)r + 1;
      i0 = q > k ? k : (uint32_t)q;
    }
  } else if (iz && !oz) {
    int64_t s1 = ie - p;
    uint64_t q = s1 <= 0 ? 0 : ((uint64_t)s1 + (uint64_t)r - 1) / (uint64_t)r;
    if (q < k)
      i1 = (uint32_t)q;
  }
  if (oz || iz)
    for (uint32_t i = i0; i < i1; i++) {
      int64_t q = p + (int64_t)i * r;
      int32_t g = 32768;
      if (oz) {
        int64_t x = zfx - q;
        if (x < 0)
          x = -x;
        if (x < nfx)
          g = mdj_dip_sr(x, N, rcp);
      }
      if (iz && q >= d->dip_land && q < ie)
        g = (int32_t)(((int64_t)g * mdj_dip_sr(q - d->dip_land + one, N, rcp)) >> 15);
      if (g < 32768) {
        o[i * 2] = (int16_t)((o[i * 2] * g) >> 15);
        o[i * 2 + 1] = (int16_t)((o[i * 2 + 1] * g) >> 15);
      }
    }
  if (d->dip_in && e >= ie)
    d->dip_in = 0;
}

/* ---- loops ---- */
/* the loop that was just set begins ahead of the playhead, for QUANTIZE has put it on the next beat: the music plays
 * into it (loop_pend) */
__attribute__((noinline, unused)) static void mdj_loop_arm(mdj_deck_t *d, uint32_t pos, uint32_t bl) {
  if (d->loop_in != MDJ_NOCUE && d->loop_in > pos && !d->reverse) {
    d->loop_pend = d->loop_in;
    d->loop_pend_max = bl ? bl : 1;
  } else
    d->loop_pend = MDJ_NOCUE;
}

/* ---- THE FINE ADJUSTMENT of the loop that runs ----
 * LOOP IN or LOOP OUT, pressed in a loop that plays, takes that end of it in hand, as on a CDJ-2000NXS2 (FINDINGS
 * Addendum 107 §3d, §3e):
 *   - The jog moves it in steps of 1/150 s, 5 ms to a degree, at any speed, in both jog modes and with a hand on the
 *     top too; and a press of SEARCH by one step. The loop sounds on, and neither scratches nor is nudged.
 *   - The loop's start goes 0.4 s either way at most, from where it was as the key was pressed. Its end goes as far as
 *     the track does, and back up to 13 ms from the start.
 *   - It is over with the same key, with EXIT, CUE, PLAY/PAUSE, a hot cue, whatever else changes the loop, and after 10
 *     s without a hand. The other key changes over to the other end.
 * The lamps say it (app_led_state). In SLIP the track runs on behind the loop as before.
 * Ours: the hand that has turned the platter for it counts for nothing in the music until it has gone and the platter
 * stands. Else a hand that still lies there as he presses the key would stop the music */

/* below: the playhead is in front of the loop that was just set, and the music plays into it */
__attribute__((noinline, unused)) static void mdj_loop_arm(mdj_deck_t *d, uint32_t pos, uint32_t bl);

/* the key. 1: it was that. 0: no loop plays, and the key does what it does without one */
__attribute__((noinline, unused)) static int mdj_adjust_key(mdj_deck_t *d, enum mdj_adjust_e end) {
  if (!mdj_deck_loops(d) || d->loop_out <= d->loop_in || !d->clk.playing || d->slip_paused || d->ramp_dir < 0 ||
      d->cue_held)
    return 0;
  const int again = d->adjusts == end;
  mdj_adjust_over(d);
  if (again)
    return 1;
  d->adjusts = (uint8_t)end;
  d->adjust_from = end == MDJ_ADJUST_IN ? d->loop_in : d->loop_out;
  d->adjust_steps = d->adjust_rest = 0;
  d->adjust_idle = 0;
  /* (a hand that holds the music now, or nudges it, lets go of it, for the loop's end) */
  mdj_nudge_reset(&d->nudge);
  d->nudge_q16 = 0;
  if (mdj_deck_held(d)) {
    mdj_plat_quit(d, 1);
    d->jog_vel_q16 = 65536;
    d->tb = 0;
  }
  d->adjust_hand = d->touched ? 2 : 0;
  d->touched = 0;
  return 1;
}

/* the loop's start is there now. The pass that runs has begun where it has (loop_began), and turns round to the new
 * one. A start that has gone past the playhead is played into */
static inline void mdj_adjust_start(mdj_deck_t *d, uint32_t in) {
  if (d->auto_in == d->loop_in) /* (the AUTO LOOP button stays lit, and leaves the loop) */
    d->auto_in = in;
  d->loop_in = in;
  mdj_loop_here(d);
  mdj_loop_arm(d, mdj_pos(d), d->rate);
}

/* ... and its end. When it comes to lie behind the playhead, or too near in front of it for a dip, this pass still goes
 * to where the end was until now. That is a step or two further on, or three with a platter that spins */
static inline void mdj_adjust_end(mdj_deck_t *d, uint32_t out) {
  const uint32_t was = mdj_loop_end(d);
  mdj_loop_ends(d, d->loop_in, out);
  if (out < was && d->clk.pos >= mdj_loop_turns_near(d) && d->clk.pos < ((int64_t)was << 32))
    d->loop_last = was;
}

/* the steps that are asked for are made, as far as that end may go. Not in the last two milliseconds of a pass, where
 * the sound comes down to the loop's end: with the next read or block then */
__attribute__((noinline, unused)) static void mdj_adjust_moves(mdj_deck_t *d) {
  const int32_t turn = d->ticks_per_rev ? (int32_t)d->ticks_per_rev : 2048, steps = d->adjust_rest / turn;
  const int64_t left = mdj_loop_end(d) - (int64_t)mdj_clock_frame(&d->clk);
  if (!steps || (!d->reverse && left < 2 * mdj_dip_len(d) && left > -MDJ_SEAM))
    return;
  d->adjust_rest -= steps * turn;
  const int starts = d->adjusts == MDJ_ADJUST_IN;
  const int64_t rate = d->rate, from = d->adjust_from, least = MDJ_ADJUST_LEAST * rate / MDJ_SEARCH_STEP_DEN;
  const int64_t first = starts ? 1 : d->loop_in + least;
  const int64_t last = starts ? d->loop_out - least : (int64_t)d->clk.src_frames - 3;
  /* so many steps it may be from where it was: none that way, if it stood beyond it already */
  int64_t back = first < from ? (from - first) * MDJ_SEARCH_STEP_DEN / rate : 0;
  int64_t on = last > from ? (last - from) * MDJ_SEARCH_STEP_DEN / rate : 0;
  if (starts && back > MDJ_ADJUST_IN_MOST)
    back = MDJ_ADJUST_IN_MOST;
  if (starts && on > MDJ_ADJUST_IN_MOST)
    on = MDJ_ADJUST_IN_MOST;
  int64_t to = (int64_t)d->adjust_steps + steps;
  to = to < -back ? -back : to > on ? on : to;
  if (to == d->adjust_steps)
    return;
  d->adjust_steps = (int32_t)to;
  const uint32_t at = (uint32_t)(from + to * rate / MDJ_SEARCH_STEP_DEN);
  if (starts)
    mdj_adjust_start(d, at);
  else
    mdj_adjust_end(d, at);
}

/* that end is to go so many steps further on, or back; here in counts of the jog, times MDJ_ADJUST_TURN */
__attribute__((noinline, unused)) static void mdj_adjust_counts(mdj_deck_t *d, int64_t counts) {
  const int64_t rest = d->adjust_rest + counts, most = 1 << 29; /* (with the fader at a stand they add up) */
  d->adjust_rest = (int32_t)(rest < -most ? -most : rest > most ? most : rest);
  d->adjust_idle = 0;
  mdj_adjust_moves(d);
}

__attribute__((noinline, unused)) static void mdj_adjust_by(mdj_deck_t *d, int steps) {
  mdj_adjust_counts(d, (int64_t)steps * (d->ticks_per_rev ? d->ticks_per_rev : 2048));
}

/* a read of the jog. 1: it was the loop's (so many steps of its end, or a hand that has not gone yet), and the music
 * has no part in it */
static inline int mdj_adjust_turns(mdj_deck_t *d, int32_t delta, int touched) {
  const int on = mdj_adjusts(d);
  if (!on && !d->adjust_hand)
    return 0;
  d->adjust_hand = touched ? 2 : 1;
  if (on && (delta || touched))
    mdj_adjust_counts(d, (int64_t)delta * MDJ_ADJUST_TURN);
  return 1;
}

/* a block of n frames: is it over by now? The loop is, or nobody has turned the platter for 10 s */
static inline void mdj_adjust_waits(mdj_deck_t *d, uint32_t n) {
  d->adjust_idle += n;
  if (!mdj_adjusts(d) || d->adjust_idle >= MDJ_ADJUST_IDLE)
    mdj_adjust_over(d);
  else
    mdj_adjust_moves(d);
}

/* LOOP IN. In a loop that plays: its start is in his hand (mdj_adjust_key). Else a loop begins here. Ignored while a
 * jump waits */
static inline void mdj_loop_in(mdj_deck_t *d) {
  if (mdj_jump_asked(d) || mdj_adjust_key(d, MDJ_ADJUST_IN))
    return;
  mdj_slip_back_now(d);
  mdj_dip_turn(d); /* (one that runs is over: CUE is held, or PAUSE brakes) */
  d->loop_in = mdj_snap(d, mdj_pos(d));
  mdj_loop_cues(d);
  d->loop_out = MDJ_NOCUE;
  d->loop_active = 0;
  d->loop_pend = MDJ_NOCUE;
  d->loop_last = 0;
}

/* how far LOOP OUT must be from the loop's beginning, at least. Nearer, it counts as pressed at the beginning.
 *   - With QUANTIZE a part of a beat, less a quarter: the beats of a grid may be uneven.
 *   - Without it, or without a beat grid, what the DJ presses counts, down to the shortest loop. (A CDJ plays one of 84
 *     ms that was set by hand.) But when the deck is paused in a loop that has just turned round, he means its end, and
 *     nobody wants a hum: 1/8 beat then, the shortest that a button makes */
static inline uint32_t mdj_loop_out_least(const mdj_deck_t *d, uint32_t beat) {
  if (d->quantize && d->grid.n)
    return (beat >> (d->quantize_beat & 3)) * 3 / 4;
  return d->loop_active ? beat / 8 : mdj_loop_shortest(d);
}

/* LOOP OUT. In a loop that plays: its end is in his hand (mdj_adjust_key). Else the loop is as long as the music from
 * its beginning to here, or a beat where there is none between them. With QUANTIZE that is counted from the beginning's
 * own place in the beat. So it is a whole number of parts and stays in time, although the beginning may stand beside
 * the beat: a loop off the stick, or one that was set without QUANTIZE. Nothing where the beginning lies further ahead
 * than QUANTIZE can have put it, a beat, nor once the track has ended. Both as on a CDJ (FINDINGS Addendum 107 §3g) */
static inline void mdj_loop_out(mdj_deck_t *d) {
  if (mdj_jump_asked(d) || d->loop_in == MDJ_NOCUE || mdj_adjust_key(d, MDJ_ADJUST_OUT))
    return;
  mdj_deck_still_heard(d, 0);
  mdj_slip_back_now(d);
  const uint32_t pos = mdj_pos(d), bl = mdj_beatlen_at(d, d->loop_in);
  if ((int64_t)d->loop_in - pos > bl || (!d->clk.playing && d->clk.pos >= mdj_clock_end(&d->clk)))
    return;
  int64_t len = (int64_t)mdj_snap(d, pos) - mdj_snap(d, d->loop_in);
  if (len < mdj_loop_out_least(d, bl))
    len = bl;
  mdj_loop_set(d, d->loop_in, d->loop_in + len);
  mdj_loop_cues(d);
  d->loop_active = 1;
  mdj_loop_arm(d, pos, bl);
  mdj_slip_begins(d);
  /* (the playhead is at the end or past it: the first turn is the CDJ's jump, in mdj_deck_render_raw) */
  d->dip_first = d->clk.pos >= ((int64_t)d->loop_out << 32);
  d->dip_gen = d->jump_gen;
  /* (QUANTIZE can put the end a whole part back, and where the grid's beats are uneven that is more than the loop's
   * length) */
  if (d->dip_first)
    mdj_loop_here(d);
}

/* how long `beats` beats are; below 0 a part of one: -2 is 1/2 beat, -8 is 1/8 */
static inline int64_t mdj_beats_len(uint32_t beat, int beats) {
  return beats > 0 ? (int64_t)beat * beats : beat / (uint32_t)(-beats);
}

/* a new loop from here, begun on the beat with QUANTIZE. 1: it is set. 0: ignored, for a jump waits */
__attribute__((noinline, unused)) static int mdj_auto_loop(mdj_deck_t *d, int beats) {
  if (mdj_jump_asked(d))
    return 0;
  mdj_deck_still_heard(d, mdj_loop_shortest(d));
  mdj_slip_back_now(d);
  mdj_dip_turn(d);
  const uint32_t pos = mdj_pos(d), in = mdj_snap(d, pos), beat = mdj_beatlen_at(d, in);
  /* (16 beats at the lowest BPM that a damaged library can say end past the last place: mdj_loop_set) */
  mdj_loop_set(d, in, in + mdj_beats_len(beat, beats));
  mdj_loop_cues(d);
  d->loop_active = 1;
  d->auto_in = in;
  mdj_loop_here(d);
  mdj_loop_arm(d, pos, beat);
  mdj_slip_begins(d);
  /* (it begins behind the playhead: as after LOOP OUT) */
  d->dip_first = d->clk.pos >= ((int64_t)d->loop_out << 32);
  d->dip_gen = d->jump_gen;
  return 1;
}

/* A LOOP GETS ANOTHER SIZE, `len` frames, whichever key asks for it, and its start stays. While it runs, with QUANTIZE
 * the music plays on: to the new end or, when it is past that, first to the end of its beat (mdj_dip_shrunk). Without
 * it, or without a beat grid, it goes back to the loop's start at once, whatever the size and wherever it is. Both as
 * on a CDJ-2000NXS2 (FINDINGS Addendum 107 §3b, §3g) */
__attribute__((noinline, unused)) static void mdj_loop_resize(mdj_deck_t *d, int64_t len) {
  const uint32_t was = mdj_loop_end(d);
  if (d->loop_in + len > was)
    mdj_dip_turn(d);
  mdj_loop_set(d, d->loop_in, d->loop_in + len);
  if (d->loop_out < was)
    mdj_dip_shrunk(d, was);
  if (!(d->quantize && d->grid.n) && mdj_loop_plays(d))
    mdj_loop_jump(d, mdj_loop_land(d), was);
}

/* AN AUTO LOOP BUTTON. While a loop runs it makes that one as long as the button says, as BEAT LOOP does on a
 * CDJ-2000NXS2 (mdj_loop_resize). When no loop runs: a new one from here. (LOOP ROLL always makes a new one:
 * mdj_auto_loop.) 1: done. 0: ignored, for a jump waits. FINDINGS Addendum 107 §3b */
static inline int mdj_auto_loop_key(mdj_deck_t *d, int beats) {
  if (!mdj_deck_loops(d))
    return mdj_auto_loop(d, beats);
  if (mdj_jump_asked(d))
    return 0;
  mdj_loop_resize(d, mdj_beats_len(mdj_beatlen_at(d, d->loop_in), beats));
  d->auto_in = d->loop_in;
  return 1;
}

/* out of the loop that runs: the music plays on past its end, or with SLIP the deck is back where the track would have
 * been */
static inline void mdj_loop_exit(mdj_deck_t *d) {
  mdj_adjust_over(d);
  int sl =
      d->loop_active && d->slip && d->slipping && !d->slip_paused && d->clk.playing && !d->reverse && !mdj_deck_held(d);
  if (!sl)
    mdj_dip_turn(d);
  d->loop_active = 0;
  d->loop_pend = MDJ_NOCUE;
  d->loop_last = 0;
  d->dip_first = 0;
  /* (in SLIP PAUSE, where a hot loop was played, it is silent again, and PLAY ends the pause) */
  if (d->slip_paused)
    mdj_deck_stop(d, MDJ_STANDS_HERE);
  else
    mdj_slip_back(d);
  /* (SLIP: with the CDJ's edge, 43 frames down and 2 of silence, and the clock runs on meanwhile) */
  if (sl)
    mdj_dip_jump(d, 44, 2, 1);
  /* (an ACTIVE LOOP that was left on its very start does not begin with the next PLAY: mdj_active_loop_check) */
  d->al_jump_gen = d->jump_gen;
  d->al_from = mdj_pos(d);
}

/* a key leaves the loop. (LOOP ROLL's let-go is none: its loop is over whatever waits) */
static inline void mdj_loop_leave(mdj_deck_t *d) {
  if (!mdj_hot_waits(d))
    mdj_loop_exit(d);
}

/* the stored loop, now: the deck goes to frame `at`, its in-point or a little further on in it, and loops it */
static inline void mdj_reloop_go(mdj_deck_t *d, uint32_t at) {
  mdj_slip_begins(d);
  mdj_deck_seek(d, at);
  d->loop_active = 1;
  /* (it is further on than the loop is long: that begins all the same) */
  if (at >= d->loop_out)
    mdj_loop_here(d);
}

static inline int mdj_reloop_waits(const mdj_deck_t *d) {
  return d->jump.what == MDJ_JUMP_RELOOP && mdj_jump_waits(d);
}

/* a loop runs, or RELOOP waits for one, which is drawn as if it ran: LOOP 1/2X and 2X change it at once */
static inline int mdj_loop_shown(const mdj_deck_t *d) {
  return d->loop_active || mdj_reloop_waits(d);
}

/* does a loop run, or has a key asked for one: RELOOP, a hot loop (which is none in SLIP)? Other players are told so
 * from the key on, as by a CDJ */
static inline int mdj_loop_runs(const mdj_deck_t *d) {
  const int n = d->jump.what - 1;
  const int hot_loop = n >= 0 && n < MDJ_HOTCUES && d->hot_out[n] != MDJ_NOCUE && !d->slip && mdj_jump_waits(d);
  return mdj_loop_shown(d) || hot_loop;
}

/* RELOOP/EXIT. A loop runs: out of it. None does: back into the last one, with QUANTIZE when its beat comes. A paused
 * deck goes to the loop's first frame and stands there in VINYL mode. In CDJ mode it starts, as with PLAY. Both as on a
 * CDJ-2000NXS2. 1: into the loop, or on the way there. 0: out of it, or ignored. -1: there is no loop */
static inline int mdj_reloop(mdj_deck_t *d) {
  if (d->loop_active) {
    mdj_loop_leave(d);
    return 0;
  }
  if (mdj_jump_first(d))
    return 0;
  if (d->loop_out == MDJ_NOCUE || d->loop_in >= d->loop_out)
    return -1;
  mdj_deck_still_heard(d, 0);
  mdj_slip_back_now(d);
  if (mdj_jump_ask(d, MDJ_JUMP_RELOOP, d->loop_in))
    return 1;
  mdj_reloop_go(d, d->loop_in);
  if (!d->clk.playing && !d->vinyl && !d->slip_paused)
    mdj_play_pause(d);
  return 1;
}

/* LOOP 1/2X. Ignored while a hot cue waits */
static inline void mdj_loop_halve(mdj_deck_t *d) {
  if (mdj_hot_waits(d))
    return;
  if (d->loop_out == MDJ_NOCUE || d->loop_out <= d->loop_in)
    return;
  /* (the loop stays as it is: at the shortest length it would be no part of a beat) */
  if (mdj_loop_size(d) / 2 >= mdj_loop_shortest(d))
    mdj_loop_resize(d, mdj_loop_size(d) / 2);
}

/* LOOP 2X. Ignored while a hot cue waits */
static inline void mdj_loop_double(mdj_deck_t *d) {
  if (mdj_hot_waits(d))
    return;
  if (d->loop_out == MDJ_NOCUE || d->loop_out <= d->loop_in)
    return;
  /* (halved and doubled in one beat: that beat still plays out, unless the playhead is inside again) */
  mdj_loop_resize(d, 2 * mdj_loop_size(d));
}

/* ---- slip ---- */
/* SLIP on or off. On while a loop runs: the track runs on behind the deck from where the music is in it, as on a CDJ.
 * (REV or a hand on the platter at that moment: the CDJ was not asked, and the next key begins the slip.) Off in the
 * middle of a slip: nothing runs on behind the deck, and it goes on from where it is. In SLIP PAUSE it is an ordinary
 * paused deck then */
static inline void mdj_slip_set(mdj_deck_t *d, int on) {
  mdj_slip_back_now(d);
  mdj_slip_over(d);
  d->slip = on;
  if (mdj_deck_loops(d))
    mdj_slip_begins(d);
  /* (from the frame that is heard: the clock may have turned round in the loop already, ahead of the ear) */
  if (d->slipping)
    d->slip_pos = mdj_deck_heard_fx(d) + mdj_stretch_held_lag(d);
}
