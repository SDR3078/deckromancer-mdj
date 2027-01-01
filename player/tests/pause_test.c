/* pause_test — the CDJ's audible pause (test player 6g; DECISIONS Q226, Q241, Q243-Q245, W59; FINDINGS Addendum 90 §1):
 * src/dj/mdj_deck.h's mdj_stut_* against the CDJ-2000NXS2's own rule, measured in its emulator and read in its code
 * (work/cdj_pause/REPORT.md's rule table and CODE_CHECK.md, outside the tree; numbers only here). No hardware,
 * synthetic tracks only: a ramp that names its frames (L = (frame & 0xffff)
 * - 32768, R = frame >> 16, as deck_test's [21]: never a zero frame from frame 65536 on, and read back from any output
 * frame, interpolated or not), and, for the window, a WAV this test writes (tests/wav_make.h).
 * 256-frame periods, the output at 44.1 kHz.
 *   [1]  PAUSE in CDJ mode at P (a whole frame, tempo 0): exactly 908 frames of zero, then the track's [P - 7644, P)
 *        bit for bit, 20 passes back to back (hard seams, unity gain); the clock standing at P, the heard and the shown
 *        position P
 *   [2]  PLAY while looping: 12 frames of zero, then the track from P bit for bit
 *   [3]  CUE in pause while looping: the last value held and faded over 15 frames by 1 - (3t^2 - 2t^3), t = k/16 (to
 *        the integer), then zero, standing on the cue point (2 s silent); since 6g's fix round (DECISIONS Q248, Q249;
 *        work/cdj_pause/MORE.md §3, MANUAL.md) held or not (no preview on that press, nothing at its release), and a
 *        SEARCH tap there starts the loop at once with P unchanged; CUE pressed while looping at P on the cue point:
 *        the same (the state decides, not where P is); CUE held on the cue point: the preview from it at once (a hard
 *        start), its release the fade of the preview's last frame, silence on the cue; PLAY during the hold plays on
 *   [4]  a back cue (CUE while playing): the fade of the last frame played, then silence at the cue (no loop); a load
 *        (a fresh deck): silent
 *   [5]  SEARCH while looping: forward, the running pass plays on to the new P; back, past the read head, the pass ends
 *        at once; the next pass from the new P less the slice; held 300 ms, the 4x scan (the stutter yields), and after
 *        it the stutter at the scan's end
 *   [6]  the jog in CDJ mode on a paused deck: P in whole half-frame steps at the frame search's scale (a tenth of a
 *        turn: 27 steps), a turn under a step moves nothing; since 6g's fix round (DECISIONS Q249, MORE.md §1) on a cue
 *        point — a load, CUE in pause, a back cue, a CUE preview's end — the jog is ignored, any size, speed and way,
 *        the top touched or not: silent, neither P nor the cue moves; a SEARCH tap there, then the jog moves P as in
 *        pause
 *   [7]  VINYL on while looping: zero at once; VINYL off while paused: since 6g's fix round 1300 frames of zero (29.5
 *        ms: the CDJ's blip as silence, MORE.md §4), then the loop; VINYL mode: PAUSE silent, its frame search heard as
 *        before; a SEARCH tap on a VINYL deck standing on its cue point pauses it the CDJ's way (VINYL off then: the
 *        zero, then the loop at the step's P)
 *   [8]  the slice before the track's start (P 0.1 s in): zero there (Q244), the track's first frames after it, 7644
 *        frames a pass
 *   [9]  a 48 kHz track: 13/75 s of it, 8320 source frames, every 7644 output frames
 *   [10] the tempo at +8.9 % and -8.9 %: through the varispeed, a pass every 7644 / s output frames (7019.3, 8390.8),
 *        each from P less the slice plus the overshoot carried; the fader moved while paused: the next pass at the new
 *        speed
 *   [11] MASTER TEMPO at +8.9 %: through the stretcher, the pitch kept (the source read at 1.0 inside its segments), a
 *        pass about every 7644 / s output frames, every frame from the slice; PLAY: the track from P at once
 *   [12] the track's end and a relocation: a deck stopped by its end stays silent; a beat jump while looping starts the
 *        next pass at once at the new P less the slice; a hot cue plays at once; REV on while paused: the slice still
 *        forwards
 *   [13] the decoded window (src/dj/mdj_pcm.h on a WAV source, the decoder pumped as its thread would) at 44.1, 48, 96
 *        and 192 kHz: [P - 13/75 s, P) kept behind the paused playhead through 3 s of stutter, nothing missed, the
 *        output bit for bit the same deck's on the whole track in RAM; just after a far jump and a pause, the slice not
 *        yet decoded: zero for it, no underrun, no re-centre, then the whole slice
 *   [14] (6g's fix round, MORE.md §2; DECISIONS Q245) a fast jog forward while looping, a turn in 0.2 s and five in 1 s
 *        (9x): P exactly where the counts put it; the read point plays the track forwards at normal speed, every frame
 *        a copy of the track's (no zero, no fade), its only seams a jump 40 blocks on (half frames of the track, 294
 *        frames), each at a block's start 60 blocks or more behind P, or a new pass from P less the slice; the jog
 *        stopped, it plays on to P within 60 blocks and loops; a slow one (0.45x) and a turn back in 0.2 s never jump,
 *        each pass from the moving P less the slice; on a 48 kHz track the blocks are 320 source frames (1/150 s of it)
 *        and its jumps 12,800, read through the sinc (within 40 frames on the ramp)
 * Prints its checks, "PASSED: 0 failure(s) (N checks)" and exits 0, or "FAILED: N failure(s)" and exits 1. usage:
 * pause_test DIR (the WAVs) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "dj/mdj_src.h"
#include "dj/mdj_pcm.h"
#include "dj/mdj_deck.h"
#include "wav_make.h"
#include "check.h"
#define RATE 44100u
#define L44  7644u /* 13 CD frames at 44.1 kHz */
#define PER  256u

/* the ramp: frame f read back from any output frame (L = (f & 0xffff) - 32768, R = f >> 16) */
static int16_t *make_ramp(uint32_t frames) {
  int16_t *t = malloc((size_t)frames * 4);
  for (uint32_t i = 0; i < frames; i++) {
    t[i * 2] = (int16_t)((int32_t)(i & 0xffff) - 32768);
    t[i * 2 + 1] = (int16_t)(i >> 16);
  }
  return t;
}

