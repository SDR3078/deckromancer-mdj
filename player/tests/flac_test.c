/* flac_test — a damaged FLAC plays what is left of it, each part in its own place, and what is missing is silence
 * (release A64; FINDINGS Addendum 102 §12: a FLAC with another file's bytes at its end ended the player when the music
 * got there).
 *
 * The FLACs are made here (flac_make.h), so every sample a reader must give is known. What it gives for a damaged one
 * is held against that, frame by frame of the track: right, or silent; never anything else, and never silent where the
 * file is whole.
 *   [1] good ones of every shape: all of it, and jumps, each in a few reads
 *   [2] another file's bytes in place of the end: random, zeros, ones, an MP3's, a WAV's, FLACs of another shape and of
 *       the same
 *   [3] damage in the middle: a cluster, a stretch, one flipped bit in each part of a frame, bytes gone, bytes twice,
 *       frames of another FLAC; the first header of all; what lies in the damage and is not the track's: a header
 *       without a frame, frames of another FLAC from before the place and behind it
 *   [4] jumps into those files, in front of the damage and behind it
 *   [5] a long search is given up when the reader is told to stop, and goes on when it is asked again
 *   [6] a read that fails is no damage: nothing is played for it, and all of the track once it works again
 *   [7] the player whole: such a FLAC loaded, played up to the place, through it and to its end; the next pick while
 *       its decoder searches
 *
 *   [0] dr_flac by itself, as the player used it before: such a file does not end it
 *   [8] copies damaged at random, each played and jumped about in: what is whole is heard, what is damaged is silent
 *   [9] the same of copies that are damaged in two places, one of them longer or shorter than what it took the place of
 *
 * usage: flac_test WORK_DIR TESTDATA_DIR                  a line a check, exit 1 if one failed
 *        flac_test WORK_DIR TESTDATA_DIR --player         [7] alone (the ThreadSanitizer's)
 *        flac_test WORK_DIR TESTDATA_DIR COPIES [SEED]    [8] alone, with so many copies. FLAC_ODD=1 shows those in
 *                                                         which another FLAC of the same shape was heard, FLAC_COST=N
 *                                                         those whose reading took more than N lengths of the file */
#define _GNU_SOURCE 1
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include "flac_make.h"
#define main mdj_player_main
#include "../src/mdj_player.c"
#undef main
#include "check.h"

/* ---- the file that is read: bytes in memory, opened the way of the other player's (/@link/) ---- */
static struct {
  const uint8_t *b;
  uint64_t n;
  uint64_t more;          /* as many bytes of rubbish follow, made as they are read */
  int wait_us;            /* how long each read takes */
  int fail_from, fail_to; /* the reads that fail, counted from 0 */
  int reads;
  int seeks, bad_seek; /* the seek that fails, counted from 1; 0: none */
} file;

static int turn; /* the reading thread's own word (file_read) */

typedef struct {
  uint64_t at;
} place_t;

static uint8_t rubbish(uint64_t at) {
  const uint32_t x = fm_noise((uint32_t)(at >> 2) + 12345u);
  return (uint8_t)(x >> (8 * (at & 3)));
}

static ssize_t file_read(void *c, char *b, size_t n) {
  place_t *p = c;
  const int k = MDJ_LOAD(file.reads);
  /* (ThreadSanitizer: a new epoch of this thread with each read. Else what it did before, its look at the word that
   * ends a search, can have left the history by the time the other thread writes that word: a race unseen) */
  __atomic_store_n(&turn, k, __ATOMIC_RELEASE);
  MDJ_STORE(file.reads, k + 1);
  if (file.wait_us)
    usleep((useconds_t)file.wait_us);
  if (k >= file.fail_from && k < file.fail_to) {
    errno = EIO;
    return -1;
  }
  const uint64_t end = file.n + file.more;
  if (p->at >= end)
    return 0;
  if (n > end - p->at)
    n = (size_t)(end - p->at);
  for (size_t i = 0; i < n; i++, p->at++)
    b[i] = (char)(p->at < file.n ? file.b[p->at] : rubbish(p->at));
  return (ssize_t)n;
}
#ifdef __GLIBC__
typedef off64_t file_off_t;
#else
typedef off_t file_off_t;
#endif
static int file_seek(void *c, file_off_t *to, int from) {
  place_t *p = c;
  if (++file.seeks == file.bad_seek) {
    errno = EIO;
    return -1;
  }
  const int64_t at = (from == SEEK_SET ? 0 : from == SEEK_CUR ? (int64_t)p->at : (int64_t)(file.n + file.more)) + *to;
  if (at < 0)
    return -1;
  p->at = (uint64_t)at;
  *to = (file_off_t)at;
  return 0;
}

static int file_close(void *c) {
  free(c);
  return 0;
}

static FILE *file_open(const char *path, const char *mode) {
  (void)path;
  (void)mode;
  place_t *p = calloc(1, sizeof *p);
  FILE *f = fopencookie(p, "rb", (cookie_io_functions_t){file_read, 0, file_seek, file_close});
  if (f)
    setvbuf(f, 0, _IOFBF, 4096);
  return f;
}

static void file_is(const uint8_t *b, size_t n) {
  memset(&file, 0, sizeof file);
  file.b = b;
  file.n = n;
}

/* ---- what is heard, held against the track ---- */
typedef struct {
  int64_t right, silent, wrong, first_silent, first_wrong;
} heard_t;

static const heard_t NOTHING = {0, 0, 0, -1, -1};

static void hear(const fm_t *f, int64_t at, const int16_t *got, uint32_t n, heard_t *h) {
  for (uint32_t i = 0; i < n; i++, at++) {
    const int16_t *want = f->song + at * 2;
    if (got[i * 2] == want[0] && got[i * 2 + 1] == want[1]) {
      h->right++;
    } else if (!got[i * 2] && !got[i * 2 + 1]) {
      if (h->first_silent < 0)
        h->first_silent = at;
      h->silent++;
    } else {
      if (h->first_wrong < 0)
        h->first_wrong = at;
      h->wrong++;
    }
  }
}

static int16_t pcm[8192 * 2];

/* read on from where s stands, up to its end or `most` of the track's frames, in pieces of changing length: how many
 * came */
static int64_t read_on(mdj_src_t *s, const fm_t *f, int64_t most, heard_t *h) {
  int64_t done = 0;
  for (uint32_t i = 0; done < most; i++) {
    uint32_t want = 1 + fm_noise(i) % 6000;
    if ((int64_t)want > most - done)
      want = (uint32_t)(most - done);
    const int64_t at = s->pos;
    const uint32_t n = mdj_src_decode(s, pcm, want);
    if (!n)
      break;
    if (at + n > f->k.total) { /* (more than there is) */
      h->wrong += n;
      break;
    }
    hear(f, at, pcm, n, h);
    done += n;
  }
  return done;
}

/* the frames of the track that the undamaged ones of f's frames hold, for a file that is damaged from byte `from` to
 * byte `to`: 1 for each of the track's frames that must be heard */
static int whole_at(const fm_t *f, int64_t at, size_t from, size_t to) {
  int i = 0, j = f->frames;
  while (j - i > 1) {
    const int m = (i + j) / 2;
    if (f->at[m] <= at)
      i = m;
    else
      j = m;
  }
  return f->off[i + 1] <= from || f->off[i] >= to;
}

/* ---- [1] ---- */
static void good_ones(void) {
  printf("[1] good FLACs of every shape\n");

  static const struct {
    fm_kind_t k;
    size_t tag;
    const char *name;
  } G[] = {{{2, 16, 4096, 0, 300000, 0, 1}, 0, "16 bits, stereo, blocks of 4,096"},
           {{2, 16, 1152, 0, 200000, 0, 2}, 0, "blocks of 1,152"},
           {{2, 16, 4608, 1, 300000, 0, 3}, 0, "blocks that change their size"},
           {{1, 16, 4096, 0, 200000, 0, 4}, 0, "mono"},
           {{6, 16, 2048, 0, 100000, 0, 5}, 0, "six channels"},
           {{2, 24, 4096, 0, 200000, 0, 6}, 0, "24 bits"},
           {{2, 24, 32768, 0, 400000, 0, 7}, 0, "24 bits, frames longer than a read"},
           {{2, 8, 576, 0, 60000, 0, 8}, 0, "8 bits, blocks of 576"},
           {{2, 16, 192, 0, 60000, 0, 9}, 0, "blocks of 192"},
           {{2, 16, 4096, 0, 300000, 100000, 10}, 0, "a piece of a longer file, its numbers from 100,000 on"},
           {{2, 16, 4096, 0, 200000, 0, 11}, 300, "an ID3 tag in front"},
           {{2, 16, 4096, 0, 3000, 0, 12}, 0, "one frame"},
           {{2, 16, 4096, 0, 300000, 0, 13, .larger = 1}, 0, "its own header names a larger block"},
           {{2, 16, 4096, 1, 300000, 0, 14, .steady = 1}, 0, "places for numbers, all blocks of one size"},
           {{2, 16, 4096, 0, 300000, 0, 15, .lying = 1}, 0, "headers that say places, and give numbers"},
           {{2, 16, 4608, 1, 300000, 0, 16, .lying = 1},
            0,
            "headers that say numbers, and give places, as an old encoder's do"},
           {{2, 16, 4000, 1, 300000, 3000000000u, 17, .longest = 1}, 0, "headers of 16 bytes"}};

  int right = 0;
  double most = 0;
  for (size_t g = 0; g < sizeof G / sizeof *G; g++) {
    fm_t f;
    fm_make(&f, G[g].k);
    uint8_t *b = calloc(1, f.n + G[g].tag);
    memcpy(b + G[g].tag, f.b, f.n);
    /* (290 bytes behind the 10) */
    if (G[g].tag)
      memcpy(b, "ID3\4\0\0\0\0\2\42", 10);
    file_is(b, f.n + G[g].tag);
    mdj_src_t s;
    heard_t h = NOTHING, j = NOTHING;
    const int r = mdj_src_open(&s, "/@link/x.flac", 0);
    int64_t n = 0;
    double reads = 0;
    if (!r) {
      n = read_on(&s, &f, INT64_MAX, &h);
      const uint32_t before = s.flac.reads;
      for (uint32_t i = 0; i < 100; i++) {
        const int64_t at = i == 0 ? 0 : i == 1 ? f.k.total - 1 : (int64_t)(fm_noise(i * 7 + 1) % f.k.total);
        mdj_src_seek(&s, at);
        read_on(&s, &f, 500, &j);
      }
      reads = (s.flac.reads - before) / 100.0;
      if (reads > most)
        most = reads;
      mdj_src_close(&s);
    }
    const double frame = (double)f.n / f.frames / 16384; /* (reads that one of its frames takes) */
    const int ok =
        !r && n == f.k.total && h.right == n && j.right > 0 && !j.silent && !j.wrong && reads < 4 + 1.5 * frame;
    if (!ok)
      printf(
          "       %s: open %d, %lld of %u read, %lld right; jumps %lld right, %lld silent, %lld wrong, %.1f reads each\n",
          G[g].name, r, (long long)n, f.k.total, (long long)h.right, (long long)j.right, (long long)j.silent,
          (long long)j.wrong, reads);
    right += ok;
    free(b);
    fm_free(&f);
  }
  CHECK(
      right == (int)(sizeof G / sizeof *G),
      "%d shapes, played from start to end, and 100 jumps in each: every sample right (%d of them), at most %.1f reads of 16 KB a jump",
      (int)(sizeof G / sizeof *G), right, most);
}

