/* mdj_pcm.h — the decoded-PCM window between the MP3 decoder and the playback clock.
 *
 * 64 MB of RAM rules out decoding a whole track (10.6 MB/min), so the clock reads from a RING
 * of consecutive frames [base, base+len) at absolute frame addresses (slot = frame % cap).
 * Default: 60 s (10.6 MB at 44.1 k) with 20 s kept BEHIND the playhead so scratching backwards,
 * reverse play, slip returns and loops up to 32 beats never leave the window.
 *
 * Two parties, lock-free on the single in-order ARM926 core:
 *  - the AUDIO thread reads frames (mdj_pcm_get4 for the resampler taps). When the frames it
 *    needs are not in the window it outputs silence, holds the position, and publishes the
 *    position in `want` + raises `seek_req`.
 *  - the DECODER thread calls mdj_pcm_fill_step() in a loop: it re-centres the window on a
 *    seek request (decode forward from `want` first so audio resumes after ONE MP3 frame,
 *    ~3 ms, then back-fills the behind margin), otherwise keeps `ahead` frames decoded ahead
 *    of `want`, dropping the oldest frames beyond `keep_behind` (never past `pin`, the
 *    active loop's in-point). While a cue's pre-roll plays the playhead just above the
 *    window's top, it fills on from the top instead (test player 6a, FINDINGS Addendum 78 §6).
 *    After a jump, Gemini's order since test player 6d (FINDINGS Addendum 81 §1-§2): 2 s ahead
 *    and 2 s behind, ahead to 4 s, the whole behind margin, then the rest ahead; behind first
 *    while the playhead moves backwards.
 * Publication order: data is copied into free slots first, then base/len are updated (32-bit
 * stores, atomic on ARM) behind a compiler barrier; a reader can only ever see a range that
 * is a subset of the valid frames.
 * The pre-rolls (test player 6f; Sander's decisions of 2026-12-01, DECISIONS Q199's first item and Q203's second: "4 s of sound kept ready
 * before each hot cue and the CUE point"): each cue point keeps its slot while it stays set (mdj_pcm_set_cues), so a changed cue rebuilds
 * only its own pre-roll; each slot's state word (`valid`: bit 0 built, the rest the slot's generation) is published by the decoder with a
 * compare-and-swap, so a pre-roll built for a point that moved meanwhile is never published. The CUE point and the hot cues also keep the
 * `before` frames ahead of the point (4 s, at most MDJ_PCM_BEFORE_CAP), the decoder's own buffers (`bef`): built when it is idle, after the
 * part from the point on, copied from the window when it holds them, else decoded a piece a step; at a far jump onto such a point the
 * decoder copies the two parts into the window instead of decoding them (mdj_pcm_fill_step's re-centre), and the fill order goes on as
 * before. The part from the point on is today's: the audio thread plays from it as before and never reads the part before it.
 * Since test player 6f2 (Sander's decision of 2026-12-04, DECISIONS Q217: "2 s kept ready after each hot cue and the CUE point (44.1/48 kHz)";
 * the jump study's d, work/jump_screen/REPORT.md, outside the tree) the part from the CUE point and from each hot cue on is longer at 48 kHz
 * and below: 2 s as 6f2 was first built, 1 s since Sander's decision of 2026-12-05 (DECISIONS Q218: "1 s store", for the memory limits) —
 * `after`: 44,100 frames at 44.1 kHz, 48,000 at 48, at most 1 s of 48 kHz, 192,000 B — so that a far jump onto such a point starts with 1 s
 * ahead in the window (rule U's threshold: under U the decoder then hurries briefly to 1.5 s, where 2 s needed no hurry); above 48 kHz it
 * stays the pre-roll's 0.544 s, sized in time (DECISIONS Q144); the memory cues' as before. The main loop allocates a new slot's buffer at
 * the pre-roll's size, as before; the decoder alone gives a slot a buffer of another size, only while the slot is invalid (as it builds it,
 * in mdj_pcm_fill_step's idle step), and gives a slot that holds no point the pre-roll's size back, so that only the points that need the
 * longer part hold one (SAFETY D4). */
#ifndef MDJ_PCM_H
#define MDJ_PCM_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mdj_src.h"
#include "mdj_engine.h"

#ifndef MDJ_PCM_BARRIER
#define MDJ_PCM_BARRIER() __asm__ __volatile__("" ::: "memory")   /* (tests/preroll_test.c looks at the window and the slots at each one:
                                                                                    * the write orders a reader relies on, test player 6f's check, low 5) */
#endif
#ifndef MDJ_PCM_PUBLISH_HOOK
#define MDJ_PCM_PUBLISH_HOOK(p,i) ((void)0)   /* tests/preroll_test.c: the main loop moving a slot's point between its build and its publish */
#endif
#ifndef MDJ_PCM_SET_HOOK
#define MDJ_PCM_SET_HOOK(p) ((void)0)         /* tests/preroll_test.c [12]: the decoder running after any one of mdj_pcm_set_cues's stores (the main loop
                                               * preempted there; release A60's review, its low L1) */
#endif
#define MDJ_PCM_NOPIN 0xffffffffu
#define MDJ_PCM_NCUE 16
#define MDJ_PCM_PREROLL 24000             /* ~0.54 s at 44.1 k: covers the ring's catch-up after a far jump many times over; the pre-roll is
                                           * this long in time at any rate, never shorter in frames (mdj_pcm_t.preroll, FINDINGS Addendum 78 §7) */
#define MDJ_PCM_BACKCHUNK 8               /* MP3 frames decoded per back-fill step (one seek per chunk instead of one per frame) */
#define MDJ_PCM_DIRSTEP 256               /* the playhead's move the decoder takes for a direction (a 256-frame period at 1x; test player 6d) */
#define MDJ_PCM_BEFORE_S 4                /* test player 6f (DECISIONS Q199, Q203): the seconds kept decoded before the CUE point and each hot cue ... */
#define MDJ_PCM_BEFORE_CAP (4u*48000u)    /* ... at most this many frames: 4 s at 48 kHz and below, 2 s at 96 kHz, 1 s at 192 kHz (768,000 B, 48 kHz's 4 s) */
#define MDJ_PCM_READY_S 12                /* the VINYL lights (test player 6f): a big backspin is safe from 12 s decoded behind (mdj_pcm_backspin_ready) */
#define MDJ_PCM_AFTER_S 1                 /* test player 6f2 (DECISIONS Q217; 1 s since Q218, 2 s as first built): the seconds kept from the CUE point and each hot cue on, at 48 kHz and below */
/* what a fill step did (mdj_pcm_t.kind, for the frame recorder: mdj_framerec.h): nothing; decoded forward; back-filled a chunk; re-centred
 * (a seek, then forward); copied a pre-roll into the window at a far jump; built a pre-roll from the point on; decoded a piece of a before
 * part; copied a before part from the window; the slip shadow's pre-roll */
