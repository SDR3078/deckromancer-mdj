/* mdj_keymap.h — logical controls -> the buttons of the 43-byte /dev/keyb record (mdj_input.h).
 * The buttons are three resistor ladders (HARDWARE-ABI, Addendum 57): keys[b] is 0xFFFFFFFF while no button of bank b is down
 * and (b<<16)|adc while one is, adc the ladder's reading (the driver reports it once two samples agree within 49 counts, and
 * latches it 30 ms); one button per bank at a time. A key here is a bank, an ADC centre and a window: down while its bank's
 * word carries that bank and |adc - centre| < window (Addendum 58; a word:bit map before it read every mapped key as held
 * at idle, and a press released and pressed others). That is the stock app's test, |centre - adc| < 40 + extra (cdmp_next
 * FUN_0005d50c; the player had <=, one count wider: review F39): the window is 40 by default, the stock app's at every
 * position the defaults name (extra is 0 there; it is 30, a window of 70, only at bank 0 2595 and bank 1 2845).
 * The defaults: on every unit the stock app's own ladder tables (cdmp_next .data: FINDINGS Addendum 58) for the keys its
 * handlers name, the four hot cue buttons, VINYL, MASTER TEMPO and SLIP, and LOOP IN, LOOP OUT and RELOOP on the MDJ-900/1000
 * (unit types 0x01/0x05/0x09/0x0d: mdj_keymap_unit). On the MDJ-900 (0x0d, measured on the first unit, and 0x05, assumed the
 * same panel: mdj_900) every ladder button the panel has, plain and with SHIFT, from the measured table (HARDWARE-ABI,
 * FINDINGS Addendum 60 §4). Elsewhere the others are found on the unit with mdj_input_test (BRINGUP §6a). `MDJ_KEYMAP.txt` in
 * the stick root names a key's position, one per line:
 *     NAME=Bbank:centre[:window]      e.g.  PLAY=B2:2   CUE=B0:8   HOT1=B0:1835:40      NAME=- leaves a key unmapped
 *     NAME=SHIFT+Bbank:centre[:window]     the key is that button pressed while SHIFT is held, e.g. SYNC=SHIFT+B0:278
 * (bank 0-2, centre 0-65535, window 1-65535, 40 when left out; SHIFT+ in capitals, nothing else before the B). A key the file
 * names, at a position or with `-`, keeps what the file says: the unit type's defaults fill only the keys it does not name,
 * whichever comes first (the device reads the file before it knows the unit type: review F6). All of it UNVERIFIED until a
 * unit confirms it. A line in the old NAME=word:bit form cannot describe a ladder: it is ignored, and counted (*old).
 * The SHIFT layer (layer[]): which keys a press gives is decided when the button goes down, with SHIFT as it is then (the
 * player latches it: SHIFT pressed or let go while the button is held changes nothing). Without SHIFT the plain keys. With
 * SHIFT a shifted key holding the reading; failing one, the plain key, with SHIFT as its modifier as before (SHIFT+HOT CUE
 * deletes the cue) — but not on a button the MDJ-900's panel prints a SHIFT label on (mdj_900_shl): there SHIFT gives the
 * shifted key or nothing, whether the defaults or the file put the plain key there (SHIFT+TRACK SEARCH forward, SHIFT+BACK,
 * SHIFT+PITCH BEND + and SHIFT+BPM TAP have no function yet). A plain and a shifted key on one button are not an overlap
 * (mdj_keymap_overlaps judges each layer by itself).
 * Pitch fader calibration: the driver reports the fader as a signed value -400..+400 (its own
 * centre band around a fixed ADC centre, FINDINGS Addendum 32), so a unit whose detent is off that
 * centre reads e.g. +7 at rest: PITCH=min:centre:max with the three values read with
 * mdj_input_test at the ends and in the detent (default -400:0:400; negative values allowed).
 * JOG=ticks_per_revolution: by default MDJ_JOG_900 on the MDJ-900 (0x05/0x0d; see there), 1024 on the MDJ-1000 (0x01/0x09),
 * where the driver unwraps the jog's SSP1 sensor modulo 1024, one sensor turn (HARDWARE-ABI), and 2048, Addendum 57's default,
 * elsewhere: the MDJ-500/600 count HW_TIMROT_ROTCOUNT, and nothing here knows its counts per turn (review F38). The counts per
 * platter turn are measured on the unit (BRINGUP §6a step 4; the MDJ-1000's and the MDJ-500/600's UNVERIFIED).
 * ROTATE=0|180: the screen's way round, over the unit type's default (mdj_fb.h's mdj_fb_unit_rot: turned on the MDJ-900, whose
 * panel scans the frame upside down, FINDINGS Addendum 60); any other value is not read, logged and ignored like the others.
 * BROWSE_DIR=1|-1 and JOG_DIR=1|-1: the BROWSE knob's and the jog's way round, 1 as the driver reports the turn, -1 reversed. By
 * default 1, but BROWSE_DIR -1 on the MDJ-900 (0x0d measured, 0x05 assumed the same panel: the knob counts negative turned right,
 * FINDINGS Addendum 61 §5, and turned right it must move DOWN the list, as on CDJs); the file's line holds in either order.
 * The file as people write it on a PC (review F22): a UTF-8 BOM is skipped; LF, CRLF or a lone CR ends a line; tabs are
 * blanks, and blanks around the '=' are allowed (NAME = value); a value ends at a blank, '#' or the end of the line, and the
 * rest of the line is a comment; numbers are decimal and range-checked; a line longer than 127 characters is cut back to its
 * last blank or '#', the rest of it discarded, and logged; blank lines and lines starting with '#' are comments; LED_NAME=bit
 * lines are the LED map's (mdj_output.h). Every other line the player cannot use, a name it does not know and an LED line
 * included, is logged with its line number ("keymap: MDJ_KEYMAP.txt line N ignored (...)"), the first 20 of them and then
 * a count (the log is RAM on the unit); the first 1000 lines are read. */
