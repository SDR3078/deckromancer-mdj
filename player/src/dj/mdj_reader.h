/* mdj_reader.h — the 1 ms reader: a thread of its own that reads the buttons, the jog and the knobs.
 *
 * The main loop comes round every 2.5 to 3 ms, every 7 to 15 where it draws a frame, and after 57 to 93 at worst
 * (measured on a unit). A hand on the jog would feel that. This thread reads the driver's record (/dev/keyb,
 * mdj_input.h) every millisecond while the jog is in use. So the jog, the touch line and the buttons are seen within
 * about a millisecond of the driver's sample. FINDINGS Addendum 78 §1
 *
 * Here are its loop (mdj_rd_loop), the mailbox to the main loop, what feeds the jog and the nudge, and the LED record.
 * What a record does to the player is said in app_input.h (app_rd_step). All but the loop, its sleep and the LED record
 * runs under the deck lock, which the caller holds, and makes no system call.
 *
 *   - One descriptor, one thread. /dev/keyb can be opened only once, and the LED records go out through it as well.
 *     Nobody knows whether the driver stands a read and a write at the same time, so this thread alone does both. The
 *     main loop says under the deck lock which LEDs it wants (mdj_out_t's want and dirty). The audio thread has ioctls
 *     of its own on that descriptor: the mutes, the repair of the DAC, the headphone amplifier.
 *   - It acts only on keys that touch nothing but the deck (app_key_deck_only). The others, and the BROWSE knob, go to
 *     the main loop through the mailbox. While a key waits there nothing is done here: later keys queue up behind it,
 *     and the jog's counts are kept (mdj_rd_may_act). So everything happens in the order in which it was read.
 *   - What must not be lost when the mailbox is full stands beside it, in flags: the way to the stock firmware
 *     (mdj_hatch.h), and that a cue point changed.
 *   - It runs in real time, SCHED_FIFO 40: below the audio thread (50) and the beat thread (45), above everything else.
 *     It never allocates and never prints. Under the lock it takes no other lock and makes no system call (SAFETY D5).
 *   - It tries the deck lock and never waits for it. Whoever waits for that lock lends its holder the priority: the
 *     main loop would run in real time for as long as it has the lock, and what held it up there would hold up this
 *     thread and the audio thread too. Where the lock is taken, the record is kept, with its time, for the first period
 *     that gets the lock (DECISIONS Q157).
 *
 * A read that is not made loses nothing. The driver adds up the counts of the jog and the knob until a read takes them.
 * It holds a key for 30 ms from the read that reports it, and a change of the touch line for three reads. A press that
 * begins and ends between two reads is seen at no pace (read in modexample.ko). FINDINGS Addendum 78 §12.1
 *
 * The pace is a read every millisecond while the jog is touched or turns and for half a second after that, else one
 * every 4 ms: it costs less. The first count or touch brings the fast pace back with the next period (DECISIONS Q160).
 *
 * The driver adds the jog's counts up only every 6 ms or so, at every third interrupt of its timer, so most reads carry
 * none. The deck's jog model (mdj_deck_jog.h: scratch, backspin, frame search) gets their sum every 4 ms, for its
 * constants were found with one feed a pass of the main loop, 3.5 to 4.5 ms in the mean (measured). It gets it at once
 * when the touch line changes, so that a grab is felt after about 3 ms. The nudge (mdj_nudge.h) gets every read: it
 * measures the rim's speed by when the counts come.
 *
 * tests/reader_test.c */
#ifndef MDJ_READER_H
#define MDJ_READER_H
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <sys/types.h>
#include "../common/mdj_now.h" /* mdj_now_us */
#include "../common/mdj_input.h"
#include "../common/mdj_lights.h"

/* the fast pace: on a grid of the monotonic clock, so it does not drift, and never makes up for lost periods in a
 * burst */
