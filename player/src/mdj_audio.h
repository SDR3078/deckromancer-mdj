/* mdj_audio.h — ALSA PCM output via the raw kernel ioctl interface (no alsa-lib) + SPSC ring.
 *
 * Why raw ioctls: the device's libasound is glibc-2.5-linked; our player is musl-static.
 * The kernel PCM ABI (/dev/snd/pcmC?D0p, SNDRV_PCM_IOCTL_*) is stable since 2.6 and gives a
 * leaner, lower-latency path than alsa-lib's plugin layer anyway. Works on 2.6.31.
 *
 * Which card (FINDINGS Addendum 38): the stock app opens "hw:1,0" FIRST and treats it as the DAC — the
 * i.MX23 DAC-error fix ioctl and the headphone-amp power-up happen on it — then opens "hw:0,0" too and
 * streams to both (the second output is the digital out). mdj_alsa_pick() reads /proc/asound/cards: a card
 * whose line says dac/adc/devb/codec/audioout is the DAC, a card saying spdif/usb is not; with two
 * unrecognised cards it takes card 1 as the stock does, with one card that one. The other playback card,
 * if any, becomes the MIRROR: opened non-blocking, fed the same periods, never able to stall the audio
 * thread (a dropped mirror period is a glitch on the digital out only). --pcm / --pcm2 override both.
 *
 * Power-up (the stock app's sequence, read from cdmp_next): ext-mute on -> open -> DAC fix -> the
 * "settle" signal: 8192 frames of +32767 then an 8191-frame linear ramp to 0 (371 ms), written in 64
 * chunks of 256 frames; after the 31st chunk "audio out enabled" (HP amp power-up) and "tied to bias"
 * (hold-to-ground released) -> silence -> ext-mute off. mdj_alsa_settle() replays it, mdj_mute_t times
 * the ext-mute (live after 0.3 s of clean output, muted again on an xrun — also what the stock does). */
#ifndef MDJ_AUDIO_H
#define MDJ_AUDIO_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sound/asound.h>
#include "mdj_devguard.h"                 /* --pcm and --pcm2 may name any node: never an MTD or memory device (G4) */
/* what the PCM code says (release A59, FINDINGS Addendum 82 §3): stderr by default; the player defines MDJ_AUDIO_SAY before this
 * header, so that a line the audio thread makes goes to the main loop through mdj_aulog.h (mdj_player.c's app_au_say) and the
 * real-time thread never calls stdio. MDJ_AUDIO_ERR is perror's text, "WHAT: why". */
#ifndef MDJ_AUDIO_SAY
#define MDJ_AUDIO_SAY(...) fprintf(stderr,__VA_ARGS__)
#endif
#define MDJ_AUDIO_ERR(what) MDJ_AUDIO_SAY("%s: %s\n",(what),strerror(errno))

/* ---- SPSC ring of stereo s16 frames (power-of-two capacity) ----
 * One producer (the decoder/render side) owns `head`, one consumer (the ALSA pump) owns `tail`. head/tail are
 * accessed with C11 __atomic acquire/release, race-free under the C memory model (plain `volatile` is not:
 * ThreadSanitizer flags it — Addendum 41). On ARMv5 each is a call into a __sync helper (an acquire load is a
 * compare-and-swap of 0 with 0, a release store an exchange), atomic as src/atomics_mt.c has them (Addendum 55);
 * the ring has been off the device's path since Addendum 51 (tests/tsan_test.c uses it). Single-writer on each index,
 * so no atomic read-modify-write (no libatomic on the target); the publishing store is a load-relaxed + store-
 * release of own-index + delta. The frame payload is published by the release store of the index that covers it
 * and consumed after the matching acquire load, so the buffer bytes carry no separate race. */
typedef struct { int16_t*buf; uint32_t cap, mask; uint32_t head, tail; } mdj_ring_t;
static inline int  mdj_ring_init(mdj_ring_t*r,uint32_t frames_pow2){ r->cap=frames_pow2; r->mask=frames_pow2-1; r->head=r->tail=0; r->buf=(int16_t*)calloc(frames_pow2*2,sizeof(int16_t)); return r->buf?0:-1; }
/* producer view: head is ours (relaxed), tail is the consumer's (acquire) */
static inline uint32_t mdj_ring_space(const mdj_ring_t*r){
  uint32_t head=__atomic_load_n(&r->head,__ATOMIC_RELAXED), tail=__atomic_load_n(&r->tail,__ATOMIC_ACQUIRE);
  return r->cap-(head-tail); }
