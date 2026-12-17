/* mdj_reader.h — the 1 ms reader of /dev/keyb (test player 6a; DECISIONS Q113 "With the scratch round", Q128, Q145; FINDINGS
 * Addendum 78 §1). A thread of its own reads the control record every millisecond, so that the jog, the touch line and the buttons
 * are seen within about a millisecond of the driver's sample, instead of once a pass of the main loop (2.5-3 ms, a frame's pass
 * 7-15 ms and at worst 57-93 ms on the first unit: FINDINGS Addenda 61-65). The DJ review designed it (work/djreview, TRANSPORT-10,
 * PLATTER-1 to PLATTER-3) and its skeptic named four risks; how each is met:
 *   (1) one descriptor, one thread: /dev/keyb is single-open and the LED records, whose USB-mux field 0 would throw the stick off the
 *       bus, are written on the same descriptor. The driver's reentrancy between a read and a write is not known, so the reader is
 *       the only thread that reads it AND the only one that writes its LED records: the main loop computes the LEDs it wants under
 *       the deck lock (mdj_out_t's want and dirty), the reader takes them under the lock and writes the record outside it
 *       (mdj_rd_led_flush: the stick's mux field in every record, as mdj_out_write builds it). The audio ioctls (the ext-mute on an
 *       xrun, the DAC fix at a reopen, the headphone power at the start) stay where they were, in the audio thread, beside the reads
 *       as they were beside the main loop's.
 *   (2) only deck-only actions in the reader: the player's own code (mdj_player.c, app_rd_step) acts at once only on the keys whose
 *       action touches nothing but the deck (app_key_deck_only); every other key goes to the main loop through the mailbox below,
 *       in order, and so do the BROWSE knob's turns. Order: while a key event waits in the mailbox, nothing acts in the reader — a
 *       deck-only key then goes through the mailbox too, and the jog's feed waits (mdj_rd_open) — so every key and the jog act in the
 *       order they were read. No key is lost: a key event is posted for each edge; a full mailbox (MDJ_RD_NEV events: 128 presses
 *       while the main loop is away) counts what it could not take, and the main loop logs it.
 *   (3) the SHIFT+EJECT hatch (mdj_hatch.h, Addendum 42) runs on every read in the reader; what it asks (the two toasts, the hand-
 *       over) waits in sticky flags the main loop takes (never in the ring, so a full mailbox cannot lose it).
 *   (4) the fourth mdj_thread_start of mdj_player.c: verify.sh's pin of their number goes from 3 to 4 (a gate-checker change).
 * Priority: SCHED_FIFO MDJ_RD_PRIO, below the audio thread's 50 and above every ordinary thread (the decoder, the main loop, the
 * beat and LINK threads). It never makes the audio thread wait on anything slow: it holds the deck lock (priority inheritance,
 * mdj_player.c's main) only for its own short work — no allocation, no stdio, no other lock, no system call — and reads and writes
 * the device outside it. It never WAITS for the deck lock (the guard, DECISIONS Q157; FINDINGS Addendum 78 §11): a reader blocked on it
 * would lend the main loop its priority, also where the main loop allocates under the lock (the ninth review's player-1, SAFETY D5), so
 * that a lower thread caught in the allocator's spin lock would hold the reader and the audio thread with it. It reads first, every
 * period, and then tries the lock (test player 6g, Sander's decision of 2026-12-01, DECISIONS Q200's fourth item; 6a's check, its
 * follow-up's low 3: Q157's guard first probed the lock and skipped the read while it was held, so a busy stretch's first counts were read,
 * and timed, only at its end); held (by the main loop or the audio thread), the record is kept whole, with its read's time, for the first
 * period that gets the lock, and no other read is made meanwhile, which loses nothing a reader that waited would have read: the driver
 * adds the jog's and the knob's counts up until a read clears them, latches a key's word for 30 ms from a read that reports it (a press
 * that begins and ends between two reads is seen at no cadence: FINDINGS Addendum 78 §12.1, Addendum 82 §2), and counts the touch line's
 * three-read hold in reads (modexample.ko's device1_read, wheel_getacc, rotary_getacc, keyboard_read, keyboard_read_touchwheel).
 * The jog's own cadence: the driver adds the sensor's delta to its count only every third TIMER2 interrupt (wheel_getacc_scratch,
 * about every 6 ms: the review's skeptic), so most 1 ms reads carry no count. The reader records when a count arrived (t_count, the
 * intervals between counts while the platter turns: mdj_rd_count), for the scratch round's estimator, which is to work over sensor
 * samples, not reads, and for the jog recorder (mdj_jogrec.h). The jog model's scratch, backspin and frame search (mdj_deck.h's mdj_jog)
 * are fed the reads' summed counts every MDJ_RD_FEED_US, the first unit's mean main-loop pass (3.5-4.5 ms: the latency lines' poll gaps,
 * which sample the passes as a press falls into them, their harmonic mean the passes' mean), and at once when the touch line changes (a
 * grab in ~3 ms: the driver holds a change for 3 reads, PLATTER-2). The nudge (test player 6b; mdj_nudge.h, DECISIONS Q154-Q156, Q170, Q174) is
 * fed every read, its count and the time since the read before (mdj_rd_nudge): it measures the rim's speed from when the counts arrive,
 * so its strength no longer depends on how often it is fed (before, it added speed/8 a call: the review's PLATTER-9).
 * The pace (test player 6b; DECISIONS Q160, "Fast only on the jog", which changes Q113's 1 ms): a read every MDJ_RD_PERIOD_US while the
 * jog is touched or turning — a count, the touch line up, or a change of it within the last MDJ_RD_ACTIVE_US — and every MDJ_RD_SLOW_US
 * otherwise, the main loop's pace before the reader. The first read that shows a count or a touch brings the 1 ms reads back, so they
 * resume at the next period (tests/reader_test.c [13] counts it as the reader does); nothing a read would see is lost across a change of
 * pace, for the reasons the guard below loses nothing (the driver adds up the counts until a read takes them, latches a key 30 ms from
 * the read that reports it and holds a touch change three reads).
 * The touch line: the driver turns a one-read glitch into a three-read pulse (keyboard_read_touchwheel). The reader counts the level
 * runs of exactly three reads between two opposite levels (touch_pulses3) for the minute's log line and records every read's level
 * while the jog recorder runs; no debounce (FINDINGS Addendum 78 §1: measured in tests/reader_test.c).
 * The BROWSE knob's reversal filter (mdj_rotary.h) runs on every read, with the read's own time, as its rule was written for.
 * Everything here is pure, under the caller's lock, but mdj_rd_loop (the thread's loop, its device calls through hooks the tests
 * replace) and mdj_rd_led_flush. tests/reader_test.c. */