enum { MDJ_PCM_K_IDLE=0, MDJ_PCM_K_FWD=1, MDJ_PCM_K_BACK=2, MDJ_PCM_K_RECENTRE=3, MDJ_PCM_K_COPY=4, MDJ_PCM_K_PRE=5, MDJ_PCM_K_BEF=6, MDJ_PCM_K_BEFWIN=7, MDJ_PCM_K_SHADOW=8 };

typedef struct { uint32_t start, len; volatile int valid; int16_t*buf; } mdj_pcm_cue_t;   /* one pre-roll cache entry; valid: bit 0 built, the rest the
                                                                                         * slot's generation (test player 6f: read it as valid&1) */
typedef struct mdj_pcm {
  int16_t*ring; uint32_t cap;
  volatile uint32_t base, len;          /* valid frames [base, base+len) */
  uint32_t keep_behind, ahead, near;    /* policy, frames: margins to keep; `near` = what is filled FIRST on both sides after a jump */
  uint32_t ahead_lo, ahead_hi, behind_lo, rev_from;   /* test player 6d (FINDINGS Addendum 81 §1-§3): after the near margins ahead to ahead_lo (4 s), a
                                           forward run on to ahead_hi (4.5 s), then the whole behind margin; the decoder urgent until ahead_lo ahead and
                                           behind_lo (7 s) behind (mdj_decprio.h); backwards, behind first under rev_from (6.7 s) */
  uint32_t dir_at; int rev, rev_run;    /* the decoder's own: where it last saw the playhead move, backwards or not, and a behind-first run going on */
  volatile uint32_t want;               /* playhead (audio thread -> decoder) */
  volatile uint32_t pin;                /* never drop frames >= pin (loop in-point), or MDJ_PCM_NOPIN */
  volatile int seek_req;                /* audio thread: "want is not in the window" */
  volatile int underruns;               /* statistics */
  uint32_t total;                       /* track length in frames (from the decoder) */
  mdj_src_t*mp3;                        /* the source (MP3/WAV/AIFF/FLAC, mdj_src.h; owned by the decoder thread) */
  int64_t dec_pos;                      /* the decoder's next output frame (== base+len while appending) */
  int16_t tmp[MDJ_PCM_BACKCHUNK*1152*2]; int16_t taps[4*2]; int16_t taps16[16*2];
  /* hot/memory cue PRE-ROLL cache: `preroll` frames decoded at each cue point so a jump
   * outside the window plays instantly from here while the ring re-centres behind it */
  mdj_pcm_cue_t cue[MDJ_PCM_NCUE]; int ncue; volatile int cue_gen, cue_done_gen;
  uint32_t preroll;                     /* a pre-roll's frames: 0.544 s of the source (MDJ_PCM_PREROLL x rate / 44.1 kHz, at least MDJ_PCM_PREROLL), set
                                           at init: 24,000 at 44.1 kHz as before, 26,122 at 48, 52,244 at 96 and 104,489 at 192 kHz, where the fixed 24,000
                                           frames were 0.25 and 0.125 s (test player 6a, FINDINGS Addendum 78 §7) */
  volatile uint32_t shadow;             /* slip: the shadow clock's position, or MDJ_PCM_NOPIN. The last cue slot is a rolling pre-roll
                                           at the shadow so leaving slip plays instantly even when the shadow is outside the window (Addendum 33) */
  /* test player 6f: the slots' points (the main loop's, mdj_pcm_set_cues): cue_prio, the point's place in the list (the build order: the CUE
   * point first, then the hot cues, then the memory cues), -1 for a slot that holds none; cue_bw, 1 for the CUE point and the hot cues (a
   * before part kept too). A slot's published start, len and state (cue[]: what the audio thread reads) are the decoder's alone but for
   * the main loop's invalidation (the state's next generation, one store). The decoder's own: what each slot's buffer holds from the point
   * on (aft_at, aft_n: its first frame and frames)
   * and its before part (bef: the frames [start, start+len) of the `at - start` ahead of the after part at `at`, complete when len reaches
   * them; cap, the buffer's frames); pr_pos, where the source stands after a before part's piece (the next piece without a seek), or -1 */
  int8_t cue_prio[MDJ_PCM_NCUE]; uint8_t cue_bw[MDJ_PCM_NCUE]; uint32_t cue_pt[MDJ_PCM_NCUE];   /* cue_pt: the slot's point less 8 (the taps), as the main loop set it */
  uint32_t aft_at[MDJ_PCM_NCUE], aft_n[MDJ_PCM_NCUE];
  struct { int16_t*buf; uint32_t cap, start, len, at; } bef[MDJ_PCM_NCUE];
  uint32_t before;                      /* the frames kept before such a point: MDJ_PCM_BEFORE_S of the source, at most MDJ_PCM_BEFORE_CAP (0: none) */
  uint32_t after;                       /* test player 6f2: the frames kept from such a point on: MDJ_PCM_AFTER_S of the source at 48 kHz and below, else
                                           (and never fewer than) the pre-roll's */
  uint32_t aft_cap[MDJ_PCM_NCUE];       /* the decoder's: the frames of the buffer it gave a slot, 0 for the main loop's (the pre-roll's) */
  const volatile int*rt;                /* (release A60's review, its low L2) 0: the decoder may free a slot's buffer (the sim and the tests: one thread renders
                                           and decodes); else it may only while *rt is 1, the audio thread's SCHED_FIFO granted (mdj_pcm_aft_size) */
  uint32_t ready_behind;                /* the VINYL lights: 12 s of the source behind, at most the behind margin (keep_behind) */
  int64_t pr_pos;
  uint32_t bef_nomem;                   /* before parts that found no memory (none kept for that point) */
  volatile int kind;                    /* the last step's kind (MDJ_PCM_K_*), and how many re-centres and pre-roll copies so far, and the frames copied
                                           (a copy at a far jump, a before part from the window): the decoder's */
  volatile uint32_t recentres, copies, copied;
} mdj_pcm_t;
#define MDJ_PCM_SHADOW_SLOT (MDJ_PCM_NCUE-1)

