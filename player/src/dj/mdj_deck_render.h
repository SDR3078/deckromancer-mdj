/* mdj_deck_render.h — the deck's sound, a period at a time, with its loops, slip, jumps and the stretcher; and which
 * frame is heard just now. A piece of mdj_deck.h, which alone includes it.
 *
 * From the outside in:
 *   mdj_deck_render           a block of output for the audio thread
 *   mdj_jump_render           ... while a jump waits for its beat: in parts, and the jump is made between two of them
 *   mdj_deck_render_part      what comes before the track in it (CUE's fade, a silence), and what can begin with a
 *                             block: a scan, the end of a spin, an active loop
 *   mdj_deck_render_stretch   the track through the stretcher, with MASTER TEMPO or KEY SHIFT
 *   mdj_deck_render_raw       the track from the clock, with the loop's turns and dips, the stutter in pause, the frame
 *                             search, and the shadow */

/* How far is the clock (or another of mdj_way_e) ahead of the ear in the track, 32.32? That is what it has rendered
 * into the stretcher and nobody has heard yet. The stretcher reads a whole sequence, and what it searches, before it
 * plays that: up to 95 ms just after one is made, 6 to 25 before the next. After REV, and a SEARCH back, it is below 0:
 * the clock has gone the other way. Counted by the tempo alone (mdj_kl_heard_nom_q16), so that it runs smoothly, where
 * the frame that is heard jumps a little at each splice. 0 with MASTER TEMPO and KEY SHIFT off. (The stutter, and the
 * silence of a deck that stands, are in the stretcher too, but the clock has not moved for them) */
__attribute__((noinline, unused)) static int64_t mdj_stretch_lag(const mdj_deck_t *d, enum mdj_way_e way) {
  if (!((d->master_tempo || d->key_shift) && d->kl_ready))
    return 0;
  return mdj_kl_ahead(d, mdj_kl_heard_nom_q16(&d->kl), way);
}

/* ... and how far is the shadow ahead of where it was then? By that much SLIP brings the deck back sooner. That is what
 * the stretcher holds, whether it is listened to or not */
static inline int64_t mdj_stretch_held_lag(const mdj_deck_t *d) {
  return mdj_stretch_lag(d, MDJ_WAY_SHADOW);
}

/* ... and as it lies between the clock and the ear: 0 while a hand scratches or a frame search runs, for those are
 * heard straight from the clock */
static inline int64_t mdj_deck_stretch_lag(const mdj_deck_t *d) {
  return mdj_deck_on_stretch(d) ? mdj_stretch_lag(d, MDJ_WAY_CLOCK) : 0;
}

/* WHERE THE TRACK BEHIND A SLIP IS, by the ear, 32.32: the shadow, less what the stretcher holds of it. It ends with
 * the track, at the frame on which a deck stands that has played it through: there the slip comes back to, however long
 * it has lasted since, as on a CDJ (FINDINGS Addendum 107 §3g). With CONTINUE the next track is loaded then and plays
 * from its beginning; a CDJ's line runs on into that one (§5). The shadow itself is not stopped there, for REV's eight
 * beats are counted by it */
static inline int64_t mdj_slip_line(const mdj_deck_t *d) {
  return mdj_clock_within(&d->clk, d->slip_pos - mdj_stretch_held_lag(d));
}

/* is the music away from a track that still runs on behind it? The lamp of SLIP and the word on the screen say so. Once
 * that track has ended they do not, though the slip goes on: as on a CDJ (§3g) */
static inline int mdj_slip_away(const mdj_deck_t *d) {
  return d->slip && d->slipping && mdj_slip_line(d) < mdj_clock_end(&d->clk);
}

/* the frame that is heard: the clock's, less the lag. BEAT SYNC goes by it, so MASTER TEMPO and KEY SHIFT do not move
 * the beat. While a ramp is heard it is on the deck's line, a little before the ear (MDJ_WAY_LINE) */
__attribute__((noinline, unused)) static uint32_t mdj_deck_heard_pos(const mdj_deck_t *d) {
  const uint32_t pos = mdj_clock_frame(&d->clk);
  int64_t to = (d->clk.pos - (mdj_deck_on_stretch(d) ? mdj_stretch_lag(d, MDJ_WAY_LINE) : 0)) >> 32;
  /* (the clock has gone back. In a loop the place stays in the loop) */
  if (to > pos && mdj_deck_loops(d) && pos >= d->loop_in && pos < d->loop_out)
    to = mdj_loop_fold(to, d->loop_in, d->loop_out - d->loop_in);
  return to > 0 && to < (int64_t)d->clk.src_frames ? (uint32_t)to : pos;
}

/* the place that the screen and the jog's display show: the frame that is heard. The clock would not do: with the
 * stretcher in it stands, and then renders 65 to 70 ms at once, so a picture drawn by it would stand still one time in
 * four. What is pushed while the deck stands is silence, so after PAUSE the place comes to rest at the clock's. In a
 * loop it can be one of the passes before (mdj_loop_before). DECISIONS Q139 */
static inline uint32_t mdj_deck_shown_pos(const mdj_deck_t *d) {
  const uint32_t pos = mdj_clock_frame(&d->clk);
  if (!mdj_deck_on_stretch(d))
    return pos;
  int64_t to = (d->clk.pos - mdj_stretch_lag(d, MDJ_WAY_CLOCK)) >> 32;
  const int64_t in = d->loop_in, out = d->loop_out, began = d->loop_began;
  if (mdj_deck_loops(d) && out > in && pos >= began && pos <= mdj_loop_end(d)) {
    /* (at the loop's end the clock has not turned round yet) */
    if (to < began)
      to = mdj_loop_before(d, began - to);
    else if (to >= out && pos < out)
      to = mdj_loop_fold(to, in, out - in);
  }
  return to > 0 && to < (int64_t)d->clk.src_frames ? (uint32_t)to : pos;
}

/* ---- the render ---- */
static inline uint32_t mdj_deck_render_raw(mdj_deck_t *d, int16_t *out, uint32_t n);
static inline uint32_t mdj_deck_render_stretch(mdj_deck_t *d, int16_t *out, uint32_t n);

/* the nudge between two reads: the frames rendered since the last one are its clock. So it ends 28 ms after the counts
 * do, also when no read comes */
static inline void mdj_deck_nudge_now(mdj_deck_t *d) {
  if (d->nudge.n || d->nudge_q16)
    mdj_deck_nudge_eval(d, d->nudge.now + (int64_t)d->nudge_age * 1000000 / MDJ_OUT_RATE);
}

/* what a block begins with, before the track: CUE's fade, which takes the held value down over 16 frames (1 - S(k/16),
 * exactly, in Q15; S: mdj_deck_loops.h); the silence before PLAY is heard; the silence before the stutter. How many
 * frames that was */
