/* jumpwait_test — with QUANTIZE a hot cue and RELOOP wait for their place in the beat, and a halved loop plays its beat
 * out, as on a CDJ-2000NXS2 (release A65; DECISIONS Q309 point 9, Q310; FINDINGS Addendum 107 §3, §6):
 * src/dj/mdj_deck.h's mdj_jump_* and mdj_loop_beat_end, src/dj/mdj_pcm.h's mdj_pcm_next. Synthetic tracks and grids
 * only.
 *
 * How a jump is judged. A deck plays; beside it a twin, the same deck without the press, and a fresh deck that begins
 * where the jump lands. All that the deck gives out must be the twin's sound, then the fresh one's, bit for bit, times
 * the edge; and where it changes over, the twin's place in its beat is the target's place in its own. So the music
 * before it, the instant, the target's first frame and the edge are each held, at any tempo, with MASTER TEMPO too.
 *
 *   [1]  the jump: 80, 126 and 174 BPM, cues on the beat, at 0.30, at 0.77 and a frame before the beat, QUANTIZE BEAT
 *        VALUE 1, 1/2, 1/4, 1/8, the fader at 0, +8 and -8 %, MASTER TEMPO off and on, presses at sixteen places of the
 *        beat; a grid in whole milliseconds, as rekordbox writes it; a 48 and a 96 kHz track
 *   [2]  a press just after the moment: at once and as much further on: 20 ms as the DJ hears it where that moment was
 *        the target's own place in a beat, 5 ms where it was a half or a quarter off it, with the buffer's depth in it;
 *        never where the next is nearer. Places the grid has no entry for
 *   [3]  at once, as ever, and to the bit: QUANTIZE off, no grid, a damaged grid, a deck that stands, sits on its cue,
 *        previews, starts, brakes, is held, reversed or searched
 *   [4]  RELOOP: waits, and loops; another loop begun takes its place; a paused deck stands on the loop in VINYL mode
 *        and starts in CDJ mode; BEAT JUMP
 *   [5]  while one waits: PLAY, CUE and another one are ignored; what ends the wait, and what does not; a hand on the
 *        platter; put elsewhere in its beat by BEAT SYNC it is timed anew; a loop that runs is over with the key; the
 *        wait ended in the middle of the edge leaves no step
 *   [6]  SLIP: a cue plays while it is held, and the track is back on the next beat, where it would have been; let go
 *        before its turn it does not come; two fingers; a hot loop
 *   [7]  the edge is the loops' own, value for value
 *   [8]  the track's end before the jump: silence, and the jump comes in time
 *   [9]  a loop halved behind the playhead: the beat that runs is played out, then the loop from its start; halved
 *        twice, doubled, left, turned round meanwhile
 *   [10] the decoder's window: a far cue, a far RELOOP and a cue just set, each with its sound from the first frame on;
 *        what the window holds of the target stays there; SLIP's way back keeps its own; not there in time, the jump
 *        comes a beat, or a part of one, later and the music has not changed by a bit; the stick gone; the track's last
 *        frames
 *   [11] any order of keys: 24,000 random ones, under a grid with faults too: a jump comes when its time has come or
 *        not at all, never out of its beat, and leaves nothing behind
 *   [12] the place in the track that the deck says is heard, on which all this rests, with MASTER TEMPO and KEY SHIFT:
 *        held against what the stretcher was really given; also just after REV, SEARCH and VINYL's start, and a hot cue
 *        pressed then
 *
 * usage: jumpwait_test DIR [PART] (DIR: where [10]'s track is written, 7 MB, and removed.) Prints a line a check,
 * "PASSED: 0 failure(s)" and exit 0, or "FAILED: ..." and exit 1 */
#define _GNU_SOURCE
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dj/mdj_pcm.h"
#include "dj/mdj_engine.h"
#include "dj/mdj_keylock.h"
/* what the deck gives its stretcher, noted for [5], [11] and [12]: each frame of that input with the track's frame
 * which the clock took it from, between the clock's places before a piece and after it; -1 where that is not known (a
 * loop's first repeat, which holds a frame) */
#define NOTED (1 << 15)
static double taken[NOTED], given[NOTED]; /* the frames rendered since the last push; the input's, by index */
static uint32_t takes;

static uint32_t noted_render(mdj_clock_t *c, int16_t *o, uint32_t n) {
  const int64_t from = c->pos;
  const uint32_t got = mdj_clock_render(c, o, n);
  for (uint32_t i = 0; i < got && takes < NOTED; i++)
    taken[takes++] = (double)(from + (int64_t)i * c->rate_q32) / 4294967296.0;
  return got;
}

static int noted_push(mdj_kl_t *b, const int16_t *in, int n) {
  const int64_t end = mdj_kl_avail(b);
  for (int i = 0; i < n; i++)
    given[(end + i) % NOTED] = (uint32_t)n == takes ? taken[i] : -1;
  takes = 0;
  return mdj_kl_push(b, in, n);
}

#define mdj_clock_render noted_render
#define mdj_kl_push      noted_push
#include "dj/mdj_deck.h"
#include "check.h"

#define PER 256 /* the unit's period */
#define ONE 4294967296.0

/* ---- the tracks: noise, so that no two places sound alike; a level, whose output is the gain ---- */
#define FRAMES (44100 * 40)
static int16_t noise[FRAMES * 2], level[FRAMES * 2];

static void make_tracks(void) {
  uint32_t x = 1;
  for (int i = 0; i < FRAMES * 2; i++) {
    x = x * 1664525u + 1013904223u;
    noise[i] = (int16_t)((int32_t)(x >> 16) * 7 / 16 - 14336);
    level[i] = 16000;
  }
}

/* ---- the grids ---- */
typedef struct {
  mdj_beat_t b[600];
  mdj_grid_t g;
} grid_t;

/* a beat every 60/bpm seconds from `first` on, each at its own frame, or cut to whole milliseconds first as rekordbox
 * has them */
static void make_grid(grid_t *G, double bpm, uint32_t rate, double first, int whole_ms) {
  int n = 0;
  for (; n < 600; n++) {
    const double at = first + n * 60.0 / bpm;
    const double frame = whole_ms ? floor(floor(at * 1000) * rate / 1000) : floor(at * rate + 0.5);
    if (frame >= FRAMES)
      break;
    G->b[n].frame = (uint32_t)frame;
    G->b[n].bpm100 = (uint16_t)(bpm * 100 + 0.5);
    G->b[n].beat = (uint8_t)(n % 4 + 1);
  }
  G->g.b = G->b;
  G->g.n = (uint32_t)n;
}

/* where in its beat a place lies, 0 to 1, by the grid's own entries: worked out here, not by the player's code. *len:
 * that beat's length */
static double in_beat(const grid_t *G, double pos, double *len) {
  uint32_t k = 0;
  while (k + 2 < G->g.n && G->b[k + 1].frame <= pos)
    k++;
  const double at = G->b[k].frame;
  *len = G->b[k + 1].frame - at;
  double p = (pos - at) / *len;
  return p - floor(p);
}

/* ---- the decks ---- */
typedef struct {
  double bpm;
  uint32_t rate;
  int tempo; /* per cent */
  int mt;    /* MASTER TEMPO */
  int value; /* QUANTIZE BEAT VALUE: 0 to 3 for 1, 1/2, 1/4, 1/8 */
  int whole_ms;
} how_t;

static void fresh(mdj_deck_t *d, const int16_t *src, const how_t *h, const grid_t *G, uint32_t at) {
  mdj_deck_free(d);
  mdj_deck_init(d, src, FRAMES, h->rate, G->g);
  d->quantize = 1;
  d->quantize_beat = h->value;
  d->clk.interp = 1;
  d->clk.pitch_q16 = 65536 + 65536 * h->tempo / 100;
  mdj_clock_update_rate(&d->clk);
  mdj_deck_seek(d, at);
  if (h->mt)
    mdj_master_tempo(d, 1);
  d->clk.playing = 1;
}

static int16_t *more(const int16_t *from, size_t n, size_t each) {
  int16_t *to = malloc(n * each);
  memcpy(to, from, n * each);
  return to;
}

/* a deck beside another, in the very same state, its stretcher's buffers its own */
static void twin_of(mdj_deck_t *t, const mdj_deck_t *d) {
  mdj_deck_free(t);
  *t = *d;
  if (!t->kl_ready)
    return;
  t->kl.mid = more(d->kl.mid, (size_t)d->kl.ovl, 4);
  t->kl.in = more(d->kl.in, (size_t)d->kl.in_cap, 4);
  t->kl.ob = more(d->kl.ob, (size_t)d->kl.ob_cap, 4);
  t->kl.s_c = (int64_t *)(void *)more((int16_t *)(void *)d->kl.s_c, (size_t)d->kl.s_cap, 8);
  t->kl.s_mn = (uint32_t *)(void *)more((int16_t *)(void *)d->kl.s_mn, (size_t)d->kl.s_cap, 4);
}

/* the track's frame that is heard, not by the deck's word: where the stretcher reads, by its tempo alone, in what it
 * was given. -1: not known */
static double played(const mdj_deck_t *d) {
  if (!mdj_deck_on_stretch(d))
    return d->clk.pos / ONE;
  const double at = mdj_kl_heard_nom_q16(&d->kl) / 65536.0;
  const int64_t i = (int64_t)at;
  if (at < 1 || at + 1 >= mdj_kl_avail(&d->kl))
    return -1;
  const double a = given[i % NOTED], b = given[(i + 1) % NOTED];
  if (a < 0 || b < 0)
    return -1;
  /* (further apart: a loop has turned round between them, one way or the other) */
  return fabs(b - a) < 64 ? a + (at - i) * (b - a) : a;
}

/* `frames` of output, a period at a time, into o; the frame of it at which the deck's jump_gen moved, or -1 */
static int32_t play(mdj_deck_t *d, int16_t *o, uint32_t frames) {
  int32_t at = -1;
  for (uint32_t done = 0; done < frames; done += PER) {
    const uint32_t gen = d->jump_gen;
    const uint32_t n = mdj_deck_render(d, o + done * 2, PER);
    if (n < PER)
      memset(o + (done + n) * 2, 0, (PER - n) * 4);
    if (at < 0 && d->jump_gen != gen)
      at = (int32_t)(done + d->jump.at);
  }
  return at;
}

/* the edge's gain, Q15, `k` frames after silence (or before it): 3x^2 - 2x^3 at k/44, to the nearest */
static int32_t gain(int k) {
  if (k >= 44)
    return 32768;
  const double x = k / 44.0;
  return (int32_t)floor((3 * x * x - 2 * x * x * x) * 32768 + 0.5);
}

/* o[i] is s[i] times that gain, to a step */
static int is_faded(const int16_t *o, const int16_t *s, int k) {
  if (k >= 44)
    return o[0] == s[0] && o[1] == s[1];
  const int32_t g = gain(k);
  return abs(o[0] - ((s[0] * g) >> 15)) <= 1 && abs(o[1] - ((s[1] * g) >> 15)) <= 1;
}

/* o is the track from frame `from` on, n frames of it; faded in at its first, out at its last */
static int is_track(const int16_t *o, uint32_t from, uint32_t n, int in, int out) {
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t up = in ? i + 1 : 44, down = out ? n - 1 - i : 44;
    if (!is_faded(o + i * 2, noise + (from + i) * 2, (int)(up < down ? up : down)))
      return 0;
  }
  return 1;
}

/* ---- [1], [2]: one press, judged ---- */
#define LONGEST (44100 * 3) /* output frames a case may take: three beats at 80 BPM and -8 % */
static int16_t out_d[LONGEST * 2], out_t[LONGEST * 2], out_f[LONGEST * 2];

typedef struct {
  int cases, at_once, wrong_way, wrong_time, wrong_place, wrong_sound, flag, straight;
  double worst; /* output frames the beat moved by, at most */
  char first[200];
} tally_t;

static void note(tally_t *c, int *of, const how_t *h, double cue, double press, double value) {
  (*of)++;
  if (!c->first[0])
    snprintf(
        c->first, sizeof c->first,
        "; the first: %g BPM, %u Hz, value %d, %+d %%, MASTER TEMPO %d, a cue at %.3f of its beat pressed at %.3f: %g",
        h->bpm, h->rate, h->value, h->tempo, h->mt, cue, press, value);
}

static uint32_t period_up(double frames) {
  return ((uint32_t)frames / PER + 1) * PER;
}

static void press_a(mdj_deck_t *d) {
  mdj_hot_press(d, 0, 0);
}

static void press_reloop(mdj_deck_t *d) {
  mdj_reloop(d);
}

static void put_loop(mdj_deck_t *d, uint32_t in, uint32_t out, int active) {
  d->loop_in = in;
  d->loop_out = out;
  d->loop_active = active;
}

/* with MASTER TEMPO: where the stretcher's sequence is played out less than a period before the jump, no new one is
 * begun for those few frames; they go straight on in the track. `t` is the twin, which has begun one at frame s; the
 * track is searched for what it played before that, round frame `near` */
static int goes_straight_on(const int16_t *o, const int16_t *t, int32_t s, int32_t at, uint32_t near) {
  if (s < 8 || at - s > PER)
    return 0;
  for (uint32_t f = near > 4008 ? near - 4000 : 8; f < near + 4000; f++) {
    if (memcmp(noise + (f - 8) * 2, t + (s - 8) * 2, 8 * 4))
      continue;
    int good = 1;
    for (int32_t i = s; i < at && good; i++)
      good = is_faded(o + i * 2, noise + (f + (uint32_t)(i - s)) * 2, at - 1 - i);
    return good;
  }
  return 0;
}

/* `d` plays; `key` is pressed now and asks for frame `target` (hot cue A stands there; a loop from there to `out` when
 * there is one). What is to happen is worked out from the grid here, in plain numbers, and held against the sound */
static void judge(tally_t *c, mdj_deck_t *d, const how_t *h, const grid_t *G, uint32_t target, uint32_t out,
                  void (*key)(mdj_deck_t *)) {
  static mdj_deck_t t, f;
  twin_of(&t, d);
  const double pace = d->clk.pitch_q16 / 65536.0 * d->clk.base_q16 / 65536.0; /* track frames in an output frame */
  const double heard = h->mt ? mdj_deck_heard_pos(d) : d->clk.pos / ONE;
  double len, len_t;
  const double parts = 1 << h->value, now = in_beat(G, heard, &len), cue = in_beat(G, target, &len_t);
  double part = (cue - now) * parts;
  part -= floor(part); /* how much of a part is still to come */
  /* (to a frame or two where the beats of the grid are uneven) */
  const double ahead = part * len / parts, past = (1 - part) * len / parts;
  /* the share of a beat since the target's own place in one: the last place was that, or a part off it */
  const double since = now - cue - floor(now - cue);
  const double limit = (d->lead + (MDJ_PANEL_MS + (since < 1 / parts ? MDJ_LATE_MS : MDJ_LATE_PART_MS)) * 44.1) * pace;
  const int late = past <= ahead && past <= limit, edgy = fabs(past - ahead) < 50 || fabs(past - limit) < 50;
  const double wait = late ? -past : ahead;
  c->cases++;
  key(d);
  const uint32_t frames = period_up(len / parts / pace + 4500);
  const int32_t at = play(d, out_d, frames);
  if (at < 0 || !d->jump_kept_beat) {
    note(c, &c->flag, h, cue, now, at);
    return;
  }
  const uint32_t landed = d->jump.to + d->jump.on;
  c->at_once += at <= 45;
  if (!edgy && (at <= 45) != (wait <= 45 * pace))
    note(c, &c->wrong_way, h, cue, now, at);
  if (landed < target || landed - target > limit + 46 * pace)
    note(c, &c->wrong_place, h, cue, now, (double)landed - target);
  if (at > 45 && landed != target)
    note(c, &c->wrong_place, h, cue, now, (double)landed - target);
  /* the beat: where the twin is as the deck changes over, against where the deck lands, each in its own beat */
  play(&t, out_t, period_up(at));
  const double there = heard + at * pace;
  double was = in_beat(G, there, &len) * parts, is = in_beat(G, landed, &len_t) * parts;
  double off = is - was;
  off = (off - floor(off + 0.5)) * len / parts / pace;
  if (fabs(off) > c->worst)
    c->worst = fabs(off);
  /* (beats of whole milliseconds are uneven: 57 ms of one are not quite 57 ms of another) */
  if (fabs(off) > (h->whole_ms && late ? 8 : 2))
    note(c, &c->wrong_time, h, cue, now, off);
  /* the sound: the twin's, faded out to an exact zero just before `at`; a fresh deck's from where it landed, faded
   * in */
  fresh(&f, noise, h, G, landed);
  if (out)
    put_loop(&f, target, out, 1);
  play(&f, out_f, PER * 16);
  int32_t same = 0;
  while (same < at && is_faded(out_d + same * 2, out_t + same * 2, at - 1 - same))
    same++;
  int good = same == at || (h->mt && goes_straight_on(out_d, out_t, same, at, (uint32_t)there));
  c->straight += good && same < at;
  for (int32_t i = 0; i < PER * 15 && good; i++)
    good = is_faded(out_d + (at + i) * 2, out_f + i * 2, i + 1);
  if (!good)
    note(c, &c->wrong_sound, h, cue, now, at);
}

/* sixteen presses in a beat, for a cue `share` into beat 40; the deck runs on from press to press on its own */
static void sixteen(tally_t *c, const how_t *h, double share, int16_t *buf) {
  static grid_t G;
  static mdj_deck_t run, d;
  make_grid(&G, h->bpm, h->rate, 0.21, h->whole_ms);
  const double beat = h->rate * 60.0 / h->bpm;
  const uint32_t target = (uint32_t)(G.b[20].frame + share * beat + (share < 0 ? -0.5 : 0.5));
  fresh(&run, noise, h, &G, (uint32_t)(G.b[6].frame + beat * 0.01));
  const double pace = run.clk.pitch_q16 / 65536.0 * run.clk.base_q16 / 65536.0;
  play(&run, buf, PER * 24); /* (the stretcher past its first sequence) */
  double gone = 0;
  for (int k = 0; k < 16; k++) {
    const uint32_t n = (uint32_t)(k * beat / 16 / pace - gone);
    const uint32_t got = mdj_deck_render(&run, buf, n);
    gone += got;
    twin_of(&d, &run);
    d.hot[0] = target;
    judge(c, &d, h, &G, target, 0, press_a);
  }
}

static int is_right(const tally_t *c) {
  return !c->flag && !c->wrong_way && !c->wrong_place && !c->wrong_time && !c->wrong_sound;
}

static void part1(void) {
  static int16_t buf[PER * 24 * 2 + 8192 * 2];
  static const double bpm[3] = {80, 126, 174}, shares[4] = {0, 0.30, 0.77, -1e-9};
  printf(
      "[1] a hot cue pressed at sixteen places of a beat, against the same deck without the press and a fresh one at the cue\n");
  for (int mt = 0; mt < 2; mt++)
    for (int tempo = -8; tempo <= 8; tempo += 8) {
      tally_t c;
      memset(&c, 0, sizeof c);
      for (int b = 0; b < 3; b++)
        for (int v = 0; v < 4; v++)
          for (int s = 0; s < (mt ? 2 : 4); s++) {
            const how_t h = {bpm[b], 44100, tempo, mt, v, 0};
            sixteen(&c, &h, s == 3 ? -1.0 / 44100 : shares[s], buf);
          }
      CHECK(
          c.cases == (mt ? 384 : 768) && c.at_once > 40 && c.at_once < c.cases / 2 && is_right(&c) &&
              !c.straight == !(mt && tempo), /* (at 0 % a new sequence is the same sound) */
          "the fader at %+d %%, MASTER TEMPO %s: of %d presses %d went at once, %d the wrong one of the two ways, %d landed elsewhere, %d out of time (at most %.2f output frames), "
          "%d with another sound (%d go straight on for the last frames), %d not said to keep the beat%s",
          tempo, mt ? "on" : "off", c.cases, c.at_once, c.wrong_way, c.wrong_place, c.wrong_time, c.worst,
          c.wrong_sound, c.straight, c.flag, c.first);
    }

  static const struct {
    const char *what;
    how_t h;
  } more_ways[] = {{"a grid in whole milliseconds, 126.37 BPM", {126.37, 44100, 0, 0, 0, 1}},
                   {"the same in quarters, +8 %", {126.37, 44100, 8, 0, 2, 1}},
                   {"a 48 kHz track", {126, 48000, 0, 0, 0, 0}},
                   {"a 96 kHz track, MASTER TEMPO, -8 %", {126, 96000, -8, 1, 1, 0}}};

  for (unsigned i = 0; i < sizeof more_ways / sizeof *more_ways; i++) {
    tally_t c;
    memset(&c, 0, sizeof c);
    for (int s = 0; s < 3; s++)
      sixteen(&c, &more_ways[i].h, shares[s], buf);
    CHECK(c.cases == 48 && is_right(&c),
          "%s: of %d presses %d the wrong way, %d landed elsewhere, %d out of time, %d with another sound%s",
          more_ways[i].what, c.cases, c.wrong_way, c.wrong_place, c.wrong_time, c.wrong_sound, c.first);
  }
}

/* ---- [2] ---- */
static void part2_outside(void);
#define BEAT 21000  /* 126 BPM at 44.1 kHz: whole frames */
static grid_t G126; /* its beat k at frame 9261 + k * BEAT */

static uint32_t beat_at(double k) {
  return (uint32_t)(9261 + k * BEAT + 0.5);
}

static const how_t PLAIN = {126, 44100, 0, 0, 0, 0};

/* a deck that plays at beat `at` under that grid, a second into it */
static void deck_at(mdj_deck_t *d, const int16_t *src, double at) {
  fresh(d, src, &PLAIN, &G126, beat_at(at) - 172 * PER);
  play(d, out_d, 172 * PER);
}

static void part2(void) {
  static mdj_deck_t d;
  printf("[2] a press just after its moment, for a cue on the beat at 126 BPM\n");

  static const struct {
    const char *what;
    uint32_t lead;
    int limit;
  } buffers[3] = {{"the unit's buffer, 4 periods", 0, 2519},
                  {"2 periods", 2 * PER + PER / 2, 2007},
                  {"8 periods", 8 * PER + PER / 2, 3543}};

  for (int b = 0; b < 3; b++) {
    int good = 1;
    for (int past = 1; past <= 4000; past += past < 45 ? 11 : 37) {
      deck_at(&d, noise, 20 + past / (double)BEAT);
      if (buffers[b].lead)
        d.lead = buffers[b].lead;
      d.hot[0] = beat_at(8);
      mdj_hot_press(&d, 0, 0);
      const int64_t left = d.jump.left >> 32;
      const int right = left == (past <= buffers[b].limit ? -past : BEAT - past);
      if (!right)
        good = 0;
    }
    CHECK(
        good,
        "%s: up to %d frames after it (%.1f ms, of which he hears %d) at once, and as much further on in the cue; from there on the next beat",
        buffers[b].what, buffers[b].limit, buffers[b].limit / 44.1, MDJ_LATE_MS);
  }
  for (int value = 1; value < 4; value++) { /* a half, a quarter, an eighth of a beat behind the cue's place */
    const int part = BEAT >> value, limit = part / 2 < 1857 ? part / 2 : 1857;
    int good = 1;
    for (int past = 1; past <= 3000 && past < part - 44; past += past < 45 ? 11 : 37) {
      deck_at(&d, noise, 20 + (part + past) / (double)BEAT);
      d.quantize_beat = value;
      d.hot[0] = beat_at(8);
      mdj_hot_press(&d, 0, 0);
      const int64_t left = d.jump.left >> 32;
      good &= left == (past <= limit ? -past : part - past);
    }
    CHECK(
        good,
        "BEAT VALUE 1/%d, after a place that is a part of a beat off the cue's own: up to %d frames (%.1f ms, of which he hears %d) at once, or half the part",
        1 << value, limit, limit / 44.1, MDJ_LATE_PART_MS);
  }
  CHECK(
      MDJ_LATE_MS == 20 && MDJ_LATE_PART_MS == 5 && MDJ_PANEL_MS == 11 && MDJ_LEAD == 1152,
      "the constants: %d and %d ms as the DJ hears it, a CDJ-2000NXS2's, %d ms for the panel, %d frames for the buffer",
      MDJ_LATE_MS, MDJ_LATE_PART_MS, MDJ_PANEL_MS, MDJ_LEAD);
  int good = 1;
  for (int value = 1; value < 4; value++)
    for (int k = 0; k < 2; k++) {
      /* just before and just after the middle between two places */
      const int part = BEAT >> value, past = k ? part / 2 + 60 : part / 2 - 60;
      deck_at(&d, noise, 20 + past / (double)BEAT);
      d.quantize_beat = value;
      d.lead = 8 * PER;
      d.hot[0] = beat_at(8);
      mdj_hot_press(&d, 0, 0);
      const int late = past <= part / 2 && past <= 8 * PER + 1367;
      if ((d.jump.left >> 32) != (late ? -past : part - past))
        good = 0;
    }
  CHECK(good, "1/2, 1/4 and 1/8 beat: never where the next place is nearer than the last");
  part2_outside();
}