static inline int mdj_pcm_init(mdj_pcm_t*p,mdj_src_t*mp3,uint32_t seconds,uint32_t behind_seconds){
  memset(p,0,sizeof *p); p->mp3=mp3;
  uint32_t cr=mp3->rate>48000?48000:mp3->rate;                                   /* the window is a RAM budget (60 s x 48 kHz x 4 B = 11.5 MB at most): a 96 kHz source gets 30 s */
  p->cap=seconds*cr; p->ring=(int16_t*)malloc((size_t)p->cap*4); if(!p->ring) return -1;
  p->keep_behind=behind_seconds*cr; p->ahead=p->cap-p->keep_behind-mp3->rate; p->near=mp3->rate*2; if(p->near>p->ahead) p->near=p->ahead; if(p->near>p->keep_behind) p->near=p->keep_behind; p->total=(uint32_t)mp3->total; p->pin=MDJ_PCM_NOPIN;
  p->ahead_lo=mp3->rate*4; p->ahead_hi=p->ahead_lo+mp3->rate/2; p->behind_lo=mp3->rate*7; p->rev_from=mp3->rate*20/3;     /* 4, 4.5, 7 and 6.7 s, each at most its side's margin */
  if(p->ahead_lo>p->ahead) p->ahead_lo=p->ahead; if(p->ahead_hi>p->ahead) p->ahead_hi=p->ahead; if(p->behind_lo>p->keep_behind) p->behind_lo=p->keep_behind; if(p->rev_from>p->keep_behind) p->rev_from=p->keep_behind;
  p->base=0; p->len=0; p->want=0; p->seek_req=1; p->dec_pos=0; p->shadow=MDJ_PCM_NOPIN;
  p->preroll=(uint32_t)((uint64_t)MDJ_PCM_PREROLL*mp3->rate/44100); if(p->preroll<MDJ_PCM_PREROLL) p->preroll=MDJ_PCM_PREROLL;   /* (rate <= 192 kHz: mdj_src_open) */
  p->before=mp3->rate*MDJ_PCM_BEFORE_S; if(p->before>MDJ_PCM_BEFORE_CAP) p->before=MDJ_PCM_BEFORE_CAP;                                 /* test player 6f */
  p->after=mp3->rate>48000?0:mp3->rate*MDJ_PCM_AFTER_S; if(p->after<p->preroll) p->after=p->preroll;                                    /* test player 6f2 */
  p->ready_behind=mp3->rate*MDJ_PCM_READY_S; if(p->ready_behind>p->keep_behind) p->ready_behind=p->keep_behind;
  for(int i=0;i<MDJ_PCM_NCUE;i++) p->cue_prio[i]=-1; p->pr_pos=-1; return 0;
}
static inline void mdj_pcm_free(mdj_pcm_t*p){ free(p->ring); p->ring=0; for(int i=0;i<MDJ_PCM_NCUE;i++){ free(p->cue[i].buf); p->cue[i].buf=0; free(p->bef[i].buf); p->bef[i].buf=0; p->bef[i].cap=0; } }
/* register the cue points to pre-roll (the CUE point, the hot cues, the memory cues, in that order; call again when they change): the first
 * nb (the CUE point and the hot cues) keep a before part too. Audio-thread safe: a slot's new point is written first, then the slot is
 * invalidated (the next generation); the decoder thread builds it, writes its start and length while it is invalid and publishes it by a
 * compare-and-swap from the generation it read before it read the point — so a slot published holds what it says, and one whose point
 * changed meanwhile is not published but built again.
 * Since test player 6f a point kept keeps its slot and what is built for it (the old way invalidated every slot: a changed cue rebuilt them
 * all); a new point takes a slot no point keeps; a point named twice (the CUE point on a hot cue) gets one slot; a slot whose point is gone
 * holds none. The main loop's (it allocates a buffer: never under the deck lock, player-1) */
__attribute__((noinline,unused)) static void mdj_pcm_set_cues(mdj_pcm_t*p,const uint32_t*frames,int n,int nb){
  enum { S=MDJ_PCM_SHADOW_SLOT };                                                    /* the last slot belongs to the slip shadow */
  uint32_t st[S]; uint8_t bw[S]; int8_t at[S]; uint8_t used[S]; int m=0;
  if(n>S) n=S;
  for(int k=0;k<n;k++){ uint32_t f=frames[k]>8?frames[k]-8:0; int j=0; while(j<m&&st[j]!=f) j++;
    if(j<m){ if(k<nb) bw[j]=1; continue; } st[m]=f; bw[m]=(uint8_t)(k<nb); m++; }
  memset(used,0,sizeof used);
  for(int k=0;k<m;k++){ at[k]=-1; for(int i=0;i<S;i++) if(!used[i]&&p->cue_prio[i]>=0&&p->cue_pt[i]==st[k]){ at[k]=(int8_t)i; used[i]=1; break; } }   /* kept: its slot */
  for(int i=0;i<S;i++){ int keep=0; for(int k=0;k<m;k++) if(at[k]==i) keep=1;
    if(!keep&&p->cue_prio[i]>=0){ p->cue_prio[i]=-1; MDJ_PCM_SET_HOOK(p); MDJ_PCM_BARRIER(); p->cue[i].valid=(p->cue[i].valid|1)+1; MDJ_PCM_SET_HOOK(p); } }   /* its point gone: none,
                                                                                    * invalid (the next generation) */
  for(int k=0;k<m;k++) if(at[k]<0){ int i=0; while(used[i]) i++; at[k]=(int8_t)i; used[i]=1; mdj_pcm_cue_t*c=&p->cue[i];   /* new: a free slot (there are S, and at most S points) */
      if(!c->buf) c->buf=(int16_t*)malloc((size_t)p->preroll*4); MDJ_PCM_SET_HOOK(p);
      p->cue_pt[i]=st[k]; MDJ_PCM_SET_HOOK(p); MDJ_PCM_BARRIER(); c->valid=(c->valid|1)+1; MDJ_PCM_SET_HOOK(p); }   /* the point first, then invalid: the decoder reads the state
                                                                                    * before the point */
  for(int k=0;k<m;k++){ int i=at[k]; if(p->cue_prio[i]>=0&&p->cue_bw[i]!=bw[k]&&p->after!=p->preroll){ p->cue_bw[i]=bw[k]; MDJ_PCM_SET_HOOK(p); MDJ_PCM_BARRIER();
      p->cue[i].valid=(p->cue[i].valid|1)+1; MDJ_PCM_SET_HOOK(p); }               /* (6f2: a point kept, a hot cue now or no more: built again at its part's size. Its
                                                                                    * kind first, then invalid, as the point: a decoder that read the new generation reads the
                                                                                    * new kind; release A60's review, its low L1: stored after, a build in between took the old
                                                                                    * size, and the slot published for good) */
    p->cue_bw[i]=bw[k]; MDJ_PCM_SET_HOOK(p); MDJ_PCM_BARRIER(); p->cue_prio[i]=(int8_t)k; MDJ_PCM_SET_HOOK(p); }
  int hi=0; for(int i=0;i<S;i++) if(p->cue_prio[i]>=0) hi=i+1;
  p->ncue=hi; MDJ_PCM_SET_HOOK(p); MDJ_PCM_BARRIER(); p->cue_gen++; MDJ_PCM_SET_HOOK(p);
}
/* audio side: 4 taps from the pre-roll cache (frames ip-1..ip+2), or 0. The pointer is good for this render only: since test player 6f2 the decoder
 * may free an invalidated slot's buffer (mdj_pcm_aft_size), on the device only while this thread runs SCHED_FIFO (`rt`): safe then on the one core (SAFETY D5) */