#define MDJ_RD_PERIOD_US    1000
#define MDJ_RD_SLOW_US      4000   /* the slow pace, while nobody touches the jog. DECISIONS Q160 */
#define MDJ_RD_ACTIVE_US    500000 /* the jog is in use: a count, a touch or its end within this long */
#define MDJ_RD_FEED_US      4000   /* how often the jog's model is fed (this file's head) */
#define MDJ_RD_PRIO         40     /* SCHED_FIFO; the audio thread has 50 */
#define MDJ_RD_NEV          256    /* the mailbox's events, a power of two: 128 presses while the main loop is away */
/* two counts further apart than this: the platter stood still between them. It says nothing about the sensor's pace */
#define MDJ_RD_PAUSE_US     50000
/* an LED record that the driver refused is tried again so much later */
#define MDJ_RD_LED_RETRY_US 100000
/* the reads with a count that the nudge keeps while a key waits: one comes every 6 ms or so, and a pass of the main
 * loop took 93 ms at worst, which makes 16. More than fit are added to the last one */
#define MDJ_RD_NQ           32

enum { MDJ_RD_EV_KEY = 1, MDJ_RD_EV_ROT = 2 };

/* one event. KEY: a key went down or up: key, down, the SHIFT layer it takes (shift), the physical button (val), the
 * time of its read (t) and how long before it the last read was (dt). ROT: a turn of the BROWSE knob: the counts that
 * the filter left (val); with SHIFT held (shift) it jumps by letters */
typedef struct {
  int64_t t;
  int32_t dt;
  int16_t key, val;
  uint8_t kind, down, shift, pad;
} mdj_rd_ev_t;

typedef struct {
  /* the mailbox: head is the main loop's next event, tail the reader's next place. Never touched without the deck
   * lock */
  mdj_rd_ev_t ev[MDJ_RD_NEV];
  uint32_t head, tail;
  /* the key events posted, and those that the main loop is through with: when they are equal no key waits
   * (mdj_rd_open) */
  uint32_t keys_posted, keys_done;
  uint32_t lost, merged; /* events that found the mailbox full; turns added to the turn that still waited */
  /* asked of the main loop beside the mailbox: they stay set until it takes them */
  uint8_t hatch_toast, hatch_ready, hatch_go, cues_dirty;
  uint32_t bank_flips;
  int8_t bank_now;
  /* the counts and the time that the jog's model has not had yet (mdj_rd_jog) */
  int32_t acc;
  uint32_t acc_dt;
  uint32_t feeds, feeds_touch;

  /* what the nudge has not had yet, read by read (mdj_rd_nudge): each read with a count, the time since the read before
   * it (dt), and before those the time of the reads without one (gap). nq_gap: the time of those after the last */
  struct {
    int64_t gap, dt;
    int32_t c;
  } nq[MDJ_RD_NQ];

  uint32_t nq_n, nq_i;
  int64_t nq_gap;
  /* the periods at the fast and at the slow pace, for the log */
  uint32_t pace_fast, pace_slow;
  /* when the jog's counts come, and how far apart (mdj_rd_count) */
  int64_t t_count;
  uint32_t counts, iv_n, iv_min, iv_max;
  uint64_t iv_sum;
  /* the touch line as it was read (mdj_rd_touch) */
  uint8_t tl_level, tl_have;
  uint32_t tl_run, tl_edges, tl_pulses3;
  /* the reads, and the gaps between them (mdj_rd_gap) */
  uint32_t reads, read_errs, gaps2, gaps5, gap_max;
  int64_t t_last;
  /* the key events that the reader acted on itself, and those it sent to the main loop */
  uint32_t fast, slow;
  /* the fader as last read. It is a level: the main loop takes the latest one, once a pass */
  uint32_t pitch;
  uint8_t have_pitch;
  /* the two settings that the reader's keys need, copied by the main loop under the lock: it never reads
   * mdj_settings_t */
  int hotcue_bank, beatjump;
  /* led_live: the main loop has asked for LEDs at least once */
  uint8_t led_live;
  /* the thread. stop: its stop word, written with MDJ_STORE and read with MDJ_LOAD, both under the lock. fifo_err: what
   * pthread_setschedparam answered; -1: not asked yet. prev: the last record */
  uint8_t stop;
  int fifo_err;
  mdj_input_t prev;
  /* kept: the periods that found the lock taken, and kept their record for the next one. The reader acts on nothing
   * while hold is set, a load that no key began (CONTINUE's), or ld, a track being read on the loader thread. Then the
   * keys wait in the mailbox for the new track. Both under the lock */
  uint32_t kept;
  uint8_t hold, ld;
} mdj_rd_t;

