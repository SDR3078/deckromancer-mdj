/* mdj_keylock.h — the keylock (master tempo, and the key shift's tempo correction): SoundTouch's TDStretch in integer C, its
 * search for each splice spread over the audio periods that play the sequence before it (FINDINGS Addendum 76 §1; Sander's
 * choice, DECISIONS Q127).
 *
 * Licence (SoundTouch's TDStretch.cpp, kept as it is there; the licence's full text is player/src/COPYING.soundtouch):
 *
 *   SoundTouch audio processing library
 *   Copyright (c) Olli Parviainen
 *
 *   This library is free software; you can redistribute it and/or
 *   modify it under the terms of the GNU Lesser General Public
 *   License as published by the Free Software Foundation; either
 *   version 2.1 of the License, or (at your option) any later version.
 *
 *   This library is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *   Lesser General Public License for more details.
 *
 *   You should have received a copy of the GNU Lesser General Public
 *   License along with this library; if not, write to the Free Software
 *   Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * This file is a work based on SoundTouch 2.4.1 (Author: Copyright (c) Olli Parviainen, oparviai 'at' iki.fi,
 * http://www.surina.net/soundtouch; codeberg.org/soundtouch/soundtouch, commit f738b1132ec1fd56efc90367898244cf52d9e6a5):
 * its source/SoundTouch/TDStretch.cpp and FIFOSampleBuffer.cpp, under the same licence (LGPL-2.1-or-later). The player that
 * includes it is GPL-2.0-or-later as a whole (it links libmad), which LGPL-2.1 §3 allows.
 *
 * Changes (LGPL-2.1 §2a), with their dates:
 *   2026-11-17, the keylock bench's port (work/keylock_bench/src/cand_b.c, its candidate B): C++ to C, integer only. The library's
 *     integer-sample build (SOUNDTOUCH_INTEGER_SAMPLES), stereo, its default settings: the sequence and seek lengths chosen from
 *     the tempo (TDStretch::calcSeqParameters), an 8 ms overlap rounded to a power of two (256 frames at 44.1 kHz), the full
 *     seek. What it computes otherwise than the library, all of it in integers (the library uses double and float, which the
 *     ARM926 would emulate in software): the tempo, nominalSkip and skipFract in Q16; calcSeqParameters' rules as exact
 *     rationals, rounded as there; the candidate's score (corr / sqrt(norm) + 0.1) * (1 - 0.25 tmp^2) in 64-bit fixed point
 *     (corr / sqrt(norm) in Q12 by an integer square root and one division, the weight as the exact integer 4L^2 - (2i - L)^2;
 *     the first best wins, as there); adaptNormalizer's float average in Q8; overlapStereo's division by its power-of-two
 *     length as the shift that rounds toward zero; the sample FIFOs allocated once, for tempos 0.1 to 4 (FIFOSampleBuffer grows
 *     with new[]); the 32-bit sums wrapping as the library's `long` does on the ARM. Its output was checked bit-identical to the
 *     library's own build, on the host and on the ARMv5 (the bench's checker, work/keylock_bench/CHECK_RESULT.json).
 *   2026-11-21, the player (test player 5, Build A; FINDINGS Addendum 76 §1):
 *     - the search for the next sequence's splice, which the library makes whole when that sequence starts (3.3-3.5 M ARM
 *       instructions in one 256-frame audio period, 9 ms at one instruction a cycle against the period's 5.8 ms: the bench
 *       checker's), is made candidate by candidate while the sequence before it plays: each pull computes the share of the
 *       candidates that its frames are of what is left of the sequence (`mdj_kl_pull`; the pull that makes a sequence, in the
 *       block where the deck rendered its input, none unless it is the sequence's last), and the sequence's last pull finishes
 *       them. Each candidate's value (corr / sqrt(norm) in Q12) and what it gives the normalizer are kept (`s_c`, `s_mn`) and the
 *       best is picked when the next sequence is made, over the seek of that moment, exactly as the library picks it: what a
 *       candidate computes depends on the input after the skip, the mid buffer and the normalizer's bits, which are all fixed from
 *       the end of one sequence to the start of the next, and on nothing the tempo sets; a tempo move meanwhile that lengthens the
 *       seek has the rest computed when the sequence is made (the input is in the FIFO then). The output is the library's bit for
 *       bit (keylock_test pins it against candidate B, and against the order where the whole search is made at once: `spread` 0);
 *     - the wrapping sums spelled out in unsigned arithmetic (no -fwrapv needed: the host tests build without it, and run under
 *       UBSan); a stereo frame read as one 32-bit word in the correlations (the halves multiplied as the library's int16 pairs);
 *       the integer square root bit by bit from the root's top bit (any exact floor gives the same; keylock_test checks it
 *       against the bench's); setTempo with an unchanged tempo returns at once (the deck sets the tempo every block);
 *     - the read positions the deck needs (mdj_deck.h): `mdj_kl_heard`, the input frame heard next, exactly, and
 *       `mdj_kl_heard_nom_q16`, the same by the tempo alone (smooth); the quick seek and the bench's log are left out.
 *
 * How it works. The input is cut into sequences of `seq` frames (40-90 ms by the tempo), each played whole; the next one starts
 * where the input has moved on by the tempo times the frames played, searched over the `seek` frames after that point (15-20 ms
 * by the tempo) for the offset whose first `ovl` frames best match the end of the sequence before (the normalized
 * cross-correlation, weighted towards the middle of the seek); the two are crossfaded over `ovl` frames. Every frame out is a
 * frame of the input, so the pitch stays. The deck's real-time audio thread runs it (SAFETY D5): no allocation after
 * mdj_kl_init, no lock, integers only. */