static inline int mdj_pcm_cue_taps(mdj_pcm_t*p,uint32_t ip,const int16_t**s){
  for(int i=0;i<MDJ_PCM_NCUE;i++){ if(!(p->cue[i].valid&1)) continue; uint32_t st=p->cue[i].start, ln=p->cue[i].len;
    if(ip>=st+1&&ip+3<=st+ln){ *s=p->cue[i].buf+(size_t)(ip-1-st)*2; return 1; } }
  return 0;
}
/* decoder side: does a valid pre-roll hold frame f and at least an MP3 frame's 1152 frames after it? (the far-jump guard below, FINDINGS
 * Addendum 78 §6; the far-jump study's `bo`) */
static inline int mdj_pcm_cue_covers(const mdj_pcm_t*p,uint32_t f){
  for(int i=0;i<MDJ_PCM_NCUE;i++){ if(!(p->cue[i].valid&1)) continue; uint32_t st=p->cue[i].start, ln=p->cue[i].len; if(ln>=1152&&f>=st&&f+1152<=st+ln) return 1; }
  return 0; }
/* audio side: are frames f..f+n-1 available? (n small) */
static inline int mdj_pcm_has(const mdj_pcm_t*p,uint32_t f,uint32_t n){ uint32_t b=p->base,l=p->len; return f>=b&&f+n<=b+l; }
/* the main loop's (the VINYL lights, test player 6f; the jump study's indication, DECISIONS Q203): is a big backspin safe? Not while a
 * re-centre is pending or the playhead is outside the window; then when the window holds ready_behind decoded behind the playhead (12 s, at
 * most its behind margin: 10 s at 96 kHz, 5 s at 192 kHz), or reaches the track's start, or the active loop's in-point (lo; MDJ_PCM_NOPIN:
 * no loop). The window's fields read without a lock: a hint, as the decoder's priority reads them */
static inline int mdj_pcm_backspin_ready(const mdj_pcm_t*p,uint32_t lo){
  uint32_t b=p->base,l=p->len,w=p->want; if(p->seek_req||!l||w<b||w>b+l) return 0;
  return !b||(lo!=MDJ_PCM_NOPIN&&b<=lo)||w-b>=p->ready_behind; }
static inline const int16_t* mdj_pcm_frame(const mdj_pcm_t*p,uint32_t f){ return p->ring+(size_t)(f%p->cap)*2; }
/* audio side: report an underrun at frame f (position is held by the caller) */
static inline void mdj_pcm_miss(mdj_pcm_t*p,uint32_t f){ p->want=f; MDJ_PCM_BARRIER(); p->seek_req=1; p->underruns++; }

/* decoder side helpers */
static inline void mdj_pcm_copy_in(mdj_pcm_t*p,uint32_t f,const int16_t*src,uint32_t n){
  while(n){ uint32_t slot=f%p->cap, run=p->cap-slot; if(run>n)run=n; memcpy(p->ring+(size_t)slot*2,src,(size_t)run*4); f+=run; src+=run*2; n-=run; } }
/* append frames from the decoder at base+len; drops old frames first if the ring is full (respecting keep_behind/pin) */
static inline int mdj_pcm_append(mdj_pcm_t*p,uint32_t n){
  uint32_t b=p->base,l=p->len;
  if(l+n>p->cap){ uint32_t w=p->want; uint32_t floor=(w>p->keep_behind)?w-p->keep_behind:0; if(p->pin!=MDJ_PCM_NOPIN&&p->pin<floor) floor=p->pin;
    uint32_t drop=(floor>b)?floor-b:0; if(drop>l) drop=l; uint32_t need=l+n-p->cap; if(drop<need) return 0;      /* cannot make room without eating the margin */
    drop=need; p->len=l-drop; MDJ_PCM_BARRIER(); p->base=b+drop; MDJ_PCM_BARRIER(); b+=drop; l-=drop; }
  mdj_pcm_copy_in(p,b+l,p->tmp,n); MDJ_PCM_BARRIER(); p->len=l+n; return (int)n;
}
#ifdef MDJ_PCM_DEBUG
void (*mdj_pcm_debug_hook)(uint32_t frame,const int16_t*pcm,uint32_t n,const char*where)=0;
#define MDJ_PCM_DBG(f,pcm,n,where) do{ if(mdj_pcm_debug_hook) mdj_pcm_debug_hook((f),(pcm),(n),(where)); }while(0)
#else
#define MDJ_PCM_DBG(f,pcm,n,where) do{}while(0)
#endif
/* decoder side (test player 6f): frames [f, f+n) of the window copied out of the ring (they are in it: the decoder, their one writer, asks) */
static inline void mdj_pcm_copy_out(const mdj_pcm_t*p,uint32_t f,int16_t*dst,uint32_t n){
  while(n){ uint32_t slot=f%p->cap, run=p->cap-slot; if(run>n)run=n; memcpy(dst,p->ring+(size_t)slot*2,(size_t)run*4); f+=run; dst+=run*2; n-=run; } }
/* decoder side (test player 6f): the slot of a CUE point or hot cue whose pre-roll holds the playhead's taps (frames w-1..w+2), built for
 * the point the slot holds now — its part from the point on published for it (bit 0 of its state) and as the decoder's own record says
 * the buffer holds it (aft_at, aft_n), its before part complete up to that part's first frame; -1 for none. A point moved meanwhile does
 * not pass (the main loop writes a slot's new point, then its state: read here the other way round) */
static inline int mdj_pcm_pre_slot(const mdj_pcm_t*p,uint32_t w){
  for(int i=0;i<MDJ_PCM_SHADOW_SLOT;i++){ if(p->cue_prio[i]<0||!p->cue_bw[i]) continue;
    int v=p->cue[i].valid; MDJ_PCM_BARRIER(); uint32_t s=p->cue_pt[i];
    if(!(v&1)||p->aft_at[i]!=s||p->cue[i].start!=s||!p->aft_n[i]||p->bef[i].at!=s||!p->bef[i].len||p->bef[i].start+p->bef[i].len!=s) continue;
    if(w>=p->bef[i].start+1&&w+3<=s+p->aft_n[i]&&p->bef[i].len+p->aft_n[i]<=p->cap) return i; }
  return -1; }
/* ... and copied into the window in place of the re-centre's decode (DECISIONS Q199, Q203): the window emptied first, as a re-centre empties
 * it, the before part's and the after part's frames put into the ring, then published; frames as the window would decode them, at their
 * places. The fill order goes on from there (2 s ahead first, as after any far jump) */
static inline uint32_t mdj_pcm_pre_copy(mdj_pcm_t*p,int i){
  uint32_t lo=p->bef[i].start, n0=p->bef[i].len, n1=p->aft_n[i];
  p->len=0; MDJ_PCM_BARRIER(); p->base=lo; MDJ_PCM_BARRIER();
  mdj_pcm_copy_in(p,lo,p->bef[i].buf,n0); mdj_pcm_copy_in(p,lo+n0,p->cue[i].buf,n1);
  MDJ_PCM_DBG(lo,p->bef[i].buf,n0,"copy"); MDJ_PCM_DBG(lo+n0,p->cue[i].buf,n1,"copy");
  MDJ_PCM_BARRIER(); p->len=n0+n1; p->dec_pos=-1; p->pr_pos=-1; p->recentres++; p->copies++; p->copied+=n0+n1; p->kind=MDJ_PCM_K_COPY; return n0+n1; }
