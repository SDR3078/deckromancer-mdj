/* mdj_library.h — on-device rekordbox library: parses PIONEER/rekordbox/export.pdb
 * (DeviceSQL) into a track list, plus artists/playlists; and a CDJ-style browse UI.
 * C port of pdb_read.py (validated on 178 real tracks). The pdb (1.1 MB for 178 tracks,
 * 1.1 MB for [the library's size]: ~1.5 KB a track on a big library) is read one 4 KB page at a time while
 * it is parsed — a DeviceSQL row and its strings live inside their page — so a library of
 * any size costs one page of RAM beyond the result. (It used to be mapped whole; under the
 * player's mlockall since Addendum 51 a mapping is read in and LOCKED whole: a 20 MB pdb
 * would have pinned 20 MB of a 64 MB box — Addendum 53, second review.) What stays
 * resident is the track/name/playlist arrays, sized to the rows the export has (Addendum 55:
 * they grow by doubling while the pdb is read and are trimmed to the rows found — 0.4 MB for
 * a [the library's size]-track export; they used to be allocated at their caps, ~2.5 MB whatever the stick held,
 * and mlockall made every byte of that resident). The caps below still bound them. */
#ifndef MDJ_LIBRARY_H
#define MDJ_LIBRARY_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "mdj_fb.h"
#include "mdj_art.h"

#define PDB_PAGE 0x1000
#define MDJ_MAXTRACKS 4096

typedef struct {
  uint32_t id, artist_id, album_id, key_id, bpm100; uint16_t duration; uint32_t artwork_id;   /* artwork_id @0x1c -> artwork table (type 13) */
  char title[64]; char artist[48]; char album[48]; char key[8];
  char path[192];        /* /Contents/... audio path on the stick */
  char anlz[96];         /* /PIONEER/USBANLZ/.../ANLZ0000.DAT */
} mdj_track_t;

typedef struct { uint32_t id; char name[48]; } mdj_name_t;
/* artwork row (table 13): id @0, path string @4 -> /PIONEER/Artwork/000NN/aNNN.jpg (80x80 baseline JPEG; rekordbox 6 also writes aNNN_m.jpg) */
#define MDJ_MAXART 2048
typedef struct { uint32_t id; char path[48]; } mdj_art_t;
/* playlist_tree row (table 7): parent @0, sort_order @8, id @0xc, is_folder @0x10, name @0x14;
 * playlist_entries row (table 8): entry_index @0, track_id @4, playlist_id @8 (Addendum 21) */
#define MDJ_MAXPL 256
#define MDJ_MAXPLE 16384
typedef struct { uint32_t id, parent, sort; int is_folder; char name[48]; } mdj_playlist_t;
typedef struct { uint32_t idx, track_id, playlist_id; } mdj_plentry_t;

#define MDJ_MAXNAMES 2048
#define MDJ_MAXKEYS 512
typedef struct {
  mdj_track_t*t; uint32_t n;
  mdj_name_t*artists; uint32_t nart; mdj_name_t*albums; uint32_t nalb; mdj_name_t*keys; uint32_t nkey;
  mdj_playlist_t*pl; uint32_t npl; mdj_plentry_t*ple; uint32_t nple;
  mdj_art_t*art; uint32_t nart_rows;
  uint32_t cap_t, cap_art, cap_alb, cap_key, cap_pl, cap_ple, cap_art_rows;   /* allocated rows (Addendum 55): grown while parsing, trimmed after */
} mdj_lib_t;
/* room for one more row in *arr (n used of *cap): doubles from 32 up to max; 0 = there is room, -1 = at max or out of memory
 * (the row is dropped, as rows past the caps always were) */