#ifndef MDJ_KEYLOCK_H
#define MDJ_KEYLOCK_H
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define MDJ_KL_MAX_PUSH 4096              /* the deck pushes at most this much at a time (the FIFO's room above the largest sampleReq) */
#define MDJ_KL_TEMPO_MIN 6554             /* 0.1 */
#define MDJ_KL_TEMPO_MAX (4*65536)        /* 4.0 */

typedef struct {
  int rate;
  int ovl, ovl_bits;                      /* overlapLength (a power of two) and its log2 */
  int bits;                               /* overlapDividerBitsNorm (adaptNormalizer moves it) */
  int seq, seek, req;                     /* seekWindowLength, seekLength, sampleReq: set with the tempo */
  int32_t tempo_q16; int64_t nom_skip_q16, skip_fract_q16;
  uint32_t maxnorm; int64_t maxnormf_q8;
  int beginning;                          /* isBeginning: the first sequence after a reset has no splice */
  int16_t *mid;                           /* the end of the last sequence, which the next one fades in over */
  int16_t *in; int in_cap, in_beg, in_n; int64_t in_abs;   /* input FIFO: frames in[in_beg .. in_beg+in_n); in_abs: the index of in[in_beg] since the reset */
  int16_t *ob; int ob_cap, ob_beg, ob_n;  /* output FIFO: what is left of the sequence being played */
  /* the next sequence's search, spread over the pulls that play this one */
  int spread;                             /* 1 (the deck's): spread; 0: the whole search when the sequence is made, the library's order (keylock_test) */
  int s_done;                             /* candidates 0 .. s_done-1 of the search on the input from in_abs are made */
  int64_t s_norm;                         /* the sliding norm after candidate s_done-1 */
  int64_t *s_c; uint32_t *s_mn; int s_cap;   /* per candidate: corr / sqrt(norm) in Q12, and what it gives the normalizer's maximum */
  /* the sequence being played, for the read positions */
  int have_seq, seq_len; int64_t seq_s, seq_nom_q16; int32_t seq_tempo_q16;
  uint32_t nseq, ncand;                   /* sequences made, candidates computed (since init: the tests' counts) */
} mdj_kl_t;

