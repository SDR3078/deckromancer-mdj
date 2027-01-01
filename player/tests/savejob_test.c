/* savejob_test — what goes to the stick is written by a job (dj/app_save.h), and nothing else of the player waits for
 * it. The player's own functions on one unit that is stood in for (tests/one_unit.h). An fsync takes a third of a
 * second on its stick, or a whole one, and a save has ten of them. So whatever can happen meanwhile is made to happen
 * at each of these ten steps: another cue, another track, the same track again, a pull, another stick, the unit's end
 * ...
 *
 * What is asked each time: the main loop makes its passes all through it and touches the stick nowhere; nobody mounts
 * or unmounts anything under the job; the stick is read-only behind it; and each track's two files are the ones that a
 * save without any trouble has made (kept from the first case), or, where the stick was pulled, each one the old or the
 * new.
 *
 *   savejob_test WORK
 *       in player/; WORK: a folder of its own, where it goes on, and makes its sticks (tests/synth_stick.py)
 *   savejob_test WORK lives N [SEED]
 *       N sessions at random instead: any of these things, at any pass
 *
 * The exit code is 1 when a case fails. FINDINGS Addendum 111 */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <setjmp.h>

static void at_the_exit(int code) __attribute__((noreturn));
#define ONE_UNIT_EXIT(code) at_the_exit(code)
#include "one_unit.h"

/* ---- the sticks: two with the same tracks, whose files have the same names ---- */
enum { TRACKS = 5, CUES = 6, FILE_MOST = 8000 };

typedef struct {
  uint8_t d[FILE_MOST];
  size_t n;
} t_file_t;

static t_file_t g_pair[CUES + 1][2]; /* a track's two files with none of the cues, with A, with A and B ... */
static int g_steps;                  /* the fsyncs of a save */

static void file_name(char p[200], const char *stick, int track, int ext) {
  snprintf(p, 200, "%s/PIONEER/USBANLZ/P0%02d/0000%04X/ANLZ0000.%s", stick, track % 4, 0xA000 + track,
           ext ? "EXT" : "DAT");
}

static void file_get(const char *p, t_file_t *f) {
  FILE *h = fopen(p, "rb");
  f->n = h ? fread(f->d, 1, sizeof f->d, h) : 0;
  if (h)
    fclose(h);
}

static void file_put(const char *p, const t_file_t *f) {
  FILE *h = fopen(p, "wb");
  if (!h)
    return;
  fwrite(f->d, 1, f->n, h);
  fclose(h);
}

static int same_file(const t_file_t *a, const t_file_t *b) {
  return a->n == b->n && !memcmp(a->d, b->d, a->n);
}

/* how many of the cues this file of a track has; -1: it is none of those that a save makes */
static int file_has(const char *stick, int track, int ext) {
  char p[200];
  t_file_t f;
  file_name(p, stick, track, ext);
  file_get(p, &f);
  for (int c = 0; c <= CUES; c++)
    if (same_file(&f, &g_pair[c][ext]))
      return c;
  return -1;
}

/* ... and both of them; -1: they do not agree */
static int pair_has(const char *stick, int track) {
  const int c = file_has(stick, track, 0);
  /* (hot cues D to H are the .EXT's alone: the .DAT is the same with four of them) */
  const int e = file_has(stick, track, 1);
  return c == e || (e > 3 && c == 3) ? e : -1;
}

static void files_as_they_were(const char *stick) {
  char p[200];
  for (int t = 1; t <= TRACKS; t++)
    for (int k = 0; k < 2; k++) {
      file_name(p, stick, t, k);
      file_put(p, &g_pair[0][k]);
    }
}

/* ---- the unit ---- */
static int g_other; /* the other stick is the next to be put in: its folder takes this one's place */
static int g_swaps; /* how often they have changed places: odd, and the first one lies in `other` */

static void a_stick_comes(void) {
  if (!g_other)
    return;
  g_other = 0;
  g_swaps++;
  rename("stick", "between");
  rename("other", "stick");
  rename("between", "other");
}

/* where the first stick's files are now */
static const char *first(void) {
  return g_swaps & 1 ? "other" : "stick";
}

static const char *second(void) {
  return g_swaps & 1 ? "stick" : "other";
}

static void pull(void) {
  stick_is(0);
  MDJ_STORE(g_pulled, 1);
  g_left_writable = 0; /* (put in again it is another device for the kernel) */
}

static int library_there(void) {
  return A->nav.have_lib;
}

static int track_there(void) {
  return A->trk.have_track && !A->load.loading && !A->load.ld_chk;
}

static int save_runs(void) {
  return A->sv.job.running;
}

/* nothing is under way, and nothing is still to be written, but what cannot be: the settings on a stick that the kernel
 * has locked, and old lists that could not be put right */
static int all_done(void) {
  const mdj_deck_t *d = A->dk.deck;
  const int settings = A->cfg.set.dirty && !(A->usb.stick_present && !A->usb.stick_write),
            cues = d && d->cue_gen != A->trk.saved_gen && d->cue_gen != A->trk.heal_gen;
  return !A->sv.job.running && !A->sv.next.what && !A->sv.rw && !A->load.loading && !A->load.ld_chk && !settings &&
         !cues;
}

/* the track on the deck has old cue lists, which the player is to put right (DECISIONS W74) */
static void old_lists(void) {
  A->trk.heals = MDJ_OLD_POINTS;
  A->dec.win.kind = MDJ_PCM_K_IDLE;
  A->trk.heal_gen = A->dk.deck->cue_gen = 1;
}

static int g_at; /* a save's step that is waited for */

static int at_step(void) {
  return MDJ_LOAD(g_fsyncs) >= g_at;
}

static int loads(int track) {
  for (uint32_t i = 0; i < A->nav.lib.n; i++)
    if (A->nav.lib.t[i].id == (uint32_t)track)
      return app_load_track(A, &A->nav.lib.t[i], 0);
  return -9;
}

/* hot cue n set, each at a place of its own */
static void sets(int n) {
  app_mx_lock(&A->dk.mx);
  mdj_deck_t *d = A->dk.deck;
  if (d) {
    d->quantize = 0;
    mdj_deck_seek(d, 20000u * (uint32_t)(n + 1));
    mdj_hot_press(d, n, 0);
    mdj_hot_release(d, n);
  }
  app_mx_unlock(&A->dk.mx);
}

static int deck_has(int n) {
  return A->dk.deck && A->dk.deck->hot[n] != MDJ_NOCUE;
}

/* the screen on or off: without it a second of the unit's takes a tenth of the time here. (The player looks for a cue
 * that has changed with every 16th frame, and without any in each pass) */
static void screen(int on) {
  A->ui.have_fb = on;
  L.frame = 0;
}

