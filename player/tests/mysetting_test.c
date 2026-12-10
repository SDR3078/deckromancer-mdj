/* mysetting_test — rekordbox My Settings files: parse rekordcrate's reference export (every field against the
 * values its Rust definitions decode), reject a corrupted CRC, rebuild the files byte for byte from the parsed
 * struct, and the key-name table (classic <-> alphanumeric, both ways, both spellings). */
#include "mdj_mysetting.h"
#include "mdj_keyname.h"
#include <stdio.h>
static int fails=0;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
int main(int argc,char**argv){
  const char*dir=argc>1?argv[1]:"testdata/mysetting"; char p[600]; long n;   /* dir = a stick root: PIONEER/*.DAT inside */
  printf("[1] parse %s/PIONEER/{MYSETTING,MYSETTING2,DEVSETTING}.DAT\n",dir);
  mdj_myset_t m; int have=mdj_myset_load(&m,dir); CHECK(have==7,"all three files parse (have=%d)",have);
  CHECK(!strcmp(m.version,"0.001"),"MYSETTING version '%s'",m.version);
  CHECK(m.on_air_display==1&&m.lcd_brightness==3&&m.quantize==1&&m.auto_cue_level==8&&m.language==1,"on-air on, LCD 3, quantize on, auto cue level MEMORY, English");
  CHECK(m.jog_ring_brightness==2&&m.jog_ring_indicator==1&&m.slip_flashing==1&&m.disc_slot_illumination==2&&m.eject_lock==0&&m.sync==0,"jog ring bright+indicator, slip flashing, slot bright, eject unlocked, sync off");
  CHECK(m.play_mode==1&&m.quantize_beat==0&&m.hotcue_autoload==1&&m.hotcue_color==0&&m.needle_lock==1,"single play, quantize 1 beat, hot cue autoload on, hot cue colour off, needle lock");
  CHECK(m.time_mode==1&&m.jog_mode==1&&m.auto_cue==1&&m.master_tempo==0&&m.tempo_range==1&&m.phase_meter==0,"REMAIN, VINYL, auto cue on, master tempo off, +-10%%, phase meter type 1");
  CHECK(m.vinyl_speed_adjust==1&&m.jog_display_mode==0&&m.pad_button_brightness==3&&m.jog_lcd_brightness==3&&m.waveform_divisions==1&&m.waveform==0&&m.beat_jump==5,"MYSETTING2: speed adjust TOUCH, jog AUTO, pads 3, jog LCD 3, PHRASE divisions, waveform, beat jump 16");
  CHECK(m.overview_waveform==1&&m.waveform_color==1&&m.key_display==1&&m.waveform_position==1,"DEVSETTING: HALF overview, BLUE waveform, CLASSIC key, CENTER position");
  printf("[2] container checks\n");
  snprintf(p,sizeof p,"%s/PIONEER/MYSETTING.DAT",dir); uint8_t*d=mdj_myset_slurp(p,&n); CHECK(d&&n==148,"MYSETTING.DAT is 148 bytes");
  if(d){ mdj_myset_t t; mdj_myset_clear(&t); d[120]^=1; CHECK(mdj_myset_parse(&t,d,n,0)<0&&t.have==0,"a flipped body byte fails the CRC-16/XMODEM and the file is rejected"); d[120]^=1;
    CHECK(mdj_myset_parse(&t,d,n,0)==0,"restored file parses again"); CHECK(mdj_myset_parse(&t,d,n,2)<0,"MYSETTING.DAT rejected when read as DEVSETTING (brand/length)"); free(d); }
  printf("[3] writer rebuilds rekordbox's files byte for byte\n");
  { static const char*names[3]={"MYSETTING.DAT","MYSETTING2.DAT","DEVSETTING.DAT"}; static const char*ver[3]={"0.001","0.001","6.6.1"};
    for(int k=0;k<3;k++){ snprintf(p,sizeof p,"%s/PIONEER/%s",dir,names[k]); uint8_t*ref=mdj_myset_slurp(p,&n); uint8_t out[160]; long w=mdj_myset_build(&m,k,ver[k],out,sizeof out);
      CHECK(ref&&w==n&&!memcmp(ref,out,(size_t)n),"%s: %ld bytes identical",names[k],w); free(ref); } }
  printf("[3b] a changed struct survives write -> parse\n");
  { mdj_myset_t c=m; c.quantize=0; c.auto_cue_level=3; c.tempo_range=3; c.time_mode=0; c.jog_mode=0; c.master_tempo=1; c.hotcue_color=1; c.beat_jump=2; c.waveform_color=4; c.key_display=2; c.waveform_position=2; c.overview_waveform=2;
    uint8_t b0[160],b1[160],b2[160]; long n0=mdj_myset_build(&c,0,"6.6.1",b0,sizeof b0),n1=mdj_myset_build(&c,1,"6.6.1",b1,sizeof b1),n2=mdj_myset_build(&c,2,"6.6.1",b2,sizeof b2);
    mdj_myset_t r; mdj_myset_clear(&r); int ok=mdj_myset_parse(&r,b0,n0,0)==0&&mdj_myset_parse(&r,b1,n1,1)==0&&mdj_myset_parse(&r,b2,n2,2)==0;
    CHECK(ok&&r.quantize==0&&r.auto_cue_level==3&&r.tempo_range==3&&r.time_mode==0&&r.jog_mode==0&&r.master_tempo==1&&r.hotcue_color==1&&r.beat_jump==2&&r.waveform_color==4&&r.key_display==2&&r.waveform_position==2&&r.overview_waveform==2&&!strcmp(r.version,"6.6.1"),"quantize off, -54 dB, WIDE, ELAPSED, CDJ, master tempo on, colours on, jump 2, 3Band, alphanumeric, LEFT, FULL all read back"); }
  printf("[4] key names\n");
  { char o[12]; int ok=1; for(int i=0;i<24;i++){ mdj_keyname_format(MDJ_KEYS[i].classic,1,o,sizeof o); if(strcmp(o,MDJ_KEYS[i].camelot)) ok=0; mdj_keyname_format(MDJ_KEYS[i].camelot,0,o,sizeof o); if(strcmp(o,MDJ_KEYS[i].classic)) ok=0;
      if(MDJ_KEYS[i].alt){ mdj_keyname_format(MDJ_KEYS[i].alt,1,o,sizeof o); if(strcmp(o,MDJ_KEYS[i].camelot)) ok=0; } }
    CHECK(ok,"24 keys classic -> alphanumeric -> classic, enharmonic spellings accepted");
    mdj_keyname_format("Fm",1,o,sizeof o); CHECK(!strcmp(o,"4A"),"Fm -> 4A"); mdj_keyname_format("4A",0,o,sizeof o); CHECK(!strcmp(o,"Fm"),"4A -> Fm");
    mdj_keyname_format("F#m",1,o,sizeof o); CHECK(!strcmp(o,"11A"),"F#m -> 11A"); mdj_keyname_format("Bb",1,o,sizeof o); CHECK(!strcmp(o,"6B"),"Bb -> 6B");
    mdj_keyname_format("B\xe2\x99\xad",1,o,sizeof o); CHECK(!strcmp(o,"6B"),"B-flat sign -> 6B"); mdj_keyname_format("C minor",1,o,sizeof o); CHECK(!strcmp(o,"5A"),"'C minor' -> 5A");
    mdj_keyname_format("10d",1,o,sizeof o); CHECK(!strcmp(o,"5B"),"Open Key 10d -> 5B (Eb major)"); mdj_keyname_format("1m",0,o,sizeof o); CHECK(!strcmp(o,"Am"),"Open Key 1m -> Am"); mdj_keyname_format("10d",0,o,sizeof o); CHECK(!strcmp(o,"Eb"),"Open Key 10d -> Eb");
    mdj_keyname_format("??",1,o,sizeof o); CHECK(!strcmp(o,"??"),"unknown names pass through"); mdj_keyname_format("",1,o,sizeof o); CHECK(!strcmp(o,""),"empty stays empty"); }
  printf("%s: %d failure(s)\n",fails?"FAILED":"PASSED",fails); return fails?1:0;
}
