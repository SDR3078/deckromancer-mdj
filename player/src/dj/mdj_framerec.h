/* mdj_framerec.h — the per-frame record: what the screen, the decoder and the audio thread did at each frame of a
 * session.
 *
 * While /tmp/mdj_framerec is there, the main loop keeps a record of each frame that it draws, and once a second one of
 * the threads' own time on the processor. It is for finding out why the screen stands still at times. There is no sound
 * in it, and no name.
 *
 * The records go into a ring that the main loop maps when the flag file appears. When it is full, the oldest go, and
 * the file says how many. Only the main loop writes there. The other threads just count, each in words of its own,
 * without a lock, an allocation or a print (g_fr_dec, g_fr_au, g_fr_ru: mdj_player.c). When the flag goes, the main
 * loop writes the ring to /tmp/mdj_framerec.bin, the oldest first, and lets it go. Both files are in the unit's RAM,
 * and nothing is written that no flag asked for. tools/mdj_net.py fetches the file, tools/mdj_framerec.py reads it.
 * DECISIONS Q200
 *
 * The file, little-endian:
 *   header, MDJ_FR_HDR (64) bytes:
 *      0 char[8]  "MDJFRAM1"            the format (its version in the name)
 *      8 u32      64                    the header's size
 *     12 u32      64                    a record's size
 *     16 u32      n                     the records that follow, oldest first
 *     20 u32      flags                 bit 0: the ring was full and its oldest records were overwritten
 *     24 u32      lost                  the records overwritten
 *     28 u32      cap                   the ring's records
 *     32 u32      unit type             the driver's (0x0d the MDJ-900)
 *     36 u32      0, reserved
 *     40 i64      t0, us                the monotonic clock (the sim's: its own) at the first record; the records'
 *                                       times count from it
 *     48 u32[4]   0, reserved
 *   records, 64 bytes each; byte 4 says which:
 *     a frame (kind 0):
 *      0 u32      t                     the frame's start (its drawing begun), us since t0
 *      4 u8       kind                  0
 *      5 u8       flags                 bit 0 the decoder at its urgent level at the frame's start (mdj_decprio_high),
 *                                       bit 1 at its end, bit 2 a hand on the platter (touched), bit 3 the platter
 *                                       coasting (a let-go spin), bit 4 KEYLOCK (master tempo), bit 5 playing, bit 6
 *                                       the deck screen drawn (the browser else: the deck's fields 0), bit 7 the frame
 *                                       flipped
 *      6 u8       rule                  when the decoder hurries: 'U', mdj_decprio.h's rule. (Older files also have the
 *                                       rules 'A', 'B' and 'N')
 *      7 u8       step                  the decoder's last step's kind (mdj_pcm.h's MDJ_PCM_K_*: 0 idle, 1 forward, 2
 *                                       back-fill, 3 a re-centre, 4 a pre-roll copied into the window, 5 a pre-roll's
 *                                       part from the point on, 6 a piece of a before part decoded, 7 a before part
 *                                       copied from the window, 8 the slip shadow's pre-roll)
 *      8 u32      since                 us since the last frame's start (0: the first)
 *     12 u32      flip                  us from the frame's first store to its flip (0: not flipped)
 *     16 u32      detail                us from the frame's start to the detail waveform drawn (0xffffffff: not drawn)
 *     20 u32      overview              ... to the overview drawn (0xffffffff: not drawn)
 *     24 u32      drawn                 ... to the drawing's end, just before the flip
 *     28 u16      steps                 the decoder's steps since the last frame's flip (to this one's)
 *     30 u16      renders               the audio thread's periods rendered since then
 *     32 u32      dec_us                the decoder's steps' wall time since then, us
 *     36 u32      io_us                 the part of it reading the stick (the source's reads), us
 *     40 u32      render_max_us         the longest period rendered since then, its wait for the deck lock included, us
 *     44 u16      ahead_cs              decoded ahead of the playhead at the frame's start, hundredths of a second (of
 *                                       the source)
 *     46 u16      behind_cs             ... behind it
 *     48 u16      underruns             the window's underruns since the last frame's flip
 *     50 u16      recentres             the window's re-centres so far (a far jump: the low 16 bits; a copy counts too)
 *     52 u32      jump                  the deck's jump counter (jump_gen: every relocation)
 *     56 i32      rate                  the clock's rate, 65536 = 1x forwards (negative: backwards), at the frame's
 *                                       drawing
 *     60 u16      copies                pre-rolls copied into the window at a far jump so far (the low 16 bits)
 *     62 u16      stops                 the deck's renders that the silent stop held silent since the last frame
 *                                       (mdj_engine.h: backwards at the window's edge). Files of the first version have
 *                                       0
 *     once a second (kind 1), each thread's own counts (getrusage, RUSAGE_THREAD) since it began, as the thread last
 *     read them:
 *      0 u32      t                     us since t0
 *      4 u8       kind                  1
 *      5 u8       flags                 bit 0 the 1 ms reader's counts follow, bit 1 the audio thread's (0: not
 *                                       running)
 *      6 u8[2]    0
 *      8 u32      the main loop's involuntary context switches
 *     12 u32      the main loop's voluntary ones
 *     16 u32      the main loop's CPU time, ms (user + system)
 *     20 u32      the decoder's involuntary context switches
 *     24 u32      the decoder's voluntary ones
 *     28 u32      0
 *     32 u32      the decoder's CPU time, ms
 *     36 u32      the 1 ms reader's involuntary context switches, 40 its voluntary ones, 44 its CPU time, ms
 *     48 u32      the audio thread's involuntary context switches, 52 its voluntary ones, 56 its CPU time, ms
 *                 (both read by the thread itself, once a second, outside the deck lock)
 *     60..63      0
 * tests/framerec_test.c */
