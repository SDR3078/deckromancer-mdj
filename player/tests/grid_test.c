/* grid_test — the beat grid around a track's first beat (src/dj/mdj_engine.h; FINDINGS Addendum 100 §10), and who goes
 * by it on a deck: QUANTIZE, BEAT JUMP.
 *
 * rekordbox's grid begins at the first beat it found, often some hundred milliseconds into the file. Before it the grid
 * goes on backwards at the same tempo, past the start of the file too. Every answer is compared here with the plain
 * definition: the beats lie at first + k x length, k any whole number, below 0 too.
 *   beats     the beat before a frame, the one after it, the phase between them, the beat's number: 1,200 grids, every
 *             kind of first beat
 *   quantize  cues and loops near the start of a file land on beats that are in the file: whole ones, halves, quarters,
 *             eighths
 *   jump      BEAT JUMP from before the first beat lands on a beat
 *   later     inside a grid and after its end nothing has changed
 *
 *   grid_test [PART]     It prints a line a check; the exit code is 1 when one fails. */
#include "dj/mdj_deck.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "check.h"
#define FRAMES (44100 * 60)
static int16_t *sound;
static mdj_beat_t beat[400];
static mdj_deck_t deck;

/* a grid of n beats from frame `first` on, at bpm100 */
static mdj_grid_t grid(uint32_t first, uint16_t bpm100, uint32_t rate, uint32_t n, uint8_t number) {
  mdj_grid_t g = {beat, n};
  uint32_t len = (uint32_t)(((uint64_t)rate * 6000) / bpm100);
  for (uint32_t k = 0; k < n; k++) {
    beat[k].frame = first + k * len;
    beat[k].bpm100 = bpm100;
    beat[k].beat = (uint8_t)((number - 1 + k) % 4 + 1);
  }
  return g;
}

/* the plain definition: the beat at or before a frame, counted from the first */
static int64_t before(uint32_t frame, uint32_t first, uint32_t len) {
  int64_t k = (int64_t)floor(((double)frame - first) / len);
  return (int64_t)first + k * len;
}

static void part_beats(void) {
  long asked = 0, wrong_prev = 0, wrong_next = 0, wrong_phase = 0, wrong_number = 0, below = 0;
  static const uint16_t BPM[] = {9000, 12400, 12800, 14493, 17400};
  static const uint32_t RATE[] = {44100, 48000};
  for (int r = 0; r < 2; r++)
    for (int b = 0; b < 5; b++)
      for (int f = 0; f < 120; f++) {
        uint32_t len = (uint32_t)(((uint64_t)RATE[r] * 6000) / BPM[b]);
        /* (from the file's first frame to nine beats in) */
        uint32_t first = (uint32_t)((uint64_t)f * f * 13 + f * len / 40);
        uint8_t number = (uint8_t)(f % 4 + 1);
        mdj_grid_t g = grid(first, BPM[b], RATE[r], 40, number);
        for (uint32_t frame = 0; frame < first + 3 * len; frame += 1 + frame % 997) {
          int64_t want = before(frame, first, len);
          uint16_t bpm = 0;
          uint8_t beat_ = 0;
          uint32_t phase = mdj_grid_phase_q16(&g, frame, &bpm, &beat_, RATE[r]);
          int64_t k = (want - (int64_t)first) / (int64_t)len;
          int number_want = (int)(((number - 1 + k) % 4 + 4) % 4 + 1);
          asked++;
          below += want < 0;
          wrong_prev += mdj_grid_prev_beat(&g, frame, RATE[r]) != want;
          wrong_next += mdj_grid_next_beat(&g, frame, RATE[r]) != want + len;
          wrong_phase += phase != (uint32_t)(((uint64_t)(frame - want) << 16) / len) || bpm != BPM[b];
          wrong_number += mdj_grid_beat_number(&g, frame, RATE[r]) != number_want;
        }
      }
  CHECK(
      asked > 100000 && below > 5000 && !wrong_prev && !wrong_next,
      "the beat before a frame and the one after it: %ld frames of 1,200 grids, %ld of them with the beat before the start of the file (%ld and %ld wrong)",
      asked, below, wrong_prev, wrong_next);
  CHECK(!wrong_phase, "the phase between them (%ld wrong)", wrong_phase);
  CHECK(!wrong_number, "the beat's number in the bar (%ld wrong)", wrong_number);
}

static void new_deck(mdj_grid_t g, int quantize_beat) {
  mdj_deck_free(&deck);
  mdj_deck_init(&deck, sound, FRAMES, 44100, g);
  deck.quantize = 1;
  deck.quantize_beat = quantize_beat;
}