/* consumer view: tail is ours (relaxed), head is the producer's (acquire) */
static inline uint32_t mdj_ring_avail(const mdj_ring_t*r){
  uint32_t head=__atomic_load_n(&r->head,__ATOMIC_ACQUIRE), tail=__atomic_load_n(&r->tail,__ATOMIC_RELAXED);
  return head-tail; }
static inline uint32_t mdj_ring_write(mdj_ring_t*r,const int16_t*src,uint32_t frames){
  uint32_t head=__atomic_load_n(&r->head,__ATOMIC_RELAXED);
  uint32_t tail=__atomic_load_n(&r->tail,__ATOMIC_ACQUIRE); uint32_t sp=r->cap-(head-tail); uint32_t n=frames<sp?frames:sp;
  for(uint32_t i=0;i<n;i++){ uint32_t idx=((head+i)&r->mask)*2; r->buf[idx]=src[i*2]; r->buf[idx+1]=src[i*2+1]; }
  __atomic_store_n(&r->head,head+n,__ATOMIC_RELEASE); return n;
}
static inline uint32_t mdj_ring_read(mdj_ring_t*r,int16_t*dst,uint32_t frames){
  uint32_t tail=__atomic_load_n(&r->tail,__ATOMIC_RELAXED);
  uint32_t head=__atomic_load_n(&r->head,__ATOMIC_ACQUIRE); uint32_t av=head-tail; uint32_t n=frames<av?frames:av;
  for(uint32_t i=0;i<n;i++){ uint32_t idx=((tail+i)&r->mask)*2; dst[i*2]=r->buf[idx]; dst[i*2+1]=r->buf[idx+1]; }
  __atomic_store_n(&r->tail,tail+n,__ATOMIC_RELEASE); return n;
}

/* ---- raw ALSA PCM ---- */
typedef struct { int fd; unsigned rate; unsigned period, bufsize; int running; uint32_t xruns; } mdj_alsa_t;

