/* mdj_jogrec.h — the jog's recorder: every read of the control device in a session, to work on scratching at the desk.
 *
 * While /tmp/mdj_jogrec is there, the 1 ms reader (mdj_reader.h) stores each read: its time, the jog's count as the
 * driver gave it, the touch line. In between it stores the deck's state each time that changes. There is no sound in
 * it, and no name.
 *
 * The main loop maps a block of memory when the flag file appears. The reader only stores into it, under the deck lock.
 * When the file goes, the main loop ends the recording under the lock, writes the block to /tmp/mdj_jogrec.bin and lets
 * it go. A full block ends the recording there, and the file says so. Both files are in the unit's RAM, and nothing is
 * written that no flag asked for. tools/mdj_net.py fetches the file, tools/mdj_jogrec.py reads it. DECISIONS Q145
 *
 * The file, little-endian:
 *   header, MDJ_JR_HDR (64) bytes:
 *      0 char[8]  "MDJJOGR1"            the format (its version in the name)
 *      8 u32      64                    the header's size
 *     12 u32      12                    a record's size
 *     16 u32      n                     the records that follow
 *     20 u32      flags                 bit 0: the block filled and the recording stopped there (the reads after it are
 *                                       not in the file)
 *     24 u32      unit type             the driver's (0x0d the MDJ-900)
 *     28 u32      counts a turn         the jog's counts for one turn of the platter (MDJ_KEYMAP.txt JOG=, else the
 *                                       unit's: 3840 on the MDJ-900)
 *     32 i32      jog direction         JOG_DIR= (1 as the driver counts, -1 reversed): the counts below are the
 *                                       driver's, before it
 *     36 u32      platter rpm x 100     3333: one turn is 1.8 s at 1x
 *     40 u32      read period, us       1000, the reader's fast pace. It reads every 4 ms while the jog rests: go by
 *                                       the records' times
 *     44 u32      reads not recorded    after the block filled
 *     48 i64      t0, us                the monotonic clock at the first record (the records' times count from it)
 *     56 u32      0, reserved
 *     60 u32      0, reserved
 *   records, 12 bytes each:
 *      0 u32      t, us since t0
 *      4 u8       kind                  0 a read of /dev/keyb, 1 the deck's state
 *      5 u8       flags                 a read: bit 0 touched, bit 1 a count arrived (jog != 0)
 *                                       the state: bit 0 playing, bit 1 VINYL, bit 2 a track loaded, bit 3 KEYLOCK
 *                                       (master tempo), bit 4 REV, bits 5-6 the nudge's level: 1, the only one. Older
 *                                       files have 0 to 3
 *      6 i16      jog                   a read: the count since the read before, as the driver gave it; the state: 0
 *      8 i32      value                 a read: the time since the read before, us; the state: the tempo, 65536 = 1.0
 *                                       (the fader's, pitch Q16), 0 without a track
 * tests/jogrec_test.c */
#ifndef MDJ_JOGREC_H
#define MDJ_JOGREC_H
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/mman.h>
#include "../common/mdj_parts.h" /* mdj_put_le32 */
#include "../common/mdj_recfile.h"

#define MDJ_JR_MAGIC     "MDJJOGR1"
#define MDJ_JR_PERIOD_US 1000 /* for the header: the reader's fast pace */
#define MDJ_JR_HDR       64
#define MDJ_JR_REC       12
#define MDJ_JR_CAP       131072u /* records: 131 s at the fast pace, 1.5 MiB, mapped only while it records */
#define MDJ_JR_FULL      1u

enum { MDJ_JR_READ = 0, MDJ_JR_STATE = 1 };

typedef struct {
  uint32_t t;
  uint8_t kind, flags;
  int16_t jog;
  int32_t val;
} mdj_jr_rec_t;

_Static_assert(sizeof(mdj_jr_rec_t) == MDJ_JR_REC, "a record is 12 bytes");

typedef struct {
  /* the block, the records in it, and how many of them are reads */
  mdj_jr_rec_t *rec;
  uint32_t n, cap, n_read;
  uint8_t on, full, st_have, st_flags; /* it records; the block is full; the state recorded last */
  /* the tempo recorded last; the reads after the block was full */
  int32_t st_val;
  uint32_t lost;
  /* when the first record was */
  int64_t t0;
  uint8_t have_t0;
  /* the header's facts, as they were at the start */
  uint32_t unit, cpt, rpm, period;
  int32_t dir;
} mdj_jr_t;