/* ---- [2] ---- */
static fm_t ours; /* the track of [2] to [6]: 70 s, 16 bits, stereo */
static uint8_t *bad;
static uint8_t *other[2]; /* an MP3 and a WAV */
static size_t other_n[2];

/* n bytes of what may stand behind a place where a copy broke off, into b; seed: which part of it */
enum {
  T_RANDOM,
  T_ZEROS,
  T_ONES,
  T_MP3,
  T_WAV,
  T_MONO,
  T_THREE,
  T_24,
  T_LONGER,
  T_SHORTER,
  T_FLAC_PAST,
  T_FLAC_AHEAD,
  T_FLAC_LATER,
  T_CHANGING,
  T_KINDS
};

static const char *const TAIL[T_KINDS] = {"random bytes",
                                          "zeros",
                                          "ones",
                                          "an MP3",
                                          "a WAV",
                                          "the same as a mono FLAC",
                                          "a FLAC of three channels",
                                          "one of 24 bits",
                                          "one with longer blocks",
                                          "one with shorter blocks",
                                          "one of the same shape, from its beginning",
                                          "one of the same shape, from far behind",
                                          "one of the same shape, from later in it",
                                          "one that numbers its frames otherwise, from the same place"};
static fm_t alien[T_KINDS - T_MONO]; /* the other FLACs, made when they are asked for first */

static void tail(int kind, uint32_t seed, uint8_t *b, size_t n) {
  if (kind <= T_ONES) {
    for (size_t i = 0; i < n; i++)
      b[i] = kind == T_ZEROS ? 0 : kind == T_ONES ? 255 : rubbish(i + seed * 1000003ull);
    return;
  }
  if (kind <= T_WAV) {
    const uint8_t *o = other[kind - T_MP3];
    const size_t m = other_n[kind - T_MP3];
    for (size_t i = 0, k = fm_noise(seed) % m; i < n; i++, k = k + 1 < m ? k + 1 : 0)
      b[i] = o[k];
    return;
  }
  static const fm_kind_t K[] = {
      {1, 16, 4096, 0, 0, 0, 20},        {3, 16, 4096, 0, 0, 0, 21},   {2, 24, 4096, 0, 0, 0, 22},
      {2, 16, 8192, 0, 0, 0, 23},        {2, 16, 1024, 0, 0, 0, 24},   {2, 16, 4096, 0, 0, 0, 25},
      {2, 16, 4096, 0, 0, 1u << 20, 26}, {2, 16, 4096, 0, 0, 600, 27}, {2, 16, 4096, 1, 0, 926100, 28}};
  fm_t *f = &alien[kind - T_MONO];
  if (!f->b) {
    fm_kind_t k = K[kind - T_MONO];
    k.total = 400000;
    fm_make(f, k);
  }
  /* (from somewhere in it to its end, and then what lay behind it) */
  for (size_t i = 0, k = 500 + fm_noise(seed) % 20000; i < n; i++, k++)
    b[i] = k < f->n ? f->b[k] : rubbish(i);
}

static void foreign_ends(void) {
  printf("[2] a FLAC of 70 s that goes on with another file's bytes\n");
  for (int kind = 0; kind < T_KINDS; kind++) {
    int right = 0;
    uint32_t reads = 0;
    const int times = 5;
    for (int i = 0; i < times; i++) {
      const size_t from = ours.n / 100 * (size_t)(30 + 15 * i) + fm_noise((uint32_t)(kind * 10 + i)) % 5000;
      memcpy(bad, ours.b, from);
      tail(kind, (uint32_t)i, bad + from, ours.n - from);
      file_is(bad, ours.n);
      int whole = 0;
      while (ours.off[whole + 1] <= from)
        whole++;
      mdj_src_t s;
      heard_t h = NOTHING;
      const int r = mdj_src_open(&s, "/@link/x.flac", 0);
      const int64_t n = r ? 0 : read_on(&s, &ours, INT64_MAX, &h);
      const int ok = !r && n == ours.k.total && !h.wrong && h.right == ours.at[whole];
      if (!ok)
        printf(
            "       cut at byte %zu: open %d, %lld frames of %u, %lld right (%u are whole), %lld silent, %lld wrong, the first at %lld\n",
            from, r, (long long)n, ours.k.total, (long long)h.right, ours.at[whole], (long long)h.silent,
            (long long)h.wrong, (long long)h.first_wrong);
      right += ok;
      if (!r) {
        if (s.flac.reads > reads)
          reads = s.flac.reads;
        mdj_src_close(&s);
      }
    }
    CHECK(
        right == times && reads < 4 * ours.n / 16384,
        "%s: all that is whole is heard and silence after it, to the track's end (%d of %d places); at most %u reads for a file of %zu",
        TAIL[kind], right, times, reads, ours.n / 16384);
  }
}

/* ---- [0]: dr_flac by itself. The reader above asks nothing of it but one frame at a time, and hands it a header of
 * its own; here it searches and seeks as before, so that what was put right in it is tried in it ---- */
typedef struct {
  const uint8_t *b;
  size_t n, at;
} mem_t;

static size_t mem_read(void *u, void *to, size_t n) {
  mem_t *m = u;
  if (n > m->n - m->at)
    n = m->n - m->at;
  memcpy(to, m->b + m->at, n);
  m->at += n;
  return n;
}

static drflac_bool32 mem_seek(void *u, int off, drflac_seek_origin from) {
  mem_t *m = u;
  const int64_t at = (from == DRFLAC_SEEK_SET ? 0 : from == DRFLAC_SEEK_CUR ? (int64_t)m->at : (int64_t)m->n) + off;
  if (at < 0 || at > (int64_t)m->n)
    return DRFLAC_FALSE;
  m->at = (size_t)at;
  return DRFLAC_TRUE;
}

static drflac_bool32 mem_tell(void *u, drflac_int64 *at) {
  *at = (drflac_int64)((mem_t *)u)->at;
  return DRFLAC_TRUE;
}

/* what the window did: 1,152 of the track's frames at a time; where none come, a few frames back and again. Then seeks
 * all over it. 1: what came in front of the damage was the track */
static int decoder_plays(const uint8_t *b, size_t n, int64_t whole) {
  mem_t m = {b, n, 0};
  int right = 1;
  drflac *fl = drflac_open(mem_read, mem_seek, mem_tell, &m, 0);
  if (!fl)
    return 0;
  int64_t at = 0;
  for (int tries = 0; tries < 40;) {
    const int64_t got = (int64_t)drflac_read_pcm_frames_s16(fl, 1152, pcm);
    if (!got) {
      tries++;
      at = at > 8 ? at - 8 : 0;
      drflac_seek_to_pcm_frame(fl, (drflac_uint64)at);
      continue;
    }
    if (at + got <= whole)
      right &= !memcmp(pcm, ours.song + at * 2, (size_t)got * 4);
    at += got;
  }
  for (uint32_t i = 0; i < 12; i++) {
    drflac_seek_to_pcm_frame(fl, fm_noise(i) % ours.k.total);
    drflac_read_pcm_frames_s16(fl, 1152, pcm);
  }
  drflac_close(fl);
  return right;
}

/* a header that is none: one of ours with a bit wrong, or its end missing. 1: dr_flac refuses it and has written
 * nothing */
static int header_refused(const uint8_t *b, size_t n) {
  mem_t m = {ours.b, ours.n, 0};
  drflac *fl = drflac_open(mem_read, mem_seek, mem_tell, &m, 0);
  if (!fl)
    return 0;
  m = (mem_t){b, n, 0};
  drflac__reset_cache(&fl->bs);
  drflac_frame_header h, was;
  memset(&h, 0xa5, sizeof h);
  was = h;
  const int none = !drflac__read_next_flac_frame_header(&fl->bs, 16, &h);
  drflac_close(fl);
  return none && !memcmp(&h, &was, sizeof h);
}

