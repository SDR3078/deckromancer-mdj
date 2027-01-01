/* mdj_lights.h — what the player sends to /dev/keyb: the button LEDs, the USB mux, the sound's power and mute; and
 * which bit is which LED.
 *
 * All of it was read in the driver (modexample.ko: device1_write, device1_ioctl and what they call) and in what the
 * stock app does with it. The jog wheel's display is mdj_jogring.h's.
 *
 * A write to /dev/keyb is exactly 14 bytes: u32 SET mask @0 | u32 CLEAR mask @4 | u32 unused @8 | s16 USB mux @12
 *   - One LED is one bit, 0 to 31, of the two masks. The driver keeps the state of them all (`activeLeds`): it sets
 *     what SET has, clears what CLEAR has, and sends the lot after each (spi_send_leds24). So a bit stays lit until a
 *     CLEAR mask has it.
 *   - The mux says which USB socket is on the bus: 1 = MSD, the front one with the stick; 0 = MIDI, the rear one for a
 *     PC. The driver acts when the value differs from the one before (5 at first), and its init selects MSD. A record
 *     with 0 there throws the stick off the bus. So every record written here carries mdj_out_t's usb, which is
 *     MDJ_USB_MSD from mdj_out_open on: nobody changes it (SAFETY C6). The same value again does nothing to the bus: it
 *     is a plain GPIO write, without a pulse.
 *
 * The ioctls of /dev/keyb (device1_ioctl). The argument is a value, never a pointer, but for F500:
 *   0x4004DF00         IOCTL_SET_AUDIO_FIX_DAC_ERROR: HW_AUDIOOUT_CTRL_SET = 0x1F0000 (DMAWAIT_COUNT). The stock app
 *                      sends it once, right after it has opened the DAC's PCM
 *   0x4004FE00         "audio out enabled/disabled": 1 = the headphone amplifier's power-up (HPVOL/ANACTRL), else PWRDN
 *   0x4004FD00         "audio out tied to GND/bias": 1 = ANACTRL HP_HOLD_GND set (the output is clamped), 0 = let go
 *   0x4004E600         ext-mute (GPIO 15): 1 = muted (the pin is low, as after the driver's init), 0 = live. The stock
 *                      app calls its wrapper with 1 at the start, 0 when the stream runs, 1 at an xrun. The wrapper
 *                      sends only a change from its cache, which is 1 at load (.data 0x2dccbc): so the stock app does
 *                      not mute at its start
 *   0x4004EB00         IOCTL_SET_TOUCH (GPIO 53): the supply of the jog's touch sensor. The driver's init sets 1: not
 *                      needed
 *   0x4004FA00         the unit's type, as the return value (7 -> 6): 0x01/0x05/0x09/0x0d/0x11/0x15
 *   0x4004F000, F100   leds_set(arg), leds_clear(arg): the same as the written record
 *   0x4004F400         IOCTL_SET_USBMUX: usb_mux_set(arg), the same as the record's field. Never sent: a 0 throws the
 *                      stick off the bus, and with it the way back to the stock app (SAFETY C5)
 *   0x4004F500 - F700  the slip blink's start, stop and speed. The start takes a pointer to a struct of 13 bytes, which
 *                      the driver reads without copy_from_user: a number there is an oops, and kernel.panic=1 reboots
 *                      the unit. The player blinks its LEDs itself and sends none of them
 * The player never sends these, which change what the next boot does, or reset hardware:
 *   0x4004FB00         IOCTL_SET_RECOVERY_MODE: RTC PERSISTENT1 bit 1 ("!!! recovery mode asserted"). The ROM reads it
 *                      as NAND_SECONDARY_BOOT: the next reset boots the second firmware copy, and the bit outlives a
 *                      reset. The stock updater sets it around its flash write (FINDINGS Addendum 43). 0x4004FC00 reads
 *                      it
 *   0x4004EC00         IOCTL_RESET_SATA_USB_BRIDGE
 *   0x4004E700         IOCTL_SET_RESET_ETH
 *   0x4004E900, EA00   the flag for a long EJECT
 *   0x4004DC00, DD00   the touch's adjustment in RTC PERSISTENT4, written and read
 *   0x4004DE00         the DAC's fine tune of its sample rate
 *
 * In which order the sound comes on, with these ioctls, is told in mdj_audio.h. Which bit lights which LED was measured
 * on the MDJ-900 alone (mdj_led_900). For other units mdj_led_bit holds guesses; the LED walk (mdj_output_test, or
 * MDJ_DIAG) shows the real ones, and lines `LED_PLAY=bit` in MDJ_KEYMAP.txt set them without a new build. FINDINGS
 * Addendum 38 */
