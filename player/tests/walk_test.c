/* walk_test — TRACK SEARCH and CONTINUE pass over the tracks that cannot be played (release A64, DECISIONS Q305;
 * FINDINGS Addendum 105 §8g), the device's way: the player whole, its loader thread, the main loop's pass as main makes
 * it, the other player's file service on loopback. All of that is tests/loadoff_test.c's, taken in here without its
 * main. What the DJ sees of it on the screen, list by list, is tests/deck_check.py's (bad_tracks).
 *   [1] ten bad ones in a row: one is looked at with the key and one in each pass of the main loop, no more, and no key
 *       acts meanwhile; the old track plays on until the next good one loads, which plays then, and the screen says how
 *       many were skipped
 *   [2] a broken MP3, known only once it loads, and bad ones after it: LOADING and the lights stay all through it, the
 *       keys wait and act on the track that is found, in their order, and so does a tap of SHIFT
 *   [3] another track picked in the browser meanwhile: that one loads, and the walk is over, between two steps and in
 *       the middle of one of its loads
 *   [4] the stick pulled between two steps: the walk is over, the keys are free, nothing more is looked at
 *   [5] the other player's stick: a bad WAV's rate read off the main loop, the old track playing meanwhile; the player
 *       gone as the walk opens a file of it, or between two steps: it is over at once, and the screen says why
 *   [6] a stick that reads nothing any more, or opens nothing: three tracks are passed over, at the fourth it is over;
 *       no memory for a track: over at once
 *   [7] the track's end comes while TRACK SEARCH back is on its way: the walk goes on, and CONTINUE does not turn it
 *       round
 *   [8] the MASTER's next tracks are bad: the other player is MASTER meanwhile, and the track that is found starts on
 *       its beat (DECISIONS Q298)
 * and of its review (FINDINGS Addendum 105 §11):
 *   [9] TRACK SEARCH to a WAV of the other player's: the buttons work on the old track while the WAV's sample rate is
 *       read, and what they did to the music holds for the next track: PAUSE and it stands, PLAY and it plays. A track
 *       that came to its end meanwhile has not been stopped, nor one that did so before, while CONTINUE looks for the
 *       next; but one that the DJ stopped, or moved to its end
 *   [10] a pick from the other player's list between two steps of a walk along the own stick's: the walk is over at
 *        once, and where the pick cannot be played the
 *       keys and the jog are free again
 *   [11] the deck's screen comes up with TRACK SEARCH's key and not again: a browser opened during the walk stays open.
 *        And between two loads of a walk the 1 ms reader acts on no
 *       key
 *   [12] a pick while another load is under way, and a walk with it: the pick is what comes; one with a very long path
 *        is found
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1; 2 for a usage
 * error.
 * usage: walk_test STICK WORK_DIR (STICK: tests/synth_stick.py --long 120; the test writes files into it. WORK_DIR: the
 * player's log, loadoff.log) */
#define LOADOFF_NO_MAIN 1
#include "loadoff_test.c"

/* the own stick's twelve tracks, in the order of their titles; kind k of a bad one */
enum { BAD_AAC, BAD_WAV, BAD_MP3 };

static const char *const BAD_PATH[3] = {"/Contents/SYNTH/walk_aac.m4a", "/Contents/SYNTH/walk_bad.wav",
                                        "/Contents/SYNTH/walk_bad.mp3"};
static const char GOOD_WAV[] = "/Contents/SYNTH/walk_good.wav";

static void bad_files(const char *stick) {
  static const uint8_t wav[64] = {'R', 'I', 'F', 'F', 56, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 2};
  static uint8_t mp3[100000];
  /* (no frame in it) */
  for (size_t i = 0; i < sizeof mp3; i++)
    mp3[i] = (uint8_t)(1 + i % 199);
  if (lt_put(stick, "walk_bad.wav", wav, sizeof wav) || lt_put(stick, "walk_bad.mp3", mp3, sizeof mp3)) {
    printf("the bad files: not written\n");
    exit(2);
  }
  char good[700];
  snprintf(good, sizeof good, "%s%s", stick, GOOD_WAV);
  if (lt_wav(good, 44100, 44100 * 20, 0)) {
    printf("the good WAV: not written\n");
    exit(2);
  }
}

/* a track on the deck, playing, in the list of all tracks */
static void on_deck(app_t *a, uint32_t id) {
  lt_push_load(a, id);
  lt_passes_until(a, lt_idle, 60000000);
  a->ui.screen = SCREEN_DECK;
  lt_play(a, 1);
  a->ui.toast_until_ms = a->trk.meta.toast_until_ms = 0;
  for (int i = 0; i < 5; i++)
    lt_pass(a);
  lt_mark();
}

