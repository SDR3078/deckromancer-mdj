/* app_simevent.h — the simulator's events: a small function for each, and the table that knows them by their names.
 * A piece of app_sim.h, which alone includes it, and whose head lists the events and says which thread runs what.
 *
 * An event has its numbers and its word from the line (app_session_t). Its function is called with the deck lock held,
 * or without it, as the table says. */

/* ---------- tracks, and the two sources ---------- */
/* LOAD id: a track of the library that the browser shows */
MDJ_TAKES_DECK_LOCK
static void ev_load(app_t *a, app_session_t *s) {
  const mdj_lib_t *lib = app_lib(a);
  const mdj_track_t *t = 0;
  for (uint32_t i = 0; i < lib->n && !t; i++)
    if (lib->t[i].id == (uint32_t)s->n[0])
      t = &lib->t[i];
  if (!t) {
    fprintf(stderr, "sim: LOAD %d: no such track%s\n", s->n[0], a->nav.browse_remote ? " on the LINK player" : "");
    return;
  }
  const int r = app_load_track(a, t, a->nav.browse_remote);
  fprintf(stderr, "sim: LOAD %d -> '%s' / '%s' (artwork %s)%s: %s\n", s->n[0], t->title, t->artist,
          a->trk.meta.has_art ? "yes" : "no", a->nav.browse_remote ? " from the LINK player" : "",
          r == 0    ? "ok"
          : r == 1  ? "refused (LOAD LOCK, playing)"
          : r == -2 ? "refused (format or rate), the playing track stays"
                    : "FAILED");
  if (r == 0)
    app_sim_head_start(a, s);
}

/* TRACK name: a file in DIR, without an analysis. One that is not there leaves the deck empty */
MDJ_TAKES_DECK_LOCK
static void ev_track(app_t *a, app_session_t *s) {
  char path[300];
  app_sim_path(a, path, s->word);
  if (!app_load_files(a, path, 0, 0, 0))
    app_sim_head_start(a, s);
}

/* LINK: the button, and a line about what came of it */
MDJ_TAKES_DECK_LOCK
static void ev_link(app_t *a, app_session_t *s) {
  (void)s;
  app_browser_key(a, K_LINK, 1, a->simu.sim_now_us);
  fprintf(stderr, "sim: LINK -> %s (%u tracks)\n",
          app_have_lib(a) ? "browsing the other player's stick" : "not available",
          a->lnk.have_rlib ? a->lnk.rlib.n : 0);
}

/* USB 0: the stick is pulled; USB 1: it is back */
MDJ_TAKES_DECK_LOCK
static void ev_usb(app_t *a, app_session_t *s) {
  if (!s->n[0]) {
    a->simu.sim_usb_absent = 1;
    app_stick_gone(a);
    pthread_mutex_lock(&a->dk.mx);
    fprintf(stderr, "sim: USB 0 -> removed (window [%u,%u), pos %u)\n", a->dec.win.base,
            a->dec.win.base + a->dec.win.len, a->dk.deck ? mdj_pos(a->dk.deck) : 0);
    pthread_mutex_unlock(&a->dk.mx);
    return;
  }
  a->simu.sim_usb_absent = 0;
  const int r = app_mount_stick(a);
  /* (a session with --track has no library to mount) */
  if (!a->usb.stick_present) {
    a->usb.stick_present = 1;
    a->trk.meta.no_usb = 0;
    if (a->trk.have_track && a->dec.src.offline) {
      a->dec.mp3_reopen = 1;
      app_toast(a, "USB READY");
    }
  }
  fprintf(stderr, "sim: USB 1 -> %s (library %u tracks, track %s)\n", r > 0 ? "mounted" : "no library", a->nav.lib.n,
          a->trk.have_track ? (a->dec.mp3_reopen ? "reopen requested" : "not offline") : "none");
}

/* ---------- the browser ---------- */
/* SCREEN browse, SCREEN deck */
static void ev_screen(app_t *a, app_session_t *s) {
  a->ui.screen = !strcmp(s->word, "browse") ? SCREEN_BROWSE : SCREEN_DECK;
}

/* ROTARY n [letters]: BROWSE turned by so many rows, or by a letter, as with SHIFT */
static void ev_rotary(app_t *a, app_session_t *s) {
  app_browser_turn(a, s->n[0], s->n[1]);
}

/* TRACKS: the TRACK category, as a push of BROWSE on it opens it */
static void ev_tracks(app_t *a, app_session_t *s) {
  (void)s;
  if (app_have_lib(a))
    app_br_enter(a, 0);
  a->ui.screen = SCREEN_BROWSE;
}

static void ev_playlists(app_t *a, app_session_t *s) {
  (void)s;
  if (app_have_lib(a)) {
    mdj_browse_open_folder(&a->nav.br, app_lib(a), 0);
    a->nav.br.info = 0;
  }
  a->ui.screen = SCREEN_BROWSE;
}

