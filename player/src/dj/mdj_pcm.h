/* mdj_pcm.h — the window: the track's decoded sound around the playhead, between the decoder and the clock.
 *
 * A whole track decoded would take 10.6 MB a minute, and the unit has 64 MB of RAM. So a ring holds the frames
 * [base, base+len) of the track, frame f in slot f % cap: 60 s of it at 44.1 and 48 kHz, 11.5 MB at most, and as many
 * bytes at a higher rate (30 s at 96 kHz). 20 s stay behind the playhead, so that a scratch backwards, REV, SLIP's way
 * back and a loop of 32 beats find their sound there.
 *
 * Two threads are at it, and neither waits for the other:
 *   - The audio thread reads, through the functions that mdj_engine.h declares. Once a period it says where the
 *     playhead is (want), which loop's start must stay (pin), where SLIP's track runs on (shadow) and where a waiting
 *     jump goes (next). Where the sound is not there it plays silence, the clock waits, and the window is asked to come
 *     (seek_req).
 *   - The decoder thread calls mdj_pcm_fill_step again and again, and each call does one piece of the work. After a far
 *     jump the window begins anew at the playhead, and is filled in this order: 2 s ahead, 2 s behind, ahead to 4 s,
 *     behind to 20 s, then the rest ahead. While the playhead moves backwards, the side behind comes first.
 * The decoder writes frames into free slots and moves base and len only then. So a reader may see fewer frames than
 * there are, but none that is not there. A compiler barrier is enough for that: the unit has one core, and it keeps its
 * order.
 *
 * Besides the ring there are slots with the sound at the cue points, for jumps out of the window (mdj_pcm_set_cues):
 *   - from the CUE point and from each hot cue on 1 s, from a memory cue on 0.54 s. The jump plays from there at once,
 *     and the window follows;
 *   - before the CUE point and each hot cue 4 s. The decoder copies both parts into the window instead of decoding
 *     there, so a backspin right after the jump has its sound (DECISIONS Q203).
 * Above 48 kHz both are shorter, for the memory (MDJ_PCM_AFTER_S, MDJ_PCM_BEFORE_CAP).
 * Two more slots are for SLIP's track, which runs on elsewhere, and for a jump that waits for its beat
 * (mdj_pcm_next). */
#ifndef MDJ_PCM_H
#define MDJ_PCM_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
/* MDJ_LOAD, MDJ_STORE; before mdj_src.h, whose MDJ_SRC_IO the player makes with them */
#include "../common/mdj_thread.h"
#include "mdj_src.h"
#include "mdj_engine.h"

#ifndef MDJ_PCM_BARRIER
/* (tests/preroll_test.c looks at the window and the slots at each one: are they written in the right order?) */
#define MDJ_PCM_BARRIER() __asm__ __volatile__("" ::: "memory")
#endif
#ifndef MDJ_PCM_PUBLISH_HOOK
/* (tests/preroll_test.c moves a slot's point here, as the main loop can, between its build and its publishing) */
#define MDJ_PCM_PUBLISH_HOOK(p, i) ((void)0)
#endif
#ifndef MDJ_PCM_SET_HOOK
/* (tests/preroll_test.c runs the decoder here, after each store of mdj_pcm_set_cues, as if the main loop were
 * interrupted there) */
#define MDJ_PCM_SET_HOOK(p) ((void)0)
#endif
#define MDJ_PCM_NOPIN      0xffffffffu
#define MDJ_PCM_NCUE       17
/* the sound kept from a cue point on, in frames at 44.1 kHz: 0.544 s, in which the window has followed a far jump. It
 * is as long in time at any rate (mdj_pcm_t.preroll). FINDINGS Addendum 78 §7 */
#define MDJ_PCM_PREROLL    24000
#define MDJ_PCM_BACKCHUNK  8 /* MP3 frames decoded at once behind the playhead, 0.2 s: each time needs a seek */
/* how far the playhead has to move before the decoder calls it a direction: a period at 1x */
#define MDJ_PCM_DIRSTEP    256
/* the seconds kept before the CUE point and each hot cue ... */
#define MDJ_PCM_BEFORE_S   4
/* ... at most this many frames: 4 s at 48 kHz and below, 2 s at 96 kHz, 1 s at 192 kHz (768,000 B, 48 kHz's 4 s) */
#define MDJ_PCM_BEFORE_CAP (4u * 48000u)
/* a big backspin is safe with so many seconds decoded behind the playhead (mdj_pcm_backspin_ready) */
#define MDJ_PCM_READY_S    12
/* the seconds kept from the CUE point and each hot cue on, at 48 kHz and below (192,000 B at most). A far jump then
 * begins with 1 s ahead, and the decoder hurries for a moment only (mdj_decprio.h). DECISIONS Q218 */
#define MDJ_PCM_AFTER_S    1

/* what a fill step did, for the per-frame record (mdj_framerec.h):
 *   IDLE       nothing
 *   FWD        decoded on from the window's top
 *   BACK       decoded a piece below the window
 *   RECENTRE   began the window anew at the playhead, and decoded forward from there
 *   COPY       began it anew at a cue point, with the sound that was kept there
 *   PRE        decoded the part from a cue point on
 *   BEF        decoded a piece of the part before one
 *   BEFWIN     copied that part out of the window
 *   SHADOW     decoded the sound at SLIP's place, or a piece of a waiting jump's */
enum {
  MDJ_PCM_K_IDLE = 0,
  MDJ_PCM_K_FWD = 1,
  MDJ_PCM_K_BACK = 2,
  MDJ_PCM_K_RECENTRE = 3,
  MDJ_PCM_K_COPY = 4,
  MDJ_PCM_K_PRE = 5,
  MDJ_PCM_K_BEF = 6,
  MDJ_PCM_K_BEFWIN = 7,
  MDJ_PCM_K_SHADOW = 8
};

/* a slot: the sound from a point on. valid: bit 0 says that it is there, and the bits above count how often the slot
 * has lost its point or got another */
typedef struct {
  uint32_t start, len;
  volatile int valid;
  int16_t *buf;
} mdj_pcm_cue_t;

