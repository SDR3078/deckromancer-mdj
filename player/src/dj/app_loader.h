/* app_loader.h — a load as the main loop has it: asked for, refused, begun, and taken over when its job is done.
 * A piece of app_load.h, which alone includes it, and whose head says which thread runs what.
 *
 * How a load goes. app_load_for makes the request from a row of a library, app_load_files from file names.
 * app_ld_begin refuses what can be refused at once, shows LOADING, lets the old track go and starts the job
 * (app_loadjob.h). app_load_poll looks at the job once a pass, and app_ld_finish puts its deck in place. One load runs
 * at a time, and the newest one wins: the one under way is told to stop, and the newer one follows it.
 *
 * The keys meanwhile. The 1 ms reader acts on none by itself (rd.hold, then rd.ld). They wait in its mailbox and act on
 * the new track, in the order in which they were pressed. The browser's keys and the sources' do not wait, for they
 * never touch the deck (app_input_drain). What the jog counts meanwhile is dropped.
 *
 * A track with a sample rate above the player's is refused, and the track in place stays. For a file of the own stick
 * that takes one short read, here. Over LINK, and while a save is at work on the own stick, the loader thread reads the
 * rate first, while the old track plays on (check: 1 under way, 2 read), and then the load begins.
 *
 * What the DJ has changed in the old track's cue points goes with a save (app_cue_leave), and the load does not wait
 * for that. Only where there is no place for it any more the old track stays, and plays on, until there is one (check
 * 3). */

/* What a track is refused for at once: the words for the screen (app_ld_bad); its line in the log is written here. 0:
 * it may load. A refused one changes nothing: not the track in place, not the load under way, nor a pick that waits. So
 * what can be judged at the pick is judged then. FINDINGS Addendum 102 §5
 *   - its type: AAC;
 *   - a file of the own stick that is not there, or a WAV, AIFF or FLAC with a damaged header, a compressed AIFF, or
 *     one with a rate above the player's. An MP3 has no such header: the job finds a bad one, as it searches the first
 *     64 KB for a frame;
 *   - where the loader thread reads that header (far), sr and err are what it has read (app_ld_rate); 0 and 0 while it
 *     has not. A load under way has been stopped for that read, so a refusal then leaves the deck as that load had left
 *     it.
 * row: a row of a library was picked. A file given by its name (the simulator's TRACK, the tests') is judged by its
 * type and its rate alone, for a script loads one that is not there to have an empty deck */
static const char *app_ld_refused(const char *mp3, int far, int row, uint32_t sr, int err) {
  if (mdj_src_unsupported_ext(mp3)) {
    fprintf(stderr, "load: %s: AAC is not supported (MP3, WAV, AIFF, FLAC are)\n", mp3);
    return "AAC NOT SUPPORTED";
  }
  if (!far)
    sr = app_ld_look(mp3, 0, &err);
  if (row && err && err != EIO && err != ETIMEDOUT) {
    /* (a read that failed is not the track's fault, and the job will say so) */
    const char *why = err == EINVAL ? " (damaged, or a kind the player does not play)" : "";
    fprintf(stderr, "load: cannot open %s%s\n", mp3, why);
    return "CANNOT LOAD THIS TRACK";
  }
  if (sr > MDJ_SRC_MAX_RATE) {
    fprintf(stderr, "load: %s: %u Hz is above the %u Hz the player plays\n", mp3, sr, (unsigned)MDJ_SRC_MAX_RATE);
    return "SAMPLE RATE NOT SUPPORTED";
  }
  return 0;
}

/* do the keys wait for a track that is on its way? For a load, and for a walk that still looks for one (app_walk.h).
 * The browser's keys never do: app_key_browser */
static int app_ld_awaited(const app_t *a) {
  return a->load.loading || a->load.walk.dir;
}

/* holds the 1 ms reader for that track, or lets it go: a key that it acts on at once must not act on a deck that is
 * about to go */
static void app_ld_await(app_t *a) {
  const int on = app_ld_awaited(a);
  pthread_mutex_lock(&a->dk.mx);
  a->inp.rd.ld = (uint8_t)on;
  pthread_mutex_unlock(&a->dk.mx);
}

