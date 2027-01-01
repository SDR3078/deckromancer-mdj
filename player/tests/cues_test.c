#define _GNU_SOURCE /* fopencookie, to make a settings stream that errors mid-read (the fifth review, player5-4) */
/* cues_test — cue/loop write-back (mdj_anlz_write.h + mdj_deck.h memory/export) against the real rekordbox exports.
 * usage: cues_test OUTDIR DAT EXT [DAT EXT ...] (pairs; first pair gets the deck round-trip). Rewritten copies land in
 * OUTDIR for an independent parser (pyrekordbox). Also the switches that turn write-back off (mdj_settings.h's parser,
 * MDJ_READONLY* through mdj_hatch.h's marker match). */
#include <stdio.h>
/* the recorder's, below: since release A64 the analysis files are read in mdj_parts.h, which these two bring in */
static FILE *rec_fopen(const char *p, const char *m);
#define fopen rec_fopen
#include "dj/mdj_deck.h"
#include "dj/mdj_anlz.h"
#undef fopen
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>

/* the recorder (Addendum 58 review findings F2, F3, F15): the write-back's headers, included below, make their open,
 * fopen, fsync, rename, close and remove calls through it. It logs each call with its path (an fd's path from its
 * open) and can fail the n-th fsync of a folder, or of a file, with EIO, as a stick pulled in the middle of a write
 * fails it. */
enum { R_OPEN = 1, R_FSYNC, R_RENAME, R_CLOSE, R_REMOVE };

typedef struct {
  int op, fd, ret, dir;
  char a[320], b[320];
} rec_ev_t;

static rec_ev_t rec_ev[512];
static int rec_n, rec_on, rec_fail_dir = -1, rec_dirs, rec_fail_file = -1, rec_files, rec_fail_from = -1;
static char rec_fdp[256][320];

static void rec_add(int op, int fd, int ret, int dir, const char *a, const char *b) {
  if (!rec_on || rec_n >= 512)
    return;
  rec_ev_t *e = &rec_ev[rec_n++];
  e->op = op;
  e->fd = fd;
  e->ret = ret;
  e->dir = dir;
  snprintf(e->a, sizeof e->a, "%s", a ? a : "");
  snprintf(e->b, sizeof e->b, "%s", b ? b : "");
}

static const char *rec_path(int fd) {
  return fd >= 0 && fd < 256 ? rec_fdp[fd] : "?";
}

static int rec_open(const char *p, int fl, ...) {
  int fd = open(p, fl, 0644);
  if (fd >= 0 && fd < 256)
    snprintf(rec_fdp[fd], sizeof rec_fdp[fd], "%s", p);
  rec_add(R_OPEN, fd, fd, 0, p, (fl & O_ACCMODE) == O_RDONLY ? "r" : "w");
  return fd;
}

/* the next fopen may be made to fail (open error, not ENOENT: the fifth review's player5-2) or, on glibc, to return a
 * stream that yields "zoom=2\n" and then errors (a mid-read EIO on a dying stick: player5-4, pinning
 * mdj_settings_load's post-loop ferror, which player4-2 added). musl's fopencookie behaves differently under qemu, so
 * the cookie case is glibc-only. */
static int rec_fopen_eio;
#if defined(__GLIBC__)
/* a readable prefix (a "zoom=2" line, or rec_cookie_txt's, then blank lines) up to byte 400, then EIO: the header read
 * (256 B) and the line loop both see valid bytes, and the error falls in the loop, past where the header looked — so
 * only the post-loop ferror catches it. */
static int rec_fopen_cookie;
static long rec_cookie_off;
static const char *rec_cookie_txt = "zoom=2\n";

static ssize_t rec_cookie_rd(void *c, char *b, size_t n) {
  (void)c;
  if (rec_cookie_off >= 400) {
    errno = EIO;
    return -1;
  }
  size_t i = 0;
  for (; i < n && rec_cookie_off < 400; i++, rec_cookie_off++) {
    long o = rec_cookie_off;
    b[i] = o < (long)strlen(rec_cookie_txt) ? rec_cookie_txt[o] : '\n';
  }
  return (ssize_t)i;
}

static int rec_cookie_seek(void *c, off_t *off, int w) {
  (void)c;
  rec_cookie_off = w == SEEK_SET ? *off : w == SEEK_CUR ? rec_cookie_off + *off : rec_cookie_off;
  *off = rec_cookie_off;
  return 0;
}
#endif
static FILE *rec_fopen(const char *p, const char *m) {
  if (rec_fopen_eio) {
    rec_fopen_eio = 0;
    errno = EIO;
    rec_add(R_OPEN, -1, -1, 0, p, "r");
    return 0;
  }
#if defined(__GLIBC__)
  if (rec_fopen_cookie) {
    rec_fopen_cookie = 0;
    rec_cookie_off = 0;
    cookie_io_functions_t io = {rec_cookie_rd, 0, rec_cookie_seek, 0};
    rec_add(R_OPEN, -1, -1, 0, p, "r");
    return fopencookie(0, "r", io);
  }
#endif
  FILE *f = fopen(p, m);
  int fd = f ? fileno(f) : -1;
  if (fd >= 0 && fd < 256)
    snprintf(rec_fdp[fd], sizeof rec_fdp[fd], "%s", p);
  rec_add(R_OPEN, fd, fd, 0, p, m[0] == 'r' && !strchr(m, '+') ? "r" : "w");
  return f;
}

static int rec_fsync(int fd) {
  struct stat st;
  int dir = fstat(fd, &st) == 0 && S_ISDIR(st.st_mode);
  if (rec_on && dir) {
    int k = rec_dirs++;
    if (k == rec_fail_dir || (rec_fail_from >= 0 && k >= rec_fail_from)) {
      rec_add(R_FSYNC, fd, -1, 1, rec_path(fd), 0);
      errno = EIO;
      return -1;
    }
  }
  if (rec_on && !dir && rec_files++ == rec_fail_file) {
    rec_add(R_FSYNC, fd, -1, 0, rec_path(fd), 0);
    errno = EIO;
    return -1;
  }
  int r = fsync(fd);
  rec_add(R_FSYNC, fd, r, dir, rec_path(fd), 0);
  return r;
}

static int rec_rename(const char *a, const char *b) {
  int r = rename(a, b);
  rec_add(R_RENAME, -1, r, 0, a, b);
  return r;
}

static int rec_close(int fd) {
  rec_add(R_CLOSE, fd, 0, 0, rec_path(fd), 0);
  return close(fd);
}

static int rec_remove(const char *p) {
  int r = remove(p);
  rec_add(R_REMOVE, -1, r, 0, p, 0);
  return r;
}

#define open   rec_open
#define fopen  rec_fopen
#define fsync  rec_fsync
#define rename rec_rename
#define close  rec_close
#define remove rec_remove
/* readdir can fail part-way with EIO (a bad root cluster on a dying stick): mdj_dir_readonly must then read the root as
 * read-only */
static int rec_readdir_fail;

static struct dirent *rec_readdir(DIR *d) {
  if (rec_readdir_fail) {
    errno = EIO;
    return 0;
  }
  return readdir(d);
}

#define readdir rec_readdir
#include "dj/mdj_anlz_write.h"
#include "only_tests.h"
#include "cdj_cues.h"
#include "dj/mdj_settings.h"
#include "common/mdj_hatch.h"

/* (release A64) the writer's lengths have 64 bits (mdj_parts.h's rule); this file's own slurp and its prints keep
 * theirs in a long. Only the types differ */
static uint8_t *t_rewrite(const uint8_t *d, long n, const mdj_cues_t *C, int is_ext, long *out) {
  uint64_t k = (uint64_t)*out;
  uint8_t *o = mdj_anlz_rewrite_cues(d, (uint64_t)n, C, is_ext, &k);
  *out = (long)k;
  return o;
}

/* (and a save opens its files and reads them piece by piece, where it held them in memory: the bytes as opened for a
 * write come from that file here, and a pair is written from the files at its paths, as the player does it) */
static int t_read_for_write(const char *path, uint64_t fp, uint64_t alt, uint8_t **dp, long *np) {
  mdj_anlz_from_t from;
  uint64_t is = 0;
  *dp = 0;
  *np = 0;
  int r = mdj_anlz_open_for_write(path, fp, alt, &from, &is);
  if (r)
    return r;
  *dp = (uint8_t *)malloc((size_t)from.n);
  *np = (long)from.n;
  if (!*dp || !mdj_file_at(from.f, 0) || fread(*dp, 1, (size_t)from.n, from.f) != from.n ||
      mdj_anlz_fp(*dp, from.n) != is)
    r = -1;
  mdj_anlz_close_from(&from);
  return r;
}

static mdj_anlz_from_t t_from(const uint8_t *d, long n) {
  mdj_anlz_from_t from = {d, 0, d ? (uint64_t)n : 0};
  return from;
}

static int t_write_pair(mdj_anlz_file_t F[2], uint8_t *const d[2], const long n[2], const mdj_cues_t *C,
                        const char *tmpdir, int res[2], int *err) {
  mdj_anlz_from_t from[2];
  uint64_t was[2] = {0, 0};
  for (int k = 0; k < 2; k++) {
    from[k] = t_from(d[k], n[k]);
    if (!d[k])
      continue;
    was[k] = mdj_anlz_fp(d[k], (uint64_t)n[k]);
    FILE *f = (fopen)(F[k].path, "rb");
    if (f) {
      from[k].mem = 0;
      from[k].f = f;
    }
  }
  return mdj_anlz_write_pair(F, from, was, C, tmpdir, res, err);
}

static int t_write_cues(const char *path, const uint8_t *d, long n, const mdj_cues_t *C, int is_ext, const char *tmpdir,
                        uint64_t *fp) {
  mdj_anlz_from_t from = t_from(d, n);
  return mdj_anlz_write_cues(path, &from, C, is_ext, tmpdir, fp);
}

static int t_stage_cues(const char *tmp, const uint8_t *d, long n, const mdj_cues_t *C, int is_ext, uint64_t *fp) {
  mdj_anlz_from_t from = t_from(d, n);
  return mdj_anlz_stage_cues(tmp, &from, C, is_ext, fp);
}

static void t_unsure(mdj_anlz_file_t *F, const uint8_t *d, long n) {
  mdj_anlz_unsure(F, mdj_anlz_fp(d, (uint64_t)n));
}

#define mdj_anlz_rewrite_cues   t_rewrite
#define mdj_anlz_read_for_write t_read_for_write
#define mdj_anlz_write_pair     t_write_pair
#define mdj_anlz_write_cues     t_write_cues
#define mdj_anlz_stage_cues     t_stage_cues
#define mdj_anlz_unsure         t_unsure
#define abe32                   mdj_be32
#define cbe16                   mdj_be16
#undef open
#undef fopen
#undef fsync
#undef rename
#undef close
#undef remove
#include "check.h"

static void rec_start(int fail_dir) {
  rec_n = 0;
  rec_dirs = 0;
  rec_fail_dir = fail_dir;
  rec_files = 0;
  rec_fail_file = -1;
  rec_fail_from = -1;
  rec_on = 1;
}

/* the first recorded event at or after `from` of kind op whose path is a (NULL: any) and, for a rename, whose target is
 * b; -1 if none */
static int rec_find(int from, int op, const char *a, const char *b) {
  for (int i = from >= 0 ? from : 0; i < rec_n; i++) {
    const rec_ev_t *e = &rec_ev[i];
    if (e->op == op && (!a || !strcmp(e->a, a)) && (!b || !strcmp(e->b, b)))
      return i;
  }
  return -1;
}

static int rec_find_fd(int from, int op, int fd) {
  for (int i = from >= 0 ? from : 0; i < rec_n; i++)
    if (rec_ev[i].op == op && rec_ev[i].fd == fd)
      return i;
  return -1;
}

static void dir_of(const char *p, char *d, size_t cap) {
  snprintf(d, cap, "%s", p);
  char *s = strrchr(d, '/');
  if (s)
    *s = 0;
}

/* the replace of `path` by `tmp` in the recorded calls, in mdj_replace's order (mdj_fsync.h): the old file opened
 * before the rename and held across it; after it, tmp's folder fsync'd, then path opened again and fsync'd (the new
 * entry), then the old file closed, then path's folder fsync'd. 1 = so. */
static int rec_replace_ok(const char *tmp, const char *path) {
  char dt[320], dp[320];
  dir_of(tmp, dt, sizeof dt);
  dir_of(path, dp, sizeof dp);
  int ren = rec_find(0, R_RENAME, tmp, path);
  if (ren < 0 || rec_ev[ren].ret != 0)
    return 0;
  int old = -1;
  for (int i = 0; i < ren; i++)
    if (rec_ev[i].op == R_OPEN && !strcmp(rec_ev[i].a, path) && rec_ev[i].fd >= 0 && !strcmp(rec_ev[i].b, "r")) {
      int c = rec_find_fd(i + 1, R_CLOSE, rec_ev[i].fd);
      if (c < 0 || c > ren)
        old = i;
    }
  if (old < 0)
    return 0;
  int ofd = rec_ev[old].fd, cls = rec_find_fd(ren, R_CLOSE, ofd);
  int dfs = -1;
  for (int i = ren + 1; i < rec_n && dfs < 0; i++)
    if (rec_ev[i].op == R_FSYNC && rec_ev[i].dir && !strcmp(rec_ev[i].a, dt))
      dfs = i;
  int nop = rec_find(dfs, R_OPEN, path, 0), nfs = nop < 0 ? -1 : rec_find_fd(nop + 1, R_FSYNC, rec_ev[nop].fd);
  int tfs = -1;
  for (int i = cls + 1; cls >= 0 && i < rec_n && tfs < 0; i++)
    if (rec_ev[i].op == R_FSYNC && rec_ev[i].dir && !strcmp(rec_ev[i].a, dp))
      tfs = i;
  return dfs > ren && nop > dfs && nfs > nop && cls > nfs && tfs > cls && rec_ev[dfs].ret == 0 && rec_ev[nfs].ret == 0;
}

/* the first fsync of a folder, at or after `from`, of the folder `dir` (NULL: any) whose result was `ret` (9: any); -1
 * if none */
static int rec_find_dirsync(int from, const char *dir, int ret) {
  for (int i = from >= 0 ? from : 0; i < rec_n; i++) {
    const rec_ev_t *e = &rec_ev[i];
    if (e->op == R_FSYNC && e->dir && (ret == 9 || e->ret == ret) && (!dir || !strcmp(e->a, dir)))
      return i;
  }
  return -1;
}

/* the open for reading of `path` that is still open (not closed) at the end of the record: the held old file; -1 if
 * none */
static int rec_held_open(const char *path) {
  for (int i = 0; i < rec_n; i++)
    if (rec_ev[i].op == R_OPEN && !strcmp(rec_ev[i].a, path) && rec_ev[i].fd >= 0 && !strcmp(rec_ev[i].b, "r") &&
        rec_find_fd(i + 1, R_CLOSE, rec_ev[i].fd) < 0 && rec_find_fd(i + 1, R_OPEN, rec_ev[i].fd) < 0)
      return i; /* (a number that is given out again was closed, by fclose, which is not recorded) */
  return -1;
}

/* tmp written (opened for writing) and fsync'd before event `before` */
static int rec_staged_before(const char *tmp, int before) {
  int w = -1;
  for (int i = 0; i < before; i++)
    if (rec_ev[i].op == R_OPEN && !strcmp(rec_ev[i].a, tmp) && !strcmp(rec_ev[i].b, "w"))
      w = i;
  return w >= 0 && rec_find_fd(w + 1, R_FSYNC, rec_ev[w].fd) > w && rec_find_fd(w + 1, R_FSYNC, rec_ev[w].fd) < before;
}

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n > 0 ? *n : 1);
  if (!d || fread(d, 1, *n, f) != (size_t)*n) {
    fclose(f);
    free(d);
    return 0;
  }
  fclose(f);
  return d;
}

static int write_file(const char *p, const uint8_t *d, long n) {
  FILE *f = fopen(p, "wb");
  if (!f)
    return -1;
  int ok = fwrite(d, 1, n, f) == (size_t)n;
  return fclose(f) == 0 && ok ? 0 : -1;
}

static int cue_eq(const mdj_cue_t *a, const mdj_cue_t *b) {
  return a->hot == b->hot && a->type == b->type && a->time_ms == b->time_ms && a->loop_ms == b->loop_ms &&
         a->has_rgb == b->has_rgb && a->r == b->r && a->g == b->g && a->b == b->b && a->color_code == b->color_code &&
         a->color_id == b->color_id && a->loop_beats == b->loop_beats && a->loop_den == b->loop_den &&
         !strcmp(a->comment, b->comment);
}

static int cues_eq(const mdj_cues_t *A, const mdj_cues_t *B) {
  if (A->n != B->n)
    return 0;
  for (int i = 0; i < A->n; i++)
    if (!cue_eq(&A->c[i], &B->c[i]))
      return 0;
  return 1;
}

/* the bytes of the PCOB/PCO2 run only */
static long cue_run(const uint8_t *d, long n, long *start) {
  uint32_t off = abe32(d + 4);
  long s = -1, e = -1;
  while (off + 12 <= (uint32_t)n) {
    uint32_t l = abe32(d + off + 8);
    if (l < 12 || off + l > (uint32_t)n)
      break;
    if (!memcmp(d + off, "PCOB", 4) || !memcmp(d + off, "PCO2", 4)) {
      if (s < 0)
        s = off;
      e = off + l;
    }
    off += l;
  }
  *start = s;
  return s < 0 ? 0 : e - s;
}

/* the hot-cue cue tag (its header + entries) of a file: PCOB type 1 in a .DAT, PCO2 type 1 in a .EXT (the .EXT's PCOBs
 * are empty); pointer and *len, or NULL. Used by the stick-7 order check: the hot cues of an unchanged deck come back
 * byte for byte, in order */
static const uint8_t *hot_tag(const uint8_t *d, long n, int is_ext, long *len) {
  uint32_t off = abe32(d + 4);
  const char *want = is_ext ? "PCO2" : "PCOB";
  while (off + 12 <= (uint32_t)n) {
    uint32_t l = abe32(d + off + 8);
    if (l < 12 || off + l > (uint32_t)n)
      break;
    if (!memcmp(d + off, want, 4) && abe32(d + off + 0x0c) == 1) {
      *len = (long)l;
      return d + off;
    }
    off += l;
  }
  return 0;
}

static void load_pair(const char *dat, const char *ext, mdj_cues_t *C, mdj_grid_t *g) {
  long n;
  uint8_t *d;
  memset(C, 0, sizeof *C);
  if (g) {
    g->b = 0;
    g->n = 0;
  }
  if ((d = slurp(ext, &n))) {
    mdj_cues_load(C, d, n);
    free(d);
  }
  if ((d = slurp(dat, &n))) {
    if (g)
      mdj_grid_load(g, d, n, 44100);
    mdj_cues_load(C, d, n);
    free(d);
  }
}

static int find_entry(const mdj_cues_t *C, uint8_t hot, uint8_t type, uint32_t t, uint32_t l) {
  for (int i = 0; i < C->n; i++) {
    const mdj_cue_t *c = &C->c[i];
    if (c->hot == hot && c->type == type && c->time_ms == t && c->loop_ms == l)
      return i;
  }
  return -1;
}

/* the first PCP2 entry of the PCO2 tag of type type_hot, or NULL */
static const uint8_t *first_pcp2(const uint8_t *d, long n, uint32_t type_hot) {
  uint32_t off = abe32(d + 4);
  while (off + 12 <= (uint32_t)n) {
    uint32_t h = abe32(d + off + 4), l = abe32(d + off + 8);
    if (l < 12 || off + l > (uint32_t)n)
      break;
    if (!memcmp(d + off, "PCO2", 4) && abe32(d + off + 0x0c) == type_hot && cbe16(d + off + 0x10) > 0 && h + 0x2c <= l)
      return d + off + h;
    off += l;
  }
  return 0;
}

/* the hot cues of `orig` and `nmem` memory cues every 2 s from `t0` ms (at most MDJ_CUES_MAX entries) */
static void memcue_list(mdj_cues_t *C, const mdj_cues_t *orig, int nmem, uint32_t t0) {
  memset(C, 0, sizeof *C);
  for (int i = 0; i < orig->n && C->n < MDJ_CUES_MAX; i++)
    if (orig->c[i].hot)
      C->c[C->n++] = orig->c[i];
  for (int i = 0; i < nmem && C->n < MDJ_CUES_MAX; i++) {
    mdj_cue_t *c = &C->c[C->n++];
    memset(c, 0, sizeof *c);
    c->type = 1;
    c->time_ms = t0 + 2000 * (uint32_t)i;
  }
}

/* a minimal ANLZ file in f: PMAI (28 B) and one cue tag (PCOB: a 24-byte header; PCO2: 20; hl: another length) of type
 * `type` and count cnt, its entries the n bytes at e. Returns the file's length. */
static long one_tag(uint8_t *f, const char *tag, uint32_t type, uint32_t cnt, const uint8_t *e, uint32_t n,
                    uint32_t hl) {
  int ob = !memcmp(tag, "PCOB", 4);
  if (!hl)
    hl = ob ? 24 : 20;
  memset(f, 0, 0x1c + hl + n);
  memcpy(f, "PMAI", 4);
  mdj_put_be32(f + 4, 0x1c);
  uint8_t *t = f + 0x1c;
  memcpy(t, tag, 4);
  mdj_put_be32(t + 4, hl);
  mdj_put_be32(t + 8, hl + n);
  mdj_put_be32(t + 0x0c, type);
  if (ob) {
    if (hl >= 0x14)
      mdj_put_be16(t + 0x12, (uint16_t)cnt);
    if (hl >= 0x18)
      mdj_put_be32(t + 0x14, 0xffffffffu);
  } else if (hl >= 0x12)
    mdj_put_be16(t + 0x10, (uint16_t)cnt);
  memcpy(t + hl, e, n);
  long len = 0x1c + hl + n;
  mdj_put_be32(f + 8, (uint32_t)len);
  return len;
}

/* the reader's odd count for the file f; *lost_odd: mdj_deck_cues_lost's part that is not a limit, *lost: its total */
static int odd_of(const uint8_t *f, long n, int *lost, int *lost_odd) {
  mdj_cues_t C;
  memset(&C, 0, sizeof C);
  mdj_cues_load(&C, f, n);
  *lost = mdj_deck_cues_lost(&C, 44100, lost_odd);
  return C.odd;
}

/* how many entries of B equal the entry c (every field the files carry) */
static int count_eq(const mdj_cues_t *B, const mdj_cue_t *c) {
  int k = 0;
  for (int i = 0; i < B->n; i++)
    k += cue_eq(&B->c[i], c);
  return k;
}

/* are the n bytes that were saved the file's own, but for the word @0x0c in its head? A save makes that 0, as a CDJ
 * does (Addendum 109) */
static int same_as_saved(const uint8_t *file, const uint8_t *saved, long n) {
  return n >= 16 && !memcmp(file, saved, 12) && !abe32(saved + 12) && !memcmp(file + 16, saved + 16, (size_t)n - 16);
}

/* write the n bytes at b to p, then load p into S as it stands, with no defaults first: the player loads every stick's
 * settings into one struct (app_stick.h), so two calls are two sticks in one power-on, or one stick edited on a PC (the
 * seventh review's stick-3) */
static int load_buf(mdj_settings_t *S, const char *p, const char *b, long n) {
  return write_file(p, (const uint8_t *)b, n) == 0 ? mdj_settings_load(S, p) : -9;
}

static int load_txt(mdj_settings_t *S, const char *p, const char *t) {
  return load_buf(S, p, t, (long)strlen(t));
}

/* a test line's text up to its first '\n', a byte outside printable ASCII as \xNN (the gate greps this output); one use
 * per printf */
static const char *esc_line(const char *s) {
  static char o[256];
  size_t k = 0;
  for (; *s && *s != '\n' && k + 5 < sizeof o; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 0x20 && c < 0x7f)
      o[k++] = (char)c;
    else
      k += (size_t)snprintf(o + k, sizeof o - k, "\\x%02x", c);
  }
  o[k] = 0;
  return o;
}

/* the same for a whole test file's text, each '\n' as \n (a case of more than one line); one use per printf */
static const char *esc_text(const char *s) {
  static char o[320];
  size_t k = 0;
  for (; *s && k + 5 < sizeof o; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '\n') {
      o[k++] = '\\';
      o[k++] = 'n';
    } else if (c >= 0x20 && c < 0x7f)
      o[k++] = (char)c;
    else
      k += (size_t)snprintf(o + k, sizeof o - k, "\\x%02x", c);
  }
  o[k] = 0;
  return o;
}

/* load_buf in a child whose stderr (the player's log) is captured in slog; the struct and the load's result come back
 * through a pipe. A load that does not return (a crash, a sanitizer report) has its log printed on the test's stderr
 * and the test stops, as ladder_test's run_logged does, so that nothing it says is lost to the capture */
static char slog[16384];

