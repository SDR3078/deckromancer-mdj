/* mdj_keyval.h — a file of key=value lines that a person may have changed: read line by line, its numbers taken and
 * written by a table.
 *
 * A program keeps its settings in a struct of its own, each a whole number (int), and has one table of them
 * (mdj_kv_row_t): the name in the file, the place in the struct, the value where the file says none, and what a number
 * may be. The values at the start, the reading and the writing all go by that table, so a new setting is a field and a
 * row. mdj_settings.h has the player's.
 *
 * What editors make of such a file is dealt with here: the line ends of Windows and of old Macs, a BOM, blanks,
 * capitals, a line that is too long (mdj_kv_next, mdj_kv_parse). A file that is no plain text is refused as a whole
 * (mdj_kv_refused): it would look like one in which nothing is set. */
#ifndef MDJ_KEYVAL_H
#define MDJ_KEYVAL_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

/* ---- the table ---- */
/* what becomes of a number that a file says */
enum {
  MDJ_KV_ANY,      /* it is taken as it is */
  MDJ_KV_ON_OFF,   /* 0, or 1 for any other number */
  MDJ_KV_NEAREST,  /* the nearest that is allowed: least to most */
  MDJ_KV_OR_USUAL, /* outside least to most: the value that stands there where the file says none */
  MDJ_KV_LOW_BITS  /* what is left of it under the mask `most` */
};

typedef struct {
  const char *name;
  uint8_t at;    /* the field's place in the struct, counted in ints */
  uint8_t rule;  /* one of the five above */
  int16_t usual; /* its value where no file says one */
  int16_t least, most;
} mdj_kv_row_t;

static inline int mdj_kv_allowed(const mdj_kv_row_t *r, int v) {
  switch (r->rule) {
  case MDJ_KV_ON_OFF:
    return v != 0;
  case MDJ_KV_NEAREST:
    return v < r->least ? r->least : v > r->most ? r->most : v;
  case MDJ_KV_OR_USUAL:
    return v < r->least || v > r->most ? r->usual : v;
  case MDJ_KV_LOW_BITS:
    return v & r->most;
  default:
    return v;
  }
}

/* the n fields of the table in the struct `to` set to what they are where no file says anything */
static inline void mdj_kv_set_usual(const mdj_kv_row_t *row, int n, void *to) {
  for (int i = 0; i < n; i++)
    ((int *)to)[row[i].at] = row[i].usual;
}

/* a number put into the field of that name: 1, or 0 where the table has no such name */
__attribute__((noinline, unused)) static int mdj_kv_put(const mdj_kv_row_t *row, int n, void *to, const char *name,
                                                        int v) {
  for (int i = 0; i < n; i++)
    if (!strcmp(name, row[i].name)) {
      ((int *)to)[row[i].at] = mdj_kv_allowed(&row[i], v);
      return 1;
    }
  return 0;
}

/* every field, a line each, in the table's order */
static inline void mdj_kv_write(const mdj_kv_row_t *row, int n, const void *from, FILE *f) {
  for (int i = 0; i < n; i++)
    fprintf(f, "%s=%d\n", row[i].name, ((const int *)from)[row[i].at]);
}

/* ---- the file ---- */
/* the longest file that is read. It is read on the main loop, a character at a time, and a damaged one could say 2 GB
 * (FINDINGS Addendum 102 §2) */
#define MDJ_KV_FILE_MAX 65536

/* why this file, which was just opened, is not to be read, in words that go behind its name; or 0, and it stands at its
 * beginning. That is UTF-16 (Notepad's "Unicode": with a BOM, or without one by its NULs), RTF (TextEdit's default),
 * any other NUL byte; a file as long as none of these is; and a read that fails: EIO, or a folder of that name */
static inline const char *mdj_kv_refused(FILE *f) {
  unsigned char h[256];
  size_t n = fread(h, 1, sizeof h, f);
  struct stat st;
  if (ferror(f))
    return "cannot be read";
  if (!fstat(fileno(f), &st) && st.st_size > MDJ_KV_FILE_MAX)
    return "is longer than 64 KB";
  if ((n >= 2 && ((h[0] == 0xFF && h[1] == 0xFE) || (h[0] == 0xFE && h[1] == 0xFF))) ||
      (n >= 5 && !memcmp(h, "{\\rtf", 5)) || memchr(h, 0, n))
    return "is not plain text (UTF-16, RTF or a NUL byte): save it as plain text, UTF-8 or ANSI";
  rewind(f);
  return 0;
}

