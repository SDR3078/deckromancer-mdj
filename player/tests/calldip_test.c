/* calldip_test — CUE/LOOP CALL and the loop-repeat dip as the CDJ-2000NXS2 does them (test player 6h; DECISIONS Q251,
 * Q252, W59; FINDINGS Addendum 91 §1, §2): src/dj/mdj_deck.h's mdj_mem_call and mdj_dip_*, against the CDJ's own
 * program as measured in its emulator (work/cdj_pause/CALL.md and LOOP.md, outside the tree: their rule tables; numbers
 * only here). No hardware, synthetic tracks only: a ramp that names its frames (L = (frame & 0xffff) - 32768, R = frame
 * >> 16, pause_test's), and a level track (every frame 16000, 16000) whose output is the gain itself. 256-frame
 * periods, the output at 44.1 kHz.
 *   CALL (Q251, CALL.md's rule table)
 *   [1]  CALL back while playing (CDJ mode): the sound cut hard (the last frame played the track's, exact zero from the
 *        next: no fade), the deck standing silent on the called point, which is now the cue point; PLAY: the track from
 *        it at once, bit for bit; a back cue returns there
 *   [2]  CALL while paused, the stutter sounding: cut hard, silent on the called point, the cue moved
 *   [3]  CALL standing on a cue point: silent throughout; back steps point by point (a stored loop's in-point among
 *        them, armed), at the first point nothing; forward the same way back, at the last nothing
 *   [4]  on a called point: the jog ignored, a SEARCH tap starts the stutter with P unchanged; CUE held previews from
 *        it, its release the 16-frame fade back onto it
 *   [5]  a stored loop: CALL stands silent on its in-point, the loop armed; PLAY loops at once (no fade-in); a back cue
 *        during it returns to the in-point with the loop still armed, and PLAY loops again; CUE held previews it,
 *        looping, its release back on the in-point, armed
 *   [6]  while a loop plays CALL back halves it and forward doubles it (no call); during a CUE preview, and paused,
 *        CALL calls
 *   [7]  VINYL mode with VINYL SPEED ADJUST's brake and start set: CALL while playing a hard cut (no brake), PLAY from
 *        the called point at once (no start ramp); PLAY after a plain pause still ramps (the control); a loop playing,
 *        PAUSE's brake under way (the clock still playing): CALL calls, it does not halve the loop (6h's check, L2)
 *   [8]  hot cues unchanged: a hot cue jumps and plays at once; MASTER TEMPO: CALL cuts the stretcher's sound hard
 *   The loop-repeat dip (Q252, LOOP.md's rule table; S(x) = 3x^2 - 2x^3)
 *   [9]  a loop of 46,054 frames (LOOP.md's N1) at tempo 0, played from its in-point: the first pass a copy but its
 *        last 44 frames, scaled by S(j/44), its last frame an exact zero; every later pass the same and its first 43
 *        frames by S((i + 1)/44); every pass exactly out - in long; the deck's 43 gains to 5 digits of LOOP.md's fade
 *        table (the CDJ's measured gains)
 *   [10] which loops dip: 4,096 frames and longer, none below (LOOP.md's measured lengths: all but its hand-set 3,846,
 *        which dipped there)
 *   [11] the tempo at +8.9 % and -8.9 %: the dip on the track's frames through the varispeed, each output frame's gain
 *        S at its source position, about 44 / s output frames a side, no exact zero; each pass (out - in) / s frames on
 *        average
 *   [12] a 48 kHz track: 48 of its frames a side (1 ms), through the source/output ratio; VINYL mode the same as CDJ
 *        mode
 *   [13] MASTER TEMPO at 0 and +8.9 %: the dip goes through the stretcher, smeared there (as the CDJ's: LOOP.md §3),
 *        one dip a pass
 *   [14] the first repeat after LOOP OUT with the playhead past the end: the last frame played held and faded over 43
 *        frames by 1 - S((k + 1)/44), 2 zero frames, the loop from in + 33 with the fade-in S((i + 1)/44); then the
 *        regular dip; with QUANTIZE's end a part of a beat behind the playhead, the landing in + that part + 33 (the
 *        place in the beat kept)
 *   [15] a halving whose end lies behind the playhead: the track on for 18 frames by S(j/44) from j = 43 (the CDJ's
 *        pre-fade, 6h's check L3), the last of them held and faded over 87 frames by 1 - S((k + 1)/88), 10 zero frames,
 *        the loop from in + 69 with the fade-in; a new end 43 frames ahead: the same jump, and since release A65 with
 *        QUANTIZE off from anywhere, at a doubling too. With QUANTIZE and a beat grid 44 frames ahead: none, the
 * regular fade-out's whole curve (6h's check, L8: "behind or near"); nor at a halving whose end lies far ahead, at a
 *        doubling, and for a loop not made shorter; CALL back during loop playback: the same halving
 *   [16] no dip: LOOP IN while playing, EXIT (the old end played through), PLAY from the in-point, RELOOP from outside
 *        the loop (a hard jump, full level both sides), REV in a loop (the hard join kept), the pause's stutter inside
 *        a loop (hard seams, Q241), a hot cue in a fade
 *   [17] SLIP's return from a loop: the last frame held and faded over 43 frames, 2 zero frames, then the track where
 *        it would have been, with the fade-in
 *   [18] a relocation ends the dip's state at once (6h's check, L5): a hot cue in a halving's pre-fade, its hold, its
 *        zeros or the fade-in after it: the track from the cue bit for bit at once and on through the old landing (no
 *        stale fade-in there); a hot loop right after LOOP OUT past the end (the first repeat's jump armed): the
 *        regular repeat, no jump
 *   [19] with QUANTIZE on and a beat grid a loop halved behind the playhead plays the beat out that runs, or a loop of
 *        a beat or less to its end, and repeats from its start, as a CDJ with a beat grid (release A65; DECISIONS Q309,
 *        FINDINGS Addendum 107 §3, §6; tests/jumpwait_test.c [9] has the rest): a 4-beat AUTO LOOP, a 128 BPM grid,
 *        halved at the loop's beats 3.26 and 2.26, and a loop of one beat at 0.76, by LOOP 1/2X, a smaller BEAT LOOP
 *        size and CALL back. With the new end 43 frames ahead of the playhead, where there is no time for the edge,
 *        DECISIONS Q257's jump: it sounds as the CDJ's without a grid (the pre-fade, the hold, the zeros, the fade-in)
 *        but lands in phase, where the wrap before 6h had the track when the fade-in begins (at +6 % the clock exactly
 *        there). QUANTIZE off with the grid, and QUANTIZE on with no grid: in + 69, the CDJ's
 *   Release A61 (6h's fresh look, work/tp6h/patches/CHECK2_6H.md, its lows L-B and L-D; and a fault found with them)
 *   [20] a halving pressed while the old loop's own end dip runs: the pre-fade multiplied into it (LOOP.md: the jump's
 *        fade "multiplied into a fade already running"), zero from the old loop's last frame on; on the level track the
 *        output never rises from before the key to the fade-in
 *   [21] a loop made many times shorter (three beats by hand, set to 1/4 beat): the pass to its old end, then whole
 *        ones; QUANTIZE off: in + 69; a fault in the beat grid just there: the jump in phase, wrapped into it by the
 *        remainder, as everywhere until release A65. (Until A64 a loop of 128 frames, halved to 64: no loop is that
 *        short any more, FINDINGS Addendum 105 §11)
 *   [22] a loop too short to dip (under MDJ_DIP_MIN), halved: to its old end, then hard joins, every pass bit for bit
 *        (3,000 frames, and 300, next to the shortest there is); and a fade-in still running at its end, set by hand,
 *        since no jump lands there any more: it ends at the wrap
 *   Release A61's independent review (work/rel61/patches/REVIEW_A61.md: its L1, L2 and N1)
 *   [23] PAUSE right after a halving in CDJ mode: the jump not finished is dropped; PLAY gives its 12 zeros, then the
 *        track from P (taken into the loop), bit for bit; with MASTER TEMPO at six playheads no dip after PLAY (the
 *        review's probe4); a jump's fade-in still to end at the PAUSE, P moved back before its landing: dropped too,
 *        the track bit for bit through the old landing
 *   [24] VINYL with its start ramp: PAUSE during the start turns it into the brake and pauses the CDJ's way; VINYL off
 *        there: 1300 zeros, then the stutter; CUE there sets the cue and stands silent (Q248)
 *   [25] LOOP OUT on a paused deck with its end at P, then P moved back into the loop by SEARCH: the first repeat after
 *        PLAY the regular one; P moved on past the end: LOOP OUT's jump, as without the taps
 *   Its fresh check (work/rel61/patches/CHECK_A61.md: its M1, L1 and L2)
 *   [26] a back cue during VINYL's start or its brake ends the ramp: the next PLAY starts at once (in A60 too: PLAY was
 *        dead for about 3.5 s); since its third check's round the ramp is read right after the back cue, before a
 *        render (the render's rule ends it too)
 *   [27] a stopped deck keeps no VINYL start or brake: the track's end ends it in its render (during a start and
 *        during a brake; PLAY then starts the deck, also after a search back; PLAY at the end leaves none: LOAD LOCK
 *        free), and the stick that is gone ends it at once; PLAY starts the deck then, before a render and after
 *   [28] a CUE preview ends a SLIP PAUSE (as on a CDJ), and PLAY plays from the CUE point; PAUSE in that start: a
 *        SEARCH tap moves P
 *   Its second check (work/rel61/patches/CHECK2_A61.md: its M-a and L-a)
 *   [29] a let-go during a CUE preview starts VINYL's start; the preview's end ends it, PLAY starts at once (also with
 *        MASTER TEMPO)
 *   [30] a coast at a back cue or CALL ends with the deck: the reads after that start nothing, PLAY plays (from a
 *        called point bit for bit); the stick that is gone ends one too (in SLIP without a return to the shadow); CALL
 *        during VINYL's start: PLAY from the called point without one
 *   Its third check (work/rel61/patches/CHECK3_A61.md: its L-1 to L-4)
 *   [31] the stick gone during VINYL's brake: a hot cue plays on at full speed after it, CUE previews at full speed
 *   [32] a back cue, CALL or the preview's end during a coast, PLAY before the next render: PLAY plays (it was taken as
 *        PAUSE)
 *   [33] SLIP PAUSE's brake ends with the deck, as every ramp does: after a hot cue that is let go in it, or with the
 *        stick gone, PLAY spins up from a stand, and the next hot cue and a CUE preview play on at full speed. (Up to
 *        release A64 it stayed, for PLAY to go on from its speed, and whatever else started the deck slowed down and
 *        died with it: FINDINGS Addendum 92 §8, the final check's L-1.) A VINYL start ends with the deck in SLIP PAUSE
 *        too (LOAD LOCK free, Pro DJ Link not moving). A slip hot cue held into the track's end, in a start or in the
 *        brake PAUSE makes of it: the deck is back on its track there, and the ramp ends as it would have
 *   Release A62 (A61's final check: its L-3)
 *   [34] a stop that is no key handler during a coast (SLIP PAUSE's pad release, a loop left in SLIP PAUSE, the stick
 *        gone, the track's end in a render): the coast ends with the deck. PLAY before the next render plays (it was
 *        taken as PAUSE); a hot cue or CUE there plays at full speed from its point (it followed the stale coast)
 *   [35] SLIP off in SLIP PAUSE is an ordinary pause: nothing of the STOP TIME's brake is left on the deck after a hot
 *        cue tapped in it, and the next hot cue plays on, KEYLOCK on or off
 * Prints its checks, "PASSED: 0 failure(s) (N checks)" and exits 0, or "FAILED: N failure(s)" and exits 1. usage:
 * calldip_test */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "dj/mdj_deck.h"
#include "only_tests.h"
#include "check.h"
#define RATE 44100u
#define PER  256u
#define LV   16000 /* the level track's value */

/* the ramp: frame f read back from any output frame */
static int16_t *make_ramp(uint32_t frames) {
  int16_t *t = malloc((size_t)frames * 4);
  for (uint32_t i = 0; i < frames; i++) {
    t[i * 2] = (int16_t)((int32_t)(i & 0xffff) - 32768);
    t[i * 2 + 1] = (int16_t)(i >> 16);
  }
  return t;
}

static int16_t *make_level(uint32_t frames) {
  int16_t *t = malloc((size_t)frames * 4);
  for (uint32_t i = 0; i < frames * 2; i++)
    t[i] = LV;
  return t;
}

static int is_zero(const int16_t *b, uint32_t i) {
  return !b[i * 2] && !b[i * 2 + 1];
}

/* the output: 256-frame periods appended to ob; pos0[k], rate[k]: the clock's source position and rate before period k
 * (for the gains) */
#define OBN (RATE * 20)
static int16_t ob[OBN * 2];
static uint32_t on;
static int64_t pos0[OBN / PER + 1], rq[OBN / PER + 1];

static void per(mdj_deck_t *d, uint32_t np) {
  for (uint32_t i = 0; i < np && on + PER <= OBN; i++) {
    pos0[on / PER] = d->clk.pos;
    rq[on / PER] = d->clk.rate_q32;
    uint32_t r = mdj_deck_render(d, ob + on * 2, PER);
    if (r < PER)
      memset(ob + (on + r) * 2, 0, (PER - r) * 4);
    on += PER;
  }
}

static uint32_t zrun(uint32_t at) {
  uint32_t k = 0;
  while (at + k < on && is_zero(ob, at + k))
    k++;
  return k;
}

static int allzero(uint32_t at, uint32_t n) {
  for (uint32_t i = 0; i < n; i++)
    if (at + i >= on || !is_zero(ob, at + i))
      return 0;
  return 1;
}

/* output frames [at, at+n) equal the track's frames [from, from+n), bit for bit */
static int same(const int16_t *src, uint32_t at, uint32_t from, uint32_t n) {
  return at + n <= on && !memcmp(ob + at * 2, src + (size_t)from * 2, (size_t)n * 4);
}

static mdj_grid_t g0;

static void fresh(mdj_deck_t *d, const int16_t *src, uint32_t F, uint32_t rate, uint32_t at, int cdj) {
  mdj_deck_free(d);
  mdj_deck_init(d, src, F, rate, g0);
  d->quantize = 0;
  d->clk.interp = 1;
  d->vinyl = !cdj;
  d->ticks_per_rev = 3840;
  mdj_clock_seek(&d->clk, at);
  on = 0;
}

