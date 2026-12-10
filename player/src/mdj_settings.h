/* mdj_settings.h — persistent player settings: plain key=value text, written atomically (temp file +
 * rename) and debounced by the app. Where: MDJ/mdj_settings.txt on the USB stick (the app sets the
 * path when the stick mounts — like a CDJ's MY SETTINGS on USB; until then there is no path, and
 * nothing is read or written: the player keeps off the NAND, including the stock app's settings UBIFS
 * on mtd1, docs/SAFETY.md C1). --settings FILE overrides (the sim). */
#ifndef MDJ_SETTINGS_H
#define MDJ_SETTINGS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include "mdj_fsync.h"

typedef struct {
  int zoom_i, elapsed, range_i, quantize, master_tempo, vinyl, trim_mode, autoloop_beats_i, time_mode_remain;
  int browse_sort;
  int cue_write;                /* write hot/memory cues back to the stick's ANLZ files (cue_write=0 disables; so does MDJ_READONLY in the stick root) */
  int interp;                   /* resampler: 1 = 16-tap windowed sinc (default), 0 = 4-tap Catmull-Rom */
  int wave_mode;                /* waveform: 0 = RGB (PWV5), 1 = 3-band (PWV7 from the .2EX, when present), 2 = blue (classic) */
  /* the rest mirrors rekordbox's My Settings (mdj_mysetting.h); rb_settings=1 loads PIONEER/MYSETTING*.DAT from the stick when newer than this file */
  int auto_cue, auto_cue_level; /* auto cue on load: level 0:-36 .. 7:-78 dB, 8: first memory cue */
  int quantize_beat;            /* quantize resolution: 0 = 1 beat, 1 = 1/2, 2 = 1/4, 3 = 1/8 */
  int hotcue_color;             /* 1: pads/markers in rekordbox's colours, 0: green (loops amber) */
  int hotcue_autoload;          /* stored; rekordbox hot cues are always loaded (see FINDINGS Addendum 31) */
  int beatjump;                 /* BEAT JUMP size index: 0: 1/2, 1: 1, 2: 2, 3: 4, 4: 8, 5: 16, 6: 32, 7: 64 beats */
  int wave_pos;                 /* detail playhead: 0 centre, 1 left */
  int key_alnum;                /* key display: 0 classic (Fm), 1 alphanumeric (4A) */
  int wave_phrase;              /* bar under the detail view: 1 phrases, 0 time scale */
  int overview_half;            /* overview: 0 full (mirrored), 1 half */
  int play_mode;                /* 0 continue (the next track in the list plays at the end), 1 single (stop at the end) */
  int load_lock;                /* EJECT/LOAD LOCK: 1 = a track cannot be loaded while the deck plays */
  int brake_ms, start_ms;       /* VINYL SPEED ADJUST times (0 = instant): brake on pause / platter touch, start on play / release */
  int vsa_mode;                 /* which events the times apply to: 0 touch+release, 1 touch, 2 release (rekordbox's VINYL SPEED ADJUST) */
  int rb_settings;
  int hotcue_bank;              /* 1: a bare SHIFT tap flips the four HOT CUE buttons between cues A-D and E-H (Addendum 51); 0: four cues, SHIFT does nothing on its own */
  /* audio output (Addendum 51; read when the PCM is opened, i.e. at player start or at a self-tuning reopen) */
  int audio_period;             /* ALSA period in frames (64..2048): the render granule and the slack unit */
  int audio_periods;            /* periods in the buffer (2..16): latency = periods x period / 44.1 kHz */
  int audio_tune;               /* 1: an xrun while the outputs are live steps audio_periods up by one (saved to this file), at most once per 10 s */
  int audio_rewind;             /* 1: on an absolute jump (hot cue, cue, memory call, reloop, beat jump, search) the queued audio beyond the margin is rewound and re-rendered: the jump is heard after the margin, not after the whole buffer */
  /* scratch (Addendum 52): the model and its two knobs (mdj_deck.h) */
  int scratch_model;            /* 1: position tracking (default), 0: the velocity model of the first builds */
  int scratch_window;           /* position tracking: the velocity is averaged over about this many encoder ticks (4..64; 16) */
  int scratch_corr_ms;          /* position tracking: time constant of the pull onto the position estimate (5..200 ms; 20) */
  int link_share;               /* LINK (Addendum 53): 1 = serve this stick read-only to the other player on the LINK port (and browse its stick); 0 = beat sync only */
  int prolink;                  /* Pro DJ Link (Addendum 55): 1 = join the network as a player (a number, status, beats, BEAT SYNC / MASTER with CDJs,
                                 * mixers and other MDJs); 0 = stay off it (no number, no SYNC; the LINK browse between MDJs still works) */
  int player_number;            /* the Pro DJ Link player number to claim: 1..4, or 0 = the lowest free one (a CDJ's "AUTO") */
  int sync_trim_us;             /* what the DAC adds after the ALSA buffer, in us (-20000..20000; 0): BEAT SYNC places what is heard that much later
                                 * (mdj_outclock.h; BRINGUP §6b measures it against a CDJ: positive when the MDJ is heard after the CDJ in a sync) */
  char path[256]; int dirty; int64_t dirty_since_us;
  int unreadable;               /* the file was not text the player reads (UTF-16): write-back off, the file never overwritten (second review S5) */
} mdj_settings_t;

