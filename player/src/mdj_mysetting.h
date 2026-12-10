/* mdj_mysetting.h — rekordbox "My Settings" on the USB stick: PIONEER/MYSETTING.DAT, MYSETTING2.DAT,
 * DEVSETTING.DAT (DJMMYSETTING.DAT is the mixer's and is ignored). These are the files a CDJ loads
 * with [MY SETTINGS] > [LOAD] and rekordbox writes on export (Preferences > My Settings). Layout per
 * rekordcrate (Holzhaus) and pyrekordbox, checked against rekordcrate's reference export:
 *   u32 len_strings = 0x60 | brand[32] | software[32] | version[32] | u32 len_data | data[len_data] |
 *   u16 CRC-16/XMODEM over data | u16 0
 * (brand "PIONEER" for MYSETTING/MYSETTING2 with 40-byte bodies, "PIONEER DJ" for DEVSETTING, 32 bytes).
 * Enumerated values are 0x80-based in the MYSETTING files and 1-based in DEVSETTING; a field we
 * cannot interpret is left at -1. The writer reproduces rekordbox's files byte for byte from a
 * parsed struct (mysetting_test), so a stick saved here loads on a CDJ too. */
#ifndef MDJ_MYSETTING_H
#define MDJ_MYSETTING_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  int have;                     /* bit 0 MYSETTING, bit 1 MYSETTING2, bit 2 DEVSETTING parsed OK */
  char version[32];             /* rekordbox version string from MYSETTING.DAT */
  /* MYSETTING.DAT */
  int on_air_display, lcd_brightness /*1..5*/, quantize, auto_cue_level /*0:-36 1:-42 2:-48 3:-54 4:-60 5:-66 6:-72 7:-78 dB, 8: memory*/,
      language, jog_ring_brightness /*0 off 1 dark 2 bright*/, jog_ring_indicator, slip_flashing, disc_slot_illumination, eject_lock, sync,
      play_mode /*0 continue 1 single*/, quantize_beat /*0 1 beat, 1 half, 2 quarter, 3 eighth*/, hotcue_autoload /*0 off 1 on 2 rekordbox*/, hotcue_color,
      needle_lock, time_mode /*0 elapsed 1 remain*/, jog_mode /*0 cdj 1 vinyl*/, auto_cue, master_tempo, tempo_range /*0 +-6 1 +-10 2 +-16 3 wide*/, phase_meter;
  /* MYSETTING2.DAT */
  int vinyl_speed_adjust /*0 touch+release 1 touch 2 release*/, jog_display_mode /*0 auto 1 info 2 simple 3 artwork*/, pad_button_brightness /*1..4*/,
      jog_lcd_brightness /*1..5*/, waveform_divisions /*0 time scale 1 phrase*/, waveform /*0 waveform 1 phase meter*/, beat_jump /*0: 1/2, 1:1, 2:2, 3:4, 4:8, 5:16, 6:32, 7:64 beats*/;
  /* DEVSETTING.DAT */
  int overview_waveform /*1 half 2 full*/, waveform_color /*1 blue 3 rgb 4 3band*/, key_display /*1 classic 2 alphanumeric*/, waveform_position /*1 center 2 left*/;
} mdj_myset_t;

