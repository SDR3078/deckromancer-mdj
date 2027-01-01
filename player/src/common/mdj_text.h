/* mdj_text.h — a text letter by letter, for the screens and for the lists.
 *
 * A name comes from the export as UTF-16 or ASCII and is kept as UTF-8, a title or an artist with its accents put to
 * their letters (mdj_library.h). It is read back here one letter at a time, each letter as the player draws it. The
 * drawing (mdj_draw.h) and the sort (mdj_library.h) both take their letters from mdj_text_letter: a list stands in the
 * order of what is seen on it. Which letters there are is said in gen/mkfonts.py, which makes the tables (mdj_fonts.h).
 *
 * No text needs to be good: a broken one is read to its end, never past it, with a '?' for what is no letter. FINDINGS
 * Addendum 104 */
#ifndef MDJ_TEXT_H
#define MDJ_TEXT_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "mdj_fonts.h"

#define MDJ_TEXT_NONE 0xFFFDu /* a code that is no letter (Unicode's own for it): drawn '?' */

/* ---- from the export's UTF-16 ---- */
/* half of a pair (a letter past U+FFFF takes two): the letter of c and the next half, and 2 more bytes of the text
 * used; a half alone, or two that are no pair, is no letter, and the next one is left as it is */
static inline uint32_t mdj_text_pair(uint32_t c, uint32_t next, int *i) {
  if (c >= 0xDC00 || next < 0xDC00 || next > 0xDFFF)
    return MDJ_TEXT_NONE;
  *i += 2;
  return 0x10000 + ((c - 0xD800) << 10) + (next - 0xDC00);
}

/* the letter c as UTF-8 at `to`, 4 bytes at most: how many it took */
__attribute__((noinline, unused)) static int mdj_text_put(char *to, uint32_t c) {
  static const uint8_t first[4] = {0, 0xC0, 0xE0, 0xF0};
  const int more = c < 0x80 ? 0 : c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
  to[0] = (char)(first[more] | c >> (6 * more));
  for (int i = 1; i <= more; i++)
    to[i] = (char)(0x80 | (c >> (6 * (more - i)) & 0x3F));
  return 1 + more;
}

/* ---- one letter ---- */
/* the code at the start of a text that has not ended. A byte that is not UTF-8 counts by itself, as Latin-1 has it:
 * none is read twice or passed over */
__attribute__((noinline, unused)) static uint32_t mdj_text_code(const char **sp) {
  const uint8_t *s = (const uint8_t *)*sp;
  const uint32_t first = s[0];
  const int more = first < 0xC0 ? 0 : first < 0xE0 ? 1 : first < 0xF0 ? 2 : 3;
  uint32_t c = first & (0x3Fu >> more);
  if (!more) {
    *sp += 1;
    return first;
  }
  for (int i = 1; i <= more; i++) {
    if ((s[i] & 0xC0) != 0x80) { /* (so is the text's end) */
      *sp += 1;
      return first;
    }
    c = c << 6 | (s[i] & 0x3F);
  }
  *sp += 1 + more;
  return c ? c : MDJ_TEXT_NONE;
}

/* the combining mark at s, U+0300 to U+036F; 0: something else stands there */
static inline uint32_t mdj_text_mark(const char *s) {
  const uint8_t *p = (const uint8_t *)s;
  if (p[0] == 0xCC && (p[1] & 0xC0) == 0x80)
    return 0x300 + (p[1] & 0x3Fu);
  if (p[0] == 0xCD && p[1] >= 0x80 && p[1] < 0xB0)
    return 0x340 + (p[1] & 0x3Fu);
  return 0;
}

/* the letter drawn for one the fonts do not have, where there is a good one: ASCII's quotes, dash and dot for the
 * printers' ones, the plain letter for a rarer Latin one with an accent (Vietnamese's, for one). Romanian's comma and
 * Turkish's cedilla have one drawing, Spleen's */
static inline uint32_t mdj_text_stand_in(uint32_t c) {
  static const struct {
    uint16_t first, last, drawn;
  } like[] = {
      {0x2010, 0x2014, '-'},  {0x2212, 0x2212, '-'}, /* dashes, the minus */
      {0x2018, 0x201A, '\''}, {0x2032, 0x2032, '\''}, {0x201C, 0x201E, '"'}, {0x2033, 0x2033, '"'},
      {0x2026, 0x2026, '.'},  {0x2116, 0x2116, 'N'}, /* the number sign of a Cyrillic keyboard */
      {0x018F, 0x018F, 'E'},  {0x0259, 0x0259, 'e'}, /* Azerbaijani's turned e */
  };

  /* (the fonts have it, or have nothing like it) */
  if (c < 0x0180 || (c >= 0x0386 && c < 0x1E00))
    return c;
  if (c >= 0x0218 && c <= 0x0219)
    return c - 0x0218 + 0x015E;
  if (c >= 0x021A && c <= 0x021B)
    return c - 0x021A + 0x0162;
  uint32_t plain = 0;
  if (c <= 0x024F)
    plain = font_rare[c - 0x0180];
  if (c >= 0x1E00 && c <= 0x1EFF)
    plain = font_rare[c - 0x1E00 + 0xD0];
  if (plain)
    return plain;
  for (unsigned i = 0; i < sizeof like / sizeof *like; i++)
    if (c >= like[i].first && c <= like[i].last)
      return like[i].drawn;
  return c;
}