/* the first stick is in, its files are as they were, and this track is on the deck */
static void fresh(int track) {
  g_no_thread = 0;
  MDJ_STORE(g_ro_refused, 0);
  MDJ_STORE(g_locked, 0);
  MDJ_STORE(g_fsync_fails, 0);
  g_protected = 0;
  passes_until(all_done, 30000);
  if (A->dk.deck)
    A->trk.saved_gen = A->dk.deck->cue_gen;
  if (A->usb.stick_present || g_mounted) {
    pull();
    passes_until(stick_out, 2000);
  }
  g_other = g_swaps & 1;
  files_as_they_were("stick");
  files_as_they_were("other");
  stick_is(1);
  passes_until(library_there, 2000);
  loads(track);
  passes_until(track_there, 2000);
  passes_until(all_done, 2000);
  g_main_waited = g_main_read = g_not_ours = 0;
  MDJ_STORE(g_fsyncs, 0);
}

/* what must be so behind each case. 0: it is */
static const char *not_right(void) {
  static char w[200];
  const int most = 60000, n = passes_until(all_done, most);
  if (!n)
    snprintf(w, sizeof w, "still at work after %d s", most / 500);
  else if (g_main_waited || g_main_read)
    snprintf(w, sizeof w, "the main loop itself wrote or waited %d times, and read %d", g_main_waited, g_main_read);
  else if (g_not_ours)
    snprintf(w, sizeof w, "%d mounts made or taken away under a save", g_not_ours);
  else if (MDJ_LOAD(g_writable))
    snprintf(w, sizeof w, "the stick is still writable");
  else
    return 0;
  return w;
}

/* ---- the unit's end: _exit comes back here ---- */
static jmp_buf g_exit;
static int g_exit_code, g_exit_saving;

static void at_the_exit(int code) {
  g_exit_code = code;
  g_exit_saving = saving();
  longjmp(g_exit, 1);
}

/* (the checker takes the heartbeat's file away, and the player makes it again) */
static int g_beats;

static void takes_the_heartbeat(void) {
  g_beats += !unlink("heartbeat");
}

/* the player ends as it does on the unit; what it had under way is over when this comes back. How long it took, ms */
static int ends(void) {
  const int64_t t = g_now;
  if (!setjmp(g_exit))
    app_shutdown(A, 42, "a test");
  const int ms = (int)((g_now - t) / 1000);
  while (saving())
    t_usleep(2000);
  return ms;
}

/* a unit that has ended stays where it is, but its threads are over */
static app_t *g_all[64];
static int g_ended;

static void is_over(void) {
  if (!A || g_ended == 64)
    return;
  if (A->sv.job.running)
    mdj_job_join(&A->sv.job);
  if (A->dec.dec_run)
    pthread_join(A->dec.dec_th, 0);
  g_all[g_ended++] = A;
  A = 0;
}

/* the next start of the player, with the first stick in, and nothing on the deck */
static int starts(void) {
  is_over();
  MDJ_STORE(g_mounted, 0);
  MDJ_STORE(g_pulled, 0);
  MDJ_STORE(g_writable, 0);
  if (!unit_begins(0))
    return 0;
  screen(0);
  A->cfg.set.prolink = 0; /* (no network: its threads go by another clock) */
  A->cfg.set.play_mode = 1;
  g_other = g_swaps & 1;
  stick_is(1);
  passes_until(library_there, 2000);
  return A->nav.have_lib;
}

/* ---- one save, from the key to the files ---- */
static int g_long, g_frames; /* the passes that took longer than 2 ms, and the frames drawn */

static int a_pass(void) {
  const int64_t t = g_now;
  const int flips = (int)A->ui.fb.flips;
  passes(1);
  g_long += g_now - t != 2000;
  g_frames += (int)A->ui.fb.flips - flips;
  return A->sv.job.running;
}

static void one_save(void) {
  fresh(1);
  MDJ_STORE(g_fsync_us, 1000000);
  screen(1);
  deck_plays();
  const long log = log_from();
  g_nices = 0;
  sets(0);
  const int began = passes_until(save_runs, 3000);
  g_long = g_frames = 0;
  int n = 0, beats = 0;
  unlink("heartbeat");
  while (a_pass()) {
    n++;
    beats += there("heartbeat");
    unlink("heartbeat");
  }
  screen(0);
  MDJ_STORE(g_fsync_us, 300000);
  g_steps = MDJ_LOAD(g_fsyncs);
  CHECK(began > 750 && began < 1460,
        "a hot cue goes to the stick 1.5 s after it was set, and that is looked at every 0.67 s (%d ms)", began * 2);
  CHECK(
      g_steps == 10 && n > 4990 && n < 5100 && !g_long && !g_main_waited && !g_main_read,
      "the stick takes 1 s for each of %d fsyncs: the main loop makes %d passes meanwhile, each of 2 ms, and touches the "
      "stick nowhere",
      g_steps, n);
  CHECK(g_frames > n / 21 - 3 && beats >= 9, "%d frames are drawn meanwhile, and the heartbeat comes %d times",
        g_frames, beats);
  CHECK(!MDJ_LOAD(g_writable) && !g_not_ours && g_nices == 2 && g_nice[0] == MDJ_DEC_NICE_BG && !g_nice[1],
        "the stick is read-only behind it. The job works at nice %d, and is back at %d for its last step", g_nice[0],
        g_nice[1]);
  CHECK(log_has(log, "cues: wrote 1 entries (DAT ok, EXT ok)") == 1 && log_has(log, "save: the cue points: 100") == 1 &&
            log_has(log, " ms; the main loop was held for 0.0 ms") == 1,
        "the log says what was written, how long that took, and how long the main loop was held for it");
}

/* what a save makes of a track with one cue more each time */
static void the_pairs(void) {
  char p[200];
  int wrong = 0;
  for (int k = 0; k < 2; k++) {
    file_name(p, "stick", 1, k);
    file_get(p, &g_pair[1][k]);
  }
  for (int c = 2; c <= CUES; c++) {
    sets(c - 1);
    passes_until(save_runs, 3000);
    wrong += not_right() != 0;
    for (int k = 0; k < 2; k++) {
      file_name(p, "stick", 1, k);
      file_get(p, &g_pair[c][k]);
    }
  }
  for (int c = 0; c <= CUES; c++) {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cues_load(&C, g_pair[c][1].d, g_pair[c][1].n);
    mdj_cues_load(&C, g_pair[c][0].d, g_pair[c][0].n);
    int hot = 0;
    for (int i = 0; i < C.n; i++)
      hot |= C.c[i].hot ? 1 << (C.c[i].hot - 1) : 0;
    wrong += hot != (1 << c) - 1 || C.odd || C.lost || file_has("stick", 1, 1) != CUES;
  }
  CHECK(!wrong, "a cue more with each of %d saves, and each is found in the files", CUES);
}

/* ---- something happens at each step of a save ---- */
typedef struct {
  const char *what;
  void (*happens)(void);
  int first, second, third; /* how many of the cues tracks 1, 2 and 3 have at the end, */
  int saves;                /* and how many saves it took that went well */
} t_case_t;

static void a_cue(void) {
  sets(1);
}

static void another_track(void) {
  loads(2);
}

static void a_cue_and_another_track(void) {
  sets(1);
  loads(2);
}

static void the_same_track(void) {
  loads(1);
}

static void a_cue_and_the_same_track(void) {
  sets(1);
  loads(1);
}

static void three_tracks(void) {
  sets(1);
  loads(2);
  passes_until(track_there, 20000);
  sets(0);
  loads(3);
}

