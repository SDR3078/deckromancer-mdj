/* mdj_engine.h — the playback clock, the beat grid, and the resampler that reads the track at any speed.
 *
 * The clock is a place in the track (pos) and a rate: how many frames of the track one frame of output takes, below 0
 * when it goes backwards. Tempo, jog and the track's own sample rate all end in this one rate. mdj_clock_render gives
 * the next frames of sound and moves the clock on.
 * The grid is rekordbox's list of beats, each with its place and its tempo. How far the playhead is in its beat follows
 * from the beat just before it, so a track whose tempo wanders stays on its grid.
 * The resampler reads the 16 frames around a place through a filter (mdj_sinc.h). Where fewer are at hand, at the
 * window's edges and in the sound kept at a cue point, it takes 4 (Catmull-Rom).
 *
 * The audio thread runs all this: no lock, no allocation, no system call (SAFETY D5), and whole numbers only, for the
 * unit's core (ARM926EJ-S) has no floating point. */
#ifndef MDJ_ENGINE_H
#define MDJ_ENGINE_H
#include <stdint.h>
#include <string.h>
/* the resampler's filters */
#include "mdj_sinc.h"
struct mdj_pcm; /* the window (mdj_pcm.h): the clock reads the track through it */

/* ---- the beat grid, from rekordbox's PQTZ ---- */
typedef struct {
  uint32_t frame;
  uint16_t bpm100;
  uint8_t beat;
} mdj_beat_t;

typedef struct {
  mdj_beat_t *b;
  uint32_t n;
} mdj_grid_t;

/* the beat of the list that stands at `frame` or before it: its number in the list. 0 before the first one, too; -1:
 * the track has no grid */
__attribute__((noinline, unused)) static int mdj_grid_find(const mdj_grid_t *g, uint32_t frame) {
  if (!g->n || frame < g->b[0].frame)
    return g->n ? 0 : -1;
  uint32_t lo = 0, hi = g->n - 1;
  while (lo < hi) {
    uint32_t mid = (lo + hi + 1) / 2;
    if (g->b[mid].frame <= frame)
      lo = mid;
    else
      hi = mid - 1;
  }
  return (int)lo;
}

__attribute__((noinline, unused)) static uint32_t mdj_grid_beatlen(const mdj_beat_t *a, uint32_t rate) {
  return a->bpm100 ? (uint32_t)(((uint64_t)rate * 6000u) / a->bpm100) : 0;
}

/* Where the beat begins in which `frame` lies: the list's own, or one counted on from it at its tempo. The list often
 * begins some hundred ms into the track, with the first beat that rekordbox heard. Before that the beats go on
 * backwards at the tempo of the first, as they do on a CDJ, and past the beginning of the file as well. Such a beat has
 * a time but no place, and the answer is below 0. Were it 0 there, a synced PLAY would be off by as much as the first
 * beat lies after the file's beginning, and QUANTIZE would set cues there. FINDINGS Addendum 100 §10 */
__attribute__((noinline, unused)) static int64_t mdj_grid_prev_beat(const mdj_grid_t *g, uint32_t frame,
                                                                    uint32_t rate) {
  int i = mdj_grid_find(g, frame);
  if (i < 0)
    return frame;
  const mdj_beat_t *a = &g->b[i];
  uint32_t bl = mdj_grid_beatlen(a, rate);
  if (!bl)
    return a->frame;
  if (frame >= a->frame)
    return a->frame + ((frame - a->frame) / bl) * bl;
  uint32_t beats = ((a->frame - frame) + bl - 1) / bl; /* (before the list's first beat) */
  return (int64_t)a->frame - (int64_t)beats * bl;
}

/* its number in the bar, 1 to 4, counted on from the list in the same way. 0: the track has no grid */
__attribute__((noinline, unused)) static uint8_t mdj_grid_beat_number(const mdj_grid_t *g, uint32_t frame,
                                                                      uint32_t rate) {
  int i = mdj_grid_find(g, frame);
  if (i < 0)
    return 0;
  const mdj_beat_t *a = &g->b[i];
  uint32_t bl = mdj_grid_beatlen(a, rate);
  if (!bl)
    return a->beat;
  int k = (frame >= a->frame) ? (int)((frame - a->frame) / bl) : -(int)(((a->frame - frame) + bl - 1) / bl);
  int b = ((int)a->beat - 1 + k) % 4;
  if (b < 0)
    b += 4;
  return (uint8_t)(b + 1);
}