#ifndef MDJ_READER_H
#define MDJ_READER_H
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <sys/types.h>
#include "mdj_input.h"
#include "mdj_output.h"

#define MDJ_RD_PERIOD_US 1000             /* a read every millisecond, on a grid of the monotonic clock (no drift, no catch-up burst), while the jog is active */
#define MDJ_RD_SLOW_US 4000               /* ... else every 4 ms, the main loop's pace before the reader (DECISIONS Q160) */
#define MDJ_RD_ACTIVE_US 500000           /* the jog active: a count, the top touched, or a touch change, within this long */
#define MDJ_RD_FEED_US 4000               /* the jog model's feed (above): the first unit's mean main-loop pass, 3.5-4.5 ms */
#define MDJ_RD_PRIO 40                    /* SCHED_FIFO: below the audio thread's 50 */
#define MDJ_RD_NEV 256                    /* the mailbox's events (a power of two) */
#define MDJ_RD_PAUSE_US 50000             /* a gap between two counts longer than this is a pause of the platter, not its sensor's cadence */
#define MDJ_RD_LED_RETRY_US 100000        /* an LED record the driver refused is tried again this much later (the main loop's 4-frame cadence before) */
#define MDJ_RD_NQ 32                      /* the nudge's reads that carried a count, held while a key waits (test player 6g): the driver's count comes every ~6 ms,
                                           * a main loop's pass 93 ms at worst (FINDINGS Addendum 61 §2): 16; more are summed into the last, as before */