#ifndef MDJ_FRAMEREC_H
#define MDJ_FRAMEREC_H
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../common/mdj_recfile.h"

#define MDJ_FR_MAGIC   "MDJFRAM1"
#define MDJ_FR_HDR     64
#define MDJ_FR_REC     64
/* records: 4.5 minutes at 30 frames a second, 512 KiB, mapped only while it records */
#define MDJ_FR_CAP     8192u
#define MDJ_FR_WRAPPED 1u
#define MDJ_FR_NONE    0xffffffffu /* this checkpoint was not reached */

enum { MDJ_FR_FRAME = 0, MDJ_FR_SECOND = 1 };

enum {
  MDJ_FR_URG0 = 1,
  MDJ_FR_URG1 = 2,
  MDJ_FR_TOUCHED = 4,
  MDJ_FR_COAST = 8,
  MDJ_FR_KEYLOCK = 16,
  MDJ_FR_PLAYING = 32,
  MDJ_FR_DECK = 64,
  MDJ_FR_FLIPPED = 128
};

typedef struct {
  uint32_t t;
  uint8_t kind, flags, rule, step;
  uint32_t since, flip, ck[3];
  uint16_t steps, renders;
  uint32_t dec_us, io_us, render_max_us;
  uint16_t ahead_cs, behind_cs, underruns, recentres;
  uint32_t jump;
  int32_t rate;
  uint16_t copies, res;
} mdj_fr_rec_t;

_Static_assert(sizeof(mdj_fr_rec_t) == MDJ_FR_REC, "a record is 64 bytes");
/* a record lies in memory as it does in the file: every field at its offset, no gaps, little-endian, as the unit's
 * processor and the computers that run the tests are. framerec_test compares the file of the unit's build with this
 * computer's, byte for byte */
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "the file is little-endian");
_Static_assert(__builtin_offsetof(mdj_fr_rec_t, since) == 8 && __builtin_offsetof(mdj_fr_rec_t, ck) == 16 &&
                   __builtin_offsetof(mdj_fr_rec_t, steps) == 28 && __builtin_offsetof(mdj_fr_rec_t, dec_us) == 32 &&
                   __builtin_offsetof(mdj_fr_rec_t, ahead_cs) == 44 &&
                   __builtin_offsetof(mdj_fr_rec_t, recentres) == 50 && __builtin_offsetof(mdj_fr_rec_t, jump) == 52 &&
                   __builtin_offsetof(mdj_fr_rec_t, rate) == 56 && __builtin_offsetof(mdj_fr_rec_t, copies) == 60,
               "the file's offsets");

typedef struct {
  char magic[8];
  uint32_t hsize, rsize, n, flags, lost, cap, unit, res0;
  int64_t t0;
  uint32_t res1[4];
} mdj_fr_hdr_t;

_Static_assert(sizeof(mdj_fr_hdr_t) == MDJ_FR_HDR && __builtin_offsetof(mdj_fr_hdr_t, t0) == 40,
               "the header is 64 bytes, t0 at 40");

