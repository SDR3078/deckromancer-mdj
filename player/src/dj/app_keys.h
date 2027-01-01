/* app_keys.h — which thread acts on which key, and what each key does.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what.
 *
 * act_deck_key has the keys that touch nothing but the deck. The 1 ms reader calls it at once, and the main loop for
 * those that had to wait in the mailbox. act_key is the main loop's, for every key. All of it runs under the deck
 * lock. */

/* ---------- which key is whose ---------- */
enum {
  KEY_DECK = 1,  /* it touches nothing but the deck, and a few numbers beside it under the same lock (act_deck_key) */
  KEY_TIMED = 2, /* it moves what is heard: the latency probe times it (app_key_stamp) */
  KEY_LISTS = 4, /* the browser's, and the two sources': it never touches the deck */
};

/* (a key that is not here is the main loop's: the settings, the screen, SYNC, MASTER, the keys for the key, and
 * everything that loads a track) */
static const uint8_t KEY_IS[K__N] = {
    [K_PLAY] = KEY_DECK | KEY_TIMED, /* (but see app_key_deck_only) */
    [K_CUE] = KEY_DECK | KEY_TIMED,
    [K_HOT1... K_HOT8] = KEY_DECK | KEY_TIMED,
    [K_LOOP_IN] = KEY_DECK | KEY_TIMED,
    [K_LOOP_OUT] = KEY_DECK | KEY_TIMED,
    [K_RELOOP] = KEY_DECK | KEY_TIMED,
    [K_LOOP_HALF] = KEY_DECK | KEY_TIMED,
    [K_LOOP_DOUBLE] = KEY_DECK | KEY_TIMED,
    [K_AUTOLOOP] = KEY_DECK | KEY_TIMED,
    [K_BEAT_LOOP] = KEY_DECK | KEY_TIMED,
    [K_AUTO_LOOP_2... K_AUTO_LOOP_1] = KEY_DECK | KEY_TIMED,
    [K_LOOP_ROLL] = KEY_DECK | KEY_TIMED,
    [K_CALL_PREV] = KEY_DECK | KEY_TIMED,
    [K_CALL_NEXT] = KEY_DECK | KEY_TIMED,
    [K_BEAT_JUMP_BACK] = KEY_DECK | KEY_TIMED,
    [K_BEAT_JUMP_FWD] = KEY_DECK | KEY_TIMED,
    [K_SEARCH_BACK] = KEY_DECK | KEY_TIMED,
    [K_SEARCH_FWD] = KEY_DECK | KEY_TIMED,
    [K_DIR_REVERSE] = KEY_DECK | KEY_TIMED,
    [K_SLIP] = KEY_DECK,
    [K_PITCH_BEND_DOWN] = KEY_DECK,
    [K_PITCH_BEND_UP] = KEY_DECK,
    [K_MEMORY] = KEY_DECK,
    [K_DELETE] = KEY_DECK,
    [K_BROWSE_PUSH] = KEY_LISTS,
    [K_BACK] = KEY_LISTS,
    [K_SORT] = KEY_LISTS,
    [K_USB] = KEY_LISTS,
    [K_LINK] = KEY_LISTS,
    [K_MENU] = KEY_LISTS, /* (but see app_key_browser) */
};

static int app_key_is(int key, int what) {
  return KEY_IS[key] & what;
}

/* may the 1 ms reader act on this key by itself? PLAY is the main loop's while BEAT SYNC follows a master, for the
 * start on the beat reads the output clock and the settings, and writes to the log (app_sync_start) */
MDJ_NEEDS_DECK_LOCK
static int app_key_deck_only(const app_t *a, int key) {
  const int follows = a->net.sync.sync && !a->net.sync.master;
  return app_key_is(key, KEY_DECK) && !(key == K_PLAY && follows);
}

/* the browser's and the sources' keys. (SHIFT and MENU reads rekordbox's settings, and those reach the deck) */
static int app_key_browser(int key, int shift) {
  return app_key_is(key, KEY_LISTS) && !(key == K_MENU && shift);
}

#ifndef MDJ_ACT_HOOK
/* (for tests/rdmain_test.c, which looks at each key and at the thread that acts on it. No build of the player defines
 * it) */