/* a button pressed: TRACK SEARCH, or another */
static void search(app_t *a, int key) {
  const int64_t t = mdj_now_us();
  lt_key(a, key, 1, t);
  lt_key(a, key, 0, t + 1000);
}

static int may_act(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  const int free_ = mdj_rd_may_act(&a->inp.rd);
  pthread_mutex_unlock(&a->dk.mx);
  return free_;
}

/* the message on the screen as it is drawn now */
static int says(app_t *a, const char *words) {
  int y0, y1;
  return !strcmp(a->ui.toast, words) && lt_msg(a, &y0, &y1) > 100;
}

static void part1(app_t *a, const char *stick) {
  printf("[1] ten bad ones in a row, one a pass\n");
  lt_relib(a, stick);
  for (uint32_t id = 2; id <= 11; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[BAD_WAV]);
  on_deck(a, 1);
  snprintf(lt_watch, sizeof lt_watch, "walk_bad");
  MDJ_STORE(lt_nwatch, 0);
  __atomic_store_n(&lt_watch_on, 1, __ATOMIC_RELEASE);
  search(a, K_TRACK_SEARCH_FWD);
  int passes = 0, with_key = 0, most = 0, played = 0, acted = 0;
  int64_t longest = 0;
  while (!passes || a->load.walk.dir) {
    const int seen = MDJ_LOAD(lt_nwatch);
    const int64_t t = mdj_now_us();
    lt_pass(a);
    passes++;
    if (mdj_now_us() - t > longest)
      longest = mdj_now_us() - t;
    const int now = MDJ_LOAD(lt_nwatch) - seen;
    if (passes == 1)
      with_key = now;
    else if (now > most)
      most = now;
    if (a->load.walk.dir) {
      played += lt_playing(a) && a->trk.cur_track_id == 1;
      acted += may_act(a);
    }
  }
  const int looked = MDJ_LOAD(lt_nwatch);
  lt_passes_until(a, lt_idle, 60000000);
  __atomic_store_n(&lt_watch_on, 0, __ATOMIC_RELEASE);
  CHECK(
      looked == 10 && with_key == 2 && most == 1 && longest < 1000000,
      "%d files looked at in %d passes of the main loop: two in the key's own, then %d in one at the most; the longest pass %lld ms",
      looked, passes, most, (long long)(longest / 1000));
  CHECK(played == passes - 1 && !acted,
        "the old track played on all through them (%d of %d passes), and the reader acted on no key (%d)", played,
        passes - 1, acted);
  CHECK(a->trk.cur_track_id == 12 && lt_playing(a) && says(a, "10 TRACKS SKIPPED: CANNOT BE PLAYED") && may_act(a),
        "track %u then plays, the screen says \"%s\", and the reader is free", a->trk.cur_track_id, a->ui.toast);
}

static void part2(app_t *a, const char *stick) {
  printf("[2] a broken MP3 first, then an AAC and a damaged WAV\n");
  lt_relib(a, stick);
  for (uint32_t id = 2; id <= 4; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[id == 2 ? BAD_MP3 : id == 3 ? BAD_AAC : BAD_WAV]);
  on_deck(a, 1);
  const uint32_t before = lt_lights(a);
  const int n = lt_nact;
  search(a, K_TRACK_SEARCH_FWD);
  const int64_t t = mdj_now_us();
  lt_key(a, K_PLAY, 1, t + 2000);
  lt_key(a, K_PLAY, 0, t + 3000);
  lt_key(a, K_HOT1, 1, t + 4000);
  lt_key(a, K_HOT1, 0, t + 5000);
  lt_pass(a);
  lt_shift_tap(a, mdj_now_us() - 150000);
  int between = 0, loading = 0, lit = 0, passes = 0;
  while (!lt_idle(a) && passes < 20000) {
    if (!a->trk.have_track) { /* (nothing on the deck: as the screen and the board have it now) */
      app_draw(a, &a->ui.fb);
      mdj_fb_flip(&a->ui.fb);
      between++;
      loading += lt_pix(a, mdj_rgb565(255, 200, 60)) > 50;
      lit += lt_lights(a) == before;
    }
    lt_pass(a);
    passes++;
  }
  for (int i = 0; i < 5; i++)
    lt_pass(a);
  CHECK(between > 3 && loading == between && lit == between,
        "nothing on the deck for %d passes: LOADING on the screen in %d of them, the lights as they were in %d",
        between, loading, lit);
  int early = 0, play = -1, hot = -1;
  for (int i = n; i < lt_nact; i++) {
    early += !lt_acts[i].deck || lt_acts[i].loading;
    if (lt_acts[i].key == K_PLAY && lt_acts[i].down)
      play = i;
    if (lt_acts[i].key == K_HOT1 && lt_acts[i].down)
      hot = i;
  }
  mdj_deck_t *d = a->dk.deck;
  CHECK(a->trk.cur_track_id == 5 && d && !early && play >= 0 && hot > play && d->hot[0] != MDJ_NOCUE,
        "PLAY and HOT CUE 1, pressed right after TRACK SEARCH, wait and act on track %u in their order (%d too early)",
        a->trk.cur_track_id, early);
  CHECK(a->dk.hot_bank == 1 && says(a, "3 TRACKS SKIPPED: CANNOT BE PLAYED"),
        "SHIFT tapped while the first one failed: E to H on the track that is found (bank %d)", a->dk.hot_bank);
}