enum { MDJ_RD_EV_KEY = 1, MDJ_RD_EV_ROT = 2 };
/* one event: a key edge (key, down, the SHIFT layer it takes, the read's time and the time since the read before; val the physical
 * button), or a turn of the BROWSE knob (val, the counts the filter kept; shift: SHIFT held, a letter jump) */
typedef struct { int64_t t; int32_t dt; int16_t key, val; uint8_t kind, down, shift, pad; } mdj_rd_ev_t;
typedef struct {
  /* the mailbox, only ever touched under the caller's lock: head the main loop's next, tail the reader's next */
  mdj_rd_ev_t ev[MDJ_RD_NEV]; uint32_t head, tail;
  uint32_t keys_posted, keys_done;        /* key events posted / acted on by the main loop: equal, nothing of the keys waits (mdj_rd_open) */
  uint32_t lost, merged;                  /* events a full mailbox could not take; turns summed into the turn still waiting */
  /* asked of the main loop outside the ring (sticky until taken) */
  uint8_t hatch_toast, hatch_ready, hatch_go, cues_dirty; uint32_t bank_flips; int8_t bank_now;
  /* the jog's feed (mdj_rd_jog) */
  int32_t acc; uint32_t acc_dt; uint32_t feeds, feeds_touch;
  /* the nudge's feed (mdj_rd_nudge): what waits while the reader may not act, read by read (test player 6g): each read that carried a count,
   * its own time since the read before and the time of the reads without one before it; the time of those after the last (nq_gap) */
  struct { int64_t gap, dt; int32_t c; } nq[MDJ_RD_NQ]; uint32_t nq_n, nq_i; int64_t nq_gap;
  /* the pace (mdj_rd_loop): the periods at 1 ms and at the slow pace since the start (DECISIONS Q160) */
  uint32_t pace_fast, pace_slow;
  /* when the jog's counts arrive (mdj_rd_count) */
  int64_t t_count; uint32_t counts, iv_n, iv_min, iv_max; uint64_t iv_sum;
  /* the touch line as read (mdj_rd_touch) */
  uint8_t tl_level, tl_have; uint32_t tl_run, tl_edges, tl_pulses3;
  /* the reads (mdj_rd_gap) */
  uint32_t reads, read_errs, gaps2, gaps5, gap_max; int64_t t_last;
  /* the key edges: acted on at once in the reader / through the main loop */
  uint32_t fast, slow;
  /* the fader as last read (a level: the main loop applies the latest once a pass) */
  uint32_t pitch; uint8_t have_pitch;
  /* the settings the reader's actions need, copied from the main loop's under the lock (it never reads mdj_settings_t) */
  int hotcue_bank, beatjump;
  /* the LEDs: led_live once the main loop has posted its first state; the reader's retry */
  uint8_t led_live; uint32_t led_writes, led_fails;
  /* the thread: stop asked (under the lock), whether SCHED_FIFO was granted (pthread_setschedparam's result), the last read's record */
  uint8_t stop; int fifo_err; mdj_input_t prev;
  /* the guard (DECISIONS Q157): the periods that found the deck lock held — skipped without a read, or with a record read and kept for
   * the next period (mdj_rd_loop) — since the start; hold: the main loop loads a track outside a key (CONTINUE's), so that the reader
   * acts on nothing meanwhile, as while a key waits (under the lock) */
  uint32_t skips, kept; uint8_t hold;
} mdj_rd_t;