static inline void mdj_settings_defaults(mdj_settings_t*s){ memset(s,0,sizeof *s); s->zoom_i=1; s->elapsed=1; s->range_i=1; s->quantize=1; s->vinyl=1; s->autoloop_beats_i=4; s->cue_write=1; s->interp=1; s->auto_cue=1; s->auto_cue_level=7; s->hotcue_color=1; s->hotcue_autoload=1; s->beatjump=3; s->wave_phrase=1; s->rb_settings=1;
  s->hotcue_bank=1; s->audio_period=256; s->audio_periods=4; s->audio_tune=1; s->audio_rewind=0; s->scratch_model=1; s->scratch_window=16; s->scratch_corr_ms=20; s->link_share=1; s->prolink=1; s->player_number=0; s->sync_trim_us=0; }   /* no path until the stick sets one: never a NAND path */
static inline int mdj_settings_clamp_period(int v){ return v<64?64:v>2048?2048:v; }
static inline int mdj_settings_clamp_periods(int v){ return v<2?2:v>16?16:v; }
/* one "key=value" line as people write it: a UTF-8 BOM (Notepad's), blanks around the key, the '=' and the value, any case
 * (the key comes back lower-case). Before, only "cue_write=0" counted: "Cue_Write = 0" or a BOM was ignored and the default 1
 * held (Addendum 58 review finding F13). 1 = a key and a number; 2 = a key and its '=' but no number (k filled: "cue_write=off");
 * 0 = no such line. *e: where the number ends (the reader judges the rest of a cue_write line: the seventh review's stick-5). */