static void part_quantize(void) {
  long asked = 0, off = 0, far = 0, outside = 0;
  const uint32_t len = 20671; /* 128 BPM */
  static const uint32_t FIRST[] = {0, 1, 500, 2205, 8820, 10335, 10584, 15000, 20670, 31006};
  for (int q = 0; q < 4; q++)
    for (int f = 0; f < 10; f++) {
      new_deck(grid(FIRST[f], 12800, 44100, 40, 1), q);
      double step = (double)len / (1 << q);
      for (uint32_t frame = 1; frame < 2 * len; frame += 173) {
        uint32_t to = mdj_snap(&deck, frame);
        /* the nearest place of the raster that lies in the file */
        double k = floor(((double)frame - FIRST[f]) / step + 0.5);
        if (FIRST[f] + k * step < 0)
          k++;
        double want = FIRST[f] + k * step;
        asked++;
        outside += to < 1;
        /* (its parts are whole frames: up to 7 off over a beat; just between two: either) */
        off += fabs((double)to - want) > 8 && fabs(fabs((double)to - want) - step) > 8;
        far += fabs((double)to - frame) > step / 2 + 8 && FIRST[f] + (k - 1) * step >= 0;
      }
    }
  CHECK(
      !off && !far && !outside,
      "QUANTIZE at a beat, a half, a quarter, an eighth: %ld places near the start of a file, each on the raster and in the file (%ld off it, %ld not the nearest)",
      asked, off, far);
  new_deck(grid(2205, 12800, 44100, 40, 1), 0);
  mdj_clock_seek(&deck.clk, 500);
  mdj_cue_press(&deck);
  mdj_cue_release(&deck);
  CHECK(
      deck.cue == 2205,
      "CUE pressed 11 ms into a track whose first beat lies at 50: on that beat (frame %u; A63: on the file's first frame)",
      deck.cue);
  new_deck(grid(2205, 12800, 44100, 40, 1), 0);
  mdj_clock_seek(&deck.clk, 700);
  deck.clk.playing = 1;
  mdj_loop_in(&deck);
  CHECK(deck.loop_in == 2205, "LOOP IN there: the same (frame %u)", deck.loop_in);
}

static void part_jump(void) {
  static const int BY[] = {1, 2, 4, 8, 16, 32};
  long wrong = 0, asked = 0;
  static const uint32_t FIRST[] = {2205, 8820, 15000, 31006};
  const uint32_t len = 20671;
  for (int f = 0; f < 4; f++)
    for (int b = 0; b < 6; b++)
      for (uint32_t frame = 1; frame < FIRST[f]; frame += 211) {
        new_deck(grid(FIRST[f], 12800, 44100, 100, 1), 0);
        mdj_clock_seek(&deck.clk, frame);
        mdj_beat_jump(&deck, BY[b]);
        int64_t want = before(frame, FIRST[f], len) + BY[b] * (int64_t)len;
        asked++;
        wrong += mdj_pos(&deck) != (uint32_t)(want < 1 ? 1 : want);
      }
  CHECK(
      asked > 1000 && !wrong,
      "BEAT JUMP of 1 to 32 beats from before the first beat, %ld times: on a beat, as many further on as it says (%ld wrong)",
      asked, wrong);
  new_deck(grid(2205, 12800, 44100, 100, 1), 0);
  mdj_clock_seek(&deck.clk, 2205 + 3 * len + 100);
  mdj_beat_jump(&deck, -4);
  CHECK(mdj_pos(&deck) == 1, "back past the start of the file: its first frame");
}

static void part_later(void) {
  /* a grid as rekordbox writes it: every beat on a whole millisecond, so a little longer or shorter than its tempo
   * says */
  mdj_grid_t g = {beat, 300};
  for (uint32_t k = 0; k < 300; k++) {
    double ms = floor(50 + k * 60000.0 / 128 + 0.5);
    beat[k].frame = (uint32_t)(ms * 44.1 + 0.5);
    beat[k].bpm100 = 12800;
    beat[k].beat = (uint8_t)(k % 4 + 1);
  }
  long wrong = 0;
  for (uint32_t frame = beat[0].frame; frame < beat[299].frame + 100000; frame += 101) {
    int i = mdj_grid_find(&g, frame);
    int64_t want = (int64_t)beat[i].frame + (frame - beat[i].frame) / 20671 * 20671;
    wrong += mdj_grid_prev_beat(&g, frame, 44100) != want;
    wrong += i < 299 ? mdj_grid_next_beat(&g, frame, 44100) != beat[i + 1].frame
                     : mdj_grid_next_beat(&g, frame, 44100) != want + 20671;
  }
  mdj_grid_t none = {0, 0};
  uint16_t bpm = 1;
  uint8_t b = 1;
  int empty = mdj_grid_prev_beat(&none, 777, 44100) == 777 && mdj_grid_next_beat(&none, 777, 44100) == 777 &&
              mdj_grid_phase_q16(&none, 777, &bpm, &b, 44100) == 0 && !bpm && !b;
  CHECK(!wrong && empty,
        "inside a rekordbox grid and after its end each beat is where it was (%ld wrong); without a grid nothing",
        wrong);
}

static const struct {
  const char *name;
  void (*run)(void);
} PART[] = {
    {"beats", part_beats},
    {"quantize", part_quantize},
    {"jump", part_jump},
    {"later", part_later},
};

int main(int argc, char **argv) {
  int ran = 0;
  sound = calloc(FRAMES, 4);
  if (!sound)
    return 99;
  for (size_t i = 0; i < sizeof PART / sizeof PART[0]; i++) {
    if (argc > 1 && strcmp(argv[1], PART[i].name))
      continue;
    printf("[%s]\n", PART[i].name);
    PART[i].run();
    ran++;
  }
  mdj_deck_free(&deck);
  free(sound);
  if (!ran) {
    printf("usage: grid_test [beats|quantize|jump|later]\n");
    return 2;
  }
  return verdict();
}
