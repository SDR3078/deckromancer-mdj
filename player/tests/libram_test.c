/* libram_test.c — the library's load and sorts take no heap block but the parse's own arrays (release A63's second
 * step, its item 1; FINDINGS Addendum 99 §2.1).
 *
 * Why: the player's allocator is zig's libc malloc, a wrapper of zig's SmpAllocator. A block of up to 32 KiB comes from
 * a 64 KiB slab of its size class, mapped the first time the class is used and never given back (and, for a moment, 60
 * KiB more to align it); with every page locked (mlockall) what is mapped is RAM. The efficiency review of A63's
 * spd-02, spd-03 and spd-05 gave the load and the sort small blocks of their own (the playlists' counts, kept, and
 * three sorted lists for the load's and the sort's moment): in the gate's BEAT SYNC session three of them took a class
 * nothing else had used, three slabs, 192 kB more mapped for good (the LINK session four, 256 kB), and the gate VM's
 * locked leg measured 15,356 of its 15,360 kB. Now the counts are in the playlists' rows and the lists on the stack.
 *
 *   libram_test EXPORT.pdb      (a synthetic export: tests/bigpdb.py; nothing of anyone's library)
 *
 *   [1] mdj_lib_load: the only malloc or calloc is the page block (freed before it returns); everything else is the
 *       arrays' growth and trim (realloc); the blocks still held after it are the library's seven arrays and nothing
 *       else (no block of counts kept beside them)
 *   [2] mdj_lib_sort in its four modes: no allocator call at all
 *   [3] the results are the ones before: each playlist's count is mdj_lib_playlist_count's (two playlists of one id
 *       both get its count); each track's artist, album and key mdj_lib_name's (the first row of an id); each sort's
 *       order qsort's on the rows with the row comparators (as before spd-02); mdj_lib_free gives back every block
 *
 * Without the fix (step 1's tree): [1] fails (four more mallocs, the count block held), [2] fails (the sort's pointer
 * block). It runs as verify.sh runs it: on the host, under ASan+UBSan, as a 32-bit binary and as ARMv5 under qemu-arm
 * (the unit's allocator in the last two). */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* every allocator call of mdj_library.h counted, and the blocks it holds tracked (a block is live from its malloc,
 * calloc or realloc to its free or realloc) */
static long n_malloc, n_calloc, n_realloc, n_free;
#define LR_MAXLIVE 4096
static void *lr_live[LR_MAXLIVE];
static size_t lr_size[LR_MAXLIVE];
static int lr_nlive, lr_overflow;

static void lr_add(void *p, size_t n) {
  if (!p)
    return;
  if (lr_nlive < LR_MAXLIVE) {
    lr_live[lr_nlive] = p;
    lr_size[lr_nlive++] = n;
  } else
    lr_overflow = 1;
}

static int lr_del(void *p, size_t *n) {
  if (!p)
    return 1;
  for (int i = 0; i < lr_nlive; i++)
    if (lr_live[i] == p) {
      if (n)
        *n = lr_size[i];
      lr_live[i] = lr_live[--lr_nlive];
      lr_size[i] = lr_size[lr_nlive];
      return 1;
    }
  return 0;
}

static int lr_foreign; /* a free or realloc of a block the counter never saw */

static void *lr_malloc(size_t n) {
  n_malloc++;
  void *p = malloc(n);
  lr_add(p, n);
  return p;
}

static void *lr_calloc(size_t a, size_t n) {
  n_calloc++;
  void *p = calloc(a, n);
  lr_add(p, a * n);
  return p;
}

static void *lr_realloc(void *o, size_t n) {
  n_realloc++;
  size_t on = 0;
  /* (taken out before: o is not read after) */
  int had = lr_del(o, &on);
  void *p = realloc(o, n);
  if (p) {
    if (!had)
      lr_foreign++;
    lr_add(p, n);
  } else if (o && had)
    lr_add(o, on);
  return p;
}

static void lr_free(void *o) {
  if (o) {
    n_free++;
    if (!lr_del(o, 0))
      lr_foreign++;
  }
  free(o);
}

#define malloc(n)     lr_malloc(n)
#define calloc(a, n)  lr_calloc(a, n)
#define realloc(o, n) lr_realloc(o, n)
#define free(o)       lr_free(o)
#include "dj/mdj_library.h"
#include "only_tests.h"
#undef malloc
#undef calloc
#undef realloc
#undef free
#include "check.h"