static inline int mdj_settings_kve(const char*line,char*k,size_t kcap,int*v,const char**e){
  const unsigned char*p=(const unsigned char*)line; size_t n=0; uint32_t x=0; int neg, any=0;
  if(p[0]==0xef&&p[1]==0xbb&&p[2]==0xbf) p+=3;
  while(*p==' '||*p=='\t') p++;
  for(;(*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_';p++){ if(n+1>=kcap) return 0; k[n++]=(char)(*p>='A'&&*p<='Z'?*p|0x20:*p); }
  k[n]=0; while(*p==' '||*p=='\t') p++;
  if(!n||*p!='=') return 0;
  for(p++;*p==' '||*p=='\t';p++){} neg=*p=='-'; if(*p=='-'||*p=='+') p++;          /* (by hand: strtoll costs the image 756 B) */
  for(;*p>='0'&&*p<='9';p++,any=1) x=x>=0x0ccccccdu?0x80000000u:x*10+(uint32_t)(*p-'0');
  *e=(const char*)p; if(!any) return 2; if(x>0x7fffffffu) x=0x7fffffffu; *v=neg?-(int)x:(int)x; return 1;
}
static inline int mdj_settings_kv(const char*line,char*k,size_t kcap,int*v){ const char*e; return mdj_settings_kve(line,k,kcap,v,&e); }
static inline int mdj_settings_load(mdj_settings_t*s,const char*path){
  if(path) snprintf(s->path,sizeof s->path,"%s",path); s->unreadable=0; if(!s->path[0]) return -1; FILE*f=fopen(s->path,"r");
  if(!f){ if(errno!=ENOENT&&errno!=ENOTDIR){ s->unreadable=1; s->cue_write=0;    /* the file is there but will not open (EIO: a bad
      * sector in MDJ/; EACCES; EMFILE): fail safe, as a file we cannot read to its end does (the fifth review's player5-2). ENOENT/
      * ENOTDIR = no such file: the defaults stand, write-back on, a first save makes it (replace_order.py's first-save path) */
      fprintf(stderr,"settings: %s cannot be opened: cue write-back is off, and the file is not overwritten\n",s->path); }
    return -1; }
  char line[96]; int n=0, ln=0, said=0, cuts=0, cw=-1, cws=0;   /* cw: what this file's own lines say of cue_write: -1 none names it, 1 a clean cue_write=1, 0 off;
    * said, cuts, cws: the notices logged, at most 10 a file of each kind (the cue_write ones, cws, had no cap: a file of such lines logged
    * one for each at every mount; the check of the seventh round's fixes). The cap is on the log only: each such line still turns it off */
  { unsigned char h[256]; size_t hn=fread(h,1,sizeof h,f); int rd=ferror(f);   /* not text the player reads: fail safe, as with a value it cannot read */
    if(rd||(hn>=2&&((h[0]==0xFF&&h[1]==0xFE)||(h[0]==0xFE&&h[1]==0xFF)))||(hn>=5&&!memcmp(h,"{\\rtf",5))||memchr(h,0,hn)){   /* UTF-16 (Notepad's "Unicode",
      * with a BOM or without: its NULs), RTF (TextEdit's default), any NUL byte (the third review: these left write-back on, and the next save
      * rewrote the file as cue_write=1); a read that fails, EIO or a folder at the name (the fourth review: read as an empty file) */
      fprintf(stderr,"settings: %s %s; nothing in it is read, cue write-back is off, and the file is not overwritten\n",s->path,rd?"cannot be read":"is not plain text (UTF-16, RTF or a NUL byte): save it as plain text, UTF-8 or ANSI");
      s->unreadable=1; s->cue_write=0; fclose(f); return 0; }
    rewind(f); }
  for(;;){ int L=0,c,cut=0,nm=0,cm=0; uint64_t w=0;                  /* a line ends at CR, LF or CRLF, as mdj_keymap.h reads it (stick-3): fgets saw no lines in a CR-only
      * file (one key per 95-byte chunk, so cue_write=0 after another key was never read) and read an overlong line's tail as a line
      * of its own (its cue_write=1 overrode an earlier cue_write=0); the file is small */
    while((c=getc(f))!=EOF&&c!='\n'&&c!='\r'){ if(L<(int)sizeof line-1) line[L++]=(char)c; else cut=1;   /* past 95 characters the rest is dropped, not a line of its own */
      if(c=='#') cm=1; else if(!cm&&(unsigned)((c|32)-'a')<26){ w=w<<8|(unsigned)(c|32); nm+=w==0x6375657772697465ull; } }
      /* nm: how often the line names cue_write (the seventh review's stick-5: the reader knew it only as a line's first token, so a no-break
       * or zero-width space before it, "cue-write=0", "cue write=0" or "zoom=1 cue_write=0" left write-back on): "cuewrite" in its last 8
       * letters, in any case, before a '#' (a comment runs to the line's end), over the whole line, its dropped tail too. Everything but a
       * letter is passed over wherever it falls: blanks, '_', '-', digits, '=', the bytes of a no-break or zero-width space */
    if(c=='\r'){ int dd=getc(f); if(dd!='\n'&&dd!=EOF) ungetc(dd,f); }  /* CRLF, or a lone CR (an old Mac editor's) */
    if(c==EOF&&!L&&!cut) break;
    line[L]=0; ln++;
    if(cut){ char*cq=line+strlen(line); while(cq>line&&cq[-1]!=' '&&cq[-1]!='\t'&&cq[-1]!='#') cq--; *(cq>line?cq-1:line)=0;   /* back to the last blank or '#': no value cut short */
      if(cuts++<10) fprintf(stderr,"settings: %s line %d is longer than %d characters: the rest of it is ignored\n",s->path,ln,(int)sizeof line-1); }
    char k[32]=""; int v=0; const char*e=line; int r=mdj_settings_kve(line,k,sizeof k,&v,&e), kc=!strcmp(k,"cue_write");   /* (v is read only when r==1, which sets it; =0 for gcc -O2 -Wall, which cannot see that) */
    if(r==1&&kc&&v!=0&&v!=1) r=2;                                     /* cue_write=2: neither 0 nor 1 */
    if(nm){ const char*why=cut?" names cue_write but is longer than 95 characters":kc&&r!=1?": cue_write is not 0 or 1":0;   /* a line that names cue_write counts only as
      * one clean "cue_write=0" or "=1" line, blanks or a comment after its value. Anything else turns write-back off: a value that is not 0 or 1 (fail
      * safe: the second review's S5; the third review: "cue_write: 0", "cue_write 0" and "cue_write=2" too); an overlong line, whatever its value
      * and wherever the name falls (cut back to its last blank, a line with none was emptied and dropped, and "cue_write=0" then 85 characters
      * without a blank left write-back on: the sixth review's check of stick-3; so did 100 blanks, then cue_write=0); and (stick-5) a no-break or
      * zero-width space before it, "cue-write=0", "cue write=0", "zoom=1 cue_write=0", "cue_write=1 cue_write=0" (one hidden after a NUL too) */
      if(!why){ while(*e==' '||*e=='\t') e++; if(!kc||nm!=1||(*e&&*e!='#')) why=" names cue_write but is not a clean cue_write=0 or 1 line"; }
      if(why){ cw=0; if(cws++<10) fprintf(stderr,"settings: %s line %d%s: cue write-back off\n",s->path,ln,why); } else if(!v) cw=0; else if(cw) cw=1; }
    if(r!=1){ const char*q=line; while(*q==' '||*q=='\t'||(unsigned char)*q==0xef||(unsigned char)*q==0xbb||(unsigned char)*q==0xbf) q++;
      if(!kc&&*q&&*q!='#'&&*q!='\r'&&*q!='\n'&&said++<10) fprintf(stderr,"settings: %s line %d ignored\n",s->path,ln);
      continue; }
    n++;
    if(!strcmp(k,"zoom")) s->zoom_i=v; else if(!strcmp(k,"elapsed")) s->elapsed=!!v; else if(!strcmp(k,"range")) s->range_i=v; else if(!strcmp(k,"quantize")) s->quantize=!!v;
    else if(!strcmp(k,"master_tempo")) s->master_tempo=!!v; else if(!strcmp(k,"vinyl")) s->vinyl=!!v; else if(!strcmp(k,"mp3_trim")) s->trim_mode=v; else if(!strcmp(k,"autoloop")) s->autoloop_beats_i=v;
    else if(!strcmp(k,"browse_sort")) s->browse_sort=v; else if(kc){}   /* cue_write: judged above, and set after the loop */
    else if(!strcmp(k,"interp")) s->interp=!!v; else if(!strcmp(k,"wave")) s->wave_mode=(v<0||v>2)?0:v;
    else if(!strcmp(k,"auto_cue")) s->auto_cue=!!v; else if(!strcmp(k,"auto_cue_level")) s->auto_cue_level=(v<0||v>8)?7:v; else if(!strcmp(k,"quantize_beat")) s->quantize_beat=v&3;
    else if(!strcmp(k,"hotcue_color")) s->hotcue_color=!!v; else if(!strcmp(k,"hotcue_autoload")) s->hotcue_autoload=(v<0||v>2)?1:v; else if(!strcmp(k,"beatjump")) s->beatjump=v&7;
    else if(!strcmp(k,"wave_pos")) s->wave_pos=!!v; else if(!strcmp(k,"key_alnum")) s->key_alnum=!!v; else if(!strcmp(k,"wave_phrase")) s->wave_phrase=!!v; else if(!strcmp(k,"overview_half")) s->overview_half=!!v;
    else if(!strcmp(k,"play_mode")) s->play_mode=!!v; else if(!strcmp(k,"rb_settings")) s->rb_settings=!!v;
    else if(!strcmp(k,"load_lock")) s->load_lock=!!v; else if(!strcmp(k,"brake_ms")) s->brake_ms=(v<0||v>5000)?0:v; else if(!strcmp(k,"start_ms")) s->start_ms=(v<0||v>5000)?0:v; else if(!strcmp(k,"vsa_mode")) s->vsa_mode=(v<0||v>2)?0:v;
    else if(!strcmp(k,"hotcue_bank")) s->hotcue_bank=!!v;
    else if(!strcmp(k,"audio_period")) s->audio_period=mdj_settings_clamp_period(v); else if(!strcmp(k,"audio_periods")) s->audio_periods=mdj_settings_clamp_periods(v);
    else if(!strcmp(k,"audio_tune")) s->audio_tune=!!v; else if(!strcmp(k,"audio_rewind")) s->audio_rewind=!!v;
    else if(!strcmp(k,"scratch_model")) s->scratch_model=!!v; else if(!strcmp(k,"scratch_window")) s->scratch_window=v<4?4:v>64?64:v; else if(!strcmp(k,"scratch_corr_ms")) s->scratch_corr_ms=v<5?5:v>200?200:v;
    else if(!strcmp(k,"link_share")) s->link_share=!!v; else if(!strcmp(k,"prolink")) s->prolink=!!v; else if(!strcmp(k,"player_number")) s->player_number=(v<0||v>4)?0:v;
    else if(!strcmp(k,"sync_trim_us")) s->sync_trim_us=v<-20000?-20000:v>20000?20000:v;
    else { n--; if(said++<10) fprintf(stderr,"settings: %s line %d ignored (no such key)\n",s->path,ln); } }
  if(cw>=0) s->cue_write=cw;   /* this file's own lines decide, per load: any 0 (so two that disagree too), a bad value, an overlong line or one that
    * names cue_write otherwise turns write-back off, and a later cue_write=1 in the file does not override it (stick-3); else a clean 1 turns it on.
    * With no line naming it, the field is as it was: the default, or the stick before's (the third review's stick-4). The sixth round kept any 0
    * for the rest of the power-on, as every stick loads into this struct: a later stick's cue_write=1 stayed off, and its next settings save
    * wrote cue_write=0 into that stick's file (the seventh review's stick-3). The fail-safe paths below and above still force it off. */
  if(ferror(f)){ s->unreadable=1; s->cue_write=0; fprintf(stderr,"settings: %s could not be read to its end: cue write-back is off, and the file is not overwritten\n",s->path); }
  fclose(f); return n;
}
static inline int mdj_settings_save(mdj_settings_t*s){
  if(!s->path[0]) return -1;                                   /* no stick has set a path yet: nothing is written */
  if(s->unreadable){ fprintf(stderr,"settings: %s not overwritten: it is not text the player reads\n",s->path); return -1; }
  char tmp[300]; snprintf(tmp,sizeof tmp,"%s.tmp",s->path); FILE*f=mdj_tmp_open(tmp,"w"); if(!f) return -1;
  fprintf(f,"# MDJ player settings\nzoom=%d\nelapsed=%d\nrange=%d\nquantize=%d\nmaster_tempo=%d\nvinyl=%d\nmp3_trim=%d\nautoloop=%d\nbrowse_sort=%d\ncue_write=%d\ninterp=%d\nwave=%d\n",
          s->zoom_i,s->elapsed,s->range_i,s->quantize,s->master_tempo,s->vinyl,s->trim_mode,s->autoloop_beats_i,s->browse_sort,s->cue_write,s->interp,s->wave_mode);
  fprintf(f,"auto_cue=%d\nauto_cue_level=%d\nquantize_beat=%d\nhotcue_color=%d\nhotcue_autoload=%d\nbeatjump=%d\nwave_pos=%d\nkey_alnum=%d\nwave_phrase=%d\noverview_half=%d\nplay_mode=%d\nrb_settings=%d\n",
          s->auto_cue,s->auto_cue_level,s->quantize_beat,s->hotcue_color,s->hotcue_autoload,s->beatjump,s->wave_pos,s->key_alnum,s->wave_phrase,s->overview_half,s->play_mode,s->rb_settings);
  fprintf(f,"load_lock=%d\nbrake_ms=%d\nstart_ms=%d\nvsa_mode=%d\n",s->load_lock,s->brake_ms,s->start_ms,s->vsa_mode);
  fprintf(f,"hotcue_bank=%d\naudio_period=%d\naudio_periods=%d\naudio_tune=%d\naudio_rewind=%d\n",s->hotcue_bank,s->audio_period,s->audio_periods,s->audio_tune,s->audio_rewind);
  fprintf(f,"scratch_model=%d\nscratch_window=%d\nscratch_corr_ms=%d\nlink_share=%d\nprolink=%d\nplayer_number=%d\nsync_trim_us=%d\n",s->scratch_model,s->scratch_window,s->scratch_corr_ms,s->link_share,s->prolink,s->player_number,s->sync_trim_us);
  int bad=mdj_fsync_stream(f)!=0; if(fclose(f)!=0) bad=1; if(bad){ mdj_remove_synced(tmp); return -1; }
  int r=mdj_replace(tmp,s->path); if(r<0) return -1;   /* durable on the stick without sync(), in an order a pull cannot break (mdj_fsync.h;
                                                       * not known to be on it: the old file held until the read-only remount) */
  if(r>0) return 1;                                    /* replaced, but not known to be on the stick (a folder's or the file's fsync failed: the
                                                       * stick may hold either file): still pending, and the caller counts a failed try (the
                                                       * ninth review's stick-2: it was marked saved, and the change could revert unseen) */
  s->dirty=0; return 0;
}
/* mark changed; the app calls mdj_settings_tick() from its main loop to flush ~2 s after the last change */
static inline void mdj_settings_touch(mdj_settings_t*s,int64_t now_us){ if(!s->dirty) s->dirty_since_us=now_us; s->dirty=1; }
static inline void mdj_settings_tick(mdj_settings_t*s,int64_t now_us){ if(s->dirty&&now_us-s->dirty_since_us>2000000) mdj_settings_save(s); }
#endif
