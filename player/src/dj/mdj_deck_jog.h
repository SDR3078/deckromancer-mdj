/* mdj_deck_jog.h — the hand on the platter: the CDJ's VINYL rule, scratch and nudge; and the keys that turn or move the
 * track: reverse, beat jump, beat loop. A piece of mdj_deck.h, which alone includes it.
 *
 * The jog comes in twice (mdj_reader.h). Its counts, added up over 4 ms, or at once when the touch line changes, go to
 * mdj_jog, which scratches or looks for a place. Every read goes to mdj_deck_nudge_read, which has the nudge and the
 * platter's speed. The render then asks mdj_jog_apply for the rate of each piece that the clock renders. */

/* ---- what the CDJ does around the hand, in VINYL mode (DECISIONS Q177) ----
 * Measured on the CDJ-2000NXS2's own firmware. While a hand is on the platter's top the track follows it. When the hand
 * goes, the platter decides (mdj_vinyl_let_go):
 *   - It turns back, at 11 degrees a second or more: a backspin. The track follows it until it is slower than that.
 *     Then the deck starts, forwards, from as much speed as it had, up to the tempo (mdj_coast_check, mdj_vinyl_start).
 *   - It turns forwards, faster than the tempo: the track follows until it has slowed down to that, and plays on.
 *   - It turns forwards, but slower: the deck plays at once.
 *   - It stands, or turns back slower than that: the deck starts, over VINYL SPEED ADJUST's start time.
 * A hand that rests on a deck that plays, and does not turn the platter, brakes it (tb). FINDINGS Addendum 80 §4 */
/* the platter's speed by its meter, in thousandths of a degree a second, below 0 backwards */
static inline int64_t mdj_plat_mdps(const mdj_deck_t *d) {
  return mdj_nudge_speed_mdps(&d->plat, d->plat.now, d->ticks_per_rev ? d->ticks_per_rev : 2048);
}

/* ... as x nominal, Q16, without a sign, 16x at most. (Nominal is 200 degrees a second: 65536 / 200000 = 1024
 * / 3125) */
static inline int32_t mdj_plat_q16(int64_t mdps) {
  int64_t a = mdps < 0 ? -mdps : mdps;
  return a > 3200000 ? 16 * 65536 : (int32_t)((uint32_t)a * 1024u / 3125u);
}

/* the platter as the CDJ sees it. *w: its speed. *moved: has it moved in the last whole block of 60 ms? Returned is the
 * CDJ's whole percent of that speed, in which 11 degrees a second are 6 */
__attribute__((noinline, unused)) static int32_t mdj_plat_look(const mdj_deck_t *d, int64_t *w, int *moved) {
  *w = mdj_plat_mdps(d);
  *moved = mdj_nudge_change(&d->plat, d->plat.now) != 0;
  return mdj_nudge_pct(*w);
}

/* which way it last turned, by the newest count */
static inline int mdj_plat_dir(const mdj_deck_t *d) {
  return d->plat.n ? (d->plat.c[(d->plat.head - 1) & (MDJ_NUDGE_HIST - 1)] < 0 ? -1 : 1) : 0;
}

/* the deck starts, forwards: from the speed `from` (x nominal, Q16, without a sign) up to the tempo, as PLAY's ramp
 * does it, over its share of start_frames. At once when there is no start time, or VINYL SPEED ADJUST is on TOUCH
 * alone, or from the tempo or more. From a stand, a deck in SYNC first keeps silent until it is aimed (mdj_quiet_aim).
 * Not with SLIP, which has just brought it where the track would have been */
__attribute__((noinline, unused)) static void mdj_vinyl_start(mdj_deck_t *d, int32_t from) {
  d->jog_vel_q16 = 65536;
  mdj_ramp_end(d);
  if (from < MDJ_STILL_Q16 && !d->slip)
    mdj_quiet_aim(d, MDJ_QUIET_AIM_SKIP);
  if (d->start_frames <= 0 || d->vsa_mode == 1)
    return;
  int64_t f = (int64_t)from * 65536 / (d->clk.pitch_q16 > 1024 ? d->clk.pitch_q16 : 1024);
  if (f < 65536) {
    d->ramp_q16 = (int32_t)(f < 0 ? 0 : f);
    d->ramp_dir = +1;
  }
}

/* the platter lets go of the track: the stretcher begins afresh, for a scratch goes round it, and in SLIP the deck
 * comes back to the shadow. Not in SLIP PAUSE, nor in a loop; and a hot cue whose button is still held goes on from
 * where the hand has left it. In SLIP a hand also ends REV: forwards from here on. All as on a CDJ (FINDINGS Addendum
 * 107 §3d). slip 0: the deck does not play any more, and stays where it is */
