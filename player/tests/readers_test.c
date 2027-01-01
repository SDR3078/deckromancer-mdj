/* readers_test — what the player's readers make of a file, as numbers that can be compared (release A64; FINDINGS
 * Addendum 102 §2).
 *
 * The walks over a WAV's, an AIFF's, a FLAC's and an analysis file's parts were ten pieces of code and are one
 * (src/common/mdj_parts.h), and the readers count in 64 bits. Every file that was read before has to be read the same.
 * So: each file given, and N damaged copies of it, go through the player's own readers, and everything they give goes
 * into a digest: the sound's kind, rate, channels, length and frames, from the start and after seeks; a beat grid, the
 * cues, the waveforms, the phrases, what a write-back would write; a library's every row; a cover's pixels. The digests
 * do not depend on the machine: 64-bit, 32-bit and ARMv5 builds print the same ones.
 *
 * It builds with the headers of release A63 as well as with these (-I of the other tree's src; MDJ_PARTS_H tells them
 * apart), so the two can be compared copy by copy (--each). tests/testdata/readers_a63.txt holds the digests the A63
 * build gave for the synthetic test files: verify.sh holds the present readers to them. The few kinds of damaged files
 * that are read otherwise on purpose since release A64 are named in outside(), which knows them by a look of its own;
 * such a copy is counted, and not read. Among them are the FLACs damaged in their frames or in their STREAMINFO, where
 * A63 went on out of place (Addendum 102 §12): of each such copy it is asked that it gives the good file's sound, every
 * frame in its place, or silence (in_place()).
 *
 * The damage, the same in every build (its own random numbers): the file cut short; bytes changed, 1 to 16 of them; a
 * 32-bit word anywhere, or one of those that hold a length (each chunk's, tag's, entry's or page's header), set to a
 * length near 2^31, 2^32, the file's own or zero, in either byte order; 64 bytes of rubbish.
 *
 * usage: readers_test --make DIR writes made.EXT, made.2EX and made.jpg there: synthetic files of the kinds testdata/
 * has none of
 *        readers_test [--each] [--dump K OUT] N FILE...
 *   prints for each FILE its digest over the whole file and the N damaged copies; --each: a line for each copy instead,
 *   a digest for each thing that was read; --dump: writes the K-th copy of the (one) FILE to OUT by its name's end:
 *   .wav .aif .aiff .flac .mp3 the sound's readers; .DAT .EXT .2EX the analysis files'; .pdb the library's; .jpg the
 *   cover's */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <unistd.h>
#include "dj/mdj_src.h"
#include "dj/mdj_anlz.h"
#include "dj/mdj_wave.h"
#include "dj/mdj_cues.h"
#include "dj/mdj_anlz_write.h"
#include "dj/mdj_library.h"
#include "common/mdj_jpeg.h"
#include "only_tests.h"

#ifdef MDJ_PARTS_H
typedef uint64_t len_t; /* what these headers count a file's bytes in */
#else
typedef long len_t; /* (release A63's) */
#endif

/* ---- the digest: FNV-1a, 64 bits ---- */
static uint64_t dg;

static void dg_new(void) {
  dg = 0xcbf29ce484222325ull;
}

static void dg_byte(uint8_t b) {
  dg = (dg ^ b) * 0x100000001b3ull;
}

static void dg_bytes(const void *p, size_t n) {
  const uint8_t *b = p;
  while (n--)
    dg_byte(*b++);
}

static void dg_num(int64_t v) {
  for (int i = 0; i < 8; i++)
    dg_byte((uint8_t)((uint64_t)v >> (8 * i)));
}

static void dg_text(const char *s) {
  dg_bytes(s, strlen(s) + 1);
}

/* the parts of a result, each with a digest of its own (--each) and all in the file's */
static int each;
static uint64_t whole_dg;

static void part_done(const char *name) {
  if (each)
    printf(" %s=%016llx", name, (unsigned long long)dg);
  uint64_t d = dg;
  dg = whole_dg;
  dg_num((int64_t)d);
  whole_dg = dg;
  dg_new();
}

/* ---- a sound: the bytes in memory, opened through the player's own hook ---- */
static const uint8_t *mem_d;
static size_t mem_n;

static FILE *mem_open(const char *path, const char *mode) {
  (void)path;
  (void)mode;
  return mem_n ? fmemopen((void *)(uintptr_t)mem_d, mem_n, "rb") : 0;
}

static void put_frames(mdj_src_t *s, uint32_t want) {
  static int16_t b[2 * 4096];
  while (want) {
    uint32_t n = mdj_src_decode(s, b, want < 4096 ? want : 4096);
    dg_num(n);
    for (uint32_t i = 0; i < 2 * n; i++)
      dg_num(b[i]);
    if (!n)
      break;
    want -= n;
  }
  dg_num(s->io_error);
}