static inline void mdj_rd_init(mdj_rd_t *r) {
  memset(r, 0, sizeof *r);
  mdj_input_idle(&r->prev);
  r->fifo_err = -1;
  r->bank_now = -1;
}

/* ---- the mailbox ---- */
/* no key waits for the main loop */
static inline int mdj_rd_open(const mdj_rd_t *r) {
  return r->keys_done == r->keys_posted;
}

/* ... and nothing else keeps the reader from acting: a load, or its end */
static inline int mdj_rd_may_act(const mdj_rd_t *r) {
  return mdj_rd_open(r) && !MDJ_LOAD(r->stop) && !r->hold && !r->ld;
}

/* 1: posted; 0: the mailbox was full, and the event is lost (counted in lost) */
static inline int mdj_rd_push(mdj_rd_t *r, const mdj_rd_ev_t *e) {
  if (r->tail - r->head >= MDJ_RD_NEV) {
    r->lost++;
    return 0;
  }
  r->ev[r->tail & (MDJ_RD_NEV - 1)] = *e;
  r->tail++;
  if (e->kind == MDJ_RD_EV_KEY)
    r->keys_posted++;
  return 1;
}

/* a key event. key: what to act on, for a HOT CUE button already the cue behind the bank; phys: the button itself, for
 * the latency probe's line */
static inline int mdj_rd_push_key(mdj_rd_t *r, int key, int phys, int down, int shift, int64_t t, int64_t dt) {
  mdj_rd_ev_t e;
  memset(&e, 0, sizeof e);
  e.kind = MDJ_RD_EV_KEY;
  e.key = (int16_t)key;
  e.val = (int16_t)phys;
  e.down = (uint8_t)!!down;
  e.shift = (uint8_t)!!shift;
  e.t = t;
  e.dt = (int32_t)(dt > 0x7fffffff ? 0x7fffffff : dt < 0 ? 0 : dt);
  return mdj_rd_push(r, &e);
}

/* a turn of the BROWSE knob. It is added to the turn at the mailbox's end if that waits with the same SHIFT: the main
 * loop moves the list by the sum */
static inline int mdj_rd_push_rot(mdj_rd_t *r, int val, int shift, int64_t t, int64_t dt) {
  if (r->tail != r->head) {
    mdj_rd_ev_t *l = &r->ev[(r->tail - 1) & (MDJ_RD_NEV - 1)];
    int s = l->val + val;
    if (l->kind == MDJ_RD_EV_ROT && l->shift == (uint8_t)!!shift && s >= -32768 && s <= 32767) {
      l->val = (int16_t)s;
      r->merged++;
      return 1;
    }
  }
  mdj_rd_ev_t e;
  memset(&e, 0, sizeof e);
  e.kind = MDJ_RD_EV_ROT;
  e.val = (int16_t)(val > 32767 ? 32767 : val < -32768 ? -32768 : val);
  e.shift = (uint8_t)!!shift;
  e.t = t;
  e.dt = (int32_t)(dt > 0x7fffffff ? 0x7fffffff : dt < 0 ? 0 : dt);
  return mdj_rd_push(r, &e);
}