/* ---- the reader's side, under the deck lock: no allocation, no system call ---- */
__attribute__((noinline, unused)) static void mdj_jr_put(mdj_jr_t *j, int64_t t, uint8_t kind, uint8_t flags,
                                                         int16_t jog, int32_t val) {
  if (!j->on)
    return;
  /* (full: it is only counted) */
  if (j->n >= j->cap) {
    j->full = 1;
    j->lost++;
    return;
  }
  if (!j->have_t0) {
    j->have_t0 = 1;
    j->t0 = t;
  }
  int64_t dt = t - j->t0;
  mdj_jr_rec_t *r = &j->rec[j->n++];
  r->t = (uint32_t)(dt < 0 ? 0 : dt > 0xffffffffll ? 0xffffffffu : dt);
  r->kind = kind;
  r->flags = flags;
  r->jog = jog;
  r->val = val;
  if (kind == MDJ_JR_READ)
    j->n_read++;
}

/* one read: its time, the driver's count, the touch line, the time since the read before */
static inline void mdj_jr_read(mdj_jr_t *j, int64_t t, int jog, int touched, int64_t dt) {
  if (!j->on)
    return;
  mdj_jr_put(j, t, MDJ_JR_READ, (uint8_t)((touched ? 1 : 0) | (jog ? 2 : 0)),
             (int16_t)(jog > 32767    ? 32767
                       : jog < -32768 ? -32768
                                      : jog),
             (int32_t)(dt < 0            ? 0
                       : dt > 0x7fffffff ? 0x7fffffff
                                         : dt));
}

/* the deck's state at a read: stored only when it differs from the one stored last. level: the nudge's */
static inline void mdj_jr_state(mdj_jr_t *j, int64_t t, int loaded, int playing, int vinyl, int keylock, int rev,
                                int32_t tempo_q16, int level) {
  if (!j->on)
    return;
  uint8_t f = (uint8_t)((playing ? 1 : 0) | (vinyl ? 2 : 0) | (loaded ? 4 : 0) | (keylock ? 8 : 0) | (rev ? 16 : 0) |
                        ((level & 3) << 5));
  int32_t v = loaded ? tempo_q16 : 0;
  if (j->st_have && f == j->st_flags && v == j->st_val)
    return;
  /* (full: counted, and not taken for the state stored last) */
  if (j->n >= j->cap) {
    mdj_jr_put(j, t, MDJ_JR_STATE, f, 0, v);
    return;
  }
  j->st_have = 1;
  j->st_flags = f;
  j->st_val = v;
  mdj_jr_put(j, t, MDJ_JR_STATE, f, 0, v);
}

/* ---- the main loop's side ---- */
/* begins, under the lock, in a block of cap records */
static inline void mdj_jr_begin(mdj_jr_t *j, mdj_jr_rec_t *block, uint32_t cap, uint32_t unit, uint32_t cpt,
                                int32_t dir, uint32_t rpm, uint32_t period) {
  memset(j, 0, sizeof *j);
  j->rec = block;
  j->cap = cap;
  j->unit = unit;
  j->cpt = cpt;
  j->dir = dir;
  j->rpm = rpm;
  j->period = period;
  j->on = 1;
}

/* ends, under the lock: the reader stores nothing from here on, and the block is the main loop's */
static inline void mdj_jr_end(mdj_jr_t *j) {
  j->on = 0;
}

static inline void mdj_jr_header(const mdj_jr_t *j, uint8_t h[MDJ_JR_HDR]) {
  memset(h, 0, MDJ_JR_HDR);
  memcpy(h, MDJ_JR_MAGIC, 8);
  mdj_put_le32(h + 8, MDJ_JR_HDR);
  mdj_put_le32(h + 12, MDJ_JR_REC);
  mdj_put_le32(h + 16, j->n);
  mdj_put_le32(h + 20, j->full ? MDJ_JR_FULL : 0);
  mdj_put_le32(h + 24, j->unit);
  mdj_put_le32(h + 28, j->cpt);
  mdj_put_le32(h + 32, (uint32_t)j->dir);
  mdj_put_le32(h + 36, j->rpm);
  mdj_put_le32(h + 40, j->period);
  mdj_put_le32(h + 44, j->lost);
  mdj_put_le32(h + 48, (uint32_t)((uint64_t)j->t0 & 0xffffffffu));
  mdj_put_le32(h + 52, (uint32_t)((uint64_t)j->t0 >> 32));
}

