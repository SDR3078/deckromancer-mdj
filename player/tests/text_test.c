/* text_test.c — the player's own text, list and strip functions, asked one question a line by tests/text_check.py,
 * which has the answers from elsewhere (FINDINGS Addendum 104). It judges nothing itself: read there what is checked.
 *
 * A text is its bytes in hex, "-" an empty one. Each stands in a block of its own size, so that a sanitizer sees a byte
 * read past it.
 *   letters TEXT                      each letter's code as it is drawn, and the number of its drawing: "code:number
 *                                     ..."
 *   string KIND SIZE TEXT             TEXT as the export's string of that kind (90: UTF-16, 40: long ASCII, 1: short
 *                                     ASCII), at the very end of its page, read into a field of SIZE bytes: the field's
 *                                     text
 *   library FILE                      an export.pdb, loaded: every track's title, artist, key and analysis path, then
 *                                     every playlist's name, all on one line
 *   paths FILE MODE                   an export.pdb, loaded and sorted: every track's id, and its path and analysis
 *                                     path as the loader asks for them; then how many tracks it has not, and the pieces
 *                                     that the rests of long paths fill and have: "left N, N of N pieces"
 *   copy SIZE TEXT                    mdj_text_copy into a field of SIZE bytes: the field's text
 *   join TEXT                         mdj_text_join: the text
 *   order TEXT TEXT                   mdj_text_cmp: -1, 0 or 1
 *   bpm OWN N                         mdj_text_bpm
 *   track ID BPM TITLE ARTIST KEY     one more track in the list
 *   sort MODE                         the list sorted as the browser sorts it: the ids in their new order
 *   jump MODE ROW WAY                 SHIFT with BROWSE from that row: the row it goes to
 *   cue TEXT                          TEXT (UTF-16, big-endian) as a memory cue's name in an analysis file: the name
 *                                     the deck has
 *   draw SIZE TEXT                    a text on the frame, 6x12 or 8x16: its rows of pixels, each in hex, a bit a pixel
 *   ways SIZE X Y TEXT                the same text at a place of the frame, drawn upright, turned and through a tint
 *                                     window: "same", or what differs
 *   title MS TEXT                     the deck's title that scrolls, at that moment: the rows of its window
 *   deck POS TOTAL LOOPIN LOOPOUT W   the deck's two strips for a track without an analysis (W 1: with a waveform of
 *                                     silence; 2: without one, the playhead of the big strip on the left; 3: without
 *                                     one, but with a BPM; 4: without one, but with beats): see deck()
 *   header OWN PITCH MASTER           the place of the BPM in the deck's top line, its rows of pixels: for a track of
 *                                     that BPM (times 100), at that pitch (65536: none), in SYNC with a master of that
 *                                     BPM (0: not in SYNC) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dj/mdj_library.h"
#include "dj/mdj_ui.h"
#include "only_tests.h"

_Static_assert(sizeof(((mdj_ui_meta_t *)0)->title) == sizeof(((mdj_track_t *)0)->title),
               "the deck's title is as long as the list's");
#define WIDE 480
#define HIGH 272
static mdj_lib_t list;
static uint8_t frame[WIDE * HIGH * 2];

/* ---- the words of a question ---- */
static char *text_of(const char *hex, size_t *n) {
  size_t size = hex[0] == '-' ? 0 : strlen(hex) / 2;
  char *text = malloc(size + 1);
  for (size_t i = 0; i < size; i++) {
    unsigned byte;
    if (sscanf(hex + 2 * i, "%2x", &byte) != 1)
      exit(2);
    text[i] = (char)byte;
  }
  text[size] = 0;
  if (n)
    *n = size;
  return text;
}

static void word(const char *text) {
  if (!text[0])
    printf("-");
  for (; *text; text++)
    printf("%02x", (uint8_t)*text);
}

static void say(const char *text) {
  word(text);
  printf("\n");
}

static mdj_fb_t a_frame(void) {
  mdj_fb_t f;
  memset(&f, 0, sizeof f);
  memset(frame, 0, sizeof frame);
  f.w = WIDE;
  f.h = HIGH;
  f.bpp = 16;
  f.stride = WIDE * 2;
  f.pages = 1;
  f.len = sizeof frame;
  f.mem = frame;
  f.fd = -1;
  return f;
}