__attribute__((noinline, unused)) static void mdj_plat_quit(mdj_deck_t *d, int slip) {
  d->coast = 0;
  d->from_end = 0;
  mdj_stretch_restart(d);
  if (d->reverse && d->slipping)
    d->reverse = d->rev_asked = 0;
  if (slip && d->slip && d->slipping && !d->loop_active && !d->slip_paused && !d->slip_pad)
    mdj_slip_exit(d);
}

#define mdj_plat_off(d) mdj_plat_quit((d), 1)

/* The platter spins on after a hand: is that over? Asked at each read. A backspin is over when the platter turns back
 * slower than 11 degrees a second, or has stood for a whole block. The deck then starts from the speed that it had at
 * the last fresh count. A spin forwards is over when it has slowed down to the tempo, and the deck plays on at once.
 * `stood` 1: no read has come for MDJ_COAST_NOREAD output frames, 120 ms. That counts as standing, so a spin does not
 * outlive its reads */
#define MDJ_COAST_NOREAD (MDJ_OUT_RATE * 120 / 1000)

__attribute__((noinline, unused)) static void mdj_coast_check(mdj_deck_t *d, int stood) {
  int64_t w;
  int moved;
  int32_t pct = mdj_plat_look(d, &w, &moved);
  if (stood)
    moved = 0;
  if (d->coast < 0) {
    if (moved && w < 0 && pct >= 6) {
      if (d->plat.now - d->plat.t[(d->plat.head - 1) & (MDJ_NUDGE_HIST - 1)] < MDJ_NUDGE_LATE_US)
        d->coast_q16 = mdj_plat_q16(w);
      return;
    }
    mdj_plat_off(d);
    mdj_vinyl_start(d, d->coast_q16);
  } else {
    if (moved && w > 0 && (int64_t)pct * 65536 > (int64_t)d->clk.pitch_q16 * 100)
      return;
    /* (it comes from above the tempo) */
    mdj_plat_off(d);
    mdj_vinyl_start(d, 16 * 65536);
  }
}

/* does the platter turn, by a hand or by itself? Slower than 11 degrees a second it stands, and also when no read comes
 * any more */
static inline int mdj_platter_turns(const mdj_deck_t *d) {
  int64_t w = 0;
  int moved = 0;
  if (d->nudge_age > MDJ_COAST_NOREAD)
    return 0;
  const int32_t pct = mdj_plat_look(d, &w, &moved);
  return moved && pct >= 6;
}

/* the hand comes off a deck that plays, in VINYL mode (this part's head). A hand that rested has braked the deck: it
 * starts from the speed that is left.
 * What decides is whether the platter turns forwards as the hand leaves it, SLIP on or off, as on a CDJ-2000NXS2, 104
 * of 104 (FINDINGS Addendum 107 §3d). But for one thing: a hand that has lain still for less than a tenth of a second.
 * The CDJ's software spins up there. That was asked in an emulator, where the counts stop with the hand; ours waits for
 * a whole block of 60 ms without a count until it takes a real platter for standing */
__attribute__((noinline, unused)) static void mdj_vinyl_let_go(mdj_deck_t *d) {
  if (d->tb) {
    int32_t t = d->tb_q16 < 0 ? -d->tb_q16 : d->tb_q16;
    d->tb = 0;
    mdj_plat_off(d);
    mdj_vinyl_start(d, t);
    return;
  }
  int64_t w;
  int moved;
  int32_t pct = mdj_plat_look(d, &w, &moved);
  int dir = w < 0 ? -1 : w > 0 ? 1 : mdj_plat_dir(d);
  if (moved && dir < 0 && pct >= 6) {
    d->coast = -1;
    d->coast_q16 = mdj_plat_q16(w);
    return;
  }
  if (moved && dir > 0 && (int64_t)pct * 65536 > (int64_t)d->clk.pitch_q16 * 100) {
    d->coast = +1;
    d->coast_q16 = mdj_plat_q16(w);
    return;
  }
  mdj_plat_off(d);
  mdj_vinyl_start(d, moved && dir > 0 ? 16 * 65536 : mdj_plat_q16(w));
}

/* VINYL mode on or off, by its key or by the settings. On, a hand that lies on the top comes down with the next read of
 * the jog, as if it had only just come. Off ends what only VINYL mode has, at once:
 *   - a hand on the top, or a spin after one, lets go of the track. In SLIP the deck is back on it at the switch, with
 *     the hand still there, as on a CDJ;
 *   - the hand's brake, and a start: the deck is at the tempo;
 *   - PAUSE's brake: it is paused. SLIP PAUSE is an ordinary pause then, and the slip is over, as on a CDJ.
 * FINDINGS Addendum 107 §3d */