/* how far `frame` is in its beat, 0 to 65535 for a whole one; and the tempo and the number in the bar of the list's
 * beat there. (Past the end of the list, or before its beginning, that number is not counted on:
 * mdj_grid_beat_number) */
__attribute__((noinline, unused)) static uint32_t mdj_grid_phase_q16(const mdj_grid_t *g, uint32_t frame,
                                                                     uint16_t *bpm100, uint8_t *beat, uint32_t rate) {
  int i = mdj_grid_find(g, frame);
  if (i < 0) {
    *bpm100 = 0;
    *beat = 0;
    return 0;
  }
  const mdj_beat_t *a = &g->b[i];
  *bpm100 = a->bpm100;
  *beat = a->beat;
  uint32_t beatlen = mdj_grid_beatlen(a, rate);
  if (!beatlen)
    return 0;
  uint32_t d = (uint32_t)(frame - mdj_grid_prev_beat(g, frame, rate));
  return (uint32_t)(((uint64_t)(d % beatlen) << 16) / beatlen);
}

/* where the next beat begins: the list's, or one counted on from it */
__attribute__((noinline, unused)) static uint32_t mdj_grid_next_beat(const mdj_grid_t *g, uint32_t frame,
                                                                     uint32_t rate) {
  int i = mdj_grid_find(g, frame);
  if (i < 0)
    return frame;
  /* (the list has it) */
  if (frame >= g->b[i].frame && (uint32_t)i + 1 < g->n)
    return g->b[i + 1].frame;
  const mdj_beat_t *a = &g->b[i];
  uint32_t beatlen = mdj_grid_beatlen(a, rate);
  if (!beatlen)
    return frame;
  /* (after `frame`, so never below 0; and before the list's first beat never past that one, for they are counted back
   * from it) */
  return (uint32_t)(mdj_grid_prev_beat(g, frame, rate) + beatlen);
}

/* ---- the playback clock ---- */
typedef struct {
  /* the whole track in memory, 16 bit stereo: the tests' */
  const int16_t *src;
  uint32_t src_frames;
  struct mdj_pcm *win; /* the player's: the window. src is 0 then */
  uint32_t rate;
  int64_t pos;       /* where the clock is: frames of the track, 32.32 */
  int64_t rate_q32;  /* frames of the track for one frame of output, 32.32: below 0 backwards, 0 stands still */
  int32_t pitch_q16; /* the tempo as a factor, Q16 (65536: 0 %) */
  int32_t base_q16;  /* the track's sample rate by the DAC's, Q16 (48 kHz: 71331) */
  /* what the hand and the keys make of it, a factor as well (mdj_deck_jog.h): the nudge, a scratch, SEARCH, a start or
   * a stop. Below 0 backwards */
  int32_t jog_q16;
  int playing;
  int ended;  /* 1: it came to the track's end and stopped. The main loop takes it back */
  int interp; /* 1: the 16 taps, blended between two of 64 phases. 0: the 4 taps */
  int no_aa;  /* 1: the whole-band filter at any rate (the tests alone) */
  /* the filter in use: 0 is MDJ_SINC, 1 to 4 are MDJ_SINC_AA's (mdj_sinc_bank_index) */
  int aa_bank;
  /* the silent stop (below). edge: 1 while the clock is held at the window's edge. edge_in: over how many frames the
   * sound still has to fade in */
  int edge, edge_in;
  int64_t edge_at; /* where it is held. When the clock is elsewhere, something has moved it, and the hold is over */
  uint32_t stops;  /* how many calls were silent for it (for the tests, the sim and the per-frame record) */
} mdj_clock_t;

#define MDJ_OUT_RATE 44100 /* the DAC's rate */

static inline void mdj_clock_init(mdj_clock_t *c, const int16_t *src, uint32_t frames, uint32_t rate) {
  memset(c, 0, sizeof *c);
  c->src = src;
  c->src_frames = frames;
  c->rate = rate;
  c->base_q16 = rate == MDJ_OUT_RATE || rate == 0 ? 65536 : (int32_t)(((int64_t)rate << 16) / MDJ_OUT_RATE);
  c->pitch_q16 = 65536;
  c->jog_q16 = 65536;
  /* (the 4 taps begin one frame before the place) */
  c->pos = (int64_t)1 << 32;
  c->rate_q32 = (int64_t)c->base_q16 << 16;
}

