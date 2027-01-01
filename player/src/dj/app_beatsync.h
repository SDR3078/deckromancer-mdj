/* app_beatsync.h — BEAT SYNC, MASTER and KEY SYNC: the keys, true time, the deck put on the master's beat, and each
 * start that waits for it.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what.
 *
 * "Under the lock" says that the caller holds the deck lock. */

/* ---------- the time, true time (mdj_tclk.h; FINDINGS Addendum 100 §3), and the deck's tempo ---------- */
/* the player's time: the clock's on the unit, and in the simulator that of the sound rendered so far */
__attribute__((noinline, unused)) static int64_t app_now(app_t *a) {
  return a->simu.sim ? a->simu.sim_now_us : mdj_now_us();
}

/* the simulator without a network: then it is the other player as well, and its own beat thread */
static int app_sim_alone(const app_t *a) {
  return a->simu.sim && !a->simu.sim_net;
}

/* a kernel time as a true one. The sync (mdj_sync.h) is given true times only: now, a packet's arrival, a key's
 * press */
static int64_t app_true_us(app_t *a, int64_t kernel_us) {
  return mdj_tclk_us(&a->net.tclk, kernel_us);
}

static int64_t app_true_now(app_t *a) {
  return app_true_us(a, app_now(a));
}

/* at the start: what this kernel is known to lose. The sim's own clock is the time it has rendered, which is right */
static void app_clock_start(app_t *a) {
  struct utsname u;
  int32_t loss = 0;
  if (!app_sim_alone(a) && uname(&u) == 0)
    loss = mdj_tclk_assumed(u.release);
  mdj_tclk_init(&a->net.tclk, loss, app_now(a));
}

/* the log's line: the clock in use, and what was measured since the last line */
static void app_clock_say(app_t *a, int64_t now) {
  mdj_tclk_t *c = &a->net.tclk;
  int64_t span = 0;
  int64_t loss = mdj_tclk_measured(c, &span);
  double in_use = 1.0 + c->loss / (double)MDJ_TCLK_ONE;
  double measured = 1.0 + (double)loss / MDJ_TCLK_ONE;
  fprintf(stderr, "clock: %.4f true seconds a kernel second (measured %.5f over %d s)\n", in_use, measured,
          (int)((span + 500000) / 1000000));
  mdj_tclk_logged(c);
  a->net.clock_log_us = now;
}

#define MDJ_CLOCK_LOG_US 60000000

/* once a pass: the kernel's clock measured against the DAC's frames; said at the first measurement, once a minute, and
 * where it changed */
static void app_clock_step(app_t *a, int64_t now) {
  mdj_tclk_t *c = &a->net.tclk;
  if (!mdj_tclk_due(c, now))
    return;
  int64_t at_us;
  uint32_t frames, run;
  if (!mdj_oc_played(&a->au.oc, &at_us, &frames, &run))
    return;
  int32_t was = c->loss;
  if (!mdj_tclk_take(c, at_us, frames, run))
    return;
  int first = !a->net.clock_log_us;
  int minute = now - a->net.clock_log_us >= MDJ_CLOCK_LOG_US;
  if (first || minute || c->loss != was)
    app_clock_say(a, now);
}

MDJ_NEEDS_DECK_LOCK
static void app_set_pitch(app_t *a) {
  if (a->dk.deck) {
    a->dk.deck->clk.pitch_q16 = a->dk.pitch_q16;
    mdj_clock_update_rate(&a->dk.deck->clk);
  }
}

static const char *app_peer_label(app_t *a) {
  return a->lnk.peer_name[0] ? a->lnk.peer_name : "the other player";
}

/* a device on the Pro DJ Link network by number: "player 2 (CDJ-2000nexus)" */
static const char *app_pl_label(app_t *a, uint8_t num, char *s, size_t n) {
  mdj_peer_t *p = mdj_sync_peer(&a->net.sync, num);
  const char *nm = p && p->name[0] ? p->name : "?";
  if (num >= 1 && num <= 6)
    snprintf(s, n, "player %u (%s)", num, nm);
  else
    snprintf(s, n, "device %u (%s)", num, nm);
  return s;
}

static int app_pl_players(app_t *a) {
  int n = 0;
  for (int i = 0; i < a->net.sync.npeer; i++)
    if (!a->net.sync.peer[i].is_mixer)
      n++;
  return n;
}

/* SYNC went off: the message. The fader takes over where it passes the tempo the deck kept, so that place is in it.
 * SYNC follows further than the fader's range may reach: then its end gets the deck back (mdj_sync_fader). (39 letters
 * fit the deck's line) */