static inline uint32_t mdj_stut_pre(mdj_deck_t *d, int16_t *out, uint32_t n) {
  uint32_t k = 0;
  /* (a deck that plays has none of the three) */
  if (!(d->stut_fade | d->stut_zero) && d->clk.playing)
    return 0;
  for (; k < n && d->stut_fade; k++, d->stut_fade--) {
    int32_t j = MDJ_STUT_FADE - d->stut_fade, g = 32768 - 384 * j * j + 16 * j * j * j;
    out[k * 2] = (int16_t)((d->stut_hold[0] * g) >> 15);
    out[k * 2 + 1] = (int16_t)((d->stut_hold[1] * g) >> 15);
  }
  for (; k < n && d->stut_zero; k++, d->stut_zero--)
    out[k * 2] = out[k * 2 + 1] = 0;
  if (mdj_stut_sounds(d))
    for (; k < n && d->stut_gap; k++, d->stut_gap--)
      out[k * 2] = out[k * 2 + 1] = 0;
  return k;
}

/* THE STUTTER: n frames of a deck that is paused in CDJ mode, as a CDJ-2000NXS2 gives them. They are the last 13/75 s
 * of the track before P, forwards, at the tempo, again and again, with hard seams. (At the clock's pitch, which
 * mdj_deck_render_stretch has set: MASTER TEMPO keeps the key.) What a pass has gone past P at its end, the next one
 * begins later, so the period is exact.
 * P can move meanwhile. Moved on, the pass plays on to it; moved back behind the place that is read, it ends at once.
 * In a fast turn forwards P runs away. Then, at the start of a step of 1/150 s, a reading place that is MDJ_STUT_FAR
 * such steps or more behind jumps MDJ_STUT_JUMP of them on.
 * It reads through a copy of the clock, for the deck's own stands at P. Before the track's start it is silent, and also
 * where the window does not have the frames (stut_miss). Nobody is asked to fetch those: the window is where P is.
 * DECISIONS Q243 */
__attribute__((noinline, unused)) static uint32_t mdj_stut_loop(mdj_deck_t *d, int16_t *out, uint32_t n) {
  /* h: a CD frame. L: what repeats. B: a step. F: a step less than the distance at which it jumps. r: the rate */
  int64_t P = d->clk.pos, h = ((int64_t)(d->rate ? d->rate : 44100) << 32) / 75, L = h * MDJ_STUT_CDFR, B = h >> 1,
          F = (int64_t)(MDJ_STUT_FAR - 1) * B, r = mdj_clock_frames(&d->clk, (int64_t)d->clk.pitch_q16 << 16);
  /* a new pause, or a relocation: a pass from its beginning */
  if (!d->stut_run || d->stut_gen != d->jump_gen) {
    d->stut_rh = P - L;
    d->stut_gen = d->jump_gen;
  }
  d->stut_run = 1;
  /* (slower than 1/64 it stands) */
  if (r < (int64_t)1 << 26) {
    memset(out, 0, (size_t)n * 4);
    return n;
  }
  mdj_clock_t c = d->clk;
  c.playing = 1;
  c.rate_q32 = r;
  c.edge = c.edge_in = 0;
  for (uint32_t done = 0, k; done < n; done += k) {
    int16_t *o = out + done * 2;
    /* the seam: the next pass */
    if (d->stut_rh >= P) {
      int64_t v = d->stut_rh - P;
      d->stut_rh = P - L + (v < r ? v : 0);
    } else {
      /* the jump: this frame is the first of a step. The place within the step is kept */
      int64_t g = P - d->stut_rh, q;
      if (g > F && (!(q = g % B) || B - q < r))
        d->stut_rh += (int64_t)MDJ_STUT_JUMP * B;
    }
    /* up to P; or, when it is far behind, to the start of the next step, where it is asked again */
    int64_t g = P - d->stut_rh, f = g > F ? ((g % B ? g % B : B) + r - 1) / r : (g + r - 1) / r;
    k = n - done;
    if (f < (int64_t)k)
      k = (uint32_t)f;
    if (d->stut_rh < (int64_t)1 << 32) {
      f = (((int64_t)1 << 32) - d->stut_rh + r - 1) / r;
      if (f < (int64_t)k)
        k = (uint32_t)f;
      memset(o, 0, (size_t)k * 4);
    } else {
      /* (past the track's end nothing is read: the clock takes the 4 taps there) */
      uint32_t ip = (uint32_t)(d->stut_rh >> 32), lo = ip > 8 ? ip - 8 : 0,
               hi = (uint32_t)((d->stut_rh + (int64_t)(k - 1) * r) >> 32) + 10, got = 0;
      if (hi > d->clk.src_frames)
        hi = d->clk.src_frames;
      if (!c.win || !mdj_pcm_holds || mdj_pcm_holds(c.win, lo, hi - lo)) {
        c.pos = d->stut_rh;
        got = mdj_clock_render(&c, o, k);
      }
      if (got < k) {
        memset(o + got * 2, 0, (size_t)(k - got) * 4);
        d->stut_miss += k - got;
      }
    }
    d->stut_rh += (int64_t)k * r;
  }
  d->clk.aa_bank = c.aa_bank;
  return n;
}

/* a block of output, or a part of one: what comes before the track, the track, and then the look whether the playhead
 * has come by an active loop */
static inline uint32_t mdj_deck_render_part(mdj_deck_t *d, int16_t *out, uint32_t n) {
  if (!mdj_deck_by_itself(d))
    d->strayed = 1;
  /* (rendered since PLAY, or not waiting for its start: BEAT SYNC does not time that any more) */
  if (!d->quiet)
    d->slip_at_play = 0;
  /* a deck that plays is not paused, nor on a cue point. (While PAUSE brakes, it is paused) */
  if (d->clk.playing && d->ramp_dir >= 0)
    d->stut = d->stut_cue = 0;
  /* the hand's brake is over with the hand. Under a hand on a deck that has stopped, it stands until the platter
   * turns */
  if (d->tb && !d->touched)
    d->tb = 0;
  else if (d->tb && !d->clk.playing)
    d->tb_q16 = 0;
  /* (no read for 120 ms: it stands) */
  if (d->coast && d->nudge_age > MDJ_COAST_NOREAD)
    mdj_coast_check(d, 1);
  mdj_deck_nudge_now(d);
  d->nudge_age = d->nudge_age > 0x7fffffffu - n ? 0x7fffffffu : d->nudge_age + n;
  if (d->search_step) {
    /* the steps of SEARCH that are still to be made; none on a deck that plays */
    if (d->clk.playing)
      d->search_step = 0;
    else if (mdj_pj_move(d, mdj_search_step(d, d->search_step))) {
      d->search_step = 0;
      d->pj_land = 1;
    }
  }
  /* SEARCH held: a deck that plays scans at once, a paused one after MDJ_SEARCH_HOLD */
  if (d->search_dir && !d->scan) {
    if (d->clk.playing || d->search_held >= MDJ_SEARCH_HOLD)
      d->scan = d->search_dir;
    else
      d->search_held += n;
  }
  const uint32_t p0 = mdj_pos(d);
  const uint32_t ends = mdj_stut_pre(d, out, n);                        /* CUE's fade, a silence */
  const uint32_t k = ends + mdj_quiet_pre(d, out + ends * 2, n - ends); /* the silence that BEAT SYNC has timed */
  /* (the deck stood all that time) */
  if (d->quiet_was)
    d->quiet_was = k;
  const uint32_t r = k + (k < n ? mdj_deck_render_stretch(d, out + k * 2, n - k) : 0);
  /* (what the DAC gets last: where frames are missing it gets silence) */
  if (n && r >= n) {
    d->last_out[0] = out[n * 2 - 2];
    d->last_out[1] = out[n * 2 - 1];
  } else
    d->last_out[0] = d->last_out[1] = 0;
  mdj_active_loop_check(d, p0);
  if (d->adjusts)
    mdj_adjust_waits(d, n);
  /* what held the slip has gone, and no key has said where the music goes on: from where it is */
  if (d->slipping && !mdj_slip_held(d))
    mdj_slip_over(d);
  return r;
}