/* OPEN: the playlist on the row, as a push of BROWSE opens it */
static void ev_open(app_t *a, app_session_t *s) {
  (void)s;
  if (app_have_lib(a) && a->nav.br.mode == MDJ_BR_FOLDER)
    fprintf(stderr, "sim: OPEN -> %s\n", app_browse_open(a) ? "playlist opened" : "no playlist there");
}

/* BROWSER: a line about the source, the browser's level and its row (tests/source_check.py) */
static void ev_browser(app_t *a, app_session_t *s) {
  static const char *const level[4] = {"tracks", "playlists", "playlist", "top"};
  (void)s;
  const mdj_browse_t *b = &a->nav.br;
  const mdj_track_t *t = app_have_lib(a) ? mdj_browse_track(b, app_lib(a), b->sel) : 0;
  /* (playlist: the open one, or the open folder) */
  fprintf(stderr, "sim: browser %s screen %s level %s sel %d info %d lost %d library %d playlist %u track %u\n",
          a->nav.browse_remote ? "LINK" : "USB", a->ui.screen == SCREEN_BROWSE ? "browse" : "deck", level[b->mode & 3],
          b->sel, b->info, a->lnk.link_lost, app_have_lib(a),
          b->mode == MDJ_BR_PLAYLIST ? b->playlist_id
          : b->mode == MDJ_BR_FOLDER ? b->folder
                                     : 0,
          t ? t->id : 0);
}

/* ---------- records of the panel, through the reader's own step ---------- */
/* BUTTONS shift eject ms: these two held (1) or not for so long, a record every 2 ms */
MDJ_TAKES_DECK_LOCK
static void ev_buttons(app_t *a, app_session_t *s) {
  uint8_t r[MDJ_KEYB_REC];
  app_sim_record(r, 0, 0);
  r[30] = !s->n[1];
  r[32] = !s->n[0];
  for (int k = 0; k * 2 <= s->n[2] && !a->proc.handover; k++)
    app_sim_read(a, r, s->when * 1000 + (int64_t)k * 2000, 2000);
  app_sim_read_end(a);
}

/* LADDER bank adc ms [shift]: the button that reads adc on ladder 0 to 2, held for ms and let go, with SHIFT held (1)
 * or not. With ms below 0 it stays down while the sound goes on, until the next LADDER */
MDJ_TAKES_DECK_LOCK
static void ev_ladder(app_t *a, app_session_t *s) {
  const int bank = s->n[0], adc = s->n[1], stays = s->n[2] < 0, ms = stays ? -2 : s->n[2];
  for (int k = 0; k * 2 <= ms + 2 && !a->proc.handover; k++) {
    uint8_t r[MDJ_KEYB_REC];
    app_sim_record(r, 0, 0);
    r[32] = s->n[3] != 1;
    if ((stays || k * 2 <= ms) && bank >= 0 && bank < 3) {
      /* (bank<<16)|adc, little-endian as the driver writes it */
      uint8_t *q = r + 4 * bank;
      q[0] = (uint8_t)adc;
      q[1] = (uint8_t)(adc >> 8);
      q[2] = (uint8_t)bank;
      q[3] = 0;
    }
    app_sim_read(a, r, s->when * 1000 + (int64_t)k * 2000, 2000);
  }
  app_sim_read_end(a);
}

/* DELTAS rotary jog [touched]: one record with so many counts of BROWSE and of the jog, and no button down */
MDJ_TAKES_DECK_LOCK
static void ev_deltas(app_t *a, app_session_t *s) {
  uint8_t r[MDJ_KEYB_REC];
  app_sim_record(r, s->n[1], s->n[2]);
  r[16] = (uint8_t)s->n[0];
  r[17] = (uint8_t)(s->n[0] >> 8);
  app_sim_read(a, r, s->when * 1000, 2000);
  app_sim_read_end(a);
}

/* KNOB k0 k1 k2: the knobs' bytes from here on, and one record with them */
MDJ_TAKES_DECK_LOCK
static void ev_knob(app_t *a, app_session_t *s) {
  for (int i = 0; i < 3; i++)
    a->simu.sim_knob[i] = (uint8_t)s->n[i];
  uint8_t r[MDJ_KEYB_REC];
  app_sim_record(r, 0, 0);
  app_sim_read(a, r, s->when * 1000, 2000);
  app_sim_read_end(a);
}

