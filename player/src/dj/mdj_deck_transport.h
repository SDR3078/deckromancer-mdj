/* mdj_deck_transport.h — PLAY/PAUSE, CUE and the hot cues. A piece of mdj_deck.h, which alone includes it.
 * Each function is a key that is pressed, or let go. */

/* the playhead: the frame at which the clock is */
static inline uint32_t mdj_pos(mdj_deck_t *d) {
  return mdj_clock_frame(&d->clk);
}

/* below: SLIP comes back, to the shadow */
__attribute__((noinline, unused)) static void mdj_slip_exit(mdj_deck_t *d);

/* may a slip begin? Only on a deck that plays, or whose track runs on behind SLIP PAUSE. On one that is merely paused a
 * loop, RELOOP, REV and a hand do as with SLIP off. Else the shadow would run on from where the deck stood, and the
 * deck would come back ahead by as long as that lasted. (A hot cue is PLAY as well: mdj_hot_go) */
static inline int mdj_slip_runs(const mdj_deck_t *d) {
  return d->clk.playing || d->slip_paused;
}

/* A SLIP BEGINS, with SLIP on: something takes the deck away from its track. The shadow sets out from where the deck is
 * now, also when another slip has just ended, or a key has just put the deck there. One that runs goes on. To be called
 * before the deck goes elsewhere */
static inline void mdj_slip_begins(mdj_deck_t *d) {
  if (!d->slip || d->slipping || !mdj_slip_runs(d))
    return;
  d->slipping = 1;
  d->slip_pos = d->clk.pos;
  mdj_slip_forwards(d);
}

/* What held the slip is let go: a loop, the button of a hot cue, REV, SLIP PAUSE. The deck is back on its track. A hand
 * on the platter, or REV that is still on, holds a slip from there on, and the track runs on under it */
static inline void mdj_slip_back(mdj_deck_t *d) {
  mdj_slip_exit(d);
  if (mdj_deck_held(d) || d->reverse)
    mdj_slip_begins(d);
}

/* ... when that has waited for its beat. REV may have been switched off for it */
static inline void mdj_slip_comes_back(mdj_deck_t *d) {
  d->reverse = d->rev_asked;
  mdj_slip_back(d);
}

/* PAUSE in VINYL mode with SLIP on is SLIP PAUSE: the sound stops, and the shadow runs on. So it is whatever moved the
 * music: its tempo, PLAY's spin-up, or a platter that still spun after a hand. In CDJ mode PAUSE is a plain one and
 * ends a slip; a loop or REV slips anew from PLAY on. DECISIONS Q116, Q318; FINDINGS Addendum 107 §3d */
static inline void mdj_slip_pause(mdj_deck_t *d) {
  if (!d->slip || !d->vinyl)
    return;
  mdj_slip_begins(d);
  d->slip_paused = 1;
}

/* below: the platter lets go of the track */
static void mdj_plat_quit(mdj_deck_t *d, int slip);

/* how a deck that has stopped stands */
enum mdj_stands_e {
  MDJ_STANDS_PAUSED, /* where PAUSE has stopped it. In CDJ mode that is heard (mdj_stands_paused) */
  MDJ_STANDS_ON_CUE, /* on a cue point, silent. So it waits for the beat, too */
  MDJ_STANDS_HERE    /* where it is: silent, or paused, if PAUSE has said that before its brake */
};

/* THE DECK STOPS. This is the one place, whoever asks: a key, a hand, a brake that has come to its end, BEAT SYNC, the
 * track's end, a stick that is gone. With the deck ends what the next start would find: the ramp of PLAY or PAUSE, a
 * spin of the platter, a silence before a start; the fine adjustment of a loop; and a slip, as on a CDJ: the next start
 * opens a new line. But not SLIP PAUSE, behind which the track runs on. tests/deck_rules.h asks for that after every
 * key.
 * What it may still hold: a loop; the buttons that are down, CUE, SEARCH and the hot cues; a hand, and its brake. A
 * jump that waited for its beat is none any more (mdj_jump_waits) */
__attribute__((noinline, unused)) static void mdj_deck_stop(mdj_deck_t *d, enum mdj_stands_e as) {
  d->clk.playing = 0;
  mdj_ramp_end(d);
  mdj_adjust_over(d);
  if (d->coast)
    mdj_plat_quit(d, 0);
  mdj_quiet_none(d);
  if (!d->slip_paused)
    mdj_slip_over(d);
  if (as == MDJ_STANDS_PAUSED)
    mdj_stands_paused(d);
  else if (as == MDJ_STANDS_ON_CUE)
    mdj_stands_on_cue(d);
}

