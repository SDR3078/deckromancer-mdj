/* mdj_anlz_write.h — the cue points written back into rekordbox's analysis files on the stick, as a CDJ does it, so
 * that rekordbox and a CDJ find them there.
 *
 * Fresh cue tags take the place of the file's own. Every other tag stays as it is. In the file's head the length is put
 * right, and the word @0x0c, which is 1 in a file that rekordbox wrote, becomes 0, as a CDJ leaves it (what it says is
 * not known). The tags (what is in them: mdj_cues.h):
 *   .DAT   PCOB with the hot cues A to C, PCOB with the memory points
 *   .EXT   PCOB with the hot cues D to H, PCOB without entries, PCO2 with all hot cues, PCO2 with the memory points
 * An entry that the file has stays as it is, byte for byte, and each file keeps its own order. Only the links of the
 * .DAT's memory points are made anew, and hot cues D to H go from the .DAT to the .EXT: up to release A64 this player
 * had them in the .DAT, where a CDJ does not find them. (Without an .EXT they stay there.) A new hot cue is written as
 * rekordbox writes it, with its colour, and a new memory point as a CDJ does. Both stand where a CDJ puts them: a hot
 * cue by its letter, a memory point before the others in the .DAT and by its time in the .EXT (DECISIONS W73, W75).
 *
 * They are the DJ's own files, so nothing is written on a guess:
 *   - Only a file that is understood to its last byte is rewritten (mdj_anlz_whole_from), and only when the list gives
 *     back all that it held (lost and odd in mdj_cues_t, mdj_anlz_changes). The loader asks that.
 *   - Only the file that the track was loaded from, or that was written last. A fingerprint tells it, for another stick
 *     may be in by now (mdj_anlz_open_for_write).
 *   - The rewrite goes into a temp file, is fsync'd and then renamed over the old file (mdj_replace in mdj_fsync.h).
 *     The .DAT's and the .EXT's are both written before either is renamed (mdj_anlz_write_pair). They lie in MDJ/ on
 *     the stick, so a write that a power loss cuts off leaves nothing in rekordbox's folders.
 * app_save.h decides when that is, and makes the stick writable for it. FINDINGS Addenda 58 §1.2 and 109 */
#ifndef MDJ_ANLZ_WRITE_H
#define MDJ_ANLZ_WRITE_H
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include "mdj_cues.h"
#include "../common/mdj_fsync.h"

/* ---- the file that is rewritten ----
 * n bytes of it: in memory, or in an open file, which is read piece by piece. A save's are in the file: the .EXT of a
 * track of 3 hours has 5 MB, for which there is no room beside all that plays (SAFETY D4) */
typedef struct {
  const uint8_t *mem;
  FILE *f;
  uint64_t n;
} mdj_anlz_from_t;

static inline int mdj_anlz_tags(mdj_walk_t *w, const mdj_anlz_from_t *from) {
  return from->mem ? mdj_walk_tags(w, from->mem, from->n) : mdj_walk_file_tags(w, from->f, from->n);
}

/* ---- the fresh cue tags ---- */
/* a list's points, in three kinds */
enum { MDJ_CUES_MEM = 1, MDJ_CUES_A_C = 2, MDJ_CUES_D_H = 4 };

static inline int mdj_cue_kind(const mdj_cue_t *c) {
  return !c->hot ? MDJ_CUES_MEM : c->hot <= 3 ? MDJ_CUES_A_C : MDJ_CUES_D_H;
}

/* the cue tags of each file, in their order: a PCO2 (`ext`) or a PCOB, for hot cues (`hot`) or memory points; the kinds
 * of points that it has; and the kind that a save moves, out of it or into it */
typedef struct {
  uint8_t ext, hot, has, moves;
} mdj_cue_tags_t;

/* (alone: the track has no .EXT. Its points: the .EXT is let be, and the .DAT gets what it lacks without it: the memory
 * points as a CDJ reads them, and the hot cues that the .EXT has newer. The .EXT less: only for mdj_anlz_changes,
 * beside a .DAT that a CDJ refuses, see MDJ_REFUSED) */
enum { MDJ_FILE_DAT, MDJ_FILE_EXT, MDJ_FILE_DAT_ALONE, MDJ_FILE_DAT_POINTS, MDJ_FILE_EXT_LESS };

