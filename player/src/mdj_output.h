/* mdj_output.h — control-surface OUTPUTS: button LEDs, the USB mux, the audio power/mute ioctls; the jog
 * display is mdj_jog.h. Everything here is read from the driver (modexample.ko: device1_write,
 * device1_ioctl and the helpers they call) and from the stock app's use of it — FINDINGS Addendum 38.
 *
 *   /dev/keyb write, exactly 14 bytes:   u32 SET mask @0 | u32 CLEAR mask @4 | u32 unused @8 | s16 USB mux @12
 *     - the driver keeps a 32-bit LED state (`activeLeds`): leds_set(state |= SET), leds_clear(state &= ~CLEAR),
 *       each followed by spi_send_leds24(state). It is NOT a bitmap of the wanted state: a bit stays lit until it
 *       is in a CLEAR mask. One LED = one bit 0..31 of these masks.
 *     - the mux field is compared with the driver's previous value (initially 5) and, when different, usb_mux_set():
 *       1 = MSD = the front USB socket, the stick ("Driver: selecting USB MUX = MSD"); 0 = MIDI = the rear PC
 *       socket. The driver's init selects MSD. So a 14-byte write carrying 0 there — which a zeroed "bitmap" did —
 *       throws the stick off the bus. Every record this file writes carries MDJ_USB_MSD unless mdj_out_usb() says
 *       otherwise (a MIDI/PC mode, when it exists). usb_mux_set is a plain GPIO write (no pulse): re-sending the
 *       current value does nothing to the bus.
 *
 *   /dev/keyb ioctls (device1_ioctl; the argument is a VALUE, never a pointer, except F500):
 *     0x4004DF00  IOCTL_SET_AUDIO_FIX_DAC_ERROR    HW_AUDIOOUT_CTRL_SET = 0x1F0000 (DMAWAIT_COUNT); the stock app
 *                                                  sends it once, right after opening the DAC's PCM.
 *     0x4004FE00  "audio out enabled/disabled"     1: headphone-amp power-up sequence (HPVOL/ANACTRL), else PWRDN
 *     0x4004FD00  "audio out tied to GND/bias"     1: ANACTRL HP_HOLD_GND set (output clamped), 0: released
 *     0x4004E600  ext-mute (GPIO 15)               1 = MUTED (GPIO low, the driver's init state), 0 = LIVE.
 *                                                  The stock app calls its wrapper with 1 at start, 0 when the stream
 *                                                  runs, 1 on an xrun; but the wrapper issues E600 only on a change from
 *                                                  its cache (.data 0x2dccbc, 1 at load), so the 1 at start sends
 *                                                  nothing — it never mutes at its start (AUD-7, mdj_crash_mute below);
 *                                                  muted at start only from the driver's load state (review critic-5).
 *     0x4004EB00  IOCTL_SET_TOUCH (GPIO 53)        jog touch sensor supply; the driver's init sets 1. Not needed.
 *     0x4004FA00  unit type                        return value (7 -> 6): 0x01/0x05/0x09/0x0d/0x11/0x15
 *     0x4004F000 / F100                            leds_set(arg) / leds_clear(arg) — same as the write record
 *     0x4004F400  IOCTL_SET_USBMUX                 usb_mux_set(arg) — same as the write record's field
 *     0x4004F500 / F600 / F700                     slip blink start / stop / adjust. START takes a POINTER to a
 *                                                  13-byte struct that the driver reads without copy_from_user:
 *                                                  an integer there oopses the kernel (kernel.panic=1 reboots the
 *                                                  box). The player blinks its LEDs itself and never sends these.
 *   NEVER sent by the player (boot/persistent state or hardware resets):
 *     0x4004FB00  IOCTL_SET_RECOVERY_MODE: RTC PERSISTENT1 bit 1 ("!!! recovery mode asserted") — which the ROM reads
 *                 as NAND_SECONDARY_BOOT: the next reset boots the second firmware copy (the stock updater sets it around
 *                 its flash write, Addendum 43) — survives a reset; 0x4004FC00 reads it.
 *     0x4004EC00  IOCTL_RESET_SATA_USB_BRIDGE;  0x4004E700 IOCTL_SET_RESET_ETH;  0x4004E900/EA00 long-eject flag;
 *     0x4004DC00/DD00 touch adjustment constant in RTC PERSISTENT4 (write/read);  0x4004DE00 DAC volume register.
 *
 * The audio power-up protocol that goes with these ioctls (the stock app's, replayed by mdj_audio.h /
 * mdj_player.c): ext-mute 1 -> PCM open -> DAC fix -> 371 ms "settle" signal (full-scale DC, then a linear ramp
 * to 0) during which, 180 ms in, "audio out enabled" (1) and "tied to bias" (0) -> silence -> ext-mute 0.
 *
 * The LED bit numbers: on the MDJ-900 (unit type 0x0d, each bit lit alone on the first unit and named by its owner, FINDINGS
 * Addendum 61 §6; 0x05 assumed the same panel) its own map (mdj_led_900, mdj_led_unit); elsewhere placeholders until the LED walk on
 * the unit (mdj_output_test, or the MDJ_DIAG dump) says which bit lights which LED; MDJ_KEYMAP.txt lines `LED_PLAY=bit` override
 * them without a rebuild. */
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
#include "mdj_devguard.h"                                /* --keyb and --vfd may name any node: never an MTD or memory device (G4) */
#include "mdj_thread.h"                                  /* mdj_altstack_on: the crash handler's signal stack (F30) */

