/* mdj_art.h — album artwork thumbnails from the rekordbox export.
 * export.pdb's artwork table (type 13) maps a track's artwork_id to /PIONEER/Artwork/000NN/aNNN.jpg,
 * an 80x80 baseline JPEG written by rekordbox; rekordbox 6+ also writes aNNN_m.jpg (a larger copy)
 * next to it. mdj_art_load decodes one (mdj_jpeg.h) and box-scales it into a w x h RGB565 tile for
 * the screens. Cost on the box: ~2 ms for the 80x80 file, ~20 ms for a 240x240 "_m" one — done on
 * the main thread at track load / browse-cursor change, never on the audio thread. */
#ifndef MDJ_ART_H
#define MDJ_ART_H
#include "mdj_jpeg.h"
#include "mdj_fopen.h"
#include <stdio.h>
#include <string.h>

#define MDJ_ART_DECK 40     /* deck screen tile, px */
#define MDJ_ART_BROWSE 14   /* browser: tile in the selected row (row height), px */
#define MDJ_ART_MAXFILE (768*1024)

static inline uint8_t* mdj_art_read(const char*path,long*n){ FILE*f=mdj_fopen(path,"rb"); if(!f) return 0; fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
  if(len<=0||len>MDJ_ART_MAXFILE){ fclose(f); return 0; } uint8_t*d=(uint8_t*)malloc((size_t)len); if(!d||fread(d,1,(size_t)len,f)!=(size_t)len){ fclose(f); free(d); return 0; } fclose(f); *n=len; return d; }

/* Decode `path` (a file on disk) into dst (w*h RGB565). 0 = ok, -1 = unreadable/undecodable. */
static inline int mdj_art_file(const char*path,int w,int h,uint16_t*dst){
  long n; uint8_t*d=mdj_art_read(path,&n); if(!d) return -1; uint8_t*rgb; int iw,ih; int r=mdj_jpeg_decode(d,n,&rgb,&iw,&ih); free(d); if(r) return -1;
  mdj_img_scale_565(rgb,iw,ih,dst,w,h,w); free(rgb); return 0;
}
/* The track's artwork from the stick: `pdb_path` is the artwork table's path (/PIONEER/Artwork/...).
 * prefer_large=1 tries the rekordbox-6 "_m" copy first (for the deck tile), else the 80x80 one. */
static inline int mdj_art_load(const char*stick,const char*pdb_path,int prefer_large,int w,int h,uint16_t*dst){
  if(!pdb_path||!pdb_path[0]) return -1; char p[640]; const char*ext=strrchr(pdb_path,'.'); if(!ext) ext=pdb_path+strlen(pdb_path);
  if(prefer_large){ snprintf(p,sizeof p,"%s%.*s_m%s",stick,(int)(ext-pdb_path),pdb_path,ext); if(mdj_art_file(p,w,h,dst)==0) return 0; }
  snprintf(p,sizeof p,"%s%s",stick,pdb_path); if(mdj_art_file(p,w,h,dst)==0) return 0;
  if(!prefer_large){ snprintf(p,sizeof p,"%s%.*s_m%s",stick,(int)(ext-pdb_path),pdb_path,ext); if(mdj_art_file(p,w,h,dst)==0) return 0; }
  return -1;
}
/* placeholder tile when a track has no artwork: dark square with a lighter disc */
static inline void mdj_art_placeholder(int w,int h,uint16_t*dst){
  int cx=w/2,cy=h/2,r=(w<h?w:h)*5/12;
  for(int y=0;y<h;y++) for(int x=0;x<w;x++){ int dx=x-cx,dy=y-cy; int d2=dx*dx+dy*dy; uint16_t c=mdj_jpeg_565(28,28,36); if(d2<=r*r) c=mdj_jpeg_565(70,70,84); if(d2<=(r/4)*(r/4)) c=mdj_jpeg_565(28,28,36); dst[y*w+x]=c; }
}
#endif