/* the i-th event from the oldest: looked at, or taken out, and then the older ones keep their order. While a track
 * loads, the main loop takes the browser's keys and the knob's turns past the keys that wait for the new track. A key
 * counts as acted on once mdj_rd_key_done says so, after its action */
static inline int mdj_rd_peek_at(const mdj_rd_t *r, uint32_t i, mdj_rd_ev_t *e) {
  if (i >= r->tail - r->head)
    return 0;
  *e = r->ev[(r->head + i) & (MDJ_RD_NEV - 1)];
  return 1;
}

static inline int mdj_rd_take_at(mdj_rd_t *r, uint32_t i, mdj_rd_ev_t *e) {
  if (i >= r->tail - r->head)
    return 0;
  *e = r->ev[(r->head + i) & (MDJ_RD_NEV - 1)];
  for (uint32_t j = i; j > 0; j--)
    r->ev[(r->head + j) & (MDJ_RD_NEV - 1)] = r->ev[(r->head + j - 1) & (MDJ_RD_NEV - 1)];
  r->head++;
  return 1;
}

static inline void mdj_rd_key_done(mdj_rd_t *r) {
  r->keys_done++;
}

/* ---- the jog ---- */
/* one read for the jog's model: its count (jog, JOG_DIR= applied), the time since the read before, and the touch line.
 * cur_touched is the touch that the model knows. 1: feed the model with *fd, *fdt and *ft. That is so when the touch
 * line differs from what it knows, or when the reads since the last feed cover MDJ_RD_FEED_US. Only while `open`:
 * otherwise the counts and the time add up until the reader may act again, and go to the model whole. A feed without
 * any time goes as 2,000 us */
static inline int mdj_rd_jog(mdj_rd_t *r, int jog, int64_t dt, int touched, int cur_touched, int open, int16_t *fd,
                             uint32_t *fdt, int *ft) {
  int64_t s = (int64_t)r->acc + jog;
  r->acc = (int32_t)(s > 0x3fffffff ? 0x3fffffff : s < -0x3fffffff ? -0x3fffffff : s);
  uint64_t d = (uint64_t)r->acc_dt + (uint64_t)(dt > 0 ? dt : 0);
  r->acc_dt = (uint32_t)(d > 0x7fffffffu ? 0x7fffffffu : d);
  int edge = !!touched != !!cur_touched;
  if (!open || (!edge && r->acc_dt < MDJ_RD_FEED_US))
    return 0;
  *fd = (int16_t)(r->acc > 32767 ? 32767 : r->acc < -32768 ? -32768 : r->acc);
  *fdt = r->acc_dt ? r->acc_dt : 2000;
  *ft = !!touched;
  r->acc = 0;
  r->acc_dt = 0;
  r->feeds++;
  if (edge)
    r->feeds_touch++;
  return 1;
}

/* what has added up and is not fed yet, now: for the simulator, whose records come singly, and for the main loop when
 * it reads by itself. 0: nothing has */
static inline int mdj_rd_jog_take(mdj_rd_t *r, int touched, int cur_touched, int open, int16_t *fd, uint32_t *fdt,
                                  int *ft) {
  if (!open || (!r->acc_dt && !r->acc && !!touched == !!cur_touched))
    return 0;
  *fd = (int16_t)(r->acc > 32767 ? 32767 : r->acc < -32768 ? -32768 : r->acc);
  *fdt = r->acc_dt ? r->acc_dt : 2000;
  *ft = !!touched;
  r->acc = 0;
  r->acc_dt = 0;
  r->feeds++;
  return 1;
}

/* one read for the nudge: its count and its time. 1: feed it now, *fc and *fdt. 2: feed what waited and then this read,
 * in their order (mdj_rd_nudge_next). 0: it waits, for the reader may not act. Each keeps its own time: the nudge
 * measures in blocks of 60 ms, and a wait of 30 to 90 ms put into one read would leave a block without a count, so that
 * the bend drops */
