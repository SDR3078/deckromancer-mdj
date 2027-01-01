/* mdj_decprio.h — the decoder thread's priority: it hurries only while the sound is about to run out.
 *
 * The decoder fills the window of decoded sound around the playhead (mdj_pcm.h). After a load that is 2 to 3 s of work
 * for the unit's one core, after a far jump 3 to 4 s. So it runs at nice 10, below the main loop, and the screen and
 * the keys go on meanwhile. But at nice 10 a single busy thread at nice 0 leaves it a tenth of the core (the kernel
 * weighs them 110 to 1024), and an MP3 at its own speed needs 5 to 15 %. The window would run dry, and the sound
 * stutter. So while the decoder is urgent it runs at nice -5 (weight 3121). One such thread then takes a quarter of the
 * core from it at most, and four of them 57 %. The main loop still gets the quarter that it needs: 27 %, measured on
 * the unit.
 *
 * It is urgent (mdj_dec_urgent; rule U in the records and the log, DECISIONS Q217) while
 *   - the window is to be moved, or a jump that is coming has not all of its sound yet (seek_req: mdj_pcm_urgent);
 *   - the playhead stands outside what is decoded, short of the track's end: silence, now or next;
 *   - less than 1 s is decoded ahead of it, where the track goes on. Once urgent, it stays so until 1.5 s are;
 *   - the deck's transport plays backwards (REV, or SEARCH back), and less than 7 s are decoded behind the playhead
 *     where more of the track lies there. Decoding backwards takes about a fifth of the core. At nice 10, beside one
 *     busy thread, REV went silent for seconds on the model of the unit's core. A platter that turns back hurries
 *     nobody: that is Sander's choice (DECISIONS Q221).
 *
 * Two threads set the level. The decoder does it before each step of its work (mdj_decprio_update). But one step at
 * nice 10 can take longer than the sound lasts that a cue point has ready: 1 s from a hot cue on (0.544 s above 48
 * kHz), 0.544 s from a memory cue. So the main loop looks as well, once a pass, about every 2 ms, and raises the level
 * at once (mdj_decprio_kick). No lock is taken.
 *
 * The decoder never runs in real time (SCHED_FIFO), for it allocates: a real-time thread that spins on the allocator's
 * lock keeps off the very thread that holds it, and eats the time that the audio thread needs (SAFETY D5). A level
 * below 0 needs root (CAP_SYS_NICE), which the player has on the unit. Elsewhere the call fails, and the thread stays
 * where it was. The simulator has no such thread: it decodes by itself. tests/decprio_test.c */
#ifndef MDJ_DECPRIO_H
#define MDJ_DECPRIO_H
#include <stdint.h>
#include <sys/resource.h>
#include "../common/mdj_thread.h" /* MDJ_LOAD, MDJ_STORE */
#ifndef MDJ_DEC_NICE_URGENT
#define MDJ_DEC_NICE_URGENT (-5)
#endif
#define MDJ_DEC_NICE_BG 10
#ifndef MDJ_DEC_SETPRIO
/* (tests/decprio_test.c records the calls) */
#define MDJ_DEC_SETPRIO(tid, nice) setpriority(PRIO_PROCESS, (id_t)(tid), (nice))
#endif

/* 1 while the decoder is to hurry: this file's head says when. The numbers are the window's own (mdj_pcm_t), read
 * without a lock: a hint is enough here. near: the window's near margin, 2 s; behind_lo: its 7 s. back: the transport
 * plays backwards. was: the last answer */
static inline int mdj_dec_urgent(int seek_req, uint32_t want, uint32_t base, uint32_t len, uint32_t total,
                                 uint32_t near, uint32_t behind_lo, uint32_t keep_behind, int back, int was) {
  if (seek_req)
    return 1;
  uint32_t top = base + len;
  /* outside what is decoded: silence now or next */
  if (want < base || (want >= top && top < total))
    return 1;
  /* parked at the track's end */
  if (want >= top)
    return 0;
  uint32_t ahead = top - want, behind = want - base, floor = want > keep_behind ? want - keep_behind : 0;
  /* (whether the window has room behind is no question here: the fill step makes it) */
  return (top < total && ahead < (was ? near / 4 * 3 : near / 2)) || (back && base > floor && behind < behind_lo);
}