static void a_setting(void) {
  A->cfg.set.zoom_i = (A->cfg.set.zoom_i + 1) % MDJ_ZOOM_N;
  mdj_settings_touch(&A->cfg.set, g_now);
}

static void out_and_in(void) {
  pull();
  passes_until(stick_out, 2000);
  stick_is(1);
}

static void out_for_long(void) {
  pull();
  passes(5000);
  stick_is(1);
}

/* (Gemini's supervisor, when EJECT is held long: umount -l) */
/* EJECT held long: Gemini's supervisor unmounts the stick, as it does behind the stock app */
static void the_mount_goes(void) {
  g_left_writable = MDJ_LOAD(g_writable);
  MDJ_STORE(g_mounted, 0);
  MDJ_STORE(g_writable, 0);
}

/* ... during a save, with a track of it on the deck: it cannot be mounted again, and the DJ puts it in anew */
static int g_removed; /* how often the screen said USB REMOVED then */

static void the_mount_goes_for_good(void) {
  the_mount_goes();
  passes_until(stick_out, 2000);
  g_removed += !strcmp(A->ui.toast, "USB REMOVED");
  pull();
  passes(500);
  stick_is(1);
}

static void a_deck_without_changes(void) {
  passes(1);
}

static void at_each_step(void) {
  static const t_case_t cases[] = {
      {"nothing", a_deck_without_changes, 1, 0, 0, 1},
      {"another cue is set", a_cue, 2, 0, 0, 2},
      {"another track is loaded", another_track, 1, 0, 0, 1},
      {"another cue is set, and then another track loaded", a_cue_and_another_track, 2, 0, 0, 2},
      {"the same track is loaded again", the_same_track, 1, 0, 0, 1},
      {"another cue is set, and the same track loaded again", a_cue_and_the_same_track, 2, 0, 0, 2},
      {"a cue, the next track, a cue in that too, and a third track", three_tracks, 2, 1, 0, 3},
      {"a setting is changed", a_setting, 1, 0, 0, 1},
      {"the stick is pulled, and put in again at once", out_and_in, 1, 0, 0, 1},
      {"the stick is pulled, and put in again after 10 s", out_for_long, 1, 0, 0, 1},
      {"Gemini's supervisor unmounts the stick, and it is put in anew", the_mount_goes_for_good, 1, 0, 0, 1},
  };
  g_removed = 0;
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
    const t_case_t *c = &cases[i];
    int right = 0, at = 0;
    char why[260] = "";
    for (int k = 1; k <= g_steps; k++) {
      fresh(1);
      const int before = A->trk.cue_saves;
      sets(0);
      g_at = k;
      passes_until(at_step, 5000);
      c->happens();
      const char *w = not_right();
      const int one = pair_has("stick", 1), two = pair_has("stick", 2), three = pair_has("stick", 3),
                saves = A->trk.cue_saves - before;
      if (!w && one == c->first && two == c->second && three == c->third && saves == c->saves) {
        right++;
        continue;
      }
      if (!at)
        snprintf(why, sizeof why, ". At step %d: %s; the tracks' files have %d, %d and %d of the cues, %d saves",
                 at = k, w ? w : "all is quiet", one, two, three, saves);
    }
    CHECK(right == g_steps, "while a cue is being saved, at each of %d steps: %s. Every cue is in the files%s", g_steps,
          c->what, why);
  }
  CHECK(g_removed == g_steps,
        "... unmounted at each step, it cannot be mounted again: USB REMOVED stands there (%d of %d)", g_removed,
        g_steps);
}

/* what the DJ sees of a load beside a save */
static void loads_beside_it(void) {
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  loads(2);
  int n = passes_until(track_there, 3000);
  CHECK(
      n && n < 20 && save_runs() && A->trk.cur_track_id == 2,
      "a hot cue, and the next track loaded while that is being saved: it is there at once, the save goes on beside it "
      "(%d passes)",
      n);
  passes_until(all_done, 9000);
  /* the same track again: what the load reads is what the save has written */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  loads(1);
  n = passes_until(track_there, 3000);
  CHECK(n > 1300 && deck_has(0) && pair_has("stick", 1) == 1,
        "the same track loaded again: it waits for its own cue points, and has them (%d ms)", n * 2);
  /* a third track: there is no place for the second one's changes */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  sets(1);
  loads(2);
  passes_until(track_there, 3000);
  deck_plays();
  sets(0);
  long log = log_from();
  loads(3);
  passes(100);
  const int stays = A->trk.cur_track_id == 2 && A->dk.deck->clk.playing && !A->load.loading;
  CHECK(
      stays && !strcmp(A->ui.toast, "SAVING TO USB, THEN LOADING"),
      "a third track, before the first one's changes are all under way: the second one stays, plays on, and the screen "
      "says why ('%s')",
      A->ui.toast);
  const char *w = not_right();
  CHECK(!w && A->trk.cur_track_id == 3 && pair_has("stick", 1) == 2 && pair_has("stick", 2) == 1 &&
            log_has(log, "waits for the save under way") == 1,
        "then it is loaded by itself, and nothing is lost%s%s", w ? ": " : "", w ? w : "");
  /* ... and the stick is pulled while it waits */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  sets(1);
  loads(2);
  passes_until(track_there, 3000);
  sets(0);
  log = log_from();
  loads(3);
  passes(100);
  pull();
  passes(2000);
  CHECK(A->trk.cur_track_id == 2 && track_there() &&
            log_has(log, "not loaded: the stick went out before it began") == 1,
        "the stick is pulled while the third one waits: the second one stays");
  stick_is(1);
  passes_until(all_done, 20000);
  /* no thread for the loader: the main loop loads the track, and waits for its cue points itself */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  g_no_thread = 1;
  loads(1);
  g_no_thread = 0;
  CHECK(A->trk.cue_saves && pair_has("stick", 1) == 1 && !save_runs(),
        "where no thread can be started for the load of the same track, the main loop waits for its cue points too");
  /* a track that is not there: looked for on the loader's thread, for the stick is busy */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  rename("stick/Contents/SYNTH/synth03.mp3", "away.mp3");
  loads(3);
  passes(20);
  CHECK(A->trk.cur_track_id == 1 && track_there() && !strcmp(A->ui.toast, "CANNOT LOAD THIS TRACK") && !g_main_read,
        "a track whose file is not there, asked for beside a save: the old one stays ('%s'), and the main loop has not "
        "asked the stick itself",
        A->ui.toast);
  rename("away.mp3", "stick/Contents/SYNTH/synth03.mp3");
  /* the browser's cover waits */
  screen(1);
  A->ui.screen = SCREEN_BROWSE;
  A->nav.br.mode = MDJ_BR_TRACKS;
  A->nav.br.sel = 0;
  for (uint32_t i = 0; i < A->nav.lib.n; i++)
    A->nav.lib.t[i].artwork_id = 7;
  A->nav.br_art_id = 0;
  passes(100);
  const int waits = save_runs() && !A->nav.br_art_id && !g_main_read;
  passes_until(all_done, 9000);
  passes(100);
  CHECK(waits && A->nav.br_art_id == 7, "a cover is not read beside a save, but behind it");
  A->ui.screen = SCREEN_DECK;
  screen(0);
}

