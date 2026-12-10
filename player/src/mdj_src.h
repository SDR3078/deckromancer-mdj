/* mdj_src.h — the audio source behind the PCM window: MP3 (mdj_mp3.h / libmad), WAV and AIFF
 * (own reader: 8/16/24/32-bit PCM and 32-bit float, mono/stereo, LE/BE, AIFF-C 'sowt'/'NONE'),
 * FLAC (dr_flac, integer s16 path only: no soft-float on the ARM926). One API for all of them,
 * the one mdj_pcm.h and the player use (Addendum 36):
 *   open(path, trim)  - sniffs the content, not the extension (rekordbox paths may lie)
 *   seek(pcm_frame)   - sample-accurate for every format
 *   decode(out, max)  - S16 stereo at the source rate; 0 at the end or on a read failure (io_error)
 *   offline / reopen  - the stick hot-plug protocol (Addendum 35) for every format
 * PCM axis: MP3 follows rekordbox's convention per mdj_mp3.h; WAV/AIFF/FLAC start at sample 0, which
 * is where rekordbox puts t=0 for lossless files (no encoder delay). Sources above 48 kHz play
 * through the clock's base ratio (mdj_engine.h): the window is sized in bytes, not seconds. Up to
 * 192 kHz (MDJ_SRC_MAX_RATE, Addendum 54); a file declaring more is refused at open.
 * Everything integer. */
#ifndef MDJ_SRC_H
#define MDJ_SRC_H
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mdj_mp3.h"
#include "mdj_fopen.h"
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_SIMD
#define DR_FLAC_BUFFER_SIZE 16384                                /* 4 KB default: 16 reads per seek on the box's USB; 16 KB: 7 */
#define DR_FLAC_MDJ_NO_METADATA_CALLBACK                         /* drflac_open has no metadata callback: its block readers are not built (dr_flac.h, MDJ) */
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"

enum { MDJ_SRC_NONE=0, MDJ_SRC_MP3=1, MDJ_SRC_WAV=2, MDJ_SRC_AIFF=3, MDJ_SRC_FLAC=4 };
#define MDJ_SRC_PCM_BUF 4096                                   /* frames per raw read (WAV/AIFF) */

typedef struct {
  int kind;
  mdj_mp3_t mp3;                                               /* MDJ_SRC_MP3 */
  struct {                                                     /* WAV / AIFF */
    FILE*f; long data_off; int64_t frames; int channels, bits, fmt /*1 PCM, 3 float*/, be; int block;
    uint8_t*raw;                                               /* MDJ_SRC_PCM_BUF frames of raw bytes */
  } pcm;
  struct {                                                     /* FLAC */
    FILE*f; long len; long base; drflac*fl; int chans; int16_t*tmp; uint32_t tmp_cap;   /* dr_flac decodes interleaved, all channels: converted to stereo here; base = bytes of ID3 tag in front of the stream (dr_flac is shown the stream from fLaC on: its 0.13.4 metadata reader assumes byte 42 after STREAMINFO), len = the stream's length */
    uint32_t reads, read_bytes;                                /* statistics: fread calls / bytes (seek cost without a seek table) */
    /* seeking (Addendum 36): most FLACs in a DJ library have no seek table (ffmpeg never writes one) and dr_flac's own search
     * then costs ~1.4 MB of reads per seek. This keeps a table of (sample, byte offset) pairs learned from every seek — frame
     * headers found by interpolation probes, 32 KB reads — and hands dr_flac a seek table around the target, so it only decodes
     * forward inside one frame. */
    struct { int64_t sample; long off; } pt[512]; int npt; int fixed; uint32_t blocksize; long first; uint8_t*probe;
    drflac_seekpoint sp[3];
  } flac;
  uint32_t rate, channels; int64_t total;                      /* PCM frames on the source's axis */
  int64_t pos;                                                 /* the frame the next decode() returns */
  volatile int offline; int io_error; int resync;              /* see mdj_mp3.h; mirrored from the MP3 decoder for kind MP3 */
  int bits;                                                    /* source sample width (16 for MP3), for the log line */
  char kase;                                                   /* MP3: A-D (mdj_mp3.h); W (WAV) I (AIFF) F (FLAC) */
} mdj_src_t;

