/* app_simcdj.h — the simulator's other player on the network, a CDJ as far as SYNC can tell.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what.
 *
 * It is player 2, "PEER CDJ" (3 where we are 2), in a simulation without --net. It does what a CDJ does for the sync: a
 * status every 200 ms, a packet at each of its beats, stamped with the beat's own time as the kernel would stamp it,
 * and its answers when the master changes hands. The script sets its track, its tempo and its buttons (PEER, PEERREQ,
 * PEERCTL, PEERSYNC, PEERGONE). Under the deck lock */

#define SIM_PEER_IP 0x0a000002u

MDJ_NEEDS_DECK_LOCK
static void app_sim_peer_status(app_t *a, int64_t now) {
  mdj_pl_status_t st;
  memset(&st, 0, sizeof st);
  int ht = a->simu.sp.bpm100 > 0;
  st.dev = a->simu.sp.num;
  if (ht) {
    st.track_dev = a->simu.sp.num;
    st.track_slot = 3;
    st.track_type = 1;
    st.rekordbox_id = 777;
  }
  st.play_state = !ht ? 0 : a->simu.sp.playing ? 3 : 5;
  st.flags = (uint8_t)((ht && a->simu.sp.playing ? MDJ_PL_F_PLAY : 0) | (a->simu.sp.master ? MDJ_PL_F_MASTER : 0) |
                       (a->simu.sp.sync ? MDJ_PL_F_SYNC : 0));
  st.pitch1 = st.pitch2 = st.pitch3 = st.pitch4 = 0x100000;
  st.bpm100 = ht ? (uint16_t)a->simu.sp.bpm100 : 0xffff;
  st.mm = a->simu.sp.master ? (ht ? 1 : 2) : 0;
  st.mh = a->simu.sp.mh;
  st.sync_n = a->simu.sp.sync_n;
  if (a->simu.sp.key >= 0) {
    st.has_key = 1;
    st.key = a->simu.sp.key;
    st.key_shift = a->simu.sp.key_shift;
  }
  a->simu.sp.status_us = now;
  app_pl_status_in(a, &st, SIM_PEER_IP, "PEER CDJ", now);
}

MDJ_NEEDS_DECK_LOCK
static void app_sim_peer_step(app_t *a, int64_t now) {
  if (!a->simu.sp.alive)
    return;
  mdj_sync_t *s = &a->net.sync;
  uint8_t me = s->my_num;
  mdj_deck_t *d = a->dk.deck;
  int we_play = d && a->trk.have_track && (d->clk.playing || d->ramp_dir);
  if (a->simu.sp.master && a->simu.sp.mh == me && s->master) {
    a->simu.sp.master = 0;
    a->simu.sp.mh = 0xff;
    a->simu.sp.sync_n = s->sync_n + 1;
    a->simu.sp.status_us = 0;
    fprintf(stderr, "sim: peer: player %u asserted master: it lets go\n", me);
  } else if (a->simu.sp.master && a->simu.sp.mh == 0xff && (!a->simu.sp.playing || !a->simu.sp.bpm100) && s->sync &&
             !s->master && we_play) {
    a->simu.sp.mh = me;
    a->simu.sp.mh_us = now;
    a->simu.sp.status_us = 0;
    fprintf(stderr, "sim: peer: stopped while player %u syncs and plays: names it in its handoff field\n", me);
  } else if (!a->simu.sp.master && s->master && s->mh == a->simu.sp.num) {
    a->simu.sp.master = 1;
    a->simu.sp.mh = 0xff;
    a->simu.sp.status_us = 0;
    fprintf(stderr, "sim: peer: player %u names it: it asserts master\n", me);
  } else if (a->simu.sp.master && s->master && s->mh == 0xff && a->simu.sp.mh == 0xff && a->simu.sp.num > me) {
    a->simu.sp.master = 0;
    a->simu.sp.status_us = 0;
    fprintf(stderr, "sim: peer: two masters: the lower number keeps it, it lets go\n");
  }
  /* a handoff not taken */
  if (a->simu.sp.master && a->simu.sp.mh != 0xff && now - a->simu.sp.mh_us > MDJ_SYNC_REQ_TIMEOUT_US) {
    a->simu.sp.mh = 0xff;
    a->simu.sp.status_us = 0;
  }
  if (!a->simu.sp.status_us || now - a->simu.sp.status_us >= MDJ_SYNC_STATUS_US)
    app_sim_peer_status(a, now);
  if (a->simu.sp.playing && a->simu.sp.grid && a->simu.sp.bpm100 && now >= a->simu.sp.origin_us) {
    int64_t bl = 6000000000ll / a->simu.sp.bpm100, k = (now - a->simu.sp.origin_us) / bl;
    if (a->simu.sp.jit_us > 0) {
      /* PEERJITTER: each beat comes up to jit_us late, as over a real network, and the sync gets it once that time has
       * come */
      if (a->simu.sp.beat_k == INT64_MIN || a->simu.sp.beat_k < k - 2)
        a->simu.sp.beat_k = k - 1;
      for (int64_t n = a->simu.sp.beat_k + 1; n <= k; n++) {
        uint32_t h = ((uint32_t)n * 2654435761u) ^ a->simu.sp.jit_seed;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        int64_t at = a->simu.sp.origin_us + n * bl + (int64_t)(h % ((uint32_t)a->simu.sp.jit_us + 1u));
        if (at > now)
          break;
        a->simu.sp.beat_k = n;
        app_pl_beat_in(a, a->simu.sp.num, a->simu.sp.bpm100, at);
        fprintf(stderr, "sim: peer: beat %lld sent %lld us late\n", (long long)n,
                (long long)(at - a->simu.sp.origin_us - n * bl));
      }
    } else if (k != a->simu.sp.beat_k) {
      a->simu.sp.beat_k = k;
      app_pl_beat_in(a, a->simu.sp.num, a->simu.sp.bpm100, a->simu.sp.origin_us + k * bl);
      if (a->simu.sp.jit_log)
        fprintf(stderr, "sim: peer: beat %lld sent 0 us late\n", (long long)k);
    }
  }
}

