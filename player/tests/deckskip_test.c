/* deckskip_test — what BEAT SYNC asks of the deck (mdj_deck.h's section of that name; release A65, DECISIONS Q309,
 * Q312; FINDINGS Addendum 107), by the deck's own render of a loud sound, to the sample. What the sync makes of it
 * between two units is tests/syncdeck_test.c.
 *   edge     the skip's edge: 43 frames down from the frame heard last, 2 of silence, 43 up; the track from exactly
 *            where it is to be. No click, at any tempo and rate, with MASTER TEMPO from what is HEARD, and in the
 *            spin-up
 *   quiet    a start timed to the output frame, whatever the periods: silence, then the track from its very first
 *            moment, or its spin-up; how the output clock is told; a slip begun by that PLAY starts with it; what ends
 *            it
 *   aim      a deck that starts from a stand keeps silent till it is aimed: let go of a still platter, or a key; 60 ms
 *            at most, and the track fades in; not in SLIP, not a deck that follows nobody
 *   loop     which loops are whole beats; a skip in a loop stays in it; a slip's background goes along
 *   active   an ACTIVE LOOP: put on its start or just before it, by a hot cue or for PLAY, the deck takes it at any
 *            distance; put over its in-point, by a skip or by a start, it is in it; put back before one
 *            that it has passed, it plays over it; whatever else takes the deck back makes it a new one
 *   ramp     PLAY's spin-up in the middle of a period costs what the deck says; with MASTER TEMPO the deck is on its
 *            line all the while
 *
 *   deckskip_test [PART]     prints a line a check; the exit code is 1 when one fails */
#include "dj/mdj_deck.h"
#include "only_tests.h"
#include <math.h>
#include <stdlib.h>
#include "check.h"

/* ---------- the sound: a tone of 110 Hz near full scale, the right channel a quarter turn later. Its steepest step is
 * 330 a frame at 44.1 kHz ---------- */
enum { SECONDS = 40, PERIOD = 256 };

#define LOUD 21000.0

static int16_t *tone(uint32_t rate) {
  int16_t *s = malloc((size_t)rate * SECONDS * 4);
  if (!s)
    exit(99);
  for (uint32_t i = 0; i < rate * SECONDS; i++) {
    double w = 2 * M_PI * 110 * i / rate;
    s[i * 2] = (int16_t)lrint(LOUD * sin(w));
    s[i * 2 + 1] = (int16_t)lrint(LOUD * cos(w));
  }
  return s;
}

static int16_t *track;
static mdj_beat_t beats[400];

/* a deck on that track, 120 BPM, standing at `at` */
static void deck(mdj_deck_t *d, uint32_t rate, uint32_t at) {
  for (int i = 0; i < 400; i++)
    beats[i] = (mdj_beat_t){(uint32_t)i * (rate / 2), 12000, (uint8_t)(i % 4 + 1)};
  mdj_deck_init(d, track, rate * SECONDS, rate, (mdj_grid_t){beats, 80});
  mdj_deck_seek(d, at);
  d->follows = 1;
}

/* frames of the deck's sound, in periods of `period` */
static void plays(mdj_deck_t *d, int16_t *out, uint32_t frames, uint32_t period) {
  for (uint32_t done = 0; done < frames; done += period)
    mdj_deck_render(d, out + done * 2, frames - done < period ? frames - done : period);
}

/* ... that nobody listens to */
static void goes_on(mdj_deck_t *d, uint32_t frames) {
  static int16_t out[PERIOD * 2];
  for (uint32_t done = 0; done < frames; done += PERIOD)
    mdj_deck_render(d, out, PERIOD);
}

/* the largest step from one frame to the next, `before` the one ahead of the first */
static int largest_step(const int16_t *before, const int16_t *out, uint32_t frames) {
  int most = 0;
  for (uint32_t i = 0; i < frames; i++)
    for (int c = 0; c < 2; c++) {
      int step = abs(out[i * 2 + c] - (i ? out[(i - 1) * 2 + c] : before[c]));
      if (step > most)
        most = step;
    }
  return most;
}

/* ---------- edge ---------- */
static int edge_shape(const int16_t *last, const int16_t *out, uint32_t to) {
  int off = 0;
  for (int c = 0; c < 2; c++) {
    for (int k = 0; k < 43; k++)
      off += abs(out[k * 2 + c] - (int)((last[c] * (32768 - mdj_dip_s((int64_t)(k + 1) << 32, 44))) >> 15)) > 1;
    off += out[43 * 2 + c] != 0 || out[44 * 2 + c] != 0;
    for (int k = 0; k < 43; k++)
      off += abs(out[(45 + k) * 2 + c] -
                 (int)((track[(to + 45u + (uint32_t)k) * 2 + c] * mdj_dip_s((int64_t)(k + 1) << 32, 44)) >> 15)) > 1;
    for (int k = 88; k < 256; k++)
      off += out[k * 2 + c] != track[(to + (uint32_t)k) * 2 + c];
  }
  return off;
}

