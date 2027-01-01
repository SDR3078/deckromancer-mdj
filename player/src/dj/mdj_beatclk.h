/* mdj_beatclk.h — the master's beat, as a clock of our own.
 *
 * What holds. We know the master's beat from its beat packets. A packet can come late (the sender's thread, the
 * network); it can never come early. So the earliest packets tell the truth:
 *   early      the clock goes there at once;
 *   near       within a millisecond (two for a rough master): averaged in, an eighth a beat;
 *   late       doubted. One late packet says nothing. When the last two were all late (three for a rough master), the
 *              master has fallen back, and the clock goes to the least late of them;
 *   far off    25 ms or more: a jump (a hot cue off the beat, a loop), believed when the next packet agrees with it.
 * All that holds for one packet a beat. A network that doubles packets, or holds beats back and lets them go together,
 * breaks it:
 *   again      within half a beat of the packet before it: no witness of its own. In time, it ends the doubt a jump
 *              waits in; else it says nothing;
 *   early after a gap (a beat or more did not come): maybe an older beat's. It waits for the next one to agree, as a
 *   jump does.
 * Between packets, and without them, the clock runs on at the tempo the master states.
 *
 * A rough master is one that often sends a single packet late: our own units up to A63 do (15-18 % of their beats more
 * than 2 ms). It is told from a punctual one (our units from A64 on, a DJM mixer) by just that, and is believed a
 * little later and followed a little slower. A CDJ-2000nexus, which sends on a raster of about 3 ms, can fall on either
 * side: both ways follow it well.
 *
 * Times are true microseconds (mdj_tclk.h). The main loop's. Integers; no allocation, no lock, no system call, no
 * print. tests/beatclk_test.c alone, tests/syncclock_test.c between two units. The record, with the other ways that
 * were tried: FINDINGS Addendum 100 §6 */
#ifndef MDJ_BEATCLK_H
#define MDJ_BEATCLK_H
#include <stdint.h>
#include <string.h>

#define MDJ_BC_NEAR_US       1000  /* near: a punctual master's packet */
#define MDJ_BC_NEAR_ROUGH_US 2000  /* ... a rough one's */
#define MDJ_BC_JUMP_US       25000 /* far off */
#define MDJ_BC_AGREE_US      10000 /* two far ones this close together are one jump */
/* a near packet moves the clock by an eighth (by a running mean until there are eight) */
#define MDJ_BC_AVERAGE       8
/* a new clock, until its fourth packet: an earlier one is taken whole, a later one shared */
#define MDJ_BC_NEW           4
#define MDJ_BC_LOST_BEATS    32 /* no packet for this many beats: the clock begins again */
/* 20 and 600 BPM, x100: outside them there is no clock. A packet can state any tempo, 0.01 BPM too */
#define MDJ_BC_BPM_LOW       2000
#define MDJ_BC_BPM_HIGH      60000
#define MDJ_BC_ALONE_US      1500 /* roughness, 0 to 200: a single packet later than this adds to it, */
#define MDJ_BC_ROUGH_UP      24   /* ... so much, and any other packet takes 1 off: rough is who sends one in 25 late */
#define MDJ_BC_ROUGH_ON      40   /* ... from here on a master is one */
#define MDJ_BC_ROUGH_START   100  /* ... and so is one just heard, for its first 60 beats */
#define MDJ_BC_ROUGH_MOST    200
#define MDJ_BC_HOLD_Q16      983 /* the hold's most: 1.5 % of the tempo */

/* what a packet did (mdj_bc_beat) */
enum {
  MDJ_BC_NONE = 0, /* nothing: there is no clock, or this packet is no witness of its own */
  MDJ_BC_STARTED,
  MDJ_BC_AVERAGED,
  MDJ_BC_MOVED,
  MDJ_BC_DOUBTED,
  MDJ_BC_JUMPED
};

#define MDJ_BC_NOPHASE 0x7fffffff /* no clock: no phase (mdj_bc_err, mdj_bc_play_err) */

typedef struct {
  int64_t beat_us;   /* the clock's last beat */
  int64_t len_us;    /* a beat's length at its tempo */
  int64_t packet_us; /* when the last packet came */
  uint32_t bpm100;   /* its tempo: the master's as last stated, x100 (0: none, so no clock) */
  int32_t late_us;   /* how late the last packet was, against the clock as it stood then (below 0: early) */
  /* the packets before the next one, the newest first: how late, against the clock as it stands now */
  int32_t before[2];
  int32_t jump_us; /* a jump that waits for its second packet: how far off its first was */
  uint8_t jump;    /* ... there is one */
  uint8_t nbefore; /* how many of `before` are known */
  uint8_t n;       /* packets taken in, up to MDJ_BC_AVERAGE; 0: no clock */
  uint8_t rough;   /* the roughness. The player's own: kept when its clock begins again */
} mdj_beatclk_t;