__attribute__((noinline,unused)) static int mdj_lib_room(void**arr,uint32_t n,uint32_t*cap,size_t elem,uint32_t max){
  if(n<*cap) return 0; if(*cap>=max) return -1;
  uint32_t nc=*cap?*cap*2:32; if(nc>max) nc=max;
  void*p=realloc(*arr,(size_t)nc*elem); if(!p) return -1; *arr=p; *cap=nc; return 0;
}
/* the rows found and no more: realloc down (an array with no rows is freed: every reader is bounded by its count) */
static inline void mdj_lib_trim(void**arr,uint32_t n,uint32_t*cap,size_t elem){
  if(!n){ free(*arr); *arr=0; *cap=0; return; } if(n==*cap) return;
  void*p=realloc(*arr,(size_t)n*elem); if(p){ *arr=p; *cap=n; }
}

static inline uint16_t pl16(const uint8_t*p){return (uint16_t)(p[0]|(p[1]<<8));}
static inline uint32_t pl32(const uint8_t*p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}

/* DeviceSQL string -> UTF-8. crate-digger device_sql_string: first byte = length_and_kind.
 *  odd  : short ASCII, (b>>1)-1 chars follow (up to 126)
 *  0x40 : long ASCII  — u16 LE total length @+1, pad @+3, text @+4 (length-4 bytes)
 *  0x90 : long UTF-16LE — same header, UTF-16LE text @+4 (used for any non-ASCII title/artist)
 * (An earlier version read the length @+2, text @+6 and decoded big-endian: every accented or
 *  curly-quoted title came out empty.) */
