/* mdj_input.h — control-surface input layer for the MDJ (cdmpnext) replacement player.
 * Reads the 43-byte /dev/keyb record defined by modexample.ko (see HARDWARE-ABI.md). */
#ifndef MDJ_INPUT_H
#define MDJ_INPUT_H
#include <stdint.h>
#define MDJ_KEYB_REC 43
#define MDJ_LED_REC  14
typedef struct {
  uint32_t keys[3];      /* the three button ladders: 0xFFFFFFFF = none down, else (bank<<16)|adc — not bits (Addendum 57; mdj_keymap.h) */
  uint32_t pitch;        /* pitch fader (LRADC, filtered) */
  int16_t  rotary;       /* browse encoder delta since last read */
  uint16_t eject, shift; /* buttons */
  uint16_t touch;        /* jog touch sensor */
  uint8_t  knob[3];
  int16_t  jog;          /* JOG delta (encoder ticks since last read) */
  /* the three GPIO buttons, normalised. The raw u16 fields above are GPIO LEVELS (FINDINGS Addendum 42):
   *   EJECT  GPIO 21, active-LOW: the driver's own long-eject poller (eject_repeat_poller) counts while it reads 0,
   *          and cdmp_next raises its eject key when the field is 0.
   *   SHIFT  GPIO 49, active-LOW: cdmp_next sets its SHIFT flag when the field is 0 (0x5d58c: orrs; moveq r4,#1).
   *   TOUCH  GPIO 60, already inverted by the driver (keyboard_read_touchwheel: eor r0,#1): nonzero = touched;
   *          cdmp_next raises its touch event when the field is nonzero.
   * Before Addendum 42 the player took shift!=0 as "held": every shifted function would have been inverted on the unit. */
  uint8_t  eject_down, shift_down, touched;
} mdj_input_t;
/* decode one 43-byte record; returns 0 on success */
__attribute__((noinline,unused)) static int mdj_input_decode(const uint8_t*b, mdj_input_t*o){
  #define U32(i) ((uint32_t)b[i]|((uint32_t)b[i+1]<<8)|((uint32_t)b[i+2]<<16)|((uint32_t)b[i+3]<<24))
  #define U16(i) ((uint16_t)(b[i]|(b[i+1]<<8)))
  o->keys[0]=U32(0); o->keys[1]=U32(4); o->keys[2]=U32(8);
  o->pitch=U32(12); o->rotary=(int16_t)U16(16);
  o->eject=U16(30); o->shift=U16(32); o->touch=U16(34);
  o->knob[0]=b[37]; o->knob[1]=b[38]; o->knob[2]=b[39];
  o->jog=(int16_t)U16(41);
  o->eject_down=(o->eject==0); o->shift_down=(o->shift==0); o->touched=(o->touch!=0);
  return 0;
  #undef U32
  #undef U16
}
/* the state with nothing pressed, as an idle record decodes: every ladder 0xFFFFFFFF, EJECT and SHIFT at their rest level 1.
 * What the player holds before its first read (Addendum 58 review F36: a zeroed one reads bank 0 at ADC 0, a position of
 * the stock app's play control, so a key mapped there had an edge on the first record) */
static inline void mdj_input_idle(mdj_input_t*o){
  static const mdj_input_t idle={{0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu},0,0,1,1,0,{0,0,0},0,0,0,0};
  *o=idle;
}
#endif
