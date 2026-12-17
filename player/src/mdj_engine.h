/* mdj_engine.h — playback clock + variable beatgrid + fixed-point resampler.
 *
 * The clock tracks position in 32.32 fixed-point source frames. Tempo/pitch and the jog
 * modulate the *rate* (ratio of source frames per output frame). This is what makes the
 * grid rekordbox-faithful: the beatgrid is a list of (frame, bpm) anchors and the beat
 * phase is derived from the *current anchor*, so tempo re-anchors at every beat like a CDJ
 * (cdmp_next's single-BPM engine structurally cannot do this).
 *
 * All integer: ARM926EJ-S has no FPU. The resampler is a 16-tap windowed sinc (64 phases, linear phase blend;
 * anti-aliasing banks above |rate| 1.25 since Addendum 52) with 4-tap Catmull-Rom in Q15 at the edges and in the
 * cue pre-roll caches. */
#ifndef MDJ_ENGINE_H
#define MDJ_ENGINE_H
#include <stdint.h>
#include <string.h>
#include "mdj_sinc.h"   /* the sinc banks, computed at start-up (gen/mksinc.py's tables: src/mdj_sinc_table.h, for the test) */
struct mdj_pcm; /* decoded-PCM window (mdj_pcm.h); the clock reads through it when set */

/* ---- beatgrid (from rekordbox PQTZ: beat#, bpm*100, time_ms) ---- */
typedef struct { uint32_t frame; uint16_t bpm100; uint8_t beat; } mdj_beat_t;
typedef struct { mdj_beat_t*b; uint32_t n; } mdj_grid_t;

/* locate the anchor at/before frame (binary search); returns index or -1 */
__attribute__((noinline,unused)) static int mdj_grid_find(const mdj_grid_t*g,uint32_t frame){
  if(!g->n||frame<g->b[0].frame) return g->n?0:-1;
  uint32_t lo=0,hi=g->n-1;
  while(lo<hi){ uint32_t mid=(lo+hi+1)/2; if(g->b[mid].frame<=frame)lo=mid; else hi=mid-1; }
  return (int)lo;
}
static inline uint32_t mdj_grid_beatlen(const mdj_beat_t*a,uint32_t rate){ return a->bpm100?(uint32_t)(((uint64_t)rate*6000u)/a->bpm100):0; }
/* the beat boundary at/before `frame` derived from its anchor; before the first anchor the
 * grid is extrapolated backwards at the first anchor's tempo (rekordbox grids start at the
 * first detected beat, often a few hundred ms in — a CDJ still shows/snaps beats there) */
__attribute__((noinline,unused)) static uint32_t mdj_grid_prev_beat(const mdj_grid_t*g,uint32_t frame,uint32_t rate){
  int i=mdj_grid_find(g,frame); if(i<0)return frame;
  const mdj_beat_t*a=&g->b[i]; uint32_t bl=mdj_grid_beatlen(a,rate); if(!bl)return a->frame;
  if(frame>=a->frame) return a->frame+((frame-a->frame)/bl)*bl;
  uint32_t back=((a->frame-frame)+bl-1)/bl*bl; return back>a->frame?0:a->frame-back;   /* before the first anchor */
}
/* beat number (1..4) of the beat boundary at/before `frame`, extrapolated from the nearest anchor */
static inline uint8_t mdj_grid_beat_number(const mdj_grid_t*g,uint32_t frame,uint32_t rate){
  int i=mdj_grid_find(g,frame); if(i<0) return 0; const mdj_beat_t*a=&g->b[i]; uint32_t bl=mdj_grid_beatlen(a,rate); if(!bl) return a->beat;
  int k=(frame>=a->frame)?(int)((frame-a->frame)/bl):-(int)(((a->frame-frame)+bl-1)/bl);
  int b=((int)a->beat-1+k)%4; if(b<0) b+=4; return (uint8_t)(b+1); }