/* holds the 1 ms reader from the moment a load begins, until rd.ld does it or the load is refused. Else a PLAY pressed
 * while the old track is let go would act on that one, and be lost. Once let go, it waits only for what is still on its
 * way: this load may have been a pick that ended the walk it waited for */
MDJ_TAKES_DECK_LOCK
static void app_ld_hold(app_t *a, int on) {
  pthread_mutex_lock(&a->dk.mx);
  a->inp.rd.hold = (uint8_t)on;
  if (!on)
    a->inp.rd.ld = (uint8_t)app_ld_awaited(a);
  pthread_mutex_unlock(&a->dk.mx);
}

/* is the deck empty for a load's sake, one under way or the next of a walk? The LOADING screen and the lights then
 * stay */
static int app_ld_between(const app_t *a) {
  return a->load.loading || (a->load.walk.dir && !a->trk.have_track);
}

/* a track that cannot be played was asked for. A pick from the browser says so, in the words given; a walk goes on to
 * the next in its list with the next pass */
static void app_ld_bad(app_t *a, const app_walk_t *w, const char *words) {
  if (!w->dir) {
    app_toast(a, words);
    return;
  }
  a->load.walk = *w;
  a->load.walk.passed++;
  app_ld_await(a);
}

MDJ_TAKES_DECK_LOCK
static int app_load_locked(app_t *a);

/* does the deck play, as the DJ sees it? One that waits for the beat does: it has been told to. One that PAUSE brakes,
 * or that plays only while CUE is held, does not. One that stands at its track's end does, unless he had stopped it:
 * with CONTINUE however long it stands there, for the next track may still be looked for; with SINGLE only until the
 * end has been seen to (clk.ended, app_track_ended). Under the lock. FINDINGS Addendum 100 §17 */
MDJ_NEEDS_DECK_LOCK
static int app_deck_plays(app_t *a) {
  const mdj_deck_t *d = a->dk.deck;
  const int at_its_end = !d->clk.playing && (d->clk.pos >> 32) + 2 >= d->clk.src_frames;
  const int goes_on = d->clk.ended || a->cfg.set.play_mode == 0;
  if (at_its_end && goes_on)
    return !d->end_stopped;
  return !mdj_deck_stopped(d) || app_sync_waits(a);
}
#ifndef MDJ_LOAD_HOOK
/* (for tests/loadoff_test.c, which looks at the reader as each load begins. No build of the player defines it) */
#define MDJ_LOAD_HOOK(a) ((void)0)
#endif
/* begins the load whose request stands in a->ldr.ld. 0: its job runs; -1: it failed; -2: it was refused. In the
 * simulator the track is there when it comes back. A request whose rate was read first comes here twice (check). Called
 * without the deck lock.
 *
 * The old track goes before the job begins: there is room for the sound of one (SAFETY D4). What the deck was before is
 * noted for app_ld_finish. A load that follows the one it has stopped takes over that one's note (chained), for that
 * one has emptied the deck */
