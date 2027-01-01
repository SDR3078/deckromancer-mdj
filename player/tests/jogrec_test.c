/* jogrec_test — the jog recorder (src/dj/mdj_jogrec.h; FINDINGS Addendum 78 §2; DECISIONS Q145). Its file is read back
 * here byte by byte, by a reader written from the format in mdj_jogrec.h's header comment, not from the writer's code.
 *   [1] a synthetic session round-trips exactly: 20,000 reads of random counts and touch levels with the deck's state
 *       changing now and then — every record comes back as it was given (its time from the first read's, the kind, the
 *       flags, the count, the value), the state only where it changed (since test player 6b the nudge's level too, bits
 *       5-6 of its flags), and the header's facts (the format, the unit type, the counts a turn, the direction, the
 *       platter, the period, t0)
 *   [2] the block stops cleanly when full: a block of 1,000 records fed 1,500 reads keeps the first 1,000 exactly,
 *       overwrites none, counts the 500 after it, records no state after it, and the file says it filled
 *   [3] nothing is written while the flag is absent: the main loop's step (mdj_jr_poll) with no flag, 50 times, reads
 *       fed meanwhile — no file, no block, nothing recorded; with the flag a recording starts (once), the flag gone
 *       writes the file once and unmaps the block, and no step after it writes again
 *   [4] the file is a regular file or nothing: a FIFO, a symbolic link and a folder in its place are refused, nothing
 *       written to them (and the FIFO's open does not block)
 *   usage: jogrec_test DIR   (a scratch folder for its files) */
#define _GNU_SOURCE
#include "dj/mdj_jogrec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "check.h"

static uint32_t rng = 777;

static uint32_t rnd(uint32_t n) {
  rng = rng * 1103515245u + 12345u;
  return (rng >> 8) % n;
}

static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* what the test fed, to compare */
typedef struct {
  uint32_t t;
  int kind, flags, jog;
  int32_t val;
} want_t;

static want_t W[25000];
static int nW;

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc((size_t)(*n > 0 ? *n : 1));
  if (fread(b, 1, (size_t)*n, f) != (size_t)*n) {
    free(b);
    b = 0;
  }
  fclose(f);
  return b;
}

/* the file against W: 1 when every record and the header match */
static int file_matches(const char *path, uint32_t n_want, uint32_t flags_want, uint32_t lost_want, int64_t t0,
                        char *why, size_t wn) {
  long n;
  uint8_t *b = slurp(path, &n);
  if (!b) {
    snprintf(why, wn, "no file");
    return 0;
  }
  int ok = 1;
  if (n < 64 || memcmp(b, "MDJJOGR1", 8) || le32(b + 8) != 64 || le32(b + 12) != 12) {
    snprintf(why, wn, "header");
    ok = 0;
  } else if (le32(b + 16) != n_want || n != 64 + 12 * (long)n_want) {
    snprintf(why, wn, "%u records, %ld bytes", le32(b + 16), n);
    ok = 0;
  } else if (le32(b + 20) != flags_want || le32(b + 24) != 0x0d || le32(b + 28) != 3840 ||
             (int32_t)le32(b + 32) != -1 || le32(b + 36) != 3333 || le32(b + 40) != 1000 || le32(b + 44) != lost_want ||
             (int64_t)((uint64_t)le32(b + 48) | (uint64_t)le32(b + 52) << 32) != t0 || le32(b + 56) || le32(b + 60)) {
    snprintf(why, wn, "header's facts");
    ok = 0;
  } else
    for (uint32_t i = 0; i < n_want; i++) {
      const uint8_t *r = b + 64 + 12 * (size_t)i;
      int jog = (int16_t)(uint16_t)(r[6] | r[7] << 8);
      if (le32(r) != W[i].t || r[4] != W[i].kind || r[5] != W[i].flags || jog != W[i].jog ||
          (int32_t)le32(r + 8) != W[i].val) {
        snprintf(why, wn, "record %u", i);
        ok = 0;
        break;
      }
    }
  free(b);
  return ok;
}

/* a session fed through the reader's side; what it should record kept in W, its times absolute in WT until the
 * session's t0 is known */
static int64_t WT[25000];

static void want(int64_t t, int kind, int flags, int jog, int32_t val) {
  if (nW < 25000) {
    WT[nW] = t;
    W[nW].kind = kind;
    W[nW].flags = flags;
    W[nW].jog = jog;
    W[nW].val = val;
    nW++;
  }
}