static const mdj_cue_tags_t MDJ_CUE_TAGS[5][4] = {
    [MDJ_FILE_DAT] = {{0, 1, MDJ_CUES_A_C, MDJ_CUES_D_H}, {0, 0, MDJ_CUES_MEM, 0}},
    [MDJ_FILE_EXT] = {{0, 1, MDJ_CUES_D_H, MDJ_CUES_D_H},
                      {0, 0, 0, 0},
                      {1, 1, MDJ_CUES_A_C | MDJ_CUES_D_H, 0},
                      {1, 0, MDJ_CUES_MEM, 0}},
    [MDJ_FILE_DAT_ALONE] = {{0, 1, MDJ_CUES_A_C | MDJ_CUES_D_H, 0}, {0, 0, MDJ_CUES_MEM, 0}},
    [MDJ_FILE_DAT_POINTS] = {{0, 1, MDJ_CUES_A_C, MDJ_CUES_D_H}, {0, 0, MDJ_CUES_MEM, 0}},
    [MDJ_FILE_EXT_LESS] = {{0, 1, MDJ_CUES_D_H, MDJ_CUES_D_H},
                           {0, 0, 0, 0},
                           {1, 1, MDJ_CUES_A_C | MDJ_CUES_D_H, MDJ_CUES_A_C | MDJ_CUES_D_H},
                           {1, 0, MDJ_CUES_MEM, MDJ_CUES_MEM}},
};

/* what a save would put right in a file (mdj_cue_tag_own). Lists that this player left so up to release A64: memory
 * points in the .DAT without links, or saved over by a CDJ; and hot cues D to H, which are in the .DAT, or are not in
 * the .EXT's PCOB. And beside a .DAT that a CDJ refuses (MDJ_REFUSED): in the .DAT the hot cues that the .EXT has
 * newer, and in the .EXT the points that it lacks.
 *
 * A CDJ that is started afresh refuses a .DAT that it has saved over, for the zeros behind the list; it shows none of
 * its points, and writes nothing into it. So a hot cue that the DJ stores or deletes there changes the .EXT alone
 * (FINDINGS Addendum 109). One that he stored is the newer one of its letter. And if he deleted it again, the .EXT has
 * none of that letter, and the .DAT's own is the one that he had before, and that the CDJ did not show him: it stays,
 * and comes into the .EXT again. So does a memory point that the .EXT lacks: he deleted it here, and the stick was
 * pulled between the two files.
 * (A .DAT counts as such a one when a list in it is longer than its count: mdj_cues_t's over. A CDJ that has saved and
 * deleted in one session leaves such a list without zeros, and takes it. Then the two files say the same) */
enum { MDJ_OLD_POINTS = 2, MDJ_OLD_D_H = 4, MDJ_OLD_HOT = 8, MDJ_REFUSED = 16 };

/* which file the .DAT (is_ext 0) or the .EXT is. dat: what mdj_anlz_changes has said of the .DAT, where the .EXT is to
 * be asked; else 0 */
static inline int mdj_file_which(int is_ext, int has_ext, int dat) {
  if (is_ext)
    return dat & MDJ_REFUSED ? MDJ_FILE_EXT_LESS : MDJ_FILE_EXT;
  return has_ext ? MDJ_FILE_DAT : MDJ_FILE_DAT_ALONE;
}

/* one of them, as it is made */
typedef struct {
  const mdj_cue_t *c; /* the list, and how many it has */
  int nc;
  mdj_cue_tags_t is;
  int refused;     /* it is one of a .DAT that a CDJ refuses (MDJ_REFUSED), and there is an .EXT */
  int old;         /* MDJ_OLD_*: what is due in it */
  uint64_t taken;  /* a bit for each point of the list that has its entry */
  uint32_t n, len; /* how many entries there are; how long the tag is */
  uint8_t b[20 + MDJ_CUES_MAX * MDJ_PCP2_MAX]; /* (as many as a list holds, each with the longest comment) */
} mdj_cue_tag_t;

_Static_assert(sizeof(((mdj_cue_tag_t *)0)->b) >= 24 + MDJ_CUES_MAX * MDJ_PCPT_LEN, "room for a PCOB too");
_Static_assert(MDJ_CUES_MAX <= 64, "a bit for each");

/* does the tag lack point j of the list, which it is to have? */
static inline int mdj_cue_tag_wants(const mdj_cue_tag_t *T, int j) {
  return !(T->taken >> j & 1) && (T->is.has & mdj_cue_kind(&T->c[j]));
}

/* An entry of the file. 1: the list still has its point, and the entry stays as it is; or the point moves to the other
 * file, where its new entry is the same, byte for byte. 0: neither */
