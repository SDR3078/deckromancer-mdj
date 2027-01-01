/* pass_test — one pass of the main loop on the unit, app_unit_pass, with the player's own functions behind it. What
 * surrounds the player on the unit is stood in for: tests/one_unit.h.
 *
 * Every line of the pass has a case here that only it brings about: tests/pass_faults.py takes them out one after the
 * other, and changes their times, and each time this test has to fail. The simulator runs the same app_pass; what it
 * leaves out (the device, the flag files, the stick, the heartbeat, the log's size, the rest) is tested nowhere else.
 * One case is the simulator's own: its self-check, by which tests/soak_run.py judges the sound.
 *   pass_test WORK      in player/; WORK: a folder of its own, where it goes on. The exit code is 1 when a case
 *                       fails */
#include "one_unit.h"

/* ---- the cases' tools ---- */
/* one record of /dev/keyb: this key down (-1: none), and so many counts of the jog */
static void record(int key, int turned) {
  uint8_t r[MDJ_KEYB_REC];
  memset(r, 0, sizeof r);
  memset(r, 0xff, 12);
  if (key >= 0) {
    const int bank = A->inp.km.bank[key], centre = A->inp.km.centre[key];
    r[4 * bank] = (uint8_t)centre;
    r[4 * bank + 1] = (uint8_t)(centre >> 8);
    r[4 * bank + 2] = (uint8_t)bank;
    r[4 * bank + 3] = 0;
  }
  r[30] = r[32] = 1;
  r[41] = (uint8_t)turned;
  if (send(g_keyb[1], r, sizeof r, 0) != (ssize_t)sizeof r)
    printf("  (a record was not sent: %s)\n", strerror(errno));
}

static int led_records(void) {
  uint8_t r[64];
  int n = 0;
  while (recv(g_keyb[1], r, sizeof r, MSG_DONTWAIT) == MDJ_LED_BYTES)
    n++;
  return n;
}

/* a press of this key, read by the pass itself */
static void press(int key) {
  record(key, 0);
  passes(1);
  record(-1, 0);
  passes(1);
}

/* the 1 ms reader's work, where the test says that there is one */
static void reader_reads(int key) {
  record(key, 0);
  uint8_t r[MDJ_KEYB_REC];
  if (read(g_keyb[0], r, sizeof r) != (ssize_t)sizeof r)
    printf("  (no record for the reader)\n");
  mdj_input_t in;
  mdj_input_decode(r, &in);
  app_mx_lock(&A->dk.mx);
  app_rd_step(A, &in, g_now, 1000);
  app_mx_unlock(&A->dk.mx);
}

/* ---- the player as its start leaves it, with a track on the deck. from: the folder with tests/testdata ---- */
static int begin(const char *from) {
  put("settings.txt", "# MDJ player settings\nprolink=0\nauto_cue=0\nplay_mode=1\n");
  if (!unit_begins("settings.txt"))
    return 0;
  /* the track, by the loader's own thread: the pass takes it over (app_input_pass) */
  char mp3[400], dat[400], ext[400];
  snprintf(mp3, sizeof mp3, "%s/tests/testdata/synth_caseD_lame.mp3", from);
  snprintf(dat, sizeof dat, "%s/tests/testdata/synth_caseD.DAT", from);
  snprintf(ext, sizeof ext, "%s/tests/testdata/synth_caseD.EXT", from);
  g_real = 1;
  if (app_load_files(A, mp3, dat, ext, 0))
    return 0;
  for (int i = 0; i < 20000 && !A->trk.have_track; i++)
    passes(1);
  if (!A->trk.have_track)
    return 0;
  /* the whole of it decoded, and then no decoder thread: nothing but the pass runs from here on */
  for (int i = 0; i < 20000 && MDJ_LOAD(A->dec.win.len) < A->trk.total; i++)
    usleep(1000);
  MDJ_STORE(A->dec.dec_run, 0);
  pthread_join(A->dec.dec_th, 0);
  MDJ_STORE(A->dec.dprio.tid, 0);
  g_real = 0;
  return 1;
}

static int g_seen;

static int drew(void) {
  return (int)A->ui.fb.flips != g_seen;
}

static int looked_at_ring(void) {
  return A->ui.last_jog_us == g_now - 2000;
}

