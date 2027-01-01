/* app_prolink.h — Pro DJ Link: what we tell the network (our status, our next beat), what comes in, and the log's lines
 * of each minute.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what. */

/* ---- Pro DJ Link: what we tell the network ---- */
/* the number of the beat at or before the frame, the grid's first being 1. Before that one it is 0 and less, counted
 * back at its tempo */
static int64_t app_grid_index(const mdj_grid_t *g, uint32_t frame, uint32_t rate) {
  int i = mdj_grid_find(g, frame);
  if (i < 0)
    return 0;
  const mdj_beat_t *b = &g->b[i];
  uint32_t bl = mdj_grid_beatlen(b, rate);
  /* (i is 0 here: before the first beat) */
  if (frame < b->frame)
    return bl ? 1 - (int64_t)((b->frame - frame + bl - 1) / bl) : 0;
  /* past the last anchor: extrapolated */
  if ((uint32_t)i + 1 < g->n || !bl)
    return i + 1;
  return i + 1 + (int64_t)((frame - b->frame) / bl);
}

/* ms (at +0 %, as the protocol counts) from the beat at frame nb to the k-th beat after it; 0xffffffff past the track's
 * end */
static uint32_t app_beat_ms(const mdj_grid_t *g, uint32_t nb, int k, uint32_t rate, uint32_t end) {
  uint32_t f = nb;
  for (int i = 0; i < k; i++) {
    uint32_t n = mdj_grid_next_beat(g, f, rate);
    if (n <= f || n >= end)
      return 0xffffffffu;
    f = n;
  }
  return (uint32_t)(((uint64_t)(f - nb) * 1000 + rate / 2) / rate);
}

/* our beat packet for the beat at frame nb */
static int app_pl_beat_pkt(app_t *a, const mdj_deck_t *d, uint32_t nb, uint8_t *o) {
  const mdj_grid_t *g = &d->grid;
  uint32_t r = a->trk.rate, end = d->clk.src_frames;
  mdj_pl_beat_t b;
  memset(&b, 0, sizeof b);
  b.dev = a->net.sync.my_num;
  b.beat_in_bar = mdj_grid_beat_number(g, nb, r);
  int bb = b.beat_in_bar >= 1 && b.beat_in_bar <= 4 ? b.beat_in_bar : 1;
  int kbar = 5 - bb;
  b.next_beat = app_beat_ms(g, nb, 1, r, end);
  b.second_beat = app_beat_ms(g, nb, 2, r, end);
  b.next_bar = app_beat_ms(g, nb, kbar, r, end);
  b.fourth_beat = app_beat_ms(g, nb, 4, r, end);
  b.second_bar = app_beat_ms(g, nb, kbar + 4, r, end);
  b.eighth_beat = app_beat_ms(g, nb, 8, r, end);
  b.pitch = mdj_pl_pitch_from_q16(d->clk.pitch_q16);
  int i = mdj_grid_find(g, nb);
  b.bpm100 = i >= 0 ? g->b[i].bpm100 : 0;
  return mdj_pl_enc_beat(o, a->net.pl.name, &b);
}

/* a beat is posted so long before it is due, at most. (The main loop can be a whole redraw late, and a pause takes the
 * beat back) */
#define MDJ_PL_BEAT_AHEAD_US 40000
/* a posted beat that is due this soon is not replaced by a later one. And so far may the clock's estimate move past a
 * beat that waits: it still goes at its time. Past it by more, it is dropped and counted, for sent late it would push a
 * follower's beat. FINDINGS Addendum 57 §4 */
#define MDJ_PL_BEAT_HOLD_US  5000

/* the grid's beat at or before p; MDJ_NOCUE: there is none, also where it would lie before the file's first frame.
 * Inside the grid it is an entry of its own, for each entry is a beat. mdj_grid_prev_beat would find one that is none:
 * it reckons on from an entry at that one's tempo, and rekordbox writes its beats in whole milliseconds, so its beat
 * can come a few frames before the next entry */
static uint32_t app_beat_before(const mdj_grid_t *g, uint32_t p, uint32_t rate) {
  /* (its number: the entry's index + 1) */
  int64_t i = app_grid_index(g, p, rate);
  int64_t b = i >= 1 && i < (int64_t)g->n && p >= g->b[i - 1].frame ? (int64_t)g->b[i - 1].frame
                                                                    : mdj_grid_prev_beat(g, p, rate);
  return b < 0 ? MDJ_NOCUE : (uint32_t)b;
}

/* the first beat of a loop that begins at ls: the one at its start, tol frames before it at most; else the next */
static uint32_t app_loop_beat(const mdj_grid_t *g, uint32_t ls, uint32_t tol, uint32_t rate) {
  int64_t b = mdj_grid_prev_beat(g, ls, rate);
  return b >= 0 && ls - b <= tol ? (uint32_t)b : mdj_grid_next_beat(g, ls, rate);
}

/* the beat heard next after the one at frame f, as app_pl_next_beat finds it, and how many frames lie between the two;
 * -1: there is none. After a loop's last beat comes its first one: in a loop of a beat or less that is the same one
 * again */