static void decoder_alone(void) {
  printf("[0] dr_flac by itself, on a FLAC that goes on with another file's bytes\n");
  int refused = 0, headers = 0;
  for (int f = 130; f < 170; f++) {
    uint8_t h[7]; /* (as long as the headers of these frames are) */
    for (int i = 2; i < 7; i++, headers += 2) {
      memcpy(h, ours.b + ours.off[f], sizeof h);
      h[i] ^= 1 << (f % 8);
      refused += header_refused(h, sizeof h);
      memcpy(h, ours.b + ours.off[f], sizeof h);
      refused += header_refused(h, (size_t)i);
    }
  }
  int right = 0;
  const int times = 6 * T_KINDS;
  for (int i = 0; i < times; i++) {
    const size_t keep = ours.off[60] + fm_noise((uint32_t)i) % 30000, end = keep + 200000;
    int whole = 0;
    memcpy(bad, ours.b, keep);
    tail(i % T_KINDS, (uint32_t)i, bad + keep, end - keep);
    while (ours.off[whole + 1] <= keep)
      whole++;
    right += decoder_plays(bad, end, ours.at[whole]);
  }
  CHECK(
      refused == headers,
      "a header with one bit wrong, or broken off: refused, and nothing of it left in what it was to go into (%d of %d; before, its fields were)",
      refused, headers);
  CHECK(
      right == times,
      "%d such copies, read to the place, back a little and on, and seeked in: the track in front of it, and no read outside its samples (%d of %d; before, it ended the player)",
      times, right, times);
}

/* files without a frame that can be played: not opened, or the DJ would have a silent track */
static void no_frame(void) {
  static const char *const WAY[] = {"cut off inside its header",      "cut off where its frames begin",
                                    "cut off inside its first frame", "zeros in place of all its frames",
                                    "its header says three channels", "its header says 24 bits",
                                    "its header says shorter blocks"};
  int right = 0, at_the_pick = 0;
  for (int way = 0; way < 7; way++) {
    size_t n = way == 0 ? 30 : way == 1 ? ours.off[0] : way == 2 ? ours.off[1] - 1 : ours.n;
    memcpy(bad, ours.b, ours.n);
    if (way == 3)
      memset(bad + ours.off[0], 0, ours.n - ours.off[0]);
    if (way == 4)
      bad[20] = (uint8_t)((bad[20] & ~14) | 2 << 1);
    if (way == 5)
      bad[21] = (uint8_t)((bad[21] & 15) | (23 & 15) << 4), bad[20] |= 1;
    if (way == 6)
      bad[10] = 8;
    file_is(bad, n);
    errno = 0;
    /* (that short is known from its header alone: the track in place stays) */
    at_the_pick += way < 2 && !mdj_src_rate_of("/@link/x.flac") && errno == EINVAL;
    mdj_src_t s;
    const int r = mdj_src_open(&s, "/@link/x.flac", 0);
    if (!r)
      mdj_src_close(&s);
    if (!r)
      printf("       %s: it opens\n", WAY[way]);
    right += r == -1;
  }
  bad[10] = 0x10;
  file_is(ours.b, ours.off[1]);
  mdj_src_t s;
  heard_t h = NOTHING;
  const int one = !mdj_src_open(&s, "/@link/x.flac", 0);
  const int64_t n = one ? read_on(&s, &ours, INT64_MAX, &h) : 0;
  if (one)
    mdj_src_close(&s);
  CHECK(
      right == 7 && at_the_pick == 2 && one && n == ours.k.total && h.right == ours.at[1] && !h.wrong,
      "a FLAC without one frame that can be played is refused, seven ways (%d of 7); one with a single frame left opens, and that is heard",
      right);
}

/* ---- [3] ---- */
/* the damaged copy of f in `bad`, n bytes of it: played from the start. The frames that lie outside of [from, to) must
 * be heard, `lost` of the others at most be missing */
static int plays_of(const fm_t *f, size_t n, int64_t may_lose, heard_t *h) {
  file_is(bad, n);
  *h = NOTHING;
  mdj_src_t s;
  if (mdj_src_open(&s, "/@link/x.flac", 0))
    return 0;
  const int64_t got = read_on(&s, f, INT64_MAX, h);
  mdj_src_close(&s);
  return got == f->k.total && !h->wrong && h->silent <= may_lose && h->right + h->silent == got;
}

static int plays(size_t n, int64_t may_lose, heard_t *h) {
  return plays_of(&ours, n, may_lose, h);
}

static void in_the_middle(void) {
  printf("[3] damage in the middle of it\n");
  heard_t h;

  static const struct {
    size_t n;
    int kind;
    const char *name;
  } D[] = {{4096, T_RANDOM, "a cluster of 4 KB, random"},
           {4096, T_ZEROS, "a cluster of zeros"},
           {32768, T_MP3, "32 KB of an MP3"},
           {300000, T_RANDOM, "300 KB, random"},
           {300000, T_ZEROS, "300 KB of zeros"},
           {32768, T_24, "32 KB of a 24-bit FLAC"},
           {32768, T_FLAC_PAST, "32 KB of a FLAC of the same shape, from its beginning"},
           {32768, T_FLAC_AHEAD, "32 KB of one from far behind"}};

  for (size_t d = 0; d < sizeof D / sizeof *D; d++) {
    int right = 0;
    for (int i = 0; i < 4; i++) {
      const size_t from = ours.n / 100 * (size_t)(5 + 20 * i) + fm_noise((uint32_t)(d * 10) + (uint32_t)i) % 9000;
      memcpy(bad, ours.b, ours.n);
      tail(D[d].kind, (uint32_t)i, bad + from, D[d].n);
      int64_t lost = 0;
      for (int f = 0; f < ours.frames; f++)
        if (ours.off[f + 1] > from && ours.off[f] < from + D[d].n)
          lost += ours.at[f + 1] - ours.at[f];
      const int ok = plays(ours.n, lost, &h);
      if (!ok)
        printf("       from byte %zu: %lld right, %lld silent (%lld are damaged), %lld wrong, the first at %lld\n",
               from, (long long)h.right, (long long)h.silent, (long long)lost, (long long)h.wrong,
               (long long)h.first_wrong);
      right += ok;
    }
    CHECK(right == 4, "%s: only the frames it lies in are silent, and what follows is heard in its place (%d of 4)",
          D[d].name, right);
  }
  /* one bit of one frame: its sync code, its shape, its number, the header's checksum, a subframe, the samples, the
   * frame's checksum */
  static const char *const PART[] = {"the sync code", "the block size",        "the channels",
                                     "the number",    "the header's checksum", "a subframe's header",
                                     "the samples",   "the last sample",       "the checksum"};
  int right = 0;
  for (int p = 0; p < 9; p++) {
    const int f = 100 + 37 * p;
    const size_t at = ours.off[f], end = ours.off[f + 1];
    const size_t byte = p < 1   ? at + 1
                        : p < 2 ? at + 2
                        : p < 3 ? at + 3
                        : p < 4 ? at + 5
                        : p < 5 ? at + 6
                        : p < 6 ? at + 7
                        : p < 7 ? (at + end) / 2
                        : p < 8 ? end - 3
                                : end - 1;
    memcpy(bad, ours.b, ours.n);
    bad[byte] ^= 0x10;
    const int64_t n = ours.at[f + 1] - ours.at[f];
    const int ok = plays(ours.n, n, &h) && h.silent == n && h.first_silent == ours.at[f];
    if (!ok)
      printf("       a bit in %s: %lld silent from %lld (the frame: %lld from %u), %lld wrong\n", PART[p],
             (long long)h.silent, (long long)h.first_silent, (long long)n, ours.at[f], (long long)h.wrong);
    right += ok;
  }
  CHECK(right == 9,
        "one flipped bit in each of nine parts of a frame: that frame is silent, no more and no less (%d of 9)", right);
  /* bytes that are gone, and bytes that are there twice */
  const size_t from = ours.off[200] + 3000, gone = 20000, twice = 40000;
  int next = 200;
  while (ours.off[next] < from + gone)
    next++;
  memcpy(bad, ours.b, from);
  memcpy(bad + from, ours.b + from + gone, ours.n - from - gone);
  int ok = plays(ours.n - gone, ours.at[next] - ours.at[200], &h);
  CHECK(
      ok,
      "20,000 bytes gone from its middle: silent for as long as they were, then heard in its place (%lld silent, %lld wrong)",
      (long long)h.silent, (long long)h.wrong);
  memcpy(bad, ours.b, from);
  memcpy(bad + from, ours.b + from - twice, ours.n - from + twice);
  ok = plays(ours.n + twice, ours.at[201] - ours.at[200], &h);
  CHECK(
      ok,
      "40,000 bytes twice: only the frame they broke into is silent, and nothing is heard twice (%lld silent, %lld wrong)",
      (long long)h.silent, (long long)h.wrong);
  /* the next good frame's header across two of the search's reads, at each of 20 places around their border */
  int seen = 0;
  for (int d = 0; d < 20; d++) {
    const size_t rubbish_n = 1 + 16384 - 16 + (size_t)d;
    memcpy(bad, ours.b, ours.off[150]);
    tail(T_RANDOM, (uint32_t)d, bad + ours.off[150], rubbish_n);
    memcpy(bad + ours.off[150] + rubbish_n, ours.b + ours.off[152], ours.n - ours.off[152]);
    seen += plays(ours.n - (ours.off[152] - ours.off[150]) + rubbish_n, ours.at[152] - ours.at[150], &h);
  }
  CHECK(
      seen == 20,
      "the first good frame behind the damage begins where one read of the search ends, at 20 places around it: heard (%d)",
      seen);
  /* 40,000 bytes twice, and a cluster of zeros further on, which takes a frame's header with it: what lies between the
   * two is heard as well */
  memcpy(bad, ours.b, from);
  memcpy(bad + from, ours.b + from - twice, ours.n - from + twice);
  const size_t later = ours.off[600] - 2000;
  memset(bad + later + twice, 0, 4096);
  int64_t lost = ours.at[201] - ours.at[200];
  for (int f = 0; f < ours.frames; f++)
    if (ours.off[f + 1] > later && ours.off[f] < later + 4096)
      lost += ours.at[f + 1] - ours.at[f];
  ok = plays(ours.n + twice, lost, &h);
  CHECK(
      ok,
      "40,000 bytes twice and a cluster of zeros further on: the frames of both places are silent and no others (%lld silent, %lld wrong)",
      (long long)h.silent, (long long)h.wrong);
}