#define MDJ_LED_BYTES 14
#define MDJ_USB_MSD 1                                    /* the stick */
#define MDJ_USB_MIDI 0                                   /* the rear PC socket */
#define MDJ_IOCTL_DAC_FIX          0x4004DF00u           /* no argument */
#define MDJ_IOCTL_HP_POWER         0x4004FE00u           /* 1 on / 0 off */
#define MDJ_IOCTL_HP_HOLD_GND      0x4004FD00u           /* 1 clamp to ground / 0 release */
#define MDJ_IOCTL_EXT_MUTE         0x4004E600u           /* 1 MUTED / 0 live */
#define MDJ_IOCTL_TOUCH            0x4004EB00u           /* not used: the driver's init enables it */
#define MDJ_IOCTL_UNIT_TYPE        0x4004FA00u
#define MDJ_IOCTL_LED_SET          0x4004F000u           /* not used: the write record does the same */
#define MDJ_IOCTL_LED_CLEAR        0x4004F100u
#define MDJ_IOCTL_USBMUX           0x4004F400u
#define MDJ_IOCTL_SLIP_BLINK_START 0x4004F500u           /* POINTER argument — never sent (see above) */
#define MDJ_IOCTL_SLIP_BLINK_STOP  0x4004F600u
#define MDJ_IOCTL_SLIP_BLINK_ADJ   0x4004F700u

typedef struct {
  int keyb_fd, vfd_fd;                                   /* /dev/keyb: the ONE descriptor for input reads, LED writes and ioctls */
  int keyb_errno, vfd_errno;                             /* why an open failed (EBUSY: something else has the device open) */
  uint32_t want, have; int have_valid;                   /* LED state wanted / known to be in the driver (after the first write) */
  int usb;                                               /* MDJ_USB_MSD / MDJ_USB_MIDI, carried in every record */
  uint8_t dirty;
  uint32_t writes; uint8_t last[MDJ_LED_BYTES];          /* statistics / the last record, for tests */
  int (*ioctl_fn)(int fd,unsigned long cmd,unsigned long arg);   /* tests capture the ioctl stream; 0 = the real ioctl */
  uint32_t ioctls; unsigned long last_cmd, last_arg;
  int muted;                                             /* ext-mute state as last sent (1 = muted; the driver boots muted) */
} mdj_out_t;

