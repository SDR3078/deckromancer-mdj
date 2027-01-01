/* limits_test — nothing in a file, nor what the other player says of one, uses up the memory (release A64; FINDINGS
 * Addendum 102 §1).
 *
 * On the unit every page the player allocates is RAM, locked and without swap, and there is about 35 MB for it (SAFETY
 * D4). So every block whose size comes from a file has a maximum that a good file never reaches. The player whole
 * (src/mdj_player.c, its main renamed), every block of its sources counted here; the files made up here, some on disk,
 * some streams of this test's that come the way of the other player's (/@link/).
 *   [1] a track's three analysis files, each at its maximum and a byte over it: read; not read, nothing allocated for
 *       it, the track plays without it, its cues are not written back, and the DJ reads why on the screen
 *   [2] all of the player's memory (MDJ_PLAYER_RAM): good tracks of up to 5 hours beside no, one or two full libraries,
 *       their nine cue points set, the cues saved; damaged files that all ask for the most they can, together; a
 *       library that comes when the track is there. What does not fit is given up in its order, the 3-band waveform
 *       first, and the RGB one is on the screen then
 *   [3] a WAV's and an AIFF's channels: 8 play, 9 and 8,000 are refused; rubbish of seven kinds after their format
 *       given up after a second's reads
 *   [4] a FLAC: its own seek table skipped; no more than 1,024 metadata blocks, and rubbish of seven kinds in their
 *       place given up after a few reads
 *   [5] an MP3 whose first frame is damaged: its index no larger than 13.5 hours need
 *   [6] a cover: 512 x 512 pixels at most, one frame header, nothing left behind by one that is refused, nothing read
 *       outside its planes
 *   [7] a library whose header lists the same table 255 times: read once
 *   [8] a cue save finds another, longer file in the track's place: refused without reading it; a read that fails in
 *       the middle of one leaves everything as it was; it takes no memory to speak of, and its files are closed before
 *       they are replaced; whether one may be made at all is found out without any memory
 *   [9] values that made a reader look past its bytes: a phrase tag of 32 or 33 bytes at the end of its file, a 3-band
 *       entry above 127
 *   [10] the stick's two text files, read a character at a time on the main loop: a settings file of more than 64 KB
 *        and a keymap of more than 128
 *       are not read, and the settings are not overwritten
 *
 * usage: limits_test WORK_DIR TESTDATA_DIR   (WORK_DIR: 16 MB of files at most, removed) */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>

/* ---- every block the player allocates ---- */
#define BLOCKS 4096
#define PAGE   4096u

typedef struct {
  void *p;
  size_t n;
  void *map; /* a guarded block's pages */
  size_t map_n;
} block_t;

static block_t g_block[BLOCKS];
static pthread_mutex_t g_block_mx = PTHREAD_MUTEX_INITIALIZER;
static size_t g_now, g_peak, g_largest;
static int g_count; /* blocks there are */
static int g_guard; /* each block ends at a page that cannot be read: a read past it dies, in every build */

static void measure(void) {
  g_peak = g_now;
  g_largest = 0;
}

static void block_add(void *p, size_t n, void *map, size_t map_n) {
  pthread_mutex_lock(&g_block_mx);
  int i = 0;
  while (i < BLOCKS && g_block[i].p)
    i++;
  if (i == BLOCKS) {
    fprintf(stderr, "limits_test: more than %d blocks\n", BLOCKS);
    exit(2);
  }
  g_block[i] = (block_t){p, n, map, map_n};
  g_count++;
  g_now += n;
  if (g_now > g_peak)
    g_peak = g_now;
  if (n > g_largest)
    g_largest = n;
  pthread_mutex_unlock(&g_block_mx);
}

static block_t block_take(void *p) {
  block_t b = {0, 0, 0, 0};
  pthread_mutex_lock(&g_block_mx);
  for (int i = 0; i < BLOCKS && !b.p; i++)
    if (g_block[i].p == p) {
      b = g_block[i];
      g_block[i].p = 0;
      g_count--;
      g_now -= b.n;
    }
  pthread_mutex_unlock(&g_block_mx);
  return b;
}

static void *t_malloc(size_t n) {
  if (g_guard) {
    size_t whole = (n + PAGE - 1) / PAGE * PAGE + PAGE;
    uint8_t *m = mmap(0, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED)
      return 0;
    mprotect(m + whole - PAGE, PAGE, PROT_NONE);
    void *p = m + whole - PAGE - n;
    block_add(p, n, m, whole);
    return p;
  }
  void *p = malloc(n);
  if (p)
    block_add(p, n, 0, 0);
  return p;
}

static void t_free(void *p) {
  if (!p)
    return;
  block_t b = block_take(p);
  if (b.map)
    munmap(b.map, b.map_n);
  else
    /* (one of libc's own, not counted, too) */
    free(p);
}

static void *t_calloc(size_t n, size_t m) {
  void *p = calloc(n, m);
  if (p)
    block_add(p, n * m, 0, 0);
  return p;
}

static void *t_realloc(void *p, size_t n) {
  if (!p)
    return t_malloc(n);
  block_t b = block_take(p);
  void *q = realloc(p, n);
  block_add(q ? q : p, q ? n : b.n, 0, 0);
  return q;
}

static long g_freads;

static size_t t_fread(void *p, size_t n, size_t m, FILE *f) {
  g_freads++;
  return fread(p, n, m, f);
}

/* a file replaced: is it open then by anyone but mdj_replace, which holds it across the rename? */
static int renames, open_then;

static int t_rename(const char *from, const char *to) {
  char link[64], name[1200];
  int holds = 0;
  renames++;
  for (int fd = 3; fd < 64; fd++) {
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    const ssize_t n = readlink(link, name, sizeof name - 1);
    if (n <= 0)
      continue;
    name[n] = 0;
    holds += !strcmp(name, to);
  }
  open_then += holds > 1;
  return rename(from, to);
}

#define rename(a, b)      t_rename(a, b)
#define malloc(n)         t_malloc(n)
#define calloc(n, m)      t_calloc(n, m)
#define realloc(p, n)     t_realloc(p, n)
#define free(p)           t_free(p)
#define fread(p, n, m, f) t_fread(p, n, m, f)
#define main              mdj_player_main
#include "../src/mdj_player.c"
#include "only_tests.h"
#undef main
#undef fread
#include "seen.h"
#include "flac_make.h"
#include "check.h"
#define MB(n) ((double)(n) / 1048576.0)

/* ---- the player's log, read back ---- */
static char log_path[600];
static long log_from;

static void log_mark(void) {
  struct stat st;
  fflush(stderr);
  log_from = stat(log_path, &st) ? 0 : (long)st.st_size;
}

static const char *log_new(void) {
  static char b[1 << 16];
  fflush(stderr);
  FILE *f = fopen(log_path, "rb");
  size_t n = 0;
  if (f) {
    fseek(f, log_from, SEEK_SET);
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
  }
  b[n] = 0;
  return b;
}

/* ---- files made up as they are read: zeros, with bytes at some places, and four bytes at every so many ---- */
typedef struct {
  uint64_t at;
  const uint8_t *b;
  size_t n;
} piece_t;

typedef struct {
  const char *end; /* what its name ends in */
  uint64_t len;
  piece_t piece[8];
  uint32_t every;
  uint8_t four[4];
  int kind;  /* what the rest is (made_rest) */
  int phase; /* and where in its pattern it begins */
} made_t;

static made_t made[4];

typedef struct {
  const made_t *m;
  uint64_t at;
} made_open_t;

static long made_reads, made_bytes, made_bands; /* (made_bands: the bytes read of the .2EX) */
static void (*at_bands)(void);                  /* what happens when the .2EX is read */

static uint8_t made_rest(const made_t *m, uint64_t i) {
  i += (uint64_t)m->phase;
  if (m->kind == 1)
    return 0xff;
  if (m->kind == 2)
    return (uint8_t)((i * 2654435761u ^ i >> 7) * 2246822519u >> 24);
  if (m->kind == 3)
    return (uint8_t)("a program wrote this. "[i % 22]);
  if (m->kind == 4)
    return i % 4 == 3;
  /* (a quiet sound's samples, 16 bits each) */
  if (m->kind == 5)
    return "\0\0\1\0\xff\xff\2\0\xfe\xff\0\0"[i % 12];
  if (m->kind == 6)
    return "\x20\0\xf0\0"[i % 4];
  return 0;
}

static ssize_t made_read(void *c, char *b, size_t n) {
  made_open_t *o = c;
  const made_t *m = o->m;
  if (o->at >= m->len)
    return 0;
  if (n > m->len - o->at)
    n = (size_t)(m->len - o->at);
  made_reads++;
  made_bytes += (long)n;
  if (m == &made[3])
    made_bands += (long)n;
  if (m == &made[3] && at_bands)
    at_bands();
  if (m->kind)
    for (size_t i = 0; i < n; i++)
      b[i] = (char)made_rest(m, o->at + i);
  else
    memset(b, 0, n);
  if (m->every)
    for (uint64_t k = o->at / m->every * m->every; k < o->at + n; k += m->every)
      for (int i = 0; i < 4; i++)
        if (k + i >= o->at && k + i < o->at + n)
          b[k + i - o->at] = (char)m->four[i];
  for (int k = 0; k < 8; k++) {
    const piece_t *p = &m->piece[k];
    for (size_t i = 0; i < p->n; i++) {
      if (p->at + p->n <= o->at || p->at >= o->at + n)
        break;
      if (p->at + i >= o->at && p->at + i < o->at + n)
        b[p->at + i - o->at] = (char)p->b[i];
    }
  }
  o->at += n;
  return (ssize_t)n;
}
#ifdef __GLIBC__
typedef off64_t t_off_t;
#else
typedef off_t t_off_t;
#endif
static int made_seek(void *c, t_off_t *to, int from) {
  made_open_t *o = c;
  int64_t at = *to + (from == SEEK_SET ? 0 : from == SEEK_CUR ? (int64_t)o->at : (int64_t)o->m->len);
  if (at < 0)
    return -1;
  o->at = (uint64_t)at;
  *to = (t_off_t)at;
  return 0;
}