MDJ_TAKES_DECK_LOCK
static int app_ld_begin(app_t *a) {
  app_ld_t *L = &a->ldr.ld;
  const char *mp3 = L->mp3;
  int64_t tb = mdj_now_us();
  /* (the first time for this request) */
  if (!L->check) {
    L->t0 = tb;
    L->ip_was = mdj_link_client_ip;
    MDJ_LOAD_HOOK(a);
  }
  app_ld_hold(a, 1);
  /* (the LINK client reads from the player whose library this is. Set here, while no job reads) */
  if (L->remote)
    mdj_link_client_ip = L->ip;
  const int far = L->remote || a->sv.job.running;
  const char *bad = L->check < 2 ? app_ld_refused(mp3, far, L->sets, 0, 0) : 0;
  if (bad) {
    app_ld_bad(a, &L->walk, bad);
    goto no;
  }
  if (L->check < 2 && far && a->trk.have_track && app_has_deck(a) && !(L->remote && mdj_src_path_mp3(mp3))) {
    /* over LINK, or beside a save, with a track in place: the loader thread reads the rate first */
    a->load.walk.dir = 0;
    L->check = 1;
    a->load.ld_chk = 1;
    a->load.ld_t0 = a->load.pass_us = tb;
    a->load.ld_passes = 0;
    a->load.ld_gap_us = 0;
    a->load.ld_p0 = a->load.pumps;
    /* (no thread could start: it is read here, and the network goes on from within the LINK client, app_link_wait) */
    if (!app_ld_spawn(a)) {
      a->load.ld_sync = 1;
      app_ld_rate(L);
      a->load.ld_sync = 0;
      mdj_job_done(&a->load.ldj);
    } else if (!a->simu.sim) {
      fprintf(stderr, "load: %s: its sample rate read off the main loop first, the track in place kept meanwhile\n",
              mp3);
      app_ld_hold(a, 0);
      return 0;
    } else
      /* (the simulator waits for it, so that every run is the same) */
      app_ld_wait(a);
    app_ld_join(a);
    a->load.ld_chk = 0;
    L->check = 2;
  }
  if (L->check == 2) {
    /* the rate was read, or the other player did not answer. The track in place is still there */
    if (L->why == LD_WHY_LINK) {
      fprintf(
          stderr,
          "load: %s: the other player did not answer as its sample rate was read: not loaded, the track in place kept\n",
          mp3);
      app_toast(a, "LINK: READ FAILED, NOT LOADED");
      goto no;
    }
    if ((bad = app_ld_refused(mp3, 1, L->sets, L->sr, L->sr_err))) {
      app_ld_bad(a, &L->walk, bad);
      goto no;
    }
  }
  if (L->check >= 2 && !L->remote && L->sets && !a->usb.stick_present) {
    fprintf(stderr, "load: %s: not loaded: the stick went out before it began, the track in place kept\n", mp3);
    goto no;
  }
  /* (asked again, for the deck may have been started while a rate was read. CONTINUE's loads never ask: lock is 0) */
  if (L->lock && app_load_locked(a)) {
    fprintf(stderr, "load: %s: not loaded: LOAD LOCK is on, and the deck was started after it was picked\n", mp3);
    goto no;
  }
  a->load.walk.dir = 0; /* (this load is what comes: a pick ends a walk) */
  if (app_save_full(a)) {
    if (L->check != 3) {
      fprintf(stderr, "load: %s: waits for the save under way: another one waits behind it already\n", mp3);
      app_toast(a, "SAVING TO USB, THEN LOADING");
    }
    L->check = 3;
    a->load.ld_chk = 1;
    app_ld_hold(a, 0);
    return 0;
  }
  if (L->walk.show && app_has_deck(a)) {
    /* TRACK SEARCH: the next track plays if this one does as it goes. Between the key and this a rate may have been
     * read over LINK, and a PAUSE or a PLAY pressed in that time is about the music, whichever track it is */
    pthread_mutex_lock(&a->dk.mx);
    L->play = L->walk.play = app_deck_plays(a);
    pthread_mutex_unlock(&a->dk.mx);
  }
  app_loading(a, mp3);
  /* the deck before the load: 1 empty, 2 standing on a cue point, 0 anything else */
  int was = L->was;
  if (!L->chained) {
    was = 0;
    pthread_mutex_lock(&a->dk.mx);
    if (!a->trk.have_track || !a->dk.deck)
      was = 1;
    else if (a->dk.deck->stut_cue && !a->dk.deck->clk.playing && !app_sync_waits(a))
      was = 2;
    pthread_mutex_unlock(&a->dk.mx);
  }
  int64_t tu = mdj_now_us();
  app_unload(a);
  a->load.ld_unload_us = mdj_now_us() - tu;
  L->ram_rest = app_ram_rest(a);
  L->ram_later = (a->nav.have_lib ? 0 : MDJ_LIB_RAM_MAX) + (a->lnk.have_rlib ? 0 : MDJ_LIB_RAM_MAX);
  app_ld_clear(L);
  L->was = was;
  L->set = a->cfg.set;
  L->trim = a->cfg.trim_mode;
  L->ticks = (uint32_t)a->inp.km.jog_ticks;
  L->pitch = a->dk.pitch_q16;
  L->key_sync = a->dk.key_sync;
  snprintf(a->dec.mp3_path, sizeof a->dec.mp3_path, "%s", mp3);
  a->dec.mp3_reopen = 0;
  L->after = app_save_of(a, L->has_dat ? L->dat : "", L->has_ext ? L->ext : "");
  /* (where a rate was read first, they count from there) */
  if (L->check < 2) {
    a->load.ld_passes = 0;
    a->load.ld_gap_us = 0;
    a->load.ld_p0 = a->load.pumps;
  }
  a->load.ld_t0 = L->t0;
  pthread_mutex_lock(&a->dk.mx);
  /* (rd.ld holds the reader from here on) */
  a->load.loading = 1;
  a->inp.rd.ld = 1;
  a->inp.rd.hold = 0;
  /* a new track begins with the hot cues A to D (DECISIONS Q303). A tap of SHIFT from here on is meant for the new
   * track, also while a walk goes on from one that did not load. A tap whose message is still to come was meant for the
   * old one */
  if (!L->walk.emptied) {
    a->dk.hot_bank = 0;
    a->inp.rd_bank_said = a->inp.rd.bank_flips;
  }
  pthread_mutex_unlock(&a->dk.mx);
  app_ld_spawn(a);
  a->load.ld_waited = a->simu.sim || !a->load.ldj.thread;
  /* (this stretch held the main loop up: it goes into the load's line in the log) */
  {
    int64_t t = mdj_now_us();
    a->load.ld_hold0_us = t - tb;
    if (a->load.ld_hold0_us > a->load.ld_gap_us)
      a->load.ld_gap_us = a->load.ld_hold0_us;
    a->load.pass_us = t;
  }
  /* (no thread could start: the main loop does the job itself) */
  if (!a->load.ldj.thread) {
    app_save_wait(a);
    a->load.ld_sync = 1;
    L->r = app_ld_job(a);
    a->load.ld_sync = 0;
    mdj_job_done(&a->load.ldj);
    return app_ld_finish(a);
  }
  if (a->simu.sim) {
    app_ld_wait(a);
    return app_ld_finish(a);
  }
  return 0;
no:
  app_ld_hold(a, 0);
  mdj_link_client_ip = L->ip_was;
  return -2;
}