/* beat phase in [0,1) and the local bpm at frame — re-anchored per beat */
static inline uint32_t mdj_grid_phase_q16(const mdj_grid_t*g,uint32_t frame,uint16_t*bpm100,uint8_t*beat,uint32_t rate){
  int i=mdj_grid_find(g,frame); if(i<0){*bpm100=0;*beat=0;return 0;}
  const mdj_beat_t*a=&g->b[i]; *bpm100=a->bpm100; *beat=a->beat;
  uint32_t beatlen=mdj_grid_beatlen(a,rate); if(!beatlen) return 0;
  uint32_t prev=mdj_grid_prev_beat(g,frame,rate); uint32_t d=frame-prev;
  return (uint32_t)(((uint64_t)(d%beatlen)<<16)/beatlen);
}
/* frame of the next beat boundary strictly after `frame`'s current beat (for quantize/loop snapping) */
__attribute__((noinline,unused)) static uint32_t mdj_grid_next_beat(const mdj_grid_t*g,uint32_t frame,uint32_t rate){
  int i=mdj_grid_find(g,frame); if(i<0)return frame;
  if(frame>=g->b[i].frame&&(uint32_t)i+1<g->n) return g->b[i+1].frame;   /* real next anchor */
  const mdj_beat_t*a=&g->b[i]; uint32_t beatlen=mdj_grid_beatlen(a,rate); if(!beatlen)return frame;
  uint32_t prev=mdj_grid_prev_beat(g,frame,rate); uint32_t nx=prev+beatlen;
  if(frame<a->frame&&nx>a->frame) nx=a->frame; return nx;                     /* extrapolated (before first / past last anchor) */
}

/* ---- playback clock ---- */
typedef struct {
  const int16_t*src; uint32_t src_frames;        /* decoded stereo s16 track in RAM (tests / short files) ... */
  struct mdj_pcm*win;                            /* ... or the streaming window (the real player); src==NULL then */
  uint32_t rate;
  int64_t  pos;                                  /* 32.32 fixed source position */
  int64_t  rate_q32;                             /* source frames per output frame, 32.32 SIGNED (negative = reverse, 0 = hold) */
  int32_t  pitch_q16;                            /* tempo multiplier Q16 (65536 = 0%) */
  int32_t  base_q16;                             /* source rate / output rate, Q16 (48 kHz source: 71303) */
  int32_t  jog_q16;                              /* transient multiplier from jog nudges */
  int      playing;
  int      ended;                                /* set when playback stopped at the last frame; the app clears it */
  uint32_t cue_frame;                            /* CDJ-style cue point */
  int      interp;                               /* 0 = 4-tap Catmull-Rom, 1 = 16-tap windowed sinc (MDJ_SINC, 64 phases + linear phase blend) */
  int      no_aa;                                /* tests only: 1 = never switch to the anti-aliasing banks above |rate| 1.25 (Addendum 52) */
  int      aa_bank;                              /* the bank in use: 0 = MDJ_SINC, 1..4 = MDJ_SINC_AA[aa_bank-1]; moves up at once, down with 2 % hysteresis (mdj_sinc_bank_index) */
  int      edge, edge_in;                        /* the silent stop (test player 6f2, mdj_clock_render): held at the window's edge; the frames its sound still fades back in over */
  int64_t  edge_at;                              /* ... the position it holds (a position moved by anything else ends the hold) */
  uint32_t stops;                                /* ... render calls it held silent (the tests, the sim's trace, the per-frame record count them) */
} mdj_clock_t;

#define MDJ_OUT_RATE 44100                             /* the DAC runs at 44.1 kHz; other source rates play through base_q16 (Addendum 36) */
static inline void mdj_clock_init(mdj_clock_t*c,const int16_t*src,uint32_t frames,uint32_t rate){
  memset(c,0,sizeof *c); c->src=src; c->src_frames=frames; c->rate=rate;
  c->base_q16=rate==MDJ_OUT_RATE||rate==0?65536:(int32_t)(((int64_t)rate<<16)/MDJ_OUT_RATE);
  c->pitch_q16=65536; c->jog_q16=65536; c->pos=(int64_t)1<<32; /* start at frame 1: 4-tap needs pos-1 */
  c->rate_q32=(int64_t)c->base_q16<<16;
}
static inline void mdj_clock_update_rate(mdj_clock_t*c){
  /* rate = base * pitch * jog (source frames per output frame, Q32); base = 1.0 for a 44.1 kHz source */
  int64_t r=(int64_t)c->pitch_q16*(int64_t)c->jog_q16;   /* Q32 */
  c->rate_q32=c->base_q16==65536?r:(int64_t)((r>>8)*c->base_q16>>8);
}
static inline uint32_t mdj_clock_frame(const mdj_clock_t*c){ return (uint32_t)(c->pos>>32); }
static inline void mdj_clock_seek(mdj_clock_t*c,uint32_t frame){ if(frame<1)frame=1; c->pos=(int64_t)frame<<32; }