static inline uint16_t mdj_crc16_xmodem(const uint8_t*d,size_t n){ uint16_t c=0; for(size_t i=0;i<n;i++){ c^=(uint16_t)d[i]<<8; for(int k=0;k<8;k++) c=(c&0x8000)?(uint16_t)((c<<1)^0x1021):(uint16_t)(c<<1); } return c; }
static inline void mdj_myset_clear(mdj_myset_t*m){ memset(m,0,sizeof *m); int*p=&m->on_air_display; for(size_t i=0;i<(sizeof *m-offsetof(mdj_myset_t,on_air_display))/sizeof(int);i++) p[i]=-1; m->have=0; }
static inline uint32_t mdj_myset_le32(const uint8_t*p){ return p[0]|(p[1]<<8)|(p[2]<<16)|((uint32_t)p[3]<<24); }
/* validate the container; returns the body or NULL. kind: 0 MYSETTING, 1 MYSETTING2, 2 DEVSETTING */
static inline const uint8_t* mdj_myset_body(const uint8_t*d,long n,int kind,char*version){
  static const char*brand[3]={"PIONEER","PIONEER","PIONEER DJ"}; static const uint32_t blen[3]={40,40,32};
  if(n<108||mdj_myset_le32(d)!=0x60) return 0;
  if(strncmp((const char*)d+4,brand[kind],32)!=0) return 0;
  uint32_t ld=mdj_myset_le32(d+100); if(ld!=blen[kind]||(long)(104+ld+4)>n) return 0;
  uint16_t crc=(uint16_t)(d[104+ld]|(d[105+ld]<<8)); if(crc!=mdj_crc16_xmodem(d+104,ld)) return 0;
  if(version){ memcpy(version,d+68,31); version[31]=0; }
  return d+104;
}
static inline int mdj_myset_e(uint8_t b,int base,int max){ int v=(int)b-base; return (v>=0&&v<=max)?v:-1; }   /* 0x80-based enum with range check */
static inline int mdj_myset_parse(mdj_myset_t*m,const uint8_t*d,long n,int kind){
  const uint8_t*b=mdj_myset_body(d,n,kind,kind==0?m->version:0); if(!b) return -1;
  if(kind==0){
    m->on_air_display=mdj_myset_e(b[8],0x80,1); m->lcd_brightness=mdj_myset_e(b[9],0x80,5); m->quantize=mdj_myset_e(b[10],0x80,1); m->auto_cue_level=mdj_myset_e(b[11],0x80,8);
    m->language=mdj_myset_e(b[12],0x80,18); m->jog_ring_brightness=mdj_myset_e(b[14],0x80,2); m->jog_ring_indicator=mdj_myset_e(b[15],0x80,1); m->slip_flashing=mdj_myset_e(b[16],0x80,1);
    m->disc_slot_illumination=mdj_myset_e(b[20],0x80,2); m->eject_lock=mdj_myset_e(b[21],0x80,1); m->sync=mdj_myset_e(b[22],0x80,1); m->play_mode=mdj_myset_e(b[23],0x80,1);
    m->quantize_beat=mdj_myset_e(b[24],0x80,3); m->hotcue_autoload=mdj_myset_e(b[25],0x80,2); m->hotcue_color=mdj_myset_e(b[26],0x80,1); m->needle_lock=mdj_myset_e(b[29],0x80,1);
    m->time_mode=mdj_myset_e(b[32],0x80,1); m->jog_mode=mdj_myset_e(b[33],0x80,1); m->auto_cue=mdj_myset_e(b[34],0x80,1); m->master_tempo=mdj_myset_e(b[35],0x80,1);
    m->tempo_range=mdj_myset_e(b[36],0x80,3); m->phase_meter=mdj_myset_e(b[37],0x80,1); m->have|=1; }
  else if(kind==1){
    m->vinyl_speed_adjust=mdj_myset_e(b[0],0x80,2); m->jog_display_mode=mdj_myset_e(b[1],0x80,3); m->pad_button_brightness=mdj_myset_e(b[2],0x80,4); m->jog_lcd_brightness=mdj_myset_e(b[3],0x80,5);
    m->waveform_divisions=mdj_myset_e(b[4],0x80,1); m->waveform=mdj_myset_e(b[10],0x80,1); m->beat_jump=mdj_myset_e(b[12],0x80,7); m->have|=2; }
  else {
    m->overview_waveform=mdj_myset_e(b[9],0,2); m->waveform_color=mdj_myset_e(b[10],0,4); m->key_display=mdj_myset_e(b[12],0,2); m->waveform_position=mdj_myset_e(b[13],0,2); m->have|=4; }
  return 0;
}
static inline uint8_t* mdj_myset_slurp(const char*p,long*n){ FILE*f=fopen(p,"rb"); if(!f) return 0; fseek(f,0,SEEK_END); *n=ftell(f); fseek(f,0,SEEK_SET); if(*n<=0||*n>4096){ fclose(f); return 0; } uint8_t*d=(uint8_t*)malloc((size_t)*n); if(!d||fread(d,1,(size_t)*n,f)!=(size_t)*n){ fclose(f); free(d); return 0; } fclose(f); return d; }
/* read the three files from <stick>/PIONEER/; returns the `have` mask (0 = no usable file) */
static inline int mdj_myset_load(mdj_myset_t*m,const char*stick){
  static const char*names[3]={"MYSETTING.DAT","MYSETTING2.DAT","DEVSETTING.DAT"}; mdj_myset_clear(m);
  for(int k=0;k<3;k++){ char p[640]; snprintf(p,sizeof p,"%s/PIONEER/%s",stick,names[k]); long n; uint8_t*d=mdj_myset_slurp(p,&n); if(!d) continue; mdj_myset_parse(m,d,n,k); free(d); }
  return m->have;
}

