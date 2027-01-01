/* mdj_keymap.h — which button is which: the keys the player knows, their places on the panel's resistor ladders, and
 * MDJ_KEYMAP.txt, which changes them.
 *
 * The ladders: the buttons sit on three of them (docs/HARDWARE-ABI.md). keys[b] of the record (mdj_input.h) is
 * 0xFFFFFFFF while no button of bank b is down, and (b<<16)|adc while one is. A bank gives one button at a time. The
 * driver reports a reading once two samples agree within 49 counts, and holds it for 30 ms. A key here is a bank, a
 * centre and a window, and is down while its bank's reading is less than the window away from the centre. That is the
 * stock app's test, |centre - adc| < 40 + extra (cdmp_next FUN_0005d50c). Its extra is 30 at bank 0 2595 and bank 1
 * 2845, the two PITCH BEND buttons, and 0 at every other position the defaults name.
 *
 * The defaults, read in the stock app's own tables (cdmp_next .data; FINDINGS Addendum 58):
 *   - on every unit the four hot cue buttons, VINYL, MASTER TEMPO and SLIP;
 *   - on the MDJ-900 and the MDJ-1000 (unit types 0x01, 0x05, 0x09, 0x0d) LOOP IN, LOOP OUT and RELOOP as well
 *     (mdj_keymap_unit);
 *   - on the MDJ-900 every ladder button of the panel, plain and with SHIFT (mdj_900). These were measured on a unit of
 *     type 0x0d; 0x05 is assumed to have the same panel.
 * Elsewhere a button's place is found on the unit with mdj_input_test (docs/BRINGUP.md §6a).
 *
 * SHIFT: some keys are a button pressed with SHIFT (layer). Which key a press gives is decided when the button goes
 * down, with SHIFT as it is then: SHIFT pressed or let go while the button is held changes nothing. Without SHIFT it is
 * the plain key. With SHIFT it is the button's shifted key; where it has none, the plain key with SHIFT as its modifier
 * (SHIFT+HOT CUE deletes the cue). But a button with a SHIFT label on the MDJ-900's panel gives its shifted key or
 * nothing (mdj_900_shl), whether its plain key is a default or the file's. So SHIFT with TRACK SEARCH forward, BACK,
 * PITCH BEND + or BPM TAP does nothing.
 *
 * MDJ_KEYMAP.txt, in the stick's root:
 *   NAME=Bbank:centre[:window]        a key's place: PLAY=B2:2, CUE=B0:8, HOT1=B0:1835:40. Bank 0-2, centre 0-65535,
 *                                     window 1-65535, or 40 when it is left out
 *   NAME=SHIFT+Bbank:centre[:window]  that button pressed with SHIFT: SYNC=SHIFT+B0:278. SHIFT+ in capitals
 *   NAME=-                            the key has no button
 *   PITCH=min:centre:max              what mdj_input_test reads of the pitch fader at its ends and in the detent;
 *                                     negative values are allowed. The driver gives the fader as -400..+400 around a
 *                                     fixed centre (FINDINGS Addendum 32), so a unit whose detent lies elsewhere may
 *                                     read +7 at rest. Left out: -400:0:400
 *   JOG=counts                        the jog's counts for one turn of the platter, measured on the unit
 *                                     (docs/BRINGUP.md §6a). Left out: MDJ_JOG_900 on the MDJ-900. On the MDJ-1000
 *                                     1024, one turn of the jog's sensor, and on the MDJ-500 and MDJ-600 2048: both are
 *                                     guesses
 *   ROTATE=0|180                      the screen's way round. Left out: the unit type's (mdj_fb_unit_rot)
 *   BROWSE_DIR=1|-1, JOG_DIR=1|-1     the way round of the BROWSE knob and of the jog: 1 as the driver reports it, -1
 *                                     reversed. Left out: 1, but -1 for the MDJ-900's knob. That one counts negative
 *                                     when it is turned right (FINDINGS Addendum 61 §5), and turned right it must go
 *                                     down the list, as on CDJs
 *   LED_NAME=bit                      an LED's (mdj_lights.h)
 * A key that the file names keeps what the file says, and the unit type's defaults fill in the others, whichever comes
 * first: on the unit the file is read before the type is known. But a button of the MDJ-900's panel keeps its own key
 * as long as the file does not name that (mdj_km_panel_wins).
 *
 * The file is read as people write it on a PC. A UTF-8 BOM is skipped. LF, CRLF or a lone CR ends a line. Tabs are
 * blanks, and blanks around the '=' are allowed. A value ends at a blank, '#' or the end of the line, and what follows
 * is a comment. Blank lines and lines that begin with '#' are comments. Numbers are decimal, and their range is
 * checked. A line longer than 127 characters is cut back to its last blank or '#', and logged. The old form
 * NAME=word:bit cannot describe a ladder: such a line is ignored, and counted (*old). Every line that the player cannot
 * use is logged with its number ("keymap: MDJ_KEYMAP.txt line N ignored (...)"), the first 20 of them and then a count,
 * for the log is RAM on the unit. The first 1000 lines are read. */
