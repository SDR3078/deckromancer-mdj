/* fillorder_test — the decoded window's fill order after a jump and the decoder's urgency, Gemini's way (test player
 * 6d; src/dj/mdj_pcm.h's mdj_pcm_fill_step, src/dj/mdj_decprio.h's mdj_dec_urgent; the main tree's DECISIONS Q182-Q185;
 * FINDINGS Addendum 81 §1-§4; Gemini's own order, read from its app, in work/gemini_buffer/REPORT.md outside the tree:
 * nothing of its code here). No hardware, no real track: a WAV source the test writes (16-bit mono, frame f's sample
 * pat(f), so every frame read back can be checked), the real window, deck, reader feeds and urgency rule; test player
 * 6c's fill step and urgency rule copied below (c6_fill_step, c6_dec_urgent) as the "before". 44.1 kHz, the player's
 * window (60 s, 20 s kept behind: 39 s ahead), the near margins 2 s.
 *   [1] the order after a far jump, the playhead parked at the jump's point (a paused deck after CUE), then playing at
 *       an eighth of the decoder's speed: 2 s ahead, 2 s behind, ahead to 4 s, behind to 7 s and on to 20 s while the
 *       ahead side holds at most 4.5 s and a frame (the forward run's end), and only then the rest ahead to 39 s; every
 *       frame in the window the source's; 6c's step, for the record, decodes its 39 s ahead before 7 s behind
 *   [2] the top-up: one step from windows laid out by hand, 10 s behind with more of the track behind it: ahead 3.9 s,
 *       the decoder after a back-fill: forward; 4.1 s: behind; 4.1 s with the decoder at the top (a forward run going
 *       on): forward, no seek; 4.5 s at the top: behind. Playing at an eighth of the decoder's speed through the behind
 *       fill: once 4 s were ahead, never under 4 s less a step's play, and every top-up one run to 4.5 s with one seek
 *       (not a seek a frame)
 *   [3] behind first while the playhead moves backwards (a scratch under the hand, a backspin's coast, REV), the
 *       direction read from the playhead's moves as the decoder sees them: back 256 frames to 2 s, backwards; further
 *       (a jump back), forwards; on 256 frames, forwards; less, as it was. 3 s ahead and 5 s behind: moving forward,
 *       ahead first; moving back, behind first (6c: ahead); moving back from 6 s behind, behind first on to the whole
 *       20 s though it passes 6.7 s, ahead still under 4 s, and then, moving on back, a whole chunk at a time (one seek
 *       a chunk, not one a period); from 10 s behind (not under 6.7 s), ahead first; a full window moving back with 5 s
 *       behind gives up its newest frames for the back-fill, the ahead side keeping more than 4 s (6c: nothing); a jump
 *       inside the window throws nothing away; REV at 1x for 30 s from a full window (20 s behind, 39 s ahead), the
 *       decoder at four times the real time: no silent period (6c's step: silent periods at the window's bottom once
 *       its 20 s behind ran out)
 *   [4] a far hot cue and a big backspin 1, 2 and 3 s after it (the hand winds the platter back to 1,600 degrees a
 *       second, 8x, in 0.2 s, holds it 0.3 s, and the slow corner; or 0.8 s, and the nominal corner; let go, it slows
 *       evenly to a stop in 2 s: about 11 and 15 s of track back), through the real deck and the reader's feeds, on
 *       farjump_test.c's model of the unit's one CPU (the far-jump re-check's: 256-frame periods, the audio thread's of
 *       each first, 7 % for interrupts and other processes, the rest shared by the kernel's weights between the main
 *       loop — a frame drawn every 33.3 ms, 5.8 ms of CPU, at nice 0 — and the decoder at the nice level its urgency
 *       rule gives it; a step's cost from its seeks and decoded frames, the study's instruction counts for MP3 44.1
 *       kHz, at 1.5 and 2.0 cycles an instruction), MASTER TEMPO off and on: 2 and 3 s after the hot cue 6c's step and
 *       urgency run out of the window (silent periods), 6d's do not; 1 s after it the backspin outruns the decoder
 *       either way (6d's silence no longer than 6c's)
 *   [5] the refill after a far jump on that model (MP3 44.1 kHz, MASTER TEMPO off, the deck playing): decoder steps,
 *       seeks and instructions until 4 s ahead and 7 s behind are both decoded, until 20 s behind, until the whole
 *       window; over the first 2 s and 6 s after the jump the decoder's urgent time, the main loop's share of the CPU
 *       and its frames (a second; the longest from a frame's start to its flip); 6c's and 6d's, printed: 6d's 7 s and
 *       20 s behind sooner, its frames at least 20 a second, none longer than 40 ms to its flip
 *   [6] the thresholds as mdj_pcm_init sets them (release A59, FINDINGS Addendum 82 §2: the independent check of test
 *       player 6d found no test pinning the 7 s behind, a mutation to 5 s passing every leg): 4, 4.5, 7 and 6.7 s
 *       (ahead_lo, ahead_hi, behind_lo, rev_from) at 44.1, 48, 96 and 192 kHz in the player's window (60 s, 20 s
 *       behind), each at most its side's margin (at 192 kHz the 20 s of a 48 kHz window are 5 s: behind_lo and rev_from
 *       5 s)
 *   [7] (test player 6f; DECISIONS Q199's first item, Q203) [4]'s far hot cue and big backspins on the same model under
 *       its three urgency rules (tests/old_rules.h: A as 6d's, B urgent for what playback needs; N the near margins,
 *       6c's), and since 6f2 the player's own (src/dj/mdj_decprio.h: U), and without and with 4 s kept before the hot
 *       cue (mdj_pcm_set_cues's nb; at the jump the decoder copies the pre-roll into the window, its cost on the model
 *       12 instructions' worth a frame copied, an assumption): with them no silent period 1, 2 or 3 s after the jump
 *       under every rule, both corners, MASTER TEMPO off and on (without them 1 s after, silent periods under every
 *       rule); without them B no worse than A 2 and 3 s after
 *   [8] [5]'s refill under the three rules, without and with the 4 s before the hot cue, every figure printed: the
 *       screen in the first 2 s at least as fast under B as under A and under N as under B, the decoder urgent no
 *       longer; with the 4 s before, 4 s ahead and 7 s behind sooner under every rule and the screen no slower; at
 *       least 20 frames a second, none over 40 ms
 *   [9] the pre-rolls built in the background after a load on the model (the CUE point at 1 s and eight hot cues to 100
 *       s, the deck playing): the time until every one is whole (its part from the point on and its 4 s before), the
 *       instructions from the load, the screen meanwhile (at least 28 frames a second: the decoder at its background
 *       level), the before parts the source's frames; then a hot cue moved 2 s: its pre-roll alone rebuilt (the other
 *       eight slots' state words untouched), under a third of the nine before parts' instructions
 * Host, ASan+UBSan, 32-bit and ARMv5 (verify.sh), the same output. usage: fillorder_test DIR (DIR: where the WAV source
 * goes, about 11 MB) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "dj/mdj_src.h"
/* the decoder's seeks and decoded frames, counted (farjump_test.c's way): mdj_pcm.h's calls, and c6_fill_step's, go
 * through these */
static uint64_t n_seek, n_frames;

static inline int fo_seek(mdj_src_t *s, int64_t pcm) {
  n_seek++;
  return mdj_src_seek(s, pcm);
}

static inline uint32_t fo_decode(mdj_src_t *s, int16_t *o, uint32_t mx) {
  uint32_t n = mdj_src_decode(s, o, mx);
  n_frames += n;
  return n;
}

#define mdj_src_seek   fo_seek
#define mdj_src_decode fo_decode
#define MDJ_PCM_NO_ENGINE_GLUE
#include "dj/mdj_pcm.h"
#include "dj/mdj_deck.h"
#include "dj/mdj_reader.h"
#define MDJ_DEC_SETPRIO(tid, nice) ((void)(tid), (void)(nice))
#include "dj/mdj_decprio.h"
#include "old_rules.h"
#include "wav_make.h"
#include "check.h"

/* the window's glue (mdj_pcm.h's, MDJ_PCM_NO_ENGINE_GLUE above) with the silent stop's edge switched (test player 6f2):
 * g_stop 1, the player's (mdj_pcm_floor as mdj_pcm.h has it); 0, none (the engine's path before 6f2: a window miss
 * going backwards, its re-centre request and its stutter), so that [4] still compares 6c's and 6d's fill orders on the
 * stutter it was written for */
static int g_stop = 1;

int mdj_pcm_taps(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  return mdj_pcm_taps_inline((mdj_pcm_t *)w, ip, s);
}

int mdj_pcm_taps16(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  return mdj_pcm_taps16_inline((mdj_pcm_t *)w, ip, s);
}

void mdj_pcm_miss_cb(struct mdj_pcm *w, uint32_t ip) {
  mdj_pcm_miss((mdj_pcm_t *)w, ip);
}

void mdj_pcm_hint(struct mdj_pcm *w, uint32_t want, uint32_t pin) {
  mdj_pcm_t *p = (mdj_pcm_t *)w;
  p->want = want;
  p->pin = pin;
  if (!p->seek_req && !mdj_pcm_has(p, want, 1)) {
    MDJ_PCM_BARRIER();
    p->seek_req = 1;
  }
}

void mdj_pcm_shadow(struct mdj_pcm *w, uint32_t shadow) {
  ((mdj_pcm_t *)w)->shadow = shadow;
}

uint32_t mdj_pcm_span(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  return mdj_pcm_span_inline((mdj_pcm_t *)w, ip, n, s);
}

uint32_t mdj_pcm_span1(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  return mdj_pcm_span1_inline((mdj_pcm_t *)w, ip, n, s);
}

uint32_t mdj_pcm_floor(struct mdj_pcm *w, uint32_t ip) {
  return g_stop ? mdj_pcm_floor_inline((mdj_pcm_t *)w, ip) : 0;
}

#define R     44100u
#define CHUNK (MDJ_PCM_BACKCHUNK * 1152)

/* test player 6c's mdj_pcm_fill_step (src/dj/mdj_pcm.h before 6d), as it was but for its debug trace and hooks: the
 * near margins, then the rest ahead (39 s), then the behind margin */