static void part3(app_t *a, const char *stick) {
  printf("[3] another track picked meanwhile\n");
  lt_relib(a, stick);
  for (uint32_t id = 2; id <= 10; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[BAD_WAV]);
  on_deck(a, 1);
  search(a, K_TRACK_SEARCH_FWD);
  for (int i = 0; i < 3; i++)
    lt_pass(a);
  const int walking = a->load.walk.dir;
  lt_push_load(a, 11);
  const int over = !a->load.walk.dir;
  lt_passes_until(a, lt_idle, 60000000);
  for (int i = 0; i < 20; i++)
    lt_pass(a);
  CHECK(walking && over && a->trk.cur_track_id == 11 && !strstr(a->ui.toast, "SKIPPED") && lt_nloaded(lt_log()) == 1,
        "after three of them BROWSE's push on track 11: it loads, alone, and nothing is said of skipping (track %u)",
        a->trk.cur_track_id);
  lt_relib(a, stick);
  lt_row(&a->nav.lib, 11, BAD_PATH[BAD_MP3]);
  on_deck(a, 10);
  MDJ_STORE(lt_bps, 1000000);
  search(a, K_TRACK_SEARCH_FWD);
  int n = 0;
  /* (its load after the bad one: the long track, slowly) */
  while (!(a->load.loading && a->ldr.ld.id == 12) && n++ < 5000)
    lt_pass(a);
  const int its_own = a->load.loading && a->ldr.ld.walk.passed == 1;
  lt_push_load(a, 3);
  MDJ_STORE(lt_bps, 0);
  lt_passes_until(a, lt_idle, 60000000);
  for (int i = 0; i < 20; i++)
    lt_pass(a);
  CHECK(its_own && a->trk.cur_track_id == 3 && !strstr(a->ui.toast, "SKIPPED") && lt_nloaded(lt_log()) == 1,
        "and while the walk's own next track loads: that load stops, track %u is there, and the walk is over",
        a->trk.cur_track_id);
}

static void part4(app_t *a, const char *stick) {
  printf("[4] the stick pulled between two steps\n");
  lt_relib(a, stick);
  for (uint32_t id = 2; id <= 11; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[BAD_WAV]);
  on_deck(a, 1);
  snprintf(lt_watch, sizeof lt_watch, "walk_bad");
  search(a, K_TRACK_SEARCH_FWD);
  for (int i = 0; i < 3; i++)
    lt_pass(a);
  const int walking = a->load.walk.dir;
  a->simu.sim = 1; /* (the sim's way: nothing unmounted) */
  app_stick_gone(a);
  a->simu.sim = 0;
  MDJ_STORE(lt_nwatch, 0);
  __atomic_store_n(&lt_watch_on, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < 20; i++)
    lt_pass(a);
  __atomic_store_n(&lt_watch_on, 0, __ATOMIC_RELEASE);
  const int free_ = may_act(a);
  CHECK(walking && !a->load.walk.dir && free_ && !MDJ_LOAD(lt_nwatch) && a->trk.have_track &&
            !strcmp(a->ui.toast, "USB REMOVED"),
        "the walk is over, the reader free, no file looked at any more (%d), and the screen says \"%s\"",
        MDJ_LOAD(lt_nwatch), a->ui.toast);
  lt_relib(a, stick);
}

