/* mdj_deck_beat.h — where a frame stands in the beat, loops counted in beats, and a jump that waits for its place in
 * the beat. A piece of mdj_deck.h, which alone includes it. */

/* where QUANTIZE puts a place: the beat nearest to `frame`, or the nearest half, quarter or eighth of one. With
 * QUANTIZE off, or without a beat grid, the frame itself */
__attribute__((noinline, unused)) static uint32_t mdj_snap(mdj_deck_t *d, uint32_t frame) {
  const uint32_t end = (uint32_t)(mdj_clock_end(&d->clk) >> 32);
  if (frame > end) /* (a fast step can take the deck a little past the track's end) */
    frame = end;
  if (!d->quantize || !d->grid.n)
    return frame;
  /* Behind the grid's last beat there is none: as far as that one reaches a place goes back to it, or to a part of it,
   * and further on it stays where the key was pressed. As on a CDJ (FINDINGS Addendum 107 §3g) */
  const mdj_beat_t *last = &d->grid.b[d->grid.n - 1];
  const uint32_t past = frame > last->frame ? frame - last->frame : 0;
  if (past && past >= mdj_grid_beatlen(last, d->rate))
    return frame;
  /* the two beats around it. One that begins before the file does has no place for a cue: the next one then. Nor has
   * one behind the track's end, where the file has become shorter: the one before it */
  int64_t prev = mdj_grid_prev_beat(&d->grid, frame, d->rate), next = mdj_grid_next_beat(&d->grid, frame, d->rate);
  if (prev > frame)
    prev = frame;
  if (next < frame)
    next = frame;
  if (d->quantize_beat > 0 && next > prev) { /* a part of a beat */
    const int64_t beat = next - prev, n = 1 << (d->quantize_beat & 3);
    int64_t k = (2 * n * (frame - prev) + beat) / (2 * beat);
    /* (before the start of the file; behind the track's end, or on a beat that the grid has not got) */
    if (prev + k * beat / n < 0)
      k++;
    if (prev + k * beat / n > end || (past && k == n))
      k--;
    /* the last part's end is the next beat itself, to the frame: a point pressed before a beat and one pressed after it
     * are the same one */
    const int64_t r = prev + k * beat / n;
    return r < 1 ? 1 : (uint32_t)r;
  }
  int64_t r = prev >= 0 && (frame - prev <= next - frame || next > end || past) ? prev : next;
  return r < 1 ? 1 : (uint32_t)r;
}

/* ---- the place in the beat ---- */
/* a beat: its first frame (below 0: before the start of the file), its length */
typedef struct {
  int64_t at, len;
} mdj_beatspan_t;

/* the beat that `frame` lies in. Between two entries of the grid it ends at the next entry, wherever the analysis'
 * whole milliseconds put that. 0: the grid has nothing there that is a beat, 15 to 600 a minute (none at all, or a
 * damaged one) */
__attribute__((noinline, unused)) static int mdj_beat_span(const mdj_deck_t *d, int64_t frame, mdj_beatspan_t *b) {
  const mdj_grid_t *g = &d->grid;
  if (frame < 0 || frame > MDJ_POS_MAX)
    return 0;
  const int i = mdj_grid_find(g, (uint32_t)frame);
  if (i < 0)
    return 0;
  const mdj_beat_t *a = &g->b[i];
  const int64_t len = mdj_grid_beatlen(a, d->rate);
  if (!len)
    return 0;
  b->at = mdj_grid_prev_beat(g, (uint32_t)frame, d->rate);
  b->len = len;
  if (frame >= a->frame && (uint32_t)i + 1 < g->n) {
    const int64_t end = a[1].frame, beats = (end - a->frame + len / 2) / len;
    if ((frame - a->frame) / len + 1 >= beats) { /* the last beat before the next entry */
      b->at = a->frame + (beats > 1 ? (beats - 1) * len : 0);
      b->len = end - b->at;
    }
  }
  return b->len >= d->rate / 10 && b->len <= 4 * (int64_t)d->rate;
}