#ifndef MDJ_KEYMAP_H
#define MDJ_KEYMAP_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "mdj_input.h"

enum { K_PLAY, K_CUE, K_HOT1, K_HOT2, K_HOT3, K_HOT4, K_HOT5, K_HOT6, K_HOT7, K_HOT8,
       K_LOOP_IN, K_LOOP_OUT, K_RELOOP, K_LOOP_HALF, K_LOOP_DOUBLE, K_AUTOLOOP,
       K_CALL_PREV, K_CALL_NEXT, K_SLIP, K_QUANTIZE, K_MASTER_TEMPO, K_VINYL,
       K_BROWSE_PUSH, K_BACK, K_MENU, K_ZOOM, K_TIME_MODE, K_TEMPO_RANGE, K_SYNC, K_DIR_REVERSE,
       K_BEAT_LOOP, K_LOOP_SIZE_DOWN, K_LOOP_SIZE_UP, K_BEAT_JUMP_BACK, K_BEAT_JUMP_FWD, K_SORT, K_MEMORY, K_DELETE,
       K_MASTER, K_KEY_SYNC, K_KEY_UP, K_KEY_DOWN,   /* Addendum 53: MASTER (also SHIFT+SYNC), KEY SYNC (also SHIFT+MASTER TEMPO), KEY SHIFT -/+ (also SHIFT+LOOP SIZE -/+) */
       K_SEARCH_BACK, K_SEARCH_FWD, K_TRACK_SEARCH_BACK, K_TRACK_SEARCH_FWD, K_PITCH_BEND_DOWN, K_PITCH_BEND_UP,   /* the MDJ-900's buttons (mdj_900) */
       K_AUTO_LOOP_2, K_AUTO_LOOP_4, K_AUTO_LOOP_8, K_AUTO_LOOP_16, K_AUTO_LOOP_1_8, K_AUTO_LOOP_1_4, K_AUTO_LOOP_1_2, K_AUTO_LOOP_1, K_LOOP_ROLL,
       K_WAVE, K_AUTO_CUE, K__N };