enum { LED_PLAY=0, LED_CUE, LED_LOOP_IN, LED_LOOP_OUT, LED_RELOOP, LED_SLIP, LED_MT, LED_SYNC, LED_SHIFT,
       LED_HOT1, LED_HOT2, LED_HOT3, LED_HOT4, LED_HOT5, LED_HOT6, LED_HOT7, LED_HOT8, LED_MASTER,     /* LED_MASTER (Addendum 53): -1 = none, as on a unit without one */
       LED_VINYL, LED_REV, LED_AUTO_LOOP_2, LED_AUTO_LOOP_4, LED_AUTO_LOOP_8, LED_AUTO_LOOP_16, LED_USB, LED_LINK, LED__N };   /* the MDJ-900's (test player C) */
static const char*const mdj_led_names[LED__N]={"LED_PLAY","LED_CUE","LED_LOOP_IN","LED_LOOP_OUT","LED_RELOOP","LED_SLIP","LED_MT","LED_SYNC","LED_SHIFT",
  "LED_HOT1","LED_HOT2","LED_HOT3","LED_HOT4","LED_HOT5","LED_HOT6","LED_HOT7","LED_HOT8","LED_MASTER",
  "LED_VINYL","LED_REV","LED_AUTO_LOOP_2","LED_AUTO_LOOP_4","LED_AUTO_LOOP_8","LED_AUTO_LOOP_16","LED_USB","LED_LINK"};
/* bit numbers (only 0-23 reach the LEDs: spi_send_leds24). SLIP is bit 21: the driver blinks slip mode by toggling bit 21 and
 * the stock app's SLIP handler sets 0x200000 (Addendum 58). HOT5-HOT8 are the fifth to eighth physical buttons, which no MDJ has
 * (four pads, the bank switching them between A-D and E-H): no LED. On the MDJ-900 the map below (mdj_led_unit); elsewhere the others
 * are PLACEHOLDERS until a unit's LED walk (BRINGUP §6a, mdj_output_test) names them, and the MDJ-900's own LEDs (VINYL to LINK) have
 * none. LED_NAME=bit lines in MDJ_KEYMAP.txt set them. -1 = no LED. */
#define MDJ_LED_DEFAULT {0,1,2,3,4,21,6,7,8, 16,17,18,19,-1,-1,-1,-1, 9, -1,-1,-1,-1,-1,-1,-1,-1}
static int8_t mdj_led_bit[LED__N]=MDJ_LED_DEFAULT;
_Static_assert(LED__N<=32,"an LED's bit in mdj_led_named");
static uint32_t mdj_led_named;                           /* bit i: MDJ_KEYMAP.txt named LED i (LED_NAME=bit), so the unit type's map leaves it */
/* the map above again, nothing named: the player's, at each mount, before the stick's MDJ_KEYMAP.txt and the unit type's map (the eighth
 * review's critic-2: an LED line of one stick stayed in force on the next, release A59; FINDINGS Addendum 82 §12) */
static inline void mdj_led_reset(void){ static const int8_t d[LED__N]=MDJ_LED_DEFAULT; memcpy(mdj_led_bit,d,sizeof d); mdj_led_named=0; }
/* the MDJ-900's LEDs: unit type 0x0d, each bit lit alone on the first unit, the others cleared, and named by its owner (FINDINGS Addendum
 * 61 §6, HARDWARE-ABI's table); 0x05 assumed the same panel. PLAY 0, CUE 2, LOOP IN 4, LOOP OUT 5, LINK 6, VINYL 7, HOT CUE 4 8, HOT CUE 1
 * 9, HOT CUE 2 10, HOT CUE 3 11, KEYLOCK 12 (the master tempo), USB 13, SETTINGS 14, MIDI 15, AUTO LOOP 2/4/8/16 16-19, REV 20, SLIP 21.
 * No LED was seen for RELOOP, SYNC, SHIFT or MASTER: none. Bits 1 and 3 light PLAY and CUE too: left unused. SETTINGS and MIDI stay
 * dark (the player has no function for them); bits 22-31 light nothing visible */