static int load_logged(mdj_settings_t *S, const char *p, const char *b, long n) {
  char lp[720];
  snprintf(lp, sizeof lp, "%s.log", p);
  if (write_file(p, (const uint8_t *)b, n) != 0)
    return -9;

  struct {
    mdj_settings_t s;
    int r;
  } x;

  memset(&x, 0, sizeof x);
  int pf[2];
  if (pipe(pf) != 0) {
    perror("pipe");
    exit(99);
  }
  fflush(stdout);
  fflush(stderr);
  pid_t pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(99);
  }
  if (pid == 0) {
    close(pf[0]);
    int fd = open(lp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
      dup2(fd, 2);
      close(fd);
    }
    x.s = *S;
    x.r = mdj_settings_load(&x.s, p);
    fflush(stderr);
    _exit(write(pf[1], &x, sizeof x) == (ssize_t)sizeof x ? 0 : 97);
  }
  close(pf[1]);
  ssize_t got = read(pf[0], &x, sizeof x);
  close(pf[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  FILE *f = fopen(lp, "r");
  size_t gl = f ? fread(slog, 1, sizeof slog - 1, f) : 0;
  if (f)
    fclose(f);
  slog[gl] = 0;
  unlink(lp);
  if (got != (ssize_t)sizeof x || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
    fprintf(stderr, "cues_test: mdj_settings_load did not return (wait status 0x%x); its log:\n%s\n", (unsigned)st,
            slog);
    exit(98);
  }
  *S = x.s;
  return x.r;
}

/* in the captured log: how often s occurs (s ending in '\n': the lines that end so), and its lines */
static int slog_count(const char *s) {
  int k = 0;
  for (const char *c = slog; (c = strstr(c, s)); c++)
    k++;
  return k;
}

static int slog_lines(void) {
  int k = 0;
  for (const char *c = slog; *c; c++)
    k += *c == '\n';
  return k;
}

/* ---- the points that a CDJ saves (FINDINGS Addendum 109) ---- */
enum { CDJ_BEATS = 120, CDJ_FILE = 8192 };

/* a track's two files */
typedef struct {
  uint8_t d[2][CDJ_FILE];
  long n[2];
} pair_t;

/* a tag that stands somewhere else in an analysis file: `head` bytes of header, then `len` of what it is about */
static uint8_t *other_tag(uint8_t *p, const char *name, uint32_t head, uint32_t len) {
  memset(p, 0, head);
  memcpy(p, name, 4);
  mdj_put_be32(p + 4, head);
  mdj_put_be32(p + 8, head + len);
  memset(p + head, 0x5a, len);
  return p + head + len;
}

/* the analysis file of a track of 122 BPM with these cue tags: its beat grid before them, a waveform behind them, and
 * the word @0x0c in its head. Its length */
static long file_around(uint8_t *f, int word, const uint8_t *cues, size_t len) {
  uint8_t *grid = f + 0x1c, *p = other_tag(grid, "PQTZ", 24, 8 * CDJ_BEATS), *wave;
  mdj_put_be32(grid + 0x10, 0x80000);
  mdj_put_be32(grid + 0x14, CDJ_BEATS);
  for (uint32_t i = 0; i < CDJ_BEATS; i++) {
    mdj_put_be16(grid + 24 + 8 * i, i % 4 + 1);
    mdj_put_be16(grid + 26 + 8 * i, 12200);
    mdj_put_be32(grid + 28 + 8 * i, 210 + i * 60000 / 122);
  }
  memcpy(p, cues, len);
  wave = p + len;
  p = other_tag(wave, "PWAV", 20, 100);
  mdj_put_be32(wave + 0x0c, 100);
  mdj_put_be32(wave + 0x10, 0x10000);
  memset(f, 0, 0x1c);
  memcpy(f, "PMAI", 4);
  mdj_put_be32(f + 4, 0x1c);
  mdj_put_be32(f + 8, (uint32_t)(p - f));
  mdj_put_be32(f + 0x0c, (uint32_t)word);
  mdj_put_be32(f + 0x10, 0x10000);
  mdj_put_be32(f + 0x14, 0x10000);
  return p - f;
}

/* the two files as they were after this step on the CDJ (cdj_cues.h) */
static void cdj_pair(pair_t *f, int step) {
  uint8_t cues[4096];
  for (int k = 0; k < 2; k++) {
    size_t digits = 0;
    memset(cues, 0, sizeof cues);
    for (const char *h = k ? CDJ_FILES[step].ext : CDJ_FILES[step].dat; *h; h++)
      if (*h != ' ') {
        const uint8_t v = (uint8_t)(*h <= '9' ? *h - '0' : *h - 'a' + 10);
        cues[digits / 2] |= digits & 1 ? v : (uint8_t)(v << 4);
        digits++;
      }
    f->n[k] = file_around(f->d[k], CDJ_FILES[step].word[k], cues, digits / 2);
  }
}

/* what was on the stack is no zero: a byte that is not set shows */
__attribute__((noinline)) static void smear(void) {
  volatile uint8_t b[40000];
  for (size_t i = 0; i < sizeof b; i++)
    b[i] = 0xa5;
}

static int pairs_eq(const pair_t *a, const pair_t *b) {
  int same = 1;
  for (int k = 0; k < 2; k++)
    same = same && a->n[k] == b->n[k] && !memcmp(a->d[k], b->d[k], (size_t)a->n[k]);
  return same;
}

/* the pair's cue points in C, read as the player reads them. Would it write into this pair (as app_ld_analysis asks)?
 * A track without an .EXT has n[1] 0 */
static int pair_writable(const pair_t *f, mdj_cues_t *C) {
  memset(C, 0, sizeof *C);
  int ok = 1;
  for (int k = 1; k >= 0; k--) {
    smear();
    if (f->n[k])
      mdj_cues_load(C, f->d[k], (uint64_t)f->n[k]);
  }
  int old[2] = {0, 0};
  for (int k = 0; k < 2; k++)
    if (f->n[k]) {
      old[k] = mdj_anlz_changes(f->d[k], (uint64_t)f->n[k], C, mdj_file_which(k, f->n[1] != 0, old[0]));
      ok = ok && mdj_anlz_whole(f->d[k], (uint64_t)f->n[k]) && old[k] != 1;
    }
  return ok && !mdj_deck_cues_lost(C, 44100, 0);
}

/* ... and which of its lists does the player put right at the load, without a key? MDJ_OLD_*, a bit for each */
static int pair_heals(const pair_t *f) {
  mdj_cues_t C;
  int old[2] = {0, 0};
  if (!pair_writable(f, &C))
    return 0;
  for (int k = 0; k < 2; k++)
    if (f->n[k])
      old[k] = mdj_anlz_changes(f->d[k], (uint64_t)f->n[k], &C, mdj_file_which(k, f->n[1] != 0, old[0]));
  return mdj_anlz_heals(old, (uint64_t)f->n[1]);
}

/* the pair with the list C, saved as the player saves it: through the two files in this folder. ext 0: the .EXT is let
 * be, as where old memory points are put right */
static int pair_put(pair_t *f, const mdj_cues_t *C, const char *folder, int ext) {
  mdj_anlz_file_t F[2];
  uint8_t *d[2] = {f->d[0], f->n[1] && ext ? f->d[1] : 0};
  int res[2], err = 0;
  memset(F, 0, sizeof F);
  for (int k = 0; k < 2 && f->n[k]; k++) {
    snprintf(F[k].path, sizeof F[k].path, "%.400s/cdj.%s", folder, k ? "EXT" : "DAT");
    if (write_file(F[k].path, f->d[k], f->n[k]))
      return 0;
  }
  smear();
  int ok = !mdj_anlz_write_pair(F, d, f->n, C, 0, res, &err);
  for (int k = 0; k < 2 && f->n[k]; k++) {
    long n = 0;
    uint8_t *y = slurp(F[k].path, &n);
    ok = ok && y && n <= CDJ_FILE;
    if (ok)
      memcpy(f->d[k], y, (size_t)n);
    f->n[k] = n;
    free(y);
  }
  return ok;
}

static int pair_saved(pair_t *f, const mdj_cues_t *C, const char *folder) {
  return pair_put(f, C, folder, 1);
}

/* a deck with the pair's grid and with the points of the list */
static mdj_deck_t *pair_deck(const pair_t *f, const mdj_cues_t *C) {
  mdj_grid_t g = {0};
  mdj_grid_load(&g, f->d[0], (uint64_t)f->n[0], 44100);
  mdj_deck_t *dk = calloc(1, sizeof *dk);
  mdj_deck_init(dk, NULL, 44100 * 90, 44100, g);
  mdj_deck_load_cues(dk, C);
  dk->quantize = 0;
  return dk;
}

static void pair_deck_free(mdj_deck_t *dk) {
  free(dk->grid.b);
  mdj_deck_free(dk);
  free(dk);
}

/* a hot cue on this button at this time: the list to be saved */
static void hot_stored(const pair_t *f, const mdj_cues_t *C, int button, uint32_t ms, mdj_cues_t *E) {
  mdj_deck_t *dk = pair_deck(f, C);
  mdj_deck_seek(dk, mdj_ms2f(dk, ms));
  mdj_hot_press(dk, button, 0);
  mdj_deck_export_cues(dk, C, E);
  pair_deck_free(dk);
}

/* the cue tag of this name and type in file k of the pair: its place, or -1 */
static long tag_at(const pair_t *f, int k, const char *name, uint32_t type) {
  const uint8_t *d = f->d[k];
  for (long at = abe32(d + 4); at + 12 <= f->n[k]; at += abe32(d + at + 8))
    if (!memcmp(d + at, name, 4) && abe32(d + at + 0x0c) == type)
      return at;
  return -1;
}

/* the memory points of the .DAT (k 0) or the .EXT (1), and all that stands behind them: the same in both pairs? */
static int points_eq(const pair_t *a, const pair_t *b, int k) {
  const long x = tag_at(a, k, k ? "PCO2" : "PCOB", 0), y = tag_at(b, k, k ? "PCO2" : "PCOB", 0);
  return x >= 0 && y >= 0 && a->n[k] - x == b->n[k] - y && !memcmp(a->d[k] + x, b->d[k] + y, (size_t)(a->n[k] - x));
}

/* the same entries in both .EXT's lists of memory points, in whatever order */
static int same_entries(const pair_t *a, const pair_t *b) {
  const long x = tag_at(a, 1, "PCO2", 0), y = tag_at(b, 1, "PCO2", 0);
  const uint8_t *t = a->d[1] + x, *u = b->d[1] + y;
  if (x < 0 || y < 0 || memcmp(t, u, 20))
    return 0;
  const uint32_t len = abe32(t + 8);
  uint32_t found = 0;
  for (uint32_t i = 20; i < len; i += abe32(t + i + 8))
    for (uint32_t j = 20; j < len; j += abe32(u + j + 8))
      if (abe32(t + i + 8) == abe32(u + j + 8) && !memcmp(t + i, u + j, abe32(t + i + 8))) {
        found += abe32(t + i + 8);
        break;
      }
  return found == len - 20;
}

static void cdj_steps(const char *folder) {
  static pair_t f, want;
  mdj_cues_t C, E;
  /* what it left can be written back, and comes back as it was */
  static const int points[CDJ_STEPS] = {0, 1,  3,  4, 5, 6, 5, 1, 0, 1, 2, 6,  7,  5,  8,
                                        7, 11, 12, 6, 7, 7, 6, 8, 8, 8, 7, 13, 13, 13, 13};
  int right = 0;
  for (int s = 0; s < CDJ_STEPS; s++) {
    cdj_pair(&f, s);
    cdj_pair(&want, s);
    for (int k = 0; k < 2; k++)
      mdj_put_be32(want.d[k] + 0x0c, 0);
    int ok = pair_writable(&f, &C) && C.n == points[s];
    if (s < CDJ_OLD) /* (the others began as lists of ours from before release A65) */
      ok = ok && pair_saved(&f, &C, folder) && pairs_eq(&f, &want);
    /* the lists that a CDJ does not read, or not all of, and those alone, are put right at the load: the memory points
     * in the .DAT, and the .EXT is let be; hot cues D to H in both files. Then they are right */
    ok = ok && pair_heals(&f) == ((s >= CDJ_OLD && (s < CDJ_OLD_EIGHT || s >= CDJ_REFUSED) ? MDJ_OLD_POINTS : 0) |
                                  (s >= CDJ_OLD_EIGHT ? MDJ_OLD_D_H : 0) | (s == CDJ_REFUSED_GONE ? MDJ_OLD_HOT : 0));
    ok = ok && pair_put(&f, &C, folder, s >= CDJ_OLD_EIGHT) && !pair_heals(&f);
    if (!ok)
      printf("    step %d: %d points, lost %d, odd %d\n", s, C.n, C.lost, C.odd);
    right += ok;
  }
  CHECK(
      right == CDJ_STEPS,
      "after each of %d steps on the CDJ the player takes the two files for good ones, though their lists stand in two orders, and all but twelve come back byte for byte, with the word in their heads that the CDJ leaves; those twelve alone, lists of ours from before release A65, are put right at the load, and only once (%d)",
      CDJ_STEPS, right);

  /* the same step done on the deck gives the CDJ's very next files */
  static const struct {
    int from, to;
    uint32_t cue[2], loop[2], gone; /* in ms: the memory cues saved, the memory loop, the point deleted */
    const char *what;
    int hot_gone; /* the hot cue deleted: 1 to 8 */
  } S[] = {
      {CDJ_NONE, CDJ_ONE, {10020}, {0}, 0, "the first memory cue"},
      {CDJ_ONE, CDJ_THREE, {14014, 18014}, {0}, 0, "two more"},
      {CDJ_THREE, CDJ_LOOP, {0}, {16984, 18952}, 0, "a memory loop between them"},
      {CDJ_HOT_LOOP, CDJ_DELETED, {0}, {0}, 14014, "one of four deleted, beside its hot cues"},
      {CDJ_OTHER_ONE, CDJ_OTHER_NONE, {0}, {0}, 9007, "the only one deleted"},
      {CDJ_ACTIVE, CDJ_BESIDE, {9020}, {0}, 0, "a cue beside an ACTIVE LOOP in rekordbox's way"},
      {CDJ_OURS, CDJ_OURS_BESIDE, {57474}, {0}, 0, "a cue beside four points that this player had saved"},
      {CDJ_EIGHT, CDJ_EIGHT_LESS, {0}, {0}, 0, "hot cue D deleted out of all eight", 4},
      {CDJ_EIGHT_CUES, CDJ_EIGHT_BESIDE, {59867}, {0}, 0, "a cue beside eight hot cues and three points of ours"},
  };

  for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) {
    cdj_pair(&f, S[i].from);
    cdj_pair(&want, S[i].to);
    const int good = pair_writable(&f, &C);
    mdj_deck_t *dk = pair_deck(&f, &C);
    for (int k = 0; k < 2 && S[i].cue[k]; k++) {
      dk->cue = mdj_ms2f(dk, S[i].cue[k]);
      mdj_mem_store(dk);
    }
    if (S[i].loop[0]) {
      mdj_loop_set(dk, mdj_ms2f(dk, S[i].loop[0]), mdj_ms2f(dk, S[i].loop[1]));
      dk->loop_active = 1;
      mdj_mem_store(dk);
    }
    if (S[i].gone) {
      mdj_deck_seek(dk, mdj_ms2f(dk, S[i].gone));
      mdj_mem_delete(dk);
    }
    if (S[i].hot_gone)
      mdj_hot_press(dk, S[i].hot_gone - 1, 1);
    mdj_deck_export_cues(dk, &C, &E);
    int same = good && pair_saved(&f, &E, folder);
    /* (a CDJ puts the whole .EXT list in the order of time as it saves; the player lets it stand) */
    if (S[i].from == CDJ_OURS)
      same = same && points_eq(&f, &want, 0) && same_entries(&f, &want) && !abe32(f.d[1] + 0x0c);
    else
      same = same && pairs_eq(&f, &want);
    CHECK(same, "%s: MEMORY or DELETE on the deck makes the CDJ's own two files%s", S[i].what,
          S[i].from == CDJ_OURS ? ", but for the order in the .EXT" : ", byte for byte");
    /* (and the next save finds its own points in them) */
    want = f;
    mdj_deck_export_cues(dk, &E, &C);
    CHECK(pair_saved(&f, &C, folder) && pairs_eq(&f, &want), "... and once more without a change: the same");
    pair_deck_free(dk);
  }

  /* a hot cue stored beside the CDJ's: rekordbox's entry, with its colour, and the memory points stay */
  cdj_pair(&f, CDJ_LOOP);
  cdj_pair(&want, CDJ_LOOP);
  pair_writable(&f, &C);
  hot_stored(&f, &C, 0, 22563, &E);
  int same = pair_saved(&f, &E, folder) && f.n[0] == want.n[0] + 56 && f.n[1] == want.n[1] + 88 &&
             points_eq(&f, &want, 0) && points_eq(&f, &want, 1);
  static const uint8_t HOT[80] = {'P', 'C', 'O',  'B',  0, 0,  0,    24,   0,    0,    0,    80,   0,
                                  0,   0,   1,    0,    0, 0,  1,    0xff, 0xff, 0xff, 0xff, 'P',  'C',
                                  'P', 'T', 0,    0,    0, 28, 0,    0,    0,    56,   0,    0,    0,
                                  1,   0,   0,    0,    0, 0,  1,    0,    0,    0xff, 0xff, 0xff, 0xff,
                                  1,   0,   0x03, 0xe8, 0, 0,  0x58, 0x23, 0xff, 0xff, 0xff, 0xff};
  same = same && !memcmp(f.d[0] + tag_at(&f, 0, "PCOB", 1), HOT, sizeof HOT);
  CHECK(
      same && pair_writable(&f, &C) && C.n == 5,
      "a hot cue stored beside them: rekordbox's entry, without a link, and the memory points and all behind them stay byte for byte");

  /* what a CDJ's entry has no place for: a new memory point with it gets rekordbox's in the .EXT */
  mdj_cue_t *more = &C.c[C.n++];
  same = 1;
  for (int way = 0; way < 4; way++) {
    memset(more, 0, sizeof *more);
    more->type = 1;
    more->time_ms = 12000;
    if (way == 0)
      more->comment[0] = 'x';
    if (way == 1)
      more->color_code = 7;
    if (way == 2)
      more->has_rgb = more->b = 9;
    if (way == 3) /* (this it has) */
      more->color_id = 3;
    more->has_rgb = way == 2;
    cdj_pair(&f, CDJ_LOOP);
    same = same && pair_saved(&f, &C, folder) && pair_writable(&f, &E) && E.n == C.n;
    const int j = find_entry(&E, 0, 1, 12000, 0);
    same = same && j >= 0 && cue_eq(&E.c[j], more) &&
           abe32(first_pcp2(f.d[1], f.n[1], 0) + 44 + 8) == (way == 0   ? 92
                                                             : way == 3 ? 44
                                                                        : 88);
  }
  CHECK(same,
        "a new memory point with a name, a colour's number or a colour keeps it; one without has a CDJ's 44 bytes");
}

/* a cue tag into p: its head's last word `last` (a PCOB's), and `count` entries, `len` bytes. Its length */
static size_t cue_tag(uint8_t *p, const char *name, uint32_t type, uint32_t count, uint32_t last, const uint8_t *e,
                      size_t len) {
  const int old = !memcmp(name, "PCOB", 4);
  uint8_t *end = other_tag(p, name, old ? 24 : 20, (uint32_t)len);
  mdj_put_be32(p + 0x0c, type);
  mdj_put_be16(p + (old ? 0x12 : 0x10), count);
  if (old)
    mdj_put_be32(p + 0x14, last);
  memcpy(end - len, e, len);
  return (size_t)(end - p);
}

/* has the list B all that A has, each as often, and no more? */
static int same_points(const mdj_cues_t *A, const mdj_cues_t *B) {
  int same = A->n == B->n, active = 0;
  for (int i = 0; same && i < A->n; i++) {
    same = count_eq(A, &A->c[i]) == count_eq(B, &A->c[i]);
    active += mdj_cue_active(&A->c[i]) - mdj_cue_active(&B->c[i]);
  }
  return same && !active;
}

/* the files of a track on which this player saved these points up to release A64: rekordbox's entries, all the hot cues
 * in the .DAT, the memory points in the order in which they were saved, and no links */
static void old_pair(pair_t *f, const mdj_cues_t *C) {
  uint8_t cues[4096], e[2048];
  for (int k = 0; k < 2; k++) {
    size_t n = 0;
    for (int list = 0; list < (k ? 4 : 2); list++) {
      const int ext = list > 1, hot = !(list & 1);
      uint32_t count = 0;
      size_t el = 0;
      for (int i = 0; i < C->n; i++)
        if (ext == k && !C->c[i].hot == !hot) {
          el += ext ? mdj_pcp2_put(e + el, &C->c[i], 0) : mdj_pcpt_put(e + el, &C->c[i], 0, MDJ_NO_LINKS);
          count++;
        }
      n += cue_tag(cues + n, ext ? "PCO2" : "PCOB", (uint32_t)hot, count, MDJ_NO_LINKS, e, el);
    }
    f->n[k] = file_around(f->d[k], 1, cues, n);
  }
}

/* are the memory points of the pair's .DAT so many, and linked as a CDJ links them? */
static int linked(const pair_t *f, int points) {
  const long at = tag_at(f, 0, "PCOB", 0);
  const uint8_t *t = f->d[0] + at;
  int ok = at >= 0 && abe32(t + 8) == (uint32_t)(24 + 56 * points) && cbe16(t + 0x12) == points &&
           abe32(t + 0x14) == (uint32_t)points - 1;
  for (int i = 0; ok && i < points; i++)
    ok = cbe16(t + 24 + 56 * i + 0x18) == (i ? i - 1 : 0xffff) &&
         cbe16(t + 24 + 56 * i + 0x1a) == (i + 1 < points ? i + 1 : 0xffff);
  return ok;
}

/* ... and the links taken out, as this player wrote the list up to release A64 */
static void unlink_points(pair_t *f) {
  uint8_t *t = f->d[0] + tag_at(f, 0, "PCOB", 0);
  mdj_put_be32(t + 0x14, MDJ_NO_LINKS);
  for (int i = 0; i < cbe16(t + 0x12); i++)
    mdj_put_be32(t + 24 + 56 * i + 0x18, MDJ_NO_LINKS);
}

/* the pair rewritten with this list, in memory: 1 when that went */
static int pair_rewritten(const pair_t *f, const mdj_cues_t *C, pair_t *to) {
  int ok = 1;
  for (int k = 0; k < 2; k++) {
    long n = 0;
    uint8_t *o = mdj_anlz_rewrite_cues(f->d[k], f->n[k], C, k, &n);
    ok = ok && o && n <= CDJ_FILE;
    if (ok)
      memcpy(to->d[k], o, (size_t)n);
    to->n[k] = n;
    free(o);
  }
  return ok;
}

/* the .DAT alone made anew, as the player does it at the load for old memory points: are all the points of the list in
 * the pair then, and linked, and is all else of its bytes as it was? */
static int points_alone(const pair_t *f, const mdj_cues_t *C) {
  static pair_t g;
  mdj_cues_t R;
  int points = 0;
  long n = 0;
  uint8_t *o = mdj_anlz_rewrite_cues(f->d[0], f->n[0], C, MDJ_FILE_DAT_POINTS, &n);
  g = *f;
  if (!o || n > CDJ_FILE) {
    free(o);
    return 0;
  }
  memcpy(g.d[0], o, (size_t)n);
  g.n[0] = n;
  free(o);
  for (int i = 0; i < C->n; i++)
    points += !C->c[i].hot;
  /* (up to the list of the memory points, but for the length in the head; and behind it. The hot cues are others only
   * in a .DAT that a CDJ refuses, and then they are the .EXT's: pair_writable sees to that) */
  const long was = tag_at(f, 0, "PCOB", 0), is = tag_at(&g, 0, "PCOB", 0), end = was + abe32(f->d[0] + was + 8);
  const int newer = mdj_anlz_changes(f->d[0], (uint64_t)f->n[0], C, MDJ_FILE_DAT) & MDJ_OLD_HOT;
  const long front = newer ? tag_at(f, 0, "PCOB", 1) : was;
  const int same = (newer || was == is) && !memcmp(f->d[0], g.d[0], 8) &&
                   !memcmp(f->d[0] + 12, g.d[0] + 12, (size_t)front - 12) &&
                   f->n[0] - end == n - is - 24 - 56 * points &&
                   !memcmp(f->d[0] + end, g.d[0] + is + 24 + 56 * points, (size_t)(f->n[0] - end));
  return same && linked(&g, points) && pair_writable(&g, &R) && same_points(C, &R) &&
         !(pair_heals(&g) & MDJ_OLD_POINTS);
}

/* what a CDJ does when a cue is saved at this time on a track whose .DAT names `count` points of its own and more
 * behind them: its entry before its others, over what stood there; the tag longer by one entry of zeros; and in the
 * .EXT by its time, the whole list in that order */
static void cdj_saves_over(pair_t *f, uint32_t ms, int count) {
  static uint8_t run[4096], list[4096];
  const mdj_cue_t c = {.type = 1, .time_ms = ms};
  const long at = tag_at(f, 0, "PCOB", 1), mem = tag_at(f, 0, "PCOB", 0) - at, ext = tag_at(f, 1, "PCOB", 1);
  size_t len = (size_t)(tag_at(f, 0, "PWAV", 100) - at);
  memset(run, 0, sizeof run);
  memcpy(run, f->d[0] + at, len);
  uint8_t *t = run + mem, *e = t + 24;
  memmove(e + 56, e, (size_t)count * 56);
  mdj_pcpt_put(e, &c, 1, 0);
  for (uint32_t i = 0; i <= (uint32_t)count; i++)
    mdj_put_be32(e + 56 * i + 0x18, mdj_pcpt_links(i, (uint32_t)count + 1));
  len += 56;
  mdj_put_be32(t + 8, abe32(t + 8) + 56);
  mdj_put_be16(t + 0x12, (uint32_t)count + 1);
  mdj_put_be32(t + 0x14, (uint32_t)count);
  f->n[0] = file_around(f->d[0], 0, run, len);
  len = (size_t)(tag_at(f, 1, "PWAV", 100) - ext);
  memcpy(run, f->d[1] + ext, len);
  t = run + (tag_at(f, 1, "PCO2", 0) - ext);
  memcpy(list, t + 20, abe32(t + 8) - 20);
  size_t had = abe32(t + 8) - 20, out = 20;
  had += mdj_pcp2_put(list + had, &c, 1);
  for (uint32_t last = 0, more = 1;
       more;) { /* (the earliest that is not there yet, the first of them if they are alike) */
    uint32_t best = 0xffffffffu;
    more = 0;
    for (size_t i = 0; i < had; i += abe32(list + i + 8))
      if (abe32(list + i + 0x14) >= last && abe32(list + i + 0x14) < best) {
        best = abe32(list + i + 0x14);
        more = 1;
      }
    for (size_t i = 0; more && i < had; i += abe32(list + i + 8))
      if (abe32(list + i + 0x14) == best) {
        memcpy(t + out, list + i, abe32(list + i + 8));
        out += abe32(list + i + 8);
      }
    last = best + 1;
  }
  mdj_put_be32(t + 8, (uint32_t)out);
  mdj_put_be16(t + 0x10, cbe16(t + 0x10) + 1u);
  f->n[1] = file_around(f->d[1], 0, run, (size_t)(t - run) + out);
}

/* ... and when one of the points that it names is deleted: those behind it move up, the tag is an entry shorter at its
 * end, and the .EXT's list has it no more */
static void cdj_deletes(pair_t *f, int its) {
  static uint8_t run[4096];
  const long at = tag_at(f, 0, "PCOB", 1), mem = tag_at(f, 0, "PCOB", 0) - at, ext = tag_at(f, 1, "PCOB", 1);
  size_t len = (size_t)(tag_at(f, 0, "PWAV", 100) - at);
  memcpy(run, f->d[0] + at, len);
  uint8_t *t = run + mem, *e = t + 24;
  const uint32_t left = cbe16(t + 0x12) - 1u, ms = abe32(e + 56 * its + 0x20);
  memmove(e + 56 * its, e + 56 * (its + 1), (left - (uint32_t)its) * 56);
  for (uint32_t i = 0; i < left; i++)
    mdj_put_be32(e + 56 * i + 0x18, mdj_pcpt_links(i, left));
  mdj_put_be32(t + 8, abe32(t + 8) - 56);
  mdj_put_be16(t + 0x12, left);
  mdj_put_be32(t + 0x14, left - 1);
  f->n[0] = file_around(f->d[0], 0, run, len - 56);
  len = (size_t)(tag_at(f, 1, "PWAV", 100) - ext);
  memcpy(run, f->d[1] + ext, len);
  t = run + (tag_at(f, 1, "PCO2", 0) - ext);
  uint32_t k = 20;
  while (abe32(t + k + 8) != 44 || abe32(t + k + 0x14) != ms)
    k += abe32(t + k + 8);
  memmove(t + k, t + k + 44, (size_t)(run + len - t) - k - 44);
  mdj_put_be32(t + 8, abe32(t + 8) - 44);
  mdj_put_be16(t + 0x10, cbe16(t + 0x10) - 1u);
  f->n[1] = file_around(f->d[1], 0, run, len - 44);
}

/* does the imitation make the CDJ's own files: this step out of that one, by a cue saved at `ms`, or by the deletion of
 * the point `its`? */
static int imitates(int from, int to, uint32_t ms, int its) {
  static pair_t f, want;
  cdj_pair(&f, from);
  cdj_pair(&want, to);
  if (ms)
    cdj_saves_over(&f, ms, 0);
  else
    cdj_deletes(&f, its);
  return pairs_eq(&f, &want);
}

/* a DJ who saves and deletes on the CDJ, at random, on a track with 1 to 5 points that this player saved without links:
 * after each step they are all there beside his own, and in the .DAT again after a save. How many steps it was not so;
 * *steps: of how many */
static int at_random(const mdj_cues_t *ours, int *steps) {
  static pair_t f, saved;
  mdj_cues_t C, R;
  uint32_t dice = 7;
  int wrong = 0;
  *steps = 0;
  for (int walk = 0; walk < 300; walk++) {
    mdj_cues_t P = *ours;
    P.n = 1 + walk % 5;
    old_pair(&f, &P);
    uint32_t its[8];
    int count = 0, most = 0;
    for (int step = 0; step < 8; step++) {
      dice = dice * 1103515245u + 12345u;
      if (count && dice >> 30) {
        const int k = (int)((dice >> 16 & 255) % (uint32_t)count);
        cdj_deletes(&f, k);
        memmove(its + k, its + k + 1, (size_t)(count - k - 1) * sizeof *its);
        count--;
      } else {
        const uint32_t ms = 1007 + 10 * (dice >> 16 & 2047);
        cdj_saves_over(&f, ms, count);
        memmove(its + 1, its, (size_t)count * sizeof *its);
        its[0] = ms;
        most = ++count > most ? count : most;
      }
      int ok = pair_writable(&f, &C) && C.n == P.n + count, active = 0;
      for (int i = 0; ok && i < P.n; i++)
        ok = find_entry(&C, 0, P.c[i].type, P.c[i].time_ms, P.c[i].loop_ms) >= 0;
      for (int i = 0; ok && i < count; i++)
        ok = find_entry(&C, 0, 1, its[i], 0) >= 0;
      for (int i = 0; i < C.n; i++)
        active += mdj_cue_active(&C.c[i]);
      /* (the ACTIVE one, our third, is one as long as the CDJ has not saved over its entry) */
      ok = ok && active == (P.n > 2 && most < 3) && pair_rewritten(&f, &C, &saved) && linked(&saved, C.n) &&
           points_eq(&saved, &f, 1) && pair_writable(&saved, &R) && same_points(&C, &R) && points_alone(&f, &C);
      wrong += !ok;
      ++*steps;
    }
  }
  return wrong;
}

