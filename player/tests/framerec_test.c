/* framerec_test — the per-frame record (test player 6f; src/dj/mdj_framerec.h; Sander's decisions of 2026-12-01,
 * DECISIONS Q200's first item and Q203; FINDINGS Addendum 85). No player: the recorder's own functions, as the main
 * loop calls them.
 *   [1] a synthetic session (12 s of frames, a far jump at 3 s under rule A with two slow frames, a far jump onto a
 *       copied pre-roll at 8 s under rule B, the once-a-second samples) written and read back: the header (its magic,
 *       sizes, records, unit type, t0) and every record's every field as put, the times made relative to the first
 *       record's; the file left in DIR (fr_synth.bin) for tools/mdj_framerec.py, whose summary verify.sh compares with
 *       tests/testdata/framerec_expected.txt; since test player 6f2 the frames' silent stop counts (three a frame while
 *       the platter coasts back) and the samples' 1 ms reader's and audio thread's own counts, flagged (the first
 *       sample without them, as a file of 6f's has it)
 *   [2] the ring: 3 records more than it holds, the newest kept, oldest first in the file, the overwritten counted and
 *       flagged
 *   [3] the flag (mdj_fr_poll): no flag, nothing mapped and nothing written; the flag, the ring mapped and recording;
 *       the flag gone, the file written once and the ring unmapped, and nothing written again while it stays gone
 *   [4] nothing is written to what is not a regular file: a FIFO (with no reader, and with one: its open then
 *       succeeds), a link (not followed), a folder and a character device (/dev/null: its open succeeds) at the path
 *       refuse the write
 *   usage: framerec_test DIR   (the same output in every build) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "dj/mdj_framerec.h"
#include "check.h"

static uint32_t le32(const uint8_t *p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc(*n > 0 ? (size_t)*n : 1);
  if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) {
    free(b);
    b = 0;
  }
  fclose(f);
  return b;
}

/* a record read back from the file's bytes */
static void unpack(const uint8_t *o, mdj_fr_rec_t *x) {
  memset(x, 0, sizeof *x);
  x->t = le32(o);
  x->kind = o[4];
  x->flags = o[5];
  x->rule = o[6];
  x->step = o[7];
  x->since = le32(o + 8);
  x->flip = le32(o + 12);
  x->ck[0] = le32(o + 16);
  x->ck[1] = le32(o + 20);
  x->ck[2] = le32(o + 24);
  x->steps = le16(o + 28);
  x->renders = le16(o + 30);
  x->dec_us = le32(o + 32);
  x->io_us = le32(o + 36);
  x->render_max_us = le32(o + 40);
  x->ahead_cs = le16(o + 44);
  x->behind_cs = le16(o + 46);
  x->underruns = le16(o + 48);
  x->recentres = le16(o + 50);
  x->jump = le32(o + 52);
  x->rate = (int32_t)le32(o + 56);
  x->copies = le16(o + 60);
  x->res = le16(o + 62);
}

static int same(const mdj_fr_rec_t *a, const mdj_fr_rec_t *b) {
  return a->t == b->t && a->kind == b->kind && a->flags == b->flags && a->rule == b->rule && a->step == b->step &&
         a->since == b->since && a->flip == b->flip && a->ck[0] == b->ck[0] && a->ck[1] == b->ck[1] &&
         a->ck[2] == b->ck[2] && a->steps == b->steps && a->renders == b->renders && a->dec_us == b->dec_us &&
         a->io_us == b->io_us && a->render_max_us == b->render_max_us && a->ahead_cs == b->ahead_cs &&
         a->behind_cs == b->behind_cs && a->underruns == b->underruns && a->recentres == b->recentres &&
         a->jump == b->jump && a->rate == b->rate && a->copies == b->copies && a->res == b->res;
}

#define T0 5000000000ll /* the monotonic clock at the first record, us */
static mdj_fr_rec_t want[2048];
static int nwant;

/* one frame at t_us, since us after the one before; what happened since that frame's flip derived from the gap: the
 * decoder urgent (its steps a back-fill, a step every 6 ms, three quarters of the time, a fifth of that reading the
 * stick) or not (a forward step every 20 ms), a render every 5.8 ms, the platter coasting back at 6x or playing at
 * 1x */
