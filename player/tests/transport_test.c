/* transport_test — four transport fixes of test player 4 in the deck (src/dj/mdj_deck.h, FINDINGS Addendum 75), from
 * the DJ review:
 *   [1] CUE held, PLAY pressed (TRANSPORT-1): the preview plays on from where it has got to, and the CUE release no
 *       longer returns to the cue (Gemini's MDJ-900 manual p. 9, the CDJ-2000NXS2's cue point sampler); a preview
 *       started in SLIP PAUSE leaves no stale pause behind. The review's own sketch test (11 checks) is here, with the
 *       hold of CUE alone, two PLAYs and the back cue kept.
 *   [2] SLIP from a paused deck (TRANSPORT-5 and its check's M3): a hot cue held, LOOP IN/OUT, AUTO LOOP, RELOOP, REV
 *       and a hand on the platter (VINYL) on a deck that is merely paused act as with SLIP off — the shadow does not
 *       run through the pause, and nothing jumps ahead by the time held when it ends; from a running clock, and in SLIP
 *       PAUSE, each still slips as before.
 *   [3] AUTO LOOP with QUANTIZE pressed before the beat (TRANSPORT-3 and the check's M2): the in-point on the beat
 *       ahead is played into, the playhead going on frame by frame into the loop and round it, in phase (it jumped to
 *       the in-point, up to half a beat ahead); loops shorter than the way to their in-point (1/8, 1/4 beat) are kept
 *       (they were dropped as relocations); a paused deck stays where it is; a beat jump meanwhile moves the loop and
 *       the wait with it; a seek that lands just before the waiting in-point (PLAY in phase with SYNC) keeps the wait;
 *       LOOP IN on the beat ahead then LOOP OUT at once waits too.
 *   [4] the jog on a paused deck (PLATTER-8, TRANSPORT-6 and their checks): a turn that is not a VINYL scratch moves
 *       the playhead 1.8 s a platter turn (3840 counts: the MDJ-900's), either way, the other way with REV, clamped to
 *       the track (no end of track), heard as a short scrub that fades back to silence; CUE then sets the cue there
 *       (where the counts put it, the scrub there or not); no slip; with MASTER TEMPO on the scrub is heard at once and
 *       the stretcher is left as it was, and a turn right after a pause waits for the stretcher's tail (nothing from
 *       before the pause after the scrub); PLAY, a hand or SEARCH ends it; a window that cannot fill ends it 1 s after
 *       the last count; a playing deck's jog still nudges.
 *   test player 5 (FINDINGS Addendum 76), Sander's choices of 2026-11-17:
 *   [5] SLIP PAUSE in VINYL mode only (DECISIONS Q116, "Do what Pioneer does on their players"; the CDJ-2000NXS2's
 *       manual p.27 starts slip pausing with "Set the jog mode to VINYL."): in CDJ mode PLAY/PAUSE with SLIP on is a
 *       plain pause — nothing runs on, PLAY plays on from where it stopped — and a slip already running then (a loop,
 *       REV) is over, and begins anew with that PLAY (measured on a CDJ-2000NXS2 for release A65; until then its shadow
 *       waited for the PLAY); in VINYL mode the slip pause as it was (Addendum 52), which CDJ mode, switched on in it,
 * ends. [6] a loop or REV set on a plain pause with SLIP on slips from PLAY on (DECISIONS Q121): leaving the loop or
 * REV lands where the track would have been since that PLAY — not since the pause (test player 4's rule stays: nothing
 * runs during it), and not where it is; with PLAY in phase (SYNC) from the phased position. [7] SEARCH on a paused deck
 * (DECISIONS Q118): a tap moves one step, half a CD frame (1/150 s: 294 frames at 44.1 kHz, 320 at 48), heard as the
 * frame search's scrub, the deck still paused; held, the 4x scan from MDJ_SEARCH_HOLD frames (300 ms) after the press;
 * CUE and PLAY right after a step take the step; a playing deck scans at once, as before. test player 6g (FINDINGS
 * Addendum 90 §4; Sander's decision of 2026-12-01, DECISIONS Q199's fourth item): [8] PLAY with SYNC onto a loop the
 * deck stands on (RELOOP, a memory loop's CALL): PLAY in phase moves the playhead up to half a beat before the
 * in-point, and it plays into the loop from there, in phase, as AUTO LOOP's waiting loop does ([3]); the render pulled
 * it onto the in-point, out of phase by the move (test player 4's check, its low 2; Addendum 75 §17). Moved past the
 * in-point it plays inside the loop as before; more than a beat before, a relocation, as before. release A64 (FINDINGS
 * Addendum 105), faults the manual for DJs turned up; each with its helpers above main: [9] a loop set by its button
 * runs from wherever in the beat it is pressed: every size at every sixteenth, at four tempos, with the fader up and
 * down and from a 48 kHz track, plain, with SLIP, with REV, with KEYLOCK; halved while it runs; kept as a hot loop.
 * With QUANTIZE the in-point lies up to half a beat behind the playhead, and a loop of 1/8 beat pressed there was taken
 * for a relocation and dropped at once. In phase: its place in the beat is the one the track had without a loop. No
 * click: the first jump back is LOOP OUT's, short loops too. A loop the playhead was moved away from is left, as before
 *   [10] the beats of a track without a beat grid are the library's, which the screen shows (they were those of 128
 *        BPM)
 *   [11] KEYLOCK with the 100 % range at its bottom: the deck goes at the fader's tempo down to a stand (it crept on at
 *        a tenth of the tempo)
 *   [12] LOOP OUT gives a loop that is music, and in time. With QUANTIZE, at each beat value, from an in-point anywhere
 *        beside its place: a whole number of parts
 *       of a beat, and a beat where it is pressed at the in-point's own place (that gave no sound, a hum, or a loop
 *       that slipped with every pass); without QUANTIZE what was pressed, as on a CDJ, but a beat where a loop runs
 *       that has just come round. No loop is shorter than a CDJ's shortest, half a CD frame (294 frames of a 44.1 kHz
 *       track), however it comes about: a loop of the stick; one halved or doubled again and again; and 20,000 random
 *       presses
 *   [13] back at the track's very start, by SEARCH, REV or a hand: the deck is at frame 1 there, held there it is
 *        silent, and a loop set at that moment is one, backwards too
 *   [14] what ends a slip, as it was measured on a CDJ-2000NXS2: CUE and TRACK SEARCH back do, SLIP PAUSE too, and
 *        the next start opens a new line; LOOP IN in a loop does nothing; LOOP OUT for a loop that begins far ahead
 *        neither; and a hot cue that is held to the track's end gives way to the track there
 * [1] to [4]'s lines end at a line of their own (verify.sh's [4] leg reads up to it), and [5] to [7]'s and [8]'s too.
 * A 20 s ramp track (each sample is its frame / 8), 128 BPM from frame 0, 44.1 kHz. */
#include "dj/mdj_deck.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#define RATE 44100

static void run(mdj_deck_t *d, uint32_t frames) {
  static int16_t buf[1024 * 2];
  while (frames) {
    uint32_t n = frames > 1024 ? 1024 : frames;
    mdj_deck_render(d, buf, n);
    frames -= n;
  }
}

/* the hand on the platter, still, for `frames` (2 ms polls, rendering between them) */
static void hold_still(mdj_deck_t *d, uint32_t frames) {
  static int16_t buf[88 * 2];
  for (uint32_t f = 0; f < frames; f += 88) {
    mdj_jog(d, 0, 2000, 1);
    mdj_deck_render(d, buf, 88);
  }
}

static uint32_t shadow(const mdj_deck_t *d) {
  return (uint32_t)(d->slip_pos >> 32);
}

/* [3]: where a forward playhead from `start` is after `n` frames at 1.0 through the loop [in,out) */
static uint32_t looped(uint32_t start, uint32_t n, uint32_t in, uint32_t out) {
  uint32_t p = start + n;
  while (p >= out)
    p -= out - in;
  return p;
}

/* [4]: `polls` input polls 2 ms apart, `cnt` counts each — the jog model's feed and, since test player 6b, the
 * nudge's (every read: mdj_nudge.h) — the deck rendered between them (88 frames); what came out, summed (|L|).
 * g_jexp: the frames a playing deck should move in those renders at the rate each poll left it (Q16 frames, 88 x
 * (1 + the nudge)) */
static int64_t g_jexp;

static long jogp(mdj_deck_t *d, int polls, int cnt, int touched) {
  static int16_t b[88 * 2];
  long e = 0;
  for (int i = 0; i < polls; i++) {
    mdj_jog(d, (int16_t)cnt, 2000, touched);
    mdj_deck_nudge_read(d, cnt, 2000);
    g_jexp += 88 * (int64_t)(65536 + d->nudge_q16);
    mdj_deck_render(d, b, 88);
    for (int k = 0; k < 88; k++)
      e += labs((long)b[k * 2]);
  }
  return e;
}

/* [4]: SLIP on, MASTER TEMPO on, playing 0.5 s from P, PLAY (SLIP PAUSE), 0.3 s, 20 polls of `cnt` counts (0: the same
 * time without a search), CUE pressed and let go when `cue`, then PLAY: where it lands (on the shadow, less what the
 * stretcher holds) */
static uint32_t slip_mt_landing(mdj_deck_t *d, const int16_t *src, uint32_t F, mdj_grid_t g, uint32_t P, int cnt,
                                int cue) {
  mdj_deck_free(d);
  mdj_deck_init(d, src, F, RATE, g);
  d->quantize = 0;
  d->ticks_per_rev = 3840;
  mdj_clock_seek(&d->clk, P);
  mdj_slip_set(d, 1);
  mdj_master_tempo(d, 1);
  d->clk.playing = 1;
  run(d, RATE / 2);
  mdj_play_pause(d);
  run(d, RATE * 3 / 10);
  jogp(d, 20, cnt, 0);
  if (cue) {
    mdj_cue_press(d);
    mdj_cue_release(d);
  }
  mdj_play_pause(d);
  return mdj_pos(d);
}

/* [4]: a decoded-PCM window that cannot fill past w_hole (the real player's mdj_pcm.h, which the engine reads through
 * weak references; a window miss there renders nothing and asks the decoder again): frames below it come from the
 * track, each read counted */
struct mdj_pcm {
  int unused;
};

static const int16_t *w_src;
static uint32_t w_hole;
static long w_reads, w_misses;

int mdj_pcm_taps(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  (void)w;
  w_reads++;
  if (ip + 2 >= w_hole)
    return 0;
  *s = w_src + (ip - 1) * 2;
  return 1;
}

int mdj_pcm_taps16(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  (void)w;
  (void)ip;
  (void)s;
  return 0;
}

void mdj_pcm_miss_cb(struct mdj_pcm *w, uint32_t ip) {
  (void)w;
  (void)ip;
  w_misses++;
}

/* ---- [9] to [12] (release A64) ---- */
#define S9 40          /* seconds of the track */
static int16_t *sine9; /* 100 Hz at half level: from one frame to the next at most 234 */
static mdj_beat_t beats9[128];

static void track9(void) {
  /* a sine without libm: each frame from the two before it (2 cos(2 pi 100 / 44100) = 1.99979700) */
  const uint32_t n = RATE * S9;
  sine9 = malloc((size_t)n * 4);
  double a = 0, b = 233.45; /* 16384 sin(2 pi 100 / 44100) */
  for (uint32_t i = 0; i < n; i++) {
    sine9[2 * i] = sine9[2 * i + 1] = (int16_t)a;
    const double c = 1.999797000 * b - a;
    a = b;
    b = c;
  }
}

typedef struct {
  int bpm;
  uint32_t rate; /* the track's: 44100 or 48000 */
  int32_t pitch; /* the fader, Q16 */
  int slip, rev, keylock;
} how9_t;

/* a deck playing that way from `at`, with a beat grid from the track's first frame on */
static void deck9(mdj_deck_t *d, const how9_t *h, uint32_t at) {
  const uint32_t beat = (uint32_t)((uint64_t)h->rate * 60 / (uint32_t)h->bpm);
  int n = 0;
  for (; n < 128 && (uint64_t)n * beat < (uint64_t)RATE * S9; n++) {
    beats9[n].frame = (uint32_t)n * beat;
    beats9[n].bpm100 = (uint16_t)(h->bpm * 100);
    beats9[n].beat = (uint8_t)(n % 4 + 1);
  }
  const mdj_grid_t g = {beats9, (uint32_t)n};
  mdj_deck_free(d);
  mdj_deck_init(d, sine9, RATE * S9, h->rate, g);
  d->quantize = 1;
  d->clk.pitch_q16 = h->pitch;
  mdj_clock_seek(&d->clk, at);
  if (h->slip)
    mdj_slip_set(d, 1);
  if (h->keylock)
    mdj_master_tempo(d, 1);
  if (h->rev)
    mdj_reverse(d, 1);
  d->clk.playing = 1;
}

/* a hot cue at once: with QUANTIZE on it waits for its beat (DECISIONS Q310; tests/jumpwait_test.c), and what is asked
 * here is how its loop runs */
static void hot_now(mdj_deck_t *d, int n) {
  const int quantize = d->quantize;
  d->quantize = 0;
  mdj_hot_press(d, n, 0);
  d->quantize = quantize;
}

/* n output frames, 256 at a time; the largest step from one to the next, the one before them (*last) included */
static int play9(mdj_deck_t *d, uint32_t n, int *last) {
  static int16_t b[256 * 2];
  int most = 0;
  while (n) {
    const uint32_t k = n < 256 ? n : 256;
    mdj_deck_render(d, b, k);
    for (uint32_t i = 0; i < k; i++) {
      const int step = abs(b[2 * i] - *last);
      if (step > most)
        most = step;
      *last = b[2 * i];
    }
    n -= k;
  }
  return most;
}

/* how far a place in the loop is from where the track would be without one, by whole loops: frames, the nearer way
 * round */
static int64_t off9(int64_t place, int64_t straight, int64_t len) {
  int64_t x = (place - straight) % len;
  if (x < 0)
    x += len;
  return x > len / 2 ? x - len : x;
}

static const int SIZES9[8] = {-8, -4, -2, 1, 2, 4, 8, 16};

typedef struct {
  int presses, dropped, late, clicks, far;
  char first[120];
} count9_t;

static void note9(count9_t *c, int *of, const how9_t *h, int size, int place, long value) {
  (*of)++;
  if (!c->first[0])
    snprintf(c->first, sizeof c->first,
             "; the first: size %d at %d/16 of a beat, %d BPM, a %u Hz track, the fader at %d %%: %ld", size, place,
             h->bpm, h->rate, (h->pitch * 100 + 32768) / 65536 - 100, value);
}

