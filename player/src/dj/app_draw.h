/* app_draw.h — the screens as they are drawn (app_draw), the jog's display, the LEDs.
 * A piece of app_screen.h, which alone includes it, and whose head says which thread runs what. */

/* ---------- the screens (app_draw), the jog display, the LEDs ---------- */
/* copies the deck for the drawing, under the deck lock: 5.6 KB, all but the stretcher's buffer kl_src (32 KB), which
 * nothing drawn reads. The audio thread and the 1 ms reader need the lock, and the drawing takes milliseconds. A RELOOP
 * that waits for its beat has its loop shown as running from the key on, as on a CDJ */
static void app_deck_snap(mdj_deck_t *s, const mdj_deck_t *d) {
  size_t o = offsetof(mdj_deck_t, kl_src), e = o + sizeof d->kl_src;
  memcpy(s, d, o);
  memcpy((char *)s + e, (const char *)d + e, sizeof *d - e);
  if (mdj_reloop_waits(d))
    s->loop_active = 1;
}

/* a line of the info: how many there are, and, in a library that was cut short, of how many. 1, the lines it made */
static int app_info_count(char l[40], const char *what, uint32_t n, uint32_t left) {
  int k = snprintf(l, 40, "%-11s %u", what, n);
  if (left)
    snprintf(l + k, (size_t)(40 - k), " OF %u", n + left);
  return 1;
}

/* the own stick's library file is there, and not one track of it can be read (app_lib_unread) */
#define MDJ_LIB_LOST "LIBRARY FILE DAMAGED: NO TRACK LEFT"

/* the info of a source, behind BACK at the browser's top: its tracks and playlists, the date of its export, and the own
 * stick's space or the other player's name. It is shown and never logged. How many lines it made. (The space is left
 * out in the simulator: that would be the computer's own disk.) DECISIONS Q274 */
