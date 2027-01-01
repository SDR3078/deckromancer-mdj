/* libcut_test — a library cut short says so, on the screen and in the log (release A64; FINDINGS Addendum 102 §4).
 *
 * The player holds 4,096 tracks, 256 playlists, 16,384 entries of them, 2,048 artists, 2,048 albums, 512 keys, and
 * lists 2,048 entries of one playlist. An export with more was cut without a word, and so was one whose file breaks
 * off. The player whole (src/mdj_player.c, its main renamed), as its sim runs it, on libraries made here, every name in
 * them "SECRET ...": what the DJ sees is compared by its pixels (tests/seen.h), and no name may be in the log.
 *   [1] a library that is exactly as large as may be: no message, no "OF" in the lists' heads
 *   [2] more tracks, playlists, playlist entries, artists or covers than fit: the message as the stick is mounted, in
 *       the browser and on the deck's screen, whole; how many there are in the lists' heads and in the info; the
 *       numbers in the log. (Covers: in the log alone.)
 *   [3] a playlist of 3,000 entries: its head says so
 *   [4] a file that breaks off: cut short, a page's link that leads nowhere or back; the last page's link past the end,
 *       as rekordbox writes it, is none
 *   [5] no memory for all of the tracks: the same as too many
 *   [6] the other player's library over LINK: the same message; none on the screen when the DJ is not looking at it
 *   [7] nothing of the libraries' names in the log of all this
 *
 * usage: libcut_test WORK_DIR   (opens a port on loopback: 27561) */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <arpa/inet.h>

static size_t t_most; /* realloc refuses more than this many bytes (0: none) */

static void *t_realloc(void *p, size_t n) {
  if (t_most && n > t_most) {
    errno = ENOMEM;
    return 0;
  }
  return realloc(p, n);
}

#define realloc(p, n) t_realloc(p, n)
#define main          mdj_player_main
#include "../src/mdj_player.c"
#undef main
#undef realloc
#include "seen.h"
#include "check.h"
#define PORT 27561
#define LO   0x7f000001u

/* ---- the player's log ---- */
static char log_path[600];
static long log_from;

static void log_mark(void) {
  struct stat st;
  fflush(stderr);
  log_from = stat(log_path, &st) ? 0 : (long)st.st_size;
}

static const char *log_since(long from) {
  static char b[1 << 18];
  fflush(stderr);
  FILE *f = fopen(log_path, "rb");
  size_t n = 0;
  if (f) {
    fseek(f, from, SEEK_SET);
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
  }
  b[n] = 0;
  return b;
}

/* ---- an export.pdb as rekordbox lays one out: pages of 4,096 bytes, each table's one after the other ---- */
#define PAGE 4096
static uint8_t *pdb;
static uint32_t pdb_pages, pdb_cap;

typedef struct {
  uint32_t type, first, last;
} table_t;

static table_t table[8]; /* (seven of them: tracks, artists, albums, keys, playlists, entries, covers) */
static int tables;
static uint32_t heap, rows; /* of the page under way */