#ifndef MDJ_KEYMAP_H
#define MDJ_KEYMAP_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "mdj_input.h"
#include "mdj_unit.h"

/* the keys: mdj_key_names has their names in MDJ_KEYMAP.txt, in the same order */
enum {
  K_PLAY,
  K_CUE,
  K_HOT1,
  K_HOT2,
  K_HOT3,
  K_HOT4,
  K_HOT5,
  K_HOT6,
  K_HOT7,
  K_HOT8,
  K_LOOP_IN,
  K_LOOP_OUT,
  K_RELOOP,
  K_LOOP_HALF,
  K_LOOP_DOUBLE,
  K_AUTOLOOP,
  K_CALL_PREV,
  K_CALL_NEXT,
  K_SLIP,
  K_QUANTIZE,
  K_MASTER_TEMPO,
  K_VINYL,
  K_BROWSE_PUSH,
  K_BACK,
  K_MENU,
  K_ZOOM,
  K_TIME_MODE,
  K_TEMPO_RANGE,
  K_SYNC,
  K_DIR_REVERSE,
  K_BEAT_LOOP,
  K_LOOP_SIZE_DOWN,
  K_LOOP_SIZE_UP,
  K_BEAT_JUMP_BACK,
  K_BEAT_JUMP_FWD,
  K_SORT,
  K_MEMORY,
  K_DELETE,
  /* MASTER (also SHIFT+SYNC), KEY SYNC (also SHIFT+MASTER TEMPO), KEY SHIFT -/+ (also SHIFT+LOOP SIZE -/+) */
  K_MASTER,
  K_KEY_SYNC,
  K_KEY_UP,
  K_KEY_DOWN,
  /* (from here on: the MDJ-900's own buttons, mdj_900) */
  K_SEARCH_BACK,
  K_SEARCH_FWD,
  K_TRACK_SEARCH_BACK,
  K_TRACK_SEARCH_FWD,
  K_PITCH_BEND_DOWN,
  K_PITCH_BEND_UP,
  K_AUTO_LOOP_2,
  K_AUTO_LOOP_4,
  K_AUTO_LOOP_8,
  K_AUTO_LOOP_16,
  K_AUTO_LOOP_1_8,
  K_AUTO_LOOP_1_4,
  K_AUTO_LOOP_1_2,
  K_AUTO_LOOP_1,
  K_LOOP_ROLL,
  K_WAVE,
  K_AUTO_CUE,
  /* (the source that the browser shows: this stick, or the other player's. DECISIONS Q274) */
  K_USB,
  K_LINK,
  K__N
};

static const char *const mdj_key_names[K__N] = {"PLAY",
                                                "CUE",
                                                "HOT1",
                                                "HOT2",
                                                "HOT3",
                                                "HOT4",
                                                "HOT5",
                                                "HOT6",
                                                "HOT7",
                                                "HOT8",
                                                "LOOP_IN",
                                                "LOOP_OUT",
                                                "RELOOP",
                                                "LOOP_HALF",
                                                "LOOP_DOUBLE",
                                                "AUTOLOOP",
                                                "CALL_PREV",
                                                "CALL_NEXT",
                                                "SLIP",
                                                "QUANTIZE",
                                                "MASTER_TEMPO",
                                                "VINYL",
                                                "BROWSE_PUSH",
                                                "BACK",
                                                "MENU",
                                                "ZOOM",
                                                "TIME_MODE",
                                                "TEMPO_RANGE",
                                                "SYNC",
                                                "DIR_REVERSE",
                                                "BEAT_LOOP",
                                                "LOOP_SIZE_DOWN",
                                                "LOOP_SIZE_UP",
                                                "BEAT_JUMP_BACK",
                                                "BEAT_JUMP_FWD",
                                                "SORT",
                                                "MEMORY",
                                                "DELETE",
                                                "MASTER",
                                                "KEY_SYNC",
                                                "KEY_UP",
                                                "KEY_DOWN",
                                                "SEARCH_BACK",
                                                "SEARCH_FWD",
                                                "TRACK_SEARCH_BACK",
                                                "TRACK_SEARCH_FWD",
                                                "PITCH_BEND_DOWN",
                                                "PITCH_BEND_UP",
                                                "AUTO_LOOP_2",
                                                "AUTO_LOOP_4",
                                                "AUTO_LOOP_8",
                                                "AUTO_LOOP_16",
                                                "AUTO_LOOP_1_8",
                                                "AUTO_LOOP_1_4",
                                                "AUTO_LOOP_1_2",
                                                "AUTO_LOOP_1",
                                                "LOOP_ROLL",
                                                "WAVE",
                                                "AUTO_CUE",
                                                "USB",
                                                "LINK"};