/* so many frames at the DAC's rate, 32.32, as frames of the track. (At 44.1 kHz they are the same, to the last bit) */
static inline int64_t mdj_clock_frames(const mdj_clock_t *c, int64_t at_dac) {
  return c->base_q16 == 65536 ? at_dac : (at_dac >> 8) * c->base_q16 >> 8;
}

__attribute__((noinline, unused)) static void mdj_clock_update_rate(mdj_clock_t *c) {
  c->rate_q32 = mdj_clock_frames(c, (int64_t)c->pitch_q16 * c->jog_q16);
}

/* the frame of a place, 32.32. (Backwards, the last frame of a block can go past the track's start. The next block
 * holds the clock there, or turns it round in a loop: until then the first frame is the answer) */
static inline uint32_t mdj_frame_at(int64_t place) {
  return place < (int64_t)1 << 32 ? 1 : (uint32_t)(place >> 32);
}

static inline uint32_t mdj_clock_frame(const mdj_clock_t *c) {
  return mdj_frame_at(c->pos);
}

/* where a track ends, 32.32: on its last frame but one, for the 4 taps reach two frames on. There the clock stops */
static inline int64_t mdj_clock_end(const mdj_clock_t *c) {
  return (int64_t)(c->src_frames > 3 ? c->src_frames - 2 : 1) << 32;
}

/* a place, 32.32, but in the track. Behind its end there is nothing to hear or to show, and a loop or a CUE point there
 * would be of no use. FINDINGS Addendum 107 §3g */
static inline int64_t mdj_clock_within(const mdj_clock_t *c, int64_t place) {
  const int64_t first = (int64_t)1 << 32, end = mdj_clock_end(c);
  return place < first ? first : place > end ? end : place;
}

/* (a cue point off the stick can lie behind the end, when the file has become another one since) */
static inline void mdj_clock_seek(mdj_clock_t *c, uint32_t frame) {
  c->pos = mdj_clock_within(c, (int64_t)frame << 32);
}

/* Catmull-Rom, one channel: the value at t (Q16) between p1 and p2 */
static inline int16_t mdj_crom(int16_t p0, int16_t p1, int16_t p2, int16_t p3, uint32_t t_q16) {
  /* (in Q15, with products of 64 bits) */
  int64_t t = t_q16 >> 1;
  int64_t t2 = (t * t) >> 15, t3 = (t2 * t) >> 15;
  int64_t a0 = -p0 + 3 * p1 - 3 * p2 + p3, a1 = 2 * p0 - 5 * p1 + 4 * p2 - p3, a2 = -p0 + p2, a3 = 2 * p1;
  int64_t v = ((a0 * t3) >> 15) + ((a1 * t2) >> 15) + ((a2 * t) >> 15) + a3;
  v >>= 1;
  if (v > 32767)
    v = 32767;
  if (v < -32768)
    v = -32768;
  return (int16_t)v;
}

/* a filter table (mdj_sinc.h) */
typedef const int16_t (*mdj_sinc_bank_t)[MDJ_SINC_TAPS];

/* Which filter for a rate? Up to 1.25 the whole band: at +8 % only what lies above 20.4 kHz folds back, which nobody
 * hears, and the top octave is worth more. Faster than that, in a scratch or a backspin, a filter that cuts at 1/3,
 * 1/4, 1/6 or 1/8 of the sample rate: up to 1.5, 2 and 3, and above. For at a rate r the output has room only for what
 * lies below half the sample rate divided by r.
 * It is chosen once a call of mdj_clock_render, in which the rate stays the same. A filter is left only 2 % below the
 * rate that brought it in: a tempo on the border does not go back and forth with every block. FINDINGS Addendum 52 */
static inline int mdj_sinc_bank_index(int64_t rate_q32, int cur) {
  static const int64_t up[4] = {(int64_t)(1.25 * 4294967296.0), (int64_t)(1.5 * 4294967296.0),
                                (int64_t)(2.0 * 4294967296.0), (int64_t)(3.0 * 4294967296.0)};
  int64_t a = rate_q32 < 0 ? -rate_q32 : rate_q32;
  int want = 0;
  while (want < 4 && a > up[want])
    want++;
  if (want > cur)
    return want;
  if (want < cur && a <= up[cur - 1] - up[cur - 1] / 50)
    return want;
  return cur;
}

static inline mdj_sinc_bank_t mdj_sinc_bank(int index) {
  return index <= 0 ? MDJ_SINC : MDJ_SINC_AA[index > 4 ? 3 : index - 1];
}

