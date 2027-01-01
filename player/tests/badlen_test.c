/* badlen_test — lengths no file should have (release A63's fix round, its review's findings 1 and 7 and what was looked
 * for in the same class; FINDINGS Addendum 99 §5.1). A damaged file on a DJ's stick, or on the other player's, may say
 * any length. On the unit long is 32 bits, so a length near 2^32 cast to it was a small or a negative number: a walk
 * moved on by 0 bytes, or back, and never ended (the loader's thread busy for ever, no pick loading any more, the
 * watchdog seeing a living main loop), or a length passed its bound. The player's own readers on such files, each case
 * in a child with an alarm: it ends, and says what the file holds. The faults were the 32-bit build's: verify.sh runs
 * this as a 32-bit binary and as ARMv5 under qemu-arm too.
 *   [1] a WAV's and an AIFF's chunk with each of the review's lengths (work/rel63/review_a/t/wavhang.c) and more,
 *       through mdj_src_open and through mdj_src_rate_of, which the player asks before a load: no walk without an end;
 *       opened where the walk reaches the sound, else refused
 *   [2] a WAV whose sound says it is 2 GB long or more: as long as the file, and it plays to its end
 *   [3] a file full of empty chunks (zeros): given up after 65,536 of them, one with a gap of 60 KB of them still
 *       opened
 *   [4] an AIFF whose sound begins past the file's end: refused, never a negative length; a WAV's format chunk too
 *       short to hold a format: refused
 *   [5] a FLAC whose header says 2^36 - 1 frames: cut at MDJ_SRC_MAX_FRAMES, plays, seeks, opens again when the stick
 *       is back, and the deck screen with the time scale is drawn (its minute ticks wrapped round 2^32 and were drawn
 *       for ever)
 *   [6] an MP3 of 2 GB less one byte (a made-up stream: no such file on any disk): its frame index complete, its last
 *       frames read inside the buffer
 *   [7] a phrase entry's length that wraps the offset it is multiplied to: that entry and the ones after it not read
 *       (before: 4 bytes in front of the tag)
 *   [8] the analysis files: each length near 2^31 and 2^32 in each field of each tag's header, through every reader the
 *       loader hands them to
 *   [9] a library: the same, and links to the page itself and back to the first, in each page's header and its row
 *       index, through the player's parser (nothing to fix in either: both compare unsigned and by subtraction, and a
 *       table's walk takes at most as many pages as the file has)
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1.
 * usage: badlen_test TMPDIR TESTDATA_DIR EXPORT.pdb   (tests/bigpdb.py's: written to a copy) */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
/* the parts the walks look at, counted (until release A64 their seeks: a walk made one a chunk) */
static long bl_seeks;
#define MDJ_WALK_HOOK() (bl_seeks++)
#include "dj/mdj_src.h"
#include "dj/mdj_ui.h"
#include "dj/mdj_anlz_write.h"
#include "dj/mdj_library.h"
#include "only_tests.h"
#include "check.h"

static char tp[700];
static const char *td;

static void le(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}

static void be(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++)
    p[i] = (uint8_t)(v >> (24 - 8 * i));
}

static void put(const uint8_t *b, size_t n, off_t size) {
  FILE *f = fopen(tp, "wb");
  if (!f || fwrite(b, 1, n, f) != n) {
    perror(tp);
    exit(2);
  }
  fflush(f);
  if (size && ftruncate(fileno(f), size)) {
    perror(tp);
    exit(2);
  }
  fclose(f);
}

/* a case run in a child: 0 and *r what it said, or 1: killed by the alarm (it did not end), 2: it crashed,
 * 3: it ended with an error code (a sanitizer's report) */
typedef struct {
  int open;
  int64_t total, got;
  int io;
  uint32_t rate;
  int e;
  int64_t v[4];
  long seeks;
} res_t;

static res_t *R;