/* bank -1 = unmapped; named[key] / jog_named / browse_named: MDJ_KEYMAP.txt named it (a position or -, JOG=,
 * BROWSE_DIR=), so the unit's defaults leave it; layer[key]: 0 plain, 1 shifted (SHIFT+the button); panel: the
 * MDJ-900's, whose buttons with a SHIFT label take SHIFT for their shifted key only (mdj_900_shl); loaded: a file was
 * read onto the map (mdj_keymap_load), and only then can two keys overlap (mdj_keymap_unit); rotate: ROTATE= (0 or
 * 180), -1 while the file has not named it (the unit type decides: mdj_fb_unit_rot); browse_dir, jog_dir: BROWSE_DIR=,
 * JOG_DIR= (1 as reported, -1 reversed) */
typedef struct {
  int8_t bank[K__N];
  uint16_t centre[K__N], win[K__N];
  uint8_t named[K__N], layer[K__N];
  int pitch_min, pitch_mid, pitch_max;
  int jog_ticks;
  uint8_t jog_named, loaded, panel, browse_named;
  int16_t rotate;
  int8_t browse_dir, jog_dir;
} mdj_keymap_t;

/* the stock app's window: |adc - centre| < 40 (+ its extra, 0 at every default position) */
#define MDJ_LADDER_WIN  40
#define MDJ_LADDER_NONE 0xFFFFFFFFu /* a bank's word with no button down */

__attribute__((noinline, unused)) static void mdj_key_set(mdj_keymap_t *k, int key, int bank, int centre, int win) {
  k->bank[key] = (int8_t)bank;
  k->centre[key] = (uint16_t)centre;
  k->win[key] = (uint16_t)win;
  k->layer[key] = 0;
}

/* the keys of every unit type: those that the stock app's handlers name, at the positions its tables have for all of
 * them */
static const struct {
  uint8_t key, bank;
  uint16_t centre;
} mdj_km_def7[7] = {{K_HOT1, 0, 1835},  {K_HOT2, 0, 1585},         {K_HOT3, 0, 1315}, {K_HOT4, 0, 1065},
                    {K_VINYL, 0, 2095}, {K_MASTER_TEMPO, 0, 2345}, {K_SLIP, 2, 2595}};

static inline void mdj_keymap_default(mdj_keymap_t *k) {
  for (int i = 0; i < K__N; i++) {
    mdj_key_set(k, i, -1, 0, MDJ_LADDER_WIN);
    k->named[i] = 0;
  }
  k->browse_dir = 1;
  k->jog_dir = 1;
  k->panel = 0;
  k->browse_named = 0;
  /* the driver gives the fader as -400..+400 already. The jog: until the unit's type is known (mdj_keymap_unit) */
  k->pitch_min = -400;
  k->pitch_mid = 0;
  k->pitch_max = 400;
  k->jog_ticks = 2048;
  k->jog_named = 0;
  k->loaded = 0;
  k->rotate = -1;
  /* (everything else is unmapped until the unit's type is known, or MDJ_KEYMAP.txt names it) */
  for (unsigned i = 0; i < sizeof mdj_km_def7 / sizeof *mdj_km_def7; i++)
    mdj_key_set(k, mdj_km_def7[i].key, mdj_km_def7[i].bank, mdj_km_def7[i].centre, MDJ_LADDER_WIN);
}

/* Says which mapped keys one reading presses both: two of one bank and one layer. A key is down while |adc - centre| <
 * win (mdj_key_in), and adc is a whole number, so there is such a reading exactly when |centre1 - centre2| <= win1 +
 * win2 - 2. It only says so, and the decode stays as it is: a line for each pair in the order of the keys, the first
 * 20, then a count, for the log is RAM on the unit.
 *
 * Judged are the pairs that have a key in judge (bit n: key n). mdj_keymap_load has every pair judged, mdj_keymap_unit
 * those of the keys it fills in, which on the unit come after the file. A plain and a shifted key on one button are no
 * overlap but the SHIFT layer. Out of line, for both call it (the add-on's room) */
_Static_assert(K__N <= 64, "a key's bit in mdj_keymap_overlaps' judge");