/* ---- writer: the same three files from a struct (fields at -1 are written as rekordbox's defaults) ---- */
static inline uint8_t mdj_myset_w(int v,int base,int def){ return (uint8_t)(base+(v<0?def:v)); }
static inline long mdj_myset_build(const mdj_myset_t*m,int kind,const char*version,uint8_t*out,size_t cap){
  static const char*brand[3]={"PIONEER","PIONEER","PIONEER DJ"}; static const uint32_t blen[3]={40,40,32};
  uint32_t ld=blen[kind]; if(cap<104+ld+4) return -1; memset(out,0,104+ld+4); out[0]=0x60;
  snprintf((char*)out+4,32,"%s",brand[kind]); snprintf((char*)out+36,32,"rekordbox"); snprintf((char*)out+68,32,"%s",version?version:"6.6.1");
  out[100]=(uint8_t)ld; uint8_t*b=out+104;
  if(kind==0){ static const uint8_t u1[8]={0x78,0x56,0x34,0x12,0x02,0,0,0}; memcpy(b,u1,8);
    b[8]=mdj_myset_w(m->on_air_display,0x80,1); b[9]=mdj_myset_w(m->lcd_brightness,0x80,3); b[10]=mdj_myset_w(m->quantize,0x80,1); b[11]=mdj_myset_w(m->auto_cue_level,0x80,8);
    b[12]=mdj_myset_w(m->language,0x80,1); b[13]=1; b[14]=mdj_myset_w(m->jog_ring_brightness,0x80,2); b[15]=mdj_myset_w(m->jog_ring_indicator,0x80,1); b[16]=mdj_myset_w(m->slip_flashing,0x80,1);
    b[17]=b[18]=b[19]=1; b[20]=mdj_myset_w(m->disc_slot_illumination,0x80,2); b[21]=mdj_myset_w(m->eject_lock,0x80,0); b[22]=mdj_myset_w(m->sync,0x80,0); b[23]=mdj_myset_w(m->play_mode,0x80,1);
    b[24]=mdj_myset_w(m->quantize_beat,0x80,0); b[25]=mdj_myset_w(m->hotcue_autoload,0x80,1); b[26]=mdj_myset_w(m->hotcue_color,0x80,0); b[29]=mdj_myset_w(m->needle_lock,0x80,1);
    b[32]=mdj_myset_w(m->time_mode,0x80,1); b[33]=mdj_myset_w(m->jog_mode,0x80,1); b[34]=mdj_myset_w(m->auto_cue,0x80,1); b[35]=mdj_myset_w(m->master_tempo,0x80,0);
    b[36]=mdj_myset_w(m->tempo_range,0x80,1); b[37]=mdj_myset_w(m->phase_meter,0x80,0); }
  else if(kind==1){
    b[0]=mdj_myset_w(m->vinyl_speed_adjust,0x80,1); b[1]=mdj_myset_w(m->jog_display_mode,0x80,0); b[2]=mdj_myset_w(m->pad_button_brightness,0x80,3); b[3]=mdj_myset_w(m->jog_lcd_brightness,0x80,3);
    b[4]=mdj_myset_w(m->waveform_divisions,0x80,1); b[10]=mdj_myset_w(m->waveform,0x80,0); b[11]=0x81; b[12]=mdj_myset_w(m->beat_jump,0x80,5); }
  else { static const uint8_t u1[9]={0x78,0x56,0x34,0x12,0x01,0,0,0,0x01}; memcpy(b,u1,9);
    b[9]=mdj_myset_w(m->overview_waveform,0,1); b[10]=mdj_myset_w(m->waveform_color,0,1); b[11]=1; b[12]=mdj_myset_w(m->key_display,0,1); b[13]=mdj_myset_w(m->waveform_position,0,1); }
  uint16_t crc=mdj_crc16_xmodem(b,ld); out[104+ld]=(uint8_t)crc; out[105+ld]=(uint8_t)(crc>>8);
  return (long)(104+ld+4);
}
static inline int mdj_myset_save(const mdj_myset_t*m,const char*stick){
  static const char*names[3]={"MYSETTING.DAT","MYSETTING2.DAT","DEVSETTING.DAT"}; int ok=0;
  for(int k=0;k<3;k++){ uint8_t buf[160]; long n=mdj_myset_build(m,k,m->version[0]?m->version:0,buf,sizeof buf); if(n<0) continue;
    char p[640]; snprintf(p,sizeof p,"%s/PIONEER/%s",stick,names[k]); FILE*f=fopen(p,"wb"); if(!f) continue; if(fwrite(buf,1,(size_t)n,f)==(size_t)n) ok|=1<<k; fclose(f); }
  return ok;
}
#endif
