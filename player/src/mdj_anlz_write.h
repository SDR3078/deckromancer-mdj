/* mdj_anlz_write.h — write cues/loops BACK into the rekordbox ANLZ files on the stick, the way a
 * CDJ does when you press MEMORY or store a hot cue, so rekordbox picks them up afterwards.
 *
 * Mirrors exactly what rekordbox 6 writes (pinned on Sander's three exports, Addendum 25):
 *   .DAT:  PCOB(type 1 hot, PCPT entries)  PCOB(type 0 memory, PCPT entries)
 *   .EXT:  PCOB(hot, EMPTY)  PCOB(memory, EMPTY)  PCO2(hot, PCP2 entries)  PCO2(memory, PCP2 entries)
 * The four tags replace the file's existing PCOB/PCO2 run in place (between PWV3 and PQT2 in
 * every .EXT seen; after PWV2 in the .DAT); every other tag is copied verbatim and the PMAI
 * total length is updated. Output goes to a temp file (the player's: MDJ/mdj_cues_dat.tmp and mdj_cues_ext.tmp on the stick,
 * so a write cut by a power loss leaves nothing in rekordbox's folders), is fsync'd and renamed over the original — the pair's
 * two temp files both written before either is renamed (mdj_anlz_write_pair), each rename in the order mdj_replace() keeps
 * (mdj_fsync.h). A file whose tags do not tile it exactly is not rewritten (the copy would drop the tags after the bad one),
 * and the player writes a file back only while it is the one the track was loaded from (or last written): its fingerprint
 * (Addendum 58).
 * Entry layouts:
 *   PCOB hdr (24 B): type u32 @0x0c, 0 u16 @0x10, count u16 @0x12, 0xffffffff @0x14
 *   PCPT (56 B):     hot u32 @0x0c, status u32 @0x10 (as loaded: 4 = active loop, else 0), 0x00010000 @0x14, 0xffff 0xffff @0x18,
 *                    type u8 @0x1c, 00 03 e8, time ms @0x20, loop end ms @0x24 (0xffffffff = cue), 16-byte tail @0x28
 *                    (cue and loop end in 1/75 s frames and their MP3 byte offsets: rekordbox fills it for VBR files, zero
 *                    for CBR; an entry written back unchanged keeps its own, a new one gets zeros)
 *   PCO2 hdr (20 B): type u32 @0x0c, count u16 @0x10, 0 u16 @0x12
 *   PCP2 (88+L B):   hot u32 @0x0c, type u8 @0x10, 00 03 e8, time @0x14, loop @0x18, color_id u8 @0x1c,
 *                    01 @0x1d, zeros, numerator u16 @0x24, denominator u16 @0x26, len_comment u32 @0x28,
 *                    comment UTF-16BE (L bytes, with rekordbox's trailing 00 00: crate-digger anlz.adoc) @0x2c,
 *                    color_code u8, R G B, 40 zero bytes */
#ifndef MDJ_ANLZ_WRITE_H
#define MDJ_ANLZ_WRITE_H
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include "mdj_cues.h"
#include "mdj_fsync.h"

/* (the entry encoders, mdj_pcpt_put and mdj_pcp2_put, and the UTF-16 comment are in mdj_cues.h: the reader uses them to tell
 * what a write-back would change) */
static inline uint32_t mdj_cues_count(const mdj_cues_t*C,int type_hot){ uint32_t n=0; for(int i=0;i<C->n;i++) if((C->c[i].hot!=0)==(type_hot!=0)) n++; return n; }
static inline uint32_t mdj_cue_comment_bytes(const mdj_cue_t*c){ uint8_t tmp[2*sizeof c->comment+2]; return mdj_cue_comment16(c,tmp,sizeof tmp); }
/* the PCPT entries of the file being rewritten: one written back unchanged (the same letter, type, time and loop end) keeps
 * its 16-byte tail, which the cue list does not carry (zeroed in every rewrite before Addendum 58: track B's, the test export's row 522, VBR) */
