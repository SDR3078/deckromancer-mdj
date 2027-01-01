/* app_syncstep.h — the network step, once a pass of the main loop: what has come in, the deck kept on the master's
 * beat, and what goes out.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what. */

/* ---- the deck and the master's beat ---- */
/* how well we follow the master (mdj_syncsum.h): measured at every pass, said every ten seconds. ctl: the controller
 * drove the deck in this pass. Under the deck lock; `now` is true time */
MDJ_NEEDS_DECK_LOCK
static void app_sync_measure(app_t *a, int ctl, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  mdj_syncsum_t *sum = &a->net.sum;
  mdj_peer_t *m = s->sync && !s->master ? mdj_sync_master_peer(s) : 0;
  uint8_t num = m && m->bpm100 ? m->num : 0;
  if (num != a->net.sum_num) { /* another master, or none: from the start */
    a->net.sum_num = num;
    mdj_ss_begin(sum, now);
  }
  if (!num)
    return;
  if (ctl && s->err_known) {
    int32_t err_us = (int32_t)((int64_t)s->err_q16 * m->clk.len_us / 65536);
    int32_t corr_q16 = (int32_t)(((int64_t)s->pitch_q16 << 16) / s->target_q16) - 65536;
    mdj_ss_pass(sum, err_us, corr_q16);
  }
  if (!mdj_ss_due(sum, now))
    return;
  char who[48], line[600];
  mdj_ss_say(sum, &m->clk, now, s->target_q16, line, sizeof line);
  fprintf(stderr, "sync: following %s, %s\n", app_pl_label(a, m->num, who, sizeof who), line);
  mdj_ss_next(sum, now);
}

#ifndef MDJ_STEP_HOOK
/* (for tests/loadoff_test.c and linkhold_test.c, which look at each step and at the thread that takes it. No build of
 * the player defines it) */
#define MDJ_STEP_HOOK(a) ((void)0)
#endif
#ifndef MDJ_STATUS_HOOK
/* (for tests/loadoff_test.c, which looks at each status that goes out. No build of the player defines it) */
#define MDJ_STATUS_HOOK(a, t) ((void)0)
#endif
/* the DJ has put the deck's beat where it is, by his own timing: a synced deck keeps the tempo and lets its beat be, as
 * on a CDJ (DECISIONS Q297, Q309). Said once */
MDJ_NEEDS_DECK_LOCK
static void app_sync_own_timing(app_t *a, const char *how) {
  mdj_sync_t *s = &a->net.sync;
  const int was = s->bpm_sync;
  mdj_sync_own_timing(s);
  if (s->bpm_sync && !was)
    fprintf(stderr, "sync: %s: BPM SYNC, the master's tempo kept and the beat let be (until SYNC is pressed)\n", how);
}

/* Does the deck run by itself, so that its beat can be on the master's? Not in a loop of uneven length, nor in one that
 * has come to run beside the beat: a CDJ leaves that alone as well, and puts the beat right as the loop is left. (A hot
 * cue pressed in it comes where the loop would have turned. Until then it is still that loop's pass.) Not while SLIP
 * has it somewhere else for a moment: a hot cue held, a hot loop, or what comes out of a loop that has taken the deck
 * off the beat of the track behind it (it comes back to where the track would have been). And not yet while the
 * platter, let go, turns on and bends the tempo: that is no nudge of the DJ's. Under the lock */
MDJ_NEEDS_DECK_LOCK
static int app_sync_free(app_t *a, mdj_deck_t *d, int jumped) {
  __typeof__(&a->net.judge) j = &a->net.judge;
  if (mdj_deck_held(d))
    j->hand = 1;
  else if (!d->nudge_q16 && !mdj_platter_turns(d))
    j->hand = 0;
  if (!mdj_deck_loops(d))
    a->net.sync.loop_apart = 0;
  const int loop_beside = mdj_loop_uneven(d) || a->net.sync.loop_apart;
  const int its_last_pass = j->beside && mdj_hot_waits(d);
  j->beside = loop_beside || its_last_pass;
  /* (at play: the slip begins with this start, RELOOP's in CDJ mode, and nowhere else) */
  const int put = jumped && !d->jump_kept_beat && !d->slip_at_play;
  /* (a hot cue out of the loop's first pass: that has not turned yet, and only the landing is beside) */
  const int lands = jumped && d->jump_kept_beat;
  const int taken = (j->beside || lands) && abs(mdj_slip_beside(d)) > MDJ_LOOP_EVEN_Q16;
  if (!d->slipping)
    j->elsewhere = 0;
  else if (put || taken)
    j->elsewhere = 1;
  return mdj_deck_by_itself(d) && !j->beside && !j->hand && !j->elsewhere;
}