static void part_edge(void) {
  static int16_t out[PERIOD * 8 * 2];
  static mdj_deck_t d;
  track = tone(44100);
  int off = 0, most = 0, bare = 0;
  for (int i = 0; i < 64; i++) { /* (at every place in the wave, onto every other) */
    deck(&d, 44100, 44100u * 10 + (uint32_t)i * 53);
    d.clk.playing = 1;
    plays(&d, out, PERIOD * 2, PERIOD);
    const int16_t last[2] = {d.last_out[0], d.last_out[1]};
    const uint32_t from = mdj_pos(&d), to = from + (uint32_t)(i % 2 ? 9000 + i * 31 : -9000 - i * 31);
    bare = fmax(bare, abs(last[0] - track[to * 2]));
    mdj_deck_skip(&d, to, (int64_t)to - from);
    plays(&d, out, PERIOD * 2, PERIOD);
    off += edge_shape(last, out, to);
    most = (int)fmax(most, largest_step(last, out, PERIOD * 2));
    off += mdj_pos(&d) != to + PERIOD * 2;
    mdj_deck_free(&d);
  }
  CHECK(
      !off,
      "64 skips at 0.00 %%: 43 frames down from the frame heard last, 2 of silence, 43 up, and the track from the very frame it is to be (%d samples off)",
      off);
  CHECK(most < 1050 && bare > 30000, "... no step in it larger than %d (the tone's own: 330; a bare jump: up to %d)",
        most, bare);

  /* other tempos and rates; with MASTER TEMPO the clock is far ahead of the ear: the edge begins at what is HEARD */
  static const struct {
    uint32_t rate;
    double tempo;
    int keylock, key;
  } T[] = {
      {44100, 1.06, 0, 0}, {44100, 0.55, 0, 0}, {44100, 1.98, 0, 0}, {48000, 1.03, 0, 0}, {96000, 1.03, 0, 0},
      {44100, 1, 1, 0},    {44100, 1.05, 1, 0}, {44100, 1.9, 1, 0},  {48000, 0.94, 1, 0}, {44100, 1.04, 0, 3},
  };

  for (size_t t = 0; t < sizeof T / sizeof T[0]; t++) {
    free(track);
    track = tone(T[t].rate);
    int worst = 0, plain = 0, first = 0;
    for (int i = 0; i < 24; i++) {
      deck(&d, T[t].rate, T[t].rate * 10 + (uint32_t)i * 97);
      mdj_master_tempo(&d, T[t].keylock);
      if (T[t].key)
        mdj_key_shift_set(&d, T[t].key);
      d.clk.pitch_q16 = (int32_t)lrint(T[t].tempo * 65536);
      mdj_clock_update_rate(&d.clk);
      d.clk.playing = 1;
      plays(&d, out, PERIOD * 8, PERIOD);
      plain = (int)fmax(plain, largest_step(out + PERIOD * 4 * 2 - 2, out + PERIOD * 4 * 2, PERIOD * 4));
      int16_t last[2] = {d.last_out[0], d.last_out[1]};
      const uint32_t from = mdj_deck_heard_pos(&d), by = (uint32_t)(i % 2 ? 7000 + i * 31 : -7000 - i * 31);
      mdj_deck_skip(&d, from + by, (int32_t)by);
      plays(&d, out, PERIOD * 8, PERIOD);
      worst = (int)fmax(worst, largest_step(last, out, PERIOD * 8));
      first = (int)fmax(first, abs(out[0] - last[0]));
      mdj_deck_free(&d);
    }
    CHECK(
        worst < plain + 800 && first < 200,
        "%u Hz, %+.0f %%%s%s: 24 skips, no step larger than %d (the sound's own: %d), the first frame %d from the one heard before it",
        T[t].rate, (T[t].tempo - 1) * 100, T[t].keylock ? ", MASTER TEMPO" : "", T[t].key ? ", KEY SHIFT" : "", worst,
        plain, first);
  }
  free(track);
  /* the sound was ending already (a deck held back): the held frame comes only once */
  track = tone(44100);
  int twice = 0;
  for (int i = 0; i < 16; i++) {
    deck(&d, 44100, 44100u * 10 + (uint32_t)i * 53);
    d.clk.playing = 1;
    plays(&d, out, PERIOD, PERIOD);
    const int16_t last[2] = {d.last_out[0], d.last_out[1]};
    mdj_quiet_aim(&d, MDJ_QUIET_AIM_SKIP);
    if (i % 2)
      plays(&d, out, PERIOD, PERIOD);
    const int16_t before[2] = {d.last_out[0], d.last_out[1]};
    mdj_deck_skip(&d, mdj_pos(&d) + 4321, 4321);
    plays(&d, out, PERIOD * 2, PERIOD);
    twice = (int)fmax(twice, largest_step(i % 2 ? before : last, out, PERIOD * 2));
    mdj_deck_free(&d);
  }
  CHECK(
      twice < 2800,
      "a deck that keeps silent already, skipped before and after its fade: no step larger than %d (the CDJ's 16-frame fade: 1,970)",
      twice);
  /* the queue is left alone (audio_rewind), and the jump is known as the sync's own */
  deck(&d, 44100, 44100u * 10);
  const uint32_t gen = d.jump_gen;
  mdj_deck_skip(&d, 44100u * 11, 44100);
  const int soft = d.jump_soft && d.jump_gen == gen + 1;
  mdj_deck_seek(&d, 44100u * 12);
  CHECK(soft && !d.jump_soft,
        "a skip is one jump, a soft one (audio_rewind leaves the queue alone); any other is none");
  mdj_deck_free(&d);
  free(track);
}