static void app_sync_off_toast(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  char at[16], text[48];
  if (!s->takeover) {
    app_toast(a, "BEAT SYNC OFF");
    return;
  }
  const int32_t most = 65536 + app_range_q16(a), least = 65536 - app_range_q16(a);
  mdj_ui_percent_text(s->pitch_q16 > most ? most : s->pitch_q16 < least ? least : s->pitch_q16, at, sizeof at);
  snprintf(text, sizeof text, "SYNC OFF: FADER TAKES OVER AT %s", at);
  app_toast(a, text);
}

/* SYNC went on: the message. On a track that rekordbox has not analysed there is nothing to line up, and a CDJ says so
 * then, and at the load of such a track (DECISIONS Q309) */
#define MDJ_NEEDS_BEATS "SYNC NEEDS REKORDBOX'S ANALYSIS"

static void app_sync_on_toast(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  const char *text = mdj_sync_master_peer(s) ? "BEAT SYNC ON" : "BEAT SYNC ON: ASKING FOR A MASTER";
  if (!app_pl_players(a))
    text = "SYNC: NO PLAYER ON THE LINK";
  if (s->no_beats && a->trk.have_track)
    text = MDJ_NEEDS_BEATS;
  app_toast(a, text);
}

/* ... the load's: once no other message of it stands. Once a pass, under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_needs_beats(app_t *a) {
  if (!a->net.needs_beats || app_ui_ms(a) < a->ui.toast_until_ms)
    return;
  a->net.needs_beats = 0;
  app_toast(a, MDJ_NEEDS_BEATS);
}

/* a new track has just come onto the deck: with beats it is put on the master's beat as it starts; without, its own
 * fader's tempo from now on (mdj_sync_new_track). Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_new_track(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  mdj_sync_new_track(s, a->dk.deck->grid.n > 0);
  a->net.wait.by_us = 0;
  a->net.needs_beats = s->sync && !s->master && s->no_beats;
  if (!a->net.needs_beats)
    return;
  a->dk.pitch_q16 = s->pitch_q16;
  app_set_pitch(a);
}

/* the role changed under a call into the sync (a status, a sync control, the housekeeping): the tempo, the screen and
 * the log follow. handover: the change was a handover we did not ask for (the master stopped and named us, or fell
 * silent). Under the lock. */
MDJ_NEEDS_DECK_LOCK
static void app_sync_role(app_t *a, int was_m, int was_s, int handover, const char *by) {
  mdj_sync_t *s = &a->net.sync;
  char lb[48];
  if (s->master && !was_m) { /* we are master: the tempo the deck plays at stays */
    a->dk.pitch_q16 = mdj_sync_fader(s, a->dk.fader_q16, app_range_q16(a));
    app_set_pitch(a);
    app_toast(a, handover ? "MASTER (HANDOVER)" : "MASTER");
    fprintf(stderr, "sync: master taken%s (%s)%s\n", handover ? " in a handover" : "", by,
            s->takeover ? ": the tempo stays, the fader takes over where it passes through it" : "");
  } else if (!s->master && was_m) { /* master went elsewhere */
    mdj_peer_t *m = mdj_sync_master_peer(s);
    int dropped = s->sync_dropped;
    s->sync_dropped = 0;
    app_toast(a, s->sync   ? "MASTER MOVED: SYNC FOLLOWS IT"
                 : dropped ? "MASTER MOVED: SYNC OFF (PLAYING)"
                           : "MASTER MOVED TO ANOTHER PLAYER");
    fprintf(stderr, "sync: master moved to %s%s\n", m ? app_pl_label(a, m->num, lb, sizeof lb) : "another player",
            s->sync   ? ": our SYNC is on, we follow it"
            : dropped ? ": two masters, we play: SYNC off rather than jump to its tempo (free at this tempo)"
                      : ": SYNC off, free at this tempo");
  } else if (was_s && !s->sync && !s->master) { /* SYNC switched off from outside (a mixer) */
    if (!s->takeover) {
      a->dk.pitch_q16 = a->dk.fader_q16;
      app_set_pitch(a);
    }
    app_sync_off_toast(a);
    fprintf(stderr, "sync: SYNC off (%s)\n", by);
  } else if (!was_s && s->sync && !s->master) {
    app_sync_on_toast(a);
    fprintf(stderr, "sync: SYNC on (%s)\n", by);
  }
}