typedef struct mdj_pcm {
  int16_t *ring;
  uint32_t cap;
  volatile uint32_t base, len; /* valid frames [base, base+len) */
  /* in frames: how much stays behind, how much is decoded ahead, and how much comes first on both sides (2 s) */
  uint32_t keep_behind, ahead, near;
  /* the order of the fill (mdj_pcm_fill_step): ahead to ahead_lo (4 s), and once begun to ahead_hi (4.5 s), before the
   * rest behind. Backwards, the side behind comes first while less than rev_from (6.7 s) is there. behind_lo (7 s) is
   * the decoder's priority's (mdj_decprio.h) */
  uint32_t ahead_lo, ahead_hi, behind_lo, rev_from;
  /* the decoder's own: where it last saw the playhead go somewhere; whether that was backwards; and whether it is
   * filling behind first for that */
  uint32_t dir_at;
  int rev, rev_run;
  volatile uint32_t want; /* playhead (audio thread -> decoder) */
  volatile uint32_t pin;  /* frames from here on stay: the loop's start. MDJ_PCM_NOPIN: none */
  volatile int seek_req;  /* audio thread: "want is not in the window" */
  volatile int underruns; /* how often the sound was not there (for the record and the log) */
  uint32_t total; /* the track's length in frames. Shorter than the file says, once the decoder has come to its end */
  mdj_src_t *mp3; /* the source (mdj_src.h), of any format; the decoder thread's */
  /* the frame that the source gives next: base+len while it decodes forward, -1 when it was used elsewhere */
  int64_t dec_pos;
  int16_t tmp[MDJ_PCM_BACKCHUNK * 1152 * 2];
  int16_t taps[4 * 2];
  int16_t taps16[16 * 2];
  /* the slots. The last two are SLIP's and the waiting jump's */
  mdj_pcm_cue_t cue[MDJ_PCM_NCUE];
  volatile int cue_gen, cue_done_gen;
  /* a pre-roll's length in frames: 0.544 s of the source at any rate, and MDJ_PCM_PREROLL at least. Set at init */
  uint32_t preroll;
  /* where SLIP's track runs on, or MDJ_PCM_NOPIN. Its slot follows it, so that leaving SLIP plays at once though the
   * window is elsewhere */
  volatile uint32_t shadow;
  /* the frame that a waiting jump goes to, where neither the window nor a cue's slot has its sound (mdj_pcm_next);
   * else 0. The last slot gets it, a piece a step (mdj_pcm_next_step), and has its memory for that long only
   * (mdj_pcm_next_over) */
  volatile uint32_t next;
  /* 1: that slot is not whole yet (the audio side's word, for the decoder's priority: mdj_pcm_urgent) */
  volatile int hurry;
  /* Who writes what of a cue's slot:
   *   - the main loop (mdj_pcm_set_cues): cue_pt, the point, less 8 frames for the taps; cue_prio, its place in the
   *     list, in which order the slots are built (the CUE point, the hot cues, the memory cues; -1: the slot has no
   *     point); cue_bw, 1 for the CUE point and a hot cue, which have a part before the point too. And it takes back
   *     `valid`, and gives a slot its first buffer, a pre-roll long;
   *   - the decoder: a slot's start, len and `valid`, and a buffer of another size (mdj_pcm_aft_size). The audio thread
   *     reads start, len, `valid` and the buffer. For itself the decoder keeps aft_at and aft_n, what the buffer of the
   *     part from the point on holds: its first frame, and how many; bef, the part before the point: the frames [start,
   *     start+len), whole when they come up to `at`, in a buffer for cap of them; and pr_pos, where the source stands
   *     after a piece, so that the next one needs no seek (-1: elsewhere) */
  int8_t cue_prio[MDJ_PCM_NCUE];
  uint8_t cue_bw[MDJ_PCM_NCUE];
  uint32_t cue_pt[MDJ_PCM_NCUE];
  uint32_t aft_at[MDJ_PCM_NCUE], aft_n[MDJ_PCM_NCUE];

  struct {
    int16_t *buf;
    uint32_t cap, start, len, at;
  } bef[MDJ_PCM_NCUE];

  /* how many frames are kept before such a point: MDJ_PCM_BEFORE_S, but MDJ_PCM_BEFORE_CAP at most (0: none) */
  uint32_t before;
  /* ... and from it on: MDJ_PCM_AFTER_S at 48 kHz and below, else as many as a pre-roll has */
  uint32_t after;
  /* the decoder's: how many frames fit into the buffer that it gave a slot. 0: the slot has the main loop's, for a
   * pre-roll */
  uint32_t aft_cap[MDJ_PCM_NCUE];
  /* may the decoder free a slot's buffer? Only while *rt is 1, the audio thread runs in real time (mdj_pcm_aft_size).
   * 0: always, for one thread renders and decodes (the sim, the tests) */
  const volatile int *rt;
  uint32_t ready_behind; /* MDJ_PCM_READY_S in frames, but no more than the window keeps behind */
  int64_t pr_pos;
  uint32_t bef_nomem; /* parts before a point for which there was no memory */
  /* the decoder's, for the record: what its last step did (MDJ_PCM_K_*), how often the window began anew, how often
   * with a cue point's sound, and how many frames were copied in all */
  volatile int kind;
  volatile uint32_t recentres, copies, copied;
} mdj_pcm_t;

#define MDJ_PCM_SHADOW_SLOT (MDJ_PCM_NCUE - 2)
#define MDJ_PCM_NEXT_SLOT   (MDJ_PCM_NCUE - 1)

static inline int mdj_pcm_init(mdj_pcm_t *p, mdj_src_t *mp3, uint32_t seconds, uint32_t behind_seconds) {
  memset(p, 0, sizeof *p);
  p->mp3 = mp3;
  /* the window is so many bytes, not seconds: 60 s x 48 kHz x 4 B = 11.5 MB at most. A 96 kHz source gets 30 s */
  uint32_t cr = mp3->rate > 48000 ? 48000 : mp3->rate;
  p->cap = seconds * cr;
  p->ring = (int16_t *)malloc((size_t)p->cap * 4);
  if (!p->ring)
    return -1;
  p->keep_behind = behind_seconds * cr;
  p->ahead = p->cap - p->keep_behind - mp3->rate;
  p->near = mp3->rate * 2;
  if (p->near > p->ahead)
    p->near = p->ahead;
  if (p->near > p->keep_behind)
    p->near = p->keep_behind;
  p->total = (uint32_t)mp3->total;
  p->pin = MDJ_PCM_NOPIN;
  /* 4, 4.5, 7 and 6.7 s, each at most its side's margin */
  p->ahead_lo = mp3->rate * 4;
  p->ahead_hi = p->ahead_lo + mp3->rate / 2;
  p->behind_lo = mp3->rate * 7;
  p->rev_from = mp3->rate * 20 / 3;
  if (p->ahead_lo > p->ahead)
    p->ahead_lo = p->ahead;
  if (p->ahead_hi > p->ahead)
    p->ahead_hi = p->ahead;
  if (p->behind_lo > p->keep_behind)
    p->behind_lo = p->keep_behind;
  if (p->rev_from > p->keep_behind)
    p->rev_from = p->keep_behind;
  p->base = 0;
  p->len = 0;
  p->want = 0;
  p->seek_req = 1;
  p->dec_pos = 0;
  p->shadow = MDJ_PCM_NOPIN;
  /* (rate <= 192 kHz: mdj_src_open) */
  p->preroll = (uint32_t)((uint64_t)MDJ_PCM_PREROLL * mp3->rate / 44100);
  if (p->preroll < MDJ_PCM_PREROLL)
    p->preroll = MDJ_PCM_PREROLL;
  p->before = mp3->rate * MDJ_PCM_BEFORE_S;
  if (p->before > MDJ_PCM_BEFORE_CAP)
    p->before = MDJ_PCM_BEFORE_CAP;
  p->after = mp3->rate > 48000 ? 0 : mp3->rate * MDJ_PCM_AFTER_S;
  if (p->after < p->preroll)
    p->after = p->preroll;
  p->ready_behind = mp3->rate * MDJ_PCM_READY_S;
  if (p->ready_behind > p->keep_behind)
    p->ready_behind = p->keep_behind;
  for (int i = 0; i < MDJ_PCM_NCUE; i++)
    p->cue_prio[i] = -1;
  p->pr_pos = -1;
  return 0;
}