/* decoder side (test player 6f2): slot i's buffer, the slot invalid, made to hold `need` frames (1 s from a hot cue at 48 kHz and below since Q218, else the
 * pre-roll's); the frames it holds then (no memory for another: the buffer it has, at most `need`).
 * It FREES the slot's old buffer, which the audio thread reads without a lock (mdj_pcm_cue_taps, mdj_pcm_span1_inline: the state's bit 0 checked,
 * then the buffer read within the same render, no pointer kept across renders). The slot is invalid here, so a render that starts now never takes
 * it; but one that checked the state just before the main loop invalidated the slot (mdj_pcm_set_cues) still reads it. That is safe only because
 * the audio thread runs SCHED_FIFO on the unit's one core: no ordinary thread (the main loop, this decoder) runs inside one of its renders, so the
 * invalidation and this free cannot fall between its check and its reads. Without SCHED_FIFO, or on more than one core, the render could read freed
 * memory — the 1 s part (176-192 kB) is likely a mapping of its own, unmapped on free: a fault, not stale samples. So since release A60's review (its
 * low L2) a window with `rt` set (the device's decoder thread sets it: src/mdj_player.c's dec_thread) resizes only while *rt is 1, the audio thread's
 * SCHED_FIFO granted (thread_prio_audio); refused or not known yet, no buffer is freed or replaced: every part keeps the buffer it has, as when no memory
 * is there for another (the CUE point's and the hot cues' parts the pre-roll's 0.544 s, as before 6f2). Still not covered: the kernel's RT throttle
 * cutting a render short under an overload of the real-time threads (SAFETY D5). Before 6f2 a slot's buffer was never freed while the window lived, and
 * that interleaving gave stale samples at worst (test player 6f2's check, low L1; SAFETY D5) */
static inline uint32_t mdj_pcm_aft_size(mdj_pcm_t*p,int i,uint32_t need){
  uint32_t have=p->aft_cap[i]?p->aft_cap[i]:p->preroll; if(have==need) return need;
  int16_t*b=p->rt&&__atomic_load_n(p->rt,__ATOMIC_RELAXED)!=1?0:(int16_t*)malloc((size_t)need*4); if(!b) return have<need?have:need;
  free(p->cue[i].buf); p->cue[i].buf=b; p->aft_cap[i]=need==p->preroll?0:need; return need; }