__attribute__((noinline, unused)) static void mdj_vinyl_set(mdj_deck_t *d, int on) {
  if (!on && d->vinyl) {
    if (mdj_deck_held(d))
      mdj_plat_off(d);
    if (d->slip_paused)
      mdj_slip_over(d);
    d->tb = 0;
    if (d->ramp_dir < 0)
      mdj_deck_stop(d, MDJ_STANDS_HERE);
    mdj_ramp_end(d);
    /* (paused: a silence, and then the stutter. The other way VINYL mode cuts it by itself: mdj_stut_sounds) */
    if (d->stut) {
      d->stut_gap = MDJ_STUT_VGAP;
      d->stut_run = 0;
    }
  }
  if (on && !d->vinyl)
    d->touched = 0;
  d->vinyl = on;
}

/* ---- the jog ----
 * A read: `delta` counts since the last one, dt_us ago, and whether the platter's top is touched.
 *   - An end of the loop is in his hand: the counts are its steps (mdj_adjust_key).
 *   - A hand on the top in VINYL mode, or a spin after one: the track follows the platter.
 *   - A paused deck: the jog looks for a place, frame by frame.
 *   - A deck that plays: nothing here, for the nudge has its own read (mdj_deck_nudge_read) */
static inline void mdj_jog(mdj_deck_t *d, int16_t delta, uint32_t dt_us, int touched) {
  if (mdj_adjust_turns(d, delta, touched))
    return;
  if (!touched)
    d->jump.hand = 0;
  else if (d->vinyl && !d->touched && mdj_jump_asked(d)) {
    /* a hand comes down while a jump waits. As on a CDJ-2000NXS2 the music plays on until the jump, whatever the hand
     * does, and then the hand holds the deck where it has landed (mdj_jump_make) */
    d->jump.hand = 1;
    return;
  }
  int was_touched = d->touched, was_held = mdj_deck_held(d), grab = 0;
  if (was_touched != touched && d->vinyl) { /* the hand comes down, or goes */
    if (touched) {
      mdj_jump_drop(d);
      /* SLIP: the track runs on from here, though the platter may never turn */
      if (!d->from_end)
        mdj_slip_begins(d);
      /* down: the sound leaves the stretcher, where it is heard. (After a spin it goes round it already) */
      if (!was_held)
        mdj_stretch_land(d);
      /* (the platter still drives the track, under the hand now) */
      d->coast = 0;
      d->tb = 0;
      if (!was_held && d->clk.playing) {
        /* the deck was playing. A start is over, PAUSE's brake goes on to its end, and with a brake time the deck
         * brakes under the hand until that turns the platter */
        int32_t sp = (int32_t)(((int64_t)d->clk.pitch_q16 * d->clk.jog_q16) >> 16);
        if (d->ramp_dir >= 0)
          mdj_ramp_end(d);
        if (d->brake_frames > 0 && d->vsa_mode != 2 && d->scratch_model) {
          d->tb = 1;
          d->tb_q16 = sp;
        }
      }
    } else if (d->clk.playing && d->ramp_dir >= 0)
      /* gone, from a deck that plays */
      mdj_vinyl_let_go(d);
    else {
      /* gone, while PAUSE braked: paused at once */
      if (d->ramp_dir < 0)
        mdj_deck_stop(d, MDJ_STANDS_HERE);
      /* (the scratch is over, and nothing starts) */
      d->tb = 0;
      mdj_plat_off(d);
    }
  }
  d->touched = touched;
  /* so many counts dt_us has at the nominal speed, Q16 */
  uint64_t nominal_q16 =
      ((uint64_t)d->ticks_per_rev * d->platter_rpm_x100 * dt_us << 16) / (100ull * 60ull * 1000000ull);
  if (nominal_q16 == 0)
    nominal_q16 = 1;
  if (mdj_deck_held(d)) {
    /* The track follows the platter at 7.99x at most, as on a CDJ. When it is faster, its counts are taken for as many
     * as 7.99x has, and the others are lost for good. What the division leaves goes into the next read */
    int64_t w = mdj_plat_mdps(d);
    if (w < 0)
      w = -w;
    if (w > MDJ_FOLLOW_MDPS) {
      int64_t num = (int64_t)delta * MDJ_FOLLOW_MDPS + d->fol_rem, q = num / w;
      d->fol_rem = num - q * w;
      delta = (int16_t)q;
    } else
      d->fol_rem = 0;
  }
  /* (16x at most. A hard backspin has 5 to 9) */
  int64_t v64 = ((int64_t)delta * ((int64_t)1 << 32)) / (int64_t)nominal_q16;
  if (v64 > (16 << 16))
    v64 = 16 << 16;
  if (v64 < -(16 << 16))
    v64 = -(16 << 16);
  int32_t vel_q16 = (int32_t)v64; /* the platter's speed in this read, x nominal, Q16 */
  if (mdj_deck_held(d)) {         /* the hand on the top, or a spin after one */
    /* (it turns the platter back at the track's end: the deck plays again) */
    if ((d->reverse ? delta > 0 : delta < 0) && mdj_deck_at_end(d))
      d->clk.playing = d->from_end = 1;
    /* (it slips also when SLIP comes on under the hand, or PLAY; but not on a deck that is merely paused, which is
     * scratched all the same) */
    if (!d->from_end)
      mdj_slip_begins(d);
    /* the hand rests and the deck brakes (mdj_jog_apply), until the platter turns: from here on it scratches */
    if (d->tb) {
      if (!delta)
        return;
      d->tb = 0;
      grab = 1;
    }
    if (d->scratch_model) {
      /* The track goes by the platter's place. All in counts since the hand came down, in Q16 where they are parts of
       * one:
       *   count    what the jog has said: the platter is in [count, count+1)
       *   est      where it is by our estimate: it runs on at the hand's speed, but stays in there
       *   vel      the hand's speed, averaged over about sc_window counts
       *   aud      how far the track has come, at 1.8 s for a turn at 1x
       *   command  the track's speed: vel + (est - aud) / corr. It goes as fast as the hand, and makes up gently for
       *            what it is behind
       * By speed alone, slow movements would warble: at a quarter of the speed there is only now and then a count in a
       * read. FINDINGS Addendum 52 §2 */
      uint32_t tau_min = d->sc_tau_us ? d->sc_tau_us : 4000, tau_max = d->sc_tau_max_us ? d->sc_tau_max_us : 60000,
               corr = d->sc_corr_us ? d->sc_corr_us : 20000, K = d->sc_window ? d->sc_window : 16;
      /* counts a second at the nominal speed, Q16 */
      int64_t nom_tps_q16 = ((int64_t)d->ticks_per_rev * d->platter_rpm_x100 << 16) / 6000ll;
      /* counts to a frame of the track, Q20. (In Q16 that would be 0.8 % off for a platter of 100 counts a turn) */
      int64_t tpf_q20 =
          ((int64_t)d->ticks_per_rev * d->platter_rpm_x100 << 20) / (6000ll * (int64_t)(d->rate ? d->rate : 44100));
      int64_t err_q16 = 0;
      /* it begins anew here: the hand has just come down or begun to turn; or there was a relocation; or the clock
       * could not follow. Nothing is made up for that was never played */
      int anchor = !was_held || grab || d->sc_jump_gen != d->jump_gen || d->sc_stalled;
      /* (the hand has just come down: its speed as it is, for a CDJ stops dead under the hand) */
      if (!was_held || grab)
        d->sc_vel_q16 = vel_q16;
      else {
        /* the average has a time constant that holds about K counts: long for a slow hand, short for a fast one. It
         * goes on also where the rest begins anew, or a clock that cannot follow would never see the hand turn round */
        int64_t speed_q16 = d->sc_vel_q16 < 0 ? -(int64_t)d->sc_vel_q16 : (int64_t)d->sc_vel_q16;
        if (speed_q16 < 256)
          speed_q16 = 256;
        /* the hand's counts a second, Q16 */
        int64_t tps_q16 = (speed_q16 * nom_tps_q16) >> 16;
        if (tps_q16 < 1)
          tps_q16 = 1;
        int64_t tau = ((int64_t)K << 16) * 1000000ll / tps_q16;
        if (tau < (int64_t)tau_min)
          tau = tau_min;
        if (tau > (int64_t)tau_max)
          tau = tau_max;
        int32_t alpha = (int32_t)(((int64_t)dt_us << 16) / (tau + dt_us));
        d->sc_vel_q16 += (int32_t)(((int64_t)(vel_q16 - d->sc_vel_q16) * alpha) >> 16);
      }
      if (!anchor) {
        /* the estimate runs on at the hand's speed ... */
        d->sc_est_q16 += ((int64_t)d->sc_vel_q16 * (int64_t)(((int64_t)dt_us * nom_tps_q16) / 1000000ll)) >> 16;
        d->sc_plat += delta;
        /* ... and stays where the counts allow. (Products and no shifts: the count can be below 0) */
        {
          int64_t lo = d->sc_plat * 65536, hi = lo + 65535;
          if (d->sc_est_q16 < lo)
            d->sc_est_q16 = lo;
          if (d->sc_est_q16 > hi)
            d->sc_est_q16 = hi;
        }
        /* how far the track has come, in counts, Q16. (sc_grab_pos has moved with each turn of a loop) */
        int64_t aud_q16 = (((d->clk.pos - d->sc_grab_pos) >> 16) * tpf_q20) >> 20;
        /* (REV: the hand drives the clock backwards) */
        if (d->reverse)
          aud_q16 = -aud_q16;
        err_q16 = d->sc_est_q16 - aud_q16; /* > 0: the hand is ahead */
        /* (more than half a turn apart: something else has moved the clock) */
        if (err_q16 > ((int64_t)d->ticks_per_rev << 15) || err_q16 < -((int64_t)d->ticks_per_rev << 15))
          anchor = 1;
      }
      if (anchor) { /* the estimate is where the track is, and this read's counts go on from there */
        d->sc_plat = 0;
        d->sc_grab_pos = d->clk.pos;
        d->sc_est_q16 = 0;
        d->sc_jump_gen = d->jump_gen;
        d->sc_stalled = 0;
        d->sc_plat += delta;
        {
          int64_t lo = d->sc_plat * 65536, hi = lo + 65535;
          if (d->sc_est_q16 < lo)
            d->sc_est_q16 = lo;
          if (d->sc_est_q16 > hi)
            d->sc_est_q16 = hi;
        }
        err_q16 = d->sc_est_q16;
      }
      /* how many counts the platter makes in corr at 1x, Q16 */
      int64_t nom_corr_q16 = (nom_tps_q16 * (int64_t)corr) / 1000000ll;
      if (nom_corr_q16 < 1)
        nom_corr_q16 = 1;
      int64_t v = (int64_t)d->sc_vel_q16 + (err_q16 * 65536) / nom_corr_q16;
      if (v > (16 << 16))
        v = 16 << 16;
      if (v < -(16 << 16))
        v = -(16 << 16);
      d->jog_vel_q16 = (int32_t)v;
    } else {
      /* The track goes by the platter's speed alone (scratch_model=0 in the settings): as it is when the hand comes
       * down, then smoothed a little, 3/4 of the old and 1/4 of the new */
      if (!was_held || grab)
        d->jog_vel_q16 = vel_q16;
      else
        d->jog_vel_q16 = (d->jog_vel_q16 * 3 + vel_q16) / 4;
    }
  } else if (!d->clk.playing && !d->scan) {
    /* a paused deck: the counts move its place, 1.8 s of the track a turn, 20.7 frames a count at 44.1 kHz. REV turns
     * them round. (Not at the track's end: a platter that still turns, or is only touched, is no hand that takes the
     * deck back, and CUE is to find it there: mdj_deck_at_end) */
    if (delta && !mdj_deck_at_end(d)) {
      /* frames of the track to a count, Q16 */
      int64_t fpt_q16 =
          (((int64_t)(d->rate ? d->rate : 44100) * 6000) << 16) /
          ((int64_t)(d->platter_rpm_x100 ? d->platter_rpm_x100 : 3333) * (d->ticks_per_rev ? d->ticks_per_rev : 2048));
      int64_t by = (int64_t)delta * fpt_q16 * 65536 * (d->reverse ? -1 : 1);
      if (!d->vinyl) {
        /* CDJ mode: P moves by whole steps of 1/150 s, and the stutter follows it. On a cue point the jog does nothing,
         * as on a CDJ: a tap of SEARCH comes first. DECISIONS Q249 */
        if (!d->stut_cue) {
          int64_t st = mdj_search_step(d, 1), k;
          if (st < 0)
            st = -st;
          d->stut_acc += by;
          k = d->stut_acc / st;
          if (k) {
            d->stut_acc -= k * st;
            mdj_stut_move(d, k * st);
          }
        }
      } else if (mdj_pj_move(d, by))
        /* VINYL mode: a frame search, and PLAY will play from the playhead. (Counts that come while the stretcher still
         * plays something out are lost) */
        d->pj_land = 0;
    }
  }
}