/* a deck leaves SYNC at the tempo it matched, not at the one that moment's correction gave it: beside the master it
 * stays then (as when it takes MASTER: mdj_sync_take_master). Before SYNC goes off, under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_keep_match(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  if (!s->sync || s->master || !s->driving)
    return;
  s->pitch_q16 = s->target_q16;
  a->dk.pitch_q16 = s->pitch_q16;
  app_set_pitch(a);
}

/* the SYNC key. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_press(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  /* (it goes off) */
  if (s->sync)
    app_sync_keep_match(a);
  mdj_sync_press(s, app_true_now(a));
  int np = app_pl_players(a);
  if (s->master)
    app_toast(a, s->sync_wanted ? "SYNC ON (THIS DECK IS MASTER)" : "SYNC OFF (THIS DECK IS MASTER)");
  else if (s->sync)
    app_sync_on_toast(a);
  else {
    app_sync_off_toast(a);
    if (!s->takeover) {
      a->dk.pitch_q16 = a->dk.fader_q16;
      app_set_pitch(a);
    }
  }
  fprintf(stderr, "sync: SYNC %s (%d player%s heard%s)\n",
          s->master ? (s->sync_wanted ? "on, kept for when we are not master" : "off, kept for when we are not master")
          : s->sync ? "ON"
          : s->takeover ? "off, fader takeover armed"
                        : "off",
          np, np == 1 ? "" : "s", s->elect_num ? ", asking one to be master" : "");
}

/* the MASTER key, which is SHIFT and SYNC. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_master_press(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  int was = s->master;
  char lb[48];
  mdj_sync_master_press(s, app_true_now(a));
  /* the master's tempo is its own fader's. After SYNC that holds from where the fader passes the tempo that the deck
   * has, so that it does not lurch */
  if (s->master && !was) {
    a->dk.pitch_q16 = mdj_sync_fader(s, a->dk.fader_q16, app_range_q16(a));
    app_set_pitch(a);
    app_toast(a, "MASTER");
    fprintf(stderr, "sync: MASTER: taken (nobody else had it)\n");
  } else if (!s->master && was) {
    app_toast(a, s->sync ? "MASTER OFF: SYNC FOLLOWS" : "MASTER OFF");
    fprintf(stderr, "sync: MASTER: released%s\n", s->sync ? " (SYNC on: we follow whoever takes it)" : "");
  } else if (s->master) {
    app_toast(a, "MASTER: HANDING OVER");
    fprintf(stderr, "sync: MASTER: pressed while handing it over to player %u: kept\n", s->mh);
  } else if (s->req_to) {
    char m[40];
    snprintf(m, sizeof m, "MASTER: ASKING PLAYER %u", s->req_to);
    app_toast(a, m);
    fprintf(stderr, "sync: MASTER: asking %s to hand it over\n", app_pl_label(a, s->req_to, lb, sizeof lb));
  } else if (!s->my_num) {
    /* (master with no number: two masters once it has one) */
    app_toast(a, a->cfg.set.prolink ? "MASTER: NO PLAYER NUMBER YET" : "MASTER: PRO DJ LINK IS OFF");
    fprintf(stderr, "sync: MASTER: no player number (%s): not taken\n",
            a->cfg.set.prolink ? "the claim is not done" : "prolink=0");
  }
}

/* KEY SHIFT by hand: steps of a semitone, -12..+12; KEY SYNC off (the hand wins) */
MDJ_NEEDS_DECK_LOCK
static void app_key_shift(app_t *a, int delta) {
  if (!a->dk.deck)
    return;
  int n = a->dk.deck->key_shift + delta;
  if (n < -12)
    n = -12;
  if (n > 12)
    n = 12;
  a->dk.key_sync = 0;
  a->dk.deck->key_sync = 0;
  mdj_key_shift_set(a->dk.deck, n);
  char m[32];
  snprintf(m, sizeof m, "KEY %+d", a->dk.deck->key_shift);
  app_toast(a, a->dk.deck->key_shift ? m : "KEY 0 (ORIGINAL)");
  mdj_sync_touch(&a->net.sync);
}

/* KEY SYNC: key_shift follows the master's sounding key (the nearest Camelot-compatible one, mdj_keyname.h) while on.
 * The master's key comes from a CDJ-3000's status or another MDJ's beacon; older CDJs do not send one, and KEY SYNC
 * then waits. */