static inline int c6_fill_step(mdj_pcm_t *p) {
  mdj_src_t *m = p->mp3;
  uint32_t w = p->want;
  if (p->seek_req) {
    if (m->offline)
      return 0;
    p->seek_req = 0;
    int under = w <= p->base && p->base - w <= p->near && p->len > 0;
    uint32_t t0 = p->base + p->len;
    int over = p->len > 0 && w + 4 > t0 && (w < t0 || w - t0 <= p->preroll) && mdj_pcm_cue_covers(p, w);
    if (!under && !over && !(w >= p->base + 4 && w + 4 <= t0)) {
      uint32_t from = w > 8 ? w - 8 : 0;
      mdj_src_seek(m, from);
      p->dec_pos = from;
      p->len = 0;
      MDJ_PCM_BARRIER();
      p->base = from;
      MDJ_PCM_BARRIER();
    }
  }
  uint32_t b = p->base, l = p->len;
  uint32_t top = b + l;
  uint32_t ahead_now = top > w ? top - w : 0, behind_now = (w > b && w <= top) ? w - b : 0;
  uint32_t floor = (w > p->keep_behind) ? w - p->keep_behind : 0;
  uint32_t lowest = floor;
  if (p->pin != MDJ_PCM_NOPIN && p->pin < lowest)
    lowest = p->pin;
  if (w <= b && lowest >= b && w > 8)
    lowest = w - 8;
  if (w <= b && b - w <= p->near && l + MDJ_PCM_BACKCHUNK * 1152 > p->cap) {
    l = p->cap - MDJ_PCM_BACKCHUNK * 1152;
    p->len = l;
    MDJ_PCM_BARRIER();
    top = b + l;
  }
  int fwd_ok = top<p->total, back_ok = b> lowest && l + MDJ_PCM_BACKCHUNK * 1152 <= p->cap;
  int do_fwd = (w <= b && back_ok)                 ? 0
               : (ahead_now < p->near && fwd_ok)   ? 1
               : (behind_now < p->near && back_ok) ? 0
               : (ahead_now < p->ahead && fwd_ok)  ? 1
               : back_ok                           ? 0
                                                   : -1;
  {
    uint32_t sh = p->shadow;
    if (sh != MDJ_PCM_NOPIN && !(ahead_now < p->near && fwd_ok) && !(behind_now < p->near && back_ok) &&
        !mdj_pcm_has(p, sh > 8 ? sh - 8 : 0, p->preroll / 2)) {
      mdj_pcm_cue_t *c = &p->cue[MDJ_PCM_SHADOW_SLOT];
      uint32_t st = sh > 8 ? sh - 8 : 0;
      int fresh = (c->valid & 1) && c->start <= st && st + p->preroll / 2 <= c->start + c->len;
      if (!fresh && st < p->total) {
        if (!c->buf)
          c->buf = (int16_t *)malloc((size_t)p->preroll * 4);
        if (c->buf) {
          c->valid = 0;
          MDJ_PCM_BARRIER();
          c->start = st;
          mdj_src_seek(m, st);
          uint32_t n = mdj_src_decode(m, c->buf, p->preroll);
          p->dec_pos = -1;
          c->len = n;
          MDJ_PCM_BARRIER();
          c->valid = n >= 8;
          return m->io_error ? 0 : 1;
        }
      }
    }
  }
  if (do_fwd == 1) {
    if (p->dec_pos != top) {
      mdj_src_seek(m, top);
      p->dec_pos = top;
    }
    uint32_t n = mdj_src_decode(m, p->tmp, 1152);
    if (!n) {
      if (!m->io_error)
        p->total = (uint32_t)m->pos;
      return 0;
    }
    if (!mdj_pcm_append(p, n))
      return 0;
    p->dec_pos += n;
    return (int)n;
  }
  if (do_fwd == 0) {
    uint32_t chunk = MDJ_PCM_BACKCHUNK * 1152;
    if (chunk > b - lowest)
      chunk = b - lowest;
    uint32_t from = b - chunk;
    if (!chunk)
      return 0;
    mdj_src_seek(m, from);
    uint32_t n = mdj_src_decode(m, p->tmp, chunk);
    if (n != chunk)
      return 0;
    mdj_pcm_copy_in(p, from, p->tmp, n);
    MDJ_PCM_BARRIER();
    p->base = from;
    MDJ_PCM_BARRIER();
    p->len = l + n;
    p->dec_pos = -1;
    return (int)n;
  }
  if (p->cue_done_gen != p->cue_gen) {
    int gen = p->cue_gen;
    int left = 0;
    for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
      /* (test player 6f's slots: the state's bit 0, the slot's point in cue_pt, its start written here; 6c's logic as
       * it was) */
      if ((p->cue[i].valid & 1) || !p->cue[i].buf || p->cue_prio[i] < 0)
        continue;
      left++;
      uint32_t st = p->cue_pt[i];
      mdj_src_seek(m, st);
      uint32_t n = mdj_src_decode(m, p->cue[i].buf, p->preroll);
      p->dec_pos = -1;
      p->cue[i].start = st;
      if (gen != p->cue_gen)
        return 1;
      if (m->io_error)
        return 0;
      if (n >= 8) {
        p->cue[i].len = n;
        MDJ_PCM_BARRIER();
        p->cue[i].valid |= 1;
      } else {
        p->cue[i].len = 0;
        p->cue[i].valid |= 1;
      }
      left--;
      return 1;
    }
    if (!left)
      p->cue_done_gen = gen;
  }
  return 0;
}

/* test player 6c's mdj_dec_urgent (src/dj/mdj_decprio.h before 6d; 6f's rule N was the same): urgent under the near
 * margins, once urgent until 1.5 of them ahead */
static inline int c6_dec_urgent(int seek_req, uint32_t want, uint32_t base, uint32_t len, uint32_t total, uint32_t near,
                                uint32_t keep_behind, uint32_t cap, int was) {
  if (seek_req)
    return 1;
  uint32_t top = base + len;
  if (want < base || (want >= top && top < total))
    return 1;
  if (want >= top)
    return 0;
  uint32_t ahead = top - want, behind = want - base, floor = want > keep_behind ? want - keep_behind : 0;
  if (top < total && ahead < near + (was ? near / 2 : 0))
    return 1;
  return base > floor && behind < near && len + MDJ_PCM_BACKCHUNK * 1152 <= cap;
}

typedef int (*fill_fn)(mdj_pcm_t *);
typedef int (*urg_fn)(const mdj_pcm_t *, int);

static int fill6d(mdj_pcm_t *p) {
  return mdj_pcm_fill_step(p);
}

/* 6d's, which 6f called rule A */
static int urg6d(const mdj_pcm_t *w, int was) {
  return old_dec_urgent(OLD_RULE_A, w->seek_req, w, was);
}

static int urg6c(const mdj_pcm_t *w, int was) {
  return c6_dec_urgent(w->seek_req, w->want, w->base, w->len, w->total, w->near, w->keep_behind, w->cap, was);
}

/* test player 6f's rule B (DECISIONS Q203): urgent for what playback needs */
static int urgB(const mdj_pcm_t *w, int was) {
  return old_dec_urgent(OLD_RULE_B, w->seek_req, w, was);
}

/* the player's own, rule U since test player 6f2 (DECISIONS Q217): urgent only while under 1 s is ready ahead, nothing
 * behind; the deck's transport never plays back here (back 0: the backspins are the platter's, which hurry nobody since
 * DECISIONS Q221, decprio_test [5]) */
static int urgU(const mdj_pcm_t *w, int was) {
  return mdj_dec_urgent(w->seek_req, w->want, w->base, w->len, w->total, w->near, w->behind_lo, w->keep_behind, 0, was);
}

/* ---- the source and its window ---- */
static char g_path[600];

static int open_win(mdj_src_t *s, mdj_pcm_t *w) {
  if (mdj_src_open(s, g_path, MDJ_MP3_TRIM_NONE))
    return -1;
  if (mdj_pcm_init(w, s, 60, 20)) {
    mdj_src_close(s);
    return -1;
  }
  return 0;
}

static void close_win(mdj_src_t *s, mdj_pcm_t *w) {
  mdj_pcm_free(w);
  mdj_src_close(s);
}

static double sec(uint32_t f) {
  return (double)f / R;
}

static uint32_t ahead_of(const mdj_pcm_t *w) {
  uint32_t t = w->base + w->len;
  return t > w->want ? t - w->want : 0;
}

static uint32_t behind_of(const mdj_pcm_t *w) {
  return w->want > w->base && w->want <= w->base + w->len ? w->want - w->base : 0;
}

/* [base, base+len) decoded forward, the decoder at its top (at_top) or after a back-fill; the playhead want, standing
 * there (its direction forwards, no behind-first run) */
static void hand_win(mdj_pcm_t *w, uint32_t base, uint32_t len, uint32_t want, int at_top) {
  mdj_src_t *m = w->mp3;
  w->len = 0;
  w->base = base;
  uint32_t f = base;
  mdj_src_seek(m, f);
  while (f < base + len) {
    uint32_t k = base + len - f;
    if (k > CHUNK)
      k = CHUNK;
    uint32_t n = mdj_src_decode(m, w->tmp, k);
    mdj_pcm_copy_in(w, f, w->tmp, n);
    f += n;
    if (n < k)
      break;
  }
  w->len = f - base;
  w->dec_pos = at_top ? (int64_t)f : -1;
  w->seek_req = 0;
  w->want = want;
  w->dir_at = want;
  w->rev = 0;
  w->rev_run = 0;
  w->pin = MDJ_PCM_NOPIN;
  w->shadow = MDJ_PCM_NOPIN;
}

/* what one step did: its frames, forward (1), back (0) or nothing (-1), its seeks, the window after */
typedef struct {
  int n, dir;
  uint64_t seeks;
  uint32_t base, len;
  int src_ok;
} stp_t;

static stp_t step_at(mdj_pcm_t *w, fill_fn fill, uint32_t want) {
  stp_t r;
  uint32_t b0 = w->base, t0 = w->base + w->len;
  uint64_t s0 = n_seek;
  w->want = want;
  r.n = fill(w);
  r.seeks = n_seek - s0;
  r.base = w->base;
  r.len = w->len;
  r.dir = !r.n ? -1 : w->base < b0 ? 0 : w->base + w->len > t0 ? 1 : -1;
  r.src_ok = win_is_src(w);
  return r;
}

/* ---- [3]'s REV: the deck playing backwards at 1x through the window; the decoder given four times the real time in
 * decoded frames (a seek counted as three MP3 frames, the warm-up) ---- */