/* one press at `place` sixteenths after a beat, then two times round */
static void press9(mdj_deck_t *d, const how9_t *h, int size, int place, count9_t *c) {
  const uint32_t beat = (uint32_t)((uint64_t)h->rate * 60 / (uint32_t)h->bpm);
  const uint32_t at = 20 * beat + (uint32_t)((uint64_t)beat * (uint32_t)place / 16);
  const double speed = h->pitch / 65536.0 * h->rate / RATE * (h->rev ? -1 : 1); /* track frames an output frame */
  int last = 0;
  deck9(d, h, h->rev ? at + 4096 : at - 4096);
  uint32_t lead = 0; /* some sound first, up to the press */
  while (h->rev ? mdj_pos(d) > at : mdj_pos(d) < at) {
    play9(d, 1, &last);
    lead++;
  }
  const int64_t from = d->clk.pos;
  mdj_auto_loop(d, size);
  c->presses++;
  const int64_t len = d->loop_out - d->loop_in;
  const int step = play9(d, 88, &last); /* the first jump and its fade-in: 43 + 2 + 43 frames */
  if (!h->rev && !h->keylock && step > 900)
    note9(c, &c->clicks, h, size, place, step);
  uint32_t rest = 4096;
  if ((double)len * 2 / (speed < 0 ? -speed : speed) > rest)
    rest = (uint32_t)((double)len * 2 / (speed < 0 ? -speed : speed));
  /* (a loop of some beats: into it, not round it) */
  if (rest > RATE * 6 / 5)
    rest = RATE * 6 / 5;
  play9(d, rest, &last);
  if (!d->loop_active) {
    note9(c, &c->dropped, h, size, place, (long)mdj_pos(d));
    return;
  }
  /* (the clock runs ahead of the ear there) */
  if (h->keylock)
    return;
  const double straight = from / 4294967296.0 + (88.0 + rest) * speed;
  const int64_t off = off9(mdj_pos(d), (int64_t)straight, len);
  /* (the CDJ's jump lands 12 frames early at tempo 0) */
  if (off > 30 || off < -30)
    note9(c, &c->late, h, size, place, (long)off);
  if (h->slip) {
    mdj_loop_exit(d);
    const int64_t back = (int64_t)mdj_pos(d) - (int64_t)straight;
    if (back > 2 || back < -2)
      note9(c, &c->far, h, size, place, (long)back);
  }
}

/* every size at every sixteenth */
static count9_t all9(mdj_deck_t *d, how9_t h) {
  static const int tempos[4] = {62, 90, 128, 174};
  count9_t c;
  memset(&c, 0, sizeof c);
  for (int t = 0; t < 4; t++)
    for (int s = 0; s < 8; s++)
      for (int place = 0; place < 16; place++) {
        h.bpm = tempos[t];
        press9(d, &h, SIZES9[s], place, &c);
      }
  return c;
}

static void part9(void) {
  mdj_deck_t d;
  memset(&d, 0, sizeof d);
  printf(
      "[9] a loop by its button, QUANTIZE on: every size at every sixteenth of a beat, at 62, 90, 128 and 174 BPM\n");

  static const struct {
    const char *name;
    how9_t h;
  } ways[] = {{"the fader in the middle", {0, 44100, 65536, 0, 0, 0}},
              {"the fader at +6 %", {0, 44100, 69468, 0, 0, 0}},
              {"the fader at -8 %", {0, 44100, 60293, 0, 0, 0}},
              {"a 48 kHz track", {0, 48000, 65536, 0, 0, 0}},
              {"SLIP on", {0, 44100, 65536, 1, 0, 0}},
              {"REV on", {0, 44100, 65536, 0, 1, 0}},
              {"KEYLOCK on", {0, 44100, 65536, 0, 0, 1}}};

  for (unsigned i = 0; i < sizeof ways / sizeof *ways; i++) {
    const count9_t c = all9(&d, ways[i].h);
    CHECK(
        c.presses == 512 && !c.dropped && !c.late && !c.clicks && !c.far,
        "%s: of %d presses %d dropped at once, %d out of phase, %d with a click, %d not back where the track would be when SLIP lets go%s",
        ways[i].name, c.presses, c.dropped, c.late, c.clicks, c.far, c.first);
  }
  /* while it runs */
  const how9_t h = {128, 44100, 65536, 0, 0, 0};
  const uint32_t beat = 44100 * 60 / 128;
  int halved = 0, kept = 0, in_phase = 0, last = 0;
  for (int place = 0; place < 16; place++)
    for (int wait = 0; wait < 8; wait++) {
      deck9(&d, &h, 20 * beat + beat * (uint32_t)place / 16);
      const int64_t from = d.clk.pos >> 32;
      mdj_auto_loop(&d, -4);
      const uint32_t before = 2000 + (uint32_t)wait * 700;
      play9(&d, before, &last);
      mdj_loop_halve(&d);
      play9(&d, 6000, &last);
      halved++;
      kept += d.loop_active && d.loop_out - d.loop_in == (beat / 4) / 2;
      const int64_t off = off9(mdj_pos(&d), from + before + 6000, d.loop_out - d.loop_in);
      in_phase += off <= 30 && off >= -30;
    }
  CHECK(kept == halved && in_phase == halved,
        "a loop of 1/4 beat halved as it runs, from every sixteenth at 8 moments: %d of %d go on, %d in phase", kept,
        halved, in_phase);
  deck9(&d, &h, 20 * beat + beat * 7 / 16);
  mdj_auto_loop(&d, -8);
  play9(&d, 4000, &last);
  mdj_hot_press(&d, 0, 0); /* an empty pad: the loop is kept there */
  mdj_loop_exit(&d);
  play9(&d, 20000, &last);
  hot_now(&d, 0);
  play9(&d, 3 * (beat / 8) + 500, &last);
  CHECK(
      d.hot[0] == 20 * beat && d.hot_out[0] == 20 * beat + beat / 8 && d.loop_active && mdj_pos(&d) == 20 * beat + 500,
      "a loop of 1/8 beat pressed at 7/16, kept as hot cue A and called from elsewhere: three times round and 500 frames on it stands at frame %u of it",
      mdj_pos(&d) - 20 * beat);
  deck9(&d, &h, 20 * beat - 300);
  d.quantize = 0;
  mdj_loop_in(&d);
  d.quantize = 1;
  play9(&d, 300 + beat * 7 / 16, &last);
  const int64_t out_pressed = d.clk.pos >> 32;
  mdj_loop_out(&d);
  play9(&d, 6000, &last);
  const int64_t off_by_hand = off9(mdj_pos(&d), out_pressed + 6000, beat);
  CHECK(
      d.loop_active && d.loop_out - d.loop_in == beat && off_by_hand <= 30 && off_by_hand >= -30,
      "LOOP IN without QUANTIZE 300 frames before a beat, LOOP OUT with it 7/16 after: a loop of a beat, in phase (it was one of 300 frames, a hum)");
  /* what is still left as before */
  deck9(&d, &h, 20 * beat);
  mdj_auto_loop(&d, 1);
  play9(&d, 1000, &last);
  mdj_loop_exit(&d);
  d.hot[0] = 30 * beat;
  d.hot_out[0] = 31 * beat;
  hot_now(&d, 0);
  play9(&d, 1000, &last);
  mdj_deck_seek(&d, 20 * beat);
  play9(&d, 1000, &last);
  CHECK(!d.loop_active && mdj_pos(&d) == 20 * beat + 1000,
        "a jump from a hot loop to the very frame where another loop had been set by its button: the hot loop is left");
  deck9(&d, &h, 20 * beat);
  mdj_auto_loop(&d, 4);
  play9(&d, 1000, &last);
  mdj_deck_seek(&d, 0);
  play9(&d, 512, &last);
  CHECK(!d.loop_active && mdj_pos(&d) == 1 + 512,
        "a jump to the start of the file leaves a loop that runs elsewhere, as any jump does");
  deck9(&d, &h, 20 * beat);
  mdj_loop_in(&d);
  mdj_deck_seek(&d, 10 * beat);
  play9(&d, 1000, &last);
  mdj_loop_out(&d);
  play9(&d, 1000, &last);
  CHECK(!d.loop_active && mdj_pos(&d) == 10 * beat + 2000,
        "LOOP OUT ten beats before LOOP IN's point: no jump to it, as before");
  deck9(&d, &h, 20 * beat + beat / 4);
  mdj_auto_loop(&d, -8);
  mdj_deck_seek(&d, 24 * beat);
  play9(&d, 512, &last);
  CHECK(!d.loop_active && mdj_pos(&d) == 24 * beat + 512,
        "a jump away right after the press leaves the loop, as before");
  deck9(&d, &h, 20 * beat + beat * 7 / 16);
  d.vinyl = 0;
  mdj_play_pause(&d);
  play9(&d, 2000, &last);
  const uint32_t stood = mdj_pos(&d);
  mdj_auto_loop(&d, -8);
  /* 90 steps of 1/150 s: more than a beat on */
  for (int i = 0; i < 90; i++)
    mdj_search(&d, 1);
  mdj_play_pause(&d);
  play9(&d, 2000, &last);
  CHECK(
      !d.loop_active && mdj_pos(&d) > stood + beat,
      "paused, a loop of 1/8 beat pressed and the point then moved on by a beat: PLAY plays from there, the loop left, as before");
  deck9(&d, &h, 20 * beat + beat * 7 / 16);
  d.vinyl = 0;
  mdj_play_pause(&d);
  play9(&d, 2000, &last);
  mdj_auto_loop(&d, -8);
  mdj_play_pause(&d);
  play9(&d, 4000, &last);
  CHECK(d.loop_active && mdj_pos(&d) >= 20 * beat && mdj_pos(&d) < 20 * beat + beat / 8,
        "paused, the same press, and PLAY: the loop runs (it was dropped at PLAY)");
  /* a loop by hand made shorter while the track goes backwards; an active loop shorter than a block */
  how9_t back = h;
  back.rev = 1;
  deck9(&d, &back, 20 * beat);
  d.loop_in = 13 * beat;
  d.loop_out = 20 * beat;
  d.loop_active = 1;
  play9(&d, beat, &last);
  mdj_beat_loop_size(&d, -1); /* 4 beats to 2, the playhead at the sixth */
  play9(&d, 1000, &last);
  CHECK(d.loop_active && mdj_pos(&d) < d.loop_out && mdj_pos(&d) >= d.loop_in,
        "REV on, a loop of 7 beats set to 2 with the playhead in its sixth: it runs on in the shorter one");
  deck9(&d, &h, 20 * beat);
  d.mem_in[0] = 20 * beat + 256;
  d.mem_out[0] = 20 * beat + 256 + 80;
  d.mem_active[0] = 1;
  d.mem_n = 1;
  play9(&d, 512, &last);
  static int16_t b[1024 * 2];
  mdj_deck_free(&d);
  deck9(&d, &h, 20 * beat);
  d.mem_in[0] = 20 * beat + 256;
  d.mem_out[0] = 20 * beat + 256 + 80;
  d.mem_active[0] = 1;
  d.mem_n = 1;
  mdj_deck_render(&d, b, 1024); /* (the block plays on over it, past its end by nine lengths) */
  mdj_deck_render(&d, b, 1024);
  CHECK(d.loop_active && mdj_pos(&d) >= d.loop_in && mdj_pos(&d) < d.loop_out,
        "an active loop shorter than the block it is met in: it runs (it was dropped)");
  int left = 0;
  for (int rev = 0; rev < 2; rev++)
    for (int length = -500; length <= 0; length += 500) {
      /* a loop that ends where it begins, or before: only damaged cues have one */
      back.rev = rev;
      deck9(&d, &back, 20 * beat);
      d.loop_in = 20 * beat;
      d.loop_out = (uint32_t)((int)(20 * beat) + length);
      d.loop_active = 1;
      mdj_loop_here(&d);
      play9(&d, 1000, &last);
      left += !d.loop_active;
    }
  CHECK(left == 4, "a loop with no length, or an end before its start, forwards and with REV: left at once (%d of 4)",
        left);
  mdj_deck_free(&d);
}

static void part10(void) {
  mdj_deck_t d;
  memset(&d, 0, sizeof d);
  printf("[10] a track without a beat grid: its beats are the library's\n");
  const mdj_grid_t none = {0, 0};

  static const struct {
    uint32_t bpm100;
    int beats;
    uint32_t want;
  } t[] = {{9000, 4, 4 * (RATE * 60 / 90)},
           {17400, 2, 2 * (uint32_t)((uint64_t)RATE * 6000 / 17400)},
           {9000, -2, RATE * 60 / 90 / 2},
           {0, 4, 4 * (uint32_t)((uint64_t)RATE * 60 / 128)},
           {4000000000u, 4, 4 * (uint32_t)((uint64_t)RATE * 60 / 128)}};

  int right = 0;
  for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
    mdj_deck_free(&d);
    mdj_deck_init(&d, sine9, RATE * S9, RATE, none);
    d.bpm100 = t[i].bpm100;
    mdj_clock_seek(&d.clk, 50000);
    mdj_auto_loop(&d, t[i].beats);
    right += d.loop_in == 50000 && d.loop_out - d.loop_in == t[i].want;
  }
  CHECK(
      right == 5,
      "loops of 4 beats at 90.00, 2 at 174.00 and 1/2 at 90.00 BPM by the library, and 4 at 128 where it has none or a damaged one: %d of 5 have the right length",
      right);
  mdj_beat_t one = {0, 12000, 1};
  const mdj_grid_t g = {&one, 1};
  mdj_deck_free(&d);
  mdj_deck_init(&d, sine9, RATE * S9, RATE, g);
  d.bpm100 = 9000;
  CHECK(mdj_beatlen_at(&d, 100000) == RATE / 2, "with a beat grid the grid counts, whatever the library says");
  d.grid.n = 0;
  d.bpm100 = 1; /* 0.01 BPM, a damaged row */
  mdj_auto_loop(&d, 16);
  int last = 0;
  play9(&d, 1000, &last);
  CHECK(d.loop_active && d.loop_out > d.loop_in && mdj_loop_size(&d) == (int64_t)MDJ_POS_MAX - d.loop_in,
        "a BPM of 0.01 in a damaged library: 16 beats, held to what a place in a track can say, and cut at its end");
  mdj_deck_free(&d);
}

/* the track frames that go by in two seconds, once what the stretcher held is out */
static int64_t in_two_seconds(mdj_deck_t *d) {
  int last = 0;
  play9(d, RATE / 2, &last);
  const int64_t from = d->clk.pos;
  play9(d, RATE * 2, &last);
  return (d->clk.pos - from) >> 32;
}