/* ---- the stick pulled in the middle ---- */
static void a_pull(void) {
  /* another stick with files of the same names: it gets nothing of the first one's */
  int right = 0, whole = 0, said = 0;
  for (int k = 1; k <= g_steps; k++) {
    fresh(1);
    sets(0);
    g_at = k;
    passes_until(at_step, 5000);
    const long log = log_from();
    pull();
    passes(700);
    g_other = 1;
    stick_is(1);
    /* (this one has other cues in the track that the deck still holds) */
    char p[200];
    for (int e = 0; e < 2; e++) {
      file_name(p, "other", 1, e);
      file_put(p, &g_pair[4][e]);
    }
    passes(3000);
    right += pair_has(second(), 1) == 4 && !g_main_waited && !g_main_read && !g_not_ours && !MDJ_LOAD(g_writable);
    /* (the pull came behind the save's end: then the first one has it all) */
    const int d = file_has(first(), 1, 0), e = file_has(first(), 1, 1);
    whole += d >= 0 && d <= 1 && e >= 0 && e <= 1 && e >= d;
    said += log_has(log, "OTHER USB: CUES NOT SAVED") == 1;
  }
  CHECK(right == g_steps,
        "pulled at each step, and another stick put in that has files of the same names: not a byte of "
        "it is changed (%d of %d)",
        right, g_steps);
  CHECK(
      whole == g_steps && said >= g_steps - 1,
      "on the first one each file is the old one or the new one (%d of %d), and the screen says that the cue is not saved "
      "(%d), unless it was pulled behind the last write",
      whole, g_steps, said);
  /* pulled after the track has left the deck */
  int lost = 0, saved = 0;
  for (int k = 1; k <= g_steps; k++) {
    fresh(1);
    sets(0);
    passes(1);
    loads(2);
    g_at = k;
    passes_until(at_step, 5000);
    const long log = log_from();
    pull();
    passes(3000);
    const int d = file_has("stick", 1, 0), e = file_has("stick", 1, 1),
              words = log_has(log, "CUES NOT SAVED: USB REMOVED");
    saved += d == 1 && e == 1 && !words;
    lost += d >= 0 && d <= 1 && e >= d && e <= 1 && words == 1;
    if (A->dk.deck)
      A->trk.saved_gen = A->dk.deck->cue_gen;
  }
  CHECK(
      saved + lost == g_steps && lost >= g_steps - 1,
      "the track has left the deck, and then the stick is pulled: the screen says that its cue is not saved, unless it "
      "is (%d and %d of %d)",
      lost, saved, g_steps);
}

/* ---- the player's end ---- */
static void the_end(void) {
  int right = 0, most = 0;
  char why[200] = "";
  for (int k = 0; k <= g_steps; k++) {
    if (!starts())
      break;
    files_as_they_were("stick");
    loads(1);
    passes_until(track_there, 2000);
    unlink("stick/MDJ/mdj_settings.txt");
    MDJ_STORE(g_fsyncs, 0);
    sets(0);
    g_at = k;
    if (k)
      passes_until(at_step, 5000);
    /* (one more cue, and a setting: the end has all of it written) */
    sets(1);
    a_setting();
    g_umounts = 0;
    g_main_waited = 0;
    const int ms = ends(), all = pair_has("stick", 1);
    most = ms > most ? ms : most;
    if (all == 2 && there("stick/MDJ/mdj_settings.txt") && g_exit_code == 42 && !g_exit_saving && g_umounts == 1 &&
        !g_not_ours && !g_main_waited)
      right++;
    else if (!why[0])
      snprintf(why, sizeof why, ". At step %d: %d of the cues, the settings %s, %d ms, %s", k, all,
               there("stick/MDJ/mdj_settings.txt") ? "written" : "not", ms,
               g_exit_saving ? "a save still at work" : "quiet");
  }
  CHECK(
      right == g_steps + 1,
      "SHIFT and EJECT before and at each step of a save, with another cue and a setting still to be written: all of it "
      "is on the stick when the player leaves, and only then is that unmounted (%d ms at most)%s",
      most, why);
  /* the last save could not make the stick read-only: somebody had a replaced file open. The end does it */
  starts();
  files_as_they_were("stick");
  loads(1);
  passes_until(track_there, 2000);
  sets(0);
  passes_until(save_runs, 3000);
  MDJ_STORE(g_ro_refused, 1);
  passes(4000);
  const int left = !save_runs() && MDJ_LOAD(g_writable);
  MDJ_STORE(g_ro_refused, 0);
  g_umounts = g_umounts_rw = 0;
  ends();
  CHECK(left && g_umounts == 1 && !g_umounts_rw && pair_has("stick", 1) == 1,
        "the stick is still writable behind the last save: it is read-only again before the player leaves");
  /* a stick that does not answer */
  starts();
  files_as_they_were("stick");
  loads(1);
  passes_until(track_there, 2000);
  sets(0);
  passes_until(save_runs, 3000);
  MDJ_STORE(g_fsync_us, 40000000);
  const long log = log_from();
  g_beats = 0;
  g_on_rest = takes_the_heartbeat;
  const int ms = ends();
  g_on_rest = 0;
  MDJ_STORE(g_fsync_us, 300000);
  CHECK(ms >= 30000 && ms < 30200 && g_exit_saving && log_has(log, "not done after 30 s: left to itself") == 1,
        "a stick on which an fsync takes 40 s: the player waits for 30 s, and leaves (%d ms)", ms);
  CHECK(g_beats >= 30, "its heartbeat comes every second meanwhile, or the checker would end it (%d times)", g_beats);
  g_not_ours = 0;
}

/* ---- the settings ---- */
static void the_settings(void) {
  starts();
  fresh(1);
  unlink("stick/MDJ/mdj_settings.txt");
  a_setting();
  const int zoom = A->cfg.set.zoom_i;
  int n = passes_until(save_runs, 3000);
  a_setting(); /* (changed once more as the first one is being written) */
  const int later = A->cfg.set.zoom_i;
  passes_until(all_done, 20000);
  mdj_settings_t s;
  mdj_settings_defaults(&s);
  const char *w = not_right();
  mdj_settings_load(&s, "stick/MDJ/mdj_settings.txt");
  CHECK(n > 999 && n < 1010 && zoom != later && s.zoom_i == later && !w,
        "a setting goes to the stick 2 s after its change (%d ms), and one that is changed meanwhile behind it%s%s",
        n * 2, w ? ": " : "", w ? w : "");
  /* it fails: three tries, and the screen says so */
  const long log = log_from();
  mkdir("stick/MDJ/mdj_settings.txt.tmp", 0755);
  a_setting();
  passes(30000);
  rmdir("stick/MDJ/mdj_settings.txt.tmp");
  CHECK(log_has(log, "settings stay pending (try ") == 3 && A->cfg.set.dirty && !g_main_waited &&
            log_has(log, "toast: USB WRITE ERROR: SETTINGS NOT SAVED") == 1 && !MDJ_LOAD(g_writable),
        "where they cannot be written there are three tries, and then the screen says so, once");
  A->cfg.set.dirty = 0;
}