static inline void mdj_rd_init(mdj_rd_t *r) { memset(r, 0, sizeof *r); mdj_input_idle(&r->prev); r->fifo_err = -1; r->bank_now = -1; }

/* ---- the mailbox ---- */
/* nothing of the keys waits for the main loop: the reader may act at once, and feed the jog */
static inline int mdj_rd_open(const mdj_rd_t *r) { return r->keys_done == r->keys_posted; }
/* ... and the reader runs on, with no load of the main loop's under way (hold): what the player's step and its jog's feed ask */
static inline int mdj_rd_may_act(const mdj_rd_t *r) { return mdj_rd_open(r) && !r->stop && !r->hold; }
static inline uint32_t mdj_rd_waiting(const mdj_rd_t *r) { return r->tail - r->head; }
/* 1 posted, 0 the mailbox was full (counted in lost: the event is gone) */
static inline int mdj_rd_push(mdj_rd_t *r, const mdj_rd_ev_t *e) {
  if (r->tail - r->head >= MDJ_RD_NEV) { r->lost++; return 0; }
  r->ev[r->tail & (MDJ_RD_NEV - 1)] = *e; r->tail++;
  if (e->kind == MDJ_RD_EV_KEY) r->keys_posted++;
  return 1; }
/* a key edge: the key to act on (a HOT button already through the hot cue bank), the physical button (val: the latency probe's name) */
static inline int mdj_rd_push_key(mdj_rd_t *r, int key, int phys, int down, int shift, int64_t t, int64_t dt) {
  mdj_rd_ev_t e; memset(&e, 0, sizeof e); e.kind = MDJ_RD_EV_KEY; e.key = (int16_t)key; e.val = (int16_t)phys; e.down = (uint8_t)!!down; e.shift = (uint8_t)!!shift;
  e.t = t; e.dt = (int32_t)(dt > 0x7fffffff ? 0x7fffffff : dt < 0 ? 0 : dt); return mdj_rd_push(r, &e); }
/* a turn of the BROWSE knob: summed into the turn still waiting at the mailbox's end when SHIFT is the same (the main loop moves the
 * list by the sum, or jumps one letter, once a pass, as it did when it read the knob itself), else an event of its own */
static inline int mdj_rd_push_rot(mdj_rd_t *r, int val, int shift, int64_t t, int64_t dt) {
  if (r->tail != r->head) { mdj_rd_ev_t *l = &r->ev[(r->tail - 1) & (MDJ_RD_NEV - 1)]; int s = l->val + val;
    if (l->kind == MDJ_RD_EV_ROT && l->shift == (uint8_t)!!shift && s >= -32768 && s <= 32767) { l->val = (int16_t)s; r->merged++; return 1; } }
  mdj_rd_ev_t e; memset(&e, 0, sizeof e); e.kind = MDJ_RD_EV_ROT; e.val = (int16_t)(val > 32767 ? 32767 : val < -32768 ? -32768 : val);
  e.shift = (uint8_t)!!shift; e.t = t; e.dt = (int32_t)(dt > 0x7fffffff ? 0x7fffffff : dt < 0 ? 0 : dt); return mdj_rd_push(r, &e); }
/* the main loop: the oldest event (1), or none (0). A key event counts as acted on once mdj_rd_key_done says so, after its action */
static inline int mdj_rd_pop(mdj_rd_t *r, mdj_rd_ev_t *e) {
  if (r->head == r->tail) return 0;
  *e = r->ev[r->head & (MDJ_RD_NEV - 1)]; r->head++; return 1; }
static inline void mdj_rd_key_done(mdj_rd_t *r) { r->keys_done++; }

/* ---- the jog ---- */
/* one read's count (jog, the direction applied) and touch level, dt since the read before. cur_touched: the touch level the model has
 * now (the deck's). Fed to the model (1, and fd, fdt, ft to pass to mdj_jog) when the touch line differs from it, or once the reads
 * since the last feed cover MDJ_RD_FEED_US; only while open (nothing of the keys waits for the main loop): otherwise the counts and
 * the time wait, summed, for the first open read. Nothing is lost: the sum goes whole, clamped to the model's int16 only beyond it; no time
 * (a read at the time of the one before) goes as 2000 us, as the main loop passed it */
