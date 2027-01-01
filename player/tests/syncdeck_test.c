/* syncdeck_test — a synced deck as the DJ meets it: brought onto the beat, started, nudged, looked at. Its measure is
 * the CDJ-2000NXS2, as it was measured (FINDINGS Addendum 107 §2; DECISIONS Q309, Q311, Q312); before that Addendum 100
 * §9 and DECISIONS Q297.
 *
 * The same two units as tests/syncclock_test.c, the player's own code on both (tests/two_units.h). What is heard is
 * measured at the DAC, what is seen is read back from the pixels app_draw made. The parts, each a name:
 *   sync      SYNC on a deck that plays: a skip to the nearest beat, and the master's tempo, at once; by a mixer too;
 *             just after a jump of the master's
 *   spin      what a spin-up costs, by the deck's own render
 *   play      PLAY: never from before the place where the deck stands. It waits in silence for the beat and starts
 *             there, or starts at once, so much further on; around a jump of the master's; the next track by itself,
 *             from its very first frame; the last bit of a track, and a loop that lies there
 *   stop      PLAY pressed while PAUSE still brakes the deck
 *   first     PLAY from the very start of a track
 *   waiting   what the DJ does while the deck waits, and what becomes of his PLAY: the jog, a hand on the platter,
 *             RELOOP, BEAT JUMP, TRACK SEARCH back, CALL, CUE, a hot cue, SYNC, PLAY again, another track; a loop
 *             there, with SLIP and without
 *   before    PLAY from before a track's first beat, wherever that lies in the file: on the beat too
 *   back      TRACK SEARCH back to the start of the track: a deck that plays goes on from there, on the beat; one the
 *             DJ has stopped stands, though PAUSE may still brake it, or a CUE preview sound. That, and SEARCH, while
 *             the deck still spins up
 *   range     how far SYNC follows the master's tempo: past the fader's range, to just under +100 %; from there on the
 *             deck stands, steady, and says so. SYNC off beyond the fader's range, and the fader gets it back
 *   start     a deck that stands, started by a hot cue: in SYNC as by PLAY, with QUANTIZE and without; without SYNC at
 *             once. By RELOOP: it never waits
 *   jumps     a hot cue on a deck that plays, BEAT JUMP: which end the lining up, and which do not
 *   preview   CUE held: at the master's tempo, its beat let be; PLAY that keeps it going brings it onto the beat at
 *             once
 *   hand      a hand on the platter, a scratch, a backspin and its coast, a short touch, REV: on the beat as soon as
 *             the deck runs by itself again. With SLIP it comes back where the track would have been. SEARCH let go: as
 *             with PLAY
 *   loop      a loop of uneven length, one that a halving without QUANTIZE has put beside the beat, one in which the
 *             master's beat jumps: left alone while it runs, on the beat as it is left; loops of whole beats: on the
 *             beat in them; SYNC in such a one
 *   active    a loop that begins by itself (ACTIVE LOOP) and is left does not begin again because BEAT SYNC puts the
 *             deck back before it; when the DJ does, it does. PLAY from just before one begins it, wherever that start
 *             lands
 *   late      the master gives no beat as our deck is started, and does long after: nothing skips out of the blue, the
 *             deck slides
 *   window    all that with the track read from a file through the player's own window of decoded sound: no hole, also
 *             just after a jump to a far hot cue, to a far loop, and as SLIP brings the deck back from afar
 *   slip      a loop or REV set in pause with SLIP on, and out of it again; a hot cue held in SLIP PAUSE, or in a pause
 *             in CDJ mode, and let go: on the beat each time
 *   nudge     a nudge stays (BPM SYNC): by PITCH BEND, by the jog; through PLAY, a new track, a hot cue, a loop, the
 *             master's jump and another master. SYNC switches off, and on again it lines the deck up; a mixer's SYNC
 *             does at once; a scratch is no nudge
 *   beats     a track without beats: its own fader's tempo, the fader works, the message, the lamp and the word; the
 *             next track is in SYNC by itself
 *   flags     what our status says of our beat; while the deck waits for the beat it plays, to the network and to the
 *             DJ; a scratch on our MASTER deck does not give MASTER away
 *   master    our deck gives MASTER to another player, its SYNC on: it skips onto that one's beat. The lamp of SYNC on
 *             the MASTER deck
 *   leave     SYNC off: the deck stays at the tempo it matched
 *   reader    the keys the 1 ms reader acts on by itself read nothing of the sync that is the main loop's
 *   screen    the deck shows the master's BPM and the match, and they stand still; every BPM and percentage to the
 *             nearest hundredth
 *   words     BPM SYNC and the messages of the sync, each in full wherever it can show
 *   both      SYNC and QUANTIZE together (DECISIONS Q309, Q310): a hot cue that waits, and SYNC, PLAY and CUE pressed
 *             meanwhile, or the master's beat jumping; one after a nudge; a halved loop, in it and as it is left; SLIP.
 *             The deck never leaves the master's beat by it. And one out of a loop that runs beside the beat: it is not
 *             torn
 *
 *   syncdeck_test WORK_DIR          every part (the player's log goes to WORK_DIR/syncdeck.log)
 *   syncdeck_test WORK_DIR PART     one of them
 * It prints a line a check; the exit code is 1 when one fails.
 *
 * Every start is tried in CDJ mode and in VINYL mode, the player's default, with the START TIME knob fully left, a
 * little, where the owner's unit had it, and far (START), and with MASTER TEMPO. Without VINYL mode this test did not
 * see that a deck which spins up was never on the beat (FINDINGS Addendum 100 §16). */
#include "two_units.h"

typedef struct {
  const char *what;
  int vinyl;
  double start_ms;
  int keylock;
} start_t;

static const start_t START[] = {
    {"CDJ mode", 0, 465, 0}, /* (the knob stands there all the same: CDJ mode has no spin-up) */
    {"VINYL, no START time", 1, 0, 0},
    {"VINYL, START 60 ms", 1, 60, 0},
    {"VINYL, START 465 ms", 1, 465, 0},
    {"VINYL, START 1,000 ms", 1, 1000, 0},
    {"CDJ mode, MASTER TEMPO", 0, 0, 1},
    {"VINYL, START 465 ms, MASTER TEMPO", 1, 465, 1},
};

enum { STARTS = 5, WITH_KEYLOCK = (int)(sizeof START / sizeof START[0]) }; /* (the first five without MASTER TEMPO) */

static const double PAIR[3][2] = {{80, 84}, {126, 124}, {174, 170}}; /* BPM: the master's, the follower's track */

static tu_cfg_t starting(const start_t *how) {
  tu_cfg_t c = tu_defaults();
  c.vinyl = how->vinyl;
  c.start_ms = how->start_ms;
  c.keylock = how->keylock;
  return c;
}

/* how long PLAY takes to full speed, s */
static double spins_up(void) {
  return TU[1].deck.vinyl ? tu_c.start_ms / 1000 : 0;
}

static double now_s(void) {
  return tu_now / 1e6;
}

static double beat_s(void) {
  return 60 / tu_c.bpm[0];
}

/* what is rendered now is heard so long after: the queue, and the period in hand. And a key pressed now can come upon a
 * unit that draws its screen, for BUSY_S more */
#define QUEUE_S 0.028
#define BUSY_S  0.036
#define ON_BEAT 5.0 /* ms: the measure of "on the beat" (the CDJ's own spread is some 8) */

static void wait_s(double seconds) {
  tu_run(now_s() + seconds);
}

/* waits until that is so, looking every half millisecond; three seconds at most, for a deck with a fault in it may
 * never come there */
#define WAIT_UNTIL(is_so)                 \
  do {                                    \
    const double give_up = now_s() + 3;   \
    while (!(is_so) && now_s() < give_up) \
      wait_s(0.0005);                     \
  } while (0)

/* when a key pressed now reaches the follower's deck: at once, or when the pass is over that it is in the middle of */
static double key_time(void) {
  return fmax(now_s(), TU[1].t / 1e6);
}

/* the follower's steady place against the master's beat, ms: a sync has one, some tenths of a millisecond behind */
static double steady_place(double seconds) {
  double from = now_s();
  wait_s(seconds);
  return tu_figures(from, now_s()).mean_ms;
}

/* a key let go */
static void key_up(int unit, int key) {
  tu_unit_t *u = &TU[unit];
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  act_key(u->a, key, 0, 0);
  pthread_mutex_unlock(&u->a->dk.mx);
}

/* the passes of the follower's main loop, and how many of them found its tempo not the match to the last bit: something
 * pulled it. (With MASTER TEMPO the tempo heard is known to whole frames only) */
static int64_t passes, pulled;

static void look_tempo(tu_unit_t *u) {
  if (u->id != 1)
    return;
  passes++;
  pulled += u->deck.clk.pitch_q16 != u->a->net.sync.target_q16;
}

static void watch_tempo(void) {
  passes = pulled = 0;
  tu_after_pass = look_tempo;
}

/* What the sync believes of our beat, in every pass in which it judges it, held against what is heard then; and it
 * judges it only once the place is heard that it has put the deck to, so that it never finds it far off. (A look or two
 * too early would bend nothing by themselves, for a slide wants 50 ms of them; but SYNC's light and the log's figures
 * come from them) */
static int looks, looks_wrong, looks_far;
static double looks_worst;

static void look_at_beat(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  if (u->id != 1 || !s->sync || s->master || !s->driving || !s->err_known)
    return;
  const double known = fmin(((double)TU[0].playing + 1) * TU[0].period_us, ((double)u->playing + 1) * u->period_us) - 1;
  double heard = 0;
  looks++;
  if (!tu_apart(fmin(u->t, known), &heard)) {
    /* (the pass may be some microseconds ahead of the period that begins now) */
    looks_wrong++;
    return;
  }
  const double off = fabs(tu_wrap(s->err_q16 / 65536.0 - heard / 1000 * tu_c.bpm[0] / 60)) * 60000 / tu_c.bpm[0];
  looks_worst = fmax(looks_worst, off);
  looks_wrong += off > 4;
  looks_far += fabs(heard) > 30;
}

static void watch_beat(void) {
  tu_after_pass = look_at_beat;
}

static void beat_was_right(void) {
  CHECK(
      looks > 2000 && !looks_wrong && !looks_far,
      "... whenever the sync judged our beat, it was what is heard, within %.1f ms (%d of %d looks not), and never the place before the skip (%d)",
      looks_worst, looks_wrong, looks, looks_far);
  looks = looks_wrong = looks_far = 0;
  looks_worst = 0;
}

/* the frame the follower's deck is heard to give next */
static double deck_at(const tu_unit_t *u) {
  return tu_heard_frame(&u->deck);
}

/* waits until the follower slides; 0: not within four seconds */
static int slide_begins(tu_unit_t *u) {
  const double from = now_s();
  tu_cur = u;
  while (u->a->net.sync.slide_end_us <= app_true_us(u->a, tu_kernel_us(u, u->t))) {
    if (now_s() - from > 4)
      return 0;
    wait_s(0.005);
  }
  return 1;
}

/* ---------- the screen ---------- */
#define SW 480
#define SH 272
static uint16_t shot_mem[SW * SH], want_mem[SW * SH];
static mdj_fb_t shot, want;

static void screens_init(void) {
  mdj_fb_t *f[2] = {&shot, &want};
  uint16_t *mem[2] = {shot_mem, want_mem};
  for (int i = 0; i < 2; i++) {
    memset(f[i], 0, sizeof *f[i]);
    f[i]->w = SW;
    f[i]->h = SH;
    f[i]->bpp = 16;
    f[i]->stride = SW * 2;
    f[i]->pages = 1;
    f[i]->len = SW * SH * 2;
    f[i]->mem = (uint8_t *)mem[i];
    f[i]->fd = -1;
  }
}

static void draw(int unit) {
  tu_cur = &TU[unit];
  app_draw(TU[unit].a, &shot);
}

/* does the picture show exactly this text here: drawn alone on that ground, are all the pixels of its box the
 * picture's? */
static int shows(const mdj_font_t *F, int x, int y, const char *text, uint16_t colour, uint16_t ground) {
  int w = mdj_fb_textw(F, text), h = F->h;
  if (x < 0 || x + w > SW || y + h > SH)
    return 0;
  mdj_fb_fill(&want, x, y, w, h, ground);
  mdj_fb_print(&want, F, x, y, text, colour, 0);
  for (int r = y; r < y + h; r++)
    if (memcmp(&shot_mem[r * SW + x], &want_mem[r * SW + x], (size_t)w * 2))
      return 0;
  return 1;
}

#define GROUND mdj_rgb565(6, 6, 10)
#define AMBER  mdj_rgb565(255, 180, 0)

/* the master's part of a beat now, 0 to 1. (For up to a millisecond after a period has begun nobody has noted it yet:
 * then reckoned on from the one before) */
static double master_part(void) {
  double frame = 0, speed = 0;
  for (double ago = 0; ago < 2000; ago += 100)
    if (tu_at_dac(&TU[0], tu_now - ago, &frame, &speed)) {
      const double beats = tu_in_beats(&TU[0], frame + speed * ago);
      return beats - floor(beats);
    }
  return 0;
}

/* ---------- sync ---------- */
/* how far the follower's tempo was off the master's at most between two moments, % (the skip's own period is no tempo:
 * a second after it, hence) */
static double bent(double from, double to) {
  return tu_figures(from, to).off;
}

/* the deck is put somewhere else in its beat, SYNC off; `wait` s later SYNC goes on. What was heard of it in the next
 * `seconds` */
static tu_gave_t sync_on(double wait, double seconds, int by_mixer, double *at) {
  wait_s(wait);
  *at = now_s();
  if (by_mixer) {
    uint8_t o[64];
    int len = mdj_pl_enc_sync_ctl(o, "DJM-2000nexus", 0x21, MDJ_PL_SYNC_ON);
    tu_put(1, 1, o, len, tu_now, 0);
  } else
    tu_key(1, K_SYNC);
  wait_s(seconds);
  return tu_gave(*at, now_s() - 0.1, *at + 0.12);
}

static void sync_pressed(const double *pair, const start_t *how) {
  tu_cfg_t c = starting(how);
  c.bpm[0] = pair[0];
  c.bpm[1] = pair[1];
  tu_begin(&c);
  watch_beat();
  tu_run(30);
  double out = 0, most = 0, silent = 0, sweeps = 0, first_tempo = 0;
  int n = 12, by[2] = {0, 0};
  long log = ftell(stderr);
  for (int i = 0; i < n; i++) {
    double at = 0;
    tu_key(1, K_SYNC);
    wait_s(0.2);
    tu_jump(1, (i - 5.4) * 0.09); /* 0.49 beat behind to 0.5 ahead */
    tu_gave_t h = sync_on(0.3 + 0.42 * late_chance(4, 20, (uint64_t)i), 1.7, i % 4 == 3, &at);
    out = fmax(out, h.out);
    most = fmax(most, h.most);
    silent = fmax(silent, h.silent);
    sweeps = fmax(sweeps, bent(at + 0.15, now_s() - 0.1));
    first_tempo = fmax(first_tempo, fabs((double)TU[1].a->net.sync.target_q16 / 65536 * pair[1] / pair[0] - 1) * 100);
    by[i % 4 == 3] += TU[1].a->net.sync.sync && TU[1].a->net.sync.locked;
  }
  int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      out < 0.085 && most < ON_BEAT && !silent && skips == n && by[0] == 9 && by[1] == 3,
      "%s, a %.0f BPM track behind %.0f, SYNC pressed at twelve places off the beat, three times by a mixer: one skip each (%d), on the beat %.0f ms after the key at most, %.1f ms off after that; no hole",
      how->what, pair[1], pair[0], skips, out * 1000, most);
  CHECK(sweeps < 1.6 && first_tempo < 0.01, "... with the master's tempo, and no bend for it: %.2f %% off it at most",
        sweeps);
  tu_after_pass = 0;
  tu_end();
}

/* the master's beat jumps while SYNC is off, and SYNC is pressed so long after */
static void sync_after_a_jump(void) {
  static const double AFTER[6] = {0.05, 0.1, 0.3, 0.6, 1.0, 1.6};
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(40);
  double out = 0, soon = 0, sweeps = 0;
  for (int i = 0; i < 18; i++) {
    double at = 0;
    tu_key(1, K_SYNC);
    wait_s(0.5 + 0.42 * late_chance(4, 21, (uint64_t)i));
    tu_jump(0, (i % 2 ? -1 : 1) * (0.1 + 0.02 * i));
    tu_gave_t h = sync_on(AFTER[i % 6], 4, 0, &at);
    if (AFTER[i % 6] >= 1)
      soon = fmax(soon, h.out);
    else
      out = fmax(out, h.out);
    sweeps = fmax(sweeps, bent(at + 1.2, now_s() - 0.1));
  }
  CHECK(soon < 0.085,
        "SYNC 1.0 and 1.6 s after a jump of the master's beat: on the new beat at once (%.0f ms after the key at most)",
        soon * 1000);
  CHECK(
      out < 1 && sweeps < 1.6,
      "... 0.05 to 0.6 s after it, before two packets have told of it: on the new beat within %.2f s, by a second skip and no bend (%.2f %%)",
      out, sweeps);
  tu_end();
}

static void part_sync(void) {
  static const int HOW[3][2] = {{0, 6}, {3, 5}, {0, 6}}; /* CDJ mode and VINYL, with MASTER TEMPO and without */
  for (int p = 0; p < 3; p++)
    for (int k = 0; k < 2; k++)
      sync_pressed(PAIR[p], &START[HOW[p][k]]);
  beat_was_right();
  sync_after_a_jump();
}

/* ---------- spin ---------- */
/* What a spin-up costs, by the deck's own render: two decks from one place, one with its tempo at once and one that
 * spins up, rendered until well after; how far apart they are heard then, against mdj_ramp_cost. At every sample rate,
 * with MASTER TEMPO and KEY SHIFT and without, from a standstill and out of PAUSE's brake */
static double spin_apart(int rate, double tempo, int keylock, int key, double start_ms, int from_q16) {
  static int16_t out[TU_PERIOD * 2];
  static mdj_deck_t d[2];
  double heard[2] = {0, 0}, cost = 0;
  for (int i = 0; i < 2; i++) {
    mdj_deck_init(&d[i], tu_zeros, TU_TRACK_FRAMES, (uint32_t)rate, TU[1].deck.grid);
    d[i].vinyl = 1;
    d[i].start_frames = (int)(start_ms * 44.1);
    d[i].clk.pitch_q16 = (int32_t)lround(tempo * 65536);
    mdj_clock_update_rate(&d[i].clk);
    d[i].master_tempo = keylock;
    d[i].key_shift = key;
    mdj_deck_seek(&d[i], (uint32_t)rate * 20u);
    d[i].clk.playing = 1;
    if (i) {
      d[i].ramp_q16 = from_q16;
      d[i].ramp_dir = 1;
      cost = (double)mdj_ramp_cost(&d[i]);
    }
    for (int64_t n = 0; n < (int64_t)((start_ms + 1000) * 44.1); n += TU_PERIOD)
      mdj_deck_render(&d[i], out, TU_PERIOD);
    heard[i] = (double)mdj_deck_heard_pos(&d[i]);
    mdj_deck_free(&d[i]);
  }
  return (heard[0] - heard[1] - cost) * 1000 / rate;
}

static void part_spin(void) {
  static const int RATE[4] = {44100, 48000, 96000, 192000};
  static const double TEMPO[3] = {1, 0.94, 1.16}, LONG_MS[6] = {0, 7, 60, 465, 1000, 4000};
  tu_cfg_t c = tu_defaults();
  tu_start(&c);
  double plain = 0, stretched = 0;
  int n = 0, stretches = 0;
  for (int r = 0; r < 4; r++)
    for (int t = 0; t < 3; t++)
      for (int m = 0; m < 6; m++)
        for (int from = 0; from < 65536; from += 30000)
          for (int k = 0; k < 4; k++) {
            int keylock = k == 1 || k == 3, key = k >= 2 ? (k == 2 ? 3 : -5) : 0;
            /* (the stretcher is slow: some of them) */
            if (k && (r % 2 || !t || m < 2 || m == 5 || from == 60000))
              continue;
            double off = fabs(spin_apart(RATE[r], TEMPO[t], keylock, key, LONG_MS[m], from));
            if (k)
              stretched = fmax(stretched, off);
            else
              plain = fmax(plain, off);
            n++;
            stretches += k > 0;
          }
  CHECK(
      n - stretches == 216 && plain < 0.1,
      "a spin-up of 0 to 4 s, at four sample rates and three tempos, from a standstill and out of a brake: it costs what the deck says, within %.3f ms (%d cases)",
      plain, n - stretches);
  CHECK(stretches == 72 && stretched < 0.5, "... with MASTER TEMPO, KEY SHIFT and both: within %.2f ms (%d cases)",
        stretched, stretches);
  tu_end();
}

/* ---------- play ---------- */
/* PLAY now on a deck that stands: what became of it */
typedef struct {
  int waits;     /* it stands for the beat first */
  double begins; /* the first sound, s after the key; */
  double moved; /* ... and how far that is from the place where the deck stood, beats of its track (0: exactly there) */
  double off; /* how far it is off the beat at most from there on, or from when it has its tempo; ms (999: no sound) */
  double settled; /* that moment */
  int skips;      /* the skips after it: a start that was aimed needs none */
} played_t;

static played_t play_now(double seconds) {
  tu_unit_t *u = &TU[1];
  const long log = ftell(stderr);
  const double place = tu_heard_frame(&u->deck), at = now_s();
  played_t p;
  tu_key(1, K_PLAY);
  p.waits = !u->deck.clk.playing;
  const double spins = u->deck.ramp_dir > 0 || u->deck.quiet_start == MDJ_QUIET_SPIN ? tu_c.start_ms / 1000 : 0;
  wait_s(seconds + beat_s() / 2 + spins);
  tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18);
  p.begins = QUEUE_S + h.first;
  p.moved = (h.frame - place) / u->beat_frames;
  p.settled = at + p.begins + (spins ? spins + 0.012 : 0);
  /* (the stretcher's look-ahead: in a spin-up nobody can say what is heard) */
  if (spins && u->deck.master_tempo)
    p.settled += 0.1;
  p.off = h.first < 0 ? 999 : tu_gave(p.settled, now_s() - 0.1, p.settled).most;
  p.skips = log_count(log, "sync: on the beat of", "skipped");
  return p;
}

/* the most and the least of many PLAYs */
typedef struct {
  int n, waits, on, skips;
  double least_moved, most_moved, longest, at_once, off;
} plays_t;

static void take(plays_t *t, played_t p) {
  t->n++;
  t->waits += p.waits;
  t->skips += p.skips;
  if (p.waits)
    t->longest = fmax(t->longest, p.begins);
  else {
    t->on += p.moved > 1e-4;
    t->at_once = fmax(t->at_once, p.begins);
  }
  t->least_moved = fmin(t->least_moved, p.moved);
  t->most_moved = fmax(t->most_moved, p.moved);
  t->off = fmax(t->off, p.off);
  /* (one that waited starts where it stood, to the frame) */
  if (p.waits && fabs(p.moved) > 1e-4)
    t->least_moved = -99;
}

/* never from before its place; half a beat of silence at most, or half a beat further on; and right from the first */
static int as_a_cdj(const plays_t *t) {
  return !t->skips && t->least_moved > -1e-4 && t->most_moved < 0.505 && t->longest < beat_s() / 2 + QUEUE_S + BUSY_S &&
         t->at_once < QUEUE_S + BUSY_S && t->off < ON_BEAT;
}

static void plays(const start_t *how, const double *pair) {
  tu_cfg_t c = starting(how);
  c.bpm[0] = pair[0];
  c.bpm[1] = pair[1];
  tu_begin(&c);
  tu_run(45);
  plays_t t = {0};
  for (int i = 0; i < 24; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.5 + 0.75 * late_chance(4, 1, (uint64_t)i));
    take(&t, play_now(1.2));
  }
  CHECK(
      as_a_cdj(&t) && t.waits > 4 && t.on > 4,
      "%s, %.0f BPM behind %.0f: 24 PLAYs at any moment: %d wait, %.0f ms at most, and start where they stood; %d start at once, up to %.2f beat further on; none from before its place; %.1f ms off the beat at most",
      how->what, pair[1], pair[0], t.waits, (t.longest - QUEUE_S) * 1000, t.on, t.most_moved, t.off);
  tu_end();
}

/* a deck that stands just in phase with the master: what is started now is heard a buffer later, so it is behind all
 * the same */
static void plays_in_phase(const start_t *how) {
  tu_cfg_t c = starting(how);
  tu_begin(&c);
  tu_run(45);
  plays_t t = {0};
  for (int i = 0; i < 8; i++) {
    tu_unit_t *u = &TU[1];
    tu_key(1, K_PLAY);
    wait_s(0.7);
    tu_cur = u;
    int64_t now = app_true_now(u->a);
    double beat = floor((double)u->deck.clk.pos / 4294967296.0 / u->beat_frames) + 1;
    int32_t err = mdj_sync_play_err(&u->a->net.sync, 0, now); /* (of a deck that stands on a beat) */
    /* so its beat's part is the master's to the last bit */
    mdj_deck_seek(&u->deck, (uint32_t)((beat - err / 65536.0) * u->beat_frames));
    take(&t, play_now(1.2));
  }
  CHECK(
      as_a_cdj(&t),
      "%s: eight PLAYs with the deck standing just in phase: %.1f ms off at most (A63 left it there and was a buffer late, 22 ms)",
      how->what, t.off);
  tu_end();
}

/* the master jumps while our deck stands: a second before PLAY; and within a beat of it, the jump seen by one packet or
 * by none yet */
static void plays_after_a_jump(const start_t *how) {
  tu_cfg_t c = starting(how);
  tu_begin(&c);
  tu_run(45);
  plays_t t = {0};
  double after = 0, sweeps = 0;
  for (int i = 0; i < 12; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.5);
    tu_jump(0, (i % 2 ? 1 : -1) * (0.1 + 0.03 * i));
    wait_s(1.0 + 0.4 * late_chance(4, 2, (uint64_t)i));
    take(&t, play_now(1.5));
    wait_s(1.5);
  }
  CHECK(as_a_cdj(&t), "%s: PLAY a second after the master jumped: %.1f ms off at most", how->what, t.off);
  for (int i = 0; i < 12; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.7);
    tu_jump(0, (i % 2 ? 1 : -1) * (0.1 + 0.03 * i));
    wait_s(0.02 + 0.45 * late_chance(4, 3, (uint64_t)i));
    played_t p = play_now(3);
    tu_gave_t h = tu_gave(p.settled, now_s() - 0.1, 1e18);
    after = fmax(after, h.out);
    sweeps = fmax(sweeps, bent(p.settled + 1.2, now_s() - 0.1));
  }
  CHECK(
      after < 1.1 && sweeps < 1.6,
      "%s: PLAY within a beat of the jump: such a start can be wrong, and is right after %.2f s at most, by the skip (%.2f %% off the tempo)",
      how->what, after, sweeps);
  tu_end();
}

/* The next track comes onto the deck and plays: by CONTINUE or TRACK SEARCH, or as with PLAY where AUTO CUE is off
 * (app_ld_finish does the same). Another tempo: it is aimed with the one it will have, not with the old track's. It
 * waits a beat at most, and its first sound is that of its first frame */
static void next_track(double bpm, double at_beat, int as_play) {
  tu_unit_t *u = &TU[1];
  u->a->dk.deck = 0; /* (the old track's unload, and the load) */
  wait_s(0.2);
  u->a->dk.deck = &u->deck;
  tu_put_track(u, bpm, at_beat);
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  if (as_play)
    mdj_play_pause(&u->deck);
  else
    u->deck.clk.playing = 1;
  app_sync_start(u->a, 1);
  pthread_mutex_unlock(&u->a->dk.mx);
}

static void plays_by_itself(const start_t *how, int as_play) {
  tu_cfg_t c = starting(how);
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  double off = 0, longest = 0, shortest = 9, moved = 0;
  for (int i = 0; i < 12; i++) {
    /* (two in three from the file's first frame) */
    double place = i % 3 ? 0 : 20.3 + 0.9 * late_chance(4, 13, (uint64_t)i);
    wait_s(0.5 + 0.42 * late_chance(4, 12, (uint64_t)i));
    next_track(i % 2 ? 136 : 153, place, as_play);
    double from = tu_heard_frame(&u->deck), at = now_s(), spins = as_play && c.vinyl ? c.start_ms / 1000 : 0;
    wait_s(1.2 + beat_s() + spins);
    tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18);
    double begins = at + QUEUE_S + h.first, settled = begins + (spins ? spins + 0.012 + (c.keylock ? 0.1 : 0) : 0);
    longest = fmax(longest, h.first);
    shortest = fmin(shortest, h.first);
    moved = fmax(moved, fabs(h.frame - from));
    off = fmax(off, h.first < 0 ? 999 : tu_gave(settled, now_s() - 0.1, settled).most);
  }
  CHECK(
      moved < 0.001 && longest < beat_s() + BUSY_S && shortest < 0.2 && off < ON_BEAT,
      "%s: the next track at 136 and 153 BPM by turns, %s, twelve times: from its very first frame (%.0f frames off it), after a beat at most (%.0f to %.0f ms), %.1f ms off",
      how->what, as_play ? "played as AUTO CUE off plays it" : "played by itself", moved, shortest * 1000,
      longest * 1000, off);
  tu_end();
}

/* the frame at the DAC as the player has it (its output clock), as a deck that waited is heard to set out, in the
 * middle of a period: against the frame that is there */
static void place_at_the_start(void) {
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  double most = 0;
  int looks = 0, waited = 0;
  for (int i = 0; i < 16; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.6 + 0.42 * late_chance(4, 40, (uint64_t)i));
    tu_key(1, K_PLAY);
    if (!mdj_deck_waits(&u->deck))
      continue;
    waited++;
    while (!u->deck.clk.playing)
      wait_s(0.001);
    for (int k = 0; k < 60; k++) {
      double frame = 0, speed = 0;
      wait_s(0.001);
      if (!tu_at_dac(u, u->t, &frame, &speed))
        continue;
      most = fmax(most, fabs((double)app_dac_pos_at(u->a, &u->deck, tu_kernel_us(u, u->t)) - frame));
      looks++;
    }
  }
  CHECK(waited > 4 && looks > 100 && most < 6,
        "%d PLAYs that waited: where the deck is as it is heard to set out, to %.1f frames (%d looks)", waited, most,
        looks);
  tu_end();
}

/* PLAY in the last quarter of a second of the track: what is left of it plays, from where the deck stands, now or as
 * the beat comes. SYNC pressed there: nothing skips any more */
