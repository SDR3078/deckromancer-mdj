/* mdj_parts.h — the one reader for what a file says about itself: its length, the parts it is made of, and the numbers
 * in them.
 *
 * The rule: a size or a place that comes from a file is unsigned, has 64 bits, and is compared with what is left before
 * it is used: before a read, before a step, and before an allocation. A damaged file on a DJ's stick may say anything,
 * and on the unit a long has 32 bits: a length near 2^32 kept in one would be a small number, or a negative one. So no
 * reader keeps a size or a place in a long, and none has a walk of its own.
 *
 *   mdj_be16 .. mdj_le32               a number as the file writes it
 *   mdj_put_be16 .. mdj_put_le32       ... and written
 *   mdj_fnv                            a checksum of bytes
 *   mdj_file_len, mdj_file_at          an open file's length; the next read at a place in it
 *   mdj_file_whole                     a whole file in memory, never more than its caller allows
 *   mdj_walk_chunks, _tags, _entries   the parts of a file, looked at in turn by mdj_walk_next
 *   mdj_walk_file_tags, _file_entries  the same of an analysis file that is not in memory
 *
 * tests/parts_test.c; FINDINGS Addendum 102 §2 */
#ifndef MDJ_PARTS_H
#define MDJ_PARTS_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include "mdj_fopen.h"

/* ---- numbers ---- */
static inline uint16_t mdj_be16(const uint8_t *p) {
  return (uint16_t)((p[0] << 8) | p[1]);
}

static inline uint32_t mdj_be32(const uint8_t *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static inline uint16_t mdj_le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}

static inline uint32_t mdj_le32(const uint8_t *p) {
  return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ... and written */
static inline void mdj_put_be16(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 8);
  p[1] = (uint8_t)v;
}

static inline void mdj_put_be32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
}

static inline void mdj_put_le32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

/* a checksum, FNV-1a: over the n bytes at d, going on from h (MDJ_FNV0 to begin with) */
#define MDJ_FNV0 2166136261u

static inline uint32_t mdj_fnv(uint32_t h, const uint8_t *d, uint64_t n) {
  for (const uint8_t *end = d + n; d < end; d++) {
    h ^= *d;
    h *= 16777619u;
  }
  return h;
}

/* ---- an open file ---- */
/* the longest file a reader takes: 2 GB less a byte. An MP3's frame index, the frames of a track and the file service
 * between two players all count in 32 bits */
#define MDJ_FILE_MAX 0x7fffffffu

/* the length of f in *n: 1. 0 when it cannot be told, or (errno EFBIG) when it is above MDJ_FILE_MAX */
__attribute__((noinline, unused)) static int mdj_file_len(FILE *f, uint64_t *n) {
  *n = 0;
  if (fseeko(f, 0, SEEK_END))
    return 0;
  off_t end = ftello(f);
  if (end < 0)
    return 0;
  if ((uint64_t)end > MDJ_FILE_MAX) {
    errno = EFBIG;
    return 0;
  }
  *n = (uint64_t)end;
  return 1;
}

/* the next read of f begins at its byte `at`: 1, or 0 */
__attribute__((noinline, unused)) static int mdj_file_at(FILE *f, uint64_t at) {
  if (at > MDJ_FILE_MAX)
    return 0;
  return fseeko(f, (off_t)at, SEEK_SET) == 0;
}

/* The most bytes the player takes of each of a track's three analysis files, and the longest track that fits. They grow
 * with the track, and so does what is made of them (all of it together: MDJ_PLAYER_RAM, app_loadjob.h; the sizes:
 * FINDINGS Addendum 102 §1).
 *   the .DAT   8 bytes a beat: 10 hours at 200 BPM
 *   the .EXT   456 bytes a second, its waveforms PWV3 and PWV5: 5 hours
 *   the .2EX   450 bytes a second, its waveform PWV7: 3 hours 50 minutes. A longer track has its RGB waveform
 *              instead */
#define MDJ_DAT_MAX (1u << 20)
#define MDJ_EXT_MAX (8u << 20)
#define MDJ_2EX_MAX (6u << 20)

/* The whole file at `path` in memory (malloc'd), its length in *n. The caller says how many bytes it may have, because
 * every page the player allocates on the unit is RAM, locked and without swap (SAFETY D4): a longer file is refused
 * before anything is allocated. 0 when there is nothing to give, and errno says why: what the open said (ENOENT; over
 * LINK ETIMEDOUT for no answer), EFBIG (longer than max), ENOMEM, or what the read said (EIO where it said nothing). An
 * empty file is a block with *n 0. */