static inline void pdb_string(const uint8_t*d,long n,long pos,char*out,int cap){
  out[0]=0; if(pos<0||pos+4>n) return; uint8_t b=d[pos];
  if(b&1){ int ln=(b>>1)-1; if(ln<0)ln=0; if(ln>cap-1)ln=cap-1; if(pos+1+ln>n) ln=(int)(n-pos-1); memcpy(out,d+pos+1,ln); out[ln]=0; return; }
  int ln=pl16(d+pos+1)-4; if(ln<0)ln=0; if(pos+4+ln>n) ln=(int)(n-pos-4); const uint8_t*p=d+pos+4;
  if(b==0x40){ if(ln>cap-1)ln=cap-1; memcpy(out,p,ln); out[ln]=0; return; }
  if(b==0x90){ int o=0;
    for(int i=0;i+1<ln&&o<cap-4;i+=2){ uint32_t c=p[i]|(p[i+1]<<8); if(!c)break;
      if(c>=0xD800&&c<0xDC00&&i+3<ln){ uint32_t lo=p[i+2]|(p[i+3]<<8); c=0x10000+((c-0xD800)<<10)+(lo-0xDC00); i+=2; }
      if(c<0x80)out[o++]=(char)c; else if(c<0x800){out[o++]=(char)(0xC0|(c>>6));out[o++]=(char)(0x80|(c&0x3F));}
      else if(c<0x10000){out[o++]=(char)(0xE0|(c>>12));out[o++]=(char)(0x80|((c>>6)&0x3F));out[o++]=(char)(0x80|(c&0x3F));}
      else {out[o++]=(char)(0xF0|(c>>18));out[o++]=(char)(0x80|((c>>12)&0x3F));out[o++]=(char)(0x80|((c>>6)&0x3F));out[o++]=(char)(0x80|(c&0x3F));} }
    out[o]=0; return; }
}
/* the pdb, one page at a time: page pi read into pg (kept while the next request is the same page); NULL past the end / on a short read */
typedef struct { FILE*f; uint32_t npages, cur; int have; uint8_t pg[PDB_PAGE]; } pdb_src_t;
static inline const uint8_t* pdb_page(pdb_src_t*s,uint32_t pi){
  if(pi>=s->npages) return 0; if(s->have&&s->cur==pi) return s->pg;
  s->have=0; if(fseek(s->f,(long)pi*PDB_PAGE,SEEK_SET)!=0||fread(s->pg,1,PDB_PAGE,s->f)!=PDB_PAGE) return 0;   /* (pi*PDB_PAGE < the file size <= 2^31-1: fits a 32-bit long) */
  s->cur=pi; s->have=1; return s->pg;
}
/* iterate present rows of ONE page (d = its PDB_PAGE bytes) via the end-of-page row index; cb(d, PDB_PAGE, row offset in the page) */
typedef void (*pdb_rowcb)(const uint8_t*d,long n,long rp,void*u);
static inline void pdb_page_rows(const uint8_t*d,pdb_rowcb cb,void*u){
  const long n=PDB_PAGE, base=0;
  /* the row slots to walk (crate-digger rekordbox_pdb.ksy, the page header): the low 13 bits of the little-endian bytes
   * 0x18-0x1a (num_row_offsets; the high 11 bits count the rows still present). The old rule took the u16 at 0x22 (a
   * transaction field, not a count) whenever it exceeded the byte at 0x18: on the real export's 284-slot playlist_entries
   * pages it read 283, losing the last slot (five pages), or 175, losing 109 slots (one page) — entries lost
   * (Addendum 57). Index pages (page_flags 0x40 at 0x1b) hold no rows. */
  if(d[base+0x1b]&0x40) return;
  uint32_t num_rows=((uint32_t)d[base+0x18]|(uint32_t)d[base+0x19]<<8|(uint32_t)d[base+0x1a]<<16)&0x1fff; long heap=base+0x28;
  uint32_t ngroups=(num_rows+15)/16;
  /* row index (crate-digger row_group): group g ENDS at page_end - g*0x24; its presence flags are
   * at end-4 and row r's heap offset at end-(6+2r), i.e. the offsets run BACKWARDS from the end.
   * (An earlier version read them forwards, which only works for full 16-row groups — partially
   * filled groups then pair flags with the wrong slots and most of the library was dropped.) */
  for(uint32_t g=0;g<ngroups;g++){ long gend=base+PDB_PAGE-(long)g*0x24; if(gend-0x24<heap) break;
    uint16_t flags=pl16(d+gend-4);
    for(int r=0;r<16;r++){ uint32_t idx=g*16+r; if(idx>=num_rows)break; if(!(flags&(1<<r)))continue;
      uint16_t ofs=pl16(d+gend-6-2*r); long rp=heap+ofs; if(rp+24<=n) cb(d,n,rp,u); } }   /* rows need >= 24 B of fixed fields */
}
/* follow the next_page chain from first_page; a chain longer than the file has pages is a loop (a corrupt file): stop there */
static inline void pdb_walk_table(pdb_src_t*s,uint32_t first,pdb_rowcb cb,void*u){
  uint32_t pi=first, guard=0;
  while(pi&&pi<s->npages&&guard++<=s->npages){ const uint8_t*p=pdb_page(s,pi); if(!p) break; uint32_t next=pl32(p+0x0c); pdb_page_rows(p,cb,u); if(next==pi) break; pi=next; }
}
typedef struct { mdj_lib_t*L; int kind; } pdb_ctx_t;
static void pdb_track_cb(const uint8_t*d,long n,long rp,void*u){
  pdb_ctx_t*c=u; mdj_lib_t*L=c->L; if(rp+136>n) return;
  mdj_track_t t; memset(&t,0,sizeof t);
  t.bpm100=pl32(d+rp+0x38); t.id=pl32(d+rp+0x48); t.duration=pl16(d+rp+0x54); t.artist_id=pl32(d+rp+0x44);
  t.album_id=pl32(d+rp+0x40); t.key_id=pl32(d+rp+0x20); t.artwork_id=pl32(d+rp+0x1c);   /* crate-digger track_row: artwork_id@0x1c, key_id@0x20, album_id@0x40 (0x28/0x30 are label_id/bitrate) */
  uint16_t so[21]; for(int k=0;k<21;k++) so[k]=pl16(d+rp+94+(2*k));
  #define S(k,dst) do{ if(so[k]>0&&so[k]<PDB_PAGE) pdb_string(d,n,rp+so[k],dst,sizeof dst); }while(0)
  S(14,t.anlz); S(17,t.title); S(20,t.path);
  #undef S
  if(!t.id||(!t.path[0]&&!t.title[0])||t.bpm100>100000) return;
  for(uint32_t i=0;i<L->n;i++) if(L->t[i].id==t.id) return;    /* dedupe */
  if(mdj_lib_room((void**)&L->t,L->n,&L->cap_t,sizeof *L->t,MDJ_MAXTRACKS)) return;
  L->t[L->n++]=t;
}
static void pdb_name_cb(const uint8_t*d,long n,long rp,void*u){
  pdb_ctx_t*c=u; mdj_lib_t*L=c->L; mdj_name_t e; memset(&e,0,sizeof e);
  /* artist/album/key rows: id @+4 (artist/album) or @+0 (key), name offset byte @+... (crate-digger) */
  if(c->kind==2){ e.id=pl32(d+rp+4); uint16_t sub=pl16(d+rp); long ofs=(sub==0x64)?pl16(d+rp+10):d[rp+9];   /* artist_row: subtype 0x64 = far name offset */
    if(rp+ofs<n) pdb_string(d,n,rp+ofs,e.name,sizeof e.name); if(!mdj_lib_room((void**)&L->artists,L->nart,&L->cap_art,sizeof e,MDJ_MAXNAMES)) L->artists[L->nart++]=e; }
  else if(c->kind==3){ e.id=pl32(d+rp+12); uint8_t ofs=d[rp+21]; if(rp+ofs<n) pdb_string(d,n,rp+ofs,e.name,sizeof e.name); if(!mdj_lib_room((void**)&L->albums,L->nalb,&L->cap_alb,sizeof e,MDJ_MAXNAMES)) L->albums[L->nalb++]=e; }   /* album_row: id @0xc (artist_id @8) */
  else if(c->kind==7){ if(!mdj_lib_room((void**)&L->pl,L->npl,&L->cap_pl,sizeof *L->pl,MDJ_MAXPL)){ mdj_playlist_t*pl=&L->pl[L->npl++]; pl->parent=pl32(d+rp); pl->sort=pl32(d+rp+8); pl->id=pl32(d+rp+12); pl->is_folder=pl32(d+rp+16)!=0; pdb_string(d,n,rp+20,pl->name,sizeof pl->name); } }
  else if(c->kind==8){ if(!mdj_lib_room((void**)&L->ple,L->nple,&L->cap_ple,sizeof *L->ple,MDJ_MAXPLE)){ mdj_plentry_t*pe=&L->ple[L->nple++]; pe->idx=pl32(d+rp); pe->track_id=pl32(d+rp+4); pe->playlist_id=pl32(d+rp+8); } }
  else if(c->kind==5){ e.id=pl32(d+rp); pdb_string(d,n,rp+8,e.name,sizeof e.name); if(!mdj_lib_room((void**)&L->keys,L->nkey,&L->cap_key,sizeof e,MDJ_MAXKEYS)) L->keys[L->nkey++]=e; }
  else if(c->kind==13){ if(rp+5<=n&&!mdj_lib_room((void**)&L->art,L->nart_rows,&L->cap_art_rows,sizeof *L->art,MDJ_MAXART)){ mdj_art_t*a=&L->art[L->nart_rows]; a->id=pl32(d+rp); a->path[0]=0; pdb_string(d,n,rp+4,a->path,sizeof a->path); if(a->id&&a->path[0]) L->nart_rows++; } }
}
static inline const char* mdj_lib_name(const mdj_name_t*a,uint32_t n,uint32_t id){ for(uint32_t i=0;i<n;i++) if(a[i].id==id) return a[i].name; return ""; }
/* artwork path on the stick for an artwork_id ("" if none) */
static inline const char* mdj_lib_artwork_path(const mdj_lib_t*L,uint32_t artwork_id){ if(!artwork_id||!L->art) return ""; for(uint32_t i=0;i<L->nart_rows;i++) if(L->art[i].id==artwork_id) return L->art[i].path; return ""; }