static void plays_the_end(void) {
  static const double LEFT[4] = {0.05, 0.12, 0.18, 0.24};
  const tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  int played = 0, before = 0, over = 0, back = 0;
  double longest = 0;
  for (int i = 0; i < 48; i++) {
    if (u->deck.clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.3);
    tu_cur = u;
    const uint32_t from = (uint32_t)(TU_TRACK_FRAMES - LEFT[i % 4] * 44100);
    mdj_deck_seek(&u->deck, from);
    wait_s(0.1 + 0.42 * late_chance(4, 64, (uint64_t)i));
    tu_key(1, K_PLAY);
    int plays = 0;
    for (int ms = 0; ms < 900; ms++) {
      if (u->deck.clk.playing && !plays) {
        plays = 1;
        longest = fmax(longest, ms / 1000.0);
      }
      wait_s(0.001);
      before += mdj_pos(&u->deck) < from;
    }
    played += plays;
    over += !u->deck.clk.playing;
  }
  CHECK(
      played == 48 && over == 48 && !before && longest < beat_s() / 2 + 0.02,
      "PLAY 0.05 to 0.24 s before the end of the track, at 48 moments: what is left of it plays (%d), after %.0f ms at most, and it is over (%d); never from before that place (%d ms)",
      played, longest * 1000, over, before);
  for (int i = 0; i < 16; i++) {
    tu_key(1, K_SYNC);
    tu_cur = u;
    const uint32_t from = (uint32_t)(TU_TRACK_FRAMES - 0.16 * 44100);
    mdj_deck_seek(&u->deck, from);
    if (!u->deck.clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.01 + 0.001 * i);
    tu_key(1, K_SYNC);
    for (int ms = 0; ms < 120; ms++) {
      wait_s(0.001);
      back += mdj_pos(&u->deck) < from - (uint32_t)(0.5 * u->beat_frames);
    }
    if (u->deck.clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.2);
  }
  CHECK(
      !back,
      "... SYNC pressed 0.15 s before the end, sixteen times: the deck never goes back by more than half a beat (%d ms)",
      back);
  tu_end();
}

/* a loop of a beat at the very end of the track goes round like any other: PLAY in it, and SYNC pressed in it, put the
 * deck on the beat */
static void plays_in_the_last_loop(void) {
  const tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  mdj_deck_t *d = &u->deck;
  double play = 0, sync = 0;
  int loops = 0;
  for (int i = 0; i < 16; i++) {
    if (d->clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.3);
    tu_cur = u;
    const uint32_t out = TU_TRACK_FRAMES - 20, in = (uint32_t)(out - u->beat_frames);
    mdj_loop_set(d, in, out);
    d->loop_active = 1;
    mdj_deck_seek(d, in + (uint32_t)(u->beat_frames * (0.03 + 0.06 * i)));
    wait_s(0.1 + 0.42 * late_chance(4, 65, (uint64_t)i));
    double at = now_s();
    tu_key(1, K_PLAY);
    wait_s(2);
    play = fmax(play, tu_gave(at + QUEUE_S, now_s() - 0.1, 0).out);
    tu_key(1, K_SYNC);
    mdj_deck_seek(d, in + (uint32_t)(u->beat_frames * (0.94 - 0.055 * i)));
    wait_s(0.2);
    at = now_s();
    tu_key(1, K_SYNC);
    wait_s(1.5);
    sync = fmax(sync, tu_gave(at, now_s() - 0.1, 0).out);
    loops += d->clk.playing && d->loop_active && mdj_pos(d) >= in && mdj_pos(d) < out;
    d->loop_active = 0;
  }
  CHECK(
      loops == 16 && play < beat_s() / 2 + QUEUE_S + BUSY_S && sync < 0.085,
      "a loop of a beat at the very end of the track, sixteen times: PLAY in it is on the beat after %.0f ms at most, SYNC pressed in it after %.0f, and it goes round (%d)",
      play * 1000, sync * 1000, loops);
  tu_end();
}

static void part_play(void) {
  plays_the_end();
  plays_in_the_last_loop();
  for (int i = 0; i < WITH_KEYLOCK; i++)
    for (int p = 0; p < 3; p++)
      plays(&START[i], PAIR[p]);
  for (int i = 0; i < WITH_KEYLOCK; i++)
    plays_in_phase(&START[i]);
  for (int i = 0; i < WITH_KEYLOCK; i += 2)
    plays_after_a_jump(&START[i]);
  plays_by_itself(&START[0], 0);
  plays_by_itself(&START[3], 0);
  plays_by_itself(&START[3], 1);
  plays_by_itself(&START[6], 1);
  place_at_the_start();
  /* the end of the track in the way: PLAY within the last part of a beat plays that, it does not skip to the end */
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  int played = 0;
  for (int i = 0; i < 8; i++) {
    if (u->deck.clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.3);
    tu_cur = u;
    uint32_t from = (uint32_t)(TU_TRACK_FRAMES - 0.15 * u->beat_frames);
    mdj_deck_seek(&u->deck, from);
    /* it would have to go 0.3 beat on, or 0.7 back */
    double stands = tu_in_beats(u, from), then = stands - floor(stands) + 0.3;
    while (fabs(tu_wrap(master_part() - then)) > 0.02)
      wait_s(0.002);
    tu_key(1, K_PLAY);
    played += u->deck.clk.playing && mdj_pos(&u->deck) == from;
    wait_s(0.3);
  }
  CHECK(
      played == 8,
      "PLAY 0.15 beat before the end of the track, the beat a third of one further on: it plays from where it stands (%d of 8)",
      played);
  tu_end();
}

/* ---------- stop ---------- */
/* PAUSE brakes the deck over the STOP time; PLAY pressed in that brings it back up from where it is. It sounds, so it
 * does not wait: a skip, aimed for when it has its tempo */
static void part_stop(void) {
  /* STOP, START, ms; MASTER TEMPO */
  static const double STOP[4][3] = {{465, 465, 0}, {1000, 60, 0}, {465, 0, 0}, {465, 465, 1}};
  for (int m = 0; m < 4; m++) {
    tu_cfg_t c = tu_defaults();
    c.vinyl = 1;
    c.stop_ms = STOP[m][0];
    c.start_ms = STOP[m][1];
    c.keylock = STOP[m][2] > 0;
    tu_begin(&c);
    tu_run(45);
    tu_unit_t *u = &TU[1];
    double most = 0, silent = 0;
    int braking = 0;
    for (int i = 0; i < 16; i++) {
      tu_key(1, K_PLAY);
      wait_s(c.stop_ms / 1000 * (0.05 + 0.9 * late_chance(4, 7, (uint64_t)i)));
      const int brakes = u->deck.ramp_dir < 0; /* (MASTER TEMPO's stretcher renders ahead: its brake can be over) */
      braking += brakes;
      double at = now_s();
      tu_key(1, K_PLAY);
      double spins = u->deck.ramp_dir > 0 ? c.start_ms / 1000 * (1 - u->deck.ramp_q16 / 65536.0) : 0;
      if (mdj_deck_waits(&u->deck)) /* (the brake was over, and it starts with its beat) */
        spins = u->deck.quiet / 44100.0 + c.start_ms / 1000;
      wait_s(spins + 1.5);
      double settled = at + 0.075 + spins + (c.keylock ? 0.1 : 0);
      tu_gave_t h = tu_gave(at, now_s() - 0.1, settled);
      most = fmax(most, h.most);
      if (brakes)
        silent = fmax(silent, h.silent);
      wait_s(0.5);
    }
    CHECK(
        braking >= (c.keylock ? 14 : 16) && most < ON_BEAT && !silent,
        "STOP %.0f ms, START %.0f%s: PLAY pressed at sixteen moments of the brake (%d): %.1f ms off at most once it has its tempo, and no silence on the way",
        c.stop_ms, c.start_ms, c.keylock ? ", MASTER TEMPO" : "", braking, most);
    tu_end();
  }
}

/* ---------- first ---------- */
/* the follower stands at frame 1 of its track, paused */
static void at_the_start(void) {
  tu_unit_t *u = &TU[1];
  if (u->deck.clk.playing)
    tu_key(1, K_PLAY);
  wait_s(0.3);
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  mdj_deck_seek(&u->deck, 1);
  u->deck.cue = 1;
  pthread_mutex_unlock(&u->a->dk.mx);
  wait_s(0.3);
}

/* PLAY from the first frame at n moments */
static plays_t plays_from_the_start(int n) {
  plays_t t = {0};
  for (int i = 0; i < n; i++) {
    at_the_start();
    wait_s(0.42 * late_chance(4, 6, (uint64_t)i));
    take(&t, play_now(1.2));
  }
  return t;
}

/* the beat marks of the detail view at the start of a file whose first beat lies more than a beat in: one on every beat
 * the file has, the one before that first beat too, and none on the file's first frame */
static int mark_at(uint32_t frame) {
  mdj_deck_t *d = &TU[1].deck;
  mdj_wave_t *w = &TU[1].a->trk.wave;
  int64_t span = mdj_wave_span_frames(w, 480, 44100, MDJ_ZOOM_MS[TU[1].a->cfg.zoom_i]);
  int64_t x = ((int64_t)frame - (int64_t)mdj_pos(d)) * 480 / span + 240;
  uint16_t top = shot_mem[46 * SW + x];
  return top == mdj_rgb565(255, 255, 255) || top == mdj_rgb565(140, 140, 160);
}

static void marks_at_the_start(void) {
  tu_unit_t *u = &TU[1];
  mdj_wave_t *w = &u->a->trk.wave; /* (a flat waveform: without one the view is empty) */
  w->det_n = 150 * 60;
  w->det = calloc(w->det_n, sizeof *w->det);
  if (!w->det)
    exit(99);
  w->det_is_colour = 1;
  w->det_per_sec = 150;
  mdj_deck_seek(&u->deck, 44100); /* (a second in: at the file's first frame the playhead covers what lies there) */
  screens_init();
  draw(1);
  uint32_t first = u->deck.grid.b[0].frame, len = mdj_grid_beatlen(&u->deck.grid.b[0], 44100);
  int on_beats = mark_at(first - len) && mark_at(first) && mark_at(u->deck.grid.b[2].frame), on_start = mark_at(0);
  free(w->det);
  memset(w, 0, sizeof *w);
  CHECK(first > len && on_beats && !on_start,
        "the beat marks at the start of such a file: on its beats (%d), none on its first frame (%d)", on_beats,
        on_start);
}

static void part_before(void) {
  static const double FIRST[] = {12, 50, 100, 200, 240, 350, 700, 1500};
  for (int f = 0; f < 8; f++) {
    double most = 0;
    int as = 0;
    for (int m = 0; m < STARTS; m++) {
      tu_cfg_t c = starting(&START[m]);
      c.first_ms[1] = FIRST[f];
      tu_begin(&c);
      tu_run(45);
      plays_t t = plays_from_the_start(6);
      as += as_a_cdj(&t);
      most = fmax(most, t.off);
      if (FIRST[f] == 700 && m == 0) {
        at_the_start();
        marks_at_the_start();
      }
      tu_end();
    }
    CHECK(
        as == STARTS,
        "the first beat %.0f ms into the file, six PLAYs from its first frame in each of the five ways to start: as from anywhere, %.1f ms off the beat at most (A63: by as much as the beat lies there, up to half a beat)",
        FIRST[f], most);
  }
  /* the beats we send: a loop, or the playhead, right at the start of a file whose beat before it lies just outside (50
   * frames) */
  mdj_beat_t b[2] = {{20621, 12800, 1}, {41292, 12800, 2}};
  mdj_grid_t g = {b, 2};
  uint32_t loop = app_loop_beat(&g, 1, 88, 44100), head = app_beat_before(&g, 10, 44100);
  CHECK(
      loop == 20621 && head == MDJ_NOCUE,
      "a loop from the first frame of a file: its first beat is the one in the file (%u); there is none before it to send",
      loop);
}

static double fz_last;

static void freeze_beat(tu_unit_t *u) {
  mdj_peer_t *m = mdj_sync_master_peer(&TU[1].a->net.sync);
  if (u->id != 1 || !m)
    return;
  if (fz_last >= 0)
    m->clk.beat_us += (int64_t)(u->t - fz_last);
  fz_last = u->t;
}

static void part_first(void) {
  for (int m = 0; m < WITH_KEYLOCK; m++) {
    tu_cfg_t c = starting(&START[m]);
    tu_begin(&c);
    tu_run(45);
    plays_t t = plays_from_the_start(24);
    CHECK(
        as_a_cdj(&t) && t.waits > 4 && t.on > 4,
        "%s: 24 PLAYs from the first frame of a track: %.1f ms off at most; %d of them waited for the beat, %.0f ms at most, %d started further on",
        START[m].what, t.off, t.waits, (t.longest - QUEUE_S) * 1000, t.on);
    tu_end();
  }
}

/* ---------- waiting ---------- */
/* PLAY from the first frame when `part` of a beat has to pass before the deck can be on the beat; does it wait? */
static int play_and_wait(double part) {
  tu_unit_t *u = &TU[1];
  at_the_start();
  double beat_ms = 60000 / tu_c.bpm[0];
  /* (what the buffer and the spin-up take: it starts so much further on) */
  double behind = (26 + spins_up() * 1000 / 2) / beat_ms;
  double then = 2 - part - behind;
  while (fabs(tu_wrap(master_part() - then)) > 0.02)
    wait_s(0.002);
  tu_key(1, K_PLAY);
  return mdj_deck_waits(&u->deck);
}

/* from the press at `at` on: the deck starts within `within` s, and from its tempo on it is on the beat, in BEAT
 * SYNC */
static int starts_right(double at, double within, double *off) {
  tu_unit_t *u = &TU[1];
  while (!u->deck.clk.playing && now_s() - at < within)
    wait_s(0.002);
  int plays = u->deck.clk.playing;
  /* (the unit may be a whole pass further on than we look) */
  const double settled = now_s() + QUEUE_S + BUSY_S + spins_up();
  tu_run(settled + 1);
  tu_gave_t h = tu_gave(settled, now_s() - 0.1, settled);
  *off = h.most;
  return plays && u->deck.clk.playing && h.first >= 0 && !h.silent && *off < ON_BEAT && !u->a->net.sync.bpm_sync;
}

/* what the DJ's hand does in the wait: so many counts of the jog, one a millisecond, the top touched or not, for so
 * many ms. In how many of them the deck stutters aloud (as a paused one does in CDJ mode when the jog turns) */
typedef struct {
  const char *what;
  int counts, touched, ms;
} hand_t;

static int hand_does(const hand_t *h) {
  int each = h->counts < 0 ? -1 : 1, left = h->counts * each, loud = 0;
  for (int ms = 0; ms < h->ms; ms++) {
    tu_jog(1, left > 0 ? each : 0, h->touched);
    loud += mdj_stut_sounds(&TU[1].deck);
    left--;
    wait_s(0.001);
  }
  tu_jog(1, 0, 0);
  return loud;
}

/* the jog or a hand on the platter, in the wait */
static void wait_hands(const char *how) {
  static const hand_t HAND[] = {{"one count of the jog", 1, 0, 1},
                                {"a nudge of 30 counts", 30, 0, 30},
                                {"30 counts back", -30, 0, 30},
                                {"a touch of the platter, 40 ms", 0, 1, 40},
                                {"the platter turned by hand, 60 ms", 60, 1, 60},
                                {"... and turned back", -60, 1, 60}};
  for (int h = 0; h < 6; h++) {
    double off = 0;
    const int waits = play_and_wait(0.35);
    const double at = now_s();
    wait_s(0.01);
    const int loud = hand_does(&HAND[h]);
    const int right = starts_right(at, 0.3, &off);
    CHECK(waits && right && !loud,
          "%s, it waits; %s: it plays all the same, silent till then, and on the beat (%.2f ms off)", how, HAND[h].what,
          off);
  }
}

/* TRACK SEARCH back with no track before this one: from the start again, where it is already */
static void wait_track_search(const char *how) {
  tu_unit_t *u = &TU[1];
  double off = 0;
  const int waits = play_and_wait(0.35);
  const double at = now_s();
  wait_s(0.02);
  tu_cur = u;
  u->a->trk.ts_start = 1;
  pthread_mutex_lock(&u->a->dk.mx);
  app_track_search(u->a, -1);
  pthread_mutex_unlock(&u->a->dk.mx);
  const int right = starts_right(at, beat_s() + 0.05, &off);
  CHECK(waits && right,
        "%s, it waits; TRACK SEARCH back, no track before it: it plays all the same, and on the beat (%.2f ms off)",
        how, off);
}

/* keys that move the deck and would leave a paused one standing: it plays, from there */
static void wait_moves(const char *how) {
  static const char *const MOVES[3] = {"RELOOP: in the loop", "BEAT JUMP: from there",
                                       "CALL with no memory cue that way: from where it stands"};
  static const int MOVE_KEY[3] = {K_RELOOP, K_BEAT_JUMP_FWD, K_CALL_NEXT};
  tu_unit_t *u = &TU[1];
  for (int k = 0; k < 3; k++) {
    double off = 0;
    const int waits = play_and_wait(0.35);
    const double at = now_s();
    u->deck.mem_n = 0;
    if (k == 0) {
      u->deck.loop_in = u->deck.grid.b[8].frame;
      u->deck.loop_out = u->deck.grid.b[12].frame;
    }
    wait_s(0.02);
    tu_key(1, MOVE_KEY[k]);
    const int right = starts_right(at, 0.35, &off);
    const double here = tu_in_beats(u, (double)mdj_pos(&u->deck));
    const int there = k == 0 ? u->deck.loop_active && here >= 8 && here < 12 : k == 1 ? here > 3 : here < 8;
    CHECK(waits && right && there, "%s, it waits; %s, and on the beat (%.2f ms off)", how, MOVES[k], off);
    tu_put_track(u, tu_c.bpm[1], 0.5);
  }
}

/* the hand stays on the platter (VINYL): the deck plays under it, as under any hand, and is on the beat when it lets
 * go */
static void wait_held(const char *how) {
  tu_unit_t *u = &TU[1];
  int right = 0;
  double back = 0;
  for (int i = 0; i < 6; i++) {
    const int waits = play_and_wait(0.35);
    for (int ms = 0; ms < 600 + 73 * i; ms++) {
      tu_jog(1, 0, 1);
      wait_s(0.001);
    }
    right += waits && u->deck.clk.playing;
    tu_jog(1, 0, 0);
    const double at = now_s();
    wait_s(1.5 + spins_up());
    if (!u->deck.clk.playing)
      right = -99;
    back = fmax(back, tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18).out - spins_up());
  }
  CHECK(
      right == 6 && back < 0.06,
      "%s, it waits; a hand on the platter for half a second and more: it plays when the hand lets go (%d of 6), on the beat after %.0f ms at most",
      how, right, (back + QUEUE_S) * 1000);
}

/* a loop of four beats stands on the first frame; with SLIP on, this PLAY begins a slip, whose background waits too.
 * Out of the loop then: with SLIP where the track, started on the beat, would have been */
static void wait_in_a_loop(const char *how, int slip) {
  tu_unit_t *u = &TU[1];
  double off = 0;
  play_and_wait(0.35);
  if (mdj_deck_waits(&u->deck))
    tu_key(1, K_PLAY);
  wait_s(0.3);
  tu_cur = u;
  u->deck.quantize = 1;
  mdj_auto_loop(&u->deck, 4);
  if (slip)
    mdj_slip_set(&u->deck, 1);
  const double beat_ms = 60000 / tu_c.bpm[0], then = 2 - 0.35 - (26 + spins_up() * 1000 / 2) / beat_ms;
  while (fabs(tu_wrap(master_part() - then)) > 0.02)
    wait_s(0.002);
  double at = now_s();
  tu_key(1, K_PLAY);
  const int waits = mdj_deck_waits(&u->deck), right = starts_right(at, 0.3, &off), loops = u->deck.loop_active,
            slips = u->deck.slipping;
  wait_s(0.7);
  tu_key(1, K_AUTOLOOP);
  at = now_s();
  wait_s(1.2);
  const double out = tu_gave(at, now_s() - 0.1, 1e18).out;
  /* (with SLIP and a spin-up the background would have to begin before the file does: the skip makes that good) */
  const double soon = slip && spins_up() > 0 ? 0.085 : slip ? QUEUE_S + BUSY_S : 0.001;
  CHECK(
      waits && right && loops && slips == slip && !u->deck.loop_active && out < soon,
      "%s: a loop of four beats on the first frame%s: PLAY waits for the beat as well (%.1f ms off), and out of the loop it is on it still, or within %.0f ms",
      how, slip ? ", SLIP on" : "", off, out * 1000);
  mdj_slip_set(&u->deck, 0);
  tu_put_track(u, tu_c.bpm[1], 0.5);
}

/* PLAY stops the wait: a paused deck then, which the jog moves in CDJ mode (while it waits it stands as on a cue
 * point) */
static void wait_stopped(const char *how) {
  tu_unit_t *u = &TU[1];
  const int waits = play_and_wait(0.35);
  tu_key(1, K_PLAY);
  wait_s(0.05);
  const uint32_t from = mdj_pos(&u->deck);
  for (int ms = 0; ms < 100; ms++) {
    tu_jog(1, 9, 0);
    wait_s(0.001);
  }
  tu_jog(1, 0, 0);
  wait_s(0.1);
  CHECK(waits && !u->deck.clk.playing && mdj_pos(&u->deck) > from,
        "%s, it waits; PLAY stops it, and the jog moves it then as any paused deck (by %u frames)", how,
        mdj_pos(&u->deck) - from);
}

/* the deck stands, and nothing is to start it any more */
static int stands(const tu_unit_t *u) {
  return !u->deck.clk.playing && !u->deck.quiet;
}

static int wait_cue(tu_unit_t *u) {
  u->deck.cue = 5000;
  tu_key(1, K_CUE);
  wait_s(0.05);
  const int silent = !u->deck.clk.playing && !u->deck.cue_held;
  key_up(1, K_CUE);
  wait_s(1);
  return silent && stands(u) && u->deck.cue == 5000 && mdj_pos(&u->deck) == 5000;
}

static int wait_hot_cue(tu_unit_t *u) {
  tu_key(1, K_HOT2);
  wait_s(0.3);
  return u->deck.clk.playing && mdj_pos(&u->deck) > 29 * u->beat_frames;
}

static int wait_sync_off(tu_unit_t *u) {
  tu_key(1, K_SYNC);
  wait_s(0.031);
  const int plays = u->deck.clk.playing && !u->a->net.sync.sync;
  tu_key(1, K_SYNC);
  wait_s(1);
  return plays;
}

/* (in CDJ mode every other pause is heard: this one is not, as it was measured on a CDJ-2000NXS2) */
static int wait_play(tu_unit_t *u) {
  tu_key(1, K_PLAY);
  wait_s(1);
  return stands(u) && mdj_pos(&u->deck) == 1 && !mdj_stut_sounds(&u->deck);
}

/* a memory cue there, and the keys `first` (none: 0) and `then` in one pass; where the deck stands 2 s later, in frames
 * (0: it does not stand) */
static uint32_t wait_two_keys(tu_unit_t *u, uint32_t memory, int first, int then) {
  u->deck.mem_n = 1;
  u->deck.mem_in[0] = memory;
  u->deck.mem_out[0] = MDJ_NOCUE;
  if (first)
    tu_key(1, first);
  tu_key(1, then);
  wait_s(first ? 2 : 1);
  u->deck.mem_n = 0;
  return stands(u) ? mdj_pos(&u->deck) : 0;
}

static int wait_call(tu_unit_t *u) {
  return wait_two_keys(u, 90000, 0, K_CALL_NEXT) == 90000 && u->deck.cue == 90000;
}

static int wait_hot_play(tu_unit_t *u) {
  const uint32_t at = wait_two_keys(u, (uint32_t)(40 * u->beat_frames), K_HOT2, K_PLAY);
  return at > 29 * u->beat_frames && at < 32 * u->beat_frames;
}

static int wait_hot_call(tu_unit_t *u) {
  return wait_two_keys(u, (uint32_t)(40 * u->beat_frames), K_HOT2, K_CALL_NEXT) > 39 * u->beat_frames;
}

/* ... where the hot cue is not aimed: REV is on; the master's beat is lost in just that pass; or a slip was there
 * before */
static int wait_hot_play_rev(tu_unit_t *u) {
  tu_cur = u;
  mdj_reverse(&u->deck, 1);
  const int right = wait_hot_play(u);
  mdj_reverse(&u->deck, 0);
  return right;
}

static int wait_hot_play_lost(tu_unit_t *u) {
  u->deck.follows = 0;
  return wait_hot_play(u);
}

static int wait_hot_play_slips(tu_unit_t *u) {
  mdj_slip_set(&u->deck, 1);
  u->deck.slipping = 1; /* (as a loop leaves it that was running, SLIP on, when PAUSE was pressed in CDJ mode) */
  const int right = wait_hot_play(u);
  mdj_slip_set(&u->deck, 0);
  return right;
}

/* ... and a slip that the first PLAY has begun (SLIP on, a loop set in the pause) is none any more */
static int wait_play_slips(tu_unit_t *u) {
  mdj_slip_set(&u->deck, 1);
  u->deck.slipping = u->deck.slip_at_play = 1;
  tu_key(1, K_PLAY);
  const int over = !u->deck.slipping;
  wait_s(1);
  const int right = over && stands(u);
  mdj_slip_set(&u->deck, 0);
  return right;
}

static int wait_track(tu_unit_t *u) {
  tu_put_track(u, tu_c.bpm[1], 0.5);
  wait_s(1);
  return stands(u);
}

/* what does to a deck that waits as it does to one that plays */
static void wait_keys(const char *how) {
  static const struct {
    int (*done)(tu_unit_t *);
    const char *what;
  } KEY[] = {
      {wait_cue, "CUE: back on its cue point and silent, as from a deck that plays; the cue point stays"},
      {wait_hot_cue, "a hot cue: that"},
      {wait_sync_off, "SYNC off: it starts at once"},
      {wait_play, "PLAY once more: it stops, and stays silent, as a CDJ does"},
      {wait_play_slips, "... with SLIP on, and a loop that it was to slip in: no slip is left"},
      {wait_call, "CALL: it stands on the memory cue, silent, as from a deck that plays"},
      {wait_hot_play, "a hot cue and PLAY on top of it, in one pass: it stands there"},
      {wait_hot_play_rev, "... with REV on: the same"},
      {wait_hot_play_lost, "... the master's beat lost in that pass: the same"},
      {wait_hot_play_slips, "... with a slip under way: the same"},
      {wait_hot_call, "a hot cue and CALL on top of it: it stands on the memory cue"},
      {wait_track, "another track: that one stands"},
  };

  tu_unit_t *u = &TU[1];
  for (size_t k = 0; k < sizeof KEY / sizeof KEY[0]; k++) {
    const int waits = play_and_wait(0.35);
    u->deck.hot[1] = (uint32_t)(30 * u->beat_frames);
    wait_s(0.02);
    CHECK(KEY[k].done(u) && waits, "%s, it waits; %s", how, KEY[k].what);
  }
  const int waits = play_and_wait(0.35);
  u->a->cfg.set.load_lock = 1;
  const int locked = app_load_locked(u->a);
  u->a->cfg.set.load_lock = 0;
  CHECK(waits && locked, "%s, it waits; LOAD LOCK holds it as a deck that plays", how);
}

/* a master whose beat never comes nearer (no master does that: its clock here is pushed on as fast as time goes, and no
 * packet says otherwise) */
static void wait_for_ever(tu_unit_t *u) {
  at_the_start();
  while (fabs(master_part() - 0.55) > 0.02)
    wait_s(0.002);
  const double at = now_s();
  fz_last = -1;
  tu_after_pass = freeze_beat;
  tu_silence(2);
  tu_key(1, K_PLAY);
  const int waits = mdj_deck_waits(&u->deck);
  while (!u->deck.clk.playing && now_s() - at < 2)
    wait_s(0.002);
  tu_after_pass = 0;
  const double lasted = now_s() - at;
  CHECK(waits && lasted > 0.25 && lasted < 0.36 && mdj_pos(&u->deck) >= 1,
        "a wait ends by itself: after %.0f ms (half a beat and a tenth of a second)", lasted * 1000);
  wait_s(6);
  const double back = tu_gave(at, now_s() - 0.1, 1e18).out;
  CHECK(
      back > 2 && back < 5.2,
      "... and the deck slides onto the beat as soon as that is known again: %.1f s after PLAY (two of them the silence, two the slide)",
      back);
}

static void part_waiting(void) {
  static const int WAYS[3] = {0, 1, 3};
  for (int w = 0; w < 3; w++) {
    const start_t *how = &START[WAYS[w]];
    const tu_cfg_t c = starting(how);
    tu_begin(&c);
    tu_run(45);
    wait_hands(how->what);
    wait_track_search(how->what);
    wait_moves(how->what);
    if (how->vinyl)
      wait_held(how->what);
    for (int slip = 0; slip < 2; slip++)
      wait_in_a_loop(how->what, slip);
    if (!how->vinyl)
      wait_stopped(how->what);
    wait_keys(how->what);
    tu_end();
  }
  const tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(45);
  wait_for_ever(&TU[1]);
  tu_end();
}

/* ---------- back ---------- */
/* A deck the DJ has stopped, and TRACK SEARCH back to the start of the track at 24 moments of the master's beat: how
 * often does it play all the same? Stopped it is from PAUSE on, while the brake still runs; and a CUE preview plays
 * only as long as CUE is held. The start of the track is where a deck would wait */
static void search_back(void) {
  tu_unit_t *u = &TU[1];
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  app_track_search(u->a, -1);
  pthread_mutex_unlock(&u->a->dk.mx);
}

/* PAUSE, or CUE held (`preview`), then TRACK SEARCH back, and CUE let go: how often does the deck play after that? */
static int plays_unasked(int preview, double after, int *stopped) {
  tu_unit_t *u = &TU[1];
  mdj_deck_t *d = &u->deck;
  int plays = 0;
  for (int i = 0; i < 24; i++) {
    double part = i / 24.0 * 60 / tu_c.bpm[0];
    at_the_start();
    if (preview) {
      mdj_stut_cue(d);
      wait_s(part);
      tu_key(1, K_CUE);
      wait_s(0.35);
      const int held = d->cue_held;
      search_back();
      wait_s(0.07);
      /* (the preview goes on, at once and from the track's start: it waits for no beat) */
      *stopped += held && d->clk.playing && !d->quiet && mdj_pos(d) < 44100 / 10;
      tu_cur = u;
      pthread_mutex_lock(&u->a->dk.mx);
      act_key(u->a, K_CUE, 0, 0);
      pthread_mutex_unlock(&u->a->dk.mx);
    } else {
      tu_key(1, K_PLAY);
      wait_s(1.2 + part);
      tu_key(1, K_PLAY);
      wait_s(after);
      *stopped += d->ramp_dir < 0;
      search_back();
    }
    int played = 0;
    for (int ms = 0; ms < 1500; ms += 5) {
      wait_s(0.005);
      played |= d->clk.playing && d->ramp_dir >= 0;
    }
    plays += played;
  }
  return plays;
}