static int mounted(void) {
  return g_mounted;
}

static int first_of_16(void) {
  return (L.frame & 15) == 1;
}

static int heart_beats(void) {
  return there("heartbeat");
}

/* a frame has just been drawn */
static void behind_a_frame(void) {
  g_seen = (int)A->ui.fb.flips;
  passes_until(drew, 100);
  g_seen = (int)A->ui.fb.flips;
}

static void the_rest(void) {
  const int rests = g_rests;
  const int64_t rested = g_rested, t = g_now;
  passes(100);
  CHECK(g_rests - rests == 100 && g_rested - rested == 200000 && g_now - t == 200000,
        "a hundred passes rest a hundred times, 2 ms each, and nothing else in them takes time (%d rests, %lld us)",
        g_rests - rests, (long long)(g_rested - rested));
}

static void the_keys(void) {
  const int was = A->dk.deck->clk.playing;
  const int64_t read_at = g_now;
  record(K_PLAY, 0);
  passes(1);
  CHECK(A->dk.deck->clk.playing != was && L.last == read_at,
        "PLAY is read from /dev/keyb and acted on in the same pass, with the time of that pass");
  record(-1, 0);
  passes(1);
  const uint32_t reads = A->inp.rd.reads, feeds = A->inp.rd.feeds;
  record(-1, 40);
  record(-1, 40);
  passes(1);
  const int one = A->inp.rd.reads == reads + 1;
  passes(1);
  CHECK(one && A->inp.rd.reads == reads + 2 && A->inp.rd.feeds == feeds + 2 && !A->inp.rd.acc,
        "a pass reads one record, and what the jog has turned in it reaches the deck in the same pass");
  deck_plays();
  /* with a reader the pass keeps its hands off the device, and does what the reader has left for it */
  A->inp.rd_thread = 1;
  record(-1, 0);
  passes(5);
  uint8_t r[MDJ_KEYB_REC];
  CHECK(read(g_keyb[0], r, sizeof r) == (ssize_t)sizeof r, "with a 1 ms reader the pass does not read /dev/keyb");
  const int keylock = A->dk.deck->master_tempo;
  reader_reads(K_MASTER_TEMPO);
  const int waits = A->dk.deck->master_tempo == keylock;
  passes(1);
  CHECK(waits && A->dk.deck->master_tempo != keylock,
        "KEYLOCK, which the reader passes on, is acted on with the next pass");
  reader_reads(-1);
  reader_reads(K_MASTER_TEMPO);
  reader_reads(-1);
  const int fwd = MDJ_LOAD(A->dec.dprio.back), quantize = A->dk.deck->quantize;
  A->dk.deck->quantize = 0; /* (with QUANTIZE the deck turns on its next beat) */
  reader_reads(K_DIR_REVERSE);
  reader_reads(-1);
  passes(1);
  const int back = MDJ_LOAD(A->dec.dprio.back);
  reader_reads(K_DIR_REVERSE);
  reader_reads(-1);
  passes(1);
  A->dk.deck->quantize = quantize;
  CHECK(!fwd && back && !MDJ_LOAD(A->dec.dprio.back) && A->dk.deck->clk.playing,
        "the decoder is told when the deck plays backwards, and when it does not any more");
  A->inp.rd_thread = 0;
}