/* what our sync sends to the sim's player (instead of the network) */
MDJ_NEEDS_DECK_LOCK
static void app_sim_peer_act(app_t *a, const mdj_sync_act_t *x, int64_t now) {
  if (!a->simu.sp.alive || x->to != a->simu.sp.num)
    return;
  mdj_sync_t *s = &a->net.sync;
  if (x->kind == MDJ_SYNC_ACT_REQ) {
    if (a->simu.sp.master) {
      a->simu.sp.mh = s->my_num;
      a->simu.sp.mh_us = now;
      a->simu.sp.status_us = 0;
      mdj_sync_resp_rx(s, a->simu.sp.num, 1);
      fprintf(stderr, "sim: peer: asked for master: yields it and names player %u\n", s->my_num);
    } else {
      mdj_sync_resp_rx(s, a->simu.sp.num, 0);
      fprintf(stderr, "sim: peer: asked for master, which it does not have\n");
    }
  } else if (x->kind == MDJ_SYNC_ACT_YIELD)
    fprintf(stderr, "sim: peer: player %u yields master to it\n", s->my_num);
  else if (x->kind == MDJ_SYNC_ACT_CTL) {
    if (x->cmd == MDJ_PL_SYNC_MASTER) {
      if (a->simu.sp.bpm100 && !a->simu.sp.master) {
        a->simu.sp.master = 1;
        a->simu.sp.mh = 0xff;
        a->simu.sp.status_us = 0;
      }
      fprintf(stderr, "sim: peer: asked to become master: %s\n", a->simu.sp.master ? "it is" : "no track, it cannot");
    } else {
      a->simu.sp.sync = x->cmd == MDJ_PL_SYNC_ON;
      a->simu.sp.status_us = 0;
    }
  }
}

/* the simulator's beat thread: it takes the post out of the mailbox once that is due, by the real thread's own claim
 * (mdj_plnet_take), so that the player's posts get the answers that they get on the unit. t: the time it runs at */
static void app_sim_beat_take(app_t *a, int64_t t) { /* (one thread: the mailbox read as it stands) */
  mdj_plnet_t *n = &a->net.pln;
  uint32_t s = MDJ_LOAD(n->seq), len = MDJ_LOAD(n->m_len);
  int64_t due = (int64_t)(((uint64_t)MDJ_LOAD(n->m_due_hi) << 32) | MDJ_LOAD(n->m_due_lo));
  if (s == a->net.bt.sdone || (len && due > t))
    return;
  a->net.bt.sdone = s;
  if (len && due && mdj_plnet_take(n, s) && getenv("MDJ_SIM_TRACE"))
    fprintf(stderr, "sim: beat %lld sent (due %lld us)\n", (long long)a->net.bt.sidx, (long long)due);
}