static int run(void (*fn)(void), int secs) {
  fflush(stdout);
  memset(R, 0, sizeof *R);
  R->open = -99;
  pid_t c = fork();
  if (!c) {
    alarm((unsigned)secs);
    bl_seeks = 0;
    fn();
    R->seeks = bl_seeks;
    _exit(0);
  }
  int st = 0;
  waitpid(c, &st, 0);
  return !WIFSIGNALED(st) ? (WEXITSTATUS(st) ? 3 : 0) : WTERMSIG(st) == SIGALRM ? 1 : 2;
}

static const char *how(int h) {
  return h == 1 ? "DOES NOT END (killed by the alarm)" : h ? "CRASHED" : "ended";
}

static void c_open(void) {
  mdj_src_t s;
  R->open = mdj_src_open(&s, tp, 0);
  if (R->open)
    return;
  R->total = s.total;
  static int16_t b[4096 * 2];
  for (;;) {
    uint32_t g = mdj_src_decode(&s, b, 4096);
    if (!g)
      break;
    R->got += g;
    if (R->got > 4000000)
      break;
  }
  R->io = s.io_error;
  mdj_src_close(&s);
}

static void c_rate(void) {
  R->rate = mdj_src_rate_of(tp);
  R->e = errno;
  R->open = R->rate ? 0 : -1;
}

/* a WAV or an AIFF, stereo, 16 bits, 44.1 kHz: its format, then a chunk that says cl, then at `at` the sound, 1,000
 * frames; the rest zeros (empty chunks) */
static uint8_t F[65536];

static void walk_file(int aiff, uint32_t cl, int at) {
  memset(F, 0, sizeof F);
  if (!aiff) {
    memcpy(F, "RIFF", 4);
    le(F + 4, sizeof F - 8);
    memcpy(F + 8, "WAVEfmt ", 8);
    le(F + 16, 16);
    F[20] = 1;
    F[22] = 2;
    le(F + 24, 44100);
    le(F + 28, 176400);
    F[32] = 4;
    F[34] = 16;
    memcpy(F + 36, "LIST", 4);
    le(F + 40, cl);
    memcpy(F + at, "data", 4);
    le(F + at + 4, 4000);
  } else {
    memcpy(F, "FORM", 4);
    be(F + 4, sizeof F - 8);
    memcpy(F + 8, "AIFFCOMM", 8);
    be(F + 16, 18);
    F[21] = 2;
    be(F + 22, 1000);
    F[27] = 16;
    memcpy(F + 28, "\x40\x0e\xac\x44", 4);
    memcpy(F + 38, "NAME", 4);
    be(F + 42, cl);
    memcpy(F + at, "SSND", 4);
    be(F + at + 4, 4008);
  }
  put(F, sizeof F, 0);
}

/* [6] the made-up MP3: a valid 320 kbit/s frame header every 1,440 bytes from 0, zeros between, 2^31 - 1 bytes in
 * all */
#define VLEN 0x7fffffffL
#define VFR  1440
/* MPEG-1 layer III, no CRC, 320 kbit/s, 32 kHz, no padding, mono: 144 * 320000 / 32000 */
static const uint8_t VH[4] = {0xff, 0xfb, 0xe8, 0xc4};

typedef struct {
  int64_t pos;
} vf_t;

static ssize_t vf_read(void *c, char *b, size_t n) {
  vf_t *v = c;
  if (v->pos >= VLEN)
    return 0;
  if ((int64_t)n > VLEN - v->pos)
    n = (size_t)(VLEN - v->pos);
  memset(b, 0, n);
  int64_t o = v->pos, k = (o + VFR - 1) / VFR * VFR;
  if (k - VFR + 4 > o)
    k -= VFR;
  for (; k < o + (int64_t)n; k += VFR)
    for (int i = 0; i < 4; i++)
      if (k + i >= o && k + i < o + (int64_t)n)
        b[k + i - o] = (char)VH[i];
  v->pos += (int64_t)n;
  return (ssize_t)n;
}
#ifdef __GLIBC__
typedef off64_t vf_off_t;
#else
typedef off_t vf_off_t;
#endif
static int vf_seek(void *c, vf_off_t *o, int w) {
  vf_t *v = c;
  int64_t t = w == SEEK_SET ? *o : w == SEEK_CUR ? v->pos + *o : VLEN + *o;
  if (t < 0)
    return -1;
  v->pos = t;
  *o = (vf_off_t)t;
  return 0;
}

