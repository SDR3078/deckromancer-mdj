/* mdj_ui.h — the player's screens on the 480x272 panel: deck view (title/artist, BPM/key/pitch,
 * zoomable colour waveform with beat ticks and cue markers, overview, time, status line,
 * hot-cue bank, beat lamps) and the browser (mdj_library.h draws the list itself).
 * Pure drawing: takes the deck/wave/cue state, writes into an mdj_fb_t back buffer. */
#ifndef MDJ_UI_H
#define MDJ_UI_H
#ifndef MDJ_UI_MARK
#define MDJ_UI_MARK(k) ((void)0)          /* the per-frame record's two checkpoints in the deck view (test player 6f: mdj_player.c, mdj_framerec.h): 0 the detail waveform drawn, 1 the overview */
#endif
#include "mdj_fb.h"
#include "mdj_wave.h"
#include "mdj_cues.h"
#include "mdj_deck.h"
#include "mdj_anlz.h"
#include "mdj_art.h"
#include "mdj_keyname.h"
#include <stdio.h>

typedef struct {
  char title[64], artist[48], key[8]; uint32_t bpm100;     /* from the library row (bpm100 = analysed tempo) */
  mdj_phrase_t phr[64]; int nphr, mood;                     /* PSSI phrases (0 = none) */
  uint16_t art[MDJ_ART_DECK*MDJ_ART_DECK]; int has_art;      /* album art tile (mdj_art.h), 0 = draw the placeholder */
  int time_scale;                                            /* bar under the detail view: 0 phrases (default), 1 minute ticks (WAVEFORM DIVISIONS = TIME SCALE) */
  const char*toast; uint32_t toast_until_ms;                 /* a one-line message in the status area until t_ms passes toast_until_ms (0 = none) */
  int no_usb;                                                /* the stick is out (Addendum 35): "NO USB" in the status area, blinking */
  int sync, master, sync_locked, sync_range;                 /* BEAT SYNC / MASTER state (Addendum 53): synced (locked or still catching), master, out of the tempo range */
  int key_index;                                             /* the track's key as an index (mdj_keyname.h), -1 unknown: the header shows the shifted key when the deck shifts */
  int key_alnum;                                             /* KEY DISPLAY FORMAT for the shifted key */
  char peer[16]; int peer_seen;                              /* the other player on the LINK port (name from its beacon), and whether it is heard */
  int track_remote;                                          /* the loaded track streams from the other player's stick (LINK) */
  int player_num, on_air, players;                           /* Pro DJ Link (Addendum 55): our player number (0: none yet), the mixer's on-air for it, players heard */
} mdj_ui_meta_t;
/* phrase colours (CDJ-3000 palette, roughly): intro blue, verse/up green, down purple, bridge yellow, chorus red, outro grey */
static inline uint16_t mdj_phrase_colour(int mood,int kind){ const char*n=mdj_phrase_name(mood,kind);
  if(!strcmp(n,"INTRO")) return mdj_rgb565(60,120,255); if(!strcmp(n,"CHORUS")) return mdj_rgb565(255,70,70); if(!strcmp(n,"OUTRO")) return mdj_rgb565(130,130,150);
  if(!strcmp(n,"DOWN")) return mdj_rgb565(170,80,255); if(!strcmp(n,"BRIDGE")) return mdj_rgb565(255,210,60); return mdj_rgb565(70,210,110); }
/* title marquee: if the text is wider than `maxw`, scroll it back and forth with time */
static inline void mdj_ui_marquee(mdj_fb_t*f,const mdj_font_t*F,int x,int y,const char*s,uint16_t c,int maxw,uint32_t t_ms){
  int w=mdj_fb_textw(F,s); if(w<=maxw){ mdj_fb_print(f,F,x,y,s,c,maxw); return; }
  int over=w-maxw; uint32_t period=(uint32_t)(over*40+3000); uint32_t t=t_ms%period; int off;
  if(t<1500) off=0; else if(t<1500+(uint32_t)over*20) off=(int)((t-1500)/20); else if(t<3000+(uint32_t)over*20) off=over; else off=over-(int)((t-3000-(uint32_t)over*20)/20);
  /* clip-draw: shift left by `off` pixels within [x, x+maxw) */
  int sx=x-off; const char*p=s; while(*p&&sx+F->w<=x){ mdj_utf8_next(&p); sx+=F->w; }   /* skip glyphs fully left of the window */
  int xx=sx; const char*q=p; while(*q){ const char*q0=q; int gi=mdj_utf8_next(&q); if(xx>=x+maxw) break;
    if(xx>=x){ char one[5]; size_t l=(size_t)(q-q0); memcpy(one,q0,l); one[l]=0; mdj_fb_print(f,F,xx,y,one,c,0); } (void)gi; xx+=F->w; }
}

