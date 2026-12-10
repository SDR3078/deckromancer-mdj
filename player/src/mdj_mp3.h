/* mdj_mp3.h — MP3 source for the player: libmad (fixed point, GPL) + a frame index for
 * sample-accurate seeks + the rekordbox time-axis convention.
 *
 *  - open: skips ID3v2, finds the first frame, parses a Xing/Info + LAME tag if present
 *    (enc_delay/padding, CRC validity -> case A/B/C/D as in native/mp3_align.c), then scans
 *    every frame header once to build the index (byte offset of each MP3 frame; ~4 B per
 *    frame, 64 KB for a 7-min track; a header scan, no decoding: ~1 s of USB reading).
 *  - the PCM axis (`trim`), measured on real exports (Addendum 27, native/mp3_align + the
 *    waveform/beat cross-correlation): rekordbox 6 puts t=0 at the FIRST FRAME when there is no
 *    Xing/Info frame (case A) or when the Xing frame carries a LAME tag with a valid CRC
 *    (case D — the control frame is decoded as 26 ms of silence, nothing is trimmed), and at
 *    the SECOND frame when the Xing/Info frame has no valid LAME tag (cases B/C). That is
 *    MDJ_MP3_TRIM_REKORDBOX, the default. MDJ_MP3_TRIM_GAPLESS skips the control frame and
 *    trims enc_delay+529 / padding (what a gapless player does — NOT rekordbox's axis);
 *    MDJ_MP3_TRIM_CTRL always skips the control frame (the old default); MDJ_MP3_TRIM_RAW
 *    never skips anything.
 *  - seek(pcm_frame): jumps to the MP3 frame containing it, decodes MDJ_MP3_WARMUP frames
 *    before it (bit reservoir) and discards, then discards the in-frame remainder, so the
 *    next decode() returns exactly pcm_frame first. Sample-accurate for CBR and VBR.
 *  - decode(out, max): appends S16 stereo (mono is duplicated) frames; returns 0 at the end.
 * Everything integer; libmad's FPM_ARM build needs no soft-float. */
#ifndef MDJ_MP3_H
#define MDJ_MP3_H
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mp3/mad.h"
#include "mdj_fopen.h"

#define MDJ_MP3_BUF   (32*1024)
#ifndef MDJ_SRC_IO
#define MDJ_SRC_IO(stmt) do{ stmt; }while(0)   /* a read of the source's file (test player 6f: mdj_player.c times them for the per-frame record, mdj_framerec.h) */
#endif
#define MDJ_MP3_WARMUP 3                 /* minimum frames decoded+discarded before a seek target (overlap state) */
#define MDJ_MP3_WARMUP_MAX 12            /* ... and as many as it takes to cover 511 reservoir bytes, up to this */
enum { MDJ_MP3_TRIM_REKORDBOX=0, MDJ_MP3_TRIM_GAPLESS=1, MDJ_MP3_TRIM_CTRL=2, MDJ_MP3_TRIM_RAW=3 };
#define MDJ_MP3_TRIM_NONE MDJ_MP3_TRIM_CTRL   /* old name: control frame skipped, no delay trim */

typedef struct {
  FILE*f; long file_len;
  uint8_t*buf; size_t buf_len; long buf_file_pos;         /* read buffer + where buf[0] sits in the file */
  struct mad_stream stream; struct mad_frame frame; struct mad_synth synth;
  uint32_t rate, channels, spf;                          /* samples per MP3 frame: 1152 (MPEG-1) / 576 (MPEG-2) */
  long data_start, data_end;                             /* first audio frame (after Xing) .. before ID3v1/APE */
  int has_xing, has_lame, lame_crc_ok, enc_delay, enc_padding; char kase; char encoder[10]; int ctrl_len, ctrl_skipped; int trim;
  uint32_t*index; uint32_t nframes;                      /* byte offset of every MP3 frame */
  uint32_t index_cap;                                    /* entries allocated: sized from the Xing count or the first frame, grown, then
                                                            trimmed to nframes (Addendum 54: under mlockall every allocated page is RAM) */
  uint32_t index_cap0;                                   /* the first allocation's entries (src_test checks it is not the worst case) */
  uint32_t skip;                                         /* raw samples dropped at the start (trim) */
  int64_t  total;                                        /* PCM frames on our axis */
  int64_t  pos;                                          /* PCM frame returned by the next decode() */
  uint32_t cur_frame;                                    /* next MP3 frame to decode */
  uint32_t pend_discard;                                 /* samples to drop from the next decoded frame (seek remainder) */
  int      synth_valid;
  int16_t  fbuf[1152*2]; uint32_t fbuf_n, fbuf_off;      /* decoded frame not yet handed out */
  volatile int offline;                                  /* the stick is gone: reads fail at once instead of hitting a dead device (Addendum 35) */
  int      io_error;                                     /* the last read failed (offline or short): NOT the end of the track, retry later */
  int      resync;                                       /* after a reopen: re-seek to `pos` first, so the bit reservoir is rebuilt from the file */
} mdj_mp3_t;

