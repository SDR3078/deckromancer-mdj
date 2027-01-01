/* parts_test — the one reader for a file's length, its parts and its numbers (src/common/mdj_parts.h; release A64,
 * FINDINGS Addendum 102 §2).
 *
 *   [1] numbers in both byte orders, their top bits set
 *   [2] a file's length, a place in it and a whole file in memory: the maximum held before a byte is allocated, a file
 *       of 2 GB and more refused in a 32-bit build as in a 64-bit one, errno the reason each time, nothing left
 *       allocated or open
 *   [3] the parts of a file, on made-up lengths: 0, 1, near 2^31 and 2^32, one more than is left; a chunk that goes on
 *       past the end is given as the last one, a tag or an entry that does is not; the walk ends, and says whether the
 *       parts filled the file
 *   [4] a walk over a file: no more parts than the maximum, fewer of those that may cost a seek; one seek for chunks
 *       that follow each other
 *   [5] 60,000 random files, each walk held against a second, plain one of this test's own
 *
 * usage: parts_test WORK_DIR   (a file of 2 GB is made there, sparse: a few KB of disk) */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

/* ---- the allocations the header makes: counted, and refused when asked ---- */
static size_t t_largest; /* the largest block asked for */
static int t_blocks;     /* blocks not given back */
static int t_no_memory;

static void *t_malloc(size_t n) {
  if (n > t_largest)
    t_largest = n;
  if (t_no_memory) {
    errno = ENOMEM;
    return 0;
  }
  void *p = malloc(n);
  if (p)
    t_blocks++;
  return p;
}

static void t_free(void *p) {
  if (p)
    t_blocks--;
  free(p);
}

static long t_looked; /* the parts looked at */
#define MDJ_WALK_HOOK() (t_looked++)
#define malloc(n)       t_malloc(n)
#define free(p)         t_free(p)
#include "common/mdj_parts.h"
#undef malloc
#undef free
#include "check.h"

/* ---- streams that misbehave: a file whose length and reads are this test's ---- */
typedef struct {
  const uint8_t *d;
  uint64_t says; /* the length it tells */
  uint64_t has;  /* the bytes it gives before a read fails */
  uint64_t at;
  int fail; /* the errno of a read past them (0: just the end) */
  long seeks, closed;
} odd_t;

static odd_t odd;

static ssize_t odd_read(void *c, char *b, size_t n) {
  odd_t *o = c;
  if (o->at >= o->has) {
    if (!o->fail)
      return 0;
    errno = o->fail;
    return -1;
  }
  if (n > o->has - o->at)
    n = (size_t)(o->has - o->at);
  if (o->d)
    memcpy(b, o->d + o->at, n);
  else
    memset(b, 0, n);
  o->at += n;
  return (ssize_t)n;
}
#ifdef __GLIBC__
typedef off64_t t_off_t;
#else
typedef off_t t_off_t;
#endif
static int odd_seek(void *c, t_off_t *to, int from) {
  odd_t *o = c;
  o->seeks++;
  int64_t base = from == SEEK_SET ? 0 : from == SEEK_CUR ? (int64_t)o->at : (int64_t)o->says;
  if (base + *to < 0)
    return -1;
  o->at = (uint64_t)(base + *to);
  *to = (t_off_t)o->at;
  return 0;
}

static int odd_close(void *c) {
  ((odd_t *)c)->closed++;
  return 0;
}

static FILE *odd_open(const char *path, const char *mode) {
  (void)path;
  (void)mode;
  odd.at = 0;
  cookie_io_functions_t io = {odd_read, 0, odd_seek, odd_close};
  return fopencookie(&odd, "rb", io);
}

static void numbers(void) {
  printf("[1] numbers\n");
  const uint8_t b[4] = {0xfe, 0x81, 0x90, 0xa7};
  CHECK(mdj_be16(b) == 0xfe81 && mdj_be32(b) == 0xfe8190a7u && mdj_le16(b) == 0x81fe && mdj_le32(b) == 0xa79081feu,
        "fe 81 90 a7: %x, %x, %x and %x", mdj_be16(b), mdj_be32(b), mdj_le16(b), mdj_le32(b));
}

/* a file of n bytes at p, all but its first and last hole; 0 when it is there */
static int make_file(const char *p, uint64_t n) {
  int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    return -1;
  int bad = 0;
  if (n)
    bad = pwrite(fd, "a", 1, 0) != 1 || pwrite(fd, "z", 1, (off_t)(n - 1)) != 1;
  return close(fd) || bad;
}