/* the frame at the share num/den of a beat */
static inline int64_t mdj_beat_place(const mdj_beatspan_t *b, int64_t num, int64_t den) {
  return b->at + (num * b->len + den / 2) / den;
}

/* the music between two places in the beat, in frames, 32.32: how far on the next one is (0: right here), and how far
 * back the last. whole: the last was the target's own place in a beat, and not one a half or a quarter of a beat beside
 * it */
typedef struct {
  int64_t ahead, past;
  int whole;
} mdj_beatmeet_t;

/* The music is at `from` (32.32). Where does it stand in its beat as frame `to` stands in its own? There are `parts`
 * such places in a beat (1, 2, 4, 8: QUANTIZE BEAT VALUE). 0: the grid does not say */
__attribute__((noinline, unused)) static int mdj_beat_meet(const mdj_deck_t *d, int64_t from, uint32_t to, int parts,
                                                           mdj_beatmeet_t *m) {
  const int64_t f = from >> 32, sub = from & 0xffffffff;
  mdj_beatspan_t goal, now, other;
  if (!mdj_beat_span(d, to, &goal) || !mdj_beat_span(d, f, &now))
    return 0;
  const int64_t den = parts * goal.len, into = (to - goal.at) * parts;
  /* the goal's part of its beat, and its place in that part, in den-ths of a beat */
  const int64_t own = into / goal.len, in_part = into % goal.len;
  int64_t next = INT64_MIN, before = INT64_MIN;
  int last = parts - 1;
  for (int k = 0; k < parts && next == INT64_MIN; k++) {
    const int64_t place = mdj_beat_place(&now, k * goal.len + in_part, den);
    if (place > f || (place == f && !sub)) {
      next = place;
      continue;
    }
    before = place;
    last = k;
  }
  if (next == INT64_MIN) { /* none left in this beat: the next one's first */
    if (!mdj_beat_span(d, now.at + now.len, &other))
      return 0;
    next = mdj_beat_place(&other, in_part, den);
  }
  if (before == INT64_MIN) { /* none yet in this beat: the last one of the beat before */
    if (!mdj_beat_span(d, now.at - 1, &other))
      other = (mdj_beatspan_t){now.at - now.len, now.len};
    before = mdj_beat_place(&other, (parts - 1) * goal.len + in_part, den);
  }
  m->ahead = (next - f) * ((int64_t)1 << 32) - sub;
  m->past = (f - before) * ((int64_t)1 << 32) + sub;
  m->whole = last == own;
  return 1;
}

/* a relocation: the deck goes to `frame` at once. The stretcher is emptied, so nothing from before is heard any more */
__attribute__((noinline, unused)) static void mdj_deck_seek(mdj_deck_t *d, uint32_t frame) {
  mdj_slip_unrender(d);
  mdj_clock_seek(&d->clk, frame);
  mdj_stretch_restart(d);
  d->jump_gen++;
  d->jump_kept_beat = 0;
  d->jump_soft = 0;
  d->loop_last = d->loop_ran = 0;
}

/* THE CUE POINT GOES TO THE START of every loop that the DJ makes: by LOOP IN (alone, too) and LOOP OUT, AUTO LOOP, a
 * memory loop by CALL, an active loop that begins; and it stays there as the loop is halved or doubled. So CUE stands
 * the deck on the loop's start, and PLAY runs in the loop (mdj_cue_press). A hot loop and RELOOP move no CUE point. All
 * as on a CDJ-2000NXS2 (FINDINGS Addendum 107 §3d, §3e). The stick knows nothing of it: only MEMORY writes one */
static inline void mdj_loop_cues(mdj_deck_t *d) {
  d->cue = d->loop_in;
}

/* the fine adjustment is over (mdj_adjust_key): by its key, or because another one has the loop. The CUE point goes
 * with the loop's start, if it stood there. (Only now: each time that it moves, the decoder fetches the sound around
 * it) */
static inline void mdj_adjust_over(mdj_deck_t *d) {
  if (d->adjusts == MDJ_ADJUST_IN && d->cue == d->adjust_from)
    mdj_loop_cues(d);
  d->adjusts = MDJ_ADJUST_NONE;
}

