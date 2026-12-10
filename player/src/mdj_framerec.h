/* mdj_framerec.h — the per-frame record (test player 6f; Sander's decisions of 2026-12-01, DECISIONS Q200's first item: "Measure on your
 * unit, frame by frame, why the screen stalls up to 0.37 s after a far hot cue jump", and Q203: the urgency rules "compared frame by frame
 * in one session"; the jump study's §3, items 1-5, work/ux_backspin/REPORT.md, outside the tree). While a flag file exists (on the unit
 * /tmp/mdj_framerec: `: > /tmp/mdj_framerec` starts it, removing the file stops it) the main loop keeps one record for each frame it draws
 * and, once a second, one of the threads' own CPU time. Control data only: no audio, no names. The records go into a ring the main loop
 * maps when the flag appears (MDJ_FR_CAP records, a few minutes; when it is full the oldest are overwritten, and the file says how many)
 * and only the main loop writes; the decoder and the audio thread only count, each into words of its own (no lock, no allocation and no
 * print in the audio thread: mdj_player.c). When the flag goes the main loop stops the recording, writes the ring, oldest first, to
 * /tmp/mdj_framerec.bin (RAM on the unit: nothing persistent, nothing on the stick) and unmaps it; `tools/mdj_net.py get
 * /tmp/mdj_framerec.bin` fetches it and `tools/mdj_framerec.py` reads it. Nothing is written while no recording ran.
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
 *     40 i64      t0, us                the monotonic clock (the sim's: its own) at the first record; the records' times count from it
 *     48 u32[4]   0, reserved
 *   records, 64 bytes each; byte 4 says which:
 *     a frame (kind 0):
 *      0 u32      t                     the frame's start (its drawing begun), us since t0
 *      4 u8       kind                  0
 *      5 u8       flags                 bit 0 the decoder urgent at the frame's start (at its urgent level: by its rule, or raised by the
 *                                       main loop's kick, test player 6f's check, M1), bit 1 at its end, bit 2 a hand on the platter
 *                                       (touched), bit 3 the platter coasting (a let-go spin), bit 4 KEYLOCK (master tempo), bit 5 playing,
 *                                       bit 6 the deck screen drawn (the browser else: the deck's fields 0), bit 7 the frame flipped
 *      6 u8       rule                  the decoder's urgency rule: 'A', 'B' or 'N' (mdj_decprio.h)
 *      7 u8       step                  the decoder's last step's kind (mdj_pcm.h's MDJ_PCM_K_*: 0 idle, 1 forward, 2 back-fill, 3 a
 *                                       re-centre, 4 a pre-roll copied into the window, 5 a pre-roll's part from the point on, 6 a piece of
 *                                       a before part decoded, 7 a before part copied from the window, 8 the slip shadow's pre-roll)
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
 *     44 u16      ahead_cs              decoded ahead of the playhead at the frame's start, hundredths of a second (of the source)
 *     46 u16      behind_cs             ... behind it
 *     48 u16      underruns             the window's underruns since the last frame's flip
 *     50 u16      recentres             the window's re-centres so far (a far jump: the low 16 bits; a copy counts too)
 *     52 u32      jump                  the deck's jump counter (jump_gen: every relocation)
 *     56 i32      rate                  the clock's rate, 65536 = 1x forwards (negative: backwards), at the frame's drawing
 *     60 u16      copies                pre-rolls copied into the window at a far jump so far (the low 16 bits)
 *     62 u16      stops                 (test player 6f2) the deck's renders the silent stop held silent since the last frame (mdj_engine.h:
 *                                       backwards at the window's edge; 0 in a file of 6f's)
 *     once a second (kind 1), each thread's own counts (getrusage, RUSAGE_THREAD) since it began, as the thread last read them:
 *      0 u32      t                     us since t0
 *      4 u8       kind                  1
 *      5 u8       flags                 (test player 6f2) bit 0 the 1 ms reader's counts follow, bit 1 the audio thread's (0: not running)
 *      6 u8[2]    0
 *      8 u32      the main loop's involuntary context switches
 *     12 u32      the main loop's voluntary ones
 *     16 u32      the main loop's CPU time, ms (user + system)
 *     20 u32      the decoder's involuntary context switches
 *     24 u32      the decoder's voluntary ones
 *     28 u32      0
 *     32 u32      the decoder's CPU time, ms
 *     36 u32      (test player 6f2; the jump study's ask, work/jump_screen/REPORT.md §B.2: what took the CPU in the freezes during big
 *                 backspins) the 1 ms reader's involuntary context switches, 40 its voluntary ones, 44 its CPU time, ms; each read by that
 *                 thread itself, once a second while a recording runs, outside the deck lock
 *     48 u32      the audio thread's involuntary context switches, 52 its voluntary ones, 56 its CPU time, ms (the same)
 *     60..63      0
 *   (/proc/stat's cpu line is not read: the brick audit's R7 allows mdj_player.c no such path, FINDINGS Addendum 85)
 * tests/framerec_test.c: a synthetic session round-trips exactly (since test player 6f2 with the reader's and the audio thread's counts and the
 * silent stop's), the ring keeps the newest records in order, nothing is written without
 * a recording, a file that is not a regular file is refused. */
