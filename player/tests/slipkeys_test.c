/* slipkeys_test — SLIP, the hot cues, the loop keys and REV as a CDJ-2000NXS2 has them (FINDINGS Addendum 107 §3d;
 * release A65, DECISIONS Q318). By the deck alone, but for `far`: where is the music after each key, against the line
 * on which it would be without that key?
 *   ramp     a hot cue pressed while PLAY spins the deck up, or PAUSE brakes: at its tempo at once
 *   pause    PAUSE while the deck spins up, or while the platter still spins after a hand: a slip pause. And in a loop
 *   late     SLIP switched on while a loop runs
 *   mode     VINYL switched off under a hand, and in a slip pause
 *   scratch  a hot cue that is held, and a hand on it: which of the two goes first
 *   leaves   a hand goes, with a START TIME: does the deck spin up?
 *   stand    a hot cue on a deck that stands: paused, on its CUE point, in a slip pause
 *   held     a hot cue held in SLIP lets go by itself, after how many beats? And a hot loop there
 *   far      ... one that lies a long way off, through the window (dj/mdj_pcm.h): is the track's sound there then?
 *   turn     REV with QUANTIZE: both turns on the next mark of the beat; what ends the wait
 *   rev      REV in SLIP: over by itself after eight beats, and by a hand
 *   cue      the CUE point is at the start of every loop that he makes
 *   push     a nudge, PITCH BEND and the fader in a slip: for the track behind it too
 *   adjust   LOOP IN and LOOP OUT in a running loop: the jog and SEARCH move that end of it
 *   over     ... what ends that, and the hand that did it
 *   sound    ... and how it sounds
 *   end      the track ends behind a slip: the lamp, what is heard, and where the deck is once the slip is over
 *   ended    the keys, SEARCH and a hand on a deck that has played its track through
 *   size     a running loop gets another size: with QUANTIZE the music plays on, without it goes back to its start
 *   cut      a loop that is longer than what is left of the track
 *   inside   what is set or called at the track's end lies in the track
 *   short    SLIP on a track of a few frames
 *
 *   slipkeys_test [PART]     prints a line a check; the exit code is 1 when one fails */
#include "dj/mdj_src.h"
#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

/* the window's decoder reads the test's own track, from memory (`far`) */
static int track_seek(mdj_src_t *s, int64_t frame);
static uint32_t track_decode(mdj_src_t *s, int16_t *to, uint32_t n);
#define mdj_src_seek   track_seek
#define mdj_src_decode track_decode
#include "dj/mdj_pcm.h"
#include "dj/mdj_deck.h"
#include "check.h"

/* ---------- the track and the deck ---------- */
enum { RATE = 44100, FRAMES = RATE * 90, PER = 256, FIRST = 100 };

/* noise, so that no two places sound alike */
static int16_t track[FRAMES * 2];
static int16_t out[PER * 2];
static mdj_beat_t beats[400];
static mdj_deck_t d, twin;

static void make_track(void) {
  uint32_t x = 1;
  for (int i = 0; i < FRAMES * 2; i++) {
    x = x * 1664525u + 1013904223u;
    track[i] = (int16_t)((int32_t)(x >> 16) * 7 / 16 - 14336);
  }
}

static int track_seek(mdj_src_t *s, int64_t frame) {
  s->pos = frame;
  return 0;
}

static uint32_t track_decode(mdj_src_t *s, int16_t *to, uint32_t n) {
  const int64_t left = s->total - s->pos;
  n = left < n ? (uint32_t)(left > 0 ? left : 0) : n;
  memcpy(to, track + s->pos * 2, (size_t)n * 4);
  s->pos += n;
  return n;
}

/* how long a beat is. (The tests take tempos at which that is a whole number of frames) */
static uint32_t beat_len;

static uint32_t at_beat(double k) {
  return FIRST + (uint32_t)lrint(k * beat_len);
}

/* where the music is that is heard, in beats of the track */
static double heard(const mdj_deck_t *e) {
  return ((double)mdj_deck_heard_pos(e) - FIRST) / beat_len;
}

/* a deck that plays at `bpm`, from beat `from` on. Hot cue A is at beat 40 */
static void deck(mdj_deck_t *e, uint32_t bpm, double from) {
  mdj_grid_t grid = {beats, 0};
  beat_len = RATE * 60 / bpm;
  for (; grid.n < 400 && at_beat(grid.n) < FRAMES; grid.n++)
    beats[grid.n] = (mdj_beat_t){at_beat(grid.n), (uint16_t)(bpm * 100), (uint8_t)(grid.n % 4 + 1)};
  mdj_deck_free(e);
  mdj_deck_init(e, track, FRAMES, RATE, grid);
  e->quantize = 0;
  e->ticks_per_rev = 3840;
  e->hot[0] = at_beat(40);
  mdj_deck_seek(e, at_beat(from));
  e->clk.playing = 1;
}

/* THE PLAYER'S WINDOW: 60 s of the track, 20 of them behind the deck, and the sound at hot cue A. The deck plays from
 * it, and its decoder makes a step a period: forwards that is one MP3 frame, as the unit does at its slowest. What it
 * keeps of SLIP's track cannot be played while it is decoded anew, a good part of the time: here never */
static mdj_src_t source = {.rate = RATE, .channels = 2, .bits = 16, .total = FRAMES};
static mdj_pcm_t window;

static void through_the_window(mdj_deck_t *e) {
  mdj_pcm_free(&window);
  memset(&window, 0, sizeof window);
  if (mdj_pcm_init(&window, &source, 60, 20))
    abort();
  mdj_pcm_set_cues(&window, e->hot, 1, 1);
  window.want = mdj_pos(e);
  while (mdj_pcm_fill_step(&window)) {
  }
  e->clk.win = (struct mdj_pcm *)&window;
}

/* a period of sound */
static void period(mdj_deck_t *e) {
  mdj_deck_render(e, out, PER);
  if (e->clk.win) {
    mdj_pcm_fill_step(&window);
    window.cue[MDJ_PCM_SHADOW_SLOT].valid = 0;
  }
}

/* A HAND: the platter turns at so many degrees a second for so many milliseconds, with the hand on its top or off, and
 * the deck plays meanwhile. As on the unit: 3840 counts a turn, new ones every 6 ms, a read each millisecond, and the
 * scratch gets them added up over 4 */
static struct {
  double angle;       /* where it is, in counts */
  int32_t seen, held; /* the counts that were read, and those of them that the scratch has still to get */
  uint32_t ms, us;    /* the time; how long since the scratch got any */
  double due;         /* output frames that are due */
  int on;             /* the hand's last word */
} jog;

static void turns(mdj_deck_t *e, double degrees, int ms, int on) {
  for (; ms > 0; ms--) {
    jog.angle += degrees * 3840 / 360 / 1000;
    const int32_t now = ++jog.ms % 6 ? jog.seen : (int32_t)floor(jog.angle), counts = now - jog.seen;
    jog.seen = now;
    jog.held += counts;
    jog.us += 1000;
    if (jog.us >= 4000 || on != jog.on) {
      mdj_jog(e, (int16_t)jog.held, jog.us, on);
      jog.held = 0;
      jog.us = 0;
      jog.on = on;
    }
    mdj_deck_nudge_read(e, counts, 1000);
    for (jog.due += RATE / 1000.0; jog.due >= PER; jog.due -= PER)
      period(e);
  }
}

/* so many periods of sound */
static void periods(mdj_deck_t *e, int n) {
  for (; n > 0; n--) {
    mdj_deck_nudge_read(e, 0, PER * 1000000 / RATE);
    period(e);
  }
}

static int in_periods(double seconds) {
  return (int)lrint(seconds * RATE / PER);
}

/* so many beats has the music gone in as many periods */
static double beats_in(int n) {
  return (double)n * PER / beat_len;
}

/* ---------- the deck and its line ---------- */
/* both decks play for so long: the other one by itself, as the line of the first; or the platter turns for both */
static int for_both;

static void beside(int ms, double degrees, int on) {
  const __typeof__(jog) was = jog;
  static __typeof__(jog) its;
  its.ms = was.ms;
  its.due = was.due;
  turns(&d, degrees, ms, on);
  const __typeof__(jog) now = jog;
  jog = its;
  turns(&twin, for_both ? degrees : 0, ms, 0);
  its = jog;
  jog = now;
}

/* two decks alike that play at 120 BPM; the first has SLIP on or not */
static void two_decks(int slip, int keylock) {
  mdj_deck_t *const both[2] = {&d, &twin};
  for (int i = 0; i < 2; i++) {
    deck(both[i], 120, 10.2);
    mdj_master_tempo(both[i], keylock);
  }
  mdj_slip_set(&d, slip);
  memset(&jog, 0, sizeof jog);
}

/* how far is the first from the line of the other, in frames? */
static double off_the_line(void) {
  return (heard(&d) - heard(&twin)) * beat_len;
}

/* ---------- ramp ---------- */
/* a hot cue 0.3 s into PLAY's spin-up, or into PAUSE's brake: how far is it behind a cue that began at its tempo, a
 * second later? In frames; 99999: the deck does not play any more */
static double cue_in_a_ramp(int brakes, int slip, int quantize, int keylock) {
  deck(&d, 120, 10.2);
  d.quantize = quantize;
  mdj_slip_set(&d, slip);
  mdj_master_tempo(&d, keylock);
  if (brakes) {
    d.brake_frames = RATE;
    periods(&d, 100);
  } else {
    d.clk.playing = 0;
    d.start_frames = RATE;
  }
  mdj_play_pause(&d);
  periods(&d, in_periods(0.3));
  mdj_hot_press(&d, 0, 0);
  periods(&d, in_periods(1));
  return d.clk.playing ? fabs(heard(&d) - 40 - beats_in(in_periods(1))) * beat_len : 99999;
}

static void part_ramp(void) {
  static const char *const WHILE[2] = {"PLAY spins the deck up", "PAUSE brakes"};
  for (int brakes = 0; brakes < 2; brakes++) {
    double worst = 0;
    for (int how = 0; how < 8; how++)
      worst = fmax(worst, cue_in_a_ramp(brakes, how & 1, how >> 1 & 1, how >> 2));
    CHECK(
        worst <= 40,
        "a hot cue 0.3 s after the key while %s (START and STOP TIME 1 s; SLIP, QUANTIZE and KEYLOCK off and on): it plays at its tempo at once (%.0f frames off after a second)",
        WHILE[brakes], worst);
  }
}

/* ---------- pause ---------- */
/* PLAY after a pause of a second: how far is the music from where it would have been had it never paused, in frames?
 * `paused_at`: where it was then */
static double off_after_the_pause(double paused_at) {
  periods(&d, in_periods(1));
  d.start_frames = 0;
  mdj_play_pause(&d);
  periods(&d, in_periods(0.5));
  return (heard(&d) - paused_at - beats_in(in_periods(1) + in_periods(0.5))) * beat_len;
}

/* PAUSE so many seconds into PLAY's spin-up (START TIME 1 s) */
static double pause_in_a_start(double seconds, int slip, int vinyl, int keylock) {
  deck(&d, 120, 10.2);
  mdj_vinyl_set(&d, vinyl);
  mdj_slip_set(&d, slip);
  mdj_master_tempo(&d, keylock);
  d.clk.playing = 0;
  d.start_frames = RATE;
  mdj_play_pause(&d);
  periods(&d, in_periods(seconds));
  const double at = heard(&d);
  mdj_play_pause(&d);
  return off_after_the_pause(at);
}

/* PAUSE while the platter still spins after a hand, thrown at so many degrees a second. The line is a twin's, which
 * only plays */
static double pause_in_a_spin(double degrees, int slip) {
  deck(&d, 120, 10.2);
  deck(&twin, 120, 10.2);
  mdj_slip_set(&d, slip);
  memset(&jog, 0, sizeof jog);
  turns(&d, 0, 300, 0);
  turns(&d, degrees, 200, 1);
  turns(&d, degrees * 0.8, 150, 0);
  const int spins = d.coast != 0;
  mdj_play_pause(&d);
  turns(&d, 0, 1000, 0);
  mdj_play_pause(&d);
  turns(&d, 0, 500, 0);
  memset(&jog, 0, sizeof jog);
  turns(&twin, 0, 2150, 0);
  return spins ? (heard(&d) - heard(&twin)) * beat_len : INFINITY;
}

/* SLIP on, before the loop of four beats or after it, and PAUSE after so many ms of that; PLAY `lasts` ms later, and
 * EXIT a second after that. As on a CDJ (FINDINGS Addendum 107 §3f) the music goes on from where it stood, and with
 * EXIT it comes onto its line: in VINYL mode the old one, in CDJ mode a new one that has begun with that PLAY. How far
 * off is it, both times? In frames; and is the slip as it is there? */
typedef struct {
  double on, line;
  int right;
} loop_pause_t;

static loop_pause_t pause_in_a_loop(int vinyl, int keylock, int slip_first, int knobs, int after, int lasts) {
  loop_pause_t is;
  two_decks(slip_first, keylock);
  d.vinyl = twin.vinyl = vinyl;
  d.start_frames = d.brake_frames = knobs;
  mdj_auto_loop(&d, 4);
  beside(100, 0, 0);
  if (!slip_first)
    mdj_slip_set(&d, 1);
  beside(after, 0, 0);
  mdj_play_pause(&d);
  beside(lasts, 0, 0);
  const int in_it = d.slipping == vinyl && !d.clk.playing && d.loop_active;
  const double stood = heard(&d), then = heard(&twin);
  mdj_play_pause(&d);
  beside(knobs * 1000 / RATE + 100, 0, 0);
  const double line = vinyl ? 0 : then - stood;
  is.on = fabs(heard(&d) - stood - (heard(&twin) - then) * (knobs ? 0 : 1)) * beat_len;
  is.right = in_it && d.slipping && d.loop_active;
  beside(900, 0, 0);
  mdj_loop_exit(&d);
  beside(100, 0, 0);
  is.line = fabs(heard(&d) - heard(&twin) + line) * beat_len;
  is.right &= !d.slipping && !d.loop_active;
  return is;
}

