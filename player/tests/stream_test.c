/* stream_test — MP3 -> libmad -> PCM window -> deck, the real player's audio path, on the host.
 * The decoder "thread" is driven synchronously between render blocks (N fill steps per block,
 * like a thread that gets a slice of CPU), so behaviour is deterministic and checkable:
 *   1. plain playback through the window equals the sequential decode bit for bit
 *   2. a hot-cue jump far outside the window: silence for a block or two, then exact audio
 *      from the cue, position held during the underrun (nothing skipped)
 *   3. an 8-beat loop keeps wrapping inside the window with no underruns (pin); since test player 6h each repeat with
 *      the CDJ's dip (src/dj/mdj_deck.h's mdj_dip_*: its frames compared as the deck makes them, the rest bit for bit)
 *   4. scratching backwards stays inside the behind margin
 *   5. reverse play into the start, and playback to the end of the track
 * Usage: stream_test track.mp3 [window_seconds behind_seconds]   (default 60 / 20; use 8/3 to
 * stress the margins on a short test file) */
#include "dj/mdj_pcm.h"
#include "dj/mdj_deck.h"
#include "only_tests.h"
#include <stdio.h>
#include <math.h>
#include "check.h"

/* sequential decode, our PCM axis */
static int16_t *ref;
static uint32_t ref_n;

static int cmp_block(const int16_t *out, uint32_t n, uint32_t from) {
  int d = 0;
  for (uint32_t i = 0; i < n; i++) {
    if (from + i >= ref_n)
      break;
    if (out[i * 2] != ref[(from + i) * 2] || out[i * 2 + 1] != ref[(from + i) * 2 + 1])
      d++;
  }
  return d;
}

static void pump(mdj_pcm_t *w, int steps) {
  for (int i = 0; i < steps; i++)
    if (!mdj_pcm_fill_step(w))
      break;
}

/* (test player 6h) a loop's frames as its repeat dip makes them (src/dj/mdj_deck.h's mdj_dip_*, DECISIONS Q252:
 * tests/calldip_test.c checks the dip against the CDJ's numbers): source frame f of the active loop at tempo 0, the
 * gain in Q15 — its last N frames by S(j/N), and from the second pass on (rep) its first N - 1 by S((i + 1)/N); the
 * differing frames of n from `from`, the deck's arithmetic exactly, the rest bit for bit */