static int made_close(void *c) {
  (free)(c);
  return 0;
}

static FILE *made_open(const char *path, const char *mode) {
  (void)mode;
  size_t l = strlen(path);
  for (int i = 0; i < 4; i++) {
    size_t k = made[i].end ? strlen(made[i].end) : 0;
    if (!k || l < k || strcmp(path + l - k, made[i].end))
      continue;
    made_open_t *o = (malloc)(sizeof *o);
    o->m = &made[i];
    o->at = 0;
    cookie_io_functions_t io = {made_read, 0, made_seek, made_close};
    FILE *f = fopencookie(o, "rb", io);
    /* (a long MP3 in fewer pieces) */
    if (f && made[i].every)
      setvbuf(f, 0, _IOFBF, 1 << 16);
    return f;
  }
  errno = ENOENT;
  return 0;
}

/* ---- headers ---- */
static void le(uint8_t *p, uint32_t v, int n) {
  for (int i = 0; i < n; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}

static void be(uint8_t *p, uint32_t v, int n) {
  for (int i = 0; i < n; i++)
    p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
}

/* a tag's header of 24 bytes for n entries of `size` bytes; its length on the file */
static uint32_t tag_head(uint8_t *t, const char *name, uint32_t size, uint32_t n) {
  memset(t, 0, 24);
  memcpy(t, name, 4);
  be(t + 4, 24, 4);
  be(t + 8, 24 + size * n, 4);
  be(t + 0x0c, size, 4);
  be(t + 0x10, n, 4);
  be(t + 0x14, n, 4);
  return 24 + size * n;
}

static void file_head(uint8_t *h, uint32_t len) {
  memset(h, 0, 28);
  memcpy(h, "PMAI", 4);
  be(h + 4, 28, 4);
  be(h + 8, len, 4);
}

/* an analysis file of exactly len bytes at path: one tag of entries of `size` bytes (an .EXT's PWV5 with as many of
 * PWV3 in front of it, as rekordbox writes them), and a tag no reader knows up to the end */
static int anlz_file(const char *path, const char *name, uint32_t size, uint32_t len) {
  uint8_t *b = calloc(len, 1);
  const int two = !strcmp(name, "PWV5");
  uint32_t n = (len - 28 - 24 - 24 - 24 * (uint32_t)two) / (size + (uint32_t)two), at = 28;
  file_head(b, len);
  if (two)
    at += tag_head(b + at, "PWV3", 1, n);
  for (uint32_t i = 0; i < n; i++)
    b[at + 24 + i * size + size - 1] = (uint8_t)(1 + i % 90);
  at += tag_head(b + at, name, size, n);
  uint8_t *rest = b + at;
  memcpy(rest, "PXXX", 4);
  be(rest + 4, 12, 4);
  be(rest + 8, len - at, 4);
  FILE *f = fopen(path, "wb");
  int bad = !f || fwrite(b, 1, len, f) != len;
  if (f && fclose(f))
    bad = 1;
  free(b);
  return bad;
}

static int copy_file(const char *from, const char *to) {
  FILE *a = fopen(from, "rb"), *b = fopen(to, "wb");
  char x[4096];
  size_t n;
  if (!a || !b)
    return -1;
  while ((n = fread(x, 1, sizeof x, a)) > 0)
    fwrite(x, 1, n, b);
  fclose(a);
  return fclose(b);
}

/* ---- the player, as the sim has it: a load runs on its thread and is waited for ---- */
static app_t *new_app(void) {
  app_t *a = calloc(1, sizeof *a);
  a->au.run = 1;
  pthread_mutex_init(&a->dk.mx, 0);
  a->dk.pitch_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  mdj_rd_init(&a->inp.rd);
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->cfg.set);
  a->cfg.set.auto_cue = 0;
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  a->simu.sim = 1;
  a->net.bt.idx = INT64_MIN;
  a->dk.fader_q16 = 65536;
  app_apply_settings(a);
  mdj_sync_init(&a->net.sync, 0);
  a->ui.screen = SCREEN_DECK;
  return a;
}

/* ---- [1] ---- */
static char mp3[700], dat[700], ext[700], ex2[700];

static void one_file(app_t *a, int k) {
  static const struct {
    const char *name, *tag, *text, *said;
    uint32_t size, max;
  } F[3] = {
      {".DAT", "PQTZ", "ANALYSIS TOO BIG: NO BEAT GRID", "is there but cannot be read (File too large)", 8,
       MDJ_DAT_MAX},
      {".EXT", "PWV5", "ANALYSIS TOO BIG: NO WAVEFORM", "is there but cannot be read (File too large)", 2, MDJ_EXT_MAX},
      {".2EX", "PWV7", 0, "is longer than there is room for", 3, MDJ_2EX_MAX}};

  char *const path[3] = {dat, ext, ex2};
  const mdj_ui_meta_t *none = 0;
  /* the other two as small as they come */
  for (int i = 0; i < 3; i++)
    if (i != k)
      anlz_file(path[i], F[i].tag, F[i].size, 2000);
  for (int over = 0; over < 2; over++) {
    if (anlz_file(path[k], F[k].tag, F[k].size, F[k].max + (uint32_t)over)) {
      CHECK(0, "%s: %s", path[k], strerror(errno));
      return;
    }
    a->ui.toast[0] = 0;
    log_mark();
    measure();
    int r = app_load_files(a, mp3, dat, ext, none);
    const char *lg = log_new();
    uint32_t have = k == 0 ? a->trk.grid.n : k == 1 ? a->trk.wave.det_n : a->trk.wave.b3_n;
    uint32_t others =
        (k != 0 ? a->trk.grid.n > 0 : 1) + (k != 1 ? a->trk.wave.det_n > 0 : 1) + (k != 2 ? a->trk.wave.b3_n > 0 : 1);
    if (!over) {
      CHECK(!r && a->dk.deck && have > (F[k].max - 110) / (k == 1 ? 3 : F[k].size) && others == 3 && !a->ui.toast[0] &&
                !a->trk.cue_lossy,
            "the %s at its maximum, %u bytes: read, %u entries, no message", F[k].name, F[k].max, have);
      continue;
    }
    const size_t window = (size_t)a->dec.win.cap * 4;
    int seen = F[k].text ? seen_message(a, F[k].text) : !a->ui.toast[0];
    CHECK(
        !r && a->dk.deck && !have && others == 3 && strstr(lg, F[k].said) && g_largest <= window,
        "a byte more: the track plays without it, the log says why, nothing allocated for it (the largest block %zu bytes: the sound's window)",
        g_largest);
    CHECK(seen, "%s%s",
          F[k].text ? "and the deck's screen says, whole: " : "no message: the track has its RGB waveform",
          F[k].text ? F[k].text : "");
    if (k < 2)
      CHECK(a->trk.cue_lossy && a->trk.cue_damaged, "its cues are not written back (the other file alone would be)");
  }
  remove(path[k]);
}

static void analysis_files(app_t *a) {
  printf("[1] a track's analysis files, each at its maximum and a byte over it\n");
  for (int k = 0; k < 3; k++)
    one_file(a, k);
  anlz_file(dat, "PQTZ", 8, MDJ_DAT_MAX + 1);
  anlz_file(ext, "PWV5", 2, MDJ_EXT_MAX + 1);
  int r = app_load_files(a, mp3, dat, ext, 0);
  CHECK(!r && a->dk.deck && !a->trk.grid.n && !a->trk.wave.det_n &&
            seen_message(a, "ANALYSIS TOO BIG: NO WAVEFORM, NO GRID"),
        "both too long: the track plays, and the screen says, whole: ANALYSIS TOO BIG: NO WAVEFORM, NO GRID");
  r = app_load_files(a, "/nonexistent/none.wav", 0, 0, 0);
  CHECK(
      r == -1 && !a->dk.deck && !a->trk.have_track,
      "a file named by a script that is not there leaves an empty deck, as the scripts count on (a row's is refused, with the deck as it was: loadoff_test [21])");
  remove(dat);
  remove(ext);
  remove(ex2);
}

/* ---- [2] ---- */
/* an MP3 of the shortest frames there are, 24 bytes and 24 ms each (MPEG-2, 8 kbit/s, 24 kHz, mono), all silent */
static const uint8_t SHORT_FRAME[4] = {0xff, 0xf3, 0x14, 0xc4};
static uint8_t heads[4][3][28 + 24];

static void make_mp3(uint32_t frames) {
  memset(&made[0], 0, sizeof made[0]);
  made[0].end = ".mp3";
  made[0].len = (uint64_t)frames * 24;
  made[0].every = 24;
  memcpy(made[0].four, SHORT_FRAME, 4);
}