/* Catmull-Rom 4-tap at fractional position t (Q16), per channel, integer only */
static inline int16_t mdj_crom(int16_t p0,int16_t p1,int16_t p2,int16_t p3,uint32_t t_q16){
  /* coefficients in Q15: evaluate with 64-bit intermediates */
  int64_t t=t_q16>>1;                 /* Q15 */
  int64_t t2=(t*t)>>15, t3=(t2*t)>>15;
  int64_t a0=-p0+3*p1-3*p2+p3, a1=2*p0-5*p1+4*p2-p3, a2=-p0+p2, a3=2*p1;
  int64_t v=((a0*t3)>>15)+((a1*t2)>>15)+((a2*t)>>15)+a3;
  v>>=1; if(v>32767)v=32767; if(v<-32768)v=-32768; return (int16_t)v;
}
/* 16-tap windowed sinc at fractional position t (Q16): s -> 16 frames ip-7..ip+8 (stereo interleaved).
 * Coefficients are blended linearly between the two nearest of 64 phases (Q10 sub-phase), then one
 * 16-MAC pass per channel in int32 (max sum|c| < 2.0 so 32767*2*16384 fits). Phase 0 is the exact
 * unit impulse, so integer positions (0.00% pitch) are bit-transparent. */
typedef const int16_t (*mdj_sinc_bank_t)[MDJ_SINC_TAPS];
/* the bank for a rate (Addendum 52): the full-band interpolator up to |rate| 1.25 (at +8 % only content above 20.4 kHz would
 * fold back: inaudible, and the top octave is worth more), then the anti-aliasing cutoffs 1/3, 1/4, 1/6, 1/8 fs for reading
 * the source faster than that (|rate| <= 1.5, 2, 3, above) — a scratch or a backspin at rate r can only carry source content
 * below fs/(2r). Chosen once per render call: the rate is constant within one. A bank is left again only 2 % below the rate
 * that brought it in, so a pitch or a nudge sitting on a threshold does not swap filters every block (review). `no_aa` (tests)
 * forces the full-band bank. */