static void old_lists(const char *folder) {
  static pair_t f, was;
  static const mdj_cues_t POINTS = {
      .n = 4,
      .c = {{.type = 2, .time_ms = 9000, .loop_ms = 11000, .loop_beats = 4, .loop_den = 1},
            {.type = 1, .time_ms = 5000, .comment = "Vocal"},
            {.type = 2, .status = 4, .time_ms = 700, .loop_ms = 900},
            {.type = 1, .time_ms = 1000, .color_id = 3}}};
  mdj_cues_t C, E;
  for (int points = 1; points <= 4; points += 3) {
    mdj_cues_t P = POINTS;
    P.n = points;
    old_pair(&f, &P);
    was = f;
    const int taken = pair_writable(&f, &C) && C.n == points;
    hot_stored(&f, &C, 0, 25000, &E);
    int ok = taken && pair_saved(&f, &E, folder) && linked(&f, points);
    unlink_points(&f);
    CHECK(
        ok && points_eq(&f, &was, 0) && points_eq(&f, &was, 1),
        "%d memory point(s) as this player wrote them up to release A64, without links: taken, and a hot cue stored on the deck links them; no other byte of them moves, in either file",
        points);
  }

  /* a pair without any cue tag gets a run of them at its end, or behind its last tag here */
  uint8_t none[1] = {0};
  for (int k = 0; k < 2; k++)
    f.n[k] = file_around(f.d[k], 1, none, 0);
  was = f;
  mdj_cues_t first_ones = {
      .n = 3, .c = {{.hot = 2, .type = 1, .time_ms = 3000}, {.type = 1, .time_ms = 900}, {.type = 1, .time_ms = 1900}}};
  int run = pair_writable(&f, &C) && !C.n && pair_saved(&f, &first_ones, folder) && pair_writable(&f, &C) && C.n == 3 &&
            linked(&f, 2);
  for (int k = 0; k < 2; k++)
    run = run && !memcmp(f.d[k] + 0x1c, was.d[k] + 0x1c, (size_t)was.n[k] - 0x1c) && !abe32(f.d[k] + 0x0c);
  CHECK(run,
        "a pair without any cue tag: the three first points come behind its tags, linked, and the rest of it stays");
  /* ... and a .DAT alone: its points have no name and no colour */
  mdj_cues_t D;
  memset(&D, 0, sizeof D);
  smear();
  mdj_cues_load(&D, f.d[0], (uint64_t)f.n[0]);
  int bare = D.n == 3;
  for (int i = 0; i < D.n; i++)
    bare =
        bare && !D.c[i].comment[0] && !D.c[i].has_rgb && !D.c[i].color_code && !D.c[i].color_id && !D.c[i].loop_beats;
  CHECK(bare, "... and read out of the .DAT alone they have no name and no colour");

  /* the same with more that a CDJ saves over them, one after the other, up to all of ours being gone from the .DAT; two
   * loops of ours alike but for one being ACTIVE. The imitation is held to the CDJ's own files first */
  const int alike = imitates(CDJ_OLD, CDJ_OLD_OVER, 7340, 0) && imitates(CDJ_OLD, CDJ_OLD_LATE, 59847, 0) &&
                    imitates(CDJ_OLD_LATE, CDJ_OLD_GONE, 0, 0) && imitates(CDJ_HOT_LOOP, CDJ_DELETED, 0, 2) &&
                    imitates(CDJ_OTHER_ONE, CDJ_OTHER_NONE, 0, 0);
  int whole = 0, tries = 0;
  for (int ours = 1; ours <= 5; ours++)
    for (int its = 1; its <= 7; its++) {
      mdj_cues_t P = POINTS;
      P.c[4] = P.c[2];
      P.c[4].status = 0;
      P.n = ours;
      old_pair(&f, &P);
      for (int i = 0; i < its; i++)
        cdj_saves_over(&f, i == 2 ? 5000 : 3000 + 2500 * (uint32_t)i, i); /* (the third where one of ours is) */
      was = f;
      int right = pair_writable(&f, &C) && C.n == ours + its && pair_saved(&f, &C, folder) && linked(&f, ours + its) &&
                  points_eq(&f, &was, 1) && pair_writable(&f, &E) && same_points(&C, &E);
      /* (the ACTIVE one is one as long as its entry lies there: the third) */
      int active = 0;
      for (int i = 0; i < E.n; i++)
        active += mdj_cue_active(&E.c[i]);
      whole += right && active == (ours > 2 && its < 3);
      tries++;
    }
  CHECK(
      alike && whole == tries,
      "1 to 5 points of ours without links, and 1 to 7 cues saved over them as a CDJ does it (the imitation makes the CDJ's own files at five measured steps: %d): each time all of them are there, and in the .DAT again after the next save (%d of %d)",
      alike, whole, tries);
  int steps = 0;
  mdj_cues_t five = POINTS;
  five.c[4] = five.c[2];
  five.c[4].status = 0;
  five.n = 5;
  const int wrong = at_random(&five, &steps);
  CHECK(!wrong && steps == 2400, "... and the same at each of %d steps, saves and deletes at random (%d not)", steps,
        wrong);

  /* a CDJ has saved a cue over such a list: the first of ours is gone from the .DAT, the others lie behind the count.
   * And it has deleted that cue again: the count is 0, and its entry lies there too, the first of the dead */
  for (int gone = 0; gone < 2; gone++) {
    cdj_pair(&f, gone ? CDJ_OLD_GONE : CDJ_OLD_OVER);
    was = f;
    const int good = pair_writable(&f, &C), n = C.n, act = find_entry(&C, 0, 2, 47423, 49390),
              first = find_entry(&C, 0, 2, 31685, 33653);
    CHECK(
        good && n == 7 - gone && first >= 0 && act >= 0 && mdj_cue_active(&C.c[act]) &&
            !strcmp(C.c[act].comment, "ACTIVE") && !strcmp(C.c[first].comment, "LOOP") &&
            (find_entry(&C, 0, 1, 7340, 0) >= 0) == !gone && find_entry(&C, 0, 1, 59847, 0) < 0 &&
            find_entry(&C, 0, 1, 23817, 0) >= 0 && find_entry(&C, 0, 1, 8079, 0) >= 0,
        "a list without links into which a CDJ has saved%s: all four of ours are there%s, by their names, and the ACTIVE LOOP is one (%d points)",
        gone ? ", and deleted that cue again" : "", gone ? "" : " beside its own", n);
    const mdj_cues_t kept = C;
    for (int way = 0; way < 2; way++) {
      f = was;
      if (way)
        hot_stored(&f, &C, 2, 60000, &E);
      else
        E = C;
      int ok = pair_saved(&f, &E, folder) && linked(&f, 5 - gone) && points_eq(&f, &was, 1);
      const uint8_t *t = f.d[0] + tag_at(&f, 0, "PCOB", 0), *u = was.d[0] + tag_at(&was, 0, "PCOB", 0) + 56 * gone;
      /* (behind the one that comes back: those that stand in the file, but for their links and the one that it deleted)
       */
      for (int i = 0; ok && i < 4 - gone; i++)
        ok = !memcmp(t + 24 + 56 * (i + 1), u + 24 + 56 * i, 0x18) &&
             !memcmp(t + 24 + 56 * (i + 1) + 0x1c, u + 24 + 56 * i + 0x1c, 28);
      mdj_cues_t R;
      ok = ok && pair_writable(&f, &R) && R.n == n + way;
      for (int i = 0; ok && i < n; i++) {
        const mdj_cue_t *c = &kept.c[i];
        const int j = find_entry(&R, c->hot, c->type, c->time_ms, c->loop_ms);
        ok = j >= 0 && cue_eq(&R.c[j], c) && mdj_cue_active(&R.c[j]) == mdj_cue_active(c);
      }
      CHECK(
          ok,
          "... %s: the .DAT has all %d again, linked, nothing dead behind them, and the .EXT's points stay as they were",
          way ? "and a hot cue stored on the deck" : "saved", 5 - gone);
    }
  }
  cdj_pair(&was, CDJ_OLD_OVER);
  /* the DJ, who saw none on the CDJ, saves a cue where one of ours lies dead */
  f = was;
  uint8_t *t = f.d[0] + tag_at(&f, 0, "PCOB", 0), *e = f.d[1] + tag_at(&f, 1, "PCO2", 0) + 20;
  mdj_put_be32(t + 24 + 0x20, 23817);
  mdj_put_be32(e + 0x14, 23817);
  CHECK(pair_writable(&f, &C) && C.n == 7 && pair_saved(&f, &C, folder) && linked(&f, 5) && pair_writable(&f, &C) &&
            C.n == 7,
        "... where the CDJ's own is at the place of a dead one: both are points, for the .EXT has two there");
  /* ... and if the .EXT has only the CDJ's there: one point, and the dead one is let go */
  f = was;
  t = f.d[0] + tag_at(&f, 0, "PCOB", 0);
  mdj_put_be32(t + 24 + 0x20, 8079);
  e = f.d[1] + tag_at(&f, 1, "PCO2", 0) + 20;
  mdj_put_be32(e + 0x14, 8079);
  uint8_t cues[4096];
  const long at = tag_at(&f, 1, "PCOB", 1), end = tag_at(&f, 1, "PWAV", 100), ours = (long)(e - f.d[1]) + 44;
  memcpy(cues, f.d[1] + at, (size_t)(ours - at));
  memcpy(cues + (ours - at), f.d[1] + ours + 104, (size_t)(end - ours - 104));
  uint8_t *list = cues + (tag_at(&f, 1, "PCO2", 0) - at);
  mdj_put_be32(list + 8, abe32(list + 8) - 104);
  mdj_put_be16(list + 0x10, cbe16(list + 0x10) - 1u);
  f.n[1] = file_around(f.d[1], 0, cues, (size_t)(end - at) - 104);
  CHECK(pair_writable(&f, &C) && C.n == 6 && pair_saved(&f, &C, folder) && linked(&f, 4) && pair_writable(&f, &C) &&
            C.n == 6,
        "... and where the .EXT has only the CDJ's at that place, it is one point (%d in all)", C.n);

  /* what is not as a CDJ leaves it, or would be lost: the files are let alone */
  int alone = 0, cases = 0;
  for (int i = 1; i < 6; i++) {
    f = was;
    t = f.d[0] + tag_at(&f, 0, "PCOB", 0) + 24;
    if (i == 1) /* a link in a dead entry */
      mdj_put_be32(t + 56 * 2 + 0x18, 0xffff0003);
    if (i == 2) /* an entry that nobody writes */
      t[56 * 3 + 0x1e] = 1;
    if (i == 3) /* a byte behind the dead */
      t[56 * 4 + 55] = 1;
    if (i == 4) /* a hot cue among them */
      mdj_put_be32(t + 56 * 1 + 0x0c, 1);
    if (i == 5) /* the .EXT without its points */
      mdj_put_be16(f.d[1] + tag_at(&f, 1, "PCO2", 0) + 0x10, 0);
    cases++;
    alone += !pair_writable(&f, &C);
  }
  CHECK(alone == cases, "... and with anything else in it nothing is written (%d of %d)", alone, cases);
  /* (one that the .EXT does not have was damage at first: "the next save would delete it". But so our own save leaves
   * it when the DJ deletes a point and the stick is pulled between the two files. It is his, and it comes back) */
  f = was;
  mdj_put_be32(f.d[1] + tag_at(&f, 1, "PCO2", 0) + 20 + 44 + 0x14, 8080); /* (the first of ours: at 8079 ms) */
  CHECK(pair_writable(&f, &C) && C.n == 8 && find_entry(&C, 0, 1, 8079, 0) >= 0 && find_entry(&C, 0, 1, 8080, 0) >= 0 &&
            pair_saved(&f, &C, folder) && linked(&f, 6) && !pair_heals(&f),
        "... but a dead point that the .EXT does not have comes back, into both files (%d points)", C.n);
  /* the .DAT asked with a list that is not its own: a save would take a point away, or add one, so it says that it
   * changes the file. Only in a list that a CDJ has saved over may points come back */
  int told = 0;
  static const int LISTS[3] = {CDJ_THREE, CDJ_OLD, CDJ_OLD_OVER};
  for (int i = 0; i < 3; i++) {
    cdj_pair(&f, LISTS[i]);
    pair_writable(&f, &C);
    int point = 0;
    while (C.c[point].hot || C.c[point].time_ms == 31685)
      point++;
    mdj_cues_t less = C, more = C;
    less.c[point] = less.c[--less.n];
    more.c[more.n] = C.c[point];
    more.c[more.n++].time_ms += 7;
    const int over = LISTS[i] == CDJ_OLD_OVER, due = over ? MDJ_OLD_POINTS | MDJ_REFUSED : i ? MDJ_OLD_POINTS : 0;
    told += mdj_anlz_changes(f.d[0], (uint64_t)f.n[0], &C, 0) == due &&
            mdj_anlz_changes(f.d[0], (uint64_t)f.n[0], &less, 0) == 1 &&
            mdj_anlz_changes(f.d[0], (uint64_t)f.n[0], &more, 0) == (over ? due : 1);
  }
  CHECK(
      told == 3,
      "asked with a list that has one point less, or one more: a save would change the file, but for the points that come back (%d of 3)",
      told);
}

/* ---- hot cues D to H, which a CDJ has in the .EXT's PCOB ---- */
/* the entry of this hot cue (1 to 8) in the PCOB or the PCO2 of file k, or 0; and with `all` the letters of that list,
 * in its order */
static const uint8_t *hot_entry(const pair_t *f, int k, const char *name, int hot, char *all) {
  const long at = f->n[k] ? tag_at(f, k, name, 1) : -1;
  const uint8_t *t = f->d[k] + at, *e = 0;
  int n = 0;
  for (uint32_t i = at < 0 ? 0 : abe32(t + 4); at >= 0 && i < abe32(t + 8); i += abe32(t + i + 8)) {
    if (!e && t[i + 0x0f] == hot)
      e = t + i;
    if (all)
      all[n++] = (char)('@' + t[i + 0x0f]);
  }
  if (all)
    all[n] = 0;
  return e;
}

/* are these the letters of the .DAT's PCOB, of the .EXT's, and of the PCO2? */
static int letters(const pair_t *f, const char *dat, const char *ext, const char *all) {
  const char *want[3] = {dat, ext, all};
  int same = 1;
  for (int list = 0; list < 3; list++) {
    char is[MDJ_CUES_MAX + 1];
    hot_entry(f, list > 0, list == 2 ? "PCO2" : "PCOB", 0, is);
    same = same && !strcmp(is, want[list]);
  }
  return same;
}

/* what a CDJ does when a hot cue is stored on it at this time (ms 0: deleted): it goes out of all lists, and into the
 * .DAT's PCOB (A to C) or the .EXT's (D to H) and into the PCO2, by its letter */
static void cdj_hot(pair_t *f, int hot, uint32_t ms, int refused) {
  static uint8_t run[4096];
  const mdj_cue_t c = {.hot = (uint8_t)hot, .type = 1, .time_ms = ms};
  for (int k = refused; k < 2; k++) { /* (a CDJ that has refused the .DAT writes nothing into it) */
    const long at = tag_at(f, k, "PCOB", 1);
    size_t len = (size_t)(tag_at(f, k, "PWAV", 100) - at);
    memcpy(run, f->d[k] + at, len);
    for (int list = k; list >= 0; list--) { /* (the PCO2, behind the other, first) */
      uint8_t *t = run + (tag_at(f, k, list ? "PCO2" : "PCOB", 1) - at), e[56];
      const int stored = ms && (list || (hot > 3) == k);
      for (int in = 0; in <= stored; in++) { /* (out with the old one, wherever it stands; in with the new one) */
        uint32_t i = abe32(t + 4), was = 0, is = 0;
        while (i < abe32(t + 8) && (in ? abe32(t + i + 0x0c) < (uint32_t)hot : abe32(t + i + 0x0c) != (uint32_t)hot))
          i += abe32(t + i + 8);
        if (in)
          is = list ? mdj_pcp2_put(e, &c, 1) : mdj_pcpt_put(e, &c, 1, MDJ_NO_LINKS);
        else if (i < abe32(t + 8))
          was = abe32(t + i + 8);
        memmove(t + i + is, t + i + was, len - (size_t)(t + i + was - run));
        memcpy(t + i, e, is);
        len = len + is - was;
        mdj_put_be32(t + 8, abe32(t + 8) + is - was);
        mdj_put_be16(t + (list ? 0x10 : 0x12), cbe16(t + (list ? 0x10 : 0x12)) + (is != 0) - (was != 0));
      }
    }
    f->n[k] = file_around(f->d[k], 0, run, len);
  }
}

/* does that make the CDJ's own files: this step out of that one? */
static int imitates_hot(int from, int to, int hot, uint32_t ms) {
  static pair_t f, want;
  cdj_pair(&f, from);
  cdj_pair(&want, to);
  cdj_hot(&f, hot, ms, from >= CDJ_REFUSED);
  return pairs_eq(&f, &want);
}

/* a DJ who stores and deletes hot cues, on the CDJ and on this player by turns, at random, on a track with some that
 * this player had saved in its old way: after each step the player finds each at its place, and what it saves has them
 * where a CDJ finds them. How many steps it was not so; *steps: of how many */
static int hot_at_random(int *steps) {
  static pair_t f, saved;
  uint32_t dice = 11;
  int wrong = 0;
  *steps = 0;
  for (int walk = 0; walk < 256; walk++) {
    mdj_cues_t P = {.n = 1, .c = {{.type = 1, .time_ms = 700}}}, C;
    uint32_t at[9] = {0};
    for (int hot = 1; hot <= 8; hot++)
      if (walk >> (hot - 1) & 1) {
        at[hot] = 1000u * (uint32_t)hot;
        P.c[P.n++] = (mdj_cue_t){.hot = (uint8_t)hot, .type = 1, .time_ms = at[hot]};
      }
    old_pair(&f, &P);
    for (int step = 0; step < 12; step++) {
      dice = dice * 1103515245u + 12345u;
      const int hot = 1 + (int)(dice >> 16 & 7), ours = dice >> 20 & 1;
      const uint32_t ms = dice >> 21 & 3 ? 9001 + (dice >> 23) : 0;
      char dat[9] = "", ext[9] = "", all[9] = "";
      int ok = pair_writable(&f, &C);
      if (ours) {
        int j = 0;
        while (j < C.n && C.c[j].hot != hot)
          j++;
        if (j < C.n)
          C.c[j] = C.c[--C.n];
        if (ms)
          C.c[C.n++] = (mdj_cue_t){.hot = (uint8_t)hot, .type = 1, .time_ms = ms};
        ok = ok && pair_rewritten(&f, &C, &saved);
        f = saved;
      } else
        cdj_hot(&f, hot, ms, 0);
      at[hot] = ms;
      for (int h = 1, n = 0; h <= 8; h++)
        if (at[h]) {
          all[n++] = (char)('@' + h);
          if (h <= 3)
            dat[n - 1] = all[n - 1];
          else
            ext[strlen(ext)] = all[n - 1];
        }
      ok = ok && pair_writable(&f, &C) && C.n == (int)strlen(all) + 1;
      for (int h = 1; h <= 8; h++)
        ok = ok && (find_entry(&C, (uint8_t)h, 1, at[h], 0) >= 0) == (at[h] != 0);
      if (ours)
        ok = ok && letters(&f, dat, ext, all);
      wrong += !ok;
      ++*steps;
    }
  }
  return wrong;
}

/* entry `at` taken out of the PCOB of this type in file k; or e, 56 bytes, put in there */
static void pcob_entry(pair_t *f, int k, uint32_t type, int at, const uint8_t *e) {
  static uint8_t run[4096];
  const long first = tag_at(f, k, "PCOB", 1), end = tag_at(f, k, "PWAV", 100);
  size_t len = (size_t)(end - first);
  memcpy(run, f->d[k] + first, len);
  uint8_t *t = run + (tag_at(f, k, "PCOB", type) - first), *p = t + 24 + 56 * at;
  const size_t was = e ? 0 : 56, is = e ? 56 : 0;
  memmove(p + is, p + was, len - (size_t)(p + was - run));
  if (e)
    memcpy(p, e, 56);
  mdj_put_be32(t + 8, abe32(t + 8) + (uint32_t)is - (uint32_t)was);
  mdj_put_be16(t + 0x12, cbe16(t + 0x12) + (e ? 1u : 0xffffu));
  f->n[k] = file_around(f->d[k], 0, run, len + is - was);
}

static void d_to_h(const char *folder) {
  static pair_t f, was;
  mdj_cues_t C, E;
  cdj_pair(&f, CDJ_OLD_EIGHT);
  cdj_pair(&was, CDJ_EIGHT);
  CHECK(
      letters(&f, "ABCDEFGH", "", "ABCDEFGH") && pair_writable(&f, &C) && C.n == 8 && pair_saved(&f, &C, folder) &&
          pairs_eq(&f, &was),
      "hot cues A to H as this player saved them up to release A64, all in the .DAT: the next save makes the two files of which a CDJ shows all eight, byte for byte");

  /* the same after a CDJ has stored its own there and deleted one: it leaves the others of ours in the .DAT */
  static const struct {
    int step;
    const char *dat, *ext, *then, *all;
  } S[] = {{CDJ_OLD_EIGHT_E, "ABCDFGH", "E", "DEFGH", "ABCDEFGH"},
           {CDJ_OLD_EIGHT_D, "ABCFGH", "DE", "DEFGH", "ABCDEFGH"},
           {CDJ_OLD_EIGHT_GONE, "ABCFGH", "D", "DFGH", "ABCDFGH"}};

  int right = 0;
  for (int i = 0; i < 3; i++) {
    cdj_pair(&f, S[i].step);
    was = f;
    int ok = letters(&f, S[i].dat, S[i].ext, S[i].all) && pair_writable(&f, &C) && pair_saved(&f, &C, folder) &&
             letters(&f, "ABC", S[i].then, S[i].all) && points_eq(&f, &was, 1) && pair_writable(&f, &E) &&
             same_points(&C, &E);
    /* (each entry in the .EXT is the one that stood there, or in the .DAT) */
    for (int hot = 4; hot <= 8; hot++) {
      const uint8_t *e = hot_entry(&f, 1, "PCOB", hot, 0), *o = hot_entry(&was, 1, "PCOB", hot, 0);
      if (!o)
        o = hot_entry(&was, 0, "PCOB", hot, 0);
      ok = ok && !e == !o && (!e || !memcmp(e, o, 56));
    }
    right += ok;
  }
  CHECK(
      right == 3,
      "... and after a CDJ has stored E and D there and deleted E again: each of D to H stands once, in the .EXT's old list, byte for byte as the CDJ or this player had written it (%d of 3)",
      right);

  /* on the deck, in no order: in all three lists a new one stands by its letter, as on a CDJ (DECISIONS W75) */
  static const struct {
    int button;
    const char *dat, *ext, *all;
  } K[] = {{7, "", "H", "H"},       {3, "", "DH", "DH"},       {1, "B", "DH", "BDH"},
           {0, "AB", "DH", "ABDH"}, {4, "AB", "DEH", "ABDEH"}, {2, "ABC", "DEH", "ABCDEH"}};

  cdj_pair(&f, CDJ_LOOP);
  was = f;
  right = 0;
  for (int i = 0; i < 6; i++) {
    int ok = pair_writable(&f, &C);
    hot_stored(&f, &C, K[i].button, 30000 + 1000 * (uint32_t)i, &E);
    right += ok && pair_saved(&f, &E, folder) && letters(&f, K[i].dat, K[i].ext, K[i].all) && points_eq(&f, &was, 0) &&
             points_eq(&f, &was, 1);
  }
  const uint8_t *d = hot_entry(&f, 1, "PCOB", 4, 0);
  CHECK(
      right == 6 && pair_writable(&f, &C) && C.n == 10 && d && !abe32(d + 0x10) && abe32(d + 0x14) == 0x10000 &&
          abe32(d + 0x18) == MDJ_NO_LINKS && abe32(d + 0x20) == 31000 && abe32(d + 0x24) == 0xffffffffu,
      "hot cues H, D, B, A, E and C stored on the deck one after the other: A to C are in the .DAT and D to H in the .EXT, by their letters, and the memory points stay byte for byte (%d of 6)",
      right);

  /* a track without an .EXT: there is no other place for them than its .DAT, whatever they say of their own there */
  cdj_pair(&f, CDJ_OLD_EIGHT);
  f.n[1] = 0;
  uint8_t *own = f.d[0] + (hot_entry(&f, 0, "PCOB", 4, 0) - f.d[0]);
  mdj_put_be32(own + 0x28, 0x4a2d);
  was = f;
  int alone = pair_writable(&f, &C) && C.n == 8 && !pair_heals(&f) && pair_saved(&f, &C, folder) && pairs_eq(&f, &was);
  mdj_deck_t *dk = pair_deck(&f, &C);
  mdj_hot_press(dk, 4, 1);
  mdj_deck_seek(dk, mdj_ms2f(dk, 40000));
  mdj_hot_press(dk, 4, 0);
  mdj_deck_export_cues(dk, &C, &E);
  pair_deck_free(dk);
  alone = alone && pair_saved(&f, &E, folder) && letters(&f, "ABCDEFGH", "", "") && pair_writable(&f, &C) && C.n == 8 &&
          find_entry(&C, 5, 1, 40000, 0) >= 0 && f.n[0] == was.n[0] &&
          !memcmp(hot_entry(&f, 0, "PCOB", 4, 0), hot_entry(&was, 0, "PCOB", 4, 0), 56);
  cdj_pair(&f, CDJ_OLD);
  f.n[1] = 0;
  alone = alone && pair_writable(&f, &C) && C.n == 6 && pair_heals(&f) == MDJ_OLD_POINTS &&
          pair_saved(&f, &C, folder) && linked(&f, 4) && !pair_heals(&f) && pair_writable(&f, &E) &&
          same_points(&C, &E);
  CHECK(
      alone,
      "a track without an .EXT keeps D to H in its .DAT, E stored anew goes there too, and its memory points are linked");

  /* what would be lost, or is known of nobody: the files are let alone */
  static const char *const WHAT[] = {"D in the .DAT with a place of its own",
                                     "D in the .DAT in a CDJ's form",
                                     "D in the .DAT at another time",
                                     "D twice in the .DAT",
                                     "no C in the .DAT",
                                     "D among the .DAT's memory points",
                                     "a memory point among the hot cues of a .DAT without an .EXT",
                                     "A in the .EXT's old list too",
                                     "D in the .EXT's old list at another time",
                                     "a memory point in the .EXT's old list"};
  int left = 0;
  for (int i = 0; i < 10; i++) {
    const int k = i > 6;
    uint8_t point[56], hot_d[56];
    cdj_pair(&f, CDJ_EIGHT_CUES);
    memcpy(point, f.d[0] + tag_at(&f, 0, "PCOB", 0) + 24, 56);
    mdj_put_be32(point + 0x18, MDJ_NO_LINKS);
    cdj_pair(&f, k ? CDJ_EIGHT_CUES : CDJ_OLD_EIGHT);
    if (i == 6)
      f.n[1] = 0;
    const int good = pair_writable(&f, &C);
    uint8_t *e = f.d[k] + (hot_entry(&f, k, "PCOB", 4, 0) - f.d[k]);
    memcpy(hot_d, e, 56);
    if (i == 0)
      mdj_put_be32(e + 0x28, 0x4a2d);
    if (i == 1) {
      mdj_put_be32(e + 0x10, 1);
      mdj_put_be32(e + 0x14, 0);
      mdj_put_be32(e + 0x24, 0);
    }
    if (i == 2 || i == 8)
      mdj_put_be32(e + 0x20, 15949);
    if (i == 3) /* (over E, which only the .EXT has then) */
      memcpy(e + 56, e, 56);
    if (i == 4)
      pcob_entry(&f, 0, 1, 2, 0);
    if (i == 5) {
      pcob_entry(&f, 0, 1, 3, 0);
      pcob_entry(&f, 0, 0, 0, hot_d);
    }
    if (i == 6) { /* (as this player writes one) */
      mdj_pcpt_put(point, &(mdj_cue_t){.type = 1, .time_ms = 5000}, 0, MDJ_NO_LINKS);
      pcob_entry(&f, 0, 1, 8, point);
    }
    if (i == 7) /* (over D) */
      memcpy(e, hot_entry(&f, 0, "PCOB", 1, 0), 56);
    if (i == 9)
      pcob_entry(&f, 1, 0, 0, point);
    const int refused = good && !pair_writable(&f, &C);
    if (!refused)
      printf("    not refused: %s\n", WHAT[i]);
    left += refused;
  }
  CHECK(left == 10,
        "... and where a save would lose an entry, or change a byte that it takes along, nothing is written (%d of 10)",
        left);

  /* the imitation is held to the CDJ's own files first */
  const int alike =
      imitates_hot(CDJ_LOOP, CDJ_HOT, 1, 22563) && imitates_hot(CDJ_OLD_EIGHT, CDJ_OLD_EIGHT_E, 5, 151236) &&
      imitates_hot(CDJ_OLD_EIGHT_E, CDJ_OLD_EIGHT_D, 4, 9734) &&
      imitates_hot(CDJ_OLD_EIGHT_D, CDJ_OLD_EIGHT_GONE, 5, 0) && imitates_hot(CDJ_EIGHT, CDJ_EIGHT_LESS, 4, 0) &&
      imitates_hot(CDJ_REFUSED, CDJ_REFUSED_A, 1, 103013) && imitates_hot(CDJ_REFUSED_A, CDJ_REFUSED_AGAIN, 1, 61240) &&
      imitates_hot(CDJ_REFUSED_A, CDJ_REFUSED_GONE, 1, 0);
  int steps = 0;
  const int wrong = hot_at_random(&steps);
  CHECK(
      alike && !wrong && steps == 3072,
      "hot cues stored and deleted at random, on a CDJ (the imitation makes its own files at eight measured steps: %d) and on this player by turns: after each of %d steps all are found, and after each save of ours where a CDJ looks for them (%d not)",
      alike, steps, wrong);
}

/* ---- what is put right without a key, and other lists that nobody was asked for before (the review of Addendum 109)
 */
/* four hot cues of eight and three memory points: rekordbox's entries. `both`: D to H stand in both files' PCOBs;
 * else in the PCO2 alone */
static void d_to_h_elsewhere(pair_t *f, int both) {
  uint8_t e[56];
  cdj_pair(f, CDJ_EIGHT_CUES);
  for (int at = 4; at >= 0; at--) {
    if (both) { /* (D to H into the .DAT, behind A to C) */
      memcpy(e, f->d[1] + tag_at(f, 1, "PCOB", 1) + 24 + 56 * at, 56);
      pcob_entry(f, 0, 1, 3, e);
    } else
      pcob_entry(f, 1, 1, at, 0);
  }
}

/* the .DAT's memory points chained in this order: the first one is entry order[0] */
static void chained(pair_t *f, const int *order, int n) {
  uint8_t *t = f->d[0] + tag_at(f, 0, "PCOB", 0);
  mdj_put_be16(t + 0x14, (uint32_t)order[0]);
  mdj_put_be16(t + 0x16, (uint32_t)order[n - 1]);
  for (int i = 0; i < n; i++) {
    mdj_put_be16(t + 24 + 56 * order[i] + 0x18, i ? (uint32_t)order[i - 1] : 0xffff);
    mdj_put_be16(t + 24 + 56 * order[i] + 0x1a, i + 1 < n ? (uint32_t)order[i + 1] : 0xffff);
  }
}

static void put_right(const char *folder) {
  static pair_t f, was;
  mdj_cues_t C, E;
  /* memory points without links and hot cues A to H in the .DAT: two old lists */
  static const mdj_cues_t OLD = {.n = 11,
                                 .c = {{.hot = 1, .type = 1, .time_ms = 1000},
                                       {.hot = 2, .type = 1, .time_ms = 2000},
                                       {.hot = 3, .type = 1, .time_ms = 3000},
                                       {.hot = 4, .type = 1, .time_ms = 4000},
                                       {.hot = 5, .type = 1, .time_ms = 5000},
                                       {.hot = 6, .type = 1, .time_ms = 6000},
                                       {.hot = 7, .type = 1, .time_ms = 7000},
                                       {.hot = 8, .type = 1, .time_ms = 8000},
                                       {.type = 2, .status = 4, .time_ms = 700, .loop_ms = 900, .comment = "Drop"},
                                       {.type = 1, .time_ms = 9000},
                                       {.type = 1, .time_ms = 8500}}};
  old_pair(&f, &OLD);
  was = f;
  int ok = pair_heals(&f) == (MDJ_OLD_POINTS | MDJ_OLD_D_H) && pair_writable(&f, &C) && pair_saved(&f, &C, folder) &&
           !pair_heals(&f) && linked(&f, 3) && letters(&f, "ABC", "DEFGH", "ABCDEFGH");
  /* (a long track: its .EXT is let be, and the hot cues with it) */
  int old[2] = {MDJ_OLD_POINTS | MDJ_OLD_D_H, MDJ_OLD_D_H};
  ok = ok && mdj_anlz_heals(old, MDJ_HEAL_EXT) == old[0] && mdj_anlz_heals(old, MDJ_HEAL_EXT + 1) == MDJ_OLD_POINTS;
  f = was;
  ok = ok && points_alone(&f, &C) && pair_put(&f, &C, folder, 0) && linked(&f, 3) &&
       letters(&f, "ABCDEFGH", "", "ABCDEFGH") && f.n[1] == was.n[1] && !memcmp(f.d[1], was.d[1], (size_t)f.n[1]) &&
       pair_heals(&f) == MDJ_OLD_D_H && pair_writable(&f, &E) && same_points(&C, &E);
  CHECK(
      ok,
      "old memory points and D to H in the .DAT: both are put right in both files; with a long .EXT the memory points alone, in the .DAT, and there the hot cues stay as they stand");
  /* a list that a CDJ has saved over, beside hot cues that stand right: they do not come into the .DAT */
  cdj_pair(&f, CDJ_EIGHT_CUES);
  unlink_points(&f);
  was = f;
  CHECK(pair_heals(&f) == MDJ_OLD_POINTS && pair_writable(&f, &C) && points_alone(&f, &C) &&
            pair_put(&f, &C, folder, 0) && linked(&f, 3) && letters(&f, "ABC", "DEFGH", "ABCDEFGH") && !pair_heals(&f),
        "... and beside hot cues that stand where a CDJ has them, those stay where they are");

  /* what this player never did is not touched unasked, whatever a CDJ shows of it */
  int right = 0;
  for (int both = 0; both < 2; both++) {
    d_to_h_elsewhere(&f, both);
    ok = letters(&f, both ? "ABCDEFGH" : "ABC", both ? "DEFGH" : "", "ABCDEFGH") && pair_writable(&f, &C) &&
         C.n == 11 && !pair_heals(&f) && pair_saved(&f, &C, folder) && letters(&f, "ABC", "DEFGH", "ABCDEFGH") &&
         pair_writable(&f, &E) && same_points(&C, &E);
    right += ok;
  }
  CHECK(
      right == 2,
      "hot cues D to H in both files' old lists, or in the new list alone: nothing is written at the load, and the next "
      "save of the DJ's has them where a CDJ looks (%d of 2)",
      right);

  /* a CDJ follows the links in whatever order they lead through the list */
  int taken = 0, broken = 0, tries = 0;
  for (int code = 0; code < 256; code++) {
    const int o[4] = {code & 3, code >> 2 & 3, code >> 4 & 3, code >> 6};
    const int whole = (1 << o[0] | 1 << o[1] | 1 << o[2] | 1 << o[3]) == 15;
    cdj_pair(&f, CDJ_OURS);
    chained(&f, o, 4);
    ok = pair_writable(&f, &C);
    if (whole) {
      taken += ok && C.n == 6 && !pair_heals(&f) && pair_saved(&f, &C, folder) && linked(&f, 4);
      continue;
    }
    tries++;
    broken += !ok;
  }
  for (int i = 0; i < 6; i++) { /* (one link, or an end, wrong in a good chain) */
    static const int o[4] = {2, 0, 3, 1};
    cdj_pair(&f, CDJ_OURS);
    chained(&f, o, 4);
    uint8_t *l = f.d[0] + tag_at(&f, 0, "PCOB", 0);
    mdj_put_be16(l + (i == 0   ? 0x14
                      : i == 1 ? 0x16
                      : i == 2 ? 24 + 0x18
                      : i == 3 ? 24 + 56 + 0x1a
                      : i == 4 ? 24 + 56 * 3 + 0x1a
                               : 24 + 56 * 2 + 0x18),
                 i == 4 ? 4 : 0);
    tries++;
    broken += !pair_writable(&f, &C);
  }
  /* (a CDJ's list of one, whose head names an entry behind the count: a dead one of ours, which has no links) */
  cdj_pair(&f, CDJ_OLD_OVER);
  mdj_put_be32(f.d[0] + tag_at(&f, 0, "PCOB", 0) + 0x14, 0x00010001);
  tries++;
  broken += !pair_writable(&f, &C);
  CHECK(
      taken == 24 && broken == tries,
      "a list of four chained in each of its 24 orders is a good one, and nothing is due in it; links that do not lead "
      "through all four, there and back, are damage (%d, %d of %d)",
      taken, broken, tries);

  /* the times are those of the track: at a high rate the deck's frames come to an end sooner */
  static const struct {
    uint32_t rate, ms;
    int holds;
  } T[] = {
      {44100, 97391548, 1}, {44100, 97391549, 0}, {192000, 22369621, 1}, {192000, 22369622, 0}, {8000, 536870911, 1}};

  right = 0;
  for (int i = 0; i < 5; i++) {
    mdj_cues_t L = {.n = 2, .c = {{.type = 1, .time_ms = T[i].ms}, {.type = 2, .time_ms = 5, .loop_ms = T[i].ms}}};
    int odd = 0;
    right += mdj_deck_cues_lost(&L, T[i].rate, &odd) == (T[i].holds ? 0 : 2) && odd == (T[i].holds ? 0 : 2);
  }
  CHECK(right == 5,
        "a time beyond what the deck keeps at the track's own rate is damage: 27 hours at 44.1 kHz, 6 at 192 (%d of 5)",
        right);
}