/* SLIP's way back waits for its beat, and another key is pressed: the deck goes back at once. So no key can leave it
 * off the track with nothing to bring it back. (Not for another hot cue: when its button is let go, the track comes
 * back in its turn) */
static inline void mdj_slip_back_now(mdj_deck_t *d) {
  if (d->jump.what != MDJ_JUMP_SLIP || !mdj_jump_waits(d))
    return;
  mdj_jump_drop(d);
  mdj_slip_comes_back(d);
}

/* PLAY/PAUSE: a deck that plays pauses, and a paused one plays. But a spin of the platter, a preview, SLIP PAUSE and a
 * ramp come first, each in its own way. Ignored while a jump waits for its beat */
static inline void mdj_play_pause(mdj_deck_t *d) {
  if (mdj_jump_first(d))
    return;
  mdj_adjust_over(d);
  mdj_slip_back_now(d);
  mdj_jump_drop(d);
  /* the platter still spins after a hand: the deck is paused at once. (A CDJ brakes from the spin's speed: not done
   * here, and not measured) */
  if (d->coast) {
    mdj_slip_pause(d);
    d->jog_vel_q16 = 65536;
    mdj_deck_stop(d, MDJ_STANDS_PAUSED);
    return;
  }
  if (d->cue_held) {
    /* CUE is held: the deck plays on from here, and does not go back when CUE is let go, as on a CDJ */
    d->cue_held = 0;
    return;
  }
  /* SLIP PAUSE: on from where the track would have been. But in a loop from where it stood: the loop sounds on, in the
   * same slip, and EXIT is what brings the deck back. As on a CDJ (FINDINGS Addendum 107 §3f) */
  if (d->slip_paused) {
    int braking = d->ramp_dir < 0;
    d->slip_paused = 0;
    d->ramp_dir = 0;
    d->clk.playing = 1;
    if (!mdj_deck_loops(d))
      mdj_slip_back(d);
    else if (!braking)
      mdj_stretch_land(d); /* (it holds the pause's silence) */
    /* (still braking: up again from the speed that it has) */
    if (d->vinyl && d->start_frames > 0) {
      if (!braking)
        d->ramp_q16 = 0;
      d->ramp_dir = +1;
    }
    return;
  }
  /* A ramp turns round where it is: PLAY while the deck brakes, PAUSE while it spins up */
  if (d->ramp_dir) {
    d->ramp_dir = -d->ramp_dir;
    if (d->ramp_dir < 0) {
      mdj_slip_pause(d);
      mdj_stands_paused(d);
    }
    return;
  }
  if (d->clk.playing) {
    mdj_slip_pause(d);
    /* VINYL's brake: it is paused, and stops when the rate has come down to 0 */
    if (d->vinyl && d->brake_frames > 0 && !d->touched) {
      d->ramp_q16 = 65536;
      d->ramp_dir = -1;
      mdj_stands_paused(d);
      return;
    }
    /* (CDJ mode: P is the frame that is heard, and the clock goes back to it) */
    if (!d->vinyl && mdj_deck_on_stretch(d))
      mdj_stretch_land(d);
    mdj_deck_stop(d, MDJ_STANDS_PAUSED);
  } else {
    /* (from the point on which CALL has stood it, a CDJ starts without VINYL's ramp) */
    int called = d->stut_cue && d->call_cue == d->cue && mdj_pos(d) == d->cue;
    /* (after a step of SEARCH it plays from that step, the playhead there or not) */
    if (d->pj_land && mdj_pj_on(d))
      d->clk.pos = d->pj_target;
    /* (the stutter is cut, and a short silence comes before the music) */
    if (mdj_stut_sounds(d))
      d->stut_zero = MDJ_STUT_PLAYZ;
    d->stut = 0;
    d->stut_cue = 0;
    d->stut_gap = 0;
    d->pj_land = 0;
    d->clk.playing = 1;
    /* a loop or REV that was set on the paused deck slips from this PLAY on: the shadow sets out where the deck stood,
     * and leaving the loop or REV lands where the track would have been. DECISIONS Q121 */
    if (d->slip && !d->slipping && (d->reverse || mdj_deck_loops(d))) {
      mdj_slip_begins(d);
      d->slip_at_play = 1;
    }
    /* VINYL's start, up from a stand */
    if (d->vinyl && d->start_frames > 0 && !called) {
      d->ramp_q16 = 0;
      d->ramp_dir = +1;
    }
  }
}