static const int8_t mdj_led_900[LED__N]={0,2,4,5,-1,21,12,-1,-1, 9,10,11,8,-1,-1,-1,-1, -1, 7,20,16,17,18,19,13,6};
/* the unit type's LED map once it is known (main(), after mdj_keymap_unit): the MDJ-900's on 0x05/0x0d, the LEDs MDJ_KEYMAP.txt named
 * left as it says (before or after this, as the keys: review F6); the other unit types keep the map above */
static inline void mdj_led_unit(int unit_type){ if(unit_type!=0x05&&unit_type!=0x0d) return;
  for(int i=0;i<LED__N;i++) if(!(mdj_led_named>>i&1)) mdj_led_bit[i]=mdj_led_900[i]; }

/* Every cdmp_drv device is SINGLE-OPEN: device1_open..device5_open test a per-device counter in the module's .bss and
 * return -EBUSY while it is set; the release handler clears it (modexample.ko 0xdc4/0x258; FINDINGS Addendum 42). So
 * /dev/keyb is opened once, read-write, as the stock app does (`open("/dev/keyb", O_RDWR)`), and that descriptor serves the
 * 43-byte input reads, the 14-byte LED records and the ioctls. O_NONBLOCK: device1_read never sleeps (it samples the
 * GPIOs and returns), so the flag changes nothing on the unit; it keeps a FIFO or file standing in for it in tests from
 * blocking the main loop. A second open of either node anywhere in the player is a bug (verify.sh runs the device path
 * under single_open_shim.c, which gives EBUSY exactly like the driver). */
static inline int mdj_out_open(mdj_out_t*o,const char*keyb,const char*vfd){
  memset(o,0,sizeof *o);
  o->keyb_fd=open(keyb?keyb:"/dev/keyb",O_RDWR|O_NONBLOCK); o->keyb_errno=o->keyb_fd<0?errno:0;
  o->vfd_fd=open(vfd?vfd:"/dev/vfd",O_WRONLY); o->vfd_errno=o->vfd_fd<0?errno:0;
  o->usb=MDJ_USB_MSD; o->have_valid=0; o->dirty=1; o->muted=1;   /* the first flush establishes a known state: everything off, mux = stick */
  return (o->keyb_fd>=0)?0:-1;
}
/* the player's check right after mdj_out_open (Addendum 58 review G4): --keyb and --vfd may name any node, and an MTD or
 * memory device in either place is closed again before any record or ioctl reaches it, as if its open had failed with
 * EACCES (mdj_devguard.h). It is apart from mdj_out_open so that the on-box mdj_output_test builds as small as it does: the
 * check links fstat, and in that binary it moved the layout it shares with mdj_input_test (the add-on then compressed about
 * 7 KB larger, over its cap). mdj_output_test takes no device paths since the second check of the review's fixes: it always
 * opens /dev/keyb and /dev/vfd, so nothing typed can point it elsewhere (second review S33). */
static inline void mdj_out_guard(mdj_out_t*o,const char*keyb,const char*vfd){
  if(mdj_fd_forbidden(o->keyb_fd,keyb?keyb:"/dev/keyb")){ close(o->keyb_fd); o->keyb_fd=-1; o->keyb_errno=EACCES; }
  if(mdj_fd_forbidden(o->vfd_fd,vfd?vfd:"/dev/vfd")){ close(o->vfd_fd); o->vfd_fd=-1; o->vfd_errno=EACCES; } }