/* the nudge at time `at` of the reads' clock: on a deck that plays, with no hand that scratches; else 0. The CDJ's
 * bend, a share of the nominal speed, beside the fader's tempo (mdj_nudge.h) */
static inline void mdj_deck_nudge_eval(mdj_deck_t *d, int64_t at) {
  mdj_nudge_expire(&d->nudge, at);
  d->nudge_q16 = d->clk.playing && !mdj_deck_held(d)
                     ? mdj_nudge_rel_q16(mdj_nudge_bend_q16(&d->nudge, at, d->ticks_per_rev), d->clk.pitch_q16)
                     : 0;
}

/* a read of the jog for the nudge: its counts (JOG_DIR= is in them), and the time since the read before. The nudge
 * works where the top is not touched: always in CDJ mode, and on the rim in VINYL mode. Under a hand that scratches,
 * and in a spin after it, the counts are the track's, and the nudge begins afresh after them. Every read also goes to
 * the platter's speed meter, and asks whether a spin is over. DECISIONS Q174 */
__attribute__((noinline, unused)) static void mdj_deck_nudge_read(mdj_deck_t *d, int32_t count, int64_t dt_us) {
  d->nudge_age = 0;
  mdj_nudge_read(&d->plat, count, dt_us);
  if (d->coast)
    mdj_coast_check(d, 0);
  if (d->adjust_hand == 1 && !mdj_adjusts(d) && !mdj_platter_turns(d))
    d->adjust_hand = 0;
  if (mdj_deck_held(d) || d->jump.hand || d->adjust_hand || mdj_adjusts(d)) {
    mdj_nudge_reset(&d->nudge);
    count = 0;
  }
  mdj_nudge_read(&d->nudge, count, dt_us);
  mdj_deck_nudge_eval(d, d->nudge.now);
}