static void read_sound(int pcm) {
  static mdj_src_t s;
  int r = mdj_src_open(&s, "/@link/x", 0);
  dg_num(r);
  if (!r) {
    dg_num(s.kind);
    dg_num(s.rate);
    dg_num(s.channels);
    dg_num(s.total);
    dg_num(s.bits);
    dg_num(s.kase);
    if (s.kind == MDJ_SRC_MP3) {
      dg_num(s.mp3.nframes);
      for (uint32_t i = 0; i < s.mp3.nframes; i++)
        dg_num(s.mp3.index[i]);
      dg_num(s.mp3.enc_delay);
      dg_num(s.mp3.enc_padding);
    } else if (pcm) {
      /* (an MP3's frames come out a bit different from libmad's build to build: its index says enough) */
      put_frames(&s, 6000);
      int64_t at[3] = {s.total / 2, s.total - 700, 1};
      for (int k = 0; k < 3; k++) {
        dg_num(mdj_src_seek(&s, at[k]));
        put_frames(&s, 1000);
      }
    }
    mdj_src_close(&s);
  }
  part_done("sound");
  dg_num(mdj_src_rate_of("/@link/x"));
  part_done("rate");
}

/* ---- an analysis file, through everything the loader hands it to ---- */
static void put_wave(const mdj_wave_t *w) {
  dg_num(w->det_n);
  dg_num(w->det_is_colour);
  dg_num(w->have_ov);
  for (uint32_t i = 0; i < w->det_n; i++)
    dg_num(w->det[i]);
  for (int x = 0; x < MDJ_OV_W; x++) {
    dg_num(w->ov_h[x]);
    dg_num(w->have_ov ? mdj_wave_col(w, w->ov_i[x]) : 0); /* (the column's colour) */
    dg_num(w->ov_i[x]);
  }
  dg_num(w->mono_n);
  if (w->mono)
    dg_bytes(w->mono, w->mono_n);
}

static void put_wave3(const mdj_wave_t *w, const uint8_t *d, len_t n) {
  dg_num(w->b3_n);
  dg_num(w->have_b3);
  dg_num(w->have_ov3);
  if (w->b3)
    dg_bytes(w->b3, (size_t)w->b3_n * 3);
  /* (held to 127, the top of the scale: release A63's readers let a damaged entry pass it) */
  for (int x = 0; x < MDJ_OV_W; x++)
    for (int k = 0; k < 3; k++)
      dg_byte(w->ov3[x][k] > 127 ? 127 : w->ov3[x][k]);
  uint16_t gain[3];
  mdj_wave_gains(d, n, gain);
  for (int k = 0; k < 3; k++)
    dg_num(gain[k]);
}

static void put_cues(const mdj_cues_t *C) {
  dg_num(C->n);
  dg_num(C->lost);
  dg_num(C->odd);
  for (int i = 0; i < C->n; i++) {
    const mdj_cue_t *c = &C->c[i];
    dg_num(c->hot);
    dg_num(c->type);
    dg_num(c->has_rgb);
    dg_num(c->r);
    dg_num(c->g);
    dg_num(c->b);
    dg_num(c->color_code);
    dg_num(c->color_id);
    dg_num(c->status);
    dg_num(c->loop_beats);
    dg_num(c->loop_den);
    dg_num(c->time_ms);
    dg_num(c->loop_ms);
    dg_text(c->comment);
  }
}

/* would a write-back change what the player does not model? as the loader asks it */
static int changes(const uint8_t *d, len_t n, const mdj_cues_t *C, int is_ext) {
#ifdef MDJ_PARTS_H
  return mdj_anlz_whole(d, n) ? mdj_anlz_changes(d, n, C, is_ext) == 1 : -1;
#else
  long on = 0;
  uint8_t *o = mdj_anlz_rewrite_cues(d, n, C, is_ext, &on);
  if (!o)
    return -1;
  int r = on == n ? memcmp(o, d, (size_t)n) != 0
                  : on < n || cbe32(d + 8) != (uint32_t)n || memcmp(o, d, 8) || memcmp(o + 12, d + 12, (size_t)n - 12);
  free(o);
  return r;
#endif
}

static int saves_wrong; /* files that a save would write otherwise than the rewrite in memory */
#ifdef MDJ_PARTS_H
/* A cue save rewrites an open file, read piece by piece; the readers' digests above are of the rewrite in memory (o, on
 * bytes; 0: not rewritten). Both must give the same bytes, and the same fingerprint of the file they come from */