/* ---------- quiet ---------- */
static void part_quiet(void) {
  static int16_t out[4096 * 2];
  static mdj_deck_t d;
  static const uint32_t PERIODS[4] = {64, 256, 128, 512};
  track = tone(44100);
  int off = 0, told = 0, n = 0, keylock_off = 0;
  for (int k = 0; k < 2; k++)
    for (int p = 0; p < 4; p++)
      for (uint32_t wait = 1; wait < 1400; wait += k ? 137 : 29) {
        const uint32_t at = 44100u * 7 + wait * 3, period = PERIODS[p];
        deck(&d, 44100, at);
        d.vinyl = 0;
        mdj_master_tempo(&d, k);
        d.clk.playing = 1; /* (PLAY) */
        mdj_quiet_wait(&d, wait);
        const int stood = !d.clk.playing && mdj_deck_waits(&d);
        uint32_t silent = 0;
        for (uint32_t done = 0; done < 2048; done += period) {
          const int standing = !d.clk.playing;
          mdj_deck_render(&d, out + done * 2, period);
          silent += standing && !d.clk.playing ? period : d.quiet_was;
        }
        n++;
        int bad = !stood || !d.clk.playing || mdj_deck_waits(&d) || d.stut_cue;
        for (uint32_t i = 0; i < wait; i++)
          bad += out[i * 2] || out[i * 2 + 1];
        for (uint32_t i = wait; i < wait + 300; i++)
          bad += out[i * 2] != track[(at + i - wait) * 2] || out[i * 2 + 1] != track[(at + i - wait) * 2 + 1];
        if (k)
          keylock_off += bad;
        else
          off += bad;
        told += silent == wait;
        mdj_deck_free(&d);
      }
  CHECK(
      !off && !keylock_off && n > 180,
      "%d starts after 1 to 1,400 frames of silence, periods of 64 to 512, MASTER TEMPO off and on: the track from its very first frame, on the very frame it is due (%d and %d samples off)",
      n, off, keylock_off);
  CHECK(told == n, "... and the deck says how much of a period was silence, for the output clock (%d of %d)", told, n);
  /* the pieces of a period in which it sets out: it stands, and then it moves (app_oc_quiet, the player's:
   * tests/syncdeck_test.c) */
  deck(&d, 44100, 44100u * 7);
  d.start_frames = (int)(0.2 * 44100);
  d.clk.playing = 1;
  d.ramp_dir = 1;
  d.ramp_q16 = 0;
  mdj_quiet_wait(&d, 300);
  const int spins = d.quiet_start == MDJ_QUIET_SPIN && !d.ramp_dir;
  plays(&d, out, PERIOD, PERIOD);
  const int stands = !d.clk.playing && !d.ramp_dir && d.quiet == 44;
  plays(&d, out, PERIOD, PERIOD);
  CHECK(spins && stands && d.clk.playing && d.ramp_dir == 1 && d.quiet_was == 44 && !out[43 * 2] &&
            d.ramp_q16 < 65536 * 256 / 8820,
        "VINYL with a START time: it stands without a ramp, and spins up from the frame it is due");
  mdj_deck_free(&d);
  /* a slip begun by this PLAY: its background stands too, and sets out with the deck, as much further back as the
   * spin-up costs */
  deck(&d, 44100, 44100u * 7);
  mdj_slip_set(&d, 1);
  mdj_auto_loop(&d, 4);
  d.start_frames = 8820;
  mdj_play_pause(&d);
  mdj_quiet_wait(&d, 1000);
  plays(&d, out, 768, PERIOD);
  const int waits_too = d.slipping && d.slip_pos == d.clk.pos;
  goes_on(&d, 12032);
  mdj_loop_exit(&d);
  mdj_deck_t e;
  memset(&e, 0, sizeof e);
  deck(&e, 44100, 44100u * 7);
  e.start_frames = 8820;
  mdj_play_pause(&e);
  mdj_quiet_wait(&e, 1000);
  plays(&e, out, 768, PERIOD);
  goes_on(&e, 12032);
  const double apart = (double)(d.clk.pos - e.clk.pos) / 4294967296.0;
  CHECK(
      waits_too && fabs(apart) < 40,
      "SLIP and a loop set in pause, PLAY waits: out of the loop the deck is where the track would have been (%.1f frames off)",
      apart);
  mdj_deck_free(&d);
  mdj_deck_free(&e);
  /* ... and when the deck is moved in the wait (BEAT JUMP): it starts from there, and its background too */
  deck(&d, 44100, 44100u * 7);
  mdj_slip_set(&d, 1);
  mdj_auto_loop(&d, 4);
  mdj_play_pause(&d);
  mdj_quiet_wait(&d, 1000);
  plays(&d, out, 512, PERIOD);
  mdj_deck_seek(&d, 44100u * 7 + 9000);
  goes_on(&d, 8192);
  const double behind = (double)(d.slip_pos - d.clk.pos) / 4294967296.0;
  CHECK(d.slipping && d.clk.playing && fabs(behind) < 1,
        "... the deck moved while it waits: its background sets out from there with it (%.1f frames apart)", behind);
  mdj_deck_free(&d);
  /* in CDJ mode a paused deck is heard. One that waits is not, though it was paused in SLIP PAUSE when VINYL went off,
   * or VINYL goes off while it waits */
  int loud = 0, late = 0;
  for (int in_the_wait = 0; in_the_wait < 2; in_the_wait++) {
    deck(&d, 44100, 44100u * 7);
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    goes_on(&d, 2560);
    mdj_play_pause(&d);
    goes_on(&d, 2560);
    if (!in_the_wait)
      mdj_vinyl_set(&d, 0);
    mdj_play_pause(&d);
    mdj_quiet_wait(&d, 3000);
    if (in_the_wait)
      mdj_vinyl_set(&d, 0);
    const uint32_t from = mdj_pos(&d);
    /* (the frames of silence with which the stutter ends come first: BEAT SYNC reckons with them) */
    const uint32_t starts = 3000u + d.stut_zero;
    plays(&d, out, 4096, PERIOD);
    for (uint32_t i = 0; i < starts; i++)
      loud += out[i * 2] || out[i * 2 + 1];
    for (uint32_t i = starts; i < 4096; i++)
      late += out[i * 2] != track[(from + i - starts) * 2];
    mdj_deck_free(&d);
  }
  CHECK(
      !loud && !late,
      "SLIP PAUSE, PLAY, and VINYL off before it or while the deck waits: silent, and off on its very frame (%d frames "
      "sound before it, %d are not the track's after it)",
      loud, late);
  /* what ends it: a hot cue (it plays), a hand and a key at the held-back deck; the jog of a waiting deck still works
   * in VINYL mode */
  deck(&d, 44100, 44100u * 7);
  d.clk.playing = 1;
  mdj_quiet_wait(&d, 5000);
  d.hot[0] = 44100u * 9;
  mdj_hot_press(&d, 0, 0);
  mdj_deck_render(&d, out, PERIOD);
  CHECK(d.clk.playing && !d.quiet && !d.quiet_start && out[2] == track[(44100u * 9 + 1) * 2],
        "a hot cue on a deck that waits: it plays from there, and the wait is over");
  mdj_deck_free(&d);
  free(track);
}