/* ---- little helpers ---- */
static inline uint32_t src_le32(const uint8_t*p){ return p[0]|(p[1]<<8)|(p[2]<<16)|((uint32_t)p[3]<<24); }
static inline uint16_t src_le16(const uint8_t*p){ return (uint16_t)(p[0]|(p[1]<<8)); }
static inline uint32_t src_be32(const uint8_t*p){ return ((uint32_t)p[0]<<24)|(p[1]<<16)|(p[2]<<8)|p[3]; }
static inline uint16_t src_be16(const uint8_t*p){ return (uint16_t)((p[0]<<8)|p[1]); }
/* IEEE float32 bits -> s16, in integers (the box has no FPU): clamp to +-1.0 */
static inline int16_t src_f32_to_s16(uint32_t u){
  int e=(int)((u>>23)&0xff)-127; uint32_t m=(u&0x7fffff)|0x800000; int neg=(int)(u>>31);
  if(e<-16) return 0; if(e>=0) return neg?-32768:32767;                        /* |x| >= 1.0 */
  /* value = m * 2^(e-23); as s16: value * 32768 = m * 2^(e-8) */
  int sh=8-e; uint32_t v=sh>=32?0:(m>>sh); if(v>32767) v=32767; return (int16_t)(neg?-(int32_t)v:(int32_t)v);
}
/* AIFF 80-bit extended sample rate -> integer Hz */
static inline uint32_t src_ext80(const uint8_t*p){
  int exp=(int)(((p[0]&0x7f)<<8)|p[1])-16383; uint64_t mant=((uint64_t)src_be32(p+2)<<32)|src_be32(p+6);
  if(exp<0||exp>62) return 0; int sh=63-exp; uint64_t v=sh>=64?0:(mant>>sh); uint64_t rem=sh>0&&sh<64?(mant>>(sh-1))&1:0; return (uint32_t)(v+rem);
}