__attribute__((noinline, unused)) static void mdj_keymap_overlaps(const mdj_keymap_t *k, uint64_t judge) {
  int ov = 0;
  for (int i = 0; i < K__N; i++) {
    if (k->bank[i] < 0)
      continue;
    for (int j = i + 1; j < K__N; j++) {
      if (k->bank[j] != k->bank[i] || k->layer[i] != k->layer[j] || !(((judge >> i) | (judge >> j)) & 1))
        continue;
      int d = (int)k->centre[i] - (int)k->centre[j];
      if (d < 0)
        d = -d;
      if (d <= (int)k->win[i] + (int)k->win[j] - 2 && ++ov <= 20)
        fprintf(stderr, "keymap: %s and %s overlap at bank %d (%u, %u): one button presses both\n", mdj_key_names[i],
                mdj_key_names[j], (int)k->bank[i], (unsigned)k->centre[i], (unsigned)k->centre[j]);
    }
  }
  if (ov > 20)
    fprintf(stderr, "keymap: %d more overlapping pair(s), not logged\n", ov - 20);
}

/* The MDJ-900's panel: its 30 ladder buttons, the plain key of each and the one that its SHIFT label names. They were
 * measured on a unit of type 0x0d, one press each (FINDINGS Addendum 60 §4); 0x05 is assumed to have the same panel. A
 * centre is the middle of its button's readings. The window is the stock app's: 40, and 70 at the two PITCH BEND
 * buttons. Every measured reading lies in its button's window, and no reading in the windows of two. HOT1-4, VINYL,
 * KEYLOCK (MASTER_TEMPO), SLIP, LOOP IN, LOOP OUT and RELOOP have the stock tables' positions (mdj_km_def7,
 * mdj_km_loop_at), which hold their readings too. A shifted key stands at its button's position.
 *
 * The player has no function, and so no key, for SETTINGS, MIDI and BPM TAP, and for the SHIFT labels TEXT (TRACK
 * SEARCH forward), SEARCH WINDOW (BACK), BPM MODE (PITCH BEND +) and LOCK (BPM TAP).
 *
 * One entry: key, bank | 4 for a shifted key | 8 for the window of 70, centre */
static const struct {
  uint8_t key, bl;
  uint16_t centre;
} mdj_900[] = {{K_CUE, 0, 8},
               {K_SEARCH_BACK, 0, 278},
               {K_SYNC, 4, 278},
               {K_TRACK_SEARCH_BACK, 0, 545},
               {K_TIME_MODE, 4, 545},
               {K_DIR_REVERSE, 0, 820},
               {K_WAVE, 4, 820},
               {K_QUANTIZE, 4, 2095},
               {K_AUTO_CUE, 4, 2345},
               {K_PITCH_BEND_DOWN, 8, 2587},
               {K_TEMPO_RANGE, 12, 2587},
               {K_BROWSE_PUSH, 1, 531},
               {K_BACK, 1, 1308},
               {K_USB, 1, 1832},
               {K_LINK, 1, 2336},
               {K_PITCH_BEND_UP, 9, 2834},
               {K_PLAY, 2, 2},
               {K_SEARCH_FWD, 2, 279},
               {K_MASTER, 6, 279},
               {K_TRACK_SEARCH_FWD, 2, 537},
               {K_LOOP_HALF, 6, 805},
               {K_LOOP_DOUBLE, 6, 1065},
               {K_LOOP_ROLL, 6, 1315},
               {K_AUTO_LOOP_2, 2, 1584},
               {K_AUTO_LOOP_1_8, 6, 1584},
               {K_AUTO_LOOP_4, 2, 1837},
               {K_AUTO_LOOP_1_4, 6, 1837},
               {K_AUTO_LOOP_8, 2, 2091},
               {K_AUTO_LOOP_1_2, 6, 2091},
               {K_AUTO_LOOP_16, 2, 2339},
               {K_AUTO_LOOP_1, 6, 2339}};

/* the MDJ-900's buttons with a SHIFT label (18): SEARCH, TRACK SEARCH, REV, VINYL, KEYLOCK, PITCH BEND -, BACK, BPM
 * TAP, PITCH BEND +, LOOP IN, LOOP OUT, RELOOP and the four AUTO LOOP buttons; bank << 14 | 8192 for the window of 70 |
 * centre (the window 40 else) */
static const uint16_t mdj_900_shl[18] = {278,
                                         545,
                                         820,
                                         2095,
                                         2345,
                                         8192 | 2587,
                                         1 << 14 | 1308,
                                         1 << 14 | 2587,
                                         1 << 14 | 8192 | 2834,
                                         2 << 14 | 279,
                                         2 << 14 | 537,
                                         2 << 14 | 805,
                                         2 << 14 | 1065,
                                         2 << 14 | 1315,
                                         2 << 14 | 1584,
                                         2 << 14 | 1837,
                                         2 << 14 | 2091,
                                         2 << 14 | 2339};