/* ---- a stick that makes trouble ---- */
static void trouble(void) {
  /* somebody has a replaced file open: the kernel does not make the stick read-only */
  fresh(1);
  sets(0);
  MDJ_STORE(g_ro_refused, 1);
  passes_until(save_runs, 3000);
  long log = log_from();
  g_at = g_steps;
  passes_until(at_step, 5000);
  passes(250);
  const int waits = save_runs();
  MDJ_STORE(g_ro_refused, 0);
  const char *w = not_right();
  CHECK(waits && !w && pair_has("stick", 1) == 1 && log_has(log, "cues: wrote 1") == 1,
        "a replaced file is still open somewhere: the save waits up to 2 s for it, and the stick is read-only then");
  fresh(1);
  sets(0);
  MDJ_STORE(g_ro_refused, 1);
  log = log_from();
  passes(20000);
  const int left = MDJ_LOAD(g_writable), once = log_has(log, "cues: wrote 1"),
            tries = log_has(log, "save: read-only again");
  MDJ_STORE(g_ro_refused, 0);
  w = not_right();
  CHECK(
      left && once == 1 && tries >= 2 && tries <= 4 && !w && pair_has("stick", 1) == 1 && !log_has(log, "NOT SAVED"),
      "still open after 40 s: the cue is saved all the same, once, and the stick is made read-only as soon as that can be "
      "(%d tries before)%s%s",
      tries, w ? ": " : "", w ? w : "");
  /* an fsync fails, for once: with the track on the deck the next try comes in 5 s, and without it at once */
  fresh(1);
  sets(0);
  g_at = 3;
  passes_until(at_step, 5000);
  MDJ_STORE(g_fsync_fails, 1);
  log = log_from();
  w = not_right();
  const int here = !w && pair_has("stick", 1) == 1 && log_has(log, " — retry in 5 s") == 1;
  fresh(1);
  sets(0);
  g_at = 3;
  passes_until(at_step, 5000);
  loads(2);
  passes_until(track_there, 100);
  MDJ_STORE(g_fsync_fails, 1);
  log = log_from();
  w = not_right();
  CHECK(here && !w && pair_has("stick", 1) == 1 && log_has(log, "the track is unloaded: once more") == 1 &&
            !log_has(log, "NOT SAVED"),
        "a write that fails once is made again, whether its track is still on the deck or not");
  fresh(1);
  sets(0);
  g_at = 3;
  passes_until(at_step, 5000);
  loads(2);
  passes_until(track_there, 100);
  MDJ_STORE(g_fsync_fails, 1000);
  log = log_from();
  passes(3000);
  MDJ_STORE(g_fsync_fails, 0);
  CHECK(!save_runs() && log_has(log, "cues: write failed") == 2 &&
            log_has(log, "toast: USB WRITE ERROR: CUES NOT SAVED") == 1,
        "one that fails again behind that is given up, and the screen says so");
  /* the mount goes just before the job looks for its files: they are not there, and that is no other stick */
  fresh(1);
  log = log_from();
  sets(0);
  passes(740);
  the_mount_goes();
  passes_until(save_runs, 100);
  const int none = MDJ_LOAD(g_fsyncs) == 0;
  w = not_right();
  CHECK(none && !w && pair_has("stick", 1) == 1 && log_has(log, "the change waits for it") == 1 &&
            !log_has(log, "OTHER USB"),
        "Gemini's supervisor unmounts the stick just as a save begins: the cue waits until it is mounted again%s%s",
        w ? ": " : "", w ? w : "");
  /* the kernel has found the FAT damaged */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  MDJ_STORE(g_locked, 1);
  log = log_from();
  passes_until(all_done, 9000);
  passes(100);
  sets(1);
  passes(5000);
  CHECK(!A->usb.stick_write && !A->trk.cue_write && !save_runs() &&
            log_has(log, "the kernel made stick read-only") == 1,
        "the kernel locks the stick during a save: nothing more is written to it");
  MDJ_STORE(g_locked, 0);
  /* write-protected: it cannot be made writable */
  fresh(1);
  g_protected = 1;
  log = log_from();
  sets(0);
  passes(3000);
  g_protected = 0;
  CHECK(!A->trk.cue_write && !MDJ_LOAD(g_fsyncs) && pair_has("stick", 1) == 0 && !save_runs() &&
            log_has(log, "cannot be written (Permission denied)") == 1 &&
            log_has(log, "toast: USB READ-ONLY: CUES NOT SAVED") == 1,
        "a write-protected stick: one try, nothing on it is touched, and the screen says so");
  /* no thread can be started: the main loop does it */
  fresh(1);
  g_no_thread = 1;
  log = log_from();
  sets(0);
  passes(2000);
  g_no_thread = 0;
  CHECK(pair_has("stick", 1) == 1 && g_main_waited > 10 && !MDJ_LOAD(g_writable) &&
            log_has(log, "save: no thread could start: the main loop does it") == 1,
        "where no thread can be started the main loop writes the cue itself, as it did before (%d times at the stick)",
        g_main_waited);
  /* nothing comes back from the stick */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  MDJ_STORE(g_fsync_us, 25000000);
  log = log_from();
  passes(9000);
  const int early = log_has(log, "NOT SAVED YET");
  passes(2000);
  CHECK(!early && log_has(log, "toast: USB SLOW: NOT SAVED YET") == 1 && save_runs(),
        "a save that has not ended after 20 s: the screen says so, once");
  MDJ_STORE(g_fsync_us, 300000);
  passes_until(all_done, 60000);
}

/* ---- at the track's end (FINDINGS Addendum 107 §3g, §3h) ---- */
/* the deck plays, and has so many ms to go */
static void plays_out(int ms) {
  app_mx_lock(&A->dk.mx);
  mdj_deck_t *d = A->dk.deck;
  mdj_deck_seek(d, d->clk.src_frames - (uint32_t)ms * 44u);
  if (!d->clk.playing)
    mdj_play_pause(d);
  app_mx_unlock(&A->dk.mx);
}

static int at_its_end(void) {
  return A->dk.deck && mdj_deck_at_end(A->dk.deck);
}

static int another_plays(void) {
  return track_there() && A->trk.cur_track_id != 1 && A->dk.deck->clk.playing;
}

/* the decoder's thread does nothing in this test: its work, between two passes */
static void the_decoder(void) {
  g_decodes = 1;
  for (int i = 0; i < 50 && track_there() && app_dec_step(A); i++) {
  }
  g_decodes = 0;
}