static const char*const mdj_key_names[K__N]={"PLAY","CUE","HOT1","HOT2","HOT3","HOT4","HOT5","HOT6","HOT7","HOT8",
  "LOOP_IN","LOOP_OUT","RELOOP","LOOP_HALF","LOOP_DOUBLE","AUTOLOOP","CALL_PREV","CALL_NEXT","SLIP","QUANTIZE","MASTER_TEMPO","VINYL",
  "BROWSE_PUSH","BACK","MENU","ZOOM","TIME_MODE","TEMPO_RANGE","SYNC","DIR_REVERSE",
  "BEAT_LOOP","LOOP_SIZE_DOWN","LOOP_SIZE_UP","BEAT_JUMP_BACK","BEAT_JUMP_FWD","SORT","MEMORY","DELETE","MASTER","KEY_SYNC","KEY_UP","KEY_DOWN",
  "SEARCH_BACK","SEARCH_FWD","TRACK_SEARCH_BACK","TRACK_SEARCH_FWD","PITCH_BEND_DOWN","PITCH_BEND_UP",
  "AUTO_LOOP_2","AUTO_LOOP_4","AUTO_LOOP_8","AUTO_LOOP_16","AUTO_LOOP_1_8","AUTO_LOOP_1_4","AUTO_LOOP_1_2","AUTO_LOOP_1","LOOP_ROLL","WAVE","AUTO_CUE"};
typedef struct { int8_t bank[K__N]; uint16_t centre[K__N], win[K__N]; uint8_t named[K__N], layer[K__N]; int pitch_min, pitch_mid, pitch_max; int jog_ticks; uint8_t jog_named, loaded, panel, browse_named; int16_t rotate; int8_t browse_dir, jog_dir; } mdj_keymap_t;
  /* bank -1 = unmapped; named[key] / jog_named / browse_named: MDJ_KEYMAP.txt named it (a position or -, JOG=, BROWSE_DIR=), so the unit's defaults leave it;
   * layer[key]: 0 plain, 1 shifted (SHIFT+the button); panel: the MDJ-900's, whose buttons with a SHIFT label take SHIFT
   * for their shifted key only (mdj_900_shl);
   * loaded: a file was read onto the map (mdj_keymap_load), and only then can two keys overlap (mdj_keymap_unit);
   * rotate: ROTATE= (0 or 180), -1 while the file has not named it (the unit type decides: mdj_fb_unit_rot);
   * browse_dir, jog_dir: BROWSE_DIR=, JOG_DIR= (1 as reported, -1 reversed) */
#define MDJ_LADDER_WIN 40                 /* the stock app's window: |adc - centre| < 40 (+ its extra, 0 at every default position) */
#define MDJ_LADDER_NONE 0xFFFFFFFFu       /* a bank's word with no button down */
__attribute__((noinline,unused)) static void mdj_key_set(mdj_keymap_t*k,int key,int bank,int centre,int win){ k->bank[key]=(int8_t)bank; k->centre[key]=(uint16_t)centre; k->win[key]=(uint16_t)win; k->layer[key]=0; }