/* the same for TRACK SEARCH, back to the track's start: a loop that runs is left when that lies outside it, as on a
 * CDJ, and a slip is over, SLIP PAUSE too: the track goes on from there */
static inline void mdj_deck_search(mdj_deck_t *d, uint32_t frame) {
  mdj_adjust_over(d);
  if (mdj_deck_loops(d) && (frame < d->loop_in || frame >= d->loop_out))
    d->loop_active = 0;
  mdj_deck_seek(d, frame);
  mdj_slip_over(d);
}

/* how many frames a beat has there: by the beat grid; for want of one by the BPM that the screen shows; for want of
 * that as at 128 BPM */
#define MDJ_BPM100_NONE 12800u

__attribute__((noinline, unused)) static uint32_t mdj_beatlen_at(mdj_deck_t *d, uint32_t frame) {
  const int i = mdj_grid_find(&d->grid, frame);
  uint32_t bpm100 = i < 0 ? 0 : d->grid.b[i].bpm100;
  /* (more than a beat grid can say comes from a damaged library, and counts as none) */
  if (!bpm100 && d->bpm100 <= UINT16_MAX)
    bpm100 = d->bpm100;
  if (!bpm100)
    bpm100 = MDJ_BPM100_NONE;
  return (uint32_t)(((uint64_t)d->rate * 6000u) / bpm100);
}

/* `beats` beats on from the frame `ref`, or back: exactly so many, so the place in the beat stays the same. Within the
 * track */
static inline uint32_t mdj_beats_on(mdj_deck_t *d, int64_t ref, int beats) {
  const int64_t to = ref + (int64_t)beats * mdj_beatlen_at(d, ref < 0 ? 0 : (uint32_t)ref),
                last = (int64_t)d->clk.src_frames - 1;
  return to < 1 ? 1 : to > last ? (uint32_t)last : (uint32_t)to;
}

/* the shortest loop is as long as a CDJ's, half a CD frame: 294 frames at 44.1 kHz. A shorter one is a whistle, and one
 * of a few frames is silence */
static inline uint32_t mdj_loop_shortest(const mdj_deck_t *d) {
  return (d->rate ? d->rate : 44100u) / 150u;
}

/* the loop has these two ends. No loop is shorter than that. And none ends behind the track: one that would is cut at
 * the track's end and comes round there, as on a CDJ, but keeps the size that was asked for (mdj_loop_size). FINDINGS
 * Addendum 107 §3g. (One that ends before it begins, off a damaged stick, stays so, and one without room for the
 * shortest loop has no length: the render leaves them) */
__attribute__((noinline, unused)) static void mdj_loop_ends(mdj_deck_t *d, uint32_t in, int64_t out) {
  const uint32_t last = (uint32_t)(mdj_clock_end(&d->clk) >> 32);
  if (in > last) /* (off a damaged stick) */
    in = last;
  if (!d->loop_active || in != d->loop_in)
    d->loop_from = d->loop_began = in;
  else if (d->loop_since)
    /* (the pass before this one was as long as the loop has been) */
    d->loop_from = d->loop_out;
  d->loop_since = 0;
  d->loop_last = d->loop_ran = 0;
  const int64_t first = (int64_t)in + mdj_loop_shortest(d);
  if (out > in && out < first)
    out = first;
  if (out > MDJ_POS_MAX)
    out = MDJ_POS_MAX;
  const int64_t end = out <= last ? out : first <= last ? last : in;
  d->loop_in = in;
  d->loop_out = (uint32_t)end;
  d->loop_cut = out > end ? (uint32_t)(out - end) : 0;
}

/* how long the loop was to be: the size that the screen says, and that 1/2X, 2X and a jump of the loop go by */
static inline int64_t mdj_loop_size(const mdj_deck_t *d) {
  return (int64_t)d->loop_out + d->loop_cut - d->loop_in;
}

/* Every loop gets its two ends here, whoever asks for it: LOOP OUT, AUTO LOOP, a hot loop, CALL, an active loop, 2X,
 * another size. (The fine adjustment moves one of them: mdj_loop_ends) */