static void near_the_end(void) {
  g_on_rest = the_decoder;
  /* the track is over while its cue is being written: with SINGLE the deck stands at its end */
  fresh(1);
  sets(0);
  passes_until(save_runs, 3000);
  plays_out(500);
  const int over = passes_until(at_its_end, 1000);
  passes(200);
  mdj_pl_status_t st;
  app_mx_lock(&A->dk.mx);
  app_pl_status_fill(A, &st);
  app_mx_unlock(&A->dk.mx);
  const int still = save_runs() && at_its_end();
  const char *w = not_right();
  CHECK(
      over > 200 && over < 300 && still && st.play_state == 0x11 && !w && pair_has("stick", 1) == 1 && at_its_end(),
      "the track ends while its cue is being saved: the deck stands at the end, says so to other players (%d), and the "
      "cue is in the files%s%s",
      st.play_state, w ? ": " : "", w ? w : "");
  /* ... and with CONTINUE the next one is loaded and plays, while the save goes on */
  fresh(1);
  A->cfg.set.play_mode = 0;
  sets(0);
  passes_until(save_runs, 3000);
  sets(1); /* (one more, that the save under way does not have) */
  plays_out(500);
  const int next = passes_until(another_plays, 1000), beside = save_runs();
  A->cfg.set.play_mode = 1;
  w = not_right();
  CHECK(
      next > 200 && next < 320 && beside && !w && pair_has("stick", 1) == 2,
      "... with CONTINUE the next track plays at once beside the save, and both cues of the one before are in the files "
      "(%d ms)%s%s",
      next * 2, w ? ": " : "", w ? w : "");
  /* a loop that is cut at the track's end, stored on a hot cue's button */
  fresh(1);
  app_mx_lock(&A->dk.mx);
  mdj_deck_t *d = A->dk.deck;
  const uint32_t frames = d->clk.src_frames;
  d->quantize = 0;
  mdj_deck_seek(d, frames - 2 * 44100);
  mdj_play_pause(d);
  mdj_auto_loop(d, 16);
  mdj_hot_press(d, 0, 0);
  mdj_hot_release(d, 0);
  const uint32_t in = d->hot[0], out = d->hot_out[0];
  app_mx_unlock(&A->dk.mx);
  passes(3000);
  w = not_right();
  char p[200];
  t_file_t f;
  mdj_cues_t C;
  uint32_t ends = 0;
  for (int k = 0; k < 2; k++) {
    file_name(p, "stick", 1, k);
    file_get(p, &f);
    memset(&C, 0, sizeof C);
    mdj_cues_load(&C, f.d, f.n);
    ends = C.n == 1 && C.c[0].type == 2 && (!k || C.c[0].loop_ms == ends) ? C.c[0].loop_ms : 0;
  }
  loads(1);
  passes_until(track_there, 3000);
  d = A->dk.deck;
  CHECK(
      !w && in == frames - 2 * 44100 && out < frames && ends && (uint64_t)ends * 44100 <= (uint64_t)frames * 1000 &&
          d->hot_out[0] <= frames && d->hot_out[0] > frames - 100,
      "a loop of 16 beats that is cut at the track's end, stored as a hot cue: in both files it ends in the track (%u ms "
      "of %u), and so it does when it comes back",
      ends, (unsigned)((uint64_t)frames * 1000 / 44100));
  g_on_rest = 0;
}

/* ---- several things at a time ---- */
/* the cue points of two tracks that have left the deck are to be saved: the first one's save is at its third step, the
 * second one's waits behind it, and a third track is on the deck */
static void two_have_left(void) {
  fresh(1);
  sets(0);
  g_at = 3;
  passes_until(at_step, 5000);
  loads(2);
  passes_until(track_there, 3000);
  sets(0);
  loads(3);
  passes_until(track_there, 3000);
}

static int none_waits(void) {
  return !A->sv.job.running && !A->sv.next.what;
}

static void tries(void) {
  /* one fsync fails: the first one's save is made again at once, and the second one's still comes */
  two_have_left();
  const int waits = A->sv.next.what == APP_SAVE_CUES;
  MDJ_STORE(g_fsync_fails, 1);
  long log = log_from();
  const char *w = not_right();
  CHECK(
      waits && !w && log_has(log, "the track is unloaded: once more") == 1 && pair_has("stick", 1) == 1 &&
          pair_has("stick", 2) == 1 && !log_has(log, "NOT SAVED"),
      "a save fails for once, with its track gone and another track's behind it: it is made again, and then that one%s%s",
      w ? ": " : "", w ? w : "");
  /* all of them fail for a moment: that is one failed try for each of the two, and the third would be the last one */
  two_have_left();
  MDJ_STORE(g_fsync_fails, 100000);
  log = log_from();
  passes_until(none_waits, 5000);
  MDJ_STORE(g_fsync_fails, 0);
  const int failed = log_has(log, "cues: write failed"), said = log_has(log, "toast: USB WRITE ERROR: CUES NOT SAVED"),
            on = A->trk.cue_write;
  sets(0);
  w = not_right();
  CHECK(
      failed == 3 && said == 2 && on && !w && pair_has("stick", 3) == 1,
      "the stick fails for a moment, as two tracks' cues are to be saved: both are said to be lost (%d writes failed), "
      "and the next track's are saved",
      failed);
  /* old lists cannot be put right, and the DJ has set a cue meanwhile: that is not put off */
  fresh(1);
  old_lists();
  g_at = 3;
  passes_until(at_step, 5000);
  sets(0);
  MDJ_STORE(g_fsync_fails, 1);
  const int64_t t = g_now;
  passes_until(none_waits, 1000);
  const int began = passes_until(save_runs, 5000), ms = (int)((g_now - t) / 1000);
  w = not_right();
  CHECK(began && ms > 1500 && ms < 1600 && !w && pair_has("stick", 1) == 1,
        "old lists cannot be put right, and the DJ sets a cue meanwhile: it is saved 1.5 s after that (%d ms)", ms);
}

/* a load reads the two files one after the other, and between them the stick's mount goes */
static int g_between;

static void it_goes_between(const char *p) {
  if (g_between || !strstr(p, "ANLZ0000.EXT"))
    return;
  g_between = 1;
  MDJ_STORE(g_mounted, 0);
}

static void half_a_pair(void) {
  fresh(2);
  g_between = 0;
  g_on_read = it_goes_between;
  loads(1);
  passes_until(track_there, 3000);
  g_on_read = 0;
  passes(1000);
  long log = log_from();
  sets(0);
  const char *w = not_right();
  const int neither = pair_has("stick", 1) == 0, said = log_has(log, "toast: CUES NOT SAVED: FILE DAMAGED") == 1;
  loads(2);
  passes_until(track_there, 3000);
  loads(1);
  passes_until(track_there, 3000);
  sets(0);
  const char *w2 = not_right();
  CHECK(g_between && neither && said && !w && !w2 && pair_has("stick", 1) == 1,
        "Gemini's supervisor unmounts the stick between a load's reads of the two files: no cue goes into one of them "
        "alone, and the screen says so. Loaded again it is a track like any other");
}

/* ---- the words for it ---- */
/* the stick goes, or its mount, and the next track is picked before the player has looked for it: the save fails at
 * once, with its track still on the deck. 1: the cue is lost, and the screen says so; 2: it is saved, once the mount is
 * back */
static int gone_as_it_leaves(int pulled) {
  fresh(1);
  sets(0);
  passes(200);
  const long log = log_from();
  if (pulled)
    pull();
  else
    the_mount_goes();
  passes(1);
  g_child_first = 1;
  loads(2);
  g_child_first = 0;
  const char *w = not_right();
  const int said = log_has(log, "toast: CUES NOT SAVED: USB REMOVED"), has = pair_has("stick", 1);
  return w ? -1 : said && !has ? 1 : !said && has == 1 ? 2 : 0;
}