static inline void mdj_lib_free(mdj_lib_t*L){ free(L->t); free(L->artists); free(L->albums); free(L->keys); free(L->pl); free(L->ple); free(L->art); memset(L,0,sizeof *L); }
/* 0 tracks (an empty or unreadable export) frees everything and returns 0: a caller that retries every second must not leak (the
 * player's mlockall makes each lost copy 2.5 MB of locked RAM: Addendum 53, second review) */
static inline int mdj_lib_load(mdj_lib_t*L,const char*pdb_path){
  memset(L,0,sizeof *L);
  FILE*f=fopen(pdb_path,"rb"); if(!f) return -1;
  struct stat st; if(fstat(fileno(f),&st)||st.st_size<0x1c||st.st_size>0x7fffffffL){ fclose(f); return -1; } long n=(long)st.st_size;
  struct { pdb_src_t s; uint8_t h[PDB_PAGE]; } *w=malloc(sizeof *w); if(!w){ fclose(f); return -1; }   /* (8 KB, off the stack: the LINK job thread runs this too) */
  w->s.f=f; w->s.npages=(uint32_t)(n/PDB_PAGE); w->s.have=0; w->s.cur=0;
  long hn=(long)fread(w->h,1,PDB_PAGE,f); if(hn<0x1c){ free(w); fclose(f); return -1; }                   /* the header and its table list: the first page */
  uint32_t numtab=pl32(w->h+8); if(numtab>(uint32_t)((hn-0x1c)/16)) numtab=(uint32_t)((hn-0x1c)/16);
  pdb_ctx_t c={L,0};                                                                /* (every array starts empty and grows: mdj_lib_room) */
  for(uint32_t i=0;i<numtab;i++){ long o=0x1c+i*16; uint32_t ttype=pl32(w->h+o), first=pl32(w->h+o+8);
    if(ttype==0){ pdb_walk_table(&w->s,first,pdb_track_cb,&c); }
    else if(ttype==2||ttype==3||ttype==5||ttype==7||ttype==8||ttype==13){ c.kind=(int)ttype; pdb_walk_table(&w->s,first,pdb_name_cb,&c); } }
  free(w); fclose(f);
  if(!L->n){ mdj_lib_free(L); return 0; }
  mdj_lib_trim((void**)&L->t,L->n,&L->cap_t,sizeof *L->t); mdj_lib_trim((void**)&L->artists,L->nart,&L->cap_art,sizeof *L->artists);
  mdj_lib_trim((void**)&L->albums,L->nalb,&L->cap_alb,sizeof *L->albums); mdj_lib_trim((void**)&L->keys,L->nkey,&L->cap_key,sizeof *L->keys);
  mdj_lib_trim((void**)&L->pl,L->npl,&L->cap_pl,sizeof *L->pl); mdj_lib_trim((void**)&L->ple,L->nple,&L->cap_ple,sizeof *L->ple);
  mdj_lib_trim((void**)&L->art,L->nart_rows,&L->cap_art_rows,sizeof *L->art);
  /* playlists in rekordbox order (sort_order within parent) */
  for(uint32_t i=1;i<L->npl;i++){ mdj_playlist_t k=L->pl[i]; uint32_t j=i; while(j>0&&(L->pl[j-1].parent>k.parent||(L->pl[j-1].parent==k.parent&&L->pl[j-1].sort>k.sort))){ L->pl[j]=L->pl[j-1]; j--; } L->pl[j]=k; }
  /* resolve names into tracks */
  for(uint32_t i=0;i<L->n;i++){ mdj_track_t*t=&L->t[i];
    strncpy(t->artist,mdj_lib_name(L->artists,L->nart,t->artist_id),sizeof t->artist-1);
    strncpy(t->album,mdj_lib_name(L->albums,L->nalb,t->album_id),sizeof t->album-1);
    strncpy(t->key,mdj_lib_name(L->keys,L->nkey,t->key_id),sizeof t->key-1); }
  return (int)L->n;
}