static void back_and_stands(void) {
  static const double AFTER[3] = {0.06, 0.2, 0.4};
  int stopped = 0, plays = 0, held = 0, heard = 0;
  for (int v = 0; v < 2; v++) {
    tu_cfg_t c = starting(&START[v ? 3 : 0]);
    c.stop_ms = 465;
    tu_begin(&c);
    tu_run(45);
    TU[1].a->trk.ts_start = 1;
    if (v)
      for (int g = 0; g < 3; g++)
        plays += plays_unasked(0, AFTER[g], &stopped);
    heard += plays_unasked(1, 0, &held);
    tu_end();
  }
  CHECK(
      stopped == 72 && !plays,
      "PAUSE, and TRACK SEARCH back while it still brakes, 60, 200 and 400 ms on, at 24 moments of the beat each (%d): the deck stands (it played %d times)",
      stopped, plays);
  CHECK(
      held == 48 && !heard,
      "CUE held, TRACK SEARCH back, CUE let go, at 24 moments, in CDJ mode and VINYL: until then it is heard from the track's start on (%d of 48), and then it stands (it played %d times)",
      held, heard);
}

/* a deck that still spins up, and TRACK SEARCH back, or SEARCH pressed and let go: it is aimed anew, from a stand, for
 * out of the silence it spins up from there */
static void back_in_the_spin_up(double start_ms, int search) {
  tu_cfg_t c = starting(&START[3]);
  c.start_ms = start_ms;
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  mdj_deck_t *d = &u->deck;
  u->a->trk.ts_start = (uint32_t)(3 * u->beat_frames);
  const long log = ftell(stderr);
  double most = 0;
  int spins = 0, slid = 0;
  for (int i = 0; i < 24; i++) {
    if (d->clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.6 + 0.42 * late_chance(4, 62, (uint64_t)i));
    tu_key(1, K_PLAY);
    WAIT_UNTIL(d->clk.playing && !d->quiet);
    wait_s(start_ms / 1000 * (0.08 + 0.8 * late_chance(4, 63, (uint64_t)i)));
    spins += d->ramp_dir > 0;
    if (search) {
      tu_key(1, K_SEARCH_FWD);
      wait_s(0.06);
      key_up(1, K_SEARCH_FWD);
    } else
      search_back();
    wait_s(0.04);
    WAIT_UNTIL(d->clk.playing && !d->quiet && !d->ramp_dir);
    const double at = now_s() + QUEUE_S + BUSY_S;
    wait_s(1);
    slid += app_true_now(u->a) < u->a->net.sync.slide_end_us;
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  CHECK(
      spins == 24 && most < ON_BEAT && !slid && !log_count(log, "sync: on the beat of", "skipped"),
      "START %.0f ms, %s while the deck spins up, at 24 moments: on the beat as it has its tempo, %.1f ms off at most; no slide (%d)",
      start_ms, search ? "SEARCH pressed and let go" : "TRACK SEARCH back", most, slid);
  tu_end();
}

/* TRACK SEARCH back, pressed past the track's third second while it plays: the track again from its start, and on the
 * beat as the next track would be */
static void part_back(void) {
  back_and_stands();
  for (int k = 0; k < 4; k++)
    back_in_the_spin_up(k < 2 ? 465 : 1000, k % 2);
  for (int v = 0; v < 2; v++) {
    tu_cfg_t c = starting(&START[v ? 3 : 0]);
    tu_begin(&c);
    tu_run(45);
    double most = 0, longest = 0, first = 0;
    tu_unit_t *u = &TU[1];
    u->a->trk.ts_start = 1;
    int plays = 0;
    for (int i = 0; i < 16; i++) {
      wait_s(3.5 + 0.42 * late_chance(4, 8, (uint64_t)i));
      double at = now_s();
      tu_cur = u;
      pthread_mutex_lock(&u->a->dk.mx);
      app_track_search(u->a, -1);
      pthread_mutex_unlock(&u->a->dk.mx);
      wait_s(1.6);
      plays += u->deck.clk.playing && mdj_pos(&u->deck) < 2 * 44100;
      /* (the place before it is still in the queue) */
      double frame = 0, begins = tu_first_sound(at, now_s() - 0.1, 0.5 * 44100, &frame);
      longest = fmax(longest, begins);
      first = fmax(first, fabs(frame - 1));
      most = fmax(most, begins < 0 ? 999 : tu_gave(at + begins, now_s() - 0.1, 0).most);
    }
    CHECK(
        plays == 16 && most < ON_BEAT && first < 0.001 && longest < beat_s() + QUEUE_S + BUSY_S,
        "%s: TRACK SEARCH back to the start of the track at sixteen moments: it plays on (%d) from its first frame, after a beat at most (%.0f ms), %.1f ms off the beat at most",
        START[v ? 3 : 0].what, plays, longest * 1000, most);
    tu_end();
  }
}

/* ---------- start ---------- */
/* starts by a key, from places that are to be the first thing heard or lie before it: what became of them */
typedef struct {
  long log;
  int n, waited, on, full, skips;
  double longest, least, most, off;
} starts_t;

/* one of them: the key at `at`, the deck at the frame `place` then; two seconds later */
static void note_start(starts_t *t, double at, double place) {
  const tu_unit_t *u = &TU[1];
  /* (what sounded before the key has played out by then, to the last frame) */
  const double from = at + QUEUE_S + 0.002;
  const tu_gave_t h = tu_gave(from, now_s() - 0.1, 1e18);
  const double moved = (h.frame - place) / u->beat_frames;
  t->n++;
  t->longest = fmax(t->longest, h.first < 0 ? 999 : h.first);
  t->most = fmax(t->most, moved);
  t->least = fmin(t->least, moved);
  t->on += moved > 1e-4;
  t->off = fmax(t->off, tu_gave(from + h.first, now_s() - 0.1, 0).most);
  t->full += !u->a->net.sync.bpm_sync && (tu_flags[1] & (MDJ_PL_F_SYNC | MDJ_PL_F_BPMSYNC)) == MDJ_PL_F_SYNC;
  t->skips = log_count(t->log, "sync: on the beat of", "skipped");
}

/* PLAY's rule: some wait and begin with the very place, the others go on at once, half a beat at most; on the beat from
 * the first moment, in full SYNC */
static int by_plays_rule(const starts_t *t) {
  return !t->skips && t->waited > t->n / 5 && t->on > t->n / 5 && t->least > -1e-4 && t->most < 0.505 &&
         t->longest < beat_s() / 2 + 0.07 && t->off < ON_BEAT && t->full == t->n;
}

/* a deck that stands, started by a hot cue: PLAY's rule, from the cue, with QUANTIZE and without (a CDJ's: FINDINGS
 * Addendum 107 §6). The reader acts on the key, and the deck keeps silent until the main loop has come by */
static void hot_start(const start_t *how, int quantize) {
  const tu_cfg_t c = starting(how);
  tu_begin(&c);
  watch_beat();
  tu_run(45);
  tu_unit_t *u = &TU[1];
  starts_t t = {ftell(stderr), 0, 0, 0, 0, 0, 0, 0, 0, 0};
  u->deck.quantize = quantize;
  for (int i = 0; i < 16; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.6 + 0.42 * late_chance(4, 22, (uint64_t)i));
    u->deck.hot[0] = (uint32_t)(u->first + (20 + 0.0625 * i) * u->beat_frames);
    const double at = key_time();
    tu_key(1, K_HOT1);
    wait_s(0.031);
    t.waited += mdj_deck_waits(&u->deck);
    wait_s(2);
    note_start(&t, at, (double)u->deck.hot[0]);
  }
  CHECK(
      by_plays_rule(&t),
      "%s, QUANTIZE %s: a paused deck started by a hot cue, sixteen times: %d wait and sound from the cue itself, %d start up to %.2f beat further on; after %.0f ms at most, %.1f ms off the beat, in BEAT SYNC (%d)",
      how->what, quantize ? "on" : "off", t.waited, t.on, t.most, (t.longest + QUEUE_S) * 1000, t.off, t.full);
  tu_after_pass = 0;
  tu_end();
}

/* ... SYNC off: at once, from its first moment */
static void hot_start_free(void) {
  const tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(30);
  tu_unit_t *u = &TU[1];
  double longest = 0, moved = 0;
  tu_key(1, K_SYNC);
  for (int i = 0; i < 8; i++) {
    u->deck.quantize = i % 2;
    tu_key(1, K_PLAY);
    wait_s(0.6 + 0.42 * late_chance(4, 24, (uint64_t)i));
    u->deck.hot[0] = (uint32_t)(u->first + (20 + 0.0625 * i) * u->beat_frames);
    const double at = now_s();
    tu_key(1, K_HOT1);
    wait_s(1);
    tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18);
    longest = fmax(longest, h.first);
    moved = fmax(moved, fabs(h.frame - (double)u->deck.hot[0]));
  }
  CHECK(
      longest < BUSY_S && moved < 0.001,
      "SYNC off, QUANTIZE on and off, eight times: at once (after %.0f ms at most), from the cue itself (%.0f frames off)",
      (longest + QUEUE_S) * 1000, moved);
  tu_end();
}

/* RELOOP that starts a deck in CDJ mode (measured: 45 to 380 ms further on in the loop, 8 of 8): it never waits */
static void reloop_start(const start_t *how, double beats, int slip) {
  const tu_cfg_t c = starting(how);
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  starts_t t = {ftell(stderr), 0, 0, 0, 0, 0, 0, 0, 0, 0};
  int loops = 0;
  double back = 0; /* out of the loop: how far off the beat then */
  mdj_slip_set(&u->deck, slip);
  for (int i = 0; i < 12; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.6 + 0.42 * late_chance(4, 25, (uint64_t)i));
    mdj_loop_exit(&u->deck);
    mdj_loop_set(&u->deck, (uint32_t)(u->first + (20 + 0.0625 * i) * u->beat_frames),
                 (int64_t)(u->first + (20 + 0.0625 * i + beats) * u->beat_frames));
    const double in = u->deck.loop_in, at = key_time();
    tu_key(1, K_RELOOP);
    wait_s(0.031);
    t.waited += mdj_deck_waits(&u->deck);
    wait_s(2);
    note_start(&t, at, in);
    loops += u->deck.loop_active && mdj_pos(&u->deck) >= u->deck.loop_in && mdj_pos(&u->deck) < u->deck.loop_out;
    if (!slip)
      continue;
    const double leaves = key_time();
    mdj_loop_exit(&u->deck);
    wait_s(1);
    back = fmax(back, tu_gave(leaves + QUEUE_S + 0.002, now_s() - 0.1, 0).most);
  }
  CHECK(
      !t.waited && !t.skips && t.on > 10 && loops == 12 && t.least > -1e-4 && t.most < 1.001 && t.longest < BUSY_S &&
          t.off < ON_BEAT && t.full == 12,
      "%s%s: a paused deck started by RELOOP in a loop of %.0f beat%s, twelve times: never a wait (after %.0f ms at most), up to %.2f beat further on in the loop, %.1f ms off the beat, in BEAT SYNC (%d)",
      how->what, slip ? ", SLIP on" : "", beats, beats > 1 ? "s" : "", (t.longest + QUEUE_S) * 1000, t.most, t.off,
      t.full);
  if (slip)
    CHECK(
        back < ON_BEAT && !log_count(t.log, "sync: on the beat of", "skipped"),
        "... and out of it: where the track would have been since that start, %.1f ms off the beat, and nothing skips",
        back);
  tu_end();
}

static void part_start(void) {
  static const struct {
    int how, quantize;
  } S[5] = {{0, 1}, {1, 1}, {5, 1}, {0, 0}, {6, 0}};

  for (int i = 0; i < 5; i++)
    hot_start(&START[S[i].how], S[i].quantize);
  beat_was_right();
  hot_start_free();
  reloop_start(&START[0], 4, 0);
  reloop_start(&START[0], 4, 1);
  reloop_start(&START[5], 1, 0);
}

/* ---------- jumps ---------- */
/* on a deck that plays: a hot cue pressed off the beat with QUANTIZE off is the DJ's own timing; one that comes back
 * onto the beat is not, nor one that has waited for its place in it (the other half of this release: jump_kept_beat);
 * with QUANTIZE on, a jump that did not wait (BEAT JUMP) is put on the beat */
/* Our beat is judged again from a moment on that is reckoned at the jump. The last pass before it asks the output clock
 * where the DAC is going to be then: at the new place, a buffer behind the deck, or still at the old one */
static int first_asked, first_there;
static int64_t first_last;

static void look_first(tu_unit_t *u) {
  if (u->id != 1)
    return;
  app_t *a = u->a;
  const int64_t from = a->net.judge.from_us, now = tu_kernel_us(u, u->t);
  if (from <= now || from > now + 2500 || from == first_last)
    return;
  first_last = from;
  const double behind = (double)mdj_deck_heard_pos(&u->deck) - (double)app_dac_pos_at(a, &u->deck, from);
  first_asked++;
  first_there += behind > -100 && behind < 2500;
}

/* QUANTIZE off, a hot cue off the beat: that is where the DJ wants it (Q309's point 6). SYNC off and on again after
 * each */
static void hot_cues_beside(tu_unit_t *u, const char *what) {
  const mdj_sync_t *s = &u->a->net.sync;
  int own = 0, flag = 0, stays = 0, at_once = 0, n = 8;
  double sweeps = 0;
  u->deck.quantize = 0;
  for (int i = 0; i < n; i++) {
    const double part = (i - 3.4) * 0.12;
    double before = 0, after = 0, later = 0;
    u->deck.hot[0] = (uint32_t)(deck_at(u) + (30 + part) * u->beat_frames);
    const double at = now_s();
    tu_apart((at - 0.03) * 1e6, &before);
    tu_key(1, K_HOT1);
    wait_s(0.3);
    tu_apart((at + 0.1) * 1e6, &after);
    flag += (tu_flags[1] & (MDJ_PL_F_BPMSYNC | MDJ_PL_F_SYNC)) == (MDJ_PL_F_BPMSYNC | MDJ_PL_F_SYNC);
    wait_s(8);
    tu_apart((now_s() - 0.1) * 1e6, &later);
    at_once += fabs(fabs(after - before) - fabs(part) * beat_s() * 1000) < 3;
    stays += fabs(later - after) < 1.5;
    own += s->bpm_sync;
    sweeps = fmax(sweeps, bent(at + 0.2, now_s() - 0.1));
    tu_key(1, K_SYNC);
    tu_key(1, K_SYNC);
    wait_s(2);
  }
  CHECK(
      own == n && flag == n && at_once == n && stays == n && sweeps < (tu_c.keylock ? 0.5 : 0.02),
      "%s, QUANTIZE off, eight hot cues off the beat: at once (%d), and the beat stays where the DJ put it (%d), the tempo the master's (%.3f %%); its status says tempo only within 0.3 s (%d)",
      what, at_once, stays, sweeps, flag);
}

/* ... one that comes down on the beat all the same */
static void hot_cues_on_it(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  int kept = 0;
  double most = 0;
  for (int i = 0; i < 4; i++) {
    u->deck.hot[0] = (uint32_t)(deck_at(u) - (20 + 0.002 * (i - 1.5)) * u->beat_frames);
    const double at = now_s();
    tu_key(1, K_HOT1);
    wait_s(3);
    kept += !s->bpm_sync;
    most = fmax(most, tu_gave(at + 0.05, now_s() - 0.1, 0).most);
  }
  CHECK(kept == 4 && most < ON_BEAT,
        "... four that come down on the beat, within 1.5 ms: the deck stays in BEAT SYNC (%d), %.1f ms off at most",
        kept, most);
}

/* one that has waited for its place in the beat: made in the render, the beat kept (the other half's word for it) */
static void hot_cues_that_waited(tu_unit_t *u) {
  int kept = 0;
  const long log = ftell(stderr);
  for (int i = 0; i < 4; i++) {
    mdj_deck_seek(&u->deck, (uint32_t)(deck_at(u) + 12 * u->beat_frames));
    u->deck.jump_kept_beat = 1;
    wait_s(1.5);
    kept += !u->a->net.sync.bpm_sync;
  }
  CHECK(kept == 4 && !log_count(log, "sync: ", "skipped") && !log_count(log, "sync: ", "BPM SYNC"),
        "... and four that waited for it: nothing ends, nothing skips");
}

/* in the middle of a slide after the master's jump a hot cue that comes down on the master's beat: there is nothing
 * left to slide for */
static void hot_cues_in_a_slide(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  int slid = 0, ended = 0;
  double most = 0;
  for (int i = 0; i < 4; i++) {
    tu_jump(0, i % 2 ? 0.3 : -0.3);
    if (!slide_begins(u))
      break;
    wait_s(0.5 + 0.1 * i);
    double off = 0;
    tu_apart((now_s() - 0.01) * 1e6, &off);
    slid += fabs(off) > 50;
    /* (what is queued slides on for a buffer's time) */
    const double bends = (double)u->deck.clk.pitch_q16 / s->target_q16 - 1;
    u->deck.hot[0] = (uint32_t)(deck_at(u) - (12 + off / 1000 / beat_s() + bends * 0.03 / beat_s()) * u->beat_frames);
    const double at = now_s();
    tu_key(1, K_HOT1);
    wait_s(3);
    ended += !s->bpm_sync;
    most = fmax(most, tu_gave(at + 0.1, now_s() - 0.1, 0).most);
  }
  CHECK(
      slid == 4 && ended == 4 && most < ON_BEAT + 2,
      "... and four of them in the middle of a slide: it is over, and the deck stays on the beat (%d in BEAT SYNC, %.1f ms off at most)",
      ended, most);
}

/* held in SLIP: the deck is elsewhere for a moment, and the track goes on behind it, on the beat */
static void hot_cues_in_slip(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  int right = 0;
  double out = 0;
  mdj_slip_set(&u->deck, 1);
  const long log = ftell(stderr);
  for (int i = 0; i < 4; i++) {
    u->deck.hot[0] = (uint32_t)(deck_at(u) + (9.3 + 0.13 * i) * u->beat_frames);
    tu_key(1, K_HOT1);
    wait_s(0.7 + 0.1 * i);
    right += u->deck.slipping && !s->bpm_sync && u->deck.clk.pitch_q16 == s->target_q16;
    const double at = now_s();
    key_up(1, K_HOT1);
    wait_s(1.2);
    out = fmax(out, tu_gave(at + QUEUE_S + BUSY_S, now_s() - 0.1, 0).out);
    right += !s->bpm_sync;
  }
  mdj_slip_set(&u->deck, 0);
  CHECK(
      right == 8 && out < 0.001 && !log_count(log, "sync: ", "skipped"),
      "four hot cues held in SLIP, off the beat: not pulled, no timing of the DJ's own, and back on the beat as they are let go");
}

/* SLIP switched off while a hot cue is held in it, or a hot loop runs: the deck stays there, beside the beat, and
 * that is put right at once, by the skip. And the sync works on: SYNC pressed on a deck beside the beat is answered
 * as ever */
static void slip_off_in_it(tu_unit_t *u) {
  int once = 0, n = 6;
  double out = 0, later = 0;
  for (int i = 0; i < n; i++) {
    const uint32_t in = (uint32_t)(deck_at(u) + (9.3 + 0.06 * i) * u->beat_frames);
    u->deck.hot[0] = in;
    u->deck.hot_out[0] = i % 2 ? in + (uint32_t)(2 * u->beat_frames) : MDJ_NOCUE;
    mdj_slip_set(&u->deck, 1);
    tu_key(1, K_HOT1);
    wait_s(0.6 + 0.1 * i);
    const long log = ftell(stderr);
    double at = now_s();
    tu_key(1, K_SLIP);
    wait_s(1);
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
    once += log_count(log, "sync: on the beat of", "skipped") == 1 && !u->a->net.sync.bpm_sync;
    key_up(1, K_HOT1);
    if (i % 2)
      tu_key(1, K_RELOOP);
    wait_s(0.5);
    tu_key(1, K_SYNC);
    tu_jump(1, 0.3);
    wait_s(0.5);
    at = now_s();
    tu_key(1, K_SYNC);
    wait_s(1);
    later = fmax(later, tu_gave(at, now_s() - 0.1, 0).out);
  }
  u->deck.hot_out[0] = MDJ_NOCUE;
  CHECK(
      once == n && out < 0.085 && later < 0.085,
      "SLIP switched off while a hot cue is held in it, or a hot loop runs, six times: one skip (%d), on the beat after %.0f ms at most; and SYNC pressed after that puts the deck on it after %.0f",
      once, out * 1000, later * 1000);
}

/* QUANTIZE on, and it did not wait: BEAT JUMP goes from the beat before, so it leaves the beat by what of it has gone.
 * And when its beat is judged again */
static void beat_jumps(tu_unit_t *u) {
  int kept = 0;
  double out = 0;
  u->deck.quantize = 1;
  for (int i = 0; i < 8; i++) {
    wait_s(0.7 + 0.42 * late_chance(4, 23, (uint64_t)i));
    const double at = now_s();
    tu_key(1, i % 2 ? K_BEAT_JUMP_BACK : K_BEAT_JUMP_FWD);
    wait_s(1.5);
    kept += !u->a->net.sync.bpm_sync;
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
  }
  CHECK(kept == 8 && out < 0.085,
        "QUANTIZE on, eight BEAT JUMPs from somewhere in a beat: on the beat after %.0f ms at most, BEAT SYNC stays",
        out * 1000);
  tu_after_pass = look_first;
  first_asked = first_there = 0;
  for (int i = 0; i < 60; i++) {
    tu_key(1, i % 2 ? K_BEAT_JUMP_BACK : K_BEAT_JUMP_FWD);
    wait_s(0.31 + 0.0017 * i);
  }
  tu_after_pass = 0;
  CHECK(
      first_asked > 15 && first_there == first_asked,
      "after sixty more: when our beat is judged again the DAC has got there, by the output clock's own word (%d of %d)",
      first_there, first_asked);
}

static void part_jumps(void) {
  static const int HOW[2] = {6, 2}; /* with MASTER TEMPO at 80 BPM, and without at 174 */
  for (int i = 0; i < 2; i++) {
    tu_cfg_t c = starting(&START[HOW[i]]);
    c.bpm[0] = PAIR[i * 2][0];
    c.bpm[1] = PAIR[i * 2][1];
    tu_begin(&c);
    tu_run(45);
    hot_cues_beside(&TU[1], START[HOW[i]].what);
    hot_cues_on_it(&TU[1]);
    tu_end();
  }
  const tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  hot_cues_beside(u, "CDJ mode");
  hot_cues_on_it(u);
  hot_cues_that_waited(u);
  hot_cues_in_a_slide(u);
  hot_cues_in_slip(u);
  slip_off_in_it(u);
  beat_jumps(u);
  tu_end();
}

/* ---------- preview ---------- */
static int64_t pv_passes, pv_pulled;

static void look_pulled(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  if (u->id != 1 || !u->deck.cue_held)
    return;
  pv_passes++;
  pv_pulled += s->pitch_q16 != s->target_q16 || u->deck.clk.pitch_q16 != s->target_q16;
}

static void part_preview(void) {
  static const int WAYS[3] = {0, 3, 5};
  for (int v = 0; v < 3; v++) {
    tu_cfg_t c = starting(&START[WAYS[v]]);
    tu_begin(&c);
    tu_run(45);
    double out = 0, most = 0, silent = 0;
    tu_unit_t *u = &TU[1];
    int previews = 0, stands = 0, own = 0;
    pv_passes = pv_pulled = 0;
    tu_key(1, K_PLAY);
    for (int i = 0; i < 16; i++) {
      int keep = i >= 8; /* eight let go, eight kept going by PLAY */
      wait_s(0.7 + 0.42 * late_chance(4, 9, (uint64_t)i));
      tu_cur = u;
      pthread_mutex_lock(&u->a->dk.mx);
      mdj_deck_seek(&u->deck, (uint32_t)(40 * u->beat_frames));
      u->deck.cue = mdj_pos(&u->deck);
      mdj_stut_cue(&u->deck); /* (standing on its cue point, as CUE leaves a deck) */
      pthread_mutex_unlock(&u->a->dk.mx);
      wait_s(0.1);
      tu_after_pass = look_pulled;
      tu_key(1, K_CUE);
      previews += u->deck.clk.playing && u->deck.cue_held;
      wait_s(1.1);
      /* (some nudged into place by ear meanwhile) */
      if (i % 4 == 3)
        for (int ms = 0; ms < 100; ms++) {
          tu_jog(1, 4, 0);
          wait_s(0.001);
        }
      wait_s(0.4);
      double at = now_s();
      if (keep)
        tu_key(1, K_PLAY);
      key_up(1, K_CUE);
      tu_after_pass = 0;
      if (!keep) {
        wait_s(0.1);
        stands += !u->deck.clk.playing && mdj_pos(&u->deck) == u->deck.cue;
        continue;
      }
      wait_s(1.7);
      own += !u->deck.clk.playing || u->a->net.sync.bpm_sync;
      tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.1);
      out = fmax(out, h.out);
      most = fmax(most, h.most);
      silent = fmax(silent, h.silent);
      tu_key(1, K_PLAY);
    }
    CHECK(
        previews == 16 && stands == 8 && pv_passes > 2000 && !pv_pulled,
        "%s: CUE held on a synced deck, sixteen times: the preview at the match to the last bit in every pass (%d of %d not), and back on the cue point (%d of 8)",
        START[WAYS[v]].what, (int)pv_pulled, (int)pv_passes, stands);
    CHECK(out < 0.085 && most < ON_BEAT && !silent && !own,
          "... PLAY that keeps the preview going: on the beat %.0f ms after it at most, %.1f ms off then, no hole",
          out * 1000, most);
    tu_end();
  }
}

/* ---------- hand ---------- */
/* the platter turned back and forth by hand for so many seconds, the top touched, and let go when it stands */
static void scratch(double seconds) {
  for (int ms = 0; ms < (int)(seconds * 1000); ms++) {
    int still = ms > (int)(seconds * 1000) - 150;
    tu_jog(1, still ? 0 : (ms / 160) % 2 ? -9 : 9, 1);
    wait_s(0.001);
  }
  tu_jog(1, 0, 0);
}

/* the platter turned at `speed` times its nominal one for so many ms, touched or not; its counts come as a slowly
 * turning wheel's do, whole ones */
static void turn(double speed, double to_speed, int ms_long, int touched) {
  double count = 0;
  int64_t sent = 0;
  for (int ms = 0; ms < ms_long; ms++) {
    count += (speed + (to_speed - speed) * ms / ms_long) * 3840 * 33.33 / 60 / 1000;
    int now = (int)((int64_t)floor(count) - sent);
    sent += now;
    tu_jog(1, now, touched);
    wait_s(0.001);
  }
}

/* what the hand did: the deck was let go at `at`, and has its tempo again `spins` s later. The sound from then on: when
 * it is on the beat for good, and how far off it is after that; and is every sound before that the place of before? (No
 * sound at all until it is right: a CDJ's) */
typedef struct {
  double out, most, silent, first;
  int own;
} let_go_t;

static void let_go(let_go_t *t, double at, double spins, double seconds) {
  wait_s(seconds + spins);
  tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, at + QUEUE_S + 0.06 + spins);
  t->out = fmax(t->out, h.out + QUEUE_S - spins);
  t->most = fmax(t->most, h.first < 0 ? 999 : h.most);
  t->silent = fmax(t->silent, h.silent);
  t->first = fmax(t->first, h.first + QUEUE_S);
  t->own += TU[1].a->net.sync.bpm_sync;
}

static void hand_held(const start_t *how, const double *pair) {
  tu_cfg_t c = starting(how);
  c.bpm[0] = pair[0];
  c.bpm[1] = pair[1];
  tu_begin(&c);
  watch_beat();
  tu_run(45);
  const double spins = c.start_ms > 0 ? c.start_ms / 1000 + 0.012 + (c.keylock ? 0.1 : 0) : 0;
  let_go_t held = {0}, scratched = {0};
  for (int i = 0; i < 8; i++) {
    for (int ms = 0; ms < 600 + 57 * i; ms++) {
      tu_jog(1, 0, 1);
      wait_s(0.001);
    }
    tu_jog(1, 0, 0);
    let_go(&held, now_s(), spins, 1.5);
  }
  for (int i = 0; i < 8; i++) {
    scratch(0.5 + 0.063 * i);
    let_go(&scratched, now_s(), spins, 1.5);
  }
  CHECK(
      held.most < ON_BEAT && held.first < 0.075 && !held.own && (spins || held.out < QUEUE_S + 0.001),
      "%s, %.0f BPM behind %.0f: the platter held for 0.6 to 1 s and let go, eight times: it sounds after %.0f ms, %s, %.1f ms off the beat",
      how->what, pair[1], pair[0], held.first * 1000,
      spins ? "and once it has its tempo it is right" : "from the right place at once", held.most);
  CHECK(scratched.most < ON_BEAT && scratched.first < 0.075 && !scratched.own,
        "... after a scratch of 0.5 to 1 s, eight times: the same (%.0f ms), %.1f ms off", scratched.first * 1000,
        scratched.most);
  tu_after_pass = 0;
  tu_end();
}

/* the platter stands, and is read so for a while */
static void platter_stands(int ms_long) {
  for (int ms = 0; ms < ms_long; ms++) {
    tu_jog(1, 0, 0);
    wait_s(0.001);
  }
}

/* let go of a platter that turns, slower than the tempo: it plays on at once; the skip comes with the next pass. (The
 * platter stops as it is let go; the last four times no read comes after that) */
static void hand_turning(void) {
  let_go_t slow = {0}, unread = {0};
  for (int i = 0; i < 8; i++) {
    turn(0.5, 0.5, 400 + 37 * i, 1);
    const double at = now_s();
    platter_stands(i < 4 ? 150 : 1);
    let_go(i < 4 ? &slow : &unread, at, i < 4 ? 0.03 : 0.15, 1.5);
  }
  CHECK(
      slow.out < 0.085 && slow.most < ON_BEAT && !slow.own,
      "VINYL, let go of a platter turning at half speed: it plays on at once, and is on the beat after %.0f ms, %.1f ms off",
      (slow.out + 0.03) * 1000, slow.most);
  CHECK(unread.out < 0.085 && unread.most < ON_BEAT && !unread.own,
        "... and no read of the platter after that: after %.0f ms", (unread.out + 0.15) * 1000);
}