/* PUSH dps ms [touched]: the jog turned evenly, read by read as the sound goes on (app_sim_push) */
MDJ_NEEDS_DECK_LOCK
static void ev_push(app_t *a, app_session_t *s) {
  const mdj_deck_t *d = a->dk.deck;
  a->simu.sim_push.on = s->n[1] > 0;
  a->simu.sim_push.dps = s->n[0];
  a->simu.sim_push.ms = s->n[1];
  a->simu.sim_push.touched = s->n[2];
  a->simu.sim_push.t0 = s->when * 1000;
  a->simu.sim_push.next = a->simu.sim_push.t0 + 1000;
  a->simu.sim_push.end = a->simu.sim_push.t0 + (int64_t)s->n[1] * 1000 + 150000;
  a->simu.sim_push.done = 0;
  a->simu.sim_push.h0 = d ? mdj_deck_heard_pos(d) : 0;
  a->simu.sim_push.r0 = s->frames;
  a->simu.sim_push.n0 = d ? d->nudge.now : 0;
}

/* JOGFILE name: a trace of the jog in a file in DIR, a line for each read, "t_us,counts,touch[,playing]"
 * (tests/backspin_check.py writes them), played as the sound goes on (app_sim_jogfile). The frame heard is logged until
 * 2.5 s after its last read */
static void ev_jogfile(app_t *a, app_session_t *s) {
  char path[300], line[128];
  app_sim_path(a, path, s->word);
  FILE *f = fopen(path, "r");
  int cap = 0, t, counts, touched, playing;
  free(a->simu.sim_jf.r);
  memset(&a->simu.sim_jf, 0, sizeof a->simu.sim_jf);
  while (f && fgets(line, sizeof line, f)) {
    playing = 1;
    if (sscanf(line, "%d,%d,%d,%d", &t, &counts, &touched, &playing) < 3)
      continue;
    if (a->simu.sim_jf.n == cap) {
      cap = cap ? cap * 2 : 4096;
      void *more = realloc(a->simu.sim_jf.r, (size_t)cap * sizeof *a->simu.sim_jf.r);
      if (!more)
        break;
      a->simu.sim_jf.r = more;
    }
    a->simu.sim_jf.r[a->simu.sim_jf.n++] =
        (struct mdj_jf_rd){.t = t, .c = counts, .tl = touched != 0, .pl = playing != 0};
  }
  if (f)
    fclose(f);
  if (a->simu.sim_jf.n) {
    a->simu.sim_jf.t0 = s->when * 1000;
    a->simu.sim_jf.end = a->simu.sim_jf.t0 + a->simu.sim_jf.r[a->simu.sim_jf.n - 1].t + 2500000;
  }
  fprintf(stderr, "sim: jogfile %s: %d reads\n", s->word, a->simu.sim_jf.n);
}

/* ---------- the deck ---------- */
/* HOT n [shift]: the n-th button goes down, from 0, through the bank; HOT_UP n: it is let go */
MDJ_NEEDS_DECK_LOCK
static void ev_hot(app_t *a, app_session_t *s) {
  const int n = app_pad_logical(a, s->n[0]);
  if (n < 0) {
    fprintf(stderr, "sim: HOT %d ignored, this unit has %d pads\n", s->n[0], a->inp.npads ? a->inp.npads : 8);
    return;
  }
  const uint32_t was = a->dk.deck->hot[n];
  act_key(a, K_HOT1 + n, 1, s->n[1]);
  const uint32_t is = a->dk.deck->hot[n];
  if ((was == MDJ_NOCUE) != (is == MDJ_NOCUE))
    fprintf(stderr, "sim: hot cue %c %s (button %d, bank %s)\n", 'A' + n, is != MDJ_NOCUE ? "set" : "deleted",
            s->n[0] + 1, a->dk.hot_bank ? "E-H" : "A-D");
}

MDJ_NEEDS_DECK_LOCK
static void ev_hot_up(app_t *a, app_session_t *s) {
  const int n = app_pad_logical(a, s->n[0]);
  if (n >= 0)
    act_key(a, K_HOT1 + n, 0, 0);
}

/* CALL -1/1: the button back, or forward */
MDJ_NEEDS_DECK_LOCK
static void ev_call(app_t *a, app_session_t *s) {
  act_key(a, s->n[0] < 0 ? K_CALL_PREV : K_CALL_NEXT, 1, 0);
}

/* LOOPSIZE n: its button pressed so often, for shorter below 0 */
MDJ_NEEDS_DECK_LOCK
static void ev_loopsize(app_t *a, app_session_t *s) {
  for (int i = abs(s->n[0]); i > 0; i--)
    act_key(a, s->n[0] < 0 ? K_LOOP_SIZE_DOWN : K_LOOP_SIZE_UP, 1, 0);
}

/* REV, SLIP, QUANT, MT, KEYSYNC 0/1: the button that switches it, unless it stands so already */
MDJ_NEEDS_DECK_LOCK
static void app_sim_switch(app_t *a, int key, int is, int wanted) {
  if (!!is != !!wanted)
    act_key(a, key, 1, 0);
}