/* ---- WAV / AIFF ---- */
static inline int src_pcm_open_wav(mdj_src_t*s,FILE*f,long len,long start){
  uint8_t h[64]; if(fseek(f,start,SEEK_SET)||fread(h,1,12,f)!=12||memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4)) return -1;
  long off=start+12; int have_fmt=0; long data_off=-1; uint32_t data_len=0; int ch=0,bits=0,fmt=0,block=0; uint32_t rate=0;
  while(off+8<=len){ if(fseek(f,off,SEEK_SET)||fread(h,1,8,f)!=8) break; uint32_t cl=src_le32(h+4);
    if(!memcmp(h,"fmt ",4)){ uint8_t fm[40]; size_t n=cl<40?cl:40; if(fread(fm,1,n,f)!=n) return -1; fmt=src_le16(fm); ch=src_le16(fm+2); rate=src_le32(fm+4); block=src_le16(fm+12); bits=src_le16(fm+14);
      if(fmt==0xfffe&&n>=26) fmt=src_le16(fm+24);                                  /* WAVE_FORMAT_EXTENSIBLE: the sub-format's first two bytes */
      have_fmt=1; }
    else if(!memcmp(h,"data",4)){ data_off=off+8; data_len=cl; if(data_len==0xffffffffu||(long)data_len>len-data_off) data_len=(uint32_t)(len-data_off); break; }
    off+=8+(long)cl+(cl&1); }
  if(!have_fmt||data_off<0||ch<1||rate<8000||!(fmt==1||fmt==3)) return -1;
  if(fmt==1&&!(bits==8||bits==16||bits==24||bits==32)) return -1; if(fmt==3&&bits!=32) return -1;
  if(block<=0) block=ch*(bits/8); if(block!=ch*(bits/8)) return -1;
  s->pcm.f=f; s->pcm.data_off=data_off; s->pcm.frames=(int64_t)(data_len/(uint32_t)block); s->pcm.channels=ch; s->pcm.bits=bits; s->pcm.fmt=fmt; s->pcm.be=0; s->pcm.block=block;
  s->rate=rate; s->channels=(uint32_t)ch; s->total=s->pcm.frames; s->bits=bits; s->kase='W'; return 0;
}
static inline int src_pcm_open_aiff(mdj_src_t*s,FILE*f,long len,long start){
  uint8_t h[64]; if(fseek(f,start,SEEK_SET)||fread(h,1,12,f)!=12||memcmp(h,"FORM",4)||(memcmp(h+8,"AIFF",4)&&memcmp(h+8,"AIFC",4))) return -1;
  int aifc=!memcmp(h+8,"AIFC",4); long off=start+12; int have_comm=0; long data_off=-1; int64_t frames=0; int ch=0,bits=0,be=1; uint32_t rate=0; uint32_t ssnd_len=0;
  while(off+8<=len){ if(fseek(f,off,SEEK_SET)||fread(h,1,8,f)!=8) break; uint32_t cl=src_be32(h+4);
    if(!memcmp(h,"COMM",4)){ uint8_t cm[26]; size_t n=cl<26?cl:26; if(n<18||fread(cm,1,n,f)!=n) return -1; ch=src_be16(cm); frames=src_be32(cm+2); bits=src_be16(cm+6); rate=src_ext80(cm+8);
      if(aifc&&n>=22){ if(!memcmp(cm+18,"sowt",4)) be=0; else if(memcmp(cm+18,"NONE",4)) return -1; }   /* AIFF-C: 'sowt' = little-endian PCM (Apple), 'NONE' = big-endian; anything else is compressed */
      have_comm=1; }
    else if(!memcmp(h,"SSND",4)){ uint8_t sh[8]; if(fread(sh,1,8,f)!=8) return -1; uint32_t o=src_be32(sh); data_off=off+8+8+(long)o; ssnd_len=cl>8+o?cl-8-o:0; break; }
    off+=8+(long)cl+(cl&1); }
  if(!have_comm||data_off<0||ch<1||rate<8000||!(bits==8||bits==16||bits==24||bits==32)) return -1;
  int block=ch*(bits/8); int64_t avail=(len-data_off)/block; if(frames>avail) frames=avail; if(ssnd_len&&(int64_t)(ssnd_len/(uint32_t)block)<frames) frames=ssnd_len/(uint32_t)block;
  s->pcm.f=f; s->pcm.data_off=data_off; s->pcm.frames=frames; s->pcm.channels=ch; s->pcm.bits=bits; s->pcm.fmt=1; s->pcm.be=be; s->pcm.block=block;
  s->rate=rate; s->channels=(uint32_t)ch; s->total=frames; s->bits=bits; s->kase='I'; return 0;
}
/* raw frames at `pos` -> S16 stereo, one read of up to MDJ_SRC_PCM_BUF frames; returns frames (0: end or io_error) */
static inline uint32_t src_pcm_decode1(mdj_src_t*s,int16_t*out,uint32_t max){
  if(s->offline){ s->io_error=1; return 0; }
  if(s->pos>=s->total) return 0; if(!s->pcm.raw){ s->pcm.raw=(uint8_t*)malloc((size_t)MDJ_SRC_PCM_BUF*(size_t)s->pcm.block); if(!s->pcm.raw) return 0; }
  uint32_t n=max; if(n>MDJ_SRC_PCM_BUF) n=MDJ_SRC_PCM_BUF; if((int64_t)n>s->total-s->pos) n=(uint32_t)(s->total-s->pos);
  if(fseek(s->pcm.f,s->pcm.data_off+(long)(s->pos*s->pcm.block),SEEK_SET)){ s->io_error=1; return 0; }
  size_t got; MDJ_SRC_IO(got=fread(s->pcm.raw,(size_t)s->pcm.block,n,s->pcm.f)); if(got<n){ s->io_error=1; if(!got) return 0; n=(uint32_t)got; }   /* a short read is the device: deliver what came, flag it */
  else s->io_error=0;
  int ch=s->pcm.channels, bps=s->pcm.bits/8, be=s->pcm.be; const uint8_t*r=s->pcm.raw;
  for(uint32_t i=0;i<n;i++,r+=s->pcm.block){ int16_t l,rr; const uint8_t*p0=r; const uint8_t*p1=ch>1?r+bps:r;
    #define SRC_S16(p,v) do{ if(s->pcm.fmt==3){ v=src_f32_to_s16(be?src_be32(p):src_le32(p)); } \
      else if(bps==1){ v=(int16_t)(s->kind==MDJ_SRC_AIFF?((int)(int8_t)(p)[0]<<8):(((int)(p)[0]-128)<<8)); } /* AIFF 8-bit is signed, WAV 8-bit unsigned */ \
      else if(bps==2){ v=(int16_t)(be?src_be16(p):src_le16(p)); } \
      else if(bps==3){ v=(int16_t)(be?(((p)[0]<<8)|(p)[1]):(((p)[2]<<8)|(p)[1])); } \
      else { v=(int16_t)((be?src_be32(p):src_le32(p))>>16); } }while(0)
    SRC_S16(p0,l); SRC_S16(p1,rr);
    #undef SRC_S16
    out[i*2]=l; out[i*2+1]=rr; }
  s->pos+=n; return n;
}
/* ... and as many reads as `max` needs (the window's back-fill wants its whole chunk, like the MP3 decoder delivers) */
static inline uint32_t src_pcm_decode(mdj_src_t*s,int16_t*out,uint32_t max){
  uint32_t done=0; while(done<max){ uint32_t n=src_pcm_decode1(s,out+done*2,max-done); if(!n) break; done+=n; if(s->io_error) break; } return done;
}