/* what lies behind a damaged place and is not the track's: none of it is heard, and all of the track around it is.
 * (Each break falls into a frame: one that begins right where the last one ends is played without a look at its number,
 * as some encoders number wrong) */
static void not_the_tracks(void) {
  const fm_t *o = &alien[T_FLAC_PAST - T_MONO]; /* (another FLAC of the same shape) */
  const size_t in = 3000;                       /* (so far into a frame) */

  enum { FILES = 5 };

  heard_t h[FILES];
  tail(T_FLAC_PAST, 0, bad, 1); /* (makes it) */
  /* two frames are rubbish, and in it stands the header of a frame 1.4 s further on */
  memcpy(bad, ours.b, ours.n);
  tail(T_RANDOM, 3, bad + ours.off[250], ours.off[252] - ours.off[250]);
  memcpy(bad + ours.off[250] + 2000, ours.b + ours.off[265], 16);
  const int header = plays(ours.n, ours.at[252] - ours.at[250], &h[0]);
  /* a copy that broke off in frame 150, with blocks of 1,152: there follow 170 frames of another one, from half a
   * second before that place on, and zeros */
  static fm_t small, like;
  fm_make(&small, (fm_kind_t){2, 16, 1152, 0, 400000, 0, 50});
  fm_make(&like, (fm_kind_t){2, 16, 1152, 0, 400000, 0, 51});
  size_t n = like.off[300] - like.off[130];
  const size_t cut = small.off[150] + 1000;
  memset(bad, 0, small.n);
  memcpy(bad, small.b, cut);
  memcpy(bad + cut, like.b + like.off[130], n);
  const int before = plays_of(&small, small.n, small.k.total - small.at[150], &h[1]);
  /* 30 frames of it that begin 2.8 s behind the place, and the track goes on 3.3 s behind their end */
  n = o->off[80] - o->off[50];
  const size_t from = ours.off[20] + in, to = ours.off[114] + in;
  memcpy(bad, ours.b, from);
  memcpy(bad + from, o->b + o->off[50], n);
  memcpy(bad + from + n, ours.b + to, ours.n - to);
  const int behind = plays(ours.n - to + from + n, ours.at[115] - ours.at[20], &h[2]);
  /* 5 frames of one from behind the track's end, 1.7 s before that end */
  static fm_t late;
  fm_make(&late, (fm_kind_t){2, 16, 4096, 0, 100000, 750, 52});
  n = late.off[11] - late.off[6];
  int next = 736;
  while (ours.off[next] < ours.off[735] + in + n)
    next++;
  memcpy(bad, ours.b, ours.n);
  memcpy(bad + ours.off[735] + in, late.b + late.off[6], n);
  const int past = plays(ours.n, ours.at[next] - ours.at[735], &h[3]);
  /* 400,000 bytes gone, and the file as long as before: behind the track's own end lies another one, from its 56th
   * second on */
  n = 400000;
  const size_t gone = ours.off[150] + in;
  next = 151;
  while (ours.off[next] < gone + n)
    next++;
  memcpy(bad, ours.b, gone);
  memcpy(bad + gone, ours.b + gone + n, ours.n - gone - n);
  tail(T_FLAC_LATER, 1, bad + ours.n - n, n);
  const int after = plays(ours.n, ours.at[next] - ours.at[150], &h[4]);
  static const char *const name[FILES] = {"a header", "frames from before the place", "frames from behind it",
                                          "frames from behind the track's end",
                                          "frames that lie behind the track's end"};
  const int right[FILES] = {header, before, behind, past, after};
  int all = 1;
  for (int i = 0; i < FILES; i++)
    all &= right[i];
  for (int i = 0; i < FILES; i++)
    if (!right[i])
      printf("       %s: %lld right, %lld silent, %lld wrong, the first at %lld\n", name[i], (long long)h[i].right,
             (long long)h[i].silent, (long long)h[i].wrong, (long long)h[i].first_wrong);
  CHECK(
      all,
      "a header in the damage that belongs to no frame, and frames of another FLAC: from some way before the place, from far behind it, from behind the track's end, and some that lie behind that end: none of it is heard, and all of the track around it is (%lld, %lld, %lld, %lld and %lld frames silent)",
      (long long)h[0].silent, (long long)h[1].silent, (long long)h[2].silent, (long long)h[3].silent,
      (long long)h[4].silent);
}

/* one bit of the very first frame's header: that frame is lost, and the next ones say how the stream counts. (Not in a
 * piece of a longer file: from which number on it counts, only the first can say) */
static void first_header(void) {
  static const struct {
    fm_kind_t k;
    int opens;
    const char *name;
  } F[] = {{{2, 16, 4096, 0, 300000, 0, 70}, 1, "numbers"},
           {{2, 16, 4608, 1, 300000, 0, 71}, 1, "places, blocks that change their size"},
           {{2, 16, 4096, 1, 300000, 0, 72, .steady = 1}, 1, "places, blocks of one size"},
           {{2, 16, 4096, 0, 300000, 0, 73, .lying = 1}, 1, "numbers that are said to be places"},
           {{2, 16, 4608, 1, 300000, 0, 74, .lying = 1}, 1, "places that are said to be numbers"},
           {{2, 16, 4096, 0, 300000, 5000, 75}, 0, "a piece of a longer file"}};

  int right = 0;
  for (int i = 0; i < 6; i++) {
    fm_t f;
    fm_make(&f, F[i].k);
    f.b[f.off[0] + 2] ^= 0x10;
    file_is(f.b, f.n);
    mdj_src_t s;
    heard_t h = NOTHING, j = NOTHING;
    const int r = mdj_src_open(&s, "/@link/x.flac", 0);
    const int64_t n = r ? 0 : read_on(&s, &f, INT64_MAX, &h);
    for (uint32_t k = 0; !r && k < 60; k++) {
      mdj_src_seek(&s, f.at[1] + fm_noise(k * 5 + 3) % (f.k.total - f.at[1] - 600));
      read_on(&s, &f, 500, &j);
    }
    const int ok = !F[i].opens
                       ? r == -1
                       : !r && n == f.k.total && h.silent == f.at[1] && h.right == n - f.at[1] && j.right == 60 * 500;
    if (!ok)
      printf(
          "       %s: open %d, %lld heard right, %lld silent, %lld wrong; jumps %lld right, %lld silent, %lld wrong\n",
          F[i].name, r, (long long)h.right, (long long)h.silent, (long long)h.wrong, (long long)j.right,
          (long long)j.silent, (long long)j.wrong);
    right += ok;
    if (!r)
      mdj_src_close(&s);
    fm_free(&f);
  }
  CHECK(
      right == 6,
      "one bit of the first frame's header, five ways to number the frames: that frame is silent, all others are heard in their places, and jumps are right; in a piece of a longer file, which begins somewhere: refused (%d of 6)",
      right);
}

/* ---- [4] ---- */
static void jumps(void) {
  printf("[4] jumps into such files\n");

  static const struct {
    int kind;
    int from, to;
  } D[] = {{T_RANDOM, 60, 100},   {T_ZEROS, 55, 100}, {T_MP3, 70, 100}, {T_24, 50, 100},
           {T_FLAC_PAST, 80, 81}, {T_RANDOM, 40, 60}, {T_WAV, 0, 30}};

  for (size_t d = 0; d < sizeof D / sizeof *D; d++) {
    size_t from = ours.n / 100 * (size_t)D[d].from + 1234,
           to = D[d].to == 100 ? ours.n : ours.n / 100 * (size_t)D[d].to;
    if (from < ours.off[0])
      from = ours.off[0];
    memcpy(bad, ours.b, ours.n);
    tail(D[d].kind, 3, bad + from, to - from);
    file_is(bad, ours.n);
    mdj_src_t s;
    if (mdj_src_open(&s, "/@link/x.flac", 0)) {
      CHECK(0, "%s from %d to %d %%: it opens", TAIL[D[d].kind], D[d].from, D[d].to);
      continue;
    }
    int right = 0, first = 0, mid = 0;
    uint32_t most = 0;
    const int times = 150;
    while (ours.off[mid + 1] < (from + to) / 2)
      mid++;
    for (int i = 0; i < times; i++) {
      const int64_t at =
          i == 0 ? ours.at[mid] : (int64_t)(fm_noise((uint32_t)(i * 31) + (uint32_t)d) % (ours.k.total - 3000));
      const uint32_t before = s.flac.reads;
      mdj_src_seek(&s, at);
      const uint32_t n = mdj_src_decode(&s, pcm, 3000);
      const uint32_t reads = s.flac.reads - before;
      if (i == 0)
        first = (int)reads;
      else if (reads > most)
        most = reads;
      heard_t h = NOTHING;
      hear(&ours, at, pcm, n, &h);
      int ok = n == 3000 && !h.wrong;
      for (uint32_t k = 0; ok && k < n; k++)
        ok = !whole_at(&ours, at + k, from, to) || pcm[k * 2] == ours.song[(at + k) * 2];
      if (!ok)
        printf("       a jump to %lld: %u frames, %lld right, %lld silent from %lld, %lld wrong from %lld\n",
               (long long)at, n, (long long)h.right, (long long)h.silent, (long long)h.first_silent, (long long)h.wrong,
               (long long)h.first_wrong);
      right += ok;
    }
    mdj_src_close(&s);
    CHECK(
        right == times && most <= 24,
        "%s from %d to %d %% of it, %d jumps: heard where the file is whole, silent elsewhere (%d right); %d reads for the first, into it, and at most %u for one later",
        TAIL[D[d].kind], D[d].from, D[d].to, times, right, first, most);
  }
}