MDJ_NEEDS_DECK_LOCK
static void ev_rev(app_t *a, app_session_t *s) {
  app_sim_switch(a, K_DIR_REVERSE, a->dk.deck->rev_asked, s->n[0]);
}

MDJ_NEEDS_DECK_LOCK
static void ev_slip(app_t *a, app_session_t *s) {
  app_sim_switch(a, K_SLIP, a->dk.deck->slip, s->n[0]);
}

MDJ_NEEDS_DECK_LOCK
static void ev_quant(app_t *a, app_session_t *s) {
  app_sim_switch(a, K_QUANTIZE, a->dk.deck->quantize, s->n[0]);
}

MDJ_NEEDS_DECK_LOCK
static void ev_mt(app_t *a, app_session_t *s) {
  app_sim_switch(a, K_MASTER_TEMPO, a->dk.deck->master_tempo, s->n[0]);
}

MDJ_NEEDS_DECK_LOCK
static void ev_keysync(app_t *a, app_session_t *s) {
  app_sim_switch(a, K_KEY_SYNC, a->dk.key_sync, s->n[0]);
}

/* LOOP beats: n, or -n for 1/n */
MDJ_NEEDS_DECK_LOCK
static void ev_loop(app_t *a, app_session_t *s) {
  mdj_auto_loop(a->dk.deck, s->n[0]);
}

MDJ_NEEDS_DECK_LOCK
static void ev_loop_exit(app_t *a, app_session_t *s) {
  (void)s;
  mdj_loop_exit(a->dk.deck);
}

/* JUMP beats */
MDJ_NEEDS_DECK_LOCK
static void ev_jump(app_t *a, app_session_t *s) {
  mdj_beat_jump(a->dk.deck, s->n[0]);
}

/* SEEK ms */
MDJ_NEEDS_DECK_LOCK
static void ev_seek(app_t *a, app_session_t *s) {
  mdj_deck_search(a->dk.deck, (uint32_t)((int64_t)s->n[0] * a->trk.rate / 1000));
}

/* PITCH percent: the deck has this tempo at once, and exactly, where the unit's fader has steps. The records that
 * follow have the fader in them, at the step where it stands now */
MDJ_NEEDS_DECK_LOCK
static void ev_pitch(app_t *a, app_session_t *s) {
  const mdj_keymap_t *km = &a->inp.km;
  const int percent = s->n[0];
  const int side = percent < 0 ? km->pitch_mid - km->pitch_min : km->pitch_max - km->pitch_mid;
  a->simu.sim_fader = km->pitch_mid + percent * side / PITCH_RANGES[a->cfg.range_i];
  a->inp.in.pitch = a->inp.pitch_applied = (uint32_t)a->simu.sim_fader;
  a->dk.fader_q16 = 65536 + (int32_t)((int64_t)percent * 65536 / 100);
  a->dk.pitch_q16 = mdj_sync_fader(&a->net.sync, a->dk.fader_q16, app_range_q16(a));
  a->dk.deck->clk.pitch_q16 = a->dk.pitch_q16;
  mdj_clock_update_rate(&a->dk.deck->clk);
}

/* JOG counts touched, TOUCH 0/1: as a read of 2 ms: the jog's model, and the nudge */
MDJ_NEEDS_DECK_LOCK
static void ev_jog(app_t *a, app_session_t *s) {
  mdj_jog(a->dk.deck, (int16_t)s->n[0], 2000, s->n[1]);
  mdj_deck_nudge_read(a->dk.deck, s->n[0], 2000);
}

MDJ_NEEDS_DECK_LOCK
static void ev_touch(app_t *a, app_session_t *s) {
  mdj_jog(a->dk.deck, 0, 2000, s->n[0]);
  mdj_deck_nudge_read(a->dk.deck, 0, 2000);
}

/* ---------- the sync, and the other player (app_simcdj.h) ---------- */
/* KEYSHIFT semitones: up or down to so many */
MDJ_NEEDS_DECK_LOCK
static void ev_keyshift(app_t *a, app_session_t *s) {
  app_key_shift(a, s->n[0] - a->dk.deck->key_shift);
}

/* its status, and its last beat, at once */
MDJ_NEEDS_DECK_LOCK
static void app_sim_peer_now(app_t *a) {
  a->simu.sp.status_us = 0;
  app_sim_peer_step(a, a->simu.sim_now_us);
}

/* PEER bpm100 origin_ms playing master [key] [key_shift]: the other player. The tempo of its track (0: it has none),
 * when its beat grid begins (below 0: it has no grid and gives no beats), whether it plays, whether it is master, the
 * key of its track (mdj_keyname.h; -1: none), and its key shift */