static inline void mdj_keymap_default(mdj_keymap_t*k){
  for(int i=0;i<K__N;i++){ mdj_key_set(k,i,-1,0,MDJ_LADDER_WIN); k->named[i]=0; }
  k->browse_dir=1; k->jog_dir=1; k->panel=0; k->browse_named=0;
  k->pitch_min=-400; k->pitch_mid=0; k->pitch_max=400; k->jog_ticks=2048; k->jog_named=0; k->loaded=0; k->rotate=-1;   /* the driver reports the fader already normalised to -400..+400 (Addendum 32); PITCH= in MDJ_KEYMAP.txt overrides.
                                                                                               * The jog: Addendum 57's 2048 until the unit type says SSP1 (mdj_keymap_unit) */
  /* the stock tables' positions for the keys its handlers name, the same on every unit type (bank 0: hot cue 1-4 at 1835/1585/
   * 1315/1065, VINYL 2095, MASTER TEMPO 2345; bank 2: SLIP 2595); everything else unmapped until MDJ_KEYMAP.txt names it */
  mdj_key_set(k,K_HOT1,0,1835,MDJ_LADDER_WIN); mdj_key_set(k,K_HOT2,0,1585,MDJ_LADDER_WIN); mdj_key_set(k,K_HOT3,0,1315,MDJ_LADDER_WIN); mdj_key_set(k,K_HOT4,0,1065,MDJ_LADDER_WIN);
  mdj_key_set(k,K_VINYL,0,2095,MDJ_LADDER_WIN); mdj_key_set(k,K_MASTER_TEMPO,0,2345,MDJ_LADDER_WIN); mdj_key_set(k,K_SLIP,2,2595,MDJ_LADDER_WIN);
}
/* two mapped keys of one bank that one reading presses both. A key is down while |adc - centre| < win (mdj_key_in) and adc is an
 * integer, so some reading presses both exactly when |centre1 - centre2| <= win1 + win2 - 2 (the seventh review's input-2: this
 * took < win1 + win2, and logged two keys 79 apart with windows of 40, which no reading presses both). One physical button then
 * presses both. A robustness notice (the sixth review's input-4): the decode is unchanged, only logged, one line a pair in the
 * player's key order, the first 20, then a count (the log is RAM on the unit). The pairs judged are those with a key in judge
 * (bit n: key n): mdj_keymap_load judges every pair, mdj_keymap_unit the pairs of the keys it fills in, which on the device
 * come after the file (input-2: they were judged only at a later mount). Out of line: the player calls it from both (the
 * add-on's room). Each layer by itself: a plain and a shifted key on one button are the SHIFT layer, not an overlap; two shifted
 * keys one reading presses both are */
_Static_assert(K__N<=64,"a key's bit in mdj_keymap_overlaps' judge");
__attribute__((noinline,unused)) static void mdj_keymap_overlaps(const mdj_keymap_t*k,uint64_t judge){ int ov=0;
  for(int i=0;i<K__N;i++){ if(k->bank[i]<0) continue;
    for(int j=i+1;j<K__N;j++){ if(k->bank[j]!=k->bank[i]||k->layer[i]!=k->layer[j]||!(((judge>>i)|(judge>>j))&1)) continue;
      int d=(int)k->centre[i]-(int)k->centre[j]; if(d<0) d=-d;
      if(d<=(int)k->win[i]+(int)k->win[j]-2&&++ov<=20)
        fprintf(stderr,"keymap: %s and %s overlap at bank %d (%u, %u): one button presses both\n",
                mdj_key_names[i],mdj_key_names[j],(int)k->bank[i],(unsigned)k->centre[i],(unsigned)k->centre[j]); } }
  if(ov>20) fprintf(stderr,"keymap: %d more overlapping pair(s), not logged\n",ov-20); }
/* the unit type's own defaults once it is known (mdj_jog_query_unit): on the MDJ-900/1000 tables bank 2 holds LOOP IN 805, LOOP OUT
 * 1065 and RELOOP 1315 (the MDJ-500/600 tables put other buttons there), and the jog is the SSP1 sensor: 1024 a turn of the sensor
 * on the MDJ-1000 (a platter turn not measured), MDJ_JOG_900 a platter turn on the MDJ-900 (measured), which also gets the BROWSE knob
 * turned the other way (BROWSE_DIR -1). Keys, a JOG= and a BROWSE_DIR= MDJ_KEYMAP.txt named are left as it says, before or after
 * this (review F6: the device loads the file first, and a
 * NAME=- the file had read was filled in again here). The keys it fills in are judged against the map, as the load judges the
 * file (mdj_keymap_overlaps: on the device the file came first; the seventh review's input-2), once a file was read onto it:
 * the defaults alone overlap nowhere, on any unit type (ladder_test [6]), and the calibration tool, which reads no file, then
 * carries no copy of the check (k->loaded is taken before the stores below, so the compiler can drop it there: the add-on's room).
 * On the MDJ-900 (0x05, 0x0d) the rest of its panel follows (mdj_900, mdj_900_shl); the other unit types keep the defaults above. */