/* the file at p in memory, at most max bytes: its errno, 0 for a block. The block's first and last byte in *ends, its
 * length in *n */
static int whole(const char *p, uint64_t max, uint64_t *n, int *ends) {
  t_largest = 0;
  errno = 0;
  uint8_t *d = mdj_file_whole(p, max, n);
  int e = d ? 0 : errno;
  *ends = d && *n ? d[0] << 8 | d[*n - 1] : 0;
  if (d)
    t_free(d);
  return e;
}

static int open_files(void) {
  int n = 0;
  for (int fd = 0; fd < 256; fd++)
    n += fcntl(fd, F_GETFD) >= 0;
  return n;
}

static void files(const char *work) {
  printf("[2] a file's length, a place in it, and all of it in memory\n");
  char p[600];
  snprintf(p, sizeof p, "%s/parts.bin", work);
  const int fds = open_files();
  uint64_t n;
  int ends;
  if (make_file(p, 1000)) {
    CHECK(0, "%s: %s", p, strerror(errno));
    return;
  }
  int e = whole(p, 1000, &n, &ends);
  CHECK(!e && n == 1000 && ends == ('a' << 8 | 'z') && t_largest == 1000,
        "1,000 bytes where 1,000 may be read: all of them (%llu)", (unsigned long long)n);
  e = whole(p, 999, &n, &ends);
  CHECK(e == EFBIG && !n && !t_largest, "where 999 may be: refused (%s), nothing allocated (%zu)", strerror(e),
        t_largest);
  t_no_memory = 1;
  e = whole(p, 1000, &n, &ends);
  t_no_memory = 0;
  CHECK(e == ENOMEM && !n, "no memory: refused (%s)", strerror(e));
  make_file(p, 0);
  e = whole(p, 1000, &n, &ends);
  CHECK(!e && !n, "an empty file: a block, 0 bytes");
  remove(p);
  e = whole(p, 1000, &n, &ends);
  CHECK(e == ENOENT, "no file: %s", strerror(e));
  e = whole(work, 1000, &n, &ends);
  CHECK(e && !t_largest, "a folder: refused (%s), nothing allocated", strerror(e));

  /* the lengths a 32-bit long has no room for */
  const uint64_t big[4] = {MDJ_FILE_MAX, (uint64_t)MDJ_FILE_MAX + 1, 0xffffffffull, 0x100000005ull};
  int right = 1;
  uint64_t len[4] = {0};
  for (int i = 0; i < 4; i++) {
    if (make_file(p, big[i])) {
      CHECK(0, "%s, %llu bytes: %s", p, (unsigned long long)big[i], strerror(errno));
      remove(p);
      return;
    }
    FILE *f = fopen(p, "rb");
    errno = 0;
    int told = f && mdj_file_len(f, &len[i]);
    if (i == 0)
      right &= told && len[i] == MDJ_FILE_MAX && mdj_file_at(f, MDJ_FILE_MAX - 1) && fgetc(f) == 'z';
    else
      right &= !told && errno == EFBIG && !len[i];
    if (f)
      fclose(f);
    e = whole(p, 1u << 20, &n, &ends);
    right &= e == EFBIG && !t_largest;
  }
  remove(p);
  CHECK(
      right,
      "a file of 2^31-1 bytes has its length told, and its last byte is reached; of 2^31, 2^32-1 and 2^32+5: refused, too big; in memory none of them, nothing allocated");
  FILE *f = fopen("/dev/null", "rb");
  CHECK(f && !mdj_file_at(f, (uint64_t)MDJ_FILE_MAX + 1) && !mdj_file_at(f, UINT64_MAX) &&
            !mdj_file_at(f, 0x8000000000000000ull),
        "no place past 2^31-1 is sought");
  if (f)
    fclose(f);

  /* a stream over LINK: its length told, then no answer */
  mdj_fopen_hook = odd_open;
  memset(&odd, 0, sizeof odd);
  odd.says = 5000;
  odd.has = 3000;
  odd.fail = ETIMEDOUT;
  e = whole("/@link/x", 8000, &n, &ends);
  int cut = e == ETIMEDOUT && !n && odd.closed == 1;
  odd.fail = 0;
  e = whole("/@link/x", 8000, &n, &ends);
  CHECK(
      cut && e == EIO && !n && odd.closed == 2,
      "a file that says 5,000 bytes and gives 3,000: not a part of it, but the read's reason (%s), or \"%s\" where it gave none",
      strerror(ETIMEDOUT), strerror(e));
  odd.says = 2000000000;
  e = whole("/@link/x", 1u << 20, &n, &ends);
  CHECK(e == EFBIG && !t_largest && odd.closed == 3,
        "one that says 2,000,000,000 bytes where 1 MB may be: refused, nothing allocated");
  mdj_fopen_hook = 0;
  CHECK(!t_blocks && open_files() == fds, "nothing is left of all this: %d blocks, %d files more than at the start",
        t_blocks, open_files() - fds);
}