/* ---- FLAC (dr_flac over our FILE*, so offline/reopen behave like the others) ---- */
/* dr_flac's view of the file is the stream from the fLaC marker on: positions are translated by `base` here */
static size_t src_flac_read(void*u,void*buf,size_t n){ mdj_src_t*s=(mdj_src_t*)u; if(s->offline||!s->flac.f){ s->io_error=1; return 0; } size_t g; MDJ_SRC_IO(g=fread(buf,1,n,s->flac.f)); s->flac.reads++; s->flac.read_bytes+=(uint32_t)g; if(g<n&&!feof(s->flac.f)) s->io_error=1; return g; }
static drflac_bool32 src_flac_cb_seek(void*u,int off,drflac_seek_origin o){ mdj_src_t*s=(mdj_src_t*)u; if(s->offline||!s->flac.f) return DRFLAC_FALSE;
  if(o==DRFLAC_SEEK_END){ if(off>0) return DRFLAC_FALSE; return fseek(s->flac.f,s->flac.base+s->flac.len+off,SEEK_SET)==0; }
  long cur=o==DRFLAC_SEEK_CUR?ftell(s->flac.f)-s->flac.base:0; if(cur<0) return DRFLAC_FALSE; long to=cur+off; if(to>s->flac.len) return DRFLAC_FALSE; return fseek(s->flac.f,s->flac.base+to,SEEK_SET)==0; }