static void put(uint8_t *p, uint32_t v, int n) {
  for (int i = 0; i < n; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}

static uint8_t *page_of(uint32_t i) {
  return pdb + (size_t)i * PAGE;
}

static uint32_t new_page(uint32_t type) {
  if (pdb_pages == pdb_cap) {
    pdb_cap = pdb_cap ? pdb_cap * 2 : 256;
    pdb = realloc(pdb, (size_t)pdb_cap * PAGE);
  }
  uint8_t *p = page_of(pdb_pages);
  memset(p, 0, PAGE);
  put(p + 4, pdb_pages, 4);
  put(p + 8, type, 4);
  p[0x1b] = 0x24; /* (a page of rows) */
  heap = rows = 0;
  return pdb_pages++;
}

static void begin_table(uint32_t type) {
  table[tables].type = type;
  table[tables].first = table[tables].last = new_page(type);
  tables++;
}

static void add_row(const uint8_t *r, uint32_t n) {
  uint32_t groups = rows / 16 + 1;
  if (heap + n + 1 > PAGE - 0x28 - groups * 0x24) {
    table_t *t = &table[tables - 1];
    uint32_t next = new_page(t->type);
    put(page_of(t->last) + 0x0c, next, 4);
    t->last = next;
  }
  uint8_t *p = page_of(table[tables - 1].last);
  memcpy(p + 0x28 + heap, r, n);
  uint8_t *end = p + PAGE - rows / 16 * 0x24;
  put(end - 6 - 2 * (rows % 16), heap, 2);
  put(end - 4, (uint32_t)(end[-4] | end[-3] << 8) | 1u << (rows % 16), 2);
  heap += (n + 1) & ~1u;
  rows++;
  put(p + 0x18, rows | rows << 13, 3);
}

/* a short text as the format has it, at p; its length */
static uint32_t text_at(uint8_t *p, const char *s) {
  size_t n = strlen(s);
  p[0] = (uint8_t)((n + 1) << 1 | 1);
  memcpy(p + 1, s, n);
  return (uint32_t)n + 1;
}

typedef struct {
  uint32_t tracks, artists, playlists, entries, covers, albums, keys;
} size_of_lib_t;

static uint32_t rand_id(uint32_t i, uint32_t n) {
  return n ? 1 + i * 7919u % n : 0;
}

static void build(const size_of_lib_t *z) {
  uint8_t r[400];
  char s[80];
  pdb_pages = 0;
  tables = 0;
  new_page(0); /* the file's header, filled in at the end */
  begin_table(0);
  for (uint32_t i = 1; i <= z->tracks; i++) {
    memset(r, 0, 0x88);
    put(r, 0x24, 2);
    put(r + 0x1c, i <= z->covers ? i : 0, 4);
    put(r + 0x38, 12000 + i % 900, 4);
    put(r + 0x44, rand_id(i, z->artists), 4);
    put(r + 0x48, i, 4);
    put(r + 0x54, 200, 2);
    uint32_t n = 0x88;
    for (int k = 0; k < 21; k++) {
      put(r + 0x5e + 2 * k, n, 2);
      s[0] = 0;
      if (k == 17)
        snprintf(s, sizeof s, "SECRET TITLE %05u", i);
      if (k == 20)
        snprintf(s, sizeof s, "/Contents/SECRET/%05u.mp3", i);
      n += text_at(r + n, s);
    }
    add_row(r, n);
  }
  begin_table(2);
  for (uint32_t i = 1; i <= z->artists; i++) {
    put(r, 0x60, 2);
    put(r + 2, 0, 2);
    put(r + 4, i, 4);
    r[8] = 3;
    r[9] = 10;
    snprintf(s, sizeof s, "SECRET ARTIST %04u", i);
    add_row(r, 10 + text_at(r + 10, s));
  }
  begin_table(3);
  for (uint32_t i = 1; i <= z->albums; i++) {
    memset(r, 0, 22);
    put(r, 0x80, 2);
    put(r + 8, 1, 4);
    put(r + 12, i, 4);
    r[20] = 3;
    r[21] = 22;
    snprintf(s, sizeof s, "SECRET ALBUM %04u", i);
    add_row(r, 22 + text_at(r + 22, s));
  }
  begin_table(5);
  for (uint32_t i = 1; i <= z->keys; i++) {
    put(r, i, 4);
    put(r + 4, i, 4);
    snprintf(s, sizeof s, "SECRET %03u", i);
    add_row(r, 8 + text_at(r + 8, s));
  }
  begin_table(7);
  for (uint32_t i = 1; i <= z->playlists; i++) {
    memset(r, 0, 20);
    put(r + 8, i - 1, 4);
    put(r + 12, i, 4);
    snprintf(s, sizeof s, "SECRET LIST %04u", i);
    add_row(r, 20 + text_at(r + 20, s));
  }
  begin_table(8);
  for (uint32_t i = 0; i < z->entries; i++) { /* spread over the playlists, or all in the one */
    put(r, i / z->playlists + 1, 4);
    put(r + 4, rand_id(i, z->tracks), 4);
    put(r + 8, i % z->playlists + 1, 4);
    memset(r + 12, 0, 12);
    add_row(r, 24);
  }
  begin_table(13);
  for (uint32_t i = 1; i <= z->covers; i++) {
    put(r, i, 4);
    snprintf(s, sizeof s, "/PIONEER/Artwork/SECRET%05u.jpg", i);
    add_row(r, 4 + text_at(r + 4, s));
  }
  uint8_t *h = page_of(0);
  memset(h, 0, PAGE);
  put(h + 4, PAGE, 4);
  put(h + 8, (uint32_t)tables, 4);
  put(h + 12, pdb_pages, 4);
  for (int i = 0; i < tables; i++) {
    uint8_t *t = h + 0x1c + 16 * i;
    put(t, table[i].type, 4);
    put(t + 8, table[i].first, 4);
    put(t + 12, table[i].last, 4);
    /* the last page's link leads to the page a new row would go to, which is not there yet: so rekordbox writes it */
    put(page_of(table[i].last) + 0x0c, pdb_pages + (uint32_t)i, 4);
  }
}

static char stick[600], pdb_path[700];

static void write_pdb(size_t bytes) {
  FILE *f = fopen(pdb_path, "wb");
  if (!f || fwrite(pdb, 1, bytes, f) != bytes || fclose(f)) {
    perror(pdb_path);
    exit(2);
  }
}

static size_t whole_file(void) {
  return (size_t)pdb_pages * PAGE;
}

/* ---- the player ---- */
static app_t *new_app(void) {
  app_t *a = calloc(1, sizeof *a);
  a->au.run = 1;
  pthread_mutex_init(&a->dk.mx, 0);
  a->dk.pitch_q16 = a->dk.fader_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  mdj_rd_init(&a->inp.rd);
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->cfg.set);
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  mdj_sync_init(&a->net.sync, 0);
  a->net.bt.idx = INT64_MIN;
  a->simu.sim = 1;
  a->simu.shots = stick; /* (where the sim puts the other player's library while it is read) */
  a->ui.screen = SCREEN_BROWSE;
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  return a;
}