static void part_pause(void) {
  double worst = 0, stood = 0;
  for (int k = 0; k < 10; k++)
    worst = fmax(worst, fabs(pause_in_a_start(0.1 + 0.1 * (k / 2), 1, 1, k & 1)));
  /* (it stood for that second) */
  for (int k = 0; k < 4; k++)
    stood = fmax(stood, fabs(pause_in_a_start(0.3, k & 1, !(k & 1), k >> 1) + in_periods(1) * PER));
  CHECK(
      worst <= 40,
      "SLIP, PAUSE 0.1 to 0.5 s into PLAY's spin-up (START TIME 1 s), KEYLOCK off and on: a slip pause, PLAY goes on where the music would have been (%.0f frames off)",
      worst);
  CHECK(
      stood <= 0.1 * RATE,
      "... with SLIP off, and in CDJ mode, a plain one: from where it stopped (%.0f frames off; KEYLOCK plays out what it holds, a tenth of a second at most)",
      stood);
  worst = 0;
  for (int k = 0; k < 6; k++)
    worst = fmax(worst, fabs(pause_in_a_spin((k & 1 ? 1 : -1) * (500 + 150 * (k / 2)), 1)));
  CHECK(
      worst <= 2,
      "SLIP, PAUSE while the platter still spins after a hand, backwards and forwards: a slip pause too (%.0f frames off)",
      worst);
  const double off[2] = {pause_in_a_spin(-600, 0), pause_in_a_spin(600, 0)};
  CHECK(off[0] < -RATE && off[1] < -RATE / 4,
        "... with SLIP off a plain one: from where the platter had brought the music (%.0f and %.0f frames off)",
        off[0], off[1]);
  static const int LASTS[3] = {300, 700, 3000};
  for (int vinyl = 1; vinyl >= 0; vinyl--) {
    double on = 0, line = 0;
    int right = 0;
    for (int k = 0; k < 24; k++) {
      const loop_pause_t is = pause_in_a_loop(vinyl, k & 1, k >> 1 & 1, 0, k >> 2 & 1 ? 2900 : 700, LASTS[k >> 3]);
      on = fmax(on, is.on);
      line = fmax(line, is.line);
      right += is.right;
    }
    CHECK(
        on <= 0.024 * RATE && line <= 60 && right == 24,
        "SLIP, a loop, PAUSE for 0.3 to 3 s in %s and PLAY: the loop sounds on from where it stood (%.0f frames off), %s (%d of 24); EXIT: the music is on %s (%.0f frames off)",
        vinyl ? "VINYL mode" : "CDJ mode", on, vinyl ? "and it is the same slip all the while" : "in a new slip", right,
        vinyl ? "the track's line, as without loop and pause" : "a line that began with that PLAY", line);
  }
  const loop_pause_t brakes = pause_in_a_loop(1, 0, 1, RATE / 4, 700, 700);
  const loop_pause_t locked = pause_in_a_loop(1, 1, 1, RATE / 4, 700, 700);
  CHECK(brakes.line <= 60 && locked.line <= 60 && brakes.right && locked.right,
        "... with a START and a STOP TIME, KEYLOCK off and on, too (%.0f and %.0f frames off after EXIT)", brakes.line,
        locked.line);
  /* QUANTIZE has put the loop's start on the next beat, and all that before it */
  two_decks(1, 0);
  d.quantize = 1;
  mdj_deck_seek(&d, at_beat(10.6));
  mdj_deck_seek(&twin, at_beat(10.6));
  mdj_auto_loop(&d, 4);
  for (int i = 0; i < 2; i++) {
    mdj_play_pause(&d);
    beside(50, 0, 0);
  }
  const int ahead = d.loop_in == at_beat(11) && mdj_pos(&d) < d.loop_in;
  beside(2500, 0, 0);
  const double in_it = heard(&d);
  const int loops = d.loop_active;
  mdj_loop_exit(&d);
  beside(100, 0, 0);
  CHECK(ahead && loops && in_it >= 11 && in_it < 15 && fabs(off_the_line()) <= 60,
        "... and a loop that is still to begin begins (beat %.2f, 2.6 s later; after EXIT %.0f frames off the track)",
        in_it, fabs(off_the_line()));
}

/* ---------- late ---------- */
/* REV plays as SLIP is pressed: in a loop, or before AUTO LOOP or PAUSE begins the slip. The track sets out forwards
 * from the frame that is heard then. All let go: how far off that line is the music? In frames */
static double off_in_rev(int how, int keylock, int k) {
  two_decks(0, keylock);
  if (!how)
    mdj_auto_loop(&d, 4);
  beside(300, 0, 0);
  mdj_reverse(&d, 1);
  beside(500 + 17 * k, 0, 0);
  const double from = ((double)mdj_deck_shown_pos(&d) - FIRST) / beat_len, then = heard(&twin);
  mdj_slip_set(&d, 1);
  if (how == 1)
    mdj_auto_loop(&d, 4);
  if (how == 2)
    mdj_play_pause(&d);
  beside(400, 0, 0);
  if (how == 2)
    mdj_play_pause(&d);
  else
    mdj_loop_exit(&d);
  beside(100, 0, 0);
  mdj_reverse(&d, 0);
  beside(200, 0, 0);
  return d.slipping || d.reverse ? RATE : fabs(heard(&d) - from - (heard(&twin) - then)) * beat_len;
}

static void part_late(void) {
  double line = 0;
  int right = 0;
  for (int k = 0; k < 24; k++) {
    two_decks(0, k & 1);
    mdj_auto_loop(&d, k >> 1 & 1 ? 1 : 4);
    beside(900 + 23 * k, 0, 0);
    /* (what the ear hears: with KEYLOCK it can be in the pass before the clock's) */
    const double from = ((double)mdj_deck_shown_pos(&d) - FIRST) / beat_len, then = heard(&twin);
    mdj_slip_set(&d, 1);
    beside(1300, 0, 0);
    right += d.slipping && d.loop_active;
    mdj_loop_exit(&d);
    beside(100, 0, 0);
    line = fmax(line, fabs(heard(&d) - from - (heard(&twin) - then)) * beat_len);
  }
  CHECK(
      line <= 60 && right == 24,
      "SLIP switched on while a loop runs, at 24 places in it, KEYLOCK off and on: the track sets out from where the music is, and EXIT brings the deck onto it (%.0f frames off; %d slips of 24)",
      line, right);
  double off[3] = {0, 0, 0};
  for (int k = 0; k < 48; k++)
    off[k % 3] = fmax(off[k % 3], off_in_rev(k % 3, k / 3 & 1, k / 6));
  CHECK(
      off[0] <= 60 && off[1] <= 60 && off[2] <= 60,
      "... with REV on as SLIP is pressed, in a loop, or before AUTO LOOP or PAUSE, KEYLOCK off and on: the track sets out forwards from what is heard (%.0f, %.0f and %.0f frames off when all is let go)",
      off[0], off[1], off[2]);
}

/* ---------- mode ---------- */
/* VINYL off under a hand that has scratched a little and lies still: how far off is the deck then, and at the end, the
 * hand gone for half a second? */
static void mode_under_a_hand(int slip, int keylock, int knobs, double *then, double *end) {
  two_decks(slip, keylock);
  d.start_frames = d.brake_frames = knobs;
  beside(300, 0, 0);
  beside(150, -60, 1);
  beside(150, 60, 1);
  beside(300, 0, 1);
  mdj_vinyl_set(&d, 0);
  beside(200, 0, 1);
  *then = off_the_line();
  beside(700, 0, 1);
  beside(500, 0, 0);
  *end = off_the_line();
}

static void part_mode(void) {
  double worst = 0, then, end;
  for (int k = 0; k < 4; k++) {
    mode_under_a_hand(1, k & 1, k >> 1 ? RATE : 0, &then, &end);
    worst = fmax(worst, fmax(fabs(then), fabs(end)));
  }
  CHECK(
      worst <= 40,
      "SLIP, VINYL switched off under a hand on the platter: the deck is back on its track at the switch, the hand still there, and stays on it (KEYLOCK, START and STOP TIME off and on; %.0f frames off)",
      worst);
  mode_under_a_hand(0, 0, 0, &then, &end);
  CHECK(then < -0.5 * RATE && fabs(then - end) <= 2,
        "... with SLIP off it plays on from where the hand held it (%.0f frames behind, and so at the end)", then);
  /* VINYL switched on under a hand: it holds the frame that is heard, and in SLIP the track runs on from there */
  double jumps = 0, beside_it = 0;
  for (int k = 0; k < 4; k++) {
    two_decks(k >> 1, k & 1);
    d.vinyl = 0;
    beside(300, 0, 0);
    beside(200, 0, 1);
    const double at = heard(&d);
    mdj_vinyl_set(&d, 1);
    beside(300, 0, 1);
    jumps = fmax(jumps, fabs(heard(&d) - at) * beat_len);
    mdj_vinyl_set(&d, 0);
    beside(300, 0, 1);
    if (k >> 1)
      beside_it = fmax(beside_it, fabs(off_the_line()));
  }
  CHECK(
      jumps <= 400 && beside_it <= 40,
      "VINYL switched on under a hand, KEYLOCK off and on: the hand holds the track where it is heard (%.0f frames on, by the next read of the jog), and off again in SLIP the deck is on its track (%.0f frames off)",
      jumps, beside_it);
  /* in a slip pause */
  double off[2];
  for (int brake = 0; brake < 2; brake++) {
    two_decks(1, 0);
    d.brake_frames = brake * RATE / 2;
    periods(&d, 50);
    mdj_play_pause(&d);
    periods(&d, brake ? 20 : 100);
    mdj_vinyl_set(&d, 0);
    const double stands = heard(&d);
    const int over = !d.slipping && !d.slip_paused && !d.clk.playing && d.stut;
    periods(&d, 100);
    mdj_play_pause(&d);
    periods(&d, 100);
    off[brake] = over ? (heard(&d) - stands - beats_in(100)) * beat_len : INFINITY;
  }
  CHECK(
      fabs(off[0]) <= MDJ_STUT_PLAYZ + 1 && fabs(off[1]) <= MDJ_STUT_PLAYZ + 1,
      "VINYL switched off in a slip pause, and in its brake: the slip is over, the deck is paused, and PLAY goes on from where it stood (%.0f and %.0f frames off; %d are silent as the stutter ends)",
      off[0], off[1], MDJ_STUT_PLAYZ);
}

/* ---------- scratch ---------- */
/* SLIP, hot cue A held for 0.4 s, and a hand scratches it */
static void scratched_cue(int keylock, int start) {
  two_decks(1, keylock);
  d.start_frames = start;
  beside(300, 0, 0);
  mdj_hot_press(&d, 0, 0);
  beside(400, 0, 0);
  beside(200, -100, 1);
  beside(200, 110, 1);
}

static void part_scratch(void) {
  double cue = 0, line = 0, under = 0;
  for (int k = 0; k < 4; k++) {
    /* the hand first, out of a movement, or (START TIME a second) after it has lain still: the cue spins up then */
    const int still = k >> 1;
    scratched_cue(k & 1, still ? RATE : 0);
    beside(still ? 300 : 0, 0, 1);
    const double left = heard(&d);
    beside(1000, 0, 0);
    const double went = (heard(&d) - left) * beat_len, spun = still ? RATE / 2 : RATE;
    cue = fmax(cue, fabs(went - spun));
    mdj_hot_release(&d, 0);
    beside(200, 0, 0);
    line = fmax(line, fabs(off_the_line()));
    /* the button first: the hand has the track, where it is by then */
    scratched_cue(k & 1, 0);
    mdj_hot_release(&d, 0);
    const double at = heard(&twin);
    beside(500, 0, 1);
    under = fmax(under, fabs(heard(&d) - at) * beat_len);
    beside(500, 0, 0);
    line = fmax(line, fabs(off_the_line()));
  }
  CHECK(
      cue <= 700 && line <= 40,
      "SLIP, a hot cue held and scratched, the hand goes first: the cue goes on from where the hand has left it (%.0f frames off after a second; START TIME, KEYLOCK off and on), and with the button the track is back (%.0f frames off)",
      cue, line);
  CHECK(under <= 300,
        "... the button goes first: the hand has the track under it, where that is by then (%.0f frames off)", under);
}

/* ---------- stand ---------- */
enum { PAUSED, ON_CUE, LOADED, STANDS };

/* a deck that stands, in one of three ways, and hot cue A held for so long: how far off is the cue then? And how far is
 * the music, half a second after the button was let go, from where it would be had PLAY been pressed with the button?
 */
static void cue_from_a_stand(int stands, int vinyl, int keylock, double seconds, double *cue, double *after) {
  deck(&d, 120, 10.2);
  mdj_vinyl_set(&d, vinyl);
  mdj_master_tempo(&d, keylock);
  mdj_slip_set(&d, 1);
  if (stands == LOADED) {
    d.clk.playing = 0;
    d.cue = at_beat(10.2);
    mdj_stands_on_cue(&d);
  } else {
    periods(&d, 60);
    d.cue = at_beat(12);
    if (stands == PAUSED)
      mdj_play_pause(&d);
    else
      mdj_cue_press(&d);
    periods(&d, 60);
  }
  const double from = heard(&d);
  mdj_hot_press(&d, 0, 0);
  periods(&d, in_periods(seconds));
  *cue = fabs(heard(&d) - 40 - beats_in(in_periods(seconds))) * beat_len;
  mdj_hot_release(&d, 0);
  periods(&d, in_periods(0.5));
  *after = d.clk.playing ? (heard(&d) - from - beats_in(in_periods(seconds) + in_periods(0.5))) * beat_len : INFINITY;
}

static void part_stand(void) {
  static const char *const FROM[STANDS] = {"paused", "on its CUE point after CUE", "as a load leaves it"};
  double cue, after;
  for (int stands = 0; stands < STANDS; stands++) {
    double sounds = 0, off = 0;
    for (int how = 0; how < 12; how++) {
      const int vinyl = how & 1;
      /* (VINYL's pause is a slip pause: below) */
      if (stands == PAUSED && vinyl)
        continue;
      cue_from_a_stand(stands, vinyl, how >> 1 & 1, 0.1 + 0.6 * (how >> 2), &cue, &after);
      sounds = fmax(sounds, cue);
      off = fmax(off, fabs(after));
    }
    CHECK(
        sounds <= 40 && off <= 40,
        "SLIP, a hot cue on a deck that stands %s, held 0.1 to 1.3 s%s, KEYLOCK off and on: it sounds for as long (%.0f frames off), and then the music goes on from where the deck stood, as if PLAY had been pressed with the button (%.0f frames off)",
        FROM[stands], stands == PAUSED ? " in CDJ mode" : " in both modes", sounds, off);
  }
  /* a slip pause: the line is a twin's */
  double worst = 0;
  for (int k = 0; k < 4; k++) {
    two_decks(1, k & 1);
    d.brake_frames = k >> 1 ? RATE / 2 : 0;
    beside(300, 0, 0);
    mdj_play_pause(&d);
    beside(400, 0, 0);
    mdj_hot_press(&d, 0, 0);
    beside(600, 0, 0);
    mdj_hot_release(&d, 0);
    beside(500, 0, 0);
    worst = fmax(worst, d.clk.playing ? fabs(off_the_line()) : INFINITY);
  }
  CHECK(
      worst <= 40,
      "... in a slip pause, and while its STOP TIME brakes: after the button the music plays on, where it would have been (%.0f frames off)",
      worst);
  /* a hot cue just before the track's end, held in SLIP, and PAUSE: the brake comes to that end */
  two_decks(1, 0);
  d.brake_frames = RATE;
  d.hot[0] = FRAMES - RATE * 3 / 10;
  beside(300, 0, 0);
  mdj_hot_press(&d, 0, 0);
  beside(100, 0, 0);
  mdj_play_pause(&d);
  beside(700, 0, 0);
  periods(&twin, 1);
  periods(&d, 1);
  int silent = 1;
  for (int i = 0; i < PER * 2; i++)
    silent &= !out[i];
  const int paused = d.slip_paused && d.slipping && !d.clk.playing;
  mdj_play_pause(&d);
  beside(300, 0, 0);
  CHECK(
      silent && paused && fabs(off_the_line()) <= 40,
      "... SLIP PAUSE's brake comes to the track's end: silent, and PLAY goes on where the track is (%.0f frames off)",
      off_the_line());
  /* SLIP off */
  deck(&d, 120, 10.2);
  d.clk.playing = 0;
  mdj_hot_press(&d, 0, 0);
  periods(&d, 20);
  mdj_hot_release(&d, 0);
  periods(&d, 80);
  CHECK(fabs(heard(&d) - 40 - beats_in(100)) * beat_len <= 1, "... with SLIP off it plays on from the cue");
  /* BEAT SYNC times the start: the cue waits for its beat, and the track behind it sets out in the same place of its
   * own beat. Let go in the wait, the track waits */
  double apart[2];
  for (int up = 0; up < 2; up++) {
    deck(&d, 120, 10.2);
    d.clk.playing = 0;
    d.cue = at_beat(10.2);
    mdj_stands_on_cue(&d);
    mdj_slip_set(&d, 1);
    mdj_hot_press(&d, 0, 0);
    mdj_quiet_wait(&d, 5000);
    periods(&d, 10);
    const int waits = mdj_deck_waits(&d) && d.slipping && d.slip_pad == 1;
    if (up)
      mdj_hot_release(&d, 0);
    periods(&d, 40);
    /* (the cue is on a beat, and so the track goes from beat 10.2 to beat 10) */
    const double track_at = ((d.slipping ? d.slip_pos : d.clk.pos) / 4294967296.0 - FIRST) / beat_len;
    const double from = up ? 10.2 : 10, went = (50 * PER - 5000) / (double)beat_len;
    apart[up] = waits && d.clk.playing ? (track_at - from - went) * beat_len : INFINITY;
  }
  CHECK(
      fabs(apart[0]) <= 2 && fabs(apart[1]) <= 2,
      "... and waits for the master's beat: the track behind the cue sets out with it, in the same place of its beat (%.1f frames off); let go in the wait the track waits, where the deck stood (%.1f)",
      apart[0], apart[1]);
}