static uint16_t at(int x, int y) {
  return ((const uint16_t *)frame)[y * WIDE + x];
}

static const mdj_font_t *font_of(const char *size) {
  return size[0] == '6' ? &MDJ_F_SMALL : &MDJ_F_MED;
}

static void say_rows(int x, int y, int w, int h, uint16_t ground) {
  for (int row = 0; row < h; row++) {
    for (int col = 0; col < w; col += 4) {
      int four = 0;
      for (int i = 0; i < 4; i++)
        four = four << 1 | (col + i < w && at(x + col + i, y + row) != ground);
      printf("%x", four);
    }
    printf(row + 1 < h ? " " : "\n");
  }
}

/* ---- a text ---- */
static void letters(const char *hex) {
  char *text = text_of(hex, 0);
  const char *s = text;
  for (uint32_t c; (c = mdj_text_letter(&s));)
    printf("%x:%d ", c, mdj_text_glyph(c));
  printf("| %d letters, %d bytes read\n", mdj_text_len(text), (int)(s - text));
  free(text);
}

static void string(const char *kind, const char *size, const char *hex) {
  size_t n;
  char *text = text_of(hex, &n);
  const unsigned k = (unsigned)strtoul(kind, 0, 16);
  const size_t head = k == 1 ? 1 : 4, room = (size_t)atoi(size);
  uint8_t *page = malloc(head + n);
  page[0] = (uint8_t)(k == 1 ? (n + 1) << 1 | 1 : k);
  if (k != 1) {
    page[1] = (uint8_t)(n + 4);
    page[2] = (uint8_t)((n + 4) >> 8);
    page[3] = 0;
  }
  memcpy(page + head, text, n);
  char *field = malloc(room);
  memset(field, 'x', room);
  pdb_string(page, (int)(head + n), 0, field, (int)room);
  say(field);
  free(field);
  free(page);
  free(text);
}

static void library(const char *file) {
  mdj_lib_t L;
  if (mdj_lib_load(&L, file) < 1) {
    printf("no library\n");
    return;
  }
  for (uint32_t i = 0; i < L.n; i++) {
    const char *field[4] = {L.t[i].title, L.t[i].artist, L.t[i].key, L.t[i].anlz};
    for (int k = 0; k < 4; k++) {
      word(field[k]);
      printf(" ");
    }
  }
  for (uint32_t i = 0; i < L.npl; i++) {
    word(L.pl[i].name);
    printf(" ");
  }
  printf("\n");
  mdj_lib_free(&L);
}

static void paths(const char *file, const char *mode) {
  static char text[PATH_MAX];
  mdj_lib_t L;
  if (mdj_lib_load(&L, file) < 1) {
    printf("no library\n");
    return;
  }
  mdj_lib_sort(&L, atoi(mode));
  for (uint32_t i = 0; i < L.n; i++) {
    printf("%u ", L.t[i].id);
    for (int anlz = 0; anlz < 2; anlz++) {
      mdj_lib_file(&L, &L.t[i], anlz, "", text, sizeof text);
      word(text);
      printf(" ");
    }
  }
  printf("left %u, %u of %u pieces\n", L.left.tracks, L.nrest, L.cap_rest);
  mdj_lib_free(&L);
}

static void copy(const char *size, const char *hex) {
  const size_t room = (size_t)atoi(size);
  char *text = text_of(hex, 0), *field = malloc(room);
  mdj_text_copy(field, room, text);
  say(field);
  free(field);
  free(text);
}

static void join(const char *hex) {
  char *text = text_of(hex, 0);
  mdj_text_join(text);
  say(text);
  free(text);
}

static void order(const char *one, const char *other) {
  char *a = text_of(one, 0), *b = text_of(other, 0);
  const int way = mdj_text_cmp(a, b), back = mdj_text_cmp(b, a);
  printf("%d\n", way == -back ? way : 99); /* (99: not the same from the other side) */
  free(a);
  free(b);
}