static void the_screen(void) {
  behind_a_frame();
  int apart[3] = {passes_until(drew, 100)};
  g_seen = (int)A->ui.fb.flips;
  apart[1] = passes_until(drew, 100);
  CHECK(apart[0] == 21 && apart[1] == 21,
        "a frame every 42 ms: the first pass that is more than 40 behind the last (%d, %d passes)", apart[0], apart[1]);
  A->ui.fb.gate_us = 33300;
  behind_a_frame();
  apart[2] = passes_until(drew, 100);
  A->ui.fb.gate_us = 0;
  CHECK(apart[2] == 17, "with the panel's refresh measured every 34 ms: more than 33.3 (%d passes)", apart[2]);
  /* what is drawn is what the player shows */
  static uint8_t before[480 * 272 * 2];
  A->ui.screen = SCREEN_DECK;
  behind_a_frame();
  memcpy(before, A->ui.fb.map, sizeof before);
  A->ui.screen = SCREEN_BROWSE;
  behind_a_frame();
  const int another = memcmp(before, A->ui.fb.map, sizeof before) != 0;
  A->ui.screen = SCREEN_DECK;
  behind_a_frame();
  CHECK(another && app_fb_shows(&A->ui.fb),
        "the panel gets the frame that was drawn, and that is the screen that is on");
  /* the lights with every fourth frame */
  int lights = 0;
  const int from = (int)A->ui.fb.flips;
  A->inp.rd.led_live = 0;
  for (int n = 0; n < 840; n++) {
    passes(1);
    lights += A->inp.rd.led_live;
    A->inp.rd.led_live = 0;
  }
  const int frames = (int)A->ui.fb.flips - from;
  CHECK(frames == 40 && lights == 10, "the lights are worked out with every fourth frame (%d of %d)", lights, frames);
  /* LOOP IN in a loop that runs: its light blinks fast */
  deck_plays();
  mdj_auto_loop(A->dk.deck, 2);
  mdj_loop_in(A->dk.deck);
  passes(200);
  A->inp.rd.led_live = 0;
  lights = 0;
  int changes = 0;
  uint32_t was = A->ui.out.want;
  for (int n = 0; n < 840; n++) {
    passes(1);
    lights += A->inp.rd.led_live;
    A->inp.rd.led_live = 0;
    changes += A->ui.out.want != was;
    was = A->ui.out.want;
  }
  mdj_loop_exit(A->dk.deck);
  CHECK(
      lights == 40 && changes >= 9 && changes <= 12,
      "... while the jog moves an end of a loop with every frame (%d of 40), for that light blinks 3 times a second (%d changes in 1.7 s)",
      lights, changes);
  led_records();
  deck_plays();
  press(K_PLAY);
  passes(200);
  CHECK(led_records() > 0, "where no reader runs, the pass writes them to /dev/keyb");
  press(K_PLAY);
}

/* the panel driver's second buffer, there and gone again */
static void second_buffer(int there) {
  static mdj_fb_t without;
  mdj_fb_t *f = &A->ui.fb;
  if (there) {
    without = *f;
    f->mem = f->fb1 = calloc(0x40000, 1);
    return;
  }
  free(f->fb1);
  without.flips = f->flips;
  *f = without;
}

/* the refresh was refused at the start, just now: the next frame measures it again, if it may */
static void refused(void) {
  mdj_fb_t *f = &A->ui.fb;
  behind_a_frame();
  f->vs_t0_us = f->vs_next_us = g_now;
  f->vs_seq = A->dk.ev_seq;
  g_waits = 0;
  behind_a_frame();
}

/* the measuring of the panel's refresh, once more where it was refused at the start: for two buffers, right behind a
 * frame's flip, while the deck stands, and in the first 5 minutes only */
static void the_refresh(void) {
  mdj_fb_t *f = &A->ui.fb;
  second_buffer(1);
  A->dk.deck->clk.playing = 0;
  refused();
  CHECK(g_waits == 2 && g_wait_first && f->vs_pend, "the refresh is measured again, in the moment of the flip");
  A->dk.ev_seq++;
  behind_a_frame();
  const int key = g_waits;
  deck_plays();
  f->vs_next_us = g_now;
  behind_a_frame();
  CHECK(key == 2 && g_waits == 2 && !f->vs_pend, "not where a key was pressed, and not while the deck plays");
  const long log = log_from();
  f->vs_t0_us = g_now - 301000000;
  f->vs_next_us = g_now;
  passes(15);
  const int early = log_has(log, "fb: ") != 0;
  behind_a_frame();
  CHECK(!early && log_has(log, "fb: ") == 1 && !f->vs_next_us,
        "after 5 minutes the log says that it is over, behind a frame too, and not in a pass without one");
  second_buffer(0);
}

/* the next frame counts from where the last one began, however long that one took to draw. (As on a unit whose refresh
 * is measured: a frame every 33.3 ms, and the hidden buffer free 20.7 ms behind a flip) */