static void part5(app_t *a, const char *stick) {
  printf("[5] the other player's stick\n");
  lt_relib(a, stick);
  a->lnk.peer_ip = LO;
  app_src(a, 1);
  const int got = lt_passes_until(a, lt_rlib, 20000000);
  mdj_lib_t *L = &a->lnk.rlib;
  lt_row(L, 2, BAD_PATH[BAD_WAV]);
  lt_row(L, 3, BAD_PATH[BAD_AAC]);
  lt_row(L, 4, BAD_PATH[BAD_WAV]);
  on_deck(a, 1);
  MDJ_STORE(lt_bps, 100000);
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  int reading = 0, plays = 0;
  while (!a->load.loading && !lt_idle(a) && reading < 20000) {
    reading++;
    plays += lt_playing(a) && a->trk.cur_track_id == 1;
    lt_pass(a);
  }
  MDJ_STORE(lt_bps, 0);
  lt_passes_until(a, lt_idle, 60000000);
  CHECK(
      got && reading > 2 && plays == reading && a->trk.track_remote && a->trk.cur_track_id == 5 && lt_playing(a) &&
          says(a, "3 TRACKS SKIPPED: CANNOT BE PLAYED"),
      "two bad WAVs and an AAC there: their headers read off the main loop, the old track plays on meanwhile (%d of %d passes), then track %u",
      plays, reading, a->trk.cur_track_id);
  /* gone in the middle: its file service closes as the walk opens the MP3 after two bad ones */
  on_deck(a, 1);
  snprintf(lt_kill_sfx, sizeof lt_kill_sfx, "05.mp3");
  MDJ_STORE(lt_kill_bad, 0);
  MDJ_STORE(lt_killed, 0);
  MDJ_STORE(lt_kill_after, 0);
  __atomic_store_n(&lt_kill_n, 1, __ATOMIC_RELEASE);
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  lt_passes_until(a, lt_idle, 60000000);
  const int gone = __atomic_load_n(&lt_killed, __ATOMIC_ACQUIRE), told = says(a, "LINK: READ FAILED, NOT LOADED");
  for (int i = 0; i < 20; i++)
    lt_pass(a);
  CHECK(
      gone && told && lt_idle(a) && may_act(a) && !strstr(lt_log(), "SYNTH TRACK 06"),
      "the player gone as the walk opens track 5: it is over, the reader free, the next one is not tried, and the screen says \"%s\"",
      a->ui.toast);
  __atomic_store_n(&lt_kill_n, 0, __ATOMIC_RELEASE);
  if (lt_serve(lt_srvp, stick)) {
    printf("the file service: not back\n");
    exit(2);
  }
  /* ... and lost between two steps */
  on_deck(a, 1);
  for (uint32_t id = 2; id <= 6; id++)
    lt_row(L, id, BAD_PATH[BAD_AAC]);
  search(a, K_TRACK_SEARCH_FWD);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  const int walking = a->load.walk.dir;
  a->lnk.link_lost = 1;
  /* (its step, and then the keys that waited) */
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  const int over = lt_idle(a) && may_act(a);
  a->lnk.link_lost = 0;
  CHECK(walking && over && says(a, "LINK LOST: NOT LOADED") && a->trk.cur_track_id == 1 && lt_playing(a),
        "LINK LOST between two steps: over as well (%d %d), track %u plays on (%d), and the screen says \"%s\"",
        walking, over, a->trk.cur_track_id, lt_playing(a), a->ui.toast);
  app_src(a, 0);
}

static void part6(app_t *a, const char *stick) {
  printf("[6] a stick that reads nothing any more, or opens nothing; and no memory\n");
  lt_relib(a, stick);
  on_deck(a, 1);
  MDJ_STORE(lt_read_bytes, 0);
  MDJ_STORE(lt_fail_after, 1);
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  lt_passes_until(a, lt_idle, 60000000);
  const int tries = lt_cnt(lt_log(), "(a read of it failed)");
  CHECK(tries == 4 && lt_idle(a) && may_act(a) && says(a, "USB: THE TRACKS CANNOT BE READ"),
        "%d tracks tried, and the screen says \"%s\"", tries, a->ui.toast);
  MDJ_STORE(lt_fail_after, 0);
  on_deck(a, 1);
  MDJ_STORE(lt_open_bad, 1);
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  lt_passes_until(a, lt_idle, 60000000);
  MDJ_STORE(lt_open_bad, 0);
  const int opens = lt_cnt(lt_log(), "(a read of it failed)");
  CHECK(opens == 4 && lt_idle(a) && may_act(a) && says(a, "USB: THE TRACKS CANNOT BE READ"),
        "the same where none of them opens (%d tried)", opens);
  on_deck(a, 1);
  MDJ_STORE(lt_no_mem, 1);
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  lt_passes_until(a, lt_idle, 60000000);
  MDJ_STORE(lt_no_mem, 0);
  const int loads = lt_cnt(lt_log(), "load: cannot open");
  CHECK(loads == 1 && lt_idle(a) && may_act(a) && says(a, "CANNOT LOAD THIS TRACK"),
        "no memory for the next track: %d tried, for the one after it would fare no better, and the screen says \"%s\"",
        loads, a->ui.toast);
}