static void saved_the_same(const uint8_t *d, uint64_t n, const mdj_cues_t *C, int is_ext, const uint8_t *o,
                           uint64_t on) {
  FILE *f = n ? fmemopen((void *)(uintptr_t)d, (size_t)n, "rb") : 0;
  if (!f)
    return;
  const mdj_anlz_from_t from = {0, f, n};
  uint64_t fp = 0;
  int same = mdj_anlz_fp_file(f, n, &fp) && fp == mdj_anlz_fp(d, n) && mdj_anlz_whole_from(&from) == (o != 0);
  if (same && o) {
    mdj_anlz_to_t to;
    memset(&to, 0, sizeof to);
    same = mdj_anlz_rewrite_len(&from, C, is_ext) == on;
    to.mem = malloc((size_t)on);
    same = same && mdj_anlz_rewrite(&to, &from, C, is_ext, on) == on && !memcmp(to.mem, o, (size_t)on);
    free(to.mem);
  }
  saves_wrong += !same;
  fclose(f);
}
#endif
static void read_analysis(const uint8_t *d, len_t n) {
  mdj_grid_t g;
  dg_num(mdj_grid_load(&g, d, n, 44100));
  for (uint32_t i = 0; i < g.n; i++) {
    dg_num(g.b[i].beat);
    dg_num(g.b[i].bpm100);
    dg_num(g.b[i].frame);
  }
  free(g.b);
  part_done("grid");
  static mdj_cues_t C;
  memset(&C, 0, sizeof C);
  dg_num(mdj_cues_load(&C, d, n));
  put_cues(&C);
  part_done("cues");
  static mdj_wave_t w;
  memset(&w, 0, sizeof w);
  dg_num(mdj_wave_load(&w, d, n));
  dg_num(mdj_wave_load_mono(&w, d, n));
  put_wave(&w);
  part_done("wave");
  dg_num(mdj_wave_load3(&w, d, n));
  put_wave3(&w, d, n);
  part_done("wave3");
  mdj_wave_free(&w);
  mdj_phrase_t ph[64];
  int mood = 0, k = mdj_anlz_phrases(d, n, ph, 64, &mood);
  dg_num(k > 0 ? k : 0); /* (none, or not to be read: the same to the player) */
  if (k > 0)
    dg_num(mood);
  for (int i = 0; i < k; i++) {
    dg_num(ph[i].beat);
    dg_num(ph[i].kind);
  }
  part_done("phrases");
  char path[192];
  dg_num(mdj_anlz_path(d, n, path, sizeof path));
  dg_text(path);
  static uint32_t v[400];
  uint32_t ts = 0;
  k = mdj_anlz_vbr(d, n, v, &ts);
  dg_num(k);
  for (int i = 0; k >= 0 && i < 400; i++)
    dg_num(v[i]);
  dg_num(ts);
  part_done("path");
  dg_num(mdj_anlz_whole(d, n));
  dg_num((int64_t)mdj_anlz_fp(d, n));
  part_done("whole");
  for (int is_ext = 0; is_ext < 2; is_ext++) {
    len_t on = 0;
    uint8_t *o = mdj_anlz_rewrite_cues(d, n, &C, is_ext, &on);
    dg_num(o ? (int64_t)on : -1);
    if (o)
      dg_bytes(o, (size_t)on);
#ifdef MDJ_PARTS_H
    saved_the_same(d, n, &C, is_ext, o, on);
#endif
    free(o);
    dg_num(changes(d, n, &C, is_ext));
  }
  part_done("rewrite");
}

/* ---- a library, from a file of this run's own ---- */
static char tmp_path[700];

static void read_library(const uint8_t *d, size_t n) {
  FILE *f = fopen(tmp_path, "wb");
  if (!f || fwrite(d, 1, n, f) != n || fclose(f)) {
    perror(tmp_path);
    exit(2);
  }
  mdj_lib_t L;
  int r = mdj_lib_load(&L, tmp_path);
  dg_num(r);
  if (r <= 0) {
    part_done("library");
    return;
  }
  for (uint32_t i = 0; i < L.n; i++) {
    const mdj_track_t *t = &L.t[i];
    dg_num(t->id);
    dg_num(t->artist_id);
    dg_num(t->album_id);
    dg_num(t->key_id);
    dg_num(t->bpm100);
    dg_num(t->duration);
    dg_num(t->artwork_id);
    dg_text(t->title);
    dg_text(t->artist);
    dg_text(t->album);
    dg_text(t->key);
    dg_text(t->path);
    dg_text(t->anlz);
  }
  part_done("tracks");
  dg_num(L.nart);
  dg_num(L.nalb);
  dg_num(L.nkey);
  for (uint32_t i = 0; i < L.nart; i++) {
    dg_num(L.artists[i].id);
    dg_text(L.artists[i].name);
  }
  for (uint32_t i = 0; i < L.nalb; i++) {
    dg_num(L.albums[i].id);
    dg_text(L.albums[i].name);
  }
  for (uint32_t i = 0; i < L.nkey; i++) {
    dg_num(L.keys[i].id);
    dg_text(L.keys[i].name);
  }
  for (uint32_t i = 0; i < L.nart_rows; i++) {
    dg_num(L.art[i].id);
    dg_text(L.art[i].path);
  }
  part_done("names");
  for (uint32_t i = 0; i < L.npl; i++) {
    const mdj_playlist_t *p = &L.pl[i];
    dg_num(p->id);
    dg_num(p->parent);
    dg_num(p->sort);
    dg_num(p->is_folder);
    dg_num(p->ntracks);
    dg_text(p->name);
  }
  for (uint32_t i = 0; i < L.nple; i++) {
    dg_num(L.ple[i].idx);
    dg_num(L.ple[i].track_id);
    dg_num(L.ple[i].playlist_id);
  }
  part_done("playlists");
  mdj_lib_free(&L);
}

static void read_cover(const uint8_t *d, len_t n) {
  uint8_t *rgb;
  int w, h, r = mdj_jpeg_decode(d, n, &rgb, &w, &h);
  dg_num(r);
  if (!r) {
    dg_num(w);
    dg_num(h);
    dg_bytes(rgb, (size_t)w * (size_t)h * 3);
    free(rgb);
  }
  part_done("cover");
}

/* ---- the files, and the damage ---- */
enum { SOUND, MP3, ANALYSIS, LIBRARY, COVER };

static int kind_of(const char *path) {
  const char *e = strrchr(path, '.');
  if (!e)
    return -1;
  if (!strcasecmp(e, ".wav") || !strcasecmp(e, ".aif") || !strcasecmp(e, ".aiff") || !strcasecmp(e, ".flac"))
    return SOUND;
  if (!strcasecmp(e, ".mp3"))
    return MP3;
  if (!strcasecmp(e, ".dat") || !strcasecmp(e, ".ext") || !strcasecmp(e, ".2ex"))
    return ANALYSIS;
  if (!strcasecmp(e, ".pdb"))
    return LIBRARY;
  if (!strcasecmp(e, ".jpg"))
    return COVER;
  return -1;
}