/* letter c with a mark: the one letter the two are, or c alone where the fonts have no such letter. The table is in
 * order: searched by halves */
__attribute__((noinline, unused)) static uint32_t mdj_text_with(uint32_t c, uint32_t mark) {
  const uint32_t number = mark - 0x300 < sizeof font_marks ? font_marks[mark - 0x300] : 0;
  if (!number || c > 0x7FF)
    return c;
  const uint32_t apart = c | number << 11;
  const unsigned end = sizeof font_joined / sizeof *font_joined;
  unsigned low = 0, high = end;
  while (low < high) {
    const unsigned middle = (low + high) / 2;
    if (font_joined[middle].apart < apart)
      low = middle + 1;
    else
      high = middle;
  }
  return low < end && font_joined[low].apart == apart ? font_joined[low].letter : c;
}

/* mdj_text_letter for a letter that is not plain ASCII, or has a mark */
__attribute__((noinline, unused)) static uint32_t mdj_text_letter_(const char **sp) {
  /* (a mark with no letter before it) */
  while (mdj_text_mark(*sp))
    *sp += 2;
  if (!**sp)
    return 0;
  uint32_t c = mdj_text_stand_in(mdj_text_code(sp));
  for (uint32_t mark; (mark = mdj_text_mark(*sp)); *sp += 2)
    c = mdj_text_with(c, mark);
  return c;
}

/* the next letter of a text, as it is drawn; 0: the text has ended */
static inline uint32_t mdj_text_letter(const char **sp) {
  const uint8_t *s = (const uint8_t *)*sp;
  if (!s[0])
    return 0;
  if ((s[0] | s[1]) >= 0x80)
    return mdj_text_letter_(sp);
  *sp += 1; /* (plain ASCII, most of every text: nothing to look up) */
  return s[0];
}

/* A text with its accents put to their letters, in place: a Mac writes a file's name with each accent apart, and a list
 * that has such names beside others is dear to sort letter by letter. One letter is never longer than the two were. An
 * accent no letter here has stays where it is, and so does all else */
__attribute__((noinline, unused)) static void mdj_text_join(char *text) {
  const char *from = text;
  while (*from && !mdj_text_mark(from))
    from++;
  /* (almost every name) */
  if (!*from)
    return;
  char *to = text;
  from = text;
  while (*from) {
    const char *start = from;
    const uint32_t first = mdj_text_code(&from);
    uint32_t c = first;
    for (uint32_t mark; (mark = mdj_text_mark(from)); from += 2) {
      const uint32_t joined = mdj_text_with(c, mark);
      if (joined == c)
        break;
      c = joined;
    }
    if (c == first) {
      while (start < from)
        *to++ = *start++;
      continue;
    }
    *to++ = (char)(0xC0 | c >> 6); /* (every joined letter lies below U+0800: two bytes) */
    *to++ = (char)(0x80 | (c & 0x3F));
  }
  *to = 0;
}

/* the number of a letter's drawing in the two text fonts; '?''s for a letter they do not have */
static inline int mdj_text_glyph(uint32_t c) {
  if (c >= 0x20 && c < 0x7F)
    return (int)c - 0x20;
  for (unsigned r = 1; r < sizeof font_ranges / sizeof *font_ranges; r++)
    if (c >= font_ranges[r].first && c <= font_ranges[r].last)
      return (int)(font_ranges[r].at + (c - font_ranges[r].first));
  return '?' - 0x20;
}

/* how many letters a text has on the screen */
__attribute__((noinline, unused)) static int mdj_text_len(const char *s) {
  int n = 0;
  while (mdj_text_letter(&s))
    n++;
  return n;
}

/* ---- the order of names ---- */
/* Where a letter stands in a list. A capital stands with its small letter, a letter with an accent with its plain one,
 * and one that is written as two (ß, æ) as those two: the second one is handed out in *second. First come the signs,
 * figures and letters of ASCII in ASCII's order, then Greek and Cyrillic, each in its alphabet's order
 * (gen/mkfonts.py), then every letter the fonts do not have, by its code */