/* the windowed sinc: the value at t (Q16) between the frames s[7] and s[8] of 16, both channels. Its taps are blended
 * between the two nearest of 64 phases. The sum of 16 products stays in 32 bits, for the taps' sizes add up to less
 * than 2.0. Phase 0 leaves only the frame itself, so at a tempo of 0 % the sound is the track's, bit for bit */
static inline void mdj_sinc16b(mdj_sinc_bank_t bank, const int16_t *s, uint32_t t_q16, int16_t *l, int16_t *r) {
  uint32_t ph = t_q16 >> 10, sub = t_q16 & 1023;
  const int16_t *c0 = bank[ph], *c1 = bank[ph + 1];
  int32_t al = 0, ar = 0;
  for (int k = 0; k < MDJ_SINC_TAPS; k++) {
    int32_t c = c0[k] + (((int32_t)(c1[k] - c0[k]) * (int32_t)sub) >> 10);
    al += c * s[k * 2];
    ar += c * s[k * 2 + 1];
  }
  al = (al + 8192) >> 14;
  ar = (ar + 8192) >> 14;
  if (al > 32767)
    al = 32767;
  if (al < -32768)
    al = -32768;
  if (ar > 32767)
    ar = 32767;
  if (ar < -32768)
    ar = -32768;
  *l = (int16_t)al;
  *r = (int16_t)ar;
}

/* What the window gives the clock (mdj_pcm.h). They are weak, so that a test with its track in memory links without the
 * window; it leaves clk.win at 0 */
/* the 4 taps, frames ip-1..ip+2, at *s. 0: they are not there */
__attribute__((weak)) int mdj_pcm_taps(struct mdj_pcm *w, uint32_t ip, const int16_t **s);
/* the 16 taps, frames ip-7..ip+8, at *s. 0: not all of them are in the ring, and the 4 taps are taken */
__attribute__((weak)) int mdj_pcm_taps16(struct mdj_pcm *w, uint32_t ip, const int16_t **s);
/* frame ip was not there: the window is asked to come */
__attribute__((weak)) void mdj_pcm_miss_cb(struct mdj_pcm *w, uint32_t ip);
/* once a period: where the playhead is, and which loop's start has to stay */
__attribute__((weak)) void mdj_pcm_hint(struct mdj_pcm *w, uint32_t want, uint32_t pin);
/* where SLIP's track runs on (0xffffffff: it does not): its sound is kept ready there */
__attribute__((weak)) void mdj_pcm_shadow(struct mdj_pcm *w, uint32_t shadow);
/* the deck is going to jump to frame `to` (0: it is not). 1: the sound is ready there, else it is asked for */
__attribute__((weak)) int mdj_pcm_next(struct mdj_pcm *w, uint32_t to, uint32_t lead);
/* the frames ip..ip+k-1, k <= n, as the ring has them, in one piece at *s. 0: ip is not in it */
__attribute__((weak)) uint32_t mdj_pcm_span(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s);
/* the same, but each frame from where the 4 taps would find it: the ring, or a slot at a cue point */
__attribute__((weak)) uint32_t mdj_pcm_span1(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s);
/* the lowest frame whose 4 taps the ring has, when it has those of ip; else 0 */
__attribute__((weak)) uint32_t mdj_pcm_floor(struct mdj_pcm *w, uint32_t ip);
/* 1: the ring has the frames f..f+n-1 (what the CDJ's pause repeats, mdj_deck_render.h) */
__attribute__((weak)) int mdj_pcm_holds(struct mdj_pcm *w, uint32_t f, uint32_t n);
/* The silent stop (DECISIONS Q215). Backwards the clock can run faster than the decoder fills: a backspin, a scratch,
 * REV. Then the sound fades out over the last MDJ_EDGE_FADE frames of output before the lowest frame of the window.
 * There the clock is held, silent, whatever the platter does backwards, as it is at the track's start. Forwards it
 * plays on from there and fades in. Backwards it goes on when MDJ_EDGE_MARGIN of the track are decoded below it.
 * Without that one would hear each piece as the decoder adds it: 0.2 s of sound, then a gap.
 * Nothing is asked of the decoder for it. The playhead stays in the window, so that stays where it is and is filled
 * behind in its usual order (mdj_pcm.h) */
#define MDJ_EDGE_FADE         128              /* 2.9 ms; a power of two, for the fade goes by steps of 32768/128 */
#define MDJ_EDGE_MARGIN(rate) ((rate) * 4 / 5) /* 0.8 s of the track */