static int64_t app_pl_after(const mdj_deck_t *d, uint32_t f, uint32_t rate, int lp, uint32_t ls, uint32_t le,
                            uint32_t tol, uint32_t *nb) {
  /* (a first beat within 2 ms before the loop: heard at its start) */
  if (lp && f < ls && ls - f <= tol)
    f = ls;
  uint32_t n = mdj_grid_next_beat(&d->grid, f, rate);
  if (lp && f >= ls && f < le && (int64_t)n + tol >= (int64_t)le) {
    uint32_t b0 = app_loop_beat(&d->grid, ls, tol, rate);
    if ((int64_t)b0 + tol >= (int64_t)le)
      return -1;
    *nb = b0;
    return (int64_t)(le - f) + (b0 > ls ? (int64_t)(b0 - ls) : 0);
  }
  *nb = n;
  return n > f ? (int64_t)(n - f) : -1;
}

/* The next beat that will be HEARD: when, its number, its packet. 0: there is none, for the deck does not run steadily
 * forwards, has no grid, or nothing more is heard. Else the length of the packet in o. Under the lock.
 *
 * It goes through what will be heard, by the stretches of the output clock (mdj_oc_segments): the one that is at the
 * DAC, and one after each jump that is queued behind it. So a beat that a jump leaves out is never sent. A jump onto a
 * beat sends that one as the jump is heard. After PLAY the silence that is still queued passes first. After a loop's
 * last beat comes its first one, and a beat within 2 ms of the loop's end counts as past it. A loop with no beat in it
 * has none.
 *
 * *due and *heard are the kernel's times with the trim in them, *beat_us is how long that beat is, *loop_us the loop's
 * length (0: no loop). *heard is about the beat that was posted and has not gone yet (bt). Where the one found here
 * comes right after it, the clock's estimate has passed it, and this is when it is heard by the latest estimate,
 * reckoned back from the one found; else INT64_MIN. bt.hseg says in which stretch the one found lies */
MDJ_NEEDS_DECK_LOCK
static int app_pl_next_beat(app_t *a, mdj_deck_t *d, int64_t now, uint8_t *o, int64_t *due, int64_t *idx,
                            int64_t *beat_us, int64_t *loop_us, int64_t *heard) {
  *heard = INT64_MIN;
  /* (none while the platter drives the track or coasts, nor while a ramp or the touch's brake runs) */
  if (!a->trk.have_track || !d->grid.n || !d->clk.playing || d->reverse || d->scan || d->ramp_dir || d->tb ||
      mdj_deck_held(d) || d->clk.rate_q32 <= 0)
    return 0;
  /* source frames per output frame, Q16 (a key shift's resampling is undone by the stretcher) */
  int64_t tempo = ((int64_t)d->clk.pitch_q16 * d->clk.base_q16) >> 16;
  if (tempo <= 0)
    return 0;
  /* (output frames become time at so many to a kernel second, for all times here are the kernel's. The trim is a true
   * time, and is turned into one of those. FINDINGS Addendum 100 §3) */
  int64_t rk = mdj_tclk_rate(&a->net.tclk);
  mdj_oc_seg_t sg[3];
  int ns = mdj_oc_segments(&a->au.oc, now, (uint32_t)rk, sg);
  int64_t trim_us = mdj_tclk_kernel_span(&a->net.tclk, a->cfg.set.sync_trim_us);
  /* (the output clock has said nothing for 100 ms: the audio thread keeps it only while somebody reads it, oc_on. Then
   * the place comes from the buffer's average depth, and is off by up to a period. app_dac_pos has the trim in it) */
  a->net.bt.fb = !ns;
  if (!ns) {
    sg[0].pos = app_dac_pos(a, d);
    sg[0].sf = (int32_t)tempo;
    sg[0].gen = a->dk.oc_gen;
    sg[0].len = -1;
    ns = 1;
    trim_us = 0;
  }
  const uint32_t end = d->clk.src_frames, tol = a->trk.rate / 500, ls = d->loop_in;
  /* (a loop halved behind the playhead: the beat that runs is played out first) */
  const uint32_t le = mdj_loop_end_heard(d, sg[ns - 1].pos);
  int lp = d->loop_active && d->loop_out != MDJ_NOCUE && le > ls + tol;
  uint32_t pos = sg[0].pos;
  if (lp && ns == 1 && pos >= le)
    pos = ls + (pos - ls) % (le - ls);
  /* (after a jump the next beat is a new one, whatever its number. A loop's turn is no jump: app_sync_step sees to
   * that) */
  if (d->jump_gen != a->net.bt.jump_gen) {
    a->net.bt.idx = INT64_MIN;
    a->net.bt.jump_gen = d->jump_gen;
  }
  a->net.bt.pos = pos;
  int64_t t = 0; /* output frames from now to the stretch's start */
  for (int k = 0; k < ns; k++) {
    const mdj_oc_seg_t *s = &sg[k];
    int64_t ahead = -1;
    uint32_t nb = 0;
    if (s->gen == a->dk.oc_gen && s->sf > 0) {
      /* (the last stretch only: the music before a jump into the loop is none of the loop's) */
      uint32_t p = s->pos;
      if (lp && k == ns - 1 && p >= le)
        p = ls + (p - ls) % (le - ls);
      /* a jump onto a beat: heard as the jump is */
      if (k > 0) {
        uint32_t b = app_beat_before(&d->grid, p, a->trk.rate);
        if (b != MDJ_NOCUE && p - b <= tol) {
          nb = b;
          ahead = 0;
        }
      }
      if (ahead < 0) {
        nb = mdj_grid_next_beat(&d->grid, p, a->trk.rate);
        if (lp && p < le && (int64_t)nb + tol >= (int64_t)le) {
          uint32_t b0 = app_loop_beat(&d->grid, ls, tol, a->trk.rate);
          /* the loop wraps first: its first beat */
          if ((int64_t)b0 + tol < (int64_t)le) {
            ahead = (int64_t)(le - p) + (b0 > ls ? (int64_t)(b0 - ls) : 0);
            nb = b0;
          }
        } else if (nb > p && nb < end)
          ahead = (int64_t)nb - p;
      }
    }
    if (ahead >= 0 && ahead <= (int64_t)1 << 30) {
      int64_t outf = (ahead << 16) / s->sf;
      if (s->len < 0 || outf < s->len) {
        /* (in two steps: 64 bits do not hold the product of all three from 53 minutes on) */
        t += outf;
        *due = now + t * 1000000ll / rk + trim_us;
        *idx = app_grid_index(&d->grid, nb, a->trk.rate);
        *beat_us = a->net.bn.beat_us = ((((int64_t)mdj_beatlen_at(d, nb)) << 16) / s->sf) * 1000000ll / rk;
        *loop_us = lp ? ((((int64_t)(d->loop_out - ls)) << 16) / s->sf) * 1000000ll / rk : 0;
        if (a->net.bt.due_us && a->net.bt.idx != INT64_MIN && a->net.bt.gen == a->dk.load_gen) {
          /* (no jump and no load came after its post) */
          uint32_t sb = 0;
          int64_t df = app_pl_after(d, a->net.bt.pframe, a->trk.rate, lp, ls, le, tol, &sb);
          if (df >= 0 && sb == nb) {
            *heard = now + (t - ((df << 16) / s->sf)) * 1000000ll / rk + trim_us;
            a->net.bt.hseg = k;
            /* while the stretcher works, the period at one of its seams runs at a rate of its own. With that one at the
             * DAC the time reckoned here is worth nothing, which hseg -1 says. It shows in a rate 1/16 or more off the
             * tempo. (Without the stretcher this is not asked: a nudge, or a step of the fader that is not at the DAC
             * yet, is off the tempo as well, and a beat after a stall would go out as late as the stall) */
            if (!k && (d->master_tempo || d->key_shift) && d->kl_ready &&
                (s->sf > tempo + tempo / 16 || s->sf < tempo - tempo / 16))
              a->net.bt.hseg = -1;
          }
        }
        a->net.bt.frame = nb;
        return app_pl_beat_pkt(a, d, nb, o);
      }
    }
    /* nothing heard in the last stretch */
    if (s->len < 0)
      return 0;
    t += s->len; /* holding, another deck, or the beat is not reached before the next jump */
  }
  return 0;
}