/* so many tracks that the stick would not read a walk passes over: a worn stick has bad places. One more, and it is the
 * stick */
#define MDJ_WALK_UNREAD 3

/* the job did not load the track: the words for the screen. A walk goes on only where it was the track's fault: with no
 * answer from the other player, or no memory, the next one would fare no better, and the walk ends here */
static const char *app_ld_failed(app_ld_t *L) {
  app_walk_t *w = &L->walk;
  w->emptied = 1;
  w->was = L->was;
  int its_fault = L->why == LD_WHY_FILE || L->why == LD_WHY_RATE;
  if (L->why == LD_WHY_IO) {
    w->unread++;
    its_fault = w->unread <= MDJ_WALK_UNREAD;
  }
  const int walked = w->dir != 0;
  if (!its_fault)
    w->dir = 0;
  if (L->why == LD_WHY_LINK)
    return "LINK: READ FAILED, NOT LOADED";
  if (L->why == LD_WHY_RATE)
    return "SAMPLE RATE NOT SUPPORTED";
  return walked && L->why == LD_WHY_IO ? "USB: THE TRACKS CANNOT BE READ" : "CANNOT LOAD THIS TRACK";
}

/* the track a walk found is there: how many it passed over */
static void app_walk_say(app_t *a, int passed) {
  char m[48];
  snprintf(m, sizeof m, "%d TRACK%s SKIPPED: CANNOT BE PLAYED", passed, passed == 1 ? "" : "S");
  app_toast(a, m);
}

/* the job is done: its deck goes in place, with the fader, KEY SYNC and the settings as they stand now, not as they
 * were when the load began. The decoder thread starts. With AUTO CUE off the deck plays at once if it was empty or
 * stood on a cue point, as a CDJ does (DECISIONS Q253); so does a track that CONTINUE brought, or TRACK SEARCH on a
 * deck that played. Then the reader is let go, or a newer load begins. 0: loaded; -1: not; -3: stopped. Called without
 * the deck lock */