static void part11(void) {
  mdj_deck_t d;
  memset(&d, 0, sizeof d);
  printf("[11] KEYLOCK and the 100 %% range near its bottom\n");
  static const int percent[7] = {100, 50, 12, 9, 5, 1, 0};
  int right = 0, wrong_at = -1;
  long moved = 0;
  for (int rev = 0; rev < 2; rev++)
    for (int i = 0; i < 7; i++) {
      const how9_t h = {128, 44100, 65536 * percent[i] / 100, 0, rev, 1};
      deck9(&d, &h, 15 * RATE);
      const int64_t want = (int64_t)RATE * 2 * percent[i] / 100, got = in_two_seconds(&d) * (rev ? -1 : 1);
      const int64_t room = want / 20 + 500; /* (the stretcher takes its input in pieces) */
      if (got >= want - room && got <= want + room && (percent[i] || !got))
        right++;
      else if (wrong_at < 0) {
        wrong_at = percent[i];
        moved = (long)got;
      }
    }
  CHECK(
      right == 14,
      "at 100, 50, 12, 9, 5, 1 and 0 %% of the tempo, forwards and with REV, two seconds move the track by that share, and at 0 not at all%s",
      right == 14 ? "" : " NOT");
  if (right != 14)
    printf("       at %d %%: %ld frames in two seconds\n", wrong_at, moved);
  const how9_t down = {128, 44100, 65536, 0, 0, 1};
  deck9(&d, &down, 5 * RATE);
  int last = 0, most = play9(&d, RATE, &last);
  for (int p = 65536; p >= 0; p -= 512) { /* the fader drawn down in three quarters of a second */
    d.clk.pitch_q16 = p;
    const int step = play9(&d, 256, &last);
    if (step > most)
      most = step;
  }
  const int rest = play9(&d, RATE, &last);
  const int64_t from = d.clk.pos;
  play9(&d, RATE * 5, &last);
  CHECK(
      d.clk.pos == from && most < 2000 &&
              rest<
                  2000,
                  "the fader drawn down to the bottom: no click on the way (the largest step %d), and there the track stands for five seconds",
                  most>
                  rest
          ? most
          : rest);
  d.clk.pitch_q16 = 65536;
  const int64_t again = in_two_seconds(&d);
  CHECK(again > RATE * 2 - 4000 && again < RATE * 2 + 4000, "... and up again: it plays on, %lld frames in two seconds",
        (long long)again);
  mdj_deck_free(&d);
  mdj_deck_init(&d, sine9, RATE * S9, RATE, (mdj_grid_t){0, 0});
  mdj_clock_seek(&d.clk, 5 * RATE);
  mdj_key_shift_set(&d, 3);
  d.clk.pitch_q16 = 0;
  d.clk.playing = 1;
  CHECK(in_two_seconds(&d) == 0,
        "KEY SHIFT without KEYLOCK at the bottom: the track stands too (it crept at a six hundredth)");
  mdj_deck_free(&d);
}

/* how far the sound swings in n output frames. A loop of a few frames has next to no swing; the shortest there is has
 * three quarters of the track's, 32,768 */
static int swing12(mdj_deck_t *d, uint32_t n) {
  static int16_t b[256 * 2];
  int low = 32767, high = -32768;
  while (n) {
    const uint32_t k = n < 256 ? n : 256;
    mdj_deck_render(d, b, k);
    for (uint32_t i = 0; i < k; i++) {
      if (b[2 * i] < low)
        low = b[2 * i];
      if (b[2 * i] > high)
        high = b[2 * i];
    }
    n -= k;
  }
  return high - low;
}

#define HEARD12 20000

typedef struct {
  int presses, begins, a_beat, heard;
} count12_t;

/* on a deck that plays: LOOP OUT, with QUANTIZE, `late` frames after the point that the loop begins at or a hair
 * before. It is a beat long then, and heard */
static void out12(mdj_deck_t *d, uint32_t point, uint32_t late, uint32_t begins, uint32_t beat, count12_t *c) {
  int last = 0;
  play9(d, point + late - mdj_pos(d), &last);
  mdj_loop_out(d);
  c->presses++;
  c->begins += d->loop_in == begins;
  c->a_beat += d->loop_active && d->loop_out == d->loop_in + beat;
  c->heard += swing12(d, 2048) > HEARD12;
}

/* the same at every part of a beat that a QUANTIZE BEAT VALUE has (0: the beat, 1 to 3: a half, a quarter, an eighth),
 * right after it and as late as it still counts */
static count12_t around12(mdj_deck_t *d, int value) {
  static const int tempos[4] = {62, 90, 128, 174};
  static const uint32_t up_to_20_ms[5] = {1, 44, 293, 441, 882};
  count12_t c;
  memset(&c, 0, sizeof c);
  for (int t = 0; t < 4; t++) {
    const how9_t h = {tempos[t], 44100, 65536, 0, 0, 0};
    const uint32_t beat = (uint32_t)(RATE * 60 / tempos[t]), parts = 1u << value;
    for (uint32_t k = 0; k < parts; k++)
      for (int as_late = 0; as_late < 2; as_late++) {
        const uint32_t point = 20 * beat + k * beat / parts, half = beat / parts / 2 - 2, late = as_late ? half : 132;
        for (int e = 0; e < 6; e++) { /* LOOP IN without QUANTIZE, before the point */
          const uint32_t early = e < 5 ? up_to_20_ms[e] : half;
          deck9(d, &h, point - early);
          d->quantize = 0;
          mdj_loop_in(d);
          d->quantize = 1;
          d->quantize_beat = value;
          out12(d, point, late, point - early, beat, &c);
        }
        deck9(d, &h, point - late); /* and with it: the point itself */
        d->quantize_beat = value;
        mdj_loop_in(d);
        out12(d, point, late, point, beat, &c);
      }
  }
  return c;
}

typedef struct {
  int presses, begins, in_time, in_phase;
} running12_t;

/* LOOP OUT on a deck that is paused in a loop, and goes on then. (While it plays the key takes the loop's end in hand:
 * tests/slipkeys_test.c) */
static void paused_loop_out(mdj_deck_t *d) {
  d->clk.playing = 0;
  mdj_loop_out(d);
  d->clk.playing = 1;
}

/* a loop of the stick's runs, four beats long, that begins `early` frames before its beat, the 20th; the deck is paused
 * at 32 places in it, and LOOP OUT, with QUANTIZE. What comes of it begins where it began, is as many parts of a beat
 * long as the place of the press is after that beat, or a beat where there is none between them, and goes on in phase
 */
static void running12(mdj_deck_t *d, int bpm, int value, uint32_t early, running12_t *c) {
  const how9_t h = {bpm, 44100, 65536, 0, 0, 0};
  const uint32_t beat = (uint32_t)(RATE * 60 / bpm), begins = 20 * beat - early;
  const int64_t parts_a_beat = 1 << value;
  for (uint32_t place = 0; place < 32; place++) {
    int last = 0;
    deck9(d, &h, 19 * beat);
    d->quantize_beat = value;
    d->hot[0] = begins;
    d->hot_out[0] = begins + 4 * beat;
    hot_now(d, 0);
    mdj_clock_seek(&d->clk, begins + beat * place / 8);
    play9(d, 100, &last);
    const int64_t pressed = d->clk.pos >> 32;
    paused_loop_out(d);
    const int64_t len = (int64_t)d->loop_out - d->loop_in,
                  parts = (2 * parts_a_beat * (pressed - 20 * beat) + beat) / (2 * beat);
    const int64_t off = len - (parts < 1 ? beat : parts * beat / parts_a_beat);
    play9(d, 3000, &last);
    const int64_t slip = off9(mdj_pos(d), pressed + 3000, len);
    c->presses++;
    c->begins += d->loop_in == begins;
    c->in_time += off >= -1 && off <= 1;
    c->in_phase += d->loop_active && slip <= 30 && slip >= -30;
  }
}

/* a beat grid of uneven beats: at 120 BPM, 480 and 520 ms by turns; and one beat of 300 ms, where the music was cut */
#define CUT12 60

static void uneven12(mdj_deck_t *d, uint32_t at, int value) {
  uint32_t frame = 22050;
  for (int i = 0; i < 80; i++) {
    beats9[i].frame = frame;
    beats9[i].bpm100 = 12000;
    beats9[i].beat = (uint8_t)(i % 4 + 1);
    frame += i == CUT12 ? 13230 : i & 1 ? 22932 : 21168;
  }
  const mdj_grid_t g = {beats9, 80};
  mdj_deck_free(d);
  mdj_deck_init(d, sine9, RATE * S9, RATE, g);
  d->quantize_beat = value;
  mdj_clock_seek(&d->clk, at);
  d->clk.playing = 1;
}

/* LOOP OUT `after` frames after LOOP IN, without a beat grid to go by: QUANTIZE off, or on for a track that has none
 * (its beats are those of 90 BPM, the library's). The first LOOP OUT, or once more on a deck that is paused in a loop
 * of four beats, which has come round so far. How long the loop is */
static uint32_t by_hand12(mdj_deck_t *d, const how9_t *h, int has_grid, int runs, uint32_t after) {
  int last = 0;
  deck9(d, h, 10 * RATE);
  d->quantize = !has_grid;
  if (!has_grid)
    d->grid.n = 0;
  d->bpm100 = 9000;
  mdj_loop_in(d);
  if (runs) {
    mdj_clock_seek(&d->clk, d->loop_in + 4 * mdj_beatlen_at(d, d->loop_in));
    mdj_loop_out(d);
    play9(d, 1000, &last);
    if (!d->loop_active || mdj_pos(d) >= d->loop_in + mdj_beatlen_at(d, d->loop_in))
      return 0;
  }
  mdj_clock_seek(&d->clk, d->loop_in + after);
  if (runs)
    paused_loop_out(d);
  else
    mdj_loop_out(d);
  return d->loop_out - d->loop_in;
}

/* so pressed at each of these places: how many give what was pressed, and a beat for less than `least` */
static int by_hand_at12(mdj_deck_t *d, const how9_t *h, int has_grid, int runs, const uint32_t *after, int n) {
  const uint32_t beat = has_grid ? h->rate * 60 / (uint32_t)h->bpm : h->rate * 60 / 90,
                 least = runs ? beat / 8 : h->rate / 150;
  int right = 0;
  for (int i = 0; i < n; i++)
    right += by_hand12(d, h, has_grid, runs, after[i]) == (after[i] < least ? beat : after[i]);
  return right;
}

/* a loop of `length` frames as the stick has it, set going one of three ways: 1 when it runs at the shortest length
 * there is, is heard, and the stick's stays */
static int stored12(mdj_deck_t *d, uint32_t rate, uint32_t length, int way) {
  const how9_t h = {128, rate, 65536, 0, 0, 0};
  const uint32_t at = 10 * rate;
  int last = 0;
  deck9(d, &h, at - 4000);
  if (way == 0) {
    d->hot[0] = at;
    d->hot_out[0] = at + length;
    hot_now(d, 0);
  } else {
    d->mem_in[0] = at;
    d->mem_out[0] = at + length;
    d->mem_active[0] = way == 2;
    d->mem_n = 1;
    if (way == 1) {
      mdj_mem_call(d, 1);
      mdj_play_pause(d);
    }
    play9(d, 8000, &last);
  }
  const uint32_t stored = way ? d->mem_out[0] : d->hot_out[0];
  const int heard = swing12(d, 2048) > HEARD12;
  return heard && d->loop_active && d->loop_in == at && d->loop_out - at == rate / 150 && stored == at + length;
}

static uint32_t random12(uint32_t *seed, uint32_t below) {
  *seed = *seed * 1103515245u + 12345u;
  return (*seed >> 16) % below;
}

/* one press of anything that makes a loop, changes one or leaves it */
static void press12(mdj_deck_t *d, uint32_t *seed) {
  const int one = (int)random12(seed, 2) * 2 - 1;
  switch (random12(seed, 18)) {
  case 0:
  case 1:
    mdj_loop_in(d);
    break;
  case 2:
  case 3:
    mdj_loop_out(d);
    break;
  case 4:
    mdj_auto_loop(d, SIZES9[random12(seed, 8)]);
    break;
  case 5:
  case 6:
    mdj_loop_halve(d);
    break;
  case 7:
    mdj_loop_double(d);
    break;
  case 8:
    mdj_beat_loop(d);
    break;
  case 9:
    mdj_beat_loop_size(d, one);
    break;
  case 10:
    mdj_hot_press(d, (int)random12(seed, 8), 0);
    break;
  case 11:
    mdj_mem_call(d, one);
    break;
  case 12:
    mdj_reloop(d);
    break;
  case 13:
    mdj_beat_jump(d, one * (1 << random12(seed, 5)));
    break;
  case 14:
    d->quantize = !d->quantize;
    break;
  case 15:
    d->quantize_beat = (int)random12(seed, 4);
    break;
  case 16:
    mdj_reverse(d, !d->reverse);
    break;
  default:
    if (random12(seed, 2))
      mdj_play_pause(d);
    else
      mdj_deck_search(d, RATE + random12(seed, 30) * RATE);
  }
}