static long allocs(void) {
  return n_malloc + n_calloc + n_realloc + n_free;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: libram_test EXPORT.pdb\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  printf(
      "libram_test: the library's load and sorts take no heap block but the parse's own arrays (release A63's second step)\n");
  /* [1] the load */
  mdj_lib_t L;
  long m0 = n_malloc, c0 = n_calloc, r0 = n_realloc;
  int nt = mdj_lib_load(&L, argv[1]);
  if (nt <= 0) {
    CHECK(0, "the synthetic export loads (%d)", nt);
    return verdict();
  }
  long lm = n_malloc - m0, lc = n_calloc - c0, lrr = n_realloc - r0;
  void *arrays[7] = {L.t, L.artists, L.albums, L.keys, L.pl, L.ple, L.art};
  int narr = 0, held = 0;
  for (int i = 0; i < 7; i++)
    if (arrays[i]) {
      narr++;
      for (int k = 0; k < lr_nlive; k++)
        if (lr_live[k] == arrays[i]) {
          held++;
          break;
        }
    }
  printf("  (the export: %d tracks, %u artists, %u albums, %u keys, %u playlists, %u entries)\n", nt, L.nart, L.nalb,
         L.nkey, L.npl, L.nple);
  CHECK(
      lm + lc == 1,
      "[1] the load's malloc and calloc calls: %ld (the page block alone, 1; step 1's spd-03 and spd-05 made 5 more: the counts, their list, the name pairs)",
      lm + lc);
  CHECK(lrr > 0, "[1] the arrays grew and were trimmed by realloc: %ld calls", lrr);
  CHECK(
      !lr_overflow && !lr_foreign && narr >= 6 && held == narr && lr_nlive == narr,
      "[1] the blocks held after the load are the library's arrays and nothing else: %d held, %d arrays (step 1: the counts' block held beside them)",
      lr_nlive, narr);
  /* [3] the counts and the names, against the slow lookups the load had before spd-03 and spd-05 */
  int badc = 0, dupid = 0;
  for (uint32_t i = 0; i < L.npl; i++) {
    if ((int)L.pl[i].ntracks != mdj_lib_playlist_count(&L, L.pl[i].id))
      badc++;
    for (uint32_t k = 0; k < i; k++)
      if (L.pl[k].id == L.pl[i].id)
        dupid++;
  }
  CHECK(L.pl_counted && L.npl > 0 && badc == 0,
        "[3] each playlist's count in its row is mdj_lib_playlist_count's: %u playlists, %d differ%s", L.npl, badc,
        dupid ? " (ids shared)" : "");
  int badn = 0;
  for (uint32_t i = 0; i < L.n; i++) {
    const mdj_track_t *t = &L.t[i];
    if (strncmp(t->artist, mdj_lib_name(L.artists, L.nart, t->artist_id), sizeof t->artist - 1) ||
        strncmp(t->album, mdj_lib_name(L.albums, L.nalb, t->album_id), sizeof t->album - 1) ||
        strncmp(t->key, mdj_lib_name(L.keys, L.nkey, t->key_id), sizeof t->key - 1))
      badn++;
  }
  CHECK(badn == 0,
        "[3] each track's artist, album and key are mdj_lib_name's (the first row of the id): %d of %u differ", badn,
        L.n);
  /* [2] the sorts, and [3] their order against qsort on the rows */
  mdj_track_t *ref = (mdj_track_t *)malloc((size_t)L.n * sizeof *ref);
  static int (*const cmpr[4])(const void *, const void *) = {cmp_title, cmp_artist, cmp_bpm, cmp_key};
  for (int mode = 0; mode < 4 && ref; mode++) {
    memcpy(ref, L.t, (size_t)L.n * sizeof *ref);
    qsort(ref, L.n, sizeof *ref, cmpr[mode]);
    long a0 = allocs();
    mdj_lib_sort(&L, mode);
    long da = allocs() - a0;
    CHECK(da == 0, "[2] mdj_lib_sort by %s: %ld allocator calls (0; step 1's spd-02 took a block of pointers)",
          mdj_sort_names[mode], da);
    CHECK(!memcmp(ref, L.t, (size_t)L.n * sizeof *ref),
          "[3] its order is qsort's on the rows with the row comparator (the order before spd-02), %u rows", L.n);
  }
  free(ref);
  mdj_lib_free(&L);
  CHECK(lr_nlive == 0 && !lr_foreign, "[3] mdj_lib_free gives back every block: %d still held", lr_nlive);
  return verdict();
}