static int app_info_lines(app_t *a, char l[][40]) {
  mdj_lib_t *L = app_lib(a);
  int n = 0;
  int64_t mt = a->nav.browse_remote ? a->lnk.rlib_mtime : a->nav.lib_mt;
  n += app_info_count(l[n], "TRACKS", L->n, L->left.tracks);
  n += app_info_count(l[n], "PLAYLISTS", L->npl, L->left.playlists);
  if (mt > 0) {
    time_t tt = (time_t)mt;
    struct tm tm;
    if (gmtime_r(&tt, &tm))
      snprintf(l[n++], 40, "UPDATED     %04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
  }
  if (a->nav.browse_remote)
    snprintf(l[n++], 40, "PLAYER      %.16s", a->nav.br.remote_name);
  else if (!a->simu.sim) {
    /* (in tenths of a GB) */
    struct statvfs v;
    if (statvfs(a->usb.stick, &v) == 0 && v.f_blocks) {
      uint64_t t = (uint64_t)v.f_blocks * v.f_frsize / 100000000u, fr = (uint64_t)v.f_bfree * v.f_frsize / 100000000u;
      snprintf(l[n++], 40, "USED        %u.%u GB OF %u.%u GB", (unsigned)((t - fr) / 10), (unsigned)((t - fr) % 10),
               (unsigned)(t / 10), (unsigned)(t % 10));
      snprintf(l[n++], 40, "FREE        %u.%u GB", (unsigned)(fr / 10), (unsigned)(fr % 10));
    }
  }
  return n;
}

/* the browser where there is no library to show: which source, and why. It is loading, no player is heard, the link is
 * lost, or the job was refused; no stick, or no library on it */
static void app_draw_source(app_t *a, mdj_fb_t *f) {
  char h[48];
  const char *m;
  mdj_fb_clear(f, mdj_rgb565(6, 6, 10));
  mdj_fb_fill(f, 0, 0, 480, 16, mdj_rgb565(24, 24, 34));
  if (a->nav.browse_remote) {
    snprintf(h, sizeof h, "LINK %s", a->nav.br.remote_name);
    m = a->lnk.ljob.running ? "LOADING THE OTHER PLAYER'S LIBRARY"
        : a->lnk.link_lost  ? "LINK LOST"
        : !a->lnk.peer_ip   ? "NO PLAYER ON THE LINK PORT"
        : a->lnk.link_msg   ? a->lnk.link_msg
                            : "NO LIBRARY";
  } else {
    /* (km_read: a stick has been mounted. In the simulator stick_present does not say it) */
    snprintf(h, sizeof h, "USB");
    m = a->usb.bad_pdb                           ? MDJ_LIB_LOST
        : a->usb.stick_present || a->usb.km_read ? "NO REKORDBOX LIBRARY ON THE STICK"
                                                 : "INSERT A USB STICK";
  }
  mdj_fb_print(f, &MDJ_F_SMALL, 6, 2, h, a->nav.browse_remote ? mdj_rgb565(80, 200, 255) : mdj_rgb565(255, 180, 0),
               460);
  mdj_fb_print(f, &MDJ_F_MED, (480 - mdj_fb_textw(&MDJ_F_MED, m)) / 2 > 4 ? (480 - mdj_fb_textw(&MDJ_F_MED, m)) / 2 : 4,
               124, m, a->lnk.link_lost && a->nav.browse_remote ? mdj_rgb565(255, 90, 90) : mdj_rgb565(200, 200, 220),
               470);
  if (a->nav.browse_remote && a->lnk.link_lost)
    mdj_fb_print(f, &MDJ_F_SMALL, (480 - mdj_fb_textw(&MDJ_F_SMALL, "USB: YOUR OWN STICK")) / 2, 150,
                 "USB: YOUR OWN STICK", mdj_rgb565(150, 150, 170), 0);
}

/* the player's message on a screen that is not the deck's, which draws its own (mdj_ui.h). A load that fails leaves no
 * deck, so what it says has to be seen here. In the browser it lies over the top line, which names the list, and never
 * over a row */
static void app_draw_toast(app_t *a, mdj_fb_t *f, int y) {
  if (!a->ui.toast[0] || app_ui_ms(a) >= a->ui.toast_until_ms)
    return;
  mdj_fb_fill(f, 0, y, f->w, 16, mdj_rgb565(0, 0, 0));
  mdj_fb_print(f, &MDJ_F_MED, 6, y, a->ui.toast, mdj_rgb565(255, 220, 80), f->w - 12);
}

/* the tempo that the deck's screen shows while the sync drives it; all 0: the deck's own */
typedef struct {
  int bpm_sync;
  int32_t q16;
  uint32_t bpm100;
} app_shown_tempo_t;

MDJ_NEEDS_DECK_LOCK
static app_shown_tempo_t app_shown_tempo(app_t *a) {
  mdj_sync_t *s = &a->net.sync;
  app_shown_tempo_t t;
  t.bpm_sync = s->bpm_sync;
  t.q16 = mdj_sync_shown_q16(s);
  t.bpm100 = mdj_sync_shown_bpm100(s);
  return t;
}

/* draws the screen that is on. It is called WITHOUT the deck lock: the deck is copied under it and drawn from the copy.
 * A frame takes milliseconds, and the audio thread must never wait for one */
MDJ_TAKES_DECK_LOCK
static void app_draw(app_t *a, mdj_fb_t *f) {
  if (a->rec.fr.on)
    app_fr_begin(a, f);
  if (a->ui.screen == SCREEN_BROWSE) {
    if (!app_have_lib(a))
      app_draw_source(a, f);
    else if (a->nav.br.info) {
      /* (the info is read once each time it is opened: to count a FAT's free clusters takes long on this kernel) */
      char h[48];
      if (!a->nav.info_ok) {
        a->nav.info_n = app_info_lines(a, a->nav.info_l);
        a->nav.info_ok = 1;
      }
      int n = a->nav.info_n;
      char (*l)[40] = a->nav.info_l;
      mdj_fb_clear(f, mdj_rgb565(6, 6, 10));
      mdj_fb_fill(f, 0, 0, 480, 16, mdj_rgb565(24, 24, 34));
      snprintf(h, sizeof h, "%s%s  INFO", a->nav.browse_remote ? "LINK " : "USB",
               a->nav.browse_remote ? a->nav.br.remote_name : "");
      mdj_fb_print(f, &MDJ_F_SMALL, 6, 2, h, a->nav.browse_remote ? mdj_rgb565(80, 200, 255) : mdj_rgb565(255, 180, 0),
                   460);
      for (int i = 0; i < n; i++)
        mdj_fb_print(f, &MDJ_F_MED, 24, 40 + i * 26, l[i], mdj_rgb565(205, 205, 215), 440);
    } else {
      /* (it fills the whole panel by itself, so nothing is cleared before it) */
      app_browse_art(a);
      if (f->w != 480 || f->h != 272)
        mdj_fb_clear(f, mdj_rgb565(6, 6, 10));
      mdj_browse_draw(f, app_lib(a), &a->nav.br, 0, 0, 480, 272);
    }
    app_draw_toast(a, f, 0);
    if (a->rec.fr.on)
      app_fr_drawn(a, 0);
    return;
  }
  const mdj_deck_t *d = 0;
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck && a->ui.deck_snap) {
    app_deck_snap(a->ui.deck_snap, a->dk.deck);
    d = a->ui.deck_snap;
  }
  a->trk.meta.sync = a->net.sync.sync && !a->net.sync.master;
  a->trk.meta.master = a->net.sync.master;
  a->trk.meta.sync_locked = a->net.sync.locked;
  a->trk.meta.sync_range = a->net.sync.out_of_range;
  a->trk.meta.sync_no_beats = a->net.sync.no_beats;
  a->trk.meta.key_index = mdj_keyname_index(a->trk.key_raw);
  a->trk.meta.key_alnum = a->cfg.set.key_alnum;
  a->trk.meta.peer_seen = a->lnk.peer_ip != 0;
  snprintf(a->trk.meta.peer, sizeof a->trk.meta.peer, "%s", a->lnk.peer_name);
  a->trk.meta.track_remote = a->trk.track_remote;
  a->trk.meta.player_num = a->net.sync.my_num;
  a->trk.meta.on_air = a->net.pl_onair;
  int hb = a->dk.hot_bank;
  /* (the bank is the 1 ms reader's) */
  app_shown_tempo_t tempo = app_shown_tempo(a);
  pthread_mutex_unlock(&a->dk.mx);
  a->trk.meta.bpm_sync = tempo.bpm_sync;
  a->trk.meta.tempo_q16 = tempo.q16;
  a->trk.meta.tempo_bpm100 = tempo.bpm100;
  int np = a->inp.npads ? a->inp.npads : 8;
  if (d)
    mdj_ui_deck_pads(f, d, &a->trk.wave, &a->trk.meta, MDJ_ZOOM_MS[a->cfg.zoom_i], a->cfg.elapsed, a->trk.total,
                     app_ui_ms(a), np, (np < 8 && a->cfg.set.hotcue_bank) ? hb : -1);
  else if (app_ld_between(a)) {
    /* (a track is being read: LOADING until its deck is there) */
    app_loading_draw(f);
    app_draw_toast(a, f, 206);
  } else {
    mdj_fb_clear(f, mdj_rgb565(6, 6, 10));
    mdj_fb_print(f, &MDJ_F_MED, 6, 6,
                 a->nav.have_lib || app_have_lib(a) ? "Turn BROWSE to pick a track"
                 : a->lnk.peer_ip                   ? "Insert a USB stick, or LINK for the other player"
                                                    : "Insert a rekordbox USB stick",
                 mdj_rgb565(200, 200, 220), 0);
    app_draw_toast(a, f, 206);
  }
  if (a->rec.fr.on)
    app_fr_drawn(a, d);
}