static int rev_run(fill_fn fill, uint32_t *silent, uint32_t *min_behind) {
  mdj_src_t s;
  mdj_pcm_t w;
  if (open_win(&s, &w))
    return -1;
  uint32_t P = 60 * R;
  w.want = P;
  w.seek_req = 1;
  for (int i = 0; i < 400000 && fill(&w); i++) {
  }
  /* (played up to 20 s behind) */
  for (int i = 0; i < 2000000 && w.base + w.len < P + 39 * R; i++) {
    w.want = P + (uint32_t)(i / 16) * 1152;
    if (!fill(&w) && w.want == P + 39 * R - 1152)
      break;
  }
  w.want = P;
  for (int i = 0; i < 400000 && fill(&w); i++) {
  }
  mdj_grid_t g = {0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, w.total, R, g);
  d->clk.win = (struct mdj_pcm *)&w;
  d->quantize = 0;
  mdj_deck_seek(d, w.want);
  d->clk.playing = 1;
  mdj_reverse(d, 1);
  static int16_t out[256 * 2];
  int64_t credit = 0;
  uint32_t u0 = (uint32_t)w.underruns;
  *min_behind = 0xffffffffu;
  for (int per = 0; per < (int)(30 * R / 256); per++) {
    /* (silent: an underrun, or since test player 6f2 the silent stop's hold) */
    uint32_t u = (uint32_t)w.underruns + d->clk.stops;
    mdj_deck_render(d, out, 256);
    if ((uint32_t)w.underruns + d->clk.stops != u)
      (*silent)++;
    uint32_t bh = behind_of(&w);
    if (bh < *min_behind)
      *min_behind = bh;
    credit += 4 * 256;
    while (credit > 0) {
      uint64_t s0 = n_seek, f0 = n_frames;
      if (!fill(&w))
        break;
      credit -= (int64_t)(n_frames - f0) + (int64_t)(n_seek - s0) * 3 * 1152;
    }
  }
  (void)u0;
  mdj_deck_free(d);
  free(d);
  close_win(&s, &w);
  return 0;
}

/* ---- [4], [5]: farjump_test.c's model of the unit's one CPU (rc_patch.py's, in integer nanoseconds), the decoder's
 * urgency rule given ---- */
#define FJ_MHZ      360
#define FJ_OTHER    70
#define FJ_AUDIO_MT 897000
#define FJ_AUDIO    556000
#define FJ_DRAW     5800000
#define FJ_PASS     150000
#define FJ_GATE     33333333
#define FJ_SETTLE   20680000
#define FJ_SLICE    250000
/* test player 6f: instructions' worth a frame the decoder copies (memcpy of 4 bytes and its cache misses: an
 * assumption, not measured) */
#define FJ_COPY     12

static int64_t cfs_weight(int nice) {
  static const int wt[40] = {88761, 71755, 56483, 46273, 36291, 29154, 23254, 18705, 14949, 11916,
                             9548,  7620,  6100,  4904,  3906,  3121,  2501,  1991,  1586,  1277,
                             1024,  820,   655,   526,   423,   335,   272,   215,   172,   137,
                             110,   87,    70,    56,    45,    36,    29,    23,    18,    15};
  if (nice < -20)
    nice = -20;
  if (nice > 19)
    nice = 19;
  return wt[nice + 20];
}

typedef struct {
  int64_t ifwd, iseek, audio;
  int cpi10;
  urg_fn urg;
  int urgent;
  int64_t debt, idle_until;
  int pending;
  uint32_t nb, nl;
  int ngen;
  int cv[MDJ_PCM_NCUE];
  uint32_t cl[MDJ_PCM_NCUE], cs[MDJ_PCM_NCUE];
  int drawing;
  int64_t draw_left, last_start, last_flip;
  /* (counted from `count_from`) */
  uint64_t steps, seeks, frames;
  int64_t instr, urgent_ns, main_ns;
  int counting;
  uint32_t flips;
  int64_t flip_max_ns, draw_start;
} fjm_t;

static void fjm_decide(fjm_t *M, mdj_pcm_t *w) {
  M->urgent = M->urg(w, M->urgent);
}

static int fjm_step(fjm_t *M, mdj_pcm_t *w, fill_fn fill) {
  uint32_t ob = w->base, ol = w->len;
  int ov[MDJ_PCM_NCUE];
  uint32_t olen[MDJ_PCM_NCUE], ost[MDJ_PCM_NCUE];
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    ov[i] = w->cue[i].valid;
    olen[i] = w->cue[i].len;
    ost[i] = w->cue[i].start;
  }
  int gen0 = w->cue_gen;
  uint64_t s0 = n_seek, f0 = n_frames;
  uint32_t c0 = w->copied;
  int r = fill(w);
  if (!r)
    return 0;
  int64_t instr = (int64_t)(n_seek - s0) * (M->iseek + M->ifwd) + (int64_t)(n_frames - f0) * M->ifwd / 1152 +
                  (int64_t)(w->copied - c0) * FJ_COPY;
  if (instr < 20000)
    instr = 20000;
  M->debt = instr * M->cpi10 * 100 / FJ_MHZ;
  if (M->counting) {
    M->steps++;
    M->seeks += n_seek - s0;
    M->frames += n_frames - f0;
    M->instr += instr;
  }
  M->nb = w->base;
  M->nl = w->len;
  M->ngen = gen0;
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    M->cv[i] = w->cue[i].valid;
    M->cl[i] = w->cue[i].len;
    M->cs[i] = w->cue[i].start;
  }
  w->base = ob;
  w->len = ol;
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    w->cue[i].valid = ov[i];
    w->cue[i].len = olen[i];
    w->cue[i].start = ost[i];
  }
  M->pending = 1;
  return 1;
}

static void fjm_publish(fjm_t *M, mdj_pcm_t *w) {
  if (!M->pending)
    return;
  M->pending = 0;
  w->len = 0;
  w->base = M->nb;
  w->len = M->nl;
  if (w->cue_gen == M->ngen)
    for (int i = 0; i < MDJ_PCM_NCUE; i++) {
      w->cue[i].start = M->cs[i];
      w->cue[i].len = M->cl[i];
      w->cue[i].valid = M->cv[i];
    }
}

/* one audio period [t0, t0+T): the audio thread rendered first (by the caller); the rest of the CPU in slices */
static void fjm_period(fjm_t *M, mdj_pcm_t *w, fill_fn fill, int64_t t0, int64_t T) {
  int n = (int)((T + FJ_SLICE - 1) / FJ_SLICE);
  for (int k = 0; k < n; k++) {
    int64_t t = t0 + T * k / n, dt = t0 + T * (k + 1) / n - t;
    int64_t avail = dt * (1000 - FJ_OTHER) / 1000 - M->audio * dt / T;
    if (avail < 0)
      avail = 0;
    if (!M->drawing) {
      int64_t due = M->last_start + FJ_GATE;
      if (M->last_flip + FJ_SETTLE > due)
        due = M->last_flip + FJ_SETTLE;
      if (due <= t + dt) {
        M->drawing = 1;
        M->draw_left = FJ_DRAW;
        M->last_start = due > t ? due : t;
      }
    }
    if (!M->drawing) {
      int64_t ps = dt * FJ_PASS / (2000000 + FJ_PASS);
      if (ps > avail)
        ps = avail;
      avail -= ps;
      if (M->counting)
        M->main_ns += ps;
    }
    if (M->debt <= 0 && !M->pending && t >= M->idle_until) {
      fjm_decide(M, w);
      /* (dec_thread's usleep(2000) when idle) */
      if (!fjm_step(M, w, fill))
        M->idle_until = t + 2000000;
    }
    if (M->counting && M->urgent)
      M->urgent_ns += dt;
    int64_t Wm = M->drawing ? 1024 : 0,
            Wd = M->debt > 0 ? cfs_weight(M->urgent ? MDJ_DEC_NICE_URGENT : MDJ_DEC_NICE_BG) : 0, W = Wm + Wd, sm = 0,
            gm = 0, gd = 0;
    if (W > 0) {
      sm = avail * Wm / W;
      gm = M->drawing && sm > M->draw_left ? M->draw_left : sm;
      gd = Wd > 0 ? avail - gm : 0;
    }
    if (M->drawing) {
      int64_t left0 = M->draw_left;
      M->draw_left -= gm;
      if (M->counting)
        M->main_ns += gm;
      if (M->draw_left <= 0) {
        int64_t te = sm > 0 ? t + dt * left0 / sm : t + dt;
        if (te > t + dt)
          te = t + dt;
        if (te < M->last_start)
          te = M->last_start;
        M->drawing = 0;
        M->last_flip = te;
        if (M->counting) {
          M->flips++;
          if (te - M->last_start > M->flip_max_ns)
            M->flip_max_ns = te - M->last_start;
        }
      }
    }
    for (int guard = 0; gd > 0 && guard < 64; guard++) {
      if (M->debt > 0) {
        int64_t p = gd < M->debt ? gd : M->debt;
        M->debt -= p;
        gd -= p;
        if (M->debt > 0)
          break;
        fjm_publish(M, w);
      }
      fjm_decide(M, w);
      if (!fjm_step(M, w, fill)) {
        M->idle_until = t + dt + 2000000;
        break;
      }
    }
  }
  if (M->debt <= 0 && M->pending)
    fjm_publish(M, w);
}

/* the platter (deg/s) at ms since the backspin's start: wound back to -1600 (8x) in 200 ms, held hold_ms (the hand on
 * it), then slowing evenly to a stop in 2 s; the touch line up while the hand holds it */
static int g_hold;

static double spin_dps(int ms) {
  if (ms < 0)
    return 0;
  if (ms < 200)
    return -1600.0 * ms / 200;
  if (ms < 200 + g_hold)
    return -1600;
  if (ms < 2200 + g_hold)
    return -1600.0 + 1600.0 * (ms - 200 - g_hold) / 2000;
  return 0;
}

/* (6f2: the window's underruns and the silent stop's held periods apart; the reverse stretches between two silent
 * periods, the shortest in frames of the source; a re-centre asked for, or the decoder urgent, while the silent stop
 * held) */
typedef struct {
  int silent_bs, silent_all;
  double back_s, min_behind_s;
  int under_bs, stops_bs, bursts, seek_held, urg_held;
  uint32_t burst_min;
} bs_res_t;

/* [4]: the deck at 10 s, its window round it and the hot cue's pre-roll at 60 s built; PLAY; 1 s later the hot cue
 * (far: outside the window); delay_ms later the backspin, the hand holding it hold_ms at 8x; slow: the slow corner; mt:
 * MASTER TEMPO */