/* A CDJ refuses a .DAT with a list longer than its count, shows none of its cue points, and writes nothing into it. A
 * hot cue that the DJ stores on it then is in the .EXT alone, and is the newer one */
static void refused_dat(const char *folder) {
  static pair_t f, was;
  mdj_cues_t C, E;
  int right = 0;
  for (int i = 0; i < 2; i++) {
    const uint32_t ms = i ? 61240 : 103013;
    cdj_pair(&f, i ? CDJ_REFUSED_AGAIN : CDJ_REFUSED_A);
    was = f;
    int ok =
        pair_writable(&f, &C) && C.n == 13 && find_entry(&C, 1, 1, ms, 0) >= 0 && find_entry(&C, 1, 1, 4145, 0) < 0;
    /* (both files; then the .DAT alone, as with a long .EXT: D to H stay in it, byte for byte) */
    ok = ok && points_alone(&f, &C) && pair_saved(&f, &C, folder) && letters(&f, "ABC", "DEFGH", "ABCDEFGH") &&
         linked(&f, 5) && !pair_heals(&f) && pair_writable(&f, &E) && same_points(&C, &E);
    const uint8_t *a = hot_entry(&f, 0, "PCOB", 1, 0);
    ok = ok && a && abe32(a + 0x20) == ms;
    f = was;
    ok = ok && pair_put(&f, &C, folder, 0) && letters(&f, "ABCDEFGH", "", "ABCDEFGH") && linked(&f, 5) &&
         pair_heals(&f) == MDJ_OLD_D_H && pair_writable(&f, &E) && same_points(&C, &E) && f.d[0][0x0f] == 1;
    a = hot_entry(&f, 0, "PCOB", 1, 0);
    ok = ok && a && abe32(a + 0x20) == ms;
    for (int hot = 2; ok && hot <= 8; hot++)
      ok = !memcmp(hot_entry(&f, 0, "PCOB", hot, 0), hot_entry(&was, 0, "PCOB", hot, 0), 56);
    right += ok;
  }
  CHECK(
      right == 2,
      "hot cue A stored on a CDJ that had refused the .DAT, as measured, and once more after its next start: that is the "
      "track's A, and it comes into the .DAT with the memory points, in both ways of putting them right (%d of 2)",
      right);

  /* one that was stored there and deleted again: the .DAT's own is the one of before, which that CDJ did not show */
  int back = 0;
  for (int i = 0; i < 3; i++) {
    cdj_pair(&f, i == 1 ? CDJ_OLD_OVER : CDJ_REFUSED_GONE); /* (1: without D to H; 2: D deleted there as well) */
    if (i)
      cdj_hot(&f, i == 1 ? 1 : 4, 0, 1);
    was = f;
    const char *dat = i == 1 ? "AB" : "ABC", *ext = i == 1 ? "" : "DEFGH", *all = i == 1 ? "AB" : "ABCDEFGH";
    int ok = pair_writable(&f, &C) && C.n == (i == 1 ? 7 : 13) && find_entry(&C, 1, 1, 4145, 0) >= 0 &&
             pair_heals(&f) == (MDJ_OLD_POINTS | MDJ_OLD_HOT | (i == 1 ? 0 : MDJ_OLD_D_H));
    ok = ok && pair_saved(&f, &C, folder) && letters(&f, dat, ext, all) && linked(&f, 5) && !pair_heals(&f) &&
         pair_writable(&f, &E) && same_points(&C, &E) &&
         !memcmp(hot_entry(&f, 0, "PCOB", 1, 0), hot_entry(&was, 0, "PCOB", 1, 0), 56);
    /* (a long track: neither file is touched without a key, for the .DAT alone would contradict the .EXT then) */
    f = was;
    int old[2];
    old[0] = mdj_anlz_changes(f.d[0], (uint64_t)f.n[0], &C, MDJ_FILE_DAT);
    old[1] = mdj_anlz_changes(f.d[1], (uint64_t)f.n[1], &C, mdj_file_which(1, 1, old[0]));
    ok = ok && !mdj_anlz_heals(old, MDJ_HEAL_EXT + 1) && pair_put(&f, &C, folder, 0) && !pair_writable(&f, &E);
    back += ok;
  }
  CHECK(
      back == 3,
      "hot cue A stored on such a CDJ and deleted again, as measured: the A of before is there, and comes into the .EXT "
      "again; so do A alone, and A and D; but nothing is written into a long track, where the .DAT would be alone (%d of 3)",
      back);

  /* a save of ours into such a track, and the stick is pulled between the two files: the new .EXT beside the old .DAT
   */
  int cut = 0;
  for (int i = 0; i < 5; i++) {
    static pair_t to;
    cdj_pair(&f, i == 4 ? CDJ_REFUSED : CDJ_OLD_OVER);
    was = f;
    pair_writable(&f, &C);
    mdj_cues_t P = C, L;
    int at = find_entry(&P, 0, i == 2 ? 2 : 1, i == 1 ? 7340 : i == 2 ? 47423 : 23817, i == 2 ? 49390 : 0);
    if (i == 4)
      at = find_entry(&P, 4, 1, 15948, 0);
    if (i == 2) /* (the ACTIVE LOOP made longer: another point for the .DAT) */
      P.c[at].loop_ms = 51000;
    else if (i != 3) /* (0: one that lies dead, 1: the CDJ's own, 4: hot cue D) */
      P.c[at] = P.c[--P.n];
    else { /* (a new one) */
      P.c[P.n++] = (mdj_cue_t){.type = 1, .time_ms = 90000};
    }
    int ok = at >= 0 && pair_rewritten(&f, &P, &to);
    memcpy(f.d[1], to.d[1], (size_t)to.n[1]);
    f.n[1] = to.n[1];
    const int all = C.n + (i == 2 || i == 3);
    ok = ok && pair_writable(&f, &L) && L.n == all && (pair_heals(&f) & MDJ_OLD_POINTS);
    for (int j = 0; ok && j < C.n; j++) /* (what was there before is there again) */
      ok = find_entry(&L, C.c[j].hot, C.c[j].type, C.c[j].time_ms, C.c[j].loop_ms) >= 0;
    ok = ok && pair_saved(&f, &L, folder) && linked(&f, 5 + (i == 2 || i == 3)) && !pair_heals(&f) &&
         pair_writable(&f, &E) && same_points(&L, &E);
    if (!ok)
      printf("    not right: %d, %d points of %d\n", i, L.n, all);
    cut += ok;
  }
  CHECK(
      cut == 5,
      "the stick pulled out of such a track's save, between its two files: what was deleted comes back, a loop made longer "
      "is there in both lengths, a new cue is there, and the next load puts both files right (%d of 5)",
      cut);

  /* no .EXT: what lies dead is all that there is of those points */
  cdj_pair(&f, CDJ_OLD_OVER);
  f.n[1] = 0;
  CHECK(pair_writable(&f, &C) && C.n == 6 && pair_heals(&f) == MDJ_OLD_POINTS && find_entry(&C, 0, 1, 8079, 0) >= 0 &&
            pair_saved(&f, &C, folder) && linked(&f, 4) && !pair_heals(&f) && pair_writable(&f, &E) &&
            same_points(&C, &E),
        "a list that a CDJ has saved over, on a track without an .EXT: those that lie dead in it come back (%d points)",
        C.n);

  /* a hot cue stored on such a CDJ at the very place where ours of that letter is: only the status says who it was */
  cdj_pair(&f, CDJ_REFUSED);
  cdj_hot(&f, 6, 23817, 1);
  CHECK(
      pair_writable(&f, &C) && C.n == 13 && pair_heals(&f) == (MDJ_OLD_POINTS | MDJ_OLD_D_H) &&
          pair_saved(&f, &C, folder) && letters(&f, "ABC", "DEFGH", "ABCDEFGH") && linked(&f, 5) && !pair_heals(&f) &&
          pair_writable(&f, &E) && same_points(&C, &E),
      "hot cue F stored on a CDJ that had refused the .DAT, at the very millisecond of ours: one F, and both files are put right");

  /* the same for one that the .DAT does not have, and for D, which the CDJ puts into the .EXT's old list */
  cdj_pair(&f, CDJ_OLD_OVER);
  cdj_hot(&f, 3, 60000, 1);
  int ok = pair_writable(&f, &C) && C.n == 8 && pair_heals(&f) == MDJ_OLD_POINTS && points_alone(&f, &C) &&
           pair_put(&f, &C, folder, 0) && letters(&f, "ABC", "", "ABC") && linked(&f, 5) && !pair_heals(&f);
  cdj_pair(&f, CDJ_REFUSED);
  cdj_hot(&f, 4, 61000, 1);
  ok = ok && letters(&f, "ABCDEFGH", "D", "ABCDEFGH") && pair_writable(&f, &C) && C.n == 13 &&
       find_entry(&C, 4, 1, 61000, 0) >= 0 && points_alone(&f, &C) && pair_saved(&f, &C, folder) &&
       letters(&f, "ABC", "DEFGH", "ABCDEFGH") && pair_writable(&f, &E) && same_points(&C, &E);
  CHECK(ok, "... and so is a C where there was none, and a D, which is in the .EXT's old list");

  /* a letter that is there twice, in both files: no button shows the second one, and a save would lose it */
  cdj_pair(&f, CDJ_EIGHT_CUES);
  for (int k = 0; k < 2; k++) {
    const char *tag = k ? "PCO2" : "PCOB";
    f.d[k][hot_entry(&f, k, tag, 2, 0) - f.d[k] + 0x0f] = 1;
  }
  int odd = 0;
  memset(&C, 0, sizeof C);
  mdj_cues_load(&C, f.d[1], (uint64_t)f.n[1]);
  mdj_cues_load(&C, f.d[0], (uint64_t)f.n[0]);
  CHECK(!mdj_anlz_changes(f.d[1], (uint64_t)f.n[1], &C, MDJ_FILE_EXT) &&
            !mdj_anlz_changes(f.d[0], (uint64_t)f.n[0], &C, MDJ_FILE_DAT) && mdj_deck_cues_lost(&C, 44100, &odd) == 1 &&
            odd == 1 && !pair_writable(&f, &C),
        "a hot cue's letter that is there twice, in both files: they are let alone");

  /* a .DAT that a CDJ reads: there two places for one letter are nothing that it writes */
  int left = 0;
  for (int i = 0; i < 6; i++) {
    cdj_pair(&f, i == 2 ? CDJ_EIGHT_CUES : i == 4 ? CDJ_REFUSED : i == 5 ? CDJ_OLD_OVER : CDJ_REFUSED_A);
    pair_writable(&f, &C);
    if (i == 0) /* (without the dead entries) */
      for (int at = 4; at >= 1; at--) {
        uint8_t *t = f.d[0] + tag_at(&f, 0, "PCOB", 0);
        mdj_put_be16(t + 0x12, (uint32_t)at + 1);
        pcob_entry(&f, 0, 0, at, 0);
      }
    if (i == 1) { /* (a letter that the .EXT does not have at all, beside a .DAT that is none of these) */
      cdj_pair(&f, CDJ_EIGHT_CUES);
      cdj_hot(&f, 1, 0, 1);
    }
    if (i == 2)
      cdj_hot(&f, 1, 61000, 1);
    if (i == 3) /* (D at the .EXT's place, but with a byte of its own: that is no older one) */
      f.d[0][hot_entry(&f, 0, "PCOB", 4, 0) - f.d[0] + 0x2b] = 1;
    if (i == 5) { /* (a letter in the .EXT's own old list alone: that is not the .DAT's, and no CDJ leaves it so) */
      cdj_hot(&f, 4, 61000, 1);
      f.d[1][hot_entry(&f, 1, "PCOB", 4, 0) - f.d[1] + 0x0f] = 5;
    }
    if (i == 4) /* (a memory point that has got a letter: no hot cue of another place) */
      f.d[0][tag_at(&f, 0, "PCOB", 0) + 24 + 0x0f] = 2;
    left += !pair_writable(&f, &C);
  }
  CHECK(
      left == 6,
      "... but in a .DAT that a CDJ reads, or for a letter that the .EXT does not have, or has at the same place, the files are let alone (%d of 6)",
      left);
}

/* MEMORY on a loop that is there, made longer; DELETE, and MEMORY at the same place */
static void longer_loops(const char *folder) {
  static pair_t f;
  static const mdj_cues_t L = {.n = 3,
                               .c = {{.type = 2,
                                      .status = 4,
                                      .time_ms = 10000,
                                      .loop_ms = 12000,
                                      .loop_beats = 4,
                                      .loop_den = 1,
                                      .comment = "Drop",
                                      .color_id = 3,
                                      .color_code = 7,
                                      .has_rgb = 1,
                                      .r = 1},
                                     {.type = 2, .time_ms = 10000, .loop_ms = 11000, .comment = "B"},
                                     {.type = 1, .time_ms = 10000, .comment = "Cue"}}};

  static const struct {
    uint32_t from,
        to; /* the loop from 10 s that ends at `from`, stored anew up to `to`; from 0: a new one, after DELETE */
    const char *name;
    int active, points;
    const char *what;
  } W[] = {{12000, 13934, "Drop", 1, 3, "an ACTIVE loop made longer"},
           {11000, 14000, "B", 0, 3, "another loop at its place, its name one letter, made longer"},
           {0, 14000, "", 0, 1, "deleted, and one of another length stored there"},
           {0, 12000, "", 0, 1, "deleted, and one of the same length stored there"},
           {0, 14000, "", 0, 1, "one that is not ACTIVE deleted, and one of another length stored there"},
           {12000, 14000, "", 0, 2, "one of two without names made longer"}};

  int right = 0;
  for (int i = 0; i < 6; i++) {
    mdj_cues_t P = L, C, E, R;
    if (!W[i].from)
      P.n = 1;
    if (i == 5) { /* (each has a colour of its own) */
      P.n = 2;
      P.c[0] = (mdj_cue_t){.type = 2, .time_ms = 10000, .loop_ms = 12000, .color_id = 3};
      P.c[1] = (mdj_cue_t){.type = 2, .time_ms = 10000, .loop_ms = 11000, .color_id = 5};
    }
    if (i == 1 || i == 4) { /* (the deck makes the first one longer that it has there) */
      P.c[0] = L.c[1];
      P.c[1] = L.c[0];
    }
    old_pair(&f, &P);
    int ok = pair_writable(&f, &C);
    mdj_deck_t *dk = pair_deck(&f, &C);
    if (!W[i].from) {
      mdj_deck_seek(dk, mdj_ms2f(dk, 10000));
      ok = ok && mdj_mem_delete(dk) == 0;
    }
    mdj_loop_set(dk, mdj_ms2f(dk, 10000), mdj_ms2f(dk, W[i].to));
    dk->loop_active = 1;
    mdj_mem_store(dk);
    mdj_deck_export_cues(dk, &C, &E);
    pair_deck_free(dk);
    ok = ok && pair_saved(&f, &E, folder) && pair_writable(&f, &R) && R.n == W[i].points;
    const int j = find_entry(&R, 0, 2, 10000, W[i].to);
    ok = ok && j >= 0 && !strcmp(R.c[j].comment, W[i].name) && mdj_cue_active(&R.c[j]) == W[i].active;
    if (i == 0)
      ok = ok && R.c[j].color_id == 3 && R.c[j].color_code == 7 && R.c[j].r == 1 && R.c[j].loop_beats == 8;
    if (i == 5)
      ok = ok && R.c[j].color_id == 3;
    /* (the others are what they were) */
    for (int k = 0; ok && W[i].from && k < P.n; k++)
      if (P.c[k].loop_ms != W[i].from) {
        const int o = find_entry(&R, 0, P.c[k].type, 10000, P.c[k].loop_ms);
        ok = o >= 0 && cue_eq(&R.c[o], &P.c[k]) && mdj_cue_active(&R.c[o]) == mdj_cue_active(&P.c[k]);
      }
    if (!ok)
      printf("    not right: %s\n", W[i].what);
    right += ok;
  }
  CHECK(
      right == 6,
      "MEMORY on a stored loop made longer: its name, its colour and that it is ACTIVE stay, and so do other points at its "
      "place; after DELETE a loop stored there is a new one (%d of 6)",
      right);

  /* a new cue 1 ms beside one with a name: two points, each at its own place */
  int beside = 0;
  for (int ms = 9999; ms <= 10001; ms += 2) {
    const mdj_cues_t P = {.n = 1, .c = {{.type = 1, .time_ms = 10000, .comment = "Drop", .color_id = 3}}};
    mdj_cues_t C, E, R;
    old_pair(&f, &P);
    int ok = pair_writable(&f, &C);
    mdj_deck_t *dk = pair_deck(&f, &C);
    dk->loop_active = 0;
    dk->cue = mdj_ms2f(dk, (uint32_t)ms);
    mdj_mem_store(dk);
    mdj_deck_export_cues(dk, &C, &E);
    pair_deck_free(dk);
    ok = ok && pair_saved(&f, &E, folder) && pair_writable(&f, &R) && R.n == 2;
    const int j = find_entry(&R, 0, 1, (uint32_t)ms, 0), o = find_entry(&R, 0, 1, 10000, 0);
    beside += ok && j >= 0 && !R.c[j].comment[0] && !R.c[j].color_id && o >= 0 && cue_eq(&R.c[o], &P.c[0]);
  }
  CHECK(beside == 2,
        "a memory cue 1 ms beside one with a name: two points, each at its own place, and one name (%d of 2)", beside);

  /* what the deck stores anew has rekordbox's colours; a memory cue where a hot cue is stored keeps its own entry */
  const mdj_cues_t P = {.n = 1, .c = {{.type = 1, .time_ms = 20000, .comment = "Drop", .color_id = 3}}};
  mdj_cues_t C, E, R;
  old_pair(&f, &P);
  int ok = pair_writable(&f, &C);
  mdj_deck_t *dk = pair_deck(&f, &C);
  mdj_deck_seek(dk, mdj_ms2f(dk, 20000));
  mdj_hot_press(dk, 0, 0);
  mdj_hot_release(dk, 0);
  mdj_loop_set(dk, mdj_ms2f(dk, 30000), mdj_ms2f(dk, 32000));
  dk->loop_active = 1;
  mdj_hot_press(dk, 1, 0);
  mdj_deck_export_cues(dk, &C, &E);
  pair_deck_free(dk);
  ok = ok && pair_saved(&f, &E, folder) && pair_writable(&f, &R) && R.n == 3;
  const int a = find_entry(&R, 1, 1, 20000, 0), b = find_entry(&R, 2, 2, 30000, 32000),
            o = find_entry(&R, 0, 1, 20000, 0);
  CHECK(
      ok && a >= 0 && R.c[a].color_code == MDJ_CCODE_HOT && R.c[a].r == 0x1a && R.c[a].g == 0xff && !R.c[a].b &&
          b >= 0 && R.c[b].color_code == MDJ_CCODE_LOOP && R.c[b].r == 0xff && R.c[b].g == 0x8c && !R.c[b].b &&
          o >= 0 && cue_eq(&R.c[o], &P.c[0]),
      "a hot cue stored on the deck is green on the stick, a hot loop orange, with rekordbox's codes; a memory cue at its place stays as it was");
}

/* a file that ends with its cue tags, as rekordbox's .DAT does: taken; with one tag too many at its end it is not, for
 * a save would cut that off */
static void at_the_end(const char *folder) {
  static pair_t f, was;
  mdj_cues_t C, E;
  int right = 0;
  for (int k = 0; k < 2; k++) {
    cdj_pair(&f, CDJ_EIGHT_CUES);
    uint8_t *d = f.d[k];
    f.n[k] = tag_at(&f, k, "PWAV", 100);
    mdj_put_be32(d + 8, (uint32_t)f.n[k]);
    was = f;
    int ok = pair_writable(&f, &C) && C.n == 11 && pair_saved(&f, &C, folder) && pairs_eq(&f, &was);
    hot_stored(&f, &C, 0, 0, &E); /* (a jump: nothing changes) */
    ok = ok && pair_saved(&f, &E, folder) && pairs_eq(&f, &was);
    /* (one empty list more behind them) */
    const long at = tag_at(&f, k, "PCOB", 0);
    uint8_t more[24];
    memcpy(more, d + at, 24);
    mdj_put_be32(more + 8, 24);
    mdj_put_be16(more + 0x12, 0);
    mdj_put_be32(more + 0x14, MDJ_NO_LINKS);
    memcpy(d + f.n[k], more, 24);
    f.n[k] += 24;
    mdj_put_be32(d + 8, (uint32_t)f.n[k]);
    right += ok && !pair_writable(&f, &C);
  }
  CHECK(
      right == 2,
      "a file that ends with its cue tags comes back byte for byte; with a list too many behind them it is let alone (%d of 2)",
      right);
}

/* all of an analysis file but its cue tags, and the length and the word behind it in its head. Its length */
static size_t the_rest(const uint8_t *d, long n, uint8_t *out) {
  size_t len = 0;
  memcpy(out, d + 16, abe32(d + 4) - 16);
  len += abe32(d + 4) - 16;
  for (long at = abe32(d + 4); at + 12 <= n; at += abe32(d + at + 8))
    if (memcmp(d + at, "PCOB", 4) && memcmp(d + at, "PCO2", 4)) {
      memcpy(out + len, d + at, abe32(d + at + 8));
      len += abe32(d + at + 8);
    }
  return len;
}

/* damaged copies of all these files, most of them in their cue tags: into a pair that the player takes, a save loses
 * nothing, whatever else is wrong with it */
static void damaged_pairs(void) {
  static pair_t f, saved, again;
  static uint8_t a[CDJ_FILE], b[CDJ_FILE];
  uint32_t dice = 1;
  int taken = 0, wrong = 0, copies = 0;
  for (int s = 0; s < CDJ_STEPS; s++)
    for (int i = 0; i < 400; i++) {
      cdj_pair(&f, s);
      const int k = i & 1;
      const long from = i % 8 ? tag_at(&f, k, "PCOB", 1) : 0, room = f.n[k] - from;
      for (int hits = 1 + i % 3; hits; hits--) {
        dice = dice * 1103515245u + 12345u;
        uint8_t *p = f.d[k] + from + (dice >> 8) % (uint32_t)room;
        dice = dice * 1103515245u + 12345u;
        /* (one byte; or a small number, or none, in the place of a word) */
        if (dice >> 30)
          *p = (uint8_t)(dice >> 16);
        else if (p + 4 <= f.d[k] + f.n[k])
          mdj_put_be32(p, dice >> 29 & 1 ? 0xffffffffu : dice >> 16 & 7);
      }
      mdj_cues_t C, R;
      copies++;
      if (!pair_writable(&f, &C))
        continue;
      taken++;
      int points = 0, ok = pair_rewritten(&f, &C, &saved) && pair_writable(&saved, &R) && same_points(&C, &R);
      for (int j = 0; j < C.n; j++)
        points += !C.c[j].hot;
      char dat[MDJ_CUES_MAX + 1], ext[MDJ_CUES_MAX + 1];
      hot_entry(&saved, 0, "PCOB", 0, dat);
      hot_entry(&saved, 1, "PCOB", 0, ext);
      ok = ok && !dat[strspn(dat, "ABC")] && !strpbrk(ext, "ABC");
      ok = ok && linked(&saved, points) && !pair_heals(&saved) && pair_rewritten(&saved, &R, &again) &&
           pairs_eq(&saved, &again);
      ok = ok && ((pair_heals(&f) & (MDJ_OLD_POINTS | MDJ_OLD_HOT)) != MDJ_OLD_POINTS || points_alone(&f, &C));
      for (int j = 0; ok && j < 2; j++) {
        const size_t n = the_rest(f.d[j], f.n[j], a);
        ok = n == the_rest(saved.d[j], saved.n[j], b) && !memcmp(a, b, n);
      }
      wrong += !ok;
    }
  CHECK(
      taken > copies / 10 && !wrong,
      "%d damaged copies of these pairs, of which the player takes %d: saved, each has every point that it had, linked, or where a CDJ looks for it, and all else as it was; saved once more, the same bytes; and where the player puts old memory points right by itself, the .DAT alone is enough for it (%d not)",
      copies, taken, wrong);
}

/* what neither rekordbox nor a CDJ writes is not taken for theirs: nothing is written into such a file */
static void refused_lists(void) {
  static uint8_t f[4096];
  uint8_t e[3 * 64], y[3 * 64];
  mdj_cue_t c[3] = {
      {.type = 1, .time_ms = 1000}, {.type = 2, .time_ms = 2000, .loop_ms = 4000}, {.type = 1, .time_ms = 3000}};
  uint8_t tag[512];
  int bad = 0, cases = 0;
#define TRY(refused, what, name, type, count, last, bytes, len)                                \
  do {                                                                                         \
    mdj_cues_t L;                                                                              \
    memset(&L, 0, sizeof L);                                                                   \
    const long fn = file_around(f, 1, tag, cue_tag(tag, name, type, count, last, bytes, len)); \
    mdj_cues_load(&L, f, (uint64_t)fn);                                                        \
    cases++;                                                                                   \
    if ((L.odd != 0) != (refused) || L.lost || L.n != (int)(count)) {                          \
      bad++;                                                                                   \
      printf("    " what ": odd %d, %d entries\n", L.odd, L.n);                                \
    }                                                                                          \
  } while (0)
  for (uint32_t i = 0; i < 3; i++)
    mdj_pcpt_put(e + 56 * i, &c[i], 1, mdj_pcpt_links(i, 3));
  TRY(0, "a CDJ's list of three", "PCOB", 0, 3, 2, e, 168);
  TRY(1, "links, but a head that knows of none", "PCOB", 0, 3, MDJ_NO_LINKS, e, 168);
  TRY(1, "a head that says how many there are, not the last one's number", "PCOB", 0, 3, 3, e, 168);
  TRY(1, "a linked list of hot cues", "PCOB", 1, 3, 2, e, 168);
  for (int i = 0; i < 3; i++) {
    memcpy(y, e, sizeof y);
    mdj_put_be32(y + 56 * i + 0x18, MDJ_NO_LINKS);
    TRY(1, "the right head, but an entry without its links", "PCOB", 0, 3, 2, y, 168);
    memcpy(y, e, sizeof y);
    mdj_put_be16(y + 56 * i + 0x1a, 7);
    TRY(1, "a link to an entry that is not there", "PCOB", 0, 3, 2, y, 168);
    memcpy(y, e, sizeof y);
    mdj_put_be32(y + 56 * i + 0x10, 0);
    TRY(1, "a CDJ's entry with status 0", "PCOB", 0, 3, 2, y, 168);
    memcpy(y, e, sizeof y);
    mdj_put_be32(y + 56 * i + 0x14, 0x00010001);
    TRY(1, "a word @0x14 that nobody writes", "PCOB", 0, 3, 2, y, 168);
  }
  memcpy(y, e, sizeof y);
  mdj_put_be32(y + 0x24, 0xffffffffu);
  TRY(1, "a CDJ's cue with rekordbox's loop end", "PCOB", 0, 3, 2, y, 168);
  /* (its last 16 bytes are the writer's own matter, and stay) */
  memcpy(y, e, sizeof y);
  memset(y + 0x28, 0x77, 16);
  TRY(0, "a CDJ's entry that knows its place in the file", "PCOB", 0, 3, 2, y, 168);
  TRY(1, "a type of list that is none", "PCOB", 2, 3, 2, e, 168);
  TRY(1, "a type of list that is none, without links", "PCOB", 2, 0, MDJ_NO_LINKS, e, 0);
  TRY(1, "a type of list that is none, in the .EXT", "PCO2", 2, 0, 0, e, 0);
  for (uint32_t i = 0; i < 3; i++)
    mdj_pcpt_put(e + 56 * i, &c[i], (int)(i & 1), mdj_pcpt_links(i, 3));
  TRY(0, "rekordbox's entries and a CDJ's in one linked list", "PCOB", 0, 3, 2, e, 168);
  /* (the 16 bits beside the count) */
  for (int k = 0; k < 2; k++) {
    const size_t len = cue_tag(tag, k ? "PCO2" : "PCOB", 0, 0, MDJ_NO_LINKS, e, 0);
    mdj_put_be16(tag + (k ? 0x12 : 0x10), 1);
    mdj_cues_t L;
    memset(&L, 0, sizeof L);
    mdj_cues_load(&L, f, (uint64_t)file_around(f, 1, tag, len));
    cases++;
    bad += !L.odd;
  }
  for (int i = 0; i < 2; i++) {
    const uint32_t el = mdj_pcp2_put(e, &c[i], 1);
    TRY(0, "a CDJ's entry in the .EXT", "PCO2", 0, 1, 0, e, el);
    memcpy(y, e, el);
    y[0x1d] = 1;
    TRY(1, "... with rekordbox's byte @0x1d", "PCO2", 0, 1, 0, y, el);
    memcpy(y, e, el);
    memset(y + el, 0, 8);
    mdj_put_be32(y + 8, el + 4);
    TRY(1, "... with four bytes more", "PCO2", 0, 1, 0, y, el + 4);
    memcpy(y, e, el);
    mdj_put_be32(y + 0x18, i ? 1000 : 0xffffffffu);
    TRY(i ? 0 : 1, "... with another loop end", "PCO2", 0, 1, 0, y, el);
    memcpy(y, e, el);
    mdj_put_be32(y + 0x28, 4);
    TRY(1, "... with a comment that is not there", "PCO2", 0, 1, 0, y, el);
  }
#undef TRY
  /* the longest name that the list holds, and one letter more: that one would come back cut, and is counted as left out
   */
  for (int letters = 92; letters <= 93; letters++) {
    static uint8_t long_one[400];
    mdj_cue_t n = {.type = 1, .time_ms = 1000};
    memset(n.comment, 'n', (size_t)letters);
    const uint32_t el = mdj_pcp2_put(long_one, &n, 0);
    mdj_cues_t L;
    memset(&L, 0, sizeof L);
    smear();
    mdj_cues_load(&L, f, (uint64_t)file_around(f, 1, tag, cue_tag(tag, "PCO2", 0, 1, 0, long_one, el)));
    cases++;
    bad += L.n != 1 || L.odd || L.lost != (letters == 93) || strspn(L.c[0].comment, "n") != 92 || L.c[0].comment[92];
  }
  CHECK(!bad && cases == 36, "%d lists, each right or with one thing wrong: every one judged as it should be (%d not)",
        cases, bad);
}

