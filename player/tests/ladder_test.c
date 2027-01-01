/* ladder_test — the buttons as the driver reports them: three resistor ladders (HARDWARE-ABI, Addendum 57), decoded by
 * mdj_keymap.h (Addendum 58). keys[b] is 0xFFFFFFFF with no button of bank b down, else (b<<16)|adc. Before the fix the
 * keymap took the words for bits: at idle every mapped key read as held, and a press released and pressed others
 * (FINDINGS Addendum 57: phantom presses, with a track loaded cue writes to the stick). Addendum 58's review: the
 * window is the stock app's |adc - centre| < 40 (F39); MDJ_KEYMAP.txt's NAME=- holds when the unit type's defaults come
 * after the file, as on the device (F6); the jog's 1024 only on the SSP1 unit types (F38); the file as people write it
 * — a BOM, CRLF or a lone CR, tabs, blanks around the '=', overlong lines, trailing junk, numbers out of range — with
 * every refused line logged by its number, LED lines too, under one cap, and the overlong-line notices under their own
 * (F22); the state before the first record is idle, not bank 0 at ADC 0 (F36); two keys one reading presses both are
 * logged (the sixth review's input-4), exactly when some reading does (|c1 - c2| <= w1 + w2 - 2), also for the keys
 * mdj_keymap_unit fills in after the file (the seventh review's input-2). The test player's part C: the MDJ-900's jog
 * 3840 a platter turn (0x05/0x0d; the MDJ-1000's 1024 as before) and its BROWSE knob turned the other way by default
 * (BROWSE_DIR -1), the file's BROWSE_DIR= holding in either order ([1], [3], [7]). The loads and unit calls whose log
 * is checked run in a child process (run_logged), so that a crash or a sanitizer report inside one reaches the test's
 * own stderr, the gate's log, and not only the captured file.
 *   ladder_test   (TMPDIR for the MDJ_KEYMAP.txt files it writes; exit code 1 when a check fails) */
#include "common/mdj_keymap.h"
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "check.h"

static void rec(uint8_t *r, int bank, int adc) {
  /* idle ladders, SHIFT and EJECT up */
  memset(r, 0, MDJ_KEYB_REC);
  memset(r, 0xff, 12);
  r[30] = 1;
  r[32] = 1;
  if (bank >= 0) {
    uint8_t *q = r + 4 * bank;
    q[0] = (uint8_t)adc;
    q[1] = (uint8_t)(adc >> 8);
    q[2] = (uint8_t)bank;
    q[3] = 0;
  }
}

static int down_keys(const mdj_keymap_t *k, const mdj_input_t *in, char *names, size_t cap) {
  int n = 0;
  names[0] = 0;
  for (int i = 0; i < K__N; i++) {
    if (mdj_key_down(k, in, i)) {
      n++;
      size_t l = strlen(names);
      snprintf(names + l, cap - l, "%s%s", l ? " " : "", mdj_key_names[i]);
    }
  }
  return n;
}

static int press(const mdj_keymap_t *k, int bank, int adc, int key) {
  uint8_t r[MDJ_KEYB_REC];
  mdj_input_t in;
  rec(r, bank, adc);
  mdj_input_decode(r, &in);
  return mdj_key_down(k, &in, key);
}

static int presses_any(const mdj_keymap_t *k, int bank, int adc) {
  uint8_t r[MDJ_KEYB_REC];
  mdj_input_t in;
  char nm[512];
  rec(r, bank, adc);
  mdj_input_decode(r, &in);
  return down_keys(k, &in, nm, sizeof nm);
}

static const char *map_path(void) {
  static char p[512];
  const char *td = getenv("TMPDIR");
  snprintf(p, sizeof p, "%s/ladder_test_%d.txt", td && *td ? td : "/tmp", (int)getpid());
  return p;
}

static const char *write_raw(const char *t, size_t len) {
  const char *p = map_path();
  FILE *f = fopen(p, "wb");
  if (f) {
    fwrite(t, 1, len, f);
    fclose(f);
  }
  return p;
}

static const char *write_map(const char *text) {
  return write_raw(text, strlen(text));
}

/* mdj_keymap_load (t: the file's bytes, or none when t is 0), then mdj_keymap_unit (unit >= 0, or none), in a child
 * process, its stderr (the player's log) captured in logbuf; the keymap comes back through a pipe. A call that does not
 * return (a crash, a sanitizer report) has its capture printed on the test's stderr, and the test stops */
static char logbuf[16384];