static int bs_run(fill_fn fill, urg_fn urg, int delay_ms, int hold_ms, int slow, int mt, int pre, bs_res_t *Rs) {
  g_hold = hold_ms;
  memset(Rs, 0, sizeof *Rs);
  mdj_src_t s;
  mdj_pcm_t w;
  if (open_win(&s, &w))
    return -1;
  /* parked at 10 s: the window, then the pre-roll (pre: 4 s before the hot cue kept too, test player 6f) */
  uint32_t A = 60 * R;
  mdj_pcm_set_cues(&w, &A, 1, pre);
  w.want = 10 * R;
  w.seek_req = 1;
  for (int i = 0; i < 400000 && fill(&w); i++) {
  }
  mdj_grid_t g = {0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, w.total, R, g);
  d->clk.win = (struct mdj_pcm *)&w;
  d->quantize = 0;
  d->vinyl = 1;
  d->ticks_per_rev = 3840;
  d->hot[0] = A;
  mdj_deck_seek(d, 10 * R);
  mdj_master_tempo(d, mt);
  d->clk.playing = 1;
  fjm_t M;
  memset(&M, 0, sizeof M);
  M.ifwd = slow ? 546000 : 513000;
  M.iseek = slow ? 1600000 : 1560000;
  M.cpi10 = slow ? 20 : 15;
  M.audio = mt ? FJ_AUDIO_MT : FJ_AUDIO;
  M.urg = urg;
  M.last_start = M.last_flip = INT64_MIN / 4;
  mdj_rd_t rd;
  mdj_rd_init(&rd);
  double ang = 0;
  int32_t done = 0;
  static int16_t out[256 * 2];
  uint64_t fr = 0;
  int64_t t_us = 0;
  int64_t t_jump = 1000000, t_bs = t_jump + (int64_t)delay_ms * 1000, t_end = t_bs + (int64_t)(4200 + hold_ms) * 1000;
  double p_bs = 0, low = 1e30;
  Rs->min_behind_s = 1e30;
  Rs->burst_min = 0xffffffffu;
  int jumped = 0, was_sil = 0;
  int64_t b_from = -1;
  while (t_us < t_end) {
    t_us += 1000;
    if (!jumped && t_us >= t_jump) {
      mdj_hot_press(d, 0, 0);
      jumped = 1;
    }
    int bms = t_us >= t_bs ? (int)((t_us - t_bs) / 1000) : -1;
    int touch = bms >= 0 && bms < 200 + hold_ms;
    double dps = spin_dps(bms);
    if (bms == 0)
      p_bs = (double)mdj_pos(d) / R;
    ang += dps / 1000.0;
    /* (the driver's count every 6 ms) */
    int32_t c = 0;
    if (t_us % 6000 == 0) {
      double q = ang * 3840 / 360.0;
      int32_t at = (int32_t)(q >= 0 ? (int64_t)q : -(int64_t)(-q));
      c = at - done;
      done = at;
    }
    int16_t fd;
    uint32_t fdt;
    int ft;
    if (mdj_rd_jog(&rd, c, 1000, touch, d->touched, 1, &fd, &fdt, &ft))
      mdj_jog(d, fd, fdt, ft);
    int32_t nc;
    int64_t ndt;
    if (mdj_rd_nudge(&rd, c, 1000, 1, &nc, &ndt))
      mdj_deck_nudge_read(d, nc, ndt);
    while ((int64_t)(fr * 1000000 / R) < t_us) {
      int u = w.underruns;
      uint32_t st = d->clk.stops;
      int64_t p0 = d->clk.pos;
      mdj_deck_render(d, out, 256);
      /* (6f2: the silent stop's hold is silent too) */
      int miss = w.underruns != u, held = d->clk.stops != st, sil = miss || held;
      int bs = jumped && bms >= 0 && bms < 3200 + hold_ms;
      /* (before the decoder's share: what the render left) */
      if (bs && held) {
        Rs->seek_held += w.seek_req != 0;
        Rs->urg_held += M.urgent != 0;
      }
      int64_t t0 = (int64_t)fr * 1000000000 / R;
      fr += 256;
      int64_t t1 = (int64_t)fr * 1000000000 / R;
      fjm_period(&M, &w, fill, t0, t1 - t0);
      if (jumped) {
        Rs->silent_all += sil;
        if (bs) {
          Rs->silent_bs += sil;
          Rs->under_bs += miss;
          Rs->stops_bs += held;
          double ps = (double)mdj_pos(d) / R;
          if (ps < low)
            low = ps;
          double bh = sec(behind_of(&w));
          if (bh < Rs->min_behind_s)
            Rs->min_behind_s = bh;
          /* a stretch backwards between two silences */
          if (sil && b_from >= 0) {
            uint32_t tr = (uint32_t)((b_from - d->clk.pos) >> 32);
            if (tr < Rs->burst_min)
              Rs->burst_min = tr;
            Rs->bursts++;
            b_from = -1;
          } else if (!sil && was_sil && d->clk.rate_q32 < 0)
            b_from = p0;
          if (d->clk.rate_q32 >= 0)
            b_from = -1;
          was_sil = sil;
        }
      }
    }
  }
  Rs->back_s = p_bs - low;
  mdj_deck_free(d);
  free(d);
  close_win(&s, &w);
  return 0;
}

/* [10] (test player 6f2): k frames decoded below the window's base, as a back-fill puts them there */
static void grow_below(mdj_pcm_t *w, uint32_t k) {
  mdj_src_t *m = w->mp3;
  uint32_t from = w->base - k;
  mdj_src_seek(m, from);
  uint32_t f = from;
  while (f < w->base) {
    uint32_t n = w->base - f;
    if (n > CHUNK)
      n = CHUNK;
    n = mdj_src_decode(m, w->tmp, n);
    if (!n)
      break;
    mdj_pcm_copy_in(w, f, w->tmp, n);
    f += n;
  }
  w->len += w->base - from;
  w->base = from;
}

/* [10]: n output frames from the clock, each against the source frame it plays at a whole frame (frac 0) under the gain
 * g(j) (Q15, 32768 = whole): the frames that differ */
static int fade_bad(const int16_t *o, uint32_t n, uint32_t f0, int dir, int (*g)(uint32_t)) {
  int bad = 0;
  for (uint32_t j = 0; j < n; j++) {
    int16_t v = pat(f0 + (uint32_t)(dir * (int)j));
    int16_t e = (int16_t)((v * g(j)) >> 15);
    if (o[j * 2] != e || o[j * 2 + 1] != e)
      bad++;
  }
  return bad;
}

static uint32_t g_lo, g_from;

/* (backwards from g_from: the fade-out over the last 128 frames above g_lo) */
static int g_out(uint32_t j) {
  uint32_t d = g_from - j - g_lo;
  return d < MDJ_EDGE_FADE ? (int)(d << 8) : 32768;
}

/* (the fade back in over the first 128) */
static int g_in(uint32_t j) {
  return j < MDJ_EDGE_FADE ? (int)(j << 8) : 32768;
}

/* [5]: the refill's figures, the model counting from the jump: steps, seeks and instructions to 4 s ahead and 7 s
 * behind, to 20 s behind, to the whole window; over the first 2 s and 6 s after it, the decoder's urgent time, the main
 * loop's share of the CPU, its frames */
typedef struct {
  uint64_t steps[3], seeks[3];
  int64_t instr[3], t_ns[3], urgent_ns[2], flip_max_ns[2];
  double main_pct[2], fps[2];
} rf_t;

static int refill_run(fill_fn fill, urg_fn urg, int slow, int pre, rf_t *F) {
  memset(F, 0, sizeof *F);
  for (int k = 0; k < 3; k++)
    F->t_ns[k] = -1;
  mdj_src_t s;
  mdj_pcm_t w;
  if (open_win(&s, &w))
    return -1;
  uint32_t A = 60 * R;
  mdj_pcm_set_cues(&w, &A, 1, pre);
  w.want = 10 * R;
  w.seek_req = 1;
  for (int i = 0; i < 400000 && fill(&w); i++) {
  }
  mdj_grid_t g = {0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, w.total, R, g);
  d->clk.win = (struct mdj_pcm *)&w;
  d->quantize = 0;
  d->hot[0] = A;
  mdj_deck_seek(d, 10 * R);
  d->clk.playing = 1;
  fjm_t M;
  memset(&M, 0, sizeof M);
  M.ifwd = slow ? 546000 : 513000;
  M.iseek = slow ? 1600000 : 1560000;
  M.cpi10 = slow ? 20 : 15;
  M.audio = FJ_AUDIO;
  M.urg = urg;
  M.last_start = M.last_flip = INT64_MIN / 4;
  static int16_t out[256 * 2];
  uint64_t fr = 0;
  int64_t tj = -1;
  int span = 0;
  static const int64_t SPAN[2] = {2000000000, 6000000000};
  for (int per = 0; per < (int)(30 * R / 256); per++) {
    if (tj < 0 && fr >= R) {
      mdj_hot_press(d, 0, 0);
      tj = (int64_t)fr * 1000000000 / R;
      M.counting = 1;
    }
    mdj_deck_render(d, out, 256);
    int64_t t0 = (int64_t)fr * 1000000000 / R;
    fr += 256;
    int64_t t1 = (int64_t)fr * 1000000000 / R;
    fjm_period(&M, &w, fill, t0, t1 - t0);
    if (tj < 0)
      continue;
    uint32_t a = ahead_of(&w), b = behind_of(&w);
    int got[3] = {a >= 4 * R && b >= 7 * R, b >= 20 * R - 1152, b >= 20 * R - 1152 && a >= 39 * R - 1152};
    for (int k = 0; k < 3; k++)
      if (F->t_ns[k] < 0 && got[k]) {
        F->t_ns[k] = t1 - tj;
        F->steps[k] = M.steps;
        F->seeks[k] = M.seeks;
        F->instr[k] = M.instr;
      }
    if (span < 2 && t1 - tj >= SPAN[span]) {
      F->urgent_ns[span] = M.urgent_ns;
      F->main_pct[span] = 100.0 * M.main_ns / (t1 - tj);
      F->fps[span] = M.flips * 1e9 / (t1 - tj);
      F->flip_max_ns[span] = M.flip_max_ns;
      span++;
    }
  }
  mdj_deck_free(d);
  free(d);
  close_win(&s, &w);
  return 0;
}

/* [9] (test player 6f): a load on the model, the deck playing from the CUE point at 1 s, the CUE point and eight hot
 * cues across the track (nb: the first nb keep their 4 s before the point): the time until every pre-roll is whole
 * (each slot's part from the point on published, and each before part complete), the decoder's instructions from the
 * load until then, the screen's frames meanwhile; then a hot cue moved (moved_to, 0: none) and the time and
 * instructions until its pre-roll is whole again, the other slots' untouched */
typedef struct {
  int64_t t_ns, instr, t2_ns, instr2;
  double fps;
  int64_t flip_max_ns;
  int kept, built, bef_ok;
} bt_t;

static int pre_whole(const mdj_pcm_t *w, int n, int nb) {
  int k = 0;
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
    int pr = w->cue_prio[i];
    if (pr < 0)
      continue;
    uint32_t s = w->cue_pt[i];
    if (!(w->cue[i].valid & 1) || w->cue[i].start != s)
      return 0;
    if (pr < nb && w->before) {
      uint32_t lo = s > w->before ? s - w->before : 0;
      if (w->bef[i].at != s || w->bef[i].start + w->bef[i].len != s || (lo < s && w->bef[i].start != lo))
        return 0;
    }
    k++;
  }
  return k == n;
}