/* ... and has it been away since the last pass? Then its beat is to be found again: also when it does so again by now,
 * when SLIP has just brought it back, and when it keeps silent until it is aimed. Under the lock */
MDJ_NEEDS_DECK_LOCK
static int app_sync_strayed(app_t *a, mdj_deck_t *d, int is_free) {
  __typeof__(&a->net.judge) j = &a->net.judge;
  const int strayed = d->strayed, slip_ends = j->slips && !d->slipping;
  d->strayed = 0;
  j->slips = d->slipping;
  return !is_free || strayed || slip_ends || d->quiet;
}

/* Can the deck's beat be judged against the master's now? Only while the deck runs by itself at its tempo, and that is
 * what the DAC plays. A spin-up, a hand on the platter, SEARCH and REV sweep its beat past the master's; and for a
 * buffer's time after a start or a jump the DAC still plays the place before it (app_sync_moved). What the look is
 * worth, MDJ_SYNC_* (mdj_sync.h). Under the lock (FINDINGS Addendum 100 §16) */
MDJ_NEEDS_DECK_LOCK
static int app_sync_judges(app_t *a, const mdj_deck_t *d, int is_free, int64_t kernel_now) {
  __typeof__(&a->net.judge) j = &a->net.judge;
  const int runs = is_free && !d->ramp_dir && !d->quiet;
  if (!runs || !j->ran)
    app_sync_moved(a, d, kernel_now);
  j->ran = runs;
  if (!runs || kernel_now < j->from_us)
    return MDJ_SYNC_UNJUDGED;
  return mdj_deck_loops(d) ? MDJ_SYNC_IN_A_LOOP : MDJ_SYNC_JUDGED;
}

/* the deck has jumped, by no doing of the sync's, and did not wait for its place in the beat: a hot cue, RELOOP, BEAT
 * JUMP. With QUANTIZE the DJ wants it on the beat. Without, a deck that played is where he has put it, by his own
 * timing; unless it still is on the beat. (A deck that stood has been aimed as it started; should the main loop have
 * come by too late for that, it is put on the beat now.) Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_jumped(app_t *a, mdj_deck_t *d, int started, int64_t now) {
  app_aim_t m;
  mdj_sync_away(&a->net.sync); /* (where it is now nothing slides any more, and the skip is due; but: ) */
  if (started || d->quantize)
    return;
  const int on_the_beat = app_sync_aim(a, d, now, &m) && app_sync_near(&m);
  if (!on_the_beat)
    app_sync_own_timing(a, "a jump off the beat");
}

/* The deck driven by the master: its place on the beat, by the skip where it is due; then our own beat at the DAC
 * against the master's gives the pitch, and the measurement gets its figures. Once a pass, under the deck lock. Both
 * sides of the comparison come from one reading of the clock: with a reading each, a pass that had packets to read put
 * 0.45 ms between them, in just the pass that counts (FINDINGS Addendum 100 §3) */