/* the memory of the ring; and of what is kept at the cue points, when so many `points` of the CUE point and the eight
 * hot cues are set: their two parts, and the pre-roll of every memory cue and of SLIP's place. (Not a waiting jump's:
 * that is there for seconds, and has its room in MDJ_BRIEF_RAM: app_loadjob.h) */
#define MDJ_PCM_POINTS 9

static inline uint64_t mdj_pcm_ram(const mdj_pcm_t *p) {
  return (uint64_t)p->cap * 4;
}

static inline uint64_t mdj_pcm_ram_parts(const mdj_pcm_t *p, int points) {
  return 4 * ((uint64_t)points * (p->before + p->after) + (uint64_t)(MDJ_PCM_NEXT_SLOT - MDJ_PCM_POINTS) * p->preroll);
}

__attribute__((noinline, unused)) static void mdj_pcm_free(mdj_pcm_t *p) {
  free(p->ring);
  p->ring = 0;
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    free(p->cue[i].buf);
    p->cue[i].buf = 0;
    free(p->bef[i].buf);
    p->bef[i].buf = 0;
    p->bef[i].cap = 0;
  }
}

/* Which points have their sound kept: the CUE point, the hot cues, the memory cues, in this order. The first nb of
 * them, the CUE point and the hot cues, have a part before the point too. To be called again whenever one changes. A
 * point that stays keeps its slot and what is built for it, a new one gets a free slot, and one that is named twice
 * (the CUE point on a hot cue) has one slot.
 *
 * Meanwhile the audio thread may read a slot, and the decoder build one. So a slot's new point is written first and its
 * state after it, a generation further, which says that nothing is built. The decoder reads the two the other way
 * round, and says that it has built the slot only when the state is still the one that it read. So a slot that is valid
 * holds what it says, and one whose point moved meanwhile is built again.
 * Called by the main loop, without the deck's lock, for it allocates */
__attribute__((noinline, unused)) static void mdj_pcm_set_cues(mdj_pcm_t *p, const uint32_t *frames, int n, int nb) {
  enum { S = MDJ_PCM_SHADOW_SLOT }; /* (the last two slots are SLIP's and the waiting jump's) */

  uint32_t st[S];
  uint8_t bw[S];
  int8_t at[S];
  uint8_t used[S];
  int m = 0;
  if (n > S)
    n = S;
  for (int k = 0; k < n; k++) {
    uint32_t f = frames[k] > 8 ? frames[k] - 8 : 0;
    int j = 0;
    while (j < m && st[j] != f)
      j++;
    if (j < m) {
      if (k < nb)
        bw[j] = 1;
      continue;
    }
    st[m] = f;
    bw[m] = (uint8_t)(k < nb);
    m++;
  }
  memset(used, 0, sizeof used);
  /* a point that stays, stays in its slot */
  for (int k = 0; k < m; k++) {
    at[k] = -1;
    for (int i = 0; i < S; i++)
      if (!used[i] && p->cue_prio[i] >= 0 && p->cue_pt[i] == st[k]) {
        at[k] = (int8_t)i;
        used[i] = 1;
        break;
      }
  }
  for (int i = 0; i < S; i++) {
    int keep = 0;
    for (int k = 0; k < m; k++)
      if (at[k] == i)
        keep = 1;
    /* a point that is gone: its slot has none */
    if (!keep && p->cue_prio[i] >= 0) {
      p->cue_prio[i] = -1;
      MDJ_PCM_SET_HOOK(p);
      MDJ_PCM_BARRIER();
      p->cue[i].valid = (p->cue[i].valid | 1) + 1;
      MDJ_PCM_SET_HOOK(p);
    }
  }
  /* a new point gets a free slot. There are S, and S points at most */
  for (int k = 0; k < m; k++)
    if (at[k] < 0) {
      int i = 0;
      while (used[i])
        i++;
      at[k] = (int8_t)i;
      used[i] = 1;
      mdj_pcm_cue_t *c = &p->cue[i];
      if (!c->buf)
        c->buf = (int16_t *)malloc((size_t)p->preroll * 4);
      MDJ_PCM_SET_HOOK(p);
      /* the point first, then the state */
      p->cue_pt[i] = st[k];
      MDJ_PCM_SET_HOOK(p);
      MDJ_PCM_BARRIER();
      c->valid = (c->valid | 1) + 1;
      MDJ_PCM_SET_HOOK(p);
    }
  for (int k = 0; k < m; k++) {
    int i = at[k];
    if (p->cue_prio[i] >= 0 && p->cue_bw[i] != bw[k] && p->after != p->preroll) {
      p->cue_bw[i] = bw[k];
      MDJ_PCM_SET_HOOK(p);
      MDJ_PCM_BARRIER();
      /* (the point stays, but it is a hot cue and was none, or the other way round: the part from it on has another
       * size and is built again. Its kind first, then the state, as with the point) */
      p->cue[i].valid = (p->cue[i].valid | 1) + 1;
      MDJ_PCM_SET_HOOK(p);
    }
    p->cue_bw[i] = bw[k];
    MDJ_PCM_SET_HOOK(p);
    MDJ_PCM_BARRIER();
    p->cue_prio[i] = (int8_t)k;
    MDJ_PCM_SET_HOOK(p);
  }
  MDJ_PCM_BARRIER();
  p->cue_gen++;
  MDJ_PCM_SET_HOOK(p);
}

/* the audio side: the 4 taps, frames ip-1..ip+2, out of a slot: 1, and they are at *s; or 0. *s is good for this render
 * only, for the decoder may free the buffer of a slot that was taken back (mdj_pcm_aft_size) */
static inline int mdj_pcm_cue_taps(mdj_pcm_t *p, uint32_t ip, const int16_t **s) {
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    if (!(p->cue[i].valid & 1))
      continue;
    uint32_t st = p->cue[i].start, ln = p->cue[i].len;
    if (ip >= st + 1 && ip + 3 <= st + ln) {
      *s = p->cue[i].buf + (size_t)(ip - 1 - st) * 2;
      return 1;
    }
  }
  return 0;
}

/* the decoder side: does a slot hold frame f and 1152 more, as many as an MP3 frame has? */
static inline int mdj_pcm_cue_covers(const mdj_pcm_t *p, uint32_t f) {
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    if (!(p->cue[i].valid & 1))
      continue;
    uint32_t st = p->cue[i].start, ln = p->cue[i].len;
    if (ln >= 1152 && f >= st && f + 1152 <= st + ln)
      return 1;
  }
  return 0;
}

/* are the frames f..f+n-1 in the window? */
static inline int mdj_pcm_has(const mdj_pcm_t *p, uint32_t f, uint32_t n) {
  uint32_t b = p->base, l = p->len;
  return f >= b && f + n <= b + l;
}

/* for the VINYL lights (DECISIONS Q203): is a big backspin safe? It is when 12 s are decoded behind the playhead
 * (ready_behind; 10 s at 96 kHz and 5 s at 192, where the window keeps no more), or all there is, to the track's start
 * or to that of the active loop (lo; MDJ_PCM_NOPIN: none). Not while the window is asked to come. The main loop asks,
 * without a lock: a hint is enough */
static inline int mdj_pcm_backspin_ready(const mdj_pcm_t *p, uint32_t lo) {
  uint32_t b = p->base, l = p->len, w = p->want;
  if (p->seek_req || !l || w < b || w > b + l)
    return 0;
  return !b || (lo != MDJ_PCM_NOPIN && b <= lo) || w - b >= p->ready_behind;
}