#ifndef MDJ_OUTPUT_H
#define MDJ_OUTPUT_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <signal.h>
#include "mdj_devguard.h" /* --keyb and --vfd may name any node */
#include "mdj_thread.h"   /* mdj_altstack_on: the crash handler's signal stack */
#include "mdj_unit.h"

#define MDJ_LED_BYTES              14
#define MDJ_USB_MSD                1           /* the stick */
#define MDJ_USB_MIDI               0           /* the rear PC socket */
#define MDJ_IOCTL_DAC_FIX          0x4004DF00u /* no argument */
#define MDJ_IOCTL_HP_POWER         0x4004FE00u /* 1 on / 0 off */
#define MDJ_IOCTL_HP_HOLD_GND      0x4004FD00u /* 1 clamp to ground / 0 release */
#define MDJ_IOCTL_EXT_MUTE         0x4004E600u /* 1 MUTED / 0 live */
#define MDJ_IOCTL_TOUCH            0x4004EB00u /* not used: the driver's init enables it */
#define MDJ_IOCTL_UNIT_TYPE        0x4004FA00u
#define MDJ_IOCTL_LED_SET          0x4004F000u /* not used: the write record does the same */
#define MDJ_IOCTL_LED_CLEAR        0x4004F100u
#define MDJ_IOCTL_USBMUX           0x4004F400u
#define MDJ_IOCTL_SLIP_BLINK_START 0x4004F500u /* POINTER argument — never sent (see above) */
#define MDJ_IOCTL_SLIP_BLINK_STOP  0x4004F600u
#define MDJ_IOCTL_SLIP_BLINK_ADJ   0x4004F700u

typedef struct {
  int keyb_fd, vfd_fd;       /* the one descriptor for the input records, the LED records and the ioctls */
  int keyb_errno, vfd_errno; /* why an open failed (EBUSY: something else has the device open) */
  /* LED state wanted / known to be in the driver (after the first write) */
  uint32_t want, have;
  int have_valid;
  int usb; /* MDJ_USB_MSD / MDJ_USB_MIDI, carried in every record */
  uint8_t dirty;
  /* statistics / the last record, for tests */
  uint32_t writes;
  uint8_t last[MDJ_LED_BYTES];
  /* tests capture the ioctl stream; 0 = the real ioctl */
  int (*ioctl_fn)(int fd, unsigned long cmd, unsigned long arg);
  uint32_t ioctls;
  unsigned long last_cmd, last_arg;
  int muted; /* ext-mute state as last sent (1 = muted; the driver boots muted) */
} mdj_out_t;

enum {
  LED_PLAY = 0,
  LED_CUE,
  LED_LOOP_IN,
  LED_LOOP_OUT,
  LED_RELOOP,
  LED_SLIP,
  LED_MT,
  LED_SYNC,
  LED_SHIFT,
  LED_HOT1,
  LED_HOT2,
  LED_HOT3,
  LED_HOT4,
  LED_HOT5,
  LED_HOT6,
  LED_HOT7,
  LED_HOT8,
  LED_MASTER, /* (-1 on a unit that has none) */
  /* (from here on: the MDJ-900 alone has them) */
  LED_VINYL,
  LED_REV,
  LED_AUTO_LOOP_2,
  LED_AUTO_LOOP_4,
  LED_AUTO_LOOP_8,
  LED_AUTO_LOOP_16,
  LED_USB,
  LED_LINK,
  LED__N
};

static const char *const mdj_led_names[LED__N] = {
    "LED_PLAY",  "LED_CUE",  "LED_LOOP_IN",     "LED_LOOP_OUT",    "LED_RELOOP",      "LED_SLIP",
    "LED_MT",    "LED_SYNC", "LED_SHIFT",       "LED_HOT1",        "LED_HOT2",        "LED_HOT3",
    "LED_HOT4",  "LED_HOT5", "LED_HOT6",        "LED_HOT7",        "LED_HOT8",        "LED_MASTER",
    "LED_VINYL", "LED_REV",  "LED_AUTO_LOOP_2", "LED_AUTO_LOOP_4", "LED_AUTO_LOOP_8", "LED_AUTO_LOOP_16",
    "LED_USB",   "LED_LINK"};