/* ---- sorting (by title / artist / bpm) ---- */
static int cmp_title(const void*a,const void*b){ int r=strcasecmp(((const mdj_track_t*)a)->title,((const mdj_track_t*)b)->title); if(r) return r; return (int)((const mdj_track_t*)a)->id-(int)((const mdj_track_t*)b)->id; }
static int cmp_artist(const void*a,const void*b){ int r=strcasecmp(((const mdj_track_t*)a)->artist,((const mdj_track_t*)b)->artist); if(r) return r; return cmp_title(a,b); }
static int cmp_bpm(const void*a,const void*b){ uint32_t x=((const mdj_track_t*)a)->bpm100,y=((const mdj_track_t*)b)->bpm100; if(x!=y) return x<y?-1:1; return cmp_title(a,b); }
static int cmp_key(const void*a,const void*b){ int r=strcasecmp(((const mdj_track_t*)a)->key,((const mdj_track_t*)b)->key); if(r) return r; return cmp_title(a,b); }
static inline void mdj_lib_sort(mdj_lib_t*L,int mode){ qsort(L->t,L->n,sizeof(mdj_track_t),mode==1?cmp_artist:mode==2?cmp_bpm:mode==3?cmp_key:cmp_title); }
#define MDJ_SORT_N 4
static const char*const mdj_sort_names[MDJ_SORT_N]={"TITLE","ARTIST","BPM","KEY"};

