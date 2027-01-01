/* mdj_cues.h — hot cues, memory cues and loops out of a track's analysis files, and an entry as it is written back.
 *
 * Each point stands in two lists, and both are read: PCO2, the newer one, with colour, comment and loop length, in the
 * .EXT; PCOB, the older one, in the .DAT, but for the hot cues D to H, which a CDJ has in the .EXT's own PCOB. Where
 * both have an entry, PCO2's counts.
 * Numbers are big-endian. Times are in milliseconds of the decoded sound; the deck counts in frames and converts them
 * as the track is loaded (mdj_deck_cues.h). This is what rekordbox 6 writes, seen in real exports:
 *
 *   PCO2   its head, 20 B: @0x0c u32 0 for memory points, 1 for hot cues; @0x10 u16 how many entries; @0x12 u16 0
 *   PCP2   its entry, 88 B and the comment: @0x0c u32 hot cue; @0x10 u8 type, 00 03 e8; @0x14 u32 time; @0x18 u32 loop
 *          end; @0x1c u8 color_id, 01, zeros; @0x24 u16 the loop's beats and @0x26 u16 their denominator; @0x28 u32
 *          bytes of the comment; @0x2c the comment (UTF-16BE, with 00 00 at its end); then u8 color_code, R, G, B, and
 *          40 zeros
 *   PCOB   its head, 24 B: @0x0c u32 0 or 1, as above; @0x10 u16 0; @0x12 u16 how many entries; @0x14 u32 ffffffff
 *   PCPT   its entry, 56 B: @0x0c u32 hot cue; @0x10 u32 status; @0x14 u32 00010000; @0x18 the links, ffff ffff; @0x1c
 *          u8 type, 00 03 e8; @0x20 u32 time; @0x24 u32 loop end; @0x28 16 B that rekordbox fills for a file with a
 *          variable bit rate (the cue and the loop's end in 1/75 s, and where they are in the MP3) and leaves at zero
 *          for any other
 *
 *   hot cue    0 for a memory point, 1 to 8 for A to H
 *   type       1 a cue, 2 a loop. The loop end is ffffffff for a cue
 *   status     4 for an ACTIVE LOOP: a memory loop that the player begins by itself when the playhead comes to it. 0
 *              for everything else
 *
 * A CDJ writes into the same lists when a point is saved on it. What an NXS2 writes was measured, and is read as well:
 *
 *   PCP2      44 B: 03 @0x1d, the loop end 0 for a cue, and no comment and nothing behind its length
 *   PCPT      status 1; 0 @0x14; the loop end 0 for a cue; the 16 B say "not known" (mdj_pcpt_put)
 *   links     between the .DAT's memory points: each has the numbers of two others, u16 @0x18 the one before it and u16
 *             @0x1a the one behind it, ffff for none, and the head has the first one's @0x14 and the last one's @0x16
 *             (ffff in an empty list). A CDJ writes them in the order of the list, and follows them in any
 *             (mdj_cues_chained). In a list without them it finds no memory point, and it saves its own over it
 *             (mdj_cues_dead). This player wrote it so up to release A64. Hot cues have none
 * FINDINGS Addenda 25 and 109 */
#ifndef MDJ_CUES_H
#define MDJ_CUES_H
#include <stdint.h>
#include <string.h>
#include "../common/mdj_parts.h"
#include "../common/mdj_text.h" /* mdj_text_put */

#define MDJ_CUES_MAX 64

typedef struct {
  uint8_t hot;     /* 0 = memory cue/loop, 1..8 = hot cue A..H */
  uint8_t type;    /* 1 = cue point, 2 = loop */
  uint8_t has_rgb; /* PCO2 gave a colour */
  uint8_t r, g, b;
  uint8_t color_code; /* rekordbox's number of that colour (0x16 green, 0x24 orange) */
  uint8_t color_id;   /* 0 in every export that was seen; kept, to be written back */
  /* 4: an active loop (mdj_cue_active); 0 or 1, as rekordbox or a CDJ writes it: any other. PCO2 has no such field, so
   * it stays when that entry replaces PCOB's */
  uint8_t status;
  uint16_t loop_beats; /* how many beats the loop has, as a fraction (0: not known) ... */
  uint16_t loop_den;   /* ... with this under it (1 for whole beats) */
  uint32_t time_ms, loop_ms;
  char comment[96]; /* in UTF-8: its first letters stand at the marker on the screen */
} mdj_cue_t;