static inline int mdj_rd_nudge(mdj_rd_t *r, int jog, int64_t dt, int open, int32_t *fc, int64_t *fdt) {
  if (dt < 0)
    dt = 0;
  if (open && !r->nq_n && !r->nq_gap) {
    *fc = jog;
    *fdt = dt;
    return 1;
  }
  *fc = 0;
  *fdt = 0;
  if (!jog)
    r->nq_gap += dt;
  else if (r->nq_n < MDJ_RD_NQ) {
    r->nq[r->nq_n].gap = r->nq_gap;
    r->nq[r->nq_n].dt = dt;
    r->nq[r->nq_n].c = jog;
    r->nq_n++;
    r->nq_gap = 0;
  } else {
    int64_t c = (int64_t)r->nq[MDJ_RD_NQ - 1].c + jog;
    r->nq[MDJ_RD_NQ - 1].c = (int32_t)(c > 0x3fffffff ? 0x3fffffff : c < -0x3fffffff ? -0x3fffffff : c);
    /* (full) */
    r->nq[MDJ_RD_NQ - 1].dt += r->nq_gap + dt;
    r->nq_gap = 0;
  }
  return open ? 2 : 0;
}

/* the next read that waited, 1: first the time of the reads without a count before it, as one read, then the read
 * itself, and at the end the time after the last. 0: none is left */
static inline int mdj_rd_nudge_next(mdj_rd_t *r, int32_t *fc, int64_t *fdt) {
  if (r->nq_i < r->nq_n) {
    if (r->nq[r->nq_i].gap) {
      *fc = 0;
      *fdt = r->nq[r->nq_i].gap;
      r->nq[r->nq_i].gap = 0;
      return 1;
    }
    *fc = r->nq[r->nq_i].c;
    *fdt = r->nq[r->nq_i].dt;
    r->nq_i++;
    return 1;
  }
  r->nq_n = r->nq_i = 0;
  if (r->nq_gap) {
    *fc = 0;
    *fdt = r->nq_gap;
    r->nq_gap = 0;
    return 1;
  }
  return 0;
}

/* the same for the end of an event in the simulator, and for a main loop that reads by itself: call it until it says
 * 0 */
static inline int mdj_rd_nudge_take(mdj_rd_t *r, int open, int32_t *fc, int64_t *fdt) {
  return open && mdj_rd_nudge_next(r, fc, fdt);
}

/* a read with a count, as the driver gave it: when, and how long after the one before while the platter turns */
static inline void mdj_rd_count(mdj_rd_t *r, int64_t t, int raw) {
  if (!raw)
    return;
  if (r->counts && t - r->t_count > 0 && t - r->t_count <= MDJ_RD_PAUSE_US) {
    uint32_t iv = (uint32_t)(t - r->t_count);
    r->iv_n++;
    r->iv_sum += iv;
    if (r->iv_n == 1 || iv < r->iv_min)
      r->iv_min = iv;
    if (iv > r->iv_max)
      r->iv_max = iv;
  }
  r->t_count = t;
  r->counts++;
}

/* the touch line, read by read: its edges, and the runs of exactly three reads between them. A glitch of one read looks
 * like that: the driver holds every change for three. They are counted for the log, and not filtered. FINDINGS Addendum
 * 78 §1.6 */
static inline void mdj_rd_touch(mdj_rd_t *r, int touched) {
  uint8_t v = (uint8_t)!!touched;
  if (!r->tl_have) {
    r->tl_have = 1;
    r->tl_level = v;
    r->tl_run = 1;
    return;
  }
  if (v == r->tl_level) {
    if (r->tl_run < 0xffffffffu)
      r->tl_run++;
    return;
  }
  /* (a run between two edges: the first one began with the thread, not with an edge) */
  if (r->tl_edges && r->tl_run == 3)
    r->tl_pulses3++;
  r->tl_edges++;
  r->tl_level = v;
  r->tl_run = 1;
}