static void put32(uint8_t *p, uint32_t v, int big) {
  for (int i = 0; i < 4; i++)
    p[i] = (uint8_t)(v >> (big ? 24 - 8 * i : 8 * i));
}

/* a PMAI file in b: its header of `first` bytes says where the tags begin, and then the lengths given, each tag `gap`
 * bytes further on */
static uint64_t tags_of(uint8_t *b, uint32_t first, const uint32_t (*t)[2], int nt, uint32_t gap, uint64_t n) {
  memset(b, 0, (size_t)n);
  memcpy(b, "PMAI", 4);
  put32(b + 4, first, 1);
  put32(b + 8, (uint32_t)n, 1);
  for (int i = 0; i < nt; i++) {
    uint8_t *p = b + 28 + (uint32_t)i * gap;
    memcpy(p, "PXXX", 4);
    put32(p + 4, t[i][0], 1);
    put32(p + 8, t[i][1], 1);
  }
  return n;
}

/* how many tags the walk gives, and whether they fill the file */
static int count_tags(const uint8_t *b, uint64_t n, int *whole_file) {
  mdj_walk_t w;
  mdj_part_t t;
  int k = 0;
  *whole_file = 0;
  if (!mdj_walk_tags(&w, b, n))
    return -1;
  while (mdj_walk_next(&w, &t)) {
    if (t.at + t.len > n || t.p != b + t.at || t.head > t.len || t.left != n - t.at)
      return -2;
    k++;
  }
  *whole_file = w.at == w.end;
  return k;
}

static void parts(void) {
  printf("[3] the parts of a file, by lengths no file should have\n");
  static uint8_t b[256];
  int full, k;
  const uint32_t good[3][2] = {{12, 40}, {24, 40}, {40, 40}};
  uint64_t n = tags_of(b, 28, good, 3, 40, 28 + 3 * 40);
  k = count_tags(b, n, &full);
  int k1 = count_tags(b, n + 1, &full), f1 = full;
  int k2 = count_tags(b, n - 1, &full), f2 = full;
  count_tags(b, n, &full);
  CHECK(k == 3 && full && k1 == 3 && !f1 && k2 == 2 && !f2,
        "three tags that fill their file: %d, and it is full; with a byte more: %d, not full; with one less: %d", k, k1,
        k2);
  /* the second tag's length damaged: only the first is given */
  const uint32_t bad[] = {0,           1,           11,          81,          0x7ffffff0u, 0x7fffffffu,
                          0x80000000u, 0x80000001u, 0xffffffbcu, 0xfffffff4u, 0xffffffffu};
  int right = 0;
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    const uint32_t t[3][2] = {{12, 40}, {12, bad[i]}, {12, 40}};
    tags_of(b, 28, t, 3, 40, n);
    k = count_tags(b, n, &full);
    right += k == 1 && !full;
  }
  CHECK(
      right == (int)(sizeof bad / sizeof *bad),
      "the second one's length 0, 1, 11, one past the end, near 2^31 or near 2^32: the walk ends there, after the first (%d of %zu)",
      right, sizeof bad / sizeof *bad);
  const uint32_t heads[3][2] = {{12, 40}, {41, 40}, {12, 40}};
  tags_of(b, 28, heads, 3, 40, n);
  k = count_tags(b, n, &full);
  CHECK(k == 1 && !full, "a header longer than its tag: it ends there too");
  /* where the first tag begins */
  int nn = 0;
  const uint32_t first[] = {0, 4, 11, 0x80000000u, 0xfffffffcu, 0xffffffffu, 149};
  for (size_t i = 0; i < sizeof first / sizeof *first; i++) {
    tags_of(b, first[i], good, 3, 40, n);
    nn += count_tags(b, n, &full) == 0 && !full;
  }
  CHECK(nn == 7, "tags that begin inside the file's own fields, or past its end: none is looked at (%d of 7)", nn);
  CHECK(!mdj_walk_tags(&(mdj_walk_t){0}, b, 15) && !mdj_walk_tags(&(mdj_walk_t){0}, 0, 100) &&
            (b[0] = 'X', !mdj_walk_tags(&(mdj_walk_t){0}, b, n)),
        "15 bytes, no bytes, and another file's: no analysis file");
  /* entries in a tag */
  mdj_part_t tag = {b, 0, 100, 100, 20}, e;
  mdj_walk_t w;
  memset(b, 0, sizeof b);
  for (int i = 0; i < 2; i++)
    put32(b + 20 + 40 * i + 8, 40, 1);
  mdj_walk_entries(&w, &tag, 20, 40);
  k = 0;
  while (mdj_walk_next(&w, &e))
    k += e.len == 40 && e.at == 20u + 40u * (unsigned)k;
  int filled = w.at == w.end;
  put32(b + 20 + 40 + 8, 39, 1);
  mdj_walk_entries(&w, &tag, 20, 40);
  int k3 = 0;
  while (mdj_walk_next(&w, &e))
    k3++;
  put32(b + 20 + 40 + 8, 41, 1);
  mdj_walk_entries(&w, &tag, 20, 40);
  int k4 = 0;
  while (mdj_walk_next(&w, &e))
    k4++;
  CHECK(
      k == 2 && filled && k3 == 1 && k4 == 1,
      "two entries of 40 bytes that fill their tag: %d; the second a byte shorter than its fields, or a byte longer than the tag: %d and %d",
      k, k3, k4);
}