/* the jog's display, about 25 times a second: the platter's mark, a turn in 1.8 s, the cue point's, VINYL and the
 * touch. On the MDJ-900's ring the two VINYL lights blink while a big backspin would run out of sound: that needs 12 s
 * decoded behind the playhead, or all there is up to the track's start or the loop's (mdj_pcm_backspin_ready).
 * DECISIONS Q203 */
MDJ_TAKES_DECK_LOCK
static void app_jog(app_t *a, int64_t t) {
  if (a->ui.jog.kind == MDJ_JOG_NONE)
    return;
  uint32_t pos = 0, cue = MDJ_JOG_NOCUE, lo = MDJ_PCM_NOPIN;
  int playing = 0, vinyl = 0, touched = 0;
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck) {
    pos = mdj_deck_shown_pos(a->dk.deck);
    cue = a->dk.deck->cue;
    playing = a->dk.deck->clk.playing;
    vinyl = a->dk.deck->vinyl;
    touched = a->dk.deck->touched;
    /* (the frame that is heard, as on the screen) */
    if (a->dk.deck->loop_active && a->dk.deck->loop_out != MDJ_NOCUE)
      lo = a->dk.deck->loop_in;
  }
  pthread_mutex_unlock(&a->dk.mx);
  int lit = vinyl;
  if (vinyl && a->ui.jog.kind == MDJ_JOG_LEDRING && a->trk.have_track && !mdj_pcm_backspin_ready(&a->dec.win, lo))
    lit = (int)((t / 250000) & 1);
  if (a->simu.sim && lit != a->ui.vinyl_lit && getenv("MDJ_SIM_TRACE"))
    fprintf(stderr, "sim: vinyl lights %s at %lld ms\n", lit ? "on" : "off", (long long)(t / 1000));
  a->ui.vinyl_lit = lit;
  mdj_jog_update(&a->ui.jog, pos, a->trk.rate ? a->trk.rate : 44100, cue, playing, lit, touched);
}

