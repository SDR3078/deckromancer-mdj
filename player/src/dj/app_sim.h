/* app_sim.h — the player on a computer (--sim): a script of events played against its own functions, which the unit
 * never runs.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * run_sim takes the script line by line: a time in ms, an event, what belongs to it; # begins a comment. It renders the
 * deck into a file up to that time, block by block, and after each comes the main loop's pass, the unit's own
 * (app_pass, app_sim_block). Then it does what the event says (app_sim_event); one that is a button goes through the
 * button's own function (act_key). Its clock is the sound rendered so far, so a script gives the same every time. With
 * --net it keeps pace with the real clock, on a real network. The scripts are tests/testdata/sim_*.txt.
 *
 * Threads: the main thread, which stands in for the main loop, the audio thread's render, the decoder and the 1 ms
 * reader. A track's load and the LINK library job have their own threads, and it waits for each. With --link-serve the
 * LINK file service has one as well, and with --net the beat thread.
 *
 * The call is mdj_player --sim OUT.raw SCRIPT.txt [--shots DIR], and with it the unit's own options and these:
 *   --track MP3 DAT EXT    a track without a library; or --stick DIR, a folder that is laid out like the stick
 *   --save-cues            cue points are written back, as on the unit
 *   --unit TYPE            the unit's type; --jog FILE TYPE as well, with what goes to the jog's display in FILE
 *   --link-serve DIR PORT  the other player's stick, served on the loopback
 *   --link-peer PORT       where to look for it
 *   --net SYSNET           a real network, that of the interface eth0 in the folder SYSNET (a test's own network)
 *   --mlock                every page locked, as on the unit, so that RAM says what it would hold there
 *
 * The events. How each one works stands at its function in app_simevent.h; DIR is that of --shots, else the current
 * folder.
 *   the deck         PLAY, CUE_DOWN, CUE_UP, HOT n [shift], HOT_UP n, MEM, MEMDEL, CALL -1/1, LOOP beats,
 *                    LOOP_EXIT, BEATLOOP, LOOPSIZE n, JUMP beats, SEEK ms, REV 0/1, SLIP 0/1, QUANT 0/1, MT 0/1,
 *                    PITCH percent, JOG counts touched, TOUCH 0/1
 *   the sync         SYNC, MASTER, KEYSHIFT semitones, KEYSYNC 0/1; the other player: PEER, PEERREQ, PEERCTL, PEERSYNC
 *                    0/1, PEERGONE, PEERJITTER
 *   as records       BUTTONS shift eject ms, LADDER bank adc ms [shift], DELTAS rotary jog [touched], PUSH dps ms
 *                    [touched], JOGFILE name, KNOB k0 k1 k2: what the driver would give, through the reader's own step
 *   tracks, browser  LOAD id, TRACK name, USB 0/1, LINK, UNLINK, SCREEN browse or deck, ROTARY n [letters], TRACKS,
 *                    PLAYLISTS, OPEN, SORT
 *   settings         ZOOM, ZOOMSET n, WAVE, TIME, PITCHRANGE n, LOADLOCK 0/1, PLAYMODE 0/1, BRAKE brake_ms start_ms,
 *                    VSA n, MYSETTINGS, SAVE (the cue points at once)
 *   flag files       JOGREC 0/1, FRAMEREC 0/1
 *   faults           STALL blocks, JITTER us, POSTLATE us, SLOWPASS us, XRUN, NOSOUND 0/1
 *   what it shows    SHOT name.ppm (the screen), LEDS, FRAMES, BROWSER, RAM label (a line in the log each), TRACE
 *                    (nothing by itself: MDJ_SIM_TRACE has a line for every event)
 *   END              the script ends here
 *
 * The environment: MDJ_SIM_TRACE, MDJ_SIM_BLOCKS and MDJ_SIM_RDTRACE (app_input.h) make it say more. MDJ_SIM_PERIOD,
 * MDJ_SIM_DRAIN, MDJ_SIM_FPS and MDJ_SIM_REF stand in app_sim_begin. The faults of the stick are at their places:
 * MDJ_SIM_ROFAIL, MDJ_SIM_RWFAIL and MDJ_SIM_FSYNC_FAIL in app_save.h */
#ifndef APP_SIM_H
#define APP_SIM_H

/* in this order; each uses what stands above it */
#include "app_simrun.h"   /* a session: the blocks of sound, the main loop's pass, the panel's records */
#include "app_simevent.h" /* the events and their table */

/* ---------- the script, from its first line to its last ---------- */
/* a number that the environment gives, if it lies between these two; else `otherwise` */
static int app_sim_env(const char *name, int least, int most, int otherwise) {
  const char *e = getenv(name);
  const int n = e ? atoi(e) : least - 1;
  return n >= least && n <= most ? n : otherwise;
}