static void read_it(int kind, const uint8_t *d, size_t n) {
  /* a copy of exactly its bytes, so that a sanitizer sees a read past either end */
  uint8_t *x = malloc(n ? n : 1);
  memcpy(x, d, n);
  mem_d = x;
  mem_n = n;
  whole_dg = 0;
  dg_new();
  if (kind == SOUND || kind == MP3)
    read_sound(kind == SOUND);
  else if (kind == ANALYSIS)
    read_analysis(x, (len_t)n);
  else if (kind == LIBRARY)
    read_library(x, n);
  else
    read_cover(x, (len_t)n);
  free(x);
}

static uint32_t rs;

static uint32_t rnd(void) {
  rs = rs * 1103515245u + 12345u;
  return rs >> 8;
}

static uint32_t r32(const uint8_t *p, int big) {
  return big ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]
             : (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}

/* where the file's lengths, counts and links stand (of the whole file, by a walk of this test's own) */
#define SPOTS 4096
static uint32_t spot[SPOTS];
static int nspot;

static void add_spot(uint64_t at) {
  if (nspot < SPOTS)
    spot[nspot++] = (uint32_t)at;
}

static void find_spots(int kind, const uint8_t *d, size_t len) {
  /* (64 bits, as every place below: a size_t has 32 in a 32-bit build, and a damaged length turned this walk back
   * too) */
  const uint64_t n = len;
  uint64_t o = 0;
  nspot = 0;
  if (n > 10 && !memcmp(d, "ID3", 3)) {
    add_spot(6);
    o = 10 + ((uint64_t)(d[6] & 127) << 21 | (uint64_t)(d[7] & 127) << 14 | (uint64_t)(d[8] & 127) << 7 |
              (uint64_t)(d[9] & 127));
  }
  if (o + 12 < n && (!memcmp(d + o, "RIFF", 4) || !memcmp(d + o, "FORM", 4))) {
    int big = d[o] == 'F';
    add_spot(o + 4);
    for (uint64_t p = o + 12; p + 8 <= n && nspot < SPOTS;) {
      add_spot(p + 4);
      if (!memcmp(d + p, "SSND", 4)) {
        add_spot(p + 8);
        add_spot(p + 12);
      }
      if (!memcmp(d + p, "COMM", 4))
        for (int k = 8; k < 26; k += 2)
          add_spot(p + k);
      if (!memcmp(d + p, "fmt ", 4))
        for (int k = 8; k < 24; k += 2)
          add_spot(p + k);
      uint64_t l = r32(d + p + 4, big);
      p += 8 + l + (l & 1);
    }
  } else if (o + 8 < n && !memcmp(d + o, "fLaC", 4)) {
    for (uint64_t p = o + 4; p + 4 <= n && nspot < SPOTS;) {
      add_spot(p);
      uint64_t l = r32(d + p, 1) & 0xffffff;
      if ((d[p] & 127) == 0)
        for (int k = 4; k < 22; k += 2)
          add_spot(p + k);
      if (d[p] & 128)
        break;
      p += 4 + l;
    }
  } else if (kind == ANALYSIS && n > 28 && !memcmp(d, "PMAI", 4)) {
    add_spot(4);
    add_spot(8);
    for (uint64_t p = r32(d + 4, 1); p + 12 <= n;) {
      uint64_t h = r32(d + p + 4, 1), l = r32(d + p + 8, 1);
      if (l < 12 || l > n - p)
        break;
      for (uint64_t k = 4; k < h; k += 2)
        add_spot(p + k);
      if (!memcmp(d + p, "PCOB", 4) || !memcmp(d + p, "PCO2", 4))
        for (uint64_t q = p + h; q + 12 <= p + l;) {
          uint64_t el = r32(d + q + 8, 1);
          for (int k = 4; k < 0x2c; k += 2)
            add_spot(q + k);
          if (el < 12)
            break;
          q += el;
        }
      p += l;
    }
  } else if (kind == LIBRARY) {
    for (uint64_t p = 0; p + 4096 <= n; p += 4096) {
      for (int k = 0; k < 0x28; k += 2)
        add_spot(p + k);
      for (int k = 4; k < 40; k += 2)
        add_spot(p + 4096 - k);
    }
  } else if (kind == COVER) {
    for (uint64_t p = 2; p + 4 <= n && d[p] == 0xff;) {
      uint64_t l = (uint64_t)d[p + 2] << 8 | d[p + 3];
      for (int k = 0; k < 20; k += 2)
        add_spot(p + k);
      if (d[p + 1] == 0xda)
        break;
      p += 2 + l;
    }
  } else
    for (int k = 0; k < 256 && k + 4 <= (int64_t)n; k += 2)
      add_spot(k);
}

/* ---- what is read otherwise since release A64, on purpose: damaged files, and shapes a good file never has. 0, or
 * which ---- */