static inline int mdj_cue_tag_keep(mdj_cue_tag_t *T, const uint8_t *e, uint32_t el) {
  int j = 0;
  while (j < T->nc && ((T->taken >> j & 1) || !mdj_cue_is(&T->c[j], e, el, T->is.ext, mdj_be32(e + 0x18))))
    j++;
  if (j == T->nc)
    return 0;
  const int kind = mdj_cue_kind(&T->c[j]);
  T->taken |= 1ull << j;
  if (!(T->is.has & kind)) {
    uint8_t x[MDJ_PCPT_LEN];
    mdj_pcpt_put(x, &T->c[j], 0, MDJ_NO_LINKS);
    mdj_pcpt_who(x, e);
    if (!(T->is.moves & kind) || memcmp(x, e, sizeof x))
      return 0;
    T->old |= MDJ_OLD_D_H;
    return 1;
  }
  memcpy(T->b + T->len, e, el);
  T->len += el;
  T->n++;
  return 1;
}

/* a hot cue of the .DAT's list: does the .EXT have its letter at another place, and is that the newer one
 * (MDJ_REFUSED)?
 */
static inline int mdj_cue_tag_newer(mdj_cue_tag_t *T, const uint8_t *e) {
  mdj_cue_t was;
  mdj_pcpt_get(&was, e);
  int j = 0;
  while (j < T->nc && (!was.hot || T->c[j].hot != was.hot ||
                       (T->c[j].type == was.type && T->c[j].time_ms == was.time_ms && T->c[j].loop_ms == was.loop_ms)))
    j++;
  if (!T->refused || !T->is.hot || j == T->nc)
    return 0;
  T->old |= MDJ_OLD_HOT;
  return 1;
}

/* a new entry, for a point that the file does not have, where a CDJ puts it: a hot cue by its letter, as rekordbox
 * writes it; a memory point as a CDJ writes it, in the .DAT before the others and in the .EXT by its time. (A CDJ's
 * entry has no place for a comment or a colour) */
static inline void mdj_cue_tag_add(mdj_cue_tag_t *T, const mdj_cue_t *c) {
  uint8_t e[MDJ_PCP2_MAX];
  const int ext = T->is.ext, hot = T->is.hot;
  const int cdj = !hot && !(ext && (c->comment[0] || c->color_code || c->has_rgb));
  const uint32_t el = ext ? mdj_pcp2_put(e, c, cdj) : mdj_pcpt_put(e, c, cdj, MDJ_NO_LINKS);
  const uint32_t field = hot ? 0x0c : 0x14;
  uint32_t at = ext ? 20 : 24;
  while ((hot || ext) && at < T->len && mdj_be32(T->b + at + field) <= mdj_be32(e + field))
    at += mdj_be32(T->b + at + 8);
  memmove(T->b + at + el, T->b + at, T->len - at);
  memcpy(T->b + at, e, el);
  T->len += el;
  T->n++;
}

/* The entries that the file `from` has for points of the list, in its order, also those behind the count of a tag
 * (mdj_cues_dead). 1; 0: the file could not be read to its end.
 * as_is: nothing is to be written, only a change to be found (mdj_anlz_changes). In the PCOBs a save links the memory
 * points, brings back those that a CDJ has saved over, moves the hot cues D to H from one file to the other, and gives
 * a .DAT that a CDJ refuses the .EXT's hot cues. That is meant to be, and is no change: 2, T->b is the file's own tag,
 * and T->old says what of it is due. Any other change of a list is one */