/* the stick put in: its library read as the player reads it. 1 when it is there */
static int mount_it(app_t *a) {
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  a->nav.have_lib = 0;
  a->nav.browse_remote = 0;
  a->ui.toast[0] = 0;
  a->ui.toast_until_ms = 0;
  a->usb.stick_present = a->usb.hatch_checked = a->usb.km_read = 0;
  a->usb.bad_pdb_size = 0;
  log_mark();
  int n = app_mount_stick(a);
  a->nav.have_lib = n > 0;
  a->nav.info_ok = 0;
  return n > 0;
}

/* the message as each screen shows it */
static int message_seen(app_t *a, const char *text) {
  int was = a->ui.screen, r = 1;
  a->ui.screen = SCREEN_BROWSE;
  r &= seen_message(a, text);
  a->ui.screen = SCREEN_DECK; /* (no track: the empty deck's) */
  r &= seen_message(a, text);
  static mdj_deck_t d;
  mdj_grid_t g = {0, 0};
  mdj_deck_init(&d, 0, 44100 * 60, 44100, g);
  a->dk.deck = &d; /* (with one) */
  a->trk.total = 44100 * 60;
  r &= seen_message(a, text);
  a->dk.deck = 0;
  mdj_deck_free(&d);
  a->ui.screen = was;
  return r;
}

/* the head of the list shown: its right end reads `text`, and nothing else stands there */
static int head_reads(app_t *a, const char *text) {
  a->ui.toast_until_ms = 0;
  a->ui.screen = SCREEN_BROWSE;
  mdj_fb_t *f = seen_fb();
  app_draw(a, f);
  const int w = mdj_fb_textw(&MDJ_F_SMALL, text), x = 474 - w;
  int r =
      seen_in(f, &MDJ_F_SMALL, x, 2, text, mdj_rgb565(170, 170, 190), mdj_rgb565(24, 24, 34), x - 10, 0, w + 16, 16);
  free(f->mem);
  free(f);
  return r;
}

static int info_reads(app_t *a, int line, const char *text) {
  a->ui.toast_until_ms = 0;
  a->ui.screen = SCREEN_BROWSE;
  app_br_up(a); /* (BACK at the source's top: its info) */
  mdj_fb_t *f = seen_fb();
  app_draw(a, f);
  int r = a->nav.br.info && seen_in(f, &MDJ_F_MED, 24, 40 + 26 * line, text, mdj_rgb565(205, 205, 215),
                                    mdj_rgb565(6, 6, 10), 20, 40 + 26 * line, 450, 16);
  a->nav.br.info = 0;
  free(f->mem);
  free(f);
  return r;
}