/* what bends the clock's rate, Q16: PITCH BEND, and the nudge beside it. With MASTER TEMPO the nudge is in the
 * stretcher's tempo instead, so that the key stays. DECISIONS Q155 */
static inline int32_t mdj_clock_bend(const mdj_deck_t *d) {
  const int32_t nudge = d->master_tempo && mdj_deck_on_stretch(d) ? 0 : d->nudge_q16;
  return nudge + d->bend_q16;
}

/* the clock's rate for the next n frames: the platter or the tempo, with SEARCH, the bends, the ramps, REV and the
 * frame search in it */
static inline void mdj_jog_apply(mdj_deck_t *d, uint32_t n) {
  if (mdj_deck_held(d)) {
    if (d->tb) {
      /* a hand rests on the platter: the speed goes down as at PAUSE, from the tempo to a stand in brake_frames */
      int64_t bf = d->brake_frames > 0 ? d->brake_frames : 1, num = (int64_t)d->clk.pitch_q16 * n + d->tb_rem;
      int32_t step = (int32_t)(num / bf);
      d->tb_rem = num - step * bf;
      if (d->tb_q16 > 0) {
        d->tb_q16 -= step;
        if (d->tb_q16 < 0)
          d->tb_q16 = 0;
      } else if (d->tb_q16 < 0) {
        d->tb_q16 += step;
        if (d->tb_q16 > 0)
          d->tb_q16 = 0;
      }
      d->jog_vel_q16 = d->tb_q16;
    }
    /* (by speed alone: the tempo times the hand's speed. By place the rate is set below, and the fader has no part in
     * it) */
    d->clk.jog_q16 = d->jog_vel_q16;
  } else {
    d->clk.jog_q16 = d->scan ? d->scan * MDJ_SCAN_Q16 : 65536 + mdj_clock_bend(d); /* SEARCH: 4x, that way */
    if ((d->nudge_q16 || d->bend_q16) && d->clk.playing && !d->scan)
      mdj_deck_own_timing(d);
    /* (left from a hand, when VINYL mode was switched off under it: back to nominal, unheard) */
    if (d->jog_vel_q16 != 65536) {
      int32_t e = 65536 - d->jog_vel_q16;
      if (e > -8 && e < 8)
        d->jog_vel_q16 = 65536;
      else
        d->jog_vel_q16 += e / 8;
    }
  }
  if (d->ramp_dir) { /* PLAY's or PAUSE's ramp */
    int64_t frames = d->ramp_dir < 0 ? d->brake_frames : d->start_frames;
    if (frames < 1)
      frames = 1;
    /* (what the division leaves goes into the next step: exact over the whole ramp) */
    int64_t num = (int64_t)65536 * n + d->ramp_rem;
    int32_t step = (int32_t)(num / frames);
    d->ramp_rem = num - step * frames;
    if (d->ramp_dir < 0) {
      d->ramp_q16 -= step;
      if (d->ramp_q16 <= 0)
        mdj_deck_stop(d, MDJ_STANDS_HERE);
    } else {
      d->ramp_q16 += step;
      if (d->ramp_q16 >= 65536)
        mdj_ramp_end(d);
    }
    if (d->ramp_dir)
      d->clk.jog_q16 = (int32_t)(((int64_t)d->clk.jog_q16 * d->ramp_q16) >> 16);
  }
  mdj_clock_update_rate(&d->clk);
  if (mdj_deck_held(d) && d->scratch_model) {
    /* by place: the hand's speed IS the rate, whatever the fader says, as with a record. So a deck at -100 % still
     * scratches */
    d->clk.rate_q32 = mdj_clock_frames(&d->clk, (int64_t)d->jog_vel_q16 * 65536);
  }
  /* REV */
  if (d->reverse)
    d->clk.rate_q32 = -d->clk.rate_q32;
  if (mdj_pj_on(d)) {
    /* the frame search: towards its target and never past it. That way is the scrub that is heard. (REV is in the
     * target already) */
    int64_t e = d->pj_target - d->clk.pos, den = n > MDJ_PJ_TAU ? (int64_t)n : MDJ_PJ_TAU, r = e / den,
            lim = (int64_t)16 << 32;
    d->clk.rate_q32 = r > lim ? lim : r < -lim ? -lim : r;
  }
}