/* A backspin: the platter goes on back by itself, and the track with it, until it stands; then it starts. Spun
 * forwards: the track follows down to its tempo; and the platter turns on, slower and slower, which bends the tempo and
 * is no nudge of the DJ's */
static void hand_spins(void) {
  let_go_t coast = {0}, fast = {0};
  for (int i = 0; i < 8; i++) {
    turn(-2.5, -3, 200, 1);
    turn(-3, 0, 500 + 40 * i, 0);
    const double at = now_s();
    platter_stands(150);
    let_go(&coast, at, 0.1, 1.5);
  }
  CHECK(coast.most < ON_BEAT && coast.out < 0.1 && !coast.own,
        "... a backspin and its coast: on the beat %.0f ms after the platter stands at most, %.1f ms off",
        (coast.out + 0.1) * 1000, coast.most);
  for (int i = 0; i < 8; i++) {
    turn(2, 2.5, 200, 1);
    turn(2.5, 0, 700 + 40 * i, 0);
    const double at = now_s();
    platter_stands(150);
    let_go(&fast, at, 0.1, 1.5);
  }
  CHECK(
      fast.most < ON_BEAT && fast.out < 0.1 && !fast.own,
      "... spun forwards: on the beat %.0f ms after the platter stands at most, %.1f ms off; the turning on is no nudge",
      (fast.out + 0.1) * 1000, fast.most);
}

/* touches so short that no pass of the main loop may see them: of a platter that stands; and of one that turns at half
 * speed, which costs the deck half of their time */
static void hand_touches(void) {
  let_go_t still = {0}, turning = {0};
  for (int i = 0; i < 32; i++) {
    wait_s(0.3 + 0.031 * late_chance(4, 24, (uint64_t)i));
    turn(i % 2 ? 0.5 : 0, i % 2 ? 0.5 : 0, i % 2 ? 26 : 8, 1);
    const double at = now_s();
    platter_stands(40);
    let_go(i % 2 ? &turning : &still, at, 0, 1);
  }
  CHECK(
      still.most < ON_BEAT && still.out < 0.085 && still.silent < 0.07 && !still.own,
      "... sixteen touches of 8 ms, which the main loop's passes can miss: on the beat after %.0f ms at most (silent for %.0f)",
      still.out * 1000, still.silent * 1000);
  CHECK(turning.most < ON_BEAT && turning.out < 0.085 && !turning.own,
        "... sixteen of 26 ms, the platter turning at half speed: on the beat after %.0f ms at most",
        turning.out * 1000);
}

/* What the main loop has not seen itself, for it was busy drawing, the deck tells it (deckskip_test): it was away for a
 * moment, and is somewhere else in its beat now. (In this model a hand cannot come and go inside a pass, so it is
 * played by hand) */
static void hand_unseen(tu_unit_t *u) {
  let_go_t t = {0};
  for (int i = 0; i < 6; i++) {
    wait_s(0.3 + 0.031 * late_chance(4, 27, (uint64_t)i));
    const double at = key_time();
    u->deck.clk.pos += (int64_t)((i % 2 ? 1 : -1) * (0.1 + 0.05 * i) * u->beat_frames) * ((int64_t)1 << 32);
    u->deck.strayed = 1;
    let_go(&t, at, 0, 1);
  }
  CHECK(t.out < 0.085 && t.most < ON_BEAT && !t.own,
        "... six that it did miss, by the deck's own word: on the beat after %.0f ms at most", t.out * 1000);
}

/* the master's beat jumps, and a hand comes down on the platter in the middle of the slide: let go, the deck is on the
 * new beat at once, and slides no more */
static void hand_in_a_slide(tu_unit_t *u) {
  let_go_t t = {0};
  int slid = 0, ended = 0;
  for (int i = 0; i < 6; i++) {
    tu_jump(0, i % 2 ? 0.3 : -0.3);
    if (!slide_begins(u))
      break;
    wait_s(0.2 + 0.2 * i);
    slid++;
    turn(0, 0, 300 + 50 * i, 1);
    const double at = now_s();
    tu_jog(1, 0, 0);
    let_go(&t, at, 0, 1.5);
    ended += u->a->net.sync.slide_end_us <= app_true_now(u->a);
  }
  CHECK(
      slid == 6 && ended == 6 && t.out < 0.085 && t.most < ON_BEAT && !t.own,
      "a hand on the platter in the middle of a slide, six times: let go, the deck is on the new beat after %.0f ms at most, %.1f ms off",
      t.out * 1000, t.most);
}

/* SEARCH held on a deck that plays, and let go: PLAY's rule from where it ended (measured on a CDJ, 4 of 4) */
static void hand_search(tu_unit_t *u) {
  starts_t t = {ftell(stderr), 0, 0, 0, 0, 0, 0, 0, 0, 0};
  int bent_in_it = 0;
  for (int i = 0; i < 16; i++) {
    const int key = i % 2 ? K_SEARCH_FWD : K_SEARCH_BACK;
    wait_s(0.42 * late_chance(4, 26, (uint64_t)i));
    tu_key(1, key);
    watch_tempo();
    wait_s(0.3 + 0.03 * i);
    tu_after_pass = 0;
    bent_in_it += (int)pulled + (passes < 20);
    const double at = key_time();
    key_up(1, key);
    const double place = deck_at(u);
    wait_s(0.031);
    t.waited += mdj_deck_waits(&u->deck);
    wait_s(2);
    note_start(&t, at, place);
  }
  CHECK(
      by_plays_rule(&t) && !bent_in_it,
      "SEARCH held, and let go, sixteen times: as with PLAY: %d wait and go on from where it ended, %d start up to %.2f beat further on; after %.0f ms at most, %.1f ms off the beat, in BEAT SYNC (%d); not pulled while it is held (%d)",
      t.waited, t.on, t.most, (t.longest + QUEUE_S) * 1000, t.off, t.full, bent_in_it);
}

/* REV, and off again. With QUANTIZE both turns are on the beat, and nothing skips; without it the skip comes, half a
 * beat at most. Both as on a CDJ (FINDINGS Addendum 107 §3b) */
static void hand_rev(tu_unit_t *u) {
  for (int quantize = 1; quantize >= 0; quantize--) {
    const long log = ftell(stderr);
    let_go_t rev = {0};
    u->deck.quantize = quantize;
    for (int i = 0; i < 8; i++) {
      tu_cur = u;
      mdj_reverse(&u->deck, 1);
      WAIT_UNTIL(u->deck.reverse);
      wait_s(0.5 + 0.06 * i);
      mdj_reverse(&u->deck, 0);
      WAIT_UNTIL(!u->deck.reverse);
      let_go(&rev, now_s(), 0, 1.5);
    }
    const int skips = log_count(log, "sync: on the beat of", "skipped");
    CHECK(rev.out < 0.085 && rev.most < ON_BEAT && (quantize ? !skips : skips > 4),
          "REV, and off again, QUANTIZE %s, eight times: on the beat %.0f ms after the turn, %.1f ms off, %d skips",
          quantize ? "on" : "off", rev.out * 1000, rev.most, skips);
  }
  u->deck.quantize = 1;
}

/* our deck has played its track through. A hand that turns the platter back, or SEARCH back, and lets go: it plays on
 * by itself, and is on the beat as after any hand, any SEARCH (FINDINGS Addendum 107 §3h) */
static void hand_at_the_end(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  let_go_t back[2] = {{0}, {0}};
  int over = 0, plays = 0;
  for (int i = 0; i < 16; i++) {
    const int by_key = i & 1;
    tu_cur = u;
    mdj_deck_seek(d, TU_TRACK_FRAMES - 15000);
    WAIT_UNTIL(mdj_deck_at_end(d));
    wait_s(0.4 + 0.42 * late_chance(4, 66, (uint64_t)i));
    d->clk.ended = 0; /* (as the main loop leaves it) */
    mdj_pl_status_t says;
    app_pl_status_fill(u->a, &says);
    over += mdj_deck_at_end(d) && says.play_state == 0x11 && !(says.flags & MDJ_PL_F_PLAY);
    if (by_key) {
      tu_key(1, K_SEARCH_BACK);
      wait_s(1.2);
      key_up(1, K_SEARCH_BACK);
    } else {
      turn(-6, -6, 800, 1);
      turn(0, 0, 100, 1);
      tu_jog(1, 0, 0);
    }
    plays += d->clk.playing || mdj_deck_waits(d);
    let_go(&back[by_key], now_s(), by_key ? beat_s() / 2 : 0, 1.5);
  }
  CHECK(
      over == 16 && plays == 16 && back[0].most < ON_BEAT && back[1].most < ON_BEAT && !back[0].own && !back[1].own,
      "our track is over, and others are told so (%d of 16); the platter turned back, or SEARCH back: it plays on by itself (%d), %.1f and %.1f ms off the beat, in BEAT SYNC",
      over, plays, back[0].most, back[1].most);
}

static void hand_moves(void) {
  const tu_cfg_t c = starting(&START[1]);
  tu_begin(&c);
  tu_run(45);
  hand_turning();
  hand_spins();
  hand_touches();
  hand_unseen(&TU[1]);
  hand_in_a_slide(&TU[1]);
  hand_search(&TU[1]);
  hand_rev(&TU[1]);
  hand_at_the_end(&TU[1]);
  tu_end();
}

static void hand_with_slip(void) {
  for (int v = 0; v < 2; v++) {
    tu_cfg_t c = starting(&START[v ? 3 : 1]);
    tu_begin(&c);
    tu_run(45);
    tu_unit_t *u = &TU[1];
    let_go_t by[2];
    memset(by, 0, sizeof by);
    long log = ftell(stderr);
    for (int rev = 0; rev < 2; rev++)
      for (int i = 0; i < 8; i++) {
        tu_cur = u;
        mdj_slip_set(&u->deck, 1);
        wait_s(0.1);
        if (rev) {
          mdj_reverse(&u->deck, 1);
          wait_s(1.5 + 0.13 * i);
          mdj_reverse(&u->deck, 0);
          WAIT_UNTIL(!u->deck.slipping); /* (with QUANTIZE on the next beat) */
        } else
          scratch(1.5 + 0.13 * i);
        let_go(&by[rev], now_s(), !rev && v ? 0.477 : 0, 1.2);
        mdj_slip_set(&u->deck, 0);
        wait_s(0.5);
      }
    int skips = log_count(log, "sync: on the beat of", "skipped");
    CHECK(
        by[0].most < ON_BEAT && by[1].most < ON_BEAT && by[1].out < QUEUE_S + BUSY_S + 0.006 && by[0].silent < BUSY_S &&
            (v ? skips == 8 : !skips),
        "%s, SLIP on, eight scratches of 1.5 to 2.4 s, and REV as long: back where the track would have been, %.1f and %.1f ms off the beat; no hole, %d skips%s",
        START[v ? 3 : 1].what, by[0].most, by[1].most, skips, v ? " (for what the spin-up loses)" : "");
    tu_end();
  }
}

/* a start aimed right, and then something in the middle of its spin-up: a short touch of the platter, or the START TIME
 * knob turned */
/* SLIP on, a loop, and a scratch in it: let go the deck is put on the beat in the loop, and the track behind it stays
 * where it is. So out of the loop that is back where it would have been, and nothing skips there */
static void hand_in_slips_loop(const start_t *how) {
  const tu_cfg_t c = starting(how);
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  int loops = 0, back = 0, skips = 0;
  double most = 0;
  for (int i = 0; i < 8; i++) {
    wait_s(0.5 + 0.42 * late_chance(4, 24, (uint64_t)i));
    const double at = now_s(), from = tu_in_beats(u, deck_at(u));
    mdj_slip_set(&u->deck, 1);
    tu_key(1, K_AUTO_LOOP_4);
    wait_s(0.6);
    scratch(0.4 + 0.07 * i);
    wait_s(1.2 + spins_up());
    loops += u->deck.loop_active && tu_gave(now_s() - 0.5, now_s() - 0.1, 0).most < ON_BEAT;
    const long log = ftell(stderr);
    const double left = now_s();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    skips += log_count(log, "sync: on the beat of", "skipped");
    const double on = tu_in_beats(u, deck_at(u)) - from, passed = (now_s() - at) / beat_s();
    back += !u->deck.slipping && fabs(on - passed) < 0.1;
    most = fmax(most, tu_gave(left, now_s() - 0.1, 0).most);
    mdj_slip_set(&u->deck, 0);
  }
  CHECK(
      loops == 8 && back == 8 && !skips && most < ON_BEAT,
      "%s, SLIP on, a scratch in a loop of four beats, eight times: on the beat in the loop (%d), and out of it the track is back where it would have been (%d), %.1f ms off at most, nothing skips (%d)",
      how->what, loops, back, most, skips);
  tu_end();
}

static void hand_in_the_start(void) {
  tu_cfg_t c = starting(&START[3]);
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  double back[2] = {0, 0};
  for (int knob = 0; knob < 2; knob++)
    for (int i = 0; i < 8; i++) {
      tu_key(1, K_PLAY);
      wait_s(0.6 + 0.42 * late_chance(4, 10, (uint64_t)i));
      tu_key(1, K_PLAY);
      while (!u->deck.clk.playing)
        wait_s(0.001);
      wait_s(0.23);
      if (knob)
        u->deck.start_frames = (int)(330 * 44.1);
      else
        for (int ms = 0; ms < 60; ms++) {
          tu_jog(1, 0, 1);
          wait_s(0.001);
        }
      if (!knob)
        tu_jog(1, 0, 0);
      double at = now_s();
      wait_s(4);
      back[knob] = fmax(back[knob], tu_gave(at, now_s() - 0.1, 0).out);
      u->deck.start_frames = (int)(465 * 44.1);
    }
  CHECK(
      back[0] < 0.58,
      "the platter touched for 60 ms in the middle of a spin-up of 465, eight times: on the beat as it has its tempo, %.2f s after that at most",
      back[0]);
  CHECK(back[1] > 0.1 && back[1] < 2.6,
        "... the START TIME knob turned from 465 to 330 there: in after %.1f s at most, by the slide", back[1]);
  tu_end();
}

static void part_hand(void) {
  for (int i = 1; i < 5; i++)
    hand_held(&START[i], PAIR[i % 3]);
  hand_held(&START[6], PAIR[1]);
  beat_was_right();
  hand_moves();
  hand_with_slip();
  hand_in_slips_loop(&START[1]);
  hand_in_slips_loop(&START[2]);
  hand_in_the_start();
}

/* ---------- loop ---------- */
static int64_t lp_passes, lp_pulled, lp_flag;

static void look_loop(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  if (u->id != 1 || !u->deck.loop_active)
    return;
  lp_passes++;
  lp_pulled += u->deck.clk.pitch_q16 != s->target_q16;
  lp_flag += (tu_flags[1] & MDJ_PL_F_PLAY) != 0;
}

/* a loop set with the playhead in it: so many beats long */
static void set_loop(double beats) {
  mdj_deck_t *d = &TU[1].deck;
  uint32_t in = mdj_pos(d);
  mdj_loop_set(d, in, in + (int64_t)(beats * TU[1].beat_frames + 0.5));
  d->loop_active = 1;
  if (d->slip)
    d->slipping = 1;
}

static const double UNEVEN[8] = {1.3, 3.7, 0.62, 2.45, 4.17, 0.5, 0.25, 1.93};

/* loops that are not whole beats: at the master's tempo in them, and not pulled; on the beat as they are left */
static void loops_uneven(tu_unit_t *u, const char *what) {
  double out = 0, most = 0, silent = 0;
  int own = 0;
  lp_passes = lp_pulled = 0;
  tu_after_pass = look_loop;
  for (int i = 0; i < 16; i++) {
    set_loop(UNEVEN[i % 8]);
    wait_s(1.7 + 0.21 * i);
    const double at = now_s();
    tu_key(1, K_RELOOP); /* (looping: out of it) */
    wait_s(1.5);
    tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.1);
    out = fmax(out, h.out);
    most = fmax(most, h.most);
    silent = fmax(silent, h.silent);
    own += u->a->net.sync.bpm_sync;
  }
  tu_after_pass = 0;
  CHECK(
      lp_passes > 5000 && lp_pulled < lp_passes / 200,
      "%s: loops of 0.25 to 4.17 beats, sixteen: in them the deck has the master's tempo and is not pulled (%d of %d passes not)",
      what, (int)lp_pulled, (int)lp_passes);
  CHECK(out < 0.085 && most < ON_BEAT && !silent && !own,
        "... out of each it is on the beat after %.0f ms at most, %.1f ms off then", out * 1000, most);
}

/* loops of whole beats: on the beat in them as well, and out of them no skip */
static void loops_even(tu_unit_t *u) {
  int even = 0;
  double most = 0;
  const long log = ftell(stderr);
  for (int i = 0; i < 4; i++) {
    set_loop(1 << i);
    const double at = now_s();
    wait_s(4.5);
    even += mdj_loop_even(&u->deck);
    tu_key(1, K_RELOOP);
    wait_s(1);
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  CHECK(even == 4 && most < ON_BEAT && !log_count(log, "sync: on the beat of", "skipped"),
        "... loops of 1, 2, 4 and 8 beats: on the beat in them and after (%.1f ms off at most), nothing skips", most);
}

/* SYNC pressed in such a one: a skip, and the deck stays in the loop */
static void loops_sync(tu_unit_t *u) {
  int stays = 0;
  double out = 0;
  for (int i = 0; i < 8; i++) {
    tu_key(1, K_SYNC);
    tu_jump(1, 0.13 + 0.1 * i);
    wait_s(0.5);
    set_loop(i % 2 ? 1 : 4);
    wait_s(0.3);
    const double at = now_s();
    tu_key(1, K_SYNC);
    wait_s(2.5);
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
    const uint32_t here = mdj_pos(&u->deck);
    stays += u->deck.loop_active && here >= u->deck.loop_in && here < u->deck.loop_out;
    tu_key(1, K_RELOOP);
    wait_s(0.5);
  }
  CHECK(
      out < 0.085 && stays == 8,
      "... SYNC pressed in a loop of 4 beats and of 1, eight times: on the beat after %.0f ms at most, and still in the loop (%d)",
      out * 1000, stays);
}

/* SLIP: the track goes on behind an uneven loop, on the beat */
static void loops_in_slip(tu_unit_t *u) {
  double out = 0;
  const long log = ftell(stderr);
  for (int i = 0; i < 4; i++) {
    mdj_slip_set(&u->deck, 1);
    set_loop(UNEVEN[i]);
    wait_s(2 + 0.3 * i);
    const double at = now_s();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    out = fmax(out, tu_gave(at + QUEUE_S + BUSY_S, now_s() - 0.1, 0).out);
    mdj_slip_set(&u->deck, 0);
  }
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(out < 0.001 && !skips,
        "... with SLIP on: back where the track would have been, on the beat, nothing skips (%d)", skips);
}

/* an uneven loop in SLIP, until the deck is beside the beat in it: is it? */
static int slips_beside(tu_unit_t *u, int i) {
  double off = 0;
  mdj_slip_set(&u->deck, 1);
  tu_key(1, i % 2 ? K_AUTO_LOOP_1_4 : K_AUTO_LOOP_1_2);
  wait_s(0.8 + 0.11 * i);
  tu_apart((now_s() - 0.01) * 1e6, &off);
  return fabs(off) > 20;
}

/* an end of a loop of whole beats is moved by 33 ms, with LOOP IN or LOOP OUT and SEARCH (the jog does the same). So
 * the loop comes to run beside the beat: nothing pulls the deck in it, and out of it the skip has it on the beat again,
 * or with SLIP on it is where the track would have been */
static void loops_moved(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  int moved = 0, still = 0, skips[2] = {0, 0};
  double out[2] = {0, 0};
  for (int i = 0; i < 8; i++) {
    const int slip = i & 1, key = i & 2 ? K_LOOP_IN : K_LOOP_OUT;
    mdj_slip_set(d, slip);
    set_loop(i & 4 ? 1 : 2);
    wait_s(0.6);
    const uint32_t was = d->loop_out - d->loop_in, step = d->rate / 150;
    tu_key(1, key);
    for (int k = 0; k < 5; k++) {
      tu_key(1, key == K_LOOP_IN ? K_SEARCH_BACK : K_SEARCH_FWD);
      wait_s(0.05);
      key_up(1, key == K_LOOP_IN ? K_SEARCH_BACK : K_SEARCH_FWD);
      wait_s(0.05);
    }
    moved += d->loop_out - d->loop_in == was + 5 * step && !d->scan;
    tu_key(1, key);
    const long log = ftell(stderr);
    lp_passes = lp_pulled = 0;
    tu_after_pass = look_loop;
    wait_s(3);
    tu_after_pass = 0;
    still += !log_count(log, "sync: on the beat of", "skipped") && d->loop_active && lp_pulled < lp_passes / 100;
    const double at = now_s();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    out[slip] = fmax(out[slip], tu_gave(at + (slip ? QUEUE_S + BUSY_S : 0), now_s() - 0.1, 0).out);
    skips[slip] += log_count(log, "sync: on the beat of", "skipped");
    mdj_slip_set(d, 0);
  }
  CHECK(
      moved == 8 && still == 8 && out[0] < 0.085 && skips[0] >= 1 && out[1] < 0.001 && !skips[1],
      "... LOOP IN and LOOP OUT in a loop of whole beats, and that end moved by 33 ms, eight times (%d): nothing pulls it (%d); out of it on the beat after %.0f ms, by the skip (%d); with SLIP on at once, without one (%d)",
      moved, still, out[0] * 1000, skips[0], skips[1]);
}

/* ... LOOP IN in such a loop takes its start in hand, and nobody turns the platter: it runs on, and out of it the deck
 * is where the track would have been */
static void loop_in_in_slip(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  int beside = 0, runs = 0;
  double out = 0;
  const long log = ftell(stderr);
  for (int i = 0; i < 4; i++) {
    beside += slips_beside(u, i);
    const uint32_t in = d->loop_in, end = d->loop_out;
    tu_key(1, K_LOOP_IN);
    wait_s(0.7);
    runs += d->slipping && d->loop_active && d->loop_in == in && d->loop_out == end;
    const double at = now_s();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    out = fmax(out, tu_gave(at + QUEUE_S + BUSY_S, now_s() - 0.1, 0).out);
    mdj_slip_set(d, 0);
  }
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      beside >= 1 && runs == 4 && out < 0.001 && !skips,
      "... LOOP IN in such a loop, and nothing moved, four times: it runs on (%d), and out of it the deck is on the beat, nothing skips (%d)",
      runs, skips);
}

/* ... CUE, and PLAY while it is held, ends the loop and the slip: the deck is put on the beat, and slides after the
 * master's jump */
static void cue_in_slip(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  int beside = 0, over = 0;
  double out = 0, slid = 0;
  for (int i = 0; i < 4; i++) {
    beside += slips_beside(u, i);
    d->cue = (uint32_t)(u->first + 20 * u->beat_frames); /* (else the loop stays: it is on its start) */
    tu_key(1, K_CUE);
    wait_s(0.05);
    key_up(1, K_CUE);
    wait_s(0.3);
    tu_key(1, K_CUE);
    wait_s(0.4);
    tu_key(1, K_PLAY);
    key_up(1, K_CUE);
    const double at = now_s();
    wait_s(1.5);
    over += !d->slipping && !d->loop_active && d->clk.playing;
    out = fmax(out, tu_gave(at + QUEUE_S, now_s() - 0.1, 0).out);
    tu_jump(0, i % 2 ? 0.3 : -0.3);
    wait_s(4);
    slid = fmax(slid, tu_gave(now_s() - 0.5, now_s() - 0.1, 0).most);
    mdj_slip_set(d, 0);
    wait_s(0.5);
  }
  CHECK(
      beside >= 1 && over == 4 && out < 0.085 && slid < ON_BEAT,
      "... CUE in such a loop, and PLAY, four times: the slip is over (%d), the deck is on the beat %.0f ms after the key, and four seconds after a jump of the master's again (%.1f ms off)",
      over, out * 1000, slid);
}

/* A loop that has come to run beside the beat, in BEAT SYNC: for six seconds it stays where it is, at the master's
 * tempo; then it is left, and the deck skips onto the beat. (Measured on a CDJ: Addendum 107 §6) */
typedef struct {
  int apart, stays, full, right, passes, pulled;
  double out, most;
} beside_t;

static void loop_beside(tu_unit_t *u, beside_t *b) {
  double early = 0, late = 0;
  tu_apart((now_s() - 0.05) * 1e6, &early);
  watch_tempo();
  wait_s(6);
  tu_after_pass = 0;
  tu_apart((now_s() - 0.05) * 1e6, &late);
  b->apart += fabs(early) > 30;
  b->stays += fabs(late - early) < 1.5 && u->deck.loop_active;
  b->full += !u->a->net.sync.bpm_sync &&
             (tu_flags[1] & (MDJ_PL_F_SYNC | MDJ_PL_F_BPMSYNC | MDJ_PL_F_PLAY)) == (MDJ_PL_F_SYNC | MDJ_PL_F_PLAY);
  b->passes += (int)passes;
  b->pulled += (int)pulled;
  const double at = now_s();
  tu_key(1, K_RELOOP);
  wait_s(1.5);
  tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.1);
  b->right += !h.silent && u->a->net.sync.locked;
  b->out = fmax(b->out, h.out);
  b->most = fmax(b->most, h.most);
}

/* ... a loop of four beats halved in its second half, QUANTIZE off */
static void loops_halved(tu_unit_t *u) {
  static const double AT[6] = {2.2, 2.35, 2.6, 2.75, 3.3, 3.6};
  beside_t b = {0};
  u->deck.quantize = 0;
  for (int i = 0; i < 6; i++) {
    set_loop(4);
    const double in = u->deck.loop_in;
    while ((deck_at(u) - in) / u->beat_frames < AT[i])
      wait_s(0.002);
    tu_key(1, K_LOOP_HALF);
    wait_s(0.6);
    loop_beside(u, &b);
  }
  u->deck.quantize = 1;
  CHECK(
      b.apart == 6 && b.stays == 6 && b.full == 6 && b.passes > 4000 && !b.pulled,
      "... a loop halved in its second half without QUANTIZE, six times: beside the beat (%d), and nothing pulls it while it runs (%d; %d of %d passes), in BEAT SYNC (%d)",
      b.apart, b.stays, b.pulled, b.passes, b.full);
  CHECK(b.right == 6 && b.out < 0.085 && b.most < ON_BEAT,
        "... out of it: on the beat after %.0f ms at most, %.1f ms off then", b.out * 1000, b.most);
}

/* ... the same with SLIP on, and SYNC pressed in the loop: the deck is on the beat at once, in the loop. The track
 * behind it is where it was, on the beat already: out of the loop it is back there */
static void loops_halved_in_slip(tu_unit_t *u) {
  int back = 0, skips = 0;
  double out = 0, most = 0;
  for (int i = 0; i < 4; i++) {
    wait_s(0.5);
    const double at = now_s(), from = tu_in_beats(u, deck_at(u));
    mdj_slip_set(&u->deck, 1);
    set_loop(4);
    const double in = u->deck.loop_in;
    u->deck.quantize = 0;
    WAIT_UNTIL((deck_at(u) - in) / u->beat_frames > 2.2 + 0.15 * i);
    tu_key(1, K_LOOP_HALF);
    u->deck.quantize = 1;
    wait_s(1.5);
    tu_key(1, K_SYNC);
    wait_s(0.3);
    const double pressed = now_s();
    tu_key(1, K_SYNC);
    wait_s(1.2);
    out = fmax(out, tu_gave(pressed, now_s() - 0.1, 0).out);
    const long log = ftell(stderr);
    const double left = now_s();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    skips += log_count(log, "sync: on the beat of", "skipped");
    const double on = tu_in_beats(u, deck_at(u)) - from, passed = (now_s() - at) / beat_s();
    back += !u->deck.slipping && fabs(on - passed) < 0.15;
    most = fmax(most, tu_gave(left, now_s() - 0.1, 0).most);
    mdj_slip_set(&u->deck, 0);
  }
  CHECK(
      out < 0.085 && back == 4 && !skips && most < ON_BEAT,
      "... with SLIP on, and SYNC pressed in it, four times: on the beat after %.0f ms at most; out of it the track is back where it would have been (%d), %.1f ms off at most, nothing skips (%d)",
      out * 1000, back, most, skips);
}

/* ... the master's beat jumps while the deck runs in a loop. A slide that is under way when a loop is set goes on to
 * its end */
static void loops_master_jumps(tu_unit_t *u) {
  beside_t b = {0};
  for (int i = 0; i < 4; i++) {
    set_loop(i % 2 ? 2 : 4);
    wait_s(1);
    tu_jump(0, i % 2 ? 0.2 + 0.1 * i : -0.2 - 0.1 * i);
    wait_s(1.5);
    loop_beside(u, &b);
  }
  CHECK(
      b.apart == 4 && b.stays == 4 && b.full == 4 && b.passes > 2500 && !b.pulled && b.right == 4 && b.out < 0.085 &&
          b.most < ON_BEAT,
      "... the master's beat jumps by 0.2 to 0.5 while it runs in a loop, four times: the same, and out of it on the beat after %.0f ms at most, %.1f ms off",
      b.out * 1000, b.most);
  const mdj_sync_t *s = &u->a->net.sync;
  double most = 0;
  int slid = 0;
  for (int i = 0; i < 2; i++) {
    tu_jump(0, i ? 0.3 : -0.3);
    if (!slide_begins(u))
      break;
    wait_s(0.7);
    set_loop(4);
    /* (the slide is over after 1.3 of them; what it leaves, 4.7 ms seen, is held in within half a second) */
    wait_s(2.8);
    slid += !s->loop_apart && s->locked;
    most = fmax(most, tu_gave(now_s() - 1, now_s() - 0.1, 0).most);
    tu_key(1, K_RELOOP);
    wait_s(1);
  }
  CHECK(
      slid == 2 && most < ON_BEAT,
      "... a loop set in the middle of a slide: the slide goes on to its end, and half a second later the deck is on the beat in the loop (%.1f ms off)",
      most);
}