/* made[k]: an analysis file named `end`, its tags one after the other */
static void make_anlz(int k, const char *end, const char *t1, uint32_t size1, uint32_t n1, const char *t2,
                      uint32_t size2, uint32_t n2) {
  uint8_t (*h)[28 + 24] = heads[k];
  memset(&made[k], 0, sizeof made[k]);
  made[k].end = end;
  uint32_t l1 = tag_head(h[1], t1, size1, n1), l2 = t2 ? tag_head(h[2], t2, size2, n2) : 0;
  made[k].len = 28 + (uint64_t)l1 + l2;
  file_head(h[0], (uint32_t)made[k].len);
  made[k].piece[0] = (piece_t){0, h[0], 28};
  made[k].piece[1] = (piece_t){28, h[1], 24};
  if (t2)
    made[k].piece[2] = (piece_t){28 + (uint64_t)l1, h[2], 24};
}

/* that track loaded: the most the player's blocks took on the way */
static size_t load_made(app_t *a, int with, int *r) {
  app_unload(a);
  a->ui.toast[0] = 0;
  measure();
  *r = app_load_files(a, "/@link/x.mp3", with ? "/@link/x.DAT" : 0, with ? "/@link/x.EXT" : 0, 0);
  return g_peak;
}

static void small_library(const char *p);

/* The libraries, each with as many of everything as the player keeps. Only what they take is said to the player, as
 * that is all the budget asks of them; that it is what they do take is [7]'s */
enum { NONE, OWN, BOTH };

static const char *const BESIDE[3] = {"no library", "a full library", "two full libraries"};

static void libraries(app_t *a, int which) {
  static const mdj_lib_t none, full = {.cap_t = MDJ_MAXTRACKS,
                                       .cap_art = MDJ_MAXNAMES,
                                       .cap_alb = MDJ_MAXNAMES,
                                       .cap_key = MDJ_MAXKEYS,
                                       .cap_pl = MDJ_MAXPL,
                                       .cap_ple = MDJ_MAXPLE,
                                       .cap_art_rows = MDJ_MAXART,
                                       .cap_rest = MDJ_MAXREST};
  a->nav.lib = which == NONE ? none : full;
  a->nav.have_lib = which != NONE;
  a->lnk.rlib = which == BOTH ? full : none;
  a->lnk.have_rlib = which == BOTH;
}

/* the player's own state (19 KB of it the two copies of the cue points that a save works on), the deck and its picture,
 * an MP3's buffers: they are in MDJ_FIXED_RAM */
#define SMALL (363u << 10)

/* what the player holds beside the blocks that are counted here: itself, and those libraries */
static uint64_t beside(int which) {
  return MDJ_FIXED_RAM + (uint64_t)which * MDJ_LIB_RAM_MAX;
}

/* what the parts at nine cue points take, by the rate and the lengths (mdj_pcm.h); none in front of them where the
 * player gave those up */
static uint64_t nine_points(const app_t *a) {
  return 9 * 4ull * a->trk.rate * (a->dec.win.before ? 1 + 4 : 1) + 7 * 4ull * a->dec.win.preroll;
}

/* an MP3 of 32 kbit/s, mono, all silent, and its analysis as rekordbox writes it */
static void good_track(int rate, double hours) {
  const uint32_t s = (uint32_t)(hours * 3600), waves = s * 150, beats = s * 128 / 60;
  const uint8_t head[4] = {0xff, 0xfb, rate == 48000 ? 0x14 : 0x10, 0xc4};
  make_mp3(1);
  made[0].every = rate == 48000 ? 96 : 104;
  made[0].len = (uint64_t)s * (uint32_t)rate / 1152 * made[0].every;
  memcpy(made[0].four, head, 4);
  make_anlz(1, ".DAT", "PQTZ", 8, beats, 0, 0, 0);
  make_anlz(2, ".EXT", "PWV3", 1, waves, "PWV5", 2, waves);
  make_anlz(3, ".2EX", "PWV7", 3, waves, 0, 0, 0);
}

static void good_tracks(app_t *a) {
  static const double hours[6] = {0.1, 1, 2, 3, 3.8, 5};
  /* what there is room for: the 3-band waveform, the parts in front of the cue points, the RGB waveform; beside no, one
   * and two libraries, and beside two at 48 kHz */
  static const char *const bands[4] = {"111100", "111000", "111000", "110000"},
                           *const front[4] = {"111110", "111110", "111111", "111001"},
                           *const wave[4] = {"111111", "111111", "111110", "111110"};
  for (int row = 0; row < 4; row++) {
    const int which = row < 3 ? row : BOTH, rate = row < 3 ? 44100 : 48000;
    libraries(a, which);
    int right = 0, within = 0;
    uint64_t most = 0, longest = 0;
    for (int i = 0; i < 6; i++) {
      int r;
      good_track(rate, hours[i]);
      made_bands = 0;
      const uint64_t peak = beside(which) + load_made(a, 1, &r) - SMALL,
                     stay = beside(which) + g_now + nine_points(a) - SMALL;
      const uint32_t waves = (uint32_t)(hours[i] * 3600) * 150;
      const int b = a->trk.wave.b3_n == waves, f = a->dec.win.before != 0, w = a->trk.wave.det_n == waves;
      const int said = seen_message(a, "ANALYSIS TOO BIG: NO WAVEFORM");
      const int spared = b || !made_bands; /* (6 MB that there is no room for are not read either) */
      const int ok = !r && a->dk.deck && spared && a->trk.grid.n == (uint32_t)(hours[i] * 3600) * 128 / 60 &&
                     b == bands[row][i] - '0' && f == front[row][i] - '0' && w == wave[row][i] - '0' && said == !w &&
                     a->trk.rate == (uint32_t)rate;
      if (!ok || peak > MDJ_BRIEF_RAM || stay > MDJ_PLAYER_RAM)
        printf("       %.1f h: grid %u, 3-band %d, front %d, waveform %d, said %d; %.1f MB as it loads, %.1f then\n",
               hours[i], a->trk.grid.n, b, f, w, said, MB(peak), MB(stay));
      right += ok;
      within += peak <= MDJ_BRIEF_RAM && stay <= MDJ_PLAYER_RAM && stay <= app_ram_sum(a, 9);
      if (stay > most)
        most = stay;
      if (b)
        longest = (uint64_t)(hours[i] * 10);
    }
    CHECK(
        right == 6 && within == 6,
        "%s, nine cue points, good tracks of 6 minutes to 5 hours at %d Hz: %.1f MB at most, no more than is counted; of the six the 3-band waveform up to %.0f hours, the RGB one %s",
        BESIDE[which], rate, MB(most), longest / 10.0,
        which == BOTH ? "for all but 5 hours, and the screen says so" : "for all");
  }
}

/* as long as may be, and each of a kind that takes the most */
static void damaged_files(app_t *a) {
  static const struct {
    const char *what;
    uint32_t frames;
    const char *dat, *ext;
    uint32_t bands;
  } D[5] = {{"a short MP3", 500, "PQTZ", "PWV3", MDJ_2EX_MAX},
            {"an MP3 of 13 hours", 1864000, "PQTZ", "PWV3", MDJ_2EX_MAX},
            {"one of 7", 1090000, "PQTZ", "PWV3", MDJ_2EX_MAX},
            {"one of 5", 750000, "PQTZ", "PWV5", MDJ_2EX_MAX},
            {"a short one", 500, "PWV3", "PWV5", 4400000}};

  int within = 0;
  uint64_t most = 0, brief = 0;
  for (int i = 0; i < 10; i++) {
    const int which = i % 2 ? BOTH : NONE, k = i / 2;
    const uint32_t ds = strcmp(D[k].dat, "PQTZ") ? 1 : 8, es = strcmp(D[k].ext, "PWV5") ? 1 : 2;
    int r;
    libraries(a, which);
    make_mp3(D[k].frames);
    make_anlz(1, ".DAT", D[k].dat, ds, (MDJ_DAT_MAX - 52) / ds, 0, 0, 0);
    make_anlz(2, ".EXT", D[k].ext, es, (MDJ_EXT_MAX - 52) / es, 0, 0, 0);
    make_anlz(3, ".2EX", "PWV7", 3, (D[k].bands - 52) / 3, 0, 0, 0);
    const uint64_t peak = beside(which) + load_made(a, 1, &r) - SMALL,
                   stay = beside(which) + g_now + nine_points(a) - SMALL;
    const int ok = !r && a->dk.deck && peak <= MDJ_BRIEF_RAM && stay <= MDJ_PLAYER_RAM;
    if (!ok)
      printf("       %s, its .DAT all %s, its .EXT all %s, beside %s: load %d, %.1f MB as it loads, %.1f then\n",
             D[k].what, D[k].dat, D[k].ext, BESIDE[which], r, MB(peak), MB(stay));
    within += ok;
    if (peak > brief)
      brief = peak;
    if (stay > most)
      most = stay;
  }
  CHECK(
      within == 10,
      "five tracks whose files are damaged and ask for the most they can, beside no library and beside two full ones: each plays, with %.1f MB at most as it loads and %.1f then",
      MB(brief), MB(most));
}

/* the deck's screen, as the player draws it now */
static mdj_fb_t *deck_screen(app_t *a) {
  mdj_fb_t *f = seen_fb();
  a->ui.toast[0] = 0;
  app_draw(a, f);
  return f;
}

static int same_screen(const mdj_fb_t *x, const mdj_fb_t *y) {
  return !memcmp(x->mem, y->mem, x->len);
}

/* a library comes when the track is there: over LINK, its file in RAM too for as long as it is read, or with the own
 * stick */
static app_t *late_app;

static void both_come(void) {
  libraries(late_app, BOTH);
  at_bands = 0;
}