MDJ_NEEDS_DECK_LOCK
static void app_key_sync_update(app_t *a) {
  mdj_deck_t *d = a->dk.deck;
  if (!a->dk.key_sync || !d)
    return;
  mdj_peer_t *m = mdj_sync_master_peer(&a->net.sync);
  if (!m || a->net.sync.master || m->key < 0)
    return;
  int mine = mdj_keyname_index(a->trk.key_raw);
  if (mine < 0)
    return;
  int ms = mdj_key_transpose(m->key, m->key_shift);
  int want = mdj_key_sync_shift(mine, ms);
  if (want != d->key_shift) {
    mdj_key_shift_set(d, want);
    int ki = mdj_key_transpose(mine, want);
    fprintf(stderr, "key sync: %s vs master %s -> %+d semitones (%s)\n", MDJ_KEYS[mine].classic,
            ms >= 0 ? MDJ_KEYS[ms].classic : "?", want, ki >= 0 ? MDJ_KEYS[ki].classic : "?");
    mdj_sync_touch(&a->net.sync);
  }
}

MDJ_NEEDS_DECK_LOCK
static void app_key_sync_toggle(app_t *a) {
  a->dk.key_sync = !a->dk.key_sync;
  if (a->dk.deck)
    a->dk.deck->key_sync = a->dk.key_sync;
  if (a->dk.key_sync) {
    mdj_peer_t *m = mdj_sync_master_peer(&a->net.sync);
    if (!a->dk.deck || !a->dk.deck->kl_ready)
      app_toast(a, "KEY SYNC: NO STRETCHER");
    else if (!m)
      app_toast(a, "KEY SYNC ON (WAITING FOR A MASTER)");
    else if (m->key < 0)
      app_toast(a, "KEY SYNC ON (THE MASTER SENDS NO KEY)");
    else
      app_toast(a, "KEY SYNC ON");
    app_key_sync_update(a);
  } else {
    if (a->dk.deck)
      mdj_key_shift_set(a->dk.deck, 0);
    app_toast(a, "KEY SYNC OFF");
  }
  fprintf(stderr, "key sync: %s\n", a->dk.key_sync ? "on" : "off");
  mdj_sync_touch(&a->net.sync);
}

/* ---- the deck put on the master's beat (DECISIONS Q309, Q311, Q312; FINDINGS Addendum 107) ----
 * Two ways, a CDJ-2000NXS2's:
 *   the start   PLAY, a hot cue on a deck that stood, SEARCH let go, the next track by itself, TRACK SEARCH
 *               (app_sync_start). Never from before the place where the deck stands: where the beat of the master comes
 *               to meet that place it waits for it in silence, and starts there, to the output frame;
 *   the skip    a deck that plays and is to be on the beat now (app_sync_line_up): SYNC was switched on, or it has been
 *               away and runs by itself again.
 * What keeps it there afterwards is in mdj_sync.h. All of this under the deck lock. The aiming is the main loop's; the
 * keys, from app_play_press on, are the 1 ms reader's too (act_deck_key) */
/* does our deck follow a master's beat? (It may have none to give yet) */
MDJ_NEEDS_DECK_LOCK
static int app_sync_follows(const app_t *a, const mdj_deck_t *d) {
  const mdj_sync_t *s = &a->net.sync;
  return s->sync && !s->master && d && a->trk.have_track && d->grid.n;
}

/* the controller asked for our deck's pitch, its beat judged or not, and the deck given it. 1: the sync drives the
 * deck */
MDJ_NEEDS_DECK_LOCK
static int app_sync_pitch(app_t *a, mdj_deck_t *d, uint32_t bpm, uint32_t phase, int judged, int64_t true_now) {
  mdj_sync_t *s = &a->net.sync;
  int drives = mdj_sync_control(s, bpm, phase, judged, true_now);
  if (drives && d->clk.pitch_q16 != s->pitch_q16) {
    a->dk.pitch_q16 = s->pitch_q16;
    d->clk.pitch_q16 = a->dk.pitch_q16;
    mdj_clock_update_rate(&d->clk);
  }
  return drives;
}

/* The deck against the master's beat at the moment that counts: when the next period rendered is heard. That is a
 * buffer from now, and after what is still to sound before it (a fade, PLAY's zeros). In VINYL mode the deck also loses
 * way while it spins up (mdj_ramp_cost): it is aimed so much further on, and is on the beat when it has its tempo */
typedef struct {
  uint32_t pos;  /* the frame that period begins with, as the deck stands: the frame heard, not the clock's */
  int64_t beat;  /* a beat there, source frames */
  int64_t tempo; /* source frames an output frame, Q16 */
  int32_t err;   /* our beat less the master's, a beat being 65,536, to the nearest half: + when we are ahead */
} app_aim_t;