/* TDStretch::calcSeqParameters, its automatic settings: seq = 320/3 - 100/3 t ms in [40, 90], seek = 65/3 - 10/3 t ms in [15, 20],
 * (int)(x + 0.5) of each; with t = q / 65536 these are exact rationals */
static inline void mdj_kl__calc_seq(mdj_kl_t*b){
  int64_t q=b->tempo_q16, u=65536;
  int64_t s3=320*u-100*q;                                    /* 3 * 65536 * seq */
  int seq_ms=s3<40*3*u?40:s3>90*3*u?90:(int)((2*s3+3*u)/(6*u));
  int64_t k3=65*u-10*q;                                      /* 3 * 65536 * seek */
  int seek_ms=k3<15*3*u?15:k3>20*3*u?20:(int)((2*k3+3*u)/(6*u));
  b->seq=(b->rate*seq_ms)/1000; if(b->seq<2*b->ovl) b->seq=2*b->ovl;
  b->seek=(b->rate*seek_ms)/1000;
}
/* TDStretch::setTempo (the deck sets the tempo before every block: an unchanged one changes nothing, and returns at once) */
static inline void mdj_kl_set_tempo_q16(mdj_kl_t*b,int32_t q){
  if(q<MDJ_KL_TEMPO_MIN) q=MDJ_KL_TEMPO_MIN; else if(q>MDJ_KL_TEMPO_MAX) q=MDJ_KL_TEMPO_MAX;
  if(q==b->tempo_q16) return;
  b->tempo_q16=q; mdj_kl__calc_seq(b);
  b->nom_skip_q16=(int64_t)q*(b->seq-b->ovl);
  int intskip=(int)((b->nom_skip_q16+32768)>>16);
  int a=intskip+b->ovl; if(a<b->seq) a=b->seq;
  b->req=a+b->seek;
}
/* TDStretch::calculateOverlapLength (integer build): the power of two nearest rate*8ms, (int)(log2(x) + 0.5) - 1 clamped to
 * 3..9, the overlap 2^(that + 1). n = round(log2 x) is the largest n with 2^(2n-1) <= x^2, i.e. 2^(2n-1) * 10^6 <= (rate*8)^2 */
static inline void mdj_kl__calc_overlap(mdj_kl_t*b){
  int64_t x1000=(int64_t)b->rate*8, x2=x1000*x1000; int n=0;
  while(n<25&&((int64_t)1<<(2*(n+1)-1))*1000000<=x2) n++;
  int pure=n-1; if(pure>9) pure=9; if(pure<3) pure=3;
  b->ovl_bits=pure+1; b->ovl=1<<b->ovl_bits; b->bits=pure;
}
/* TDStretch::clearInput / clear, and the search's and the read positions' state: after a seek, a path change, a slip return */
__attribute__((noinline,unused)) static void mdj_kl_reset(mdj_kl_t*b){
  b->in_beg=b->in_n=0; b->ob_beg=b->ob_n=0; memset(b->mid,0,(size_t)b->ovl*4);
  b->beginning=1; b->maxnorm=0; b->maxnormf_q8=(int64_t)100000000*256; b->skip_fract_q16=0; b->in_abs=0;
  b->s_done=0; b->s_norm=0;
  b->have_seq=0; b->seq_len=0; b->seq_s=0; b->seq_nom_q16=0; b->seq_tempo_q16=b->tempo_q16;
}
static inline void mdj_kl_free(mdj_kl_t*b){ free(b->mid); free(b->in); free(b->ob); free(b->s_c); free(b->s_mn); b->mid=0; b->in=0; b->ob=0; b->s_c=0; b->s_mn=0; }
/* everything it uses is allocated here, once (73 KB at 44.1 kHz: the deck runs it at the output rate). -1: out of memory */
static inline int mdj_kl_init(mdj_kl_t*b,uint32_t rate){
  memset(b,0,sizeof *b); b->rate=(int)rate; b->spread=1; mdj_kl__calc_overlap(b);
  /* the largest sampleReq over the tempo range: a 40 ms sequence at 4.0, a 90 ms one at the bottom, either with the 20 ms seek */
  int swmax=(int)rate*90/1000, skmax=(int)rate*20/1000, sw40=(int)rate*40/1000;
  int reqmax=(int)(((int64_t)MDJ_KL_TEMPO_MAX*(sw40-b->ovl)+32768)>>16)+b->ovl; if(reqmax<swmax) reqmax=swmax; reqmax+=skmax;
  b->in_cap=reqmax+MDJ_KL_MAX_PUSH+64; b->ob_cap=swmax+64; b->s_cap=skmax+1;
  b->mid=(int16_t*)calloc((size_t)b->ovl*2,2); b->in=(int16_t*)calloc((size_t)b->in_cap*2,2); b->ob=(int16_t*)calloc((size_t)b->ob_cap*2,2);
  b->s_c=(int64_t*)calloc((size_t)b->s_cap,sizeof(int64_t)); b->s_mn=(uint32_t*)calloc((size_t)b->s_cap,sizeof(uint32_t));
  if(!b->mid||!b->in||!b->ob||!b->s_c||!b->s_mn){ mdj_kl_free(b); return -1; }   /* every allocation checked before any is used (Addendum 41) */
  mdj_kl_set_tempo_q16(b,65536); mdj_kl_reset(b);
  return 0;
}

