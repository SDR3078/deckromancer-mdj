/* hatch_test.c — the player's ways back to the stock app (mdj_hatch.h) and the GPIO-button polarity they rest on
 * (mdj_input.h), FINDINGS Addendum 42. The record bytes are built at the driver's LEVELS: EJECT and SHIFT active-low
 * (0 = pressed: the driver's own long-eject poller and cdmp_next agree), TOUCH already inverted by the driver. */
#define _GNU_SOURCE
#include "common/mdj_input.h"
#include "common/mdj_hatch.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include "check.h"

static void rec(uint8_t *r, int eject_level, int shift_level, int touch) { /* raw levels, as /dev/keyb delivers them */
  memset(r, 0, MDJ_KEYB_REC);
  /* the ladder words idle (0xFFFFFFFF, Addendum 58) */
  memset(r, 0xff, 12);
  r[30] = (uint8_t)eject_level;
  r[32] = (uint8_t)shift_level;
  r[34] = (uint8_t)touch;
}

/* feed `ms` of records at 500 Hz with SHIFT/EJECT pressed or not; returns the first GO seen (or NONE) and advances *t;
 * counts the "keep holding" and "release" verdicts */
static int hold(mdj_hatch_t *h, int shift_pressed, int eject_pressed, int ms, int64_t *t, int *toasts, int *readies) {
  uint8_t r[MDJ_KEYB_REC];
  mdj_input_t in;
  int go = MDJ_HATCH_NONE;
  for (int k = 0; k * 2 < ms; k++) {
    rec(r, !eject_pressed, !shift_pressed, 0);
    mdj_input_decode(r, &in);
    int v = mdj_hatch_buttons(h, in.shift_down, in.eject_down, *t);
    *t += 2000;
    if (v == MDJ_HATCH_TOAST && toasts)
      (*toasts)++;
    if (v == MDJ_HATCH_READY && readies)
      (*readies)++;
    if (v == MDJ_HATCH_GO && go == MDJ_HATCH_NONE)
      go = v;
  }
  return go;
}