/* ---- a WAV or AIFF, as a stream of this test's ---- */
static void put_chunk(uint8_t *p, uint32_t len, int big) {
  memcpy(p, "LIST", 4);
  put32(p + 4, len, big);
}

static void chunks(void) {
  printf("[4] the chunks of a file\n");
  static uint8_t b[4096];
  mdj_walk_t w;
  mdj_part_t c;
  int right = 1, last_right = 1;
  mdj_fopen_hook = odd_open;
  for (int big = 0; big < 2; big++) {
    memset(b, 0, sizeof b);
    put_chunk(b + 12, 5, big); /* an odd length: one byte follows it */
    put_chunk(b + 12 + 14, 100, big);
    put_chunk(b + 12 + 14 + 108, 0xfffffff8u, big);
    memset(&odd, 0, sizeof odd);
    odd.d = b;
    odd.says = odd.has = 1000;
    FILE *f = odd_open("", "");
    mdj_walk_chunks(&w, f, 12, 1000, big ? MDJ_CHUNKS_BE : MDJ_CHUNKS_LE);
    uint64_t at[4], len[4], left[4];
    int k = 0;
    while (k < 4 && mdj_walk_next(&w, &c)) {
      at[k] = c.at;
      len[k] = c.len;
      left[k] = c.left;
      k++;
    }
    right &= k == 3 && at[0] == 12 && len[0] == 13 && at[1] == 26 && len[1] == 108 && at[2] == 134;
    last_right &= k == 3 && len[2] == 0x100000000ull && left[2] == 866 && w.at == w.end;
    fclose(f);
  }
  CHECK(right, "in both byte orders: one after the other, a byte after one of an odd length");
  CHECK(
      last_right,
      "one that says 4,294,967,288 bytes, in a file of 1,000: given, as the last one, with what is left of the file: a file cut short has its sound there");
  /* zeros: empty chunks */
  memset(&odd, 0, sizeof odd);
  odd.says = odd.has = 60000000;
  FILE *f = odd_open("", "");
  t_looked = 0;
  mdj_walk_chunks(&w, f, 12, 60000000, MDJ_CHUNKS_LE);
  while (mdj_walk_next(&w, &c)) {
  }
  CHECK(t_looked == MDJ_CHUNKS_MAX && w.at < w.end && odd.at < 700000,
        "60 MB of zeros, which read as empty chunks: %ld are looked at, then it is given up, %llu bytes in", t_looked,
        (unsigned long long)odd.at);
  CHECK(odd.seeks <= 2, "chunks that follow each other are read on, without a seek for each (%ld)", odd.seeks);
  /* chunks of 256 bytes without end: each a seek */
  fclose(f);
  static uint8_t pattern[60000];
  for (size_t i = 0; i < sizeof pattern; i++)
    pattern[i] = i % 4 == 1;
  memset(&odd, 0, sizeof odd);
  odd.d = pattern;
  odd.says = odd.has = sizeof pattern;
  f = odd_open("", "");
  int k = 0;
  mdj_walk_chunks(&w, f, 0, sizeof pattern, MDJ_CHUNKS_LE);
  while (k < 1000 && mdj_walk_next(&w, &c))
    k++;
  int all = w.at == w.end || w.end - w.at < 264;
  mdj_walk_chunks(&w, f, 0, sizeof pattern, MDJ_CHUNKS_LE);
  w.parts = 100 * (MDJ_CHUNKS_MAX / MDJ_CHUNKS_FULL);
  int few = 0;
  while (few < 1000 && mdj_walk_next(&w, &c))
    few++;
  CHECK(k == (int)(sizeof pattern / 264) + 1 && all && few == 100 && MDJ_CHUNKS_FULL == 1024,
        "chunks that are not empty count 64 times: with room for 100 of them, 100 are looked at (1,024 of a file's)");
  /* a read across the end, and one that fails */
  uint8_t x[16];
  fclose(f);
  memset(&odd, 0, sizeof odd);
  odd.says = odd.has = 60000000;
  f = odd_open("", "");
  mdj_walk_chunks(&w, f, 0, 100, MDJ_CHUNKS_LE);
  int in = mdj_walk_read(&w, 90, x, 10), past = mdj_walk_read(&w, 91, x, 10),
      far = mdj_walk_read(&w, UINT64_MAX - 3, x, 8);
  odd.has = 95;
  int broken = mdj_walk_read(&w, 80, x, 16);
  fclose(f);
  CHECK(in && !past && !far && !broken,
        "a chunk's bytes: the last ten of 100 are read; past the end, or where the read breaks off: not");
  mdj_fopen_hook = 0;
}