/* floor(sqrt(v)), bit by bit from the root's top bit (the bench's digit-by-digit loop gives the same root: any exact floor does) */
static inline uint64_t mdj_kl__isqrt64(uint64_t v){
  if(!v) return 0;
  uint32_t r=0, bit=1u<<((63-__builtin_clzll(v))>>1);      /* the root's top bit: sqrt(v) < 2^(floor(log2 v)/2 + 1) */
  for(;bit;bit>>=1){ uint32_t t=r|bit; if((uint64_t)t*t<=v) r=t; }
  return r;
}
/* corr / sqrt(norm) in Q12 (a norm <= 0 counts as 1, as the library's `norm < 1e-9 ? 1.0 : norm`) */
static inline int64_t mdj_kl__cnorm_q12(int32_t corr,int64_t norm){
  if(norm<=0) return (int64_t)corr*4096;
  uint64_t den=norm<((int64_t)1<<38)?mdj_kl__isqrt64((uint64_t)norm<<24):mdj_kl__isqrt64((uint64_t)norm)<<12;
  if(!den) den=1;
  int64_t x=((int64_t)corr*16777216)/(int64_t)den;
  const int64_t lim=(int64_t)1<<37; return x>lim?lim:x<-lim?-lim:x;
}
/* (c + 0.1) * weight with c in Q12: (10 c + 4096) * W, where W = 4L^2 - (2i - L)^2 is the weight times 4L^2 (exact) */
static inline int64_t mdj_kl__score(int64_t c_q12,int64_t W){ return (10*c_q12+4096)*W; }
/* the sum over `frames` stereo frames of (m.L*c.L + m.R*c.R) >> bits: the pair's sum, and the sum of those, wrapping as the
 * library's int and long do on the ARM. Each frame is read as one 32-bit word (the FIFOs and the mid buffer are word-aligned;
 * the ARM926 multiplies the halves with SMULBB and SMLATT). The pair's sum is the same whichever half comes first */