/* the frame just written at *o fades in after a hold, or out before the edge lo, when it goes backwards (0: it does
 * not). arate: the rate's size, 32.32 */
static inline void mdj_clock_fade(mdj_clock_t *c, int16_t *o, uint32_t lo, int64_t arate) {
  int32_t g = 32768;
  if (c->edge_in) {
    g = (MDJ_EDGE_FADE - c->edge_in) << 8;
    c->edge_in--;
  }
  if (lo) {
    int64_t d = (c->pos - ((int64_t)lo << 32)) / arate;
    if (d < MDJ_EDGE_FADE && (int32_t)d << 8 < g)
      g = (int32_t)d << 8;
  }
  o[0] = (int16_t)((o[0] * g) >> 15);
  o[1] = (int16_t)((o[1] * g) >> 15);
}

/* The next n frames of output, and the clock moves on. How many are sound: n, or fewer at the track's end and where the
 * window has not got them. The rest is silence, and the clock waits there. 0 when it does not play.
 *
 * Two short cuts give the same sound as frame by frame, bit for bit:
 *   - at exactly 1.0 and on a whole frame, each frame of output is a frame of the track, and they are copied
 *     (mdj_pcm_span1);
 *   - else the 16 taps come out of a stretch of the ring that is looked up once (mdj_pcm_span). A look-up for each
 *     frame would cost a division, which the unit's core does not have.
 * A stretch stays good for the whole call. The decoder does not run in the middle of it, for the unit has one core and
 * the audio thread runs in real time; and near the playhead the window gives up no frame. FINDINGS Addendum 77 §10 */