static void part7(app_t *a, const char *stick) {
  printf("[7] the track ends while TRACK SEARCH back is on its way\n");
  lt_relib(a, stick);
  for (uint32_t id = 3; id <= 7; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[BAD_AAC]);
  on_deck(a, 8);
  a->cfg.set.play_mode = 0;
  search(a, K_TRACK_SEARCH_BACK);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  const int walking = a->load.walk.dir;
  pthread_mutex_lock(&a->dk.mx);
  a->dk.deck->clk.playing = 0;
  a->dk.deck->clk.ended = 1;
  pthread_mutex_unlock(&a->dk.mx);
  lt_passes_until(a, lt_idle, 60000000);
  CHECK(walking == -1 && a->trk.cur_track_id == 2 && says(a, "5 TRACKS SKIPPED: CANNOT BE PLAYED"),
        "back over five to track %u, not on to track 9", a->trk.cur_track_id);
  /* ... and with nothing before it that plays, the end is seen to then */
  lt_row(&a->nav.lib, 1, BAD_PATH[BAD_AAC]);
  lt_row(&a->nav.lib, 2, BAD_PATH[BAD_AAC]);
  on_deck(a, 8);
  search(a, K_TRACK_SEARCH_BACK);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  pthread_mutex_lock(&a->dk.mx);
  a->dk.deck->clk.ended = 1;
  pthread_mutex_unlock(&a->dk.mx);
  for (int i = 0; i < 50 && a->trk.cur_track_id != 9; i++)
    lt_pass(a);
  lt_passes_until(a, lt_idle, 60000000);
  CHECK(a->trk.cur_track_id == 9, "with none before it: CONTINUE goes on from the end that came meanwhile (track %u)",
        a->trk.cur_track_id);
}

static void part8(app_t *a, const char *stick) {
  printf("[8] the MASTER's next tracks are bad\n");
  lt_relib(a, stick);
  lt_row(&a->nav.lib, 10, BAD_PATH[BAD_MP3]);
  lt_row(&a->nav.lib, 11, BAD_PATH[BAD_AAC]);
  lt_decodes = 1; /* (as in lt_sync: a deck that starts on the beat waits until its first sound is decoded) */
  on_deck(a, 9);
  a->cfg.set.play_mode = 0;
  a->au.au_lat_frames = 1152; /* (no sound card here: four periods and a half, as on the unit) */
  a->dk.fader_q16 = 65536 + 655;
  memset(&lt_o, 0, sizeof lt_o);
  lt_o.mh = 0xff;
  lt_o.origin_us = mdj_now_us() + 20000;
  lt_both(a, 1500000);
  lt_change(a, LT_ENDS, 1, 1, 0.25);
  CHECK(a->trk.cur_track_id == 12 && !strcmp(a->ui.toast, "2 TRACKS SKIPPED: CANNOT BE PLAYED"),
        "that was track %u, after \"%s\"", a->trk.cur_track_id, a->ui.toast);
  pthread_mutex_lock(&a->dk.mx);
  app_sync_press(a); /* (SYNC off: from here on a track starts at once, not on the other player's beat) */
  pthread_mutex_unlock(&a->dk.mx);
  lt_decodes = 0;
}

/* the other player's stick as the source, its library here */
static mdj_lib_t *link_source(app_t *a) {
  a->lnk.peer_ip = LO;
  app_src(a, 1);
  if (!lt_passes_until(a, lt_rlib, 20000000)) {
    printf("the other player's library: not there\n");
    exit(2);
  }
  return &a->lnk.rlib;
}

/* the next file that is opened with a name ending so stays there, as with a slow player at the other end, until it is
 * let go. What comes meanwhile comes in the middle of its read, however slow this machine is */
static void hold_open(const char *ending) {
  lt_watch[0] = 0;
  snprintf(lt_hold_at, sizeof lt_hold_at, "%s", ending);
  MDJ_STORE(lt_hold_go, 0);
  __atomic_store_n(&lt_held_open, 0, __ATOMIC_RELEASE);
}

static int is_held(app_t *a) {
  return a->load.ld_chk && __atomic_load_n(&lt_held_open, __ATOMIC_ACQUIRE);
}

static void let_go(app_t *a) {
  __atomic_store_n(&lt_hold_go, 1, __ATOMIC_RELEASE);
  lt_passes_until(a, lt_idle, 60000000);
  lt_hold_at[0] = 0;
  for (int i = 0; i < 5; i++)
    lt_pass(a);
}

/* what happens on the old track while the next one's sample rate is read */
enum { NOTHING, PLAY_KEY, ITS_END, MOVED_AND_PAUSED };

static void meanwhile(app_t *a, int what) {
  if (what == PLAY_KEY)
    search(a, K_PLAY);
  if (what < ITS_END)
    return;
  pthread_mutex_lock(&a->dk.mx); /* (nothing renders here: the clock as the render leaves it at the end) */
  mdj_clock_t *c = &a->dk.deck->clk;
  c->playing = 0;
  c->ended = 1;
  c->pos = (int64_t)(c->src_frames - 2) << 32;
  if (what == MOVED_AND_PAUSED)
    mdj_deck_seek(a->dk.deck, 100000);
  pthread_mutex_unlock(&a->dk.mx);
}