/* cues and music where the grid has no entry of its own: in front of its first beat, where many tracks have their first
 * cue, and behind its last. The beats are counted on */
static void part2_outside(void) {
  static mdj_deck_t d;

  /* (cue 0: beat 50.3; 30 or 1 entries: the music is behind the last) */
  static const struct {
    uint32_t cue;
    double at;
    uint32_t entries;
  } ways[] = {{1, 20.3, 84}, {100, 20.8, 84}, {9000, 20.3, 84}, {9000, 40.3, 30},
              {0, 40.5, 30}, {0, 40.8, 30},   {30000, 40.6, 1}};

  int good = 0;
  for (unsigned i = 0; i < sizeof ways / sizeof *ways; i++) {
    const uint32_t cue = ways[i].cue ? ways[i].cue : beat_at(50.3);
    deck_at(&d, noise, ways[i].at);
    d.grid.n = ways[i].entries;
    d.hot[0] = cue;
    double len;
    double wait = in_beat(&G126, cue, &len) - in_beat(&G126, beat_at(ways[i].at), &len);
    wait = (wait - floor(wait)) * BEAT;
    mdj_hot_press(&d, 0, 0);
    const int32_t at = play(&d, out_d, 90 * PER);
    good += fabs(at - wait) <= 1 && d.jump.to == cue && !d.jump.on && d.jump_kept_beat;
  }
  CHECK(
      good == 7,
      "a cue in front of the track's first beat, music and cues behind the grid's last: the beats are counted on, and it comes in its beat (%d of 7)",
      good);
}

/* ---- [3] ---- */
static void nothing(mdj_deck_t *d) {
  (void)d;
}

static void quantize_off(mdj_deck_t *d) {
  d->quantize = 0;
}

static void no_grid(mdj_deck_t *d) {
  d->grid.n = 0;
}

static void stands(mdj_deck_t *d) {
  mdj_play_pause(d);
}

static void stands_vinyl(mdj_deck_t *d) {
  d->vinyl = 1;
  mdj_play_pause(d);
}

static void on_its_cue(mdj_deck_t *d) {
  mdj_cue_press(d);
}

static void previews(mdj_deck_t *d) {
  mdj_cue_press(d);
  mdj_deck_render(d, out_f, PER);
  mdj_cue_press(d);
}

static void brakes(mdj_deck_t *d) {
  d->vinyl = 1;
  d->brake_frames = 44100;
  mdj_play_pause(d);
}

static void starts(mdj_deck_t *d) {
  d->vinyl = 1;
  d->start_frames = 44100;
  mdj_play_pause(d);
  mdj_deck_render(d, out_f, PER);
  mdj_play_pause(d);
}

static void held(mdj_deck_t *d) {
  d->vinyl = 1;
  mdj_jog(d, 0, 1000, 1);
}

/* REV at once, whatever QUANTIZE is on. (Its own wait for the beat: tests/slipkeys_test.c) */
static void turns(mdj_deck_t *d, int on) {
  const int was = d->quantize;
  d->quantize = 0;
  mdj_reverse(d, on);
  d->quantize = was;
}

static void turned(mdj_deck_t *d) {
  turns(d, 1);
}

static void searched(mdj_deck_t *d) {
  mdj_search(d, 1);
}

static void slip_paused(mdj_deck_t *d) {
  d->vinyl = 1;
  mdj_slip_set(d, 1);
  mdj_play_pause(d);
}

static void slow(mdj_deck_t *d) {
  d->clk.pitch_q16 = 65536 / 5;
  mdj_clock_update_rate(&d->clk);
}

static mdj_beat_t odd[4];

static void grid_of(mdj_deck_t *d, uint32_t b0, uint32_t b1, uint16_t bpm100) {
  for (int i = 0; i < 4; i++) {
    odd[i].frame = b0 + (uint32_t)i * b1;
    odd[i].bpm100 = bpm100;
    odd[i].beat = 1;
  }
  d->grid.b = odd;
  d->grid.n = 4;
}

static void grid_dead(mdj_deck_t *d) {
  grid_of(d, 100, BEAT, 0);
}

static void grid_dense(mdj_deck_t *d) {
  grid_of(d, mdj_pos(d) - 20, 40, 12600);
}

static void grid_wide(mdj_deck_t *d) {
  grid_of(d, 100, 40 * BEAT, 300);
}

static void grid_fast(mdj_deck_t *d) {
  grid_of(d, 100, 40, 65535);
}

static void part3(void) {
  static mdj_deck_t d, t;

  static const struct {
    const char *what;
    void (*get)(mdj_deck_t *);
  } ways[] = {{"QUANTIZE off", quantize_off},
              {"no beat grid", no_grid},
              {"a grid without a tempo", grid_dead},
              {"a grid with beats of 40 frames", grid_dense},
              {"beats of 20 s", grid_wide},
              {"655 beats a minute", grid_fast},
              {"paused in CDJ mode", stands},
              {"paused in VINYL mode", stands_vinyl},
              {"on its cue point", on_its_cue},
              {"CUE held, a preview", previews},
              {"braking to its pause", brakes},
              {"spinning up", starts},
              {"a hand on the platter", held},
              {"REV", turned},
              {"SEARCH held", searched},
              {"SLIP PAUSE", slip_paused},
              {"the fader at -80 %", slow}};

  printf("[3] at once, a hard cut to the bit, as ever\n");
  for (unsigned i = 0; i < sizeof ways / sizeof *ways; i++) {
    int same = 1, waits = 0, kept = 0;
    for (int k = 0; k < 4; k++) {
      deck_at(&d, noise, 20.2 + k * 0.2);
      d.cue = beat_at(10);
      d.vinyl = 0;
      d.hot[0] = beat_at(8.3);
      ways[i].get(&d);
      twin_of(&t, &d); /* what a hot cue has always done, by hand: */
      t.quantize = 0;
      mdj_hot_press(&d, 0, 0);
      mdj_hot_press(&t, 0, 0);
      waits += d.jump.busy;
      kept += d.jump_kept_beat;
      play(&d, out_d, 40 * PER);
      play(&t, out_t, 40 * PER);
      same &= !memcmp(out_d, out_t, 40 * PER * 4) && d.clk.pos == t.clk.pos;
      /* (the cue from its first frame on) */
      if (!i)
        same &= !memcmp(out_d, noise + beat_at(8.3) * 2, 40 * PER * 4);
    }
    CHECK(same && !waits && !kept,
          "%s: the sound of a deck without QUANTIZE, nothing waits, and the jump is not said to keep the beat",
          ways[i].what);
  }
  (void)nothing;
}

/* ---- [4] ---- */
/* as on a CDJ-2000NXS2 (FINDINGS Addendum 107 §6), QUANTIZE on or off: VINYL mode: to the loop's first frame, where it
 * stands, silent, and PLAY plays it; CDJ mode: it starts */
static void reloop_on_a_paused_deck(void) {
  static mdj_deck_t d;
  for (int cdj = 0; cdj < 2; cdj++) {
    int stands = 0, loops = 0;
    for (int quantize = 0; quantize < 2; quantize++) {
      deck_at(&d, noise, 20.3);
      d.quantize = quantize;
      d.vinyl = !cdj;
      mdj_play_pause(&d);
      play(&d, out_d, 20 * PER);
      put_loop(&d, beat_at(8), beat_at(10), 0);
      mdj_reloop(&d);
      if (!cdj) {
        play(&d, out_d, 100 * PER);
        int silent = 1;
        for (int i = 0; i < 100 * PER * 2; i++)
          silent &= !out_d[i];
        stands += silent && !d.clk.playing && !d.jump.busy && mdj_pos(&d) == beat_at(8);
        mdj_play_pause(&d);
      }
      play(&d, out_d, 200 * PER);
      const int zeros = cdj ? MDJ_STUT_PLAYZ : 0; /* (PLAY's own, out of the pause's stutter) */
      loops += is_track(out_d + zeros * 2, beat_at(8), 2 * BEAT - 44, 0, 0) &&
               is_track(out_d + (zeros + 2 * BEAT + 44) * 2, beat_at(8) + 44, 200 * PER - zeros - 2 * BEAT - 44, 0, 0);
    }
    CHECK(
        loops == 2 && stands == (cdj ? 0 : 2), "a paused deck in %s",
        cdj ? "CDJ mode: RELOOP starts it, from the loop's first frame, round and round"
            : "VINYL mode: at once to the loop's first frame, where it stands, silent; PLAY plays the loop from there, round and round");
  }
}

/* so many beats exactly: with QUANTIZE from the next beat on, without at once, from where it is; with the stretcher in,
 * from where it is heard */
static void beat_jumps(void) {
  static mdj_deck_t d;
  int waited = 0, at_once = 0, moved = 0;
  for (int beats = -4; beats <= 4; beats += 8) {
    const uint32_t wait = beat_at(21) - beat_at(20.3);
    deck_at(&d, noise, 20.3);
    mdj_beat_jump(&d, beats);
    waited += play(&d, out_d, 150 * PER) == (int32_t)wait && d.jump_kept_beat &&
              is_track(out_d, beat_at(20.3), wait, 0, 1) &&
              is_track(out_d + wait * 2, beat_at(21 + beats), 150 * PER - wait, 1, 0);
  }
  for (int mt = 0; mt < 2; mt++) {
    deck_at(&d, noise, 20.3);
    d.quantize = 0;
    if (mt)
      mdj_master_tempo(&d, 1);
    play(&d, out_d, 40 * PER);
    const uint32_t heard = mdj_deck_shown_pos(&d);
    mdj_beat_jump(&d, 4);
    at_once += !d.jump.busy && mdj_pos(&d) == heard + 4 * BEAT;
  }
  deck_at(&d, noise, 21.3);
  put_loop(&d, beat_at(20), beat_at(24), 1);
  mdj_beat_jump(&d, 1);
  const int until = d.loop_in == beat_at(20);
  play(&d, out_d, 100 * PER);
  moved = until && d.loop_active && d.loop_in == beat_at(21) && d.loop_out == beat_at(25);
  deck_at(&d, noise, 23.3); /* in a loop, on the beat where it turns round */
  put_loop(&d, beat_at(20), beat_at(24), 1);
  mdj_beat_jump(&d, 1);
  const uint32_t turn = beat_at(24) - beat_at(23.3);
  play(&d, out_d, 100 * PER);
  const int turned_too = d.loop_active && d.loop_in == beat_at(21) &&
                         is_track(out_d + (turn + 44) * 2, beat_at(21) + 44, 100 * PER - turn - 44, 0, 0);
  CHECK(
      waited == 2 && turned_too,
      "BEAT JUMP with QUANTIZE on: the music plays on to the next beat, and goes on exactly 4 beats away, there or back (%d of 2); on the beat where a loop turns round too",
      waited);
  CHECK(
      at_once == 2 && moved,
      "... off: at once, from the frame that is heard, with MASTER TEMPO too (%d of 2); a loop that runs moves along with the jump",
      at_once);
}

/* An ACTIVE LOOP that rekordbox stored begins by itself as the music comes to it, 0.4 beat before RELOOP would come:
 * that loop runs then, and RELOOP is over. (Else the music goes to the start of the old loop, which is not there any
 * more, and plays on) */
static void a_loop_begins_meanwhile(void) {
  static mdj_deck_t d;
  deck_at(&d, noise, 20.3);
  put_loop(&d, beat_at(8), beat_at(12), 0);
  d.mem_n = 1;
  d.mem_in[0] = beat_at(20.6);
  d.mem_out[0] = beat_at(22.6);
  d.mem_active[0] = 1;
  mdj_reloop(&d);
  const int waits = mdj_reloop_waits(&d);
  play(&d, out_d, 250 * PER);
  const uint32_t round = beat_at(22.6) - beat_at(20.3); /* (from the key to the ACTIVE LOOP's end) */
  CHECK(waits && d.loop_active && d.loop_in == beat_at(20.6) && !d.jump.busy &&
            is_track(out_d, beat_at(20.3), round, 0, 1) &&
            is_track(out_d + round * 2, beat_at(20.6), 250 * PER - round, 1, 0),
        "an ACTIVE LOOP begins while RELOOP waits: it runs, and RELOOP does not come");
}

static void part4(void) {
  static mdj_deck_t d;
  printf("[4] RELOOP and BEAT JUMP\n");
  for (int value = 0; value < 4; value += 3) {
    tally_t c;
    memset(&c, 0, sizeof c);
    how_t h = PLAIN;
    h.value = value;
    for (int k = 0; k < 16; k++) {
      deck_at(&d, noise, 20 + k / 16.0);
      d.quantize_beat = value;
      put_loop(&d, beat_at(8), beat_at(12), 0);
      judge(&c, &d, &h, &G126, beat_at(8), beat_at(12), press_reloop);
      if (!d.loop_active)
        note(&c, &c.wrong_sound, &h, 0, k / 16.0, -1);
    }
    CHECK(
        c.cases == 16 && is_right(&c),
        "a loop of 4 beats left before, QUANTIZE BEAT VALUE %s: of %d presses %d went at once; the wrong way %d, elsewhere %d, out of time %d, another sound %d%s",
        value ? "1/8" : "1", c.cases, c.at_once, c.wrong_way, c.wrong_place, c.wrong_time, c.wrong_sound, c.first);
  }
  deck_at(&d, noise, 20.3);
  put_loop(&d, beat_at(8), beat_at(12), 0);
  mdj_reloop(&d);
  mdj_loop_halve(&d);
  play(&d, out_d, 58 * PER + 2 * BEAT / PER * PER);
  CHECK(d.loop_active && d.loop_in == beat_at(8) && d.loop_out == beat_at(10) && mdj_pos(&d) < beat_at(9),
        "LOOP 1/2X while it waits: it comes, and loops the two beats");
  a_loop_begins_meanwhile();
  reloop_on_a_paused_deck();
  /* pressed late, with a loop shorter than that */
  int good = 1;
  for (int past = 300; past <= 2400; past += 300) {
    deck_at(&d, noise, 20 + past / (double)BEAT);
    put_loop(&d, beat_at(8), beat_at(8) + 700, 0);
    mdj_reloop(&d);
    play(&d, out_d, 4 * PER);
    const uint32_t want = (uint32_t)(past + 4 * PER) % 700, is = mdj_pos(&d) - d.loop_in;
    good &= d.loop_active && is == want;
  }
  CHECK(good, "pressed late, with a loop shorter than that: it runs, and its place in it is the one the time asks for");
  beat_jumps();
}

/* ---- [5] ---- */
static void cue_b(mdj_deck_t *d) {
  d->hot[1] = beat_at(30);
  mdj_hot_press(d, 1, 0);
}

static void pause_(mdj_deck_t *d) {
  mdj_play_pause(d);
}

static void pause_vinyl(mdj_deck_t *d) {
  d->vinyl = 1;
  mdj_play_pause(d);
}

static void pause_brake(mdj_deck_t *d) {
  d->vinyl = 1;
  d->brake_frames = 4410;
  mdj_play_pause(d);
}

static void pause_play(mdj_deck_t *d) {
  d->vinyl = 1;
  mdj_play_pause(d);
  mdj_play_pause(d);
}

static void cue_(mdj_deck_t *d) {
  mdj_cue_press(d);
}

static void call(mdj_deck_t *d) {
  d->mem_in[0] = beat_at(3);
  d->mem_out[0] = MDJ_NOCUE;
  d->mem_n = 1;
  mdj_mem_call(d, -1);
}

static void beat_jump(mdj_deck_t *d) {
  mdj_beat_jump(d, 4);
}

static void to_the_start(mdj_deck_t *d) {
  mdj_deck_search(d, 1);
}

static void to_the_start_and_keylock(mdj_deck_t *d) {
  mdj_deck_search(d, 1);
  mdj_master_tempo(d, 1);
}

static void rev_twice(mdj_deck_t *d) {
  mdj_reverse(d, 1);
  mdj_reverse(d, 0);
}

static void search_twice(mdj_deck_t *d) {
  mdj_search(d, 1);
  mdj_search(d, 0);
}

static void cue_deleted(mdj_deck_t *d) {
  mdj_hot_press(d, 0, 1);
}

/* (the player's own stop: no key, app_stick.h) */
static void stick_pulled(mdj_deck_t *d) {
  d->clk.playing = 0;
}

static void nudged(mdj_deck_t *d) {
  for (int i = 0; i < 40; i++)
    mdj_deck_nudge_read(d, 8, 5000);
}

static void bent(mdj_deck_t *d) {
  d->bend_q16 = MDJ_BEND_Q16;
}

static void keylock(mdj_deck_t *d) {
  mdj_master_tempo(d, 1);
}

static void key_up(mdj_deck_t *d) {
  mdj_key_shift_set(d, 2);
}

static void faster(mdj_deck_t *d) {
  d->clk.pitch_q16 = 65536 * 106 / 100;
  mdj_clock_update_rate(&d->clk);
}

static void to_a_stand(mdj_deck_t *d) {
  const int32_t was = d->clk.pitch_q16;
  d->clk.pitch_q16 = 0;
  mdj_clock_update_rate(&d->clk);
  play(d, out_d, 40 * PER);
  d->clk.pitch_q16 = was;
  mdj_clock_update_rate(&d->clk);
}

static void slip_on(mdj_deck_t *d) {
  mdj_slip_set(d, 1);
}

static void loop_2(mdj_deck_t *d) {
  mdj_auto_loop(d, 2);
}

static void set_c(mdj_deck_t *d) {
  mdj_hot_press(d, 2, 0);
}

static void stored(mdj_deck_t *d) {
  mdj_mem_store(d);
}

static void to_vinyl(mdj_deck_t *d) {
  mdj_vinyl_set(d, 1);
}

static void hand_cdj(mdj_deck_t *d) {
  mdj_jog(d, 3, 1000, 1);
}

static void again(mdj_deck_t *d) {
  mdj_hot_press(d, 0, 0);
}

static void reloop_(mdj_deck_t *d) {
  put_loop(d, beat_at(30), beat_at(34), 0);
  mdj_reloop(d);
}

static void let_go(mdj_deck_t *d) {
  mdj_hot_release(d, 0);
}

/* as on a CDJ-2000NXS2 (FINDINGS Addendum 107 §6): the one pressed first comes, and the second key is not made up for:
 * the sound is that of a deck without it, bit for bit */
static void what_is_ignored(void) {
  static mdj_deck_t d, t;

  static const struct {
    const char *what;
    void (*key)(mdj_deck_t *);
  } keys[] = {{"another hot cue", cue_b},
              {"the same one again", again},
              {"RELOOP", reloop_},
              {"BEAT JUMP", beat_jump},
              {"PLAY/PAUSE", pause_},
              {"PLAY/PAUSE in VINYL mode", pause_vinyl},
              {"PLAY/PAUSE with a brake", pause_brake},
              {"PLAY/PAUSE twice between two periods", pause_play},
              {"CUE", cue_}};

  for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++)
    for (int reloop = 0; reloop < 2; reloop++) {
      deck_at(&d, noise, 20.3);
      d.vinyl = 0;
      d.cue = beat_at(15);
      d.hot[0] = beat_at(8);
      put_loop(&d, beat_at(8), beat_at(12), 0);
      if (reloop)
        mdj_reloop(&d);
      else
        mdj_hot_press(&d, 0, 0);
      play(&d, out_d, 10 * PER);
      twin_of(&t, &d);
      if (reloop && keys[i].key == reloop_)
        mdj_reloop(&d);
      else
        keys[i].key(&d);
      play(&d, out_d, 170 * PER);
      play(&t, out_t, 170 * PER);
      const int same = !memcmp(out_d, out_t, 170 * PER * 4) && d.clk.playing && mdj_pos(&d) == mdj_pos(&t) &&
                       d.loop_active == reloop;
      CHECK(same && mdj_pos(&d) >= beat_at(9) && mdj_pos(&d) < beat_at(11),
            "%s while %s waits: ignored, and not made up for", keys[i].what, reloop ? "RELOOP" : "hot cue A");
    }
}

static void what_ends_it(void) {
  static mdj_deck_t d;

  static const struct {
    const char *what;
    void (*key)(mdj_deck_t *);
  } ends[] = {{"CALL", call},
              {"TRACK SEARCH back to the start", to_the_start},
              {"TRACK SEARCH back, and MASTER TEMPO between the same two periods", to_the_start_and_keylock},
              {"REV", turned},
              {"REV on and off between two periods", rev_twice},
              {"SEARCH", searched},
              {"SEARCH tapped between two periods", search_twice},
              {"the cue deleted", cue_deleted},
              {"the stick pulled, which stops the deck", stick_pulled}};

  for (unsigned i = 0; i < sizeof ends / sizeof *ends; i++) {
    deck_at(&d, noise, 20.3);
    d.vinyl = 0;
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    const int waited = mdj_jump_waits(&d);
    play(&d, out_d, 10 * PER);
    ends[i].key(&d);
    int came = 0;
    for (int k = 0; k < 170; k++) {
      play(&d, out_d, PER);
      came |= mdj_pos(&d) >= beat_at(8) && mdj_pos(&d) < beat_at(10);
    }
    CHECK(waited && !came && !d.jump.busy, "%s: hot cue A does not come", ends[i].what);
  }
}

/* PLAY and CUE are the DJ's again once the jump has been made, and where it does not come within its beat: its sound is
 * not there, or the fader is all but at a stand */
static void not_for_long(void) {
  static mdj_deck_t d;
  deck_at(&d, noise, 20.3);
  d.vinyl = 0;
  d.cue = beat_at(15);
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 100 * PER);
  const int came = mdj_pos(&d) > beat_at(8) && mdj_pos(&d) < beat_at(9);
  mdj_cue_press(&d);
  play(&d, out_d, PER);
  /* (the old cue point: a hot cue does not move it, as on a CDJ) */
  const int back = !d.clk.playing && mdj_pos(&d) == beat_at(15);
  int stops = 0;
  for (int k = 0; k < 2; k++) {
    deck_at(&d, noise, 20.3);
    d.vinyl = 0;
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    if (k)
      d.jump.put_off = 1;
    else {
      d.clk.pitch_q16 = 0;
      mdj_clock_update_rate(&d.clk);
    }
    mdj_play_pause(&d);
    play(&d, out_d, 200 * PER);
    stops += !d.clk.playing && mdj_pos(&d) < beat_at(21) && mdj_pos(&d) >= beat_at(20) && !d.jump.busy;
  }
  CHECK(came && back, "CUE some time after a hot cue: back to the cue point as it was before");
  CHECK(
      stops == 2,
      "PLAY/PAUSE while a jump waits that does not come within its beat, the fader at a stand or its sound missing: it pauses, and the jump is gone (%d of 2)",
      stops);
}

