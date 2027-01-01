/* app_input.h — the buttons, the jog and the knobs: what a record of the driver does, on the 1 ms reader and in the
 * main loop.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * mdj_reader.h says why there is a reader, and how the two share the work. In short: app_rd_step takes one record. What
 * touches nothing but the deck happens there, at once. All else goes into the mailbox, and the main loop empties it
 * once a pass (app_input_drain).
 *
 * Threads: the 1 ms reader (SCHED_FIFO 40) runs app_reader with its hooks (app_rd_dev_*), and under the deck lock
 * app_rd_step with what that calls. It never allocates or prints (SAFETY D5). Where no reader runs, the main loop calls
 * app_rd_step itself: when its thread could not start, and in the simulator (app_sim_read, app_simrun.h). Everything
 * else here is the main loop's: the knobs, the pass over the mailbox, the jog's recorder and app_rec_gate, which keeps
 * the two recorders apart. */
#ifndef APP_INPUT_H
#define APP_INPUT_H

/* ---------- the 1 ms reader and the main loop ---------- */
/* a transport key went down: the latency probe's stamp (the time of its read, and how long before it the last read was:
 * the press lies in between), and the other players are told at once */
MDJ_NEEDS_DECK_LOCK
static void app_key_stamp(app_t *a, int k, int64_t t_us, int64_t dt_us) {
  a->dk.ev_t_us = t_us;
  a->dk.ev_gap_us = dt_us;
  a->dk.ev_seq++;
  a->dk.ev_key = k;
  mdj_sync_touch(&a->net.sync);
}

/* the reader's copy of the two settings that its keys read. The main loop's, at each pass over the mailbox and after
 * each key */
MDJ_NEEDS_DECK_LOCK
static void app_rd_settings(app_t *a) {
  a->inp.rd.hotcue_bank = a->cfg.set.hotcue_bank;
  a->inp.rd.beatjump = a->cfg.set.beatjump;
}

/* one record of /dev/keyb, under the deck lock: the hatch to the stock firmware, a tap of SHIFT, the keys that went
 * down or up, the BROWSE knob, the fader, the jog, and the jog's recorder while it runs. The reader's; the main loop's
 * where no reader runs. It allocates nothing, prints nothing but the simulator's trace, and waits for nothing */