static drflac_bool32 src_flac_tell(void*u,drflac_int64*c){ mdj_src_t*s=(mdj_src_t*)u; if(!s->flac.f) return DRFLAC_FALSE; long p=ftell(s->flac.f); if(p<0) return DRFLAC_FALSE; *c=p-s->flac.base; return DRFLAC_TRUE; }
#ifndef MDJ_FLAC_PROBE
#define MDJ_FLAC_PROBE (16*1024)
#endif
static inline uint8_t src_crc8(const uint8_t*d,int n){ uint8_t c=0; for(int i=0;i<n;i++){ c^=d[i]; for(int b=0;b<8;b++) c=(uint8_t)((c&0x80)?(c<<1)^0x07:(c<<1)); } return c; }
/* parse a FLAC frame header at d (n bytes available): returns the header length, or 0; *sample = first PCM frame of the frame */
static inline int src_flac_hdr(const mdj_src_t*s,const uint8_t*d,int n,int64_t*sample){
  if(n<6||d[0]!=0xff||(d[1]&0xfe)!=0xf8) return 0; int variable=d[1]&1; int bs=d[2]>>4, sr=d[2]&15, ca=d[3]>>4, ss=(d[3]>>1)&7;
  if(bs==0||sr==15||ca>10||ss==3||(d[3]&1)) return 0;
  int i=4; uint64_t num; int extra; uint8_t c=d[i];
  if(c<0x80){ num=c; extra=0; } else if((c&0xe0)==0xc0){ num=c&0x1f; extra=1; } else if((c&0xf0)==0xe0){ num=c&0x0f; extra=2; } else if((c&0xf8)==0xf0){ num=c&7; extra=3; }
  else if((c&0xfc)==0xf8){ num=c&3; extra=4; } else if((c&0xfe)==0xfc){ num=c&1; extra=5; } else if(c==0xfe){ num=0; extra=6; } else return 0;
  i++; for(int k=0;k<extra;k++){ if(i>=n||(d[i]&0xc0)!=0x80) return 0; num=(num<<6)|(d[i]&0x3f); i++; }
  uint32_t blk=0; if(bs==1) blk=192; else if(bs>=2&&bs<=5) blk=576u<<(bs-2); else if(bs==6){ if(i+1>n) return 0; blk=d[i]+1; i++; } else if(bs==7){ if(i+2>n) return 0; blk=((d[i]<<8)|d[i+1])+1; i+=2; } else blk=256u<<(bs-8);
  if(sr==12) i++; else if(sr==13||sr==14) i+=2; if(i+1>n) return 0;
  if(src_crc8(d,i)!=d[i]) return 0;
  if(s->flac.fixed&&blk!=s->flac.blocksize&&!variable){ /* the last frame of a fixed-blocksize stream may be shorter: still frame-numbered */ }
  *sample=variable?(int64_t)num:(int64_t)num*(int64_t)s->flac.blocksize; if(*sample>s->total) return 0; return i+1;
}
/* the first frame header at or after byte offset `at` (within MDJ_FLAC_PROBE bytes): its sample + offset */
static inline int src_flac_probe(mdj_src_t*s,long at,int64_t*sample,long*off){
  if(!s->flac.probe){ s->flac.probe=(uint8_t*)malloc(MDJ_FLAC_PROBE); if(!s->flac.probe) return -1; }
  if(at<s->flac.first) at=s->flac.first; if(at>=s->flac.len) return -1;
  long keep=ftell(s->flac.f);                                                     /* dr_flac's stream position: its fast paths (same frame, frame 0) do not re-seek, so put it back */
  if(fseek(s->flac.f,s->flac.base+at,SEEK_SET)) return -1; size_t n; MDJ_SRC_IO(n=fread(s->flac.probe,1,MDJ_FLAC_PROBE,s->flac.f)); s->flac.reads++; s->flac.read_bytes+=(uint32_t)n;
  if(keep>=0) fseek(s->flac.f,keep,SEEK_SET);
  if(n<16) return -1;
  for(size_t i=0;i+16<=n;i++){ if(s->flac.probe[i]!=0xff) continue; int64_t sm; if(src_flac_hdr(s,s->flac.probe+i,(int)(n-i),&sm)){ *sample=sm; *off=at+(long)i; return 0; } }
  return -1;
}
static inline void src_flac_learn(mdj_src_t*s,int64_t sample,long off){
  int n=s->flac.npt; int i=0; while(i<n&&s->flac.pt[i].sample<sample) i++;
  if(i<n&&s->flac.pt[i].sample==sample) return; if(n>=(int)(sizeof s->flac.pt/sizeof s->flac.pt[0])) return;
  memmove(&s->flac.pt[i+1],&s->flac.pt[i],(size_t)(n-i)*sizeof s->flac.pt[0]); s->flac.pt[i].sample=sample; s->flac.pt[i].off=off; s->flac.npt=n+1;
}
/* seek: interpolation probes until the frame holding `target` is known, then dr_flac with a seek table of that frame and the next known one */
static inline int src_flac_seek(mdj_src_t*s,int64_t target){
  drflac*fl=s->flac.fl; uint32_t blk=s->flac.blocksize?s->flac.blocksize:fl->maxBlockSizeInPCMFrames;
  for(int iter=0;iter<8;iter++){
    int lo=-1,hi=-1; for(int i=0;i<s->flac.npt;i++){ if(s->flac.pt[i].sample<=target) lo=i; else { hi=i; break; } }
    if(lo<0) break;
    if(hi>=0&&s->flac.pt[hi].sample==s->flac.pt[lo].sample+ (int64_t)blk) break;                /* lo's frame is the one (its successor is known) */
    if(hi<0) break;
    int64_t ss=s->flac.pt[hi].sample-s->flac.pt[lo].sample; long sb=s->flac.pt[hi].off-s->flac.pt[lo].off; if(ss<=0||sb<=0) break;
    if(target-s->flac.pt[lo].sample<(int64_t)blk&&s->flac.pt[lo].sample>0) break;              /* close enough: lo's frame holds it or the one after */
    /* lo.off + sb * (target - lo.sample) / ss, without a 128-bit product: sb < 2^31, (target-lo) < 2^31 -> use the ratio in Q20 */
    int64_t ratio_q20=((int64_t)sb<<20)/ss; long guess=s->flac.pt[lo].off+(long)((ratio_q20*(target-s->flac.pt[lo].sample))>>20); long frame_bytes=(long)((ratio_q20*blk)>>20); guess-=frame_bytes+1024;
    if(guess<=s->flac.pt[lo].off) guess=s->flac.pt[lo].off+1; if(guess>=s->flac.pt[hi].off) break;
    int64_t ps; long po; if(src_flac_probe(s,guess,&ps,&po)||po>=s->flac.pt[hi].off){ break; } src_flac_learn(s,ps,po);
    if(ps<=target&&target<ps+(int64_t)blk) break;
  }
  /* the seek table for dr_flac: the best frame at/before the target, and the next known frame (so its search space is one frame) */
  int lo=-1,hi=-1; for(int i=0;i<s->flac.npt;i++){ if(s->flac.pt[i].sample<=target) lo=i; else { hi=i; break; } }
  int n=0; if(lo>=0&&s->flac.pt[lo].off>=s->flac.first){ s->flac.sp[n].firstPCMFrame=(drflac_uint64)s->flac.pt[lo].sample; s->flac.sp[n].flacFrameOffset=(drflac_uint64)(s->flac.pt[lo].off-s->flac.first); s->flac.sp[n].pcmFrameCount=(drflac_uint16)blk; n++;
    if(hi>=0){ s->flac.sp[n].firstPCMFrame=(drflac_uint64)s->flac.pt[hi].sample; s->flac.sp[n].flacFrameOffset=(drflac_uint64)(s->flac.pt[hi].off-s->flac.first); s->flac.sp[n].pcmFrameCount=(drflac_uint16)blk; n++; } }
  fl->pSeekpoints=n?s->flac.sp:NULL; fl->seekpointCount=(drflac_uint32)n;
  drflac_bool32 ok=drflac_seek_to_pcm_frame(fl,(drflac_uint64)target);
  if(!ok){ fl->pSeekpoints=NULL; fl->seekpointCount=0; ok=drflac_seek_to_pcm_frame(fl,(drflac_uint64)target); }   /* dr_flac's own search as the fallback */
  return ok?0:-1;
}
static inline int src_flac_open(mdj_src_t*s,FILE*f,long len,long base){
  s->flac.f=f; s->flac.base=base; s->flac.len=len-base; if(fseek(f,base,SEEK_SET)) return -1;
  drflac*fl=drflac_open(src_flac_read,src_flac_cb_seek,src_flac_tell,s,NULL); if(!fl) return -1;
  if(fl->channels<1||fl->sampleRate<8000||fl->totalPCMFrameCount==0){ drflac_close(fl); return -1; }
  s->flac.fl=fl; s->flac.chans=fl->channels; s->flac.tmp_cap=4096; s->flac.tmp=(int16_t*)malloc((size_t)s->flac.tmp_cap*(size_t)s->flac.chans*2); if(!s->flac.tmp){ drflac_close(fl); return -1; }
  s->rate=fl->sampleRate; s->channels=fl->channels; s->total=(int64_t)fl->totalPCMFrameCount; s->bits=fl->bitsPerSample; s->kase='F'; s->io_error=0;
  s->flac.first=(long)fl->firstFLACFramePosInBytes; s->flac.blocksize=fl->maxBlockSizeInPCMFrames; s->flac.fixed=1;   /* (a variable-blocksize stream carries sample numbers in its headers: handled in src_flac_hdr) */
  s->flac.npt=0; src_flac_learn(s,0,s->flac.first); src_flac_learn(s,s->total,s->flac.len);                        /* the first frame and the end sentinel (stream offsets) */
  fl->pSeekpoints=NULL; fl->seekpointCount=0;                                                                       /* a file's own table is ignored: ours is exact where it matters */
  return 0;
}
static inline uint32_t src_flac_decode1(mdj_src_t*s,int16_t*out,uint32_t max){
  if(s->offline){ s->io_error=1; return 0; } if(s->pos>=s->total) return 0;
  uint32_t n=max; if(s->flac.chans!=2&&n>s->flac.tmp_cap) n=s->flac.tmp_cap; if((int64_t)n>s->total-s->pos) n=(uint32_t)(s->total-s->pos);
  s->io_error=0; drflac_uint64 got=drflac_read_pcm_frames_s16(s->flac.fl,n,s->flac.chans==2?out:s->flac.tmp);
  if(got==0){ if(!s->io_error&&s->pos<s->total) s->io_error=1; return 0; }                       /* short of the end without a read error: treat as one (corrupt or truncated; retried, never "the end") */
  if(s->flac.chans!=2){ const int16_t*t=s->flac.tmp; for(drflac_uint64 i=0;i<got;i++){ int16_t l=t[i*s->flac.chans]; int16_t r=s->flac.chans>1?t[i*s->flac.chans+1]:l; out[i*2]=l; out[i*2+1]=r; } }
  s->pos+=(int64_t)got; return (uint32_t)got;
}
static inline uint32_t src_flac_decode(mdj_src_t*s,int16_t*out,uint32_t max){
  uint32_t done=0; while(done<max){ uint32_t n=src_flac_decode1(s,out+done*2,max-done); if(!n) break; done+=n; if(s->io_error) break; } return done;
}