static void a_slow_frame(void) {
  mdj_fb_t *f = &A->ui.fb;
  second_buffer(1);
  f->gate_us = 33300;
  f->settle_us = 20700;
  g_draw_us = 12000;
  behind_a_frame();
  behind_a_frame();
  const int apart = passes_until(drew, 100);
  g_draw_us = 0;
  second_buffer(0);
  CHECK(apart == 11, "a frame that takes 12 ms to draw: the next one begins 34 ms after that one began (%d passes)",
        apart);
}

static void every_minute(void) {
  passes(10);
  long log = log_from();
  g_mirror.fd = 99; /* (a mirror that has had an underrun; nobody writes to it here) */
  g_mirror.xruns = 1;
  g_now = A->ui.fb_log_us + 60000000 - 2000;
  A->proc.min_log_us = A->ui.fb_log_us;
  passes(1);
  const int early = log_has(log, "fb: ") + log_has(log, "reader: ") + log_has(log, "mirror: ");
  passes(2);
  CHECK(!early && log_has(log, "flips, the copy to the panel") == 1, "once a minute a line about the frames");
  CHECK(!early && log_has(log, "reads in the last minute") == 1 && log_has(log, "mirror: 1 xruns") == 1,
        "and the lines of the reader and of the sound's mirror");
  log = log_from();
  passes(1000);
  CHECK(!log_has(log, "fb: ") && !log_has(log, "reads in the last minute"),
        "none of them again before the minute is over");
  g_mirror.fd = -1;
  g_mirror.xruns = 0;
}

static void the_ring(void) {
  struct stat before, after;
  deck_plays();
  passes_until(looked_at_ring, 100);
  const int apart = passes_until(looked_at_ring, 100);
  stat("ring", &before);
  passes(500);
  stat("ring", &after);
  CHECK(apart == 21 && after.st_size > before.st_size,
        "the jog's display every 42 ms, and it turns while the deck plays (%d passes, %lld bytes in a second)", apart,
        (long long)(after.st_size - before.st_size));
}

static void the_track_and_the_network(void) {
  long log = log_from();
  A->dk.deck->clk.ended = 1;
  passes(1);
  CHECK(!A->dk.deck->clk.ended && log_has(log, "end of track (play mode SINGLE)") == 1, "the track's end is seen to");
  A->net.was_playing = 77;
  passes(1);
  CHECK(A->net.was_playing == 0 || A->net.was_playing == 1,
        "the network step, and the sync in it, comes with each pass");
  log = log_from();
  A->lnk.lj.st = LJ_FAIL;
  A->lnk.lj.why = LJ_WHY_USER;
  A->lnk.lj.msg = "LINK: BAD LIBRARY";
  A->lnk.ljob.running = 1;
  mdj_job_done(&A->lnk.ljob);
  passes(1);
  CHECK(!A->lnk.ljob.running && log_has(log, "toast: LINK: BAD LIBRARY") == 1,
        "a LINK job that has ended is taken over");
}