__attribute__((noinline, unused)) static int mdj_cue_tag_own(mdj_cue_tag_t *T, const mdj_anlz_from_t *from, int as_is) {
  const uint32_t head = T->is.ext ? 20 : 24;
  uint8_t e[MDJ_PCP2_MAX];
  uint32_t points = 0;
  mdj_walk_t tags;
  mdj_part_t tag;
  for (int j = 0; j < T->nc; j++)
    points += mdj_cue_tag_wants(T, j);
  if (!mdj_anlz_tags(&tags, from))
    return 0;
  while (T->nc && mdj_walk_next(&tags, &tag)) {
    if (memcmp(tag.p, T->is.ext ? "PCO2" : "PCOB", 4) || tag.head < head || !mdj_walk_read(&tags, tag.at, e, head) ||
        mdj_be32(e + 0x0c) != (uint32_t)T->is.hot)
      continue;
    /* (a PCOB's: only of one they are asked, below) */
    const uint32_t count = mdj_be16(e + 0x12), last = T->is.ext ? 0 : mdj_be32(e + 0x14);
    uint32_t known = 0; /* (of those that it names) */
    mdj_walk_t entries;
    mdj_part_t entry;
    if (from->f)
      mdj_walk_file_entries(&entries, &tags, &tag, tag.head, 0x2c);
    else
      mdj_walk_entries(&entries, &tag, tag.head, 0x2c);
    for (uint32_t i = 0; mdj_walk_next(&entries, &entry); i++)
      if (entry.len <= sizeof e && mdj_walk_read(&entries, entry.at, e, (size_t)entry.len) &&
          (mdj_cue_tag_keep(T, e, (uint32_t)entry.len) || mdj_cue_tag_newer(T, e)))
        known += i < count;
    if (entries.failed)
      return 0;
    /* (points come into the lists of a .DAT that a CDJ refuses, and into the .EXT's of the hot cues; into its PCO2 only
     * if that has nothing but entries of the list) */
    const int come = T->is.moves & T->is.has;
    if (as_is && tag.len <= sizeof T->b &&
        (T->is.ext ? come && T->len == tag.len : known == count && (T->n == points || T->refused || come))) {
      if (T->n != points)
        T->old |= come && !T->is.ext ? MDJ_OLD_D_H : MDJ_OLD_HOT;
      if (!T->is.hot && !T->is.ext)
        T->old =
            tag.len > head + (uint64_t)count * MDJ_PCPT_LEN || (count && last == MDJ_NO_LINKS) ? MDJ_OLD_POINTS : 0;
      T->len = (uint32_t)tag.len;
      return mdj_walk_read(&tags, tag.at, T->b, T->len) ? 2 : 0;
    }
  }
  return !tags.failed;
}

/* the whole tag, T->len bytes at T->b: 1, or 2 as mdj_cue_tag_own says. 0: the file could not be read to its end */
static inline int mdj_cue_tag_make(mdj_cue_tag_t *T, const mdj_anlz_from_t *from, int as_is) {
  const uint32_t head = T->len = T->is.ext ? 20 : 24;
  T->taken = 0;
  T->n = 0;
  T->old = 0;
  const int own = mdj_cue_tag_own(T, from, as_is);
  if (own != 1)
    return own;
  for (int j = 0; j < T->nc; j++)
    if (mdj_cue_tag_wants(T, j))
      mdj_cue_tag_add(T, &T->c[j]);
  memset(T->b, 0, head);
  memcpy(T->b, T->is.ext ? "PCO2" : "PCOB", 4);
  mdj_put_be32(T->b + 4, head);
  mdj_put_be32(T->b + 8, T->len);
  mdj_put_be32(T->b + 0x0c, (uint32_t)T->is.hot);
  mdj_put_be16(T->b + (T->is.ext ? 0x10 : 0x12), T->n);
  if (T->is.ext)
    return 1;
  mdj_put_be32(T->b + 0x14, T->is.hot ? MDJ_NO_LINKS : T->n - 1);
  for (uint32_t i = 0; !T->is.hot && i < T->n; i++)
    mdj_put_be32(T->b + head + MDJ_PCPT_LEN * i + 0x18, mdj_pcpt_links(i, T->n));
  return 1;
}

/* do the file's tags fill it, from its head to its last byte? Only such a file is rewritten. The copy stops at a tag
 * that does not fit, and would drop it and every one behind it. 1: they do. 0: not. -1: it could not be read to its
 * end */
__attribute__((noinline, unused)) static int mdj_anlz_whole_from(const mdj_anlz_from_t *from) {
  mdj_walk_t tags;
  mdj_part_t t;
  const int any = mdj_anlz_tags(&tags, from) && tags.at >= 16;
  while (any && mdj_walk_next(&tags, &t)) {
  }
  if (tags.failed)
    return -1;
  return any && tags.at == tags.end;
}

__attribute__((noinline, unused)) static int mdj_anlz_whole(const uint8_t *d, uint64_t n) {
  return mdj_anlz_whole_from(&(mdj_anlz_from_t){d, 0, n});
}

/* a file's fingerprint: its length in the upper half, FNV-1a over its bytes in the lower. 0 stands for none: no file
 * with a byte in it has that */
static inline uint64_t mdj_anlz_fp_of(uint64_t n, uint32_t hash) {
  return (n << 32) | hash;
}

