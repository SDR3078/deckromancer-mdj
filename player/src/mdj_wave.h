/* mdj_wave.h — rekordbox waveform data (from the per-track ANLZ .DAT/.EXT) -> on-screen
 * waveforms, CDJ style: a full-track COLOUR OVERVIEW (PWV4, 1200 columns) and a scrolling
 * COLOUR DETAIL around the playhead (PWV5, ~150 entries/sec), with playhead, beat ticks,
 * cue markers and loop region. All integer; draws through mdj_fb.h.
 *
 * POLICY: the waveform comes from the rekordbox export (ANLZ files) — no analysis on the box.
 * Per frame the detail view only reads ~1.9 entries per pixel column at the 6 s window and
 * fills 480 columns; the overview is 480 precomputed columns (one pass at load time).
 *
 * Formats (Deep Symmetry crate-digger, confirmed on real files):
 *  PWV3  detail mono   : 1 byte/entry: height = b & 0x1f, whiteness = b >> 5     (~150/s)
 *  PWV4  colour preview: 1200 entries x 6 bytes [d1..d6]; height ~ d4 (0..31)?? see note
 *  PWV5  colour detail : u16 BE per entry: r=bits15-13, g=12-10, b=9-7, height=6-2 (0..31)
 *        (Deep Symmetry anlz spec.) Colour = frequency bands: red=low, green=mid, blue=high.
 *  PWV7  3-band detail (ANLZ0000.2EX, rekordbox 6): 3 B/entry = (LOW, MID, HIGH) 0..127, 150/s —
 *        order and scale pinned on real files (Addendum 27: byte0 tracks 20-200 Hz, byte1 200-2k,
 *        byte2 2-16k, ~linear in band peak). PWV6 = 1200-column 3-band preview (per-column MEAN
 *        of PWV7 with its own per-band scale, values 0..~63). PWVC = 3 x u16 (~100 each),
 *        probably per-band gains in percent; unknown, kept but not applied.
 *        Rendered CDJ-3000 style (mode 1): low = blue, mid = amber, high = white, layered.
 *  PWAV  mono preview  : 400 bytes, same encoding as PWV3
 * Note on PWV4: the 6 bytes are (per crate-digger) three colour-band intensities + heights
 * for the "3-band" NXS2 preview. We use: height = d6? empirically on real data d4 tracks
 * loudness; we take height = max(d4,d6) clamped 0..31 and colour from d1..d3 as RGB-ish
 * band energies. Good enough for a 480px overview; PWV5 is the accurate one and is also
 * downsampled for the overview when present. */
#ifndef MDJ_WAVE_H
#define MDJ_WAVE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mdj_fb.h"

#define MDJ_OV_W 480                      /* overview columns = panel width */
typedef struct {
  /* detail (PWV5 preferred, else PWV3) */
  uint16_t*det;     uint32_t det_n;     int det_is_colour;      /* u16 colour or u8 mono widened */
  uint32_t det_per_sec;                                          /* ~150 (half-frames) */
  /* overview: MDJ_OV_W columns precomputed from detail or PWV4 */
  uint8_t  ov_h[MDJ_OV_W]; uint16_t ov_c[MDJ_OV_W]; uint32_t ov_i[MDJ_OV_W]; int have_ov;   /* ov_i: entry of the column peak, coloured at draw time (mode may change) */
  /* 3-band (from the .2EX): detail triplets at 150/s, overview MDJ_OV_W x 3 from PWV6, PWVC values */
  uint8_t*b3; uint32_t b3_n; uint8_t ov3[MDJ_OV_W][3]; int have_b3, have_ov3; uint16_t band_gain[3];
  uint8_t*mono; uint32_t mono_n;                                 /* PWV3 from the .DAT (5-bit height, 3-bit whiteness): the classic blue waveform's own data, used in mode 2 when the colour data came from the .EXT */
  int mode;                                                      /* 0 = RGB (PWV5), 1 = 3-band when loaded (falls back to RGB), 2 = blue (classic) */
  int pos_left;                                                  /* detail playhead at 1/4 of the strip instead of the centre (WAVEFORM CURRENT POSITION = LEFT) */
  int overview_half;                                             /* overview drawn from the bottom up instead of mirrored (OVERVIEW WAVEFORM TYPE = HALF) */
} mdj_wave_t;