static void the_stick(void) {
  passes(1100);
  CHECK(!A->usb.stick_present && !g_mounts, "no stick: nothing is mounted");
  stick_is(1);
  const int came = passes_until(mounted, 600);
  CHECK(came > 0 && came <= 501 && A->usb.stick_present && A->usb.km_read,
        "a stick that is put in is found within a second");
  long log = log_from();
  g_mounted = 0;
  const int first = passes_until(mounted, 600);
  g_mounted = 0;
  const int apart = passes_until(mounted, 600);
  CHECK(first == 501 && apart == 501 && log_has(log, "mounted again") == 2,
        "its mount gone, it is mounted again, and that is looked at every second (%d, %d passes)", first, apart);
  /* where nobody can tell whether the mount is there, no second one is laid over it */
  const int mounts = g_mounts;
  g_no_stat = 1;
  passes(1100);
  g_no_stat = 0;
  CHECK(g_mounts == mounts, "the stick's folder cannot be asked: it is not mounted again (%d)", g_mounts - mounts);
  /* a stick without a library is asked for one every second: it can be a file that could not be read */
  g_lib_looks = 0;
  passes(2510);
  CHECK(g_lib_looks >= 5 && g_lib_looks <= 12, "a stick without a library is looked at again every second (%d)",
        g_lib_looks);
  /* the stick's settings are written about 2 s after a change */
  A->cfg.set.zoom_i = (A->cfg.set.zoom_i + 1) % MDJ_ZOOM_N;
  mdj_settings_touch(&A->cfg.set, g_now);
  unlink("settings.txt");
  passes(1000);
  const int early = there("settings.txt");
  passes(2);
  CHECK(!early && there("settings.txt") && !A->cfg.set.dirty, "a changed setting is written 2 s later, not before");
  /* a cue point that has changed: the write-back, which is off for a track that the stick does not hold, is asked */
  log = log_from();
  app_mx_lock(&A->dk.mx);
  mdj_mem_store(A->dk.deck);
  app_mx_unlock(&A->dk.mx);
  passes(700);
  const int soon = log_has(log, "cues: not written");
  passes(700);
  CHECK(!soon && log_has(log, "cues: not written") == 1, "a changed cue point 1.5 s after the change");
  /* (that is looked at with every 16th frame) */
  passes_until(first_of_16, 400);
  A->dk.deck->cue_gen++;
  passes(280);
  const int not_yet = A->trk.seen_gen != A->dk.deck->cue_gen;
  passes(60);
  CHECK(not_yet && A->trk.seen_gen == A->dk.deck->cue_gen,
        "with every 16th frame the player looks whether they have changed");
  passes(1200);
  /* the log is cut at 1 MB */
  static char line[1000];
  memset(line, 'x', sizeof line - 2);
  line[sizeof line - 2] = '\n';
  for (int n = 0; n < 1100; n++)
    fputs(line, stderr);
  const long full = log_from();
  passes(600);
  CHECK(full > 1 << 20 && log_from() < 10000 && log_has(0, "log: more than 1048576 bytes in this run: truncated") == 1,
        "the log of more than 1 MB is cut (%ld bytes, then %ld)", full, log_from());
}

/* The deck without its stick plays on with what is decoded, and is paused when that has run out */
static void the_deck_without_it(void) {
  mdj_deck_t *d = A->dk.deck;
  deck_plays();
  A->dec.win.underruns++;
  passes(5);
  CHECK(d->clk.playing, "an underrun with the stick in does not stop the deck");
  long log = log_from();
  stick_is(0);
  const int went = passes_until(stick_out, 600);
  passes(100);
  CHECK(went > 0 && went <= 501 && log_has(log, "toast: USB REMOVED") == 1 && d->clk.playing,
        "a stick that is pulled is noticed within a second, and the deck plays on");
  A->trk.track_remote = 1;
  A->dec.win.underruns++;
  passes(5);
  CHECK(d->clk.playing, "a track of the other player's has nothing to do with our stick");
  A->trk.track_remote = 0;
  d->ramp_dir = -1; /* (PAUSE has just been pressed: the platter brakes) */
  d->ramp_q16 = 30000;
  g_silent = 1;
  passes(1);
  g_silent = 0;
  CHECK(!d->clk.playing && !d->ramp_dir && d->ramp_q16 == 65536,
        "it is paused once its sound has run out, and nothing of a brake stays");
  CHECK(A->ui.toast_until_ms == app_ui_ms(A) - 2 + 2500, "in the pass's own time, before it rests");
  passes(100);
  CHECK(log_has(log, "toast: USB REMOVED: PAUSED") == 1, "and the screen says so, once");
  deck_plays();
  A->dec.win.underruns++;
  d->slip_paused = 1; /* (a hot cue held in SLIP PAUSE plays, and the platter brakes) */
  d->ramp_dir = -1;
  d->ramp_q16 = 40000;
  d->stut = 0;
  g_silent = 1;
  passes(1);
  g_silent = 0;
  CHECK(!d->clk.playing && !d->ramp_dir && d->ramp_q16 == 65536 && !d->stut && d->slip_paused,
        "in SLIP PAUSE its brake ends with it too, and it stands silent there");
  d->slip_paused = 0;
  A->usb.under_at_gone = A->dec.win.underruns;
}