MDJ_TAKES_DECK_LOCK
static int app_ld_finish(app_t *a) {
  app_ld_t *L = &a->ldr.ld;
  int64_t tf = mdj_now_us();
  app_ld_join(a);
  int r = L->r;
  mdj_deck_t *dk = L->dk;
  L->dk = 0;
  /* (a newer load came, or the stick went, after the job had looked for the last time: this track is thrown away) */
  if (r == 0 && (a->load.ld_have_next || app_ld_stop(a))) {
    r = -3;
    mdj_deck_free(dk);
    free(dk);
    dk = 0;
    mdj_pcm_free(&a->dec.win);
    mdj_src_close(&a->dec.src);
    free(L->grid.b);
    mdj_wave_free(&L->wave);
  }
  if (r == 0) {
    a->trk.rate = L->rate;
    a->trk.total = L->total;
    a->trk.grid = L->grid;
    a->trk.cues = L->cues;
    a->trk.wave = L->wave;
    memcpy(a->trk.anlz, L->anlz, sizeof a->trk.anlz);
    a->trk.saved_gen = a->trk.seen_gen = 0;
    a->trk.saving_gen = 0; /* (a save that still runs is of the track before) */
    a->trk.cue_lossy = L->lossy;
    a->trk.cue_damaged = L->damaged;
    a->trk.cue_other = 0;
    /* (its old cue lists are put right as if a cue point had changed: DECISIONS W74) */
    a->trk.heals = L->heals;
    a->trk.heal_gen = dk->cue_gen =
        L->heals && !L->lossy && a->trk.cue_write && a->trk.heal_fail < 3 && L->anlz[0].path[0];
    if (a->trk.heal_gen)
      fprintf(stderr, "cues: a CDJ does not find all of this track's points: its lists are to be put right\n");
    a->trk.track_remote = mdj_path_is_link(L->mp3);
    pthread_mutex_lock(&a->dk.mx);
    /* (LOOP ROLL reads it in the 1 ms reader, under the lock) */
    a->dk.load_gen++;
    pthread_mutex_unlock(&a->dk.mx);
    snprintf(a->trk.key_raw, sizeof a->trk.key_raw, "%s", L->key);
    /* (the fader and KEY SYNC as they stand now) */
    dk->clk.pitch_q16 = a->dk.pitch_q16;
    mdj_clock_update_rate(&dk->clk);
    dk->key_sync = a->dk.key_sync;
    a->trk.meta = L->meta;
    a->trk.meta.toast = a->ui.toast;
    a->trk.meta.toast_until_ms = a->ui.toast_until_ms;
    a->trk.meta.no_usb = !a->usb.stick_present;
    a->trk.ts_start = dk->cue;
    /* BEAT SYNC takes the new track over, and KEY SYNC its key */
    pthread_mutex_lock(&a->dk.mx);
    a->dk.deck = dk;
    a->dk.oc_gen++;
    app_sync_new_track(a);
    mdj_sync_touch(&a->net.sync);
    app_key_sync_update(a);
    a->trk.synced_cue = dk->cue;
    pthread_mutex_unlock(&a->dk.mx);
    a->trk.have_track = 1;
    /* the settings as they stand now: the job has built the deck with those of the load's begin, and a stick that was
     * put in meanwhile has brought its own */
    app_push_settings(a);
    if (!a->simu.sim) {
      /* (the simulator has no such thread: it decodes by itself) */
      MDJ_STORE(a->dec.dec_run, 1);
      int tr = mdj_thread_start(&a->dec.dec_th, dec_thread, a);
      if (tr) {
        MDJ_STORE(a->dec.dec_run, 0);
        fprintf(stderr, "load: %s: the decoder thread could not start (%s), track unloaded\n", L->mp3, strerror(tr));
        app_unload(a);
        app_toast(a, "CANNOT LOAD: OUT OF MEMORY");
        r = -1;
      }
    }
  }
  if (r == 0) {
    fprintf(stderr, "loaded %s: %s %u Hz %d-bit, %.1f s, case %c, %u beats, %u wave entries, %d cues%s\n", L->mp3,
            mdj_src_name(a->dec.src.kind), a->trk.rate, a->dec.src.bits, (double)a->trk.total / a->trk.rate,
            a->dec.src.kase, a->trk.grid.n, a->trk.wave.det_n, a->trk.cues.n, mem_str());
    /* the list it came from: the browser's as the load was asked, or the one CONTINUE and TRACK SEARCH keep */
    if (L->sets) {
      a->trk.cur_track_id = L->id;
      a->trk.ts_mode = L->ts_mode;
      a->trk.ts_pl = L->ts_pl;
    }
    if (!L->set.auto_cue && L->was) {
      /* as the PLAY key does it: with BEAT SYNC, on the beat */
      pthread_mutex_lock(&a->dk.mx);
      if (a->dk.deck == dk) {
        mdj_play_pause(dk);
        app_sync_start(a, APP_START_TRACK);
      }
      pthread_mutex_unlock(&a->dk.mx);
      fprintf(stderr, "load: AUTO CUE off, the deck was %s: playing at once, as the CDJ\n",
              L->was == 1 ? "empty" : "standing on a cue point");
    }
    if (L->play) {
      /* the next track of CONTINUE, or of TRACK SEARCH on a deck that played: on the master's beat, as after PLAY.
       * FINDINGS Addendum 100 §9 */
      pthread_mutex_lock(&a->dk.mx);
      if (a->dk.deck)
        a->dk.deck->clk.playing = 1;
      app_sync_start(a, APP_START_TRACK);
      pthread_mutex_unlock(&a->dk.mx);
    }
  } else if (L->sets)
    a->trk.cur_track_id = 0;
  /* (the job has told the log) */
  if (r == 0 && L->big)
    app_toast(a, L->big == 1   ? "ANALYSIS TOO BIG: NO BEAT GRID"
                 : L->big == 2 ? "ANALYSIS TOO BIG: NO WAVEFORM"
                               : "ANALYSIS TOO BIG: NO WAVEFORM, NO GRID");
  else if (r == 0 && L->walk.passed)
    app_walk_say(a, L->walk.passed);
  int next = a->load.ld_have_next;
  const char *bad = L->r == -1 && !next ? app_ld_failed(L) : 0;
  if (bad)
    app_ld_bad(a, &L->walk, bad);
  /* the reader is let go: the keys that waited act on the new track next. It stays held where a newer load is to begin,
   * or a walk goes on */
  pthread_mutex_lock(&a->dk.mx);
  a->load.loading = 0;
  a->inp.rd.ld = (uint8_t)(next || a->load.walk.dir);
  a->inp.rd.acc = 0;
  a->inp.rd.acc_dt = 0;
  a->inp.rd.nq_n = a->inp.rd.nq_i = 0;
  a->inp.rd.nq_gap = 0;
  pthread_mutex_unlock(&a->dk.mx);
  /* (a library can have come while the track loaded: SAFETY D4) */
  if (r == 0)
    app_ram_fit(a, 0, MDJ_PCM_POINTS, MDJ_PLAYER_RAM);
  /* the load's line in the log: how long it took, the main loop's longest pass meanwhile, and how long the main loop
   * was held up as it began and as it ended */
  int64_t te = mdj_now_us(), us = te - a->load.ld_t0;
  a->load.ld_hold1_us = te - tf;
  if (a->load.ld_hold1_us > a->load.ld_gap_us)
    a->load.ld_gap_us = a->load.ld_hold1_us;
  if (!a->simu.sim || a->simu.sim_net) {
    if (a->load.ld_waited)
      fprintf(
          stderr,
          "load: %.2f s on the main loop%s, the source opened in %.2f s (its frame index); the network went on %u time(s) meanwhile\n",
          us / 1e6, L->remote ? " from the other player's stick" : "", L->open_us / 1e6, a->load.pumps - a->load.ld_p0);
    else
      fprintf(
          stderr,
          "load: %.2f s on the loader thread%s, the source opened in %.2f s (its frame index); the main loop went on meanwhile, %u passes, the longest %.1f ms; held %.1f ms as it began (the old track's unload %.1f ms) and %.1f ms as it ended%s\n",
          us / 1e6, L->remote ? " from the other player's stick" : "", L->open_us / 1e6, a->load.ld_passes,
          a->load.ld_gap_us / 1e3, a->load.ld_hold0_us / 1e3, a->load.ld_unload_us / 1e3, a->load.ld_hold1_us / 1e3,
          r == 0    ? ""
          : r == -3 ? ": stopped (a newer load, or the stick pulled)"
                    : ": not loaded");
  }
  if (next) {
    int was0 = L->was;
    a->load.ld_have_next = 0;
    a->ldr.ld = a->load.ld_next;
    a->ldr.ld.chained = 1;
    a->ldr.ld.was = was0;
    fprintf(stderr, "load: the newer load begins\n");
    return app_ld_begin(a);
  }
  return r;
}