static inline const int16_t *mdj_pcm_frame(const mdj_pcm_t *p, uint32_t f) {
  return p->ring + (size_t)(f % p->cap) * 2;
}

/* does what starts at `start` hold the n frames from `f` on? */
static inline int mdj_pcm_holds_from(uint32_t start, uint32_t len, uint32_t f, uint32_t n) {
  return start <= f && (uint64_t)start + len >= (uint64_t)f + n;
}

/* the audio side: the deck is going to jump to frame `to` (a hot cue, RELOOP or SLIP's way back that waits for its
 * beat: mdj_deck_beat.h; 0: none waits). 1: it can, and play on from there: the window or a cue's slot has half a
 * pre-roll of it, or the last slot enough to begin with. 0: not yet. What the window has of it stays there. Where
 * neither has it (a loop far back, a cue just set) the decoder is asked for it. `lead`: the jump may come so many
 * frames behind `to`, and needs as much from there on.
 * Called after mdj_pcm_hint, which sets the pin anew */
static inline int mdj_pcm_next_inline(mdj_pcm_t *p, uint32_t to, uint32_t lead) {
  const uint32_t from = to > 8 ? to - 8 : 0;                   /* (the taps before it) */
  const uint32_t rest = p->total > from ? p->total - from : 0; /* (near the track's end there is no more than that) */
  const uint32_t whole = rest < p->preroll ? rest : p->preroll;
  const uint32_t half = whole / 2 + lead < whole ? whole / 2 + lead : whole;
  p->next = 0;
  p->hurry = 0;
  if (!to)
    return 0;
  if (mdj_pcm_holds_from(p->base, p->len, from, half)) {
    if (from < p->pin)
      p->pin = from;
    return 1;
  }
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
    const mdj_pcm_cue_t *c = &p->cue[i];
    if ((c->valid & 1) && mdj_pcm_holds_from(c->start, c->len, from, half))
      return 1;
  }
  const mdj_pcm_cue_t *c = &p->cue[MDJ_PCM_NEXT_SLOT];
  const uint32_t have = (c->valid & 1) && c->start == from ? c->len : 0;
  p->next = to;
  p->hurry = have < whole;
  /* to last until the window has followed. (At 192 kHz a seek alone can take longer than a third does) */
  const uint32_t enough = (p->mp3->rate > 96000 ? whole / 4 * 3 : whole / 3) + lead;
  return have >= (enough < whole ? enough : whole);
}

/* is the sound missing that plays now or in a moment? Then the window is asked to come, or a jump is on its way and has
 * not all of its sound. The decoder's priority goes by it (seek_req in mdj_decprio.h): the decoder asks before each
 * step, the main loop once a pass. Read without a lock, a hint */
static inline int mdj_pcm_urgent(const mdj_pcm_t *p) {
  return p->seek_req || p->hurry;
}

/* the audio side: frame f was not there. The clock waits at it */
static inline void mdj_pcm_miss(mdj_pcm_t *p, uint32_t f) {
  p->want = f;
  MDJ_PCM_BARRIER();
  p->seek_req = 1;
  p->underruns++;
}

/* the decoder side: n frames into the ring, from frame f on */
static inline void mdj_pcm_copy_in(mdj_pcm_t *p, uint32_t f, const int16_t *src, uint32_t n) {
  while (n) {
    uint32_t slot = f % p->cap, run = p->cap - slot;
    if (run > n)
      run = n;
    memcpy(p->ring + (size_t)slot * 2, src, (size_t)run * 4);
    f += run;
    src += run * 2;
    n -= run;
  }
}

/* the decoder side: the n frames in tmp go on top of the window. When the ring is full the oldest make room, but none
 * that are to stay (keep_behind, pin). 0: there is no room */
static inline int mdj_pcm_append(mdj_pcm_t *p, uint32_t n) {
  uint32_t b = p->base, l = p->len;
  if (l + n > p->cap) {
    uint32_t w = p->want;
    uint32_t floor = (w > p->keep_behind) ? w - p->keep_behind : 0;
    if (p->pin != MDJ_PCM_NOPIN && p->pin < floor)
      floor = p->pin;
    uint32_t drop = (floor > b) ? floor - b : 0;
    if (drop > l)
      drop = l;
    uint32_t need = l + n - p->cap;
    if (drop < need)
      return 0;
    drop = need;
    p->len = l - drop;
    MDJ_PCM_BARRIER();
    p->base = b + drop;
    MDJ_PCM_BARRIER();
    b += drop;
    l -= drop;
  }
  mdj_pcm_copy_in(p, b + l, p->tmp, n);
  MDJ_PCM_BARRIER();
  p->len = l + n;
  return (int)n;
}
#ifdef MDJ_PCM_DEBUG
void (*mdj_pcm_debug_hook)(uint32_t frame, const int16_t *pcm, uint32_t n, const char *where) = 0;
#define MDJ_PCM_DBG(f, pcm, n, where)               \
  do {                                              \
    if (mdj_pcm_debug_hook)                         \
      mdj_pcm_debug_hook((f), (pcm), (n), (where)); \
  } while (0)
#else
#define MDJ_PCM_DBG(f, pcm, n, where) \
  do {                                \
  } while (0)
#endif
/* the decoder side: n frames of the window out of the ring, from frame f on */
static inline void mdj_pcm_copy_out(const mdj_pcm_t *p, uint32_t f, int16_t *dst, uint32_t n) {
  while (n) {
    uint32_t slot = f % p->cap, run = p->cap - slot;
    if (run > n)
      run = n;
    memcpy(dst, p->ring + (size_t)slot * 2, (size_t)run * 4);
    f += run;
    dst += run * 2;
    n -= run;
  }
}

/* the decoder side: the slot of the CUE point or a hot cue whose sound holds the playhead's taps (frames w-1..w+2) and
 * is whole: both parts are there, built for the point that the slot has now. -1: none. The state is read before the
 * point, for the main loop writes them the other way round: a point that has just moved does not pass */
static inline int mdj_pcm_pre_slot(const mdj_pcm_t *p, uint32_t w) {
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
    if (p->cue_prio[i] < 0 || !p->cue_bw[i])
      continue;
    int v = p->cue[i].valid;
    MDJ_PCM_BARRIER();
    uint32_t s = p->cue_pt[i];
    if (!(v & 1) || p->aft_at[i] != s || p->cue[i].start != s || !p->aft_n[i] || p->bef[i].at != s || !p->bef[i].len ||
        p->bef[i].start + p->bef[i].len != s)
      continue;
    if (w >= p->bef[i].start + 1 && w + 3 <= s + p->aft_n[i] && p->bef[i].len + p->aft_n[i] <= p->cap)
      return i;
  }
  return -1;
}

/* ... and that sound copied into the window, which begins anew with it: emptied first, then filled, then shown. They
 * are the frames that would be decoded there. The fill goes on as after any far jump. DECISIONS Q203 */