/* the kernel's lock is found at the end of a save, and a cue whose track has left the deck waits behind that. The save
 * itself has gone well. It is of a cue (0), of old lists that are put right (1), or of the settings (2) */
static int lock_behind(int of) {
  fresh(1);
  if (of == 0)
    sets(0);
  if (of == 1)
    old_lists();
  if (of == 2)
    a_setting();
  passes_until(save_runs, 5000);
  g_at = MDJ_LOAD(g_fsyncs) + 2;
  passes_until(at_step, 5000);
  sets(1);
  loads(2);
  passes_until(track_there, 100);
  const int waits = A->sv.next.what == APP_SAVE_CUES;
  MDJ_STORE(g_locked, 1);
  const long log = log_from();
  passes_until(none_waits, 9000);
  MDJ_STORE(g_locked, 0);
  return waits ? log_has(log, "toast: USB READ-ONLY: CUES NOT SAVED") : -1;
}

static int not_saved_stands(void) {
  return strstr(A->ui.toast, "NOT SAVED") && app_ui_ms(A) < A->ui.toast_until_ms;
}

static void the_words(void) {
  const int gone = gone_as_it_leaves(1), unmounted = gone_as_it_leaves(0);
  CHECK(gone == 1 && unmounted == 2,
        "the stick is pulled, and the next track picked within that second: the screen says that the cue is not saved. "
        "Where its mount alone is gone, the cue is saved when that is back (%d, %d)",
        gone, unmounted);
  int said[3];
  for (int before = 0; before < 3; before++)
    said[before] = lock_behind(before);
  CHECK(
      said[0] == 1 && said[1] == 1 && said[2] == 1,
      "a cue waits behind a save that has nothing to say, a good one, of old lists, or of the settings, and the kernel's "
      "lock is found at its end: the screen says that the cue is not saved (%d %d %d)",
      said[0], said[1], said[2]);
  /* it stands for 2 s, whatever comes */
  fresh(1);
  sets(0);
  g_at = 3;
  passes_until(at_step, 5000);
  loads(2);
  passes_until(track_there, 3000);
  pull();
  passes_until(not_saved_stands, 3000);
  stick_is(1);
  int stood = 0;
  while (stood < 3000 && not_saved_stands()) {
    passes(1);
    stood++;
  }
  const int then = !strcmp(A->ui.toast, "USB READY") && app_ui_ms(A) < A->ui.toast_until_ms;
  app_toast(A, "USB READ-ONLY: SETTINGS NOT SAVED");
  app_toast(A, "USB READY");
  app_toast(A, "CUES NOT SAVED: USB REMOVED");
  app_toast(A, "USB REMOVED");
  const int is_first = !strcmp(A->ui.toast, "USB READ-ONLY: SETTINGS NOT SAVED");
  passes(1002);
  const int is_second = !strcmp(A->ui.toast, "CUES NOT SAVED: USB REMOVED");
  CHECK(stood * 2 >= 1996 && stood * 2 < 2010 && then && is_first && is_second,
        "NOT SAVED stands for 2 s (%d ms), and USB READY comes behind it. Of two such messages each has its time",
        stood * 2);
}

/* ---- when a save begins, and what is nobody's wish ---- */
static void its_time(void) {
  /* the decoder hurries: the stick is its own, for a while */
  fresh(1);
  A->dec.dprio.urgent = 1;
  A->dec.dprio.tid = 4711;
  sets(0);
  passes(4000);
  const int waits = !save_runs() && !MDJ_LOAD(g_fsyncs);
  A->dec.dprio.urgent = 0;
  passes(300);
  const int then = save_runs();
  passes_until(all_done, 9000);
  fresh(1);
  A->dec.dprio.urgent = 1;
  sets(0);
  const int late = passes_until(save_runs, 10000);
  A->dec.dprio.urgent = A->dec.dprio.tid = 0;
  A->dec.dprio.kicks_seen = A->dec.dprio.kicks;
  passes_until(all_done, 9000);
  CHECK(waits && then && late > 5900 && late < 6100,
        "no save begins while the decoder hurries, but after 12 s it does all the same (%d ms)", late * 2);
  /* old lists put right as a track is loaded: the job's too, and it says nothing when it fails */
  fresh(1);
  long log = log_from();
  old_lists();
  g_at = 3;
  passes_until(at_step, 5000);
  loads(2);
  const char *w = not_right();
  CHECK(!w && log_has(log, "cues: wrote 0 entries (DAT ok, EXT let be)") == 1 && A->trk.cur_track_id == 2,
        "old lists that are put right: the .DAT alone, by the job; and the next track does not wait for it");
  fresh(1);
  log = log_from();
  old_lists();
  g_at = 3;
  passes_until(at_step, 5000);
  loads(2);
  pull();
  passes(3000);
  CHECK(!log_has(log, "toast: CUES") && log_has(log, "cues: not written") == 1,
        "... pulled in the middle of that: the log says so, and the screen nothing");
}

/* a message is drawn, and fits: on the deck's screen and in the browser */
static void on_the_screen(void) {
  static const char *const words[] = {"SAVING TO USB, THEN LOADING", "USB SLOW: NOT SAVED YET"};
  static uint8_t without[480 * 272 * 2];
  int seen = 0;
  fresh(1);
  screen(1);
  for (int i = 0; i < 4; i++) {
    A->ui.screen = i & 1 ? SCREEN_BROWSE : SCREEN_DECK;
    A->ui.toast_until_ms = A->trk.meta.toast_until_ms = 0;
    passes(50);
    memcpy(without, A->ui.fb.map, sizeof without);
    app_toast(A, words[i / 2]);
    passes(50);
    seen += memcmp(without, A->ui.fb.map, sizeof without) != 0 && mdj_fb_textw(&MDJ_F_MED, words[i / 2]) < 440;
  }
  A->ui.screen = SCREEN_DECK;
  screen(0);
  CHECK(seen == 4, "the two messages are on the screen, whichever that is, and fit on it (%d of 4)", seen);
}

/* ---- sessions at random ---- */
static uint32_t g_rnd;

static uint32_t rnd(uint32_t n) {
  g_rnd = g_rnd * 1664525u + 1013904223u;
  return (g_rnd >> 8) % n;
}

/* which of the hot cues a file of the first stick has, a bit for each */
static int hot_cues(int track, int ext) {
  char p[200];
  t_file_t f;
  mdj_cues_t C;
  int hot = 0;
  file_name(p, first(), track, ext);
  file_get(p, &f);
  memset(&C, 0, sizeof C);
  if (mdj_cues_load(&C, f.d, f.n) < 0 || C.odd || C.lost || !mdj_anlz_whole(f.d, f.n))
    return -1;
  for (int i = 0; i < C.n; i++)
    hot |= C.c[i].hot ? 1 << (C.c[i].hot - 1) : 0;
  return hot;
}