__attribute__((noinline, unused)) static uint8_t *mdj_file_whole(const char *path, uint64_t max, uint64_t *n) {
  *n = 0;
  FILE *f = mdj_fopen(path, "rb");
  if (!f)
    return 0;
  uint64_t len = 0;
  uint8_t *d = 0;
  int why = 0;
  errno = 0;
  if (!mdj_file_len(f, &len))
    why = errno ? errno : EIO;
  else if (len > max)
    why = EFBIG;
  else if (!mdj_file_at(f, 0))
    why = EIO;
  else if (!(d = (uint8_t *)malloc(len ? (size_t)len : 1)))
    why = ENOMEM;
  else {
    errno = 0;
    if (fread(d, 1, (size_t)len, f) != len)
      why = errno ? errno : EIO;
  }
  fclose(f);
  if (why) {
    free(d);
    errno = why;
    return 0;
  }
  *n = len;
  return d;
}

/* ---- the parts of a file ----
 * A WAV and an AIFF are chunks, an analysis file (PMAI) is tags, and its cue tags hold entries. Each part begins with a
 * header that says how long it is. A walk looks at them in turn:
 *   - it only moves forward, by a header's length at least, and never past the end;
 *   - it looks at no more parts than it was told to;
 *   - a tag or an entry whose length does not fit ends it: nothing after it can be placed;
 *   - a chunk longer than what is left is still given, as the last one: a file cut short has its sound in such a
 *     chunk. */
enum { MDJ_CHUNKS_LE, MDJ_CHUNKS_BE, MDJ_TAGS, MDJ_ENTRIES };

/* The most chunks a walk over a WAV or an AIFF looks at. A good file has a few dozen. In a damaged one rubbish reads as
 * chunks too, and a pick from the own stick waits for this walk on the main loop. Zeros are empty chunks of 8 bytes,
 * read one after the other: 65,536 of them, so a gap of up to 512 KB is walked over, but not 60 MB, which took the unit
 * minutes. Any other chunk may cost a seek: 1,024 of those */
#define MDJ_CHUNKS_MAX  65536u
#define MDJ_CHUNKS_FULL 1024u

#ifndef MDJ_WALK_HOOK
/* tests/badlen_test.c counts the parts looked at (never defined in a build of the player) */
#define MDJ_WALK_HOOK() ((void)0)
#endif

typedef struct {
  const uint8_t *mem; /* the bytes, where they are in memory */
  FILE *f;            /* else the file they are read from */
  uint64_t at;        /* where the next part begins */
  uint64_t end;       /* where the parts end */
  uint64_t pos;       /* (a file's) where f stands: a part right after the last read needs no seek */
  uint32_t parts;     /* how many more are looked at (of a file's chunks, one that is not empty counts as 64) */
  uint32_t least;     /* the shortest a tag or an entry can be, its header with it */
  int kind;           /* MDJ_CHUNKS_LE .. MDJ_ENTRIES */
  int failed;         /* (a file's) a read or a seek of it failed: what the walk did not find may be there */
  uint8_t h[12];      /* (a file's) the header last read */
} mdj_walk_t;

typedef struct {
  const uint8_t *p; /* its header; where the bytes are in memory, all of it */
  uint64_t at;      /* where it begins */
  uint64_t len;     /* how long it says it is, its header with it */
  uint64_t left;    /* how many bytes there are from its beginning to the end */
  uint32_t head;    /* how long its header is */
} mdj_part_t;

/* the chunks of the file f, `end` bytes long, from its byte `at` on; kind: MDJ_CHUNKS_LE (a WAV's) or MDJ_CHUNKS_BE (an
 * AIFF's) */
static inline void mdj_walk_chunks(mdj_walk_t *w, FILE *f, uint64_t at, uint64_t end, int kind) {
  memset(w, 0, sizeof *w);
  w->f = f;
  w->at = at;
  w->end = end;
  w->pos = UINT64_MAX; /* (not known: the first read seeks) */
  w->parts = MDJ_CHUNKS_MAX;
  w->kind = kind;
}

/* a walk over the tags of an analysis file, `n` bytes long, whose first 12 are at h: 1, or 0 when it is none */
static inline int mdj_walk_tags_begin(mdj_walk_t *w, const uint8_t *h, uint64_t n) {
  if (memcmp(h, "PMAI", 4))
    return 0;
  w->at = mdj_be32(h + 4);
  w->end = n;
  w->parts = w->at < 12 ? 0 : UINT32_MAX; /* (a file header shorter than its own fields: no tag of it is looked at) */
  w->least = 12;
  w->kind = MDJ_TAGS;
  return 1;
}