static inline uint32_t mdj_pcm_pre_copy(mdj_pcm_t *p, int i) {
  uint32_t lo = p->bef[i].start, n0 = p->bef[i].len, n1 = p->aft_n[i];
  p->len = 0;
  MDJ_PCM_BARRIER();
  p->base = lo;
  MDJ_PCM_BARRIER();
  mdj_pcm_copy_in(p, lo, p->bef[i].buf, n0);
  mdj_pcm_copy_in(p, lo + n0, p->cue[i].buf, n1);
  MDJ_PCM_DBG(lo, p->bef[i].buf, n0, "copy");
  MDJ_PCM_DBG(lo + n0, p->cue[i].buf, n1, "copy");
  MDJ_PCM_BARRIER();
  p->len = n0 + n1;
  p->dec_pos = -1;
  p->pr_pos = -1;
  p->recentres++;
  p->copies++;
  p->copied += n0 + n1;
  p->kind = MDJ_PCM_K_COPY;
  return n0 + n1;
}

/* the decoder side: gives slot i, which must be invalid, a buffer for `need` frames, and says how many of them fit.
 * That is fewer where there is no memory for another buffer: the slot keeps the one that it has.
 *
 * THE OLD BUFFER IS FREED, and the audio thread reads the slots without a lock. It takes no slot that is invalid. But
 * it may have looked at this one a moment before the main loop took it back, and be reading still. While it runs in
 * real time (SCHED_FIFO) that cannot be: the unit has one core, so no other thread of ours runs in the middle of a
 * render, and no render keeps a pointer for the next one. Else it could read freed memory. That is a crash and no wrong
 * sound, for a buffer of 176 to 192 kB is likely a mapping of its own.
 * So on the unit, where `rt` is set (dec_thread in mdj_player.c), no buffer is freed until the audio thread has got
 * SCHED_FIFO. If it is refused, every slot keeps the buffer it has, and the part from a hot cue on is a pre-roll long.
 * Not covered: the kernel may stop a render half way when the real-time threads overload the core (SAFETY D5) */
static inline uint32_t mdj_pcm_aft_size(mdj_pcm_t *p, int i, uint32_t need) {
  uint32_t have = p->aft_cap[i] ? p->aft_cap[i] : p->preroll;
  if (have == need)
    return need;
  int16_t *b = p->rt && MDJ_LOAD(*p->rt) != 1 ? 0 : (int16_t *)malloc((size_t)need * 4);
  if (!b)
    return have < need ? have : need;
  free(p->cue[i].buf);
  p->cue[i].buf = b;
  p->aft_cap[i] = need == p->preroll ? 0 : need;
  return need;
}

/* the decoder side: the sound for the jump that waits (`next`), into the last slot, a piece a step. Each piece can be
 * played as soon as it is there, and a third of a pre-roll is enough to begin with. The whole of it in one step would
 * come too late for one far RELOOP in four. 0: there is nothing to do, or no memory. FINDINGS Addendum 107 §6 */
#define MDJ_PCM_NEXTPIECE (4 * 1152)

static inline int mdj_pcm_next_step(mdj_pcm_t *p) {
  const uint32_t to = p->next, from = to > 8 ? to - 8 : 0;
  mdj_pcm_cue_t *c = &p->cue[MDJ_PCM_NEXT_SLOT];
  if (from >= p->total)
    return 0;
  if (!c->buf)
    c->buf = (int16_t *)malloc((size_t)p->preroll * 4);
  if (!c->buf)
    return 0;
  if (!(c->valid & 1) || c->start != from) {
    c->valid = 0;
    MDJ_PCM_BARRIER();
    c->start = from;
    c->len = 0;
  }
  const uint32_t have = c->len;
  uint32_t n = p->preroll - have;
  if (!n || from + have >= p->total)
    return 0;
  if (n > MDJ_PCM_NEXTPIECE)
    n = MDJ_PCM_NEXTPIECE;
  if (p->pr_pos != (int64_t)from + have)
    mdj_src_seek(p->mp3, from + have);
  n = mdj_src_decode(p->mp3, c->buf + (size_t)have * 2, n);
  p->dec_pos = -1;
  p->pr_pos = (int64_t)from + have + n;
  p->kind = MDJ_PCM_K_SHADOW;
  c->len = have + n;
  MDJ_PCM_BARRIER();
  c->valid = have + n >= 8;
  return n > 0;
}

/* has it begun, and does the source stand where it goes on? */
static inline int mdj_pcm_next_begun(const mdj_pcm_t *p) {
  const mdj_pcm_cue_t *c = &p->cue[MDJ_PCM_NEXT_SLOT];
  return p->next && (c->valid & 1) && p->pr_pos == (int64_t)c->start + c->len;
}

/* does the window have what the playhead reads now: its four taps, or as many of them as the track has? (The audio side
 * writes `want` before it takes back `next`, so they are read in that order here) */
static inline int mdj_pcm_plays_window(const mdj_pcm_t *p) {
  const uint32_t w = p->want, from = w > 1 ? w - 1 : 0;
  const uint32_t end = (uint64_t)w + 3 < p->total ? w + 3 : p->total;
  return from >= end || mdj_pcm_has(p, from, end - from);
}

/* when no jump waits any longer, and the deck plays from the window again, the last slot gives its memory back. Not
 * before: until then the slot is what plays. The rule of mdj_pcm_aft_size holds here too, for the audio thread may be
 * reading there */
static inline void mdj_pcm_next_over(mdj_pcm_t *p) {
  mdj_pcm_cue_t *c = &p->cue[MDJ_PCM_NEXT_SLOT];
  if (!c->buf || (p->rt && MDJ_LOAD(*p->rt) != 1) || !mdj_pcm_plays_window(p))
    return;
  c->valid = 0;
  MDJ_PCM_BARRIER();
  free(c->buf);
  c->buf = 0;
}

/* did the playhead `w` land below the window, on the sound of a slot that ends before the window begins? Then a fill
 * that comes down to the playhead from there may come too late */
static inline int mdj_pcm_apart(const mdj_pcm_t *p, uint32_t w) {
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    const mdj_pcm_cue_t *c = &p->cue[i];
    const uint32_t end = c->start + c->len;
    if ((c->valid & 1) && w >= c->start && w < end && end < p->base + 4)
      return 1;
  }
  return 0;
}

/* One piece of the decoder's work. Above 0: something was done, and there may be more. 0: nothing is left to do, or the
 * stick is gone, and the caller sleeps a little. The order is explained where it is decided, at do_fwd */