/* one decoder step; returns frames decoded (0 = idle / end). Call in a loop with a short sleep when 0. */
static inline int mdj_pcm_fill_step(mdj_pcm_t*p){
  mdj_src_t*m=p->mp3; uint32_t w=p->want; int recentred=0;
#ifdef MDJ_PCM_DEBUG
  static int trace=-1; if(trace<0) trace=getenv("MDJ_PCM_TRACE")!=0; if(trace) fprintf(stderr,"fill_step: want %u seek_req %d base %u len %u dec_pos %lld src.pos %lld\n",w,p->seek_req,p->base,p->len,(long long)p->dec_pos,(long long)m->pos);
#endif
  if(p->seek_req){ if(m->offline){ p->kind=MDJ_PCM_K_IDLE; return 0; }    /* stick gone: keep what the window holds; the re-centre stays pending (Addendum 35) */
    p->seek_req=0;
    /* A playhead just UNDER the window (a backward scratch that ran out of the window's bottom) is a back-fill, not a
     * re-centre: re-centring puts a tiny window just above it, fills forward, and the next period misses again — one
     * re-centre per period for as long as the scratch lasts (Addendum 37: 100 underruns in a row, twice an hour). */
    /* ... and AT the window's first frame counts as under too: the deck reads taps ip-1..ip+2, so ip == base already
     * misses (it needs base-1). With the strict w < base, a backward drift of exactly the re-centre offset per period
     * (8 frames: a platter barely dragged back, slip on) landed on the new base every period and re-centred again —
     * 62 periods of silence in a row on one seed of the soak sweep (Addendum 41). */
    int under = w<=p->base && p->base-w<=p->near && p->len>0;
    /* ... and a playhead at or above the window's TOP that a cue's pre-roll plays (test player 6a, FINDINGS Addendum 78 §6; DECISIONS Q144,
     * the far-jump study's `bo`) fills on from the top: the window that a far jump re-centred falls behind the clock that plays the pre-roll
     * beyond it, and the clock asks again every period. A re-centre there threw away what was decoded and paid a seek each time: with an
     * expensive seek (FLAC 24/96, 24/192) and the keylock's look-ahead the decoder never caught up and the pre-roll ran out — silence at
     * far jumps. "At the top": the window not empty, the playhead's taps (ip-1..ip+2) reaching above its top, up to one pre-roll above;
     * a valid pre-roll holds the playhead and an MP3 frame's 1152 frames more, so the track goes on above the top (else, as before, a
     * re-centre) */
    uint32_t t0=p->base+p->len;
    int over = p->len>0 && w+4>t0 && (w<t0||w-t0<=p->preroll) && mdj_pcm_cue_covers(p,w);
    if(!under && !over && !(w>=p->base+4&&w+4<=t0)){                     /* re-centre: forward from just before the playhead (resampler taps) */
      int ci=mdj_pcm_pre_slot(p,w); if(ci>=0) return (int)mdj_pcm_pre_copy(p,ci);   /* ... or, onto the CUE point or a hot cue with its pre-roll whole, a copy (test player 6f) */
      uint32_t from=w>8?w-8:0; mdj_src_seek(m,from); p->dec_pos=from; p->pr_pos=-1; p->len=0; MDJ_PCM_BARRIER(); p->base=from; MDJ_PCM_BARRIER(); p->recentres++; recentred=1; } }
  uint32_t b=p->base,l=p->len; uint32_t top=b+l;
  uint32_t ahead_now=top>w?top-w:0, behind_now=(w>b&&w<=top)?w-b:0;
  uint32_t floor=(w>p->keep_behind)?w-p->keep_behind:0;
  /* Priority after a jump: a little audio AHEAD (so playback continues), then a little BEHIND (so a
   * back-scratch right after a cue has data; before this a hot cue followed by a backward scratch within
   * ~3 s hit silence, the whole 40 s ahead decoded before the first frame behind: Addendum 27), then, in
   * Gemini's order since test player 6d (DECISIONS Q183, Q185; FINDINGS Addendum 81 §1), ahead to
   * ahead_lo (4 s), the whole behind margin (20 s, or the track's start), and only then the rest ahead.
   * 6c filled the rest ahead (39 s) before the behind margin: a backspin within seconds of a jump ran out
   * of the window (its session, 2026-11-29). Ahead under ahead_lo while the behind side fills: topped up
   * first, the run going on to ahead_hi (4.5 s) while the decoder stands at the top, so that a top-up
   * pays its seek (three MP3 frames' decode) once, not each frame. A jump inside the window moves nothing. */
  uint32_t lowest=floor; if(p->pin!=MDJ_PCM_NOPIN&&p->pin<lowest) lowest=p->pin;        /* back-fill never needs to go below the margin / the loop in-point */
  if(w<=b&&lowest>=b&&w>8) lowest=w-8;                                                 /* the playhead is at/under the window's bottom: the back-fill must reach it (w-1), margin or not */
  if(w<=b&&b-w<=p->near&&l+MDJ_PCM_BACKCHUNK*1152>p->cap){ l=p->cap-MDJ_PCM_BACKCHUNK*1152; p->len=l; MDJ_PCM_BARRIER(); top=b+l; }   /* ... even when the window is full: give up the newest frames at the top (the same ring slots) */
  /* Backwards (a scratch under the hand, a backspin's coast, REV; test player 6d, FINDINGS Addendum 81 §2): the direction from the playhead's
   * moves as the decoder sees them in `want` (the audio thread's hint as before: nothing new asked of it, and it waits for nothing): back by
   * MDJ_PCM_DIRSTEP frames or more but at most a near margin, backwards; back further (a jump) or on by MDJ_PCM_DIRSTEP, forwards; less, as it
   * was. Backwards with less than rev_from (6.7 s) decoded behind: behind first, whatever the ahead side holds above its near margin, on to the
   * whole margin or the track's start; a full window gives up its newest frames for it (39 s and more ahead of the playhead). Moving back, the
   * behind side is filled a whole chunk at a time past the near margins (one seek a chunk, not a seek for each period's few frames) */
  { uint32_t d0=p->dir_at; if(w+MDJ_PCM_DIRSTEP<=d0){ p->rev=d0-w<=p->near; p->dir_at=w; } else if(w>=d0+MDJ_PCM_DIRSTEP){ p->rev=0; p->dir_at=w; } }
  int whole=b-lowest>=MDJ_PCM_BACKCHUNK*1152||!lowest;
  int rev_fill=p->rev&&w>b&&w<=top&&b>floor&&(behind_now<p->rev_from||p->rev_run); p->rev_run=rev_fill;
  if(rev_fill&&whole&&l+MDJ_PCM_BACKCHUNK*1152>p->cap){ l=p->cap-MDJ_PCM_BACKCHUNK*1152; p->len=l; MDJ_PCM_BARRIER(); top=b+l; ahead_now=top-w; }   /* (more than ahead_lo stays
                                                                                    * ahead: behind < keep_behind, and ahead_lo <= ahead = cap - keep_behind - rate, rate > the chunk) */
  int fwd_ok = top<p->total, back_ok = b>lowest && l+MDJ_PCM_BACKCHUNK*1152<=p->cap, back_go = back_ok && (whole||!p->rev);
  int do_fwd = (w<=b && back_ok) ? 0 : (ahead_now<p->near && fwd_ok) ? 1 : (behind_now<p->near && back_ok) ? 0 : (rev_fill && back_go) ? 0   /* under the window: back-fill first */
             : (ahead_now<(p->dec_pos==(int64_t)top?p->ahead_hi:p->ahead_lo) && fwd_ok) ? 1 : (b>floor && back_go) ? 0 : (ahead_now<p->ahead && fwd_ok) ? 1 : back_go ? 0 : -1;
  /* slip shadow: after the playhead's near margins, keep a pre-roll at the shadow (outside the window) fresh: it moves at 1x, the
   * pre-roll is 0.54 s, so this re-decodes ~21 MP3 frames every ~0.3 s while slipping far from the playhead */
  { uint32_t sh=p->shadow; if(sh!=MDJ_PCM_NOPIN&&!(ahead_now<p->near&&fwd_ok)&&!(behind_now<p->near&&back_ok)&&!mdj_pcm_has(p,sh>8?sh-8:0,p->preroll/2)){
      mdj_pcm_cue_t*c=&p->cue[MDJ_PCM_SHADOW_SLOT];
      uint32_t st=sh>8?sh-8:0; int fresh=(c->valid&1)&&c->start<=st&&st+p->preroll/2<=c->start+c->len;
      if(!fresh&&st<p->total){ if(!c->buf) c->buf=(int16_t*)malloc((size_t)p->preroll*4); if(c->buf){ c->valid=0; MDJ_PCM_BARRIER(); c->start=st; mdj_src_seek(m,st); uint32_t n=mdj_src_decode(m,c->buf,p->preroll); p->dec_pos=-1; p->pr_pos=-1; p->kind=MDJ_PCM_K_SHADOW; c->len=n; MDJ_PCM_BARRIER(); c->valid=n>=8; return m->io_error?0:1; } } } }   /* (idle, not spin, while the stick is gone) */
  if(do_fwd==1){                                                                       /* forward */
    if(p->dec_pos!=top){ mdj_src_seek(m,top); p->dec_pos=top; } p->pr_pos=-1; p->kind=recentred?MDJ_PCM_K_RECENTRE:MDJ_PCM_K_FWD;
    uint32_t n=mdj_src_decode(m,p->tmp,1152); if(!n){ if(!m->io_error) p->total=(uint32_t)m->pos; return 0; }   /* a read failure (stick gone) is not the end of the track: retried next step */
    MDJ_PCM_DBG(top,p->tmp,n,"forward");
    if(!mdj_pcm_append(p,n)) return 0; p->dec_pos+=n; return (int)n; }
  if(do_fwd==0){                                                                       /* back-fill a chunk below base */
    uint32_t chunk=MDJ_PCM_BACKCHUNK*1152; if(chunk>b-lowest) chunk=b-lowest; uint32_t from=b-chunk; if(!chunk) return 0;
    mdj_src_seek(m,from); p->pr_pos=-1; p->kind=MDJ_PCM_K_BACK; uint32_t n=mdj_src_decode(m,p->tmp,chunk); if(n!=chunk) return 0;
    MDJ_PCM_DBG(from,p->tmp,n,"backfill");
    mdj_pcm_copy_in(p,from,p->tmp,n); MDJ_PCM_BARRIER(); p->base=from; MDJ_PCM_BARRIER(); p->len=l+n; p->dec_pos=-1; return (int)n; }
  /* 3. idle: the cue pre-rolls, a step each, in the list's order (the CUE point first): (a) the part from each point on (each a seek + ~21
   * MP3 frames, as before; since test player 6f2 1 s, ~39 MP3 frames (DECISIONS Q218; 2 s as first built), from the CUE point and the hot cues at 48 kHz and below, its buffer
   * sized for it first: mdj_pcm_aft_size); (b) then, since test player 6f, the before part of the CUE point and of each hot cue: copied from the window when
   * it holds those frames, else decoded a piece (a pre-roll's length) a step, the next piece without a seek when nothing else moved the
   * source; (c) the before parts no point needs any more freed. The decoder's own buffers and records; a slot's part from the point on is
   * published by a compare-and-swap of its state from the generation it was built for, so a point moved meanwhile is built again. A before
   * part that cannot be kept (a stretch that decodes short, no memory for it) is marked none kept for that point (bef: at the point, start
   * the point, nothing held) until the point changes, its buffer freed, and not started again: the decoder goes idle (test player 6f's
   * check, M2; it started the part again at every idle step, for ever) */
  if(p->cue_done_gen!=p->cue_gen){ int gen=p->cue_gen, bi=-1, bk=MDJ_PCM_NCUE;
    for(int i=0;i<MDJ_PCM_SHADOW_SLOT;i++) if(p->aft_cap[i]&&p->cue_prio[i]<0&&!(p->cue[i].valid&1)) mdj_pcm_aft_size(p,i,p->preroll);   /* (6f2: a slot that holds no point:
                                                                                    * the pre-roll's size back, before any part is built) */
    for(int i=0;i<MDJ_PCM_SHADOW_SLOT;i++){ int k=p->cue_prio[i]; if(k<0||(p->cue[i].valid&1)||!p->cue[i].buf) continue; if(k<bk){ bk=k; bi=i; } }
    if(bi>=0){ mdj_pcm_cue_t*c=&p->cue[bi]; int v=c->valid; MDJ_PCM_BARRIER(); uint32_t st=p->cue_pt[bi];   /* (a): the state, then the point */
      p->aft_n[bi]=0; uint32_t k=mdj_pcm_aft_size(p,bi,p->cue_bw[bi]?p->after:p->preroll);   /* (1 s from the CUE point and a hot cue at 48 kHz and below: test player 6f2, Q218;
                                                                                    * its own statement: the buffer it may replace is read after it) */
      mdj_src_seek(m,st); uint32_t n=mdj_src_decode(m,c->buf,k); p->dec_pos=-1; p->pr_pos=-1; p->kind=MDJ_PCM_K_PRE;
      if(m->io_error) return 0;                                                       /* stick gone: leave it invalid, retry when reads work again (idle, not spin) */
      MDJ_PCM_DBG(st,c->buf,n,"preroll");
      if(n<8) n=0; p->aft_at[bi]=st; p->aft_n[bi]=n; c->start=st; c->len=n; MDJ_PCM_BARRIER();   /* (at the very end of a track: nothing to cache) */
      MDJ_PCM_PUBLISH_HOOK(p,bi);
      __atomic_compare_exchange_n(&c->valid,&v,v|1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);   /* (failed: the slot's point changed while it was built: built again) */
      return 1; }
    if(p->before) for(int i=0;i<MDJ_PCM_SHADOW_SLOT;i++){ int k=p->cue_prio[i]; if(k<0||!p->cue_bw[i]||k>=bk) continue;   /* (b) */
      int v=p->cue[i].valid; MDJ_PCM_BARRIER(); uint32_t s=p->cue_pt[i];
      if(!(v&1)||p->aft_at[i]!=s||p->cue[i].start!=s) continue;                       /* its part from the point on first, built for the point it holds */
      uint32_t lo=s>p->before?s-p->before:0; if(s>p->total) lo=s;                     /* (a point past the end: nothing before it is kept) */
      if(lo==s){ p->bef[i].at=s; p->bef[i].start=s; p->bef[i].len=0; continue; }      /* nothing before it to keep (the track's start) */
      if(p->bef[i].at==s&&(p->bef[i].start==s||(p->bef[i].start==lo&&p->bef[i].len==s-lo))) continue;   /* none kept for this point, or complete */
      bk=k; bi=i; }
    if(bi>=0){ uint32_t s=p->cue_pt[bi], lo=s>p->before?s-p->before:0; if(s>p->total) lo=s; uint32_t need=s-lo;
      if(p->bef[bi].at!=s||p->bef[bi].start!=lo||p->bef[bi].start+p->bef[bi].len>s){ p->bef[bi].at=s; p->bef[bi].start=lo; p->bef[bi].len=0; }
      if(p->bef[bi].cap<need){ free(p->bef[bi].buf); p->bef[bi].buf=(int16_t*)malloc((size_t)need*4); p->bef[bi].cap=p->bef[bi].buf?need:0;
        if(!p->bef[bi].buf){ p->bef[bi].start=s; p->bef[bi].len=0; p->bef_nomem++; return 1; } }   /* no memory: none kept for this point (a jump onto it as before) */
      uint32_t f=lo+p->bef[bi].len, k=s-f, b0=p->base, l0=p->len;
      if(l0&&lo>=b0&&s<=b0+l0){ mdj_pcm_copy_out(p,f,p->bef[bi].buf+(size_t)p->bef[bi].len*2,k); p->bef[bi].len+=k; p->copied+=k; p->kind=MDJ_PCM_K_BEFWIN; return 1; }   /* in the window */
      if(k>p->preroll) k=p->preroll;
      if(p->pr_pos!=(int64_t)f) mdj_src_seek(m,f);
      uint32_t n=mdj_src_decode(m,p->bef[bi].buf+(size_t)p->bef[bi].len*2,k); p->dec_pos=-1; p->kind=MDJ_PCM_K_BEF;
      if(m->io_error){ p->pr_pos=-1; return 0; }                                      /* stick gone: retried when reads work again */
      MDJ_PCM_DBG(f,p->bef[bi].buf+(size_t)p->bef[bi].len*2,n,"before");
      if(n!=k){ p->pr_pos=-1; free(p->bef[bi].buf); p->bef[bi].buf=0; p->bef[bi].cap=0; p->bef[bi].start=s; p->bef[bi].len=0; return 1; }   /* (a damaged stretch: none kept) */
      p->bef[bi].len+=n; p->pr_pos=(int64_t)f+n; return 1; }
    for(int i=0;i<MDJ_PCM_SHADOW_SLOT;i++) if(p->bef[i].buf&&(p->cue_prio[i]<0||!p->cue_bw[i]||!p->bef[i].len)){   /* (c); no build is going on here, so an empty one is unused
                                                                                    * too (a point moved to the track's start: nothing before it) */
        free(p->bef[i].buf); p->bef[i].buf=0; p->bef[i].cap=p->bef[i].len=0; p->bef[i].at=MDJ_PCM_NOPIN; }
    p->cue_done_gen=gen; }
  p->kind=MDJ_PCM_K_IDLE; return 0;
}
/* the clock's tap access: 4 consecutive frames ip-1..ip+2; copies when they straddle the ring end */
static inline int mdj_pcm_taps_inline(mdj_pcm_t*p,uint32_t ip,const int16_t**s){
  if(ip<1) return 0;
  if(!mdj_pcm_has(p,ip-1,4)){                                            /* not in the ring: pre-roll cache? */
    if(mdj_pcm_cue_taps(p,ip,s)){ if(!p->seek_req){ p->want=ip; MDJ_PCM_BARRIER(); p->seek_req=1; } return 1; }   /* play from the cache, ask the decoder to re-centre */
    return 0; }
  uint32_t slot=(ip-1)%p->cap;
  if(slot+4<=p->cap){ *s=p->ring+(size_t)slot*2; return 1; }
  for(int i=0;i<4;i++){ const int16_t*f=mdj_pcm_frame(p,ip-1+i); p->taps[i*2]=f[0]; p->taps[i*2+1]=f[1]; } *s=p->taps; return 1; }