MDJ_NEEDS_DECK_LOCK
static void app_sync_drive(app_t *a, mdj_deck_t *d, int playing) {
  mdj_sync_t *s = &a->net.sync;
  __typeof__(&a->net.judge) j = &a->net.judge;
  const int64_t kernel_now = app_now(a);
  const int64_t now = app_true_us(a, kernel_now);
  const int started = playing && !a->net.was_playing;
  const int own = d && d->own_timing;
  a->net.was_playing = playing;
  if (d)
    d->own_timing = 0;
  if (!app_sync_follows(a, d)) {
    s->driving = 0;
    j->ran = 0;
    j->load = 0;
    j->due_us = 0;
    j->beside = 0;
    j->elsewhere = 0; /* (when it follows again it is put on the beat, wherever SLIP has it) */
    if (d)
      d->follows = d->strayed = 0;
    if (d && mdj_quiet_aims(d))
      mdj_quiet_over(d);
    app_sync_measure(a, 0, now);
    return;
  }
  const int new_deck = j->load != a->dk.load_gen; /* (or SYNC has just been switched on: no jump of before counts) */
  const int jumped = !new_deck && d->jump_gen != j->jump;
  if (jumped || new_deck)
    app_sync_moved(a, d, kernel_now);
  j->load = a->dk.load_gen;
  const int is_free = app_sync_free(a, d, jumped);
  const int away = app_sync_strayed(a, d, is_free);
  const int came_by_its_beat = is_free && jumped && d->jump_kept_beat;
  /* (a hot cue out of a loop beside the beat: the loop's skip would tear it. It sounds whole, and the deck slides over,
   * as a CDJ's does: FINDINGS Addendum 107 §3b) */
  if (came_by_its_beat)
    s->line_up = 0;
  /* (in a CUE preview it is no more the DJ's timing than his CUE was) */
  if (own && !j->hand && mdj_deck_by_itself(d))
    app_sync_own_timing(a, "nudged");
  if (away && !app_sync_waits(a))
    mdj_sync_away(s);
  if (is_free && mdj_quiet_by_key(d))
    app_sync_start(a, d->quiet_start == MDJ_QUIET_AIM_LOOP ? APP_START_LOOP : APP_START_KEY);
  else if (is_free && jumped && !d->jump_kept_beat && !s->bpm_sync)
    app_sync_jumped(a, d, started, kernel_now);
  const int due = is_free && s->line_up && !app_sync_waits(a);
  if (due)
    app_sync_line_up(a, d, kernel_now);
  else
    j->due_us = 0;
  uint16_t bpm = 0;
  uint8_t beat = 0;
  uint32_t pos = app_dac_pos_at(a, d, kernel_now);
  uint32_t ph = mdj_grid_phase_q16(&d->grid, pos, &bpm, &beat, a->trk.rate);
  int judged = app_sync_judges(a, d, is_free, kernel_now);
  int drives = app_sync_pitch(a, d, bpm, ph, judged, now);
  d->follows = drives && !s->bpm_sync && !s->out_of_range && mdj_sync_play_err(s, 0, now) != MDJ_SYNC_NOERR;
  /* (silent for an aim that will not come: a hot loop of uneven length) */
  const int in_vain = !d->follows || (!is_free && mdj_quiet_by_key(d));
  if (mdj_quiet_aims(d) && in_vain)
    mdj_quiet_over(d);
  app_sync_measure(a, drives, now);
}

/* the log's short line while we follow a master: who it is and where we stand, every 5 s. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_say(app_t *a, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  if (!s->sync || s->master || now - a->net.sync_log_us <= 5000000)
    return;
  mdj_peer_t *m = mdj_sync_master_peer(s);
  if (!m)
    return;
  a->net.sync_log_us = now;
  char lb[48];
  const int slides = app_true_us(a, now) < s->slide_end_us;
  const char *state = s->out_of_range ? ""
                      : s->bpm_sync   ? " (BPM SYNC)"
                      : s->locked     ? " (locked)"
                      : slides        ? " (sliding)"
                                      : "";
  fprintf(stderr, "sync: following %s at %u.%02u bpm: pitch %+.2f%%, phase %+.3f beat%s%s\n",
          app_pl_label(a, m->num, lb, sizeof lb), m->bpm100 / 100, m->bpm100 % 100, (s->pitch_q16 - 65536) / 655.36,
          s->err_q16 / 65536.0, state, s->out_of_range ? " OUT OF RANGE" : "");
}

/* ---- what else a pass sends: gathered under the lock, sent without it ---- */
typedef struct {
  /* the sync's requests and answers, with their receivers' addresses */
  mdj_sync_act_t act[8];
  uint32_t act_ip[8];
  int nact;
  /* our status and our MDJ beacon, where they are due; and the number of what the beacon says */
  mdj_pl_status_t status;
  int status_due;
  mdj_beacon_t beacon;
  int beacon_due;
  uint32_t beacon_sig;
} app_outgoing_t;

/* (in the simulator its other player gets them at once) */
MDJ_NEEDS_DECK_LOCK
static void app_out_acts(app_t *a, app_outgoing_t *o, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  o->nact = 0;
  for (int i = 0; s->my_num && i < s->nact; i++) {
    mdj_peer_t *to = mdj_sync_peer(s, s->act[i].to);
    o->act[o->nact] = s->act[i];
    o->act_ip[o->nact++] = to ? to->ip : 0;
  }
  mdj_sync_take_acts(s);
  if (app_sim_alone(a))
    for (int i = 0; i < o->nact; i++)
      app_sim_peer_act(a, &o->act[i], now);
}