/* looks at the load under way once a pass, the first thing in app_input_drain, and measures the main loop's longest
 * pass for the log. 1: a track was loaded; -1: one was not; 0: nothing has ended. Where only a sample rate was read, or
 * a save was waited for (ld_chk), the load goes on from here, or a newer one takes its place */
MDJ_TAKES_DECK_LOCK
static int app_load_poll(app_t *a) {
  if (!a->load.loading && !a->load.ld_chk)
    return 0;
  int64_t t = mdj_now_us();
  if (t - a->load.pass_us > a->load.ld_gap_us)
    a->load.ld_gap_us = t - a->load.pass_us;
  a->load.pass_us = t;
  a->load.ld_passes++;
  if (mdj_job_busy(&a->load.ldj) || (a->load.ld_chk && a->ldr.ld.check == 3 && app_save_full(a)))
    return 0;
  if (a->load.ld_chk) {
    app_ld_join(a);
    a->load.ld_chk = 0;
    if (a->ldr.ld.check == 1)
      a->ldr.ld.check = 2;
    if (a->load.ld_have_next) {
      a->load.ld_have_next = 0;
      fprintf(stderr, "load: %s not loaded: another load asked for before it began\n", a->ldr.ld.mp3);
      a->ldr.ld = a->load.ld_next;
    }
    int r = app_ld_begin(a);
    return r < 0 ? -1 : !a->load.loading && !a->load.ld_chk ? 1 : 0;
  }
  return app_ld_finish(a) == 0 ? 1 : -1;
}

