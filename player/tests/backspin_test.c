/* backspin_test — the CDJ-2000NXS2's VINYL rule around the hand and its ramps in the deck (test player 6c;
 * src/dj/mdj_deck.h: mdj_jog, mdj_vinyl_let_go, mdj_coast_check, mdj_vinyl_start, the touch's brake in mdj_jog_apply;
 * DECISIONS Q177, Q178, W46; FINDINGS Addendum 80 §4 here; the rule as the main tree's Addendum 70 measured it,
 * work/cdj_backspin/REPORT.md's "The rule"). No hardware: the platter's angle as a function of time, its counts as the
 * MDJ-900's driver gives them (3840 a turn, summed every 6 ms), a read every 1 ms through the reader's own feeds
 * (mdj_reader.h: the jog model every 4 ms and at a touch change, the nudge and the platter's meter every read), the
 * deck rendered in 256-frame blocks; positions from the deck's clock, in milliseconds of track (44.1 kHz). The rule's
 * figures are written here from the measurement, not taken from the header: 11 degrees a second (the CDJ's pct 6) and
 * the tempo the coast's thresholds; the ramps straight lines in speed, a full swing between 0 and the tempo in the time
 * at any tempo, a part of it that share.
 *   [1] the let-go: turning back at 12 degrees a second a coast, at 10 not (the start from its speed, 0.05x); forward
 *       at 1.10x a coast, at 0.90x play at once, also at +6 % (1.07x a coast, 1.05x play at once); still: the start
 *       from 0 (the threshold itself: let go while the meter reads 6 %, a count back every 8 ms, a coast; 5 %, every 9
 *       ms, none — the driver's 6 ms sample makes a steady turn read 5, 7 or 8 near it, so the steady turns above
 *       cannot tell 6 from 7)
 *   [2] the coast follows the platter as under the hand (a backspin at -2x for 0.6 s takes the track back 1.2 s), until
 *       it turns back slower than 11 degrees a second: then the start, forward, from about that speed (0.05x), up to
 *       the tempo at the start's rate; a forward spin's ends at the tempo, playing on at once; a platter stopped dead
 *       at -1x: the start from 1x, the tempo, at once; at +50 % from the size of its last speed as a share of the tempo
 *       (0.9x, the meter taking in the stop's partial sample: 0.6 of the tempo), the rest of the swing in that share of
 *       the knob's time; a coast whose reads stop (a stalled reader) ends 120 ms after its last read, playing on
 *   [3] the ramps: a start from 0 takes the knob's time to the tempo and covers half of it, at 0 % and at +50 % (WIDE);
 *       one from half the tempo half the time; the brake the same down
 *   [4] the touch: a hand resting on a playing deck brakes it at the brake's rate and the deck then stands; on a
 *       starting deck from where the start got to; let go before it stood, the start from where the brake got to; the
 *       platter turned under the hand: the scratch, and a still hand then stops it at once (no brake after a scratch)
 *   [5] PLAY/PAUSE in VINYL mode brake and start at the knob's rates; CDJ mode unchanged: PLAY/PAUSE at once, a touch
 *       does nothing (the jog only nudges: the same push moves the track as without the touch), no coast after a
 *       backspin's counts
 *   [6] VINYL SPEED ADJUST: on TOUCH (vsa_mode 1) the let-go plays at once; on RELEASE (2) a resting hand stops the
 *       track at once
 *   [7] PAUSE during a coast pauses at once
 * Since 6c's follow-up (FINDINGS Addendum 80 §10):
 *   [8] VINYL switched off (mdj_vinyl_set, as the VINYL key and a settings push do it) ends what only VINYL mode runs:
 *       during a backspin's coast the coast ends at once and CDJ mode never runs VINYL's start ramp as the platter
 *       slows (the independent check's medium: set straight, the coast went on and its end ran the start, the deck down
 *       to 0.08x); during a start ramp the tempo at once; during PAUSE's brake paused at once; during the touch's brake
 *       the tempo at once
 *   [9] a hand resting on the platter during PAUSE's brake: the brake goes on from the ramp's speed at the brake's rate
 *       (not a stop at once), and let go the deck stays paused, still (as cdjbackspin.py: before, the track moved again
 *       at the ramp's speed); held until the brake has run out, the deck stands paused under the hand; a turn under it
 *       is the scratch, and the let-go leaves it paused; and PAUSE under a hand resting on a playing deck that earlier
 *       coasted or was scratched: the deck stands (6c as built cleared the touch's brake at the pause, and the
 *       scratch's stale state pulled the paused deck 0.25-0.78 s back under the still hand)
 *   [10] the CDJ's follow limit, 7.99x (REPORT.md: f = sign(s) min(pct, 799) / 100): a backspin at 10x under the hand
 *        takes the track back
 *       at 7.99x, and let go still turning at 10x the coast follows at 7.99x too, the speed the same either side of the
 *       let-go; at 7.5x the track follows 1:1 as before; a flick at 10x goes back the platter's turn with every part
 *       over 7.99x at 7.99x, one at 6.75x 1:1
 * usage: backspin_test   (no arguments; exit 0 = PASSED) */