/* ---------- aim ---------- */
/* a hand on the platter for a while, still at its end; let go. In VINYL mode, the deck playing */
static void held_still(mdj_deck_t *d, int16_t *out) {
  d->vinyl = 1;
  d->ticks_per_rev = 3840;
  d->clk.playing = 1;
  plays(d, out, PERIOD * 4, PERIOD);
  for (int ms = 0; ms < 200; ms++) {
    mdj_jog(d, 0, 1000, 1);
    mdj_deck_nudge_read(d, 0, 1000);
    if (ms % 6 == 0)
      mdj_deck_render(d, out, PERIOD);
  }
}

static void part_aim(void) {
  static int16_t out[8192 * 2], held[2];
  static mdj_deck_t d;
  track = tone(44100);
  deck(&d, 44100, 44100u * 8);
  held_still(&d, out);
  held[0] = d.last_out[0];
  held[1] = d.last_out[1];
  const int64_t at = d.clk.pos;
  mdj_jog(&d, 0, 1000, 0);
  const int waits = d.quiet == MDJ_QUIET_AIM_MOST && d.clk.playing && !mdj_deck_waits(&d);
  plays(&d, out, 2560, PERIOD);
  int loud = 0;
  for (int i = 16; i < 2560; i++)
    loud += out[i * 2] || out[i * 2 + 1];
  CHECK(
      waits && !loud && d.clk.pos == at && (held[0] || held[1]) && largest_step(held, out, 64) < 2900,
      "let go of a still platter: silent from the sixteenth frame on, the track stands (the frame under the hand %d, %d fades)",
      held[0], held[1]);
  plays(&d, out, 1024, PERIOD);
  int fades = 1;
  /* (the fade, the silence, less what was rendered above) */
  const int first = MDJ_STUT_FADE - 1 + MDJ_QUIET_AIM_MOST - 2560;
  for (int i = 0; i < 43; i++)
    fades &=
        abs(out[(first + i) * 2] -
            (int)((track[((uint32_t)(at >> 32) + (uint32_t)i) * 2] * mdj_dip_s((int64_t)(i + 1) << 32, 44)) >> 15)) <
        400;
  fades &= !out[(first - 1) * 2] && !out[(first - 1) * 2 + 1];
  CHECK(!d.quiet && d.clk.pos > at && fades, "... nobody aims it: after 60 ms the track goes on from there, faded in");
  mdj_deck_free(&d);
  /* aimed in time */
  deck(&d, 44100, 44100u * 8);
  held_still(&d, out);
  mdj_jog(&d, 0, 1000, 0);
  plays(&d, out, 512, PERIOD);
  const uint32_t to = mdj_pos(&d) - 7000;
  mdj_deck_skip(&d, to, -7000);
  const int16_t none[2] = {0, 0};
  plays(&d, out, 512, PERIOD);
  int early = 0;
  for (int i = 0; i < 45; i++)
    early += out[i * 2] || out[i * 2 + 1];
  CHECK(!early && !d.quiet && mdj_pos(&d) == to + 512 && largest_step(none, out, 512) < 900,
        "... aimed after 12 ms: from there, faded in");
  mdj_deck_free(&d);
  /* who does not wait */
  static const char *const WHO[5] = {"one that follows nobody", "one in SLIP", "a platter let go while it turns",
                                     "a backspin's end", "REV"};
  int right = 0;
  for (int k = 0; k < 5; k++) {
    deck(&d, 44100, 44100u * 20);
    if (k == 0)
      d.follows = 0;
    if (k == 1)
      mdj_slip_set(&d, 1);
    if (k == 4)
      mdj_reverse(&d, 1);
    held_still(&d, out);
    const int turns = k == 2 ? 3 : k == 3 ? -9 : 0;
    for (int ms = 0; ms < 200; ms++) {
      mdj_jog(&d, (int16_t)turns, 1000, 1);
      mdj_deck_nudge_read(&d, turns, 1000);
      if (ms % 6 == 0)
        mdj_deck_render(&d, out, PERIOD);
    }
    if (k == 4)
      for (int ms = 0; ms < 200; ms++)
        mdj_deck_nudge_read(&d, 0, 1000);
    mdj_jog(&d, 0, 1000, 0);
    mdj_deck_nudge_read(&d, 0, 1000);
    int ok = !d.quiet;
    if (!ok)
      printf("  (%s: silent for %u)\n", WHO[k], d.quiet);
    right += ok;
    mdj_deck_free(&d);
  }
  CHECK(right == 5, "no silence for %s, %s, %s, %s, %s (%d of 5)", WHO[0], WHO[1], WHO[2], WHO[3], WHO[4], right);
  /* a touch that is over before the main loop comes by: the deck has kept it in mind */
  int away[2] = {0, 0};
  for (int k = 0; k < 2; k++) {
    deck(&d, 44100, 44100u * 20);
    d.clk.playing = 1;
    d.strayed = 0;
    mdj_deck_render(&d, out, PERIOD);
    if (k)
      mdj_jog(&d, 0, 1000, 1);
    mdj_deck_render(&d, out, PERIOD);
    if (k)
      mdj_jog(&d, 0, 1000, 0);
    away[k] = d.strayed;
    mdj_deck_free(&d);
  }
  CHECK(
      !away[0] && away[1],
      "a touch for as long as one period: the deck says afterwards that it has been away (%d); one that only plays does not (%d)",
      away[1], away[0]);
  /* the DJ's own timing: the nudge and PITCH BEND are; the jog turned in SEARCH, or under a hand, is not (the main loop
   * asks 2 to 30 ms later) */
  int own[3] = {0, 0, 0};
  for (int k = 0; k < 3; k++) {
    deck(&d, 44100, 44100u * 20);
    d.clk.playing = 1;
    if (k == 1)
      mdj_search(&d, 1);
    if (k == 2)
      mdj_jog(&d, 0, 1000, 1);
    for (int ms = 0; ms < 200; ms++) {
      mdj_deck_nudge_read(&d, 8, 1000);
      if (ms % 6 == 0)
        mdj_deck_render(&d, out, PERIOD);
    }
    own[k] = d.own_timing;
    mdj_deck_free(&d);
  }
  CHECK(
      own[0] && !own[1] && !own[2],
      "the jog turned on a deck that plays: the DJ's own timing (%d); with SEARCH held (%d) or a hand on the platter (%d): not",
      own[0], own[1], own[2]);
  /* a hand back on it, or PAUSE, ends the silence */
  deck(&d, 44100, 44100u * 8);
  held_still(&d, out);
  mdj_jog(&d, 0, 1000, 0);
  mdj_jog(&d, 0, 1000, 1);
  mdj_deck_render(&d, out, PERIOD);
  const int hand = !d.quiet;
  mdj_jog(&d, 0, 1000, 0);
  mdj_play_pause(&d);
  mdj_deck_render(&d, out, PERIOD);
  CHECK(hand && !d.quiet && !d.clk.playing,
        "the hand back on the platter ends it, and so does PAUSE: the deck stands then");
  mdj_deck_free(&d);
  free(track);
}