static void part_loop(void) {
  for (int v = 0; v < 2; v++) {
    const start_t *how = &START[v ? 5 : 0];
    const tu_cfg_t c = starting(how);
    tu_begin(&c);
    tu_run(45);
    tu_unit_t *u = &TU[1];
    loops_uneven(u, how->what);
    loops_even(u);
    loops_sync(u);
    loops_in_slip(u);
    loop_in_in_slip(u);
    cue_in_slip(u);
    loops_moved(u);
    loops_halved(u);
    loops_halved_in_slip(u);
    loops_master_jumps(u);
    tu_end();
  }
}

/* ---------- active ---------- */
/* A memory loop that rekordbox has marked (ACTIVE LOOP) begins by itself as the deck comes to it. BEAT SYNC puts the
 * deck back and on by up to half a beat, and that is none of the DJ's doing: the loop he has just left must not begin
 * again for it, and one that the deck is put over begins all the same */
static void put_active_loop(double at, double beats) {
  const tu_unit_t *u = &TU[1];
  mdj_deck_t *d = &TU[1].deck;
  d->mem_n = 1;
  d->mem_in[0] = (uint32_t)(u->first + at * u->beat_frames);
  d->mem_out[0] = (uint32_t)(u->first + (at + beats) * u->beat_frames);
  d->mem_active[0] = 1;
}

/* the deck plays into one of so many beats, on its next beat but one */
static int comes_to_a_loop(double beats) {
  tu_unit_t *u = &TU[1];
  put_active_loop(ceil(tu_in_beats(u, deck_at(u))) + 1, beats);
  WAIT_UNTIL(u->deck.loop_active);
  return u->deck.loop_active;
}

/* left by the button at any moment of it, halved before or not */
static void active_left(tu_unit_t *u, double beats, int halves, int quantize) {
  int began = 0, again = 0;
  double out = 0;
  u->deck.quantize = quantize;
  for (int i = 0; i < 16; i++) {
    began += comes_to_a_loop(beats);
    wait_s(0.6 + 0.02 * i);
    for (int h = 0; h < halves; h++) {
      tu_key(1, K_LOOP_HALF);
      wait_s(0.4 + 0.013 * i);
    }
    wait_s(0.42 * late_chance(4, (uint64_t)(66 + halves), (uint64_t)i));
    const double at = now_s();
    tu_key(1, K_RELOOP);
    wait_s(1.6);
    again += u->deck.loop_active;
    u->deck.loop_active = 0;
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
  }
  CHECK(
      began == 16 && !again && out < 0.085,
      "an ACTIVE LOOP of %.4g beats%s, QUANTIZE %s, left at sixteen moments: it is over (begun again by itself: %d), and the deck on the beat after %.0f ms at most",
      beats,
      halves == 3   ? ", halved to 1/2"
      : halves == 4 ? ", halved to 1/4"
                    : "",
      quantize ? "on" : "off", again, out * 1000);
  u->deck.quantize = 1;
}

/* ... and when the DJ takes the deck back before it himself, it begins again, as on a CDJ: by hand, by a hot cue, and
 * by a hot cue on the deck that he has just paused */
static void active_again(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  int over = 0, begins[3] = {0, 0, 0};
  for (int i = 0; i < 18; i++) {
    comes_to_a_loop(1.4);
    wait_s(1 + 0.42 * late_chance(4, 71, (uint64_t)i));
    tu_key(1, K_RELOOP);
    wait_s(0.035);
    over += !d->loop_active;
    d->hot[0] = (uint32_t)(d->mem_in[0] - 1.5 * u->beat_frames);
    if (i % 3 == 0) {
      turn(-2, -2, 900, 1);
      turn(0, 0, 150, 1);
      tu_jog(1, 0, 0);
    }
    if (i % 3 == 2)
      tu_key(1, K_PLAY);
    if (i % 3)
      tu_key(1, K_HOT1);
    WAIT_UNTIL(d->loop_active);
    begins[i % 3] += d->loop_active;
    if (d->loop_active)
      tu_key(1, K_RELOOP);
    wait_s(1);
  }
  CHECK(
      over == 18 && begins[0] == 6 && begins[1] == 6 && begins[2] == 6,
      "... taken back before it by the DJ it begins again: by hand (%d of 6), by a hot cue (%d), by a hot cue on the deck he has just paused (%d)",
      begins[0], begins[1], begins[2]);
}

/* how far our beat is ahead of the master's, in beats */
static double ahead(const tu_unit_t *u) {
  return tu_wrap(tu_in_beats(u, deck_at(u)) - master_part() - 0.026 / beat_s());
}

/* The deck has just played over the in-point, the loop not in SYNC's way: SYNC pressed, a hand let go, PLAY that
 * keeps a CUE preview going from that very point. The deck is ahead of the beat by more than that, and is put back
 * before it */
static void active_behind(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  int back[3] = {0, 0, 0}, begun = 0;
  for (int i = 0; i < 24; i++) {
    const int how = i % 3;
    const double past = 0.02 + 0.002 * i;
    d->mem_n = 0;
    if (how == 0)
      tu_key(1, K_SYNC);
    if (how == 2) {
      tu_key(1, K_PLAY);
      wait_s(0.3);
      /* (on a beat: QUANTIZE would put it there) */
      d->cue = (uint32_t)(u->first + floor(tu_in_beats(u, deck_at(u))) * u->beat_frames);
      tu_cur = u;
      mdj_deck_seek(d, d->cue);
      mdj_stut_cue(d);
      WAIT_UNTIL(fabs(tu_wrap(ahead(u) - 0.4)) < 0.01);
      tu_key(1, K_CUE);
      wait_s(past * beat_s());
      WAIT_UNTIL(mdj_pos(d) > d->cue); /* (else it is still to come to the loop's start, and takes it) */
      put_active_loop((d->cue - u->first) / u->beat_frames, 4);
      tu_key(1, K_PLAY);
      key_up(1, K_CUE);
    } else {
      if (how == 0)
        tu_jump(1, 0.32 - ahead(u));
      const double from = now_s();
      while (how == 1 && (fabs(ahead(u) - 0.32) > 0.01 || now_s() - from < 0.3)) {
        tu_jog(1, 0, 1);
        wait_s(0.001);
      }
      put_active_loop(tu_in_beats(u, deck_at(u)) - past, 4);
      if (how == 0)
        tu_key(1, K_SYNC);
      else
        tu_jog(1, 0, 0);
    }
    int before = 0;
    for (int ms = 0; ms < 80; ms++) {
      wait_s(0.001);
      before |= mdj_pos(d) < d->mem_in[0];
    }
    back[how] += before;
    wait_s(1.5);
    begun += d->loop_active;
    d->loop_active = 0;
  }
  d->mem_n = 0;
  CHECK(
      back[0] == 8 && back[1] == 8 && back[2] == 8 && !begun,
      "put back over an in-point it has just passed, by SYNC pressed (%d of 8), a hand let go (%d), PLAY under CUE (%d): the loop does not begin (%d)",
      back[0], back[1], back[2], begun);
}

/* PLAY from just before one, at any moment of the beat: the deck comes into it, whether that start waits, or lands
 * behind the in-point. With SLIP on the track goes on behind the loop from that start on, on the beat. (A loop that
 * begins in the middle of a spin-up is another matter: its slip's background has its tempo at once, and the skip makes
 * that good) */
static void active_play(tu_unit_t *u, const char *how, int slip) {
  mdj_deck_t *d = &u->deck;
  int runs = 0, over = 0, skips = 0;
  double off = 0, back = 0;
  if (d->clk.playing)
    tu_key(1, K_PLAY);
  mdj_slip_set(d, slip);
  for (int i = 0; i < 24; i++) {
    wait_s(0.3);
    const double in = 60 + i;
    put_active_loop(in, 4);
    tu_cur = u;
    mdj_deck_seek(d, (uint32_t)(u->first + (in - 0.04 - 0.018 * i) * u->beat_frames));
    wait_s(0.1 + 0.42 * late_chance(4, 72, (uint64_t)i));
    const double at = now_s();
    tu_key(1, K_PLAY);
    wait_s(0.04);
    const int lands = d->loop_active;
    over += lands;
    wait_s(1.4 + spins_up());
    runs += d->loop_active && d->loop_in == d->mem_in[0] && mdj_pos(d) >= d->loop_in && mdj_pos(d) < d->loop_out;
    off = fmax(off, tu_gave(at + QUEUE_S + beat_s() + spins_up() + 0.05, now_s() - 0.1, 0).most);
    const long log = ftell(stderr);
    const double out = key_time();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    if (lands || !slip || !spins_up()) {
      skips += log_count(log, "sync: on the beat of", "skipped");
      back = fmax(back, tu_gave(out + QUEUE_S + 0.002, now_s() - 0.1, 0).most);
    }
    tu_key(1, K_PLAY);
    if (slip)
      mdj_slip_set(d, 1);
  }
  mdj_slip_set(d, 0);
  d->mem_n = 0;
  CHECK(
      runs == 24 && over > 4 && off < ON_BEAT && !skips && back < ON_BEAT,
      "%s%s: PLAY from 0.04 to 0.45 beat before an ACTIVE LOOP, at 24 moments: it runs (%d; %d of those starts land in it), %.1f ms off the beat; out of it %.1f, and nothing skips (%d)",
      how, slip ? ", SLIP on" : "", runs, over, off, back, skips);
}

/* SLIP on, and SYNC pressed just before one, the deck behind the beat: the skip goes over its in-point; the loop runs,
 * and out of it the track is where it would have been */
static void active_skipped_over(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  int runs = 0, skips = 0;
  double back = 0;
  for (int i = 0; i < 8; i++) {
    d->mem_n = 0;
    tu_key(1, K_SYNC);
    mdj_slip_set(d, 1);
    wait_s(0.2);
    tu_jump(1, -0.36 - ahead(u));
    wait_s(0.1);
    put_active_loop(tu_in_beats(u, deck_at(u)) + 0.12 + 0.01 * i, 4);
    tu_key(1, K_SYNC);
    wait_s(1.2);
    runs += d->loop_active && d->slipping;
    const long log = ftell(stderr);
    const double out = key_time();
    tu_key(1, K_RELOOP);
    wait_s(1.2);
    skips += log_count(log, "sync: on the beat of", "skipped");
    back = fmax(back, tu_gave(out + QUEUE_S + 0.002, now_s() - 0.1, 0).most);
    mdj_slip_set(d, 0);
  }
  d->mem_n = 0;
  CHECK(
      runs == 8 && !skips && back < ON_BEAT,
      "SLIP on, SYNC pressed just before one: the skip goes into it (%d of 8), and out of it the deck is where the track would have been, %.1f ms off the beat, and nothing skips (%d)",
      runs, back, skips);
}

static void part_active(void) {
  static const int WAYS[2] = {0, 3};
  for (int w = 0; w < 2; w++) {
    const start_t *how = &START[WAYS[w]];
    const tu_cfg_t c = starting(how);
    tu_begin(&c);
    tu_run(45);
    tu_unit_t *u = &TU[1];
    for (int slip = 0; slip < 2; slip++)
      active_play(u, how->what, slip);
    tu_end();
  }
  const tu_cfg_t c = starting(&START[1]);
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  active_left(u, 1.4, 0, 1);
  active_left(u, 0.75, 0, 1);
  for (int k = 0; k < 4; k++)
    active_left(u, 4, 3 + k / 2, k % 2);
  active_again(u);
  active_behind(u);
  active_skipped_over(u);
  tu_end();
}

/* ---------- late ---------- */
/* Our deck is started while the master gives no beat, or an old one. It plays on, and nobody touches it; the master's
 * beat comes back seconds later. That has happened there, not here: the deck slides, as after any jump of the master's.
 * (Within a second and a half of the start it is the start that is put right, by the skip) */
typedef struct {
  int n, skips, slid;
  double in, most;
} back_t;

/* the master's beat is on its way: what our deck does with it */
static void note_back(back_t *t, long log) {
  const double at = now_s();
  t->n++;
  t->slid += slide_begins(&TU[1]);
  wait_s(3);
  const tu_gave_t h = tu_gave(at, now_s() - 0.1, now_s() - 0.5);
  t->in = fmax(t->in, h.out);
  t->most = fmax(t->most, h.most);
  t->skips += log_count(log, "sync: on the beat of", "skipped");
}

static void late_check(const back_t *t, const char *what) {
  CHECK(!t->skips && t->slid >= t->n - 2 && t->in < 3.4 && t->most < ON_BEAT,
        "%s, %d times: nothing skips then (%d), the deck slides (%d), in after %.1f s at most, %.1f ms off", what, t->n,
        t->skips, t->slid, t->in, t->most);
}

/* ours started again, at any moment */
static void starts_again(uint64_t i) {
  tu_key(1, K_PLAY);
  wait_s(0.4 + 0.42 * late_chance(4, 73, i));
  tu_key(1, K_PLAY);
}

/* a hand on the master's platter, for so long */
static void master_held(double seconds) {
  const double until = now_s() + seconds;
  while (now_s() < until) {
    tu_jog(0, 0, 1);
    wait_s(0.001);
  }
}

static void late_units(void) {
  tu_cfg_t c = starting(&START[1]);
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  mdj_deck_t *m = &TU[0].deck;
  back_t loop = {0}, hand = {0}, net = {0};
  m->vinyl = 1;
  for (int i = 0; i < 8; i++) {
    const uint32_t in = mdj_pos(m);
    mdj_loop_set(m, in, in + (int64_t)(1.3 * TU[0].beat_frames));
    m->loop_active = 1;
    wait_s(0.5);
    starts_again((uint64_t)i);
    const long log = ftell(stderr);
    wait_s(4);
    mdj_loop_exit(m);
    note_back(&loop, log);
  }
  late_check(&loop,
             "our deck started while the master runs in a loop of 1.3 beats, which it leaves four seconds later");
  for (int i = 0; i < 8; i++) {
    master_held(0.3);
    tu_key(1, K_PLAY);
    master_held(0.4 + 0.42 * late_chance(4, 74, (uint64_t)i));
    tu_key(1, K_PLAY);
    const long log = ftell(stderr);
    master_held(3 + 0.05 * i);
    tu_jog(0, 0, 0);
    note_back(&hand, log);
  }
  late_check(&hand, "... while a hand holds the master's platter, for three seconds more");
  /* it lets go half a second after our start: that is still the start's own */
  int skipped = 0;
  double out = 0;
  for (int i = 0; i < 8; i++) {
    master_held(0.3);
    tu_key(1, K_PLAY);
    master_held(0.4 + 0.42 * late_chance(4, 75, (uint64_t)i));
    tu_key(1, K_PLAY);
    const long log = ftell(stderr);
    master_held(0.3);
    tu_jog(0, 0, 0);
    const double at = now_s();
    wait_s(3);
    skipped += log_count(log, "sync: on the beat of", "skipped");
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
  }
  CHECK(skipped >= 6 && out < 0.7,
        "... which lets go 0.3 s after our start: the skip (%d of 8), on the beat after %.2f s at most", skipped, out);
  /* the network is silent, and the master's beat jumps meanwhile: our deck starts on the beat of before, by our clock
   * of it, and hears of the jump seconds later */
  for (int i = 0; i < 8; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.3);
    tu_silence(5);
    tu_jump(0, (i % 2 ? 1 : -1) * (0.15 + 0.04 * i));
    wait_s(0.3 + 0.42 * late_chance(4, 76, (uint64_t)i));
    tu_key(1, K_PLAY);
    wait_s(4.2);
    const long log = ftell(stderr);
    note_back(&net, log);
  }
  late_check(&net, "... while the network is silent and the master's beat jumps; the packets come four seconds later");
  if (u->a->net.sync.bpm_sync)
    CHECK(0, "our deck has left BEAT SYNC");
  tu_end();
}

/* SYNC pressed while a hand holds the master's platter, and off again within the second: nothing is due any more.
 * Pressed again seconds later, the master playing: the skip, as ever */
static void late_not_due(void) {
  const tu_cfg_t c = starting(&START[1]);
  tu_begin(&c);
  tu_run(45);
  TU[0].deck.vinyl = 1;
  int skips = 0;
  double out = 0;
  for (int i = 0; i < 4; i++) {
    tu_key(1, K_SYNC);
    master_held(0.5);
    tu_key(1, K_SYNC);
    master_held(0.6);
    tu_key(1, K_SYNC);
    tu_jog(0, 0, 0);
    wait_s(3);
    tu_jump(1, 0.15 + 0.1 * i - tu_wrap(tu_in_beats(&TU[1], deck_at(&TU[1])) - master_part()));
    wait_s(0.5 + 0.42 * late_chance(4, 79, (uint64_t)i));
    const long log = ftell(stderr);
    const double at = now_s();
    tu_key(1, K_SYNC);
    wait_s(2);
    skips += log_count(log, "sync: on the beat of", "skipped");
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
  }
  CHECK(
      skips == 4 && out < 0.085,
      "SYNC on and off within a second, the master under a hand; and on again three seconds later, four times: one skip each (%d), on the beat after %.0f ms at most",
      skips, out * 1000);
  tu_end();
}

/* a CDJ that is MASTER and stands (its status says so); ours is started, and it plays seconds later */
static void late_cdj(void) {
  tu_cfg_t c = tu_defaults();
  c.master = TU_CDJ;
  tu_begin(&c);
  tu_run(45);
  back_t t = {0};
  for (int i = 0; i < 8; i++) {
    TU[0].deck.clk.playing = 0;
    wait_s(1);
    starts_again((uint64_t)(20 + i));
    const long log = ftell(stderr);
    wait_s(3.5);
    TU[0].deck.clk.playing = 1;
    note_back(&t, log);
  }
  late_check(&t, "a CDJ is MASTER and stands; our deck is started, and the CDJ four seconds later");
  tu_end();
}

static void part_late(void) {
  late_units();
  late_not_due();
  late_cdj();
}

/* ---------- window ---------- */
/* The follower's track read from a file, through the player's own window of decoded sound (mdj_pcm.h), fed as slowly as
 * the unit's decoder feeds it, two steps a pass. Whatever the sync does with the deck, there is no hole in the sound:
 * also just after a jump to a far hot cue, where nothing is decoded behind the deck yet */
static mdj_pcm_t win;
static mdj_src_t wav;

static void decodes(tu_unit_t *u) {
  if (u->id == 1)
    for (int i = 0; i < 2; i++)
      mdj_pcm_fill_step(&win);
}

/* the deck waits at a place that it has told the decoder: that delivers now, and the main loop is away for 0.35 s in
 * this pass */
static void away_then(tu_unit_t *u) {
  if (u->id != 1 || !mdj_deck_waits(&u->deck) || win.want != mdj_pos(&u->deck))
    return;
  for (int i = 0; i < 60; i++)
    mdj_pcm_fill_step(&win);
  tu_after_pass = decodes;
  tu_spend(u, 350000);
}

static void put32(uint8_t *b, uint32_t v) {
  for (int i = 0; i < 4; i++)
    b[i] = (uint8_t)(v >> (8 * i));
}

static void make_wav(const char *path, uint32_t frames) {
  static int16_t block[4410 * 2];
  uint8_t h[44] = "RIFF\0\0\0\0WAVEfmt \20\0\0\0\1\0\2\0\0\0\0\0\0\0\0\0\4\0\20\0data";
  FILE *f = fopen(path, "wb");
  if (!f)
    exit(99);
  put32(h + 4, 36 + frames * 4);
  put32(h + 24, 44100);
  put32(h + 28, 44100 * 4);
  put32(h + 40, frames * 4);
  fwrite(h, 1, 44, f);
  for (int i = 0; i < 4410 * 2; i++)
    block[i] = (int16_t)(8000 * sin(2 * M_PI * (i / 2) / 441));
  for (uint32_t k = 0; k < frames; k += 4410)
    fwrite(block, 4, frames - k < 4410 ? frames - k : 4410, f);
  if (fclose(f))
    exit(99);
}

/* the follower's track out of that file, with two hot cues at 8 s and 87 s: each is outside the window from the
 * other */
static void window_opens(const char *path, int keylock) {
  tu_cfg_t c = tu_defaults();
  c.vinyl = 1;
  c.keylock = keylock;
  tu_begin(&c);
  tu_run(10);
  const tu_unit_t *u = &TU[1];
  mdj_deck_t *d = &TU[1].deck;
  if (mdj_src_open(&wav, path, MDJ_MP3_TRIM_NONE) || mdj_pcm_init(&win, &wav, 60, 20))
    exit(99);
  d->clk.src = 0; /* (its sound comes out of the window, not out of memory) */
  d->clk.win = &win;
  d->clk.src_frames = 44100 * 100;
  d->clk.playing = 0;
  mdj_deck_seek(d, 44100 * 8);
  for (int i = 0; i < 400; i++)
    mdj_pcm_fill_step(&win);
  const uint32_t cue[2] = {(uint32_t)(u->first + 20 * u->beat_frames), (uint32_t)(u->first + 205 * u->beat_frames)};
  mdj_pcm_set_cues(&win, cue, 2, 2);
  for (int i = 0; i < 4000; i++)
    mdj_pcm_fill_step(&win);
  d->hot[0] = cue[0];
  d->hot[1] = cue[1];
  d->quantize = 1;
  win.underruns = 0;
  tu_after_pass = decodes;
}

static void window_closes(void) {
  mdj_deck_t *d = &TU[1].deck;
  tu_after_pass = 0;
  d->clk.win = 0;
  d->clk.src = tu_zeros;
  mdj_pcm_free(&win);
  mdj_src_close(&wav);
  tu_end();
}

/* there and back: PLAY, SYNC off and on beside the beat, a hand, and the far cue */
static void window_moves(tu_unit_t *u, const char *how) {
  mdj_deck_t *d = &u->deck;
  double out = 0;
  int far = 0;
  for (int i = 0; i < 12; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.8);
    if (!d->clk.playing)
      tu_key(1, K_PLAY);
    wait_s(0.7 + 0.42 * late_chance(4, 41, (uint64_t)i));
    tu_key(1, K_SYNC);
    tu_jump(1, (i - 5.4) * 0.09);
    wait_s(0.1);
    tu_key(1, K_SYNC);
    wait_s(0.3);
    for (int ms = 0; ms < 120; ms++) {
      tu_jog(1, 0, 1);
      wait_s(0.001);
    }
    tu_jog(1, 0, 0);
    wait_s(0.7);
    const double at = now_s();
    tu_key(1, i % 2 ? K_HOT1 : K_HOT2);
    wait_s(2);
    far += win.recentres > 0 || win.copies > 0;
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
  }
  CHECK(
      !win.underruns && far >= 11 && out < 1,
      "%s, through the window of decoded sound, twelve times PLAY, SYNC, a hand and a far hot cue: no hole (%d), on the beat within %.2f s of each far jump",
      how, win.underruns, out);
}

/* to the near cue, and the window with it: there the deck plays */
static void window_near(tu_unit_t *u) {
  if (!u->deck.clk.playing)
    tu_key(1, K_PLAY);
  tu_key(1, K_HOT1);
  wait_s(3);
}

/* CDJ mode: RELOOP starts the paused deck in a loop far from there, and not on a cue point: nothing of it is decoded.
 * It is aimed further on in the loop, but sounds only once there is something to sound. From the ninth time on the
 * master's beat comes to the loop's first place 10 to 40 ms after the key, and the decoder 80. The last eight times the
 * main loop is away for 0.35 s right after it has seen that nothing is decoded, as it can be when a load has just
 * ended: the deck starts by itself, on a beat all the same */
static void window_far_loop(tu_unit_t *u, const char *how) {
  mdj_deck_t *d = &u->deck;
  double off = 0, longest = 0;
  int loops = 0, holes = 0;
  d->vinyl = 0;
  for (int i = 0; i < 24; i++) {
    window_near(u);
    tu_key(1, K_PLAY);
    wait_s(0.5 + 0.42 * late_chance(4, 60, (uint64_t)i));
    const double in = 195 + 0.0625 * (i % 16), soon = 0.025 + 0.01 * (i - 8);
    const int late = i >= 8 && i < 16, away = i >= 16;
    if (late)
      WAIT_UNTIL(fabs(tu_wrap(in - master_part() - 0.026 / beat_s() - soon)) < 0.01);
    d->loop_active = 0;
    mdj_loop_set(d, (uint32_t)(u->first + in * u->beat_frames), (int64_t)(u->first + (in + 4) * u->beat_frames));
    win.underruns = 0;
    const double at = now_s();
    tu_key(1, K_RELOOP);
    if (late)
      tu_after_pass = 0;
    if (away)
      tu_after_pass = away_then;
    wait_s(0.08);
    if (late)
      tu_after_pass = decodes;
    wait_s(1.92);
    const double first = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18).first;
    longest = fmax(longest, first < 0 ? 999 : first + QUEUE_S);
    off = fmax(off, tu_gave(at + QUEUE_S + fmax(first, 0), now_s() - 0.1, 0).most);
    holes += win.underruns;
    loops += d->loop_active && mdj_pos(d) >= d->loop_in && mdj_pos(d) < d->loop_out;
    tu_key(1, K_RELOOP);
    wait_s(0.2);
  }
  d->vinyl = 1;
  CHECK(
      loops == 24 && !holes && off < ON_BEAT && longest < 0.5,
      "%s, RELOOP on a paused deck, into a loop of which nothing is decoded, 24 times: it sounds after %.0f ms at most, no hole (%d), %.1f ms off the beat",
      how, longest * 1000, holes, off);
}

/* a hot cue on a paused deck, a long way off in the track, and the decoder late: what is kept ready at the cue (a
 * second of it) is enough to start from, there or further on */
static void window_far_cue(tu_unit_t *u, const char *how) {
  mdj_deck_t *d = &u->deck;
  double off = 0, longest = 0;
  int holes = 0;
  for (int i = 0; i < 8; i++) {
    window_near(u);
    tu_key(1, K_PLAY);
    wait_s(0.5 + 0.42 * late_chance(4, 77, (uint64_t)i));
    win.underruns = 0;
    tu_after_pass = 0; /* (the decoder is somewhere else) */
    const double at = now_s();
    tu_key(1, K_HOT2);
    wait_s(0.4);
    tu_after_pass = decodes;
    wait_s(1.6);
    const double first = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18).first;
    longest = fmax(longest, first < 0 ? 999 : first + QUEUE_S);
    off = fmax(off, tu_gave(at + QUEUE_S + fmax(first, 0), now_s() - 0.1, 0).most);
    holes += win.underruns + !d->clk.playing;
  }
  CHECK(
      !holes && off < ON_BEAT && longest < beat_s() / 2 + QUEUE_S + BUSY_S,
      "%s, a far hot cue on a paused deck, the decoder late by 0.4 s, eight times: it sounds after %.0f ms at most, no hole (%d), %.1f ms off the beat",
      how, longest * 1000, holes, off);
}

/* SLIP on, a loop a long way off, and the master's beat jumps meanwhile: out of it the deck is back where the track
 * would have been, with what is decoded of that place alone, and has to go to the new beat from there */
/* What is kept decoded at SLIP's background rolls on with it: when it reaches 12,000 frames back the decoder's next
 * step renews it, and it begins at the background then. Is it that step that comes now; or is that far off? (With
 * MASTER TEMPO the deck comes back to a little before the background, and it begins there) */
static int store_reaches(int is_to_go) {
  const int64_t reach = (int64_t)win.shadow - (int64_t)win.cue[MDJ_PCM_SHADOW_SLOT].start;
  return is_to_go ? reach > 12000 : reach > 6000 && reach < 10000;
}

static void window_far_back(tu_unit_t *u, const char *how) {
  mdj_deck_t *d = &u->deck;
  double out = 0;
  int back = 0, skips = 0, holes = 0;
  for (int i = 0; i < 12; i++) {
    window_near(u);
    d->loop_in = d->hot[1];
    d->loop_out = d->loop_in + (uint32_t)(4 * u->beat_frames);
    tu_key(1, K_SLIP);
    wait_s(0.3);
    d->quantize = 0;
    tu_key(1, K_RELOOP);
    wait_s(1);
    tu_jump(0, (i % 2 ? 1 : -1) * (0.2 + 0.02 * i));
    wait_s(2.5 + 0.42 * late_chance(4, 61, (uint64_t)i));
    WAIT_UNTIL(store_reaches(!(i % 2)));
    win.underruns = 0;
    const long log = ftell(stderr);
    const double at = key_time();
    tu_key(1, K_RELOOP);
    wait_s(2);
    back += !d->slipping && !u->a->net.sync.bpm_sync;
    skips += log_count(log, "sync: on the beat of", "skipped");
    holes += win.underruns;
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
    tu_key(1, K_SLIP);
    d->quantize = 1;
  }
  CHECK(
      back == 12 && skips >= 10 && !holes && out < 0.2,
      "%s, SLIP brings the deck back from a far loop, the master's beat elsewhere by now, twelve times: the skip (%d), no hole (%d), on the beat after %.0f ms at most",
      how, skips, holes, out * 1000);
}

/* CDJ mode: the paused deck put where nothing is decoded, and started there: by PLAY, or as the next track starts by
 * itself. The stick (the decoder) gives nothing yet */
static double window_starts_far(tu_unit_t *u, int i, int by_itself) {
  mdj_deck_t *d = &u->deck;
  window_near(u);
  tu_key(1, K_PLAY);
  tu_after_pass = 0;
  mdj_deck_seek(d, (uint32_t)(u->first + (180.3 + 0.37 * i) * u->beat_frames));
  wait_s(0.3 + 0.42 * late_chance(4, 78, (uint64_t)i));
  const double at = key_time();
  tu_cur = u;
  if (by_itself) {
    pthread_mutex_lock(&u->a->dk.mx);
    d->clk.playing = 1;
    app_sync_start(u->a, APP_START_TRACK);
    pthread_mutex_unlock(&u->a->dk.mx);
  } else
    tu_key(1, K_PLAY);
  return at;
}

/* its sound comes 0.7 to 3.1 s later. Silent till then anyway, the deck waits on for the beat, and starts with the next
 * one that comes */
static void window_slow_stick(tu_unit_t *u, const char *how) {
  static const double LATE[4] = {0.7, 1.1, 1.9, 3.1};
  mdj_deck_t *d = &u->deck;
  const long log = ftell(stderr);
  int holes = 0, waits = 0;
  double off = 0, longest = 0;
  d->vinyl = 0;
  for (int i = 0; i < 16; i++) {
    const double at = window_starts_far(u, i, i / 4 % 2);
    wait_s(at + LATE[i % 4] - now_s());
    waits += mdj_deck_waits(d);
    win.underruns = 0;
    tu_after_pass = decodes;
    const double comes = now_s();
    wait_s(1.6);
    const double first = tu_gave(comes, now_s() - 0.1, 1e18).first;
    longest = fmax(longest, first < 0 ? 999 : first);
    off = fmax(off, tu_gave(comes + fmax(first, 0), now_s() - 0.1, 0).most);
    holes += win.underruns;
  }
  d->vinyl = 1;
  const int moves = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      waits == 16 && !holes && !moves && off < ON_BEAT && longest < beat_s() + 0.15,
      "%s, started where nothing is decoded, by PLAY and by itself, its sound 0.7 to 3.1 s late, sixteen times: it waits till then (%d), sounds within %.0f ms of that, and is on the beat from its first sound on (%.1f ms off), no hole (%d)",
      how, waits, longest * 1000, off, holes);
}

