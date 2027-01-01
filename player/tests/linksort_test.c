/* linksort_test.c — the other player's library is sorted on the LINK job's thread, not on the main loop (the efficiency
 * review of A63's ml-01, DECISIONS Q288; release A63's second step, its item 8: the test that fails without it;
 * FINDINGS Addendum 99 §2.8).
 *
 * Before ml-01 the main loop sorted the library the LINK job had fetched and parsed when it took it (app_link_poll): a
 * 4,000-track library 109 M ARM instructions (15.6 M with spd-02), the screen, the keys and the network held meanwhile.
 * Since ml-01 the job sorts it on its own thread in the browser's sort as the job began; the main loop sorts it again
 * only if the DJ changed the sort meanwhile (app_lib_sorted). The player's own functions (src/mdj_player.c included
 * whole, its main renamed) on loopback, the device's way (the job on its thread); every qsort of the player's over the
 * library's tracks (as many items as the export has tracks, each a row or a pointer to one) counted by thread. Only the
 * player's functions that every tree since test player 6k has are used, so that it built on release A63's base until
 * its third step renamed the state (where it failed), given the pair, which trees before release A63's second step lack
 * (its two lines put first: FINDINGS Addendum 99 §2.8).
 *
 *   linksort_test STICK PORT      (STICK: a folder holding PIONEER/rekordbox/export.pdb, tests/bigpdb.py's; PORT: its
 *                                 file service's)
 *
 *   [1] LINK pressed (app_link_start), the library taken on the main loop (app_link_poll): its sort ran on the job's
 *       thread, none on the main loop's (before ml-01: one there)
 *   [2] the sort changed to ARTIST while the job ran: sorted again on the main loop, once (app_lib_sorted), as before
 *       ml-01
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1; 2 for a usage
 * error. */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include "common/mdj_thread.h" /* MDJ_LOAD, MDJ_STORE: the one pair (DECISIONS Q290) */

/* the library sorts by thread: every qsort of the player's over ls_n items of a track row's or a pointer's size */
static pthread_t ls_main;
static size_t ls_row;
static volatile size_t ls_n;
static volatile int ls_on, ls_main_sorts, ls_other_sorts;

static void ls_qsort(void *b, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {
  if (__atomic_load_n(&ls_on, __ATOMIC_ACQUIRE) && n == MDJ_LOAD(ls_n) && (sz == ls_row || sz == sizeof(void *)))
    __atomic_fetch_add(pthread_equal(pthread_self(), ls_main) ? &ls_main_sorts : &ls_other_sorts, 1, __ATOMIC_RELAXED);
  qsort(b, n, sz, cmp);
}

#define qsort(b, n, sz, cmp) ls_qsort(b, n, sz, cmp)
#define main                 mdj_player_main
#include "../src/mdj_player.c"
#undef main
#undef qsort
#include "check.h"

static int64_t ls_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: linksort_test STICK PORT\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  ls_main = pthread_self();
  ls_row = sizeof(mdj_track_t);
  uint16_t port = (uint16_t)atoi(argv[2]);
  char pdb[700];
  snprintf(pdb, sizeof pdb, "%s/PIONEER/rekordbox/export.pdb", argv[1]);
  printf("linksort_test: the other player's library sorted on the LINK job's thread, not on the main loop (ml-01)\n");
  mdj_lib_t L;
  int nt = mdj_lib_load(&L, pdb);
  mdj_lib_free(&L);
  if (nt <= 1) {
    CHECK(0, "the export at %s has no tracks to sort", pdb);
    return verdict();
  }
  MDJ_STORE(ls_n, (size_t)nt);
  mdj_link_t srv;
  if (mdj_link_open(&srv, 0, port, "/nonexistent", 0x7777, "srv") != 0 || mdj_link_serve_start(&srv, argv[1]) != 0) {
    CHECK(0, "the file service on %u", port);
    return verdict();
  }
  mdj_link_serve_on(&srv, 1);
  app_t *a = calloc(1, sizeof *a);
  pthread_mutex_init(&a->dk.mx, 0);
  mdj_settings_defaults(&a->cfg.set);
  mdj_link_client_port = port;
  /* (the LINK source picked) */
  a->nav.browse_remote = 1;
  int r[2][3];
  for (int c = 0; c < 2; c++) {
    /* (no copy: the job fetches, parses and sorts it) */
    if (a->lnk.have_rlib) {
      mdj_lib_free(&a->lnk.rlib);
      a->lnk.have_rlib = 0;
    }
    a->nav.br.sort = 0;
    a->cfg.set.browse_sort = 0;
    MDJ_STORE(ls_main_sorts, 0);
    MDJ_STORE(ls_other_sorts, 0);
    __atomic_store_n(&ls_on, 1, __ATOMIC_RELEASE);
    int s = app_link_start(a, 0x7f000001u, "MDJ peer", LJ_WHY_USER);
    /* (the DJ picks ARTIST while it runs: SORT keeps it in the settings, where the browser takes it as the library
     * arrives: app_browse_reset) */
    if (c == 1) {
      a->nav.br.sort = 1;
      a->cfg.set.browse_sort = 1;
    }
    int got = 0;
    int64_t t0 = ls_now();
    while (ls_now() - t0 < 20000000) {
      int p = app_link_poll(a);
      if (p) {
        got = p;
        break;
      }
      usleep(1000);
    }
    __atomic_store_n(&ls_on, 0, __ATOMIC_RELEASE);
    r[c][0] = s == 0 && got == 1 && a->lnk.have_rlib && (int)a->lnk.rlib.n == nt;
    r[c][1] = MDJ_LOAD(ls_other_sorts);
    r[c][2] = MDJ_LOAD(ls_main_sorts);
  }
  CHECK(
      r[0][0] && r[0][1] == 1 && r[0][2] == 0,
      "[1] the other player's library (%d tracks) taken: sorted on the LINK job's thread (%d), none on the main loop (%d; before ml-01, one)",
      nt, r[0][1], r[0][2]);
  CHECK(
      r[1][0] && r[1][1] == 1 && r[1][2] == 1,
      "[2] the sort changed to ARTIST while the job ran: sorted on the job's thread as it began (%d), again on the main loop once (%d: app_lib_sorted)",
      r[1][1], r[1][2]);
  mdj_link_close(&srv);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a);
  return verdict();
}