__attribute__((noinline, unused)) static void mdj_loop_set(mdj_deck_t *d, uint32_t in, int64_t out) {
  mdj_adjust_over(d);
  mdj_loop_ends(d, in, out);
}

/* the track has fewer frames than its source had promised, and a loop that was to go further ends with it */
static inline void mdj_deck_shorter(mdj_deck_t *d, uint32_t frames) {
  d->clk.src_frames = frames;
  if (d->loop_out != MDJ_NOCUE)
    mdj_loop_ends(d, d->loop_in, (int64_t)d->loop_out + d->loop_cut);
}

/* A button has set the loop, or made it shorter, with the playhead where it is: the loop begins there. QUANTIZE can put
 * its beginning half a beat back, and a loop of 1/8 beat fits into that three times. So the playhead may be several of
 * its lengths past the end, and the render brings it in by whole lengths, in phase. A playhead that is so far outside
 * for any other reason has been moved there, and leaves the loop (mdj_deck_render_raw) */
static inline void mdj_loop_here(mdj_deck_t *d) {
  d->loop_at = d->clk.pos;
}

/* where the clock's pass of the loop ends: at loop_out; or with the beat that runs, when the loop was made shorter
 * behind the playhead with QUANTIZE on (mdj_dip_shrunk); or where it ended until now (mdj_adjust_end) */
static inline uint32_t mdj_loop_end(const mdj_deck_t *d) {
  return d->loop_last ? d->loop_last : d->loop_out;
}

/* ... and the pass that is heard, at this frame: it can still be such a one when the clock, which is ahead of the ear,
 * has turned round */
static inline uint32_t mdj_loop_end_heard(const mdj_deck_t *d, uint32_t heard) {
  if (d->loop_last)
    return d->loop_last;
  return heard >= d->loop_out && heard < d->loop_ran ? d->loop_ran : d->loop_out;
}

/* which frame was heard `back` frames before the clock's pass of the loop began: one of the passes before it, or the
 * music before the first of them */
static inline int64_t mdj_loop_before(const mdj_deck_t *d, int64_t back) {
  const int64_t len = (int64_t)d->loop_out - d->loop_in, since = d->loop_since * len;
  return back > since ? d->loop_from - (back - since) : d->loop_out - 1 - (back - 1) % len;
}

/* ---- a jump that waits for its place in the beat (DECISIONS Q310) ----
 * With QUANTIZE on, a hot cue and RELOOP do as on a CDJ-2000NXS2. The music plays on until it stands in its beat where
 * the target stands in its own. For a cue on a beat that is the next beat; with QUANTIZE BEAT VALUE 1/2, 1/4 or 1/8 it
 * is the next such part of one. There the target begins with its first frame, so the beat runs on. BEAT JUMP goes from
 * the next beat, and in SLIP a hot cue that is let go gives way to the track on the next beat.
 * The key only times the jump (mdj_jump_ask). The audio thread makes it, to the sample, in the middle of its period
 * (mdj_jump_render). With QUANTIZE off, without a beat grid, and on a deck that does not run by itself it is made at
 * once.
 *
 * While one waits, PLAY, CUE and another jump are ignored: the first one comes (mdj_jump_first). A hand on the platter
 * holds the deck from the jump on (mdj_jog). SEARCH, REV, CALL and whatever else takes the music out of the deck's
 * hands end the wait (mdj_jump_waits). A loop is over as soon as a hot cue's button is pressed, and the music plays on
 * past its end, unless its turn brings the jump sooner (mdj_jump_in_loop) */
/* the deck plays, and nothing but its tempo moves the music, forwards or backwards: no ramp, no hand, no spin, no
 * SEARCH or SLIP PAUSE, and CUE is not held */
static inline int mdj_deck_runs_on(const mdj_deck_t *d) {
  return d->clk.playing && !d->quiet && !d->ramp_dir && !d->cue_held && !d->slip_paused && !d->scan &&
         !mdj_deck_held(d);
}