typedef struct {
  mdj_cue_t c[MDJ_CUES_MAX];
  int n;
  /* how much the files hold that this list cannot: entries beyond MDJ_CUES_MAX, a comment longer than the buffer. A
   * write-back would delete it, and there is none for such a track */
  int lost;
  /* ... and how much there is that neither rekordbox nor a CDJ writes: an entry that is not like theirs (its length, a
   * type, a status, a link, a reserved byte, a comment that runs out of it), a cue tag with another head, bytes behind
   * the entries that its count names, entries behind one that cannot be read. There is no write-back then either */
  int odd;
  int over; /* 1: a CDJ had saved over the .DAT's list of memory points, as it was read (mdj_cues_dead) */
} mdj_cues_t;

/* An entry as the write-back writes a new one (mdj_anlz_write.h). It is here, for the reader asks as well: is this one
 * written like that? */
/* UTF-8 as UTF-16BE, into `cap` bytes at out: how many it takes, an even number */
static inline uint32_t mdj_utf8_to_16be(const char *s, uint8_t *out, uint32_t cap) {
  uint32_t o = 0;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && o + 2 <= cap) {
    uint32_t ch;
    if (*p < 0x80) {
      ch = *p++;
    } else if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
      ch = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu);
      p += 2;
    } else if ((*p & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
      ch = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
      p += 3;
    } else {
      ch = '?';
      p++;
    }
    mdj_put_be16(out + o, (uint16_t)ch);
    o += 2;
  }
  return o;
}

/* a comment as PCP2 carries it: UTF-16BE, and 00 00 at its end when it is not empty, which its length counts too. How
 * many bytes; cap must be 2 * sizeof comment + 2 at least */
static inline uint32_t mdj_cue_comment16(const mdj_cue_t *c, uint8_t *out, uint32_t cap) {
  uint32_t L = mdj_utf8_to_16be(c->comment, out, cap - 2);
  if (L) {
    out[L] = 0;
    out[L + 1] = 0;
    L += 2;
  }
  return L;
}

/* how long an entry is: a PCPT; a PCP2 as a CDJ writes it; and the longest that rekordbox writes and the list holds */
#define MDJ_PCPT_LEN 56
#define MDJ_PCP2_CDJ 44
#define MDJ_PCP2_MAX (88 + 2 * sizeof(((mdj_cue_t *)0)->comment) + 2)

#define MDJ_NO_LINKS 0xffffffffu

/* the links of entry i of n: the one before it and the one behind it */
static inline uint32_t mdj_pcpt_links(uint32_t i, uint32_t n) {
  return (i - 1) << 16 | (i + 1 < n ? i + 1 : 0xffff);
}

/* c as a PCPT, as a CDJ writes it (`cdj`) or as rekordbox does, with these links. 56, its length */
__attribute__((noinline, unused)) static uint32_t mdj_pcpt_put(uint8_t *e, const mdj_cue_t *c, int cdj,
                                                               uint32_t links) {
  const int loop = c->type == 2;
  memset(e, 0, MDJ_PCPT_LEN);
  memcpy(e, "PCPT", 4);
  mdj_put_be32(e + 4, 28);
  mdj_put_be32(e + 8, MDJ_PCPT_LEN);
  mdj_put_be32(e + 0x0c, c->hot);
  mdj_put_be32(e + 0x10, cdj && !c->status ? 1 : c->status);
  mdj_put_be32(e + 0x14, cdj ? 0 : 0x00010000);
  mdj_put_be32(e + 0x18, links);
  e[0x1c] = loop ? 2 : 1;
  e[0x1d] = 0;
  e[0x1e] = 0x03;
  e[0x1f] = 0xe8;
  mdj_put_be32(e + 0x20, c->time_ms);
  mdj_put_be32(e + 0x24, loop ? c->loop_ms : cdj ? 0 : 0xffffffffu);
  /* (a CDJ says of the cue's two places that they are not known, and of the loop's end, where there is one, too) */
  if (cdj) {
    memset(e + 0x28, 0xff, 16);
    if (!loop) {
      mdj_put_be32(e + 0x2c, 0);
      mdj_put_be32(e + 0x34, 0);
    }
  }
  return MDJ_PCPT_LEN;
}

/* c as a PCP2, as a CDJ writes it (`cdj`: without comment and colour) or as rekordbox does, into MDJ_PCP2_MAX bytes at
 * e. Its length: 44, or 88 and the comment's bytes */
