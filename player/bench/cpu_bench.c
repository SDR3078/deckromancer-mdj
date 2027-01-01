/* cpu_bench — the player's CPU cost, one subsystem at a time, in a form that can be counted
 * instruction-exactly under qemu-arm (bench/armcount.sh) or timed on the host:
 *   cpu_bench decode   track SECONDS                MP3 (libmad, FPM_ARM) / WAV / AIFF / FLAC (dr_flac) through
 *                                                   mdj_src.h, output discarded
 *   cpu_bench resample INTERP SECONDS               mdj_clock render of a synthetic buffer at +8% (INTERP 0 =
 *                                                   Catmull-Rom, 1 = 16-tap sinc)
 *   cpu_bench keylock  SECONDS [RATE]               master tempo: the deck's keylock (SoundTouch's TDStretch since test
 *                                                   player 5, FINDINGS Addendum 76) at +8% over a synthetic buffer at
 *                                                   RATE Hz (no decoder)
 *   cpu_bench keylock_periods TEMPO_Q16 SECONDS [SPREAD]   the keylock alone (src/dj/mdj_keylock.h) in the deck's
 *                                                          pattern, a 256-frame period at a time,
 *                                                   cpu_bench_mark() called after each: periodmax.c splits the qemu log
 *                                                   there, so the largest period's instructions come out (test player
 *                                                   5, FINDINGS Addendum 76 §1: SoundTouch's search spread over the
 *                                                   periods). SPREAD 0: the library's order, the whole search in the
 *                                                   period that makes a sequence
 *   cpu_bench keylock_deck PITCH_PCT MT SECONDS EVENT   the deck as the player renders it, through the decoded window
 *                                                       (src/dj/mdj_pcm.h, made by hand: the
 *                                                   keylock mode's tones and noise bursts, 30 s of them, no decoder),
 *                                                   256-frame periods, cpu_bench_mark() after each once the start is
 *                                                   over (periodmax.c): MT 1 master tempo, 0 the plain path; EVENT 0
 *                                                   steady, 1 a hot cue inside the window every second, 2 every 0.4 s a
 *                                                   hot cue into a cue's pre-roll outside the window and one back
 *                                                   inside, 3 paused (after 1 s of play and 0.5 s of its tail), 4
 *                                                   master tempo switched on while playing (the clock at 1.0 from a
 *                                                   fractional position), 5 PLAY and PAUSE in turn every second (test
 *                                                   player 5.1, FINDINGS Addendum 77 §10-§12), 6 the jog's nudge
 *                                                   throughout: a push at 270 degrees a second (+10.2 %, level A), its
 *                                                   count every 6 ms read every 1 ms (test player 6b, FINDINGS Addendum
 *                                                   79 §1: with MT 1 the stretcher's tempo), 7 paused as 3 but in CDJ
 *                                                   mode: the CDJ's audible pause, its 13 CD frames over and over (test
 *                                                   player 6g, FINDINGS Addendum 90 §1: through the varispeed, with MT
 *                                                   1 through the stretcher), 8 a loop of 0.1 s (4,410 frames) set
 *                                                   after 1 s of play, repeating with the CDJ's dip at each repeat
 *                                                   (test player 6h, FINDINGS Addendum 91 §2: 43 frames down, a zero,
 *                                                   43 up, by the frames' source positions), 9 the same loop 4,000
 *                                                   frames long, under the dip's length: its hard join (the control),
 *                                                   10 every 0.4 s a loop of 4,000 frames set around the playhead,
 *                                                   3,000 frames of it behind, and halved at once: the CDJ's jump (6h's
 *                                                   check: its pre-fade, the hold and fade over 87 frames, 10 zeros,
 *                                                   the fade-in from in + 69), the hard join between, 11 the same with
 *                                                   1,000 frames of the loop behind the playhead, QUANTIZE on and a 120
 *                                                   BPM beat grid (off, it would jump at any change of size: release
 *                                                   A65): halved, its end 1,000 frames ahead, no jump (the control), 12
 *                                                   (release A61, 6h's fresh look's L-D) as 11 with the new
 *                                                   end 20 frames ahead of the playhead: the jump lands in phase
 *                                                   (DECISIONS Q257: the clock run on through the hold and the zeros,
 *                                                   wrapped into the loop by a 64-bit remainder; the end behind the
 *                                                   playhead, the beat is played out: release A65); events 10-12 end
 *                                                   with a line counting the halvings and the jumps armed to land in
 *                                                   phase; 13 (release A65, FINDINGS Addendum 107 §6) 1's hot cue with
 *                                                   QUANTIZE on and 12's grid: each waits for its place in the beat and
 *                                                   is made inside a period; it ends with a line counting those
 *   cpu_bench art      FILE.jpg W H N               decode + scale an artwork JPEG to WxH, N times (deck tile 40x40
 *                                                   from the 240x240 _m file, browser tile 14x14 from the 80x80 one)
 *   cpu_bench ui       ANLZ.EXT ANLZ.DAT export.pdb FRAMES   deck screen frames at 25 fps playback (env: X2EX=file
 *                                                            WAVE=1 for 3-band, STICK=dir for artwork, ZOOM=ms,
 *                                                            BROWSE=1 draws the browser instead;
 *                                                   FLIP=1 presents each frame to a model of fb0 as on the MDJ-900:
 *                                                   mdj_fb_flip, what changed, turned 180 degrees — test player C)
 *   cpu_bench prolink  SECONDS                      Pro DJ Link at its real rates (Addendum 55): the main loop's 500 Hz
 *                                                   sync housekeeping and controller, the statuses of three CDJs read
 *                                                   (5 a second each) and the master's beats (2.13 a second), our next
 *                                                   beat checked every pass through the output clock's stretches
 *                                                   (mdj_outclock.h: the audio thread's record and publication of each
 *                                                   256-frame period, 172 a second, read back every pass), our status
 *                                                   built and encoded 5 a second, a beat packet 2.13 a second, the
 *                                                   keep-alive — the packets the others send are encoded once, outside
 *                                                   the loop (on the network that is their CPU, not ours); sockets and
 *                                                   the DELAY ioctl not included
 * Each mode prints what it did and the host wall time; the instruction counts come from the qemu
 * exec log (see FINDINGS Addendum 29 for the numbers this produced). Everything here is the same
 * code the device runs: the only "bench" part is the loop around it. */