/* SYNC's light. On the MASTER deck it says whether its SYNC is on. Else it is lit when the deck is on the beat, off it
 * on purpose (BPM SYNC), or on a track without beats. It blinks on the way to the beat, and while the master's tempo is
 * out of the deck's reach. DECISIONS Q309 */
static int app_led_sync(const mdj_sync_t *s, int blink) {
  if (s->master)
    return s->sync_wanted;
  if (!s->sync)
    return 0;
  if (s->out_of_range)
    return blink;
  return s->locked || s->bpm_sync || s->no_beats ? 1 : blink;
}

/* which LEDs are to be lit, under the deck lock; mdj_led knows which of them the unit has. USB and LINK: the source
 * that the browser shows, and the one that the loaded track came from, or comes from. Both are lit when the DJ plays
 * from one and looks through the other (DECISIONS Q283). The other lights are the deck's. Without a deck they are dark,
 * but while a track loads they stay as they were. The simulator does not blink: it says which half of a blink it is
 * (sim_blink) */
MDJ_NEEDS_DECK_LOCK
static void app_led_state(app_t *a) {
  mdj_out_t *o = &a->ui.out;
  mdj_deck_t *d = a->dk.deck;
  int blink = a->simu.sim ? a->simu.sim_blink : (int)((app_now(a) / 250000) & 1), between = app_ld_between(a),
      tr = (a->trk.have_track && d) || between, rem = between ? a->ldr.ld.remote : a->trk.track_remote;
  mdj_led(o, LED_USB, (tr && !rem) || !a->nav.browse_remote);
  mdj_led(o, LED_LINK, (tr && rem) || a->nav.browse_remote);
  a->ui.lamp_fast = d && d->adjusts;
  if (!d) {
    if (between)
      return;
    for (int i = 0; i < LED__N; i++)
      if (i != LED_USB && i != LED_LINK)
        mdj_led(o, i, 0);
    return;
  }
  /* PLAY and CUE as on a CDJ-2000NXS2. Both are lit while it plays, and once it has played its track through. While it
   * stands PLAY blinks, and CUE is lit on the cue point; anywhere else it blinks too, for there it would set a new one.
   * FINDINGS Addendum 105 §8a, 107 §3h */
  const int on_cue = d->stut_cue && mdj_pos(d) == d->cue;
  const int plays = mdj_deck_goes(d);
  mdj_led(o, LED_PLAY, plays ? 1 : blink);
  mdj_led(o, LED_CUE, plays || on_cue ? 1 : blink);
  /* (a RELOOP that waits for the beat counts as running, as on the screen; a hot cue that waits shows nothing) */
  const int loops = mdj_loop_shown(d);
  /* the end of the loop that the jog moves blinks fast, 3.2 times a second, and the other one is dark, as on a CDJ */
  const int fast = a->simu.sim ? a->simu.sim_blink : (int)((app_now(a) / 156250) & 1);
  const int in = d->loop_in != MDJ_NOCUE, out = d->loop_out != MDJ_NOCUE, end = d->adjusts;
  mdj_led(o, LED_LOOP_IN, end ? end == MDJ_ADJUST_IN && fast : in);
  mdj_led(o, LED_LOOP_OUT, end ? end == MDJ_ADJUST_OUT && fast : out);
  mdj_led(o, LED_RELOOP, loops);
  /* SLIP blinks while the music is away from a track that still runs on (mdj_slip_away) */
  mdj_led(o, LED_SLIP, d->slip ? (mdj_slip_away(d) ? blink : 1) : 0);
  mdj_led(o, LED_MT, d->master_tempo);
  mdj_led(o, LED_SYNC, app_led_sync(&a->net.sync, blink));
  mdj_led(o, LED_MASTER, a->net.sync.master);
  /* a HOT CUE button's light is that of the cue it drives in this bank */
  for (int i = 0; i < 8; i++) {
    int n = app_pad_logical(a, i);
    mdj_led(o, LED_HOT1 + i, n >= 0 && d->hot[n] != MDJ_NOCUE);
  }
  mdj_led(o, LED_VINYL, d->vinyl);
  mdj_led(o, LED_REV, d->rev_asked); /* (from the key on: with QUANTIZE the deck turns up to a beat later) */
  /* the AUTO LOOP button whose loop runs, for as long as pressing it again would end that loop. With SHIFT the same
   * four buttons are 1/8 to 1 beat */
  int al = loops && a->dk.al_key >= K_AUTO_LOOP_2 && a->dk.al_key <= K_AUTO_LOOP_1 && d->loop_in == d->auto_in
               ? (a->dk.al_key - K_AUTO_LOOP_2) & 3
               : -1;
  for (int i = 0; i < 4; i++)
    mdj_led(o, LED_AUTO_LOOP_2 + i, al == i);
}

/* works the LEDs out and hands them to the 1 ms reader, which writes them: it alone reads and writes /dev/keyb. Where
 * no reader runs they are written here */
MDJ_TAKES_DECK_LOCK
static void app_leds(app_t *a) {
  if (!a->ui.have_out)
    return;
  uint32_t want = 0;
  int w = 0;
  pthread_mutex_lock(&a->dk.mx);
  app_led_state(a);
  a->inp.rd.led_live = 1;
  if (!a->inp.rd_thread && a->ui.out.dirty) {
    a->ui.out.dirty = 0;
    want = a->ui.out.want;
    w = 1;
  }
  pthread_mutex_unlock(&a->dk.mx);
  /* (refused by the driver: tried again with the next state) */
  if (w && mdj_rd_led_flush(&a->ui.out, want, 0) < 0) {
    pthread_mutex_lock(&a->dk.mx);
    a->ui.out.dirty = 1;
    pthread_mutex_unlock(&a->dk.mx);
  }
}