#ifndef MDJ_FRAMEREC_H
#define MDJ_FRAMEREC_H
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>

#define MDJ_FR_MAGIC "MDJFRAM1"
#define MDJ_FR_HDR 64
#define MDJ_FR_REC 64
#define MDJ_FR_CAP 8192u                  /* records: 4.5 min at 30 frames a second (a second's sample a second besides), 512 KiB, mapped only while recording */
#define MDJ_FR_WRAPPED 1u
#define MDJ_FR_NONE 0xffffffffu           /* a checkpoint not reached */
enum { MDJ_FR_FRAME=0, MDJ_FR_SECOND=1 };
enum { MDJ_FR_URG0=1, MDJ_FR_URG1=2, MDJ_FR_TOUCHED=4, MDJ_FR_COAST=8, MDJ_FR_KEYLOCK=16, MDJ_FR_PLAYING=32, MDJ_FR_DECK=64, MDJ_FR_FLIPPED=128 };
typedef struct {
  uint32_t t; uint8_t kind, flags, rule, step;
  uint32_t since, flip, ck[3];
  uint16_t steps, renders; uint32_t dec_us, io_us, render_max_us;
  uint16_t ahead_cs, behind_cs, underruns, recentres;
  uint32_t jump; int32_t rate; uint16_t copies, res;
} mdj_fr_rec_t;
_Static_assert(sizeof(mdj_fr_rec_t) == MDJ_FR_REC, "a record is 64 bytes");
/* the record as it lies in memory is the file's record: every field at its offset, no padding, little-endian (the ARM926 and the hosts the
 * tests run on; framerec_test compares the ARM build's file with the host's byte for byte) */
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "the file is little-endian");
_Static_assert(__builtin_offsetof(mdj_fr_rec_t, since) == 8 && __builtin_offsetof(mdj_fr_rec_t, ck) == 16 && __builtin_offsetof(mdj_fr_rec_t, steps) == 28 &&
               __builtin_offsetof(mdj_fr_rec_t, dec_us) == 32 && __builtin_offsetof(mdj_fr_rec_t, ahead_cs) == 44 && __builtin_offsetof(mdj_fr_rec_t, recentres) == 50 &&
               __builtin_offsetof(mdj_fr_rec_t, jump) == 52 && __builtin_offsetof(mdj_fr_rec_t, rate) == 56 && __builtin_offsetof(mdj_fr_rec_t, copies) == 60, "the file's offsets");
typedef struct { char magic[8]; uint32_t hsize, rsize, n, flags, lost, cap, unit, res0; int64_t t0; uint32_t res1[4]; } mdj_fr_hdr_t;
_Static_assert(sizeof(mdj_fr_hdr_t) == MDJ_FR_HDR && __builtin_offsetof(mdj_fr_hdr_t, t0) == 40, "the header is 64 bytes, t0 at 40");
typedef struct {
  mdj_fr_rec_t *rec; uint32_t cap, head, n, lost;   /* the ring (the main loop's mapping): n records held, the next written at head */
  uint8_t on, have_t0; int64_t t0;          /* recording; the first record's time */
  uint32_t unit;                            /* the header's unit type */
} mdj_fr_t;

/* a record into the ring (the main loop's): its time made relative to the first record's; when the ring is full the oldest goes */
static inline void mdj_fr_put(mdj_fr_t *r, int64_t t, const mdj_fr_rec_t *x) {
  if (!r->on || !r->cap) return;
  if (!r->have_t0) { r->have_t0 = 1; r->t0 = t; }
  int64_t dt = t - r->t0; mdj_fr_rec_t *o = &r->rec[r->head]; *o = *x;
  o->t = (uint32_t)(dt < 0 ? 0 : dt > 0xffffffffll ? 0xffffffffu : dt);
  r->head = (r->head + 1) % r->cap; if (r->n < r->cap) r->n++; else r->lost++; }