/* CUE pressed. Ignored while a jump waits for its beat */
static inline void mdj_cue_press(mdj_deck_t *d) {
  if (mdj_jump_first(d))
    return;
  mdj_adjust_over(d);
  mdj_slip_back_now(d);
  const int goes = mdj_deck_goes(d);
  /* (paused in CDJ mode, and not on a cue point: this press only sets the CUE point, as on a CDJ. DECISIONS Q248) */
  int pz = !d->vinyl && d->stut && !goes;
  mdj_stut_cue(d);
  if (!goes) {
    /* paused: the CUE point is set here, and the deck plays from it for as long as CUE is held. (After a frame search
     * the point goes where that was to end, the playhead there or not) */
    if (mdj_pj_on(d))
      d->clk.pos = d->pj_target;
    /* (in CDJ mode a deck that stands on its CUE point keeps it as it is) */
    uint32_t p = mdj_pos(d);
    if (pz || d->vinyl || p != d->cue)
      d->cue = mdj_snap(d, p);
    mdj_deck_seek(d, d->cue);
    /* (that ends a SLIP PAUSE, as on a CDJ: PLAY plays from this point) */
    mdj_slip_over(d);
    /* (paused in CDJ mode it stands on the new point, silent, also while CUE is held. The next press plays) */
    if (!pz) {
      d->cue_held = 1;
      d->clk.playing = 1;
    }
  } else {
    /* playing: back to the CUE point, to stand there. A loop that begins there stays, and PLAY runs in it: every loop
     * that the DJ has made (mdj_loop_cues). Another is left. As on a CDJ. DECISIONS Q251, Q318 */
    int keep = mdj_deck_loops(d) && d->loop_in == d->cue;
    mdj_deck_seek(d, d->cue);
    d->slip_paused = 0; /* (a hot cue was held in it) */
    mdj_deck_stop(d, MDJ_STANDS_ON_CUE);
    d->loop_active = keep;
    if (keep)
      d->loop_pend = MDJ_NOCUE;
  }
}

/* CUE let go */
static inline void mdj_cue_release(mdj_deck_t *d) {
  /* (what it played ends: back on the CUE point, silent, as after CUE on a deck that plays) */
  if (d->cue_held) {
    d->cue_held = 0;
    mdj_stut_cue(d);
    mdj_deck_seek(d, d->cue);
    mdj_deck_stop(d, MDJ_STANDS_ON_CUE);
  }
}

/* A HOT CUE HELD IN SLIP LETS GO BY ITSELF: it plays for as many whole beats as fit into 2 s of music, four at most.
 * That goes by the track's own tempo, not by the fader. Then the deck is back on its track, with the finger still on
 * the button. As on a CDJ-2000NXS2, 95 of 95 from 50 to 175 BPM (FINDINGS Addendum 107 §3d). (One at least, below 30)
 */
#define MDJ_PAD_BEATS 4

static inline uint32_t mdj_pad_beats(uint32_t rate, uint32_t beat) {
  const uint32_t fit = 2 * rate / beat;
  return fit < 1 ? 1 : fit < MDJ_PAD_BEATS ? fit : MDJ_PAD_BEATS;
}

/* hot cue n, now: the deck goes to frame `at`, the cue itself or a little further on in it, and plays: at its tempo at
 * once, though PLAY was spinning it up, or PAUSE braked. `pad`: what its button is doing by now (MDJ_PAD_*).
 * In SLIP it plays for as long as the button is held, some beats at most, and the track runs on behind it. On a deck
 * that stands the button is PLAY for the track as well: the track sets out where the deck stood, or it runs already,
 * behind SLIP PAUSE. And when the button is let go, the music goes on there. A loop that is stored on it does not run
 * in SLIP. All as on a CDJ: FINDINGS Addendum 107 §3d */
__attribute__((noinline, unused)) static void mdj_hot_go(mdj_deck_t *d, int n, uint32_t at, int pad) {
  const int stood = !mdj_slip_runs(d);
  d->clk.playing = 1;
  d->slip_paused = 0;
  if (d->slip) {
    if (pad == MDJ_PAD_UP)
      mdj_slip_over(d);
    else
      mdj_slip_begins(d);
    d->slip_pad = (uint8_t)(pad == MDJ_PAD_HELD ? n + 1 : 0);
    const uint32_t beat = mdj_beatlen_at(d, d->hot[n]);
    const int64_t end = d->hot[n] + (int64_t)mdj_pad_beats(d->rate, beat) * beat;
    d->slip_pad_end = end < MDJ_POS_MAX ? (uint32_t)end : MDJ_POS_MAX; /* (a damaged grid can have beats of hours) */
    if (stood)
      d->slip_at_play = d->slipping;
  }
  mdj_deck_seek(d, at);
  mdj_ramp_end(d);
  if (d->hot_out[n] != MDJ_NOCUE && !d->slipping) { /* a hot loop */
    mdj_loop_set(d, d->hot[n], d->hot_out[n]);
    d->loop_active = 1;
    /* (further on in it than it is long: it begins all the same) */
    if (at >= d->loop_out)
      mdj_loop_here(d);
  } else
    /* a plain one ends a loop */
    d->loop_active = 0;
}