/* the MDJ-900's panel: its 30 ladder buttons as measured on the first unit (unit type 0x0d, one press each: HARDWARE-ABI's table,
 * FINDINGS Addendum 60 §4; 0x05 assumed the same panel), the plain function of each and the one its SHIFT label names. Each centre
 * is its button's measured readings' middle, and the window the stock app's 40, 70 at the two PITCH BEND buttons (the stock app's
 * window there, its extra 30): every measured reading inside, no two buttons of a bank within reach of one reading. HOT1-4, VINYL,
 * KEYLOCK (MASTER_TEMPO), SLIP and LOOP IN/OUT and RELOOP keep the stock tables' positions above, which hold their readings.
 * The shifted keys sit on their button's plain position. No function yet, no key: SETTINGS (the player has no settings menu),
 * SOURCE SELECT USB, MIDI, LINK and BPM TAP; the SHIFT labels TEXT (TRACK SEARCH forward), SEARCH WINDOW (BACK), BPM MODE
 * (PITCH BEND +) and LOCK (BPM TAP). One entry: key, bank | 4 for a shifted key | 8 for the window of 70, centre */
static const struct { uint8_t key, bl; uint16_t centre; } mdj_900[]={
  {K_CUE,0,8},{K_SEARCH_BACK,0,278},{K_SYNC,4,278},{K_TRACK_SEARCH_BACK,0,545},{K_TIME_MODE,4,545},{K_DIR_REVERSE,0,820},{K_WAVE,4,820},
  {K_QUANTIZE,4,2095},{K_AUTO_CUE,4,2345},{K_PITCH_BEND_DOWN,8,2587},{K_TEMPO_RANGE,12,2587},
  {K_BROWSE_PUSH,1,531},{K_BACK,1,1308},{K_PITCH_BEND_UP,9,2834},
  {K_PLAY,2,2},{K_SEARCH_FWD,2,279},{K_MASTER,6,279},{K_TRACK_SEARCH_FWD,2,537},{K_LOOP_HALF,6,805},{K_LOOP_DOUBLE,6,1065},{K_LOOP_ROLL,6,1315},
  {K_AUTO_LOOP_2,2,1584},{K_AUTO_LOOP_1_8,6,1584},{K_AUTO_LOOP_4,2,1837},{K_AUTO_LOOP_1_4,6,1837},
  {K_AUTO_LOOP_8,2,2091},{K_AUTO_LOOP_1_2,6,2091},{K_AUTO_LOOP_16,2,2339},{K_AUTO_LOOP_1,6,2339} };
/* the MDJ-900's buttons with a SHIFT label (18): SEARCH, TRACK SEARCH, REV, VINYL, KEYLOCK, PITCH BEND -, BACK, BPM TAP, PITCH BEND +, LOOP
 * IN, LOOP OUT, RELOOP and the four AUTO LOOP buttons; bank << 14 | 8192 for the window of 70 | centre (the window 40 else) */
static const uint16_t mdj_900_shl[18]={278,545,820,2095,2345,8192|2587, 1<<14|1308,1<<14|2587,1<<14|8192|2834,
  2<<14|279,2<<14|537,2<<14|805,2<<14|1065,2<<14|1315,2<<14|1584,2<<14|1837,2<<14|2091,2<<14|2339};
/* the MDJ-900's jog, counts per platter turn: 3840, the stock app's own figure (read in cdmp_next, test player C: its jog pitch-bend
 * handler scales an MDJ-500/600's counts by 3840/140, 140 being one turn of their encoder, and takes the MDJ-900/1000's as they come:
 * so one platter turn of these is 3840 counts — the reading of the code is ours), 1024 x 3.75, the SSP1 sensor's 1024 a turn of the
 * sensor geared 3.75 turns a platter turn. The first unit (0x0d) measured +3,822 for one full clockwise turn by hand, within 0.5 %
 * (FINDINGS Addendum 61 §5; two rougher turns about +3,913 and -3,997). The player assumed 1024 before and scratched and nudged 3.75
 * times too far. 0x05 is assumed the same. JOG= in MDJ_KEYMAP.txt overrides it */