/* can others follow our deck's beat? Not while a hand holds the platter or it coasts, not in SEARCH or a CUE preview,
 * not without a beat grid, and not in a loop of uneven length (but in SLIP, where the beat goes on behind it): a CDJ
 * says so in its status (FINDINGS Addendum 107). A loop of 1/2, 1/4 or 1/8 beat counts as even here, for our beats go
 * out a beat apart from it (app_pl_next_beat). Under the lock */
MDJ_NEEDS_DECK_LOCK
static int app_pl_beats(mdj_deck_t *d) {
  uint16_t whole = 0, part = 0;
  if (!d->grid.n || mdj_deck_held(d) || d->scan || d->cue_held)
    return 0;
  if (!mdj_loop_uneven(d) || d->slipping)
    return 1;
  mdj_loop_fraction(d->loop_out - d->loop_in, mdj_beatlen_at(d, d->loop_in), &whole, &part);
  return part > 1;
}

/* our status (the CDJ-2000nexus layout, mdj_pl_enc_status), from the deck and the sync. A deck that waits for the beat
 * plays, as a CDJ says it then. Under the lock. */
MDJ_NEEDS_DECK_LOCK
static void app_pl_status_fill(app_t *a, mdj_pl_status_t *st) {
  memset(st, 0, sizeof *st);
  mdj_deck_t *d = a->dk.deck;
  int ht = a->trk.have_track && d != 0;
  st->dev = a->net.sync.my_num;
  int moving = ht && (d->clk.playing || d->ramp_dir > 0 || mdj_deck_waits(d)) && !d->clk.ended;
  if (ht) {
    /* a track from another MDJ's stick: that player's */
    st->track_dev = a->net.sync.my_num;
    if (a->trk.track_remote) {
      mdj_link_peer_t *lp = mdj_link_peer(&a->net.link, a->lnk.rlib_ip, 0);
      if (lp && lp->num)
        st->track_dev = lp->num;
    }
    st->track_slot = 3;
    st->track_type = 1;
    st->rekordbox_id = a->trk.cur_track_id;
  }
  st->activity = 0; /* (always 0 in the 0x11c status: mdj_prolink.h) */
  st->play_state = !ht                                  ? 0
                   : d->clk.ended || mdj_deck_at_end(d) ? 0x11
                   : moving                             ? (d->cue_held        ? 7
                                                           : d->scan          ? MDJ_PL_SEARCHING
                                                           : mdj_loop_runs(d) ? MDJ_PL_LOOPING
                                                                              : MDJ_PL_PLAYING)
                                                        : (mdj_pos(d) == d->cue ? 6 : 5);
  st->flags = (uint8_t)((moving && app_pl_beats(d) ? MDJ_PL_F_PLAY : 0) | mdj_sync_flags(&a->net.sync) |
                        (a->net.pl_onair ? MDJ_PL_F_ONAIR : 0));
  st->p2 = moving ? MDJ_PL_P2_MOVING : MDJ_PL_P2_STOPPED;
  st->p3 = !ht ? 0 : (moving && !d->reverse) ? (d->vinyl ? 9 : 0x0d) : 1;
  /* 2 and 4: the motion (0 when stopped), as a CDJ sends them */
  uint32_t pw = mdj_pl_pitch_from_q16(ht ? d->clk.pitch_q16 : a->dk.pitch_q16);
  st->pitch1 = st->pitch3 = pw;
  st->pitch2 = st->pitch4 = moving && !d->reverse ? pw : 0;
  st->mv = ht ? 0x8000 : 0x7fff;
  st->bpm100 = 0xffff;
  st->beat = 0xffffffffu;
  st->cue = 0x1ff;
  if (ht && d->grid.n) {
    uint32_t pos = app_dac_pos(a, d);
    uint16_t bpm = 0;
    uint8_t bb = 0;
    mdj_grid_phase_q16(&d->grid, pos, &bpm, &bb, a->trk.rate);
    st->bpm100 = bpm ? bpm : 0xffff;
    int64_t bi = app_grid_index(&d->grid, pos, a->trk.rate);
    st->beat = bi > 0 ? (uint32_t)bi : 0;
    st->beat_in_bar = bi > 0 ? mdj_grid_beat_number(&d->grid, pos, a->trk.rate) : 0;
  } else if (ht && a->trk.meta.bpm100)
    st->bpm100 = (uint16_t)(a->trk.meta.bpm100 > 0xfffe ? 0xfffe : a->trk.meta.bpm100);
  st->mm = a->net.sync.master ? (st->bpm100 != 0xffff ? 1 : 2) : 0;
  st->mh = a->net.sync.mh;
  st->sync_n = a->net.sync.sync_n;
  memcpy(st->firmware, "A.55", 4);
  st->packet = ++a->net.pl_packet;
  st->usb_in = 0; /* (nothing is offered to a CDJ's LINK menu: we have no dbserver) */
}

