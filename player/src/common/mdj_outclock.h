/* mdj_outclock.h — the output clock: which frame of the source is heard now, and how long a change made now takes to be
 * heard.
 *
 * BEAT SYNC places our beat packets, and our deck's phase, by what is heard. Between the deck's playhead and the DAC
 * sits the ALSA buffer, and that is no constant. The audio thread renders a period and then waits in the write until a
 * period of room is free: so one rendered period waits in its hands, on top of a full buffer. Whoever looks at any
 * moment finds between `periods` and `periods + 1` of them. Taken for (periods - 1/2), that would be one period too few
 * on average: 5.8 ms at 256 frames. Between two MDJs it cancels, against a CDJ it does not.
 *
 * So the audio thread says where the DAC is:
 *   - It records each period it has rendered, the last MDJ_OC_BLOCKS of them: the position heard before it, the rate
 *     (source frames per output frame, Q16, 0 while holding), its length, the loop it played in, and its deck. The deck
 *     is a generation number, so that a load is not taken for a jump.
 *   - A rewind (audio_rewind) takes the frames it gave back off the newest periods.
 *   - After each write, DELAY (after HWSYNC) says how many frames are queued ahead of the DAC. That far back in the
 *     history stands the source frame at the DAC. It is published in a seqlock, with the time, the depth of the queue,
 *     and what waits in the thread's hands.
 *   - With it go the next two jumps behind the DAC: where in the queue they stand, and the position and the deck after
 *     each. A hot cue or a load is queued periods before it is heard, and the DAC can reach it before the next
 *     publication.
 *   - With it go the frames the DAC has played, and the number of the run they are counted in. A new run begins where
 *     the DAC may have stopped: at an xrun or a reopen. The main loop measures the kernel's clock with them
 *     (mdj_tclk.h).
 *   - After an xrun or a reopen it claims nothing until the DAC has surely started again.
 * The main loop goes on from the last publication to its own moment, at the rate and through those jumps (mdj_oc_dac).
 * It also asks how long a change made now takes to be heard (mdj_oc_lead): what is queued, and the period in the
 * thread's hands.
 *
 * A period in which the loop wrapped is placed by its start and its rate, and a position past the loop's end is folded
 * back into the loop. The sim has no ALSA. It publishes in the same way from its render loop, with a full buffer of the
 * unit's default size. What the DAC adds behind the buffer (a FIFO, the converter's filter) is not in DELAY:
 * docs/BRINGUP.md §6b measures it against a CDJ, and the setting sync_trim_us takes it off.
 *
 * No allocation, no system call. The audio thread calls the functions that record, the main loop those that read.
 * tests/outclock_test.c; FINDINGS Addendum 55 */
#ifndef MDJ_OUTCLOCK_H
#define MDJ_OUTCLOCK_H
#include <stdint.h>
#include <string.h>
#include "mdj_thread.h" /* MDJ_LOAD, MDJ_STORE */

#define MDJ_OC_BLOCKS   64     /* more periods than the largest buffer holds (16) plus the one in hand */
#define MDJ_OC_FRESH_US 100000 /* a publication older than this is not used (the audio thread has stopped writing) */

typedef struct {
  uint32_t h0, n, ls, le, gen;
  int32_t sf;
  int loop;
} mdj_oc_blk_t;

typedef struct {
  /* the audio thread's own; hold: periods still to write before claiming anything */
  mdj_oc_blk_t b[MDJ_OC_BLOCKS];
  uint32_t head, count, hold;
  /* ... too: the frames written, less those a rewind gave back; the run of the count (mdj_oc_reset) */
  uint32_t wrote, run;
  /* published: written by the audio thread (or the sim), read by the main loop */
  uint32_t seq, t_lo, t_hi, pos, sf, q, pend, gen, ok;
  /* ... and the next two jumps: frames from the DAC, the position, rate and generation after it */
  uint32_t jd[2], jp[2], jsf[2], jg[2];
  uint32_t played, prun; /* ... and the frames the DAC has played, and in which run (mdj_oc_played) */
} mdj_oc_t;

#define MDJ_OC_ACQ(x)    __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define MDJ_OC_REL(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)

/* a jump that is queued behind the DAC: so many output frames from it, and the position, the generation and the rate
 * after it */
typedef struct {
  uint32_t d, p, g;
  int32_t sf;
} mdj_oc_jump_t;

__attribute__((noinline, unused)) static void mdj_oc_publish(mdj_oc_t *c, int64_t t_us, uint32_t pos, int32_t sf,
                                                             int64_t q, uint32_t pend, uint32_t gen, int ok,
                                                             const mdj_oc_jump_t *j);