MDJ_NEEDS_DECK_LOCK
static void ev_peer(app_t *a, app_session_t *s) {
  const int tempo = s->n[0] > 0 ? s->n[0] : 0, master = s->n[3] != 0;
  if (!a->simu.sp.alive) {
    a->simu.sp.mh = 0xff;
    a->simu.sp.master = 0;
    a->simu.sp.sync = 0;
  }
  a->simu.sp.alive = 1;
  a->simu.sp.bpm100 = (uint32_t)tempo;
  a->simu.sp.grid = s->n[1] >= 0;
  a->simu.sp.origin_us = (int64_t)s->n[1] * 1000;
  a->simu.sp.playing = s->n[2] && tempo > 0;
  a->simu.sp.key = (int8_t)(s->nn > 4 ? s->n[4] : -1);
  a->simu.sp.key_shift = (int8_t)s->n[5];
  a->simu.sp.beat_k = INT64_MIN;
  if (master != a->simu.sp.master) {
    a->simu.sp.master = master;
    a->simu.sp.mh = 0xff;
  }
  app_sim_peer_now(a);
}

/* PEERREQ: its MASTER button, while we are master */
MDJ_NEEDS_DECK_LOCK
static void ev_peerreq(app_t *a, app_session_t *s) {
  (void)s;
  if (!a->simu.sp.alive)
    return;
  fprintf(stderr, "sim: peer: MASTER pressed: asks player %u for it\n", a->net.sync.my_num);
  mdj_sync_req_rx(&a->net.sync, a->simu.sp.num, app_true_now(a));
}

/* PEERCTL cmd: a mixer's order, as from a DJM's touch screen: 0x10 SYNC on, 0x20 SYNC off, 0x01 become master */
MDJ_NEEDS_DECK_LOCK
static void ev_peerctl(app_t *a, app_session_t *s) {
  const int cmd = (int)strtol(s->word, 0, 0);
  fprintf(stderr, "sim: a mixer sends sync control 0x%02x\n", cmd);
  app_sync_ctl_in(a, (uint8_t)cmd, app_now(a));
}

/* PEERSYNC 0/1: its SYNC button */
MDJ_NEEDS_DECK_LOCK
static void ev_peersync(app_t *a, app_session_t *s) {
  a->simu.sp.sync = !!s->n[0];
  app_sim_peer_now(a);
}

static void ev_peergone(app_t *a, app_session_t *s) {
  (void)s;
  a->simu.sp.alive = 0;
  fprintf(stderr, "sim: peer: falls silent\n");
}

/* PEERJITTER us seed: its beats come up to so much late, as over a network (tests/syncsum_check.py) */
static void ev_peerjitter(app_t *a, app_session_t *s) {
  a->simu.sp.jit_us = s->n[0] > 0 ? s->n[0] : 0;
  a->simu.sp.jit_seed = (uint32_t)s->n[1];
  a->simu.sp.beat_k = INT64_MIN;
  a->simu.sp.jit_log = 1;
  fprintf(stderr, "sim: peer: its beats up to %d us late\n", a->simu.sp.jit_us);
}

/* ---------- settings ---------- */
MDJ_NEEDS_DECK_LOCK
static void ev_zoomset(app_t *a, app_session_t *s) {
  a->cfg.zoom_i = s->n[0] % MDJ_ZOOM_N;
  app_setting_changed(a);
}

MDJ_NEEDS_DECK_LOCK
static void ev_pitchrange(app_t *a, app_session_t *s) {
  a->cfg.range_i = s->n[0] & 3;
  app_setting_changed(a);
}

/* LOADLOCK 0/1 */
static void ev_loadlock(app_t *a, app_session_t *s) {
  a->cfg.set.load_lock = !!s->n[0];
  app_settings_touch(a);
}

/* PLAYMODE 0: CONTINUE, 1: SINGLE */
static void ev_playmode(app_t *a, app_session_t *s) {
  a->cfg.set.play_mode = !!s->n[0];
  app_settings_touch(a);
}

/* BRAKE brake_ms start_ms */
MDJ_TAKES_DECK_LOCK
static void ev_brake(app_t *a, app_session_t *s) {
  a->cfg.set.brake_ms = s->n[0];
  a->cfg.set.start_ms = s->n[1];
  app_settings_touch(a);
  app_push_settings(a);
}

MDJ_TAKES_DECK_LOCK
static void ev_vsa(app_t *a, app_session_t *s) {
  a->cfg.set.vsa_mode = s->n[0];
  app_settings_touch(a);
  app_push_settings(a);
}

/* MYSETTINGS: rekordbox's My Settings from the stick once more */
MDJ_TAKES_DECK_LOCK
static void ev_mysettings(app_t *a, app_session_t *s) {
  (void)s;
  app_rb_settings(a, 1);
}

