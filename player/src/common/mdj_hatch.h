/* mdj_hatch.h — the two ways by which the player gives the unit back to the stock app: SHIFT and EJECT held, or a
 * marker on the stick.
 *
 * The player then exits with 42, and mdj_checker.sh runs the stock app and its SHIFT+USB updater until the next boot.
 * Both ways must work on a first boot, when the button map is a guess and the screen or the sound may be wrong. The
 * tests run this very code (hatch_test.c, and the sim's BUTTONS event).
 *   - SHIFT and EJECT held for 3 s, then let go. Both are GPIO fields of the driver's own (mdj_input.h) and need no
 *     button map. The hatch is armed once both have been seen released, so a stuck record or one of zeros never fires
 *     it. After 1 s the screen says "KEEP HOLDING", after 3 s "RELEASE". The hand-over waits until one of the two comes
 *     up. The driver takes an EJECT held for about 4 s as a long one, and cdmp_supervisor then runs `killall cdmp_next;
 *     umount -l /tmp/0`: that would meet the stock app as it starts. Still held after 10 s (a jammed button), it hands
 *     over all the same.
 *   - An entry named MDJ_STOCK* in the root of any stick that the player mounts: any case, any extension, file or
 *     folder. Notepad saves "MDJ_STOCK.txt" and hides the extension, TextEdit "MDJ_STOCK.rtf". The companion that macOS
 *     writes, "._MDJ_STOCK", does not count.
 * FINDINGS Addendum 42 */
#ifndef MDJ_HATCH_H
#define MDJ_HATCH_H
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <errno.h>

#define MDJ_HATCH_TOAST_US 1000000  /* "KEEP HOLDING" */
#define MDJ_HATCH_HOLD_US  3000000  /* "RELEASE": a release from here on hands over */
#define MDJ_HATCH_FORCE_US 10000000 /* still held: hand over without waiting for the release */

typedef struct {
  int armed, holding, toasted, ready;
  int64_t since_us;
} mdj_hatch_t;

enum { MDJ_HATCH_NONE = 0, MDJ_HATCH_TOAST = 1, MDJ_HATCH_READY = 2, MDJ_HATCH_GO = 3 };

/* one input record's worth: SHIFT and EJECT, 1 while pressed, at time t_us */
static inline int mdj_hatch_buttons(mdj_hatch_t *h, int shift_down, int eject_down, int64_t t_us) {
  if (h->armed && shift_down && eject_down) {
    if (!h->holding) {
      h->holding = 1;
      h->since_us = t_us;
      h->toasted = 0;
      h->ready = 0;
    }
    int64_t held = t_us - h->since_us;
    if (held >= MDJ_HATCH_FORCE_US) {
      h->holding = 0;
      h->armed = 0;
      return MDJ_HATCH_GO;
    }
    if (held >= MDJ_HATCH_HOLD_US && !h->ready) {
      h->ready = 1;
      return MDJ_HATCH_READY;
    }
    if (held >= MDJ_HATCH_TOAST_US && !h->toasted) {
      h->toasted = 1;
      return MDJ_HATCH_TOAST;
    }
    return MDJ_HATCH_NONE;
  }
  int go = h->holding && h->ready; /* a release (either button) after the 3 s mark */
  h->holding = 0;
  h->toasted = 0;
  h->ready = 0;
  if (!shift_down && !eject_down)
    h->armed = 1;
  if (go) {
    h->armed = 0;
    return MDJ_HATCH_GO;
  }
  return MDJ_HATCH_NONE;
}

/* `dir` holds an entry whose name starts with `prefix`: any case, any extension, file or folder */
static inline int mdj_dir_has_marker(const char *dir, const char *prefix) {
  DIR *d = opendir(dir);
  if (!d)
    return 0;
  struct dirent *e;
  int hit = 0;
  size_t n = strlen(prefix);
  while ((e = readdir(d)))
    if (!strncasecmp(e->d_name, prefix, n)) {
      hit = 1;
      break;
    }
  closedir(d);
  return hit;
}

/* MDJ_READONLY* in the stick's root, looked for in the same way. It fails closed: a root that cannot be opened counts
 * as read-only, and so does one whose listing breaks off (readdir's NULL with errno set: a bad root cluster shows
 * there, not at the open). The hatch fails the other way, which is its safe one: no hand-over for a marker it cannot
 * see */
static inline int mdj_dir_readonly(const char *dir) {
  DIR *d = opendir(dir);
  if (!d)
    return 1;
  struct dirent *e;
  int ro = 0;
  for (;;) {
    errno = 0;
    if (!(e = readdir(d))) {
      ro = errno != 0;
      break;
    }
    if (!strncasecmp(e->d_name, "MDJ_READONLY", 12)) {
      ro = 1;
      break;
    }
  }
  closedir(d);
  return ro;
}

/* the stick's root holds an entry MDJ_STOCK* */
static inline int mdj_hatch_dir(const char *dir) {
  return mdj_dir_has_marker(dir, "MDJ_STOCK");
}
#endif