static int run_logged(mdj_keymap_t *k, const char *t, size_t len, int *old, int (*led)(const char *), int unit) {
  const char *p = t ? write_raw(t, len) : map_path();
  char lp[600];
  snprintf(lp, sizeof lp, "%s.log", p);

  struct {
    mdj_keymap_t k;
    int n, old;
  } r;

  int pf[2];
  if (pipe(pf) != 0) {
    perror("pipe");
    exit(99);
  }
  fflush(stdout);
  fflush(stderr);
  pid_t pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(99);
  }
  if (pid == 0) {
    close(pf[0]);
    int fd = open(lp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
      dup2(fd, 2);
      close(fd);
    }
    memset(&r, 0, sizeof r);
    r.k = *k;
    if (t)
      r.n = mdj_keymap_load(&r.k, p, old ? &r.old : 0, led);
    if (unit >= 0)
      mdj_keymap_unit(&r.k, unit);
    fflush(stderr);
    _exit(write(pf[1], &r, sizeof r) == (ssize_t)sizeof r ? 0 : 97);
  }
  close(pf[1]);
  ssize_t got = read(pf[0], &r, sizeof r);
  close(pf[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  FILE *f = fopen(lp, "r");
  size_t gl = f ? fread(logbuf, 1, sizeof logbuf - 1, f) : 0;
  if (f)
    fclose(f);
  logbuf[gl] = 0;
  unlink(lp);
  if (got != (ssize_t)sizeof r || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
    fprintf(stderr, "ladder_test: mdj_keymap_%s did not return (wait status 0x%x); its log:\n%s\n", t ? "load" : "unit",
            (unsigned)st, logbuf);
    exit(98);
  }
  *k = r.k;
  if (old)
    *old = r.old;
  return r.n;
}

static int load_logged(mdj_keymap_t *k, const char *t, size_t len, int *old, int (*led)(const char *)) {
  return run_logged(k, t, len, old, led, -1);
}

/* mdj_keymap_unit alone, its log in logbuf */
static void unit_logged(mdj_keymap_t *k, int unit) {
  run_logged(k, 0, 0, 0, 0, unit);
}

static int logged(int ln) {
  char s[64];
  snprintf(s, sizeof s, "MDJ_KEYMAP.txt line %d ignored (", ln);
  return strstr(logbuf, s) != 0;
}

/* a check of a file that was read: where it fails, the log stands below it */
#define CHECK_LOG(condition, ...)  \
  do {                             \
    CHECK(condition, __VA_ARGS__); \
    if (!check_holds)              \
      printf("%s\n", logbuf);      \
  } while (0)

static int log_lines(void) {
  int n = 0;
  for (const char *c = logbuf; *c; c++)
    n += *c == '\n';
  return n;
}

static int load_text(mdj_keymap_t *k, const char *t) {
  return load_logged(k, t, strlen(t), 0, 0);
}

/* the readings 0..65535 at which keys x and y are both down, by the decode's own test (mdj_key_in), on x's bank */
static int both_down(const mdj_keymap_t *k, int x, int y) {
  int n = 0;
  if (k->bank[x] < 0)
    return 0;
  for (int adc = 0; adc <= 65535; adc++)
    n += mdj_key_in(k, x, k->bank[x], adc) && mdj_key_in(k, y, k->bank[x], adc);
  return n;
}

/* the LED map's hook, as the player passes mdj_led_map_line: 1 for the two lines it takes, exactly as written there
 * (the leading blanks, the blanks around the '=' and the CR gone), 0 for an LED it does not know, -1 for anything else
 * (a value it does not read) */
static int led_stub(const char *line) {
  return !strcmp(line, "LED_OK=1") || !strcmp(line, "LED_OK=3") ? 1 : !strncmp(line, "LED_BAD", 7) ? 0 : -1;
}

/* the MDJ-900's 30 ladder buttons as measured on the first unit (HARDWARE-ABI's table, FINDINGS Addendum 60 §4: unit
 * type 0x0d, one press each, the readings while down), the key a press gives and the key a press with SHIFT held gives
 * (-1: nothing; a button without a SHIFT label gives its own key, SHIFT its modifier) */
typedef struct {
  const char *label;
  int bank, lo, hi, plain, shifted;
} button_t;

static const button_t t900[30] = {{"CUE", 0, 6, 11, K_CUE, K_CUE},
                                  {"SEARCH back", 0, 275, 281, K_SEARCH_BACK, K_SYNC},
                                  {"TRACK SEARCH back", 0, 535, 555, K_TRACK_SEARCH_BACK, K_TIME_MODE},
                                  {"REV", 0, 797, 843, K_DIR_REVERSE, K_WAVE},
                                  {"HOT CUE 4", 0, 1061, 1065, K_HOT4, K_HOT4},
                                  {"HOT CUE 3", 0, 1311, 1319, K_HOT3, K_HOT3},
                                  {"HOT CUE 2", 0, 1583, 1590, K_HOT2, K_HOT2},
                                  {"HOT CUE 1", 0, 1835, 1864, K_HOT1, K_HOT1},
                                  {"VINYL", 0, 2085, 2093, K_VINYL, K_QUANTIZE},
                                  {"KEYLOCK", 0, 2334, 2344, K_MASTER_TEMPO, K_AUTO_CUE},
                                  {"PITCH BEND -", 0, 2583, 2591, K_PITCH_BEND_DOWN, K_TEMPO_RANGE},
                                  {"BROWSE push", 1, 530, 531, K_BROWSE_PUSH, K_BROWSE_PUSH},
                                  {"BACK", 1, 1305, 1311, K_BACK, -1},
                                  {"SETTINGS", 1, 1577, 1583, -1, -1},
                                  {"SOURCE SELECT USB", 1, 1829, 1835, K_USB, K_USB},
                                  {"MIDI", 1, 2085, 2089, -1, -1},
                                  {"LINK", 1, 2333, 2339, K_LINK, K_LINK},
                                  {"BPM TAP", 1, 2585, 2589, -1, -1},
                                  {"PITCH BEND +", 1, 2829, 2839, K_PITCH_BEND_UP, -1},
                                  {"PLAY/PAUSE", 2, 1, 4, K_PLAY, K_PLAY},
                                  {"SEARCH forward", 2, 277, 281, K_SEARCH_FWD, K_MASTER},
                                  {"TRACK SEARCH forward", 2, 535, 539, K_TRACK_SEARCH_FWD, -1},
                                  {"LOOP IN", 2, 796, 803, K_LOOP_IN, K_LOOP_HALF},
                                  {"LOOP OUT", 2, 1059, 1064, K_LOOP_OUT, K_LOOP_DOUBLE},
                                  {"RELOOP", 2, 1311, 1318, K_RELOOP, K_LOOP_ROLL},
                                  {"AUTO LOOP 2", 2, 1581, 1587, K_AUTO_LOOP_2, K_AUTO_LOOP_1_8},
                                  {"AUTO LOOP 4", 2, 1835, 1839, K_AUTO_LOOP_4, K_AUTO_LOOP_1_4},
                                  {"AUTO LOOP 8", 2, 2089, 2093, K_AUTO_LOOP_8, K_AUTO_LOOP_1_2},
                                  {"AUTO LOOP 16", 2, 2335, 2343, K_AUTO_LOOP_16, K_AUTO_LOOP_1},
                                  {"SLIP", 2, 2585, 2589, K_SLIP, K_SLIP}};

/* ... and SHIFT held (its level 0) */
static void recs(uint8_t *r, int bank, int adc, int shift) {
  rec(r, bank, adc);
  if (shift)
    r[32] = 0;
}

/* every reading of every button in tb, SHIFT up and held: exactly the key tb says (by the decode, mdj_key_down), or
 * none */
static int panel_ok(const mdj_keymap_t *m, const button_t *tb) {
  int ok = 1;
  uint8_t r[MDJ_KEYB_REC];
  mdj_input_t in;
  char nm[512];
  for (int i = 0; i < 30; i++)
    for (int adc = tb[i].lo; adc <= tb[i].hi; adc++)
      for (int s = 0; s < 2; s++) {
        int want = s ? tb[i].shifted : tb[i].plain;
        recs(r, tb[i].bank, adc, s);
        mdj_input_decode(r, &in);
        int n = down_keys(m, &in, nm, sizeof nm);
        if (want < 0 ? n != 0 : (n != 1 || !mdj_key_down(m, &in, want))) {
          if (ok)
            printf("    %s, bank %d adc %d%s: %s (%d down), not %s\n", tb[i].label, tb[i].bank, adc,
                   s ? " with SHIFT" : "", nm, n, want < 0 ? "nothing" : mdj_key_names[want]);
          ok = 0;
        }
      }
  return ok;
}

/* the map as the defaults were before the MDJ-900's panel (Addendum 58), written out here: the hot cues, VINYL, MASTER
 * TEMPO, SLIP on every unit, the loop keys and the jog's 1024 on 0x01/0x05/0x09/0x0d; every key plain */
static int same_as_before(const mdj_keymap_t *m, int unit) {
  mdj_keymap_t r;
  int ok = 1, ssp1 = unit == 0x01 || unit == 0x05 || unit == 0x09 || unit == 0x0d;

  static const struct {
    int key, bank, centre;
  } d[10] = {{K_HOT1, 0, 1835},     {K_HOT2, 0, 1585},         {K_HOT3, 0, 1315}, {K_HOT4, 0, 1065},
             {K_VINYL, 0, 2095},    {K_MASTER_TEMPO, 0, 2345}, {K_SLIP, 2, 2595}, {K_LOOP_IN, 2, 805},
             {K_LOOP_OUT, 2, 1065}, {K_RELOOP, 2, 1315}};

  for (int i = 0; i < K__N; i++) {
    r.bank[i] = -1;
    r.centre[i] = 0;
    r.win[i] = 40;
    r.layer[i] = 0;
  }
  for (int i = 0; i < (ssp1 ? 10 : 7); i++) {
    r.bank[d[i].key] = (int8_t)d[i].bank;
    r.centre[d[i].key] = (uint16_t)d[i].centre;
  }
  for (int i = 0; i < K__N; i++)
    if (m->bank[i] != r.bank[i] || m->centre[i] != r.centre[i] || m->win[i] != r.win[i] || m->layer[i] != r.layer[i]) {
      ok = 0;
      printf("    unit 0x%x: %s differs\n", (unsigned)unit, mdj_key_names[i]);
    }
  return ok && m->jog_ticks == (ssp1 ? 1024 : 2048) && m->browse_dir == 1 && m->jog_dir == 1 && !m->panel;
}

int main(void) {
  uint8_t r[MDJ_KEYB_REC];
  mdj_input_t in;
  char names[512];
  mdj_keymap_t k;
  mdj_keymap_default(&k);
  mdj_keymap_unit(&k, 0x05);
  printf("[1] idle and pressed, the MDJ-900's defaults (unit type 0x05)\n");
  rec(r, -1, 0);
  mdj_input_decode(r, &in);
  int n = down_keys(&k, &in, names, sizeof names);
  CHECK(n == 0, "an idle record (every ladder 0xFFFFFFFF): no key down (%d: %s)", n, names);

  static const struct {
    int key, bank, centre;
  } def[] = {{K_HOT1, 0, 1835},     {K_HOT2, 0, 1585},         {K_HOT3, 0, 1315}, {K_HOT4, 0, 1065},
             {K_VINYL, 0, 2095},    {K_MASTER_TEMPO, 0, 2345}, {K_SLIP, 2, 2595}, {K_LOOP_IN, 2, 805},
             {K_LOOP_OUT, 2, 1065}, {K_RELOOP, 2, 1315}};

  int good = 1;
  for (unsigned i = 0; i < sizeof def / sizeof *def; i++) {
    int ok = 1;
    for (int d = -39; d <= 39; d += 39) {
      rec(r, def[i].bank, def[i].centre + d);
      mdj_input_decode(r, &in);
      n = down_keys(&k, &in, names, sizeof names);
      ok &= n == 1 && mdj_key_down(&k, &in, def[i].key);
    }
    for (int d = -40; d <= 40; d += 80) {
      rec(r, def[i].bank, def[i].centre + d);
      mdj_input_decode(r, &in);
      ok &= !mdj_key_down(&k, &in, def[i].key);
    }
    if (!ok) {
      good = 0;
      printf("    %s at bank %d centre %d: wrong\n", mdj_key_names[def[i].key], def[i].bank, def[i].centre);
    }
  }
  CHECK(
      good,
      "each of the 10 default keys: down alone within +-39 of its centre on its bank, not at +-40 (the stock app's |adc - centre| < 40; the player had <= 40: review F39)");
  rec(r, 1, 2087);
  mdj_input_decode(r, &in);
  n = down_keys(&k, &in, names, sizeof names);
  CHECK(
      n == 0,
      "a button the defaults do not name (bank 1, adc 2087: MIDI, no function yet; bank 1 at 540 was the one, and is BROWSE's push on the MDJ-900 now; 1832, SOURCE SELECT USB, since test player 6i USB): nothing (%d)",
      n);
  rec(r, 0, 0);
  mdj_input_decode(r, &in);
  n = down_keys(&k, &in, names, sizeof names);
  CHECK(
      n == 1 && mdj_key_down(&k, &in, K_CUE),
      "bank 0 at adc 0 (a play-control button of the stock app's): the MDJ-900's CUE now (0:8), nothing else (%d: %s)",
      n, names);
  {
    uint32_t w = 0x0000072b;
    memset(r, 0xff, 12);
    memcpy(r + 4, &w, 4);
    r[30] = 1;
    r[32] = 1;
    mdj_input_decode(r, &in);
    n = down_keys(&k, &in, names, sizeof names);
    CHECK(n == 0, "a word in bank 1's place tagged bank 0 (adc 1835): not taken for HOT1 (%d)", n);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    mdj_keymap_unit(&m, 0x15);
    rec(r, 2, 805);
    mdj_input_decode(r, &in);
    CHECK(!mdj_key_down(&m, &in, K_LOOP_IN) && m.bank[K_LOOP_IN] < 0 && m.bank[K_HOT1] == 0,
          "unit type 0x15 (its bank 2 holds other buttons): no LOOP IN there, the hot cues as on every unit");
  }
  CHECK(
      mdj_key_at(&k, 0, 1840) == K_HOT1 && mdj_key_at(&k, 1, 540) == K_BROWSE_PUSH &&
          mdj_key_at(&k, 1, 1832) == K_USB && mdj_key_at(&k, 1, 2336) == K_LINK && mdj_key_at(&k, 1, 2087) < 0,
      "the calibration tool's label: bank 0 adc 1840 is HOT1, bank 1 adc 540 BROWSE_PUSH (the MDJ-900's), 1832 USB and 2336 LINK (since test player 6i), 2087 (MIDI) is not mapped");
  CHECK(mdj_key_at(&k, 0, 1835 + 39) == K_HOT1 && mdj_key_at(&k, 0, 1835 - 39) == K_HOT1 &&
            mdj_key_at(&k, 0, 1835 + 40) < 0 && mdj_key_at(&k, 0, 1835 - 40) < 0,
        "the label's edge is the decode's: HOT1 at 1835+-39, nothing at +-40");
  {
    mdj_keymap_t m;
    int ok = 1;
    mdj_keymap_default(&m);
    ok &= m.jog_ticks == 2048;
    static const int ssp1[] = {0x01, 0x05, 0x09, 0x0d}, other[] = {0x11, 0x15, 0, -1};
    for (int i = 0; i < 4; i++) {
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, ssp1[i]);
      ok &= m.jog_ticks == (ssp1[i] == 0x05 || ssp1[i] == 0x0d ? 3840 : 1024);
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, other[i]);
      ok &= m.jog_ticks == 2048;
    }
    CHECK(
        ok && k.jog_ticks == 3840 && MDJ_JOG_900 == 3840,
        "the jog: 3840 counts a platter turn on the MDJ-900, 0x05/0x0d (the stock app's figure; the first unit measured +3,822: test player C), 1024 on 0x01/0x09 (the SSP1 sensor's unwrap; UNVERIFIED per platter turn), 2048 (Addendum 57's) on 0x11/0x15 and an unknown type (review F38)");
  }

  printf("[2] MDJ_KEYMAP.txt (here the unit type first, then the file: a stick put in after the start)\n");
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    mdj_keymap_unit(&m, 0x05);
    int old = -1;
    static const char t[] =
        "# calibrated on the unit\nPLAY=B2:0\nCUE=B0:0:30\nHOT1=-\nSYNC=B1:2845:70\nLOOP_IN=0:3\nPLAY\nNOSUCH=B0:12\nJOG=1000\nPITCH=-390:6:401\n";
    int n2 = load_logged(&m, t, sizeof t - 1, &old, 0);
    CHECK(n2 == 6 && old == 1, "6 lines applied, 1 in the old word:bit form ignored and counted (applied %d, old %d)",
          n2, old);
    CHECK(press(&m, 2, 20, K_PLAY) && press(&m, 2, 39, K_PLAY) && !press(&m, 2, 40, K_PLAY) &&
              !press(&m, 0, 30, K_CUE) && press(&m, 0, 29, K_CUE),
          "PLAY=B2:0 (window 40 by default) down at bank 2 adc 20 and 39, not 40; CUE=B0:0:30 down at 29, not at 30");
    CHECK(!press(&m, 0, 1835, K_HOT1) && m.bank[K_HOT1] < 0, "HOT1=- unmaps the default");
    CHECK(press(&m, 1, 2845 + 69, K_SYNC) && !press(&m, 1, 2845 + 70, K_SYNC),
          "SYNC=B1:2845:70 (the stock app's window at that position): down at +69, not at +70");
    CHECK(m.bank[K_LOOP_IN] == 2 && m.centre[K_LOOP_IN] == 805,
          "LOOP_IN=0:3 (the old form) left the default as it was");
    CHECK(m.jog_ticks == 1000 && m.pitch_min == -390 && m.pitch_mid == 6 && m.pitch_max == 401,
          "JOG= and PITCH= as before");
    CHECK_LOG(
        logged(6) && strstr(logbuf, "line 6 ignored (the old NAME=word:bit form): LOOP_IN=0:3\n") && logged(7) &&
            logged(8) && strstr(logbuf, "line 8 ignored (not a key the player knows): NOSUCH=B0:12\n") &&
            strstr(logbuf,
                   "keymap: SYNC and PITCH_BEND_UP overlap at bank 1 (2845, 2834): one button presses both\n") &&
            log_lines() == 4,
        "the three lines it cannot use are logged by number, the comment and the six it applied are not (review F22); SYNC=B1:2845:70 lands on the MDJ-900's PITCH BEND + (1:2834, window 70), logged as an overlap");
  }

  printf("[3] NAME=- in the device's order: the file at the mount, then the unit type's defaults (review F6)\n");
  {
    static const char um[] = "LOOP_IN=-\nLOOP_OUT=-\nRELOOP=-\nHOT1=-\nJOG=1000\n";
    mdj_keymap_t d, s;
    mdj_keymap_default(&d);
    int nd = mdj_keymap_load(&d, write_map(um), 0, 0);
    mdj_keymap_unit(&d, 0x05);
    mdj_keymap_default(&s);
    mdj_keymap_unit(&s, 0x05);
    int ns = mdj_keymap_load(&s, write_map(um), 0, 0);
    int okd = nd == 5, oks = ns == 5;

    static const struct {
      int key, bank, adc;
    } at[] = {{K_LOOP_IN, 2, 805}, {K_LOOP_OUT, 2, 1065}, {K_RELOOP, 2, 1315}, {K_HOT1, 0, 1835}};

    for (int i = 0; i < 4; i++) {
      okd &= d.bank[at[i].key] < 0 && !presses_any(&d, at[i].bank, at[i].adc);
      oks &= s.bank[at[i].key] < 0 && !presses_any(&s, at[i].bank, at[i].adc);
    }
    okd &= d.jog_ticks == 1000;
    oks &= s.jog_ticks == 1000;
    CHECK(
        okd,
        "default, MDJ_KEYMAP.txt with LOOP_IN=- LOOP_OUT=- RELOOP=- HOT1=- JOG=1000, then unit 0x05 (main() on the unit): all four still unmapped, B2:805/1065/1315 and B0:1835 press nothing, the jog 1000");
    CHECK(oks, "default, unit 0x05, then the same file (a stick put in later): the same");
    mdj_keymap_default(&d);
    mdj_keymap_load(&d, write_map("LOOP_IN=B2:900\n"), 0, 0);
    mdj_keymap_unit(&d, 0x05);
    CHECK(
        press(&d, 2, 900, K_LOOP_IN) && !press(&d, 2, 805, K_LOOP_IN) && d.bank[K_LOOP_OUT] == 2 &&
            d.centre[K_LOOP_OUT] == 1065 && d.bank[K_RELOOP] == 2 && d.jog_ticks == 3840,
        "in the device's order a remap holds (LOOP_IN=B2:900, not 805) and the keys the file does not name get the unit's defaults (LOOP OUT, RELOOP, the MDJ-900's jog, 3840)");
  }

  printf("[4] the file as people write it on a PC (review F22)\n");
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] = "\xEF\xBB\xBFPLAY=B2:0\r\nCUE=B0:0\r\n";
    int n4 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK(n4 == 2 && m.bank[K_PLAY] == 2 && m.centre[K_PLAY] == 0 && m.bank[K_CUE] == 0 && press(&m, 2, 0, K_PLAY) &&
              press(&m, 0, 0, K_CUE) && !logbuf[0],
          "a UTF-8 BOM (Notepad) and CRLF: both lines applied, PLAY=B2:0 on line 1 too (the BOM hid it: applied %d)",
          n4);
  }
  {
    /* UTF-16LE with its BOM */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    char u[64];
    size_t ul = 0;
    u[ul++] = (char)0xFF;
    u[ul++] = (char)0xFE;
    for (const char *c = "PLAY=B2:0\r\nCUE=B0:0\r\n"; *c; c++) {
      u[ul++] = *c;
      u[ul++] = 0;
    }
    int n5 = load_logged(&m, u, ul, 0, 0);
    CHECK_LOG(
        n5 == 0 && m.bank[K_PLAY] < 0 && m.bank[K_CUE] < 0 && strstr(logbuf, "MDJ_KEYMAP.txt is UTF-16") &&
            log_lines() == 1,
        "a UTF-16 file (Notepad's \"Unicode\"): nothing read, and one log line saying how to save it (applied %d)", n5);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] = "PLAY=B2:0\rCUE=B0:0\rNOSUCH=B0:5\rHOT1=-\rHOT2=-\r\nZOOM=B0:x\nHOT3=-";
    int n4 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK_LOG(
        n4 == 5 && m.bank[K_PLAY] == 2 && m.bank[K_CUE] == 0 && m.bank[K_HOT1] < 0 && m.bank[K_HOT2] < 0 &&
            m.bank[K_HOT3] < 0 && logged(3) && logged(6) && log_lines() == 2,
        "a lone CR ends a line (an old Mac editor's), mixed with CRLF and LF: five applied, lines 3 and 6 logged by their numbers (the file read as one line, its first value only: applied %d)",
        n4);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] =
        "HOT1 =B0:1830\nHOT2= B0:1580\n\tHOT3 \t=\t B0:1310:30 # the third\nHOT4 = -\nPITCH = -380:5:390\nJOG =1200\nLED_OK = 1\nSYNC= =B1:100\n";
    int n4 = load_logged(&m, t, sizeof t - 1, 0, led_stub);
    CHECK_LOG(
        n4 == 7 && m.bank[K_HOT1] == 0 && m.centre[K_HOT1] == 1830 && m.centre[K_HOT2] == 1580 &&
            m.centre[K_HOT3] == 1310 && m.win[K_HOT3] == 30 && m.bank[K_HOT4] < 0 && m.pitch_min == -380 &&
            m.pitch_mid == 5 && m.pitch_max == 390 && m.jog_ticks == 1200 && m.bank[K_SYNC] < 0 && logged(8) &&
            log_lines() == 1,
        "blanks around the '=' (NAME = value; Addendum 58 as reviewed took 'HOT1 =B0:1835', the first fix refused it): applied, PITCH, JOG and an LED line too; 'SYNC= =B1:100' still refused (applied %d)",
        n4);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    char t[1024];
    int L = 0;
    /* line 1 */
    L += snprintf(t + L, sizeof t - L, "# ");
    for (int i = 0; i < 125; i++)
      t[L++] = 'x';
    L += snprintf(t + L, sizeof t - L, "HOT2=B1:540 was the guess\n");
    /* line 2 */
    L += snprintf(t + L, sizeof t - L, "SYNC=B1:2845:70");
    for (int i = 0; i < 120; i++)
      t[L++] = ' ';
    L += snprintf(t + L, sizeof t - L, "# the sync key\n");
    /* line 3 */
    L += snprintf(t + L, sizeof t - L, "SORT=B0:");
    for (int i = 0; i < 130; i++)
      t[L++] = '0';
    L += snprintf(t + L, sizeof t - L, "540\n");
    L += snprintf(t + L, sizeof t - L, "MENU=B1:1315\nZOOM=B0:12x\n"); /* lines 4, 5 */
    int n4 = load_logged(&m, t, (size_t)L, 0, 0);
    CHECK(
        m.bank[K_HOT2] == 0 && m.centre[K_HOT2] == 1585,
        "a comment longer than 127 characters: its tail is not read as a line of its own (HOT2 stays B0:1585, not the tail's B1:540)");
    CHECK(m.bank[K_SYNC] == 1 && m.centre[K_SYNC] == 2845 && m.win[K_SYNC] == 70,
          "a mapping with a long trailing comment: applied (cut back to its last blank)");
    CHECK(m.bank[K_SORT] < 0, "a value the 127 characters cut short is not read (SORT=B0:000...0540 stays unmapped)");
    CHECK_LOG(
        n4 == 2 && m.bank[K_MENU] == 1 && strstr(logbuf, "line 1 is longer than 127 characters") &&
            strstr(logbuf, "line 2 is longer") && strstr(logbuf, "line 3 is longer") && logged(5) && !logged(4),
        "the long lines are logged as such, and the lines after them keep their numbers (line 5's refusal; applied %d)",
        n4);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] = "HOT1=-\t# wrong\nHOT2=-# x\nHOT3=- \nDELETE=-1\nHOT4=-";
    int n4 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK(
        n4 == 4 && m.bank[K_HOT1] < 0 && m.bank[K_HOT2] < 0 && m.bank[K_HOT3] < 0 && m.bank[K_HOT4] < 0 &&
            m.bank[K_DELETE] < 0 && logged(4) && log_lines() == 1,
        "NAME=- before a tab, a '#', a blank and the end of the file: unmapped; DELETE=-1 is not '-' (refused, logged: applied %d)",
        n4);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    /* 20-24: refused */
    static const char t[] =
        /* 1-6: refused */
        "HOT1=B0:0x72b\nSYNC=B0:4294969131\nZOOM=B0:-5\nMENU=B3:100\nTIME_MODE=B1:100:x\nSORT=B0:2095:0\n"
        /* 7-10: applied */
        "BACK=b0:540\nQUANTIZE=B1:65535:1\nMEMORY=B1:2345 # note\nBEAT_LOOP=B1:100\tthe one by the fader\n"
        "BEAT_JUMP_FWD=B1:65536\nBEAT_JUMP_BACK=B1:100:65536\nKEY_UP=B 1:100\nKEY_DOWN=B1:+100\n" /* 11-14: refused */
        "JOG=99\nJOG=1000x\nPITCH=6:0:400\nPITCH=-390:6:401 # measured\nJOG=1500\r\n" /* 15-17 refused, 18-19 applied */
        "PITCH=-391:7:402x\nPITCH=-70000:0:400\nPITCH=-389:5:400:5\nJOG=100001\nHOT2=B0:1590:\n";
    int n4 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK(
        m.bank[K_HOT1] == 0 && m.centre[K_HOT1] == 1835,
        "HOT1=B0:0x72b (trailing junk): refused, HOT1 keeps B0:1835 (sscanf's %%d read centre 0, bank 0's play position)");
    CHECK(m.bank[K_SYNC] < 0, "SYNC=B0:4294969131 (2^32+1835): refused (it wrapped to 1835)");
    CHECK(m.bank[K_ZOOM] < 0 && m.bank[K_MENU] < 0 && m.bank[K_TIME_MODE] < 0 && m.bank[K_SORT] < 0,
          "ZOOM=B0:-5, MENU=B3:100, TIME_MODE=B1:100:x, SORT=B0:2095:0 (a window of 0 never matches): refused");
    CHECK(
        m.bank[K_BACK] == 0 && m.centre[K_BACK] == 540 && m.bank[K_QUANTIZE] == 1 && m.centre[K_QUANTIZE] == 65535 &&
            m.win[K_QUANTIZE] == 1 && m.bank[K_MEMORY] == 1 && m.centre[K_MEMORY] == 2345 && m.bank[K_BEAT_LOOP] == 1 &&
            m.centre[K_BEAT_LOOP] == 100,
        "BACK=b0:540 (a lower-case b), QUANTIZE=B1:65535:1 (the limits), a '#' or a tab and text after the value: applied");
    CHECK(m.bank[K_BEAT_JUMP_FWD] < 0 && m.bank[K_BEAT_JUMP_BACK] < 0 && m.bank[K_KEY_UP] < 0 && m.bank[K_KEY_DOWN] < 0,
          "a centre or window past 65535, a blank inside the value, a sign: refused");
    CHECK(m.jog_ticks == 1500 && m.pitch_min == -390 && m.pitch_mid == 6 && m.pitch_max == 401,
          "JOG=99, JOG=1000x, PITCH=6:0:400 refused; PITCH=-390:6:401 # measured and JOG=1500 with CRLF applied");
    CHECK(
        m.pitch_min == -390 && m.pitch_max == 401 && m.jog_ticks == 1500 && m.centre[K_HOT2] == 1585 &&
            m.win[K_HOT2] == MDJ_LADDER_WIN,
        "after them PITCH=-391:7:402x (trailing junk), PITCH=-70000:0:400 (past 65535), PITCH=-389:5:400:5 (a fourth field), JOG=100001 and HOT2=B0:1590: (a colon and no window): refused, the pitch, the jog and HOT2 as they were");
    int okl = 1;
    for (int ln = 1; ln <= 24; ln++) {
      int want = (ln <= 6) || (ln >= 11 && ln <= 17) || ln >= 20;
      okl &= logged(ln) == want;
    }
    CHECK_LOG(n4 == 6 && okl && log_lines() == 18,
              "applied 6 (%d); each of the 18 refused lines logged with its number, no other", n4);
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] = "LED_OK=1\nHOT1=B0:1830\nLED_BAD=2\n  LED_OK=3\r\nLED_SLIP=x\n";
    int n4 = load_logged(&m, t, sizeof t - 1, 0, led_stub);
    CHECK_LOG(
        n4 == 3 && strstr(logbuf, "MDJ_KEYMAP.txt line 3 ignored (not a key the player knows): LED_BAD=2\n") &&
            strstr(logbuf, "MDJ_KEYMAP.txt line 5 ignored (a value the player does not read): LED_SLIP=x\n") &&
            log_lines() == 2,
        "LED_ lines go to the LED map's hook as written (leading blanks and the CR gone), and what it refuses is logged here with the line's number, as a key line's (applied %d)",
        n4);
    mdj_keymap_default(&m);
    n4 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK(n4 == 1 && !logbuf[0],
          "without the hook (the calibration tool, these tests) LED_ lines are skipped, not logged as refused");
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static char t[40000];
    int L = 0;
    for (int i = 0; i < 30; i++)
      L += snprintf(t + L, sizeof t - L, "junk line %d\n", i);
    load_logged(&m, t, (size_t)L, 0, 0);
    CHECK(log_lines() == 21 && logged(20) && !logged(21) && strstr(logbuf, "10 more line(s) ignored, not logged"),
          "30 lines it cannot use: the first 20 logged, then one line for the rest (the log is RAM on the unit)");
    L = 0;
    for (int i = 0; i < 15; i++)
      L += snprintf(t + L, sizeof t - L, "NOSUCH%d=B0:1\nLED_BAD%d=1\n", i, i);
    mdj_keymap_default(&m);
    load_logged(&m, t, (size_t)L, 0, led_stub);
    CHECK_LOG(
        log_lines() == 21 && logged(20) && !logged(21) && strstr(logbuf, "10 more line(s) ignored, not logged"),
        "15 key lines and 15 LED lines it cannot use: one cap for both, the first 20 logged, then the count (the LED map logged its own refusals, past the cap)");
    L = 0;
    for (int i = 0; i < 25; i++) {
      L += snprintf(t + L, sizeof t - L, "HOT1=B0:%d # ", 1800 + i);
      for (int j = 0; j < 130; j++)
        t[L++] = 'x';
      t[L++] = '\n';
    }
    L += snprintf(t + L, sizeof t - L, "NOSUCH=B0:1\n");
    mdj_keymap_default(&m);
    int n4 = load_logged(&m, t, (size_t)L, 0, 0);
    CHECK_LOG(
        n4 == 25 && m.centre[K_HOT1] == 1824 && logged(26) && strstr(logbuf, "line 20 is longer") &&
            !strstr(logbuf, "line 21 is longer") &&
            strstr(logbuf, "5 more line(s) longer than 127 characters, not logged") &&
            !strstr(logbuf, "ignored, not logged") && log_lines() == 22,
        "25 overlong lines, all applied, then one it cannot use: 20 notices and a count of their own, line 26's refusal logged, nothing counted as ignored (they shared the 20: applied %d)",
        n4);
    L = 0;
    for (int i = 0; i < 1005; i++)
      L += snprintf(t + L, sizeof t - L, "HOT1=-\n");
    mdj_keymap_default(&m);
    n4 = load_logged(&m, t, (size_t)L, 0, 0);
    CHECK(n4 == 1000 && strstr(logbuf, "more than 1000 lines"),
          "a file of more than 1000 lines: the first 1000 are read (applied %d)", n4);
  }

  printf("[5] the state before the first record (review F36)\n");
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    mdj_keymap_load(&m, write_map("CUE=B0:0\nPLAY=B2:0\n"), 0, 0);
    mdj_input_t id, z;
    mdj_input_idle(&id);
    memset(&z, 0, sizeof z);
    CHECK(
        !mdj_key_down(&m, &id, K_CUE) && !mdj_key_down(&m, &id, K_PLAY) && !id.shift_down && !id.eject_down &&
            mdj_key_down(&m, &z, K_CUE),
        "with CUE=B0:0 mapped, mdj_input_idle (the player's a->inp.in before the first read, and the 1 ms reader's previous record) presses nothing; a zeroed record reads as CUE held (the calloc'd state's edge)");
  }
  printf(
      "[6] overlapping windows are logged, the decode unchanged (the sixth review's input-4; its edge, and the keys mdj_keymap_unit fills in: the seventh's input-2)\n");
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    /* SYNC=B0:2345 lands on the MASTER_TEMPO default (2345); CUE=B0:1850 lands inside HOT1's window (1835, both 40) */
    static const char t[] = "SYNC=B0:2345\nCUE=B0:1850\n";
    int n6 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK_LOG(
        n6 == 2 && strstr(logbuf, "keymap: CUE and HOT1 overlap at bank 0 (1850, 1835): one button presses both\n") &&
            strstr(logbuf, "keymap: MASTER_TEMPO and SYNC overlap at bank 0 (2345, 2345): one button presses both\n") &&
            log_lines() == 2,
        "a key on a default's position (SYNC on MASTER_TEMPO) and one inside a default's window (CUE inside HOT1): each logged as an overlapping pair, nothing else (applied %d)",
        n6);
    CHECK(
        press(&m, 0, 2345, K_SYNC) && press(&m, 0, 2345, K_MASTER_TEMPO) && press(&m, 0, 1850, K_CUE) &&
            press(&m, 0, 1850, K_HOT1),
        "the decode is unchanged: B0:2345 presses both SYNC and MASTER_TEMPO, B0:1850 presses both CUE and HOT1 (that is what the log warns of)");
  }
  {
    /* distinct positions: the defaults have no overlaps */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] = "PLAY=B2:0\nCUE=B0:0\n";
    int n6 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK_LOG(
        n6 == 2 && !logbuf[0],
        "a file with distinct positions, onto the default map: no overlap logged (the fix does not false-positive; applied %d)",
        n6);
  }
  {
    /* 7 keys on one bank-1 position (no bank-1 default): 7*6/2 = 21 overlapping pairs */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    static const char t[] =
        "SYNC=B1:5000\nZOOM=B1:5000\nMENU=B1:5000\nBACK=B1:5000\nSORT=B1:5000\nMEMORY=B1:5000\nQUANTIZE=B1:5000\n";
    int n6 = load_logged(&m, t, sizeof t - 1, 0, 0);
    CHECK_LOG(
        n6 == 7 && log_lines() == 21 && strstr(logbuf, "keymap: 1 more overlapping pair(s), not logged\n"),
        "7 keys on one position (21 overlapping pairs): the first 20 logged, then a count (applied %d, log lines %d)",
        n6, log_lines());
  }
  /* the edge (the seventh review's input-2): a key is down while |adc - centre| < win and adc is an integer, so two
   * keys of one bank are both down at some reading exactly when |c1 - c2| <= w1 + w2 - 2. The notice took < w1 + w2,
   * one count wide */
  {
    /* 78 above HOT1 (1835), both windows 40 */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int n6 = load_text(&m, "CUE=B0:1913\n");
    CHECK_LOG(n6 == 1 &&
                  strstr(logbuf, "keymap: CUE and HOT1 overlap at bank 0 (1913, 1835): one button presses both\n") &&
                  log_lines() == 1 && press(&m, 0, 1874, K_CUE) && press(&m, 0, 1874, K_HOT1) &&
                  both_down(&m, K_CUE, K_HOT1) == 1,
              "CUE=B0:1913, 78 above HOT1 (both windows 40): logged, and one reading (1874) presses both");
    mdj_keymap_default(&m);
    n6 = load_text(&m, "CUE=B0:1914\n");
    CHECK_LOG(
        n6 == 1 && !logbuf[0] && both_down(&m, K_CUE, K_HOT1) == 0,
        "CUE=B0:1914, 79 above: not logged, and no reading presses both (the notice logged it: the seventh review's input-2)");
    mdj_keymap_default(&m);
    n6 = load_text(&m, "CUE=B0:1757\n");
    int below = n6 == 1 &&
                strstr(logbuf, "keymap: CUE and HOT1 overlap at bank 0 (1757, 1835): one button presses both\n") &&
                log_lines() == 1 && both_down(&m, K_CUE, K_HOT1) == 1;
    mdj_keymap_default(&m);
    n6 = load_text(&m, "CUE=B0:1756\n");
    CHECK_LOG(below && n6 == 1 && !logbuf[0] && both_down(&m, K_CUE, K_HOT1) == 0,
              "below HOT1 the same: CUE=B0:1757 (78) logged, CUE=B0:1756 (79) not");
  }
  {
    /* two bank-1 keys (no bank-1 default) */
    static const int ws[][2] = {{40, 40}, {70, 40}, {40, 70}, {30, 30}, {1, 1}, {1, 2}, {2, 1}, {1000, 3}};

    struct {
      int c1, w1, c2, w2;
    } cs[80];

    int nc = 0, good = 1, logged = 0;
    /* 3 to 0 counts inside w1 + w2, below and above */
    for (unsigned t = 0; t < sizeof ws / sizeof *ws; t++)
      for (int d = ws[t][0] + ws[t][1] - 3; d <= ws[t][0] + ws[t][1]; d++)
        for (int s = -1; s <= 1; s += 2)
          if (d > 0 || (d == 0 && s < 0)) {
            cs[nc].c1 = 30000;
            cs[nc].w1 = ws[t][0];
            cs[nc].c2 = 30000 + s * d;
            cs[nc].w2 = ws[t][1];
            nc++;
          }
    /* the ends of the reading range */
    for (int w2 = 1; w2 <= 2; w2++) {
      cs[nc].c1 = 0;
      cs[nc].w1 = 65535;
      cs[nc].c2 = 65535;
      cs[nc].w2 = w2;
      nc++;
    }
    for (int i = 0; i < nc; i++) {
      char f[96];
      snprintf(f, sizeof f, "SYNC=B1:%d:%d\nZOOM=B1:%d:%d\n", cs[i].c1, cs[i].w1, cs[i].c2, cs[i].w2);
      mdj_keymap_t m;
      mdj_keymap_default(&m);
      int n6 = load_text(&m, f), both = both_down(&m, K_SYNC, K_ZOOM);
      /* the pair in the key order */
      int note = log_lines() == 1 && strstr(logbuf, "keymap: ZOOM and SYNC overlap at bank 1 (") != 0;
      logged += note;
      if (n6 != 2 || (both > 0) != note || (!note && logbuf[0])) {
        good = 0;
        printf("    SYNC=B1:%d:%d ZOOM=B1:%d:%d: %d reading(s) press both, the notice %s\n", cs[i].c1, cs[i].w1,
               cs[i].c2, cs[i].w2, both,
               note        ? "logged"
               : logbuf[0] ? "wrong"
                           : "not logged");
      }
    }
    CHECK(
        good && nc == 61 && logged == 28,
        "the edge for 8 window pairs (40/40, 70/40, 40/70, 30/30, 1/1, 1/2, 2/1, 1000/3), the second key 3 to 0 counts inside w1 + w2 below and above the first, and at the ends of the reading range (B1:0:65535 with B1:65535:1 and :2): the notice exactly when some reading presses both by the decode's own test, 28 of the %d cases (%d)",
        nc, logged);
  }
  {
    /* what mdj_keymap_unit's k->loaded relies on */
    static const int ut[] = {0x01, 0x05, 0x09, 0x0d, 0x11, 0x15, 0, -1};
    int quiet = 1;
    for (int i = 0; i < 8; i++) {
      mdj_keymap_t m;
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, ut[i]);
      load_text(&m, "# nothing mapped\n");
      quiet &= !logbuf[0];
    }
    CHECK(
        quiet,
        "the defaults overlap nowhere on any unit type (0x01/0x05/0x09/0x0d/0x11/0x15, 0, -1; a file that maps nothing has the load judge every pair), so mdj_keymap_unit has nothing to judge before a file is read");
  }
  /* the keys mdj_keymap_unit fills in (the MDJ-900/1000's loop keys, bank 2 at 805/1065/1315) come after the file on
   * the device: the load cannot judge them, and they were judged only at a later mount (the seventh review's input-2).
   * Since test player 6i (DECISIONS Q274) these run as the MDJ-1000, 0x01, whose fills are the loop keys alone: on the
   * MDJ-900 (0x05, 0x0d) a key the file puts on a built-in button is not applied (mdj_km_panel_wins: [7]), so its fills
   * overlap no key of the file there */
  {
    /* PLAY inside LOOP IN's window (805), CUE inside HOT1's (1835) */
    static const char t[] = "PLAY=B2:840\nCUE=B0:1850\n";
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int n6 = load_text(&m, t);
    CHECK_LOG(
        n6 == 2 && strstr(logbuf, "keymap: CUE and HOT1 overlap at bank 0 (1850, 1835): one button presses both\n") &&
            log_lines() == 1 && m.bank[K_LOOP_IN] < 0,
        "the device's order, the file at the mount first: the load logs CUE inside HOT1, not PLAY at B2:840 (LOOP IN is not in the map yet)");
    unit_logged(&m, 0x01);
    CHECK_LOG(
        m.bank[K_LOOP_IN] == 2 &&
            strstr(logbuf, "keymap: PLAY and LOOP_IN overlap at bank 2 (840, 805): one button presses both\n") &&
            log_lines() == 1 && press(&m, 2, 840, K_PLAY) && press(&m, 2, 840, K_LOOP_IN),
        "then the unit type (0x01: mdj_keymap_unit): PLAY and LOOP_IN logged, CUE and HOT1 not again; B2:840 presses both, the decode unchanged (logged only at a later mount)");
    mdj_keymap_default(&m);
    unit_logged(&m, 0x01);
    int quiet = !logbuf[0];
    n6 = load_text(&m, t);
    CHECK_LOG(
        quiet && n6 == 2 &&
            strstr(logbuf, "keymap: PLAY and LOOP_IN overlap at bank 2 (840, 805): one button presses both\n") &&
            strstr(logbuf, "keymap: CUE and HOT1 overlap at bank 0 (1850, 1835): one button presses both\n") &&
            log_lines() == 2,
        "the unit type first (its defaults alone: nothing logged), then the file (a stick put in later): the load logs both pairs");
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    load_text(&m, "PLAY=B2:883\nCUE=B2:1143\nSYNC=B2:1237\n");
    int quiet = !logbuf[0];
    unit_logged(&m, 0x01);
    CHECK_LOG(
        quiet && strstr(logbuf, "keymap: PLAY and LOOP_IN overlap at bank 2 (883, 805): one button presses both\n") &&
            strstr(logbuf, "keymap: CUE and LOOP_OUT overlap at bank 2 (1143, 1065): one button presses both\n") &&
            strstr(logbuf, "keymap: RELOOP and SYNC overlap at bank 2 (1315, 1237): one button presses both\n") &&
            log_lines() == 3,
        "the edge after mdj_keymap_unit: a key 78 from each loop key (B2:883, 1143, 1237) logged when it fills them in");
    mdj_keymap_default(&m);
    load_text(&m, "PLAY=B2:884\nCUE=B2:1144\nSYNC=B2:1236\n");
    quiet = !logbuf[0];
    unit_logged(&m, 0x05);
    CHECK_LOG(quiet && !logbuf[0] && m.bank[K_LOOP_IN] == 2 && m.bank[K_LOOP_OUT] == 2 && m.bank[K_RELOOP] == 2 &&
                  !both_down(&m, K_PLAY, K_LOOP_IN) && !both_down(&m, K_CUE, K_LOOP_OUT) &&
                  !both_down(&m, K_SYNC, K_RELOOP),
              "79 from each (B2:884, 1144, 1236): not logged, and no reading presses two keys");
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    load_text(&m, "LOOP_IN=B2:900\nPLAY=B2:900\n");
    int once = strstr(logbuf, "keymap: PLAY and LOOP_IN overlap at bank 2 (900, 900): one button presses both\n") &&
               log_lines() == 1;
    unit_logged(&m, 0x05);
    CHECK_LOG(
        once && !logbuf[0] && m.centre[K_LOOP_IN] == 900 && m.bank[K_LOOP_OUT] == 2 && m.bank[K_RELOOP] == 2,
        "a loop key the file names (LOOP_IN=B2:900, PLAY on it): logged at the load, and not again by mdj_keymap_unit, which fills in LOOP OUT and RELOOP (and the MDJ-900's other keys), not LOOP_IN or PLAY");
    mdj_keymap_default(&m);
    load_text(&m, "PLAY=B2:840\n");
    unit_logged(&m, 0x15);
    CHECK_LOG(!logbuf[0] && m.bank[K_LOOP_IN] < 0,
              "unit type 0x15 (its bank 2 holds other buttons): mdj_keymap_unit fills in nothing and logs nothing");
  }
  {
    static const char *const nm[21] = {
        "PLAY",        "CUE",      "HOT5",      "HOT6",        "HOT7",     "HOT8",        "LOOP_HALF",
        "LOOP_DOUBLE", "AUTOLOOP", "CALL_PREV", "CALL_NEXT",   "QUANTIZE", "BROWSE_PUSH", "BACK",
        "MENU",        "ZOOM",     "TIME_MODE", "TEMPO_RANGE", "SYNC",     "DIR_REVERSE", "BEAT_LOOP"};
    /* 7 keys on each loop key's position: 21 pairs with the keys mdj_keymap_unit fills in */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    char t[1024];
    int L = 0;
    for (int i = 0; i < 21; i++)
      L += snprintf(t + L, sizeof t - L, "%s=B2:%d\n", nm[i], i < 7 ? 805 : i < 14 ? 1065 : 1315);
    int n6 = load_logged(&m, t, (size_t)L, 0, 0);
    unit_logged(&m, 0x01);
    int named = 0;
    for (const char *c = logbuf; (c = strstr(c, " overlap at bank 2 (")) != 0; c++)
      named++;
    CHECK_LOG(
        n6 == 21 && log_lines() == 21 && named == 20 &&
            strstr(logbuf, "keymap: 1 more overlapping pair(s), not logged\n"),
        "21 pairs with the keys mdj_keymap_unit fills in (7 keys on each loop key's position): the first 20 logged, then a count, as the load's (log lines %d)",
        log_lines());
  }
  printf("[7] the MDJ-900's panel (unit types 0x0d and 0x05), its SHIFT layer, and BROWSE_DIR= and JOG_DIR=\n");
  {
    int ok = 1;
    static const int u9[2] = {0x0d, 0x05};
    for (int u = 0; u < 2; u++) {
      mdj_keymap_t m;
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, u9[u]);
      ok &= panel_ok(&m, t900);
    }
    CHECK(
        ok,
        "unit types 0x0d and 0x05 without MDJ_KEYMAP.txt: each of the 30 buttons, at every reading measured while it was down, gives its key alone (PLAY, CUE, BROWSE's push, BACK and REV among them, which needed the file), and with SHIFT held its SHIFT label's key alone (SYNC, MASTER, TIME, WAVE, QUANTIZE, AUTO CUE, RANGE, /2, X2, LOOP ROLL, 1/8 to 1 beat); SHIFT with CUE, a hot cue, BROWSE's push, PLAY, SLIP, SOURCE SELECT USB or LINK gives the button's own key (USB and LINK: since test player 6i, DECISIONS Q274); SETTINGS, MIDI and BPM TAP give nothing, nor SHIFT with TRACK SEARCH forward (TEXT), BACK (SEARCH WINDOW) or PITCH BEND + (BPM MODE)");
  }
  {
    /* (test player 6i; DECISIONS Q274, FINDINGS Addendum 96 §1) one button does one thing on the MDJ-900: a key
     * MDJ_KEYMAP.txt puts on a panel button whose built-in key it does not name is not applied there
     * (mdj_km_panel_wins), and logged; the second unit's MENU=B1:2336, the LINK button, among them. The device's order:
     * the file at the mount, then the unit type */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int n8 = load_text(&m, "MENU=B1:2336\n");
    unit_logged(&m, 0x0d);
    uint8_t rr[MDJ_KEYB_REC];
    mdj_input_t ii;
    char nm[512];
    recs(rr, 1, 2336, 0);
    mdj_input_decode(rr, &ii);
    int nk = down_keys(&m, &ii, nm, sizeof nm);
    CHECK_LOG(
        n8 == 1 && m.bank[K_MENU] < 0 && !m.named[K_MENU] && nk == 1 && mdj_key_down(&m, &ii, K_LINK) &&
            log_lines() == 1 &&
            strstr(
                logbuf,
                "keymap: MDJ_KEYMAP.txt puts MENU on the panel's LINK button (bank 1 at 2336): not applied, the button stays LINK (LINK=- frees it)\n") &&
            panel_ok(&m, t900),
        "MENU=B1:2336 (the second unit's line), then unit 0x0d: the LINK button gives LINK alone, MENU on no button, one line logged, every button as without the file (%d down: %s)",
        nk, nm);
    mdj_keymap_default(&m);
    load_text(&m, "LINK=-\nMENU=B1:2336\n");
    unit_logged(&m, 0x0d);
    recs(rr, 1, 2336, 0);
    mdj_input_decode(rr, &ii);
    nk = down_keys(&m, &ii, nm, sizeof nm);
    CHECK_LOG(m.bank[K_LINK] < 0 && nk == 1 && mdj_key_down(&m, &ii, K_MENU) && !logbuf[0],
              "LINK=- and MENU=B1:2336: the button freed by the file first, MENU on it alone, nothing logged");
    mdj_keymap_default(&m);
    load_text(&m, "PLAY=B1:2336\nHOT2=B0:1835\nCALL_NEXT=B1:2087\n");
    unit_logged(&m, 0x0d);
    int one = presses_any(&m, 1, 2336) == 1 && press(&m, 1, 2336, K_LINK) && presses_any(&m, 0, 1835) == 1 &&
              press(&m, 0, 1835, K_HOT1) && presses_any(&m, 2, 2) == 1 && press(&m, 2, 2, K_PLAY);
    CHECK_LOG(
        m.bank[K_PLAY] == 2 && m.centre[K_PLAY] == 2 && m.bank[K_HOT2] == 0 && m.centre[K_HOT2] == 1585 &&
            m.bank[K_CALL_NEXT] == 1 && m.centre[K_CALL_NEXT] == 2087 && log_lines() == 2 && one,
        "PLAY on LINK's button and HOT2 on HOT CUE 1's: not applied, each back on its own button (B2:2, B0:1585), two lines; CALL_NEXT on MIDI's, a button with no key, applied");
    mdj_keymap_default(&m);
    load_text(&m, "MENU=B1:2346\n");
    unit_logged(&m, 0x0d);
    recs(rr, 1, 2336, 0);
    mdj_input_decode(rr, &ii);
    nk = down_keys(&m, &ii, nm, sizeof nm);
    CHECK_LOG(
        m.bank[K_MENU] < 0 && !m.named[K_MENU] && nk == 1 && mdj_key_down(&m, &ii, K_LINK) && log_lines() == 1 &&
            strstr(logbuf, "puts MENU on the panel's LINK button (bank 1 at 2346): not applied") && panel_ok(&m, t900),
        "(test player 6k, 6i's check N12) MENU=B1:2346, 10 counts off the LINK button's centre, within one reading's reach of it: not applied there either, one line, LINK alone on the button");
    mdj_keymap_default(&m);
    unit_logged(&m, 0x0d);
    load_text(&m, "MENU=B1:2336\n");
    int later = m.bank[K_MENU] == 1;
    mdj_keymap_default(&m);
    load_text(&m, "MENU=B1:2336\n");
    unit_logged(&m, 0x15);
    CHECK_LOG(
        m.bank[K_MENU] == 1 && m.centre[K_MENU] == 2336 && !logbuf[0] && later,
        "unit type 0x15 (no panel table): MENU=B1:2336 applied as before, nothing logged; the file after the unit type (no longer the device's order: app_km_build) as before");
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    mdj_keymap_unit(&m, 0x0d);
    int most = 0, wins = 1;
    uint8_t rr[MDJ_KEYB_REC];
    mdj_input_t ii;
    char nm[512];
    for (int b = 0; b < 3; b++)
      for (int adc = 0; adc <= 0xD7E; adc++)
        for (int s = 0; s < 2; s++) {
          recs(rr, b, adc, s);
          mdj_input_decode(rr, &ii);
          int n = down_keys(&m, &ii, nm, sizeof nm);
          if (n > most)
            most = n;
        }
    for (int i = 0; i < K__N; i++)
      if (m.bank[i] >= 0)
        wins &= m.win[i] == (i == K_PITCH_BEND_DOWN || i == K_PITCH_BEND_UP || i == K_TEMPO_RANGE ? 70 : 40);
    CHECK(
        most == 1 && wins,
        "no reading of any bank (0 to 0xD7E, the driver's top) gives two keys, SHIFT up or held (most %d); every window 40, the stock app's, but 70 at the two PITCH BEND buttons, the stock app's there",
        most);
  }
  {
    static const int ut[6] = {0x01, 0x09, 0x11, 0x15, 0, -1};
    int ok = 1;
    for (int u = 0; u < 6; u++) {
      mdj_keymap_t m;
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, ut[u]);
      ok &= same_as_before(&m, ut[u]);
    }
    CHECK(
        ok,
        "the other unit types (0x01, 0x09, 0x11, 0x15, 0, -1) keep the defaults as they were: every key's bank, centre, window and layer, the jog, the directions");
  }
  {
    /* Sander's MDJ_KEYMAP.txt on the first unit (FINDINGS Addendum 60 §4), in the device's order (the file at the
     * mount, then the unit type) and the other (a stick put in later): it keeps working, with nothing logged, and the
     * SHIFT layer is the panel's either way */
    static const char t[] = "PLAY=B2:2\nCUE=B0:8\nBROWSE_PUSH=B1:531\nBACK=B1:1308\nDIR_REVERSE=B0:815\n";
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int n7 = load_text(&m, t);
    int quiet = !logbuf[0];
    unit_logged(&m, 0x0d);
    quiet &= !logbuf[0];
    int pos = m.centre[K_PLAY] == 2 && m.centre[K_CUE] == 8 && m.centre[K_BROWSE_PUSH] == 531 &&
              m.centre[K_BACK] == 1308 && m.centre[K_DIR_REVERSE] == 815 && !m.layer[K_BACK] && !m.layer[K_DIR_REVERSE];
    CHECK_LOG(
        n7 == 5 && quiet && pos && panel_ok(&m, t900),
        "PLAY=B2:2, CUE=B0:8, BROWSE_PUSH=B1:531, BACK=B1:1308, DIR_REVERSE=B0:815, then unit 0x0d: 5 applied, nothing logged (no overlap), the file's positions, the panel's other keys from the defaults, every button as without the file: SHIFT+REV is WAVE, SHIFT+BACK nothing (the button's SHIFT label, whoever put BACK there)");
    mdj_keymap_default(&m);
    unit_logged(&m, 0x0d);
    quiet = !logbuf[0];
    n7 = load_text(&m, t);
    quiet &= !logbuf[0];
    CHECK_LOG(n7 == 5 && quiet && panel_ok(&m, t900),
              "the same file after the unit type (a stick put in later): the same, nothing logged");
    mdj_keymap_default(&m);
    load_text(&m, "BACK=B1:1580\nSORT=B1:1308\n");
    unit_logged(&m, 0x0d);
    uint8_t rr[MDJ_KEYB_REC];
    mdj_input_t ii;
    recs(rr, 1, 1308, 1);
    mdj_input_decode(rr, &ii);
    int on = !mdj_key_down(&m, &ii, K_SORT);
    recs(rr, 1, 1580, 1);
    mdj_input_decode(rr, &ii);
    on &= mdj_key_down(&m, &ii, K_BACK);
    recs(rr, 1, 1308, 0);
    mdj_input_decode(rr, &ii);
    on &= mdj_key_down(&m, &ii, K_SORT);
    CHECK(
        on,
        "a key the file puts on a button with a SHIFT label (SORT on BACK's) gives nothing with SHIFT, and one it puts on a button without (BACK on SETTINGS') takes SHIFT as before");
  }
  { /* the SHIFT line: NAME=SHIFT+Bbank:centre[:window]; what it cannot read is logged by number, as the other lines */
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int old = -1;
    /* 5-12: refused */
    static const char t[] =
        "SYNC=SHIFT+B1:100\nZOOM=SHIFT+B1:100:30\nMEMORY=B1:100\nTIME_MODE=SHIFT+b1:200 # the time\n" /* 1-4: applied */
        "MENU=shift+B1:300\nSORT=SHIFT+-\nKEY_UP=SHIFT+B1\nSHIFT+DELETE=B1:400\nBACK=SHIFT+ B1:500\nQUANTIZE=SHIFT+0:3\nKEY_DOWN=SHIFT+SHIFT+B1:600\nCALL_PREV=SHIFT+B3:700\n";
    int n7 = load_logged(&m, t, sizeof t - 1, &old, 0);
    CHECK(
        n7 == 4 && old == 0 && m.layer[K_SYNC] == 1 && m.bank[K_SYNC] == 1 && m.centre[K_SYNC] == 100 &&
            m.win[K_SYNC] == 40 && m.layer[K_ZOOM] == 1 && m.win[K_ZOOM] == 30 && m.layer[K_MEMORY] == 0 &&
            m.layer[K_TIME_MODE] == 1 && m.centre[K_TIME_MODE] == 200,
        "SYNC=SHIFT+B1:100, ZOOM=SHIFT+B1:100:30, TIME_MODE=SHIFT+b1:200 and a comment: shifted keys (layer 1), the window 40 when left out; MEMORY=B1:100 plain (applied %d, old form %d)",
        n7, old);
    int okl = 1;
    for (int ln = 1; ln <= 12; ln++)
      okl &= logged(ln) == (ln >= 5);
    CHECK_LOG(
        okl && strstr(logbuf, "line 8 ignored (not a key the player knows): SHIFT+DELETE=B1:400\n") &&
            strstr(logbuf, "line 10 ignored (a value the player does not read): QUANTIZE=SHIFT+0:3\n") &&
            strstr(logbuf, "keymap: ZOOM and SYNC overlap at bank 1 (100, 100): one button presses both\n") &&
            log_lines() == 9,
        "shift+ in small letters, SHIFT+-, a value cut short, SHIFT+ before the name, a blank after the '+', the old form behind SHIFT+ (not counted as old), SHIFT+ twice, bank 3: each logged with its line number; the two shifted keys on one button logged as an overlap, the plain MEMORY with them not");
    uint8_t rr[MDJ_KEYB_REC];
    mdj_input_t ii;
    recs(rr, 1, 100, 0);
    mdj_input_decode(rr, &ii);
    int plain = mdj_key_down(&m, &ii, K_MEMORY) && !mdj_key_down(&m, &ii, K_SYNC) && !mdj_key_down(&m, &ii, K_ZOOM);
    recs(rr, 1, 100, 1);
    mdj_input_decode(rr, &ii);
    int sh = !mdj_key_down(&m, &ii, K_MEMORY) && mdj_key_down(&m, &ii, K_SYNC) && mdj_key_down(&m, &ii, K_ZOOM);
    recs(rr, 1, 200, 1);
    mdj_input_decode(rr, &ii);
    int t2 = mdj_key_down(&m, &ii, K_TIME_MODE);
    recs(rr, 1, 200, 0);
    mdj_input_decode(rr, &ii);
    t2 &= !mdj_key_down(&m, &ii, K_TIME_MODE);
    recs(rr, 0, 1835, 1);
    mdj_input_decode(rr, &ii);
    int hot = mdj_key_down(&m, &ii, K_HOT1);
    CHECK(
        plain && sh && t2 && hot && mdj_key_at(&m, 1, 100) == K_MEMORY && mdj_key_at(&m, 1, 200) < 0,
        "B1:100 gives MEMORY without SHIFT and the shifted keys with it (MEMORY not then: a shifted key holds the button); TIME_MODE only with SHIFT; HOT1 (no shifted key on its button) with SHIFT as before; the calibration tool's label names the plain key only");
  }
  {
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int d0 = m.browse_dir == 1 && m.jog_dir == 1;
    static const char t[] = "BROWSE_DIR=-1\nJOG_DIR=-1 # the jog the other way\n";
    int n7 = load_logged(&m, t, sizeof t - 1, 0, 0);
    int rev = n7 == 2 && m.browse_dir == -1 && m.jog_dir == -1 && !logbuf[0];
    mdj_keymap_unit(&m, 0x0d);
    CHECK_LOG(
        d0 && rev && m.browse_dir == -1 && m.jog_dir == -1,
        "BROWSE_DIR=-1 and JOG_DIR=-1 (and a comment): applied, nothing logged, and the unit type's defaults leave them; 1 by default");
    static const char u[] =
        "BROWSE_DIR=0\nJOG_DIR=2\nBROWSE_DIR=-1x\nJOG_DIR=\nBROWSE_DIR=-2\nBROWSE_DIR = +1\nJOG_DIR=1\n";
    n7 = load_logged(&m, u, sizeof u - 1, 0, 0);
    int okl = 1;
    for (int ln = 1; ln <= 7; ln++)
      okl &= logged(ln) == (ln <= 5);
    CHECK_LOG(
        n7 == 2 && okl && log_lines() == 5 && m.browse_dir == 1 && m.jog_dir == 1,
        "BROWSE_DIR=0, JOG_DIR=2, -1x, an empty value and -2: refused and logged by number; BROWSE_DIR = +1 and JOG_DIR=1 applied (applied %d)",
        n7);
  }
  {
    /* the test player's part C: on the MDJ-900 the BROWSE knob counts negative turned right (FINDINGS Addendum 61 §5),
     * and turned right it must move DOWN the list: BROWSE_DIR -1 by default on 0x0d (measured) and 0x05 (assumed the
     * same panel), not elsewhere; the file's BROWSE_DIR= holds in either order (the device reads it before it knows the
     * unit type); JOG_DIR stays 1 */
    int ok = 1;
    static const int u9[2] = {0x0d, 0x05}, uo[6] = {0x01, 0x09, 0x11, 0x15, 0, -1};
    for (int u = 0; u < 2; u++) {
      mdj_keymap_t m;
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, u9[u]);
      ok &= m.browse_dir == -1 && m.jog_dir == 1;
    }
    for (int u = 0; u < 6; u++) {
      mdj_keymap_t m;
      mdj_keymap_default(&m);
      mdj_keymap_unit(&m, uo[u]);
      ok &= m.browse_dir == 1 && m.jog_dir == 1;
    }
    CHECK(
        ok,
        "BROWSE_DIR -1 by default on the MDJ-900's unit types 0x0d and 0x05, 1 on 0x01, 0x09, 0x11, 0x15, 0 and -1; JOG_DIR 1 everywhere");
    mdj_keymap_t m;
    mdj_keymap_default(&m);
    int n7 = load_text(&m, "BROWSE_DIR=1\n");
    unit_logged(&m, 0x0d);
    int a1 = n7 == 1 && m.browse_dir == 1 && !logbuf[0];
    mdj_keymap_default(&m);
    unit_logged(&m, 0x0d);
    n7 = load_text(&m, "BROWSE_DIR=1\n");
    int a2 = n7 == 1 && m.browse_dir == 1;
    mdj_keymap_default(&m);
    load_text(&m, "BROWSE_DIR=-1\nJOG_DIR=-1\n");
    unit_logged(&m, 0x05);
    int a3 = m.browse_dir == -1 && m.jog_dir == -1;
    mdj_keymap_default(&m);
    load_text(&m, "JOG=3000\n");
    unit_logged(&m, 0x0d);
    int a4 = m.jog_ticks == 3000 && m.browse_dir == -1;
    CHECK_LOG(
        a1 && a2 && a3 && a4,
        "BROWSE_DIR=1 in MDJ_KEYMAP.txt holds on 0x0d whether the file comes before the unit type (the device's order) or after it (a stick put in later); BROWSE_DIR=-1 and JOG_DIR=-1 hold on 0x05; a file naming only JOG=3000 leaves BROWSE_DIR the unit's, and its jog holds over the MDJ-900's 3840");
  }
  unlink(map_path());
  return verdict();
}