/* the history does not describe the queue any longer: an xrun emptied it, or the PCM was reopened. Start again, and
 * claim nothing until `hold` periods are written. (The DAC starts at the start threshold, a period short of the buffer,
 * so `periods` periods are surely past it) */
__attribute__((noinline, unused)) static void mdj_oc_reset(mdj_oc_t *c, uint32_t hold) {
  c->head = 0;
  c->count = 0;
  c->hold = hold;
  c->run++;
  mdj_oc_publish(c, 0, 0, 0, 0, 0, 0, 0, 0);
}

/* a period rendered and written: h0 = the deck's heard position before it, sf = its rate (source frames per output
 * frame, Q16, signed; 0 while the deck holds or there is none), n = the frames written, the loop it played in, the
 * deck's generation */
static inline void mdj_oc_block(mdj_oc_t *c, uint32_t h0, int32_t sf, uint32_t n, int loop, uint32_t ls, uint32_t le,
                                uint32_t gen) {
  if (!n)
    return;
  c->wrote += n;
  mdj_oc_blk_t *b = &c->b[c->head];
  b->h0 = h0;
  b->sf = sf;
  b->n = n;
  b->loop = loop && le > ls;
  b->ls = ls;
  b->le = le;
  b->gen = gen;
  c->head = (c->head + 1) % MDJ_OC_BLOCKS;
  if (c->count < MDJ_OC_BLOCKS)
    c->count++;
}

/* a rewind gave back `frames` from the end of the queue: they come off the newest periods */
static inline void mdj_oc_rewound(mdj_oc_t *c, uint32_t frames) {
  c->wrote -= frames;
  while (frames && c->count) {
    mdj_oc_blk_t *b = &c->b[(c->head + MDJ_OC_BLOCKS - 1) % MDJ_OC_BLOCKS];
    if (b->n > frames) {
      b->n -= frames;
      frames = 0;
    } else {
      frames -= b->n;
      c->head = (c->head + MDJ_OC_BLOCKS - 1) % MDJ_OC_BLOCKS;
      c->count--;
    }
  }
}

/* the position at offset `off` of a period (a wrap inside it folded back into its loop) */
static inline uint32_t mdj_oc_at(const mdj_oc_blk_t *b, int64_t off) {
  int64_t p = (int64_t)b->h0 + ((off * (int64_t)b->sf) >> 16);
  if (b->loop && p >= (int64_t)b->le)
    p = b->ls + (p - b->ls) % (b->le - b->ls);
  if (p < 0)
    p = 0;
  if (p > 0xffffffffll)
    p = 0xffffffffll;
  return (uint32_t)p;
}

/* the period `back` output frames before the end of what was written, and the offset in it; -1 when the history does
 * not reach that far */
static inline int mdj_oc_find(const mdj_oc_t *c, int64_t back, int64_t *off) {
  if (back < 0)
    back = 0;
  for (uint32_t k = 0; k < c->count; k++) {
    const mdj_oc_blk_t *b = &c->b[(c->head + MDJ_OC_BLOCKS - 1 - k) % MDJ_OC_BLOCKS];
    if (back <= (int64_t)b->n) {
      *off = (int64_t)b->n - back;
      return (int)k;
    }
    back -= b->n;
  }
  return -1;
}

__attribute__((noinline, unused)) static void mdj_oc_publish(mdj_oc_t *c, int64_t t_us, uint32_t pos, int32_t sf,
                                                             int64_t q, uint32_t pend, uint32_t gen, int ok,
                                                             const mdj_oc_jump_t *j) {
  if (q < 0)
    q = 0;
  if (q > 0x7fffffff)
    q = 0x7fffffff;
  uint32_t s = MDJ_LOAD(c->seq);
  /* odd: being written (each release store below orders this one before it) */
  MDJ_STORE(c->seq, s + 1);
  MDJ_OC_REL(c->t_lo, (uint32_t)(uint64_t)t_us);
  MDJ_OC_REL(c->t_hi, (uint32_t)((uint64_t)t_us >> 32));
  MDJ_OC_REL(c->pos, pos);
  MDJ_OC_REL(c->sf, (uint32_t)sf);
  MDJ_OC_REL(c->q, (uint32_t)q);
  MDJ_OC_REL(c->pend, pend);
  MDJ_OC_REL(c->gen, gen);
  MDJ_OC_REL(c->ok, (uint32_t)ok);
  for (int i = 0; i < 2; i++) {
    MDJ_OC_REL(c->jd[i], j ? j[i].d : 0);
    MDJ_OC_REL(c->jp[i], j ? j[i].p : 0);
    MDJ_OC_REL(c->jsf[i], j ? (uint32_t)j[i].sf : 0);
    MDJ_OC_REL(c->jg[i], j ? j[i].g : 0);
  }
  MDJ_OC_REL(c->played, c->wrote - (uint32_t)q);
  MDJ_OC_REL(c->prun, c->run);
  MDJ_OC_REL(c->seq, s + 2);
}