/* MDJ_SIM_FPS=n (1 to 50): a frame every 1000/n ms of its time goes through mdj_fb_flip to a model of fb0, which has
 * one page, as on the unit, and is turned as the unit would turn it. After every flip the model must hold the frame
 * (app_frames_log) */
static void app_sim_panel(app_t *a, app_session_t *s) {
  const int fps = app_sim_env("MDJ_SIM_FPS", 1, 50, 0);
  mdj_fb_t *f = &s->panel;
  *f = s->shot;
  f->mem = 0;
  if (fps && (f->map = calloc(f->len, 1))) {
    mdj_fb_offscreen(f);
    if (f->ram) {
      s->fps = fps;
      mdj_fb_set_rot(f, a->inp.km.rotate >= 0 ? a->inp.km.rotate : mdj_fb_unit_rot(a->inp.unit_type));
    }
  }
  s->panel_was = *f;
}

/* the output clock: each block is heard behind a full buffer of the device's geometry (mdj_outclock.h). MDJ_SIM_BLOCKS:
 * a line for each block, as that clock records it. The tests judge the beats by them */
static void app_sim_outclock(app_t *a, app_session_t *s) {
  s->buffer = (int64_t)a->cfg.set.audio_periods * a->cfg.set.audio_period;
  a->au.au_lat_frames = (uint32_t)s->buffer;
  s->say_blocks = getenv("MDJ_SIM_BLOCKS") != 0;
  if (s->say_blocks)
    fprintf(stderr, "sim: blocks: heard %lld frames after they are written, sync_trim_us %d\n", (long long)s->buffer,
            a->cfg.set.sync_trim_us);
}

/* the session before its first line; 0, or 1 when a file does not open */
static int app_sim_begin(app_t *a, app_session_t *s, const char *out, const char *script) {
  s->script = fopen(script, "r");
  if (!s->script) {
    perror(script);
    return 1;
  }
  s->out = fopen(out, "wb");
  if (!s->out) {
    perror(out);
    return 1;
  }
  s->trace = getenv("MDJ_SIM_TRACE") != 0;
  s->shot = (mdj_fb_t){.w = 480, .h = 272, .bpp = 16, .stride = 960, .pages = 1, .len = 480 * 272 * 2, .fd = -1};
  s->shot.mem = calloc(s->shot.len, 1);
  a->simu.sim_fb = s->shot.mem ? &s->shot : 0;
  app_sim_panel(a, s);
  /* MDJ_SIM_PERIOD: the block that is rendered, with a pass of the main loop after it. 96 frames are about 2 ms, as on
   * the unit */
  s->block = (uint32_t)app_sim_env("MDJ_SIM_PERIOD", 32, PERIOD, PERIOD);
  /* MDJ_SIM_DRAIN=block: the main loop takes what is in the reader's mailbox once a block, and not after each record */
  const char *drain = getenv("MDJ_SIM_DRAIN");
  a->simu.sim_drain_block = drain && !strcmp(drain, "block");
  s->net_t0 = mdj_now_us();
  a->ui.t0_us = a->simu.sim_net ? s->net_t0 : 0; /* (the screen's clock, app_ui_ms, from the session's 0) */
  /* no network: the beat mailbox alone (app_sim_beat_take) */
  if (!a->simu.sim_net) {
    a->net.pln.fd[0] = a->net.pln.fd[1] = a->net.pln.fd[2] = -1;
    a->net.pln.wake[0] = a->net.pln.wake[1] = -1;
  }
  app_sim_outclock(a, s);
  /* the self-check: MDJ_SIM_REF names the track decoded from end to end. A block that is played plainly has to be the
   * same, sample for sample, and so has each piece that the decoder hands over */
  const char *ref = getenv("MDJ_SIM_REF");
  if (ref) {
    s->ref = (int16_t *)slurp(ref, MDJ_FILE_MAX, &s->ref_n);
    s->ref_n /= 4;
  }
  g_dbg_ref = s->ref;
  g_dbg_refn = (uint32_t)s->ref_n;
  mdj_pcm_debug_hook = dbg_hook;
  return 0;
}

/* the script's next line with an event in it; 0: there is none left */
static int app_sim_line(app_session_t *s) {
  while (fgets(s->line, sizeof s->line, s->script)) {
    long long when;
    int *n = s->n;
    if (s->line[0] == '#' || sscanf(s->line, "%lld %31s", &when, s->ev) < 2)
      continue;
    s->when = when;
    memset(s->n, 0, sizeof s->n);
    s->word[0] = 0;
    s->nn = sscanf(s->line, "%*d %*s %d %d %d %d %d %d", n, n + 1, n + 2, n + 3, n + 4, n + 5);
    sscanf(s->line, "%*d %*s %127s", s->word);
    return 1;
  }
  return 0;
}