/* ---- the common API ---- */
static inline void mdj_src_close(mdj_src_t*s){
  if(!s) return;
  if(s->kind==MDJ_SRC_MP3) mdj_mp3_close(&s->mp3);
  if(s->kind==MDJ_SRC_WAV||s->kind==MDJ_SRC_AIFF){ if(s->pcm.f) fclose(s->pcm.f); free(s->pcm.raw); }
  if(s->kind==MDJ_SRC_FLAC){ if(s->flac.fl){ s->flac.fl->pSeekpoints=NULL; s->flac.fl->seekpointCount=0; drflac_close(s->flac.fl); } if(s->flac.f) fclose(s->flac.f); free(s->flac.tmp); free(s->flac.probe); }
  memset(s,0,sizeof *s);
}
static inline int mdj_src_sniff(const uint8_t*h){
  if(!memcmp(h,"RIFF",4)&&!memcmp(h+8,"WAVE",4)) return MDJ_SRC_WAV;
  if(!memcmp(h,"FORM",4)&&(!memcmp(h+8,"AIFF",4)||!memcmp(h+8,"AIFC",4))) return MDJ_SRC_AIFF;
  if(!memcmp(h,"fLaC",4)) return MDJ_SRC_FLAC;
  return MDJ_SRC_MP3;                                          /* a frame sync, or nothing we know: mdj_mp3_open decides */
}
/* an ID3v2 tag in front of anything (taggers put them on FLAC and even WAV/AIFF; the FLAC spec says to skip them): its total size, else 0 */
static inline long mdj_src_id3_len(const uint8_t*h){
  if(memcmp(h,"ID3",3)||h[3]==0xff||h[4]==0xff||(h[6]|h[7]|h[8]|h[9])&0x80) return 0;
  long sz=((long)(h[6]&0x7f)<<21)|((long)(h[7]&0x7f)<<14)|((long)(h[8]&0x7f)<<7)|(h[9]&0x7f); return 10+sz+((h[5]&0x10)?10:0);
}
/* The highest sample rate the player takes (Addendum 54). Above it nothing fits the box: a 24/192 FLAC already decodes at
 * 42 M instructions a second (an MP3 at 20 M), and a rate field of millions is a damaged header whose arithmetic would
 * wrap in the window and the clock. Refused at open, like a file that is not audio. */