/* 1: aimed. 0: there is nothing to aim by (no beat of the master known, or one whose tempo the deck cannot play). The
 * deck has the master's tempo then too, for it is aimed with that: it may still have the old track's, or a correction
 * in it */
MDJ_NEEDS_DECK_LOCK
static int app_sync_aim(app_t *a, mdj_deck_t *d, int64_t now, app_aim_t *m) {
  mdj_sync_t *s = &a->net.sync;
  const int64_t true_now = app_true_us(a, now);
  uint16_t bpm = 0;
  uint8_t beat = 0;
  m->pos = mdj_deck_heard_pos(d);
  m->beat = mdj_beatlen_at(d, m->pos);
  const uint32_t phase = mdj_grid_phase_q16(&d->grid, m->pos, &bpm, &beat, a->trk.rate);
  if (!app_sync_pitch(a, d, bpm, phase, 0, true_now) || s->out_of_range || m->beat <= 0)
    return 0;
  m->tempo = ((int64_t)d->clk.pitch_q16 * d->clk.base_q16) >> 16;
  const int64_t before = app_out_lead_at(a, now) + d->stut_fade + d->stut_zero;
  const int64_t behind = ((before * m->tempo) >> 16) + mdj_ramp_cost(d);
  m->err = mdj_sync_play_err(s, phase - (uint32_t)(behind * 65536 / m->beat), true_now);
  return m->err != MDJ_SYNC_NOERR;
}

/* so near to the beat that the hold takes the rest in unheard */
static int app_sync_near(const app_aim_t *m) {
  const int64_t frames = (int64_t)m->err * m->beat / 65536;
  const int64_t near = (int64_t)MDJ_SYNC_NEAR_US * MDJ_OUT_RATE / 1000000 * m->tempo / 65536;
  return frames <= near && frames >= -near;
}

/* we moved the deck, or somebody did: for a buffer's time the DAC still plays the place before, and nothing is judged
 * by that. A period more, for the output clock reckons that moment anew, and it can come out a little later. And that
 * jump is known now */
#define MDJ_SYNC_HEARD_US 6000

MDJ_NEEDS_DECK_LOCK
static void app_sync_moved(app_t *a, const mdj_deck_t *d, int64_t now) {
  a->net.judge.jump = d->jump_gen;
  a->net.judge.from_us = now + app_out_lead_at(a, now) * 1000000 / mdj_tclk_rate(&a->net.tclk) + MDJ_SYNC_HEARD_US;
}

/* a deck put to `to`: how much of what comes there it needs to have, source frames. A fifth of a second (MASTER TEMPO's
 * stretcher takes half of that at once when it starts afresh, at twice the tempo); in a loop up to its end, for there
 * it turns round. 0: less than that is left of the track. Then nothing is put on the beat any more, and what is left of
 * it plays, from where it stands */
static uint32_t app_sync_needs(const mdj_deck_t *d, int64_t to) {
  const int64_t most = d->rate / 5, out = d->loop_out, end = d->clk.src_frames;
  const int turns = mdj_deck_loops(d) && to < out;
  const int64_t left = (turns ? out : end) - to;
  if (left > most)
    return (uint32_t)most;
  return turns ? (uint32_t)left : 0;
}

/* is it decoded: in the window, or in what is kept ready at a cue point? (What is kept at SLIP's background rolls on
 * with it, and can be gone by the next block) */
static int app_sync_decoded(const mdj_pcm_t *w, uint32_t from, uint32_t frames) {
  if (mdj_pcm_has(w, from, frames))
    return 1;
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
    const mdj_pcm_cue_t *c = &w->cue[i];
    if ((c->valid & 1) && mdj_pcm_holds_from(c->start, c->len, from, frames))
      return 1;
  }
  return 0;
}

/* can the deck play on from there? In the track, and with that much of it decoded: nobody notices a beat further on,
 * but a hole everybody. (After a jump to a place that is no cue point, and as SLIP brings the deck back from afar,
 * there is little or nothing at first) */
static int app_sync_room(const mdj_deck_t *d, int64_t to) {
  const uint32_t needs = app_sync_needs(d, to);
  if (to < 1 || !needs)
    return 0;
  if (!d->clk.win)
    return 1;
  const uint32_t from = to > 8 ? (uint32_t)to - 8 : 0; /* (the filter's taps before it) */
  return app_sync_decoded(d->clk.win, from, needs);
}