static const char *outside_sound(const uint8_t *d, uint64_t n) {
  uint64_t o = 0;
  if (n > 10 && !memcmp(d, "ID3", 3))
    o = 10 +
        ((uint64_t)(d[6] & 127) << 21 | (uint64_t)(d[7] & 127) << 14 | (uint64_t)(d[8] & 127) << 7 |
         (uint64_t)(d[9] & 127)) +
        (d[5] & 0x10 ? 10 : 0);
  if (o + 12 >= n)
    return 0;
  if (!memcmp(d + o, "RIFF", 4) || !memcmp(d + o, "FORM", 4)) {
    const int big = d[o] == 'F';
    unsigned channels = 0;
    for (uint64_t p = o + 12; p + 26 <= n;) {
      if (!memcmp(d + p, "fmt ", 4))
        channels = d[p + 10] | (unsigned)d[p + 11] << 8;
      if (!memcmp(d + p, "COMM", 4))
        channels = d[p + 9] | (unsigned)d[p + 8] << 8;
      if (!memcmp(d + p, "data", 4) || !memcmp(d + p, "SSND", 4))
        break;
      uint64_t l = r32(d + p + 4, big);
      p += 8 + l + (l & 1);
    }
    return channels > 8 ? "more than 8 channels" : 0;
  }
  if (memcmp(d + o, "fLaC", 4))
    return 0;
  int blocks = 0, unknown = 0;
  for (uint64_t p = o + 4; p + 4 <= n; blocks++) {
    const int type = d[p] & 127;
    if (blocks && !type)
      return "a FLAC with a second STREAMINFO";
    if (type > 6 && ++unknown > 16)
      return "a FLAC with 17 metadata blocks of no known kind";
    if (blocks > 1024)
      return "a FLAC with more than 1,024 metadata blocks";
    if (d[p] & 128)
      break;
    p += 4 + (uint64_t)(r32(d + p, 1) & 0xffffff);
  }
  return 0;
}

static const char *outside_analysis(const uint8_t *d, uint64_t n) {
  if (n < 16 || memcmp(d, "PMAI", 4))
    return 0;
  for (uint64_t p = r32(d + 4, 1); p >= 12 && p + 12 <= n;) {
    uint64_t h = r32(d + p + 4, 1), l = r32(d + p + 8, 1);
    if (l < 12 || l > n - p || h > l)
      break;
    if (!memcmp(d + p, "PSSI", 4))
      return l == 32 || l == 33 ? "a phrase tag of 32 or 33 bytes" : 0;
    p += l;
  }
  return 0;
}

static const char *outside_cover(const uint8_t *d, uint64_t n) {
  int frames = 0;
  for (uint64_t p = 2; p + 2 < n;) {
    if (d[p++] != 0xff)
      continue;
    while (p < n && d[p] == 0xff)
      p++;
    const int m = p < n ? d[p++] : 0;
    if (m == 0 || m == 1 || (m >= 0xd0 && m <= 0xd8))
      continue;
    if (m == 0xd9 || m == 0xda || p + 2 > n)
      break;
    const uint64_t l = (uint64_t)d[p] << 8 | d[p + 1];
    if (l < 2)
      break;
    if ((m == 0xc0 || m == 0xc1) && p + 8 <= n) {
      const unsigned h = (unsigned)d[p + 3] << 8 | d[p + 4], w = (unsigned)d[p + 5] << 8 | d[p + 6], nc = d[p + 7];
      unsigned hm = 1, vm = 1;
      if (++frames > 1)
        return "a picture with two frame headers";
      if (nc == 3 && p + 17 <= n) {
        for (int c = 0; c < 3; c++) {
          const unsigned hv = d[p + 9 + 3 * c];
          if (hv >> 4 > hm)
            hm = hv >> 4;
          if ((hv & 15) > vm)
            vm = hv & 15;
        }
        if (d[p + 9] >> 4 != hm || (d[p + 9] & 15u) != vm)
          return "a picture whose brightness is not its largest plane";
      }
      if ((uint64_t)((w + 8 * hm - 1) / (8 * hm) * 8 * hm) * ((h + 8 * vm - 1) / (8 * vm) * 8 * vm) > 512 * 512)
        return "a picture of more than 512 x 512";
    }
    p += l;
  }
  return 0;
}

static const char *outside_library(const uint8_t *d, uint64_t n) {
  uint32_t seen = 0;
  for (uint32_t i = 0; i < 254 && n >= 4096 && i < r32(d + 8, 0); i++) {
    const uint32_t type = r32(d + 0x1c + 16 * i, 0);
    if (type != 0 && type != 2 && type != 3 && type != 5 && type != 7 && type != 8 && type != 13)
      continue;
    if (seen >> type & 1)
      return "a library with two tables of a kind";
    seen |= 1u << type;
  }
  return 0;
}

static const char *outside(int kind, const uint8_t *d, uint64_t n) {
  if (kind == SOUND || kind == MP3)
    return outside_sound(d, n);
  if (kind == ANALYSIS)
    return outside_analysis(d, n);
  return kind == LIBRARY ? outside_library(d, n) : outside_cover(d, n);
}

/* where the frames of a FLAC begin, behind an ID3 tag and its metadata blocks, and where its stream does, in *at; 0 for
 * another file */