/* microseconds as a u32 field (negative: 0; more than 71 minutes: the most) */
static inline uint32_t mdj_fr_us(int64_t us) { return (uint32_t)(us < 0 ? 0 : us > 0xffffffffll ? 0xffffffffu : us); }
static inline uint16_t mdj_fr_u16(uint32_t v) { return (uint16_t)(v > 0xffffu ? 0xffffu : v); }
/* frames of the source as hundredths of a second (rate 0: 0) */
static inline uint16_t mdj_fr_cs(uint32_t frames, uint32_t rate) { return rate ? mdj_fr_u16((uint32_t)((uint64_t)frames * 100 / rate)) : 0; }

static inline int mdj_fr_wall(int fd, const uint8_t *b, size_t n) {
  while (n) { ssize_t w = write(fd, b, n); if (w < 0) { if (errno == EINTR) continue; return -1; } if (!w) { errno = EIO; return -1; } b += w; n -= (size_t)w; }
  return 0; }
/* the file, from the main loop with the recording stopped: a regular file only — opened without following a link and without blocking,
 * and refused unwritten when it is anything else (a device node, a FIFO: SAFETY C1; nothing is ever written to a device). The bytes
 * written, or -1 (errno set) */
static inline long mdj_fr_write(const mdj_fr_t *r, const char *path) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644); if (fd < 0) return -1;
  struct stat st; if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); errno = EACCES; return -1; }
  mdj_fr_hdr_t h; memset(&h, 0, sizeof h); memcpy(h.magic, MDJ_FR_MAGIC, 8); h.hsize = MDJ_FR_HDR; h.rsize = MDJ_FR_REC; h.n = r->n;
  h.flags = r->lost ? MDJ_FR_WRAPPED : 0; h.lost = r->lost; h.cap = r->cap; h.unit = r->unit; h.t0 = r->t0;
  uint32_t first = r->n < r->cap ? 0 : r->head, k1 = r->n - (r->n < r->cap ? 0 : first);   /* (oldest first: from head once the ring is full, then from 0) */
  if (mdj_fr_wall(fd, (const uint8_t *)&h, sizeof h) || mdj_fr_wall(fd, (const uint8_t *)(r->rec + first), (size_t)k1 * MDJ_FR_REC) ||
      mdj_fr_wall(fd, (const uint8_t *)r->rec, (size_t)(r->n - k1) * MDJ_FR_REC)) { int e = errno; close(fd); errno = e; return -1; }
  if (close(fd) != 0) return -1;
  return MDJ_FR_HDR + (long)r->n * MDJ_FR_REC; }
/* the ring, mapped and touched (the device's mlockall pins it as it is mapped), or 0; anonymous, as every mapping but the screen's two */
static inline mdj_fr_rec_t *mdj_fr_map(uint32_t cap) {
  size_t len = (size_t)cap * sizeof(mdj_fr_rec_t); void *m = mmap(0, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED) return 0;
  memset(m, 0, len); return (mdj_fr_rec_t *)m; }
static inline void mdj_fr_unmap(mdj_fr_rec_t *b, uint32_t cap) { if (b) munmap(b, (size_t)cap * sizeof(mdj_fr_rec_t)); }
/* the main loop's step (about every 100 ms on the unit): flag, whether the flag file exists now. Starts a recording when it appears (the ring
 * mapped, then begun), stops and writes it when it goes (written, then unmapped). Returns what it did: 0 nothing, 1 started, 2 stopped and
 * wrote the file (*written: its bytes, or -1), 3 the ring could not be mapped (tried again at the next step). The other threads' counting
 * follows `on`, which the caller hands them (before the ring goes, after it is there) */
static inline int mdj_fr_poll(mdj_fr_t *r, int flag, const char *out, uint32_t cap, uint32_t unit, long *written) {
  if (flag && !r->rec) {
    mdj_fr_rec_t *b = mdj_fr_map(cap); if (!b) return 3;
    memset(r, 0, sizeof *r); r->rec = b; r->cap = cap; r->unit = unit; r->on = 1; return 1; }
  if (!flag && r->rec) {
    r->on = 0; long w = mdj_fr_write(r, out); if (written) *written = w;
    mdj_fr_unmap(r->rec, r->cap); r->rec = 0; return 2; }
  return 0; }
#endif
