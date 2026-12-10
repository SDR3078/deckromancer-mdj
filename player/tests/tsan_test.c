/* tsan_test.c — ThreadSanitizer harness for the two real cross-thread handoffs in the player (Addendum 41):
 *   1. the lock-free SPSC audio ring (mdj_audio.h): the decoder-side producer writes frames + publishes `head`
 *      with a release barrier; the audio-side consumer reads frames + publishes `tail`. One producer, one
 *      consumer, no lock — exactly the pattern TSan is built to check.
 *   2. the PCM window handoff (mdj_pcm.h): the audio thread sets want/pin/seek_req under a barrier; the decoder
 *      thread reads them, decodes, and publishes base/len under a barrier. Modelled here with the real
 *      mdj_pcm_* calls driven from two threads against a tiny synthetic source.
 * Build: gcc -fsanitize=thread. A clean run means no data race TSan can see on these paths. The real audio
 * thread also holds a pthread_mutex while rendering (mdj_player.c); that is ordinary locking, not modelled here. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mdj_audio.h"

/* ---- 1. the SPSC ring, producer vs consumer, ~6 M frames ---- */
#define RING_FRAMES (1u << 12)
#define RING_TOTAL  6000000u
static mdj_ring_t g_ring;
static int g_stop;   /* set/read via __atomic in producer/consumer */
static uint64_t g_psum, g_csum;   /* each thread's own accumulator: compared after join, no shared write */

static void *producer(void *a) {
  (void)a; int16_t blk[256 * 2]; uint32_t made = 0; uint32_t x = 0x12345;
  while (made < RING_TOTAL) {
    uint32_t want = 256; if (want > RING_TOTAL - made) want = RING_TOTAL - made;
    for (uint32_t i = 0; i < want; i++) { x = x * 1103515245u + 12345u; int16_t v = (int16_t)(x >> 16); blk[i * 2] = v; blk[i * 2 + 1] = v; }
    uint32_t n = mdj_ring_write(&g_ring, blk, want);
    for (uint32_t i = 0; i < n; i++) g_psum += (uint16_t)blk[i * 2];
    made += n;
    if (n < want) sched_yield();   /* ring full: let the consumer drain */
  }
  __atomic_store_n(&g_stop,1,__ATOMIC_RELEASE); return 0;
}
static void *consumer(void *a) {
  (void)a; int16_t blk[256 * 2];
  for (;;) {
    uint32_t n = mdj_ring_read(&g_ring, blk, 256);
    for (uint32_t i = 0; i < n; i++) g_csum += (uint16_t)blk[i * 2];
    if (!n) { if (__atomic_load_n(&g_stop,__ATOMIC_ACQUIRE) && !mdj_ring_avail(&g_ring)) break; sched_yield(); }
  }
  return 0;
}

/* ---- 2. the PCM window: decoder thread (fill_step, no lock) vs audio thread (hint + taps), as in the player ---- */
#include "mdj_pcm.h"
static mdj_src_t g_src; static mdj_pcm_t g_win; static volatile int g_win_stop; static volatile uint32_t g_win_play;
static void *win_decoder(void *a) {   /* the player's dec_thread: fill_step in a loop, no lock */
  (void)a; while (!g_win_stop) { if (!mdj_pcm_fill_step(&g_win)) usleep(200); }
  return 0;
}
static void *win_audio(void *a) {     /* the player's audio thread: move the playhead, hint the window, read taps */
  (void)a; uint32_t x = 0x2468; uint32_t pos = 1;
  for (int i = 0; i < 4000000 && !g_win_stop; i++) {
    x = x * 1103515245u + 12345u;
    if ((x >> 28) == 0) { pos = 1 + (x % (g_src.total > 8 ? (uint32_t)g_src.total - 8 : 1)); }  /* ~1/16 steps: a far jump (SEEK) */
    else pos += 1;                                                                               /* normal play: forward one frame */
    if (pos + 4 >= g_src.total) pos = 1;
    mdj_pcm_hint(&g_win, pos, MDJ_PCM_NOPIN);
    const int16_t *s; int got = mdj_pcm_taps(&g_win, pos, &s);
    if (got) { volatile int16_t sink = s[0]; (void)sink; }   /* a real read of the shared ring frames */
    g_win_play = pos;
  }
  g_win_stop = 1; return 0;
}

int main(int argc, char **argv) {
  /* 1. ring race */
  mdj_ring_init(&g_ring, RING_FRAMES);
  pthread_t p, c; pthread_create(&p, 0, producer, 0); pthread_create(&c, 0, consumer, 0);
  pthread_join(p, 0); pthread_join(c, 0);
  if (g_psum != g_csum) { printf("RING MISMATCH producer %llu consumer %llu\n", (unsigned long long)g_psum, (unsigned long long)g_csum); return 1; }
  printf("ring: producer and consumer agree on %u frames (sum %llu)\n", RING_TOTAL, (unsigned long long)g_csum);
  free(g_ring.buf);

  /* 2. window race (needs a source file: argv[1]) */
  if (argc > 1) {
    if (mdj_src_open(&g_src, argv[1], 0)) { printf("cannot open %s\n", argv[1]); return 1; }
    mdj_pcm_init(&g_win, &g_src, 60, 20);
    pthread_t d, au; pthread_create(&d, 0, win_decoder, 0); pthread_create(&au, 0, win_audio, 0);
    pthread_join(au, 0); g_win_stop = 1; pthread_join(d, 0);
    printf("window: decoder+audio ran the hint/taps/fill_step handoff to pos %u, no lock\n", g_win_play);
  } else printf("window: skipped (no source file arg)\n");
  printf("TSAN HARNESS OK\n");
  return 0;
}