MDJ_NEEDS_DECK_LOCK
static void app_rd_step(app_t *a, const mdj_input_t *in, int64_t t_us, int64_t dt_us) {
  mdj_rd_t *r = &a->inp.rd;
  const mdj_input_t *pv = &r->prev;
  /* (the driver's field is low while SHIFT is down: mdj_input.h) */
  int shift = in->shift_down;
  mdj_rd_gap(r, t_us);
  /* SHIFT and EJECT held for 3 s and let go: over to the stock firmware (mdj_hatch.h). The two are read from fields of
   * their own, so it works whatever the button map, the screen or the sound do. What it asks of the main loop waits in
   * flags that no full mailbox can lose */
  switch (mdj_hatch_buttons(&a->inp.hatch, in->shift_down, in->eject_down, t_us)) {
  case MDJ_HATCH_TOAST:
    r->hatch_toast = 1;
    break;
  /* (not before the two are let go) */
  case MDJ_HATCH_READY:
    r->hatch_ready = 1;
    break;
  case MDJ_HATCH_GO:
    r->hatch_go = 1;
    break;
  }
  /* a tap of SHIFT alone flips the hot cue bank: down for 30 to 600 ms, and nothing else used meanwhile, not even a
   * button that has no function. The flip is made here, for the HOT CUE buttons go through the bank at once. Its
   * message is the main loop's */
  /* (SHIFT counts only once it has been seen released: a record full of zeros, or a stuck line, flips nothing) */
  if (!shift)
    a->inp.shift_seen_up = 1;
  if (shift && !pv->shift_down) {
    a->inp.shift_t_us = t_us;
    a->inp.shift_used = !a->inp.shift_seen_up;
  }
  if (shift && (in->eject_down || in->rotary || (in->keys[0] & in->keys[1] & in->keys[2]) != MDJ_LADDER_NONE))
    a->inp.shift_used = 1;
  if (!shift && pv->shift_down && !a->inp.shift_used && t_us - a->inp.shift_t_us >= 30000 &&
      t_us - a->inp.shift_t_us < 600000 && r->hotcue_bank && (a->inp.npads ? a->inp.npads : 8) < 8) {
    /* (shorter than 30 ms is a glitch on the line) */
    a->dk.hot_bank ^= 1;
    r->bank_flips++;
    r->bank_now = (int8_t)a->dk.hot_bank;
  }
  /* a key goes down with its button, in the SHIFT layer that holds then (mdj_key_down), and stays down until the button
   * is let go, whatever SHIFT does meanwhile. A key that came out of the SHIFT layer acts as one without SHIFT: SHIFT
   * and SEARCH back is SYNC, and not SHIFT and SYNC, which would be MASTER */
  for (int k = 0; k < K__N; k++) {
    int pn = mdj_key_pos(&a->inp.km, in, k), od = (int)(a->inp.kd >> k & 1),
        nd = od ? pn : pn && !mdj_key_pos(&a->inp.km, pv, k) && mdj_key_down(&a->inp.km, in, k);
    if (nd != od) {
      a->inp.kd ^= (uint64_t)1 << k;
      int ks = a->inp.km.layer[k] ? 0 : shift, key = k;
      if (a->simu.sim && getenv("MDJ_SIM_TRACE"))
        fprintf(stderr, "sim: key %s %s\n", mdj_key_names[k], nd ? "down" : "up");
      /* (a HOT CUE button stands for a cue: through the bank as it is now) */
      if (k >= K_HOT1 && k <= K_HOT8) {
        int n = app_pad_logical_b(a, k - K_HOT1, r->hotcue_bank);
        if (n < 0)
          continue;
        key = K_HOT1 + n;
      }
      if (mdj_rd_may_act(r) && app_key_deck_only(a, key)) { /* at once */
        if (nd && app_key_is(k, KEY_TIMED))
          app_key_stamp(a, k, t_us, dt_us);
        act_deck_key(a, key, nd, ks);
        r->fast++;
        if (a->simu.sim && getenv("MDJ_SIM_RDTRACE"))
          fprintf(stderr, "sim: reader: %s %s at once\n", mdj_key_names[key], nd ? "down" : "up");
      } else {
        /* to the main loop, in its turn */
        mdj_rd_push_key(r, key, k, nd, ks, t_us, dt_us);
        r->slow++;
        if (a->simu.sim && getenv("MDJ_SIM_RDTRACE"))
          fprintf(stderr, "sim: reader: %s %s to the main loop\n", mdj_key_names[key], nd ? "down" : "up");
      }
    }
  }
  /* (BROWSE_DIR= of MDJ_KEYMAP.txt; the filter drops counts that go against the turn: mdj_rotary.h) */
  int rot = mdj_rot_filter(&a->inp.rot, a->inp.km.browse_dir < 0 ? -in->rotary : in->rotary, t_us, dt_us);
  if (rot)
    mdj_rd_push_rot(r, rot, shift, t_us, dt_us);
  r->pitch = in->pitch;
  r->have_pitch = 1;
  mdj_rd_count(r, t_us, in->jog);
  mdj_rd_touch(r, in->touched);
  {
    /* (JOG_DIR= of MDJ_KEYMAP.txt) */
    int jog = a->inp.km.jog_dir < 0 ? -in->jog : in->jog;
    int16_t fd;
    uint32_t fdt;
    int ft;
    if (mdj_rd_jog(r, jog, dt_us, in->touched, a->dk.deck ? a->dk.deck->touched : in->touched, mdj_rd_may_act(r), &fd,
                   &fdt, &ft) &&
        a->dk.deck) {
      mdj_jog(a->dk.deck, fd, fdt, ft);
      if (a->simu.sim && getenv("MDJ_SIM_RDTRACE"))
        fprintf(stderr, "sim: reader: jog fed %d in %u us, touched %d, VINYL %d\n", fd, fdt, ft, a->dk.deck->vinyl);
    }
    /* the nudge, after the jog's model, so that it knows of a change of the touch line: this read, or first what
     * waited */
    int32_t nc;
    int64_t ndt;
    int nk = mdj_rd_nudge(r, jog, dt_us, mdj_rd_may_act(r), &nc, &ndt);
    if (nk == 1 && a->dk.deck)
      mdj_deck_nudge_read(a->dk.deck, nc, ndt);
    else if (nk == 2)
      while (mdj_rd_nudge_next(r, &nc, &ndt))
        if (a->dk.deck)
          mdj_deck_nudge_read(a->dk.deck, nc, ndt);
  }
  if (a->rec.jr.on) {
    /* the jog's recorder: this read, and the deck's state after it */
    mdj_deck_t *d = a->dk.deck;
    mdj_jr_read(&a->rec.jr, t_us, in->jog, in->touched, dt_us);
    /* (the last argument: the nudge's level. There is only one) */
    mdj_jr_state(&a->rec.jr, t_us, d != 0, d && d->clk.playing, d && d->vinyl, d && d->master_tempo, d && d->reverse,
                 d ? d->clk.pitch_q16 : 0, 1);
  }
  r->prev = *in;
}