/* ---------- loop ---------- */
static void part_loop(void) {
  static int16_t out[4096 * 2];
  static mdj_deck_t d;
  track = tone(44100);

  static const struct {
    double beats;
    int even;
  } L[] = {{1, 1},    {2, 1},   {4, 1},    {7, 1},    {16, 1},  {1.015, 1}, {0.985, 1}, {1.03, 0},
           {0.97, 0}, {0.5, 0}, {0.25, 0}, {0.75, 0}, {1.5, 0}, {3.9, 0},   {0.01, 0}};

  int right = 0;
  const int n = (int)(sizeof L / sizeof L[0]);
  deck(&d, 44100, 44100u * 8);
  for (int i = 0; i < n; i++)
    for (int where = 0; where < 2; where++) {
      const uint32_t in = 44100u * 8 + (where ? 7777 : 0);
      mdj_loop_set(&d, in, in + (int64_t)lrint(L[i].beats * 22050));
      d.loop_active = 1;
      const int ok = mdj_loop_even(&d) == L[i].even && mdj_loop_uneven(&d) == !L[i].even;
      if (!ok)
        printf("  (%.3f beats: even %d)\n", L[i].beats, mdj_loop_even(&d));
      right += ok;
    }
  CHECK(
      right == n * 2,
      "loops of 0.01 to 16 beats, on the beat and beside it: whole beats, to a fiftieth, and no others, count as even (%d of %d)",
      right, n * 2);
  /* a grid of uneven beats: by the beats, not by a length */
  for (int i = 0; i < 80; i++)
    beats[i].frame = (uint32_t)(i * 22050 + (i % 4 == 2 ? 900 : 0));
  mdj_loop_set(&d, beats[16].frame, beats[18].frame);
  const int two = mdj_loop_even(&d);
  mdj_loop_set(&d, beats[18].frame, beats[21].frame);
  CHECK(
      two && mdj_loop_even(&d) && beats[18].frame - beats[16].frame != 44100,
      "... in a grid of uneven beats, from one of them to another: even, though no whole number of beats by their length");
  mdj_deck_free(&d);
  /* skips in a loop */
  int stays = 0, in_phase = 0, m = 0;
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < 12; i++) {
      deck(&d, 44100, 44100u * 8 + (uint32_t)i * 1800);
      mdj_master_tempo(&d, k);
      mdj_loop_set(&d, 44100u * 8, 44100u * 8 + 22050);
      d.loop_active = 1;
      d.clk.playing = 1;
      plays(&d, out, 2048, PERIOD);
      const int64_t by = (i % 2 ? 1 : -1) * (4000 + i * 500), from = mdj_deck_heard_pos(&d),
                    to = mdj_deck_moved(&d, by);
      mdj_deck_skip(&d, (uint32_t)to, by);
      m++;
      stays += to >= 44100 * 8 && to < 44100 * 8 + 22050 && d.loop_active;
      in_phase += (to - from - by) % 22050 == 0;
      plays(&d, out, 4096, PERIOD);
      stays -= !d.loop_active || mdj_pos(&d) < 44100u * 8 || mdj_pos(&d) >= 44100u * 8 + 22050 + 2;
      mdj_deck_free(&d);
    }
  CHECK(
      stays == m && in_phase == m,
      "24 skips in a loop of a beat, MASTER TEMPO off and on: the deck stays in it (%d), its place in the beat as asked (%d)",
      stays, in_phase);
  /* a slip's background */
  deck(&d, 44100, 44100u * 8);
  d.clk.playing = 1;
  mdj_slip_set(&d, 1);
  mdj_auto_loop(&d, 1);
  plays(&d, out, 4096, PERIOD);
  const int64_t behind = d.slip_pos;
  mdj_deck_skip(&d, (uint32_t)mdj_deck_moved(&d, 3000), 3000);
  CHECK(d.slipping && d.slip_pos - behind == (int64_t)3000 << 32,
        "a skip in a slip's loop takes the background along, by as much");
  mdj_deck_free(&d);

  /* a scratch in the loop has put the deck beside the background's beat: the skip takes that to its own nearest beat,
   * half of one (11,025 frames) at most */
  static const struct {
    int scratch, by, background;
  } BESIDE[6] = {{5000, -5000, 0},     {5000, -2000, 3000},   {-9000, 9000, 0},
                 {-9000, -4000, 9050}, {2000, -11000, -9000}, {5000, 17050, 0}};

  int own = 0;
  for (int i = 0; i < 6; i++) {
    deck(&d, 44100, 44100u * 8);
    d.clk.playing = 1;
    mdj_slip_set(&d, 1);
    mdj_auto_loop(&d, 1);
    plays(&d, out, 4096, PERIOD);
    mdj_deck_seek(&d, (uint32_t)((int)mdj_pos(&d) + BESIDE[i].scratch));
    const int64_t before = d.slip_pos;
    mdj_deck_skip(&d, (uint32_t)mdj_deck_moved(&d, BESIDE[i].by), BESIDE[i].by);
    const int64_t went = (d.slip_pos - before) / ((int64_t)1 << 32);
    own += d.slipping && llabs(went - BESIDE[i].background) <= 1; /* (a place in the beat is known to 1/65536 of it) */
    mdj_deck_free(&d);
  }
  CHECK(
      own == 6,
      "... and where a scratch in the loop has taken the deck off the background's beat, that goes to its own nearest one, six ways (%d)",
      own);
  deck(&d, 44100, 1);
  d.clk.playing = 1;
  mdj_slip_set(&d, 1);
  mdj_auto_loop(&d, 1);
  plays(&d, out, 2048, PERIOD);
  mdj_deck_skip(&d, (uint32_t)mdj_deck_moved(&d, -9000), -9000);
  CHECK(d.slipping && d.slip_pos == 0 && mdj_pos(&d) >= d.loop_in && mdj_pos(&d) < d.loop_out,
        "... but never to before the start of the track");
  mdj_deck_free(&d);
  free(track);
}