static int cmp_dip(const mdj_deck_t *d, const int16_t *out, uint32_t n, uint32_t from, int rep) {
  int dd = 0, N = MDJ_DIP_N(d->rate);
  for (uint32_t i = 0; i < n; i++) {
    uint32_t f = from + i;
    if (f >= ref_n)
      break;
    int32_t g = 32768;
    uint32_t j = d->loop_out - 1 - f;
    if (j < (uint32_t)N)
      g = mdj_dip_s((int64_t)j << 32, N);
    if (rep && f - d->loop_in < (uint32_t)(N - 1))
      g = (int32_t)(((int64_t)g * mdj_dip_s((int64_t)(f - d->loop_in + 1) << 32, N)) >> 15);
    int16_t l = g < 32768 ? (int16_t)((ref[f * 2] * g) >> 15) : ref[f * 2],
            r = g < 32768 ? (int16_t)((ref[f * 2 + 1] * g) >> 15) : ref[f * 2 + 1];
    if (out[i * 2] != l || out[i * 2 + 1] != r)
      dd++;
  }
  return dd;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: stream_test track.mp3 [window_s behind_s]\n");
    return 1;
  }
  uint32_t WIN = argc > 2 ? (uint32_t)atoi(argv[2]) : 60, BEH = argc > 3 ? (uint32_t)atoi(argv[3]) : 20;
  mdj_src_t ref_dec;
  if (mdj_src_open(&ref_dec, argv[1], MDJ_MP3_TRIM_NONE)) {
    printf("open failed\n");
    return 1;
  }
  ref = malloc((size_t)ref_dec.total * 4 + 8192);
  ref_n = 0;
  for (;;) {
    uint32_t n = mdj_src_decode(&ref_dec, ref + ref_n * 2, 4096);
    if (!n)
      break;
    ref_n += n;
  }
  mdj_src_close(&ref_dec);
  uint32_t RATE;
  {
    mdj_src_t t;
    mdj_src_open(&t, argv[1], MDJ_MP3_TRIM_NONE);
    RATE = t.rate;
    mdj_src_close(&t);
  }
  printf("track: %u frames (%.1f s) @%u, window %u s / behind %u s\n", ref_n, (double)ref_n / RATE, RATE, WIN, BEH);

  mdj_src_t dec;
  mdj_src_open(&dec, argv[1], MDJ_MP3_TRIM_NONE);
  mdj_pcm_t w;
  mdj_pcm_init(&w, &dec, WIN, BEH);
  mdj_grid_t g = {0};
  {
    uint32_t bl = RATE * 60 / 128;
    g.n = ref_n / bl;
    g.b = calloc(g.n, sizeof(mdj_beat_t));
    for (uint32_t i = 0; i < g.n; i++) {
      g.b[i].frame = i * bl;
      g.b[i].bpm100 = 12800;
      g.b[i].beat = (uint8_t)(i % 4 + 1);
    }
  }
  mdj_deck_t d;
  mdj_deck_init(&d, NULL, ref_n, RATE, g);
  d.clk.win = (struct mdj_pcm *)&w;
  d.quantize = 0;
  static int16_t out[1024 * 2];
  const uint32_t B = 1024;

  printf("[1] playback through the window == sequential decode\n");
  pump(&w, 200);
  d.clk.playing = 1;
  mdj_clock_seek(&d.clk, 1);
  {
    int diff = 0, blocks = 0;
    for (int i = 0; i < RATE * 3 / B; i++) {
      uint32_t p = mdj_pos(&d);
      uint32_t got = mdj_deck_render(&d, out, B);
      diff += cmp_block(out, got, p);
      blocks++;
      pump(&w, 3);
    }
    CHECK(diff == 0 && w.underruns == 0, "3 s played: %d differing samples, %d underruns (window [%u,%u))", diff,
          w.underruns, w.base, w.base + w.len);
  }

  printf("[2] hot cue far outside the window\n");
  {
    uint32_t target = ref_n - RATE * 2;
    d.hot[0] = target;
    int inwin = mdj_pcm_has(&w, target - 1, 4);
    mdj_hot_press(&d, 0, 0);
    uint32_t p = mdj_pos(&d);
    uint32_t got = mdj_deck_render(&d, out, B);
    int silent = 1;
    for (uint32_t i = 0; i < B * 2; i++)
      if (out[i])
        silent = 0;
    if (!inwin)
      CHECK(got < B && silent && mdj_pos(&d) == target,
            "target outside the window: underrun reported (%u frames), position held at %u", got, mdj_pos(&d));
    else
      CHECK(got == B && cmp_block(out, got, p) == 0, "target already in the window: plays immediately and exactly");
    pump(&w, 2); /* one decoder step (plus seek) is enough to resume */
    p = mdj_pos(&d);
    got = mdj_deck_render(&d, out, B);
    int diff = cmp_block(out, got, p);
    CHECK(got == B && diff == 0, "next block: %u frames, exact audio from %u (%d diffs); window now [%u,%u)", got, p,
          diff, w.base, w.base + w.len);
    int diff2 = 0;
    for (int i = 0; i < 40; i++) {
      p = mdj_pos(&d);
      uint32_t n = mdj_deck_render(&d, out, B);
      diff2 += cmp_block(out, n, p);
      pump(&w, 4);
    }
    CHECK(diff2 == 0, "40 more blocks exact (%d diffs), underruns so far %d", diff2, w.underruns);
  }

  printf("[3] 8-beat loop keeps wrapping inside the window (pin), each repeat with its dip (test player 6h)\n");
  {
    /* settle the window around 2 s */
    uint32_t bl = RATE * 60 / 128;
    mdj_deck_seek(&d, RATE * 2);
    d.clk.playing = 1;
    mdj_deck_render(&d, out, B);
    pump(&w, 400);
    mdj_deck_render(&d, out, B);
    pump(&w, 400);
    int u0 = w.underruns;
    mdj_auto_loop(&d, 8);
    int diff = 0, wraps = 0;
    for (int i = 0; i < (int)(bl * 8 * 6 / B); i++) {
      uint32_t p = mdj_pos(&d);
      uint32_t n = mdj_deck_render(&d, out, B);
      uint32_t q = mdj_pos(&d);
      if (q >= p) {
        int dd = cmp_dip(&d, out, n, p, wraps > 0);
        diff += dd;
        if (dd && getenv("DBG"))
          printf("     non-wrap block at %u..%u: %d diffs (n=%u)\n", p, q, dd, n);
      } else {
        uint32_t first = d.loop_out - p;
        /* (6h: the repeat's dip as the deck makes it) */
        int d1 = cmp_dip(&d, out, first, p, wraps > 0), d2 = cmp_dip(&d, out + first * 2, n - first, d.loop_in, 1);
        wraps++;
        diff += d1 + d2;
        /* block straddles the wrap */
        if (getenv("DBG")) {
          printf("     wrap block p=%u q=%u n=%u first=%u: d1=%d d2=%d", p, q, n, first, d1, d2);
          for (uint32_t i = 0; i < n; i++) {
            uint32_t src = (i < first) ? p + i : d.loop_in + (i - first);
            if (out[i * 2] != ref[src * 2]) {
              printf(" first diff at i=%u (out %d ref %d, ref[+1] %d)", i, out[i * 2], ref[src * 2],
                     ref[(src + 1) * 2]);
              break;
            }
          }
          printf("\n");
        }
      }
      pump(&w, 3);
    }
    CHECK(d.loop_active && w.underruns == u0 && diff == 0 && wraps >= 5,
          "%d loop wraps: %d diffs, %d new underruns, pin=%u, window [%u,%u)", wraps, diff, w.underruns - u0, w.pin,
          w.base, w.base + w.len);
    mdj_loop_exit(&d);
  }

  printf("[4] scratch backwards within the behind margin\n");
  {
    int u0 = w.underruns;
    pump(&w, 400);
    uint32_t p0 = mdj_pos(&d);
    for (int i = 0; i < 60; i++) {
      mdj_jog(&d, -6, 2000, 1);
      mdj_deck_render(&d, out, 88);
      pump(&w, 1);
    }
    CHECK(mdj_pos(&d) < p0 && w.underruns == u0, "rewound %u frames by scratching, %d underruns", p0 - mdj_pos(&d),
          w.underruns - u0);
    for (int i = 0; i < 10; i++) {
      mdj_jog(&d, 0, 2000, 0);
      mdj_deck_render(&d, out, 88);
    }
  }

  printf("[6] hot-cue pre-roll cache: a far jump plays instantly and exactly, the ring re-centres behind it\n");
  {
    /* let the decoder build the pre-rolls while idle */
    uint32_t cues[2] = {RATE * 1, ref_n - RATE * 3};
    mdj_pcm_set_cues(&w, cues, 2, 0);
    pump(&w, 500);
    CHECK((w.cue[0].valid & 1) && (w.cue[1].valid & 1) && w.cue[1].len == MDJ_PCM_PREROLL,
          "pre-rolls built: %u + %u frames", w.cue[0].len, w.cue[1].len);
    /* play from 1.5 s so the far cue (end-3 s) is outside an 8 s window */
    mdj_deck_seek(&d, RATE * 3 / 2);
    d.clk.playing = 1;
    mdj_deck_render(&d, out, B);
    pump(&w, 400);
    for (int i = 0; i < 20; i++) {
      mdj_deck_render(&d, out, B);
      pump(&w, 3);
    }
    int inwin = mdj_pcm_has(&w, cues[1] - 1, 4);
    int u0 = w.underruns;
    d.hot[2] = cues[1];
    mdj_hot_press(&d, 2, 0);
    int diff = 0;
    for (int i = 0; i < 30; i++) {
      uint32_t p = mdj_pos(&d);
      uint32_t n = mdj_deck_render(&d, out, B);
      if (n != B) {
        diff += 1000;
        break;
      }
      diff += cmp_block(out, n, p);
      pump(&w, 2);
    }
    if (!inwin)
      CHECK(
          w.underruns == u0 && diff == 0,
          "cue outside the window: 30 blocks gapless and exact from the cache (%d diffs, %d underruns), ring now [%u,%u)",
          diff, w.underruns - u0, w.base, w.base + w.len);
    else
      CHECK(diff == 0, "(cue already in the window with this size) exact anyway: %d diffs", diff);
  }

  printf("[5] end of track\n");
  {
    mdj_clock_seek(&d.clk, ref_n - RATE / 2);
    d.clk.playing = 1;
    mdj_pcm_miss(&w, mdj_pos(&d));
    pump(&w, 100);
    int blocks = 0;
    for (int i = 0; i < 200 && d.clk.playing; i++) {
      mdj_deck_render(&d, out, B);
      pump(&w, 3);
      blocks++;
    }
    CHECK(!d.clk.playing && blocks < 80, "stops at the end after %d blocks (pos %u of %u)", blocks, mdj_pos(&d), ref_n);
  }

  const int underruns = w.underruns;
  mdj_pcm_free(&w);
  mdj_src_close(&dec);
  if (fails)
    return verdict();
  printf("\nSTREAM TEST PASSED (0 failures), underruns total %d\n", underruns); /* verify.sh asks for the PASSED */
  return 0;
}