/* SAVE: the cue points are written at once */
MDJ_TAKES_DECK_LOCK
static void ev_save(app_t *a, app_session_t *s) {
  app_save_cues(a, s->ms * 1000);
}

/* ---------- the flag files ---------- */

/* JOGREC 0/1, FRAMEREC 0/1: the flag of the jog's recorder, and of the per-frame record, is there or gone. They are
 * looked at after each event. The record's frames are MDJ_SIM_FPS's */
static void ev_jogrec(app_t *a, app_session_t *s) {
  a->simu.sim_jogrec = s->n[0] != 0;
}

static void ev_framerec(app_t *a, app_session_t *s) {
  a->simu.sim_framerec = s->n[0] != 0;
}

/* ---------- faults ---------- */
/* STALL n: the player stands still for n blocks, the main loop and the sound both, as when pages have to come in. The
 * clock runs on, and nothing is written. Then the blocks that it owes are written one after the other, with the main
 * loop's passes in between, all at the stall's end. So the output clock's estimate falls behind, and then leaps forward
 * by a block with each write. The sound itself is the same. Not with --net. FINDINGS Addendum 56 §5 */
static void ev_stall(app_t *a, app_session_t *s) {
  if (s->n[0] <= 0 || a->simu.sim_net)
    return;
  s->stall_to = s->frames + (uint32_t)s->n[0] * s->block;
  if (s->trace)
    fprintf(stderr, "sim: stall of %d period(s) at %lld ms: the main loop and the audio stop, then catch up\n", s->n[0],
            (long long)s->ms);
}

/* JITTER us: the output clock's next look at the DAC finds it so much too far on, and the one after that is right
 * again. Not with --net */
static void ev_jitter(app_t *a, app_session_t *s) {
  if (s->n[0] <= 0 || a->simu.sim_net)
    return;
  s->jitter = (int64_t)s->n[0] * MDJ_OUT_RATE / 1000000;
  if (s->trace)
    fprintf(stderr, "sim: jitter of %d us at %lld ms: the next estimate of the DAC is that far ahead\n", s->n[0],
            (long long)s->ms);
}

/* POSTLATE us: the next pass posts its beat so long after it was decided. SLOWPASS us: the next pass decides about its
 * beat so long after it began. The beat thread runs meanwhile, and may send the very beat that is dropped or posted
 * again. Not with --net */
static void ev_postlate(app_t *a, app_session_t *s) {
  if (s->n[0] > 0 && !a->simu.sim_net)
    a->simu.sim_postlate = s->n[0];
}

static void ev_slowpass(app_t *a, app_session_t *s) {
  if (s->n[0] > 0 && !a->simu.sim_net)
    a->simu.sim_slow = s->n[0];
}

/* XRUN: an underrun while the outputs are live, as the audio thread counts it. What comes of it is the main loop's
 * (app_audio_step), and a longer buffer is there with the next block (app_sim_render) */
static void ev_xrun(app_t *a, app_session_t *s) {
  (void)s;
  if (a->au.au_periods_now <= 0)
    a->au.au_periods_now = a->cfg.set.audio_periods;
  a->au.au_xrun_seq++;
}

/* NOSOUND 1/0: the output lost, or found again, as the audio thread tells the main loop (app_au_lost_show) */
static void ev_nosound(app_t *a, app_session_t *s) {
  MDJ_STORE(a->au.au_lost, s->n[0] != 0);
}

/* ---------- what it shows ---------- */
/* SHOT name.ppm: the screen, in DIR */
MDJ_TAKES_DECK_LOCK
static void ev_shot(app_t *a, app_session_t *s) {
  char path[300];
  app_draw(a, &s->shot);
  app_sim_path(a, path, s->word);
  s->shots += app_ppm_write(path, &s->shot) == 0;
}

/* LEDS: those that are lit, and those that blink */
MDJ_NEEDS_DECK_LOCK
static void ev_leds(app_t *a, app_session_t *s) {
  (void)s;
  a->simu.sim_blink = 1;
  app_led_state(a);
  const uint32_t other = a->ui.out.want;
  a->simu.sim_blink = 0;
  app_led_state(a);
  fprintf(stderr, "sim: leds 0x%06x blinking 0x%06x\n", (unsigned)a->ui.out.want, (unsigned)(a->ui.out.want ^ other));
}

/* FRAMES: MDJ_SIM_FPS's flips since the last FRAMES */
static void ev_frames(app_t *a, app_session_t *s) {
  (void)a;
  if (!s->fps)
    return;
  app_frames_log(s);
  s->panel_was = s->panel;
  s->panel_bad = 0;
}

/* RAM label: what the player holds */
MDJ_TAKES_DECK_LOCK
static void ev_ram(app_t *a, app_session_t *s) {
  app_ram_report(a, s->word);
}