/* ---------- active ---------- */
/* a deck that plays, an ACTIVE LOOP of a beat on its track from ACTIVE_IN on. The deck has run into it and out of it
 * again: it stands 4,000 frames past the in-point */
enum { ACTIVE_IN = 44100 * 8 };

static void active_loop(mdj_deck_t *d, int i, uint32_t in) {
  d->mem_in[i] = in;
  d->mem_out[i] = in + 22050;
  d->mem_active[i] = 1;
  if (d->mem_n <= i)
    d->mem_n = i + 1;
}

static int has_left_it(mdj_deck_t *d) {
  deck(d, 44100, ACTIVE_IN - 1000);
  active_loop(d, 0, ACTIVE_IN);
  d->clk.playing = 1;
  goes_on(d, 2048);
  const int began = d->loop_active;
  mdj_loop_exit(d);
  goes_on(d, ACTIVE_IN + 4000 - mdj_pos(d));
  return began && !d->loop_active;
}

static void skips(mdj_deck_t *d, int by) {
  mdj_deck_skip(d, (uint32_t)((int)mdj_pos(d) + by), by);
}

static int in_its_loop(const mdj_deck_t *d, uint32_t in) {
  const uint32_t at = (uint32_t)(d->clk.pos >> 32);
  return d->loop_active && d->loop_in == in && at >= in && at < d->loop_out;
}

/* put over the in-point: by a skip, by a start; with SLIP on the loop slips, and once the deck has its tempo the
 * background is where the deck is (it has not come to the loop's end yet) */