static inline int mdj_rd_jog(mdj_rd_t *r, int jog, int64_t dt, int touched, int cur_touched, int open, int16_t *fd, uint32_t *fdt, int *ft) {
  int64_t s = (int64_t)r->acc + jog; r->acc = (int32_t)(s > 0x3fffffff ? 0x3fffffff : s < -0x3fffffff ? -0x3fffffff : s);
  uint64_t d = (uint64_t)r->acc_dt + (uint64_t)(dt > 0 ? dt : 0); r->acc_dt = (uint32_t)(d > 0x7fffffffu ? 0x7fffffffu : d);
  int edge = !!touched != !!cur_touched;
  if (!open || (!edge && r->acc_dt < MDJ_RD_FEED_US)) return 0;
  *fd = (int16_t)(r->acc > 32767 ? 32767 : r->acc < -32768 ? -32768 : r->acc); *fdt = r->acc_dt ? r->acc_dt : 2000; *ft = !!touched;
  r->acc = 0; r->acc_dt = 0; r->feeds++; if (edge) r->feeds_touch++;
  return 1; }
/* what the reads since the last feed hold, fed now (the sim at an input event's end: its records come singly); 0 when there is none */
static inline int mdj_rd_jog_take(mdj_rd_t *r, int touched, int cur_touched, int open, int16_t *fd, uint32_t *fdt, int *ft) {
  if (!open || (!r->acc_dt && !r->acc && !!touched == !!cur_touched)) return 0;
  *fd = (int16_t)(r->acc > 32767 ? 32767 : r->acc < -32768 ? -32768 : r->acc); *fdt = r->acc_dt ? r->acc_dt : 2000; *ft = !!touched;
  r->acc = 0; r->acc_dt = 0; r->feeds++; return 1; }
/* the nudge's feed (test player 6b): every read's count (the direction applied) and its time since the read before, while open (fc, fdt to
 * pass to mdj_deck_nudge_read, and 1); otherwise they wait for the first open read, so that nothing acts while a key waits and nothing is
 * lost — read by read since test player 6g (Sander's decision of 2026-12-01, DECISIONS Q199's third item; 6b's check, its low 1): 2, the
 * reads that waited and this one to feed in their order (mdj_rd_nudge_next), each with its own time, as they would have come. Summed into one
 * read, what a 30-93 ms wait held spanned the nudge's fixed 60 ms blocks: the block it closed counted none of it, and level A's bend dropped
 * for up to a block after the wait (mdj_nudge.h's check: the last whole block's change). The reads without a count count by their time */
static inline int mdj_rd_nudge(mdj_rd_t *r, int jog, int64_t dt, int open, int32_t *fc, int64_t *fdt) {
  if (dt < 0) dt = 0;
  if (open && !r->nq_n && !r->nq_gap) { *fc = jog; *fdt = dt; return 1; }      /* (nothing waits: this read, as before) */
  *fc = 0; *fdt = 0;
  if (!jog) r->nq_gap += dt;
  else if (r->nq_n < MDJ_RD_NQ) { r->nq[r->nq_n].gap = r->nq_gap; r->nq[r->nq_n].dt = dt; r->nq[r->nq_n].c = jog; r->nq_n++; r->nq_gap = 0; }
  else { int64_t c = (int64_t)r->nq[MDJ_RD_NQ - 1].c + jog; r->nq[MDJ_RD_NQ - 1].c = (int32_t)(c > 0x3fffffff ? 0x3fffffff : c < -0x3fffffff ? -0x3fffffff : c);
    r->nq[MDJ_RD_NQ - 1].dt += r->nq_gap + dt; r->nq_gap = 0; }                  /* (full: summed into the last, as before 6g) */
  return open ? 2 : 0; }