/* ... forwards: only so it comes to a hot cue's beat, RELOOP's or BEAT JUMP's */
static inline int mdj_deck_runs(const mdj_deck_t *d) {
  return mdj_deck_runs_on(d) && !d->reverse;
}

/* which way the music goes: 1 forwards, -1 backwards with REV */
static inline int mdj_deck_way(const mdj_deck_t *d) {
  return d->reverse ? -1 : 1;
}

/* the music's pace: how many frames of the track go into an output frame, 32.32, with the nudge and PITCH BEND. The
 * stretcher changes how it sounds, not this */
static inline int64_t mdj_deck_pace(const mdj_deck_t *d) {
  return mdj_clock_frames(&d->clk, (int64_t)d->clk.pitch_q16 * (65536 + d->nudge_q16 + d->bend_q16));
}

/* where the target of the waiting jump is by now, or MDJ_NOCUE: there is none any more. For RELOOP and for SLIP's way
 * back a loop has begun. REV has turned already. A hot cue was deleted. Or its button was let go in SLIP before its
 * turn */
static inline uint32_t mdj_jump_goal(const mdj_deck_t *d) {
  switch (d->jump.what) {
  case MDJ_JUMP_RELOOP:
    return d->loop_active || d->loop_out == MDJ_NOCUE ? MDJ_NOCUE : d->loop_in;
  case MDJ_JUMP_BEATS:
    return d->jump.to;
  case MDJ_JUMP_SLIP:
    return d->slipping && !d->loop_active ? d->jump.to : MDJ_NOCUE;
  case MDJ_JUMP_TURN:
    return d->rev_asked != d->reverse ? d->jump.to : MDJ_NOCUE;
  default:
    return d->jump.pad == MDJ_PAD_UP_IN_SLIP ? MDJ_NOCUE : d->hot[d->jump.what - 1];
  }
}

/* (SLIP's way back and REV's turn go by the beat backwards, too) */
static inline int mdj_jump_goes_back(int what) {
  return what == MDJ_JUMP_SLIP || what == MDJ_JUMP_TURN;
}

static inline int mdj_jump_waits(const mdj_deck_t *d) {
  const int runs = mdj_jump_goes_back(d->jump.what) ? mdj_deck_runs_on(d) : mdj_deck_runs(d);
  return d->jump.what != MDJ_JUMP_NONE && d->jump.gen == d->jump_gen && runs && mdj_jump_goal(d) == d->jump.to;
}

/* ... and a key has asked for a jump to somewhere else, which is not so for SLIP's way back or REV; and it comes within
 * a beat or so, for the fader is not almost at a stand. LOOP IN, LOOP OUT, AUTO LOOP and LOOP ROLL are ignored until it
 * has come, as on a CDJ: a loop that is set now would be over with it. FINDINGS Addendum 107 §3b */
static inline int mdj_jump_asked(const mdj_deck_t *d) {
  return mdj_jump_waits(d) && !mdj_jump_goes_back(d->jump.what) && d->clk.pitch_q16 >= MDJ_JUMP_TEMPO;
}

/* a hot cue waits: every loop key is ignored, also for a loop that has to turn round once more before it comes
 * (mdj_jump_in_loop) */
static inline int mdj_hot_waits(const mdj_deck_t *d) {
  return mdj_jump_asked(d) && d->jump.what <= MDJ_HOTCUES;
}

/* a jump that was asked for comes before anything else. PLAY, CUE and another jump are ignored until then, and are not
 * made up for, as on a CDJ. Not so when it was put off because its sound was not there: the DJ is not to stand before
 * keys that do nothing */
static inline int mdj_jump_first(const mdj_deck_t *d) {
  return mdj_jump_asked(d) && !d->jump.put_off;
}

/* the key was pressed just after its moment: does that still count as on time? It does by what the DJ hears, up to
 * MDJ_LATE_MS late. For he hears the music `lead` frames after it is rendered, and his finger is down before the deck
 * knows. Never when the next moment is nearer: a part of a beat can be shorter than all that. (For REV a CDJ-2000NXS2
 * waits from 9 ms on, and up to there nothing was measured) */