static FILE *vf_open(const char *p, const char *m) {
  (void)p;
  (void)m;
  static vf_t v;
  v.pos = 0;
  cookie_io_functions_t io = {vf_read, 0, vf_seek, 0};
  FILE *f = fopencookie(&v, "rb", io);
  if (f)
    setvbuf(f, 0, _IOFBF, 16384);
  return f;
}

static void c_big_mp3(void) {
  mdj_fopen_hook = vf_open;
  mdj_mp3_t m;
  R->open = mdj_mp3_open(&m, "/@link/big.mp3", 0);
  if (R->open)
    return;
  R->total = m.nframes;
  R->v[0] = m.index[m.nframes - 1];
  int16_t b[1152 * 2];
  mdj_mp3_seek(&m, m.total - 3 * 1152);
  for (int i = 0; i < 3; i++)
    R->got += mdj_mp3_decode(&m, b, 1152);
  R->io = m.io_error;
  R->v[1] = m.buf_file_pos;
  R->v[2] = (int64_t)m.buf_len;
  mdj_mp3_close(&m);
}

static void c_flac(void) {
  mdj_src_t s;
  R->open = mdj_src_open(&s, tp, 0);
  if (R->open)
    return;
  R->total = s.total;
  static int16_t b[4096 * 2];
  R->got = mdj_src_decode(&s, b, 4096);
  R->v[0] = mdj_src_seek(&s, 44100);
  R->v[1] = mdj_src_decode(&s, b, 4096);
  R->io = s.io_error;
  mdj_src_offline(&s, 1);
  R->v[2] = mdj_src_reopen(&s, tp);
  uint32_t total = (uint32_t)s.total;
  mdj_src_close(&s);
  /* the deck screen as the player draws it for this track (app_draw: the total in 32 bits), with the time scale
   * (WAVEFORM DIVISIONS) */
  mdj_fb_t f;
  memset(&f, 0, sizeof f);
  f.w = 480;
  f.h = 272;
  f.bpp = 16;
  f.stride = 960;
  f.pages = 1;
  f.len = 480 * 272 * 2;
  f.mem = calloc(f.len, 1);
  f.fd = -1;
  static mdj_deck_t d;
  mdj_grid_t g = {0, 0};
  mdj_deck_init(&d, 0, total, 44100, g);
  static mdj_wave_t w;
  static mdj_ui_meta_t me;
  me.time_scale = 1;
  mdj_ui_deck_pads(&f, &d, &w, &me, 6000, 0, total, 0, 4, -1);
  int n = 0;
  const uint16_t *px = (const uint16_t *)(f.mem + 154 * 960);
  for (int x = 0; x < 480; x++)
    n += px[x] != px[1];
  R->v[3] = 1 + n;
}

static uint8_t A[256];

static void c_phr(void) {
  mdj_phrase_t ph[64];
  memset(ph, 0, sizeof ph);
  int mood = 0;
  R->open = mdj_anlz_phrases(A, sizeof A, ph, 64, &mood);
  R->v[0] = mood;
  R->v[1] = ph[0].beat;
  R->v[2] = ph[1].beat;
}

/* [8] one analysis file through the loader's readers (app_ld_job's order), on a copy of exactly its bytes, so that the
 * sanitizers see a read past either end */
static const uint32_t BL[] = {0xffffffffu, 0xfffffff8u, 0xfffffff4u, 0x80000000u, 0x7ffffff8u, 0u};

static uint8_t *rd(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f) {
    perror(p);
    exit(2);
  }
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc((size_t)*n);
  if (fread(d, 1, (size_t)*n, f) != (size_t)*n)
    exit(2);
  fclose(f);
  return d;
}