/* our status: every 200 ms, and on a change */
MDJ_NEEDS_DECK_LOCK
static void app_out_status(app_t *a, app_outgoing_t *o, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  o->status_due = s->my_num && mdj_sync_tx_due(s, app_true_us(a, now));
  if (!o->status_due)
    return;
  app_pl_status_fill(a, &o->status);
  MDJ_STATUS_HOOK(a, now);
}

/* our MDJ beacon: every second, and on a change */
MDJ_NEEDS_DECK_LOCK
static void app_out_beacon(app_t *a, app_outgoing_t *o, int64_t now) {
  o->beacon_due = 0;
  if (!a->net.link_open || !a->net.link.my_id)
    return;
  o->beacon_sig = app_fill_beacon(a, &o->beacon);
  o->beacon_due = now >= a->net.bc_due_us || o->beacon_sig != a->net.bc_sig;
}

static void app_send_acts(app_t *a, const app_outgoing_t *o) {
  for (int i = 0; i < o->nact; i++) {
    uint8_t pkt[64];
    int len = 0;
    const mdj_sync_act_t *x = &o->act[i];
    if (x->kind == MDJ_SYNC_ACT_REQ)
      len = mdj_pl_enc_master_req(pkt, a->net.pl.name, a->net.sync.my_num);
    else if (x->kind == MDJ_SYNC_ACT_YIELD)
      len = mdj_pl_enc_master_resp(pkt, a->net.pl.name, a->net.sync.my_num, 1);
    else if (x->kind == MDJ_SYNC_ACT_CTL)
      len = mdj_pl_enc_sync_ctl(pkt, a->net.pl.name, a->net.sync.my_num, x->cmd);
    if (len && o->act_ip[i] && a->net.pln_open)
      mdj_plnet_send(&a->net.pln, 1, o->act_ip[i], pkt, len);
  }
}

/* (unicast to every device, as a CDJ does) */
static void app_send_status(app_t *a, const app_outgoing_t *o) {
  if (!o->status_due || !a->net.pln_open)
    return;
  uint8_t pkt[MDJ_PL_STATUS_LEN];
  const int len = mdj_pl_enc_status(pkt, a->net.pl.name, &o->status);
  for (int i = 0; i < a->net.pl.ndev; i++)
    if (a->net.pl.dev[i].ip && a->net.pl.dev[i].ip != a->net.pl.ip)
      mdj_plnet_send(&a->net.pln, 2, a->net.pl.dev[i].ip, pkt, len);
}

static void app_send_beacon(app_t *a, const app_outgoing_t *o, int64_t now) {
  if (!o->beacon_due)
    return;
  a->net.bc_due_us = now + 1000000;
  a->net.bc_sig = o->beacon_sig;
  mdj_link_tx_beacon(&a->net.link, &o->beacon);
}

/* (the simulator has no network: our status is checked against itself) */
static void app_sim_status_check(const app_outgoing_t *o) {
  const mdj_pl_status_t *st = &o->status;
  uint8_t pkt[MDJ_PL_STATUS_LEN];
  mdj_pl_msg_t m;
  if (!o->status_due)
    return;
  const int n = mdj_pl_enc_status(pkt, "MDJ sim", st);
  if (mdj_pl_parse(pkt, n, MDJ_PL_PORT_STATUS, 0, &m) != 0 || m.st.dev != st->dev ||
      m.st.flags != (uint8_t)(0x84 | (st->flags & 0x7a)) || m.st.mh != st->mh || m.st.sync_n != st->sync_n ||
      m.st.beat != st->beat)
    fprintf(stderr, "sim: OUR STATUS DID NOT DECODE TO ITSELF\n");
}

/* ---- the step ---- */
/* Is this beacon the one of the player that has its number? Not where another MDJ sends from that player's own address,
 * nor from the address of a second device of that number (mdj_sync_second). KEY SYNC would take that one's key for the
 * MASTER's */
MDJ_NEEDS_DECK_LOCK
static int app_beacon_is_its(app_t *a, const mdj_beacon_t *b, int64_t now) {
  const mdj_peer_t *p = mdj_sync_peer(&a->net.sync, b->num);
  return !p || p->ip == b->ip ||
         (!mdj_link_peer(&a->net.link, p->ip, 0) && !mdj_sync_second(p, b->ip, app_true_us(a, now)));
}

