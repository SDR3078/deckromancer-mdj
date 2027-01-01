/* deck_test — behavioural tests for mdj_deck.h against CDJ semantics (host, no hardware) */
#include "dj/mdj_deck.h"
#include "only_tests.h"
#include "dj/mdj_keyname.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#define RATE 44100

/* 20 s ramp track so position is readable from sample value: L = frame/8 (as int16 wraps), R = -L */
static int16_t *make_track(uint32_t frames) {
  int16_t *t = malloc(frames * 4);
  for (uint32_t i = 0; i < frames; i++) {
    t[i * 2] = (int16_t)((i / 8) & 0x7fff);
    t[i * 2 + 1] = -t[i * 2];
  }
  return t;
}

/* grid: 128 BPM from frame 0 (beat len = 44100*60/128 = 20671.875 -> int math 20671) */
static mdj_grid_t make_grid(uint32_t frames) {
  uint32_t bl = (uint32_t)((uint64_t)RATE * 6000 / 12800);
  uint32_t n = frames / bl;
  mdj_grid_t g;
  g.b = malloc(n * sizeof(mdj_beat_t));
  g.n = n;
  for (uint32_t i = 0; i < n; i++) {
    g.b[i].frame = i * bl;
    g.b[i].bpm100 = 12800;
    g.b[i].beat = (uint8_t)((i % 4) + 1);
  }
  return g;
}

/* [20]: render nper 256-frame periods (with the hand on the platter, still, when jog); read what is heard: the median
 * of 64 samples of a ramp source over 0.37 s, as a source frame, and the output frame in the middle of them */
static void slip_rend(mdj_deck_t *d, int nper, int jog, uint64_t *out) {
  static int16_t b[256 * 2];
  for (int i = 0; i < nper; i++) {
    if (jog)
      mdj_jog(d, 0, 5805, 1);
    mdj_deck_render(d, b, 256);
    *out += 256;
  }
}

static void slip_heard(mdj_deck_t *d, uint64_t *out, uint32_t step, double *f, uint64_t *o) {
  static int16_t b[256 * 2];
  int v[64];
  for (int k = 0; k < 64; k++) {
    mdj_deck_render(d, b, 256);
    *out += 256;
    v[k] = b[128 * 2];
  }
  for (int x = 1; x < 64; x++) {
    int y = v[x], z = x;
    while (z > 0 && v[z - 1] > y) {
      v[z] = v[z - 1];
      z--;
    }
    v[z] = y;
  }
  *f = (double)v[32] * step;
  *o = *out - 32 * 256 + 128;
}

static void run(mdj_deck_t *d, uint32_t frames) {
  static int16_t buf[1024 * 2];
  while (frames) {
    uint32_t n = frames > 1024 ? 1024 : frames;
    mdj_deck_render(d, buf, n);
    frames -= n;
  }
}

/* [21]: a ramp that names its frame: L = (frame & 0xffff) - 32768, R = frame >> 16; read back from an output frame
 * (interpolated between frames, the source position it was read at) */
static double ramp_at(const int16_t *b, int i) {
  return (double)b[i * 2 + 1] * 65536.0 + (double)b[i * 2] + 32768.0;
}

/* [8d], [19]: the source the clock uses per output frame, the least-squares slope through its position read after every
 * block. Since Addendum 76 the stretcher (SoundTouch's TDStretch) has the clock render a sequence's input and its seek
 * at a time, up to ~4000 frames: two readings 3 s apart carried up to 2.8 % of that swing (the WSOLA's 30 ms hops ~1
 * %); the line through a reading a block does not. The purpose and the tolerances as they were */
typedef struct {
  double n, sx, sy, sxx, sxy, p0, out;
} fit_t;

static void fit_start(fit_t *f, const mdj_deck_t *d) {
  memset(f, 0, sizeof *f);
  f->p0 = (double)mdj_clock_frame(&d->clk);
}

static void fit_add(fit_t *f, const mdj_deck_t *d, uint32_t n) {
  f->out += n;
  double x = f->out, y = (double)mdj_clock_frame(&d->clk) - f->p0;
  f->n++;
  f->sx += x;
  f->sy += y;
  f->sxx += x * x;
  f->sxy += x * y;
}

static double fit_slope(const fit_t *f) {
  return (f->n * f->sxy - f->sx * f->sy) / (f->n * f->sxx - f->sx * f->sx);
}

int main(void) {
  uint32_t F = RATE * 20;
  int16_t *src = make_track(F);
  mdj_grid_t g = make_grid(F);
  uint32_t BL = (uint32_t)((uint64_t)RATE * 6000 / 12800);
  mdj_deck_t d;

  printf("[1] quantized cue + back-cue\n");
  /* paused at beat 3 + 500 frames */
  mdj_deck_init(&d, src, F, RATE, g);
  mdj_clock_seek(&d.clk, 3 * BL + 500);
  mdj_cue_press(&d);
  mdj_cue_release(&d);
  CHECK(d.cue == 3 * BL, "CUE while paused snaps to nearest beat: cue=%u (beat3=%u)", d.cue, 3 * BL);
  d.clk.playing = 1;
  run(&d, RATE);
  CHECK(mdj_pos(&d) > d.cue + RATE - 10, "played 1s from cue: pos=%u", mdj_pos(&d));
  mdj_cue_press(&d);
  CHECK(mdj_pos(&d) == d.cue && !d.clk.playing, "CUE while playing -> back to cue, paused");

  printf("[2] cue stutter (hold CUE)\n");
  mdj_cue_press(&d);
  run(&d, RATE / 2);
  CHECK(d.clk.playing && mdj_pos(&d) > d.cue + RATE / 2 - 10, "held CUE plays from cue: pos=%u", mdj_pos(&d));
  mdj_cue_release(&d);
  CHECK(mdj_pos(&d) == d.cue && !d.clk.playing, "release -> back at cue, paused");

  printf("[3] hot cues (store / jump+play / shift-delete)\n");
  mdj_clock_seek(&d.clk, 7 * BL + 100);
  mdj_hot_press(&d, 0, 0);
  CHECK(d.hot[0] == 7 * BL, "HOT1 empty -> stores snapped: %u", d.hot[0]);
  mdj_clock_seek(&d.clk, 1);
  d.clk.playing = 0;
  mdj_hot_press(&d, 0, 0);
  CHECK(mdj_pos(&d) == 7 * BL && d.clk.playing, "HOT1 set -> jump & play");
  mdj_hot_press(&d, 0, 1);
  CHECK(d.hot[0] == MDJ_NOCUE, "SHIFT+HOT1 -> deleted");

  printf("[4] auto loop 4 beats, quantized, wraps; halve/double; exit\n");
  mdj_clock_seek(&d.clk, 10 * BL + 300);
  d.clk.playing = 1;
  mdj_auto_loop(&d, 4);
  CHECK(d.loop_in == 10 * BL && d.loop_out == 14 * BL, "loop in/out = beats 10..14: %u..%u", d.loop_in, d.loop_out);
  run(&d, 6 * BL);
  uint32_t p = mdj_pos(&d);
  CHECK(p >= d.loop_in && p < d.loop_out, "after 6 beats of playback still inside loop: pos=%u", p);
  mdj_loop_halve(&d);
  CHECK(d.loop_out == 12 * BL, "halve -> 10..12");
  mdj_loop_double(&d);
  CHECK(d.loop_out == 14 * BL, "double -> 10..14");
  mdj_loop_exit(&d);
  run(&d, 5 * BL);
  CHECK(mdj_pos(&d) > d.loop_out, "exit -> plays past loop_out: pos=%u", mdj_pos(&d));

  printf("[5] manual loop in/out with quantize\n");
  mdj_clock_seek(&d.clk, 20 * BL + 900);
  mdj_loop_in(&d);
  CHECK(d.loop_in == 20 * BL, "IN snaps: %u", d.loop_in);
  mdj_clock_seek(&d.clk, 22 * BL - 400);
  mdj_loop_out(&d);
  CHECK(d.loop_out == 22 * BL && d.loop_active, "OUT snaps & activates: %u", d.loop_out);

  printf("[6] slip: loop then exit lands where track would have been\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.clk.playing = 1;
  mdj_slip_set(&d, 1);
  mdj_clock_seek(&d.clk, 5 * BL);
  d.slip_pos = d.clk.pos;
  /* 8 beats looping 1 beat */
  run(&d, 2 * BL);
  mdj_auto_loop(&d, 1);
  run(&d, 8 * BL);
  mdj_loop_exit(&d);
  mdj_slip_exit(&d);
  uint32_t expect = 5 * BL + 10 * BL;
  CHECK(mdj_pos(&d) >= expect - 2 && mdj_pos(&d) <= expect + 2, "slip exit pos=%u expected %u (5+2+8 beats)",
        mdj_pos(&d), expect);

  printf(
      "[7] jog nudge (not touched): a push speeds the deck up, back to exactly 1.0x when it stops (test player 6b: the CDJ's, mdj_nudge.h)\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, RATE);
  d.ticks_per_rev = 3840;
  /* forward ticks for 80 ms: 20 a read 2 ms apart, 937.5 degrees a second (the CDJ's movement check: a whole 60 ms
   * block of them first) */
  for (int i = 0; i < 40; i++) {
    mdj_deck_nudge_read(&d, +20, 2000);
    mdj_jog_apply(&d, 512);
  }
  CHECK(d.clk.jog_q16 > 65536, "nudge raises rate: jog=%.3fx", d.clk.jog_q16 / 65536.0);
  for (int i = 0; i < 200; i++) {
    mdj_deck_nudge_read(&d, 0, 2000);
    mdj_jog_apply(&d, 512);
  }
  CHECK(d.clk.jog_q16 == 65536, "back to 1.0x: jog=%.4fx", d.clk.jog_q16 / 65536.0);

  printf("[8] vinyl scratch: touch+stop holds, touch+reverse rewinds, release resumes\n");
  mdj_clock_seek(&d.clk, 5 * RATE);
  uint32_t p0 = mdj_pos(&d);
  /* touched, platter stopped, 80ms */
  for (int i = 0; i < 40; i++) {
    mdj_jog(&d, 0, 2000, 1);
    run(&d, 88);
  }
  CHECK(mdj_pos(&d) == p0, "touched+stopped: position holds (%u)", mdj_pos(&d));
  /* nominal ticks per 2ms at 33.33rpm, 2048 ticks/rev = 2048*0.5556/1000*2 = 2.27 -> -5 ticks = ~ -2.2x */
  for (int i = 0; i < 50; i++) {
    mdj_jog(&d, -5, 2000, 1);
    run(&d, 88);
  }
  CHECK(mdj_pos(&d) < p0, "touched+reverse: rewinds (%u < %u)", mdj_pos(&d), p0);
  uint32_t p1 = mdj_pos(&d);
  for (int i = 0; i < 50; i++) {
    mdj_jog(&d, 0, 2000, 0);
    run(&d, 88);
  }
  CHECK(mdj_pos(&d) > p1, "release: resumes forward (%u > %u)", mdj_pos(&d), p1);
  /* scratch rate at nominal platter speed should be ~1.0x: feed exactly nominal ticks (velocity model: the rate follows
   * the ticks alone) */
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 0;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, RATE);
  d.jog_vel_q16 = 65536;
  /* nominal ticks per 10ms = 2048 * 33.33/60 /100 = 11.38 -> alternate 11/12 */
  for (int i = 0; i < 100; i++) {
    mdj_jog(&d, (i % 2) ? 12 : 11, 10000, 1);
    mdj_jog_apply(&d, 512);
  }
  CHECK(abs(d.clk.jog_q16 - 65536) < 2000, "velocity model: platter at nominal speed -> rate ~1.0x: %.3fx",
        d.clk.jog_q16 / 65536.0);
  /* position tracking (Addendum 52) follows the hand's POSITION: at nominal speed, with the audio rendered, 1 s of
   * hand = 1 s of audio */
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 1;
  d.vinyl = 1;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, RATE);
  mdj_jog(&d, 0, 2000, 0);
  uint32_t pn = mdj_pos(&d);
  /* 2048 ticks/rev: 2.275 ticks per 2 ms -> 2,2,2,3 */
  for (int i = 0; i < 500; i++) {
    mdj_jog(&d, (i % 4) ? 2 : 3, 2000, 1);
    run(&d, 88);
  }
  CHECK(mdj_pos(&d) - pn > RATE - RATE / 50 && mdj_pos(&d) - pn < RATE + RATE / 50,
        "position tracking: 1 s of platter at nominal speed -> %.3f s of audio", (mdj_pos(&d) - pn) / (double)RATE);
/* the Addendum 52 review's structural cases: a clock move the hand did not make must not be mistaken for hand
 * movement */
/* the hand at nominal speed (2048 ticks/rev: 2.275 ticks per 2 ms) */
#define HAND(polls)                        \
  for (int i = 0; i < (polls); i++) {      \
    mdj_jog(&d, (i % 4) ? 2 : 3, 2000, 1); \
    run(&d, 88);                           \
  }
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 1;
  d.vinyl = 1;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, 5 * RATE);
  mdj_reverse(&d, 1);
  mdj_jog(&d, 0, 2000, 0);
  pn = mdj_pos(&d);
  HAND(500);
  CHECK(pn - mdj_pos(&d) > RATE - RATE / 50 && pn - mdj_pos(&d) < RATE + RATE / 50,
        "DIRECTION REV under the hand: 1 s of forward hand -> %.3f s of audio BACKWARDS (not a runaway)",
        (pn - mdj_pos(&d)) / (double)RATE);
  mdj_reverse(&d, 0);
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 1;
  d.vinyl = 1;
  d.quantize = 0;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, RATE);
  mdj_auto_loop(&d, -4);
  mdj_jog(&d, 0, 2000, 0);
  {
    int64_t rmax = 0;
    int inside = 1;
    for (int i = 0; i < 500; i++) {
      mdj_jog(&d, (i % 4) ? 2 : 3, 2000, 1);
      run(&d, 88);
      int64_t r = d.clk.rate_q32 < 0 ? -d.clk.rate_q32 : d.clk.rate_q32;
      if (r > rmax)
        rmax = r;
      if (mdj_pos(&d) < d.loop_in || mdj_pos(&d) > d.loop_out + 64)
        inside = 0;
    }
    CHECK(
        d.loop_active && inside && rmax < (int64_t)(1.5 * 4294967296.0),
        "the hand at nominal speed inside a 1/4-beat loop (%u frames, far below half a revolution): stays inside, peak rate %.2fx (the wraps are not hand movement; it spun at 16x before the review)",
        d.loop_out - d.loop_in, rmax / 4294967296.0);
  }
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 1;
  d.vinyl = 1;
  d.quantize = 0;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, 10 * BL);
  mdj_slip_set(&d, 1);
  d.hot[0] = 2 * BL;
  mdj_jog(&d, 0, 2000, 0);
  HAND(100);
  mdj_hot_press(&d, 0, 0);
  HAND(100);
  CHECK(mdj_pos(&d) > 2 * BL + RATE / 5 - RATE / 50 && mdj_pos(&d) < 2 * BL + RATE / 5 + RATE / 50,
        "slip hot cue under the hand: 0.2 s of hand -> 0.2 s on from the cue (%.3f s)",
        (mdj_pos(&d) - 2 * BL) / (double)RATE);
  mdj_hot_release(&d, 0);
  {
    uint32_t p = mdj_pos(&d);
    HAND(100);
    CHECK(
        p > 10 * BL + RATE * 2 / 5 - RATE / 25 && p < 10 * BL + RATE * 2 / 5 + RATE / 25 &&
            mdj_pos(&d) > p + RATE / 5 - RATE / 50 && mdj_pos(&d) < p + RATE / 5 + RATE / 50,
        "its release lands on the shadow (%.3f s past beat 10, expect 0.4) and the hand carries on from there (+%.3f s, expect 0.2), not back to the estimate",
        (p - 10 * BL) / (double)RATE, (mdj_pos(&d) - p) / (double)RATE);
  }
  mdj_slip_set(&d, 0);
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 1;
  d.vinyl = 1;
  d.clk.playing = 1;
  d.clk.pitch_q16 = 0;
  mdj_clock_seek(&d.clk, 5 * RATE);
  mdj_jog(&d, 0, 2000, 0);
  pn = mdj_pos(&d);
  HAND(250);
  CHECK(mdj_pos(&d) - pn > RATE / 2 - RATE / 50 && mdj_pos(&d) - pn < RATE / 2 + RATE / 50,
        "the tempo fader at WIDE -100 %% (pitch 0): 0.5 s of hand -> %.3f s of audio (the hand's speed is the rate)",
        (mdj_pos(&d) - pn) / (double)RATE);
  d.clk.pitch_q16 = 65536;
  mdj_deck_init(&d, src, F, RATE, g);
  d.scratch_model = 1;
  d.vinyl = 1;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, RATE / 10);
  mdj_jog(&d, 0, 2000, 0);
  for (int i = 0; i < 250; i++) {
    mdj_jog(&d, -5, 2000, 1);
    run(&d, 88);
  }
  CHECK(mdj_pos(&d) == 1, "pulled back past the start: the clock holds at frame 1 (%u)", mdj_pos(&d));
  HAND(100);
  CHECK(mdj_pos(&d) > 1 + RATE / 5 - RATE / 25 && mdj_pos(&d) < 1 + RATE / 5 + RATE / 25,
        "the hand turns forward: the audio follows at once (%.3f s in 0.2 s), what the hold swallowed is not owed",
        (mdj_pos(&d) - 1) / (double)RATE);
