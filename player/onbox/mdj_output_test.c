/* mdj_output_test — discover the LED bit map on the unit: lights bit 0 .. bit 31 of the driver's LED
 * state one at a time (400 ms each; set mask then clear mask, the USB mux field left at MSD so the stick
 * stays) so you can note which LED lights for which bit (MDJ_KEYMAP.txt: LED_PLAY=bit ...), then
 * reports the unit type and walks the jog center display (each ring segment / LED, then the
 * icons) so the glass orientation (which segment is 12 o'clock, direction) can be read off.
 * Usage: mdj_output_test [--jog-only]   (always /dev/keyb and /dev/vfd: it took the two paths as arguments before, and an
 * argument can name any node, /dev/mtd0 included; Addendum 58 review G4) */
#include "common/mdj_lights.h"
#include "common/mdj_jogring.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static void ms(int m){ struct timespec t={m/1000,(m%1000)*1000000L}; nanosleep(&t,0); }
int main(int argc,char**argv){
  int jog_only=argc>1&&!strcmp(argv[argc-1],"--jog-only");
  mdj_out_t o; if(mdj_out_open(&o,0,0)<0){perror("open");return 1;}
  int ut=mdj_jog_query_unit(o.keyb_fd); printf("unit type (ioctl 0x4004FA00): 0x%x -> %s\n",ut,ut==MDJ_UNIT_1000_VFD?"MDJ_1000_VFD":ut==MDJ_UNIT_750_VFD?"MDJ_750_VFD":ut==MDJ_UNIT_1000_LED?"MDJ_1000_LED":ut==MDJ_UNIT_750_LED?"MDJ_750_LED":ut==MDJ_UNIT_500?"MDJ_500":ut==MDJ_UNIT_250?"MDJ_250":"unknown");
  if(!jog_only){ printf("LED bit walk: watch which LED lights. Ctrl-C to stop.\n");
  for(int bit=0;bit<32;bit++){ mdj_out_probe_bit(&o,bit); printf("  bit %2d\n",bit); fflush(stdout); ms(400); }
  mdj_out_probe_bit(&o,-1); }
  mdj_jog_t j; mdj_jog_attach(&j,o.vfd_fd,ut);
  if(j.kind==MDJ_JOG_NONE){ printf("no jog center display on this unit type\n"); mdj_out_close(&o); return 0; }
  int n=j.kind==MDJ_JOG_HT1621?MDJ_JOG_SEG:MDJ_JOG_LEDS;
  for(int ring=0;ring<(j.kind==MDJ_JOG_HT1621?2:1);ring++){
    printf("jog ring %c walk: segment 0 should be 12 o'clock, then clockwise (note where it really is)\n",'A'+ring);
    for(int p=0;p<n;p++){ mdj_jog_probe(&j,ring,p); printf("  ring %c segment %2d\n",'A'+ring,p); fflush(stdout); ms(p<4?700:120); } }
  mdj_jog_probe(&j,0,-1);
  if(j.kind==MDJ_JOG_HT1621){ printf("icons: 29.3 (VINYL?) 2 s, then 29.2 (touch?) 2 s, then 28.2, 28.3\n");
    static const uint8_t ic[4][2]={{29,8},{29,4},{28,4},{28,8}};
    for(int i=0;i<4;i++){ memset(j.want,0,sizeof j.want); j.want[ic[i][0]]=ic[i][1]; mdj_jog_flush(&j); printf("  address %d bit value %d\n",ic[i][0],ic[i][1]); fflush(stdout); ms(2000); }
    memset(j.want,0,sizeof j.want); mdj_jog_flush(&j);
  } else { printf("VINYL LEDs on 2 s\n"); mdj_jog_write_vinyl(&j,1); ms(2000); mdj_jog_write_vinyl(&j,0); }
  printf("demo: 3 revolutions of the playing marker (1.8 s each) with the cue at 12 o'clock\n");
  for(int t=0;t<5400;t+=40){ mdj_jog_update(&j,(uint32_t)(44100ull*t/1000),44100,0,1,1,0); ms(40); }
  mdj_jog_probe(&j,0,-1); mdj_out_close(&o); return 0;
}