/* and what ends that wait: PLAY; CUE; SYNC off; the stick pulled; ten seconds */
static void window_wait_ends(tu_unit_t *u, const char *how) {
  enum { BY_PLAY, BY_CUE, BY_SYNC, BY_STICK, BY_TIME, WAYS };

  mdj_deck_t *d = &u->deck;
  int ends[WAYS] = {0}, waits = 0;
  d->vinyl = 0;
  for (int i = 0; i < 2 * WAYS; i++) {
    const int way = i % WAYS;
    const double at = window_starts_far(u, i, i / WAYS);
    wait_s(at + (way == BY_TIME ? 9.8 : 1.5) - now_s());
    waits += mdj_deck_waits(d);
    if (way == BY_PLAY)
      tu_key(1, K_PLAY);
    if (way == BY_CUE)
      tu_key(1, K_CUE);
    if (way == BY_SYNC)
      tu_key(1, K_SYNC);
    if (way == BY_STICK)
      u->a->dec.src.offline = 1;
    wait_s(way == BY_TIME ? 1 : 0.7);
    const int starts = way == BY_SYNC || way == BY_STICK || way == BY_TIME;
    ends[way] += !mdj_deck_waits(d) && d->clk.playing == starts && (way != BY_CUE || mdj_pos(d) == d->cue);
    u->a->dec.src.offline = 0;
    if (way == BY_CUE)
      key_up(1, K_CUE);
    if (way == BY_SYNC)
      tu_key(1, K_SYNC);
    tu_after_pass = decodes;
    wait_s(1);
  }
  d->vinyl = 1;
  CHECK(
      waits == 2 * WAYS && ends[BY_PLAY] == 2 && ends[BY_CUE] == 2 && ends[BY_SYNC] == 2 && ends[BY_STICK] == 2 &&
          ends[BY_TIME] == 2,
      "%s, that wait ends by PLAY (%d of 2) and by CUE (%d): it stands; by SYNC off (%d), the stick pulled (%d), and after ten seconds (%d): it starts",
      how, ends[BY_PLAY], ends[BY_CUE], ends[BY_SYNC], ends[BY_STICK], ends[BY_TIME]);
}

static void part_window(void) {
  char path[620];
  snprintf(path, sizeof path, "%s.wav", log_path);
  make_wav(path, 44100 * 100);
  for (int keylock = 0; keylock < 2; keylock++) {
    const char *how = keylock ? "MASTER TEMPO" : "the deck";
    window_opens(path, keylock);
    window_moves(&TU[1], how);
    window_far_cue(&TU[1], how);
    window_far_loop(&TU[1], how);
    window_far_back(&TU[1], how);
    window_slow_stick(&TU[1], how);
    window_wait_ends(&TU[1], how);
    window_closes();
  }
  unlink(path);
}

/* ---------- slip ---------- */
/* the button of hot cue A let go */
static void lets_go(tu_unit_t *u) {
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  act_key(u->a, K_HOT1, 0, 0);
  pthread_mutex_unlock(&u->a->dk.mx);
}

/* SLIP on and REV, which nobody switches off: switched on while the deck plays, or in a pause, with PLAY after it. It
 * is over by itself after eight beats of the track. That one has set out on the master's beat, so it is there again */
static void slip_rev_alone(tu_unit_t *u) {
  mdj_deck_t *d = &u->deck;
  const long log = ftell(stderr);
  double most = 0, beside = 0;
  int as_told = 0;
  for (int i = 0; i < 8; i++) {
    const int paused = i & 1;
    tu_key(1, K_SLIP);
    if (paused) { /* (in CDJ mode, for a plain pause) */
      tu_key(1, K_VINYL);
      tu_key(1, K_PLAY);
      wait_s(0.5);
      tu_key(1, K_VINYL);
    }
    wait_s(0.42 * late_chance(4, 12, (uint64_t)i));
    tu_key(1, K_DIR_REVERSE);
    if (paused)
      tu_key(1, K_PLAY);
    WAIT_UNTIL(d->reverse && d->slipping && d->clk.playing && !d->quiet);
    const double from = now_s();
    wait_s(7.5 * beat_s());
    as_told += d->reverse && d->rev_asked && d->slipping;
    WAIT_UNTIL(!d->reverse);
    const double at = now_s();
    beside = fmax(beside, fabs((at - from) / beat_s() - 8) * beat_s() * 1000);
    as_told += !d->rev_asked && !d->slipping && d->clk.playing;
    wait_s(1.4);
    const tu_gave_t h = tu_gave(at + QUEUE_S + BUSY_S, now_s() - 0.1, at + QUEUE_S + BUSY_S);
    most = fmax(most, h.first < 0 ? 999 : h.most);
    tu_key(1, K_SLIP);
    wait_s(1);
  }
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      as_told == 16 && most < ON_BEAT && beside < 45 && !skips,
      "SLIP on, REV left to itself, on a deck that plays and from a pause, eight times: over after eight beats (within %.0f ms; a press just past a beat counts from it), then %.1f ms off the beat, and nothing skips (%d)",
      beside, most, skips);
}

/* SLIP on, PLAY while SLIP PAUSE still brakes: the deck starts as one that stands, on the beat, and needs no skip */
static void slip_brake_and_play(const tu_unit_t *u) {
  const mdj_deck_t *d = &u->deck;
  const long log = ftell(stderr);
  double most = 0;
  int as_told = 0;
  for (int i = 0; i < 8; i++) {
    tu_key(1, K_SLIP);
    wait_s(0.5 + 0.42 * late_chance(4, 12, (uint64_t)i));
    tu_key(1, K_PLAY);
    wait_s(0.08);
    as_told += d->slip_paused && d->clk.playing;
    tu_key(1, K_PLAY);
    const double at = now_s() + QUEUE_S + BUSY_S + 1; /* (it waits for its beat, and spins up) */
    wait_s(2.4);
    const tu_gave_t h = tu_gave(at, now_s() - 0.1, at);
    most = fmax(most, h.first < 0 ? 999 : h.most);
    tu_key(1, K_SLIP);
    wait_s(1);
  }
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      as_told == 8 && most < ON_BEAT && !skips,
      "SLIP on, START 465 ms: PLAY while SLIP PAUSE still brakes, eight times: %.1f ms off the beat at most, and nothing skips (%d)",
      most, skips);
}

/* SLIP on, a loop runs, PAUSE in it and PLAY (FINDINGS Addendum 107 §3f): the loop goes on from where it stood, on the
 * beat; and the track behind it ran on all the while, so EXIT brings the deck onto that, on the beat. Every other time
 * the deck is paused once more before it has begun */
static void slip_pause_in_a_loop(const tu_unit_t *u) {
  const mdj_deck_t *d = &u->deck;
  const long log = ftell(stderr);
  double in_it = 0, after = 0;
  int as_told = 0, waited = 0;
  for (int i = 0; i < 8; i++) {
    tu_key(1, K_SLIP);
    wait_s(0.4);
    tu_key(1, K_AUTO_LOOP_4);
    wait_s(1.2 + 0.42 * late_chance(4, 13, (uint64_t)i));
    tu_key(1, K_PLAY);
    wait_s(0.5 + 0.42 * late_chance(4, 14, (uint64_t)i));
    if (i & 1) {
      tu_key(1, K_PLAY);
      wait_s(0.02);
      waited += mdj_deck_waits(d);
      tu_key(1, K_PLAY);
      wait_s(0.4);
    }
    as_told += d->slip_paused && d->loop_active && !d->clk.playing;
    tu_key(1, K_PLAY);
    double at = now_s() + QUEUE_S + BUSY_S + 1; /* (it waits for its beat, and spins up) */
    wait_s(2.4);
    tu_gave_t h = tu_gave(at, now_s() - 0.1, at);
    in_it = fmax(in_it, h.first < 0 ? 999 : h.most);
    as_told += d->slipping && d->loop_active;
    tu_key(1, K_AUTO_LOOP_4);
    at = now_s() + QUEUE_S + BUSY_S;
    wait_s(1.4);
    h = tu_gave(at, now_s() - 0.1, at);
    after = fmax(after, h.first < 0 ? 999 : h.most);
    as_told += !d->slipping && !d->loop_active;
    tu_key(1, K_SLIP);
    wait_s(1);
  }
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      as_told == 24 && in_it < ON_BEAT && after < ON_BEAT && !skips && waited > 0,
      "SLIP on, a loop, PAUSE and PLAY, eight times, paused once more while it waits in %d: the loop goes on %.1f ms off the beat at most, and out of it the track %.1f; nothing skips (%d)",
      waited, in_it, after, skips);
}

/* SLIP on, and a loop or REV set while the deck is paused: PLAY starts it in there, and the track goes on behind it.
 * Out of it again the deck is where the track, started on the beat, would have been: the spin-up is in both. And a hot
 * cue held on a deck that is paused, in SLIP PAUSE or in CDJ mode: when it is let go the track goes on, on the beat. In
 * CDJ mode the track sets out with the cue, and that is on the beat too */
static void part_slip(void) {
  static const char *const WHAT[4] = {"a loop of four beats set in pause, PLAY, and out of the loop",
                                      "REV set in pause, PLAY, and REV off", "a hot cue held in SLIP PAUSE, and let go",
                                      "a hot cue held in a pause in CDJ mode, that too, and let go"};
  tu_cfg_t c = starting(&START[3]);
  c.stop_ms = 200;
  tu_begin(&c);
  tu_run(45);
  tu_unit_t *u = &TU[1];
  mdj_deck_t *d = &u->deck;
  for (int k = 0; k < 4; k++) {
    double most = 0;
    int as_told = 0;
    const long log = ftell(stderr);
    for (int i = 0; i < 8; i++) {
      double some = 0.42 * late_chance(4, 11, (uint64_t)(8 * k + i));
      if (k >= 2) {
        if (k == 3)
          tu_key(1, K_VINYL);
        tu_key(1, K_SLIP);
        wait_s(0.5);
        tu_key(1, K_PLAY);
        wait_s(0.6);
        d->hot[0] = (uint32_t)(u->first + 30 * u->beat_frames);
        d->hot_out[0] = MDJ_NOCUE;
        tu_key(1, K_HOT1);
        /* (it may wait for its beat, as PLAY does) */
        const double from = now_s() + QUEUE_S + BUSY_S + beat_s() / 2;
        wait_s(1.1 + some);
        as_told += d->clk.playing && d->slipping && !d->slip_paused;
        const tu_gave_t cue = tu_gave(from, now_s() - 0.1, from);
        if (k == 3)
          most = fmax(most, cue.first < 0 ? 999 : cue.most);
        lets_go(u);
      } else {
        tu_key(1, K_PLAY);
        wait_s(0.5);
        tu_key(1, K_SLIP);
        tu_key(1, k ? K_DIR_REVERSE : K_AUTO_LOOP_4);
        wait_s(0.2 + some);
        tu_key(1, K_PLAY);
        wait_s(2.1 + some);
        as_told += d->slipping && (k ? d->reverse : d->loop_active);
        tu_key(1, k ? K_DIR_REVERSE : K_AUTO_LOOP_4);
      }
      /* (with QUANTIZE the track is back on the next beat) */
      double at = now_s() + QUEUE_S + BUSY_S + (k ? beat_s() : 0);
      wait_s(1.4);
      tu_gave_t h = tu_gave(at, now_s() - 0.1, at);
      most = fmax(most, h.first < 0 ? 999 : h.most);
      mdj_slip_set(d, 0);
      if (k == 3)
        tu_key(1, K_VINYL);
      wait_s(1);
    }
    const int skips = log_count(log, "sync: on the beat of", "skipped");
    CHECK(as_told == 8 && most < ON_BEAT && !skips,
          "SLIP on, START 465 ms: %s, eight times: %.1f ms off the beat at most, and nothing skips (%d)", WHAT[k], most,
          skips);
  }
  slip_rev_alone(u);
  slip_brake_and_play(u);
  slip_pause_in_a_loop(u);
  tu_end();
}

/* ---------- nudge ---------- */
static mdj_sync_t *S1; /* the follower's sync, */
static double at_home; /* ... and where its beat stands while it is in, ms from the master's */

/* the follower nudged by about 10 ms; the place its beat is at a while later */
static double nudge_bend(void) {
  tu_bend(1, 0.025, 0.4);
  wait_s(1);
  return steady_place(5);
}

/* in SYNC, off the beat by the DJ's own timing, and still where it was, within so many ms */
static int stays_at(double there, double within, double *now_at) {
  *now_at = steady_place(4);
  return S1->sync && S1->bpm_sync && fabs(*now_at - there) < within && (tu_flags[1] & MDJ_PL_F_BPMSYNC);
}

/* the deck is put `off` ms before the beat it is on, and that is his timing: a nudge does it where a jump would be
 * measured too */
static void put_off(double off_ms) {
  tu_jump(1, off_ms / 1000 / beat_s());
  mdj_deck_own_timing(&TU[1].deck);
  wait_s(0.5);
}

/* SYNC off, and on again: back on the beat */
static void sync_twice(void) {
  tu_key(1, K_SYNC);
  tu_key(1, K_SYNC);
  wait_s(3);
}

/* a mixer's order to the follower */
static void mixer_says(uint8_t what) {
  uint8_t o[64];
  int len = mdj_pl_enc_sync_ctl(o, "DJM-2000nexus", 0x21, what);
  tu_put(1, 1, o, len, tu_now, 0);
}

/* a nudge by PITCH BEND: it stays for half a minute, at the master's tempo, and the status says so. SYNC once: off, and
 * the beat stays; again: on, and on the beat (DECISIONS Q311) */
static void nudge_and_sync(const char *what) {
  const int plain = tu_flags[1];
  at_home = steady_place(10);
  double there = nudge_bend(), at = now_s();
  watch_tempo();
  wait_s(30);
  tu_after_pass = 0;
  tu_fig_t f = tu_figures(at, now_s());
  const int stays = fabs(f.mean_ms - there) < 3 && f.rms_ms < 1;
  CHECK(S1->bpm_sync && fabs(there - at_home - 10) < 2 && stays,
        "%s: nudged by 10 ms (PITCH BEND): %+.1f ms, and for half a minute still there (%+.1f, %.2f rms)", what,
        there - at_home, f.mean_ms - at_home, f.rms_ms);
  CHECK(passes > 3000 && !pulled && (tu_c.keylock || f.worst_sweep < 0.001),
        "its tempo is the master's meanwhile, to the last bit in every pass (%d of %d not), and stands: %.4f %%",
        (int)pulled, (int)passes, f.worst_sweep);
  CHECK((tu_flags[1] & MDJ_PL_F_BPMSYNC) && (tu_flags[1] & MDJ_PL_F_SYNC) && !(plain & MDJ_PL_F_BPMSYNC),
        "its status says so: SYNC and BPM (F %02x, before %02x)", tu_flags[1], plain);
  there = steady_place(5);
  tu_key(1, K_SYNC);
  wait_s(0.3);
  const double off_at = steady_place(5);
  const int off = !S1->sync && !S1->bpm_sync && fabs(off_at - there) < 2;
  at = now_s();
  tu_key(1, K_SYNC);
  wait_s(3);
  tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.1);
  CHECK(off && S1->sync && !S1->bpm_sync && h.out < 0.085 && h.most < ON_BEAT && !(tu_flags[1] & MDJ_PL_F_BPMSYNC),
        "SYNC once switches it off, the beat stays (%+.1f ms); again: on the beat after %.0f ms, BEAT SYNC (F %02x)",
        off_at - at_home, h.out * 1000, tu_flags[1]);
}

/* in a loop in SLIP: the track behind it is nudged as well (FINDINGS Addendum 107 §3f), so out of the loop the deck is
 * where he has put it, in BPM SYNC, and stays there */
static void nudge_in_slip(void) {
  at_home = steady_place(5);
  tu_key(1, K_SLIP);
  tu_key(1, K_AUTO_LOOP_4);
  wait_s(0.6);
  const double in_it = nudge_bend();
  tu_key(1, K_AUTO_LOOP_4);
  wait_s(1);
  const double out = steady_place(5);
  wait_s(10);
  const double later = steady_place(5);
  CHECK(
      S1->sync && S1->bpm_sync && fabs(in_it - at_home - 10) < 2 && fabs(out - in_it) < 2 && fabs(later - in_it) < 2,
      "nudged by 10 ms in a loop in SLIP (%+.1f ms): out of it the track is there too (%+.1f), and stays (%+.1f), BPM SYNC",
      in_it - at_home, out - at_home, later - at_home);
  tu_key(1, K_SLIP);
  sync_twice();
}

/* by the jog: ten counts a millisecond for a quarter of a second, on the rim */
static void nudge_jog(tu_unit_t *u) {
  for (int ms = 0; ms < 310; ms++) {
    pthread_mutex_lock(&u->a->dk.mx);
    mdj_deck_nudge_read(&u->deck, ms < 250 ? 6 : 0, 1000);
    pthread_mutex_unlock(&u->a->dk.mx);
    wait_s(0.001);
  }
  const double there = steady_place(5);
  CHECK(S1->bpm_sync && there - at_home > 5, "nudged by the jog: %+.1f ms, and it stays", there - at_home);
}

/* PLAY leaves his timing alone (Q311): the deck starts at once, at the master's tempo, and is not lined up */
static void nudge_play(tu_unit_t *u) {
  int good = 0, soon = 0;
  double worst = 0, drift = 0;
  for (int i = 0; i < 8; i++) {
    tu_key(1, K_PLAY);
    wait_s(0.6 + 0.42 * late_chance(4, 30, (uint64_t)i));
    const double from = tu_heard_frame(&u->deck), at = now_s();
    tu_key(1, K_PLAY);
    wait_s(3.5);
    tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18);
    soon += h.first < BUSY_S && fabs(h.frame - from) < 0.001;
    double early = 0, late = 0;
    tu_apart((at + 0.2) * 1e6, &early);
    tu_apart((now_s() - 0.2) * 1e6, &late);
    worst = fmax(worst, fabs(tu_wrap((late - early) / 1000 / beat_s())) * beat_s() * 1000);
    drift = fmax(drift, bent(at + 0.2, now_s() - 0.1));
    good += S1->bpm_sync && S1->sync;
  }
  CHECK(
      good == 8 && soon == 8 && worst < 1 && drift < 0.02,
      "PLAY, eight times: at once and from where it stood (%d), at the master's tempo (%.3f %% off), and it stays off the beat as that makes it (within %.1f ms; BPM SYNC %d)",
      soon, drift, worst, good);
}

/* ... and so does a new track */
static void nudge_next_track(tu_unit_t *u) {
  int good = 0, soon = 0;
  for (int i = 0; i < 4; i++) {
    wait_s(0.42 * late_chance(4, 31, (uint64_t)i));
    next_track(i % 2 ? 136 : 153, 0, 0);
    const double from = tu_heard_frame(&u->deck), at = now_s();
    wait_s(3);
    tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18);
    soon += h.first < BUSY_S && fabs(h.frame - from) < 0.001;
    good += S1->bpm_sync && S1->sync && bent(at + 0.2, now_s() - 0.1) < 0.02;
  }
  CHECK(good == 4 && soon == 4,
        "a new track, four times: at once from its first frame (%d), at the master's tempo, still BPM SYNC (%d)", soon,
        good);
}

/* ... a hot cue that keeps the beat, a loop of four beats, the master's tempo, and its jump, which moves nothing of
 * ours */
static void nudge_left_alone(tu_unit_t *u) {
  double cue_at = 0, loop_at = 0, tempo_at = 0, jump_at = 0;
  next_track(tu_c.bpm[1], 40, 0);
  wait_s(1);
  sync_twice();
  put_off(52);
  const double there = steady_place(4);
  u->deck.quantize = 0;
  u->deck.hot[0] = (uint32_t)((double)u->deck.clk.pos / 4294967296.0 - 12 * u->beat_frames);
  tu_key(1, K_HOT1);
  const int cue = stays_at(there, 2, &cue_at);
  tu_key(1, K_AUTO_LOOP_4);
  int loop = stays_at(there, 2, &loop_at);
  tu_key(1, K_AUTO_LOOP_4);
  loop &= stays_at(there, 2, &loop_at);
  tu_fader(0, 1.03, 0.5);
  wait_s(2);
  /* (while it changes we follow a status or a beat behind: Addendum 107 has 6 ms for the CDJ) */
  const int tempo = stays_at(there / 1.03, 6, &tempo_at);
  tu_fader(0, 1, 0.5);
  wait_s(2);
  tu_jump(0, 0.2);
  wait_s(2);
  const int jump = stays_at(tu_wrap(there / 1000 / beat_s() - 0.2) * beat_s() * 1000, 6, &jump_at);
  CHECK(
      fabs(there - 52) < 4 && cue && loop && tempo && jump,
      "%+.0f ms off, and there it stays: through a hot cue on that beat (%+.1f), a 4-beat loop (%+.1f), the master's tempo 3 %% up (%+.1f); a jump of the master's leaves it (%+.1f)",
      there, cue_at, loop_at, tempo_at, jump_at);
  tu_jump(0, -0.2);
  wait_s(2);
  sync_twice();
}

/* the status of a third player that plays at `bpm100` */
static mdj_pl_status_t third_player(uint32_t bpm100, int master) {
  mdj_pl_status_t st;
  memset(&st, 0, sizeof st);
  st.dev = 3;
  st.track_dev = 3;
  st.track_slot = 3;
  st.track_type = 1;
  st.play_state = 3;
  st.flags = (uint8_t)(MDJ_PL_F_PLAY | (master ? MDJ_PL_F_MASTER : 0));
  st.pitch1 = st.pitch2 = st.pitch3 = st.pitch4 = 0x100000;
  st.bpm100 = (uint16_t)bpm100;
  st.mm = (uint8_t)master;
  st.mh = 0xff;
  return st;
}

/* it jumps just after our PLAY: not the one we follow, so nothing of ours moves */
static void nudge_third(tu_unit_t *u) {
  tu_key(1, K_PLAY);
  wait_s(0.7);
  tu_key(1, K_PLAY);
  wait_s(0.5);
  tu_cur = u;
  const int64_t t3 = app_true_now(u->a);
  const mdj_pl_status_t st = third_player(12000, 0);
  mdj_sync_status_rx(S1, &st, tu_ip(2), "CDJ", t3);
  int jumps = 0;
  for (int i = 0; i < 5; i++)
    mdj_sync_beat_rx(S1, 3, 12000, t3 + i * 500000ll);
  for (int i = 0; i < 2; i++)
    jumps += mdj_sync_beat_rx(S1, 3, 12000, t3 + 2500000ll + i * 500000ll + 200000) == MDJ_BC_JUMPED;
  CHECK(mdj_sync_peer(S1, 3) && jumps == 1 && !S1->line_up && S1->slide_end_us < app_true_now(u->a),
        "a third player jumps just after our PLAY (%d): not the one we follow, no skip and no slide", jumps);
  wait_s(3);
}

/* SEARCH with the jog turned meanwhile: no nudge */
static void nudge_in_search(tu_unit_t *u) {
  tu_cur = u;
  mdj_search(&u->deck, 1);
  for (int ms = 0; ms < 300; ms++) {
    tu_jog(1, ms < 120 ? 2 : 0, 0);
    wait_s(0.001);
  }
  mdj_search(&u->deck, 0);
  wait_s(0.2);
  CHECK(!S1->bpm_sync && S1->sync,
        "the jog turned while SEARCH is held, and still before it is let go: no nudge, BEAT SYNC stays");
}

/* a mixer's SYNC button for this deck, and its SYNC off */
static void nudge_mixer(void) {
  nudge_bend();
  int was = S1->bpm_sync;
  const double at = now_s();
  mixer_says(MDJ_PL_SYNC_ON);
  wait_s(3);
  tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.1);
  CHECK(was && S1->sync && !S1->bpm_sync && h.out < 0.085 && h.most < ON_BEAT,
        "a mixer's SYNC on a nudged deck: on the beat after %.0f ms, BEAT SYNC", h.out * 1000);
  nudge_bend();
  was = S1->bpm_sync;
  mixer_says(MDJ_PL_SYNC_OFF);
  wait_s(0.5);
  CHECK(was && !S1->sync && !S1->bpm_sync, "a mixer's SYNC off on a nudged deck: off at once");
  tu_key(1, K_SYNC);
  wait_s(3);
}

/* another player takes MASTER: BPM SYNC stays. (From BEAT SYNC the beat goes over to its one: the part "master".) The
 * nudged deck takes it: nothing of it is left */
static void nudge_masters(tu_unit_t *u) {
  nudge_bend();
  const int was = S1->bpm_sync;
  const mdj_pl_status_t st = third_player(12600, 1);
  const int64_t now = app_true_us(u->a, tu_kernel_us(u, tu_now));
  mdj_sync_t copy = *S1;
  for (int i = 0; i < copy.npeer; i++)
    copy.peer[i].master = 0;
  mdj_sync_status_rx(&copy, &st, 1, "CDJ", now);
  mdj_sync_tick(&copy, 1, 1, now);
  CHECK(was && copy.follow_num == 3 && copy.bpm_sync && !copy.line_up,
        "another player becomes MASTER: BPM SYNC stays, its tempo from then on");
  tu_key(1, K_MASTER);
  wait_s(1);
  CHECK(S1->master && !S1->bpm_sync && !(tu_flags[1] & MDJ_PL_F_BPMSYNC),
        "the nudged deck takes MASTER itself: nothing left of it");
}

/* a hand on the platter in VINYL mode is no nudge */
static void nudge_scratch(tu_unit_t *u) {
  u->deck.vinyl = 1;
  turn(0, 0, 1, 1);
  turn(2.5, 2.5, 40, 1);
  tu_jog(1, 0, 0);
  const double at = now_s();
  const int scratched = S1->bpm_sync;
  wait_s(4);
  tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.5);
  CHECK(!scratched && !S1->bpm_sync && h.most < ON_BEAT,
        "a scratch is no nudge: BEAT SYNC stays, and the deck is on the beat (%.1f ms)", h.most);
}

static tu_unit_t *nudge_session(const tu_cfg_t *c) {
  tu_begin(c);
  tu_run(45);
  S1 = &TU[1].a->net.sync;
  return &TU[1];
}

static void part_nudge(void) {
  static const int HOW[2] = {6, 2}; /* with MASTER TEMPO at 80 BPM, and without at 174 */
  for (int i = 0; i < 2; i++) {
    tu_cfg_t c = starting(&START[HOW[i]]);
    c.bpm[0] = PAIR[i * 2][0];
    c.bpm[1] = PAIR[i * 2][1];
    nudge_session(&c);
    nudge_and_sync(START[HOW[i]].what);
    nudge_in_slip();
    tu_end();
  }
  const tu_cfg_t c = tu_defaults();
  tu_unit_t *u = nudge_session(&c);
  nudge_and_sync("CDJ mode");
  nudge_jog(u);
  nudge_play(u);
  nudge_next_track(u);
  nudge_left_alone(u);
  nudge_third(u);
  nudge_in_search(u);
  nudge_mixer();
  nudge_masters(u);
  tu_end();
  nudge_scratch(nudge_session(&c));
  tu_end();
}

/* ---------- beats ---------- */
/* a track that rekordbox has not analysed, while SYNC is on (DECISIONS Q309) */
static void no_beats(tu_unit_t *u, double at_s) {
  tu_put_track(u, 142, 0);
  u->deck.grid.n = 0; /* (its beat grid: none) */
  u->a->trk.meta.bpm100 = 0;
  u->deck.bpm100 = 0;
  mdj_clock_seek(&u->deck.clk, (uint32_t)(at_s * 44100));
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  app_sync_new_track(u->a);
  pthread_mutex_unlock(&u->a->dk.mx);
}

static int grey_sync(void) {
  int grey = 0;
  for (int i = 0; i < 8; i++) {
    draw(1);
    grey += shows(&MDJ_F_SMALL, 448, 206, "SYNC", mdj_rgb565(120, 120, 140), GROUND);
    wait_s(0.13);
  }
  return grey;
}

static int sync_lit(void) {
  app_t *a = TU[1].a;
  int lit = 0;
  memset(&a->ui.out, 0, sizeof a->ui.out);
  for (int i = 0; i < 8; i++) {
    tu_cur = &TU[1];
    app_led_state(a);
    lit += (a->ui.out.want >> LED_SYNC) & 1;
    wait_s(0.13);
  }
  return lit;
}