/* what the reads have added up for the jog, fed now: where the main loop reads by itself, and at the end of an event in
 * the simulator, whose records come singly */
MDJ_NEEDS_DECK_LOCK
static void app_rd_jog_take(app_t *a) {
  int16_t fd;
  uint32_t fdt;
  int ft;
  mdj_rd_t *r = &a->inp.rd;
  if (mdj_rd_jog_take(r, r->prev.touched, a->dk.deck ? a->dk.deck->touched : r->prev.touched, mdj_rd_may_act(r), &fd,
                      &fdt, &ft) &&
      a->dk.deck) {
    mdj_jog(a->dk.deck, fd, fdt, ft);
    if (a->simu.sim && getenv("MDJ_SIM_RDTRACE"))
      fprintf(stderr, "sim: reader: jog fed %d in %u us, touched %d, VINYL %d\n", fd, fdt, ft, a->dk.deck->vinyl);
  }
  /* (for the nudge too, read by read) */
  int32_t nc;
  int64_t ndt;
  while (mdj_rd_nudge_take(r, mdj_rd_may_act(r), &nc, &ndt))
    if (a->dk.deck)
      mdj_deck_nudge_read(a->dk.deck, nc, ndt);
}

/* the START and STOP TIME knobs, from the last record: each on the CDJ's scale, and what time that is (mdj_knob.h).
 * When one has changed, the deck's start and brake follow, on a unit that has the knobs. app_knob: 1 when their raw
 * bytes are to be logged: they have changed, and the last such line is a second old */
MDJ_NEEDS_DECK_LOCK
static void app_knob_time(app_t *a) {
  mdj_rd_t *r = &a->inp.rd;
  if (!r->reads)
    return;
  int ch = !a->inp.knob_have;
  for (int k = 0; k < 2; k++) {
    uint32_t t = mdj_knob_t_us(mdj_knob_v(r->prev.knob[k]));
    if (t != a->inp.knob_us[k]) {
      a->inp.knob_us[k] = t;
      ch = 1;
    }
  }
  if (ch) {
    a->inp.knob_have = 1;
    if (a->dk.deck && mdj_knob_unit(a->inp.unit_type))
      app_ramp_frames(a, a->dk.deck);
  }
}

MDJ_NEEDS_DECK_LOCK
static int app_knob(app_t *a) {
  mdj_rd_t *r = &a->inp.rd;
  if (!r->reads)
    return 0;
  app_knob_time(a);
  const int64_t now = app_now(a);
  if ((a->inp.knob_said && !memcmp(a->inp.knob_logged, r->prev.knob, 3)) ||
      (a->inp.knob_said && now - a->inp.knob_log_us < 1000000))
    return 0;
  memcpy(a->inp.knob_logged, r->prev.knob, 3);
  a->inp.knob_said = 1;
  a->inp.knob_log_us = now;
  return 1;
}

/* the main loop's pass over what the reader has posted. It is called WITHOUT the deck lock, which it takes. First comes
 * a load that has ended, then the messages of the hatch and of the hot cue bank, then every event as it was read. The
 * fader's last level, the knobs, and the cue points whose sound is to be made ready come last. In the simulator it runs
 * after each record, or once a block with MDJ_SIM_DRAIN=block, like a slow main loop */