static void cue(const char *hex) {
  size_t n;
  uint8_t file[2048];
  char *text = text_of(hex, &n);
  const uint32_t entry = 88 + (uint32_t)n + 2, tag = 20 + entry, size = 28 + tag;
  memset(file, 0, sizeof file);
  memcpy(file, "PMAI", 4);
  mdj_put_be32(file + 4, 28);
  mdj_put_be32(file + 8, size);
  uint8_t *t = file + 28;
  memcpy(t, "PCO2", 4);
  mdj_put_be32(t + 4, 20);
  mdj_put_be32(t + 8, tag);
  mdj_put_be16(t + 16, 1);
  uint8_t *e = t + 20;
  memcpy(e, "PCP2", 4);
  mdj_put_be32(e + 4, 16);
  mdj_put_be32(e + 8, entry);
  e[0x10] = 1;
  mdj_put_be32(e + 0x14, 1000);
  mdj_put_be32(e + 0x28, (uint32_t)n + 2);
  memcpy(e + 0x2c, text, n);
  mdj_cues_t *C = calloc(1, sizeof *C);
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_grid_t none;
  memset(&none, 0, sizeof none);
  mdj_cues_load(C, file, (long)size);
  mdj_deck_init(d, NULL, 44100 * 60, 44100, none);
  mdj_deck_load_cues(d, C);
  if (d->mem_n == 1)
    say(d->mem_name[0]);
  else
    printf("%d cues\n", d->mem_n);
  mdj_deck_free(d);
  free(d);
  free(C);
  free(text);
}

/* ---- the lists ---- */
static void track(char *const *w) {
  char *title = text_of(w[2], 0), *artist = text_of(w[3], 0), *key = text_of(w[4], 0);
  if (list.n == list.cap_t) {
    list.cap_t = list.cap_t ? list.cap_t * 2 : 64;
    list.t = realloc(list.t, list.cap_t * sizeof *list.t);
  }
  mdj_track_t *t = &list.t[list.n++];
  memset(t, 0, sizeof *t);
  t->id = (uint32_t)strtoul(w[0], 0, 10);
  t->bpm100 = (uint32_t)atoi(w[1]);
  mdj_text_copy(t->title, sizeof t->title, title);
  mdj_text_copy(t->artist, sizeof t->artist, artist);
  mdj_text_copy(t->key, sizeof t->key, key);
  free(title);
  free(artist);
  free(key);
  printf("%u\n", list.n);
}

static void sort(const char *mode) {
  mdj_lib_sort(&list, atoi(mode));
  for (uint32_t i = 0; i < list.n; i++)
    printf("%u ", list.t[i].id);
  printf("\n");
}

static void jump(const char *mode, const char *row, const char *way) {
  mdj_browse_t b;
  memset(&b, 0, sizeof b);
  b.rows = 18;
  b.sort = atoi(mode);
  mdj_browse_move(&b, &list, atoi(row));
  mdj_browse_jump_letter(&b, &list, atoi(way));
  printf("%d\n", b.sel);
}

/* ---- the screen ---- */
static void draw(const char *size, const char *hex) {
  char *text = text_of(hex, 0);
  mdj_fb_t f = a_frame();
  const mdj_font_t *F = font_of(size);
  const int wide = mdj_fb_print(&f, F, 0, 0, text, 0xFFFF, 0);
  if (wide != mdj_fb_textw(F, text))
    printf("the width measured is not the width drawn\n");
  else
    say_rows(0, 0, wide < WIDE ? wide : WIDE, F->h, 0);
  free(text);
}

/* the text at (x,y), which may lie partly off the frame, stored three ways: straight, turned by 180 degrees, and pixel
 * by pixel through a tint window over the whole frame, whose colour is the ink's own */