#define MDJ_ACT_HOOK(a, key, down, shift) ((void)0)
#endif

/* ---------- the deck's keys ---------- */
/* the cue points have changed: the main loop makes their sound ready, after its pass over the mailbox and outside the
 * lock, for that allocates (mdj_pcm_set_cues) */
MDJ_NEEDS_DECK_LOCK
static void app_cues_changed(app_t *a) {
  a->inp.rd.cues_dirty = 1;
}

/* K_AUTO_LOOP_2 .. K_AUTO_LOOP_1 (mdj_auto_loop: -n = 1/n beat) */
static const int8_t AUTO_LOOP_BEATS[8] = {2, 4, 8, 16, -8, -4, -2, 1};

/* AUTO LOOP 2/4/8/16 and, with SHIFT, 1/8, 1/4, 1/2 and 1 beat (the MDJ-900's buttons): a loop of that many beats from
 * here, its in-point on the beat with quantize on, or the loop that runs made as long as that (mdj_auto_loop_key). The
 * same button again, while its loop runs, ends it (on a CDJ only RELOOP/EXIT does) */
MDJ_NEEDS_DECK_LOCK
static void act_auto_loop(app_t *a, mdj_deck_t *d, int key) {
  if (a->dk.al_key == key && d->loop_active && d->loop_in == d->auto_in)
    mdj_loop_leave(d);
  else if (mdj_auto_loop_key(d, AUTO_LOOP_BEATS[key - K_AUTO_LOOP_2]))
    a->dk.al_key = key;
}

/* LOOP ROLL, SHIFT and RELOOP on the MDJ-900: while held a loop of the BEAT LOOP size, with SLIP on, so that the track
 * goes on where it would have been. SLIP goes off again where it was off. Only while the deck plays, and not while a
 * jump waits. It leaves the CUE point where it was, as the only loop key: no CDJ has it, so what those do with their
 * loops (mdj_loop_cues) says nothing about it (FINDINGS Addendum 107 §3e) */
MDJ_NEEDS_DECK_LOCK
static void act_loop_roll(app_t *a, mdj_deck_t *d) {
  if (a->dk.roll || !d->clk.playing || d->slip_paused || mdj_jump_asked(d))
    return;
  a->dk.roll = 1 + !d->slip;
  a->dk.roll_gen = a->dk.load_gen;
  if (!d->slip)
    mdj_slip_set(d, 1);
  int q = MDJ_LOOP_SIZES_Q[d->autoloop_i];
  const uint32_t cue = d->cue;
  mdj_auto_loop(d, q >= 4 ? q / 4 : -(4 / q));
  d->cue = cue;
}

MDJ_NEEDS_DECK_LOCK
static void act_loop_roll_ends(app_t *a, mdj_deck_t *d) {
  if (a->dk.roll && a->dk.roll_gen == a->dk.load_gen) {
    mdj_loop_exit(d);
    if (a->dk.roll == 2)
      mdj_slip_set(d, 0);
  }
  a->dk.roll = 0;
}

/* a key that touches nothing but the deck, pressed or let go. Nothing here allocates, prints, waits or reads what the
 * main loop writes without the lock (SAFETY D5): tests/reach_check.py follows each call from here. A setting that a key
 * needs is the reader's copy (app_rd_settings).
 * 1: PLAY has started a deck that stood. Where the deck follows a master it has to start on the beat then, and that is
 * the main loop's (act_key) */