#include "dj/mdj_src.h"
#include "dj/mdj_pcm.h" /* the window the player's clock reads through (keylock_deck) */
#include "dj/mdj_engine.h"
#include "dj/mdj_deck.h"
#include "dj/mdj_wave.h"
#include "dj/mdj_library.h"
#include "dj/mdj_cues.h"
#include "common/mdj_outclock.h"
#include "dj/mdj_anlz.h"
#include "dj/mdj_ui.h"
#include "dj/mdj_art.h"
#include "dj/mdj_sync.h"
#include "../tests/only_tests.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
/* keylock_periods: a call the qemu log shows after each period (periodmax.c splits there); not inlined, not optimised
 * away */
volatile unsigned cpu_bench_sink;

__attribute__((noinline)) void cpu_bench_mark(unsigned p) {
  cpu_bench_sink += p;
  __asm__ volatile("" ::: "memory");
}

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n > 0 ? *n : 1);
  if (!d || fread(d, 1, *n, f) != (size_t)*n) {
    fclose(f);
    free(d);
    return 0;
  }
  fclose(f);
  return d;
}

static const char *lib_name(const mdj_name_t *a, uint32_t n, uint32_t id) {
  for (uint32_t i = 0; i < n; i++)
    if (a[i].id == id)
      return a[i].name;
  return "";
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(
        stderr,
        "usage: cpu_bench decode track.mp3 SECONDS | resample INTERP SECONDS | ui ANLZ.EXT ANLZ.DAT export.pdb FRAMES\n");
    return 2;
  }
  double t0 = now();
  if (!strcmp(argv[1], "decode") && argc >= 4) {
    mdj_src_t m;
    if (mdj_src_open(&m, argv[2], MDJ_MP3_TRIM_REKORDBOX)) {
      fprintf(stderr, "open failed\n");
      return 1;
    }
    uint32_t want = (uint32_t)(atoi(argv[3]) * m.rate), got = 0;
    static int16_t buf[1152 * 8 * 2];
    while (got < want) {
      uint32_t n = mdj_src_decode(&m, buf, 1152 * 8);
      if (!n)
        break;
      got += n;
    }
    printf("decode: %u frames (%.2f s of %s audio at %u Hz) in %.3f s host\n", got, (double)got / m.rate,
           mdj_src_name(m.kind), m.rate, now() - t0);
    mdj_src_close(&m);
    return 0;
  }
  if (!strcmp(argv[1], "resample") && argc >= 4) {
    int interp = atoi(argv[2]);
    uint32_t secs = (uint32_t)atoi(argv[3]);
    uint32_t N = 44100 * 3;
    int16_t *s = malloc((size_t)N * 4);
    /* two-tone test signal from a 256-entry sine table (integer phase accumulators: the setup must stay cheap, it is
     * inside the instruction count) */
    static int16_t tab[256];
    for (int i = 0; i < 256; i++)
      tab[i] = (int16_t)(32767.0 * __builtin_sin(2 * 3.14159265 * i / 256));
    uint32_t p1 = 0, p2 = 0, d1 = (uint32_t)(1000.0 / 44100 * 4294967296.0),
             d2 = (uint32_t)(7000.0 / 44100 * 4294967296.0);
    for (uint32_t i = 0; i < N; i++) {
      int v = (tab[p1 >> 24] * 12000 + tab[p2 >> 24] * 9000) >> 15;
      s[i * 2] = s[i * 2 + 1] = (int16_t)v;
      p1 += d1;
      p2 += d2;
    }
    mdj_clock_t c;
    mdj_clock_init(&c, s, N, 44100);
    c.interp = interp;
    c.playing = 1;
    c.rate_q32 = (int64_t)(1.08 * 4294967296.0);
    mdj_clock_seek(&c, 64);
    static int16_t out[512 * 2];
    uint64_t frames = 0, want = (uint64_t)secs * 44100;
    long acc = 0;
    while (frames < want) {
      uint32_t got = mdj_clock_render(&c, out, 512);
      if (got < 512) {
        mdj_clock_seek(&c, 64);
        c.playing = 1;
      }
      frames += got;
      acc += out[0];
    }
    printf("resample: %s, %llu frames (%.1f s) at +8%% in %.3f s host (checksum %ld)\n",
           interp ? "16-tap sinc" : "Catmull-Rom", (unsigned long long)frames, (double)frames / 44100, now() - t0, acc);
    free(s);
    return 0;
  }
  if (!strcmp(argv[1], "keylock") && argc >= 3) {
    /* SR: the source's rate (Addendum 54) */
    uint32_t secs = (uint32_t)atoi(argv[2]);
    uint32_t SR = argc >= 4 ? (uint32_t)atoi(argv[3]) : 44100;
    uint32_t N = SR * 3;
    int16_t *s = malloc((size_t)N * 4);
    static int16_t tab[256];
    for (int i = 0; i < 256; i++)
      tab[i] = (int16_t)(32767.0 * __builtin_sin(2 * 3.14159265 * i / 256));
    uint32_t p1 = 0, p2 = 0, d1 = (uint32_t)(1000.0 / SR * 4294967296.0), d2 = (uint32_t)(7000.0 / SR * 4294967296.0);
    for (uint32_t i = 0; i < N; i++) {
      int v = (tab[p1 >> 24] * 12000 + tab[p2 >> 24] * 9000) >> 15;
      s[i * 2] = s[i * 2 + 1] = (int16_t)v;
      p1 += d1;
      p2 += d2;
    }
    mdj_grid_t g;
    memset(&g, 0, sizeof g);
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, s, N, SR, g);
    dk->clk.pitch_q16 = 65536 + 65536 * 8 / 100;
    mdj_clock_update_rate(&dk->clk);
    mdj_master_tempo(dk, 1);
    dk->clk.playing = 1;
    static int16_t out[512 * 2];
    uint64_t frames = 0, want = (uint64_t)secs * 44100;
    long acc = 0;
    while (frames < want) {
      uint32_t got = mdj_deck_render(dk, out, 512);
      if (got < 512 || !dk->clk.playing) {
        mdj_deck_seek(dk, 0);
        dk->clk.playing = 1;
      }
      frames += got ? got : 512;
      acc += out[0];
    }
    printf("keylock: master tempo %s, %u Hz source, %llu frames (%.1f s) at +8%% in %.3f s host (checksum %ld)\n",
           dk->master_tempo ? "on" : "UNAVAILABLE", SR, (unsigned long long)frames, (double)frames / 44100, now() - t0,
           acc);
    free(s);
    return 0;
  }
  if (!strcmp(argv[1], "keylock_deck") && argc >= 6) {
    int pct = atoi(argv[2]), mt = atoi(argv[3]);
    uint32_t secs = (uint32_t)atoi(argv[4]);
    int ev = atoi(argv[5]);
    const uint32_t N = 44100 * 30;
    /* the keylock modes' tones and noise bursts */
    static int16_t tab[256];
    for (int i = 0; i < 256; i++)
      tab[i] = (int16_t)(32767.0 * __builtin_sin(2 * 3.14159265 * i / 256));
    mdj_pcm_t *w = calloc(1, sizeof *w);
    if (!w)
      return 1;
    w->cap = N + 64;
    w->ring = malloc((size_t)w->cap * 4);
    if (!w->ring) {
      fprintf(stderr, "no memory\n");
      return 1;
    }
    uint32_t p1 = 0, p2 = 0, d1 = (uint32_t)(1000.0 / 44100 * 4294967296.0),
             d2 = (uint32_t)(7000.0 / 44100 * 4294967296.0), r = 12345;
    for (uint32_t i = 0; i < N; i++) {
      r = r * 1664525u + 1013904223u;
      int nz = (i % 11025 < 600) ? (int)(r >> 20) - 2048 : 0;
      int v = ((tab[p1 >> 24] * 12000 + tab[p2 >> 24] * 9000) >> 15) + nz * 4;
      w->ring[i * 2] = w->ring[i * 2 + 1] = (int16_t)v;
      p1 += d1;
      p2 += d2;
    }
    /* the window: the track's first 30 s; the 30 s after: not decoded */
    uint32_t total = N + 44100 * 30;
    w->base = 0;
    w->len = N;
    w->total = total;
    w->pin = MDJ_PCM_NOPIN;
    w->shadow = MDJ_PCM_NOPIN;
    /* a cue's pre-roll at 40 s */
    uint32_t far = N + 44100 * 10;
    w->cue[0].buf = malloc((size_t)MDJ_PCM_PREROLL * 4);
    if (!w->cue[0].buf)
      return 1;
    w->cue[0].start = far - 8;
    w->cue[0].len = MDJ_PCM_PREROLL;
    for (uint32_t j = 0; j < MDJ_PCM_PREROLL; j++) {
      w->cue[0].buf[j * 2] = w->cue[0].buf[j * 2 + 1] = w->ring[((far - 8 + j) % N) * 2];
    }
    w->cue[0].valid = 1;
    const int in_the_beat = ev >= 11 && ev <= 13;
    /* (A61) events 12 and 13: a 120 BPM grid over the 60 s, QUANTIZE on */
    mdj_grid_t g;
    memset(&g, 0, sizeof g);
    static mdj_beat_t qb[128];
    if (in_the_beat) {
      for (int i = 0; i < 128; i++) {
        qb[i].frame = (uint32_t)i * 22050u;
        qb[i].bpm100 = 12000;
        qb[i].beat = (uint8_t)(i % 4 + 1);
      }
      g.b = qb;
      g.n = 128;
    }
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, total, 44100, g);
    dk->clk.win = (struct mdj_pcm *)w;
    dk->clk.interp = 1;
    dk->quantize = in_the_beat;
    dk->clk.pitch_q16 = 65536 + 65536 * pct / 100;
    mdj_clock_update_rate(&dk->clk);
    mdj_clock_seek(&dk->clk, 44100 * 2);
    dk->hot[0] = 44100 * 5;
    dk->hot[1] = far;
    dk->clk.playing = 1;
    if (mt && ev != 4)
      mdj_master_tempo(dk, 1);
    /* (test player 6g) CDJ mode: the pause below is the CDJ's audible one */
    if (ev == 7)
      dk->vinyl = 0;
    static int16_t out[256 * 2];
    long acc = 0;
    uint32_t periods = secs * 44100 / 256, warm = ev == 3 || ev == 7 ? 44100 * 3 / 2 / 256 : 44100 / 256;
    /* event 6: the reads of a push at 270 degrees a second, a period's worth before each */
    int64_t nt = 0, nr = 0, nd = 0;
    dk->ticks_per_rev = 3840;
    unsigned nhalf = 0, nphase = 0, ninside = 0;