/* which player's beat it is, for the log */
static const char *app_sync_whose(app_t *a, char *who, size_t n) {
  mdj_peer_t *m = mdj_sync_master_peer(&a->net.sync);
  return m ? app_pl_label(a, m->num, who, n) : "the master";
}

/* THE SKIP: to the nearest beat, half a beat at most. A whole beat further on where that is before the track's start,
 * or not decoded (just after a jump the window is empty behind the deck). Nothing for it now, no beat of the master's
 * or no room: again at the next pass, but not for ever (MDJ_SYNC_LATE_US) */
MDJ_NEEDS_DECK_LOCK
static void app_sync_line_up(app_t *a, mdj_deck_t *d, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  int64_t *due_us = &a->net.judge.due_us;
  app_aim_t m;
  char who[48];
  if (!*due_us)
    *due_us = now;
  if (now - *due_us > MDJ_SYNC_LATE_US) {
    mdj_sync_lined_up(s, app_true_us(a, now));
    return;
  }
  if (!app_sync_aim(a, d, now, &m)) {
    /* (it kept silent for this) */
    if (d->quiet)
      mdj_quiet_over(d);
    return;
  }
  if (app_sync_near(&m)) {
    if (d->quiet)
      mdj_quiet_over(d);
    mdj_sync_lined_up(s, app_true_us(a, now));
    return;
  }
  const int64_t nearest = -(int64_t)m.err * m.beat / 65536;
  const int64_t by[2] = {nearest, nearest + m.beat};
  for (int i = 0; i < 2; i++) {
    const int64_t to = mdj_deck_moved(d, by[i]);
    if (!app_sync_room(d, to))
      continue;
    mdj_deck_skip(d, (uint32_t)to, by[i]);
    app_sync_moved(a, d, now);
    mdj_sync_lined_up(s, app_true_us(a, now));
    fprintf(stderr, "sync: on the beat of %s: skipped %+.3f beat\n", app_sync_whose(a, who, sizeof who),
            (double)by[i] / (double)m.beat);
    return;
  }
}

/* the deck waits for the beat: silent, `frames` output frames from now on, and then it starts by itself
 * (mdj_quiet_wait). Each pass times that anew, from where the deck stands then (app_sync_waited), until by_us at the
 * latest. 0: that time is over. A deck whose sound is not `here` yet (a slow stick) would give none if it started: it
 * waits on for a beat, for ten seconds at most, and not once its stick is out */
#define MDJ_SYNC_WAIT_MORE_US 100000
#define MDJ_SYNC_SOUND_US     10000000

MDJ_NEEDS_DECK_LOCK
static int app_sync_wait(app_t *a, mdj_deck_t *d, int64_t frames, int here, app_start_t how, int64_t true_now) {
  __typeof__(&a->net.wait) w = &a->net.wait;
  const mdj_peer_t *m = mdj_sync_master_peer(&a->net.sync);
  const int64_t beat_us = m ? m->clk.len_us : 0;
  char who[48];
  if (!w->by_us) {
    w->by_us = true_now + (how == APP_START_KEY ? beat_us / 2 : beat_us) + MDJ_SYNC_WAIT_MORE_US;
    w->sound_us = true_now + MDJ_SYNC_SOUND_US;
    w->how = how;
    fprintf(stderr, "sync: PLAY in phase with %s: waits %.0f ms for its beat\n", app_sync_whose(a, who, sizeof who),
            (double)frames * 1000 / MDJ_OUT_RATE);
  }
  const int sound_comes = !here && !a->dec.src.offline && true_now < w->sound_us;
  if (sound_comes)
    w->by_us = true_now + beat_us + MDJ_SYNC_WAIT_MORE_US;
  if (true_now >= w->by_us)
    return 0;
  mdj_quiet_wait(d, frames > 0 ? (uint32_t)frames : 1);
  return 1;
}

/* does our deck wait for the beat? What moves it meanwhile (the jog, RELOOP, TRACK SEARCH back) does not end that.
 * Another track does, and the keys that stop a deck that plays (below). Under the lock */
MDJ_NEEDS_DECK_LOCK
__attribute__((noinline)) static int app_sync_waits(app_t *a) {
  return a->dk.deck && mdj_deck_waits(a->dk.deck);
}

/* it waits no more, and does not start either */
MDJ_NEEDS_DECK_LOCK
static void app_sync_wait_ends(app_t *a) {
  a->net.wait.by_us = 0;
  if (a->dk.deck)
    mdj_quiet_none(a->dk.deck);
}