#define MDJ_JOG_900 3840
static inline void mdj_keymap_unit(mdj_keymap_t*k,int unit_type){
  if(unit_type!=0x01&&unit_type!=0x05&&unit_type!=0x09&&unit_type!=0x0d) return;
  static const uint16_t loop_at[3]={805,1065,1315};                                          /* K_LOOP_IN, K_LOOP_OUT, K_RELOOP */
  int judge=k->loaded, m900=unit_type==0x05||unit_type==0x0d; uint64_t fill=0;
  for(int i=0;i<3;i++) if(!k->named[K_LOOP_IN+i]){ mdj_key_set(k,K_LOOP_IN+i,2,loop_at[i],MDJ_LADDER_WIN); fill|=(uint64_t)1<<(K_LOOP_IN+i); }
  if(!k->jog_named) k->jog_ticks=m900?MDJ_JOG_900:1024;
  if(m900){ k->panel=1;                                                                       /* the MDJ-900's panel (mdj_900, mdj_900_shl) */
    if(!k->browse_named) k->browse_dir=-1;                                                    /* turned right (counting negative) is DOWN the list */
    for(unsigned i=0;i<sizeof mdj_900/sizeof *mdj_900;i++){ int key=mdj_900[i].key, bl=mdj_900[i].bl; if(k->named[key]) continue;
      mdj_key_set(k,key,bl&3,mdj_900[i].centre,bl&8?70:MDJ_LADDER_WIN); k->layer[key]=(uint8_t)(bl>>2&1); fill|=(uint64_t)1<<key; } }
  if(judge&&fill) mdj_keymap_overlaps(k,fill);
}
/* ---- MDJ_KEYMAP.txt, line by line (review F22: it is written by hand on a PC) ---- */
/* where a value may end: a blank, '#' or the end of the line ('HOT1=B0:0x72b' read centre 0 before) */
static inline int mdj_km_end(int c){ return c==0||c==' '||c=='\t'||c=='\r'||c=='\n'||c=='#'; }
/* a decimal number in lo..hi at *p (a sign only where lo < 0), *p moved past it; 0 when there is none or it is out of range
 * (strtol and errno: sscanf's %d wrapped 'SYNC=B0:4294969131' to centre 1835, and is undefined past INT_MAX) */
__attribute__((noinline,unused)) static int mdj_km_num(const char**p,long lo,long hi,long*v){
  const char*s=*p+(lo<0&&(**p=='-'||**p=='+')); if(*s<'0'||*s>'9') return 0;
  char*e; errno=0; long x=strtol(*p,&e,10); if(errno||x<lo||x>hi) return 0;
  *v=x; *p=e; return 1; }
/* one line, its leading blanks and the blanks around its '=' gone: 1 applied, 0 not a name the player knows, -1 a value it
 * does not read, -2 the old NAME=word:bit form (counted in *old) */