static double S(double x) {
  if (x <= 0)
    return 0;
  if (x >= 1)
    return 1;
  return 3 * x * x - 2 * x * x * x;
}

/* output frame at, the track's frame f scaled by g: within 2 steps of f's value times g, an exact zero where g is 0 */
static int scaled(const int16_t *src, uint32_t at, uint32_t f, double g) {
  if (g <= 0)
    return is_zero(ob, at);
  for (int c = 0; c < 2; c++) {
    double w = src[f * 2 + c] * g;
    if (fabs(ob[at * 2 + c] - w) > 2.0)
      return 0;
  }
  return 1;
}

/* a pass's dip on the ramp at tempo 0: output frame `at` is the loop's frame `in` (a repeat: faded in when fin), the
 * pass len frames long, N frames a side; 1 when every frame is the track's, scaled as the CDJ's rule says (S(j/N)
 * before the end, the last frame zero) */
static int pass_ok(const int16_t *src, uint32_t at, uint32_t in, uint32_t len, int N, int fin) {
  if (at + len > on)
    return 0;
  for (uint32_t i = 0; i < len; i++) {
    double g = 1;
    uint32_t j = len - 1 - i;
    if ((int)j < N)
      g = S((double)j / N);
    if (fin && (int)i < N - 1)
      g *= S((double)(i + 1) / N);
    if (g >= 1) {
      if (memcmp(ob + (at + i) * 2, src + (size_t)(in + i) * 2, 4))
        return 0;
    } else if (!scaled(src, at + i, in + i, g))
      return 0;
  }
  return 1;
}

/* n frames of a repeat cut short (no end in them): the first N - 1 faded in by S((i + 1)/N), the rest a copy */
static int head_ok(const int16_t *src, uint32_t at, uint32_t in, uint32_t n, int N) {
  if (at + n > on)
    return 0;
  for (uint32_t i = 0; i < n; i++) {
    if ((int)i < N - 1) {
      if (!scaled(src, at + i, in + i, S((double)(i + 1) / N)))
        return 0;
    } else if (memcmp(ob + (at + i) * 2, src + (size_t)(in + i) * 2, 4))
      return 0;
  }
  return 1;
}

/* (6h's check, L3) a halving's jump from output frame a, the playhead at p: 18 frames of the track from p by S(j/44)
 * from j = 43 down (the CDJ's pre-fade), the last of them held and faded over 87 frames by 1 - S((k + 1)/88), 10 zero
 * frames, then the loop from land faded in by S((i + 1)/44); (release A61, 6h's fresh look's L-B) z: the old loop's
 * last frame when its end dip runs into the pre-fade, each pre-fade frame also by S((z - f)/44) there and zero from z
 * on (0: none); (L-A) all of it rendered (a + 158 frames with the whole fade-in), or no */
/* nin: the fade-in's frames looked at (43: all) */
static int jump_oz(const int16_t *src, uint32_t a, uint32_t p, uint32_t land, uint32_t z, int nin) {
  if (a + 115 + (uint32_t)nin > on)
    return 0;
  for (int i = 0; i < 18; i++) {
    double g = S((43 - i) / 44.0);
    uint32_t f = p + (uint32_t)i;
    if (z)
      g *= f >= z ? 0 : S((z - f) / 44.0);
    if (!scaled(src, a + i, f, g))
      return 0;
  }
  int32_t hl = ob[(a + 17) * 2], hr = ob[(a + 17) * 2 + 1];
  uint32_t h = a + 18;
  for (int k = 0; k < 87; k++) {
    double g = 1 - S((k + 1) / 88.0);
    if (fabs(ob[(h + k) * 2] - hl * g) > 1.5 || fabs(ob[(h + k) * 2 + 1] - hr * g) > 1.5)
      return 0;
  }
  if (!allzero(h + 87, 10) || is_zero(ob, h + 97))
    return 0;
  for (int i = 0; i < nin; i++)
    if (!scaled(src, h + 97 + i, land + i, S((i + 1) / 44.0)))
      return 0;
  return 1;
}

static int jump_ok(const int16_t *src, uint32_t a, uint32_t p, uint32_t land) {
  return jump_oz(src, a, p, land, 0, 43);
}

/* the ramp's frame named by output frame i (pause_test's ramp: L = (frame & 0xffff) - 32768, R = frame >> 16) */
static uint32_t named(uint32_t i) {
  return (uint32_t)(uint16_t)(ob[i * 2] + 32768) | ((uint32_t)(uint16_t)ob[i * 2 + 1] << 16);
}

/* (A61, L-B, L-E) the deck playing the loop [in, in + len) on track src from in + at, the playhead there to the frame
 * (CDJ mode, tempo pct %; QUANTIZE and the grid g as given); returns the output's frame at the key */
static uint32_t at_loop(mdj_deck_t *d, const int16_t *src, uint32_t F, mdj_grid_t g, int quant, int pct, uint32_t in,
                        uint32_t len, uint32_t at) {
  mdj_deck_free(d);
  mdj_deck_init(d, src, F, RATE, g);
  d->quantize = quant;
  d->vinyl = 0;
  d->clk.interp = 1;
  d->ticks_per_rev = 3840;
  on = 0;
  if (pct) {
    d->clk.pitch_q16 = 65536 + 65536 * pct / 100;
    mdj_clock_update_rate(&d->clk);
  }
  mdj_clock_seek(&d->clk, in + (at > 2000 ? at - 2000 : 0));
  d->loop_in = in;
  d->loop_out = in + len;
  d->loop_active = 1;
  d->clk.playing = 1;
  int64_t to = (int64_t)(in + at) << 32;
  while (d->clk.pos + ((int64_t)PER << 32) * 2 < to)
    per(d, 1);
  while (d->clk.pos < to && on < OBN)
    on += mdj_deck_render(d, ob + on * 2, 1);
  return on;
}

/* (DECISIONS Q257) the check's probe1 case: a 4-beat AUTO LOOP from beat 8 + 100 frames in CDJ mode (BLQ frames a beat:
 * 128 BPM), its in-point snapped with QUANTIZE on and a grid, the playhead run `to` frames into it (the first period's
 * end past it; exact: there to the frame, at tempo 0), at pct % of tempo; *P the clock there; returns the output's
 * frame at the key */
#define BLQ ((uint32_t)((uint64_t)RATE * 6000 / 12800))

/* QUANTIZE on, with a beat grid: nothing jumps there when a loop gets another size (release A65, FINDINGS Addendum 107
 * §3g; without them it goes back to its start at once) */
static void on_the_beat(mdj_deck_t *d) {
  static mdj_beat_t beats[64];
  for (uint32_t i = 0; i < 64; i++)
    beats[i] = (mdj_beat_t){i * BLQ, 12800, (uint8_t)(i % 4 + 1)};
  d->grid = (mdj_grid_t){beats, 64};
  d->quantize = 1;
}

static uint32_t qloop(mdj_deck_t *d, const int16_t *src, uint32_t F, mdj_grid_t g, int quant, int pct, uint32_t to,
                      int exact, int64_t *P) {
  mdj_deck_free(d);
  mdj_deck_init(d, src, F, RATE, g);
  d->quantize = quant;
  d->vinyl = 0;
  d->clk.interp = 1;
  d->ticks_per_rev = 3840;
  on = 0;
  if (pct) {
    d->clk.pitch_q16 = 65536 + 65536 * pct / 100;
    mdj_clock_update_rate(&d->clk);
  }
  mdj_clock_seek(&d->clk, 8 * BLQ + 100);
  d->clk.playing = 1;
  per(d, 2);
  mdj_auto_loop(d, 4);
  while (mdj_pos(d) < d->loop_in + to && !(exact && mdj_pos(d) + PER > d->loop_in + to))
    per(d, 1);
  if (exact && mdj_pos(d) < d->loop_in + to) {
    uint32_t n = d->loop_in + to - mdj_pos(d);
    on += mdj_deck_render(d, ob + on * 2, n);
  }
  *P = d->clk.pos;
  return on;
}

/* the first output frame from `at` that is the track's frame f (bit for bit) */
static uint32_t find(const int16_t *src, uint32_t at, uint32_t f) {
  for (uint32_t i = at; i < on; i++)
    if (!memcmp(ob + i * 2, src + (size_t)f * 2, 4))
      return i;
  return 0xffffffffu;
}

/* the level track's frame at source position p (32.32) as the clock renders it (the 16-tap sinc, the full-band bank:
 * |rate| <= 1.25): its gain 1 */
static int16_t lv_at(int64_t p) {
  int16_t t[32], l, r;
  for (int i = 0; i < 32; i++)
    t[i] = LV;
  mdj_sinc16b(MDJ_SINC, t, (uint32_t)((p & 0xffffffff) >> 16), &l, &r);
  return l;
}

/* the loop [in, in + len) on the level track at a rate off 1.0 (pos0, rq: each period's start): each output frame
 * against the level there times S at its source position x (the fade-out to the last frame z = len - 1 and the frames
 * after it; from the second pass the fade-in), N frames a side: *worst the largest difference, the dips (runs of frames
 * under the level) counted and measured, the period between them */
static void lv_dips(uint32_t in, uint32_t len, int N, uint32_t first_wrap, double *worst, int *dips, int *minw,
                    int *maxw, double *period, double *deep) {
  *worst = 0;
  *dips = 0;
  *minw = 1 << 30;
  *maxw = 0;
  *deep = 1;
  int wid = 0;
  uint32_t f0 = 0, f1 = 0;
  for (uint32_t i = 0; i < on; i++) {
    int64_t p = pos0[i / PER] + (int64_t)(i % PER) * rq[i / PER], L = (int64_t)len << 32, a = (int64_t)in << 32;
    /* (the wrap carries the overshoot) */
    while (p >= a + L)
      p -= L;
    double x = (double)(p - a) / 4294967296.0, z = len - 1.0, g = 1;
    if (fabs(z - x) < N)
      g = S(fabs(z - x) / N);
    /* (a repeat's fade-in: not on the first pass) */
    if (i >= first_wrap && x < N - 1)
      g *= S((x + 1) / N);
    int16_t lv = lv_at(p);
    double e = fabs(ob[i * 2] - lv * g);
    if (e > *worst)
      *worst = e;
    if (ob[i * 2] < lv - 1) {
      wid++;
      if (ob[i * 2] / (double)lv < *deep)
        *deep = ob[i * 2] / (double)lv;
    } else if (wid) {
      ++*dips;
      if (wid > *maxw)
        *maxw = wid;
      if (wid < *minw)
        *minw = wid;
      if (*dips == 1)
        f0 = i;
      f1 = i;
      wid = 0;
    }
  }
  *period = *dips > 1 ? (double)(f1 - f0) / (*dips - 1) : 0;
}

static int jogn(mdj_deck_t *d, int counts) {
  uint32_t p = mdj_pos(d);
  for (int i = 0; i < 10; i++) {
    mdj_jog(d, (int16_t)(counts / 10), 5805, 0);
    per(d, 1);
  }
  mdj_jog(d, 0, 5805, 0);
  return mdj_pos(d) == p;
}