static uint64_t flac_frames_at(const uint8_t *d, uint64_t n, uint64_t *at) {
  uint64_t o = 0;
  if (n > 10 && !memcmp(d, "ID3", 3))
    o = 10 + ((uint64_t)(d[6] & 127) << 21 | (uint64_t)(d[7] & 127) << 14 | (uint64_t)(d[8] & 127) << 7 |
              (uint64_t)(d[9] & 127));
  if (o + 8 > n || memcmp(d + o, "fLaC", 4))
    return 0;
  *at = o;
  for (uint64_t p = o + 4; p + 4 <= n;) {
    const int last = d[p] & 128;
    p += 4 + (uint64_t)(r32(d + p, 1) & 0xffffff);
    if (last)
      return p < n ? p : 0;
  }
  return 0;
}
#ifdef MDJ_PARTS_H
/* a damaged copy of a FLAC against the good file: each frame of the track the same, or silent, and nothing but silence
 * where the good one has none. 0, or 1, said. `head`: damaged in front of its frames, where it may be of another
 * length, or not open at all. One that is cut off inside its first frame does not open */
static int in_place(const char *name, uint32_t k, const uint8_t *good, size_t n, const uint8_t *copy, size_t len,
                    int head) {
  static mdj_src_t a, b;
  static int16_t x[2 * 4096], y[2 * 4096];
  mem_d = good;
  mem_n = n;
  if (mdj_src_open(&a, "/@link/x", 0))
    return 1;
  const uint64_t one = a.flac.base + a.flac.here; /* (where the good file's second frame begins) */
  mem_d = copy;
  mem_n = len;
  const int opens = !mdj_src_open(&b, "/@link/x", 0);
  if (opens ? len < one : !head && len >= one) {
    printf("%s#%u: it %s\n", name, k, opens ? "opens, and has no whole frame" : "does not open");
    return 1;
  }
  if (!opens) {
    mdj_src_close(&a);
    return 0;
  }
  int64_t wrong = b.total == a.total || head ? -1 : 0;
  for (int more = 40; wrong < 0 && more;) { /* (behind the good one's end: 40 reads of a longer one) */
    memset(x, 0, sizeof x);
    uint32_t want = mdj_src_decode(&a, x, 4096);
    if (!want) {
      want = 4096;
      more--;
    }
    const int64_t at = b.pos;
    const uint32_t got = mdj_src_decode(&b, y, want);
    if (!got && b.pos == b.total)
      break;
    if (got != want && b.pos != b.total)
      wrong = at;
    for (uint32_t i = 0; wrong < 0 && i < got; i++) {
      const int same = x[2 * i] == y[2 * i] && x[2 * i + 1] == y[2 * i + 1];
      if (!same && (y[2 * i] || y[2 * i + 1]))
        wrong = at + i;
    }
  }
  mdj_src_close(&a);
  mdj_src_close(&b);
  if (wrong >= 0)
    printf("%s#%u: from frame %lld on it is not the file's sound\n", name, k, (long long)wrong);
  return wrong >= 0;
}
#endif

/* the k-th damaged copy of the n bytes at d, in m: its length */
static size_t damage(const uint8_t *d, size_t n, uint32_t k, uint8_t *m) {
  rs = 0x5eed0000u ^ (k * 2654435761u) ^ (uint32_t)n;
  memcpy(m, d, n);
  size_t len = n;
  switch (k % 6) {
  /* cut short */
  case 0:
    len = rnd() % (uint32_t)n;
    break;
  case 1:
    for (uint32_t i = 1 + rnd() % 16; i; i--) {
      size_t o = rnd() % n; /* (one call a line: the same copies from every compiler) */
      m[o] = (uint8_t)rnd();
    }
    break;
  case 2: {
    size_t o = rnd() % (n > 64 ? n - 64 : 1);
    for (int i = 0; i < 64 && o + (size_t)i < n; i++)
      m[o + (size_t)i] = (uint8_t)rnd();
  } break;
  /* a length, a count or a link: one of the file's own, or a word anywhere */
  default: {
    size_t o = k % 6 != 5 && nspot ? spot[rnd() % (uint32_t)nspot] : rnd() % (uint32_t)n;
    uint32_t v = 0;
    switch (rnd() % 7) {
    case 0:
      v = 0u - rnd() % 200;
      break;
    case 1:
      v = 0x80000000u + rnd() % 80 - 40;
      break;
    case 2:
      v = (uint32_t)(n - o) + rnd() % 120 - 60;
      break;
    case 3:
      v = rnd() % 70;
      break;
    case 4:
      v = rnd() % 4096;
      break;
    case 5:
      v = rnd() << 8;
      v ^= rnd();
      break;
    /* a little off */
    default:
      v = r32(m + (o + 4 <= n ? o : 0), 1) + rnd() % 33 - 16;
      break;
    }
    int big = rnd() & 1, w = rnd() % 4 ? 4 : 2;
    for (int i = 0; i < w && o + (size_t)i < n; i++)
      m[o + (size_t)i] = (uint8_t)(v >> (big ? 8 * (w - 1 - i) : 8 * i));
  }
  }
  return len;
}

/* ---- --make: files of the kinds testdata/ has none of, nothing of anyone's in them ---- */
static uint8_t mk[200000];
static size_t mk_n;

static void w8(uint32_t v) {
  mk[mk_n++] = (uint8_t)v;
}

static void w16(uint32_t v) {
  w8(v >> 8);
  w8(v);
}

static void w32(uint32_t v) {
  w16(v >> 16);
  w16(v);
}

static void wtext(const char *t) {
  while (*t)
    w8((uint8_t)*t++);
}

static size_t tag_at;

static void tag(const char *name, uint32_t head) {
  tag_at = mk_n;
  wtext(name);
  w32(head);
  w32(0);
}

static void tag_end(void) {
  const size_t n = mk_n;
  mk_n = tag_at + 8;
  w32((uint32_t)(n - tag_at));
  mk_n = n;
}