static void frame(mdj_fr_t *r, int64_t t_us, uint32_t since, int urg, int coast, char rule, uint8_t step, uint16_t ah,
                  uint16_t bh, uint16_t rec, uint32_t jump, uint16_t cop) {
  mdj_fr_rec_t x;
  memset(&x, 0, sizeof x);
  x.kind = MDJ_FR_FRAME;
  x.flags = (uint8_t)(MDJ_FR_DECK | MDJ_FR_PLAYING | MDJ_FR_FLIPPED | (urg ? MDJ_FR_URG0 | MDJ_FR_URG1 : 0) |
                      (coast ? MDJ_FR_COAST : 0));
  x.rule = (uint8_t)rule;
  x.step = step;
  x.since = since;
  x.flip = 5800 + since / 10;
  x.ck[0] = 2100;
  x.ck[1] = 3500;
  x.ck[2] = 5600 + since / 12;
  x.steps = (uint16_t)(urg ? 1 + since / 6000 : 1 + since / 20000);
  x.dec_us = urg ? since * 3 / 4 : since / 10;
  x.io_us = urg ? x.dec_us / 5 : 0;
  x.renders = (uint16_t)(since / 5800);
  x.render_max_us = coast ? 2600 : 900;
  x.ahead_cs = ah;
  x.behind_cs = bh;
  x.recentres = rec;
  x.jump = jump;
  x.rate = coast ? -6 * 65536 : 65536;
  x.copies = cop;
  /* (the window's underruns: two a frame while the platter coasts back, one at the far jump under B; the reader counts
   * them per rule: test player 6f's check, low 3) */
  x.underruns = (uint16_t)(coast ? 2 : rule == 'B' && step == 4 ? 1 : 0);
  /* (6f2: renders held by the silent stop) */
  x.res = (uint16_t)(coast ? 3 : 0);

  mdj_fr_put(r, T0 + t_us, &x);
  x.t = (uint32_t)t_us;
  want[nwant++] = x;
}

static void second(mdj_fr_t *r, int64_t t_us, int k) {
  mdj_fr_rec_t x;
  memset(&x, 0, sizeof x);
  x.kind = MDJ_FR_SECOND;
  x.since = 100u * k;
  x.flip = 400u * k;
  x.ck[0] = 230u * k;
  x.ck[1] = 50u * k;
  x.ck[2] = 900u * k;
  x.dec_us = 600u * k;
  if (k) {
    /* (the reader's thread started again at 10 s: its counts from 0) */
    uint32_t j = k < 10 ? (uint32_t)k : (uint32_t)k - 9u;
    /* (6f2: the reader's and the audio thread's counts so far, the reader busier from 3 to 5 s) */
    uint32_t v[6] = {30u * j, 1000u * j, 40u * j + 110u * (uint32_t)(k < 4 ? 0 : k > 9 ? 0 : k > 5 ? 2 : k - 3),
                     5u * k,  1700u * k, 80u * k};
    memcpy((uint8_t *)&x + 36, v, sizeof v);
    x.flags = 3;
  }
  mdj_fr_put(r, T0 + t_us, &x);
  x.t = (uint32_t)t_us;
  want[nwant++] = x;
}

/* the synthetic session, 12 s of frames 33.3 ms apart and a sample a second: under rule A a far jump at 3 s (the jump
 * counter and a re-centre in the frame after it; the decoder urgent 3.0-5.5 s), a frame 120 ms after the one before at
 * 3.5 s and one 230 ms after at 4.0 s (the platter coasting back 3.8-4.3 s), one 62 ms after at 6.2 s; from 7 s rule B,
 * at 8 s a far jump onto a hot cue whose pre-roll is copied */