/* How many frames does the ramp cost that spins the deck up? By so many the deck is behind, as the ramp ends, one that
 * had its tempo all the while. BEAT SYNC starts a deck that much further on (app_sync_aim), so that it is on the beat
 * when it has spun up. The ramp goes in steps of 64 of the clock's frames, each played at the share of the tempo that
 * it reaches (mdj_jog_apply): half its length, less half a step. 0: there is none, or it is PAUSE's brake. FINDINGS
 * Addendum 100 §16 */
__attribute__((noinline, unused)) static int64_t mdj_ramp_cost(const mdj_deck_t *d) {
  if (d->ramp_dir <= 0)
    return 0;
  int64_t length = d->start_frames > 0 ? d->start_frames : 1;
  int64_t missing = 65536 - d->ramp_q16; /* of the full speed, now: all of it, or as much as a brake has taken */
  int64_t steps = (missing * length - 1) / (65536 * 64); /* the steps that stay below full speed */
  /* what they cost, in the clock's frames */
  int64_t lost_q16 = 64 * steps * missing - (int64_t)65536 * 64 * 64 * steps * (steps + 1) / (2 * length);
  int64_t clock_q16 = d->clk.pitch_q16; /* the clock's speed at the tempo */
  if (mdj_deck_on_stretch(d)) {         /* ... for the stretcher that is the key's: the tempo is made there */
    int64_t key_q16 = mdj_key_q16(d->key_shift);
    clock_q16 = d->master_tempo ? key_q16 : (clock_q16 * key_q16) >> 16;
  }
  int64_t rate_q16 = (clock_q16 * d->clk.base_q16) >> 16;
  return (lost_q16 * rate_q16) >> 32;
}