typedef struct { const uint8_t*e[MDJ_CUES_MAX]; int n; } mdj_pcpt_src_t;
static inline void mdj_pcpt_collect(const uint8_t*d,uint32_t N,uint32_t hdr,mdj_pcpt_src_t*S){
  S->n=0; uint32_t off=hdr;
  while(off>=12&&off<=N-12){ const uint8_t*t=d+off; uint32_t h=cbe32(t+4),l=cbe32(t+8); if(l<12||l>N-off||h>l) break;
    if(!memcmp(t,"PCOB",4)&&l>=0x14&&h>=0x14){ uint32_t cnt=cbe16(t+0x12), eo=h;
      for(uint32_t k=0;k<cnt&&eo<=l-12;k++){ const uint8_t*e=t+eo; uint32_t el=cbe32(e+8); if(el<12||el>l-eo) break;
        if(el>=0x38&&!memcmp(e,"PCPT",4)&&S->n<MDJ_CUES_MAX) S->e[S->n++]=e; eo+=el; } }
    off+=l; }
}
static inline const uint8_t* mdj_pcpt_twin(const mdj_pcpt_src_t*S,const mdj_cue_t*c,uint64_t*taken){
  if(!S) return 0;
  for(int i=0;i<S->n;i++){ const uint8_t*e=S->e[i]; if((*taken>>i&1)||cbe32(e+0x0c)!=c->hot||e[0x1c]!=(c->type==2?2:1)||cbe32(e+0x20)!=c->time_ms) continue;
    if(c->type==2&&cbe32(e+0x24)!=c->loop_ms) continue;
    *taken|=1ull<<i; return e; }
  return 0;
}

/* PCOB tag for one type; `with_entries`=0 writes the empty header rekordbox puts in the .EXT; S: the file's own PCPT entries
 * (their tails), or NULL. Returns bytes written (cap must be >= 24 + 56*count) */
static inline uint32_t mdj_anlz_build_pcob(uint8_t*out,const mdj_cues_t*C,int type_hot,int with_entries,const mdj_pcpt_src_t*S){
  uint32_t n=with_entries?mdj_cues_count(C,type_hot):0;
  memset(out,0,24+56*n); memcpy(out,"PCOB",4); awbe32(out+4,24); awbe32(out+8,24+56*n); awbe32(out+0x0c,(uint32_t)type_hot); awbe16(out+0x12,(uint16_t)n); awbe32(out+0x14,0xffffffffu);
  uint8_t*e=out+24; if(!with_entries) return 24; uint64_t taken=0;
  for(int i=0;i<C->n;i++){ const mdj_cue_t*c=&C->c[i]; if((c->hot!=0)!=(type_hot!=0)) continue;
    const uint8_t*src=mdj_pcpt_twin(S,c,&taken); e+=mdj_pcpt_put(e,c,src?src+0x28:0); }
  return 24+56*n;
}
/* PCO2 tag (NXS2 format) for one type; cap >= 20 + sum(88 + comment bytes) */
static inline uint32_t mdj_anlz_build_pco2(uint8_t*out,const mdj_cues_t*C,int type_hot){
  uint32_t n=mdj_cues_count(C,type_hot);
  memset(out,0,20); memcpy(out,"PCO2",4); awbe32(out+4,20); awbe32(out+0x0c,(uint32_t)type_hot); awbe16(out+0x10,(uint16_t)n);
  uint8_t*e=out+20;
  for(int i=0;i<C->n;i++){ const mdj_cue_t*c=&C->c[i]; if((c->hot!=0)!=(type_hot!=0)) continue;
    e+=mdj_pcp2_put(e,c); }
  uint32_t total=(uint32_t)(e-out); awbe32(out+8,total); return total;
}
/* upper bound for the four fresh tags */
static inline size_t mdj_anlz_cue_tags_cap(const mdj_cues_t*C){ size_t s=2*24+2*20; for(int i=0;i<C->n;i++) s+=56+88+2*sizeof C->c[i].comment+2; return s; }
/* the file's tags tile it exactly: the PMAI header, then tags whose lengths fit, ending at the file's end. Only such a file
 * is rewritten: the copy stops at a tag that does not fit and would drop it and every tag after it (Addendum 58: a corrupt
 * PWV5 length lost PWV5 and PWV4), or bytes past the last tag. */