static inline int mdj_sinc_bank_index(int64_t rate_q32,int cur){
  static const int64_t up[4]={(int64_t)(1.25*4294967296.0),(int64_t)(1.5*4294967296.0),(int64_t)(2.0*4294967296.0),(int64_t)(3.0*4294967296.0)};
  int64_t a=rate_q32<0?-rate_q32:rate_q32; int want=0; while(want<4&&a>up[want]) want++;
  if(want>cur) return want;
  if(want<cur&&a<=up[cur-1]-up[cur-1]/50) return want;
  return cur;
}
static inline mdj_sinc_bank_t mdj_sinc_bank(int index){ return index<=0?MDJ_SINC:MDJ_SINC_AA[index>4?3:index-1]; }
static inline void mdj_sinc16b(mdj_sinc_bank_t bank,const int16_t*s,uint32_t t_q16,int16_t*l,int16_t*r){
  uint32_t ph=t_q16>>10, sub=t_q16&1023; const int16_t*c0=bank[ph],*c1=bank[ph+1];
  int32_t al=0,ar=0;
  for(int k=0;k<MDJ_SINC_TAPS;k++){ int32_t c=c0[k]+(((int32_t)(c1[k]-c0[k])*(int32_t)sub)>>10); al+=c*s[k*2]; ar+=c*s[k*2+1]; }
  al=(al+8192)>>14; ar=(ar+8192)>>14; if(al>32767)al=32767; if(al<-32768)al=-32768; if(ar>32767)ar=32767; if(ar<-32768)ar=-32768; *l=(int16_t)al; *r=(int16_t)ar;
}
static inline void mdj_sinc16(const int16_t*s,uint32_t t_q16,int16_t*l,int16_t*r){
  uint32_t ph=t_q16>>10, sub=t_q16&1023; const int16_t*c0=MDJ_SINC[ph],*c1=MDJ_SINC[ph+1];
  int32_t al=0,ar=0;
  for(int k=0;k<MDJ_SINC_TAPS;k++){ int32_t c=c0[k]+(((int32_t)(c1[k]-c0[k])*(int32_t)sub)>>10); al+=c*s[k*2]; ar+=c*s[k*2+1]; }
  al=(al+8192)>>14; ar=(ar+8192)>>14; if(al>32767)al=32767; if(al<-32768)al=-32768; if(ar>32767)ar=32767; if(ar<-32768)ar=-32768; *l=(int16_t)al; *r=(int16_t)ar;
}
/* window access: defined in mdj_pcm.h (the real player). Declared as WEAK REFERENCES so the
 * flat-buffer programs (tests, hello_deck) link without it; they never set clk.win. */
__attribute__((weak)) int  mdj_pcm_taps(struct mdj_pcm*w,uint32_t ip,const int16_t**s);   /* s -> 4 frames ip-1..ip+2, 0 = not available */
__attribute__((weak)) int  mdj_pcm_taps16(struct mdj_pcm*w,uint32_t ip,const int16_t**s); /* s -> 16 frames ip-7..ip+8, 0 = not all in the ring (caller falls back to 4 taps) */
__attribute__((weak)) void mdj_pcm_miss_cb(struct mdj_pcm*w,uint32_t ip);
__attribute__((weak)) void mdj_pcm_hint(struct mdj_pcm*w,uint32_t want,uint32_t pin);
__attribute__((weak)) void mdj_pcm_shadow(struct mdj_pcm*w,uint32_t shadow);   /* slip shadow position (or 0xffffffff): the window keeps a rolling pre-roll there */
__attribute__((weak)) uint32_t mdj_pcm_span(struct mdj_pcm*w,uint32_t ip,uint32_t n,const int16_t**s);    /* frames ip..ip+k-1 (k <= n) as the ring holds them, contiguous at *s; 0: ip is not in it */
__attribute__((weak)) uint32_t mdj_pcm_span1(struct mdj_pcm*w,uint32_t ip,uint32_t n,const int16_t**s);   /* frames ip..ip+k-1 (k <= n) contiguous at *s, each from where the per-frame path
                                                                               * takes it at a whole frame (the ring, or a cue's pre-roll, which asks for the re-centre as mdj_pcm_taps does); 0: none */
__attribute__((weak)) uint32_t mdj_pcm_floor(struct mdj_pcm*w,uint32_t ip);   /* (test player 6f2) the lowest frame whose 4 taps the ring holds while ip's are in it, else 0 */
__attribute__((weak)) int mdj_pcm_holds(struct mdj_pcm*w,uint32_t f,uint32_t n);   /* (test player 6g) 1: the ring holds frames f..f+n-1 (the audible pause's slice, mdj_deck.h) */
/* the silent stop (test player 6f2; Sander's decision of 2026-12-04, DECISIONS Q215, which decides Q204 and changes Q184: "Yes, silent stop: No
 * stutter: clean silence until the platter comes forward"): playing backwards inside the window (a backspin, a scratch under the hand, REV), the
 * sound fades out over the last MDJ_EDGE_FADE output frames before the window's lowest frame and the clock holds there, silent, as it holds at
 * the track's start (below: "reverse hit start: hold"), whatever the platter does backwards; it plays on from there, its sound fading back in,
 * when it goes forwards (the START knob's ramp as before: the deck's), and backwards again only once MDJ_EDGE_MARGIN of the source is decoded
 * below it (0.8 s): no burst of a chunk's 0.2 s between gaps, the stutter it replaces. Nothing is asked of the decoder: the window's hint (the
 * playhead, held inside it) raises no re-centre, and the decoder fills behind it in its fill order at its rule's level. Integers, no lock, no
 * allocation, no system call (SAFETY D5) */