static void library_later(app_t *a, const char *work) {
  static const struct {
    double hours;
    int points;
    int64_t size;
    int room, bands;
  } C[] = {{0.1, 9, 6 << 20, 1, 1}, {0.1, 9, 8 << 20, 0, 1}, {0.1, 0, 8 << 20, 1, 1}, {1, 9, 6 << 20, 0, 1},
           {1, 3, 6 << 20, 1, 1},   {2, 9, 6 << 20, 0, 1},   {2, 3, 6 << 20, 1, 1},   {2.8, 9, 100000, 1, 0}};

  int right = 0, drawn = 0;
  a->proc.main_th = pthread_self(); /* (its answer comes from the main loop, which this is) */
  for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
    int r;
    libraries(a, OWN);
    good_track(44100, C[i].hours);
    load_made(a, 1, &r);
    for (int k = 0; !r && k < C[i].points; k++)
      *(k ? &a->dk.deck->hot[k - 1] : &a->dk.deck->cue) = 44100u * (uint32_t)(k + 2);
    if (!C[i].points && !r)
      a->dk.deck->cue = 0;
    a->trk.wave.mode = 1;
    mdj_fb_t *three = deck_screen(a);
    const int room = app_link_room(a, C[i].size), bands = a->trk.wave.b3_n != 0;
    mdj_fb_t *then = deck_screen(a);
    a->trk.wave.mode = 0;
    mdj_fb_t *rgb = deck_screen(a);
    const int ok = !r && room == C[i].room && bands == C[i].bands;
    if (!ok)
      printf("       %.1f h, %d points, a library of %lld bytes: room %d, 3-band %d\n", C[i].hours, C[i].points,
             (long long)C[i].size, room, bands);
    right += ok;
    drawn += !same_screen(three, rgb) && same_screen(then, bands ? three : rgb);
    free(three->mem);
    free(three);
    free(then->mem);
    free(then);
    free(rgb->mem);
    free(rgb);
  }
  CHECK(
      right == 8 && drawn == 8,
      "the other player's library, its file in RAM as it comes: room for it beside a track, the 3-band waveform given up where that makes the room and only there (%d of 8), and the RGB one drawn then, pixel for pixel (%d)",
      right, drawn);

  /* two libraries that come while a long track loads: the loader reckoned without them, so the end of the load looks at
   * all of it again */
  int r;
  libraries(a, NONE);
  good_track(44100, 3);
  late_app = a;
  at_bands = both_come;
  load_made(a, 1, &r);
  CHECK(
      !r && !at_bands && a->dk.deck && !a->trk.wave.b3_n && a->trk.wave.det_n && app_ram_sum(a, 9) <= MDJ_PLAYER_RAM,
      "two libraries that come while a track of 3 hours loads: its 3-band waveform given up as the load ends (%.1f MB counted)",
      MB(app_ram_sum(a, 9)));
  /* the own stick put in while a long track of the other player's is on the deck */
  char dir[700], p[760];
  snprintf(dir, sizeof dir, "%s/limits_stick", work);
  static const char *const PART[] = {"", "/PIONEER", "/PIONEER/rekordbox"};
  for (int i = 0; i < 3; i++) {
    snprintf(p, sizeof p, "%s%s", dir, PART[i]);
    mkdir(p, 0755);
  }
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox/export.pdb", dir);
  small_library(p);
  libraries(a, NONE);
  good_track(44100, 3);
  load_made(a, 1, &r);
  const int before = a->trk.wave.b3_n != 0;
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", dir);
  const int tracks = app_mount_stick(a);
  CHECK(
      !r && before && tracks == 59 && !a->trk.wave.b3_n && a->trk.wave.det_n && a->dk.deck,
      "the own stick put in beside a track of 3 hours: its library may have what the 3-band waveform took (%d tracks)",
      tracks);
  mdj_lib_free(&a->nav.lib);
  a->nav.have_lib = 0;
  remove(p);
  for (int i = 2; i >= 0; i--) {
    snprintf(p, sizeof p, "%s%s", dir, PART[i]);
    rmdir(p);
  }
  snprintf(p, sizeof p, "%s/MDJ", dir);
  a->usb.stick[0] = 0;
  a->usb.stick_present = 0;
}

/* what is kept at nine cue points, built, against what is counted for it; and a save of them */
static void nine_built(app_t *a) {
  int r;
  libraries(a, NONE);
  good_track(44100, 0.1);
  a->trk.cue_write = 0;
  load_made(a, 1, &r);
  if (r) {
    CHECK(0, "a track of six minutes loads");
    return;
  }
  mdj_deck_t *d = a->dk.deck;
  uint32_t cf[MDJ_PCM_NCUE];
  int nb = 0;
  const size_t bare = g_now;
  for (int k = 0; k < 8; k++)
    d->hot[k] = 44100u * (uint32_t)(20 + 6 * k);
  d->cue = 44100 * 10;
  const int nc = app_cue_frames_of(d, cf, &nb);
  mdj_pcm_set_cues(&a->dec.win, cf, nc, nb);
  for (int i = 0; i < 200000 && mdj_pcm_fill_step(&a->dec.win); i++) {
  }
  const uint64_t built = g_now - bare,
                 counted = mdj_pcm_ram_parts(&a->dec.win, 9) - (MDJ_PCM_NEXT_SLOT - 9) * 4ull * a->dec.win.preroll;
  CHECK(nb == 9 && built == counted,
        "the CUE point and eight hot cues set, all their parts built: %.2f MB, as it is counted (%.2f)", MB(built),
        MB(counted));
}

static void memory(app_t *a, const char *work) {
  printf("[2] all of the player's memory: %.0f MB, and %.0f for seconds, of the 35 there are\n", MB(MDJ_PLAYER_RAM),
         MB(MDJ_BRIEF_RAM));
  mdj_fopen_hook = made_open;
  good_tracks(a);
  damaged_files(a);
  nine_built(a);
  library_later(a, work);
  /* the other player says a size no file of its has */
  libraries(a, NONE);
  make_mp3(500);
  make_anlz(1, ".DAT", "PQTZ", 8, 10, 0, 0, 0);
  make_anlz(2, ".EXT", "PWV5", 2, 1000, 0, 0, 0);
  made[1].len = made[2].len = made[3].len = 2000000000u;
  int r;
  load_made(a, 1, &r);
  CHECK(
      !r && a->dk.deck && g_largest <= (size_t)a->dec.win.cap * 4,
      "the other player says 2,000,000,000 bytes of each of the three: the track plays without them, nothing allocated for them");
  a->trk.cue_write = 0;
  app_unload(a);
  mdj_fopen_hook = 0;
}

/* ---- [3] ---- */
static int open_bytes(const char *path, const uint8_t *b, size_t n, uint32_t *got) {
  FILE *f = fopen(path, "wb");
  if (!f || fwrite(b, 1, n, f) != n || fclose(f)) {
    perror(path);
    exit(2);
  }
  static mdj_src_t s;
  static int16_t x[2 * 4096];
  *got = 0;
  measure();
  int r = mdj_src_open(&s, path, 0);
  if (!r) {
    *got = mdj_src_decode(&s, x, 4096);
    mdj_src_close(&s);
  }
  return r;
}

static void channels(const char *work) {
  printf("[3] a WAV's and an AIFF's channels\n");
  static uint8_t b[60 + 48000];
  char p[700];
  snprintf(p, sizeof p, "%s/limits.wav", work);
  for (int aiff = 0; aiff < 2; aiff++) {
    static const uint32_t ch[4] = {2, 8, 9, 8000};
    int r[4], start = g_count;
    uint32_t got[4];
    size_t large[4];
    for (int i = 0; i < 4; i++) {
      memset(b, 0, sizeof b);
      if (!aiff) {
        memcpy(b, "RIFF", 4);
        le(b + 4, sizeof b - 8, 4);
        memcpy(b + 8, "WAVEfmt ", 8);
        le(b + 16, 16, 4);
        le(b + 20, 1, 2);
        le(b + 22, ch[i], 2);
        le(b + 24, 44100, 4);
        le(b + 28, 44100 * ch[i] * 2, 4);
        le(b + 32, ch[i] * 2, 2);
        le(b + 34, 16, 2);
        memcpy(b + 36, "data", 4);
        le(b + 40, 48000, 4);
      } else {
        memcpy(b, "FORM", 4);
        be(b + 4, sizeof b - 8, 4);
        memcpy(b + 8, "AIFFCOMM", 8);
        be(b + 16, 18, 4);
        be(b + 20, ch[i], 2);
        be(b + 22, 48000 / (ch[i] * 2), 4);
        be(b + 26, 16, 2);
        memcpy(b + 28, "\x40\x0e\xac\x44", 4);
        memcpy(b + 38, "SSND", 4);
        be(b + 42, 48008, 4);
      }
      r[i] = open_bytes(p, b, sizeof b - (aiff ? 6 : 16), &got[i]);
      large[i] = g_largest;
    }
    CHECK(
        !r[0] && !r[1] && got[1] >= 2999 && large[1] <= 128 * 1024 && r[2] && r[3] && large[3] < 100000 &&
            g_count == start,
        "%s: 2 and 8 channels play (a raw read of 8: %zu KB); 9 and 8,000 are refused (8,000 asked for 65 MB before; now the largest block is %zu bytes)",
        aiff ? "an AIFF" : "a WAV", large[1] / 1024, large[3]);
  }
  remove(p);
}