static inline int mdj_dec_nice(int urgent) {
  return urgent ? MDJ_DEC_NICE_URGENT : MDJ_DEC_NICE_BG;
}

/* what the two threads share. The decoder thread writes urgent, stretches, near and kicks_seen, the main loop kicks and
 * back, and each reads the other's with MDJ_LOAD. A run zeroes it once: the counts go on across loads.
 *   tid         the decoder thread, which writes it as it starts; 0 while there is none (the main loop, after the join)
 *   urgent      the decoder's last answer
 *   stretches   how often it became urgent
 *   near        the window's near margin
 *   kicks       how often the main loop raised the level, and kicks_seen how many of them the decoder has judged
 *   back        1 while the deck's transport plays backwards (mdj_deck_back), written once a pass */
typedef struct {
  int tid, urgent;
  uint32_t stretches, near, kicks, kicks_seen;
  int back;
} mdj_decprio_t;

static inline void mdj_decprio_init(mdj_decprio_t *s, int tid) {
  s->urgent = 0;
  s->kicks_seen = MDJ_LOAD(s->kicks);
  MDJ_DEC_SETPRIO(tid, mdj_dec_nice(0));
  MDJ_STORE(s->tid, tid); /* (the id last: no kick before its own nice 10) */
}

/* the decoder's own, before each step: the level for the window as it stands. It is set when the answer changes, and
 * after a kick, whose level goes again when the answer is no. A kick that is not judged yet counts as urgent: what was
 * raised at 0.9 s ahead stays so until 1.5 s. On the way down the level is lowered first and `urgent` written after. A
 * kick comes only while `urgent` is 0, so none can come before the lowering and be lost */
static inline void mdj_decprio_update(mdj_decprio_t *s, int seek_req, uint32_t want, uint32_t base, uint32_t len,
                                      uint32_t total, uint32_t behind_lo, uint32_t keep_behind) {
  uint32_t k = MDJ_LOAD(s->kicks);
  int u = mdj_dec_urgent(seek_req, want, base, len, total, s->near, behind_lo, keep_behind, MDJ_LOAD(s->back),
                         s->urgent || k != s->kicks_seen);
  if (u == s->urgent && (u || k == s->kicks_seen))
    return;
  if (u) {
    if (!s->urgent)
      MDJ_STORE(s->stretches, MDJ_LOAD(s->stretches) + 1);
    MDJ_STORE(s->urgent, 1);
    MDJ_DEC_SETPRIO(s->tid, MDJ_DEC_NICE_URGENT);
  } else {
    MDJ_DEC_SETPRIO(s->tid, MDJ_DEC_NICE_BG);
    MDJ_STORE(s->urgent, 0);
  }
  MDJ_STORE(s->kicks_seen, k);
}

/* the main loop's, once a pass: raises the decoder's level at once, where the decoder's next look would say the same,
 * for the first three reasons at this file's head. It raises only a decoder thread at its background level that has
 * judged the last kick. 1 when it did. Not for the fourth reason: on the model of the unit's core a kick changed
 * nothing while the track plays backwards (SEARCH back within 1 %), for the decoder looks in time by itself. FINDINGS
 * Addendum 86 §14 */
static inline int mdj_decprio_kick(mdj_decprio_t *s, int seek_req, uint32_t want, uint32_t base, uint32_t len,
                                   uint32_t total) {
  int tid = MDJ_LOAD(s->tid);
  uint32_t k = MDJ_LOAD(s->kicks), top = base + len, nr = MDJ_LOAD(s->near);
  if (tid <= 0 || MDJ_LOAD(s->urgent) || k != MDJ_LOAD(s->kicks_seen))
    return 0;
  if (!seek_req && want >= base && (top >= total || (want < top && top - want >= nr / 2)))
    return 0;
  MDJ_DEC_SETPRIO(tid, MDJ_DEC_NICE_URGENT);
  MDJ_STORE(s->kicks, k + 1);
  return 1;
}

/* 1 while the decoder thread is at its urgent level: urgent by its own answer, or raised by a kick that it has not
 * judged yet (the per-frame record's flags, mdj_framerec.h) */
static inline int mdj_decprio_high(mdj_decprio_t *s) {
  return MDJ_LOAD(s->urgent) || MDJ_LOAD(s->kicks) != MDJ_LOAD(s->kicks_seen);
}
#endif