/* ---- REV ----
 * Its key says which way the deck is to play (rev_asked), and the deck does it (reverse). As on a CDJ (FINDINGS
 * Addendum 107 §3d; DECISIONS Q315, Q318):
 *   - With QUANTIZE on, a deck that runs turns round on the next mark of its beat, both ways: on a whole, a half, a
 *     quarter or an eighth of one, by QUANTIZE BEAT VALUE. So its beat stays on the master's. Pressed once more before
 *     that, the deck does not turn.
 *   - With QUANTIZE off, or without a beat grid, it turns at once. So it does while it does not run by itself: paused,
 *     or under a hand.
 *   - In SLIP the track runs on forwards behind it, and with REV off the deck is back there. After MDJ_REV_BEATS beats
 *     REV is over by itself, and its key begins it anew */

/* REV in SLIP lasts for so many beats of the track behind it, at any tempo */
#define MDJ_REV_BEATS 8

/* it has begun where the track was at `line`, 32.32 */
static inline void mdj_rev_counts(mdj_deck_t *d, int64_t line) {
  const int64_t lasts = MDJ_REV_BEATS * (int64_t)mdj_beatlen_at(d, mdj_frame_at(line));
  const int64_t most = MDJ_POS_MAX - (line >> 32); /* (a damaged grid can have beats of hours) */
  d->rev_end = line + ((lasts < most ? lasts : most) << 32);
}

/* is REV all that holds this slip? */
static inline int mdj_rev_slips(const mdj_deck_t *d) {
  return d->reverse && d->slipping && !d->loop_active && !d->slip_pad && !d->slip_paused;
}

/* the deck turns round, as the key says, where the clock stands */
static inline void mdj_turn(mdj_deck_t *d) {
  const int back = mdj_rev_slips(d);
  d->reverse = d->rev_asked;
  d->rev_end = MDJ_NOWHERE;
  if (d->reverse)
    mdj_slip_begins(d); /* (not from a plain pause) */
  else if (back)
    mdj_slip_back(d);
}

/* ... on its mark: `here` is where the music has come to, and `past` so much further than the mark, both 32.32. From
 * now on it is where it would be had it turned right there: so its beat runs on, also when the key came a little late.
 * The shadow was not turned, and sets out from `here` */
__attribute__((noinline, unused)) static void mdj_turn_on_mark(mdj_deck_t *d, int64_t here, int64_t past) {
  const int64_t first = (int64_t)1 << 32, turned = here - 2 * mdj_deck_way(d) * past;
  /* (as the key was pressed something else held the slip as well, and that is gone by now: back to the track) */
  if (!d->rev_asked && mdj_rev_slips(d)) {
    mdj_slip_comes_back(d);
    return;
  }
  mdj_slip_unrender(d);
  d->clk.pos = here;
  mdj_stretch_restart(d);
  mdj_turn(d);
  if (d->reverse && d->slipping)
    mdj_rev_counts(d, d->slip_pos - past);
  d->clk.pos = turned < first ? first : turned;
}

