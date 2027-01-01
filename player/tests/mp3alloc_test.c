/* mp3alloc_test.c — mdj_mp3_open with an allocation refused (release A63's second step, its item 7; FINDINGS Addendum
 * 99 §2.7).
 *
 * mdj_mp3_open (src/dj/mdj_mp3.h) looks for the first frame in a 64 KiB scan buffer; until this step it used that
 * buffer without a check, so a refused malloc there was a read into NULL (fread), where every other allocation of the
 * open is refused cleanly (no track: "cannot open"). With glibc that is a fault; with musl, the unit's libc, fread
 * hands NULL to the kernel, which refuses it (EFAULT): the open failed as a read error (MDJ_MP3_ERR_IO since release
 * A63's first step: "a read of it failed"), no memory taken for a bad stick. Pre-existing since the scan buffer came
 * in; seen by release A63's first step (STEP1_A63.md, "Not verified").
 *
 *   mp3alloc_test TESTDATA_DIR      (its synth_caseD_lame.mp3)
 *
 *   [1] the scan buffer's malloc refused (the one of 64 KiB): the open fails (-1), its file closed, no block held, and
 *       nothing read
 *   [2] each of the open's mallocs refused in turn, the first to the last (the scan buffer, the frame index, the read
 *       buffer): each open fails (-1), its file closed, no block held; with none refused it opens, and mdj_mp3_close
 *       gives back every block
 *   [3] the same through mdj_src_open, as the player's load opens a source: the refused scan buffer is a failed open
 *       (no track), not a fault
 *
 * Without the fix [1] reads into NULL: on the host the test dies (SIGSEGV; under ASan its report), in the zig builds
 * (musl) [1] and [3] fail (the open's answer a read error, -3). It runs as verify.sh runs it: on the host, under
 * ASan+UBSan, as a 32-bit binary and as ARMv5 under qemu-arm. */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* the allocator of the headers below: a malloc refused by its size or by its place in order, the blocks held counted */
static size_t ma_refuse_size;
static int ma_refuse_nth, ma_nth, ma_refused, ma_held;

static void *ma_malloc(size_t n) {
  ma_nth++;
  if ((ma_refuse_size && n == ma_refuse_size) || (ma_refuse_nth && ma_nth == ma_refuse_nth)) {
    ma_refused++;
    return 0;
  }
  void *p = malloc(n);
  if (p)
    ma_held++;
  return p;
}

/* (none of the open's today) */
__attribute__((unused)) static void *ma_calloc(size_t a, size_t n) {
  void *p = calloc(a, n);
  if (p)
    ma_held++;
  return p;
}

static void *ma_realloc(void *o, size_t n) {
  void *p = realloc(o, n);
  if (p && !o)
    ma_held++;
  return p;
}

static void ma_free(void *o) {
  if (o)
    ma_held--;
  free(o);
}

#define malloc(n)     ma_malloc(n)
#define calloc(a, n)  ma_calloc(a, n)
#define realloc(o, n) ma_realloc(o, n)
#define free(o)       ma_free(o)
#include "dj/mdj_src.h"
#undef malloc
#undef calloc
#undef realloc
#undef free
#include "check.h"

static void refuse(size_t size, int nth) {
  ma_refuse_size = size;
  ma_refuse_nth = nth;
  ma_nth = 0;
  ma_refused = 0;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: mp3alloc_test TESTDATA_DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  char mp3[600];
  snprintf(mp3, sizeof mp3, "%s/synth_caseD_lame.mp3", argv[1]);
  printf("mp3alloc_test: mdj_mp3_open with an allocation refused (release A63's second step)\n");
  /* [1] the scan buffer */
  {
    mdj_mp3_t *m = (mdj_mp3_t *)calloc(1, sizeof *m);
    int h0 = ma_held;
    refuse(64 * 1024, 0);
    int r = mdj_mp3_open(m, mp3, MDJ_MP3_TRIM_GAPLESS);
    CHECK(
        r == -1 && ma_refused == 1 && !m->f && !m->index && !m->buf && ma_held == h0,
        "[1] the 64 KiB scan buffer refused: the open fails (%d), its file closed, %d block(s) held (none), nothing read through NULL",
        r, ma_held - h0);
    free(m);
  }
  /* [2] each malloc of the open refused in turn */
  {
    int n = 0, allok = 1, opened = 0;
    for (int k = 1; k <= 8; k++) {
      mdj_mp3_t *m = (mdj_mp3_t *)calloc(1, sizeof *m);
      int h0 = ma_held;
      refuse(0, k);
      int r = mdj_mp3_open(m, mp3, MDJ_MP3_TRIM_GAPLESS);
      if (!ma_refused) {
        opened = r == 0 && m->nframes > 0 && m->f && m->index && m->buf;
        mdj_mp3_close(m);
        opened = opened && ma_held == h0 && !m->f;
        free(m);
        n = k - 1;
        break;
      }
      if (!(r == -1 && !m->f && !m->index && !m->buf && ma_held == h0))
        allok = 0;
      free(m);
    }
    CHECK(
        n == 3 && allok,
        "[2] each of the open's %d mallocs refused in turn (the scan buffer, the frame index, the read buffer): each open fails, its file closed, no block held",
        n);
    CHECK(opened, "[2] with none refused it opens, and mdj_mp3_close gives back every block");
  }
  /* [3] through mdj_src_open */
  {
    mdj_src_t *s = (mdj_src_t *)calloc(1, sizeof *s);
    int h0 = ma_held;
    refuse(64 * 1024, 0);
    int r = mdj_src_open(s, mp3, MDJ_MP3_TRIM_GAPLESS);
    CHECK(r != 0 && ma_refused == 1 && ma_held == h0,
          "[3] the same through mdj_src_open, as the player's load opens a source: a failed open (%d), no block held",
          r);
    refuse(0, 0);
    r = mdj_src_open(s, mp3, MDJ_MP3_TRIM_GAPLESS);
    CHECK(r == 0 && s->kind == MDJ_SRC_MP3 && s->total > 0, "[3] and opened with nothing refused: MP3, %lld frames",
          (long long)s->total);
    mdj_src_close(s);
    free(s);
  }
  return verdict();
}