/* ---------- held ---------- */
/* a try: at so many BPM, by the fader so much faster, a cue pressed and held; then the button let go. Through the
 * window: from which beat, and the cue on which */
typedef struct {
  uint32_t bpm;
  int32_t pitch;
  int keylock, quantize, loop;
  double from, cue;
} held_t;

typedef struct {
  double beats;      /* so many of the cue's played until the deck was back, by the output's frames */
  double line;       /* and so far off its track it was then, in frames, and after the button */
  int loops, silent; /* a loop ran in it; the longest silence, in frames */
} let_go_t;

static let_go_t held(const held_t *h) {
  let_go_t is = {0, 0, 0, 0};
  mdj_deck_t *const both[2] = {&d, &twin};
  for (int i = 0; i < 2; i++) {
    deck(both[i], h->bpm, h->from ? h->from : 10.2);
    both[i]->clk.pitch_q16 = h->pitch;
    mdj_clock_update_rate(&both[i]->clk);
    mdj_master_tempo(both[i], h->keylock);
    both[i]->quantize = h->quantize;
    if (h->from && both[i] == &d) {
      d.hot[0] = at_beat(h->cue);
      through_the_window(&d);
    }
    periods(both[i], 60);
  }
  if (h->loop)
    d.hot_out[0] = at_beat(41);
  mdj_slip_set(&d, 1);
  mdj_hot_press(&d, 0, 0);
  int since = 0, zeros = 0, begun = !h->quantize;
  uint32_t on = 0;
  while (since < 6 * (int)beat_len && !(begun && !d.slipping)) {
    periods(&d, 1);
    periods(&twin, 1);
    if (d.slipping || !begun)
      is.loops |= d.loop_active;
    for (int i = 0; i < PER; i++) {
      zeros = out[i * 2] || out[i * 2 + 1] ? 0 : zeros + 1;
      is.silent = zeros > is.silent ? zeros : is.silent;
    }
    /* (with QUANTIZE it waited for its beat: counted from there. After a press just past the beat it begins that much
     * further on) */
    since += PER;
    if (!begun && d.slipping) {
      begun = 1;
      on = d.jump.on;
      since = PER - (int)d.jump.at;
    }
  }
  since -= PER - (int)d.jump.at;
  is.beats = ((double)since * h->pitch / 65536 + on) / beat_len;
  periods(&d, 20);
  periods(&twin, 20);
  is.line = fabs(off_the_line());
  mdj_hot_release(&d, 0);
  periods(&d, 100);
  periods(&twin, 100);
  is.line = fmax(is.line, fabs(off_the_line()));
  return is;
}

static void part_held(void) {
  static const struct {
    uint32_t bpm;
    int beats;
  } CDJ[] = {{50, 1}, {60, 2}, {75, 2}, {89, 2}, {90, 3}, {100, 3}, {119, 3}, {120, 4}, {140, 4}, {175, 4}};

  double worst = 0, line = 0, loop = 0;
  int silent = 0, loops = 0;
  for (size_t i = 0; i < sizeof CDJ / sizeof CDJ[0]; i++)
    for (int how = 0; how < 24; how++) {
      const held_t h = {CDJ[i].bpm,
                        how % 3 == 0   ? 65536
                        : how % 3 == 1 ? 70778
                                       : 60293,
                        how / 3 & 1, how / 6 & 1, how / 12};
      const let_go_t is = held(&h);
      double *const off = h.loop ? &loop : &worst;
      *off = fmax(*off, fabs(is.beats - CDJ[i].beats) * beat_len);
      line = fmax(line, is.line);
      silent = is.silent > silent ? is.silent : silent;
      loops |= is.loops;
    }
  CHECK(
      worst <= 60 && line <= 60,
      "SLIP, a hot cue held: the deck is back on its track by itself after 1 beat of it at 50 BPM, 2 at 60 to 89, 3 at 90 to 119, 4 from 120 on, with the fader at -8, 0 and +8 %%, KEYLOCK and QUANTIZE off and on (%.0f frames off at most); the button does nothing then (%.0f frames off the track)",
      worst, line);
  CHECK(loop <= 60 && !loops, "... a hot loop of a beat too, and it does not loop meanwhile (%.0f frames off at most)",
        loop);
  CHECK(silent < 100, "... and nothing is silent on the way (%d frames in a row at most)", silent);
  /* let go early; pressed once more */
  two_decks(1, 0);
  beside(300, 0, 0);
  mdj_hot_press(&d, 0, 0);
  beside(700, 0, 0);
  mdj_hot_release(&d, 0);
  beside(100, 0, 0);
  const double early = off_the_line();
  mdj_hot_press(&d, 0, 0);
  beside(1900, 0, 0);
  const int still = d.slipping;
  beside(200, 0, 0);
  CHECK(fabs(early) <= 1 && still && !d.slipping && fabs(off_the_line()) <= 1,
        "... let go early, the track is back at once (%.0f frames off); and pressed again it has its four beats again",
        early);
  /* the finger is still on it, and something else holds a slip, a loop or a hand: the button has no part in that */
  mdj_auto_loop(&d, 1);
  beside(300, 0, 0);
  mdj_hot_release(&d, 0);
  beside(100, 0, 0);
  const int its_loop = d.slipping && d.loop_active;
  mdj_loop_exit(&d);
  beside(100, 0, 0);
  const double after_loop = fabs(off_the_line());
  mdj_hot_press(&d, 0, 0);
  beside(2100, 0, 0);
  beside(200, 0, 1);
  const double under = heard(&d);
  mdj_hot_release(&d, 0);
  beside(200, 0, 1);
  CHECK(
      its_loop && after_loop <= 1 && fabs(heard(&d) - under) * beat_len <= 1,
      "... then a loop is set, or a hand comes, and the button is let go: the loop runs on, and the hand holds the track where it was (%.0f frames off)",
      fabs(heard(&d) - under) * beat_len);
  beside(100, 0, 0);
  /* a damaged grid, whose beats last for hours: the cue plays on for as long as it is held */
  deck(&d, 120, 10.2);
  for (uint32_t i = 0; i < d.grid.n; i++)
    beats[i].bpm100 = 1;
  d.rate = 192000;
  d.hot[0] = MDJ_POS_MAX - 1000;
  mdj_slip_set(&d, 1);
  mdj_hot_go(&d, 0, at_beat(40), MDJ_PAD_HELD);
  periods(&d, 500);
  CHECK(d.slipping && d.slip_pad && fabs(heard(&d) - 40 - beats_in(500)) * beat_len <= 1,
        "... on a damaged grid, whose beats last for hours, it plays on while it is held");
  /* scratched, the hand gone first: at its usual place */
  scratched_cue(0, 0);
  double last = 0;
  for (int i = 0; i < 700 && d.slipping; i++) {
    last = heard(&d);
    beside(6, 0, 0);
  }
  CHECK(fabs(last - 44) < 0.02 && fabs(off_the_line()) <= 1,
        "... scratched, and the hand gone: it ends where it always does (beat %.2f of the track, 4 on from the cue)",
        last);
}

/* ---------- far ---------- */
static void part_far(void) {
  double worst = 0, line = 0;
  int silent = 0, missed = 0;
  for (int how = 0; how < 12; how++) {
    const int back = how & 1;
    const held_t h = {120,
                      how / 4 == 0 ? 65536 : how / 4 == 1 ? 70778 : 60293,
                      how >> 1 & 1,
                      0,
                      0,
                      back ? 150.2 : 10.2,
                      back ? 10 : 120};
    const let_go_t is = held(&h);
    worst = fmax(worst, fabs(is.beats - 4) * beat_len);
    line = fmax(line, is.line);
    silent = is.silent > silent ? is.silent : silent;
    missed += (int)window.underruns;
  }
  CHECK(
      worst <= 60 && line <= 60 && silent < 100 && !missed,
      "SLIP, a hot cue held that lies 55 s ahead or 70 s back, further than the window goes: the deck is back on its track after four beats too, KEYLOCK off and on (%.0f frames off at most, %.0f off the track), and its sound is there (%d frames in a row are silent at most)",
      worst, line, silent);
  /* the platter pushed meanwhile, from 0.6 to 1.4 s: the cue is through sooner or later, and the track with it */
  double beats_long[2] = {0, 0};
  missed = 0;
  for_both = 1;
  for (int k = 0; k < 8; k++) {
    two_decks(1, 0);
    d.hot[0] = at_beat(120);
    through_the_window(&d);
    beside(300 + 40 * k, 0, 0);
    mdj_hot_press(&d, 0, 0);
    int ms = 0;
    while (d.slipping && ms < 4000) {
      beside(20, ms < 600 || ms >= 1400 ? 0 : k & 1 ? -900 : 900, 0);
      ms += 20;
    }
    beats_long[k & 1] = fmax(beats_long[k & 1], ms / 500.0);
    beside(300, 0, 0);
    missed += (int)window.underruns;
    line = fmax(line, fabs(off_the_line()));
  }
  for_both = 0;
  CHECK(
      beats_long[0] < 3.5 && beats_long[1] > 4.5 && beats_long[1] < 4.9 && !missed && line <= 60,
      "... and with the platter pushed forwards or back meanwhile, by which it is over after %.2f or %.2f beats: %d times no sound, %.0f frames off the track, which was pushed as well",
      beats_long[0], beats_long[1], missed, line);
  /* BEAT SYNC puts the deck on the beat meanwhile, as SYNC is pressed: the cue stays, and the track, 0.4 beat beside
   * it, goes to a beat of its own. So the place of the way back is another then */
  missed = 0;
  line = 0;
  for (int k = 0; k < 8; k++) {
    two_decks(1, 0);
    d.hot[0] = at_beat(120);
    mdj_deck_seek(&d, at_beat(10 + (k & 1 ? 0.4 : 0.6) - 0.6));
    through_the_window(&d);
    periods(&d, in_periods(0.3));
    mdj_hot_press(&d, 0, 0);
    periods(&d, in_periods(0.9 + 0.05 * k));
    const double was = heard(&d);
    mdj_deck_skip(&d, mdj_pos(&d), 0);
    periods(&d, in_periods(1.6));
    missed += (int)window.underruns + d.slipping + (fabs(heard(&d) - was) < 20);
  }
  CHECK(!missed, "... and when BEAT SYNC moves the track behind it by 0.4 beat: its sound is there too (%d of 8 wrong)",
        missed);
}

/* ---------- push ---------- */
/* SLIP on, a loop or a held cue, and in it for a second the rim pushed or held back, PITCH BEND, or the fader moved.
 * Then out of it: how far is the music from a deck without SLIP that had the same done to it? In frames. *by: so far
 * has that brought it from where it would have been */
enum { PUSHED, HELD_BACK, BENT_UP, BENT_DOWN, FADER };

static double off_after_a(int push, int cue, int vinyl, int keylock, double *by) {
  two_decks(0, keylock);
  mdj_slip_set(&d, 1);
  d.vinyl = twin.vinyl = vinyl;
  const double from = heard(&twin);
  if (cue)
    mdj_hot_press(&d, 0, 0);
  else
    mdj_auto_loop(&d, 4);
  beside(400, 0, 0);
  for_both = 1;
  if (push == BENT_UP || push == BENT_DOWN)
    d.bend_q16 = twin.bend_q16 = push == BENT_UP ? MDJ_BEND_Q16 : -MDJ_BEND_Q16;
  if (push == FADER) {
    d.clk.pitch_q16 = twin.clk.pitch_q16 = 70778;
    mdj_clock_update_rate(&d.clk);
    mdj_clock_update_rate(&twin.clk);
  }
  beside(1000, push == PUSHED ? 500 : push == HELD_BACK ? -500 : 0, 0);
  for_both = 0;
  /* (PITCH BEND is held on until after EXIT, or the pad) */
  if (push != BENT_UP)
    d.bend_q16 = twin.bend_q16 = 0;
  beside(200, 0, 0);
  const int slips = d.slipping;
  if (cue)
    mdj_hot_release(&d, 0);
  else
    mdj_loop_exit(&d);
  beside(200, 0, 0);
  *by = (heard(&twin) - from) * beat_len / RATE - 1.8;
  return slips && !d.slipping ? fabs(off_the_line()) : RATE;
}

static void part_push(void) {
  static const char *const WHAT[5] = {"the rim pushed", "the rim held back", "PITCH BEND +", "PITCH BEND -",
                                      "the fader moved"};
  static const double LEAST[5] = {0.1, 0.1, 0.03, 0.03, 0.08};
  for (int push = 0; push < 5; push++) {
    double off = 0, least = INFINITY, by;
    for (int k = 0; k < 8; k++) {
      off = fmax(off, off_after_a(push, k & 1, k >> 1 & 1, k >> 2, &by));
      least = fmin(least, fabs(by));
    }
    CHECK(
        off <= 15 && least > LEAST[push],
        "SLIP, %s for a second in a loop or a held cue, both jog modes, KEYLOCK off and on: the track behind it takes that along, %.0f ms, and the music is on it afterwards (%.0f frames off)",
        WHAT[push], least * 1000, off);
  }
}

/* ---------- turn ---------- */
/* the mark on which a deck turns that is at `place` and goes that way: the next one, or the last where the key came a
 * little late by what the DJ hears, the queue and the panel's time later (and 5 ms more), and that one is nearer */
static double turns_at(double place, double part, int way) {
  const double late = (d.lead + (MDJ_PANEL_MS + MDJ_LATE_PART_MS) * RATE / 1000.0) * d.clk.pitch_q16 / 65536 / beat_len;
  const double x = way * place / part, last = floor(x) * part, next = ceil(x) * part, past = way * place - last;
  return way * (past <= late && past <= next - way * place ? last : next);
}

/* REV's key now, and so many periods more: how far off is the music from where it would be had it turned right on that
 * mark, in frames? */
static double off_its_mark(double part, int on, int n) {
  const int way = on ? 1 : -1;
  const double place = heard(&d), mark = turns_at(place, part, way), went = beats_in(n) * d.clk.pitch_q16 / 65536;
  mdj_reverse(&d, on);
  periods(&d, n);
  return d.reverse == on ? fabs(heard(&d) - (2 * mark - place - way * went)) * beat_len : INFINITY;
}

/* on every mark of QUANTIZE BEAT VALUE, there and back */
/* SLIP and QUANTIZE on, hot cue A held for a second. Then some keys within a beat, `gap` periods between two, in one of
 * these orders. (A is let go: the way back waits; B, pressed then, waits in its place.) How far off its track is the
 * music two seconds later? */
enum { REV_ON, REV_OFF, A_UP, B_DOWN, B_UP, SEARCH_TAP };

static const int ORDER[4][5] = {{REV_ON, A_UP, REV_OFF, -1, -1},
                                {A_UP, B_DOWN, REV_ON, REV_OFF, B_UP},
                                {A_UP, REV_ON, REV_OFF, -1, -1},
                                {A_UP, B_DOWN, SEARCH_TAP, B_UP, -1}};

static double off_after(const int *keys, int gap, int ms) {
  two_decks(1, 0);
  d.quantize = 1;
  d.hot[1] = at_beat(60);
  beside(300 + ms, 0, 0);
  mdj_hot_press(&d, 0, 0);
  beside(1000, 0, 0);
  for (int k = 0; k < 5 && keys[k] >= 0; k++) {
    switch (keys[k]) {
    case REV_ON:
    case REV_OFF:
      mdj_reverse(&d, keys[k] == REV_ON);
      break;
    case A_UP:
    case B_UP:
      mdj_hot_release(&d, keys[k] == B_UP);
      break;
    case B_DOWN:
      mdj_hot_press(&d, 1, 0);
      break;
    default:
      mdj_search(&d, 1);
      mdj_search(&d, 0);
    }
    beside(gap * 6, 0, 0);
  }
  beside(2000, 0, 0);
  return d.slipping || d.reverse || !d.clk.playing ? RATE * 99 : fabs(off_the_line());
}