static inline int mdj_jump_in_time(const mdj_deck_t *d, const mdj_beatmeet_t *m, int64_t pace) {
  const int turns = d->jump.what == MDJ_JUMP_TURN || d->reverse;
  const int by_ear = m->whole && !turns ? MDJ_LATE_MS : MDJ_LATE_PART_MS;
  const int64_t late = d->lead + (MDJ_PANEL_MS + by_ear) * MDJ_OUT_RATE / 1000;
  return m->past <= m->ahead && m->past <= late * pace;
}

static inline uint32_t mdj_deck_shown_pos(const mdj_deck_t *d); /* below: the frame that is heard */

/* ... as 32.32: to the fraction, where the clock itself is heard */
static inline int64_t mdj_deck_heard_fx(const mdj_deck_t *d) {
  return mdj_deck_on_stretch(d) ? (int64_t)mdj_deck_shown_pos(d) << 32 : d->clk.pos;
}

/* where in the track is the music that has come to `at`? A loop that runs has turned it round at its end */
static inline int64_t mdj_loop_turned(const mdj_deck_t *d, int64_t at) {
  const int64_t end = mdj_loop_end(d), len = (int64_t)d->loop_out - d->loop_in;
  return mdj_deck_loops(d) && len > 0 && at >= end ? d->loop_in + (at - end) % len : at;
}

/* The place that SLIP's way back leads to is reckoned by what the stretcher holds now, and it may hold more then: its
 * sound is asked for from so many frames before that place on */
static inline uint32_t mdj_slip_lead(const mdj_deck_t *d) {
  return d->rate / 12;
}

/* the decoder is told of the sound that the jump needs. 1: it is there (mdj_pcm_next) */
static inline int mdj_jump_fetch(const mdj_deck_t *d) {
  return mdj_pcm_next(d->clk.win, d->jump.sound, d->jump.what == MDJ_JUMP_SLIP ? mdj_slip_lead(d) : 0);
}

/* which sound the jump needs: from where it will land. Said anew whenever its moment has changed, for BEAT JUMP and
 * SLIP's way back land elsewhere then. SLIP lands where the track will be (mdj_slip_exit) */
static inline void mdj_jump_sound(mdj_deck_t *d) {
  /* (REV turns round in what is heard: nothing is to be fetched for that) */
  if (d->jump.what == MDJ_JUMP_TURN) {
    d->jump.sound = 0;
    return;
  }
  int64_t from = d->jump.to;
  if (d->jump.what == MDJ_JUMP_SLIP)
    from = ((d->slip_pos + d->jump.left - mdj_stretch_held_lag(d)) >> 32) - mdj_slip_lead(d);
  else if (d->jump.what == MDJ_JUMP_BEATS)
    from = mdj_beats_on(d, mdj_loop_turned(d, (mdj_deck_heard_fx(d) + d->jump.left) >> 32), d->jump.beats);
  /* (0 would ask for nothing. What is fetched for frame 1 begins at 0 anyway) */
  d->jump.sound = from > 1 ? (uint32_t)from : 1;
}

/* mdj_beat_meet for the deck, `on` from the frame that is heard, the way the music goes: backwards the place in front
 * of it is the next, and the one behind it the last */
static inline int mdj_deck_meets(const mdj_deck_t *d, int64_t on, mdj_beatmeet_t *m) {
  const int way = mdj_deck_way(d);
  if (!mdj_beat_meet(d, mdj_deck_heard_fx(d) + way * on, d->jump.to, 1 << (d->quantize_beat & 3), m))
    return 0;
  /* (just on such a place: that one, either way) */
  if (way < 0 && m->ahead) {
    const int64_t behind = m->ahead;
    m->ahead = m->past;
    m->past = behind;
  }
  return 1;
}

/* times the jump to jump.to from where the music is. `pressed`: the key has just been pressed, and may be a little
 * late. Its place is past then, and jump.left is below 0. The old sound fades out first all the same (mdj_jump_in), and
 * the target begins that much further on (mdj_jump_make). Timed anew, a jump is late for nothing: it comes at the first
 * place that leaves its edge the time, and begins with its first frame. 0: the grid does not say */