/* VINYL mode, a hand on the platter 10 periods after the press, `turns` counts of it a read, taken off again after
 * `reads`; `brake`: its time. The deck is then where it landed for as long as the hand is there, and plays from there
 * when it is gone */
static int under_a_hand(int turns, int reads, int brake, int reloop) {
  static mdj_deck_t d, t;
  deck_at(&d, noise, 20.3);
  d.vinyl = 1;
  d.brake_frames = brake;
  d.hot[0] = beat_at(8);
  put_loop(&d, beat_at(8), beat_at(12), 0);
  if (reloop)
    mdj_reloop(&d);
  else
    mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 10 * PER);
  twin_of(&t, &d);
  play(&t, out_t, 150 * PER);
  const uint32_t jump = beat_at(21) - beat_at(20.3) - 10 * PER;
  int32_t at = -1;
  int stands = 1;
  for (int k = 0; k < 150; k++) {
    for (int read = 0; read < 6; read++) { /* (six reads of a millisecond in a period) */
      const int on = k * 6 + read < reads;
      const int count = k * PER < (int)jump ? turns : 0;
      mdj_jog(&d, (int16_t)(on ? count : 0), 1000, on);
      mdj_deck_nudge_read(&d, on ? count : 0, 1000);
    }
    const int32_t here = play(&d, out_d + k * PER * 2, PER);
    if (here >= 0)
      at = k * PER + here;
    const int held = k * 6 + 5 < reads && at >= 0;
    stands &= !held || mdj_pos(&d) == beat_at(8);
  }
  const int gone = reads / 6; /* the period in which it is taken off */
  if (at != (int32_t)jump || !stands || !d.clk.playing || memcmp(out_d, out_t, (jump - 44) * 4))
    return 0;
  /* (before the jump: as if it had never been there) */
  if (gone * PER < (int)jump)
    return !memcmp(out_d, out_t, 150 * PER * 4);
  return is_track(out_d + (gone + 1) * PER * 2, beat_at(8) + (reads % 6 ? 0 : PER), 20 * PER, 0, 0);
}

static void a_hand_meanwhile(void) {
  CHECK(
      under_a_hand(0, 600, 0, 0) && under_a_hand(0, 600, 0, 1),
      "a hand on the platter while a hot cue or RELOOP waits: the music plays on until the jump, then the deck stands on the cue, and plays from it when the hand is gone");
  CHECK(under_a_hand(-9, 600, 0, 0) && under_a_hand(9, 600, 0, 0), "... whatever the hand does until then");
  CHECK(under_a_hand(0, 600, 44100, 0),
        "... with a brake time too it stands at once: the platter has stood for a while");
  CHECK(under_a_hand(-9, 60, 0, 0),
        "... taken off before the jump: as if it had never been there, and no nudge comes of it");
}

static void what_does_not(void) {
  static mdj_deck_t d, t;

  static const struct {
    const char *what;
    void (*key)(mdj_deck_t *);
  } goes_on[] = {{"nothing", nothing},
                 {"the platter nudged", nudged},
                 {"PITCH BEND", bent},
                 {"MASTER TEMPO", keylock},
                 {"KEY SHIFT", key_up},
                 {"the fader moved", faster},
                 {"SLIP", slip_on},
                 {"QUANTIZE off", quantize_off},
                 {"AUTO LOOP 2", loop_2},
                 {"a cue set on an empty button", set_c},
                 {"MEMORY", stored},
                 {"VINYL", to_vinyl},
                 {"a hand on the platter in CDJ mode", hand_cdj},
                 {"the button let go", let_go},
                 {"the fader to a stand for a quarter of a second and back", to_a_stand}};

  const int n = (int)(sizeof goes_on / sizeof *goes_on);
  for (int k = 0; k < 2 * n; k++) { /* without the stretcher, and with MASTER TEMPO */
    const int i = k % n;
    fresh(&d, noise, &PLAIN, &G126, beat_at(20.3) - 172 * PER);
    if (k >= n)
      mdj_master_tempo(&d, 1);
    play(&d, out_d, 172 * PER);
    d.vinyl = 0;
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 10 * PER);
    goes_on[i].key(&d);
    int came = 0;
    for (int p = 0; p < 90 && !came; p++) {
      twin_of(&t, &d);
      came = play(&d, out_d, PER) >= 0;
    }
    mdj_jump_drop(&t); /* the period with the jump in it once more, up to there: where the music was */
    mdj_deck_render(&t, out_t, d.jump.at);
    const double off = in_beat(&G126, mdj_deck_heard_fx(&t) / ONE, &(double){0});
    const double frames = (off > 0.5 ? off - 1 : off) * BEAT;
    CHECK(came && d.jump_kept_beat && d.jump.to + d.jump.on == beat_at(8) && fabs(frames) <= 3,
          "%s%s: it comes, on the beat to %.1f frames", goes_on[i].what, k < n ? "" : ", MASTER TEMPO on", frames);
  }
}

/* MASTER TEMPO switched off, or KEY SHIFT back to 0, while a cue waits: the deck goes on from the very frame that was
 * heard, some milliseconds beside what the tempo counted for it, and the cue comes on that music's beat */
static void switched_off_meanwhile(void) {
  static mdj_deck_t d, t;
  static const char *const what[2] = {"MASTER TEMPO off", "KEY SHIFT back to 0"};
  for (int w = 0; w < 2; w++) {
    double worst = 0, beside = 0;
    int made = 0, waited = 0;
    for (int k = 0; k < 24; k++) {
      const how_t h = {126, 44100, k % 3 * 6 - 6, !w, 0, 0};
      fresh(&d, noise, &h, &G126, beat_at(10 + k / 24.0));
      if (w)
        mdj_key_shift_set(&d, 3);
      play(&d, out_d, (uint32_t)(40 + k) * PER);
      d.hot[0] = beat_at(8);
      mdj_hot_press(&d, 0, 0);
      play(&d, out_d, 4 * PER);
      /* (just past its moment: it went at once) */
      if (!mdj_jump_waits(&d))
        continue;
      waited++;
      const double heard = mdj_deck_heard_fx(&d) / ONE;
      if (w)
        mdj_key_shift_set(&d, 0);
      else
        mdj_master_tempo(&d, 0);
      const double leap = fabs(d.clk.pos / ONE - heard);
      if (leap > beside)
        beside = leap;
      int came = 0;
      for (int p = 0; p < 200 && !came; p++) {
        twin_of(&t, &d);
        came = play(&d, out_d, PER) >= 0;
      }
      if (!came)
        continue;
      mdj_jump_drop(&t);
      mdj_deck_render(&t, out_t, d.jump.at);
      double off = in_beat(&G126, t.clk.pos / ONE, &(double){0}) - d.jump.on / (double)BEAT;
      off = fabs(off - floor(off + 0.5)) * BEAT;
      if (off > worst)
        worst = off;
      made++;
    }
    CHECK(
        made == waited && made > 15 && worst <= 3 && beside > 100,
        "%s while a cue waits: the music goes on up to %.0f frames beside the count, and the cue comes on its beat, to %.1f (%d jumps)",
        what[w], beside, worst, made);
  }
}

/* BEAT SYNC puts the deck elsewhere in its beat, 10 periods after the press at 0.3 of it, and says so */
static void timed_anew(void) {
  static mdj_deck_t d;

  static const struct {
    double by;
    int quantize;
    double at;
  } skips[] = {/* the last two: 460 frames past the cue's place, and 30 before it, too few for the edge */
               {0.25, 1, 0.7 * BEAT - 2560 - 0.25 * BEAT},
               {-0.2, 1, 0.9 * BEAT - 2560},
               {0.25, 0, 0.7 * BEAT - 2560 - 0.25 * BEAT},
               {0.6, 1, BEAT - 460},
               {0.7 - (2560 + 30) / (double)BEAT, 1, BEAT + 30}};

  int anew = 0;
  for (unsigned i = 0; i < sizeof skips / sizeof *skips; i++) {
    deck_at(&d, noise, 20.3);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 10 * PER);
    d.quantize = skips[i].quantize; /* (switched off meanwhile: the cue pressed before that still comes) */
    mdj_deck_seek(&d, (uint32_t)(mdj_pos(&d) + (int64_t)(skips[i].by * BEAT)));
    mdj_jump_again(&d);
    const int32_t at = play(&d, out_d, 100 * PER);
    anew += fabs(at - skips[i].at) <= 1 && !d.jump.on && d.jump_kept_beat &&
            is_track(out_d + (at + 44) * 2, beat_at(8) + 44, 2000, 0, 0);
  }
  deck_at(&d, noise, 20.3);
  mdj_deck_seek(&d, beat_at(21));
  mdj_jump_again(&d);
  CHECK(
      anew == 5 && !d.jump.busy,
      "put 1/4 beat on, 1/5 back, just past its place or just before it by BEAT SYNC: it is timed anew, and comes on the next beat from its first frame (%d of 5); "
      "no jump comes of it where none waited",
      anew);
}

/* how many frames two places of G126 stand apart in their beats, or in such parts of one */
static double apart(double a, double b, double parts) {
  const double off = (a - b) * parts / BEAT;
  return fabs(off - floor(off + 0.5)) * BEAT / parts;
}

/* Music that stands at frame p of a loop, whose pass ends at `end`: in how many frames does it stand in its beat as
 * `cue` does in its own, turning round with the loop? If the loop never comes by there, or no sooner by it: played on
 * past the end; *round is 0 then */
static int32_t runs_until(uint32_t p, uint32_t in, uint32_t out, uint32_t end, uint32_t cue, int *round) {
  const uint32_t share = (cue - beat_at(0)) % BEAT, straight = (share + BEAT - (p - beat_at(0)) % BEAT) % BEAT;
  *round = 1;
  for (uint32_t i = 0; i < straight; i++) {
    if ((p - beat_at(0)) % BEAT == share)
      return (int32_t)i;
    if (++p != end)
      continue;
    p = in;
    end = out;
  }
  *round = 0;
  return (int32_t)straight;
}

/* (pressed up to 57 ms after the place, or in the millisecond before it: [2] has those) */
static int just_past(double p, uint32_t cue) {
  const double past = p - cue + 44;
  return past - BEAT * floor(past / BEAT) < 2700;
}

/* hot cue A pressed in a loop, the sound worked out from the track: the music runs, and turns round at the loop's end
 * with its dip, until it stands in its beat as the cue does; or, where that is no sooner, or never, it plays on past
 * the end. 1: that sound, and then the cue; 0: another; -1: not asked */
static int out_of(mdj_deck_t *d, double first, double beats, double at, double share) {
  const uint32_t in = beat_at(first), out = in + (uint32_t)(beats * BEAT), from = beat_at(first + at),
                 cue = beat_at(8 + share);
  int round;
  const int32_t wait = runs_until(from, in, out, out, cue, &round);
  if (just_past(from, cue))
    return -1;
  deck_at(d, noise, first + at);
  put_loop(d, in, out, 1);
  d->hot[0] = cue;
  mdj_hot_press(d, 0, 0);
  /* (the loop is over with the key, unless it has to turn round once more) */
  if (d->loop_active && !round)
    return 0;
  if (play(d, out_d, 120 * PER) != wait || d->loop_active)
    return 0;
  const int dips = out - in >= 4097; /* (a shorter loop turns round without) */
  uint32_t p = from;
  int up = 44;
  for (int32_t i = 0; i < wait; i++) {
    const int32_t end = (int32_t)(out - 1 - p), jump = wait - 1 - i;
    const int turns = round && dips && end < 44 && end < jump;
    if (!is_faded(out_d + i * 2, noise + p * 2, up < (turns ? end : jump) ? up : turns ? end : jump))
      return 0;
    if (up < 44)
      up++;
    if (++p == out && round) {
      p = in;
      up = dips ? 1 : 44;
    }
  }
  return is_track(out_d + wait * 2, cue, 120 * PER - (uint32_t)wait, 1, 0);
}

static void out_of_a_loop(void) {
  static mdj_deck_t d;

  static const struct {
    const char *what;
    double first, beats;
  } loops[] = {{"1/8 beat", 20, 0.125}, {"1/4 beat", 20, 0.25},
               {"1/2 beat", 20, 0.5},   {"1/2 beat, from the half of a beat", 20.5, 0.5},
               {"1 beat", 20, 1},       {"1 1/2 beats", 20, 1.5},
               {"2 beats", 20, 2},      {"4 beats", 20, 4}};

  static const double shares[4] = {0, 0.3, 0.1, 0.8};
  for (unsigned i = 0; i < sizeof loops / sizeof *loops; i++) {
    int good = 0, n = 0;
    for (int k = 0; k < 64; k++) { /* four cues, each pressed at sixteen places of the loop */
      const int is = out_of(&d, loops[i].first, loops[i].beats, ((k >> 2) + 0.37) * loops[i].beats / 16, shares[k & 3]);
      n += is >= 0;
      good += is == 1;
    }
    CHECK(
        n > 30 && good == n,
        "out of a loop of %s: the cue comes when the running music stands in its beat as the cue does, turned round at the loop's end if it is sooner by that; else the music plays on past it (%d of %d, to the bit)",
        loops[i].what, good, n);
  }
}

/* ... of a loop shorter than a beat that begins on one, the cue on its beat or some ms beside it, as rekordbox's own
 * can lie. It comes with the loop's turn all the same, so many ms before or after that, as on a CDJ-2000NXS2 (18 of
 * 18): never half a beat later, by music that plays on past the loop's end */
static void beside_its_beat(void) {
  static const double BEATS[3] = {0.125, 0.25, 0.5};
  static const int BESIDE[5] = {-880, -176, 0, 176, 440}; /* frames: 20 ms before the beat to 10 ms after it */
  static mdj_deck_t d;
  int good = 0, n = 0;
  for (int k = 0; k < 3 * 5 * 16; k++) {
    const double beats = BEATS[k % 3];
    const int beside = BESIDE[k / 3 % 5];
    const uint32_t in = beat_at(20), out = in + (uint32_t)(beats * BEAT), cue = beat_at(8) + (uint32_t)beside;
    const uint32_t from = in + (uint32_t)((k / 15 + 0.4) * beats * BEAT / 16);
    if (just_past(from, cue))
      continue;
    deck_at(&d, noise, 20 + (double)(from - in) / BEAT);
    put_loop(&d, in, out, 1);
    d.hot[0] = cue;
    mdj_hot_press(&d, 0, 0);
    /* (pressed just before its place in this pass: there. And the edge has its time) */
    const int soon = (int32_t)(from - in) < beside;
    const int32_t due = (int32_t)((soon ? in : out) - from) + beside, wait = due < 44 ? 44 : due;
    const int32_t came = play(&d, out_d, 60 * PER);
    n++;
    good += came == wait && !d.loop_active &&
            is_track(out_d + wait * 2, cue + (uint32_t)(wait - due), (uint32_t)(60 * PER - wait), 1, 0);
  }
  CHECK(
      n > 100 && good == n,
      "out of a loop of 1/8, 1/4 and 1/2 beat, the cue 20 and 4 ms before its beat, on it, 4 and 10 ms after it: it comes with the loop's next turn, as much before or after that (%d of %d, to the bit)",
      good, n);
}

/* ... KEYLOCK on: the clock is ahead of the ear, and may have turned round in the loop as the key comes, which is still
 * to be heard. The jump comes as long after the key as with KEYLOCK off, the music where he heard it (which is read
 * from what the stretcher holds) */
static void out_of_a_short_loop(void) {
  static const how_t h = {126, 44100, 0, 1, 0, 0};
  static mdj_deck_t d;
  int n = 0, ahead = 0, twice = 0;
  double worst = 0;
  /* (3,300 frames, 1/8 beat at 100 BPM: the clock may be two passes ahead) */
  static const uint32_t loops[7] = {BEAT / 8, 3300, BEAT / 4, BEAT / 2, BEAT, BEAT, BEAT / 2};
  /* ... the last two made shorter as their second half plays, 1/2 beat and 1/8; each pressed all over a beat */
  for (int len = 0; len < 7; len++)
    for (int k = 0; k < (len == 1 ? 800 : 160); k++) {
      const uint32_t in = beat_at(20), out = in + loops[len];
      int before = len < 5 ? 90 : 9999; /* (periods; made shorter, so many from there) */
      fresh(&d, noise, &h, &G126, in);
      put_loop(&d, in, out, 1);
      for (int p = 0; p < before + k / 2; p++) {
        if (before == 9999 && p > 40 && mdj_pos(&d) - in > loops[len] / 2 + 100) {
          if (len == 5)
            mdj_loop_halve(&d);
          else
            mdj_auto_loop_key(&d, -8);
          before = p + 1;
        }
        takes = 0;
        mdj_deck_render(&d, out_d, PER);
      }
      const double heard = played(&d);
      const uint32_t p = (uint32_t)(heard + 0.5);
      d.hot[0] = beat_at(k & 1 ? 8 : 8.3);
      if (heard < in || just_past(heard, d.hot[0]))
        continue;
      int round;
      const int32_t wait = runs_until(p, in, d.loop_out, p >= d.loop_out ? out : d.loop_out, d.hot[0], &round);
      ahead += mdj_pos(&d) < heard;
      mdj_hot_press(&d, 0, 0);
      /* (no loop runs any more: how far it is to the clock's last turn) */
      twice += len == 1 && in - mdj_deck_heard_fx(&d) / ONE > loops[1];
      const double off = play(&d, out_d, 90 * PER) - (double)(wait < 44 ? 44 : wait); /* (the edge has its time) */
      n++;
      if (fabs(off) > worst)
        worst = fabs(off);
    }
  CHECK(
      n > 700 && ahead > 200 && twice > 2 && worst <= 3,
      "out of a loop of 1/8 to 1 beat, or one just made shorter, KEYLOCK on: the jump comes as long after the key as with KEYLOCK off, to %.0f frames (%d presses; in %d the "
      "deck was in the loop's next pass already, ahead of the ear, in %d in the one after that)",
      worst, n, ahead, twice);
}

/* ... a loop of 1/4 beat set behind the playhead (QUANTIZE), and a hot cue at once, KEYLOCK on: the clock has not come
 * into the loop yet, and he hears nothing of it. The cue comes on the beat of the music that he hears */
static void out_of_a_loop_not_begun(void) {
  static const how_t h = {126, 44100, 0, 1, 0, 0};
  static mdj_deck_t d;
  double worst = 0;
  int n = 0;
  for (int k = 0; k < 40; k++) {
    fresh(&d, noise, &h, &G126, beat_at(19));
    play(&d, out_d, (uint32_t)(100 + k) * PER);
    const uint32_t pos = mdj_pos(&d);
    mdj_auto_loop(&d, -4);
    if (pos < d.loop_out)
      continue;
    n++;
    d.hot[0] = beat_at(8);
    const double heard = mdj_deck_heard_fx(&d) / ONE;
    mdj_hot_press(&d, 0, 0);
    const double off = apart(heard + play(&d, out_d, 90 * PER), d.hot[0] + d.jump.on, 1);
    if (off > worst)
      worst = off;
  }
  CHECK(
      n > 5 && worst <= 3,
      "LOOP ROLL of 1/4 beat, its place behind the playhead, and at once a hot cue, KEYLOCK on: on the beat of the music that is heard, to %.0f frames (%d)",
      worst, n);
}

/* ... KEYLOCK switched on or off while the loop still has to turn round: the jump is timed anew, and comes there all
 * the same. (A loop of half a beat, a cue at 0.05) */
static void switched_in_a_loop(void) {
  static mdj_deck_t d;
  double worst = 0;
  int n = 0;
  for (int k = 0; k < 64; k++) {
    const how_t h = {126, 44100, 0, k & 1, 0, 0};
    const uint32_t in = beat_at(20), out = beat_at(20.5);
    fresh(&d, noise, &h, &G126, in);
    put_loop(&d, in, out, 1);
    play(&d, out_d, (uint32_t)(90 + k) * PER);
    d.hot[0] = beat_at(8.05);
    if (just_past(mdj_deck_heard_fx(&d) / ONE, d.hot[0]))
      continue;
    mdj_hot_press(&d, 0, 0);
    if (!d.loop_active)
      continue;
    play(&d, out_d, 4 * PER);
    if (!mdj_jump_waits(&d))
      continue;
    mdj_master_tempo(&d, !(k & 1));
    int round;
    /* (it goes on from the frame that was heard) */
    const int32_t wait = runs_until(mdj_pos(&d), in, out, out, d.hot[0], &round);
    const double off = play(&d, out_d, 90 * PER) - (double)wait;
    /* (too near for the edge: the next one) */
    if (wait < 88)
      continue;
    n++;
    if (fabs(off) > worst)
      worst = fabs(off);
  }
  CHECK(
      n > 12 && worst <= 3,
      "out of a loop of 1/2 beat, KEYLOCK switched before the loop has turned round for the cue: it comes there, to %.0f frames (%d)",
      worst, n);
}

/* a loop's key while a jump waits, a hot cue's, that of a loop stored on one, that of a cue for which the running loop
 * has to turn round first, or RELOOP's: it does nothing, as on a CDJ. The sound is that of a deck without the key, to
 * the bit, and so are the loop that runs and the one that RELOOP calls. (LOOP 1/2X and 2X change the loop that RELOOP
 * brings: [4]) */
static void auto_loop_4(mdj_deck_t *d) {
  mdj_auto_loop_key(d, 4);
}

static void roll(mdj_deck_t *d) {
  mdj_auto_loop(d, -2);
}

static int same_loop(const mdj_deck_t *a, const mdj_deck_t *b) {
  return a->loop_active == b->loop_active && a->loop_in == b->loop_in && a->loop_out == b->loop_out &&
         a->auto_in == b->auto_in && a->clk.pos == b->clk.pos;
}

static void loop_keys_meanwhile(void) {
  static mdj_deck_t d, t;

  static const struct {
    const char *what;
    void (*press)(mdj_deck_t *);
    int jumps;
  } keys[] = {{"LOOP IN", mdj_loop_in, 4},     {"LOOP OUT", mdj_loop_out, 4},    {"AUTO LOOP", auto_loop_4, 4},
              {"LOOP ROLL", roll, 4},          {"LOOP 1/2X", mdj_loop_halve, 3}, {"LOOP 2X", mdj_loop_double, 3},
              {"RELOOP/EXIT", press_reloop, 4}};

  for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++) {
    int same = 0;
    /* hot cue A, a loop stored on it, a cue at 0.05 out of a loop of half a beat, RELOOP; the key soon after, and
     * later */
    for (int jump = 0; jump < keys[i].jumps; jump++)
      for (int soon = 0; soon < 2; soon++) {
        deck_at(&d, noise, 20.2);
        put_loop(&d, beat_at(jump == 2 ? 20 : 4), beat_at(jump == 2 ? 20.5 : 6), jump == 2);
        d.hot[0] = beat_at(jump == 2 ? 8.05 : 8);
        if (jump == 1)
          d.hot_out[0] = beat_at(10);
        if (jump == 3)
          mdj_reloop(&d);
        else
          mdj_hot_press(&d, 0, 0);
        play(&d, out_d, (soon ? 6 : jump == 2 ? 25 : 60) * PER);
        twin_of(&t, &d);
        const int waits = mdj_jump_waits(&d) && d.loop_active == (jump == 2);
        keys[i].press(&d);
        const int32_t at = play(&d, out_d, 200 * PER);
        play(&t, out_t, 200 * PER);
        same += waits && at >= 0 && !memcmp(out_d, out_t, 200 * PER * 4) && same_loop(&d, &t);
      }
    CHECK(same == keys[i].jumps * 2,
          "%s while a hot cue waits%s: it does nothing, as on a CDJ, now or as the jump comes (%d of %d)", keys[i].what,
          keys[i].jumps > 3 ? ", or RELOOP" : "", same, keys[i].jumps * 2);
  }
}