static int build_run(int slow, int nb, uint32_t moved_to, bt_t *B) {
  static const uint32_t PT[9] = {1 * R, 10 * R, 22 * R, 35 * R, 48 * R, 61 * R, 74 * R, 87 * R, 100 * R};
  memset(B, 0, sizeof *B);
  B->t_ns = B->t2_ns = -1;
  mdj_src_t s;
  mdj_pcm_t w;
  if (open_win(&s, &w))
    return -1;
  uint32_t pts[9];
  memcpy(pts, PT, sizeof pts);
  mdj_pcm_set_cues(&w, pts, 9, nb);
  w.want = PT[0];
  w.seek_req = 1;
  mdj_grid_t g = {0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, w.total, R, g);
  d->clk.win = (struct mdj_pcm *)&w;
  d->quantize = 0;
  mdj_deck_seek(d, PT[0]);
  d->clk.playing = 1;
  fjm_t M;
  memset(&M, 0, sizeof M);
  M.ifwd = slow ? 546000 : 513000;
  M.iseek = slow ? 1600000 : 1560000;
  M.cpi10 = slow ? 20 : 15;
  M.audio = FJ_AUDIO;
  M.urg = urg6d;
  M.last_start = M.last_flip = INT64_MIN / 4;
  M.counting = 1;
  static int16_t out[256 * 2];
  uint64_t fr = 0;
  int64_t t_moved = -1;
  uint32_t keep_st[MDJ_PCM_SHADOW_SLOT];
  int keep_i = -1;
  int64_t instr0 = 0;
  for (int per = 0; per < (int)(90 * R / 256); per++) {
    mdj_deck_render(d, out, 256);
    int64_t t0 = (int64_t)fr * 1000000000 / R;
    fr += 256;
    int64_t t1 = (int64_t)fr * 1000000000 / R;
    fjm_period(&M, &w, fill6d, t0, t1 - t0);
    if (B->t_ns < 0 && !M.pending && pre_whole(&w, 9, nb)) {
      B->t_ns = t1;
      B->instr = M.instr;
      B->fps = M.flips * 1e9 / t1;
      B->flip_max_ns = M.flip_max_ns;
      if (!moved_to)
        break;
      for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
        keep_st[i] = w.cue[i].valid;
        if (w.cue_pt[i] == PT[5] - 8)
          keep_i = i;
      }
      pts[5] = moved_to;
      mdj_pcm_set_cues(&w, pts, 9, nb);
      t_moved = t1;
      instr0 = M.instr;
    }
    if (t_moved >= 0 && !M.pending && pre_whole(&w, 9, nb)) {
      B->t2_ns = t1 - t_moved;
      B->instr2 = M.instr - instr0;
      /* (the others' state words untouched: not rebuilt) */
      int kept = 0;
      for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++)
        if (i != keep_i && w.cue_prio[i] >= 0 && w.cue[i].valid == keep_st[i])
          kept++;
      B->kept = kept;
      break;
    }
  }
  B->built = 0;
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++)
    if (w.cue_prio[i] >= 0 && (w.cue[i].valid & 1))
      B->built++;
  B->bef_ok = 1;
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++)
    if (w.cue_prio[i] >= 0 && w.cue_prio[i] < nb && w.bef[i].len) {
      uint32_t lo = w.bef[i].start;
      for (uint32_t f = 0; f < w.bef[i].len; f += 997) {
        int16_t v = pat(lo + f);
        if (w.bef[i].buf[f * 2] != v || w.bef[i].buf[f * 2 + 1] != v)
          B->bef_ok = 0;
      }
    }
  mdj_deck_free(d);
  free(d);
  close_win(&s, &w);
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: fillorder_test DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  snprintf(g_path, sizeof g_path, "%s/fo_44100.wav", argv[1]);
  if (wav_write(g_path, R, 120 * R, pat)) {
    printf("cannot write %s\n", g_path);
    return 2;
  }

  printf("[1] the order after a far jump (60 s; the window had 10 s behind and 39 s ahead at 10 s)\n");
  for (int play = 0; play < 2; play++) {
    int ms6[6], ms6c[6];
    double amax = 0;
    int src = 1;
    uint64_t st6 = 0, sk6 = 0;
    for (int v = 0; v < 2; v++) {
      fill_fn fill = v ? c6_fill_step : fill6d;
      int *ms = v ? ms6c : ms6;
      for (int k = 0; k < 6; k++)
        ms[k] = -1;
      mdj_src_t s;
      mdj_pcm_t w;
      if (open_win(&s, &w)) {
        CHECK(0, "the source opens");
        return verdict();
      }
      w.want = 10 * R;
      w.seek_req = 1;
      for (int i = 0; i < 400000 && fill(&w); i++) {
      }
      uint32_t J = 60 * R;
      w.want = J;
      w.seek_req = 1;
      double pos = J;
      uint64_t s0 = n_seek;
      static const double TH[6] = {2, 2, 4, 7, 20, 39};
      static const int SIDE[6] = {0, 1, 0, 1, 1, 0};
      for (int i = 0; i < 20000; i++) {
        int r = fill(&w);
        if (!r)
          break;
        if (play) {
          pos += r / 8.0;
          w.want = (uint32_t)pos;
        }
        double a = sec(ahead_of(&w)), b = sec(behind_of(&w));
        for (int k = 0; k < 6; k++)
          if (ms[k] < 0 && (SIDE[k] ? b : a) >= TH[k] - (k >= 4 ? 1152.0 / R : 0))
            ms[k] = i + 1;
        if (!v && ms[4] < 0 && a > amax)
          amax = a;
      }
      if (!v) {
        src = win_is_src(&w);
        st6 = (uint64_t)ms[4];
        sk6 = n_seek - s0;
      }
      close_win(&s, &w);
    }
    int order =
        ms6[0] > 0 && ms6[0] < ms6[1] && ms6[1] < ms6[2] && ms6[2] < ms6[3] && ms6[3] < ms6[4] && ms6[4] < ms6[5];
    CHECK(
        order && amax <= 4.5 + 1152.0 / R + 0.001 && src,
        "%s: 2 s ahead after %d steps, 2 s behind after %d, 4 s ahead after %d, 7 s behind after %d, 20 s behind after %d (%llu seeks), "
        "the ahead side at most %.2f s until then (4.5 s and a frame), 39 s ahead after %d; every frame the source's (6c's step: 7 s behind after %d steps, 20 s after %d, its 39 s ahead after %d)",
        play ? "playing at an eighth of the decoder's speed" : "the playhead parked at the jump", ms6[0], ms6[1],
        ms6[2], ms6[3], ms6[4], (unsigned long long)sk6, amax, ms6[5], ms6c[3], ms6c[4], ms6c[5]);
    (void)st6;
  }

  printf("[2] the top-up: 10 s behind (more of the track behind it), one step from windows laid out by hand\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(&s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P = 60 * R;
    stp_t a, b, c, e;
    hand_win(&w, P - 10 * R, 10 * R + 39 * R / 10, P, 0);
    a = step_at(&w, fill6d, P);
    hand_win(&w, P - 10 * R, 10 * R + 41 * R / 10, P, 0);
    b = step_at(&w, fill6d, P);
    hand_win(&w, P - 10 * R, 10 * R + 41 * R / 10, P, 1);
    c = step_at(&w, fill6d, P);
    hand_win(&w, P - 10 * R, 10 * R + 45 * R / 10, P, 1);
    e = step_at(&w, fill6d, P);
    CHECK(
        a.dir == 1 && a.seeks == 1 && b.dir == 0 && c.dir == 1 && c.seeks == 0 && e.dir == 0 && a.src_ok && b.src_ok &&
            c.src_ok && e.src_ok,
        "ahead 3.9 s, the decoder after a back-fill: forward (%d, %llu seek); 4.1 s: behind (%d); 4.1 s, the decoder at the top (a forward run): forward (%d, %llu seeks); 4.5 s at the top: behind (%d); the frames the source's",
        a.dir, (unsigned long long)a.seeks, b.dir, c.dir, (unsigned long long)c.seeks, e.dir);
    /* playing through the behind fill: the playhead plays an eighth of what is decoded */
    hand_win(&w, P - 2 * R, 2 * R + 45 * R / 10, P, 1);
    double pos = P, amin = 1e9;
    int runs = 0, runseeks = 0, bad = 0, in_run = 0, lastdir = -2;
    uint64_t rs0 = 0;
    for (int i = 0; i < 4000 && w.base > w.want - 20 * R; i++) {
      uint64_t s0 = n_seek;
      uint32_t t0 = w.base + w.len, b0 = w.base;
      int r = fill6d(&w);
      if (!r)
        break;
      pos += r / 8.0;
      w.want = (uint32_t)pos;
      int dir = w.base < b0 ? 0 : w.base + w.len > t0 ? 1 : -1;
      if (dir == 1 && lastdir != 1) {
        runs++;
        in_run = 1;
        rs0 = n_seek - s0;
      } else if (dir == 1)
        rs0 += n_seek - s0;
      if (dir != 1 && in_run) {
        in_run = 0;
        if (rs0 != 1)
          bad++;
        runseeks += (int)rs0;
      }
      lastdir = dir;
      double a = sec(ahead_of(&w));
      if (a < amin)
        amin = a;
    }
    double steplay = CHUNK / 8.0 / R;
    CHECK(
        behind_of(&w) >= 20 * R - 1152 && amin >= 4.0 - steplay - 1152.0 / R && runs >= 3 && !bad && win_is_src(&w),
        "playing at an eighth of the decoder's speed from 2 s behind and 4.5 s ahead to 20 s behind: the ahead side never under %.2f s (4 s less a back-fill step's play, %.2f s), %d top-ups, each one run with one seek (%d seeks in all)",
        amin, steplay, runs, runseeks);
    close_win(&s, &w);
  }

  printf("[3] behind first while the playhead moves backwards\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(&s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P = 60 * R;
    stp_t a, b, c, c6, e;
    /* the direction: moves as the decoder sees them in want */
    hand_win(&w, P - 20 * R, 59 * R, P, 1);
    int d[7];
    uint32_t at = P;
    /* each from where the decoder last took a direction */
    static const int32_t MV[7] = {-255, -256, 255, -(int32_t)(2 * R), 256, -256, -(int32_t)(2 * R) - 1};
    for (int k = 0; k < 7; k++) {
      uint32_t to = (uint32_t)((int32_t)at + MV[k]);
      step_at(&w, fill6d, to);
      d[k] = w.rev;
      if (k != 0 && k != 2)
        at = to;
    }
    CHECK(
        !d[0] && d[1] && d[2] && d[3] && !d[4] && d[5] && !d[6],
        "the direction from the playhead's moves: back 255 frames, as it was (forwards: %d); back 256, backwards (%d); on 255, as it was (%d); back 2 s, backwards (%d); on 256, forwards (%d); back 256, backwards (%d); back 2 s and a frame, a jump: forwards (%d)",
        d[0], d[1], d[2], d[3], d[4], d[5], d[6]);
    /* moved back 300 frames */
    hand_win(&w, P - 5 * R, 8 * R, P, 0);
    w.dir_at = P + 300;
    a = step_at(&w, fill6d, P);
    /* moved on 300 frames */
    hand_win(&w, P - 5 * R, 8 * R, P, 0);
    w.dir_at = P - 300;
    b = step_at(&w, fill6d, P);
    hand_win(&w, P - 5 * R, 8 * R, P, 0);
    w.dir_at = P + 300;
    c6 = step_at(&w, c6_fill_step, P);
    CHECK(
        a.dir == 0 && a.base == P - 5 * R - CHUNK && b.dir == 1 && c6.dir == 1 && a.src_ok && b.src_ok,
        "3 s ahead, 5 s behind: the playhead moving back, behind first (%d: the window from %.2f s behind); moving forward, ahead first (%d); 6c's step moving back: ahead (%d)",
        a.dir, sec(P - a.base), b.dir, c6.dir);
    /* behind first on to the whole margin, once under 6.7 s: the playhead moving back 256 frames a step */
    hand_win(&w, P - 6 * R, 9 * R, P, 0);
    w.dir_at = P + 256;
    uint32_t want = P;
    int nb = 0, nf = 0, passed67 = 0;
    double amax = 0;
    for (int i = 0; i < 400; i++) {
      stp_t r = step_at(&w, fill6d, want);
      want -= 256;
      w.want = want;
      if (r.dir == 0)
        nb++;
      else if (r.dir == 1) {
        nf++;
        break;
      }
      if (behind_of(&w) >= 20 * R / 3 + 1)
        passed67 = 1;
      double ah = sec(ahead_of(&w));
      if (ah > amax)
        amax = ah;
    }
    CHECK(
        passed67 && nb >= 60 && nf == 1 && behind_of(&w) >= 20 * R - CHUNK - 512 && amax < 4.0 && w.rev &&
            win_is_src(&w),
        "moving back from 6 s behind, 3 s ahead: %d back-fills in a row to %.2f s behind, on past 6.7 s while the ahead side stayed under 4 s (at most %.2f s); then, the behind side whole to within a chunk, ahead (%d)",
        nb, sec(behind_of(&w)), amax, nf);
    /* on back with the behind side whole: whole chunks */
    int nback = 0, small = 0;
    uint64_t sk0 = n_seek;
    for (int i = 0; i < 72; i++) {
      uint32_t b0 = w.base;
      stp_t r = step_at(&w, fill6d, want);
      want -= 256;
      w.want = want;
      if (r.dir == 0) {
        nback++;
        if (b0 - w.base != CHUNK)
          small++;
      }
    }
    CHECK(
        nback == 2 && !small && w.rev && win_is_src(&w),
        "on back 256 frames a step for 72 steps (18,432 frames): %d back-fills, each a whole chunk of %u frames (%d smaller; %llu seeks in all): not a seek for each step's few frames",
        nback, (unsigned)CHUNK, small, (unsigned long long)(n_seek - sk0));
    hand_win(&w, P - 10 * R, 13 * R, P, 0);
    w.dir_at = P + 300;
    c = step_at(&w, fill6d, P);
    CHECK(c.dir == 1, "moving back from 10 s behind (not under 6.7 s), 3 s ahead: ahead first (%d), the normal order",
          c.dir);
    /* a full window moving back */
    hand_win(&w, P - 5 * R, w.cap - 1000, P, 0);
    w.dir_at = P + 300;
    uint32_t top0 = w.base + w.len;
    e = step_at(&w, fill6d, P);
    hand_win(&w, P - 5 * R, w.cap - 1000, P, 0);
    w.dir_at = P + 300;
    stp_t e6 = step_at(&w, c6_fill_step, P);
    CHECK(
        e.dir == 0 && e.base == P - 5 * R - CHUNK && e.base + e.len >= top0 - CHUNK && e.base + e.len < top0 &&
            e.len == w.cap && ahead_of(&w) > 4 * R && e.src_ok && e6.n == 0,
        "a full window, 5 s behind, the playhead moving back: its newest frames given up (the top %.3f s lower) and a chunk back-filled (the window from %.2f s behind, %.2f s ahead), the frames the source's; 6c's step: nothing (%d)",
        sec(top0 - (e.base + e.len)), sec(P - e.base), sec(ahead_of(&w)), e6.n);
    /* a jump inside the window throws nothing away */
    hand_win(&w, P - 20 * R, 59 * R, P, 1);
    uint32_t b0 = w.base;
    w.seek_req = 1;
    stp_t j = step_at(&w, fill6d, P - 15 * R);
    CHECK(
        j.base <= b0 && j.base + j.len >= b0 + 59 * R && j.src_ok,
        "a hot cue 15 s back, inside the window: no re-centre, nothing thrown away (the window [%.2f, %.2f) s of the track, was [%.2f, %.2f))",
        sec(j.base), sec(j.base + j.len), sec(b0), sec(b0 + 59 * R));
    close_win(&s, &w);
    uint32_t sil6 = 0, sil6c = 0, mb6 = 0, mb6c = 0;
    int ok = !rev_run(fill6d, &sil6, &mb6) && !rev_run(c6_fill_step, &sil6c, &mb6c);
    CHECK(
        ok && sil6 == 0 && sil6c > 0,
        "REV at 1x for 30 s from a full window (20 s behind, 39 s ahead), the decoder at four times the real time: no silent period, at least %.2f s behind (6c's step: %u silent periods, at its window's bottom once its 20 s behind ran out)",
        sec(mb6), sil6c);
  }

  printf(
      "[4] a far hot cue, then a big backspin 1, 2 and 3 s after it, on the model of the unit's one CPU (MP3 44.1 kHz; the engine's path before test player 6f2, without the silent stop: 6c's and 6d's fill orders compared on their stutter)\n");

  static const struct {
    int hold, slow;
    const char *what;
  } SP[2] = {{300, 1, "held 0.3 s at 8x (about 11 s of track back), the slow corner"},
             {800, 0, "held 0.8 s at 8x (about 15 s back), the nominal corner"}};

  g_stop = 0;
  for (int k = 0; k < 2; k++)
    for (int mt = 0; mt < 2; mt++) {
      bs_res_t a[3], b[3];
      int ok = 1;
      for (int i = 0; i < 3; i++)
        if (bs_run(fill6d, urg6d, 1000 * (i + 1), SP[k].hold, SP[k].slow, mt, 0, &a[i]) ||
            bs_run(c6_fill_step, urg6c, 1000 * (i + 1), SP[k].hold, SP[k].slow, mt, 0, &b[i]))
          ok = 0;
      if (!ok) {
        CHECK(0, "the runs");
        continue;
      }
      CHECK(
          a[1].silent_all == 0 && a[2].silent_all == 0 && b[1].silent_bs > 0 && b[2].silent_bs > 0 &&
              a[0].silent_bs <= b[0].silent_bs && b[0].silent_bs > 0 && a[1].back_s >= 9.0 && a[2].back_s >= 9.0,
          "a backspin %s, MASTER TEMPO %s: 2 s and 3 s after the hot cue 6d no silent period (at least %.2f and %.2f s decoded behind the playhead; back %.2f and %.2f s), 6c %d and %d silent periods; "
          "1 s after it the backspin outruns the decoder either way: 6d %d silent periods, 6c %d",
          SP[k].what, mt ? "on" : "off", a[1].min_behind_s, a[2].min_behind_s, a[1].back_s, a[2].back_s, b[1].silent_bs,
          b[2].silent_bs, a[0].silent_bs, b[0].silent_bs);
    }
  g_stop = 1;

  printf(
      "[5] the refill after a far jump on the model (MP3 44.1 kHz, MASTER TEMPO off, the deck playing from the hot cue)\n");
  for (int slow = 0; slow < 2; slow++) {
    rf_t n, o;
    if (refill_run(fill6d, urg6d, slow, 0, &n) || refill_run(c6_fill_step, urg6c, slow, 0, &o)) {
      CHECK(0, "the runs");
      continue;
    }
    for (int v = 0; v < 2; v++) {
      rf_t *F = v ? &o : &n;
      printf(
          "  info %s, %s: 4 s ahead and 7 s behind after %.2f s (%llu steps, %llu seeks, %.0f M instructions); 20 s behind after %.2f s (%llu steps, %llu seeks, %.0f M); the whole window after %.2f s (%.0f M); "
          "in the first 2 s and 6 s: the decoder urgent %.2f and %.2f s, the main loop %.1f and %.1f %% of the CPU, %.1f and %.1f frames a second, the longest %.1f and %.1f ms from its start to its flip\n",
          v ? "6c" : "6d", slow ? "slow corner" : "nominal", F->t_ns[0] / 1e9, (unsigned long long)F->steps[0],
          (unsigned long long)F->seeks[0], F->instr[0] / 1e6, F->t_ns[1] / 1e9, (unsigned long long)F->steps[1],
          (unsigned long long)F->seeks[1], F->instr[1] / 1e6, F->t_ns[2] / 1e9, F->instr[2] / 1e6,
          F->urgent_ns[0] / 1e9, F->urgent_ns[1] / 1e9, F->main_pct[0], F->main_pct[1], F->fps[0], F->fps[1],
          F->flip_max_ns[0] / 1e6, F->flip_max_ns[1] / 1e6);
    }
    CHECK(
        n.t_ns[0] > 0 && n.t_ns[1] > 0 && n.t_ns[0] < o.t_ns[0] && n.t_ns[1] < o.t_ns[1] && n.fps[0] >= 20 &&
            n.fps[1] >= 20 && n.flip_max_ns[0] <= 40000000 && n.flip_max_ns[1] <= 40000000,
        "%s: 6d has 4 s ahead and 7 s behind after %.2f s (6c %.2f), 20 s behind after %.2f s (6c %.2f); the screen %.1f and %.1f frames a second in the first 2 s and 6 s (6c %.1f and %.1f), none longer than %.1f ms to its flip (at least 20 a second, none over 40 ms)",
        slow ? "slow corner" : "nominal", n.t_ns[0] / 1e9, o.t_ns[0] / 1e9, n.t_ns[1] / 1e9, o.t_ns[1] / 1e9, n.fps[0],
        n.fps[1], o.fps[0], o.fps[1],
        (n.flip_max_ns[0] > n.flip_max_ns[1] ? n.flip_max_ns[0] : n.flip_max_ns[1]) / 1e6);
  }

  printf("[6] the thresholds as mdj_pcm_init sets them (60 s window, 20 s behind)\n");
  {
    static const uint32_t RT[4] = {44100, 48000, 96000, 192000};
    int ok = 1;
    char got[400];
    int gl = 0;
    got[0] = 0;
    for (int k = 0; k < 4; k++) {
      mdj_src_t s;
      memset(&s, 0, sizeof s);
      s.rate = RT[k];
      s.total = (int64_t)RT[k] * 300;
      mdj_pcm_t w;
      if (mdj_pcm_init(&w, &s, 60, 20)) {
        ok = 0;
        continue;
      }
      uint32_t r = RT[k], kb = w.keep_behind, ah = w.ahead, e_lo = 4 * r, e_hi = 4 * r + r / 2, e_bl = 7 * r,
               e_rf = r * 20 / 3;
      if (e_lo > ah)
        e_lo = ah;
      if (e_hi > ah)
        e_hi = ah;
      if (e_bl > kb)
        e_bl = kb;
      if (e_rf > kb)
        e_rf = kb;
      if (w.ahead_lo != e_lo || w.ahead_hi != e_hi || w.behind_lo != e_bl || w.rev_from != e_rf || e_lo != 4 * r ||
          e_hi != 4 * r + r / 2 || (r <= 96000 && (e_bl != 7 * r || e_rf != r * 20 / 3)) ||
          (r == 192000 && (e_bl != 5 * r || e_rf != 5 * r)))
        ok = 0;
      gl += snprintf(got + gl, sizeof got - (size_t)gl, "%s%u Hz %.3f/%.3f/%.3f/%.3f s", k ? "; " : "", r,
                     (double)w.ahead_lo / r, (double)w.ahead_hi / r, (double)w.behind_lo / r, (double)w.rev_from / r);
      mdj_pcm_free(&w);
    }
    CHECK(
        ok,
        "ahead_lo, ahead_hi, behind_lo and rev_from: 4, 4.5, 7 and 6.7 s, at 192 kHz behind_lo and rev_from the 20 s margin's 5 s (%s)",
        got);
  }

  static const urg_fn UF[4] = {urg6d, urgB, urg6c, urgU};
  static const char RN[4] = {'A', 'B', 'N', 'U'};
  printf(
      "[7] the far hot cue and the big backspins of [4] under the urgency rules (U since test player 6f2), without and with the store kept at the hot cue (4 s before it, test player 6f; and 1 s from it since DECISIONS Q218, 2 s as 6f2 was first built); the silent stop the player's (test player 6f; DECISIONS Q199, Q203, Q215, Q217)\n");
  {
    int sil[4][2][2][2][3];
    double mb[4][2][2][2][3];
    int ok = 1, u_under = 0, u_seek = 0, u_urg = 0, u_stops = 0;
    uint32_t u_burst = 0xffffffffu;
    for (int r = 0; r < 4; r++)
      for (int pre = 0; pre < 2; pre++)
        for (int k = 0; k < 2; k++)
          for (int mt = 0; mt < 2; mt++)
            for (int i = 0; i < 3; i++) {
              bs_res_t x;
              if (bs_run(fill6d, UF[r], 1000 * (i + 1), SP[k].hold, SP[k].slow, mt, pre, &x)) {
                ok = 0;
                continue;
              }
              sil[r][pre][k][mt][i] = x.silent_bs;
              mb[r][pre][k][mt][i] = x.min_behind_s;
              if (r == 3) {
                u_under += x.under_bs;
                u_seek += x.seek_held;
                u_urg += x.urg_held;
                u_stops += x.stops_bs;
                if (x.burst_min < u_burst)
                  u_burst = x.burst_min;
              }
            }
    if (!ok) {
      CHECK(0, "the runs");
    } else {
      for (int r = 0; r < 4; r++)
        for (int pre = 0; pre < 2; pre++)
          printf(
              "  info rule %c %s: silent periods 1, 2, 3 s after the hot cue: slow corner %d %d %d (MASTER TEMPO on %d %d %d), nominal %d %d %d (%d %d %d); the least decoded behind during the backspin 1 s after: %.2f s (slow), %.2f s (nominal)\n",
              RN[r], pre ? "with the store at the hot cue" : "without", sil[r][pre][0][0][0], sil[r][pre][0][0][1],
              sil[r][pre][0][0][2], sil[r][pre][0][1][0], sil[r][pre][0][1][1], sil[r][pre][0][1][2],
              sil[r][pre][1][0][0], sil[r][pre][1][0][1], sil[r][pre][1][0][2], sil[r][pre][1][1][0],
              sil[r][pre][1][1][1], sil[r][pre][1][1][2], mb[r][pre][0][0][0], mb[r][pre][1][0][0]);
      int clean = 1, with1 = 0;
      for (int r = 0; r < 3; r++)
        for (int k = 0; k < 2; k++)
          for (int mt = 0; mt < 2; mt++)
            for (int i = 0; i < 3; i++) {
              if (sil[r][1][k][mt][i])
                clean = 0;
            }
      for (int r = 0; r < 3; r++)
        for (int k = 0; k < 2; k++)
          for (int mt = 0; mt < 2; mt++)
            with1 += sil[r][0][k][mt][0];
      CHECK(
          clean && with1 > 0,
          "with 4 s kept before the hot cue the backspin 1, 2 and 3 s after it has no silent period under rules A, B and N, both corners, MASTER TEMPO off and on (without them 1 s after: %d silent periods in all)",
          with1);
      CHECK(
          u_stops > 0 && !u_under && u_burst >= MDJ_EDGE_MARGIN(R) && !u_seek && !u_urg,
          "rule U (test player 6f2; DECISIONS Q217, nothing behind urgent): where its backspins run out of the window (%d held periods in all), every silence is the silent stop's (DECISIONS Q215): no window underrun (%d), no stretch backwards between two silences shorter than 0.8 s of the track (the shortest %.2f s), no re-centre asked (%d) and the decoder at its background level (%d) while it held",
          u_stops, u_under, u_burst == 0xffffffffu ? -1.0 : sec(u_burst), u_seek, u_urg);
      int bsame = 1;
      for (int k = 0; k < 2; k++)
        for (int mt = 0; mt < 2; mt++)
          for (int i = 1; i < 3; i++)
            if (sil[1][0][k][mt][i] > sil[0][0][k][mt][i])
              bsame = 0;
      CHECK(
          bsame,
          "without them, 2 and 3 s after the hot cue: rule B no more silent periods than rule A (A, B: slow %d %d, %d %d; nominal %d %d, %d %d)",
          sil[0][0][0][0][1], sil[1][0][0][0][1], sil[0][0][0][0][2], sil[1][0][0][0][2], sil[0][0][1][0][1],
          sil[1][0][1][0][1], sil[0][0][1][0][2], sil[1][0][1][0][2]);
    }
  }
  printf(
      "[8] the refill after a far jump of [5] under the rules (U since test player 6f2), without and with the store kept at the hot cue (test player 6f; 1 s from it since DECISIONS Q218, 2 s as 6f2 was first built)\n");
  for (int slow = 0; slow < 2; slow++) {
    rf_t F[4][2];
    int ok = 1;
    for (int r = 0; r < 4; r++)
      for (int pre = 0; pre < 2; pre++)
        if (refill_run(fill6d, UF[r], slow, pre, &F[r][pre]))
          ok = 0;
    if (!ok) {
      CHECK(0, "the runs");
      continue;
    }
    for (int r = 0; r < 4; r++)
      for (int pre = 0; pre < 2; pre++) {
        rf_t *x = &F[r][pre];
        printf(
            "  info %s, rule %c %s: 4 s ahead and 7 s behind after %.2f s, 20 s behind after %.2f s, the whole window after %.2f s (%.0f M instructions); in the first 2 s and 6 s the decoder urgent %.2f and %.2f s, the main loop %.1f and %.1f %% of the CPU, %.1f and %.1f frames a second, the longest %.1f and %.1f ms\n",
            slow ? "slow corner" : "nominal", RN[r], pre ? "with the store" : "without", x->t_ns[0] / 1e9,
            x->t_ns[1] / 1e9, x->t_ns[2] / 1e9, x->instr[2] / 1e6, x->urgent_ns[0] / 1e9, x->urgent_ns[1] / 1e9,
            x->main_pct[0], x->main_pct[1], x->fps[0], x->fps[1], x->flip_max_ns[0] / 1e6, x->flip_max_ns[1] / 1e6);
      }
    int order = 1, sooner = 1, fpre = 1, lim = 1;
    for (int pre = 0; pre < 2; pre++) {
      if (!(F[1][pre].fps[0] >= F[0][pre].fps[0] && F[2][pre].fps[0] >= F[1][pre].fps[0] &&
            F[1][pre].urgent_ns[1] <= F[0][pre].urgent_ns[1] && F[2][pre].urgent_ns[1] <= F[1][pre].urgent_ns[1]))
        order = 0;
    }
    for (int r = 0; r < 3; r++) {
      if (!(F[r][1].t_ns[0] > 0 && F[r][1].t_ns[0] < F[r][0].t_ns[0] && F[r][1].t_ns[1] < F[r][0].t_ns[1]))
        sooner = 0;
      if (F[r][1].fps[0] < F[r][0].fps[0])
        fpre = 0;
      for (int pre = 0; pre < 2; pre++)
        if (F[r][pre].fps[0] < 20 || F[r][pre].flip_max_ns[0] > 40000000 || F[r][pre].flip_max_ns[1] > 40000000)
          lim = 0;
    }
    CHECK(
        order && sooner && fpre && lim,
        "%s: the screen in the first 2 s at least as fast under B as under A, and under N as under B (A %.1f, B %.1f, N %.1f frames a second without; %.1f, %.1f, %.1f with), the decoder urgent no longer; with 4 s kept before the hot cue 4 s ahead and 7 s behind sooner under every rule (A %.2f against %.2f s, B %.2f against %.2f, N %.2f against %.2f) and the screen no slower; at least 20 frames a second, none over 40 ms",
        slow ? "slow corner" : "nominal", F[0][0].fps[0], F[1][0].fps[0], F[2][0].fps[0], F[0][1].fps[0],
        F[1][1].fps[0], F[2][1].fps[0], F[0][1].t_ns[0] / 1e9, F[0][0].t_ns[0] / 1e9, F[1][1].t_ns[0] / 1e9,
        F[1][0].t_ns[0] / 1e9, F[2][1].t_ns[0] / 1e9, F[2][0].t_ns[0] / 1e9);
    int uo = 1;
    for (int pre = 0; pre < 2; pre++)
      if (!(F[3][pre].fps[0] >= F[1][pre].fps[0] && F[3][pre].urgent_ns[0] <= F[1][pre].urgent_ns[0] &&
            F[3][pre].urgent_ns[1] <= F[1][pre].urgent_ns[1] && F[3][pre].fps[0] >= 20 &&
            F[3][pre].flip_max_ns[0] <= 40000000))
        uo = 0;
    CHECK(
        uo,
        "%s, rule U (test player 6f2; DECISIONS Q217): the screen in the first 2 s at least as fast as under B (U %.1f, B %.1f frames a second without the store; %.1f, %.1f with), the decoder urgent no longer in the first 2 s and 6 s (U %.2f and %.2f s, B %.2f and %.2f with the store)",
        slow ? "slow corner" : "nominal", F[3][0].fps[0], F[1][0].fps[0], F[3][1].fps[0], F[1][1].fps[0],
        F[3][1].urgent_ns[0] / 1e9, F[3][1].urgent_ns[1] / 1e9, F[1][1].urgent_ns[0] / 1e9, F[1][1].urgent_ns[1] / 1e9);
  }
  printf(
      "[9] the pre-rolls built in the background after a load (the CUE point at 1 s and eight hot cues to 100 s, the deck playing; test player 6f)\n");
  for (int slow = 0; slow < 2; slow++) {
    bt_t a, b;
    if (build_run(slow, 9, 0, &a) || build_run(slow, 0, 0, &b)) {
      CHECK(0, "the runs");
      continue;
    }
    bt_t c;
    if (build_run(slow, 9, 63 * R, &c)) {
      CHECK(0, "the runs");
      continue;
    }
    printf(
        "  info %s: every pre-roll whole %.2f s after the load (%.0f M instructions from the load; the parts from the points on alone: %.2f s, %.0f M), %.1f frames a second meanwhile, the longest %.1f ms; a hot cue moved 2 s: whole again %.2f s later, %.0f M instructions\n",
        slow ? "slow corner" : "nominal", a.t_ns / 1e9, a.instr / 1e6, b.t_ns / 1e9, b.instr / 1e6, a.fps,
        a.flip_max_ns / 1e6, c.t2_ns / 1e9, c.instr2 / 1e6);
    CHECK(
        a.t_ns > 0 && a.built == 9 && a.bef_ok && b.t_ns > 0 && a.fps >= 28 && a.flip_max_ns <= 40000000 &&
            c.t2_ns > 0 && c.kept == 8 && c.instr2 * 3 < a.instr - b.instr,
        "%s: every pre-roll whole %.2f s after the load, the before parts the source's frames, the screen at %.1f frames a second meanwhile (none over 40 ms); a hot cue moved: its pre-roll alone rebuilt (%d of the other 8 slots untouched; %.0f M instructions with the window's top-ups meanwhile, under a third of the nine before parts' %.0f M)",
        slow ? "slow corner" : "nominal", a.t_ns / 1e9, a.fps, c.kept, c.instr2 / 1e6, (a.instr - b.instr) / 1e6);
  }

  printf(
      "[10] the silent stop (test player 6f2; DECISIONS Q215: playing backwards into the window's lowest frame, silent there until forwards or 0.8 s decoded below)\n");
  for (int interp = 0; interp < 2; interp++) {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(&s, &w)) {
      CHECK(0, "the source opens");
      break;
    }
    hand_win(&w, 30 * R, 20 * R, 40 * R, 1);
    mdj_clock_t c;
    mdj_clock_init(&c, NULL, w.total, R);
    c.win = (struct mdj_pcm *)&w;
    c.interp = interp;
    c.playing = 1;
    static int16_t o[2048 * 2];
    uint32_t lo = w.base + 1;
    g_lo = lo;
    g_from = lo + 600;
    c.pos = (int64_t)g_from << 32;
    c.rate_q32 = -((int64_t)1 << 32);
    int u0 = w.underruns;
    uint32_t n1 = mdj_clock_render(&c, o, 1024);
    int bad1 = fade_bad(o, 601, g_from, -1, g_out);
    int z1 = 0;
    for (int j = 601; j < 1024; j++)
      z1 += o[j * 2] || o[j * 2 + 1];
    int held = n1 == 1024 && c.edge && c.pos == (int64_t)lo << 32 && c.stops == 1 && w.underruns == u0 && !w.seek_req;
    uint32_t n2 = mdj_clock_render(&c, o, 1024);
    int z2 = 0;
    for (int j = 0; j < 1024; j++)
      z2 += o[j * 2] || o[j * 2 + 1];
    int still = n2 == 1024 && !z2 && c.edge && c.pos == (int64_t)lo << 32 && c.stops == 2 && w.underruns == u0 &&
                !w.seek_req && !mdj_pcm_has(&w, lo - 2, 4);
    /* 0.8 s less a frame playable below the held frame */
    grow_below(&w, MDJ_EDGE_MARGIN(R) - 1);
    mdj_clock_render(&c, o, 1024);
    int z3 = 0;
    for (int j = 0; j < 1024; j++)
      z3 += o[j * 2] || o[j * 2 + 1];
    int short1 = !z3 && c.edge && c.stops == 3;
    /* 0.8 s: on backwards, the sound back in */
    grow_below(&w, 1);
    uint32_t n4 = mdj_clock_render(&c, o, 1024);
    int bad4 = fade_bad(o, 1024, lo, -1, g_in);
    int back = n4 == 1024 && !c.edge && c.stops == 3 && c.pos == ((int64_t)lo - 1024) << 32 && w.underruns == u0;
    CHECK(
        held && !bad1 && !z1 && still && short1 && back && !bad4,
        "%s, backwards at 1x from 600 frames above the window's lowest frame: every frame the source's, the last 128 faded out to it (%d differ), then silent (%d not), held there: no underrun, no re-centre asked; "
        "held while less than 0.8 s is decoded below (%d not silent); with 0.8 s below, backwards again from the held frame, its sound faded back in over 128 frames (%d differ)",
        interp ? "16-tap sinc" : "4-tap", bad1, z1, z3, bad4);
    /* (to the new edge) */
    g_lo = lo = w.base + 1;
    c.pos = (int64_t)(lo + 300) << 32;
    mdj_clock_render(&c, o, 1024);
    int ed = c.edge && c.pos == (int64_t)lo << 32;
    c.rate_q32 = (int64_t)1 << 32;
    uint32_t n5 = mdj_clock_render(&c, o, 1024);
    int bad5 = fade_bad(o, 1024, lo, 1, g_in);
    int fwd = ed && n5 == 1024 && !c.edge && c.pos == ((int64_t)lo + 1024) << 32;
    c.rate_q32 = -((int64_t)1 << 32);
    c.pos = (int64_t)(w.base + 200) << 32;
    mdj_clock_render(&c, o, 1024);
    int ed2 = c.edge;
    mdj_clock_seek(&c, 40 * R);
    uint32_t st = c.stops;
    uint32_t n6 = mdj_clock_render(&c, o, 512);
    g_lo = w.base + 1;
    g_from = 40 * R;
    int bad6 = fade_bad(o, 512, 40 * R, -1, g_out);
    int jump = ed2 && n6 == 512 && !c.edge && c.stops == st;
    CHECK(
        fwd && !bad5 && jump && !bad6,
        "%s: held, then the platter forwards: on from the held frame, its sound faded back in over 128 frames (%d differ); held, then a jump: the hold over, the new place played as it is (%d differ)",
        interp ? "16-tap sinc" : "4-tap", bad5, bad6);
    /* (6f2's own check on the model: a call whose last frame is the edge's; without the clamp after the loop the
     * next call found the playhead under the window's floor, read below the window and counted an underrun with a
     * re-centre) */
    g_lo = lo = w.base + 1;
    c.edge = 0;
    c.edge_in = 0;
    c.rate_q32 = -((int64_t)1 << 32);
    c.pos = (int64_t)(lo + 99) << 32;
    uint32_t st7 = c.stops;
    int u7 = w.underruns, q7 = w.seek_req;
    uint32_t n7 = mdj_clock_render(&c, o, 100);
    int at7 = c.edge && c.pos == (int64_t)lo << 32 && c.stops == st7;
    uint32_t n8 = mdj_clock_render(&c, o, 256);
    int z8 = 0;
    for (int j = 0; j < 256; j++)
      z8 += o[j * 2] || o[j * 2 + 1];
    CHECK(
        !q7 && n7 == 100 && at7 && n8 == 256 && !z8 && c.stops == st7 + 1 && w.underruns == u7 && !w.seek_req,
        "%s: a call of 100 frames whose last is the window's lowest: held from the next call on (silent, %d held, no underrun: %d, no re-centre asked)",
        interp ? "16-tap sinc" : "4-tap", (int)(c.stops - st7), w.underruns - u7);
    close_win(&s, &w);
  }
  {
    mdj_src_t s;
    mdj_pcm_t w;
    int ok = 0;
    if (!open_win(&s, &w)) {
      hand_win(&w, 0, 20 * R, 10 * R, 1);
      mdj_clock_t c;
      mdj_clock_init(&c, NULL, w.total, R);
      c.win = (struct mdj_pcm *)&w;
      c.playing = 1;
      static int16_t o[1024 * 2];
      c.pos = (int64_t)300 << 32;
      c.rate_q32 = -((int64_t)1 << 32);
      mdj_clock_render(&c, o, 1024);
      int z = 0;
      for (int j = 300; j < 1024; j++)
        z += o[j * 2] || o[j * 2 + 1];
      ok = !z && c.pos == (int64_t)1 << 32 && !c.edge && !c.stops && o[299 * 2] == pat(1);
      close_win(&s, &w);
    }
    CHECK(
        ok,
        "the window from the track's start: backwards to its first frame, the hold at the track's start as before (no fade, no silent stop counted)");
  }
  {
    int ok = 1, n = 0;
    bs_res_t a, b;
    int u_new = 0, u_old = 0, st = 0;
    uint32_t bm_new = 0xffffffffu, bm_old = 0xffffffffu;
    for (int k = 0; k < 2; k++)
      for (int mt = 0; mt < 2; mt++) {
        g_stop = 1;
        if (bs_run(fill6d, urgU, 1000, SP[k].hold, SP[k].slow, mt, 0, &a)) {
          ok = 0;
          continue;
        }
        g_stop = 0;
        if (bs_run(fill6d, urgU, 1000, SP[k].hold, SP[k].slow, mt, 0, &b)) {
          ok = 0;
          continue;
        }
        g_stop = 1;
        n++;
        u_new += a.under_bs;
        u_old += b.under_bs;
        st += a.stops_bs;
        if (a.burst_min < bm_new)
          bm_new = a.burst_min;
        if (b.burst_min < bm_old)
          bm_old = b.burst_min;
        if (a.seek_held || a.urg_held)
          ok = 0;
      }
    CHECK(
        ok && n == 4 && st > 0 && !u_new && bm_new >= MDJ_EDGE_MARGIN(R) && u_old > 0 && bm_old < MDJ_EDGE_MARGIN(R),
        "through the deck on [4]'s model, rule U, the big backspins 1 s after a far hot cue without a store (both corners, MASTER TEMPO off and on): %d periods held silent, no window underrun (before 6f2: %d), the shortest stretch backwards between two silences %.2f s of the track (before: %.2f s, a back-fill chunk's bursts); no re-centre asked, the decoder at its background level while it held",
        st, u_old, bm_new == 0xffffffffu ? -1.0 : sec(bm_new), bm_old == 0xffffffffu ? -1.0 : sec(bm_old));
  }

  remove(g_path);
  return verdict();
}