static inline int mdj_anlz_whole(const uint8_t*d,long n){
  if(n<16||memcmp(d,"PMAI",4)) return 0; uint32_t N=(uint32_t)n, off=cbe32(d+4); if(off<16||off>N) return 0;
  while(off<=N-12){ uint32_t h=cbe32(d+off+4),l=cbe32(d+off+8); if(l<12||l>N-off||h>l) return 0; off+=l; }
  return off==N;
}
/* rewrite one ANLZ buffer: the existing PCOB/PCO2 run is replaced in place by fresh tags (DAT:
 * PCOB with entries; EXT: empty PCOBs + PCO2 with entries). Returns a malloc'd buffer + length, or NULL. */
static inline uint8_t* mdj_anlz_rewrite_cues(const uint8_t*d,long n,const mdj_cues_t*C,int is_ext,long*out_len){
  if(!mdj_anlz_whole(d,n)) return 0; uint32_t N=(uint32_t)n, hdr=cbe32(d+4);
  size_t cap=(size_t)n+mdj_anlz_cue_tags_cap(C)+64; uint8_t*o=(uint8_t*)malloc(cap); if(!o) return 0;
  mdj_pcpt_src_t S; mdj_pcpt_collect(d,N,hdr,&S);
  memcpy(o,d,hdr); size_t w=hdr; uint32_t off=hdr; int placed=0;
  #define MDJ_EMIT_CUE_TAGS() do{ w+=mdj_anlz_build_pcob(o+w,C,1,!is_ext,&S); w+=mdj_anlz_build_pcob(o+w,C,0,!is_ext,&S); \
      if(is_ext){ w+=mdj_anlz_build_pco2(o+w,C,1); w+=mdj_anlz_build_pco2(o+w,C,0); } placed=1; }while(0)
  while(off>=12&&off<=N-12){ const uint8_t*t=d+off; uint32_t h=cbe32(t+4),l=cbe32(t+8); if(l<12||l>N-off||h>l) break;
    if(!memcmp(t,"PCOB",4)||!memcmp(t,"PCO2",4)){ if(!placed) MDJ_EMIT_CUE_TAGS(); }
    else { memcpy(o+w,t,l); w+=l; }
    off+=l; }
  if(!placed) MDJ_EMIT_CUE_TAGS();
  #undef MDJ_EMIT_CUE_TAGS
  awbe32(o+8,(uint32_t)w); *out_len=(long)w; return o;
}
/* a file's fingerprint: its length (top half) and FNV-1a over its bytes. Never 0 for a file with bytes (0 = none). */
static inline uint64_t mdj_anlz_fp(const uint8_t*d,long n){ uint32_t h=2166136261u; for(long i=0;i<n;i++){ h^=d[i]; h*=16777619u; } return ((uint64_t)(uint32_t)n<<32)|h; }
/* one ANLZ file of the player's write-back: its path ("" = none: never written) and the fingerprints a write accepts — fp, the
 * file as the track loaded it or as the player last wrote it, and alt, the one before, kept while a replace is not known to be
 * on the stick (a folder or file fsync, or the read-only remount, failed: the stick holds either; a cut write was refused as
 * another stick's before: Addendum 58 review finding F15). 0 = none. */