/* a LOOP IN made before a hot cue is still there after its jump, as on a CDJ: LOOP OUT makes the loop from there, 28 or
 * 29 beats long here */
static void loop_in_before_the_cue(void) {
  static mdj_deck_t d;
  int good = 0;
  for (int quantize = 0; quantize < 2; quantize++) {
    deck_at(&d, noise, 10.1);
    d.quantize = quantize;
    mdj_loop_in(&d);
    const uint32_t in = d.loop_in;
    play(&d, out_d, 20 * PER);
    d.hot[0] = beat_at(37);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 200 * PER);
    const uint32_t pos = mdj_pos(&d);
    mdj_loop_out(&d);
    const int set =
        d.loop_active && d.loop_in == in && in == beat_at(quantize ? 10 : 10.1) && pos > beat_at(38) &&
        (quantize ? (d.loop_out - in) % BEAT == 0 && d.loop_out + BEAT / 2 >= pos && d.loop_out <= pos + BEAT / 2
                  : d.loop_out == pos);
    play(&d, out_d, 100 * PER);
    good += set && d.loop_active && mdj_pos(&d) >= in && mdj_pos(&d) < beat_at(12);
  }
  CHECK(
      good == 2,
      "LOOP IN, a hot cue 27 beats on, LOOP OUT after its jump, QUANTIZE on or off: the loop from that LOOP IN, as on a CDJ (%d of 2)",
      good);
}

/* the cue deleted up to 43 frames before it comes: the level then, as heard */
static void ended_in_its_edge(void) {
  static mdj_deck_t d;
  int most = 0;
  for (int k = 1; k < 44; k++) {
    deck_at(&d, level, 20.9);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    int16_t *o = out_d;
    const uint32_t n = (uint32_t)(d.jump.left >> 32) - (uint32_t)k;
    for (uint32_t done = 0; done < n;) {
      const uint32_t part = n - done < PER ? n - done : PER;
      mdj_deck_render(&d, o, part);
      o += part * 2;
      done += part;
    }
    mdj_hot_press(&d, 0, 1);
    /* (in blocks shorter than the edge) */
    for (int part = 0; part < PER; part += 16)
      mdj_deck_render(&d, o + part * 2, 16);
    for (const int16_t *x = out_d + 2; x < o + PER * 2; x += 2)
      if (abs(x[0] - x[-2]) > most)
        most = abs(x[0] - x[-2]);
    if (o[PER * 2 - 2] != 16000)
      most = 32767;
  }
  CHECK(
      most > 0 && most <= 546,
      "the wait ended in the middle of the edge: the sound goes up again from where it is (the largest step %d; the edge's own 545 at this level)",
      most);
}

/* the fader, the jog or PITCH BEND moving all the while: the count is put right as the edge sounds already, and the
 * edge is whole all the same: no step but its own */
static void its_edge_is_whole(void) {
  static mdj_deck_t d;
  static const char *const moving[3] = {"the fader", "the jog", "PITCH BEND"};
  const int cue_s = beat_at(15) * 2;
  /* (where the cue is, so that a cut in the middle of the edge is one) */
  for (int i = 0; i < cue_s; i++)
    level[i] = -16000;
  for (int w = 0; w < 3; w++) {
    int most[2] = {0, 0}, made = 0;
    for (int k = 0; k < 240; k++) {
      const int mt = k & 1;
      const how_t h = {126, 44100, k % 7 * 2 - 6, mt, 0, 0};
      fresh(&d, level, &h, &G126, beat_at(20 + k / 240.0) - 30 * PER);
      d.vinyl = 0;
      d.ticks_per_rev = 3840;
      d.hot[0] = beat_at(8);
      const int32_t tempo = d.clk.pitch_q16;
      int16_t last = 0;
      for (int p = 0; p < 160; p++) {
        if (p == 30)
          mdj_hot_press(&d, 0, 0);
        const int moves = p >= 20 && (p + k) % 9 < 5;
        /* (by leaps of a quarter, a tenth of a second apart: that long the ear is behind) */
        if (w == 0 && k % 5 < 2 && p >= 20)
          d.clk.pitch_q16 = tempo + ((p + k) / 20 % 2 ? -8000 : 8000);
        else if (w == 0 && moves)
          d.clk.pitch_q16 = tempo + (p * 7919 + k * 104729) % 9000 - 4500;
        if (w == 1)
          mdj_deck_nudge_read(&d, moves ? 40 - k % 3 * 40 : 0, 5805);
        if (w == 2)
          d.bend_q16 = moves ? k % 4 < 2 ? MDJ_BEND_Q16 : -MDJ_BEND_Q16 : 0;
        made += play(&d, out_d, PER) >= 0;
        for (int i = 0; i < PER; i++) {
          const int step = abs(out_d[i * 2] - last);
          if (p > 4 && step > most[mt])
            most[mt] = step;
          last = out_d[i * 2];
        }
      }
    }
    CHECK(
        made == 240 && most[0] > 500 && most[0] <= 550 && most[1] > 500 && most[1] <= 550,
        "%s moving all the while: the edge is whole, no step but its own 545, and 3 of the resampler's (%d; with MASTER TEMPO %d), in %d jumps",
        moving[w], most[0], most[1], made);
  }
  for (int i = 0; i < cue_s; i++)
    level[i] = 16000;
}

/* PITCH BEND held since the deck began to play: its tempo is steady, so where the music stands at any moment is known
 * without asking the deck */
static void bent_all_the_while(void) {
  static mdj_deck_t d;
  double worst = 0;
  int made = 0;
  for (int k = 0; k < 64; k++) {
    const int mt = k >> 1 & 1, periods = 40 + k;
    const how_t h = {126, 44100, k >> 2 & 1 ? 6 : 0, mt, 0, 0};
    fresh(&d, noise, &h, &G126, beat_at(10 + k / 64.0));
    d.bend_q16 = k & 1 ? MDJ_BEND_Q16 : -MDJ_BEND_Q16;
    d.hot[0] = beat_at(8);
    const double from = d.clk.pos / ONE, pace = d.clk.pitch_q16 / 65536.0 * (65536 + d.bend_q16) / 65536;
    play(&d, out_d, (uint32_t)periods * PER);
    mdj_hot_press(&d, 0, 0);
    const int32_t at = play(&d, out_d, 100 * PER);
    made += at >= 0;
    double off = in_beat(&G126, from + (periods * PER + at) * pace, &(double){0}) - d.jump.on / (double)BEAT;
    off = fabs(off - floor(off + 0.5)) * BEAT;
    if (off > worst)
      worst = off;
  }
  CHECK(
      made == 64 && worst <= 4,
      "PITCH BEND held all the while, with MASTER TEMPO too: %d jumps on the beat to %.1f frames, by the deck's own tempo since it began",
      made, worst);
}

static void part5(void) {
  printf("[5] what comes between the press and the jump\n");
  what_is_ignored();
  what_ends_it();
  not_for_long();
  what_does_not();
  a_hand_meanwhile();
  timed_anew();
  switched_off_meanwhile();
  out_of_a_loop();
  beside_its_beat();
  out_of_a_short_loop();
  out_of_a_loop_not_begun();
  switched_in_a_loop();
  loop_keys_meanwhile();
  loop_in_before_the_cue();
  ended_in_its_edge();
  its_edge_is_whole();
  bent_all_the_while();
}

/* ---- [6] ---- */
/* the heard places of a deck and of its twin that was let be are the same */
static int is_back(mdj_deck_t *d, mdj_deck_t *t) {
  const int64_t apart = (int64_t)mdj_deck_heard_pos(d) - mdj_deck_heard_pos(t);
  return !d->slipping && apart <= 3 && apart >= -3;
}

/* a cue held from place `at` for `periods`: it comes with its beat, plays while it is held, and on the next beat the
 * track is where it would have been; let go just past a beat it is at once, `late`. The sound: the track's, the cue's,
 * the track's, each up to its edge */
static int held_for(double at, int periods, int value, int late) {
  static mdj_deck_t d;
  const uint32_t part = BEAT >> value;
  deck_at(&d, noise, 20 + at);
  d.quantize_beat = value;
  mdj_slip_set(&d, 1);
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, (uint32_t)periods * PER);
  const int plays = d.slipping && !d.loop_active;
  mdj_hot_release(&d, 0);
  play(&d, out_d + periods * PER * 2, (uint32_t)(300 - periods) * PER);
  const uint32_t start = beat_at(20 + at), in = (part - (start - beat_at(20)) % part) % part;
  const uint32_t held = (uint32_t)periods * PER - in, stays = late ? held + 44 : (held + part - 1) / part * part;
  return plays && !d.slipping && !d.slip_pad && is_track(out_d, start, in, 0, 1) &&
         is_track(out_d + in * 2, beat_at(8), stays, 1, 1) &&
         is_track(out_d + (in + stays) * 2, start + in + stays, 300 * PER - in - stays, 1, 0);
}

static void slip_and_back(void) {
  static mdj_deck_t d, t;
  int good = 0;
  /* (the last is let go 1212 frames past a beat) */
  for (int k = 0; k < 8; k++)
    good += held_for(0.2 + k / 10.0, 100 + 11 * k, k % 3, k == 7);
  CHECK(
      good == 8,
      "a cue held: it plays from its beat on, and let go until the next one, and there the track is where it would have been, to the bit; let go just past a beat it is there at once "
      "(%d of 8, BEAT VALUE 1, 1/2 and 1/4)",
      good);
  int back = 0;
  for (int k = 0; k < 8; k++) {
    deck_at(&d, noise, 20 + k / 8.0);
    if (k & 1)
      mdj_master_tempo(&d, 1);
    if (k & 2)
      mdj_key_shift_set(&d, 3);
    d.clk.pitch_q16 = 65536 * (k & 4 ? 108 : 93) / 100;
    mdj_clock_update_rate(&d.clk);
    mdj_slip_set(&d, 1);
    twin_of(&t, &d);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 140 * PER);
    const int away = d.slipping;
    mdj_hot_release(&d, 0);
    play(&d, out_d, 120 * PER);
    play(&t, out_t, 260 * PER);
    back += away && is_back(&d, &t);
  }
  CHECK(back == 8, "... with MASTER TEMPO, KEY SHIFT and the fader at +8 and -7 %% too (%d of 8)", back);
  deck_at(&d, noise, 20.3);
  d.quantize = 0;
  mdj_slip_set(&d, 1);
  twin_of(&t, &d);
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 40 * PER);
  mdj_hot_release(&d, 0);
  play(&t, out_t, 40 * PER);
  CHECK(is_back(&d, &t) && !d.jump.busy, "QUANTIZE off: at once, both ways, as before");
}

/* A plays, or not yet; B besides, or after it. `k`: 0: B pressed, A let go before B's turn; 1: B tapped before its
 * turn, A held; 2: A let go, B pressed before the way back; 3: and let go too; 4: A let go after B's turn. What is
 * heard then, 100 periods after the last of these keys, with B still held where it was pressed: A, B or the track */
static char two_fingers(int k) {
  static mdj_deck_t d, t;
  deck_at(&d, noise, 20.3);
  mdj_slip_set(&d, 1);
  twin_of(&t, &d);
  d.hot[0] = beat_at(8);
  d.hot[1] = beat_at(30);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 100 * PER);
  if (k == 2 || k == 3)
    mdj_hot_release(&d, 0);
  mdj_hot_press(&d, 1, 0);
  if (k == 4)
    play(&d, out_d, 90 * PER);
  if (k == 0 || k == 4)
    mdj_hot_release(&d, 0);
  if (k == 1 || k == 3)
    mdj_hot_release(&d, 1);
  play(&d, out_d, 100 * PER);
  play(&t, out_t, (k == 4 ? 290 : 200) * PER);
  const uint32_t pos = mdj_pos(&d);
  if (d.slipping)
    return pos >= beat_at(8) && pos < beat_at(12) && d.slip_pad == 1    ? 'A'
           : pos >= beat_at(30) && pos < beat_at(34) && d.slip_pad == 2 ? 'B'
                                                                        : '?';
  return is_back(&d, &t) ? 't' : '?';
}

static void slip_with_two_fingers(void) {
  char seen[6] = "";
  for (int k = 0; k < 5; k++)
    seen[k] = two_fingers(k);
  CHECK(
      !strcmp(seen, "BABtB"),
      "two fingers: B pressed and A let go before B's turn: B; B tapped before its turn, A held: A; A let go, B pressed before the way back: B; and let go again: the track; A let go after B's turn: B "
      "(%s)",
      seen);
}

/* a loop that ran in SLIP is left while a hot cue waits (one of the stick's active loops, for a loop's key would wait
 * too): the deck is on the track again at once, which stands 0.3 of a beat elsewhere in its beat, and the cue comes on
 * the track's */
static void loop_left_in_slip(void) {
  static mdj_deck_t d, t;
  deck_at(&d, noise, 20.3);
  d.quantize = 0;
  mdj_slip_set(&d, 1);
  twin_of(&t, &d);
  d.hot[0] = beat_at(8);
  d.hot[1] = beat_at(30);
  mdj_hot_press(&d, 0, 0); /* (0.3 of a beat off the track from here on) */
  play(&d, out_d, 20 * PER);
  d.quantize = 1;
  mdj_hot_press(&d, 1, 0);
  d.mem_n = 1;
  d.mem_in[0] = mdj_pos(&d) + 100;
  d.mem_out[0] = d.mem_in[0] + BEAT;
  d.mem_active[0] = 1;
  play(&d, out_d, 10 * PER);
  d.mem_active[0] = 0;
  const int waited = mdj_jump_waits(&d) && d.slipping && d.loop_active;
  mdj_loop_exit(&d);
  play(&t, out_t, 30 * PER);
  const int back = is_back(&d, &t);
  const uint32_t from = mdj_pos(&d), wait = beat_at(21) - from;
  const int came = play(&d, out_d, 60 * PER) == (int32_t)wait;
  /* (behind the exit's own dip) */
  const int in_sound = is_track(out_d + 100 * 2, from + 100, wait - 100, 0, 1) &&
                       is_track(out_d + wait * 2, beat_at(30), 60 * PER - wait, 1, 0);
  CHECK(
      waited && back && came && in_sound,
      "a loop left that ran in SLIP while a cue waits: the track is back at once, 0.3 of a beat elsewhere, and the cue comes on the track's beat");
}

/* a hot loop's button in SLIP: a plain cue's, as on a CDJ (FINDINGS Addendum 107 §3d). Let go before its turn, it does
 * not come; held through its turn, it plays past the loop's end, and with the button the track is back */
static void tapped_in_slip(void) {
  static mdj_deck_t d, t;
  int good = 0;
  for (int k = 0; k < 2; k++) {
    deck_at(&d, noise, 20.3);
    mdj_slip_set(&d, 1);
    twin_of(&t, &d);
    d.hot[0] = beat_at(8);
    d.hot_out[0] = beat_at(9);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, k ? 200 * PER : 10 * PER);
    const int as_told = k ? !d.loop_active && d.slipping && mdj_pos(&d) > beat_at(9) + 1000 : !d.slipping;
    mdj_hot_release(&d, 0);
    play(&d, out_d, k ? 100 * PER : 290 * PER);
    play(&t, out_t, 300 * PER);
    good += as_told && !d.loop_active && is_back(&d, &t) && !d.jump.busy;
  }
  CHECK(
      good == 2,
      "a hot loop's button in SLIP: tapped before its turn it does not come, and held it plays past the loop's end, until the track is back with the button (%d of 2)",
      good);
}

/* with MASTER TEMPO, pressed all over the stretcher's sequence: where that is played out just before a jump, the last
 * frames go straight on without the clock, and count for the track behind all the same. Two cues, one after the other:
 * the first jump begins the slip, the second is made in it */
static void slip_counts_on(void) {
  static mdj_deck_t d, t;
  int back = 0;
  double worst = 0;
  for (int k = 0; k < 40; k++) {
    const how_t h = {126, 44100, k & 1 ? 6 : -4, 1, 0, 0};
    fresh(&d, noise, &h, &G126, beat_at(20 + k / 40.0));
    play(&d, out_d, 30 * PER);
    mdj_slip_set(&d, 1);
    twin_of(&t, &d);
    d.hot[0] = beat_at(8);
    d.hot[1] = beat_at(40.3);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 110 * PER);
    if (k & 2)
      mdj_hot_press(&d, 1, 0);
    play(&d, out_d, 110 * PER);
    mdj_hot_release(&d, 0);
    mdj_hot_release(&d, 1);
    play(&d, out_d, 110 * PER);
    play(&t, out_t, 330 * PER);
    const double apart = fabs((double)mdj_deck_heard_pos(&d) - mdj_deck_heard_pos(&t));
    if (apart > worst)
      worst = apart;
    back += !d.slipping && apart <= 4;
  }
  CHECK(
      back == 40,
      "SLIP with MASTER TEMPO, one cue held or two, pressed at forty places: the track is back where it would have been, to %.0f frames (%d of 40)",
      worst, back);
}

/* with MASTER TEMPO in VINYL's start: the track is so many frames further back in what the stretcher holds than it
 * would be at the tempo */
static double still_slow(const mdj_deck_t *d) {
  if (!mdj_deck_on_stretch(d))
    return 0;
  const double held = mdj_kl_avail(&d->kl) - mdj_kl_heard_nom_q16(&d->kl) / 65536.0;
  return held * d->clk.base_q16 / 65536 - mdj_deck_stretch_lag(d) / ONE;
}

/* a slip that begins while VINYL's start still spins up: its background runs at the tempo from there on, as a CDJ's
 * does (measured with a loop and with a hot cue, 6 of 6), and is ahead of a deck that has only been played by what that
 * has still to lose in its spin-up */
static void begun_in_the_start(void) {
  static mdj_deck_t d, t;
  static const char *const what[5] = {"a hot cue held", "AUTO LOOP", "an active loop", "a loop set before PLAY", "REV"};
  char off[200] = "";
  double worst = 0;
  int spun = 0; /* (so often the start had still something to cost) */
  for (int w = 0; w < 5; w++) {
    double most = 0;
    for (int k = 0; k < 8; k++) {
      /* MASTER TEMPO off and on; left while it still spins up, and long after; begun at two places of the start */
      const how_t h = {126, 44100, 6, k & 1, 0, 0};
      mdj_deck_t *both[2] = {&d, &t};
      for (int i = 0; i < 2; i++) {
        mdj_deck_t *q = both[i];
        fresh(q, noise, &h, &G126, beat_at(20.3));
        q->clk.playing = 0;
        q->vinyl = 1;
        q->start_frames = 44100;
        q->hot[0] = beat_at(8);
        mdj_slip_set(q, 1);
        if (w == 2 && !i) {
          q->mem_n = 1;
          q->mem_in[0] = beat_at(20.3) + 4500; /* (further on than the stretcher takes at once) */
          q->mem_out[0] = q->mem_in[0] + BEAT;
          q->mem_active[0] = 1;
        }
        if (w == 3 && !i)
          put_loop(q, beat_at(20), beat_at(21), 1);
        mdj_play_pause(q);
      }
      /* what the start still costs the twin as the slip begins: with PLAY, with the key, or as the deck comes by the
       * active loop */
      const int left_early = k & 4, key = k & 2 ? 60 : 25, on = left_early ? 60 : 300;
      double lost = mdj_ramp_cost(&t), ahead = 0;
      for (int period = 0; period < key + on; period++) {
        if (w == 0 && period == key)
          mdj_hot_press(&d, 0, 0);
        if (w == 1 && period == key)
          mdj_auto_loop_key(&d, 1);
        if (w == 4 && period == key)
          mdj_reverse(&d, 1);
        const int slips = d.slipping;
        play(&d, out_d, PER);
        play(&t, out_t, PER);
        if (!slips)
          lost = mdj_ramp_cost(&t);
        /* (a hot cue sounds from the key on, and what the clock had rendered before that is not heard any more. In that
         * the start has cost something, too) */
        if (w == 0 && period == key - 1)
          ahead = still_slow(&t);
      }
      lost += ahead;
      spun += lost > 1000 && d.slipping;
      d.mem_active[0] = 0;
      d.quantize = 0; /* (the way back at once) */
      if (w == 0)
        mdj_hot_release(&d, 0);
      else if (w == 4)
        mdj_reverse(&d, 0);
      else
        mdj_loop_exit(&d);
      play(&d, out_d, 200 * PER);
      play(&t, out_t, 200 * PER);
      const double apart = fabs((double)mdj_deck_heard_pos(&d) - mdj_deck_heard_pos(&t) - lost);
      if (apart > most)
        most = apart;
    }
    snprintf(off + strlen(off), sizeof off - strlen(off), "%s%s %.0f", w ? ", " : "", what[w], most);
    if (most > worst)
      worst = most;
  }
  CHECK(
      worst <= 30 && spun == 40,
      "a slip begun while VINYL's start of a second spins up, left in it or later: the track is back on a line that ran at the tempo from the slip's beginning on, to a millisecond (frames off: %s)",
      off);
}

/* a hand on the platter for so many periods, still ... */
static void rests(mdj_deck_t *d, int periods) {
  for (int i = 0; i < periods; i++) {
    for (int read = 0; read < 6; read++)
      mdj_jog(d, 0, 967, 1);
    play(d, out_d, PER);
  }
}

/* ... and gone */
static void hand_rests(mdj_deck_t *d, int periods) {
  rests(d, periods);
  mdj_jog(d, 0, 967, 0);
}

/* A slip's background is the track, and nothing that the deck does in front of it touches it. What a hand on the
 * platter costs the deck, its brake and its spin-up, is over when the track comes back, however soon that is; and a
 * hand that only rests there, without a single count, is a slip as well */
static void in_front_of_the_track(void) {
  static mdj_deck_t d, t;
  static const char *const what[4] = {"in a loop", "... out of it while the deck still spins up",
                                      "on a cue held in SLIP PAUSE", "alone, STOP TIME half a second"};
  char off[200] = "";
  double worst = 0;
  for (int w = 0; w < 4; w++) {
    double most = 0;
    for (int k = 0; k < 4; k++) {
      /* MASTER TEMPO off and on; begun in VINYL's start of a second, and long after it */
      const how_t h = {126, 44100, 6, k & 1, 0, 0};
      mdj_deck_t *both[2] = {&d, &t};
      for (int i = 0; i < 2; i++) {
        mdj_deck_t *q = both[i];
        fresh(q, noise, &h, &G126, beat_at(20.3));
        q->clk.playing = 0;
        q->quantize = 0;
        q->vinyl = 1;
        q->start_frames = w < 3 ? 44100 : 0;
        q->brake_frames = w < 3 ? 0 : 22050;
        q->hot[0] = beat_at(8);
        mdj_slip_set(q, 1);
        mdj_play_pause(q);
        play(q, out_d, (k & 2 ? 60 : 300) * PER);
      }
      /* The slip begins here, and runs at the tempo: so much does the start still cost a deck without it. After PAUSE
       * and a hot cue that counts from the frame that is heard, for the stretcher begins afresh */
      const double lost = mdj_ramp_cost(&t) + (w == 2 ? (double)mdj_deck_shown_pos(&t) - mdj_deck_heard_pos(&t) : 0);
      int on = 60 + 40 + (w == 1 ? 20 : 200);
      if (w == 2) {
        mdj_play_pause(&d);
        mdj_hot_press(&d, 0, 0);
      } else if (w < 2)
        mdj_auto_loop_key(&d, 1);
      play(&d, out_d, 60 * PER);
      hand_rests(&d, 40);
      play(&d, out_d, (uint32_t)(on - 100) * PER);
      if (w == 2)
        mdj_hot_release(&d, 0);
      else if (w < 2)
        mdj_loop_exit(&d);
      play(&d, out_d, 200 * PER);
      play(&t, out_t, (uint32_t)(on + 200) * PER);
      const double apart = fabs((double)mdj_deck_heard_pos(&d) - mdj_deck_heard_pos(&t) - lost);
      most = apart > most ? apart : most;
    }
    snprintf(off + strlen(off), sizeof off - strlen(off), "%s%s %.0f", w ? ", " : "", what[w], most);
    worst = most > worst ? most : worst;
  }
  CHECK(
      worst <= 30,
      "SLIP, and a hand on the platter for a quarter of a second in front of it: the track is back where it would have been, to a millisecond (frames off: %s)",
      off);
}