/* the good WAV is on the deck: 1 it plays, 0 it stands. -1: another track is */
static int the_wav(app_t *a) {
  const char *path = a->dec.mp3_path, name[] = "walk_good.wav";
  if (!a->trk.track_remote || strlen(path) < strlen(name) || strcmp(path + strlen(path) - strlen(name), name))
    return -1;
  return lt_playing(a);
}

/* track 1 of the other player's on the deck, playing or not; TRACK SEARCH to the WAV after it; that happens in the
 * middle of the read. 1: the WAV plays then, 0: it stands, -1: it is not there, or the read was not off the main
 * loop */
static int wav_plays(app_t *a, int playing, int what) {
  on_deck(a, 1);
  lt_play(a, playing);
  hold_open(".wav");
  search(a, K_TRACK_SEARCH_FWD);
  int reading = lt_passes_until(a, is_held, 20000000);
  meanwhile(a, what);
  for (int i = 0; i < 3; i++)
    lt_pass(a);
  reading &= is_held(a);
  let_go(a);
  return reading ? the_wav(a) : -1;
}

/* the same where track 1 has come to its end before TRACK SEARCH is pressed: by itself, or the DJ had stopped it. With
 * play mode CONTINUE the WAV's rate is read for that already; not with SINGLE (1) */
static int wav_after_the_end(app_t *a, int play_mode, int stopped) {
  on_deck(a, 1);
  a->cfg.set.play_mode = play_mode;
  hold_open(".wav");
  meanwhile(a, ITS_END);
  pthread_mutex_lock(&a->dk.mx);
  a->dk.deck->end_stopped = stopped;
  pthread_mutex_unlock(&a->dk.mx);
  for (int i = 0; i < 3; i++)
    lt_pass(a);
  const int asked = a->load.ld_chk;
  search(a, K_TRACK_SEARCH_FWD);
  const int reading = lt_passes_until(a, is_held, 20000000);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  let_go(a);
  a->cfg.set.play_mode = 0;
  return reading && asked == (!play_mode && !stopped) ? the_wav(a) : -1;
}

/* ... and where a paused deck was taken to its end by BEAT JUMP */
static int wav_after_a_jump(app_t *a) {
  on_deck(a, 1);
  lt_play(a, 0);
  pthread_mutex_lock(&a->dk.mx);
  mdj_beat_jump(a->dk.deck, 64);
  const int at_end = mdj_pos(a->dk.deck) + 2 >= a->dk.deck->clk.src_frames;
  pthread_mutex_unlock(&a->dk.mx);
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  lt_passes_until(a, lt_idle, 60000000);
  for (int i = 0; i < 5; i++)
    lt_pass(a);
  return at_end ? the_wav(a) : -1;
}

static void part9(app_t *a, const char *stick) {
  printf("[9] TRACK SEARCH to a WAV of the other player's: the buttons while its sample rate is read\n");
  lt_relib(a, stick);
  mdj_lib_t *L = link_source(a);
  lt_row(L, 2, GOOD_WAV);
  const int goes_on = wav_plays(a, 1, NOTHING), paused = wav_plays(a, 1, PLAY_KEY);
  CHECK(goes_on == 1 && paused == 0,
        "a playing track: the WAV plays (%d); PAUSE pressed during the read: it stands (%d)", goes_on, paused);
  const int stands = wav_plays(a, 0, NOTHING), started = wav_plays(a, 0, PLAY_KEY);
  CHECK(stands == 0 && started == 1, "a paused one: it stands (%d); PLAY pressed during the read: it plays (%d)",
        stands, started);
  const int ended = wav_plays(a, 1, ITS_END), moved = wav_plays(a, 1, MOVED_AND_PAUSED);
  CHECK(
      ended == 1 && moved == 0,
      "the old track plays to its end during the read: the WAV plays (%d); taken back from its end and paused: it stands (%d)",
      ended, moved);
  const int looked_for = wav_after_the_end(a, 0, 0), was_stopped = wav_after_the_end(a, 0, 1),
            single = wav_after_the_end(a, 1, 0), jumped = wav_after_a_jump(a);
  CHECK(
      looked_for == 1 && was_stopped == 0 && single == 0 && jumped == 0,
      "TRACK SEARCH after the old track's end, while CONTINUE reads the WAV's rate: the WAV plays (%d); where the DJ had stopped the deck by then, with SINGLE, or where BEAT JUMP took a paused deck to its end: it stands (%d %d %d)",
      looked_for, was_stopped, single, jumped);
  lt_row(L, 2, BAD_PATH[BAD_WAV]);
  lt_row(L, 3, GOOD_WAV);
  const int bad_first = wav_plays(a, 1, PLAY_KEY);
  CHECK(bad_first == 0 && says(a, "1 TRACK SKIPPED: CANNOT BE PLAYED"),
        "PAUSE while a damaged WAV's header is read: the good one after it stands (%d)", bad_first);
  lt_row(L, 10, GOOD_WAV);
  on_deck(a, 9);
  hold_open(".wav");
  search(a, K_TRACK_SEARCH_FWD);
  int reading = lt_passes_until(a, is_held, 20000000);
  search(a, K_TRACK_SEARCH_BACK);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  search(a, K_PLAY);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  reading &= is_held(a);
  let_go(a);
  CHECK(reading && a->trk.cur_track_id == 8 && !lt_playing(a),
        "TRACK SEARCH back during the read, to an MP3, and PAUSE after it: that one stands too (track %u, playing %d)",
        a->trk.cur_track_id, lt_playing(a));
  app_src(a, 0);
}

