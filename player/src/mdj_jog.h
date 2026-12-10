/* mdj_jog.h — the JOG CENTER DISPLAY ("round VFD" in Gemini's code), driven through /dev/vfd.
 *
 * What the hardware really is (reversed from modexample.ko device2_write + cdmp_next cu.c/Control.c,
 * FINDINGS Addendum 26/28). The driver reads a strap register and reports the unit type through
 * ioctl(/dev/keyb, 0x4004FA00) (return value). The driver's own labels are internal codenames;
 * the marketing names follow from what the stock app does per type (bit 2 = no CD drive, bit 3 =
 * LED ring instead of the HT1621 glass, bit 4 = the small-platter family):
 *   0x01 "MDJ_1000_VFD" = MDJ-1000 (CD)   0x05 "MDJ_750_VFD" = MDJ-900   : HT1621 128-segment LCD
 *                                          glass in the platter hub, two 58-segment rings + icons
 *   0x09 "MDJ_1000_LED" = MDJ-1000 (CD)   0x0d "MDJ_750_LED" = MDJ-900   : 36-LED ring + 2 VINYL LEDs
 *   0x11 "MDJ_500"      = MDJ-600 (CD)    0x15 "MDJ_250"     = MDJ-500   : nothing in the hub, 4 pads;
 *                                          the driver ignores /dev/vfd writes on these
 *
 * Wire protocol (/dev/vfd):
 *   8 bytes = 4 x u16 LE {is_cmd, cmd, addr, nibble}: is_cmd!=0 -> HT1621 command (cmd>>1 is the
 *             datasheet byte; the driver's init = BIAS 1/3 4COM, SYS EN, TIMER DIS, LCD ON and it
 *             zeroes RAM on open), else WRITE RAM addr (0..31) = nibble (4 bits, COM0..3).
 *   4 bytes = {u16 led, u8 b2, u8 b3}: b3==0 -> clear the ring, light LED `led` (0..35; >35 = all
 *             off); b3!=0 -> b2 ? light : clear the two VINYL LEDs (driver ids 0x24, 0x25).
 * Segment map (from the stock tables at cdmp_next .data 0x2dcc58/0x2dcc67 and its bit rule):
 *   ring position p (0..57) -> nibble k=p/4, bit = k==14 ? 1-(p%4) : k odd ? 3-(p%4) : p%4,
 *   address = RING_A[k] = {0,3,4,7,8,11,12,15,16,19,20,23,24,27,28}   (stock "group 3": the
 *             rotating marker), RING_B[k] = {1,2,5,6,9,10,13,14,17,18,21,22,25,26,29} (stock
 *             "group 2": the cue marker). Icons: address 29 bit 3 = VINYL (stock sets it when the
 *             jog mode is 3), address 29 bit 2 = a second icon the stock toggles with the jog state
 *             (touch/slip — read it off the glass on the unit); 28.2, 28.3, 30.x, 31.x unused.
 *
 * What we show (CDJ-2000 jog display semantics): one revolution = 1.8 s of track (33 1/3 rpm), so
 *   ring A carries a 3-segment marker at angle = (position mod 1.8 s) (1 segment while paused),
 *   ring B carries a single segment at the CUE point's angle (the markers line up when the
 *   playhead is on the cue or an exact number of revolutions away — the back-cue aid), the
 *   VINYL icon follows jog mode, the second icon follows jog touch. Writes are shadowed so only
 *   nibbles/LEDs that changed go out (a rotating marker costs ~2 frames per step).
 * All integer; safe to call from the UI loop at 25 Hz. */
#ifndef MDJ_JOG_H
#define MDJ_JOG_H
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include "mdj_devguard.h"                 /* the vfd path may name any node: never an MTD or memory device (G4) */