/* our MDJ beacon (the LINK port): what Pro DJ Link does not carry. Returns a signature of its content (a change sends
 * one at once). Under the lock. */
MDJ_NEEDS_DECK_LOCK
static uint32_t app_fill_beacon(app_t *a, mdj_beacon_t *b) {
  memset(b, 0, sizeof *b);
  mdj_deck_t *d = a->dk.deck;
  b->id = a->net.link.my_id;
  b->num = a->net.sync.my_num;
  b->serving = (uint8_t)(a->net.link_serving && a->usb.stick_present);
  b->has_track = (uint8_t)(a->trk.have_track && d);
  b->key = -1;
  if (b->has_track) {
    b->track_id = a->trk.cur_track_id ? a->trk.cur_track_id : (0x80000000u | a->dk.load_gen);
    b->key = (int8_t)mdj_keyname_index(a->trk.key_raw);
    b->key_shift = (int8_t)d->key_shift;
  }
  snprintf(b->name, sizeof b->name, "%s", a->net.link.name[0] ? a->net.link.name : a->simu.sim ? "MDJ sim" : "MDJ");
  return ((uint32_t)b->num | ((uint32_t)b->serving << 8) | ((uint32_t)b->has_track << 9) |
          ((uint32_t)(uint8_t)b->key << 10) | ((uint32_t)(uint8_t)b->key_shift << 18)) ^
         (b->track_id * 2654435761u);
}

/* has the player at `ip`, an MDJ, been heard lately (by its beacons)? One that fell silent, its cable out or the unit
 * off, would hold up a load by 2 s for each file. The simulator's player on the loopback is always there */
static int app_ip_alive(app_t *a, uint32_t ip) {
  if (!ip)
    return 0;
  if (a->simu.sim_link)
    return 1;
  mdj_link_peer_t *p = mdj_link_peer(&a->net.link, ip, 0);
  return p && app_now(a) - p->seen_us <= MDJ_SYNC_PEER_TIMEOUT_US;
}

/* ---- Pro DJ Link: what comes in ---- */
MDJ_NEEDS_DECK_LOCK
static void app_sync_ctl_log(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  fprintf(stderr, "sync: after the sync control: SYNC %s, %s\n", (s->master ? s->sync_wanted : s->sync) ? "on" : "off",
          s->master   ? "master"
          : s->req_to ? "asking for master"
                      : "not master");
}

/* an order of a mixer for our deck, SYNC on, SYNC off or MASTER (from the network, or the sim's mixer), which came at
 * kernel_us. Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_sync_ctl_in(app_t *a, uint8_t cmd, int64_t kernel_us) {
  mdj_sync_t *s = &a->net.sync;
  int was_master = s->master;
  int was_sync = s->sync;
  int handovers = s->handovers;
  if (cmd == MDJ_PL_SYNC_OFF)
    app_sync_keep_match(a);
  mdj_sync_ctl_rx(s, cmd, app_true_us(a, kernel_us));
  app_sync_role(a, was_master, was_sync, s->handovers != handovers, "sync control");
  app_sync_ctl_log(a);
}

/* a beat packet of player num (from the network, or the sim's player), which came at kernel_us: into the sync, and when
 * it is the master's into the measurement. Its beat was when it came. Nothing is taken off for the cable, which needs
 * 0.1-0.4 ms. A ping between two players would not tell that: it says how busy their main loops are, some 10 ms and
 * never the same (FINDINGS Addendum 100 §4). Under the lock */