static inline int mdj_pcm_fill_step(mdj_pcm_t *p) {
  mdj_src_t *m = p->mp3;
  uint32_t w = p->want;
  int recentred = 0;
#ifdef MDJ_PCM_DEBUG
  static int trace = -1;
  if (trace < 0)
    trace = getenv("MDJ_PCM_TRACE") != 0;
  if (trace)
    fprintf(stderr, "fill_step: want %u seek_req %d base %u len %u dec_pos %lld src.pos %lld\n", w, p->seek_req,
            p->base, p->len, (long long)p->dec_pos, (long long)m->pos);
#endif
  if (p->seek_req) {
    /* the stick is gone: the window keeps what it has, and is asked again later */
    if (m->offline) {
      p->kind = MDJ_PCM_K_IDLE;
      return 0;
    }
    p->seek_req = 0;
    /* `under`: the playhead stands just below the window, or at its first frame, for the taps need the one before as
     * well. A scratch backwards ran out of it. Then the window grows down to the playhead. To begin anew there would be
     * worse: a small window just above it, filled forwards, and the next period runs out of it again, 100 times in a
     * row. But not where a jump has landed on a slot's sound that ends before the window begins, as RELOOP can to a
     * loop 21 to 23 s back. The fill would come down too late, and up to half a second would be silent. FINDINGS
     * Addendum 107 §6 */
    int under = w <= p->base && p->base - w <= p->near && p->len > 0 && !mdj_pcm_apart(p, w);
    /* `over`: the playhead's taps reach above the window's top, by a pre-roll at most, and a slot's sound plays it
     * there. Then the window is filled on from its top. For after a far jump the clock plays the slot's sound, runs
     * ahead of the young window and asks for it each period. To begin anew each time would throw away what was decoded
     * and pay another seek: with a dear one (FLAC 24/96, 24/192) the decoder would never catch up, and the slot's sound
     * would end in silence. The slot has to hold 1152 frames more than the playhead's: then the track goes on above the
     * top. FINDINGS Addendum 78 §6 */
    uint32_t t0 = p->base + p->len;
    int over = p->len > 0 && w + 4 > t0 && (w < t0 || w - t0 <= p->preroll) && mdj_pcm_cue_covers(p, w);
    if (!under && !over && !(w >= p->base + 4 && w + 4 <= t0)) {
      /* begin anew: at the CUE point or a hot cue with the sound that is kept there, elsewhere forwards from just
       * before the playhead (the taps) */
      int ci = mdj_pcm_pre_slot(p, w);
      if (ci >= 0)
        return (int)mdj_pcm_pre_copy(p, ci);
      uint32_t from = w > 8 ? w - 8 : 0;
      mdj_src_seek(m, from);
      p->dec_pos = from;
      p->pr_pos = -1;
      p->len = 0;
      MDJ_PCM_BARRIER();
      p->base = from;
      MDJ_PCM_BARRIER();
      p->recentres++;
      recentred = 1;
    }
  }
  uint32_t b = p->base, l = p->len;
  uint32_t top = b + l;
  uint32_t ahead_now = top > w ? top - w : 0, behind_now = (w > b && w <= top) ? w - b : 0;
  uint32_t floor = (w > p->keep_behind) ? w - p->keep_behind : 0;
  /* The order of the fill:
   *   1. 2 s ahead, so that the sound goes on;
   *   2. 2 s behind, so that a scratch back right after a cue has its sound;
   *   3. ahead to 4 s;
   *   4. behind to 20 s, or to the track's start. A backspin seconds after a jump needs it;
   *   5. the rest ahead, up to 39 s.
   * When 3 falls short while 4 is under way, it is filled up to 4.5 s in one go. For each change of side costs a seek,
   * and with an MP3 that is three frames decoded for nothing. Backwards the order is another (below). A jump within the
   * window throws nothing away. DECISIONS Q185 */
  /* how far down it is filled: as much as stays behind the playhead, or to the loop's start where that is further
   * down */
  uint32_t lowest = floor;
  if (p->pin != MDJ_PCM_NOPIN && p->pin < lowest)
    lowest = p->pin;
  /* ... or to the playhead itself, where it stands at the window's bottom or below */
  if (w <= b && lowest >= b && w > 8)
    lowest = w - 8;
  /* ... for which a full window gives up its newest frames: they are in the same slots */
  if (w <= b && b - w <= p->near && l + MDJ_PCM_BACKCHUNK * 1152 > p->cap) {
    l = p->cap - MDJ_PCM_BACKCHUNK * 1152;
    p->len = l;
    MDJ_PCM_BARRIER();
    top = b + l;
  }
  /* Is the playhead moving backwards (a scratch, a backspin, REV)? The decoder sees it in `want`, and asks nothing more
   * of the audio thread. MDJ_PCM_DIRSTEP frames back count as backwards, unless it is more than `near`: that is a jump.
   * As many forwards end it. While it moves backwards with less than rev_from (6.7 s) behind it, the side behind comes
   * before 3, and goes on to the whole of 4. A full window gives up its newest frames for that. And from 2 s behind on
   * it is filled by whole pieces only: a seek for each period's few frames would be dear */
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
  /* (more than ahead_lo stays ahead. Less than keep_behind lies behind, and `ahead` is cap - keep_behind - rate, twice
   * ahead_lo at least: so all of `ahead` stays, but for the 1216 frames that a piece is longer than rate at 8 kHz) */
  if (rev_fill && whole && l + MDJ_PCM_BACKCHUNK * 1152 > p->cap) {
    l = p->cap - MDJ_PCM_BACKCHUNK * 1152;
    p->len = l;
    MDJ_PCM_BARRIER();
    top = b + l;
    ahead_now = top - w;
  }
  // clang-format off: it takes the first `<` and the `>` for the brackets of a C++ template
  int fwd_ok = top<p->total, back_ok = b>lowest && l+MDJ_PCM_BACKCHUNK*1152<=p->cap, back_go = back_ok && (whole||!p->rev);
  // clang-format on
  /* 1: forwards from the top. 0: a piece below the bottom. -1: neither. The first line that fits decides: the playhead
   * is at the bottom or below it; 1; 2; backwards; 3; 4; 5; and what is left below, down to a loop's start */
  int do_fwd = (w <= b && back_ok)                                                                ? 0
               : (ahead_now < p->near && fwd_ok)                                                  ? 1
               : (behind_now < p->near && back_ok)                                                ? 0
               : (rev_fill && back_go)                                                            ? 0
               : (ahead_now < (p->dec_pos == (int64_t)top ? p->ahead_hi : p->ahead_lo) && fwd_ok) ? 1
               : (b > floor && back_go)                                                           ? 0
               : (ahead_now < p->ahead && fwd_ok)                                                 ? 1
               : back_go                                                                          ? 0
                                                                                                  : -1;
  /* the sound for a jump that waits, once the playhead has 2 s ahead; and once begun, while it still has 1 s. (To go
   * back to the window for each piece would cost two seeks a piece: 146 ms with FLAC 24/96, where three or four are
   * needed) */
  if (ahead_now >= (mdj_pcm_next_begun(p) ? p->near / 2 : p->near) || !fwd_ok) {
    if (!p->next)
      mdj_pcm_next_over(p);
    else if (mdj_pcm_next_step(p))
      /* (0 while the stick is gone: the caller sleeps) */
      return m->io_error ? 0 : 1;
  }
  /* the sound at SLIP's place, once the playhead has its 2 s on both sides, and where the window does not have it. That
   * place runs on at 1x, so its slot is decoded anew when less than half of it is left: 21 MP3 frames about every 0.3
   * s, for as long as SLIP runs far from the playhead */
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
          p->pr_pos = -1;
          p->kind = MDJ_PCM_K_SHADOW;
          c->len = n;
          MDJ_PCM_BARRIER();
          c->valid = n >= 8;
          /* (0 while the stick is gone: the caller sleeps) */
          return m->io_error ? 0 : 1;
        }
      }
    }
  }
  if (do_fwd == 1) { /* forwards */
    if (p->dec_pos != top) {
      mdj_src_seek(m, top);
      p->dec_pos = top;
    }
    p->pr_pos = -1;
    p->kind = recentred ? MDJ_PCM_K_RECENTRE : MDJ_PCM_K_FWD;
    /* (a read that failed is not the track's end: the next step tries again) */
    uint32_t n = mdj_src_decode(m, p->tmp, 1152);
    if (!n) {
      if (!m->io_error)
        p->total = (uint32_t)m->pos;
      return 0;
    }
    MDJ_PCM_DBG(top, p->tmp, n, "forward");
    if (!mdj_pcm_append(p, n))
      return 0;
    p->dec_pos += n;
    return (int)n;
  }
  if (do_fwd == 0) { /* a piece below the bottom */
    uint32_t chunk = MDJ_PCM_BACKCHUNK * 1152;
    if (chunk > b - lowest)
      chunk = b - lowest;
    uint32_t from = b - chunk;
    if (!chunk)
      return 0;
    mdj_src_seek(m, from);
    p->pr_pos = -1;
    p->kind = MDJ_PCM_K_BACK;
    uint32_t n = mdj_src_decode(m, p->tmp, chunk);
    if (n != chunk)
      return 0;
    MDJ_PCM_DBG(from, p->tmp, n, "backfill");
    mdj_pcm_copy_in(p, from, p->tmp, n);
    MDJ_PCM_BARRIER();
    p->base = from;
    MDJ_PCM_BARRIER();
    p->len = l + n;
    p->dec_pos = -1;
    return (int)n;
  }
  /* The window needs nothing: the sound at the cue points, one piece a step, in the list's order:
   *   a. the part from each point on: a seek, and 21 MP3 frames for 0.54 s or 39 for 1 s;
   *   b. then the part before the CUE point and each hot cue. It is copied out of the window where that has it, else
   *      decoded a pre-roll's length a step, without a seek unless the source was used for something else;
   *   c. the parts before a point that no point needs are freed.
   * A part before a point that cannot be kept, for lack of memory or because a damaged place comes out short, is given
   * up until the point changes. To try it again at every step would keep the decoder at work for ever */
  if (p->cue_done_gen != p->cue_gen) {
    int gen = p->cue_gen, bi = -1, bk = MDJ_PCM_NCUE;
    /* (a slot without a point gets its small buffer back before anything is built: the memory is for those that need
     * it. SAFETY D4) */
    for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++)
      if (p->aft_cap[i] && p->cue_prio[i] < 0 && !(p->cue[i].valid & 1))
        mdj_pcm_aft_size(p, i, p->preroll);
    for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
      int k = p->cue_prio[i];
      if (k < 0 || (p->cue[i].valid & 1) || !p->cue[i].buf)
        continue;
      if (k < bk) {
        bk = k;
        bi = i;
      }
    }
    if (bi >= 0) {
      /* a. The state is read first, then the point (mdj_pcm_set_cues) */
      mdj_pcm_cue_t *c = &p->cue[bi];
      int v = c->valid;
      MDJ_PCM_BARRIER();
      uint32_t st = p->cue_pt[bi];
      /* (a statement of its own: it may change c->buf, which is read after it) */
      p->aft_n[bi] = 0;
      uint32_t k = mdj_pcm_aft_size(p, bi, p->cue_bw[bi] ? p->after : p->preroll);
      mdj_src_seek(m, st);
      uint32_t n = mdj_src_decode(m, c->buf, k);
      p->dec_pos = -1;
      p->pr_pos = -1;
      p->kind = MDJ_PCM_K_PRE;
      /* the stick is gone: not built, tried again when reads work again */
      if (m->io_error)
        return 0;
      MDJ_PCM_DBG(st, c->buf, n, "preroll");
      /* (at the very end of a track: nothing to cache) */
      if (n < 8)
        n = 0;
      p->aft_at[bi] = st;
      p->aft_n[bi] = n;
      c->start = st;
      c->len = n;
      MDJ_PCM_BARRIER();
      MDJ_PCM_PUBLISH_HOOK(p, bi);
      /* (that fails when the slot's point changed meanwhile: it is built again) */
      __atomic_compare_exchange_n(&c->valid, &v, v | 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
      return 1;
    }
    /* b */
    if (p->before)
      for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
        int k = p->cue_prio[i];
        if (k < 0 || !p->cue_bw[i] || k >= bk)
          continue;
        int v = p->cue[i].valid;
        MDJ_PCM_BARRIER();
        uint32_t s = p->cue_pt[i];
        /* (first the part from the point on, for the point that the slot has now) */
        if (!(v & 1) || p->aft_at[i] != s || p->cue[i].start != s)
          continue;
        /* (a point past the end: nothing before it is kept) */
        uint32_t lo = s > p->before ? s - p->before : 0;
        if (s > p->total)
          lo = s;
        /* the point is at the track's start: there is nothing before it */
        if (lo == s) {
          p->bef[i].at = s;
          p->bef[i].start = s;
          p->bef[i].len = 0;
          continue;
        }
        /* given up for this point, or whole */
        if (p->bef[i].at == s && (p->bef[i].start == s || (p->bef[i].start == lo && p->bef[i].len == s - lo)))
          continue;
        bk = k;
        bi = i;
      }
    if (bi >= 0) {
      uint32_t s = p->cue_pt[bi], lo = s > p->before ? s - p->before : 0;
      if (s > p->total)
        lo = s;
      uint32_t need = s - lo;
      if (p->bef[bi].at != s || p->bef[bi].start != lo || p->bef[bi].start + p->bef[bi].len > s) {
        p->bef[bi].at = s;
        p->bef[bi].start = lo;
        p->bef[bi].len = 0;
      }
      if (p->bef[bi].cap < need) {
        free(p->bef[bi].buf);
        p->bef[bi].buf = (int16_t *)malloc((size_t)need * 4);
        p->bef[bi].cap = p->bef[bi].buf ? need : 0;
        /* no memory: given up for this point. A jump to it decodes, as to any other place */
        if (!p->bef[bi].buf) {
          p->bef[bi].start = s;
          p->bef[bi].len = 0;
          p->bef_nomem++;
          return 1;
        }
      }
      uint32_t f = lo + p->bef[bi].len, k = s - f, b0 = p->base, l0 = p->len;
      /* the window has it */
      if (l0 && lo >= b0 && s <= b0 + l0) {
        mdj_pcm_copy_out(p, f, p->bef[bi].buf + (size_t)p->bef[bi].len * 2, k);
        p->bef[bi].len += k;
        p->copied += k;
        p->kind = MDJ_PCM_K_BEFWIN;
        return 1;
      }
      if (k > p->preroll)
        k = p->preroll;
      if (p->pr_pos != (int64_t)f)
        mdj_src_seek(m, f);
      uint32_t n = mdj_src_decode(m, p->bef[bi].buf + (size_t)p->bef[bi].len * 2, k);
      p->dec_pos = -1;
      p->kind = MDJ_PCM_K_BEF;
      /* the stick is gone: tried again when reads work again */
      if (m->io_error) {
        p->pr_pos = -1;
        return 0;
      }
      MDJ_PCM_DBG(f, p->bef[bi].buf + (size_t)p->bef[bi].len * 2, n, "before");
      /* (a damaged place: given up) */
      if (n != k) {
        p->pr_pos = -1;
        free(p->bef[bi].buf);
        p->bef[bi].buf = 0;
        p->bef[bi].cap = 0;
        p->bef[bi].start = s;
        p->bef[bi].len = 0;
        return 1;
      }
      p->bef[bi].len += n;
      p->pr_pos = (int64_t)f + n;
      return 1;
    }
    /* c. (None is being built here, so an empty one is not needed either: its point has moved to the track's start) */
    for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++)
      if (p->bef[i].buf && (p->cue_prio[i] < 0 || !p->cue_bw[i] || !p->bef[i].len)) {
        free(p->bef[i].buf);
        p->bef[i].buf = 0;
        p->bef[i].cap = p->bef[i].len = 0;
        p->bef[i].at = MDJ_PCM_NOPIN;
      }
    p->cue_done_gen = gen;
  }
  p->kind = MDJ_PCM_K_IDLE;
  return 0;
}

