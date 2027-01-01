/* tsan_test.c — the window of decoded sound (mdj_pcm.h) under ThreadSanitizer, handed from the decoder to the audio
 * thread as in the player: without a lock.
 *
 * The audio thread sets want, pin and seek_req. The decoder reads them, decodes, and publishes base and len behind a
 * compiler barrier, which is enough on the unit's one core and is a race to TSan. tsan.supp names that race, and says
 * why it is none on the unit. So a run with it finds every other one, and a run without it has to find this one, else
 * it finds nothing at all. The real audio thread holds the deck lock while it renders, which is not modelled here.
 *
 * tsan_test FILE     FILE: what is decoded. FINDINGS Addendum 41 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dj/mdj_pcm.h"
static mdj_src_t g_src;
static mdj_pcm_t g_win;
static volatile int g_win_stop;
static volatile uint32_t g_win_play;

static void *win_decoder(void *a) { /* the player's dec_thread: fill_step in a loop, no lock */
  (void)a;
  while (!g_win_stop) {
    if (!mdj_pcm_fill_step(&g_win))
      usleep(200);
  }
  return 0;
}

static void *win_audio(void *a) { /* the player's audio thread: move the playhead, hint the window, read taps */
  (void)a;
  uint32_t x = 0x2468;
  uint32_t pos = 1;
  for (int i = 0; i < 4000000 && !g_win_stop; i++) {
    x = x * 1103515245u + 12345u;
    /* ~1/16 steps: a far jump (SEEK) */
    if ((x >> 28) == 0) {
      pos = 1 + (x % (g_src.total > 8 ? (uint32_t)g_src.total - 8 : 1));
    } else
      /* normal play: forward one frame */
      pos += 1;
    if (pos + 4 >= g_src.total)
      pos = 1;
    mdj_pcm_hint(&g_win, pos, MDJ_PCM_NOPIN);
    const int16_t *s;
    int got = mdj_pcm_taps(&g_win, pos, &s);
    /* a real read of the shared ring frames */
    if (got) {
      volatile int16_t sink = s[0];
      (void)sink;
    }
    g_win_play = pos;
  }
  g_win_stop = 1;
  return 0;
}

int main(int argc, char **argv) {
  if (argc != 2 || mdj_src_open(&g_src, argv[1], 0)) {
    printf("usage: tsan_test FILE, one that the player can decode\n");
    return 2;
  }
  mdj_pcm_init(&g_win, &g_src, 60, 20);
  pthread_t d, au;
  pthread_create(&d, 0, win_decoder, 0);
  pthread_create(&au, 0, win_audio, 0);
  pthread_join(au, 0);
  g_win_stop = 1;
  pthread_join(d, 0);
  printf("the playhead went to frame %u, and no lock was taken\n", g_win_play);
  return 0;
}