/* the session's last lines, and all that it held */
static void app_sim_end(app_t *a, app_session_t *s) {
  if (a->proc.handover)
    fprintf(stderr, "sim: handover to the stock app: %s (exit 42)\n", a->proc.handover);
  fclose(s->script);
  fclose(s->out);
  char under[48] = "", stops[48] = "";
  if (a->simu.under_offline)
    snprintf(under, sizeof under, " (%d while the USB was out)", a->simu.under_offline);
  if (a->simu.sim_stops_off)
    snprintf(stops, sizeof stops, " (%u while the USB was out)", a->simu.sim_stops_off);
  fprintf(stderr,
          "sim: %u frames (%.1f s) rendered, %d screenshots, %d window underruns%s, %u held by the silent stop%s%s%s\n",
          s->frames, (double)s->frames / MDJ_OUT_RATE, s->shots,
          a->simu.under_total + (a->trk.have_track ? a->dec.win.underruns : 0), under, a->simu.sim_stops, stops,
          s->ref ? (s->ref_bad ? ", SELF-CHECK FAILED" : ", self-check ok") : "", mem_str());
  if (s->fps)
    app_frames_log(s);
  a->simu.sim_fb = 0;
  g_dbg_ref = 0;
  free(s->panel.map);
  free(s->panel.ram);
  free(s->shot.mem);
  free(s->ref);
  free(a->simu.sim_jf.r);
  a->simu.sim_jf.r = 0;
  a->simu.sim_jf.n = 0;
}

/* plays the script; out: the file for the sound. What main gives back: 0; 42, the unit was handed over; 3, the
 * self-check found a difference; 1, a file did not open */
MDJ_TAKES_DECK_LOCK
static int run_sim(app_t *a, const char *out, const char *script) {
  app_session_t s = {.script = 0};
  if (app_sim_begin(a, &s, out, script))
    return 1;
  while (!a->proc.handover && app_sim_line(&s)) {
    while (s.ms < s.when)
      app_sim_block(a, &s);
    if (!strcmp(s.ev, "END"))
      break;
    app_sim_event(a, &s);
  }
  app_sim_end(a, &s);
  return a->proc.handover ? 42 : s.ref_bad ? 3 : 0;
}

/* a simulation from its call to its end; what main gives back is run_sim's. (Kept out of main, which the unit runs too:
 * its stack would have to hold all this) */
MDJ_TAKES_DECK_LOCK
__attribute__((noinline)) static int app_simulate(app_t *a, const app_call_t *c) {
  if (a->simu.sim_mlock) {
    if (mlockall(MCL_CURRENT | MCL_FUTURE) == 0)
      fprintf(stderr, "mlock: on (MCL_CURRENT|MCL_FUTURE, as the device path pins after its threads start)\n");
    else
      fprintf(stderr, "mlock: FAILED: %s\n", strerror(errno));
  }
  /* (as on the unit: the stick's MDJ_KEYMAP.txt as it is mounted, then what the type of unit has, and then a
   * track) */
  if (!c->mp3)
    app_mount_stick(a);
  if (c->unit) {
    mdj_keymap_unit(&a->inp.km, a->inp.unit_type);
    mdj_led_unit(a->inp.unit_type);
    a->inp.km_unit = 1;
  }
  if (c->mp3) {
    a->usb.stick_present = 1;
    if (app_load_files(a, c->mp3, c->dat, c->ext, 0) == 0)
      for (int i = 0; i < 100; i++)
        if (!mdj_pcm_fill_step(&a->dec.win))
          break;
  } else
    app_diag(a, -1);
  int r = run_sim(a, c->sim_out, c->sim_script);
  app_unload(a);
  app_settings_flush(a);
  fprintf(stderr, "sim: %d cue write(s), %d error(s)\n", a->trk.cue_saves, a->trk.cue_save_errors);
  if (a->ui.jog.kind != MDJ_JOG_NONE)
    fprintf(stderr, "sim: jog display %d frame(s) written, %d error(s)\n", a->ui.jog.writes, a->ui.jog.errors);
  if (a->net.pln_open) {
    fprintf(
        stderr,
        "sim: prolink: rx %u tx %u (%u failed), %u unparsed, %u without a kernel time; beats sent %u, late (> 2 ms) %u, dropped %u, latest %u us; superseded unsent %u, held %u, never posted %u\n",
        a->net.pln.rx, a->net.pln.tx, a->net.pln.tx_fail, a->net.pl_bad, a->net.pln.ts_missing,
        MDJ_LOAD(a->net.pln.beats_sent), MDJ_LOAD(a->net.pln.beats_late), MDJ_LOAD(a->net.pln.beats_dropped),
        MDJ_LOAD(a->net.pln.late_max_us), a->net.bt.superseded, a->net.bt.held, a->net.bn.missed);
    app_beat_diag(a, "sim: ");
    mdj_plnet_close(&a->net.pln);
  }
  /* (LeakSanitizer: nothing left behind) */
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  if (a->net.link_open)
    mdj_link_close(&a->net.link);
  free(a);
  return r;
}

#endif