static void anlz_one(const uint8_t *d, long n) {
  mdj_grid_t g;
  mdj_grid_load(&g, d, n, 44100);
  free(g.b);
  static mdj_cues_t C;
  memset(&C, 0, sizeof C);
  mdj_cues_load(&C, d, n);
  mdj_anlz_whole(d, n);
  static mdj_wave_t w;
  memset(&w, 0, sizeof w);
  mdj_wave_load(&w, d, n);
  mdj_wave_load_mono(&w, d, n);
  mdj_wave_load3(&w, d, n);
  free(w.det);
  free(w.mono);
  free(w.b3);
  uint64_t on = 0;
  for (int k = 0; k < 2; k++)
    free(mdj_anlz_rewrite_cues(d, n, &C, k, &on));
  mdj_phrase_t ph[64];
  int m;
  mdj_anlz_phrases(d, n, ph, 64, &m);
}

/* a made-up one with every tag the player reads: a grid, the waveforms, a phrase list, and the player's own writer's
 * cue lists (k 0: a DAT's, 1: an EXT's) */
static void tag(uint8_t *b, long *n, const char *cc, uint32_t h, uint32_t cnt, const uint8_t *body, uint32_t bl) {
  uint8_t *t = b + *n;
  memset(t, 0, h);
  memcpy(t, cc, 4);
  be(t + 4, h);
  be(t + 8, h + bl);
  be(t + 0x0c, cc[3] == '7' || cc[3] == '6' ? 3 : 1);
  if (h >= 0x14)
    be(t + 0x10, cnt);
  if (h >= 0x18)
    be(t + 0x14, cnt);
  memcpy(t + h, body, bl);
  *n += h + bl;
}

static uint8_t *made(int k, uint64_t *out) {
  static uint8_t b[4096];
  memset(b, 0, sizeof b);
  long n = 28;
  memcpy(b, "PMAI", 4);
  be(b + 4, 28);
  uint8_t body[256];
  for (int i = 0; i < 256; i++)
    body[i] = (uint8_t)(i * 7);
  tag(b, &n, "PQTZ", 24, 16, body, 128);
  tag(b, &n, "PWV3", 24, 100, body, 100);
  tag(b, &n, "PWV5", 24, 60, body, 120);
  tag(b, &n, "PWV7", 24, 40, body, 120);
  tag(b, &n, "PWV6", 20, 40, body, 120);
  tag(b, &n, "PWVC", 14, 0, body, 6);
  {
    uint8_t *t = b + n;
    memset(t, 0, 0x20 + 4 * 24);
    memcpy(t, "PSSI", 4);
    be(t + 4, 0x20);
    be(t + 8, 0x20 + 4 * 24);
    be(t + 0x0c, 24);
    t[0x11] = 4;
    t[0x13] = 2;
    for (int i = 0; i < 4; i++) {
      t[0x20 + i * 24 + 3] = (uint8_t)(1 + i * 32);
      t[0x20 + i * 24 + 5] = 2;
    }
    n += 0x20 + 4 * 24;
  }
  be(b + 8, (uint32_t)n);
  static mdj_cues_t C;
  memset(&C, 0, sizeof C);
  C.n = 3;
  C.c[0].hot = 1;
  C.c[0].type = 1;
  C.c[0].time_ms = 1000;
  C.c[1].hot = 2;
  C.c[1].type = 2;
  C.c[1].time_ms = 2000;
  C.c[1].loop_ms = 3000;
  C.c[2].type = 1;
  C.c[2].time_ms = 500;
  snprintf(C.c[2].comment, sizeof C.c[2].comment, "a comment");
  return mdj_anlz_rewrite_cues(b, n, &C, k, out);
}