/* THE START: the deck has just been told to play (it does so: clk.playing), and has given no sound since. By a key, or
 * by itself: app_start_t. Where the master's beat comes to the deck's own place in the beat within half a beat, the
 * deck waits for it, and starts exactly there. Else that beat was there half a beat ago at most: the DJ's deck starts
 * at once, that much further on; a track that starts by itself waits for the next one, for its first sound is never
 * cut. Up to 3 ms after the beat both start where they stand (MDJ_SYNC_NEAR_US). RELOOP never waits: in a loop there is
 * always a place further on. But no deck starts before its sound is
 * decoded: that takes a moment where a jump has brought it to a place that is no cue point. In BPM SYNC the deck starts
 * at once, with the master's tempo. One the DJ has stopped is left alone, though it may still sound (TRACK SEARCH back
 * moves that one too). The main loop's alone: it reads the clock and the settings. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_start(app_t *a, app_start_t how) {
  mdj_sync_t *s = &a->net.sync;
  mdj_deck_t *d = a->dk.deck;
  if (!app_sync_follows(a, d) || mdj_deck_stopped(d))
    return;
  const int64_t now = app_now(a);
  const int64_t true_now = app_true_us(a, now);
  const int lets_be = s->bpm_sync || mdj_deck_held(d); /* (a hand on the platter: the skip comes when it lets go) */
  app_aim_t m;
  char who[48];
  mdj_quiet_none(d);
  /* (the pause's stutter, or the old place: TRACK SEARCH back) */
  if (!lets_be && !a->net.wait.by_us)
    mdj_sound_ends(d);
  /* (out of that silence it spins up from a stand, and is aimed so: also a deck that did before) */
  if (!lets_be && d->ramp_dir > 0)
    d->ramp_q16 = 0;
  const int aimed = app_sync_aim(a, d, now, &m);
  app_sync_moved(a, d, now);
  if (lets_be || !aimed)
    return;
  /* (just after a pause the stretcher still holds what was not heard) */
  if (m.pos != mdj_pos(d))
    mdj_deck_seek_in_phase(d, m.pos);
  const int near = app_sync_near(&m);
  /* source frames: so much later in the beat the deck's own place lies */
  const int64_t ahead = (int64_t)m.err * m.beat / 65536;
  const int64_t wait = ahead > 0 ? ahead : ahead + m.beat; /* until the beat is at that place; */
  const int64_t on = m.beat - wait;                        /* or where it is now, seen from there */
  const int64_t to = mdj_deck_moved(d, on);
  const int room = app_sync_room(d, to);
  const int ends = !app_sync_needs(d, to);              /* (the track does) */
  const int here = ends || app_sync_room(d, m.pos);     /* (its own place is decoded) */
  const int comes = ahead > 0 && how != APP_START_LOOP; /* (the beat, to the deck's own place, within half a beat) */
  const int waits = !here || comes || (!near && !ends && (how == APP_START_TRACK || !room));
  const int64_t soon = wait * 65536 / m.tempo, beat = m.beat * 65536 / m.tempo; /* output frames */
  /* (its sound is still to come: by a later beat then. Each pass asks again) */
  const int64_t frames = here || soon > MDJ_OUT_RATE / 10 ? soon : soon + beat;
  mdj_sync_lined_up(s, true_now);
  d->strayed = 0;
  if (waits && app_sync_wait(a, d, frames, here, how, true_now))
    return;
  const int stays = near || ends; /* (it starts where it stands) */
  if (!stays && room)
    mdj_deck_seek_in_phase(d, (uint32_t)to);
  else
    mdj_slip_sets_out(d);
  /* (the skip, as soon as there is room for it) */
  if (!stays && !room)
    mdj_sync_away(s);
  app_sync_moved(a, d, now);
  fprintf(stderr, "sync: PLAY in phase with %s: moved %+.3f beat%s\n", app_sync_whose(a, who, sizeof who),
          near || !room ? 0.0 : (double)on / (double)m.beat, a->net.wait.by_us ? ", after waiting for it" : "");
}

/* a deck that waits for the beat, once a pass: timed anew, but for the last part of it, which is the render's alone. At
 * once when SYNC went off or the master away. While a hand is on the platter (VINYL) it does not start, as long as the
 * wait may last: after a short touch it starts on the beat. A hand that stays longer has a deck that plays, held, as
 * when PLAY is pressed under a hand. Under the lock */