MDJ_TAKES_DECK_LOCK
static void app_input_drain(app_t *a) {
  mdj_rd_t *r = &a->inp.rd;
  mdj_rd_ev_t e;
  uint32_t cf[MDJ_PCM_NCUE];
  int nc = -1, nb = 0;
  /* a load first: with its deck in place the keys that waited for it act on the new track, below */
  app_load_poll(a);
  pthread_mutex_lock(&a->dk.mx);
  app_rd_settings(a);
  /* (a change of the fader's range below needs the fader as it stands) */
  if (r->have_pitch)
    a->inp.in.pitch = r->pitch;
  if (r->hatch_toast) {
    r->hatch_toast = 0;
    app_toast(a, "KEEP HOLDING: STOCK FIRMWARE");
  }
  if (r->hatch_ready) {
    r->hatch_ready = 0;
    app_toast(a, "RELEASE: STOCK FIRMWARE");
  }
  if (r->hatch_go) {
    r->hatch_go = 0;
    app_request_handover(a, "SHIFT+EJECT held 3 s");
  }
  while (a->inp.rd_bank_said != r->bank_flips) {
    /* (each flip by itself) */
    a->inp.rd_bank_said++;
    int b = r->bank_now ^ (int)((r->bank_flips - a->inp.rd_bank_said) & 1);
    app_toast(a, b ? "HOT CUES E-H" : "HOT CUES A-D");
    fprintf(stderr, "hot cue bank: the buttons now drive %s\n", b ? "E-H" : "A-D");
  }
  uint32_t wi = 0; /* the keys before it stay in the mailbox: they wait for a load */
  while (mdj_rd_peek_at(r, wi, &e)) {
    /* While a track loads, a key waits here for the new track, in its turn. The browser's keys, the sources' and the
     * BROWSE knob go past it, for they never touch the deck: the DJ can look for the next track meanwhile (DECISIONS
     * Q285) */
    if (app_ld_awaited(a) && e.kind == MDJ_RD_EV_KEY && !app_key_browser(e.key, e.shift)) {
      wi++;
      continue;
    }
    mdj_rd_take_at(r, wi, &e);
    if (e.kind == MDJ_RD_EV_ROT) {
      /* (without the lock: the browser and the libraries are the main loop's own) */
      int rot = e.val, shift = e.shift;
      if (rot) {
        pthread_mutex_unlock(&a->dk.mx);
        app_browser_turn(a, rot, shift);
        pthread_mutex_lock(&a->dk.mx);
      }
      continue;
    }
    int k = e.key, nd = e.down, ks = e.shift;
    /* (the button itself, not the cue behind the bank; the press is timed from its read) */
    if (nd && app_key_is(e.val, KEY_TIMED))
      app_key_stamp(a, e.val, e.t, e.dt);
    if (app_key_browser(k, ks)) {
      /* (without the lock, as above. This key is not done yet, so the reader acts on none meanwhile) */
      pthread_mutex_unlock(&a->dk.mx);
      app_browser_key(a, k, nd, e.t);
      pthread_mutex_lock(&a->dk.mx);
    } else if (k == K_TRACK_SEARCH_BACK || k == K_TRACK_SEARCH_FWD) {
      if (nd)
        app_track_search(a, k == K_TRACK_SEARCH_FWD ? 1 : -1);
    } else if (k == K_MENU) {
      /* (SHIFT and MENU: rekordbox's My Settings from the stick once more) */
      if (nd) {
        pthread_mutex_unlock(&a->dk.mx);
        app_rb_settings(a, 1);
        pthread_mutex_lock(&a->dk.mx);
      }
    } else
      act_key(a, k, nd, ks);
    /* (the key may have changed a setting: the reader is to know it before it acts again) */
    app_rd_settings(a);
    mdj_rd_key_done(r);
  }
  /* BACK held for a second: the deck's screen, and the browser stays where it was. It goes by the clock of the reads.
   * Its release cannot be waiting in the mailbox: the pass above has taken all the browser's keys. DECISIONS Q284 */
  if (a->nav.back_on && !a->nav.back_long && r->t_last - a->nav.back_t >= MDJ_BACK_HOLD_US) {
    a->nav.back_long = 1;
    a->ui.screen = SCREEN_DECK;
  }
  if (r->have_pitch && (r->pitch != a->inp.pitch_applied || !a->inp.have_pitch)) {
    a->inp.have_pitch = 1;
    a->inp.pitch_applied = r->pitch;
    act_pitch(a, r->pitch);
  }
  int ksay = app_knob(a);
  if (r->cues_dirty) {
    r->cues_dirty = 0;
    nc = app_cue_frames(a, cf, &nb);
  }
  /* (the jog, where the main loop reads by itself: fed once a pass) */
  if (!a->inp.rd_thread)
    app_rd_jog_take(a);
  /* does the deck play backwards? The decoder has to know (mdj_decprio.h) */
  MDJ_STORE(a->dec.dprio.back, a->dk.deck && mdj_deck_back(a->dk.deck));
  pthread_mutex_unlock(&a->dk.mx);
  if (ksay)
    fprintf(stderr, "knob: %u %u %u: start %u ms, stop %u ms\n", a->inp.knob_logged[0], a->inp.knob_logged[1],
            a->inp.knob_logged[2], (a->inp.knob_us[0] + 500) / 1000, (a->inp.knob_us[1] + 500) / 1000);
  /* (this allocates, so not under the lock) */
  if (nc >= 0)
    mdj_pcm_set_cues(&a->dec.win, cf, nc, nb);
}