static inline uint32_t mdj_pcp2_put(uint8_t *e, const mdj_cue_t *c, int cdj) {
  uint8_t cm[2 * sizeof c->comment + 2];
  uint32_t L = cdj ? 0 : mdj_cue_comment16(c, cm, sizeof cm);
  uint32_t el = cdj ? MDJ_PCP2_CDJ : 88 + L;
  memset(e, 0, el);
  memcpy(e, "PCP2", 4);
  mdj_put_be32(e + 4, 16);
  mdj_put_be32(e + 8, el);
  mdj_put_be32(e + 0x0c, c->hot);
  e[0x10] = c->type == 2 ? 2 : 1;
  e[0x11] = 0;
  e[0x12] = 0x03;
  e[0x13] = 0xe8;
  mdj_put_be32(e + 0x14, c->time_ms);
  mdj_put_be32(e + 0x18, c->type == 2 ? c->loop_ms : cdj ? 0 : 0xffffffffu);
  e[0x1c] = c->color_id;
  e[0x1d] = cdj ? 3 : 1;
  mdj_put_be16(e + 0x24, c->type == 2 ? c->loop_beats : 0);
  mdj_put_be16(e + 0x26, c->type == 2 ? c->loop_den : 0);
  if (cdj)
    return el;
  mdj_put_be32(e + 0x28, L);
  memcpy(e + 0x2c, cm, L);
  uint8_t *cc = e + 0x2c + L;
  cc[0] = c->color_code;
  if (c->has_rgb) {
    cc[1] = c->r;
    cc[2] = c->g;
    cc[3] = c->b;
  }
  return el;
}

/* a PCPT's status, 0 or 1, says who has stored the point, rekordbox or a CDJ, and no more. A CDJ can have stored a hot
 * cue anew at the very place where the other file has ours. So before the two are compared x takes over what e says.
 * (In an entry of a CDJ's own, 0 @0x14, it is 1) */
static inline void mdj_pcpt_who(uint8_t *x, const uint8_t *e) {
  if (mdj_be32(e + 0x14) && mdj_be32(x + 0x10) < 2 && mdj_be32(e + 0x10) < 2)
    x[0x13] = e[0x13];
}

/* is the entry e, el bytes long (0x2c at least), of a PCO2 (`ext`) or a PCOB the point c, written as rekordbox or a CDJ
 * writes it, with these links? (What a PCPT's last 16 bytes say of the place is not asked) */
__attribute__((noinline, unused)) static int mdj_cue_is(const mdj_cue_t *c, const uint8_t *e, uint32_t el, int ext,
                                                        uint32_t links) {
  if (mdj_be32(e + 0x0c) != c->hot || mdj_be32(e + (ext ? 0x14 : 0x20)) != c->time_ms)
    return 0;
  uint8_t x[MDJ_PCP2_MAX];
  if (ext)
    return mdj_pcp2_put(x, c, el == MDJ_PCP2_CDJ) == el && !memcmp(x, e, el);
  const uint32_t xl = mdj_pcpt_put(x, c, !mdj_be32(e + 0x14), links);
  mdj_pcpt_who(x, e);
  return xl == el && !memcmp(x, e, 0x28);
}

/* the entry of the list that `c` repeats, or -1: the .DAT's PCOB, the .EXT's PCOB and its PCO2 carry the same list.
 * A hot cue is known by its letter. A memory point is known by its type, its time and its loop's end: a cue and a
 * loop at one place are two entries. Each entry pairs with one of a tag at most (`taken`, a bit for each:
 * MDJ_CUES_MAX is 64) */
static inline int mdj_cues_twin(const mdj_cues_t *C, const mdj_cue_t *c, uint64_t taken) {
  for (int i = 0; i < C->n; i++) {
    const mdj_cue_t *o = &C->c[i];
    if ((taken >> i & 1) || o->hot != c->hot)
      continue;
    if (c->hot || (o->type == c->type && o->time_ms == c->time_ms && o->loop_ms == c->loop_ms))
      return i;
  }
  return -1;
}

/* the entry e of a PCOB as c */
static inline void mdj_pcpt_get(mdj_cue_t *c, const uint8_t *e) {
  memset(c, 0, sizeof *c);
  c->hot = (uint8_t)mdj_be32(e + 0x0c);
  c->status = (uint8_t)mdj_be32(e + 0x10);
  c->type = e[0x1c];
  c->time_ms = mdj_be32(e + 0x20);
  c->loop_ms = c->type == 2 ? mdj_be32(e + 0x24) : 0;
}