/* after a write: q = the frames queued ahead of the DAC (DELAY), pend = the frames the writer will hold before its next
 * write lands behind them (the device: the period it renders next; the sim: 0), t_us = when (the caller's monotonic
 * clock). The position at the DAC, and from there forward through the queue the first two places where the next period
 * does not continue the last: a jump or a load (more than 2 frames off, or another deck), or the deck starting,
 * stopping or turning round (a tempo change is not one) */
static inline void mdj_oc_written(mdj_oc_t *c, int64_t q, uint32_t pend, int64_t t_us) {
  if (c->hold) {
    c->hold--;
    mdj_oc_publish(c, t_us, 0, 0, q, pend, 0, 0, 0);
    return;
  }
  int64_t off = 0;
  int k = mdj_oc_find(c, q, &off);
  if (k < 0) {
    mdj_oc_publish(c, t_us, 0, 0, q, pend, 0, 0, 0);
    return;
  }
  const mdj_oc_blk_t *b = &c->b[(c->head + MDJ_OC_BLOCKS - 1 - (uint32_t)k) % MDJ_OC_BLOCKS];
  mdj_oc_jump_t j[2];
  memset(j, 0, sizeof j);
  int nj = 0;
  int64_t dist = (int64_t)b->n - off;
  for (int i = k; i > 0 && nj < 2; i--) {
    const mdj_oc_blk_t *x = &c->b[(c->head + MDJ_OC_BLOCKS - 1 - (uint32_t)i) % MDJ_OC_BLOCKS],
                       *y = &c->b[(c->head + MDJ_OC_BLOCKS - (uint32_t)i) % MDJ_OC_BLOCKS];
    int64_t e = (int64_t)mdj_oc_at(x, x->n) - (int64_t)y->h0;
    if (e < 0)
      e = -e;
    if (e > 2 || x->gen != y->gen || (x->sf > 0) != (y->sf > 0) || (x->sf < 0) != (y->sf < 0)) {
      j[nj].d = (uint32_t)(dist > 0 ? dist : 0);
      j[nj].p = y->h0;
      j[nj].sf = y->sf;
      j[nj].g = y->gen;
      nj++;
    }
    dist += y->n;
  }
  mdj_oc_publish(c, t_us, mdj_oc_at(b, off), b->sf, q, pend, b->gen, 1, j);
}

/* the last publication, whole (a copy torn by a write in progress is retried) */
typedef struct {
  int64_t t;
  uint32_t pos, q, pend, gen;
  int32_t sf;
  int ok;
  mdj_oc_jump_t j[2];
} mdj_oc_snap_t;

static inline int mdj_oc_read(const mdj_oc_t *c, mdj_oc_snap_t *o) {
  for (int tries = 0; tries < 8; tries++) {
    uint32_t s1 = MDJ_OC_ACQ(c->seq);
    if (s1 & 1)
      continue;
    uint32_t lo = MDJ_OC_ACQ(c->t_lo), hi = MDJ_OC_ACQ(c->t_hi), pos = MDJ_OC_ACQ(c->pos), sf = MDJ_OC_ACQ(c->sf),
             q = MDJ_OC_ACQ(c->q), pend = MDJ_OC_ACQ(c->pend), gen = MDJ_OC_ACQ(c->gen), ok = MDJ_OC_ACQ(c->ok);
    for (int i = 0; i < 2; i++) {
      o->j[i].d = MDJ_OC_ACQ(c->jd[i]);
      o->j[i].p = MDJ_OC_ACQ(c->jp[i]);
      o->j[i].sf = (int32_t)MDJ_OC_ACQ(c->jsf[i]);
      o->j[i].g = MDJ_OC_ACQ(c->jg[i]);
    }
    if (MDJ_LOAD(c->seq) != s1)
      continue;
    o->t = (int64_t)(((uint64_t)hi << 32) | lo);
    o->pos = pos;
    o->sf = (int32_t)sf;
    o->q = q;
    o->pend = pend;
    o->gen = gen;
    o->ok = (int)ok;
    return 1;
  }
  return 0;
}

