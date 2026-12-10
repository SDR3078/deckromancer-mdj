/* mdj_anlz.h — shared, bounds-safe access to rekordbox ANLZ files (.DAT/.EXT/.2EX).
 * File = "PMAI" header (len @4) + tags: fourcc, len_header u32 @4, len_tag u32 @8, big-endian.
 * All offsets are uint32 with subtract-form checks (long is 32-bit on arm-linux-musleabi and
 * the files come off a USB stick, so lengths may be absurd or the file truncated). */
#ifndef MDJ_ANLZ_H
#define MDJ_ANLZ_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mdj_engine.h"

static inline uint32_t abe32(const uint8_t*p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static inline uint16_t abe16(const uint8_t*p){return (uint16_t)((p[0]<<8)|p[1]);}

/* first tag with this fourcc; *tlh = header length, *tlt = total tag length (both validated) */
static inline const uint8_t* mdj_anlz_tag(const uint8_t*d,long n,const char*fourcc,uint32_t*tlh,uint32_t*tlt){
  if(n<16||memcmp(d,"PMAI",4)) return 0; uint32_t N=(uint32_t)n, off=abe32(d+4);
  while(off>=12&&off<=N-12){ const uint8_t*t=d+off; uint32_t h=abe32(t+4),l=abe32(t+8); if(l<12||l>N-off||h>l) break;
    if(!memcmp(t,fourcc,4)){ *tlh=h; *tlt=l; return t; } off+=l; }
  return 0;
}
/* PQTZ beat grid -> malloc'd mdj_grid_t (frames at `rate`); returns beat count or -1 */
static inline int mdj_grid_load(mdj_grid_t*g,const uint8_t*d,long n,uint32_t rate){
  uint32_t tlh,tlt; const uint8_t*t=mdj_anlz_tag(d,n,"PQTZ",&tlh,&tlt); g->b=0; g->n=0;
  if(!t||tlt<0x18) return -1; uint32_t cnt=abe32(t+0x14), avail=(tlt-0x18)/8; if(cnt>avail) cnt=avail;
  if(!cnt) return 0; g->b=(mdj_beat_t*)malloc((size_t)cnt*sizeof(mdj_beat_t)); if(!g->b) return -1;
  const uint8_t*e=t+0x18;
  for(uint32_t i=0;i<cnt;i++,e+=8){ mdj_beat_t*b=&g->b[g->n++]; b->beat=(uint8_t)abe16(e); b->bpm100=abe16(e+2); b->frame=(uint32_t)(((uint64_t)abe32(e+4)*rate)/1000); }
  return (int)g->n;
}
/* PPTH: the track's audio path (UTF-16BE) as UTF-8; returns length or -1 */
static inline int mdj_anlz_path(const uint8_t*d,long n,char*out,int cap){
  uint32_t tlh,tlt; const uint8_t*t=mdj_anlz_tag(d,n,"PPTH",&tlh,&tlt); out[0]=0;
  if(!t||tlt<0x10) return -1; uint32_t len=abe32(t+0x0c); if(len>tlt-0x10) len=tlt-0x10; int o=0;
  for(uint32_t i=0;i+1<len&&o<cap-4;i+=2){ uint32_t ch=abe16(t+0x10+i); if(!ch)break;
    if(ch<0x80)out[o++]=(char)ch; else if(ch<0x800){out[o++]=(char)(0xC0|(ch>>6));out[o++]=(char)(0x80|(ch&63));}
    else {out[o++]=(char)(0xE0|(ch>>12));out[o++]=(char)(0x80|((ch>>6)&63));out[o++]=(char)(0x80|(ch&63));} }
  out[o]=0; return o;
}
/* PVBR: the CDJ's MP3 seek table — 400 byte offsets @0x10 (1/400 of the track each), then a
 * trailing u32 = total PCM sample count (frames*1152; track A, the test export's row 134: 0x1192500 = 15994 frames =
 * 417.8 s). For CBR files rekordbox leaves the 400 offsets at zero (seek linearly).
 * Returns the number of non-zero offsets (0 = CBR/unused) or -1 if absent. */
static inline int mdj_anlz_vbr(const uint8_t*d,long n,uint32_t*offs400,uint32_t*total_samples){
  uint32_t tlh,tlt; const uint8_t*t=mdj_anlz_tag(d,n,"PVBR",&tlh,&tlt);
  if(!t||tlt<0x10+400*4+4) return -1; int nz=0; for(int i=0;i<400;i++){ offs400[i]=abe32(t+0x10+i*4); if(offs400[i]) nz++; }
  if(total_samples) *total_samples=abe32(t+tlt-4); return nz;
}
/* PSSI song structure (rekordbox 6 "phrase" analysis, shown on a CDJ-3000 above the overview).
 * Layout: len_entry u32 @0x0c (24), count u16 @0x10, then from 0x12 the body is MASKED:
 * byte[i] ^= (mask19[(i-0x12) % 19] + count) — mood u16 @0x12 (1 high, 2 mid, 3 low),
 * entries @0x20: index u16, beat u16 (1-based beat number where the phrase starts), kind u16.
 * Kinds by mood — high: 1 intro, 2 up, 3 down, 5 chorus, 6 outro; mid/low: 1 intro,
 * 2..7 verses, 8 bridge, 9 chorus, 10 outro. Confirmed on track B, the test export's row 522 (13 phrases,
 * intro/chorus/up alternation, outro at beat 269). */
typedef struct { uint16_t beat, kind; } mdj_phrase_t;
static inline int mdj_anlz_phrases(const uint8_t*d,long n,mdj_phrase_t*out,int max,int*mood){
  uint32_t tlh,tlt; const uint8_t*t=mdj_anlz_tag(d,n,"PSSI",&tlh,&tlt); if(!t||tlt<0x20) return -1;
  static const uint8_t mask[19]={0xCB,0xE1,0xEE,0xFA,0xE5,0xEE,0xAD,0xEE,0xE9,0xD2,0xE9,0xEB,0xE1,0xE9,0xF3,0xE8,0xE9,0xF4,0xE1};
  uint32_t le=abe32(t+0x0c); uint32_t cnt=abe16(t+0x10); if(le<6||cnt>512) return -1;
  uint8_t hdr[16]; for(int i=0;i<16;i++) hdr[i]=t[0x12+i]^(uint8_t)(mask[i%19]+cnt);
  int md=(hdr[0]<<8)|hdr[1]; if(md<1||md>3){ md=0; }            /* unmasked files (rekordbox 5) have the plain mood here */
  if(!md){ md=abe16(t+0x12); if(md<1||md>3) return -1; }
  int masked=((hdr[0]<<8)|hdr[1])==md; int k=0;
  for(uint32_t i=0;i<cnt&&k<max;i++){ uint32_t eo=0x20+i*le; if(eo+6>tlt) break; uint8_t e[6];
    for(int j=0;j<6;j++) e[j]=masked?(uint8_t)(t[eo+j]^(uint8_t)(mask[(eo+j-0x12)%19]+cnt)):t[eo+j];
    out[k].beat=(uint16_t)((e[2]<<8)|e[3]); out[k].kind=(uint16_t)((e[4]<<8)|e[5]); k++; }
  if(mood) *mood=md; return k;
}
static inline const char* mdj_phrase_name(int mood,int kind){
  if(mood==1){ switch(kind){ case 1:return "INTRO"; case 2:return "UP"; case 3:return "DOWN"; case 5:return "CHORUS"; case 6:return "OUTRO"; } }
  else { switch(kind){ case 1:return "INTRO"; case 2:case 3:case 4:case 5:case 6:case 7:return "VERSE"; case 8:return "BRIDGE"; case 9:return "CHORUS"; case 10:return "OUTRO"; } }
  return "?";
}
#endif