static void part_turn(void) {
  static const char *const VALUE[4] = {"a beat", "a half", "a quarter", "an eighth"};
  static const int32_t PITCH[3] = {65536, 70778, 60293};
  for (int value = 0; value < 4; value++) {
    double there = 0, back = 0;
    const double part = 1.0 / (1 << value);
    for (int k = 0; k < 48; k++) {
      const int loop = k % 4 == 3;
      deck(&d, k & 1 ? 120 : 90, 20 + part * (k + 0.5) / 48);
      d.clk.pitch_q16 = PITCH[k / 4 % 3];
      mdj_clock_update_rate(&d.clk);
      d.quantize = 1;
      d.quantize_beat = value;
      mdj_master_tempo(&d, k >> 1 & 1);
      if (loop)
        mdj_loop_set(&d, at_beat(16), at_beat(24));
      d.loop_active = loop;
      periods(&d, 40);
      there = fmax(there, off_its_mark(part, 1, 110 + k));
      back = fmax(back, off_its_mark(part, 0, 110 + k));
    }
    CHECK(
        there <= 60 && back <= 60,
        "REV, QUANTIZE on %s: the deck turns round on the next one, or on one that is just past, and as the key says forwards so again (48 presses, in a loop too, the fader at -8, 0 and +8 %%, KEYLOCK off and on: %.0f and %.0f frames off)",
        VALUE[value], there, back);
  }
  /* taken back before the turn; and other keys in the wait */
  double off[4];
  for (int k = 0; k < 4; k++) {
    two_decks(0, k & 1);
    d.quantize = 1;
    periods(&d, 30);
    periods(&twin, 30);
    mdj_reverse(&d, 1);
    periods(&d, 10);
    periods(&twin, 10);
    const int waits = !d.reverse && d.rev_asked;
    if (k < 2)
      mdj_reverse(&d, 0);
    else
      mdj_play_pause(&d);
    periods(&d, 100);
    periods(&twin, k < 2 ? 100 : 0);
    off[k] = waits && d.reverse == (k >= 2) && d.clk.playing == (k < 2) ? fabs(off_the_line()) : INFINITY;
  }
  CHECK(off[0] <= 1 && off[1] <= 40,
        "... pressed once more before that, it does not turn, KEYLOCK off and on (%.0f and %.0f frames off)", off[0],
        off[1]);
  CHECK(off[2] <= 1 && off[3] <= 0.1 * RATE,
        "... PAUSE before that: the deck is paused where it was, and REV is on for PLAY (%.0f and %.0f frames off)",
        off[2], off[3]);
  deck(&d, 120, 10.2);
  d.quantize = 1;
  periods(&d, 10);
  mdj_reverse(&d, 1);
  mdj_hot_press(&d, 0, 0);
  const double to_beat = ceil(heard(&d)) - heard(&d);
  periods(&d, 100);
  const double from_cue = fabs(heard(&d) - (40 - (beats_in(100) - to_beat))) * beat_len;
  CHECK(d.reverse && from_cue <= 2,
        "... a hot cue before that: it comes on its beat, and plays backwards from there (%.0f frames off)", from_cue);
  /* at once: from a pause, under QUANTIZE off, on a track without a beat grid */
  double at_once = 0;
  for (int k = 0; k < 3; k++) {
    deck(&d, 120, 10.2);
    d.quantize = k != 1;
    if (k == 2)
      d.grid.n = 0;
    d.clk.playing = k != 0;
    if (k)
      periods(&d, 60);
    const double place = heard(&d);
    mdj_reverse(&d, 1);
    if (!k)
      mdj_play_pause(&d);
    periods(&d, 60);
    at_once = fmax(at_once, fabs(heard(&d) - (place - beats_in(60))) * beat_len);
  }
  CHECK(at_once <= 2, "... at once from a pause, with QUANTIZE off, and without a beat grid (%.0f frames off)",
        at_once);
  /* in SLIP the track runs on, and comes back on a mark of the music that is heard */
  double line = 0, when = 0;
  for (int k = 0; k < 8; k++) {
    two_decks(1, k & 1);
    d.quantize = twin.quantize = 1;
    periods(&d, 50 + 13 * k);
    periods(&twin, 50 + 13 * k);
    mdj_reverse(&d, 1);
    periods(&d, 160);
    periods(&twin, 160);
    mdj_reverse(&d, 0);
    double last = 0;
    int n = 0;
    for (; n < 200 && d.slipping; n++) {
      last = heard(&d);
      periods(&d, 1);
      periods(&twin, 1);
    }
    when = fmax(when, fabs(last - rint(last)));
    line = fmax(line, d.reverse ? INFINITY : fabs(off_the_line()));
  }
  CHECK(
      line <= 40 && when <= 0.02,
      "... in SLIP REV off brings the track back on the next beat of the music that is heard (%.3f of a beat beside it), where it would have been (%.0f frames off)",
      when, line);
  /* a hot cue let go in SLIP, and REV before the beat on which the track comes back: that is back at once, and the deck
   * turns round on the beat. And so REV off, the button let go just before it */
  double after[2] = {0, 0};
  for (int k = 0; k < 4; k++) {
    const int off_again = k >> 1;
    two_decks(1, k & 1);
    d.quantize = twin.quantize = 1;
    periods(&d, 60);
    periods(&twin, 60);
    if (off_again) {
      mdj_reverse(&d, 1);
      periods(&d, 100);
      periods(&twin, 100);
    }
    mdj_hot_press(&d, 0, 0);
    periods(&d, 150);
    periods(&twin, 150);
    mdj_hot_release(&d, 0);
    const int waits = d.slipping && d.jump.what == MDJ_JUMP_SLIP;
    mdj_reverse(&d, !off_again);
    const double at_once = fabs(off_the_line()) * waits, mark = ceil(heard(&twin));
    for (int n = 0; n < 250; n++) {
      periods(&d, 1);
      periods(&twin, 1);
    }
    const double goes = off_again ? off_the_line() : (heard(&d) - (2 * mark - heard(&twin))) * beat_len;
    after[off_again] = fmax(after[off_again], waits && d.reverse == !off_again ? fmax(at_once, fabs(goes)) : INFINITY);
  }
  CHECK(
      after[0] <= 40 && after[1] <= 40,
      "... SLIP, a hot cue let go, and REV before the track's beat has come: the track is back at once, and the deck turns on the beat (%.0f frames off); REV off then: on its track (%.0f)",
      after[0], after[1]);
  /* REV off in a loop in SLIP, and EXIT before the turn: the track comes back at once, backwards, and on the beat it is
   * there forwards */
  double left = 0;
  for (int k = 0; k < 4; k++) {
    two_decks(1, k & 1);
    d.quantize = twin.quantize = 1;
    periods(&d, 60);
    periods(&twin, 60);
    mdj_auto_loop_key(&d, 4);
    mdj_reverse(&d, 1);
    periods(&d, 250 + 9 * k);
    periods(&twin, 250 + 9 * k);
    mdj_reverse(&d, 0);
    const int waits = d.reverse && d.jump.what == MDJ_JUMP_TURN;
    mdj_loop_exit(&d);
    periods(&d, 200);
    periods(&twin, 200);
    left = fmax(left, waits && !d.reverse && !d.slipping ? fabs(off_the_line()) : INFINITY);
  }
  CHECK(left <= 40,
        "... REV off in a loop in SLIP, and EXIT before the turn: the deck is on its track (%.0f frames off)", left);
  /* held at the track's start, half a beat from the next mark, and REV switched off there: that comes though the music
   * stands */
  int plays = 0;
  for (int k = 0; k < 4; k++) {
    deck(&d, 120, 1);
    for (uint32_t i = 0; i < d.grid.n; i++)
      beats[i].frame += beat_len / 2;
    d.quantize = 1;
    mdj_master_tempo(&d, k & 1);
    mdj_slip_set(&d, k >> 1);
    mdj_reverse(&d, 1);
    periods(&d, 200);
    const uint32_t stood = mdj_pos(&d);
    mdj_reverse(&d, 0);
    periods(&d, 10);
    const int waits = d.reverse && mdj_pos(&d) == 1;
    periods(&d, 90);
    plays += stood == 1 && waits && !d.reverse && heard(&d) > 0.05;
  }
  CHECK(plays == 4, "... held at the track's start, REV switched off: it plays again within a beat (%d of 4)", plays);
  /* and none of the keys that end a wait leaves the music at the cue */
  double at_cue[4] = {0, 0, 0, 0};
  for (int k = 0; k < 128; k++)
    at_cue[k & 3] = fmax(at_cue[k & 3], off_after(ORDER[k & 3], k >> 2 & 3, 60 * (k >> 4)));
  CHECK(
      at_cue[0] <= 60 && at_cue[1] <= 60 && at_cue[2] <= 60 && at_cue[3] <= 60,
      "SLIP, a hot cue held and let go, and within a beat, before that or after, REV on and off, another hot cue in between or not, or that and SEARCH: the music is back on its track (%.0f, %.0f, %.0f and %.0f frames off)",
      at_cue[0], at_cue[1], at_cue[2], at_cue[3]);
  /* nor does SEARCH leave it backwards while REV's own way back waits */
  double backwards = 0;
  for (int k = 0; k < 8; k++) {
    two_decks(1, k & 1);
    d.quantize = 1;
    beside(300, 0, 0);
    mdj_reverse(&d, 1);
    beside(1200 + 60 * k, 0, 0);
    mdj_reverse(&d, 0);
    beside(10, 0, 0);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    beside(2000, 0, 0);
    backwards = fmax(backwards, d.slipping || d.reverse ? RATE * 99 : fabs(off_the_line()));
  }
  CHECK(backwards <= 60, "... and REV off, and SEARCH before its turn: too (%.0f frames off)", backwards);
}

/* ---------- rev ---------- */
/* both decks render a period, and the deck may turn round in it. 1: it has, and *line is where its track was then, in
 * beats, by the twin that only plays */
static int turned_in(double *line) {
  const int was = d.reverse;
  const double at = heard(&twin);
  periods(&d, 1);
  periods(&twin, 1);
  const uint32_t in = d.jump.at == MDJ_NO_JUMP ? 0 : d.jump.at;
  *line = at + (double)in * d.clk.pitch_q16 / 65536 * (1 + twin.bend_q16 / 65536.0) / beat_len;
  return d.reverse != was;
}

/* REV in SLIP, and nobody switches it off: for how many beats of the track is the deck backwards? With QUANTIZE from
 * the mark on that the key was meant for. And how far off its track is it afterwards, in frames? */
static double rev_lasts(const held_t *h, double *off) {
  mdj_deck_t *const both[2] = {&d, &twin};
  for (int i = 0; i < 2; i++) {
    deck(both[i], h->bpm, 20.2);
    both[i]->clk.pitch_q16 = h->pitch;
    mdj_clock_update_rate(&both[i]->clk);
    mdj_master_tempo(both[i], h->keylock);
    both[i]->quantize = h->quantize;
    periods(both[i], 60);
  }
  mdj_slip_set(&d, 1);
  if (h->loop) {
    mdj_loop_set(&d, at_beat(20), at_beat(24));
    d.loop_active = 1;
    mdj_slip_begins(&d);
  }
  const double pressed = heard(&d);
  mdj_reverse(&d, 1);
  double from = pressed, to = INFINITY;
  for (int i = 0; i < 1000 && !d.reverse; i++)
    turned_in(&from);
  if (h->quantize)
    from = turns_at(pressed, 1, 1);
  for (int i = 0; i < 4000 && d.reverse; i++)
    turned_in(&to);
  periods(&d, 20);
  periods(&twin, 20);
  const int loops_on = d.loop_active && d.slipping;
  if (h->loop)
    mdj_loop_exit(&d);
  periods(&d, 60);
  periods(&twin, 60);
  *off = loops_on != h->loop || d.slipping || d.rev_asked ? INFINITY : fabs(off_the_line());
  return to - from;
}

/* two decks alike at 120 BPM, and the first one plays backwards in SLIP, from the time 0 on. (A beat is half a second)
 */
static void rev_in_slip(void) {
  two_decks(1, 0);
  beside(300, 0, 0);
  mdj_reverse(&d, 1);
}

/* what the deck does after so many milliseconds more: backwards 1, forwards on its track 0, else -1 */
static int then_it_goes(int ms) {
  beside(ms, 0, 0);
  if (d.reverse && d.rev_asked)
    return 1;
  return !d.reverse && !d.rev_asked && !d.slipping && d.clk.playing && fabs(off_the_line()) <= 1 ? 0 : -1;
}