typedef uint32_t __attribute__((may_alias,aligned(4))) mdj_kl_frame_t;
static inline uint32_t mdj_kl__dot(const int16_t*m,const int16_t*c,int frames,int bits){
  const mdj_kl_frame_t*pm=(const mdj_kl_frame_t*)(const void*)m, *pc=(const mdj_kl_frame_t*)(const void*)c; uint32_t acc=0;
  for(int i=0;i<frames;i++){ uint32_t a=pm[i], d=pc[i];
    uint32_t p=(uint32_t)((int32_t)(int16_t)a*(int16_t)d)+(uint32_t)((int32_t)(int16_t)(a>>16)*(int16_t)(d>>16));
    acc+=(uint32_t)((int32_t)p>>bits); }
  return acc;
}
/* TDStretch::calcCrossCorr (integer): the first candidate. *mn: what it gives the normalizer's maximum (lnorm) */
static inline int32_t mdj_kl__xcorr(const mdj_kl_t*b,const int16_t*m,int64_t*norm,uint32_t*mn){
  int frames=((2*b->ovl)&-8)/2;
  uint32_t corr=mdj_kl__dot(m,b->mid,frames,b->bits), lnorm=mdj_kl__dot(m,m,frames,b->bits);
  *mn=lnorm; *norm=(int64_t)lnorm; return (int32_t)corr;
}
/* TDStretch::calcCrossCorrAccumulate (integer): the next candidates, the norm slid on by a frame. *mn: what it gives the normalizer's
 * maximum (the norm, clamped into 0 .. 2^32-1: the library's `if (norm > maxnorm) maxnorm = (unsigned long)norm`) */
static inline int32_t mdj_kl__xcorr_acc(const mdj_kl_t*b,const int16_t*m,int64_t*norm,uint32_t*mn){
  int bits=b->bits, il=(2*b->ovl)&-8; uint32_t ln=0; int i;
  for(i=1;i<=2;i++) ln-=(uint32_t)((m[-i]*m[-i])>>bits);
  uint32_t corr=mdj_kl__dot(m,b->mid,il/2,bits); i=il;
  for(int j=0;j<2;j++){ i--; ln+=(uint32_t)((m[i]*m[i])>>bits); }
  *norm+=(int32_t)ln;
  *mn=*norm<=0?0:*norm>0xFFFFFFFFLL?0xFFFFFFFFu:(uint32_t)*norm;
  return (int32_t)corr;
}
/* the next sequence's search: up to k more candidates, as far as the seek reaches and the FIFO holds them (candidate i reads input
 * frames i-1 .. i+ovl-1 from in_abs) */
static inline void mdj_kl__search(mdj_kl_t*b,int k){
  const int16_t*ref=b->in+(size_t)b->in_beg*2;              /* (each time: a push may have moved the FIFO's live part to the front) */
  int L=b->seek<b->s_cap?b->seek:b->s_cap;
  while(k>0&&b->s_done<L&&b->s_done+b->ovl<=b->in_n){
    int i=b->s_done; int64_t norm=b->s_norm; uint32_t mn;
    int32_t corr=i?mdj_kl__xcorr_acc(b,ref+2*i,&norm,&mn):mdj_kl__xcorr(b,ref,&norm,&mn);
    b->s_c[i]=mdj_kl__cnorm_q12(corr,norm); b->s_mn[i]=mn; b->s_norm=norm; b->s_done++; b->ncand++; k--; }
}
/* TDStretch::adaptNormalizer: maxnormf = 0.9 maxnormf + 0.1 maxnorm (Q8 here, float there) */
static inline void mdj_kl__adapt(mdj_kl_t*b){
  if(b->maxnorm>1000||b->maxnormf_q8>(int64_t)40000000*256){
    b->maxnormf_q8=(9*b->maxnormf_q8+(int64_t)b->maxnorm*256+5)/10;
    if(b->maxnorm>800000000u&&b->bits<16){ b->bits++; if(b->maxnorm>1600000000u) b->bits++; }
    else if(b->maxnormf_q8<(int64_t)1000000*256&&b->bits>0) b->bits--; }
  b->maxnorm=0;
}
/* TDStretch::seekBestOverlapPositionFull: the candidates not made yet, then the first best of [0, seek), the normalizer's maximum
 * over them (the library's running maximum is the largest of what each candidate gives it) and its adaptation */