static void feed(mdj_jr_t *j, int reads, int64_t t) {
  int pl = 0, vi = 1, ld = 1, kl = 0, rv = 0, nl = 1, have = 0, lp = 0, lv = 0, ll = 0, lk = 0, lr = 0, ln = 0;
  int32_t tempo = 65536, lt = 0;
  for (int i = 0; i < reads; i++) {
    int64_t dt = 900 + rnd(400);
    t += dt;
    int jog = rnd(3) ? 0 : (int)rnd(41) - 20;
    if (!rnd(500))
      jog = rnd(2) ? 32767 : -32768;
    int touched = rnd(10) < 3;
    mdj_jr_read(j, t, jog, touched, dt);
    want(t, 0, (touched ? 1 : 0) | (jog ? 2 : 0), jog, (int32_t)dt);
    if (!rnd(200))
      pl = !pl;
    if (!rnd(700))
      vi = !vi;
    if (!rnd(300))
      tempo = 65536 + (int32_t)rnd(13108) - 6554;
    if (!rnd(900))
      kl = !kl;
    if (!rnd(1100))
      rv = !rv;
    if (!rnd(5000))
      ld = !ld;
    /* (the nudge's level, test player 6b) */
    if (!rnd(800))
      nl = 1 + (int)rnd(3);
    mdj_jr_state(j, t, ld, pl, vi, kl, rv, tempo, nl);
    int32_t v = ld ? tempo : 0;
    if (!have || pl != lp || vi != lv || ld != ll || kl != lk || rv != lr || v != lt || nl != ln) {
      want(t, 1, (pl ? 1 : 0) | (vi ? 2 : 0) | (ld ? 4 : 0) | (kl ? 8 : 0) | (rv ? 16 : 0) | (nl << 5), 0, v);
      have = 1;
      lp = pl;
      lv = vi;
      ll = ld;
      lk = kl;
      lr = rv;
      lt = v;
      ln = nl;
    }
  }
}