/* the tags of the n bytes at d: 1, or 0 when they are no analysis file */
__attribute__((noinline, unused)) static int mdj_walk_tags(mdj_walk_t *w, const uint8_t *d, uint64_t n) {
  memset(w, 0, sizeof *w);
  w->mem = d;
  return d && n >= 16 && mdj_walk_tags_begin(w, d, n);
}

/* the entries in the tag t, from its byte `at` on, none of them shorter than `least` */
static inline void mdj_walk_entries(mdj_walk_t *w, const mdj_part_t *t, uint64_t at, uint32_t least) {
  memset(w, 0, sizeof *w);
  w->mem = t->p;
  w->at = at;
  w->end = t->len;
  w->parts = UINT32_MAX;
  w->least = least;
  w->kind = MDJ_ENTRIES;
}

/* n bytes of what is walked over, from its byte `at` on, into b: 1. 0 when they are not all there */
__attribute__((noinline, unused)) static int mdj_walk_read(mdj_walk_t *w, uint64_t at, void *b, size_t n) {
  if (at > w->end || w->end - at < n)
    return 0;
  if (w->mem) {
    memcpy(b, w->mem + at, n);
    return 1;
  }
  size_t got = at == w->pos || mdj_file_at(w->f, at) ? fread(b, 1, n, w->f) : 0;
  w->pos = got == n ? at + n : UINT64_MAX;
  if (got != n)
    w->failed = 1;
  return got == n;
}

/* the tags of the open file f, n bytes long, each read as the walk comes to it: 1, or 0 when it is no analysis file (or
 * cannot be read) */
__attribute__((noinline, unused)) static int mdj_walk_file_tags(mdj_walk_t *w, FILE *f, uint64_t n) {
  memset(w, 0, sizeof *w);
  w->f = f;
  w->end = n;
  w->pos = UINT64_MAX; /* (not known: the first read seeks) */
  return n >= 16 && mdj_walk_read(w, 0, w->h, 12) && mdj_walk_tags_begin(w, w->h, n);
}

/* the entries in the tag t of such a walk */
static inline void mdj_walk_file_entries(mdj_walk_t *w, mdj_walk_t *tags, const mdj_part_t *t, uint64_t at,
                                         uint32_t least) {
  memset(w, 0, sizeof *w);
  w->f = tags->f;
  w->at = t->at + at;
  w->end = t->at + t->len;
  w->pos = tags->pos = UINT64_MAX; /* (one file for both: each seeks before it reads on) */
  w->parts = UINT32_MAX;
  w->least = least;
  w->kind = MDJ_ENTRIES;
}

/* The next part in *t: 1. 0 when there is none: the end is reached, a header is cut short or cannot be read, as many
 * parts as were asked for have been looked at, or a tag or an entry does not fit. Then w->at==w->end says that the
 * parts fill the file exactly. */
__attribute__((noinline, unused)) static int mdj_walk_next(mdj_walk_t *w, mdj_part_t *t) {
  const int chunks = w->kind < MDJ_TAGS;
  const uint32_t head = chunks ? 8 : 12;
  if (!w->parts || w->at > w->end || w->end - w->at < head)
    return 0;
  MDJ_WALK_HOOK();
  t->at = w->at;
  t->left = w->end - w->at;
  t->p = w->mem ? w->mem + w->at : w->h;
  if (!w->mem && !mdj_walk_read(w, w->at, w->h, head))
    return 0;
  if (chunks) {
    t->head = head;
    t->len = (uint64_t)(w->kind == MDJ_CHUNKS_BE ? mdj_be32(t->p + 4) : mdj_le32(t->p + 4)) + head;
  } else {
    t->head = mdj_be32(t->p + 4);
    t->len = mdj_be32(t->p + 8);
    if (t->len < w->least || t->len > t->left)
      return 0;
    if (w->kind == MDJ_TAGS && t->head > t->len)
      return 0;
  }
  const uint32_t counts = chunks && t->len > head ? MDJ_CHUNKS_MAX / MDJ_CHUNKS_FULL : 1;
  w->parts = w->parts > counts ? w->parts - counts : 0;
  if (t->len >= t->left) { /* the last one: it ends where the file does, or says that it goes on after it */
    w->at = w->end;
    return 1;
  }
  w->at += t->len;
  /* (a chunk of an odd length is followed by one byte) */
  if (chunks)
    w->at += t->len & 1;
  return 1;
}
#endif