/* ---- header parsing ---- */
__attribute__((noinline,unused)) static int mdj_mp3_hdr(const uint8_t*h,uint32_t*rate,int*mpeg1,int*chans,uint32_t*spf){
  if(h[0]!=0xff||(h[1]&0xe0)!=0xe0) return 0; int ver=(h[1]>>3)&3, layer=(h[1]>>1)&3, br=(h[2]>>4)&15, sri=(h[2]>>2)&3, pad=(h[2]>>1)&1, mode=(h[3]>>6)&3;
  if(ver==1||layer!=1||br==0||br==15||sri==3) return 0;              /* Layer III only (MPEG-1/2/2.5) */
  static const int br1[]={0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0}, br2[]={0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
  static const int srs[]={44100,48000,32000}; int m1=(ver==3); int sr=srs[sri]; if(!m1) sr/=2; if(ver==0) sr/=2;
  int kbps=m1?br1[br]:br2[br]; int len=(m1?144:72)*kbps*1000/sr+pad;
  if(rate)*rate=(uint32_t)sr; if(mpeg1)*mpeg1=m1; if(chans)*chans=(mode==3)?1:2; if(spf)*spf=m1?1152:576; return len; }
static inline uint16_t mdj_mp3_crc16(const uint8_t*d,int n){ uint16_t c=0; for(int i=0;i<n;i++){ c^=d[i]; for(int b=0;b<8;b++) c=(c&1)?(c>>1)^0xA001:c>>1; } return c; }

__attribute__((noinline,unused)) static void mdj_mp3_close(mdj_mp3_t*m){ if(!m) return; if(m->synth_valid){ mad_synth_finish(&m->synth); mad_frame_finish(&m->frame); mad_stream_finish(&m->stream); } free(m->index); free(m->buf); if(m->f) fclose(m->f); memset(m,0,sizeof *m); }

static inline int mdj_mp3_open(mdj_mp3_t*m,const char*path,int trim){
  memset(m,0,sizeof *m); m->f=mdj_fopen(path,"rb"); if(!m->f) return -1;
  fseek(m->f,0,SEEK_END); m->file_len=ftell(m->f); fseek(m->f,0,SEEK_SET); if(m->file_len<1024){ mdj_mp3_close(m); return -1; }
  uint8_t hd[10]; long p=0; if(fread(hd,1,10,m->f)==10&&!memcmp(hd,"ID3",3)){ long sz=((hd[6]&0x7f)<<21)|((hd[7]&0x7f)<<14)|((hd[8]&0x7f)<<7)|(hd[9]&0x7f); p=10+sz+((hd[5]&0x10)?10:0); }
  m->data_end=m->file_len; { uint8_t t[128]; fseek(m->f,m->file_len-128,SEEK_SET); if(fread(t,1,128,m->f)==128&&!memcmp(t,"TAG",3)) m->data_end-=128; }
  /* first frame: sync + plausible next header */
  uint8_t*scan=malloc(64*1024); fseek(m->f,p,SEEK_SET); size_t sn=fread(scan,1,64*1024,m->f); int mpeg1=0; long first=-1; uint32_t rate=0,spf=0; int chans=0;
  for(size_t i=0;i+4<sn;i++){ int len=mdj_mp3_hdr(scan+i,&rate,&mpeg1,&chans,&spf); if(len>=24&&i+len+4<=sn&&mdj_mp3_hdr(scan+i+len,0,0,0,0)){ first=p+(long)i; break; } }
  if(first<0){ free(scan); mdj_mp3_close(m); return -1; }
  m->rate=rate; m->channels=(uint32_t)chans; m->spf=spf; m->data_start=first;
  /* Xing/Info + LAME tag in the first frame */
  uint32_t est=0;                                                    /* frames the index will need: the Xing count, else the span / the first frame */
  { const uint8_t*f=scan+(first-p); int len=mdj_mp3_hdr(f,0,0,0,0); int side=mpeg1?(chans==1?17:32):(chans==1?9:17); const uint8_t*x=f+4+side;
    if(x+8<=f+len&&(!memcmp(x,"Xing",4)||!memcmp(x,"Info",4))){ m->has_xing=1; uint32_t flags=(x[4]<<24)|(x[5]<<16)|(x[6]<<8)|x[7]; const uint8_t*q=x+8; if((flags&1)&&x+12<=f+len) est=((uint32_t)x[8]<<24)|((uint32_t)x[9]<<16)|((uint32_t)x[10]<<8)|x[11]; if(flags&1)q+=4; if(flags&2)q+=4; if(flags&4)q+=100; if(flags&8)q+=4;
      if(q+36<=f+len){ memcpy(m->encoder,q,9); m->encoder[9]=0; int lame=!memcmp(q,"LAME",4)||!memcmp(q,"L3.99",5);
        if(lame||!memcmp(q,"Lavc",4)||!memcmp(q,"Lavf",4)){ m->has_lame=lame; m->enc_delay=(q[21]<<4)|(q[22]>>4); m->enc_padding=((q[22]&15)<<8)|q[23]; uint16_t crc=(uint16_t)((q[34]<<8)|q[35]); m->lame_crc_ok=(crc!=0&&crc==mdj_mp3_crc16(f,(int)(q+34-f))); } }
      m->ctrl_len=len; } }
  m->kase=!m->has_xing?'A':(!m->has_lame?'B':(!m->lame_crc_ok?'C':'D'));
  /* where the PCM axis starts: the control frame is skipped unless rekordbox keeps it (case D) or the caller wants everything */
  m->ctrl_skipped = m->has_xing && !(trim==MDJ_MP3_TRIM_RAW || (trim==MDJ_MP3_TRIM_REKORDBOX && m->kase=='D'));
  if(m->ctrl_skipped) m->data_start=first+m->ctrl_len;
  { int l0=mdj_mp3_hdr(scan+(first-p),0,0,0,0); uint32_t span_est=l0>=24?(uint32_t)((m->data_end-first)/l0):0;     /* CBR: exact; VBR: within a few times */
    if(est&&span_est&&(uint64_t)est>4ull*span_est+1024) est=0;       /* a Xing count no real file has (a damaged tag) would size the first block for the
                                                                        * worst case again (review finding 4): the span decides then */
    if(!est) est=span_est; }
  free(scan);
  /* frame index: walk headers. The array starts at the estimate (+1/8), doubles when a VBR file or garbage needs more and is trimmed to
   * the frames found: the device's mlockall (Addendum 51) makes every allocated page RAM, and the old worst-case size — file/24 entries
   * of 4 bytes, file/6 bytes — pinned 2.7 MB for a 7-minute 320 kbps track and 24 MB for a 60-minute mix (Addendum 54). The old size
   * stays the bound: no more entries than 24-byte frames fit in the file. */
  uint32_t maxcap=(uint32_t)(m->file_len/24+16); uint64_t cap0=(uint64_t)est+est/8+1024; uint32_t cap=cap0>maxcap?maxcap:(uint32_t)cap0;
  m->index=malloc((size_t)cap*4); if(!m->index){ mdj_mp3_close(m); return -1; } m->index_cap0=cap;
  m->buf=malloc(MDJ_MP3_BUF+MAD_BUFFER_GUARD); if(!m->buf){ mdj_mp3_close(m); return -1; }
  { long q=m->data_start; uint8_t win[MDJ_MP3_BUF]; long wpos=-1; size_t wlen=0;
    while(q+4<=m->data_end&&m->nframes<maxcap){
      if(m->nframes==cap){ uint32_t nc=cap>maxcap/2?maxcap:cap*2; uint32_t*ni=(uint32_t*)realloc(m->index,(size_t)nc*4); if(!ni){ mdj_mp3_close(m); return -1; } m->index=ni; cap=nc; }
      if(wpos<0||q<wpos||q+4>wpos+(long)wlen){ wpos=q; fseek(m->f,q,SEEK_SET); wlen=fread(win,1,sizeof win,m->f); if(wlen<4) break; }
      int len=mdj_mp3_hdr(win+(q-wpos),0,0,0,0);
      if(len<24){ q++; continue; }                                      /* resync byte by byte on garbage */
      m->index[m->nframes++]=(uint32_t)q; q+=len; } }
  if(!m->nframes){ mdj_mp3_close(m); return -1; }
  if(m->nframes<cap){ uint32_t*ni=(uint32_t*)realloc(m->index,(size_t)m->nframes*4); if(ni){ m->index=ni; cap=m->nframes; } }   /* (a refused shrink keeps the larger block) */
  m->index_cap=cap;
  m->trim=trim; m->skip = trim==MDJ_MP3_TRIM_GAPLESS ? (uint32_t)(m->enc_delay+529) : 0;
  int64_t raw=(int64_t)m->nframes*m->spf; int64_t pad=(trim==MDJ_MP3_TRIM_GAPLESS&&m->enc_padding>529)?m->enc_padding-529:0;
  m->total=raw-m->skip-pad; if(m->total<0) m->total=0;
  mad_stream_init(&m->stream); mad_frame_init(&m->frame); mad_synth_init(&m->synth); m->synth_valid=1;
  m->cur_frame=0; m->pos=0; m->pend_discard=m->skip; m->buf_file_pos=-1; m->buf_len=0;
  return 0;
}

/* make sure the read buffer holds the bytes of MP3 frame k (and as much after it as fits) */
static inline int mdj_mp3_fill(mdj_mp3_t*m,uint32_t k){
  long off=(long)m->index[k]; long end=m->buf_file_pos+(long)m->buf_len;
  /* libmad needs the next frame header plus up to 511 reservoir bytes behind it in the same
   * buffer, so refill unless 4 KB (> 2 max-size frames) after this frame is present or EOF */
  if(m->buf_file_pos>=0&&off>=m->buf_file_pos&&(off+4096<=end||end>=m->data_end)) return 0;
  if(m->offline){ m->io_error=1; return -1; }
  fseek(m->f,off,SEEK_SET); long want=m->data_end-off; if(want>MDJ_MP3_BUF) want=MDJ_MP3_BUF; if(want<=0) return -1;
  MDJ_SRC_IO(m->buf_len=fread(m->buf,1,(size_t)want,m->f)); m->buf_file_pos=off; memset(m->buf+m->buf_len,0,MAD_BUFFER_GUARD);
  /* the index was built from this very file, so a short read is the device, not the data: flag it and let the caller retry */
  if((long)m->buf_len<want){ m->io_error=1; m->buf_file_pos=-1; m->buf_len=0; return -1; }
  m->io_error=0; return 0;
}
/* the stick came back (or a copy of the file is elsewhere): swap the stream, keep the position, forget the buffer */
static inline int mdj_mp3_reopen(mdj_mp3_t*m,const char*path){
  FILE*f=mdj_fopen(path,"rb"); if(!f) return -1;
  if(m->f) fclose(m->f); m->f=f; m->buf_file_pos=-1; m->buf_len=0; m->offline=0; m->io_error=0; m->resync=1; return 0;
}
static inline int16_t mdj_mp3_s16(mad_fixed_t v){ v+=(1L<<(MAD_F_FRACBITS-16)); if(v>=MAD_F_ONE) v=MAD_F_ONE-1; else if(v<-MAD_F_ONE) v=-MAD_F_ONE; return (int16_t)(v>>(MAD_F_FRACBITS+1-16)); }
/* decode MP3 frame k into m->fbuf; returns samples or <0 */
static inline int mdj_mp3_decode_frame(mdj_mp3_t*m,uint32_t k){
  if(k>=m->nframes) return -1; if(mdj_mp3_fill(m,k)<0) return -1;
  long off=(long)m->index[k]-m->buf_file_pos; long avail=(long)m->buf_len-off;
  mad_stream_buffer(&m->stream,m->buf+off,(unsigned long)avail+MAD_BUFFER_GUARD);
  if(mad_frame_decode(&m->frame,&m->stream)){ if(MAD_RECOVERABLE(m->stream.error)){ m->fbuf_n=m->spf; memset(m->fbuf,0,m->spf*4); return (int)m->spf; } return -1; }
  mad_synth_frame(&m->synth,&m->frame); unsigned n=m->synth.pcm.length; unsigned ch=m->synth.pcm.channels;
  for(unsigned i=0;i<n;i++){ int16_t l=mdj_mp3_s16(m->synth.pcm.samples[0][i]); int16_t r=ch>1?mdj_mp3_s16(m->synth.pcm.samples[1][i]):l; m->fbuf[i*2]=l; m->fbuf[i*2+1]=r; }
  m->fbuf_n=n; return (int)n;
}
/* position so that the next decode() starts at PCM frame `pcm` of our axis */
static inline int mdj_mp3_seek(mdj_mp3_t*m,int64_t pcm){
  if(pcm<0) pcm=0; if(pcm>m->total) pcm=m->total;
  uint64_t raw=(uint64_t)pcm+m->skip; uint32_t k=(uint32_t)(raw/m->spf), rem=(uint32_t)(raw%m->spf);
  /* warm-up: the bit reservoir can reach back 511 BYTES, which with the tiny frames a VBR encoder
   * writes for silence (104 B) is more than MDJ_MP3_WARMUP frames — so walk back by bytes (>= 512
   * before frame k, capped) and never fewer than MDJ_MP3_WARMUP frames (overlap/synthesis state) */
  uint32_t start=k>=MDJ_MP3_WARMUP?k-MDJ_MP3_WARMUP:0;
  uint32_t at=k<m->nframes?m->index[k]:(uint32_t)m->data_end;    /* k == nframes: a seek to the very end. The trimmed index has no entry past
                                                                    * the last frame: reading one crashed the ARM build when the array ended on a
                                                                    * page (Addendum 54 review, finding 1) */
  while(start>0&&k-start<MDJ_MP3_WARMUP_MAX&&at-m->index[start]<512) start--;
  /* the stream is no longer contiguous: drop libmad's bit-reservoir bookkeeping (md_len) and the
   * overlap/synthesis state, then rebuild both with the warm-up frames. Leaving md_len from the
   * previous position made libmad append fresh main data behind stale bytes until its buffer
   * overflowed (assert in mad_layer_III) or decoded garbage. */
  m->stream.md_len=0; m->stream.sync=0; mad_frame_mute(&m->frame); mad_synth_mute(&m->synth);
  for(uint32_t j=start;j<k;j++) mdj_mp3_decode_frame(m,j);             /* warm the bit reservoir / overlap, discard */
  m->cur_frame=k; m->pend_discard=rem; m->fbuf_n=0; m->fbuf_off=0; m->pos=pcm; return 0;
}
/* decode up to max PCM frames (S16 stereo); returns frames produced, 0 at end */
static inline uint32_t mdj_mp3_decode(mdj_mp3_t*m,int16_t*out,uint32_t max){
  uint32_t done=0;
  if(m->resync){ m->resync=0; int64_t at=m->pos; mdj_mp3_seek(m,at); if(m->io_error) return 0; }   /* warm-up frames read from the reopened file */
  while(done<max){
    if(m->fbuf_off>=m->fbuf_n){ if(m->pos>=m->total) break; int n=mdj_mp3_decode_frame(m,m->cur_frame); if(n<=0) break; m->cur_frame++; m->fbuf_off=0;
      if(m->pend_discard){ uint32_t dsc=m->pend_discard<(uint32_t)n?m->pend_discard:(uint32_t)n; m->fbuf_off=dsc; m->pend_discard-=dsc; } }
    uint32_t take=m->fbuf_n-m->fbuf_off; if(take>max-done) take=max-done; int64_t left=m->total-m->pos; if((int64_t)take>left) take=(uint32_t)left;
    if(!take) break; memcpy(out+done*2,m->fbuf+m->fbuf_off*2,(size_t)take*4); m->fbuf_off+=take; done+=take; m->pos+=take;
  }
  return done;
}
#endif