static void at_the_limits(app_t *a) {
  printf("[1] a library as large as may be\n");
  const size_of_lib_t z = {4096, 2048, 256, 16384, 2048, 2048, 512};
  build(&z);
  write_pdb(whole_file());
  int m = mount_it(a);
  const char *lg = log_since(log_from);
  const mdj_lib_t *L = &a->nav.lib;
  int message = a->ui.toast[0] != 0;
  app_br_enter(a, 0);
  int tracks = head_reads(a, "1/4096");
  app_br_enter(a, 1);
  int lists = head_reads(a, "1/256");
  app_browse_reset(a, 0);
  CHECK(
      m && L->n == 4096 && L->npl == 256 && L->nple == 16384 && L->nart == 2048 && L->nalb == 2048 && L->nkey == 512 &&
          L->nart_rows == 2048 && !message && !strstr(lg, "cut short"),
      "4,096 tracks, 256 playlists, 16,384 entries, 2,048 artists and albums, 512 keys, 2,048 covers: all there, no message");
  CHECK(tracks && lists && info_reads(a, 0, "TRACKS      4096") && info_reads(a, 1, "PLAYLISTS   256"),
        "the lists' heads read 1/4096 and 1/256, the info 4096 and 256");
}

static void past_the_limits(app_t *a) {
  printf("[2] more than fits\n");

  static const struct {
    size_of_lib_t z;
    const char *text, *log, *head, *info;
    int list;
  } C[7] = {
      {{5000, 100, 20, 200, 10},
       "LIBRARY: ONLY 4096 OF 5000 TRACKS",
       "cut short: left out 904 of 5000 tracks, 0 of 20 playlists, 0 of 200 playlist entries, 0 artists, albums and keys, 0 covers; 0 table(s) broken off",
       "1/4096 OF 5000",
       "TRACKS      4096 OF 5000",
       0},
      {{500, 100, 300, 600, 10},
       "LIBRARY: ONLY 256 OF 300 PLAYLISTS",
       "0 of 500 tracks, 44 of 300 playlists, 0 of 600 playlist entries, 0 artists",
       "1/256 OF 300",
       "PLAYLISTS   256 OF 300",
       1},
      {{500, 100, 40, 20000, 10},
       "LIBRARY: SOME PLAYLISTS CUT SHORT",
       "0 of 40 playlists, 3616 of 20000 playlist entries, 0 artists",
       "1/40",
       "PLAYLISTS   40",
       1},
      {{500, 2500, 20, 200, 10},
       "LIBRARY: SOME ARTISTS OR ALBUMS MISSING",
       "0 of 200 playlist entries, 452 artists, albums and keys, 0 covers",
       "1/500",
       "TRACKS      500",
       0},
      {{500, 100, 20, 200, 10, 2100, 0},
       "LIBRARY: SOME ARTISTS OR ALBUMS MISSING",
       "0 of 200 playlist entries, 52 artists, albums and keys, 0 covers",
       "1/500",
       "TRACKS      500",
       0},
      {{500, 100, 20, 200, 10, 0, 530},
       "LIBRARY: SOME ARTISTS OR ALBUMS MISSING",
       "0 of 200 playlist entries, 18 artists, albums and keys, 0 covers",
       "1/500",
       "TRACKS      500",
       0},
      {{3000, 100, 20, 200, 2500},
       0,
       "0 artists, albums and keys, 452 covers; 0 table(s) broken off",
       "1/3000",
       "TRACKS      3000",
       0}};

  for (int i = 0; i < 7; i++) {
    build(&C[i].z);
    write_pdb(whole_file());
    int m = mount_it(a);
    const char *lg = log_since(log_from);
    int said = strstr(lg, C[i].log) != 0;
    int seen = C[i].text ? message_seen(a, C[i].text) : !a->ui.toast[0];
    app_br_enter(a, C[i].list);
    int head = head_reads(a, C[i].head);
    app_browse_reset(a, 0);
    int info = info_reads(a, C[i].list, C[i].info);
    CHECK(m && said && seen && head && info, "%s%s; the list's head: %s; the info: %s; the numbers in the log%s",
          C[i].text ? "the screens say, whole: " : "covers: no message", C[i].text ? C[i].text : "", C[i].head,
          C[i].info,
          m && said && seen && head && info ? ""
          : !m                              ? " (NOT READ)"
          : !said                           ? " (NOT IN THE LOG)"
          : !seen                           ? " (THE MESSAGE IS NOT SEEN)"
          : !head                           ? " (THE HEAD IS NOT SEEN)"
                                            : " (THE INFO IS NOT SEEN)");
  }
}

static void long_playlist(app_t *a) {
  printf("[3] a playlist of 3,000 entries\n");
  const size_of_lib_t z = {3500, 100, 1, 3000, 10};
  build(&z);
  write_pdb(whole_file());
  int m = mount_it(a), message = a->ui.toast[0] != 0;
  app_br_enter(a, 1);
  log_mark();
  int o = app_browse_open(a);
  const char *lg = log_since(log_from);
  CHECK(m && !message && o == 1 && a->nav.br.nidx == 2048 && head_reads(a, "1/2048 OF 3000") &&
            strstr(lg, "browse: a playlist of 3000 entries: 2048 of them are listed"),
        "opened: 2,048 of them are listed, and the head says 1/2048 OF 3000");
  app_browse_reset(a, 0);
}