/* the main loop's input, once a pass: its own read of /dev/keyb where no reader runs, then the pass over the mailbox.
 * kfd: the descriptor; last: the time of the read before */
MDJ_TAKES_DECK_LOCK
static void app_input_pass(app_t *a, int kfd, int64_t t, int64_t *last) {
  uint8_t rec[MDJ_KEYB_REC];
  if (!a->inp.rd_thread && kfd >= 0) {
    int r = read(kfd, rec, MDJ_KEYB_REC);
    pthread_mutex_lock(&a->dk.mx);
    if (r == MDJ_KEYB_REC) {
      mdj_input_t in;
      mdj_input_decode(rec, &in);
      app_rd_step(a, &in, t, t - *last);
      *last = t;
    } else
      a->inp.rd.read_errs++;
    pthread_mutex_unlock(&a->dk.mx);
  }
  app_input_drain(a);
}

/* the hooks of the reader's loop (mdj_reader.h, mdj_rd_dev_t), and its thread */
MDJ_NEEDS_DECK_LOCK
static void app_rd_dev_step(void *ctx, const mdj_input_t *in, int64_t t, int64_t dt) {
  app_rd_step((app_t *)ctx, in, t, dt);
}

static int app_rd_dev_led(void *ctx, uint32_t *want) {
  app_t *a = ctx;
  if (!a->inp.rd.led_live || !a->ui.out.dirty)
    return 0;
  a->ui.out.dirty = 0;
  *want = a->ui.out.want;
  return 1;
}

static int app_rd_dev_stop(void *ctx) {
  return MDJ_LOAD(((app_t *)ctx)->inp.rd.stop);
}

static void app_rd_dev_failed(void *ctx) {
  ((app_t *)ctx)->inp.rd.read_errs++;
}

static void app_rd_dev_busy(void *ctx, uint32_t kept) {
  ((app_t *)ctx)->inp.rd.kept += kept;
}

static void app_rd_dev_pace(void *ctx, uint32_t f, uint32_t sl) {
  app_t *a = ctx;
  a->inp.rd.pace_fast += f;
  a->inp.rd.pace_slow += sl;
}

/* (for the per-frame record: this thread's own counts, once a second, after the lock) */
static void app_rd_dev_tick(void *ctx, int64_t t) {
  app_t *a = ctx;
  if (MDJ_LOAD(g_fr_on) && t - a->inp.fr_rd_ru_us >= 1000000) {
    a->inp.fr_rd_ru_us = t;
    app_fr_ru(g_fr_ru[0]);
  }
}

static void *app_reader(void *arg) {
  /* it makes itself known first: a line said on this thread is counted, not printed (app_fprintf) */
  app_t *a = arg;
  g_rdt = pthread_self();
  __atomic_store_n(&g_rdt_set, 1, __ATOMIC_RELEASE);
  struct sched_param sp = {.sched_priority = MDJ_RD_PRIO};
  int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
  /* (tried, never waited for, as in its loop) */
  while (pthread_mutex_trylock(&a->dk.mx))
    usleep(1000);
  a->inp.rd.fifo_err = e;
  pthread_mutex_unlock(&a->dk.mx);
  mdj_rd_dev_t d;
  memset(&d, 0, sizeof d);
  d.fd = a->ui.out.keyb_fd;
  d.mx = &a->dk.mx;
  d.ctx = a;
  d.out = &a->ui.out;
  d.step = app_rd_dev_step;
  d.led = app_rd_dev_led;
  d.stop = app_rd_dev_stop;
  d.failed = app_rd_dev_failed;
  d.busy = app_rd_dev_busy;
  d.pace = app_rd_dev_pace;
  d.tick = app_rd_dev_tick;
  mdj_rd_loop(&d);
  __atomic_store_n(&g_rdt_set, 0, __ATOMIC_RELEASE);
  return 0;
}