#define MDJ_IOCTL_UNIT_TYPE 0x4004FA00u
enum { MDJ_UNIT_1000_VFD=0x01, MDJ_UNIT_750_VFD=0x05, MDJ_UNIT_1000_LED=0x09, MDJ_UNIT_750_LED=0x0d, MDJ_UNIT_500=0x11, MDJ_UNIT_250=0x15 };
enum { MDJ_JOG_NONE=0, MDJ_JOG_HT1621=1, MDJ_JOG_LEDRING=2 };
/* per-unit control-surface profile (from the unit type): hot cue pads on the panel, jog size, name */
/* every MDJ has FOUR hot cue buttons (HOT CUE 1-4; SHIFT+button deletes on the stock app): the MDJ-500/600 per Gemini's
 * spec, the MDJ-900 ("up to 4 hot cues per track") and the MDJ-1000 per their panels (FINDINGS Addendum 51). Before
 * Addendum 51 the 8-inch family was assumed to have eight. Cues E-H are reached through the player's hot cue bank
 * (a bare SHIFT tap flips A-D <-> E-H, mdj_player.c). An unknown unit type is treated as a 4-button panel too. */
static inline int mdj_unit_pads(int unit_type){ (void)unit_type; return 4; }
static inline const char* mdj_unit_name(int unit_type){   /* driver codename = marketing name */
  switch(unit_type){ case MDJ_UNIT_1000_VFD: return "MDJ_1000_VFD=MDJ-1000"; case MDJ_UNIT_750_VFD: return "MDJ_750_VFD=MDJ-900"; case MDJ_UNIT_1000_LED: return "MDJ_1000_LED=MDJ-1000";
                     case MDJ_UNIT_750_LED: return "MDJ_750_LED=MDJ-900"; case MDJ_UNIT_500: return "MDJ_500=MDJ-600"; case MDJ_UNIT_250: return "MDJ_250=MDJ-500"; default: return "unknown"; } }
static inline int mdj_unit_has_cd(int unit_type){ return unit_type==MDJ_UNIT_1000_VFD||unit_type==MDJ_UNIT_1000_LED||unit_type==MDJ_UNIT_500; }
#define MDJ_JOG_SEG 58          /* segments per ring (HT1621 glass) */
#define MDJ_JOG_LEDS 36         /* LEDs on the LED-ring variant */
#define MDJ_JOG_REV_MS 1800     /* one revolution of the display = 1.8 s of audio (33 1/3 rpm) */
#define MDJ_JOG_NOCUE 0xffffffffu

static const uint8_t MDJ_JOG_RING_A[15]={0,3,4,7,8,11,12,15,16,19,20,23,24,27,28};
static const uint8_t MDJ_JOG_RING_B[15]={1,2,5,6,9,10,13,14,17,18,21,22,25,26,29};
#define MDJ_JOG_ICON_ADDR 29
#define MDJ_JOG_ICON_VINYL 8    /* bit 3 */
#define MDJ_JOG_ICON_TOUCH 4    /* bit 2 — glyph to confirm on the unit */

/* ring position -> (address, bit) exactly as the stock firmware maps it */
static inline void mdj_jog_seg(int ring_b,int p,uint8_t*addr,uint8_t*bit){
  int k=p>>2,b=p&3; if(k==14) b=1-b; else if(k&1) b=3-b;
  *addr=(ring_b?MDJ_JOG_RING_B:MDJ_JOG_RING_A)[k]; *bit=(uint8_t)b;
}

typedef struct {
  int fd, kind, unit_type;
  uint8_t want[32], shadow[32];        /* HT1621 RAM image: desired / last written (0xff = unknown) */
  int led_want, led_shadow;            /* LED ring: lit LED index or -1 */
  int vinyl_want, vinyl_shadow;
  int writes, errors;                  /* statistics (tests, bring-up log) */
  /* last model inputs, to skip work when nothing moved */
  int last_a, last_b, last_w, last_icons;
} mdj_jog_t;