/* (of ASCII) */
static inline uint32_t mdj_text_small(uint32_t c) {
  return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static inline uint32_t mdj_text_place(uint32_t c, uint32_t *second) {
  if (c < 0x80)
    return mdj_text_small(c);
  const int glyph = mdj_text_glyph(c);
  if (glyph < FONT_ASCII)
    return 0x10000 + c;
  const uint32_t place = font_place[glyph - FONT_ASCII];
  if (place >> 11)
    *second = (uint8_t)font_second[(place >> 11) - 1];
  return place & 0x7FF;
}

/* the next place of a text: of the second letter still owed, else of its next letter; 0: the text has ended */
__attribute__((noinline, unused)) static uint32_t mdj_text_next_place(const char **sp, uint32_t *owed) {
  const uint32_t second = *owed;
  *owed = 0;
  if (second)
    return second;
  uint32_t c = (uint8_t)**sp;
  if (c >= 0x80) {
    c = mdj_text_letter_(sp);
    return c ? mdj_text_place(c, owed) : 0;
  }
  if (!c)
    return 0;
  *sp += 1; /* (ASCII, most of every name: with its plain letter, whatever marks it has) */
  while (mdj_text_mark(*sp))
    *sp += 2;
  return mdj_text_small(c);
}

/* is this one of a code's later bytes */
static inline int mdj_text_later(char c) {
  return ((uint8_t)c & 0xC0) == 0x80;
}

/* a place from which the letter is read whole that a later byte at n may belong to: the first byte of a code, at most
 * three before it. A later byte with none so near is a letter by itself, as mdj_text_code takes it. (So no name is read
 * over and over, however broken: one of later bytes alone would cost 82,000 instructions a comparison) */
static inline size_t mdj_text_start(const char *s, size_t n) {
  for (size_t back = 1; back <= 3 && back <= n; back++)
    if (!mdj_text_later(s[n - back]))
      return n - back;
  return n;
}

/* The same bytes are the same letters: how many bytes two texts have in common, up to the start of the letter they
 * differ in; a mark is a part of the letter before it */
static inline size_t mdj_text_same(const char *a, const char *b) {
  size_t n = 0;
  while (a[n] == b[n] && a[n])
    n++;
  /* (plain letters, or an end: nearly every name) */
  if ((uint8_t)(a[n] | b[n]) < 0x80)
    return n;
  for (;; n--) {
    if (mdj_text_later(a[n]) || mdj_text_later(b[n]))
      n = mdj_text_start(a, n);
    if (!n || (!mdj_text_mark(a + n) && !mdj_text_mark(b + n)))
      return n;
  }
}

/* two names, as a list has them: below 0, 0 or above it, as strcmp. Names that differ in capitals or accents alone are
 * the same here (0): the caller has a fixed order for those */
__attribute__((noinline, unused)) static int mdj_text_cmp(const char *a, const char *b) {
  uint32_t a_owed = 0, b_owed = 0;
  for (;;) {
    if (!a_owed && !b_owed) {
      const size_t same = mdj_text_same(a, b);
      a += same;
      b += same;
    }
    const uint32_t x = mdj_text_next_place(&a, &a_owed);
    const uint32_t y = mdj_text_next_place(&b, &b_owed);
    if (x != y)
      return x < y ? -1 : 1;
    if (!x)
      return 0;
  }
}

/* the place of a name's first letter: names with the same one stand under one letter of the list (SHIFT with BROWSE
 * goes from letter to letter) */
static inline uint32_t mdj_text_first(const char *s) {
  uint32_t second = 0;
  return mdj_text_next_place(&s, &second);
}

/* ---- small things ---- */
/* a text into a field of size bytes; one that is too long ends after a whole letter */
__attribute__((noinline, unused)) static void mdj_text_copy(char *to, size_t size, const char *from) {
  size_t n = strlen(from);
  if (n >= size) {
    n = size - 1;
    while (n && ((uint8_t)from[n] & 0xC0) == 0x80)
      n--;
  }
  memcpy(to, from, n);
  to[n] = 0;
}

/* a BPM (times 100) as every screen shows it; own: the track's own. A track without one has no number there: a CDJ
 * measures one then, this player does not, as its analysis comes from rekordbox alone. A track that has one shows a
 * number at any tempo: 0.00 at -100 % */
__attribute__((noinline, unused)) static void mdj_text_bpm(char *s, size_t size, uint32_t own, uint32_t bpm100) {
  if (own)
    snprintf(s, size, "%u.%02u", bpm100 / 100, bpm100 % 100);
  else
    snprintf(s, size, "---.--");
}
#endif