/* the beacons of other MDJs have come in: what Pro DJ Link does not carry */
MDJ_TAKES_DECK_LOCK
static void app_beacons_in(app_t *a, int64_t now) {
  mdj_beacon_t b;
  if (!a->net.link_open)
    return;
  for (int n = 0; n < 32 && mdj_link_rx(&a->net.link, &b, now); n++) {
    if (!b.num)
      continue;
    pthread_mutex_lock(&a->dk.mx);
    if (app_beacon_is_its(a, &b, now))
      mdj_sync_extra_rx(&a->net.sync, b.num, b.key, b.key_shift);
    pthread_mutex_unlock(&a->dk.mx);
  }
  mdj_link_tick(&a->net.link, now);
}

/* our player number, or 0: the one we have claimed; the setting in the simulator, which has no network */
static uint8_t app_our_number(const app_t *a) {
  const int set = a->cfg.set.player_number;
  if (app_sim_alone(a))
    return (uint8_t)(set ? set : 1);
  return a->cfg.set.prolink && a->net.pl.state == MDJ_PL_ST_DONE ? a->net.pl.num : 0;
}

/* ... and it is another one than at the last pass */
MDJ_NEEDS_DECK_LOCK
static void app_new_number(app_t *a, uint8_t num) {
  mdj_sync_t *s = &a->net.sync;
  /* (a number lost to a conflict takes the role with it) */
  if (s->my_num && s->master) {
    s->master = 0;
    s->mh = 0xff;
    s->changed = 1;
    app_toast(a, "MASTER OFF: PLAYER NUMBER LOST");
  }
  if (app_sim_alone(a)) {
    fprintf(stderr, "sim: Pro DJ Link player %u (no network in the sim; the PEER events are player %u)\n", num,
            num == 2 ? 3 : 2);
  } else if (s->my_num) {
    /* (only mdj_pl_start, on a new address, goes back to the announcement) */
    fprintf(stderr, "prolink: our player number %u is %s\n", s->my_num,
            num                                  ? "replaced"
            : a->net.pl.state == MDJ_PL_ST_HELLO ? "given up: our address changed, claiming one again"
                                                 : "gone (another device claims it): claiming again");
  }
  s->my_num = num;
}

/* the MDJ that LINK would go to, one that serves its stick: the master where it is one, else the one we had already,
 * for between two others it would change every second, else the one heard last. Of two with the master's number it is
 * the one at the master's address. (LINK itself knows an MDJ by its address alone: the files, the library on the
 * screen) */
MDJ_NEEDS_DECK_LOCK
static mdj_link_peer_t *app_link_server(app_t *a, int64_t now) {
  mdj_link_peer_t *best = 0, *masters = 0;
  mdj_peer_t *m = mdj_sync_master_peer(&a->net.sync);
  for (int i = 0; i < a->net.link.npeers; i++) {
    mdj_link_peer_t *p = &a->net.link.peers[i];
    if (!p->serving || now - p->seen_us > MDJ_SYNC_PEER_TIMEOUT_US)
      continue;
    if (m && p->num && p->num == m->num && (!masters || p->ip == m->ip))
      masters = p;
    if (!best || (p->ip == a->lnk.peer_ip && best->ip != a->lnk.peer_ip) ||
        (best->ip != a->lnk.peer_ip && p->seen_us > best->seen_us))
      best = p;
  }
  return masters ? masters : best;
}

/* ... noted. A library that is on the screen stays its own player's, whatever is picked here (rlib_ip) */
MDJ_NEEDS_DECK_LOCK
static void app_link_pick(app_t *a, int64_t now) {
  const mdj_link_peer_t *p = app_link_server(a, now);
  if (p) {
    if (a->lnk.peer_ip != p->ip)
      fprintf(stderr, "link: MDJ %s at %u.%u.%u.%u%s\n", p->name, p->ip >> 24, (p->ip >> 16) & 255, (p->ip >> 8) & 255,
              p->ip & 255, p->num ? "" : " (not on Pro DJ Link)");
    a->lnk.peer_ip = p->ip;
    snprintf(a->lnk.peer_name, sizeof a->lnk.peer_name, "%s", p->name);
    /* (gone 3 s after its last beacon) */
    a->lnk.peer_seen_us = p->seen_us;
  } else if (a->lnk.peer_ip && !a->simu.sim_link && now - a->lnk.peer_seen_us > MDJ_SYNC_PEER_TIMEOUT_US) {
    /* (only the log says so. Whether the link is lost is found out by app_link_auto) */
    fprintf(stderr, "link: %s is gone\n", app_peer_label(a));
    a->lnk.peer_ip = 0;
  }
  /* (whose files the LINK client reads: the library's on the screen. Not while a track loads or its sample rate is
   * read, for those are its own player's: app_ld_begin) */
  if (!a->load.loading && !a->load.ld_chk)
    mdj_link_client_ip = a->nav.browse_remote ? a->lnk.rlib_ip : a->lnk.peer_ip;
}