static inline uint32_t mdj_clock_render(mdj_clock_t *c, int16_t *out, uint32_t n) {
  if (!c->playing || (!c->src && !c->win)) {
    memset(out, 0, n * 4);
    return 0;
  }
  uint32_t done = 0;
  if (!c->no_aa)
    c->aa_bank = mdj_sinc_bank_index(c->rate_q32, c->aa_bank);
  mdj_sinc_bank_t bank = mdj_sinc_bank(c->no_aa ? 0 : c->aa_bank);
  /* the silent stop: lo is the window's edge while the clock goes backwards in it, else 0; fz is where the fade
   * begins */
  uint32_t lo = 0;
  int64_t ar = c->rate_q32 < 0 ? -c->rate_q32 : c->rate_q32, fz = INT64_MIN;
  /* (something else has moved the clock: a jump, a loop, SLIP) */
  if (c->edge && c->pos != c->edge_at)
    c->edge = 0;
  if (c->win && mdj_pcm_floor && (c->rate_q32 < 0 || c->edge)) {
    uint32_t ip0 = (uint32_t)(c->pos >> 32);
    lo = mdj_pcm_floor(c->win, ip0);
    if (c->edge) {
      /* still held */
      if (lo && c->rate_q32 <= 0 && ip0 - lo < MDJ_EDGE_MARGIN(c->rate)) {
        c->stops++;
        memset(out, 0, n * 4);
        return n;
      }
      /* on from there: forwards, or backwards with 0.8 s below it */
      c->edge = 0;
      c->edge_in = MDJ_EDGE_FADE;
    }
    if (c->rate_q32 >= 0)
      lo = 0;
    else if (lo)
      fz = ((int64_t)lo << 32) + ar * MDJ_EDGE_FADE;
  }
  /* the first short cut (not while the sound fades in) */
  int one = c->rate_q32 == ((int64_t)1 << 32) && c->win && mdj_pcm_span1 && !c->edge_in;
  /* the second one's stretch: the frames sp_lo..sp_hi-1, at sp_s */
  const int16_t *sp_s = 0;
  int64_t sp_lo = 0, sp_hi = 0;
  for (; done < n; done++) {
    int64_t ip = c->pos >> 32;
    uint32_t frac = (uint32_t)((c->pos & 0xffffffff) >> 16);
    /* the track's start: backwards the clock is held there */
    if (ip < 1) {
      c->pos = (int64_t)1 << 32;
      if (c->rate_q32 <= 0) {
        memset(out + done * 2, 0, (n - done) * 4);
        return n;
      }
      ip = 1;
      frac = 0;
    }
    /* the window's edge: the silent stop */
    if (ip < lo) {
      c->pos = c->edge_at = (int64_t)lo << 32;
      c->edge = 1;
      c->stops++;
      memset(out + done * 2, 0, (n - done) * 4);
      return n;
    }
    /* the track's end: the main loop looks at `ended`, and loads the next one when PLAY MODE says so. (At speed the
     * last step can go a few frames past it) */
    if (ip + 2 >= c->src_frames) {
      if (c->rate_q32 <= 0) { /* (it goes back from there, silent until the taps find the track; or a hand holds it) */
        out[done * 2] = out[done * 2 + 1] = 0;
        c->pos += c->rate_q32;
        continue;
      }
      c->playing = 0;
      c->ended = 1;
      c->pos = mdj_clock_within(c, c->pos);
      memset(out + done * 2, 0, (n - done) * 4);
      break;
    }
    if (one && frac == 0) {
      /* (up to the frame where the track's end is seen, above) */
      int64_t lim = (int64_t)c->src_frames - 2 - ip;
      if (lim > (int64_t)(n - done))
        lim = n - done;
      const int16_t *cs;
      uint32_t k = mdj_pcm_span1(c->win, (uint32_t)ip, (uint32_t)lim, &cs);
      /* (0: it is not there, which the taps below find too) */
      if (k) {
        memcpy(out + done * 2, cs, (size_t)k * 4);
        c->pos += (int64_t)k << 32;
        done += k - 1;
        continue;
      }
    }
    const int16_t *s;
    if (c->interp) { /* the 16 taps where they are all at hand, else the 4 below */
      const int16_t *s16 = 0;
      if (c->win) {
        if (mdj_pcm_span && ip >= 8) {
          if (!(ip - 7 >= sp_lo && ip + 9 <= sp_hi)) {
            const int16_t *ss = 0;
            uint32_t w =
                (uint32_t)(((uint64_t)(n - done) * (uint64_t)(c->rate_q32 < 0 ? -c->rate_q32 : c->rate_q32)) >> 32) +
                18;
            /* (as many as the rest of the call reads. Backwards they lie before this frame's last one: all of them, or
             * those behind the place where the ring begins anew) */
            int64_t from = ip + 9 - w;
            uint32_t k = 0;
            if (c->rate_q32 < 0 && from >= 0) {
              k = mdj_pcm_span(c->win, (uint32_t)from, w, &ss);
              if (k && k < w) {
                from += k;
                k = mdj_pcm_span(c->win, (uint32_t)from, w - k, &ss);
              }
            }
            if (from > ip - 7 || from + k < ip + 9) {
              from = ip - 7;
              k = mdj_pcm_span(c->win, (uint32_t)from, w, &ss);
            }
            /* (fewer than 16 at the window's top or at the end of the ring: then they are looked up by themselves) */
            if (k >= 16) {
              sp_lo = from;
              sp_hi = from + k;
              sp_s = ss;
            } else
              sp_lo = sp_hi = 0;
          }
          if (ip - 7 >= sp_lo && ip + 9 <= sp_hi)
            s16 = sp_s + (size_t)(ip - 7 - sp_lo) * 2;
        }
        if (!s16 && mdj_pcm_taps16)
          mdj_pcm_taps16(c->win, (uint32_t)ip, &s16);
      } else if (ip >= 8 && ip + 9 <= c->src_frames)
        s16 = c->src + (ip - 7) * 2;
      if (s16) {
        mdj_sinc16b(bank, s16, frac, &out[done * 2], &out[done * 2 + 1]);
        if (c->edge_in || c->pos < fz)
          mdj_clock_fade(c, out + done * 2, lo, ar);
        c->pos += c->rate_q32;
        continue;
      }
    }
    /* the window has not got it: silence, and the clock waits */
    if (c->win) {
      if (!mdj_pcm_taps(c->win, (uint32_t)ip, &s)) {
        mdj_pcm_miss_cb(c->win, (uint32_t)ip);
        memset(out + done * 2, 0, (n - done) * 4);
        break;
      }
    } else
      s = c->src + (ip - 1) * 2;
    out[done * 2] = mdj_crom(s[0], s[2], s[4], s[6], frac);
    out[done * 2 + 1] = mdj_crom(s[1], s[3], s[5], s[7], frac);
    if (c->edge_in || c->pos < fz)
      mdj_clock_fade(c, out + done * 2, lo, ar);
    c->pos += c->rate_q32;
  }
  /* (the last frame went past the edge: the next call begins held there, for below the window it would find nothing) */
  if (lo && c->pos < ((int64_t)lo << 32)) {
    c->pos = c->edge_at = (int64_t)lo << 32;
    c->edge = 1;
  }
  return done;
}
#endif