static inline void mdj_dip_turn(mdj_deck_t *d); /* below: the end of a loop goes away */

/* a hot cue's button pressed. shift: the cue is deleted */
static inline void mdj_hot_press(mdj_deck_t *d, int n, int shift) {
  if (n < 0 || n >= MDJ_HOTCUES)
    return;
  if (shift) {
    if (d->hot[n] != MDJ_NOCUE)
      d->cue_gen++;
    d->hot[n] = MDJ_NOCUE;
    d->hot_out[n] = MDJ_NOCUE;
    d->hot_has_rgb[n] = 0;
    return;
  }
  if (d->hot[n] == MDJ_NOCUE) { /* an empty one stores this place, or the loop that runs, as on a CDJ */
    if (mdj_deck_loops(d)) {
      d->hot[n] = d->loop_in;
      d->hot_out[n] = d->loop_out;
      d->hot_rgb[n][0] = 0xff;
      d->hot_rgb[n][1] = 0x8c;
      d->hot_rgb[n][2] = 0x00;
    } else {
      d->hot[n] = mdj_snap(d, mdj_pos(d));
      d->hot_out[n] = MDJ_NOCUE;
      d->hot_rgb[n][0] = 0x1a;
      d->hot_rgb[n][1] = 0xff;
      d->hot_rgb[n][2] = 0x00;
    }
    d->hot_has_rgb[n] = 1;
    d->cue_gen++;
    return;
  }
  if (mdj_jump_first(d)) {
    /* (the same button once more: ignored too, but a finger is on it again) */
    if (d->jump.what == n + 1)
      d->jump.pad = MDJ_PAD_HELD;
    return;
  }
  mdj_adjust_over(d);
  if (!mdj_jump_ask(d, n + 1, d->hot[n])) {
    mdj_hot_go(d, n, d->hot[n], MDJ_PAD_HELD);
    return;
  }
  if (mdj_jump_in_loop(d))
    return;
  mdj_dip_turn(d);
  /* A loop that runs is over with the key, as on a CDJ: the music plays on past its end until the jump. This comes
   * after the timing, which goes by the place in the loop that he heard as he pressed. With the stretcher in, the
   * clock may have turned round once more by then. He hears that pass too, and the jump comes when it would have
   * without it */
  d->loop_active = 0;
  d->loop_pend = MDJ_NOCUE;
  d->loop_last = 0;
  d->dip_first = 0;
}

/* a hot cue's button let go. In SLIP its cue plays while it is held, and then the track is back where it would have
 * been: with QUANTIZE on the next beat, as on a CDJ */
static inline void mdj_hot_release(mdj_deck_t *d, int n) {
  if (n < 0 || n >= MDJ_HOTCUES)
    return;
  /* (in SLIP it does not come now: mdj_jump_goal) */
  const int waits = d->jump.what == n + 1;
  if (waits)
    d->jump.pad = d->slip ? MDJ_PAD_UP_IN_SLIP : MDJ_PAD_UP;
  /* (its cue was over by itself, or another button's plays) */
  if (!d->slip || (d->slip_pad != n + 1 && !waits))
    return;
  if (d->slip_pad == n + 1)
    d->slip_pad = 0;
  const int brings = d->jump.what != MDJ_JUMP_BEATS && !mdj_jump_goes_back(d->jump.what);
  /* another cue's turn is coming, or RELOOP's: what plays goes on until then. (BEAT JUMP brings nothing that would
   * bring the track back later: here the track is back on that beat instead) */
  if (brings && mdj_jump_waits(d))
    return;
  /* (a loop that was set in it runs on; another finger holds what plays) */
  if (!d->slipping || d->loop_active || d->slip_pad)
    return;
  if (d->slip_paused) { /* (PAUSE was pressed under the finger: silent, and the shadow runs on) */
    mdj_deck_stop(d, MDJ_STANDS_HERE);
    return;
  }
  if (!mdj_jump_ask_beat(d, MDJ_JUMP_SLIP))
    mdj_slip_back(d);
}