#define MDJ_EDGE_FADE 128                       /* output frames (2.9 ms; a power of two: the fade's gain steps by 32768/128) */
#define MDJ_EDGE_MARGIN(rate) ((rate)*4/5)      /* 0.8 s of the source */
/* the frame just written at *o: faded back in after a hold, and out within MDJ_EDGE_FADE output frames of the edge lo when going backwards (arate:
 * the rate's size, 32.32) */
static inline void mdj_clock_fade(mdj_clock_t*c,int16_t*o,uint32_t lo,int64_t arate){
  int32_t g=32768; if(c->edge_in){ g=(MDJ_EDGE_FADE-c->edge_in)<<8; c->edge_in--; }
  if(lo){ int64_t d=(c->pos-((int64_t)lo<<32))/arate; if(d<MDJ_EDGE_FADE&&(int32_t)d<<8<g) g=(int32_t)d<<8; }
  o[0]=(int16_t)((o[0]*g)>>15); o[1]=(int16_t)((o[1]*g)>>15); }
/* render n output frames; returns frames rendered (0 at end / not playing / window underrun).
 * Two runs instead of a frame at a time (test player 5.1, FINDINGS Addendum 77 §10, §11), each giving what the per-frame path gives, bit for bit:
 * at exactly 1.0 from a whole frame each frame out IS a frame in (the sinc's phase 0 is the unit impulse, and at 1.0 the bank is always the
 * full-band one; Catmull-Rom at t = 0 gives p1), so the frames are copied as the window holds them (mdj_pcm_span1); and the 16 taps come from a
 * run of the ring looked up once (mdj_pcm_span), not from a lookup a frame (its slot is a division, a library call on the ARM926). A run holds
 * for the rest of this call: on the unit the decoder thread does not run inside the audio thread's render (one core, the render SCHED_FIFO), and
 * the window never gives up frames at the playhead (it drops them 20 s behind it, and a re-centre is the audio thread's own request) */