/* for verify.sh's cuewrite.cdj. cdj_files 0: a track's two files go to these paths, as a CDJ left them that had saved a
 * cue over the player's old list. N: they hold N memory points, linked, and the player could write into them again */
static int cdj_files(const char *what, const char *dat, const char *ext) {
  static pair_t f;
  const char *path[2] = {dat, ext};
  const int gone = !strcmp(what, "gone"), points = gone ? 0 : atoi(what);
  int ok = 1, n = 0;
  if (!points)
    cdj_pair(&f, CDJ_OLD_OVER);
  if (gone)
    cdj_hot(&f, 1, 0, 1);
  for (int k = 0; k < 2 && !points; k++)
    ok = ok && !write_file(path[k], f.d[k], f.n[k]);
  for (int k = 0; k < 2 && points; k++) {
    uint8_t *d = slurp(path[k], &f.n[k]);
    ok = ok && d && f.n[k] <= CDJ_FILE;
    if (ok)
      memcpy(f.d[k], d, (size_t)f.n[k]);
    free(d);
  }
  mdj_cues_t C;
  ok = ok && pair_writable(&f, &C);
  for (int i = 0; ok && i < C.n; i++)
    n += !C.c[i].hot;
  ok = ok && (!points || (n == points && linked(&f, n) && letters(&f, "AB", "", "AB")));
  printf("%s: %d memory points\n", ok ? "RIGHT" : "FAILED", n);
  return !ok;
}

/* cues_test --hot old|alone DAT EXT: writes the files of a track with hot cues A to H as this player saved them up to
 * release A64; `alone`: the .DAT only, and a byte of its own in D's entry; `old100`: the .EXT longer by 100 KB, as a
 * long track's. cues_test --hot ABC DAT EXT: are these in the .DAT, and the others up to H in the .EXT? */
static int hot_files(const char *what, const char *dat, const char *ext) {
  static pair_t f;
  const char *path[2] = {dat, ext};
  const int old = !strncmp(what, "old", 3), alone = !strcmp(what, "alone");
  int ok = 1;
  cdj_pair(&f, CDJ_OLD_EIGHT);
  if (alone)
    f.d[0][hot_entry(&f, 0, "PCOB", 4, 0) - f.d[0] + 0x2b] = 1;
  for (int k = 0; k < (old ? 2 : alone); k++) {
    const uint32_t more = k ? 1024 * (uint32_t)atoi(what + 3) : 0;
    uint8_t *d = calloc(1, (size_t)f.n[k] + 24 + more);
    memcpy(d, f.d[k], (size_t)f.n[k]);
    uint8_t *end = more ? other_tag(d + f.n[k], "PWV5", 24, more) : d + f.n[k];
    mdj_put_be32(d + 8, (uint32_t)(end - d));
    ok = ok && !write_file(path[k], d, end - d);
    free(d);
  }
  if (old || alone) {
    printf("%s\n", ok ? "written" : "FAILED");
    return !ok;
  }
  for (int k = 0; k < 2; k++) {
    f.n[k] = 0;
    uint8_t *d = slurp(path[k], &f.n[k]);
    ok = ok && (d || k) && f.n[k] <= CDJ_FILE;
    if (ok && d)
      memcpy(f.d[k], d, (size_t)f.n[k]);
    free(d);
  }
  mdj_cues_t C;
  ok = ok && pair_writable(&f, &C) &&
       letters(&f, what, f.n[1] ? &"ABCDEFGH"[strlen(what)] : "", f.n[1] ? "ABCDEFGH" : "") &&
       (f.n[1] || hot_entry(&f, 0, "PCOB", 4, 0)[0x2b] == 1);
  if (f.n[1])
    printf("%s: %s in the .DAT, %s in the .EXT\n", ok ? "RIGHT" : "FAILED", what, &"ABCDEFGH"[strlen(what)]);
  else
    printf("%s: %s in the .DAT, and no .EXT\n", ok ? "RIGHT" : "FAILED", what);
  return !ok;
}