/* unit_type: pass the ioctl result (or -1 to query keyb_fd; -2 = "unknown, assume nothing"). */
static inline int mdj_jog_query_unit(int keyb_fd){ if(keyb_fd<0) return -1; int r=ioctl(keyb_fd,MDJ_IOCTL_UNIT_TYPE,0); return r<0?-1:r; }
static inline int mdj_jog_kind_for(int unit_type){
  switch(unit_type){ case MDJ_UNIT_1000_VFD: case MDJ_UNIT_750_VFD: return MDJ_JOG_HT1621;
                     case MDJ_UNIT_1000_LED: case MDJ_UNIT_750_LED: return MDJ_JOG_LEDRING; default: return MDJ_JOG_NONE; }
}
/* opens /dev/vfd itself — only for a program that does NOT also use mdj_out_open(): every cdmp_drv device is single-open
 * (a second open gets EBUSY, FINDINGS Addendum 42), so the player and mdj_output_test share mdj_out_t's vfd fd through
 * mdj_jog_attach() instead */
static inline int mdj_jog_open(mdj_jog_t*j,const char*vfd_path,int unit_type){
  memset(j,0,sizeof *j); j->fd=-1; j->unit_type=unit_type; j->kind=mdj_jog_kind_for(unit_type);
  memset(j->shadow,0xff,sizeof j->shadow); j->led_want=j->led_shadow=-1; j->vinyl_shadow=-1; j->last_a=j->last_b=j->last_w=j->last_icons=-1;
  if(j->kind==MDJ_JOG_NONE) return 0;
  j->fd=open(vfd_path?vfd_path:"/dev/vfd",O_WRONLY);
  if(mdj_fd_forbidden(j->fd,vfd_path?vfd_path:"/dev/vfd")){ close(j->fd); j->fd=-1; errno=EACCES; }
  return j->fd<0?-1:0;
}
/* attach to an already-open fd (tests, or sharing mdj_out_t's vfd fd) */
static inline void mdj_jog_attach(mdj_jog_t*j,int fd,int unit_type){ memset(j,0,sizeof *j); j->fd=fd; j->unit_type=unit_type; j->kind=mdj_jog_kind_for(unit_type); memset(j->shadow,0xff,sizeof j->shadow); j->led_want=j->led_shadow=-1; j->vinyl_shadow=-1; j->last_a=j->last_b=j->last_w=j->last_icons=-1; }
static inline void mdj_jog_close(mdj_jog_t*j){ if(j->fd>=0) close(j->fd); j->fd=-1; }

/* --- raw frames --- */
static inline int mdj_jog_write_nibble(mdj_jog_t*j,uint8_t addr,uint8_t nib){
  uint8_t f[8]={0,0,0,0,(uint8_t)addr,0,(uint8_t)(nib&15),0}; j->writes++;
  if(j->fd<0) return 0;
  if(write(j->fd,f,8)!=8){ j->errors++; return -1; }
  return 0;
}
static inline int mdj_jog_write_cmd(mdj_jog_t*j,uint8_t cmd7){
  uint8_t f[8]={1,0,cmd7,0,0,0,0,0}; j->writes++; if(j->fd<0) return 0;
  if(write(j->fd,f,8)!=8){ j->errors++; return -1; }
  return 0;
}
static inline int mdj_jog_write_led(mdj_jog_t*j,int led){                         /* led<0 = all off */
  uint8_t f[4]={(uint8_t)(led<0?0xff:led),(uint8_t)(led<0?0xff:led>>8),0,0}; j->writes++;
  if(j->fd<0) return 0;
  if(write(j->fd,f,4)!=4){ j->errors++; return -1; }
  return 0;
}
static inline int mdj_jog_write_vinyl(mdj_jog_t*j,int on){
  uint8_t f[4]={0,0,(uint8_t)(on?1:0),1}; j->writes++; if(j->fd<0) return 0;
  if(write(j->fd,f,4)!=4){ j->errors++; return -1; }
  return 0;
}