__attribute__((noinline, unused)) static uint64_t mdj_anlz_fp(const uint8_t *d, uint64_t n) {
  return mdj_anlz_fp_of(n, mdj_fnv(MDJ_FNV0, d, n));
}

/* ---- the rewrite: the file with fresh cue tags in place of its own ----
 * It is never whole in memory, where that of a long track would stand beside the file it comes from. Its bytes go piece
 * by piece to where they are wanted: mdj_anlz_changes only compares them, mdj_anlz_stage_cues writes them to a file.
 * FINDINGS Addendum 102 §1 */
typedef struct {
  uint8_t *mem;       /* into memory (the tests') */
  FILE *f;            /* or into a file: */
  int err;            /* the errno of its first write that failed */
  uint32_t hash;      /* and FNV-1a over what was written, for the new fingerprint */
  const uint8_t *was; /* or against the file it comes from, `len` bytes: */
  uint64_t len;
  int differs; /* 1: a byte that the file has is another one in the rewrite */
  int old;     /* MDJ_OLD_*: the lists that a save would put right */
  uint64_t at; /* how many bytes have come so far */
} mdj_anlz_to_t;

__attribute__((noinline, unused)) static void mdj_anlz_put(mdj_anlz_to_t *to, const uint8_t *p, uint64_t n) {
  if (to->mem)
    memcpy(to->mem + to->at, p, (size_t)n);
  if (to->f && !to->err) {
    errno = 0;
    if (fwrite(p, 1, (size_t)n, to->f) != n)
      to->err = errno ? errno : EIO;
    to->hash = mdj_fnv(to->hash, p, n);
  }
  if (to->was && to->at < to->len) {
    uint64_t left = to->len - to->at;
    if (memcmp(to->was + to->at, p, (size_t)(n < left ? n : left)))
      to->differs = 1;
  }
  to->at += n;
}

/* the same for `len` bytes of the file that is rewritten, from its byte `at` on. Where they cannot be read the walk w
 * has failed, and the rewrite with it */
__attribute__((noinline, unused)) static void mdj_anlz_copy(mdj_anlz_to_t *to, mdj_walk_t *w, uint64_t at,
                                                            uint64_t len) {
  const int counted = !to->mem && !to->f && !to->was; /* (only its length is asked for) */
  if (w->mem)
    mdj_anlz_put(to, w->mem + at, len);
  if (w->mem)
    return;
  uint8_t b[4096];
  for (uint64_t end = at + len; at < end;) {
    const size_t k = end - at < sizeof b ? (size_t)(end - at) : sizeof b;
    if (!counted && !mdj_walk_read(w, at, b, k))
      return;
    mdj_anlz_put(to, b, k);
    at += k;
  }
}

/* the fresh cue tags of this one of the files (`which`: MDJ_FILE_DAT ...). 1, or 0: the file could not be read to its
 * end */
static inline int mdj_anlz_put_cues(mdj_anlz_to_t *to, const mdj_anlz_from_t *from, const mdj_cues_t *C, int which) {
  mdj_cue_tag_t T;
  const int ext = which == MDJ_FILE_EXT || which == MDJ_FILE_EXT_LESS;
  T.c = C->c;
  T.refused = !ext && which != MDJ_FILE_DAT_ALONE && C->over;
  if (T.refused)
    to->old |= MDJ_REFUSED;
  uint64_t in_pcob = 0;
  for (int k = 0; k < (ext ? 4 : 2); k++) {
    T.is = MDJ_CUE_TAGS[which][k];
    T.nc = T.is.has ? C->n : 0;
    int made = mdj_cue_tag_make(&T, from, to->was || (which == MDJ_FILE_DAT_POINTS && T.is.hot));
    if (made && !to->was && which == MDJ_FILE_DAT_POINTS && (T.old & MDJ_OLD_HOT)) {
      /* (the hot cues stay as they stand, but for those that the .EXT has newer. D to H stay in the .DAT if they are
       * there) */
      if (T.old & MDJ_OLD_D_H)
        T.is = MDJ_CUE_TAGS[MDJ_FILE_DAT_ALONE][k];
      made = mdj_cue_tag_make(&T, from, 0);
    }
    if (!made)
      return 0;
    /* (the .EXT less: what comes back into its PCO2 is the .DAT's, and none that stands in its own PCOB) */
    if (T.is.hot && (in_pcob & ~T.taken))
      to->differs = 1;
    in_pcob |= T.taken;
    to->old |= T.old;
    mdj_anlz_put(to, T.b, T.len);
  }
  return 1;
}