/* what holds a slip: hot cue A or B, a loop, a hand that turns the platter, SLIP PAUSE, REV; it begins, or is let go */
enum holder_e { PAD_A, PAD_B, LOOP, HAND, PAUSE, REVERSE };

static void holds(mdj_deck_t *d, int what, int on) {
  if (what <= PAD_B && on)
    mdj_hot_press(d, what, 0);
  else if (what <= PAD_B)
    mdj_hot_release(d, what);
  else if (what == LOOP && on)
    mdj_auto_loop_key(d, 1);
  else if (what == LOOP)
    mdj_loop_exit(d);
  else if (what == HAND)
    mdj_jog(d, on ? 3 : 0, 5805, on);
  else if (what == PAUSE)
    mdj_play_pause(d);
  else
    mdj_reverse(d, on);
}

/* two decks alike, one with SLIP on */
static void slip_and_twin(mdj_deck_t *d, mdj_deck_t *t, int mt, int quantize) {
  const how_t h = {126, 44100, 6, mt, 0, 0};
  mdj_deck_t *both[2] = {d, t};
  for (int i = 0; i < 2; i++) {
    fresh(both[i], noise, &h, &G126, beat_at(20.3));
    both[i]->vinyl = 1;
    both[i]->quantize = quantize;
    both[i]->ticks_per_rev = 3840;
    both[i]->hot[0] = beat_at(60);
    both[i]->hot[1] = beat_at(3);
  }
  mdj_slip_set(d, 1);
}

static void both_play(mdj_deck_t *d, mdj_deck_t *t, int periods) {
  play(d, out_d, (uint32_t)periods * PER);
  play(t, out_t, (uint32_t)periods * PER);
}

static double beside_twin(const mdj_deck_t *d, const mdj_deck_t *t) {
  return fabs((double)mdj_deck_heard_pos(d) - mdj_deck_heard_pos(t));
}

/* One slip is over, and the next begins before another block of sound. With QUANTIZE the way back of a hot cue waits
 * for its beat, and a key that comes before that brings the track back at once. The track runs on from its own place,
 * and not from one that was ahead by what the stretcher held. The same behind a jump of the DJ's */
static void one_slip_after_another(void) {
  static const struct {
    int first, second, waits;
  } pairs[9] = {{PAD_A, LOOP, 1}, {PAD_A, PAUSE, 1}, {PAD_A, HAND, 1}, {PAD_A, REVERSE, 1}, {PAD_A, PAD_B, 0},
                {LOOP, LOOP, 0},  {HAND, PAD_B, 0},  {PAD_A, HAND, 0}, {PAUSE, PAD_B, 0}};

  static mdj_deck_t d, t;
  double worst = 0, jumped = 0;
  int n = 0;
  for (int k = 0; k < 9 * 2 * 8; k++) {
    const int first = pairs[k % 9].first, second = pairs[k % 9].second, waits = pairs[k % 9].waits, turn = k / 18;
    slip_and_twin(&d, &t, k / 9 % 2, waits);
    both_play(&d, &t, 40 + 3 * turn);
    holds(&d, first, 1);
    both_play(&d, &t, 170 + 5 * turn);
    holds(&d, first, 0);
    if (waits)
      both_play(&d, &t, 1 + turn);
    if (waits && d.jump.what != MDJ_JUMP_SLIP)
      continue;
    holds(&d, second, 1);
    both_play(&d, &t, 90);
    holds(&d, second, 0);
    both_play(&d, &t, 100);
    worst = fmax(worst, beside_twin(&d, &t));
    n++;
  }
  for (int k = 0; k < 2 * 3; k++) {
    slip_and_twin(&d, &t, k & 1, 0);
    both_play(&d, &t, 60);
    mdj_beat_jump(&d, 8);
    mdj_beat_jump(&t, 8);
    holds(&d, k < 2 ? HAND : k < 4 ? LOOP : PAD_B, 1);
    both_play(&d, &t, 90);
    holds(&d, k < 2 ? HAND : k < 4 ? LOOP : PAD_B, 0);
    both_play(&d, &t, 100);
    jumped = fmax(jumped, beside_twin(&d, &t));
  }
  CHECK(
      n > 100 && worst <= 30 && jumped <= 30,
      "SLIP, one slip right after another, KEYLOCK off and on, %d in nine ways, four of them before the first one's way back has its beat: the track is back where a deck is that only plays (%.0f frames off at most); and a slip right behind BEAT JUMP (%.0f)",
      n, worst, jumped);
}

/* SLIP PAUSE with a STOP TIME, KEYLOCK or KEY SHIFT on: the brake ends in the middle of what the stretcher takes, and
 * the track runs on behind it, through the silence or a SEARCH that is held */
static void pause_with_a_brake(void) {
  static mdj_deck_t d, t;
  double worst = 0;
  for (int k = 0; k < 3 * 8; k++) {
    slip_and_twin(&d, &t, k % 3 != 2, 0);
    d.brake_frames = t.brake_frames = 22050 - 700 * (k / 3);
    if (k % 3) { /* (KEY SHIFT too; and alone) */
      mdj_key_shift_set(&d, k / 3 - 4);
      mdj_key_shift_set(&t, k / 3 - 4);
    }
    both_play(&d, &t, 40 + 7 * (k / 3));
    mdj_play_pause(&d);
    mdj_search(&d, k / 3 & 1);
    both_play(&d, &t, 130 + 11 * (k / 3));
    mdj_search(&d, 0);
    mdj_play_pause(&d);
    both_play(&d, &t, 100);
    worst = fmax(worst, beside_twin(&d, &t));
  }
  CHECK(
      worst <= 30,
      "SLIP PAUSE with a STOP TIME of 0.4 to 0.5 s, KEYLOCK, KEY SHIFT, both, with SEARCH held in it and without: PLAY, and the track is where it would have been (%.0f frames off at most)",
      worst);
}

/* What held the slip is let go under a hand that rests on the platter: a loop, a hot cue, SLIP PAUSE. The hand holds
 * the slip from there on, and the track is back on its line when it goes, however long it stays */
static void let_go_under_a_hand(void) {
  static const int HOLDS[3] = {LOOP, PAD_A, PAUSE}, STAYS[3] = {34, 86, 172};
  static mdj_deck_t d, t;
  double worst = 0;
  for (int k = 0; k < 3 * 3 * 4; k++) {
    const int what = HOLDS[k % 3], stays = STAYS[k / 3 % 3];
    slip_and_twin(&d, &t, k / 9 & 1, 0);
    d.brake_frames = k / 9 & 2 ? 22050 : 0;
    both_play(&d, &t, 50);
    holds(&d, what, 1);
    both_play(&d, &t, 50);
    rests(&d, 50);
    holds(&d, what, 0);
    play(&d, out_d, PER); /* (a block before the hand is read again) */
    rests(&d, stays);
    mdj_jog(&d, 0, 967, 0);
    play(&t, out_t, (uint32_t)(50 + 1 + stays) * PER);
    both_play(&d, &t, 100);
    worst = fmax(worst, beside_twin(&d, &t));
  }
  /* (or SLIP itself comes on under it: the track runs on from there) */
  slip_and_twin(&d, &t, 0, 0);
  mdj_slip_set(&d, 0);
  d.brake_frames = 22050;
  play(&d, out_d, 50 * PER);
  rests(&d, 50);
  mdj_slip_set(&d, 1);
  const double line = d.clk.pos / ONE + (86 + 100) * PER * (d.clk.pitch_q16 / 65536.0);
  hand_rests(&d, 86);
  play(&d, out_d, 100 * PER);
  worst = fmax(worst, fabs(d.clk.pos / ONE - line));
  CHECK(
      worst <= 30,
      "SLIP, a hand at rest on the platter for 0.2 to 1 s after EXIT, a hot cue's button or a slip pause was let go under it, or SLIP switched on, with a STOP TIME and without: the track is where it would have been (%.0f frames off at most)",
      worst);
}

/* a cue held in SLIP, BEAT JUMP pressed, and the button let go before that has its turn: the track is back on the beat,
 * and nothing is left slipping */
static void slip_beat_jump(void) {
  static mdj_deck_t d, t;
  deck_at(&d, noise, 20.3);
  mdj_slip_set(&d, 1);
  twin_of(&t, &d);
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 100 * PER);
  const int held = d.slipping && d.slip_pad == 1;
  mdj_beat_jump(&d, 4);
  play(&d, out_d, 5 * PER);
  const int waits = d.jump.what == MDJ_JUMP_BEATS && mdj_jump_waits(&d);
  mdj_hot_release(&d, 0);
  play(&d, out_d, 120 * PER);
  play(&t, out_t, 225 * PER);
  CHECK(held && waits && is_back(&d, &t) && !d.slipping && !d.jump.what,
        "a cue held in SLIP, BEAT JUMP, and the button let go before its turn: the track is back on the beat");
}

/* no finger is on the button any more, and SLIP is switched on or the track is searched before the way back: nothing is
 * left slipping */
static void slip_let_go(void) {
  static mdj_deck_t d, t;
  int good = 0;
  for (int k = 0; k < 3; k++) {
    /* SLIP switched on while the cue waits, its button let go before that; held; let go and pressed once more */
    const int held = k > 0;
    deck_at(&d, noise, 20.3);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    if (k != 1)
      mdj_hot_release(&d, 0);
    if (k == 2)
      mdj_hot_press(&d, 0, 0);
    mdj_slip_set(&d, 1);
    play(&d, out_d, 100 * PER);
    good += d.slipping == held && d.slip_pad == held && mdj_pos(&d) > beat_at(8) && mdj_pos(&d) < beat_at(10);
  }
  CHECK(
      good == 3,
      "SLIP switched on while a cue waits: its button already let go, the deck stays with the cue; held, or pressed once more, the track is back after it (%d of 3)",
      good);
  int back = 0;
  for (int k = 0; k < 5; k++) {
    /* the cue let go, and before the way back SEARCH, REV, BEAT JUMP, TRACK SEARCH to the start, RELOOP */
    deck_at(&d, noise, 20.3);
    mdj_slip_set(&d, 1);
    twin_of(&t, &d);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 100 * PER);
    mdj_hot_release(&d, 0);
    play(&d, out_d, 5 * PER);
    play(&t, out_t, 105 * PER);
    const int waits = d.slipping && mdj_jump_waits(&d);
    if (k == 0)
      search_twice(&d);
    if (k == 1)
      turned(&d);
    /* (REV goes back from where the track is; let go, it brings the deck back by itself) */
    const int from_there = k != 1 || (d.reverse && mdj_pos(&d) == mdj_pos(&t));
    if (k == 1)
      turns(&d, 0);
    if (k == 2)
      mdj_beat_jump(&d, 4);
    if (k == 3)
      to_the_start(&d);
    if (k == 4)
      reloop_(&d);
    const int there = k == 3 || is_back(&d, &t);
    play(&d, out_d, 100 * PER);
    back += waits && there && from_there && d.slipping == (k == 4) && d.loop_active == (k == 4) && !d.jump.what &&
            (k != 3 || mdj_pos(&d) < beat_at(2));
  }
  CHECK(
      back == 5,
      "a cue let go, and SEARCH, REV, BEAT JUMP or RELOOP before the way back: the track is back first, and the key acts there; put to its start: that is the track now (%d of 5)",
      back);
}

static void slip_and_the_rest(void) {
  static mdj_deck_t d, t;
  deck_at(&d, noise, 20.3);
  mdj_slip_set(&d, 1);
  twin_of(&t, &d);
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 10 * PER);
  mdj_hot_release(&d, 0);
  play(&d, out_d + 10 * PER * 2, 170 * PER);
  play(&t, out_t, 180 * PER);
  CHECK(!memcmp(out_d, out_t, 180 * PER * 4) && !d.slipping,
        "let go before its turn: it does not come, and the music has not changed by a bit");
  int back = 0;
  for (int k = 0; k < 6; k++) {
    /* let go, and before the way back: PAUSE in CDJ mode, CUE, SLIP off, AUTO LOOP, LOOP IN, LOOP OUT */
    deck_at(&d, noise, 20.3);
    mdj_slip_set(&d, 1);
    twin_of(&t, &d);
    d.vinyl = 0;
    d.cue = beat_at(15);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    play(&d, out_d, 100 * PER);
    mdj_hot_release(&d, 0);
    play(&d, out_d, 5 * PER);
    play(&t, out_t, 105 * PER);
    const int waits = d.slipping && mdj_jump_waits(&d);
    if (k == 0)
      mdj_play_pause(&d);
    if (k == 1)
      mdj_cue_press(&d);
    if (k == 2)
      mdj_slip_set(&d, 0);
    if (k == 3)
      mdj_auto_loop(&d, 1);
    if (k == 4)
      mdj_loop_in(&d);
    if (k == 5) {
      d.loop_in = beat_at(20);
      mdj_loop_out(&d);
    }
    const int there = k == 1 ? !d.clk.playing && mdj_pos(&d) == beat_at(15) : is_back(&d, &t);
    if (k == 4)
      back += waits && there && d.loop_in > beat_at(20);
    else if (k == 3 || k == 5) { /* (a loop of the track's, in SLIP) */
      const int64_t apart = (int64_t)mdj_deck_heard_pos(&d) - mdj_deck_heard_pos(&t);
      const int of_the_track = d.loop_active && d.slipping && d.loop_in >= beat_at(20) && d.loop_out > beat_at(21) &&
                               d.loop_out < beat_at(30) && apart >= -3 && apart <= 3;
      play(&d, out_d, 200 * PER);
      play(&t, out_t, 200 * PER);
      mdj_loop_exit(&d);
      back += waits && of_the_track && is_back(&d, &t);
    } else
      back += waits && there && !d.slipping;
  }
  CHECK(
      back == 6,
      "PLAY/PAUSE, CUE, SLIP off, AUTO LOOP, LOOP IN or LOOP OUT before the way back: the track is back at once, and the key acts there (%d of 6)",
      back);
  deck_at(&d, noise, 20.3);
  mdj_slip_set(&d, 1);
  twin_of(&t, &d);
  mdj_auto_loop(&d, 1);
  play(&d, out_d, 200 * PER);
  const int slips = d.slipping;
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  play(&d, out_d, 5 * PER);
  mdj_hot_release(&d, 0);
  play(&d, out_d, 100 * PER);
  play(&t, out_t, 305 * PER);
  CHECK(slips && is_back(&d, &t),
        "a cue tapped out of a loop in SLIP: the loop is over, and the track is back on the next beat");
}

static void part6(void) {
  printf("[6] SLIP\n");
  slip_and_back();
  slip_with_two_fingers();
  loop_left_in_slip();
  tapped_in_slip();
  slip_counts_on();
  begun_in_the_start();
  in_front_of_the_track();
  one_slip_after_another();
  pause_with_a_brake();
  let_go_under_a_hand();
  slip_let_go();
  slip_beat_jump();
  slip_and_the_rest();
}

/* ---- [7] ---- */
/* a running loop's last millisecond, where its end's fade sounds already, and a key that takes the end away: the
 * largest step then, on a track of one level */
static int biggest_step(const int16_t *o, uint32_t n) {
  int most = 0;
  for (uint32_t i = 1; i < n; i++) {
    const int step = abs(o[i * 2] - o[i * 2 - 2]);
    if (step > most)
      most = step;
  }
  return most;
}

static void loops_last_millisecond(void) {
  static mdj_deck_t d;
  static const char *const what[10] = {"a hot cue",
                                       "EXIT",
                                       "LOOP IN",
                                       "AUTO LOOP 4",
                                       "LOOP 2X",
                                       "BEAT LOOP's bigger size",
                                       "LOOP 2X, the loop halved twice before and its beat still playing out,",
                                       "LOOP ROLL of 1/2 beat, a new loop from that beat on,",
                                       "LOOP IN while CUE is held",
                                       "LOOP IN while PAUSE brakes"};
  for (int w = 0; w < 10; w++) {
    int most = 0, back = 1;
    for (int before = 0; before <= 60; before++) {
      deck_at(&d, level, 21);
      put_loop(&d, beat_at(w == 6 ? 18 : 20), beat_at(22), 1);
      if (w == 6) {
        d.clk.pos = (int64_t)beat_at(21.5) << 32;
        mdj_loop_halve(&d);
        mdj_loop_halve(&d);
      }
      d.hot[0] = beat_at(8.5);
      d.clk.pos = (int64_t)(beat_at(22) - 200 - (uint32_t)before) << 32;
      d.cue_held = w == 8;
      if (w == 9) {
        d.vinyl = 1;
        d.brake_frames = 44100 * 4;
        mdj_play_pause(&d);
      }
      mdj_deck_render(&d, out_d, 200);
      if (w == 0)
        mdj_hot_press(&d, 0, 0);
      if (w == 1)
        mdj_loop_exit(&d);
      if (w == 2 || w > 7)
        mdj_loop_in(&d);
      if (w == 3)
        mdj_auto_loop_key(&d, 4);
      if (w == 4 || w == 6)
        mdj_loop_double(&d);
      if (w == 5) {
        d.autoloop_i = 3;
        mdj_beat_loop_size(&d, 1);
      }
      if (w == 7)
        mdj_auto_loop(&d, -2);
      play(&d, out_d + 200 * 2, 4 * PER);
      const int step = biggest_step(out_d, 200 + 4 * PER);
      if (step > most)
        most = step;
      /* (as it brakes, it stands between two frames) */
      back &= abs(out_d[(200 + 4 * PER) * 2 - 2] - 16000) <= (w == 9 ? 16 : 0);
    }
    CHECK(
        most > 500 && most <= 546 && back,
        "%s pressed in a loop's last frames, 0 to 60 before its end: the sound comes up again from as far as it had gone (the largest step %d; the loop's own 545)",
        what[w], most);
  }
  int left = 0;
  for (int k = 0; k < 2; k++) {
    /* the fade-in of SLIP's return from a loop, and of such a key, gone back before by SEARCH, and passed again */
    deck_at(&d, level, 21.5);
    if (!k)
      mdj_slip_set(&d, 1);
    put_loop(&d, beat_at(20), beat_at(22), 1);
    d.slipping = !k;
    d.clk.pos = (int64_t)(beat_at(22) - (k ? 220 : 9000)) << 32;
    mdj_deck_render(&d, out_d, 200);
    mdj_loop_exit(&d);
    mdj_deck_render(&d, out_d, 60);
    mdj_search(&d, -1);
    play(&d, out_d, 10 * PER);
    mdj_search(&d, 0);
    play(&d, out_t, 100 * PER);
    left += biggest_step(out_t, 100 * PER) > 3;
  }
  CHECK(
      !left,
      "the music taken back before such a fade-in, and played over that place again: no fade there (%d of 2 have one)",
      left);
}

static void part7(void) {
  static mdj_deck_t d;
  static int16_t loops[88], jumps[88];
  printf("[7] the edge\n");
  deck_at(&d, level, 20.5);
  put_loop(&d, beat_at(20), beat_at(21), 1);
  play(&d, out_d, 60 * PER);
  for (int i = 0; i < 88; i++)
    loops[i] = out_d[(BEAT / 2 - 44 + i) * 2];
  deck_at(&d, level, 20.5);
  d.hot[0] = beat_at(8);
  mdj_hot_press(&d, 0, 0);
  const int32_t at = play(&d, out_d, 60 * PER);
  for (int i = 0; i < 88; i++)
    jumps[i] = out_d[(at - 44 + i) * 2];
  CHECK(at == BEAT / 2 && !memcmp(loops, jumps, sizeof loops) && loops[43] == 0 && loops[0] > 15900 &&
            loops[87] == 16000,
        "the 88 frames round a jump that waited are those round a loop's repeat, value for value: down to 0, and up");
  int same = 1;
  memcpy(out_f, out_d, 60 * PER * 4);
  for (int block = 1; block <= 64; block = block * 2 + 1) { /* the sound does not depend on the blocks it is asked in */
    deck_at(&d, level, 20.5);
    d.hot[0] = beat_at(8);
    mdj_hot_press(&d, 0, 0);
    for (int done = 0; done < 60 * PER; done += block)
      mdj_deck_render(&d, out_t + done * 2, (uint32_t)block);
    same &= !memcmp(out_t, out_f, 60 * PER * 4);
  }
  CHECK(same, "... and the same in blocks of 1 to 63 frames");
  loops_last_millisecond();
}

/* ---- [8] ---- */
static void part8(void) {
  static mdj_deck_t d;
  printf("[8] the track's end\n");
  int good = 1;
  for (int mt = 0; mt < 2; mt++)
    for (int k = 1; k < 5; k++) {
      deck_at(&d, noise, 40.3);
      if (mt) {
        mdj_master_tempo(&d, 1);
        play(&d, out_d, 40 * PER);
      }
      const uint32_t here = mdj_deck_shown_pos(&d);
      double len;
      const double wait = (1 - in_beat(&G126, here, &len)) * BEAT;
      d.clk.src_frames = here + (uint32_t)(wait * k / 5) + 2; /* the track is over before the beat */
      d.hot[0] = beat_at(8);
      mdj_hot_press(&d, 0, 0);
      const int late = d.jump.left < (int64_t)(wait - 2) << 32;
      const int32_t at = play(&d, out_d, 200 * PER);
      good &= !late && at >= 0 && fabs(at - wait) <= 2 && d.clk.playing && !d.clk.ended && d.jump_kept_beat &&
              mdj_pos(&d) > beat_at(8);
      /* (what the stretcher still held is over by then) */
      for (int32_t i = (int32_t)(wait * k / 5) + 4800; i < at; i++)
        good &= !out_d[i * 2];
    }
  CHECK(
      good,
      "it comes before the jump: silence, and the jump on the beat; the deck plays on, and nobody is told that the track ended");
}

/* ---- [9] ---- */
/* a loop of `beats` that runs, made `left` long at place `at` of it. The sound is worked out from the track: to its new
 * end, or, with that behind, to the end of the beat that runs, in a loop shorter than one to its old end; then from the
 * start again and again, each turn with the loops' edge. 0: another sound, or another loop */
enum { HALF_KEY, SIZE_KEY, AUTO_KEY }; /* LOOP 1/2X, BEAT LOOP's smaller size, an AUTO LOOP button */

static int beats_key(double beats) {
  return beats >= 1 ? (int)beats : -(int)(1 / beats);
}

static int resized(mdj_deck_t *d, const int16_t *src, double beats, double left, int by, double at) {
  deck_at(d, src, 20 + at);
  put_loop(d, beat_at(20), beat_at(20 + beats), 1);
  d->autoloop_i = 0;
  while (MDJ_LOOP_SIZES_Q[d->autoloop_i] < beats * 4)
    d->autoloop_i++;
  const int steps = (int)floor(log2(beats / left) + 0.5);
  if (by == SIZE_KEY)
    mdj_beat_loop_size(d, -steps);
  else if (by == AUTO_KEY)
    mdj_auto_loop_key(d, beats_key(left));
  else
    for (int i = 0; i < steps; i++)
      mdj_loop_halve(d);
  /* (its button is lit, and ends it) */
  if (by == AUTO_KEY && d->auto_in != beat_at(20))
    return 0;
  if (d->loop_in != beat_at(20) || d->loop_out - d->loop_in != (uint32_t)(left * BEAT))
    return 0;
  const int frames = (int)((left + 2) * BEAT / PER) * PER;
  play(d, out_d, (uint32_t)frames);
  /* the first beat with the edge's length to go; at the latest where it would have turned anyway */
  const double turn = ceil(at + 45.0 / BEAT);
  uint32_t p = beat_at(20 + at), end = at < left ? beat_at(20 + left) : beat_at(20 + (turn < beats ? turn : beats));
  int up = 44;
  for (int32_t i = 0; i < frames; i++) {
    const int down = (int)(end - 1 - p);
    if (!is_faded(out_d + i * 2, src + p * 2, down < up ? down : up))
      return 0;
    if (up < 44)
      up++;
    if (++p == end) {
      p = beat_at(20);
      end = beat_at(20 + left);
      up = 1;
    }
  }
  return 1;
}