typedef struct { char path[512]; uint64_t fp, alt; } mdj_anlz_file_t;
/* read an ANLZ file for a write-back: 0 and its bytes (*dp, malloc'd), 1 absent, -1 unreadable, -2 not a file the fingerprints
 * name — absent included: the file the track was loaded from is gone, which says another stick as much as other bytes do (it
 * was retried, the stick made writable and given an MDJ/ folder: Addendum 58 review finding F14). fp and alt 0: not checked.
 * The player passes them for the file as the track loaded it, or as it last wrote it: a stick swapped since holds another file
 * at the same path, which a pending write used to overwrite (Addendum 58). */
static inline int mdj_anlz_read_for_write(const char*path,uint64_t fp,uint64_t alt,uint8_t**dp,long*np){
  *dp=0; *np=0; FILE*f=fopen(path,"rb"); if(!f) return errno==ENOENT||errno==ENOTDIR?(fp||alt?-2:1):-1;
  fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); uint8_t*d=(uint8_t*)malloc(n>0?n:1);
  if(!d||n<=0||fread(d,1,(size_t)n,f)!=(size_t)n){ fclose(f); free(d); return -1; } fclose(f);
  if(fp||alt){ uint64_t h=mdj_anlz_fp(d,n); if(h!=fp&&(!alt||h!=alt)){ free(d); return -2; } }
  *dp=d; *np=n; return 0;
}
/* the temp file a write of `path` goes through: tmpdir/mdj_cues_dat.tmp or mdj_cues_ext.tmp (one each: the pair is written
 * before either is renamed), or <path>.tmp without a tmpdir. The player's tmpdir is the stick's MDJ folder: a write cut by a
 * power loss leaves its temp file there, not in PIONEER/USBANLZ, and the next write takes it over (Addendum 58). */
static inline void mdj_anlz_tmp(char*tmp,size_t cap,const char*path,const char*tmpdir,int is_ext){
  if(tmpdir) snprintf(tmp,cap,"%s/mdj_cues_%s.tmp",tmpdir,is_ext?"ext":"dat"); else snprintf(tmp,cap,"%s.tmp",path); }
/* the rewrite of a file (read as d, n) with the list C, written to `tmp` and fsync'd, not renamed: 0 = ok (*fp = the new file's
 * fingerprint), -1 = error (the temp removed, its folder fsync'd: mdj_remove_synced; errno says why: ENOSPC on a full stick;
 * a temp that is a device is refused before anything is written and left as it is, EACCES: mdj_tmp_open),
 * -3 = not rewritable whole */
static inline int mdj_anlz_stage_cues(const char*tmp,const uint8_t*d,long n,const mdj_cues_t*C,int is_ext,uint64_t*fp){
  long on=0; uint8_t*o=mdj_anlz_rewrite_cues(d,n,C,is_ext,&on); if(!o) return -3;
  FILE*w=mdj_tmp_open(tmp,"wb"); if(!w){ int e=errno; free(o); errno=e; return -1; }
  int e=fwrite(o,1,(size_t)on,w)==(size_t)on?0:errno?errno:EIO;                       /* (fsync checked: a rename over the file needs the bytes on the stick) */
  if(fflush(w)!=0&&!e) e=errno?errno:EIO; if(!e&&fsync(fileno(w))!=0) e=errno?errno:EIO; if(fclose(w)!=0&&!e) e=errno?errno:EIO;
  *fp=mdj_anlz_fp(o,on); free(o); if(e){ mdj_remove_synced(tmp); errno=e; return -1; } return 0;
}
/* replace the file at `path` (read as d, n) by its rewrite with the list C: its temp file (mdj_anlz_tmp), then mdj_replace.
 * 0 = ok (*fp, when given, = the written file's fingerprint), 1 = written, not known to be on the stick (mdj_replace), -1 = error
 * (the file unchanged), -3 = not rewritable whole. */