static void part12(void) {
  mdj_deck_t d;
  memset(&d, 0, sizeof d);
  printf(
      "[12] LOOP OUT: a loop that is music, and in time; and no loop shorter than a CDJ's shortest, 294 frames at 44.1 kHz\n");
  static const char *const values[4] = {"1 beat", "1/2", "1/4", "1/8"};
  for (int v = 0; v < 4; v++) {
    const count12_t c = around12(&d, v);
    CHECK(
        c.presses == 56 << v && c.begins == c.presses && c.a_beat == c.presses && c.heard == c.presses,
        "QUANTIZE BEAT VALUE %s: LOOP OUT at the place in the beat where the in-point belongs, which is at it or up to half a part before it, %d times: the loop begins at the in-point (%d), is a beat long (%d) and heard (%d)",
        values[v], c.presses, c.begins, c.a_beat, c.heard);
    running12_t r;
    memset(&r, 0, sizeof r);
    for (int bpm = 90; bpm <= 174; bpm += 84) {
      static const uint32_t early[4] = {0, 44, 441, 882};
      for (int e = 0; e < 4; e++)
        running12(&d, bpm, v, early[e], &r);
      running12(&d, bpm, v, (uint32_t)(RATE * 60 / bpm) / (2u << v) - 2, &r);
    }
    CHECK(
        r.presses == 320 && r.begins == 320 && r.in_time == 320 && r.in_phase == 320,
        "... pressed on a deck that is paused anywhere in a loop of the stick, whose in-point stands 0 to 20 ms or half a part before its beat, %d times: as many such parts long as the press lies after that beat (%d), from the same in-point (%d), and in phase (%d)",
        r.presses, r.in_time, r.begins, r.in_phase);
  }
  int last = 0, right = 0;
  uneven12(&d, 1, 0);
  /* as far beside their beats as they can be */
  const uint32_t first = beats9[20].frame, next = beats9[21].frame, begins = first - 11456, pressed = next + 11456;
  d.loop_in = begins;
  mdj_clock_seek(&d.clk, pressed);
  mdj_loop_out(&d);
  play9(&d, 3000, &last);
  const int64_t slip = off9(mdj_pos(&d), (int64_t)pressed + 3000, next - first);
  CHECK(
      d.loop_active && d.loop_in == begins && d.loop_out - begins == next - first && slip <= 30 && slip >= -30,
      "a beat grid of uneven beats: a loop from one to the next, 480 ms, the playhead 520 ms past its end: it runs, in phase");
  uneven12(&d, beats9[CUT12].frame, 0);
  mdj_loop_in(&d);
  mdj_clock_seek(&d.clk, beats9[CUT12 + 1].frame);
  mdj_loop_out(&d);
  CHECK(
      d.loop_in == beats9[CUT12].frame && d.loop_out - d.loop_in == RATE / 2,
      "where such a grid has a beat of 300 ms, LOOP IN on it and LOOP OUT on the next: a loop of 500 ms, a beat of its tempo");
  const how9_t h = {128, 44100, 65536, 0, 0, 0}, slow = {62, 44100, 65536, 0, 0, 0}, h48 = {128, 48000, 65536, 0, 0, 0};
  const uint32_t beat = 44100 * 60 / 128;
  /* 294: a CDJ's shortest; 3,724: its shortest by hand on record */
  static const uint32_t first_time[9] = {1, 2, 293, 294, 319, 320, 1000, 3724, 30000};
  right = by_hand_at12(&d, &h, 1, 0, first_time, 9) + by_hand_at12(&d, &slow, 1, 0, first_time, 9) +
          by_hand_at12(&d, &h48, 1, 0, first_time, 9);
  const int no_grid = by_hand_at12(&d, &h, 0, 0, first_time, 9);
  CHECK(
      right == 27 && no_grid == 9,
      "without QUANTIZE, LOOP IN and then LOOP OUT: what was pressed, 84 ms at 62 BPM too, and a beat for less than the shortest loop there is (%d of 27); the same with QUANTIZE on a track without a beat grid (%d of 9)",
      right, no_grid);
  /* 1/8 beat at 128, 90 and 62 BPM: 2,583, 3,675 and 5,334 */
  static const uint32_t once_more[9] = {1, 294, 441, 2582, 2583, 3674, 3675, 5333, 5334};
  right = by_hand_at12(&d, &h, 1, 1, once_more, 9) + by_hand_at12(&d, &slow, 1, 1, once_more, 9) +
          by_hand_at12(&d, &h48, 1, 1, once_more, 9);
  const int runs_no_grid = by_hand_at12(&d, &h, 0, 1, once_more, 9);
  CHECK(
      right == 27 && runs_no_grid == 9,
      "... LOOP OUT once more, the deck paused in that loop: less than 1/8 beat after it came round a beat, and no hum, later what was pressed (%d of 27); the same without a beat grid (%d of 9)",
      right, runs_no_grid);
  deck9(&d, &h, 15 * beat);
  d.hot[0] = 20 * beat - 44; /* rekordbox has whole milliseconds */
  d.hot_out[0] = 24 * beat - 44;
  hot_now(&d, 0);
  play9(&d, 44 + 6000, &last);
  paused_loop_out(&d);
  const int heard = swing12(&d, 2048) > HEARD12;
  CHECK(
      d.loop_active && d.loop_in == 20 * beat - 44 && d.loop_out == d.loop_in + beat && heard,
      "a hot loop of the stick a millisecond before its beat, called, paused 6,000 frames after that beat, LOOP OUT: a beat long, and heard (it was 44 frames)");
  static const uint32_t lengths[4] = {1, 2, 88, 293};
  int runs = 0;
  for (int i = 0; i < 4; i++)
    for (int way = 0; way < 3; way++)
      runs += stored12(&d, 44100, lengths[i], way) + stored12(&d, 48000, lengths[i], way);
  CHECK(
      runs == 24,
      "loops of 1, 2, 88 and 293 frames on the stick, as a hot loop, called, and marked active, at 44.1 and 48 kHz: played at the shortest length, the stick's own left as they are (%d of 24)",
      runs);
  static const uint32_t ends_at[4] = {333, 459, 322, 475}; /* 1/128, 1/64, 1/64 and 1/32 beat */
  static const int tempos[4] = {62, 90, 128, 174};
  int stops = 0, grows = 0;
  for (int t = 0; t < 4; t++) {
    const how9_t at_tempo = {tempos[t], 44100, 65536, 0, 0, 0};
    deck9(&d, &at_tempo, 20 * beat);
    mdj_auto_loop(&d, 1);
    for (int i = 0; i < 12; i++)
      mdj_loop_halve(&d);
    stops += d.loop_active && d.loop_out - d.loop_in == ends_at[t];
    int longer = 1;
    for (int i = 0; i < 40; i++) {
      const uint32_t was = d.loop_out;
      mdj_loop_double(&d);
      longer &= d.loop_out >= was && d.loop_out <= MDJ_POS_MAX;
    }
    grows += longer;
  }
  CHECK(
      stops == 4,
      "a loop of a beat halved 12 times, at 62, 90, 128 and 174 BPM: it stops at the last half that is not too short (%d of 4)",
      stops);
  CHECK(grows == 4,
        "and doubled 40 times: never shorter for it, and never longer than a place in a track can say (%d of 4)",
        grows);
  uint32_t seed = 105;
  int on = 0, too_short = 0;
  deck9(&d, &h, 5 * RATE);
  for (int n = 0; n < 8; n++) {
    d.hot[n] = 6 * RATE + (uint32_t)n * 2 * RATE;
    d.hot_out[n] = d.hot[n] + (n & 1 ? random12(&seed, 400) : random12(&seed, 60000));
    d.mem_in[n] = d.hot[n] + RATE;
    d.mem_out[n] = d.mem_in[n] + (n & 1 ? random12(&seed, 60000) : random12(&seed, 400));
    d.mem_active[n] = n < 4;
  }
  d.mem_n = 8;
  for (int i = 0; i < 20000; i++) {
    press12(&d, &seed);
    play9(&d, 1 + random12(&seed, 256), &last);
    if (!d.loop_active || d.loop_out == MDJ_NOCUE || d.loop_out <= d.loop_in)
      continue;
    on++;
    too_short += d.loop_out - d.loop_in < 294;
  }
  CHECK(
      on > 5000 && !too_short,
      "20,000 random presses of LOOP IN, OUT, 1/2X, 2X, the loops' and the hot cues' buttons, CALL, BEAT JUMP, QUANTIZE and its beat value, REV and PLAY: a loop on after %d, too short after %d",
      on, too_short);
  mdj_deck_free(&d);
}

/* ---- [13] (release A65) ---- */
/* a block at the track's start, under a hand that still pulls (`pulls`): how many of its samples are not silent? */
static int loud13(mdj_deck_t *d, int pulls) {
  static int16_t out[256 * 2];
  int loud = 0;
  for (int i = 0; i < 6 && pulls; i++)
    mdj_jog(d, -12, 1000, 1);
  mdj_deck_render(d, out, 256);
  for (int i = 0; i < 512; i++)
    loud += out[i] != 0;
  return loud;
}

/* backwards, the last frame of a block can go past the track's start: the place that everybody asks for stays in it.
 * And the clock would give the first frame once more in each block: a buzz, where the track begins loud */
static void part13(void) {
  static const char *const HOW[3] = {"SEARCH back", "REV", "a platter pulled back"};
  static mdj_deck_t d;
  static int16_t out[256 * 2];
  printf("[13] back at the track's very start: frame 1, silent, and a loop set at that moment is one\n");
  for (int how = 0; how < 3; how++) {
    int outside = 0, loud = 0, loops = 0, turned = 0, tried = 0;
    /* (from few places does a block end past the start: with SEARCH and with REV from 4 of these) */
    for (uint32_t from = 2000; from < 3200; from++) {
      const how9_t h = {120, 44100, 70000, 0, how == 1, 0};
      deck9(&d, &h, from);
      if (how == 0)
        mdj_search(&d, -1);
      for (int block = 0; block < 60 && d.clk.pos >= (int64_t)2 << 32; block++) {
        for (int i = 0; i < 6 && how == 2; i++)
          mdj_jog(&d, -12, 1000, 1);
        mdj_deck_render(&d, out, 256);
        outside += mdj_pos(&d) < 1 || mdj_pos(&d) > from;
      }
      /* (the first of them can begin with the last frame before the start) */
      loud13(&d, how == 2);
      for (int block = 0; block < 4; block++)
        loud += loud13(&d, how == 2);
      mdj_auto_loop_key(&d, 1);
      loops += mdj_deck_loops(&d) && d.loop_in == 1 && d.loop_out == 1 + RATE / 2;
      turned += loud13(&d, 0) > 400 && mdj_pos(&d) > RATE / 4;
      tried++;
    }
    CHECK(
        !outside && loops == tried,
        "%s, from %d places: the deck is in the track after every block (%d not); AUTO LOOP as it arrives: a loop from "
        "frame 1 (%d of %d)",
        HOW[how], tried, outside, loops, tried);
    CHECK(!loud && turned == tried,
          "... held there it is silent (%d samples are not); and that loop runs backwards, from its end (%d)", loud,
          turned);
  }
  mdj_deck_free(&d);
}

/* ---- [14] (release A65) ---- */
/* SLIP on, playing from 8 s on, a loop of 4 beats for 3 s */
static void slips14(mdj_deck_t *d, int loops) {
  const how9_t h = {120, 44100, 65536, 1, 0, 0};
  deck9(d, &h, 8 * RATE);
  d->quantize = 0;
  d->cue = 5 * RATE;
  run(d, RATE);
  if (loops)
    mdj_auto_loop_key(d, 4);
  run(d, 3 * RATE);
}

/* 2 s on a loop of 4 beats, and 3 s later out of it: where is the deck then? */
static uint32_t probe14(mdj_deck_t *d) {
  run(d, 2 * RATE);
  mdj_auto_loop_key(d, 4);
  run(d, 3 * RATE);
  mdj_loop_exit(d);
  return mdj_pos(d);
}

static void part14(void) {
  static mdj_deck_t d;
  printf("[14] what ends a slip, as on a CDJ\n");
  /* the old line would be 2 s further on than the deck in a loop, and the new one is where the last start put it */
  for (int from_the_loop = 0; from_the_loop < 2; from_the_loop++) {
    slips14(&d, 1);
    if (!from_the_loop) /* (the loop has moved it) */
      d.cue = 5 * RATE;
    const uint32_t cue = d.cue;
    const int blinks = d.slipping;
    mdj_cue_press(&d);
    mdj_cue_release(&d);
    run(&d, 2 * RATE);
    const int steady = !d.slipping && !d.clk.playing && d.loop_active == from_the_loop;
    mdj_play_pause(&d);
    run(&d, RATE);
    const int again = d.slipping == from_the_loop;
    if (from_the_loop)
      mdj_loop_exit(&d);
    const uint32_t line = cue + RATE, at = probe14(&d);
    CHECK(blinks && steady && again && at == line + 5 * RATE,
          "a loop, CUE on %s: the slip is over; PLAY, %sanother loop and out of it: %.3f s after the CUE point (6.000)",
          from_the_loop ? "its start" : "a point elsewhere", from_the_loop ? "out of this one, which runs on, " : "",
          (double)(at - cue) / RATE);
  }
  slips14(&d, 1);
  mdj_deck_search(&d, 1);
  run(&d, RATE);
  const int over = !d.slipping && !d.loop_active;
  uint32_t at = probe14(&d);
  CHECK(
      over && at == 1 + 6 * RATE,
      "a loop, TRACK SEARCH back: the loop is over and the slip too; another loop and out of it: %.3f s from the start "
      "(6.000)",
      (double)(at - 1) / RATE);
  /* the same out of a slip pause, which a CDJ leaves for good with either key */
  for (int search = 0; search < 2; search++) {
    slips14(&d, 0);
    d.vinyl = 1;
    mdj_play_pause(&d);
    run(&d, RATE);
    const int pause = d.slip_paused && d.slipping;
    const uint32_t from = search ? 1 : mdj_pos(&d);
    if (search)
      mdj_deck_search(&d, 1);
    else {
      mdj_cue_press(&d);
      run(&d, RATE / 4);
      mdj_cue_release(&d);
    }
    run(&d, RATE);
    const int none = !d.slipping && !d.slip_paused && !d.clk.playing && mdj_pos(&d) == from,
              its_point = search || d.cue == from;
    mdj_play_pause(&d);
    at = probe14(&d);
    CHECK(pause && none && at == from + 5 * RATE && its_point,
          "SLIP PAUSE, %s: the slip is over; PLAY from there, a loop and out of it: %.3f s further on (5.000)",
          search ? "TRACK SEARCH back" : "CUE, which sets its point there", (double)(at - from) / RATE);
  }
  slips14(&d, 1);
  const uint32_t in = d.loop_in, out = d.loop_out;
  mdj_loop_in(&d);
  run(&d, RATE);
  const int stays = d.loop_in == in && d.loop_out == out && d.loop_active && d.slipping;
  mdj_loop_exit(&d);
  CHECK(stays && mdj_pos(&d) == 13 * RATE,
        "a loop, LOOP IN: it runs on as it was; out of it: the track where it would have been (%.3f s, 13.000)",
        (double)mdj_pos(&d) / RATE);
  slips14(&d, 0);
  d.loop_in = 30 * RATE;
  d.loop_out = MDJ_NOCUE;
  mdj_loop_out(&d);
  run(&d, 2 * RATE);
  const int nothing = !d.loop_active && !d.slipping && d.loop_out == MDJ_NOCUE;
  at = probe14(&d);
  CHECK(nothing && at == 19 * RATE,
        "LOOP OUT for a loop that begins 36 beats ahead: nothing, and no slip (%.3f s, 19.000)", (double)at / RATE);
  for (int paused = 0; paused < 2; paused++) {
    slips14(&d, 0);
    d.vinyl = 1;
    d.hot[0] = S9 * RATE - RATE;
    if (paused)
      mdj_play_pause(&d);
    mdj_hot_press(&d, 0, 0);
    run(&d, RATE / 2);
    const int plays = d.clk.playing && d.slipping;
    run(&d, RATE * 5 / 2);
    const int went_on = !d.clk.ended && d.clk.playing && !d.slipping;
    at = mdj_pos(&d);
    mdj_hot_release(&d, 0);
    CHECK(
        plays && went_on && at == 15 * RATE && d.clk.playing,
        "%sa hot cue 1 s before the track's end, held for 3 s: from the end on the track is back (%.3f s, 15.000), and "
        "it has not ended",
        paused ? "SLIP PAUSE, " : "", (double)at / RATE);
  }
  /* (nobody has asked a CDJ this one) */
  slips14(&d, 0);
  d.vinyl = 1;
  mdj_deck_search(&d, (S9 - 6) * RATE);
  int thrown_back = 0;
  for (int i = 0; i < 1000; i++) {
    const uint32_t was = mdj_pos(&d);
    mdj_jog(&d, 140, 2000, 1);
    run(&d, 88);
    thrown_back += mdj_pos(&d) + RATE < was;
  }
  mdj_jog(&d, 0, 2000, 0);
  run(&d, 2 * RATE);
  at = mdj_pos(&d);
  CHECK(thrown_back && !d.clk.ended && d.clk.playing && at == (S9 - 4) * RATE + 1000 * 88,
        "a hand that pushes the record on to the track's end: from there on back where the track would have been (%d), "
        "and let go it is there too (%.3f s, %.3f)",
        thrown_back, (double)at / RATE, (double)((S9 - 4) * RATE + 1000 * 88) / RATE);
  mdj_deck_free(&d);
}