/* ---- browse UI: list with highlight, CDJ-ish ---- */
/* tracks of a playlist, in entry order; returns count; out[] holds indices into L->t */
static inline int mdj_lib_playlist_tracks(const mdj_lib_t*L,uint32_t playlist_id,uint32_t*out,int max){
  int n=0; uint32_t ids[MDJ_MAXPLE/8]; uint32_t idx[MDJ_MAXPLE/8]; int m=0;
  for(uint32_t i=0;i<L->nple&&m<(int)(sizeof ids/sizeof ids[0]);i++) if(L->ple[i].playlist_id==playlist_id){ ids[m]=L->ple[i].track_id; idx[m]=L->ple[i].idx; m++; }
  for(int i=1;i<m;i++){ uint32_t ki=ids[i],kx=idx[i]; int j=i; while(j>0&&idx[j-1]>kx){ ids[j]=ids[j-1]; idx[j]=idx[j-1]; j--; } ids[j]=ki; idx[j]=kx; }   /* by entry index */
  for(int i=0;i<m&&n<max;i++){ for(uint32_t t=0;t<L->n;t++) if(L->t[t].id==ids[i]){ out[n++]=t; break; } }
  return n;
}
static inline int mdj_lib_playlist_count(const mdj_lib_t*L,uint32_t playlist_id){ int n=0; for(uint32_t i=0;i<L->nple;i++) if(L->ple[i].playlist_id==playlist_id) n++; return n; }

/* browser: mode 0 = all tracks (sorted), 1 = playlist list, 2 = tracks of a playlist */
#define MDJ_BROWSE_MAX 4096
typedef struct { int sel, top, rows, sort; int mode; uint32_t playlist_id; uint32_t*idx; int nidx; char title[48]; int remote; char remote_name[20]; } mdj_browse_t;   /* remote: the other player's stick over the LINK port (Addendum 53) */
static inline int mdj_browse_count(const mdj_browse_t*b,const mdj_lib_t*L){ return b->mode==1?(int)L->npl:b->mode==2?b->nidx:(int)L->n; }
static inline void mdj_browse_open_playlists(mdj_browse_t*b){ b->mode=1; b->sel=0; b->top=0; }
static inline void mdj_browse_open_playlist(mdj_browse_t*b,const mdj_lib_t*L,uint32_t playlist_id){
  if(!b->idx) b->idx=(uint32_t*)calloc(MDJ_BROWSE_MAX,sizeof(uint32_t));
  b->nidx=b->idx?mdj_lib_playlist_tracks(L,playlist_id,b->idx,MDJ_BROWSE_MAX):0; b->mode=2; b->playlist_id=playlist_id; b->sel=0; b->top=0;   /* (no memory for the list: an empty one) */
  b->title[0]=0; for(uint32_t i=0;i<L->npl;i++) if(L->pl[i].id==playlist_id){ snprintf(b->title,sizeof b->title,"%s",L->pl[i].name); break; } }