/* each LED's bit while the unit's type is not known; -1 = no LED. Bits 0 to 23 alone reach the LEDs (spi_send_leds24).
 * SLIP is bit 21: the driver blinks slip mode with it, and the stock app's SLIP handler sets 0x200000. HOT5 to HOT8
 * would be a fifth to eighth physical button, which no MDJ has: its four pads stand for A-D or for E-H. The other
 * numbers are guesses until a unit's LED walk (docs/BRINGUP.md §6a). The MDJ-900 has its own map, below. LED_NAME=bit
 * lines in MDJ_KEYMAP.txt set any of them */
#define MDJ_LED_DEFAULT {0, 1, 2, 3, 4, 21, 6, 7, 8, 16, 17, 18, 19, -1, -1, -1, -1, 9, -1, -1, -1, -1, -1, -1, -1, -1}
static int8_t mdj_led_bit[LED__N] = MDJ_LED_DEFAULT;
_Static_assert(LED__N <= 32, "an LED's bit in mdj_led_named");
static uint32_t mdj_led_named; /* bit i: MDJ_KEYMAP.txt names LED i, so the unit type's map leaves it alone */

/* the map above again, and nothing named. The player does this at each mount, before the stick's MDJ_KEYMAP.txt and the
 * unit type's map: an LED line of one stick must not hold on the next */
static inline void mdj_led_reset(void) {
  static const int8_t d[LED__N] = MDJ_LED_DEFAULT;
  memcpy(mdj_led_bit, d, sizeof d);
  mdj_led_named = 0;
}

/* the MDJ-900's LEDs, measured on a unit of type 0x0d: each bit was lit alone, the others cleared. 0x05 is assumed to
 * have the same panel. PLAY 0, CUE 2, LOOP IN 4, LOOP OUT 5, LINK 6, VINYL 7, HOT CUE 4 8, HOT CUE 1 9, HOT CUE 2 10,
 * HOT CUE 3 11, KEYLOCK 12 (the master tempo), USB 13, SETTINGS 14, MIDI 15, AUTO LOOP 2/4/8/16 16-19, REV 20, SLIP 21.
 * No LED was seen for RELOOP, SYNC, SHIFT or MASTER: none. Bits 1 and 3 light PLAY and CUE too: left unused. SETTINGS
 * and MIDI stay dark, for the player has no function for them. Bits 22-31 light nothing visible. FINDINGS Addendum 61
 * §6 */
static const int8_t mdj_led_900[LED__N] = {0,  2,  4,  5,  -1, 21, 12, -1, -1, 9,  10, 11, 8,
                                           -1, -1, -1, -1, -1, 7,  20, 16, 17, 18, 19, 13, 6};

/* the map of the unit's type, once that is known (main(), after mdj_keymap_unit): the MDJ-900's for 0x05 and 0x0d,
 * the map above for the other types. An LED that MDJ_KEYMAP.txt names stays as that says, whichever of the two comes
 * first */
static inline void mdj_led_unit(int unit_type) {
  if (!mdj_unit_is_900(unit_type))
    return;
  for (int i = 0; i < LED__N; i++)
    if (!(mdj_led_named >> i & 1))
      mdj_led_bit[i] = mdj_led_900[i];
}

/* Every device of cdmp_drv can be open once: device1_open to device5_open test a counter in the module's .bss and
 * return -EBUSY while it is set, and the release clears it (modexample.ko 0xdc4/0x258). So /dev/keyb is opened once, to
 * read and to write, as the stock app does, and that descriptor serves the 43-byte input records, the 14-byte LED
 * records and the ioctls. A second open of either node anywhere in the player is a bug: the gate runs the device path
 * under single_open_shim.c, which answers EBUSY as the driver does.
 *
 * O_NONBLOCK changes nothing on the unit, for device1_read never sleeps: it samples the GPIOs and returns. In a test it
 * keeps a FIFO or a file that stands in for the node from blocking the main loop. FINDINGS Addendum 42 */
static inline int mdj_out_open(mdj_out_t *o, const char *keyb, const char *vfd) {
  memset(o, 0, sizeof *o);
  o->keyb_fd = open(keyb ? keyb : "/dev/keyb", O_RDWR | O_NONBLOCK);
  o->keyb_errno = o->keyb_fd < 0 ? errno : 0;
  o->vfd_fd = open(vfd ? vfd : "/dev/vfd", O_WRONLY);
  o->vfd_errno = o->vfd_fd < 0 ? errno : 0;
  /* the first flush establishes a known state: everything off, mux = stick */
  o->usb = MDJ_USB_MSD;
  o->have_valid = 0;
  o->dirty = 1;
  o->muted = 1;
  return (o->keyb_fd >= 0) ? 0 : -1;
}