/* a player heard for the first time */
static inline void mdj_bc_init(mdj_beatclk_t *c) {
  memset(c, 0, sizeof *c);
  c->rough = MDJ_BC_ROUGH_START;
}

/* no clock any more (the master stopped): the next packet begins one */
static inline void mdj_bc_stop(mdj_beatclk_t *c) {
  c->n = 0;
  c->nbefore = 0;
  c->jump = 0;
}

static inline int mdj_bc_runs(const mdj_beatclk_t *c) {
  return c->n && c->bpm100;
}

static inline int mdj_bc_is_rough(const mdj_beatclk_t *c) {
  return c->rough >= MDJ_BC_ROUGH_ON;
}

static inline int32_t mdj_bc_near(const mdj_beatclk_t *c) {
  return mdj_bc_is_rough(c) ? MDJ_BC_NEAR_ROUGH_US : MDJ_BC_NEAR_US;
}

/* the master states a tempo at time now_us: the beat under way goes on from where it is, at the new one */
__attribute__((noinline, unused)) static void mdj_bc_tempo(mdj_beatclk_t *c, uint32_t bpm100, int64_t now_us) {
  if (bpm100 == c->bpm100)
    return;
  if (bpm100 < MDJ_BC_BPM_LOW || bpm100 > MDJ_BC_BPM_HIGH) {
    mdj_bc_stop(c);
    c->bpm100 = 0;
    return;
  }
  int64_t since = now_us - c->beat_us;
  if (mdj_bc_runs(c) && since > 0)
    c->beat_us = now_us - since * (int64_t)c->bpm100 / (int64_t)bpm100;
  c->bpm100 = bpm100;
  c->len_us = (6000000000ll + bpm100 / 2) / bpm100;
}

/* ---- one packet: mdj_bc_beat, and its steps ---- */
static inline int mdj_bc_start(mdj_beatclk_t *c, int64_t at_us) {
  mdj_bc_stop(c);
  c->beat_us = at_us;
  c->late_us = 0;
  c->n = 1;
  return MDJ_BC_STARTED;
}

/* far off. The first waits, and the clock runs on as it was; a second that agrees is a jump: the clock goes to the
 * earlier of the two */
static inline int mdj_bc_far(mdj_beatclk_t *c, int32_t late) {
  int32_t len = (int32_t)c->len_us;
  int32_t apart = late - c->jump_us;
  /* (half a beat off is as early as it is late: the two may lie on either side of that) */
  if (apart > len / 2)
    apart -= len;
  else if (apart < -len / 2)
    apart += len;
  if (c->jump && apart < MDJ_BC_AGREE_US && apart > -MDJ_BC_AGREE_US) {
    c->beat_us += apart < 0 ? late : late - apart;
    c->n = 2;
    c->nbefore = 0;
    c->jump = 0;
    return MDJ_BC_JUMPED;
  }
  c->jump = 1;
  c->jump_us = late;
  c->nbefore = 0;
  return MDJ_BC_DOUBTED;
}

/* the clock moved by this much, and the packet that moved it remembered against where it stands now */
static inline void mdj_bc_move(mdj_beatclk_t *c, int32_t late, int32_t by) {
  c->beat_us += by;
  c->before[1] = c->before[0] - by;
  c->before[0] = late - by;
  if (c->nbefore < 2)
    c->nbefore++;
}

/* a clock of fewer than four packets */
static inline int mdj_bc_young(mdj_beatclk_t *c, int32_t late) {
  c->n++;
  mdj_bc_move(c, late, late < 0 ? late : late / c->n);
  return MDJ_BC_AVERAGED;
}

/* a packet in time right after a late one: that one was late by itself, as a rough master's are. (A master that falls
 * back sends late after late: that says nothing of its roughness) */
static inline void mdj_bc_learn(mdj_beatclk_t *c, int32_t late) {
  int alone = late <= MDJ_BC_ALONE_US && c->nbefore && c->before[0] > MDJ_BC_ALONE_US;
  if (!alone) {
    if (c->rough)
      c->rough--;
    return;
  }
  c->rough = c->rough > MDJ_BC_ROUGH_MOST - MDJ_BC_ROUGH_UP ? MDJ_BC_ROUGH_MOST : (uint8_t)(c->rough + MDJ_BC_ROUGH_UP);
}

/* the least late of the last packets, this one included: as many as the master falling back needs; 0 when there are not
 * that many */
static inline int32_t mdj_bc_least_late(const mdj_beatclk_t *c, int32_t late, int rough) {
  int more = rough ? 2 : 1; /* (three in a row for a rough master, two for a punctual one) */
  if (c->nbefore < more)
    return 0;
  int32_t least = late;
  for (int i = 0; i < more; i++)
    if (c->before[i] < least)
      least = c->before[i];
  return least;
}