static inline int mdj_anlz_write_cues(const char*path,const uint8_t*d,long n,const mdj_cues_t*C,int is_ext,const char*tmpdir,uint64_t*fp){
  char tmp[600]; uint64_t f=0; mdj_anlz_tmp(tmp,sizeof tmp,path,tmpdir,is_ext);
  int r=mdj_anlz_stage_cues(tmp,d,n,C,is_ext,&f); if(r) return r;
  r=mdj_replace(tmp,path); if(r>=0&&fp) *fp=f; return r;
}
/* write the list C back into the pair F[0] (the DAT) and F[1] (the EXT), each with its bytes as read for this write (d[k], n[k];
 * NULL: not written). Both rewrites are staged first, each in its own temp file in tmpdir, written and fsync'd; only when both
 * are is either renamed, so a write that fails — a full stick, which the EXT's temp hits first — leaves both files as they were
 * (the DAT was renamed before the EXT's temp was tried, and a nearly full stick kept a new DAT beside an old EXT, rewritten at
 * each retry: Addendum 58 review finding F3). Only a pull between the two renames can still split the pair (tmpdir made durable
 * first when it is new: app_mdj_dir, mdj_player.c, second review S1). A DAT replaced but
 * not known to be on the stick (mdj_replace's 1: its old file stays open, its clusters allocated) does not stop the EXT's: the
 * pair stays whole, and the EXT's fsync of MDJ/ writes the DAT's temp entry off the stick too, before the remount writes the
 * DAT's new entry (the check of review finding F2). res[k]: 0 written, 1 written but not known to be on the stick (*err: why),
 * -1 not written (*err: why, 0 if not known), -3 not rewritable whole, -4 not written because the other file could not be,
 * 2 not asked. F[k].fp follows a written file; F[k].alt keeps the file it replaced while res is 1. 0 = each file asked for was
 * written (1 included). */
static inline int mdj_anlz_write_pair(mdj_anlz_file_t F[2],uint8_t*const d[2],const long n[2],const mdj_cues_t*C,const char*tmpdir,int res[2],int*err){
  char tmp[2][600]; uint64_t nf[2]={0,0}; int bad=0; *err=0;
  for(int k=0;k<2;k++){ res[k]=d[k]?-4:2; if(!d[k]||bad) continue; mdj_anlz_tmp(tmp[k],sizeof tmp[k],F[k].path,tmpdir,k);
    res[k]=mdj_anlz_stage_cues(tmp[k],d[k],n[k],C,k,&nf[k]); if(res[k]){ *err=res[k]==-1?errno:0; bad=1; } }
  for(int k=0;k<2;k++){ if(res[k]) continue;
    if(bad){ mdj_remove_synced(tmp[k]); res[k]=-4; continue; }                        /* staged, but the other one was not: neither renamed */
    uint64_t was=mdj_anlz_fp(d[k],n[k]); int r=mdj_replace(tmp[k],F[k].path);
    if(r<0){ *err=errno; bad=1; res[k]=-1; continue; }                               /* (the DAT's rename failed: the EXT's temp goes too) */
    if(r&&!*err) *err=errno?errno:EIO;
    F[k].fp=nf[k]; F[k].alt=r?was:0; res[k]=r; }
  return bad?-1:0;
}
/* a write the stick may not hold after all (the read-only remount after it failed): the file it replaced, as read for that write
 * (d, n), is accepted too at the next write */
static inline void mdj_anlz_unsure(mdj_anlz_file_t*F,const uint8_t*d,long n){ F->alt=mdj_anlz_fp(d,n); }
/* read-modify-write one file (<path>.tmp, fsync, rename), unchecked; 0 = ok, -1 = error, 1 = file absent */
static inline int mdj_anlz_save_cues(const char*path,const mdj_cues_t*C,int is_ext){
  uint8_t*d; long n; int r=mdj_anlz_read_for_write(path,0,0,&d,&n); if(r) return r;
  r=mdj_anlz_write_cues(path,d,n,C,is_ext,0,0); free(d); return r<0?-1:0;
}
#endif