#define MDJ_SYNC_LAST (MDJ_OUT_RATE / 20) /* 50 ms, more than a pass takes */

MDJ_NEEDS_DECK_LOCK
static void app_sync_waited(app_t *a) {
  __typeof__(&a->net.wait) w = &a->net.wait;
  if (!w->by_us)
    return;
  if (!app_sync_waits(a)) { /* it has started, or something else has become of it */
    w->by_us = 0;
    return;
  }
  mdj_deck_t *d = a->dk.deck;
  const int held = mdj_deck_held(d);
  if (held && app_true_now(a) < w->by_us) {
    d->quiet = MDJ_OUT_RATE;
    return;
  }
  if (!held && d->quiet <= MDJ_SYNC_LAST && app_sync_follows(a, d))
    return;
  mdj_quiet_over(d);
  app_sync_start(a, w->how);
  if (d->clk.playing)
    w->by_us = 0;
}

/* PLAY pressed (the key, or the sim's event). A deck that waits for the master's beat plays already, as far as the DJ
 * can tell: PLAY stops it, and it stays where it stands. One that sounds (PAUSE's brake, a CUE preview) plays on, and
 * is put on the beat as every deck that comes back (app_sync_drive). 1: the deck stood, and has been started. One that
 * follows a master starts on its beat: app_sync_start, which only the main loop may call. Under the lock */
MDJ_NEEDS_DECK_LOCK
static int app_play_press(app_t *a) {
  mdj_deck_t *d = a->dk.deck;
  if (app_sync_waits(a)) {
    /* (silent, in CDJ mode too, where every other pause is heard: as on a CDJ) */
    const int slips = mdj_slip_waits(d);
    app_sync_wait_ends(a);
    if (slips)
      mdj_slip_pause(d);               /* (as it was) */
    mdj_deck_stop(d, MDJ_STANDS_HERE); /* (and the slip that the first PLAY has begun is none) */
    d->stut_cue = 0;
    return 0;
  }
  /* (SLIP PAUSE may still brake: PLAY starts the track) */
  const int stood = !d->clk.playing || d->slip_paused;
  mdj_play_pause(d);
  return stood;
}

/* CUE and CALL pressed (likewise). They stop a deck that plays, and so one that waits for the beat: it goes back to its
 * cue point, or stands on the memory cue called. Taken for a deck that stands, it would lose the DJ's cue point to a
 * new one here. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_cue_press(app_t *a) {
  mdj_cue_press(a->dk.deck);
  app_sync_wait_ends(a);
}

MDJ_NEEDS_DECK_LOCK
static void app_call_press(app_t *a, int dir) {
  /* (where there is no memory cue that way, a deck that waits for the beat waits on) */
  if (mdj_mem_call(a->dk.deck, dir) >= 0)
    app_sync_wait_ends(a);
}

/* another key than PLAY was pressed on a deck that stood. When that has started it, it is put on the beat as by PLAY:
 * it keeps silent until the main loop has aimed it (app_sync_drive), for the 1 ms reader acts on such keys. A slip that
 * was there before is no start: a hot cue in SLIP PAUSE sounds at once, and the track behind it is on the beat */
MDJ_NEEDS_DECK_LOCK
static void app_key_started(mdj_deck_t *d, enum mdj_quiet_e how) {
  if (!d->clk.playing)
    return;
  /* (it may have waited for PLAY's beat till now) */
  mdj_quiet_none(d);
  if (!d->slipping || d->slip_at_play)
    mdj_quiet_aim(d, how);
}

/* the button of a hot cue (n: A-H, the bank taken into account), with QUANTIZE and without. 1: a cue was set or
 * deleted. Under the lock */
MDJ_NEEDS_DECK_LOCK
static int app_hot_press(app_t *a, int n, int shift) {
  mdj_deck_t *d = a->dk.deck;
  const int was = d->hot[n] != MDJ_NOCUE;
  const int stood = !d->clk.playing;
  mdj_hot_press(d, n, shift);
  if (stood)
    app_key_started(d, MDJ_QUIET_AIM_PLAY);
  return was != (d->hot[n] != MDJ_NOCUE);
}

/* RELOOP: out of a loop, or back into it. A deck that it starts, in CDJ mode, never waits. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_reloop_press(app_t *a) {
  mdj_deck_t *d = a->dk.deck;
  const int stood = !d->clk.playing;
  mdj_reloop(d);
  if (stood)
    app_key_started(d, MDJ_QUIET_AIM_LOOP);
}