#define KINDS 7
static const char *const RUBBISH[KINDS] = {"zeros",
                                           "bytes of 0xff",
                                           "random bytes",
                                           "text",
                                           "00 00 00 01 again and again",
                                           "another file's quiet sound",
                                           "20 00 f0 00 again and again"};

/* a WAV or an AIFF whose copying was cut short after its format: 60 MB of rubbish, whatever part of it a chunk's header
 * falls on */
static void cut_short(void) {
  static uint8_t head[2][38] = {"RIFF....WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10",
                                "FORM....AIFFCOMM\0\0\0\x12\0\x02\0\0\x10\0\0\x10\x40\x0e\xac\x44"};
  long most = 0, bytes = 0;
  int worst = 0, refused = 0;
  mdj_fopen_hook = made_open;
  for (int aiff = 0; aiff < 2; aiff++)
    for (int k = 0; k < KINDS; k++)
      for (int phase = 0; phase < 12; phase++) {
        memset(&made[0], 0, sizeof made[0]);
        made[0].end = ".wav";
        made[0].len = 60u << 20;
        made[0].kind = k;
        made[0].phase = phase;
        made[0].piece[0] = (piece_t){0, head[aiff], aiff ? 38 : 36};
        made_reads = made_bytes = 0;
        refused += !mdj_src_rate_of("/@link/x.wav");
        if (made_reads > most) {
          most = made_reads;
          worst = k;
        }
        if (made_bytes > bytes)
          bytes = made_bytes;
      }
  mdj_fopen_hook = 0;
  CHECK(
      refused == 2 * 12 * KINDS && most <= 2100 && bytes <= 10 << 20,
      "their format, then 60 MB of rubbish of seven kinds (84 WAVs, 84 AIFFs): all refused, after %ld reads at most (%s) and %.1f MB",
      most, RUBBISH[worst], MB(bytes));
}

/* ---- [4] ---- */
static uint8_t *flac, *flac_x, *flac_file;
static size_t flac_n;
static uint64_t flac_first; /* where its frames begin */

/* the test FLAC with `extra` bytes put in after its STREAMINFO block: made[0], as 44.1 kHz stereo as it was */
static void flac_with(const uint8_t *head, size_t head_n, uint64_t extra) {
  memset(&made[0], 0, sizeof made[0]);
  made[0].end = ".flac";
  made[0].len = 42 + extra + (flac_n - flac_first);
  made[0].piece[0] = (piece_t){0, flac, 42};
  made[0].piece[1] = (piece_t){42, head, head_n};
  made[0].piece[2] = (piece_t){42 + extra, flac + flac_first, flac_n - flac_first};
}

static uint64_t sound_of(const char *path, int *r) {
  static mdj_src_t s;
  static int16_t x[2 * 4096];
  uint64_t h = 1469598103934665603ull;
  *r = mdj_src_open(&s, path, 0);
  if (*r)
    return 0;
  mdj_src_seek(&s, s.total / 2);
  uint32_t n = mdj_src_decode(&s, x, 4096);
  for (uint32_t i = 0; i < 2 * n; i++)
    h = (h ^ (uint16_t)x[i]) * 1099511628211ull;
  mdj_src_close(&s);
  return h;
}

static void flacs(const char *testdata) {
  printf("[4] a FLAC's metadata\n");
  char p[700];
  snprintf(p, sizeof p, "%s/synth_src48.flac", testdata);
  uint64_t n;
  flac = flac_file = mdj_file_whole(p, 1 << 22, &n);
  if (flac && n > 100) {
    uint32_t tag = mdj_src_id3_len(flac);
    flac += tag;
    n -= tag;
  }
  if (!flac || n < 100 || memcmp(flac, "fLaC", 4)) {
    CHECK(0, "%s: not a FLAC", p);
    free(flac_file);
    return;
  }
  flac_n = (size_t)n;
  flac_first = 4;
  for (int last = 0; !last && flac_first + 4 < n;) {
    last = flac[flac_first] & 128;
    flac_first +=
        4 + ((uint64_t)flac[flac_first + 1] << 16 | (uint64_t)flac[flac_first + 2] << 8 | flac[flac_first + 3]);
  }
  flac_x = calloc(1, 42);
  memcpy(flac_x, flac, 42);
  flac[4] = 0; /* (its STREAMINFO not the last block) */
  mdj_fopen_hook = made_open;
  int r0, r;
  const uint8_t none[4] = {0x81, 0, 0, 0}; /* a last block, padding, empty */
  flac_with(none, 4, 4);
  uint64_t want = sound_of("/@link/x.flac", &r0);
  /* a seek table as long as its length can say */
  const uint32_t table = 0xffffff / 18 * 18;
  uint8_t head[4] = {0x83, (uint8_t)(table >> 16), (uint8_t)(table >> 8), (uint8_t)table};
  flac_with(head, 4, 4 + (uint64_t)table);
  const int start = g_count;
  measure();
  uint64_t got = sound_of("/@link/x.flac", &r);
  CHECK(
      !r0 && !r && got == want && g_largest < 200000 && g_count == start,
      "one with a seek table of %u bytes: skipped, the largest block %zu KB (21 MB before), the same sound after a seek",
      table, g_largest / 1024);
  /* many blocks */
  static uint8_t many[1100 * 8 + 4];
  int opened[2];
  static const int count[2] = {1022, 1100}; /* (with the STREAMINFO and the last one: 1,024 and 1,102) */
  for (int i = 0; i < 2; i++) {
    memset(many, 0, sizeof many);
    for (int k = 0; k < count[i]; k++) {
      many[k * 8] = 1;
      many[k * 8 + 3] = 4;
    }
    many[count[i] * 8] = 0x81;
    flac_with(many, (size_t)count[i] * 8 + 4, (uint64_t)count[i] * 8 + 4);
    got = sound_of("/@link/x.flac", &r);
    opened[i] = !r && got == want;
  }
  CHECK(opened[0] && !opened[1], "one with 1,024 metadata blocks opens, one with 1,102 does not");
  /* rubbish where the blocks should be: a file whose copying was cut short, 60 MB long */
  for (int k = 0; k < KINDS; k++) {
    long most = 0, bytes = 0;
    int refused = 0;
    for (int phase = 0; phase < 12; phase++) { /* (whatever part of it a block's header falls on) */
      memset(&made[0], 0, sizeof made[0]);
      made[0].end = ".flac";
      made[0].len = 60u << 20;
      made[0].kind = k;
      made[0].piece[0] = (piece_t){0, flac, 42};
      made[0].phase = phase;
      made_reads = made_bytes = 0;
      refused += !mdj_src_rate_of("/@link/x.flac");
      if (made_reads > most)
        most = made_reads;
      if (made_bytes > bytes)
        bytes = made_bytes;
    }
    /* (one whose rubbish says "the last block" is taken for a FLAC, as before: its first frame is looked for as it
     * loads) */
    CHECK(most <= 100 && bytes <= 1 << 20 && (refused == 12 || k == 1 || k == 2 || k == 5 || k == 6),
          "its header, then 60 MB of %s: judged after %ld reads and %ld KB at most (%d of 12 refused)", RUBBISH[k],
          most, bytes / 1024, refused);
  }
  /* the largest block its header can say, in a FLAC that has such blocks */
  static fm_t large;
  fm_make(&large, (fm_kind_t){8, 16, 65535, 0, 100000, 0, 50});
  memset(&made[0], 0, sizeof made[0]);
  made[0].end = ".flac";
  made[0].len = large.n;
  made[0].piece[0] = (piece_t){0, large.b, large.n};
  const int with = g_count;
  measure();
  static mdj_src_t s;
  r = mdj_src_open(&s, "/@link/x.flac", 0);
  uint64_t told = r ? 0 : mdj_src_ram(&s);
  if (!r)
    mdj_src_close(&s);
  CHECK(!r && g_largest < 65600 * 8 * 4 + 40000 && told >= 65535 * 8 * 4 && g_count == with,
        "one with blocks of 65,535 frames of 8 channels, the most there can be: %.1f MB, no more, and they are counted",
        MB(g_largest));
  fm_free(&large);
  free(flac_file);
  free(flac_x);
  mdj_fopen_hook = 0;
}

/* ---- [5] ---- */
static int stop_now(void) {
  return 1;
}

static void first_frame(void) {
  printf("[5] an MP3 whose first frame is damaged\n");
  mdj_fopen_hook = made_open;
  make_mp3(3);
  made[0].len = MDJ_FILE_MAX; /* 2 GB, by its first two frames 89 million of them */
  static mdj_src_t s;
  const int start = g_count;
  int (*was)(void) = mdj_mp3_stop_hook;
  mdj_mp3_stop_hook = stop_now; /* (given up once its index is allocated) */
  measure();
  int r = mdj_src_open(&s, "/@link/x.mp3", 0);
  mdj_mp3_stop_hook = was;
  mdj_fopen_hook = 0;
  CHECK(r && g_largest > 7000000 && g_largest <= MDJ_MP3_MAX_INDEX * 4ull && g_count == start,
        "2 GB long, its first frame 24 bytes: an index of %.1f MB, that of 13.5 hours (358 MB before)", MB(g_largest));
}