#include "dj/mdj_deck.h"
#include "dj/mdj_reader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "check.h"
#define RATE 44100
#define CPT  3840
static int16_t *g_src;
static uint32_t g_F;

typedef struct {
  mdj_deck_t *d;
  mdj_rd_t r;
  int64_t t;
  double ang;
  int32_t done;
  uint64_t fr;
} h_t;

/* a deck at 30 s of a silent 60 s track, playing, VINYL; the ramps' times in ms */
static h_t *h_new(int vinyl, int brake_ms, int start_ms, double tempo_pct) {
  h_t *h = calloc(1, sizeof *h);
  mdj_grid_t g = {0, 0};
  h->d = calloc(1, sizeof *h->d);
  mdj_deck_init(h->d, g_src, g_F, RATE, g);
  mdj_deck_t *d = h->d;
  d->ticks_per_rev = CPT;
  d->vinyl = vinyl;
  d->quantize = 0;
  d->brake_frames = brake_ms * RATE / 1000;
  d->start_frames = start_ms * RATE / 1000;
  d->clk.pitch_q16 = (int32_t)lround(65536.0 * (1.0 + tempo_pct / 100.0));
  mdj_clock_update_rate(&d->clk);
  mdj_clock_seek(&d->clk, 30 * RATE);
  d->clk.playing = 1;
  mdj_rd_init(&h->r);
  return h;
}

static void h_free(h_t *h) {
  mdj_deck_free(h->d);
  free(h->d);
  free(h);
}

/* one millisecond: the platter turned dps degrees a second during it, the touch line `touch`; the read (its count the
 * driver's at every 6 ms), fed as the reader feeds it, and the deck rendered up to now */
static void h_ms(h_t *h, double dps, int touch) {
  static int16_t b[256 * 2];
  h->ang += dps / 1000.0;
  h->t += 1000;
  int32_t c = 0;
  if (h->t % 6000 == 0) {
    double q = h->ang * CPT / 360.0;
    int32_t at = (int32_t)(q >= 0 ? floor(q) : -floor(-q));
    c = at - h->done;
    h->done = at;
  }
  int16_t fd;
  uint32_t fdt;
  int ft;
  if (mdj_rd_jog(&h->r, c, 1000, touch, h->d->touched, 1, &fd, &fdt, &ft))
    mdj_jog(h->d, fd, fdt, ft);
  int32_t nc;
  int64_t ndt;
  if (mdj_rd_nudge(&h->r, c, 1000, 1, &nc, &ndt))
    mdj_deck_nudge_read(h->d, nc, ndt);
  while ((int64_t)(h->fr * 1000000 / RATE) < h->t) {
    mdj_deck_render(h->d, b, 256);
    h->fr += 256;
  }
}

static void h_run(h_t *h, int ms, double dps, int touch) {
  for (int i = 0; i < ms; i++)
    h_ms(h, dps, touch);
}

/* render only, no read at all (a stalled reader; the sim's sparse JOG events) */
static void h_quiet(h_t *h, int ms) {
  static int16_t b[256 * 2];
  h->t += (int64_t)ms * 1000;
  while ((int64_t)(h->fr * 1000000 / RATE) < h->t) {
    mdj_deck_render(h->d, b, 256);
    h->fr += 256;
  }
}

/* one millisecond with the read's count given (no platter model): the feeds as h_ms's */
static void h_cnt(h_t *h, int32_t c, int touch) {
  static int16_t b[256 * 2];
  h->t += 1000;
  int16_t fd;
  uint32_t fdt;
  int ft;
  if (mdj_rd_jog(&h->r, c, 1000, touch, h->d->touched, 1, &fd, &fdt, &ft))
    mdj_jog(h->d, fd, fdt, ft);
  int32_t nc;
  int64_t ndt;
  if (mdj_rd_nudge(&h->r, c, 1000, 1, &nc, &ndt))
    mdj_deck_nudge_read(h->d, nc, ndt);
  while ((int64_t)(h->fr * 1000000 / RATE) < h->t) {
    mdj_deck_render(h->d, b, 256);
    h->fr += 256;
  }
}

static double pos_ms(const h_t *h) {
  return (double)(h->d->clk.pos >> 16) / 65536.0 * 1000.0 / RATE;
}

/* the deck's speed now, x nominal: the clock's rate without the source's rate (44.1 kHz here: 1) */
static double speed(const h_t *h) {
  return (double)h->d->clk.rate_q32 / 4294967296.0;
}