/* do the links of the PCOB t, tlt bytes long, lead a CDJ through all its `count` entries, in whatever order: from the
 * head's first one, each to the one behind it and back, to the last? */
static inline int mdj_cues_chained(const uint8_t *t, uint32_t tlt, uint32_t count) {
  uint32_t n = 0, last = 0xffff, i = mdj_be16(t + 0x14);
  while (n < count && i < count && 24 + (i + 1) * MDJ_PCPT_LEN <= tlt) {
    const uint8_t *e = t + 24 + i * MDJ_PCPT_LEN;
    if (mdj_be16(e + 0x18) != last)
      return 0;
    last = i;
    i = mdj_be16(e + 0x1a);
    n++;
  }
  return n == count && i == 0xffff && last == mdj_be16(t + 0x16);
}

/* The bytes behind the last entry that the count of a linked list names (the walk stands there). A CDJ takes a list
 * without links for an empty one, and saves its own entries over the first ones of it: the others stay behind the
 * count, dead to it, and zeros behind them. They are points here all the same. The .EXT has them too, and their status
 * is taken from here, for the .EXT has none. One that it lacks comes back: the DJ had deleted it, and the stick was
 * pulled between the two files; or the track has no .EXT. A CDJ's own entry lies there when it has deleted that point
 * again: it goes. 1; 0: there is something else, or no room for a point (`taken`: the points of the list that the tag
 * has) */
static inline int mdj_cues_dead(mdj_cues_t *C, mdj_walk_t *w, uint64_t taken) {
  mdj_part_t entry;
  while (mdj_walk_next(w, &entry)) {
    const uint8_t *e = entry.p;
    const int its_own = !mdj_be32(e + 0x14); /* (it has the links that it had) */
    mdj_cue_t c;
    mdj_pcpt_get(&c, e);
    if (c.hot || !mdj_cue_is(&c, e, (uint32_t)entry.len, 0, its_own ? mdj_be32(e + 0x18) : MDJ_NO_LINKS))
      return 0;
    if (its_own)
      continue;
    if (mdj_cues_twin(C, &c, 0) < 0) {
      if (C->n == MDJ_CUES_MAX)
        return 0;
      C->c[C->n++] = c;
    }
    const int j = mdj_cues_twin(C, &c, taken);
    if (j < 0) /* (the CDJ has saved it anew) */
      continue;
    taken |= 1ull << j;
    C->c[j].status = c.status;
  }
  for (uint64_t at = w->at; at < w->end; at++)
    if (w->mem[at])
      return 0;
  return 1;
}

/* adds what one analysis file has to the list: to be called for the .EXT first, then for the .DAT (mdj_cues_dead). How
 * many entries came in; -1: it is no analysis file */