MDJ_NEEDS_DECK_LOCK
static void app_pl_beat_in(app_t *a, uint8_t num, uint32_t bpm100, int64_t kernel_us) {
  mdj_sync_t *s = &a->net.sync;
  int did = mdj_sync_beat_rx(s, num, bpm100, app_true_us(a, kernel_us));
  mdj_peer_t *m = mdj_sync_master_peer(s);
  if (m && m->num == num)
    mdj_ss_packet(&a->net.sum, &m->clk, did);
}

/* a status (a CDJ's, a mixer's, another MDJ's; or the sim's player): into the sync. Under the lock. */
MDJ_NEEDS_DECK_LOCK
static void app_pl_status_in(app_t *a, const mdj_pl_status_t *st, uint32_t ip, const char *name, int64_t now) {
  mdj_sync_t *s = &a->net.sync;
  if (!st->dev || st->dev == s->my_num)
    return;
  int was_m = s->master, was_s = s->sync, ho = s->handovers;
  char lb[48];
  const int64_t t = app_true_us(a, now);
  const mdj_peer_t *p = mdj_sync_peer(s, st->dev);
  const int known = p && p->ip == ip, said = p && t - p->second_us < MDJ_SYNC_NUMBER_US;
  mdj_sync_status_rx(s, st, ip, name, t);
  p = mdj_sync_peer(s, st->dev);
  if (!known && p && p->ip == ip)
    fprintf(stderr, "prolink: %s at %u.%u.%u.%u%s\n", app_pl_label(a, st->dev, lb, sizeof lb), ip >> 24,
            (ip >> 16) & 255, (ip >> 8) & 255, ip & 255, st->is_mixer ? ": a mixer" : "");
  /* (once, for as long as one is passed over) */
  if (!known && !said && p && p->ip != ip)
    fprintf(stderr, "prolink: %u.%u.%u.%u has number %u too: passed over while %s is heard\n", ip >> 24,
            (ip >> 16) & 255, (ip >> 8) & 255, ip & 255, st->dev, app_pl_label(a, st->dev, lb, sizeof lb));
  char by[48];
  snprintf(by, sizeof by, "handoff with player %u", st->dev);
  app_sync_role(a, was_m, was_s, s->handovers != ho, by);
}

/* a datagram of port 50001: is it from the player that has the number it names (mdj_sync_status_rx)? Also where nobody
 * is known to have it (p: 0). t: now, in true time */
static int app_pl_is_its(const mdj_peer_t *p, const mdj_pl_msg_t *m, int64_t t) {
  return !p || (!mdj_sync_second(p, m->src_ip, t) && (m->kind != MDJ_PL_BEAT || mdj_sync_beat_is_its(p, m->src_ip, t)));
}

/* one decoded datagram from the network */
MDJ_TAKES_DECK_LOCK
static void app_pl_msg(app_t *a, const mdj_pl_msg_t *m, int64_t t_us, int64_t now) {
  /* (the claim and the device table: main loop only) */
  if (m->port == MDJ_PL_PORT_ANN) {
    mdj_pl_rx_ann(&a->net.pl, m, now);
    return;
  }
  pthread_mutex_lock(&a->dk.mx);
  mdj_sync_t *s = &a->net.sync;
  mdj_peer_t *p = mdj_sync_peer(s, m->dev);
  const int64_t t = app_true_us(a, now);
  char lb[48];
  if (m->port == MDJ_PL_PORT_STATUS) {
    if (m->kind == MDJ_PL_CDJSTAT || m->kind == MDJ_PL_MIXSTAT)
      app_pl_status_in(a, &m->st, m->src_ip, m->name, now);
  } else if (app_pl_is_its(p, m, t))
    switch (m->kind) {
    case MDJ_PL_BEAT:
      if (p && p->ip == m->src_ip)
        p->own_beat_us = t;
      app_pl_beat_in(a, m->beat.dev, mdj_pl_eff_bpm100(m->beat.bpm100, m->beat.pitch), t_us);
      break;
    case MDJ_PL_MREQ:
      if (s->master && m->dev && m->dev != s->my_num) {
        mdj_sync_req_rx(s, m->dev, app_true_us(a, now));
        fprintf(stderr, "sync: %s asks for master: handing it over\n", app_pl_label(a, m->dev, lb, sizeof lb));
      }
      break;
    case MDJ_PL_MRESP:
      if (s->req_to && m->dev == s->req_to) {
        mdj_sync_resp_rx(s, m->dev, m->yield);
        fprintf(stderr, "sync: %s %s\n", app_pl_label(a, m->dev, lb, sizeof lb),
                m->yield ? "yields master" : "keeps master");
      }
      break;
    case MDJ_PL_SYNCCTL:
      if (m->cmd == MDJ_PL_SYNC_ON || m->cmd == MDJ_PL_SYNC_OFF || m->cmd == MDJ_PL_SYNC_MASTER) {
        fprintf(stderr, "sync: sync control from %s: %s\n", app_pl_label(a, m->dev, lb, sizeof lb),
                m->cmd == MDJ_PL_SYNC_ON    ? "SYNC on"
                : m->cmd == MDJ_PL_SYNC_OFF ? "SYNC off"
                                            : "become master");
        app_sync_ctl_in(a, m->cmd, now);
      }
      break;
    /* the mixer's channel for our number */
    case MDJ_PL_ONAIR:
      if (s->my_num >= 1 && s->my_num <= m->nch) {
        uint8_t on = m->on[s->my_num - 1] ? 1 : 0;
        if (on != a->net.pl_onair) {
          a->net.pl_onair = on;
          s->changed = 1;
        }
      }
      break;
    }
  pthread_mutex_unlock(&a->dk.mx);
}