/* one raw record */
static inline int mdj_out_write(mdj_out_t*o,uint32_t set,uint32_t clear){
  uint8_t r[MDJ_LED_BYTES]; memset(r,0,sizeof r);
  r[0]=(uint8_t)set; r[1]=(uint8_t)(set>>8); r[2]=(uint8_t)(set>>16); r[3]=(uint8_t)(set>>24);
  r[4]=(uint8_t)clear; r[5]=(uint8_t)(clear>>8); r[6]=(uint8_t)(clear>>16); r[7]=(uint8_t)(clear>>24);
  r[12]=(uint8_t)(o->usb&0xff); r[13]=(uint8_t)((o->usb>>8)&0xff);
  memcpy(o->last,r,sizeof r); o->writes++;
  if(o->keyb_fd<0){ return -1; }
  return write(o->keyb_fd,r,MDJ_LED_BYTES)==MDJ_LED_BYTES?0:-1;
}
static inline void mdj_led(mdj_out_t*o,int id,int on){ if(id<0||id>=LED__N||mdj_led_bit[id]<0) return; uint32_t m=1u<<mdj_led_bit[id];
  uint32_t nw=on?(o->want|m):(o->want&~m); if(nw!=o->want){ o->want=nw; o->dirty=1; } }
/* send the difference (or, the first time, the whole state with everything else cleared) */
static inline void mdj_out_flush(mdj_out_t*o){
  if(!o->dirty) return;
  uint32_t set,clear; if(!o->have_valid){ set=o->want; clear=~o->want; } else { set=o->want&~o->have; clear=o->have&~o->want; }
  if(set||clear||!o->have_valid){ if(mdj_out_write(o,set,clear)==0||o->keyb_fd<0){ o->have=o->want; o->have_valid=1; o->dirty=0; } }
  else o->dirty=0;
}
/* the USB mux: the stick (MSD) or the rear PC socket (MIDI); takes effect with the next record */
static inline void mdj_out_usb(mdj_out_t*o,int which){ if(which!=o->usb){ o->usb=which; mdj_out_write(o,0,0); } }
/* bring-up: light exactly one LED bit, or none (bit -1); the mux field stays what it is */
static inline void mdj_out_probe_bit(mdj_out_t*o,int bit){ if(bit<0) mdj_out_write(o,0,0xffffffffu); else mdj_out_write(o,1u<<bit,~(1u<<bit)); o->have_valid=0; o->dirty=1; }

/* ---- the audio ioctls (values, not pointers) ---- */
/* the ONLY /dev/keyb ioctl path of the player besides mdj_jog_query_unit()'s unit type (docs/SAFETY.md C5): anything
 * but these four is refused here, before the driver sees it — the never-send list above can't be reached by a typo, a
 * computed number or a future caller */
static inline int mdj_out_ioctl_allowed(unsigned long cmd){
  return cmd==MDJ_IOCTL_DAC_FIX||cmd==MDJ_IOCTL_HP_POWER||cmd==MDJ_IOCTL_HP_HOLD_GND||cmd==MDJ_IOCTL_EXT_MUTE; }
__attribute__((noinline,unused)) static int mdj_out_ioctl(mdj_out_t*o,unsigned long cmd,unsigned long arg){
  if(!mdj_out_ioctl_allowed(cmd)){ errno=EPERM; return -1; }
  o->ioctls++; o->last_cmd=cmd; o->last_arg=arg;
  if(o->ioctl_fn) return o->ioctl_fn(o->keyb_fd,cmd,arg);
  if(o->keyb_fd<0){ return -1; }
  return ioctl(o->keyb_fd,cmd,arg); }