/* 16 frames ip-7..ip+8 for the windowed-sinc interpolator; 0 when they are not all in the ring (the engine then uses the 4-tap path, which also covers the cue cache) */
static inline int mdj_pcm_taps16_inline(mdj_pcm_t*p,uint32_t ip,const int16_t**s){
  if(ip<8) return 0; uint32_t f0=ip-7; if(!mdj_pcm_has(p,f0,16)) return 0;
  uint32_t slot=f0%p->cap; if(slot+16<=p->cap){ *s=p->ring+(size_t)slot*2; return 1; }
  for(int i=0;i<16;i++){ const int16_t*f=mdj_pcm_frame(p,f0+i); p->taps16[i*2]=f[0]; p->taps16[i*2+1]=f[1]; } *s=p->taps16; return 1; }
/* the clock's runs (test player 5.1, FINDINGS Addendum 77 §10, §11; mdj_clock_render): one lookup for many frames, each frame where the per-frame
 * path would read it. mdj_pcm_span: frames ip..ip+k-1 (k <= n) in the ring, up to the window's top and the ring's end (contiguous at *s); 0: ip is
 * not in the window. The 16 taps of the frames whose taps lie in the run are those mdj_pcm_taps16 gives */
static inline uint32_t mdj_pcm_span_inline(mdj_pcm_t*p,uint32_t ip,uint32_t n,const int16_t**s){
  uint32_t b=p->base,l=p->len; if(ip<b||ip>=b+l) return 0;
  uint32_t k=b+l-ip; if(k>n) k=n; uint32_t slot=ip%p->cap; if(slot+k>p->cap) k=p->cap-slot; *s=p->ring+(size_t)slot*2; return k; }