static inline int mdj_cues_load(mdj_cues_t *C, const uint8_t *d, uint64_t n) {
  mdj_walk_t tags;
  mdj_part_t tag;
  if (!mdj_walk_tags(&tags, d, n))
    return -1;
  int added = 0;
  while (mdj_walk_next(&tags, &tag)) {
    const uint8_t *t = tag.p;
    const uint32_t tlh = tag.head, tlt = (uint32_t)tag.len;
    int ext = !memcmp(t, "PCO2", 4), old = !memcmp(t, "PCOB", 4);
    /* (too short to be read: a write-back would drop it) */
    if ((ext || old) && (tlt < 0x14 || tlh < 0x14))
      C->odd++;
    else if (ext || old) {
      const uint32_t type = mdj_be32(t + 0x0c), cnt = ext ? mdj_be16(t + 0x10) : mdj_be16(t + 0x12);
      const int linked = old && tlh == 24 && !type && mdj_cues_chained(t, tlt, cnt);
      /* (a head that nobody writes, or links that lead nowhere) */
      if (type > 1 || (old ? tlh != 24 || mdj_be16(t + 0x10) || (!linked && mdj_be32(t + 0x14) != MDJ_NO_LINKS)
                           : tlh != 20 || mdj_be16(t + 0x12)))
        C->odd++;
      mdj_walk_t entries;
      mdj_part_t entry;
      mdj_walk_entries(&entries, &tag, tlh, 0x2c); /* (0x2c: every field read below is there) */
      /* which entries of the list this tag has paired with */
      uint64_t taken = 0;
      uint32_t k = 0;
      for (; k < cnt; k++) {
        if (!mdj_walk_next(&entries, &entry))
          break;
        const uint8_t *e = entry.p;
        const uint32_t el = (uint32_t)entry.len;
        mdj_cue_t c;
        int cut = 0;
        if (ext) {
          memset(&c, 0, sizeof c);
          c.hot = (uint8_t)mdj_be32(e + 0x0c);
          c.type = e[0x10];
          c.time_ms = mdj_be32(e + 0x14);
          c.loop_ms = mdj_be32(e + 0x18);
          c.color_id = e[0x1c];
          c.loop_beats = mdj_be16(e + 0x24);
          c.loop_den = mdj_be16(e + 0x26);
          uint32_t lc = mdj_be32(e + 0x28);
          uint32_t po = 0x2c;
          /* (a comment past its entry: none read, counted below) */
          if (lc > el - po)
            lc = 0;
          if (lc) {
            int o = 0;
            uint32_t i = 0;
            for (; i + 1 < lc && o < (int)sizeof c.comment - 4; i += 2) {
              uint32_t ch = mdj_be16(e + po + i);
              if (!ch)
                break;
              o += mdj_text_put(c.comment + o, ch);
            }
            c.comment[o] = 0;
            /* (longer than the buffer: a write-back would cut it) */
            if (i + 1 < lc && mdj_be16(e + po + i)) {
              C->lost++;
              cut = 1;
            }
            po += lc;
          }
          if (el - po >= 4) {
            c.color_code = e[po];
            c.r = e[po + 1];
            c.g = e[po + 2];
            c.b = e[po + 3];
            c.has_rgb = (c.r | c.g | c.b) != 0;
          }
          if (c.type != 2)
            c.loop_ms = 0;
        } else
          mdj_pcpt_get(&c, e);
        if (!cut && !mdj_cue_is(&c, e, el, ext, linked ? mdj_be32(e + 0x18) : MDJ_NO_LINKS))
          C->odd++;
        int j = mdj_cues_twin(C, &c, taken);
        /* a PCO2 entry replaces PCOB's, but for the status, whichever file came first */
        if (j >= 0) {
          taken |= 1ull << j;
          if (ext) {
            uint8_t st = C->c[j].status;
            C->c[j] = c;
            C->c[j].status = st;
          } else if (c.status)
            C->c[j].status = c.status;
        } else if (C->n < MDJ_CUES_MAX) {
          taken |= 1ull << C->n;
          C->c[C->n++] = c;
          added++;
        } else
          C->lost++;
      }
      /* (one could not be read: it and all behind it) */
      if (k < cnt)
        C->odd += (int)(cnt - k);
      else if (entries.at < entries.end) {
        /* (bytes behind the entries that the count names) */
        if (linked && mdj_cues_dead(C, &entries, taken))
          C->over = 1;
        else
          C->odd++;
      }
    }
  }
  return added;
}

/* the colours of entries that have none: green for a hot cue and orange for a loop, as rekordbox 6 writes them by
 * itself, and red-orange for a memory cue, as a CDJ shows it */
#define MDJ_RGB_HOT    0x1a, 0xff, 0x00
#define MDJ_RGB_LOOP   0xff, 0x8c, 0x00
#define MDJ_RGB_MEM    0xff, 0x46, 0x32
#define MDJ_CCODE_HOT  0x16 /* (rekordbox's numbers of the first two) */
#define MDJ_CCODE_LOOP 0x24

/* a loop that begins by itself when the playhead comes to it */
static inline int mdj_cue_active(const mdj_cue_t *c) {
  return c->hot == 0 && c->type == 2 && c->status == 4;
}

static inline void mdj_cue_rgb(const mdj_cue_t *c, uint8_t *r, uint8_t *g, uint8_t *b) {
  if (c->has_rgb) {
    *r = c->r;
    *g = c->g;
    *b = c->b;
    return;
  }
  if (c->type == 2) {
    *r = 0xff;
    *g = 0x8c;
    *b = 0x00;
  } else if (c->hot) {
    *r = 0x1a;
    *g = 0xff;
    *b = 0x00;
  } else {
    *r = 0xff;
    *g = 0x46;
    *b = 0x32;
  }
}
#endif