static void ways(const char *size, const char *x, const char *y, const char *hex) {
  static uint8_t upright[sizeof frame];
  char *text = text_of(hex, 0);
  const char *differs = "same";
  mdj_fb_t f = a_frame();
  mdj_fb_print(&f, font_of(size), atoi(x), atoi(y), text, 0xFFFF, 0);
  memcpy(upright, frame, sizeof frame);
  f = a_frame();
  f.turn = 1;
  mdj_fb_print(&f, font_of(size), atoi(x), atoi(y), text, 0xFFFF, 0);
  const uint16_t *u = (const uint16_t *)upright, *t = (const uint16_t *)frame;
  for (int i = 0; i < WIDE * HIGH; i++)
    if (u[i] != t[WIDE * HIGH - 1 - i])
      differs = "turned";
  f = a_frame();
  mdj_fb_tint_on(&f, 0, 0, WIDE, HIGH, 255, 255, 255, 256);
  mdj_fb_print(&f, font_of(size), atoi(x), atoi(y), text, 0xFFFF, 0);
  for (int i = 0; i < WIDE * HIGH; i++)
    if (!u[i] != !t[i])
      differs = "through the tint window";
  printf("%s\n", differs);
  free(text);
}

static void title(const char *ms, const char *hex) {
  char *text = text_of(hex, 0);
  mdj_fb_t f = a_frame();
  mdj_ui_marquee(&f, &MDJ_F_MED, 48, 0, text, 0xFFFF, 288, (uint32_t)strtoul(ms, 0, 10));
  say_rows(48, 0, 288, 16, 0);
  free(text);
}

static int reddish(uint16_t c) {
  return (c >> 11) >= 25 && (c >> 5 & 63) <= 32 && (c & 31) <= 12;
}

/* The two strips of the deck screen: the playhead's columns in the big one (red from top to bottom) and in the small
 * one (white), the first and last column of the small one's bar that is dark (played) and that is bright (still to
 * come), the minutes marked between the strips, the loop's two lines in the small strip, and the place where the big
 * one says why it is empty, its rows of pixels. A track of one rate, 44,100 */
static void deck(char *const *w) {
  const uint32_t pos = (uint32_t)strtoul(w[0], 0, 10), total = (uint32_t)strtoul(w[1], 0, 10);
  const uint32_t in = (uint32_t)strtoul(w[2], 0, 10), out = (uint32_t)strtoul(w[3], 0, 10);
  static mdj_ui_meta_t meta;
  mdj_wave_t wave;
  mdj_grid_t none;
  mdj_deck_t *d = calloc(1, sizeof *d);
  memset(&none, 0, sizeof none);
  memset(&wave, 0, sizeof wave);
  wave.pos_left = atoi(w[4]) == 2;
  meta.bpm100 = atoi(w[4]) == 3 ? 12800 : 0;
  static mdj_beat_t beats[2];
  if (atoi(w[4]) == 4) {
    beats[0].bpm100 = beats[1].bpm100 = 12800;
    beats[1].frame = 20672;
    none.b = beats;
    none.n = 2;
  }
  if (atoi(w[4]) == 1) { /* (its columns are one pixel high, so the bar cannot be taken for them) */
    wave.det_n = 1000;
    wave.det = calloc(wave.det_n, sizeof *wave.det);
    wave.det_is_colour = 1;
    wave.have_ov = 1;
  }
  mdj_deck_init(d, NULL, total, 44100, none);
  d->cue = 0; /* (its line would stand over the bar's first column) */
  mdj_clock_seek(&d->clk, pos);
  if (out) {
    d->loop_in = in;
    d->loop_out = out;
    d->loop_active = 1;
  }
  mdj_fb_t f = a_frame();
  mdj_ui_deck(&f, d, &wave, &meta, 6000, 1, total, 0);
  printf("big");
  for (int x = 0; x < WIDE; x++) {
    int whole = 1;
    for (int y = 46; y < 146 && whole; y++)
      whole = reddish(at(x, y));
    if (whole)
      printf(" %d", x);
  }
  printf(" small");
  for (int x = 0; x < WIDE; x++)
    if (at(x, 161) == 0xFFFF && at(x, 180) == 0xFFFF && at(x, 198) == 0xFFFF)
      printf(" %d", x);
  int dark[2] = {-1, -1}, bright[2] = {-1, -1};
  for (int x = 0; x < WIDE; x++) {
    int *side = at(x, 177) == mdj_rgb565(40, 40, 54) ? dark : at(x, 177) == mdj_rgb565(110, 110, 135) ? bright : 0;
    if (!side)
      continue;
    if (side[0] < 0)
      side[0] = x;
    side[1] = x;
  }
  printf(" dark %d %d bright %d %d minutes", dark[0], dark[1], bright[0], bright[1]);
  for (int x = 0; x < WIDE; x++)
    if (at(x, 153) == mdj_rgb565(90, 90, 110) || at(x, 153) == mdj_rgb565(200, 200, 220))
      printf(" %d", x);
  printf(" loop");
  for (int x = 0; x < WIDE; x++)
    if (at(x, 161) == mdj_rgb565(255, 140, 0) && at(x, 198) == mdj_rgb565(255, 140, 0))
      printf(" %d", x);
  printf(" says ");
  say_rows(474 - 25 * 6, 134, 25 * 6, 12, mdj_rgb565(8, 8, 12));
  free(wave.det);
  mdj_deck_free(d);
  free(d);
}

