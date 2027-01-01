/* mdj_input.h — the buttons, the knobs and the jog as the driver gives them: the 43-byte record of /dev/keyb, taken
 * apart. What each byte is: docs/HARDWARE-ABI.md. Which button a ladder's word means: mdj_keymap.h. */
#ifndef MDJ_INPUT_H
#define MDJ_INPUT_H
#include <stdint.h>
#define MDJ_KEYB_REC 43
#define MDJ_LED_REC  14

typedef struct {
  /* the three button ladders, which are not bits: 0xFFFFFFFF while no button is down, else (bank<<16)|adc */
  uint32_t keys[3];
  uint32_t pitch;        /* pitch fader (LRADC, filtered) */
  int16_t rotary;        /* browse encoder delta since last read */
  uint16_t eject, shift; /* buttons */
  uint16_t touch;        /* jog touch sensor */
  uint8_t knob[3];
  int16_t jog; /* JOG delta (encoder ticks since last read) */
  /* the three GPIO buttons, 1 while pressed. The raw fields above are the levels of the pins (FINDINGS Addendum 42):
   *   EJECT  GPIO 21, active-low: the driver's own poller for a long press (eject_repeat_poller) and cdmp_next take 0
   *          for pressed
   *   SHIFT  GPIO 49, active-low: cdmp_next takes 0 for held (0x5d58c: orrs; moveq r4,#1)
   *   TOUCH  GPIO 60, already turned round by the driver (keyboard_read_touchwheel: eor r0,#1): anything but 0 is
   *          touched, for cdmp_next too */
  uint8_t eject_down, shift_down, touched;
} mdj_input_t;

/* decode one 43-byte record; returns 0 on success */
__attribute__((noinline, unused)) static int mdj_input_decode(const uint8_t *b, mdj_input_t *o) {
#define U32(i) ((uint32_t)b[i] | ((uint32_t)b[i + 1] << 8) | ((uint32_t)b[i + 2] << 16) | ((uint32_t)b[i + 3] << 24))
#define U16(i) ((uint16_t)(b[i] | (b[i + 1] << 8)))
  o->keys[0] = U32(0);
  o->keys[1] = U32(4);
  o->keys[2] = U32(8);
  o->pitch = U32(12);
  o->rotary = (int16_t)U16(16);
  o->eject = U16(30);
  o->shift = U16(32);
  o->touch = U16(34);
  o->knob[0] = b[37];
  o->knob[1] = b[38];
  o->knob[2] = b[39];
  o->jog = (int16_t)U16(41);
  o->eject_down = (o->eject == 0);
  o->shift_down = (o->shift == 0);
  o->touched = (o->touch != 0);
  return 0;
#undef U32
#undef U16
}

/* the state with nothing pressed, which the player holds before its first read. Not zeros: that would be a button of
 * bank 0 at ADC 0, and EJECT and SHIFT rest at 1 */
static inline void mdj_input_idle(mdj_input_t *o) {
  static const mdj_input_t idle = {{0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu}, 0, 0, 1, 1, 0, {0, 0, 0}, 0, 0, 0, 0};
  *o = idle;
}
#endif