#undef HAND
  printf("[8b] SLIP PAUSE (Addendum 52) with a hot loop, PLAY during the brake\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 0;
  mdj_clock_seek(&d.clk, 10 * BL);
  d.clk.playing = 1;
  mdj_slip_set(&d, 1);
  run(&d, BL);
  mdj_play_pause(&d);
  CHECK(!d.clk.playing && d.slip_paused && d.slipping, "SLIP PAUSE: paused, the shadow running");
  run(&d, BL);
  d.hot[1] = 3 * BL;
  d.hot_out[1] = 4 * BL;
  mdj_hot_press(&d, 1, 0);
  run(&d, BL * 3 / 2);
  CHECK(d.clk.playing && !d.loop_active && mdj_pos(&d) > 4.5 * BL - 300 && mdj_pos(&d) < 4.5 * BL + 300,
        "a hot loop of a beat pressed meanwhile: in SLIP it is a plain cue, and plays past the loop's end (beat %.2f)",
        (double)mdj_pos(&d) / BL);
  mdj_hot_release(&d, 1);
  CHECK(d.clk.playing && !d.slip_paused && !d.slipping && mdj_pos(&d) > 13.5 * BL - 300 &&
            mdj_pos(&d) < 13.5 * BL + 300,
        "its release: the track plays on, where it would have been (beat %.2f, expect 13.5 = 10+1+2.5)",
        (double)mdj_pos(&d) / BL);
  mdj_play_pause(&d);
  CHECK(!d.clk.playing && d.slip_paused && d.slipping, "PLAY/PAUSE again pauses (slip on: a new SLIP PAUSE)");
  mdj_slip_set(&d, 0);
  CHECK(!d.slip_paused && !d.clk.playing, "SLIP off: an ordinary paused deck");
  mdj_deck_init(&d, src, F, RATE, g);
  d.vinyl = 1;
  d.brake_frames = RATE / 2;
  d.start_frames = RATE / 4;
  mdj_clock_seek(&d.clk, 10 * BL);
  d.clk.playing = 1;
  mdj_slip_set(&d, 1);
  run(&d, BL);
  mdj_play_pause(&d);
  run(&d, RATE / 4);
  CHECK(d.clk.playing && d.ramp_dir == -1 && d.slip_paused && d.slipping,
        "SLIP PAUSE with a 500 ms brake: braking, the pause flagged, the shadow running");
  {
    int32_t rq = d.ramp_q16;
    mdj_play_pause(&d);
    CHECK(d.clk.playing && d.ramp_dir == 1 && !d.slip_paused && !d.slipping && d.ramp_q16 == rq && rq < 60000 &&
              rq > 20000,
          "PLAY halfway through the brake: on the shadow, spinning up from %.2fx, not from 0", rq / 65536.0);
  }
  mdj_slip_set(&d, 0);
  printf("[8c] ACTIVE LOOP, memory-cue names, beat countdown (Addendum 53)\n");
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c = &C.c[C.n++];
    c->hot = 0;
    c->type = 2;
    c->status = 4;
    c->time_ms = (uint32_t)((uint64_t)8 * BL * 1000 / RATE);
    c->loop_ms = (uint32_t)((uint64_t)12 * BL * 1000 / RATE);
    snprintf(c->comment, sizeof c->comment, "DROP");
    c = &C.c[C.n++];
    c->hot = 0;
    c->type = 1;
    c->time_ms = (uint32_t)((uint64_t)20 * BL * 1000 / RATE);
    snprintf(c->comment, sizeof c->comment, "BREAK");
    mdj_deck_init(&d, src, F, RATE, g);
    d.quantize = 0;
    mdj_deck_load_cues(&d, &C);
    CHECK(d.mem_n == 2 && d.mem_active[0] && !d.mem_active[1] && !strcmp(d.mem_name[0], "DROP") &&
              !strcmp(d.mem_name[1], "BREAK"),
          "two memory points loaded: an active loop named DROP at beat 8, a cue named BREAK at beat 20");
    {
      uint32_t bars = 9, beats = 9;
      mdj_clock_seek(&d.clk, 6 * BL);
      int has = mdj_mem_countdown(&d, &bars, &beats);
      CHECK(has && bars == 0 && beats == 2, "countdown from beat 6 to the loop at beat 8: %u.%u (expect 0.2)", bars,
            beats);
      mdj_clock_seek(&d.clk, 2 * BL);
      mdj_mem_countdown(&d, &bars, &beats);
      CHECK(bars == 1 && beats == 2, "from beat 2: %u.%u (expect 1.2 = 6 beats)", bars, beats);
      mdj_clock_seek(&d.clk, 25 * BL);
      CHECK(!mdj_mem_countdown(&d, &bars, &beats), "past the last memory point: no countdown");
    }
    d.clk.playing = 1;
    mdj_clock_seek(&d.clk, 6 * BL);
    run(&d, 4 * BL);
    CHECK(d.loop_active && d.loop_in == d.mem_in[0] && d.loop_out == d.mem_out[0] && mdj_pos(&d) >= d.loop_in &&
              mdj_pos(&d) < d.loop_out,
          "playing across beat 8 engaged the active loop 8..12 (pos beat %.2f)", (double)mdj_pos(&d) / BL);
    run(&d, 8 * BL);
    CHECK(d.loop_active && mdj_pos(&d) >= d.loop_in && mdj_pos(&d) < d.loop_out, "still looping 8 beats later");
    mdj_loop_exit(&d);
    run(&d, 2 * BL + 2048);
    CHECK(!d.loop_active && mdj_pos(&d) > 12 * BL, "LOOP EXIT: plays on past the out point (beat %.2f), not re-armed",
          (double)mdj_pos(&d) / BL);
    mdj_deck_seek(&d, 8 * BL);
    run(&d, BL);
    CHECK(!d.loop_active, "a seek straight onto the in-point is a relocation, not a crossing: no loop");
    mdj_deck_seek(&d, 7 * BL);
    run(&d, 2 * BL);
    CHECK(d.loop_active, "back before it and across again: engaged again");
    mdj_loop_exit(&d);
    mdj_deck_seek(&d, 7 * BL);
    mdj_jog(&d, 0, 2000, 1);
    for (int i = 0; i < 300; i++) {
      mdj_jog(&d, (i % 4) ? 2 : 3, 2000, 1);
      run(&d, 88);
    }
    CHECK(!d.loop_active && mdj_pos(&d) > 8 * BL, "crossed under the hand (scratch, pos beat %.2f): not engaged",
          (double)mdj_pos(&d) / BL);
    mdj_jog(&d, 0, 2000, 0);
    mdj_deck_seek(&d, 9 * BL);
    mdj_reverse(&d, 1);
    run(&d, 2 * BL);
    CHECK(!d.loop_active && mdj_pos(&d) < 8 * BL, "crossed backwards (REV): not engaged");
    mdj_reverse(&d, 0);
    mdj_slip_set(&d, 1);
    mdj_deck_seek(&d, 7 * BL);
    run(&d, 2 * BL);
    CHECK(d.loop_active && d.slipping, "with SLIP on the engaged loop slips (the shadow runs on)");
    mdj_loop_exit(&d);
    mdj_slip_set(&d, 0);
    mdj_cues_t E;
    mdj_deck_export_cues(&d, &C, &E);
    int keep = 0;
    for (int i = 0; i < E.n; i++)
      if (E.c[i].hot == 0 && E.c[i].type == 2 && E.c[i].status == 4 && !strcmp(E.c[i].comment, "DROP"))
        keep = 1;
    CHECK(keep, "the export for write-back keeps the active flag and the name");
    d.cue = 30 * BL;
    mdj_mem_store(&d);
    CHECK(d.mem_n == 3 && !d.mem_active[2] && !d.mem_name[2][0] && d.mem_active[0] && !strcmp(d.mem_name[0], "DROP"),
          "MEMORY stores a plain point after them; the lists stay in step");
    d.cue = 4 * BL;
    mdj_mem_store(&d);
    CHECK(d.mem_n == 4 && !d.mem_active[0] && d.mem_active[1] && !strcmp(d.mem_name[1], "DROP"),
          "... and one before them: the flags and names move with the points");
    mdj_clock_seek(&d.clk, 4 * BL + 100);
    mdj_mem_delete(&d);
    CHECK(d.mem_n == 3 && d.mem_active[0] && !strcmp(d.mem_name[0], "DROP"),
          "DELETE of the point before: the loop is first again, still active and named");
  }

  printf(
      "[8d] KEY SHIFT + KEY SYNC (Addendum 53): the pitch moves by 2^(n/12), the tempo does not; the Camelot math\n");
  {
    int16_t *tone = malloc((size_t)F * 4);
    for (uint32_t i = 0; i < F; i++) {
      int v = (int)lrint(0.5 * sin(2 * M_PI * 440.0 * i / RATE) * 32767);
      tone[i * 2] = tone[i * 2 + 1] = (int16_t)v;
    }
    static int16_t ob[RATE * 2 * 2];
#define ZC_HZ(buf, n)                                       \
  ({                                                        \
    int zc = 0;                                             \
    for (uint32_t _i = 0; _i + 1 < (n); _i++)               \
      if (((buf)[_i * 2] < 0) != ((buf)[(_i + 1) * 2] < 0)) \
        zc++;                                               \
    (double)zc / 2.0 * RATE / (n);                          \
  })
#define RENDER_1S(out)                                  \
  do {                                                  \
    for (int _b = 0; _b < RATE / 1024; _b++)            \
      mdj_deck_render(&d, (out) + _b * 1024 * 2, 1024); \
  } while (0)
/* 3 s more, each second into `out` as RENDER_1S does; the source used per second of output (fit_slope, above) */
#define USED_3S(out)                                      \
  ({                                                      \
    fit_t _f;                                             \
    fit_start(&_f, &d);                                   \
    for (int _s = 0; _s < 3; _s++)                        \
      for (int _b = 0; _b < RATE / 1024; _b++) {          \
        mdj_deck_render(&d, (out) + _b * 1024 * 2, 1024); \
        fit_add(&_f, &d, 1024);                           \
      }                                                   \
    fit_slope(&_f) * RATE;                                \
  })
    /* the source consumed per second of output, measured after a 1 s warm-up (the stretcher reads ~50 ms ahead of what
     * it has output; that look-ahead must not count) */
    mdj_deck_init(&d, tone, F, RATE, g);
    d.clk.playing = 1;
    mdj_clock_seek(&d.clk, RATE);
    mdj_key_shift_set(&d, 12);
    RENDER_1S(ob);
    uint32_t p0;
    double used = USED_3S(ob), hz = ZC_HZ(ob + RATE / 4 * 2, RATE / 2);
    CHECK(hz > 860 && hz < 900 && used > RATE * 98 / 100 && used < RATE * 102 / 100,
          "+12 semitones, keylock off: 440 Hz -> %.0f Hz, 3 s of output used %.3f s of source per second (tempo kept)",
          hz, used / (double)RATE);
    mdj_key_shift_set(&d, -12);
    RENDER_1S(ob);
    used = USED_3S(ob);
    hz = ZC_HZ(ob + RATE / 4 * 2, RATE / 2);
    CHECK(hz > 210 && hz < 230 && used > RATE * 98 / 100 && used < RATE * 102 / 100,
          "-12 semitones: %.0f Hz, %.3f s of source per second", hz, used / (double)RATE);
    mdj_key_shift_set(&d, 0);
    d.clk.pitch_q16 = 65536 + 5243;
    mdj_clock_update_rate(&d.clk);
    p0 = mdj_pos(&d);
    RENDER_1S(ob);
    used = mdj_pos(&d) - p0;
    hz = ZC_HZ(ob + RATE / 4 * 2, RATE / 2);
    CHECK(!d.key_shift && hz > 470 && hz < 480 && used > RATE * 107 / 100 && used < RATE * 109 / 100,
          "shift 0 at +8 %% without keylock: the plain path, %.0f Hz (440 x 1.08 = 475) and %.3f s per second (1.08)",
          hz, used / (double)RATE);
    mdj_master_tempo(&d, 1);
    mdj_key_shift_set(&d, 7);
    RENDER_1S(ob);
    used = USED_3S(ob);
    hz = ZC_HZ(ob + RATE / 4 * 2, RATE / 2);
    CHECK(
        hz > 650 && hz < 670 && used > RATE * 106 / 100 && used < RATE * 110 / 100,
        "+7 semitones WITH keylock at +8 %%: %.0f Hz (440 x 1.498 = 659, the fader out of the pitch), still 1.08 s per second (%.3f)",
        hz, used / (double)RATE);
    mdj_master_tempo(&d, 0);
    mdj_key_shift_set(&d, 0);
    d.clk.pitch_q16 = 65536;
    mdj_clock_update_rate(&d.clk);
    free(tone);
#undef ZC_HZ
#undef RENDER_1S
#undef USED_3S
    int am = mdj_keyname_index("Am"), c = mdj_keyname_index("C"), g9 = mdj_keyname_index("G"),
        em = mdj_keyname_index("Em"), fsm = mdj_keyname_index("F#m"), bb = mdj_keyname_index("Bb");
    CHECK(mdj_key_tonic(am) == 9 && mdj_key_tonic(c) == 0 && mdj_key_tonic(g9) == 7 && mdj_key_tonic(em) == 4,
          "tonics: Am 9, C 0, G 7, Em 4");
    CHECK(mdj_key_transpose(am, 2) == mdj_keyname_index("Bm") && mdj_key_transpose(c, -1) == mdj_keyname_index("B") &&
              mdj_key_transpose(fsm, 6) == mdj_keyname_index("Cm") && mdj_key_transpose(bb, 12) == bb,
          "transpose: Am+2 = Bm, C-1 = B, F#m+6 = Cm, Bb+12 = Bb");
    CHECK(
        mdj_key_sync_shift(am, c) == 0 && mdj_key_sync_shift(am, em) == 0 && mdj_key_sync_shift(am, g9) == -5 &&
            mdj_key_sync_shift(c, mdj_keyname_index("D")) == 2 &&
            mdj_key_sync_shift(am, mdj_keyname_index("Ebm")) == 1 && mdj_key_sync_shift(am, -1) == 0,
        "key sync: Am vs C 0 (relative), Am vs Em 0 (neighbour), Am vs G -5 (to Em, G's relative), C vs D +2, Am vs Ebm +1 (to Bbm, a neighbour of Ebm), unknown 0");
  }
  printf("[9] rekordbox cues: PCO2 hot loops from the real track A's .EXT (if present)\n");
  {
    FILE *fx = fopen(getenv("CUE_EXT") ? getenv("CUE_EXT") : "/mnt/user-data/uploads/1791413882611_ANLZ0000.EXT", "rb");
    if (!fx)
      printf("  skip (no .EXT at CUE_EXT)\n");
    else {
      fseek(fx, 0, SEEK_END);
      long n = ftell(fx);
      fseek(fx, 0, SEEK_SET);
      uint8_t *ext = malloc(n);
      if (fread(ext, 1, n, fx) != (size_t)n)
        n = 0;
      fclose(fx);
      mdj_cues_t C = {0};
      int added = mdj_cues_load(&C, ext, n);
      CHECK(added == 2 && C.n == 2, "PCO2: 2 hot cues parsed (%d)", C.n);
      CHECK(C.c[0].hot == 1 && C.c[0].type == 2 && C.c[0].time_ms == 19882 && C.c[0].loop_ms == 27751,
            "A = loop 19882..27751 ms (got %u..%u)", C.c[0].time_ms, C.c[0].loop_ms);
      CHECK(C.c[0].has_rgb && C.c[0].r == 255 && C.c[0].g == 140 && C.c[0].b == 0,
            "A colour ff8c00 orange (got %02x%02x%02x)", C.c[0].r, C.c[0].g, C.c[0].b);
      CHECK(C.c[0].loop_beats == 16 && C.c[1].loop_beats == 16, "loop length 16 beats (got %u,%u)", C.c[0].loop_beats,
            C.c[1].loop_beats);
      /* long enough track for the cue times */
      uint32_t F2 = RATE * 430;
      int16_t *src2 = make_track(F2);
      mdj_grid_t g2 = make_grid(F2);
      mdj_deck_init(&d, src2, F2, RATE, g2);
      mdj_deck_load_cues(&d, &C);
      uint32_t fa = (uint32_t)((uint64_t)19882 * RATE / 1000), fo = (uint32_t)((uint64_t)27751 * RATE / 1000);
      CHECK(d.hot[0] == fa && d.hot_out[0] == fo, "deck hot A = frames %u..%u", d.hot[0], d.hot_out[0]);
      mdj_hot_press(&d, 0, 0);
      run(&d, RATE / 10);
      CHECK(d.loop_active && d.loop_in == fa && d.loop_out == fo && d.clk.playing,
            "press A -> plays the 16-beat hot loop");
      CHECK(
          mdj_mem_call(&d, +1) == -2 && d.loop_in == fa && d.loop_out == fa + 2 * (fo - fa) && d.clk.playing,
          "playing the hot loop, CALL forward is LOOP 2X (test player 6h, as the CDJ: work/cdj_pause/CALL.md §4): doubled, still playing");
      mdj_loop_exit(&d);
      CHECK(mdj_mem_call(&d, +1) == -1 && d.clk.playing,
            "no memory cues in this track -> CALL does nothing (out of the loop: no call, still playing)");
      mdj_hot_press(&d, 0, 1);
      CHECK(d.hot[0] == MDJ_NOCUE && d.hot_out[0] == MDJ_NOCUE, "SHIFT+A deletes cue and loop");
      free(src2);
      free(g2.b);
      free(ext);
    }
  }

  printf("[10] keylock with 512-frame render blocks (hop 1323 > block): no dropped audio, position advances 1:1\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, RATE);
  mdj_master_tempo(&d, 1);
  {
    static int16_t b2[512 * 2];
    uint32_t p0 = mdj_pos(&d);
    for (int i = 0; i < RATE / 512; i++)
      mdj_deck_render(&d, b2, 512);
    uint32_t adv = mdj_pos(&d) - p0;
    CHECK(adv > RATE * 95 / 100 && adv < RATE * 105 / 100,
          "1 s rendered in 512-blocks at tempo 1.0 consumed %u source frames (expect ~%d)", adv, RATE);
    /* continuity: the ramp track's L = frame/8; consecutive blocks must not jump */
    int jumps = 0;
    int16_t last = 0;
    for (int i = 0; i < 40; i++) {
      mdj_deck_render(&d, b2, 512);
      if (i && abs(b2[0] - last) > 64)
        jumps++;
      last = b2[511 * 2];
    }
    CHECK(jumps == 0, "no discontinuities between blocks (%d jumps)", jumps);
  }

  printf("[11] quantize before the first grid anchor (grid starts at 1 s)\n");
  {
    /* shift grid 1 s later */
    mdj_grid_t g2 = g;
    g2.b = malloc(g.n * sizeof(mdj_beat_t));
    memcpy(g2.b, g.b, g.n * sizeof(mdj_beat_t));
    for (uint32_t i = 0; i < g2.n; i++)
      g2.b[i].frame += RATE;
    /* paused at 0.5 s, before the first anchor */
    mdj_deck_init(&d, src, F, RATE, g2);
    mdj_clock_seek(&d.clk, RATE / 2);
    uint32_t sn = mdj_snap(&d, RATE / 2);
    CHECK(sn >= 1 && sn <= RATE, "snap before first anchor is sane: %u (grid extrapolated backwards)", sn);
    uint32_t nb = mdj_grid_next_beat(&g2, RATE / 2, RATE), pb = mdj_grid_prev_beat(&g2, RATE / 2, RATE);
    CHECK(pb <= RATE / 2 && nb > RATE / 2 && nb - pb == BL, "prev %u < pos < next %u, one beat apart", pb, nb);
    mdj_cue_press(&d);
    mdj_cue_release(&d);
    CHECK(d.cue >= 1 && d.cue <= RATE && !d.clk.playing, "CUE there parks at %u, deck alive", d.cue);
    d.clk.playing = 1;
    run(&d, RATE / 4);
    CHECK(d.clk.playing && mdj_pos(&d) > d.cue, "and plays on from it (pos %u)", mdj_pos(&d));
    free(g2.b);
  }

  printf("[12] slip shadow follows relocations: back-cue + slip loop\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 0;
  mdj_clock_seek(&d.clk, 20 * BL);
  d.clk.playing = 1;
  mdj_slip_set(&d, 1);
  run(&d, 2 * BL);
  /* back-cue to beat 5 */
  d.cue = 5 * BL;
  mdj_cue_press(&d);
  d.clk.playing = 1;
  run(&d, 2 * BL);
  /* 1-beat loop for 4 beats */
  mdj_auto_loop(&d, 1);
  run(&d, 4 * BL);
  mdj_loop_exit(&d);
  {
    uint32_t p = mdj_pos(&d);
    CHECK(p > 11 * BL - 100 && p < 11 * BL + 1200, "after slip exit: beat %.2f (expect 11 = 5+2+4)", (double)p / BL);
  }

  printf("[13] hot cue while a loop is active exits the loop\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 0;
  mdj_clock_seek(&d.clk, 10 * BL);
  d.clk.playing = 1;
  mdj_auto_loop(&d, 4);
  run(&d, BL);
  d.hot[0] = 3 * BL;
  mdj_hot_press(&d, 0, 0);
  run(&d, 1024);
  CHECK(!d.loop_active && mdj_pos(&d) > 3 * BL && mdj_pos(&d) < 3 * BL + 2000,
        "HOT A at beat 3 -> playing at %.2f, loop off", (double)mdj_pos(&d) / BL);

  printf("[14] the nudge ends at exactly zero, no tail (test player 6b); tiny dt does not freeze the platter\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.clk.playing = 1;
  for (int i = 0; i < 40; i++) {
    mdj_deck_nudge_read(&d, +20, 2000);
    mdj_jog_apply(&d, 512);
  }
  int32_t bent = d.nudge_q16;
  for (int i = 0; i < 400; i++) {
    mdj_deck_nudge_read(&d, 0, 2000);
    mdj_jog_apply(&d, 512);
  }
  CHECK(bent > 0 && d.nudge_q16 == 0 && d.clk.jog_q16 == 65536,
        "nudge=%d jog=%d after the counts stop (%d while they came)", d.nudge_q16, d.clk.jog_q16, bent);
  mdj_jog(&d, +3, 0, 1);
  CHECK(d.jog_vel_q16 > 0 && d.jog_vel_q16 <= (64 << 16),
        "touch with dt_us=0: velocity clamped to %.1fx, not 0/wrapped", d.jog_vel_q16 / 65536.0);

  printf("[15] keylock: hot cue jump flushes the stretcher (no pre-jump audio)\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 0;
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, 2 * RATE);
  mdj_master_tempo(&d, 1);
  {
    /* fill the FIFO around 2 s */
    static int16_t b3[1024 * 2];
    for (int i = 0; i < 20; i++)
      mdj_deck_render(&d, b3, 1024);
    d.hot[1] = 10 * RATE;
    mdj_hot_press(&d, 1, 0);
    mdj_deck_render(&d, b3, 1024);
    /* ramp track: sample L = (frame/8)&0x7fff; at 10 s -> 55125&0x7fff = 22357; at 2.5 s -> 13781 */
    int exp10 = (10 * RATE / 8) & 0x7fff;
    int v = b3[0];
    CHECK(abs(v - exp10) < 400, "first sample after jump = %d (10 s mark = %d, 2 s mark = %d)", v, exp10,
          (2 * RATE / 8) & 0x7fff);
  }

  printf("[16] reverse play, slip reverse, beat jump, beat loop sizes\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 0;
  mdj_clock_seek(&d.clk, 10 * BL);
  d.clk.playing = 1;
  mdj_reverse(&d, 1);
  run(&d, BL);
  CHECK(mdj_pos(&d) < 10 * BL - BL + 200 && mdj_pos(&d) > 10 * BL - BL - 200,
        "REV: one beat later the position went back one beat (%.2f)", (double)mdj_pos(&d) / BL);
  mdj_reverse(&d, 0);
  run(&d, BL);
  CHECK(mdj_pos(&d) > 10 * BL - 300 && mdj_pos(&d) < 10 * BL + 300, "REV off: forward again (%.2f)",
        (double)mdj_pos(&d) / BL);
  mdj_slip_set(&d, 1);
  mdj_reverse(&d, 1);
  run(&d, 2 * BL);
  mdj_reverse(&d, 0);
  CHECK(mdj_pos(&d) > 12 * BL - 300 && mdj_pos(&d) < 12 * BL + 300,
        "slip reverse for 2 beats, release -> lands where it would have been (%.2f, expect 12)",
        (double)mdj_pos(&d) / BL);
  mdj_slip_set(&d, 0);
  d.quantize = 1;
  mdj_clock_seek(&d.clk, 20 * BL + BL / 4);
  mdj_beat_jump(&d, 4); /* (it goes with the next beat, as on a CDJ: DECISIONS Q310, tests/jumpwait_test.c [4]) */
  run(&d, BL - BL / 4 + 100);
  CHECK(mdj_pos(&d) == 25 * BL + 100, "beat jump +4 from beat 20.25: on beat 21, to beat 25 (%.3f)",
        (double)mdj_pos(&d) / BL);
  d.clk.playing = 0;
  mdj_beat_jump(&d, -8);
  d.clk.playing = 1;
  CHECK(mdj_pos(&d) == 17 * BL, "beat jump -8 on a paused deck, 100 frames past beat 25: at once, to beat 17 (%.3f)",
        (double)mdj_pos(&d) / BL);
  d.autoloop_i = 2;
  mdj_beat_loop(&d);
  CHECK(d.loop_active && d.loop_out - d.loop_in == BL, "BEAT LOOP size 1 -> 1-beat loop");
  mdj_beat_loop_size(&d, +2);
  CHECK(d.loop_out - d.loop_in == 4 * BL, "size +2 while looping -> 4 beats (%u)", (d.loop_out - d.loop_in) / BL);
  mdj_beat_loop_size(&d, -4);
  CHECK(d.loop_out - d.loop_in == BL / 4, "size -4 -> 1/4 beat (%u frames)", d.loop_out - d.loop_in);
  mdj_beat_loop(&d);
  CHECK(!d.loop_active && d.loop_out != MDJ_NOCUE, "BEAT LOOP again -> exit, points kept for reloop");

  printf("[17] relocation out of an active loop, reverse inside a loop\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 1;
  mdj_clock_seek(&d.clk, 8 * BL);
  d.clk.playing = 1;
  mdj_auto_loop(&d, 4);
  CHECK(d.loop_active && d.loop_in == 8 * BL && d.loop_out == 12 * BL, "4-beat loop 8..12");
  mdj_deck_search(&d, 30 * BL);
  CHECK(!d.loop_active && mdj_pos(&d) == 30 * BL && d.loop_in == 8 * BL,
        "SEARCH to beat 30 leaves the loop (points kept) and lands there");
  mdj_reloop(&d);
  run(&d, BL);
  CHECK(d.loop_active && mdj_pos(&d) >= 8 * BL && mdj_pos(&d) < 9 * BL + 1024,
        "RELOOP brings it back, with QUANTIZE on when its beat comes (DECISIONS Q310; tests/jumpwait_test.c)");
  mdj_deck_seek(&d, 30 * BL);
  run(&d, BL);
  CHECK(!d.loop_active && mdj_pos(&d) > 30 * BL && mdj_pos(&d) < 32 * BL,
        "a raw seek far past loop out: the render leaves the loop instead of spiralling back (pos %.2f beats)",
        (double)mdj_pos(&d) / BL);
  mdj_deck_seek(&d, 9 * BL);
  d.loop_active = 1;
  d.clk.playing = 1;
  mdj_reverse(&d, 1);
  run(&d, 2 * BL);
  CHECK(d.loop_active && mdj_pos(&d) > 11 * BL - 300 && mdj_pos(&d) < 11 * BL + 300,
        "reverse inside the loop wraps in -> out (pos %.2f, expect 11)", (double)mdj_pos(&d) / BL);
  mdj_reverse(&d, 0);
  mdj_loop_exit(&d);

  printf("[18] VINYL SPEED ADJUST: brake on pause, start on play, release ramp (Addendum 35)\n");
  mdj_deck_init(&d, src, F, RATE, g);
  d.quantize = 0;
  d.vinyl = 1;
  d.brake_frames = RATE / 2;
  d.start_frames = RATE / 4;
  mdj_clock_seek(&d.clk, RATE);
  d.clk.playing = 1;
  {
    uint32_t p0 = mdj_pos(&d);
    mdj_play_pause(&d);
    CHECK(d.clk.playing && d.ramp_dir == -1, "PAUSE with a 500 ms brake: still playing, braking");
    run(&d, RATE / 4);
    uint32_t p1 = mdj_pos(&d);
    CHECK(d.clk.playing && p1 - p0 > RATE * 3 / 16 - 200 && p1 - p0 < RATE * 3 / 16 + 200,
          "halfway through the brake the deck advanced 3/16 s of source (%u frames, linear ramp 1 -> 0.5)", p1 - p0);
    run(&d, RATE / 4 + 64);
    uint32_t p2 = mdj_pos(&d);
    CHECK(!d.clk.playing && d.ramp_dir == 0 && p2 - p0 > RATE / 4 - 300 && p2 - p0 < RATE / 4 + 300,
          "after 500 ms: paused, exactly ~1/4 s of source consumed (%u frames = half the brake time)", p2 - p0);
    run(&d, RATE / 4);
    CHECK(mdj_pos(&d) == p2, "stays paused");
    mdj_play_pause(&d);
    CHECK(d.clk.playing && d.ramp_dir == 1, "PLAY with a 250 ms start: playing, ramping up");
    run(&d, RATE / 4 + 64);
    uint32_t p3 = mdj_pos(&d);
    CHECK(d.ramp_dir == 0 && p3 - p2 > RATE / 8 - 300 && p3 - p2 < RATE / 8 + 300,
          "start ramp: ~1/8 s of source in the first 1/4 s (%u frames)", p3 - p2);
    run(&d, RATE / 4);
    CHECK(mdj_pos(&d) - p3 > RATE / 4 - 64 && mdj_pos(&d) - p3 <= RATE / 4 + 64,
          "then nominal speed (%u frames in 1/4 s)", mdj_pos(&d) - p3);
    mdj_play_pause(&d);
    run(&d, RATE / 8);
    mdj_play_pause(&d);
    CHECK(d.clk.playing && d.ramp_dir == 1, "PLAY during the brake spins back up without stopping");
    run(&d, RATE / 2);
    CHECK(d.clk.playing && d.ramp_dir == 0, "and reaches nominal");
    d.brake_frames = 0;
    mdj_play_pause(&d);
    CHECK(!d.clk.playing && d.ramp_dir == 0, "no brake time: instant pause (the old behaviour)");
    d.clk.playing = 1;
    /* release ramp: the platter let go after a scratch at 0 comes back up over start_frames */
    d.start_frames = RATE / 4;
    mdj_jog(&d, 0, 2000, 1);
    mdj_jog_apply(&d, 512);
    CHECK(d.touched && d.jog_vel_q16 == 0, "hand on the platter, still: velocity 0");
    uint32_t p4 = mdj_pos(&d);
    mdj_jog(&d, 0, 2000, 0);
    run(&d, RATE / 4 + 64);
    uint32_t p5 = mdj_pos(&d);
    CHECK(!d.touched && p5 - p4 > RATE / 8 - 400 && p5 - p4 < RATE / 8 + 400 && d.jog_vel_q16 == 65536,
          "release: ~1/8 s of source in the first 1/4 s (%u frames), velocity back at nominal", p5 - p4);
    d.vsa_mode = 1;
    mdj_jog(&d, 0, 2000, 1);
    mdj_jog_apply(&d, 512);
    mdj_jog(&d, 0, 2000, 0);
    uint32_t p6 = mdj_pos(&d);
    run(&d, RATE / 4);
    CHECK(mdj_pos(&d) - p6 > RATE / 4 - 64, "vsa mode TOUCH: release is instant (%u frames in 1/4 s)",
          mdj_pos(&d) - p6);
  }

  printf(
      "[19] sources at other rates (Addendum 54): the stretcher runs at the output rate, so MASTER TEMPO and KEY SHIFT keep the tempo at 48 to 192 kHz in the device's 256-frame periods, and the heard position stays on the sound\n");
  {
    static const uint32_t rates[] = {48000, 88200, 96000, 192000};
    static int16_t b3[256 * 2];
    for (int ri = 0; ri < 4; ri++) {
      uint32_t SR = rates[ri], N = SR * 12;
      int16_t *t = malloc((size_t)N * 4);
      for (uint32_t i = 0; i < N; i++) {
        int v = (int)lrint(0.3 * sin(2 * M_PI * 220.0 * i / SR) * 32767);
        t[i * 2] = t[i * 2 + 1] = (int16_t)v;
      }
      mdj_grid_t g0;
      memset(&g0, 0, sizeof g0);
      for (int mode = 0; mode < 2; mode++) {
        mdj_deck_init(&d, t, N, SR, g0);
        d.clk.playing = 1;
        mdj_clock_seek(&d.clk, SR);
        if (mode == 0)
          mdj_master_tempo(&d, 1);
        else
          mdj_key_shift_set(&d, -5);
        /* 1 s first: the stretcher's look-ahead is not tempo */
        for (int i = 0; i < RATE / 256; i++)
          mdj_deck_render(&d, b3, 256);
        fit_t ft;
        fit_start(&ft, &d);
        int periods = 4 * RATE / 256, zc = 0, prev = 0;
        for (int i = 0; i < periods; i++) {
          mdj_deck_render(&d, b3, 256);
          fit_add(&ft, &d, 256);
          for (int k = 0; k < 256; k++) {
            int sg = b3[k * 2] < 0;
            if (i | k)
              zc += sg != prev;
            prev = sg;
          }
        }
        /* (the source used: fit_slope) */
        double sp = fit_slope(&ft) * RATE / SR, hz = zc / 2.0 / ((double)periods * 256 / RATE),
               want_hz = mode ? 220.0 * pow(2.0, -5.0 / 12) : 220.0;
        /* the stretcher really in: a bypassed one also gives 1.00x (review finding 5) */
        int on = mode ? (d.key_shift == -5 && !d.master_tempo && d.kl_ready)
                      : (d.master_tempo && d.kl_ready && !d.key_shift);
        CHECK(
            on && sp > 0.99 && sp < 1.01 && fabs(hz / want_hz - 1) < 0.01,
            "%u Hz, %s, 256-frame periods: %.4f s of source per second of output (the A53 deck: 1.14x at 88.2 kHz, 1.24x at 96, 2.07x at 192), the 220 Hz tone sounds at %.1f Hz (%.1f)",
            SR, mode ? "KEY SHIFT -5" : "MASTER TEMPO", sp, hz, want_hz);
        if (mode == 0)
          /* (Addendum 76: SoundTouch's TDStretch, 73 KB; set up for 48 kHz its overlap is 512 frames; the WSOLA's 4 s
           * input, 689 KB) */
          CHECK(
              d.kl.rate == RATE && d.kl.ovl == 256 && d.kl.in_cap == 11330,
              "%u Hz: the stretcher is the 44.1 kHz one (its rate %d, a %d-frame overlap, %d frames of input, %d KB in all)",
              SR, d.kl.rate, d.kl.ovl, d.kl.in_cap,
              (int)(((size_t)d.kl.in_cap * 4 + (size_t)d.kl.ob_cap * 4 + (size_t)d.kl.ovl * 4 +
                     (size_t)d.kl.s_cap * 12) /
                    1024));
        mdj_deck_free(&d);
      }
      free(t);
    }
    /* the heard position (BEAT SYNC phases on it): 2 ms clicks every 0.7 s in a 96 kHz source, MASTER TEMPO on; where
     * each click comes out vs where mdj_deck_heard_pos said the deck was. A53 forgot the source/output ratio: ~50 ms
     * late at 96 kHz. */
    for (int ri = 0; ri < 2; ri++) {
      uint32_t SR = ri ? 96000 : 44100, N = SR * 16;
      int16_t *t = calloc((size_t)N * 2, 2);

      enum { NC = 10 };

      uint32_t X[NC];
      for (uint32_t i = 0; i < N; i++) {
        int v = (int)lrint(3000.0 * sin(2 * M_PI * 220.0 * i / SR));
        t[i * 2] = t[i * 2 + 1] = (int16_t)v;
      }
      for (int c = 0; c < NC; c++) {
        X[c] = SR * 4 + (uint32_t)((uint64_t)SR * 7 * c / 10);
        for (uint32_t k = 0; k < SR / 500; k++)
          t[(X[c] + k) * 2] = t[(X[c] + k) * 2 + 1] = 30000;
      }
      mdj_grid_t g0;
      memset(&g0, 0, sizeof g0);
      mdj_deck_init(&d, t, N, SR, g0);
      d.clk.playing = 1;
      mdj_master_tempo(&d, 1);
      mdj_deck_seek(&d, SR * 3);
      static int16_t ob[64 * 2];
      uint64_t fr = 0;
      int c = 0;
      double sum = 0, worst = 0;
      uint64_t quiet = 0;
      while (fr < (uint64_t)RATE * 14 && c < NC) {
        uint32_t hb = mdj_deck_heard_pos(&d);
        uint32_t got = mdj_deck_render(&d, ob, 64);
        if (!got)
          break;
        for (uint32_t i = 0; i < got && c < NC; i++) {
          if (fr + i < quiet || ob[i * 2] < 10000)
            continue;
          double heard = hb + (double)i * SR / RATE;
          double best = 1e9;
          for (int k = 0; k < NC; k++) {
            double e = (heard - X[k]) * 1000.0 / SR;
            if (fabs(e) < fabs(best))
              best = e;
          }
          sum += best;
          if (fabs(best) > fabs(worst))
            worst = best;
          c++;
          quiet = fr + i + RATE / 4;
        }
        fr += got;
      }
      double mean = c ? sum / c : 1e9;
      CHECK(
          c >= 8 && fabs(mean) < 12.0 && fabs(worst) < 25.0,
          "%u Hz source, MASTER TEMPO: %d clicks heard %+.1f ms from mdj_deck_heard_pos on average, worst %+.1f ms (within the stretcher's +-12 ms search)",
          SR, c, mean, worst);
      mdj_deck_free(&d);
      free(t);
    }
  }

  printf(
      "[20] SLIP returns where the track is heard (Addendum 54 reviews): every way into a slip — a loop, a hot cue held, a scratch grab, SLIP PAUSE, slip reverse — held 2 s at 44.1 to 192 kHz, with and without MASTER TEMPO; what is heard after the return, read back from the audio, against the same deck played straight through\n");
  {
    static const uint32_t rates[] = {44100, 48000, 96000, 192000};
    static const char *how[] = {"a loop", "a hot cue held", "a scratch grab", "SLIP PAUSE", "slip reverse"};
    for (int ri = 0; ri < 4; ri++) {
      uint32_t SR = rates[ri], N = SR * 14, step = SR / 1378;
      int16_t *t = malloc((size_t)N * 4);
      /* a ramp: the sample value is the source frame / step (~0.73 ms) */
      for (uint32_t i = 0; i < N; i++) {
        t[i * 2] = t[i * 2 + 1] = (int16_t)(i / step);
      }
      mdj_grid_t g0;
      memset(&g0, 0, sizeof g0);
      for (int mode = 0; mode < 5; mode++)
        for (int mt = 0; mt < 2; mt++) {
          double fb[2];
          int in = 0, back = 0;
          for (int run = 0; run < 2; run++) { /* run 0: straight through; run 1: the slip */
            mdj_deck_init(&d, t, N, SR, g0);
            d.quantize = 0;
            d.vinyl = 1;
            d.clk.playing = 1;
            mdj_deck_seek(&d, SR);
            if (mt)
              mdj_master_tempo(&d, 1);
            mdj_slip_set(&d, 1);
            uint64_t out = 0, o;
            double f;
            /* 1 s in: the stretcher's look-ahead is in */
            slip_rend(&d, RATE / 256, 0, &out);
            slip_heard(&d, &out, step, &f, &o);
            if (!run)
              slip_rend(&d, (mode == 0 ? RATE / 4 / 256 : 0) + 2 * RATE / 256, 0, &out);
            else
              switch (mode) {
              case 0:
                mdj_loop_in(&d);
                slip_rend(&d, RATE / 4 / 256, 0, &out);
                mdj_loop_out(&d);
                in = d.loop_active && d.slipping;
                slip_rend(&d, 2 * RATE / 256, 0, &out);
                mdj_loop_exit(&d);
                break;
              case 1:
                d.hot[0] = SR * 3;
                mdj_hot_press(&d, 0, 0);
                in = d.slipping;
                slip_rend(&d, 2 * RATE / 256, 0, &out);
                mdj_hot_release(&d, 0);
                break;
              case 2:
                mdj_jog(&d, 0, 5805, 1);
                in = d.slipping;
                slip_rend(&d, 2 * RATE / 256, 1, &out);
                mdj_jog(&d, 0, 5805, 0);
                break;
              case 3:
                mdj_play_pause(&d);
                in = d.slip_paused;
                slip_rend(&d, 2 * RATE / 256, 0, &out);
                mdj_play_pause(&d);
                break;
              default:
                mdj_reverse(&d, 1);
                in = d.slipping;
                slip_rend(&d, 2 * RATE / 256, 0, &out);
                mdj_reverse(&d, 0);
                break;
              }
            if (run)
              back = !d.slipping && !d.slip_paused;
            slip_rend(&d, RATE / 4 / 256, 0, &out);
            slip_heard(&d, &out, step, &fb[run], &o);
            if (run)
              in = in && (mt ? d.master_tempo && d.kl_ready : !d.master_tempo);
            mdj_deck_free(&d);
          }
          double err = (fb[1] - fb[0]) * 1000.0 / SR;
          CHECK(in && back && fabs(err) < (mt ? 12.0 : 1.0),
                "%u Hz, %s, %s: %+.1f ms from the deck that played straight through (within %s)", SR, how[mode],
                mt ? "MASTER TEMPO" : "plain", err, mt ? "12 ms: the stretcher's own search" : "1 ms");
        }
      free(t);
    }
  }
  printf(
      "\n[21] leaving the stretcher while playing (Addendum 75, the DJ review's PLATTER-6): a platter grab, KEYLOCK off, the key shift back to 0 — what is heard goes on from where it was, read back from the audio (a ramp naming its frames) across the switch, 256-frame periods\n");
  {
    uint32_t N = RATE * 8;
    int16_t *t = malloc((size_t)N * 4);
    for (uint32_t i = 0; i < N; i++) {
      t[i * 2] = (int16_t)((int32_t)(i & 0xffff) - 32768);
      t[i * 2 + 1] = (int16_t)(i >> 16);
    }
    static const char *what[] = {
        "MASTER TEMPO at 0 %, KEYLOCK off",
        "MASTER TEMPO at +6 %, KEYLOCK off",
        "KEY SHIFT +2 (keylock off), back to 0",
        "MASTER TEMPO at +6 %, a platter grab (VINYL)",
        "KEY SHIFT +2 (keylock off), a platter grab",
        "KEY SHIFT +2 and MASTER TEMPO at +6 %, KEYLOCK off (the key shift keeps the stretcher: it restarts)"};
    static int16_t b[256 * 2];
    mdj_grid_t g0;
    memset(&g0, 0, sizeof g0);
    /* (0.5 s on from there the ramp has not wrapped) */
    uint32_t P0 = 65536 + 2000;
    for (int c = 0; c < 6; c++) {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      d.vinyl = 1;
      mdj_deck_seek(&d, P0);
      if (c == 1 || c == 3 || c == 5) {
        d.clk.pitch_q16 = 65536 + 3932;
        mdj_clock_update_rate(&d.clk);
      }
      if (c != 2 && c != 4)
        mdj_master_tempo(&d, 1);
      if (c >= 2 && c != 3)
        mdj_key_shift_set(&d, 2);
      d.clk.playing = 1;
      /* 0.5 s, then on to a period that ends past a sequence's crossfade */
      int k = 0;
      for (; k < 600; k++) {
        mdj_deck_render(&d, b, 256);
        if (k >= 86 && mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2)
          break;
      }
      /* the source frames between two frames the stretcher read */
      double last = ramp_at(b, 255), step = (c == 0 || c == 1 || c == 3) ? 1.0 : mdj_key_q16(2) / 65536.0;
      /* how far the clock ran ahead of the ear: what a reset skipped */
      double look = ((double)mdj_pos(&d) - last) * 1000.0 / RATE;
      switch (c) {
      case 2:
        mdj_key_shift_set(&d, 0);
        break;
      case 3:
      case 4:
        mdj_jog(&d, 0, 5805, 1);
        break;
      default:
        mdj_master_tempo(&d, 0);
      }
      mdj_deck_render(&d, b, 256);
      double first = ramp_at(b, 0), mid = ramp_at(b, 128);
      int held = 1;
      for (int i = 1; i < 256; i++)
        if (b[i * 2] != b[0] || b[i * 2 + 1] != b[1])
          held = 0;
      double err = first - (last + step);
      if (c == 3 || c == 4)
        CHECK(
            fabs(err) <= 2.0 && held,
            "%s: the record stops at what is heard: frame %.1f held (the last heard %.1f, %+.1f frames from the next; the clock was %.1f ms ahead of the ear)",
            what[c], first, last, err, look);
      else
        CHECK(
            fabs(err) <= 2.0 && mid > first + 100,
            "%s: frame %.1f follows the last heard %.1f (%+.1f frames from the next one; the clock was %.1f ms ahead of the ear, which a reset skipped)",
            what[c], first, last, err, look);
      mdj_deck_free(&d);
    }
    /* in a loop longer than the look-ahead, KEYLOCK off just after the clock wrapped, the ear still before the wrap:
     * the landing stays in the loop, on the frame heard next (the look-ahead spans the wrap). Since Addendum 76 the
     * loop is 136 ms, longer than SoundTouch's look-ahead (up to ~95 ms; the WSOLA's ~50 ms, when it was 68 ms), and
     * "just after" the first half of the loop: TDStretch's clock renders a sequence's input at a time (~3000 frames at
     * 1.0), so it seldom stands within 600 frames of the in-point */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      uint32_t lin = mdj_deck_heard_pos(&d), lout = lin + 6000;
      d.loop_in = lin;
      d.loop_out = lout;
      d.loop_active = 1;
      int k = 0, ok = 0;
      double last = 0;
      for (; k < 400; k++) {
        mdj_deck_render(&d, b, 256);
        last = ramp_at(b, 255);
        /* the clock wrapped, the ear not yet */
        if (mdj_pos(&d) >= lin && mdj_pos(&d) < lin + 3000 && last >= lin && last < lout && last > mdj_pos(&d) &&
            mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2) {
          ok = 1;
          break;
        }
      }
      uint32_t ck = mdj_pos(&d);
      mdj_master_tempo(&d, 0);
      mdj_deck_render(&d, b, 256);
      double first = ramp_at(b, 0), next = last + 1 >= lout ? lin : last + 1;
      CHECK(
          ok && fabs(first - next) <= 2.0 && d.loop_active,
          "a 136 ms loop, KEYLOCK off just after the clock wrapped (at %u) while the ear is still at %.0f, before the wrap: frame %.0f follows (%.0f expected), in the loop %u..%u",
          ck, last, first, next, lin, lout);
      mdj_deck_free(&d);
    }
    /* (Addendum 76) a loop shorter than the look-ahead, 34 ms (a 1/16-beat roll at 128 BPM is 29 ms): KEYLOCK off while
     * the stretcher holds more than two laps of it ahead of the ear (the clock has passed the frame heard twice more):
     * the landing folds back by every lap, onto the frame heard next */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      uint32_t lin = mdj_deck_heard_pos(&d), lout = lin + 1500;
      d.loop_in = lin;
      d.loop_out = lout;
      d.loop_active = 1;
      int k = 0, ok = 0;
      double last = 0;
      int64_t ahead = 0;
      for (; k < 400; k++) {
        mdj_deck_render(&d, b, 256);
        last = ramp_at(b, 255);
        ahead = mdj_kl_avail(&d.kl) - mdj_kl_heard(&d.kl);
        /* more than two laps rendered past the ear */
        if (k >= 40 && ahead > 2 * 1500 + 256 && last >= lin && last < lout && mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2) {
          ok = 1;
          break;
        }
      }
      uint32_t ck = mdj_pos(&d);
      mdj_master_tempo(&d, 0);
      mdj_deck_render(&d, b, 256);
      double first = ramp_at(b, 0), next = last + 1 >= lout ? lin : last + 1;
      CHECK(
          ok && fabs(first - next) <= 2.0 && d.loop_active,
          "a 34 ms loop, KEYLOCK off with %lld frames rendered past the ear (more than two laps; the clock at %u, the ear at %.0f): frame %.0f follows (%.0f expected), in the loop %u..%u",
          (long long)ahead, ck, last, first, next, lin, lout);
      mdj_deck_free(&d);
    }
    /* (release A65) KEYLOCK goes off when the clock is in a loop's pass already and the ear still in what came before
     * it: 0   the music before a loop that begins a little further on, as AUTO LOOP with QUANTIZE makes one 1   the
     * longer pass of a loop that was halved behind the playhead with QUANTIZE, and plays its beat out The deck lands on
     * the frame heard next, and goes from there into the loop and round. (It landed as far before the loop's end) */
    for (int halved = 0; halved < 2; halved++) {
      static mdj_beat_t fast[60]; /* beats of 6,000 frames, twice as long as the loop */
      const uint32_t lin = P0 + 30000;
      for (int i = 0; i < 60; i++)
        fast[i] = (mdj_beat_t){lin % 6000 + (uint32_t)i * 6000, 44100, (uint8_t)(i % 4 + 1)};
      const mdj_grid_t gf = {fast, 60};
      int tried = 0, right = 0;
      double most = 0;
      for (int from = 0; from < 60; from++) {
        mdj_deck_init(&d, t, N, RATE, gf);
        d.quantize = 1;
        mdj_deck_seek(&d, P0 + (uint32_t)from * 53);
        mdj_master_tempo(&d, 1);
        d.clk.playing = 1;
        mdj_loop_set(&d, lin, lin + 3000);
        d.loop_active = 1;
        mdj_loop_arm(&d, mdj_pos(&d), 40000);
        double last = 0;
        int found = 0, was_halved = 0;
        for (int k = 0; k < 400 && !found; k++) {
          mdj_deck_render(&d, b, 256);
          last = ramp_at(b, 255);
          const int clean = last > P0 + 20000 && mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2;
          /* (every other time the clock has been asked again since it came into the loop) */
          if (!halved)
            found = clean && mdj_pos(&d) >= lin && last < lin && (from & 1 || d.loop_pend == MDJ_NOCUE);
          else if (!was_halved && last >= lin && mdj_pos(&d) > lin + 1600 + (uint32_t)from * 20) {
            mdj_loop_halve(&d);
            was_halved = d.loop_last != 0;
          } else if (was_halved)
            found = clean && !d.loop_last && d.loop_ran && last > lin + 1500 && last < lin + 3000;
        }
        mdj_master_tempo(&d, 0);
        double off = 0, end = halved ? d.loop_ran : d.loop_out;
        for (int k = 0; k < 40 && found; k++) {
          mdj_deck_render(&d, b, 256);
          for (int i = 0; i < 256; i++) {
            const int turns = last + 1 >= end;
            last = turns ? lin : last + 1;
            end = turns ? d.loop_out : end;
            const double apart = fabs(ramp_at(b, i) - last);
            off = apart > off ? apart : off;
          }
        }
        tried += found;
        right += found && off <= 2;
        most = off > most ? off : most;
        mdj_deck_free(&d);
      }
      CHECK(
          tried >= 10 && right == tried,
          "KEYLOCK off when the clock is in a loop's pass already and the ear still in %s, %d times: each frame from there on follows the last heard, into the loop and on round it (%d right, %.0f frames off at most)",
          halved ? "the longer one before, of a loop just halved" : "the music before the loop", tried, right, most);
    }
    /* paused: nothing to give back (the clock rendered nothing). Since test player 5.1 (FINDINGS Addendum 77 §12,
     * DECISIONS Q140) a paused deck's stretcher stands once it has played out its tail, and PLAY starts it afresh at
     * the clock: heard at once, and KEYLOCK off a period later goes on from the frame heard next. Until then this check
     * had PLAY begin with the silence the stretcher took while the deck stood (18-78 ms of it), and KEYLOCK off give
     * back only what the running clock rendered: that case is still there when PLAY comes before the tail has played
     * out, the next check's */
    mdj_deck_init(&d, t, N, RATE, g0);
    d.quantize = 0;
    mdj_deck_seek(&d, P0);
    mdj_master_tempo(&d, 1);
    for (int k = 0; k < 172; k++)
      mdj_deck_render(&d, b, 256);
    mdj_master_tempo(&d, 0);
    CHECK(mdj_pos(&d) == P0, "MASTER TEMPO on, paused 1 s, KEYLOCK off: the deck stays where it is paused (%u, %u)",
          mdj_pos(&d), P0);
    mdj_master_tempo(&d, 1);
    for (int k = 0; k < 172; k++)
      mdj_deck_render(&d, b, 256);
    {
      int idle = d.kl_idle;
      mdj_play_pause(&d);
      mdj_deck_render(&d, b, 256);
      double h0 = ramp_at(b, 0), h1 = ramp_at(b, 255);
      int whole = 1;
      for (int i = 1; i < 256; i++)
        if (ramp_at(b, i) != h0 + i)
          whole = 0;
      uint32_t ran = mdj_pos(&d);
      mdj_master_tempo(&d, 0);
      uint32_t at = mdj_pos(&d);
      mdj_deck_render(&d, b, 256);
      CHECK(
          idle && h0 == P0 && whole && at == P0 + 256 && ramp_at(b, 0) == P0 + 256.0,
          "MASTER TEMPO on, paused 1 s (the stretcher standing: %s), PLAY: heard at once, the first period frames %.0f-%.0f (PLAY started from %u), and KEYLOCK off a period later: on the frame heard next, %u (the clock had run to %u), heard from there (frame %.0f)",
          idle ? "yes" : "no", h0, h1, P0, at, ran, ramp_at(b, 0));
    }
    /* PLAY before the stretcher played out its tail: after the pause it took silence (the zeros pushed while the clock
     * stood) behind the tail, so PLAY has the tail, that silence, then the track again; KEYLOCK off while the silence
     * is heard and the running clock has rendered behind it: only what the running clock rendered is given back, not
     * the silence — back on the frame PLAY started from */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      /* (a sequence just made: its tail is long) */
      int k = 0;
      for (; k < 200; k++) {
        mdj_deck_render(&d, b, 256);
        if (mdj_kl_seq_pos(&d.kl) < 300 && d.kl.ob_n >= 1500)
          break;
      }
      mdj_play_pause(&d);
      uint32_t c0 = mdj_pos(&d);
      int64_t tend = d.kl_real_end;
      /* silence taken behind the tail, the tail still to come */
      int j = 0;
      for (; j < 60; j++) {
        mdj_deck_render(&d, b, 256);
        if (mdj_kl_avail(&d.kl) > tend && !d.kl_idle)
          break;
      }
      int held = j < 60 && !d.kl_idle && mdj_kl_heard(&d.kl) < tend;
      int64_t zend = mdj_kl_avail(&d.kl);
      mdj_play_pause(&d);
      int m = 0, ok = 0;
      for (; m < 60; m++) {
        mdj_deck_render(&d, b, 256);
        int q = 1;
        for (int i = 0; i < 512; i++)
          if (b[i])
            q = 0;
        if (mdj_pos(&d) > c0 && q && mdj_kl_heard(&d.kl) < zend) {
          ok = 1;
          break;
        }
      }
      uint32_t ran = mdj_pos(&d);
      mdj_master_tempo(&d, 0);
      uint32_t at = mdj_pos(&d);
      mdj_deck_render(&d, b, 256);
      CHECK(
          k < 200 && held && ok && at == c0 && ramp_at(b, 0) == (double)c0,
          "MASTER TEMPO on, PAUSE with a long tail, PLAY %d period(s) later, before the tail has played out (silence taken behind it: %s); KEYLOCK off %d period(s) on, while that silence is heard (%s), the clock run on to %u: back on the frame PLAY started from, %u, heard from there (frame %.0f)",
          j + 1, held ? "yes" : "no", m + 1, ok ? "yes" : "no", ran, at, ramp_at(b, 0));
    }
    mdj_deck_free(&d);
    free(t);
  }
  printf(
      "\n[22] a key step while the stretcher holds the look-ahead the clock rendered at the pitch before it (test player 5, FINDINGS Addendum 76 §1 and §19): the look-ahead in source frames is taken run by run at the pitch each part was rendered at (mdj_kl_ahead; all of it at the pitch of the moment, beat 47 of the key-step session went out 4.56 ms late) — the heard position across KEY SHIFT steps with MASTER TEMPO on, and where playback goes on when it leaves the stretcher a period or more after a key step, read back from the audio (a ramp naming its frames), 256-frame periods\n");
  {
    uint32_t N = RATE * 8;
    int16_t *t = malloc((size_t)N * 4);
    for (uint32_t i = 0; i < N; i++) {
      t[i * 2] = (int16_t)((int32_t)(i & 0xffff) - 32768);
      t[i * 2 + 1] = (int16_t)(i >> 16);
    }
    static int16_t b[256 * 2];
    mdj_grid_t g0;
    memset(&g0, 0, sizeof g0);
    uint32_t P0 = 65536 + 2000;
/* input frames rendered past the stretcher's nominal read position */
#define D22_AHEAD(dd) (mdj_kl_avail(&(dd).kl) - (mdj_kl_heard_nom_q16(&(dd).kl) >> 16))
    /* MASTER TEMPO on at 0 %: each step taken with 3000 frames or more rendered ahead (just after the clock rendered a
     * sequence's input), so that the frames still to be heard at the old pitch move the heard position, taken at the
     * new pitch, by 370 frames or more. A period's frames heard go at the stretcher's tempo times the pitch they were
     * rendered at: 256 a period at the old pitch's own tempo, 256 x old/new while the old frames play at the new tempo;
     * the seek's change with the tempo moves the nominal read position by half of it */
    {
      static const int keys[] = {2, 0, -2, 0};
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 40; k++)
        mdj_deck_render(&d, b, 256);
      int kp = 0;
      for (int s = 0; s < 4; s++) {
        int w = 0;
        while (w < 200 && D22_AHEAD(d) < 3000) {
          mdj_deck_render(&d, b, 256);
          w++;
        }
        int64_t a0 = D22_AHEAD(d);
        uint32_t hp = mdj_deck_heard_pos(&d);
        mdj_key_shift_set(&d, keys[s]);
        double ka = mdj_key_q16(kp) / 65536.0, kb = mdj_key_q16(keys[s]) / 65536.0,
               lo = 256.0 * fmin(1.0, ka / kb) - 48, hi = 256.0 * fmax(1.0, ka / kb) + 48;
        int dmin = 1 << 30, dmax = -(1 << 30);
        for (int k = 0; k < 40; k++) {
          mdj_deck_render(&d, b, 256);
          uint32_t h = mdj_deck_heard_pos(&d);
          int dh = (int)((int64_t)h - (int64_t)hp);
          hp = h;
          if (dh < dmin)
            dmin = dh;
          if (dh > dmax)
            dmax = dh;
        }
        CHECK(
            w < 200 && a0 >= 3000 && dmin >= lo && dmax <= hi,
            "MASTER TEMPO on at 0 %%, KEY SHIFT %+d -> %+d with %lld frames rendered ahead of the stretcher's nominal read position: the heard position (mdj_deck_heard_pos, BEAT SYNC's and the output clock's) moves on %d to %d frames a period over the next 40 (%.0f to %.0f: the frames heard at the stretcher's tempo times the pitch they were rendered at, within 48)",
            kp, keys[s], (long long)a0, dmin, dmax, lo, hi);
        kp = keys[s];
      }
      mdj_deck_free(&d);
    }
    /* leaving the stretcher a period after a key step: the look-ahead all at the pitch before it (c 0: keylock off, KEY
     * SHIFT +2 -> +1, then 0; c 1: MASTER TEMPO at +6 %, KEY SHIFT +2 -> 0, then KEYLOCK off), the step taken with 3000
     * frames or more ahead and the period inside one sequence, past its crossfade; then (c 2, 3: MASTER TEMPO at +6 %,
     * KEY SHIFT +2 -> 0 and -2 -> +1, KEYLOCK off) on until the clock rendered at the new pitch, the frames heard still
     * the old pitch's: two runs ahead. What is heard goes on from the frame heard next */
    for (int c = 0; c < 4; c++) {
      int ka = c == 3 ? -2 : 2, kb = c == 0 ? 1 : c == 3 ? 1 : 0, mt = c > 0;
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      if (mt) {
        d.clk.pitch_q16 = 65536 + 3932;
        mdj_clock_update_rate(&d.clk);
        mdj_master_tempo(&d, 1);
      }
      mdj_key_shift_set(&d, ka);
      d.clk.playing = 1;
      int k = 0;
      for (; k < 600; k++) {
        mdj_deck_render(&d, b, 256);
        if (k >= 86 && D22_AHEAD(d) >= 3000 && (c >= 2 || (mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2 && d.kl.ob_n >= 600)))
          break;
      }
      int64_t a0 = D22_AHEAD(d), at = mdj_kl_avail(&d.kl);
      mdj_key_shift_set(&d, kb);
      int j = 0;
      for (; j < 200; j++) {
        mdj_deck_render(&d, b, 256);
        if (c < 2 || (mdj_kl_avail(&d.kl) > at && mdj_kl_heard(&d.kl) < at && mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2))
          break;
      }
      int64_t hh = mdj_kl_heard(&d.kl), now = mdj_kl_avail(&d.kl);
      /* (the frames heard the old pitch's; c 2, 3: rendered at the new one since) */
      int ok = k < 600 && j < 200 && a0 >= 3000 && hh < at && (c < 2 ? now == at : now > at);
      /* the source frames between two frames the stretcher read */
      double last = ramp_at(b, 255), step = mdj_key_q16(ka) / 65536.0;
      if (mt)
        mdj_master_tempo(&d, 0);
      else
        mdj_key_shift_set(&d, 0);
      mdj_deck_render(&d, b, 256);
      double first = ramp_at(b, 0), mid = ramp_at(b, 128), err = first - (last + step);
      static const char *how[] = {
          "KEYLOCK off, KEY SHIFT +2 -> +1, a period, KEY SHIFT 0",
          "MASTER TEMPO at +6 %, KEY SHIFT +2 -> 0, a period, KEYLOCK off",
          "MASTER TEMPO at +6 %, KEY SHIFT +2 -> 0, on until the clock rendered at the new pitch, KEYLOCK off",
          "MASTER TEMPO at +6 %, KEY SHIFT -2 -> +1, on until the clock rendered at the new pitch, KEYLOCK off"};
      CHECK(
          ok && fabs(err) <= 2.0 && mid > first + 100,
          "%s (%lld frames ahead at the step, %lld of them still to be heard, %lld rendered since at the new pitch): frame %.1f follows the last heard %.1f (%+.1f frames from the next one)",
          how[c], (long long)a0, (long long)(at - hh), (long long)(now - at), first, last, err);
      mdj_deck_free(&d);
    }
#undef D22_AHEAD
    free(t);
  }
  printf(
      "\n[23] test player 5.1 (FINDINGS Addendum 77 §9, §12): the screen and the jog display at the frame heard (mdj_deck_shown_pos, DECISIONS Q139), and the stretcher standing on a paused deck (DECISIONS Q140) — 256-frame periods, what is heard read back from the audio (a ramp naming its frames)\n");
  {
    uint32_t N = RATE * 12;
    int16_t *t = malloc((size_t)N * 4);
    for (uint32_t i = 0; i < N; i++) {
      t[i * 2] = (int16_t)((int32_t)(i & 0xffff) - 32768);
      t[i * 2 + 1] = (int16_t)(i >> 16);
    }
    static int16_t b[256 * 2];
    mdj_grid_t g0;
    memset(&g0, 0, sizeof g0);
    uint32_t P0 = 131072 + 1000;
    /* MASTER TEMPO at +2 and +6 %: a picture every 50 ms (2205 output frames; taken after the period that reaches it).
     * The shown position moves on by the frames rendered since the last picture times the tempo; the clock, which
     * renders a sequence's input at a time, stood still on 24-26 % of them in the investigation
     * (work/tp51/patches/INVESTIGATION.md §3.1) and is the control here. And the frame the last period ended on, read
     * back from the audio, against the shown position: the clock ran up to ~95 ms ahead of it */
    for (int pc = 2; pc <= 6; pc += 4) {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      d.clk.pitch_q16 = 65536 + 65536 * pc / 100;
      mdj_clock_update_rate(&d.clk);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 172; k++)
        mdj_deck_render(&d, b, 256);
      double tempo = (double)d.clk.pitch_q16 / 65536.0, emax = 0, lmax = 0, cmax = 0;
      uint64_t out = 0, next = 2205, at = 0;
      uint32_t ls = mdj_deck_shown_pos(&d), lc = mdj_clock_frame(&d.clk);
      int samples = 0, sstill = 0, cstill = 0;
      for (int k = 0; k < 4 * 172; k++) {
        mdj_deck_render(&d, b, 256);
        out += 256;
        double heard = ramp_at(b, 255);
        uint32_t s = mdj_deck_shown_pos(&d), c = mdj_clock_frame(&d.clk);
        if (fabs((double)s - heard) > lmax)
          lmax = fabs((double)s - heard);
        if ((double)c - heard > cmax)
          cmax = (double)c - heard;
        if (out >= next) {
          next += 2205;
          samples++;
          double e = (double)s - (double)ls - (double)(out - at) * tempo;
          if (fabs(e) > emax)
            emax = fabs(e);
          if (s == ls)
            sstill++;
          if (c == lc)
            cstill++;
          ls = s;
          lc = c;
          at = out;
        }
      }
      CHECK(
          samples >= 78 && !sstill && emax <= 4.0 && cstill * 100 >= samples * 15,
          "MASTER TEMPO at +%d %%: over %d pictures 50 ms apart the shown position moved on every one by the frames rendered x the tempo, within %.1f frames (4); the clock stood still on %d of them (%.0f %%; 15 %% or more: the control sees it)",
          pc, samples, emax, cstill, 100.0 * cstill / samples);
      CHECK(
          lmax <= 441.0 && cmax >= 2205.0,
          "MASTER TEMPO at +%d %%: the shown position at most %.1f ms from the frame each period ends on, read back from the audio (10 ms: the stretcher's splices move the frame heard by up to half its seek); the clock up to %.1f ms ahead of it (50 ms or more)",
          pc, lmax * 1000.0 / RATE, cmax * 1000.0 / RATE);
      mdj_deck_free(&d);
    }
    /* a hot cue, a loop's wrap, REV, a pause: at the cue as soon as it is pressed and a period on by the tempo (the
     * clock ~93 ms past it); in a loop shorter than the look-ahead the frame heard, folded into the loop as the landing
     * does; backwards with REV; a pause settles on the clock once its tail has played out */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      d.clk.pitch_q16 = 65536 + 3932;
      mdj_clock_update_rate(&d.clk);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 172; k++)
        mdj_deck_render(&d, b, 256);
      uint32_t hc = P0 + 3 * RATE;
      d.hot[0] = hc;
      mdj_hot_press(&d, 0, 0);
      uint32_t s0 = mdj_deck_shown_pos(&d);
      mdj_deck_render(&d, b, 256);
      uint32_t s1 = mdj_deck_shown_pos(&d), c1 = mdj_clock_frame(&d.clk);
      double want = hc + 256.0 * (65536 + 3932) / 65536.0;
      CHECK(
          s0 == hc && fabs(s1 - want) <= 4.0 && c1 >= hc + 3000,
          "a hot cue at +6 %% with MASTER TEMPO: shown at the cue as it is pressed (%u, the cue %u), %+.1f frames from the cue + a period x the tempo after the first period (the clock %u frames past the cue, %.0f ms)",
          s0, hc, s1 - want, c1 - hc, (c1 - hc) * 1000.0 / RATE);
      /* (a short look-ahead: the ear and the clock both in the loop set below, which then holds) */
      int w = 0;
      while (w < 400 && (int64_t)mdj_clock_frame(&d.clk) - (int64_t)mdj_deck_heard_pos(&d) >= 1000) {
        mdj_deck_render(&d, b, 256);
        w++;
      }
      uint32_t li = mdj_deck_heard_pos(&d) - 100, lo = li + 1500;
      d.loop_in = li;
      d.loop_out = lo;
      d.loop_active = 1;
      double lmax = 0;
      int inside = 1, laps = 0, read = 0;
      for (int k = 0; k < 172; k++) {
        mdj_deck_render(&d, b, 256);
        uint32_t s = mdj_deck_shown_pos(&d);
        double heard = ramp_at(b, 255);
        int64_t ahead = mdj_kl_avail(&d.kl) - mdj_kl_heard(&d.kl);
        if (ahead > laps)
          laps = (int)ahead;
        /* (the distance round the loop; not where the period ends in a crossfade, which blends two places of the
         * ramp) */
        if (k > 4 && mdj_kl_seq_pos(&d.kl) > d.kl.ovl + 2) {
          read++;
          if (s < li || s >= lo)
            inside = 0;
          double e = fabs((double)s - heard);
          if (e > lo - li - e)
            e = lo - li - e;
          if (e > lmax)
            lmax = e;
        }
      }
      CHECK(
          w < 400 && d.loop_active && inside && read >= 100 && laps > 2 * 1500 && lmax <= 441.0,
          "a 34 ms loop with MASTER TEMPO at +6 %% (up to %d frames rendered ahead of the ear: more than two laps): the shown position stays in the loop, at most %.1f ms round it from the frame heard (%d readings)",
          laps, lmax * 1000.0 / RATE, read);
      d.loop_active = 0;
      mdj_deck_seek(&d, P0 + 6 * RATE);
      mdj_reverse(&d, 1);
      double rmax = 0;
      uint32_t rs = 0;
      int back = 1;
      for (int k = 0; k < 172; k++) {
        mdj_deck_render(&d, b, 256);
        uint32_t s = mdj_deck_shown_pos(&d);
        double heard = ramp_at(b, 255);
        if (k > 40) {
          if (fabs((double)s - heard) > rmax)
            rmax = fabs((double)s - heard);
          if (rs && s >= rs)
            back = 0;
        }
        rs = s;
      }
      CHECK(
          back && rmax <= 441.0,
          "REV with MASTER TEMPO at +6 %%: the shown position goes back every period, at most %.1f ms from the frame heard (the look-ahead lies the other way)",
          rmax * 1000.0 / RATE);
      mdj_reverse(&d, 0);
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      mdj_play_pause(&d);
      uint32_t cp = mdj_clock_frame(&d.clk), sp = mdj_deck_shown_pos(&d);
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      uint32_t s2 = mdj_deck_shown_pos(&d);
      CHECK(
          sp < cp && s2 == cp && s2 == mdj_clock_frame(&d.clk),
          "PAUSE with MASTER TEMPO: the shown position %u frames behind the stopped clock at the pause (its tail still to be heard), on it 0.5 s later (%u, the clock %u)",
          cp - sp, s2, cp);
      mdj_deck_free(&d);
    }
    /* the stretcher on a paused deck (F5): it plays out its tail, then stands — no sequence made, no search — until
     * PLAY, which it then gives at once: the first period from the frame PLAY started from. With MASTER TEMPO at +6 %
     * and with KEY SHIFT +2 (keylock off), its other user */
    for (int ks = 0; ks < 2; ks++) {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      d.clk.pitch_q16 = 65536 + 3932;
      mdj_clock_update_rate(&d.clk);
      if (ks)
        mdj_key_shift_set(&d, 2);
      else
        mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 172; k++)
        mdj_deck_render(&d, b, 256);
      mdj_play_pause(&d);
      uint32_t cp = mdj_clock_frame(&d.clk);
      int tail = 0, last = 0;
      /* 0.25 s: the tail, then silence */
      for (int k = 0; k < 43; k++) {
        mdj_deck_render(&d, b, 256);
        int nz = 0;
        for (int i = 0; i < 512; i++)
          if (b[i])
            nz = 1;
        if (nz) {
          tail++;
          last = k;
        }
      }
      uint32_t s0 = d.kl.nseq, c0 = d.kl.ncand;
      int quiet = 1;
      for (int k = 0; k < 172; k++) {
        mdj_deck_render(&d, b, 256);
        for (int i = 0; i < 512; i++)
          if (b[i])
            quiet = 0;
      }
      uint32_t ds = d.kl.nseq - s0, dc = d.kl.ncand - c0;
      int idle = d.kl_idle;
      mdj_play_pause(&d);
      mdj_deck_render(&d, b, 256);
      int first = -1;
      for (int i = 0; i < 256 && first < 0; i++)
        if (b[i * 2] || b[i * 2 + 1])
          first = i;
      double h0 = ramp_at(b, 0);
      CHECK(
          tail > 0 && last < 20 && quiet && idle && ds == 0 && dc == 0,
          "%s, PAUSE: the tail heard for %d period(s) (the last %d), then silence; over the next second the stretcher stands: %u sequences made, %u candidates searched (it worked on the zeros until test player 5.1)",
          ks ? "KEY SHIFT +2 (keylock off) at +6 %" : "MASTER TEMPO at +6 %", tail, last + 1, ds, dc);
      CHECK(
          first == 0 && h0 == (double)cp,
          "%s, PLAY after 1.25 s paused: heard from the first frame of the first period (frame %d of it), from the frame PLAY started from (%.0f, the clock stopped at %u; until test player 5.1 the silence the stretcher held came first, 18-78 ms)",
          ks ? "KEY SHIFT +2 (keylock off) at +6 %" : "MASTER TEMPO at +6 %", first, h0, cp);
      mdj_deck_free(&d);
    }
    /* the pause itself, bit for bit as before: a twin deck in SLIP PAUSE, whose stretcher never stands (below) and is
     * fed the same zeros a paused deck's was until test player 5.1, gives the same audio — the tail, its fade into the
     * silence, the silence — so the stretcher stands only once it has nothing left but silence (mdj_kl_quiet). Paused
     * at 8 moments of a sequence each, at -8, -6, 0, +6 and +8 % */
    {
      int pairs = 0, same = 0, stood = 0;
      static int16_t ba[256 * 2], bb[256 * 2];
      for (int pc = -8; pc <= 8; pc += 2) {
        if (pc == -4 || pc == -2 || pc == 2 || pc == 4)
          continue;
        for (int ph = 0; ph < 8; ph++) {
          mdj_deck_t e;
          mdj_deck_init(&d, t, N, RATE, g0);
          mdj_deck_init(&e, t, N, RATE, g0);
          mdj_deck_t *dd[2] = {&d, &e};
          for (int z = 0; z < 2; z++) {
            mdj_deck_t *x = dd[z];
            x->quantize = 0;
            x->vinyl = 1;
            mdj_deck_seek(x, P0);
            x->clk.pitch_q16 = 65536 + 65536 * pc / 100;
            mdj_clock_update_rate(&x->clk);
            mdj_master_tempo(x, 1);
            x->clk.playing = 1;
            if (z)
              mdj_slip_set(x, 1);
          }
          for (int k = 0; k < 86 + ph * 2; k++) {
            mdj_deck_render(&d, ba, 256);
            mdj_deck_render(&e, bb, 256);
          }
          mdj_play_pause(&d);
          mdj_play_pause(&e);
          int eq = e.slip_paused && !d.slip_paused;
          for (int k = 0; k < 172; k++) {
            mdj_deck_render(&d, ba, 256);
            mdj_deck_render(&e, bb, 256);
            if (memcmp(ba, bb, sizeof ba))
              eq = 0;
          }
          pairs++;
          same += eq;
          stood += d.kl_idle;
          mdj_deck_free(&d);
          mdj_deck_free(&e);
        }
      }
      CHECK(
          same == pairs && stood == pairs,
          "a pause with MASTER TEMPO, at -8, -6, 0, +6 and +8 %% and 8 moments of a sequence each: the same audio bit for bit for 1 s as a twin deck in SLIP PAUSE, whose stretcher goes on taking zeros (%d of %d pairs; the stretcher stood at the end in %d)",
          same, pairs, stood);
    }
    /* SEARCH held on a paused deck whose stretcher stands (Addendum 76 §4: the scan after 300 ms held): the scan is
     * heard through the stretcher, afresh at the clock, at once */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 172; k++)
        mdj_deck_render(&d, b, 256);
      mdj_play_pause(&d);
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      int idle = d.kl_idle;
      mdj_search(&d, 1);
      int k = 0, scan = -1, first = -1;
      for (; k < 200; k++) {
        int was = d.scan;
        mdj_deck_render(&d, b, 256);
        if (scan < 0 && d.scan)
          scan = k;
        if (scan >= 0) {
          for (int i = 0; i < 256 && first < 0; i++)
            if (b[i * 2] || b[i * 2 + 1])
              first = (k - scan) * 256 + i;
        }
        if (was && first >= 0)
          break;
      }
      mdj_search(&d, 0);
      CHECK(
          idle && scan >= 0 && first == 0,
          "SEARCH held on a paused deck with MASTER TEMPO, its stretcher standing (%s): the scan (from period %d of the hold) heard from the first frame of its first period (frame %d)",
          idle ? "yes" : "no", scan, first);
      mdj_deck_free(&d);
    }
    /* the standing stretcher's block is silence whatever the deck does meanwhile: a hand on and off the platter of the
     * paused deck with VINYL SPEED ADJUST's start set (Addendum 35) leaves the platter's speed ramping back, and a
     * paused render in a ramp returns before it writes the block (its caller clears it after the frames it was told of;
     * the standing stretcher tells of all of them) */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      d.vinyl = 1;
      d.start_frames = 4410;
      d.vsa_mode = 0;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      for (int k = 0; k < 172; k++)
        mdj_deck_render(&d, b, 256);
      mdj_play_pause(&d);
      for (int k = 0; k < 86; k++)
        mdj_deck_render(&d, b, 256);
      mdj_jog(&d, 0, 2000, 1);
      for (int k = 0; k < 4; k++)
        mdj_deck_render(&d, b, 256);
      mdj_jog(&d, 0, 2000, 0);
      int ramp = d.jog_vel_q16 != 65536, quiet = 1, ret = 1;
      for (int k = 0; k < 86; k++) {
        for (int i = 0; i < 512; i++)
          b[i] = 0x1234;
        uint32_t got = mdj_deck_render(&d, b, 256);
        if (got != 256)
          ret = 0;
        for (int i = 0; i < 512; i++)
          if (b[i])
            quiet = 0;
      }
      CHECK(
          ramp && d.kl_idle && quiet && ret,
          "a paused deck with MASTER TEMPO and VINYL SPEED ADJUST's start, a hand on its platter and off (the platter's speed ramping back: %s): the standing stretcher (%s) gives silence, every frame of every period (%s), all of them told of",
          ramp ? "yes" : "no", d.kl_idle ? "yes" : "no", quiet ? "yes" : "no");
      mdj_deck_free(&d);
    }
    /* SLIP PAUSE (VINYL, slip on) is not a plain pause: its background runs on through the stretcher (Addendum 52, 76
     * §2), which does not stand */
    {
      mdj_deck_init(&d, t, N, RATE, g0);
      d.quantize = 0;
      d.vinyl = 1;
      mdj_deck_seek(&d, P0);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      mdj_slip_set(&d, 1);
      for (int k = 0; k < 172; k++)
        mdj_deck_render(&d, b, 256);
      mdj_play_pause(&d);
      int sp = d.slip_paused;
      for (int k = 0; k < 43; k++)
        mdj_deck_render(&d, b, 256);
      uint32_t s0 = d.kl.nseq;
      int64_t sh0 = d.slip_pos;
      int off = 0;
      for (int k = 0; k < 172; k++) {
        mdj_deck_render(&d, b, 256);
        if (mdj_deck_shown_pos(&d) != mdj_clock_frame(&d.clk))
          off++;
      }
      CHECK(
          sp && !d.kl_idle && d.kl.nseq > s0 + 5 && d.slip_pos > sh0 && !off,
          "SLIP PAUSE with MASTER TEMPO: the stretcher goes on (%u sequences in a second) and the background with it (%.2f s on); the shown position on the stopped clock all the while, %d period(s) off it (the zeros it takes are no track: counted, the picture swung by up to the look-ahead)",
          d.kl.nseq - s0, (double)((d.slip_pos - sh0) >> 32) / RATE, off);
      mdj_deck_free(&d);
    }
    free(t);
  }
  printf(
      "\n[24] test player 6g (FINDINGS Addendum 90 §5; DECISIONS Q200's second item): with REV and the stretcher in (MASTER TEMPO, KEY SHIFT) the heard position, which BEAT SYNC, the output clock and Pro DJ Link use, is the clock plus the look-ahead, not less it (test player 5.1's check, its low 5: up to 175 ms off) — 2 ms clicks every 0.7 s, played backwards, each where mdj_deck_heard_pos said the deck was\n");
  {
    for (int ri = 0; ri < 3; ri++) {
      uint32_t SR = ri == 1 ? 96000 : 44100, N = SR * 16;
      int16_t *t = calloc((size_t)N * 2, 2);

      enum { NC = 10 };

      uint32_t X[NC];
      double mf = 0;
      for (uint32_t i = 0; i < N; i++) {
        int v = (int)lrint(3000.0 * sin(2 * M_PI * 220.0 * i / SR));
        t[i * 2] = t[i * 2 + 1] = (int16_t)v;
      }
      /* (each click's last frame: X) */
      for (int c = 0; c < NC; c++) {
        X[c] = SR * 12 - (uint32_t)((uint64_t)SR * 7 * c / 10);
        for (uint32_t k = 0; k < SR / 500; k++)
          t[(X[c] - k) * 2] = t[(X[c] - k) * 2 + 1] = 30000;
      }
      for (int rev = 0; rev < 2; rev++) {
        mdj_grid_t g0;
        memset(&g0, 0, sizeof g0);
        mdj_deck_init(&d, t, N, SR, g0);
        d.clk.playing = 1;
        d.clk.pitch_q16 = 65536 + 65536 * 6 / 100;
        mdj_clock_update_rate(&d.clk);
        if (ri == 2)
          mdj_key_shift_set(&d, 3);
        else
          mdj_master_tempo(&d, 1);
        mdj_reverse(&d, rev);
        mdj_deck_seek(&d, rev ? SR * 13 : SR * 5);
        static int16_t ob[64 * 2];
        uint64_t fr = 0, quiet = 0;
        int c = 0;
        /* (source frames heard an output frame: the tempo) */
        double sum = 0, worst = 0, sp = (double)d.clk.pitch_q16 / 65536.0 * SR / RATE;
        while (fr < (uint64_t)RATE * 14 && c < NC) {
          uint32_t hb = mdj_deck_heard_pos(&d);
          uint32_t got = mdj_deck_render(&d, ob, 64);
          if (!got)
            break;
          for (uint32_t i = 0; i < got && c < NC; i++) {
            if (fr + i < quiet || ob[i * 2] < 10000)
              continue;
            double heard = rev ? hb - (double)i * sp : hb + (double)i * sp;
            double best = 1e9;
            for (int k = 0; k < NC; k++) {
              double e = (rev ? (double)X[k] - heard : heard - ((double)X[k] - SR / 500 + 1)) * 1000.0 / SR;
              if (fabs(e) < fabs(best))
                best = e;
            }
            sum += best;
            if (fabs(best) > fabs(worst))
              worst = best;
            c++;
            quiet = fr + i + RATE / 4;
          }
          fr += got;
        }
        double mean = c ? sum / c : 1e9;
        const char *what = ri == 2 ? "KEY SHIFT +3" : "MASTER TEMPO";
        if (!rev) {
          mf = mean;
          CHECK(
              c >= 8 && fabs(mean) < 15.0 && fabs(worst) < 25.0,
              "%u Hz source, %s at +6 %%, forwards (as before): %d clicks heard %+.1f ms from mdj_deck_heard_pos on average, worst %+.1f ms",
              SR, what, c, mean, worst);
        } else
          CHECK(
              c >= 8 && fabs(mean - mf) < 3.0 && fabs(worst) < 25.0,
              "%u Hz source, %s at +6 %%, REV: %d clicks heard %+.1f ms from mdj_deck_heard_pos on average (forwards %+.1f: within 3 ms of it), worst %+.1f ms",
              SR, what, c, mean, mf, worst);
        mdj_deck_free(&d);
      }
      free(t);
    }
    /* (6g's fix round, the independent check's L5: the fold had no test) REV in an active loop: the clock wraps from
     * the in-point to the out-point the look-ahead before the ear does, and the frame heard, the clock plus the
     * look-ahead, lies past the out-point until the ear wraps too: folded into the loop it is the frame the ear is on,
     * near the in-point */
    {
      uint32_t SR = 44100, N = SR * 16, L0 = SR * 5, L1 = SR * 6, X = L0 + SR * 3 / 1000;
      int16_t *t = calloc((size_t)N * 2, 2);
      for (uint32_t i = 0; i < N; i++) {
        int v = (int)lrint(3000.0 * sin(2 * M_PI * 220.0 * i / SR));
        t[i * 2] = t[i * 2 + 1] = (int16_t)v;
      }
      /* (a 2 ms click ending 3 ms after the in-point: heard backwards just before the ear wraps) */
      for (uint32_t k = 0; k < SR / 500; k++)
        t[(X - k) * 2] = t[(X - k) * 2 + 1] = 30000;
      mdj_grid_t g0;
      memset(&g0, 0, sizeof g0);
      mdj_deck_init(&d, t, N, SR, g0);
      d.clk.playing = 1;
      d.clk.pitch_q16 = 65536 + 65536 * 6 / 100;
      mdj_clock_update_rate(&d.clk);
      mdj_master_tempo(&d, 1);
      mdj_reverse(&d, 1);
      mdj_deck_seek(&d, L0 + SR / 2);
      d.loop_in = L0;
      d.loop_out = L1;
      d.loop_active = 1;
      static int16_t ob[64 * 2];
      uint64_t fr = 0, quiet = 0;
      int c = 0, outside = 0, blocks = 0, folded = 0;
      double worst = 0, sp = (double)d.clk.pitch_q16 / 65536.0;
      while (fr < (uint64_t)RATE * 6) {
        uint32_t hb = mdj_deck_heard_pos(&d), cp = mdj_clock_frame(&d.clk);
        if (hb < L0 || hb >= L1)
          outside++;
        if (cp > hb && cp - hb > SR / 2)
          folded++;
        blocks++;
        uint32_t got = mdj_deck_render(&d, ob, 64);
        if (!got)
          break;
        for (uint32_t i = 0; i < got; i++) {
          if (fr + i < quiet || ob[i * 2] < 10000)
            continue;
          double e = ((double)X - (hb - (double)i * sp)) * 1000.0 / SR;
          if (fabs(e) > fabs(worst))
            worst = e;
          c++;
          quiet = fr + i + RATE / 4;
        }
        fr += got;
      }
      CHECK(
          d.loop_active && d.reverse && !outside && folded > 0 && c >= 4 && fabs(worst) < 25.0,
          "a 1 s loop played backwards with MASTER TEMPO at +6 %%: the heard position inside the loop at each of %d periods of 64 frames (%d outside; in %d of them the clock had wrapped to the out-point and the ear not yet: folded), a click 3 ms after the in-point heard on each of %d passes within %+.1f ms (worst) of where it said",
          blocks, outside, folded, c, worst);
      mdj_deck_free(&d);
      free(t);
    }
  }

  /* the place of a jump that is put off is reckoned from where the music is by then; and in a loop that runs, round it.
   * With no loop on the deck there is no loop's beginning to reckon with: its frame shifted by 32 bits was undefined
   * (the review of release A65), which only this build under the sanitizers tells */
  printf("\n[25] a jump that is put off, on a deck without a loop\n");
  {
    const uint32_t frames = 20 * RATE;
    int16_t *t = make_track(frames);
    static mdj_deck_t d;
    mdj_deck_init(&d, t, frames, RATE, make_grid(frames));
    mdj_deck_seek(&d, 5 * RATE);
    d.clk.playing = 1;
    d.quantize = 1;
    d.hot[0] = 10 * RATE;
    d.jump.to = d.hot[0];
    const int none = d.loop_in == MDJ_NOCUE && !d.loop_active;
    const int from = 5 * RATE + 1000, beat = RATE * 60 / 128; /* (the grid is even, and begins with the track) */
    const int due = ((int)d.hot[0] % beat - from % beat + beat) % beat;
    const int after = (int)(mdj_jump_after(&d, (int64_t)1000 << 32) >> 32);
    CHECK(
        none && abs(after - due) <= 1,
        "a jump put off on a deck without a loop: reckoned straight on, %d frames until the music stands in its beat as the cue does (%d)",
        after, due);
    mdj_deck_free(&d);
    free(t);
  }

  if (fails)
    return verdict();
  printf("\nALL DECK TESTS PASSED (0 failures)\n"); /* verify.sh and tools/oldkernel/ ask for this line */
  return 0;
}