/* the player's check right after mdj_out_open: --keyb and --vfd may name any node. An MTD or memory device is closed
 * again before a record or an ioctl reaches it, as if its open had failed with EACCES (mdj_devguard.h). It is apart
 * from mdj_out_open for the sake of the on-box mdj_output_test, which takes no path and opens /dev/keyb and /dev/vfd
 * alone. The check links fstat, and in that binary this would move the layout it shares with mdj_input_test: the add-on
 * would pack about 7 KB larger, over its cap */
static inline void mdj_out_guard(mdj_out_t *o, const char *keyb, const char *vfd) {
  if (mdj_fd_forbidden(o->keyb_fd, keyb ? keyb : "/dev/keyb")) {
    close(o->keyb_fd);
    o->keyb_fd = -1;
    o->keyb_errno = EACCES;
  }
  if (mdj_fd_forbidden(o->vfd_fd, vfd ? vfd : "/dev/vfd")) {
    close(o->vfd_fd);
    o->vfd_fd = -1;
    o->vfd_errno = EACCES;
  }
}

/* the record that lights the LEDs of `set` and puts out those of `clear`, in r. The USB switch stands in every one
 * (SAFETY C6): with 0 there the driver throws the stick off the bus */
static inline void mdj_out_record(mdj_out_t *o, uint32_t set, uint32_t clear, uint8_t r[MDJ_LED_BYTES]) {
  memset(r, 0, MDJ_LED_BYTES);
  r[0] = (uint8_t)set;
  r[1] = (uint8_t)(set >> 8);
  r[2] = (uint8_t)(set >> 16);
  r[3] = (uint8_t)(set >> 24);
  r[4] = (uint8_t)clear;
  r[5] = (uint8_t)(clear >> 8);
  r[6] = (uint8_t)(clear >> 16);
  r[7] = (uint8_t)(clear >> 24);
  r[12] = (uint8_t)(o->usb & 0xff);
  r[13] = (uint8_t)((o->usb >> 8) & 0xff);
  memcpy(o->last, r, MDJ_LED_BYTES);
  o->writes++;
}

/* one record written, whatever the LEDs are now */
static inline int mdj_out_write(mdj_out_t *o, uint32_t set, uint32_t clear) {
  uint8_t r[MDJ_LED_BYTES];
  mdj_out_record(o, set, clear, r);
  if (o->keyb_fd < 0) {
    return -1;
  }
  return write(o->keyb_fd, r, MDJ_LED_BYTES) == MDJ_LED_BYTES ? 0 : -1;
}

static inline void mdj_led(mdj_out_t *o, int id, int on) {
  if (id < 0 || id >= LED__N || mdj_led_bit[id] < 0)
    return;
  uint32_t m = 1u << mdj_led_bit[id];
  uint32_t nw = on ? (o->want | m) : (o->want & ~m);
  if (nw != o->want) {
    o->want = nw;
    o->dirty = 1;
  }
}

/* bring-up: light exactly one LED bit, or none (bit -1); the mux field stays what it is */
static inline void mdj_out_probe_bit(mdj_out_t *o, int bit) {
  if (bit < 0)
    mdj_out_write(o, 0, 0xffffffffu);
  else
    mdj_out_write(o, 1u << bit, ~(1u << bit));
  o->have_valid = 0;
  o->dirty = 1;
}

/* ---- the audio ioctls (values, not pointers) ---- */
/* the player's only way to an ioctl of /dev/keyb, but for the unit's type (mdj_jog_query_unit): anything but these four
 * is refused here, before the driver sees it. So nothing on the never-send list above can be reached by a slip of the
 * pen, a computed number or a future caller (SAFETY C5) */
static inline int mdj_out_ioctl_allowed(unsigned long cmd) {
  return cmd == MDJ_IOCTL_DAC_FIX || cmd == MDJ_IOCTL_HP_POWER || cmd == MDJ_IOCTL_HP_HOLD_GND ||
         cmd == MDJ_IOCTL_EXT_MUTE;
}

__attribute__((noinline, unused)) static int mdj_out_ioctl(mdj_out_t *o, unsigned long cmd, unsigned long arg) {
  if (!mdj_out_ioctl_allowed(cmd)) {
    errno = EPERM;
    return -1;
  }
  o->ioctls++;
  o->last_cmd = cmd;
  o->last_arg = arg;
  if (o->ioctl_fn)
    return o->ioctl_fn(o->keyb_fd, cmd, arg);
  if (o->keyb_fd < 0) {
    return -1;
  }
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  return ioctl(o->keyb_fd,cmd,arg); }