int main(void) {
  setvbuf(stdout, 0, _IOLBF, 0);
  g_F = RATE * 60;
  g_src = calloc((size_t)g_F * 2, sizeof *g_src);
  printf("[1] the let-go\n");
  {
    static const struct {
      double dps;
      int coast;
      const char *what;
    } L[] = {{-12, -1, "back at 12 degrees a second: a coast"},
             {-10, 0, "back at 10: no coast"},
             {220, 1, "forward at 1.10x: a coast"},
             {180, 0, "forward at 0.90x: no coast"}};

    int ok = 1;
    double s10 = -1, s90 = -1;
    for (unsigned i = 0; i < sizeof L / sizeof *L; i++) {
      h_t *h = h_new(1, 0, 330, 0);
      h_run(h, 200, 0, 0);
      h_run(h, 300, L[i].dps, 1);
      h_ms(h, L[i].dps, 0);
      if (h->d->coast != L[i].coast) {
        ok = 0;
        printf("  (%s: coast %d)\n", L[i].what, h->d->coast);
      }
      if (i == 1)
        s10 = h->d->ramp_dir == 1 ? h->d->ramp_q16 / 65536.0 : -1;
      if (i == 3)
        s90 = h->d->ramp_dir == 0 && h->d->ramp_q16 == 65536 ? 1 : 0;
      h_free(h);
    }
    CHECK(
        ok,
        "let go turning back at 12 degrees a second a coast, at 10 none; forward at 1.10x (220 degrees a second) a coast, at 0.90x none");
    CHECK(
        fabs(s10 - 0.05) < 0.011 && s90 == 1,
        "let go back at 10 degrees a second: the start from its speed's size (%.3f of the tempo, 0.05); forward at 0.90x: playing on at once",
        s10);
    h_t *a = h_new(1, 0, 330, 6), *b = h_new(1, 0, 330, 6);
    h_run(a, 200, 0, 0);
    h_run(b, 200, 0, 0);
    h_run(a, 300, 214, 1);
    h_ms(a, 214, 0);
    h_run(b, 300, 210, 1);
    h_ms(b, 210, 0);
    CHECK(
        a->d->coast == 1 && b->d->coast == 0 && b->d->ramp_dir == 0,
        "at +6 %%: forward at 1.07x a coast (%d), at 1.05x playing on at once (%d) — faster than the tempo, not than nominal speed",
        a->d->coast, b->d->coast);
    h_free(a);
    h_free(b);
    {
      /* the threshold itself: a count back every 8 ms is 11.7 degrees a second, the CDJ's 6 %; every 9 ms 10.4, 5 % */
      int co[2];
      int32_t pc[2];
      for (int k = 0; k < 2; k++) {
        h_t *e = h_new(1, 0, 330, 0);
        h_run(e, 200, 0, 0);
        for (int t = 1; t <= 300; t++)
          h_cnt(e, t % (8 + k) == 0 ? -1 : 0, 1);
        int64_t w;
        int mv;
        pc[k] = mdj_plat_look(e->d, &w, &mv);
        h_cnt(e, 0, 0);
        co[k] = e->d->coast;
        h_free(e);
      }
      CHECK(
          pc[0] == 6 && co[0] == -1 && pc[1] == 5 && co[1] == 0,
          "let go while the platter's meter reads the threshold: a count back every 8 ms (11.7 degrees a second, %d %%) a coast (%d), every 9 ms (10.4, %d %%) none (%d)",
          pc[0], co[0], pc[1], co[1]);
    }
    h_t *c = h_new(1, 0, 330, 0);
    h_run(c, 200, 0, 0);
    h_run(c, 100, 300, 1);
    h_run(c, 200, 0, 1);
    h_ms(c, 0, 0);
    CHECK(c->d->coast == 0 && c->d->ramp_dir == 1 && c->d->ramp_q16 < 700,
          "let go of a still platter after a scratch: the start from 0 (%.3f)", c->d->ramp_q16 / 65536.0);
    h_free(c);
  }

  printf("[2] the coast\n");
  {
    h_t *h = h_new(1, 0, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, -400, 1);
    double p0 = pos_ms(h);
    h_run(h, 600, -400, 0);
    double back = pos_ms(h) - p0;
    int coasted = h->d->coast == -1;
    CHECK(
        coasted && fabs(back + 1200) < 25,
        "a backspin let go at -2x and turning on: the track follows it back, %.0f ms in 0.6 s (-1200: 1:1 with the platter, as under the hand)",
        back);
    /* it slows evenly from -2x (400 degrees a second) to a stop in 1 s: below 11 degrees a second 27.5 ms before the
     * stop */
    int64_t t_end = -1;
    double v_start = -1;
    for (int i = 0; i < 1000; i++) {
      double v = -400 + 0.4 * i;
      h_ms(h, v, 0);
      if (t_end < 0 && h->d->coast == 0) {
        t_end = i;
        v_start = h->d->ramp_q16 / 65536.0;
      }
    }
    CHECK(
        t_end >= 972 - 35 && t_end <= 972 + 35 && v_start > 0.02 && v_start < 0.09 && h->d->ramp_dir == 1,
        "slowing evenly to a stop in 1 s, the coast ends at %lld ms (it crosses 11 degrees a second at 972: within 35 ms) and the start begins forward from %.3fx (about 0.05)",
        (long long)t_end, v_start);
    double q0 = pos_ms(h), v0 = h->d->ramp_q16 / 65536.0;
    h_run(h, 400, 0, 0);
    double q1 = pos_ms(h), want = 400 - 330 * (1 - v0) * (1 - v0) / 2;
    CHECK(
        h->d->ramp_dir == 0 && fabs((q1 - q0) - want) < 6,
        "then up to the tempo at the start's rate, 330 ms for the whole swing: %.1f ms of track in the next 0.4 s from %.3fx (%.1f)",
        q1 - q0, v0, want);
    h_free(h);
    h = h_new(1, 0, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, 500, 1);
    h_ms(h, 500, 0);
    int fw = h->d->coast == 1;
    int64_t tf = -1;
    /* 2.5x slowing to 0.5x */
    for (int i = 0; i < 1500; i++) {
      h_ms(h, 500 - 0.4 * i, 0);
      if (tf < 0 && h->d->coast == 0)
        tf = i;
    }
    CHECK(
        fw && tf >= 740 && tf <= 790 && h->d->ramp_dir == 0,
        "a forward spin at 2.5x let go: a coast, until it slows to the tempo (200 degrees a second at 750 ms: it ended at %lld), then playing on at once",
        (long long)tf);
    h_free(h);
    h = h_new(1, 0, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, -200, 1);
    h_run(h, 100, -200, 0);
    int c1 = h->d->coast == -1;
    h_run(h, 200, 0, 0);
    CHECK(
        c1 && h->d->coast == 0 && h->d->ramp_dir == 0 && fabs(speed(h) - 1.0) < 0.01,
        "a backspin at -1x stopped dead: the start from the size of the speed it followed, 1x, the tempo: playing at once (%.3fx)",
        speed(h));
    h_free(h);
    /* at +50 % (WIDE) the same: 1x is two thirds of the tempo, so the start runs from there, the rest of the swing in a
     * third of the knob's time. (The platter's meter takes in the stop's last 6 ms sample, two thirds of a full one
     * here: its last speed reads 0.9x, where the CDJ's pulse period keeps 1x — the start a tenth lower after a dead
     * stop, FINDINGS Addendum 80 §4) */
    h = h_new(1, 0, 330, 50);
    h_run(h, 200, 0, 0);
    h_run(h, 100, -200, 1);
    h_run(h, 100, -200, 0);
    int c2 = h->d->coast == -1;
    int te = -1;
    double r0 = -1;
    for (int i = 0; i < 100 && te < 0; i++) {
      h_ms(h, 0, 0);
      if (h->d->coast == 0) {
        te = i;
        r0 = h->d->ramp_dir == 1 ? h->d->ramp_q16 / 65536.0 : -1;
      }
    }
    h_run(h, 150, 0, 0);
    CHECK(
        c2 && te >= 0 && r0 * 1.5 > 0.82 && r0 * 1.5 < 1.02 && h->d->ramp_dir == 0 && fabs(speed(h) - 1.5) < 0.01,
        "at +50 %%: a backspin at -1x stopped dead starts from the size of its last speed, %.3fx (0.85-1x: %.3f of the tempo, not that share of nominal speed), and is at the tempo, %.3fx, 150 ms later (the rest of the swing in its share of 330 ms)",
        r0 * 1.5, r0, speed(h));
    h_free(h);
    /* the reads stop during a coast (a stalled reader): no read for 120 ms of output is the counter standing — the
     * coast ends, as the CDJ's block would end it at the latest, and the deck plays forward (it went on following the
     * platter's last speed before: the soak's underruns) */
    h = h_new(1, 0, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, -400, 1);
    h_ms(h, -400, 0);
    int c3 = h->d->coast == -1;
    h_quiet(h, 100);
    int still = h->d->coast == -1;
    h_quiet(h, 30);
    double p1 = pos_ms(h);
    h_quiet(h, 100);
    double v = (pos_ms(h) - p1) / 100.0;
    CHECK(
        c3 && still && h->d->coast == 0 && h->d->clk.playing && fabs(v - 1.0) < 0.05,
        "a coast whose reads stop: it goes on for 100 ms, and has ended by 130 ms, the deck playing forward (the track %.1f ms on in the next 100 ms) — no read for 120 ms is the counter standing",
        v * 100.0);
    h_free(h);
  }

  printf("[3] the ramps: straight lines in speed\n");
  {
    double cov[2], tm[2];
    static const double TP[2] = {0, 50};
    for (int k = 0; k < 2; k++) {
      /* the hand rested with no brake: the start from 0 */
      h_t *h = h_new(1, 0, 1411, TP[k]);
      h_run(h, 200, 0, 0);
      h_run(h, 200, 0, 1);
      h_ms(h, 0, 0);
      double p0 = pos_ms(h);
      int i = 0;
      while (h->d->ramp_dir && i < 3000) {
        h_ms(h, 0, 0);
        i++;
      }
      tm[k] = i;
      cov[k] = (pos_ms(h) - p0) / (1 + TP[k] / 100);
      h_free(h);
    }
    CHECK(
        fabs(tm[0] - 1411) < 8 && fabs(tm[1] - 1411) < 8 && fabs(cov[0] - 1411 / 2.0) < 8 &&
            fabs(cov[1] - 1411 / 2.0) < 8,
        "a start from 0 at 1,411 ms: %.0f ms to the tempo at 0 %% and %.0f at +50 %%, covering half of it (%.0f and %.0f ms of track at the tempo's speed)",
        tm[0], tm[1], cov[0], cov[1]);
    h_t *h = h_new(1, 1411, 1411, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 705, 0, 1);
    double sp = speed(h);
    h_ms(h, 0, 0);
    int i = 0;
    while (h->d->ramp_dir && i < 3000) {
      h_ms(h, 0, 0);
      i++;
    }
    CHECK(
        fabs(sp - 0.5) < 0.01 && fabs(i - (1 - sp) * 1411) < 8,
        "a hand resting 705 ms on the deck at 1,411 ms: half the tempo (%.3fx), and let go the start from there takes that share of the time (%d ms, %.0f)",
        sp, i, (1 - sp) * 1411);
    h_free(h);
  }

  printf("[4] the touch\n");
  {
    h_t *h = h_new(1, 330, 330, 0);
    h_run(h, 200, 0, 0);
    double p0 = pos_ms(h);
    h_run(h, 600, 0, 1);
    double p1 = pos_ms(h);
    CHECK(
        fabs((p1 - p0) - 165) < 6 && speed(h) == 0 && h->d->clk.playing,
        "a hand resting on the playing deck at 330 ms: the brake covers %.1f ms of track (165, half the time at the tempo) and the deck stands, still in play",
        p1 - p0);
    h_free(h);
    h = h_new(1, 330, 1411, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 400, 0, 1);
    h_ms(h, 0, 0);
    h_run(h, 705, 0, 0);
    double st = h->d->ramp_q16 / 65536.0;
    p0 = pos_ms(h);
    h_run(h, 600, 0, 1);
    p1 = pos_ms(h);
    CHECK(fabs(st - 0.5) < 0.01 && fabs((p1 - p0) - 0.5 * 0.5 * 330 / 2) < 5,
          "on a deck starting at half the tempo (%.3f): the brake from there, %.1f ms of track (41, the swing's share)",
          st, p1 - p0);
    h_free(h);
    h = h_new(1, 330, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 165, 0, 1);
    double sp = speed(h);
    h_ms(h, 0, 0);
    double s0 = h->d->ramp_q16 / 65536.0;
    CHECK(fabs(sp - 0.5) < 0.02 && fabs(s0 - sp) < 0.025 && h->d->ramp_dir == 1,
          "let go halfway through the brake (%.3fx): the start from there (%.3f, a block of its ramp after)", sp, s0);
    h_free(h);
    h = h_new(1, 1411, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 120, -300, 1);
    int scr = h->d->tb == 0;
    h_run(h, 100, 0, 1);
    double sp2 = speed(h);
    p0 = pos_ms(h);
    h_run(h, 300, 0, 1);
    p1 = pos_ms(h);
    CHECK(
        scr && fabs(sp2) < 0.05 && fabs(p1 - p0) < 3,
        "the platter turned under the hand: the scratch; held still after it the track stands as the scratch stands it (%.3fx 0.1 s after, %.1f ms of track in the 0.3 s after that), no 1,411 ms brake after a scratch (it would cover 700 ms)",
        sp2, p1 - p0);
    h_free(h);
  }

  printf("[5] PLAY/PAUSE, and CDJ mode\n");
  {
    h_t *h = h_new(1, 330, 1411, 0);
    h_run(h, 200, 0, 0);
    double p0 = pos_ms(h);
    mdj_play_pause(h->d);
    h_run(h, 600, 0, 0);
    double p1 = pos_ms(h);
    int paused = !h->d->clk.playing;
    mdj_play_pause(h->d);
    int i = 0;
    while (h->d->ramp_dir && i < 3000) {
      h_ms(h, 0, 0);
      i++;
    }
    CHECK(paused && fabs((p1 - p0) - 165) < 6 && abs(i - 1411) < 8,
          "VINYL: PAUSE brakes at 330 ms (%.1f ms of track, 165), PLAY starts at 1,411 (%d ms)", p1 - p0, i);
    h_free(h);
    h = h_new(0, 330, 1411, 0);
    h_run(h, 200, 0, 0);
    p0 = pos_ms(h);
    mdj_play_pause(h->d);
    h_run(h, 100, 0, 0);
    p1 = pos_ms(h);
    int cp = h->d->clk.playing;
    mdj_play_pause(h->d);
    h_run(h, 100, 0, 0);
    CHECK(!cp && fabs(p1 - p0) < 7 && h->d->ramp_dir == 0 && fabs(speed(h) - 1) < 0.001,
          "CDJ mode: PAUSE at once (%.1f ms after it), PLAY at once: the knob's times unused", p1 - p0);
    h_free(h);
    double mv[2];
    for (int k = 0; k < 2; k++) {
      h = h_new(0, 330, 1411, 0);
      h_run(h, 200, 0, 0);
      p0 = pos_ms(h);
      h_run(h, 500, 0, k);
      h_run(h, 400, 270, k);
      h_run(h, 300, 0, k);
      mv[k] = pos_ms(h) - p0;
      if (k)
        i = h->d->tb || h->d->coast;
      h_free(h);
    }
    CHECK(
        fabs(mv[0] - mv[1]) < 0.5 && !i,
        "CDJ mode: a hand resting then pushing does nothing but the nudge — the track moved %.1f ms, as without the touch (%.1f): no brake, no scratch",
        mv[1], mv[0]);
    h = h_new(0, 330, 1411, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 200, -1200, 1);
    h_ms(h, -1200, 0);
    i = h->d->coast;
    h_run(h, 300, -1200, 0);
    CHECK(i == 0 && h->d->coast == 0 && speed(h) > 0.5,
          "CDJ mode: a backspin's counts let go: no coast, the deck forward at %.2fx (the nudge's clamp: 0.58x)",
          speed(h));
    h_free(h);
  }

  printf("[6] VINYL SPEED ADJUST\n");
  {
    h_t *h = h_new(1, 330, 330, 0);
    h->d->vsa_mode = 1;
    h_run(h, 200, 0, 0);
    h_run(h, 600, 0, 1);
    double sp = speed(h);
    h_run(h, 10, 0, 0);
    CHECK(sp == 0 && h->d->ramp_dir == 0 && fabs(speed(h) - 1) < 0.001,
          "on TOUCH: the resting hand braked to a stand, and the let-go plays at once (%.3fx)", speed(h));
    h_free(h);
    h = h_new(1, 330, 330, 0);
    h->d->vsa_mode = 2;
    h_run(h, 200, 0, 0);
    double p0 = pos_ms(h);
    h_run(h, 300, 0, 1);
    double p1 = pos_ms(h);
    h_ms(h, 0, 0);
    CHECK(
        fabs(p1 - p0) < 7 && h->d->ramp_dir == 1,
        "on RELEASE: the resting hand stops the track at once (%.1f ms after the touch), and the let-go starts at its rate",
        p1 - p0);
    h_free(h);
  }

  printf("[7] PAUSE during a coast\n");
  {
    h_t *h = h_new(1, 330, 330, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, -400, 1);
    h_run(h, 100, -400, 0);
    int c = h->d->coast;
    mdj_play_pause(h->d);
    double p0 = pos_ms(h);
    h_run(h, 300, 0, 0);
    CHECK(
        c == -1 && h->d->coast == 0 && !h->d->clk.playing && fabs(pos_ms(h) - p0) < 15,
        "PAUSE while the track follows a backspin at -2x (the platter then stopped): the coast over, paused at once — %.1f ms after it, the frame search's of the counts the driver still held (a coast on would be -600)",
        pos_ms(h) - p0);
    h_free(h);
  }

  printf("[8] VINYL switched off (the VINYL key, a settings push: mdj_vinyl_set)\n");
  {
    for (int mt = 0; mt < 2; mt++) {
      h_t *h = h_new(1, 1411, 1411, 0);
      mdj_master_tempo(h->d, mt);
      h_run(h, 200, 0, 0);
      h_run(h, 100, -400, 1);
      h_run(h, 100, -400, 0);
      int c0 = h->d->coast;
      mdj_vinyl_set(h->d, 0);
      int c1 = h->d->coast, ramp = 0;
      double lo = 9;
      for (int i = 0; i < 1500; i++) {
        double v = -400 + 0.4 * i;
        if (v > 0)
          v = 0;
        h_ms(h, v, 0);
        if (h->d->ramp_dir || h->d->coast)
          ramp = 1;
        if (i > 50 && speed(h) < lo)
          lo = speed(h);
      }
      CHECK(
          c0 == -1 && c1 == 0 && !ramp && lo > 0.55 && fabs(speed(h) - 1.0) < 0.001,
          "keylock %s: VINYL off during a backspin's coast at -2x: the coast over at once (%d), and as the platter slows to a stop in CDJ mode no coast and no start ramp, the clock at %.3fx at the slowest (the nudge of the backward turn, at most its 42 %% clamp; before, VINYL's start from 0.08x), %.3fx after",
          mt ? "on" : "off", c1, lo, speed(h));
      h_free(h);
    }
    h_t *h = h_new(1, 1411, 1411, 0);
    h_run(h, 200, 0, 0);
    mdj_play_pause(h->d);
    h_run(h, 1500, 0, 0);
    mdj_play_pause(h->d);
    h_run(h, 300, 0, 0);
    int r1 = h->d->ramp_dir;
    double s1 = speed(h);
    mdj_vinyl_set(h->d, 0);
    h_run(h, 10, 0, 0);
    double s2 = speed(h);
    int r2 = h->d->ramp_dir;
    mdj_vinyl_set(h->d, 1);
    h_free(h);
    h = h_new(1, 1411, 1411, 0);
    h_run(h, 200, 0, 0);
    mdj_play_pause(h->d);
    h_run(h, 300, 0, 0);
    int r3 = h->d->ramp_dir, p3 = h->d->clk.playing;
    mdj_vinyl_set(h->d, 0);
    double q0 = pos_ms(h);
    h_run(h, 300, 0, 0);
    int p4 = h->d->clk.playing;
    double mv = pos_ms(h) - q0;
    h_free(h);
    CHECK(
        r1 == 1 && s1 < 0.5 && r2 == 0 && fabs(s2 - 1.0) < 0.001 && r3 == -1 && p3 && !p4 && fabs(mv) < 1,
        "during PLAY's start ramp (at %.2fx): the tempo at once (%.3fx); during PAUSE's brake: paused at once (the track %.1f ms on in the next 0.3 s)",
        s1, s2, mv);
    h = h_new(1, 1411, 1411, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 300, 0, 1);
    int t1 = h->d->tb;
    double s3 = speed(h);
    mdj_vinyl_set(h->d, 0);
    h_run(h, 20, 0, 1);
    CHECK(
        t1 && s3 < 0.9 && !h->d->tb && fabs(speed(h) - 1.0) < 0.001,
        "during the touch's brake (the hand resting, at %.2fx): the brake over, the tempo at once (%.3fx): in CDJ mode a touch does nothing",
        s3, speed(h));
    h_free(h);
  }

  printf(
      "[9] a hand on the platter during PAUSE's brake (1,411 ms; cdjbackspin.py: the brake goes on, let go the deck stays paused)\n");
  {
    h_t *h = h_new(1, 1411, 1411, 0);
    h_run(h, 200, 0, 0);
    mdj_play_pause(h->d);
    h_run(h, 300, 0, 0);
    double s0 = speed(h);
    h_run(h, 50, 0, 1);
    double s1 = speed(h);
    h_run(h, 250, 0, 1);
    double s2 = speed(h);
    h_run(h, 300, 0, 1);
    double s3 = speed(h);
    h_ms(h, 0, 0);
    int p = h->d->clk.playing;
    double q0 = pos_ms(h);
    h_run(h, 500, 0, 0);
    double want1 = s0 - 50.0 / 1411, want2 = s0 - 300.0 / 1411, want3 = s0 - 600.0 / 1411;
    CHECK(
        fabs(s1 - want1) < 0.02 && fabs(s2 - want2) < 0.02 && fabs(s3 - want3) < 0.02 && !p && fabs(pos_ms(h) - q0) < 1,
        "PAUSE, the hand on it 0.3 s later at %.3fx: 50, 300 and 600 ms on %.3fx, %.3fx, %.3fx (the brake's line from there: %.3f, %.3f, %.3f; before, 0 at once); let go: paused, the track %.1f ms on in the next 0.5 s (before, it moved again at the ramp's speed)",
        s0, s1, s2, s3, want1, want2, want3, pos_ms(h) - q0);
    h_free(h);
    h = h_new(1, 1411, 1411, 0);
    h_run(h, 200, 0, 0);
    mdj_play_pause(h->d);
    h_run(h, 300, 0, 0);
    h_run(h, 1500, 0, 1);
    int p1 = h->d->clk.playing;
    q0 = pos_ms(h);
    h_run(h, 300, 0, 1);
    double mv = pos_ms(h) - q0;
    h_run(h, 100, 300, 1);
    double sc = pos_ms(h) - q0 - mv;
    h_ms(h, 0, 0);
    h_run(h, 100, 0, 0);
    int p2 = h->d->clk.playing;
    double q1 = pos_ms(h);
    h_run(h, 300, 0, 0);
    CHECK(
        !p1 && fabs(mv) < 1 && sc > 120 && !p2 && fabs(pos_ms(h) - q1) < 1,
        "held until the brake has run out: paused, the deck still under the resting hand (%.1f ms in 0.3 s); a turn forward at 1.5x for 0.1 s scratches it (%.0f ms of track), let go it stays paused (%.1f ms in 0.3 s)",
        mv, sc, pos_ms(h) - q1);
    h_free(h);
    double m3[2];
    for (int k = 0; k < 2; k++) {
      h = h_new(1, 330, 330, 0);
      h_run(h, 200, 0, 0);
      /* a forward spin's coast, played on */
      if (k == 0) {
        h_run(h, 100, 500, 1);
        for (int i = 0; i < 1000; i++) {
          double v = 500 - 0.5 * i;
          if (v < 0)
            v = 0;
          h_ms(h, v, 0);
        }
      } else {
        /* a creep let go: play at once */
        h_run(h, 300, 40, 1);
        h_ms(h, 40, 0);
      }
      h_run(h, 300, 0, 0);
      h_run(h, 100, 0, 1);
      mdj_play_pause(h->d);
      double r0 = pos_ms(h);
      h_run(h, 400, 0, 1);
      m3[k] = h->d->clk.playing ? 1e9 : pos_ms(h) - r0;
      h_free(h);
    }
    CHECK(
        fabs(m3[0]) < 1 && fabs(m3[1]) < 1,
        "PAUSE under a hand resting on a playing deck that coasted before, or was scratched and let go creeping: paused, the deck still under the hand (%.1f and %.1f ms in 0.4 s; 6c as built: 775 and 683 ms back, the scratch's stale state)",
        m3[0], m3[1]);
  }

  printf("[10] the CDJ's follow limit: 7.99x\n");
  {
    h_t *h = h_new(1, 0, 0, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, 0, 1);
    double p0 = pos_ms(h);
    h_run(h, 400, -2000, 1);
    double back = pos_ms(h) - p0;
    double pa = pos_ms(h);
    h_run(h, 100, -2000, 1);
    double va = (pos_ms(h) - pa) / 100;
    h_ms(h, -2000, 0);
    int c = h->d->coast;
    double pb = pos_ms(h);
    h_run(h, 100, -2000, 0);
    double vb = (pos_ms(h) - pb) / 100;
    h_free(h);
    h = h_new(1, 0, 0, 0);
    h_run(h, 200, 0, 0);
    h_run(h, 100, 0, 1);
    double r0 = pos_ms(h);
    h_run(h, 400, -1500, 1);
    double back75 = pos_ms(h) - r0;
    h_free(h);
    CHECK(
        fabs(back + 400 * 7.99) < 40 && fabs(back75 + 400 * 7.5) < 25,
        "a backspin under the hand at 10x for 0.4 s takes the track back %.0f ms (at 7.99x: %.0f; 1:1 it was %.0f); at 7.5x %.0f ms (1:1: %.0f)",
        back, -400 * 7.99, -4000.0, back75, -3000.0);
    CHECK(
        c == -1 && fabs(va + 7.99) < 0.3 && fabs(vb + 7.99) < 0.3,
        "let go turning back at 10x: the coast (%d) follows at 7.99x as the hand did, %.2fx in the 100 ms before the let-go and %.2fx in the 100 ms after: no jump (the scratch's own jitter over 10 ms is +-3x at this speed)",
        c, va, vb);
    /* a flick at 10x (backspin_check.py's flick, its peak 2000 degrees a second): the hand winds the platter back over
     * 0.2 s, lets go, and it slows evenly to a stop in 2 s — the track goes back the platter's turn with every part
     * over 7.99x taken at 7.99x (10,555.6 ms; 1:1, 11,000) */
    double tr[2];
    static const double PK[2] = {2000, 1350};
    for (int k = 0; k < 2; k++) {
      h = h_new(1, 0, 0, 0);
      h_run(h, 250, 0, 0);
      h_run(h, 50, 0, 1);
      double q0 = pos_ms(h), lo2 = q0;
      for (int t = 300; t < 2600; t++) {
        double v = t < 500 ? -PK[k] * (t - 300) / 200.0 : t < 2500 ? -PK[k] * (2500 - t) / 2000.0 : 0;
        h_ms(h, v, t < 500);
        if (pos_ms(h) < lo2)
          lo2 = pos_ms(h);
      }
      tr[k] = q0 - lo2;
      h_free(h);
    }
    CHECK(
        fabs(tr[0] - 10555.6) < 25 && fabs(tr[1] - 7425.0) < 25,
        "a flick at 10x: the track goes back %.1f ms (the platter's turn with every part over 7.99x at 7.99x: 10,555.6; 1:1 it went 11,000); one at 6.75x %.1f ms (7,425.0: 1:1, under the limit)",
        tr[0], tr[1]);
  }

  free(g_src);
  return verdict();
}