/* mdj_pcm_span1: the frames ip..ip+k-1 (k <= n) that the per-frame path plays at a whole frame (its 4 taps' second, Catmull-Rom at t = 0, or the
 * sinc's phase 0, the same frame of the ring), from where it takes each: the ring while frames f-1..f+2 are in the window (mdj_pcm_taps_inline,
 * mdj_pcm_taps16_inline), else the first pre-roll holding them (mdj_pcm_cue_taps) — the run stops where the per-frame path would change over: at
 * the window's top or the ring's end, at a pre-roll's end, or where the window or a pre-roll listed before it begins. From a pre-roll it asks
 * for the re-centre as mdj_pcm_taps_inline does at its first frame. 0: the per-frame path misses at ip. A pre-roll's run is good for this render
 * only (mdj_pcm_aft_size may free an invalidated slot's buffer, on the device only while this thread runs SCHED_FIFO: safe then on the one core, SAFETY D5) */
static inline uint32_t mdj_pcm_span1_inline(mdj_pcm_t*p,uint32_t ip,uint32_t n,const int16_t**s){
  if(ip<1) return 0; uint32_t b=p->base,l=p->len;
  if(ip>=b+1&&ip+3<=b+l){ uint32_t k=b+l-2-ip; if(k>n) k=n; uint32_t slot=ip%p->cap; if(slot+k>p->cap) k=p->cap-slot; *s=p->ring+(size_t)slot*2; return k; }
  for(int i=0;i<MDJ_PCM_NCUE;i++){ if(!(p->cue[i].valid&1)) continue; uint32_t st=p->cue[i].start, ln=p->cue[i].len;
    if(ip>=st+1&&ip+3<=st+ln){ uint32_t k=st+ln-2-ip; if(k>n) k=n;
      if(ip<=b&&l>=4&&b+1-ip<k) k=b+1-ip;                                                  /* (the ring takes over at its frame b+1) */
      for(int j=0;j<i;j++){ uint32_t sj=p->cue[j].start; if((p->cue[j].valid&1)&&ip<sj+1&&p->cue[j].len>=4&&sj+1-ip<k) k=sj+1-ip; }   /* (a pre-roll listed before it, from its frame sj+1) */
      *s=p->cue[i].buf+(size_t)(ip-st)*2; if(!p->seek_req){ p->want=ip; MDJ_PCM_BARRIER(); p->seek_req=1; } return k; } }
  return 0; }
/* audio side (test player 6f2, the silent stop: mdj_engine.h): the lowest frame whose 4 taps the ring holds (its base + 1) while ip's are in it,
 * else 0; 0 too for a window from the track's start, where the clock holds at the first frame as before */
static inline uint32_t mdj_pcm_floor_inline(const mdj_pcm_t*p,uint32_t ip){ uint32_t b=p->base,l=p->len; return b&&ip>=b+1&&ip+3<=b+l?b+1:0; }
/* the symbols mdj_engine.h declares (one definition per program: include mdj_pcm.h in exactly one TU, or define MDJ_PCM_NO_ENGINE_GLUE) */
#ifndef MDJ_PCM_NO_ENGINE_GLUE
int  mdj_pcm_taps(struct mdj_pcm*w,uint32_t ip,const int16_t**s){ return mdj_pcm_taps_inline((mdj_pcm_t*)w,ip,s); }
int  mdj_pcm_taps16(struct mdj_pcm*w,uint32_t ip,const int16_t**s){ return mdj_pcm_taps16_inline((mdj_pcm_t*)w,ip,s); }
void mdj_pcm_miss_cb(struct mdj_pcm*w,uint32_t ip){ mdj_pcm_miss((mdj_pcm_t*)w,ip); }
void mdj_pcm_hint(struct mdj_pcm*w,uint32_t want,uint32_t pin){ mdj_pcm_t*p=(mdj_pcm_t*)w; p->want=want; p->pin=pin;
  if(!p->seek_req&&!mdj_pcm_has(p,want,1)){ MDJ_PCM_BARRIER(); p->seek_req=1; } }                      /* a paused deck parked outside the window pulls the window to itself (a CUE back-jump, then PLAY: no silence) */
void mdj_pcm_shadow(struct mdj_pcm*w,uint32_t shadow){ ((mdj_pcm_t*)w)->shadow=shadow; }
uint32_t mdj_pcm_span(struct mdj_pcm*w,uint32_t ip,uint32_t n,const int16_t**s){ return mdj_pcm_span_inline((mdj_pcm_t*)w,ip,n,s); }
uint32_t mdj_pcm_span1(struct mdj_pcm*w,uint32_t ip,uint32_t n,const int16_t**s){ return mdj_pcm_span1_inline((mdj_pcm_t*)w,ip,n,s); }
uint32_t mdj_pcm_floor(struct mdj_pcm*w,uint32_t ip){ return mdj_pcm_floor_inline((mdj_pcm_t*)w,ip); }
int mdj_pcm_holds(struct mdj_pcm*w,uint32_t f,uint32_t n){ return mdj_pcm_has((mdj_pcm_t*)w,f,n); }
#endif
#endif
