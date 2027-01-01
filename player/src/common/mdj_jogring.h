/* mdj_jogring.h — the display in the jog wheel's hub ("round VFD" in Gemini's code), through /dev/vfd: the platter's
 * marker, the cue's marker, VINYL.
 *
 * Which display a unit has follows from its type (mdj_unit.h):
 *   0x01, 0x05  an HT1621 glass of 128 segments: two rings of 58, and icons
 *   0x09, 0x0d  a ring of 36 LEDs, and 2 VINYL LEDs
 *   0x11, 0x15  nothing: the driver ignores what is written to /dev/vfd
 *
 * What /dev/vfd takes:
 *   8 bytes  4 x u16 LE {is_cmd, cmd, addr, nibble}. is_cmd != 0: an HT1621 command (cmd>>1 is the datasheet's byte;
 *            the driver's init is BIAS 1/3 4COM, SYS EN, TIMER DIS, LCD ON, and it zeroes the RAM at the open). Else
 *            WRITE RAM: addr 0 to 31 = nibble (4 bits, COM0 to 3)
 *   4 bytes  {u16 led, u8 b2, u8 b3}. b3 == 0: clear the ring and light LED `led` (0 to 35; above 35: all off). b3 !=
 *            0: light the two VINYL LEDs (the driver's 0x24 and 0x25) when b2 is not 0, else clear them
 *
 * The glass's segments, from the stock tables at cdmp_next .data 0x2dcc58 and 0x2dcc67 and its rule for the bits:
 *   - A ring's position p (0 to 57) is nibble k = p/4, bit = k==14 ? 1-(p%4) : k odd ? 3-(p%4) : p%4, at the address
 *     MDJ_JOG_RING_A[k] (the stock app's "group 3", its rotating marker) or MDJ_JOG_RING_B[k] ("group 2", its cue
 *     marker).
 *   - The icons: address 29 bit 3 is VINYL (the stock app sets it when the jog mode is 3). Address 29 bit 2 is a second
 *     icon, which the stock app sets and clears with the jog's state, touch or slip: which one it is, only the glass
 *     can tell. 28.2, 28.3, 30.x and 31.x are not used.
 *
 * What we show, as the jog display of a CDJ-2000 does: one revolution is 1.8 s of the track (33 1/3 rpm). Ring A has a
 * marker at the playhead's angle, 3 segments wide, 1 while paused. Ring B has one segment at the cue's angle: the two
 * stand in line when the playhead is on the cue, or whole revolutions away from it, which helps to turn back to it by
 * hand. The VINYL icon follows the jog mode, the second icon the touch. The LED ring has one dot, the platter's.
 *
 * The main loop calls it 25 times a second (app_jog). What was last written is kept, so only the nibbles and LEDs that
 * changed go out: about 2 writes for a step of the marker. FINDINGS Addendum 28 */
#ifndef MDJ_JOG_H
#define MDJ_JOG_H
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include "mdj_devguard.h" /* the vfd path may name any node */
#include "mdj_unit.h"

#define MDJ_IOCTL_UNIT_TYPE 0x4004FA00u

enum { MDJ_JOG_NONE = 0, MDJ_JOG_HT1621 = 1, MDJ_JOG_LEDRING = 2 };

#define MDJ_JOG_SEG    58   /* segments per ring (HT1621 glass) */
#define MDJ_JOG_LEDS   36   /* LEDs on the LED-ring variant */
#define MDJ_JOG_REV_MS 1800 /* one revolution of the display = 1.8 s of audio (33 1/3 rpm) */
#define MDJ_JOG_NOCUE  0xffffffffu

static const uint8_t MDJ_JOG_RING_A[15] = {0, 3, 4, 7, 8, 11, 12, 15, 16, 19, 20, 23, 24, 27, 28};
static const uint8_t MDJ_JOG_RING_B[15] = {1, 2, 5, 6, 9, 10, 13, 14, 17, 18, 21, 22, 25, 26, 29};
#define MDJ_JOG_ICON_ADDR  29
#define MDJ_JOG_ICON_VINYL 8 /* bit 3 */
#define MDJ_JOG_ICON_TOUCH 4 /* bit 2 — glyph to confirm on the unit */