/* the MDJ-900's jog: counts for one turn of the platter. It is the stock app's own figure, as we read it in cdmp_next:
 * its handler for the jog's pitch bend scales an MDJ-500's or MDJ-600's counts by 3840/140, 140 being one turn of their
 * encoder, and takes those of an MDJ-900 or MDJ-1000 as they come. It is also 1024 x 3.75: the SSP1 sensor counts 1024
 * a turn, and one turn of the platter is 3.75 of the sensor's. Measured on a unit of type 0x0d: +3,822 for one full
 * clockwise turn by hand, within 0.5 % (FINDINGS Addendum 61 §5). 0x05 is assumed to be the same. JOG= in
 * MDJ_KEYMAP.txt sets another */
#define MDJ_JOG_900 3840
static const uint16_t mdj_km_loop_at[3] = {805, 1065, 1315}; /* K_LOOP_IN, K_LOOP_OUT, K_RELOOP */

/* the MDJ-900's built-in place i, 0 past the last: the seven of mdj_keymap_default, the three loop keys, the panel's
 * table (mdj_900). Of each its key, bank, centre, window and layer */
__attribute__((noinline, unused)) static int mdj_km_place(unsigned i, int *key, int *bank, int *centre, int *win,
                                                          int *layer) {
  *win = MDJ_LADDER_WIN;
  *layer = 0;
  if (i < 7) {
    *key = mdj_km_def7[i].key;
    *bank = mdj_km_def7[i].bank;
    *centre = mdj_km_def7[i].centre;
    return 1;
  }
  if ((i -= 7) < 3) {
    *key = K_LOOP_IN + (int)i;
    *bank = 2;
    *centre = mdj_km_loop_at[i];
    return 1;
  }
  if ((i -= 3) < sizeof mdj_900 / sizeof *mdj_900) {
    int bl = mdj_900[i].bl;
    *key = mdj_900[i].key;
    *bank = bl & 3;
    *centre = mdj_900[i].centre;
    *win = bl & 8 ? 70 : MDJ_LADDER_WIN;
    *layer = bl >> 2 & 1;
    return 1;
  }
  return 0;
}

/* One button does one thing on the MDJ-900. When MDJ_KEYMAP.txt puts a key on a panel button (in the same layer, within
 * reach of one reading) and does not name that button's own key, the file's key is not applied: the button keeps its
 * own, and the other key goes back to its built-in place, or has none. That is logged, the first 20 lines and then a
 * count. So a stick with MENU=B1:2336 does not take the LINK button away. A file that wants the button frees it first:
 * LINK=- and MENU=B1:2336 put MENU there. A key that goes back here may free a place for another one, so the pass runs
 * until nothing changes. On other unit types an overlap is only logged, and both keys are down. DECISIONS Q274 */
__attribute__((noinline, unused)) static void mdj_km_panel_wins(mdj_keymap_t *k) {
  int nf = 0, again = 1;
  while (again) {
    again = 0;
    for (unsigned i = 0;; i++) {
      int d, b, c, w, l;
      if (!mdj_km_place(i, &d, &b, &c, &w, &l))
        break;
      if (k->named[d])
        continue;
      for (int f = 0; f < K__N; f++) {
        int dd = (int)k->centre[f] - c;
        if (dd < 0)
          dd = -dd;
        if (f == d || !k->named[f] || k->bank[f] != b || k->layer[f] != l || dd > (int)k->win[f] + w - 2)
          continue;
        if (++nf <= 20)
          fprintf(
              stderr,
              "keymap: MDJ_KEYMAP.txt puts %s on the panel's %s button (bank %d at %u): not applied, the button stays %s (%s=- frees it)\n",
              mdj_key_names[f], mdj_key_names[d], b, (unsigned)k->centre[f], mdj_key_names[d], mdj_key_names[d]);
        k->named[f] = 0;
        mdj_key_set(k, f, -1, 0, MDJ_LADDER_WIN);
        again = 1;
        for (int j = 0; j < 7; j++)
          if (mdj_km_def7[j].key == f)
            mdj_key_set(k, f, mdj_km_def7[j].bank, mdj_km_def7[j].centre, MDJ_LADDER_WIN);
      }
    }
  }
  if (nf > 20)
    fprintf(stderr, "keymap: %d more line(s) of MDJ_KEYMAP.txt on the panel's buttons not applied, not logged\n",
            nf - 20);
}