MDJ_NEEDS_DECK_LOCK
static int act_deck_key(app_t *a, int key, int down, int shift) {
  MDJ_ACT_HOOK(a, key, down, shift);
  mdj_deck_t *d = a->dk.deck;
  if (!d)
    return 0;
  const int jump = BEATJUMP_BEATS[a->inp.rd.beatjump & 7] * (shift ? 4 : 1);
  switch (key) {
  /* these do something as they are let go, too */
  case K_CUE: /* (SHIFT and CUE does nothing: a thumb that rests on SHIFT must not stop the music. DECISIONS Q304) */
    if (!down)
      mdj_cue_release(d);
    else if (!shift)
      app_cue_press(a);
    return 0;
  case K_HOT1 ... K_HOT8: /* the LOGICAL cue (A-H): the physical button went through app_pad_logical */
    if (!down)
      mdj_hot_release(d, key - K_HOT1);
    else if (app_hot_press(a, key - K_HOT1, shift))
      app_cues_changed(a);
    return 0;
  /* SEARCH, two buttons of the MDJ-900: four times the speed while held. On a paused deck a step at the press, and the
   * search from 300 ms on. FINDINGS Addendum 76 §4 */
  case K_SEARCH_BACK:
  case K_SEARCH_FWD:
    mdj_search(d, down ? (key == K_SEARCH_FWD ? 1 : -1) : 0);
    return 0;
  /* PITCH BEND: 4 % while held */
  case K_PITCH_BEND_DOWN:
  case K_PITCH_BEND_UP:
    d->bend_q16 = down ? (key == K_PITCH_BEND_UP ? MDJ_BEND_Q16 : -MDJ_BEND_Q16) : 0;
    return 0;
  case K_LOOP_ROLL:
    if (down)
      act_loop_roll(a, d);
    else
      act_loop_roll_ends(a, d);
    return 0;
  }
  if (!down)
    return 0;
  switch (key) {
  case K_PLAY:
    return app_play_press(a);
  case K_LOOP_IN:
    mdj_loop_in(d);
    break;
  case K_LOOP_OUT:
    mdj_loop_out(d);
    break;
  /* looping: exit; not looping: jump to the stored loop and loop it */
  case K_RELOOP:
    app_reloop_press(a);
    break;
  case K_LOOP_HALF:
    mdj_loop_halve(d);
    break;
  case K_LOOP_DOUBLE:
    mdj_loop_double(d);
    break;
  case K_AUTOLOOP:
    if (d->loop_active)
      mdj_loop_leave(d);
    else
      mdj_auto_loop(d, 4);
    break;
  case K_AUTO_LOOP_2 ... K_AUTO_LOOP_1:
    act_auto_loop(a, d, key);
    break;
  case K_BEAT_LOOP:
    mdj_beat_loop(d);
    break;
  case K_CALL_PREV:
    app_call_press(a, -1);
    break;
  case K_CALL_NEXT:
    app_call_press(a, +1);
    break;
  case K_SLIP:
    mdj_slip_set(d, !d->slip);
    break;
  /* a switch, as Gemini's manual has it: one press backwards, the next one forwards; with SLIP on that lands where the
   * track would have been */
  case K_DIR_REVERSE:
    mdj_reverse(d, !d->rev_asked);
    break;
  /* BEAT JUMP: its size is a setting, and four times that with SHIFT */
  case K_BEAT_JUMP_BACK:
    mdj_beat_jump(d, -jump);
    break;
  case K_BEAT_JUMP_FWD:
    mdj_beat_jump(d, jump);
    break;
  /* MEMORY / SHIFT+MEMORY = DELETE */
  case K_MEMORY:
    if (shift)
      mdj_mem_delete(d);
    else
      mdj_mem_store(d);
    app_cues_changed(a);
    break;
  case K_DELETE:
    mdj_mem_delete(d);
    app_cues_changed(a);
    break;
  }
  return 0;
}

/* ---------- the main loop's ---------- */
/* the waveform's two colourings, RGB and 3-band: SHIFT+ZOOM, the MDJ-900's SHIFT+REV (WAVE), the sim's WAVE. A track
 * without 3-band data looks the same either way, so a message says what the key did: it still counts for the next
 * track. (From My Settings' BLUE it goes to RGB, which shows) */
MDJ_NEEDS_DECK_LOCK
static void app_wave_toggle(app_t *a) {
  const int was = a->cfg.set.wave_mode;
  const int bands = !was;
  a->cfg.set.wave_mode = bands;
  a->trk.wave.mode = bands;
  if (was != 2 && !a->trk.wave.have_b3)
    app_toast(a, bands ? "NO 3-BAND WAVEFORM ON THIS TRACK" : "3-BAND WAVEFORM OFF");
  app_setting_changed(a);
}