static void c_anlz(void) {
  for (int k = 0; k < 2; k++) {
    uint64_t made_n = 0;
    uint8_t *d = made(k, &made_n);
    long n = (long)made_n;
    if (!d)
      _exit(9);
    anlz_one(d, n);
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cues_load(&C, d, n);
    R->v[2] += C.n;
    for (long t = 0; t + 12 <= n;) {
      /* (the header, then each tag of the file as it is) */
      long l = t ? (long)mdj_be32(d + t + 8) : (long)mdj_be32(d + 4);
      for (long o = t; o < t + 0x2c && o + 4 <= n; o += 2)
        for (unsigned i = 0; i < sizeof BL / sizeof *BL; i++) {
          uint8_t sv[4];
          memcpy(sv, d + o, 4);
          be(d + o, BL[i]);
          R->v[0] = o;
          R->v[1] = BL[i];
          anlz_one(d, n);
          memcpy(d + o, sv, 4);
          R->got++;
        }
      R->total++;
      if (l < 12)
        break;
      t += l;
    }
    free(d);
  }
}

/* [9] a library: a copy of the export, its fields written and put back in place */
static const char *pdb;

static void c_lib(void) {
  long n;
  uint8_t *d = rd(pdb, &n);
  put(d, (size_t)n, 0);
  int fd = open(tp, O_RDWR);
  mdj_lib_t L;
  R->open = mdj_lib_load(&L, tp);
  if (R->open > 0)
    mdj_lib_free(&L);
  for (long pg = 0; pg * 4096 < n; pg++)
    for (int k = 0; k < 19; k++) {
      long o = pg * 4096 + (k < 10 ? k * 4 : 4096 - 0x24 + (k - 10) * 4);
      uint32_t v[8] = {BL[0], BL[1], BL[2], BL[3], BL[4], BL[5], (uint32_t)pg, 1};
      for (int i = 0; i < 8; i++) {
        uint8_t q[4];
        le(q, v[i]);
        if (pwrite(fd, q, 4, o) != 4)
          _exit(9);
        R->v[0] = o;
        R->v[1] = v[i];
        int r = mdj_lib_load(&L, tp);
        if (r > 0)
          mdj_lib_free(&L);
        R->got++;
      }
      if (pwrite(fd, d + o, 4, o) != 4)
        _exit(9);
    }
  close(fd);
  free(d);
}

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr, "usage: badlen_test TMPDIR TESTDATA_DIR EXPORT.pdb\n");
    return 2;
  }
  pdb = argv[3];
  setvbuf(stdout, 0, _IOLBF, 0);
  td = argv[2];
  snprintf(tp, sizeof tp, "%s/badlen_%d", argv[1], (int)getpid());
  R = mmap(0, sizeof *R, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (R == MAP_FAILED)
    return 2;
  printf("badlen_test: lengths no file should have (release A63's fix round); long is %d bits\n",
         (int)sizeof(long) * 8);

  static const uint32_t CL[] = {0xfffffff8u, 0xfffffff7u, 0xffffffe8u, 0xfffffff0u, 0x80000000u, 0x7ffffff8u,
                                0xffffffffu, 0xffffffd4u, 0xffffff9cu, 0x7fffffffu, 0x80000008u};
  for (int a = 0; a < 2; a++)
    for (int way = 0; way < 2; way++) {
      int bad = 0, opened = 0, n = (int)(sizeof CL / sizeof *CL);
      long most = 0;
      for (int i = 0; i < n; i++) {
        walk_file(a, CL[i], 60000 + (a ? 2 : 0));
        int h = run(way ? c_rate : c_open, 5);
        if (h) {
          if (!bad++)
            printf("       a chunk that says 0x%08x: %s\n", CL[i], how(h));
        } else {
          opened += R->open == 0;
          if (R->seeks > most)
            most = R->seeks;
        }
      }
      CHECK(
          !bad && !opened && most <= 16,
          "[1] %s with a chunk that says each of %d lengths near 2^31 and 2^32, through %s: every walk ends (%d did not), at that chunk (%ld seeks a file at most, 16 allowed; 65,536 where [3]'s limit alone ends it), each file refused (%d were not)",
          a ? "an AIFF" : "a WAV", n, way ? "mdj_src_rate_of" : "mdj_src_open", bad, most, opened);
    }
  {
    int ok = 1;
    for (int a = 0; a < 2; a++) {
      walk_file(a, 100, a ? 60002 : 60000);
      int h = run(c_open, 5);
      ok &= !h && R->open == 0 && R->total == 1000 && R->got == 1000;
      h = run(c_rate, 5);
      ok &= !h && R->rate == 44100 && R->e == 0;
    }
    CHECK(
        ok,
        "[1] the same files with a chunk of 100 bytes, some 7,480 empty ones after it: opened, 1,000 frames, 44.1 kHz, both kinds");
  }

  {
    static const uint32_t DL[] = {0xffffffdbu, 0x80000000u, 0xfffffffeu, 0xffffffffu, 0x80000004u};
    int ok = 1;
    int64_t worst = 0;
    static uint8_t w[44 + 44100 * 3 * 4];
    memset(w + 44, 1, sizeof w - 44);
    memcpy(w, "RIFF", 4);
    le(w + 4, sizeof w - 8);
    memcpy(w + 8, "WAVEfmt ", 8);
    le(w + 16, 16);
    w[20] = 1;
    w[22] = 2;
    le(w + 24, 44100);
    le(w + 28, 176400);
    w[32] = 4;
    w[34] = 16;
    memcpy(w + 36, "data", 4);
    for (unsigned i = 0; i < sizeof DL / sizeof *DL; i++) {
      le(w + 40, DL[i]);
      put(w, sizeof w, 0);
      int h = run(c_open, 10);
      ok &= !h && R->open == 0 && R->total == 44100 * 3 && R->got == 44100 * 3 && R->io == 0;
      if (R->total > worst)
        worst = R->total;
    }
    CHECK(
        ok,
        "[2] a 3 s WAV whose sound says 2 GB or more, five lengths: %.1f s long at most, played to its end without an error",
        worst / 44100.0);
  }

  {
    memset(F, 0, sizeof F);
    memcpy(F, "RIFF", 4);
    le(F + 4, 60u << 20);
    memcpy(F + 8, "WAVEfmt ", 8);
    le(F + 16, 16);
    F[20] = 1;
    F[22] = 2;
    le(F + 24, 44100);
    le(F + 28, 176400);
    F[32] = 4;
    F[34] = 16;
    put(F, 44, 60 << 20);
    int h = run(c_rate, 60);
    long sk = R->seeks;
    int ro = R->open;
    CHECK(
        !h && ro && sk <= 65536 + 16,
        "[3] a WAV of 60 MB, zeros after its format: refused after %ld chunks (at most 65,536; one every 8 bytes of the file without the limit; a gap of 60 KB of them is walked over, [1]'s last)",
        sk);
  }

  {
    static const uint32_t OF[] = {0x10000000u, 0x7fffffffu, 0x80000000u, 0xfffffff0u, 0xfffffff8u, 0xffffffffu, 5000u};
    int ok = 1, neg = 0, i;
    for (i = 0; i < (int)(sizeof OF / sizeof *OF); i++) {
      walk_file(1, 100, 60002);
      be(F + 60010, OF[i]);
      put(F, 64000, 0);
      int h = run(c_open, 5);
      ok &= !h && R->open != 0;
      neg += R->open == 0 && R->total < 0;
    }
    CHECK(ok,
          "[4] an AIFF whose sound begins past the file's end, %d offsets: refused (%d opened with a negative length)",
          i, neg);
    walk_file(1, 100, 60002);
    be(F + 60010, 400);
    put(F, sizeof F, 0);
    int h = run(c_open, 5);
    CHECK(!h && R->open == 0 && R->total == 900 && R->got == 900,
          "[4] one whose sound begins 400 bytes in: opened, 900 frames");
    memset(F, 0, sizeof F);
    memcpy(F, "RIFF", 4);
    le(F + 4, 4060);
    memcpy(F + 8, "WAVEfmt ", 8);
    le(F + 16, 16);
    F[20] = 1;
    F[22] = 2;
    le(F + 24, 44100);
    le(F + 28, 176400);
    F[32] = 4;
    F[34] = 16;
    memcpy(F + 36, "fmt ", 4);
    le(F + 40, 0);
    memcpy(F + 44, "data", 4);
    le(F + 48, 4000);
    put(F, 4052, 0);
    h = run(c_open, 5);
    CHECK(!h && R->open != 0,
          "[4] a WAV with a format chunk of 0 bytes: refused (before: a format read from what the stack held)");
  }

  {
    char p[700];
    snprintf(p, sizeof p, "%s/synth_src.flac", td);
    FILE *f = fopen(p, "rb");
    static uint8_t b[400000];
    size_t n = f ? fread(b, 1, sizeof b, f) : 0;
    if (f)
      fclose(f);
    /* (an ID3 tag in front) */
    uint8_t *q = b + (n > 100 ? mdj_src_id3_len(b) : 0);
    int fl = q + 42 < b + n && !memcmp(q, "fLaC", 4) && (q[4] & 0x7f) == 0;
    if (fl) {
      q[21] |= 0x0f;
      memset(q + 22, 0xff, 4);
      put(b, n, 0);
    }
    int h = fl ? run(c_flac, 20) : 3;
    CHECK(
        fl && !h && R->open == 0 && R->total == MDJ_SRC_MAX_FRAMES && R->got == 4096 && R->v[0] == 0 &&
            R->v[1] == 4096 && !R->io && R->v[2] == 0 && R->v[3] > 0,
        "[5] a FLAC whose header says 68,719,476,735 frames: %s; %lld frames claimed, it plays, seeks (%lld frames there), opens again (%lld), and the deck screen with the time scale is drawn",
        how(h), (long long)R->total, (long long)R->v[1], (long long)R->v[2]);
  }

  {
    int64_t want = (VLEN - 4) / VFR + 1;
    int h = run(c_big_mp3, 120);
    CHECK(
        !h && R->open == 0 && R->total == want && R->v[0] == (want - 1) * VFR && R->got == 2 * 1152,
        "[6] an MP3 of 2,147,483,647 bytes: %s, the open's answer %d; %lld frames in its index (%lld in the file), the last two whole ones decoded (%lld samples; the file ends inside the one after them)",
        how(h), R->open, (long long)R->total, (long long)want, (long long)R->got);
  }

  {
    /* (nine entries, mood mid, not masked: rekordbox 5's) */
    memset(A, 0, sizeof A);
    memcpy(A, "PMAI", 4);
    be(A + 4, 28);
    be(A + 8, sizeof A);
    memcpy(A + 28, "PSSI", 4);
    be(A + 32, 0x20);
    be(A + 36, sizeof A - 28);
    be(A + 40, 0xffffffdcu);
    A[45] = 9;
    A[47] = 2;
    A[28 + 0x20 + 3] = 77;
    int h = run(c_phr, 5);
    CHECK(
        !h && R->open == 1 && R->v[0] == 2 && R->v[1] == 77,
        "[7] phrases whose entries say 4,294,967,260 bytes each: %s, %d of the nine read, at beat %lld (the ones after it lie past the tag)",
        how(h), R->open, (long long)R->v[1]);
  }

  {
    int h = run(c_anlz, 60);
    CHECK(
        !h && R->total == 1 + 7 + 2 + 1 + 7 + 4 && R->v[2] == 6 && R->got > 2500,
        "[8] analysis files with every tag the player reads, %lld damaged lengths in the headers of their %lld tags, through every reader of the loader: %s%s",
        (long long)R->got, (long long)R->total, how(h), h ? "" : ", inside the file");
    if (h)
      printf("       at offset %lld, 0x%08llx\n", (long long)R->v[0], (long long)R->v[1]);
  }
  {
    int h = run(c_lib, 120);
    CHECK(!h && R->open > 0 && R->got > 1000,
          "[9] a library, %lld damaged fields and page links, through the player's parser: %s", (long long)R->got,
          how(h));
    if (h)
      printf("       at offset %lld, 0x%08llx\n", (long long)R->v[0], (long long)R->v[1]);
  }

  remove(tp);
  return verdict();
}