/* The unit type's own defaults, once the type is known (mdj_jog_query_unit). On the MDJ-900 and the MDJ-1000 these are
 * LOOP IN, LOOP OUT and RELOOP in bank 2, where the MDJ-500's and MDJ-600's tables have other buttons, and the jog's
 * counts. On the MDJ-900 the rest of its panel follows (mdj_900), and the BROWSE knob the other way round. Other types
 * keep the defaults of mdj_keymap_default. Keys, a JOG= and a BROWSE_DIR= that MDJ_KEYMAP.txt names stay as it says.
 *
 * When a file was read onto the map, the keys filled in here are judged against it (mdj_keymap_overlaps). The defaults
 * alone overlap on no unit type (ladder_test [6]). The calibration tool reads no file: k->loaded is taken before the
 * stores below, so there the compiler drops the check and all it needs (the add-on's room) */
static inline void mdj_keymap_unit(mdj_keymap_t *k, int unit_type) {
  if (unit_type != MDJ_UNIT_1000_VFD && unit_type != MDJ_UNIT_750_VFD && unit_type != MDJ_UNIT_1000_LED &&
      unit_type != MDJ_UNIT_750_LED)
    return;
  int judge = k->loaded, m900 = unit_type == MDJ_UNIT_750_VFD || unit_type == MDJ_UNIT_750_LED;
  uint64_t fill = 0;
  /* (a file was read: only then can it name a key) */
  if (m900 && judge)
    mdj_km_panel_wins(k);
  for (int i = 0; i < 3; i++)
    if (!k->named[K_LOOP_IN + i]) {
      mdj_key_set(k, K_LOOP_IN + i, 2, mdj_km_loop_at[i], MDJ_LADDER_WIN);
      fill |= (uint64_t)1 << (K_LOOP_IN + i);
    }
  if (!k->jog_named)
    k->jog_ticks = m900 ? MDJ_JOG_900 : 1024;
  if (m900) {
    /* the MDJ-900's panel (mdj_900, mdj_900_shl) */
    k->panel = 1;
    /* turned right (counting negative) is DOWN the list */
    if (!k->browse_named)
      k->browse_dir = -1;
    for (unsigned i = 0; i < sizeof mdj_900 / sizeof *mdj_900; i++) {
      int key = mdj_900[i].key, bl = mdj_900[i].bl;
      if (k->named[key])
        continue;
      mdj_key_set(k, key, bl & 3, mdj_900[i].centre, bl & 8 ? 70 : MDJ_LADDER_WIN);
      k->layer[key] = (uint8_t)(bl >> 2 & 1);
      fill |= (uint64_t)1 << key;
    }
  }
  if (judge && fill)
    mdj_keymap_overlaps(k, fill);
}

/* ---- MDJ_KEYMAP.txt, line by line: people write it by hand on a PC ---- */
/* where a value may end: a blank, '#' or the end of the line (so 'HOT1=B0:0x72b' is refused, and is not a centre
 * of 0) */
static inline int mdj_km_end(int c) {
  return c == 0 || c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '#';
}

/* a decimal number in lo..hi at *p (a sign only where lo < 0), *p moved past it; 0 when there is none or it is out
 * of range (strtol and errno: sscanf's %d would wrap 'SYNC=B0:4294969131' to centre 1835, and is undefined past
 * INT_MAX) */
__attribute__((noinline, unused)) static int mdj_km_num(const char **p, long lo, long hi, long *v) {
  const char *s = *p + (lo < 0 && (**p == '-' || **p == '+'));
  if (*s < '0' || *s > '9')
    return 0;
  char *e;
  errno = 0;
  long x = strtol(*p, &e, 10);
  if (errno || x < lo || x > hi)
    return 0;
  *v = x;
  *p = e;
  return 1;
}

/* one line, its leading blanks and the blanks around its '=' gone: 1 applied, 0 not a name the player knows, -1 a value
 * it does not read, -2 the old NAME=word:bit form (counted in *old) */