static void part10(app_t *a, const char *stick) {
  printf("[10] a pick from the other player's list while a walk goes along the own stick's\n");
  for (int good = 0; good < 2; good++) {
    lt_relib(a, stick);
    lt_row(link_source(a), 7, good ? GOOD_WAV : BAD_PATH[BAD_WAV]);
    app_src(a, 0);
    for (uint32_t id = 2; id <= 11; id++)
      lt_row(&a->nav.lib, id, BAD_PATH[BAD_WAV]);
    on_deck(a, 1);
    search(a, K_TRACK_SEARCH_FWD);
    for (int i = 0; i < 2; i++)
      lt_pass(a);
    const int walking = a->load.walk.dir;
    app_src(a, 1);
    lt_push_load(a, 7);
    const int reading = a->load.ld_chk, over = !a->load.walk.dir;
    lt_passes_until(a, lt_idle, 60000000);
    for (int i = 0; i < 5; i++)
      lt_pass(a);
    lt_jog_sum = 0;
    MDJ_STORE(lt_jog_on, 1);
    mdj_input_t in;
    mdj_input_idle(&in);
    in.jog = 20;
    for (int i = 0; i < 50; i++) {
      pthread_mutex_lock(&a->dk.mx);
      app_rd_step(a, &in, mdj_now_us(), 1000);
      pthread_mutex_unlock(&a->dk.mx);
    }
    MDJ_STORE(lt_jog_on, 0);
    CHECK(
        walking && reading && over && may_act(a) && lt_jog_sum > 900 && a->trk.cur_track_id == (good ? 7u : 1u) &&
            a->trk.track_remote == good && !strstr(a->ui.toast, "SKIPPED"),
        "a %s WAV of its: the walk is over as its sample rate is read (%d %d %d), track %u is on the deck, the keys are free, and the jog moves it (%d counts of 1000)",
        good ? "good" : "damaged", walking, reading, over, a->trk.cur_track_id, lt_jog_sum);
  }
  app_src(a, 0);
}

static void part11(app_t *a, const char *stick) {
  printf("[11] the browser, the deck's screen and the 1 ms reader\n");
  lt_relib(a, stick);
  for (uint32_t id = 2; id <= 9; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[id == 2 ? BAD_WAV : BAD_MP3]);
  on_deck(a, 1);
  a->ui.screen = SCREEN_BROWSE;
  MDJ_STORE(lt_bps, 2000000); /* (64 KB of a broken MP3 in 33 ms, about as a stick reads them) */
  search(a, K_TRACK_SEARCH_FWD);
  lt_pass(a);
  const int up = a->ui.screen == SCREEN_DECK;
  lt_turn(a, 1);
  lt_pass(a);
  int passes = 0, open = 0;
  while (!lt_idle(a) && passes < 20000) {
    passes++;
    open += a->ui.screen == SCREEN_BROWSE;
    lt_pass(a);
  }
  MDJ_STORE(lt_bps, 0);
  CHECK(
      up && passes > 5 && open == passes && a->ui.screen == SCREEN_BROWSE && a->trk.cur_track_id == 10,
      "TRACK SEARCH pressed in the browser brings the deck's screen up (%d), though the next track is bad; BROWSE turned then: the browser is open in all %d passes until track %u is there (%d)",
      up, passes, a->trk.cur_track_id, open);
  /* CONTINUE: there no key of its own waits, and keeps the reader from acting before it */
  on_deck(a, 1);
  a->cfg.set.play_mode = 0;
  pthread_mutex_lock(&a->dk.mx);
  a->dk.deck->clk.playing = 0;
  a->dk.deck->clk.ended = 1;
  pthread_mutex_unlock(&a->dk.mx);
  MDJ_STORE(lt_bps, 2000000);
  int may = 0;
  passes = lt_loose = 0;
  lt_pass(a);
  while (!lt_idle(a) && passes < 20000) {
    passes++;
    may += may_act(a);
    lt_pass(a);
  }
  MDJ_STORE(lt_bps, 0);
  CHECK(
      passes > 5 && !may && !lt_loose && may_act(a) && a->trk.cur_track_id == 10,
      "CONTINUE over the same ones: the reader may act on a key after none of the %d passes (%d), nor in the middle of one (%d), and once track %u is there it may",
      passes, may, lt_loose, a->trk.cur_track_id);
}