#define NUDGE_READS()                                                             \
  do {                                                                            \
    if (ev == 6) {                                                                \
      nt += 256 * 1000000 / 44100;                                                \
      while (nr * 1000 + 1000 <= nt) {                                            \
        nr++;                                                                     \
        int64_t s_ = nr * 1000 / 6000 * 6000, c_ = 270LL * 3840 * s_ / 360000000; \
        mdj_deck_nudge_read(dk, (int32_t)(c_ - nd), 1000);                        \
        nd = c_;                                                                  \
      }                                                                           \
    }                                                                             \
  } while (0)
    for (uint32_t p = 0; p < warm; p++) {
      if ((ev == 3 || ev == 7) && p == 44100 / 256)
        mdj_play_pause(dk);
      if (ev == 4 && p == 44100 / 2 / 256)
        mdj_master_tempo(dk, 1);
      NUDGE_READS();
      mdj_deck_render(dk, out, 256);
    }
    /* (test player 6h) the loop, its dip or its hard join */
    if (ev == 8 || ev == 9) {
      dk->loop_in = mdj_pos(dk);
      dk->loop_out = dk->loop_in + (ev == 8 ? 4410u : 4000u);
      dk->loop_active = 1;
    }
    cpu_bench_mark(0);
    for (uint32_t p = 0; p < periods; p++) {
      NUDGE_READS();
      if (ev == 1 && p % 172 == 171)
        mdj_hot_press(dk, 0, 0);
      if (ev == 2 && p % 69 == 68)
        mdj_hot_press(dk, (p / 69) & 1 ? 0 : 1, 0);
      if (ev == 13 && p % 172 == 100)
        mdj_hot_press(dk, 0, 0);
      /* PAUSE, a second later PLAY, ... */
      if (ev == 5 && p % 172 == 171)
        mdj_play_pause(dk);
      if (ev >= 10 && ev <= 12 && p % 69 == 68) {
        /* (6h's check) halved, its end 1,000 frames behind the playhead: the jump; 11: as far ahead; (A61) 12: 20
         * ahead */
        dk->loop_in = mdj_pos(dk) - (ev == 10 ? 3000u : ev == 11 ? 1000u : 1980u);
        dk->loop_out = dk->loop_in + 4000u;
        dk->loop_active = 1;
        mdj_loop_halve(dk);
        nhalf++;
        nphase += dk->dip_pre && dk->dip_land == MDJ_DIP_PHASE;
      }
      mdj_deck_render(dk, out, 256);
      acc += out[0];
      cpu_bench_mark(p + 1);
      ninside += dk->jump.at != MDJ_NO_JUMP;
    }
    printf(
        "keylock_deck: %+d %%, master tempo %s, event %d, %u periods, %u sequences, %u candidates, the window's underruns %d, %.3f s host (checksum %ld)\n",
        pct, dk->master_tempo ? "on" : "off", ev, periods, dk->kl.nseq, dk->kl.ncand, w->underruns, now() - t0, acc);
    if (ev >= 10 && ev <= 12)
      printf("keylock_deck: %u halvings, %u of them jumps landing in phase\n", nhalf, nphase);
    if (ev == 13)
      printf("keylock_deck: %u hot cues waited for their beat\n", ninside);
    return 0;
  }
  if (!strcmp(argv[1], "keylock_periods") && argc >= 4) {
    int32_t tq = (int32_t)atol(argv[2]);
    uint32_t secs = (uint32_t)atoi(argv[3]);
    int spread = argc >= 5 ? atoi(argv[4]) : -1;
    uint32_t N = 44100 * 3;
    int16_t *s = malloc((size_t)N * 4);
    /* the keylock mode's two tones, and noise bursts on them */
    static int16_t tab[256];
    for (int i = 0; i < 256; i++)
      tab[i] = (int16_t)(32767.0 * __builtin_sin(2 * 3.14159265 * i / 256));
    uint32_t p1 = 0, p2 = 0, d1 = (uint32_t)(1000.0 / 44100 * 4294967296.0),
             d2 = (uint32_t)(7000.0 / 44100 * 4294967296.0), r = 12345;
    for (uint32_t i = 0; i < N; i++) {
      r = r * 1664525u + 1013904223u;
      int nz = (i % 11025 < 600) ? (int)(r >> 20) - 2048 : 0;
      int v = ((tab[p1 >> 24] * 12000 + tab[p2 >> 24] * 9000) >> 15) + nz * 4;
      s[i * 2] = s[i * 2 + 1] = (int16_t)v;
      p1 += d1;
      p2 += d2;
    }
    mdj_kl_t *k = calloc(1, sizeof *k);
    if (!k || mdj_kl_init(k, 44100)) {
      fprintf(stderr, "no memory\n");
      return 1;
    }
    if (spread >= 0)
      k->spread = spread;
    mdj_kl_set_tempo_q16(k, tq);
    static int16_t out[256 * 2];
    uint32_t periods = secs * 44100 / 256, fed = 0;
    long acc = 0;
    cpu_bench_mark(0);
    for (uint32_t p = 0; p < periods; p++) {
      int done = 0;
      while (done < 256) {
        int need;
        while ((need = mdj_kl_need(k)) > 0) {
          if (need > MDJ_KL_MAX_PUSH)
            need = MDJ_KL_MAX_PUSH;
          uint32_t at = fed % N;
          if ((uint32_t)need > N - at)
            need = (int)(N - at);
          mdj_kl_push(k, s + at * 2, need);
          fed += (uint32_t)need;
        }
        int got = mdj_kl_pull(k, out + done * 2, 256 - done);
        if (!got)
          break;
        done += got;
      }
      acc += out[0];
      cpu_bench_mark(p + 1);
    }
    printf("keylock_periods: tempo %d, %u periods, %s, %u candidates, %.3f s host (checksum %ld)\n", tq, periods,
           k->spread ? "spread" : "the library's order", k->ncand, now() - t0, acc);
    mdj_kl_free(k);
    free(k);
    free(s);
    return 0;
  }
  if (!strcmp(argv[1], "art") && argc >= 6) {
    int w = atoi(argv[3]), h = atoi(argv[4]), n = atoi(argv[5]);
    uint16_t *dst = malloc((size_t)w * h * 2);
    int ok = 0;
    long acc = 0;
    for (int i = 0; i < n; i++) {
      if (mdj_art_file(argv[2], w, h, dst) == 0) {
        ok++;
        acc += dst[0];
      }
    }
    printf("art: %s -> %dx%d, %d of %d decodes ok in %.3f s host (checksum %ld)\n", argv[2], w, h, ok, n, now() - t0,
           acc);
    free(dst);
    return 0;
  }
  if (!strcmp(argv[1], "ui") && argc >= 6) {
    long n;
    uint8_t *ext = slurp(argv[2], &n);
    long n2;
    uint8_t *dat = slurp(argv[3], &n2);
    if (!ext || !dat) {
      fprintf(stderr, "read failed\n");
      return 1;
    }
    mdj_wave_t w = {0};
    if (mdj_wave_load(&w, ext, n) < 0) {
      fprintf(stderr, "wave load failed\n");
      return 1;
    }
    {
      const char *x2 = getenv("X2EX");
      if (x2) {
        long n3;
        uint8_t *d3 = slurp(x2, &n3);
        if (d3 && mdj_wave_load3(&w, d3, n3) == 0 && getenv("WAVE"))
          w.mode = atoi(getenv("WAVE"));
      }
    }
    mdj_grid_t G;
    int ng = mdj_grid_load(&G, dat, n2, 44100);
    if (ng < 0)
      ng = 0;
    mdj_cues_t C = {0};
    mdj_cues_load(&C, ext, n);
    mdj_cues_load(&C, dat, n2);
    uint32_t total = (uint32_t)((uint64_t)w.det_n * 44100 / 150);
    mdj_lib_t L;
    int nt = mdj_lib_load(&L, argv[4]);
    char ppth[192];
    mdj_anlz_path(dat, n2, ppth, sizeof ppth);
    const mdj_track_t *tr = 0;
    for (uint32_t i = 0; i < L.n; i++)
      if (!strcmp(L.t[i].path, ppth)) {
        tr = &L.t[i];
        break;
      }
    mdj_ui_meta_t meta;
    memset(&meta, 0, sizeof meta);
    snprintf(meta.title, sizeof meta.title, "%s", tr ? tr->title : "(unknown)");
    if (tr) {
      snprintf(meta.artist, sizeof meta.artist, "%s", lib_name(L.artists, L.nart, tr->artist_id));
      snprintf(meta.key, sizeof meta.key, "%s", lib_name(L.keys, L.nkey, tr->key_id));
      meta.bpm100 = tr->bpm100;
    }
    {
      int mood = 0;
      int k = mdj_anlz_phrases(ext, n, meta.phr, 64, &mood);
      if (k > 0) {
        meta.nphr = k;
        meta.mood = mood;
      }
    }
    {
      const char *stick = getenv("STICK");
      if (stick && tr) {
        const char *ap = mdj_lib_artwork_path(&L, tr->artwork_id);
        meta.has_art = ap[0] && mdj_art_load(stick, ap, 0, MDJ_ART_DECK, MDJ_ART_DECK, meta.art) == 0;
      }
    }
    mdj_fb_t f;
    memset(&f, 0, sizeof f);
    f.w = 480;
    f.h = 272;
    f.bpp = 16;
    f.stride = 960;
    f.pages = 1;
    f.len = 480 * 272 * 2;
    f.mem = calloc(f.len, 1);
    f.fd = -1;
    /* (a whole copy at the first flip) */
    int flip = getenv("FLIP") != 0;
    if (flip) {
      free(f.mem);
      f.mem = 0;
      f.map = calloc(f.len, 1);
      mdj_fb_offscreen(&f);
      mdj_fb_set_rot(&f, 180);
    }
    mdj_deck_t *dk = calloc(1, sizeof *dk);
    mdj_deck_init(dk, NULL, total, 44100, G);
    mdj_deck_load_cues(dk, &C);
    dk->clk.playing = 1;
    mdj_clock_seek(&dk->clk, total / 4);
    if (dk->hot[0] != MDJ_NOCUE && dk->hot_out[0] != MDJ_NOCUE) {
      dk->loop_in = dk->hot[0];
      dk->loop_out = dk->hot_out[0];
      dk->loop_active = 1;
    }
    int frames = atoi(argv[5]);
    int zoom = getenv("ZOOM") ? atoi(getenv("ZOOM")) : 6000;
    int browse = getenv("BROWSE") != 0;
    mdj_browse_t b = {0, 0, 18, 0};
    if (browse) {
      mdj_lib_sort(&L, 0);
      b.sel = 7;
    }
    double t1 = now();
    for (int i = 0; i < frames; i++) {
      if (browse) {
        mdj_fb_clear(&f, mdj_rgb565(6, 6, 10));
        mdj_browse_draw(&f, &L, &b, 0, 0, 480, 272);
        if ((i & 7) == 7)
          mdj_browse_move(&b, &L, 1);
      } else {
        mdj_ui_deck(&f, dk, &w, &meta, zoom, 1, total, (uint32_t)(i * 40));
        mdj_clock_seek(&dk->clk, (uint32_t)(dk->clk.pos >> 32) + 44100 / 25);
        dk->clk.playing = 1;
      }
      if (flip)
        mdj_fb_flip(&f);
    }
    double dt = now() - t1;
    long sum = 0;
    for (uint32_t i = 0; i < f.len / 2; i++)
      sum += ((uint16_t *)f.mem)[i];
    printf(
        "ui: %d %s frames (%s, zoom %d ms, artwork %s, library %d tracks) in %.3f s host = %.2f ms/frame (checksum %ld)\n",
        frames, browse ? "browser" : "deck",
        browse   ? "-"
        : w.mode ? "3-band"
                 : "RGB",
        zoom, meta.has_art ? "yes" : "no", nt, dt, dt * 1000 / (frames ? frames : 1), sum);
    if (flip)
      printf("flip: %u flips, %u wrote nothing, %u the whole frame; rows written %llu, 16-byte spans %llu\n", f.flips,
             f.idle, f.whole, (unsigned long long)f.rows, (unsigned long long)f.spans);
    return 0;
  }
  if (!strcmp(argv[1], "prolink") && argc >= 3) {
    int secs = atoi(argv[2]);
    uint8_t peer[3][MDJ_PL_STATUS_LEN], bt[0x60], o[MDJ_PL_STATUS_LEN];
    int plen[3], blen;
    mdj_pl_msg_t m;
    uint64_t sink = 0;
    for (int k = 0; k < 3; k++) {
      mdj_pl_status_t st;
      memset(&st, 0, sizeof st);
      st.dev = (uint8_t)(k + 2);
      st.track_dev = st.dev;
      st.track_slot = 3;
      st.track_type = 1;
      st.rekordbox_id = 100 + k;
      st.play_state = 3;
      st.flags = (uint8_t)(MDJ_PL_F_PLAY | (k == 0 ? MDJ_PL_F_MASTER : MDJ_PL_F_SYNC));
      st.pitch1 = st.pitch2 = st.pitch3 = st.pitch4 = 0x100000;
      st.mv = 0x8000;
      st.bpm100 = 12800;
      st.mm = k == 0;
      st.mh = 0xff;
      st.beat = 100;
      st.cue = 0x1ff;
      st.beat_in_bar = 1;
      plen[k] = mdj_pl_enc_status(peer[k], "CDJ-2000nexus", &st);
    }
    {
      mdj_pl_beat_t b = {2, 1, 469, 938, 1875, 1875, 3750, 3750, 0x100000, 12800};
      blen = mdj_pl_enc_beat(bt, "CDJ-2000nexus", &b);
    }
    mdj_sync_t s;
    mdj_sync_init(&s, 1);
    mdj_pl_t pl;
    mdj_pl_init(&pl, "MDJ-900", 0);
    uint8_t mac[6] = {2, 0, 0, 0, 0, 1};
    mdj_pl_start(&pl, 0xa9fe0101u, mac, 0);
    mdj_beat_t g[4096];
    for (int i = 0; i < 4096; i++) {
      g[i].frame = (uint32_t)((uint64_t)i * 21689);
      g[i].bpm100 = 12200;
      g[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_grid_t G = {g, 4096};
    s.sync = 1;
    double t1 = now();
    int nst = 0, nbt = 0;
    /* (counters, not t % ...: the ARM926 divides in software, and the bench's own arithmetic must not count) */
    int c_st = 0, c_bt = 0, c_ob = 0;
    uint32_t pos = 0;
    /* the output clock: a 256-frame period every 5.8 ms (every 3rd pass), 4 x 256 queued */
    static mdj_oc_t oc;
    mdj_oc_reset(&oc, 0);
    int c_oc = 0;
    uint32_t oc_pos = 0;
    int64_t oc_t = 0;
    for (int64_t t = 0; t < (int64_t)secs * 1000000; t += 2000, pos += 88) {
      /* the main loop, 500 times a second (88 frames = 2 ms at 44.1 kHz) */
      int st_now = c_st == 0, bt_now = c_bt == 0, ob_now = c_ob == 0;
      if (++c_st == 100)
        c_st = 0;
      if (++c_bt == 234)
        c_bt = 0;
      if (++c_ob == 234)
        c_ob = 0;
      if (st_now)
        for (int k = 0; k < 3; k++) {
          if (mdj_pl_parse(peer[k], plen[k], MDJ_PL_PORT_STATUS, 0xa9fe0102u + k, &m) == 0)
            mdj_sync_status_rx(&s, &m.st, m.src_ip, m.name, t);
          nst++;
        }
      if (bt_now) {
        if (mdj_pl_parse(bt, blen, MDJ_PL_PORT_BEAT, 0xa9fe0102u, &m) == 0)
          mdj_sync_beat_rx(&s, m.beat.dev, mdj_pl_eff_bpm100(m.beat.bpm100, m.beat.pitch), t);
        nbt++;
      }
      mdj_pl_tick(&pl, t);
      for (int i = 0; i < pl.nout; i++)
        sink += pl.out[i].len;
      mdj_pl_take(&pl);
      mdj_sync_tick(&s, 1, 1, t);
      uint16_t bpm = 0;
      uint8_t bb = 0;
      uint32_t ph = mdj_grid_phase_q16(&G, pos, &bpm, &bb, 44100);
      mdj_sync_control(&s, bpm, ph, 1, t);
      s.nact = 0;
      /* the audio thread's part */
      if (++c_oc == 3) {
        c_oc = 0;
        mdj_oc_block(&oc, oc_pos, 65536, 256, 0, 0, 0, 1);
        oc_pos += 256;
        oc_t += 5805;
        mdj_oc_written(&oc, 1024, 256, oc_t);
      }
      {
        /* the player's next-beat check, every pass: the stretches, then the beat */
        mdj_oc_seg_t sg[3];
        int ns = mdj_oc_segments(&oc, t, 44100, sg);
        uint32_t dp = ns ? sg[0].pos : pos;
        uint32_t nb = mdj_grid_next_beat(&G, dp, 44100);
        int64_t sf = ((int64_t)s.pitch_q16 * 65536) >> 16;
        int64_t ahead = (int64_t)nb - dp;
        int64_t outf = (ahead << 16) / sf;
        int64_t due = t + outf * 1000000ll / 44100;
        int i = mdj_grid_find(&G, nb);
        sink += (uint64_t)due + (uint64_t)i + (uint64_t)ns;
      }
      if (mdj_sync_tx_due(&s, t)) {
        mdj_pl_status_t st;
        memset(&st, 0, sizeof st);
        st.dev = 1;
        st.flags = mdj_sync_flags(&s);
        st.bpm100 = bpm;
        st.beat = (uint32_t)mdj_grid_find(&G, pos) + 1;
        st.beat_in_bar = mdj_grid_beat_number(&G, pos, 44100);
        st.pitch1 = st.pitch2 = st.pitch3 = st.pitch4 = mdj_pl_pitch_from_q16(s.pitch_q16);
        int n = mdj_pl_enc_status(o, "MDJ-900", &st);
        /* (sent to three devices: the same bytes) */
        sink += (uint64_t)n * 3;
      }
      if (ob_now) {
        uint32_t nb = mdj_grid_next_beat(&G, pos, 44100);
        mdj_pl_beat_t b;
        memset(&b, 0, sizeof b);
        b.dev = 1;
        b.beat_in_bar = mdj_grid_beat_number(&G, nb, 44100);
        /* the 27 next-beat lookups of the player's packet */
        uint32_t f = nb;
        for (int k = 0; k < 27; k++)
          f = mdj_grid_next_beat(&G, f, 44100);
        b.next_beat = (uint32_t)(f - nb);
        b.pitch = 0x100000;
        b.bpm100 = 12200;
        sink += (uint64_t)mdj_pl_enc_beat(o, "MDJ-900", &b);
      }
    }
    double dt = now() - t1;
    printf(
        "prolink: %d s: %d statuses and %d beats read, our status and beats built (sink %llu, pitch %.4f) in %.3f s host\n",
        secs, nst, nbt, (unsigned long long)sink, s.pitch_q16 / 65536.0, dt);
    return 0;
  }
  fprintf(stderr, "bad arguments\n");
  return 2;
}
