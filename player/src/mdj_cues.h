/* mdj_cues.h — hot cues, memory cues and loops from the rekordbox ANLZ files.
 *
 * Two generations of tag, both read (PCO2 wins when present, PCOB fills in what's missing):
 *  PCOB (DAT/EXT, "cue list"):   @0x0c type u32 (0 = memory cues/loops, 1 = hot cues),
 *        @0x12 count u16, entries "PCPT" (56 B): @0x0c hot_cue u32 (0 = memory, 1..8 = A..H), @0x10 status u32
 *        (4 = ACTIVE LOOP: a memory loop the player engages by itself when the playhead reaches it — NXS2 and later;
 *        0 on every hot cue and plain memory cue rekordbox 6 writes; kept and written back untouched, Addendum 53),
 *        @0x1c type u8 (1 = cue, 2 = loop), @0x20 time ms u32, @0x24 loop end ms u32.
 *  PCO2 (EXT, NXS2 "extended cue list", adds colour + comment + loop length):
 *        @0x0c type u32, @0x10 count u16, entries "PCP2" (@0x08 len u32, 88 B here):
 *        @0x0c hot_cue u32, @0x10 type u8, @0x14 time ms, @0x18 loop end ms, @0x1c color_id,
 *        @0x24 loop_numerator u16 (beats), @0x26 loop_denominator u16, @0x28 len_comment u32,
 *        @0x2c comment (UTF-16BE, len_comment bytes), then color_code u8, R u8, G u8, B u8.
 * Layout confirmed on Sander's exports (Addendum 20): e.g. track A's (the test export's row 134) hot A = 16-beat loop
 * 19882..27751 ms, RGB ff 8c 00 (orange), numerator 16 / denominator 1, no comment.
 * All times are milliseconds relative to the decoded audio; converted to frames at load. */
#ifndef MDJ_CUES_H
#define MDJ_CUES_H
#include <stdint.h>
#include <string.h>

#define MDJ_CUES_MAX 64
typedef struct {
  uint8_t  hot;            /* 0 = memory cue/loop, 1..8 = hot cue A..H */
  uint8_t  type;           /* 1 = cue point, 2 = loop */
  uint8_t  has_rgb;        /* colour from PCO2 present */
  uint8_t  r,g,b;
  uint8_t  color_code;     /* rekordbox palette index (PCO2, after the comment; 0x16 green, 0x24 orange seen) */
  uint8_t  color_id;       /* PCO2 @0x1c (0 in every rekordbox 6 export seen; kept for round-trips) */
  uint8_t  status;         /* PCPT @0x10: 4 = active loop (mdj_cue_active); the PCO2 twin has no such field, so it survives the override */
  uint16_t loop_beats;     /* PCO2 numerator (0 if unknown) */
  uint16_t loop_den;       /* PCO2 denominator (1 for whole-beat loops, 0 if unknown) */
  uint32_t time_ms, loop_ms;
  char     comment[96];    /* UTF-8 (rekordbox memory-cue comment; preserved when the list is written back) */
} mdj_cue_t;
typedef struct { mdj_cue_t c[MDJ_CUES_MAX]; int n;
  int lost;                /* entries, or comment text, the files hold and this list cannot (past MDJ_CUES_MAX, a comment past
                            * the buffer): a write-back would delete them (Addendum 58) */
  int odd;                 /* entries, or bytes, the files hold that a write-back would not give back as they are (Addendum 58
                            * review finding F33): an entry the writer would not write byte for byte from what was read — an
                            * entry length other than rekordbox's (PCPT 56, PCP2 88 + its comment), a comment that runs past
                            * its entry, a type, a status or a reserved byte rekordbox does not write — a cue tag with a short
                            * or unusual header, bytes past the entries its count names, entries past one that does not parse */
} mdj_cues_t;

