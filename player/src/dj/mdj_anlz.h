/* mdj_anlz.h — a tag found in rekordbox's analysis files (.DAT, .EXT, .2EX), and the beat grid, the track's path, the
 * MP3 seek table and the phrases read out of it.
 *
 * Such a file is a head, "PMAI" with its length @4, and tags. A tag begins with four letters, the length of its head
 * u32 @4 and its whole length u32 @8, big-endian. The files come off a USB stick, so a length in one may be absurd, and
 * the file cut short. Every walk over the tags is mdj_parts.h's: a tag that it gives lies inside the file. The cue
 * points are read in mdj_cues.h, the waveforms in mdj_wave.h. */
#ifndef MDJ_ANLZ_H
#define MDJ_ANLZ_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mdj_engine.h"
#include "../common/mdj_parts.h"

/* the first tag with these four letters, or 0. *tlh: the length of its head, *tlt: its whole length, both inside the
 * file */
__attribute__((noinline, unused)) static const uint8_t *mdj_anlz_tag(const uint8_t *d, uint64_t n, const char *fourcc,
                                                                     uint32_t *tlh, uint32_t *tlt) {
  mdj_walk_t w;
  mdj_part_t t;
  if (!mdj_walk_tags(&w, d, n))
    return 0;
  while (mdj_walk_next(&w, &t)) {
    if (memcmp(t.p, fourcc, 4))
      continue;
    *tlh = t.head;
    *tlt = (uint32_t)t.len;
    return t.p;
  }
  return 0;
}

/* PQTZ, the beat grid, into g, whose list is malloc'd: how many beats, or -1. The times become frames at `rate` */
static inline int mdj_grid_load(mdj_grid_t *g, const uint8_t *d, uint64_t n, uint32_t rate) {
  uint32_t tlh, tlt;
  const uint8_t *t = mdj_anlz_tag(d, n, "PQTZ", &tlh, &tlt);
  g->b = 0;
  g->n = 0;
  if (!t || tlt < 0x18)
    return -1;
  uint32_t cnt = mdj_be32(t + 0x14), avail = (tlt - 0x18) / 8;
  if (cnt > avail)
    cnt = avail;
  if (!cnt)
    return 0;
  g->b = (mdj_beat_t *)malloc((size_t)cnt * sizeof(mdj_beat_t));
  if (!g->b)
    return -1;
  const uint8_t *e = t + 0x18;
  for (uint32_t i = 0; i < cnt; i++, e += 8) {
    mdj_beat_t *b = &g->b[g->n++];
    b->beat = (uint8_t)mdj_be16(e);
    b->bpm100 = mdj_be16(e + 2);
    b->frame = (uint32_t)(((uint64_t)mdj_be32(e + 4) * rate) / 1000);
  }
  return (int)g->n;
}

/* PSSI, the phrases, which rekordbox 6 finds and a CDJ-3000 shows above the overview:
 *   @0x0c   u32 the length of an entry (24)
 *   @0x10   u16 how many there are
 *   @0x12   u16 the mood: 1 high, 2 mid, 3 low
 *   @0x20   the entries: u16 number, u16 the beat with which the phrase begins (the first is 1), u16 its kind
 * From 0x12 on all of it is masked: byte i with mask[(i - 0x12) % 19] + how many. The kinds:
 *   high       1 intro, 2 up, 3 down, 5 chorus, 6 outro
 *   mid, low   1 intro, 2 to 7 verse, 8 bridge, 9 chorus, 10 outro
 * Confirmed on a real export */
typedef struct {
  uint16_t beat, kind;
} mdj_phrase_t;

static inline int mdj_anlz_phrases(const uint8_t *d, uint64_t n, mdj_phrase_t *out, int max, int *mood) {
  uint32_t tlh, tlt;
  const uint8_t *t = mdj_anlz_tag(d, n, "PSSI", &tlh, &tlt);
  /* (0x22: the 16 masked bytes from 0x12 on are read below) */
  if (!t || tlt < 0x22)
    return -1;
  static const uint8_t mask[19] = {0xCB, 0xE1, 0xEE, 0xFA, 0xE5, 0xEE, 0xAD, 0xEE, 0xE9, 0xD2,
                                   0xE9, 0xEB, 0xE1, 0xE9, 0xF3, 0xE8, 0xE9, 0xF4, 0xE1};
  uint32_t le = mdj_be32(t + 0x0c);
  uint32_t cnt = mdj_be16(t + 0x10);
  if (le < 6 || cnt > 512)
    return -1;
  uint8_t hdr[16];
  for (int i = 0; i < 16; i++)
    hdr[i] = t[0x12 + i] ^ (uint8_t)(mask[i % 19] + cnt);
  /* rekordbox 5 does not mask: then the mood stands here as it is */
  int md = (hdr[0] << 8) | hdr[1];
  if (md < 1 || md > 3) {
    md = 0;
  }
  if (!md) {
    md = mdj_be16(t + 0x12);
    if (md < 1 || md > 3)
      return -1;
  }
  int masked = ((hdr[0] << 8) | hdr[1]) == md;
  int k = 0;
  /* where the entry begins in the tag (in 64 bits, so that no length of an entry takes it back in front of it) */
  uint64_t eo = 0x20;
  for (uint32_t i = 0; i < cnt && k < max && eo + 6 <= tlt; i++, eo += le) {
    uint8_t e[6];
    for (uint32_t j = 0; j < 6; j++) {
      e[j] = t[eo + j];
      if (masked)
        e[j] ^= (uint8_t)(mask[((uint32_t)eo + j - 0x12) % 19] + cnt);
    }
    out[k].beat = mdj_be16(e + 2);
    out[k].kind = mdj_be16(e + 4);
    k++;
  }
  if (mood)
    *mood = md;
  return k;
}

__attribute__((noinline, unused)) static const char *mdj_phrase_name(int mood, int kind) {
  if (mood == 1) {
    switch (kind) {
    case 1:
      return "INTRO";
    case 2:
      return "UP";
    case 3:
      return "DOWN";
    case 5:
      return "CHORUS";
    case 6:
      return "OUTRO";
    }
  } else {
    switch (kind) {
    case 1:
      return "INTRO";
    case 2:
    case 3:
    case 4:
    case 5:
    case 6:
    case 7:
      return "VERSE";
    case 8:
      return "BRIDGE";
    case 9:
      return "CHORUS";
    case 10:
      return "OUTRO";
    }
  }
  return "?";
}
#endif