// clang-format on

static inline int mdj_out_dac_fix(mdj_out_t *o) {
  return mdj_out_ioctl(o, MDJ_IOCTL_DAC_FIX, 0ul);
}

static inline int mdj_out_hp_power(mdj_out_t *o, int on) {
  return mdj_out_ioctl(o, MDJ_IOCTL_HP_POWER, on ? 1ul : 0ul);
}

static inline int mdj_out_hp_hold_gnd(mdj_out_t *o, int hold) {
  return mdj_out_ioctl(o, MDJ_IOCTL_HP_HOLD_GND, hold ? 1ul : 0ul);
}

/* 1 = muted (the driver's state at module load), 0 = outputs live */
static inline int mdj_out_ext_mute(mdj_out_t *o, int mute) {
  o->muted = mute ? 1 : 0;
  return mdj_out_ioctl(o, MDJ_IOCTL_EXT_MUTE, mute ? 1ul : 0ul);
}

/* A crash (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT) leaves the outputs live, and the next process may be the stock
 * app. That does not mute at its start, so its settle signal, 186 ms of full-scale DC, would reach the line outputs. So
 * the handler mutes through the wrapper above: stores and one ioctl, which a signal handler may do. The signal then
 * takes its usual course (SA_RESETHAND, raised again), so the crash itself is unchanged. SIGKILL cannot be caught. The
 * handler has a stack of its own (SA_ONSTACK), so that a stack overflow mutes too (mdj_thread.h). The main thread,
 * which installs it, gets that stack here; every other thread gets one as it starts. FINDINGS Addendum 58 §1.3 */
static mdj_out_t *mdj_crash_out __attribute__((unused));
/* after the mute, and only after it: what else is to be done, when somebody set it. The player's app_au_crash writes
 * out the audio thread's lines that the log does not have yet, with write(2) alone. Where nobody sets it, it is gone
 * from the build */
static void (*mdj_crash_flush)(void) __attribute__((unused));
#define MDJ_CRASH_FLUSH_HOOK 1

static inline void mdj_crash_mute(int sig) {
  if (mdj_crash_out)
    mdj_out_ext_mute(mdj_crash_out, 1);
  if (mdj_crash_flush)
    mdj_crash_flush();
  raise(sig);
}

static inline void mdj_out_crash_mute_install(mdj_out_t *o) {
  static const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
  mdj_crash_out = o;
  (void)mdj_altstack_on();
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = mdj_crash_mute;
  sa.sa_flags = SA_RESETHAND | SA_NODEFER | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++)
    sigaction(sigs[i], &sa, 0);
}

#include <stdlib.h> /* strtol, for mdj_led_map_line */

/* one line of MDJ_KEYMAP.txt that begins with LED_: NAME=bit (0 to 31, or -1 for none), and behind the bit a blank, '#'
 * or the line's end. mdj_keymap_load hands it over, with its BOM, leading blanks, the blanks around its '=' and an
 * overlong tail already gone, and logs a refusal with the line's number. 1: taken. 0: an LED name that the player does
 * not know, or no LED line. -1: a value that it does not read */
static inline int mdj_led_map_line(const char *line) {
  const char *eq = strchr(line, '=');
  int i = 0;
  long b = -2;
  char *e;
  if (strncmp(line, "LED_", 4) || !eq)
    return 0;
  while (i < LED__N && (strncmp(line, mdj_led_names[i], (size_t)(eq - line)) || mdj_led_names[i][eq - line]))
    i++;
  if (i == LED__N)
    return 0;
  const char *v = eq + 1;
  if ((*v >= '0' && *v <= '9') || (*v == '-' && v[1] >= '0' && v[1] <= '9')) {
    errno = 0;
    b = strtol(v, &e, 10);
    if (errno || !(*e == 0 || *e == ' ' || *e == '\t' || *e == '\r' || *e == '\n' || *e == '#'))
      b = -2;
  }
  if (b < -1 || b > 31)
    return -1;
  mdj_led_bit[i] = (int8_t)b;
  mdj_led_named |= 1u << i;
  return 1;
}

static inline void mdj_out_close(mdj_out_t *o) {
  if (o->keyb_fd >= 0)
    close(o->keyb_fd);
  if (o->vfd_fd >= 0)
    close(o->vfd_fd);
}
#endif