static inline uint32_t cbe32(const uint8_t*p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static inline uint16_t cbe16(const uint8_t*p){return (uint16_t)((p[0]<<8)|p[1]);}
static inline void awbe32(uint8_t*p,uint32_t v){ p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }
static inline void awbe16(uint8_t*p,uint16_t v){ p[0]=(uint8_t)(v>>8); p[1]=(uint8_t)v; }

/* the entries as the write-back writes them (mdj_anlz_write.h), here so that the reader can tell what a write-back would change */
/* UTF-8 -> UTF-16BE; returns bytes written (even), cap in bytes */
static inline uint32_t mdj_utf8_to_16be(const char*s,uint8_t*out,uint32_t cap){
  uint32_t o=0; const unsigned char*p=(const unsigned char*)s;
  while(*p&&o+2<=cap){ uint32_t ch; if(*p<0x80){ ch=*p++; } else if((*p&0xE0)==0xC0&&(p[1]&0xC0)==0x80){ ch=((p[0]&0x1Fu)<<6)|(p[1]&0x3Fu); p+=2; }
    else if((*p&0xF0)==0xE0&&(p[1]&0xC0)==0x80&&(p[2]&0xC0)==0x80){ ch=((p[0]&0x0Fu)<<12)|((p[1]&0x3Fu)<<6)|(p[2]&0x3Fu); p+=3; } else { ch='?'; p++; }
    awbe16(out+o,(uint16_t)ch); o+=2; }
  return o;
}
/* a comment as PCP2 carries it: UTF-16BE and, when not empty, rekordbox's trailing 00 00 (len_comment counts it; it went
 * missing in every rewrite before Addendum 58). Returns the bytes (cap >= 2*sizeof comment + 2). */
static inline uint32_t mdj_cue_comment16(const mdj_cue_t*c,uint8_t*out,uint32_t cap){
  uint32_t L=mdj_utf8_to_16be(c->comment,out,cap-2); if(L){ out[L]=0; out[L+1]=0; L+=2; } return L; }
#define MDJ_PCP2_MAX (88+2*sizeof(((mdj_cue_t*)0)->comment)+2)
/* one PCPT entry (56 B) for c, its 16-byte tail from `tail` (NULL: zeros); returns 56 */
static inline uint32_t mdj_pcpt_put(uint8_t*e,const mdj_cue_t*c,const uint8_t*tail){
  memset(e,0,56); memcpy(e,"PCPT",4); awbe32(e+4,28); awbe32(e+8,56); awbe32(e+0x0c,c->hot); awbe32(e+0x10,c->status); awbe32(e+0x14,0x00010000); awbe16(e+0x18,0xffff); awbe16(e+0x1a,0xffff);
  e[0x1c]=c->type==2?2:1; e[0x1d]=0; e[0x1e]=0x03; e[0x1f]=0xe8; awbe32(e+0x20,c->time_ms); awbe32(e+0x24,c->type==2?c->loop_ms:0xffffffffu);
  if(tail) memcpy(e+0x28,tail,16);
  return 56; }
/* one PCP2 entry for c (e: MDJ_PCP2_MAX bytes); returns its length, 88 + the comment's bytes */
static inline uint32_t mdj_pcp2_put(uint8_t*e,const mdj_cue_t*c){
  uint8_t cm[2*sizeof c->comment+2]; uint32_t L=mdj_cue_comment16(c,cm,sizeof cm); uint32_t el=88+L;
  memset(e,0,el); memcpy(e,"PCP2",4); awbe32(e+4,16); awbe32(e+8,el); awbe32(e+0x0c,c->hot); e[0x10]=c->type==2?2:1; e[0x11]=0; e[0x12]=0x03; e[0x13]=0xe8;
  awbe32(e+0x14,c->time_ms); awbe32(e+0x18,c->type==2?c->loop_ms:0xffffffffu); e[0x1c]=c->color_id; e[0x1d]=1;
  awbe16(e+0x24,c->type==2?c->loop_beats:0); awbe16(e+0x26,c->type==2?c->loop_den:0); awbe32(e+0x28,L);
  memcpy(e+0x2c,cm,L); uint8_t*cc=e+0x2c+L; cc[0]=c->color_code; if(c->has_rgb){ cc[1]=c->r; cc[2]=c->g; cc[3]=c->b; }
  return el; }

/* a lookup: the hot cue `hot`, or the first memory point at time_ms */
static inline int mdj_cues_find(const mdj_cues_t*C,uint8_t hot,uint32_t time_ms){
  for(int i=0;i<C->n;i++) if(C->c[i].hot==hot&&(hot||C->c[i].time_ms==time_ms)) return i; return -1; }
/* the entry already in the list that `c` repeats (the DAT's PCOB, the EXT's PCOB and its PCO2 carry the same list): a hot cue
 * by its letter, a memory point by its type, time and loop end — a memory cue and a memory loop at one position are two
 * entries (matched by the time alone, the loop replaced the cue and the next write-back deleted it: Addendum 58). Each entry
 * pairs with at most one entry of a tag (`taken`, one bit per entry: MDJ_CUES_MAX is 64). */
static inline int mdj_cues_twin(const mdj_cues_t*C,const mdj_cue_t*c,uint64_t taken){
  for(int i=0;i<C->n;i++){ const mdj_cue_t*o=&C->c[i]; if((taken>>i&1)||o->hot!=c->hot) continue;
    if(c->hot||(o->type==c->type&&o->time_ms==c->time_ms&&o->loop_ms==c->loop_ms)) return i; }
  return -1; }

/* parse one ANLZ file (.EXT first, then .DAT); call for both — PCO2 entries replace PCOB ones */
static inline int mdj_cues_load(mdj_cues_t*C,const uint8_t*d,long n){
  /* all offsets uint32 with subtract-form checks: `long` is 32-bit on arm-linux-musleabi and
   * the file comes from a USB stick (may be truncated or corrupt) */
  if(n<16||memcmp(d,"PMAI",4)) return -1; uint32_t N=(uint32_t)n;
  uint32_t off=cbe32(d+4); int added=0;
  while(off<=N-12&&off>=12){ const uint8_t*t=d+off; uint32_t tlh=cbe32(t+4),tlt=cbe32(t+8); if(tlt<12||tlt>N-off||tlh>tlt) break;
    int ext=!memcmp(t,"PCO2",4), old=!memcmp(t,"PCOB",4);
    if((ext||old)&&(tlt<0x14||tlh<0x14)) C->odd++;                                    /* a cue tag too short to read: a rewrite drops it */
    else if(ext||old){
      if(cbe32(t+0x0c)>1||(old?tlh!=24||cbe16(t+0x10)||cbe32(t+0x14)!=0xffffffffu:tlh!=20||cbe16(t+0x12))) C->odd++;   /* a header rekordbox does not write */
      uint32_t cnt=ext?cbe16(t+0x10):cbe16(t+0x12); uint32_t eo=tlh;                 /* entry offset within the tag */
      uint64_t taken=0; uint32_t k=0;                                                 /* the list's entries this tag paired with */
      for(;k<cnt;k++){
        if(eo>tlt-12) break; const uint8_t*e=t+eo; uint32_t el=cbe32(e+8); if(el<0x2c||el>tlt-eo) break;
        mdj_cue_t c; memset(&c,0,sizeof c); c.hot=(uint8_t)cbe32(e+0x0c); int cut=0;
        if(ext){ c.type=e[0x10]; c.time_ms=cbe32(e+0x14); c.loop_ms=cbe32(e+0x18); c.color_id=e[0x1c];
          c.loop_beats=cbe16(e+0x24); c.loop_den=cbe16(e+0x26); uint32_t lc=cbe32(e+0x28); uint32_t po=0x2c;
          if(lc>el-po) lc=0;                                                          /* (a comment past its entry: none read, counted below) */
          if(lc){ int o=0; uint32_t i=0; for(;i+1<lc&&o<(int)sizeof c.comment-4;i+=2){ uint32_t ch=cbe16(e+po+i); if(!ch)break;
              if(ch<0x80)c.comment[o++]=(char)ch; else if(ch<0x800){c.comment[o++]=(char)(0xC0|(ch>>6));c.comment[o++]=(char)(0x80|(ch&63));}
              else {c.comment[o++]=(char)(0xE0|(ch>>12));c.comment[o++]=(char)(0x80|((ch>>6)&63));c.comment[o++]=(char)(0x80|(ch&63));} } c.comment[o]=0;
            if(i+1<lc&&cbe16(e+po+i)){ C->lost++; cut=1; }                          /* text past the buffer: a write-back would cut it */
            po+=lc; }
          if(el-po>=4){ c.color_code=e[po]; c.r=e[po+1]; c.g=e[po+2]; c.b=e[po+3]; c.has_rgb=(c.r|c.g|c.b)!=0; }
        } else { c.type=e[0x1c]; c.time_ms=cbe32(e+0x20); c.loop_ms=cbe32(e+0x24); c.status=(uint8_t)cbe32(e+0x10); }   /* (el >= 0x2c: every field read is there) */
        if(c.type!=2) c.loop_ms=0;
        /* the entry a write-back would write for what was read, byte for byte (the PCPT's own tail: an unchanged entry keeps it) */
        if(!cut){ uint8_t x[MDJ_PCP2_MAX]; uint32_t xl=ext?mdj_pcp2_put(x,&c):mdj_pcpt_put(x,&c,el>=0x38?e+0x28:0); if(xl!=el||memcmp(x,e,el)) C->odd++; }
        int j=mdj_cues_twin(C,&c,taken);
        if(j>=0){ taken|=1ull<<j; if(ext){ uint8_t st=C->c[j].status; C->c[j]=c; C->c[j].status=st; } else if(c.status) C->c[j].status=c.status; }   /* PCO2 overrides a PCOB twin; the PCOB's status (active loop) is kept whichever file came first */
        else if(C->n<MDJ_CUES_MAX){ taken|=1ull<<C->n; C->c[C->n++]=c; added++; }
        else C->lost++;
        eo+=el; }
      if(k<cnt) C->odd+=(int)(cnt-k);                                                 /* the entries from one that does not parse on */
      else if(eo<tlt) C->odd++;                                                       /* bytes past the entries the count names */
    }
    off+=tlt; }
  return added;
}
/* default colours when the file carries none: hot cue green (1a ff 00) and loop orange (ff 8c 00)
 * are exactly what rekordbox 6 writes for its defaults, memory cues red-orange (CDJ look) */
#define MDJ_RGB_HOT   0x1a,0xff,0x00
#define MDJ_RGB_LOOP  0xff,0x8c,0x00
#define MDJ_RGB_MEM   0xff,0x46,0x32
#define MDJ_CCODE_HOT  0x16      /* rekordbox palette codes seen next to those RGB values */
#define MDJ_CCODE_LOOP 0x24
/* an ACTIVE LOOP (rekordbox: a memory loop flagged active; the CDJ engages it when the playhead reaches it) */
static inline int mdj_cue_active(const mdj_cue_t*c){ return c->hot==0&&c->type==2&&c->status==4; }
static inline void mdj_cue_rgb(const mdj_cue_t*c,uint8_t*r,uint8_t*g,uint8_t*b){
  if(c->has_rgb){ *r=c->r;*g=c->g;*b=c->b; return; }
  if(c->type==2){ *r=0xff;*g=0x8c;*b=0x00; } else if(c->hot){ *r=0x1a;*g=0xff;*b=0x00; } else { *r=0xff;*g=0x46;*b=0x32; }
}
#endif