static void part_rev(void) {
  static const uint32_t BPM[] = {50, 70, 90, 100, 120, 140, 175};
  double worst[2] = {0, 0}, line = 0, off;
  for (size_t i = 0; i < sizeof BPM / sizeof BPM[0]; i++)
    for (int how = 0; how < 24; how++) {
      const held_t h = {BPM[i],
                        how % 3 == 0   ? 65536
                        : how % 3 == 1 ? 70778
                                       : 60293,
                        how / 3 & 1, how / 6 & 1, how / 12};
      const double lasts = rev_lasts(&h, &off);
      worst[h.loop] = fmax(worst[h.loop], fabs(lasts - 8) * beat_len);
      line = fmax(line, off);
    }
  CHECK(
      worst[0] <= 60 && worst[1] <= 60 && line <= 60,
      "SLIP, REV: it is over by itself after eight beats of the track, at 50 to 175 BPM, the fader at -8, 0 and +8 %%, KEYLOCK and QUANTIZE off and on (%.0f frames off at most), in a loop too, which runs on forwards (%.0f); and the deck is on its track (%.0f frames off)",
      worst[0], worst[1], line);
  /* PITCH BEND held all the while: the music goes faster or slower, and the track behind it too */
  double bent = 0;
  for (int k = 0; k < 4; k++) {
    two_decks(1, k & 1);
    periods(&d, 60);
    periods(&twin, 60);
    d.bend_q16 = twin.bend_q16 = k >> 1 ? MDJ_BEND_Q16 : -MDJ_BEND_Q16;
    const double from = heard(&twin);
    double to = INFINITY;
    mdj_reverse(&d, 1);
    for (int i = 0; i < 4000 && d.reverse; i++)
      turned_in(&to);
    bent = fmax(bent, fabs(to - from - 8) * beat_len);
  }
  CHECK(bent <= 60, "... with PITCH BEND held too, by which both go faster or slower (%.0f frames off)", bent);
  /* a damaged grid, whose beats last for hours: it goes on */
  deck(&d, 120, 30.2);
  for (uint32_t i = 0; i < d.grid.n; i++)
    beats[i].bpm100 = 1;
  d.rate = 192000;
  mdj_slip_set(&d, 1);
  mdj_reverse(&d, 1);
  periods(&d, 1500);
  CHECK(d.reverse && d.slipping && fabs(heard(&d) - (30.2 - beats_in(1500))) * beat_len <= 1,
        "... on a damaged grid, whose beats last for hours, it goes on");
  /* its key after that; and before */
  rev_in_slip();
  const int first = then_it_goes(3900) == 1 && then_it_goes(200) == 0;
  mdj_reverse(&d, !d.rev_asked);
  CHECK(first && then_it_goes(3900) == 1 && then_it_goes(200) == 0,
        "... its key pressed again begins it anew, for eight beats");
  rev_in_slip();
  const int runs = then_it_goes(1000) == 1;
  mdj_reverse(&d, 0);
  CHECK(runs && then_it_goes(100) == 0, "... pressed within them: off, and the deck is on its track");
  /* off, and on again before its beat */
  double on_again = 0;
  for (int k = 0; k < 2; k++) {
    two_decks(1, k);
    d.quantize = 1;
    periods(&d, 60);
    mdj_reverse(&d, 1);
    periods(&d, 150);
    const double from = heard(&d);
    mdj_reverse(&d, 0);
    periods(&d, 5);
    const int waits = d.reverse && !d.rev_asked;
    mdj_reverse(&d, 1);
    periods(&d, 95);
    on_again =
        fmax(on_again, waits && d.reverse && d.slipping ? fabs(from - beats_in(100) - heard(&d)) * beat_len : INFINITY);
  }
  CHECK(on_again <= 2,
        "... off, and on again before its beat: it goes on as if neither had been pressed (%.0f frames off)", on_again);
  /* another key meanwhile */
  rev_in_slip();
  beside(1000, 0, 0);
  mdj_play_pause(&d);
  beside(1000, 0, 0);
  mdj_play_pause(&d);
  const double from = off_the_line();
  const int goes_on = then_it_goes(1900) == 1 && fabs(from) <= 1 && then_it_goes(200) == 0;
  rev_in_slip();
  beside(1000, 0, 0);
  mdj_play_pause(&d);
  beside(3100, 0, 0);
  const int off_in_it = !d.rev_asked && d.slip_paused;
  mdj_play_pause(&d);
  CHECK(
      goes_on && off_in_it && then_it_goes(100) == 0,
      "... a slip pause in it: PLAY goes on backwards from where the track is by then, up to the same eighth beat; and after a longer one forwards");
  rev_in_slip();
  beside(3000, 0, 0);
  mdj_search(&d, 1);
  beside(2000, 0, 0);
  const int scans = d.reverse && d.rev_asked;
  mdj_search(&d, 0);
  CHECK(scans && then_it_goes(100) == 0, "... SEARCH held over its end: it is over as SEARCH is let go");
  rev_in_slip();
  beside(3500, 0, 0);
  mdj_hot_press(&d, 0, 0);
  beside(600, 0, 0);
  const double cue = heard(&d) - 40;
  const int plays_on = !d.reverse && !d.rev_asked && d.slip_pad;
  mdj_hot_release(&d, 0);
  CHECK(
      plays_on && fabs(cue + 0.8) < 0.02 && then_it_goes(100) == 0,
      "... a hot cue held at its end: the cue plays on forwards from where it is (%.2f beats from the cue), and with the button the track is back",
      cue);
  /* the button of a hot cue let go in it, a loop left in it: on the track, and backwards from there */
  double back[2];
  for (int k = 0; k < 2; k++) {
    rev_in_slip();
    beside(1000, 0, 0);
    if (k)
      mdj_auto_loop(&d, 1);
    else
      mdj_hot_press(&d, 0, 0);
    beside(1000, 0, 0);
    if (k)
      mdj_loop_exit(&d);
    else
      mdj_hot_release(&d, 0);
    back[k] = fabs(off_the_line());
    back[k] = then_it_goes(1900) == 1 && then_it_goes(200) == 0 ? back[k] : INFINITY;
  }
  CHECK(
      back[0] <= 1 && back[1] <= 1,
      "... the button of a hot cue let go in it, and a loop left: it goes on backwards from where the track is by then, up to the same eighth beat (%.0f and %.0f frames off)",
      back[0], back[1]);
  /* a hand on it, and off again */
  double late[2] = {0, 0};
  int forwards = 0;
  for (int k = 0; k < 8; k++) {
    const int spins = k & 1, loop = k >> 1 & 1;
    two_decks(1, k >> 2);
    d.start_frames = spins * RATE;
    beside(300, 0, 0);
    mdj_reverse(&d, 1);
    if (loop)
      mdj_auto_loop(&d, 4);
    beside(1000, 0, 0);
    beside(300, 0, 1);
    beside(1200, 0, 0);
    forwards += !d.reverse && !d.rev_asked && d.loop_active == loop && d.slipping == loop;
    if (loop)
      mdj_loop_exit(&d);
    /* (a hand that has lain still leaves the deck to its spin-up, which costs half of its second) */
    late[spins] = fmax(late[spins], fabs(off_the_line() + (spins && !loop ? RATE / 2 : 0)));
  }
  CHECK(
      forwards == 8 && late[0] <= 40 && late[1] <= 700,
      "... a hand on the platter and off again ends it: forwards, on its track, or in the loop that runs (%d of 8, KEYLOCK off and on; %.0f frames off, and %.0f with START TIME, less what that costs)",
      forwards, late[0], late[1]);
  int on = 0;
  for (int k = 0; k < 2; k++) {
    deck(&d, 120, 30.2);
    d.vinyl = k;
    mdj_slip_set(&d, !k);
    memset(&jog, 0, sizeof jog);
    mdj_reverse(&d, 1);
    turns(&d, 0, 300, 0);
    turns(&d, 0, 300, 1);
    turns(&d, 0, 300, 0);
    on += d.reverse && d.rev_asked;
  }
  CHECK(on == 2, "... not with SLIP off, nor in CDJ mode, where the top is not a scratch: it goes on");
  /* from a pause; and SLIP off */
  two_decks(1, 0);
  d.clk.playing = twin.clk.playing = 0;
  mdj_reverse(&d, 1);
  beside(300, 0, 0);
  mdj_play_pause(&d);
  mdj_play_pause(&twin);
  const int starts = then_it_goes(3900) == 1;
  CHECK(starts && then_it_goes(200) == 0, "... switched on in a pause: eight beats from PLAY on");
  deck(&d, 120, 30.2);
  mdj_reverse(&d, 1);
  periods(&d, 1500);
  CHECK(d.reverse && fabs(heard(&d) - (30.2 - beats_in(1500))) * beat_len <= 1,
        "... with SLIP off it goes on until its key is pressed (%.0f beats)", beats_in(1500));
}

/* ---------- leaves ---------- */
/* START TIME a second: a hand has scratched, or only touched the platter; it turns that for so many milliseconds more,
 * at so many degrees a second, and goes. How late is the deck a while later, in frames, beside one that never felt a
 * hand? That is on its track with SLIP on; with SLIP off half a second for a spin-up counts, and 0 for none */
static double leaves(double degrees, int ms, int scratches, int slip, int phase) {
  two_decks(slip, phase & 1);
  d.start_frames = RATE;
  beside(300 + 7 * phase, 0, 0);
  if (scratches) {
    beside(200, -100, 1);
    beside(200, 110, 1);
  }
  beside(ms, degrees, 1);
  beside(20, 0, 0);
  const int spins = d.ramp_dir > 0;
  beside(1500, 0, 0);
  return slip ? -off_the_line() : spins * RATE / 2;
}

static void part_leaves(void) {
  static const struct {
    double degrees;
    int ms, scratches, forwards;
  } WAY[] = {{110, 0, 1, 1}, {2, 300, 1, 1}, {8, 300, 1, 1}, {60, 300, 1, 1}, {190, 300, 1, 1}, {230, 300, 1, 1},
             {0, 200, 1, 0}, {0, 500, 1, 0}, {0, 600, 0, 0}, {-2, 300, 1, 0}, {-4, 300, 1, 0},  {-8, 300, 1, 0}};

  double soon = 0, late[2] = {INFINITY, 0};
  for (size_t i = 0; i < sizeof WAY / sizeof WAY[0]; i++)
    for (int k = 0; k < 16; k++) {
      const double is = leaves(WAY[i].degrees, WAY[i].ms, WAY[i].scratches, k >> 3, k & 7);
      if (WAY[i].forwards)
        soon = fmax(soon, fabs(is));
      else {
        late[0] = fmin(late[0], is);
        late[1] = fmax(late[1], is);
      }
    }
  CHECK(
      soon <= 60,
      "START TIME 1 s, SLIP on and off: a hand goes while the platter turns forwards, by 2 to 230 degrees a second: the deck is at its tempo at once (%.0f frames late at most)",
      soon);
  CHECK(
      late[0] > 0.44 * RATE && late[1] < 0.55 * RATE,
      "... it lies still for 0.2 s or more, has only touched the platter, or turns it slowly backwards: the deck spins up, half a second late for good (%.2f to %.2f s)",
      late[0] / RATE, late[1] / RATE);
}

/* ---------- cue ---------- */
/* the ways in which the DJ makes a loop of two beats, with the CUE point at beat 5 before */
enum { BY_IN_AND_OUT, BY_AUTO_LOOP, BY_BEAT_LOOP, BY_CALL, BY_ITSELF, LOOPS_MADE };

static void makes_a_loop(int by, int slip, int quantize) {
  deck(&d, 120, 10.2);
  d.vinyl = 0;
  d.quantize = quantize;
  mdj_slip_set(&d, slip);
  d.cue = at_beat(5);
  d.mem_n = 1;
  d.mem_in[0] = at_beat(12);
  d.mem_out[0] = at_beat(14);
  d.mem_active[0] = by == BY_ITSELF;
  periods(&d, 30);
  if (by == BY_IN_AND_OUT) {
    mdj_loop_in(&d);
    periods(&d, 172);
    mdj_loop_out(&d);
  } else if (by == BY_AUTO_LOOP)
    mdj_auto_loop_key(&d, 2);
  else if (by == BY_BEAT_LOOP) {
    d.autoloop_i = 3;
    mdj_beat_loop(&d);
  } else if (by == BY_CALL) {
    mdj_mem_call(&d, 1);
    mdj_play_pause(&d);
  }
  periods(&d, 200);
}

/* CUE, and PLAY: 1: the deck stood at this frame, and runs in the loop then, or out of it */
static int cue_and_play(uint32_t at, int loops) {
  mdj_cue_press(&d);
  mdj_cue_release(&d);
  periods(&d, 20);
  const int stood = !d.clk.playing && mdj_pos(&d) == at && d.cue == at && d.loop_active == loops;
  mdj_play_pause(&d);
  periods(&d, 300);
  const int in = mdj_pos(&d) >= d.loop_in && mdj_pos(&d) < d.loop_out;
  return stood && d.clk.playing && d.loop_active == loops && (!loops || in);
}

static void part_cue(void) {
  static mdj_cues_t before, after;
  int made = 0, sized = 0, same = 0, asked = 0;
  for (int by = 0; by < LOOPS_MADE; by++)
    for (int how = 0; how < 4; how++, asked++) {
      makes_a_loop(by, how & 1, how >> 1);
      const uint32_t gen = d.cue_gen, start = d.loop_in;
      made += mdj_deck_loops(&d) && cue_and_play(start, 1);
      for (int k = 0; k < 2; k++)
        mdj_loop_halve(&d);
      const int half = cue_and_play(start, 1);
      for (int k = 0; k < 4; k++)
        mdj_loop_double(&d);
      sized += half && cue_and_play(start, 1);
      /* what a stick would get */
      mdj_deck_export_cues(&d, 0, &after);
      d.cue = at_beat(5);
      mdj_deck_export_cues(&d, 0, &before);
      same += d.cue_gen == gen && !memcmp(&before, &after, sizeof before);
    }
  CHECK(
      made == asked && sized == asked,
      "a loop by LOOP IN and OUT, AUTO LOOP, BEAT LOOP, CALL, and an active one, SLIP and QUANTIZE off and on: CUE stands on its start, and PLAY runs in the loop (%d of %d); halved and doubled too (%d)",
      made, asked, sized);
  CHECK(same == asked, "... and nothing is to be written to the stick for it (%d of %d)", same, asked);
  /* LOOP IN alone; a BEAT JUMP takes the loop along */
  deck(&d, 120, 10.2);
  periods(&d, 40);
  mdj_loop_in(&d);
  const uint32_t in = mdj_pos(&d);
  periods(&d, 40);
  const int alone = cue_and_play(in, 0);
  makes_a_loop(BY_AUTO_LOOP, 0, 1);
  const uint32_t start = d.loop_in;
  mdj_beat_jump(&d, 4);
  periods(&d, 200);
  CHECK(alone && cue_and_play(start + 4 * beat_len, 1),
        "LOOP IN alone sets the CUE point; and BEAT JUMP, which moves a loop, moves it along");
  /* a hot loop, and RELOOP */
  makes_a_loop(BY_AUTO_LOOP, 0, 0);
  mdj_loop_exit(&d);
  d.cue = at_beat(5);
  mdj_reloop(&d);
  periods(&d, 100);
  const int reloop = d.loop_active && cue_and_play(at_beat(5), 0);
  makes_a_loop(BY_AUTO_LOOP, 0, 0);
  d.cue = at_beat(5);
  d.hot_out[0] = at_beat(42);
  mdj_hot_press(&d, 0, 0);
  periods(&d, 300);
  const int loops = d.loop_active && mdj_pos(&d) >= at_beat(40) && mdj_pos(&d) < at_beat(42);
  CHECK(reloop && loops && cue_and_play(at_beat(5), 0),
        "a hot loop and RELOOP leave it where it is: CUE goes there, and the loop is over");
}

/* ---------- adjust ---------- */
enum { STEP = RATE / 150, NOBODY = 0, RIM, TOP };

/* a deck that has played into a loop of so many beats, and the twin beside it; then one of the two keys */
static void takes_in_hand(int slip, int keylock, int vinyl, int beats_long, enum mdj_adjust_e end) {
  two_decks(slip, keylock);
  d.vinyl = vinyl;
  beside(300, 0, 0);
  mdj_auto_loop_key(&d, beats_long);
  beside(1300, 0, 0);
  if (end == MDJ_ADJUST_IN)
    mdj_loop_in(&d);
  if (end == MDJ_ADJUST_OUT)
    mdj_loop_out(&d);
}

/* the platter goes so many degrees on, or back, at so many a second, by a hand on its rim or its top. Does the loop
 * sound on all the while, by the place that is heard, and never silent? (A start that goes past the playhead is played
 * into)
 */
static int in_the_loop;

static void by_hand(double degrees, double speed, int where) {
  const int ms = (int)lrint(fabs(degrees) / speed * 1000);
  uint32_t low = d.loop_in, high = d.loop_out;
  int zeros = 0;
  for (int i = 0; i < ms; i++) {
    const double due = jog.due;
    beside(1, copysign(speed, degrees), where == TOP);
    if (jog.due > due)
      continue;
    const uint32_t at = mdj_deck_shown_pos(&d);
    low = d.loop_in < low ? d.loop_in : low;
    high = d.loop_out > high ? d.loop_out : high;
    in_the_loop &= d.clk.playing && d.loop_active && at >= low && at < high;
    for (int k = 0; k < PER; k++) {
      zeros = out[k * 2] || out[k * 2 + 1] ? 0 : zeros + 1;
      in_the_loop &= zeros < 60;
    }
  }
  /* (its last counts are read some milliseconds later) */
  jog.angle = rint(jog.angle * 1000) / 1000;
  beside(12, 0, where == TOP);
}

/* the end that is moved, in steps from where it was */
static double steps_from(uint32_t was, enum mdj_adjust_e end) {
  return ((double)(end == MDJ_ADJUST_IN ? d.loop_in : d.loop_out) - was) / STEP;
}