/* what has come in, taken together: our number, a deck that waits for the beat, who is master and what LINK would go
 * to; then the deck driven by the master (app_sync_drive), and what the DJ and the log are told */
MDJ_NEEDS_DECK_LOCK
static void app_sync_incoming(app_t *a, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  mdj_deck_t *d = a->dk.deck;
  /* the audio thread keeps the output clock while somebody reads it: the sync does, and our status and beats do once
   * there is another device */
  a->au.oc_on = s->sync || (a->cfg.set.prolink && a->net.pl.ndev > 0);
  const uint8_t num = app_our_number(a);
  if (num != s->my_num)
    app_new_number(a, num);
  if (app_sim_alone(a)) {
    a->simu.sp.num = num == 2 ? 3 : 2;
    app_sim_peer_step(a, now);
  }
  app_sync_waited(a);
  const int playing = d && a->trk.have_track && (d->clk.playing || d->ramp_dir);
  const int was_m = s->master, was_s = s->sync, handovers = s->handovers;
  mdj_sync_tick(s, playing, a->trk.have_track && d != 0, app_true_us(a, now));
  app_sync_role(a, was_m, was_s, s->handovers != handovers, "the master fell silent");
  app_link_pick(a, now);
  app_sync_drive(a, d, playing);
  app_sync_needs_beats(a);
  app_key_sync_update(a);
  app_sync_say(a, now);
}

/* the network step: once a pass of the main loop, in the simulator once a block. Called without the deck lock, which it
 * takes. First what has come in, and our deck by it; then what goes out: the sync's requests, our status, our next
 * beat, our beacon. On the unit it reads the clock itself. In a pass that was held up, beacons that had waited would
 * else be stamped with the pass's old time, and their player would look silent */
MDJ_TAKES_DECK_LOCK
static void app_sync_step(app_t *a, int64_t now) {
  MDJ_STEP_HOOK(a);
  if (!a->simu.sim)
    now = mdj_now_us();
  app_outgoing_t out;
  app_next_beat_t next = {.len = 0};
  app_beacons_in(a, now);
  app_clock_step(a, now);
  app_pl_net(a, now);
  pthread_mutex_lock(&a->dk.mx);
  app_sync_incoming(a, now);
  app_out_acts(a, &out, now);
  app_out_status(a, &out, now);
  /* the clock read once more for the beat: by now the pass may be ms old. In the simulator SLOWPASS says how much, and
   * what its beat thread would have sent meanwhile is sent (app_sim_beat_take) */
  const int alone = app_sim_alone(a);
  const int64_t later = alone ? now + a->simu.sim_slow : mdj_now_us();
  if (alone)
    app_sim_beat_take(a, later);
  if (a->net.sync.my_num && a->dk.deck)
    next.len = app_pl_next_beat(a, a->dk.deck, later, next.pkt, &next.due, &next.idx, &next.beat_us, &next.loop_us,
                                &next.heard);
  const app_beat_plan_t plan = app_beat_decide(&a->net.bt, &next, a->dk.load_gen, later);
  const int first = app_beat_note(a, &plan, &next, later);
  const int64_t pass_was = later - a->net.bt.pass_us;
  a->net.bt.pass_us = later;
  app_out_beacon(a, &out, now);
  pthread_mutex_unlock(&a->dk.mx);
  app_link_auto(a, now); /* (what LINK does by itself, outside the lock) */
  const int has_thread = alone || (a->net.pln_open && a->net.pln.have_th);
  const int gone = has_thread && app_beat_send(a, &plan, &next, later);
  a->simu.sim_postlate = a->simu.sim_slow = 0;
  app_beat_superseded(a, &plan, gone, later, pass_was);
  app_beat_trace(a, &plan, &next, first, gone);
  if (alone) {
    app_sim_status_check(&out);
    return;
  }
  app_send_acts(a, &out);
  app_send_status(a, &out);
  app_send_beacon(a, &out, now);
}