int main(void) {
  printf("[1] the /dev/keyb GPIO fields, normalised (mdj_input.h)\n");
  uint8_t r[MDJ_KEYB_REC];
  mdj_input_t in;
  rec(r, 1, 1, 0);
  mdj_input_decode(r, &in);
  CHECK(!in.eject_down && !in.shift_down && !in.touched, "levels 1/1, touch 0 -> nothing pressed, not touched");
  rec(r, 0, 0, 1);
  mdj_input_decode(r, &in);
  CHECK(in.eject_down && in.shift_down && in.touched,
        "levels 0/0 (active-low), touch 1 -> EJECT + SHIFT pressed, touched");
  rec(r, 1, 0, 0);
  mdj_input_decode(r, &in);
  CHECK(in.shift_down && !in.eject_down,
        "SHIFT level 0 alone -> only SHIFT pressed (the player used to read this as 'released')");

  printf("[2] SHIFT+EJECT held 3 s, then let go, hands the unit back (mdj_hatch.h)\n");
  mdj_hatch_t h;
  int64_t t;
  int toasts, readies;
  memset(&h, 0, sizeof h);
  t = 1000000;
  toasts = readies = 0;
  hold(&h, 0, 0, 100, &t, 0, 0); /* both released: armed */
  CHECK(hold(&h, 1, 1, 2900, &t, &toasts, &readies) == MDJ_HATCH_NONE, "held 2.9 s: not yet");
  CHECK(toasts == 1 && readies == 0, "exactly one 'keep holding' toast, after 1 s");
  CHECK(hold(&h, 1, 1, 1500, &t, &toasts, &readies) == MDJ_HATCH_NONE,
        "held on to 4.4 s: still NO hand-over while the buttons are down (the driver's long EJECT is ~4.1 s: B2)");
  CHECK(readies == 1 && toasts == 1, "exactly one 'release' prompt, at 3 s");
  CHECK(hold(&h, 0, 0, 10, &t, 0, 0) == MDJ_HATCH_GO, "let go after 3 s: hand over");

  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  hold(&h, 1, 1, 3100, &t, 0, 0);
  CHECK(hold(&h, 0, 1, 10, &t, 0, 0) == MDJ_HATCH_GO, "after 3 s, SHIFT up with EJECT still down: hand over");
  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  hold(&h, 1, 1, 3100, &t, 0, 0);
  CHECK(hold(&h, 1, 0, 10, &t, 0, 0) == MDJ_HATCH_GO, "after 3 s, EJECT up with SHIFT still down: hand over");

  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  {
    int64_t t0 = t;
    uint8_t rr[MDJ_KEYB_REC];
    mdj_input_t ii;
    int64_t at = -1;
    for (int k = 0; k < 6000 && at < 0; k++) {
      rec(rr, 0, 0, 0);
      mdj_input_decode(rr, &ii);
      if (mdj_hatch_buttons(&h, ii.shift_down, ii.eject_down, t) == MDJ_HATCH_GO)
        at = t - t0;
      t += 2000;
    }
    CHECK(at >= MDJ_HATCH_FORCE_US && at < MDJ_HATCH_FORCE_US + 4000,
          "never released (a jammed button): hands over at 10 s anyway");
  }

  memset(&h, 0, sizeof h);
  t = 1000000;
  CHECK(
      hold(&h, 1, 1, 12000, &t, 0, 0) == MDJ_HATCH_NONE && hold(&h, 0, 0, 10, &t, 0, 0) == MDJ_HATCH_NONE,
      "never armed (both read 'pressed' from the very first record, e.g. a zero-filled record): 12 s + release never fire");
  memset(&h, 0, sizeof h);
  t = 1000000;
  {
    uint8_t z[MDJ_KEYB_REC];
    memset(z, 0, sizeof z);
    mdj_input_decode(z, &in);
    int go = 0;
    for (int k = 0; k < 6000; k++) {
      go |= mdj_hatch_buttons(&h, in.shift_down, in.eject_down, t) == MDJ_HATCH_GO;
      t += 2000;
    }
    CHECK(!go, "12 s of all-zero records (a driver that has not filled the fields) never fire it");
  }

  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  int a1 = hold(&h, 1, 1, 2000, &t, 0, 0);
  int a2 = hold(&h, 0, 0, 100, &t, 0, 0);
  int a3 = hold(&h, 1, 1, 2000, &t, 0, 0);
  int a4 = hold(&h, 0, 0, 100, &t, 0, 0);
  CHECK(a1 == MDJ_HATCH_NONE && a2 == MDJ_HATCH_NONE && a3 == MDJ_HATCH_NONE && a4 == MDJ_HATCH_NONE,
        "2 s + release + 2 s + release: the hold restarts, no hand-over");
  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  CHECK(hold(&h, 1, 0, 5000, &t, 0, 0) == MDJ_HATCH_NONE && hold(&h, 0, 0, 10, &t, 0, 0) == MDJ_HATCH_NONE,
        "SHIFT alone for 5 s, released: nothing");
  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  CHECK(hold(&h, 0, 1, 5000, &t, 0, 0) == MDJ_HATCH_NONE && hold(&h, 0, 0, 10, &t, 0, 0) == MDJ_HATCH_NONE,
        "EJECT alone for 5 s (the stock long-eject gesture), released: nothing");
  memset(&h, 0, sizeof h);
  t = 1000000;
  hold(&h, 0, 0, 100, &t, 0, 0);
  hold(&h, 0, 1, 1000, &t, 0, 0);
  hold(&h, 1, 1, 3100, &t, 0, 0);
  CHECK(hold(&h, 0, 0, 10, &t, 0, 0) == MDJ_HATCH_GO,
        "EJECT first, then SHIFT, both 3 s, released: hand over (the 3 s count from when both are down)");

  printf("[3] MDJ_STOCK* in the stick root, as people write it (mdj_hatch.h)\n");
  char dir[] = "/tmp/hatchtest.XXXXXX";
  if (!mkdtemp(dir))
    return 2;
  char p[700];
  int ok_all = 1;

  struct {
    const char *name;
    int is_dir, want;
  } cases[] = {{"MDJ_STOCK", 0, 1},   {"mdj_stock.txt", 0, 1}, {"MDJ_STOCK.rtf", 0, 1}, {"Mdj_Stock", 1, 1},
               {"._MDJ_STOCK", 0, 0}, {"MDJ_STOC", 0, 0},      {"MY_MDJ_STOCK", 0, 0},  {"export.pdb", 0, 0}};

  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
    char d[300];
    snprintf(d, sizeof d, "%s/c%u", dir, i);
    mkdir(d, 0755);
    snprintf(p, sizeof p, "%s/%s", d, cases[i].name);
    if (cases[i].is_dir)
      mkdir(p, 0755);
    else {
      FILE *f = fopen(p, "w");
      if (f)
        fclose(f);
    }
    int got = mdj_hatch_dir(d);
    if (got != cases[i].want) {
      CHECK(0, "'%s' (%s): got %d, want %d", cases[i].name, cases[i].is_dir ? "folder" : "file", got, cases[i].want);
      ok_all = 0;
    }
  }
  CHECK(
      ok_all,
      "MDJ_STOCK / mdj_stock.txt / MDJ_STOCK.rtf / a folder count; ._MDJ_STOCK, MDJ_STOC, MY_MDJ_STOCK, export.pdb do not");
  CHECK(!mdj_hatch_dir("/no/such/dir"), "an unreadable root: no hatch, no crash");
  {
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {
    }
  }

  if (fails)
    return verdict();
  printf("ALL HATCH TESTS PASSED: 0 failure(s)\n"); /* verify.sh asks for this line */
  return 0;
}