/* once a pass: how many lines were said on the reader's thread, and so not printed. None is expected (SAFETY D5) */
static void app_rd_say(void) {
  static uint32_t said;
  uint32_t n = MDJ_LOAD(g_rdt_unsaid);
  if (n == said)
    return;
  fprintf(stderr, "reader: %u line(s) said on the 1 ms reader's thread, not printed (it never prints: SAFETY D5)\n",
          n - said);
  said = n;
}

/* ---------- the jog's recorder (mdj_jogrec.h) ---------- */
/* `: > /tmp/mdj_jogrec` starts a recording, removing the file ends it */
#define MDJ_JR_FLAG "/tmp/mdj_jogrec"
/* what it has recorded: tools/mdj_net.py fetches it, tools/mdj_jogrec.py reads it */
#define MDJ_JR_OUT  "/tmp/mdj_jogrec.bin"

/* may this recorder record now? flag: its file is there; mine: it records already; other: the other one does. Only one
 * at a time, and none while a track above 44.1 kHz is loaded: in the worst case the memory would not do (SAFETY D4;
 * DECISIONS Q220). Then its flag waits, and a recording under way ends as if its flag had gone. The log says each once;
 * bit marks who was told */
static int app_rec_gate(app_t *a, int flag, int mine, int other, int bit, const char *who) {
  if (flag && a->trk.have_track && a->trk.rate > 44100) {
    if (!(a->rec.rec_said & bit << 2)) {
      a->rec.rec_said |= bit << 2;
      fprintf(stderr, "%s: paused: a %u Hz track, no recording above 44.1 kHz (DECISIONS Q211, Q220)\n", who,
              a->trk.rate);
    }
    return 0;
  }
  a->rec.rec_said &= ~(bit << 2);
  if (flag && !mine && other) {
    if (!(a->rec.rec_said & bit)) {
      a->rec.rec_said |= bit;
      fprintf(stderr, "%s: waits: the other recorder runs (one at a time, SAFETY D4)\n", who);
    }
    return 0;
  }
  a->rec.rec_said &= ~bit;
  return flag;
}

/* the main loop's look at the flag of the jog's recorder, every 100 ms; in the simulator JOGREC stands in for the
 * file */
static void app_jogrec_poll(app_t *a, int flag, const char *out) {
  flag = app_rec_gate(a, flag, a->rec.jrp.block != 0, a->rec.fr.rec != 0, 1, "jogrec");
  /* (3333: the platter's 33 1/3 turns a minute, as mdj_deck_init has them) */
  long w = 0;
  int r = mdj_jr_poll(&a->rec.jr, &a->rec.jrp, &a->dk.mx, flag, out, MDJ_JR_CAP, (uint32_t)a->inp.unit_type,
                      (uint32_t)a->inp.km.jog_ticks, a->inp.km.jog_dir < 0 ? -1 : 1, 3333, &w);
  if (r == 1)
    fprintf(
        stderr,
        "jogrec: recording every read of /dev/keyb and the deck's state while the flag is there (at most %u records, %u s at 1 kHz)\n",
        MDJ_JR_CAP, MDJ_JR_CAP / 1000);
  else if (r == 2) {
    /* (the block is gone by now, its counts are still there) */
    uint32_t n = a->rec.jr.n, nr = a->rec.jr.n_read;
    const char *why = a->rec.rec_said & 4 ? "stopped" : "the flag is gone";
    if (w >= 0)
      fprintf(stderr, "jogrec: %s: %u records (%u reads, %u of the deck's state)%s written to %s, %ld bytes\n", why, n,
              nr, n - nr, a->rec.jr.full ? ", the block full: the recording stopped there," : "", out, w);
    else
      fprintf(stderr, "jogrec: %s: %u records, but %s could not be written (%s)\n", why, n, out, strerror(errno));
  } else if (r == 3 && !a->rec.jrp.said_full) {
    a->rec.jrp.said_full = 1;
    fprintf(stderr, "jogrec: no RAM for the recording (%u KiB): not started, tried again while the flag is there\n",
            (unsigned)(MDJ_JR_CAP * sizeof(mdj_jr_rec_t) / 1024));
  } else if (r == 4)
    fprintf(stderr,
            "jogrec: the block is full (%u records): the recording stopped there; remove the flag to write it\n",
            MDJ_JR_CAP);
}

#endif