/* the next read that waited, in order (1: *fc, *fdt to feed), the reads without a count before each fed as one, then the time of those after
 * the last; 0 when none is left */
static inline int mdj_rd_nudge_next(mdj_rd_t *r, int32_t *fc, int64_t *fdt) {
  if (r->nq_i < r->nq_n) { if (r->nq[r->nq_i].gap) { *fc = 0; *fdt = r->nq[r->nq_i].gap; r->nq[r->nq_i].gap = 0; return 1; }
    *fc = r->nq[r->nq_i].c; *fdt = r->nq[r->nq_i].dt; r->nq_i++; return 1; }
  r->nq_n = r->nq_i = 0; if (r->nq_gap) { *fc = 0; *fdt = r->nq_gap; r->nq_gap = 0; return 1; }
  return 0; }
/* what waits, fed now (the sim at an event's end, the main loop's pass with the reader off), when open: call until 0 */
static inline int mdj_rd_nudge_take(mdj_rd_t *r, int open, int32_t *fc, int64_t *fdt) { return open && mdj_rd_nudge_next(r, fc, fdt); }
/* a read that carried a count (the raw delta): when, and the interval since the count before while the platter turns */
static inline void mdj_rd_count(mdj_rd_t *r, int64_t t, int raw) {
  if (!raw) return;
  if (r->counts && t - r->t_count > 0 && t - r->t_count <= MDJ_RD_PAUSE_US) {
    uint32_t iv = (uint32_t)(t - r->t_count); r->iv_n++; r->iv_sum += iv;
    if (r->iv_n == 1 || iv < r->iv_min) r->iv_min = iv; if (iv > r->iv_max) r->iv_max = iv; }
  r->t_count = t; r->counts++; }
/* the touch line, read by read: its edges, and the runs of exactly three reads between opposite levels (the driver's shape of a
 * one-read glitch: keyboard_read_touchwheel reports a change three reads late, and a glitch's way back as three reads of it) */
static inline void mdj_rd_touch(mdj_rd_t *r, int touched) {
  uint8_t v = (uint8_t)!!touched;
  if (!r->tl_have) { r->tl_have = 1; r->tl_level = v; r->tl_run = 1; return; }
  if (v == r->tl_level) { if (r->tl_run < 0xffffffffu) r->tl_run++; return; }
  if (r->tl_edges && r->tl_run == 3) r->tl_pulses3++;           /* (a run that began at an edge and ended at the next one) */
  r->tl_edges++; r->tl_level = v; r->tl_run = 1; }
/* the read's timing: the gaps between successive reads, over 2 ms and over 5 ms, and the longest */
static inline void mdj_rd_gap(mdj_rd_t *r, int64_t t) {
  if (r->reads) { int64_t g = t - r->t_last; if (g > 2000) r->gaps2++; if (g > 5000) r->gaps5++; if (g > (int64_t)r->gap_max) r->gap_max = (uint32_t)(g > 0x7fffffff ? 0x7fffffff : g); }
  r->t_last = t; r->reads++; }

/* ---- the LEDs, on the reader's thread ---- */
/* the record for `want`, as mdj_out_write builds it (set mask @0, clear mask @4, the mux @12: the stick unless the player says
 * otherwise), the difference from what the driver has, or the whole state the first time; written through wr (write(2) in the
 * player). 1 written, 0 nothing to write, -1 the driver refused it (o->have unchanged: tried again) */