typedef struct {
  /* the ring: how many records it holds, and where the next one goes */
  mdj_fr_rec_t *rec;
  uint32_t cap, head, n, lost;
  /* it records; when the first record was */
  uint8_t on, have_t0;
  int64_t t0;
  uint32_t unit; /* for the header */
} mdj_fr_t;

/* a record into the ring, its time counted from the first record's. In a full ring the oldest goes */
__attribute__((noinline, unused)) static void mdj_fr_put(mdj_fr_t *r, int64_t t, const mdj_fr_rec_t *x) {
  if (!r->on || !r->cap)
    return;
  if (!r->have_t0) {
    r->have_t0 = 1;
    r->t0 = t;
  }
  int64_t dt = t - r->t0;
  mdj_fr_rec_t *o = &r->rec[r->head];
  *o = *x;
  o->t = (uint32_t)(dt < 0 ? 0 : dt > 0xffffffffll ? 0xffffffffu : dt);
  r->head = (r->head + 1) % r->cap;
  if (r->n < r->cap)
    r->n++;
  else
    r->lost++;
}

/* microseconds in 32 bits: 0 below 0, and at most 71 minutes */
static inline uint32_t mdj_fr_us(int64_t us) {
  return (uint32_t)(us < 0 ? 0 : us > 0xffffffffll ? 0xffffffffu : us);
}

static inline uint16_t mdj_fr_u16(uint32_t v) {
  return (uint16_t)(v > 0xffffu ? 0xffffu : v);
}

/* frames of the source as hundredths of a second; 0 without a rate */
static inline uint16_t mdj_fr_cs(uint32_t frames, uint32_t rate) {
  return rate ? mdj_fr_u16((uint32_t)((uint64_t)frames * 100 / rate)) : 0;
}

/* writes the file (mdj_rec_open), once the recording has ended. The bytes written, or -1 and errno */
static inline long mdj_fr_write(const mdj_fr_t *r, const char *path) {
  int fd = mdj_rec_open(path);
  if (fd < 0)
    return -1;
  mdj_fr_hdr_t h;
  memset(&h, 0, sizeof h);
  memcpy(h.magic, MDJ_FR_MAGIC, 8);
  h.hsize = MDJ_FR_HDR;
  h.rsize = MDJ_FR_REC;
  h.n = r->n;
  h.flags = r->lost ? MDJ_FR_WRAPPED : 0;
  h.lost = r->lost;
  h.cap = r->cap;
  h.unit = r->unit;
  h.t0 = r->t0;
  /* (the oldest first: from head on when the ring is full, else from its beginning) */
  uint32_t first = r->n < r->cap ? 0 : r->head, k1 = r->n - (r->n < r->cap ? 0 : first);
  if (mdj_rec_write(fd, &h, sizeof h) || mdj_rec_write(fd, r->rec + first, (size_t)k1 * MDJ_FR_REC) ||
      mdj_rec_write(fd, r->rec, (size_t)(r->n - k1) * MDJ_FR_REC))
    return -1;
  if (close(fd) != 0)
    return -1;
  return MDJ_FR_HDR + (long)r->n * MDJ_FR_REC;
}

/* the ring, or 0 (mdj_rec_map): no frame waits for a page of it */
static inline mdj_fr_rec_t *mdj_fr_map(uint32_t cap) {
  return mdj_rec_map((size_t)cap * sizeof(mdj_fr_rec_t));
}

static inline void mdj_fr_unmap(mdj_fr_rec_t *b, uint32_t cap) {
  if (b)
    munmap(b, (size_t)cap * sizeof(mdj_fr_rec_t));
}

/* the main loop's step, about every 100 ms on the unit. flag: is the flag file there? What it did: 0 nothing; 1 begun;
 * 2 ended and written (*written: the bytes, or -1); 3 there was no memory, and the next step tries again. The caller
 * tells the other threads to count: after the ring has come, and not any more before it goes */
static inline int mdj_fr_poll(mdj_fr_t *r, int flag, const char *out, uint32_t cap, uint32_t unit, long *written) {
  if (flag && !r->rec) {
    mdj_fr_rec_t *b = mdj_fr_map(cap);
    if (!b)
      return 3;
    memset(r, 0, sizeof *r);
    r->rec = b;
    r->cap = cap;
    r->unit = unit;
    r->on = 1;
    return 1;
  }
  if (!flag && r->rec) {
    r->on = 0;
    long w = mdj_fr_write(r, out);
    if (written)
      *written = w;
    mdj_fr_unmap(r->rec, r->cap);
    r->rec = 0;
    return 2;
  }
  return 0;
}
#endif