/* REV waited for its mark, and something has ended that: another key, a hand, or a hot cue whose jump has come first.
 * The deck turns round now */
static inline void mdj_turn_due(mdj_deck_t *d) {
  if (d->reverse != d->rev_asked && d->jump.what == MDJ_JUMP_NONE)
    mdj_turn(d);
}

static inline void mdj_reverse(mdj_deck_t *d, int on) {
  on = !!on;
  if (on == d->rev_asked)
    return;
  mdj_deck_still_heard(d, 0);
  if (on == d->reverse) { /* (taken back before the deck has turned) */
    d->rev_asked = on;
    if (mdj_jump_goes_back(d->jump.what))
      mdj_jump_drop(d);
    /* (that was the way back of a hot cue let go since, or REV's turn had taken its place: it waits again) */
    if (d->slipping && !mdj_slip_held(d) && !mdj_jump_ask_beat(d, MDJ_JUMP_SLIP))
      mdj_slip_back(d);
    return;
  }
  mdj_slip_back_now(d); /* (a hot cue's way back that waits: before this key counts) */
  d->rev_asked = on;
  if (!mdj_jump_ask_beat(d, mdj_rev_slips(d) ? MDJ_JUMP_SLIP : MDJ_JUMP_TURN))
    mdj_turn(d);
}

/* ---- BEAT JUMP, BEAT LOOP ---- */

/* BEAT JUMP from the frame `ref` of the music, now. A loop that runs moves along, and the CUE point on its start */
__attribute__((noinline, unused)) static void mdj_beat_jump_go(mdj_deck_t *d, int64_t ref, int beats) {
  const uint32_t beat = mdj_beatlen_at(d, ref < 0 ? 0 : (uint32_t)ref);
  /* (and one that the music is still to play into, which goes on waiting) */
  const int pend = d->loop_active && d->loop_pend == d->loop_in;
  if (mdj_deck_loops(d)) {
    /* (one that the track's end has cut can go back. Forwards a loop goes where all of it finds room) */
    const int64_t in = (int64_t)d->loop_in + (int64_t)beats * beat, out = in + mdj_loop_size(d);
    if (in >= 1 && (beats < 0 || out <= mdj_clock_end(&d->clk) >> 32)) {
      mdj_adjust_over(d);
      const int cued = d->cue == d->loop_in;
      mdj_loop_ends(d, (uint32_t)in, out);
      if (cued)
        mdj_loop_cues(d);
    }
  }
  /* (the deck stands: if this takes it to its end, it was moved there and has not played up to it) */
  if (mdj_deck_stopped(d))
    d->end_stopped = 1;
  mdj_deck_seek(d, mdj_beats_on(d, ref, beats));
  if (pend)
    mdj_loop_arm(d, mdj_pos(d), beat);
}

/* BEAT JUMP, `beats` on, or back below 0. With QUANTIZE the music plays on to the next beat and goes from there,
 * without it it goes at once from where it is, both as on a CDJ-2000NXS2. A deck that does not run by itself goes, with
 * QUANTIZE, from the beat that it is in (which may begin before the file does) */
static inline void mdj_beat_jump(mdj_deck_t *d, int beats) {
  if (!d->grid.n || !beats || mdj_jump_first(d))
    return;
  mdj_slip_back_now(d);
  d->jump.beats = (int16_t)beats;
  if (mdj_jump_ask_beat(d, MDJ_JUMP_BEATS))
    return;
  const uint32_t pos = mdj_deck_shown_pos(d);
  mdj_beat_jump_go(d, d->quantize ? mdj_grid_prev_beat(&d->grid, pos, d->rate) : pos, beats);
}

/* BEAT LOOP: a loop of its size from here, or out of the one that runs */
static inline void mdj_beat_loop(mdj_deck_t *d) {
  if (d->loop_active) {
    mdj_loop_leave(d);
    return;
  }
  int q = MDJ_LOOP_SIZES_Q[d->autoloop_i];
  if (q >= 4)
    mdj_auto_loop(d, q / 4);
  else
    mdj_auto_loop(d, -(4 / q));
}

/* ... and its size, so many steps larger or smaller. A loop that runs gets it at once */
static inline void mdj_beat_loop_size(mdj_deck_t *d, int delta) {
  int i = d->autoloop_i + delta;
  if (i < 0)
    i = 0;
  if (i >= MDJ_LOOP_SIZES_N)
    i = MDJ_LOOP_SIZES_N - 1;
  d->autoloop_i = i;
  if (mdj_deck_loops(d))
    mdj_loop_resize(d, (int64_t)mdj_beatlen_at(d, d->loop_in) * MDJ_LOOP_SIZES_Q[i] / 4);
}
