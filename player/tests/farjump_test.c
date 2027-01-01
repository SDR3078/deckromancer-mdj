/* farjump_test — far hot cue jumps (test player 6a, Build B; FINDINGS Addendum 78 §6, §7; DECISIONS Q144: the far-jump
 * study's two safe parts, `bo` and `ct`, work/f6study/STUDY_REPORT.md §8 and RECHECK_REPORT.md, outside the tree). No
 * hardware, no real track: WAV sources the test writes (16-bit mono, frame f's sample pat(f), so every frame read back
 * can be checked), the real window (src/dj/mdj_pcm.h), the real deck with its keylock (src/dj/mdj_deck.h) and the
 * decoder's priority as the player judges it (src/dj/mdj_decprio.h, unchanged by this build).
 *   [1] the cue pre-rolls sized in time (`ct`, mdj_pcm_t.preroll): 0.544 s of the source and never fewer frames than
 *       before — 24,000 at 44.1 kHz and below as before, 26,122 at 48, 52,244 at 96, 104,489 at 192 kHz, where the
 *       fixed 24,000 frames were 0.25 and 0.125 s; the pre-roll the decoder builds at a cue point and the slip shadow's
 *       hold that many frames, each the source's; the RAM a slot takes
 *   [2] the guard (`bo`), one decoder step from windows laid out by hand, against today's step from the same window
 *       (test player 5.1's mdj_pcm_fill_step, copied below as ref_fill_step): a playhead at the window's top (its taps
 *       reaching above it) or above it, up to a pre-roll above, that a valid pre-roll plays with an MP3 frame's 1152
 *       frames after it, fills on from the top — the window kept, no seek, the new frames the source's — where today's
 *       step re-centres; everything else exactly as today's step: a playhead more than a pre-roll above the top, one no
 *       pre-roll plays (an invalid one, one with fewer than 1152 frames after it, none), one whose window reaches the
 *       track's end, one under the window, one inside it
 *   [3] far jumps on a model of the unit's one CPU (the far-jump re-check's model,
 *       work/f6study/recheck/tools/rc_patch.py, in integers so that every build prints the same): two hot cues far
 *       apart, ten jumps between them 1.5 s apart, at +6 %, MASTER TEMPO (keylock) on and off; 256-frame periods, the
 *       audio thread's of each first (897 us with MASTER TEMPO, 556 without), 7 % for interrupts and other processes,
 *       the rest shared in 250 us slices by the kernel's weights between the main loop (a frame drawn every 33.3 ms,
 *       5.8 ms of CPU, at nice 0; else its 0.15 ms passes every 2 ms) and the decoder at the nice level
 *       mdj_decprio_update gives it, judged before each step as dec_thread does; a step's cost counted from its seeks
 *       and decoded frames (the study's instruction counts for the format: MP3 44.1 and 48 kHz, FLAC 24/96 and 24/192),
 *       at 360 MHz and 1.5 cycles an instruction (nominal) or 2.0 (the slow corner, with its worst seeks), its output
 *       seen only once its CPU is paid; today's step with today's 24,000-frame pre-rolls against this build's: now one
 *       re-centre a jump and no silence, where today's step restarts behind the pre-roll (FLAC 24/96 at both corners,
 *       24/192 nominal) and goes silent (but for 24/96 nominal with MASTER TEMPO on, where its smallest margin falls to
 *       32 ms); on the MP3s the smallest margin after a jump no smaller than today's; FLAC 24/192 at the slow corner
 *       with less silence than today's, but with MASTER TEMPO on not none (FINDINGS Addendum 78 §6.4)
 *   [4] test player 4's case unchanged: 25 s of steady play over pre-rolled cue points beside 1, 3 and 5 busy nice-0
 *       threads (FLAC 24/96, both corners): no silence, what the decoder keeps decoded ahead and its urgent stretches
 *       exactly today's
 *   [5] (test player 6f's check, M1; FINDINGS Addendum 85 §11) far jumps beside a busy nice-0 thread, the class [3] and
 *       [4] left out: ten far hot cue jumps 4 s apart (MP3 44.1 kHz, MASTER TEMPO off) and 3 s apart (MP3 48 kHz,
 *       MASTER TEMPO on), the slow corner, under rules A and B, without and with the 4 s kept before the hot cues
 *       (tests/old_rules.h, mdj_pcm.h; a copied frame 12 instructions' worth): without the main loop's kick every one
 *       of the eight runs goes silent (a back-fill step at nice 10 in flight when the jump comes holds the re-centre
 *       past the 0.544 s pre-roll); with it (mdj_decprio_kick at each pass of the main loop, every 2 ms while it is not
 *       drawing and right after each flip) none does; since test player 6f2 (DECISIONS Q217, Q218) the same jumps with
 *       the store kept from the hot cues (4 s before, 1 s from the point; 2 s as 6f2 was first built): no silent period
 *       under A, B and U, without the kick and with it, and U without a store none with the kick
 *   [6] (test player 6f2's check, its M1; DECISIONS Q221: "While the music plays backwards (REV or search back),
 *       prepare the sound behind in a hurry again") the deck's transport playing backwards (mdj_deck_back) in 16 states
 *       laid out by hand — REV playing, SEARCH back scanning (playing, or paused once the scan is under way), SEARCH
 *       forward with REV: yes; paused REV, SEARCH back with REV, SEARCH forward, the platter under a hand (VINYL) or
 *       coasting, SLIP PAUSE, plain play: no; CDJ mode's touched jog with REV: yes — and reverse play on [5]'s model:
 *       two seconds from A, a far hot cue jump to B, then REV at 1x for 8 s or SEARCH back at 4x for 3 s from 1 and 3 s
 *       after it, with and without the 4 s kept before B, beside 1-3 busy threads (MP3 44.1 kHz, the slow corner,
 *       MASTER TEMPO off), under U as checked (the main loop never says the transport plays back), U with the fix (its
 *       pass sets the decoder's back from the deck, as the player's app_input_drain does), B and A: U as checked silent
 *       in 10 of the 12 REV runs and in all 12 SEARCH back runs; with the fix REV silent in none, as B and A, SEARCH
 *       back silent only where B is too, and fewer silent periods than as checked in every run where it had any
 *   [7] (release A65; DECISIONS Q310, FINDINGS Addendum 107 §6) a jump with QUANTIZE on, far outside the window: it
 *       waits for its place in the beat, and the decoder fetches its sound meanwhile (mdj_pcm_next). On [5]'s model,
 *       presses all over a beat, alone and beside a busy thread: RELOOP, BEAT JUMP, a hot cue and SLIP's way back, from
 *       there and from just below the window; no silence in any, each on its beat; the sound there soon enough for all
 *       but the presses just before their beat, whose jump comes a beat later (mdj_jump_put_off)
 * 64 checks (42 until test player 6f2, 44 since it, 47 since its check). Host, ASan+UBSan, 32-bit and ARMv5
 * (verify.sh), the same output.
 * usage: farjump_test DIR   (DIR: where the WAV sources are written, about 30 MB) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "dj/mdj_src.h"
/* the decoder's seeks and decoded frames, counted (the re-check's way): mdj_pcm.h's calls, and ref_fill_step's, go
 * through these */
/* (n_probe: seeks to g_probe, the frame a re-centre would start at) */
static uint64_t n_seek, n_frames, n_probe;
static int64_t g_probe = -1;

static inline int fj_seek(mdj_src_t *s, int64_t pcm) {
  n_seek++;
  if (pcm == g_probe)
    n_probe++;
  return mdj_src_seek(s, pcm);
}

static inline uint32_t fj_decode(mdj_src_t *s, int16_t *o, uint32_t mx) {
  uint32_t n = mdj_src_decode(s, o, mx);
  n_frames += n;
  return n;
}

#define mdj_src_seek   fj_seek
#define mdj_src_decode fj_decode
#include "dj/mdj_pcm.h"
#include "dj/mdj_deck.h"
static int g_nice = 99; /* the decoder's nice level, as mdj_decprio_update sets it */
#define MDJ_DEC_SETPRIO(tid, nice) ((void)(tid), g_nice = (nice))
#include "dj/mdj_decprio.h"
#include "old_rules.h"
#include "wav_make.h"
#include "check.h"