int main(void) {
  uint32_t F = RATE * 20;
  int16_t *src = malloc((size_t)F * 4);
  for (uint32_t i = 0; i < F; i++) {
    src[2 * i] = (int16_t)((i / 8) & 0x7fff);
    src[2 * i + 1] = src[2 * i];
  }
  static mdj_beat_t b[64];
  uint32_t BL = (uint32_t)((uint64_t)RATE * 6000 / 12800);
  for (int i = 0; i < 64; i++) {
    b[i].frame = (uint32_t)i * BL;
    b[i].bpm100 = 12800;
    b[i].beat = (uint8_t)(i % 4 + 1);
  }
  mdj_grid_t g = {b, 64};
  mdj_deck_t d;
  printf("[1] CUE held, then PLAY (TRANSPORT-1)\n");
  mdj_deck_init(&d, src, F, RATE, g);
  mdj_clock_seek(&d.clk, 3 * BL);
  mdj_cue_press(&d);
  run(&d, RATE / 2);
  uint32_t p1 = mdj_pos(&d);
  mdj_play_pause(&d);
  CHECK(d.clk.playing, "paused, CUE held (the preview), PLAY: it keeps playing (playing %d)", d.clk.playing);
  run(&d, RATE / 4);
  mdj_cue_release(&d);
  CHECK(d.clk.playing && mdj_pos(&d) > p1,
        "CUE let go after PLAY: still playing, not back at the cue (pos %u > %u, cue %u)", mdj_pos(&d), p1, d.cue);
  run(&d, RATE / 4);
  CHECK(d.clk.playing && mdj_pos(&d) > p1 + RATE / 2 - 64, "plays on: pos %u", mdj_pos(&d));
  mdj_cue_press(&d);
  CHECK(!d.clk.playing && mdj_pos(&d) == d.cue, "CUE while playing: back cue, paused (as before)");
  mdj_cue_release(&d);
  mdj_cue_press(&d);
  run(&d, RATE / 2);
  mdj_cue_release(&d);
  CHECK(!d.clk.playing && mdj_pos(&d) == d.cue, "CUE held alone, then let go: back at the cue, paused (as before)");
  mdj_play_pause(&d);
  run(&d, RATE / 2);
  mdj_cue_press(&d);
  mdj_play_pause(&d);
  run(&d, RATE / 4);
  mdj_cue_release(&d);
  CHECK(d.clk.playing && mdj_pos(&d) >= d.cue + RATE / 4 - 64,
        "back cue, PLAY while CUE is still held, CUE let go: playing on from the cue (pos %u, cue %u)", mdj_pos(&d),
        d.cue);
  mdj_cue_press(&d);
  mdj_cue_release(&d);
  mdj_cue_press(&d);
  run(&d, RATE / 4);
  mdj_play_pause(&d);
  mdj_play_pause(&d);
  uint32_t p2 = mdj_pos(&d);
  mdj_cue_release(&d);
  CHECK(!d.clk.playing && mdj_pos(&d) == p2,
        "PLAY twice during the preview: the second pauses, and CUE let go leaves it there (pos %u, cue %u)",
        mdj_pos(&d), d.cue);
  mdj_deck_free(&d);
  mdj_deck_init(&d, src, F, RATE, g);
  mdj_clock_seek(&d.clk, 3 * BL);
  mdj_slip_set(&d, 1);
  mdj_play_pause(&d);
  run(&d, RATE / 2);
  mdj_play_pause(&d);
  run(&d, RATE / 2);
  CHECK(d.slip_paused && d.slipping, "SLIP on, PLAY and PLAY: SLIP PAUSE (the shadow runs on)");
  mdj_cue_press(&d);
  run(&d, RATE / 4);
  mdj_play_pause(&d);
  mdj_cue_release(&d);
  run(&d, RATE / 4);
  uint32_t p3 = mdj_pos(&d);
  CHECK(
      d.clk.playing && !d.slip_paused && !d.slipping,
      "a preview from SLIP PAUSE, PLAY, CUE let go: playing on from the preview, the pause over (playing %d, slip paused %d, slipping %d)",
      d.clk.playing, d.slip_paused, d.slipping);
  mdj_play_pause(&d);
  CHECK(!d.clk.playing && mdj_pos(&d) >= p3 && mdj_pos(&d) < p3 + 64,
        "the next PLAY pauses where it is, no jump to a stale shadow (pos %u, was %u)", mdj_pos(&d), p3);
  mdj_deck_free(&d);

  printf("[2] SLIP from a paused deck (TRANSPORT-5, M3): SLIP on, the deck paused at beat 8, each held or left 1 s\n");
#define FRESH()                         \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 0;                     \
    mdj_clock_seek(&d.clk, 8 * BL);     \
    mdj_slip_set(&d, 1);                \
  } while (0)
  /* a hot cue held 0.5 s and let go: its button is PLAY for the track as well, as on a CDJ (FINDINGS Addendum 107
   * §3d) */
  FRESH();
  d.hot[0] = 2 * BL;
  mdj_hot_press(&d, 0, 0);
  int s0 = d.slipping;
  run(&d, RATE / 2);
  const uint32_t in_cue = mdj_pos(&d);
  mdj_hot_release(&d, 0);
  run(&d, RATE / 4);
  CHECK(
      s0 && in_cue == 2 * BL + RATE / 2 && !d.slipping && d.clk.playing && mdj_pos(&d) == 8 * BL + RATE * 3 / 4,
      "a hot cue held 0.5 s, let go, 0.25 s on: the music goes on from the paused beat 8, as if PLAY had been pressed there with the button (beat %.2f; %.2f expected)",
      (double)mdj_pos(&d) / BL, (8 * BL + RATE * 3 / 4.0) / BL);
  /* the hand on the platter, still, 2 s, then off: the paused deck stays where the hand left it (it moved on by the 2 s
   * before) */
  FRESH();
  uint32_t p = mdj_pos(&d);
  hold_still(&d, 2 * RATE);
  int s1 = d.slipping;
  mdj_jog(&d, 0, 2000, 0);
  run(&d, RATE / 4);
  CHECK(
      !s1 && !d.slipping && !d.clk.playing && mdj_pos(&d) == p && shadow(&d) == p,
      "VINYL: the hand on the paused platter 2 s, still, then off: still paused at beat %.2f (was %.2f), no slip, the shadow on it",
      (double)mdj_pos(&d) / BL, (double)p / BL);
  /* LOOP IN / OUT, AUTO LOOP, RELOOP and REV while paused: no slip, the shadow stays on the paused clock; PLAY then
   * plays the loop (or backwards) */
  FRESH();
  mdj_loop_in(&d);
  mdj_clock_seek(&d.clk, 10 * BL);
  mdj_loop_out(&d);
  int sl = d.slipping;
  run(&d, RATE);
  uint32_t sh = shadow(&d), pc = mdj_pos(&d);
  CHECK(d.loop_active && !sl && !d.slipping && sh == pc,
        "LOOP IN at beat 8, LOOP OUT at 10, paused: the loop set, no slip, the shadow on the clock after 1 s (%u = %u)",
        sh, pc);
  mdj_play_pause(&d);
  run(&d, 3 * BL);
  CHECK(d.clk.playing && d.loop_active && mdj_pos(&d) >= 8 * BL && mdj_pos(&d) < 10 * BL,
        "PLAY: it plays the loop (beat %.2f)", (double)mdj_pos(&d) / BL);
  mdj_loop_exit(&d);
  {
    uint32_t q = mdj_pos(&d);
    run(&d, BL / 4);
    CHECK(!d.loop_active && mdj_pos(&d) > q && mdj_pos(&d) < q + BL / 4 + 300,
          "LOOP EXIT: plays on out of the loop from where it was (beat %.2f), no jump by the paused time",
          (double)mdj_pos(&d) / BL);
  }
  FRESH();
  mdj_auto_loop(&d, 4);
  sl = d.slipping;
  run(&d, RATE);
  sh = shadow(&d);
  pc = mdj_pos(&d);
  CHECK(d.loop_active && !sl && !d.slipping && sh == pc && pc == 8 * BL,
        "AUTO LOOP 4 while paused: the loop set, no slip, the shadow on the paused clock after 1 s");
  FRESH();
  d.loop_in = 4 * BL;
  d.loop_out = 6 * BL;
  mdj_reloop(&d);
  sl = d.slipping;
  run(&d, RATE);
  sh = shadow(&d);
  pc = mdj_pos(&d);
  CHECK(d.loop_active && !sl && !d.slipping && sh == pc && pc == 4 * BL,
        "RELOOP while paused: at the loop's in-point, looping, no slip, the shadow on the paused clock after 1 s");
  FRESH();
  mdj_reverse(&d, 1);
  sl = d.slipping;
  run(&d, RATE);
  sh = shadow(&d);
  pc = mdj_pos(&d);
  CHECK(d.reverse && !sl && !d.slipping && sh == pc && pc == 8 * BL,
        "REV while paused: reverse on, no slip, the shadow on the paused clock after 1 s");
  mdj_play_pause(&d);
  run(&d, BL);
  mdj_reverse(&d, 0);
  run(&d, BL / 4);
  CHECK(
      !d.reverse && d.clk.playing && mdj_pos(&d) > 9 * BL + BL / 4 - 300 && mdj_pos(&d) < 9 * BL + BL / 4 + 300,
      "PLAY: a beat backwards, REV off: where the track would have been since the PLAY (beat %.2f, 9.25 expected; 7.25, forward from there, until test player 5: a REV set on a plain pause slips from the PLAY on, FINDINGS Addendum 76 §3, DECISIONS Q121), no jump by the paused second (10.25)",
      (double)mdj_pos(&d) / BL);
  printf("    ... from a running clock and in SLIP PAUSE, each slips as before\n");
  FRESH();
  d.clk.playing = 1;
  d.hot[0] = 2 * BL;
  mdj_hot_press(&d, 0, 0);
  s0 = d.slipping;
  run(&d, RATE / 2);
  mdj_hot_release(&d, 0);
  CHECK(s0 && !d.slipping && mdj_pos(&d) > 8 * BL + RATE / 2 - 300 && mdj_pos(&d) < 8 * BL + RATE / 2 + 300,
        "playing: a hot cue held 0.5 s slips, and its release lands where the track would have been (beat %.2f)",
        (double)mdj_pos(&d) / BL);
  FRESH();
  d.clk.playing = 1;
  mdj_jog(&d, 0, 2000, 1);
  s1 = d.slipping;
  mdj_jog(&d, 0, 2000, 0);
  CHECK(s1, "playing: a hand on the platter slips");
  FRESH();
  d.clk.playing = 1;
  mdj_loop_in(&d);
  run(&d, BL);
  mdj_loop_out(&d);
  CHECK(d.slipping, "playing: LOOP OUT slips");
  FRESH();
  d.clk.playing = 1;
  mdj_auto_loop(&d, 4);
  CHECK(d.slipping, "playing: AUTO LOOP slips");
  FRESH();
  d.clk.playing = 1;
  d.loop_in = 4 * BL;
  d.loop_out = 6 * BL;
  mdj_reloop(&d);
  CHECK(d.slipping, "playing: RELOOP slips");
  FRESH();
  d.clk.playing = 1;
  mdj_reverse(&d, 1);
  CHECK(d.slipping, "playing: REV slips");
  FRESH();
  d.clk.playing = 1;
  run(&d, BL);
  mdj_play_pause(&d);
  CHECK(d.slip_paused && d.slipping, "SLIP PAUSE: the shadow runs on");
  d.hot[0] = 2 * BL;
  mdj_hot_press(&d, 0, 0);
  run(&d, RATE / 4);
  CHECK(d.slipping && d.clk.playing, "... a hot cue held in SLIP PAUSE plays and slips");
  mdj_hot_release(&d, 0);
  CHECK(d.clk.playing && !d.slip_paused && !d.slipping && mdj_pos(&d) == 9 * BL + RATE / 4,
        "... let go: the track plays on, where it would have been (beat %.2f)", (double)mdj_pos(&d) / BL);
  mdj_play_pause(&d);
  mdj_jog(&d, 0, 2000, 1);
  CHECK(d.slipping, "... a hand on the platter in SLIP PAUSE: slipping");
  mdj_jog(&d, 0, 2000, 0);

  printf(
      "[3] AUTO LOOP with QUANTIZE pressed before the beat (TRANSPORT-3, M2): the in-point on the beat ahead is played into, in phase\n");