/* samples that look like a frame's header, inside a good file: a jump that comes upon one does not take it for a
 * frame */
static void false_headers(void) {
  fm_t f;
  fm_make(&f, (fm_kind_t){1, 16, 4096, 0, 4096 * 120, 0, 60, 1});
  file_is(f.b, f.n);
  heard_t h = NOTHING;
  int jumps_made = 0;
  for (uint32_t i = 7; i < 120; i += 16) {
    for (int k = 0; k < 80; k++, jumps_made++) {
      mdj_src_t s;
      if (mdj_src_open(&s, "/@link/x.flac", 0))
        continue;
      /* (what the seeks have learned makes the next guess) */
      for (int j = 0; j < k % 4; j++)
        mdj_src_seek(&s, fm_noise((uint32_t)(k * 9 + j)) % f.k.total);
      const int64_t at = i * 4096 + 1200 + fm_noise((uint32_t)k + i * 1000) % 2000;
      mdj_src_seek(&s, at);
      hear(&f, at, pcm, mdj_src_decode(&s, pcm, 500), &h);
      mdj_src_close(&s);
    }
  }
  CHECK(
      jumps_made == 640 && h.right == jumps_made * 500,
      "samples that look like the header of another frame, in a good file: %d jumps to where they are, every sample right (%lld)",
      jumps_made, (long long)h.right);
  fm_free(&f);
}

/* ---- [5] ---- */
static int asked, stop_at;

static int stop_now(void) {
  return ++asked > stop_at;
}

static void told_to_stop(void) {
  printf("[5] a long search, and the reader told to stop\n");
  const size_t from = ours.off[300] + 100;
  for (int way = 0; way < 2; way++) {
    file_is(ours.b, from);
    file.more = 40u << 20;
    mdj_src_t s;
    const int r = mdj_src_open(&s, "/@link/x.flac", 0);
    s.stopped = stop_now;
    const int64_t at = way ? ours.k.total - 50000 : ours.at[300]; /* a jump into it, or the place where it begins */
    asked = 0;
    stop_at = 100;
    const uint32_t before = s.flac.reads;
    int io = 0;
    heard_t h = NOTHING;
    mdj_src_seek(&s, at);
    uint32_t n = mdj_src_decode(&s, pcm, 3000);
    const uint32_t reads = s.flac.reads - before;
    io = s.io_error;
    const int64_t stood = s.pos;
    stop_at = INT32_MAX;
    const uint32_t m = mdj_src_decode(&s, pcm, 3000);
    hear(&ours, at, pcm, m, &h);
    const uint32_t all = s.flac.reads - before;
    const uint32_t b2 = s.flac.reads;
    for (int i = 0; i < 20; i++) {
      mdj_src_seek(&s, ours.k.total - 100000 + i * 1000);
      mdj_src_decode(&s, pcm, 3000);
    }
    CHECK(
        !r && !n && io && stood == at && reads <= 112 && m == 3000 && h.silent == 3000 && all > 2000 &&
            s.flac.reads - b2 <= 20 * 24,
        "%s, 40 MB of rubbish behind it: told to stop after 100 looks it has made %u reads and gives nothing; asked again it goes on, %u reads in all, and gives silence; 20 more jumps into it take %u",
        way ? "a jump to a place that is not there" : "played up to the end of what is whole", reads, all,
        s.flac.reads - b2);
    mdj_src_close(&s);
  }
}

/* the same as it is loaded: no frame at its beginning, 40 MB to look through, and another pick */
static void load_stopped(void) {
  file_is(ours.b, ours.off[0]);
  file.more = 40u << 20;
  asked = 0;
  stop_at = 100;
  mdj_mp3_stop_hook = stop_now; /* (the player's own is there from its start) */
  mdj_src_t s;
  const int r = mdj_src_open(&s, "/@link/x.flac", 0), reads = file.reads;
  mdj_mp3_stop_hook = 0;
  if (!r)
    mdj_src_close(&s);
  CHECK(
      r == -1 && asked > 100 && reads < 400,
      "one that is being loaded, 40 MB of rubbish from its first frame on: told to stop after 100 looks, the load has made %d reads of the file and is over (7,800 without the stop)",
      reads);
}

/* what is asked of the file besides: one read for a header that is none; nothing more than that for a damage that was
 * looked through; and between two bad frames, whether to stop */
static void few_reads(void) {
  mdj_src_t s;
  heard_t h = NOTHING;
  /* rubbish from a frame's beginning on, and the reader told to stop: dr_flac by itself would read on through all of it
   * for the next header */
  file_is(ours.b, ours.off[300]);
  file.more = 40u << 20;
  int r = mdj_src_open(&s, "/@link/x.flac", 0);
  if (!r)
    read_on(&s, &ours, ours.at[300], &h);
  s.stopped = stop_now;
  asked = 0;
  stop_at = 1; /* (so that the header is looked for, and nothing behind it) */
  const int was = file.reads;
  const uint32_t none = r ? 1 : mdj_src_decode(&s, pcm, 1000);
  const int header = file.reads - was;
  if (!r)
    mdj_src_close(&s);
  /* 300,000 bytes gone: the search for what goes on behind them reads to the track's end. A loop over that place, five
   * times round */
  const size_t from = ours.off[200] + 3000, gone = 300000;
  memcpy(bad, ours.b, from);
  memcpy(bad + from, ours.b + from + gone, ours.n - from - gone);
  file_is(bad, ours.n - gone);
  uint32_t first = 0, most = 0;
  r |= mdj_src_open(&s, "/@link/x.flac", 0);
  for (int i = 0; i < 5 && !r; i++) {
    const uint32_t before = s.flac.reads;
    mdj_src_seek(&s, ours.at[198]);
    read_on(&s, &ours, 200000, &h);
    const uint32_t reads = s.flac.reads - before;
    if (i == 0)
      first = reads;
    else if (reads > most)
      most = reads;
  }
  if (!r)
    mdj_src_close(&s);
  /* a bit in each of 60 frames, every header known from the jumps to them: a jump to the last one goes back frame by
   * frame, and is told to stop */
  memcpy(bad, ours.b, ours.n);
  for (int f = 400; f < 460; f++)
    bad[(ours.off[f] + ours.off[f + 1]) / 2] ^= 1;
  file_is(bad, ours.n);
  r |= mdj_src_open(&s, "/@link/x.flac", 0);
  for (int f = 400; f < 460 && !r; f++)
    mdj_src_seek(&s, ours.at[f] + 10);
  s.stopped = stop_now;
  asked = stop_at = 0;
  const uint32_t before = s.flac.reads;
  const int ended = r ? 0 : mdj_src_seek(&s, ours.at[459] + 10), back = (int)(s.flac.reads - before);
  if (!r)
    mdj_src_close(&s);
  CHECK(
      !r && !none && header <= 4 && first > 300 && most <= 40 && ended == -1 && back <= 8 && !h.wrong,
      "a header that is none takes %d reads of the file; the damage that took %u to look through takes %u in a loop over it; a jump back over bad frames ends when it is told to, after %d",
      header, first, most, back);
}

/* ---- [6] ---- */
static void failing_reads(void) {
  printf("[6] reads that fail\n");
  int right = 0, times = 0, said = 0, all = 0;
  mdj_src_t s;
  file_is(ours.b, ours.n);
  if (!mdj_src_open(&s, "/@link/x.flac", 0)) {
    heard_t h = NOTHING;
    read_on(&s, &ours, 600000, &h);
    all = file.reads;
    mdj_src_close(&s);
  }
  for (int k = 6; k < all; k += 1 + all / 40, times++) {
    file_is(ours.b, ours.n);
    if (mdj_src_open(&s, "/@link/x.flac", 0))
      continue;
    file.fail_from = k;
    file.fail_to = k + 6;
    heard_t h = NOTHING;
    int64_t got = 0;
    int none = 0;
    for (int i = 0; i < 1000 && got < 600000; i++) {
      const int64_t at = s.pos;
      const uint32_t n = mdj_src_decode(&s, pcm, 3000);
      if (!n && s.io_error)
        none++;
      /* (as the window does when it is asked for a place) */
      if (!n && none == 2)
        mdj_src_seek(&s, at);
      hear(&ours, at, pcm, n, &h);
      got += n;
    }
    mdj_src_seek(&s, 1000000);
    const uint32_t n = mdj_src_decode(&s, pcm, 5000);
    hear(&ours, 1000000, pcm, n, &h);
    /* a jump back that fails: made again at the next read, and nothing from the place before it */
    file.fail_from = file.reads;
    file.fail_to = file.reads + 6;
    const int back = mdj_src_seek(&s, 200000 + k * 1000);
    uint32_t m = 0;
    for (int i = 0; i < 20 && !m; i++)
      m = mdj_src_decode(&s, pcm, 3000);
    hear(&ours, 200000 + k * 1000, pcm, m, &h);
    const int ok = got >= 600000 && n == 5000 && back == -1 && m == 3000 && h.right == got + n + m;
    if (!ok)
      printf("       from read %d on: %lld and %u frames, %lld right, %lld silent, %lld wrong\n", k, (long long)got, n,
             (long long)h.right, (long long)h.silent, (long long)h.wrong);
    right += ok;
    said += none > 0;
    mdj_src_close(&s);
  }
  CHECK(
      times > 20 && right == times && said == times,
      "six reads in a row that fail, at %d places: nothing is played for them, the reader says so, and every sample is right once they work again, after a jump back that failed too (%d of %d)",
      times, right, said);
}