/* helpers for the hw_params mask/interval API */
static inline void hw_mask_set(struct snd_pcm_hw_params*p,int idx,unsigned bit){
  struct snd_mask*m=&p->masks[idx-SNDRV_PCM_HW_PARAM_FIRST_MASK]; memset(m,0,sizeof *m); m->bits[bit>>5]|=1u<<(bit&31);
}
static inline void hw_interval_set(struct snd_pcm_hw_params*p,int idx,unsigned min,unsigned max){
  struct snd_interval*i=&p->intervals[idx-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL]; i->min=min; i->max=max; i->integer=1; i->openmin=i->openmax=0; i->empty=0;
}
static inline unsigned hw_interval_get(struct snd_pcm_hw_params*p,int idx){ return p->intervals[idx-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min; }

static inline void mdj_alsa_hw_any(struct snd_pcm_hw_params*hw,unsigned rate,unsigned pmin,unsigned pmax,unsigned nmin,unsigned nmax){
  memset(hw,0,sizeof *hw);
  /* "any": all masks full, all intervals [0,UINT_MAX] */
  for(int i=SNDRV_PCM_HW_PARAM_FIRST_MASK;i<=SNDRV_PCM_HW_PARAM_LAST_MASK;i++){ struct snd_mask*m=&hw->masks[i-SNDRV_PCM_HW_PARAM_FIRST_MASK]; memset(m,0xff,sizeof *m); }
  for(int i=SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;i<=SNDRV_PCM_HW_PARAM_LAST_INTERVAL;i++){ struct snd_interval*iv=&hw->intervals[i-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL]; iv->min=0; iv->max=~0u; }
  hw->rmask=~0u; hw->cmask=0; hw->info=0;
  hw_mask_set(hw,SNDRV_PCM_HW_PARAM_ACCESS,SNDRV_PCM_ACCESS_RW_INTERLEAVED);
  hw_mask_set(hw,SNDRV_PCM_HW_PARAM_FORMAT,SNDRV_PCM_FORMAT_S16_LE);
  hw_mask_set(hw,SNDRV_PCM_HW_PARAM_SUBFORMAT,SNDRV_PCM_SUBFORMAT_STD);
  hw_interval_set(hw,SNDRV_PCM_HW_PARAM_CHANNELS,2,2);
  hw_interval_set(hw,SNDRV_PCM_HW_PARAM_RATE,rate,rate);
  hw_interval_set(hw,SNDRV_PCM_HW_PARAM_PERIOD_SIZE,pmin,pmax);
  hw_interval_set(hw,SNDRV_PCM_HW_PARAM_PERIODS,nmin,nmax); }
/* the software parameters: a writer woken for a period of room, the stream started once `start` frames are queued, stopped (an xrun) when the
 * queue is empty (test player 6c: the mirror starts at its own depth, mdj_mirror_open) */
static inline int mdj_alsa_sw(mdj_alsa_t*a,unsigned start){
  struct snd_pcm_sw_params sw; memset(&sw,0,sizeof sw);
  sw.tstamp_mode=SNDRV_PCM_TSTAMP_NONE; sw.period_step=1; sw.sleep_min=0;
  sw.avail_min=a->period; sw.start_threshold=start; sw.stop_threshold=a->bufsize;
  sw.silence_threshold=0; sw.silence_size=0; sw.boundary=a->bufsize; while(sw.boundary*2<=0x7fffffffu/2) sw.boundary*=2;
  return ioctl(a->fd,SNDRV_PCM_IOCTL_SW_PARAMS,&sw); }
static inline int mdj_alsa_open(mdj_alsa_t*a,const char*dev,unsigned rate,unsigned period_frames,unsigned nperiods){
  memset(a,0,sizeof *a); a->rate=rate;
  /* O_NONBLOCK for the open itself: a PCM another process holds makes a blocking open wait forever, and a player stuck
   * in open() is a dark unit the checker cannot tell from a slow start (Addendum 42). EBUSY is retried for ~2 s, then
   * reported; the stream itself is switched back to blocking writes below. */
  const char*path=dev?dev:"/dev/snd/pcmC0D0p";
  for(int i=0;;i++){ a->fd=open(path,O_RDWR|O_NONBLOCK); if(a->fd>=0||errno!=EBUSY||i>=20) break; usleep(100000); }
  if(a->fd<0){MDJ_AUDIO_ERR("pcm open");return -1;}
  if(mdj_fd_forbidden(a->fd,path)){ close(a->fd); a->fd=-1; errno=EACCES; return -1; }   /* before any ioctl reaches it */
  { int fl=fcntl(a->fd,F_GETFL,0); if(fl>=0) fcntl(a->fd,F_SETFL,fl&~O_NONBLOCK); }
  struct snd_pcm_hw_params hw;
  /* the wanted period/periods exactly; if the driver cannot do exactly that, the smallest it allows at or above
   * them, then anything down to half the period (the kernel's HW_PARAMS picks the lowest value of a range; the
   * stock app's *_near calls have the same tolerance) */
  static const unsigned tries[3][4]={{1,1,1,1},{1,4,1,4},{2,4,2,4}}; int ok=0;
  for(int t=0;t<3&&!ok;t++){
    unsigned nmin=nperiods/tries[t][2]; if(nmin<2) nmin=2;                       /* never a 1-period buffer, whatever the tolerance (Addendum 51 review) */
    mdj_alsa_hw_any(&hw,rate,period_frames/tries[t][0],period_frames*tries[t][1],nmin,nperiods*tries[t][3]);
    if(ioctl(a->fd,SNDRV_PCM_IOCTL_HW_REFINE,&hw)==0){ ok=1; if(t) MDJ_AUDIO_SAY("pcm: %s cannot do period %u x %u exactly, taking the driver's nearest\n",dev?dev:"/dev/snd/pcmC0D0p",period_frames,nperiods); } }
  if(!ok){MDJ_AUDIO_ERR("pcm hw_refine");return -1;}
  if(ioctl(a->fd,SNDRV_PCM_IOCTL_HW_PARAMS,&hw)<0){MDJ_AUDIO_ERR("pcm hw_params");return -1;}
  a->rate=hw_interval_get(&hw,SNDRV_PCM_HW_PARAM_RATE);
  a->period=hw_interval_get(&hw,SNDRV_PCM_HW_PARAM_PERIOD_SIZE);
  a->bufsize=hw_interval_get(&hw,SNDRV_PCM_HW_PARAM_BUFFER_SIZE);
  if(mdj_alsa_sw(a,a->bufsize - a->period)<0){MDJ_AUDIO_ERR("pcm sw_params");return -1;}
  if(ioctl(a->fd,SNDRV_PCM_IOCTL_PREPARE)<0){MDJ_AUDIO_ERR("pcm prepare");return -1;}
  MDJ_AUDIO_SAY("pcm: %s rate=%u period=%u buffer=%u (%.1f ms latency)\n",dev?dev:"/dev/snd/pcmC0D0p",a->rate,a->period,a->bufsize,1000.0*a->bufsize/a->rate);
  return 0;
}
static inline int mdj_alsa_recover(mdj_alsa_t*a){ if(ioctl(a->fd,SNDRV_PCM_IOCTL_PREPARE)<0){MDJ_AUDIO_ERR("pcm prepare(recover)");return -1;} return 0; }
/* write one period from the ring (silence on underrun). returns frames written or -1 */
static inline int mdj_alsa_pump(mdj_alsa_t*a,mdj_ring_t*ring,int16_t*scratch){
  uint32_t got=mdj_ring_read(ring,scratch,a->period);
  if(got<a->period) memset(scratch+got*2,0,(a->period-got)*2*sizeof(int16_t));
  struct snd_xferi x; x.result=0; x.buf=scratch; x.frames=a->period;
  if(ioctl(a->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&x)<0){
    if(errno==EPIPE){ a->xruns++; if(mdj_alsa_recover(a)<0)return -1; return 0; }   /* xrun */
    if(errno==EINTR||errno==EAGAIN) return 0;
    MDJ_AUDIO_ERR("pcm writei"); return -1;
  }
  return (int)x.result;
}
static inline void mdj_alsa_close(mdj_alsa_t*a){ if(a->fd>=0){ ioctl(a->fd,SNDRV_PCM_IOCTL_DRAIN); close(a->fd); a->fd=-1; } }
/* write n frames (blocking). Returns frames written, 0 after a recovered xrun / EINTR, -1 on a fatal error. (Addendum 51:
 * the device thread renders ONE period and writes it; the blocking write is what paces it, there is no ring in between.) */
static inline int mdj_alsa_write(mdj_alsa_t*a,const int16_t*frames,unsigned n){
  struct snd_xferi x; x.result=0; x.buf=(void*)frames; x.frames=n;
  if(ioctl(a->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&x)<0){
    if(errno==EPIPE){ a->xruns++; if(mdj_alsa_recover(a)<0)return -1; return 0; }   /* xrun */
    if(errno==EINTR||errno==EAGAIN) return 0;
    MDJ_AUDIO_ERR("pcm writei"); return -1;
  }
  return (int)x.result;
}
/* frames queued ahead of the playback position (DELAY after an HWSYNC: everything written and not yet played, plus any
 * FIFO the driver reports), or -1 when the stream is in no state to answer (not set up, xrun). No STATUS ioctl: its
 * struct carries timespecs whose size — and so the ioctl number — depends on the toolchain's time_t; DELAY is a plain
 * frame count and the same on the 2.6.31 kernel and every header. */
static inline long mdj_alsa_queued(mdj_alsa_t*a){
  ioctl(a->fd,SNDRV_PCM_IOCTL_HWSYNC);
  snd_pcm_sframes_t d=0; if(ioctl(a->fd,SNDRV_PCM_IOCTL_DELAY,&d)<0) return -1;
  return d<0?0:(long)d;
}
/* rewind the queued output down to `margin` frames (Addendum 51): what was rendered before an absolute jump and is not
 * yet being read by the DMA is given back, and the caller's freshly rendered period lands right behind the margin.
 * Returns the frames actually rewound (0: nothing to do, not running, or the driver refused). */
static inline unsigned mdj_alsa_rewind(mdj_alsa_t*a,unsigned margin){
  long q=mdj_alsa_queued(a); if(q<=(long)margin) return 0;
  snd_pcm_uframes_t r=(snd_pcm_uframes_t)(q-(long)margin);
  if(ioctl(a->fd,SNDRV_PCM_IOCTL_REWIND,&r)<0) return 0;   /* the kernel writes the frames it rewound back into r */
  return (unsigned)r;
}
/* reopen with another geometry (the self-tuning): drop what is queued, close, open. On failure the old geometry is
 * tried again; -1 when neither opens (the caller keeps trying, muted). */
static inline int mdj_alsa_reopen(mdj_alsa_t*a,const char*dev,unsigned rate,unsigned period_frames,unsigned nperiods){
  unsigned op=a->period, on=a->period?a->bufsize/a->period:nperiods; uint32_t xr=a->xruns;
  if(a->fd>=0){ ioctl(a->fd,SNDRV_PCM_IOCTL_DROP); close(a->fd); a->fd=-1; }
  if(mdj_alsa_open(a,dev,rate,period_frames,nperiods)==0){ a->xruns=xr; return 0; }
  if(a->fd>=0){ close(a->fd); a->fd=-1; }
  if(op&&mdj_alsa_open(a,dev,rate,op,on)==0){ a->xruns=xr; return 1; }
  if(a->fd>=0){ close(a->fd); a->fd=-1; }
  a->rate=rate; a->period=op; a->bufsize=op*on; a->xruns=xr;                     /* both failed: keep the old geometry on record so the next try can fall back to it again */
  return -1;
}

/* ---- the mirror (second output, best effort) ----
 * The S/PDIF card's clock is not the DAC card's (FINDINGS Addendum 80 §1 here; the main tree's Addendum 71, work/dropout: on the first unit
 * the mirror's queue fell about 3.4 frames a second, ~78 ppm). Fed exactly the main output's frames, a mirror opened like the main output and
 * started at three periods ran dry ~149 s after each start, and the stock S/PDIF driver stops a stream with 15 busy-waits of 1 ms inside the
 * period interrupt, interrupts off (mxs_spdif_trigger): the whole unit froze ~16 ms, which the DAC's 23.2 ms buffer could not always
 * absorb — the dropouts of test players 4-6b. So (test player 6c, DECISIONS Q179): the mirror is opened with twice the main output's periods
 * and started at its depth plus a period (target); every MDJ_MIRROR_CHECK writes its DELAY is read — below the target, the period's last
 * MDJ_MIRROR_STEP frames go once more; above it plus a period, the next write is that much shorter — so its clock's drift never empties it,
 * and it holds up to a period more than the main output (the digital out ~6 ms behind the analogue one). A driver that refuses twice the
 * periods gets the most it takes of the periods between (7, 6, 5 at the default; 6c's follow-up), else the main output's own geometry, kept at
 * its buffer less a period: 6b's depth, its drift corrected but not its hold-ups (a 10-15 ms one can still empty it). A device that will not
 * open at all (busy for ~2 s, absent) is not tried again. Never a blocking call: the writes are non-blocking, and the level costs an HWSYNC and
 * a DELAY every MDJ_MIRROR_CHECK periods (0.19 s). tests/mirror_test.c */
#define MDJ_MIRROR_STEP 8u                 /* frames repeated or left out at a correction (0.18 ms) */
#define MDJ_MIRROR_CHECK 32u               /* writes between two looks at the level (a power of two) */
typedef struct { int fd; unsigned period, bufsize, trim; long target; uint32_t written, dropped, xruns, topped, trimmed, n; } mdj_mirror_t;
/* the level kept: the main output's depth (nperiods periods) plus a period, at most the mirror's buffer less a period (the audio thread's
 * caller: at the open, and after the main output's step-up; a mirror never opened keeps 0). DELAY moves a period at a time, so the queue the
 * level keeps lies up to a period under it: a buffer of the main output's own periods (the fallback) is kept at three of its four, 6b's start */
static inline void mdj_mirror_depth(mdj_mirror_t*m,unsigned nperiods){ long tg=(long)m->period*(nperiods+1), cap=(long)m->bufsize-(long)m->period; m->target=tg<cap?tg:cap; }
static inline int mdj_mirror_open(mdj_mirror_t*m,const char*dev,unsigned rate,unsigned period_frames,unsigned nperiods){
  memset(m,0,sizeof *m); m->fd=-1; if(!dev||!*dev) return -1;
  mdj_alsa_t t;
  for(unsigned k=2*nperiods;;k--){ int ok=mdj_alsa_open(&t,dev,rate,period_frames,k)==0;
    if(t.fd<0) return -1;                                                         /* the device itself would not open: busy ~2 s, gone (one wait, not one a try) */
    if(ok&&(k<=nperiods||(t.period==period_frames&&t.bufsize>=k*period_frames))) break;
    close(t.fd); if(k<=nperiods) return -1; }                                     /* (never started: no stop, no freeze) fewer periods, down to the main
                                                                                  * output's geometry, as before; a failed open's descriptor is closed */
  int fl=fcntl(t.fd,F_GETFL,0); fcntl(t.fd,F_SETFL,fl|O_NONBLOCK);              /* a full buffer must never block the audio thread */
  m->period=t.period; m->bufsize=t.bufsize; mdj_mirror_depth(m,nperiods);
  if(mdj_alsa_sw(&t,(unsigned)m->target)<0){ MDJ_AUDIO_ERR("pcm sw_params(mirror)"); close(t.fd); return -1; }   /* started at its depth, not at its buffer less a period */
  /* ...which takes a PREPARE: the PCM core takes a write's blocking mode from the substream's flags, and only the open and
   * a PREPARE copy the file's flags there (2.6.31: snd_pcm_attach_substream, snd_pcm_pre_prepare); fcntl changes the
   * file's alone. Prepared after the fcntl, the mirror's writes are non-blocking from the first one, not only after its
   * first xrun (AUD-6, Addendum 58). A PREPARE in the PREPARED state is legal. */
  if(ioctl(t.fd,SNDRV_PCM_IOCTL_PREPARE)<0){ MDJ_AUDIO_ERR("pcm prepare(mirror)"); close(t.fd); return -1; }
  m->fd=t.fd; return 0; }
/* the main output gave back `frames` (a rewind on a jump, audio_rewind): the mirror gives back as many, as far as its own queue allows less a
 * period, so it keeps the period it holds over the main output — to the main output's margin it was rewound before (test player 6c), and the
 * refill after the jump left it no deeper than the main output (FINDINGS Addendum 80 §1) */
static inline void mdj_mirror_rewind(mdj_mirror_t*m,unsigned frames){
  if(m->fd<0||!frames) return;
  ioctl(m->fd,SNDRV_PCM_IOCTL_HWSYNC);
  snd_pcm_sframes_t d=0;
  if(ioctl(m->fd,SNDRV_PCM_IOCTL_DELAY,&d)<0||d<=(snd_pcm_sframes_t)m->period) return;
  snd_pcm_uframes_t r=frames; if((snd_pcm_sframes_t)r>d-(snd_pcm_sframes_t)m->period) r=(snd_pcm_uframes_t)(d-(snd_pcm_sframes_t)m->period);
  ioctl(m->fd,SNDRV_PCM_IOCTL_REWIND,&r);
}
static inline void mdj_mirror_write(mdj_mirror_t*m,int16_t*frames,unsigned n){
  if(m->fd<0){ return; }
  struct snd_xferi x; x.result=0; x.buf=frames; x.frames=n;
  if(m->trim&&n>m->trim){ x.frames=n-m->trim; m->trimmed++; } m->trim=0;
  if(ioctl(m->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&x)<0){
    if(errno==EPIPE){ m->xruns++; ioctl(m->fd,SNDRV_PCM_IOCTL_PREPARE); } else m->dropped++; return; }
  m->written+=(uint32_t)x.result;
  if(++m->n&(MDJ_MIRROR_CHECK-1)) return;                                         /* the level, every MDJ_MIRROR_CHECK periods */
  snd_pcm_sframes_t d=0; ioctl(m->fd,SNDRV_PCM_IOCTL_HWSYNC); if(ioctl(m->fd,SNDRV_PCM_IOCTL_DELAY,&d)<0) return;
  long hi=m->target+(long)m->period; if(hi>(long)m->bufsize-1) hi=(long)m->bufsize-1;   /* (a full buffer is too much: its next write would not fit) */
  if(d<m->target&&n>=MDJ_MIRROR_STEP){ x.result=0; x.buf=frames+(n-MDJ_MIRROR_STEP)*2; x.frames=MDJ_MIRROR_STEP;
    if(ioctl(m->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&x)==0) m->topped++; }
  else if(d>hi) m->trim=MDJ_MIRROR_STEP; }
static inline void mdj_mirror_close(mdj_mirror_t*m){ if(m->fd>=0){ close(m->fd); m->fd=-1; } }

/* ---- which card is the DAC: /proc/asound/cards ----
 * " 0 [stmp3xxx       ]: stmp3xxx-adc - stmp3xxx_adc" -> index + the rest of the line, lower-cased. */
static inline int mdj_alsa_cards(const char*path,int idx[8],char names[8][96]){
  FILE*f=fopen(path?path:"/proc/asound/cards","r"); if(!f) return 0; char ln[256]; int n=0;
  while(fgets(ln,sizeof ln,f)&&n<8){ char*p=ln; while(*p==' ') p++; if(!isdigit((unsigned char)*p)) continue;
    idx[n]=(int)strtol(p,&p,10); size_t k=0; for(;*p&&*p!='\n'&&k<95;p++) names[n][k++]=(char)tolower((unsigned char)*p); names[n][k]=0; n++; }
  fclose(f); return n; }
static inline int mdj_alsa_name_is_dac(const char*s){ return strstr(s,"dac")||strstr(s,"adc")||strstr(s,"devb")||strstr(s,"codec")||strstr(s,"audioout")||strstr(s,"stmp3xxx_a")||strstr(s,"mxs-a"); }
static inline int mdj_alsa_name_is_other(const char*s){ return strstr(s,"spdif")||strstr(s,"usb")||strstr(s,"hdmi")||strstr(s,"saif"); }
/* main device into dev[], the other playback card into mirror[] ("" if none). Returns the main card index (-1: none listed). */
static inline int mdj_alsa_pick(const char*cards_path,const char*dev_fmt,char*dev,size_t dn,char*mirror,size_t mn,char*why,size_t wn){
  int idx[8]; char nm[8][96]; int n=mdj_alsa_cards(cards_path,idx,nm); const char*fmt=dev_fmt?dev_fmt:"/dev/snd/pcmC%dD0p";
  dev[0]=0; mirror[0]=0; if(why){ why[0]=0; }
  if(n<=0){ snprintf(dev,dn,fmt,0); if(why){ snprintf(why,wn,"no /proc/asound/cards: card 0"); } return -1; }
  int main_i=-1, known=0; const char*reason="";
  for(int i=0;i<n;i++){ if(mdj_alsa_name_is_dac(nm[i])||mdj_alsa_name_is_other(nm[i])) known++; }
  for(int i=0;i<n&&main_i<0;i++){ if(mdj_alsa_name_is_dac(nm[i])&&!mdj_alsa_name_is_other(nm[i])){ main_i=i; reason="named like the DAC"; } }
  if(main_i<0&&known>0){ for(int i=0;i<n&&main_i<0;i++){ if(!mdj_alsa_name_is_other(nm[i])){ main_i=i; reason="the card not named spdif/usb"; } } }
  if(main_i<0){ main_i=0; for(int i=0;i<n;i++){ if(idx[i]==1) main_i=i; } reason=n>1?"unrecognised names: card 1 like the stock app":"the only card"; }
  snprintf(dev,dn,fmt,idx[main_i]);
  for(int i=0;i<n;i++){ if(i!=main_i){ snprintf(mirror,mn,fmt,idx[i]); break; } }
  if(why){ snprintf(why,wn,"card %d (%s)%s%s",idx[main_i],reason,mirror[0]?", mirror ":"",mirror[0]?mirror:""); }
  return idx[main_i]; }

/* ---- the device node: the stock udev script never replays boot-time events (udevtrigger is commented out), so a
 * /dev/snd/pcmC?D0p node for a built-in card may be missing; sysfs knows the numbers ("/sys/class/sound/pcmC1D0p/dev"
 * = "116:48"). Creates the node (and /dev/snd) when it is absent. Returns 0 if the node exists afterwards. */
static inline int mdj_alsa_ensure_node(const char*dev,const char*sysclass){
  if(access(dev,F_OK)==0) return 0;
  const char*base=strrchr(dev,'/'); base=base?base+1:dev; char sp[160]; snprintf(sp,sizeof sp,"%s/%s/dev",sysclass?sysclass:"/sys/class/sound",base);
  FILE*f=fopen(sp,"r"); if(!f) return -1; unsigned maj=0,mn=0; int n=fscanf(f,"%u:%u",&maj,&mn); fclose(f); if(n!=2||!maj) return -1;
  char dir[160]; snprintf(dir,sizeof dir,"%s",dev); char*sl=strrchr(dir,'/'); if(sl&&sl!=dir){ *sl=0; mkdir(dir,0755); }
  if(mknod(dev,S_IFCHR|0660,makedev(maj,mn))<0&&errno!=EEXIST) return -1;
  return access(dev,F_OK)==0?0:-1; }

/* ---- the stock app's power-up "settle" signal ---- */
#define MDJ_SETTLE_FRAMES 16384u
#define MDJ_SETTLE_CHUNK 256u
#define MDJ_SETTLE_HP_CHUNK 30u          /* after the write with this index (the 31st) the HP amp is powered up */
static inline int16_t mdj_settle_frame(uint32_t f){
  if(f<8192u) return 32767;
  if(f>=16383u) return 0;
  /* exactly the stock arithmetic: (int)(float)((double)(float)i * (-32767.0/8191.0) + 32767.0), soft-float on the box
   * gives the same IEEE results; the constant is the double in the binary (0xC0100060_03001801) */
  union { uint64_t u; double d; } c; c.u=0xC010006003001801ull;
  double d=(double)(float)(int)(f-8192u)*c.d+32767.0; float fl=(float)d; return (int16_t)(int)fl; }
/* write_fn(ctx, frames, n) returns 0 on success; at_hp(ctx2) is called after chunk MDJ_SETTLE_HP_CHUNK, like the stock app.
 * Returns the number of chunks written, negative on a write failure. */
static inline int mdj_alsa_settle(int (*write_fn)(void*,const int16_t*,unsigned),void*ctx,void (*at_hp)(void*),void*ctx2){
  int16_t buf[MDJ_SETTLE_CHUNK*2]; int done=0;
  for(uint32_t k=0;k<MDJ_SETTLE_FRAMES/MDJ_SETTLE_CHUNK;k++){
    for(uint32_t i=0;i<MDJ_SETTLE_CHUNK;i++){ int16_t v=mdj_settle_frame(k*MDJ_SETTLE_CHUNK+i); buf[i*2]=v; buf[i*2+1]=v; }
    if(write_fn(ctx,buf,MDJ_SETTLE_CHUNK)<0) return -(int)(k+1);
    done++; if(k==MDJ_SETTLE_HP_CHUNK&&at_hp) at_hp(ctx2); }
  return done; }
/* the default write_fn: blocking WRITEI on an mdj_alsa_t (xrun: prepare and go on, the settle signal tolerates it) */
static inline int mdj_alsa_write_frames(void*ctx,const int16_t*frames,unsigned n){
  mdj_alsa_t*a=ctx; struct snd_xferi x; x.result=0; x.buf=(void*)frames; x.frames=n;
  if(ioctl(a->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&x)<0){ if(errno==EPIPE){ ioctl(a->fd,SNDRV_PCM_IOCTL_PREPARE); return 0; } return -1; }
  return 0; }

/* ---- ext-mute timing: live after MDJ_UNMUTE_FRAMES of clean output, muted again on an xrun ---- */
#define MDJ_UNMUTE_FRAMES 13230u         /* 0.3 s at 44.1 kHz */
typedef struct { uint32_t good; int live; } mdj_mute_t;
/* call per period: frames written (0 on an idle round), xrun = the pump recovered from EPIPE this round.
 * returns +1: switch the outputs live now, -1: mute now, 0: nothing to do */
static inline int mdj_mute_step(mdj_mute_t*m,uint32_t frames,int xrun){
  if(xrun){ m->good=0; if(m->live){ m->live=0; return -1; } return 0; }
  if(m->live) return 0;
  m->good+=frames; if(m->good>=MDJ_UNMUTE_FRAMES){ m->live=1; return +1; } return 0; }
#endif