static void session(mdj_fr_t *r) {
  int64_t t = 0, prev = -1, next_sec = 0;
  uint32_t jump = 4;
  uint16_t rec = 10, cop = 0;
  int k = 0;
  while (t < 12000000) {
    if (t >= next_sec) {
      second(r, t, k++);
      next_sec += 1000000;
    }
    uint8_t step = 1;
    if (t >= 3000000 && prev < 3000000) {
      jump = 5;
      rec = 11;
      step = 3;
    }
    if (t >= 8000000 && prev < 8000000) {
      jump = 6;
      rec = 12;
      cop = 1;
      step = 4;
    }
    int urg = t >= 3000000 && t < 5500000, coast = t >= 3800000 && t < 4300000;
    if (urg && step == 1)
      step = 2;
    uint16_t ah = 3900, bh = 2000;
    if (t >= 3000000 && t < 6000000) {
      ah = (uint16_t)(54 + (t - 3000000) / 10000);
      bh = (uint16_t)((t - 3000000) / 12000);
    }
    if (t >= 8000000 && t < 9000000) {
      ah = (uint16_t)(54 + (t - 8000000) / 5000);
      bh = 400;
    }
    frame(r, t, prev < 0 ? 0 : (uint32_t)(t - prev), urg, coast, t >= 7000000 ? 'B' : 'A', step, ah, bh, rec, jump,
          cop);
    prev = t;
    int64_t gap = 33333;
    if (t >= 3466000 && t < 3499400)
      gap = 120000;
    else if (t >= 3966000 && t < 3999400)
      gap = 230000;
    else if (t >= 6166000 && t < 6199400)
      gap = 62000;
    t += gap;
  }
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: framerec_test DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  char p[600], q[600];
  long n = 0;
  uint8_t *b;
  printf("[1] a synthetic session written and read back\n");
  {
    mdj_fr_t r;
    memset(&r, 0, sizeof r);
    snprintf(p, sizeof p, "%s/fr_synth.bin", argv[1]);
    unlink(p);
    long w = 0;
    int a = mdj_fr_poll(&r, 1, p, MDJ_FR_CAP, 0x0d, &w);
    nwant = 0;
    session(&r);
    int c = mdj_fr_poll(&r, 0, p, MDJ_FR_CAP, 0x0d, &w);
    int ok = a == 1 && c == 2 && w == MDJ_FR_HDR + (long)nwant * MDJ_FR_REC && (b = slurp(p, &n)) != 0, bad = 0;
    if (ok) {
      ok = n == w && !memcmp(b, MDJ_FR_MAGIC, 8) && le32(b + 8) == MDJ_FR_HDR && le32(b + 12) == MDJ_FR_REC &&
           le32(b + 16) == (uint32_t)nwant && le32(b + 20) == 0 && le32(b + 24) == 0 && le32(b + 28) == MDJ_FR_CAP &&
           le32(b + 32) == 0x0d && ((int64_t)le32(b + 40) | (int64_t)le32(b + 44) << 32) == T0;
      for (int i = 0; i < nwant && ok; i++) {
        mdj_fr_rec_t x;
        unpack(b + MDJ_FR_HDR + (size_t)i * MDJ_FR_REC, &x);
        if (!same(&x, &want[i]))
          bad++;
      }
      free(b);
    }
    CHECK(
        ok && !bad && nwant > 300,
        "%d records (frames and once-a-second samples) put while recording, the file %ld bytes: its header (MDJFRAM1, 64 and 64, %d records, unit type 0x0d, t0) and every field of every record as put, the times from the first record (%d differ)",
        nwant, w, nwant, bad);
  }
  printf("[2] the ring\n");
  {
    mdj_fr_t r;
    memset(&r, 0, sizeof r);
    snprintf(q, sizeof q, "%s/fr_ring.bin", argv[1]);
    uint32_t cap = 16;
    long w = 0;
    int okp = mdj_fr_poll(&r, 1, q, cap, 1, &w) == 1;
    for (uint32_t i = 0; i < cap + 3; i++) {
      mdj_fr_rec_t x;
      memset(&x, 0, sizeof x);
      x.kind = MDJ_FR_FRAME;
      x.steps = (uint16_t)i;
      mdj_fr_put(&r, T0 + (int64_t)i * 1000, &x);
    }
    mdj_fr_poll(&r, 0, q, cap, 1, &w);
    int ok = okp && (b = slurp(q, &n)) != 0 && n == MDJ_FR_HDR + (long)cap * MDJ_FR_REC;
    if (ok) {
      ok = le32(b + 16) == cap && le32(b + 20) == MDJ_FR_WRAPPED && le32(b + 24) == 3;
      for (uint32_t i = 0; i < cap && ok; i++) {
        mdj_fr_rec_t x;
        unpack(b + MDJ_FR_HDR + (size_t)i * MDJ_FR_REC, &x);
        if (x.steps != i + 3 || x.t != (i + 3) * 1000)
          ok = 0;
      }
      free(b);
    }
    unlink(q);
    CHECK(
        ok,
        "a ring of %u records given %u: the newest %u in the file, oldest first, their times from the first record put; 3 overwritten, counted and flagged",
        cap, cap + 3, cap);
  }
  printf("[3] the flag\n");
  {
    mdj_fr_t r;
    memset(&r, 0, sizeof r);
    snprintf(q, sizeof q, "%s/fr_flag.bin", argv[1]);
    unlink(q);
    long w = 0;
    struct stat st;
    int a = mdj_fr_poll(&r, 0, q, 64, 1, &w), noa = !r.rec && stat(q, &st) != 0;
    int s = mdj_fr_poll(&r, 1, q, 64, 1, &w), on = r.rec && r.on && r.cap == 64,
        again = mdj_fr_poll(&r, 1, q, 64, 1, &w);
    mdj_fr_rec_t x;
    memset(&x, 0, sizeof x);
    mdj_fr_put(&r, T0, &x);
    int e = mdj_fr_poll(&r, 0, q, 64, 1, &w),
        off = !r.rec && !r.on && stat(q, &st) == 0 && st.st_size == MDJ_FR_HDR + MDJ_FR_REC;
    unlink(q);
    int later = mdj_fr_poll(&r, 0, q, 64, 1, &w), none = stat(q, &st) != 0;
    mdj_fr_put(&r, T0, &x); /* (not recording: nothing, and no crash on the gone ring) */
    CHECK(
        !a && noa && s == 1 && on && !again && e == 2 && w == MDJ_FR_HDR + MDJ_FR_REC && off && !later && none,
        "no flag: nothing mapped, nothing written (%d); the flag: the ring mapped, recording (%d); still there: nothing more (%d); gone: the file written (%d, %ld bytes), the ring unmapped; gone still: nothing written again (%d)",
        a, s, again, e, w, later);
  }
  printf("[4] only a regular file is written\n");
  {
    int ok = 0, tot = 0;
    struct stat st;
    snprintf(q, sizeof q, "%s/fr_fifo", argv[1]);
    unlink(q);
    tot++;
    if (!mkfifo(q, 0600)) {
      mdj_fr_t r;
      memset(&r, 0, sizeof r);
      long w = 0;
      mdj_fr_poll(&r, 1, q, 8, 1, &w);
      int e = mdj_fr_poll(&r, 0, q, 8, 1, &w);
      ok += e == 2 && w < 0;
    }
    unlink(q);
    snprintf(p, sizeof p, "%s/fr_target", argv[1]);
    snprintf(q, sizeof q, "%s/fr_link", argv[1]);
    unlink(p);
    unlink(q);
    tot++;
    if (!symlink(p, q)) {
      mdj_fr_t r;
      memset(&r, 0, sizeof r);
      long w = 0;
      mdj_fr_poll(&r, 1, q, 8, 1, &w);
      int e = mdj_fr_poll(&r, 0, q, 8, 1, &w);
      ok += e == 2 && w < 0 && stat(p, &st) != 0;
    }
    unlink(q);
    snprintf(q, sizeof q, "%s/fr_dir", argv[1]);
    rmdir(q);
    tot++;
    if (!mkdir(q, 0700)) {
      mdj_fr_t r;
      memset(&r, 0, sizeof r);
      long w = 0;
      mdj_fr_poll(&r, 1, q, 8, 1, &w);
      int e = mdj_fr_poll(&r, 0, q, 8, 1, &w);
      ok += e == 2 && w < 0;
    }
    rmdir(q);
    /* a FIFO with a reader: its open succeeds, the type check refuses it */
    snprintf(q, sizeof q, "%s/fr_fifo2", argv[1]);
    unlink(q);
    tot++;
    if (!mkfifo(q, 0600)) {
      int rd = open(q, O_RDONLY | O_NONBLOCK);
      mdj_fr_t r;
      memset(&r, 0, sizeof r);
      long w = 0;
      mdj_fr_poll(&r, 1, q, 8, 1, &w);
      int e = mdj_fr_poll(&r, 0, q, 8, 1, &w);
      char c;
      ok += rd >= 0 && e == 2 && w < 0 && read(rd, &c, 1) <= 0;
      if (rd >= 0)
        close(rd);
    }
    unlink(q);
    /* a character device */
    tot++;
    {
      struct stat dn;
      mdj_fr_t r;
      memset(&r, 0, sizeof r);
      long w = 0;
      mdj_fr_poll(&r, 1, "/dev/null", 8, 1, &w);
      int e = mdj_fr_poll(&r, 0, "/dev/null", 8, 1, &w);
      ok += e == 2 && w < 0 && !stat("/dev/null", &dn) && S_ISCHR(dn.st_mode);
    }
    CHECK(
        ok == tot && tot == 5,
        "a FIFO (no reader), a link (its target not made), a folder, a FIFO with a reader and a character device (/dev/null) at the path: the write refused, -1 (%d of %d)",
        ok, tot);
  }
  return verdict();
}