/* a seek of the file that fails once, each in its turn: no damage either. One with a cluster of zeros, played over the
 * place, behind it and over it again */
static void failing_seeks(void) {
  static const int start[3] = {298, 310, 296};
  const size_t from = ours.off[300] + 100;
  int64_t lost = 0;
  memcpy(bad, ours.b, ours.n);
  memset(bad + from, 0, 4096);
  for (int f = 0; f < ours.frames; f++)
    if (ours.off[f + 1] > from && ours.off[f] < from + 4096)
      lost += ours.at[f + 1] - ours.at[f];
  int right = 0, times = 0, failed = 1;
  for (int k = 1; failed && k < 200; k++) {
    mdj_src_t s;
    file_is(bad, ours.n);
    if (mdj_src_open(&s, "/@link/x.flac", 0))
      break;
    file.bad_seek = file.seeks + k;
    heard_t h = NOTHING;
    int64_t all = 0;
    for (int i = 0; i < 3; i++) {
      int64_t n = 0;
      mdj_src_seek(&s, ours.at[start[i]]);
      for (int tries = 0; tries < 60 && n < 30000; tries++) {
        const uint32_t m = mdj_src_decode(&s, pcm, 3000);
        hear(&ours, ours.at[start[i]] + n, pcm, m, &h);
        n += m;
      }
      all += n;
    }
    failed = file.seeks >= file.bad_seek; /* (or there are no more of them) */
    times += failed;
    /* (what came in front of a failure is given, and the rest at the next try) */
    const int ok = all >= 90000 && h.silent == 2 * lost && h.right == all - h.silent;
    if (failed && !ok)
      printf("       seek %d failed: %lld frames, %lld right, %lld silent of %lld, %lld wrong\n", k, (long long)all,
             (long long)h.right, (long long)h.silent, (long long)(2 * lost), (long long)h.wrong);
    right += failed && ok;
    mdj_src_close(&s);
  }
  CHECK(
      times > 10 && right == times,
      "a seek of the file that fails once, each of %d in its turn, in one with a cluster of zeros: what is damaged is silent, twice as it is played twice, and nothing else (%d)",
      times, right);
}

/* ---- [8]: copies damaged at random, each played from its start and jumped about in ---- */
static uint32_t dice;

static uint32_t roll(uint32_t n) {
  return fm_noise(++dice) % n;
}

/* a damaged copy: the pieces it is made of, bytes of the FLAC or others */
typedef struct {
  const fm_t *f;

  /* (own: these bytes of the FLAC. Others stand in the copy already) */
  struct {
    size_t from, n;
    int own;
  } piece[32];

  int pieces;
  uint8_t *b;
  size_t n;
  int kinds; /* a bit for each kind of other bytes */
  int moved; /* bytes are gone, or there twice */
} copy_t;

static void copy_put(copy_t *c, size_t from, size_t n, int own) {
  if (n) {
    c->piece[c->pieces].from = from;
    c->piece[c->pieces].n = n;
    c->piece[c->pieces++].own = own;
  }
}

/* the byte of the copy at `at`, where it is the FLAC's */
static uint8_t copy_byte(const copy_t *c, size_t at) {
  int i = 0;
  while (i < c->pieces - 1 && at >= c->piece[i].n)
    at -= c->piece[i++].n;
  return c->piece[i].own ? c->f->b[c->piece[i].from + at] : 0;
}

/* n bytes of the copy from `at` on: written over with another file's, gone, or there twice */
enum { H_OVER, H_GONE, H_TWICE };

static void copy_harm(copy_t *c, size_t at, size_t n, int how) {
  copy_t was = *c;
  size_t pos = 0;
  c->pieces = 0;
  for (int i = 0; i < was.pieces; i++) {
    const size_t len = was.piece[i].n, a = at > pos ? at - pos : 0, z = at + n > pos ? at + n - pos : 0;
    const size_t from = a < len ? a : len, to = z < len ? z : len;
    copy_put(c, was.piece[i].from, how == 2 ? to : from, was.piece[i].own);
    if (how == 0)
      copy_put(c, 0, to - from, 0);
    copy_put(c, was.piece[i].from + (how == 2 ? from : to), len - (how == 2 ? from : to), was.piece[i].own);
    pos += len;
  }
}

static int is_whole(const copy_t *c, int frame) {
  const size_t from = c->f->off[frame], to = c->f->off[frame + 1];
  for (int i = 0; i < c->pieces; i++)
    if (c->piece[i].own && c->piece[i].from <= from && c->piece[i].from + c->piece[i].n >= to)
      return 1;
  return 0;
}

static int frame_at(const fm_t *f, int64_t at) {
  int i = 0, j = f->frames;
  while (j - i > 1) {
    const int m = (i + j) / 2;
    if (f->at[m] <= at)
      i = m;
    else
      j = m;
  }
  return i;
}

/* another FLAC that lies in the copy and has the shape of its own: nothing but the places of its frames tells it
 * apart */
static int is_like(const copy_t *c, int kind) {
  const fm_kind_t *a = &alien[kind - T_MONO].k, *o = &c->f->k;
  return c->kinds >> kind & 1 && a->channels == o->channels && a->bits == o->bits && a->block == o->block &&
         a->changing == o->changing;
}

/* is it the sample that such a one has at that place? */
static int is_alien(const copy_t *c, int64_t at, const int16_t *got) {
  for (int k = T_MONO; k < T_KINDS; k++) {
    const fm_t *a = &alien[k - T_MONO];
    const int64_t i = at + ((int64_t)c->f->k.number - (int64_t)a->k.number) * a->k.block;
    if (is_like(c, k) && i >= 0 && i < a->k.total && got[0] == a->song[i * 2] && got[1] == a->song[i * 2 + 1])
      return 1;
  }
  return 0;
}

typedef struct {
  int64_t heard, silent, missed, other, wrong, first;
} tally_t;

static void count(const copy_t *c, int64_t at, const int16_t *got, uint32_t n, tally_t *t) {
  for (uint32_t i = 0; i < n; i++, at++, got += 2) {
    const int16_t *want = c->f->song + at * 2;
    int64_t *what = &t->heard;
    if (got[0] != want[0] || got[1] != want[1])
      what = got[0] || got[1]                  ? is_alien(c, at, got) ? &t->other : &t->wrong
             : is_whole(c, frame_at(c->f, at)) ? &t->missed
                                               : &t->silent;
    if ((what == &t->missed || what == &t->wrong) && !t->missed && !t->wrong)
      t->first = at;
    ++*what;
  }
}

/* its bytes: the FLAC's own, and rubbish where another file's belong */
static void copy_make(copy_t *c) {
  c->b = malloc(c->n);
  size_t to = 0;
  for (int i = 0; i < c->pieces; i++) {
    if (c->piece[i].own)
      memcpy(c->b + to, c->f->b + c->piece[i].from, c->piece[i].n);
    else
      tail(T_RANDOM, (uint32_t)i, c->b + to, c->piece[i].n);
    to += c->piece[i].n;
  }
}