/* CDJ-style zoom levels for the detail view (ms across the 480 px strip); default 6 s.
 * With rekordbox data (150/s) the smallest useful window is 480/150 = 3.2 s. */
#define MDJ_ZOOM_N 4
#define MDJ_ZOOM_DEFAULT 1
static const int MDJ_ZOOM_MS[MDJ_ZOOM_N]={8000,6000,4000,3200};

static inline uint32_t wbe32(const uint8_t*p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static inline uint16_t wbe16(const uint8_t*p){return (uint16_t)((p[0]<<8)|p[1]);}

/* PWV5 colour semantics (rekordbox "RGB waveform"): the three 3-bit channels are FREQUENCY-BAND
 * energies, not loudness — red = low (bass), green = mid, blue = high; loudness is the height.
 * rekordbox/CDJ draw the colour SATURATED (normalised to the dominant band) so a bass-only
 * column is pure red, bass+mid reads orange/yellow, highs blue, full spectrum white; the
 * height carries energy. Normalising makes quiet-but-bassy columns red instead of dark. */
static inline uint16_t mdj_wave_colour565_calc(uint16_t v){
  uint32_t r=(v>>13)&7,g=(v>>10)&7,b=(v>>7)&7;
  uint32_t m=r; if(g>m)m=g; if(b>m)m=b;
  if(m==0) return mdj_rgb565(70,70,90);                    /* silence/no colour: neutral grey-blue */
  /* normalise so the strongest band = 255, others proportional; add a slight floor for readability */
  uint32_t R=(r*255)/m, G=(g*255)/m, B=(b*255)/m;
  return mdj_rgb565((uint8_t)R,(uint8_t)G,(uint8_t)B);
}
/* the 9 colour bits (3 per band) -> 565, through a 512-entry table built on first use: no division per column */
static inline uint16_t mdj_wave_colour565(uint16_t v){
  static uint16_t tab[512]; static int ready; if(!ready){ for(int i=0;i<512;i++) tab[i]=mdj_wave_colour565_calc((uint16_t)(i<<7)); ready=1; }
  return tab[(v>>7)&511];
}
static inline uint8_t mdj_wave_height(const mdj_wave_t*w,uint32_t i){
  if(i>=w->det_n) return 0;
  return w->det_is_colour ? (uint8_t)((w->det[i]>>2)&31) : (uint8_t)(w->det[i]&31);
}
static inline uint16_t mdj_wave_blue565(uint8_t wh){ return mdj_rgb565((uint8_t)(60+wh*25),(uint8_t)(120+wh*18),255); }   /* blue-white like the classic CDJ waveform, wh 0..7 */
static inline uint16_t mdj_wave_col(const mdj_wave_t*w,uint32_t i){
  if(i>=w->det_n) return mdj_rgb565(40,40,50);
  if(w->det_is_colour){ if(w->mode!=2) return mdj_wave_colour565(w->det[i]);
    if(w->mono&&i<w->mono_n) return mdj_wave_blue565((uint8_t)(w->mono[i]>>5));                                   /* blue mode: rekordbox's own whiteness from the .DAT */
    return mdj_wave_blue565((uint8_t)((w->det[i]>>7)&7)); }                                                       /* no .DAT data: the high band stands in for whiteness */
  return mdj_wave_blue565((uint8_t)((w->det[i]>>5)&7));
}


/* parse an ANLZ file's waveform tags (pass the .EXT for colour, .DAT for mono fallback) */
static inline int mdj_wave_load(mdj_wave_t*w,const uint8_t*d,long n){
  if(n<16||memcmp(d,"PMAI",4)) return -1; uint32_t N=(uint32_t)n;
  uint32_t off=wbe32(d+4); const uint8_t*pwv5=0,*pwv3=0,*pwv4=0; uint32_t n5=0,n3=0;
  while(off>=12&&off<=N-12){ const uint8_t*t=d+off; uint32_t tlh=wbe32(t+4),tlt=wbe32(t+8); if(tlt<12||tlt>N-off||tlh>tlt) break;
    if(tlh>=0x18&&tlt>=0x18){                                           /* waveform tags carry len_entry/len_data @0x0c/0x10 */
      uint32_t avail=tlt-tlh;
      if(!memcmp(t,"PWV5",4)){ n5=wbe32(t+0x10); if(n5>avail/2) n5=avail/2; pwv5=t+tlh; }
      else if(!memcmp(t,"PWV3",4)){ n3=wbe32(t+0x10); if(n3>avail) n3=avail; pwv3=t+tlh; }
      else if(!memcmp(t,"PWV4",4)){ pwv4=t+tlh; } }
    off+=tlt; }
  if(pwv5&&n5){ w->det=(uint16_t*)malloc((size_t)n5*2); if(!w->det) return -1; for(uint32_t i=0;i<n5;i++) w->det[i]=wbe16(pwv5+i*2); w->det_n=n5; w->det_is_colour=1; }
  else if(pwv3&&n3){ w->det=(uint16_t*)malloc((size_t)n3*2); if(!w->det) return -1; for(uint32_t i=0;i<n3;i++) w->det[i]=pwv3[i]; w->det_n=n3; w->det_is_colour=0; }
  else return -1;
  w->det_per_sec=150;
  /* overview: MDJ_OV_W columns, max height + dominant colour over each bucket */
  for(int x=0;x<MDJ_OV_W;x++){ uint32_t a=(uint64_t)x*w->det_n/MDJ_OV_W, b=(uint64_t)(x+1)*w->det_n/MDJ_OV_W; if(b<=a)b=a+1;
    uint8_t hmax=0; uint32_t imax=a; for(uint32_t i=a;i<b&&i<w->det_n;i++){ uint8_t h=mdj_wave_height(w,i); if(h>hmax){hmax=h;imax=i;} }
    w->ov_h[x]=hmax; w->ov_i[x]=imax; w->ov_c[x]=mdj_wave_col(w,imax); }
  w->have_ov=1; (void)pwv4; return 0;
}

/* PWV3 (the .DAT's blue waveform) kept alongside PWV5 colour data for the blue display mode; no-op when the detail data already IS the PWV3 */
static inline int mdj_wave_load_mono(mdj_wave_t*w,const uint8_t*d,long n){
  if(!d||n<16||memcmp(d,"PMAI",4)||!w->det_is_colour) return -1; uint32_t N=(uint32_t)n; uint32_t off=wbe32(d+4);
  while(off>=12&&off<=N-12){ const uint8_t*t=d+off; uint32_t tlh=wbe32(t+4),tlt=wbe32(t+8); if(tlt<12||tlt>N-off||tlh>tlt) break;
    if(!memcmp(t,"PWV3",4)&&tlh>=0x18&&tlt>=0x18){ uint32_t n3=wbe32(t+0x10), avail=tlt-tlh; if(n3>avail) n3=avail; if(!n3) break;
      free(w->mono); w->mono=(uint8_t*)malloc(n3); if(!w->mono) return -1; memcpy(w->mono,t+tlh,n3); w->mono_n=n3; return 0; }
    off+=tlt; }
  return -1;
}
/* 3-band data from the .2EX (call after mdj_wave_load; harmless if the file is absent) */
static inline int mdj_wave_load3(mdj_wave_t*w,const uint8_t*d,long n){
  if(!d||n<16||memcmp(d,"PMAI",4)) return -1; uint32_t N=(uint32_t)n; uint32_t off=wbe32(d+4); const uint8_t*p7=0,*p6=0; uint32_t n7=0,n6=0;
  while(off>=12&&off<=N-12){ const uint8_t*t=d+off; uint32_t tlh=wbe32(t+4),tlt=wbe32(t+8); if(tlt<12||tlt>N-off||tlh>tlt) break;
    if(!memcmp(t,"PWVC",4)&&tlt>=20){ w->band_gain[0]=wbe16(t+14); w->band_gain[1]=wbe16(t+16); w->band_gain[2]=wbe16(t+18); }
    else if(tlh>=0x14&&tlt>=0x14){ uint32_t avail=tlt-tlh;
      if(!memcmp(t,"PWV7",4)){ n7=wbe32(t+0x10); if(n7>avail/3) n7=avail/3; p7=t+tlh; }
      else if(!memcmp(t,"PWV6",4)){ n6=wbe32(t+0x10); if(n6>avail/3) n6=avail/3; p6=t+tlh; } }
    off+=tlt; }
  if(p7&&n7){ free(w->b3); w->b3=(uint8_t*)malloc((size_t)n7*3); if(!w->b3) return -1; memcpy(w->b3,p7,(size_t)n7*3); w->b3_n=n7; w->have_b3=1; }
  /* overview columns: per-band peak of the PWV7 entries in each column (same scale and balance as the
   * detail view); PWV6 only when there is no PWV7 (its per-band scale differs: highs are boosted ~2x) */
  if(w->have_b3){ for(int x=0;x<MDJ_OV_W;x++){ uint32_t a=(uint64_t)x*w->b3_n/MDJ_OV_W, b=(uint64_t)(x+1)*w->b3_n/MDJ_OV_W; if(b<=a)b=a+1; uint8_t m[3]={0,0,0};
      for(uint32_t i=a;i<b&&i<w->b3_n;i++) for(int k=0;k<3;k++){ uint8_t v=w->b3[i*3+k]; if(v>m[k]) m[k]=v; }
      for(int k=0;k<3;k++) w->ov3[x][k]=m[k]; } w->have_ov3=1; }
  else if(p6&&n6){ for(int x=0;x<MDJ_OV_W;x++){ uint32_t a=(uint64_t)x*n6/MDJ_OV_W, b=(uint64_t)(x+1)*n6/MDJ_OV_W; if(b<=a)b=a+1; uint8_t m[3]={0,0,0};
      for(uint32_t i=a;i<b&&i<n6;i++) for(int k=0;k<3;k++){ uint8_t v=p6[i*3+k]; if(v>m[k]) m[k]=v; }
      for(int k=0;k<3;k++){ int v=m[k]*2; w->ov3[x][k]=(uint8_t)(v>127?127:v); } } w->have_ov3=1; }
  return w->have_b3?0:-1;
}
static inline void mdj_wave_free(mdj_wave_t*w){ free(w->det); free(w->b3); free(w->mono); memset(w,0,sizeof *w); }
/* 3-band palette (CDJ-3000 "3Band": low blue, mid amber, high white) */
#define MDJ_B3_LOW  mdj_rgb565(40,90,255)
#define MDJ_B3_MID  mdj_rgb565(255,160,40)
#define MDJ_B3_HIGH mdj_rgb565(255,255,255)
/* one 3-band column: three centred bars, low first (usually tallest), mid over it, high on top.
 * Drawn in ONE pass (each pixel written once: high if inside the high bar, else mid, else low);
 * the heights come from mdj_wave_htab() so there is no division per column — ARMv5 has no
 * divide instruction and the 64-bit helper costs ~200 instructions a call (Addendum 29). */
static inline void mdj_wave_htab(int half,uint8_t tab[128]){ for(int v=0;v<128;v++) tab[v]=(uint8_t)(v*half/127); }
/* vertical line clipped to the strip [ylo,yhi] (the half-height overview anchors columns on the strip's bottom row) */
static inline void mdj_wave_vline(mdj_fb_t*f,int x,int y,int h,uint16_t c,int ylo,int yhi){ if(y<ylo){ h-=ylo-y; y=ylo; } if(y+h-1>yhi) h=yhi-y+1; if(h>0) mdj_fb_vline(f,x,y,h,c); }
static inline void mdj_wave_col3h(mdj_fb_t*f,int x,int mid,int hl,int hm,int hh,int dim,int ylo,int yhi){
  uint16_t cl=MDJ_B3_LOW,cm=MDJ_B3_MID,ch=MDJ_B3_HIGH;
  if(dim){ cl=mdj_rgb565(16,36,100); cm=mdj_rgb565(100,64,16); ch=mdj_rgb565(110,110,110); }
  if(hl<0)hl=0; if(hm<0)hm=0; if(hh<0)hh=0; int hmax=hl; if(hm>hmax)hmax=hm; if(hh>hmax)hmax=hh; if(hmax<=0) return;
  /* final colour at distance d from the centre line: high if d<=hh (hh>0), else mid if d<=hm (hm>0), else low:
   * at most three segments each side, drawn as vertical lines (nothing is painted twice) */
  int t1=hh, t2=hm>t1?hm:t1;                                              /* [0,t1] high, (t1,t2] mid, (t2,hmax] low */
  if(hh>0) mdj_wave_vline(f,x,mid-t1,2*t1+1,ch,ylo,yhi); else if(hm>0) mdj_wave_vline(f,x,mid,1,cm,ylo,yhi); else mdj_wave_vline(f,x,mid,1,cl,ylo,yhi);
  if(t2>t1){ int n=t2-t1; mdj_wave_vline(f,x,mid-t2,n,cm,ylo,yhi); mdj_wave_vline(f,x,mid+t1+1,n,cm,ylo,yhi); }
  if(hmax>t2){ int n=hmax-t2; mdj_wave_vline(f,x,mid-hmax,n,cl,ylo,yhi); mdj_wave_vline(f,x,mid+t2+1,n,cl,ylo,yhi); }
}
static inline void mdj_wave_col3(mdj_fb_t*f,int x,int mid,int half,int lo,int mi,int hi,int dim){ mdj_wave_col3h(f,x,mid,lo*half/127,mi*half/127,hi*half/127,dim,0,f->h-1); }
/* RGB column: dim outer bar of height h with a brighter core of 3/4 h (the CDJ's shaded bars), one pass */
static inline void mdj_wave_colrgb(mdj_fb_t*f,int x,int mid,int h,uint16_t c,int ylo,int yhi){
  uint16_t cd=mdj_rgb565((uint8_t)(((c>>11)&31)*5),(uint8_t)(((c>>5)&63)*2),(uint8_t)((c&31)*5)); if(h<0) return; int hc=(h*3)>>2;
  mdj_wave_vline(f,x,mid-hc,2*hc+1,c,ylo,yhi);                             /* bright core, then the dim outer parts above and below it */
  if(h>hc){ int n=h-hc; mdj_wave_vline(f,x,mid-h,n,cd,ylo,yhi); mdj_wave_vline(f,x,mid+hc+1,n,cd,ylo,yhi); }
}
/* where the playhead sits in a detail strip of width wd */
static inline int mdj_wave_px(const mdj_wave_t*w,int wd){ return w->pos_left?wd/4:wd/2; }
/* column -> entry index without a division per column: floor((pos*wd + (x-wd/2)*span)*per_sec / (rate*wd)),
 * advanced by the constant (span*per_sec) per column with a quotient/remainder accumulator (exact floor). */
typedef struct { int64_t q,r,den,qs,rs; } mdj_colstep_t;
static inline void mdj_colstep_init(mdj_colstep_t*c,int64_t num0,int64_t step,int64_t den){
  c->den=den; c->q=num0/den; c->r=num0%den; if(c->r<0){ c->q--; c->r+=den; } c->qs=step/den; c->rs=step%den; }
static inline void mdj_colstep_next(mdj_colstep_t*c){ c->q+=c->qs; c->r+=c->rs; if(c->r>=c->den){ c->q++; c->r-=c->den; } }
static inline int mdj_wave_use3(const mdj_wave_t*w){ return w->mode==1&&w->have_b3; }

/* ---- drawing ---- */
/* overview strip: full track; played part dimmed; playhead line; cue/loop markers */
static inline void mdj_wave_draw_overview(mdj_fb_t*f,const mdj_wave_t*w,int x0,int y0,int wd,int ht,
                                          uint32_t pos_frame,uint32_t total_frames,uint32_t cue_frame,uint32_t loop_in,uint32_t loop_out){
  /* the loop's tint, applied while the strip is drawn (mdj_fb_tint_on: nothing reads the frame back, Addendum 74) */
  int lp=w->have_ov&&total_frames&&loop_out!=0xffffffffu&&loop_in<loop_out, lx=0, rx=0;
  if(lp){ lx=(int)((uint64_t)loop_in*wd/total_frames); rx=(int)((uint64_t)loop_out*wd/total_frames); if(rx<=lx) rx=lx+1; mdj_fb_tint_on(f,x0+lx,y0,rx-lx,ht,255,150,0,90); }
  mdj_fb_fill(f,x0,y0,wd,ht,mdj_rgb565(12,12,16));
  if(!w->have_ov||!total_frames) return;
  int half=w->overview_half; int mid=half?y0+ht-1:y0+ht/2; int hmaxpx=half?ht-2:ht/2-1;   /* HALF: columns grow from the bottom row (clipped to the strip) */
  int px=(int)((uint64_t)pos_frame*wd/total_frames); int ylo=y0,yhi=y0+ht-1;
  int sx=0,sacc=0;                                                        /* sx = x*MDJ_OV_W/wd without dividing per column */
  if(mdj_wave_use3(w)&&w->have_ov3){                                      /* 3-band overview (0..127 per band) */
    uint8_t ht3[128]; mdj_wave_htab(hmaxpx,ht3);
    for(int x=0;x<wd;x++){ mdj_wave_col3h(f,x0+x,mid,ht3[w->ov3[sx][0]],ht3[w->ov3[sx][1]],ht3[w->ov3[sx][2]],x<px,ylo,yhi); sacc+=MDJ_OV_W; while(sacc>=wd){ sx++; sacc-=wd; } } }
  else {
    uint8_t h31[32]; for(int v=0;v<32;v++) h31[v]=(uint8_t)(v*hmaxpx/31);
    for(int x=0;x<wd;x++){ int h=h31[w->ov_h[sx]&31]; uint16_t c=mdj_wave_col(w,w->ov_i[sx]);
      if(x<px){ /* dim played region */ c=mdj_rgb565((uint8_t)(((c>>11)&31)*4),(uint8_t)(((c>>5)&63)*2),(uint8_t)((c&31)*4)); }
      mdj_wave_vline(f,x0+x,mid-h,2*h+1,c,ylo,yhi); sacc+=MDJ_OV_W; while(sacc>=wd){ sx++; sacc-=wd; } } }
  mdj_fb_tint_off(f);
  if(lp){ mdj_fb_fill(f,x0+lx,y0,1,ht,mdj_rgb565(255,140,0)); mdj_fb_fill(f,x0+rx,y0,1,ht,mdj_rgb565(255,140,0)); }
  if(cue_frame){ int cx=(int)((uint64_t)cue_frame*wd/total_frames); mdj_fb_fill(f,x0+cx,y0,1,ht,mdj_rgb565(255,80,80)); }
  mdj_fb_fill(f,x0+px,y0,1,ht,mdj_rgb565(255,255,255));
}
/* scrolling detail: `span_ms` of waveform centred on the playhead (CDJ zoom levels: e.g.
 * 8000/4000/2000/1000 ms). Each pixel column aggregates ALL entries that map to it (peak
 * height, colour of the loudest entry) instead of point-sampling, so zooming out keeps
 * transients and zooming in reaches the data's native resolution without aliasing.
 * Source: the rekordbox PWV5/PWV3 data only (no analysis on the box). The window never goes below one entry per
 * column of the source
 * (150/s => 3.2 s across 480 px).
 * Columns are drawn as filled bars with a brighter core, the way CDJs render it. */
/* frames across a `wd`-pixel detail strip for a requested window, clamped to >= 1 entry/column */
static inline int64_t mdj_wave_span_frames(const mdj_wave_t*w,int wd,uint32_t rate,int span_ms){
  uint32_t best_ps=w->det_per_sec?w->det_per_sec:150;
  int64_t span=((int64_t)span_ms*rate)/1000, min_span=((int64_t)wd*rate)/best_ps; return span<min_span?min_span:span; }
static inline void mdj_wave_draw_detail(mdj_fb_t*f,const mdj_wave_t*w,int x0,int y0,int wd,int ht,
                                        uint32_t pos_frame,uint32_t rate,int span_ms,
                                        const uint32_t*beat_frames,uint32_t nbeats,const uint8_t*beat_nums){
  mdj_fb_fill(f,x0,y0,wd,ht,mdj_rgb565(8,8,12));
  int mid=y0+ht/2; int half=ht/2-1;
  if(!w->det_n) return;
  int64_t span=mdj_wave_span_frames(w,wd,rate,span_ms);                     /* frames across the width */
  /* entry index of column x: floor(((pos*wd + (x-wd/2)*span) * per_sec) / (rate*wd)); ib of column x = ia of column x+1 */
  uint32_t ps=w->det_per_sec?w->det_per_sec:150; mdj_colstep_t cs;
  int px=mdj_wave_px(w,wd); int ylo=y0,yhi=y0+ht-1;
  mdj_colstep_init(&cs,((int64_t)pos_frame*wd-(int64_t)px*span)*ps,span*ps,(int64_t)rate*wd);
  uint8_t ht3[128]; if(mdj_wave_use3(w)) mdj_wave_htab(half,ht3);
  uint8_t h31[32]; for(int v=0;v<32;v++) h31[v]=(uint8_t)(v*half/31);
  for(int x=0;x<wd;x++){
    int64_t ia=cs.q; mdj_colstep_next(&cs); int64_t ib=cs.q; if(ib<=ia)ib=ia+1;
    if(ib<=0) continue;
    if(mdj_wave_use3(w)){                                                  /* 3-band column: per-band peak over the entries in it */
      int lo=0,mi=0,hi=0,any=0;
      for(int64_t i=ia;i<ib;i++){ if(i<0||i>=(int64_t)w->b3_n)continue; const uint8_t*e=w->b3+(size_t)i*3; if(e[0]>lo)lo=e[0]; if(e[1]>mi)mi=e[1]; if(e[2]>hi)hi=e[2]; any=1; }
      if(!any) continue;
      mdj_wave_col3h(f,x0+x,mid,ht3[lo&127],ht3[mi&127],ht3[hi&127],0,ylo,yhi); continue;
    }
    if(w->det_n){                                                          /* rekordbox column: peak height, colour of the loudest entry */
      uint8_t hm=0; uint32_t im=0; int any=0;
      for(int64_t i=ia;i<ib;i++){ if(i<0||i>=(int64_t)w->det_n)continue; uint8_t hh=mdj_wave_height(w,(uint32_t)i); if(!any||hh>hm){hm=hh;im=(uint32_t)i;any=1;} }
      if(!any) continue;
      mdj_wave_colrgb(f,x0+x,mid,h31[hm&31],mdj_wave_col(w,im),ylo,yhi);
    }
  }
  /* beat ticks (downbeat = full height white, others = short grey) */
  for(uint32_t bi=0;bi<nbeats;bi++){ int64_t dx=(((int64_t)beat_frames[bi]-(int64_t)pos_frame)*wd)/span+px;
    if(dx<0||dx>=wd) continue; int tall=(beat_nums&&beat_nums[bi]==1);
    mdj_fb_fill(f,x0+(int)dx,y0,1,tall?ht:ht/5,tall?mdj_rgb565(255,255,255):mdj_rgb565(140,140,160)); }
  mdj_fb_fill(f,x0+px,y0,2,ht,mdj_rgb565(255,60,60));                    /* playhead */
}
/* the detail strip with an active loop over it (mdj_ui.h's deck screen; `loop` says whether one is active): a CDJ-style amber band
 * over the looped section, then bold in/out lines and a bar along the bottom on top. The band's tint is applied while the strip
 * under it is drawn (mdj_fb_tint_on: nothing reads the frame back, Addendum 74; display_safety_test [9] holds it to the read-back
 * band it replaces, pixel for pixel) */
static inline void mdj_wave_draw_detail_loop(mdj_fb_t*f,const mdj_wave_t*w,int x0,int y0,int wd,int ht,uint32_t pos_frame,uint32_t rate,int span_ms,
                                             const uint32_t*beat_frames,uint32_t nbeats,const uint8_t*beat_nums,int loop,uint32_t loop_in,uint32_t loop_out){
  int64_t xi=0, xo=0; int la=0, lb=0;
  if(loop){ int64_t span=mdj_wave_span_frames(w,wd,rate,span_ms); int px=mdj_wave_px(w,wd);
    xi=(((int64_t)loop_in-(int64_t)pos_frame)*wd)/span+px; xo=(((int64_t)loop_out-(int64_t)pos_frame)*wd)/span+px;
    if(xo>0&&xi<wd){ la=xi<0?0:(int)xi; lb=xo>wd?wd:(int)xo; } else loop=0; }
  if(loop&&lb>la) mdj_fb_tint_on(f,x0+la,y0,lb-la,ht,255,150,0,70);
  mdj_wave_draw_detail(f,w,x0,y0,wd,ht,pos_frame,rate,span_ms,beat_frames,nbeats,beat_nums);
  mdj_fb_tint_off(f);
  if(loop){ if(lb>la) mdj_fb_fill(f,x0+la,y0+ht-4,lb-la,4,mdj_rgb565(255,150,0));
    if(xi>=0&&xi<wd) mdj_fb_fill(f,x0+(int)xi,y0,2,ht,mdj_rgb565(255,170,30)); if(xo>=0&&xo<wd) mdj_fb_fill(f,x0+(int)xo-1,y0,2,ht,mdj_rgb565(255,170,30)); }
}
/* ---- cue / loop markers (drawn over the waveforms) ----
 * One marker per hot cue, memory cue or loop: `frame` (in point), `out` (loop end or MDJ_NOCUE),
 * colour, and a label letter ('A'..'H' for hot cues, 0 for memory cues). Hot cues: coloured
 * line + boxed letter at the top; loops: coloured bar along the bottom between in and out plus
 * the in/out lines; memory cues: small triangle at the top (CDJ look). */
typedef struct { uint32_t frame, out; uint8_t r,g,b; char label; const char*name; uint8_t active; } mdj_marker_t;   /* name: memory-cue comment (detail view only); active: rekordbox ACTIVE LOOP (Addendum 53) */
#ifndef MDJ_NOCUE
#define MDJ_NOCUE 0xffffffffu
#endif
static inline void mdj_marker_glyph(mdj_fb_t*f,int x,int y0,int ht,const mdj_marker_t*m,uint16_t c,int letters){
  if(m->label&&letters){ mdj_fb_fill(f,x-4,y0,9,11,c); char l[2]={m->label,0}; mdj_fb_print(f,&MDJ_F_SMALL,x-2,y0,l,mdj_rgb565(0,0,0),0); }
  else { for(int i=0;i<4;i++) mdj_fb_fill(f,x-3+i,y0+i,7-2*i,1,c); if(m->active) for(int i=0;i<4;i++) mdj_fb_fill(f,x-3+i,y0+5+i,7-2*i,1,c); }   /* triangle; an active loop: two of them */
  (void)ht;
}
static inline void mdj_wave_draw_markers_overview(mdj_fb_t*f,int x0,int y0,int wd,int ht,uint32_t total_frames,const mdj_marker_t*m,int n){
  if(!total_frames) return;
  for(int i=0;i<n;i++){ uint16_t c=mdj_rgb565(m[i].r,m[i].g,m[i].b); int x=x0+(int)((uint64_t)m[i].frame*wd/total_frames); if(x>=x0+wd) continue;
    if(m[i].out!=MDJ_NOCUE&&m[i].out>m[i].frame){ int xo=x0+(int)((uint64_t)m[i].out*wd/total_frames); if(xo>x0+wd)xo=x0+wd; mdj_fb_fill(f,x,y0+ht-3,xo-x,3,c); mdj_fb_fill(f,xo,y0,1,ht,c); }
    mdj_fb_fill(f,x,y0,1,ht,c); mdj_marker_glyph(f,x,y0,ht,&m[i],c,0); }      /* overview: triangles only */
}
static inline void mdj_wave_draw_markers_detail(mdj_fb_t*f,const mdj_wave_t*w,int x0,int y0,int wd,int ht,uint32_t pos_frame,uint32_t rate,int span_ms,const mdj_marker_t*m,int n){
  int64_t span=mdj_wave_span_frames(w,wd,rate,span_ms); int px=mdj_wave_px(w,wd);
  for(int i=0;i<n;i++){ uint16_t c=mdj_rgb565(m[i].r,m[i].g,m[i].b);
    int64_t dx=(((int64_t)m[i].frame-(int64_t)pos_frame)*wd)/span+px;
    int64_t dxo=(m[i].out!=MDJ_NOCUE)?(((int64_t)m[i].out-(int64_t)pos_frame)*wd)/span+px:dx;
    if(m[i].out!=MDJ_NOCUE&&m[i].out>m[i].frame&&dxo>0&&dx<wd){ int a=dx<0?0:(int)dx, b=dxo>wd?wd:(int)dxo; mdj_fb_fill(f,x0+a,y0+ht-4,b-a,4,c); if(dxo>=0&&dxo<wd) mdj_fb_fill(f,x0+(int)dxo,y0,1,ht,c); }
    if(dx<0||dx>=wd) continue;
    mdj_fb_fill(f,x0+(int)dx,y0,1,ht,c); mdj_marker_glyph(f,x0+(int)dx,y0,ht,&m[i],c,1);     /* detail: lettered boxes */
    if(m[i].name&&m[i].name[0]&&dx+6<wd){ int maxw=wd-(int)dx-6; if(maxw>72) maxw=72; mdj_fb_print(f,&MDJ_F_SMALL,x0+(int)dx+6,y0+(m[i].active?12:1),m[i].name,c,maxw); } }   /* the memory cue's name beside its marker (Addendum 53) */
}
#endif