/* the main loop: the frames the DAC had played at kernel time *at_us, and in which run of the count. 0 when nothing is
 * claimed: a DAC that stopped may have started again, and the count would hold the gap. The count wraps at 2^32 (27
 * hours), so only a difference says something */
static inline int mdj_oc_played(const mdj_oc_t *c, int64_t *at_us, uint32_t *frames, uint32_t *run) {
  for (int tries = 0; tries < 8; tries++) {
    uint32_t s1 = MDJ_OC_ACQ(c->seq);
    if (s1 & 1)
      continue;
    uint32_t lo = MDJ_OC_ACQ(c->t_lo);
    uint32_t hi = MDJ_OC_ACQ(c->t_hi);
    uint32_t ok = MDJ_OC_ACQ(c->ok);
    uint32_t n = MDJ_OC_ACQ(c->played);
    uint32_t r = MDJ_OC_ACQ(c->prun);
    /* torn by a write in progress: again */
    if (MDJ_LOAD(c->seq) != s1)
      continue;
    *at_us = (int64_t)(((uint64_t)hi << 32) | lo);
    *frames = n;
    *run = r;
    return ok != 0;
  }
  return 0;
}

/* what will be heard from now on, as far as it is queued: up to three stretches — the one at the DAC (from the frame
 * heard now), then after each queued jump — each a start position, a rate and a length in output frames (the last one
 * open: it goes on as the deck renders). The number of stretches; 0 = not known (nothing published, stale, the DAC dry
 * by the publication's own count) */
typedef struct {
  uint32_t pos, gen;
  int32_t sf;
  int64_t len;
} mdj_oc_seg_t;

static inline int mdj_oc_segments(const mdj_oc_t *c, int64_t now_us, uint32_t out_rate, mdj_oc_seg_t *seg) {
  mdj_oc_snap_t s;
  if (!mdj_oc_read(c, &s) || !s.ok)
    return 0;
  int64_t el = now_us - s.t;
  if (el < 0)
    el = 0;
  if (el > MDJ_OC_FRESH_US)
    return 0;
  /* output frames played since; all of the queue: dry */
  int64_t f = el * (int64_t)out_rate / 1000000;
  if (f >= (int64_t)s.q)
    return 0;
  uint32_t p0 = s.pos, g = s.gen;
  int32_t sf = s.sf;
  int64_t base = 0;
  int i = 0;
  /* past a queued jump: from there */
  for (; i < 2 && s.j[i].d && f >= (int64_t)s.j[i].d; i++) {
    p0 = s.j[i].p;
    sf = s.j[i].sf;
    g = s.j[i].g;
    base = s.j[i].d;
  }
  int64_t p = (int64_t)p0 + (((f - base) * (int64_t)sf) >> 16);
  if (p < 0)
    p = 0;
  if (p > 0xffffffffll)
    p = 0xffffffffll;
  int n = 0;
  seg[n].pos = (uint32_t)p;
  seg[n].sf = sf;
  seg[n].gen = g;
  seg[n].len = -1;
  int64_t at = f;
  n++;
  for (; i < 2 && s.j[i].d; i++) {
    seg[n - 1].len = (int64_t)s.j[i].d - at;
    at = s.j[i].d;
    seg[n].pos = s.j[i].p;
    seg[n].sf = s.j[i].sf;
    seg[n].gen = s.j[i].g;
    seg[n].len = -1;
    n++;
  }
  return n;
}

/* the main loop: the source frame heard at now_us, for the deck of generation gen; 0 = not known (as above, or another
 * deck at the DAC) */
static inline int mdj_oc_dac(const mdj_oc_t *c, uint32_t gen, int64_t now_us, uint32_t out_rate, uint32_t *pos) {
  mdj_oc_seg_t sg[3];
  if (!mdj_oc_segments(c, now_us, out_rate, sg) || sg[0].gen != gen)
    return 0;
  *pos = sg[0].pos;
  return 1;
}

/* output frames until a change made now is heard: what is still queued, plus what the writer holds; `fallback` when not
 * known */
static inline int64_t mdj_oc_lead(const mdj_oc_t *c, int64_t now_us, uint32_t out_rate, int64_t fallback) {
  mdj_oc_snap_t s;
  if (!mdj_oc_read(c, &s) || !s.ok)
    return fallback;
  int64_t el = now_us - s.t;
  if (el < 0)
    el = 0;
  if (el > MDJ_OC_FRESH_US)
    return fallback;
  int64_t left = (int64_t)s.q - el * (int64_t)out_rate / 1000000;
  if (left < 0)
    left = 0;
  return left + s.pend;
}
#endif