static void resized_everywhere(void) {
  static mdj_deck_t d;

  static const struct {
    const char *what;
    double beats, left;
    int by;
  } ways[] = {{"8 beats to 4, LOOP 1/2X", 8, 4, HALF_KEY},
              {"4 to 2, LOOP 1/2X", 4, 2, HALF_KEY},
              {"4 to 2, the smaller size", 4, 2, SIZE_KEY},
              {"4 to 1, two sizes smaller", 4, 1, SIZE_KEY},
              {"2 to 1, LOOP 1/2X", 2, 1, HALF_KEY},
              {"1 to 1/2, LOOP 1/2X", 1, 0.5, HALF_KEY},
              {"1 to 1/2, the smaller size", 1, 0.5, SIZE_KEY},
              {"1/2 to 1/4, LOOP 1/2X", 0.5, 0.25, HALF_KEY},
              {"8 beats to 4, AUTO LOOP 4", 8, 4, AUTO_KEY},
              {"4 to 2, AUTO LOOP 2", 4, 2, AUTO_KEY},
              {"4 to 1, AUTO LOOP 1", 4, 1, AUTO_KEY},
              {"1 to 1/4, AUTO LOOP 1/4", 1, 0.25, AUTO_KEY},
              {"2 beats to 4, AUTO LOOP 4", 2, 4, AUTO_KEY},
              {"1/2 to 4, AUTO LOOP 4", 0.5, 4, AUTO_KEY},
              {"1/8 to 1/2, AUTO LOOP 1/2", 0.125, 0.5, AUTO_KEY},
              {"a loop of 2 beats set by hand, AUTO LOOP 2", 2, 2, AUTO_KEY}};

  for (unsigned i = 0; i < sizeof ways / sizeof *ways; i++) {
    int good = 0, n = 0;
    const int places = ways[i].beats < 4 ? 16 : (int)ways[i].beats * 4;
    for (int k = 0; k < places; k++) {
      n++;
      good += resized(&d, noise, ways[i].beats, ways[i].left, ways[i].by, (k + 0.5) * ways[i].beats / places);
    }
    static const char *const then[2] = {
        "in the part that goes the music plays the beat out, or that loop, and then begins at the loop's start; in the part that stays nothing changes",
        "the music plays on without a step to the new end, and then begins at the loop's start"};
    CHECK(good == n, "%s, at %d places: %s: %d to the bit", ways[i].what, n, then[ways[i].left >= ways[i].beats], good);
  }
  CHECK(
      resized(&d, noise, 4, 2, 0, 2 + 30.0 / BEAT) && resized(&d, noise, 4, 2, 0, 3 - 20.0 / BEAT) &&
          resized(&d, noise, 4, 2, 0, 4 - 20.0 / BEAT),
      "30 frames behind the new end, 20 before the end of a beat (that one is too near for the edge: the next), 20 before the old end (its edge runs on)");
}

static void halved_in_its_beat(void) {
  static mdj_deck_t d, t;
  int off = 0;
  for (int k = 0; k < 64; k++) {
    const how_t h = {126, 44100, k & 1 ? 8 : -8, k >> 1 & 1, 0, 0};
    fresh(&d, noise, &h, &G126, beat_at(20 + 2.03 + (k >> 2) / 8.0));
    put_loop(&d, beat_at(20), beat_at(24), 1);
    twin_of(&t, &d);
    mdj_loop_halve(&d);
    play(&d, out_d, 400 * PER);
    play(&t, out_t, 400 * PER);
    double len;
    double a = in_beat(&G126, mdj_deck_shown_pos(&d), &len) - in_beat(&G126, mdj_deck_shown_pos(&t), &len);
    a = (a - floor(a + 0.5)) * BEAT;
    off += fabs(a) > 3 || !d.loop_active || mdj_pos(&d) >= d.loop_out;
  }
  CHECK(
      !off,
      "at +8 and -8 %%, with MASTER TEMPO and without: 400 periods later it stands in its beat where the deck stands that was let be (%d of 64 do not)",
      off);
}

/* 8 beats made 4, pressed at 5.3 of them: the pass that runs ends at 6, and then the loop's start is heard */
#define PRESSED beat_at(25.3)
#define OUT_AT  (beat_at(26) - PRESSED)

static void eight_to_four(mdj_deck_t *d) {
  deck_at(d, noise, 25.3);
  put_loop(d, beat_at(20), beat_at(28), 1);
  mdj_loop_halve(d);
}

static int is_played_out(void) {
  return is_track(out_d, PRESSED, OUT_AT - 44, 0, 0) &&
         is_track(out_d + (OUT_AT + 44) * 2, beat_at(20) + 44, 30 * PER, 0, 0);
}

/* what the output clock is told of the loop's end, by which the beats behind it are sent */
static void its_end_told(void) {
  static mdj_deck_t d;
  eight_to_four(&d);
  play(&d, out_d, OUT_AT / PER * PER);
  const uint32_t before = mdj_loop_end(&d);
  play(&d, out_d, PER);
  CHECK(
      before == beat_at(26) && mdj_pos(&d) < beat_at(21) && mdj_loop_end(&d) == beat_at(24),
      "the loop's end is said to be where the beat ends until the music has turned round, and its own from that very period on");
}

static void a_second_key(void) {
  static mdj_deck_t d;
  eight_to_four(&d);
  play(&d, out_d, 20 * PER);
  mdj_loop_halve(&d);
  play(&d, out_d + 20 * PER * 2, 100 * PER);
  CHECK(d.loop_out == beat_at(22) && is_played_out(),
        "halved twice: the same beat is played out, then the loop of 2 beats begins");
  eight_to_four(&d);
  mdj_loop_halve(&d);
  mdj_loop_double(&d);
  play(&d, out_d, 100 * PER);
  const int outside = d.loop_out == beat_at(24) && is_played_out();
  eight_to_four(&d);
  mdj_loop_double(&d);
  play(&d, out_d, 100 * PER);
  CHECK(
      outside && is_track(out_d, PRESSED, 100 * PER, 0, 0),
      "halved and doubled again: with the playhead still outside the beat is played out; inside again nothing has happened");
}

static void left_or_turned_round(void) {
  static mdj_deck_t d;
  eight_to_four(&d);
  play(&d, out_d, 20 * PER);
  mdj_loop_exit(&d);
  play(&d, out_d + 20 * PER * 2, 100 * PER);
  mdj_auto_loop(&d, -8);
  const uint32_t in = d.loop_in;
  play(&d, out_t, 20 * PER);
  CHECK(is_track(out_d, PRESSED, 120 * PER, 0, 0) && d.loop_active && mdj_pos(&d) >= in && mdj_pos(&d) < d.loop_out,
        "left while the beat plays out: the music goes on through its end; a loop set after that knows nothing of it");
  eight_to_four(&d);
  play(&d, out_d, 20 * PER);
  const uint32_t top = mdj_pos(&d);
  turns(&d, 1);
  play(&d, out_d, 200 * PER);
  CHECK(d.loop_active && mdj_pos(&d) == top - 200 * PER,
        "REV while the beat plays out: the music runs back from there, into the loop");
  play(&d, out_d, 440 * PER);
  CHECK(mdj_pos(&d) >= beat_at(20) && mdj_pos(&d) < beat_at(24) && mdj_loop_end(&d) == beat_at(24),
        "... and stays in it, and the next pass ends at the loop's own end");
}

/* QUANTIZE off, no grid; and the new end so near that there is no time for its edge */
static void halved_as_before(void) {
  static mdj_deck_t d;
  int jumps = 0;
  for (int k = 0; k < 3; k++) {
    deck_at(&d, noise, k == 2 ? 21 - 20.0 / BEAT : 21.3);
    put_loop(&d, beat_at(20), beat_at(22), 1);
    if (k == 0)
      d.quantize = 0;
    if (k == 1)
      d.grid.n = 0;
    mdj_loop_halve(&d);
    jumps += d.dip_pre == MDJ_DIP_PRE && !d.loop_last && (k == 2) == (d.dip_land == MDJ_DIP_PHASE);
  }
  CHECK(
      jumps == 3,
      "QUANTIZE off, no grid: the CDJ's jump at once, 1.6 ms into the loop; the new end 20 frames ahead: the same jump, in phase; all as before");
}

/* what BEAT SYNC is told: nothing. Without QUANTIZE the beat is elsewhere then, and it is no timing of the DJ's own: a
 * CDJ-2000NXS2 stays in full SYNC and is back on the beat when the loop is left (FINDINGS Addendum 107 §6) */
static void whose_timing(void) {
  static mdj_deck_t d;

  static const struct {
    int quantize, by_size;
    double at;
  } told[] = {{0, 0, 3.3}, {0, 1, 3.3}, {0, 0, 0.7}, {1, 0, 3.3}, {1, 1, 0.7}};

  int right = 0;
  for (unsigned i = 0; i < sizeof told / sizeof *told; i++) {
    deck_at(&d, noise, 20 + told[i].at);
    put_loop(&d, beat_at(20), beat_at(24), 1);
    d.quantize = told[i].quantize;
    d.autoloop_i = 4;
    d.own_timing = 0;
    if (told[i].by_size)
      mdj_beat_loop_size(&d, -1);
    else
      mdj_loop_halve(&d);
    play(&d, out_d, 10 * PER);
    right += !d.own_timing && d.loop_out == beat_at(22);
  }
  CHECK(
      right == 5,
      "halved, by either key, with QUANTIZE or without, behind the new end or before it: BEAT SYNC does not take it for the DJ's own timing (%d of 5)",
      right);
}

/* LOOP ROLL sets a new loop where the music is, on its beat, whatever runs; and an AUTO LOOP button leaves a loop that
 * waits for the playhead where it is */
static void another_auto_loop(void) {
  static mdj_deck_t d;

  static const struct {
    double beats, at;
    int roll, key;
    double in, out;
  } sets[] = {{4, 2.3, 1, -2, 22, 22.5}, {4, 2.3, 1, 1, 22, 23}, {4, -0.3, 0, 2, 20, 22}, {2, -0.3, 0, 8, 20, 28}};

  int right = 0;
  for (unsigned i = 0; i < sizeof sets / sizeof *sets; i++) {
    deck_at(&d, noise, 20 + sets[i].at);
    /* (pressed before its beat: played into) */
    if (sets[i].at < 0)
      mdj_auto_loop_key(&d, (int)sets[i].beats);
    else
      put_loop(&d, beat_at(20), beat_at(20 + sets[i].beats), 1);
    if (sets[i].roll)
      mdj_auto_loop(&d, sets[i].key);
    else
      mdj_auto_loop_key(&d, sets[i].key);
    const int set = d.loop_active && d.loop_in == beat_at(sets[i].in) && d.loop_out == beat_at(sets[i].out);
    play(&d, out_d, 200 * PER);
    right += set && d.loop_active && mdj_pos(&d) >= d.loop_in && mdj_pos(&d) < d.loop_out;
  }
  CHECK(
      right == 4,
      "LOOP ROLL in a longer loop: a new loop on the beat where the music is; a smaller AUTO LOOP or a bigger one before the loop's start is reached: the start stays (%d of 4)",
      right);
}

/* QUANTIZE off, or no grid: an AUTO LOOP button in a running loop sends the music back to its start at once, whatever
 * the size, as on a CDJ. The jump is the one of a halving there: the same sound, to the bit, as LOOP 1/2X gives a deck
 * behind the new end at that very place. Then the loop runs in its new size */
static void again_at_once(void) {
  static mdj_deck_t d, t;

  static const struct {
    const char *what;
    double beats, left;
  } sizes[] = {{"a smaller size, the music in the part that stays", 4, 2},
               {"the same size, the loop set by hand", 2, 2},
               {"a bigger size", 2, 4}};

  for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
    int same = 0;
    for (int k = 0; k < 8; k++) {
      /* at eight places; with QUANTIZE off, and without a grid (at 126 BPM all the same, by the screen's) */
      const double at = 0.1 + (k >> 1) * 0.5;
      deck_at(&d, noise, 20 + at);
      put_loop(&d, beat_at(20), beat_at(20 + sizes[i].beats), 1);
      if (k & 1) {
        d.grid.n = 0;
        d.bpm100 = 12600;
      } else
        d.quantize = 0;
      twin_of(&t, &d);
      mdj_loop_resize(&t, beat_at(20 + at / 2) - beat_at(20)); /* the halving's deck: its new end is behind the music */
      mdj_auto_loop_key(&d, beats_key(sizes[i].left));
      const int set = d.loop_active && d.loop_in == beat_at(20) && d.loop_out == beat_at(20 + sizes[i].left) &&
                      d.auto_in == d.loop_in;
      play(&d, out_d, 300 * PER);
      play(&t, out_t, 300 * PER);
      /* (the pre-fade, the hold and the silence; then 69 frames into the loop) */
      const uint32_t lands = MDJ_DIP_PRE + 87 + 10;
      const uint32_t until = lands + (uint32_t)(at / 2 * BEAT) - 69 - 44; /* (that one turns round there) */
      same += set && d.loop_active && !memcmp(out_d, out_t, until * 4u) &&
              is_track(out_d + (lands + 44) * 2, beat_at(20) + 69 + 44, until - lands - 44, 0, 0);
    }
    CHECK(
        same == 8,
        "QUANTIZE off, or no grid: AUTO LOOP in a running loop, %s: back to the loop's start at once, with a halving's jump, and the new size runs from there (%d of 8)",
        sizes[i].what, same);
  }
}

/* KEYLOCK on: the deck renders up to a tenth of a second ahead of the ear, so the loop may have turned round there
 * while he still hears the beat that plays out. A hot cue pressed then comes in time all the same: one on the beat with
 * the beat, and one just before a beat before it, in the pass that he still hears */
static void pressed_as_it_turns(double share) {
  static mdj_deck_t d;
  const how_t h = {126, 44100, 0, 1, 0, 0};
  int n = 0, ahead = 0;
  double worst = 0;
  for (int k = 0; k < 40; k++) {
    fresh(&d, noise, &h, &G126, beat_at(20));
    put_loop(&d, beat_at(20), beat_at(21), 1);
    const int half = beat_at(20.6) - beat_at(20);
    play(&d, out_d, half / PER * PER);
    mdj_loop_halve(&d);
    const int press = (int)(0.8 * BEAT) + k * 100; /* 0.80 to 0.99 of the beat that plays out */
    int now = half / PER * PER;
    for (; now < press; now += PER)
      mdj_deck_render(&d, out_d, PER);
    d.hot[0] = beat_at(8 + share);
    ahead += mdj_pos(&d) < beat_at(20.5);
    mdj_hot_press(&d, 0, 0);
    const int32_t at = play(&d, out_d, 100 * PER);
    const double off = apart(now + at, share * BEAT + d.jump.on, 1);
    n += at >= 0;
    if (off > worst)
      worst = off;
  }
  CHECK(
      n == 40 && ahead > 10 && worst <= 3,
      "a hot cue at %.2f of its beat pressed as a loop halved to 1/2 beat turns round, KEYLOCK on, the deck already in the loop's next pass in %d of 40: in time to %.1f frames",
      share, ahead, worst);
}

static void part9(void) {
  printf("[9] a running loop made shorter, or longer\n");
  resized_everywhere();
  another_auto_loop();
  again_at_once();
  pressed_as_it_turns(0);
  pressed_as_it_turns(0.97);
  halved_in_its_beat();
  its_end_told();
  a_second_key();
  left_or_turned_round();
  halved_as_before();
  whose_timing();
}

/* ---- [10] ---- */
static char g_wav[600];

static void put32(FILE *f, uint32_t v) {
  for (int i = 0; i < 4; i++)
    fputc((int)(v >> (8 * i) & 255), f);
}

static int write_track(void) {
  FILE *f = fopen(g_wav, "wb");
  if (!f)
    return 0;
  fwrite("RIFF", 1, 4, f);
  put32(f, 36 + FRAMES * 4);
  fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put32(f, 1 | 2 << 16); /* PCM, stereo */
  put32(f, 44100);
  put32(f, 44100 * 4);
  put32(f, 4 | 16 << 16);
  fwrite("data", 1, 4, f);
  put32(f, FRAMES * 4);
  fwrite(noise, 4, FRAMES, f); /* (every build of this test is little-endian, as the unit is) */
  return !fclose(f);
}

/* a deck on the decoder's window: 12 s of the track, 4 s of them behind; the decoder takes a step in every `every`th
 * period */
typedef struct {
  mdj_src_t s;
  mdj_pcm_t w;
  mdj_deck_t d;
  int every, periods;
} unit_t;

static unit_t U;

static int unit_at(double beat, const uint32_t *cues, int n) {
  if (U.w.ring) {
    mdj_pcm_free(&U.w);
    mdj_src_close(&U.s);
  }
  if (mdj_src_open(&U.s, g_wav, MDJ_MP3_TRIM_NONE) || mdj_pcm_init(&U.w, &U.s, 12, 4))
    return 0;
  U.every = 1;
  U.periods = 0;
  mdj_pcm_set_cues(&U.w, cues, n, n);
  U.w.want = beat_at(beat);
  while (mdj_pcm_fill_step(&U.w)) {
  }
  fresh(&U.d, NULL, &PLAIN, &G126, beat_at(beat));
  U.d.clk.win = (struct mdj_pcm *)&U.w;
  U.d.vinyl = 0;
  return 1;
}

/* plays on for so many periods, the sound to o; the frame of it with the first jump, or -1 */
static int32_t unit_play(int16_t *o, int periods) {
  int32_t at = -1;
  for (int k = 0; k < periods; k++) {
    const int32_t here = play(&U.d, o + k * PER * 2, PER);
    if (here >= 0 && at < 0)
      at = k * PER + here;
    if (++U.periods % U.every == 0)
      mdj_pcm_fill_step(&U.w);
  }
  return at;
}

/* the target of nearly all of these, 25 s back; pressed at 60.3, it comes TO_NEXT frames later, on beat 61 */
#define FAR_CUE beat_at(8)
#define TO_NEXT (beat_at(61) - beat_at(60.3))

/* `at`, where the jump came, is right: with the track's sound before it and from `target` on behind it, 2.3 s in all,
 * and no gap */
static int comes_from(uint32_t target, uint32_t from, int32_t at, uint32_t wait) {
  const int in_time = at == (int32_t)wait && U.d.jump_kept_beat && !U.w.underruns && !U.w.next && !U.w.hurry;
  return in_time && is_track(out_d, from, wait, 0, 1) && is_track(out_d + wait * 2, target, 400 * PER - wait, 1, 0);
}

static void reloop_far(void) {
  put_loop(&U.d, FAR_CUE, beat_at(24), 0);
  mdj_reloop(&U.d);
}

static void far_with_its_store(void) {
  const uint32_t cue = FAR_CUE;
  unit_at(60.3, &cue, 1);
  U.d.hot[0] = cue;
  const int far = !mdj_pcm_has(&U.w, cue, 1);
  mdj_hot_press(&U.d, 0, 0);
  mdj_deck_render(&U.d, out_t, 0);
  const int asked = U.w.next != 0;
  const int32_t at = unit_play(out_d, 400);
  CHECK(far && !asked && comes_from(cue, beat_at(60.3), at, TO_NEXT),
        "a far hot cue: from its first frame, and on; its own store has the sound, nothing is asked of the decoder");
}

static void far_without(int cue_just_set) {
  const uint32_t cue = FAR_CUE;
  const mdj_pcm_cue_t *slot = &U.w.cue[MDJ_PCM_NEXT_SLOT];
  unit_at(60.3, NULL, 0);
  U.d.hot[0] = cue;
  if (cue_just_set)
    mdj_hot_press(&U.d, 0, 0);
  else
    reloop_far();
  mdj_deck_render(&U.d, out_t, 0);
  const int hurried = U.w.next == cue && U.w.hurry && mdj_pcm_urgent(&U.w);
  const int early = unit_play(out_d, 20) >= 0;
  const int there = !U.w.hurry && U.w.next == cue && slot->valid && slot->start == cue - 8 &&
                    slot->len == U.w.preroll && !memcmp(slot->buf, noise + (cue - 8) * 2, slot->len * 4);
  const int32_t at = unit_play(out_d + 20 * PER * 2, 380) + 20 * PER;
  CHECK(
      !early && hurried && there && comes_from(cue, beat_at(60.3), at, TO_NEXT) && !slot->buf,
      "%s: the decoder is asked for it and hurries until it has it, it comes from its first frame, and on, and then its memory goes back",
      cue_just_set ? "a far cue just set, its store not built" : "a RELOOP 25 s back");
}

/* that memory is given back only while no render can be in the middle of reading it: the audio thread's SCHED_FIFO
 * granted (mdj_pcm_aft_size's rule) */
static void its_memory(void) {
  static int granted;
  granted = 0;
  unit_at(60.3, NULL, 0);
  U.w.rt = &granted;
  reloop_far();
  unit_play(out_t, 400);
  const int kept = U.w.cue[MDJ_PCM_NEXT_SLOT].buf != NULL;
  granted = 1;
  unit_play(out_t, 2);
  CHECK(kept && !U.w.cue[MDJ_PCM_NEXT_SLOT].buf,
        "... but not while the audio thread could be reading it: without its SCHED_FIFO it stays");
}

/* the window full, 5 s of it behind; the loop 4.9 s back, and the music plays on for 0.7 beat */
static void at_the_windows_bottom(void) {
  unit_at(56, NULL, 0);
  unit_play(out_t, (int)((beat_at(60.3) - beat_at(56)) / PER));
  const uint32_t here = mdj_pos(&U.d), in = beat_at(50), wait = beat_at(61) - here, recentred = U.w.recentres;
  put_loop(&U.d, in, beat_at(58), 0);
  const int nearly_out = mdj_pcm_has(&U.w, in - 8, 12000) && here + wait - in > 5 * 44100;
  mdj_reloop(&U.d);
  const int32_t at = unit_play(out_d, 400);
  CHECK(nearly_out && at == (int32_t)wait && U.d.jump_kept_beat && !U.w.underruns && U.w.recentres == recentred &&
            !U.w.cue[MDJ_PCM_NEXT_SLOT].buf && is_track(out_d + at * 2, in, 400 * PER - wait, 1, 0),
        "a RELOOP to the window's last frames: they stay there while the music plays on, and nothing is read again");
}

/* ... and the decoder slow: a step in sixteen periods, as with a big file. Its next step would put the loop's first
 * frames out of the window to make room; fetched again they would be there too late for this beat, and RELOOP would
 * come with the one after it */
static void at_the_windows_bottom_slow(void) {
  int good = 0;
  for (int k = 0; k < 8; k++) {
    unit_at(56, NULL, 0);
    unit_play(out_t, (int)((beat_at(60.3) - beat_at(56)) / PER) + 5 * k);
    const uint32_t in = U.w.base + 100 + 120 * (uint32_t)k;
    U.every = 16;
    put_loop(&U.d, in, in + 8 * BEAT, 0);
    mdj_reloop(&U.d);
    const uint32_t wait = (uint32_t)(U.d.jump.left >> 32);
    const int32_t at = unit_play(out_d, 200);
    good += at == (int32_t)wait && !U.w.underruns && is_track(out_d + at * 2, in, 200 * PER - wait, 1, 0);
  }
  U.every = 1;
  CHECK(
      good == 8,
      "... the decoder slow, and the next thing it needs is the room they take: they stay, and RELOOP comes with this beat (%d of 8)",
      good);
}