static void part_beats(void) {
  screens_init();
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(20);
  tu_unit_t *u = &TU[1];
  app_t *a = u->a;
  mdj_sync_t *s = &a->net.sync;
  tu_fader(1, 0.97, 0.2);
  wait_s(1);
  /* (the fader does nothing: the sync has the deck) */
  int synced = fabs(u->deck.clk.pitch_q16 / 65536.0 - 144.0 / 142) < 0.002;
  long log = ftell(stderr);
  no_beats(u, 30);
  int at_load = u->deck.clk.pitch_q16 == a->dk.fader_q16 && fabs(a->dk.fader_q16 / 65536.0 - 0.97) < 0.0001;
  u->deck.clk.playing = 1;
  wait_s(0.1);
  int said = !strcmp(a->ui.toast, MDJ_NEEDS_BEATS);
  CHECK(
      synced && at_load && s->sync,
      "a track without beats comes onto the deck in SYNC: its own fader's -3.00 %% from the load on (%+.2f %%), SYNC stays on",
      (u->deck.clk.pitch_q16 - 65536) / 655.36);
  CHECK(said, "... \"%s\"", a->ui.toast);
  tu_fader(1, 1.05, 0.2);
  CHECK(u->deck.clk.pitch_q16 == a->dk.fader_q16 && fabs(u->deck.clk.pitch_q16 / 65536.0 - 1.05) < 0.0001,
        "... the fader works at once (%+.2f %%)", (u->deck.clk.pitch_q16 - 65536) / 655.36);
  wait_s(0.3);
  int f = tu_flags[1], grey = grey_sync(), lit = sync_lit();
  CHECK((f & MDJ_PL_F_SYNC) && !(f & MDJ_PL_F_PLAY), "... its status: SYNC, and no beat to follow (F %02x)", f);
  CHECK(grey == 8 && lit == 8, "... the word SYNC grey and steady (%d of 8), the lamp lit (%d of 8)", grey, lit);
  int32_t was = u->deck.clk.pitch_q16;
  tu_key(1, K_SYNC);
  wait_s(3);
  int off = !s->sync && u->deck.clk.pitch_q16 == was;
  a->ui.toast[0] = 0;
  tu_key(1, K_SYNC);
  CHECK(off && s->sync && u->deck.clk.pitch_q16 == was && !strcmp(a->ui.toast, MDJ_NEEDS_BEATS),
        "... SYNC off and on: the tempo stands, and at SYNC on the message again");
  wait_s(3);
  /* another message stands as it loads: ours after it */
  no_beats(u, 30);
  app_toast(a, "3 TRACKS SKIPPED: CANNOT BE PLAYED");
  wait_s(1);
  int first = !strncmp(a->ui.toast, "3 TRACKS", 8);
  wait_s(2.2);
  CHECK(first && !strcmp(a->ui.toast, MDJ_NEEDS_BEATS),
        "... another message of that load stands its time, and this one comes after it");
  CHECK(log_count(log, "toast: ", MDJ_NEEDS_BEATS) == 3, "... it is said once a load and once a SYNC on (%d)",
        log_count(log, "toast: ", MDJ_NEEDS_BEATS));
  /* the next track has beats */
  next_track(142, 0, 0);
  double at = now_s();
  wait_s(2.5);
  tu_gave_t h = tu_gave(at + QUEUE_S, now_s() - 0.1, 1e18);
  CHECK(s->sync && !s->no_beats && h.frame >= 1 && h.frame <= 1.001 &&
            tu_gave(at + QUEUE_S + h.first, now_s() - 0.1, 0).most < ON_BEAT,
        "the next track, analysed, is in SYNC by itself: from its first frame, on the beat");
  tu_end();
}

/* ---------- flags ---------- */
/* What our status says of our beat (F's bit 6), beside a CDJ's (Addendum 107 §2, its raw figures: a hand on the
 * platter, CUE held, an uneven loop, no analysis: off; a loop of whole beats, SLIP behind an uneven one: on). And our
 * MASTER deck under a hand: it plays on, keeps MASTER, and is followed again when it is let go */
static int flag_now(int unit) {
  wait_s(0.35);
  return (tu_flags[unit] & MDJ_PL_F_PLAY) != 0;
}

static void flags_of_a_deck(tu_unit_t *u) {
  const int plays = flag_now(1);
  for (int ms = 0; ms < 400; ms++) {
    tu_jog(1, 0, 1);
    wait_s(0.001);
  }
  const int held = (tu_flags[1] & MDJ_PL_F_PLAY) != 0;
  tu_jog(1, 0, 0);
  const int after = flag_now(1);
  static const double BEATS[3] = {1.4, 4, 0.5};
  int loop[3];
  for (int i = 0; i < 3; i++) {
    set_loop(BEATS[i]);
    loop[i] = flag_now(1);
    tu_key(1, K_RELOOP);
  }
  tu_key(1, K_SEARCH_FWD);
  const int search = flag_now(1), searching = tu_state[1] == MDJ_PL_SEARCHING;
  key_up(1, K_SEARCH_FWD);
  wait_s(1);
  mdj_slip_set(&u->deck, 1);
  set_loop(1.4);
  const int slip = flag_now(1);
  tu_key(1, K_RELOOP);
  mdj_slip_set(&u->deck, 0);
  tu_key(1, K_PLAY);
  const int paused = flag_now(1);
  mdj_stut_cue(&u->deck);
  u->deck.cue = mdj_pos(&u->deck);
  tu_key(1, K_CUE);
  const int preview = flag_now(1);
  key_up(1, K_CUE);
  CHECK(
      plays && !held && after && !loop[0] && loop[1] && loop[2] && !search && slip && !paused && !preview,
      "\"its beat can be followed\": playing %d, under a hand %d, let go %d, a loop of 1.4 beats %d, of 4 %d, of 1/2 %d, SEARCH held %d, SLIP behind an uneven loop %d, paused %d, CUE held %d",
      plays, held, after, loop[0], loop[1], loop[2], search, slip, paused, preview);
  CHECK(searching, "... and with SEARCH held its play state is a CDJ's, 9");
}

/* is a lamp lit in both halves of the blink? */
static int lamp_steady(tu_unit_t *u, int led) {
  int lit = 0;
  for (int k = 0; k < 2; k++) {
    memset(&u->a->ui.out, 0, sizeof u->a->ui.out);
    tu_cur = u;
    u->clock0 += k * 250000; /* (half a turn of it on) */
    app_led_state(u->a);
    u->clock0 -= k * 250000;
    lit += (u->a->ui.out.want >> led) & 1;
  }
  return lit == 2;
}

/* a deck that waits for the beat has been told to play: its status says so, as a CDJ's, and so do the lamp and the
 * word */
static void flags_in_the_wait(tu_unit_t *u) {
  int says = 0, lamp = 0, word = 0, waited = 0;
  for (int i = 0; i < 4; i++) {
    waited += play_and_wait(0.45);
    wait_s(0.06);
    says += mdj_deck_waits(&u->deck) && tu_state[1] == 3 && (tu_flags[1] & MDJ_PL_F_PLAY);
    lamp += lamp_steady(u, LED_PLAY);
    draw(1);
    word += shows(&MDJ_F_SMALL, 250, 206, "PLAY", mdj_rgb565(80, 255, 120), GROUND);
    wait_s(1);
  }
  CHECK(
      waited == 4 && says == 4 && lamp == 4 && word == 4,
      "four PLAYs that wait for the beat (%d): the status says that the deck plays (%d), the lamp is lit (%d), the word is PLAY (%d)",
      waited, says, lamp, word);
}

/* one count of the jog on the MASTER deck, its top touched or not */
static void master_jog(int counts, int touched) {
  tu_unit_t *m = &TU[0];
  pthread_mutex_lock(&m->a->dk.mx);
  mdj_jog(&m->deck, (int16_t)counts, 1000, touched);
  mdj_deck_nudge_read(&m->deck, counts, 1000);
  pthread_mutex_unlock(&m->a->dk.mx);
}

static void flags_master_scratched(void) {
  double out = 0;
  int kept = 1, followed = 1, other = 0;
  TU[0].deck.vinyl = 1;
  for (int i = 0; i < 6; i++) {
    for (int ms = 0; ms < 900 + 110 * i; ms++) {
      /* (by then the master's status has said so) */
      if (ms == 300)
        watch_tempo();
      master_jog(ms < 150 || ms > 700 ? 0 : (ms / 160) % 2 ? -9 : 9, 1);
      wait_s(0.001);
      kept &= TU[0].a->net.sync.master && !TU[1].a->net.sync.master;
      followed &= TU[1].a->net.sync.sync;
    }
    tu_after_pass = 0;
    other += (int)pulled + (passes < 60);
    const double let = now_s();
    master_jog(0, 0);
    wait_s(4.5);
    out = fmax(out, tu_gave(let, now_s() - 0.1, 0).out);
    kept &= TU[0].a->net.sync.master && !TU[1].a->net.sync.master;
  }
  CHECK(
      kept && followed && !other,
      "a scratch on our MASTER deck, six times 0.9 to 1.5 s: MASTER stays, and the other deck in SYNC, at the tempo it had (%d passes not)",
      other);
  CHECK(out < 3.4, "... let go, the other slides onto its new beat: in after %.1f s at most", out);
}

static void part_flags(void) {
  const tu_cfg_t vinyl = starting(&START[1]), plain = tu_defaults();
  tu_begin(&vinyl);
  tu_run(45);
  flags_of_a_deck(&TU[1]);
  tu_end();
  screens_init();
  tu_begin(&vinyl);
  tu_run(45);
  flags_in_the_wait(&TU[1]);
  tu_end();
  tu_begin(&plain);
  tu_run(45);
  flags_master_scratched();
  tu_end();
}

/* ---------- master ---------- */
/* Our deck is MASTER with its SYNC lit, and gives MASTER to another player, whose beat is elsewhere: it follows now,
 * and is lined up at once by the skip, as when SYNC is pressed (measured on a CDJ; where a deck that follows gets
 * another master, it slides: sync_test) */
static void part_master(void) {
  const tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(40);
  tu_unit_t *u = &TU[1];
  double most = 0, off = 0, silent = 0;
  int roles = 0, far = 0, lamp = 0;
  const long log = ftell(stderr);
  for (int i = 0; i < 6; i++) {
    tu_key(1, K_MASTER);
    wait_s(1.5);
    roles += u->a->net.sync.master && !TU[0].a->net.sync.master;
    lamp += lamp_steady(u, LED_SYNC);
    tu_key(1, K_PLAY);
    wait_s(0.5 + 0.42 * late_chance(4, 50, (uint64_t)i));
    tu_key(1, K_PLAY);
    wait_s(1.5);
    double before = 0;
    tu_apart((now_s() - 0.05) * 1e6, &before);
    far += fabs(before) > 10;
    tu_key(0, K_MASTER);
    const double from = now_s();
    while (u->a->net.sync.master && now_s() - from < 2)
      wait_s(0.002);
    const double at = now_s();
    wait_s(2);
    roles += TU[0].a->net.sync.master && u->a->net.sync.sync && !u->a->net.sync.master;
    const tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.1);
    most = fmax(most, h.out);
    off = fmax(off, h.most);
    silent = fmax(silent, h.silent);
  }
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  CHECK(
      roles == 12 && far > 3 && skips >= far && most < 0.085 && off < ON_BEAT && !silent,
      "our deck gives MASTER up, its SYNC on, six times: a skip onto the new master's beat (%d), %.0f ms after that at most, %.1f ms off then; no hole",
      skips, most * 1000, off);
  tu_key(1, K_MASTER);
  wait_s(1.5);
  tu_key(1, K_SYNC);
  wait_s(0.2);
  CHECK(lamp == 6 && !lamp_steady(u, LED_SYNC) && !(tu_flags[1] & MDJ_PL_F_SYNC),
        "SYNC on the MASTER deck: its lamp lit while it is on (%d of 6), and dark with SYNC off, as the status says",
        lamp);
  tu_end();
}

/* ---------- leave ---------- */
/* SYNC goes off in the middle of a slide (the master jumped by a quarter of a beat), k/2.5 s after it began, by the
 * deck's button or by a mixer's. 1 when the deck then stands at the match, to the last bit; and how far it drifts from
 * the master in twenty seconds, ms */
static int leave(uint64_t k, int by_mixer, double *drift) {
  tu_cfg_t c = tu_defaults();
  c.seed = k + 1;
  tu_begin(&c);
  tu_run(15);
  tu_unit_t *u = &TU[1];
  mdj_sync_t *s = &u->a->net.sync;
  tu_jump(0, 0.25);
  tu_cur = u;
  while (s->slide_end_us <= app_true_now(u->a))
    wait_s(0.01);
  wait_s(0.1 + 0.4 * (double)k);
  int32_t match = s->target_q16;
  int slides = abs(u->deck.clk.pitch_q16 - match) > 2000;
  if (by_mixer) {
    uint8_t o[64];
    int len = mdj_pl_enc_sync_ctl(o, "DJM-2000nexus", 0x21, MDJ_PL_SYNC_OFF);
    tu_put(1, 1, o, len, tu_now, 0);
    wait_s(0.1);
  } else
    tu_key(1, K_SYNC);
  int32_t kept = u->deck.clk.pitch_q16;
  wait_s(1);
  double from = tu_figures(now_s() - 1, now_s()).mean_ms;
  wait_s(20);
  double to = tu_figures(now_s() - 1, now_s()).mean_ms;
  int stays =
      slides && !s->sync && s->takeover && kept == match && u->deck.clk.pitch_q16 == match && s->pitch_q16 == match;
  *drift = fmax(*drift, fabs(to - from));
  tu_end();
  return stays;
}

/* SYNC on with nobody to follow, and off again: the deck keeps the fader's tempo (it has matched none) */
static void leave_nobody(void) {
  tu_cfg_t c = tu_defaults();
  tu_start(&c);
  tu_net_off_until = 1e18;
  tu_run(5);
  tu_unit_t *u = &TU[1];
  u->deck.clk.playing = 1;
  tu_fader(1, 1.015, 0.1);
  wait_s(1);
  int32_t was = u->deck.clk.pitch_q16;
  tu_key(1, K_SYNC);
  wait_s(3);
  int on = u->a->net.sync.sync && !u->a->net.sync.driving && !u->a->net.sync.npeer;
  tu_key(1, K_SYNC);
  wait_s(0.5);
  CHECK(on && !u->a->net.sync.sync && abs(was - 66519) <= 1 && u->deck.clk.pitch_q16 == was,
        "SYNC on with no player there, and off: the deck keeps its fader's tempo (%+.2f %%, before %+.2f)",
        (u->deck.clk.pitch_q16 - 65536) / 655.36, (was - 65536) / 655.36);
  tu_end();
}

static void part_leave(void) {
  leave_nobody();
  static const char *const BY[2] = {"SYNC off", "a mixer's SYNC off"};
  for (int m = 0; m < 2; m++) {
    int good = 0;
    double drift = 0;
    for (uint64_t k = 0; k < 5; k++)
      good += leave(k, m, &drift);
    CHECK(
        good == 5 && drift < 2.5,
        "%s at five moments: the deck stays at the match to the last bit (%d of 5), and beside the master for 20 s (%.1f ms away at most: the tempo's last digit)",
        BY[m], good, drift);
  }
}

/* ---------- reader ---------- */
/* The 1 ms reader acts by itself on a key that touches nothing but the deck (app_key_deck_only): CUE, CALL, the hot
 * cues and the loops always, PLAY where SYNC is off or this deck is MASTER. What the main loop writes outside the
 * deck's lock it may not read, and the clock that makes true time is such a thing. That clock is used on a time just
 * asked for and on nothing else. So: none of those keys asks for the time, whatever the deck is doing */
enum { STANDS, PLAYS, PREVIEWS, SPINS_UP, BRAKES, WAITS, DOINGS };

static int brought_to(int doing) {
  mdj_deck_t *d = &TU[1].deck;
  /* (a brake before this one: to its end) */
  while (d->ramp_dir < 0)
    wait_s(0.01);
  if (doing == WAITS)
    return play_and_wait(0.35);
  at_the_start();
  if (doing == STANDS)
    return !d->clk.playing;
  if (doing == PREVIEWS) {
    mdj_stut_cue(d); /* (on its cue point: in CDJ mode CUE sets a cue anywhere else) */
    tu_key(1, K_CUE);
    return d->clk.playing && d->cue_held;
  }
  tu_key(1, K_PLAY);
  /* (it may wait for the beat first) */
  for (int ms = 0; ms < 1000 && !d->clk.playing; ms++)
    wait_s(0.001);
  if (doing == SPINS_UP)
    return d->ramp_dir > 0;
  wait_s(1);
  if (doing == PLAYS)
    return d->clk.playing && !d->ramp_dir;
  tu_key(1, K_PLAY);
  return d->ramp_dir < 0;
}

/* the key pressed and let go as the reader does it, then everything put back as it was: how often was the time asked
 * for? */
static int asks_the_time(int key, int shift) {
  static mdj_deck_t deck;
  static mdj_sync_t sync;
  app_t *a = TU[1].a;
  tu_cur = &TU[1];
  pthread_mutex_lock(&a->dk.mx);
  deck = *a->dk.deck;
  sync = a->net.sync;
  __typeof__(a->net.wait) waited = a->net.wait;
  uint64_t before = tu_asked;
  act_deck_key(a, key, 1, shift);
  act_deck_key(a, key, 0, shift);
  int asked = (int)(tu_asked - before);
  *a->dk.deck = deck;
  a->net.sync = sync;
  a->net.wait = waited;
  pthread_mutex_unlock(&a->dk.mx);
  return asked;
}

static void part_reader(void) {
  static const char *const ROLE[3] = {"following", "SYNC off", "MASTER"};
  static const char *const DOING[DOINGS] = {"stands", "plays", "previews", "spins up", "brakes", "waits"};
  for (int r = 0; r < 3; r++) {
    int pressed = 0, asked = 0, missing = 0; /* (missing: the deck was not doing what it should here) */
    char first[80] = "";
    for (int v = 0; v < 2; v++) {
      tu_cfg_t c = starting(&START[v ? 3 : 0]);
      c.stop_ms = 465;
      tu_begin(&c);
      tu_run(45);
      app_t *a = TU[1].a;
      if (r)
        tu_key(1, r == 1 ? K_SYNC : K_MASTER);
      wait_s(2);
      missing += r == 0 ? a->net.sync.master || !a->net.sync.sync : r == 1 ? a->net.sync.sync : !a->net.sync.master;
      for (int doing = 0; doing < DOINGS; doing++) {
        /* (CDJ mode has no ramps; only a follower waits) */
        if ((!v && (doing == SPINS_UP || doing == BRAKES)) || (r && doing == WAITS))
          continue;
        missing += !brought_to(doing);
        for (int k = 0; k < K__N * 2; k++) {
          if (!app_key_deck_only(a, k / 2))
            continue;
          int asks = asks_the_time(k / 2, k % 2);
          if (asks && !asked)
            snprintf(first, sizeof first, ", the first %s while it %s", mdj_key_names[k / 2], DOING[doing]);
          asked += asks > 0;
          pressed++;
        }
        tu_cur = &TU[1];
        pthread_mutex_lock(&a->dk.mx);
        act_key(a, K_CUE, 0, 0); /* (the preview's CUE let go) */
        pthread_mutex_unlock(&a->dk.mx);
      }
      tu_end();
    }
    CHECK(
        !missing && !asked && pressed > 300,
        "%s: the keys the 1 ms reader acts on by itself, %d presses over all the deck can be doing: none asks for the time (%d%s)",
        ROLE[r], pressed, asked, first);
  }
}

/* ---------- screen ---------- */
/* the deck's two figures: the big BPM, right of it nothing; the line below with the percentage at its end */
static int shows_tempo(int unit, const char *bpm, const char *percent, uint16_t line_colour) {
  draw(unit);
  return shows(&MDJ_F_BIG, 474 - mdj_fb_textw(&MDJ_F_BIG, bpm), 0, bpm, mdj_rgb565(255, 255, 255), GROUND) &&
         shows(&MDJ_F_SMALL, 474 - mdj_fb_textw(&MDJ_F_SMALL, percent), 33, percent, line_colour, GROUND);
}

/* a deck by itself at a pitch, its track's BPM x100: what it shows */
static int alone_shows(int32_t pitch_q16, uint32_t bpm100, const char *bpm, const char *percent) {
  app_t *a = TU[0].a;
  a->trk.meta.bpm100 = bpm100;
  TU[0].deck.clk.pitch_q16 = pitch_q16;
  return shows_tempo(0, bpm, percent, mdj_rgb565(160, 160, 180));
}

static void part_screen(void) {
  screens_init();
  /* a master that makes a follower's correction move: a unit still on A63 */
  tu_cfg_t c = tu_defaults();
  c.master = TU_A63;
  c.late = LATE_BURSTS;
  c.bpm[0] = 126;
  c.bpm[1] = 124;
  c.off_beat = 0.4;
  tu_begin(&c);
  tu_run(12);
  tu_jump(0, 0.4); /* (it slides then) */
  tu_cur = &TU[1];
  while (TU[1].a->net.sync.slide_end_us <= app_true_now(TU[1].a))
    wait_s(0.005);
  wait_s(0.1);
  int slides = abs(TU[1].deck.clk.pitch_q16 - TU[1].a->net.sync.target_q16) > 3000, right = 0, still = 0, moved = 0;
  int32_t first = 0;
  for (int i = 0; i < 200; i++) {
    right += shows_tempo(1, "126.00", "+1.61%", AMBER);
    int32_t pitch = TU[1].deck.clk.pitch_q16;
    if (!i)
      first = pitch;
    moved += pitch != first;
    wait_s(0.1);
  }
  still = right == 200;
  CHECK(
      slides && still && moved > 100,
      "a 124.00 track behind a master at 126.00, from a slide on: 126.00 and +1.61%% in every one of 200 pictures (%d), while the deck's own tempo moved in %d",
      right, moved);
  TU[1].a->trk.meta.bpm100 = 12450; /* (the library's one BPM for a track whose grid says 124.00 here) */
  int library = shows_tempo(1, "126.00", "+1.61%", AMBER);
  TU[1].a->trk.meta.bpm100 = 12400;
  CHECK(library, "a track whose grid says another tempo here than the library: still the master's 126.00");
  tu_fader(0, 1.0123, 0.05);
  wait_s(0.3);
  int follows = shows_tempo(1, "127.55", "+2.86%", AMBER);
  int own = shows_tempo(0, "127.55", "+1.23%", mdj_rgb565(160, 160, 180));
  CHECK(follows && own, "the master's fader to +1.23%%: 127.55 on both decks within 0.3 s (%d, %d)", follows, own);
  tu_fader(0, 1, 0.05);
  wait_s(1);
  tu_key(1, K_MASTER);
  wait_s(1);
  int master = TU[1].a->net.sync.master && shows_tempo(1, "126.00", "+1.61%", mdj_rgb565(160, 160, 180));
  CHECK(master, "it takes MASTER: still 126.00 and +1.61%%");
  tu_end();
  /* a deck by itself: to the nearest hundredth, with its sign */
  tu_start(&c);
  tu_run(1);

  static const struct {
    int32_t q16;
    uint32_t bpm100;
    const char *bpm, *percent;
  } T[] = {
      {65536, 12800, "128.00", "+0.00%"},        {65536 - 256, 12800, "127.50", "-0.39%"}, /* (A63: +0.39 %) */
      {65536 - 33, 12800, "127.94", "-0.05%"},   {65536 + 33, 12800, "128.06", "+0.05%"},
      {65536 - 3, 12800, "127.99", "+0.00%"}, /* (0.0046 %) */
      {66593, 12400, "126.00", "+1.61%"},     /* (125.99994) */
      {65536 - 3932, 12400, "116.56", "-6.00%"}, {65536 + 65536 * 16 / 100, 17400, "201.84", "+16.00%"},
      {65536 / 2, 17400, "87.00", "-50.00%"},
  };

  int good = 0, n = (int)(sizeof T / sizeof T[0]);
  for (int i = 0; i < n; i++) {
    int ok = alone_shows(T[i].q16, T[i].bpm100, T[i].bpm, T[i].percent);
    if (!ok)
      printf("  (%u at %+.3f %%: not %s and %s)\n", T[i].bpm100, (T[i].q16 - 65536) / 655.36, T[i].bpm, T[i].percent);
    good += ok;
  }
  CHECK(good == n, "a deck by itself: BPM and percentage to the nearest hundredth, the sign its own (%d of %d)", good,
        n);
  tu_end();
}

/* ---------- range ---------- */
/* SYNC pressed at 7 s on a 124.00 track at +-10 %, the master at `bpm`, the deck 0.3 beat off */
static void far_master(double bpm, int keylock) {
  tu_cfg_t c = tu_defaults();
  c.bpm[0] = bpm;
  c.bpm[1] = 124;
  c.off_beat = 0.3;
  c.keylock = keylock;
  tu_start(&c);
  TU[1].a->cfg.range_i = 1; /* +-10 % */
  tu_run(5);
  TU[0].deck.clk.playing = TU[1].deck.clk.playing = 1;
  tu_run(6);
  tu_key(0, K_MASTER);
  tu_run(9);
  tu_key(1, K_SYNC);
  tu_run(9.1);
}

/* past the fader's range, as far as the deck can play (DECISIONS Q309): on the beat, and the screen as ever */
static void range_far(void) {
  static const struct {
    double bpm;
    const char *shows, *percent;
  } FAR[5] = {{140, "140.00", "+12.90%"},
              {174, "174.00", "+40.32%"},
              {246, "246.00", "+98.39%"},
              {93, "93.00", "-25.00%"},
              {68.2, "68.20", "-45.00%"}};

  for (int k = 0; k < 5; k++)
    for (int keylock = 0; keylock < 2; keylock++) {
      far_master(FAR[k].bpm, keylock);
      int shown = 0;
      for (int i = 0; i < 40; i++) {
        /* (with MASTER TEMPO its line has another colour) */
        shown += keylock || shows_tempo(1, FAR[k].shows, FAR[k].percent, AMBER);
        wait_s(0.1);
      }
      tu_gave_t h = tu_gave(9, now_s() - 0.1, 9.15);
      CHECK(
          h.out < 0.085 && h.most < ON_BEAT && shown == 40 && TU[1].a->net.sync.locked,
          "a 124.00 track at +-10 %% behind a master at %.2f%s: followed, on the beat %.0f ms after SYNC, %.1f ms off; its screen %s and %s (%d of 40)",
          FAR[k].bpm, keylock ? ", MASTER TEMPO" : "", h.out * 1000, h.most, FAR[k].shows, FAR[k].percent, shown);
      tu_end();
    }
}

/* what was heard from true time `from` on, in BPM: the least and the most, by the master's tempo */
static void heard_bpm(double from, double master, double *least, double *most) {
  double lo = 1e9, hi = -1e9;
  for (int i = 0; i < tu_ntempos; i++) {
    if (tu_tempos[i].t < from)
      continue;
    lo = fmin(lo, tu_tempos[i].off);
    hi = fmax(hi, tu_tempos[i].off);
  }
  *least = master * (1 + lo / 100);
  *most = master * (1 + hi / 100);
}

/* SYNC pressed behind a master out of reach, which comes within it half a second later: what SYNC was pressed for is
 * still due, the skip */
static void range_soon(void) {
  far_master(255, 0);
  const long log = ftell(stderr);
  wait_s(0.5);
  tu_fader(0, 240.0 / 255, 0.05);
  const double at = now_s();
  wait_s(3);
  const tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.5);
  CHECK(!TU[1].a->net.sync.out_of_range && log_count(log, "sync: on the beat of", "skipped") == 1 && h.out < 0.35 &&
            h.most < ON_BEAT,
        "a master at 255.00 slows to 240.00 half a second after SYNC: a skip, on its beat after %.2f s (%.1f ms off)",
        h.out, h.most);
  tu_end();
}

/* a master at twice the deck's tempo or more: it stands at +100 %, steady, and says so */
static void stands_at_the_bound(double master) {
  far_master(master, 0);
  app_t *a = TU[1].a;
  int stands = 1, shown = 0, red = 0, lit = 0;
  double least = 0, most = 0;
  memset(&a->ui.out, 0, sizeof a->ui.out);
  for (int i = 0; i < 200; i++) {
    stands &= TU[1].deck.clk.pitch_q16 == 131072;
    shown += shows_tempo(1, "248.00", "+100.00%", AMBER);
    red += shows(&MDJ_F_SMALL, 448, 206, "SYNC", mdj_rgb565(255, 80, 80), GROUND);
    tu_cur = &TU[1];
    app_led_state(a);
    lit += (a->ui.out.want >> LED_SYNC) & 1;
    wait_s(0.1);
  }
  heard_bpm(9.2, master, &least, &most);
  CHECK(stands && most - least < 0.0025 && fabs(least - 248) < 0.03,
        "a master at %.2f: the deck stands at +100 %%, heard at %.2f to %.2f BPM in the twenty seconds after SYNC",
        master, least, most);
  CHECK(
      shown == 200 && red > 60 && red < 140 && lit > 60 && lit < 140,
      "... its screen: 248.00 and +100.00%% in every one of 200 pictures (%d), SYNC blinking red (%d), the lamp with it (%d)",
      shown, red, lit);
}

/* ... and back within reach */
static void range_beyond(void) {
  stands_at_the_bound(248);
  tu_end();
  stands_at_the_bound(255);
  app_t *a = TU[1].a;
  tu_fader(0, 240.0 / 255, 0.05);
  double at = now_s();
  wait_s(5);
  tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 4.4);
  /* (SYNC was pressed twenty seconds ago: what it could not do then comes no more as a skip out of the blue) */
  CHECK(
      !a->net.sync.out_of_range && h.out > 0.5 && h.out < 4.4 && h.most < ON_BEAT,
      "the master slows to 240.00, within reach after twenty seconds: the deck slides onto its beat, in after %.1f s (%.1f ms off)",
      h.out, h.most);
  tu_fader(0, 1, 0.05);
  wait_s(0.4);
  watch_tempo();
  wait_s(11.54); /* (its beat runs away from ours meanwhile, a whole one and more) */
  tu_after_pass = 0;
  const int was = a->net.sync.out_of_range && a->net.sync.target_q16 == 131072, unsteady = (int)pulled;
  tu_fader(0, 200.0 / 255, 0.05); /* (not 240: a slide may go no further than +100 % either) */
  at = now_s();
  wait_s(5);
  h = tu_gave(at, now_s() - 0.1, at + 3);
  CHECK(
      was && passes > 1000 && !unsteady && h.out > 0.5 && h.out < 3 && h.most < ON_BEAT,
      "up to 255.00 for twelve seconds: at +100 %%, steady (%d of %d passes not); and to 200.00: it slides onto the beat, in after %.1f s",
      unsteady, (int)passes, h.out);
  tu_end();
}

/* SYNC off beyond the fader's range: the tempo stays, and the fader's end gets the deck back; the message names that
 * end */
static void range_sync_off(void) {
  far_master(174, 0);
  app_t *a = TU[1].a;
  tu_key(1, K_SYNC);
  wait_s(1);
  const int32_t kept = TU[1].deck.clk.pitch_q16;
  const int says = !strcmp(a->ui.toast, "SYNC OFF: FADER TAKES OVER AT +10.00%");
  tu_fader(1, 1.08, 0.1);
  const int waits = a->net.sync.takeover && TU[1].deck.clk.pitch_q16 == kept;
  tu_fader(1, 1.10, 0.1);
  const int has = !a->net.sync.takeover && TU[1].deck.clk.pitch_q16 == a->dk.fader_q16;
  CHECK(fabs(kept / 65536.0 - 174.0 / 124) < 0.0001 && says && waits && has,
        "SYNC off at +40.32 %% with a fader of +-10 %%: the tempo stays; \"%s\", and there it does", a->ui.toast);
  tu_end();
}

static void part_range(void) {
  range_soon();
  screens_init();
  range_far();
  range_beyond();
  range_sync_off();
}

/* ---------- words ---------- */
#define YELLOW mdj_rgb565(255, 220, 80)

/* the message's line on the deck: a black bar of 244 x 12 at 0,206 on the deck's ground, the whole text on it from
 * 6,207 on */