static inline int mdj_kl__seek_best(mdj_kl_t*b){
  int L=b->seek; mdj_kl__search(b,L);                        /* (sampleReq >= seek + ovl frames are in the FIFO: every candidate is made) */
  int64_t L4=4*(int64_t)L*L, best=mdj_kl__score(b->s_c[0],L4-(int64_t)L*L); int bo=0; uint32_t mx=b->s_mn[0];
  for(int i=1;i<L;i++){ int64_t dd=2*i-L, s=mdj_kl__score(b->s_c[i],L4-dd*dd); if(s>best){ best=s; bo=i; } if(b->s_mn[i]>mx) mx=b->s_mn[i]; }
  if(mx>b->maxnorm) b->maxnorm=mx;
  mdj_kl__adapt(b);
  return bo;
}
/* TDStretch::overlapStereo (integer): (in*i + mid*(L-i)) / L, L a power of two: the shift that rounds toward zero */
static inline void mdj_kl__overlap(const mdj_kl_t*b,int16_t*o,const int16_t*in){
  int L=b->ovl, sh=b->ovl_bits; int32_t rnd=L-1;
  for(int i=0;i<L;i++){ int32_t t=L-i; int c2=2*i;
    int32_t v0=in[c2]*i+b->mid[c2]*t, v1=in[c2+1]*i+b->mid[c2+1]*t;
    o[c2]=(int16_t)((v0+((v0>>31)&rnd))>>sh); o[c2+1]=(int16_t)((v1+((v1>>31)&rnd))>>sh); }
}
/* one pass of TDStretch::processSamples' loop: a sequence into the (empty) output FIFO; then the next search starts on the input
 * from the new in_abs, the mid buffer and the normalizer now fixed until it is used */
static inline int mdj_kl__process(mdj_kl_t*b){
  if(b->in_n<b->req) return 0;
  const int16_t*ib=b->in+(size_t)b->in_beg*2; int offset=0, L=b->ovl;
  b->ob_beg=0; b->ob_n=0;
  int64_t x_q16=b->in_abs*65536+b->skip_fract_q16;          /* the input's nominal position here, before this sequence's skip (Q16) */
  if(!b->beginning){
    offset=mdj_kl__seek_best(b);
    mdj_kl__overlap(b,b->ob,ib+2*offset); b->ob_n=L;
    b->seq_s=b->in_abs+offset; b->seq_nom_q16=x_q16+(int64_t)b->seek*32768;   /* (the seek's middle: the first skip below aims the input there) */
    offset+=L;
  } else {
    b->beginning=0;
    int skip=(int)(((int64_t)b->tempo_q16*L+(int64_t)32768*b->seek+32768)>>16);   /* tempo*overlapLength + 0.5*seekLength + 0.5 */
    b->skip_fract_q16-=(int64_t)skip*65536;
    if(b->skip_fract_q16<=-b->nom_skip_q16) b->skip_fract_q16=-b->nom_skip_q16;
    b->seq_s=b->in_abs; b->seq_nom_q16=x_q16;
  }
  b->have_seq=1; b->seq_len=b->ob_n; b->seq_tempo_q16=b->tempo_q16;
  if(b->in_n<offset+b->seq-L) return 0;                      /* the library's "just in case, shouldn't really happen" (sampleReq covers it) */
  int temp=b->seq-2*L;
  memcpy(b->ob+(size_t)b->ob_n*2,ib+(size_t)offset*2,(size_t)temp*4); b->ob_n+=temp; b->seq_len=b->ob_n;
  memcpy(b->mid,ib+(size_t)(offset+temp)*2,(size_t)L*4);
  b->skip_fract_q16+=b->nom_skip_q16;
  int ovlskip=(int)(b->skip_fract_q16>=0?(b->skip_fract_q16>>16):-((-b->skip_fract_q16)>>16));   /* (int) truncates */
  b->skip_fract_q16-=(int64_t)ovlskip*65536;
  if(ovlskip>b->in_n) ovlskip=b->in_n;
  b->in_beg+=ovlskip; b->in_n-=ovlskip; b->in_abs+=ovlskip; b->nseq++;
  b->s_done=0; b->s_norm=0;                                  /* the next search, on the input from here */
  if(!b->spread) mdj_kl__search(b,b->seek);                  /* the library's order: the whole search now (it makes it when the next sequence starts: the same values) */
  return b->ob_n;
}