/* the file `from`, which is whole, with the list C: its own cue tags out, the fresh ones where the first of them stood
 * (or at the end), every other tag as it is, and `total` as the length in its head. How many bytes that was; 0: the
 * file could not be read to its end */
__attribute__((noinline, unused)) static uint64_t mdj_anlz_rewrite(mdj_anlz_to_t *to, const mdj_anlz_from_t *from,
                                                                   const mdj_cues_t *C, int which, uint64_t total) {
  mdj_walk_t tags;
  mdj_part_t t;
  if (!mdj_anlz_tags(&tags, from))
    return 0;
  const uint64_t first = tags.at;
  uint8_t word[4];
  to->at = 0;
  mdj_anlz_copy(to, &tags, 0, 8);
  mdj_put_be32(word, (uint32_t)total);
  mdj_anlz_put(to, word, 4);
  if (!to->was && which != MDJ_FILE_DAT_POINTS) { /* (the word @0x0c: it stays the .EXT's, if that is let be) */
    mdj_put_be32(word, 0);
    mdj_anlz_put(to, word, 4);
  }
  mdj_anlz_copy(to, &tags, to->at, first - to->at);
  int placed = 0;
  while (mdj_walk_next(&tags, &t)) {
    if (memcmp(t.p, "PCOB", 4) && memcmp(t.p, "PCO2", 4)) {
      mdj_anlz_copy(to, &tags, t.at, t.len);
      continue;
    }
    if (!placed && !mdj_anlz_put_cues(to, from, C, which))
      return 0;
    placed = 1;
    tags.pos = UINT64_MAX; /* (one file for both walks) */
  }
  if (tags.failed || (!placed && !mdj_anlz_put_cues(to, from, C, which)))
    return 0;
  return to->at;
}

/* how long that rewrite is */
static inline uint64_t mdj_anlz_rewrite_len(const mdj_anlz_from_t *from, const mdj_cues_t *C, int which) {
  mdj_anlz_to_t to;
  memset(&to, 0, sizeof to);
  return mdj_anlz_rewrite(&to, from, C, which, 0);
}

/* would the rewrite of the file of n bytes at d take anything from it, or change a byte of it? 1, or 0. It may add: a
 * file without cue tags gets an empty run of them at its end. And what is meant to change is let be: the length and the
 * word behind it in the head, and the PCOBs (mdj_cue_tag_own). MDJ_OLD_*, one or more: not, and there are such lists;
 * and MDJ_REFUSED, with which the .EXT is asked for less (mdj_file_which) */
static inline int mdj_anlz_changes(const uint8_t *d, uint64_t n, const mdj_cues_t *C, int which) {
  mdj_anlz_to_t to;
  memset(&to, 0, sizeof to);
  to.was = d;
  to.len = n;
  const int less = mdj_anlz_rewrite(&to, &(mdj_anlz_from_t){d, 0, n}, C, which, n) < n;
  return less || to.differs ? 1 : to.old;
}

/* the longest .EXT that is written without a key: that of about a quarter of an hour of music */
#define MDJ_HEAL_EXT (400u << 10)

/* which of its old lists does the player put right by itself as a track is loaded (DECISIONS W74)? MDJ_OLD_*, or 0.
 * old: what mdj_anlz_changes said of the .DAT and of the .EXT, which has ext_n bytes. MDJ_OLD_POINTS alone: the .DAT is
 * enough for it. Hot cues D to H only if they stand in the .DAT and the .EXT lacks them: that is what this player did,
 * and in no other case is anything written into the DJ's files unasked. It takes both files, so an .EXT of megabytes is
 * left to his next save: it would keep the stick busy for seconds. And if such an .EXT lacks a hot cue, the .DAT is let
 * be too: put right alone it would no longer be one that a CDJ refuses, and the two files would contradict each other
 */
static inline int mdj_anlz_heals(const int old[2], uint64_t ext_n) {
  const int points = old[0] & MDJ_OLD_POINTS, lacks = old[1] & MDJ_OLD_HOT;
  if (ext_n > MDJ_HEAL_EXT)
    return lacks ? 0 : points;
  return points | lacks | (old[0] & old[1] & MDJ_OLD_D_H);
}

/* one of the track's two analysis files: its path ("": there is none, and it is never written), and which file a write
 * takes for it, by the fingerprint. fp: the one that the track was loaded from, or that the player wrote last. alt: the
 * one before that, as long as the new one is not known to be on the stick, for then the stick can hold either (an fsync
 * failed, or the remount to read-only). 0: none */