/* ---- a jump that waits, in the render (mdj_jump_ask) ---- */
/* how many output frames from here is the jump to be made? At the first one at which the music has come there, by its
 * pace now (*pace). MDJ_NO_JUMP: none waits, or the music stands, with the fader at -100 %, and the jump with it */
static inline uint32_t mdj_jump_in(mdj_deck_t *d, int64_t *pace) {
  if (!mdj_jump_waits(d)) {
    /* (the deck was put elsewhere while SLIP's way back waited: nothing holds the slip any more, and the track is
     * there now) */
    mdj_jump_drop(d);
    mdj_turn_due(d);
    return MDJ_NO_JUMP;
  }
  mdj_deck_nudge_now(d);
  *pace = mdj_deck_pace(d);
  /* so many frames does the old sound need to come down to silence. The jump waits for that, though its moment may be
   * past by now, as the count was put right or the fader was moved. Cut short, the edge would be a click */
  const uint32_t edge = MDJ_SEAM - d->jump.down;
  if (d->jump.left <= 0)
    return edge;
  if (*pace <= 0)
    return MDJ_NO_JUMP;
  const uint64_t frames = ((uint64_t)d->jump.left + (uint64_t)*pace - 1) / (uint64_t)*pace;
  if (frames < edge)
    return edge;
  return frames < MDJ_NO_JUMP ? (uint32_t)frames : MDJ_NO_JUMP;
}

/* The jump comes `in` frames from here, within the next n and their edge. Is its sound there? For a loop far back, or a
 * cue that was just set, it may still be on its way from the stick. Then the jump comes at the next place in the beat,
 * for a gap in the sound would also put the deck off its beat. 1: it was put off. For three beats at most, as the stick
 * may be gone; and not with a hand on the platter, under which the deck will stand silent */
static inline int mdj_jump_put_off(mdj_deck_t *d, uint32_t n, uint32_t in) {
  /* (not yet; or the edge has begun; or three beats are over, in parts of one; or it needs none: REV's turn) */
  if (in >= n + MDJ_SEAM || d->jump.down || d->jump.hand || d->jump.put_off >= 3 << (d->quantize_beat & 3) ||
      !d->jump.sound)
    return 0;
  if (!d->clk.win || !mdj_pcm_next || mdj_jump_fetch(d))
    return 0;
  /* (the frame that is heard can be some frames beside the count: mdj_jump_measure) */
  const int64_t clear_of_it = (int64_t)MDJ_SEAM << 32;
  const int64_t after = mdj_jump_after(d, d->jump.left + clear_of_it);
  if (after < 0)
    return 0;
  d->jump.left += clear_of_it + after;
  d->jump.put_off++;
  mdj_jump_sound(d);
  return 1;
}

/* how far the music that is heard has gone in the track, the way that it goes, 32.32. (A loop's turn, or a relocation,
 * is no part of that) */
static inline int64_t mdj_deck_gone(const mdj_deck_t *d) {
  return mdj_deck_way(d) * (d->went - mdj_deck_stretch_lag(d));
}

/* With the stretcher in, the fader, a nudge and a step of the key are heard up to a tenth of a second later than the
 * pace says, and so is the end of REV or of SEARCH. So the music that was heard in the last `part` output frames,
 * `gone` by how far it went, is held against the count. When the two are three frames apart, the count is put right.
 * And once the clock, which is ahead of the ear, has come to the track's end, or back to its start, there is nothing to
 * measure */
static inline void mdj_jump_measure(mdj_deck_t *d, int64_t gone, uint32_t part, int64_t pace) {
  const int64_t frame = (int64_t)1 << 32;
  const uint32_t clock = mdj_clock_frame(&d->clk);
  const int stands = clock + 2 >= d->clk.src_frames || (d->reverse && clock <= 1);
  if (!mdj_deck_on_stretch(d) || stands)
    return;
  d->jump.drift += gone - part * pace;
  if (d->jump.drift < 3 * frame && d->jump.drift > -3 * frame)
    return;
  d->jump.left -= d->jump.drift;
  d->jump.drift = 0;
}

/* The next n frames are the last before the jump. How many of them come out of the sequence that the stretcher plays?
 * When that is played out, it would make a new one for the few that are left. With PITCH BEND or a key shift that costs
 * as much as the jump itself, and in the same block: the clock would have to render a tenth of a second. So those few
 * go straight on in the music instead (mdj_kl_tail). n: all of them come out of it, or a new one costs little, or there
 * is no other way. FINDINGS Addendum 107 §6 */
static inline uint32_t mdj_stretch_rest(const mdj_deck_t *d, uint32_t n) {
  const mdj_kl_t *b = &d->kl;
  const uint32_t rest = (uint32_t)b->ob_n;
  const int dear = mdj_deck_on_stretch(d) && rest < n && b->in_n < b->req;
  return dear && !b->beginning && n - rest <= (uint32_t)b->ovl ? rest : n;
}

/* a hand has been resting on the platter since before the jump, and holds the deck from here on: that stands at once,
 * silent. (No brake, for the platter has stood all the while) */
static inline void mdj_hand_holds(mdj_deck_t *d) {
  const int32_t brake = d->brake_frames;
  d->brake_frames = 0;
  mdj_jog(d, 0, 1000, 1);
  d->brake_frames = brake;
}

/* the jump that waited, now. `here`: where the music has come to, 32.32 */
static inline void mdj_jump_make(mdj_deck_t *d, int64_t pace, int64_t here) {
  /* so far is the music past the place: the press was a little late, or the edge needed its time, or the music was
   * quicker than its pace said. It goes that much further on into the target, and the beat runs on */
  const int64_t past = -d->jump.left;
  d->jump.on = past >= pace ? (uint32_t)((past + ((int64_t)1 << 31)) >> 32) : 0;
  const int what = d->jump.what, hand = d->jump.hand;
  const uint32_t at = d->jump.to + d->jump.on;
  mdj_jump_drop(d);
  switch (what) {
  case MDJ_JUMP_RELOOP:
    mdj_reloop_go(d, at);
    break;
  case MDJ_JUMP_BEATS:
    mdj_beat_jump_go(d, mdj_loop_turned(d, here >> 32), d->jump.beats);
    break;
  case MDJ_JUMP_SLIP:
    mdj_slip_comes_back(d);
    break;
  case MDJ_JUMP_TURN:
    mdj_turn_on_mark(d, here, past);
    break;
  default:
    mdj_hot_go(d, what - 1, at, d->jump.pad);
  }
  if (!mdj_jump_goes_back(what)) { /* (those two are no relocation for BEAT SYNC: mdj_slip_exit) */
    d->jump_kept_beat = 1;
    d->jump_soft = 1; /* (timed for the sound that is queued, and with a soft edge) */
  }
  if (hand)
    mdj_hand_holds(d);
  mdj_turn_due(d);
  d->jump.landed = mdj_deck_heard_pos(d);
}