/* ---- [5]: a second walk, as plain as can be: every sum in 64 bits, one step after the other ---- */
typedef struct {
  uint64_t at, len;
} step_t;

static int plain_walk(const uint8_t *d, uint64_t n, uint64_t at, int kind, uint32_t least, step_t *s, int max) {
  int k = 0;
  const int chunk = kind == MDJ_CHUNKS_LE || kind == MDJ_CHUNKS_BE;
  while (k < max) {
    if (at + (chunk ? 8u : 12u) > n)
      break;
    uint64_t len;
    if (kind == MDJ_CHUNKS_LE)
      len = 8 + (d[at + 4] + 256ull * d[at + 5] + 65536ull * d[at + 6] + 16777216ull * d[at + 7]);
    else if (kind == MDJ_CHUNKS_BE)
      len = 8 + (d[at + 7] + 256ull * d[at + 6] + 65536ull * d[at + 5] + 16777216ull * d[at + 4]);
    else {
      uint64_t head = d[at + 7] + 256ull * d[at + 6] + 65536ull * d[at + 5] + 16777216ull * d[at + 4];
      len = d[at + 11] + 256ull * d[at + 10] + 65536ull * d[at + 9] + 16777216ull * d[at + 8];
      if (len < least || at + len > n || (kind == MDJ_TAGS && head > len))
        break;
    }
    s[k].at = at;
    s[k++].len = len;
    at += len;
    if (chunk && len % 2)
      at++;
    if (at >= n)
      break;
  }
  return k;
}

static uint32_t rs = 1;

static uint32_t rnd(void) {
  rs = rs * 1103515245u + 12345u;
  return rs >> 8;
}

/* a random file of that kind in b, its parts from `first` on, none shorter than `least`: a good one, then up to three
 * of its lengths damaged */
static uint64_t random_file(uint8_t *b, int kind, uint32_t first, uint32_t least) {
  const int chunk = kind == MDJ_CHUNKS_LE || kind == MDJ_CHUNKS_BE, big = kind != MDJ_CHUNKS_LE;
  uint64_t n = 20 + rnd() % 560, at[40];
  int k = 0;
  for (uint64_t i = 0; i < n; i++)
    b[i] = (uint8_t)rnd();
  memcpy(b, "PMAI", 4);
  if (kind == MDJ_TAGS)
    put32(b + 4, first, 1);
  for (uint64_t o = first; o + 12 <= n && k < 40; k++) {
    uint32_t len = (chunk ? 8 : least) + rnd() % 50;
    /* (the last one: it ends with the file) */
    if (rnd() % 8 == 0 && n - o >= least)
      len = (uint32_t)(n - o);
    if (!chunk)
      put32(b + o + 4, 12 + rnd() % (len - 11), 1);
    put32(b + o + (chunk ? 4 : 8), chunk ? len - 8 : len, big);
    at[k] = o;
    o += len + (chunk ? len & 1 : 0);
  }
  for (int i = rnd() % 4; i > 0 && k; i--) {
    static const uint32_t odd_ones[4] = {0, 0x80000000u, 0xffffffffu, 60};
    uint64_t o = at[rnd() % (uint32_t)k]; /* (one call a line: the same files from every compiler) */
    uint32_t v = odd_ones[rnd() % 4];
    v += rnd() % 60;
    put32(b + o + (chunk ? 4 : 8), v - 30, big);
  }
  return n;
}