typedef struct {
  char text[96]; /* the line, without its end */
  int number;    /* which one it is, from 1 (0 before the first) */
  int cut;       /* 1: it was too long. The rest is dropped, and the text goes back to its last blank or '#' */
  int named;     /* how often it names what mdj_kv_next was told to look for */
} mdj_kv_line_t;

/* the next line of the file: 1, or 0 where it ends. A line ends at CR, LF or CRLF. (fgets would see one line in a file
 * that has only CRs, and would read the tail of a line that is too long as a line of its own)
 *
 * word: the name of a setting that must not be misread, its eight letters as one number (0: none). l->named counts it
 * however it is written: behind a no-break or zero-width space, or as "cue-write=0", "cue write=0", "zoom=1
 * cue_write=0". It looks for these letters in any case, over the whole line and what is dropped of it, up to a '#' (a
 * comment runs to the line's end). Whatever is no letter is passed over: blanks, '_', '-', digits, '=', the bytes of
 * such a space */
static inline int mdj_kv_next(FILE *f, uint64_t word, mdj_kv_line_t *l) {
  int n = 0, c, comment = 0;
  uint64_t letters = 0;
  l->cut = 0;
  l->named = 0;
  while ((c = getc(f)) != EOF && c != '\n' && c != '\r') {
    if (n < (int)sizeof l->text - 1)
      l->text[n++] = (char)c;
    else
      l->cut = 1;
    if (c == '#')
      comment = 1;
    else if (!comment && (unsigned)((c | 32) - 'a') < 26) {
      letters = letters << 8 | (unsigned)(c | 32);
      l->named += letters == word;
    }
  }
  if (c == '\r') {
    int next = getc(f);
    if (next != '\n' && next != EOF)
      ungetc(next, f);
  }
  if (c == EOF && !n && !l->cut)
    return 0;
  l->text[n] = 0;
  l->number++;
  if (l->cut) { /* (no value is cut short) */
    char *e = l->text + strlen(l->text);
    while (e > l->text && e[-1] != ' ' && e[-1] != '\t' && e[-1] != '#')
      e--;
    *(e > l->text ? e - 1 : e) = 0;
  }
  return 1;
}

/* one line as people write it: with a UTF-8 BOM (Notepad's), blanks around the key, the '=' and the value, and in any
 * case. The key comes back in small letters. 1: a key and a number. 2: a key and its '=', but no number (key is filled:
 * "cue_write=off"). 0: no such line. *rest: where the number ends, for who wants to know what stands behind it */
static inline int mdj_kv_parse(const char *line, char *key, size_t room, int *v, const char **rest) {
  const unsigned char *p = (const unsigned char *)line;
  size_t n = 0;
  uint32_t x = 0;
  int neg, any = 0;
  if (p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf)
    p += 3;
  while (*p == ' ' || *p == '\t')
    p++;
  for (; (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_'; p++) {
    if (n + 1 >= room)
      return 0;
    key[n++] = (char)(*p >= 'A' && *p <= 'Z' ? *p | 0x20 : *p);
  }
  key[n] = 0;
  while (*p == ' ' || *p == '\t')
    p++;
  if (!n || *p != '=')
    return 0;
  /* (by hand: strtoll costs the image 756 B) */
  for (p++; *p == ' ' || *p == '\t'; p++) {
  }
  neg = *p == '-';
  if (*p == '-' || *p == '+')
    p++;
  for (; *p >= '0' && *p <= '9'; p++, any = 1)
    x = x >= 0x0ccccccdu ? 0x80000000u : x * 10 + (uint32_t)(*p - '0');
  *rest = (const char *)p;
  if (!any)
    return 2;
  if (x > 0x7fffffffu)
    x = 0x7fffffffu;
  *v = neg ? -(int)x : (int)x;
  return 1;
}
#endif