int main(int argc, char **argv) {
  if (argc == 5 && !strcmp(argv[1], "--cdj"))
    return cdj_files(argv[2], argv[3], argv[4]);
  if (argc == 5 && !strcmp(argv[1], "--hot"))
    return hot_files(argv[2], argv[3], argv[4]);
  /* cues_test --overcap DAT EXT: rewrite the pair in place with its hot cues and 40 memory cues — a track the player
   * must not write back (the deck holds 32): verify.sh's sim leg (Addendum 58) */
  if (argc == 4 && !strcmp(argv[1], "--overcap")) {
    mdj_cues_t O, C;
    load_pair(argv[2], argv[3], &O, 0);
    memcue_list(&C, &O, 40, 5000);
    int bad = 0;
    for (int k = 0; k < 2; k++) {
      long n = 0, on = 0;
      uint8_t *d = slurp(argv[2 + k], &n);
      uint8_t *o = d ? mdj_anlz_rewrite_cues(d, n, &C, k, &on) : 0;
      if (!o || write_file(argv[2 + k], o, on))
        bad = 1;
      free(o);
      free(d);
    }
    printf("%s: %d entries, 40 of them memory cues\n", bad ? "FAILED" : "written", C.n);
    return bad;
  }
  /* cues_test --notwhole FILE: make the file's last tag run past its end, in place — an ANLZ file whose tags do not
   * tile it, which the player must not write back, and whose edits it says FILE DAMAGED for: verify.sh's sim leg
   * (Addendum 58 review F15) */
  if (argc == 3 && !strcmp(argv[1], "--notwhole")) {
    long n = 0;
    uint8_t *x = slurp(argv[2], &n);
    uint32_t off = x ? abe32(x + 4) : 0, last = 0;
    while (x && off + 12 <= (uint32_t)n) {
      uint32_t l = abe32(x + off + 8);
      if (l < 12 || off + l > (uint32_t)n)
        break;
      last = off;
      off += l;
    }
    int bad = !x || !last;
    if (!bad) {
      mdj_put_be32(x + last + 8, 0x7fffffffu);
      bad = mdj_anlz_whole(x, n) || write_file(argv[2], x, n) != 0;
    }
    free(x);
    printf("%s\n", bad ? "FAILED" : "damaged: its last tag runs past the file");
    return bad;
  }
  if (argc < 4 || (argc - 2) % 2) {
    fprintf(stderr,
            "usage: cues_test OUTDIR DAT EXT [DAT EXT ...] | --overcap DAT EXT | --notwhole FILE | --cdj N DAT EXT\n");
    return 2;
  }
  const char *outdir = argv[1];
  int pairs = (argc - 2) / 2;

  for (int p = 0; p < pairs; p++) {
    const char *dat = argv[2 + p * 2], *ext = argv[3 + p * 2];
    printf("[%d] idempotent rewrite of %s\n", p + 1, dat);
    mdj_cues_t C;
    load_pair(dat, ext, &C, 0);
    CHECK(C.n > 0, "loaded %d cues", C.n);
    for (int k = 0; k < 2; k++) {
      const char *path = k ? ext : dat;
      long n;
      uint8_t *d = slurp(path, &n);
      if (!d) {
        CHECK(0, "read %s", path);
        continue;
      }
      long on = 0;
      uint8_t *o = mdj_anlz_rewrite_cues(d, n, &C, k, &on);
      CHECK(o != 0, "rewrite %s -> %ld bytes (was %ld)", k ? "EXT" : "DAT", on, n);
      if (!o) {
        free(d);
        continue;
      }
      /* same cue list back */
      mdj_cues_t R;
      memset(&R, 0, sizeof R);
      mdj_cues_load(&R, o, on);
      mdj_cues_t Rorig;
      memset(&Rorig, 0, sizeof Rorig);
      mdj_cues_load(&Rorig, d, n);
      CHECK(cues_eq(&R, &Rorig), "re-parsed list of the rewritten %s equals the original file's list (%d cues)",
            k ? "EXT" : "DAT", R.n);
      /* everything outside the cue run byte-identical; the run itself identical for rekordbox-6-written files */
      long s0, s1;
      long l0 = cue_run(d, n, &s0), l1 = cue_run(o, on, &s1);
      CHECK(s0 == s1 && on - l1 == n - l0 && same_as_saved(d, o, s0) && !memcmp(d + s0 + l0, o + s1 + l1, n - s0 - l0),
            "all other tags byte-identical, cue run at the same place (0x%lx), the word in the head 0", s0);
      /* the run itself byte-identical too: an entry written back unchanged keeps its PCPT tail (cue and loop end in
       * 1/75 s frames and MP3 byte offsets, which rekordbox writes for a VBR file: track B's), and was zeroed before
       * Addendum 58 */
      int same = l0 == l1 && !memcmp(d + s0, o + s1, l0);
      long at = -1;
      if (!same)
        for (long i = 0; i < (l0 < l1 ? l0 : l1); i++)
          if (d[s0 + i] != o[s1 + i]) {
            at = i;
            break;
          }
      CHECK(same, "cue run byte-identical (%ld bytes; the first difference at %ld of the run, lengths %ld/%ld)", l0, at,
            l0, l1);
      char op[600];
      snprintf(op, sizeof op, "%s/rewrite%d.%s", outdir, p + 1, k ? "EXT" : "DAT");
      write_file(op, o, on);
      free(o);
      free(d);
    }
  }

  printf("[%d] deck: hot loop store, MEMORY/DELETE, merge-export keeps rekordbox metadata\n", pairs + 1);
  {
    const char *dat = argv[2], *ext = argv[3];
    mdj_cues_t C;
    mdj_grid_t g;
    load_pair(dat, ext, &C, &g);
    /* synthetic extras in the loaded list: a memory cue with a comment and a free memory loop */
    /* "Drop été" */
    mdj_cue_t *m = &C.c[C.n++];
    memset(m, 0, sizeof *m);
    m->hot = 0;
    m->type = 1;
    m->time_ms = 60000;
    snprintf(m->comment, sizeof m->comment, "Drop \xc3\xa9t\xc3\xa9");
    m = &C.c[C.n++];
    memset(m, 0, sizeof *m);
    m->hot = 0;
    m->type = 2;
    m->time_ms = 90000;
    m->loop_ms = 90777;
    m->loop_beats = 0;
    m->loop_den = 0;
    uint32_t F = 44100 * 400;
    mdj_deck_t *d = calloc(1, sizeof *d);
    mdj_deck_init(d, NULL, F, 44100, g);
    mdj_deck_load_cues(d, &C);
    int nhot = 0;
    for (int i = 0; i < MDJ_HOTCUES; i++)
      nhot += d->hot[i] != MDJ_NOCUE;
    CHECK(nhot >= 1 && d->mem_n == 2, "deck loaded: %d hot cues, %d memory points", nhot, d->mem_n);
    uint32_t gen0 = d->cue_gen;
    /* unchanged export == original list (hot cues first, A..H, then memory sorted by time) */
    mdj_cues_t E;
    mdj_deck_export_cues(d, &C, &E);
    int keep = 1;
    for (int i = 0; i < E.n; i++) {
      int j = mdj_cues_find(&C, E.c[i].hot, E.c[i].time_ms);
      if (j < 0 || !cue_eq(&E.c[i], &C.c[j]))
        keep = 0;
    }
    CHECK(E.n == C.n && keep, "export without changes reproduces every loaded entry (%d), colours/codes/comment intact",
          E.n);
    /* MEMORY with a cue point set */
    d->quantize = 0;
    mdj_deck_seek(d, 44100 * 30);
    mdj_cue_press(d);
    mdj_cue_release(d);
    int k = mdj_mem_store(d);
    CHECK(k >= 0 && d->mem_n == 3 && d->mem_in[0] == 44100 * 30,
          "MEMORY stores the cue point as memory cue (sorted first): idx %d", k);
    /* MEMORY during an active 8-beat loop stores the loop */
    d->quantize = 1;
    mdj_deck_seek(d, 44100 * 120);
    d->clk.playing = 1;
    mdj_auto_loop(d, 8);
    k = mdj_mem_store(d);
    CHECK(k >= 0 && d->mem_n == 4 && d->mem_out[k] != MDJ_NOCUE, "MEMORY in a loop stores a memory loop");
    /* an empty hot pad pressed during the loop stores a hot LOOP (orange) */
    int slot = -1;
    for (int i = 0; i < MDJ_HOTCUES; i++)
      if (d->hot[i] == MDJ_NOCUE) {
        slot = i;
        break;
      }
    mdj_hot_press(d, slot, 0);
    CHECK(d->hot[slot] == d->loop_in && d->hot_out[slot] == d->loop_out && d->hot_rgb[slot][0] == 0xff &&
              d->hot_rgb[slot][1] == 0x8c,
          "hot %c stored as hot loop with the loop colour", 'A' + slot);
    mdj_loop_exit(d);
    d->clk.playing = 0;
    /* DELETE nearest memory point: seek near the 30 s cue */
    mdj_deck_seek(d, 44100 * 30 + 2000);
    k = mdj_mem_delete(d);
    CHECK(k == 0 && d->mem_n == 3, "DELETE removes the memory cue within a beat of the position (idx %d)", k);
    mdj_deck_seek(d, 44100 * 200);
    k = mdj_mem_delete(d);
    CHECK(k < 0 && d->mem_n == 3, "DELETE with nothing nearby does nothing");
    CHECK(d->cue_gen == gen0 + 4, "cue generation counted 4 changes (%u)", d->cue_gen - gen0);
    /* export + rewrite both files + reload + compare decks */
    mdj_deck_export_cues(d, &C, &E);
    const mdj_cue_t *cm = 0;
    for (int i = 0; i < E.n; i++)
      if (!E.c[i].hot && E.c[i].time_ms == 60000)
        cm = &E.c[i];
    CHECK(cm && !strcmp(cm->comment, "Drop \xc3\xa9t\xc3\xa9"),
          "the commented memory cue kept its comment through the deck");
    const mdj_cue_t *hl = 0;
    for (int i = 0; i < E.n; i++)
      if (E.c[i].hot == slot + 1)
        hl = &E.c[i];
    CHECK(hl && hl->type == 2 && hl->loop_beats == 8 && hl->loop_den == 1 && hl->color_code == MDJ_CCODE_LOOP &&
              hl->r == 0xff,
          "new hot loop exported as 8/1 beats, orange, code 0x24");
    const mdj_cue_t *ml = 0;
    for (int i = 0; i < E.n; i++)
      if (!E.c[i].hot && E.c[i].type == 2 && E.c[i].time_ms == 90000)
        ml = &E.c[i];
    CHECK(ml && ml->loop_beats == 0 && ml->loop_den == 0, "untouched free loop keeps 0/0");
    char dp[600], ep[600];
    snprintf(dp, sizeof dp, "%s/deck.DAT", outdir);
    snprintf(ep, sizeof ep, "%s/deck.EXT", outdir);
    long n;
    uint8_t *b;
    b = slurp(dat, &n);
    write_file(dp, b, n);
    free(b);
    b = slurp(ext, &n);
    write_file(ep, b, n);
    free(b);
    CHECK(mdj_anlz_save_cues(dp, &E, 0) == 0 && mdj_anlz_save_cues(ep, &E, 1) == 0, "saved both files atomically");
    mdj_cues_t R;
    mdj_grid_t g2;
    load_pair(dp, ep, &R, &g2);
    CHECK(cues_eq(&R, &E), "reloaded list == exported list (%d entries)", R.n);
    mdj_deck_t *d2 = calloc(1, sizeof *d2);
    mdj_deck_init(d2, NULL, F, 44100, g2);
    mdj_deck_load_cues(d2, &R);
/* the files hold milliseconds (44.1 frames), so frame positions round-trip to within 1 ms */
#define NEAR(a, b) ((a) == (b) || ((a) != MDJ_NOCUE && (b) != MDJ_NOCUE && ((a) > (b) ? (a) - (b) : (b) - (a)) <= 45))
    int same = d2->mem_n == d->mem_n;
    for (int i = 0; i < MDJ_HOTCUES; i++)
      same = same && NEAR(d2->hot[i], d->hot[i]) && NEAR(d2->hot_out[i], d->hot_out[i]) &&
             !memcmp(d2->hot_rgb[i], d->hot_rgb[i], 3);
    for (int i = 0; i < d->mem_n && same; i++)
      same = NEAR(d2->mem_in[i], d->mem_in[i]) && NEAR(d2->mem_out[i], d->mem_out[i]);
    CHECK(
        same,
        "a fresh deck loaded from the saved files has the same hot cues/loops/colours and memory points (within 1 ms)");
    /* second save is a no-op byte-wise (stable) */
    long n1, n2;
    uint8_t *f1 = slurp(dp, &n1);
    mdj_anlz_save_cues(dp, &R, 0);
    uint8_t *f2 = slurp(dp, &n2);
    CHECK(n1 == n2 && !memcmp(f1, f2, n1), "saving the reloaded list again is byte-stable");
    free(f1);
    free(f2);
    mdj_deck_free(d);
    mdj_deck_free(d2);
    free(d);
    free(d2);
    free(g.b);
    free(g2.b);
  }

  printf("[%d] robustness: truncated / garbage input\n", pairs + 2);
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    long on = 0;
    uint8_t junk[64];
    memset(junk, 0x41, sizeof junk);
    CHECK(mdj_anlz_rewrite_cues(junk, sizeof junk, &C, 0, &on) == 0, "non-PMAI buffer rejected");
    long n;
    uint8_t *d = slurp(argv[2], &n);
    if (d) {
      int bad = 0;
      for (long cut = 16; cut < n; cut += 97) {
        uint8_t *o = mdj_anlz_rewrite_cues(d, cut, &C, 0, &on);
        if (o) {
          mdj_cues_t R;
          memset(&R, 0, sizeof R);
          mdj_cues_load(&R, o, on);
          free(o);
        }
      }
      CHECK(!bad, "truncated inputs never crash and produce parseable output");
      free(d);
    }
  }
  printf(
      "[%d] ACTIVE LOOP flag (Addendum 53): PCPT status 4 survives a rewrite and parses as active, whichever file comes first\n",
      pairs + 3);
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c = &C.c[C.n++];
    c->hot = 0;
    c->type = 2;
    c->status = 4;
    c->time_ms = 10000;
    c->loop_ms = 12000;
    c->loop_beats = 4;
    c->loop_den = 1;
    snprintf(c->comment, sizeof c->comment, "DROP");
    c = &C.c[C.n++];
    c->hot = 1;
    c->type = 1;
    c->time_ms = 5000;
    c->has_rgb = 1;
    c->r = 0x1a;
    c->g = 0xff;
    c->color_code = 0x16;
    long n = 0, on = 0, on2 = 0;
    uint8_t *d = slurp(argv[2], &n);
    uint8_t *o = d ? mdj_anlz_rewrite_cues(d, n, &C, 0, &on) : 0;
    mdj_cues_t R;
    memset(&R, 0, sizeof R);
    if (o)
      mdj_cues_load(&R, o, on);
    int i = mdj_cues_find(&R, 0, 10000);
    CHECK(o && i >= 0 && R.c[i].status == 4 && mdj_cue_active(&R.c[i]) && R.c[i].type == 2,
          "DAT rewrite: the memory loop comes back with status 4 (active)");
    int j = mdj_cues_find(&R, 1, 0);
    CHECK(j >= 0 && R.c[j].status == 0 && !mdj_cue_active(&R.c[j]), "the hot cue stays status 0");
    long ne = 0;
    uint8_t *e = slurp(argv[3], &ne);
    uint8_t *o2 = e ? mdj_anlz_rewrite_cues(e, ne, &C, 1, &on2) : 0;
    mdj_cues_t R2;
    memset(&R2, 0, sizeof R2);
    if (o2)
      mdj_cues_load(&R2, o2, on2);
    if (o)
      mdj_cues_load(&R2, o, on);
    int k = mdj_cues_find(&R2, 0, 10000);
    CHECK(o2 && k >= 0 && mdj_cue_active(&R2.c[k]) && !strcmp(R2.c[k].comment, "DROP"),
          "EXT (PCO2 carries no status) loaded first, then the DAT: active and named");
    mdj_cues_t R3;
    memset(&R3, 0, sizeof R3);
    if (o)
      mdj_cues_load(&R3, o, on);
    if (o2)
      mdj_cues_load(&R3, o2, on2);
    int m = mdj_cues_find(&R3, 0, 10000);
    CHECK(m >= 0 && mdj_cue_active(&R3.c[m]) && !strcmp(R3.c[m].comment, "DROP"),
          "DAT first, then the EXT override: still active and named");
    free(d);
    free(o);
    free(e);
    free(o2);
  }

  printf(
      "[%d] a memory cue and a memory loop at one position (Addendum 58): two entries, through both files, both load orders and the deck\n",
      pairs + 4);
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c = &C.c[C.n++];
    c->hot = 0;
    c->type = 1;
    c->time_ms = 60000;
    c->color_id = 3;
    snprintf(c->comment, sizeof c->comment, "Intro");
    c = &C.c[C.n++];
    c->hot = 0;
    c->type = 2;
    c->time_ms = 60000;
    c->loop_ms = 64000;
    c->loop_beats = 8;
    c->loop_den = 1;
    snprintf(c->comment, sizeof c->comment, "DROP");
    c = &C.c[C.n++];
    c->hot = 1;
    c->type = 1;
    c->time_ms = 30000;
    c->has_rgb = 1;
    c->r = 0x1a;
    c->g = 0xff;
    c->color_code = 0x16;
    long dn = 0, en = 0, od = 0, oe = 0;
    uint8_t *d = slurp(argv[2], &dn), *e = slurp(argv[3], &en);
    uint8_t *o1 = d ? mdj_anlz_rewrite_cues(d, dn, &C, 0, &od) : 0,
            *o2 = e ? mdj_anlz_rewrite_cues(e, en, &C, 1, &oe) : 0;
    mdj_cues_t R1, R2;
    memset(&R1, 0, sizeof R1);
    memset(&R2, 0, sizeof R2);
    /* DAT then EXT, as the player loads */
    if (o1)
      mdj_cues_load(&R1, o1, od);
    if (o2)
      mdj_cues_load(&R1, o2, oe);
    /* EXT then DAT */
    if (o2)
      mdj_cues_load(&R2, o2, oe);
    if (o1)
      mdj_cues_load(&R2, o1, od);
    int ok = 1;
    for (int r = 0; r < 2; r++) {
      const mdj_cues_t *R = r ? &R2 : &R1;
      int i = find_entry(R, 0, 1, 60000, 0), j = find_entry(R, 0, 2, 60000, 64000);
      ok = ok && R->n == 3 && R->lost == 0 && i >= 0 && j >= 0 && !strcmp(R->c[i].comment, "Intro") &&
           R->c[i].color_id == 3 && !strcmp(R->c[j].comment, "DROP") && R->c[j].loop_beats == 8;
    }
    CHECK(
        o1 && o2 && ok,
        "written and read back both ways: the cue 'Intro' and the 8-beat loop 'DROP' at 60 s are two entries (%d and %d read; one read, the loop replaced the cue)",
        R1.n, R2.n);
    /* the two files listing them in different orders, the loop ACTIVE (status 4, which only PCOB carries): each still
     * pairs with its own twin and the loop keeps the flag (paired by time, the loop took the cue's status) */
    {
      mdj_cues_t A = C, B;
      A.c[1].status = 4;
      memset(&B, 0, sizeof B);
      B.c[0] = A.c[1];
      B.c[1] = A.c[0];
      B.c[2] = A.c[2];
      B.n = 3;
      long oa = 0, ob = 0;
      uint8_t *pa = d ? mdj_anlz_rewrite_cues(d, dn, &A, 0, &oa) : 0,
              *pb = e ? mdj_anlz_rewrite_cues(e, en, &B, 1, &ob) : 0;
      mdj_cues_t R3;
      memset(&R3, 0, sizeof R3);
      if (pa)
        mdj_cues_load(&R3, pa, oa);
      if (pb)
        mdj_cues_load(&R3, pb, ob);
      int i = find_entry(&R3, 0, 1, 60000, 0), j = find_entry(&R3, 0, 2, 60000, 64000);
      CHECK(pa && pb && R3.n == 3 && i >= 0 && j >= 0 && mdj_cue_active(&R3.c[j]) && !strcmp(R3.c[j].comment, "DROP") &&
                R3.c[i].status == 1 && !strcmp(R3.c[i].comment, "Intro"),
            "the EXT listing the loop first: the active loop 'DROP' stays active, the cue 'Intro' stays a plain cue");
      free(pa);
      free(pb);
    }
    /* two memory cues at one position (two comments): each entry of a tag pairs once, so both stay */
    {
      mdj_cues_t A;
      memset(&A, 0, sizeof A);
      for (int k = 0; k < 2; k++) {
        mdj_cue_t *m = &A.c[A.n++];
        m->type = 1;
        m->time_ms = 90000;
        snprintf(m->comment, sizeof m->comment, "Take %d", k + 1);
      }
      long oa = 0, ob = 0;
      uint8_t *pa = d ? mdj_anlz_rewrite_cues(d, dn, &A, 0, &oa) : 0,
              *pb = e ? mdj_anlz_rewrite_cues(e, en, &A, 1, &ob) : 0;
      mdj_cues_t R4;
      memset(&R4, 0, sizeof R4);
      if (pa)
        mdj_cues_load(&R4, pa, oa);
      if (pb)
        mdj_cues_load(&R4, pb, ob);
      CHECK(pa && pb && R4.n == 2 && !strcmp(R4.c[0].comment, "Take 1") && !strcmp(R4.c[1].comment, "Take 2"),
            "two memory cues at 90 s ('Take 1', 'Take 2'): two entries, each with its comment (%d read)", R4.n);
      free(pa);
      free(pb);
    }
    mdj_cues_t G;
    mdj_grid_t g;
    load_pair(argv[2], argv[3], &G, &g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, 44100 * 400, 44100, g);
    mdj_deck_load_cues(dk, &R1);
    mdj_cues_t E;
    mdj_deck_export_cues(dk, &R1, &E);
    int i = find_entry(&E, 0, 1, 60000, 0), j = find_entry(&E, 0, 2, 60000, 64000);
    CHECK(dk->mem_n == 2 && E.n == 3 && i >= 0 && j >= 0 && !strcmp(E.c[i].comment, "Intro") &&
              !strcmp(E.c[j].comment, "DROP"),
          "the deck holds both (%d memory points) and exports both as they were", dk->mem_n);
    mdj_deck_free(dk);
    free(dk);
    free(g.b);
    free(d);
    free(e);
    free(o1);
    free(o2);
  }

  printf(
      "[%d] a list the player cannot hold whole is not written back (Addendum 58): what a write-back would delete is counted\n",
      pairs + 5);
  {
    mdj_cues_t O, C, R;
    load_pair(argv[2], argv[3], &O, 0);
    int h = 0;
    for (int i = 0; i < O.n; i++)
      h += O.c[i].hot != 0;
    CHECK(O.n > 0 && O.lost == 0 && mdj_deck_cues_lost(&O, 44100, 0) == 0,
          "rekordbox's own list (%d entries): nothing left out", O.n);
    memcue_list(&C, &O, 40, 5000);
    long dn = 0, en = 0, od = 0, oe = 0;
    uint8_t *d = slurp(argv[2], &dn), *e = slurp(argv[3], &en);
    uint8_t *o1 = d ? mdj_anlz_rewrite_cues(d, dn, &C, 0, &od) : 0,
            *o2 = e ? mdj_anlz_rewrite_cues(e, en, &C, 1, &oe) : 0;
    memset(&R, 0, sizeof R);
    if (o1)
      mdj_cues_load(&R, o1, od);
    if (o2)
      mdj_cues_load(&R, o2, oe);
    CHECK(o1 && o2 && R.n == C.n && R.lost == 0 && mdj_deck_cues_lost(&R, 44100, 0) == 8,
          "40 memory cues read back whole (%d entries), the 8 past the deck's 32 left out: %d", R.n,
          mdj_deck_cues_lost(&R, 44100, 0));
    /* more than the list holds: 40 memory cues in the DAT and 40 others in the EXT */
    mdj_cues_t C2;
    memcue_list(&C2, &O, 40, 6000);
    free(o2);
    oe = 0;
    o2 = e ? mdj_anlz_rewrite_cues(e, en, &C2, 1, &oe) : 0;
    memset(&R, 0, sizeof R);
    if (o1)
      mdj_cues_load(&R, o1, od);
    if (o2)
      mdj_cues_load(&R, o2, oe);
    CHECK(o2 && R.n == MDJ_CUES_MAX && R.lost == 80 + h - MDJ_CUES_MAX,
          "80 different memory cues across the two files: %d kept, %d counted as left out", R.n, R.lost);
    /* a comment past the reader's buffer: a crafted EXT whose one PCP2 carries 120 characters */
    {
      static uint8_t f[0x1c + 20 + 0x2c + 242 + 4];
      memset(f, 0, sizeof f);
      uint32_t el = 0x2c + 242 + 4;
      memcpy(f, "PMAI", 4);
      mdj_put_be32(f + 4, 0x1c);
      mdj_put_be32(f + 8, (uint32_t)sizeof f);
      uint8_t *t = f + 0x1c;
      memcpy(t, "PCO2", 4);
      mdj_put_be32(t + 4, 20);
      mdj_put_be32(t + 8, 20 + el);
      mdj_put_be16(t + 0x10, 1);
      uint8_t *x = t + 20;
      memcpy(x, "PCP2", 4);
      mdj_put_be32(x + 4, 16);
      mdj_put_be32(x + 8, el);
      x[0x10] = 1;
      mdj_put_be32(x + 0x14, 1000);
      mdj_put_be32(x + 0x18, 0xffffffffu);
      mdj_put_be32(x + 0x28, 242);
      /* then rekordbox's 00 00 */
      for (int i = 0; i < 120; i++)
        mdj_put_be16(x + 0x2c + 2 * i, 'A');
      mdj_cues_t L;
      memset(&L, 0, sizeof L);
      mdj_cues_load(&L, f, (long)sizeof f);
      CHECK(L.n == 1 && L.lost == 1 && strlen(L.c[0].comment) < 120 && mdj_deck_cues_lost(&L, 44100, 0) == 1,
            "a 120-character comment (the buffer keeps %d): counted as left out", (int)strlen(L.c[0].comment));
    }
    /* a file whose tags do not tile it: the copy used to stop at the bad tag and drop it */
    {
      long n = 0;
      uint8_t *x = slurp(argv[3], &n);
      uint32_t off = x ? abe32(x + 4) : 0, last = 0;
      while (x && off + 12 <= (uint32_t)n) {
        uint32_t l = abe32(x + off + 8);
        if (l < 12 || off + l > (uint32_t)n)
          break;
        last = off;
        off += l;
      }
      char p[600];
      snprintf(p, sizeof p, "%s/notwhole.EXT", outdir);
      int wrote = 0;
      if (x && last) {
        mdj_put_be32(x + last + 8, 0x7fffffffu);
        wrote = write_file(p, x, n) == 0;
      }
      long on = 0;
      uint8_t *o = x ? mdj_anlz_rewrite_cues(x, n, &O, 1, &on) : 0;
      int sv = wrote ? mdj_anlz_save_cues(p, &O, 1) : 0;
      long n2 = 0;
      uint8_t *y = slurp(p, &n2);
      CHECK(wrote && !mdj_anlz_whole(x, n) && !o && sv == -1 && y && n2 == n && !memcmp(x, y, (size_t)n),
            "an EXT whose last tag's length runs past the file: not rewritable, the save refused, the file untouched");
      free(o);
      free(x);
      free(y);
    }
    free(d);
    free(e);
    free(o1);
    free(o2);
  }

  printf("[%d] comments keep rekordbox's trailing NUL (Addendum 58)\n", pairs + 6);
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c = &C.c[C.n++];
    c->hot = 0;
    c->type = 1;
    c->time_ms = 20000;
    snprintf(c->comment, sizeof c->comment, "Vocal");
    c = &C.c[C.n++];
    c->hot = 1;
    c->type = 1;
    c->time_ms = 10000;
    c->has_rgb = 1;
    c->r = 0x1a;
    c->g = 0xff;
    c->color_code = 0x16;
    long en = 0, oe = 0;
    uint8_t *e = slurp(argv[3], &en);
    uint8_t *o = e ? mdj_anlz_rewrite_cues(e, en, &C, 1, &oe) : 0;
    const uint8_t *m = o ? first_pcp2(o, oe, 0) : 0, *hc = o ? first_pcp2(o, oe, 1) : 0;
    CHECK(m && abe32(m + 0x28) == 12 && abe32(m + 8) == 88 + 12 && cbe16(m + 0x2c + 8) == 'l' && m[0x2c + 10] == 0 &&
              m[0x2c + 11] == 0,
          "'Vocal' in its PCP2: len_comment 12 (five characters and 00 00), the entry 100 bytes");
    CHECK(hc && abe32(hc + 0x28) == 0 && abe32(hc + 8) == 88, "no comment: len_comment 0, the entry 88 bytes");
    mdj_cues_t R;
    memset(&R, 0, sizeof R);
    if (o)
      mdj_cues_load(&R, o, oe);
    int i = find_entry(&R, 0, 1, 20000, 0);
    CHECK(i >= 0 && !strcmp(R.c[i].comment, "Vocal") && R.lost == 0, "read back: 'Vocal'");
    free(e);
    free(o);
  }

  printf(
      "[%d] a write-back goes only into the file the track was loaded from (Addendum 58: a stick swapped meanwhile)\n",
      pairs + 7);
  {
    char p[600];
    snprintf(p, sizeof p, "%s/fp.DAT", outdir);
    long n = 0;
    uint8_t *d = slurp(argv[2], &n);
    int w0 = d && write_file(p, d, n) == 0;
    uint64_t fp = d ? mdj_anlz_fp(d, n) : 0;
    mdj_cues_t O;
    load_pair(argv[2], argv[3], &O, 0);
    /* the other stick's file at the same path: other cues */
    mdj_cues_t X;
    memset(&X, 0, sizeof X);
    X.c[0].type = 1;
    X.c[0].time_ms = 1000;
    X.n = 1;
    long on = 0;
    uint8_t *other = d ? mdj_anlz_rewrite_cues(d, n, &X, 0, &on) : 0;
    int w1 = other && write_file(p, other, on) == 0;
    uint8_t *b = 0;
    long bn = 0;
    int r = mdj_anlz_read_for_write(p, fp, 0, &b, &bn);
    long n2 = 0;
    uint8_t *y = slurp(p, &n2);
    CHECK(w0 && w1 && r == -2 && !b && y && n2 == on && !memcmp(y, other, (size_t)on),
          "another file at the path: refused (%d), left as it is", r);
    free(y);
    w0 = write_file(p, d, n) == 0;
    r = mdj_anlz_read_for_write(p, fp, 0, &b, &bn);
    int wr = r == 0 ? mdj_anlz_write_cues(p, b, bn, &O, 0, 0, &fp) : r;
    free(b);
    y = slurp(p, &n2);
    int follows = y && fp == mdj_anlz_fp(y, n2);
    free(y);
    uint8_t *b2 = 0;
    long bn2 = 0;
    int r2 = mdj_anlz_read_for_write(p, fp, 0, &b2, &bn2);
    free(b2);
    CHECK(w0 && r == 0 && wr == 0 && follows && r2 == 0,
          "the file as loaded: read, written, the written file's fingerprint taken, and that file accepted next time");
    free(d);
    free(other);
  }

  printf(
      "[%d] the temp file in the player's own folder (Addendum 58): a cut write leaves nothing beside rekordbox's files\n",
      pairs + 8);
  {
    char sd[600], md[620], ad[620], p[640], tp[660], st[640];
    struct stat sb;
    snprintf(sd, sizeof sd, "%s/tmpstick", outdir);
    snprintf(md, sizeof md, "%s/MDJ", sd);
    snprintf(ad, sizeof ad, "%s/PIONEER", sd);
    mkdir(sd, 0755);
    mkdir(md, 0755);
    mkdir(ad, 0755);
    snprintf(p, sizeof p, "%s/ANLZ0000.DAT", ad);
    snprintf(tp, sizeof tp, "%s.tmp", p);
    snprintf(st, sizeof st, "%s/mdj_cues_dat.tmp", md);
    rmdir(st);
    long n = 0;
    uint8_t *d = slurp(argv[2], &n);
    int w0 = d && write_file(p, d, n) == 0;
    /* a stale one, as a power cut leaves it */
    uint8_t junk[100];
    memset(junk, 0x5a, sizeof junk);
    int w1 = write_file(st, junk, sizeof junk) == 0;
    mdj_cues_t O;
    load_pair(argv[2], argv[3], &O, 0);
    uint8_t *b = 0;
    long bn = 0;
    int r = mdj_anlz_read_for_write(p, 0, 0, &b, &bn);
    int wr = r == 0 ? mdj_anlz_write_cues(p, b, bn, &O, 0, md, 0) : r;
    free(b);
    long n2 = 0;
    uint8_t *y = slurp(p, &n2);
    CHECK(
        w0 && w1 && wr == 0 && stat(st, &sb) != 0 && stat(tp, &sb) != 0 && y && n2 == n && same_as_saved(d, y, n),
        "written through MDJ/mdj_cues_dat.tmp (the stale one taken over), nothing left beside ANLZ0000.DAT, the file rekordbox's bytes again");
    mkdir(st, 0755);
    r = mdj_anlz_read_for_write(p, 0, 0, &b, &bn);
    mdj_cues_t X;
    memset(&X, 0, sizeof X);
    X.c[0].type = 1;
    X.c[0].time_ms = 1000;
    X.n = 1;
    wr = r == 0 ? mdj_anlz_write_cues(p, b, bn, &X, 0, md, 0) : r;
    free(b);
    long n3 = 0;
    uint8_t *z = slurp(p, &n3);
    CHECK(wr == -1 && z && n3 == n2 && !memcmp(z, y, (size_t)n2) && stat(tp, &sb) != 0,
          "no temp file to be had (a directory in its place): the write fails, the file left as it was");
    rmdir(st);
    free(d);
    free(y);
    free(z);
  }
  printf(
      "[%d] the order of a replace on the stick (Addendum 58 review findings F2, F3): the old file held across the rename, the temp's folder fsync'd, then the renamed file (its new entry), then the old file let go; the pair's two temp files written before either is renamed\n",
      pairs + 9);
  char osd[600], omd[620], oad[620], odp[660], oep[660], otd[700], ote[700];
  snprintf(osd, sizeof osd, "%s/orderstick", outdir);
  snprintf(omd, sizeof omd, "%s/MDJ", osd);
  snprintf(oad, sizeof oad, "%s/PIONEER", osd);
  mkdir(osd, 0755);
  mkdir(omd, 0755);
  mkdir(oad, 0755);
  snprintf(odp, sizeof odp, "%s/ANLZ0000.DAT", oad);
  snprintf(oep, sizeof oep, "%s/ANLZ0000.EXT", oad);
  snprintf(otd, sizeof otd, "%s/mdj_cues_dat.tmp", omd);
  snprintf(ote, sizeof ote, "%s/mdj_cues_ext.tmp", omd);
  rmdir(otd);
  rmdir(ote);
  long odn = 0, oen = 0;
  uint8_t *od0 = slurp(argv[2], &odn), *oe0 = slurp(argv[3], &oen);
  mdj_cues_t OL;
  load_pair(argv[2], argv[3], &OL, 0);
  {
    int w = od0 && oe0 && write_file(odp, od0, odn) == 0 && write_file(oep, oe0, oen) == 0;
    /* an edit: one more memory cue */
    mdj_cues_t O = OL;
    mdj_cue_t *m = &O.c[O.n++];
    memset(m, 0, sizeof *m);
    m->type = 1;
    m->time_ms = 45000;
    mdj_anlz_file_t F[2];
    memset(F, 0, sizeof F);
    snprintf(F[0].path, sizeof F[0].path, "%s", odp);
    snprintf(F[1].path, sizeof F[1].path, "%s", oep);
    F[0].fp = w ? mdj_anlz_fp(od0, odn) : 1;
    F[1].fp = w ? mdj_anlz_fp(oe0, oen) : 1;
    uint8_t *d[2] = {0, 0};
    long n[2] = {0, 0};
    int r0 = mdj_anlz_read_for_write(odp, F[0].fp, F[0].alt, &d[0], &n[0]),
        r1 = mdj_anlz_read_for_write(oep, F[1].fp, F[1].alt, &d[1], &n[1]);
    int res[2] = {9, 9}, err = -1;
    rec_start(-1);
    int wr = mdj_anlz_write_pair(F, d, n, &O, omd, res, &err);
    rec_on = 0;
    int first = rec_find(0, R_RENAME, 0, 0);
    CHECK(w && r0 == 0 && r1 == 0 && wr == 0 && res[0] == 0 && res[1] == 0 && err == 0,
          "the pair written back (DAT %d, EXT %d)", res[0], res[1]);
    CHECK(first > 0 && rec_staged_before(otd, first) && rec_staged_before(ote, first),
          "both temp files, MDJ/mdj_cues_dat.tmp and mdj_cues_ext.tmp, written and fsync'd before the first rename");
    CHECK(
        rec_replace_ok(otd, odp) && rec_replace_ok(ote, oep),
        "each replace in order: the old file open across the rename, MDJ/ fsync'd, the renamed file opened and fsync'd, the old file closed, its folder fsync'd (%d calls)",
        rec_n);
    long yn = 0;
    uint8_t *y = slurp(odp, &yn);
    struct stat sb;
    CHECK(y && F[0].fp == mdj_anlz_fp(y, yn) && !F[0].alt && !F[1].alt && stat(otd, &sb) != 0 && stat(ote, &sb) != 0,
          "the fingerprints follow the written files, none kept from before; no temp file left");
    free(y);
    free(d[0]);
    free(d[1]);
    char sp[700], stt[720];
    snprintf(sp, sizeof sp, "%s/mdj_settings.txt", omd);
    snprintf(stt, sizeof stt, "%s.tmp", sp);
    remove(sp);
    mdj_settings_t st;
    mdj_settings_defaults(&st);
    snprintf(st.path, sizeof st.path, "%s", sp);
    /* the first save: no file before it */
    int s0 = mdj_settings_save(&st);
    st.zoom_i = 3;
    rec_start(-1);
    int s1 = mdj_settings_save(&st);
    rec_on = 0;
    mdj_settings_t st2;
    mdj_settings_defaults(&st2);
    int nk = mdj_settings_load(&st2, sp);
    CHECK(s0 == 0 && s1 == 0 && rec_replace_ok(stt, sp) && nk == 40 && st2.zoom_i == 3 && stat(stt, &sb) != 0,
          "the settings file replaced in the same order (MDJ/mdj_settings.txt: %d keys read back)", nk);
  }

  printf(
      "[%d] a pair that cannot be written whole changes neither file (Addendum 58 review finding F3: on a nearly full stick the EXT's temp failed after the DAT was renamed)\n",
      pairs + 10);
  for (int k = 0; k < 2; k++) {
    int w = write_file(odp, od0, odn) == 0 && write_file(oep, oe0, oen) == 0;
    /* that temp file cannot be had (a folder in its place) */
    const char *tk = k ? ote : otd;
    mkdir(tk, 0755);
    mdj_anlz_file_t F[2];
    memset(F, 0, sizeof F);
    snprintf(F[0].path, sizeof F[0].path, "%s", odp);
    snprintf(F[1].path, sizeof F[1].path, "%s", oep);
    F[0].fp = mdj_anlz_fp(od0, odn);
    F[1].fp = mdj_anlz_fp(oe0, oen);
    uint8_t *d[2] = {0, 0};
    long n[2] = {0, 0};
    mdj_anlz_read_for_write(odp, F[0].fp, 0, &d[0], &n[0]);
    mdj_anlz_read_for_write(oep, F[1].fp, 0, &d[1], &n[1]);
    mdj_cues_t X;
    memset(&X, 0, sizeof X);
    X.c[0].type = 1;
    X.c[0].time_ms = 1000;
    X.n = 1;
    int res[2] = {9, 9}, err = 0;
    rec_start(-1);
    int wr = mdj_anlz_write_pair(F, d, n, &X, omd, res, &err);
    rec_on = 0;
    long yd = 0, ye = 0;
    uint8_t *y1 = slurp(odp, &yd), *y2 = slurp(oep, &ye);
    struct stat sb;
    CHECK(
        w && wr == -1 && res[k] == -1 && res[!k] == -4 && err == EISDIR && rec_find(0, R_RENAME, 0, 0) < 0 && y1 &&
            yd == odn && !memcmp(y1, od0, (size_t)odn) && y2 && ye == oen && !memcmp(y2, oe0, (size_t)oen) &&
            stat(k ? otd : ote, &sb) != 0 && F[0].fp == mdj_anlz_fp(od0, odn) && F[1].fp == mdj_anlz_fp(oe0, oen),
        "the %s's temp file cannot be written: nothing renamed, both files as they were, the other temp removed (DAT %d, EXT %d: %s)",
        k ? "EXT" : "DAT", res[0], res[1], strerror(err));
    if (k) {
      int rm = rec_find(0, R_REMOVE, otd, 0);
      CHECK(
          rm >= 0 && rec_ev[rm].ret == 0 && rec_find_dirsync(rm, omd, 0) > rm,
          "the DAT's temp, written, removed and then MDJ/ fsync'd (its entry off the stick before the FAT frees its clusters: left to the remount, the FAT went first)");
    }
    free(y1);
    free(y2);
    free(d[0]);
    free(d[1]);
    rmdir(tk);
  }
  {
    /* the DAT temp's own fsync fails */
    int w = write_file(odp, od0, odn) == 0 && write_file(oep, oe0, oen) == 0;
    mdj_anlz_file_t F[2];
    memset(F, 0, sizeof F);
    snprintf(F[0].path, sizeof F[0].path, "%.400s", odp);
    snprintf(F[1].path, sizeof F[1].path, "%.400s", oep);
    F[0].fp = mdj_anlz_fp(od0, odn);
    F[1].fp = mdj_anlz_fp(oe0, oen);
    uint8_t *d[2] = {0, 0};
    long n[2] = {0, 0};
    mdj_anlz_read_for_write(odp, F[0].fp, 0, &d[0], &n[0]);
    mdj_anlz_read_for_write(oep, F[1].fp, 0, &d[1], &n[1]);
    mdj_cues_t X;
    memset(&X, 0, sizeof X);
    X.c[0].type = 1;
    X.c[0].time_ms = 1000;
    X.n = 1;
    int res[2] = {9, 9}, err = 0;
    rec_start(-1);
    rec_fail_file = 0;
    int wr = mdj_anlz_write_pair(F, d, n, &X, omd, res, &err);
    rec_on = 0;
    long yd = 0, ye = 0;
    uint8_t *y1 = slurp(odp, &yd), *y2 = slurp(oep, &ye);
    struct stat sb;
    int rm = rec_find(0, R_REMOVE, otd, 0);
    CHECK(
        w && wr == -1 && res[0] == -1 && res[1] == -4 && err == EIO && rec_find(0, R_RENAME, 0, 0) < 0 && y1 &&
            yd == odn && !memcmp(y1, od0, (size_t)odn) && y2 && ye == oen && !memcmp(y2, oe0, (size_t)oen) &&
            stat(otd, &sb) != 0 && stat(ote, &sb) != 0 && rm >= 0 && rec_find_dirsync(rm, omd, 0) > rm,
        "the DAT temp's own fsync fails: nothing renamed, both files as they were, the temp removed and MDJ/ fsync'd after it (DAT %d, EXT %d: %s)",
        res[0], res[1], strerror(err));
    free(y1);
    free(y2);
    free(d[0]);
    free(d[1]);
  }

  printf(
      "[%d] a replace not known to be on the stick (Addendum 58 review finding F15, and the check of F2): a folder fsync fails, as a pull fails it — the old file stays open until the stick is synced (its clusters allocated), the folder is fsync'd once more, the DAT is still replaced, and the next write takes the file before it too, and nothing else\n",
      pairs + 11);
  {
    int w = write_file(odp, od0, odn) == 0 && write_file(oep, oe0, oen) == 0;
    mdj_cues_t O = OL;
    mdj_cue_t *m = &O.c[O.n++];
    memset(m, 0, sizeof *m);
    m->type = 1;
    m->time_ms = 47000;
    mdj_anlz_file_t F[2];
    memset(F, 0, sizeof F);
    snprintf(F[0].path, sizeof F[0].path, "%s", odp);
    snprintf(F[1].path, sizeof F[1].path, "%s", oep);
    F[0].fp = mdj_anlz_fp(od0, odn);
    F[1].fp = mdj_anlz_fp(oe0, oen);
    uint8_t *d[2] = {0, 0};
    long n[2] = {0, 0};
    mdj_anlz_read_for_write(odp, F[0].fp, 0, &d[0], &n[0]);
    mdj_anlz_read_for_write(oep, F[1].fp, 0, &d[1], &n[1]);
    int res[2] = {9, 9}, err = 0;
    /* the first folder fsync fails: MDJ/'s, after the first rename, the EXT's */
    rec_start(0);
    int wr = mdj_anlz_write_pair(F, d, n, &O, omd, res, &err);
    int held = mdj_replace_held();
    rec_on = 0;
    uint64_t was = mdj_anlz_fp(oe0, oen);
    CHECK(
        w && wr == 0 && res[1] == 1 && res[0] == 0 && err == EIO && F[1].alt == was && F[1].fp && F[1].fp != was &&
            !F[0].alt,
        "the EXT replaced, not known to be on the stick (res %d, %s): its fingerprint and the one before it kept; the DAT's replace whole (res %d), one kept",
        res[1], strerror(err), res[0]);
    int ren = rec_find(0, R_RENAME, ote, oep), bad = -1;
    for (int i = ren + 1; ren >= 0 && i < rec_n; i++)
      if (rec_ev[i].op == R_FSYNC && rec_ev[i].ret < 0) {
        bad = i;
        break;
      }
    int reopen = bad < 0 ? -1 : rec_find(bad, R_OPEN, oep, 0), dat2 = rec_find(0, R_RENAME, otd, odp),
        again = bad < 0 ? -1 : rec_find_dirsync(bad + 1, omd, 0);
    CHECK(
        bad > ren && again > bad && dat2 > again && (reopen < 0 || reopen > dat2),
        "after the failed folder fsync, MDJ/ is fsync'd once more (a failure that wrote nothing: the temp's entry off the stick before anything writes the new one) and the renamed EXT is not fsync'd (its entry written while the temp's may still be on the stick: two entries, one chain)");
    int ho = rec_held_open(oep), hfd = ho < 0 ? -1 : rec_ev[ho].fd;
    CHECK(
        held == 1 && ho >= 0 && ho < ren && rec_replace_ok(otd, odp),
        "the EXT's old file stays open — its clusters allocated in every FAT the DAT's fsyncs write (they were freed at once, and the DAT's MDJ/ fsync wrote them free under the EXT's old entry) — and the DAT's replace keeps its own order (%d held)",
        held);
    rec_start(-1);
    mdj_replace_release();
    rec_on = 0;
    CHECK(mdj_replace_held() == 0 && rec_n == 1 && rec_ev[0].op == R_CLOSE && rec_ev[0].fd == hfd,
          "mdj_replace_release lets it go (the player calls it after the read-only remount has synced the stick)");
    long yn = 0;
    uint8_t *y = slurp(oep, &yn), *b = 0;
    long bn = 0;
    int a1 = y ? mdj_anlz_read_for_write(oep, F[1].fp, F[1].alt, &b, &bn) : 9;
    free(b);
    /* the stick kept the old file: the rename never landed */
    int a2 = write_file(oep, oe0, oen) == 0 ? mdj_anlz_read_for_write(oep, F[1].fp, F[1].alt, &b, &bn) : 9;
    free(b);
    /* a third file */
    long xn = 0;
    uint8_t *x = mdj_anlz_rewrite_cues(oe0, oen, &OL, MDJ_FILE_EXT, &xn);
    if (x && xn > 40)
      x[xn - 1] ^= 0x5a;
    int a3 = x && write_file(oep, x, xn) == 0 ? mdj_anlz_read_for_write(oep, F[1].fp, F[1].alt, &b, &bn) : 9;
    free(b);
    CHECK(a1 == 0 && a2 == 0 && a3 == -2,
          "the next write takes the new file (%d) and the old one (%d), and refuses a third (%d)", a1, a2, a3);
    mdj_anlz_file_t G = F[0];
    mdj_anlz_unsure(&G, od0, odn);
    CHECK(G.fp == F[0].fp && G.alt == mdj_anlz_fp(od0, odn),
          "the read-only remount fails after a write: the file before it is accepted too (mdj_anlz_unsure)");
    free(y);
    free(x);
    free(d[0]);
    free(d[1]);
  }
  for (int c = 0; c < 3; c++) {
    int w = write_file(odp, od0, odn) == 0 && write_file(oep, oe0, oen) == 0;
    mdj_cues_t O = OL;
    mdj_cue_t *m = &O.c[O.n++];
    memset(m, 0, sizeof *m);
    m->type = 1;
    m->time_ms = 49000;
    mdj_anlz_file_t F[2];
    memset(F, 0, sizeof F);
    snprintf(F[0].path, sizeof F[0].path, "%.400s", odp);
    snprintf(F[1].path, sizeof F[1].path, "%.400s", oep);
    F[0].fp = mdj_anlz_fp(od0, odn);
    F[1].fp = mdj_anlz_fp(oe0, oen);
    uint8_t *d[2] = {0, 0};
    long n[2] = {0, 0};
    mdj_anlz_read_for_write(odp, F[0].fp, 0, &d[0], &n[0]);
    mdj_anlz_read_for_write(oep, F[1].fp, 0, &d[1], &n[1]);
    /* c 0: the renamed EXT's fsync fails (the file fsyncs: the DAT temp, the EXT temp, then the renamed EXT); c 1: the
     * DAT's MDJ/ fsync (the folder fsyncs: the EXT's MDJ/ and P000/00000D32/, then the DAT's MDJ/); c 2: every folder
     * fsync from the EXT's MDJ/ on */
    int res[2] = {9, 9}, err = 0;
    rec_start(c == 1 ? 2 : -1);
    if (c == 0)
      rec_fail_file = 2;
    if (c == 2)
      rec_fail_from = 0;
    int wr = mdj_anlz_write_pair(F, d, n, &O, omd, res, &err), held = mdj_replace_held();
    rec_on = 0;
    int ok = 1;
    for (int k = 0; k < 2; k++) {
      int un = c == 2 || c == !k;
      const char *hp = k ? oep : odp;
      int ho = rec_held_open(hp), hr = rec_find(0, R_RENAME, k ? ote : otd, hp), hf = -1;
      for (int i = hr + 1; hr >= 0 && i < rec_n; i++)
        if (rec_ev[i].op == R_FSYNC && rec_ev[i].ret < 0) {
          hf = i;
          break;
        }
      int again = hf < 0 ? -1 : rec_find_dirsync(hf + 1, omd, 9), nxt = k ? rec_find(0, R_RENAME, otd, odp) : rec_n;
      /* held, the folder once more before the next rename */
      if (un)
        ok = ok && res[k] == 1 && ho >= 0 && ho < hr && hf > hr && again > hf && again < nxt &&
             F[k].alt == mdj_anlz_fp(d[k], n[k]);
      else
        ok = ok && res[k] == 0 && ho < 0 && !F[k].alt && rec_replace_ok(k ? ote : otd, hp);
    }
    CHECK(
        w && wr == 0 && err == EIO && held == (c == 2 ? 2 : 1) && ok,
        "%s: the %s not known to be on the stick (DAT %d, EXT %d: %s), its old file held (%d), MDJ/ fsync'd once more after the failure; %s",
        c == 0   ? "the renamed EXT's fsync fails"
        : c == 1 ? "the DAT's MDJ/ fsync fails"
                 : "every folder fsync fails from the EXT's MDJ/ on",
        c == 2 ? "pair"
        : c    ? "DAT"
               : "EXT",
        res[0], res[1], strerror(err), held, c == 2 ? "both replaced" : "the other file's replace whole");
    mdj_replace_release();
    free(d[0]);
    free(d[1]);
  }
  {
    char sp[700];
    snprintf(sp, sizeof sp, "%.600s/mdj_settings.txt", omd);
    mdj_settings_t st;
    mdj_settings_defaults(&st);
    snprintf(st.path, sizeof st.path, "%.250s", sp);
    int s0 = mdj_settings_save(&st);
    st.zoom_i = 2;
    mdj_settings_touch(&st, 1);
    rec_start(0);
    int s1 = mdj_settings_save(&st);
    int held = mdj_replace_held();
    rec_on = 0;
    int ho = rec_held_open(sp);
    mdj_settings_t st2;
    mdj_settings_defaults(&st2);
    int nk = mdj_settings_load(&st2, sp);
    CHECK(
        s0 == 0 && s1 == 1 && st.dirty == 1 && held == 1 && ho >= 0 && nk == 40 && st2.zoom_i == 2,
        "the settings file's folder fsync fails: replaced (%d keys) but not known to be on the stick, so not saved: the save says so (%d) and the change stays pending (%d), as the cue pair's same state (release A59: the ninth review's stick-2; it was counted saved), the old file held open until the read-only remount",
        nk, s1, st.dirty);
    mdj_replace_release();
  }

  printf(
      "[%d] the file the track was loaded from is gone (Addendum 58 review finding F14): another stick, as other bytes are\n",
      pairs + 12);
  {
    char gp[700], np[700], nq[720], ep[700];
    snprintf(gp, sizeof gp, "%s/gone.DAT", outdir);
    remove(gp);
    snprintf(np, sizeof np, "%s/notadir.bin", outdir);
    snprintf(nq, sizeof nq, "%s/x.DAT", np);
    snprintf(ep, sizeof ep, "%s/empty.bin", outdir);
    uint8_t one = 1;
    int w = write_file(np, &one, 1) == 0 && write_file(ep, &one, 0) == 0;
    uint8_t *b = 0;
    long bn = 0;
    int a = mdj_anlz_read_for_write(gp, 12345, 0, &b, &bn), z = mdj_anlz_read_for_write(gp, 0, 0, &b, &bn),
        q = mdj_anlz_read_for_write(nq, 12345, 0, &b, &bn), e = mdj_anlz_read_for_write(ep, 12345, 0, &b, &bn);
    CHECK(
        w && a == -2 && z == 1 && q == -2 && e == -1 && !b,
        "a fingerprinted file now absent: -2 (%d; its folder a file: %d), as another file; unchecked: absent, 1 (%d); empty: unreadable, -1 (%d)",
        a, q, z, e);
  }

  printf(
      "[%d] two memory points at one position keep their own comments and colours through a write-back (Addendum 58 review finding F12)\n",
      pairs + 13);
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c;
    c = &C.c[C.n++];
    c->hot = 1;
    c->type = 1;
    c->time_ms = 10000;
    c->has_rgb = 1;
    c->r = 0x1a;
    c->g = 0xff;
    c->color_code = 0x16;
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 90000;
    c->color_id = 1;
    c->has_rgb = 1;
    c->r = 0x10;
    c->g = 0x20;
    c->b = 0x30;
    c->color_code = 0x01;
    snprintf(c->comment, sizeof c->comment, "Take 1");
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 90000;
    c->color_id = 5;
    c->has_rgb = 1;
    c->r = 0x50;
    c->g = 0x60;
    c->b = 0x70;
    c->color_code = 0x05;
    snprintf(c->comment, sizeof c->comment, "Take 2");
    c = &C.c[C.n++];
    c->type = 2;
    c->time_ms = 120000;
    c->loop_ms = 124000;
    c->loop_beats = 8;
    c->loop_den = 1;
    snprintf(c->comment, sizeof c->comment, "Loop 1");
    c = &C.c[C.n++];
    c->type = 2;
    c->time_ms = 120000;
    c->loop_ms = 124000;
    c->loop_beats = 8;
    c->loop_den = 1;
    c->color_id = 2;
    snprintf(c->comment, sizeof c->comment, "Loop 2");
    /* 1 ms apart, the later one listed first */
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 150001;
    snprintf(c->comment, sizeof c->comment, "B");
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 150000;
    snprintf(c->comment, sizeof c->comment, "A");
    long od = 0, oe = 0, od2 = 0, oe2 = 0;
    uint8_t *o1 = od0 ? mdj_anlz_rewrite_cues(od0, odn, &C, 0, &od) : 0,
            *o2 = oe0 ? mdj_anlz_rewrite_cues(oe0, oen, &C, 1, &oe) : 0;
    /* DAT then EXT, as the player loads */
    mdj_cues_t R;
    memset(&R, 0, sizeof R);
    if (o1)
      mdj_cues_load(&R, o1, od);
    if (o2)
      mdj_cues_load(&R, o2, oe);
    CHECK(o1 && o2 && R.n == 7 && R.lost == 0 && R.odd == 0 && mdj_deck_cues_lost(&R, 44100, 0) == 0,
          "rekordbox's layout read back whole (%d entries)", R.n);
    mdj_cues_t G;
    mdj_grid_t g;
    load_pair(argv[2], argv[3], &G, &g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, 44100 * 400, 44100, g);
    mdj_deck_load_cues(dk, &R);
    /* an unrelated edit: hot cue C stored at 30 s */
    dk->quantize = 0;
    mdj_deck_seek(dk, 44100 * 30);
    mdj_hot_press(dk, 2, 0);
    mdj_cues_t E;
    mdj_deck_export_cues(dk, &R, &E);
    int once = 1;
    for (int i = 1; i < R.n; i++)
      once = once && count_eq(&E, &R.c[i]) == 1;
    CHECK(
        E.n == 8 && once && mdj_cues_find(&E, 3, 0) >= 0,
        "exported with hot cue C added: each memory entry once, as it was (Take 1 colour 1, Take 2 colour 5, Loop 1, Loop 2, A at 150000, B at 150001)");
    uint8_t *p1 = o1 ? mdj_anlz_rewrite_cues(o1, od, &E, 0, &od2) : 0,
            *p2 = o2 ? mdj_anlz_rewrite_cues(o2, oe, &E, 1, &oe2) : 0;
    mdj_cues_t R2;
    memset(&R2, 0, sizeof R2);
    if (p1)
      mdj_cues_load(&R2, p1, od2);
    if (p2)
      mdj_cues_load(&R2, p2, oe2);
    once = 1;
    for (int i = 1; i < R.n; i++)
      once = once && count_eq(&R2, &R.c[i]) == 1;
    CHECK(
        p1 && p2 && R2.n == 8 && once,
        "written back and read again: the same (%d entries; before, the second of each pair came back as a copy of the first)",
        R2.n);
    mdj_deck_free(dk);
    free(dk);
    free(g.b);
    free(o1);
    free(o2);
    free(p1);
    free(p2);
  }
  {
    /* the exact match before the 1 ms tolerance */
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c;
    /* listed first */
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 1001;
    c->color_id = 3;
    snprintf(c->comment, sizeof c->comment, "Two");
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 1000;
    c->color_id = 1;
    snprintf(c->comment, sizeof c->comment, "One");
    mdj_grid_t g;
    memset(&g, 0, sizeof g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, 44100 * 400, 44100, g);
    mdj_deck_load_cues(dk, &C);
    /* DELETE at 1001 ms: the point 'Two' */
    mdj_deck_seek(dk, 44144);
    int del = mdj_mem_delete(dk);
    mdj_cues_t E;
    mdj_deck_export_cues(dk, &C, &E);
    CHECK(
        dk->mem_n == 1 && del >= 0 && E.n == 1 && count_eq(&E, &C.c[1]) == 1,
        "two memory cues 1 ms apart, 'Two' (1001 ms) listed before 'One' (1000 ms), 'Two' deleted: 'One' is written back, not 'Two' in its place (%d left, '%s' at %u ms)",
        E.n, E.n ? E.c[0].comment : "", E.n ? E.c[0].time_ms : 0);
    mdj_deck_free(dk);
    free(dk);
  }

  printf(
      "[%d] MEMORY where a cue and a loop share a position (Addendum 58 review finding F12): the point already there changes nothing, and a cue never turns a loop into a cue\n",
      pairs + 14);
  {
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c;
    /* the loop listed first */
    c = &C.c[C.n++];
    c->type = 2;
    c->time_ms = 60000;
    c->loop_ms = 64000;
    c->loop_beats = 8;
    c->loop_den = 1;
    snprintf(c->comment, sizeof c->comment, "DROP");
    c = &C.c[C.n++];
    c->type = 1;
    c->time_ms = 60000;
    snprintf(c->comment, sizeof c->comment, "Intro");
    c = &C.c[C.n++];
    c->type = 2;
    c->time_ms = 70000;
    c->loop_ms = 72000;
    c->loop_beats = 4;
    c->loop_den = 1;
    snprintf(c->comment, sizeof c->comment, "L70");
    mdj_cues_t G;
    mdj_grid_t g;
    load_pair(argv[2], argv[3], &G, &g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, 44100 * 400, 44100, g);
    mdj_deck_load_cues(dk, &C);
    uint32_t g0 = dk->cue_gen;
    dk->cue = mdj_ms2f(dk, 60000);
    dk->loop_active = 0;
    int k = mdj_mem_store(dk);
    int loops = 0;
    for (int i = 0; i < dk->mem_n; i++)
      loops += dk->mem_out[i] != MDJ_NOCUE;
    mdj_cues_t E;
    mdj_deck_export_cues(dk, &C, &E);
    int keep = count_eq(&E, &C.c[0]) == 1 && count_eq(&E, &C.c[1]) == 1;
    CHECK(
        k >= 0 && dk->mem_out[k] == MDJ_NOCUE && dk->cue_gen == g0 && dk->mem_n == 3 && loops == 2 && keep,
        "MEMORY on the cue at 60 s: nothing changes (the loop 'DROP' and the cue 'Intro' both exported as they were)");
    dk->cue = mdj_ms2f(dk, 70000);
    k = mdj_mem_store(dk);
    loops = 0;
    for (int i = 0; i < dk->mem_n; i++)
      loops += dk->mem_out[i] != MDJ_NOCUE;
    mdj_deck_export_cues(dk, &C, &E);
    CHECK(k >= 0 && dk->mem_out[k] == MDJ_NOCUE && dk->mem_n == 4 && loops == 2 && count_eq(&E, &C.c[2]) == 1 &&
              dk->cue_gen == g0 + 1,
          "MEMORY with a cue at 70 s, where only the loop 'L70' is: a memory cue added beside it, the loop kept");
    mdj_deck_free(dk);
    free(dk);
    free(g.b);
  }

  printf(
      "[%d] what a write-back would change is counted (Addendum 58 review findings F12, F33): a loop that ends where it starts, a type other than cue and loop, and every byte the writer does not model\n",
      pairs + 15);
  {
    mdj_cues_t L;
    int od = 0;
    memset(&L, 0, sizeof L);
    L.c[0].type = 2;
    L.c[0].time_ms = 100000;
    L.c[0].loop_ms = 104000;
    L.n = 1;
    int t0 = mdj_deck_cues_lost(&L, 44100, &od), o0 = od;
    memset(&L, 0, sizeof L);
    L.c[0].type = 2;
    L.c[0].time_ms = 100000;
    L.c[0].loop_ms = 100000;
    L.n = 1;
    int t1 = mdj_deck_cues_lost(&L, 44100, &od), o1 = od;
    memset(&L, 0, sizeof L);
    L.c[0].hot = 2;
    L.c[0].type = 2;
    L.c[0].time_ms = 5000;
    L.c[0].loop_ms = 4000;
    L.n = 1;
    int t2 = mdj_deck_cues_lost(&L, 44100, &od), o2 = od;
    memset(&L, 0, sizeof L);
    L.c[0].type = 3;
    L.c[0].time_ms = 5000;
    L.n = 1;
    int t3 = mdj_deck_cues_lost(&L, 44100, &od), o3 = od;
    CHECK(
        t0 == 0 && o0 == 0 && t1 == 1 && o1 == 1 && t2 == 1 && o2 == 1 && t3 == 1 && o3 == 1,
        "a memory loop and a hot loop ending where or before they start, a type-3 entry: each counted, as not a limit (a plain loop: %d)",
        t0);
    /* stick-8: a cue time or loop end the deck's 32-bit frame cannot hold (past ~2^32 frames, ~27 h at 44.1 kHz):
     * counted odd (FILE DAMAGED), so it is not written back elsewhere without rekordbox's metadata (the reviewer's
     * exp/bigtime.c) */
    /* a memory cue past the range */
    memset(&L, 0, sizeof L);
    L.c[0].type = 1;
    L.c[0].time_ms = 0xFFFFFF00u;
    L.n = 1;
    int t4 = mdj_deck_cues_lost(&L, 44100, &od), o4 = od;
    /* a loop whose end is past the range */
    memset(&L, 0, sizeof L);
    L.c[0].type = 2;
    L.c[0].time_ms = 5000;
    L.c[0].loop_ms = 0xFFFFFF00u;
    L.n = 1;
    int t5 = mdj_deck_cues_lost(&L, 44100, &od), o5 = od;
    /* one good, one past: only the bad counted */
    memset(&L, 0, sizeof L);
    L.c[0].hot = 1;
    L.c[0].type = 1;
    L.c[0].time_ms = 5000;
    L.c[1].type = 1;
    L.c[1].time_ms = 0xFFFFFF00u;
    L.n = 2;
    int t6 = mdj_deck_cues_lost(&L, 44100, &od), o6 = od;
    CHECK(
        t4 == 1 && o4 == 1 && t5 == 1 && o5 == 1 && t6 == 1 && o6 == 1 && mdj_cue_ms_holds(5000, 44100) &&
            !mdj_cue_ms_holds(0xFFFFFF00u, 44100),
        "a cue time or loop end past the deck's 32-bit frame (stick-8): each counted odd (%d %d %d), a normal time held",
        t4, t5, t6);
    /* the reader, on one-tag files: each entry as the writer writes it, then one change the writer would not give
     * back */
    static uint8_t f[4096];
    uint8_t e[MDJ_PCP2_MAX + 8], x[64];
    mdj_cue_t m;
    memset(&m, 0, sizeof m);
    m.type = 1;
    m.time_ms = 1000;
    snprintf(m.comment, sizeof m.comment, "Vocal");
    uint32_t el = mdj_pcp2_put(e, &m, 0);
    int lost = 0, lo = 0, bad = 0, ctl;
    ctl = odd_of(f, one_tag(f, "PCO2", 0, 1, e, el, 0), &lost, &lo);
    bad |= ctl != 0 || lost != 0;
#define ODD1(what, len, ...)                                                                                        \
  do {                                                                                                              \
    int _o = odd_of(f, (len), &lost, &lo);                                                                          \
    if (_o != 1 || lost < 1 || lo < 1) {                                                                            \
      bad = 1;                                                                                                      \
      printf("    not counted: " what " (odd %d, lost %d of which %d not a limit)\n", ##__VA_ARGS__, _o, lost, lo); \
    }                                                                                                               \
  } while (0)
    {
      uint8_t y[sizeof e];
      memcpy(y, e, el);
      mdj_put_be32(y + 0x28, el);
      ODD1("a PCP2 comment running past its entry", one_tag(f, "PCO2", 0, 1, y, el, 0));
    }
    {
      uint8_t y[sizeof e];
      memset(y, 0, sizeof y);
      memcpy(y, e, el);
      mdj_put_be32(y + 8, el + 4);
      ODD1("a PCP2 4 bytes longer than 88 + its comment", one_tag(f, "PCO2", 0, 1, y, el + 4, 0));
    }
    {
      uint8_t y[sizeof e];
      memcpy(y, e, el);
      y[0x1e] = 1;
      ODD1("a non-zero byte at PCP2 0x1e", one_tag(f, "PCO2", 0, 1, y, el, 0));
    }
    {
      uint8_t y[sizeof e];
      memcpy(y, e, el);
      y[el - 1] = 1;
      ODD1("a non-zero byte in the PCP2's last 40", one_tag(f, "PCO2", 0, 1, y, el, 0));
    }
    {
      uint8_t y[sizeof e];
      memcpy(y, e, el);
      mdj_put_be32(y + 0x0c, 0x101);
      ODD1("a PCP2 hot cue number past a byte", one_tag(f, "PCO2", 1, 1, y, el, 0));
    }
    {
      uint8_t y[2 * sizeof e];
      memcpy(y, e, el);
      memcpy(y + el, e, el);
      ODD1("a PCO2 holding two entries, its count saying one", one_tag(f, "PCO2", 0, 1, y, 2 * el, 0));
    }
    mdj_pcpt_put(x, &m, 0, MDJ_NO_LINKS);
    ctl = odd_of(f, one_tag(f, "PCOB", 0, 1, x, 56, 0), &lost, &lo);
    bad |= ctl != 0 || lost != 0;
    {
      uint8_t y[64];
      memcpy(y, x, 56);
      mdj_put_be32(y + 8, 0x2c);
      ODD1("a PCPT of 0x2c bytes", one_tag(f, "PCOB", 0, 1, y, 0x2c, 0));
    }
    {
      uint8_t y[64];
      memcpy(y, x, 56);
      y[0x1d] = 1;
      ODD1("a non-zero byte at PCPT 0x1d", one_tag(f, "PCOB", 0, 1, y, 56, 0));
    }
    {
      uint8_t y[64];
      memcpy(y, x, 56);
      mdj_put_be32(y + 0x10, 0x104);
      ODD1("a PCPT status past a byte", one_tag(f, "PCOB", 0, 1, y, 56, 0));
    }
    {
      uint8_t y[64];
      memcpy(y, x, 56);
      mdj_put_be32(y + 0x24, 0);
      ODD1("a PCPT cue whose loop end is 0, not ffffffff", one_tag(f, "PCOB", 0, 1, y, 56, 0));
    }
    ODD1("a PCOB with a 16-byte header (skipped by the reader, dropped by a rewrite)",
         one_tag(f, "PCOB", 0, 1, x, 56, 0x10));
    for (int hot = 0; hot < 2; hot++) {
      long n = one_tag(f, "PCOB", (uint32_t)hot, 1, x, 56, 0);
      mdj_put_be32(f + 0x1c + 0x14, !hot);
      ODD1("a PCOB header (type %d) whose last word is %d: not ffffffff, nor a memory list's last entry", n, hot, !hot);
    }
    CHECK(
        !bad,
        "each counted once, as not a limit (the FILE DAMAGED toast), and the same entries as the writer writes them none");
#undef ODD1
  }

  printf(
      "[%d] the switches as people write them (Addendum 58 review finding F13): MDJ_READONLY* in the stick root, any case or extension; cue_write with a BOM, blanks and any case\n",
      pairs + 16);
  {
    const char *nm[] = {"MDJ_READONLY",   "MDJ_READONLY.txt", "mdj_readonly.TXT",
                        "._MDJ_READONLY", "MDJ_READ.txt",     "XMDJ_READONLY"};
    const int want[] = {1, 1, 1, 0, 0, 0};
    int ok = 1;
    for (int i = 0; i < 6; i++) {
      char d[640], p[700];
      snprintf(d, sizeof d, "%s/marker%d", outdir, i);
      mkdir(d, 0755);
      snprintf(p, sizeof p, "%s/%s", d, nm[i]);
      write_file(p, (const uint8_t *)"", 0);
      int h = mdj_dir_has_marker(d, "MDJ_READONLY");
      if (h != want[i]) {
        ok = 0;
        printf("    '%s': %d\n", nm[i], h);
      }
    }
    char d[640], p[700];
    snprintf(d, sizeof d, "%s/marker6", outdir);
    mkdir(d, 0755);
    snprintf(p, sizeof p, "%s/MDJ_STOCK.txt", d);
    write_file(p, (const uint8_t *)"", 0);
    {
      char nd[700];
      snprintf(nd, sizeof nd, "%s/no_such_root", outdir);
      char fl[700];
      snprintf(fl, sizeof fl, "%s/MDJ_STOCK.txt", d);
      CHECK(
          mdj_dir_readonly(nd) == 1 && mdj_dir_readonly(fl) == 1 && mdj_dir_readonly(outdir) == 0 &&
              mdj_dir_readonly(d) == 0,
          "MDJ_READONLY fails closed (second review S21): a root that does not exist or is not a folder reads as read-only; a folder without the marker does not");
      rec_readdir_fail = 1;
      int ro = mdj_dir_readonly(d);
      rec_readdir_fail = 0;
      CHECK(
          ro == 1,
          "MDJ_READONLY fails closed when the root's listing fails part-way (readdir EIO; the third review): read-only (%d)",
          ro);
    }
    CHECK(
        ok && mdj_hatch_dir(d) && !mdj_dir_has_marker(d, "MDJ_READONLY"),
        "MDJ_READONLY, MDJ_READONLY.txt, mdj_readonly.TXT match; ._MDJ_READONLY, MDJ_READ.txt, XMDJ_READONLY do not; MDJ_STOCK.txt is still the hatch's");
    const char *txt = "\xef\xbb\xbf"
                      "Cue_Write = 0\r\n ZOOM\t=\t3\n# cue_write=1\ncue write=1\ncue_write\ncue_write=x\nwave =2 \n";
    snprintf(p, sizeof p, "%s/marker6/s.txt", outdir);
    write_file(p, (const uint8_t *)txt, (long)strlen(txt));
    mdj_settings_t S;
    mdj_settings_defaults(&S);
    int n = mdj_settings_load(&S, p);
    CHECK(
        n == 3 && S.cue_write == 0 && S.zoom_i == 3 && S.wave_mode == 2,
        "a BOM, 'Cue_Write = 0' (CRLF), ' ZOOM\\t=\\t3', 'wave =2 ': %d keys, cue_write %d, zoom %d, wave %d; a comment, a key with a blank in it, no '=', no number: ignored",
        n, S.cue_write, S.zoom_i, S.wave_mode);
    char k[32];
    int v = 7;
    const char *rest;
    int r1 = mdj_kv_parse("CUE_WRITE=0", k, sizeof k, &v, &rest), k1 = !strcmp(k, "cue_write") && v == 0;
    int r2 = mdj_kv_parse("\xef\xbb\xbf", k, sizeof k, &v, &rest),
        r3 = mdj_kv_parse("a_key_that_is_far_too_long_for_it=1", k, sizeof k, &v, &rest);
    CHECK(r1 == 1 && k1 && r2 == 0 && r3 == 0,
          "CUE_WRITE=0 reads as cue_write 0; a BOM alone, and a key longer than the buffer, are no line");
  }

  printf(
      "[%d] a temp file that is a device (Addendum 58 second review S17): the settings save and the cue pair's stage judge the temp's descriptor before they write to it -- a symlink at its name to /dev/null or /dev/zero is refused (EACCES) and left as it is, nothing renamed\n",
      pairs + 17);
  {
    char sd[600], md[620], p[640], t[660], st[640];
    struct stat sb;
    snprintf(sd, sizeof sd, "%s/devtmp", outdir);
    snprintf(md, sizeof md, "%s/MDJ", sd);
    mkdir(sd, 0755);
    mkdir(md, 0755);
    snprintf(p, sizeof p, "%s/s.txt", md);
    snprintf(t, sizeof t, "%s.tmp", p);
    write_file(p, (const uint8_t *)"zoom=1\n", 7);
    unlink(t);
    int l1 = symlink("/dev/null", t) == 0;
    mdj_settings_t S;
    mdj_settings_defaults(&S);
    int n = mdj_settings_load(&S, p);
    S.zoom_i = 2;
    errno = 0;
    int r = mdj_settings_save(&S), e = errno;
    long pn = 0;
    uint8_t *pb = slurp(p, &pn);
    CHECK(
        l1 && n == 1 && r == -1 && e == EACCES && lstat(t, &sb) == 0 && S_ISLNK(sb.st_mode) && lstat(p, &sb) == 0 &&
            S_ISREG(sb.st_mode) && pb && pn == 7 && !memcmp(pb, "zoom=1\n", 7),
        "the settings file's temp a symlink to /dev/null: refused (save %d, %s), the symlink left, the settings file as it was",
        r, strerror(e));
    free(pb);
    snprintf(st, sizeof st, "%s/mdj_cues_dat.tmp", md);
    unlink(st);
    int l2 = symlink("/dev/zero", st) == 0;
    long dn = 0;
    uint8_t *d = slurp(argv[2], &dn);
    mdj_cues_t O;
    load_pair(argv[2], argv[3], &O, 0);
    uint64_t fp = 0;
    errno = 0;
    r = d ? mdj_anlz_stage_cues(st, d, dn, &O, 0, &fp) : -9;
    e = errno;
    CHECK(l2 && r == -1 && e == EACCES && lstat(st, &sb) == 0 && S_ISLNK(sb.st_mode),
          "the DAT's temp a symlink to /dev/zero: refused (stage %d, %s), the symlink left", r, strerror(e));
    free(d);
    unlink(st);
    unlink(t);
  }

  printf(
      "[%d] settings that fail safe (Addendum 58 third review): a cue_write line the reader cannot take as 0 or 1 turns write-back off, and a file that is not plain text (RTF, UTF-16 without a BOM, a NUL byte) is not read and never overwritten; each file's own cue_write lines decide, per load, and a line that names cue_write any other way turns it off (the seventh review: stick-3, stick-5)\n",
      pairs + 18);
  {
    char d[640], p[700];
    snprintf(d, sizeof d, "%s/failsafe", outdir);
    mkdir(d, 0755);
    snprintf(p, sizeof p, "%s/s.txt", d);
    int bad = 0;
    const char *off[] = {"cue_write: 0\n", "cue_write 0\n", "CUE_WRITE=2\n", "zoom=2\ncue_write=-1\n"};
    for (int i = 0; i < 4; i++) {
      write_file(p, (const uint8_t *)off[i], (long)strlen(off[i]));
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      mdj_settings_load(&S, p);
      if (S.cue_write != 0 || S.unreadable) {
        bad++;
        printf("    '%.*s': cue_write %d, unreadable %d\n", (int)strcspn(off[i], "\n"), off[i], S.cue_write,
               S.unreadable);
      }
    }
    {
      const char *on = "cue_write=1\r\n";
      write_file(p, (const uint8_t *)on, (long)strlen(on));
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      mdj_settings_load(&S, p);
      if (S.cue_write != 1) {
        bad++;
        printf("    cue_write=1: %d\n", S.cue_write);
      }
    }
    CHECK(
        !bad,
        "'cue_write: 0', 'cue_write 0', 'CUE_WRITE=2' and 'cue_write=-1' turn write-back off; 'cue_write=1' leaves it on");
    /* stick-3: lines end at CR, LF or CRLF; an overlong line's tail is not a line of its own; any cue_write=0 (so two
     * that disagree too) turns write-back off. fgets read no lines of a CR-only file (one key per 95-byte chunk) and
     * read an overlong line's tail as a line, so cue_write=0 was overridden or never seen, and the next save rewrote
     * the file as cue_write=1. */
    {
      int b3 = 0;
      mdj_settings_t S;
      /* CR-only, cue_write=0 not the first key */
      write_file(p, (const uint8_t *)"zoom=2\rcue_write=0\r", 19);
      mdj_settings_defaults(&S);
      int n1 = mdj_settings_load(&S, p);
      if (n1 != 2 || S.cue_write != 0 || S.unreadable) {
        b3++;
        printf("    CR-only: keys %d cue_write %d\n", n1, S.cue_write);
      }
      /* cue_write=0 then cue_write=1: off wins */
      write_file(p, (const uint8_t *)"cue_write=0\nzoom=1\ncue_write=1\n", 31);
      mdj_settings_defaults(&S);
      int n2 = mdj_settings_load(&S, p);
      if (n2 != 3 || S.cue_write != 0) {
        b3++;
        printf("    0-then-1: keys %d cue_write %d\n", n2, S.cue_write);
      }
      {
        /* 0, then a line over 95 bytes whose tail reads cue_write=1 */
        char buf[160];
        int bl = 0;
        memcpy(buf, "cue_write=0\n", 12);
        bl = 12;
        for (int i = 0; i < 95; i++)
          buf[bl++] = '#';
        memcpy(buf + bl, "cue_write=1\n", 12);
        bl += 12;
        write_file(p, (const uint8_t *)buf, bl);
        mdj_settings_defaults(&S);
        mdj_settings_load(&S, p);
        if (S.cue_write != 0) {
          b3++;
          printf("    overlong tail: cue_write %d\n", S.cue_write);
        }
      }
      {
        /* the player's own 40-key file, with CR line ends */
        mdj_settings_t W;
        mdj_settings_defaults(&W);
        W.cue_write = 0;
        char wp[720], cp[720];
        snprintf(wp, sizeof wp, "%s/own.txt", d);
        snprintf(W.path, sizeof W.path, "%s", wp);
        int sv = mdj_settings_save(&W);
        long wn = 0;
        uint8_t *wb = slurp(wp, &wn);
        for (long i = 0; i < wn; i++)
          if (wb[i] == '\n')
            wb[i] = '\r';
        snprintf(cp, sizeof cp, "%s/own_cr.txt", d);
        int wr = wb ? write_file(cp, wb, wn) : -1;
        free(wb);
        mdj_settings_defaults(&S);
        int n4 = mdj_settings_load(&S, cp);
        if (sv != 0 || wr != 0 || n4 != 40 || S.cue_write != 0 || S.unreadable) {
          b3++;
          printf("    own 40-key CR: save %d keys %d cue_write %d\n", sv, n4, S.cue_write);
        }
      }
      CHECK(
          !b3,
          "CR-only with cue_write=0 not first, 'cue_write=0 then =1', an overlong line whose tail reads cue_write=1, and the player's own 40-key file (cue_write=0) with CR line ends: write-back off each time");
    }
    {
      /* the sixth review's check of stick-3: cut back to its last blank, an overlong line with none was emptied and
       * dropped, so "cue_write=0" then 100 characters without a blank left write-back on; a line over 95 characters
       * whose key is cue_write is not trusted */
      int b4 = 0;
      mdj_settings_t S;
      for (int w = 0; w < 2; w++) {
        char buf[160];
        int bl = 0;
        memcpy(buf, w ? "cue_write=1" : "cue_write=0", 11);
        bl = 11;
        for (int i = 0; i < 100; i++)
          buf[bl++] = 'x';
        buf[bl++] = '\n';
        write_file(p, (const uint8_t *)buf, bl);
        mdj_settings_defaults(&S);
        mdj_settings_load(&S, p);
        if (S.cue_write != 0) {
          b4++;
          printf("    overlong cue_write=%d line: cue_write %d\n", w, S.cue_write);
        }
      }
      CHECK(
          !b4,
          "a line over 95 characters whose key is cue_write, with no blank to cut back to (=0 and =1): write-back off each time");
    }
    /* the seventh review's stick-3 (= input-1 = whole-1): the player loads every stick's settings into one struct
     * (app_stick.h; the defaults only at start), and the sixth round's sticky cue_write=0 carried across sticks: after
     * a stick with cue_write=0 a later stick's explicit cue_write=1 stayed off, and its next settings save rewrote that
     * file to cue_write=0; a PC edit back to 1 and a re-insert was undone too. Now off is sticky within one file: this
     * file's own cue_write lines decide (any 0, a bad value or an overlong cue_write line: off; else a clean 1: on),
     * and with none the field is as it was (the third review's stick-4). Two loads into one struct, as two sticks in
     * one power-on; the fail-safe paths still force off. */
    {
      int b5 = 0;
      mdj_settings_t S;
      char op[720];
      snprintf(op, sizeof op, "%s/own_on.txt", d);
      /* the player's own 40-key file: cue_write=1 */
      mdj_settings_t W;
      mdj_settings_defaults(&W);
      snprintf(W.path, sizeof W.path, "%s", op);
      int sv = mdj_settings_save(&W);
      /* stick A: cue_write=0 */
      mdj_settings_defaults(&S);
      int na = load_txt(&S, p, "cue_write=0\n"), ca = S.cue_write;
      /* stick B, the own file: on, and its save keeps 1 */
      int nb = mdj_settings_load(&S, op), cb = S.cue_write;
      S.zoom_i = 3;
      int rs = mdj_settings_save(&S);
      long yn = 0;
      uint8_t *y = slurp(op, &yn);
      int k1 = y && memmem(y, (size_t)yn, "\ncue_write=1\n", 13) && memmem(y, (size_t)yn, "\nzoom=3\n", 8) &&
               !memmem(y, (size_t)yn, "cue_write=0", 11);
      free(y);
      if (sv || na != 1 || ca != 0 || nb != 40 || cb != 1 || rs || !k1) {
        b5++;
        printf(
            "    0, then the player's own file (cue_write=1): saved %d, keys %d then %d, cue_write %d then %d, its save %d, its file still says cue_write=1: %s\n",
            sv, na, nb, ca, cb, rs, k1 ? "yes" : "no");
      }
      load_txt(&S, p, "cue_write=0\n");
      load_txt(&S, p, "Cue_Write = 1\r\n");
      if (S.cue_write != 1) {
        b5++;
        printf("    0, then the same file edited to 'Cue_Write = 1' (CRLF): cue_write %d\n", S.cue_write);
      }
      load_txt(&S, p, "cue_write=0\n");
      int nz = load_txt(&S, p, "zoom=2\n");
      if (nz != 1 || S.cue_write != 0) {
        b5++;
        printf(
            "    0, then a file with no cue_write line: keys %d, cue_write %d (as it was: the third review's stick-4)\n",
            nz, S.cue_write);
      }
      load_txt(&S, p, "cue_write=1\n");
      load_txt(&S, p, "zoom=2\n");
      if (S.cue_write != 1) {
        b5++;
        printf("    1, then a file with no cue_write line: cue_write %d\n", S.cue_write);
      }
      {
        char lb[160], lc[160];
        int ll = snprintf(lb, sizeof lb, "cue_write=1 ");
        for (int i = 0; i < 100; i++)
          lb[ll++] = 'x';
        ll += snprintf(lb + ll, sizeof lb - ll, "\ncue_write=1\n");
        int lk = snprintf(lc, sizeof lc, "cue_write=1\ncue_write=1 ");
        for (int i = 0; i < 100; i++)
          lc[lk++] = 'x';
        snprintf(lc + lk, sizeof lc - lk, "\n");
        /* in one file off wins, either way round: a 0, a bad value or an overlong cue_write line, before or after a
         * clean 1 (the check of the seventh round's fixes: no case had a bad value or an overlong line after a 1, and a
         * rule where the first such line wins passed every leg; the snapshot's reader set the field at each line, so it
         * had held either way) */
        const char *one[] = {"cue_write=0\nzoom=1\ncue_write=1\n", "cue_write=1\ncue_write=0\n",
                             "cue_write=2\ncue_write=1\n",         "cue_write=off\ncue_write=1\n",
                             "cue_write: 0\ncue_write=1\n",        lb,
                             "cue_write=1\ncue_write=2\n",         "cue_write=1\ncue_write=off\n",
                             "cue_write=1\ncue_write: 0\n",        lc};
        for (int i = 0; i < (int)(sizeof one / sizeof *one); i++) {
          load_txt(&S, p, "cue_write=1\n");
          load_txt(&S, p, one[i]);
          if (S.cue_write != 0) {
            b5++;
            printf("    1, then '%s' in one file: cue_write %d\n", esc_text(one[i]), S.cue_write);
          }
        }
      }
      {
        /* the fail-safe paths still force off, after a 1 */
        static const uint8_t u16b[] = {0xff, 0xfe, 'c', 0,   'u', 0,   'e', 0,   '_', 0,   'w', 0,    'r',
                                       0,    'i',  0,   't', 0,   'e', 0,   '=', 0,   '1', 0,   '\n', 0};
        load_txt(&S, p, "cue_write=1\n");
        load_buf(&S, p, (const char *)u16b, (long)sizeof u16b);
        int c16 = S.cue_write, u16 = S.unreadable;
        load_txt(&S, p, "cue_write=1\n");
        int c1 = S.cue_write, u1 = S.unreadable;
        rec_on = 0;
        rec_fopen_eio = 1;
        int ne = mdj_settings_load(&S, p);
        rec_fopen_eio = 0;
        int ce = S.cue_write;
        if (c16 != 0 || u16 != 1 || c1 != 1 || u1 != 0 || ne != -1 || ce != 0) {
          b5++;
          printf(
              "    1, then UTF-16: cue_write %d unreadable %d; then cue_write=1: %d (unreadable %d); then an open that fails: %d (%d)\n",
              c16, u16, c1, u1, ce, ne);
        }
      }
      CHECK(
          !b5,
          "two loads into one struct (two sticks, or one edited on a PC; the seventh review's stick-3): 0, then the player's own file with cue_write=1: on, and its save keeps cue_write=1; 0, then 'Cue_Write = 1': on; 0 or 1, then no cue_write line: as it was; in one file off wins either way round (0 then 1, 1 then 0, a bad value, 'cue_write: 0' or an overlong cue_write line before or after a 1); UTF-16 or an open that fails, after a 1: off, and the next clean file decides again");
    }
    /* the seventh review's stick-5: the reader knew cue_write only as a line's first token, so a line that named it
     * otherwise left write-back on: a no-break space (macOS Option+Space; UTF-8 or ANSI) or a zero-width space before
     * it, 'cue-write=0', 'cue write=0', 'cuewrite=0', a second key on one line ('zoom=1 cue_write=0'), and
     * 'cue_write=0' after 95 or more blanks (dropped with an overlong line's tail). Now a line that names it outside a
     * comment, in any case and over its whole length, and is not a clean cue_write=0 or cue_write=1 line turns
     * write-back off -- also before a clean cue_write=1 in the same file. */
    {
      int b6 = 0;
      static const char *nm5[] = {"\xc2\xa0"
                                  "cue_write=0\n",
                                  "\xa0"
                                  "cue_write=0\n",
                                  "\xe2\x80\x8b"
                                  "cue_write=0\n",
                                  "\xef\xbb\xbf"
                                  "\xe2\x80\x8b"
                                  "cue_write=0\n",
                                  "cue-write=0\n",
                                  "cue write=0\n",
                                  "cuewrite=0\n",
                                  "CUE-Write = 0\n",
                                  "Cue"
                                  "\xc2\xa0"
                                  "Write=0\n",
                                  "cu"
                                  "\xe2\x80\x8b"
                                  "e_write=0\n",
                                  "zoom=1 cue_write=0\n",
                                  "zoom=1\tCue_Write = 0 # off\n",
                                  "cue_write=1 cue_write=0\n",
                                  "cue_write=1 zoom=2\n",
                                  "cue_write=1;\n",
                                  "cue_write=1.0\n",
                                  "my_cue_write=0\n",
                                  "x=cue_write\n"};
      /* t: the line alone (0), then a clean cue_write=1 (1), after one (2: the check of the seventh round's fixes -- no
       * case had it, and a rule where the first line that names cue_write wins passed every leg) */
      static const char *tw[] = {"", ", then cue_write=1", ", after cue_write=1"};
      for (int i = 0; i < (int)(sizeof nm5 / sizeof *nm5); i++)
        for (int t = 0; t < 3; t++) {
          char buf[200];
          int bl =
              snprintf(buf, sizeof buf, "%s%s%s", t == 2 ? "cue_write=1\n" : "", nm5[i], t == 1 ? "cue_write=1\n" : "");
          mdj_settings_t S;
          mdj_settings_defaults(&S);
          load_buf(&S, p, buf, bl);
          if (S.cue_write != 0 || S.unreadable) {
            b6++;
            printf("    '%s'%s: cue_write %d\n", esc_line(nm5[i]), tw[t], S.cue_write);
          }
        }
      /* overlong: 100 blanks, then cue_write=0; the name 300 characters into a line; 'cue-write=1' after 200 blanks */
      for (int w = 0; w < 3; w++)
        for (int t = 0; t < 3; t++) {
          char buf[400];
          int bl = t == 2 ? snprintf(buf, sizeof buf, "cue_write=1\n") : 0;
          if (w == 0) {
            for (int i = 0; i < 100; i++)
              buf[bl++] = ' ';
            bl += snprintf(buf + bl, sizeof buf - bl, "cue_write=0\n");
          } else if (w == 1) {
            bl += snprintf(buf + bl, sizeof buf - bl, "zoom=1 ");
            for (int i = 0; i < 300; i++)
              buf[bl++] = 'x';
            bl += snprintf(buf + bl, sizeof buf - bl, " cue_write=0\n");
          } else {
            bl += snprintf(buf + bl, sizeof buf - bl, "zoom=1");
            for (int i = 0; i < 200; i++)
              buf[bl++] = ' ';
            bl += snprintf(buf + bl, sizeof buf - bl, "cue-write=1\n");
          }
          if (t == 1)
            bl += snprintf(buf + bl, sizeof buf - bl, "cue_write=1\n");
          mdj_settings_t S;
          mdj_settings_defaults(&S);
          load_buf(&S, p, buf, bl);
          if (S.cue_write != 0) {
            b6++;
            printf("    overlong line %d%s: cue_write %d\n", w, tw[t], S.cue_write);
          }
        }
      for (int t = 0; t < 3; t++) {
        /* a NUL past the first 256 bytes (there it makes the file "not text") */
        char buf[400];
        int bl = t == 2 ? snprintf(buf, sizeof buf, "cue_write=1\n") : 0;
        buf[bl++] = '#';
        for (int i = 0; i < 299; i++)
          buf[bl++] = 'x';
        buf[bl++] = '\n';
        /* a second cue_write hidden after a NUL, which the key's parse stops at */
        memcpy(buf + bl, "cue_write=1\0cue_write=0\n", 24);
        bl += 24;
        if (t == 1) {
          memcpy(buf + bl, "cue_write=1\n", 12);
          bl += 12;
        }
        mdj_settings_t S;
        mdj_settings_defaults(&S);
        load_buf(&S, p, buf, bl);
        if (S.cue_write != 0 || S.unreadable) {
          b6++;
          printf("    'cue_write=1\\x00cue_write=0' past byte 256%s: cue_write %d, unreadable %d\n", tw[t], S.cue_write,
                 S.unreadable);
        }
      }
      CHECK(
          !b6,
          "a line that names cue_write but is not a clean cue_write=0 or 1 line turns write-back off, alone and before or after a clean cue_write=1 (the seventh review's stick-5): a no-break or zero-width space before it (UTF-8, ANSI, after a BOM, inside the name), 'cue-write=0', 'cue write=0', 'cuewrite=0', any case, a second key on the line either way round, junk after its value, a longer key, the name as a value, a second cue_write after a NUL; and over an overlong line's whole text, its dropped tail too");
      /* what does not name it leaves write-back as it was: a comment ('#' to the line's end), keys with 'cue' in
       * them, and the player's own file but its cue_write line -- nothing else in the file the player writes trips
       * the rule */
      int b7 = 0;
      static const char *not5[] = {"cue_write=1 # was cue_write=0\n", "# cue_write=0\n", "  # Cue-Write = 0\n",
                                   "zoom=1 # cue_write=0\n",
                                   "auto_cue=1\nhotcue_color=1\nhotcue_bank=1\nauto_cue_level=7\nhotcue_autoload=1\n"};
      for (int i = 0; i < 5; i++) {
        mdj_settings_t S;
        mdj_settings_defaults(&S);
        load_txt(&S, p, not5[i]);
        if (S.cue_write != 1) {
          b7++;
          printf("    '%s': cue_write %d\n", esc_line(not5[i]), S.cue_write);
        }
      }
      {
        /* an overlong comment */
        char buf[300];
        int bl = snprintf(buf, sizeof buf, "#");
        for (int i = 0; i < 200; i++)
          buf[bl++] = 'x';
        bl += snprintf(buf + bl, sizeof buf - bl, " cue_write=0\n");
        mdj_settings_t S;
        mdj_settings_defaults(&S);
        load_buf(&S, p, buf, bl);
        if (S.cue_write != 1) {
          b7++;
          printf("    an overlong comment naming it: cue_write %d\n", S.cue_write);
        }
      }
      {
        char op[720], oq[720];
        snprintf(op, sizeof op, "%s/own_on.txt", d);
        snprintf(oq, sizeof oq, "%s/own_nocw.txt", d);
        mdj_settings_t W;
        mdj_settings_defaults(&W);
        snprintf(W.path, sizeof W.path, "%s", op);
        int sv = mdj_settings_save(&W);
        long yn = 0;
        uint8_t *y = slurp(op, &yn), *z = y ? memmem(y, (size_t)yn, "\ncue_write=1\n", 13) : 0;
        int w = -1;
        if (z) {
          size_t o = (size_t)(z - y) + 1;
          memmove(y + o, y + o + 12, (size_t)yn - o - 12);
          w = write_file(oq, y, yn - 12);
        }
        free(y);
        for (int s0 = 0; s0 < 2; s0++) {
          mdj_settings_t S;
          mdj_settings_defaults(&S);
          S.cue_write = s0;
          int nk = w == 0 ? mdj_settings_load(&S, oq) : -9;
          if (sv || nk != 39 || S.cue_write != s0) {
            b7++;
            printf("    the player's own file without its cue_write line, into a struct at %d: keys %d, cue_write %d\n",
                   s0, nk, S.cue_write);
          }
        }
        mdj_settings_t S;
        mdj_settings_defaults(&S);
        int nk = mdj_settings_load(&S, op);
        if (nk != 40 || S.cue_write != 1) {
          b7++;
          printf("    the player's own file (cue_write=1): keys %d, cue_write %d\n", nk, S.cue_write);
        }
      }
      CHECK(
          !b7,
          "what does not name cue_write leaves write-back as it was: a comment ('# cue_write=0', after a value, overlong), keys with 'cue' in them (auto_cue, hotcue_*), and the player's own 40-key file but its cue_write line (39 keys, from 0 and from 1); the own file with cue_write=1 loads 40 keys, on");
    }
    /* the order the cases above add up to on a stick: the player's own 40-key file (its cue_write=1 is line 11) with a
     * line appended that turns write-back off -- a clean 0, a bad value, a line that names cue_write uncleanly (the
     * check of the seventh round's fixes: no case had such a line after a clean 1, and a rule where the first one wins
     * passed every leg). And what a settings save makes of a file whose one cue_write line says 1 uncleanly: write-back
     * is off, so the save writes cue_write=0 there, as for 'cue_write=off' (the fail safe: the file then says what the
     * player does) */
    {
      int b8 = 0;
      char oa[720];
      snprintf(oa, sizeof oa, "%s/own_tail.txt", d);
      mdj_settings_t W;
      mdj_settings_defaults(&W);
      snprintf(W.path, sizeof W.path, "%s", oa);
      int sv = mdj_settings_save(&W);
      long on = 0;
      uint8_t *ob = sv == 0 ? slurp(oa, &on) : 0;
      static const char *tail[] = {"cue_write=0\n",
                                   "cue_write=off\n",
                                   "cue_write=2\n",
                                   "cue_write: 0\n",
                                   "\xc2\xa0"
                                   "cue_write=0\n",
                                   "cue-write=0\n",
                                   "zoom=1 cue_write=0\n",
                                   "cue_write=1;\n"};
      for (int i = 0; i < (int)(sizeof tail / sizeof *tail); i++) {
        char buf[2048];
        size_t tl = strlen(tail[i]);
        int ok = ob && on > 0 && (size_t)on + tl < sizeof buf;
        if (ok) {
          memcpy(buf, ob, (size_t)on);
          memcpy(buf + on, tail[i], tl);
        }
        mdj_settings_t S;
        mdj_settings_defaults(&S);
        int nk = ok ? load_buf(&S, p, buf, on + (long)tl) : -9;
        if (nk < 40 || S.cue_write != 0 || S.unreadable) {
          b8++;
          printf("    the player's own file (cue_write=1), then '%s': keys %d, cue_write %d, unreadable %d\n",
                 esc_line(tail[i]), nk, S.cue_write, S.unreadable);
        }
      }
      free(ob);
      static const char *un1[] = {"cue_write=1;\n", "cue_write=1 zoom=2\n", "Cue-Write = 1\n",
                                  "\xc2\xa0"
                                  "cue_write=1\n"};
      for (int i = 0; i < (int)(sizeof un1 / sizeof *un1); i++) {
        mdj_settings_t S;
        mdj_settings_defaults(&S);
        load_txt(&S, p, un1[i]);
        int c0 = S.cue_write;
        S.zoom_i = 3;
        int rs = mdj_settings_save(&S);
        long yn = 0;
        uint8_t *y = slurp(p, &yn);
        int k0 = y && yn > 22 && !memcmp(y, "# MDJ player settings\n", 22) &&
                 memmem(y, (size_t)yn, "\ncue_write=0\n", 13) && memmem(y, (size_t)yn, "\nzoom=3\n", 8);
        free(y);
        if (c0 != 0 || rs || !k0) {
          b8++;
          printf(
              "    '%s' as the one cue_write line: cue_write %d, its save %d, the file now the player's with cue_write=0: %s\n",
              esc_line(un1[i]), c0, rs, k0 ? "yes" : "no");
        }
      }
      CHECK(
          !b8,
          "an off line after a clean cue_write=1 (the check of the seventh round's fixes): the player's own 40-key file with a line appended (a clean 0, 'cue_write=off', '=2', ': 0', a no-break space before it, 'cue-write=0', a second key, 'cue_write=1;') has write-back off each time; and a file whose one cue_write line says 1 uncleanly ('cue_write=1;', a second key, 'Cue-Write = 1', a no-break space before it) loads with write-back off, and its next settings save writes cue_write=0 there, as for 'cue_write=off'");
    }
    /* the reader's log: a notice for each line that turns write-back off, at most 10 a file, as for its other two
     * notices (the check of the seventh round's fixes: these had no cap, and a file of such lines logged one for each
     * at every mount, into the player's 1 MiB log). The cap is on the log only: each line still turns write-back off.
     * The loads run in a child, their log captured */
    {
      int b9 = 0;
      char buf[4096];
      int bl = 0;
      char ov[120];
      int ol = snprintf(ov, sizeof ov, "cue_write=0");
      for (int i = 0; i < 100; i++)
        ov[ol++] = 'x';
      ov[ol++] = '\n';
      ov[ol] = 0;
      const char *f6[] = {"cue-write=0\n",
                          "\xc2\xa0"
                          "cue_write=0\n",
                          "cue_write=2\n",
                          "cue_write=off\n",
                          ov,
                          "zoom=1 cue_write=0\n"};
      for (int i = 0; i < 30; i++)
        bl += snprintf(buf + bl, sizeof buf - bl, "%s", f6[i % 6]);
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      load_logged(&S, p, buf, bl);
      int c30 = S.cue_write, n30 = slog_count("cue write-back off\n"), l30 = slog_lines();
      int f1 = slog_count(
                   "s.txt line 1 names cue_write but is not a clean cue_write=0 or 1 line: cue write-back off\n") == 1,
          f10 = slog_count("s.txt line 10: cue_write is not 0 or 1: cue write-back off\n") == 1;
      if (c30 != 0 || n30 != 10 || !f1 || !f10 || l30 > 25) {
        b9++;
        printf(
            "    30 lines that turn it off: cue_write %d, %d notices (lines 1 and 10 among them: %s), %d log lines\n",
            c30, n30, f1 && f10 ? "yes" : "no", l30);
      }
      bl = 0;
      for (int i = 0; i < 12; i++)
        bl += snprintf(buf + bl, sizeof buf - bl, "no such line %d\n", i);
      bl += snprintf(buf + bl, sizeof buf - bl,
                     "\xc2\xa0"
                     "cue_write=0\ncue_write=1\n");
      mdj_settings_defaults(&S);
      load_logged(&S, p, buf, bl);
      int c13 = S.cue_write, i13 = slog_count(" ignored\n");
      int n13 =
          slog_count("s.txt line 13 names cue_write but is not a clean cue_write=0 or 1 line: cue write-back off\n");
      if (c13 != 0 || n13 != 1 || i13 != 10) {
        b9++;
        printf(
            "    12 lines ignored, then a no-break space before cue_write=0, then cue_write=1: cue_write %d, its notice %d, ignored notices %d\n",
            c13, n13, i13);
      }
      mdj_settings_defaults(&S);
      load_logged(&S, p, "cue_write=off\n", 14);
      int c1 = S.cue_write, n1 = slog_count("s.txt line 1: cue_write is not 0 or 1: cue write-back off\n"),
          l1 = slog_lines();
      if (c1 != 0 || n1 != 1 || l1 != 1) {
        b9++;
        printf("    'cue_write=off' alone: cue_write %d, its notice %d, %d log lines\n", c1, n1, l1);
      }
      CHECK(
          !b9,
          "the reader's log (the check of the seventh round's fixes): at most 10 notices a file for the lines that turn write-back off, as for its other two notices: 30 such lines (a no-break space, 'cue-write=0', '=2', '=off', overlong, a second key) log lines 1 to 10 and turn it off; that cap is its own (12 ignored lines, then one that turns it off: its notice logged), and one 'cue_write=off' logs its one notice (verify.sh's S5 leg greps it)");
    }
    static const uint8_t rtf[] =
        "{\\rtf1\\ansi\\ansicpg1252\\cocoartf2639\n{\\fonttbl\\f0\\fswiss\\fcharset0 Helvetica;}\n\\f0\\fs24 \\cf0 cue_write=0\\\n}";
    static const uint8_t u16[] = {'c', 0,   'u', 0,   'e', 0,   '_', 0,   'w', 0,    'r', 0,    'i',
                                  0,   't', 0,   'e', 0,   '=', 0,   '0', 0,   '\r', 0,   '\n', 0};
    const uint8_t *fx[] = {rtf, u16};
    const long fn[] = {(long)sizeof rtf - 1, (long)sizeof u16};
    const char *nm[] = {"an RTF file (TextEdit's default)", "UTF-16 without a BOM"};
    for (int i = 0; i < 2; i++) {
      write_file(p, fx[i], fn[i]);
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      int n = mdj_settings_load(&S, p);
      S.zoom_i = 3;
      int r = mdj_settings_save(&S);
      long yn = 0;
      uint8_t *y = slurp(p, &yn);
      int same = y && yn == fn[i] && !memcmp(y, fx[i], (size_t)yn);
      free(y);
      CHECK(n == 0 && S.unreadable == 1 && S.cue_write == 0 && r == -1 && same,
            "%s: not read (%d keys), write-back off (%d), the save refused (%d) and the file as it was (%s)", nm[i], n,
            S.cue_write, r, same ? "yes" : "no");
    }
    {
      char q[700];
      snprintf(q, sizeof q, "%s/dir.txt", d);
      mkdir(q, 0755);
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      int n = mdj_settings_load(&S, q);
      S.zoom_i = 3;
      int r = mdj_settings_save(&S);
      struct stat sb;
      CHECK(
          n == 0 && S.unreadable == 1 && S.cue_write == 0 && r == -1 && stat(q, &sb) == 0 && S_ISDIR(sb.st_mode),
          "a settings file whose read fails (a folder at its name, EISDIR: the fourth review): not read (%d keys), write-back off (%d), the save refused (%d)",
          n, S.cue_write, r);
    }
    /* the fifth review, player5-2: the file is there with cue_write=0 but will not OPEN (EIO: a bad sector in MDJ/). It
     * must fail safe, not read as empty with write-back on. rec_fopen returns NULL+EIO for the load's open; then a save
     * must be refused. */
    {
      const char *z = "cue_write=0\n";
      write_file(p, (const uint8_t *)z, (long)strlen(z));
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      rec_on = 0;
      rec_fopen_eio = 1;
      int n = mdj_settings_load(&S, p);
      rec_fopen_eio = 0;
      S.zoom_i = 3;
      int r = mdj_settings_save(&S);
      long yn = 0;
      uint8_t *y = slurp(p, &yn);
      int same = y && yn == (long)strlen(z) && !memcmp(y, z, (size_t)yn);
      free(y);
      CHECK(
          n == -1 && S.unreadable == 1 && S.cue_write == 0 && r == -1 && same,
          "a settings file that will not open (EIO, not ENOENT): fail safe — not read (%d), write-back off (%d), the save refused (%d), the file as it was (%s)",
          n, S.cue_write, r, same ? "yes" : "no");
    }
#if defined(__GLIBC__)
    /* ... and a file that opens but errors AFTER some bytes are read (a dying stick mid-read): the keys before the
     * error are applied, but the post-loop ferror (mdj_settings.h, player4-2) turns write-back off and refuses the
     * save. host gcc builds only: the 32-bit build is x86-linux-musl, which (like ARM's musl) defines no __GLIBC__ and
     * so does not run this case; musl's fopencookie under qemu does not error the same way, and the open-fail case
     * above covers ARM and the 32-bit build. */
    {
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      rec_on = 0;
      rec_fopen_cookie = 1;
      mdj_settings_load(&S, p);
      rec_fopen_cookie = 0;
      CHECK(
          S.zoom_i == 2 && S.unreadable == 1 && S.cue_write == 0,
          "a settings stream that errors mid-read (after the header): the key read before it applies (zoom %d), but write-back is off (%d) and unreadable is set (%d)",
          S.zoom_i, S.cue_write, S.unreadable);
    }
    {
      mdj_settings_t S;
      mdj_settings_defaults(&S);
      rec_on = 0;
      rec_cookie_txt = "cue_write=1\n";
      rec_fopen_cookie = 1;
      mdj_settings_load(&S, p);
      rec_fopen_cookie = 0;
      rec_cookie_txt = "zoom=2\n";
      CHECK(
          S.unreadable == 1 && S.cue_write == 0,
          "... and one whose readable part says cue_write=1: write-back still off (%d; the file's own cue_write=1, which now decides per load, does not override the read error: the seventh review's stick-3)",
          S.cue_write);
    }
#endif
  }
  printf(
      "[%d] the write-back keeps rekordbox's entry order (Addendum 58 review finding stick-7): unchanged entries go back in the file's order, new ones after\n",
      pairs + 19);
  {
    /* a file that names hot cue B (hot2) before hot cue A (hot1), as track B's do, comes back B before A — not
     * reordered to hot cues A..H then memory by time, which a write-back of track B swapped in both files before this
     * fix. (Since release A65 the writer keeps each file's order; the deck's list has its own, A before B) */
    mdj_cues_t C;
    memset(&C, 0, sizeof C);
    mdj_cue_t *c;
    c = &C.c[C.n++];
    c->hot = 2;
    c->type = 1;
    c->time_ms = 192;
    c->has_rgb = 1;
    c->r = 0x1a;
    c->g = 0xff;
    c->color_code = 0x16;
    c = &C.c[C.n++];
    c->hot = 1;
    c->type = 1;
    c->time_ms = 11363;
    c->has_rgb = 1;
    c->r = 0x1a;
    c->g = 0xff;
    c->color_code = 0x16;
    c = &C.c[C.n++];
    c->hot = 0;
    c->type = 1;
    c->time_ms = 30000;
    snprintf(c->comment, sizeof c->comment, "Mem");
    mdj_grid_t g;
    memset(&g, 0, sizeof g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, 44100u * 400, 44100, g);
    mdj_deck_load_cues(dk, &C);
    mdj_cues_t E;
    uint8_t *f[2], *o[2], *c4[2];
    long fn[2] = {0, 0}, on[2] = {0, 0}, cn[2] = {0, 0};
    for (int k = 0; k < 2; k++)
      f[k] = mdj_anlz_rewrite_cues(k ? oe0 : od0, k ? oen : odn, &C, k, &fn[k]);
    mdj_deck_export_cues(dk, &C, &E);
    for (int k = 0; k < 2; k++)
      o[k] = mdj_anlz_rewrite_cues(f[k], fn[k], &E, k, &on[k]);
    CHECK(E.n == 3 && E.c[0].hot == 1 && fn[0] == on[0] && !memcmp(f[0], o[0], (size_t)fn[0]) && fn[1] == on[1] &&
              !memcmp(f[1], o[1], (size_t)fn[1]),
          "both files come back byte for byte with hot B, hot A, memory, though the deck names A first (%d)",
          E.c[0].hot);
    /* store hot cue C at 50 s */
    dk->quantize = 0;
    mdj_deck_seek(dk, mdj_ms2f(dk, 50000));
    mdj_hot_press(dk, 2, 0);
    mdj_deck_export_cues(dk, &C, &E);
    int same = E.n == 4;
    for (int k = 0; k < 2; k++) {
      c4[k] = mdj_anlz_rewrite_cues(f[k], fn[k], &E, k, &cn[k]);
      long h0 = 0, h1 = 0;
      const uint32_t head = k ? 20 : 24;
      const uint8_t *a = hot_tag(f[k], fn[k], k, &h0), *b = hot_tag(c4[k], cn[k], k, &h1);
      same = same && a && b && h1 == h0 + (k ? 88 : 56) && !memcmp(a + head, b + head, (size_t)h0 - head) &&
             abe32(b + h0 + 0x0c) == 3;
    }
    CHECK(same, "a new hot cue C goes behind the unchanged B, A, which stay as they are, in both files");
    for (int k = 0; k < 2; k++) {
      free(f[k]);
      free(o[k]);
      free(c4[k]);
    }
    mdj_deck_free(dk);
    free(dk);
  }
  for (int p = 0; p < pairs; p++) {
    const char *dat = argv[2 + p * 2], *ext = argv[3 + p * 2];
    long s0;
    long dn = 0;
    uint8_t *db = slurp(dat, &dn);
    int has = db && cue_run(db, dn, &s0) > 0;
    free(db);
    /* a file with no cue tags (the synthetic track): there is no rekordbox order to keep */
    if (!has)
      continue;
    mdj_cues_t C;
    mdj_grid_t g;
    load_pair(dat, ext, &C, &g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, 44100u * 600, 44100, g);
    mdj_deck_load_cues(dk, &C);
    mdj_cues_t E;
    mdj_deck_export_cues(dk, &C, &E);
    for (int k = 0; k < 2; k++) {
      const char *path = k ? ext : dat;
      long bn = 0;
      uint8_t *b = slurp(path, &bn);
      long on = 0;
      uint8_t *o = b ? mdj_anlz_rewrite_cues(b, bn, &E, k, &on) : 0;
      CHECK(
          o && b && on == bn && same_as_saved(b, o, bn),
          "%s: an unchanged deck's export, rewritten, equals the file byte for byte (%ld B), but for the word in the head",
          k ? "EXT" : "DAT", bn);
      free(o);
      free(b);
    }
    /* one MEMORY press: a new memory cue, the hot cues untouched */
    dk->quantize = 0;
    dk->cue = mdj_ms2f(dk, 45678);
    mdj_mem_store(dk);
    mdj_deck_export_cues(dk, &C, &E);
    for (int k = 0; k < 2; k++) {
      const char *path = k ? ext : dat;
      long bn = 0;
      uint8_t *b = slurp(path, &bn);
      long on = 0;
      uint8_t *o = b ? mdj_anlz_rewrite_cues(b, bn, &E, k, &on) : 0;
      long h0l = 0, h1l = 0;
      const uint8_t *h0 = b ? hot_tag(b, bn, k, &h0l) : 0, *h1 = o ? hot_tag(o, on, k, &h1l) : 0;
      CHECK(o && h0 && h1 && h0l == h1l && !memcmp(h0, h1, (size_t)h0l),
            "%s: one MEMORY press keeps the hot-cue entries byte for byte, in the file's order (track B: B before A)",
            k ? "EXT" : "DAT");
      free(o);
      free(b);
    }
    mdj_deck_free(dk);
    free(dk);
    free(g.b);
  }
  free(od0);
  free(oe0);
  printf("[%d] the points that a CDJ saves, and the player's beside them (Addendum 109)\n", pairs + 20);
  cdj_steps(outdir);
  old_lists(outdir);
  d_to_h(outdir);
  put_right(outdir);
  refused_dat(outdir);
  longer_loops(outdir);
  at_the_end(outdir);
  refused_lists();
  damaged_pairs();
  return verdict();
}