static inline int mdj_bc_known(mdj_beatclk_t *c, int32_t late) {
  int rough = mdj_bc_is_rough(c);
  int32_t near_us = mdj_bc_near(c);
  int did = MDJ_BC_AVERAGED;
  if (c->n < MDJ_BC_AVERAGE)
    c->n++;
  int32_t inside = late > near_us ? near_us : late < -near_us ? -near_us : late;
  int32_t by = inside / c->n; /* the last millisecond or two is averaged, whatever is beyond it taken or doubted: */
  if (late < -near_us) {
    by += late + near_us; /* early: taken */
    did = MDJ_BC_MOVED;
  } else if (late > near_us) {
    int32_t least = mdj_bc_least_late(c, late, rough);
    did = MDJ_BC_DOUBTED;
    if (least > near_us) { /* late, as the ones before: the master fell back. A rough one is followed half the way */
      by += rough ? (least - near_us) / 2 : least - near_us;
      did = MDJ_BC_MOVED;
    }
  }
  mdj_bc_learn(c, late);
  mdj_bc_move(c, late, by);
  return did;
}

/* a beat packet that came at at_us and states this tempo. What it did: MDJ_BC_* */
static inline int mdj_bc_beat(mdj_beatclk_t *c, int64_t at_us, uint32_t bpm100) {
  mdj_bc_tempo(c, bpm100, at_us);
  if (!c->bpm100)
    return MDJ_BC_NONE;
  int64_t gap = at_us - c->packet_us;
  int64_t since = at_us - c->beat_us;
  if (!c->n || since < -c->len_us / 2 || since > MDJ_BC_LOST_BEATS * c->len_us) {
    c->packet_us = at_us;
    return mdj_bc_start(c, at_us);
  }
  int64_t beats = (since + c->len_us / 2) / c->len_us;
  c->beat_us += beats * c->len_us; /* on to the beat this packet is for */
  int32_t late = (int32_t)(at_us - c->beat_us);
  int32_t near_us = mdj_bc_near(c);
  int near = late <= near_us && late >= -near_us;
  if (gap < c->len_us / 2) {
    if (near)
      c->jump = 0;
    return MDJ_BC_NONE;
  }
  c->packet_us = at_us;
  c->late_us = late;
  int older = late < -near_us && gap > c->len_us * 3 / 2 && c->n >= MDJ_BC_NEW; /* (maybe: early, and after a gap) */
  if (late >= MDJ_BC_JUMP_US || late <= -MDJ_BC_JUMP_US || older)
    return mdj_bc_far(c, late);
  c->jump = 0;
  if (c->n < MDJ_BC_NEW)
    return mdj_bc_young(c, late);
  return mdj_bc_known(c, late);
}

/* ---- what the follower asks ---- */
/* our beat's phase (a beat is 65,536) less the master's at now_us, whose last beat was at beat_us: to the nearest half
 * beat, + when we are ahead */
static inline int32_t mdj_bc_apart(const mdj_beatclk_t *c, uint32_t our_phase, int64_t beat_us, int64_t now_us) {
  if (!mdj_bc_runs(c))
    return MDJ_BC_NOPHASE;
  int64_t theirs = (now_us - beat_us) * 65536 / c->len_us;
  int32_t apart = (int32_t)(((int64_t)our_phase - theirs) & 0xffff);
  return apart >= 32768 ? apart - 65536 : apart;
}

/* ... by the clock */
static inline int32_t mdj_bc_err(const mdj_beatclk_t *c, uint32_t our_phase, int64_t now_us) {
  return mdj_bc_apart(c, our_phase, c->beat_us, now_us);
}

/* ... for PLAY, which moves the deck there at once: by the clock, but while a jump waits for its second packet by the
 * packet that saw it */
static inline int32_t mdj_bc_play_err(const mdj_beatclk_t *c, uint32_t our_phase, int64_t now_us) {
  return mdj_bc_apart(c, our_phase, c->jump ? c->packet_us : c->beat_us, now_us);
}

/* The hold: the correction of a deck that is on the beat, Q16 of its tempo. What the error has beyond a millisecond is
 * gone in a beat (two behind a rough master); the last millisecond goes eight times slower, for our own grid is in
 * whole milliseconds and answering those is the only ripple left. At most 1.5 % */
static inline int32_t mdj_bc_hold(const mdj_beatclk_t *c, int32_t err) {
  /* a millisecond, as a share of the beat (at most 600 BPM: 32 bits hold it) */
  int32_t ms = (int32_t)(c->bpm100 * 65536u / 6000000u);
  int32_t off = err < 0 ? -err : err;
  int32_t gentle = off <= ms ? off / 8 : ms / 8 + (off - ms);
  int32_t corr = mdj_bc_is_rough(c) ? gentle / 2 : gentle;
  if (corr > MDJ_BC_HOLD_Q16)
    corr = MDJ_BC_HOLD_Q16;
  return err > 0 ? -corr : corr;
}
#endif