static void file_begin(void) {
  mk_n = 0;
  wtext("PMAI");
  w32(28);
  w32(0);
  for (int i = 0; i < 4; i++)
    w32(0);
}

static int file_end(const char *dir, const char *name, int analysis) {
  if (analysis) {
    const size_t n = mk_n;
    mk_n = 8;
    w32((uint32_t)n);
    mk_n = n;
  }
  char p[700];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE *f = fopen(p, "wb");
  if (!f || fwrite(mk, 1, mk_n, f) != mk_n || fclose(f)) {
    perror(p);
    return 1;
  }
  return 0;
}

static void wave_tag(const char *name, uint32_t head, uint32_t size, uint32_t n) {
  tag(name, head);
  w32(size);
  w32(n);
  while (mk_n < tag_at + head)
    w8(0);
  for (uint32_t i = 0; i < size * n; i++)
    w8((i / size * 37 + i % size * 11) % 128);
  tag_end();
}

static void cue_tag(int extended, int hot, int n) {
  tag(extended ? "PCO2" : "PCOB", extended ? 20 : 24);
  w32((uint32_t)hot);
  if (extended) {
    w16((uint32_t)n);
    w16(0);
  } else {
    w16(0);
    w16((uint32_t)n);
    w32(0xffffffff);
  }
  for (int i = 0; i < n; i++) {
    const uint32_t t = 1000 + 4000 * (uint32_t)i + 250 * (uint32_t)hot, loop = i % 3 == 1 ? t + 2000 : 0xffffffff;
    const uint32_t kind = i % 3 == 1 ? 2 : 1, letter = hot ? (uint32_t)i + 1 : 0;
    if (extended) {
      const char *c = i % 2 ? "a remark" : "";
      const uint32_t cl = *c ? 2 * (uint32_t)strlen(c) + 2 : 0;
      wtext("PCP2");
      w32(16);
      w32(88 + cl);
      w32(letter);
      w8(kind);
      w8(0);
      w16(1000);
      w32(t);
      w32(loop);
      w8(0);
      w8(1);
      w16(0);
      w32(0);
      w16(kind == 2 ? 4 : 0);
      w16(kind == 2 ? 1 : 0);
      w32(cl);
      for (const char *q = c; *q; q++)
        w16((uint8_t)*q);
      if (cl)
        w16(0);
      w8(hot ? 0x24 : 0);
      w8(hot ? 0xff : 0);
      w8(hot ? 0x8c : 0);
      w8(0);
      for (int k = 0; k < 10; k++)
        w32(0);
    } else {
      wtext("PCPT");
      w32(28);
      w32(56);
      w32(letter);
      w32(0);
      w32(0x10000);
      w16(0xffff);
      w16(0xffff);
      w8(kind);
      w8(0);
      w16(1000);
      w32(t);
      w32(loop);
      for (int k = 0; k < 4; k++)
        w32(0x01020304u * (uint32_t)k);
    }
  }
  tag_end();
}

static int make_files(const char *dir) {
  file_begin();
  tag("PPTH", 16);
  w32(18);
  {
    const char *t = "/x/y.mp3";
    for (const char *q = t; *q; q++)
      w16((uint8_t)*q);
    w16(0);
  }
  tag_end();
  tag("PVBR", 16);
  w32(0);
  for (uint32_t i = 0; i < 400; i++)
    w32(417 * i);
  w32(5292000);
  tag_end();
  tag("PQTZ", 24);
  w32(0);
  w32(0x80000);
  w32(256);
  for (uint32_t i = 0; i < 256; i++) {
    w16(i % 4 + 1);
    w16(12800 + i / 64);
    w32(100 + i * 60000 / 128);
  }
  tag_end();
  wave_tag("PWV3", 24, 1, 6000);
  cue_tag(0, 1, 5);
  cue_tag(0, 0, 6);
  cue_tag(1, 1, 5);
  cue_tag(1, 0, 6);
  tag("PSSI", 32);
  w32(24);
  w16(9);
  w16(1);
  for (int i = 0; i < 6; i++)
    w16(0);
  for (uint32_t i = 0; i < 9; i++) {
    w16(i + 1);
    w16(1 + 28 * i);
    w16(1 + i % 6);
    for (int k = 0; k < 9; k++)
      w16(0);
  }
  tag_end();
  wave_tag("PWV5", 24, 2, 6000);
  wave_tag("PWV4", 24, 6, 1200);
  int bad = file_end(dir, "made.EXT", 1);
  file_begin();
  tag("PPTH", 16);
  w32(2);
  w16(0);
  tag_end();
  wave_tag("PWV7", 24, 3, 6000);
  wave_tag("PWV6", 20, 3, 1200);
  tag("PWVC", 14);
  w16(0);
  w16(100);
  w16(98);
  w16(103);
  tag_end();
  bad |= file_end(dir, "made.2EX", 1);
  /* a picture of random coefficients: a table of 15 codes of 4 bits, its scan random bytes */
  mk_n = 0;
  rs = 7;
  w16(0xffd8);
  for (uint32_t t = 0; t < 2; t++) {
    w16(0xffdb);
    w16(67);
    w8(t);
    for (uint32_t i = 0; i < 64; i++)
      w8(3 + i / 4 + 5 * t);
  }
  w16(0xffc0);
  w16(17);
  w8(8);
  w16(240);
  w16(240);
  w8(3);
  for (uint32_t c = 0; c < 3; c++) {
    w8(c + 1);
    w8(c ? 0x11 : 0x22);
    w8(c > 0);
  }
  for (uint32_t t = 0; t < 2; t++) {
    static const uint8_t ac[15] = {0, 1, 2, 0, 0x11, 0, 1, 0x21, 0, 3, 0x12, 0, 0x31, 1, 0};
    w16(0xffc4);
    w16(34);
    w8(t << 4);
    for (int l = 1; l <= 16; l++)
      w8(l == 4 ? 15 : 0);
    for (uint32_t i = 0; i < 15; i++)
      w8(t ? ac[i] : i % 7);
  }
  w16(0xffda);
  w16(12);
  w8(3);
  for (uint32_t c = 0; c < 3; c++) {
    w8(c + 1);
    w8(0);
  }
  w8(0);
  w8(63);
  w8(0);
  for (int i = 0; i < 9000; i++) {
    const uint32_t v = rnd() & 0xff;
    w8(v);
    if (v == 0xff)
      w8(0);
  }
  w16(0xffd9);
  return bad | file_end(dir, "made.jpg", 0);
}