/* TRACE: nothing, a point in time for MDJ_SIM_TRACE's line */
static void ev_trace(app_t *a, app_session_t *s) {
  (void)a;
  (void)s;
}

/* ---------- the tables ---------- */
/* the events that are a button of the panel and nothing more: pressed (1) or let go (0). They go through the keys' own
 * functions, act_key and app_browser_key */
static const struct {
  const char *name;
  int key, down;
} KEYS[] = {
    {"PLAY", K_PLAY, 1},     {"CUE_DOWN", K_CUE, 1},       {"CUE_UP", K_CUE, 0},     {"MEM", K_MEMORY, 1},
    {"MEMDEL", K_DELETE, 1}, {"BEATLOOP", K_BEAT_LOOP, 1}, {"SYNC", K_SYNC, 1},      {"MASTER", K_MASTER, 1},
    {"ZOOM", K_ZOOM, 1},     {"WAVE", K_WAVE, 1},          {"TIME", K_TIME_MODE, 1}, {"UNLINK", K_USB, 1},
    {"SORT", K_SORT, 1},
};

/* how the others are called: without the deck lock, for it waits, allocates or takes the lock itself; only with a track
 * on the deck; and one of the simulator's other player, for with --net the others are real */
enum { EV_FREE = 1, EV_DECK = 2, EV_PEER = 4 };

typedef struct {
  const char *name;
  void (*run)(app_t *, app_session_t *);
  int how;
} app_event_t;

static const app_event_t EVENTS[] = {
    /* the deck */
    {"HOT", ev_hot, EV_DECK},
    {"HOT_UP", ev_hot_up, EV_DECK},
    {"CALL", ev_call, EV_DECK},
    {"LOOP", ev_loop, EV_DECK},
    {"LOOP_EXIT", ev_loop_exit, EV_DECK},
    {"LOOPSIZE", ev_loopsize, EV_DECK},
    {"JUMP", ev_jump, EV_DECK},
    {"SEEK", ev_seek, EV_DECK},
    {"REV", ev_rev, EV_DECK},
    {"SLIP", ev_slip, EV_DECK},
    {"QUANT", ev_quant, EV_DECK},
    {"MT", ev_mt, EV_DECK},
    {"PITCH", ev_pitch, EV_DECK},
    {"JOG", ev_jog, EV_DECK},
    {"TOUCH", ev_touch, EV_DECK},
    /* the sync */
    {"KEYSHIFT", ev_keyshift, EV_DECK},
    {"KEYSYNC", ev_keysync, EV_DECK},
    {"PEER", ev_peer, EV_DECK | EV_PEER},
    {"PEERREQ", ev_peerreq, EV_DECK | EV_PEER},
    {"PEERCTL", ev_peerctl, EV_DECK | EV_PEER},
    {"PEERSYNC", ev_peersync, EV_DECK | EV_PEER},
    {"PEERGONE", ev_peergone, EV_DECK | EV_PEER},
    {"PEERJITTER", ev_peerjitter, EV_DECK | EV_PEER},
    /* as records */
    {"BUTTONS", ev_buttons, EV_FREE},
    {"LADDER", ev_ladder, EV_FREE},
    {"DELTAS", ev_deltas, EV_FREE},
    {"KNOB", ev_knob, EV_FREE},
    {"PUSH", ev_push, 0},
    {"JOGFILE", ev_jogfile, EV_FREE},
    /* tracks, the browser */
    {"LOAD", ev_load, EV_FREE},
    {"TRACK", ev_track, EV_FREE},
    {"USB", ev_usb, EV_FREE},
    {"LINK", ev_link, EV_FREE},
    {"SCREEN", ev_screen, 0},
    {"ROTARY", ev_rotary, 0},
    {"TRACKS", ev_tracks, EV_FREE},
    {"PLAYLISTS", ev_playlists, 0},
    {"OPEN", ev_open, EV_FREE},
    {"BROWSER", ev_browser, 0},
    /* settings */
    {"ZOOMSET", ev_zoomset, 0},
    {"PITCHRANGE", ev_pitchrange, 0},
    {"LOADLOCK", ev_loadlock, 0},
    {"PLAYMODE", ev_playmode, 0},
    {"BRAKE", ev_brake, EV_FREE},
    {"VSA", ev_vsa, EV_FREE},
    {"MYSETTINGS", ev_mysettings, EV_FREE},
    {"SAVE", ev_save, EV_FREE | EV_DECK},
    /* flag files */
    {"JOGREC", ev_jogrec, 0},
    {"FRAMEREC", ev_framerec, 0},
    /* faults */
    {"STALL", ev_stall, 0},
    {"JITTER", ev_jitter, 0},
    {"POSTLATE", ev_postlate, 0},
    {"SLOWPASS", ev_slowpass, 0},
    {"XRUN", ev_xrun, 0},
    {"NOSOUND", ev_nosound, 0},
    /* what it shows */
    {"SHOT", ev_shot, EV_FREE},
    {"LEDS", ev_leds, 0},
    {"FRAMES", ev_frames, 0},
    {"RAM", ev_ram, EV_FREE},
    {"TRACE", ev_trace, 0},
};