static void broken(app_t *a) {
  printf("[4] a file that breaks off\n");
  static const char said[] = "LIBRARY FILE DAMAGED: PARTS MISSING";
  const size_of_lib_t z = {800, 100, 20, 200, 10};
  for (int k = 0; k < 4; k++) {
    build(&z);
    const uint32_t third = table[0].first + 3;
    size_t bytes = whole_file();
    /* cut inside the tracks' table: the ones after it are gone too */
    if (k == 1)
      bytes = (size_t)third * PAGE + 100;
    if (k == 2)
      put(page_of(third) + 0x0c, 0x00ffffff, 4);
    if (k == 3)
      put(page_of(third) + 0x0c, table[0].first, 4);
    write_pdb(bytes);
    int m = mount_it(a);
    const char *lg = log_since(log_from);
    const uint32_t n = a->nav.lib.n, tabs = a->nav.lib.left.broken;
    if (!k) {
      CHECK(m && n == 800 && !tabs && !a->ui.toast[0],
            "whole, each table's last page leading to one that is not there yet: 800 tracks, no message");
      continue;
    }
    CHECK(m && n > 30 && n < 800 && tabs == (k == 1 ? 7 : 1) && message_seen(a, said) &&
              strstr(lg, "table(s) broken off"),
          "%s: %u tracks of 800 are there, and the screens say, whole: %s",
          k == 1   ? "its copying cut short"
          : k == 2 ? "a page's link leads out of the file"
                   : "a page's link leads back",
          n, said);
  }
}

/* what the browser says in place of the own stick's list */
static int source_says(app_t *a, const char *text) {
  a->ui.toast_until_ms = 0;
  a->ui.screen = SCREEN_BROWSE;
  mdj_fb_t *f = seen_fb();
  app_draw(a, f);
  const int x = (480 - mdj_fb_textw(&MDJ_F_MED, text)) / 2;
  int r = seen_in(f, &MDJ_F_MED, x, 124, text, mdj_rgb565(200, 200, 220), mdj_rgb565(6, 6, 10), 0, 120, 480, 24);
  free(f->mem);
  free(f);
  return r;
}

static void nothing_left(app_t *a) {
  static const char lost[] = "LIBRARY FILE DAMAGED: NO TRACK LEFT", none[] = "NO REKORDBOX LIBRARY ON THE STICK";

  static const struct {
    const char *what;
    int damaged;
  } C[7] = {{"cut off behind its first page", 1},
            {"10 bytes of it", 1},
            {"zeros", 1},
            {"a first page that names no table", 1},
            {"its tracks' table begins outside the file", 1},
            {"an export of no tracks", 0},
            {"cut off behind its first page once more", 1}};

  int right = 0;
  for (int k = 0; k < 7; k++) {
    const size_of_lib_t z = {k == 5 ? 0 : 300, 10, 5, 20, 5};
    build(&z);
    size_t bytes = whole_file();
    if (k == 0 || k == 6)
      bytes = PAGE;
    if (k == 1)
      bytes = 10;
    if (k == 2)
      memset(page_of(0), 0, bytes);
    if (k == 3)
      put(page_of(0) + 8, 0, 4);
    if (k == 4)
      put(page_of(0) + 0x1c + 8, 0x00ffffff, 4);
    write_pdb(bytes);
    const int m = mount_it(a), seen = message_seen(a, lost);
    const char *lg = log_since(log_from);
    const int ok = !m && seen == C[k].damaged && source_says(a, C[k].damaged ? lost : none) &&
                   !strstr(lg, "(it is damaged)") == !C[k].damaged && strstr(lg, "has no track this player can read") &&
                   !a->nav.lib.left.broken;
    if (!ok)
      printf("       %s: mounted %d, message %d, in the list's place %d\n", C[k].what, m, seen,
             source_says(a, C[k].damaged ? lost : none));
    right += ok;
  }
  /* the stick with a damaged one is pulled: nothing says any more that a library is damaged */
  a->usb.stick_present = 1; /* (as its mount leaves it, library or not) */
  app_stick_gone(a);
  const int gone = source_says(a, "INSERT A USB STICK");
  /* and right after a damaged one, one that is whole: nothing of it stays */
  write_pdb(PAGE);
  mount_it(a);
  const size_of_lib_t z = {300, 10, 5, 20, 5};
  build(&z);
  write_pdb(whole_file());
  const int m = mount_it(a);
  CHECK(
      right == 7 && gone && m && !a->ui.toast[0] && !a->usb.bad_pdb,
      "no track left, in five ways: the screens say, whole: %s; an export that is whole and has none: %s (%d of 7); the stick pulled: INSERT A USB STICK; a good one after them opens",
      lost, none, right);
}