/* ---- [6] ---- */
/* a grey picture of w x h: its frame header `heads` times, the brightness sampled yh x yv, the colours ch x cv */
static size_t jpeg_of(uint8_t *b, int w, int h, int yh, int yv, int ch, int cv, int frames) {
  size_t n = 0;
  static const uint8_t soi[2] = {0xff, 0xd8};
  memcpy(b, soi, 2);
  n = 2;
  b[n++] = 0xff;
  b[n++] = 0xdb;
  b[n++] = 0;
  b[n++] = 67;
  b[n++] = 0;
  memset(b + n, 1, 64);
  n += 64;
  for (int i = 0; i < frames; i++) {
    b[n++] = 0xff;
    b[n++] = 0xc0;
    b[n++] = 0;
    b[n++] = 17;
    b[n++] = 8;
    be(b + n, (uint32_t)h, 2);
    be(b + n + 2, (uint32_t)w, 2);
    n += 4;
    b[n++] = 3;
    for (int c = 0; c < 3; c++) {
      b[n++] = (uint8_t)(c + 1);
      b[n++] = (uint8_t)(c ? ch << 4 | cv : yh << 4 | yv);
      b[n++] = 0;
    }
  }
  for (int t = 0; t < 2; t++) { /* one code, "0": no difference, no more coefficients */
    b[n++] = 0xff;
    b[n++] = 0xc4;
    b[n++] = 0;
    b[n++] = 20;
    b[n++] = (uint8_t)(t << 4);
    b[n++] = 1;
    memset(b + n, 0, 15);
    n += 15;
    b[n++] = 0;
  }
  b[n++] = 0xff;
  b[n++] = 0xda;
  b[n++] = 0;
  b[n++] = 12;
  b[n++] = 3;
  for (int c = 0; c < 3; c++) {
    b[n++] = (uint8_t)(c + 1);
    b[n++] = 0;
  }
  b[n++] = 0;
  b[n++] = 63;
  b[n++] = 0;
  size_t scan = 100000;
  memset(b + n, 0, scan);
  n += scan;
  b[n++] = 0xff;
  b[n++] = 0xd9;
  return n;
}

static void covers(const char *work) {
  printf("[6] a cover\n");

  static const struct {
    int w, h, yh, yv, ch, cv, frames, good;
    const char *what;
  } J[] = {{240, 240, 2, 2, 1, 1, 1, 1, "240 x 240, as rekordbox writes them"},
           {512, 512, 1, 1, 1, 1, 1, 1, "512 x 512, every colour at full size"},
           {512, 512, 2, 2, 1, 1, 1, 1, "512 x 512, the colours at half size"},
           {4096, 64, 1, 1, 1, 1, 1, 1, "4096 x 64: as many pixels"},
           {512, 513, 1, 1, 1, 1, 1, 0, "512 x 513"},
           {500, 520, 4, 1, 1, 1, 1, 0, "500 x 520, which with its blocks is past the limit"},
           {4096, 4096, 1, 1, 1, 1, 1, 0, "4096 x 4096 (100 MB before)"},
           {240, 240, 2, 2, 1, 1, 2, 0, "two frame headers"},
           {240, 240, 1, 1, 2, 2, 1, 0, "the brightness smaller than the colours (read past its end before)"},
           {240, 240, 1, 2, 2, 1, 1, 0, "the brightness narrower than one of them"}};

  static uint8_t b[110000];
  g_guard = 1;
  for (size_t i = 0; i < sizeof J / sizeof *J; i++) {
    size_t n = jpeg_of(b, J[i].w, J[i].h, J[i].yh, J[i].yv, J[i].ch, J[i].cv, J[i].frames);
    const int start = g_count;
    const size_t before = g_now;
    uint8_t *rgb;
    int w, h;
    measure();
    int r = mdj_jpeg_decode(b, n, &rgb, &w, &h);
    int grey = !r && w == J[i].w && h == J[i].h;
    for (int k = 0; grey && k < w * h * 3; k++)
      grey = rgb[k] == 128;
    if (!r)
      free(rgb);
    CHECK((J[i].good ? grey : r != 0) && g_peak - before < 2500000 && g_count == start,
          "%s: %s, %.1f MB on the way, nothing left", J[i].what, r ? "refused" : "decoded", MB(g_peak - before));
  }
  g_guard = 0;
  /* the file itself */
  char p[700];
  snprintf(p, sizeof p, "%s/limits.jpg", work);
  int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  int bad = fd < 0 || ftruncate(fd, MDJ_ART_MAXFILE + 1);
  if (fd >= 0)
    close(fd);
  static uint16_t px[80 * 80];
  measure();
  int r = mdj_art_file(p, 80, 80, px);
  CHECK(!bad && r && !g_largest, "a file of 768 KB and a byte: refused, nothing allocated");
  remove(p);
}

/* ---- [7] ---- */
/* a library of 59 tracks whose header lists their table 254 times */
static void small_library(const char *p) {
  static uint8_t b[60 * PAGE];
  memset(b, 0, sizeof b);
  le(b + 4, PAGE, 4);
  le(b + 8, 254, 4);
  for (int i = 0; i < 254; i++) {
    le(b + 0x1c + i * 16 + 8, 1, 4);
    le(b + 0x1c + i * 16 + 12, 59, 4);
  }
  for (uint32_t pg = 1; pg < 60; pg++) {
    uint8_t *p = b + pg * PAGE;
    le(p + 0x0c, pg + 1, 4);
    p[0x18] = 1; /* one row */
    uint8_t *row = p + 0x28;
    le(row + 0x48, pg, 4);
    for (int k = 0; k < 21; k++)
      le(row + 0x5e + 2 * k, 0x88, 2);
    memcpy(row + 0x88, "\x0bNAME", 5);
    le(p + PAGE - 6, 0, 2);
    le(p + PAGE - 4, 1, 2);
  }
  FILE *f = fopen(p, "wb");
  if (!f || fwrite(b, 1, sizeof b, f) != sizeof b || fclose(f)) {
    perror(p);
    exit(2);
  }
}

static void tables(const char *work) {
  printf("[7] a library whose header lists its tracks' table 255 times\n");
  char p[700];
  snprintf(p, sizeof p, "%s/limits.pdb", work);
  small_library(p);
  static mdj_lib_t L;
  g_freads = 0;
  const size_t before = g_now;
  int n = mdj_lib_load(&L, p);
  CHECK(n == 59 && !L.left.broken && g_freads <= 61,
        "its 59 tracks (%d), each page read once (%ld reads; 254 times before)", n, g_freads);
  const uint64_t counted = n > 0 ? mdj_lib_ram(&L) : 0;
  CHECK(counted && g_now - before == counted && sizeof *L.t * MDJ_MAXTRACKS < MDJ_LIB_RAM_MAX &&
            MDJ_LIB_RAM_MAX < 2900000,
        "it takes %llu bytes, as it is counted; one at all its limits %.1f MB", (unsigned long long)counted,
        MB(MDJ_LIB_RAM_MAX));
  if (n > 0)
    mdj_lib_free(&L);
  remove(p);
}

/* ---- [8] ---- */
static void other_file(void) {
  printf("[8] a cue save that finds another file\n");
  uint8_t *d;
  uint64_t n;
  anlz_file(dat, "PQTZ", 8, 3000);
  d = mdj_file_whole(dat, 4000, &n);
  uint64_t fp = mdj_anlz_fp(d, n);
  free(d);
  mdj_anlz_from_t from;
  uint64_t is = 0;
  int same = mdj_anlz_open_for_write(dat, fp, 0, &from, &is);
  int good = !same && from.f && from.n == 3000 && is == fp;
  mdj_anlz_close_from(&from);
  anlz_file(dat, "PQTZ", 8, 700000);
  measure();
  g_freads = 0;
  int longer = mdj_anlz_open_for_write(dat, fp, 0, &from, &is);
  size_t large = g_largest + (size_t)g_freads;
  anlz_file(dat, "PQTZ", 8, 2999);
  int shorter = mdj_anlz_open_for_write(dat, fp, 0, &from, &is);
  anlz_file(dat, "PWAV", 8, 3000);
  int equal = mdj_anlz_open_for_write(dat, fp, 0, &from, &is);
  remove(dat);
  int gone = mdj_anlz_open_for_write(dat, fp, 0, &from, &is);
  CHECK(
      good && longer == -2 && !large && shorter == -2 && equal == -2 && gone == -2,
      "the file the track was loaded from: read; a longer one: refused as another, not read (%zu); a shorter one, one as long and none: refused",
      large);
}

/* a file that is read as a stream of this test's: its `fails`th read fails, and with `for_good` every one after it */
static struct {
  const uint8_t *b;
  size_t n;
  int fails, for_good, reads, bad_seek, seeks;
  size_t place;
  int there;
} flaky;

static ssize_t flaky_read(void *c, char *b, size_t n) {
  size_t *at = c;
  flaky.reads++;
  if (flaky.reads == flaky.fails || (flaky.for_good && flaky.fails && flaky.reads > flaky.fails)) {
    errno = EIO;
    return -1;
  }
  if (n > flaky.n - *at)
    n = flaky.n - *at;
  if (flaky.place && flaky.place >= *at && flaky.place < *at + n && ++flaky.there > 2 && flaky.there % 2) {
    /* (a place that fails at every other read from the third on) */
    errno = EIO;
    return -1;
  }
  memcpy(b, flaky.b + *at, n);
  *at += n;
  return (ssize_t)n;
}

static int flaky_seek(void *c, t_off_t *to, int from) {
  size_t *at = c;
  if (++flaky.seeks == flaky.bad_seek) {
    errno = EIO;
    return -1;
  }
  *at = (size_t)(from == SEEK_SET ? *to : from == SEEK_CUR ? (t_off_t)*at + *to : (t_off_t)flaky.n + *to);
  *to = (t_off_t)*at;
  return 0;
}