/* loads files by their names, without a row of a library: the simulator's TRACK, --track, the tests. meta: what the
 * screen says of the track; 0: the file's name */
MDJ_TAKES_DECK_LOCK
static int app_load_files(app_t *a, const char *mp3, const char *dat, const char *ext, const mdj_ui_meta_t *meta) {
  /* (the request belongs to the job while that runs) */
  if (a->load.loading || a->load.ld_chk) {
    fprintf(stderr, "load: a load is under way: %s not loaded\n", mp3);
    return -1;
  }
  app_ld_t *L = &a->ldr.ld;
  snprintf(L->mp3, sizeof L->mp3, "%s", mp3);
  L->has_dat = dat != 0;
  snprintf(L->dat, sizeof L->dat, "%s", dat ? dat : "");
  L->has_ext = ext != 0;
  snprintf(L->ext, sizeof L->ext, "%s", ext ? ext : "");
  L->has_meta = meta != 0;
  if (meta)
    L->meta = *meta;
  L->art[0] = 0;
  L->remote = mdj_path_is_link(mp3);
  L->ip = mdj_link_client_ip;
  L->key[0] = 0;
  L->sets = 0;
  L->play = 0;
  L->chained = 0;
  L->check = 0;
  L->lock = 0;
  L->walk = (app_walk_t){0};
  return app_ld_begin(a);
}

/* LOAD LOCK, as on a CDJ: a deck that plays takes no new track. 1: so it is, and the screen says so */
MDJ_TAKES_DECK_LOCK
static int app_load_locked(app_t *a) {
  if (!a->cfg.set.load_lock || !app_has_deck(a))
    return 0;
  int playing;
  pthread_mutex_lock(&a->dk.mx);
  playing = a->dk.deck->clk.playing || a->dk.deck->ramp_dir || app_sync_waits(a);
  pthread_mutex_unlock(&a->dk.mx);
  if (playing) {
    app_toast(a, "LOAD LOCK: PAUSE FIRST");
    return 1;
  }
  return 0;
}

/* a load of a library's row, for a walk, or for a pick (a walk with no direction): the request, with the list that the
 * track is in. Then it begins, or waits until the load under way has stopped. A track of the other player's is refused
 * while that player is silent, for each file would wait 2 s for a connection. LINK LOST is said only once it is really
 * gone (DECISIONS Q274). LOAD LOCK stops all but CONTINUE. 0: under way; 1: LOAD LOCK; below 0: refused */