/* the cues that were set in each track, and those of them that were not on the stick when the screen said NOT SAVED */
static struct {
  int set, said;
} g_want[TRACKS + 1];

static int g_things; /* what has happened in all sessions */
static int g_lost;   /* the cues that are lost, and said to be */
static int g_words;  /* how often the screen has said it in this session */

static void what_was_said(long log) {
  const int now = log_has(log, "NOT SAVED");
  for (int t = 1; now > g_words && t <= TRACKS; t++)
    g_want[t].said |= g_want[t].set & ~hot_cues(t, 1);
  g_words = now;
}

/* one thing happens, whatever comes. out: the stick is; cuts: how often it was pulled, or its mount taken away, or the
 * kernel has locked it */
static void something(int *out, int *cuts) {
  const int on = track_there() ? (int)A->trk.cur_track_id : 0;
  const uint32_t what = rnd(100);
  const int n = (int)rnd(8);
  if (what < 40 && on && !deck_has(n)) {
    sets(n);
    g_want[on].set |= 1 << n;
    g_want[on].said &= ~(1 << n);
    /* (nothing is written to this stick any more: that is said once for each load) */
    if (!A->trk.cue_write && A->usb.stick_present && A->trk.wb_off_gen == A->dk.load_gen)
      g_want[on].said |= 1 << n;
  } else if (what >= 40 && what < 65 && !*out)
    loads(1 + (int)rnd(TRACKS));
  else if (what >= 65 && what < 70)
    a_setting();
  else if (what >= 70 && what < 75 && !*out) {
    pull();
    *out = 1;
    ++*cuts;
  } else if (what >= 70 && what < 85 && *out && !A->usb.stick_present) {
    stick_is(1);
    MDJ_STORE(g_locked, 0);
    *out = 0;
  } else if (what >= 85 && what < 88 && !*out && A->usb.stick_present) {
    the_mount_goes();
    ++*cuts;
  } else if (what >= 88 && what < 90)
    MDJ_STORE(g_ro_refused, !MDJ_LOAD(g_ro_refused));
  else if (what >= 90 && what < 93)
    MDJ_STORE(g_fsync_fails, 1 + (int)rnd(3));
  else if (what == 93 && MDJ_LOAD(g_writable)) {
    MDJ_STORE(g_locked, 1);
    MDJ_STORE(g_writable, 0);
    ++*cuts;
  } else if (what >= 94 && what < 97 && on)
    plays_out(300);
  else if (what >= 97 && on && A->trk.cue_write && !A->dk.deck->cue_gen && !A->trk.saved_gen)
    old_lists();
}

/* one session: sixty things, each at any pass of the save that the one before has begun. 0: all is well behind it */
static const char *a_session(void) {
  static char w[300];
  memset(g_want, 0, sizeof g_want);
  g_words = 0;
  fflush(stderr);
  if (ftruncate(2, 0)) /* (or the player cuts its log at 1 MB, in the middle of a session) */
    return "the log cannot be emptied";
  fresh(1 + (int)rnd(TRACKS));
  A->cfg.set.play_mode = (int)rnd(2);
  g_on_rest = rnd(3) ? 0 : the_decoder; /* (without it no track comes to its end) */
  const long log = log_from();
  int out = 0, cuts = 0;
  for (int i = 0; i < 60; i++, g_things++) {
    something(&out, &cuts);
    passes((int)rnd(3) ? (int)rnd(400) : (int)rnd(3000));
    what_was_said(log);
  }
  /* all of it comes to its end. (A stick that could not be mounted again is put in anew) */
  MDJ_STORE(g_ro_refused, 0);
  MDJ_STORE(g_fsync_fails, 0);
  passes(1000);
  if (out || !A->usb.stick_present) {
    if (!out)
      pull();
    passes_until(stick_out, 2000);
    passes(500);
    MDJ_STORE(g_locked, 0);
    stick_is(1);
    passes_until(library_there, 2000);
  }
  const char *why = not_right();
  what_was_said(log);
  A->cfg.set.play_mode = 1;
  g_on_rest = 0;
  if (why)
    return why;
  for (int t = 1; t <= TRACKS; t++) {
    const int dat = hot_cues(t, 0), ext = hot_cues(t, 1), lost = g_want[t].set & ~ext;
    /* (cut between the two renames the .EXT is one save ahead: Addendum 109 §5) */
    const int agree = dat >= 0 && ext >= 0 && (dat == (ext & 7) || (cuts && !(dat & ~ext)));
    if (agree && !(lost & ~g_want[t].said) && !(ext & ~g_want[t].set)) {
      g_lost += __builtin_popcount((unsigned)lost);
      continue;
    }
    snprintf(w, sizeof w, "track %d: set %02x, the .DAT has %02x, the .EXT %02x, said to be lost %02x; %d cuts", t,
             (unsigned)g_want[t].set, (unsigned)dat, (unsigned)ext, (unsigned)g_want[t].said, cuts);
    return w;
  }
  return 0;
}

static void sessions(int n, uint32_t seed) {
  int right = 0, first_wrong = -1;
  char why[400] = "";
  for (int i = 0; i < n; i++) {
    alarm(120);
    g_rnd = seed + (uint32_t)i * 7919u;
    const char *w = a_session();
    right += !w;
    if (w && first_wrong < 0) {
      first_wrong = i;
      fflush(stderr);
      if (system("cp log.txt wrong.txt"))
        printf("  (its log is not kept)\n");
      snprintf(why, sizeof why, ". The first that is not: %d (seed %u): %s", i, seed, w);
    }
  }
  CHECK(
      right == n,
      "%d sessions at random, %d things in them: no cue is lost without a word (%d with one), and no file is harmed (%d "
      "right)%s",
      n, g_things, g_lost, right, why);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    printf("usage: savejob_test WORK [lives N [SEED]]\n");
    return 99;
  }
  char from[300], order[800];
  if (!test_begins(argv[1], from))
    return 99;
  for (int i = 0; i < 2; i++) {
    snprintf(order, sizeof order, "python3 -I -B '%s/tests/synth_stick.py' %s --tracks %d > synth.txt", from,
             i ? "other" : "stick", TRACKS);
    if (system(order))
      return 99;
  }
  for (int k = 0; k < 2; k++) {
    char p[200];
    file_name(p, "stick", 1, k);
    file_get(p, &g_pair[0][k]);
  }
  g_no_decoder = 1;
  g_on_mount = a_stick_comes;
  MDJ_STORE(g_fsync_us, 300000);
  if (!starts()) {
    CHECK(0, "the player did not start with its stick");
    return verdict();
  }
  one_save();
  the_pairs();
  if (argc > 3 && !strcmp(argv[2], "lives")) {
    sessions(atoi(argv[3]), argc > 4 ? (uint32_t)strtoul(argv[4], 0, 0) : 1u);
    is_over();
    return verdict();
  }
  at_each_step();
  alarm(120);
  loads_beside_it();
  a_pull();
  alarm(120);
  the_end();
  the_settings();
  trouble();
  near_the_end();
  alarm(120);
  tries();
  half_a_pair();
  the_words();
  its_time();
  on_the_screen();
  sessions(20, 1);
  is_over();
  return verdict();
}