/* the 4 taps: frames ip-1..ip+2 in one piece at *s, copied together where the ring ends between them. 0: they are not
 * there */
static inline int mdj_pcm_taps_inline(mdj_pcm_t *p, uint32_t ip, const int16_t **s) {
  if (ip < 1)
    return 0;
  if (!mdj_pcm_has(p, ip - 1, 4)) { /* not in the ring: has a slot got them? */
    /* play from there, and ask the window to come */
    if (mdj_pcm_cue_taps(p, ip, s)) {
      if (!p->seek_req) {
        p->want = ip;
        MDJ_PCM_BARRIER();
        p->seek_req = 1;
      }
      return 1;
    }
    return 0;
  }
  uint32_t slot = (ip - 1) % p->cap;
  if (slot + 4 <= p->cap) {
    *s = p->ring + (size_t)slot * 2;
    return 1;
  }
  for (int i = 0; i < 4; i++) {
    const int16_t *f = mdj_pcm_frame(p, ip - 1 + i);
    p->taps[i * 2] = f[0];
    p->taps[i * 2 + 1] = f[1];
  }
  *s = p->taps;
  return 1;
}

/* the 16 taps: frames ip-7..ip+8. 0: they are not all in the ring, and the engine takes the 4 taps, which a slot can
 * have as well */
