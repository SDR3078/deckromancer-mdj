/* mdj_keyname.h — the names of musical keys, classic ("Fm", "Bb", "F#m") and alphanumeric ("4A", "6B"), and how far a
 * key is from another.
 *
 * The alphanumeric form is Camelot's: a CDJ shows it with KEY DISPLAY FORMAT = ALPHANUMERIC. 8B is C major, 8A is A
 * minor, and a step is a fifth, clockwise. The keys in export.pdb have the form that the collection holds, so both are
 * read, and Open Key too ("1d" = C major, "10m" = C minor). */
#ifndef MDJ_KEYNAME_H
#define MDJ_KEYNAME_H
#include <string.h>
#include <stdio.h>
#include <ctype.h>

typedef struct {
  const char *camelot;
  const char *classic;
  const char *alt;
} mdj_keyname_t;

static const mdj_keyname_t MDJ_KEYS[24] = {
    {"1A", "Abm", "G#m"},  {"1B", "B", 0},     {"2A", "Ebm", "D#m"},  {"2B", "Gb", "F#"}, {"3A", "Bbm", "A#m"},
    {"3B", "Db", "C#"},    {"4A", "Fm", 0},    {"4B", "Ab", "G#"},    {"5A", "Cm", 0},    {"5B", "Eb", "D#"},
    {"6A", "Gm", 0},       {"6B", "Bb", "A#"}, {"7A", "Dm", 0},       {"7B", "F", 0},     {"8A", "Am", 0},
    {"8B", "C", 0},        {"9A", "Em", 0},    {"9B", "G", 0},        {"10A", "Bm", 0},   {"10B", "D", 0},
    {"11A", "F#m", "Gbm"}, {"11B", "A", 0},    {"12A", "C#m", "Dbm"}, {"12B", "E", 0}};

__attribute__((noinline, unused)) static int mdj_keyname_eq(const char *a, const char *b) {
  if (!a || !b)
    return 0;
  for (; *a && *b; a++, b++) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
      return 0;
  }
  return !*a && !*b;
}

static inline int mdj_keyname_index(const char *name) {
  if (!name || !*name)
    return -1;
  char t[16];
  size_t n = 0;
  /* flat/sharp signs */
  for (const char *p = name; *p && n < sizeof t - 1;) {
    if (!strncmp(p, "\xe2\x99\xad", 3)) {
      t[n++] = 'b';
      p += 3;
    } else if (!strncmp(p, "\xe2\x99\xaf", 3)) {
      t[n++] = '#';
      p += 3;
    } else
      t[n++] = *p++;
  }
  t[n] = 0;
  if (n >= 12)
    return -1;
  /* Open Key notation (Traktor / Mixed In Key: 1d = C major, 1m = A minor, clockwise by fifths): Camelot number = Open
   * Key number + 7 (mod 12) */
  {
    int num = 0, k = 0;
    while (t[k] >= '0' && t[k] <= '9')
      num = num * 10 + (t[k++] - '0');
    if (k > 0 && num >= 1 && num <= 12 && (t[k] == 'd' || t[k] == 'm') && !t[k + 1]) {
      int cam = ((num + 6) % 12) + 1;
      int i = (cam - 1) * 2 + (t[k] == 'd' ? 1 : 0);
      return i;
    }
  }
  /* normalise: "F minor" / "Fmin" -> "Fm", "C major"/"Cmaj" -> "C", trailing spaces */
  while (n && t[n - 1] == ' ')
    t[--n] = 0;
  char *q = strstr(t, " minor");
  if (!q)
    q = strstr(t, "min");
  if (q) {
    *q = 'm';
    q[1] = 0;
  }
  q = strstr(t, " major");
  if (!q)
    q = strstr(t, "maj");
  if (q)
    *q = 0;
  for (int i = 0; i < 24; i++)
    if (mdj_keyname_eq(t, MDJ_KEYS[i].camelot) || mdj_keyname_eq(t, MDJ_KEYS[i].classic) ||
        mdj_keyname_eq(t, MDJ_KEYS[i].alt))
      return i;
  return -1;
}

/* for KEY SHIFT and KEY SYNC. Index i = (Camelot number - 1) * 2 + (major ? 1 : 0). The tonic's pitch class (C = 0):
 * major 1B = B, clockwise by fifths, so (7 x number + 4) mod 12; minor 1A = Abm, so (7 x number + 1) mod 12 */
__attribute__((noinline, unused)) static int mdj_key_tonic(int i) {
  if (i < 0 || i >= 24)
    return -1;
  int num = i / 2 + 1, major = i & 1;
  return (7 * num + (major ? 4 : 1)) % 12;
}

/* the key `semis` semitones up (down when negative) from index i, same mode; -1 for an unknown key */
__attribute__((noinline, unused)) static int mdj_key_transpose(int i, int semis) {
  if (i < 0 || i >= 24)
    return -1;
  int major = i & 1;
  int t = ((mdj_key_tonic(i) + semis) % 12 + 12) % 12;
  int num = (((t - (major ? 4 : 1)) % 12 + 12) % 12 * 7) % 12;
  if (num == 0)
    num = 12;
  return (num - 1) * 2 + major;
}

/* the smallest key shift (semitones, -6..+6) that makes `mine` Camelot-compatible with the master's sounding key.
 * Compatible with a key = that key, its relative (same number, other letter) and its neighbours (number ±1, same
 * letter). Of those, the ones in our own mode are reachable by a shift: with the modes agreeing the master's key and
 * its two neighbours, otherwise only its relative. The nearest wins (ties: upwards); 0 when already compatible, 0 for
 * unknown keys. */
static inline int mdj_key_sync_shift(int mine, int master) {
  if (mine < 0 || mine >= 24 || master < 0 || master >= 24)
    return 0;
  int mode = mine & 1;
  int same = (master & 1) == mode;
  int cands[3];
  int nc;
  if (same) {
    int num = master / 2 + 1;
    int up = num == 12 ? 1 : num + 1, dn = num == 1 ? 12 : num - 1;
    cands[0] = master;
    cands[1] = (up - 1) * 2 + mode;
    cands[2] = (dn - 1) * 2 + mode;
    nc = 3;
  } else {
    /* the relative */
    cands[0] = (master / 2) * 2 + mode;
    nc = 1;
  }
  int best = 0, bestd = 99;
  for (int k = 0; k < nc; k++) {
    int d = ((mdj_key_tonic(cands[k]) - mdj_key_tonic(mine)) % 12 + 12) % 12;
    if (d > 6)
      d -= 12;
    int ad = d < 0 ? -d : d;
    if (ad < bestd || (ad == bestd && d > best)) {
      bestd = ad;
      best = d;
    }
  }
  return best;
}

/* format `name` as classic (alnum=0) or alphanumeric (alnum=1); unknown names pass through unchanged */
static inline void mdj_keyname_format(const char *name, int alnum, char *out, size_t cap) {
  int i = mdj_keyname_index(name);
  if (i < 0) {
    snprintf(out, cap, "%s", name ? name : "");
    return;
  }
  snprintf(out, cap, "%s", alnum ? MDJ_KEYS[i].camelot : MDJ_KEYS[i].classic);
}
#endif