static void part_adjust(void) {
  static const double SPEED[3] = {30, 200, 900};
  double off = 0, home = 0, line = 0;
  in_the_loop = 1;
  for (int k = 0; k < 48; k++) {
    const enum mdj_adjust_e end = k & 1 ? MDJ_ADJUST_IN : MDJ_ADJUST_OUT;
    const int slip = k >> 2 & 1;
    takes_in_hand(slip, k >> 3 & 1, k >> 1 & 1, 2, end);
    const uint32_t was = end == MDJ_ADJUST_IN ? d.loop_in : d.loop_out;
    by_hand(60, SPEED[k / 16], k & 8 ? TOP : RIM);
    off = fmax(off, fabs(steps_from(was, end) - 45));
    by_hand(-60, SPEED[k / 16], k & 8 ? TOP : RIM);
    home = fmax(home, fabs(steps_from(was, end)));
    mdj_loop_exit(&d);
    beside(300, 0, 0);
    if (slip)
      line = fmax(line, fabs(off_the_line()));
  }
  CHECK(
      off <= 1 && home <= 1 && in_the_loop,
      "LOOP IN or LOOP OUT in a running loop, and the platter turned by 60 degrees, at 30 to 900 a second, by its rim and its top, in both jog modes, KEYLOCK off and on: that end goes 0.3 s on (within %.2f steps of 1/150 s), and back with it (%.2f); the loop sounds on",
      off, home);
  CHECK(line <= 1, "... in SLIP the track runs on behind it, and is there after EXIT (%.0f frames off)", line);
  /* how far */
  takes_in_hand(0, 0, 1, 4, MDJ_ADJUST_IN);
  const uint32_t in = d.loop_in, end = d.loop_out;
  by_hand(200, 400, TOP);
  const double on = steps_from(in, MDJ_ADJUST_IN);
  by_hand(-20, 400, TOP);
  const double turned = steps_from(in, MDJ_ADJUST_IN);
  by_hand(-400, 400, TOP);
  const double back = steps_from(in, MDJ_ADJUST_IN);
  mdj_loop_out(&d);
  by_hand(300, 400, TOP);
  const double far = steps_from(end, MDJ_ADJUST_OUT);
  by_hand(-1200, 900, TOP);
  const uint32_t least = d.loop_out - d.loop_in;
  beside(500, 0, 0);
  CHECK(
      on == 60 && fabs(turned - 45) <= 1 && back == -60 && fabs(far - 225) <= 1 && least == 2 * STEP && d.loop_active &&
          mdj_pos(&d) >= d.loop_in && mdj_pos(&d) < d.loop_out,
      "... the loop's start goes 0.4 s either way at most (%.0f and %.0f steps), and turns back with the hand at once (%.0f); its end by 300 degrees 1.5 s on (%.0f), and back to a loop of 13 ms (%u frames), which runs",
      on, back, turned, far, least);
  /* at the track's two ends */
  takes_in_hand(0, 0, 1, 2, MDJ_ADJUST_OUT);
  d.clk.src_frames = d.loop_out + 10 * STEP;
  by_hand(60, 200, RIM);
  const double ends = steps_from(d.clk.src_frames, MDJ_ADJUST_OUT);
  deck(&d, 120, 0.02);
  mdj_auto_loop_key(&d, 1);
  mdj_loop_in(&d);
  memset(&jog, 0, sizeof jog);
  turns(&d, -200, 300, 0);
  CHECK(ends < 0 && ends > -2 && d.loop_in >= 1 && d.loop_in < STEP,
        "... no further than the track goes: its end %.1f steps from the track's, its start at frame %u", ends,
        d.loop_in);
  /* SEARCH */
  takes_in_hand(0, 0, 1, 2, MDJ_ADJUST_OUT);
  const uint32_t out_was = d.loop_out;
  for (int k = 0; k < 3; k++) {
    mdj_search(&d, 1);
    beside(700, 0, 0);
    mdj_search(&d, 0);
  }
  const double three = steps_from(out_was, MDJ_ADJUST_OUT);
  mdj_search(&d, -1);
  mdj_search(&d, 0);
  CHECK(three == 3 && steps_from(out_was, MDJ_ADJUST_OUT) == 2 && !d.scan,
        "... a press of SEARCH, however long, is one step (%.0f after three, and one back)", three);
}

/* what ends it: a key; or 10 s without a hand. Then the platter has nothing to do with the loop any more, and the CUE
 * point is where the loop's start is */
static void part_over(void) {
  enum { SAME, OTHER, EXIT, CUE, HOT, PAUSE, SIZE, TIME, WAYS };

  static const char *const BY[WAYS] = {"the same key", "the other key twice", "EXIT", "CUE", "a hot cue", "PAUSE",
                                       "AUTO LOOP 1",  "10 s without a hand"};
  char said[300] = "";
  int right = 0;
  for (int by = 0; by < WAYS; by++) {
    takes_in_hand(0, 0, 0, 2, MDJ_ADJUST_IN);
    const uint32_t was = d.loop_in;
    by_hand(30, 200, RIM);
    const uint32_t in = d.loop_in;
    const int moved = d.adjusts == MDJ_ADJUST_IN && in > was && d.cue == was && d.auto_in == in;
    int goes = 1;
    if (by == SAME)
      mdj_loop_in(&d);
    else if (by == OTHER) {
      mdj_loop_out(&d);
      goes = d.adjusts == MDJ_ADJUST_OUT;
      mdj_loop_out(&d);
    } else if (by == EXIT)
      mdj_loop_exit(&d);
    else if (by == CUE) {
      mdj_cue_press(&d);
      mdj_cue_release(&d);
      goes = mdj_pos(&d) == in && !d.clk.playing;
      mdj_play_pause(&d);
    } else if (by == HOT)
      mdj_hot_press(&d, 0, 0);
    else if (by == PAUSE) {
      mdj_play_pause(&d);
      goes = !d.clk.playing;
      mdj_play_pause(&d);
    } else if (by == SIZE)
      mdj_auto_loop_key(&d, 1);
    else {
      beside(9800, 0, 0);
      goes = d.adjusts == MDJ_ADJUST_IN;
      beside(400, 0, 0);
    }
    beside(300, 0, 0);
    by_hand(60, 200, RIM);
    beside(300, 0, 0);
    const int runs = by != EXIT && by != HOT;
    const int ok =
        moved && goes && !d.adjusts && d.cue == in && d.loop_in == in && d.clk.playing && d.loop_active == runs;
    right += ok;
    if (!ok)
      snprintf(said + strlen(said), sizeof said - strlen(said), " NOT by %s;", BY[by]);
  }
  CHECK(
      right == WAYS,
      "the end of the loop is let go by the same key, EXIT, CUE, PAUSE, a hot cue, another size and after 10 s without a hand, and the other key takes the other end; the CUE point goes with the loop's start (%d of %d;%s)",
      right, WAYS, said);
  /* the stick is gone, and the deck stops by itself: LOOP IN sets a new start then */
  takes_in_hand(0, 0, 0, 2, MDJ_ADJUST_IN);
  mdj_deck_stop(&d, MDJ_STANDS_HERE);
  const int over = !d.adjusts;
  d.clk.pos = (int64_t)at_beat(30) << 32;
  mdj_loop_in(&d);
  CHECK(over && !d.adjusts && d.loop_in == at_beat(30) && d.cue == at_beat(30) && !d.loop_active,
        "... and as the deck stops by itself: LOOP IN sets a new start then");
  /* a hand that rests there; and stays when it is over */
  takes_in_hand(0, 0, 1, 2, MDJ_ADJUST_IN);
  by_hand(30, 200, TOP);
  beside(12000, 0, 1);
  const int rests = d.adjusts == MDJ_ADJUST_IN;
  mdj_loop_in(&d);
  const double at = heard(&twin);
  const uint32_t in = d.loop_in;
  beside(400, 60, 1);
  beside(400, 0, 1);
  const int plays = !d.touched && d.clk.playing && d.loop_in == in;
  beside(300, 0, 0);
  const double went = heard(&twin) - at;
  beside(200, 0, 1);
  CHECK(
      rests && plays && went > 2 && d.touched,
      "a hand that rests on the platter keeps it for longer; when it is over the music plays on under that hand, and the next touch holds it");
  /* a hand that holds the music as the key is pressed, or a platter that still spins back after one */
  double held[2] = {0, 0};
  for (int k = 0; k < 8; k++) {
    const int spins = k & 1;
    takes_in_hand(k >> 1 & 1, k >> 2, 1, 2, MDJ_ADJUST_NONE);
    beside(300, spins ? -400 : 0, 1);
    if (spins)
      beside(20, -350, 0);
    const int stood = spins ? d.coast < 0 : d.touched && d.sc_vel_q16 < 1000;
    mdj_loop_out(&d);
    const double from = heard(&d);
    beside(200, 0, !spins);
    held[spins] = fmax(held[spins], stood && d.adjusts ? fabs(remainder(heard(&d) - from - 0.4, 2)) : 9);
  }
  CHECK(
      held[0] < 0.03 && held[1] < 0.03,
      "a hand that holds the music as the key is pressed lets go of it, and so does a platter that spins on, SLIP and KEYLOCK off and on: the loop sounds on (%.3f and %.3f beats beside 0.4 on)",
      held[0], held[1]);
  /* a hot loop's start: the CUE point is not there, and stays */
  two_decks(0, 0);
  d.cue = at_beat(5);
  d.hot_out[0] = at_beat(42);
  mdj_hot_press(&d, 0, 0);
  beside(300, 0, 0);
  mdj_loop_in(&d);
  by_hand(30, 200, RIM);
  mdj_loop_in(&d);
  CHECK(d.loop_in > at_beat(40) && d.cue == at_beat(5) && d.hot[0] == at_beat(40),
        "the start of a hot loop moved: the CUE point stays where it was, and so does the hot cue");
}

/* the sound of it: a track of one level, so that every step in it is one that the deck makes. The end is moved to and
 * fro over the playhead */
static void part_sound(void) {
  static int16_t level[FRAMES * 2];
  for (int i = 0; i < FRAMES * 2; i++)
    level[i] = 16000;
  int most = 0, silent = 0;
  for (int k = 0; k < 12; k++) {
    takes_in_hand(0, 0, 0, k % 3 == 0 ? 1 : -(2 << k % 3), k & 1 ? MDJ_ADJUST_IN : MDJ_ADJUST_OUT);
    d.clk.src = level;
    int last = -1, zeros = 0;
    for (int i = 0; i < 4000; i++) {
      const double due = jog.due, speed = 300 * sin(i / (97.0 + 31 * k)) + 200 * sin(i / 23.0);
      turns(&d, speed, 1, 0);
      if (jog.due > due || i < 100)
        continue;
      for (int n = 0; n < PER; n++) {
        const int now = out[n * 2];
        if (last >= 0 && abs(now - last) > most)
          most = abs(now - last);
        last = now;
        zeros = now ? 0 : zeros + 1;
        silent = zeros > silent ? zeros : silent;
      }
    }
  }
  CHECK(
      most <= 700 && silent < 20,
      "both ends moved to and fro over the playhead, in loops of 1/8 to 1 beat: no step in the sound larger than a fade's (%d of 16,000), nor silence longer than a loop's own (%d frames)",
      most, silent);
}

/* ---------- short ---------- */
static void no_end(int signal) {
  static const char SAID[] = "  FAIL the render has not come to an end in ten seconds\nFAILED: 1 failure(s)\n";
  (void)signal;
  _exit(write(1, SAID, sizeof SAID - 1) > 0 ? 1 : 2);
}

/* a damaged file can give a track of a few frames. In a loop that reaches behind it, with SLIP on and a START TIME, a
 * start that BEAT SYNC has timed puts the line in front of the track's first frame, by what the spin-up costs. Does the
 * render come to an end? */
static void part_short(void) {
  fflush(stdout);
  signal(SIGALRM, no_end);
  alarm(10);
  int stopped = 0;
  for (uint32_t frames = 1; frames <= 8; frames++)
    for (int keylock = 0; keylock < 2; keylock++) {
      deck(&d, 120, 0);
      d.clk.src_frames = frames;
      mdj_master_tempo(&d, keylock);
      mdj_deck_seek(&d, 1);
      d.clk.playing = 0;
      d.start_frames = RATE;
      mdj_slip_set(&d, 1);
      d.loop_in = 1; /* (by hand: one that a key makes ends in the track) */
      d.loop_out = 100000;
      d.loop_active = 1;
      mdj_play_pause(&d);
      mdj_quiet_wait(&d, 300);
      periods(&d, 100);
      stopped += !d.clk.playing;
    }
  alarm(0);
  CHECK(stopped == 16,
        "a track of 1 to 8 frames, SLIP, a loop behind its end, a start timed by BEAT SYNC: it stops (%d of 16)",
        stopped);
}

/* ---------- end ---------- */
enum { LAST = FRAMES - 2 }; /* the frame on which the track ends */

/* the deck plays, and so many beats of the track are left */
static void near_the_end(double beats_left, int keylock, int quantize) {
  deck(&d, 120, (double)(LAST - FIRST) / (RATE / 2) - beats_left);
  d.quantize = quantize;
  mdj_master_tempo(&d, keylock);
  periods(&d, 1);
}

/* THE TRACK ENDS BEHIND A SLIP, a second after that has begun (FINDINGS Addendum 107 §3g). What takes the music away,
 * and what ends that: */
typedef enum { BY_PAUSE, BY_LOOP, BY_CUE, BY_CUE_ALONE, BY_REV, BY_REV_ALONE, BY_HAND, AWAYS } away_t;

static const char *const AWAY[AWAYS] = {"SLIP PAUSE, until PLAY",
                                        "a loop, until EXIT",
                                        "a hot cue, until it is let go",
                                        "a hot cue, until it lets go by itself",
                                        "REV, until its key",
                                        "REV, until its beats are over",
                                        "a hand, until it goes"};

/* the key that takes the music away, or the one that lets it go. (Two of them need none) */
static void takes_away(away_t by, int away) {
  if (by == BY_PAUSE)
    mdj_play_pause(&d);
  if (by == BY_LOOP && away)
    mdj_auto_loop(&d, 1);
  if (by == BY_LOOP && !away)
    mdj_loop_exit(&d);
  if ((by == BY_CUE || by == BY_CUE_ALONE) && away)
    mdj_hot_press(&d, 0, 0);
  if (by == BY_CUE && !away)
    mdj_hot_release(&d, 0);
  if (by == BY_REV || (by == BY_REV_ALONE && away))
    mdj_reverse(&d, away);
}

/* are there periods of nothing but zeros in the next `ms`, while the platter turns or not? */
static int silent_in(int ms, double degrees, int on) {
  int silent = 0;
  for (; ms > 0; ms -= 6) {
    turns(&d, degrees, 6, on);
    int sound = 0;
    for (int i = 0; i < PER * 2; i++)
      sound |= out[i];
    silent += !sound;
  }
  return silent;
}

/* how it went: how far from the track's end the lamp stood still, in ms (99999: it did not, or it blinked again); was
 * what is heard as before, and the track's place its last frame; and where the deck is afterwards, in frames from that
 * one (99999: it plays, sounds or slips) */
typedef struct {
  double lamp, place;
  int heard;
} end_t;

static end_t ends_behind(away_t by, int keylock) {
  end_t is = {99999, 99999, 1};
  const int hand = by == BY_HAND, alone = by == BY_CUE_ALONE || by == BY_REV_ALONE;
  const double degrees = hand ? -150 : 0;
  deck(&d, 120, 180 - 2 * 1.3);
  mdj_master_tempo(&d, keylock);
  mdj_vinyl_set(&d, 1);
  mdj_slip_set(&d, 1);
  memset(&jog, 0, sizeof jog);
  turns(&d, 0, 300, 0);
  const double left = (LAST - (double)mdj_deck_heard_pos(&d)) * 1000 / RATE;
  takes_away(by, 1);
  int ms = 0, blinks = 1;
  for (; ms < 1600; ms++) {
    turns(&d, degrees, 1, hand);
    const int now = mdj_slip_away(&d);
    if (blinks && !now)
      is.lamp = fabs(ms - left);
    if (!blinks && now)
      is.lamp = 99999;
    blinks = now;
  }
  /* (a slip pause is silent, before its track's end and after it) */
  is.heard = d.slipping && silent_in(150, degrees, hand) == (by == BY_PAUSE ? 25 : 0);
  is.heard &= mdj_slip_line(&d) == (int64_t)LAST << 32;
  takes_away(by, 0);
  turns(&d, 0, alone ? 4000 : 0, 0);
  if (silent_in(200, 0, 0) > 25 && !d.slipping && !d.clk.playing && d.slip)
    is.place = (double)(d.clk.pos >> 32) - LAST;
  return is;
}