static inline int mdj_rd_led_flush(mdj_out_t *o, uint32_t want, ssize_t (*wr)(int, const void *, size_t)) {
  uint32_t set, clear; if (!o->have_valid) { set = want; clear = ~want; } else { set = want & ~o->have; clear = o->have & ~want; }
  if (o->have_valid && !set && !clear) return 0;
  uint8_t b[MDJ_LED_BYTES]; memset(b, 0, sizeof b);
  b[0] = (uint8_t)set; b[1] = (uint8_t)(set >> 8); b[2] = (uint8_t)(set >> 16); b[3] = (uint8_t)(set >> 24);
  b[4] = (uint8_t)clear; b[5] = (uint8_t)(clear >> 8); b[6] = (uint8_t)(clear >> 16); b[7] = (uint8_t)(clear >> 24);
  b[12] = (uint8_t)(o->usb & 0xff); b[13] = (uint8_t)((o->usb >> 8) & 0xff);
  memcpy(o->last, b, sizeof b); o->writes++;
  if (o->keyb_fd >= 0 && (wr ? wr : write)(o->keyb_fd, b, MDJ_LED_BYTES) != MDJ_LED_BYTES) return -1;
  o->have = want; o->have_valid = 1; return 1; }

/* ---- the thread's loop ---- */
/* the reader's device and its two halves of the work. step runs under *mx for each record read (the deck lock: the player's
 * app_rd_step); led, under *mx too, answers 1 with the LEDs to write when the main loop has posted a state since the last call; stop
 * (under *mx) ends the loop; busy (under *mx; may be 0) is told the periods since its last call that found *mx held: skipped, without a
 * read, and kept, a record read and kept for the next period. rd, wr: read(2) and write(2), now: the monotonic clock in us, cns:
 * clock_nanosleep(2), unless a test gives its own */
typedef struct {
  int fd; pthread_mutex_t *mx; void *ctx; mdj_out_t *out;
  void (*step)(void *ctx, const mdj_input_t *in, int64_t t, int64_t dt);
  int (*led)(void *ctx, uint32_t *want);
  int (*stop)(void *ctx);
  void (*failed)(void *ctx);                                        /* under *mx: a read that gave no whole record */
  void (*busy)(void *ctx, uint32_t skipped, uint32_t kept);         /* under *mx: the periods that found it held since the last call */
  void (*pace)(void *ctx, uint32_t fast, uint32_t slow);            /* under *mx (may be 0): the periods at 1 ms and at the slow pace since the last call */
  void (*tick)(void *ctx, int64_t t);                               /* (test player 6f2) NOT under *mx (may be 0): each period that read, after the lock is let
                                                                     * go, its time (the per-frame record's own counts of this thread: mdj_player.c) */
  ssize_t (*rd)(int, void *, size_t); ssize_t (*wr)(int, const void *, size_t);
  int64_t (*now)(void);
  int (*cns)(clockid_t, int, const struct timespec *, struct timespec *);
  uint32_t period_us, slow_us, active_us;                           /* 0: MDJ_RD_PERIOD_US, MDJ_RD_SLOW_US, MDJ_RD_ACTIVE_US */
} mdj_rd_dev_t;
/* sleep until the next point of the grid (it stays on its grid; after a stall of more than a period it starts a new one, so a late
 * reader never reads in a burst: a stall of two to three periods inside one gives it at most two reads at once, the independent check
 * of 6a's follow-up found; FINDINGS Addendum 82 §2). now: the period's one reading of the clock, taken at its start. An absolute sleep refused for any
 * reason but a signal (the stock kernel has clock_nanosleep, ARM 265: not expected) becomes a period's relative sleep, never a spin */
__attribute__((noinline,unused)) static void mdj_rd_wait(int64_t *next, int64_t now, uint32_t period, int (*cns)(clockid_t, int, const struct timespec *, struct timespec *)) {
  *next += period; if (*next < now - (int64_t)period) *next = now + period;
  struct timespec ts; ts.tv_sec = (time_t)(*next / 1000000); ts.tv_nsec = (long)(*next % 1000000) * 1000;
  int e; while ((e = (cns ? cns : clock_nanosleep)(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, 0)) == EINTR) {}
  if (e) { struct timespec r; r.tv_sec = (time_t)(period / 1000000); r.tv_nsec = (long)(period % 1000000) * 1000; while (nanosleep(&r, &r) != 0 && errno == EINTR) {} } }