/* MDJ_SIM_TRACE: the deck, the sync and the other player as the event has left them */
MDJ_NEEDS_DECK_LOCK
static void app_sim_trace(app_t *a, const app_session_t *s) {
  mdj_deck_t *d = a->dk.deck;
  const mdj_sync_t *y = &a->net.sync;
  if (!d || !s->trace)
    return;
  uint16_t bpm = 0;
  uint8_t beat = 0;
  if (d->grid.n)
    mdj_grid_phase_q16(&d->grid, mdj_pos(d), &bpm, &beat, a->trk.rate);
  fprintf(
      stderr,
      "sim: ev %lld %s %d %d -> pos %u playing %d loop %d [%u,%u) slip %d slipping %d shadow %u rev %d cue %u pitch %d sync %d master %d key %d bpm %u err %d locked %d num %u mh %d req %u want %d peer_master %d peer_mh %d\n",
      (long long)s->when, s->ev, s->n[0], s->n[1], mdj_pos(d), d->clk.playing, d->loop_active, d->loop_in, d->loop_out,
      d->slip, d->slipping, (uint32_t)(d->slip_pos >> 32), d->reverse, d->cue, d->clk.pitch_q16, y->sync, y->master,
      d->key_shift, bpm, y->err_q16, y->locked, y->my_num, y->mh, y->req_to, y->sync_wanted, a->simu.sp.master,
      a->simu.sp.mh);
}

/* the line's event, where it is a button; 1: it was */
MDJ_TAKES_DECK_LOCK
static int app_sim_key(app_t *a, const app_session_t *s) {
  for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) {
    if (strcmp(KEYS[i].name, s->ev))
      continue;
    if (app_key_browser(KEYS[i].key, 0)) {
      app_browser_key(a, KEYS[i].key, KEYS[i].down, a->simu.sim_now_us);
      return 1;
    }
    pthread_mutex_lock(&a->dk.mx);
    act_key(a, KEYS[i].key, KEYS[i].down, 0);
    pthread_mutex_unlock(&a->dk.mx);
    return 1;
  }
  return 0;
}

/* ... and any other */
MDJ_TAKES_DECK_LOCK
static void app_sim_other(app_t *a, app_session_t *s) {
  const app_event_t *e = EVENTS, *end = EVENTS + sizeof EVENTS / sizeof *EVENTS;
  while (e < end && strcmp(e->name, s->ev))
    e++;
  if (e == end) {
    fprintf(stderr, "sim: unknown event %s\n", s->ev);
    return;
  }
  if (e->how & EV_DECK && !app_has_deck(a))
    return;
  if (e->how & EV_PEER && a->simu.sim_net) {
    fprintf(stderr, "sim: %s ignored: with --net the other players are real\n", s->ev);
    return;
  }
  if (e->how & EV_FREE) {
    e->run(a, s);
    return;
  }
  pthread_mutex_lock(&a->dk.mx);
  e->run(a, s);
  pthread_mutex_unlock(&a->dk.mx);
}

/* the event of the line, and what the main loop makes of a button: the sync looks at the deck anew, and the sound at
 * new cue points is made ready, after the lock, for that allocates (app_input_drain; with MDJ_SIM_DRAIN=block it is
 * left to that). The flags of the two recorders are looked at, whose files lie in DIR */
MDJ_TAKES_DECK_LOCK
static void app_sim_event(app_t *a, app_session_t *s) {
  if (!app_sim_key(a, s))
    app_sim_other(a, s);
  uint32_t cf[MDJ_PCM_NCUE];
  int n = -1, nb = 0;
  pthread_mutex_lock(&a->dk.mx);
  app_sim_trace(a, s);
  mdj_sync_touch(&a->net.sync);
  if (a->inp.rd.cues_dirty && !a->simu.sim_drain_block) {
    a->inp.rd.cues_dirty = 0;
    n = app_cue_frames(a, cf, &nb);
  }
  pthread_mutex_unlock(&a->dk.mx);
  if (n >= 0)
    mdj_pcm_set_cues(&a->dec.win, cf, n, nb);
  char path[300];
  app_sim_path(a, path, "mdj_jogrec.bin");
  app_jogrec_poll(a, a->simu.sim_jogrec, path);
  app_sim_path(a, path, "mdj_framerec.bin");
  app_framerec_poll(a, a->simu.sim_framerec, path);
}