/* THE EDGE of a jump that waited, and the one place that shapes it: n frames that the deck gives out, with the jump
 * `in` frames after the first of them. The old sound goes down over MDJ_SEAM frames to its last one, an exact zero, and
 * the new one comes up from its first: S(j/44) and S((i + 1)/44), as at a loop's turn (mdj_dip_apply).
 * A CDJ-2000NXS2 begins to fade only on the beat, and comes in 1.6 ms into the cue. That takes a kick's attack: 3 to 21
 * dB of it above 2 kHz, where this takes 0.5 to 4.5 (measured; FINDINGS Addendum 107 §6). When the jump is taken back,
 * the sound goes up again from where it is */
__attribute__((noinline, unused)) static void mdj_jump_edge(mdj_deck_t *d, int16_t *o, uint32_t n, uint32_t in) {
  uint32_t down = d->jump.down;
  if (!down && in >= n + MDJ_SEAM)
    return;
  for (uint32_t i = 0; i < n; i++, o += 2) {
    const uint32_t more = in - 1 - i; /* so many old frames come after this one */
    if (down)
      down--;
    if (more < MDJ_SEAM && down < MDJ_SEAM - more)
      down = MDJ_SEAM - more;
    if (!down)
      continue;
    const int32_t g = mdj_dip_sr((int64_t)(MDJ_SEAM - down) << 32, MDJ_SEAM, 0xffffffffu / MDJ_SEAM);
    o[0] = (int16_t)((o[0] * g) >> 15);
    o[1] = (int16_t)((o[1] * g) >> 15);
  }
  d->jump.down = (uint8_t)down;
  d->last_out[0] = o[-2]; /* (CUE's fade comes down from what was heard) */
  d->last_out[1] = o[-1];
}

/* a block of output while a jump waits, or its edge still sounds: in parts, with the jump between two of them, as a
 * key's would be between two blocks */
__attribute__((noinline, unused)) static uint32_t mdj_jump_render(mdj_deck_t *d, int16_t *out, uint32_t n) {
  uint32_t done = 0;
  int64_t here = MDJ_NOWHERE; /* where the music has come to, if the last frames went straight on without the clock */
  d->jump.at = MDJ_NO_JUMP;
  while (done < n) {
    int64_t pace = 0;
    uint32_t in = mdj_jump_in(d, &pace);
    if (mdj_jump_put_off(d, n - done, in))
      in = mdj_jump_in(d, &pace);
    if (!in) {
      mdj_jump_make(d, pace, here == MDJ_NOWHERE ? mdj_deck_heard_fx(d) : here);
      d->jump.at = done;
      continue;
    }
    int16_t *const o = out + done * 2;
    uint32_t part = in < n - done ? in : n - done;
    if (part == in) {
      const uint32_t rest = mdj_stretch_rest(d, part);
      d->jump.straight = !rest;
      if (rest)
        part = rest;
    }
    const int64_t from = mdj_deck_heard_fx(d), gone = mdj_deck_gone(d);
    const uint32_t got = mdj_deck_render_part(d, o, part);
    if (got < part)
      memset(o + got * 2, 0, (size_t)(part - got) * 4);
    mdj_jump_edge(d, o, part, in);
    d->jump.left -= part * pace;
    if (d->jump.straight) {
      const int64_t on = mdj_deck_way(d) * (part * pace);
      here = from + on;
      d->clk.pos += on;
      if (d->slipping)
        mdj_slip_runs_on(d, part);
    } else
      mdj_jump_measure(d, mdj_deck_gone(d) - gone, part, pace);
    d->jump.straight = 0;
    if (d->clk.ended && in != MDJ_NO_JUMP) {
      /* (the track is over before the jump comes: silence until then, and it does come) */
      d->clk.ended = 0;
      d->clk.playing = 1;
    }
    done += part;
  }
  /* (once more after a jump: that render says that it made none) */
  d->jump.busy = d->jump.what != MDJ_JUMP_NONE || d->jump.down || d->jump.at != MDJ_NO_JUMP;
  /* the decoder is to have its sound ready */
  if (d->clk.win && mdj_pcm_next) {
    if (d->jump.what != MDJ_JUMP_NONE)
      mdj_jump_fetch(d);
    else
      mdj_pcm_next(d->clk.win, 0, 0);
  }
  return n;
}

/* does the cue of a button that is held in SLIP come to its end in this block of n frames, or just behind it? Then the
 * finger counts no more, and the deck is back on its track there, to the output frame. Only now, so that no key finds a
 * jump that waits before. Not while something else moves the music: a hand, SEARCH, REV. The place counts, so when the
 * hand has gone the cue ends where it always does, as on a CDJ */
__attribute__((noinline, unused)) static void mdj_pad_lets_go(mdj_deck_t *d, uint32_t n) {
  if (d->jump.what != MDJ_JUMP_NONE || !mdj_deck_runs(d))
    return;
  const int64_t left = ((int64_t)d->slip_pad_end << 32) - mdj_deck_heard_fx(d);
  if (left > (int64_t)(n + MDJ_SEAM) * mdj_deck_pace(d))
    return;
  d->slip_pad = 0;
  /* (a loop that was set in it runs on) */
  if (mdj_slip_held(d))
    return;
  mdj_jump_back_in(d, MDJ_JUMP_SLIP, left);
  if (d->pad_sound)
    d->jump.sound = d->pad_sound;
}

/* THE SOUND FOR THAT WAY BACK is asked for while the held cue plays, as for a jump that waits. A cue a long way off
 * takes the window with it: asked for in the last block, the track's sound would not be there, and the deck on its
 * track a beat late (mdj_jump_put_off). Asked anew when the place has moved: BEAT SYNC can put the track on its beat */
__attribute__((noinline, unused)) static void mdj_pad_fetches(mdj_deck_t *d) {
  /* (a jump that waits asks for its own) */
  if (!d->clk.win || !mdj_pcm_next || d->jump.busy) {
    d->pad_sound = 0;
    return;
  }
  if (!d->slip_pad || !mdj_deck_runs(d)) {
    if (d->pad_sound)
      mdj_pcm_next(d->clk.win, 0, 0);
    d->pad_sound = 0;
    return;
  }
  /* (as in mdj_jump_sound) */
  const int64_t left = ((int64_t)d->slip_pad_end << 32) - mdj_deck_heard_fx(d), lead = mdj_slip_lead(d);
  const int64_t at = ((d->slip_pos + left - mdj_stretch_held_lag(d)) >> 32) - lead, moved = at - d->pad_sound;
  if (!d->pad_sound || moved > lead / 2 || moved < -lead / 2)
    d->pad_sound = at > 1 ? (uint32_t)at : 1;
  mdj_pcm_next(d->clk.win, d->pad_sound, (uint32_t)lead);
}