static void the_flag_files(void) {
  long log = log_from();
  g_flag_looks = 0;
  passes(500);
  CHECK(g_flag_looks == 10, "the flag files in /tmp are looked at ten times a second (%d)", g_flag_looks);
  put("tmp_jogrec", "");
  passes(51);
  unlink("tmp_jogrec");
  passes(51);
  CHECK(log_has(log, "jogrec: recording") == 1 && log_has(log, "jogrec: the flag is gone") == 1 &&
            there("tmp_jogrec.bin"),
        "the jog's recorder begins and ends with its flag");
  /* the per-frame record: a record for each frame, and one a second of the threads' counts */
  behind_a_frame();
  put("tmp_framerec", "");
  passes_until(looked_at_ring, 100);
  passes(51);
  const int from = (int)A->ui.fb.flips;
  const uint32_t had = A->rec.fr.n;
  passes(1000);
  const int frames = (int)A->ui.fb.flips - from, records = (int)(A->rec.fr.n - had);
  unlink("tmp_framerec");
  passes(51);
  CHECK(frames > 40 && records >= frames && records <= frames + 3 && log_has(log, "framerec: the flag is gone") == 1 &&
            there("tmp_framerec.bin"),
        "the per-frame record has each frame in it, and begins and ends with its flag (%d records, %d frames)", records,
        frames);
}

static void the_heart(void) {
  passes(10);
  unlink("heartbeat");
  const int first = passes_until(heart_beats, 600);
  unlink("heartbeat");
  const int apart = passes_until(heart_beats, 600);
  CHECK(first > 0 && apart == 500, "the heartbeat's file is made anew every second (%d passes)", apart);
}

static void the_sound(void) {
  long log = log_from();
  A->au.au_periods_now = 4;
  A->au.au_xrun_seq++;
  passes(1);
  CHECK(A->au.au_periods_want == 5 && log_has(log, "stepping the buffer up to 256 x 5") == 1,
        "after an underrun a longer buffer is asked for");
  A->au.au_periods_want = 0;
  A->cfg.set.dirty = 0;
  MDJ_STORE(A->au.au_lost, 1);
  passes(5000);
  CHECK(!strcmp(A->ui.toast, "NO SOUND: OUTPUT FAILED, TRYING AGAIN") && A->ui.toast_until_ms > app_ui_ms(A) &&
            log_has(log, "toast: NO SOUND") == 1,
        "no sound: the screen says so for as long as it lasts");
  MDJ_STORE(A->au.au_lost, 0);
  passes(1);
  CHECK(!strcmp(A->ui.toast, "SOUND IS BACK"), "and when it is back");
  /* what the audio thread says, and two things that are said for others */
  g_au_self = pthread_self();
  g_au_self_set = 1;
  app_au_say("audio: a line of the audio thread's\n");
  g_au_self_set = 0;
  const int waits = !log_has(log, "a line of the audio thread's");
  passes(1);
  CHECK(waits && log_has(log, "a line of the audio thread's") == 1, "the audio thread's lines are printed for it");
  MDJ_STORE(g_au_fifo, -EPERM);
  passes(3);
  CHECK(log_has(log, "audio: SCHED_FIFO 50 refused") == 1, "that it was refused its priority is said, once");
  MDJ_STORE(g_rdt_unsaid, MDJ_LOAD(g_rdt_unsaid) + 3);
  passes(3);
  CHECK(log_has(log, "reader: 3 line(s) said on the 1 ms reader's thread") == 1,
        "what the reader did not print is counted, once");
}

static void the_decoder(void) {
  const uint32_t base = A->dec.win.base, want = A->dec.win.want;
  app_mx_lock(&A->dk.mx);
  A->dk.deck->clk.playing = 0;
  app_mx_unlock(&A->dk.mx);
  A->dec.dprio.tid = 4711;
  A->dec.dprio.urgent = 0;
  A->dec.dprio.kicks_seen = A->dec.dprio.kicks;
  g_prio.n = 0;
  g_silent = 1;
  MDJ_STORE(A->dec.dec_run, 1);
  passes(1);
  const int calm = g_prio.n;
  A->dec.win.base = 1000; /* (the playhead stands where nothing is decoded) */
  A->dec.win.want = 0;
  MDJ_STORE(A->dec.dec_run, 0);
  passes(1);
  const int no_thread = g_prio.n;
  MDJ_STORE(A->dec.dec_run, 1);
  passes(1);
  CHECK(!calm && !no_thread && g_prio.n == 1 && g_prio.tid == 4711 && g_prio.nice == MDJ_DEC_NICE_URGENT,
        "a decoder that has to hurry is raised at once; not one that need not, and none that does not run (%d, %d, %d)",
        calm, no_thread, g_prio.n);
  g_silent = 0;
  MDJ_STORE(A->dec.dec_run, 0);
  A->dec.dprio.tid = 0;
  A->dec.win.base = base;
  A->dec.win.want = want;
}