#define MDJ_SRC_MAX_RATE 192000
#define MDJ_SRC_ERR_RATE (-2)                                  /* mdj_src_open: the file is audio, at a rate above MDJ_SRC_MAX_RATE */
/* the first bytes of an open file -> its kind (-1: unreadable); *len = its length, *skip = an ID3v2 tag in front (looked past) */
static inline int src_sniff_open(FILE*f,long*len,long*skip){
  uint8_t h[12]; if(fread(h,1,12,f)!=12) return -1; fseek(f,0,SEEK_END); *len=ftell(f);
  *skip=mdj_src_id3_len(h); if(*skip&&*skip+12<=*len){ if(fseek(f,*skip,SEEK_SET)||fread(h,1,12,f)!=12) return -1; }   /* look past the tag */
  return mdj_src_sniff(h);
}
static inline int mdj_src_open_any(mdj_src_t*s,const char*path,int trim){
  memset(s,0,sizeof *s);
  FILE*f=mdj_fopen(path,"rb"); if(!f) return -1; long len=0,skip=0; int kind=src_sniff_open(f,&len,&skip); if(kind<0){ fclose(f); return -1; }
  int r=-1;
  if(kind==MDJ_SRC_MP3){ fclose(f); r=mdj_mp3_open(&s->mp3,path,trim); if(r==0){ s->kind=kind; s->rate=s->mp3.rate; s->channels=s->mp3.channels; s->total=s->mp3.total; s->bits=16; s->kase=s->mp3.kase; } return r; }
  if(kind==MDJ_SRC_WAV) r=src_pcm_open_wav(s,f,len,skip); else if(kind==MDJ_SRC_AIFF) r=src_pcm_open_aiff(s,f,len,skip); else r=src_flac_open(s,f,len,skip);
  if(r){ fclose(f); memset(s,0,sizeof *s); return -1; }
  s->kind=kind; s->pos=0; return 0;
}
static inline int mdj_src_open(mdj_src_t*s,const char*path,int trim){
  int r=mdj_src_open_any(s,path,trim); if(r) return r;
  if(s->rate<8000||s->rate>MDJ_SRC_MAX_RATE){ mdj_src_close(s); return MDJ_SRC_ERR_RATE; }   /* (the readers refuse < 8 kHz already) */
  return 0;
}
/* the rate a WAV, AIFF or FLAC file declares, from its header through ONE open (the player asks before it unloads the playing
 * track; over LINK each open is a connection); 0 for an MP3 — its rates stop at 48 kHz, so a .mp3 path is not even opened (a
 * file that lies with that extension is still refused by mdj_src_open) — or a file that does not open */