static int deck_message_whole(const char *text) {
  int w = 6 + mdj_fb_textw(&MDJ_F_SMALL, text);
  if (w < 244)
    w = 244;
  mdj_fb_fill(&want, 0, 206, w, 13, GROUND);
  mdj_fb_fill(&want, 0, 206, 244, 12, mdj_rgb565(0, 0, 0));
  mdj_fb_print(&want, &MDJ_F_SMALL, 6, 207, text, YELLOW, 0);
  for (int r = 206; r < 219; r++)
    if (memcmp(&shot_mem[r * SW], &want_mem[r * SW], (size_t)w * 2))
      return 0;
  return 1;
}

/* the message standing now: is it whole, on the deck, in the browser's bar and on LOADING? */
static int whole_everywhere(int unit) {
  app_t *a = TU[unit].a;
  const uint16_t yellow = YELLOW, black = mdj_rgb565(0, 0, 0);
  if (!a->ui.toast[0])
    return 0;
  a->ui.screen = SCREEN_DECK;
  draw(unit);
  int deck = deck_message_whole(a->ui.toast);
  a->ui.screen = SCREEN_BROWSE;
  draw(unit);
  int bar = shows(&MDJ_F_MED, 6, 0, a->ui.toast, yellow, black);
  a->ui.screen = SCREEN_DECK;
  mdj_deck_t *d = a->dk.deck;
  a->dk.deck = 0;
  a->load.loading = 1;
  draw(unit);
  int loading = shows(&MDJ_F_MED, 6, 206, a->ui.toast, yellow, black);
  a->load.loading = 0;
  a->dk.deck = d;
  if (!deck || !bar || !loading)
    printf("  (\"%s\": deck %d, browser %d, LOADING %d)\n", a->ui.toast, deck, bar, loading);
  return deck && bar && loading;
}

static void part_words(void) {
  screens_init();
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(20);
  app_t *a = TU[1].a;
  mdj_deck_t *d = &TU[1].deck;
  d->slip = 1; /* (SLIP stands left of it: they must not touch) */
  draw(1);
  int sync =
      shows(&MDJ_F_SMALL, 448, 206, "SYNC", AMBER, GROUND) && !shows(&MDJ_F_SMALL, 428, 206, "BPM SYNC", AMBER, GROUND);
  tu_bend(1, 0.025, 0.4);
  wait_s(0.1);
  int nudged = 0;
  for (int i = 0; i < 10; i++) { /* (it does not blink) */
    draw(1);
    nudged += shows(&MDJ_F_SMALL, 428, 206, "BPM SYNC", AMBER, GROUND) &&
              shows(&MDJ_F_SMALL, 400, 206, "SLIP", AMBER, GROUND);
    wait_s(0.1);
  }
  memset(&a->ui.out, 0, sizeof a->ui.out);
  int lit = 0;
  for (int i = 0; i < 10; i++) {
    tu_cur = &TU[1];
    app_led_state(a);
    lit += (a->ui.out.want >> LED_SYNC) & 1;
    wait_s(0.1);
  }
  d->slip = 0;
  CHECK(sync && nudged == 10 && lit == 10,
        "SYNC, and nudged BPM SYNC beside SLIP: whole and steady (%d of 10), its light on (%d of 10)", nudged, lit);
  int bpm = shows_tempo(1, "144.00", "+1.41%", AMBER);
  CHECK(bpm, "nudged, the deck still shows the master's 144.00 and +1.41%%");
  tu_key(1, K_SYNC); /* off, and on again: lined up */
  tu_key(1, K_SYNC);
  int on = !strcmp(a->ui.toast, "BEAT SYNC ON") && whole_everywhere(1);
  wait_s(3);
  tu_key(1, K_SYNC);
  int off = !strcmp(a->ui.toast, "SYNC OFF: FADER TAKES OVER AT +1.41%") && whole_everywhere(1);
  CHECK(on && off, "SYNC pressed: \"BEAT SYNC ON\"; off: \"%s\": both whole on the deck, in the browser and on LOADING",
        a->ui.toast);
  int at = shows_tempo(1, "144.00", "+1.41%", mdj_rgb565(160, 160, 180));
  tu_fader(1, 1.01, 0.05);
  int waits = TU[1].deck.clk.pitch_q16 == a->net.sync.pitch_q16 && a->net.sync.takeover;
  tu_fader(1, 1.02, 0.05);
  int takes = !a->net.sync.takeover && TU[1].deck.clk.pitch_q16 == a->dk.fader_q16;
  CHECK(at && waits && takes,
        "and so it does: the deck stands at +1.41%%, the fader at +1%% leaves it there, through it to +2%% it has it");
  /* the longest the messages of the sync can get */
  static const char *const LONG[] = {MDJ_NEEDS_BEATS,
                                     "SYNC OFF: FADER TAKES OVER AT -16.00%",
                                     "SYNC OFF: FADER TAKES OVER AT +100.00%",
                                     "MASTER MOVED: SYNC OFF (PLAYING)",
                                     "BEAT SYNC ON: ASKING FOR A MASTER",
                                     "SYNC OFF (THIS DECK IS MASTER)",
                                     "MASTER MOVED: SYNC FOLLOWS IT",
                                     "MASTER MOVED TO ANOTHER PLAYER",
                                     "MASTER OFF: PLAYER NUMBER LOST",
                                     "KEY SYNC ON (THE MASTER SENDS NO KEY)",
                                     "KEY SYNC ON (WAITING FOR A MASTER)"};
  int whole = 0, n = (int)(sizeof LONG / sizeof LONG[0]);
  tu_cur = &TU[1];
  for (int i = 0; i < n; i++) {
    app_toast(a, LONG[i]);
    whole += whole_everywhere(1);
  }
  app_toast(a, "SYNC OFF: MOVE THE FADER THROUGH TO TAKE OVER");
  a->ui.screen = SCREEN_DECK;
  draw(1);
  CHECK(!deck_message_whole(a->ui.toast), "(the measure itself: A63's message, 45 letters, is found cut)");
  CHECK(whole == n, "the longest messages of the sync: %d of %d whole everywhere", whole, n);
  tu_end();
}

/* ---------- both ---------- */
/* SYNC and QUANTIZE together: what waits keeps the deck's own beat, and in BEAT SYNC that is the master's */
#define CUE_AT(k) (5.0 + (k) % 3) /* beats: where the hot cue stands, near the start of the track */

/* hot cue A set on that beat, and its key; 1: it waits */
static int cue_waits(tu_unit_t *u, double place) {
  u->deck.hot[0] = (uint32_t)(u->first + place * u->beat_frames);
  tu_key(1, K_HOT1);
  return mdj_jump_waits(&u->deck) && !u->deck.jump.down;
}

/* the deck plays what comes after that beat, so many seconds of it at most */
static int plays_from(const tu_unit_t *u, double place, double seconds) {
  const double in = tu_in_beats(u, deck_at(u)) - place;
  return u->deck.clk.playing && in > 0 && in < seconds / beat_s();
}

static int skipped(long log) {
  return log_count(log, "sync: ", "skipped");
}

static void both_hot_cues(tu_unit_t *u, const char *what) {
  const long log = ftell(stderr);
  int came = 0, full = 0;
  double most = 0;
  for (int i = 0; i < 8; i++) {
    wait_s(0.7 + 0.42 * late_chance(4, 41, (uint64_t)i));
    const double at = now_s();
    const uint32_t gen = u->deck.jump_gen;
    cue_waits(u, CUE_AT(i));
    wait_s(1.5);
    came += u->deck.jump_gen == gen + 1 && plays_from(u, CUE_AT(i), 1.6);
    full += !S1->bpm_sync;
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  CHECK(
      came == 8 && full == 8 && most < ON_BEAT && !skipped(log),
      "%s, eight hot cues at any moment: each comes with its beat (%d), the deck never more than %.1f ms off the master's, in BEAT SYNC (%d), and nothing skips",
      what, came, most, full);
}

/* PLAY and CUE pressed while one waits: they do nothing, to the sync either: it neither lines the deck up anew nor
 * thinks that it stands */
static void both_keys(tu_unit_t *u) {
  const long log = ftell(stderr);
  int came = 0, n = 0;
  double most = 0;
  for (int i = 0; i < 8; i++) {
    wait_s(0.7 + 0.42 * late_chance(4, 42, (uint64_t)i));
    const double at = now_s();
    const int waits = cue_waits(u, CUE_AT(i));
    wait_s(0.01);
    if (waits && mdj_jump_waits(&u->deck)) {
      n++;
      tu_key(1, i % 2 ? K_CUE : K_PLAY);
      wait_s(0.01);
      if (i % 2)
        key_up(1, K_CUE);
    }
    wait_s(1.5);
    came += plays_from(u, CUE_AT(i), 1.6);
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  CHECK(n >= 5 && came == 8 && most < ON_BEAT && !skipped(log) && !S1->bpm_sync,
        "... PLAY or CUE pressed while one waits, %d times: the hot cue comes (%d), %.1f ms off at most, in BEAT SYNC",
        n, came, most);
}

/* SYNC pressed while one waits, on a deck beside the beat: one skip, at once, as measured on a CDJ, and the hot cue
 * comes with the next beat the deck has then, from its first frame (read from the sound) */
static void both_sync_meanwhile(tu_unit_t *u) {
  int n = 0, came = 0, whole = 0, once = 0;
  double out = 0, most = 0;
  for (int i = 0; i < 12; i++) {
    tu_key(1, K_SYNC);
    tu_jump(1, 0.12 + 0.065 * i);
    wait_s(1 + 0.42 * late_chance(4, 43, (uint64_t)i));
    const int waits = cue_waits(u, CUE_AT(i));
    wait_s(i % 2 ? 0 : 0.02);
    if (!waits || !mdj_jump_waits(&u->deck) || u->deck.jump.down) {
      tu_key(1, K_SYNC);
      wait_s(2);
      continue;
    }
    const long log = ftell(stderr);
    const double at = now_s();
    tu_key(1, K_SYNC);
    wait_s(2);
    n++;
    once += skipped(log) == 1;
    came += plays_from(u, CUE_AT(i), 2.1);
    double first = 0;
    whole += tu_first_sound(at, now_s() - 0.1, u->deck.hot[0] + u->beat_frames, &first) >= 0 &&
             fabs(first - (double)u->deck.hot[0]) < 1.5;
    const tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.15);
    out = fmax(out, h.out);
    most = fmax(most, h.most);
  }
  CHECK(
      n >= 8 && once == n && came == n && whole == n && out < 0.1 && most < ON_BEAT,
      "... SYNC pressed while one waits, the deck beside the beat, %d times: one skip (%d), on the beat after %.0f ms at most, and the hot cue comes on it too (%d), from its first frame (%d), %.1f ms off",
      n, once, out * 1000, came, whole, most);
}

/* the master's beat jumps while one waits: the deck slides after it as ever, and the hot cue comes all the same, in the
 * middle of it. It has kept the deck's beat, so the slide goes on: no skip on top of it */
static void both_master_jumps(tu_unit_t *u) {
  const long log = ftell(stderr);
  int n = 0, came = 0, full = 0;
  double most = 0;
  for (int i = 0; i < 8; i++) {
    wait_s(1 + 0.42 * late_chance(4, 44, (uint64_t)i));
    const int waits = cue_waits(u, CUE_AT(i));
    tu_jump(0, i % 2 ? 0.27 : -0.31);
    wait_s(5);
    if (!waits)
      continue;
    n++;
    came += plays_from(u, CUE_AT(i), 5.6);
    full += !S1->bpm_sync;
    most = fmax(most, tu_gave(now_s() - 1, now_s() - 0.1, 0).most);
  }
  const int skips = skipped(log);
  CHECK(
      n >= 5 && came == n && full == n && most < ON_BEAT && !skips,
      "... the master's beat jumps while one waits, %d times: the hot cue comes (%d), and the deck slides onto the new beat, %.1f ms off at most then, in BEAT SYNC (%d), %d skips",
      n, came, most, full, skips);
}

/* a nudge has put the deck beside the beat, and that is the DJ's own timing: the hot cue waits for the deck's own beat,
 * and what he did stays */
static void both_after_a_nudge(tu_unit_t *u) {
  const long log = ftell(stderr);
  const double home = steady_place(3), there = nudge_bend();
  int came = 0;
  for (int i = 0; i < 4; i++) {
    wait_s(0.7 + 0.42 * late_chance(4, 45, (uint64_t)i));
    cue_waits(u, CUE_AT(i));
    wait_s(1.5);
    came += plays_from(u, CUE_AT(i), 1.6);
  }
  double after = 0;
  const int stays = stays_at(there, 2, &after);
  CHECK(
      came == 4 && stays && there - home > 5 && !skipped(log),
      "... after a nudge of %.1f ms, four hot cues: each comes (%d), and the deck is beside the beat as he put it (%+.1f ms), in BPM SYNC",
      there - home, came, after - home);
  sync_twice();
}

/* a loop by its button, halved in its second half, and left: the beat that runs is played out, so the deck stays on the
 * master's in it and after it, and nothing skips */
static void both_halved(tu_unit_t *u) {
  static const double AT[6] = {2.2, 2.35, 2.6, 2.75, 3.3, 3.6};
  const long log = ftell(stderr);
  int halved = 0, left = 0, full = 0;
  double most = 0;
  for (int i = 0; i < 6; i++) {
    wait_s(0.5);
    const double at = now_s();
    tu_key(1, K_AUTO_LOOP_4);
    const double in = u->deck.loop_in;
    while ((deck_at(u) - in) / u->beat_frames < AT[i])
      wait_s(0.002);
    tu_key(1, K_LOOP_HALF);
    wait_s(2.5 + 0.13 * i);
    const double here = (deck_at(u) - in) / u->beat_frames;
    halved += u->deck.loop_active && here >= 0 && here < 2;
    tu_key(1, K_RELOOP);
    wait_s(1.5);
    left += !u->deck.loop_active;
    full += !S1->bpm_sync;
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  CHECK(
      halved == 6 && left == 6 && full == 6 && most < ON_BEAT && !skipped(log),
      "... a loop of 4 beats halved in its second half, and left, six times: 2 beats round and round (%d), never more than %.1f ms off the beat, in BEAT SYNC (%d), nothing skips",
      halved, most, full);
}

/* ... and held on, it lets go by itself, after as many beats as a CDJ gives it (FINDINGS Addendum 107 §3d): that is on
 * the beat, too, and the finger still on the button */
static void both_slip_by_itself(tu_unit_t *u) {
  const long log = ftell(stderr);
  int held = 0, back = 0, full = 0;
  double most = 0;
  mdj_slip_set(&u->deck, 1);
  for (int i = 0; i < 6; i++) {
    wait_s(1 + 0.42 * late_chance(4, 49, (uint64_t)i));
    const double at = now_s(), from = tu_in_beats(u, deck_at(u));
    cue_waits(u, CUE_AT(i));
    WAIT_UNTIL(u->deck.slipping);
    const double came = now_s();
    WAIT_UNTIL(!u->deck.slipping);
    const double beats = mdj_pad_beats(u->deck.rate, (uint32_t)u->beat_frames);
    /* (pressed just past the beat it began that much further on: a press up to 57 ms after it counts as on it) */
    const double less = beats - (now_s() - came) / beat_s();
    held += less > -0.06 && less < 0.06 + 0.057 / beat_s();
    wait_s(1.2);
    const double on = tu_in_beats(u, deck_at(u)) - from, passed = (now_s() - at) / beat_s();
    back += !u->deck.slipping && fabs(on - passed) < 0.1;
    full += !S1->bpm_sync;
    key_up(1, K_HOT1);
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  mdj_slip_set(&u->deck, 0);
  CHECK(
      held == 6 && back == 6 && full == 6 && most < ON_BEAT && !skipped(log),
      "... and held on, six times: it lets go by itself after its beats (%d), the track is back where it would have been (%d), never more than %.1f ms off the beat, in BEAT SYNC (%d)",
      held, back, most, full);
}

/* SYNC pressed on a deck beside the beat while a halved loop plays its beat out, the deck behind the loop's new end
 * still: on the beat, and in the loop */
static void both_halved_sync(tu_unit_t *u) {
  int outside = 0, stays = 0;
  double out = 0;
  for (int i = 0; i < 6; i++) {
    tu_key(1, K_SYNC);
    tu_jump(1, 0.15 + 0.13 * i);
    wait_s(0.5);
    set_loop(4);
    const double in = u->deck.loop_in;
    while (fabs(((double)mdj_pos(&u->deck) - in) / u->beat_frames - 2.3) > 0.02)
      wait_s(0.002);
    tu_key(1, K_LOOP_HALF);
    outside += mdj_loop_end(&u->deck) > u->deck.loop_out && mdj_pos(&u->deck) >= u->deck.loop_out;
    const double at = now_s();
    tu_key(1, K_SYNC);
    wait_s(3);
    out = fmax(out, tu_gave(at, now_s() - 0.1, 0).out);
    const uint32_t here = mdj_pos(&u->deck);
    stays += u->deck.loop_active && here >= u->deck.loop_in && here < u->deck.loop_out;
    tu_key(1, K_RELOOP);
    wait_s(0.5);
  }
  CHECK(
      outside == 6 && out < 0.085 && stays == 6,
      "... SYNC pressed while a halved loop plays its beat out, six times (%d): on the beat after %.0f ms at most, and still in the loop (%d)",
      outside, out * 1000, stays);
}

/* SLIP: a hot cue held comes with its beat, and let go the track is back on the next, where it would have been */
static void both_slip(tu_unit_t *u) {
  const long log = ftell(stderr);
  int held = 0, back = 0, full = 0;
  double most = 0;
  mdj_slip_set(&u->deck, 1);
  for (int i = 0; i < 6; i++) {
    wait_s(1 + 0.42 * late_chance(4, 46, (uint64_t)i));
    const double at = now_s(), from = tu_in_beats(u, deck_at(u));
    cue_waits(u, CUE_AT(i));
    wait_s(0.9 + 0.1 * i);
    held += u->deck.slipping && plays_from(u, CUE_AT(i), 2.2);
    key_up(1, K_HOT1);
    wait_s(1.2);
    const double on = tu_in_beats(u, deck_at(u)) - from, passed = (now_s() - at) / beat_s();
    back += !u->deck.slipping && fabs(on - passed) < 0.1;
    full += !S1->bpm_sync;
    most = fmax(most, tu_gave(at, now_s() - 0.1, 0).most);
  }
  mdj_slip_set(&u->deck, 0);
  CHECK(
      held == 6 && back == 6 && full == 6 && most < ON_BEAT && !skipped(log),
      "... SLIP, a hot cue held, six times: it comes (%d), and let go the track is back where it would have been (%d), never more than %.1f ms off the beat, in BEAT SYNC (%d)",
      held, back, most, full);
}

/* a loop that runs beside the master's beat: of half a beat or a quarter, which does so at every other turn; or of two,
 * halved beside the beat while QUANTIZE was off */
static void loop_off_beat(tu_unit_t *u, int i) {
  if (i % 3 < 2) {
    tu_key(1, i % 3 ? K_AUTO_LOOP_1_4 : K_AUTO_LOOP_1_2);
    return;
  }
  tu_key(1, K_AUTO_LOOP_4);
  const double in = u->deck.loop_in;
  u->deck.quantize = 0;
  WAIT_UNTIL(fabs((deck_at(u) - in) / u->beat_frames - 2.3) < 0.02);
  tu_key(1, K_LOOP_HALF);
  u->deck.quantize = 1;
}

/* a hot cue pressed in it comes by the deck's own beat, in a short loop at one of its turns. It sounds whole, and so
 * does what is left of the loop; the deck slides onto the master's beat meanwhile, as a CDJ does (FINDINGS Addendum 107
 * §3b) */
static void both_out_of_such_a_loop(tu_unit_t *u) {
  const long log = ftell(stderr);
  int came = 0, beside = 0, full = 0;
  double most = 0;
  for (int i = 0; i < 12; i++) {
    wait_s(0.6);
    loop_off_beat(u, i);
    wait_s(0.9 + 0.42 * late_chance(4, 47, (uint64_t)i));
    const uint32_t gen = u->deck.jump_gen;
    cue_waits(u, CUE_AT(i));
    WAIT_UNTIL(u->deck.jump_gen != gen);
    const double at = now_s();
    wait_s(3.5); /* (at a turn of the loop it can be half a beat beside the master's, and slides all that way) */
    came += plays_from(u, CUE_AT(i), 3.9);
    beside += tu_gave(at + QUEUE_S + 0.005, at + 0.15, 0).most > 20;
    full += !S1->bpm_sync;
    most = fmax(most, tu_gave(now_s() - 0.5, now_s() - 0.1, 0).most);
  }
  const int skips = skipped(log);
  CHECK(
      came == 12 && beside >= 6 && full == 12 && most < ON_BEAT && !skips,
      "... a hot cue out of a loop beside the beat, of 1/2, 1/4 and 2 beats, twelve times, beside the beat itself in %d: it comes (%d) and is not torn (%d skips), and the deck slides onto the beat: %.1f ms off at most, 3 s on, in BEAT SYNC (%d)",
      beside, came, skips, most, full);
}

/* ... held in SLIP: nothing pulls it, and let go the track is back where it would have been. In the last six the hot
 * cue is pressed in the loop's first pass: the loop itself never turns */
static void both_such_a_loop_in_slip(tu_unit_t *u) {
  const long log = ftell(stderr);
  int held = 0, back = 0;
  double most = 0;
  mdj_slip_set(&u->deck, 1);
  for (int i = 0; i < 15; i++) {
    const int first_pass = i >= 9;
    wait_s(1 + 0.42 * late_chance(4, 48, (uint64_t)i));
    if (first_pass)
      WAIT_UNTIL(fabs(tu_wrap(tu_in_beats(u, deck_at(u)) - 0.15)) < 0.02);
    const double at = now_s(), from = tu_in_beats(u, deck_at(u));
    loop_off_beat(u, first_pass ? 0 : i);
    wait_s(first_pass ? 0.03 + 0.01 * (i - 9) : 0.7 + 0.1 * i);
    /* (that one lies on its beat to the frame, and comes as the loop would turn) */
    cue_waits(u, first_pass ? CUE_AT(1) : CUE_AT(i));
    wait_s(0.9 + 0.07 * (i % 9)); /* (not for as long as four beats of the cue: then it would be over by itself) */
    /* (the hold's 1.5 %, where it has come on the beat; a slide is more) */
    held += u->deck.slipping && fabs((double)u->deck.clk.pitch_q16 / S1->target_q16 - 1) < 0.016;
    const double let = now_s();
    key_up(1, K_HOT1);
    wait_s(1.4);
    const double on = tu_in_beats(u, deck_at(u)) - from, passed = (now_s() - at) / beat_s();
    back += !u->deck.slipping && fabs(on - passed) < 0.15;
    most = fmax(most, tu_gave(let + beat_s() + QUEUE_S + BUSY_S, now_s() - 0.1, 0).most);
  }
  mdj_slip_set(&u->deck, 0);
  const int skips = skipped(log);
  CHECK(
      held == 15 && back == 15 && most < ON_BEAT && !skips,
      "... held in SLIP, fifteen times: no slide (%d), and let go the track is back where it would have been (%d), %.1f ms off the beat at most, nothing skips (%d)",
      held, back, most, skips);
}

/* the master's beat jumps while a hot cue is held in SLIP, and the deck slides after it. Let go in the middle of that,
 * the track is back, and put on the new beat at once */
static void both_slip_in_a_slide(tu_unit_t *u) {
  const long log = ftell(stderr);
  int slides = 0, back = 0;
  double out = 0, most = 0;
  mdj_slip_set(&u->deck, 1);
  for (int i = 0; i < 6; i++) {
    wait_s(1 + 0.42 * late_chance(4, 51, (uint64_t)i));
    cue_waits(u, CUE_AT(i));
    wait_s(0.7);
    tu_jump(0, i % 2 ? 0.31 : -0.27);
    slides += slide_begins(u);
    wait_s(0.3);
    key_up(1, K_HOT1);
    WAIT_UNTIL(!u->deck.slipping);
    const double at = now_s();
    back += !u->deck.slipping;
    wait_s(1.5);
    const tu_gave_t h = tu_gave(at, now_s() - 0.1, at + 0.085);
    out = fmax(out, h.out);
    most = fmax(most, h.most);
  }
  mdj_slip_set(&u->deck, 0);
  const int skips = skipped(log);
  CHECK(
      slides == 6 && back == 6 && skips == 6 && out < 0.085 && most < ON_BEAT,
      "... SLIP, a hot cue held, let go in the middle of a slide after the master's jump, six times (%d): one skip each (%d), on the beat %.0f ms after the track is back, %.1f ms off then",
      slides, skips, out * 1000, most);
}

/* a deck that has just been started keeps silent until it is aimed, and does not run yet: a second hot cue in that
 * moment goes at once, and is the one that is aimed */
static void both_in_the_silence(tu_unit_t *u) {
  int silent = 0, at_once = 0, right = 0;
  double most = 0;
  u->deck.hot[1] = (uint32_t)(u->first + 20 * u->beat_frames);
  for (int i = 0; i < 8; i++) {
    tu_key(1, K_PLAY);
    wait_s(1.1 + 0.42 * late_chance(4, 47, (uint64_t)i));
    cue_waits(u, CUE_AT(i));
    silent += u->deck.clk.playing && u->deck.quiet > 0;
    tu_key(1, K_HOT2);
    at_once += !u->deck.jump.what && mdj_pos(&u->deck) == u->deck.hot[1];
    wait_s(2.5);
    right += plays_from(u, 20, 2.9) && !S1->bpm_sync; /* (from up to half a beat further on, as by PLAY) */
    most = fmax(most, tu_gave(now_s() - 1, now_s() - 0.1, 0).most);
  }
  CHECK(
      silent == 8 && at_once == 8 && right == 8 && most < ON_BEAT,
      "... a paused deck started by a hot cue, and another one pressed before it is aimed (%d times in its silence): that one, at once (%d), and on the beat (%d; %.1f ms off at most)",
      silent, at_once, right, most);
}

/* VINYL mode. A hand on the platter while a hot cue waits: the deck stands on the cue from the jump on, and as it is
 * let go it plays from there, on the master's beat. RELOOP on a paused deck: it stands on the loop, and PLAY plays
 * that, on the beat */
static void both_in_vinyl(tu_unit_t *u) {
  int n = 0, stood = 0, right = 0, waits = 0, loops = 0;
  double most = 0;
  for (int i = 0; i < 10; i++) {
    wait_s(1 + 0.42 * late_chance(4, 48, (uint64_t)i));
    cue_waits(u, CUE_AT(i));
    tu_jog(1, 0, 1);
    const int meanwhile = u->deck.jump.hand; /* (pressed just past the beat it comes at once, before the hand) */
    for (int ms = 0; ms < 900 + 80 * i; ms++) {
      tu_jog(1, 0, 1);
      wait_s(0.001);
    }
    n += meanwhile;
    /* (pressed just past the beat, the cue begins that much further on) */
    stood += meanwhile && mdj_pos(&u->deck) == u->deck.hot[0] + u->deck.jump.on;
    tu_jog(1, 0, 0);
    wait_s(3);
    if (!meanwhile)
      continue;
    right += plays_from(u, CUE_AT(i) - 0.6, 3.6) && !S1->bpm_sync;
    most = fmax(most, tu_gave(now_s() - 1, now_s() - 0.1, 0).most);
  }
  CHECK(
      n >= 6 && stood == n && right == n && most < ON_BEAT,
      "... a hand on the platter while a hot cue waits, %d times: the deck stands on the cue (%d), and let go it plays from there on the beat (%d; %.1f ms off at most)",
      n, stood, right, most);
  most = 0;
  for (int i = 0; i < 6; i++) {
    tu_key(1, K_PLAY);
    wait_s(1.1 + 0.42 * late_chance(4, 49, (uint64_t)i));
    u->deck.loop_active = 0;
    mdj_loop_set(&u->deck, (uint32_t)(u->first + 20 * u->beat_frames), (int64_t)(u->first + 24 * u->beat_frames));
    tu_key(1, K_RELOOP);
    wait_s(0.6);
    waits += !u->deck.clk.playing && !mdj_deck_waits(&u->deck) && u->deck.loop_active &&
             mdj_pos(&u->deck) == u->deck.loop_in;
    tu_key(1, K_PLAY);
    wait_s(3.5);
    const uint32_t here = mdj_pos(&u->deck);
    loops += u->deck.clk.playing && u->deck.loop_active && here >= u->deck.loop_in && here < u->deck.loop_out &&
             !S1->bpm_sync;
    most = fmax(most, tu_gave(now_s() - 1, now_s() - 0.1, 0).most);
    tu_key(1, K_RELOOP);
  }
  CHECK(
      waits == 6 && loops == 6 && most < ON_BEAT,
      "... RELOOP on a paused deck, six times: it stands on the loop, paused (%d), and PLAY plays that on the beat (%d; %.1f ms off at most)",
      waits, loops, most);
}

static void part_both(void) {
  static const int HOW[3] = {0, 5, 3};
  for (int i = 0; i < 3; i++) {
    const tu_cfg_t c = starting(&START[HOW[i]]);
    tu_begin(&c);
    tu_run(45);
    tu_unit_t *u = &TU[1];
    S1 = &u->a->net.sync;
    u->deck.quantize = 1;
    both_hot_cues(u, START[HOW[i]].what);
    both_keys(u);
    both_sync_meanwhile(u);
    both_master_jumps(u);
    both_after_a_nudge(u);
    both_halved(u);
    both_halved_sync(u);
    both_slip(u);
    both_slip_by_itself(u);
    both_in_the_silence(u);
    if (u->deck.vinyl)
      both_in_vinyl(u);
    both_out_of_such_a_loop(u);
    both_such_a_loop_in_slip(u);
    both_slip_in_a_slide(u);
    tu_end();
  }
}

static const tu_part_t PART[] = {
    {"sync", part_sync},     {"spin", part_spin},       {"play", part_play},       {"stop", part_stop},
    {"first", part_first},   {"waiting", part_waiting}, {"before", part_before},   {"back", part_back},
    {"start", part_start},   {"jumps", part_jumps},     {"preview", part_preview}, {"hand", part_hand},
    {"loop", part_loop},     {"active", part_active},   {"late", part_late},       {"window", part_window},
    {"slip", part_slip},     {"nudge", part_nudge},     {"beats", part_beats},     {"flags", part_flags},
    {"master", part_master}, {"leave", part_leave},     {"reader", part_reader},   {"screen", part_screen},
    {"range", part_range},   {"words", part_words},     {"both", part_both},
};

int main(int argc, char **argv) {
  return tu_main(argc, argv, "syncdeck", PART, (int)(sizeof PART / sizeof PART[0]));
}