typedef struct {
  char path[512];
  uint64_t fp, alt;
} mdj_anlz_file_t;

/* the fingerprint of the open file f, n bytes long, in *fp: 1; 0 when a read of it failed */
static inline int mdj_anlz_fp_file(FILE *f, uint64_t n, uint64_t *fp) {
  uint8_t b[4096];
  uint32_t h = MDJ_FNV0;
  if (!mdj_file_at(f, 0))
    return 0;
  for (uint64_t left = n; left;) {
    const size_t k = left < sizeof b ? (size_t)left : sizeof b;
    if (fread(b, 1, k, f) != k)
      return 0;
    h = mdj_fnv(h, b, k);
    left -= k;
  }
  *fp = mdj_anlz_fp_of(n, h);
  return 1;
}

/* opens an analysis file to write it back, and reads it once for its fingerprint:
 *    0   it is in *from, which mdj_anlz_close_from closes, and its fingerprint in *is
 *    1   there is no such file, and none was asked for by a fingerprint
 *   -1   it cannot be read
 *   -2   it is not the file that fp or alt names, or that one is gone: another stick is in, and nothing may be written
 * With fp and alt 0 any file will do. A fingerprint has the length in it, so a longer file is another one, and is not
 * read to find that out. The file is read a second time as it is rewritten; it is never held whole.
 * FINDINGS Addendum 58 §1.2 */
static inline int mdj_anlz_open_for_write(const char *path, uint64_t fp, uint64_t alt, mdj_anlz_from_t *from,
                                          uint64_t *is) {
  memset(from, 0, sizeof *from);
  const int named = fp || alt;
  uint64_t max = MDJ_EXT_MAX;
  if (named)
    max = (fp >> 32) > (alt >> 32) ? fp >> 32 : alt >> 32;
  FILE *f = mdj_fopen(path, "rb");
  if (!f)
    return errno != ENOENT && errno != ENOTDIR ? -1 : named ? -2 : 1;
  uint64_t n = 0;
  int r = 0;
  errno = 0;
  if (!mdj_file_len(f, &n))
    r = errno == EFBIG && named ? -2 : -1;
  else if (n > max)
    r = named ? -2 : -1;
  else if (!n || !mdj_anlz_fp_file(f, n, is))
    r = -1;
  else if (named && *is != fp && (!alt || *is != alt))
    r = -2;
  if (r) {
    fclose(f);
    return r;
  }
  from->f = f;
  from->n = n;
  return 0;
}

static inline void mdj_anlz_close_from(mdj_anlz_from_t *from) {
  if (from->f)
    fclose(from->f);
  memset(from, 0, sizeof *from);
}

/* the name of the temp file for `path`: mdj_cues_dat.tmp or mdj_cues_ext.tmp in tmpdir. One for each, as both are
 * written before either is renamed. The player's tmpdir is MDJ/ on the stick, and the next write takes over one that a
 * power loss left there. tmpdir 0: <path>.tmp */
static inline void mdj_anlz_tmp(char *tmp, size_t cap, const char *path, const char *tmpdir, int is_ext) {
  if (tmpdir)
    snprintf(tmp, cap, "%s/mdj_cues_%s.tmp", tmpdir, is_ext ? "ext" : "dat");
  else
    snprintf(tmp, cap, "%s.tmp", path);
}

/* the rewrite with the list C, written to `tmp` and fsync'd, not renamed:
 *    0   done, *fp is the new file's fingerprint
 *   -1   it failed, and the temp file is removed again. errno says why: ENOSPC on a full stick, EIO when the file that
 *        is rewritten could not be read to its end, EACCES when `tmp` is a device, which is left as it is
 *        (mdj_tmp_open)
 *   -3   the file is not whole */