static void part_end(void) {
  for (away_t by = 0; by < AWAYS; by++) {
    end_t worst = {0, 0, 1};
    for (int keylock = 0; keylock < 2; keylock++) {
      const end_t is = ends_behind(by, keylock);
      worst.lamp = fmax(worst.lamp, is.lamp);
      worst.place = fmax(worst.place, fabs(is.place));
      worst.heard &= is.heard;
    }
    CHECK(
        worst.lamp <= 15 && worst.heard && worst.place == 0,
        "the track ends behind %s (KEYLOCK off and on): SLIP's lamp blinks until then (%.0f ms off), what is heard goes on (%s), and then the deck stands at the track's end (%.0f frames off)",
        AWAY[by], worst.lamp, worst.heard ? "yes" : "no", worst.place);
  }
}

/* ---------- cut ---------- */
/* the loop that runs goes from `in` to `end`, and is to be called this many beats long. Does the music go round in it
 * for the next three seconds, once it has come to its start? How far off is it, at most, in frames? 99999: it is
 * another loop, or the deck stops */
static double goes_round(double in, double end, double beats) {
  const double begins = d.loop_in, ends = d.loop_out;
  double worst = 0;
  if (!d.loop_active || fabs(begins - in) > 1 || ends != end || fabs(mdj_loop_size(&d) - beats * beat_len) > 1)
    return 99999;
  const double from = mdj_deck_heard_pos(&d), way = d.reverse ? -1 : 1;
  for (int i = 1; i <= in_periods(3); i++) {
    periods(&d, 1);
    const double on = from + way * i * PER, turned = fmod(on - begins + 100 * (ends - begins), ends - begins);
    const double should = way > 0 && on < begins ? on : begins + turned;
    const double off = fabs(mdj_deck_heard_pos(&d) - should);
    worst = fmax(worst, fmin(off, ends - begins - off));
  }
  return d.clk.playing && d.loop_active && !d.clk.ended ? worst : 99999;
}

/* A LOOP LONGER THAN WHAT IS LEFT is cut at the track's end and goes round there, and keeps the size that was asked
 * for. As on a CDJ: FINDINGS Addendum 107 §3g */
static void part_cut(void) {
  double keys = 0, sizes = 0, off_the_stick = 0, back = 0;
  for (int how = 0; how < 4; how++) {
    const int keylock = how & 1, quantize = how >> 1;
    /* AUTO LOOP 4 with a second left. (With QUANTIZE from the nearest beat on: 2 beats do not fit then) */
    near_the_end(2.15, keylock, quantize);
    const double here = mdj_pos(&d), beat = at_beat(floor((here - FIRST) / beat_len + 0.5));
    mdj_auto_loop_key(&d, 4);
    keys = fmax(keys, goes_round(quantize ? beat : here, LAST, 4));
    /* 1/2X: the 2 fits, or is cut as well; 2X twice: 8; and 1/2X three times: a whole beat */
    const double in = d.loop_in, two = in + 2 * beat_len < LAST ? in + 2 * beat_len : LAST;
    mdj_loop_halve(&d);
    periods(&d, 40); /* (with QUANTIZE off it goes back to its start first) */
    sizes = fmax(sizes, goes_round(in, two, 2));
    mdj_loop_double(&d);
    mdj_loop_double(&d);
    periods(&d, 40);
    sizes = fmax(sizes, goes_round(in, LAST, 8));
    for (int k = 0; k < 3; k++)
      mdj_loop_halve(&d);
    periods(&d, 200); /* (the beat that runs is played out) */
    sizes = fmax(sizes, goes_round(in, in + beat_len, 1));
    /* a hot loop that ends behind the track, and a memory loop */
    for (int memory = 0; memory < 2; memory++) {
      near_the_end(40, keylock, 0);
      d.hot[0] = d.mem_in[0] = LAST - 30000;
      d.hot_out[0] = d.mem_out[0] = LAST + 14100;
      d.mem_n = 1;
      if (memory) {
        mdj_mem_call(&d, 1);
        mdj_play_pause(&d);
      } else
        mdj_hot_press(&d, 0, 0);
      periods(&d, 1);
      off_the_stick = fmax(off_the_stick, goes_round(LAST - 30000, LAST, 2));
      /* (MEMORY on the one that was called: it is there already, as long as it is) */
      const uint32_t changes = d.cue_gen;
      if (memory && (mdj_mem_store(&d) != 0 || d.mem_n != 1 || d.cue_gen != changes))
        off_the_stick = 99999;
      off_the_stick = fmax(off_the_stick, d.hot_out[0] == LAST + 14100 && d.mem_out[0] == LAST + 14100 ? 0 : 99999);
    }
    /* REV in it; and BEAT JUMP takes it back, by one beat, and to where all of it has room */
    near_the_end(2, keylock, 0);
    mdj_auto_loop_key(&d, 4);
    const double from = d.loop_in;
    mdj_reverse(&d, 1);
    periods(&d, 60); /* (KEYLOCK: until the turn is heard) */
    back = fmax(back, goes_round(from, LAST, 4));
    mdj_reverse(&d, 0);
    periods(&d, 60);
    mdj_beat_jump(&d, -1);
    periods(&d, 60);
    back = fmax(back, goes_round(from - 1.0 * beat_len, LAST, 4));
    mdj_beat_jump(&d, -4);
    periods(&d, 60);
    back = fmax(back, goes_round(from - 5.0 * beat_len, from - 1.0 * beat_len, 4));
  }
  CHECK(
      keys <= 2,
      "AUTO LOOP 4 with a second left (KEYLOCK, QUANTIZE off and on): the loop goes to the track's end and round there, and is still one of 4 (%.0f frames off at most)",
      keys);
  CHECK(sizes <= 2, "... 1/2X makes 2 of it, 2X twice 8, cut where they must be, and 1/2X 1, whole (%.0f)", sizes);
  CHECK(off_the_stick <= 2,
        "a hot loop and a memory loop that end behind the track: the same, and they stay as the stick has them, also "
        "when MEMORY is pressed on it (%.0f)",
        off_the_stick);
  CHECK(back <= 2,
        "REV goes round in a loop that was cut; BEAT JUMP -1 takes it back, cut anew, and -4 at its whole size (%.0f)",
        back);
  /* the AUTO LOOP button in the last frames of a pass, QUANTIZE off: the CDJ's jump plays 18 frames more before it goes
   * back, and the track has not got them */
  int goes_on = 0;
  for (int frames = 1; frames <= 20; frames++) {
    near_the_end(2, 0, 0);
    mdj_auto_loop_key(&d, 4);
    d.clk.pos = (int64_t)(LAST - frames) << 32;
    mdj_auto_loop_key(&d, 2);
    periods(&d, 200);
    goes_on += d.clk.playing && d.loop_active && !d.clk.ended;
  }
  CHECK(goes_on == 20,
        "AUTO LOOP 2 in the last 1 to 20 frames of a loop that ends with the track: it goes on (%d of 20)", goes_on);
  /* the source had promised more than there is */
  near_the_end(2, 0, 0);
  mdj_auto_loop_key(&d, 4);
  mdj_deck_shorter(&d, FRAMES - 5000);
  const double cut = goes_round(d.loop_in, LAST - 5000, 4);
  /* and where there is no room for the shortest loop there is none: the track ends */
  near_the_end(0.022, 0, 0);
  mdj_auto_loop_key(&d, 4);
  periods(&d, 10);
  CHECK(cut <= 2 && !d.loop_active && !d.clk.playing,
        "a track that turns out shorter cuts the loop anew (%.0f); in its last 5 ms no loop begins", cut);
  near_the_end(1, 0, 0);
  mdj_loop_in(&d);
  periods(&d, 200);
  mdj_loop_out(&d);
  CHECK(!d.loop_active && d.loop_out == MDJ_NOCUE && !d.clk.playing && mdj_pos(&d) == LAST,
        "LOOP OUT once the track has ended: nothing");
}

/* ---------- inside ---------- */
/* CUE on a deck that he pauses, LOOP IN, or a new hot cue: where is it? */
static uint32_t sets_here(int key) {
  if (key == 1)
    mdj_loop_in(&d);
  if (key == 2)
    mdj_hot_press(&d, 1, 0);
  if (key)
    return key == 1 ? d.loop_in : d.hot[1];
  mdj_play_pause(&d);
  mdj_cue_press(&d);
  mdj_cue_release(&d);
  return d.cue;
}

/* What the DJ sets at the track's end, and what the stick has behind it (a file that has become another one since),
 * lies in the track: there a deck has nothing to play or to show. FINDINGS Addendum 107 §3g */
static void part_inside(void) {
  /* QUANTIZE behind the grid's last beat, which is 179 here, or 160: as far as that beat reaches on it, or on the
   * nearest part of it that there is; further on where the key was pressed, for no beat is thought on */
  static const struct {
    int last, parts;
    double behind, to; /* (to 0: where the key was pressed) */
  } PRESSED[] = {{179, 0, 0.3, 179}, {179, 0, 0.7, 179},   {160, 0, 0.26, 160},   {160, 0, 0.48, 160},
                 {160, 0, 0.6, 160}, {160, 0, 0.89, 160},  {160, 0, 1.3, 0},      {160, 0, 5.7, 0},
                 {160, 0, 16.7, 0},  {160, 1, 0.2, 160},   {160, 1, 0.4, 160.5},  {160, 1, 0.9, 160.5},
                 {160, 1, 1.2, 0},   {160, 2, 0.6, 160.5}, {160, 2, 0.95, 160.75}};

  enum { PRESSES = sizeof PRESSED / sizeof PRESSED[0] };

  int right = 0;
  for (int key = 0; key < 3 * PRESSES; key++) {
    deck(&d, 120, PRESSED[key / 3].last + PRESSED[key / 3].behind);
    d.grid.n = (uint32_t)PRESSED[key / 3].last + 1;
    d.quantize = 1;
    d.quantize_beat = PRESSED[key / 3].parts;
    const uint32_t here = mdj_pos(&d);
    right += labs((long)sets_here(key % 3) - (PRESSED[key / 3].to ? at_beat(PRESSED[key / 3].to) : here)) <= 1;
  }
  CHECK(
      right == 3 * PRESSES,
      "CUE, LOOP IN and a new hot cue behind the grid's last beat, with QUANTIZE: on that beat up to a whole beat behind it, by halves and quarters on the nearest part of it, and further on where the key was pressed (%d of %d)",
      right, 3 * PRESSES);
  /* a grid that goes on behind the track's end, for the file has become shorter: the last beat in the track, or half */
  int before = 0;
  for (int key = 0; key < 6; key++) {
    deck(&d, 120, key < 3 ? 179.7 : 179.9);
    beats[d.grid.n] = (mdj_beat_t){at_beat(180), 12000, 1};
    d.grid.n++;
    d.quantize = 1;
    d.quantize_beat = key < 3 ? 0 : 1;
    before += sets_here(key % 3) == at_beat(key < 3 ? 179 : 179.5);
  }
  CHECK(before == 6, "... and where the grid goes on behind the track's end, on the last beat before that (%d of 6)",
        before);
  /* at twice the tempo the last step of a block goes past the end */
  near_the_end(4, 0, 0);
  d.clk.pitch_q16 = 2 * 65536;
  mdj_clock_update_rate(&d.clk);
  mdj_deck_seek(&d, LAST + 1 - 2 * PER);
  periods(&d, 1);
  const int past = mdj_pos(&d) == LAST + 1 && d.clk.playing;
  mdj_loop_in(&d);
  CHECK(past && d.loop_in == LAST && d.cue == LAST, "LOOP IN as the deck has just stepped past the end: on the end");
  /* a memory point and a memory loop behind the end */
  int called = 0;
  for (int loop = 0; loop < 2; loop++) {
    near_the_end(40, 0, 0);
    d.mem_n = 1;
    d.mem_in[0] = LAST + 5000;
    d.mem_out[0] = loop ? LAST + 90000 : MDJ_NOCUE;
    mdj_mem_call(&d, 1);
    const int stands = mdj_pos(&d) == LAST && d.cue == LAST && !d.clk.playing && d.stut_cue && !mdj_deck_at_end(&d);
    called += stands && (!loop || (d.loop_in == LAST && d.loop_out == LAST));
    mdj_play_pause(&d);
    periods(&d, 10);
    called += !d.clk.playing && !d.loop_active && mdj_pos(&d) == LAST && d.mem_in[0] == LAST + 5000;
  }
  CHECK(
      called == 4,
      "CALL of a point and of a loop that lie behind the track: the deck and the CUE point on the end, no loop, and the stick's place stays (%d of 4)",
      called);
  /* KEYLOCK, CDJ mode: SEARCH back has gone round a short loop some times before that is heard; EXIT and PAUSE at once.
   * (There the deck goes back to the frame that is heard) */
  int stands = 0;
  for (int k = 0; k < 20; k++) {
    near_the_end(40, 1, 0);
    d.vinyl = 0;
    mdj_loop_set(&d, LAST - 5000, LAST);
    d.loop_active = 1;
    mdj_deck_seek(&d, LAST - 3000);
    periods(&d, 60);
    mdj_search(&d, -1);
    periods(&d, 8 + k);
    mdj_loop_exit(&d);
    mdj_play_pause(&d);
    stands += !d.clk.playing && mdj_pos(&d) <= LAST;
  }
  CHECK(
      stands == 20,
      "KEYLOCK, SEARCH back round a loop of 0.1 s at the track's end, EXIT and PAUSE: the deck stands in the track (%d of 20)",
      stands);
}

/* ---------- size ---------- */
typedef enum { HALF, TWICE, LONGER, SHORTER, BUTTON_8, BUTTON_2, SIZES } size_key_t;

static void changes_size(size_key_t key) {
  if (key == HALF)
    mdj_loop_halve(&d);
  if (key == TWICE)
    mdj_loop_double(&d);
  if (key == LONGER || key == SHORTER)
    mdj_beat_loop_size(&d, key == LONGER ? 1 : -1);
  if (key == BUTTON_8 || key == BUTTON_2)
    mdj_auto_loop_key(&d, key == BUTTON_8 ? 8 : 2);
}

/* a loop of four beats, and the key when the music is `at` of it, 0 to 1. How far is the music 50 ms later from where a
 * CDJ has it, in frames: at the loop's start since the key, or where it was, played on? And how far off its line after
 * EXIT in SLIP? 99999: the loop has another size, or none */
typedef struct {
  double music, line;
} sized_t;

static sized_t sized(size_key_t key, double at, int quantize, int slip, int keylock) {
  static const double BEATS[SIZES] = {2, 8, 8, 2, 8, 2};
  sized_t is = {99999, 0};
  two_decks(slip, keylock);
  d.quantize = quantize;
  d.autoloop_i = 4; /* (BEAT LOOP is set to four beats) */
  mdj_auto_loop_key(&d, 4);
  while ((heard(&d) - ((double)d.loop_in - FIRST) / beat_len) < 4 * at)
    beside(1, 0, 0);
  const double was = heard(&d), start = ((double)d.loop_in - FIRST) / beat_len;
  changes_size(key);
  const int right = d.loop_active && fabs((double)d.loop_out - d.loop_in - BEATS[key] * beat_len) <= 1;
  beside(quantize || !keylock ? 50 : 200, 0, 0);
  if (right)
    is.music = (heard(&d) - (quantize ? was : start)) * beat_len - (quantize || !keylock ? 50 : 200) * RATE / 1000.0;
  beside(700, 0, 0);
  mdj_loop_exit(&d);
  beside(100, 0, 0);
  if (slip)
    is.line = fabs(off_the_line());
  return is;
}

/* 2X, 1/2X, BEAT LOOP and the AUTO LOOP buttons in a loop that runs. As on a CDJ (FINDINGS Addendum 107 §3g): early in
 * the loop and late, before the new end and past it. (Past it with QUANTIZE on the beat is played out first:
 * tests/calldip_test.c [19]) */