static FILE *flaky_open(int fails, int for_good) {
  size_t *at = (calloc)(1, sizeof *at);
  flaky.fails = fails;
  flaky.for_good = for_good;
  flaky.reads = flaky.seeks = flaky.bad_seek = flaky.there = 0;
  flaky.place = 0;
  FILE *f = fopencookie(at, "rb", (cookie_io_functions_t){flaky_read, 0, flaky_seek, made_close});
  if (f)
    setvbuf(f, 0, _IOFBF, 4096);
  return f;
}

static void copy_bytes(const char *path, const uint8_t *b, size_t n) {
  FILE *f = fopen(path, "wb");
  if (!f || fwrite(b, 1, n, f) != n || fclose(f)) {
    perror(path);
    exit(2);
  }
}

static int same_file(const char *path, const uint8_t *b, size_t n) {
  uint64_t have = 0;
  uint8_t *d = mdj_file_whole(path, MDJ_EXT_MAX, &have);
  const int same = d && have == n && !memcmp(d, b, n);
  free(d);
  return same;
}

/* a .DAT saved with this list while each read of it fails in its turn, for good or once, and each seek once. The save
 * fails, nothing of it is left, and the file is as it was; or it is right to the byte, for the C library's own seek can
 * make good a read that failed once */
typedef struct {
  int times, right, failures, saved;
  int more; /* reads tried after the first that failed, on a file that fails for good */
} failing_t;

static void reads_fail(const uint8_t *old, size_t n, const mdj_cues_t *C, failing_t *F) {
  char tmp[720];
  snprintf(tmp, sizeof tmp, "%s.tmp", ext);
  flaky.b = old;
  flaky.n = n;
  uint64_t whole_n = 0;
  uint8_t *whole = mdj_anlz_rewrite_cues(old, n, C, 0, &whole_n);
  for (int way = 0; way < 3; way++) { /* (the third: a seek that fails, once) */
    for (int k = 1; k < 400; k++) {
      copy_bytes(ext, old, n);
      mdj_anlz_from_t from = {0, flaky_open(way < 2 ? k : 0, way == 0), n};
      if (way == 2)
        flaky.bad_seek = k;
      errno = 0;
      const int r = mdj_anlz_write_cues(ext, &from, C, 0, 0, 0), why = errno;
      if ((way < 2 ? flaky.reads : flaky.seeks) < k) { /* (there are not so many: nothing failed) */
        F->saved += !r && same_file(ext, whole, (size_t)whole_n);
        break;
      }
      const int failed = r == -1 && why == EIO && access(tmp, F_OK) && same_file(ext, old, n);
      F->times++;
      if (way == 0 && flaky.reads - k > F->more)
        F->more = flaky.reads - k;
      F->right += failed || (!r && way >= 1 && same_file(ext, whole, (size_t)whole_n));
      F->failures += failed;
    }
  }
  free(whole);
}

/* a .DAT of 60,000 bytes whose cue tags begin at 20,000, so that no read of them is answered out of what was read
 * before: hot cue A, and `points` memory points as a CDJ links them, each with 16 bytes of its own at its end */