static inline int mdj_keymap_line(mdj_keymap_t *k, const char *s, int *old) {
  long a = 0, b = 0, c = MDJ_LADDER_WIN;
  int ok;
  if (!strncmp(s, "PITCH=", 6)) {
    s += 6;
    ok = mdj_km_num(&s, -65535, 65535, &a) && *s++ == ':' && mdj_km_num(&s, -65535, 65535, &b) && *s++ == ':' &&
         mdj_km_num(&s, -65535, 65535, &c) && mdj_km_end(*s) && a < b && b < c;
    if (ok) {
      k->pitch_min = (int)a;
      k->pitch_mid = (int)b;
      k->pitch_max = (int)c;
    }
    return ok ? 1 : -1;
  }
  if (!strncmp(s, "JOG=", 4)) {
    s += 4;
    ok = mdj_km_num(&s, 100, 100000, &a) && mdj_km_end(*s);
    if (ok) {
      k->jog_ticks = (int)a;
      k->jog_named = 1;
    }
    return ok ? 1 : -1;
  }
  if (!strncmp(s, "ROTATE=", 7)) {
    s += 7;
    ok = mdj_km_num(&s, 0, 180, &a) && mdj_km_end(*s) && (a == 0 || a == 180);
    if (ok)
      k->rotate = (int16_t)a;
    return ok ? 1 : -1;
  }
  {
    /* BROWSE_DIR=, JOG_DIR=: 1 or -1 */
    int j = !strncmp(s, "JOG_DIR=", 8);
    if (j || !strncmp(s, "BROWSE_DIR=", 11)) {
      s += j ? 8 : 11;
      ok = mdj_km_num(&s, -1, 1, &a) && mdj_km_end(*s) && a;
      if (ok) {
        *(j ? &k->jog_dir : &k->browse_dir) = (int8_t)a;
        k->browse_named |= !j;
      }
      return ok ? 1 : -1;
    }
  }
  const char *eq = strchr(s, '=');
  int key = 0;
  if (!eq)
    return 0;
  while (key < K__N && (strncmp(s, mdj_key_names[key], (size_t)(eq - s)) || mdj_key_names[key][eq - s]))
    key++;
  if (key == K__N)
    return 0;
  const char *v = eq + 1;
  /* NAME=- (then a blank, '#', or nothing) */
  if (v[0] == '-' && mdj_km_end(v[1])) {
    mdj_key_set(k, key, -1, 0, MDJ_LADDER_WIN);
    k->named[key] = 1;
    return 1;
  }
  /* NAME=SHIFT+Bbank:centre[:window] */
  int sh = !strncmp(v, "SHIFT+", 6);
  v += sh * 6;
  if (*v == 'B' || *v == 'b') {
    v++;
    ok = mdj_km_num(&v, 0, 2, &a) && *v++ == ':' && mdj_km_num(&v, 0, 65535, &b);
    if (ok && *v == ':') {
      v++;
      ok = mdj_km_num(&v, 1, 65535, &c);
    }
    if (ok && mdj_km_end(*v)) {
      mdj_key_set(k, key, (int)a, (int)b, (int)c);
      k->layer[key] = (uint8_t)sh;
      k->named[key] = 1;
      return 1;
    }
    return -1;
  }
  if (sh)
    return -1;
  while (*v >= '0' && *v <= '9')
    v++;
  if (v > eq + 1 && *v == ':') {
    if (old)
      (*old)++;
    return -2;
  }
  return -1;
}

/* returns the overrides applied; *old (if given) counts the lines in the old NAME=word:bit form. led (if given) is
 * handed each line that starts LED_ (mdj_led_map_line, mdj_lights.h: 1 applied, 0 an LED it does not know, -1 a value
 * it does not read), and its refusals are logged here, under the same cap as the keys'. Without it LED_ lines are
 * passed over (the calibration tool). The notices of overlong lines have a cap of their own: such a line may well be
 * applied, and does not use up the refusals' 20 */