/* the log's lines of each minute: how often the decoder was urgent (mdj_decprio.h), and how many counts of the BROWSE
 * knob were dropped, each only where it has moved; and what the 1 ms reader has read and done */
MDJ_TAKES_DECK_LOCK
static void app_minute_log(app_t *a) {
  uint32_t ds = MDJ_LOAD(a->dec.dprio.stretches);
  if (ds != a->dec.dprio_logged) {
    a->dec.dprio_logged = ds;
    fprintf(
        stderr,
        "decoder: short of its margins (rule U: 1 s ahead, 7 s behind only under REV or SEARCH back) %u time%s since the start: at nice %d until refilled (nice %d otherwise)\n",
        ds, ds == 1 ? "" : "s", MDJ_DEC_NICE_URGENT, MDJ_DEC_NICE_BG);
  }

  struct {
    uint32_t reads, gaps2, gaps5, gap_max, read_errs, counts, iv_min, iv_max, iv_n, feeds, feeds_touch, tl_edges,
        tl_pulses3, fast, slow, lost, kept, pf, ps;
    uint64_t iv_sum;
    int fifo_err;
  } r;

  /* (the reader's own words: read under the lock) */
  pthread_mutex_lock(&a->dk.mx);
  mdj_rot_t rot = a->inp.rot;
  const mdj_rd_t *q = &a->inp.rd;
  r.reads = q->reads;
  r.gaps2 = q->gaps2;
  r.gaps5 = q->gaps5;
  r.gap_max = q->gap_max;
  r.read_errs = q->read_errs;
  r.counts = q->counts;
  r.iv_min = q->iv_min;
  r.iv_max = q->iv_max;
  r.iv_n = q->iv_n;
  r.iv_sum = q->iv_sum;
  r.feeds = q->feeds;
  r.feeds_touch = q->feeds_touch;
  r.tl_edges = q->tl_edges;
  r.tl_pulses3 = q->tl_pulses3;
  r.fast = q->fast;
  r.slow = q->slow;
  r.lost = q->lost;
  r.kept = q->kept;
  r.fifo_err = q->fifo_err;
  r.pf = q->pace_fast;
  r.ps = q->pace_slow;
  a->inp.rd.gaps2 = a->inp.rd.gaps5 = a->inp.rd.gap_max = 0;
  pthread_mutex_unlock(&a->dk.mx);
  if (rot.dropped != a->inp.rot_logged) {
    a->inp.rot_logged = rot.dropped;
    fprintf(stderr,
            "browse: %u count%s against the turn dropped since the start, in %u read%s (the knob's false counts)\n",
            rot.dropped, rot.dropped == 1 ? "" : "s", rot.drops, rot.drops == 1 ? "" : "s");
  }
  /* the reader's line.
   *   - Of the last minute: its reads, and the gaps between them.
   *   - Of the whole run: the reads that brought a count of the jog, and how far apart those come while it turns (about
   *     6 ms, the driver's own pace); the changes of the touch line; the keys that it acted on, those that it passed
   *     on, and what the mailbox lost. */
  {
    uint32_t n = r.reads - a->inp.rd_logged[0], kp = r.kept - a->inp.rd_logged[1], pf = r.pf - a->inp.rd_pace_logged[0],
             ps = r.ps - a->inp.rd_pace_logged[1];
    a->inp.rd_logged[0] = r.reads;
    a->inp.rd_logged[1] = r.kept;
    a->inp.rd_pace_logged[0] = r.pf;
    a->inp.rd_pace_logged[1] = r.ps;
    char fi[48];
    if (!a->inp.rd_thread)
      snprintf(fi, sizeof fi, "read by the main loop");
    else if (r.fifo_err)
      snprintf(fi, sizeof fi, "SCHED_FIFO %d refused (%d)", MDJ_RD_PRIO, r.fifo_err);
    else
      snprintf(fi, sizeof fi, "SCHED_FIFO %d", MDJ_RD_PRIO);
    fprintf(
        stderr,
        "reader: %u reads in the last minute (%s; periods: %u of 1 ms, %u of the slow pace, DECISIONS Q160), %u more than 2 ms after the one before, %u more than 5 ms, the longest gap %u us; %u periods skipped with the deck lock busy, "
        "their record kept for the next (DECISIONS Q157); %u read errors; "
        "the jog: a count in %u reads since the start, every %u us on average while it turned (%u-%u us, %u intervals), fed %u times (%u at a touch change); "
        "the touch line: %u changes, %u three-read pulses; keys: %u at once, %u through the main loop; the mailbox lost %u\n",
        n, fi, pf, ps, r.gaps2, r.gaps5, r.gap_max, kp, r.read_errs, r.counts,
        r.iv_n ? (unsigned)(r.iv_sum / r.iv_n) : 0u, r.iv_min, r.iv_max, r.iv_n, r.feeds, r.feeds_touch, r.tl_edges,
        r.tl_pulses3, r.fast, r.slow, r.lost);
  }
}