/* ring position -> (address, bit) exactly as the stock firmware maps it */
static inline void mdj_jog_seg(int ring_b, int p, uint8_t *addr, uint8_t *bit) {
  int k = p >> 2, b = p & 3;
  if (k == 14)
    b = 1 - b;
  else if (k & 1)
    b = 3 - b;
  *addr = (ring_b ? MDJ_JOG_RING_B : MDJ_JOG_RING_A)[k];
  *bit = (uint8_t)b;
}

typedef struct {
  int fd, kind, unit_type;
  uint8_t want[32], shadow[32]; /* HT1621 RAM image: desired / last written (0xff = unknown) */
  int led_want, led_shadow;     /* LED ring: lit LED index or -1 */
  int vinyl_want, vinyl_shadow;
  int writes, errors; /* statistics (tests, bring-up log) */
  /* last model inputs, to skip work when nothing moved */
  int last_a, last_b, last_w, last_icons;
} mdj_jog_t;

/* the unit's type, by the driver on `keyb_fd`; -1: it could not be asked */
// clang-format off: firmware/brick_audit.py compares these lines with its own
static inline int mdj_jog_query_unit(int keyb_fd){ if(keyb_fd<0) return -1; int r=ioctl(keyb_fd,MDJ_IOCTL_UNIT_TYPE,0); return r<0?-1:r; }

// clang-format on

static inline int mdj_jog_kind_for(int unit_type) {
  switch (unit_type) {
  case MDJ_UNIT_1000_VFD:
  case MDJ_UNIT_750_VFD:
    return MDJ_JOG_HT1621;
  case MDJ_UNIT_1000_LED:
  case MDJ_UNIT_750_LED:
    return MDJ_JOG_LEDRING;
  default:
    return MDJ_JOG_NONE;
  }
}

/* on a descriptor that is open already (mdj_out_t's, a test's), or -1: then it is only counted */
static inline void mdj_jog_attach(mdj_jog_t *j, int fd, int unit_type) {
  memset(j, 0, sizeof *j);
  j->fd = fd;
  j->unit_type = unit_type;
  j->kind = mdj_jog_kind_for(unit_type);
  memset(j->shadow, 0xff, sizeof j->shadow);
  j->led_want = j->led_shadow = -1;
  j->vinyl_shadow = -1;
  j->last_a = j->last_b = j->last_w = j->last_icons = -1;
}

/* --- raw frames --- */
static inline int mdj_jog_write_nibble(mdj_jog_t *j, uint8_t addr, uint8_t nib) {
  uint8_t f[8] = {0, 0, 0, 0, (uint8_t)addr, 0, (uint8_t)(nib & 15), 0};
  j->writes++;
  if (j->fd < 0)
    return 0;
  if (write(j->fd, f, 8) != 8) {
    j->errors++;
    return -1;
  }
  return 0;
}

static inline int mdj_jog_write_led(mdj_jog_t *j, int led) { /* led<0 = all off */
  uint8_t f[4] = {(uint8_t)(led < 0 ? 0xff : led), (uint8_t)(led < 0 ? 0xff : led >> 8), 0, 0};
  j->writes++;
  if (j->fd < 0)
    return 0;
  if (write(j->fd, f, 4) != 4) {
    j->errors++;
    return -1;
  }
  return 0;
}

static inline int mdj_jog_write_vinyl(mdj_jog_t *j, int on) {
  uint8_t f[4] = {0, 0, (uint8_t)(on ? 1 : 0), 1};
  j->writes++;
  if (j->fd < 0)
    return 0;
  if (write(j->fd, f, 4) != 4) {
    j->errors++;
    return -1;
  }
  return 0;
}

/* --- model --- */
static inline void mdj_jog_set(mdj_jog_t *j, int ring_b, int p, int on) {
  uint8_t a, b;
  p %= MDJ_JOG_SEG;
  if (p < 0)
    p += MDJ_JOG_SEG;
  mdj_jog_seg(ring_b, p, &a, &b);
  if (on)
    j->want[a] |= (uint8_t)(1u << b);
  else
    j->want[a] &= (uint8_t)~(1u << b);
}

