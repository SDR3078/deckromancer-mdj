/* ledproto_test — the /dev/keyb output protocol of mdj_lights.h against what the driver does (Addendum 38): the 14-byte
 * record (u32 SET mask, u32 CLEAR mask, u32 unused, s16 USB mux) replayed through a model of the driver's 32-bit LED
 * state and its mux comparison; the audio ioctl numbers and argument values as device1_ioctl dispatches them; the stock
 * app's power-up "settle" signal and HP timing (mdj_audio.h); the ext-mute timing; MDJ_KEYMAP.txt's LED_NAME=bit lines,
 * by themselves and through the player's reader (mdj_keymap_load).
 * [11] (the test player's part C) the MDJ-900's LED map (mdj_led_unit) on 0x0d and 0x05, the other unit types'
 * unchanged, LED_NAME=bit lines holding in either order, and the records it makes.
 * Exit code 1 when a check fails. */
#include "common/mdj_lights.h"
#include "common/mdj_audio.h"
#include "common/mdj_keymap.h"
#include "dj/mdj_reader.h"
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "check.h"

static uint32_t le32(const uint8_t *p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* the lights that are asked for written as the player writes them, by the 1 ms reader's own function (app_rd_dev_led)
 */
static void flush(mdj_out_t *o) {
  if (o->dirty && mdj_rd_led_flush(o, o->want, 0) >= 0)
    o->dirty = 0;
}

/* the driver, as read from modexample.ko */
typedef struct {
  uint32_t active;
  int16_t prev_mux;
  int mux_calls;
  int last_mux;
} drv_t;

static void drv_write(drv_t *d, const uint8_t *r) {
  uint32_t set = le32(r), clear = le32(r + 4);
  int16_t mux = (int16_t)(r[12] | (r[13] << 8));
  if (set) {
    d->active |= set;
  }
  if (clear) {
    d->active &= ~clear;
  }
  if (mux != d->prev_mux) {
    d->mux_calls++;
    d->last_mux = mux;
  }
  d->prev_mux = mux;
}

/* ioctl capture */
static struct {
  unsigned long cmd, arg;
} cap[16];

static int ncap;

static int cap_ioctl(int fd, unsigned long cmd, unsigned long arg) {
  (void)fd;
  if (ncap < 16) {
    cap[ncap].cmd = cmd;
    cap[ncap].arg = arg;
  }
  ncap++;
  return 0;
}

/* settle-signal capture */
static int nchunks, nframes, hp_at, plateau_ok, ramp_ok, mono_ok;
static uint32_t sum, hash;
static const int16_t ramp_head[4] = {32767, 32763, 32759, 32754}, ramp_tail[5] = {16, 12, 8, 4, 0};

static int cap_write(void *ctx, const int16_t *fr, unsigned n) {
  (void)ctx;
  for (unsigned i = 0; i < n; i++) {
    int f = nframes + (int)i;
    int16_t v = fr[i * 2];
    if (fr[i * 2 + 1] != v)
      mono_ok = 0;
    if (f < 8192 && v != 32767)
      plateau_ok = 0;
    if (f >= 8192 && f < 8196 && v != ramp_head[f - 8192])
      ramp_ok = 0;
    if (f >= 16379 && v != ramp_tail[f - 16379])
      ramp_ok = 0;
    sum += (uint32_t)v;
    hash = hash * 31u + (uint32_t)v;
  }
  nframes += (int)n;
  nchunks++;
  return 0;
}

static void cap_hp(void *ctx) {
  (void)ctx;
  hp_at = nframes;
}

static int cap_write_fail3(void *ctx, const int16_t *fr, unsigned n) {
  (void)ctx;
  (void)fr;
  (void)n;
  static int k = 0;
  return (++k == 4) ? -1 : 0;
}

static int replay(const char *path, drv_t *d) {
  FILE *f = fopen(path, "rb");
  uint8_t r[MDJ_LED_BYTES];
  int n = 0;
  while (fread(r, 1, MDJ_LED_BYTES, f) == MDJ_LED_BYTES) {
    drv_write(d, r);
    n++;
  }
  fclose(f);
  return n;
}

/* MDJ_KEYMAP.txt TEXT through the player's reader with the real LED hook (mdj_keymap_load(..., mdj_led_map_line)), in a
 * child process with its stderr (the player's log) captured in lb; the LED bits it leaves come back in bits[] through a
 * pipe. A load that does not return (a crash, a sanitizer report) has its capture printed on the test's stderr, the
 * gate's log, and the test stops */
static char lb[8192];

static int lines_in(const char *s) {
  int n = 0;
  for (; *s; s++)
    n += *s == '\n';
  return n;
}

static int load_led_file(const char *T, const char *text, int8_t *bits) {
  char p[600], lp[640];
  snprintf(p, sizeof p, "%s/ledmap.txt", T);
  snprintf(lp, sizeof lp, "%s.log", p);
  FILE *w = fopen(p, "wb");
  if (!w) {
    perror(p);
    exit(99);
  }
  fputs(text, w);
  fclose(w);

  struct {
    int8_t b[LED__N];
    int n;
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
    mdj_keymap_t km;
    mdj_keymap_default(&km);
    memset(&r, 0, sizeof r);
    r.n = mdj_keymap_load(&km, p, 0, mdj_led_map_line);
    memcpy(r.b, mdj_led_bit, sizeof r.b);
    fflush(stderr);
    _exit(write(pf[1], &r, sizeof r) == (ssize_t)sizeof r ? 0 : 97);
  }
  close(pf[1]);
  ssize_t got = read(pf[0], &r, sizeof r);
  close(pf[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  FILE *g = fopen(lp, "r");
  size_t gl = g ? fread(lb, 1, sizeof lb - 1, g) : 0;
  if (g)
    fclose(g);
  lb[gl] = 0;
  remove(lp);
  remove(p);
  if (got != (ssize_t)sizeof r || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
    fprintf(stderr, "ledproto_test: mdj_keymap_load did not return (wait status 0x%x); its log:\n%s\n", (unsigned)st,
            lb);
    exit(98);
  }
  memcpy(bits, r.b, sizeof r.b);
  return r.n;
}

/* the test player's part C: the LED map of a unit type (mdj_led_unit) in a child process, from the player's defaults
 * (led_def, kept at the start), with an MDJ_KEYMAP.txt read before it (the device's order: the stick at the mount, then
 * the unit type) and/or after it (a stick put in later); the bits come back through a pipe */
static int8_t led_def[LED__N];

static void led_unit_child(const char *T, int unit, const char *before, const char *after, int8_t *bits) {
  char p[600];
  snprintf(p, sizeof p, "%s/ledunit.txt", T);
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
    memcpy(mdj_led_bit, led_def, sizeof led_def);
    mdj_led_named = 0;
    mdj_keymap_t km;
    mdj_keymap_default(&km);
    for (int i = 0; i < 2; i++) {
      const char *t = i ? after : before;
      if (i)
        mdj_led_unit(unit);
      if (!t)
        continue;
      FILE *w = fopen(p, "wb");
      if (!w)
        _exit(96);
      fputs(t, w);
      fclose(w);
      mdj_keymap_load(&km, p, 0, mdj_led_map_line);
    }
    _exit(write(pf[1], mdj_led_bit, sizeof led_def) == (ssize_t)sizeof led_def ? 0 : 97);
  }
  close(pf[1]);
  ssize_t got = read(pf[0], bits, sizeof led_def);
  close(pf[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  remove(p);
  if (got != (ssize_t)sizeof led_def || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
    fprintf(stderr, "ledproto_test: the unit's LED map did not return (wait status 0x%x)\n", (unsigned)st);
    exit(98);
  }
}

int main(void) {
  memcpy(led_def, mdj_led_bit, sizeof led_def); /* the defaults, before [5] moves bits */
  const char *T = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  char path[512];
  snprintf(path, sizeof path, "%s/ledproto.bin", T);
  mdj_out_t o;
  FILE *f = fopen(path, "wb");
  fclose(f);
  memset(&o, 0, sizeof o);
  o.keyb_fd = open(path, O_WRONLY | O_TRUNC);
  o.vfd_fd = -1;
  o.usb = MDJ_USB_MSD;
  o.have_valid = 0;
  o.dirty = 1;
  drv_t d = {0, 5, 0, 0};
  printf(
      "[1] first flush: everything cleared, mux = MSD (the driver starts with prev 5, so the first record always sets it)\n");
  flush(&o);
  int n = replay(path, &d);
  CHECK(n == 1 && le32(o.last) == 0 && le32(o.last + 4) == 0xffffffffu, "one record: set 0, clear 0xffffffff");
  CHECK(d.active == 0 && d.mux_calls == 1 && d.last_mux == MDJ_USB_MSD,
        "driver model: LEDs all off, usb_mux_set(1 = MSD) called once");
  printf("[2] LEDs are a set/clear protocol, not a state bitmap\n");
  mdj_led(&o, LED_PLAY, 1);
  mdj_led(&o, LED_HOT1, 1);
  flush(&o);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(o.writes == 2 && le32(o.last) == ((1u << mdj_led_bit[LED_PLAY]) | (1u << mdj_led_bit[LED_HOT1])) &&
            le32(o.last + 4) == 0,
        "PLAY + HOT1 on: set mask of the two bits, clear 0");
  CHECK(d.active == ((1u << mdj_led_bit[LED_PLAY]) | (1u << mdj_led_bit[LED_HOT1])),
        "driver state: exactly those two bits");
  mdj_led(&o, LED_PLAY, 0);
  flush(&o);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(o.writes == 3 && le32(o.last) == 0 && le32(o.last + 4) == (1u << mdj_led_bit[LED_PLAY]),
        "PLAY off: clear mask of its bit only");
  CHECK(d.active == (1u << mdj_led_bit[LED_HOT1]),
        "driver state: HOT1 still lit, PLAY off (a state bitmap would have left PLAY lit)");
  mdj_led(&o, LED_HOT1, 1);
  flush(&o);
  CHECK(o.writes == 3, "no change -> no record");
  mdj_led(&o, LED_CUE, 1);
  mdj_led(&o, LED_HOT1, 0);
  flush(&o);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(o.writes == 4 && le32(o.last) == (1u << mdj_led_bit[LED_CUE]) &&
            le32(o.last + 4) == (1u << mdj_led_bit[LED_HOT1]),
        "CUE on + HOT1 off in one record");
  CHECK(d.active == (1u << mdj_led_bit[LED_CUE]) && d.mux_calls == 1,
        "driver state follows; the mux was set once in all these records (every record carries 1)");
  printf("[3] every record carries the mux value; MIDI only on request\n");
  int allmsd = 1;
  {
    FILE *g = fopen(path, "rb");
    uint8_t r[MDJ_LED_BYTES];
    while (fread(r, 1, MDJ_LED_BYTES, g) == MDJ_LED_BYTES)
      if (r[12] != MDJ_USB_MSD || r[13] != 0)
        allmsd = 0;
    fclose(g);
  }
  CHECK(allmsd, "all records so far: mux field = 1 (MSD, the stick)");
  o.usb = MDJ_USB_MIDI;
  mdj_out_write(&o, 0, 0);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(d.mux_calls == 2 && d.last_mux == MDJ_USB_MIDI,
        "a record with MIDI in it (the player sends none): usb_mux_set(0)");
  o.usb = MDJ_USB_MSD;
  mdj_out_write(&o, 0, 0);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(d.mux_calls == 3 && d.last_mux == MDJ_USB_MSD, "back to MSD");
  printf("[4] the LED walk lights exactly one bit, then none, mux untouched\n");
  mdj_out_probe_bit(&o, 7);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(d.active == (1u << 7) && d.last_mux == MDJ_USB_MSD, "probe bit 7: state = bit 7 only");
  mdj_out_probe_bit(&o, 31);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(d.active == (1u << 31), "probe bit 31: state = bit 31 only");
  mdj_out_probe_bit(&o, -1);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(d.active == 0, "probe -1: all off");
  mdj_led(&o, LED_CUE, 0);
  mdj_led(&o, LED_PLAY, 1);
  flush(&o);
  d = (drv_t){0, 5, 0, 0};
  replay(path, &d);
  CHECK(d.active == (1u << mdj_led_bit[LED_PLAY]),
        "after a walk the next flush re-establishes the wanted state from scratch (PLAY only)");
  printf("[5] MDJ_KEYMAP.txt LED lines\n");
  CHECK(
      mdj_led_bit[LED_SLIP] == 21,
      "SLIP is bit 21 by default (the driver's slip blink toggles it; the stock SLIP handler sets 0x200000: Addendum 58)");
  {
    int ok = 1;
    for (int i = 0; i < LED__N; i++) {
      ok &= mdj_led_bit[i] < 24;
      if (i >= LED_HOT5 && i <= LED_HOT8)
        ok &= mdj_led_bit[i] == -1;
    }
    for (int i = 0; i < LED__N; i++)
      for (int j = i + 1; j < LED__N; j++)
        ok &= mdj_led_bit[i] < 0 || mdj_led_bit[i] != mdj_led_bit[j];
    CHECK(ok,
          "every default bit within the 24 that reach the LEDs, none twice; no LED for buttons 5-8 (no MDJ has them)");
  }
  CHECK(mdj_led_map_line("LED_SLIP=29\n") == 1 && mdj_led_bit[LED_SLIP] == 29, "LED_SLIP=29 moves SLIP to bit 29");
  CHECK(mdj_led_map_line("LED_SLIP=32\n") == -1 && mdj_led_bit[LED_SLIP] == 29, "bit 32 is refused");
  CHECK(mdj_led_map_line("LED_SYNC=-1\n") == 1 && mdj_led_bit[LED_SYNC] == -1, "LED_SYNC=-1: no LED");
  mdj_led(&o, LED_SYNC, 1);
  CHECK(!o.dirty, "an unmapped LED changes nothing");
  CHECK(mdj_led_map_line("PLAY=0:3\n") == 0, "a key line is not an LED line");
  { /* the file as people write it (Addendum 58 review F22): what follows the bit, a number out of range */
    int r1 = mdj_led_map_line("LED_SLIP=2x"), b1 = mdj_led_bit[LED_SLIP];
    int r2 = mdj_led_map_line("LED_SLIP=4294967317"), b2 = mdj_led_bit[LED_SLIP];
    int r3 = mdj_led_map_line("LED_SLIP=21\t# the driver's slip bit\r\n"), b3 = mdj_led_bit[LED_SLIP];
    int r4 = mdj_led_map_line("LED_NOSUCH=3"), r5 = mdj_led_map_line("LED_CUE=-"), r6 = mdj_led_map_line("LED_CUE=5 #"),
        b6 = mdj_led_bit[LED_CUE];
    CHECK(
        r1 == -1 && b1 == 29 && r2 == -1 && b2 == 29,
        "LED_SLIP=2x (trailing junk: sscanf read bit 2) and LED_SLIP=4294967317 (2^32+21: it wrapped) are refused, SLIP stays at 29");
    CHECK(r3 == 1 && b3 == 21 && r6 == 1 && b6 == 5,
          "a tab or a blank, then '#', and CRLF after the bit: applied (SLIP back to 21, CUE to 5)");
    CHECK(
        r4 == 0 && r5 == -1,
        "LED_NOSUCH=3 is an LED it does not know (0), LED_CUE=- a value it does not read (-1): the reader logs them by those");
  }
  {
    /* through the player's reader (Addendum 58 review F22): every refused LED line logged with its line number, under
     * the cap the reader keeps for the keys' lines (the LED map logged its own refusals, past the cap) */
    int8_t bits[LED__N];
    int n = load_led_file(
        T,
        "\xEF\xBB\xBFLED_SLIP=2x\r\nLED_SLIP = 22\r\nLED_NOSUCH=3\r\n  LED_CUE=-\r\nHOT1=B0:1830\r\nLED_CUE=6 # cue\r\n",
        bits);
    int lok = strstr(lb, "keymap: MDJ_KEYMAP.txt line 1 ignored (a value the player does not read): LED_SLIP=2x\n") &&
              strstr(lb, "keymap: MDJ_KEYMAP.txt line 3 ignored (not a key the player knows): LED_NOSUCH=3\n") &&
              strstr(lb, "keymap: MDJ_KEYMAP.txt line 4 ignored (a value the player does not read): LED_CUE=-\n") &&
              lines_in(lb) == 3;
    CHECK(
        n == 3 && bits[LED_SLIP] == 22 && bits[LED_CUE] == 6 && lok,
        "the player's reader (a BOM, CRLF, blanks around the '='): SLIP to 22, CUE to 6 and HOT1 applied; the refused lines 1, 3 and 4 logged by their numbers, no other (applied %d)",
        n);
    if (!lok)
      printf("%s", lb);
    char t[1024];
    int L = 0;
    for (int i = 0; i < 30; i++)
      L += snprintf(t + L, sizeof t - L, "LED_SLIP=%dx\n", i);
    n = load_led_file(T, t, bits);
    int cok = lines_in(lb) == 21 && strstr(lb, "line 20 ignored") && !strstr(lb, "line 21 ignored") &&
              strstr(lb, "keymap: MDJ_KEYMAP.txt: 10 more line(s) ignored, not logged\n");
    CHECK(n == 0 && cok && bits[LED_SLIP] == 21,
          "30 LED lines it cannot use: the first 20 logged, then the count, as for the keys' lines (it logged all 30)");
    if (!cok)
      printf("%s", lb);
  }
  close(o.keyb_fd);
  remove(path);

  printf("[6] the audio ioctls: numbers and argument values as device1_ioctl dispatches them\n");
  o.ioctl_fn = cap_ioctl;
  ncap = 0;
  mdj_out_dac_fix(&o);
  mdj_out_hp_power(&o, 1);
  mdj_out_hp_hold_gnd(&o, 0);
  mdj_out_ext_mute(&o, 0);
  mdj_out_ext_mute(&o, 1);
  mdj_out_hp_hold_gnd(&o, 1);
  mdj_out_hp_power(&o, 0);
  CHECK(ncap == 7, "7 ioctls captured");
  CHECK(cap[0].cmd == 0x4004DF00ul && cap[0].arg == 0,
        "DAC fix = 0x4004DF00 (IOCTL_SET_AUDIO_FIX_DAC_ERROR), no argument");
  CHECK(cap[1].cmd == 0x4004FE00ul && cap[1].arg == 1, "HP power on = 0x4004FE00 arg 1 ('audio out enabled')");
  CHECK(cap[2].cmd == 0x4004FD00ul && cap[2].arg == 0,
        "hold-to-ground released = 0x4004FD00 arg 0 ('audio out tied to bias')");
  CHECK(cap[3].cmd == 0x4004E600ul && cap[3].arg == 0, "outputs live = ext-mute 0x4004E600 arg 0");
  CHECK(cap[4].cmd == 0x4004E600ul && cap[4].arg == 1 && o.muted == 1,
        "muted = ext-mute 0x4004E600 arg 1 (the driver's boot state); o.muted follows the last call");
  mdj_out_ext_mute(&o, 0);
  CHECK(o.muted == 0 && o.last_cmd == 0x4004E600ul && o.last_arg == 0, "o.muted tracks live too");
  ncap = 0;
  CHECK(cap[5].cmd == 0x4004FD00ul && cap[5].arg == 1 && cap[6].cmd == 0x4004FE00ul && cap[6].arg == 0,
        "hold to ground 1 / HP power 0");
  CHECK(MDJ_IOCTL_UNIT_TYPE == 0x4004FA00u && MDJ_IOCTL_TOUCH == 0x4004EB00u && MDJ_IOCTL_USBMUX == 0x4004F400u &&
            MDJ_IOCTL_LED_SET == 0x4004F000u && MDJ_IOCTL_LED_CLEAR == 0x4004F100u,
        "unit type FA00, touch EB00, usbmux F400, leds set/clear F000/F100");
  CHECK(MDJ_IOCTL_SLIP_BLINK_START == 0x4004F500u && MDJ_IOCTL_SLIP_BLINK_STOP == 0x4004F600u &&
            MDJ_IOCTL_SLIP_BLINK_ADJ == 0x4004F700u,
        "slip blink F500/F600/F700 (START takes a pointer: documented, never sent)");
  {
    static const unsigned long never[] = {0x4004FB00ul, 0x4004EC00ul, 0x4004E700ul, 0x4004E900ul, 0x4004EA00ul,
                                          0x4004DC00ul, 0x4004DD00ul, 0x4004DE00ul, 0x4004F500ul, 0x4004F600ul,
                                          0x4004F700ul, 0x4004F400ul, 0x4004EB00ul, 0x4004F000ul, 0x4004F100ul,
                                          0x4004FA00ul, 0ul,          0xFFFFFFFFul};
    int refused = 0;
    ncap = 0;
    unsigned n0 = o.ioctls;
    for (unsigned i = 0; i < sizeof never / sizeof never[0]; i++) {
      errno = 0;
      if (mdj_out_ioctl(&o, never[i], 1ul) == -1 && errno == EPERM)
        refused++;
    }
    CHECK(
        refused == (int)(sizeof never / sizeof never[0]) && ncap == 0 && o.ioctls == n0,
        "mdj_out_ioctl refuses every other number (the never-send list, USB mux, touch, LED set/clear, unit type, 0, ~0): EPERM, the driver never called (SAFETY C5)");
  }
  o.ioctl_fn = 0;

  printf(
      "[7] the stock app's settle signal (mdj_alsa_settle): 64 x 256 frames, +FS plateau, linear ramp to 0, HP power-up after the 31st chunk\n");
  nchunks = 0;
  nframes = 0;
  sum = 0;
  hash = 0;
  hp_at = -1;
  plateau_ok = 1;
  ramp_ok = 1;
  mono_ok = 1;
  int st = mdj_alsa_settle(cap_write, 0, cap_hp, 0);
  CHECK(st == 64 && nchunks == 64 && nframes == 16384, "64 chunks of 256 frames = 16384 frames (371.5 ms)");
  CHECK(
      hp_at == 31 * 256,
      "HP amp power-up called with 31 chunks (7936 frames) written: inside the full-scale plateau, like the stock app");
  CHECK(plateau_ok, "frames 0..8191 are +32767 on both channels");
  CHECK(
      ramp_ok,
      "the ramp starts 32767, 32763, 32759, 32754 and ends 16, 12, 8, 4, 0 (the stock's float arithmetic, not floor)");
  CHECK(mono_ok, "left == right throughout");
  CHECK(sum == 402636806u && hash == 0xa7b9263eu,
        "checksum of all 16384 values matches the stock computation (sum 402636806, hash a7b9263e)");
  CHECK(mdj_settle_frame(8192 + 4095) == 16384 || mdj_settle_frame(8192 + 4095) == 16385,
        "mid-ramp value ~ half scale");
  int fail_at = mdj_alsa_settle(cap_write_fail3, 0, 0, 0);
  CHECK(fail_at == -4, "a failing write stops the settle and reports the chunk");

  printf(
      "[8] ext-mute timing (mdj_mute_t): live after 13230 clean frames, muted on an xrun, live again after 13230 more\n");
  mdj_mute_t m = {0, 0};
  int ev = 0, live_at = -1, fr = 0;
  for (int i = 0; i < 40; i++) {
    int r = mdj_mute_step(&m, 512, 0);
    fr += 512;
    if (r > 0) {
      ev++;
      live_at = fr;
    }
    if (r < 0)
      ev += 100;
  }
  CHECK(ev == 1 && live_at == 13312 && m.live, "one +1 event, at the first period that reaches 13230 frames (13312)");
  CHECK(mdj_mute_step(&m, 512, 0) == 0 && mdj_mute_step(&m, 0, 0) == 0, "no further events while live");
  CHECK(mdj_mute_step(&m, 0, 1) == -1 && !m.live && m.good == 0, "xrun -> -1 (mute), counter reset");
  CHECK(mdj_mute_step(&m, 0, 1) == 0, "a second xrun while muted: nothing");
  ev = 0;
  for (int i = 0; i < 26; i++) {
    int r = mdj_mute_step(&m, 512, 0);
    if (r > 0)
      ev++;
  }
  CHECK(ev == 1 && m.live, "live again after 26 clean periods (13312 frames)");
  CHECK(mdj_mute_step(&m, 512, 1) == -1, "an xrun with frames also mutes");

  printf("[9] which card is the DAC (mdj_alsa_pick on /proc/asound/cards copies)\n");
  {
    char cp[600];
    snprintf(cp, sizeof cp, "%s/cards.txt", T);
    char dev[64], mir[64], why[160];
    FILE *c = fopen(cp, "w");
    fputs(
        " 0 [stmp3xxxspdif  ]: stmp3xxx-spdif - stmp3xxx_spdif\n                      stmp3xxx_spdif\n 1 [stmp3xxxadc    ]: stmp3xxx-adc - stmp3xxx_adc\n                      stmp3xxx_adc\n",
        c);
    fclose(c);
    int r = mdj_alsa_pick(cp, 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
    CHECK(r == 1 && !strcmp(dev, "/dev/snd/pcmC1D0p") && !strcmp(mir, "/dev/snd/pcmC0D0p"),
          "spdif card 0 + adc card 1 -> DAC = card 1, mirror card 0 (%s)", why);
    c = fopen(cp, "w");
    fputs(" 0 [stmp3xxxadc    ]: stmp3xxx-adc - stmp3xxx_adc\n 1 [stmp3xxxspdif  ]: stmp3xxx-spdif - stmp3xxx_spdif\n",
          c);
    fclose(c);
    r = mdj_alsa_pick(cp, 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
    CHECK(r == 0 && !strcmp(dev, "/dev/snd/pcmC0D0p") && !strcmp(mir, "/dev/snd/pcmC1D0p"),
          "the other order -> DAC = card 0, mirror card 1");
    c = fopen(cp, "w");
    fputs(" 0 [Gemini         ]: gemini-audio - Gemini audio\n 1 [Other          ]: gemini-out2 - Gemini out 2\n", c);
    fclose(c);
    r = mdj_alsa_pick(cp, 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
    CHECK(r == 1 && !strcmp(dev, "/dev/snd/pcmC1D0p") && !strcmp(mir, "/dev/snd/pcmC0D0p"),
          "two unrecognised cards -> card 1 like the stock app (hw:1,0 first), mirror card 0");
    c = fopen(cp, "w");
    fputs(" 0 [Gemini         ]: gemini-audio - Gemini audio\n", c);
    fclose(c);
    r = mdj_alsa_pick(cp, 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
    CHECK(r == 0 && !strcmp(dev, "/dev/snd/pcmC0D0p") && !mir[0], "one unrecognised card -> card 0, no mirror");
    c = fopen(cp, "w");
    fputs(
        " 0 [USB            ]: USB-Audio - USB Audio\n 1 [stmp3xxxspdif  ]: stmp3xxx-spdif - stmp3xxx_spdif\n 2 [stmp3xxxadc    ]: stmp3xxx-adc - stmp3xxx_adc\n",
        c);
    fclose(c);
    r = mdj_alsa_pick(cp, 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
    CHECK(r == 2 && !strcmp(dev, "/dev/snd/pcmC2D0p") && !strcmp(mir, "/dev/snd/pcmC0D0p"),
          "three cards: the adc one wins whatever its index; the first other card mirrors");
    r = mdj_alsa_pick("/nonexistent/cards", 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
    CHECK(r == -1 && !strcmp(dev, "/dev/snd/pcmC0D0p") && !mir[0], "no /proc/asound/cards -> card 0, no mirror");
    remove(cp);
  }

  printf("[10] a missing /dev/snd node is made from sysfs (mdj_alsa_ensure_node)\n");
  {
    char sc[600], dn[600], dv[640];
    snprintf(sc, sizeof sc, "%s/sysclass", T);
    snprintf(dn, sizeof dn, "%s/sysclass/pcmC1D0p", T);
    mkdir(sc, 0755);
    mkdir(dn, 0755);
    snprintf(dv, sizeof dv, "%s/dev", dn);
    FILE *c = fopen(dv, "w");
    fputs("116:48\n", c);
    fclose(c);
    char node[640];
    snprintf(node, sizeof node, "%s/fakedev/snd/pcmC1D0p", T);
    char fd2[600];
    snprintf(fd2, sizeof fd2, "%s/fakedev", T);
    mkdir(fd2, 0755);
    /* (errno before stat, which sets it too) */
    int r = mdj_alsa_ensure_node(node, sc), refused = errno;
    struct stat st;
    int have = stat(node, &st) == 0;
    if (r == 0 && have)
      CHECK(S_ISCHR(st.st_mode) && major(st.st_rdev) == 116 && minor(st.st_rdev) == 48,
            "node created: char 116:48, /dev/snd made on the way");
    else if (r < 0 && !have && refused == EPERM) {
      oks++;
      printf("  skip mknod not permitted here (EPERM): the sysfs lookup ran (%s)\n", node);
    } else
      CHECK(0, "ensure_node r=%d have=%d errno=%d", r, have, refused);
    CHECK(mdj_alsa_ensure_node(node, sc) == (have ? 0 : -1), "second call: nothing to do (exists) / still refused");
    char none[640];
    snprintf(none, sizeof none, "%s/fakedev/snd/pcmC7D0p", T);
    CHECK(mdj_alsa_ensure_node(none, sc) == -1, "a device sysfs does not list stays missing: -1");
    remove(node);
    remove(dv);
    rmdir(dn);
    rmdir(sc);
    char sd[640];
    snprintf(sd, sizeof sd, "%s/fakedev/snd", T);
    rmdir(sd);
    rmdir(fd2);
  }

  printf(
      "[11] the MDJ-900's LEDs (the test player's part C: each bit lit alone on the first unit, 0x0d, named by its owner; 0x05 assumed the same)\n");
  {
    /* HARDWARE-ABI's table, the player's LED for each bit: -1 for bits 1 and 3 (PLAY and CUE light for them too: left
     * unused), 14 and 15 (SETTINGS and MIDI: no function, dark) and 22-31 (nothing visible); no LED for RELOOP, SYNC,
     * SHIFT, MASTER or HOT5-HOT8 */
    static const int at[24] = {LED_PLAY,
                               -1,
                               LED_CUE,
                               -1,
                               LED_LOOP_IN,
                               LED_LOOP_OUT,
                               LED_LINK,
                               LED_VINYL,
                               LED_HOT4,
                               LED_HOT1,
                               LED_HOT2,
                               LED_HOT3,
                               LED_MT,
                               LED_USB,
                               -1,
                               -1,
                               LED_AUTO_LOOP_2,
                               LED_AUTO_LOOP_4,
                               LED_AUTO_LOOP_8,
                               LED_AUTO_LOOP_16,
                               LED_REV,
                               LED_SLIP,
                               -1,
                               -1};
    int8_t want[LED__N];
    for (int i = 0; i < LED__N; i++)
      want[i] = -1;
    for (int b = 0; b < 24; b++)
      if (at[b] >= 0)
        want[at[b]] = (int8_t)b;
    int8_t bits[LED__N];
    int ok = 1;
    for (int u = 0; u < 2; u++) {
      led_unit_child(T, u ? 0x05 : 0x0d, 0, 0, bits);
      for (int i = 0; i < LED__N; i++)
        if (bits[i] != want[i]) {
          ok = 0;
          printf("    unit 0x%02x: %s on bit %d, not %d\n", u ? 5 : 13, mdj_led_names[i], bits[i], want[i]);
        }
    }
    CHECK(
        ok,
        "unit types 0x0d and 0x05: PLAY 0, CUE 2, LOOP IN 4, LOOP OUT 5, LINK 6, VINYL 7, HOT CUE 4 8, HOT CUE 1 9, HOT CUE 2 10, HOT CUE 3 11, KEYLOCK (master tempo) 12, USB 13, AUTO LOOP 2/4/8/16 16-19, REV 20, SLIP 21; none for RELOOP, SYNC, SHIFT, MASTER, HOT5-8");
    int one = 1;
    for (int i = 0; i < LED__N; i++)
      for (int j = i + 1; j < LED__N; j++)
        one &= want[i] < 0 || want[i] != want[j];
    CHECK(one && want[LED_PLAY] == 0 && want[LED_CUE] == 2,
          "no bit twice; bits 1 and 3 (a second PLAY and CUE) unused, 14 and 15 (SETTINGS, MIDI) dark");
    static const int other[6] = {0x01, 0x09, 0x11, 0x15, 0, -1};
    int same = 1;
    for (int u = 0; u < 6; u++) {
      led_unit_child(T, other[u], 0, 0, bits);
      same &= !memcmp(bits, led_def, sizeof led_def);
    }
    CHECK(
        same && led_def[LED_HOT1] == 16 && led_def[LED_SLIP] == 21 && led_def[LED_VINYL] == -1 &&
            led_def[LED_USB] == -1,
        "the other unit types (0x01, 0x09, 0x11, 0x15, 0, -1) keep the player's map as it was, with no LED for the MDJ-900's new ones");
    static const char ftxt[] = "LED_PLAY=1\nLED_SYNC=3 # a second CUE signal\nLED_VINYL=-1\n";
    int8_t b1[LED__N], b2[LED__N];
    led_unit_child(T, 0x0d, ftxt, 0, b1);
    led_unit_child(T, 0x0d, 0, ftxt, b2);
    int held = 1;
    for (int i = 0; i < LED__N; i++) {
      int w = i == LED_PLAY ? 1 : i == LED_SYNC ? 3 : i == LED_VINYL ? -1 : want[i];
      held &= b1[i] == w && b2[i] == w;
    }
    CHECK(
        held,
        "LED_PLAY=1, LED_SYNC=3 and LED_VINYL=-1 in MDJ_KEYMAP.txt hold on 0x0d whether the file comes before the unit type (the device's order) or after it; the other LEDs the MDJ-900's");
    /* through the records, as the driver gets them: the player's state for VINYL, KEYLOCK, REV, AUTO LOOP 4 and USB
     * lights bits 7, 12, 20, 17, 13 */
    led_unit_child(T, 0x0d, 0, 0, bits);
    memcpy(mdj_led_bit, bits, sizeof bits);
    snprintf(path, sizeof path, "%s/ledproto900.bin", T);
    FILE *fz = fopen(path, "wb");
    if (fz)
      fclose(fz);
    mdj_out_t q;
    memset(&q, 0, sizeof q);
    q.keyb_fd = open(path, O_WRONLY | O_TRUNC);
    q.vfd_fd = -1;
    q.usb = MDJ_USB_MSD;
    q.dirty = 1;
    mdj_led(&q, LED_VINYL, 1);
    mdj_led(&q, LED_MT, 1);
    mdj_led(&q, LED_REV, 1);
    mdj_led(&q, LED_AUTO_LOOP_4, 1);
    mdj_led(&q, LED_USB, 1);
    mdj_led(&q, LED_RELOOP, 1);
    mdj_led(&q, LED_SYNC, 1);
    flush(&q);
    drv_t dv = {0, 5, 0, 0};
    int nr = replay(path, &dv);
    CHECK(
        nr == 1 && dv.active == ((1u << 7) | (1u << 12) | (1u << 20) | (1u << 17) | (1u << 13)) &&
            dv.last_mux == MDJ_USB_MSD,
        "VINYL, KEYLOCK, REV, AUTO LOOP 4 and USB lit: one record, the driver's state bits 7, 12, 20, 17 and 13 (0x%06x), RELOOP and SYNC (no LED there) nothing; mux 1",
        dv.active);
    close(q.keyb_fd);
    remove(path);
    memcpy(mdj_led_bit, led_def, sizeof led_def);
  }
  if (fails)
    return verdict();
  printf("\nALL LED PROTOCOL TESTS PASSED (%d/%d)\n", oks, oks); /* verify.sh asks for this line */
  return 0;
}