MDJ_TAKES_DECK_LOCK
static int app_load_for(app_t *a, const app_walk_t *w, const mdj_track_t *t, int remote) {
  const int lock = (w->show || !w->dir) && a->cfg.set.load_lock;
  if (lock && app_load_locked(a))
    return 1;
  if (remote) {
    if (!a->lnk.have_rlib || a->lnk.link_lost) {
      app_toast(a, "LINK LOST: NOT LOADED");
      fprintf(stderr, "link: the other player is gone (LINK LOST): not loading '%s'\n", t->title);
      return -1;
    }
    if (!app_ip_alive(a, a->lnk.rlib_ip)) {
      app_toast(a, "LINK: PLAYER SILENT, NOT LOADED");
      fprintf(stderr, "link: the player whose stick this is has been silent %d s: not loading '%s'\n",
              MDJ_SYNC_PEER_TIMEOUT_US / 1000000, t->title);
      return -1;
    }
  }
  int busy = a->load.loading || a->load.ld_chk;
  app_ld_t *L = busy ? &a->load.ld_next : &a->ldr.ld;
  const char *root = app_root(a, remote);
  mdj_lib_t *lib = remote ? &a->lnk.rlib : &a->nav.lib;
  /* (a pick that is refused at once leaves the load under way alone) */
  if (busy) {
    char p[sizeof L->mp3];
    mdj_lib_file(lib, t, 0, root, p, sizeof p);
    const char *bad = app_ld_refused(p, remote || a->sv.job.running, 1, 0, 0);
    if (bad) {
      app_ld_bad(a, w, bad);
      return -2;
    }
  }
  mdj_lib_file(lib, t, 0, root, L->mp3, sizeof L->mp3);
  mdj_lib_file(lib, t, 1, root, L->dat, sizeof L->dat);
  L->has_dat = L->has_ext = 1;
  snprintf(L->ext, sizeof L->ext, "%s", L->dat);
  size_t l = strlen(L->ext);
  if (l > 4 && !strcmp(L->ext + l - 4, ".DAT"))
    memcpy(L->ext + l - 4, ".EXT", 4);
  memset(&L->meta, 0, sizeof L->meta);
  snprintf(L->meta.title, sizeof L->meta.title, "%s", t->title);
  snprintf(L->meta.artist, sizeof L->meta.artist, "%s", t->artist);
  mdj_keyname_format(t->key, a->cfg.set.key_alnum, L->meta.key, sizeof L->meta.key);
  L->meta.bpm100 = t->bpm100;
  L->has_meta = 1;
  snprintf(L->key, sizeof L->key, "%s", t->key);
  snprintf(L->root, sizeof L->root, "%s", root);
  snprintf(L->art, sizeof L->art, "%s", mdj_lib_artwork_path(lib, t->artwork_id));
  L->remote = remote;
  L->ip = remote ? a->lnk.rlib_ip : mdj_link_client_ip;
  L->sets = 1;
  L->id = t->id;
  /* (the list that the browser shows, for TRACK SEARCH) */
  L->ts_mode = a->nav.br.mode == MDJ_BR_PLAYLIST ? MDJ_BR_PLAYLIST : MDJ_BR_TRACKS;
  L->ts_pl = a->nav.br.playlist_id;
  L->play = 0;
  /* (TRACK SEARCH and CONTINUE stay in the list that they go along) */
  if (w->dir) {
    L->play = w->play;
    L->ts_mode = w->mode;
    L->ts_pl = w->list;
  }
  L->walk = *w;
  /* (where an earlier load of the walk has emptied the deck, what it was before that one counts) */
  L->chained = w->emptied;
  L->was = w->was;
  L->check = 0;
  L->lock = lock;
  if (busy) {
    a->load.walk.dir = 0;
    a->load.ld_have_next = 1;
    mdj_job_cancel(&a->load.ldj);
    fprintf(stderr, "load: another load asked for: the one under way stops, this one follows\n");
    return 0;
  }
  return app_ld_begin(a);
}

/* a track picked in the browser */
MDJ_TAKES_DECK_LOCK
static int app_load_track(app_t *a, const mdj_track_t *t, int remote) {
  static const app_walk_t none = {0};
  return app_load_for(a, &none, t, remote);
}