static void active_over(void) {
  static mdj_deck_t d;
  int in_it = 0, slips = 0;
  long apart = 0;
  for (int k = 0; k < 4; k++) {
    const int start = k & 1, slip = k >> 1;
    deck(&d, 44100, ACTIVE_IN - 3000);
    active_loop(&d, 0, ACTIVE_IN);
    mdj_slip_set(&d, slip);
    d.vinyl = 1;
    d.clk.playing = 1;
    if (start) {
      d.start_frames = 8820;
      d.ramp_dir = 1;
      d.ramp_q16 = 0;
    } else
      goes_on(&d, 512);
    if (start)
      mdj_deck_seek_in_phase(&d, ACTIVE_IN + 2000);
    else
      skips(&d, 5000);
    in_it += in_its_loop(&d, ACTIVE_IN);
    goes_on(&d, 9728);
    in_it += in_its_loop(&d, ACTIVE_IN);
    slips += d.slipping == slip && !d.ramp_dir;
    if (slip)
      apart += labs((long)((d.slip_pos - d.clk.pos) >> 32));
    mdj_deck_free(&d);
  }
  CHECK(
      in_it == 8 && slips == 4 && apart <= 4,
      "put over an ACTIVE LOOP's in-point, by a skip and by a start: the deck is in that loop (%d of 8), and with SLIP on its background sets out with it (%d of 4; %ld frames apart once it has its tempo)",
      in_it, slips, apart);
}

/* put back before one that it has passed: once, twice, and with another one further on */
static void active_back(void) {
  static mdj_deck_t d;
  int left = 0, over = 0, twice = 0, next = 0;
  left += has_left_it(&d);
  skips(&d, -6000);
  goes_on(&d, 8192);
  over = !d.loop_active && mdj_pos(&d) > ACTIVE_IN + 6000;
  mdj_deck_free(&d);
  for (int by = -2000; by <= 4000; by += 6000) {
    left += has_left_it(&d);
    skips(&d, -6000);
    goes_on(&d, 512);
    skips(&d, by);
    const int on = !d.loop_active;
    goes_on(&d, 8192);
    twice += on && !d.loop_active && mdj_pos(&d) > ACTIVE_IN + 4000;
    mdj_deck_free(&d);
  }
  left += has_left_it(&d);
  active_loop(&d, 1, ACTIVE_IN + 5000);
  skips(&d, -6000);
  goes_on(&d, 8192);
  next = in_its_loop(&d, ACTIVE_IN + 5000);
  mdj_deck_free(&d);
  CHECK(
      left == 4 && over && twice == 2 && next,
      "put back before an ACTIVE LOOP that it has left, the deck plays over it (%d), and after a second skip, back or on over it, as well (%d of 2); the next one, where the deck has not been, begins (%d)",
      over, twice, next);
}

/* whatever else takes the deck back before it: a jump (a hot cue), also one with a start of ours right behind it; a
 * hand on the platter; a loop that turns round */
static void active_again(void) {
  static mdj_deck_t d;
  int left = 0, begins[4] = {0, 0, 0, 0};
  for (int k = 0; k < 4; k++) {
    left += has_left_it(&d);
    skips(&d, -3000);
    goes_on(&d, 256);
    d.vinyl = 1;
    if (k < 2)
      mdj_deck_seek(&d, ACTIVE_IN - 5000);
    if (k == 1)
      mdj_deck_seek_in_phase(&d, ACTIVE_IN - 4000);
    if (k == 2) {
      mdj_jog(&d, 0, 1000, 1);
      for (int i = 0; i < 80; i++) { /* (a third of a second back, and it stands) */
        mdj_jog(&d, i < 40 ? -9 : 0, 1000, 1);
        goes_on(&d, 44);
      }
      mdj_jog(&d, 0, 1000, 0);
      left -= mdj_pos(&d) >= ACTIVE_IN;
    }
    if (k == 3) {
      mdj_loop_set(&d, ACTIVE_IN - 5000, ACTIVE_IN + 3000);
      d.loop_active = 1;
      goes_on(&d, 4096);
      left -= mdj_pos(&d) >= ACTIVE_IN; /* (it has turned round) */
      mdj_loop_exit(&d);
    }
    goes_on(&d, k == 2 ? 44100 : 22050);
    begins[k] = in_its_loop(&d, ACTIVE_IN);
    mdj_deck_free(&d);
  }
  CHECK(
      left == 4 && begins[0] && begins[1] && begins[2] && begins[3],
      "whatever else takes the deck back before it, it begins again: a jump (%d), a start right behind that jump (%d), a hand (%d), a loop around it (%d)",
      begins[0], begins[1], begins[2], begins[3]);
}

/* put on its start, or up to 93 ms before it: a hot cue on a deck that plays, and PLAY from a cue point there, with
 * MASTER TEMPO off and on, whose first block takes the clock 95 ms on. It begins as on a CDJ-2000NXS2 (18 of 18). And
 * BEAT SYNC puts the deck a little on from the start as it sets out, or back before it */
