/* mdj_hatch.h — the ways the player gives the unit back to the stock app (FINDINGS Addendum 42), kept out of
 * mdj_player.c so the tests (hatch_test.c, the sim's BUTTONS event) drive exactly the code the player runs.
 *
 * The contract with mdj_checker.sh: exit 42 = run the stock app (and its SHIFT+USB updater) for this boot. The two
 * triggers here must work on a FIRST boot, when the button map is a placeholder and the screen or audio may be wrong:
 *   - SHIFT+EJECT held 3 s, then let go. EJECT and SHIFT are the driver's own GPIO fields (bytes 30/32 of the
 *     /dev/keyb record, active-low: mdj_input.h), independent of the key matrix. Armed only once both have been seen
 *     RELEASED, so a zero-filled or stuck record can never fire it. After 1 s the screen says "KEEP HOLDING", after
 *     3 s "RELEASE". The hand-over happens when either button comes up after 3 s — not while they are held: the
 *     driver flags a long EJECT after ~4.1 s, cdmp_supervisor then runs `killall cdmp_next; umount -l /tmp/0`, and a
 *     hand-over that fired at 3.0 s with the buttons still down would have the stock app starting into exactly that
 *     (reviewer finding B2). Held 10 s without a release seen (a jammed button), it hands over anyway.
 *   - an entry named MDJ_STOCK* in the root of any stick the player mounts, any case, any extension, file or
 *     folder: Notepad saves "MDJ_STOCK.txt" with the extension hidden, TextEdit "MDJ_STOCK.rtf"; macOS's
 *     "._MDJ_STOCK" AppleDouble companions do not count. */
#ifndef MDJ_HATCH_H
#define MDJ_HATCH_H
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <errno.h>

#define MDJ_HATCH_TOAST_US   1000000      /* "KEEP HOLDING" */
#define MDJ_HATCH_HOLD_US    3000000      /* "RELEASE": a release from here on hands over */
#define MDJ_HATCH_FORCE_US  10000000      /* still held: hand over without waiting for the release */
typedef struct { int armed, holding, toasted, ready; int64_t since_us; } mdj_hatch_t;
enum { MDJ_HATCH_NONE = 0, MDJ_HATCH_TOAST = 1, MDJ_HATCH_READY = 2, MDJ_HATCH_GO = 3 };

/* one input record's worth: SHIFT and EJECT pressed (already normalised) at time t_us */
static inline int mdj_hatch_buttons(mdj_hatch_t *h, int shift_down, int eject_down, int64_t t_us) {
  if (h->armed && shift_down && eject_down) {
    if (!h->holding) { h->holding = 1; h->since_us = t_us; h->toasted = 0; h->ready = 0; }
    int64_t held = t_us - h->since_us;
    if (held >= MDJ_HATCH_FORCE_US) { h->holding = 0; h->armed = 0; return MDJ_HATCH_GO; }
    if (held >= MDJ_HATCH_HOLD_US && !h->ready) { h->ready = 1; return MDJ_HATCH_READY; }
    if (held >= MDJ_HATCH_TOAST_US && !h->toasted) { h->toasted = 1; return MDJ_HATCH_TOAST; }
    return MDJ_HATCH_NONE;
  }
  int go = h->holding && h->ready;                 /* a release (either button) after the 3 s mark */
  h->holding = 0; h->toasted = 0; h->ready = 0;
  if (!shift_down && !eject_down) h->armed = 1;
  if (go) { h->armed = 0; return MDJ_HATCH_GO; }
  return MDJ_HATCH_NONE;
}

/* `dir` holds an entry whose name starts with `prefix`, any case, any extension, file or folder (see above); MDJ_READONLY*
 * in the stick root is matched the same way (an exact name missed Notepad's "MDJ_READONLY.txt": Addendum 58 review F13) */
static inline int mdj_dir_has_marker(const char *dir, const char *prefix) {
  DIR *d = opendir(dir); if (!d) return 0;
  struct dirent *e; int hit = 0; size_t n = strlen(prefix);
  while ((e = readdir(d))) if (!strncasecmp(e->d_name, prefix, n)) { hit = 1; break; }
  closedir(d); return hit;
}
/* MDJ_READONLY* in the stick root, failing closed: a root that cannot be opened, or whose listing fails part-way (readdir's NULL
 * with errno set: a bad root cluster shows there, not at the open), counts as read-only. It counted as writable (second review S21;
 * the listing's own errors: the third review). The hatch above fails the other way, which is its safe one: no hand-over it cannot see. */
static inline int mdj_dir_readonly(const char *dir) {
  DIR *d = opendir(dir); if (!d) return 1;
  struct dirent *e; int ro = 0;
  for (;;) { errno = 0; if (!(e = readdir(d))) { ro = errno != 0; break; } if (!strncasecmp(e->d_name, "MDJ_READONLY", 12)) { ro = 1; break; } }
  closedir(d); return ro;
}
/* the stick's root holds an entry MDJ_STOCK* (see above) */
static inline int mdj_hatch_dir(const char *dir) { return mdj_dir_has_marker(dir, "MDJ_STOCK"); }
#endif