static void header(char *const *w) {
  static mdj_ui_meta_t meta;
  mdj_wave_t wave;
  mdj_grid_t none;
  mdj_deck_t *d = calloc(1, sizeof *d);
  memset(&none, 0, sizeof none);
  memset(&wave, 0, sizeof wave);
  mdj_deck_init(d, NULL, 44100 * 60, 44100, none);
  meta.bpm100 = (uint32_t)atoi(w[0]);
  d->clk.pitch_q16 = atoi(w[1]);
  meta.tempo_bpm100 = (uint32_t)atoi(w[2]);
  mdj_fb_t f = a_frame();
  mdj_ui_deck(&f, d, &wave, &meta, 6000, 1, 44100 * 60, 0);
  say_rows(474 - 7 * 16, 0, 7 * 16, 32, mdj_rgb565(6, 6, 10));
  mdj_deck_free(d);
  free(d);
}

int main(void) {
  static char line[1 << 16];
  while (fgets(line, sizeof line, stdin)) {
    char *w[8] = {0};
    int n = 0;
    for (char *word = strtok(line, " \n"); word && n < 8; word = strtok(0, " \n"))
      w[n++] = word;
    if (!n)
      continue;
    const char *q = w[0];
    if (!strcmp(q, "letters") && n == 2)
      letters(w[1]);
    else if (!strcmp(q, "string") && n == 4)
      string(w[1], w[2], w[3]);
    else if (!strcmp(q, "library") && n == 2)
      library(w[1]);
    else if (!strcmp(q, "paths") && n == 3)
      paths(w[1], w[2]);
    else if (!strcmp(q, "copy") && n == 3)
      copy(w[1], w[2]);
    else if (!strcmp(q, "join") && n == 2)
      join(w[1]);
    else if (!strcmp(q, "order") && n == 3)
      order(w[1], w[2]);
    else if (!strcmp(q, "bpm") && n == 3) {
      char s[24];
      mdj_text_bpm(s, sizeof s, (uint32_t)atoi(w[1]), (uint32_t)atoi(w[2]));
      printf("%s\n", s);
    } else if (!strcmp(q, "track") && n == 6)
      track(w + 1);
    else if (!strcmp(q, "sort") && n == 2)
      sort(w[1]);
    else if (!strcmp(q, "jump") && n == 4)
      jump(w[1], w[2], w[3]);
    else if (!strcmp(q, "cue") && n == 2)
      cue(w[1]);
    else if (!strcmp(q, "draw") && n == 3)
      draw(w[1], w[2]);
    else if (!strcmp(q, "ways") && n == 5)
      ways(w[1], w[2], w[3], w[4]);
    else if (!strcmp(q, "title") && n == 3)
      title(w[1], w[2]);
    else if (!strcmp(q, "deck") && n == 6)
      deck(w + 1);
    else if (!strcmp(q, "header") && n == 4)
      header(w + 1);
    else {
      fprintf(stderr, "text_test: no such question: %s\n", q);
      return 2;
    }
  }
  free(list.t);
  return 0;
}