static void active_at_once(void) {
  static const int BEFORE[5] = {0, 1, 176, 2205, 4100};
  static mdj_deck_t d;
  int begins[2] = {0, 0}, synced = 0;
  for (int k = 0; k < 5 * 4; k++) {
    const uint32_t from = ACTIVE_IN - (uint32_t)BEFORE[k / 4];
    deck(&d, 44100, k & 1 ? from : 44100u * 20);
    active_loop(&d, 0, ACTIVE_IN);
    mdj_master_tempo(&d, k >> 1 & 1);
    d.follows = 0;
    d.hot[0] = from;
    d.clk.playing = !(k & 1);
    goes_on(&d, 40 * PERIOD);
    if (k & 1)
      mdj_play_pause(&d);
    else
      mdj_hot_press(&d, 0, 0);
    goes_on(&d, 200 * PERIOD); /* (twice round) */
    begins[k & 1] += in_its_loop(&d, ACTIVE_IN);
    mdj_deck_free(&d);
  }
  for (int k = 0; k < 2; k++) {
    deck(&d, 44100, ACTIVE_IN);
    active_loop(&d, 0, ACTIVE_IN);
    goes_on(&d, 40 * PERIOD);
    d.clk.playing = 1;
    mdj_deck_seek_in_phase(&d, k ? ACTIVE_IN + 2000 : ACTIVE_IN - 2000);
    goes_on(&d, 20 * PERIOD);
    synced += in_its_loop(&d, ACTIVE_IN);
    mdj_deck_free(&d);
  }
  /* (it stands on the start, the loop armed as after RELOOP, and the DJ leaves it; then a cue brings it there again) */
  deck(&d, 44100, ACTIVE_IN);
  active_loop(&d, 0, ACTIVE_IN);
  mdj_loop_set(&d, ACTIVE_IN, ACTIVE_IN + 22050);
  d.loop_active = 1;
  goes_on(&d, 40 * PERIOD);
  mdj_loop_leave(&d);
  goes_on(&d, 40 * PERIOD);
  mdj_play_pause(&d);
  goes_on(&d, 20 * PERIOD);
  const int left = !d.loop_active;
  d.hot[0] = ACTIVE_IN;
  mdj_hot_press(&d, 0, 0);
  goes_on(&d, 200 * PERIOD);
  const int again = in_its_loop(&d, ACTIVE_IN);
  mdj_deck_free(&d);
  CHECK(
      begins[0] == 10 && begins[1] == 10 && synced == 2 && left && again,
      "on an ACTIVE LOOP's start, and 1 frame to 93 ms before it, MASTER TEMPO off and on: a hot cue takes it (%d of 10), and so does PLAY (%d of 10), also where BEAT SYNC moves that start (%d of 2); left there by the button before PLAY it does not begin (%d), until the next cue there (%d)",
      begins[0], begins[1], synced, left, again);
}

static void part_active(void) {
  track = tone(44100);
  active_over();
  active_at_once();
  active_back();
  active_again();
  free(track);
}

/* ---------- ramp ---------- */
/* two decks, one with its tempo at once and one that spins up, both starting `wait` frames into a period: how far apart
 * they are in the end, against mdj_ramp_cost */
static void costs_what_it_says(void) {
  static int16_t out[4096 * 2];
  static mdj_deck_t d[2];
  track = tone(44100);
  double worst = 0;
  for (int len = 2646; len <= 22050; len += 9702)
    for (uint32_t wait = 1; wait < 512; wait += 23) {
      double at[2] = {0, 0}, cost = 0;
      for (int k = 0; k < 2; k++) {
        deck(&d[k], 44100, 44100u * 5);
        d[k].start_frames = len;
        d[k].clk.playing = 1;
        if (k) {
          d[k].ramp_dir = 1;
          d[k].ramp_q16 = 0;
          cost = (double)mdj_ramp_cost(&d[k]);
        }
        mdj_quiet_wait(&d[k], wait);
        for (int n = 0; n < 120; n++)
          mdj_deck_render(&d[k], out, PERIOD);
        at[k] = (double)d[k].clk.pos / 4294967296.0;
        mdj_deck_free(&d[k]);
      }
      worst = fmax(worst, fabs(at[0] - at[1] - cost));
    }
  CHECK(
      worst < 32,
      "a spin-up of 60, 280 and 500 ms from anywhere in a period costs what the deck says, within %.0f frames (%.2f ms)",
      worst, worst / 44.1);
  free(track);
}

/* with MASTER TEMPO: BEAT SYNC goes by the deck's line, that is the place said to be heard, less what the spin-up still
 * costs. At every moment of a start, and while the stretcher still holds some of it, the place where the deck is in the
 * end follows from that line at the tempo */
static void its_line(void) {
  static int16_t out[PERIOD * 2];
  static mdj_deck_t d;
  static double line[250];
  track = tone(44100);
  double worst = 0;
  for (int len = 2646; len <= 44100; len += 10363) {
    deck(&d, 44100, 44100u * 5);
    mdj_master_tempo(&d, 1);
    d.start_frames = len;
    d.clk.playing = 1;
    d.ramp_dir = 1;
    d.ramp_q16 = 0;
    for (int n = 0; n < 250; n++) {
      mdj_deck_render(&d, out, PERIOD);
      line[n] = (double)mdj_deck_heard_pos(&d) - mdj_ramp_cost(&d) - (n + 1) * PERIOD;
    }
    for (int n = 0; n < 250; n++)
      worst = fmax(worst, fabs(line[n] - line[249]));
    mdj_deck_free(&d);
  }
  CHECK(
      worst < 64,
      "MASTER TEMPO, a spin-up of 60 ms to a second: at every period of it, and after it, the deck is on the line on which it ends, within %.0f frames (%.2f ms)",
      worst, worst / 44.1);
  free(track);
}

static void part_ramp(void) {
  costs_what_it_says();
  its_line();
}

static const struct {
  const char *name;
  void (*run)(void);
} PART[] = {{"edge", part_edge}, {"quiet", part_quiet},   {"aim", part_aim},
            {"loop", part_loop}, {"active", part_active}, {"ramp", part_ramp}};

int main(int argc, char **argv) {
  int ran = 0;
  for (size_t i = 0; i < sizeof PART / sizeof PART[0]; i++) {
    if (argc > 1 && strcmp(argv[1], PART[i].name))
      continue;
    printf("[%s]\n", PART[i].name);
    PART[i].run();
    ran++;
  }
  if (!ran) {
    printf("no part \"%s\"\n", argv[1]);
    return 2;
  }
  return verdict();
}