static inline void mdj_jr_pack(const mdj_jr_rec_t *r, uint8_t o[MDJ_JR_REC]) {
  mdj_put_le32(o, r->t);
  o[4] = r->kind;
  o[5] = r->flags;
  o[6] = (uint8_t)((uint16_t)r->jog & 0xff);
  o[7] = (uint8_t)((uint16_t)r->jog >> 8);
  mdj_put_le32(o + 8, (uint32_t)r->val);
}

/* writes the file (mdj_rec_open), without the lock, after mdj_jr_end. The bytes written, or -1 and errno */
static inline long mdj_jr_write(const mdj_jr_t *j, const char *path) {
  int fd = mdj_rec_open(path);
  if (fd < 0)
    return -1;
  uint8_t h[MDJ_JR_HDR];
  mdj_jr_header(j, h);
  long total = MDJ_JR_HDR;
  if (mdj_rec_write(fd, h, sizeof h))
    return -1;
  uint8_t b[MDJ_JR_REC * 256];
  uint32_t k = 0;
  for (uint32_t i = 0; i < j->n; i++) {
    mdj_jr_pack(&j->rec[i], b + (size_t)k * MDJ_JR_REC);
    if (++k == 256 || i + 1 == j->n) {
      if (mdj_rec_write(fd, b, (size_t)k * MDJ_JR_REC))
        return -1;
      total += (long)k * MDJ_JR_REC;
      k = 0;
    }
  }
  if (close(fd) != 0)
    return -1;
  return total;
}

/* a block of cap records, or 0 (mdj_rec_map): the reader never waits for a page of it */
static inline mdj_jr_rec_t *mdj_jr_map(uint32_t cap) {
  return mdj_rec_map((size_t)cap * sizeof(mdj_jr_rec_t));
}

static inline void mdj_jr_unmap(mdj_jr_rec_t *b, uint32_t cap) {
  if (b)
    munmap(b, (size_t)cap * sizeof(mdj_jr_rec_t));
}

/* the main loop's step, every 100 ms on the unit. flag: is the flag file there? It maps the block and then begins,
 * under the lock; it ends under the lock, and then writes the file and unmaps. What it did: 0 nothing; 1 begun; 2 ended
 * and written (*written: the bytes, or -1); 3 there was no memory, and the next step tries again; 4 the block has just
 * become full */
typedef struct {
  mdj_jr_rec_t *block;
  uint32_t cap;
  uint8_t said_full;
} mdj_jr_poll_t;

static inline int mdj_jr_poll(mdj_jr_t *j, mdj_jr_poll_t *p, pthread_mutex_t *mx, int flag, const char *out,
                              uint32_t cap, uint32_t unit, uint32_t cpt, int32_t dir, uint32_t rpm, long *written) {
  if (flag && !p->block) {
    mdj_jr_rec_t *b = mdj_jr_map(cap);
    if (!b)
      return 3;
    pthread_mutex_lock(mx);
    mdj_jr_begin(j, b, cap, unit, cpt, dir, rpm, MDJ_JR_PERIOD_US);
    pthread_mutex_unlock(mx);
    p->block = b;
    p->cap = cap;
    p->said_full = 0;
    return 1;
  }
  if (!flag && p->block) {
    pthread_mutex_lock(mx);
    mdj_jr_end(j);
    pthread_mutex_unlock(mx);
    long w = mdj_jr_write(j, out);
    if (written)
      *written = w;
    mdj_jr_unmap(p->block, p->cap);
    pthread_mutex_lock(mx);
    j->rec = 0;
    j->cap = 0;
    pthread_mutex_unlock(mx);
    p->block = 0;
    return 2;
  }
  if (p->block && !p->said_full) {
    pthread_mutex_lock(mx);
    int f = j->full;
    pthread_mutex_unlock(mx);
    if (f) {
      p->said_full = 1;
      return 4;
    }
  }
  return 0;
}
#endif