int main(void) {
  setvbuf(stdout, 0, _IONBF, 0);
  const uint32_t F = RATE * 20;
  int16_t *rp = make_ramp(F), *lv = make_level(F);
  static mdj_deck_t d;
  memset(&d, 0, sizeof d);
/* the stored points of [1]-[8]: cues at 40,000 and 80,000, a loop [120,000, 166,054) (LOOP.md's N1 length), a cue at
 * 200,000 */
#define POINTS()              \
  do {                        \
    d.mem_in[0] = 40000;      \
    d.mem_out[0] = MDJ_NOCUE; \
    d.mem_in[1] = 80000;      \
    d.mem_out[1] = MDJ_NOCUE; \
    d.mem_in[2] = 120000;     \
    d.mem_out[2] = 166054;    \
    d.mem_in[3] = 200000;     \
    d.mem_out[3] = MDJ_NOCUE; \
    d.mem_n = 4;              \
  } while (0)

  printf("[1] CALL back while playing (CDJ mode): a hard cut, silent on the called point, the point the cue point\n");
  {
    fresh(&d, rp, F, RATE, 205000, 1);
    POINTS();
    d.clk.playing = 1;
    per(&d, 20);
    uint32_t a = on;
    int k = mdj_mem_call(&d, -1);
    per(&d, 40);
    CHECK(
        k == 3 && same(rp, 0, 205000, a) && allzero(a, 40 * PER),
        "the track bit for bit to the CALL (%u frames from 205000), exact zero from the next frame on (no fade: %u frames)",
        a, 40 * PER);
    CHECK(mdj_pos(&d) == 200000 && d.cue == 200000 && d.stut_cue && !d.stut && !d.clk.playing,
          "standing on the called point (%u), the cue point there (%u; the old one, frame 1, gone), silent",
          mdj_pos(&d), d.cue);
    a = on;
    mdj_play_pause(&d);
    per(&d, 20);
    CHECK(same(rp, a, 200000, 20 * PER),
          "PLAY: the track from the called point at once, bit for bit from its first frame (no zero, no fade-in)");
    a = on;
    int32_t hl = ob[a * 2 - 2];
    mdj_cue_press(&d);
    per(&d, 10);
    int fade = 1;
    for (int j = 1; j < 16; j++) {
      int32_t g = 32768 - 384 * j * j + 16 * j * j * j;
      if (ob[(a + j - 1) * 2] != (int16_t)((hl * g) >> 15))
        fade = 0;
    }
    CHECK(fade && allzero(a + 15, 10 * PER - 15) && mdj_pos(&d) == 200000 && d.stut_cue,
          "a back cue: the 16-frame fade, then silence back on the called point (%u)", mdj_pos(&d));
  }

  printf("[2] CALL while paused, the stutter sounding: a hard cut, silent on the called point\n");
  {
    fresh(&d, rp, F, RATE, 205000, 1);
    POINTS();
    d.clk.playing = 1;
    per(&d, 20);
    mdj_play_pause(&d);
    per(&d, 60);
    uint32_t a = on;
    int sounding = !is_zero(ob, a - 1);
    int k = mdj_mem_call(&d, -1);
    per(&d, 40);
    CHECK(sounding && k == 3 && allzero(a, 40 * PER),
          "the stutter sounding up to the CALL (its last frame %d,%d), exact zero from the next frame on (no fade)",
          ob[a * 2 - 2], ob[a * 2 - 1]);
    CHECK(mdj_pos(&d) == 200000 && d.cue == 200000 && d.stut_cue && !d.stut,
          "standing on the called point (%u), the cue point there, not paused (no stutter)", mdj_pos(&d));
  }

  printf(
      "[3] CALL standing on a cue point: silent; one point a press, the stored loop among them, nothing past the ends\n");
  {
    fresh(&d, rp, F, RATE, 230000, 1);
    POINTS();
    uint32_t want[6] = {200000, 120000, 80000, 40000, 40000, 40000};
    int ok = 1, lp = 0;
    for (int i = 0; i < 5; i++) {
      int k = mdj_mem_call(&d, -1);
      per(&d, 4);
      if (mdj_pos(&d) != want[i] || d.cue != want[i] || !d.stut_cue || d.clk.playing)
        ok = 0;
      if (i == 1)
        lp = d.loop_active && d.loop_in == 120000 && d.loop_out == 166054;
      if (i == 4 && k != -1)
        ok = 0;
    }
    CHECK(
        ok && lp && allzero(0, on),
        "CALL back five times from 230000: 200000, the loop's in-point 120000 (armed: %d), 80000, 40000, then nothing (still 40000); silent all along",
        lp);
    uint32_t fw[5] = {80000, 120000, 200000, 200000};
    ok = 1;
    for (int i = 0; i < 4; i++) {
      int k = mdj_mem_call(&d, +1);
      per(&d, 4);
      if (mdj_pos(&d) != fw[i] || d.cue != fw[i])
        ok = 0;
      if (i == 3 && k != -1)
        ok = 0;
      if (i == 0 && d.loop_active)
        ok = 0;
    }
    CHECK(ok && allzero(0, on), "CALL forward: 80000 (no loop), 120000, 200000, then nothing; silent all along");
  }

  printf(
      "[4] on a called point: the jog ignored, a SEARCH tap starts the stutter with P unchanged; CUE previews, its release fades back\n");
  {
    fresh(&d, rp, F, RATE, 1, 1);
    POINTS();
    mdj_mem_call(&d, +1);
    per(&d, 4);
    int ign = jogn(&d, 384);
    CHECK(
        mdj_pos(&d) == 40000 && ign && allzero(0, on) && d.stut_cue,
        "CALL forward from a fresh deck: 40000; a jog of 384 counts there ignored (P unchanged, silent; DECISIONS Q249)");
    uint32_t a = on;
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    per(&d, 70);
    int pass = 1;
    for (int p = 0; p < 2; p++)
      if (!same(rp, a + (uint32_t)p * 7644, 40000 - 7644, 7644))
        pass = 0;
    CHECK(mdj_pos(&d) == 40000 && pass,
          "a SEARCH tap: the stutter at once from P less the slice, P unchanged (%u), two whole passes", mdj_pos(&d));
    fresh(&d, rp, F, RATE, 1, 1);
    POINTS();
    mdj_mem_call(&d, +1);
    per(&d, 4);
    a = on;
    mdj_cue_press(&d);
    per(&d, 20);
    int32_t hl = ob[on * 2 - 2], hr = ob[on * 2 - 1];
    uint32_t b = on;
    mdj_cue_release(&d);
    per(&d, 4);
    int fade = 1;
    for (int j = 1; j < 16; j++) {
      int32_t g = 32768 - 384 * j * j + 16 * j * j * j;
      if (ob[(b + j - 1) * 2] != (int16_t)((hl * g) >> 15) || ob[(b + j - 1) * 2 + 1] != (int16_t)((hr * g) >> 15))
        fade = 0;
    }
    CHECK(same(rp, a, 40000, 20 * PER) && fade && allzero(b + 15, 4 * PER - 15) && mdj_pos(&d) == 40000 &&
              d.cue == 40000,
          "CUE held there: the preview from it, bit for bit; its release: the 16-frame fade, silence, back on it (%u)",
          mdj_pos(&d));
  }

  printf(
      "[5] a stored loop: CALL stands on its in-point, armed; PLAY loops at once; a back cue keeps it armed; CUE held previews it looping\n");
  {
    fresh(&d, rp, F, RATE, 230000, 1);
    POINTS();
    mdj_mem_call(&d, -1);
    mdj_mem_call(&d, -1);
    per(&d, 4);
    CHECK(mdj_pos(&d) == 120000 && d.cue == 120000 && d.loop_active && d.loop_in == 120000 && d.loop_out == 166054 &&
              !d.clk.playing && allzero(0, on),
          "CALL to the loop: standing on its in-point (%u, the cue point), silent, the loop [%u, %u) armed",
          mdj_pos(&d), d.loop_in, d.loop_out);
    uint32_t a = on;
    mdj_play_pause(&d);
    per(&d, 560);
    int first = pass_ok(rp, a, 120000, 46054, 44, 0),
        rep = pass_ok(rp, a + 46054, 120000, 46054, 44, 1) && pass_ok(rp, a + 2 * 46054, 120000, 46054, 44, 1);
    CHECK(
        first && rep,
        "PLAY: the loop at once, its first pass a copy from the in-point (no fade-in) to its dip, then whole passes of 46054 frames with the dip at each repeat");
    a = on;
    mdj_cue_press(&d);
    per(&d, 20);
    CHECK(
        mdj_pos(&d) == 120000 && d.loop_active && d.stut_cue && allzero(a + 15, 20 * PER - 15),
        "a back cue during it: the fade, silence, back on the in-point (%u), the loop still armed (%d; before 6h a back cue cancelled it)",
        mdj_pos(&d), d.loop_active);
    a = on;
    mdj_play_pause(&d);
    per(&d, 370);
    CHECK(pass_ok(rp, a, 120000, 46054, 44, 0) && pass_ok(rp, a + 46054, 120000, 46054, 44, 1),
          "PLAY again: the loop again, from the in-point");
    mdj_cue_press(&d);
    per(&d, 8);
    a = on;
    mdj_cue_press(&d);
    per(&d, 200);
    uint32_t b = on;
    mdj_cue_release(&d);
    per(&d, 4);
    CHECK(
        pass_ok(rp, a, 120000, 46054, 44, 0) && head_ok(rp, a + 46054, 120000, b - a - 46054, 44) &&
            mdj_pos(&d) == 120000 && d.loop_active,
        "CUE held on the in-point: the preview loops (its pass and the repeat's dip), its release back on the in-point (%u), the loop armed",
        mdj_pos(&d));
  }

  printf(
      "[6] CALL during loop playback halves and doubles the loop (the manual's LOOP 1/2X and 2X); during a preview or paused it calls\n");
  {
    fresh(&d, rp, F, RATE, 230000, 1);
    POINTS();
    mdj_mem_call(&d, -1);
    mdj_mem_call(&d, -1);
    mdj_play_pause(&d);
    per(&d, 20);
    on_the_beat(&d);
    uint32_t p = mdj_pos(&d);
    int k1 = mdj_mem_call(&d, -1);
    uint32_t o1 = d.loop_out;
    int k2 = mdj_mem_call(&d, +1);
    uint32_t o2 = d.loop_out;
    per(&d, 4);
    CHECK(
        k1 == -2 && k2 == -2 && o1 == 120000 + 23027 && o2 == 120000 + 46054 && d.clk.playing &&
            mdj_pos(&d) == p + 4 * PER,
        "playing the loop (at %u), QUANTIZE and a beat grid: CALL back halves it (out %u), CALL forward doubles it back (out %u); no call, no jump, still playing",
        p, o1, o2);
    mdj_cue_press(&d);
    per(&d, 4);
    mdj_cue_press(&d);
    per(&d, 4);
    int k3 = mdj_mem_call(&d, -1);
    per(&d, 4);
    CHECK(k3 == 1 && mdj_pos(&d) == 80000 && !d.clk.playing && !d.cue_held && !d.loop_active,
          "during a CUE preview of the loop: CALL back calls (80000: the preview ended, standing there)");
    fresh(&d, rp, F, RATE, 230000, 1);
    POINTS();
    mdj_mem_call(&d, -1);
    mdj_mem_call(&d, -1);
    mdj_play_pause(&d);
    per(&d, 20);
    mdj_play_pause(&d);
    per(&d, 10);
    int k4 = mdj_mem_call(&d, -1);
    CHECK(
        k4 == 2 && mdj_pos(&d) == 120000 && !d.clk.playing && !d.stut && d.stut_cue && d.loop_active,
        "paused (the stutter) inside the loop, 5120 frames on: CALL back calls the loop's in-point (%u), standing there, the loop armed",
        mdj_pos(&d));
  }

  printf("[7] VINYL mode with the brake and the start set: CALL cuts hard, PLAY from the called point at once\n");
  {
    fresh(&d, rp, F, RATE, 205000, 0);
    POINTS();
    d.brake_frames = d.start_frames = 2205;
    d.clk.playing = 1;
    per(&d, 20);
    uint32_t a = on;
    mdj_mem_call(&d, -1);
    per(&d, 20);
    CHECK(same(rp, 0, 205000, a) && allzero(a, 20 * PER) && !d.ramp_dir && mdj_pos(&d) == 200000,
          "VINYL, playing: CALL back cuts hard (exact zero from the next frame; no brake ramp), standing on 200000");
    a = on;
    mdj_play_pause(&d);
    per(&d, 20);
    CHECK(same(rp, a, 200000, 20 * PER),
          "PLAY: the track from the called point at once, bit for bit (no start ramp: CALL.md §6)");
    mdj_play_pause(&d);
    per(&d, 20);
    uint32_t q = mdj_pos(&d);
    a = on;
    mdj_play_pause(&d);
    per(&d, 20);
    CHECK(!same(rp, a, q, 2205) && mdj_pos(&d) < q + 20 * PER,
          "the control: PLAY after a plain VINYL pause still starts with the ramp (not a copy from %u)", q);
    /* (6h's check, L2) the stored loop playing, PAUSE's brake under way (the platter still turning, the clock still
     * playing): CALL calls */
    fresh(&d, rp, F, RATE, 230000, 0);
    POINTS();
    d.brake_frames = d.start_frames = 2205;
    mdj_mem_call(&d, -1);
    mdj_mem_call(&d, -1);
    mdj_play_pause(&d);
    per(&d, 20);
    mdj_play_pause(&d);
    per(&d, 2);
    int br = d.ramp_dir < 0 && d.clk.playing;
    uint32_t pb = mdj_pos(&d);
    a = on;
    int kb = mdj_mem_call(&d, -1);
    per(&d, 10);
    CHECK(
        br && kb == 2 && d.loop_out == 166054 && mdj_pos(&d) == 120000 && !d.clk.playing && !d.ramp_dir &&
            d.loop_active && allzero(a, 10 * PER),
        "the loop playing, PAUSE's VINYL brake under way (at %u): CALL back calls the loop's in-point (%u), the brake ended, silent, the loop armed and whole (out %u: no halving)",
        pb, mdj_pos(&d), d.loop_out);
  }

  printf("[8] hot cues unchanged; MASTER TEMPO's stretcher cut hard by a CALL\n");
  {
    fresh(&d, rp, F, RATE, 205000, 1);
    POINTS();
    d.hot[0] = 40000;
    d.clk.playing = 1;
    per(&d, 20);
    uint32_t a = on;
    mdj_hot_press(&d, 0, 0);
    per(&d, 20);
    CHECK(same(rp, a, 40000, 20 * PER) && d.clk.playing,
          "a hot cue while playing: the track from it at once, still playing (as before 6h)");
    fresh(&d, rp, F, RATE, 205000, 1);
    POINTS();
    mdj_master_tempo(&d, 1);
    d.clk.playing = 1;
    per(&d, 40);
    a = on;
    mdj_mem_call(&d, -1);
    per(&d, 20);
    CHECK(
        !is_zero(ob, a - 1) && allzero(a, 20 * PER) && mdj_pos(&d) == 200000,
        "MASTER TEMPO, playing: CALL back, exact zero from the next frame (the stretcher's look-ahead dropped), on 200000");
  }

  printf("[9] the dip at tempo 0: LOOP.md's N1, 46054 frames\n");
  {
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 900);
    int ok = pass_ok(rp, 0, 137108, 46054, 44, 0), np = 0;
    for (uint32_t p = 1; p < 5; p++)
      if (pass_ok(rp, p * 46054, 137108, 46054, 44, 1))
        np++;
    uint32_t z = 46054 - 1;
    int zero1 = is_zero(ob, z) && !is_zero(ob, z - 1) && !is_zero(ob, z + 1) && is_zero(ob, z + 46054);
    CHECK(
        ok && np == 4 && zero1,
        "the first pass a copy from the in-point but its last 44 frames (S(j/44), the last an exact zero); 4 more passes each the same and its first 43 frames by S((i+1)/44), every pass 46054 frames, one zero frame a seam");
    /* LOOP.md's fade table */
    static const double T[44] = {0,       0.00153, 0.00601, 0.01331, 0.02329, 0.03580, 0.05071, 0.06788, 0.08715,
                                 0.10840, 0.13148, 0.15625, 0.18257, 0.21030, 0.23929, 0.26942, 0.30053, 0.33248,
                                 0.36514, 0.39836, 0.43201, 0.46593, 0.50000, 0.53407, 0.56799, 0.60164, 0.63486,
                                 0.66752, 0.69947, 0.73058, 0.76071, 0.78970, 0.81743, 0.84375, 0.86852, 0.89160,
                                 0.91285, 0.93212, 0.94929, 0.96420, 0.97671, 0.98669, 0.99399, 0.99847};
    double worst = 0;
    for (int j = 1; j < 44; j++) {
      double e = fabs(mdj_dip_s((int64_t)j << 32, 44) / 32768.0 - T[j]);
      if (e > worst)
        worst = e;
    }
    CHECK(
        worst < 3e-5 && mdj_dip_s(0, 44) == 0 && mdj_dip_s((int64_t)44 << 32, 44) == 32768,
        "the deck's 43 gains against LOOP.md's fade table (the CDJ's measured gains): within %.1e (Q15's half step and the table's 5 digits)",
        worst);
  }

  printf(
      "[10] which loops dip (LOOP.md §2: none at 3,864 frames and below, halved; the dip from 4,107; its hand-set 3,846 dipped)\n");
  {
    static const uint32_t L[] = {294,  359,  719,  1439, 2713, 2754, 2878, 3067, 3266, 3418, 3550, 3724, 3846, 3848,
                                 3851, 3864, 4095, 4096, 4107, 4336, 4468, 4496, 4500, 4644, 4749, 4997, 5016, 5509};
    /* the CDJ's: 0 none, 1 the dip (LOOP.md §2); -1 not measured (this boundary's probes) */
    static const int8_t C[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, -1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    int miss = 0, n = 0, meas = 0;
    char ms[64] = "";
    for (unsigned i = 0; i < sizeof L / sizeof *L; i++) {
      fresh(&d, rp, F, RATE, 100000, 1);
      d.loop_in = 100000;
      d.loop_out = 100000 + L[i];
      d.loop_active = 1;
      d.clk.playing = 1;
      per(&d, (3 * L[i]) / PER + 2);
      int dipped = is_zero(ob, L[i] - 1) && pass_ok(rp, L[i], 100000, L[i], 44, 1),
          hard = same(rp, 0, 100000, L[i]) && same(rp, L[i], 100000, L[i]), want = L[i] >= 4096;
      if ((dipped != want) || (hard == want))
        n++;
      if (C[i] >= 0) {
        meas++;
        if (want != C[i]) {
          miss++;
          snprintf(ms + strlen(ms), sizeof ms - strlen(ms), " %u", L[i]);
        }
      }
    }
    CHECK(
        n == 0 && miss == 1,
        "%u loop lengths: 4096 frames and longer dip, every shorter one joins hard (bit for bit); of the CDJ's %d measured lengths %d missed:%s (it dipped there; the boundary approximate)",
        (unsigned)(sizeof L / sizeof *L), meas, miss, ms);
  }

  printf(
      "[11] the tempo: the dip on the track's frames through the varispeed (the level track: the output is the gain)\n");
  {
    static const int TQ[2] = {65536 + 5833, 65536 - 5833};
    for (int t = 0; t < 2; t++) {
      fresh(&d, lv, F, RATE, 100000, 1);
      d.clk.pitch_q16 = TQ[t];
      mdj_clock_update_rate(&d.clk);
      d.loop_in = 100000;
      d.loop_out = 146054;
      d.loop_active = 1;
      d.clk.playing = 1;
      per(&d, 1400);
      double s = TQ[t] / 65536.0, worst, period, deep;
      int dips, minw, maxw;
      lv_dips(100000, 46054, 44, (uint32_t)(46054 / s), &worst, &dips, &minw, &maxw, &period, &deep);
      CHECK(
          worst <= 1.5 && dips >= 6 && fabs(minw - 88 / s) <= 1.5 && fabs(maxw - 88 / s) <= 1.5 &&
              fabs(period - 46054 / s) < 1.0,
          "%+.1f %%: every output frame the level times S at its source position (within %.1f), %d dips of %d-%d frames (88 / s = %.1f: 44 / s a side), the deepest frame %.5f (the zero falls between frames), a pass every %.2f output frames (46054 / s = %.2f)",
          (s - 1) * 100, worst, dips, minw, maxw, 88 / s, deep, period, 46054 / s);
    }
  }

  printf("[12] a 48 kHz track (48 frames a side, through the source/output ratio); VINYL mode as CDJ mode\n");
  {
    fresh(&d, lv, F, 48000, 100000, 1);
    d.loop_in = 100000;
    d.loop_out = 150000;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 900);
    double sr = 48000 / 44100.0, worst, period, deep;
    int dips, minw, maxw;
    lv_dips(100000, 50000, 48, (uint32_t)(50000 / sr), &worst, &dips, &minw, &maxw, &period, &deep);
    CHECK(
        worst <= 1.5 && dips >= 4 && fabs(minw - 96 / sr) <= 1.5 && fabs(maxw - 96 / sr) <= 1.5 &&
            fabs(period - 50000 / sr) < 1.0,
        "48 kHz: every output frame the level times S(|x - z|/48) at its source position (within %.1f), %d dips of %d-%d output frames (96 of the track's: %.1f), a pass every %.2f (%.2f)",
        worst, dips, minw, maxw, 96 / sr, period, 50000 / sr);
    static int16_t c1[RATE * 2 * 2];
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 340);
    memcpy(c1, ob, (size_t)on * 4);
    uint32_t n1 = on;
    fresh(&d, rp, F, RATE, 137108, 0);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 340);
    CHECK(n1 == on && !memcmp(c1, ob, (size_t)on * 4),
          "VINYL mode: the same %u frames as CDJ mode, bit for bit (two dips)", on);
  }

  printf("[13] MASTER TEMPO: the dip through the stretcher, smeared (LOOP.md §3)\n");
  {
    static const int TQ[2] = {65536, 65536 + 5833};
    for (int t = 0; t < 2; t++) {
      fresh(&d, lv, F, RATE, 100000, 1);
      d.clk.pitch_q16 = TQ[t];
      mdj_clock_update_rate(&d.clk);
      mdj_master_tempo(&d, 1);
      d.loop_in = 100000;
      d.loop_out = 146054;
      d.loop_active = 1;
      d.clk.playing = 1;
      per(&d, 1200);
      int dips = 0, wid = 0, maxw = 0;
      double mn = 1, hi = 0, lo = 1;
      uint32_t start = RATE / 2;
      for (uint32_t i = start; i < on; i++) {
        double g = ob[i * 2] / (double)LV;
        if (g < 0.95) {
          wid++;
          if (g < mn)
            mn = g;
        } else if (wid) {
          dips++;
          if (wid > maxw)
            maxw = wid;
          if (mn > hi)
            hi = mn;
          if (mn < lo)
            lo = mn;
          mn = 1;
          wid = 0;
        }
      }
      double s = TQ[t] / 65536.0;
      int want = (int)((on - start) * s / 46054);
      CHECK(
          dips >= want - 1 && dips <= want + 1 && (t || hi < 0.1),
          "%+.1f %%: %d dips through the stretcher (a pass every 46054 / s: %d expected), their bottoms %.3f-%.3f, the widest %d frames below 0.95 (the CDJ's: %s)",
          (s - 1) * 100, dips, want, lo, hi, maxw, t ? "0.21-0.23 over 330-385 samples" : "0.006-0.007");
    }
  }

  printf(
      "[14] the first repeat after LOOP OUT, the playhead past the end: the held frame faded over 43, 2 zeros, the loop from in + 33\n");
  {
    fresh(&d, rp, F, RATE, 137000, 1);
    d.clk.playing = 1;
    per(&d, 1);
    mdj_loop_in(&d);
    uint32_t in = d.loop_in;
    per(&d, 180);
    uint32_t a = on, out = mdj_pos(&d);
    mdj_loop_out(&d);
    int32_t hl = ob[a * 2 - 2], hr = ob[a * 2 - 1];
    per(&d, 400);
    int ok = 1;
    for (int k = 0; k < 43; k++) {
      double g = 1 - S((k + 1) / 44.0);
      if (fabs(ob[(a + k) * 2] - hl * g) > 1.5 || fabs(ob[(a + k) * 2 + 1] - hr * g) > 1.5)
        ok = 0;
    }
    int zz = is_zero(ob, a + 43) && is_zero(ob, a + 44) && !is_zero(ob, a + 45);
    int fin = 1;
    for (int i = 0; i < 43; i++)
      if (!scaled(rp, a + 45 + i, in + 33 + i, S((i + 1) / 44.0)))
        fin = 0;
    int on1 = same(rp, a + 45 + 43, in + 33 + 43, out - in - 33 - 43 - 44);
    uint32_t L = out - in, b = a + 45 + (L - 33);
    int rep = pass_ok(rp, b, in, L, 44, 1);
    CHECK(
        d.loop_out == out && ok && zz && fin && on1 && rep,
        "LOOP OUT at the playhead (%u, the loop %u frames): at once the last frame played (%d,%d) held and faded over 43 frames by 1 - S((k+1)/44), 2 zero frames, the loop from in + 33 with the fade-in, its pass's own dip; the next repeat the regular dip",
        out, L, hl, hr);
    /* QUANTIZE: a grid of 120 BPM (22050 frames a beat), LOOP IN on beat 8, LOOP OUT 0.3 beat past beat 10: the end
     * snaps back to beat 10 */
    mdj_beat_t gb[12];
    for (uint32_t i = 0; i < 12; i++)
      gb[i] = (mdj_beat_t){(i + 1) * 22050, 12000, (uint8_t)(i % 4 + 1)};
    mdj_grid_t gq = {gb, 12};
    mdj_deck_free(&d);
    mdj_deck_init(&d, rp, F, RATE, gq);
    d.clk.interp = 1;
    d.vinyl = 0;
    mdj_clock_seek(&d.clk, 8 * 22050 + 100);
    on = 0;
    d.clk.playing = 1;
    mdj_loop_in(&d);
    per(&d, (uint32_t)(2 * 22050 + 6615 - 100) / PER);
    uint32_t q = mdj_pos(&d);
    a = on;
    mdj_loop_out(&d);
    per(&d, 40);
    uint32_t ov = q - 10 * 22050;
    uint32_t f = find(rp, a + 45, 8 * 22050 + ov + 33 + 43);
    CHECK(
        d.loop_in == 8 * 22050 && d.loop_out == 10 * 22050 && f == a + 45 + 43,
        "QUANTIZE, the end snapped back to beat 10, %u frames behind the playhead: the jump lands at in + %u + 33, the place in the beat kept (the fade-in's end at output frame %u: +%u)",
        ov, ov, f, f - a);
  }

  printf(
      "[15] a halving whose end lies behind the playhead or near it: 18 frames on by S(j/44), held and faded over 87, 10 zeros, the loop from in + 69\n");
  {
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 120);
    uint32_t a = on, p = mdj_pos(&d);
    mdj_loop_halve(&d);
    per(&d, 200);
    int32_t hl = ob[(a + 17) * 2], hr = ob[(a + 17) * 2 + 1];
    uint32_t h = a + 18;
    uint32_t b = h + 97 + (23027 - 69);
    int rest = same(rp, h + 97 + 43, 137108 + 69 + 43, 23027 - 69 - 43 - 44) && pass_ok(rp, b, 137108, 23027, 44, 1);
    CHECK(
        d.loop_out == 137108 + 23027 && p - 137108 > 23027 && jump_ok(rp, a, p, 137108 + 69) && rest,
        "halved at in + %u: the track on for 18 frames faded by S(j/44) from j = 43 (the CDJ's pre-fade: 17 to 25 frames in LOOP.md's data; 6h's check, L3), the last of them (%d,%d) held and faded over 87 frames by 1 - S((k+1)/88), 10 zero frames, the loop from in + 69 with the fade-in, then the 23027-frame loop with the regular dip",
        p - 137108, hl, hr);
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 40);
    a = on;
    p = mdj_pos(&d);
    mdj_loop_halve(&d);
    per(&d, 40);
    const uint32_t c0 = on, p0 = mdj_pos(&d);
    mdj_loop_double(&d);
    per(&d, 40);
    CHECK(
        p - 137108 < 23027 && jump_ok(rp, a, p, 137108 + 69) && jump_ok(rp, c0, p0, 137108 + 69),
        "halved at in + %u (the end ahead): the same jump, for QUANTIZE is off; doubled 40 periods later: again (release A65, as on a CDJ)",
        p - 137108);
    fresh(&d, rp, F, RATE, 137108, 1);
    on_the_beat(&d);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 40);
    a = on;
    p = mdj_pos(&d);
    mdj_loop_halve(&d);
    per(&d, 150);
    int ahead =
        same(rp, a, p, 23027 - (p - 137108) - 44) && pass_ok(rp, a + 23027 - (p - 137108), 137108, 23027, 44, 1);
    mdj_loop_double(&d);
    uint32_t c = on, pc = mdj_pos(&d);
    per(&d, 20);
    int dbl = same(rp, c, pc, 20 * PER);
    CHECK(
        ahead && dbl,
        "the same with QUANTIZE and a beat grid (in + %u): no jump, the track on to the new end's dip and the regular repeat; doubled: no jump either",
        p - 137108);
    fresh(&d, rp, F, RATE, 137108, 1);
    d.mem_in[0] = 10000;
    d.mem_out[0] = MDJ_NOCUE;
    d.mem_n = 1;
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 120);
    a = on;
    int k = mdj_mem_call(&d, -1);
    per(&d, 4);
    CHECK(k == -2 && d.loop_out == 137108 + 23027 && jump_ok(rp, a, 137108 + 120 * PER, 137108 + 69) && d.clk.playing,
          "CALL back during loop playback (in + %u): the same halving and its jump, no call", 120 * PER);
    /* (6h's check, L8) the new end less than N frames ahead of the playhead: the jump too (LOOP.md: "behind or near");
     * N ahead: none, the regular fade-out's whole curve to the end, then the repeat */
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 2 * (120 * PER + 43);
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 120);
    a = on;
    p = mdj_pos(&d);
    mdj_loop_halve(&d);
    per(&d, 4);
    CHECK(
        d.loop_out == p + 43 && jump_ok(rp, a, p, 137108 + 69),
        "halved with the new end 43 frames ahead of the playhead (at in + %u): the same jump (the pre-fade, the hold, 10 zeros, in + 69)",
        p - 137108);
    fresh(&d, rp, F, RATE, 137108, 1);
    on_the_beat(&d);
    d.loop_in = 137108;
    d.loop_out = 137108 + 2 * (120 * PER + 44);
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 120);
    a = on;
    p = mdj_pos(&d);
    mdj_loop_halve(&d);
    per(&d, 250);
    CHECK(
        d.loop_out == p + 44 && pass_ok(rp, a, p, 44, 44, 0) && pass_ok(rp, a + 44, 137108, 120 * PER + 44, 44, 1),
        "halved with the new end 44 frames ahead (QUANTIZE, a beat grid): no jump, its last 44 frames by S(j/44) to the exact zero, then the repeat from the in-point with the regular dip");
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 120 * PER + 20;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 120);
    a = on;
    mdj_dip_shrunk(&d, d.loop_out);
    int none = !d.dip_hlen;
    per(&d, 2);
    CHECK(
        none && pass_ok(rp, a, 137108 + 120 * PER, 20, 44, 0),
        "the jump's test with the loop not made shorter (the end 20 frames ahead): nothing, the regular fade-out's last 20 frames");
  }

  printf(
      "[16] no dip: LOOP IN, EXIT, PLAY from the in-point, RELOOP from outside, REV, the stutter, a hot cue in a fade\n");
  {
    fresh(&d, rp, F, RATE, 137000, 1);
    d.clk.playing = 1;
    per(&d, 4);
    mdj_loop_in(&d);
    per(&d, 4);
    CHECK(same(rp, 0, 137000, 8 * PER), "LOOP IN while playing: the track on, bit for bit");
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 100);
    uint32_t p = mdj_pos(&d), a = on;
    mdj_loop_exit(&d);
    per(&d, 120);
    CHECK(same(rp, a, p, 120 * PER),
          "EXIT inside the loop: no fade, no zero, the old end (%u) played through, bit for bit", 137108 + 46054);
    fresh(&d, rp, F, RATE, 137108, 1);
    d.cue = 137108;
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    mdj_play_pause(&d);
    per(&d, 20);
    mdj_cue_press(&d);
    per(&d, 4);
    a = on;
    mdj_play_pause(&d);
    per(&d, 20);
    CHECK(d.loop_active && same(rp, a, 137108, 20 * PER),
          "PLAY from the in-point (after a back cue to it): bit for bit from its first frame, no fade-in");
    fresh(&d, rp, F, RATE, 200000, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.clk.playing = 1;
    per(&d, 4);
    a = on;
    mdj_reloop(&d);
    per(&d, 4);
    CHECK(same(rp, 0, 200000, a) && same(rp, a, 137108, 4 * PER),
          "RELOOP from outside the loop: a hard jump, the frame before at full level, the in-point's next (no zero)");
    fresh(&d, rp, F, RATE, 137108 + 500, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.reverse = d.rev_asked = 1;
    d.clk.playing = 1;
    per(&d, 4);
    int rev = 1;
    for (uint32_t i = 0; i < 4 * PER; i++) {
      uint32_t f = 137108 + 500 - i;
      while (f < 137108)
        f += 46054;
      if (i >= 501)
        f = 137108 + 46054 - (i - 500);
      if (memcmp(ob + i * 2, rp + (size_t)f * 2, 4))
        rev = 0;
    }
    CHECK(
        rev,
        "REV in the loop: the frames backwards across the wrap bit for bit, in-point then out - 1 (the hard join kept: not measured on the CDJ)");
    fresh(&d, rp, F, RATE, 137108, 1);
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 100);
    uint32_t P = mdj_pos(&d);
    mdj_play_pause(&d);
    a = on;
    per(&d, 200);
    uint32_t z = zrun(a);
    int k = 0;
    for (uint32_t q = a + z; q + 7644 <= on; q += 7644)
      if (same(rp, q, P - 7644, 7644))
        k++;
    CHECK(
        z == 908 && k >= 5,
        "paused inside the loop (CDJ mode): 908 zeros, then %d whole passes of [P - 7644, P) bit for bit (the stutter's hard seams, Q241)",
        k);
    fresh(&d, rp, F, RATE, 137108, 1);
    d.hot[0] = 40000;
    d.loop_in = 137108;
    d.loop_out = 137108 + 46054;
    d.loop_active = 1;
    d.clk.playing = 1;
    per(&d, 180);
    a = on;
    int fi = d.dip_in;
    mdj_hot_press(&d, 0, 0);
    per(&d, 4);
    CHECK(fi && same(rp, a, 40000, 4 * PER),
          "a hot cue during a repeat's fade-in: the track from it bit for bit at once");
  }

  printf(
      "[17] SLIP's return from a loop: held and faded over 43, 2 zeros, the track where it would have been with the fade-in\n");
  {
    fresh(&d, rp, F, RATE, 137108, 1);
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    d.loop_in = 137108;
    d.loop_out = 137108 + 10000;
    d.loop_active = 1;
    d.slipping = 1;
    per(&d, 200);
    uint32_t a = on;
    int64_t sh = d.slip_pos;
    int32_t hl = ob[a * 2 - 2], hr = ob[a * 2 - 1];
    mdj_loop_exit(&d);
    per(&d, 10);
    int ok = 1;
    for (int k = 0; k < 43; k++) {
      double g = 1 - S((k + 1) / 44.0);
      if (fabs(ob[(a + k) * 2] - hl * g) > 1.5 || fabs(ob[(a + k) * 2 + 1] - hr * g) > 1.5)
        ok = 0;
    }
    uint32_t land = (uint32_t)(sh >> 32) + 45;
    int fin = 1;
    for (int i = 0; i < 43; i++)
      if (!scaled(rp, a + 45 + i, land + i, S((i + 1) / 44.0)))
        fin = 0;
    CHECK(
        sh == ((int64_t)(137108 + 200 * PER) << 32) && ok && is_zero(ob, a + 43) && is_zero(ob, a + 44) && fin &&
            same(rp, a + 88, land + 43, 10 * PER - 88) && !d.slipping,
        "EXIT of a slip loop (10000 frames, 5 repeats): the last frame (%d,%d) held and faded over 43 frames, 2 zero frames, then the track from the shadow (%u) + 45, where it would have been, faded in over 43 frames, bit for bit after",
        hl, hr, (uint32_t)(sh >> 32));
  }

  printf(
      "[18] a relocation ends the dip's state at once (6h's check, L5): a hot cue in a halving's pre-fade, its hold, its zeros, the fade-in after it; a hot loop before the first repeat's jump\n");
  {
    /* output frames into the jump */
    static const uint32_t at[4] = {5, 40, 110, 120};
    static const char *const nm[4] = {"pre-fade", "hold", "zeros", "fade-in from in + 69"};
    for (int c = 0; c < 4; c++) {
      fresh(&d, rp, F, RATE, 137108, 1);
      d.hot[0] = 40000;
      d.loop_in = 137108;
      d.loop_out = 137108 + 46054;
      d.loop_active = 1;
      d.clk.playing = 1;
      per(&d, 120);
      uint32_t a = on;
      mdj_loop_halve(&d);
      on += mdj_deck_render(&d, ob + on * 2, at[c]);
      int in_it = c == 0   ? d.dip_pre > 0
                  : c == 1 ? d.dip_hold > 0
                  : c == 2 ? d.dip_zero > 0 && !d.dip_hold
                           : d.dip_in && !d.dip_hlen;
      mdj_hot_press(&d, 0, 0);
      uint32_t b = on;
      per(&d, 390);
      CHECK(
          in_it && on - b > 97300 && same(rp, b, 40000, 97300) && !d.loop_active,
          "a hot cue %u frames into the jump (its %s): the track from 40000 bit for bit at once and on through the old landing (137177-137219: no stale fade-in), %u frames",
          at[c], nm[c], 97300);
    }
    fresh(&d, rp, F, RATE, 137000, 1);
    d.clk.playing = 1;
    per(&d, 1);
    mdj_loop_in(&d);
    uint32_t in = d.loop_in;
    per(&d, 180);
    mdj_loop_out(&d);
    uint32_t L = d.loop_out - in;
    int armed = d.dip_first;
    d.hot[1] = in;
    d.hot_out[1] = d.loop_out;
    mdj_hot_press(&d, 1, 0);
    uint32_t a = on;
    per(&d, 400);
    CHECK(
        armed && pass_ok(rp, a, in, L, 44, 0) && pass_ok(rp, a + L, in, L, 44, 1),
        "LOOP OUT at the playhead (the first repeat's jump armed), then at once a hot loop on the same loop: its first pass from the in-point, then the regular repeat (no jump)");
  }

  printf(
      "[19] with QUANTIZE and a beat grid a loop halved behind the playhead plays its beat out, or a loop of a beat or less itself, and repeats from its start (DECISIONS Q309); the new end 43 frames ahead: the jump in phase (Q257); QUANTIZE off or no grid: in + 69\n");
  {
    static mdj_beat_t gq[40];
    for (int i = 0; i < 40; i++) {
      gq[i].frame = (uint32_t)i * BLQ;
      gq[i].bpm100 = 12800;
      gq[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_grid_t g128 = {gq, 40};
    static const char *const how[3] = {"LOOP 1/2X", "a smaller BEAT LOOP size", "CALL back during loop playback"};
    int64_t P;

    /* the loop's beats, and where the pass ends that runs */
    static const struct {
      double at;
      uint32_t beats, runs_to;
    } halved[3] = {{3.25, 4, 4}, {2.25, 4, 3}, {0.75, 1, 1}};

    for (int c = 0; c < 9; c++) {
      const uint32_t beats = halved[c / 3].beats,
                     a = qloop(&d, rp, F, g128, 1, 0, (uint32_t)(halved[c / 3].at * BLQ), 0, &P), in = d.loop_in,
                     p = (uint32_t)(P >> 32), end = in + halved[c / 3].runs_to * BLQ;
      int k = 0;
      /* one beat of the four */
      if (beats == 1) {
        d.loop_out = in + BLQ;
        d.autoloop_i = 2;
      }
      if (c % 3 == 0)
        mdj_loop_halve(&d);
      else if (c % 3 == 1)
        mdj_beat_loop_size(&d, -1);
      else
        k = mdj_mem_call(&d, -1);
      const uint32_t len = d.loop_out - in, left = end - p;
      per(&d, 600);
      int out = same(rp, a, p, left - 44);
      for (uint32_t i = 0; i < 44; i++)
        if (!scaled(rp, a + left - 44 + i, end - 44 + i, S((43 - i) / 44.0)))
          out = 0;
      CHECK(
          in == 8 * BLQ && len == beats * BLQ / 2 && p - in > len && (c % 3 < 2 || k == -2) && out &&
              pass_ok(rp, a + left, in, len, 44, 1) && pass_ok(rp, a + left + len, in, len, 44, 1),
          "%u beat%s to half of that by %s at the loop's beat %.3f (QUANTIZE, the 128 BPM grid): the track on to beat %u bit for bit but for the edge, then the loop from its first frame, two whole turns with the regular repeat (until release A65 at once, in phase)",
          beats, beats == 1 ? "" : "s", how[c % 3], (double)(p - in) / BLQ, (end - in) / BLQ);
    }
    {
      int64_t P2;
      uint32_t a = qloop(&d, rp, F, g128, 1, 0, 2 * BLQ - 43, 1, &P2), in = d.loop_in, p = (uint32_t)(P2 >> 32);
      mdj_loop_halve(&d);
      per(&d, 4);
      CHECK(
          d.loop_out == p + 43 && jump_ok(rp, a, p, in + 72),
          "the new end 43 frames ahead of the playhead (QUANTIZE, the grid): the same jump, the loop from in + 72 (the track 115 frames on, wrapped)");
    }
    {
      int64_t P3;
      uint32_t a = qloop(&d, rp, F, g128, 1, 6, 2 * BLQ - 48, 1, &P3);
      const int64_t r = d.clk.rate_q32, A = (int64_t)d.loop_in << 32;
      mdj_loop_halve(&d);
      const int64_t Lf = ((int64_t)d.loop_out << 32) - A;
      on += mdj_deck_render(&d, ob + on * 2, 115);
      const int64_t at = d.clk.pos, want = A + (P3 + 115 * r - A) % Lf;
      /* (A61, 6h's fresh look's L-A: the fade-in's first frame rendered before it is read) */
      on += mdj_deck_render(&d, ob + on * 2, 1);
      CHECK(
          P3 - A < Lf && Lf - (P3 - A) < ((int64_t)44 << 32) && at == want && on == a + 116 && allzero(a + 105, 10) &&
              !is_zero(ob, a + 115),
          "+6 %% (QUANTIZE, the grid), the new end %.1f frames ahead: the clock where the fade-in begins exactly where a seamless timeline has the track, wrapped into the loop (in + %.3f frames), after the 10 zeros",
          (double)(Lf - (P3 - A)) / 4294967296.0, (double)(at - A) / 4294967296.0);
    }
    {
      int64_t P4;
      uint32_t a = qloop(&d, rp, F, g128, 0, 0, 3 * BLQ + BLQ / 4, 0, &P4), in = d.loop_in, p = (uint32_t)(P4 >> 32);
      mdj_loop_halve(&d);
      per(&d, 4);
      CHECK(in != 8 * BLQ && jump_ok(rp, a, p, in + 69),
            "QUANTIZE off, the grid there (the in-point not snapped): the CDJ's measured jump, the loop from in + 69");
    }
    {
      int64_t P5;
      uint32_t a = qloop(&d, rp, F, g0, 1, 0, 3 * BLQ + BLQ / 4, 0, &P5), in = d.loop_in, p = (uint32_t)(P5 >> 32);
      mdj_loop_halve(&d);
      per(&d, 4);
      CHECK(in != 8 * BLQ && jump_ok(rp, a, p, in + 69),
            "QUANTIZE on, no beat grid: the CDJ's measured jump, the loop from in + 69");
    }
  }

  printf(
      "[20] a halving pressed while the old loop's own end dip runs: the pre-fade multiplied into that fade, zero from the old loop's last frame on (release A61; 6h's fresh look, L-B; LOOP.md: the jump's fade \"multiplied into a fade already running\")\n");
  {
    /* LOOP.md's N1 loop; z its last frame, the old dip's exact zero */
    const uint32_t in = 137108, OL = 46054, z = 137108 + 46054 - 1;
    uint32_t a = at_loop(&d, rp, F, g0, 0, 0, in, OL, OL - 10), p = mdj_pos(&d);
    int before = scaled(rp, a - 1, p - 1, S(10 / 44.0));
    mdj_loop_halve(&d);
    per(&d, 4);
    CHECK(
        p == z - 9 && before && d.loop_out == in + OL / 2 && jump_oz(rp, a, p, in + 69, z, 43) && allzero(a + 9, 106),
        "halved 10 frames before the old end (the frame before the key at S(10/44), the old dip): the pre-fade's 18 frames by S(j/44) times S((%u - f)/44), zero from the old loop's last frame on, the hold of that zero and 10 zeros (106 frames of silence), then the loop from in + 69 faded in",
        z);
    a = at_loop(&d, rp, F, g0, 0, 0, in, OL, OL - 30);
    p = mdj_pos(&d);
    mdj_loop_halve(&d);
    per(&d, 4);
    CHECK(
        p == z - 29 && jump_oz(rp, a, p, in + 69, z, 43),
        "halved 30 frames before the old end: the pre-fade's 18 frames by S(j/44) times S((%u - f)/44) (all inside the old dip), the last of them held and faded over 87, 10 zeros, the loop from in + 69 faded in",
        z);
    static const uint32_t bb[5] = {1, 10, 30, 43, 50};
    int mono = 1, sil = 1;
    char ms[96] = "";
    for (int t = 0; t < 2; t++)
      for (int c = 0; c < 5; c++) {
        if (t && c != 1 && c != 2)
          continue;
        uint32_t a2 = at_loop(&d, lv, F, g0, 0, t ? 6 : 0, in, OL, OL - bb[c]);
        mdj_loop_halve(&d);
        per(&d, 2);
        int ok = a2 + 115 <= on;
        /* (+6 %: within the 16-tap sinc's ripple on the level track, 3 steps) */
        for (uint32_t i = a2 - 20; ok && i < a2 + 115; i++)
          if (ob[i * 2] > ob[(i - 1) * 2] + (t ? 4 : 0))
            ok = 0;
        if (!allzero(a2 + 105, 10))
          sil = 0;
        if (!ok) {
          mono = 0;
          snprintf(ms + strlen(ms), sizeof ms - strlen(ms), " %s%u", t ? "+6%:" : "", bb[c]);
        }
      }
    CHECK(
        mono && sil,
        "the level track halved 1, 10, 30, 43 and 50 frames before the old end at tempo 0, 10 and 30 at +6 %%: the output never rises from 20 frames before the key to the fade-in (at +6 %% by more than the sinc's ripple, 4 steps; before A61 it stepped back up to 0.998 at the key: the fresh look's probe5, 0.131 | 0.998), then 10 zeros%s%s",
        mono ? "" : "; it rose at", ms);
  }

  printf(
      "[21] a loop made many times shorter: with QUANTIZE and a beat grid the pass to its old end, then whole ones (release A65; the jump in phase until then); QUANTIZE off: in + 69\n");
  {
    static mdj_beat_t gr[80];
    const uint32_t B174 = RATE * 6000 / 17400, in = 140000, Q = B174 / 4;
    for (int i = 0; i < 80; i++) {
      gr[i].frame = (uint32_t)i * B174;
      gr[i].bpm100 = 17400;
      gr[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_grid_t g2 = {gr, 80};
    uint32_t a = at_loop(&d, rp, F, g2, 1, 0, in, 45000, 44000), p = mdj_pos(&d);
    d.autoloop_i = 1;
    mdj_beat_loop_size(&d, -1);
    per(&d, 88);
    int lp = same(rp, a, p, 1000);
    for (uint32_t q = a + 1000; q < a + 1000 + 5 * Q; q += Q)
      if (!same(rp, q, in, Q))
        lp = 0;
    CHECK(
        p == in + 44000 && Q == 3801 && d.loop_out == in + Q && lp && d.loop_active && !d.dip_in,
        "a loop of 45,000 frames set to 1/4 beat (3,801 at 174 BPM), the playhead at in + 44,000, in its last beat (QUANTIZE, the grid): the 1,000 frames to its old end, then whole passes bit for bit, hard joins (it is too short to dip), the loop on");
    a = at_loop(&d, rp, F, g2, 0, 0, in, 45000, 44000);
    p = mdj_pos(&d);
    d.autoloop_i = 1;
    mdj_beat_loop_size(&d, -1);
    per(&d, 4);
    CHECK(p == in + 44000 && jump_ok(rp, a, p, in + 69) && d.loop_active,
          "the same with QUANTIZE off: the CDJ's in + 69");
    static mdj_beat_t bad[80];
    memcpy(bad, gr, sizeof bad);
    /* (beats without a length: nothing there can be played out) */
    for (int i = 11; i < 14; i++)
      bad[i].bpm100 = 0;
    a = at_loop(&d, rp, F, (mdj_grid_t){bad, 80}, 1, 0, in, 45000, 44000);
    p = mdj_pos(&d);
    d.autoloop_i = 1;
    mdj_beat_loop_size(&d, -1);
    per(&d, 4);
    CHECK(
        p == in + 44000 && d.loop_out == in + Q && jump_ok(rp, a, p, in + (44000 + 115) % Q) && d.loop_active,
        "the same with QUANTIZE, and a fault in the beat grid just there: the jump in phase, brought into the loop by eleven of its lengths at once (in + %u)",
        (44000 + 115) % Q);
  }

  printf(
      "[22] a loop too short to dip, halved: to its old end, then hard joins (release A65); a fade-in still running there ends at the wrap (release A61: before, it faded every later pass)\n");
  {
    static mdj_beat_t gs[40];
    for (int i = 0; i < 40; i++) {
      gs[i].frame = (uint32_t)i * BLQ;
      gs[i].bpm100 = 12800;
      gs[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_grid_t g3 = {gs, 40};
    const uint32_t in = 140000;

    static const struct {
      uint32_t len, at;
    } shorts[2] = {{6000, 5850}, {600, 450}};

    for (int c = 0; c < 2; c++) {
      const uint32_t half = shorts[c].len / 2, a = at_loop(&d, rp, F, g3, 1, 0, in, shorts[c].len, shorts[c].at),
                     p = mdj_pos(&d);
      mdj_loop_halve(&d);
      per(&d, 60);
      int np = 0;
      for (uint32_t q = a + 150; q + half <= on; q += half)
        if (same(rp, q, in, half))
          np++;
      const int all = np == (int)((on - a - 150) / half);
      d.clk.pos = (int64_t)(in + half - 35) << 32; /* a fade-in whose first 35 frames fit in front of the loop's end */
      d.dip_in = 1;
      d.dip_land = d.clk.pos;
      const uint32_t b = on;
      per(&d, 20);
      int joins = 1;
      for (uint32_t i = 0; i < 35; i++)
        if (!scaled(rp, b + i, in + half - 35 + i, S((i + 1) / 44.0)))
          joins = 0;
      for (uint32_t q = b + 35; q + half <= on; q += half)
        if (!same(rp, q, in, half))
          joins = 0;
      CHECK(
          p == in + shorts[c].at && d.loop_out == in + half && same(rp, a, p, 150) && all && joins && !d.dip_in,
          "a %u-frame loop halved to %u at in + %u (QUANTIZE, the grid): the 150 frames to its old end, then %d whole passes of %u frames bit for bit; a fade-in set 35 frames before its end: those 35, then whole passes again (none faded)",
          shorts[c].len, half, shorts[c].at, np, half);
    }
  }

  printf(
      "[23] PAUSE right after a halving (CDJ mode): the jump not finished is dropped; PLAY: 12 zeros, then the track from P, taken into the loop; also with MASTER TEMPO (A61's review, L1)\n");
  {
    fresh(&d, rp, F, RATE, 100000, 1);
    d.clk.playing = 1;
    per(&d, 4);
    uint32_t p = mdj_pos(&d);
    d.loop_in = p - 3000;
    d.loop_out = d.loop_in + 4000;
    d.loop_active = 1;
    mdj_loop_halve(&d);
    int armed = d.dip_pre && d.dip_hlen;
    mdj_play_pause(&d);
    per(&d, 172);
    int dropped = !d.dip_pre && !d.dip_hlen && !d.dip_hold && !d.dip_zero;
    uint32_t P = mdj_pos(&d), in = d.loop_in;
    mdj_play_pause(&d);
    uint32_t b = on;
    per(&d, 8);
    CHECK(
        armed && dropped && P == in + 3000 && zrun(b) == 12 && same(rp, b + 12, in + 1000, 1000) &&
            same(rp, b + 1012, in, 900),
        "halved with the new end 1,000 frames behind the playhead (the jump armed), PAUSE at once, 1 s of the stutter: the jump dropped; PLAY: 12 zeros, then the track from P (in + 3000) taken into the 2,000-frame loop, in + 1000, bit for bit, and the next pass (before: the stale jump's pre-fade from P, its hold, 10 zeros, in + 69)");
    int ok = 1, narmed = 0, lo = LV;
    for (int t = 0; t < 6; t++) {
      fresh(&d, lv, F, RATE, 100000, 1);
      mdj_master_tempo(&d, 1);
      d.clk.playing = 1;
      per(&d, 40 + 3 * (uint32_t)t);
      uint32_t p2 = mdj_pos(&d);
      d.loop_in = p2 - 3000;
      d.loop_out = d.loop_in + 4000;
      d.loop_active = 1;
      mdj_loop_halve(&d);
      per(&d, 1);
      if (d.dip_pre || d.dip_hlen)
        narmed++;
      mdj_play_pause(&d);
      per(&d, 172);
      if (d.dip_pre || d.dip_hlen || d.dip_hold || d.dip_zero)
        ok = 0;
      mdj_play_pause(&d);
      uint32_t b2 = on;
      per(&d, 40);
      int first = -1;
      for (uint32_t i = b2; i < on; i++) {
        int v = ob[i * 2];
        if (first < 0 && v > 15000)
          first = (int)(i - b2);
        if (first >= 0 && v < lo)
          lo = v;
      }
      if (first < 12)
        ok = 0;
    }
    CHECK(
        ok && narmed >= 4 && lo >= LV / 2,
        "MASTER TEMPO, six playheads (%d with the jump still to be rendered a period after the key, the stretcher drawing ahead), PAUSE then: the jump dropped; after PLAY, from the first frame at the level on, nothing under half of it (the lowest %d; before: a dip about 56 frames after PLAY, the review's probe4)",
        narmed, lo);
    static mdj_beat_t gt[40];
    for (int i = 0; i < 40; i++) {
      gt[i].frame = (uint32_t)i * BLQ;
      gt[i].bpm100 = 12800;
      gt[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_grid_t g4 = {gt, 40};
    const uint32_t i4 = 140000;
    /* (set by hand, 10 frames into it: since release A65 a jump lands at the loop's start, and a tap back from there
     * leaves it) */
    at_loop(&d, rp, F, g4, 1, 0, i4, 4000, 3125);
    d.dip_in = 1;
    d.dip_land = (int64_t)(i4 + 3115) << 32;
    const uint32_t land = i4 + 3115;
    mdj_play_pause(&d);
    per(&d, 40);
    mdj_search(&d, -1);
    mdj_search(&d, 0);
    const uint32_t P4 = mdj_pos(&d);
    const int gone = !d.dip_in;
    mdj_play_pause(&d);
    b = on;
    per(&d, 4);
    CHECK(
        gone && P4 == land - 284 && zrun(b) == 12 && same(rp, b + 12, P4, 600),
        "a jump's fade-in still to end (from in + 3115, PAUSE 10 frames into it), one SEARCH tap back (P in + %u): the fade-in dropped; PLAY: 12 zeros, the track from P bit for bit through the old landing (before: it faded to near zero there)",
        P4 - i4);
  }

  printf(
      "[24] VINYL with its start ramp: PAUSE during the start turns it into the brake and pauses the CDJ's way, so CDJ mode from there stutters and CUE sets the cue and stands (A61's review, L2)\n");
  {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    mdj_play_pause(&d);
    per(&d, 20);
    int starting = d.ramp_dir > 0 && d.clk.playing && !d.stut;
    mdj_play_pause(&d);
    int braking = d.ramp_dir < 0 && d.stut && !d.stut_cue;
    per(&d, 600);
    int stopped = !d.clk.playing && !d.ramp_dir && d.stut && !d.stut_cue;
    mdj_vinyl_set(&d, 0);
    uint32_t a = on;
    per(&d, 100);
    uint32_t z = zrun(a);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        starting && braking && stopped && z == 1300 && nz >= 24000,
        "PLAY with a 1 s start, PAUSE 20 periods into it: the start turned into the brake, paused the CDJ's way, braked to a stop (stut %d, stut_cue %d); VINYL off while paused: %u zeros (1300), then the stutter, %d frames of sound in 100 periods (before: none, the deck left in neither stopped state)",
        d.stut, d.stut_cue, z, nz);
    uint32_t P = mdj_pos(&d);
    mdj_cue_press(&d);
    per(&d, 4);
    int held = d.cue_held || d.clk.playing;
    mdj_cue_release(&d);
    uint32_t c = on;
    per(&d, 8);
    CHECK(
        !held && d.cue == P && d.stut_cue && !d.clk.playing && allzero(c, 8 * PER),
        "then CUE in that pause sets the cue at P (%u) and stands there silent, pressed or let go (DECISIONS Q248; before: it previewed while held)",
        P);
  }

  printf(
      "[25] LOOP OUT on a paused deck with its end at P (the first repeat LOOP OUT's jump), then P moved back into the loop: the first repeat the regular one; P moved on past the end: the jump (A61's review, N1)\n");
  {
    fresh(&d, rp, F, RATE, 100000, 1);
    d.clk.playing = 1;
    per(&d, 1);
    mdj_loop_in(&d);
    uint32_t in = d.loop_in;
    per(&d, 40);
    mdj_play_pause(&d);
    per(&d, 4);
    mdj_loop_out(&d);
    uint32_t out = d.loop_out, L = out - in;
    int first = d.dip_first;
    for (int i = 0; i < 10; i++) {
      mdj_search(&d, -1);
      mdj_search(&d, 0);
    }
    uint32_t P = mdj_pos(&d);
    int cleared = !d.dip_first;
    per(&d, 4);
    mdj_play_pause(&d);
    uint32_t b = on;
    per(&d, (out - P + L) / PER + 4);
    CHECK(
        first && cleared && P < out && zrun(b) == 12 && same(rp, b + 12, P, out - P - 44) &&
            pass_ok(rp, b + 12 + (out - P), in, L, 44, 1),
        "the loop [in, in + %u) closed in pause at P (LOOP OUT's jump armed: %d), 10 SEARCH taps back to in + %u: the jump no longer armed; PLAY: 12 zeros, the track from P to the end's dip, then the regular repeat (the dip, the pass from the in-point faded in; before: 45 frames of silence, in + 33)",
        L, first, P - in);
    fresh(&d, rp, F, RATE, 100000, 1);
    d.clk.playing = 1;
    per(&d, 1);
    mdj_loop_in(&d);
    in = d.loop_in;
    per(&d, 40);
    mdj_play_pause(&d);
    per(&d, 4);
    mdj_loop_out(&d);
    out = d.loop_out;
    for (int i = 0; i < 2; i++) {
      mdj_search(&d, 1);
      mdj_search(&d, 0);
    }
    P = mdj_pos(&d);
    int kept = d.dip_first;
    per(&d, 4);
    mdj_play_pause(&d);
    b = on;
    per(&d, 4);
    int fin = 1;
    for (int i = 0; i < 43; i++)
      if (!scaled(rp, b + 57 + i, in + (P - out) + 33 + i, S((i + 1) / 44.0)))
        fin = 0;
    CHECK(
        kept && P > out && zrun(b) == 57 && fin,
        "the same with 2 SEARCH taps on, P past the end (out + %u): the jump still armed; PLAY: 12 zeros, LOOP OUT's 43 + 2 frames of silence (the held frame a zero), the loop from in + %u + 33 faded in, as without the taps",
        P - out, P - out);
  }

  printf(
      "[26] a back cue during VINYL's start or its brake ends the ramp with the deck: the next PLAY starts at once (A61's fresh check, M1; A60 too)\n");
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.cue = 50000;
    if (c == 0) {
      mdj_play_pause(&d);
      per(&d, 20);
    } else {
      d.clk.playing = 1;
      per(&d, 4);
      mdj_play_pause(&d);
      per(&d, 20);
    }
    /* (at_once: ended at the back cue itself, before a render: since A61's third check the render's rule would end it
     * too) */
    int ramp = d.ramp_dir != 0 && d.clk.playing;
    mdj_cue_press(&d);
    mdj_cue_release(&d);
    int at_once = !d.clk.playing && !d.ramp_dir;
    per(&d, 4);
    int stood = at_once && !d.clk.playing && !d.ramp_dir && mdj_pos(&d) == 50000 && allzero(on - PER, PER);
    mdj_play_pause(&d);
    int started = d.clk.playing && d.ramp_dir > 0;
    uint32_t a = on;
    per(&d, 20);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        ramp && stood && started && nz == 20 * PER && mdj_pos(&d) > 50000,
        "%s, a back cue 20 periods into it: standing on the cue (50000), silent, the ramp ended; PLAY: VINYL's start at once, %d frames of sound in 20 periods, the deck at %u (before: the stale ramp turned round, the deck stopped, no sound, PLAY dead for about 3.5 s)",
        c ? "a 1 s brake" : "a 1 s start", nz, mdj_pos(&d));
  }

  printf(
      "[27] a stopped deck keeps no VINYL start or brake: the track's end ends it in its render (then PLAY starts the deck, also after a search back; PLAY at the end leaves none: LOAD LOCK free); and the stick that is gone ends it at once (A61's checks: L-a, L-b; the third, L-1, L-3)\n");
  {
    fresh(&d, rp, F, RATE, F - RATE / 4, 0);
    d.start_frames = d.brake_frames = 88200;
    mdj_play_pause(&d);
    per(&d, 200);
    int gone = !d.clk.playing && d.clk.ended && !d.ramp_dir && d.ramp_q16 == 65536;
    /* (the main loop clears the end's flag, app_walk.h: as there) */
    d.clk.ended = 0;
    mdj_play_pause(&d);
    CHECK(
        gone && d.clk.playing && d.ramp_dir > 0 && d.ramp_q16 == 0 && !d.stut && !d.stut_cue,
        "PLAY 0.25 s before the end with a 2 s start, the end reached during it: the start ended with the deck in that render (A61's third check, L-3); PLAY there starts the deck (playing %d, VINYL's start from 0: ramp %d), no pause set (stut %d)",
        d.clk.playing, d.ramp_q16, d.stut);
    fresh(&d, rp, F, RATE, F - RATE / 4, 0);
    d.start_frames = d.brake_frames = 44100;
    d.clk.playing = 1;
    per(&d, 2);
    mdj_play_pause(&d);
    per(&d, 200);
    gone = !d.clk.playing && d.clk.ended && !d.ramp_dir;
    d.clk.ended = 0;
    mdj_play_pause(&d);
    int st1 = d.clk.playing && d.ramp_dir > 0;
    per(&d, 2);
    fresh(&d, rp, F, RATE, F - RATE / 4, 0);
    d.start_frames = d.brake_frames = 44100;
    d.clk.playing = 1;
    per(&d, 2);
    mdj_play_pause(&d);
    per(&d, 200);
    mdj_deck_search(&d, 10 * RATE);
    d.clk.ended = 0;
    per(&d, 2);
    mdj_play_pause(&d);
    uint32_t a = on, p0 = mdj_pos(&d);
    per(&d, 20);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        gone && st1 && p0 == 10 * RATE && d.clk.playing && nz == 20 * PER,
        "PAUSE 0.25 s before the end with a 1 s brake, the end reached in the brake: the brake ended with the deck; PLAY at the end starts it; after a search back to 10 s PLAY plays there, %d frames of sound in 20 periods (the third check's P1; before: a stale brake there)",
        nz);
    fresh(&d, rp, F, RATE, F - RATE / 4, 0);
    d.start_frames = d.brake_frames = 88200;
    mdj_play_pause(&d);
    per(&d, 200);
    per(&d, 17);
    mdj_deck_search(&d, 10 * RATE);
    d.clk.ended = 0;
    per(&d, 2);
    mdj_play_pause(&d);
    a = on;
    p0 = mdj_pos(&d);
    per(&d, 20);
    nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        p0 == 10 * RATE && d.clk.playing && mdj_pos(&d) > p0 && nz == 20 * PER,
        "the end during a 2 s start, then a search back to 10 s 100 ms after it: PLAY starts there, %d frames of sound in 20 periods, the deck at 10 s + %u",
        nz, mdj_pos(&d) - p0);
    fresh(&d, rp, F, RATE, F - 1, 0);
    d.start_frames = d.brake_frames = 44100;
    mdj_play_pause(&d);
    per(&d, 1);
    int still = !d.clk.playing && !d.ramp_dir;
    d.clk.ended = 0;
    per(&d, 4);
    CHECK(
        still && mdj_deck_still(&d),
        "PLAY at the track's end with a 1 s start: the end at once, and the start ends with the deck in that render: not playing, no ramp, the deck still (LOAD LOCK free; the third check's endplay: a start stayed 4 s on the stopped deck)");
    for (int c = 0; c < 2; c++) {
      fresh(&d, rp, F, RATE, 100000, 0);
      d.start_frames = d.brake_frames = 44100;
      if (c) {
        d.clk.playing = 1;
        per(&d, 4);
      }
      mdj_play_pause(&d);
      per(&d, 20);
      int ramp = c ? d.ramp_dir < 0 : d.ramp_dir > 0;
      mdj_deck_stop(&d, MDJ_STANDS_HERE);
      const int none = !d.clk.playing && !d.ramp_dir;
      mdj_play_pause(&d);
      int started = d.clk.playing && d.ramp_dir > 0 && d.ramp_q16 == 0;
      a = on;
      per(&d, 20);
      nz = 0;
      for (uint32_t i = a; i < on; i++)
        if (!is_zero(ob, i))
          nz++;
      CHECK(
          ramp && none && started && nz == 20 * PER,
          "the stick gone during VINYL's %s: no ramp is left on the deck; PLAY before the next render starts it, VINYL's start from 0, %d frames of sound in 20 periods",
          c ? "brake" : "start", nz);
    }
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.clk.playing = 1;
    per(&d, 4);
    mdj_play_pause(&d);
    per(&d, 20);
    int br = d.ramp_dir < 0;
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    per(&d, 4);
    int gone2 = !d.ramp_dir && !d.clk.playing;
    mdj_play_pause(&d);
    int started = d.clk.playing && d.ramp_dir > 0 && d.ramp_q16 == 0;
    a = on;
    per(&d, 20);
    nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        br && gone2 && started && nz == 20 * PER,
        "the stick gone during PAUSE's 1 s brake, renders, then PLAY: it starts the deck, VINYL's start from 0, %d frames of sound in 20 periods (the third check's P2)",
        nz);
  }

  printf(
      "[28] a CUE preview in SLIP PAUSE ends that, as on a CDJ: PLAY plays from the CUE point; PAUSE in that start: paused the CDJ's way, so a SEARCH tap in CDJ mode moves P (A61's fresh check, its L2)\n");
  {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = 44100;
    d.brake_frames = 0;
    d.slip = 1;
    d.cue = 50000;
    d.clk.playing = 1;
    per(&d, 4);
    mdj_play_pause(&d);
    per(&d, 4);
    int sp = d.slip_paused;
    mdj_cue_press(&d);
    per(&d, 2);
    mdj_cue_release(&d);
    per(&d, 2);
    int oncue = d.stut_cue;
    mdj_play_pause(&d);
    int start = d.ramp_dir > 0 && !d.slip_paused && !d.slipping && mdj_pos(&d) == d.cue;
    mdj_play_pause(&d);
    int paused = d.stut && !d.stut_cue;
    per(&d, 4);
    mdj_vinyl_set(&d, 0);
    per(&d, 8);
    uint32_t p0 = mdj_pos(&d);
    mdj_search(&d, -1);
    mdj_search(&d, 0);
    per(&d, 2);
    int moved = (int)mdj_pos(&d) - (int)p0;
    CHECK(
        sp && oncue && start && paused && moved == -294,
        "SLIP PAUSE, CUE previewed and let go (standing on the cue: %d), PLAY: VINYL's start from the CUE point, and no slip any more (%d); PAUSE before a render: paused the CDJ's way (stut %d, stut_cue %d); VINYL off, a SEARCH tap back: P moved %d frames (one step: -294)",
        oncue, start, d.stut, d.stut_cue, moved);
  }

  printf(
      "[29] a CUE preview's end ends a start a let-go began during it: PLAY then starts at once (A61's second check, M-a; A60 too)\n");
  for (int mt = 0; mt < 2; mt++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    if (mt)
      mdj_master_tempo(&d, 1);
    per(&d, 2);
    mdj_cue_press(&d);
    per(&d, 4);
    int prev = d.cue_held && d.clk.playing;
    /* (the hand rests 1.2 s: the touch's brake, the STOP time, stops the platter; the let-go: the start from it) */
    mdj_jog(&d, 0, 1000, 1);
    per(&d, 210);
    mdj_jog(&d, 0, 1000, 0);
    int let = d.ramp_dir > 0 && d.ramp_q16 < 6554 && d.clk.playing;
    per(&d, 2);
    mdj_cue_release(&d);
    int ended = !d.clk.playing && !d.ramp_dir && d.ramp_q16 == 65536;
    per(&d, 4);
    mdj_play_pause(&d);
    uint32_t a = on;
    per(&d, 20);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        prev && let && ended && d.clk.playing && mdj_pos(&d) > 100000 && nz >= 19 * PER,
        "VINYL, a 1 s start%s: CUE held on a paused deck (the preview), a hand resting on the platter 1.2 s (the touch's brake to a stop) and off it (the let-go: VINYL's start from the stop), CUE let go: back on the cue, stopped, the start ended there; PLAY: the deck starts at once, %d frames of sound in 20 periods (before: the start ran on the stopped deck and PLAY only turned it, dead for its second)",
        mt ? ", MASTER TEMPO on" : "", nz);
  }

  printf(
      "[30] a backspin's coast at a back cue or CALL ends with the deck: the reads after it start nothing, PLAY plays (from a called point bit for bit); the stick that is gone ends one too; CALL during VINYL's start (A61's checks: L-a; the third, L-2, L-3, L-4)\n");
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = 44100;
    d.cue = 50000;
    d.mem_in[0] = 40000;
    d.mem_out[0] = MDJ_NOCUE;
    d.mem_n = 1;
    d.clk.playing = 1;
    per(&d, 4);
    /* a backspin's coast under way, half the nominal speed at its last read */
    d.coast = -1;
    d.coast_q16 = 32768;
    if (c == 0) {
      mdj_cue_press(&d);
      mdj_cue_release(&d);
    } else
      mdj_mem_call(&d, -1);
    int quit = !d.coast;
    /* (the 1 ms reader's read before the next render) */
    mdj_deck_nudge_read(&d, 0, 1000);
    int none = !d.clk.playing && !d.ramp_dir && !d.coast;
    per(&d, 4);
    mdj_play_pause(&d);
    uint32_t a = on;
    per(&d, 20);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        quit && none && d.clk.playing && nz == 20 * PER && (c == 0 || (same(rp, a, 40000, 20 * PER) && !d.ramp_dir)),
        "%s while coasting: the coast ended with the deck (L-4), a read of the jog before the next render starts nothing; PLAY plays, %d frames of sound in 20 periods%s",
        c ? "CALL" : "a back cue", nz,
        c ? ", bit for bit from the called point 40000 with no VINYL start (CALL.md §6; L-2)" : "");
  }
  {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = 44100;
    d.clk.playing = 1;
    per(&d, 4);
    d.coast = -1;
    d.coast_q16 = 32768;
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    const int quit = !d.coast;
    mdj_deck_nudge_read(&d, 0, 1000);
    CHECK(
        quit && !d.coast && !d.ramp_dir && !d.clk.playing,
        "the stick gone during a coast: that ends with the deck, and a read of the jog after it starts no VINYL start there (L-3)");
  }
  {
    /* (a slip scratch's backspin coast, its shadow at 200000) */
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = 44100;
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    per(&d, 4);
    d.coast = -1;
    d.coast_q16 = 32768;
    d.slipping = 1;
    d.slip_pos = (int64_t)200000 << 32;
    uint32_t p0 = mdj_pos(&d);
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    mdj_deck_nudge_read(&d, 0, 1000);
    CHECK(
        !d.coast && !d.ramp_dir && !d.clk.playing && !d.slipping && mdj_pos(&d) == p0,
        "the same with SLIP's scratch coasting: no return to the shadow (the deck at %u, %u before; slipping %d) and no start (L-3)",
        mdj_pos(&d), p0, d.slipping);
  }
  {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = 44100;
    d.mem_in[0] = 40000;
    d.mem_out[0] = MDJ_NOCUE;
    d.mem_n = 1;
    mdj_play_pause(&d);
    per(&d, 4);
    const int starts = d.ramp_dir > 0;
    mdj_mem_call(&d, -1);
    const int none = !d.ramp_dir;
    mdj_play_pause(&d);
    uint32_t a = on;
    per(&d, 20);
    CHECK(
        starts && none && d.clk.playing && !d.ramp_dir && same(rp, a, 40000, 20 * PER),
        "CALL during VINYL's start: that ends with the deck; PLAY before a render plays from the called point, bit for bit from 40000 with no VINYL start (L-2)");
  }

  printf(
      "[31] the stick gone during VINYL's brake: a hot cue plays on at full speed after it and CUE previews at full speed, its release back on the cue (A61's third check, L-3: its P5, P6)\n");
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.hot[0] = 300000;
    d.cue = 50000;
    d.clk.playing = 1;
    per(&d, 4);
    mdj_play_pause(&d);
    per(&d, 20);
    int braking = d.ramp_dir < 0;
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    per(&d, 4);
    int gone = !d.ramp_dir && !d.clk.playing;
    if (c == 0) {
      mdj_hot_press(&d, 0, 0);
      mdj_hot_release(&d, 0);
      uint32_t a = on;
      per(&d, 200);
      int nz = 0;
      for (uint32_t i = a; i < on; i++)
        if (!is_zero(ob, i))
          nz++;
      CHECK(
          braking && gone && nz == 200 * PER && mdj_pos(&d) == 300000 + 200 * PER && d.clk.playing,
          "a hot cue after it: the track from 300000 on at full speed, %d frames of sound in 200 periods, the deck at 300000 + %u (before: it braked to a stop with the stale brake, 38,720 frames)",
          nz, mdj_pos(&d) - 300000);
    } else {
      uint32_t P = mdj_pos(&d);
      mdj_cue_press(&d);
      uint32_t a = on;
      per(&d, 200);
      int nz = 0;
      for (uint32_t i = a; i < on; i++)
        if (!is_zero(ob, i))
          nz++;
      int pv = nz == 200 * PER && mdj_pos(&d) == P + 200 * PER;
      mdj_cue_release(&d);
      per(&d, 4);
      a = on;
      mdj_play_pause(&d);
      per(&d, 20);
      int nz2 = 0;
      for (uint32_t i = a; i < on; i++)
        if (!is_zero(ob, i))
          nz2++;
      CHECK(
          braking && gone && pv && nz2 == 20 * PER,
          "CUE held after it: the preview at full speed (%d frames of sound in 200 periods, the deck at the cue + 51200), its release back on the cue, PLAY then plays (%d frames in 20 periods; before: the preview braked to a stop, and nothing after)",
          nz, nz2);
    }
  }

  printf(
      "[32] a back cue, CALL or the preview's end during a coast, PLAY before the next render: PLAY plays (A61's third check, L-4: the coast still on had made that PLAY a PAUSE)\n");
  for (int c = 0; c < 3; c++) {
    fresh(&d, rp, F, RATE, c == 2 ? 50000 : 100000, 0);
    d.start_frames = 44100;
    d.cue = 50000;
    d.mem_in[0] = 40000;
    d.mem_out[0] = MDJ_NOCUE;
    d.mem_n = 1;
    /* (2: CUE held on the paused deck, the preview playing; a backspin let go in it) */
    if (c == 2)
      mdj_cue_press(&d);
    else
      d.clk.playing = 1;
    per(&d, 4);
    d.coast = -1;
    d.coast_q16 = 32768;
    if (c == 0) {
      mdj_cue_press(&d);
      mdj_cue_release(&d);
    } else if (c == 1)
      mdj_mem_call(&d, -1);
    else
      mdj_cue_release(&d);
    int back = mdj_pos(&d) == (c == 1 ? 40000u : 50000u) && !d.coast;
    mdj_play_pause(&d);
    int pl = d.clk.playing && !d.stut;
    uint32_t a = on;
    per(&d, 20);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        back && pl && nz == 20 * PER && (c != 1 || same(rp, a, 40000, 20 * PER)),
        "%s during a coast: the coast ended with the deck at once; PLAY at once: the deck plays, %d frames of sound in 20 periods%s (before: PAUSE, silence)",
        c == 0   ? "a back cue"
        : c == 1 ? "CALL"
                 : "the preview's end (CUE let go)",
        nz, c == 1 ? ", bit for bit from the called point" : "");
  }

  printf(
      "[33] SLIP PAUSE's brake ends with the deck (A61's final check, its L-1; up to release A64 it stayed): the stick gone while it brakes, then PLAY spins up from a stand, a hot cue and CUE's preview play at full speed; it ends with a hot cue too, whose button is PLAY as well; so does a start; and a slip hot cue held into the track's end gives way to the track (its L-2)\n");
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.hot[0] = 300000;
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    per(&d, 4);
    mdj_play_pause(&d);
    per(&d, 20);
    int sp = d.slip_paused && d.clk.playing && d.ramp_dir < 0;
    if (c == 0) {
      mdj_hot_press(&d, 0, 0);
      per(&d, 2);
      mdj_hot_release(&d, 0);
      per(&d, 2);
      CHECK(
          sp && d.clk.playing && !d.slip_paused && !d.ramp_dir && mdj_pos(&d) == 100000 + 28 * PER,
          "a hot cue pressed and let go during SLIP PAUSE's brake: no brake is left on the deck, the track plays on where it would have been (%u, %u expected)",
          mdj_pos(&d), 100000 + 28 * PER);
      continue;
    }
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    const int none = !d.clk.playing && d.slip_paused && !d.ramp_dir;
    per(&d, 2);
    mdj_play_pause(&d);
    CHECK(
        sp && none && d.clk.playing && !d.slip_paused && d.ramp_dir > 0 && d.ramp_q16 == 0,
        "the stick gone during SLIP PAUSE's brake: no brake is left on the deck; PLAY spins it up from a stand (ramp %d)",
        d.ramp_q16);
  }
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.brake_frames = 44100;
    d.hot[0] = 300000;
    d.hot[1] = 500000;
    d.cue = 50000;
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    per(&d, 4);
    mdj_play_pause(&d);
    per(&d, 20);
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    per(&d, 2);
    if (c)
      mdj_cue_press(&d);
    else
      mdj_hot_press(&d, 1, 0);
    const uint32_t from = mdj_pos(&d), a = on;
    per(&d, 100);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        d.clk.playing && nz == 100 * PER && mdj_pos(&d) == from + 100 * PER,
        "the stick gone during SLIP PAUSE's 1 s brake, then %s held for 100 periods: %d frames of sound, %u frames of the track (in release A64 it slowed down with the brake that was left)",
        c ? "CUE" : "a hot cue", nz, mdj_pos(&d) - from);
  }
  {
    /* SLIP PAUSE, its brake run out */
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.hot[0] = 300000;
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    per(&d, 4);
    mdj_play_pause(&d);
    per(&d, 200);
    int sp = d.slip_paused && !d.clk.playing && !d.ramp_dir;
    /* a hand resting on the platter during the hot cue (the touch's brake), then off it: the let-go's VINYL start (the
     * final check's k.c) */
    mdj_hot_press(&d, 0, 0);
    per(&d, 4);
    mdj_jog(&d, 0, 1000, 1);
    per(&d, 40);
    mdj_jog(&d, 0, 1000, 0);
    per(&d, 2);
    int st = d.clk.playing && d.ramp_dir > 0 && d.ramp_q16 < 65536;
    /* the pad let go: no pause any more, for the button was PLAY as well; and the track has its tempo, for that start
     * was the cue's */
    mdj_hot_release(&d, 0);
    const int plays = d.clk.playing && !d.slip_paused && !d.slipping && !d.ramp_dir;
    CHECK(
        sp && st && plays && mdj_pos(&d) == 100000 + 250 * PER,
        "SLIP PAUSE (its brake run out), a hot cue held, a hand resting on the platter and off it (the let-go's VINYL start), the pad let go: the track plays on where it would have been, at its tempo (%u, %u expected)",
        mdj_pos(&d), 100000 + 250 * PER);
  }
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 88200;
    d.hot[0] = F - RATE / 10;
    mdj_slip_set(&d, 1);
    mdj_play_pause(&d);
    per(&d, c ? 300 : 4);
    mdj_hot_press(&d, 0, 0);
    /* (1: PAUSE under the pad: SLIP PAUSE, and its brake) */
    if (c) {
      per(&d, 1);
      mdj_play_pause(&d);
    }
    const int cue = d.clk.playing && d.slipping && d.slip_paused == c && (c ? d.ramp_dir < 0 : !d.ramp_dir);
    while (d.slipping && d.clk.playing && on + PER <= OBN)
      per(&d, 1);
    const int braked = !d.clk.playing && d.slip_paused && d.slipping && !d.ramp_dir;
    if (c)
      mdj_play_pause(&d);
    const int back = !d.clk.ended && !d.slipping && d.clk.playing && mdj_pos(&d) > 100000 && mdj_pos(&d) < 300000;
    CHECK(
        cue && braked == c && back,
        "SLIP and VINYL, a slip hot cue 0.1 s before the end held during a 2 s start%s (playing %d, ramp %d; until release A65 it stood at the end)",
        c ? ", PAUSE under the pad and its brake: silent at the track's end, in SLIP PAUSE; and with PLAY the deck is back on its track"
          : ": at its tempo at once, and at the track's end the deck is back on its track, as on a CDJ",
        d.clk.playing, d.ramp_dir);
  }

  printf(
      "[34] a stop that is no key handler during a coast (the stick gone, the track's end in a render) ends it; PLAY before the next render plays (it was taken as PAUSE); a hot cue or CUE there plays at full speed from its point (it followed the stale coast) (release A62, A61's final check's L-3). In SLIP a hot cue's button let go, or its loop left, is no stop: PLAY then is PAUSE, and ends the coast\n");
  for (int c = 0; c < 4; c++) {
    fresh(&d, rp, F, RATE, c == 3 ? F - 2000 : 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.hot[0] = 300000;
    d.hot[1] = 300000;
    d.hot_out[1] = 320000;
    d.clk.playing = 1;
    /* SLIP PAUSE, its brake run out; a hot cue held (0) or a hot loop played (1) */
    if (c < 2) {
      mdj_slip_set(&d, 1);
      per(&d, 4);
      mdj_play_pause(&d);
      per(&d, 200);
      mdj_hot_press(&d, c, 0);
      per(&d, 2);
      if (c)
        mdj_hot_release(&d, 1);
      per(&d, 4);
    } else
      per(&d, 4);
    /* a coast under way: a backspin's at half speed, or (3) a forward spin's at twice */
    d.coast = c == 3 ? +1 : -1;
    d.coast_q16 = c == 3 ? 2 * 65536 : 32768;
    /* the stop: the pad let go (mdj_hot_release), EXIT (mdj_loop_exit), the stick gone, the track's end in a render
     * (its flag cleared as the main loop clears it) */
    if (c == 0)
      mdj_hot_release(&d, 0);
    else if (c == 1)
      mdj_loop_exit(&d);
    else if (c == 2)
      mdj_deck_stop(&d, MDJ_STANDS_HERE);
    else {
      while (!d.clk.ended && on + PER <= OBN)
        per(&d, 1);
      d.clk.ended = 0;
    }
    if (c < 2) {
      const int spins = d.clk.playing && d.coast;
      mdj_play_pause(&d);
      const int pauses = !d.clk.playing && !d.coast && d.slip_paused;
      per(&d, 20);
      mdj_play_pause(&d);
      CHECK(
          spins && pauses && d.clk.playing && !d.slip_paused && mdj_pos(&d) == 100000 + 230 * PER,
          "SLIP, %s during a backspin's coast: the platter has the track; PLAY: a slip pause, the coast over; again: the track where it would have been (%u, %u expected)",
          c ? "a hot loop left (EXIT)" : "a hot cue's button let go", mdj_pos(&d), 100000 + 230 * PER);
      continue;
    }
    int over = !d.clk.playing && !d.coast;
    mdj_play_pause(&d);
    int pl = d.clk.playing && !d.stut && !d.coast && !d.slip_paused;
    uint32_t a = on;
    per(&d, c == 3 ? 0 : 20);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    if (c == 2)
      CHECK(
          over && pl && nz == 20 * (int)PER,
          "the stick gone during a backspin's coast: that ends with the deck; PLAY before the next render: the deck plays, %d frames of sound in 20 periods (in A61: taken as PAUSE, the deck stopped, 0 frames)",
          nz);
    else
      CHECK(
          over && pl,
          "the track's end reached in a render during a forward coast: that ends with the deck; PLAY before the next render: the deck set playing, no pause set (in A61: taken as PAUSE, the CDJ's pause state set at the end)");
  }
  for (int c = 0; c < 2; c++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.hot[0] = 300000;
    d.hot[1] = 500000;
    d.clk.playing = 1;
    per(&d, 4);
    /* a backspin's coast; the stick gone */
    d.coast = -1;
    d.coast_q16 = 32768;
    mdj_deck_stop(&d, MDJ_STANDS_HERE);
    int over = !d.clk.playing && !d.coast;
    uint32_t P = c ? mdj_pos(&d) : 500000;
    if (c == 0)
      mdj_hot_press(&d, 1, 0);
    else
      mdj_cue_press(&d);
    uint32_t a = on;
    per(&d, 40);
    int nz = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        nz++;
    CHECK(
        over && !d.coast && !d.ramp_dir && nz == 40 * (int)PER && mdj_pos(&d) == P + 40 * PER,
        "the stick gone during a backspin's coast, %s before the next render: it plays at full speed from %u, %d frames of sound in 40 periods, the deck at %u + %u (before: it followed the stale coast, then VINYL's start)",
        c ? "CUE" : "a hot cue", P, nz, P, mdj_pos(&d) - P);
  }
  {
    /* a coast on a playing deck: no stale one */
    fresh(&d, rp, F, RATE, 100000, 0);
    d.start_frames = d.brake_frames = 44100;
    d.hot[0] = 300000;
    d.clk.playing = 1;
    per(&d, 4);
    d.coast = -1;
    d.coast_q16 = 32768;
    mdj_hot_press(&d, 0, 0);
    int hc = d.clk.playing && d.coast == -1 && mdj_pos(&d) == 300000;
    mdj_play_pause(&d);
    CHECK(
        hc && !d.clk.playing && !d.coast && d.stut,
        "a coast on a deck that plays: a hot cue keeps it going (from 300000), and PLAY pauses at once (test player 6c)");
  }

  printf(
      "[35] SLIP off in SLIP PAUSE, PAUSE pressed under a hot cue's button, which is let go while STOP TIME brakes: an ordinary pause, and the next hot cue plays on at full speed\n");
  for (int mt = 0; mt < 2; mt++) {
    fresh(&d, rp, F, RATE, 100000, 0);
    mdj_master_tempo(&d, mt);
    d.brake_frames = 44100;
    d.hot[0] = 300000;
    mdj_slip_set(&d, 1);
    d.clk.playing = 1;
    per(&d, 20);
    mdj_play_pause(&d);
    per(&d, 20);
    mdj_hot_press(&d, 0, 0);
    per(&d, 4);
    mdj_play_pause(&d);
    mdj_hot_release(&d, 0);
    mdj_slip_set(&d, 0);
    const int paused = !d.clk.playing && !d.slip_paused && !d.ramp_dir;
    mdj_hot_press(&d, 0, 0);
    mdj_hot_release(&d, 0);
    per(&d, 200);
    CHECK(
        paused && d.clk.playing && mdj_deck_heard_pos(&d) > 300000 + 199 * PER &&
            mdj_deck_heard_pos(&d) < 300000 + 201 * PER,
        "MASTER TEMPO %s: no ramp is left; the hot cue right after it is heard for 200 periods at full speed, up to 300000 + %u",
        mt ? "on" : "off", mdj_deck_heard_pos(&d) - 300000);
  }

  mdj_deck_free(&d);
  free(rp);
  free(lv);
  if (fails)
    return verdict();
  printf("PASSED: 0 failure(s) (%d checks)\n", oks); /* verify.sh asks for their number, too */
  return 0;
}