/* ---- what the deck calls (mdj_deck.h): while need() > 0 push that many frames (at most MDJ_KL_MAX_PUSH a push), then pull ---- */
/* frames to push before pull can go on: none while a sequence plays; then the next sequence's input (the library's sampleReq) */
static inline int mdj_kl_need(const mdj_kl_t*b){ if(b->ob_n>0) return 0; int n=b->req-b->in_n; return n>0?n:0; }
/* frames taken: all, or 0 when there is no room (FIFOSampleBuffer's rewind: the live part moved to the front first) */
static inline int mdj_kl_push(mdj_kl_t*b,const int16_t*src,int n){
  if(n<=0) return 0;
  if(b->in_beg+b->in_n+n>b->in_cap){
    if(b->in_n+n>b->in_cap) return 0;
    memmove(b->in,b->in+(size_t)b->in_beg*2,(size_t)b->in_n*4); b->in_beg=0; }
  memcpy(b->in+(size_t)(b->in_beg+b->in_n)*2,src,(size_t)n*4); b->in_n+=n; return n;
}
/* up to max frames out; 0: it needs input. A pull also makes its share of the next search: the candidates left times its frames over
 * what is left of the sequence, rounded up, so the sequence's last pull makes the rest. The pull that makes a sequence takes no share
 * unless it is also its last: the deck has just rendered that sequence's input in the same block (FINDINGS Addendum 76 §1) */
static inline int mdj_kl_pull(mdj_kl_t*b,int16_t*out,int max){
  if(max<=0) return 0;
  int made=0; if(b->ob_n==0){ if(!mdj_kl__process(b)) return 0; made=1; }
  int n=b->ob_n<max?b->ob_n:max;
  if(b->spread&&!b->beginning&&!(made&&n<b->ob_n)){ int c=b->seek-b->s_done; if(c>0) mdj_kl__search(b,(int)(((int64_t)c*n+b->ob_n-1)/b->ob_n)); }
  memcpy(out,b->ob+(size_t)b->ob_beg*2,(size_t)n*4); b->ob_beg+=n; b->ob_n-=n;
  return n;
}
/* ---- read positions, in the input's frame indices since the reset ---- */
/* the end of what was pushed */
static inline int64_t mdj_kl_avail(const mdj_kl_t*b){ return b->in_abs+b->in_n; }
/* the frames of the sequence being played that have gone out */
static inline int mdj_kl_seq_pos(const mdj_kl_t*b){ return b->have_seq?b->seq_len-b->ob_n:0; }
/* the input frame heard next, exactly: output frame i of a sequence is input frame seq_s + i (its first ovl frames fade it in over
 * the end of the sequence before, which is the frame after that sequence's last); nothing made since the reset: the FIFO's head.
 * Addendum 75 §13's mdj_wsola_heard, for this stretcher */
static inline int64_t mdj_kl_heard(const mdj_kl_t*b){ return b->have_seq?b->seq_s+(b->seq_len-b->ob_n):b->in_abs; }
/* the same by the tempo alone (Q16): the sequence's nominal start (the first: its own; then the input's nominal position before the
 * skip plus half the seek, where the first skip aims the search's window) plus its tempo times what of it has gone out. It runs on
 * smoothly from one sequence into the next (to a fraction of a frame; by half the change when a tempo move changes the seek), where
 * the exact one moves at 1.0 inside a sequence and jumps at a splice by the search's choice, up to half the seek (7.5-10 ms) */
static inline int64_t mdj_kl_heard_nom_q16(const mdj_kl_t*b){ return b->have_seq?b->seq_nom_q16+(int64_t)b->seq_tempo_q16*(b->seq_len-b->ob_n):b->in_abs*65536; }
#endif