/* ---- [9] ---- */
static void two_places(void) {
  printf("[9] damage in two places, one of them longer or shorter than what it took the place of\n");

  /* there twice, and twice as many bytes of rubbish in between; the track's own last bytes in their place */
  enum { H_AGAIN = 10, H_OWN_END };

  static const struct {
    int how, at, n, how2, at2, n2;
    const char *name;
  } D[] = {
      /* (at: in percent of the file; at2 0: right behind the first place) */
      {H_GONE, 20, 400000, H_OVER, 80, 9000, "400,000 bytes gone, 9,000 written over further on"},
      {H_TWICE, 30, 600000, H_OVER, 80, 9000, "600,000 bytes twice, 9,000 written over further on"},
      {H_GONE, 30, 1000000, H_OVER, 80, 1, "10 s of it gone, one byte of it wrong further on"},
      {H_GONE, 20, 300000, H_GONE, 60, 300000, "300,000 bytes gone, and the same again further on"},
      {H_OVER, 20, 9000, H_GONE, 60, 400000, "9,000 written over, 400,000 gone further on"},
      {H_GONE, 20, 400000, H_TWICE, 60, 30000, "400,000 gone, 30,000 twice further on"},
      {H_GONE, 20, 400000, H_OVER, 0, 1, "400,000 gone, and one byte wrong in each of the first 12 frames behind them"},
      {H_GONE, 20, 400000, H_AGAIN, 60, 50000,
       "400,000 gone; further on 50,000 twice, and 100,000 of rubbish between the two"},
      {H_OWN_END, 30, 32768, H_OVER, 80, 0, "the track's own last 32 KB in place of 32 KB in its middle"},
      {H_GONE, 20, 400000, H_OWN_END, 0, 32768, "400,000 gone, and the track's own last 32 KB right behind them"}};

  const int times = (int)(sizeof D / sizeof *D);
  int right = 0;
  uint32_t jump = 0, played = 0;
  for (int i = 0; i < times; i++) {
    copy_t c = {.f = &ours, .n = ours.n};
    copy_put(&c, 0, ours.n, 1);
    for (int k = 1; k >= 0; k--) { /* (the further one first: its place is meant in the whole file) */
      const int how = k ? D[i].how2 : D[i].how;
      const size_t n = (size_t)(k ? D[i].n2 : D[i].n), one = ours.n / 100 * (size_t)D[i].at;
      size_t at = k ? ours.n / 100 * (size_t)D[i].at2 : one;
      if (k && !at && how == H_OWN_END) {
        at = one + (size_t)D[i].n;
      } else if (k && !at) {
        int f = 0;
        while (ours.off[f] < one + (size_t)D[i].n)
          f++;
        for (int j = 1; j < 12; j++)
          copy_harm(&c, ours.off[f + j] + 3000, n, how);
        at = ours.off[f] + 3000;
      }
      if (how == H_AGAIN) {
        copy_harm(&c, at, 3 * n, H_TWICE);
        copy_harm(&c, at + 3 * n, 2 * n, H_OVER);
        c.n += 3 * n;
        continue;
      }
      copy_harm(&c, at, n, how == H_OWN_END ? H_OVER : how);
      for (int j = 0; j < c.pieces && how == H_OWN_END; j++) {
        if (c.piece[j].own)
          continue;
        c.piece[j].own = 1;
        c.piece[j].from = ours.n - n;
      }
      if (how == H_GONE)
        c.n -= n;
      if (how == H_TWICE)
        c.n += n;
    }
    copy_make(&c);
    file_is(c.b, c.n);
    tally_t t = {0}, j = {0};
    int64_t got = 0;
    mdj_src_t s;
    const int r = mdj_src_open(&s, "/@link/x.flac", 0);
    for (uint32_t m; !r && (m = mdj_src_decode(&s, pcm, 3000)) > 0; got += m)
      count(&c, got, pcm, m, &t);
    if (!r && s.flac.reads > played)
      played = s.flac.reads;
    for (uint32_t k = 0; k < 100 && !r; k++) {
      const int64_t at = fm_noise(k * 3 + 11) % (ours.k.total - 3000);
      const uint32_t before = s.flac.reads;
      mdj_src_seek(&s, at);
      count(&c, at, pcm, mdj_src_decode(&s, pcm, 3000), &j);
      if (s.flac.reads - before > jump)
        jump = s.flac.reads - before;
    }
    if (!r)
      mdj_src_close(&s);
    free(c.b);
    const int ok = !r && got == ours.k.total && !t.missed && !t.wrong && !j.missed && !j.wrong;
    if (!ok)
      printf(
          "       %s: played: %lld heard, %lld silent, %lld missed, %lld wrong, from %lld on; 100 jumps: %lld heard, %lld missed, %lld wrong\n",
          D[i].name, (long long)t.heard, (long long)t.silent, (long long)t.missed, (long long)t.wrong,
          (long long)t.first, (long long)j.heard, (long long)j.missed, (long long)j.wrong);
    right += ok;
  }
  CHECK(
      right == times && jump <= ours.n / 16384 + 60 && played <= ours.n / DR_FLAC_BUFFER_SIZE + 700,
      "%d such copies: all that is whole is heard, played through and after a jump, and nothing in the wrong place (%d right); played through with %u reads at most (the whole file has %zu), and a jump that comes to one of the places reads the file once at most (%u reads of %zu)",
      times, right, played, ours.n / (size_t)DR_FLAC_BUFFER_SIZE, jump, ours.n / 16384);
}

static void at_random(int n, uint32_t seed) {
  printf("[8] %d copies damaged at random, each played from its start to its end, and 40 jumps in it\n", n);
  static const fm_kind_t K[] = {{2, 16, 4096, 0, 900000, 0, 40}, {2, 16, 1152, 0, 500000, 0, 41},
                                {2, 16, 4608, 1, 900000, 0, 42}, {1, 16, 4096, 0, 900000, 0, 43},
                                {2, 24, 4096, 0, 600000, 0, 44}, {2, 16, 4096, 0, 900000, 5000, 45},
                                {6, 16, 2048, 0, 200000, 0, 46}, {2, 16, 4096, 0, 3000000, 20, 47}};

  enum { SHAPES = sizeof K / sizeof *K };

  static fm_t f[SHAPES];
  int good = 0, odd = 0, bad_ones = 0, cut = 0;
  double cost = 0; /* (reads, in lengths of the file) */
  uint32_t most = 0;
  tally_t all = {0};
  for (int i = 0; i < n; i++) {
    dice = seed * 1000003u + (uint32_t)i * 4099u;
    fm_t *o = &f[i % SHAPES];
    if (!o->b)
      fm_make(o, K[i % SHAPES]);
    copy_t c = {.f = o, .n = o->n};
    copy_put(&c, 0, o->n, 1);
    const size_t head = o->off[0];
    const int times = 1 + (int)roll(3), moves = roll(5) == 0;
    static uint8_t *other_bytes;
    if (!other_bytes)
      other_bytes = malloc(1 << 25);
    size_t at[3], len[3];
    int kind[3], bit[3] = {-1, -1, -1};
    uint8_t was[3] = {0, 0, 0};
    for (int j = 0; j < times; j++) {
      at[j] = head + (size_t)(((uint64_t)roll(1u << 30) * (c.n - head)) >> 30);
      const uint32_t reach = 4 + roll(20);
      len[j] = 1 + roll(1u << reach);
      /* (to the end) */
      if (roll(6) == 0)
        len[j] = c.n;
      if (len[j] > c.n - at[j])
        len[j] = c.n - at[j];
      kind[j] = (int)roll(T_KINDS);
      if (roll(4) == 0) {
        len[j] = 1;
        bit[j] = (int)roll(8);
      }
      if (moves && j == 0) {
        const int how = 1 + (int)roll(2);
        if (how == 2 && len[j] > c.n / 2)
          len[j] = c.n / 2;
        copy_harm(&c, at[j], len[j], how);
        c.moved = how;
        c.n = how == H_GONE ? c.n - len[j] : c.n + len[j];
        kind[j] = -1;
        continue;
      }
      if (at[j] >= c.n)
        len[j] = 0;
      was[j] = copy_byte(&c, at[j]);
      copy_harm(&c, at[j], len[j], H_OVER);
      if (bit[j] < 0)
        c.kinds |= 1 << kind[j];
    }
    copy_make(&c);
    for (int j = 0; j < times; j++) {
      if (kind[j] < 0 || !len[j])
        continue;
      if (bit[j] >= 0)
        c.b[at[j]] = (uint8_t)(was[j] ^ 1 << bit[j]);
      else
        tail(kind[j], roll(1000), c.b + at[j], len[j]);
    }
    file_is(c.b, c.n);
    tally_t t = {0};
    int64_t got = -1;
    mdj_src_t s;
    if (!mdj_src_open(&s, "/@link/x.flac", 0)) {
      got = 0;
      for (uint32_t m; (m = mdj_src_decode(&s, pcm, 1 + roll(8000))) > 0; got += m)
        if (got + m <= o->k.total)
          count(&c, got, pcm, m, &t);
      if (roll(2)) { /* (the jumps: in the reader as it is now, or in a new one) */
        mdj_src_close(&s);
        mdj_src_open(&s, "/@link/x.flac", 0);
      }
      for (int j = 0; j < 40; j++) {
        const int64_t to_at = roll(o->k.total);
        const uint32_t before = s.flac.reads;
        mdj_src_seek(&s, to_at);
        const uint32_t m = mdj_src_decode(&s, pcm, 1 + roll(8000));
        if (!m)
          t.wrong++;
        count(&c, to_at, pcm, m, &t);
        if (j > 4 && s.flac.reads - before > most)
          most = s.flac.reads - before;
      }
      const double times_read = (double)s.flac.reads * 16384 / (double)(c.n + 16384 * 100);
      if (times_read > cost)
        cost = times_read;
      if (getenv("FLAC_COST") && times_read > atof(getenv("FLAC_COST"))) {
        printf("       cost %.1f, copy %d (shape %d, moved %d):", times_read, i, i % SHAPES, c.moved);
        for (int j = 0; j < times; j++)
          printf(" %s %zu+%zu", kind[j] < 0 ? "moved" : bit[j] >= 0 ? "a bit" : TAIL[kind[j]], at[j], len[j]);
        printf(" of %zu\n", o->n);
      }
      mdj_src_close(&s);
    }
    int left = 0; /* (is a frame of it whole? One without any is not opened: no_frame) */
    for (int j = 0; j < o->frames && !left; j++)
      left = is_whole(&c, j);
    const int fine = left ? got == o->k.total && !t.wrong && !t.missed && !t.other : got < 0;
    int same = 0;
    for (int k = T_MONO; k < T_KINDS; k++)
      same |= is_like(&c, k);
    same = same && !t.wrong && got == o->k.total;
    /* (bytes gone or twice, and the end of it lost as well: what lies between can be silent, as nothing tells it from
     * another file's) */
    const int no_end = c.moved && !is_whole(&c, o->frames - 1) && got == o->k.total && !t.wrong && !t.other;
    good += fine;
    odd += !fine && same;
    cut += !fine && !same && no_end;
    if (!fine && ((!same && !no_end) || getenv("FLAC_ODD"))) {
      bad_ones++;
      if (bad_ones < 20) {
        printf("       copy %d (shape %d%s):", i, i % SHAPES,
               c.moved == 1   ? ", bytes gone"
               : c.moved == 2 ? ", bytes twice"
                              : "");
        for (int j = 0; j < times; j++)
          printf(" %s %zu+%zu", kind[j] < 0 ? "moved" : bit[j] >= 0 ? "a bit" : TAIL[kind[j]], at[j], len[j]);
        printf(
            " of %zu: %lld frames of %u, %lld heard, %lld silent, %lld missed, %lld another's, %lld wrong, from %lld on\n",
            o->n, (long long)got, o->k.total, (long long)t.heard, (long long)t.silent, (long long)t.missed,
            (long long)t.other, (long long)t.wrong, (long long)t.first);
      }
    }
    all.heard += t.heard;
    all.silent += t.silent;
    all.missed += t.missed;
    all.other += t.other;
    all.wrong += t.wrong;
    free(c.b);
  }
  CHECK(
      good + odd + cut == n && cut <= n / 25 + 2 && cost < 12,
      "%d copies: what is whole is heard, what is damaged is silent (%lld and %lld of the track's frames), but for %d with bytes gone or twice and no end; at most %u reads a jump, and for all that was done with one %.1f times its length. In %d of them another FLAC of the same shape is heard after a jump, or a part of the track is not (%lld and %lld frames)",
      n, (long long)all.heard, (long long)all.silent, cut, most, cost, odd, (long long)all.other,
      (long long)all.missed);
}