static inline int mdj_keymap_load(mdj_keymap_t *k, const char *path, int *old, int (*led)(const char *line)) {
  if (old) {
    *old = 0;
  }
  FILE *f = fopen(path, "r");
  if (!f)
    return 0;
  {
    /* UTF-16 (Notepad's "Unicode"): its NULs end every line at once */
    int c0 = getc(f), c1 = getc(f);
    if ((c0 == 0xFF && c1 == 0xFE) || (c0 == 0xFE && c1 == 0xFF)) {
      fprintf(
          stderr,
          "keymap: MDJ_KEYMAP.txt is UTF-16 (Notepad's \"Unicode\"): save it as UTF-8 or ANSI; nothing in it is read\n");
      fclose(f);
      return 0;
    }
    rewind(f);
  }
  static const char *const why[3] = {"not a key the player knows", "a value the player does not read",
                                     "the old NAME=word:bit form"};
  char line[128];
  int n = 0, bad = 0, cuts = 0;
  for (int ln = 1;; ln++) {
    int L = 0, c, cut = 0;
    /* one line; past 127 characters the rest of it is discarded */
    while ((c = getc(f)) != EOF && c != '\n' && c != '\r') {
      if (L < (int)sizeof line - 1)
        line[L++] = (char)c;
      else
        cut = 1;
    }
    /* CRLF, or a lone CR (an old Mac editor's) */
    if (c == '\r') {
      int d = getc(f);
      if (d != '\n' && d != EOF)
        ungetc(d, f);
    }
    if (c == EOF && !L && !cut)
      break;
    if (ln > 1000) {
      fprintf(stderr, "keymap: MDJ_KEYMAP.txt has more than 1000 lines: the rest is not read\n");
      break;
    }
    line[L] = 0;
    /* a UTF-8 BOM (Notepad): line 1 begins behind it */
    char *s = line + (ln == 1 && L >= 3 && !memcmp(line, "\xEF\xBB\xBF", 3) ? 3 : 0);
    if (cut) {
      /* back to its last blank or '#': no value is cut short */
      char *q = s + strlen(s);
      while (q > s && q[-1] != ' ' && q[-1] != '\t' && q[-1] != '#')
        q--;
      *(q > s ? q - 1 : s) = 0;
      if (++cuts <= 20)
        fprintf(stderr, "keymap: MDJ_KEYMAP.txt line %d is longer than %d characters: the rest of it is ignored\n", ln,
                (int)sizeof line - 1);
    }
    while (*s == ' ' || *s == '\t')
      s++;
    /* blank lines and comments */
    if (*s == 0 || *s == '#')
      continue;
    char *e = strchr(s, '='); /* NAME = value: the blanks around the '=' go */
    if (e) {
      char *a = e, *b = e + 1;
      while (a > s && (a[-1] == ' ' || a[-1] == '\t'))
        a--;
      while (*b == ' ' || *b == '\t')
        b++;
      *a++ = '=';
      memmove(a, b, strlen(b) + 1);
    }
    /* the LED map's own lines (mdj_lights.h) */
    int isled = !strncmp(s, "LED_", 4);
    if (isled && !led)
      continue;
    int r = isled ? led(s) : mdj_keymap_line(k, s, old);
    if (r == 1) {
      n++;
      continue;
    }
    if (++bad <= 20)
      fprintf(stderr, "keymap: MDJ_KEYMAP.txt line %d ignored (%s): %.60s\n", ln, why[-r], s);
  }
  if (bad > 20)
    fprintf(stderr, "keymap: MDJ_KEYMAP.txt: %d more line(s) ignored, not logged\n", bad - 20);
  if (cuts > 20)
    fprintf(stderr, "keymap: MDJ_KEYMAP.txt: %d more line(s) longer than %d characters, not logged\n", cuts - 20,
            (int)sizeof line - 1);
  /* the map after the file, every pair: the file against itself and against the defaults that were there before it. On
   * the unit the type's own defaults are filled in after this, and mdj_keymap_unit judges those (k->loaded) */
  mdj_keymap_overlaps(k, ~(uint64_t)0);
  k->loaded = 1;
  fclose(f);
  return n;
}

/* the stock app's test, |centre - adc| < window (cdmp_next FUN_0005d50c): for the input decode and the calibration
 * label alike */
static inline int mdj_key_in(const mdj_keymap_t *k, int key, int bank, int adc) {
  int d = adc - (int)k->centre[key];
  return k->bank[key] == bank && (d < 0 ? -d : d) < (int)k->win[key];
}

/* the key's button is down in this record, SHIFT aside: its bank's word, in its window */
static inline int mdj_key_pos(const mdj_keymap_t *k, const mdj_input_t *in, int key) {
  /* idle, or not a word of this bank */
  int b = k->bank[key];
  if (b < 0)
    return 0;
  uint32_t w = in->keys[b];
  if (w == MDJ_LADDER_NONE || (w >> 16) != (uint32_t)b)
    return 0;
  return mdj_key_in(k, key, b, (int)(w & 0xffffu));
}

/* the key a press with this record's SHIFT gives (the SHIFT layer, layer[]): a shifted key only with SHIFT; with SHIFT
 * a plain key only when no shifted key holds the reading and, on the MDJ-900, its button has no SHIFT label
 * (mdj_900_shl). The player takes it when the button goes down */
static inline int mdj_key_down(const mdj_keymap_t *k, const mdj_input_t *in, int key) {
  int b = k->bank[key];
  if (!mdj_key_pos(k, in, key))
    return 0;
  if (k->layer[key] || !in->shift_down)
    return k->layer[key] ? in->shift_down : 1;
  for (int j = 0; j < K__N; j++)
    if (k->layer[j] && k->bank[j] == b && mdj_key_pos(k, in, j))
      return 0;
  int adc = (int)(in->keys[b] & 0xffffu);
  for (unsigned i = 0; k->panel && i < sizeof mdj_900_shl / sizeof *mdj_900_shl; i++) {
    int e = mdj_900_shl[i], d = adc - (e & 4095);
    if (e >> 14 == b && (d < 0 ? -d : d) < (e & 8192 ? 70 : MDJ_LADDER_WIN))
      return 0;
  }
  return 1;
}

/* the plain key at a bank's ladder reading (the calibration tool's label), or -1 */
static inline int mdj_key_at(const mdj_keymap_t *k, int bank, int adc) {
  for (int i = 0; i < K__N; i++)
    if (!k->layer[i] && mdj_key_in(k, i, bank, adc))
      return i;
  return -1;
}
#endif