/* a unit without a screen, and a deck without a track: the pass has less to do, and does no harm */
static void with_less(void) {
  A->ui.have_fb = 0;
  const uint32_t flips = A->ui.fb.flips;
  passes(100);
  CHECK(A->ui.fb.flips == flips, "without a screen nothing is drawn");
  A->ui.have_fb = 1;
  app_unload(A);
  A->usb.stick_present = 0;
  A->dec.win.underruns = A->usb.under_at_gone + 1;
  passes(100);
  CHECK(!A->dk.deck && A->ui.fb.flips != flips, "an empty deck is not asked whether it plays");
  A->dec.win.underruns = 0;
  second_buffer(1);
  refused();
  CHECK(g_waits == 2 && g_wait_first, "an empty deck stands: the refresh may be measured");
  second_buffer(0);
}

/* The simulator's own judge of the sound (app_sim_compare; tests/soak_run.py lives by it): what the deck plays plainly
 * is the track, sample for sample. A hot cue held in SLIP is over by itself after four beats, in the middle of a block:
 * its edge begins there, and no frame from there on is the track's. How many blocks does the judge find wrong when the
 * track that it knows is another than the deck's, in this one frame? */
enum { RATE = 44100, HOT_CUE = 2 * RATE, ITS_EDGE = HOT_CUE + 2 * RATE - MDJ_SEAM };

static int the_judge(int frame) {
  enum { N = 16 * RATE };

  static int16_t track[N * 2], known[N * 2];
  for (int i = 0; i < N * 2; i++)
    known[i] = track[i] = (int16_t)(i * 7919 % 20001 - 10000);
  known[frame * 2] ^= 1;
  mdj_beat_t beat = {1, 12000, 1};
  static mdj_deck_t d;
  mdj_deck_t *const his = A->dk.deck;
  app_session_t s;
  memset(&s, 0, sizeof s);
  s.block = 256;
  s.ref = known;
  s.ref_n = N;
  s.out = fopen("/dev/null", "wb");
  mdj_deck_init(&d, track, N, RATE, (mdj_grid_t){&beat, 1});
  mdj_deck_seek(&d, 10 * RATE + 100);
  d.clk.playing = 1;
  d.hot[0] = HOT_CUE;
  mdj_slip_set(&d, 1);
  A->dk.deck = &d;
  for (int i = 0; s.out && i < 3 * RATE / 256; i++) {
    if (i == 40)
      mdj_hot_press(&d, 0, 0);
    app_sim_render(A, &s);
  }
  A->dk.deck = his;
  const int back = !d.slipping;
  mdj_deck_free(&d);
  if (s.out)
    fclose(s.out);
  return back ? s.ref_bad : -1;
}

static void the_self_check(void) {
  const int none = the_judge(0), last = the_judge(ITS_EDGE - 1), edge = the_judge(ITS_EDGE); /* (0: never played) */
  CHECK(
      !none && last == 1 && !edge,
      "a cue held in SLIP is over in the middle of a block: the simulator's self-check goes to its edge, to the frame (%d, %d, %d)",
      none, last, edge);
}

static void the_lock(void) {
  CHECK(!g_held && g_waits && g_mounts,
        "the deck lock is free wherever a pass waits: its rest, the refresh, the stick's mount (%d)", g_held);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    printf("usage: pass_test WORK\n");
    return 99;
  }
  char from[300];
  if (!test_begins(argv[1], from))
    return 99;
  if (!begin(from)) {
    CHECK(0, "the track did not load");
    return verdict();
  }
  passes(10);
  the_rest();
  the_keys();
  the_screen();
  the_refresh();
  a_slow_frame();
  every_minute();
  the_ring();
  the_track_and_the_network();
  the_flag_files();
  the_heart();
  the_stick();
  the_deck_without_it();
  the_sound();
  the_decoder();
  the_self_check();
  with_less();
  the_lock();
  return verdict();
}