#define AT(x100) ((uint32_t)((uint64_t)BL * (x100) / 100)) /* a position in hundredths of a beat */
#define FRESH3(x100, play)              \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 1;                     \
    mdj_clock_seek(&d.clk, AT(x100));   \
    d.clk.playing = (play);             \
  } while (0)
  {
    uint32_t q0, R;
    FRESH3(760, 1);
    q0 = mdj_pos(&d);
    mdj_auto_loop(&d, 4);
    CHECK(d.loop_active && d.loop_in == 8 * BL && d.loop_out == 12 * BL && mdj_pos(&d) == q0,
          "playing 0.4 beat before beat 8, AUTO LOOP 4: the loop 8..12, the playhead where it was");
    run(&d, 256);
    CHECK(mdj_pos(&d) == q0 + 256,
          "a period later it has played on, %u frames (it jumped %u frames to the in-point before: 188 ms)",
          mdj_pos(&d) - q0, 8 * BL - q0);
    R = 8 * BL - q0 + BL;
    run(&d, R - 256);
    CHECK(d.loop_active && mdj_pos(&d) == 9 * BL,
          "into the loop on its own: at beat %.3f after the 0.4 beat and one more, frame for frame (the beat in phase)",
          (double)mdj_pos(&d) / BL);
    run(&d, 4 * BL);
    R += 4 * BL;
    CHECK(d.loop_active && mdj_pos(&d) == looped(q0, R, 8 * BL, 12 * BL) && mdj_pos(&d) == 9 * BL,
          "four beats on: round the loop once, at beat %.3f again", (double)mdj_pos(&d) / BL);
    static const int sz[2] = {-8, -4};
    static const char *szn[2] = {"1/8", "1/4"};
    for (int i = 0; i < 2; i++) {
      FRESH3(760, 1);
      q0 = mdj_pos(&d);
      mdj_auto_loop(&d, sz[i]);
      uint32_t in = d.loop_in, out = d.loop_out;
      run(&d, 256);
      CHECK(
          d.loop_active && mdj_pos(&d) == q0 + 256,
          "%s beat (%u frames), pressed 0.4 beat (%u frames) before beat 8: kept and played on towards it (it was dropped as a relocation: the press did nothing)",
          szn[i], out - in, in - q0);
      R = in - q0 + 3 * (out - in) + 100;
      run(&d, R - 256);
      CHECK(d.loop_active && mdj_pos(&d) == looped(q0, R, in, out) && mdj_pos(&d) >= in && mdj_pos(&d) < out,
            "... and looping it, three times round (frame %u of %u..%u)", mdj_pos(&d), in, out);
    }
    FRESH3(781, 1);
    q0 = mdj_pos(&d);
    mdj_auto_loop(&d, -2);
    run(&d, 256);
    CHECK(d.loop_active && d.loop_in == 8 * BL && mdj_pos(&d) == q0 + 256,
          "1/2 beat pressed 0.19 beat before beat 8: played on (it jumped %u frames ahead)", 8 * BL - q0);
    FRESH3(810, 1);
    q0 = mdj_pos(&d);
    mdj_auto_loop(&d, 4);
    run(&d, 256);
    CHECK(d.loop_active && d.loop_in == 8 * BL && mdj_pos(&d) == q0 + 256,
          "pressed 0.1 beat after beat 8: the loop from beat 8, the playhead inside it, playing on (as before)");
    FRESH3(760, 0);
    q0 = mdj_pos(&d);
    mdj_auto_loop(&d, 4);
    run(&d, 4096);
    CHECK(
        d.loop_active && !d.clk.playing && mdj_pos(&d) == q0,
        "paused 0.4 beat before beat 8, AUTO LOOP 4: the paused deck stays where it is (it was moved to the in-point)");
    mdj_play_pause(&d);
    run(&d, 8 * BL - q0 + BL);
    CHECK(d.loop_active && mdj_pos(&d) == 9 * BL, "PLAY: it plays into the loop (beat %.3f)", (double)mdj_pos(&d) / BL);
    FRESH3(760, 0);
    mdj_auto_loop(&d, 4);
    mdj_beat_jump(&d, 4);
    const uint32_t j = mdj_pos(&d);
    mdj_play_pause(&d);
    run(&d, BL + BL / 2);
    CHECK(
        d.loop_active && d.loop_in == 12 * BL && d.loop_out == 16 * BL && j == 11 * BL &&
            mdj_pos(&d) == 12 * BL + BL / 2,
        "BEAT JUMP +4 on a paused deck whose loop waits: the loop moved to 12..16, the playhead to beat 11; PLAY: into it (beat %.3f)",
        (double)mdj_pos(&d) / BL);
    FRESH3(760, 1);
    q0 = mdj_pos(&d);
    mdj_auto_loop(&d, 4);
    run(&d, 256);
    mdj_beat_jump(&d, 4);
    run(&d, 8 * BL - q0 - 256 + 5 * BL);
    CHECK(
        d.loop_active && d.loop_in == 12 * BL && d.loop_out == 16 * BL && mdj_pos(&d) == 13 * BL,
        "... on a playing one: both on beat 8, where the loop would have begun (DECISIONS Q310); five beats later once round it (beat %.3f)",
        (double)mdj_pos(&d) / BL);
    FRESH3(760, 1);
    mdj_auto_loop(&d, 4);
    run(&d, 256);
    mdj_deck_seek(&d, AT(770));
    uint32_t s7 = mdj_pos(&d);
    run(&d, 256);
    CHECK(
        d.loop_active && d.loop_in == 8 * BL && mdj_pos(&d) == s7 + 256,
        "a seek to 0.3 beat before the waiting in-point (PLAY in phase with SYNC moves the playhead so, up to half a beat): still waiting, %u frames on (ended by the relocation, the wait gave way to the render's pull: %u frames to the in-point)",
        mdj_pos(&d) - s7, 8 * BL - s7);
    run(&d, 8 * BL - s7 + BL - 256);
    CHECK(d.loop_active && mdj_pos(&d) == 9 * BL, "... and into the loop, in phase (beat %.3f)",
          (double)mdj_pos(&d) / BL);
    FRESH3(760, 1);
    q0 = mdj_pos(&d);
    mdj_loop_in(&d);
    mdj_loop_out(&d);
    run(&d, 256);
    CHECK(
        d.loop_active && d.loop_in == 8 * BL && d.loop_out == 9 * BL && mdj_pos(&d) == q0 + 256,
        "LOOP IN 0.4 beat before beat 8 (on beat 8), LOOP OUT at once: a beat's loop 8..9 that waits for the playhead");
    FRESH3(760, 1);
    q0 = mdj_pos(&d);
    mdj_slip_set(&d, 1);
    mdj_auto_loop(&d, 4);
    R = 8 * BL - q0 + 6 * BL;
    run(&d, R);
    mdj_loop_exit(&d);
    CHECK(
        !d.loop_active && !d.slipping && mdj_pos(&d) == q0 + R,
        "SLIP on: pressed 0.4 beat early, six beats in the loop, LOOP EXIT: where the track would have been (%u = %u)",
        mdj_pos(&d), q0 + R);
    FRESH3(760, 1);
    d.quantize = 0;
    q0 = mdj_pos(&d);
    mdj_auto_loop(&d, 4);
    run(&d, 256);
    CHECK(d.loop_in == q0 && mdj_pos(&d) == q0 + 256, "QUANTIZE off: the loop from the playhead, as before");
  }
#undef FRESH3

  printf(
      "[4] the jog on a paused deck (PLATTER-8, TRANSPORT-6): 1.8 s a platter turn (3840 counts), heard as a short scrub; CUE sets the cue there\n");
#define FRESH4(at)                      \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 0;                     \
    d.ticks_per_rev = 3840;             \
    mdj_clock_seek(&d.clk, (at));       \
  } while (0)
  {
    /* source frames a count: 20.674 */
    double fpt = (double)RATE * 6000.0 / (3333.0 * 3840.0);
    uint32_t P = 5 * RATE, want = P + (uint32_t)(384 * fpt + 0.5);
    long e1, e2;
    FRESH4(P);
    e1 = jogp(&d, 48, 8, 0);
    e2 = jogp(&d, 150, 0, 0);
    {
      static int16_t b[2205 * 2];
      mdj_deck_render(&d, b, 2205);
      int quiet = 1;
      for (int i = 0; i < 2205 * 2; i++)
        if (b[i])
          quiet = 0;
      CHECK(
          abs((int)mdj_pos(&d) - (int)want) <= 1 && !d.clk.playing && e1 > 0 && quiet,
          "VINYL, the platter turned by its side a tenth of a turn (384 counts in 96 ms): the playhead %+d frames (%.3f s; %+d expected), still paused, heard while it moved (%ld), silent after%s",
          (int)(mdj_pos(&d) - P), (mdj_pos(&d) - P) / (double)RATE, (int)(want - P), e1, quiet ? "" : " NOT");
    }
    (void)e2;
    {
      /* the scrub's edges */
      static int16_t b[88 * 2];
      FRESH4(P);
      int first = -1, last = 0, quiet = 0, i;
      for (i = 0; i < 400 && quiet < 1000; i++) {
        mdj_jog(&d, i < 48 ? 8 : 0, 2000, 0);
        mdj_deck_render(&d, b, 88);
        for (int k = 0; k < 88; k++) {
          int v = b[k * 2];
          if (first < 0 && v)
            first = abs(v);
          if (v) {
            last = abs(v);
            quiet = 0;
          } else if (first >= 0)
            quiet++;
        }
      }
      CHECK(
          first >= 0 && first <= 256 && last <= 64 && quiet >= 1000,
          "... out of the pause's silence and back without a click: the first sample %d, the last before the silence %d (the ramp at that frame is ~%d)",
          first, last, (int)((P / 8) & 0x7fff));
    }
    FRESH4(P);
    d.vinyl = 0;
    jogp(&d, 48, 8, 1);
    jogp(&d, 150, 0, 1);
    CHECK(
        mdj_pos(&d) == P && !d.clk.playing && d.stut_cue && !d.stut,
        "CDJ mode on its cue point (a fresh deck), the hand on the top: the turn ignored, the playhead where it was (%+d frames; test player 6g's fix round, DECISIONS Q249: \"Nothing, like the CDJ\")",
        (int)(mdj_pos(&d) - P));
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    jogp(&d, 48, 8, 1);
    jogp(&d, 150, 0, 1);
    CHECK(
        abs((int)mdj_pos(&d) - (int)want) <= 1 && !d.clk.playing,
        "... a SEARCH tap first (paused the CDJ's way there, P unchanged), then the same turn: the same place, in whole half-frame steps since test player 6g (DECISIONS Q245: no scrub, the pause loop follows; %+d frames)",
        (int)(mdj_pos(&d) - P));
    FRESH4(P);
    jogp(&d, 48, -8, 0);
    jogp(&d, 150, 0, 0);
    CHECK(abs((int)mdj_pos(&d) - (int)(2 * P - want)) <= 1, "turned back: %+d frames", (int)(mdj_pos(&d) - P));
    FRESH4(P);
    mdj_reverse(&d, 1);
    jogp(&d, 48, 8, 0);
    jogp(&d, 150, 0, 0);
    CHECK(abs((int)mdj_pos(&d) - (int)(2 * P - want)) <= 1,
          "REV on, turned forward: backwards, as the hand drives the track there (%+d frames)", (int)(mdj_pos(&d) - P));
    FRESH4(RATE / 20);
    jogp(&d, 8, -500, 0);
    jogp(&d, 200, 0, 0);
    CHECK(mdj_pos(&d) == 1 && !d.clk.playing,
          "0.05 s in, a full turn back (1.8 s): clamped at the track's start (frame %u)", mdj_pos(&d));
    FRESH4(F - 1000);
    jogp(&d, 8, 500, 0);
    jogp(&d, 200, 0, 0);
    CHECK(mdj_pos(&d) < F - 2 && mdj_pos(&d) >= F - 5 && !d.clk.playing && !d.clk.ended,
          "1000 frames before the end, a turn forward: clamped inside the track (%u of %u), no end of track, paused",
          mdj_pos(&d), F);
    FRESH4(P);
    jogp(&d, 48, 8, 0);
    jogp(&d, 150, 0, 0);
    uint32_t at = mdj_pos(&d);
    mdj_cue_press(&d);
    uint32_t c = d.cue;
    run(&d, RATE / 10);
    mdj_cue_release(&d);
    CHECK(c == at && mdj_pos(&d) == at && !d.clk.playing, "CUE: the cue there (%u), the preview, back to it, paused",
          c);
    FRESH4(P);
    jogp(&d, 1, 384, 0);
    mdj_cue_press(&d);
    c = d.cue;
    mdj_cue_release(&d);
    CHECK(abs((int)c - (int)want) <= 1,
          "CUE pressed while the scrub is still on its way: the cue where the counts put the playhead (%u; %u)", c,
          want);
    FRESH4(P);
    mdj_slip_set(&d, 1);
    int sl = 0;
    for (int i = 0; i < 48; i++) {
      jogp(&d, 1, 8, 0);
      sl |= d.slipping;
    }
    jogp(&d, 150, 0, 0);
    CHECK(!sl && !d.slipping && shadow(&d) == mdj_pos(&d) && abs((int)mdj_pos(&d) - (int)want) <= 1,
          "SLIP on, a plain pause: no slip, the shadow on the playhead");
    FRESH4(P);
    mdj_master_tempo(&d, 1);
    run(&d, RATE);
    /* (TDStretch's FIFOs and its sequences made, Addendum 76) */
    int64_t ib = d.kl.in_abs, il = d.kl.in_n, nq = d.kl.ob_n + ((int64_t)d.kl.nseq << 32);
    {
      static int16_t b[88 * 2];
      mdj_jog(&d, 8, 2000, 0);
      mdj_deck_render(&d, b, 88);
      int heard = 0;
      for (int k = 0; k < 88; k++)
        if (b[k * 2])
          heard = 1;
      jogp(&d, 47, 8, 0);
      jogp(&d, 20, 0, 0);
      /* (the stretcher looked at while the scrub is on) */
      int kept = d.kl.in_abs == ib && d.kl.in_n == il && d.kl.ob_n + ((int64_t)d.kl.nseq << 32) == nq;
      jogp(&d, 130, 0, 0);
      CHECK(
          heard && abs((int)mdj_pos(&d) - (int)want) <= 1 && kept,
          "MASTER TEMPO on: the first count heard at once (through the stretcher the first 30-50 ms were its silent look-ahead: %s), the playhead %+d frames, the stretcher left as it was meanwhile (not fed, not reset: %s)",
          heard ? "heard" : "silent", (int)(mdj_pos(&d) - P), kept ? "yes" : "no");
    }
    mdj_play_pause(&d);
    run(&d, RATE / 2);
    CHECK(d.clk.playing && mdj_pos(&d) > want + RATE / 2 - 4096 && mdj_pos(&d) < want + RATE / 2 + 4096,
          "... PLAY: playing on from there (%+d frames 0.5 s later)", (int)(mdj_pos(&d) - want));
    FRESH4(P);
    /* (the jog already turning a whole 60 ms block, the CDJ's movement check: it nudges from the first poll) */
    jogp(&d, 30, 8, 0);
    mdj_play_pause(&d);
    uint32_t pp = mdj_pos(&d);
    g_jexp = 0;
    jogp(&d, 10, 8, 0);
    int64_t jx = g_jexp >> 16;
    CHECK(
        d.clk.playing && d.nudge_q16 > 0 && jx > 880 && llabs((int64_t)mdj_pos(&d) - pp - jx) <= 1,
        "PLAY in the middle of it: playing on from the playhead, the jog nudging again (%+d frames in 20 ms, the nudge's %lld)",
        (int)(mdj_pos(&d) - pp), (long long)jx);
    FRESH4(P);
    jogp(&d, 10, 8, 0);
    uint32_t ph = mdj_pos(&d);
    jogp(&d, 50, 0, 1);
    CHECK(!d.clk.playing && mdj_pos(&d) == ph,
          "a hand on the top (VINYL) meanwhile: the scratch holds the record where it is");
    FRESH4(P);
    d.clk.playing = 1;
    g_jexp = 0;
    jogp(&d, 40, 8, 0);
    jx = g_jexp >> 16;
    CHECK(
        d.nudge_q16 > 0 && jx > 3520 && llabs((int64_t)mdj_pos(&d) - P - jx) <= 1,
        "playing: the jog nudges once a whole 60 ms block saw it turn (the CDJ's check) (%+d frames in 80 ms, the nudge's %lld)",
        (int)(mdj_pos(&d) - P), (long long)jx);
    FRESH4(P);
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    run(&d, RATE / 2);
    mdj_play_pause(&d);
    uint32_t sp0 = mdj_pos(&d);
    jogp(&d, 48, 8, 0);
    jogp(&d, 150, 0, 0);
    CHECK(d.slip_paused && d.slipping && mdj_pos(&d) > sp0 + 7000,
          "SLIP PAUSE: the search moves the paused playhead (%+d frames), the shadow runs on",
          (int)(mdj_pos(&d) - sp0));
    mdj_play_pause(&d);
    CHECK(d.clk.playing && mdj_pos(&d) > sp0 + RATE * 396 / 1000 - 600 && mdj_pos(&d) < sp0 + RATE * 396 / 1000 + 600,
          "... PLAY lands on the shadow, %.3f s on (as with a hand)", (mdj_pos(&d) - sp0) / (double)RATE);
    {
      uint32_t l0 = slip_mt_landing(&d, src, F, g, P, 0, 0), l1 = slip_mt_landing(&d, src, F, g, P, 8, 0);
      CHECK(
          d.clk.playing && abs((int)l1 - (int)l0) <= 64,
          "SLIP PAUSE with MASTER TEMPO, the search still on, PLAY: it lands where it lands without the search (%+d frames; the stretcher's frozen look-ahead given back to the shadow, not ~40 ms late)",
          (int)(l1 - l0));
      l1 = slip_mt_landing(&d, src, F, g, P, 8, 1);
      CHECK(
          d.clk.playing && l1 == d.cue,
          "... and a CUE pressed and let go meanwhile, PLAY: from there, the CUE point now (frame %u), for the SLIP PAUSE is over, as on a CDJ",
          l1);
    }
    /* MASTER TEMPO on, playing, PLAY (pause), the platter turned at once: the stretcher first plays out what the clock
     * rendered before the pause (its last < 50 ms), then the scrub, then silence. A search started at once would leave
     * that tail in the stretcher, which the search does not feed, and it came out after the scrub had faded: music from
     * before the pause, out of nowhere */
    {
      static int16_t b[88 * 2];
      FRESH4(P);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      run(&d, RATE / 2);
      mdj_play_pause(&d);
      /* where the clock stops */
      uint32_t pz = mdj_pos(&d);
      /* R: + before it, - after (a gain keeps the sign) */
      int16_t *t2 = malloc((size_t)F * 4);
      for (uint32_t i = 0; i < F; i++) {
        t2[2 * i] = src[2 * i];
        t2[2 * i + 1] = (int16_t)(i < pz ? 20000 : -20000);
      }
      mdj_deck_free(&d);
      mdj_deck_init(&d, t2, F, RATE, g);
      d.quantize = 0;
      d.ticks_per_rev = 3840;
      mdj_clock_seek(&d.clk, P);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      run(&d, RATE / 2);
      mdj_play_pause(&d);
      int pre = 0, scrub = 0, late = 0;
      for (int i = 0; i < 400; i++) {
        mdj_jog(&d, (int16_t)(i < 48 ? 8 : 0), 2000, 0);
        mdj_deck_render(&d, b, 88);
        for (int k = 0; k < 88; k++) {
          int r = b[k * 2 + 1];
          if (r < 0)
            scrub++;
          else if (r > 0) {
            if (scrub)
              late++;
            else
              pre++;
          }
        }
      }
      CHECK(
          mdj_pos(&d) > pz && pre > 0 && scrub > 0 && !late && !d.clk.playing,
          "MASTER TEMPO on, playing, PLAY, the platter turned at once (384 counts in 96 ms): the stretcher's tail (%d frames of the music before the pause), then the scrub (%d), and none of that music after it (%d frames), the playhead %+d frames (the counts while the tail played not taken), paused",
          pre, scrub, late, (int)(mdj_pos(&d) - pz));
      mdj_deck_free(&d);
      mdj_deck_init(&d, src, F, RATE, g);
      free(t2);
    }
    /* a search into a window that cannot fill (the decoder's window ends 2000 frames ahead): the playhead stops at
     * the hole, and 1 s after the last count the search fades and ends, its forced render with it (its fade went by
     * the frames rendered, none: it read the window every period, a miss each time, for as long as the deck stayed
     * paused) */
    {
      static struct mdj_pcm W;
      FRESH4(P);
      w_src = src;
      w_hole = P + 2000;
      w_reads = 0;
      w_misses = 0;
      d.clk.win = &W;
      jogp(&d, 48, 8, 0);
      long r1 = w_reads, m1 = w_misses;
      uint32_t at = mdj_pos(&d);
      jogp(&d, 600, 0, 0);
      long r2 = w_reads;
      long e3 = jogp(&d, 100, 0, 0);
      CHECK(
          r1 > 0 && m1 > 0 && at > P + 1000 && at < P + 2000 && w_reads == r2 && !e3 && !d.clk.playing,
          "a search into a window that cannot fill 2000 frames ahead: stopped at %+d frames, %ld misses; 1.2 s after the last count no more reads (%ld in the last 0.2 s), silent, paused",
          (int)(at - P), m1, w_reads - r2);
      d.clk.win = 0;
    }
  }