static void no_memory(app_t *a) {
  printf("[5] no memory for all of it\n");
  const size_of_lib_t z = {3000, 100, 20, 200, 10};
  build(&z);
  write_pdb(whole_file());
  t_most = 2048 * sizeof(mdj_track_t);
  int m = mount_it(a);
  t_most = 0;
  CHECK(m && a->nav.lib.n == 2048 && message_seen(a, "LIBRARY: ONLY 2048 OF 3000 TRACKS"),
        "2,048 tracks of 3,000 found memory: the screens say, whole: LIBRARY: ONLY 2048 OF 3000 TRACKS");
}

static void over_link(app_t *a) {
  printf("[6] the other player's library\n");
  static mdj_link_t srv;
  if (mdj_link_open(&srv, 0, PORT, "/nonexistent", 0x7777, "srv") || mdj_link_serve_start(&srv, stick)) {
    CHECK(0, "the file service: %s", strerror(errno));
    return;
  }
  mdj_link_serve_on(&srv, 1);
  mdj_link_client_port = PORT;
  a->lnk.peer_ip = LO;
  snprintf(a->lnk.peer_name, sizeof a->lnk.peer_name, "MDJ peer");
  const size_of_lib_t z = {5000, 100, 20, 200, 10};
  build(&z);
  write_pdb(whole_file());
  log_mark();
  app_src(a, 1);
  const char *lg = log_since(log_from);
  int seen = a->lnk.have_rlib && a->nav.browse_remote && seen_message(a, "LIBRARY: ONLY 4096 OF 5000 TRACKS");
  app_br_enter(a, 0);
  CHECK(
      seen && head_reads(a, "1/4096 OF 5000") && strstr(lg, "cut short: left out 904 of 5000 tracks"),
      "fetched over LINK: the browser says, whole: LIBRARY: ONLY 4096 OF 5000 TRACKS, and the list's head how many there are");
  /* fetched again as it changed, with the own stick's list on the screen */
  a->nav.browse_remote = 0;
  a->ui.toast[0] = 0;
  const size_of_lib_t z2 = {5200, 100, 20, 200, 10};
  build(&z2);
  write_pdb(whole_file());
  log_mark();
  app_link_start(a, LO, "MDJ peer", LJ_WHY_HEARD);
  lg = log_since(log_from);
  CHECK(a->lnk.rlib.left.tracks == 1104 && !strstr(a->ui.toast, "LIBRARY") &&
            strstr(lg, "cut short: left out 1104 of 5200 tracks"),
        "another one fetched while the DJ looks at the own stick: in the log alone");
  mdj_link_close(&srv);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: libcut_test WORK_DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  signal(SIGPIPE, SIG_IGN);
  alarm(600);
  snprintf(log_path, sizeof log_path, "%s/libcut.log", argv[1]);
  int fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
  if (fd < 0) {
    perror(log_path);
    return 2;
  }
  dup2(fd, 2);
  close(fd);
  char p[700];
  snprintf(stick, sizeof stick, "%s/libcut_stick", argv[1]);
  mkdir(stick, 0755);
  snprintf(p, sizeof p, "%s/PIONEER", stick);
  mkdir(p, 0755);
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox", stick);
  mkdir(p, 0755);
  snprintf(pdb_path, sizeof pdb_path, "%s/PIONEER/rekordbox/export.pdb", stick);
  app_t *a = new_app();
  at_the_limits(a);
  past_the_limits(a);
  long_playlist(a);
  broken(a);
  nothing_left(a);
  no_memory(a);
  over_link(a);
  const char *all = log_since(0);
  CHECK(strlen(all) > 2000 && !strstr(all, "SECRET"), "[7] no name of any of these libraries in the log (%zu bytes)",
        strlen(all));
  remove(pdb_path);
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a);
  free(pdb);
  if (fails)
    return verdict();
  printf("PASSED: %d checks, 0 failure(s)\n", oks); /* ok64 of verify.sh takes their number, too */
  return 0;
}