/* the same walk over an open file: 1 when it gives the parts a[0..want), and mdj_walk_read the bytes that are there */
static int same_in_file(const uint8_t *b, uint64_t n, int kind, uint32_t first, uint32_t least, const step_t *a,
                        int want) {
  memset(&odd, 0, sizeof odd);
  odd.d = b;
  odd.says = odd.has = n;
  FILE *f = odd_open("", "");
  mdj_walk_t tags, w;
  mdj_part_t t;
  int k = 0, same = 1;
  uint8_t x[24];
  const int inside = kind == MDJ_ENTRIES && n >= 24;
  memset(&tags, 0, sizeof tags);
  tags.f = f;
  tags.end = n;
  if (inside)
    same = mdj_walk_read(&tags, 0, x, 12);
  if (kind == MDJ_TAGS)
    same = mdj_walk_file_tags(&w, f, n) || !want;
  else
    mdj_walk_file_entries(&w, &tags, &(mdj_part_t){b, 0, n, n, 0}, first, least);
  for (; same && k < 80 && mdj_walk_next(&w, &t); k++) {
    const size_t m = t.len < sizeof x ? (size_t)t.len : sizeof x;
    same = k < want && t.at == a[k].at && t.len == a[k].len && !memcmp(t.p, b + t.at, 12) &&
           mdj_walk_read(&w, t.at, x, m) && !memcmp(x, b + t.at, m);
  }
  /* (the walk over the tags reads on where it stood, whatever this one read) */
  if (same && inside)
    same = mdj_walk_read(&tags, 12, x, 12) && !memcmp(x, b + 12, 12);
  fclose(f);
  return same && k == want;
}

static void random_files(void) {
  printf("[5] random files against a second walk\n");
  static uint8_t b[600];
  static step_t a[80], c[80];
  int differ = 0, in_file = 0;
  long looked = 0;
  mdj_fopen_hook = odd_open;
  for (int k = 0; k < 60000; k++) {
    int kind = k % 4;
    uint32_t first = kind == MDJ_TAGS ? 12 + rnd() % 20 : rnd() % 20;
    uint32_t least = kind == MDJ_ENTRIES ? 12 + rnd() % 40 : 12;
    uint64_t n = random_file(b, kind, first, least);
    int want = plain_walk(b, n, first, kind, least, a, 80), got = 0;
    mdj_walk_t w;
    mdj_part_t t;
    FILE *f = 0;
    if (kind == MDJ_TAGS)
      mdj_walk_tags(&w, b, n);
    else if (kind == MDJ_ENTRIES)
      mdj_walk_entries(&w, &(mdj_part_t){b, 0, n, n, 0}, first, least);
    else {
      memset(&odd, 0, sizeof odd);
      odd.d = b;
      odd.says = odd.has = n;
      f = odd_open("", "");
      mdj_walk_chunks(&w, f, first, n, kind);
    }
    while (got < 80 && mdj_walk_next(&w, &t)) {
      c[got].at = t.at;
      c[got++].len = t.len;
    }
    if (f)
      fclose(f);
    looked += got;
    if (got != want || memcmp(a, c, sizeof *a * (size_t)want))
      differ++;
    if (kind == MDJ_TAGS || kind == MDJ_ENTRIES)
      in_file += same_in_file(b, n, kind, first, least, a, want);
  }
  mdj_fopen_hook = 0;
  CHECK(!differ && looked > 130000,
        "60,000 random files, the four kinds of parts: the same parts from both, %ld of them (%d files differ)", looked,
        differ);
  CHECK(
      in_file == 30000,
      "the tags and the entries of the 30,000 analysis files among them, read from an open file as a save reads them: the same parts, and the same bytes in them (%d)",
      in_file);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: parts_test WORK_DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  alarm(300); /* (a walk that never ends fails here) */
  numbers();
  files(argv[1]);
  parts();
  chunks();
  random_files();
  if (fails)
    return verdict();
  printf("PASSED: %d checks, 0 failure(s)\n", oks); /* ok64 of verify.sh takes their number, too */
  return 0;
}