static inline void mdj_ui_markers(const mdj_deck_t*d,mdj_marker_t*mk,int*n){
  int k=0;
  for(int i=0;i<MDJ_HOTCUES&&k<MDJ_CUES_MAX;i++) if(d->hot[i]!=MDJ_NOCUE){ mdj_marker_t*m=&mk[k++]; m->frame=d->hot[i]; m->out=d->hot_out[i]; m->label=(char)('A'+i); m->name=0; m->active=0;
    if(d->hot_has_rgb[i]){ m->r=d->hot_rgb[i][0]; m->g=d->hot_rgb[i][1]; m->b=d->hot_rgb[i][2]; } else { m->r=0x1a; m->g=0xff; m->b=0x00; } }
  for(int i=0;i<d->mem_n&&k<MDJ_CUES_MAX;i++){ mdj_marker_t*m=&mk[k++]; m->frame=d->mem_in[i]; m->out=d->mem_out[i]; m->label=0; m->r=255; m->g=70; m->b=50; if(m->out!=MDJ_NOCUE){ m->r=255; m->g=140; m->b=0; }
    m->name=d->mem_name[i][0]?d->mem_name[i]:0; m->active=d->mem_active[i]; }
  *n=k;
}
/* the deck screen; `elapsed` selects elapsed/remaining time; `tempo_q16` = pitch fader value (65536 = 0%) */
/* `pads`: hot cue buttons on this unit (every MDJ has 4; 8 = a full A-H row); `bank` < 0: no banks, the row shows `pads` cues
 * (A-D on a 4-button unit, E-H exist only as markers); `bank` 0/1 (Addendum 51): all eight cues are drawn, the four the
 * buttons currently drive (A-D or E-H) at full colour with a bright underline, the other four dimmed */