/* is REV over in this block of n frames, or just behind it (MDJ_REV_BEATS)? Then its key is off, and the deck turns
 * round there, to the output frame: it is back on its track, or plays on forwards in the loop, or the hot cue, that
 * holds it. While a hand or SEARCH moves the music that waits until they are gone. In SLIP PAUSE nothing is heard of
 * it */
__attribute__((noinline, unused)) static void mdj_rev_lets_go(mdj_deck_t *d, uint32_t n) {
  const int64_t line = d->slip_pos - mdj_stretch_held_lag(d);
  if (d->rev_end == MDJ_NOWHERE)
    mdj_rev_counts(d, line);
  const int64_t left = d->rev_end - line;
  if (!d->rev_asked || mdj_deck_held(d) || d->scan || left > (int64_t)(n + MDJ_SEAM) * mdj_deck_pace(d))
    return;
  d->rev_asked = 0;
  /* (the music goes as far backwards until then as the track does forwards) */
  if (mdj_deck_runs_on(d))
    mdj_jump_back_in(d, mdj_rev_slips(d) ? MDJ_JUMP_SLIP : MDJ_JUMP_TURN, left > 0 ? left : 0);
}

/* a block of output: what the audio thread takes every period */
static inline uint32_t mdj_deck_render(mdj_deck_t *d, int16_t *out, uint32_t n) {
  if (d->reverse && d->slipping)
    mdj_rev_lets_go(d, n);
  if (d->slip_pad)
    mdj_pad_lets_go(d, n);
  mdj_turn_due(d);
  const uint32_t r = d->jump.busy ? mdj_jump_render(d, out, n) : mdj_deck_render_part(d, out, n);
  if (d->slip_pad || d->pad_sound)
    mdj_pad_fetches(d);
  return r;
}

/* has the stretcher nothing left but silence? What it still has to read was pushed behind the track's last frame,
 * and what is left of its sequence, and the end over which the next one fades in, are zeros. It would give zeros for
 * ever */
static inline int mdj_kl_quiet(const mdj_deck_t *d) {
  const mdj_kl_t *b = &d->kl;
  if (b->in_abs < d->kl_real_end)
    return 0;
  const int16_t *o = b->ob + (size_t)b->ob_beg * 2;
  for (int i = 0; i < b->ob_n * 2; i++)
    if (o[i])
      return 0;
  for (int i = 0; i < b->ovl * 2; i++)
    if (b->mid[i])
      return 0;
  return 1;
}

static inline uint32_t mdj_deck_render_stretch(mdj_deck_t *d, int16_t *out, uint32_t n) {
  /* (the stutter is over: what the stretcher holds of it goes, in a hard cut) */
  if (d->kl_stut && !mdj_stut_sounds(d))
    mdj_stretch_restart(d);
  if (!mdj_deck_on_stretch(d)) {
    /* straight from the clock */
    return mdj_deck_render_raw(d, out, n);
  }
  /* A paused deck: the stretcher plays out what was rendered before, and then stands, empty. To feed it with silence
   * would cost 30 M instructions a second, 11 % of the core, and PLAY would first play the 95 ms of it that it holds.
   * When the deck renders again (PLAY, a scan), it begins afresh at the clock and is heard from the first period on.
   * Not in SLIP PAUSE: the shadow runs on there, and counts what goes into the stretcher. DECISIONS Q140 */
  if (!d->clk.playing && !d->scan && !d->slip_paused && !mdj_stut_sounds(d)) {
    /* (nor with the stutter, which goes through it like the track) */
    if (!d->kl_idle && mdj_kl_quiet(d)) {
      mdj_stretch_restart(d);
      d->kl_idle = 1;
    }
    /* (it stands. The clock is still asked, for the window's sake and the jog's) */
    if (d->kl_idle) {
      mdj_deck_render_raw(d, out, n);
      memset(out, 0, (size_t)n * 4);
      return n;
    }
  }
  d->kl_idle = 0;
  /* Who makes what. MASTER TEMPO: the clock reads at 1.0, and the stretcher takes `pitch` frames for one of output. A
   * nudge is in the stretcher's tempo, so that the key stays. PITCH BEND is in the clock.
   * KEY SHIFT by k = 2^(n/12): the clock reads k times as fast, which shifts the key, and the stretcher takes the tempo
   * back. So with MASTER TEMPO the clock goes at k and the stretcher at pitch / k. Without it the fader's pitch is
   * heard, as on a record: the clock goes at pitch x k and the stretcher at 1 / k */
  int32_t pitch = d->clk.pitch_q16;
  int32_t rclk = mdj_stretch_clock(d);
  /* (SEARCH has no nudge) */
  int32_t nk = d->master_tempo && !d->scan ? d->nudge_q16 : 0;
  const int64_t tempo = (int64_t)pitch * (65536 + nk); /* the tempo that is wanted, Q32 */
  int32_t stretch = (int32_t)(tempo / rclk);
  /* Slower than a tenth the stretcher cannot go. For the rest the clock slows down, to a stand, and takes the key with
   * it. (Held at a tenth, a deck with its fader at -100 % would creep on under a BPM of 0.00) */
  if (stretch < MDJ_KL_TEMPO_MIN) {
    stretch = MDJ_KL_TEMPO_MIN;
    rclk = (int32_t)(tempo / MDJ_KL_TEMPO_MIN);
  }
  d->clk.pitch_q16 = rclk;
  mdj_kl_set_tempo_q16(&d->kl, stretch);
  uint32_t done = 0;
  /* the last frames before a jump (mdj_jump_render) */
  if (d->jump.straight)
    done = (uint32_t)mdj_kl_tail(&d->kl, out, (int)n);
  else
    /* (each pull also makes its share of the search for the next sequence: mdj_keylock.h) */
    while (done < n) {
      int need;
      while ((need = mdj_kl_need(&d->kl)) > 0) {
        if (need > MDJ_KL_MAX_PUSH)
          need = MDJ_KL_MAX_PUSH;
        const int64_t before = d->went;
        const int ramps = d->ramp_dir;
        uint32_t got = mdj_deck_render_raw(d, d->kl_src, (uint32_t)need);
        int z = !got;
        if (z) {
          memset(d->kl_src, 0, (size_t)need * 4);
          got = (uint32_t)need;
        }
        /* (SLIP PAUSE's brake has come to its end in the middle of this. The shadow has counted all that was asked for,
         * and the rest of it is asked for again: it counts then) */
        if (got < (uint32_t)need && d->slipping)
          d->slip_pos -= mdj_slip_rate(d) * (need - (int)got);
        /* (the stutter is not the track either) */
        if (d->stut_out) {
          z = 1;
          d->kl_stut = 1;
        }
        /* (there is always room. If not, the block would end short, and not spin here) */
        if (!mdj_kl_push(&d->kl, d->kl_src, (int)got))
          break;
        /* how far the track went in it (mdj_kl_ahead) */
        const int64_t clock = (d->went - before) / (int64_t)got, at_tempo = (int64_t)rclk * d->clk.base_q16;
        const int64_t went[MDJ_WAYS] = {clock, d->slipping ? mdj_slip_rate(d) : clock, ramps && !z ? at_tempo : clock};
        mdj_kl_run_add(d, mdj_kl_avail(&d->kl), went);
        if (!z)
          d->kl_real_end = mdj_kl_avail(&d->kl);
      }
      int got = mdj_kl_pull(&d->kl, out + done * 2, (int)(n - done));
      if (!got)
        break;
      done += (uint32_t)got;
    }
  d->clk.pitch_q16 = pitch;
  mdj_clock_update_rate(&d->clk);
  return done;
}