/* test player 5.1's mdj_pcm_fill_step (src/dj/mdj_pcm.h before this build), as it was but for its debug trace and
 * hooks: today's step. Since test player 6d its fill order is the window's (the main tree's DECISIONS Q183, Q185;
 * FINDINGS Addendum 81 §1-§2: the direction, behind first while going backwards, ahead to 4 s, the whole behind
 * margin, the rest ahead), copied from src/dj/mdj_pcm.h: [2]-[4] compare 6a's far-jump guard and pre-roll sizes,
 * which the order does not touch (with 5.1's order beside 6d's, [3]'s MP3 44.1 kHz with MASTER TEMPO off at the
 * nominal corner had its smallest margin after a jump 9 ms under 5.1's: a back-fill step running when the jump came;
 * Addendum 81 §1) */
static inline int ref_fill_step(mdj_pcm_t *p) {
  mdj_src_t *m = p->mp3;
  uint32_t w = p->want;
  if (p->seek_req) {
    if (m->offline)
      return 0;
    p->seek_req = 0;
    int under = w <= p->base && p->base - w <= p->near && p->len > 0;
    if (!under && !(w >= p->base + 4 && w + 4 <= p->base + p->len)) {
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
  /* (6d's order, from here) */
  {
    uint32_t d0 = p->dir_at;
    if (w + MDJ_PCM_DIRSTEP <= d0) {
      p->rev = d0 - w <= p->near;
      p->dir_at = w;
    } else if (w >= d0 + MDJ_PCM_DIRSTEP) {
      p->rev = 0;
      p->dir_at = w;
    }
  }
  int whole = b - lowest >= MDJ_PCM_BACKCHUNK * 1152 || !lowest;
  int rev_fill = p->rev && w > b && w <= top && b > floor && (behind_now < p->rev_from || p->rev_run);
  p->rev_run = rev_fill;
  if (rev_fill && whole && l + MDJ_PCM_BACKCHUNK * 1152 > p->cap) {
    l = p->cap - MDJ_PCM_BACKCHUNK * 1152;
    p->len = l;
    MDJ_PCM_BARRIER();
    top = b + l;
    ahead_now = top - w;
  }
  int fwd_ok = top<p->total, back_ok = b> lowest && l + MDJ_PCM_BACKCHUNK * 1152 <= p->cap,
      back_go = back_ok && (whole || !p->rev);
  int do_fwd = (w <= b && back_ok)                                                                ? 0
               : (ahead_now < p->near && fwd_ok)                                                  ? 1
               : (behind_now < p->near && back_ok)                                                ? 0
               : (rev_fill && back_go)                                                            ? 0
               : (ahead_now < (p->dec_pos == (int64_t)top ? p->ahead_hi : p->ahead_lo) && fwd_ok) ? 1
               : (b > floor && back_go)                                                           ? 0
               : (ahead_now < p->ahead && fwd_ok)                                                 ? 1
               : back_go                                                                          ? 0
                                                                                                  : -1;
  {
    uint32_t sh = p->shadow;
    if (sh != MDJ_PCM_NOPIN && !(ahead_now < p->near && fwd_ok) && !(behind_now < p->near && back_ok) &&
        !mdj_pcm_has(p, sh > 8 ? sh - 8 : 0, MDJ_PCM_PREROLL / 2)) {
      mdj_pcm_cue_t *c = &p->cue[MDJ_PCM_SHADOW_SLOT];
      uint32_t st = sh > 8 ? sh - 8 : 0;
      int fresh = (c->valid & 1) && c->start <= st && st + MDJ_PCM_PREROLL / 2 <= c->start + c->len;
      if (!fresh && st < p->total) {
        if (!c->buf)
          c->buf = (int16_t *)malloc((size_t)MDJ_PCM_PREROLL * 4);
        if (c->buf) {
          c->valid = 0;
          MDJ_PCM_BARRIER();
          c->start = st;
          mdj_src_seek(m, st);
          uint32_t n = mdj_src_decode(m, c->buf, MDJ_PCM_PREROLL);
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
      /* (test player 6f's slots: the state's bit 0, the slot's point in cue_pt, its start written here; 5.1's logic as
       * it was) */
      if ((p->cue[i].valid & 1) || !p->cue[i].buf || p->cue_prio[i] < 0)
        continue;
      left++;
      uint32_t st = p->cue_pt[i];
      mdj_src_seek(m, st);
      uint32_t n = mdj_src_decode(m, p->cue[i].buf, MDJ_PCM_PREROLL);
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

typedef int (*fill_fn)(mdj_pcm_t *);

static int new_fill(mdj_pcm_t *p) {
  return mdj_pcm_fill_step(p);
}

/* frames [f, f+n) of a buffer of stereo frames hold the source's (n frames from frame f): 1, or 0 */
static int is_src(const int16_t *s, uint32_t f, uint32_t n) {
  for (uint32_t i = 0; i < n; i++) {
    int16_t v = pat(f + i);
    if (s[i * 2] != v || s[i * 2 + 1] != v)
      return 0;
  }
  return 1;
}

typedef struct {
  const char *name;
  uint32_t rate, secs, a_s, b_s;
  int64_t ifwd, iseek, ifwd_s, iseek_s;
} fj_fmt_t;

/* the tracks: [3]'s two hot cues A and B are far apart for the format's window (60 s up to 48 kHz, 30 s at 96, 15 s at
 * 192 kHz; 20 s behind, a third of it above 48 kHz); the step costs are the far-jump study's instruction counts
 * (work/f6study/runs/decode_costs.txt, the re-check's parameters): a forward step's 1152 frames, and a seek (with its
 * first step's extra); the slow corner's worst steps and seeks */
static const fj_fmt_t FMT[4] = {{"MP3 44.1 kHz", 44100, 55, 5, 50, 513000, 1560000, 546000, 1600000},
                                {"MP3 48 kHz", 48000, 55, 5, 50, 518000, 1050000, 572000, 1110000},
                                {"FLAC 24/96", 96000, 40, 5, 35, 269000, 7260000, 282000, 10500000},
                                {"FLAC 24/192", 192000, 30, 5, 25, 258000, 15480000, 266000, 29570000}};
static char g_path[4][600];

/* ---- [3] the model of the unit's one CPU (rc_patch.py's, in integer nanoseconds) ---- */
#define FJ_MHZ      360
#define FJ_OTHER    70 /* per mille: interrupts and other processes */
/* ns of the audio thread a 256-frame period: MASTER TEMPO on at +6 % (the study's F2+F4 count) */
#define FJ_AUDIO_MT 897000
#define FJ_AUDIO    556000   /* ... and off */
#define FJ_DRAW     5800000  /* a frame's drawing, ns of CPU */
#define FJ_PASS     150000   /* a main-loop pass, ns, every 2 ms */
#define FJ_GATE     33333333 /* the frames' gate, and the settle after a flip */
#define FJ_SETTLE   20680000
#define FJ_SLICE    250000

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
  int cpi10, hogs;
  int64_t debt, idle_until;
  int pending;
  mdj_decprio_t dp;
  int rule; /* OLD_RULE_A or _B in the place of the player's own, or TODAYS_RULE */
  int64_t kick_next;
  uint32_t nb, nl;
  int ngen;
  int cv[MDJ_PCM_NCUE];
  uint32_t cl[MDJ_PCM_NCUE], cs[MDJ_PCM_NCUE];
  int drawing;
  int64_t draw_left, last_start, last_flip;
  uint64_t steps, seeks, recentres;
} fjm_t;

/* [5] (test player 6f's check, M1): the urgency rule (fjm_t's rule), the 4 s kept before the hot cues
 * (mdj_pcm_set_cues's nb), the far jumps' spacing, and the main loop's kick (mdj_decprio_kick at each of its passes,
 * every 2 ms while it is not drawing and right after each frame's flip, as the device's main loop calls it once a pass,
 * about 2.2 ms on the unit; FINDINGS Addendum 85 §11), with the kicks counted; [1]-[4] as before: rule A, no before
 * parts, 1.5 s, no kick */
/* (rule A: 6f's, [3]-[5] as written; since test player 6f2 it is U, the player's own; g_after6f: the part from a hot
 * cue on 6f's 0.544 s) */
static int g_rule = OLD_RULE_A, g_nb, g_kick, g_gap_ms = 1500, g_after6f;
static uint64_t g_kicks;
/* [6] (test player 6f2's check, M1; DECISIONS Q221): the deck the main loop's pass reads, and g_back, whether that pass
 * sets the decoder's `back` from it (mdj_deck_back, as the player's app_input_drain does since the fix; 0: 6f2 as
 * checked, never set) */
static mdj_deck_t *g_dk;
static int g_back;

/* (as dec_thread. An older rule is urgent wherever the player's own is, while the transport does not play backwards: so
 * its answer can stand in for "a re-centre pending", and the switching stays the player's) */
static void fjm_decide(fjm_t *M, mdj_pcm_t *w) {
  int ask = mdj_pcm_urgent(w);
  if (M->rule)
    ask = old_dec_urgent(M->rule, ask, w, mdj_decprio_high(&M->dp));
  mdj_decprio_update(&M->dp, ask, w->want, w->base, w->len, w->total, w->behind_lo, w->keep_behind);
}

/* the main loop's kick. Under an older rule only for a re-centre, and for a playhead outside what is decoded: that it
 * also comes while little is ahead is the player's own rule's */
static int fjm_kick(fjm_t *M, const mdj_pcm_t *w) {
  const uint32_t top = w->base + w->len;
  if (M->rule && !mdj_pcm_urgent(w) && w->want >= w->base && (w->want < top || top >= w->total))
    return 0;
  return mdj_decprio_kick(&M->dp, mdj_pcm_urgent(w), w->want, w->base, w->len, w->total);
}

/* start the decoder's next step: its cost owed from now, its output hidden until paid; 0: it had nothing to do */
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
  uint64_t s0 = n_seek, f0 = n_frames, p0 = n_probe;
  uint32_t w0 = w->want, c0 = w->copied;
  g_probe = w0 > 8 ? w0 - 8 : 0;
  int r = fill(w);
  g_probe = -1;
  if (!r)
    return 0;
  /* ([5]: a copied frame 12 instructions' worth, fillorder_test's FJ_COPY; no copy in [1]-[4]) */
  int64_t instr = (int64_t)(n_seek - s0) * (M->iseek + M->ifwd) + (int64_t)(n_frames - f0) * M->ifwd / 1152 +
                  (int64_t)(w->copied - c0) * 12;
  if (instr < 20000)
    instr = 20000;
  M->debt = instr * M->cpi10 * 100 / FJ_MHZ;
  M->steps++;
  M->seeks += n_seek - s0;
  /* (a re-centre: the window restarted at the playhead, or a pre-roll copied in) */
  if ((n_probe > p0 && w->base == (w0 > 8 ? w0 - 8 : 0) && w->len <= 1152) || w->copied != c0)
    M->recentres++;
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
      avail -= dt * FJ_PASS / (2000000 + FJ_PASS);
      if (avail < 0)
        avail = 0;
    }
    if (g_kick && !M->drawing && t >= M->kick_next) {
      M->kick_next = t + 2000000;
      /* ([6]: back, as app_input_drain sets it at the pass's start) */
      if (g_back && g_dk)
        MDJ_STORE(M->dp.back, mdj_deck_back(g_dk));
      /* ([5]: the main loop's pass) */
      if (fjm_kick(M, w))
        g_kicks++;
    }
    if (M->debt <= 0 && !M->pending && t >= M->idle_until) {
      fjm_decide(M, w);
      /* (dec_thread's usleep(2000) when idle) */
      if (!fjm_step(M, w, fill))
        M->idle_until = t + 2000000;
    }
    /* (busy nice-0 threads: Wh) */
    int64_t Wm = M->drawing ? 1024 : 0, Wd = M->debt > 0 ? cfs_weight(g_nice) : 0, Wh = 1024 * (int64_t)M->hogs,
            W = Wm + Wd + Wh, sm = 0, gm = 0, gd = 0;
    if (W > 0) {
      sm = avail * Wm / W;
      gm = M->drawing && sm > M->draw_left ? M->draw_left : sm;
      gd = Wd > 0 ? (avail - gm) * Wd / (Wd + Wh) : 0;
    }
    if (M->drawing) {
      int64_t left0 = M->draw_left;
      M->draw_left -= gm;
      if (M->draw_left <= 0) {
        int64_t te = sm > 0 ? t + dt * left0 / sm : t + dt;
        if (te > t + dt)
          te = t + dt;
        if (te < M->last_start)
          te = M->last_start;
        M->drawing = 0;
        M->last_flip = te;
        /* (a pass right after the flip) */
        M->kick_next = te;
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

/* how far what is decoded (the window and the pre-rolls) reaches past frame f */
static uint32_t cover(const mdj_pcm_t *w, uint32_t f) {
  for (int k = 0; k < MDJ_PCM_NCUE + 2; k++) {
    uint32_t b = w->base, l = w->len;
    if (l && f >= b && f < b + l) {
      f = b + l;
      continue;
    }
    int hit = 0;
    for (int i = 0; i < MDJ_PCM_NCUE; i++) {
      if (!(w->cue[i].valid & 1))
        continue;
      uint32_t st = w->cue[i].start, ln = w->cue[i].len;
      if (ln && f >= st && f < st + ln) {
        f = st + ln;
        hit = 1;
        break;
      }
    }
    if (!hit)
      break;
  }
  return f;
}

typedef struct {
  int silent, jumps;
  int64_t margin_us, ring_us;
  uint64_t steps, seeks, recentres, stretches;
  uint32_t preroll;
  int built;
} fj_res_t;

/* jumps (steady 0): ten far jumps between A and B 1.5 s apart, from A; steady 1: 25 s of play from A over eight more
 * pre-rolled cue points 4 s apart, `hogs` busy nice-0 threads from the start of play (test player 4's case, after the
 * pre-rolls exist: the far-jump re-check's H1) */
static int fj_run(const fj_fmt_t *F, const char *path, int now, int slow, int mt, int steady, int hogs, fj_res_t *R) {
  memset(R, 0, sizeof *R);
  R->margin_us = R->ring_us = INT64_MAX;
  mdj_src_t s;
  if (mdj_src_open(&s, path, MDJ_MP3_TRIM_NONE))
    return -1;
  mdj_pcm_t w;
  if (mdj_pcm_init(&w, &s, 60, 20)) {
    mdj_src_close(&s);
    return -1;
  }
  /* today's pre-rolls: 24,000 frames at any rate */
  if (!now)
    w.preroll = MDJ_PCM_PREROLL;
  /* ([5]: 6f's part from a hot cue on, before test player 6f2's store: 1 s since Q218) */
  if (g_after6f)
    w.after = w.preroll;
  fill_fn fill = now ? new_fill : ref_fill_step;
  uint32_t A = F->a_s * F->rate, B = F->b_s * F->rate, total = (uint32_t)s.total;
  uint32_t cf[10] = {A, B};
  int nc = 2;
  if (steady)
    for (int i = 0; i < 8; i++)
      cf[nc++] = (F->a_s + 3 + 4 * i) * F->rate;
  mdj_pcm_set_cues(&w, cf, nc, g_nb ? nc : 0);
  /* the deck parked at A long enough: the window round it, then the pre-rolls */
  w.want = A;
  w.seek_req = 1;
  for (int i = 0; i < 400000 && fill(&w); i++) {
  }
  R->built = 1;
  for (int i = 0; i < nc; i++)
    R->built &= w.cue[i].valid & 1;
  R->preroll = w.cue[1].len;
  /* ([5]: the before parts whole too) */
  if (g_nb)
    for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
      if (w.cue_prio[i] < 0)
        continue;
      uint32_t sp = w.cue_pt[i];
      if (!(w.bef[i].at == sp && w.bef[i].len && w.bef[i].start + w.bef[i].len == sp))
        R->built = 0;
    }
  mdj_grid_t g = {0};
  {
    uint32_t bl = F->rate * 60 / 128;
    g.n = total / bl;
    g.b = calloc(g.n, sizeof(mdj_beat_t));
    for (uint32_t i = 0; i < g.n; i++) {
      g.b[i].frame = i * bl;
      g.b[i].bpm100 = 12800;
      g.b[i].beat = (uint8_t)(i % 4 + 1);
    }
  }
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, total, F->rate, g);
  d->clk.win = (struct mdj_pcm *)&w;
  d->quantize = 0;
  d->hot[0] = A;
  d->hot[1] = B;
  d->clk.pitch_q16 = 65536 + 65536 * 6 / 100;
  mdj_clock_update_rate(&d->clk);
  mdj_master_tempo(d, mt);
  fjm_t M;
  memset(&M, 0, sizeof M);
  M.ifwd = slow ? F->ifwd_s : F->ifwd;
  M.iseek = slow ? F->iseek_s : F->iseek;
  M.cpi10 = slow ? 20 : 15;
  M.audio = mt ? FJ_AUDIO_MT : FJ_AUDIO;
  M.hogs = hogs;
  M.last_start = M.last_flip = INT64_MIN / 4;
  /* (a thread id for the kick: the model's setpriority takes none) */
  mdj_decprio_init(&M.dp, g_kick ? 1 : 0);
  M.rule = g_rule;
  M.dp.near = w.near;
  mdj_hot_press(d, 0, 0); /* PLAY from A */
  static int16_t out[256 * 2];
  int64_t rendered = 0, next = (int64_t)MDJ_OUT_RATE * g_gap_ms / 1000;
  int which = 1;
  for (int per = 0; per < (int)((int64_t)MDJ_OUT_RATE * (steady ? 50 : g_gap_ms * 10 / 500 + 3) / 2 / 256); per++) {
    /* 16.5 s: ten jumps 1.5 s apart, the last one played for 1.5 s; steady: 25 s */
    if (!steady && rendered >= next && R->jumps < 10) {
      mdj_hot_press(d, which, 0);
      which ^= 1;
      next += (int64_t)MDJ_OUT_RATE * g_gap_ms / 1000;
      R->jumps++;
    }
    int u0 = w.underruns;
    mdj_deck_render(d, out, 256);
    if (w.underruns != u0)
      R->silent++;
    int64_t t0 = rendered * 1000000000 / MDJ_OUT_RATE;
    rendered += 256;
    int64_t t1 = rendered * 1000000000 / MDJ_OUT_RATE;
    fjm_period(&M, &w, fill, t0, t1 - t0);
    if (R->jumps || steady) {
      uint32_t pos = mdj_pos(d);
      uint32_t c = cover(&w, pos);
      int64_t us = (int64_t)(c - pos) * 1000000 * 65536 / ((int64_t)F->rate * d->clk.pitch_q16);
      if (us < R->margin_us)
        R->margin_us = us;
      uint32_t top = w.base + w.len;
      /* (the ring's own margin: what the decoder keeps ahead) */
      int64_t ru = pos >= w.base && pos < top
                       ? (int64_t)(top - pos) * 1000000 * 65536 / ((int64_t)F->rate * d->clk.pitch_q16)
                       : 0;
      if (ru < R->ring_us)
        R->ring_us = ru;
    }
  }
  R->steps = M.steps;
  R->seeks = M.seeks;
  R->recentres = M.recentres;
  R->stretches = M.dp.stretches;
  mdj_deck_free(d);
  free(d);
  free(g.b);
  mdj_pcm_free(&w);
  mdj_src_close(&s);
  return 0;
}

/* [6] (test player 6f2's check, M1; DECISIONS Q221): two seconds of play from A, a far hot cue jump to B, then REV at
 * 1x (kind 1) or SEARCH back at 4x (kind 2) from lag_ms after the jump for dur_ms, beside `hogs` busy nice-0 threads,
 * at 0 %, MASTER TEMPO off, the slow corner, under `rule` (with g_back the main loop's pass sets the decoder's back
 * from the deck); nb: the 4 s kept before the hot cues (the jump then copies them and the 1 s from B into the window),
 * else the part from B on only. Silent periods while it runs (a window underrun, or a render the silent stop held), and
 * how far back the playhead got (ms of track) */
static int fj_back(const fj_fmt_t *F, const char *path, int rule, int nb, int kind, int lag_ms, int dur_ms, int hogs,
                   int *silent, int *back_ms) {
  *silent = 0;
  *back_ms = 0;
  mdj_src_t s;
  if (mdj_src_open(&s, path, MDJ_MP3_TRIM_NONE))
    return -1;
  mdj_pcm_t w;
  if (mdj_pcm_init(&w, &s, 60, 20)) {
    mdj_src_close(&s);
    return -1;
  }
  uint32_t A = F->a_s * F->rate, B = F->b_s * F->rate, total = (uint32_t)s.total, cf[2] = {A, B};
  mdj_pcm_set_cues(&w, cf, 2, nb ? 2 : 0);
  /* parked at A: the window round it, then the stores */
  w.want = A;
  w.seek_req = 1;
  for (int i = 0; i < 400000 && mdj_pcm_fill_step(&w); i++) {
  }
  int built = (w.cue[0].valid & 1) && (w.cue[1].valid & 1);
  mdj_grid_t g = {0};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, total, F->rate, g);
  d->clk.win = (struct mdj_pcm *)&w;
  d->quantize = 0;
  d->hot[0] = A;
  d->hot[1] = B;
  d->clk.pitch_q16 = 65536;
  mdj_clock_update_rate(&d->clk);
  fjm_t M;
  memset(&M, 0, sizeof M);
  M.ifwd = F->ifwd_s;
  M.iseek = F->iseek_s;
  M.cpi10 = 20;
  M.audio = FJ_AUDIO;
  M.hogs = hogs;
  M.last_start = M.last_flip = INT64_MIN / 4;
  mdj_decprio_init(&M.dp, 1);
  M.rule = rule;
  M.dp.near = w.near;
  g_kick = 1;
  g_dk = d;
  mdj_hot_press(d, 0, 0); /* PLAY from A */
  static int16_t out[256 * 2];
  int64_t rendered = 0, tj = (int64_t)MDJ_OUT_RATE * 2, ton = tj + (int64_t)MDJ_OUT_RATE * lag_ms / 1000,
          toff = ton + (int64_t)MDJ_OUT_RATE * dur_ms / 1000, tend = toff + MDJ_OUT_RATE / 2;
  uint32_t p0 = 0, low = 0xffffffffu;
  int jumped = 0, on = 0;
  while (rendered < tend) {
    if (!jumped && rendered >= tj) {
      mdj_hot_press(d, 1, 0);
      jumped = 1;
    }
    if (!on && rendered >= ton) {
      on = 1;
      p0 = mdj_pos(d);
      if (kind == 1)
        mdj_reverse(d, 1);
      else
        mdj_search(d, -1);
    }
    if (on == 1 && rendered >= toff) {
      on = 2;
      if (kind == 1)
        mdj_reverse(d, 0);
      else
        mdj_search(d, 0);
    }
    int u0 = w.underruns;
    uint32_t st0 = d->clk.stops;
    mdj_deck_render(d, out, 256);
    if (on == 1) {
      if (w.underruns != u0 || d->clk.stops != st0)
        (*silent)++;
      uint32_t p = mdj_pos(d);
      if (p < low)
        low = p;
    }
    int64_t t0 = rendered * 1000000000 / MDJ_OUT_RATE;
    rendered += 256;
    int64_t t1 = rendered * 1000000000 / MDJ_OUT_RATE;
    fjm_period(&M, &w, new_fill, t0, t1 - t0);
  }
  *back_ms = low < p0 ? (int)((int64_t)(p0 - low) * 1000 / F->rate) : 0;
  g_kick = 0;
  g_dk = 0;
  mdj_deck_free(d);
  free(d);
  mdj_pcm_free(&w);
  mdj_src_close(&s);
  return built ? 0 : -1;
}

/* [7] one press, `sixteenth` of a beat into the beat at B (128 BPM, 0 %), QUANTIZE on; under rule U with the main
 * loop's kick, as on the unit. What it is: RELOOP to a loop of 4 beats `far` beats back; BEAT JUMP so far back; a hot
 * cue so far back, held in SLIP; the let-go of one that was held in SLIP for 2 beats and more, which brings the track
 * back. The periods without sound from the press to a second after the jump, how often the jump was put off, and after
 * how many periods there was enough of its sound. 1: made, in its beat */
enum { FJ_RELOOP, FJ_BEATS, FJ_CUE, FJ_SLIP };

typedef struct {
  int silent, put_off, ready;
} fj_wait_t;

static int fj_press(const fj_fmt_t *F, const char *path, int mt, int hogs, int sixteenth, int what, uint32_t far,
                    fj_wait_t *R) {
  memset(R, 0, sizeof *R);
  mdj_src_t s;
  mdj_pcm_t w;
  if (mdj_src_open(&s, path, MDJ_MP3_TRIM_NONE))
    return 0;
  if (mdj_pcm_init(&w, &s, 60, 20)) {
    mdj_src_close(&s);
    return 0;
  }
  const uint32_t total = (uint32_t)s.total, beat = F->rate * 60 / 128, at_b = F->b_s * F->rate / beat * beat;
  const uint32_t start = at_b + beat * (uint32_t)sixteenth / 16, target = at_b - far * beat;
  mdj_grid_t g = {0};
  g.n = total / beat;
  g.b = calloc(g.n, sizeof(mdj_beat_t));
  for (uint32_t i = 0; i < g.n; i++) {
    g.b[i].frame = i * beat;
    g.b[i].bpm100 = 12800;
    g.b[i].beat = (uint8_t)(i % 4 + 1);
  }
  w.want = start;
  w.seek_req = 1;
  for (int i = 0; i < 400000 && mdj_pcm_fill_step(&w); i++) {
  }
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, NULL, total, F->rate, g);
  d->clk.win = (struct mdj_pcm *)&w;
  mdj_master_tempo(d, mt);
  mdj_clock_update_rate(&d->clk);
  mdj_clock_seek(&d->clk, start);
  d->loop_in = target;
  d->loop_out = d->loop_in + 4 * beat;
  d->hot[0] = target;
  d->clk.playing = 1;
  const int outside = !mdj_pcm_has(&w, target, 1);
  if (what == FJ_CUE || what == FJ_SLIP) { /* (the cue has its own store; the track, by then, has none) */
    mdj_slip_set(d, 1);
    mdj_pcm_set_cues(&w, &target, 1, 1);
    for (int i = 0; i < 400000 && mdj_pcm_fill_step(&w); i++) {
    }
  }
  fjm_t M;
  memset(&M, 0, sizeof M);
  M.ifwd = F->ifwd_s;
  M.iseek = F->iseek_s;
  M.cpi10 = 20;
  M.audio = mt ? FJ_AUDIO_MT : FJ_AUDIO;
  M.hogs = hogs;
  M.last_start = M.last_flip = INT64_MIN / 4;
  mdj_decprio_init(&M.dp, 1);
  M.dp.near = w.near;
  g_kick = 1;
  static int16_t out[256 * 2];
  const int second = MDJ_OUT_RATE / 256, held = what == FJ_SLIP ? second * 3 / 2 : 0, press = 20 + held;
  int made = 0, underruns = 0;
  for (int per = 0; per < press + 4 * second && (!made || per < made + second); per++) {
    if (held && per == press - held)
      mdj_hot_press(d, 0, 0);
    if (per == press) {
      if (what == FJ_RELOOP)
        mdj_reloop(d);
      if (what == FJ_BEATS)
        mdj_beat_jump(d, -(int)far);
      if (what == FJ_CUE)
        mdj_hot_press(d, 0, 0);
      if (what == FJ_SLIP)
        mdj_hot_release(d, 0);
      underruns = w.underruns;
    }
    mdj_deck_render(d, out, 256);
    if (per >= press && d->jump.at != MDJ_NO_JUMP && !made)
      made = per;
    if (per >= press && !R->ready && !made && d->jump.busy && mdj_jump_fetch(d))
      R->ready = per - press;
    const int64_t t0 = (int64_t)per * 256 * 1000000000 / MDJ_OUT_RATE,
                  t1 = (int64_t)(per + 1) * 256 * 1000000000 / MDJ_OUT_RATE;
    fjm_period(&M, &w, new_fill, t0, t1 - t0);
  }
  R->silent = w.underruns - underruns;
  R->put_off = d->jump.put_off;
  const int good =
      outside && made && (what == FJ_SLIP ? !d->slipping : d->jump_kept_beat) && d->loop_active == (what == FJ_RELOOP);
  g_kick = 0;
  mdj_deck_free(d);
  free(d);
  free(g.b);
  mdj_pcm_free(&w);
  mdj_src_close(&s);
  return good;
}

/* ---- [2] windows laid out by hand ---- */
/* [base, base+len) decoded forward, the decoder's next frame its top */
static void hand_win(mdj_pcm_t *w, uint32_t base, uint32_t len) {
  mdj_src_t *m = w->mp3;
  w->len = 0;
  w->base = base;
  uint32_t f = base;
  mdj_src_seek(m, f);
  while (f < base + len) {
    uint32_t k = base + len - f;
    if (k > MDJ_PCM_BACKCHUNK * 1152)
      k = MDJ_PCM_BACKCHUNK * 1152;
    uint32_t n = mdj_src_decode(m, w->tmp, k);
    mdj_pcm_copy_in(w, f, w->tmp, n);
    f += n;
    if (n < k)
      break;
  }
  w->len = f - base;
  w->dec_pos = f;
  w->seek_req = 0;
  w->want = base + 8;
}

/* a valid pre-roll [start, start+len) in slot 0, built; the source back at the top */
static void hand_cue(mdj_pcm_t *w, uint32_t start, uint32_t len) {
  mdj_src_t *m = w->mp3;
  if (!w->cue[0].buf)
    w->cue[0].buf = (int16_t *)malloc((size_t)w->preroll * 4);
  if (len > w->preroll)
    len = w->preroll;
  mdj_src_seek(m, start);
  uint32_t n = mdj_src_decode(m, w->cue[0].buf, len);
  w->cue[0].start = start;
  w->cue[0].len = n;
  w->cue[0].valid = 1;
  w->cue_done_gen = w->cue_gen;
  mdj_src_seek(m, w->base + w->len);
  w->dec_pos = w->base + w->len;
}

typedef struct {
  uint32_t base, len;
  uint64_t seeks;
  int src_ok;
} step_t;

static step_t one_step(mdj_pcm_t *w, fill_fn fill, uint32_t want) {
  step_t r;
  w->want = want;
  w->seek_req = 1;
  uint64_t s0 = n_seek;
  fill(w);
  r.base = w->base;
  r.len = w->len;
  r.seeks = n_seek - s0;
  r.src_ok = win_is_src(w);
  return r;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: farjump_test DIR\n");
    return 2;
  }
  for (int k = 0; k < 4; k++) {
    snprintf(g_path[k], sizeof g_path[k], "%s/fj_%u.wav", argv[1], FMT[k].rate);
    if (wav_write(g_path[k], FMT[k].rate, FMT[k].secs * FMT[k].rate, pat)) {
      printf("cannot write %s\n", g_path[k]);
      return 2;
    }
  }
  char p22[600];
  snprintf(p22, sizeof p22, "%s/fj_22050.wav", argv[1]);
  if (wav_write(p22, 22050, 3 * 22050, pat)) {
    printf("cannot write %s\n", p22);
    return 2;
  }

  printf(
      "[1] the cue pre-rolls sized in time (mdj_pcm_t.preroll): 0.544 s of the source, never fewer frames than before\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    int ok = !mdj_src_open(&s, p22, MDJ_MP3_TRIM_NONE) && !mdj_pcm_init(&w, &s, 60, 20);
    CHECK(ok && w.preroll == MDJ_PCM_PREROLL, "22.05 kHz: %u frames (%u ms), as before: never fewer frames than 24,000",
          ok ? w.preroll : 0, ok ? w.preroll * 1000 / 22050 : 0);
    if (ok) {
      mdj_pcm_free(&w);
      mdj_src_close(&s);
    }
  }
  for (int k = 0; k < 4; k++) {
    const fj_fmt_t *F = &FMT[k];
    uint32_t want = (uint32_t)((uint64_t)24000 * F->rate / 44100);
    if (want < 24000)
      want = 24000;
    mdj_src_t s;
    mdj_pcm_t w;
    if (mdj_src_open(&s, g_path[k], MDJ_MP3_TRIM_NONE) || mdj_pcm_init(&w, &s, 60, 20)) {
      CHECK(0, "%s: the source opens", F->name);
      continue;
    }
    /* a cue at 1 s; the window from 0, then the pre-roll */
    uint32_t c = F->rate;
    mdj_pcm_set_cues(&w, &c, 1, 0);
    w.want = 0;
    w.seek_req = 1;
    for (int i = 0; i < 400000 && mdj_pcm_fill_step(&w); i++) {
    }
    int cue_ok = (w.cue[0].valid & 1) && w.cue[0].len == want && w.cue[0].start == c - 8 &&
                 is_src(w.cue[0].buf, c - 8, w.cue[0].len);
    /* the slip shadow 3 s before the end, outside the window */
    uint32_t sh = F->secs * F->rate - 3 * F->rate;
    mdj_pcm_shadow((struct mdj_pcm *)&w, sh);
    int out = !mdj_pcm_has(&w, sh - 8, 1);
    for (int i = 0; i < 1000 && !(w.cue[MDJ_PCM_SHADOW_SLOT].valid & 1); i++)
      mdj_pcm_fill_step(&w);
    const mdj_pcm_cue_t *z = &w.cue[MDJ_PCM_SHADOW_SLOT];
    int sh_ok = out && (z->valid & 1) && z->start == sh - 8 && z->len == want && is_src(z->buf, sh - 8, z->len);
    CHECK(
        w.preroll == want && cue_ok && sh_ok,
        "%s: a pre-roll is %u frames (%u.%03u s; %u B a slot, %u kB for the 16), the one built at the cue point %u frames and the slip shadow's %u, each the source's",
        F->name, w.preroll, w.preroll / F->rate, (uint32_t)((uint64_t)(w.preroll % F->rate) * 1000 / F->rate),
        w.preroll * 4, w.preroll * 4 * 16 / 1000, w.cue[0].len, z->len);
    mdj_pcm_free(&w);
    mdj_src_close(&s);
  }

  printf(
      "[2] the guard: one decoder step from windows laid out by hand (FLAC 24/96's rate, a pre-roll of 52,244 frames at 20 s), against today's step\n");
  {
    mdj_src_t sa, sb;
    mdj_pcm_t wa, wb;
    if (mdj_src_open(&sa, g_path[2], MDJ_MP3_TRIM_NONE) || mdj_src_open(&sb, g_path[2], MDJ_MP3_TRIM_NONE) ||
        mdj_pcm_init(&wa, &sa, 60, 20) || mdj_pcm_init(&wb, &sb, 60, 20)) {
      CHECK(0, "the 96 kHz source opens");
      return verdict();
    }
    const uint32_t R = 96000, C = 20 * R, P = wa.preroll, L = 4 * 1152;
    /* (today's step from the same window: its pre-roll as long) */
    wb.preroll = P;
#define LAY(base, len, cst, clen)          \
  do {                                     \
    hand_win(&wa, (base), (len));          \
    hand_win(&wb, (base), (len));          \
    wa.cue[0].valid = wb.cue[0].valid = 0; \
    if (clen) {                            \
      hand_cue(&wa, (cst), (clen));        \
      hand_cue(&wb, (cst), (clen));        \
    }                                      \
  } while (0)
    step_t a, b;
    uint32_t top = C - 8 + L;
    LAY(C - 8, L, C - 8, P);
    a = one_step(&wa, new_fill, top + 10000);
    b = one_step(&wb, ref_fill_step, top + 10000);
    CHECK(
        a.base == C - 8 && a.len == L + 1152 && a.seeks == 0 && a.src_ok && b.base == top + 10000 - 8 &&
            b.len == 1152 && b.seeks == 1,
        "the playhead 10,000 frames above the top of a window a far jump re-centred, in the pre-roll: filled on from the top (window [%u, +%u), %llu seeks, the frames the source's: %s); today's step re-centred ([%u, +%u), %llu seek)",
        a.base, a.len, (unsigned long long)a.seeks, a.src_ok ? "yes" : "no", b.base, b.len,
        (unsigned long long)b.seeks);
    LAY(C - 8, L, C - 8, P);
    a = one_step(&wa, new_fill, top - 2);
    b = one_step(&wb, ref_fill_step, top - 2);
    CHECK(
        a.base == C - 8 && a.len == L + 1152 && a.seeks == 0 && a.src_ok && b.base == top - 10 && b.seeks == 1,
        "the playhead 2 frames under the top, its taps reaching 1 above it: filled on (%llu seeks); today's re-centred",
        (unsigned long long)a.seeks);
    LAY(C - 8, L, C - 8, P);
    a = one_step(&wa, new_fill, top);
    b = one_step(&wb, ref_fill_step, top);
    CHECK(a.base == C - 8 && a.len == L + 1152 && a.seeks == 0 && a.src_ok && b.base == top - 8 && b.seeks == 1,
          "the playhead at the top: filled on; today's re-centred");
    LAY(C - R, R / 4 * 3, C - 8, P);
    top = C - R / 4;
    a = one_step(&wa, new_fill, C + 1000);
    b = one_step(&wb, ref_fill_step, C + 1000);
    CHECK(
        C + 1000 - top <= P && a.base == C - R && a.len == R / 4 * 3 + 1152 && a.seeks == 0 && a.src_ok &&
            b.base == C + 992,
        "a window whose top is %u frames (up to a pre-roll) under the playhead in the pre-roll: filled on; today's re-centred",
        C + 1000 - top);
    LAY(C - R * 2, R / 2, C - 8, P);
    top = C - R * 2 + R / 2;
    a = one_step(&wa, new_fill, C + 1000);
    b = one_step(&wb, ref_fill_step, C + 1000);
    CHECK(C + 1000 - top > P && a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base == C + 992 &&
              a.src_ok,
          "... %u frames (more than a pre-roll) under it: re-centred, as today's step", C + 1000 - top);
    top = C - 8 + L;
    LAY(C - 8, L, C - 8, P);
    wa.cue[0].valid = wb.cue[0].valid = 0;
    a = one_step(&wa, new_fill, top + 10000);
    b = one_step(&wb, ref_fill_step, top + 10000);
    CHECK(a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base == top + 10000 - 8 && a.src_ok,
          "the playhead above the top, its pre-roll not valid (being rebuilt): re-centred, as today's step");
    LAY(C - 8, L, C - 8, P);
    a = one_step(&wa, new_fill, C - 8 + P - 1151);
    b = one_step(&wb, ref_fill_step, C - 8 + P - 1151);
    CHECK(a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base == C - 8 + P - 1151 - 8 && a.src_ok,
          "the playhead above the top with 1151 frames of the pre-roll after it: re-centred, as today's step");
    LAY(C - 8, L, C - 8, P);
    a = one_step(&wa, new_fill, C - 8 + P - 1152);
    b = one_step(&wb, ref_fill_step, C - 8 + P - 1152);
    CHECK(a.base == C - 8 && a.len == L + 1152 && a.seeks == 0 && a.src_ok && b.seeks == 1,
          "... with 1152 frames after it: filled on");
    LAY(C - 8, L, C - 8, P);
    wa.len = wb.len = 0;
    a = one_step(&wa, new_fill, top + 10000);
    b = one_step(&wb, ref_fill_step, top + 10000);
    CHECK(
        a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base == top + 10000 - 8 && a.src_ok,
        "an empty window (a re-centre whose read failed), the playhead in the pre-roll above it: re-centred, as today's step");
    LAY(C - 8, L, 0, 0);
    a = one_step(&wa, new_fill, top + 10000);
    b = one_step(&wb, ref_fill_step, top + 10000);
    CHECK(a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base == top + 10000 - 8 && a.src_ok,
          "the playhead above the top, no pre-roll there: re-centred, as today's step");
    {
      uint32_t T = (uint32_t)sa.total;
      LAY(T - L, L, T - 30000, P);
      a = one_step(&wa, new_fill, T - 2);
      b = one_step(&wb, ref_fill_step, T - 2);
      CHECK(
          a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.src_ok,
          "a window reaching the track's end, the playhead at its top in a pre-roll: as today's step (window [%u, +%u))",
          a.base, a.len);
    }
    LAY(C, R, C - 8, P);
    a = one_step(&wa, new_fill, C - 100);
    b = one_step(&wb, ref_fill_step, C - 100);
    CHECK(a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base < C && a.src_ok,
          "the playhead just under the window: back-filled, as today's step (window [%u, +%u))", a.base, a.len);
    LAY(C, R, C - 8, P);
    a = one_step(&wa, new_fill, C + 5000);
    b = one_step(&wb, ref_fill_step, C + 5000);
    CHECK(a.base == b.base && a.len == b.len && a.seeks == b.seeks && a.base == C && a.src_ok,
          "the playhead inside the window: kept, filled on as today's step (window [%u, +%u), %llu seeks)", a.base,
          a.len, (unsigned long long)a.seeks);
#undef LAY
    mdj_pcm_free(&wa);
    mdj_pcm_free(&wb);
    mdj_src_close(&sa);
    mdj_src_close(&sb);
  }

  printf(
      "[3] far jumps on a model of the unit's one CPU: hot cues A and B far apart, ten jumps 1.5 s apart, at +6 %%, MASTER TEMPO on and off\n");
  for (int k = 0; k < 4; k++)
    for (int mt = 1; mt >= 0; mt--)
      for (int slow = 0; slow < 2; slow++) {
        const fj_fmt_t *F = &FMT[k];
        fj_res_t t, n;
        if (fj_run(F, g_path[k], 0, slow, mt, 0, 0, &t) || fj_run(F, g_path[k], 1, slow, mt, 0, 0, &n)) {
          CHECK(0, "%s: the runs", F->name);
          continue;
        }
        char what[480];
        snprintf(
            what, sizeof what,
            "%s, MASTER TEMPO %s, %s: today %d silent periods, the smallest margin after a jump %lld ms (%llu re-centres, %llu seeks, %u-frame pre-rolls); now %d, %lld ms (%llu re-centres, %llu seeks, %u frames)",
            F->name, mt ? "on" : "off", slow ? "slow corner (2.0 cycles an instruction, the worst seeks)" : "nominal",
            t.silent, (long long)(t.margin_us / 1000), (unsigned long long)t.recentres, (unsigned long long)t.seeks,
            t.preroll, n.silent, (long long)(n.margin_us / 1000), (unsigned long long)n.recentres,
            (unsigned long long)n.seeks, n.preroll);
        int ok = t.built && n.built && t.jumps == 10 && n.jumps == 10;
        if (k < 2)
          CHECK(ok && n.silent == 0 && n.recentres == 10 && n.margin_us >= t.margin_us,
                "%s — no silence, one re-centre a jump, the margin no smaller than today's", what);
        else if (k == 2 || !slow)
          CHECK(ok && n.silent == 0 && n.recentres == 10 && (t.silent > 0 || t.recentres > 10) &&
                    n.margin_us > t.margin_us,
                "%s — today's restarts behind the pre-roll%s; now one re-centre a jump, no silence", what,
                t.silent ? " and goes silent" : "");
        else
          CHECK(ok && n.silent < t.silent, "%s — less silence than today's%s", what,
                n.silent ? " (not none: FINDINGS Addendum 78 §6)" : ", none");
      }

  printf(
      "[4] test player 4's case unchanged: 25 s of steady play from A over eight pre-rolled cue points beside busy nice-0 threads, MASTER TEMPO on at +6 %%\n");
  /* (FLAC 24/96: its window, 19 s ahead, drains to the boost's 2 s in 25 s and the track goes on) */
  for (int k = 2, slow = 0; slow < 2; slow++)
    for (int h = 1; h <= 5; h += 2) {
      const fj_fmt_t *F = &FMT[k];
      fj_res_t t, n;
      if (fj_run(F, g_path[k], 0, slow, 1, 1, h, &t) || fj_run(F, g_path[k], 1, slow, 1, 1, h, &n)) {
        CHECK(0, "%s: the runs", F->name);
        continue;
      }
      CHECK(
          t.built && n.built && n.silent == 0 && t.silent == 0 && n.ring_us == t.ring_us &&
              n.stretches == t.stretches && n.recentres == 0 && t.recentres == 0 && n.ring_us >= 1000000,
          "%s, %s, %d busy thread%s: no silence; the decoder keeps at least %lld ms decoded ahead, today's exactly, in %llu urgent stretches as today's",
          F->name, slow ? "slow corner" : "nominal", h, h > 1 ? "s" : "", (long long)(n.ring_us / 1000),
          (unsigned long long)n.stretches);
    }

  printf(
      "[5] far jumps beside a busy nice-0 thread, without and with the main loop's kick (test player 6f's check, M1)\n");
  {
    static const struct {
      int k, mt, gap;
    } C5[2] = {{0, 0, 4000}, {1, 1, 3000}};

    for (int c = 0; c < 2; c++) {
      const fj_fmt_t *F = &FMT[C5[c].k];
      char got[400];
      int gl = 0, silent_without = 0, silent_with = 0, ok = 1;
      uint64_t kicks = 0;
      g_gap_ms = C5[c].gap;
      g_after6f = 1;
      for (int nb = 0; nb < 2; nb++)
        for (int r = 0; r < 2; r++) {
          fj_res_t a, b;
          g_nb = nb;
          g_rule = r ? OLD_RULE_B : OLD_RULE_A;
          g_kick = 0;
          int e = fj_run(F, g_path[C5[c].k], 1, 1, C5[c].mt, 0, 1, &a);
          uint64_t k0 = g_kicks;
          g_kick = 1;
          e |= fj_run(F, g_path[C5[c].k], 1, 1, C5[c].mt, 0, 1, &b);
          kicks += g_kicks - k0;
          if (e || !a.built || !b.built || a.jumps != 10 || b.jumps != 10)
            ok = 0;
          silent_without += a.silent > 0;
          silent_with += b.silent > 0;
          gl += snprintf(got + gl, sizeof got - (size_t)gl, "%s%c%s %d/%d", gl ? ", " : "", "AB"[r], nb ? "+4" : "",
                         a.silent, b.silent);
        }
      g_kick = 0;
      g_nb = 0;
      g_rule = OLD_RULE_A;
      g_gap_ms = 1500;
      g_after6f = 0;
      CHECK(
          ok && silent_without == 4 && silent_with == 0 && kicks > 0,
          "%s, MASTER TEMPO %s, the slow corner, ten far hot cue jumps %d s apart beside a busy thread (6f's store: 0.544 s from the hot cue): silent periods without the kick / with it: %s (%llu kicks)",
          F->name, C5[c].mt ? "on" : "off", C5[c].gap / 1000, got, (unsigned long long)kicks);
    }
    for (int c = 0; c < 2; c++) {
      /* test player 6f2: the store (1 s since DECISIONS Q218), rule U (Q217) */
      const fj_fmt_t *F = &FMT[C5[c].k];
      char got[400];
      int gl = 0, ok = 1, st_sil = 0, u_with = 0;
      g_gap_ms = C5[c].gap;
      for (int v = 0; v < 4; v++) {
        fj_res_t a, b;
        g_nb = v < 3;
        g_rule = v == 0 ? OLD_RULE_A : v == 1 ? OLD_RULE_B : TODAYS_RULE;
        g_kick = 0;
        int e = fj_run(F, g_path[C5[c].k], 1, 1, C5[c].mt, 0, 1, &a);
        g_kick = 1;
        e |= fj_run(F, g_path[C5[c].k], 1, 1, C5[c].mt, 0, 1, &b);
        if (e || !a.built || !b.built || a.jumps != 10 || b.jumps != 10)
          ok = 0;
        if (v < 3)
          st_sil += a.silent + b.silent;
        else
          u_with += b.silent;
        gl += snprintf(got + gl, sizeof got - (size_t)gl, "%s%s %d/%d", gl ? ", " : "",
                       v == 0   ? "A+store"
                       : v == 1 ? "B+store"
                       : v == 2 ? "U+store"
                                : "U",
                       a.silent, b.silent);
      }
      g_kick = 0;
      g_nb = 0;
      g_rule = OLD_RULE_A;
      g_gap_ms = 1500;
      CHECK(
          ok && !st_sil && !u_with,
          "%s, MASTER TEMPO %s, the same jumps since test player 6f2: with the store at the hot cues (4 s before, 1 s from it since Q218) no silent period under A, B and U, without the kick and with it; U without a store: none with the kick (without it / with it: %s)",
          F->name, C5[c].mt ? "on" : "off", got);
    }
  }

  printf(
      "[6] reverse play under rule U (test player 6f2's check, M1; DECISIONS Q221: while REV or SEARCH back plays, the sound behind hurried again)\n");
  {
    /* the deck's states laid out by hand */
    mdj_grid_t g = {0};
    mdj_deck_t *d = calloc(1, sizeof *d);
    mdj_deck_init(d, NULL, 60 * 44100, 44100, g);
    int bad = 0, n = 0;

    static const struct {
      int playing, rev, sdir, scan, vinyl, touched, coast, slip_paused, want;
    } K[] = {{1, 0, 0, 0, 1, 0, 0, 0, 0},   {1, 1, 0, 0, 1, 0, 0, 0, 1},   {0, 1, 0, 0, 1, 0, 0, 0, 0},
             {1, 0, -1, -1, 1, 0, 0, 0, 1}, {1, 1, -1, -1, 1, 0, 0, 0, 0}, {1, 1, 1, 1, 1, 0, 0, 0, 1},
             {1, 0, 1, 1, 1, 0, 0, 0, 0},   {0, 0, -1, 0, 1, 0, 0, 0, 0},  {0, 0, -1, -1, 1, 0, 0, 0, 1},
             {0, 1, 1, 1, 1, 0, 0, 0, 1},   {1, 1, 0, 0, 1, 1, 0, 0, 0},   {1, 0, 0, 0, 1, 0, -1, 0, 0},
             {1, 1, 0, 0, 1, 0, -1, 0, 0},  {1, 1, 0, 0, 1, 0, 1, 0, 0},   {1, 1, 0, 0, 0, 1, 0, 0, 1},
             {0, 1, 0, 0, 1, 0, 0, 1, 0}};

    for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) {
      d->clk.playing = K[i].playing;
      d->reverse = K[i].rev;
      d->search_dir = K[i].sdir;
      d->scan = K[i].scan;
      d->vinyl = K[i].vinyl;
      d->touched = K[i].touched;
      d->coast = K[i].coast;
      d->slip_paused = K[i].slip_paused;
      n++;
      if (mdj_deck_back(d) != K[i].want) {
        bad++;
        printf("    the deck's state %d: %d\n", (int)i, mdj_deck_back(d));
      }
    }
    CHECK(
        !bad && n == 16,
        "the deck's transport playing backwards (mdj_deck_back), %d states laid out by hand, %d wrong: REV playing yes, paused no; SEARCH back scanning yes, playing or paused (paused: only once the scan is under way, not at the press); SEARCH forward with REV yes, back with REV no, forward no; the platter under a hand (VINYL) with REV no, a backspin's coast or a forward spin's no, REV or not; CDJ mode, the jog touched (a nudge) with REV yes; SLIP PAUSE with REV no; plain play no",
        n, bad);
    mdj_deck_free(d);
    free(d);
  }
  {
    const fj_fmt_t *F = &FMT[0];
    int ok = 1, rev_ck = 0, rev_fix = 0, rev_ba = 0, sb_ck = 0, sb_fix = 0, sb_b = 0, sb_worse = 0, sb_onlyu = 0,
        fewer = 1;
    char got[2][700];
    int gl[2] = {0, 0};
    for (int kind = 1; kind <= 2; kind++)
      for (int nb = 0; nb < 2; nb++)
        for (int lag = 1000; lag <= 3000; lag += 2000)
          for (int h = 1; h <= 3; h++) {
            int sil[4], bk[4];
            for (int v = 0; v < 4; v++) {
              g_back = v == 1;
              int e = fj_back(F, g_path[0],
                              v < 2    ? TODAYS_RULE
                              : v == 2 ? OLD_RULE_B
                                       : OLD_RULE_A,
                              nb, kind, lag, kind == 1 ? 8000 : 3000, h, &sil[v], &bk[v]);
              if (e)
                ok = 0;
            }
            g_back = 0;
            if (kind == 1) {
              rev_ck += sil[0] > 0;
              rev_fix += sil[1];
              rev_ba += sil[2] + sil[3];
            } else {
              sb_ck += sil[0] > 0;
              sb_fix += sil[1] > 0;
              sb_b += sil[2] > 0;
              if (sil[1] && !sil[2])
                sb_onlyu++;
              if (sil[1] > sil[2])
                sb_worse++;
            }
            if (sil[0] ? sil[1] >= sil[0] : sil[1] > 0)
              fewer = 0;
            gl[kind - 1] +=
                snprintf(got[kind - 1] + gl[kind - 1], sizeof got[0] - (size_t)gl[kind - 1], "%s%s%d/%d: %d %d %d %d",
                         gl[kind - 1] ? "; " : "", nb ? "+" : "", lag / 1000, h, sil[0], sil[1], sil[2], sil[3]);
          }
    CHECK(
        ok && rev_ck == 10 && !rev_fix && !rev_ba,
        "REV at 1x for 8 s from 1 and 3 s after a far hot cue jump (%s, the slow corner, MASTER TEMPO off), with and without the 4 s kept before it (+), beside 1-3 busy threads: U as checked (the main loop never says the transport plays back) silent in %d of the 12 (all but 3 s after a jump onto the 4 s kept, beside one or two); with the fix, B and A none (silent periods, lag s/threads: U as checked, U, B, A — %s)",
        F->name, rev_ck, got[0]);
    CHECK(
        ok && sb_ck == 12 && !sb_onlyu && fewer,
        "SEARCH back at 4x for 3 s, the same 12 starts: U as checked silent in each (%d); with the fix silent only where B is too (U in %d, B in %d; more periods than B in %d, mostly 1 s after the jump: the 2 s behind that B hurries after a jump and U fills in the background, Q217), and in every run of either kind fewer periods than as checked, none where it had none (%s)",
        sb_ck, sb_fix, sb_b, sb_worse, got[1]);
  }

  printf(
      "[7] QUANTIZE on, and a jump far outside the window (release A65): presses all over a beat, the slow corner\n");
  {
    static const struct {
      const char *what;
      int kind, k, mt, hogs, from, to, presses, most, twice;
    } far[] = {
        /* `far` beats back, from .. to (43 are 20 s), so many presses each; put off for a beat, and two */
        {"RELOOP 22 s back", FJ_RELOOP, 0, 0, 0, 47, 47, 16, 5, 0},
        {"RELOOP 22 s back", FJ_RELOOP, 0, 0, 1, 47, 47, 16, 5, 0},
        {"RELOOP 22 s back", FJ_RELOOP, 0, 1, 0, 47, 47, 16, 5, 0},
        {"RELOOP 22 s back", FJ_RELOOP, 0, 1, 1, 47, 47, 16, 5, 0},
        {"RELOOP 15 s back", FJ_RELOOP, 2, 0, 0, 32, 32, 16, 9, 0},
        {"RELOOP 15 s back", FJ_RELOOP, 2, 0, 1, 32, 32, 16, 9, 0}, /* (24/96 takes 2 to 3 times as long to fetch) */
        {"RELOOP 15 s back", FJ_RELOOP, 2, 1, 0, 32, 32, 16, 9, 0},
        {"RELOOP 15 s back", FJ_RELOOP, 2, 1, 1, 32, 32, 16, 9, 0},
        {"RELOOP 20 to 24 s back, where the window's bottom is", FJ_RELOOP, 0, 0, 1, 43, 51, 4, 14, 0},
        {"RELOOP 20 to 24 s back, where the window's bottom is", FJ_RELOOP, 1, 1, 1, 43, 51, 4, 14, 0},
        {"BEAT JUMP 20 to 24 s back", FJ_BEATS, 0, 0, 0, 43, 51, 4, 14, 0},
        {"BEAT JUMP 30 s back", FJ_BEATS, 0, 1, 1, 64, 64, 16, 5, 0},
        /* (the shadow's own store is kept fresh meanwhile) */
        {"SLIP, a hot cue 15 s back let go", FJ_SLIP, 2, 0, 0, 32, 32, 16, 16, 0},
        {"SLIP, a hot cue 15 s back let go", FJ_SLIP, 2, 1, 1, 32, 32, 16, 16, 6},
        {"a hot cue 10 to 12 s back, just below the window", FJ_CUE, 2, 1, 0, 22, 25, 16, 0, 0},
        {"a hot cue 10 to 12 s back, just below the window", FJ_CUE, 2, 1, 1, 22, 25, 16, 0, 0},
        {"RELOOP 7 s back", FJ_RELOOP, 3, 0, 0, 15, 15, 16, 16, 0}};

    for (int c = 0; c < (int)(sizeof far / sizeof *far); c++) {
      const fj_fmt_t *F = &FMT[far[c].k];
      int n = 0, good = 0, silent = 0, put_off = 0, more = 0, ready = 0;
      for (int b = far[c].from; b <= far[c].to; b++)
        for (int i = 0; i < far[c].presses; i++) {
          fj_wait_t r;
          n++;
          good += fj_press(F, g_path[far[c].k], far[c].mt, far[c].hogs, i * 16 / far[c].presses, far[c].kind,
                           (uint32_t)b, &r);
          silent += r.silent;
          put_off += r.put_off > 0;
          more += r.put_off > 1;
          if (r.ready > ready)
            ready = r.ready;
        }
      CHECK(
          good == n && !silent && more <= far[c].twice && put_off <= far[c].most,
          "%s (%s, MASTER TEMPO %s, %s): %d of %d jumps made, each in its beat, %d periods without sound; enough of it %d ms after the press at the latest; %d put off for a beat, %d for two",
          far[c].what, F->name, far[c].mt ? "on" : "off", far[c].hogs ? "beside a busy thread" : "alone", good, n,
          silent, ready * 256 * 1000 / MDJ_OUT_RATE, put_off, more);
    }
  }
  for (int k = 0; k < 4; k++)
    remove(g_path[k]);
  remove(p22);
  return verdict();
}