/* SHIFT and KEYLOCK on the MDJ-900: the setting for the next load, with or without a deck */
static void act_auto_cue(app_t *a) {
  a->cfg.set.auto_cue = !a->cfg.set.auto_cue;
  app_settings_touch(a);
  app_toast(a, a->cfg.set.auto_cue ? "AUTO CUE ON" : "AUTO CUE OFF");
}

MDJ_NEEDS_DECK_LOCK
static void act_master_tempo(app_t *a, mdj_deck_t *d) {
  const int on = !d->master_tempo;
  mdj_master_tempo(d, on);
  app_setting_changed(a);
  fprintf(stderr, "keylock: MASTER TEMPO %s\n",
          d->master_tempo ? "on"
          : on            ? "stays off: the stretcher could not be set up"
                          : "off");
}

MDJ_NEEDS_DECK_LOCK
static void act_tempo_range(app_t *a) {
  a->cfg.range_i = (a->cfg.range_i + 1) % 4;
  act_pitch(a, a->inp.in.pitch);
  app_setting_changed(a);
  char t[24];
  snprintf(t, sizeof t, "TEMPO RANGE \xC2\xB1%d%%", PITCH_RANGES[a->cfg.range_i]);
  app_toast(a, t);
}

/* LOOP SIZE -/+; with SHIFT it is KEY SHIFT down/up */
MDJ_NEEDS_DECK_LOCK
static void act_loop_size(app_t *a, mdj_deck_t *d, int by, int shift) {
  if (shift) {
    app_key_shift(a, by);
    return;
  }
  mdj_beat_loop_size(d, by);
  app_setting_changed(a);
}

/* any key, pressed or let go. Of those that are not the deck's alone none does anything as it is let go */
MDJ_NEEDS_DECK_LOCK
static void act_key(app_t *a, int key, int down, int shift) {
  if (app_key_is(key, KEY_DECK)) {
    /* (a synced deck starts on the beat) */
    if (act_deck_key(a, key, down, shift))
      app_sync_start(a, APP_START_KEY);
    return;
  }
  MDJ_ACT_HOOK(a, key, down, shift);
  if (!down)
    return;
  if (key == K_AUTO_CUE)
    act_auto_cue(a);
  mdj_deck_t *d = a->dk.deck;
  if (!d)
    return;
  switch (key) {
  case K_QUANTIZE:
    d->quantize = !d->quantize;
    app_setting_changed(a);
    break;
  /* (this ends a coast and VINYL's ramps too) */
  case K_VINYL:
    mdj_vinyl_set(d, !d->vinyl);
    app_setting_changed(a);
    break;
  /* SHIFT+MASTER TEMPO = KEY SYNC */
  case K_MASTER_TEMPO:
    if (shift)
      app_key_sync_toggle(a);
    else
      act_master_tempo(a, d);
    break;
  /* BEAT SYNC; SHIFT+SYNC = MASTER */
  case K_SYNC:
    if (shift)
      app_master_press(a);
    else
      app_sync_press(a);
    break;
  case K_MASTER:
    app_master_press(a);
    break;
  case K_KEY_SYNC:
    app_key_sync_toggle(a);
    break;
  case K_KEY_UP:
    app_key_shift(a, +1);
    break;
  case K_KEY_DOWN:
    app_key_shift(a, -1);
    break;
  case K_LOOP_SIZE_DOWN:
    act_loop_size(a, d, -1, shift);
    break;
  case K_LOOP_SIZE_UP:
    act_loop_size(a, d, +1, shift);
    break;
  case K_TEMPO_RANGE:
    act_tempo_range(a);
    break;
  case K_TIME_MODE:
    a->cfg.elapsed = !a->cfg.elapsed;
    app_setting_changed(a);
    break;
  /* SHIFT+ZOOM = RGB / 3-band waveform */
  case K_ZOOM:
    if (shift)
      app_wave_toggle(a);
    else {
      a->cfg.zoom_i = (a->cfg.zoom_i + 1) % MDJ_ZOOM_N;
      app_setting_changed(a);
    }
    break;
  case K_WAVE:
    app_wave_toggle(a);
    break;
  }
}