static inline uint32_t mdj_src_rate_of(const char*path){
  size_t pl=strlen(path); if(pl>=4&&path[pl-4]=='.'&&(path[pl-3]|32)=='m'&&(path[pl-2]|32)=='p'&&path[pl-1]=='3') return 0;
  FILE*f=mdj_fopen(path,"rb"); if(!f) return 0; long len=0,skip=0; int kind=src_sniff_open(f,&len,&skip);
  if(kind!=MDJ_SRC_WAV&&kind!=MDJ_SRC_AIFF&&kind!=MDJ_SRC_FLAC){ fclose(f); return 0; }
  mdj_src_t t; memset(&t,0,sizeof t); int r=kind==MDJ_SRC_WAV?src_pcm_open_wav(&t,f,len,skip):kind==MDJ_SRC_AIFF?src_pcm_open_aiff(&t,f,len,skip):src_flac_open(&t,f,len,skip);
  if(r){ fclose(f); return 0; }
  t.kind=kind; uint32_t rate=t.rate; mdj_src_close(&t); return rate;   /* (closes f) */
}
static inline int mdj_src_seek(mdj_src_t*s,int64_t pcm){
  if(pcm<0) pcm=0; if(pcm>s->total) pcm=s->total;
  switch(s->kind){
    case MDJ_SRC_MP3: { int r=mdj_mp3_seek(&s->mp3,pcm); s->pos=s->mp3.pos; s->io_error=s->mp3.io_error; return r; }
    case MDJ_SRC_WAV: case MDJ_SRC_AIFF: s->pos=pcm; return 0;                     /* a byte offset: nothing to do until the read */
    case MDJ_SRC_FLAC: { if(s->offline){ s->io_error=1; s->pos=pcm; return -1; } s->io_error=0;
      if(src_flac_seek(s,pcm)){ s->io_error=1; s->pos=pcm; return -1; } s->pos=pcm; return 0; }
    default: return -1; }
}
static inline uint32_t mdj_src_decode(mdj_src_t*s,int16_t*out,uint32_t max){
  if(s->resync){ s->resync=0; int64_t at=s->pos; if(mdj_src_seek(s,at)) return 0; }
  switch(s->kind){
    case MDJ_SRC_MP3: { s->mp3.offline=s->offline; uint32_t n=mdj_mp3_decode(&s->mp3,out,max); s->pos=s->mp3.pos; s->io_error=s->mp3.io_error; return n; }
    case MDJ_SRC_WAV: case MDJ_SRC_AIFF: return src_pcm_decode(s,out,max);
    case MDJ_SRC_FLAC: return src_flac_decode(s,out,max);
    default: return 0; }
}
/* the stick is gone / back (Addendum 35) */
static inline void mdj_src_offline(mdj_src_t*s,int off){ s->offline=off; if(s->kind==MDJ_SRC_MP3) s->mp3.offline=off; }
static inline int mdj_src_reopen(mdj_src_t*s,const char*path){
  if(s->kind==MDJ_SRC_MP3){ int r=mdj_mp3_reopen(&s->mp3,path); if(r==0){ s->offline=0; s->io_error=0; } return r; }
  FILE*f=mdj_fopen(path,"rb"); if(!f) return -1;
  if(s->kind==MDJ_SRC_FLAC){
    /* dr_flac's decoder state (cache, current frame) belongs to the old stream: a fresh decoder on the new file, the learned seek points stay */
    if(s->flac.f) fclose(s->flac.f); s->flac.f=f; s->offline=0; s->io_error=0;
    if(s->flac.fl){ s->flac.fl->pSeekpoints=NULL; s->flac.fl->seekpointCount=0; drflac_close(s->flac.fl); s->flac.fl=NULL; }
    fseek(f,s->flac.base,SEEK_SET); drflac*fl=drflac_open(src_flac_read,src_flac_cb_seek,src_flac_tell,s,NULL);
    if(!fl||fl->sampleRate!=s->rate||fl->channels!=s->channels||(int64_t)fl->totalPCMFrameCount!=s->total){ if(fl) drflac_close(fl); s->offline=1; return -1; }   /* not the same file */
    s->flac.fl=fl; }
  else { if(s->pcm.f) fclose(s->pcm.f); s->pcm.f=f; }
  s->offline=0; s->io_error=0; s->resync=1; return 0;                          /* the next decode re-seeks to the position it was at */
}
static inline const char* mdj_src_name(int kind){ return kind==MDJ_SRC_MP3?"MP3":kind==MDJ_SRC_WAV?"WAV":kind==MDJ_SRC_AIFF?"AIFF":kind==MDJ_SRC_FLAC?"FLAC":"?"; }
/* the formats rekordbox exports that this player does not play (yet): AAC in .m4a/.mp4/.aac */
static inline int mdj_src_unsupported_ext(const char*path){
  const char*e=strrchr(path,'.'); if(!e) return 0; e++;
  static const char*bad[]={"m4a","M4A","mp4","MP4","aac","AAC","m4p","M4P",0};
  for(int i=0;bad[i];i++) if(!strcmp(e,bad[i])) return 1; return 0;
}
#endif