/* The deck has come back to the track's first frame, by SEARCH, REV or a hand, and goes no further: it is silent. The
 * clock alone would give that frame once more in each block, and a track that begins loud would buzz. (A loop that
 * begins there turns round instead) */
static inline int mdj_held_at_start(const mdj_deck_t *d) {
  const int turns = mdj_deck_loops(d) && d->loop_in <= 1;
  return d->clk.rate_q32 < 0 && d->clk.pos <= (int64_t)1 << 32 && !turns;
}

/* In front of its track the deck has come to the track's END, `gone` frames into this block. The music is back where
 * the track would have been, at once, with the finger still on the button, as on a CDJ; the deck neither stops nor goes
 * on to the next track. In SLIP PAUSE it is silent again. 1: the block goes on from there. 0: it does not, or the track
 * itself has ended */
static inline int mdj_slip_from_the_end(mdj_deck_t *d, uint32_t gone) {
  if (!d->slipping)
    return 0;
  const int64_t first = (int64_t)1 << 32, line = d->slip_pos + mdj_slip_rate(d) * gone;
  /* (a start that BEAT SYNC has timed can put the line before the first frame: mdj_slip_sets_out. From there the clock
   * would come to nothing on a track of a frame or two, and the render to no end) */
  const int64_t track = line < first ? first : line;
  if ((track >> 32) + 2 >= d->clk.src_frames)
    return 0;
  d->clk.ended = 0;
  d->loop_active = 0;
  if (d->slip_paused)
    return 0;
  d->clk.playing = 1;
  d->sc_grab_pos += track - d->clk.pos; /* (a hand goes on from there, and holds the slip) */
  d->clk.pos = track;
  d->slip_pad = 0;
  if (d->ramp_dir > 0)
    mdj_ramp_end(d);
  mdj_dip_fade_in(d);
  return 1;
}

/* n frames from the clock, for the DAC or for the stretcher: how many there are. The clock runs on, or stands (the
 * stutter), and the shadow with it or by itself */