static inline int mdj_anlz_stage_cues(const char *tmp, const mdj_anlz_from_t *from, const mdj_cues_t *C, int which,
                                      uint64_t *fp) {
  errno = 0;
  const int whole = mdj_anlz_whole_from(from);
  if (!whole)
    return -3;
  const uint64_t len = whole > 0 ? mdj_anlz_rewrite_len(from, C, which) : 0;
  if (!len) { /* (that could not be read) */
    if (!errno)
      errno = EIO;
    return -1;
  }
  mdj_anlz_to_t to;
  memset(&to, 0, sizeof to);
  to.hash = MDJ_FNV0;
  to.f = mdj_tmp_open(tmp, "wb");
  if (!to.f)
    return -1;
  const uint64_t put = mdj_anlz_rewrite(&to, from, C, which, len);
  if (!to.err && put != len)
    to.err = EIO;
  int e = to.err;
  if (fflush(to.f) != 0 && !e)
    e = errno ? errno : EIO;
  /* (looked at: the rename needs the bytes on the stick) */
  if (!e && fsync(fileno(to.f)) != 0)
    e = errno ? errno : EIO;
  if (fclose(to.f) != 0 && !e)
    e = errno ? errno : EIO;
  *fp = mdj_anlz_fp_of(len, to.hash);
  if (!e)
    return 0;
  mdj_remove_synced(tmp);
  errno = e;
  return -1;
}

/* The list C written back into the two files: F[0], the .DAT, and F[1], the .EXT. from[k] is each one as it was opened
 * for that, with the fingerprint was[k]; from[k].n 0: this one is not to be written. If that is an .EXT that the track
 * has, the .DAT gets what it lacks without it (MDJ_FILE_DAT_POINTS).
 *
 * Both rewrites are first written to temp files in tmpdir and fsync'd. Only then is either renamed, so a write that
 * fails leaves both files as they were. On a full stick it is the .EXT's that does not fit, and a new .DAT would stand
 * beside an old .EXT. Only a stick that is pulled between the two renames can still part them. The .EXT's goes first:
 * it has every point, and so nothing is lost then, and old lists that were being put right are so at the next load.
 * The old files are closed before the first rename. One that is replaced while it is open keeps its place on the stick,
 * and the kernel does not make the stick read-only again until it is closed.
 * An .EXT that is replaced, but not known to be on the stick (1), does not stop the .DAT: the pair stays whole, and the
 * .DAT's fsync of MDJ/ writes the .EXT's part there too. MDJ/ itself must be on the stick for that (app_mdj_dir in
 * app_save.h).
 *
 * res[k]:   0   written
 *           1   written, but not known to be on the stick; *err says why
 *           2   not to be written
 *          -1   it failed; *err says why (0: not known)
 *          -3   the file is not whole
 *          -4   not written, for the other one could not be
 * F[k].fp is then the written file's, and F[k].alt keeps the old one while res[k] is 1. Returns 0 when all that was to
 * be written is written, else -1. FINDINGS Addendum 58 §1.2 */
static inline int mdj_anlz_write_pair(mdj_anlz_file_t F[2], mdj_anlz_from_t from[2], const uint64_t was[2],
                                      const mdj_cues_t *C, const char *tmpdir, int res[2], int *err) {
  char tmp[2][600];
  uint64_t nf[2] = {0, 0};
  int bad = 0;
  *err = 0;
  for (int k = 0; k < 2; k++) {
    res[k] = from[k].n ? -4 : 2;
    if (!from[k].n || bad)
      continue;
    mdj_anlz_tmp(tmp[k], sizeof tmp[k], F[k].path, tmpdir, k);
    const int which = F[1].path[0] && !from[1].n ? MDJ_FILE_DAT_POINTS : mdj_file_which(k, from[1].n != 0, 0);
    res[k] = mdj_anlz_stage_cues(tmp[k], &from[k], C, which, &nf[k]);
    if (res[k]) {
      *err = res[k] == -1 ? errno : 0;
      bad = 1;
    }
  }
  for (int k = 0; k < 2; k++)
    mdj_anlz_close_from(&from[k]);
  for (int k = 1; k >= 0; k--) {
    if (res[k])
      continue;
    /* (its temp file is there, but the other one's is not) */
    if (bad) {
      mdj_remove_synced(tmp[k]);
      res[k] = -4;
      continue;
    }
    int r = mdj_replace(tmp[k], F[k].path);
    /* (the .EXT's failed: then the .DAT's temp file goes too) */
    if (r < 0) {
      *err = errno;
      bad = 1;
      res[k] = -1;
      continue;
    }
    if (r && !*err)
      *err = errno ? errno : EIO;
    F[k].fp = nf[k];
    F[k].alt = r ? was[k] : 0;
    res[k] = r;
  }
  return bad ? -1 : 0;
}

/* a write that the stick may not hold after all, for the remount to read-only failed: the next write takes the file
 * that it replaced too */
static inline void mdj_anlz_unsure(mdj_anlz_file_t *F, uint64_t was) {
  F->alt = was;
}

#endif