static void far_cues(uint8_t *f, mdj_cues_t *C, int points) {
  static const char TAIL[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdef";
  memset(f, 0, 60000);
  file_head(f, 60000);
  memcpy(f + 28, "PQTZ", 4);
  be(f + 32, 24, 4);
  be(f + 36, 20000 - 28, 4);
  uint8_t *t = f + 20000;
  memset(C, 0, sizeof *C);
  for (int hot = 1; hot >= 0; hot--) {
    const int n = hot ? 1 : points;
    memcpy(t, "PCOB", 4);
    be(t + 4, 24, 4);
    be(t + 8, 24 + 56 * (uint32_t)n, 4);
    be(t + 0x0c, (uint32_t)hot, 4);
    be(t + 0x12, (uint32_t)n, 2);
    be(t + 0x14, hot ? 0xffffffffu : (uint32_t)n - 1, 4);
    for (int i = 0; i < n; i++) {
      mdj_cue_t *c = &C->c[C->n++];
      c->hot = (uint8_t)hot;
      c->type = 1;
      c->status = !hot;
      c->time_ms = 90000 - 1000 * (uint32_t)i;
      uint8_t *e = t + 24 + 56 * i;
      mdj_pcpt_put(e, c, !hot, hot ? MDJ_NO_LINKS : mdj_pcpt_links((uint32_t)i, (uint32_t)n));
      memcpy(e + 0x28, TAIL + i, 16);
    }
    t += 24 + 56 * n;
  }
  memcpy(t, "PWAV", 4);
  be(t + 4, 20, 4);
  be(t + 8, (uint32_t)(f + 60000 - t), 4);
}

static void saves(void) {
  static mdj_cues_t C;
  uint64_t n = 0;
  char tmp[720];
  C.n = 1;
  C.c[0].hot = C.c[0].type = 1;
  C.c[0].time_ms = 5000;
  snprintf(tmp, sizeof tmp, "%s.tmp", ext);
  /* a .DAT with a hot cue whose entry has its tail */
  static uint8_t old[60000];
  memset(old, 0, sizeof old);
  file_head(old, sizeof old);
  memcpy(old + 28, "PCOB", 4);
  be(old + 32, 24, 4);
  be(old + 36, 24 + 56, 4);
  be(old + 28 + 0x0c, 1, 4);
  be(old + 28 + 0x12, 1, 2);
  mdj_pcpt_put(old + 52, &C.c[0], 0, MDJ_NO_LINKS);
  memcpy(old + 52 + 0x28, "a tail of 16 by.", 16);
  memcpy(old + 108, "PQTZ", 4);
  be(old + 112, 24, 4);
  be(old + 116, 16384 - 108, 4);
  memcpy(old + 16384, "PWAV", 4);
  be(old + 16388, 20, 4);
  be(old + 16392, sizeof old - 16384, 4);
  flaky.b = old;
  flaky.n = n = sizeof old;
  uint64_t whole_n = 0;
  uint8_t *whole = mdj_anlz_rewrite_cues(old, n, &C, 0, &whole_n);
  failing_t near_by = {0}, far = {0};
  reads_fail(old, sizeof old, &C, &near_by);
  static uint8_t behind[60000];
  static mdj_cues_t D;
  far_cues(behind, &D, 40);
  D.c[D.n].type = 1; /* (and one more, which the file does not have) */
  D.c[D.n++].time_ms = 500;
  reads_fail(behind, sizeof behind, &D, &far);
  CHECK(
      near_by.saved == 3 && near_by.times > 60 && near_by.right == near_by.times && near_by.failures > 30 &&
          near_by.more <= 4 && far.saved == 3 && far.times > 100 && far.right == far.times && far.failures > 60 &&
          far.more <= 4,
      "a read or a seek of the file that fails while a save rewrites it, once or for good, each in its turn (%d, and %d where its cue tags lie far behind): the save fails (%d, %d), nothing of it is left and the file is as it was, or it is right to the byte; never anything else (%d, %d); given up after %d more reads at most",
      near_by.times, far.times, near_by.failures, far.failures, near_by.right, far.right,
      near_by.more > far.more ? near_by.more : far.more);
  flaky.b = old;
  flaky.n = sizeof old;
  /* the loader's question to a file: would a save change what the player does not model? */
  measure();
  const int own = mdj_anlz_changes(whole, whole_n, &C, 0), other = mdj_anlz_changes(old, sizeof old, &C, 0);
  CHECK(
      own != 1 && other == 1 && !g_largest,
      "whether a save would change more than the cue points is found out without a block of memory, so it is never left open for want of one");
  free(whole);
  /* the last tag's header cannot be read just when the rewrite's length is worked out, and again when it is written
   * (each looks for the old entries first, and gets there): both break off in the same place, so the length is the one
   * that was reckoned with */
  copy_bytes(ext, old, sizeof old);
  mdj_anlz_from_t odd_ones = {0, flaky_open(0, 0), n};
  flaky.place = 16384;
  errno = 0;
  const int cut = mdj_anlz_write_cues(ext, &odd_ones, &C, 0, 0, 0), cut_why = errno;
  CHECK(
      cut == -1 && cut_why == EIO && flaky.there > 2 && access(tmp, F_OK) && same_file(ext, old, sizeof old),
      "a read that fails twice in the same place, as the rewrite's length is worked out and as it is written: the save fails, and the file is as it was, not one that ends there");
  /* the pair, as the player saves it: each closed before the first is replaced */
  anlz_file(ext, "PWV5", 2, 60000);
  anlz_file(dat, "PQTZ", 8, 3000);
  mdj_anlz_file_t F[2];
  mdj_anlz_from_t from[2];
  uint64_t was[2];
  int res[2], err = 0;
  memset(F, 0, sizeof F);
  snprintf(F[0].path, sizeof F[0].path, "%.500s", dat);
  snprintf(F[1].path, sizeof F[1].path, "%.500s", ext);
  const int o0 = mdj_anlz_open_for_write(dat, 0, 0, &from[0], &was[0]),
            o1 = mdj_anlz_open_for_write(ext, 0, 0, &from[1], &was[1]);
  renames = open_then = 0;
  measure();
  const int w = mdj_anlz_write_pair(F, from, was, &C, 0, res, &err);
  const int pair = !o0 && !o1 && !w && !res[0] && !res[1] && renames == 2 && !open_then;
  const int one = !mdj_anlz_save_cues(ext, &C, 1) && renames == 3 && !open_then;
  CHECK(
      pair && one && g_largest < 8192,
      "the .DAT and the .EXT saved: neither is open any more when the first of them is replaced (the stick could not be made read-only again), and no block of more than 8 KB is taken for it (%zu)",
      g_largest);
  /* a cue tag far longer than any list has: the one entry of it that is in the list stays, and the same bytes come out
   * as from memory */
  static uint8_t big[120000];
  memset(big, 0, sizeof big);
  file_head(big, sizeof big);
  memcpy(big + 28, "PCOB", 4);
  be(big + 32, 24, 4);
  be(big + 36, 90000, 4);
  be(big + 28 + 0x0c, 1, 4);
  be(big + 28 + 0x12, 1600, 2);
  for (int i = 0; i < 1600; i++) {
    uint8_t *e = big + 52 + 56 * i;
    mdj_cue_t c = C.c[0];
    if (i != 800)
      c.time_ms = 100000u + (uint32_t)i;
    mdj_pcpt_put(e, &c, 0, MDJ_NO_LINKS);
    memset(e + 0x28, 0xa5, 16);
  }
  memcpy(big + 28 + 90000, "PPTH", 4);
  be(big + 28 + 90000 + 4, 16, 4);
  be(big + 28 + 90000 + 8, sizeof big - 28 - 90000, 4);
  flaky.b = big;
  flaky.n = sizeof big;
  const mdj_anlz_from_t mem = {big, 0, sizeof big}, file = {0, flaky_open(0, 0), sizeof big};
  static uint8_t x[130000], y[130000];
  mdj_anlz_to_t to;
  memset(&to, 0, sizeof to);
  to.mem = x;
  const uint64_t nx = mdj_anlz_rewrite(&to, &mem, &C, 0, 1);
  memset(&to, 0, sizeof to);
  to.mem = y;
  const uint64_t ny = mdj_anlz_rewrite(&to, &file, &C, 0, 1);
  fclose(file.f);
  int tail = 0;
  for (uint64_t i = 0; i + 16 < nx && i < 200; i++)
    tail |= x[i] == 0xa5 && x[i + 15] == 0xa5;
  CHECK(
      nx == ny && nx < 31000 && !memcmp(x, y, (size_t)nx) && tail,
      "a cue tag of 90,000 bytes, which no list has: rewritten from the open file as from memory, the entry that stays with its tail");
  remove(ext);
  remove(dat);
}

/* ---- [9] ---- */
static void values(void) {
  printf("[9] values that made a reader look past its bytes\n");
  static const uint32_t len[3] = {0x20, 0x21, 0x22};
  int r[3];
  g_guard = 1;
  for (int i = 0; i < 3; i++) {
    uint8_t *b = malloc(28 + len[i]);
    memset(b, 0, 28 + len[i]);
    file_head(b, 28 + len[i]);
    memcpy(b + 28, "PSSI", 4);
    be(b + 32, 0x20, 4);
    be(b + 36, len[i], 4);
    be(b + 40, 24, 4);
    b[28 + 0x13] = 2;
    mdj_phrase_t ph[4];
    int mood = 0;
    r[i] = mdj_anlz_phrases(b, 28 + len[i], ph, 4, &mood);
    free(b);
  }
  g_guard = 0;
  CHECK(
      r[0] == -1 && r[1] == -1 && r[2] == 0,
      "a phrase tag of 32, 33 and 34 bytes at the end of its file: the first two are no phrases (%d %d), the third has none (%d)",
      r[0], r[1], r[2]);
  /* the 3-band overview: its columns are looked up in a table of 128 heights */
  static mdj_wave_t w[2];
  static mdj_fb_t *f[2];
  int top = 0;
  for (int i = 0; i < 2; i++) {
    static uint8_t b[52 + 3 * 960];
    memset(b, 0, sizeof b);
    file_head(b, sizeof b);
    tag_head(b + 28, "PWV7", 3, 960);
    for (int k = 0; k < 960 * 3; k++)
      b[52 + k] = (uint8_t)(k % 7 == 3 ? (i ? 127 : 255 - k % 90) : k % 100);
    mdj_wave_load3(&w[i], b, sizeof b);
    w[i].det_n = 0;
    w[i].have_ov = 1;
    w[i].mode = 1;
    for (int x = 0; x < MDJ_OV_W; x++)
      for (int k = 0; k < 3; k++)
        if (w[i].ov3[x][k] > top)
          top = w[i].ov3[x][k];
    f[i] = seen_fb();
    mdj_wave_draw_overview(f[i], &w[i], 0, 0, 480, 40, 0, 1000, 0xffffffffu, 0xffffffffu, 0xffffffffu);
  }
  CHECK(
      top == 127 && !memcmp(f[0]->mem, f[1]->mem, f[0]->len),
      "a 3-band waveform with entries of up to 255: its overview is the one with 127, the highest there is, in their place (%d)",
      top);
  for (int i = 0; i < 2; i++) {
    mdj_wave_free(&w[i]);
    free(f[i]->mem);
    free(f[i]);
  }
  /* its file in memory becomes the waveform: never there twice */
  static mdj_wave_t t;
  const uint32_t n = 300000;
  uint8_t *b = malloc(28 + 24 + 3 * n + 5000);
  memset(b, 5, 28 + 24 + 3 * n + 5000);
  file_head(b, 28 + 24 + 3 * n);
  tag_head(b + 28, "PWV7", 3, n);
  measure();
  const size_t before = g_now;
  int r3 = mdj_wave_take3(&t, b, 28 + 24 + 3 * n);
  CHECK(!r3 && t.b3_n == n && t.b3[3 * n - 1] == 5 && g_peak == before && g_now == before - 28 - 24 - 5000,
        "its file's block, 900 KB, becomes the waveform, and gives back what is not waveform: never in memory twice");
  mdj_wave_free(&t);
}

/* ---- [10] ---- */
/* a file of n bytes: `line` again and again, its last one cut off */
static void text_file(const char *path, const char *line, size_t n) {
  FILE *f = fopen(path, "wb");
  const size_t l = strlen(line);
  for (size_t i = 0; f && i < n; i++)
    fputc(line[i % l], f);
  if (!f || fclose(f)) {
    perror(path);
    exit(2);
  }
}

static void texts(app_t *a, const char *work) {
  printf("[10] the stick's text files\n");
  char p[700];
  mdj_settings_t S[2];
  int r[2], over[2];
  struct stat st;
  snprintf(p, sizeof p, "%s/limits_settings.txt", work);
  for (int i = 0; i < 2; i++) {
    text_file(p, "zoom=2\n", 65536 + (size_t)i);
    mdj_settings_defaults(&S[i]);
    S[i].zoom_i = 0;
    r[i] = mdj_settings_load(&S[i], p);
    over[i] = mdj_settings_save(&S[i]) == 0 && !stat(p, &st) && st.st_size < 60000;
  }
  remove(p);
  CHECK(
      r[0] > 9000 && S[0].zoom_i == 2 && over[0] && !r[1] && S[1].zoom_i == 0 && S[1].unreadable && !S[1].cue_write &&
          !over[1],
      "a settings file of 64 KB is read (%d lines); of a byte more: not, no cue is written back, and it is not overwritten",
      r[0]);
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", work);
  snprintf(p, sizeof p, "%s/MDJ_KEYMAP.txt", work);
  const char *lg[2];
  static char first[1 << 16];
  for (int i = 0; i < 2; i++) {
    text_file(
        p,
        "PLAY=B2:2 # a remark that makes the line longer, so that 128 KB of them are fewer than a thousand lines, all but the last of them whole, as in a file\n",
        (128 << 10) + (size_t)i);
    int old = 0;
    log_mark();
    r[i] = app_km_build(a, &old);
    lg[i] = log_new();
    if (!i)
      lg[0] = strcpy(first, lg[0]);
  }
  remove(p);
  CHECK(r[0] > 800 && !strstr(lg[0], "longer than 128 KB") && !r[1] &&
            strstr(lg[1], "keymap: MDJ_KEYMAP.txt is longer than 128 KB: nothing in it is read"),
        "a keymap of 128 KB is read (%d lines); of a byte more: not, and the log says so", r[0]);
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: limits_test WORK_DIR TESTDATA_DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  alarm(600);
  snprintf(log_path, sizeof log_path, "%s/limits.log", argv[1]);
  int fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
  if (fd < 0) {
    perror(log_path);
    return 2;
  }
  dup2(fd, 2);
  close(fd);
  char from[700];
  snprintf(from, sizeof from, "%s/synth_caseD_lame.mp3", argv[2]);
  snprintf(mp3, sizeof mp3, "%s/limits.mp3", argv[1]);
  snprintf(dat, sizeof dat, "%s/limits.DAT", argv[1]);
  snprintf(ext, sizeof ext, "%s/limits.EXT", argv[1]);
  snprintf(ex2, sizeof ex2, "%s/limits.2EX", argv[1]);
  if (copy_file(from, mp3)) {
    perror(from);
    return 2;
  }
  app_t *a = new_app();
  analysis_files(a);
  memory(a, argv[1]);
  texts(a, argv[1]);
  app_unload(a);
  free(a->ui.deck_snap);
  free(a);
  remove(mp3);
  const int left = g_count;
  channels(argv[1]);
  cut_short();
  flacs(argv[2]);
  first_frame();
  covers(argv[1]);
  tables(argv[1]);
  other_file();
  saves();
  values();
  CHECK(g_count == left, "nothing is left of [3] to [9]: %d blocks", g_count - left);
  if (fails)
    return verdict();
  printf("PASSED: %d checks, 0 failure(s)\n", oks); /* ok64 of verify.sh takes their number, too */
  return 0;
}