/* the time between two reads: how often more than 2 ms and more than 5, and the longest */
static inline void mdj_rd_gap(mdj_rd_t *r, int64_t t) {
  if (r->reads) {
    int64_t g = t - r->t_last;
    if (g > 2000)
      r->gaps2++;
    if (g > 5000)
      r->gaps5++;
    if (g > (int64_t)r->gap_max)
      r->gap_max = (uint32_t)(g > 0x7fffffff ? 0x7fffffff : g);
  }
  r->t_last = t;
  r->reads++;
}

/* ---- the LEDs, on the reader's thread ---- */
/* writes the LEDs as `want` has them (mdj_out_record). Only what differs from the last record that went through, or all
 * of them the first time. 1: written; 0: nothing to write; -1:
 * the driver refused it, and it has to be tried again. wr: write(2), but in a test */
__attribute__((noinline, unused)) static int mdj_rd_led_flush(mdj_out_t *o, uint32_t want,
                                                              ssize_t (*wr)(int, const void *, size_t)) {
  uint32_t set, clear;
  if (!o->have_valid) {
    set = want;
    clear = ~want;
  } else {
    set = want & ~o->have;
    clear = o->have & ~want;
  }
  if (o->have_valid && !set && !clear)
    return 0;
  uint8_t b[MDJ_LED_BYTES];
  mdj_out_record(o, set, clear, b);
  if (o->keyb_fd >= 0 && (wr ? wr : write)(o->keyb_fd, b, MDJ_LED_BYTES) != MDJ_LED_BYTES)
    return -1;
  o->have = want;
  o->have_valid = 1;
  return 1;
}

/* ---- the thread's loop ---- */
/* what the loop works with. mx is the deck lock. Under it: step, once for each record; led, 1 with the LEDs to write
 * when the main loop has asked for others; stop, whether to end; failed, for a read that gave no whole record; busy and
 * pace, which may be 0. The rest stands for system calls and times, 0 on the unit and something else in a test:
 * read(2), write(2), the monotonic clock in us, clock_nanosleep(2) */
typedef struct {
  int fd;
  pthread_mutex_t *mx;
  void *ctx;
  mdj_out_t *out;
  void (*step)(void *ctx, const mdj_input_t *in, int64_t t, int64_t dt);
  int (*led)(void *ctx, uint32_t *want);
  int (*stop)(void *ctx);
  void (*failed)(void *ctx); /* a read gave no whole record */
  /* the periods that found the lock taken and held their record back, not told yet */
  void (*busy)(void *ctx, uint32_t kept);
  /* the periods at the fast and at the slow pace, not told yet */
  void (*pace)(void *ctx, uint32_t fast, uint32_t slow);
  /* NOT under the lock, and may be 0: at the end of each period that had the lock, with its time (the per-frame
   * record's counts of this thread, app_rd_dev_tick) */
  void (*tick)(void *ctx, int64_t t);
  ssize_t (*rd)(int, void *, size_t);
  ssize_t (*wr)(int, const void *, size_t);
  int64_t (*now)(void);
  int (*cns)(clockid_t, int, const struct timespec *, struct timespec *);
  uint32_t period_us, slow_us, active_us; /* 0: MDJ_RD_PERIOD_US, MDJ_RD_SLOW_US, MDJ_RD_ACTIVE_US */
} mdj_rd_dev_t;

/* sleeps until the next point of the grid. After a stall of more than a period the grid begins anew from `now`, the
 * period's one reading of the clock: a late reader makes two reads in a row at most. If the absolute sleep is refused
 * for anything but a signal, it sleeps for one period instead: it must never spin */