static inline void mdj_ui_deck_pads(mdj_fb_t*f,const mdj_deck_t*d,const mdj_wave_t*w,const mdj_ui_meta_t*meta,int zoom_ms,int elapsed,uint32_t total_frames,uint32_t t_ms,int pads,int bank);
static inline void mdj_ui_deck(mdj_fb_t*f,const mdj_deck_t*d,const mdj_wave_t*w,const mdj_ui_meta_t*meta,int zoom_ms,int elapsed,uint32_t total_frames,uint32_t t_ms){ mdj_ui_deck_pads(f,d,w,meta,zoom_ms,elapsed,total_frames,t_ms,8,-1); }
static inline void mdj_ui_deck_pads(mdj_fb_t*f,const mdj_deck_t*d,const mdj_wave_t*w,const mdj_ui_meta_t*meta,int zoom_ms,int elapsed,uint32_t total_frames,uint32_t t_ms,int pads,int bank){
  uint32_t pos=mdj_deck_shown_pos(d); uint32_t rate=d->rate;                    /* the frame heard (test player 5.1, FINDINGS Addendum 77 §9), not the clock's, which runs ahead in steps with the keylock */
  { uint16_t bg=mdj_rgb565(6,6,10); mdj_fb_fill(f,0,0,f->w,46,bg); mdj_fb_fill(f,0,150,f->w,10,bg); mdj_fb_fill(f,0,200,f->w,f->h-200,bg); }   /* the two waveform strips (y 46..149, 160..199) repaint their own background */
  /* header: title / artist, BPM (effective = analysed x pitch), key, pitch % */
  { uint16_t ph[MDJ_ART_DECK*MDJ_ART_DECK]; const uint16_t*tile=meta->art; if(!meta->has_art){ mdj_art_placeholder(MDJ_ART_DECK,MDJ_ART_DECK,ph); tile=ph; } mdj_fb_blit565(f,4,3,MDJ_ART_DECK,MDJ_ART_DECK,tile); }
  mdj_ui_marquee(f,&MDJ_F_MED,50,3,meta->title[0]?meta->title:"(no track)",mdj_rgb565(255,255,255),286,t_ms); mdj_ui_marquee(f,&MDJ_F_SMALL,50,21,meta->artist,mdj_rgb565(160,160,180),286,t_ms);
  if(meta->player_num>0&&meta->player_num<10){ char n[4]; snprintf(n,sizeof n,"%d",meta->player_num); uint16_t c=meta->on_air?mdj_rgb565(255,60,60):mdj_rgb565(80,200,255);   /* the Pro DJ Link player number (Addendum 55), red while the mixer has us on air */
    mdj_fb_fill(f,342,5,22,20,c); mdj_fb_print(f,&MDJ_F_MED,342+(22-mdj_fb_textw(&MDJ_F_MED,n))/2,6,n,mdj_rgb565(6,6,10),0); }
  { int32_t pitch=d->clk.pitch_q16; uint32_t eff=(uint32_t)(((uint64_t)meta->bpm100*(uint32_t)pitch)>>16); char s[24]; snprintf(s,sizeof s,"%u.%02u",eff/100,eff%100);
    mdj_fb_print_r(f,&MDJ_F_BIG,474,0,s,d->master_tempo?mdj_rgb565(255,180,0):mdj_rgb565(255,255,255));
    int pm=(int)(((int64_t)(pitch-65536)*10000)>>16); char keys[24]; snprintf(keys,sizeof keys,"%s",meta->key[0]?meta->key:"--");
    if(d->key_shift&&meta->key_index>=0){ int ki=mdj_key_transpose(meta->key_index,d->key_shift); if(ki>=0) snprintf(keys,sizeof keys,"%s>%s",meta->key,meta->key_alnum?MDJ_KEYS[ki].camelot:MDJ_KEYS[ki].classic); }   /* KEY SHIFT: the sounding key */
    else if(d->key_shift) snprintf(keys,sizeof keys,"%s %+d",meta->key[0]?meta->key:"--",d->key_shift);
    snprintf(s,sizeof s,"BPM   %s   %+d.%02d%%",keys,pm/100,abs(pm%100)); mdj_fb_print_r(f,&MDJ_F_SMALL,474,33,s,(d->key_shift||d->key_sync)?mdj_rgb565(80,200,255):meta->sync?mdj_rgb565(255,180,0):mdj_rgb565(160,160,180)); }
  /* waveforms */
  { mdj_marker_t mk[MDJ_CUES_MAX]; int nmk; mdj_ui_markers(d,mk,&nmk);
    /* beat ticks from the grid around the window */
    static uint32_t tick_f[512]; static uint8_t tick_n[512]; int nt=0;
    if(d->grid.n){ int64_t span=mdj_wave_span_frames(w,480,rate,zoom_ms); int64_t lo=(int64_t)pos-span/2-rate, hi=(int64_t)pos+span/2+rate; if(lo<1)lo=1;
      uint32_t bfr=mdj_grid_prev_beat(&d->grid,(uint32_t)lo,rate);
      while(nt<512&&(int64_t)bfr<hi){ tick_f[nt]=bfr; tick_n[nt]=mdj_grid_beat_number(&d->grid,bfr,rate); nt++; uint32_t nb=mdj_grid_next_beat(&d->grid,bfr,rate); if(nb<=bfr) break; bfr=nb; } }
    /* the detail view, with an active loop (any kind: auto, manual, beat, hot or memory loop) as a CDJ-style amber band over the
     * looped section, bold in/out lines and a bar along the bottom (mdj_wave_draw_detail_loop) */
    mdj_wave_draw_detail_loop(f,w,0,46,480,104,pos,rate,zoom_ms,tick_f,(uint32_t)nt,tick_n,d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in,d->loop_in,d->loop_out);
    mdj_wave_draw_markers_detail(f,w,0,46,480,104,pos,rate,zoom_ms,mk,nmk); MDJ_UI_MARK(0);
    /* bar under the detail view: minute ticks (TIME SCALE) or the phrase bar (PSSI): coloured segments over the track length, label of the current phrase */
    if(meta->time_scale&&total_frames){ uint32_t step=rate*60; for(uint32_t fr=0;fr<total_frames;fr+=step){ int x=(int)((uint64_t)fr*480/total_frames); mdj_fb_fill(f,x,152,1,6,fr%(step*5)?mdj_rgb565(90,90,110):mdj_rgb565(200,200,220)); }
      mdj_fb_fill(f,0,155,480,1,mdj_rgb565(50,50,60)); }
    else if(meta->nphr>0&&d->grid.n&&total_frames){ const char*cur=0; uint16_t curc=0;
      for(int i=0;i<meta->nphr;i++){ uint32_t b0=meta->phr[i].beat>0?meta->phr[i].beat-1:0; uint32_t f0=b0<d->grid.n?d->grid.b[b0].frame:total_frames;
        uint32_t f1=total_frames; if(i+1<meta->nphr){ uint32_t b1=meta->phr[i+1].beat>0?meta->phr[i+1].beat-1:0; f1=b1<d->grid.n?d->grid.b[b1].frame:total_frames; }
        int x0=(int)((uint64_t)f0*480/total_frames), x1=(int)((uint64_t)f1*480/total_frames); if(x1<=x0) x1=x0+1; uint16_t c=mdj_phrase_colour(meta->mood,meta->phr[i].kind);
        mdj_fb_fill(f,x0,152,x1-x0-1,6,c); if(pos>=f0&&pos<f1){ cur=mdj_phrase_name(meta->mood,meta->phr[i].kind); curc=c; } }
      if(cur){ mdj_fb_fill(f,0,46,56,12,mdj_rgb565(0,0,0)); mdj_fb_print(f,&MDJ_F_SMALL,3,47,cur,curc,0); } }
    { char zl[24]; snprintf(zl,24,"ZOOM %gs",zoom_ms/1000.0); mdj_fb_print_r(f,&MDJ_F_SMALL,474,48,zl,mdj_rgb565(120,120,140)); }
    mdj_wave_draw_overview(f,w,0,160,480,40,pos,total_frames,d->cue,d->loop_active?d->loop_in:MDJ_NOCUE,d->loop_active?d->loop_out:MDJ_NOCUE);
    mdj_wave_draw_markers_overview(f,0,160,480,40,total_frames,mk,nmk); MDJ_UI_MARK(1); }
  /* time */
  { uint32_t fr=elapsed?pos:(total_frames>pos?total_frames-pos:0); uint32_t ms=(uint32_t)((uint64_t)fr*1000/rate); char s[32]; snprintf(s,32,"%s%02u:%02u.%03u",elapsed?"":"-",ms/60000,(ms/1000)%60,ms%1000);
    /* end-of-track alert (CDJ): under 30 s to go, the time flashes red (2 Hz) */
    int alert=total_frames>pos&&total_frames-pos<30*rate&&d->clk.playing; uint16_t tc=alert?(((t_ms/250)&1)?mdj_rgb565(255,60,60):mdj_rgb565(120,20,20)):mdj_rgb565(255,255,255);
    mdj_fb_print(f,&MDJ_F_SMALL,6,222,elapsed?"ELAPSED":"REMAIN",alert?mdj_rgb565(255,60,60):mdj_rgb565(120,120,140),0); mdj_fb_print(f,&MDJ_F_BIG,6,236,s,tc,0); }
  /* beat countdown (CDJ-3000, Addendum 53): bars.beats to the next memory cue ahead; amber inside the last bar */
  { uint32_t bars=0,beats=0; if(d->grid.n&&mdj_mem_countdown((mdj_deck_t*)d,&bars,&beats)){ char s[24]; if(bars>99) snprintf(s,sizeof s,"NEXT CUE  99+"); else snprintf(s,sizeof s,"NEXT CUE  %u.%u",bars,beats);
      mdj_fb_print(f,&MDJ_F_SMALL,100,222,s,bars==0?mdj_rgb565(255,180,0):mdj_rgb565(120,120,140),0); } }
  /* status line */
  mdj_fb_print(f,&MDJ_F_SMALL,250,206,d->clk.playing?"PLAY":"PAUSE",d->clk.playing?mdj_rgb565(80,255,120):mdj_rgb565(255,120,80),0);
  if(d->master_tempo&&!d->key_sync) mdj_fb_print(f,&MDJ_F_SMALL,300,206,"MASTER TEMPO",mdj_rgb565(255,180,0),0);
  if(d->slip) mdj_fb_print(f,&MDJ_F_SMALL,400,206,"SLIP",d->slipping?mdj_rgb565(255,80,80):mdj_rgb565(255,180,0),0);
  if(meta->master) mdj_fb_print(f,&MDJ_F_SMALL,436,206,"MASTER",mdj_rgb565(255,180,0),0);                                        /* BEAT SYNC (Addendum 53): MASTER, or SYNC (blinking while catching / out of range) */
  else if(meta->sync) mdj_fb_print(f,&MDJ_F_SMALL,448,206,"SYNC",(meta->sync_locked&&!meta->sync_range)||((t_ms/250)&1)?(meta->sync_range?mdj_rgb565(255,80,80):mdj_rgb565(255,180,0)):mdj_rgb565(90,70,20),0);
  if(d->key_sync) mdj_fb_print(f,&MDJ_F_SMALL,300,206,d->master_tempo?"MT  KEY SYNC":"KEY SYNC",mdj_rgb565(80,200,255),0);
  if(meta->track_remote){ char pl[24]; snprintf(pl,sizeof pl,"FROM %s",meta->peer[0]?meta->peer:"LINK"); mdj_fb_print(f,&MDJ_F_SMALL,100,206,pl,mdj_rgb565(80,200,255),140); }   /* the track streams from the other player's stick */
  else if(meta->peer_seen&&!meta->master&&!meta->sync){ char pl[24]; snprintf(pl,sizeof pl,"LINK %s",meta->peer); mdj_fb_print(f,&MDJ_F_SMALL,100,206,pl,mdj_rgb565(80,200,255),140); }   /* a player heard on the LINK port */
  { char lt[32]; if(d->loop_active&&d->loop_out!=MDJ_NOCUE){ uint32_t bl=mdj_beatlen_at((mdj_deck_t*)d,d->loop_in); uint32_t len=d->loop_out-d->loop_in; uint32_t beats=bl?(len+bl/2)/bl:0; if(beats) snprintf(lt,sizeof lt,"LOOP %u beat%s",beats,beats==1?"":"s"); else snprintf(lt,sizeof lt,"LOOP 1/%u",bl&&len?(bl+len/2)/len:1); }
    else if(d->loop_out!=MDJ_NOCUE) snprintf(lt,sizeof lt,"RELOOP"); else snprintf(lt,sizeof lt,"LOOP  --");
    mdj_fb_print(f,&MDJ_F_SMALL,250,220,lt,d->loop_active?mdj_rgb565(255,140,0):mdj_rgb565(120,120,140),0); }
  if(d->quantize) mdj_fb_print(f,&MDJ_F_SMALL,380,220,"QUANTIZE",mdj_rgb565(80,200,255),0);
  if(meta->no_usb) mdj_fb_print(f,&MDJ_F_SMALL,440,220,"NO USB",((t_ms/500)&1)?mdj_rgb565(255,70,70):mdj_rgb565(150,40,40),0);
  if(meta->toast&&meta->toast[0]&&t_ms<meta->toast_until_ms){ mdj_fb_fill(f,0,206,244,12,mdj_rgb565(0,0,0)); mdj_fb_print(f,&MDJ_F_SMALL,6,207,meta->toast,mdj_rgb565(255,220,80),238); }
  /* hot cue row: without banks one pad per physical button (4, drawn wider; 8 = the full row); with banks all eight,
   * the live four (bank 0 = A-D, bank 1 = E-H) at full colour over a bright underline, the other four dimmed */
  if(pads<1) pads=1; if(pads>8) pads=8; int row=bank>=0?8:pads; int pw=row<=4?52:24, pstep=row<=4?56:28;
  int live0=bank>=0?bank*pads:0, live1=bank>=0?bank*pads+pads:row; if(live1>8) live1=8;
  for(int i=0;i<row;i++){ int x=250+i*pstep; char l[2]={(char)('A'+i),0}; int live=i>=live0&&i<live1;
    if(d->hot[i]!=MDJ_NOCUE){ uint8_t r=0x1a,g=0xff,b=0x00; if(d->hot_has_rgb[i]){ r=d->hot_rgb[i][0]; g=d->hot_rgb[i][1]; b=d->hot_rgb[i][2]; }
      if(!live){ r=(uint8_t)(r/3); g=(uint8_t)(g/3); b=(uint8_t)(b/3); }
      mdj_fb_fill(f,x,238,pw,18,mdj_rgb565(r,g,b)); mdj_fb_print(f,&MDJ_F_SMALL,x+4,241,l,live?mdj_rgb565(0,0,0):mdj_rgb565(150,150,160),0);
      if(d->hot_out[i]!=MDJ_NOCUE){ uint16_t lc=live?mdj_rgb565(0,0,0):mdj_rgb565(150,150,160); mdj_fb_fill(f,x+pw-10,242,2,10,lc); mdj_fb_fill(f,x+pw-6,242,2,10,lc); } }
    else { mdj_fb_fill(f,x,238,pw,18,live?mdj_rgb565(30,30,40):mdj_rgb565(16,16,22)); mdj_fb_print(f,&MDJ_F_SMALL,x+pw/2-3,241,l,live?mdj_rgb565(90,90,110):mdj_rgb565(50,50,62),0); } }
  if(bank>=0){ int x0=250+live0*pstep, x1=250+(live1-1)*pstep+pw; mdj_fb_fill(f,x0,257,x1-x0,2,mdj_rgb565(255,255,255)); }   /* the buttons drive these four */
  /* beat lamps */
  { uint16_t bpm=0; uint8_t beat=0; if(d->grid.n) mdj_grid_phase_q16(&d->grid,pos,&bpm,&beat,rate); for(int i=0;i<4;i++) mdj_fb_fill(f,250+i*13,260,11,6,(beat==i+1)?mdj_rgb565(255,80,80):mdj_rgb565(50,50,60)); }
}
#endif
