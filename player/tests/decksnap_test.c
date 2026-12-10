/* decksnap_test — the UI's copy of the deck (release A59's second step, FINDINGS Addendum 82 §9; DECISIONS Q195: the efficiency review's
 * eff-07). app_draw copies the deck under the deck lock and draws from the copy (Addendum 51), and 32 KB of the deck's 38 KB is kl_src,
 * the keylock's staging block, which the render fills and empties within its period and nothing drawn reads. Since eff-07 the copy
 * leaves it out: 5.6 KB copied under the lock a frame, not 38 KB (the lock the audio thread and the 1 ms reader take). The player
 * (src/mdj_player.c included whole, its main renamed), the synthetic track loaded, a frame drawn into memory as the sim draws one:
 *   [1] the deck's kl_src filled with a pattern: after a frame the copy's kl_src is still the zeros it was allocated with, and every
 *       other byte of the copy is the deck's (before eff-07 the copy held the pattern). That nothing drawn reads kl_src the efficiency
 *       review showed with 29 simulations, the screens the same (`work/rel59/patches/EFFICIENCY_REPORT.md`, F3); a frame against a frame
 *       is not compared here, as the screen's wall-clock blink differs between two draws
 * usage: decksnap_test TESTDATA_DIR. Prints "PASSED: 0 failure(s)" and exits 0, or a FAIL line per check and exits 1. */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#define main mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#undef main

static int fails;
#define CHECK(c, ...) do { if (c) { printf("  ok   "); printf(__VA_ARGS__); printf("\n"); } else { printf("  FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(int argc, char **argv) {
  if (argc != 2) { fprintf(stderr, "usage: decksnap_test TESTDATA_DIR\n"); return 2; }
  setvbuf(stdout, 0, _IONBF, 0);
  app_t *a = calloc(1, sizeof *a); a->run = 1; pthread_mutex_init(&a->mx, 0); a->pitch_q16 = 65536; a->t0_us = now_us(); a->ev_key = -1; mdj_rd_init(&a->rd);
  a->deck_snap = calloc(1, sizeof(mdj_deck_t)); mdj_settings_defaults(&a->set); mdj_keymap_default(&a->km); mdj_input_idle(&a->in); a->prev = a->in;
  a->sim = 1; a->bt.idx = INT64_MIN; a->fader_q16 = 65536; app_apply_settings(a); mdj_sync_init(&a->sync, 0); a->screen = SCREEN_DECK;
  char m[700], d[700], e[700]; snprintf(m, sizeof m, "%s/synth_caseD_lame.mp3", argv[1]); snprintf(d, sizeof d, "%s/synth_caseD.DAT", argv[1]); snprintf(e, sizeof e, "%s/synth_caseD.EXT", argv[1]);
  if (app_load_files(a, m, d, e, 0) || !a->deck) { printf("  FAIL the synthetic track did not load\nFAILED: 1 failure(s)\n"); return 1; }
  mdj_fb_t fb; memset(&fb, 0, sizeof fb); fb.w = 480; fb.h = 272; fb.bpp = 16; fb.stride = 960; fb.pages = 1; fb.len = 480 * 272 * 2; fb.mem = calloc(fb.len, 1); fb.fd = -1;
  size_t o = offsetof(mdj_deck_t, kl_src), n = sizeof a->deck->kl_src, end = o + n; unsigned char *dk = (unsigned char *)a->deck, *sn = (unsigned char *)a->deck_snap;

  printf("[1] the copy of the deck taken for a frame\n");
  pthread_mutex_lock(&a->mx); for (size_t i = 0; i < n; i++) dk[o + i] = (unsigned char)(0x5a ^ i); pthread_mutex_unlock(&a->mx);
  app_draw(a, &fb);
  size_t nz = 0; for (size_t i = 0; i < n; i++) nz += sn[o + i] != 0;
  CHECK(nz == 0, "the copy's kl_src (%zu B of the deck's %zu B) is left as allocated: %zu byte(s) copied into it", n, sizeof(mdj_deck_t), nz);
  CHECK(!memcmp(sn, dk, o) && !memcmp(sn + end, dk + end, sizeof(mdj_deck_t) - end), "every other byte of the copy is the deck's (%zu B)", sizeof(mdj_deck_t) - n);

  free(fb.mem); a->cue_write = 0; app_unload(a); free(a->deck_snap); free(a);
  if (fails) { printf("FAILED: %d failure(s)\n", fails); return 1; }
  printf("PASSED: 0 failure(s)\n"); return 0; }