static inline int mdj_keymap_line(mdj_keymap_t*k,const char*s,int*old){
  long a=0,b=0,c=MDJ_LADDER_WIN; int ok;
  if(!strncmp(s,"PITCH=",6)){ s+=6;
    ok=mdj_km_num(&s,-65535,65535,&a)&&*s++==':'&&mdj_km_num(&s,-65535,65535,&b)&&*s++==':'&&mdj_km_num(&s,-65535,65535,&c)&&mdj_km_end(*s)&&a<b&&b<c;
    if(ok){ k->pitch_min=(int)a; k->pitch_mid=(int)b; k->pitch_max=(int)c; } return ok?1:-1; }
  if(!strncmp(s,"JOG=",4)){ s+=4; ok=mdj_km_num(&s,100,100000,&a)&&mdj_km_end(*s); if(ok){ k->jog_ticks=(int)a; k->jog_named=1; } return ok?1:-1; }
  if(!strncmp(s,"ROTATE=",7)){ s+=7; ok=mdj_km_num(&s,0,180,&a)&&mdj_km_end(*s)&&(a==0||a==180); if(ok) k->rotate=(int16_t)a; return ok?1:-1; }
  { int j=!strncmp(s,"JOG_DIR=",8); if(j||!strncmp(s,"BROWSE_DIR=",11)){ s+=j?8:11;                  /* BROWSE_DIR=, JOG_DIR=: 1 or -1 */
      ok=mdj_km_num(&s,-1,1,&a)&&mdj_km_end(*s)&&a; if(ok){ *(j?&k->jog_dir:&k->browse_dir)=(int8_t)a; k->browse_named|=!j; } return ok?1:-1; } }
  const char*eq=strchr(s,'='); int key=0;
  if(!eq) return 0;
  while(key<K__N&&(strncmp(s,mdj_key_names[key],(size_t)(eq-s))||mdj_key_names[key][eq-s])) key++;
  if(key==K__N) return 0;
  const char*v=eq+1;
  if(v[0]=='-'&&mdj_km_end(v[1])){ mdj_key_set(k,key,-1,0,MDJ_LADDER_WIN); k->named[key]=1; return 1; }       /* NAME=- (then a blank, '#', or nothing) */
  int sh=!strncmp(v,"SHIFT+",6); v+=sh*6;                                                                       /* NAME=SHIFT+Bbank:centre[:window] */
  if(*v=='B'||*v=='b'){ v++;
    ok=mdj_km_num(&v,0,2,&a)&&*v++==':'&&mdj_km_num(&v,0,65535,&b);
    if(ok&&*v==':'){ v++; ok=mdj_km_num(&v,1,65535,&c); }
    if(ok&&mdj_km_end(*v)){ mdj_key_set(k,key,(int)a,(int)b,(int)c); k->layer[key]=(uint8_t)sh; k->named[key]=1; return 1; }
    return -1; }
  if(sh) return -1;
  while(*v>='0'&&*v<='9') v++;
  if(v>eq+1&&*v==':'){ if(old) (*old)++; return -2; }
  return -1; }
/* returns the overrides applied; *old (if given) counts the lines in the old NAME=word:bit form; led (if given) is handed each line
 * that starts LED_ (mdj_led_map_line, mdj_output.h: 1 applied, 0 an LED it does not know, -1 a value it does not read) and its
 * refusals are logged here, under the same cap as the keys' (review F22: the LED map logged its own, past the cap); without it
 * LED_ lines are passed over (the calibration tool). The overlong-line notices have a cap of their own: an applied line is not
 * counted as ignored, and does not use up the refusals' 20 */