static inline uint32_t mdj_clock_render(mdj_clock_t*c,int16_t*out,uint32_t n){
  if(!c->playing||(!c->src&&!c->win)) { memset(out,0,n*4); return 0; }
  uint32_t done=0; if(!c->no_aa) c->aa_bank=mdj_sinc_bank_index(c->rate_q32,c->aa_bank); mdj_sinc_bank_t bank=mdj_sinc_bank(c->no_aa?0:c->aa_bank);
  uint32_t lo=0; int64_t ar=c->rate_q32<0?-c->rate_q32:c->rate_q32, fz=INT64_MIN;  /* the silent stop (above): the window's edge while going backwards inside it, else 0; where its fade begins */
  if(c->edge&&c->pos!=c->edge_at) c->edge=0;                                 /* (moved by something else: a jump, a loop, the slip's return) */
  if(c->win&&mdj_pcm_floor&&(c->rate_q32<0||c->edge)){ uint32_t ip0=(uint32_t)(c->pos>>32); lo=mdj_pcm_floor(c->win,ip0);
    if(c->edge){ if(lo&&c->rate_q32<=0&&ip0-lo<MDJ_EDGE_MARGIN(c->rate)){ c->stops++; memset(out,0,n*4); return n; }   /* held: silent */
      c->edge=0; c->edge_in=MDJ_EDGE_FADE; }                                   /* on from the held frame: forwards, or backwards with 0.8 s below it */
    if(c->rate_q32>=0) lo=0; else if(lo) fz=((int64_t)lo<<32)+ar*MDJ_EDGE_FADE; }
  int one=c->rate_q32==((int64_t)1<<32)&&c->win&&mdj_pcm_span1&&!c->edge_in;   /* exactly 1.0 through the window: whole frames are copied (not while fading in) */
  const int16_t*sp_s=0; int64_t sp_lo=0, sp_hi=0;                             /* the run of the ring the 16 taps come from: frames sp_lo..sp_hi-1 at sp_s */
  for(;done<n;done++){
    int64_t ip=c->pos>>32; uint32_t frac=(uint32_t)((c->pos&0xffffffff)>>16); /* Q16 */
    if(ip<1){ c->pos=(int64_t)1<<32; if(c->rate_q32<=0){ memset(out+done*2,0,(n-done)*4); return n; } ip=1; frac=0; } /* reverse hit start: hold */
    if(ip<lo){ c->pos=c->edge_at=(int64_t)lo<<32; c->edge=1; c->stops++; memset(out+done*2,0,(n-done)*4); return n; }   /* ... and the window's edge (6f2): the silent stop */
    if(ip+2>=c->src_frames){ c->playing=0; c->ended=1; memset(out+done*2,0,(n-done)*4); break; }   /* end of track: the app sees `ended` (play mode CONTINUE, Addendum 35) */
    if(one&&frac==0){ int64_t lim=(int64_t)c->src_frames-2-ip; if(lim>(int64_t)(n-done)) lim=n-done;   /* (up to the frame the end-of-track test above stops before) */
      const int16_t*cs; uint32_t k=mdj_pcm_span1(c->win,(uint32_t)ip,(uint32_t)lim,&cs);
      if(k){ memcpy(out+done*2,cs,(size_t)k*4); c->pos+=(int64_t)k<<32; done+=k-1; continue; } }   /* (0: a miss, below) */
    const int16_t*s;
    if(c->interp){                                                             /* windowed sinc when all 16 taps are at hand, else the 4-tap path below (edges, cue cache) */
      const int16_t*s16=0;
      if(c->win){
        if(mdj_pcm_span&&ip>=8){ if(!(ip-7>=sp_lo&&ip+9<=sp_hi)){ const int16_t*ss; uint32_t w=(uint32_t)(((uint64_t)(n-done)*(uint64_t)(c->rate_q32<0?-c->rate_q32:c->rate_q32))>>32)+18;
            uint32_t k=mdj_pcm_span(c->win,(uint32_t)(ip-7),w,&ss); if(k>=16){ sp_lo=ip-7; sp_hi=ip-7+k; sp_s=ss; } else sp_lo=sp_hi=0; }   /* (what the rest of the call
                                                                               * reads going forward; a run shorter than the taps, at the window's or the ring's end: the lookup below) */
          if(ip-7>=sp_lo&&ip+9<=sp_hi) s16=sp_s+(size_t)(ip-7-sp_lo)*2; }
        if(!s16&&mdj_pcm_taps16) mdj_pcm_taps16(c->win,(uint32_t)ip,&s16); }
      else if(ip>=8&&ip+9<=c->src_frames) s16=c->src+(ip-7)*2;
      if(s16){ mdj_sinc16b(bank,s16,frac,&out[done*2],&out[done*2+1]); if(c->edge_in||c->pos<fz) mdj_clock_fade(c,out+done*2,lo,ar); c->pos+=c->rate_q32; continue; } }
    if(c->win){ if(!mdj_pcm_taps(c->win,(uint32_t)ip,&s)){ mdj_pcm_miss_cb(c->win,(uint32_t)ip); memset(out+done*2,0,(n-done)*4); break; } }   /* underrun: hold position */
    else s=c->src+(ip-1)*2;
    out[done*2]  =mdj_crom(s[0],s[2],s[4],s[6],frac);
    out[done*2+1]=mdj_crom(s[1],s[3],s[5],s[7],frac);
    if(c->edge_in||c->pos<fz) mdj_clock_fade(c,out+done*2,lo,ar);
    c->pos+=c->rate_q32;
  }
  if(lo&&c->pos<((int64_t)lo<<32)){ c->pos=c->edge_at=(int64_t)lo<<32; c->edge=1; }   /* (6f2: the edge crossed by the call's last frame: held from the next
                                                                                    * call on, which would otherwise find the playhead under the window's floor) */
  return done;
}
#endif