/* the beat thread's line, which is to show why beats go out late or not at all (mdj_plnet.h):
 *   - how late the beats went, how late the thread's waits woke, and how long it then read the clock;
 *   - its scheduling, as the kernel reports it;
 *   - how many posts were timed without the output clock, and how many datagrams were our own, from another of our
 *     addresses;
 *   - how its waits ended: by a post, at their time, early, or failed. A thread whose waits fail at once never
 *     sleeps. */
static void app_beat_diag(app_t *a, const char *pfx) {
  mdj_plnet_t *n = &a->net.pln;
  int pol = -1, pri = 0, ni = 0, sr = mdj_plnet_sched(n, &pol, &pri, &ni);
  uint32_t wn = MDJ_LOAD(n->wake_n), bs = MDJ_LOAD(n->beats_sent);
  static const char *const pn[] = {"SCHED_OTHER", "SCHED_FIFO", "SCHED_RR", "SCHED_BATCH", "policy 4", "SCHED_IDLE"};
  char sc[48] = "scheduling not read";
  if (!sr)
    snprintf(sc, sizeof sc, "%s priority %d, nice %d", pol >= 0 && pol <= 5 ? pn[pol] : "policy ?", pri, ni);
  fprintf(
      stderr,
      "%sbeat thread: sent by lateness <= 0.5/1/2/5/> 5 ms: %u/%u/%u/%u/%u, %u seen only past their time; %u waits woke %u us after the spin's start on average, at most %u; "
      "the clock read in a loop %u us on average, at most %u (spin %d us); %s; %u of %u posts timed without the output clock; %u datagrams of ours from another of our addresses; "
      "its waits ended: %u by a post, %u at their time, %u early, %u failed%s%s%s\n",
      pfx, MDJ_LOAD(n->lat_hist[0]), MDJ_LOAD(n->lat_hist[1]), MDJ_LOAD(n->lat_hist[2]), MDJ_LOAD(n->lat_hist[3]),
      MDJ_LOAD(n->lat_hist[4]), MDJ_LOAD(n->seen_late), wn, wn ? MDJ_LOAD(n->wake_sum_us) / wn : 0,
      MDJ_LOAD(n->wake_max_us), bs ? MDJ_LOAD(n->spin_sum_us) / bs : 0, MDJ_LOAD(n->spin_max_us), MDJ_LOAD(n->spin_us),
      sc, a->net.bt.posted_fb, a->net.bt.posted, a->net.pl_own_other, MDJ_LOAD(n->w_post), MDJ_LOAD(n->w_timeout),
      MDJ_LOAD(n->w_early), MDJ_LOAD(n->w_failed), MDJ_LOAD(n->w_failed) ? " (the last: " : "",
      MDJ_LOAD(n->w_failed) ? strerror((int)MDJ_LOAD(n->w_errno)) : "", MDJ_LOAD(n->w_failed) ? ")" : "");
}

/* the beat thread's priority, said once it is known: it cannot print itself (SAFETY D5). And, should it ever come to
 * that, that it gave it up */
static void app_beat_prio_say(app_t *a) {
  mdj_plnet_t *n = &a->net.pln;
  int rt = MDJ_LOAD(n->rt);
  int gave_up = MDJ_LOAD(n->gave_up) != 0;
  if (a->net.beat_prio_said == (rt ? 1 : 0) + gave_up)
    return;
  a->net.beat_prio_said = (rt ? 1 : 0) + gave_up;
  if (gave_up)
    fprintf(stderr, "prolink: the beat thread's waits do not wait (%u early, %u failed): an ordinary thread again\n",
            MDJ_LOAD(n->w_early), MDJ_LOAD(n->w_failed));
  else if (rt > 0)
    fprintf(stderr, "prolink: the beat thread runs before the main loop (SCHED_FIFO %d)\n", MDJ_BEAT_PRIO);
  else
    fprintf(
        stderr,
        "prolink: the beat thread: SCHED_FIFO %d refused (%s): an ordinary thread, its beats can wait for the screen\n",
        MDJ_BEAT_PRIO, strerror(-rt));
}

/* the network, once a pass: the sockets, the claim of our number, and all that has come in. Nothing in a simulation
 * without --net. Called without the deck lock */