/* --- model --- */
static inline void mdj_jog_set(mdj_jog_t*j,int ring_b,int p,int on){
  uint8_t a,b; p%=MDJ_JOG_SEG; if(p<0) p+=MDJ_JOG_SEG; mdj_jog_seg(ring_b,p,&a,&b);
  if(on) j->want[a]|=(uint8_t)(1u<<b); else j->want[a]&=(uint8_t)~(1u<<b);
}
static inline void mdj_jog_clear(mdj_jog_t*j){ memset(j->want,0,sizeof j->want); j->led_want=-1; }
/* angle of a track position in display units (0..n-1): one revolution per 1.8 s */
static inline int mdj_jog_angle(uint32_t pos_frames,uint32_t rate_hz,int n){
  uint32_t rev=rate_hz*9u/5u; if(!rev) return 0; uint32_t r=pos_frames%rev;
  return (int)(((uint64_t)r*(uint32_t)n)/rev);
}
/* flush: write only what changed */
static inline int mdj_jog_flush(mdj_jog_t*j){
  int err=0;
  if(j->kind==MDJ_JOG_HT1621){
    for(int a=0;a<32;a++) if(j->want[a]!=j->shadow[a]){ if(mdj_jog_write_nibble(j,(uint8_t)a,j->want[a])==0) j->shadow[a]=j->want[a]; else err=-1; }
  } else if(j->kind==MDJ_JOG_LEDRING){
    if(j->led_want!=j->led_shadow){ if(mdj_jog_write_led(j,j->led_want)==0) j->led_shadow=j->led_want; else err=-1; }
    if(j->vinyl_want!=j->vinyl_shadow){ if(mdj_jog_write_vinyl(j,j->vinyl_want)==0) j->vinyl_shadow=j->vinyl_want; else err=-1; }
  }
  return err;
}
/* The whole thing in one call. pos/cue in frames at rate_hz; cue==MDJ_JOG_NOCUE hides the cue marker. */
static inline int mdj_jog_update(mdj_jog_t*j,uint32_t pos,uint32_t rate_hz,uint32_t cue,int playing,int vinyl,int touched){
  if(j->kind==MDJ_JOG_NONE) return 0;
  int n=j->kind==MDJ_JOG_HT1621?MDJ_JOG_SEG:MDJ_JOG_LEDS;
  int a=mdj_jog_angle(pos,rate_hz,n), b=cue==MDJ_JOG_NOCUE?-1:mdj_jog_angle(cue,rate_hz,n), w=playing?3:1;
  int icons=(vinyl?MDJ_JOG_ICON_VINYL:0)|(touched?MDJ_JOG_ICON_TOUCH:0);
  if(a==j->last_a&&b==j->last_b&&w==j->last_w&&icons==j->last_icons) return 0;
  j->last_a=a; j->last_b=b; j->last_w=w; j->last_icons=icons;
  if(j->kind==MDJ_JOG_HT1621){
    memset(j->want,0,sizeof j->want);
    mdj_jog_set(j,0,a,1); if(w==3){ mdj_jog_set(j,0,a-1,1); mdj_jog_set(j,0,a+1,1); }
    if(b>=0) mdj_jog_set(j,1,b,1);
    j->want[MDJ_JOG_ICON_ADDR]=(uint8_t)((j->want[MDJ_JOG_ICON_ADDR]&3)|icons);
  } else { j->led_want=a; j->vinyl_want=vinyl?1:0; }   /* the LED ring has one dot: the platter marker */
  return mdj_jog_flush(j);
}
/* bring-up: light one ring segment / LED (ring_b for the inner ring); -1 = clear */
static inline int mdj_jog_probe(mdj_jog_t*j,int ring_b,int p){
  if(j->kind==MDJ_JOG_HT1621){ memset(j->want,0,sizeof j->want); if(p>=0) mdj_jog_set(j,ring_b,p,1); }
  else if(j->kind==MDJ_JOG_LEDRING) j->led_want=p<0?-1:p%MDJ_JOG_LEDS; else return 0;
  j->last_a=-1; return mdj_jog_flush(j);
}
#endif