int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[1], "--make"))
    return make_files(argv[2]);
  long dump = -1;
  const char *dump_to = 0;
  int i = 1;
  if (i < argc && !strcmp(argv[i], "--each")) {
    each = 1;
    i++;
  }
  if (i + 2 < argc && !strcmp(argv[i], "--dump")) {
    dump = atol(argv[i + 1]);
    dump_to = argv[i + 2];
    i += 3;
  }
  if (i + 1 >= argc) {
    fprintf(stderr, "usage: readers_test [--each] [--dump K OUT] N FILE...\n");
    return 2;
  }
  uint32_t copies = (uint32_t)atol(argv[i++]);
  setvbuf(stdout, 0, _IOFBF, 1 << 16);
  mdj_fopen_hook = mem_open;
  const char *td = getenv("TMPDIR");
  snprintf(tmp_path, sizeof tmp_path, "%s/readers.XXXXXX", td && *td ? td : "/tmp");
  int fd = mkstemp(tmp_path);
  if (fd < 0) {
    perror(tmp_path);
    return 2;
  }
  close(fd);
  int bad = 0;
  for (; i < argc; i++) {
    int kind = kind_of(argv[i]);
    FILE *f = kind < 0 ? 0 : fopen(argv[i], "rb");
    if (!f) {
      fprintf(stderr, "%s: not read\n", argv[i]);
      bad = 1;
      continue;
    }
    fseeko(f, 0, SEEK_END);
    size_t n = (size_t)ftello(f);
    rewind(f);
    uint8_t *d = malloc(n ? n : 1), *m = malloc(n ? n : 1);
    if (fread(d, 1, n, f) != n) {
      fprintf(stderr, "%s: cut short\n", argv[i]);
      bad = 1;
    }
    fclose(f);
    find_spots(kind, d, n);
    uint64_t stream_at = 0;
    const uint64_t frames_at = flac_frames_at(d, n, &stream_at);
    const char *name = strrchr(argv[i], '/');
    name = name ? name + 1 : argv[i];
    uint64_t all = 0;
    unsigned out_n = 0;
    for (uint32_t k = 0; k <= (n ? copies : 0); k++) { /* 0: the file itself */
      size_t len = k ? damage(d, n, k, m) : n;
      if (dump >= 0) {
        if (k != (uint32_t)dump)
          continue;
        FILE *o = fopen(dump_to, "wb");
        if (!o || fwrite(k ? m : d, 1, len, o) != len || fclose(o)) {
          perror(dump_to);
          return 2;
        }
        break;
      }
      if (each)
        printf("%s#%u", name, k);
      const char *why = outside(kind, k ? m : d, len);
      if (k && !why && frames_at) {
        const int head = len < frames_at || memcmp(m, d, frames_at) != 0;
        uint64_t moved;
        if (len <= frames_at)
          why = "a FLAC cut off before its first frame";
        else if (len < n || memcmp(m + frames_at, d + frames_at, n - frames_at))
          why = "a FLAC damaged among its frames";
        else if (memcmp(m + stream_at, d + stream_at, 42))
          why = "a FLAC with a damaged STREAMINFO";
        else if (flac_frames_at(m, len, &moved) != frames_at)
          why = "a FLAC with a damaged length in front of its frames";
#ifdef MDJ_PARTS_H
        if (why)
          bad |= in_place(name, k, d, n, m, len, head);
#else
        (void)head;
#endif
      }
      whole_dg = 7;
      if (!why)
        read_it(kind, k ? m : d, len);
      else if (each)
        printf(" outside: %s", why);
      if (each)
        printf("\n");
      out_n += why != 0;
      if (!k && !each)
        printf("%s: whole %016llx", name, (unsigned long long)whole_dg);
      dg = all;
      dg_num((int64_t)whole_dg);
      all = dg;
    }
    if (dump < 0 && !each)
      printf(", with %u damaged copies %016llx (%u more of them outside)\n", copies - out_n, (unsigned long long)all,
             out_n);
    free(d);
    free(m);
  }
  remove(tmp_path);
  if (saves_wrong)
    printf("%d files: a cue save would write other bytes than the rewrite in memory\n", saves_wrong);
  return bad || saves_wrong;
}