static void part_size(void) {
  double off[2] = {0, 0}, line = 0, late = 0;
  int tries = 0;
  for (size_key_t key = 0; key < SIZES; key++)
    for (int k = 0; k < 4; k++)
      for (int how = 0; how < 8; how++) {
        static const double AT[4] = {0.03, 0.14, 0.4, 0.78};
        const int quantize = how & 1, slip = how >> 1 & 1, keylock = how >> 2;
        const sized_t is = sized(key, AT[k], quantize, slip, keylock);
        if (keylock && !quantize)
          late = fmax(late, fabs(is.music));
        else
          off[quantize] = fmax(off[quantize], fabs(is.music));
        line = fmax(line, is.line);
        tries++;
      }
  CHECK(
      off[0] <= 0.007 * RATE && late <= 0.1 * RATE,
      "2X, 1/2X, a bigger and a smaller BEAT LOOP, AUTO LOOP 8 and 2 in a loop of 4 beats, QUANTIZE off, from four places: the music is back at the loop's start at once (%.1f ms off; with KEYLOCK %.0f ms late)",
      off[0] * 1000 / RATE, late * 1000 / RATE);
  CHECK(off[1] <= 0.013 * RATE, "... QUANTIZE on: it plays on (%.1f ms off)", off[1] * 1000 / RATE);
  CHECK(line <= 40, "... and in SLIP EXIT brings it onto its line all the same (%.0f frames off, %d tries)", line,
        tries);
  /* pressed as a block of sound has just ended with the loop's last frame: the turn is due */
  int turns = 0;
  for (int how = 0; how < 2 * SIZES; how++) {
    const size_key_t key = (size_key_t)(how >> 1);
    const int quantize = how & 1, bigger = key == TWICE || key == LONGER || key == BUTTON_8;
    two_decks(0, 0);
    d.quantize = quantize;
    d.autoloop_i = 4;
    mdj_auto_loop_key(&d, 4);
    periods(&d, 1);
    d.clk.pos = (int64_t)d.loop_out << 32;
    const double from = quantize && bigger ? d.loop_out : d.loop_in;
    changes_size(key);
    periods(&d, 10);
    turns += d.loop_active && fabs(mdj_pos(&d) - from - 10 * PER) <= 64;
  }
  CHECK(turns == 2 * SIZES, "pressed at the very frame at which a pass ends: the loop goes on (%d of %d)", turns,
        2 * SIZES);
}

/* ---------- ended ---------- */
/* THE DECK HAS PLAYED ITS TRACK THROUGH (FINDINGS Addendum 107 §3h) and stands at its end. Its CUE point is at beat 5,
 * hot cue A at beat 40 */
static void played_through(int slip, int keylock, int vinyl) {
  near_the_end(0.5, keylock, 0);
  d.vinyl = vinyl;
  d.cue = at_beat(5);
  mdj_slip_set(&d, slip);
  memset(&jog, 0, sizeof jog);
  turns(&d, 0, 500, 0);
}

/* it stands there, with nothing left, and the main loop has seen to its end */
static int is_over(void) {
  const int over = mdj_deck_at_end(&d) && mdj_pos(&d) == LAST && !d.clk.playing && !d.slipping;
  d.clk.ended = 0;
  return over;
}

/* it plays on by itself, from the frame `where` on: how far off is it a fifth of a second later, in frames? (With
 * KEYLOCK, SEARCH goes on for as long as what the stretcher holds, as on any deck: a tenth of a second, times four) */
static double plays_from(double where) {
  turns(&d, 0, 200, 0);
  const double at = mdj_deck_heard_pos(&d);
  turns(&d, 0, 100, 0);
  const double went = mdj_deck_heard_pos(&d) - at;
  return d.clk.playing && !d.slipping ? fmax(fabs(at - where - 0.2 * RATE), fabs(went - 0.1 * RATE)) : 99999;
}

/* SEARCH back for 0.2 s, or a hand that turns the platter back by half a turn, and lets it stand and go */
static void goes_back(int by_hand) {
  if (by_hand) {
    turns(&d, -600, 300, 1);
    turns(&d, 0, 100, 1);
    turns(&d, 0, 100, 0);
  } else {
    mdj_search(&d, -1);
    turns(&d, 0, 200, 0);
    mdj_search(&d, 0);
  }
}

/* A key pressed so many ms before the end of what is HEARD of the track, with KEYLOCK: the clock can have come to the
 * end by then, and the deck still plays for the DJ. Does it do its work, as without KEYLOCK? */
enum { LAST_LOOP, LAST_OUT, LAST_RELOOP, LAST_REV, LAST_KEYS };

static int in_the_last_ms(int key, double ms, int shift) {
  near_the_end(3 + shift * 0.011, 1, 0);
  if (key == LAST_OUT)
    mdj_loop_in(&d);
  if (key == LAST_RELOOP) {
    mdj_loop_set(&d, at_beat(170), at_beat(171));
    d.loop_active = 0;
  }
  while (LAST - (double)mdj_deck_heard_pos(&d) > ms * RATE / 1000 + PER)
    periods(&d, 1);
  if (key == LAST_LOOP)
    mdj_auto_loop_key(&d, 1);
  if (key == LAST_OUT)
    mdj_loop_out(&d);
  if (key == LAST_RELOOP)
    mdj_reloop(&d);
  if (key == LAST_REV)
    mdj_reverse(&d, 1);
  periods(&d, in_periods(0.3));
  int silent = 0;
  for (int i = 0; i < 40; i++) {
    periods(&d, 1);
    int sound = 0;
    for (int k = 0; k < PER * 2; k++)
      sound |= out[k];
    silent += !sound;
  }
  return d.clk.playing && !silent && (key == LAST_REV ? d.reverse : d.loop_active);
}

static void part_ended(void) {
  int rim = 0, play = 0, cue = 0, tap = 0, held_cue = 0, search = 0, hand = 0, still = 0, on = 0, paused = 0;
  double most = 0;
  for (int how = 0; how < 8; how++) {
    const int slip = how & 1, keylock = how >> 1 & 1, vinyl = how >> 2;
    /* PLAY: nothing */
    played_through(slip, keylock, vinyl);
    int over = is_over();
    mdj_play_pause(&d);
    turns(&d, 0, 50, 0);
    play += over && is_over();
    /* (twice before the next block of sound: that is a pause) */
    mdj_play_pause(&d);
    mdj_play_pause(&d);
    play -= mdj_deck_at_end(&d);
    played_through(slip, keylock, vinyl);
    /* CUE: back to the CUE point, standing; PLAY plays from there */
    mdj_cue_press(&d);
    turns(&d, 0, 100, 0);
    over = !d.clk.playing && d.cue == at_beat(5) && mdj_pos(&d) == d.cue;
    mdj_cue_release(&d);
    turns(&d, 0, 50, 0);
    mdj_play_pause(&d);
    turns(&d, 0, 200, 0);
    cue += over && d.clk.playing && heard(&d) > 5.1 && heard(&d) < 5.5;
    /* a hot cue tapped, and held: it plays on from there; in SLIP it sounds, and the deck is back at the end */
    for (int ms = 30; ms <= 530; ms += 500) {
      played_through(slip, keylock, vinyl);
      mdj_hot_press(&d, 0, 0);
      turns(&d, 0, ms, 0);
      over = d.clk.playing && heard(&d) >= 39.9 && heard(&d) < 41.2;
      mdj_hot_release(&d, 0);
      turns(&d, 0, 200, 0);
      (ms > 30 ? &held_cue : &tap)[0] += over && (slip ? is_over() : d.clk.playing && heard(&d) > 40.3);
    }
    /* the platter by its rim, or in CDJ mode, and one that still turns as the track ends: nothing, and CUE finds the
     * CUE point as before */
    played_through(slip, keylock, vinyl);
    turns(&d, 100, 60, 0);
    turns(&d, -100, 60, 0);
    over = is_over();
    near_the_end(0.5, keylock, 0);
    d.vinyl = vinyl;
    d.cue = at_beat(5);
    turns(&d, 120, 500, 0);
    over &= is_over();
    mdj_cue_press(&d);
    mdj_cue_release(&d);
    rim += over && d.cue == at_beat(5) && mdj_pos(&d) == d.cue;
    /* SEARCH back: it goes back, and plays on by itself. PLAY pauses it then. Forwards: nothing */
    played_through(slip, keylock, vinyl);
    over = is_over();
    mdj_search(&d, 1);
    turns(&d, 0, 100, 0);
    mdj_search(&d, 0);
    over &= !d.clk.ended && is_over();
    goes_back(0);
    const double from = LAST - 0.8 * RATE;
    double off = plays_from(from);
    mdj_play_pause(&d);
    turns(&d, 0, 50, 0);
    search += over && off <= (keylock ? 0.4 : 0.03) * RATE && !d.clk.playing && !mdj_deck_goes(&d);
    most = fmax(most, off < 99999 ? off : 0);
    if (!vinyl)
      continue;
    /* the platter: a hand that lies there, and one that pushes it on: nothing. Turned back: the track goes back under
     * it and plays on by itself, in SLIP too, for no track runs on behind it */
    played_through(slip, keylock, 1);
    over = is_over();
    turns(&d, 0, 100, 1);
    turns(&d, 200, 100, 1);
    still += over && !d.clk.ended && is_over();
    goes_back(1);
    off = plays_from(LAST - 0.9 * RATE);
    hand += off <= 9000 && !d.from_end;
    /* ... and pushed on to the end, and back once more. (In SLIP that hand is in front of a track that runs on) */
    if (!slip) {
      turns(&d, 1500, 300, 1);
      over = is_over();
      goes_back(1);
      on += over && plays_from(LAST - 0.9 * RATE) <= 9000;
    }
    /* A deck that the DJ had paused, and that a hand has pushed to the end, is no such deck: it stays paused */
    near_the_end(1, keylock, 0);
    mdj_play_pause(&d);
    memset(&jog, 0, sizeof jog);
    turns(&d, 0, 100, 0);
    turns(&d, 900, 400, 1);
    over = mdj_pos(&d) == LAST && !mdj_deck_at_end(&d);
    turns(&d, -600, 300, 1);
    turns(&d, 0, 100, 0);
    paused += over && !d.clk.playing && mdj_pos(&d) < LAST - 9000;
    /* ... nor is a preview that has come to the end */
    near_the_end(1, keylock, 0);
    mdj_play_pause(&d);
    turns(&d, 0, 100, 0);
    mdj_cue_press(&d);
    turns(&d, 0, 700, 0);
    over = mdj_pos(&d) == LAST && !mdj_deck_at_end(&d);
    mdj_cue_release(&d);
    turns(&d, 0, 50, 0);
    paused += over && !d.clk.playing && mdj_pos(&d) == d.cue && d.cue < LAST - 9000;
  }
  CHECK(
      play == 8 && cue == 8,
      "at the track's end (SLIP, KEYLOCK, VINYL off and on) PLAY does nothing (%d of 8); CUE goes back to the CUE point, which stays, and PLAY plays from there (%d)",
      play, cue);
  CHECK(
      tap == 8 && held_cue == 8,
      "... a hot cue tapped, or held for half a second: it plays on from there, in SLIP it sounds and the deck is back at the end (%d and %d of 8)",
      tap, held_cue);
  CHECK(
      search == 8,
      "... SEARCH back goes back, and the deck plays on by itself (%d of 8; %.0f ms off at most, with KEYLOCK), and PLAY pauses it; SEARCH forward does nothing",
      search, most * 1000 / RATE);
  CHECK(
      still == 4 && hand == 4 && on == 2,
      "... a hand that lies on the platter or pushes it: nothing (%d of 4); turned back, the track goes with it and plays on as the hand goes, in SLIP too (%d), and after a push to the end again (%d of 2)",
      still, hand, on);
  CHECK(
      paused == 8,
      "a deck that he had paused, pushed to the end by hand and turned back, stays paused; and CUE held up to the end brings it back to the CUE point as ever (%d of 8)",
      paused);
  CHECK(
      rim == 8,
      "... the platter turned by its rim or in CDJ mode, there or as the track ends: nothing, and CUE goes back to his CUE point (%d of 8)",
      rim);
  static const char *const LAST_KEY[LAST_KEYS] = {"AUTO LOOP 1", "LOOP OUT", "RELOOP", "REV"};
  static const int MS[] = {15, 20, 30, 40, 50, 60, 70, 80, 90, 120};
  for (int key = 0; key < LAST_KEYS; key++) {
    int does = 0;
    for (int k = 0; k < 60; k++)
      does += in_the_last_ms(key, MS[k % 10], k);
    CHECK(does == 60, "KEYLOCK: %s in the last 15 to 120 ms heard of a track: it does its work (%d of 60)",
          LAST_KEY[key], does);
  }
  /* ... and once all of it has been heard, no such key sets the deck going */
  played_through(0, 1, 1);
  mdj_auto_loop_key(&d, 1);
  turns(&d, 0, 50, 0);
  int quiet = !d.clk.playing;
  played_through(0, 1, 1);
  mdj_reverse(&d, 1);
  turns(&d, 0, 50, 0);
  quiet += !d.clk.playing;
  CHECK(quiet == 2, "... pressed once all of it has been heard, AUTO LOOP and REV leave the deck standing (%d of 2)",
        quiet);
  /* SEARCH back over a loop that is stored, and an active one; let go in front of it: it plays into the active one */
  int stored = 0, active = 0;
  for (int kind = 0; kind < 2; kind++) {
    played_through(0, 0, 1);
    if (kind)
      d.mem_active[0] = 1;
    d.mem_n = kind;
    d.mem_in[0] = d.loop_in = at_beat(178);
    d.mem_out[0] = d.loop_out = at_beat(179);
    if (kind)
      d.loop_in = d.loop_out = MDJ_NOCUE;
    mdj_search(&d, -1);
    turns(&d, 0, 400, 0); /* (3.2 beats) */
    mdj_search(&d, 0);
    const int before = mdj_pos(&d) < at_beat(178) && d.clk.playing && !d.loop_active;
    turns(&d, 0, 1800, 0);
    if (kind)
      active += before && d.loop_active && mdj_pos(&d) >= at_beat(178) && mdj_pos(&d) < at_beat(179);
    else
      stored += before && !d.loop_active && mdj_deck_at_end(&d);
  }
  CHECK(
      stored && active,
      "... SEARCH back over a stored loop: it plays past that to the end again (%d); over an active one: it plays into it, and that runs (%d)",
      stored, active);
  /* REV on, and PLAY: from the end backwards */
  played_through(0, 0, 1);
  mdj_reverse(&d, 1);
  mdj_play_pause(&d);
  turns(&d, 0, 500, 0);
  CHECK(d.clk.playing && fabs(mdj_pos(&d) - (LAST - 0.5 * RATE)) < 600,
        "REV and PLAY at the end: backwards from there");
}

static const struct {
  const char *name;
  void (*run)(void);
} PART[] = {{"ramp", part_ramp},       {"pause", part_pause},   {"late", part_late},   {"mode", part_mode},
            {"scratch", part_scratch}, {"leaves", part_leaves}, {"stand", part_stand}, {"held", part_held},
            {"far", part_far},         {"push", part_push},     {"turn", part_turn},   {"rev", part_rev},
            {"cue", part_cue},         {"adjust", part_adjust}, {"over", part_over},   {"sound", part_sound},
            {"end", part_end},         {"ended", part_ended},   {"size", part_size},   {"cut", part_cut},
            {"inside", part_inside},   {"short", part_short}};

int main(int argc, char **argv) {
  int ran = 0;
  make_track();
  for (size_t i = 0; i < sizeof PART / sizeof PART[0]; i++) {
    if (argc > 1 && strcmp(argv[1], PART[i].name))
      continue;
    printf("[%s]\n", PART[i].name);
    PART[i].run();
    ran++;
  }
  mdj_deck_free(&d);
  mdj_deck_free(&twin);
  if (!ran) {
    printf("no part \"%s\"\n", argv[1]);
    return 2;
  }
  return verdict();
}