/* ---- [7] ---- */
static char log_path[700];

static app_t *new_app(void) {
  app_t *a = calloc(1, sizeof *a);
  a->au.run = 1;
  pthread_mutex_init(&a->dk.mx, 0);
  a->dk.pitch_q16 = 65536;
  a->dk.fader_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  mdj_rd_init(&a->inp.rd);
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->cfg.set);
  a->cfg.set.auto_cue = 0;
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  a->net.bt.idx = INT64_MIN;
  app_apply_settings(a);
  mdj_sync_init(&a->net.sync, 0);
  a->ui.screen = SCREEN_DECK;
  g_link_app = a;
  return a;
}

static void the_player(void) {
  printf("[7] the player whole\n");
  app_t *a = new_app();
  a->simu.sim = 1; /* (a load is waited for, and the decoder runs where it is asked to) */
  int right = 0, ends = 0;
  heard_t h = NOTHING;
  const int kinds[] = {T_RANDOM, T_MP3, T_THREE, T_24, T_LONGER, T_FLAC_PAST};
  const int times = (int)(sizeof kinds / sizeof *kinds);
  for (int k = 0; k < times; k++) {
    const size_t from = ours.off[120 + 9 * k] + 2000;
    int whole = 0;
    while (ours.off[whole + 1] <= from)
      whole++;
    memcpy(bad, ours.b, from);
    tail(kinds[k], (uint32_t)k, bad + from, ours.n - from);
    file_is(bad, ours.n);
    const int r = app_load_files(a, "/@link/x.flac", 0, 0, 0);
    mdj_deck_t *d = a->dk.deck;
    h = NOTHING;
    int64_t at = 0;
    int ended = 0;
    if (!r && d) {
      mdj_deck_seek(d, ours.at[whole] - 100000); /* 2.3 s in front of the place */
      /* (the first one, loaded into an empty deck, plays by itself) */
      if (!d->clk.playing)
        mdj_play_pause(d);
      static int16_t b[256 * 2];
      for (int i = 0; i < 20000 && !ended; i++) {
        for (int j = 0; j < 4; j++)
          mdj_pcm_fill_step(&a->dec.win);
        at = mdj_clock_frame(&d->clk);
        mdj_deck_render(d, b, 256);
        ended = d->clk.ended;
        if (i > 200 && !ended && at + 256 < ours.k.total)
          hear(&ours, at, b, 256, &h);
      }
    }
    const int64_t due = ours.at[whole];
    const int ok = !r && d && !h.wrong && h.right > 30000 && h.first_silent >= due - 256 && h.first_silent <= due + 256;
    if (!ok)
      printf("       %s behind frame %d: load %d, %lld right, silent from %lld (due at %lld), %lld wrong from %lld\n",
             TAIL[kinds[k]], whole, r, (long long)h.right, (long long)h.first_silent, (long long)due,
             (long long)h.wrong, (long long)h.first_wrong);
    right += ok;
    ends += ended;
  }
  CHECK(
      right == times,
      "a FLAC with a foreign end, six kinds, loaded and played up to it and on: the track up to the place, silence from there (%d of %d; before, the player ended there)",
      right, times);
  CHECK(
      ends == times,
      "and the time goes on to the track's end, where CONTINUE has its turn (%d of %d; before, the deck stood at the place for good)",
      ends, times);
  app_unload(a);

  /* one without a frame: not loaded, and the DJ reads why */
  memcpy(bad, ours.b, ours.n);
  memset(bad + ours.off[0], 0, ours.n - ours.off[0]);
  file_is(bad, ours.n);
  a->ui.toast[0] = 0;
  const int refused = app_load_files(a, "/@link/x.flac", 0, 0, 0);
  CHECK(refused == -1 && !a->dk.deck && !strcmp(a->ui.toast, "CANNOT LOAD THIS TRACK"),
        "a FLAC of zeros is not loaded, and the player says: %s", a->ui.toast);

  /* as on the unit: the decoder on its own thread. The window fills ahead of the music, so it comes to the end of what
   * is whole by itself, and searches: 40 MB, a read every 8 ms, 20 seconds of it. Then another track is picked */
  a->simu.sim = 0;
  /* first one with two damaged places near its beginning: the log says once that it is damaged, and from where on. So
   * the DJ's silence has a reason that can be looked up */
  memcpy(bad, ours.b, ours.n);
  memset(bad + ours.off[40] + 100, 0, 4096);
  memset(bad + ours.off[60] + 100, 0, 4096);
  file_is(bad, ours.n);
  int at_s = 0, said = 0;
  char line[400];
  const int two = app_load_files(a, "/@link/x.flac", 0, 0, 0);
  for (int i = 0; i < 20000 && (a->load.loading || a->load.ld_chk); i++) {
    app_load_poll(a);
    usleep(1000);
  }
  for (int i = 0; i < 20000 && MDJ_LOAD(file.reads) < (int)(ours.off[90] / 4096); i++)
    usleep(1000);
  app_unload(a);
  fflush(stderr);
  FILE *log = fopen(log_path, "r");
  while (log && fgets(line, sizeof line, log))
    said += sscanf(line, "decoder: the track's FLAC is damaged: silence where a part of it is missing, first at %d s",
                   &at_s) == 1;
  if (log)
    fclose(log);
  CHECK(
      !two && said == 1 && at_s == (int)(ours.at[40] / 44100),
      "one damaged in two places, played by the decoder's own thread: the log says so once, and that the silence begins at %d s (%d)",
      at_s, said);

  file_is(ours.b, ours.off[100] + 100);
  file.more = 40u << 20;
  file.wait_us = 8000;
  const int r = app_load_files(a, "/@link/x.flac", 0, 0, 0);
  for (int i = 0; i < 20000 && (a->load.loading || a->load.ld_chk); i++) {
    app_load_poll(a);
    usleep(1000);
  }
  const int loaded = !r && a->trk.have_track, whole = (int)((ours.off[100] >> 14) + 60);
  for (int i = 0; i < 20000 && MDJ_LOAD(file.reads) < whole; i++)
    usleep(1000);
  const int before = MDJ_LOAD(file.reads);
  usleep(200000);
  const int busy = MDJ_LOAD(file.reads) - before;
  const int64_t t = mdj_now_us();
  app_unload(a);
  const int64_t held = mdj_now_us() - t;
  const int after = MDJ_LOAD(file.reads);
  usleep(100000);
  CHECK(
      loaded && busy > 5 && held < 400000 && MDJ_LOAD(file.reads) == after,
      "the decoder in the middle of a search (%d reads in 200 ms), and the next track is picked: the main loop waits %lld ms for it (before: until the file was read, twice)",
      busy, (long long)held / 1000);
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: flac_test WORK_DIR TESTDATA_DIR [--player | COPIES [SEED]]\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  mdj_fopen_hook = file_open;
  char p[700];
  snprintf(log_path, sizeof log_path, "%s/flac.log", argv[1]);
  /* (the player's lines) */
  if (!freopen(log_path, "w", stderr))
    return 2;
  static const char *const O[2] = {"synth_caseA.mp3", "synth_src.wav"};
  for (int i = 0; i < 2; i++) {
    uint64_t n = 0;
    snprintf(p, sizeof p, "%s/%s", argv[2], O[i]);
    other[i] = mdj_file_whole(p, 1 << 24, &n);
    other_n[i] = (size_t)n;
    if (!other[i]) {
      CHECK(0, "%s: not there", p);
      return verdict();
    }
  }
  const int player = argc > 3 && !strcmp(argv[3], "--player"), copies = argc > 3 && !player ? atoi(argv[3]) : 160;
  fm_make(&ours, (fm_kind_t){2, 16, 4096, 0, 44100 * 70, 0, 30});
  bad = malloc(ours.n + 100000);
  if (argc == 3) {
    decoder_alone();
    good_ones();
    foreign_ends();
    no_frame();
    in_the_middle();
    not_the_tracks();
    first_header();
    jumps();
    false_headers();
    told_to_stop();
    load_stopped();
    few_reads();
    failing_reads();
    failing_seeks();
    two_places();
  }
  if (argc == 3 || player)
    the_player();
  if (!player)
    at_random(copies, argc > 4 ? (uint32_t)atoi(argv[4]) : 1);
  if (fails)
    return verdict();
  printf("PASSED: %d checks, 0 failure(s)\n", oks); /* ok64 of verify.sh takes their number, too */
  return 0;
}