static inline int mdj_out_dac_fix(mdj_out_t*o){ return mdj_out_ioctl(o,MDJ_IOCTL_DAC_FIX,0ul); }
static inline int mdj_out_hp_power(mdj_out_t*o,int on){ return mdj_out_ioctl(o,MDJ_IOCTL_HP_POWER,on?1ul:0ul); }
static inline int mdj_out_hp_hold_gnd(mdj_out_t*o,int hold){ return mdj_out_ioctl(o,MDJ_IOCTL_HP_HOLD_GND,hold?1ul:0ul); }
/* 1 = muted (the driver's state at module load), 0 = outputs live */
static inline int mdj_out_ext_mute(mdj_out_t*o,int mute){ o->muted=mute?1:0; return mdj_out_ioctl(o,MDJ_IOCTL_EXT_MUTE,mute?1ul:0ul); }
/* a crash (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT) leaves the outputs live, and the next process may be the stock app,
 * whose settle signal (186 ms of full-scale DC) then reaches the line outputs unmuted: it never mutes at its start (AUD-7,
 * Addendum 58). The handler mutes through the wrapper above — stores and one ioctl, async-signal-safe — and the signal then
 * takes its default course (SA_RESETHAND, raised again): the crash itself is unchanged. SIGKILL cannot be caught.
 * The handler runs on an alternate signal stack (SA_ONSTACK), so a crash that is a stack overflow mutes too: the kernel
 * cannot push a signal frame onto a stack that has run out, and without a stack of its own that crash died unmuted
 * (Addendum 58 review F30). The installing thread (main) gets its stack here; every thread mdj_thread_start starts gets
 * its own (mdj_thread.h). */
static mdj_out_t*mdj_crash_out __attribute__((unused));
/* after the mute, and only after it, mdj_crash_flush when set (release A59, FINDINGS Addendum 82 §19: the player's app_au_crash, which
 * writes out its audio thread's lines not yet logged, with write(2) alone); never set, it is gone from the build */
static void(*mdj_crash_flush)(void) __attribute__((unused));
#define MDJ_CRASH_FLUSH_HOOK 1
static inline void mdj_crash_mute(int sig){ if(mdj_crash_out) mdj_out_ext_mute(mdj_crash_out,1); if(mdj_crash_flush) mdj_crash_flush(); raise(sig); }
static inline void mdj_out_crash_mute_install(mdj_out_t*o){
  static const int sigs[]={SIGSEGV,SIGBUS,SIGILL,SIGFPE,SIGABRT}; mdj_crash_out=o; (void)mdj_altstack_on();
  struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_handler=mdj_crash_mute; sa.sa_flags=SA_RESETHAND|SA_NODEFER|SA_ONSTACK; sigemptyset(&sa.sa_mask);
  for(unsigned i=0;i<sizeof sigs/sizeof *sigs;i++) sigaction(sigs[i],&sa,0); }

#include <stdlib.h>                                      /* strtol, for mdj_led_map_line */
/* MDJ_KEYMAP.txt: LED_NAME=bit (0..31, or -1 for none), the bit followed by a blank, '#' or the end of the line. mdj_keymap_load
 * hands over each line that starts LED_ (its BOM, leading blanks, the blanks around its '=' and an overlong tail already gone)
 * and logs a refusal with its line number, under the cap it keeps for the keys' lines. 1 applied, 0 an LED name the player does
 * not know (or not an LED line), -1 a value it does not read (Addendum 58 review F22: sscanf's %d took 'LED_SLIP=2x' as bit 2,
 * wrapped past INT_MAX, and a refused line went unsaid) */
static inline int mdj_led_map_line(const char*line){
  const char*eq=strchr(line,'='); int i=0; long b=-2; char*e;
  if(strncmp(line,"LED_",4)||!eq) return 0;
  while(i<LED__N&&(strncmp(line,mdj_led_names[i],(size_t)(eq-line))||mdj_led_names[i][eq-line])) i++;
  if(i==LED__N) return 0;
  const char*v=eq+1;
  if((*v>='0'&&*v<='9')||(*v=='-'&&v[1]>='0'&&v[1]<='9')){ errno=0; b=strtol(v,&e,10);
    if(errno||!(*e==0||*e==' '||*e=='\t'||*e=='\r'||*e=='\n'||*e=='#')) b=-2; }
  if(b<-1||b>31) return -1;
  mdj_led_bit[i]=(int8_t)b; mdj_led_named|=1u<<i; return 1; }
static inline void mdj_out_close(mdj_out_t*o){ if(o->keyb_fd>=0)close(o->keyb_fd); if(o->vfd_fd>=0)close(o->vfd_fd); }
#endif