__attribute__((noinline,unused)) static int64_t mdj_rd_mono_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }
/* the loop, a period at a time: one reading of the clock; the device read first (test player 6g, DECISIONS Q200: no system call under the
 * lock), then the deck lock TRIED, never waited for (DECISIONS Q157: a reader blocked on it would lend its priority to whoever holds it);
 * held, the record is kept whole and stepped, with its own time, in the first period that gets the lock, before any other read (the driver
 * keeps what a read would take meanwhile: above); free, the record is stepped under it, the LEDs written after it. (Before test player 6g
 * the lock was probed first and a period that found it held skipped the read; skipped stays 0 now, busy still told it.) The period (DECISIONS Q160): 1 ms while the jog is
 * active — a record read with a count, the touch line up, or the touch line changed, within the last MDJ_RD_ACTIVE_US — else the slow pace;
 * each record's activity is seen as it is read, so the period after it is already 1 ms. Returns when stop says so (never early on an error:
 * a read that fails is counted and the next one tried a period later) */
static inline void mdj_rd_loop(mdj_rd_dev_t *d) {
  ssize_t (*rd)(int, void *, size_t) = d->rd ? d->rd : read;
  int64_t (*now)(void) = d->now ? d->now : mdj_rd_mono_us;
  uint32_t fast = d->period_us ? d->period_us : MDJ_RD_PERIOD_US, slow = d->slow_us ? d->slow_us : MDJ_RD_SLOW_US, hold = d->active_us ? d->active_us : MDJ_RD_ACTIVE_US;
  if (slow < fast) slow = fast;
  int64_t next = now(), last = next, retry_at = 0, t_rec = 0, t_act = next - (int64_t)hold - 1;
  uint32_t want = 0, skipped = 0, kept = 0, nfast = 0, nslow = 0; int led = 0, have = 0, touched = 0; ssize_t n = 0;
  uint8_t rec[MDJ_KEYB_REC]; mdj_input_t in; memset(&in, 0, sizeof in);
  for (;;) {
    int64_t t = now(); uint32_t period;
    if (!have) {                                                    /* read first (test player 6g, DECISIONS Q200): the record and its time this period, whatever
                                                                     * the lock; kept whole below while the lock is held (Q157's probe first skipped the read) */
      n = rd(d->fd, rec, MDJ_KEYB_REC); t_rec = t; have = 1;
      if (n == MDJ_KEYB_REC) { mdj_input_decode(rec, &in); if (in.jog || in.touched || in.touched != touched) t_act = t; touched = in.touched; } }   /* (the jog active) */
    period = t - t_act <= (int64_t)hold ? fast : slow; if (period == fast) nfast++; else nslow++;
    if (pthread_mutex_trylock(d->mx)) { kept++; mdj_rd_wait(&next, t, period, d->cns); continue; }
    if (d->stop(d->ctx)) { pthread_mutex_unlock(d->mx); return; }
    if ((skipped || kept) && d->busy) { d->busy(d->ctx, skipped, kept); skipped = kept = 0; }
    if (d->pace) { d->pace(d->ctx, nfast, nslow); nfast = nslow = 0; }
    if (n == MDJ_KEYB_REC) { d->step(d->ctx, &in, t_rec, t_rec - last); last = t_rec; }
    else if (d->failed) d->failed(d->ctx);
    have = 0;
    uint32_t w; if (d->led(d->ctx, &w)) { want = w; led = 1; retry_at = 0; }
    pthread_mutex_unlock(d->mx);
    if (d->tick) d->tick(d->ctx, t);
    if (led && t >= retry_at) { if (mdj_rd_led_flush(d->out, want, d->wr) < 0) retry_at = t + MDJ_RD_LED_RETRY_US; else led = 0; }
    mdj_rd_wait(&next, t, period, d->cns); } }
#endif