static double ramp_at(const int16_t *b, uint32_t i) {
  return (double)b[i * 2 + 1] * 65536.0 + (double)b[i * 2] + 32768.0;
}

static int is_zero(const int16_t *b, uint32_t i) {
  return !b[i * 2] && !b[i * 2 + 1];
}

/* the output: 256-frame periods appended to ob */
#define OBN (RATE * 24)
static int16_t ob[OBN * 2];
static uint32_t on;

static void per(mdj_deck_t *d, uint32_t np) {
  for (uint32_t i = 0; i < np && on + PER <= OBN; i++) {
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

/* output frames [at, at+n) equal the track's frames [from, from+n), bit for bit */
static int same(const int16_t *src, uint32_t at, uint32_t from, uint32_t n) {
  return at + n <= on && !memcmp(ob + at * 2, src + (size_t)from * 2, (size_t)n * 4);
}

/* passes of the loop from output frame `at`, each the track's [P - len, P): how many whole ones before `limit` frames
 * of output */
static uint32_t passes(const int16_t *src, uint32_t at, uint32_t P, uint32_t len, uint32_t limit) {
  uint32_t k = 0;
  while (at + len <= limit && same(src, at, P - len, len)) {
    at += len;
    k++;
  }
  return k;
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

/* play `frames` from where the deck stands, then PAUSE; P where it paused */
static uint32_t play_pause(mdj_deck_t *d, uint32_t np) {
  d->clk.playing = 1;
  per(d, np);
  uint32_t P = mdj_pos(d);
  mdj_play_pause(d);
  return P;
}

/* the smoothstep fade's gain at k (Q15), as the CDJ's numbers: 1 - (3t^2 - 2t^3), t = k/16 */
static int32_t fade_g(int k) {
  return 32768 - 384 * k * k + 16 * k * k * k;
}

/* (6g's fix round) the jog turned by `counts` (the MDJ's 3840 a turn: 1.8 s of the track) spread over np periods, a
 * read before each; pp: the paused deck's P in each period rendered, by period (it moves only at the reads) */
static uint32_t pp[OBN / PER];

static void jogturn(mdj_deck_t *d, int counts, uint32_t np, int touched) {
  int done = 0;
  for (uint32_t i = 0; i < np; i++) {
    int want = (int)((int64_t)counts * (i + 1) / np);
    mdj_jog(d, (int16_t)(want - done), 5805, touched);
    done = want;
    if (on / PER < OBN / PER)
      pp[on / PER] = mdj_pos(d);
    per(d, 1);
  }
}

static void perp(mdj_deck_t *d, uint32_t np) {
  for (uint32_t i = 0; i < np; i++) {
    if (on / PER < OBN / PER)
      pp[on / PER] = mdj_pos(d);
    per(d, 1);
  }
}

/* MORE.md §1's turns on a cue point, in the MDJ's counts (its 3240 a turn as 3840): a nudge, a tenth of a turn back, a
 * turn's half in 1 s, a turn back in 0.75 s, a turn in 0.3 s, three turns back in 1 s, a turn back in 0.3 s with the
 * top touched: 1 when every frame was zero and neither P nor the cue moved, the deck standing on its cue point all
 * along */
static int jog_ignored(mdj_deck_t *d) {
  uint32_t p = mdj_pos(d), c = d->cue, a = on;
  static const int J[7][3] = {{13, 1, 0},    {-384, 17, 0},    {1920, 172, 0}, {-3840, 129, 0},
                              {3840, 52, 0}, {-11520, 172, 0}, {-3840, 52, 1}};
  for (int i = 0; i < 7; i++) {
    jogturn(d, J[i][0], (uint32_t)J[i][1], J[i][2]);
    per(d, 4);
  }
  mdj_jog(d, 0, 5805, 0);
  per(d, 4);
  return zrun(a) == on - a && mdj_pos(d) == p && d->cue == c && d->stut_cue && !d->stut && !d->clk.playing;
}

/* ---- [13]: a WAV source and the window on it ---- */
/* wav_make.h's sound, but never zero */
static int16_t no_silence(uint32_t f) {
  return (int16_t)(pat(f) | 1);
}

static void pump(mdj_pcm_t *w, int steps) {
  for (int i = 0; i < steps; i++)
    if (!mdj_pcm_fill_step(w))
      break;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: pause_test DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  uint32_t F = RATE * 20;
  int16_t *src = make_ramp(F);
  mdj_deck_t d;
  memset(&d, 0, sizeof d);
  memset(&g0, 0, sizeof g0);
  const uint32_t P0 = 3 * 65536 + 20000; /* (the ramp's R never 0 there, and no wrap of L near it) */

  printf("[1] PAUSE in CDJ mode: 908 frames of zero, then the track's [P - 7644, P) back to back, bit for bit\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40), a = on;
    per(&d, 620);
    uint32_t z = zrun(a), k = passes(src, a + z, P, L44, on);
    CHECK(
        z == 908 && k >= 20 && !d.clk.playing && mdj_pos(&d) == P && d.clk.pos == (int64_t)P << 32,
        "P at frame %u: %u frames of zero (908: the CDJ's mean), then %u whole passes of the track's frames %u-%u, each bit for bit (hard seams, unity gain), back to back; the clock stands at P (%u)",
        P, z, k, P - L44, P - 1, mdj_pos(&d));
    CHECK(mdj_deck_heard_pos(&d) == P && mdj_deck_shown_pos(&d) == P && !d.kl_stut && d.stut && d.stut_run,
          "the heard and the shown position P (%u, %u): BEAT SYNC, Pro DJ Link and the screen see the deck stand",
          mdj_deck_heard_pos(&d), mdj_deck_shown_pos(&d));
    uint32_t r0 = on;
    per(&d, 1);
    CHECK(
        !is_zero(ob, r0) && mdj_stut_sounds(&d) && !mdj_deck_still(&d),
        "still sounding after %u output frames, a deck that renders (not still: the panel's refresh is not measured meanwhile)",
        on);
  }

  printf("[2] PLAY while looping: 12 frames of zero, then the track from P\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40);
    per(&d, 30);
    uint32_t a = on;
    mdj_play_pause(&d);
    per(&d, 20);
    uint32_t z = zrun(a);
    CHECK(z == 12 && same(src, a + 12, P, 4000) && d.clk.playing && !d.stut,
          "PLAY mid-pass: %u frames of zero (12), then the track's frames from P (%u) bit for bit, playing", z, P);
  }

  printf(
      "[3] CUE in pause while looping: the hold-and-fade, standing on the cue point, held or not; a SEARCH tap there starts the loop, P unchanged; CUE on the cue point: the preview\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40);
    per(&d, 30);
    int16_t h0 = ob[on * 2 - 2], h1 = ob[on * 2 - 1];
    uint32_t a = on;
    /* (held 2 s) */
    mdj_cue_press(&d);
    per(&d, 350);
    int fade = 1;
    for (int k = 1; k <= 15; k++) {
      int16_t w0 = (int16_t)((h0 * fade_g(k)) >> 15), w1 = (int16_t)((h1 * fade_g(k)) >> 15);
      if (ob[(a + k - 1) * 2] != w0 || ob[(a + k - 1) * 2 + 1] != w1)
        fade = 0;
    }
    uint32_t z = zrun(a + 15);
    CHECK(
        fade && z == on - a - 15 && d.cue == P && mdj_pos(&d) == P && !d.clk.playing && !d.stut && d.stut_cue &&
            !d.cue_held,
        "CUE held 2 s while looping: the last value (%d, %d) held and scaled by 1 - (3t^2 - 2t^3), t = k/16, k = 1..15, to the integer (%s), then zero all the while: %u frames, standing on the cue point at P (%u), no preview (6g's fix round, DECISIONS Q248: the CDJ sets the cue and goes silent, held or not)",
        h0, h1, fade ? "yes" : "NO", z, d.cue);
    a = on;
    mdj_cue_release(&d);
    per(&d, 90);
    CHECK(zrun(a) == on - a && mdj_pos(&d) == P && d.cue == P && !d.clk.playing && d.stut_cue,
          "its release: nothing, %u frames silent, still on the cue point", on - a);
    CHECK(fade_g(8) == 16384 && fade_g(16) == 0 && fade_g(1) == 32768 - 368,
          "the fade's gains: k = 8 half (%d), k = 16 zero (%d)", fade_g(8), fade_g(16));
    a = on;
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    per(&d, 100);
    CHECK(
        mdj_pos(&d) == P && same(src, a, P - L44, L44) && same(src, a + L44, P - L44, L44) && d.stut && !d.stut_cue,
        "a SEARCH tap there: the loop at once (no zero first: %s) from P less the slice, P unchanged (%+d; 6g's fix round, DECISIONS Q249 and the CDJ's manual's step 1: before, the tap moved P a half frame)",
        is_zero(ob, a) ? "zero" : "the slice", (int)(mdj_pos(&d) - P));
    per(&d, 10);
    int16_t g0v = ob[on * 2 - 2], g1v = ob[on * 2 - 1];
    a = on;
    mdj_cue_press(&d);
    per(&d, 172);
    int fd = 1;
    for (int k = 1; k <= 15; k++)
      if (ob[(a + k - 1) * 2] != (int16_t)((g0v * fade_g(k)) >> 15) ||
          ob[(a + k - 1) * 2 + 1] != (int16_t)((g1v * fade_g(k)) >> 15))
        fd = 0;
    CHECK(
        fd && zrun(a + 15) == on - a - 15 && d.cue == P && mdj_pos(&d) == P && !d.cue_held && !d.clk.playing &&
            d.stut_cue,
        "CUE pressed while looping with P on the cue point, held 1 s: the same, the fade (%s), then silence, standing on the cue (the state decides, not where P is; the CDJ was measured with P away from the cue)",
        fd ? "yes" : "NO");
    mdj_cue_release(&d);
    per(&d, 4);
    a = on;
    mdj_cue_press(&d);
    per(&d, 40);
    CHECK(
        d.cue_held && d.clk.playing && !is_zero(ob, a) && same(src, a, P, 40 * PER),
        "CUE held on the cue point: the preview from it (%u) at once, bit for bit from its first frame (a hard start: no zero, no fade first)",
        P);
    int16_t p0v = ob[on * 2 - 2], p1v = ob[on * 2 - 1];
    a = on;
    mdj_cue_release(&d);
    per(&d, 40);
    int fr = 1;
    for (int k = 1; k <= 15; k++)
      if (ob[(a + k - 1) * 2] != (int16_t)((p0v * fade_g(k)) >> 15) ||
          ob[(a + k - 1) * 2 + 1] != (int16_t)((p1v * fade_g(k)) >> 15))
        fr = 0;
    CHECK(fr && zrun(a + 15) == on - a - 15 && mdj_pos(&d) == P && !d.clk.playing && d.stut_cue,
          "its release: the preview's last frame faded (%s), back on the cue point, silent", fr ? "yes" : "NO");
    a = on;
    mdj_cue_press(&d);
    per(&d, 10);
    mdj_play_pause(&d);
    per(&d, 5);
    mdj_cue_release(&d);
    per(&d, 20);
    CHECK(
        d.clk.playing && !d.cue_held && same(src, a, P, 35 * PER),
        "CUE held on the cue point, PLAY during the hold, CUE let go: it plays on, one copy of the track from the cue (as before)");
  }

  printf("[4] a back cue: the fade, silence at the cue; a load: silent\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    d.cue = P0 - 30000;
    d.clk.playing = 1;
    per(&d, 50);
    int16_t h0 = ob[on * 2 - 2], h1 = ob[on * 2 - 1];
    uint32_t a = on;
    mdj_cue_press(&d);
    per(&d, 350);
    int fade = 1;
    for (int k = 1; k <= 15; k++)
      if (ob[(a + k - 1) * 2] != (int16_t)((h0 * fade_g(k)) >> 15) ||
          ob[(a + k - 1) * 2 + 1] != (int16_t)((h1 * fade_g(k)) >> 15))
        fade = 0;
    CHECK(
        fade && zrun(a + 15) == on - a - 15 && mdj_pos(&d) == P0 - 30000 && !d.clk.playing && !d.stut,
        "CUE while playing: the last frame played (%d, %d) faded (%s), then 2 s of silence on the cue point (no loop there)",
        h0, h1, fade ? "yes" : "NO");
    fresh(&d, src, F, RATE, P0, 1);
    per(&d, 200);
    CHECK(zrun(0) == on && !d.stut, "a deck just loaded (standing on its cue point): 1.2 s silent");
    fresh(&d, src, F, RATE, P0, 0);
    d.clk.playing = 1;
    per(&d, 50);
    a = on;
    mdj_cue_press(&d);
    per(&d, 4);
    CHECK(zrun(a) == on - a, "VINYL mode, a back cue: a hard cut, as before (no fade)");
  }

  printf("[5] SEARCH while looping: P moves a half frame, the running pass plays on to it or ends at once behind it\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40), a = on;
    /* (908 + 3188 frames: the read head 3188 into the pass) */
    per(&d, 4 + 12);
    uint32_t rh = (uint32_t)(d.stut_rh >> 32), at = on;
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    per(&d, 80);
    uint32_t P1 = P + 294, left = P1 - rh;
    CHECK(
        rh == P - L44 + (at - a - 908) && same(src, at, rh, left) && same(src, at + left, P1 - L44, L44),
        "forward at read head %u: the pass played on to the new P (%u frames, the track's to frame %u), then a pass of the new P's slice (%u-%u)",
        rh, left, P1 - 1, P1 - L44, P1 - 1);
    fresh(&d, src, F, RATE, P0, 1);
    P = play_pause(&d, 40);
    per(&d, 4 + 29);
    rh = (uint32_t)(d.stut_rh >> 32);
    at = on;
    uint32_t P2 = P - 294;
    mdj_search(&d, -1);
    mdj_search(&d, 0);
    per(&d, 80);
    CHECK(rh > P2 && rh < P && same(src, at, P2 - L44, L44),
          "back with the read head at %u, past the new P (%u): the pass ends at once, the next from %u", rh, P2,
          P2 - L44);
    fresh(&d, src, F, RATE, P0, 1);
    P = play_pause(&d, 40);
    per(&d, 30);
    mdj_search(&d, 1);
    per(&d, 53);
    int sc = d.scan;
    uint32_t s0 = mdj_pos(&d);
    per(&d, 40);
    uint32_t s1 = mdj_pos(&d);
    mdj_search(&d, 0);
    a = on;
    per(&d, 80);
    CHECK(
        sc == 1 && s1 > s0 + 30000 && same(src, a, s1 - L44, L44) && d.stut,
        "held 300 ms: the 4x scan (%u frames in 40 periods), the stutter yielding; let go, the stutter at once at the scan's end (%u)",
        s1 - s0, s1);
  }

  printf("[6] the jog in CDJ mode on a paused deck: P in whole half-frame steps, the stutter following\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40);
    per(&d, 30);
    mdj_jog(&d, 384, 8000, 0);
    uint32_t a = on;
    per(&d, 100);
    uint32_t P1 = mdj_pos(&d);
    CHECK(P1 == P + 27 * 294 && !d.clk.playing,
          "a tenth of a turn (384 counts, 7939 frames at 1.8 s a turn): P %+d frames, 27 whole steps of 294",
          (int)(P1 - P));
    {
      uint32_t k = 0;
      for (uint32_t i = a; i + L44 <= on; i++)
        if (same(src, i, P1 - L44, L44)) {
          k = 1;
          break;
        }
      CHECK(k, "the stutter at the new P: a whole pass of %u-%u in the output after the turn", P1 - L44, P1 - 1);
    }
    mdj_jog(&d, 10, 2000, 0);
    per(&d, 4);
    CHECK(mdj_pos(&d) == P1, "10 counts (206 frames, under a step): P stays (%+d)", (int)(mdj_pos(&d) - P1));
    mdj_jog(&d, 5, 2000, 0);
    per(&d, 4);
    CHECK(mdj_pos(&d) == P1 + 294, "5 more (the remainder kept: 310 frames): one step (%+d)", (int)(mdj_pos(&d) - P1));
    /* (6g's fix round, DECISIONS Q249: "Nothing, like the CDJ"; MORE.md §1: 31 tries, any size, speed and way, the top
     * touched or not) */
    fresh(&d, src, F, RATE, P0, 1);
    d.cue = P0;
    per(&d, 40);
    CHECK(
        jog_ignored(&d),
        "on the cue point after a load (P %u): seven turns, a nudge to three turns, 1920 to 11520 counts a second, both ways, the top touched once: every frame zero (%.1f s), neither P (%+d) nor the cue moved, still standing on it",
        P0, (double)on / RATE, (int)(mdj_pos(&d) - P0));
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t Pc = play_pause(&d, 40);
    per(&d, 30);
    mdj_cue_press(&d);
    mdj_cue_release(&d);
    per(&d, 10);
    on = 0;
    CHECK(Pc == d.cue && jog_ignored(&d), "after CUE in pause (the cue set at P %u): the same seven turns ignored", Pc);
    fresh(&d, src, F, RATE, P0, 1);
    d.cue = P0 - 30000;
    d.clk.playing = 1;
    per(&d, 50);
    mdj_cue_press(&d);
    per(&d, 10);
    on = 0;
    CHECK(mdj_pos(&d) == P0 - 30000 && jog_ignored(&d), "after a back cue (to %u): the same seven turns ignored",
          P0 - 30000);
    mdj_cue_press(&d);
    per(&d, 20);
    mdj_cue_release(&d);
    per(&d, 10);
    on = 0;
    CHECK(mdj_pos(&d) == P0 - 30000 && jog_ignored(&d),
          "at a CUE preview's end, back on the cue point: the same seven turns ignored");
    uint32_t b = on;
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    per(&d, 40);
    CHECK(mdj_pos(&d) == P0 - 30000 && d.stut && same(src, b, P0 - 30000 - L44, L44),
          "then a SEARCH tap: the loop there at once, P unchanged (the CDJ's manual's step 1)");
    mdj_jog(&d, 384, 8000, 0);
    b = on;
    per(&d, 100);
    {
      uint32_t k = 0;
      for (uint32_t i = b; i + L44 <= on; i++)
        if (same(src, i, P0 - 30000 + 27 * 294 - L44, L44)) {
          k = 1;
          break;
        }
      CHECK(mdj_pos(&d) == P0 - 30000 + 27 * 294 && k,
            "... and the jog then moves P as in pause: a tenth of a turn, 27 steps (%+d), the loop at the new P",
            (int)(mdj_pos(&d) - (P0 - 30000)));
    }
    fresh(&d, src, F, RATE, P0, 1);
    P = play_pause(&d, 40);
    per(&d, 30);
    mdj_reverse(&d, 1);
    mdj_jog(&d, 384, 8000, 0);
    per(&d, 10);
    CHECK(mdj_pos(&d) == P - 27 * 294, "REV on: the jog the other way, as the frame search's (%+d)",
          (int)(mdj_pos(&d) - P));
    mdj_reverse(&d, 0);
  }

  printf("[7] VINYL and CDJ mode\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40);
    per(&d, 30);
    uint32_t a = on;
    mdj_vinyl_set(&d, 1);
    per(&d, 100);
    CHECK(
        zrun(a) == on - a && d.stut,
        "VINYL on while looping: zero from the next frame on (a hard cut), 0.6 s, the deck still paused the CDJ's way");
    a = on;
    mdj_vinyl_set(&d, 0);
    per(&d, 100);
    uint32_t z = zrun(a);
    CHECK(
        z == 1300 && same(src, a + 1300, P - L44, L44) && same(src, a + 1300 + L44, P - L44, L44),
        "VINYL off while paused: %u frames of zero (1300, 29.5 ms: 6g's fix round, the CDJ's 6 ms blip and 23.5 ms of zero as silence, MORE.md §4; 908 before), then the loop from its start, P less the slice",
        z);
    fresh(&d, src, F, RATE, P0, 0);
    play_pause(&d, 40);
    a = on;
    per(&d, 300);
    CHECK(zrun(a) == on - a && d.stut, "VINYL mode: PAUSE silent, 1.7 s (as before)");
    a = on;
    mdj_jog(&d, 48, 8000, 0);
    per(&d, 30);
    int heard = 0;
    for (uint32_t i = a; i < on; i++)
      if (!is_zero(ob, i))
        heard = 1;
    CHECK(heard && !d.stut_run, "VINYL mode: the jog's frame search heard as before (a scrub)");
    fresh(&d, src, F, RATE, P0, 0);
    d.cue = P0;
    per(&d, 10);
    int sc0 = d.stut_cue;
    mdj_search(&d, 1);
    mdj_search(&d, 0);
    per(&d, 60);
    uint32_t s1 = mdj_pos(&d);
    int st = d.stut, sc1 = d.stut_cue;
    a = on;
    mdj_vinyl_set(&d, 0);
    per(&d, 100);
    z = zrun(a);
    CHECK(
        sc0 && !sc1 && st && s1 == P0 + 294 && z == 1300 && same(src, a + 1300, s1 - L44, L44),
        "VINYL mode on the cue point (a load): a SEARCH tap moves it a step through the frame search, as before (%+d), and pauses it the CDJ's way (the CDJ's state machine has no jog mode in it); CDJ mode then: %u frames of zero and the loop at the step's P",
        (int)(s1 - P0), z);
  }

  printf("[8] the slice before the track's start: zero there (Q244)\n");
  {
    fresh(&d, src, F, RATE, 4410, 1);
    mdj_play_pause(&d);
    mdj_play_pause(&d);
    uint32_t a = on;
    per(&d, 150);
    uint32_t s = a + 908;
    int ok = zrun(s) == L44 - 4409 && same(src, s + L44 - 4409, 1, 4409) && zrun(s + L44) == L44 - 4409 &&
             same(src, s + 2 * L44 - 4409, 1, 4409);
    CHECK(
        ok,
        "P 0.1 s in (frame 4410), paused from the cue point by PLAY and PAUSE: each pass %u frames of zero (the slice's part before frame 1) and then the track's frames 1-4409, 7644 frames a pass",
        L44 - 4409);
  }

  printf("[9] a 48 kHz track: 13/75 s of it (8320 source frames) every 7644 output frames\n");
  {
    uint32_t F48 = 48000 * 20;
    int16_t *s48 = make_ramp(F48);
    fresh(&d, s48, F48, 48000, P0, 1);
    uint32_t P = play_pause(&d, 40);
    uint32_t a = on;
    per(&d, 300);
    uint32_t z = zrun(a), b = a + z;
    int ok = 1, seams = 0;
    double worst = 0;
    uint32_t last = b;
    for (uint32_t i = b + 1; i < on; i++) {
      double x = ramp_at(ob, i), y = ramp_at(ob, i - 1);
      if (x < y - 4000) {
        seams++;
        if (seams > 1 && (i - last < 7643 || i - last > 7645))
          ok = 0;
        last = i;
      }
      if (x < P - 8320 - 1 || x > P + 1)
        ok = 0;
      double e = x < P - 8320 ? P - 8320 - x : 0;
      if (e > worst)
        worst = e;
    }
    CHECK(
        z == 908 && ok && seams >= 6,
        "P %u: %u frames of zero, then passes every 7644 output frames (+-1, %d seams), every frame read inside [P - 8320, P]",
        P, z, seams);
    mdj_deck_free(&d);
    free(s48);
  }

  printf("[10] the tempo: through the varispeed, a pass every 7644 / s output frames, the overshoot carried\n");
  {
    /* +8.9 % and -8.9 % (65536 x 1.089, x 0.911) */
    const int32_t tq[2] = {71369, 59703};
    for (int t = 0; t < 2; t++) {
      fresh(&d, src, F, RATE, P0, 1);
      d.clk.pitch_q16 = tq[t];
      mdj_clock_update_rate(&d.clk);
      uint32_t P = play_pause(&d, 40);
      uint32_t a = on;
      per(&d, 500);
      double s = (double)tq[t] / 65536.0, want = L44 / s, sum = 0;
      int n = 0, ok = 1;
      uint32_t last = 0, b = a + zrun(a);
      for (uint32_t i = b + 1; i < on; i++) {
        double x = ramp_at(ob, i), y = ramp_at(ob, i - 1);
        if (x < y - 4000) {
          if (last) {
            sum += i - last;
            n++;
          }
          last = i;
          if (x < P - L44 - 8 || x > P - L44 + s + 9)
            ok = 0;
        }
      }
      double per_ = n ? sum / n : 0;
      CHECK(
          ok && n >= 10 && per_ > want - 0.6 && per_ < want + 0.6,
          "%+.1f %%: %d passes, a pass every %.2f output frames (7644 / %.4f = %.2f), each beginning at P less the slice (the ramp read back through the sinc within 8 frames: the interpolator's DC gain on a ramp of that size)",
          (s - 1) * 100, n, per_, s, want);
    }
    fresh(&d, src, F, RATE, P0, 1);
    uint32_t P = play_pause(&d, 40);
    per(&d, 100);
    d.clk.pitch_q16 = 71369;
    mdj_clock_update_rate(&d.clk);
    uint32_t a = on;
    per(&d, 300);
    double sum = 0;
    int n = 0;
    uint32_t last = 0;
    for (uint32_t i = a + 1; i < on; i++) {
      if (ramp_at(ob, i) < ramp_at(ob, i - 1) - 4000) {
        if (last) {
          sum += i - last;
          n++;
        }
        last = i;
      }
    }
    CHECK(n >= 5 && sum / n > 7019.3 - 0.6 && sum / n < 7019.3 + 0.6,
          "the fader moved to +8.9 %% while paused: the passes at the new speed (%.2f frames)", n ? sum / n : 0);
    (void)P;
  }

  printf("[11] MASTER TEMPO at +8.9 %%: through the stretcher, the pitch kept\n");
  {
    fresh(&d, src, F, RATE, P0, 1);
    d.clk.pitch_q16 = 71369;
    mdj_clock_update_rate(&d.clk);
    mdj_master_tempo(&d, 1);
    d.clk.playing = 1;
    per(&d, 100);
    double h = ramp_at(ob, on - 1);
    mdj_play_pause(&d);
    uint32_t P = mdj_pos(&d), a = on;
    per(&d, 600);
    uint32_t b = a + zrun(a);
    int inside = 0, tot = 0, seams = 0, one = 0, slopes = 0, low = 0;
    uint32_t first = 0, lastseam = 0;
    for (uint32_t i = b + 1; i < on; i++) {
      double x = ramp_at(ob, i), y = ramp_at(ob, i - 1);
      tot++;
      if (x >= P - L44 - 2 && x <= P + 2)
        inside++;
      /* a pass: the read back entering the slice's start */
      if (x < P - L44 + 300) {
        if (!low && (!lastseam || i - lastseam > 2000)) {
          seams++;
          if (!first)
            first = i;
          lastseam = i;
        }
        low = 1;
      } else if (x > P - L44 + 2000)
        low = 0;
      if (x - y > 0.98 && x - y < 1.02)
        one++;
      if (x > y - 4 && x < y + 4)
        slopes++;
    }
    double pp = seams > 1 ? (double)(lastseam - first) / (seams - 1) : 0;
    CHECK(
        P >= h + 1 - 4 && P <= h + 1 + 4 && d.kl_stut && mdj_deck_heard_pos(&d) == P && mdj_deck_shown_pos(&d) == P,
        "PAUSE with MASTER TEMPO: cut where the listener was (P %u, the last frame heard %.0f), the stretcher holding the stutter (no track: the heard and the shown position P)",
        P, h);
    CHECK(
        inside >= tot * 99 / 100 && seams >= 15 && pp > 7019.3 * 0.97 && pp < 7019.3 * 1.03 && one >= slopes * 9 / 10,
        "every frame from the slice (%d of %d), %d passes, one every %.1f output frames (7019 +-3 %%; not sample-exact, as the CDJ's), the source read at 1.0 inside the stretcher's segments in %d of %d frames (the pitch kept)",
        inside, tot, seams, pp, one, slopes);
    a = on;
    mdj_play_pause(&d);
    per(&d, 40);
    uint32_t i0 = a + zrun(a);
    double x0 = ramp_at(ob, i0);
    CHECK(d.clk.playing && !d.kl_stut && i0 - a <= 64 && x0 >= P - 1 && x0 <= P + 64,
          "PLAY: the stretcher afresh at P, heard from frame %.0f (%u frames after PLAY; P %u)", x0, i0 - a, P);
  }

  printf("[12] the track's end, a relocation, a hot cue, REV\n");
  {
    fresh(&d, src, F, RATE, F - 20000, 1);
    d.clk.playing = 1;
    per(&d, 100);
    CHECK(!d.clk.playing && zrun(on - 1000) == 1000 && !d.stut,
          "played into the track's end: stopped there, silent (not paused by PAUSE)");
    uint32_t BL = 20671;
    mdj_grid_t g;
    g.n = F / BL;
    g.b = malloc(g.n * sizeof(mdj_beat_t));
    for (uint32_t i = 0; i < g.n; i++) {
      g.b[i].frame = i * BL;
      g.b[i].bpm100 = 12800;
      g.b[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_deck_free(&d);
    mdj_deck_init(&d, src, F, RATE, g);
    d.quantize = 1;
    d.clk.interp = 1;
    d.vinyl = 0;
    mdj_clock_seek(&d.clk, P0);
    on = 0;
    uint32_t P = play_pause(&d, 40);
    (void)P;
    per(&d, 40);
    mdj_beat_jump(&d, 4);
    uint32_t J = mdj_pos(&d), a = on;
    per(&d, 60);
    CHECK(same(src, a, J - L44, L44) && d.stut,
          "BEAT JUMP +4 while looping: P at the jump's frame (%u), the next pass at once from there less the slice", J);
    d.hot[0] = P0 + 100000;
    a = on;
    mdj_hot_press(&d, 0, 0);
    per(&d, 10);
    CHECK(d.clk.playing && same(src, a, P0 + 100000, 10 * PER) && !d.stut,
          "a hot cue while looping: it plays from the hot cue at once");
    free(g.b);
    memset(&g0, 0, sizeof g0);
    fresh(&d, src, F, RATE, P0, 1);
    P = play_pause(&d, 40);
    mdj_reverse(&d, 1);
    a = on;
    per(&d, 100);
    uint32_t z = zrun(a);
    CHECK(z == 908 && same(src, a + 908, P - L44, L44),
          "REV on while paused: the slice still the track's [P - 7644, P), forwards");
    mdj_reverse(&d, 0);
  }

  printf(
      "[13] the decoded window at 44.1, 48, 96 and 192 kHz (the player's: 60 s, 20 s behind; 30 and 15 s above 48 kHz)\n");
  {
    /* (each track longer than its window: the ring full, its oldest frames given up) */
    static const uint32_t rates[4] = {44100, 48000, 96000, 192000}, secs[4] = {70, 70, 40, 26};
    for (int ri = 0; ri < 4; ri++) {
      uint32_t SR = rates[ri], FR = SR * secs[ri], L = SR * 13 / 75;
      char path[600];
      snprintf(path, sizeof path, "%s/pause_%u.wav", argv[1], SR);
      if (wav_write(path, SR, FR, no_silence)) {
        CHECK(0, "cannot write %s", path);
        continue;
      }
      int16_t *flat = malloc((size_t)FR * 4);
      for (uint32_t i = 0; i < FR; i++)
        flat[i * 2] = flat[i * 2 + 1] = no_silence(i);
      mdj_src_t s;
      mdj_pcm_t *w = calloc(1, sizeof *w);
      if (!flat || !w || mdj_src_open(&s, path, MDJ_MP3_TRIM_NONE) || mdj_pcm_init(w, &s, 60, 20)) {
        CHECK(0, "%u Hz: the window", SR);
        free(flat);
        free(w);
        continue;
      }
      mdj_deck_t wd, fd;
      memset(&wd, 0, sizeof wd);
      memset(&fd, 0, sizeof fd);
      uint32_t S0 = SR * (ri < 3 ? 16 : 6); /* (10 s on from there the window has given up its oldest frames) */
      mdj_deck_init(&wd, NULL, FR, SR, g0);
      wd.clk.win = (struct mdj_pcm *)w;
      wd.clk.interp = 1;
      wd.vinyl = 0;
      mdj_clock_seek(&wd.clk, S0);
      mdj_deck_init(&fd, flat, FR, SR, g0);
      fd.clk.interp = 1;
      fd.vinyl = 0;
      mdj_clock_seek(&fd.clk, S0);
      static int16_t a1[PER * 2], a2[PER * 2];
      int diff = 0, holds = 1;
      /* (standing on the cue point there: silent; the window pulled to it and filled, as the decoder thread does after
       * a load) */
      mdj_deck_render(&wd, a1, PER);
      mdj_deck_render(&fd, a2, PER);
      pump(w, 1200);
      /* (10 s played) */
      wd.clk.playing = fd.clk.playing = 1;
      for (int p = 0; p < 1723; p++) {
        mdj_deck_render(&wd, a1, PER);
        mdj_deck_render(&fd, a2, PER);
        if (memcmp(a1, a2, sizeof a1))
          diff++;
        pump(w, 4);
      }
      uint32_t P = mdj_pos(&wd);
      mdj_play_pause(&wd);
      mdj_play_pause(&fd);
      int und = w->underruns;
      uint32_t top = 0;
      for (int p = 0; p < 520; p++) {
        mdj_deck_render(&wd, a1, PER);
        mdj_deck_render(&fd, a2, PER);
        if (memcmp(a1, a2, sizeof a1))
          diff++;
        pump(w, 4);
        if (!mdj_pcm_has(w, P - L - 8, L + 18))
          holds = 0;
      }
      top = w->base + w->len;
      CHECK(
          !diff && holds && !wd.stut_miss && w->underruns == und && mdj_pos(&wd) == P && w->base > 0,
          "%u Hz: paused at %.2f s after 10 s, the window's oldest frames given up (frames %u-%u held, the behind margin %.0f s) and [P - %u, P) (13/75 s) behind the playhead through 3 s of stutter (%s), nothing missed (%u), the output bit for bit the same deck's on the whole track in RAM (%d periods differ), no underrun",
          SR, (double)P / SR, w->base, top - 1, (double)w->keep_behind / SR, L, holds ? "yes" : "NO", wd.stut_miss,
          diff);
      /* a far jump while playing, then a pause at once: the slice not decoded yet */
      uint32_t J = SR;
      mdj_play_pause(&wd); /* (1 s in: under the window, which holds from 6 s or later) */
      mdj_deck_search(&wd, J);
      mdj_deck_render(&wd, a1, PER);
      pump(w, 2);
      mdj_deck_render(&wd, a1, PER);
      uint32_t Q = mdj_pos(&wd);
      int64_t Qx = wd.clk.pos;
      mdj_play_pause(&wd);
      uint32_t m0 = wd.stut_miss;
      int u0 = w->underruns, rc0 = (int)w->recentres, sr = 0;
      for (int p = 0; p < 8; p++) {
        mdj_deck_render(&wd, a1, PER);
        if (w->seek_req)
          sr = 1;
      }
      uint32_t m1 = wd.stut_miss;
      int u1 = w->underruns, rc1 = (int)w->recentres;
      pump(w, 400);
      for (int p = 0; p < 40; p++) {
        mdj_deck_render(&wd, a1, PER);
        pump(w, 3);
      }
      uint32_t m2 = wd.stut_miss;
      /* (both paused at Q afresh: the zero, then the passes, in step) */
      mdj_play_pause(&wd);
      mdj_play_pause(&wd);
      fd.clk.pos = Qx;
      fd.clk.playing = 0;
      fd.stut = 0;
      mdj_play_pause(&fd);
      mdj_play_pause(&fd);
      int d2 = 0;
      for (int p = 0; p < 200; p++) {
        mdj_deck_render(&wd, a1, PER);
        mdj_deck_render(&fd, a2, PER);
        if (memcmp(a1, a2, sizeof a1))
          d2++;
        pump(w, 3);
      }
      CHECK(
          m1 > m0 && u1 == u0 && !sr && rc1 == rc0 && wd.stut_miss == m2 && m2 == m1 && !d2,
          "%u Hz, a far jump to %.2f s and a pause at once: the slice not decoded yet, %u frames of it zero, no underrun, no seek asked (re-centres %d, %d); once the decoder filled behind, nothing missed and the output the whole track's in RAM (%d periods differ)",
          SR, (double)Q / SR, m1 - m0, rc0, rc1, d2);
      mdj_deck_free(&wd);
      mdj_deck_free(&fd);
      mdj_pcm_free(w);
      mdj_src_close(&s);
      free(w);
      free(flat);
      remove(path);
    }
  }

  printf(
      "[14] a fast jog forward while looping (6g's fix round, MORE.md §2): the read point at normal speed, 40 blocks on when 60 behind; slow and back as before\n");
  {
    /* (the output read back frame by frame: the ramp names each; P during each period from pp) between two frames only
     * +1 (on), a jump of 40 blocks (+1 + 11760), or a new pass (P less the slice, the frame before it P - 1 or past P);
     * a jump must come at a block's start (the frame it would have played P less a whole number of 294-frame blocks) 60
     * blocks or more behind P */
    static const struct {
      int counts;
      uint32_t np;
      const char *what;
    } T[4] = {{3840, 34, "a turn in 0.2 s (9x)"},
              {19200, 172, "five turns in 1 s (9x)"},
              {1920, 344, "half a turn in 2 s (0.45x)"},
              {-3840, 34, "a turn back in 0.2 s"}};

    for (int t = 0; t < 4; t++) {
      fresh(&d, src, F, RATE, P0, 1);
      uint32_t P = play_pause(&d, 40);
      perp(&d, 30);
      uint32_t a = on;
      jogturn(&d, T[t].counts, T[t].np, 0);
      uint32_t e = on, P1 = mdj_pos(&d);
      perp(&d, 220);
      int bad = 0, zero = 0, jumps = 0, restarts = 0;
      uint32_t lagmin = 1u << 30, lagmax = 0, back = 0, end_on = 0;
      for (uint32_t i = a + 1; i < on; i++) {
        if (is_zero(ob, i)) {
          zero++;
          continue;
        }
        uint32_t Pi = pp[i / PER];
        int64_t x = (int64_t)ramp_at(ob, i), y = (int64_t)ramp_at(ob, i - 1);
        if (x == (int64_t)Pi - L44 && y >= (int64_t)Pi - 1) {
          restarts++;
          if (i >= e && !end_on)
            end_on = i;
          continue;
        }
        if (x == y + 1)
          continue;
        if (x == y + 1 + 40 * 294) {
          int64_t g = (int64_t)Pi - (y + 1);
          jumps++;
          if (g % 294)
            bad++;
          else {
            uint32_t lg = (uint32_t)(g / 294);
            if (lg < 60)
              bad++;
            if (lg < lagmin)
              lagmin = lg;
            if (lg > lagmax)
              lagmax = lg;
          }
          continue;
        }
        bad++;
      }
      /* (a block's start still 60 behind: no jump taken) */
      for (uint32_t i = a; i < on; i++) {
        if (is_zero(ob, i))
          continue;
        int64_t x = (int64_t)ramp_at(ob, i), g = (int64_t)pp[i / PER] - x;
        if (g > 0 && g % 294 == 0 && g / 294 >= 60 && !(i > a && (int64_t)ramp_at(ob, i - 1) == x - 1 - 40 * 294))
          back++;
      }
      uint32_t steps = (uint32_t)((T[t].counts < 0 ? -T[t].counts : T[t].counts) * 270 / 3840);
      int64_t want = T[t].counts < 0 ? (int64_t)P - (int64_t)steps * 294 : (int64_t)P + (int64_t)steps * 294;
      int tail = end_on && passes(src, end_on, P1, L44, on) >= (on - end_on) / L44 && (on - end_on) / L44 >= 4;
      if (t < 2)
        CHECK(
            P1 == want && !zero && !bad && !back && jumps >= t * 25 + 3 && lagmin >= 60 && tail &&
                end_on - e <= 60 * 294 + 294,
            "%s: P where the counts put it (%+d frames: %u half-frame steps), every frame a copy of the track's, forwards at normal speed (no zero, no fade, no other seam), %d jumps of 40 blocks, each at a block's start %u-%u blocks behind P (no block begun 60 or more behind it without one), %d new passes; the jog stopped, it played on to P in %.0f ms (at most 60 blocks: 400) and looped [P - 7644, P) to the end",
            T[t].what, (int)(P1 - P), steps, jumps, lagmin, lagmax, restarts,
            end_on > e ? (end_on - e) * 1000.0 / RATE : -1.0);
      else
        CHECK(
            P1 == want && !zero && !bad && !jumps && restarts >= 10 && tail,
            "%s: P where the counts put it (%+d), no jump, %d passes each from the moving P less the slice, as before (MORE.md: the CDJ's too), then the loop at P",
            T[t].what, (int)(P1 - P), restarts);
    }
    /* a 48 kHz track: its blocks 1/150 s of the track too, 320 source frames, read at 1.0884 a frame through the sinc
     * (within 40 frames on this ramp, its left channel a full-scale sawtooth: the seams thousands apart, the jump
     * 12,800, not 11,760, and its lag in blocks of 320): two thirds of a turn in 0.13 s, the ramp's left channel not
     * wrapping on the way (paused at 271045 after 40 periods from 259900: the slice and the way within frames
     * 262144-327679) */
    {
      uint32_t F48 = 48000 * 20, P48 = 259900;
      int16_t *s48 = make_ramp(F48);
      const double sp = 48000.0 / 44100.0;
      fresh(&d, s48, F48, 48000, P48, 1);
      uint32_t P = play_pause(&d, 40);
      perp(&d, 30);
      uint32_t a = on;
      jogturn(&d, 2500, 22, 0);
      uint32_t e = on, P1 = mdj_pos(&d);
      perp(&d, 220);
      int bad = 0, jumps = 0, restarts = 0, nb = 0;
      uint32_t end_on = 0, lagmin = 1u << 30, lagmax = 0;
      for (uint32_t i = a + 1; i < on; i++) {
        double x = ramp_at(ob, i), y = ramp_at(ob, i - 1), dx = x - y, Pi = (double)pp[i / PER];
        if (is_zero(ob, i)) {
          bad++;
          continue;
        }
        if (fabs(dx - sp) <= 40)
          continue;
        if (fabs(dx - (40 * 320 + sp)) <= 40) {
          double g = Pi - (y + sp);
          uint32_t k = (uint32_t)((g + 40) / 320);
          jumps++;
          if (k < 60 || fabs(g - k * 320.0) > 40)
            nb++;
          if (k < lagmin)
            lagmin = k;
          if (k > lagmax)
            lagmax = k;
          continue;
        }
        if (fabs(x - (Pi - 8320)) <= 40) {
          restarts++;
          if (i >= e && !end_on)
            end_on = i;
          continue;
        }
        bad++;
      }
      int seams = 0, per_ok = 1;
      uint32_t last = 0;
      for (uint32_t i = end_on ? end_on + 1 : on; i < on; i++) {
        if (ramp_at(ob, i) < ramp_at(ob, i - 1) - 4000) {
          if (last && (i - last < 7643 || i - last > 7645))
            per_ok = 0;
          last = i;
          seams++;
        }
      }
      CHECK(
          P1 == P + 175 * 320 && !bad && !nb && jumps >= 2 && end_on && end_on - e <= (uint32_t)(61 * 320 / sp) + 300 &&
              seams >= 4 && per_ok,
          "a 48 kHz track, two thirds of a turn in 0.13 s: P 175 steps of 320 source frames on (%+d), every frame the track's at 1.0884 of its frames an output frame, %d jumps of 40 blocks of 320 (12,800 source frames) each at a block's start %u-%u blocks behind P, %d new passes; P reached %.0f ms after the jog, then a pass every 7644 output frames (8320 source frames)",
          (int)(P1 - P), jumps, lagmin, lagmax, restarts, end_on > e ? (end_on - e) * 1000.0 / RATE : -1.0);
      mdj_deck_free(&d);
      free(s48);
    }
  }

  mdj_deck_free(&d);
  free(src);
  if (fails)
    return verdict();
  printf("PASSED: 0 failure(s) (%d checks)\n", oks); /* verify.sh asks for their number, too */
  return 0;
}