#undef FRESH4
  printf("TRANSPORT TEST [1] to [4] end here; test player 5's [5] to [7] follow (FINDINGS Addendum 76)\n");

  printf("[5] SLIP PAUSE in VINYL mode only (Q116): in CDJ mode PLAY/PAUSE with SLIP on is a plain pause\n");
#define FRESH5(vin)                     \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 0;                     \
    d.vinyl = (vin);                    \
    mdj_clock_seek(&d.clk, 8 * BL);     \
    mdj_slip_set(&d, 1);                \
    d.clk.playing = 1;                  \
  } while (0)
  {
    uint32_t p, q;
    int sp, sl;
    FRESH5(0);
    run(&d, BL);
    mdj_play_pause(&d);
    p = mdj_pos(&d);
    sp = d.slip_paused;
    sl = d.slipping;
    run(&d, RATE);
    CHECK(
        !d.clk.playing && !sp && !sl && !d.slip_paused && !d.slipping && mdj_pos(&d) == p && shadow(&d) == p,
        "CDJ mode, SLIP on, playing, PLAY/PAUSE: a plain pause, no SLIP PAUSE, nothing running on (1 s later the deck at %u, the shadow on it: %u)",
        mdj_pos(&d), shadow(&d));
    mdj_play_pause(&d);
    run(&d, BL / 4);
    CHECK(
        d.clk.playing && mdj_pos(&d) == p + BL / 4 - MDJ_STUT_PLAYZ,
        "... PLAY: plays on from where it stopped (%+d frames, %u rendered less the 12 frames of zero the CDJ's PLAY begins with after its pause loop: test player 6g, DECISIONS Q244), no jump by the paused second",
        (int)(mdj_pos(&d) - p), BL / 4);
    FRESH5(1);
    run(&d, BL);
    mdj_play_pause(&d);
    p = mdj_pos(&d);
    sp = d.slip_paused;
    run(&d, RATE);
    CHECK(sp && d.slipping && !d.clk.playing && mdj_pos(&d) == p && shadow(&d) > p + RATE - 64 &&
              shadow(&d) < p + RATE + 64,
          "VINYL mode: the SLIP PAUSE as before (Addendum 52), paused, the shadow 1 s on (%+d frames)",
          (int)(shadow(&d) - p));
    mdj_play_pause(&d);
    CHECK(d.clk.playing && !d.slipping && mdj_pos(&d) > p + RATE - 64 && mdj_pos(&d) < p + RATE + 64,
          "... PLAY lands where the track would have been (%+d frames)", (int)(mdj_pos(&d) - p));
    FRESH5(0);
    run(&d, BL);
    mdj_auto_loop(&d, 1);
    q = mdj_pos(&d);
    run(&d, 2 * BL);
    sl = d.slipping;
    mdj_play_pause(&d);
    p = mdj_pos(&d);
    run(&d, RATE);
    CHECK(
        sl && !d.clk.playing && !d.slip_paused && !d.slipping && shadow(&d) == p && mdj_pos(&d) == p && d.loop_active,
        "CDJ mode, a 1-beat slip loop 2 beats on, PLAY/PAUSE: a plain pause, and the slip is over; the loop is there still");
    mdj_play_pause(&d);
    run(&d, BL);
    sl = d.slipping;
    mdj_loop_exit(&d);
    CHECK(
        sl && d.clk.playing && !d.loop_active && !d.slipping && mdj_pos(&d) == p + BL - MDJ_STUT_PLAYZ,
        "... PLAY: it slips from there; a beat more, LOOP EXIT: beat %.3f, the paused place and the beat since, less PLAY's 12 frames of zero after the pause loop (%.3f; the slip's first line would be at %.3f)",
        (double)mdj_pos(&d) / BL, (double)(p + BL - MDJ_STUT_PLAYZ) / BL, (double)(q + 3 * BL) / BL);
    FRESH5(0);
    run(&d, BL);
    mdj_reverse(&d, 1);
    run(&d, BL);
    mdj_play_pause(&d);
    p = mdj_pos(&d);
    run(&d, RATE);
    mdj_play_pause(&d);
    run(&d, BL);
    mdj_reverse(&d, 0);
    CHECK(
        d.clk.playing && !d.reverse && !d.slipping && mdj_pos(&d) == p + BL - MDJ_STUT_PLAYZ,
        "CDJ mode, slip reverse a beat, a plain pause 1 s, PLAY, a beat more backwards, REV off: beat %.3f, the paused place and the beat since, less PLAY's 12 frames of zero after the pause loop (%.3f)",
        (double)mdj_pos(&d) / BL, (double)(p + BL - MDJ_STUT_PLAYZ) / BL);
    FRESH5(1);
    run(&d, BL);
    mdj_auto_loop(&d, 1);
    q = mdj_pos(&d);
    run(&d, 2 * BL);
    mdj_play_pause(&d);
    run(&d, RATE);
    CHECK(d.slip_paused && d.slipping && !d.clk.playing && shadow(&d) > q + 2 * BL + RATE - 64 &&
              shadow(&d) < q + 2 * BL + RATE + 64,
          "VINYL mode, the same slip loop, PLAY/PAUSE: SLIP PAUSE, its shadow running on (beat %.3f)",
          (double)shadow(&d) / BL);
    FRESH5(0);
    run(&d, BL);
    mdj_play_pause(&d);
    d.vinyl = 1;
    run(&d, BL);
    mdj_play_pause(&d);
    run(&d, BL / 4);
    mdj_play_pause(&d);
    p = mdj_pos(&d);
    run(&d, BL);
    CHECK(!d.clk.playing && d.slip_paused && shadow(&d) > p + BL - 64 && shadow(&d) < p + BL + 64,
          "a plain pause in CDJ mode, VINYL on, PLAY, PLAY/PAUSE: a SLIP PAUSE now (the mode at the pause decides)");
    FRESH5(1);
    run(&d, BL);
    mdj_play_pause(&d);
    mdj_vinyl_set(&d, 0);
    run(&d, RATE);
    p = mdj_pos(&d);
    mdj_play_pause(&d);
    CHECK(d.clk.playing && !d.slip_paused && !d.slipping && mdj_pos(&d) == p,
          "a SLIP PAUSE in VINYL mode, CDJ mode meanwhile: the slip is over, and PLAY goes on from where it stood");
  }
#undef FRESH5

  printf("[6] a loop or REV set on a plain pause with SLIP on slips from PLAY on (Q121)\n");
#define FRESH6(vin)                     \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 0;                     \
    d.vinyl = (vin);                    \
    mdj_clock_seek(&d.clk, 8 * BL);     \
    mdj_slip_set(&d, 1);                \
  } while (0)
  for (int vin = 0; vin < 2; vin++) {
    const char *mode = vin ? "VINYL" : "CDJ";
    int sl, s1;
    uint32_t sh;
    FRESH6(vin);
    mdj_auto_loop(&d, 4);
    run(&d, RATE);
    sl = d.slipping;
    sh = shadow(&d);
    mdj_play_pause(&d);
    s1 = d.slipping;
    run(&d, 6 * BL);
    mdj_loop_exit(&d);
    CHECK(
        !sl && sh == 8 * BL && s1 && !d.loop_active && !d.slipping && mdj_pos(&d) == 14 * BL,
        "%s mode, paused at beat 8, AUTO LOOP 4, 1 s (no slip, the shadow on the paused clock: %s), PLAY, 6 beats round the loop, LOOP EXIT: beat %.3f, the 6 beats since the PLAY (14; it played on at 10 before)",
        mode, !sl && sh == 8 * BL ? "yes" : "no", (double)mdj_pos(&d) / BL);
    FRESH6(vin);
    mdj_loop_in(&d);
    mdj_clock_seek(&d.clk, 10 * BL);
    mdj_loop_out(&d);
    run(&d, RATE);
    mdj_play_pause(&d);
    run(&d, 5 * BL);
    mdj_loop_exit(&d);
    CHECK(!d.loop_active && !d.slipping && mdj_pos(&d) == 13 * BL,
          "%s mode, LOOP IN and OUT on a paused deck (beats 8 to 10), PLAY, 5 beats, LOOP EXIT: beat %.3f (13)", mode,
          (double)mdj_pos(&d) / BL);
    FRESH6(vin);
    d.loop_in = 4 * BL;
    d.loop_out = 6 * BL;
    mdj_reloop(&d);
    if (vin) { /* (in CDJ mode RELOOP starts it: DECISIONS Q310) */
      run(&d, RATE);
      mdj_play_pause(&d);
    }
    run(&d, 3 * BL);
    mdj_loop_exit(&d);
    CHECK(
        !d.loop_active && !d.slipping && mdj_pos(&d) == 7 * BL,
        "%s mode, RELOOP on a paused deck (to the loop 4..6)%s, 3 beats, LOOP EXIT: beat %.3f (7: where it stood as it started, and the 3 beats)",
        mode, vin ? ", PLAY" : ", which starts it", (double)mdj_pos(&d) / BL);
    FRESH6(vin);
    mdj_reverse(&d, 1);
    run(&d, RATE);
    mdj_play_pause(&d);
    run(&d, 2 * BL);
    mdj_reverse(&d, 0);
    CHECK(
        d.clk.playing && !d.slipping && mdj_pos(&d) == 10 * BL,
        "%s mode, REV on a paused deck, PLAY, 2 beats backwards, REV off: beat %.3f (10: where the track would have been)",
        mode, (double)mdj_pos(&d) / BL);
  }
  {
    FRESH6(0);
    mdj_slip_set(&d, 0);
    mdj_auto_loop(&d, 4);
    mdj_play_pause(&d);
    run(&d, 6 * BL);
    mdj_loop_exit(&d);
    CHECK(!d.slipping && mdj_pos(&d) == 10 * BL,
          "SLIP off: 6 beats in the loop (8 to 12, round once), LOOP EXIT plays on where it is: beat %.3f (10)",
          (double)mdj_pos(&d) / BL);
    FRESH6(0);
    run(&d, RATE);
    mdj_play_pause(&d);
    CHECK(d.clk.playing && !d.slipping, "no loop, no REV: PLAY is a plain PLAY, no slip");
    FRESH6(1);
    d.start_frames = RATE / 4;
    mdj_play_pause(&d);
    run(&d, 6 * BL);
    const uint32_t track = mdj_pos(&d);
    FRESH6(1);
    d.start_frames = RATE / 4;
    mdj_auto_loop(&d, 4);
    mdj_play_pause(&d);
    run(&d, 6 * BL);
    mdj_loop_exit(&d);
    const int apart = (int)(mdj_pos(&d) - track);
    CHECK(
        !d.slipping && mdj_pos(&d) == 14 * BL && apart > RATE / 8 - 64 && apart < RATE / 8 + 64,
        "VINYL mode with a 250 ms start (VINYL SPEED ADJUST): the shadow runs at the tempo from the PLAY on, LOOP EXIT at beat %.3f (14), %d frames ahead of a deck without the loop, which has spun up (as on a CDJ-2000NXS2, measured with a loop and a hot cue in the start, 6 of 6)",
        (double)mdj_pos(&d) / BL, apart);
    mdj_deck_free(&d);
    mdj_deck_init(&d, src, F, RATE, g);
    d.quantize = 1;
    mdj_clock_seek(&d.clk, (uint32_t)((uint64_t)BL * 760 / 100));
    mdj_slip_set(&d, 1);
    uint32_t q0 = mdj_pos(&d);
    mdj_auto_loop(&d, 4);
    run(&d, RATE / 2);
    mdj_play_pause(&d);
    run(&d, 8 * BL - q0 + 6 * BL);
    mdj_loop_exit(&d);
    CHECK(
        !d.loop_active && !d.slipping && mdj_pos(&d) == q0 + 8 * BL - q0 + 6 * BL,
        "AUTO LOOP 4 with QUANTIZE on a deck paused 0.4 beat before the beat (the loop waits for the playhead, Addendum 75 §12), PLAY, into the loop and 6 beats round it, LOOP EXIT: where the track would have been since the PLAY (%u = %u)",
        mdj_pos(&d), q0 + 8 * BL - q0 + 6 * BL);
    /* PLAY in phase with SYNC: the app moves the playhead right after the PLAY (app_sync_start, through
     * mdj_deck_seek_in_phase); the slip that PLAY started begins at the phased position, so LOOP EXIT lands where the
     * track, started in phase, would have been. Any other relocation (a hot cue's mdj_deck_seek) leaves the background
     * where it is, and a later in-phase seek too */
    FRESH6(0);
    mdj_auto_loop(&d, 4);
    mdj_play_pause(&d);
    mdj_deck_seek_in_phase(&d, 8 * BL + BL / 4);
    run(&d, 6 * BL);
    mdj_loop_exit(&d);
    CHECK(
        !d.slipping && mdj_pos(&d) == 8 * BL + BL / 4 + 6 * BL,
        "AUTO LOOP 4 on a plain pause at beat 8, PLAY, PLAY in phase moving the playhead to beat 8.25 at once, 6 beats, LOOP EXIT: beat %.3f (14.25: the phased start and the 6 beats; 14 if the background stayed behind)",
        (double)mdj_pos(&d) / BL);
    FRESH6(0);
    mdj_auto_loop(&d, 4);
    mdj_play_pause(&d);
    mdj_deck_seek(&d, 9 * BL);
    run(&d, BL / 4);
    mdj_deck_seek_in_phase(&d, 10 * BL);
    run(&d, 6 * BL - BL / 4);
    mdj_loop_exit(&d);
    CHECK(
        !d.slipping && mdj_pos(&d) == 14 * BL,
        "... a hot cue's relocation right after the PLAY, and an in-phase one after a render: the background stays on the PLAY's timeline, LOOP EXIT at beat %.3f (14)",
        (double)mdj_pos(&d) / BL);
  }