__attribute__((noinline, unused)) static int mdj_jump_time(mdj_deck_t *d, int pressed) {
  const int64_t pace = mdj_deck_pace(d), clear = pressed ? 0 : MDJ_SEAM * pace;
  mdj_beatmeet_t m;
  if (!mdj_deck_meets(d, clear, &m))
    return 0;
  d->jump.left = pressed && mdj_jump_in_time(d, &m, pace) ? -m.past : clear + m.ahead;
  d->jump.drift = 0;
  d->jump.gen = d->jump_gen;
  d->jump.put_off = 0;
  mdj_jump_sound(d);
  return 1;
}

/* a jump to `to` is asked for: `what` it is. 1: it waits for its place in the beat, and the render makes it; 0: nothing
 * to wait for, the caller makes it at once */
__attribute__((noinline, unused)) static int mdj_jump_ask(mdj_deck_t *d, int what, uint32_t to) {
  mdj_jump_drop(d); /* (one that waited has lost its turn) */
  const int runs = mdj_jump_goes_back(what) ? mdj_deck_runs_on(d) : mdj_deck_runs(d);
  if (!d->quantize || !d->grid.n || !runs || d->clk.pitch_q16 < MDJ_JUMP_TEMPO)
    return 0;
  d->jump.what = (uint8_t)what;
  d->jump.pad = MDJ_PAD_HELD;
  d->jump.to = to;
  if (!mdj_jump_time(d, 1)) {
    mdj_jump_drop(d);
    return 0;
  }
  d->jump.busy = 1;
  return 1;
}

/* ... for what has no place of its own in a beat: on the next one */
__attribute__((noinline, unused)) static int mdj_jump_ask_beat(mdj_deck_t *d, int what) {
  mdj_beatspan_t beat;
  const int known = mdj_beat_span(d, mdj_deck_heard_fx(d) >> 32, &beat);
  if (!known)
    mdj_jump_drop(d);
  return known && mdj_jump_ask(d, what, (uint32_t)(beat.at + beat.len));
}

/* ... and SLIP's way back, or REV's turn, so much music from here, 32.32, wherever that is in the beat */
__attribute__((noinline, unused)) static void mdj_jump_back_in(mdj_deck_t *d, int what, int64_t left) {
  mdj_jump_drop(d);
  d->jump.what = (uint8_t)what;
  d->jump.to = mdj_frame_at(mdj_deck_heard_fx(d) + mdj_deck_way(d) * left);
  d->jump.left = left;
  d->jump.drift = 0;
  d->jump.gen = d->jump_gen;
  d->jump.put_off = 0;
  d->jump.busy = 1;
  mdj_jump_sound(d);
}

/* how much music is still to be heard before a loop that runs turns round, 32.32. With the stretcher in, the clock may
 * have turned round already, ahead of the ear, and in a very short loop more than once */
static inline int64_t mdj_loop_rest(const mdj_deck_t *d) {
  const int64_t len = (int64_t)(d->loop_out - d->loop_in) << 32, ear = d->clk.pos - mdj_deck_stretch_lag(d);
  const int64_t back = ((int64_t)d->loop_began << 32) - ear, since = d->loop_since * len; /* (mdj_loop_before) */
  if (back <= 0)                                                                          /* (it is in this pass) */
    return ((int64_t)mdj_loop_end(d) << 32) - ear;
  return back > since ? back - since : (back - 1) % len + 1;
}

/* A HOT CUE OUT OF A LOOP. At the loop's end the music turns round, and so it may stand in its beat as the cue does
 * sooner than if it played on: in a loop of 1/2 beat that begins on a beat, at every turn. There a CDJ-2000NXS2 makes
 * the jump (FINDINGS Addendum 107 §3b), and so for a cue 4 ms before its beat or after it. In a loop of whole beats it
 * is the same moment. If the loop never comes by such a place, the jump stays as it is timed, for music that plays on
 * past the loop's end. 1: the loop has to turn round once more for it, and runs on until the jump */