static inline uint32_t mdj_deck_render_raw(mdj_deck_t *d, int16_t *out, uint32_t n) {
  /* (asked before anything here moves the deck: for the track's end, below) */
  int stopped = mdj_deck_stopped(d), had_ended = d->clk.ended, at_end = mdj_deck_at_end(d);
  /* the frame search is over: the deck plays, or a hand, SEARCH or a relocation has come */
  if (d->pj && !mdj_pj_on(d))
    d->pj = 0;
  int pj = d->pj, pj_still = 0;
  if (pj) {
    /* it is there, or 1 s has passed (the window may have nothing there): it stands, and its sound fades out */
    int64_t e = d->pj_target - d->clk.pos;
    if (e < 0)
      e = -e;
    pj_still = e < ((int64_t)1 << 32) || d->pj_idle >= MDJ_PJ_GIVEUP;
    /* (less than a frame is left: exactly there) */
    if (e < ((int64_t)1 << 32))
      d->clk.pos = d->pj_target;
  }
  int ramping = d->ramp_dir || d->tb;
  /* (a step of a ramp is as long as the piece for which it is made: below) */
  mdj_jog_apply(d, ramping && n > 64 ? 64 : n);
  if (d->clk.win && mdj_pcm_hint) {
    /* the window is told where the playhead is and which loop's start has to stay ... */
    uint32_t pin = mdj_deck_loops(d) ? d->loop_in : 0xffffffffu;
    uint32_t sh = 0xffffffffu;
    if (d->slip && d->slipping) {
      /* ... and where SLIP comes back: with the stretcher in, that is its look-ahead before the shadow
       * (mdj_slip_exit) */
      const int64_t back = (d->slip_pos - mdj_stretch_held_lag(d)) >> 32;
      sh = back > 0 ? (uint32_t)back : 0;
      if (sh < pin)
        pin = sh;
    }
    mdj_pcm_hint(d->clk.win, mdj_pos(d), pin);
    if (mdj_pcm_shadow)
      mdj_pcm_shadow(d->clk.win, sh);
  }
  int was_playing = d->clk.playing;
  /* a hand, SEARCH and the frame search are heard on a paused deck as well */
  int force = (mdj_deck_held(d) || d->scan || pj) && !d->clk.playing;
  if (force)
    d->clk.playing = 1;
  uint32_t done = 0;
  /* What the dip has begun ends with a relocation, and with REV: a hard cut. And a deck that does not play drops a jump
   * or a fade-in that was not finished: after PLAY it would come out of its place */
  if (d->dip_gen != d->jump_gen || d->reverse) {
    d->dip_hold = d->dip_zero = d->dip_hlen = d->dip_pre = 0;
    d->dip_in = d->dip_first = 0;
    d->dip_gen = d->jump_gen;
  }
  if (!was_playing && !force)
    d->dip_hlen = d->dip_hold = d->dip_zero = d->dip_pre = d->dip_in = 0;
  /* paused in CDJ mode: the stutter, while the clock stands at P */
  if ((d->stut_out = (uint8_t)(!force && mdj_stut_sounds(d))))
    done = mdj_stut_loop(d, out, n);
  else
    d->stut_run = 0;
  while (done < n) {
    uint32_t chunk = n - done;
    /* (a ramp goes by steps of 64 frames, 1.5 ms) */
    if (ramping) {
      if (chunk > 64)
        chunk = 64;
      if (done)
        mdj_jog_apply(d, chunk);
      if (!d->clk.playing && !force)
        break;
    }
    if (d->dip_hlen) {
      /* a jump as the CDJ makes it (mdj_dip_jump), up to its fade-in */
      /* (paused meanwhile, or a hand is on the platter: dropped) */
      if (!was_playing || mdj_deck_held(d)) {
        d->dip_hlen = d->dip_hold = d->dip_zero = d->dip_pre = 0;
      } else if (d->dip_pre) {
        /* a loop was made shorter: first the track itself fades, S(j/44) from j = 43 down. The dip of the loop's old
         * end goes into that where it runs already, and past that end it is silent. Then the clock goes where it is to
         * land, and the last value is held */
        uint32_t k = chunk < d->dip_pre ? chunk : d->dip_pre, rcp = 0xffffffffu / 44u, orc = 0;
        int16_t *o = out + done * 2;
        int64_t q = d->clk.pos, r = d->clk.rate_q32;
        int dn = MDJ_DIP_N(d->rate ? d->rate : 44100u);
        if (dn < 1)
          dn = 1;
        if (dn > 255)
          dn = 255;
        uint32_t got = mdj_clock_render(&d->clk, o, k);
        /* (the loop ends where the track does, and it is the loop that goes on) */
        if (d->clk.ended && !had_ended) {
          d->clk.ended = 0;
          d->clk.playing = 1;
        }
        d->went += d->clk.pos - q;
        for (uint32_t i = 0; i < got; i++, q += r) {
          int j = 43 - (MDJ_DIP_PRE - d->dip_pre) - (int)i;
          int32_t g = mdj_dip_sr((int64_t)j << 32, 44, rcp);
          if (d->dip_oz && r > 0) {
            int64_t x = d->dip_oz - q;
            if (x <= 0)
              g = 0;
            else if (x < ((int64_t)dn << 32)) {
              /* (a division only where it is needed) */
              if (!orc)
                orc = 0xffffffffu / (uint32_t)dn;
              g = (int32_t)(((int64_t)g * mdj_dip_sr(x, dn, orc)) >> 15);
            }
          }
          o[i * 2] = (int16_t)((o[i * 2] * g) >> 15);
          o[i * 2 + 1] = (int16_t)((o[i * 2 + 1] * g) >> 15);
        }
        if (got) {
          d->raw_last[0] = o[got * 2 - 2];
          d->raw_last[1] = o[got * 2 - 1];
        }
        /* (the track's end, or the window has nothing: held from what was played) */
        d->dip_pre = got < k ? 0 : (uint8_t)(d->dip_pre - k);
        if (!d->dip_pre) {
          int64_t to = d->dip_land;
          d->dip_v[0] = d->raw_last[0];
          d->dip_v[1] = d->raw_last[1];
          if (to == MDJ_DIP_PHASE) {
            /* in phase: where the track will be when it fades in, after the hold and the silence, by the loop as it is
             * now */
            to = d->clk.pos + (d->clk.rate_q32 > 0 ? (int64_t)(d->dip_hold + d->dip_zero) * d->clk.rate_q32 : 0);
            if (mdj_deck_loops(d)) {
              const int64_t begin = (int64_t)d->loop_in << 32, end = (int64_t)d->loop_out << 32;
              if (end > begin && to >= end)
                to = mdj_loop_fold(to, begin, end - begin);
            }
          }
          d->loop_from = mdj_pos(d); /* (what is still to be heard then is the music up to here: mdj_loop_before) */
          d->loop_began = d->loop_in;
          d->sc_grab_pos += to - d->clk.pos;
          d->clk.pos = to;
        }
        done += got;
        if (!got && !d->dip_hold)
          d->dip_hlen = 0;
        continue;
      } else {
        /* the last value held and faded, then the silence (with one division for all of it) */
        uint32_t k = 0, rcp = 0xffffffffu / (uint32_t)d->dip_hlen;
        int16_t *o = out + done * 2;
        for (; k < chunk && d->dip_hold; k++, d->dip_hold--) {
          int32_t g = 32768 - mdj_dip_sr((int64_t)(d->dip_hlen - d->dip_hold) << 32, d->dip_hlen, rcp);
          o[k * 2] = (int16_t)((d->dip_v[0] * g) >> 15);
          o[k * 2 + 1] = (int16_t)((d->dip_v[1] * g) >> 15);
        }
        for (; k < chunk && d->dip_zero; k++, d->dip_zero--)
          o[k * 2] = o[k * 2 + 1] = 0;
        /* (SLIP comes back: the clock runs on, to where the track would have been. In a loop's jump it has been put to
         * where the track goes on; the beat runs on meanwhile) */
        if (d->dip_adv && d->clk.rate_q32 > 0)
          d->clk.pos += (int64_t)k * d->clk.rate_q32;
        d->went += (int64_t)k * d->clk.rate_q32;
        /* over: the track fades in from where the clock is */
        if (!d->dip_hold && !d->dip_zero) {
          d->dip_hlen = 0;
          d->dip_in = 1;
          d->dip_land = d->clk.pos;
        }
        done += k;
        continue;
      }
    }
    int64_t zfx = INT64_MIN; /* the loop's silent frame, 32.32. INT64_MIN: no dip here */
    if (mdj_deck_loops(d)) {
      int64_t out_fx = (int64_t)d->loop_out << 32, in_fx = (int64_t)d->loop_in << 32, len_fx = out_fx - in_fx;
      if (d->loop_last) {
        /* made shorter behind the playhead: this pass ends later, unless the playhead is inside the loop again */
        if (d->clk.pos < mdj_loop_turns_near(d))
          d->loop_last = 0;
        else
          out_fx = (int64_t)d->loop_last << 32;
      }
      /* A playhead more than a loop's length outside has been moved there. It leaves the loop, whose ends stay for
       * RELOOP: to bring it back by a length a block would ask the window to come each time. But a loop that was just
       * set where the playhead stands does begin, from however far (mdj_loop_here) */
      const int here = d->loop_at == d->clk.pos;
      d->loop_at = MDJ_NOWHERE;
      /* and so does one that begins a little further on (mdj_loop_arm): the music plays into it, however short it is.
       * That holds also after a relocation to within a beat before it, as a start in phase with SYNC makes one */
      int pend =
          d->loop_pend == d->loop_in && d->clk.pos < in_fx && in_fx - d->clk.pos <= ((int64_t)d->loop_pend_max << 32);
      /* (it is there, or the playhead went more than a beat back: an ordinary loop from here on) */
      if (!pend)
        d->loop_pend = MDJ_NOCUE;
      if (len_fx <= 0 || (!pend && !here && (d->clk.pos - out_fx >= len_fx || in_fx - d->clk.pos > len_fx))) {
        d->loop_active = 0;
      } else {
        const int dips = mdj_dip_loop(d);
        int64_t before = d->clk.pos;
        int dip = dips && d->clk.rate_q32 > 0, jmp = 0;
        if (d->clk.pos >= out_fx) {
          int64_t ov = d->clk.pos - out_fx;
          /* (several lengths past the end: the place in the loop is kept) */
          if (ov >= len_fx)
            ov %= len_fx;
          if (d->dip_first && d->clk.rate_q32 > 0 && was_playing && !mdj_deck_held(d)) {
            /* the first turn after LOOP OUT with the playhead past the end: at once, with the CDJ's jump. The frame
             * that plays is held and faded over 43, 2 of silence follow, and the loop fades in from 33 of the 44 frames
             * in its first millisecond on. How far the playhead was past the end is added: less than a frame without
             * QUANTIZE; with it that keeps the place in the beat. Loops too short for a dip have this too, as the CDJ's
             * did at all 15 lengths that were measured. Their later turns are hard */
            if (done) {
              d->raw_last[0] = out[done * 2 - 2];
              d->raw_last[1] = out[done * 2 - 1];
            }
            int64_t land = in_fx + ov + ((((int64_t)33 * MDJ_DIP_N(d->rate ? d->rate : 44100u)) << 32) / 44);
            if (land >= out_fx)
              land = in_fx + (land - in_fx) % len_fx;
            mdj_dip_jump(d, 44, 2, 0);
            d->clk.pos = land;
            jmp = 1;
          } else {
            /* the turn, to the fraction of a frame, and so without a seam at any rate; and the next pass fades in. (A
             * loop too short to dip ends a jump's fade-in here) */
            d->clk.pos = in_fx + ov;
            d->dip_in = (uint8_t)dip;
            if (dip)
              d->dip_land = in_fx;
          }
          d->dip_first = 0;
          if (d->loop_last) {
            d->loop_ran = d->loop_from = d->loop_last;
            d->loop_since = 0;
            d->loop_last = 0;
            out_fx = in_fx + len_fx;
          } else if (d->loop_since < UINT8_MAX)
            d->loop_since++;
        } else if (!pend && d->clk.pos < in_fx)
          /* REV: from the start to the end, and several lengths before the start to the same place in the loop */
          d->clk.pos = d->clk.rate_q32 < 0 ? mdj_loop_fold(d->clk.pos, in_fx, len_fx) : in_fx;
        if (d->clk.pos != before)
          d->loop_began = d->loop_in;
        /* (that was no hand: the scratch goes on from there. In a loop shorter than half a turn it would else run
         * away) */
        d->sc_grab_pos += d->clk.pos - before;
        /* (and so does the frame search's target) */
        if (pj)
          d->pj_target += d->clk.pos - before;
        /* (the hold and its fade come first: above) */
        if (jmp)
          continue;
        /* just as many frames as stay inside the loop */
        int64_t r = d->clk.rate_q32;
        if (r > 0) {
          int64_t rem = out_fx - d->clk.pos;
          uint64_t to_out = (uint64_t)((rem + r - 1) / r);
          if (to_out < chunk)
            chunk = (uint32_t)(to_out ? to_out : 1);
        } else if (r < 0) {
          int64_t rem = d->clk.pos - in_fx;
          uint64_t to_in = (uint64_t)((rem - r) / (-r));
          if (to_in < chunk)
            chunk = (uint32_t)(to_in ? to_in : 1);
        }
        if (dips)
          zfx = out_fx - ((int64_t)1 << 32);
      }
    }
    const int held = mdj_held_at_start(d);
    if (held)
      d->clk.pos = (int64_t)1 << 32;
    int64_t p_before = d->clk.pos;
    uint32_t got = chunk;
    if (held)
      memset(out + done * 2, 0, (size_t)chunk * 4);
    else
      got = mdj_clock_render(&d->clk, out + done * 2, chunk);
    d->went += d->clk.pos - p_before;
    /* the dip at the loop's turn */
    if (got && d->clk.rate_q32 > 0 && (zfx != INT64_MIN || d->dip_in))
      mdj_dip_apply(d, out + done * 2, got, p_before, d->clk.rate_q32, zfx);
    if (was_playing && d->clk.ended && !had_ended && mdj_slip_from_the_end(d, done + got)) {
      done += got;
      continue;
    }
    /* the clock could not follow the hand: that counts anew from there, and does not chase it (mdj_jog) */
    if ((d->touched || d->coast) && d->scratch_model &&
        (got < chunk || (d->clk.pos == p_before && d->clk.rate_q32 != 0)))
      d->sc_stalled = 1;
    if (!got) {
      if (force)
        d->clk.playing = was_playing;
      memset(out + done * 2, 0, (n - done) * 4);
      break;
    }
    done += got;
    /* (the clock stopped in the middle, at the track's end or where the window has nothing. Asked again there, it would
     * only miss again, and one silence would count as two) */
    if (got < chunk) {
      memset(out + done * 2, 0, (n - done) * 4);
      break;
    }
  }
  /* (what a jump holds; silence where the deck stood) */
  if (d->stut_out || !done || !was_playing) {
    d->raw_last[0] = d->raw_last[1] = 0;
  } else {
    d->raw_last[0] = out[done * 2 - 2];
    d->raw_last[1] = out[done * 2 - 1];
  }
  /* The track ended in this render. Had the DJ stopped the deck by then? It was braking after PAUSE, or in a preview,
   * or paused and moved here by a hand or SEARCH. PLAY MODE's CONTINUE does not go on from such an end
   * (app_track_ended). Asked once, for from the end on no deck plays. FINDINGS Addendum 100 §17. (A hand that lies on
   * a deck at its end, or pushes it, ends nothing anew) */
  if (d->clk.ended && !had_ended && at_end)
    d->clk.ended = 0;
  else if (d->clk.ended && !had_ended)
    d->end_stopped = stopped;
  if (force)
    d->clk.playing = was_playing;
  /* (at the track's end the clock has stopped by itself) */
  if (was_playing && !d->clk.playing)
    mdj_deck_stop(d, MDJ_STANDS_HERE);
  if (pj) {
    int32_t g = d->pj_gain;
    for (uint32_t i = 0; i < n; i++) {
      g = pj_still ? (g > MDJ_PJ_FADE_OUT ? g - MDJ_PJ_FADE_OUT : 0)
                   : (g < 32768 - MDJ_PJ_FADE_IN ? g + MDJ_PJ_FADE_IN : 32768);
      /* (over the whole block: where the window has nothing it still has to fade out, and to end) */
      if (i < done) {
        out[i * 2] = (int16_t)((out[i * 2] * g) >> 15);
        out[i * 2 + 1] = (int16_t)((out[i * 2 + 1] * g) >> 15);
      }
    }
    d->pj_gain = g;
    d->pj_idle = d->pj_idle > 0xffffffffu - n ? 0xffffffffu : d->pj_idle + n;
    /* faded out, and no count for 100 ms: an ordinary paused deck */
    if (pj_still && !g && d->pj_idle >= MDJ_PJ_HOLD)
      d->pj = 0;
  }
  /* the shadow: while the deck is elsewhere it runs on at the tempo, as long as the deck plays, SLIP PAUSE lasts, or
   * the deck waits for the beat after that (mdj_slip_waits), and stands in a plain pause. Else it goes with the clock,
   * wherever that is put */
  if (d->slip) {
    if (d->slipping) {
      if (d->clk.playing || d->slip_paused || mdj_slip_waits(d))
        mdj_slip_runs_on(d, n);
    } else
      d->slip_pos = d->clk.pos;
  }
  return done;
}

/* SLIP comes back: the deck goes to the shadow, where the track would have been */
__attribute__((noinline, unused)) static void mdj_slip_exit(mdj_deck_t *d) {
  if (d->slip && d->slipping) {
    /* (jump_gen does not move. The shadow counts what was rendered, so if the audio thread took back what is queued,
     * this would land too early) */
    /* (what is heard is the stretcher's look-ahead behind the clock, so the deck lands that much before the shadow) */
    const int64_t to = mdj_slip_line(d);
    /* (that was no hand: the scratch goes on from there) */
    d->sc_grab_pos += to - d->clk.pos;
    d->clk.pos = to;
    d->slipping = 0;
    d->slip_pad = 0;
    /* (a spin-up in front of the track is over) */
    if (d->ramp_dir > 0)
      mdj_ramp_end(d);
    mdj_stretch_restart(d); /* (what it holds is from before) */
    mdj_jump_moved(d);
  }
  /* (with that SLIP PAUSE is over too, or the next PLAY would do nothing) */
  d->slip_paused = 0;
}