__attribute__((noinline, unused)) static void mdj_rd_wait(int64_t *next, int64_t now, uint32_t period,
                                                          int (*cns)(clockid_t, int, const struct timespec *,
                                                                     struct timespec *)) {
  *next += period;
  if (*next < now - (int64_t)period)
    *next = now + period;
  struct timespec ts;
  ts.tv_sec = (time_t)(*next / 1000000);
  ts.tv_nsec = (long)(*next % 1000000) * 1000;
  int e;
  while ((e = (cns ? cns : clock_nanosleep)(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, 0)) == EINTR) {
  }
  if (e) {
    struct timespec r;
    r.tv_sec = (time_t)(period / 1000000);
    r.tv_nsec = (long)(period % 1000000) * 1000;
    while (nanosleep(&r, &r) != 0 && errno == EINTR) {
    }
  }
}

/* the loop, a period at a time: the clock, once; the device; then the lock, tried. Taken: the record waits, with its
 * time, and is the first thing done in the period that gets the lock, with no other read in between. Free: the record
 * is acted on under it, and the LEDs are written after it. The device is read before the lock is tried, so that no
 * system call is made under it and the time is the read's own (DECISIONS Q200). The pace is chosen after each read, so
 * a count or a touch makes the very next period a fast one. A read that fails is counted, and tried again a period
 * later. Returns only when `stop` says so */
static inline void mdj_rd_loop(mdj_rd_dev_t *d) {
  ssize_t (*rd)(int, void *, size_t) = d->rd ? d->rd : read;
  int64_t (*now)(void) = d->now ? d->now : mdj_now_us;
  uint32_t fast = d->period_us ? d->period_us : MDJ_RD_PERIOD_US, slow = d->slow_us ? d->slow_us : MDJ_RD_SLOW_US,
           hold = d->active_us ? d->active_us : MDJ_RD_ACTIVE_US;
  if (slow < fast)
    slow = fast;
  int64_t next = now(), last = next, retry_at = 0, t_rec = 0, t_act = next - (int64_t)hold - 1;
  uint32_t want = 0, kept = 0, nfast = 0, nslow = 0;
  int led = 0, have = 0, touched = 0;
  ssize_t n = 0;
  uint8_t rec[MDJ_KEYB_REC];
  mdj_input_t in;
  memset(&in, 0, sizeof in);
  for (;;) {
    int64_t t = now();
    uint32_t period;
    if (!have) {
      /* (whatever the lock says: a record that is kept already is not read over) */
      n = rd(d->fd, rec, MDJ_KEYB_REC);
      t_rec = t;
      have = 1;
      if (n == MDJ_KEYB_REC) {
        mdj_input_decode(rec, &in);
        if (in.jog || in.touched || in.touched != touched)
          t_act = t;
        touched = in.touched;
      }
    }
    period = t - t_act <= (int64_t)hold ? fast : slow;
    if (period == fast)
      nfast++;
    else
      nslow++;
    if (pthread_mutex_trylock(d->mx)) {
      kept++;
      mdj_rd_wait(&next, t, period, d->cns);
      continue;
    }
    if (d->stop(d->ctx)) {
      pthread_mutex_unlock(d->mx);
      return;
    }
    if (kept && d->busy) {
      d->busy(d->ctx, kept);
      kept = 0;
    }
    if (d->pace) {
      d->pace(d->ctx, nfast, nslow);
      nfast = nslow = 0;
    }
    if (n == MDJ_KEYB_REC) {
      d->step(d->ctx, &in, t_rec, t_rec - last);
      last = t_rec;
    } else if (d->failed)
      d->failed(d->ctx);
    have = 0;
    uint32_t w;
    if (d->led(d->ctx, &w)) {
      want = w;
      led = 1;
      retry_at = 0;
    }
    pthread_mutex_unlock(d->mx);
    if (d->tick)
      d->tick(d->ctx, t);
    if (led && t >= retry_at) {
      if (mdj_rd_led_flush(d->out, want, d->wr) < 0)
        retry_at = t + MDJ_RD_LED_RETRY_US;
      else
        led = 0;
    }
    mdj_rd_wait(&next, t, period, d->cns);
  }
}
#endif