static void want_times(int64_t t0) {
  for (int i = 0; i < nW; i++)
    W[i].t = (uint32_t)(WT[i] - t0);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: jogrec_test DIR\n");
    return 2;
  }
  alarm(60); /* (a writer that blocked on [4]'s FIFO would hang the gate: SIGALRM ends it, a failure) */
  const char *dir = argv[1];
  char path[512], p2[512];
  printf("[1] a synthetic session round-trips exactly\n");
  {
    mdj_jr_t j;
    mdj_jr_rec_t *blk = mdj_jr_map(MDJ_JR_CAP);
    CHECK(blk != 0, "a block of %u records mapped (%u KiB)", MDJ_JR_CAP,
          (unsigned)(MDJ_JR_CAP * sizeof(mdj_jr_rec_t) / 1024));
    mdj_jr_begin(&j, blk, MDJ_JR_CAP, 0x0d, 3840, -1, 3333, 1000);
    nW = 0;
    rng = 1;
    feed(&j, 20000, 5000000000ll);
    want_times(WT[0]);
    CHECK(j.n == (uint32_t)nW && j.n_read == 20000 && j.t0 == WT[0],
          "the session: %d records (%u reads, %u of the deck's state when it changed), t0 the first read's", nW,
          j.n_read, j.n - j.n_read);
    snprintf(path, sizeof path, "%s/rt.bin", dir);
    unlink(path);
    mdj_jr_end(&j);
    long w = mdj_jr_write(&j, path);
    char why[96] = "";
    CHECK(w == 64 + 12L * nW && !j.full, "written: %ld bytes", w);
    CHECK(file_matches(path, (uint32_t)nW, 0, 0, j.t0, why, sizeof why),
          "read back byte by byte: every record and the header as given%s%s", why[0] ? ": " : "", why);
    mdj_jr_read(&j, 6000000000ll, 3, 1, 1000);
    CHECK(j.n == (uint32_t)nW, "stopped: a read after it is not recorded");
    mdj_jr_unmap(blk, MDJ_JR_CAP);
  }
  printf("[2] a full block stops cleanly\n");
  {
    mdj_jr_t j;
    mdj_jr_rec_t *blk = mdj_jr_map(1000);
    mdj_jr_begin(&j, blk, 1000, 0x0d, 3840, -1, 3333, 1000);
    nW = 0;
    rng = 5;
    int64_t t = 1000000;
    int ok_seq = 1;
    for (int i = 0; i < 1500; i++) {
      t += 1000;
      int jog = (i % 7) - 3;
      mdj_jr_read(&j, t, jog, i & 1, 1000);
      if (i < 1000) {
        W[nW].t = (uint32_t)(i * 1000);
        W[nW].kind = 0;
        W[nW].flags = (i & 1) | (jog ? 2 : 0);
        W[nW].jog = jog;
        W[nW].val = 1000;
        nW++;
      }
    }
    mdj_jr_state(&j, t, 1, 1, 1, 0, 0, 70000, 2); /* (a change after it filled: not recorded) */
    for (uint32_t i = 0; i < j.n; i++)
      if (blk[i].jog != W[i].jog || blk[i].t != W[i].t || blk[i].kind)
        ok_seq = 0;
    CHECK(
        j.n == 1000 && j.full && j.lost == 501 && ok_seq,
        "1,500 reads into 1,000: the first 1,000 kept exactly, none overwritten, the 500 after it and a state change counted (%u)",
        j.lost);
    snprintf(path, sizeof path, "%s/full.bin", dir);
    unlink(path);
    mdj_jr_end(&j);
    char why[96] = "";
    CHECK(mdj_jr_write(&j, path) == 64 + 12000 && file_matches(path, 1000, MDJ_JR_FULL, 501, j.t0, why, sizeof why),
          "the file: 1,000 records, its 'filled' flag and the count after it%s%s", why[0] ? ": " : "", why);
    mdj_jr_unmap(blk, 1000);
  }
  printf("[3] nothing is written while the flag is absent\n");
  {
    pthread_mutex_t mx;
    pthread_mutex_init(&mx, 0);
    mdj_jr_t j;
    memset(&j, 0, sizeof j);
    mdj_jr_poll_t p;
    memset(&p, 0, sizeof p);
    long w = -9;
    int r, starts = 0, writes = 0;
    struct stat st;
    snprintf(path, sizeof path, "%s/poll.bin", dir);
    unlink(path);
    for (int i = 0; i < 50; i++) {
      r = mdj_jr_poll(&j, &p, &mx, 0, path, 2000, 0x0d, 3840, -1, 3333, &w);
      mdj_jr_read(&j, 1000 + i, 5, 1, 1000);
      mdj_jr_state(&j, 1000 + i, 1, 1, 1, 0, 0, 65536, 1);
      if (r)
        writes++;
    }
    CHECK(writes == 0 && stat(path, &st) != 0 && !p.block && j.n == 0,
          "no flag, 50 steps of the main loop with reads between: no file, no block, nothing recorded");
    for (int i = 0; i < 30; i++) {
      r = mdj_jr_poll(&j, &p, &mx, 1, path, 2000, 0x0d, 3840, -1, 3333, &w);
      if (r == 1)
        starts++;
      mdj_jr_read(&j, 100000 + i * 1000, i % 3, 0, 1000);
      mdj_jr_state(&j, 100000 + i * 1000, 1, 1, 0, 0, 0, 65536, 1);
    }
    CHECK(starts == 1 && p.block && j.n == 31 && stat(path, &st) != 0,
          "the flag there: one recording started, its reads and the deck's state recorded (%u records), still no file",
          j.n);
    r = mdj_jr_poll(&j, &p, &mx, 0, path, 2000, 0x0d, 3840, -1, 3333, &w);
    CHECK(r == 2 && w == 64 + 12 * 31 && stat(path, &st) == 0 && st.st_size == w && !p.block && !j.rec,
          "the flag gone: the file written once (%ld bytes), the block unmapped", w);
    unlink(path);
    for (int i = 0; i < 20; i++) {
      r = mdj_jr_poll(&j, &p, &mx, 0, path, 2000, 0x0d, 3840, -1, 3333, &w);
      mdj_jr_read(&j, 200000 + i, 1, 0, 1000);
      if (r)
        writes++;
    }
    CHECK(writes == 0 && stat(path, &st) != 0,
          "no step after it writes again (the file removed, 20 more steps without the flag: none)");
  }
  printf("[4] a regular file or nothing\n");
  {
    mdj_jr_t j;
    memset(&j, 0, sizeof j);
    mdj_jr_rec_t one = {5, 0, 2, 7, 1000};
    j.rec = &one;
    j.n = 1;
    j.cap = 1;
    struct stat st;
    snprintf(path, sizeof path, "%s/fifo", dir);
    unlink(path);
    mkfifo(path, 0600);
    long w1 = mdj_jr_write(&j, path);
    int e1 = errno;
    snprintf(p2, sizeof p2, "%s/target", dir);
    unlink(p2);
    {
      FILE *f = fopen(p2, "wb");
      if (f)
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/link", dir);
    unlink(path);
    if (symlink(p2, path)) {
    }
    long w2 = mdj_jr_write(&j, path);
    stat(p2, &st);
    off_t tsz = st.st_size;
    snprintf(path, sizeof path, "%s/folder", dir);
    rmdir(path);
    mkdir(path, 0755);
    long w3 = mdj_jr_write(&j, path);
    CHECK(
        w1 < 0 && (e1 == ENXIO || e1 == EACCES) && w2 < 0 && tsz == 0 && w3 < 0,
        "a FIFO (no reader: refused without blocking), a symbolic link (its target left empty) and a folder: refused, nothing written");
    snprintf(path, sizeof path, "%s/plain.bin", dir);
    unlink(path);
    CHECK(mdj_jr_write(&j, path) == 76, "a plain file: written (76 bytes)");
  }
  return verdict();
}
