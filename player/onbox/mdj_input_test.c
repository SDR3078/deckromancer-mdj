/* mdj_input_test — opens the device (or a file stand-in: it reads 43-byte records until a short read) and prints:
 *  - a line per press of a ladder button (HARDWARE-ABI, Addendum 57), when its bank's word leaves 0xFFFFFFFF:
 *    "ladder: bank B adc A down (KEY | not mapped: NAME=BB:A in MDJ_KEYMAP.txt)", which is what BRINGUP §6a's calibration
 *    writes down (the names are the player's defaults for this unit type: mdj_keymap.h, UNVERIFIED until the unit confirms
 *    them), and a line at its release with the lowest and highest reading while it was down, "released (adc 1832..1838 while
 *    down)". The driver re-latches a held button's reading every 30 ms: a line per change of the word was a line every 30 ms
 *    (Addendum 58 review F23);
 *  - the decoded record and its raw 43 bytes when the record differs from the one before in the buttons, the fader, EJECT,
 *    SHIFT or the jog touch (any change: the fader's resting value is what PITCH= needs), and every record with a jog or
 *    browse delta (each read takes and clears them: the printed jog= values sum to the motion, BRINGUP §6a step 4). Before,
 *    every record while anything was held: the driver's read never sleeps, so thousands of lines a press. The knobs are
 *    shown, not followed; bytes 18-29 and 40 the driver never writes. EJECT and SHIFT are levels, 1 at rest (Addendum 42).
 * On the unit: mdj_input_test /dev/keyb [-t SECONDS] [-u UNIT_TYPE]   (ctrl-C to stop, or -t to stop by itself;
 * output is line-buffered, so redirecting it to a file on the stick keeps everything) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include "common/mdj_input.h"
#include "common/mdj_keymap.h"
#include <time.h>
int main(int argc,char**argv){
  const char*dev="/dev/keyb"; long secs=0; int unit=0x05;
  for(int i=1;i<argc;i++){ if(!strcmp(argv[i],"-t")&&i+1<argc) secs=atol(argv[++i]); else if(!strcmp(argv[i],"-u")&&i+1<argc) unit=(int)strtol(argv[++i],0,0); else dev=argv[i]; }
  int fd=open(dev,O_RDONLY); if(fd<0){perror(dev);return 1;}
  setvbuf(stdout,0,_IOLBF,0);
  mdj_keymap_t km; mdj_keymap_default(&km); mdj_keymap_unit(&km,unit);
  uint8_t b[MDJ_KEYB_REC],pb[MDJ_KEYB_REC]={0}; mdj_input_t in; long n=0; time_t t0=time(0);
  uint32_t was[3]={MDJ_LADDER_NONE,MDJ_LADDER_NONE,MDJ_LADDER_NONE}; int held[3]={0,0,0},lo[3]={0,0,0},hi[3]={0,0,0},first[3]={0,0,0};
  for(;;){
    int r=read(fd,b,MDJ_KEYB_REC); if(r!=MDJ_KEYB_REC) break;
    mdj_input_decode(b,&in); long s=(long)(time(0)-t0);
    for(int k=0;k<3;k++){ uint32_t w=in.keys[k]; int adc=(int)(w&0xffff);
      if(w==MDJ_LADDER_NONE){ if(held[k]) printf("[%ld +%lds] ladder: bank %d released (adc %d..%d while down)\n",n,s,k,lo[k],hi[k]); held[k]=0; }
      else if((w>>16)!=(uint32_t)k){ if(w!=was[k]) printf("[%ld +%lds] ladder: bank %d word %08x (not bank<<16|adc)\n",n,s,k,w); }
      else if(held[k]&&adc-first[k]<=100&&first[k]-adc<=100){ if(adc<lo[k]) lo[k]=adc; if(adc>hi[k]) hi[k]=adc; }   /* the same press, re-latched */
      else { if(held[k]) printf("[%ld +%lds] ladder: bank %d released (adc %d..%d while down)\n",n,s,k,lo[k],hi[k]);   /* more than 100 counts from the
                                     * press's first reading: another button, rolled to with no idle record between (second review S12). 49 is the
                                     * driver's agreement between two consecutive samples before it latches, not a bound on the first reading's distance from
                                     * the settled one (fifth review player5-7); the ladder's steps are about 250 counts apart, so 100 is clear of a settling
                                     * finger yet well inside a step (the third review: at 49 one press could print as two) */
        int key=mdj_key_at(&km,k,adc); held[k]=1; lo[k]=hi[k]=first[k]=adc;
        if(key>=0) printf("[%ld +%lds] ladder: bank %d adc %d down (%s)\n",n,s,k,adc,mdj_key_names[key]);
        else printf("[%ld +%lds] ladder: bank %d adc %d down (not mapped: NAME=B%d:%d in MDJ_KEYMAP.txt)\n",n,s,k,adc,k,adc); }
      was[k]=w; }
    if(n==0||in.jog||in.rotary||memcmp(b,pb,16)||memcmp(b+30,pb+30,6)){   /* bytes 0-15: the ladders and the fader; 30-35: EJECT, SHIFT, touch */
      printf("[%ld +%lds] keys=%08x %08x %08x pitch=%+d rot=%+d jog=%+d touch=%u shift=%u eject=%u knobs=%u,%u,%u raw=",
        n,s,in.keys[0],in.keys[1],in.keys[2],(int)in.pitch,in.rotary,in.jog,in.touch,in.shift,in.eject,in.knob[0],in.knob[1],in.knob[2]);
      for(int i=0;i<MDJ_KEYB_REC;i++){ printf("%02x",b[i]); }
      printf("\n"); }
    memcpy(pb,b,sizeof pb); n++;
    if(secs&&time(0)-t0>=secs) break;
  }
  for(int k=0;k<3;k++) if(held[k]) printf("ladder: bank %d still down at the end (adc %d..%d)\n",k,lo[k],hi[k]);
  printf("records: %ld\n",n); return 0;
}