/* BROWSE in the playlist list: open the selected playlist. Nothing when the list has no such row — an export with tracks and no
 * playlists shows an empty list, and since Addendum 55 its table is freed (NULL), so the row must be checked against the count
 * (Addendum 55 review finding 1: BROWSE there read L->pl[0] through NULL). 1 = opened. The device and the sim both come here. */
static inline int mdj_browse_open_selected(mdj_browse_t*b,const mdj_lib_t*L){
  if(b->mode!=1||b->sel<0||(uint32_t)b->sel>=L->npl||!L->pl) return 0;
  mdj_browse_open_playlist(b,L,L->pl[b->sel].id); return 1; }
__attribute__((noinline,unused)) static const mdj_track_t* mdj_browse_track(const mdj_browse_t*b,const mdj_lib_t*L,int row){ if(b->mode==2) return row<b->nidx?&L->t[b->idx[row]]:0; return row<(int)L->n?&L->t[row]:0; }
/* letter search (SHIFT + BROWSE on a CDJ): jump to the next/previous track whose sort field starts with a different letter */
__attribute__((noinline,unused)) static const char* mdj_browse_field(const mdj_browse_t*b,const mdj_lib_t*L,int i){ const mdj_track_t*t=mdj_browse_track(b,L,i); if(!t) return ""; return b->sort==1?t->artist:b->sort==3?t->key:t->title; }
static inline void mdj_browse_jump_letter(mdj_browse_t*b,const mdj_lib_t*L,int dir){
  int cnt=mdj_browse_count(b,L); if(cnt<2||b->mode==1) return; char cur=(char)toupper((unsigned char)mdj_browse_field(b,L,b->sel)[0]); int i=b->sel;
  if(dir>0){ while(i+1<cnt&&(char)toupper((unsigned char)mdj_browse_field(b,L,i+1)[0])==cur) i++; if(i+1<cnt) i++; }
  else { while(i>0&&(char)toupper((unsigned char)mdj_browse_field(b,L,i-1)[0])==cur) i--; if(i>0){ i--; char c2=(char)toupper((unsigned char)mdj_browse_field(b,L,i)[0]); while(i>0&&(char)toupper((unsigned char)mdj_browse_field(b,L,i-1)[0])==c2) i--; } }
  b->sel=i; if(b->sel<b->top)b->top=b->sel; if(b->sel>=b->top+b->rows)b->top=b->sel-b->rows+1; if(b->top<0)b->top=0;
}
static inline void mdj_browse_move(mdj_browse_t*b,const mdj_lib_t*L,int delta){
  int cnt=mdj_browse_count(b,L); b->sel+=delta; if(b->sel<0)b->sel=0; if(b->sel>=cnt)b->sel=cnt-1; if(b->sel<0)b->sel=0;
  if(b->sel<b->top)b->top=b->sel; if(b->sel>=b->top+b->rows)b->top=b->sel-b->rows+1; if(b->top<0)b->top=0;
}
/* optional artwork tile of the selected track for the header (MDJ_ART_BROWSE square, RGB565) — set by the app, NULL = none */
static const uint16_t*mdj_browse_art_tile;
static inline void mdj_browse_draw(mdj_fb_t*f,const mdj_lib_t*L,const mdj_browse_t*b,int x0,int y0,int wd,int ht){
  mdj_fb_fill(f,x0,y0,wd,ht,mdj_rgb565(10,10,14));
  const char*hdr=mdj_sort_names[b->sort&3]; char line[128]; int cnt=mdj_browse_count(b,L);
  /* header bar */
  mdj_fb_fill(f,x0,y0,wd,16,mdj_rgb565(24,24,34));
  { char where[40]=""; if(b->remote) snprintf(where,sizeof where,"LINK %s  ",b->remote_name);
    if(b->mode==1) snprintf(line,sizeof line,"%sPLAYLISTS",where); else if(b->mode==2) snprintf(line,sizeof line,"%sPLAYLIST  %s",where,b->title); else snprintf(line,sizeof line,"%sBROWSE  %s",where,hdr); }
  mdj_fb_print(f,&MDJ_F_SMALL,x0+6,y0+2,line,b->remote?mdj_rgb565(80,200,255):mdj_rgb565(255,180,0),wd-80);
  snprintf(line,sizeof line,"%d/%d",cnt?b->sel+1:0,cnt); mdj_fb_print_r(f,&MDJ_F_SMALL,x0+wd-6,y0+2,line,mdj_rgb565(170,170,190));
  int rowh=14; int y=y0+18; int wt=wd*50/100, wa=wd*32/100, wk=wd*8/100;   /* title | artist | key | bpm */
  if(b->mode==1){ for(int r=0;r<b->rows;r++){ int i=b->top+r; if(i>=(int)L->npl) break; const mdj_playlist_t*pl=&L->pl[i];
      int selr=(i==b->sel); if(selr) mdj_fb_fill(f,x0+2,y-1,wd-4,rowh,mdj_rgb565(0,70,140));
      uint16_t c=selr?mdj_rgb565(255,255,255):mdj_rgb565(205,205,215);
      mdj_fb_print(f,&MDJ_F_SMALL,x0+6,y,pl->is_folder?"[+]":"   ",mdj_rgb565(255,180,0),0);
      mdj_fb_print(f,&MDJ_F_SMALL,x0+30,y,pl->name,c,wd-120);
      snprintf(line,sizeof line,"%d tracks",mdj_lib_playlist_count(L,pl->id)); mdj_fb_print_r(f,&MDJ_F_SMALL,x0+wd-6,y,line,mdj_rgb565(150,150,170));
      y+=rowh; } return; }
  for(int r=0;r<b->rows;r++){ int i=b->top+r; if(i>=cnt) break; const mdj_track_t*t=mdj_browse_track(b,L,i); if(!t) break;
    int selr=(i==b->sel); if(selr) mdj_fb_fill(f,x0+2,y-1,wd-4,rowh,mdj_rgb565(0,70,140));
    uint16_t c=selr?mdj_rgb565(255,255,255):mdj_rgb565(205,205,215), c2=selr?mdj_rgb565(220,230,255):mdj_rgb565(150,150,170);
    int tx=x0+6; if(selr&&mdj_browse_art_tile){ mdj_fb_blit565(f,x0+4,y-1,MDJ_ART_BROWSE,MDJ_ART_BROWSE,mdj_browse_art_tile); tx+=MDJ_ART_BROWSE+2; }   /* selected row: artwork tile (set by the app) */
    mdj_fb_print(f,&MDJ_F_SMALL,tx,y,t->title[0]?t->title:"(untitled)",c,wt-8-(tx-x0-6));
    mdj_fb_print(f,&MDJ_F_SMALL,x0+6+wt,y,t->artist,c2,wa-8);
    mdj_fb_print(f,&MDJ_F_SMALL,x0+6+wt+wa,y,t->key,c2,wk-4);
    snprintf(line,sizeof line,"%u.%02u",t->bpm100/100,t->bpm100%100); mdj_fb_print_r(f,&MDJ_F_SMALL,x0+wd-6,y,line,c);
    y+=rowh; }
}
#endif