#undef FRESH6

  printf("[7] SEARCH on a paused deck (Q118): a tap moves one step, half a CD frame; held, 4x from 300 ms\n");
#define FRESH7(at)                      \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 0;                     \
    mdj_clock_seek(&d.clk, (at));       \
  } while (0)
  {
    uint32_t P = 5 * RATE;
    static int16_t b7[256 * 2];
    long e;
#define PER(np)                         \
  do {                                  \
    e = 0;                              \
    for (int _i = 0; _i < (np); _i++) { \
      mdj_deck_render(&d, b7, 256);     \
      for (int _k = 0; _k < 256; _k++)  \
        e += labs((long)b7[_k * 2]);    \
    }                                   \
  } while (0)
    FRESH7(P);
    mdj_search(&d, +1);
    mdj_search(&d, 0);
    PER(40);
    long e1 = e;
    PER(40);
    CHECK(
        mdj_pos(&d) == P + 294 && !d.clk.playing && e1 > 0 && !e && !d.scan,
        "paused, SEARCH forward tapped: the playhead %+d frames (294: 1/150 s, half a CD frame), heard as a scrub (%ld), silent after, still paused",
        (int)(mdj_pos(&d) - P), e1);
    FRESH7(P);
    mdj_search(&d, -1);
    mdj_search(&d, 0);
    PER(40);
    CHECK(mdj_pos(&d) == P - 294 && !d.clk.playing, "SEARCH back tapped: %+d frames", (int)(mdj_pos(&d) - P));
    FRESH7(P);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    PER(2);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    PER(40);
    CHECK(mdj_pos(&d) == P + 588, "two taps 12 ms apart: %+d frames", (int)(mdj_pos(&d) - P));
    FRESH7(P);
    mdj_reverse(&d, 1);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    PER(40);
    CHECK(mdj_pos(&d) == P - 294, "REV on, SEARCH forward tapped: %+d frames (backwards, as its scan goes)",
          (int)(mdj_pos(&d) - P));
    {
      mdj_deck_t d48;
      uint32_t F48 = 48000 * 10;
      int16_t *s48 = malloc((size_t)F48 * 4);
      for (uint32_t i = 0; i < F48; i++) {
        s48[i * 2] = s48[i * 2 + 1] = (int16_t)((i / 8) & 0x7fff);
      }
      mdj_grid_t g0 = {0, 0};
      mdj_deck_init(&d48, s48, F48, 48000, g0);
      mdj_clock_seek(&d48.clk, 5 * 48000);
      mdj_search(&d48, 1);
      mdj_search(&d48, 0);
      for (int i = 0; i < 40; i++)
        mdj_deck_render(&d48, b7, 256);
      CHECK(mdj_pos(&d48) == 5 * 48000 + 320, "a 48 kHz track: %+d source frames (320: 1/150 s of it)",
            (int)(mdj_pos(&d48) - 5 * 48000));
      mdj_deck_free(&d48);
      free(s48);
    }
    FRESH7(P);
    mdj_search(&d, 1);
    PER(34);
    uint32_t p200 = mdj_pos(&d);
    int sc200 = d.scan;
    PER(18);
    uint32_t p52 = mdj_pos(&d);
    int sc52 = d.scan;
    PER(8);
    uint32_t p60 = mdj_pos(&d);
    mdj_search(&d, 0);
    PER(20);
    CHECK(
        p200 == P + 294 && !sc200 && p52 == P + 294 && p60 == P + 294 + 4 * 256 * 8 && !d.clk.playing && !d.scan &&
            mdj_pos(&d) == p60,
        "held: 200 ms on the step only (%+d), no scan; 52 periods (13312 frames, 302 ms: the first period that starts 300 ms after the press) still the step (%+d, scan %d); 8 periods on at 4x (%u frames); let go: stopped, still paused",
        (int)(p200 - P), (int)(p52 - P), sc52, p60 - p52);
    FRESH7(P);
    mdj_search(&d, 1);
    PER(51);
    mdj_search(&d, 0);
    PER(20);
    CHECK(mdj_pos(&d) == P + 294 && !d.scan, "let go after 51 periods (13056 frames, 296 ms): the step only (%+d)",
          (int)(mdj_pos(&d) - P));
    FRESH7(P);
    d.clk.playing = 1;
    mdj_search(&d, 1);
    int sc = d.scan;
    PER(10);
    mdj_search(&d, 0);
    PER(10);
    CHECK(sc == 1 && mdj_pos(&d) == P + 4 * 2560 + 2560,
          "playing: the scan from the press, as before (4x for 10 periods, then 1x: %+d frames)",
          (int)(mdj_pos(&d) - P));
    FRESH7(P);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    mdj_cue_press(&d);
    uint32_t c = d.cue;
    mdj_cue_release(&d);
    CHECK(c == P + 294, "CUE right after the tap: the cue on the step (%u; %u)", c, P + 294);
    FRESH7(P);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    PER(2);
    uint32_t pm = mdj_pos(&d);
    mdj_play_pause(&d);
    uint32_t pl = mdj_pos(&d);
    PER(4);
    CHECK(pm > P && pm < P + 294 && pl == P + 294 && mdj_pos(&d) == P + 294 + 4 * 256,
          "a tap, PLAY 12 ms later with the scrub at %+d: it plays from the step (%+d), as CUE sets the cue there",
          (int)(pm - P), (int)(pl - P));
    FRESH7(P);
    jogp(&d, 1, 8, 0);
    PER(1);
    uint32_t pj0 = mdj_pos(&d), tj = (uint32_t)(d.pj_target >> 32);
    mdj_play_pause(&d);
    CHECK(
        pj0 < tj && mdj_pos(&d) == pj0,
        "a jog count, PLAY before its scrub is there: from the playhead, as before (Addendum 75 §11: %u, its target %u)",
        mdj_pos(&d), tj);
    FRESH7(RATE / 1000);
    mdj_search(&d, -1);
    mdj_search(&d, 0);
    PER(40);
    CHECK(mdj_pos(&d) == 1, "44 frames in, SEARCH back tapped: clamped at the track's start (frame %u)", mdj_pos(&d));
    FRESH7(P);
    mdj_master_tempo(&d, 1);
    d.clk.playing = 1;
    run(&d, RATE / 2);
    mdj_play_pause(&d);
    uint32_t pz = mdj_pos(&d);
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    int pend = d.search_step;
    PER(60);
    CHECK(
        pend == 1 && !d.search_step && mdj_pos(&d) == pz + 294,
        "MASTER TEMPO on, a tap at once after a pause: taken once the stretcher's tail has played (pending at the press: %d), %+d frames",
        pend, (int)(mdj_pos(&d) - pz));
    FRESH7(P);
    mdj_search(&d, 1);
    mdj_play_pause(&d);
    PER(4);
    mdj_search(&d, 0);
    CHECK(d.clk.playing && mdj_pos(&d) == P + 294 + 4 * 1024,
          "PLAY while SEARCH is held: from the step, the scan from then on (%+d frames in 4 periods after it)",
          (int)(mdj_pos(&d) - P - 294));
#undef PER
  }
#undef FRESH7
  printf("TRANSPORT TEST [5] to [7] end here; test player 6g's [8] follows (FINDINGS Addendum 90)\n");

  printf(
      "[8] PLAY with SYNC onto a loop the deck stands on (Q199): the phase's move before the in-point is played into, in phase\n");
#define FRESH8()                        \
  do {                                  \
    mdj_deck_free(&d);                  \
    mdj_deck_init(&d, src, F, RATE, g); \
    d.quantize = 1;                     \
  } while (0)
  {
    /* RELOOP: a 2-beat loop at beats 8-10, the deck paused somewhere else, RELOOP takes it to the in-point; PLAY, and
     * PLAY in phase moves the playhead 0.3 beat before it (as the sync's start did until release A65; it goes forwards
     * only now, DECISIONS Q312, and the deck takes both) */
    FRESH8();
    mdj_clock_seek(&d.clk, AT(1200));
    d.loop_in = 8 * BL;
    d.loop_out = 10 * BL;
    mdj_reloop(&d);
    uint32_t r0 = mdj_pos(&d);
    mdj_play_pause(&d);
    mdj_deck_seek_in_phase(&d, AT(770));
    uint32_t s0 = mdj_pos(&d);
    run(&d, 256);
    CHECK(
        r0 == 8 * BL && d.loop_active && mdj_pos(&d) == s0 + 256 && s0 == AT(770),
        "RELOOP on a paused deck (to the in-point, beat 8), PLAY, PLAY in phase 0.3 beat before it: a period later the playhead has moved by exactly the frames played (%+d of 256), not pulled onto the in-point (%u frames ahead)",
        (int)(mdj_pos(&d) - s0), 8 * BL - s0);
    run(&d, 8 * BL - AT(770) - 256 + BL);
    CHECK(d.loop_active && mdj_pos(&d) == 9 * BL,
          "... into the loop, in phase: at beat %.3f (9: the in-point reached 0.3 beat after the PLAY, a beat on)",
          (double)mdj_pos(&d) / BL);
    run(&d, 2 * BL);
    CHECK(d.loop_active && mdj_pos(&d) == 9 * BL, "... and round it (beat %.3f after a whole loop more)",
          (double)mdj_pos(&d) / BL);
    /* a memory loop's CALL (beats 12-14), the same */
    FRESH8();
    mdj_clock_seek(&d.clk, AT(200));
    d.mem_in[0] = 12 * BL;
    d.mem_out[0] = 14 * BL;
    d.mem_n = 1;
    int k = mdj_mem_call(&d, 1);
    uint32_t c0 = mdj_pos(&d);
    mdj_play_pause(&d);
    mdj_deck_seek_in_phase(&d, AT(1160));
    run(&d, 256);
    CHECK(
        k == 0 && c0 == 12 * BL && d.loop_active && mdj_pos(&d) == AT(1160) + 256,
        "a memory loop's CALL on a paused deck (to beat 12), PLAY, PLAY in phase 0.4 beat before it: played on, not pulled (%+d frames from the phased position)",
        (int)(mdj_pos(&d) - AT(1160)));
    run(&d, 12 * BL - AT(1160) - 256 + BL / 2);
    CHECK(d.loop_active && mdj_pos(&d) == 12 * BL + BL / 2, "... into the loop in phase (beat %.3f)",
          (double)mdj_pos(&d) / BL);
    /* moved past the in-point: inside the loop as before; more than a beat before: a relocation (the loop left) */
    FRESH8();
    d.loop_in = 8 * BL;
    d.loop_out = 10 * BL;
    mdj_reloop(&d);
    mdj_play_pause(&d);
    mdj_deck_seek_in_phase(&d, AT(830));
    run(&d, 256);
    CHECK(d.loop_active && mdj_pos(&d) == AT(830) + 256 && d.loop_pend == MDJ_NOCUE,
          "moved 0.3 beat into the loop: plays on inside it (%+d), nothing waits", (int)(mdj_pos(&d) - AT(830)));
    FRESH8();
    d.loop_in = 8 * BL;
    d.loop_out = 10 * BL;
    mdj_reloop(&d);
    mdj_play_pause(&d);
    mdj_deck_seek_in_phase(&d, AT(650));
    run(&d, 256);
    CHECK(
        d.loop_active && mdj_pos(&d) == 8 * BL + 256,
        "moved 1.5 beats before it (no phase move goes so far, half a beat at most): the render's rule as before, pulled onto the in-point (%+d frames past it)",
        (int)(mdj_pos(&d) - 8 * BL));
    FRESH8();
    d.loop_in = 8 * BL;
    d.loop_out = 10 * BL;
    mdj_reloop(&d);
    mdj_play_pause(&d);
    mdj_deck_seek_in_phase(&d, AT(770));
    int pend = d.loop_pend == d.loop_in;
    CHECK(pend, "(the wait is armed by the in-phase seek: the loop's in-point waits for the playhead)");
  }
#undef FRESH8
#undef AT
  printf(
      "TRANSPORT TEST [8] ends here; release A64's [9] to [12] follow (FINDINGS Addendum 105), and release A65's [13] and [14]\n");
  track9();
  part9();
  part10();
  part11();
  part12();
  part13();
  part14();
  free(sine9);
  mdj_deck_free(&d);
  free(src);
  if (fails)
    return verdict();
  printf("TRANSPORT TEST PASSED (0 failures)\n"); /* verify.sh asks for this line */
  return 0;
}