static inline int mdj_jump_in_loop(mdj_deck_t *d) {
  if (!mdj_deck_loops(d) || d->loop_out <= d->loop_in || d->loop_pend == d->loop_in)
    return 0;
  /* (a loop that was just set behind the playhead: the music has not come into it yet) */
  if (mdj_clock_frame(&d->clk) > mdj_loop_end(d))
    return 0;
  const int64_t rest = mdj_loop_rest(d), in = (int64_t)d->loop_in << 32, len = ((int64_t)d->loop_out << 32) - in,
                clear = (int64_t)MDJ_SEAM << 32;
  mdj_beatmeet_t m;
  if (!mdj_beat_meet(d, in, d->jump.to, 1 << (d->quantize_beat & 3), &m))
    return 0;
  /* so long after the loop's turn. (Before it, for a cue a little before its beat: that is on the loop's start then) */
  const int64_t early = (int64_t)(d->rate * MDJ_CUE_EARLY_MS / 1000) << 32;
  const int64_t after = m.past <= early ? -m.past : m.ahead;
  /* (never in this loop, or no sooner by it) */
  if (after >= len || rest + after + clear >= d->jump.left)
    return 0;
  d->jump.left = rest + after;
  return after > 0;
}

/* The music goes on by `then` from the frame that is heard. How much further on does it stand in its beat as the
 * jump's target does in its own? In a loop that runs on until the jump it turns round meanwhile. 32.32; below 0: the
 * grid does not say */
static inline int64_t mdj_jump_after(const mdj_deck_t *d, int64_t then) {
  /* (SLIP's way back out of REV: no loop runs then) */
  if (d->reverse) {
    mdj_beatmeet_t back;
    return mdj_deck_meets(d, then, &back) ? back.ahead : -1;
  }
  const int parts = 1 << (d->quantize_beat & 3);
  int64_t place = mdj_deck_heard_fx(d) + then, in = 0, pass = INT64_MAX; /* so long the loop's pass still lasts */
  if (mdj_deck_loops(d) && d->loop_out > d->loop_in) {
    in = (int64_t)d->loop_in << 32;
    const int64_t len = ((int64_t)d->loop_out << 32) - in, turned = then - mdj_loop_rest(d);
    if (turned >= 0)
      place = in + turned % len;
    pass = turned >= 0 ? len - turned % len : -turned;
  }
  mdj_beatmeet_t m;
  if (!mdj_beat_meet(d, place, d->jump.to, parts, &m))
    return -1;
  if (m.ahead < pass)
    return m.ahead;
  return mdj_beat_meet(d, in, d->jump.to, parts, &m) ? pass + m.ahead : -1;
}

/* the waiting jump timed anew, from where the music is now */
static inline void mdj_jump_anew(mdj_deck_t *d) {
  /* (a loop that still runs has to turn round before the cue) */
  if (mdj_jump_time(d, 0) && d->jump.what <= MDJ_HOTCUES)
    mdj_jump_in_loop(d);
}

/* ... for the music has moved without a relocation: SLIP has come back, or the sound has left the stretcher, or that
 * has begun afresh. (Then the deck goes on from the very frame that was heard, and by the stretcher's splices that can
 * be 25 ms beside what the tempo says.) Does nothing when no jump waits */
static inline void mdj_jump_moved(mdj_deck_t *d) {
  if (d->jump.what != MDJ_JUMP_NONE && d->jump.gen == d->jump_gen)
    mdj_jump_anew(d);
}

/* ... for BEAT SYNC, which has just put the deck that plays elsewhere in its beat (mdj_deck_skip, by one
 * mdj_deck_seek), and says so at the end. The jump comes with the next beat then, as on a CDJ-2000NXS2. Does nothing
 * when no jump waits. FINDINGS Addendum 107 §3a */
__attribute__((unused)) static inline void mdj_jump_again(mdj_deck_t *d) {
  if (d->jump.what == MDJ_JUMP_NONE || d->jump.gen + 1 != d->jump_gen)
    return;
  d->jump.gen = d->jump_gen;
  mdj_jump_anew(d); /* (where the grid has a hole, it comes when it would have) */
}