static inline int mdj_keymap_load(mdj_keymap_t*k,const char*path,int*old,int(*led)(const char*line)){
  if(old){ *old=0; }
  FILE*f=fopen(path,"r"); if(!f) return 0;
  { int c0=getc(f), c1=getc(f);                                       /* UTF-16 (Notepad's "Unicode"): its NULs end every line at once */
    if((c0==0xFF&&c1==0xFE)||(c0==0xFE&&c1==0xFF)){ fprintf(stderr,"keymap: MDJ_KEYMAP.txt is UTF-16 (Notepad's \"Unicode\"): save it as UTF-8 or ANSI; nothing in it is read\n"); fclose(f); return 0; }
    rewind(f); }
  static const char*const why[3]={"not a key the player knows","a value the player does not read","the old NAME=word:bit form"};
  char line[128]; int n=0, bad=0, cuts=0;
  for(int ln=1;;ln++){ int L=0,c,cut=0;
    while((c=getc(f))!=EOF&&c!='\n'&&c!='\r'){ if(L<(int)sizeof line-1) line[L++]=(char)c; else cut=1; }   /* one line; past 127 characters the rest of it is discarded */
    if(c=='\r'){ int d=getc(f); if(d!='\n'&&d!=EOF) ungetc(d,f); }                                  /* CRLF, or a lone CR (an old Mac editor's: it read as one line) */
    if(c==EOF&&!L&&!cut) break;
    if(ln>1000){ fprintf(stderr,"keymap: MDJ_KEYMAP.txt has more than 1000 lines: the rest is not read\n"); break; }
    line[L]=0; char*s=line+(ln==1&&L>=3&&!memcmp(line,"\xEF\xBB\xBF",3)?3:0);                      /* a UTF-8 BOM (Notepad): it hid line 1 */
    if(cut){ char*q=s+strlen(s); while(q>s&&q[-1]!=' '&&q[-1]!='\t'&&q[-1]!='#') q--; *(q>s?q-1:s)=0;   /* back to its last blank or '#': no value is cut short */
      if(++cuts<=20) fprintf(stderr,"keymap: MDJ_KEYMAP.txt line %d is longer than %d characters: the rest of it is ignored\n",ln,(int)sizeof line-1); }
    while(*s==' '||*s=='\t') s++;
    if(*s==0||*s=='#') continue;                                                                     /* blank lines and comments */
    char*e=strchr(s,'=');                                                                            /* NAME = value: the blanks around the '=' go */
    if(e){ char*a=e,*b=e+1; while(a>s&&(a[-1]==' '||a[-1]=='\t')) a--; while(*b==' '||*b=='\t') b++; *a++='='; memmove(a,b,strlen(b)+1); }
    int isled=!strncmp(s,"LED_",4); if(isled&&!led) continue;                                       /* the LED map's own lines (mdj_output.h) */
    int r=isled?led(s):mdj_keymap_line(k,s,old); if(r==1){ n++; continue; }
    if(++bad<=20) fprintf(stderr,"keymap: MDJ_KEYMAP.txt line %d ignored (%s): %.60s\n",ln,why[-r],s); }
  if(bad>20) fprintf(stderr,"keymap: MDJ_KEYMAP.txt: %d more line(s) ignored, not logged\n",bad-20);
  if(cuts>20) fprintf(stderr,"keymap: MDJ_KEYMAP.txt: %d more line(s) longer than %d characters, not logged\n",cuts-20,(int)sizeof line-1);
  /* the map after the file, every pair (mdj_keymap_overlaps): the file against itself and the defaults loaded before it. On
   * the device the unit type's own defaults are filled in after this (review F6), and mdj_keymap_unit judges those (k->loaded) */
  mdj_keymap_overlaps(k,~(uint64_t)0); k->loaded=1;
  fclose(f); return n;
}
/* the stock app's test, |centre - adc| < window (cdmp_next FUN_0005d50c; review F39) — the input decode and the calibration label alike */
static inline int mdj_key_in(const mdj_keymap_t*k,int key,int bank,int adc){ int d=adc-(int)k->centre[key]; return k->bank[key]==bank&&(d<0?-d:d)<(int)k->win[key]; }
/* the key's button is down in this record, SHIFT aside: its bank's word, in its window */
static inline int mdj_key_pos(const mdj_keymap_t*k,const mdj_input_t*in,int key){
  int b=k->bank[key]; if(b<0) return 0; uint32_t w=in->keys[b]; if(w==MDJ_LADDER_NONE||(w>>16)!=(uint32_t)b) return 0;   /* idle, or not a word of this bank */
  return mdj_key_in(k,key,b,(int)(w&0xffffu)); }
/* the key a press with this record's SHIFT gives (the SHIFT layer, layer[]): a shifted key only with SHIFT; with SHIFT a plain key
 * only when no shifted key holds the reading and, on the MDJ-900, its button has no SHIFT label (mdj_900_shl). The player takes it
 * when the button goes down */
static inline int mdj_key_down(const mdj_keymap_t*k,const mdj_input_t*in,int key){
  int b=k->bank[key];
  if(!mdj_key_pos(k,in,key)) return 0;
  if(k->layer[key]||!in->shift_down) return k->layer[key]?in->shift_down:1;
  for(int j=0;j<K__N;j++) if(k->layer[j]&&k->bank[j]==b&&mdj_key_pos(k,in,j)) return 0;
  int adc=(int)(in->keys[b]&0xffffu);
  for(unsigned i=0;k->panel&&i<sizeof mdj_900_shl/sizeof *mdj_900_shl;i++){ int e=mdj_900_shl[i], d=adc-(e&4095);
    if(e>>14==b&&(d<0?-d:d)<(e&8192?70:MDJ_LADDER_WIN)) return 0; }
  return 1; }
/* the plain key at a bank's ladder reading (the calibration tool's label), or -1 */
static inline int mdj_key_at(const mdj_keymap_t*k,int bank,int adc){ for(int i=0;i<K__N;i++) if(!k->layer[i]&&mdj_key_in(k,i,bank,adc)) return i; return -1; }
#endif