/* angle of a track position in display units (0..n-1): one revolution per 1.8 s */
static inline int mdj_jog_angle(uint32_t pos_frames, uint32_t rate_hz, int n) {
  uint32_t rev = rate_hz * 9u / 5u;
  if (!rev)
    return 0;
  uint32_t r = pos_frames % rev;
  return (int)(((uint64_t)r * (uint32_t)n) / rev);
}

/* flush: write only what changed */
static inline int mdj_jog_flush(mdj_jog_t *j) {
  int err = 0;
  if (j->kind == MDJ_JOG_HT1621) {
    for (int a = 0; a < 32; a++)
      if (j->want[a] != j->shadow[a]) {
        if (mdj_jog_write_nibble(j, (uint8_t)a, j->want[a]) == 0)
          j->shadow[a] = j->want[a];
        else
          err = -1;
      }
  } else if (j->kind == MDJ_JOG_LEDRING) {
    if (j->led_want != j->led_shadow) {
      if (mdj_jog_write_led(j, j->led_want) == 0)
        j->led_shadow = j->led_want;
      else
        err = -1;
    }
    if (j->vinyl_want != j->vinyl_shadow) {
      if (mdj_jog_write_vinyl(j, j->vinyl_want) == 0)
        j->vinyl_shadow = j->vinyl_want;
      else
        err = -1;
    }
  }
  return err;
}

/* The whole thing in one call. pos/cue in frames at rate_hz; cue==MDJ_JOG_NOCUE hides the cue marker. */
static inline int mdj_jog_update(mdj_jog_t *j, uint32_t pos, uint32_t rate_hz, uint32_t cue, int playing, int vinyl,
                                 int touched) {
  if (j->kind == MDJ_JOG_NONE)
    return 0;
  int n = j->kind == MDJ_JOG_HT1621 ? MDJ_JOG_SEG : MDJ_JOG_LEDS;
  int a = mdj_jog_angle(pos, rate_hz, n), b = cue == MDJ_JOG_NOCUE ? -1 : mdj_jog_angle(cue, rate_hz, n),
      w = playing ? 3 : 1;
  int icons = (vinyl ? MDJ_JOG_ICON_VINYL : 0) | (touched ? MDJ_JOG_ICON_TOUCH : 0);
  if (a == j->last_a && b == j->last_b && w == j->last_w && icons == j->last_icons)
    return 0;
  j->last_a = a;
  j->last_b = b;
  j->last_w = w;
  j->last_icons = icons;
  if (j->kind == MDJ_JOG_HT1621) {
    memset(j->want, 0, sizeof j->want);
    mdj_jog_set(j, 0, a, 1);
    if (w == 3) {
      mdj_jog_set(j, 0, a - 1, 1);
      mdj_jog_set(j, 0, a + 1, 1);
    }
    if (b >= 0)
      mdj_jog_set(j, 1, b, 1);
    j->want[MDJ_JOG_ICON_ADDR] = (uint8_t)((j->want[MDJ_JOG_ICON_ADDR] & 3) | icons);
  } else {
    /* the LED ring has one dot: the platter marker */
    j->led_want = a;
    j->vinyl_want = vinyl ? 1 : 0;
  }
  return mdj_jog_flush(j);
}

/* bring-up: light one ring segment / LED (ring_b for the inner ring); -1 = clear */
static inline int mdj_jog_probe(mdj_jog_t *j, int ring_b, int p) {
  if (j->kind == MDJ_JOG_HT1621) {
    memset(j->want, 0, sizeof j->want);
    if (p >= 0)
      mdj_jog_set(j, ring_b, p, 1);
  } else if (j->kind == MDJ_JOG_LEDRING)
    j->led_want = p < 0 ? -1 : p % MDJ_JOG_LEDS;
  else
    return 0;
  j->last_a = -1;
  return mdj_jog_flush(j);
}
#endif