/* a row whose path is as long as the export's own rows can hold, and longer: the rest of it beside the rows
 * (mdj_library.h) */
static void long_row(mdj_lib_t *L, uint32_t id, const char *path) {
  mdj_track_t *t = (mdj_track_t *)lt_track(L, id);
  const size_t in_row = sizeof t->path - 1;
  snprintf(t->path, sizeof t->path, "%.*s", (int)in_row, path);
  L->rest = calloc(4, sizeof *L->rest);
  L->nrest = L->cap_rest = 4;
  snprintf(L->rest[0].text, 4 * sizeof *L->rest, "%s", path + in_row);
  t->rest = 1;
}

static void part12(app_t *a, const char *stick) {
  printf("[12] a pick while another load is under way\n");
  lt_relib(a, stick);
  lt_row(link_source(a), 7, GOOD_WAV);
  app_src(a, 0);
  for (uint32_t id = 2; id <= 8; id++)
    lt_row(&a->nav.lib, id, BAD_PATH[BAD_WAV]);
  on_deck(a, 1);
  app_src(a, 1);
  hold_open("k_good.wav");
  lt_push_load(a, 7);
  const int reading = lt_passes_until(a, is_held, 20000000);
  search(a, K_TRACK_SEARCH_FWD);
  for (int i = 0; i < 2; i++)
    lt_pass(a);
  const int both = reading && is_held(a) && a->load.walk.dir;
  app_src(a, 0);
  lt_push_load(a, 12);
  const int over = !a->load.walk.dir && a->load.ld_have_next;
  let_go(a);
  CHECK(
      both && over && a->trk.cur_track_id == 12 && lt_nloaded(lt_log()) == 1,
      "a WAV's sample rate is read, and TRACK SEARCH passes over bad tracks: BROWSE's push ends the walk (%d %d), and its track %u is the only one that loads",
      both, over, a->trk.cur_track_id);
  char dir[700], path[400], name[181];
  memset(name, 'n', sizeof name - 1);
  name[sizeof name - 1] = 0;
  snprintf(path, sizeof path, "/Contents/SYNTH/%s/walk_good.wav", name);
  snprintf(dir, sizeof dir, "%s/Contents/SYNTH/%s", stick, name);
  char file[1200];
  snprintf(file, sizeof file, "%s/walk_good.wav", dir);
  const int made = !mkdir(dir, 0755) && !lt_wav(file, 44100, 44100, 0);
  lt_relib(a, stick);
  long_row(&a->nav.lib, 3, path);
  on_deck(a, 1);
  MDJ_STORE(lt_bps, 1000000);
  lt_push_load(a, 12);
  const int loading = a->load.loading;
  lt_push_load(a, 3);
  MDJ_STORE(lt_bps, 0);
  lt_passes_until(a, lt_idle, 60000000);
  CHECK(made && loading && a->trk.cur_track_id == 3 && a->trk.have_track,
        "a track with a path of %d characters, picked while another loads: it is the one that comes (track %u; \"%s\")",
        (int)strlen(path), a->trk.cur_track_id, a->ui.toast);
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: walk_test STICK WORK_DIR\n");
    return 2;
  }
  const char *stick = argv[1];
  mdj_link_t srv;
  app_t *a = lt_setup(stick, argv[2], &srv);
  if (!a)
    return 2;
  bad_files(stick);
  part1(a, stick);
  part2(a, stick);
  part3(a, stick);
  part4(a, stick);
  part5(a, stick);
  part6(a, stick);
  part7(a, stick);
  part8(a, stick);
  part9(a, stick);
  part10(a, stick);
  part11(a, stick);
  part12(a, stick);
  MDJ_STORE(lt_stop, 1);
  pthread_join(lt_th, 0);
  a->trk.cue_write = 0;
  app_unload(a);
  mdj_link_close(&srv);
  mdj_link_close(&a->net.link);
  if (a->lnk.ljob.thread)
    pthread_join(a->lnk.ljob.th, 0);
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a->ui.fb.map);
  free(a->ui.fb.ram);
  free(a);
  return verdict();
}