static inline int mdj_pcm_taps16_inline(mdj_pcm_t *p, uint32_t ip, const int16_t **s) {
  if (ip < 8)
    return 0;
  uint32_t f0 = ip - 7;
  if (!mdj_pcm_has(p, f0, 16))
    return 0;
  uint32_t slot = f0 % p->cap;
  if (slot + 16 <= p->cap) {
    *s = p->ring + (size_t)slot * 2;
    return 1;
  }
  for (int i = 0; i < 16; i++) {
    const int16_t *f = mdj_pcm_frame(p, f0 + i);
    p->taps16[i * 2] = f[0];
    p->taps16[i * 2 + 1] = f[1];
  }
  *s = p->taps16;
  return 1;
}

/* one look for many frames (mdj_clock_render): *s has the frames ip..ip+k-1 in one piece, k <= n, up to the window's
 * top or the ring's end. 0: ip is not in the window */
static inline uint32_t mdj_pcm_span_inline(mdj_pcm_t *p, uint32_t ip, uint32_t n, const int16_t **s) {
  uint32_t b = p->base, l = p->len;
  if (ip < b || ip >= b + l)
    return 0;
  uint32_t k = b + l - ip;
  if (k > n)
    k = n;
  uint32_t slot = ip % p->cap;
  if (slot + k > p->cap)
    k = p->cap - slot;
  *s = p->ring + (size_t)slot * 2;
  return k;
}

/* the same for a clock at exactly 1.0 on a whole frame, where each frame out is a frame of the track. Each is taken
 * from where the 4 taps would find it: the ring while it has all four, else the first slot that has them. The run ends
 * where they would find another place: at the window's top, at the end of the ring or of the slot, or where the window
 * begins, or a slot that comes earlier. From a slot, the window is asked to come, as with the taps. 0: the frame is not
 * there. *s is good for this render only (mdj_pcm_cue_taps) */
static inline uint32_t mdj_pcm_span1_inline(mdj_pcm_t *p, uint32_t ip, uint32_t n, const int16_t **s) {
  if (ip < 1)
    return 0;
  uint32_t b = p->base, l = p->len;
  if (ip >= b + 1 && ip + 3 <= b + l) {
    uint32_t k = b + l - 2 - ip;
    if (k > n)
      k = n;
    uint32_t slot = ip % p->cap;
    if (slot + k > p->cap)
      k = p->cap - slot;
    *s = p->ring + (size_t)slot * 2;
    return k;
  }
  for (int i = 0; i < MDJ_PCM_NCUE; i++) {
    if (!(p->cue[i].valid & 1))
      continue;
    uint32_t st = p->cue[i].start, ln = p->cue[i].len;
    if (ip >= st + 1 && ip + 3 <= st + ln) {
      uint32_t k = st + ln - 2 - ip;
      if (k > n)
        k = n;
      /* (from its frame b+1 on, the ring has them) */
      if (ip <= b && l >= 4 && b + 1 - ip < k)
        k = b + 1 - ip;
      /* (from its frame sj+1 on, a slot that comes earlier has them) */
      for (int j = 0; j < i; j++) {
        uint32_t sj = p->cue[j].start;
        if ((p->cue[j].valid & 1) && ip < sj + 1 && p->cue[j].len >= 4 && sj + 1 - ip < k)
          k = sj + 1 - ip;
      }
      *s = p->cue[i].buf + (size_t)(ip - st) * 2;
      if (!p->seek_req) {
        p->want = ip;
        MDJ_PCM_BARRIER();
        p->seek_req = 1;
      }
      return k;
    }
  }
  return 0;
}

/* for the silent stop (mdj_engine.h): the lowest frame whose 4 taps the window has, when it has those of ip; else 0. 0
 * too where the window begins with the track, for there the clock stops at the first frame by itself */
static inline uint32_t mdj_pcm_floor_inline(const mdj_pcm_t *p, uint32_t ip) {
  uint32_t b = p->base, l = p->len;
  return b && ip >= b + 1 && ip + 3 <= b + l ? b + 1 : 0;
}

/* what mdj_engine.h declares. Each is there once in a program: one of its files includes mdj_pcm.h, or
 * MDJ_PCM_NO_ENGINE_GLUE is set */
#ifndef MDJ_PCM_NO_ENGINE_GLUE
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
  /* a deck that stands outside the window brings the window to itself: after CUE jumps back, PLAY finds its sound */
  if (!p->seek_req && !mdj_pcm_has(p, want, 1)) {
    MDJ_PCM_BARRIER();
    p->seek_req = 1;
  }
}

void mdj_pcm_shadow(struct mdj_pcm *w, uint32_t shadow) {
  ((mdj_pcm_t *)w)->shadow = shadow;
}

int mdj_pcm_next(struct mdj_pcm *w, uint32_t to, uint32_t lead) {
  return mdj_pcm_next_inline((mdj_pcm_t *)w, to, lead);
}

uint32_t mdj_pcm_span(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  return mdj_pcm_span_inline((mdj_pcm_t *)w, ip, n, s);
}

uint32_t mdj_pcm_span1(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  return mdj_pcm_span1_inline((mdj_pcm_t *)w, ip, n, s);
}

uint32_t mdj_pcm_floor(struct mdj_pcm *w, uint32_t ip) {
  return mdj_pcm_floor_inline((mdj_pcm_t *)w, ip);
}

int mdj_pcm_holds(struct mdj_pcm *w, uint32_t f, uint32_t n) {
  return mdj_pcm_has((mdj_pcm_t *)w, f, n);
}
#endif
#endif
