/* wav_make.h — a WAV of a made-up sound, written here: what the tests of the window share (src/dj/mdj_pcm.h, included
 * before this; farjump_test, fillorder_test, pause_test, preroll_test).
 *
 *   pat(f)                               the sound's frame f: one that lies in another's place shows
 *   wav_write(path, rate, frames, pat)   16 bits, mono, by the function that says each frame; 0, or -1: not written
 *   win_is_src(w)                        the window holds pat's frames, each in its place, in both channels */
#ifndef WAV_MAKE_H
#define WAV_MAKE_H
#include <stdint.h>
#include <stdio.h>

static inline int16_t pat(uint32_t f) {
  return (int16_t)(uint16_t)((f * 2654435761u) >> 16);
}

static inline void put16(FILE *f, uint32_t v) {
  fputc((int)(v & 255), f);
  fputc((int)((v >> 8) & 255), f);
}

static inline void put32(FILE *f, uint32_t v) {
  put16(f, v & 0xffff);
  put16(f, v >> 16);
}

static inline int wav_write(const char *path, uint32_t rate, uint32_t frames, int16_t (*sound)(uint32_t)) {
  FILE *f = fopen(path, "wb");
  if (!f)
    return -1;
  fwrite("RIFF", 1, 4, f);
  put32(f, 36 + frames * 2);
  fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);
  put16(f, 1);
  put32(f, rate);
  put32(f, rate * 2);
  put16(f, 2);
  put16(f, 16);
  fwrite("data", 1, 4, f);
  put32(f, frames * 2);
  static uint8_t b[65536];
  uint32_t k = 0;
  for (uint32_t i = 0; i < frames; i++) {
    uint16_t v = (uint16_t)sound(i);
    b[k++] = (uint8_t)(v & 255);
    b[k++] = (uint8_t)(v >> 8);
    if (k == sizeof b) {
      fwrite(b, 1, k, f);
      k = 0;
    }
  }
  if (k)
    fwrite(b, 1, k, f);
  return fclose(f) ? -1 : 0;
}

static inline int win_is_src(const mdj_pcm_t *w) {
  for (uint32_t f = w->base; f < w->base + w->len; f++) {
    const int16_t *s = mdj_pcm_frame(w, f);
    int16_t v = pat(f);
    if (s[0] != v || s[1] != v)
      return 0;
  }
  return 1;
}
#endif