/* ... or just below it, by up to 2 s: the window is filled downwards to there then, and until it has come down the
 * jump's own sound is all there is */
static void below_the_window(void) {
  static const double below[5] = {0.1, 0.4, 0.7, 1.2, 1.9}; /* seconds */
  int good = 0;
  for (int k = 0; k < 5; k++) {
    unit_at(60.3, NULL, 0);
    const uint32_t in = U.w.base - (uint32_t)(below[k] * 44100);
    U.every = 3;
    put_loop(&U.d, in, in + 8 * BEAT, 0);
    mdj_reloop(&U.d);
    const uint32_t wait = (uint32_t)(U.d.jump.left >> 32);
    const int32_t at = unit_play(out_d, 280);
    const int sounds = at >= (int32_t)wait && is_track(out_d + at * 2, in, (uint32_t)(280 * PER - at), 1, 0);
    U.every = 1;
    unit_play(out_t, 120);
    good += sounds && !U.w.underruns && !U.w.cue[MDJ_PCM_NEXT_SLOT].buf;
  }
  CHECK(
      good == 5,
      "RELOOP to a loop up to 2 s below the window, the decoder a step in three periods: in sound from its first frame on, and then its memory goes back (%d of 5)",
      good);
}

/* a cue 20 beats back, just set and held for `periods` after its turn, then let go, at BEAT VALUE `value`. 1: the track
 * is back where it would have been, on a part of a beat, in sound from there on for as long as is looked at, and there
 * was no gap before that either; *parts: that many parts after the first place behind the release */
/* QUANTIZE off, KEYLOCK on: SLIP's way back from a far cue lands as far before the background as the stretcher has the
 * clock ahead of the ear. What is kept decoded of the background begins there too, so there is no hole, also when it
 * has only just been renewed */
static void back_with_keylock(void) {
  int good = 0;
  for (int k = 0; k < 12; k++) {
    unit_at(60.3, NULL, 0);
    U.d.quantize = 0;
    mdj_master_tempo(&U.d, 1);
    mdj_slip_set(&U.d, 1);
    U.d.hot[0] = beat_at(20);
    mdj_hot_press(&U.d, 0, 0);
    unit_play(out_t, 100 + 5 * k);
    const mdj_pcm_cue_t *kept = &U.w.cue[MDJ_PCM_SHADOW_SLOT];
    const uint32_t was = kept->start;
    int periods = 0;
    while (kept->start == was && periods++ < 200)
      unit_play(out_t, 1);
    unit_play(out_t, k % 4);
    U.w.underruns = 0;
    const int far = U.d.slipping && periods < 200;
    mdj_hot_release(&U.d, 0);
    unit_play(out_d, 100);
    good += far && !U.d.slipping && !U.w.underruns;
  }
  CHECK(
      good == 12,
      "QUANTIZE off, KEYLOCK on, a far cue let go just after the sound kept of the background was renewed: the track is back without a hole (%d of 12)",
      good);
}

static int back_from_afar(int periods, int value, int *parts) {
  const uint32_t part = BEAT >> value;
  unit_at(60.3, NULL, 0);
  mdj_slip_set(&U.d, 1);
  U.d.hot[0] = beat_at(40);
  mdj_hot_press(&U.d, 0, 0);
  const int turn = (int)(TO_NEXT / PER) + 1;
  unit_play(out_t, turn);
  const int came = U.d.slipping && U.d.slip_pad == 1;
  unit_play(out_t, periods);
  U.d.quantize_beat = value;
  mdj_hot_release(&U.d, 0);
  const uint32_t held = (uint32_t)(turn + periods) * PER - TO_NEXT; /* the cue's music heard at the release */
  int at = -1, k = 0;
  for (; k < 280 && at < 0; k++) {
    unit_play(out_d + k * PER * 2, 1);
    if (U.d.jump.at != MDJ_NO_JUMP)
      at = k * PER + (int)U.d.jump.at;
  }
  unit_play(out_d + k * PER * 2, 200);
  /* where it is at the release, had nothing been pressed */
  const uint32_t track = beat_at(60.3) + (uint32_t)(turn + periods) * PER;
  *parts = (int)((held + (uint32_t)at) / part - (held + part - 1) / part);
  const int in_time = came && at >= 0 && (held + (uint32_t)at) % part == 0;
  return in_time && !U.d.slipping && !U.w.underruns &&
         is_track(out_d + at * 2, track + (uint32_t)at, (uint32_t)((k + 200) * PER - at), 1, 0);
}

static void beside_slip(void) {
  int held = 0, tapped = 0, late[2] = {0, 0};
  const int good = back_from_afar(150, 0, &held) && !held;
  CHECK(
      good,
      "SLIP, a far cue just set and held for two beats: the track is back on the next beat, in sound, where it would have been");
  for (int k = 0; k < 2; k++)
    tapped += back_from_afar(15, 2 - 2 * k, &late[k]);
  CHECK(
      tapped == 2 && late[0] > 0,
      "... tapped, BEAT VALUE 1/4 and 1: its sound is fetched for it, and until it is there the cue plays on, %d quarters and %d beats longer here",
      late[0], late[1]);
}

/* a loop 25 s back that ran in SLIP for a second and a half is left: the track is back at once, so its sound has to be
 * there already, in the shadow's own store */
static void out_of_a_far_loop(void) {
  int good = 0;
  for (int k = 0; k < 4; k++) { /* left in four periods, one after another */
    const uint32_t periods = 260 + (uint32_t)k;
    unit_at(60.3, NULL, 0);
    mdj_slip_set(&U.d, 1);
    reloop_far();
    unit_play(out_t, (int)periods);
    const int loops = U.d.loop_active && U.d.slipping && !U.w.underruns;
    mdj_loop_exit(&U.d);
    unit_play(out_d, 60);
    good += loops && !U.d.slipping && !U.w.underruns &&
            is_track(out_d + 100 * 2, beat_at(60.3) + periods * PER + 100, 60 * PER - 100, 0, 0);
  }
  CHECK(
      good == 4,
      "SLIP, a RELOOP 25 s back, and after 1.5 s LOOP EXIT: the track is back at once, in sound (behind the exit's own dip; %d of 4)",
      good);
}

/* two sounds from afar at once: a cue 20 beats back is held in SLIP, one 52 beats back waits, just set, and has been
 * fetched; LOOP ROLL pressed and let go within that beat puts the deck back on the track at once: what was kept for
 * that is still there */
static void two_stores(void) {
  unit_at(60.3, NULL, 0);
  mdj_slip_set(&U.d, 1);
  U.d.hot[0] = beat_at(40);
  U.d.hot[1] = beat_at(8);
  mdj_hot_press(&U.d, 0, 0);
  unit_play(out_t, 258);
  mdj_hot_press(&U.d, 1, 0);
  unit_play(out_t, 12);
  const int both =
      U.d.slip_pad == 1 && U.w.next == beat_at(8) && U.w.cue[MDJ_PCM_NEXT_SLOT].valid && !U.w.hurry && !U.w.underruns;
  mdj_auto_loop(&U.d, 1);
  unit_play(out_t, 1);
  mdj_loop_exit(&U.d);
  unit_play(out_d, 25);
  CHECK(
      both && !U.d.slipping && !U.w.underruns &&
          is_track(out_d + 100 * 2, beat_at(60.3) + 271 * PER + 100, 25 * PER - 100, 0, 0),
      "SLIP, a far cue held, another far one waiting with its sound fetched: LOOP ROLL pressed and let go, and the track is back at once in sound: it has a store of its own");
}

/* BEAT JUMP 40 beats back, pressed in a loop that turns round on the next beat: it goes from the loop's start then, and
 * the sound from there is what is asked for */
static void beats_out_of_a_loop(void) {
  unit_at(60.3, NULL, 0);
  put_loop(&U.d, beat_at(57), beat_at(61), 1);
  mdj_beat_jump(&U.d, -40);
  const int32_t at = unit_play(out_d, 200);
  CHECK(at == (int32_t)TO_NEXT && !U.w.underruns && U.d.loop_active && U.d.loop_in == beat_at(17) &&
            is_track(out_d + (at + 44) * 2, beat_at(17) + 44, (uint32_t)(200 * PER - at - 44), 0, 0),
        "BEAT JUMP 40 back on the beat where a loop turns round: from the loop's start, the loop with it, in sound");
}

/* a loop that begins with the track's first frame, 30 s back */
static void from_the_first_frame(void) {
  unit_at(60.3, NULL, 0);
  put_loop(&U.d, 0, beat_at(3), 0);
  mdj_reloop(&U.d);
  const uint32_t to = U.d.jump.to, wait = (uint32_t)(U.d.jump.left >> 32);
  int32_t at = unit_play(out_d, 200);
  CHECK(
      to == 0 && at == (int32_t)wait && !U.w.underruns && is_track(out_d + at * 2, 1, 200 * PER - (uint32_t)at, 1, 0),
      "a RELOOP to the track's first frame, 30 s back: its sound is fetched too (the clock begins at frame 1, as ever)");
}

/* the decoder too slow for it: a beat later; and with 1/8 beat to wait for, 10 periods, an eighth at a time */
static void sound_too_late(void) {
  const uint32_t wait = beat_at(62) - beat_at(60.93);
  unit_at(60.93, NULL, 0);
  U.every = 4;
  reloop_far();
  int32_t at = unit_play(out_d, 400);
  CHECK(
      U.d.jump.put_off == 1 && comes_from(FAR_CUE, beat_at(60.93), at, wait),
      "a far RELOOP just before its beat, its sound not there in time: it comes with the next one, and until then the music has not changed by a bit");
  /* (a deck on which there never was a loop: mdj_jump_after goes straight on then) */
  unit_at(60.93, NULL, 0);
  U.every = 4;
  U.d.hot[0] = FAR_CUE;
  mdj_hot_press(&U.d, 0, 0);
  at = unit_play(out_d, 400);
  CHECK(U.d.loop_in == MDJ_NOCUE && U.d.jump.put_off == 1 && comes_from(FAR_CUE, beat_at(60.93), at, wait),
        "... and so does a far hot cue just set, on a deck without any loop");
  unit_at(60.3, NULL, 0);
  U.every = 24;
  U.d.quantize_beat = 3;
  reloop_far();
  at = unit_play(out_d, 80);
  const int parts = U.d.jump.put_off;
  U.every = 1; /* (or it would not keep up with the music behind the jump either) */
  unit_play(out_d + 80 * PER * 2, 320);
  const int in_an_eighth = (beat_at(60.3) + (uint32_t)at - beat_at(60)) % (BEAT / 8) == 0;
  CHECK(
      at >= 0 && in_an_eighth && parts > 3 && comes_from(FAR_CUE, beat_at(60.3), at, (uint32_t)at),
      "QUANTIZE BEAT VALUE 1/8 and a slower stick: it is put off an eighth at a time, %d times here, for three beats if need be",
      parts);
}

/* ... and out of a loop that runs on until the jump, and is no whole number of beats: put off to where the music comes
 * by then, turning round, not to where it would be straight on */
static void put_off_in_a_loop(void) {
  static const double BEATS[4] = {0.5, 0.75, 1.25, 1.5};
  int put = 0, right = 0;
  double worst = 0;
  for (int k = 0; k < 4 * 12; k++) {
    /* (a third of a beat into it; or right behind the loop's start, so that the turn is just before the jump) */
    const uint32_t cue = beat_at(k / 4 % 2 ? 20.3 : 20.005);
    unit_at(60.05, NULL, 0);
    put_loop(&U.d, beat_at(60), beat_at(60 + BEATS[k % 4]), 1);
    unit_play(out_t, 1 + k / 4 * 13);
    U.d.hot[0] = cue;
    U.every = 1000;
    mdj_hot_press(&U.d, 0, 0);
    int32_t at = -1;
    double place = 0;
    for (int p = 0; p < 400 && at < 0; p++) {
      if (U.d.jump.put_off) /* (from then on the stick is quick) */
        U.every = 1;
      const uint32_t gen = U.d.jump_gen;
      const double from = U.d.clk.pos / ONE, end = U.d.loop_active ? U.d.loop_out : FRAMES;
      at = unit_play(out_t, 1);
      place = from + at < end ? from + at : from + at - (end - U.d.loop_in);
      at = U.d.jump_gen != gen ? at : -1;
    }
    const double off = apart(place, cue + U.d.jump.on, 1);
    put += U.d.jump.put_off > 0;
    right += at >= 0 && off < 3;
    worst = fmax(worst, off);
    unit_play(out_t, 90);
  }
  CHECK(
      put == 48 && right == 48,
      "a hot cue out of a new loop of 1/2, 3/4, 5/4 and 3/2 beats, seconds from it: put off (%d of 48), and it comes where the music stands in its beat as the cue does, turning round with the loop (%d; %.0f frames off at most)",
      put, right, worst);
}

/* ... but with a hand on the platter, VINYL mode, it is not put off (again): the deck is to stand there silent, and
 * needs no sound yet. It has it when the hand is gone */
static void under_a_hand_without_sound(void) {
  int good = 0;
  for (int k = 0; k < 2; k++) { /* the hand comes right after the key; and after the jump has been put off once */
    unit_at(60.93, NULL, 0);
    U.d.vinyl = 1;
    U.every = 1000;
    reloop_far();
    const int before = k ? 20 : 2, beats = k ? 1 : 0;
    int32_t at = -1;
    unit_play(out_d, before);
    for (int p = before; p < 200; p++) {
      for (int read = 0; read < 6; read++)
        mdj_jog(&U.d, 0, 1000, 1);
      if (p == 130)
        U.every = 1;
      const int32_t here = unit_play(out_d, 1);
      if (here >= 0)
        at = p * PER + here;
    }
    const int stands = U.d.touched && mdj_pos(&U.d) == FAR_CUE && U.d.loop_active &&
                       at == (int32_t)(beat_at(61 + beats) - beat_at(60.93));
    mdj_jog(&U.d, 0, 1000, 0);
    const int missed = U.w.underruns;
    unit_play(out_d, 40);
    good += stands && U.w.underruns == missed && is_track(out_d + PER * 2, FAR_CUE + PER, 39 * PER, 0, 0);
  }
  CHECK(
      good == 2,
      "... with a hand on the platter it comes with its beat all the same, and is not put off once more: the deck stands on it, and plays it when the hand is gone (%d of 2)",
      good);
}

/* with MASTER TEMPO, and the fader moved while it waits, the heard place is some frames off the count when the jump is
 * due: up to three behind after a small move up */
static void sound_too_late_with_the_fader_moved(void) {
  int holes = 0, off = 0, once = 0;
  for (int k = 0; k < 24; k++) {
    const int per_mille = k >= 12 ? 1000 + k - 11 : k % 2 ? 1030 + 10 * k : 970 - 10 * k;
    unit_at(60.3, NULL, 0);
    mdj_master_tempo(&U.d, 1);
    unit_play(out_t, 40);
    U.every = 40;
    reloop_far();
    unit_play(out_t, 5 + k / 12);
    U.d.clk.pitch_q16 = 65536 * per_mille / 1000;
    mdj_clock_update_rate(&U.d.clk);
    int came = 0;
    for (int p = 0; p < 250 && !came; p++)
      came = unit_play(out_t, 1) >= 0;
    U.every = 1; /* (or it would not keep up with the music behind the jump) */
    unit_play(out_t, 90);
    holes += U.w.underruns != 0;
    off += !came || !U.d.jump_kept_beat;
    once += U.d.jump.put_off == 1; /* (to the next beat at once, not to the one just missed, a few frames on) */
  }
  CHECK(
      !holes && !off && once == 24,
      "... with MASTER TEMPO and the fader moved meanwhile, by 3 to 14 %% either way and by 0.1 to 1.2 %% up: it is put off once, a whole beat, and comes in sound (%d of 24; %d into silence)",
      once, holes);
}

static void taken_back(void) {
  unit_at(60.3, NULL, 0);
  reloop_far();
  unit_play(out_t, 2);
  const int wanted = U.w.next == FAR_CUE && U.w.hurry;
  mdj_reverse(&U.d, 1);
  unit_play(out_t, 1);
  CHECK(wanted && !U.w.next && !U.w.hurry && U.d.jump.what == MDJ_JUMP_TURN,
        "REV while it waits: the decoder is asked for nothing more, though REV waits for its own beat now");
}

static void stick_gone(void) {
  const uint32_t wait = TO_NEXT + 3 * BEAT;
  unit_at(60.3, NULL, 0);
  mdj_src_offline(&U.s, 1);
  reloop_far();
  const int32_t at = unit_play(out_d, 400);
  CHECK(at == (int32_t)wait && U.w.underruns && !U.d.jump.busy && is_track(out_d, beat_at(60.3), wait, 0, 1),
        "the stick gone: three beats later it comes all the same, and is silent, as any far jump is then");
}

static void in_the_last_frames(void) {
  const uint32_t in = FRAMES - 3000;
  unit_at(30.3, NULL, 0);
  put_loop(&U.d, in, FRAMES - 500, 0);
  mdj_reloop(&U.d);
  const int32_t at = unit_play(out_d, 400);
  CHECK(at > 0 && U.d.jump_kept_beat && !U.d.jump.put_off && !U.w.underruns && U.d.loop_active &&
            is_track(out_d + at * 2, in, 2400, 1, 0),
        "a loop in the track's last frames: there is less to fetch, and it comes");
}

static void part10(void) {
  printf("[10] the decoder's window\n");
  if (!write_track() || !unit_at(60.3, NULL, 0)) {
    CHECK(0, "the track can be written and read: %s", g_wav);
    return;
  }
  far_with_its_store();
  far_without(0);
  far_without(1);
  its_memory();
  at_the_windows_bottom();
  at_the_windows_bottom_slow();
  below_the_window();
  beside_slip();
  back_with_keylock();
  out_of_a_far_loop();
  two_stores();
  beats_out_of_a_loop();
  from_the_first_frame();
  sound_too_late();
  put_off_in_a_loop();
  under_a_hand_without_sound();
  sound_too_late_with_the_fader_moved();
  taken_back();
  stick_gone();
  in_the_last_frames();
  mdj_pcm_free(&U.w);
  mdj_src_close(&U.s);
  remove(g_wav);
}

/* ---- [11] ---- */
static uint32_t dice(uint32_t n) {
  static uint32_t x = 7;
  x = x * 1664525u + 1013904223u;
  return (x >> 8) % n;
}

static grid_t faulty; /* G126 with faults from beat 30 to 50 */

static void make_faults(void) {
  faulty = G126;
  mdj_beat_t *b = faulty.b;
  faulty.g.b = b;
  b[31].bpm100 = 0;
  b[33].frame = b[32].frame + 10; /* two beats on top of each other */
  b[35].bpm100 = 65535;
  b[36].bpm100 = 1;
  /* another tempo than the places say */
  for (int i = 38; i < 42; i++)
    b[i].bpm100 = 6300;
  b[44].frame = b[43].frame;
  const uint32_t swapped = b[46].frame; /* out of order */
  b[46].frame = b[47].frame;
  b[47].frame = swapped;
}

static int is_plain(double pos) {
  return (pos > beat_at(1) && pos < beat_at(29)) || (pos > beat_at(51) && pos < beat_at(82));
}

static void any_key(mdj_deck_t *d) {
  static const int8_t beats[8] = {1, 2, 4, 8, 16, -2, -4, -8};
  /* (one throw a line, or a compiler may throw them in another order) */
  const int n = (int)dice(4), on = (int)dice(2), some = (int)dice(17), other = (int)dice(12);
  const int stands = !d->clk.playing && dice(3);
  if (stands) {
    mdj_play_pause(d);
    return;
  }
  const uint32_t far = 1 + dice(FRAMES - 1);
  switch (dice(34)) {
  case 0:
  case 1:
  case 2:
  case 3:
  case 4:
  case 5:
    mdj_hot_press(d, n, 0);
    break;
  case 6:
  case 7:
    mdj_hot_release(d, n);
    break;
  case 8:
    mdj_hot_press(d, n, 1);
    break;
  /* (RELOOP and BEAT JUMP are ignored while one waits, or wait themselves) */
  case 9:
  case 10:
  case 11:
    mdj_reloop(d);
    break;
  case 12:
    mdj_loop_in(d);
    break;
  case 13:
    mdj_loop_out(d);
    break;
  case 14:
    mdj_auto_loop(d, beats[some % 8]);
    break;
  case 15:
    mdj_auto_loop_key(d, beats[some % 8]);
    break;
  case 16:
  case 17:
    mdj_loop_halve(d);
    break;
  case 18:
    mdj_loop_double(d);
    break;
  case 19:
    mdj_beat_loop_size(d, on ? 1 : -1);
    break;
  case 20:
    mdj_cue_press(d);
    break;
  case 21:
    mdj_cue_release(d);
    break;
  case 22:
    mdj_search(d, some % 3 - 1);
    break;
  case 23:
    mdj_reverse(d, some % 3 == 0);
    break;
  case 24:
    mdj_jog(d, (int16_t)(some * 3 - 24), 1000, other % 4 == 0);
    break;
  case 25:
    mdj_slip_set(d, on);
    break;
  case 26:
    d->quantize = some % 5 != 0;
    /* (a jump that waits goes by the value at its press) */
    if (!d->jump.busy)
      d->quantize_beat = n;
    break;
  case 27:
    mdj_master_tempo(d, on);
    break;
  case 28:
    mdj_key_shift_set(d, some % 5 - 2);
    break;
  case 29:
    d->clk.pitch_q16 = other ? 65536 + (some - 8) * 655 : 0;
    mdj_clock_update_rate(&d->clk);
    break;
  case 30:
    mdj_beat_jump(d, on ? 4 : -4);
    break;
  case 31:
    if (on)
      mdj_mem_call(d, n % 2 ? 1 : -1);
    else
      mdj_mem_store(d);
    break;
  case 32:
    mdj_vinyl_set(d, on);
    d->brake_frames = some % 3 * 9000;
    d->start_frames = other % 3 * 9000;
    break;
  default:
    mdj_deck_seek(d, far);
    if (on)
      mdj_jump_again(d);
    break;
  }
  if (!dice(6))
    mdj_search(d, 0);
  if (!dice(6))
    mdj_reverse(d, 0);
  if (!dice(4))
    mdj_jog(d, 0, 1000, 0);
}

typedef struct {
  int made, waited, judged, switched, straight, late, unasked, too_long, left_over, too_many, astray;
  int let_go, too_soon; /* hot cues held in SLIP that were over by themselves; before their place */
  int untold;           /* jumps whose place in the beat this test cannot tell */
  int way_back;         /* SLIP's way back waited as the last block ended */
  double worst, worst_after_switch, worst_straight; /* frames off the beat */
  /* of the last key, if no jump waited: */
  /* it ended a loop, the clock in that loop's next pass already: he hears that pass too, so many frames of the track
   * again. The jump comes as if he did not (out_of_a_short_loop) */
  double again;
  uint32_t in, end; /* ... the loop's start, and the end of the pass that he heard; 0: none */
  /* the deck did not know what he heard: a loop of some ms given another length just before, or LOOP OUT's own jump,
   * which holds a frame */
  int lost;
} random_t;

static double given_twin[NOTED]; /* given[], when the twin was made */

/* where the music is after so many more output frames of the twin */
static double played_on(mdj_deck_t *t, uint32_t frames) {
  static double deck[NOTED];
  memcpy(deck, given, sizeof given); /* (it has jumped, and its stretcher has begun anew) */
  memcpy(given, given_twin, sizeof given);
  takes = 0;
  mdj_deck_render(t, out_t, frames);
  memcpy(given_twin, given, sizeof given);
  const double there = played(t);
  memcpy(given, deck, sizeof given);
  return there;
}