MDJ_TAKES_DECK_LOCK
static void app_pl_net(app_t *a, int64_t now) {
  if (!a->cfg.set.prolink || app_sim_alone(a))
    return;
  if (!a->net.pln_open) {
    if (now < a->net.pln_retry_us)
      return;
    a->net.pln_retry_us = now + 5000000;
    if (mdj_plnet_open(&a->net.pln, MDJ_PL_PORT_ANN, MDJ_PL_PORT_ANN) != 0) {
      if (!a->net.pln_failed++)
        fprintf(stderr, "prolink: ports %d-%d: %s (retried every 5 s; BEAT SYNC needs them)\n", MDJ_PL_PORT_ANN,
                MDJ_PL_PORT_STATUS, strerror(errno));
      return;
    }
    a->net.pln_open = 1;
    int bt = mdj_plnet_start_beats(&a->net.pln);
    fprintf(stderr, "prolink: ports %d-%d open; timer resolution %lld ns%s%s\n", MDJ_PL_PORT_ANN, MDJ_PL_PORT_STATUS,
            (long long)a->net.pln.res_ns,
            a->net.pln.spin_us ? " (coarse: beat sends read the clock for the last tick)" : "",
            bt ? ": NO BEAT THREAD, our beats are not sent" : "");
  }
  app_beat_prio_say(a);
  if (a->net.link.port.my_ip && a->net.link.port.have_mac &&
      (a->net.pl.ip != a->net.link.port.my_ip || a->net.pl.state == MDJ_PL_ST_OFF)) {
    /* the LINK port has an address (or a new one): claim a number */
    /* ("MDJ-900": the name that a CDJ shows) */
    {
      const char *un = a->inp.unit_type ? strchr(mdj_unit_name(a->inp.unit_type), '=') : 0;
      snprintf(a->net.pl.name, sizeof a->net.pl.name, "%.20s", un ? un + 1 : "MDJ");
    }
    a->net.pl.want = a->cfg.set.player_number;
    mdj_pl_start(&a->net.pl, a->net.link.port.my_ip, a->net.link.port.mac, now);
    a->net.pl_state_was = -1;
    fprintf(stderr, "prolink: %u.%u.%u.%u: announcing \"%s\", claiming %s\n", a->net.pl.ip >> 24,
            (a->net.pl.ip >> 16) & 255, (a->net.pl.ip >> 8) & 255, a->net.pl.ip & 255, a->net.pl.name,
            a->net.pl.want ? "the player number setting's" : "the lowest free player number");
  }
  /* (the beat thread reads it) */
  {
    uint32_t bc = a->net.link.port.bcast ? a->net.link.port.bcast : 0xffffffffu;
    if (MDJ_LOAD(a->net.pln.bcast) != bc)
      MDJ_STORE(a->net.pln.bcast, bc);
  }
  _Static_assert(sizeof a->net.pl.own == sizeof a->net.link.port.own, "the box's addresses: one list");
  /* (a datagram from any of them is ours: mdj_pl_own) */
  memcpy(a->net.pl.own, a->net.link.port.own, sizeof a->net.pl.own);
  a->net.pl.nown = a->net.link.port.nown;
  uint8_t buf[MDJ_PL_MAXPKT];
  mdj_pl_msg_t m;
  struct pollfd pf[3];
  for (int k = 0; k < 3; k++) {
    pf[k].fd = a->net.pln.fd[k];
    pf[k].events = POLLIN;
    pf[k].revents = 0;
  }
  /* (one poll for the three: the main loop runs every 2 ms) */
  if (poll(pf, 3, 0) > 0)
    for (int k = 0; k < 3; k++)
      if (pf[k].revents & POLLIN)
        for (int i = 0; i < 32; i++) {
          uint32_t ip = 0;
          int64_t t = now;
          int n = mdj_plnet_rx(&a->net.pln, k, buf, sizeof buf, &ip, &t);
          if (n <= 0)
            break;
          if (mdj_pl_parse(buf, n, MDJ_PL_PORT_ANN + k, ip, &m) != 0)
            a->net.pl_bad++;
          else if (!mdj_pl_own(&a->net.pl, &m))
            app_pl_msg(a, &m, t, now);
          else if (ip != a->net.pl.ip)
            /* (ours, from another of our addresses: counted, never a device) */
            a->net.pl_own_other++;
        }
  if (a->net.pl.state != MDJ_PL_ST_OFF) {
    mdj_pl_tick(&a->net.pl, now);
    for (int i = 0; i < a->net.pl.nout; i++)
      mdj_plnet_send(&a->net.pln, a->net.pl.out[i].port - MDJ_PL_PORT_ANN, a->net.pl.out[i].ip, a->net.pl.out[i].d,
                     a->net.pl.out[i].len);
    mdj_pl_take(&a->net.pl);
  }
  if (a->net.pl.state != a->net.pl_state_was) {
    a->net.pl_state_was = a->net.pl.state;
    if (a->net.pl.state == MDJ_PL_ST_DONE)
      fprintf(stderr, "prolink: we are player %u (%d other device%s on the network)\n", a->net.pl.num, a->net.pl.ndev,
              a->net.pl.ndev == 1 ? "" : "s");
    else if (a->net.pl.state == MDJ_PL_ST_NOFREE)
      fprintf(stderr, "prolink: players 1-4 are all taken: no number, no BEAT SYNC (trying again every 10 s)\n");
    else if (a->net.pl.state == MDJ_PL_ST_MIXWAIT)
      fprintf(stderr, "prolink: a mixer's channel is assigning our number\n");
  }
  if (now - a->net.pl_log_us > 60000000 && a->net.pl.state == MDJ_PL_ST_DONE) {
    /* once a minute: what the network looked like */
    a->net.pl_log_us = now;
    fprintf(
        stderr,
        "prolink: player %u: %d device%s, rx %u tx %u (%u failed), %u unparsed, %u without a kernel time; beats sent %u, late (> 2 ms) %u, dropped %u, latest %u us; superseded unsent %u, held %u, never posted %u\n",
        a->net.pl.num, a->net.pl.ndev, a->net.pl.ndev == 1 ? "" : "s", a->net.pln.rx, a->net.pln.tx, a->net.pln.tx_fail,
        a->net.pl_bad, a->net.pln.ts_missing, MDJ_LOAD(a->net.pln.beats_sent), MDJ_LOAD(a->net.pln.beats_late),
        MDJ_LOAD(a->net.pln.beats_dropped), MDJ_LOAD(a->net.pln.late_max_us), a->net.bt.superseded, a->net.bt.held,
        a->net.bn.missed);
    app_beat_diag(a, "prolink: ");
  }
}