/* one render of a deck under random keys, and what must hold of it. `t`: a twin that shows where the music is as the
 * jump is made */
static void render_judged(random_t *r, mdj_deck_t *d, mdj_deck_t *t, uint32_t n) {
  /* while it waited a loop ran that is no whole beats, or drew the deck in: its place says nothing about the time */
  static int elsewhere;
  static int switched, mode; /* MASTER TEMPO or KEY SHIFT switched while it waited */
  const int waits = mdj_jump_waits(d), mode_now = d->master_tempo * 100 + d->key_shift;
  const uint32_t gen = d->jump_gen, to = d->jump.to;
  /* (a hot cue that is held in SLIP can be over within these frames: the way back is asked for in them) */
  const uint32_t held_to = d->slip_pad && !waits ? d->slip_pad_end : 0;
  const double in_cue = held_to ? played(d) : 0;
  /* (these two are none of jump_gen's; and which way the music comes to its mark) */
  int way_back = mdj_jump_goes_back(d->jump.what);
  const int way = mdj_deck_way(d);
  const int by_beats = d->jump.what == MDJ_JUMP_BEATS; /* (goes from where the music is, exactly) */
  if (!waits)
    elsewhere = switched = 0;
  if (waits && d->loop_active &&
      ((d->loop_out - d->loop_in) % BEAT || mdj_pos(d) < d->loop_in || mdj_pos(d) >= d->loop_out))
    elsewhere = 1;
  if (waits && mode_now != mode)
    switched = 1;
  mode = mode_now;
  const int soon = waits && (d->jump.left >> 32) < 700;
  double before = -1, before_said = mdj_deck_heard_fx(d) / ONE;
  if (soon) {
    twin_of(t, d);
    mdj_jump_drop(t);
    /* (it goes on as it goes: it neither turns round nor comes back to its track for want of the jump) */
    t->rev_asked = t->reverse;
    t->slip_pad = 0;
    before = played(t);
    memcpy(given_twin, given, sizeof given);
  }
  takes = 0;
  r->waited += waits;
  r->too_long += waits && (d->jump.left >> 32) > 4 * 44100 + 100; /* (a beat has 4 s at most) */
  r->too_many += mdj_deck_render(d, out_d, n) > n;
  const int jumped = d->jump.at != MDJ_NO_JUMP;
  const int let_go = held_to && !d->slip_pad && jumped && !d->slipping;
  if (let_go) {
    way_back = 1;
    r->let_go++;
    r->too_soon += is_plain(in_cue) && in_cue + d->jump.at * (double)d->clk.pitch_q16 / 65536 < held_to - 60.0;
  }
  r->unasked += (jumped && !way_back) != (d->jump_gen != gen) || (jumped && !waits && !let_go);
  r->left_over += (!d->jump.busy && (d->jump.what || d->jump.down)) || (d->loop_last && !d->loop_active);
  const int brings_back = d->jump.what == MDJ_JUMP_SLIP || (d->jump.what && d->jump.what <= MDJ_HOTCUES) ||
                          d->slip_pad || d->loop_active || d->reverse || mdj_deck_held(d) || d->coast;
  r->astray += r->way_back && d->slipping && !brings_back;
  r->way_back = d->jump.what == MDJ_JUMP_SLIP;
  if (!jumped)
    return;
  r->made++;
  r->unasked += (!way_back && (!d->jump_kept_beat || !d->jump_soft)) || !(d->clk.playing || d->clk.ended);
  if (before < 0 || elsewhere || r->lost)
    return;
  /* (the last frames before the jump filled the block before this one, and went straight on in the music: the
   * stretcher's place does not tell that) */
  if (!r->again && fabs(before - before_said) > 3) {
    r->untold++;
    return;
  }
  const int64_t fed = mdj_kl_avail(&t->kl);
  double there = played_on(t, d->jump.at);
  /* (the twin has begun a new sequence for these frames; the deck goes straight on, and does not measure that) */
  const int straight = mdj_kl_avail(&t->kl) > fed;
  if (!is_plain(before) || !is_plain(there) || !is_plain(to) || (by_beats && !is_plain(d->jump.landed)))
    return;
  const double said = mdj_deck_heard_fx(t) / ONE;
  /* (whether he has come to the loop's start again or not) */
  if (r->again && fabs(remainder(there - said, (double)t->loop_out - t->loop_in)) < 5)
    there = said + r->again;
  const double goal = by_beats ? d->jump.landed : to + way * (double)d->jump.on, parts = 1 << d->quantize_beat,
               over = there - r->end;
  double off = apart(there, goal, parts);
  /* (out of a loop, just where it would have turned round; or before that, by as much as the cue lies before its beat:
   * mdj_jump_in_loop) */
  if (r->end && over < 48 && over > -48 - 44100 * MDJ_CUE_EARLY_MS / 1000)
    off = fmin(off, apart(r->in + over, goal, parts));
  r->judged++;
  double *worst = straight ? &r->worst_straight : switched ? &r->worst_after_switch : &r->worst;
  if (off > *worst)
    *worst = off;
  r->late += off > (straight ? 60 : 4);
  r->straight += straight;
  r->switched += switched;
}

/* the end of the loop's pass that is heard, at this frame. It can be one of the shorter loop that this one was until
 * just now: the clock is in the first pass of the longer one, and the ear still before that */
static uint32_t pass_ends(const mdj_deck_t *d, double heard) {
  const int before = !d->loop_since && (int64_t)mdj_pos((mdj_deck_t *)d) - d->loop_in < mdj_deck_stretch_lag(d) >> 32;
  return before && d->loop_from > d->loop_in ? d->loop_from : mdj_loop_end_heard(d, (uint32_t)heard);
}

static void part11(void) {
  static mdj_deck_t d, t;
  random_t r;
  memset(&r, 0, sizeof r);
  printf("[11] any order of keys\n");
  make_faults();
  for (int run = 0; run < 24; run++) {
    fresh(&d, noise, &PLAIN, run % 2 ? &faulty : &G126, beat_at(3 + dice(70)));
    for (int i = 0; i < 4; i++) {
      const uint32_t beat = 2 + dice(76), share = dice(100);
      d.hot[i] = beat_at(beat + (i % 2 ? share / 100.0 : 0));
    }
    d.hot_out[3] = d.hot[3] + 2 * BEAT;
    put_loop(&d, beat_at(10), beat_at(14), 0);
    for (int key = 0; key < 1000; key++) {
      const double heard = played(&d), said = mdj_deck_heard_fx(&d) / ONE;
      const uint32_t pos = mdj_pos(&d), in = d.loop_in, end = pass_ends(&d, said);
      const int waited = mdj_jump_waits(&d), looped = d.loop_active, what = d.jump.what;
      any_key(&d);
      const int moved = mdj_pos(&d) != pos; /* (put elsewhere: the stretcher is empty, and a jump is timed anew) */
      if (moved || !waited) {
        const int over = looped && !d.loop_active && !moved;
        r.again = over ? heard - mdj_deck_heard_fx(&d) / ONE : 0;
        r.in = in;
        r.end = over ? end : 0;
        r.lost = !moved && fabs(heard - said) > 3;
      } else if (r.again && d.jump.what != what)
        r.lost = 1; /* (another jump by now, asked for while he heard that pass) */
      for (int k = (int)dice(24); k >= 0; k--) {
        const uint32_t whole = dice(8), part = 1 + dice(PER);
        render_judged(&r, &d, &t, whole ? PER : part);
      }
    }
  }
  CHECK(r.made > 1000 && r.waited > r.made * 10, "24,000 keys: %d jumps waited for their beat and came", r.made);
  CHECK(
      r.judged > 250 && !r.late && r.switched > 5 && r.straight > 5 && r.untold < r.judged / 50,
      "each in its beat, of the %d whose place in the beat can tell: to %.1f frames; to %.1f in the %d where MASTER TEMPO or KEY SHIFT was switched meanwhile; to %.1f, a millisecond, in the %d whose last frames go straight on "
      "(the fader leapt just before); %d not",
      r.judged, r.worst, r.worst_after_switch, r.switched, r.worst_straight, r.straight, r.late);
  CHECK(!r.too_long && !r.unasked && !r.too_many,
        "none later than a beat (%d); none that nobody asked for, or that is not said to have kept it (%d)", r.too_long,
        r.unasked);
  CHECK(r.let_go > 10 && !r.too_soon, "%d hot cues held in SLIP were over by themselves, none before its place (%d)",
        r.let_go, r.too_soon);
  CHECK(!r.left_over, "nothing is left behind: a deck that waits for nothing says so (%d)", r.left_over);
  CHECK(
      !r.astray,
      "SLIP: the way back is made, or something else is there that brings the track back: a loop, a hand, another hot cue (%d times not)",
      r.astray);
}

/* ---- [12] ---- */
/* something of what moves the music, or its rate; 0: an earlier pass may still be heard whose place the deck does not
 * know (a loop left, or another one begun) */
static int moved(mdj_deck_t *d, int *nudge) {
  static const int8_t beats[4] = {1, 2, 4, -2};
  const int one = (int)dice(8), two = (int)dice(20001), three = (int)dice(4), four = (int)dice(2);
  switch (one) {
  case 0:
  case 1:
    d->bend_q16 = d->bend_q16 ? 0 : four ? MDJ_BEND_Q16 : -MDJ_BEND_Q16;
    return 1;
  case 2:
    d->clk.pitch_q16 = 65536 + two - 10000;
    return 1;
  case 3:
    *nudge = *nudge ? 0 : three * 20 - 30;
    return 1;
  case 4:
    if (d->key_shift)
      mdj_key_shift_set(d, three < 2 ? three - 2 : three);
    return 1;
  case 5:
    if (d->loop_active && d->loop_out - d->loop_in > BEAT / 2 + 1)
      mdj_loop_halve(d);
    return 1;
  case 6: {
    const uint32_t in = d->loop_in, ran = (uint32_t)d->loop_active;
    mdj_auto_loop_key(d, beats[three]);
    return ran && d->loop_in == in;
  }
  default:
    if (!d->loop_active)
      return 1;
    if (four) {
      mdj_loop_exit(d);
      return 0;
    }
    /* put before the loop, it is played into (as BEAT SYNC's PLAY does with RELOOP's) */
    mdj_deck_seek(d, d->loop_in - 5000);
    mdj_loop_arm(d, mdj_pos(d), BEAT);
    return 1;
  }
  return 0;
}

/* frames between what the stretcher plays and what the deck says is heard; at the loop's seam its end and its start are
 * one moment */
static double beside(const mdj_deck_t *d) {
  const uint32_t said = mdj_deck_shown_pos(d);
  const double off = fabs(played(d) - said), len = d->loop_out - (double)d->loop_in;
  return said < d->loop_in + 3 && said >= d->loop_in && fabs(off - len) < 3 ? 0 : off;
}

/* a loop shorter than what the stretcher holds: several of its passes are still to be heard while the clock is in the
 * next one */
static void in_a_tiny_loop(void) {
  static mdj_deck_t d;
  double worst = 0;
  int judged = 0;
  for (int k = 0; k < 4; k++) {
    fresh(&d, noise, &PLAIN, &G126, beat_at(20) - 3000);
    mdj_master_tempo(&d, 1);
    takes = 0;
    d.loop_in = beat_at(20);
    d.loop_out = d.loop_in + (uint32_t)(BEAT / 8 + k * 37);
    d.loop_from = d.loop_in;
    d.loop_since = 0;
    d.loop_active = 1;
    mdj_loop_arm(&d, mdj_pos(&d), BEAT);
    for (int p = 0; p < 200; p++) {
      play(&d, out_d, PER);
      const double off = beside(&d);
      if (off > worst)
        worst = off;
      judged++;
    }
  }
  CHECK(
      judged == 800 && worst <= 3,
      "a loop of 1/8 beat, played into, KEYLOCK on: also there the frame that is played, to %.1f of them, in %d periods",
      worst, judged);
  worst = judged = 0;
  for (int k = 0; k < 6; k++) {
    /* QUANTIZE off, LOOP IN, and LOOP OUT as soon as the clock has moved on: it stands at the loop's end then */
    fresh(&d, noise, &PLAIN, &G126, beat_at(20) + k * 700);
    d.quantize = 0;
    mdj_master_tempo(&d, 1);
    takes = 0;
    play(&d, out_d, (uint32_t)(40 + k) * PER);
    mdj_loop_in(&d);
    const uint32_t in = mdj_pos(&d);
    while (mdj_pos(&d) == in)
      play(&d, out_d, PER);
    mdj_loop_out(&d);
    d.dip_first = 0;               /* (its first repeat holds a frame that is not the clock's, and is not noted here) */
    for (int p = 0; p < 40; p++) { /* (each push is as long as the loop, so it stands there again and again) */
      const double off = beside(&d);
      if (off > worst)
        worst = off;
      judged += mdj_pos(&d) == d.loop_out;
      play(&d, out_d, PER);
    }
  }
  CHECK(
      judged > 20 && worst <= 3,
      "LOOP OUT where the clock stands, the ear a pass behind: the same, to %.1f frames, %d periods at the loop's end",
      worst, judged);
}

/* QUANTIZE off, KEYLOCK on, and a loop that goes back to its start at once (AUTO LOOP, LOOP 1/2X): what is still to
 * be heard then is the music up to there. (To 28 of the 97 frames that the jump holds and is silent, as it lands 69
 * frames into the loop) */
static void again_from_anywhere(void) {
  static mdj_deck_t d;
  double worst = 0;
  int judged = 0;
  for (int k = 0; k < 24; k++) {
    fresh(&d, noise, &PLAIN, &G126, beat_at(20 + k * 0.17));
    put_loop(&d, beat_at(20), beat_at(24), 1);
    d.quantize = 0;
    mdj_master_tempo(&d, 1);
    for (int p = 0; p < 80; p++) {
      if (p == 40 && k % 3 < 2)
        mdj_auto_loop_key(&d, k % 3 ? 8 : 2);
      if (p == 40 && k % 3 == 2)
        mdj_loop_halve(&d);
      takes = 0;
      mdj_deck_render(&d, out_d, PER);
      const double is = played(&d), off = fabs(is - mdj_deck_shown_pos(&d));
      if (p < 40 || is < 0)
        continue;
      if (off > worst)
        worst = off;
      judged++;
    }
  }
  CHECK(
      judged > 600 && worst <= 40,
      "QUANTIZE off, a loop that begins again at once: the frame said to be heard is the one the stretcher plays, to %.0f, in %d periods",
      worst, judged);
}

/* KEYLOCK on, and an end of the loop in his hand (LOOP IN, LOOP OUT): that moves to and fro while the ear is in this
 * pass or still in the one before. And EXIT or a hand then, which land on the frame that is heard */
static void with_an_end_in_hand(void) {
  static mdj_deck_t d;
  double worst = 0, landed = 0;
  int judged = 0, before = 0;
  for (int k = 0; k < 24; k++) {
    fresh(&d, noise, &PLAIN, &G126, beat_at(20) - 3000);
    put_loop(&d, beat_at(20), beat_at(k % 3 ? 21 : 22), 1);
    mdj_loop_arm(&d, mdj_pos(&d), BEAT);
    mdj_master_tempo(&d, 1);
    takes = 0;
    play(&d, out_d, 20 * PER);
    if (k & 1)
      mdj_loop_in(&d);
    else
      mdj_loop_out(&d);
    for (int p = 0; p < 600; p++) {
      if (!dice(4))
        mdj_adjust_by(&d, (int)dice(9) - 4);
      play(&d, out_d, PER);
      const double off = beside(&d);
      /* (nor while the loop is shorter than what the stretcher holds: the ear can be two passes back then) */
      if (played(&d) < 0 || d.loop_out - d.loop_in < 5000)
        continue;
      worst = fmax(worst, off);
      judged++;
      before += mdj_deck_shown_pos(&d) > mdj_pos(&d);
    }
    const double heard = played(&d);
    if (heard < 0)
      continue;
    mdj_master_tempo(&d, 0);
    landed = fmax(landed, fabs(d.clk.pos / ONE - heard));
  }
  CHECK(
      judged > 10000 && before > 500 && worst <= 3 && landed <= 3,
      "an end of the loop that runs moved to and fro by the jog: the same, to %.1f frames, in %d periods (%d with the ear in the pass before); MASTER TEMPO off then goes on from the frame that is heard, to %.1f",
      worst, judged, before, landed);
}

/* KEYLOCK on: REV, SEARCH and VINYL's start are heard for up to 95 ms more after they are over, for they are in the
 * stretcher. (w: which; k: at some place of the track, let go after some time) */
static void just_over(mdj_deck_t *d, int w, int k) {
  const how_t h = {126, 44100, 6, k % 4 < 3, 0, 0};
  fresh(d, noise, &h, &G126, beat_at(38.3 + k * 0.17));
  if (!h.mt) /* (KEY SHIFT alone) */
    mdj_key_shift_set(d, 2);
  takes = 0;
  d->hot[0] = beat_at(20);
  if (w == 3) {
    d->clk.playing = 0;
    d->vinyl = 1;
    d->start_frames = 22050;
    mdj_play_pause(d);
    while (d->ramp_dir)
      play(d, out_d, PER);
    return;
  }
  play(d, out_d, 40 * PER);
  if (w)
    mdj_search(d, w == 1 ? -1 : 1);
  else
    turns(d, 1);
  play(d, out_d, (uint32_t)(60 + k) * PER);
  if (w)
    mdj_search(d, 0);
  else
    turns(d, 0);
}

/* the place that is heard then; and a hot cue pressed then, which has to come on its beat. (While a SEARCH back is
 * still heard the last millisecond before the cue goes on forwards. And in what a start has left the speed is a mean)
 */
static void after_the_other_way(void) {
  static const char *const what[4] = {"REV", "SEARCH back", "SEARCH forward", "VINYL's start"};
  static const double PLACE[4] = {3, 6, 3, 60}, BEAT_OFF[4] = {4, 150, 4, 40};
  static mdj_deck_t d, t;
  char said[200] = "";
  int right = 1;
  for (int w = 0; w < 4; w++) {
    double place = 0, beat = 0;
    int judged = 0, came = 0;
    for (int k = 0; k < 80; k++) {
      just_over(&d, w, k);
      for (int period = 0; period < k / 4; period++) {
        const double is = played(&d);
        if (is >= 0)
          place = fmax(place, fabs(is - mdj_deck_shown_pos(&d)));
        judged += is >= 0;
        play(&d, out_d, PER);
      }
      const uint32_t gen = d.jump_gen;
      mdj_hot_press(&d, 0, 0);
      for (int period = 0; period < 200 && d.jump_gen == gen; period++) {
        twin_of(&t, &d);
        mdj_jump_drop(&t);
        memcpy(given_twin, given, sizeof given);
        takes = 0;
        mdj_deck_render(&d, out_d, PER);
      }
      if (d.jump_gen == gen || d.jump.at == MDJ_NO_JUMP)
        continue;
      came++;
      beat = fmax(beat, apart(played_on(&t, d.jump.at), d.hot[0] + d.jump.on, 1));
    }
    right &= judged > 700 && came == 80 && place <= PLACE[w] && beat <= BEAT_OFF[w];
    snprintf(said + strlen(said), sizeof said - strlen(said), "%s%s %.0f and %.0f", w ? ", " : "", what[w], place,
             beat);
  }
  CHECK(
      right,
      "KEYLOCK on, the first tenth of a second after REV, SEARCH or a start, eighty times each: the frame said to be heard is the one that is played, and a hot cue pressed then comes on its beat (frames off, both: %s)",
      said);
}

/* SEARCH is held as PAUSE brakes, KEYLOCK on, with SLIP and without: the brake ends in the middle of what the stretcher
 * takes, and the search goes on from there, for it is heard on a paused deck as well. Nothing is silent between them */
static void search_through_a_brake(void) {
  static mdj_deck_t d;
  int most = 0, moves = 0;
  for (int k = 0; k < 12; k++) {
    const how_t h = {126, 44100, 6, 1, 0, 0};
    fresh(&d, noise, &h, &G126, beat_at(20 + 0.1 * k));
    d.vinyl = 1;
    d.brake_frames = 22050 - 900 * k;
    mdj_slip_set(&d, k & 1);
    play(&d, out_d, 50 * PER);
    mdj_search(&d, 1);
    play(&d, out_d, 20 * PER);
    mdj_play_pause(&d);
    play(&d, out_d, 160 * PER);
    const uint32_t was = mdj_pos(&d);
    for (int i = 0, silent = 0; i < 160 * PER; i++) {
      silent = out_d[i * 2] || out_d[i * 2 + 1] ? 0 : silent + 1;
      most = silent > most ? silent : most;
    }
    play(&d, out_d, 40 * PER);
    moves += !d.clk.playing && mdj_pos(&d) > was + 30 * PER;
    mdj_search(&d, 0);
  }
  CHECK(
      most < 44 && moves == 12,
      "KEYLOCK on, SEARCH held as PAUSE brakes, SLIP PAUSE too: the search goes on from the paused deck (%d of 12), and nothing is silent on the way (%d frames in a row at most)",
      moves, most);
}

static void part12(void) {
  static mdj_deck_t d;
  printf("[12] the place that is heard\n");
  after_the_other_way();
  search_through_a_brake();
  in_a_tiny_loop();
  again_from_anywhere();
  with_an_end_in_hand();
  for (int key = 0; key < 3; key++) {
    /* MASTER TEMPO; with KEY SHIFT too; KEY SHIFT alone, where a nudge bends the clock */
    int judged = 0, loops = 0, bent = 0, nudge = 0, quiet = 0;
    double worst = 0;
    for (int run = 0; run < 4; run++) {
      fresh(&d, noise, &PLAIN, &G126, beat_at(8 + dice(50)));
      d.vinyl = 0;
      d.ticks_per_rev = 3840;
      if (key)
        mdj_key_shift_set(&d, (int)dice(2) * 4 - 2);
      if (key < 2)
        mdj_master_tempo(&d, 1);
      d.bend_q16 = 0;
      takes = 0;
      nudge = 0;
      for (int p = 0; p < 600; p++) {
        if (!dice(25) && !moved(&d, &nudge))
          quiet = p + 30;
        mdj_deck_nudge_read(&d, nudge, 5805);
        play(&d, out_d, PER);
        const double is = played(&d);
        if (p < quiet || is < 0)
          continue;
        const double off = fabs(is - mdj_deck_shown_pos(&d));
        if (off > worst)
          worst = off;
        judged++;
        loops += d.loop_active;
        bent += d.bend_q16 != 0;
      }
      quiet = 0;
    }
    static const char *const how[3] = {"MASTER TEMPO", "MASTER TEMPO and KEY SHIFT", "KEY SHIFT"};
    CHECK(
        judged > 1500 && loops > 300 && bent > 300 && worst <= 3,
        "%s, with PITCH BEND, the fader, nudges and loops made shorter: the frame said to be heard is the one the stretcher plays, to %.1f of them, in %d periods (%d in a loop, %d bent)",
        how[key], worst, judged, loops, bent);
  }
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: jumpwait_test DIR [PART]\n");
    return 2;
  }
  snprintf(g_wav, sizeof g_wav, "%s/jumpwait.wav", argv[1]);
  const int only = argc > 2 ? atoi(argv[2]) : 0;
  static void (*const parts[])(void) = {part1, part2, part3, part4,  part5,  part6,
                                        part7, part8, part9, part10, part11, part12};
  make_tracks();
  make_grid(&G126, 126, 44100, 0.21, 0);
  for (int i = 0; i < (int)(sizeof parts / sizeof *parts); i++)
    if (!only || only == i + 1)
      parts[i]();
  return verdict();
}
