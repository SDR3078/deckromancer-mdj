#define _GNU_SOURCE   /* fopencookie, to make a settings stream that errors mid-read (the fifth review, player5-4) */
/* cues_test — cue/loop write-back (mdj_anlz_write.h + mdj_deck.h memory/export) against the real
 * rekordbox exports.  usage: cues_test OUTDIR DAT EXT [DAT EXT ...]   (pairs; first pair gets the
 * deck round-trip).  Rewritten copies land in OUTDIR for an independent parser (pyrekordbox).
 * Also the switches that turn write-back off (mdj_settings.h's parser, MDJ_READONLY* through mdj_hatch.h's marker match). */
#include "mdj_deck.h"
#include "mdj_anlz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
/* the recorder (Addendum 58 review findings F2, F3, F15): the write-back's headers, included below, make their open, fopen,
 * fsync, rename, close and remove calls through it. It logs each call with its path (an fd's path from its open) and can fail
 * the n-th fsync of a folder, or of a file, with EIO, as a stick pulled in the middle of a write fails it. */
enum { R_OPEN=1, R_FSYNC, R_RENAME, R_CLOSE, R_REMOVE };
typedef struct { int op, fd, ret, dir; char a[320], b[320]; } rec_ev_t;
static rec_ev_t rec_ev[512]; static int rec_n, rec_on, rec_fail_dir=-1, rec_dirs, rec_fail_file=-1, rec_files, rec_fail_from=-1; static char rec_fdp[256][320];
static void rec_add(int op,int fd,int ret,int dir,const char*a,const char*b){ if(!rec_on||rec_n>=512) return; rec_ev_t*e=&rec_ev[rec_n++];
  e->op=op; e->fd=fd; e->ret=ret; e->dir=dir; snprintf(e->a,sizeof e->a,"%s",a?a:""); snprintf(e->b,sizeof e->b,"%s",b?b:""); }
static const char* rec_path(int fd){ return fd>=0&&fd<256?rec_fdp[fd]:"?"; }
static int rec_open(const char*p,int fl,...){ int fd=open(p,fl,0644); if(fd>=0&&fd<256) snprintf(rec_fdp[fd],sizeof rec_fdp[fd],"%s",p); rec_add(R_OPEN,fd,fd,0,p,(fl&O_ACCMODE)==O_RDONLY?"r":"w"); return fd; }
/* the next fopen may be made to fail (open error, not ENOENT: the fifth review's player5-2) or, on glibc, to return a stream
 * that yields "zoom=2\n" and then errors (a mid-read EIO on a dying stick: player5-4, pinning mdj_settings_load's post-loop
 * ferror, which player4-2 added). musl's fopencookie behaves differently under qemu, so the cookie case is glibc-only. */
static int rec_fopen_eio;
#if defined(__GLIBC__)
/* a readable prefix (a "zoom=2" line, or rec_cookie_txt's, then blank lines) up to byte 400, then EIO: the header read (256 B)
 * and the line loop both see valid bytes, and the error falls in the loop, past where the header looked — so only the post-loop
 * ferror catches it. */
static int rec_fopen_cookie; static long rec_cookie_off; static const char*rec_cookie_txt="zoom=2\n";
static ssize_t rec_cookie_rd(void*c,char*b,size_t n){ (void)c; if(rec_cookie_off>=400){ errno=EIO; return -1; }
  size_t i=0; for(;i<n&&rec_cookie_off<400;i++,rec_cookie_off++){ long o=rec_cookie_off; b[i]=o<(long)strlen(rec_cookie_txt)?rec_cookie_txt[o]:'\n'; } return (ssize_t)i; }
static int rec_cookie_seek(void*c,off_t*off,int w){ (void)c; rec_cookie_off = w==SEEK_SET?*off : w==SEEK_CUR?rec_cookie_off+*off : rec_cookie_off; *off=rec_cookie_off; return 0; }
#endif
static FILE* rec_fopen(const char*p,const char*m){
  if(rec_fopen_eio){ rec_fopen_eio=0; errno=EIO; rec_add(R_OPEN,-1,-1,0,p,"r"); return 0; }
#if defined(__GLIBC__)
  if(rec_fopen_cookie){ rec_fopen_cookie=0; rec_cookie_off=0; cookie_io_functions_t io={rec_cookie_rd,0,rec_cookie_seek,0}; rec_add(R_OPEN,-1,-1,0,p,"r"); return fopencookie(0,"r",io); }
#endif
  FILE*f=fopen(p,m); int fd=f?fileno(f):-1; if(fd>=0&&fd<256) snprintf(rec_fdp[fd],sizeof rec_fdp[fd],"%s",p); rec_add(R_OPEN,fd,fd,0,p,m[0]=='r'&&!strchr(m,'+')?"r":"w"); return f; }
static int rec_fsync(int fd){ struct stat st; int dir=fstat(fd,&st)==0&&S_ISDIR(st.st_mode);
  if(rec_on&&dir){ int k=rec_dirs++; if(k==rec_fail_dir||(rec_fail_from>=0&&k>=rec_fail_from)){ rec_add(R_FSYNC,fd,-1,1,rec_path(fd),0); errno=EIO; return -1; } }
  if(rec_on&&!dir&&rec_files++==rec_fail_file){ rec_add(R_FSYNC,fd,-1,0,rec_path(fd),0); errno=EIO; return -1; }
  int r=fsync(fd); rec_add(R_FSYNC,fd,r,dir,rec_path(fd),0); return r; }
static int rec_rename(const char*a,const char*b){ int r=rename(a,b); rec_add(R_RENAME,-1,r,0,a,b); return r; }
static int rec_close(int fd){ rec_add(R_CLOSE,fd,0,0,rec_path(fd),0); return close(fd); }
static int rec_remove(const char*p){ int r=remove(p); rec_add(R_REMOVE,-1,r,0,p,0); return r; }
#define open rec_open
#define fopen rec_fopen
#define fsync rec_fsync
#define rename rec_rename
#define close rec_close
#define remove rec_remove
/* readdir can fail part-way with EIO (a bad root cluster on a dying stick): mdj_dir_readonly must then read the root as read-only */
static int rec_readdir_fail;
static struct dirent* rec_readdir(DIR*d){ if(rec_readdir_fail){ errno=EIO; return 0; } return readdir(d); }
#define readdir rec_readdir
#include "mdj_anlz_write.h"
#include "mdj_settings.h"
#include "mdj_hatch.h"
#undef open
#undef fopen
#undef fsync
#undef rename
#undef close
#undef remove
static void rec_start(int fail_dir){ rec_n=0; rec_dirs=0; rec_fail_dir=fail_dir; rec_files=0; rec_fail_file=-1; rec_fail_from=-1; rec_on=1; }
/* the first recorded event at or after `from` of kind op whose path is a (NULL: any) and, for a rename, whose target is b; -1 if none */
static int rec_find(int from,int op,const char*a,const char*b){ for(int i=from>=0?from:0;i<rec_n;i++){ const rec_ev_t*e=&rec_ev[i]; if(e->op==op&&(!a||!strcmp(e->a,a))&&(!b||!strcmp(e->b,b))) return i; } return -1; }
static int rec_find_fd(int from,int op,int fd){ for(int i=from>=0?from:0;i<rec_n;i++) if(rec_ev[i].op==op&&rec_ev[i].fd==fd) return i; return -1; }
static void dir_of(const char*p,char*d,size_t cap){ snprintf(d,cap,"%s",p); char*s=strrchr(d,'/'); if(s) *s=0; }
/* the replace of `path` by `tmp` in the recorded calls, in mdj_replace's order (mdj_fsync.h): the old file opened before the
 * rename and held across it; after it, tmp's folder fsync'd, then path opened again and fsync'd (the new entry), then the old
 * file closed, then path's folder fsync'd. 1 = so. */
static int rec_replace_ok(const char*tmp,const char*path){ char dt[320],dp[320]; dir_of(tmp,dt,sizeof dt); dir_of(path,dp,sizeof dp);
  int ren=rec_find(0,R_RENAME,tmp,path); if(ren<0||rec_ev[ren].ret!=0) return 0;
  int old=-1; for(int i=0;i<ren;i++) if(rec_ev[i].op==R_OPEN&&!strcmp(rec_ev[i].a,path)&&rec_ev[i].fd>=0&&!strcmp(rec_ev[i].b,"r")){ int c=rec_find_fd(i+1,R_CLOSE,rec_ev[i].fd); if(c<0||c>ren) old=i; }
  if(old<0) return 0; int ofd=rec_ev[old].fd, cls=rec_find_fd(ren,R_CLOSE,ofd);
  int dfs=-1; for(int i=ren+1;i<rec_n&&dfs<0;i++) if(rec_ev[i].op==R_FSYNC&&rec_ev[i].dir&&!strcmp(rec_ev[i].a,dt)) dfs=i;
  int nop=rec_find(dfs,R_OPEN,path,0), nfs=nop<0?-1:rec_find_fd(nop+1,R_FSYNC,rec_ev[nop].fd);
  int tfs=-1; for(int i=cls+1;cls>=0&&i<rec_n&&tfs<0;i++) if(rec_ev[i].op==R_FSYNC&&rec_ev[i].dir&&!strcmp(rec_ev[i].a,dp)) tfs=i;
  return dfs>ren&&nop>dfs&&nfs>nop&&cls>nfs&&tfs>cls&&rec_ev[dfs].ret==0&&rec_ev[nfs].ret==0; }
/* the first fsync of a folder, at or after `from`, of the folder `dir` (NULL: any) whose result was `ret` (9: any); -1 if none */
static int rec_find_dirsync(int from,const char*dir,int ret){ for(int i=from>=0?from:0;i<rec_n;i++){ const rec_ev_t*e=&rec_ev[i]; if(e->op==R_FSYNC&&e->dir&&(ret==9||e->ret==ret)&&(!dir||!strcmp(e->a,dir))) return i; } return -1; }
/* the open for reading of `path` that is still open (not closed) at the end of the record: the held old file; -1 if none */
static int rec_held_open(const char*path){ for(int i=0;i<rec_n;i++) if(rec_ev[i].op==R_OPEN&&!strcmp(rec_ev[i].a,path)&&rec_ev[i].fd>=0&&!strcmp(rec_ev[i].b,"r")&&rec_find_fd(i+1,R_CLOSE,rec_ev[i].fd)<0) return i; return -1; }
/* tmp written (opened for writing) and fsync'd before event `before` */
static int rec_staged_before(const char*tmp,int before){ int w=-1; for(int i=0;i<before;i++) if(rec_ev[i].op==R_OPEN&&!strcmp(rec_ev[i].a,tmp)&&!strcmp(rec_ev[i].b,"w")) w=i;
  return w>=0&&rec_find_fd(w+1,R_FSYNC,rec_ev[w].fd)>w&&rec_find_fd(w+1,R_FSYNC,rec_ev[w].fd)<before; }
static int fails=0;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
static uint8_t* slurp(const char*p,long*n){ FILE*f=fopen(p,"rb"); if(!f)return 0; fseek(f,0,SEEK_END); *n=ftell(f); fseek(f,0,SEEK_SET); uint8_t*d=malloc(*n>0?*n:1); if(!d||fread(d,1,*n,f)!=(size_t)*n){fclose(f);free(d);return 0;} fclose(f); return d; }
static int write_file(const char*p,const uint8_t*d,long n){ FILE*f=fopen(p,"wb"); if(!f) return -1; int ok=fwrite(d,1,n,f)==(size_t)n; return fclose(f)==0&&ok?0:-1; }
static int cue_eq(const mdj_cue_t*a,const mdj_cue_t*b){
  return a->hot==b->hot&&a->type==b->type&&a->time_ms==b->time_ms&&a->loop_ms==b->loop_ms&&a->has_rgb==b->has_rgb&&a->r==b->r&&a->g==b->g&&a->b==b->b
      &&a->color_code==b->color_code&&a->color_id==b->color_id&&a->loop_beats==b->loop_beats&&a->loop_den==b->loop_den&&!strcmp(a->comment,b->comment); }
static int cues_eq(const mdj_cues_t*A,const mdj_cues_t*B){ if(A->n!=B->n) return 0; for(int i=0;i<A->n;i++) if(!cue_eq(&A->c[i],&B->c[i])) return 0; return 1; }
/* the bytes of the PCOB/PCO2 run only */
static long cue_run(const uint8_t*d,long n,long*start){ uint32_t off=abe32(d+4); long s=-1,e=-1; while(off+12<=(uint32_t)n){ uint32_t l=abe32(d+off+8); if(l<12||off+l>(uint32_t)n) break;
  if(!memcmp(d+off,"PCOB",4)||!memcmp(d+off,"PCO2",4)){ if(s<0) s=off; e=off+l; } off+=l; } *start=s; return s<0?0:e-s; }
/* the hot-cue cue tag (its header + entries) of a file: PCOB type 1 in a .DAT, PCO2 type 1 in a .EXT (the .EXT's PCOBs are empty);
 * pointer and *len, or NULL. Used by the stick-7 order check: the hot cues of an unchanged deck come back byte for byte, in order */
static const uint8_t* hot_tag(const uint8_t*d,long n,int is_ext,long*len){ uint32_t off=abe32(d+4); const char*want=is_ext?"PCO2":"PCOB";
  while(off+12<=(uint32_t)n){ uint32_t l=abe32(d+off+8); if(l<12||off+l>(uint32_t)n) break;
    if(!memcmp(d+off,want,4)&&abe32(d+off+0x0c)==1){ *len=(long)l; return d+off; } off+=l; } return 0; }
static void load_pair(const char*dat,const char*ext,mdj_cues_t*C,mdj_grid_t*g){ long n; uint8_t*d; memset(C,0,sizeof *C); if(g){ g->b=0; g->n=0; }
  if((d=slurp(ext,&n))){ mdj_cues_load(C,d,n); free(d); } if((d=slurp(dat,&n))){ if(g) mdj_grid_load(g,d,n,44100); mdj_cues_load(C,d,n); free(d); } }
static int find_entry(const mdj_cues_t*C,uint8_t hot,uint8_t type,uint32_t t,uint32_t l){
  for(int i=0;i<C->n;i++){ const mdj_cue_t*c=&C->c[i]; if(c->hot==hot&&c->type==type&&c->time_ms==t&&c->loop_ms==l) return i; } return -1; }
/* the first PCP2 entry of the PCO2 tag of type type_hot, or NULL */
static const uint8_t* first_pcp2(const uint8_t*d,long n,uint32_t type_hot){ uint32_t off=abe32(d+4);
  while(off+12<=(uint32_t)n){ uint32_t h=abe32(d+off+4),l=abe32(d+off+8); if(l<12||off+l>(uint32_t)n) break;
    if(!memcmp(d+off,"PCO2",4)&&abe32(d+off+0x0c)==type_hot&&cbe16(d+off+0x10)>0&&h+0x2c<=l) return d+off+h; off+=l; }
  return 0; }
/* the hot cues of `orig` and `nmem` memory cues every 2 s from `t0` ms (at most MDJ_CUES_MAX entries) */
static void memcue_list(mdj_cues_t*C,const mdj_cues_t*orig,int nmem,uint32_t t0){ memset(C,0,sizeof *C);
  for(int i=0;i<orig->n&&C->n<MDJ_CUES_MAX;i++) if(orig->c[i].hot) C->c[C->n++]=orig->c[i];
  for(int i=0;i<nmem&&C->n<MDJ_CUES_MAX;i++){ mdj_cue_t*c=&C->c[C->n++]; memset(c,0,sizeof *c); c->type=1; c->time_ms=t0+2000*(uint32_t)i; } }
/* a minimal ANLZ file in f: PMAI (28 B) and one cue tag (PCOB: a 24-byte header; PCO2: 20; hl: another length) of type `type`
 * and count cnt, its entries the n bytes at e. Returns the file's length. */
static long one_tag(uint8_t*f,const char*tag,uint32_t type,uint32_t cnt,const uint8_t*e,uint32_t n,uint32_t hl){
  int ob=!memcmp(tag,"PCOB",4); if(!hl) hl=ob?24:20; memset(f,0,0x1c+hl+n); memcpy(f,"PMAI",4); awbe32(f+4,0x1c);
  uint8_t*t=f+0x1c; memcpy(t,tag,4); awbe32(t+4,hl); awbe32(t+8,hl+n); awbe32(t+0x0c,type);
  if(ob){ if(hl>=0x14) awbe16(t+0x12,(uint16_t)cnt); if(hl>=0x18) awbe32(t+0x14,0xffffffffu); } else if(hl>=0x12) awbe16(t+0x10,(uint16_t)cnt);
  memcpy(t+hl,e,n); long len=0x1c+hl+n; awbe32(f+8,(uint32_t)len); return len; }
/* the reader's odd count for the file f; *lost_odd: mdj_deck_cues_lost's part that is not a limit, *lost: its total */
static int odd_of(const uint8_t*f,long n,int*lost,int*lost_odd){ mdj_cues_t C; memset(&C,0,sizeof C); mdj_cues_load(&C,f,n); *lost=mdj_deck_cues_lost(&C,lost_odd); return C.odd; }
/* how many entries of B equal the entry c (every field the files carry) */
static int count_eq(const mdj_cues_t*B,const mdj_cue_t*c){ int k=0; for(int i=0;i<B->n;i++) k+=cue_eq(&B->c[i],c); return k; }
/* write the n bytes at b to p, then load p into S as it stands, with no defaults first: the player loads every stick's settings
 * into one struct (mdj_player.c), so two calls are two sticks in one power-on, or one stick edited on a PC (the seventh review's stick-3) */
static int load_buf(mdj_settings_t*S,const char*p,const char*b,long n){ return write_file(p,(const uint8_t*)b,n)==0?mdj_settings_load(S,p):-9; }
static int load_txt(mdj_settings_t*S,const char*p,const char*t){ return load_buf(S,p,t,(long)strlen(t)); }
/* a test line's text up to its first '\n', a byte outside printable ASCII as \xNN (the gate greps this output); one use per printf */
static const char* esc_line(const char*s){ static char o[256]; size_t k=0; for(;*s&&*s!='\n'&&k+5<sizeof o;s++){ unsigned char c=(unsigned char)*s;
    if(c>=0x20&&c<0x7f) o[k++]=(char)c; else k+=(size_t)snprintf(o+k,sizeof o-k,"\\x%02x",c); } o[k]=0; return o; }
/* the same for a whole test file's text, each '\n' as \n (a case of more than one line); one use per printf */
static const char* esc_text(const char*s){ static char o[320]; size_t k=0; for(;*s&&k+5<sizeof o;s++){ unsigned char c=(unsigned char)*s;
    if(c=='\n'){ o[k++]='\\'; o[k++]='n'; } else if(c>=0x20&&c<0x7f) o[k++]=(char)c; else k+=(size_t)snprintf(o+k,sizeof o-k,"\\x%02x",c); } o[k]=0; return o; }
/* load_buf in a child whose stderr (the player's log) is captured in slog; the struct and the load's result come back through a
 * pipe. A load that does not return (a crash, a sanitizer report) has its log printed on the test's stderr and the test stops, as
 * ladder_test's run_logged does, so that nothing it says is lost to the capture */
static char slog[16384];
static int load_logged(mdj_settings_t*S,const char*p,const char*b,long n){
  char lp[720]; snprintf(lp,sizeof lp,"%s.log",p); if(write_file(p,(const uint8_t*)b,n)!=0) return -9;
  struct { mdj_settings_t s; int r; } x; memset(&x,0,sizeof x); int pf[2]; if(pipe(pf)!=0){ perror("pipe"); exit(99); }
  fflush(stdout); fflush(stderr); pid_t pid=fork(); if(pid<0){ perror("fork"); exit(99); }
  if(pid==0){ close(pf[0]); int fd=open(lp,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd>=0){ dup2(fd,2); close(fd); }
    x.s=*S; x.r=mdj_settings_load(&x.s,p); fflush(stderr); _exit(write(pf[1],&x,sizeof x)==(ssize_t)sizeof x?0:97); }
  close(pf[1]); ssize_t got=read(pf[0],&x,sizeof x); close(pf[0]); int st=0; waitpid(pid,&st,0);
  FILE*f=fopen(lp,"r"); size_t gl=f?fread(slog,1,sizeof slog-1,f):0; if(f) fclose(f); slog[gl]=0; unlink(lp);
  if(got!=(ssize_t)sizeof x||!WIFEXITED(st)||WEXITSTATUS(st)!=0){
    fprintf(stderr,"cues_test: mdj_settings_load did not return (wait status 0x%x); its log:\n%s\n",(unsigned)st,slog); exit(98); }
  *S=x.s; return x.r; }
/* in the captured log: how often s occurs (s ending in '\n': the lines that end so), and its lines */
static int slog_count(const char*s){ int k=0; for(const char*c=slog;(c=strstr(c,s));c++) k++; return k; }
static int slog_lines(void){ int k=0; for(const char*c=slog;*c;c++) k+=*c=='\n'; return k; }

int main(int argc,char**argv){
  /* cues_test --overcap DAT EXT: rewrite the pair in place with its hot cues and 40 memory cues — a track the player must not
   * write back (the deck holds 32): verify.sh's sim leg (Addendum 58) */
  if(argc==4&&!strcmp(argv[1],"--overcap")){ mdj_cues_t O,C; load_pair(argv[2],argv[3],&O,0); memcue_list(&C,&O,40,5000); int bad=0;
    for(int k=0;k<2;k++){ long n=0,on=0; uint8_t*d=slurp(argv[2+k],&n); uint8_t*o=d?mdj_anlz_rewrite_cues(d,n,&C,k,&on):0; if(!o||write_file(argv[2+k],o,on)) bad=1; free(o); free(d); }
    printf("%s: %d entries, 40 of them memory cues\n",bad?"FAILED":"written",C.n); return bad; }
  /* cues_test --notwhole FILE: make the file's last tag run past its end, in place — an ANLZ file whose tags do not tile it, which
   * the player must not write back, and whose edits it says FILE DAMAGED for: verify.sh's sim leg (Addendum 58 review F15) */
  if(argc==3&&!strcmp(argv[1],"--notwhole")){ long n=0; uint8_t*x=slurp(argv[2],&n); uint32_t off=x?abe32(x+4):0, last=0;
    while(x&&off+12<=(uint32_t)n){ uint32_t l=abe32(x+off+8); if(l<12||off+l>(uint32_t)n) break; last=off; off+=l; }
    int bad=!x||!last; if(!bad){ awbe32(x+last+8,0x7fffffffu); bad=mdj_anlz_whole(x,n)||write_file(argv[2],x,n)!=0; }
    free(x); printf("%s\n",bad?"FAILED":"damaged: its last tag runs past the file"); return bad; }
  if(argc<4||(argc-2)%2){ fprintf(stderr,"usage: cues_test OUTDIR DAT EXT [DAT EXT ...] | --overcap DAT EXT | --notwhole FILE\n"); return 2; }
  const char*outdir=argv[1]; int pairs=(argc-2)/2;

  for(int p=0;p<pairs;p++){ const char*dat=argv[2+p*2],*ext=argv[3+p*2]; printf("[%d] idempotent rewrite of %s\n",p+1,dat);
    mdj_cues_t C; load_pair(dat,ext,&C,0); CHECK(C.n>0,"loaded %d cues",C.n);
    for(int k=0;k<2;k++){ const char*path=k?ext:dat; long n; uint8_t*d=slurp(path,&n); if(!d){ CHECK(0,"read %s",path); continue; }
      long on=0; uint8_t*o=mdj_anlz_rewrite_cues(d,n,&C,k,&on); CHECK(o!=0,"rewrite %s -> %ld bytes (was %ld)",k?"EXT":"DAT",on,n);
      if(!o){ free(d); continue; }
      /* same cue list back */
      mdj_cues_t R; memset(&R,0,sizeof R); mdj_cues_load(&R,o,on);
      mdj_cues_t Rorig; memset(&Rorig,0,sizeof Rorig); mdj_cues_load(&Rorig,d,n);
      CHECK(cues_eq(&R,&Rorig),"re-parsed list of the rewritten %s equals the original file's list (%d cues)",k?"EXT":"DAT",R.n);
      /* everything outside the cue run byte-identical; the run itself identical for rekordbox-6-written files */
      long s0,s1; long l0=cue_run(d,n,&s0), l1=cue_run(o,on,&s1);
      CHECK(s0==s1&&on-l1==n-l0&&!memcmp(d,o,s0)&&!memcmp(d+s0+l0,o+s1+l1,n-s0-l0),"all other tags byte-identical, cue run at the same place (0x%lx)",s0);
      /* the run itself byte-identical too: an entry written back unchanged keeps its PCPT tail (cue and loop end in 1/75 s
       * frames and MP3 byte offsets, which rekordbox writes for a VBR file: track B's), and was zeroed before Addendum 58 */
      int same=l0==l1&&!memcmp(d+s0,o+s1,l0); long at=-1; if(!same) for(long i=0;i<(l0<l1?l0:l1);i++) if(d[s0+i]!=o[s1+i]){ at=i; break; }
      CHECK(same,"cue run byte-identical (%ld bytes; the first difference at %ld of the run, lengths %ld/%ld)",l0,at,l0,l1);
      char op[600]; snprintf(op,sizeof op,"%s/rewrite%d.%s",outdir,p+1,k?"EXT":"DAT"); write_file(op,o,on);
      free(o); free(d); }
  }

  printf("[%d] deck: hot loop store, MEMORY/DELETE, merge-export keeps rekordbox metadata\n",pairs+1);
  { const char*dat=argv[2],*ext=argv[3]; mdj_cues_t C; mdj_grid_t g; load_pair(dat,ext,&C,&g);
    /* synthetic extras in the loaded list: a memory cue with a comment and a free memory loop */
    mdj_cue_t*m=&C.c[C.n++]; memset(m,0,sizeof *m); m->hot=0; m->type=1; m->time_ms=60000; snprintf(m->comment,sizeof m->comment,"Drop \xc3\xa9t\xc3\xa9");   /* "Drop été" */
    m=&C.c[C.n++]; memset(m,0,sizeof *m); m->hot=0; m->type=2; m->time_ms=90000; m->loop_ms=90777; m->loop_beats=0; m->loop_den=0;
    uint32_t F=44100*400; mdj_deck_t*d=calloc(1,sizeof *d); mdj_deck_init(d,NULL,F,44100,g); mdj_deck_load_cues(d,&C);
    int nhot=0; for(int i=0;i<MDJ_HOTCUES;i++) nhot+=d->hot[i]!=MDJ_NOCUE; CHECK(nhot>=1&&d->mem_n==2,"deck loaded: %d hot cues, %d memory points",nhot,d->mem_n);
    uint32_t gen0=d->cue_gen;
    /* unchanged export == original list (hot cues first, A..H, then memory sorted by time) */
    mdj_cues_t E; mdj_deck_export_cues(d,&C,&E); int keep=1; for(int i=0;i<E.n;i++){ int j=mdj_cues_find(&C,E.c[i].hot,E.c[i].time_ms); if(j<0||!cue_eq(&E.c[i],&C.c[j])) keep=0; }
    CHECK(E.n==C.n&&keep,"export without changes reproduces every loaded entry (%d), colours/codes/comment intact",E.n);
    /* MEMORY with a cue point set */
    d->quantize=0; mdj_deck_seek(d,44100*30); mdj_cue_press(d); mdj_cue_release(d); int k=mdj_mem_store(d);
    CHECK(k>=0&&d->mem_n==3&&d->mem_in[0]==44100*30,"MEMORY stores the cue point as memory cue (sorted first): idx %d",k);
    /* MEMORY during an active 8-beat loop stores the loop */
    d->quantize=1; mdj_deck_seek(d,44100*120); d->clk.playing=1; mdj_auto_loop(d,8); k=mdj_mem_store(d); CHECK(k>=0&&d->mem_n==4&&d->mem_out[k]!=MDJ_NOCUE,"MEMORY in a loop stores a memory loop");
    /* an empty hot pad pressed during the loop stores a hot LOOP (orange) */
    int slot=-1; for(int i=0;i<MDJ_HOTCUES;i++) if(d->hot[i]==MDJ_NOCUE){ slot=i; break; }
    mdj_hot_press(d,slot,0); CHECK(d->hot[slot]==d->loop_in&&d->hot_out[slot]==d->loop_out&&d->hot_rgb[slot][0]==0xff&&d->hot_rgb[slot][1]==0x8c,"hot %c stored as hot loop with the loop colour",'A'+slot);
    mdj_loop_exit(d); d->clk.playing=0;
    /* DELETE nearest memory point: seek near the 30 s cue */
    mdj_deck_seek(d,44100*30+2000); k=mdj_mem_delete(d); CHECK(k==0&&d->mem_n==3,"DELETE removes the memory cue within a beat of the position (idx %d)",k);
    mdj_deck_seek(d,44100*200); k=mdj_mem_delete(d); CHECK(k<0&&d->mem_n==3,"DELETE with nothing nearby does nothing");
    CHECK(d->cue_gen==gen0+4,"cue generation counted 4 changes (%u)",d->cue_gen-gen0);
    /* export + rewrite both files + reload + compare decks */
    mdj_deck_export_cues(d,&C,&E);
    const mdj_cue_t*cm=0; for(int i=0;i<E.n;i++) if(!E.c[i].hot&&E.c[i].time_ms==60000) cm=&E.c[i];
    CHECK(cm&&!strcmp(cm->comment,"Drop \xc3\xa9t\xc3\xa9"),"the commented memory cue kept its comment through the deck");
    const mdj_cue_t*hl=0; for(int i=0;i<E.n;i++) if(E.c[i].hot==slot+1) hl=&E.c[i];
    CHECK(hl&&hl->type==2&&hl->loop_beats==8&&hl->loop_den==1&&hl->color_code==MDJ_CCODE_LOOP&&hl->r==0xff,"new hot loop exported as 8/1 beats, orange, code 0x24");
    const mdj_cue_t*ml=0; for(int i=0;i<E.n;i++) if(!E.c[i].hot&&E.c[i].type==2&&E.c[i].time_ms==90000) ml=&E.c[i];
    CHECK(ml&&ml->loop_beats==0&&ml->loop_den==0,"untouched free loop keeps 0/0");
    char dp[600],ep[600]; snprintf(dp,sizeof dp,"%s/deck.DAT",outdir); snprintf(ep,sizeof ep,"%s/deck.EXT",outdir);
    long n; uint8_t*b; b=slurp(dat,&n); write_file(dp,b,n); free(b); b=slurp(ext,&n); write_file(ep,b,n); free(b);
    CHECK(mdj_anlz_save_cues(dp,&E,0)==0&&mdj_anlz_save_cues(ep,&E,1)==0,"saved both files atomically");
    mdj_cues_t R; mdj_grid_t g2; load_pair(dp,ep,&R,&g2); CHECK(cues_eq(&R,&E),"reloaded list == exported list (%d entries)",R.n);
    mdj_deck_t*d2=calloc(1,sizeof *d2); mdj_deck_init(d2,NULL,F,44100,g2); mdj_deck_load_cues(d2,&R);
    /* the files hold milliseconds (44.1 frames), so frame positions round-trip to within 1 ms */
    #define NEAR(a,b) ((a)==(b)||((a)!=MDJ_NOCUE&&(b)!=MDJ_NOCUE&&((a)>(b)?(a)-(b):(b)-(a))<=45))
    int same=d2->mem_n==d->mem_n; for(int i=0;i<MDJ_HOTCUES;i++) same=same&&NEAR(d2->hot[i],d->hot[i])&&NEAR(d2->hot_out[i],d->hot_out[i])&&!memcmp(d2->hot_rgb[i],d->hot_rgb[i],3);
    for(int i=0;i<d->mem_n&&same;i++) same=NEAR(d2->mem_in[i],d->mem_in[i])&&NEAR(d2->mem_out[i],d->mem_out[i]);
    CHECK(same,"a fresh deck loaded from the saved files has the same hot cues/loops/colours and memory points (within 1 ms)");
    /* second save is a no-op byte-wise (stable) */
    long n1,n2; uint8_t*f1=slurp(dp,&n1); mdj_anlz_save_cues(dp,&R,0); uint8_t*f2=slurp(dp,&n2); CHECK(n1==n2&&!memcmp(f1,f2,n1),"saving the reloaded list again is byte-stable"); free(f1); free(f2);
    mdj_deck_free(d); mdj_deck_free(d2); free(d); free(d2); free(g.b); free(g2.b); }

  printf("[%d] robustness: truncated / garbage input\n",pairs+2);
  { mdj_cues_t C; memset(&C,0,sizeof C); long on=0; uint8_t junk[64]; memset(junk,0x41,sizeof junk);
    CHECK(mdj_anlz_rewrite_cues(junk,sizeof junk,&C,0,&on)==0,"non-PMAI buffer rejected");
    long n; uint8_t*d=slurp(argv[2],&n); if(d){ int bad=0; for(long cut=16;cut<n;cut+=97){ uint8_t*o=mdj_anlz_rewrite_cues(d,cut,&C,0,&on); if(o){ mdj_cues_t R; memset(&R,0,sizeof R); mdj_cues_load(&R,o,on); free(o); } }
      CHECK(!bad,"truncated inputs never crash and produce parseable output"); free(d); } }
  printf("[%d] ACTIVE LOOP flag (Addendum 53): PCPT status 4 survives a rewrite and parses as active, whichever file comes first\n",pairs+3);
  { mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c=&C.c[C.n++]; c->hot=0; c->type=2; c->status=4; c->time_ms=10000; c->loop_ms=12000; c->loop_beats=4; c->loop_den=1; snprintf(c->comment,sizeof c->comment,"DROP");
    c=&C.c[C.n++]; c->hot=1; c->type=1; c->time_ms=5000; c->has_rgb=1; c->r=0x1a; c->g=0xff; c->color_code=0x16;
    long n=0,on=0,on2=0; uint8_t*d=slurp(argv[2],&n); uint8_t*o=d?mdj_anlz_rewrite_cues(d,n,&C,0,&on):0; mdj_cues_t R; memset(&R,0,sizeof R); if(o) mdj_cues_load(&R,o,on);
    int i=mdj_cues_find(&R,0,10000); CHECK(o&&i>=0&&R.c[i].status==4&&mdj_cue_active(&R.c[i])&&R.c[i].type==2,"DAT rewrite: the memory loop comes back with status 4 (active)");
    int j=mdj_cues_find(&R,1,0); CHECK(j>=0&&R.c[j].status==0&&!mdj_cue_active(&R.c[j]),"the hot cue stays status 0");
    long ne=0; uint8_t*e=slurp(argv[3],&ne); uint8_t*o2=e?mdj_anlz_rewrite_cues(e,ne,&C,1,&on2):0; mdj_cues_t R2; memset(&R2,0,sizeof R2); if(o2) mdj_cues_load(&R2,o2,on2); if(o) mdj_cues_load(&R2,o,on);
    int k=mdj_cues_find(&R2,0,10000); CHECK(o2&&k>=0&&mdj_cue_active(&R2.c[k])&&!strcmp(R2.c[k].comment,"DROP"),"EXT (PCO2 carries no status) loaded first, then the DAT: active and named");
    mdj_cues_t R3; memset(&R3,0,sizeof R3); if(o) mdj_cues_load(&R3,o,on); if(o2) mdj_cues_load(&R3,o2,on2);
    int m=mdj_cues_find(&R3,0,10000); CHECK(m>=0&&mdj_cue_active(&R3.c[m])&&!strcmp(R3.c[m].comment,"DROP"),"DAT first, then the EXT override: still active and named");
    free(d); free(o); free(e); free(o2); }

  printf("[%d] a memory cue and a memory loop at one position (Addendum 58): two entries, through both files, both load orders and the deck\n",pairs+4);
  { mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c=&C.c[C.n++]; c->hot=0; c->type=1; c->time_ms=60000; c->color_id=3; snprintf(c->comment,sizeof c->comment,"Intro");
    c=&C.c[C.n++]; c->hot=0; c->type=2; c->time_ms=60000; c->loop_ms=64000; c->loop_beats=8; c->loop_den=1; snprintf(c->comment,sizeof c->comment,"DROP");
    c=&C.c[C.n++]; c->hot=1; c->type=1; c->time_ms=30000; c->has_rgb=1; c->r=0x1a; c->g=0xff; c->color_code=0x16;
    long dn=0,en=0,od=0,oe=0; uint8_t*d=slurp(argv[2],&dn),*e=slurp(argv[3],&en); uint8_t*o1=d?mdj_anlz_rewrite_cues(d,dn,&C,0,&od):0,*o2=e?mdj_anlz_rewrite_cues(e,en,&C,1,&oe):0;
    mdj_cues_t R1,R2; memset(&R1,0,sizeof R1); memset(&R2,0,sizeof R2);
    if(o1) mdj_cues_load(&R1,o1,od); if(o2) mdj_cues_load(&R1,o2,oe);                       /* DAT then EXT, as the player loads */
    if(o2) mdj_cues_load(&R2,o2,oe); if(o1) mdj_cues_load(&R2,o1,od);                       /* EXT then DAT */
    int ok=1; for(int r=0;r<2;r++){ const mdj_cues_t*R=r?&R2:&R1; int i=find_entry(R,0,1,60000,0), j=find_entry(R,0,2,60000,64000);
      ok=ok&&R->n==3&&R->lost==0&&i>=0&&j>=0&&!strcmp(R->c[i].comment,"Intro")&&R->c[i].color_id==3&&!strcmp(R->c[j].comment,"DROP")&&R->c[j].loop_beats==8; }
    CHECK(o1&&o2&&ok,"written and read back both ways: the cue 'Intro' and the 8-beat loop 'DROP' at 60 s are two entries (%d and %d read; one read, the loop replaced the cue)",R1.n,R2.n);
    /* the two files listing them in different orders, the loop ACTIVE (status 4, which only PCOB carries): each still pairs
     * with its own twin and the loop keeps the flag (paired by time, the loop took the cue's status) */
    { mdj_cues_t A=C, B; A.c[1].status=4; memset(&B,0,sizeof B); B.c[0]=A.c[1]; B.c[1]=A.c[0]; B.c[2]=A.c[2]; B.n=3;
      long oa=0,ob=0; uint8_t*pa=d?mdj_anlz_rewrite_cues(d,dn,&A,0,&oa):0,*pb=e?mdj_anlz_rewrite_cues(e,en,&B,1,&ob):0;
      mdj_cues_t R3; memset(&R3,0,sizeof R3); if(pa) mdj_cues_load(&R3,pa,oa); if(pb) mdj_cues_load(&R3,pb,ob);
      int i=find_entry(&R3,0,1,60000,0), j=find_entry(&R3,0,2,60000,64000);
      CHECK(pa&&pb&&R3.n==3&&i>=0&&j>=0&&mdj_cue_active(&R3.c[j])&&!strcmp(R3.c[j].comment,"DROP")&&R3.c[i].status==0&&!strcmp(R3.c[i].comment,"Intro"),"the EXT listing the loop first: the active loop 'DROP' stays active, the cue 'Intro' stays a plain cue");
      free(pa); free(pb); }
    /* two memory cues at one position (two comments): each entry of a tag pairs once, so both stay */
    { mdj_cues_t A; memset(&A,0,sizeof A); for(int k=0;k<2;k++){ mdj_cue_t*m=&A.c[A.n++]; m->type=1; m->time_ms=90000; snprintf(m->comment,sizeof m->comment,"Take %d",k+1); }
      long oa=0,ob=0; uint8_t*pa=d?mdj_anlz_rewrite_cues(d,dn,&A,0,&oa):0,*pb=e?mdj_anlz_rewrite_cues(e,en,&A,1,&ob):0;
      mdj_cues_t R4; memset(&R4,0,sizeof R4); if(pa) mdj_cues_load(&R4,pa,oa); if(pb) mdj_cues_load(&R4,pb,ob);
      CHECK(pa&&pb&&R4.n==2&&!strcmp(R4.c[0].comment,"Take 1")&&!strcmp(R4.c[1].comment,"Take 2"),"two memory cues at 90 s ('Take 1', 'Take 2'): two entries, each with its comment (%d read)",R4.n);
      free(pa); free(pb); }
    mdj_cues_t G; mdj_grid_t g; load_pair(argv[2],argv[3],&G,&g); mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,44100*400,44100,g); mdj_deck_load_cues(dk,&R1);
    mdj_cues_t E; mdj_deck_export_cues(dk,&R1,&E); int i=find_entry(&E,0,1,60000,0), j=find_entry(&E,0,2,60000,64000);
    CHECK(dk->mem_n==2&&E.n==3&&i>=0&&j>=0&&!strcmp(E.c[i].comment,"Intro")&&!strcmp(E.c[j].comment,"DROP"),"the deck holds both (%d memory points) and exports both as they were",dk->mem_n);
    mdj_deck_free(dk); free(dk); free(g.b); free(d); free(e); free(o1); free(o2); }

  printf("[%d] a list the player cannot hold whole is not written back (Addendum 58): what a write-back would delete is counted\n",pairs+5);
  { mdj_cues_t O,C,R; load_pair(argv[2],argv[3],&O,0); int h=0; for(int i=0;i<O.n;i++) h+=O.c[i].hot!=0;
    CHECK(O.n>0&&O.lost==0&&mdj_deck_cues_lost(&O,0)==0,"rekordbox's own list (%d entries): nothing left out",O.n);
    memcue_list(&C,&O,40,5000); long dn=0,en=0,od=0,oe=0; uint8_t*d=slurp(argv[2],&dn),*e=slurp(argv[3],&en); uint8_t*o1=d?mdj_anlz_rewrite_cues(d,dn,&C,0,&od):0,*o2=e?mdj_anlz_rewrite_cues(e,en,&C,1,&oe):0;
    memset(&R,0,sizeof R); if(o1) mdj_cues_load(&R,o1,od); if(o2) mdj_cues_load(&R,o2,oe);
    CHECK(o1&&o2&&R.n==C.n&&R.lost==0&&mdj_deck_cues_lost(&R,0)==8,"40 memory cues read back whole (%d entries), the 8 past the deck's 32 left out: %d",R.n,mdj_deck_cues_lost(&R,0));
    /* more than the list holds: 40 memory cues in the DAT and 40 others in the EXT */
    mdj_cues_t C2; memcue_list(&C2,&O,40,6000); free(o2); oe=0; o2=e?mdj_anlz_rewrite_cues(e,en,&C2,1,&oe):0;
    memset(&R,0,sizeof R); if(o1) mdj_cues_load(&R,o1,od); if(o2) mdj_cues_load(&R,o2,oe);
    CHECK(o2&&R.n==MDJ_CUES_MAX&&R.lost==80+h-MDJ_CUES_MAX,"80 different memory cues across the two files: %d kept, %d counted as left out",R.n,R.lost);
    /* a comment past the reader's buffer: a crafted EXT whose one PCP2 carries 120 characters */
    { static uint8_t f[0x1c+20+0x2c+242+4]; memset(f,0,sizeof f); uint32_t el=0x2c+242+4;
      memcpy(f,"PMAI",4); awbe32(f+4,0x1c); awbe32(f+8,(uint32_t)sizeof f); uint8_t*t=f+0x1c; memcpy(t,"PCO2",4); awbe32(t+4,20); awbe32(t+8,20+el); awbe16(t+0x10,1);
      uint8_t*x=t+20; memcpy(x,"PCP2",4); awbe32(x+4,16); awbe32(x+8,el); x[0x10]=1; awbe32(x+0x14,1000); awbe32(x+0x18,0xffffffffu); awbe32(x+0x28,242);
      for(int i=0;i<120;i++) awbe16(x+0x2c+2*i,'A');                                          /* then rekordbox's 00 00 */
      mdj_cues_t L; memset(&L,0,sizeof L); mdj_cues_load(&L,f,(long)sizeof f);
      CHECK(L.n==1&&L.lost==1&&strlen(L.c[0].comment)<120&&mdj_deck_cues_lost(&L,0)==1,"a 120-character comment (the buffer keeps %d): counted as left out",(int)strlen(L.c[0].comment)); }
    /* a file whose tags do not tile it: the copy used to stop at the bad tag and drop it */
    { long n=0; uint8_t*x=slurp(argv[3],&n); uint32_t off=x?abe32(x+4):0, last=0; while(x&&off+12<=(uint32_t)n){ uint32_t l=abe32(x+off+8); if(l<12||off+l>(uint32_t)n) break; last=off; off+=l; }
      char p[600]; snprintf(p,sizeof p,"%s/notwhole.EXT",outdir); int wrote=0; if(x&&last){ awbe32(x+last+8,0x7fffffffu); wrote=write_file(p,x,n)==0; }
      long on=0; uint8_t*o=x?mdj_anlz_rewrite_cues(x,n,&O,1,&on):0; int sv=wrote?mdj_anlz_save_cues(p,&O,1):0; long n2=0; uint8_t*y=slurp(p,&n2);
      CHECK(wrote&&!mdj_anlz_whole(x,n)&&!o&&sv==-1&&y&&n2==n&&!memcmp(x,y,(size_t)n),"an EXT whose last tag's length runs past the file: not rewritable, the save refused, the file untouched");
      free(o); free(x); free(y); }
    free(d); free(e); free(o1); free(o2); }

  printf("[%d] comments keep rekordbox's trailing NUL (Addendum 58)\n",pairs+6);
  { mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c=&C.c[C.n++]; c->hot=0; c->type=1; c->time_ms=20000; snprintf(c->comment,sizeof c->comment,"Vocal");
    c=&C.c[C.n++]; c->hot=1; c->type=1; c->time_ms=10000; c->has_rgb=1; c->r=0x1a; c->g=0xff; c->color_code=0x16;
    long en=0,oe=0; uint8_t*e=slurp(argv[3],&en); uint8_t*o=e?mdj_anlz_rewrite_cues(e,en,&C,1,&oe):0; const uint8_t*m=o?first_pcp2(o,oe,0):0,*hc=o?first_pcp2(o,oe,1):0;
    CHECK(m&&abe32(m+0x28)==12&&abe32(m+8)==88+12&&cbe16(m+0x2c+8)=='l'&&m[0x2c+10]==0&&m[0x2c+11]==0,"'Vocal' in its PCP2: len_comment 12 (five characters and 00 00), the entry 100 bytes");
    CHECK(hc&&abe32(hc+0x28)==0&&abe32(hc+8)==88,"no comment: len_comment 0, the entry 88 bytes");
    mdj_cues_t R; memset(&R,0,sizeof R); if(o) mdj_cues_load(&R,o,oe); int i=find_entry(&R,0,1,20000,0);
    CHECK(i>=0&&!strcmp(R.c[i].comment,"Vocal")&&R.lost==0,"read back: 'Vocal'");
    free(e); free(o); }

  printf("[%d] a write-back goes only into the file the track was loaded from (Addendum 58: a stick swapped meanwhile)\n",pairs+7);
  { char p[600]; snprintf(p,sizeof p,"%s/fp.DAT",outdir); long n=0; uint8_t*d=slurp(argv[2],&n); int w0=d&&write_file(p,d,n)==0; uint64_t fp=d?mdj_anlz_fp(d,n):0;
    mdj_cues_t O; load_pair(argv[2],argv[3],&O,0);
    mdj_cues_t X; memset(&X,0,sizeof X); X.c[0].type=1; X.c[0].time_ms=1000; X.n=1;          /* the other stick's file at the same path: other cues */
    long on=0; uint8_t*other=d?mdj_anlz_rewrite_cues(d,n,&X,0,&on):0; int w1=other&&write_file(p,other,on)==0;
    uint8_t*b=0; long bn=0; int r=mdj_anlz_read_for_write(p,fp,0,&b,&bn); long n2=0; uint8_t*y=slurp(p,&n2);
    CHECK(w0&&w1&&r==-2&&!b&&y&&n2==on&&!memcmp(y,other,(size_t)on),"another file at the path: refused (%d), left as it is",r); free(y);
    w0=write_file(p,d,n)==0; r=mdj_anlz_read_for_write(p,fp,0,&b,&bn); int wr=r==0?mdj_anlz_write_cues(p,b,bn,&O,0,0,&fp):r; free(b);
    y=slurp(p,&n2); int follows=y&&fp==mdj_anlz_fp(y,n2); free(y); uint8_t*b2=0; long bn2=0; int r2=mdj_anlz_read_for_write(p,fp,0,&b2,&bn2); free(b2);
    CHECK(w0&&r==0&&wr==0&&follows&&r2==0,"the file as loaded: read, written, the written file's fingerprint taken, and that file accepted next time");
    free(d); free(other); }

  printf("[%d] the temp file in the player's own folder (Addendum 58): a cut write leaves nothing beside rekordbox's files\n",pairs+8);
  { char sd[600],md[620],ad[620],p[640],tp[660],st[640]; struct stat sb; snprintf(sd,sizeof sd,"%s/tmpstick",outdir); snprintf(md,sizeof md,"%s/MDJ",sd); snprintf(ad,sizeof ad,"%s/PIONEER",sd);
    mkdir(sd,0755); mkdir(md,0755); mkdir(ad,0755); snprintf(p,sizeof p,"%s/ANLZ0000.DAT",ad); snprintf(tp,sizeof tp,"%s.tmp",p); snprintf(st,sizeof st,"%s/mdj_cues_dat.tmp",md); rmdir(st);
    long n=0; uint8_t*d=slurp(argv[2],&n); int w0=d&&write_file(p,d,n)==0; uint8_t junk[100]; memset(junk,0x5a,sizeof junk); int w1=write_file(st,junk,sizeof junk)==0;   /* a stale one, as a power cut leaves it */
    mdj_cues_t O; load_pair(argv[2],argv[3],&O,0); uint8_t*b=0; long bn=0; int r=mdj_anlz_read_for_write(p,0,0,&b,&bn); int wr=r==0?mdj_anlz_write_cues(p,b,bn,&O,0,md,0):r; free(b);
    long n2=0; uint8_t*y=slurp(p,&n2);
    CHECK(w0&&w1&&wr==0&&stat(st,&sb)!=0&&stat(tp,&sb)!=0&&y&&n2==n&&!memcmp(y,d,(size_t)n),"written through MDJ/mdj_cues_dat.tmp (the stale one taken over), nothing left beside ANLZ0000.DAT, the file rekordbox's bytes again");
    mkdir(st,0755); r=mdj_anlz_read_for_write(p,0,0,&b,&bn); mdj_cues_t X; memset(&X,0,sizeof X); X.c[0].type=1; X.c[0].time_ms=1000; X.n=1;
    wr=r==0?mdj_anlz_write_cues(p,b,bn,&X,0,md,0):r; free(b); long n3=0; uint8_t*z=slurp(p,&n3);
    CHECK(wr==-1&&z&&n3==n2&&!memcmp(z,y,(size_t)n2)&&stat(tp,&sb)!=0,"no temp file to be had (a directory in its place): the write fails, the file left as it was");
    rmdir(st); free(d); free(y); free(z); }
  printf("[%d] the order of a replace on the stick (Addendum 58 review findings F2, F3): the old file held across the rename, the temp's folder fsync'd, then the renamed file (its new entry), then the old file let go; the pair's two temp files written before either is renamed\n",pairs+9);
  char osd[600],omd[620],oad[620],odp[660],oep[660],otd[700],ote[700]; snprintf(osd,sizeof osd,"%s/orderstick",outdir); snprintf(omd,sizeof omd,"%s/MDJ",osd); snprintf(oad,sizeof oad,"%s/PIONEER",osd);
  mkdir(osd,0755); mkdir(omd,0755); mkdir(oad,0755); snprintf(odp,sizeof odp,"%s/ANLZ0000.DAT",oad); snprintf(oep,sizeof oep,"%s/ANLZ0000.EXT",oad);
  snprintf(otd,sizeof otd,"%s/mdj_cues_dat.tmp",omd); snprintf(ote,sizeof ote,"%s/mdj_cues_ext.tmp",omd); rmdir(otd); rmdir(ote);
  long odn=0,oen=0; uint8_t*od0=slurp(argv[2],&odn),*oe0=slurp(argv[3],&oen); mdj_cues_t OL; load_pair(argv[2],argv[3],&OL,0);
  { int w=od0&&oe0&&write_file(odp,od0,odn)==0&&write_file(oep,oe0,oen)==0; mdj_cues_t O=OL; mdj_cue_t*m=&O.c[O.n++]; memset(m,0,sizeof *m); m->type=1; m->time_ms=45000;   /* an edit: one more memory cue */
    mdj_anlz_file_t F[2]; memset(F,0,sizeof F); snprintf(F[0].path,sizeof F[0].path,"%s",odp); snprintf(F[1].path,sizeof F[1].path,"%s",oep); F[0].fp=w?mdj_anlz_fp(od0,odn):1; F[1].fp=w?mdj_anlz_fp(oe0,oen):1;
    uint8_t*d[2]={0,0}; long n[2]={0,0}; int r0=mdj_anlz_read_for_write(odp,F[0].fp,F[0].alt,&d[0],&n[0]), r1=mdj_anlz_read_for_write(oep,F[1].fp,F[1].alt,&d[1],&n[1]);
    int res[2]={9,9}, err=-1; rec_start(-1); int wr=mdj_anlz_write_pair(F,d,n,&O,omd,res,&err); rec_on=0; int first=rec_find(0,R_RENAME,0,0);
    CHECK(w&&r0==0&&r1==0&&wr==0&&res[0]==0&&res[1]==0&&err==0,"the pair written back (DAT %d, EXT %d)",res[0],res[1]);
    CHECK(first>0&&rec_staged_before(otd,first)&&rec_staged_before(ote,first),"both temp files, MDJ/mdj_cues_dat.tmp and mdj_cues_ext.tmp, written and fsync'd before the first rename");
    CHECK(rec_replace_ok(otd,odp)&&rec_replace_ok(ote,oep),"each replace in order: the old file open across the rename, MDJ/ fsync'd, the renamed file opened and fsync'd, the old file closed, its folder fsync'd (%d calls)",rec_n);
    long yn=0; uint8_t*y=slurp(odp,&yn); struct stat sb; CHECK(y&&F[0].fp==mdj_anlz_fp(y,yn)&&!F[0].alt&&!F[1].alt&&stat(otd,&sb)!=0&&stat(ote,&sb)!=0,"the fingerprints follow the written files, none kept from before; no temp file left"); free(y);
    free(d[0]); free(d[1]);
    char sp[700],stt[720]; snprintf(sp,sizeof sp,"%s/mdj_settings.txt",omd); snprintf(stt,sizeof stt,"%s.tmp",sp); remove(sp);
    mdj_settings_t st; mdj_settings_defaults(&st); snprintf(st.path,sizeof st.path,"%s",sp); int s0=mdj_settings_save(&st);   /* the first save: no file before it */
    st.zoom_i=3; rec_start(-1); int s1=mdj_settings_save(&st); rec_on=0; mdj_settings_t st2; mdj_settings_defaults(&st2); int nk=mdj_settings_load(&st2,sp);
    CHECK(s0==0&&s1==0&&rec_replace_ok(stt,sp)&&nk==40&&st2.zoom_i==3&&stat(stt,&sb)!=0,"the settings file replaced in the same order (MDJ/mdj_settings.txt: %d keys read back)",nk); }

  printf("[%d] a pair that cannot be written whole changes neither file (Addendum 58 review finding F3: on a nearly full stick the EXT's temp failed after the DAT was renamed)\n",pairs+10);
  for(int k=0;k<2;k++){ int w=write_file(odp,od0,odn)==0&&write_file(oep,oe0,oen)==0; const char*tk=k?ote:otd; mkdir(tk,0755);   /* that temp file cannot be had (a folder in its place) */
    mdj_anlz_file_t F[2]; memset(F,0,sizeof F); snprintf(F[0].path,sizeof F[0].path,"%s",odp); snprintf(F[1].path,sizeof F[1].path,"%s",oep); F[0].fp=mdj_anlz_fp(od0,odn); F[1].fp=mdj_anlz_fp(oe0,oen);
    uint8_t*d[2]={0,0}; long n[2]={0,0}; mdj_anlz_read_for_write(odp,F[0].fp,0,&d[0],&n[0]); mdj_anlz_read_for_write(oep,F[1].fp,0,&d[1],&n[1]);
    mdj_cues_t X; memset(&X,0,sizeof X); X.c[0].type=1; X.c[0].time_ms=1000; X.n=1; int res[2]={9,9}, err=0;
    rec_start(-1); int wr=mdj_anlz_write_pair(F,d,n,&X,omd,res,&err); rec_on=0; long yd=0,ye=0; uint8_t*y1=slurp(odp,&yd),*y2=slurp(oep,&ye); struct stat sb;
    CHECK(w&&wr==-1&&res[k]==-1&&res[!k]==-4&&err==EISDIR&&rec_find(0,R_RENAME,0,0)<0&&y1&&yd==odn&&!memcmp(y1,od0,(size_t)odn)&&y2&&ye==oen&&!memcmp(y2,oe0,(size_t)oen)&&stat(k?otd:ote,&sb)!=0&&F[0].fp==mdj_anlz_fp(od0,odn)&&F[1].fp==mdj_anlz_fp(oe0,oen),
          "the %s's temp file cannot be written: nothing renamed, both files as they were, the other temp removed (DAT %d, EXT %d: %s)",k?"EXT":"DAT",res[0],res[1],strerror(err));
    if(k){ int rm=rec_find(0,R_REMOVE,otd,0); CHECK(rm>=0&&rec_ev[rm].ret==0&&rec_find_dirsync(rm,omd,0)>rm,"the DAT's temp, written, removed and then MDJ/ fsync'd (its entry off the stick before the FAT frees its clusters: left to the remount, the FAT went first)"); }
    free(y1); free(y2); free(d[0]); free(d[1]); rmdir(tk); }
  { int w=write_file(odp,od0,odn)==0&&write_file(oep,oe0,oen)==0;                                                      /* the DAT temp's own fsync fails */
    mdj_anlz_file_t F[2]; memset(F,0,sizeof F); snprintf(F[0].path,sizeof F[0].path,"%.400s",odp); snprintf(F[1].path,sizeof F[1].path,"%.400s",oep); F[0].fp=mdj_anlz_fp(od0,odn); F[1].fp=mdj_anlz_fp(oe0,oen);
    uint8_t*d[2]={0,0}; long n[2]={0,0}; mdj_anlz_read_for_write(odp,F[0].fp,0,&d[0],&n[0]); mdj_anlz_read_for_write(oep,F[1].fp,0,&d[1],&n[1]);
    mdj_cues_t X; memset(&X,0,sizeof X); X.c[0].type=1; X.c[0].time_ms=1000; X.n=1; int res[2]={9,9}, err=0;
    rec_start(-1); rec_fail_file=0; int wr=mdj_anlz_write_pair(F,d,n,&X,omd,res,&err); rec_on=0; long yd=0,ye=0; uint8_t*y1=slurp(odp,&yd),*y2=slurp(oep,&ye); struct stat sb;
    int rm=rec_find(0,R_REMOVE,otd,0);
    CHECK(w&&wr==-1&&res[0]==-1&&res[1]==-4&&err==EIO&&rec_find(0,R_RENAME,0,0)<0&&y1&&yd==odn&&!memcmp(y1,od0,(size_t)odn)&&y2&&ye==oen&&!memcmp(y2,oe0,(size_t)oen)&&stat(otd,&sb)!=0&&stat(ote,&sb)!=0
          &&rm>=0&&rec_find_dirsync(rm,omd,0)>rm,"the DAT temp's own fsync fails: nothing renamed, both files as they were, the temp removed and MDJ/ fsync'd after it (DAT %d, EXT %d: %s)",res[0],res[1],strerror(err));
    free(y1); free(y2); free(d[0]); free(d[1]); }

  printf("[%d] a replace not known to be on the stick (Addendum 58 review finding F15, and the check of F2): a folder fsync fails, as a pull fails it — the old file stays open until the stick is synced (its clusters allocated), the folder is fsync'd once more, the EXT is still replaced, and the next write takes the file before it too, and nothing else\n",pairs+11);
  { int w=write_file(odp,od0,odn)==0&&write_file(oep,oe0,oen)==0; mdj_cues_t O=OL; mdj_cue_t*m=&O.c[O.n++]; memset(m,0,sizeof *m); m->type=1; m->time_ms=47000;
    mdj_anlz_file_t F[2]; memset(F,0,sizeof F); snprintf(F[0].path,sizeof F[0].path,"%s",odp); snprintf(F[1].path,sizeof F[1].path,"%s",oep); F[0].fp=mdj_anlz_fp(od0,odn); F[1].fp=mdj_anlz_fp(oe0,oen);
    uint8_t*d[2]={0,0}; long n[2]={0,0}; mdj_anlz_read_for_write(odp,F[0].fp,0,&d[0],&n[0]); mdj_anlz_read_for_write(oep,F[1].fp,0,&d[1],&n[1]);
    int res[2]={9,9}, err=0; rec_start(0); int wr=mdj_anlz_write_pair(F,d,n,&O,omd,res,&err); int held=mdj_replace_held(); rec_on=0;   /* the first folder fsync fails: MDJ/'s, after the DAT's rename */
    uint64_t was=mdj_anlz_fp(od0,odn);
    CHECK(w&&wr==0&&res[0]==1&&res[1]==0&&err==EIO&&F[0].alt==was&&F[0].fp&&F[0].fp!=was&&!F[1].alt,"the DAT replaced, not known to be on the stick (res %d, %s): its fingerprint and the one before it kept; the EXT's replace whole (res %d), one kept",res[0],strerror(err),res[1]);
    int ren=rec_find(0,R_RENAME,otd,odp), bad=-1; for(int i=ren+1;ren>=0&&i<rec_n;i++) if(rec_ev[i].op==R_FSYNC&&rec_ev[i].ret<0){ bad=i; break; }
    int reopen=bad<0?-1:rec_find(bad,R_OPEN,odp,0), ext=rec_find(0,R_RENAME,ote,oep), again=bad<0?-1:rec_find_dirsync(bad+1,omd,0);
    CHECK(bad>ren&&again>bad&&ext>again&&(reopen<0||reopen>ext),"after the failed folder fsync, MDJ/ is fsync'd once more (a failure that wrote nothing: the temp's entry off the stick before anything writes the new one) and the renamed DAT is not fsync'd (its entry written while the temp's may still be on the stick: two entries, one chain)");
    int ho=rec_held_open(odp), hfd=ho<0?-1:rec_ev[ho].fd;
    CHECK(held==1&&ho>=0&&ho<ren&&rec_replace_ok(ote,oep),"the DAT's old file stays open — its clusters allocated in every FAT the EXT's fsyncs write (they were freed at once, and the EXT's MDJ/ fsync wrote them free under the DAT's old entry) — and the EXT's replace keeps its own order (%d held)",held);
    rec_start(-1); mdj_replace_release(); rec_on=0;
    CHECK(mdj_replace_held()==0&&rec_n==1&&rec_ev[0].op==R_CLOSE&&rec_ev[0].fd==hfd,"mdj_replace_release lets it go (the player calls it after the read-only remount has synced the stick)");
    long yn=0; uint8_t*y=slurp(odp,&yn),*b=0; long bn=0; int a1=y?mdj_anlz_read_for_write(odp,F[0].fp,F[0].alt,&b,&bn):9; free(b);
    int a2=write_file(odp,od0,odn)==0?mdj_anlz_read_for_write(odp,F[0].fp,F[0].alt,&b,&bn):9; free(b);                  /* the stick kept the old file: the rename never landed */
    long xn=0; uint8_t*x=mdj_anlz_rewrite_cues(od0,odn,&OL,0,&xn); if(x&&xn>40) x[xn-1]^=0x5a;                             /* a third file */
    int a3=x&&write_file(odp,x,xn)==0?mdj_anlz_read_for_write(odp,F[0].fp,F[0].alt,&b,&bn):9; free(b);
    CHECK(a1==0&&a2==0&&a3==-2,"the next write takes the new file (%d) and the old one (%d), and refuses a third (%d)",a1,a2,a3);
    mdj_anlz_file_t G=F[1]; mdj_anlz_unsure(&G,oe0,oen); CHECK(G.fp==F[1].fp&&G.alt==mdj_anlz_fp(oe0,oen),"the read-only remount fails after a write: the file before it is accepted too (mdj_anlz_unsure)");
    free(y); free(x); free(d[0]); free(d[1]); }
  for(int c=0;c<3;c++){ int w=write_file(odp,od0,odn)==0&&write_file(oep,oe0,oen)==0; mdj_cues_t O=OL; mdj_cue_t*m=&O.c[O.n++]; memset(m,0,sizeof *m); m->type=1; m->time_ms=49000;
    mdj_anlz_file_t F[2]; memset(F,0,sizeof F); snprintf(F[0].path,sizeof F[0].path,"%.400s",odp); snprintf(F[1].path,sizeof F[1].path,"%.400s",oep); F[0].fp=mdj_anlz_fp(od0,odn); F[1].fp=mdj_anlz_fp(oe0,oen);
    uint8_t*d[2]={0,0}; long n[2]={0,0}; mdj_anlz_read_for_write(odp,F[0].fp,0,&d[0],&n[0]); mdj_anlz_read_for_write(oep,F[1].fp,0,&d[1],&n[1]);
    /* c 0: the renamed DAT's fsync fails (the file fsyncs: the DAT temp, the EXT temp, then the renamed DAT); c 1: the EXT's MDJ/ fsync
     * (the folder fsyncs: the DAT's MDJ/ and P000/00000D32/, then the EXT's MDJ/); c 2: every folder fsync from the DAT's MDJ/ on */
    int res[2]={9,9}, err=0; rec_start(c==1?2:-1); if(c==0) rec_fail_file=2; if(c==2) rec_fail_from=0;
    int wr=mdj_anlz_write_pair(F,d,n,&O,omd,res,&err), held=mdj_replace_held(); rec_on=0; int ok=1;
    for(int k=0;k<2;k++){ int un=c==2||c==k; const char*hp=k?oep:odp; int ho=rec_held_open(hp), hr=rec_find(0,R_RENAME,k?ote:otd,hp), hf=-1;
      for(int i=hr+1;hr>=0&&i<rec_n;i++) if(rec_ev[i].op==R_FSYNC&&rec_ev[i].ret<0){ hf=i; break; }
      int again=hf<0?-1:rec_find_dirsync(hf+1,omd,9), nxt=k?rec_n:rec_find(0,R_RENAME,ote,oep);
      if(un) ok=ok&&res[k]==1&&ho>=0&&ho<hr&&hf>hr&&again>hf&&again<nxt&&F[k].alt==mdj_anlz_fp(d[k],n[k]);   /* held, the folder once more before the next rename */
      else ok=ok&&res[k]==0&&ho<0&&!F[k].alt&&rec_replace_ok(k?ote:otd,hp); }
    CHECK(w&&wr==0&&err==EIO&&held==(c==2?2:1)&&ok,"%s: the %s not known to be on the stick (DAT %d, EXT %d: %s), its old file held (%d), MDJ/ fsync'd once more after the failure; %s",
          c==0?"the renamed DAT's fsync fails":c==1?"the EXT's MDJ/ fsync fails":"every folder fsync fails from the DAT's MDJ/ on",c==2?"pair":c?"EXT":"DAT",res[0],res[1],strerror(err),held,c==2?"both replaced":"the other file's replace whole");
    mdj_replace_release(); free(d[0]); free(d[1]); }
  { char sp[700]; snprintf(sp,sizeof sp,"%.600s/mdj_settings.txt",omd); mdj_settings_t st; mdj_settings_defaults(&st); snprintf(st.path,sizeof st.path,"%.250s",sp); int s0=mdj_settings_save(&st);
    st.zoom_i=2; mdj_settings_touch(&st,1); rec_start(0); int s1=mdj_settings_save(&st); int held=mdj_replace_held(); rec_on=0; int ho=rec_held_open(sp); mdj_settings_t st2; mdj_settings_defaults(&st2); int nk=mdj_settings_load(&st2,sp);
    CHECK(s0==0&&s1==1&&st.dirty==1&&held==1&&ho>=0&&nk==40&&st2.zoom_i==2,"the settings file's folder fsync fails: replaced (%d keys) but not known to be on the stick, so not saved: the save says so (%d) and the change stays pending (%d), as the cue pair's same state (release A59: the ninth review's stick-2; it was counted saved), the old file held open until the read-only remount",nk,s1,st.dirty);
    mdj_replace_release(); }

  printf("[%d] the file the track was loaded from is gone (Addendum 58 review finding F14): another stick, as other bytes are\n",pairs+12);
  { char gp[700],np[700],nq[720],ep[700]; snprintf(gp,sizeof gp,"%s/gone.DAT",outdir); remove(gp); snprintf(np,sizeof np,"%s/notadir.bin",outdir); snprintf(nq,sizeof nq,"%s/x.DAT",np); snprintf(ep,sizeof ep,"%s/empty.bin",outdir);
    uint8_t one=1; int w=write_file(np,&one,1)==0&&write_file(ep,&one,0)==0; uint8_t*b=0; long bn=0;
    int a=mdj_anlz_read_for_write(gp,12345,0,&b,&bn), z=mdj_anlz_read_for_write(gp,0,0,&b,&bn), q=mdj_anlz_read_for_write(nq,12345,0,&b,&bn), e=mdj_anlz_read_for_write(ep,12345,0,&b,&bn);
    CHECK(w&&a==-2&&z==1&&q==-2&&e==-1&&!b,"a fingerprinted file now absent: -2 (%d; its folder a file: %d), as another file; unchecked: absent, 1 (%d); empty: unreadable, -1 (%d)",a,q,z,e); }

  printf("[%d] two memory points at one position keep their own comments and colours through a write-back (Addendum 58 review finding F12)\n",pairs+13);
  { mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c;
    c=&C.c[C.n++]; c->hot=1; c->type=1; c->time_ms=10000; c->has_rgb=1; c->r=0x1a; c->g=0xff; c->color_code=0x16;
    c=&C.c[C.n++]; c->type=1; c->time_ms=90000; c->color_id=1; c->has_rgb=1; c->r=0x10; c->g=0x20; c->b=0x30; c->color_code=0x01; snprintf(c->comment,sizeof c->comment,"Take 1");
    c=&C.c[C.n++]; c->type=1; c->time_ms=90000; c->color_id=5; c->has_rgb=1; c->r=0x50; c->g=0x60; c->b=0x70; c->color_code=0x05; snprintf(c->comment,sizeof c->comment,"Take 2");
    c=&C.c[C.n++]; c->type=2; c->time_ms=120000; c->loop_ms=124000; c->loop_beats=8; c->loop_den=1; snprintf(c->comment,sizeof c->comment,"Loop 1");
    c=&C.c[C.n++]; c->type=2; c->time_ms=120000; c->loop_ms=124000; c->loop_beats=8; c->loop_den=1; c->color_id=2; snprintf(c->comment,sizeof c->comment,"Loop 2");
    c=&C.c[C.n++]; c->type=1; c->time_ms=150001; snprintf(c->comment,sizeof c->comment,"B");          /* 1 ms apart, the later one listed first */
    c=&C.c[C.n++]; c->type=1; c->time_ms=150000; snprintf(c->comment,sizeof c->comment,"A");
    long od=0,oe=0,od2=0,oe2=0; uint8_t*o1=od0?mdj_anlz_rewrite_cues(od0,odn,&C,0,&od):0,*o2=oe0?mdj_anlz_rewrite_cues(oe0,oen,&C,1,&oe):0;
    mdj_cues_t R; memset(&R,0,sizeof R); if(o1) mdj_cues_load(&R,o1,od); if(o2) mdj_cues_load(&R,o2,oe);       /* DAT then EXT, as the player loads */
    CHECK(o1&&o2&&R.n==7&&R.lost==0&&R.odd==0&&mdj_deck_cues_lost(&R,0)==0,"rekordbox's layout read back whole (%d entries)",R.n);
    mdj_cues_t G; mdj_grid_t g; load_pair(argv[2],argv[3],&G,&g); mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,44100*400,44100,g); mdj_deck_load_cues(dk,&R);
    dk->quantize=0; mdj_deck_seek(dk,44100*30); mdj_hot_press(dk,2,0);                                     /* an unrelated edit: hot cue C stored at 30 s */
    mdj_cues_t E; mdj_deck_export_cues(dk,&R,&E); int once=1; for(int i=1;i<R.n;i++) once=once&&count_eq(&E,&R.c[i])==1;
    CHECK(E.n==8&&once&&mdj_cues_find(&E,3,0)>=0,"exported with hot cue C added: each memory entry once, as it was (Take 1 colour 1, Take 2 colour 5, Loop 1, Loop 2, A at 150000, B at 150001)");
    uint8_t*p1=o1?mdj_anlz_rewrite_cues(o1,od,&E,0,&od2):0,*p2=o2?mdj_anlz_rewrite_cues(o2,oe,&E,1,&oe2):0; mdj_cues_t R2; memset(&R2,0,sizeof R2); if(p1) mdj_cues_load(&R2,p1,od2); if(p2) mdj_cues_load(&R2,p2,oe2);
    once=1; for(int i=1;i<R.n;i++) once=once&&count_eq(&R2,&R.c[i])==1;
    CHECK(p1&&p2&&R2.n==8&&once,"written back and read again: the same (%d entries; before, the second of each pair came back as a copy of the first)",R2.n);
    mdj_deck_free(dk); free(dk); free(g.b); free(o1); free(o2); free(p1); free(p2); }
  { mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c;                                                                 /* the exact match before the 1 ms tolerance */
    c=&C.c[C.n++]; c->type=1; c->time_ms=1001; c->color_id=3; snprintf(c->comment,sizeof c->comment,"Two");   /* listed first */
    c=&C.c[C.n++]; c->type=1; c->time_ms=1000; c->color_id=1; snprintf(c->comment,sizeof c->comment,"One");
    mdj_grid_t g; memset(&g,0,sizeof g); mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,44100*400,44100,g); mdj_deck_load_cues(dk,&C);
    mdj_deck_seek(dk,44144); int del=mdj_mem_delete(dk);                                                              /* DELETE at 1001 ms: the point 'Two' */
    mdj_cues_t E; mdj_deck_export_cues(dk,&C,&E);
    CHECK(dk->mem_n==1&&del>=0&&E.n==1&&count_eq(&E,&C.c[1])==1,"two memory cues 1 ms apart, 'Two' (1001 ms) listed before 'One' (1000 ms), 'Two' deleted: 'One' is written back, not 'Two' in its place (%d left, '%s' at %u ms)",E.n,E.n?E.c[0].comment:"",E.n?E.c[0].time_ms:0);
    mdj_deck_free(dk); free(dk); }

  printf("[%d] MEMORY where a cue and a loop share a position (Addendum 58 review finding F12): the point already there changes nothing, and a cue never turns a loop into a cue\n",pairs+14);
  { mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c;
    c=&C.c[C.n++]; c->type=2; c->time_ms=60000; c->loop_ms=64000; c->loop_beats=8; c->loop_den=1; snprintf(c->comment,sizeof c->comment,"DROP");   /* the loop listed first */
    c=&C.c[C.n++]; c->type=1; c->time_ms=60000; snprintf(c->comment,sizeof c->comment,"Intro");
    c=&C.c[C.n++]; c->type=2; c->time_ms=70000; c->loop_ms=72000; c->loop_beats=4; c->loop_den=1; snprintf(c->comment,sizeof c->comment,"L70");
    mdj_cues_t G; mdj_grid_t g; load_pair(argv[2],argv[3],&G,&g); mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,44100*400,44100,g); mdj_deck_load_cues(dk,&C);
    uint32_t g0=dk->cue_gen; dk->cue=mdj_ms2f(dk,60000); dk->loop_active=0; int k=mdj_mem_store(dk); int loops=0; for(int i=0;i<dk->mem_n;i++) loops+=dk->mem_out[i]!=MDJ_NOCUE;
    mdj_cues_t E; mdj_deck_export_cues(dk,&C,&E); int keep=count_eq(&E,&C.c[0])==1&&count_eq(&E,&C.c[1])==1;
    CHECK(k>=0&&dk->mem_out[k]==MDJ_NOCUE&&dk->cue_gen==g0&&dk->mem_n==3&&loops==2&&keep,"MEMORY on the cue at 60 s: nothing changes (the loop 'DROP' and the cue 'Intro' both exported as they were)");
    dk->cue=mdj_ms2f(dk,70000); k=mdj_mem_store(dk); loops=0; for(int i=0;i<dk->mem_n;i++) loops+=dk->mem_out[i]!=MDJ_NOCUE;
    mdj_deck_export_cues(dk,&C,&E);
    CHECK(k>=0&&dk->mem_out[k]==MDJ_NOCUE&&dk->mem_n==4&&loops==2&&count_eq(&E,&C.c[2])==1&&dk->cue_gen==g0+1,"MEMORY with a cue at 70 s, where only the loop 'L70' is: a memory cue added beside it, the loop kept");
    mdj_deck_free(dk); free(dk); free(g.b); }

  printf("[%d] what a write-back would change is counted (Addendum 58 review findings F12, F33): a loop that ends where it starts, a type other than cue and loop, and every byte the writer does not model\n",pairs+15);
  { mdj_cues_t L; int od=0;
    memset(&L,0,sizeof L); L.c[0].type=2; L.c[0].time_ms=100000; L.c[0].loop_ms=104000; L.n=1; int t0=mdj_deck_cues_lost(&L,&od), o0=od;
    memset(&L,0,sizeof L); L.c[0].type=2; L.c[0].time_ms=100000; L.c[0].loop_ms=100000; L.n=1; int t1=mdj_deck_cues_lost(&L,&od), o1=od;
    memset(&L,0,sizeof L); L.c[0].hot=2; L.c[0].type=2; L.c[0].time_ms=5000; L.c[0].loop_ms=4000; L.n=1; int t2=mdj_deck_cues_lost(&L,&od), o2=od;
    memset(&L,0,sizeof L); L.c[0].type=3; L.c[0].time_ms=5000; L.n=1; int t3=mdj_deck_cues_lost(&L,&od), o3=od;
    CHECK(t0==0&&o0==0&&t1==1&&o1==1&&t2==1&&o2==1&&t3==1&&o3==1,"a memory loop and a hot loop ending where or before they start, a type-3 entry: each counted, as not a limit (a plain loop: %d)",t0);
    /* stick-8: a cue time or loop end the deck's 32-bit frame cannot hold (past ~2^32 frames, ~27 h at 44.1 kHz): counted odd
       (FILE DAMAGED), so it is not written back elsewhere without rekordbox's metadata (the reviewer's exp/bigtime.c) */
    memset(&L,0,sizeof L); L.c[0].type=1; L.c[0].time_ms=0xFFFFFF00u; L.n=1; int t4=mdj_deck_cues_lost(&L,&od), o4=od;                          /* a memory cue past the range */
    memset(&L,0,sizeof L); L.c[0].type=2; L.c[0].time_ms=5000; L.c[0].loop_ms=0xFFFFFF00u; L.n=1; int t5=mdj_deck_cues_lost(&L,&od), o5=od;      /* a loop whose end is past the range */
    memset(&L,0,sizeof L); L.c[0].hot=1; L.c[0].type=1; L.c[0].time_ms=5000; L.c[1].type=1; L.c[1].time_ms=0xFFFFFF00u; L.n=2; int t6=mdj_deck_cues_lost(&L,&od), o6=od;   /* one good, one past: only the bad counted */
    CHECK(t4==1&&o4==1&&t5==1&&o5==1&&t6==1&&o6==1&&mdj_cue_ms_holds(5000)&&!mdj_cue_ms_holds(0xFFFFFF00u),"a cue time or loop end past the deck's 32-bit frame (stick-8): each counted odd (%d %d %d), a normal time held",t4,t5,t6);
    /* the reader, on one-tag files: each entry as the writer writes it, then one change the writer would not give back */
    static uint8_t f[4096]; uint8_t e[MDJ_PCP2_MAX+8], x[64]; mdj_cue_t m; memset(&m,0,sizeof m); m.type=1; m.time_ms=1000; snprintf(m.comment,sizeof m.comment,"Vocal");
    uint32_t el=mdj_pcp2_put(e,&m); int lost=0,lo=0, bad=0, ctl;
    ctl=odd_of(f,one_tag(f,"PCO2",0,1,e,el,0),&lost,&lo); bad|=ctl!=0||lost!=0;
    #define ODD1(what,len,...) do{ int _o=odd_of(f,(len),&lost,&lo); if(_o!=1||lost<1||lo<1){ bad=1; printf("    not counted: " what " (odd %d, lost %d of which %d not a limit)\n",##__VA_ARGS__,_o,lost,lo); } }while(0)
    { uint8_t y[sizeof e]; memcpy(y,e,el); awbe32(y+0x28,el); ODD1("a PCP2 comment running past its entry",one_tag(f,"PCO2",0,1,y,el,0)); }
    { uint8_t y[sizeof e]; memset(y,0,sizeof y); memcpy(y,e,el); awbe32(y+8,el+4); ODD1("a PCP2 4 bytes longer than 88 + its comment",one_tag(f,"PCO2",0,1,y,el+4,0)); }
    { uint8_t y[sizeof e]; memcpy(y,e,el); y[0x1e]=1; ODD1("a non-zero byte at PCP2 0x1e",one_tag(f,"PCO2",0,1,y,el,0)); }
    { uint8_t y[sizeof e]; memcpy(y,e,el); y[el-1]=1; ODD1("a non-zero byte in the PCP2's last 40",one_tag(f,"PCO2",0,1,y,el,0)); }
    { uint8_t y[sizeof e]; memcpy(y,e,el); awbe32(y+0x0c,0x101); ODD1("a PCP2 hot cue number past a byte",one_tag(f,"PCO2",1,1,y,el,0)); }
    { uint8_t y[2*sizeof e]; memcpy(y,e,el); memcpy(y+el,e,el); ODD1("a PCO2 holding two entries, its count saying one",one_tag(f,"PCO2",0,1,y,2*el,0)); }
    mdj_pcpt_put(x,&m,0); ctl=odd_of(f,one_tag(f,"PCOB",0,1,x,56,0),&lost,&lo); bad|=ctl!=0||lost!=0;
    { uint8_t y[64]; memcpy(y,x,56); awbe32(y+8,0x2c); ODD1("a PCPT of 0x2c bytes",one_tag(f,"PCOB",0,1,y,0x2c,0)); }
    { uint8_t y[64]; memcpy(y,x,56); y[0x1d]=1; ODD1("a non-zero byte at PCPT 0x1d",one_tag(f,"PCOB",0,1,y,56,0)); }
    { uint8_t y[64]; memcpy(y,x,56); awbe32(y+0x10,0x104); ODD1("a PCPT status past a byte",one_tag(f,"PCOB",0,1,y,56,0)); }
    { uint8_t y[64]; memcpy(y,x,56); awbe32(y+0x24,0); ODD1("a PCPT cue whose loop end is 0, not ffffffff",one_tag(f,"PCOB",0,1,y,56,0)); }
    ODD1("a PCOB with a 16-byte header (skipped by the reader, dropped by a rewrite)",one_tag(f,"PCOB",0,1,x,56,0x10));
    { long n=one_tag(f,"PCOB",0,1,x,56,0); awbe32(f+0x1c+0x14,0); ODD1("a PCOB header without its ffffffff",n); }
    CHECK(!bad,"each counted once, as not a limit (the FILE DAMAGED toast), and the same entries as the writer writes them none");
    #undef ODD1
  }

  printf("[%d] the switches as people write them (Addendum 58 review finding F13): MDJ_READONLY* in the stick root, any case or extension; cue_write with a BOM, blanks and any case\n",pairs+16);
  { const char*nm[]={"MDJ_READONLY","MDJ_READONLY.txt","mdj_readonly.TXT","._MDJ_READONLY","MDJ_READ.txt","XMDJ_READONLY"}; const int want[]={1,1,1,0,0,0}; int ok=1;
    for(int i=0;i<6;i++){ char d[640],p[700]; snprintf(d,sizeof d,"%s/marker%d",outdir,i); mkdir(d,0755); snprintf(p,sizeof p,"%s/%s",d,nm[i]); write_file(p,(const uint8_t*)"",0);
      int h=mdj_dir_has_marker(d,"MDJ_READONLY"); if(h!=want[i]){ ok=0; printf("    '%s': %d\n",nm[i],h); } }
    char d[640],p[700]; snprintf(d,sizeof d,"%s/marker6",outdir); mkdir(d,0755); snprintf(p,sizeof p,"%s/MDJ_STOCK.txt",d); write_file(p,(const uint8_t*)"",0);
    { char nd[700]; snprintf(nd,sizeof nd,"%s/no_such_root",outdir); char fl[700]; snprintf(fl,sizeof fl,"%s/MDJ_STOCK.txt",d);
      CHECK(mdj_dir_readonly(nd)==1&&mdj_dir_readonly(fl)==1&&mdj_dir_readonly(outdir)==0&&mdj_dir_readonly(d)==0,
            "MDJ_READONLY fails closed (second review S21): a root that does not exist or is not a folder reads as read-only; a folder without the marker does not");
      rec_readdir_fail=1; int ro=mdj_dir_readonly(d); rec_readdir_fail=0;
      CHECK(ro==1,"MDJ_READONLY fails closed when the root's listing fails part-way (readdir EIO; the third review): read-only (%d)",ro); }
    CHECK(ok&&mdj_hatch_dir(d)&&!mdj_dir_has_marker(d,"MDJ_READONLY"),"MDJ_READONLY, MDJ_READONLY.txt, mdj_readonly.TXT match; ._MDJ_READONLY, MDJ_READ.txt, XMDJ_READONLY do not; MDJ_STOCK.txt is still the hatch's");
    const char*txt="\xef\xbb\xbf" "Cue_Write = 0\r\n ZOOM\t=\t3\n# cue_write=1\ncue write=1\ncue_write\ncue_write=x\nwave =2 \n";
    snprintf(p,sizeof p,"%s/marker6/s.txt",outdir); write_file(p,(const uint8_t*)txt,(long)strlen(txt)); mdj_settings_t S; mdj_settings_defaults(&S); int n=mdj_settings_load(&S,p);
    CHECK(n==3&&S.cue_write==0&&S.zoom_i==3&&S.wave_mode==2,"a BOM, 'Cue_Write = 0' (CRLF), ' ZOOM\\t=\\t3', 'wave =2 ': %d keys, cue_write %d, zoom %d, wave %d; a comment, a key with a blank in it, no '=', no number: ignored",n,S.cue_write,S.zoom_i,S.wave_mode);
    char k[32]; int v=7; int r1=mdj_settings_kv("CUE_WRITE=0",k,sizeof k,&v), k1=!strcmp(k,"cue_write")&&v==0;
    int r2=mdj_settings_kv("\xef\xbb\xbf",k,sizeof k,&v), r3=mdj_settings_kv("a_key_that_is_far_too_long_for_it=1",k,sizeof k,&v);
    CHECK(r1==1&&k1&&r2==0&&r3==0,"CUE_WRITE=0 reads as cue_write 0; a BOM alone, and a key longer than the buffer, are no line"); }

  printf("[%d] a temp file that is a device (Addendum 58 second review S17): the settings save and the cue pair's stage judge the temp's descriptor before they write to it -- a symlink at its name to /dev/null or /dev/zero is refused (EACCES) and left as it is, nothing renamed\n",pairs+17);
  { char sd[600],md[620],p[640],t[660],st[640]; struct stat sb; snprintf(sd,sizeof sd,"%s/devtmp",outdir); snprintf(md,sizeof md,"%s/MDJ",sd); mkdir(sd,0755); mkdir(md,0755);
    snprintf(p,sizeof p,"%s/s.txt",md); snprintf(t,sizeof t,"%s.tmp",p); write_file(p,(const uint8_t*)"zoom=1\n",7); unlink(t); int l1=symlink("/dev/null",t)==0;
    mdj_settings_t S; mdj_settings_defaults(&S); int n=mdj_settings_load(&S,p); S.zoom_i=2; errno=0; int r=mdj_settings_save(&S), e=errno; long pn=0; uint8_t*pb=slurp(p,&pn);
    CHECK(l1&&n==1&&r==-1&&e==EACCES&&lstat(t,&sb)==0&&S_ISLNK(sb.st_mode)&&lstat(p,&sb)==0&&S_ISREG(sb.st_mode)&&pb&&pn==7&&!memcmp(pb,"zoom=1\n",7),
          "the settings file's temp a symlink to /dev/null: refused (save %d, %s), the symlink left, the settings file as it was",r,strerror(e));
    free(pb); snprintf(st,sizeof st,"%s/mdj_cues_dat.tmp",md); unlink(st); int l2=symlink("/dev/zero",st)==0;
    long dn=0; uint8_t*d=slurp(argv[2],&dn); mdj_cues_t O; load_pair(argv[2],argv[3],&O,0); uint64_t fp=0; errno=0; r=d?mdj_anlz_stage_cues(st,d,dn,&O,0,&fp):-9; e=errno;
    CHECK(l2&&r==-1&&e==EACCES&&lstat(st,&sb)==0&&S_ISLNK(sb.st_mode),"the DAT's temp a symlink to /dev/zero: refused (stage %d, %s), the symlink left",r,strerror(e));
    free(d); unlink(st); unlink(t); }

  printf("[%d] settings that fail safe (Addendum 58 third review): a cue_write line the reader cannot take as 0 or 1 turns write-back off, and a file that is not plain text (RTF, UTF-16 without a BOM, a NUL byte) is not read and never overwritten; each file's own cue_write lines decide, per load, and a line that names cue_write any other way turns it off (the seventh review: stick-3, stick-5)\n",pairs+18);
  { char d[640],p[700]; snprintf(d,sizeof d,"%s/failsafe",outdir); mkdir(d,0755); snprintf(p,sizeof p,"%s/s.txt",d); int bad=0;
    const char*off[]={"cue_write: 0\n","cue_write 0\n","CUE_WRITE=2\n","zoom=2\ncue_write=-1\n"};
    for(int i=0;i<4;i++){ write_file(p,(const uint8_t*)off[i],(long)strlen(off[i])); mdj_settings_t S; mdj_settings_defaults(&S); mdj_settings_load(&S,p);
      if(S.cue_write!=0||S.unreadable){ bad++; printf("    '%.*s': cue_write %d, unreadable %d\n",(int)strcspn(off[i],"\n"),off[i],S.cue_write,S.unreadable); } }
    { const char*on="cue_write=1\r\n"; write_file(p,(const uint8_t*)on,(long)strlen(on)); mdj_settings_t S; mdj_settings_defaults(&S); mdj_settings_load(&S,p); if(S.cue_write!=1){ bad++; printf("    cue_write=1: %d\n",S.cue_write); } }
    CHECK(!bad,"'cue_write: 0', 'cue_write 0', 'CUE_WRITE=2' and 'cue_write=-1' turn write-back off; 'cue_write=1' leaves it on");
    /* stick-3: lines end at CR, LF or CRLF; an overlong line's tail is not a line of its own; any cue_write=0 (so two that
       disagree too) turns write-back off. fgets read no lines of a CR-only file (one key per 95-byte chunk) and read an overlong
       line's tail as a line, so cue_write=0 was overridden or never seen, and the next save rewrote the file as cue_write=1. */
    { int b3=0; mdj_settings_t S;
      write_file(p,(const uint8_t*)"zoom=2\rcue_write=0\r",19); mdj_settings_defaults(&S); int n1=mdj_settings_load(&S,p);          /* CR-only, cue_write=0 not the first key */
      if(n1!=2||S.cue_write!=0||S.unreadable){ b3++; printf("    CR-only: keys %d cue_write %d\n",n1,S.cue_write); }
      write_file(p,(const uint8_t*)"cue_write=0\nzoom=1\ncue_write=1\n",31); mdj_settings_defaults(&S); int n2=mdj_settings_load(&S,p);  /* cue_write=0 then cue_write=1: off wins */
      if(n2!=3||S.cue_write!=0){ b3++; printf("    0-then-1: keys %d cue_write %d\n",n2,S.cue_write); }
      { char buf[160]; int bl=0; memcpy(buf,"cue_write=0\n",12); bl=12; for(int i=0;i<95;i++) buf[bl++]='#'; memcpy(buf+bl,"cue_write=1\n",12); bl+=12;   /* 0, then a line over 95 bytes whose tail reads cue_write=1 */
        write_file(p,(const uint8_t*)buf,bl); mdj_settings_defaults(&S); mdj_settings_load(&S,p); if(S.cue_write!=0){ b3++; printf("    overlong tail: cue_write %d\n",S.cue_write); } }
      { mdj_settings_t W; mdj_settings_defaults(&W); W.cue_write=0; char wp[720],cp[720]; snprintf(wp,sizeof wp,"%s/own.txt",d); snprintf(W.path,sizeof W.path,"%s",wp);   /* the player's own 40-key file, with CR line ends */
        int sv=mdj_settings_save(&W); long wn=0; uint8_t*wb=slurp(wp,&wn); for(long i=0;i<wn;i++) if(wb[i]=='\n') wb[i]='\r'; snprintf(cp,sizeof cp,"%s/own_cr.txt",d); int wr=wb?write_file(cp,wb,wn):-1; free(wb);
        mdj_settings_defaults(&S); int n4=mdj_settings_load(&S,cp); if(sv!=0||wr!=0||n4!=40||S.cue_write!=0||S.unreadable){ b3++; printf("    own 40-key CR: save %d keys %d cue_write %d\n",sv,n4,S.cue_write); } }
      CHECK(!b3,"CR-only with cue_write=0 not first, 'cue_write=0 then =1', an overlong line whose tail reads cue_write=1, and the player's own 40-key file (cue_write=0) with CR line ends: write-back off each time"); }
    { int b4=0; mdj_settings_t S;   /* the sixth review's check of stick-3: cut back to its last blank, an overlong line with none was emptied and dropped,
       * so "cue_write=0" then 100 characters without a blank left write-back on; a line over 95 characters whose key is cue_write is not trusted */
      for(int w=0;w<2;w++){ char buf[160]; int bl=0; memcpy(buf,w?"cue_write=1":"cue_write=0",11); bl=11; for(int i=0;i<100;i++) buf[bl++]='x'; buf[bl++]='\n';
        write_file(p,(const uint8_t*)buf,bl); mdj_settings_defaults(&S); mdj_settings_load(&S,p); if(S.cue_write!=0){ b4++; printf("    overlong cue_write=%d line: cue_write %d\n",w,S.cue_write); } }
      CHECK(!b4,"a line over 95 characters whose key is cue_write, with no blank to cut back to (=0 and =1): write-back off each time"); }
    /* the seventh review's stick-3 (= input-1 = whole-1): the player loads every stick's settings into one struct (mdj_player.c;
     * the defaults only at start), and the sixth round's sticky cue_write=0 carried across sticks: after a stick with cue_write=0
     * a later stick's explicit cue_write=1 stayed off, and its next settings save rewrote that file to cue_write=0; a PC edit back
     * to 1 and a re-insert was undone too. Now off is sticky within one file: this file's own cue_write lines decide (any 0, a bad
     * value or an overlong cue_write line: off; else a clean 1: on), and with none the field is as it was (the third review's
     * stick-4). Two loads into one struct, as two sticks in one power-on; the fail-safe paths still force off. */
    { int b5=0; mdj_settings_t S; char op[720]; snprintf(op,sizeof op,"%s/own_on.txt",d);
      mdj_settings_t W; mdj_settings_defaults(&W); snprintf(W.path,sizeof W.path,"%s",op); int sv=mdj_settings_save(&W);   /* the player's own 40-key file: cue_write=1 */
      mdj_settings_defaults(&S); int na=load_txt(&S,p,"cue_write=0\n"), ca=S.cue_write;                                    /* stick A: cue_write=0 */
      int nb=mdj_settings_load(&S,op), cb=S.cue_write; S.zoom_i=3; int rs=mdj_settings_save(&S);                            /* stick B, the own file: on, and its save keeps 1 */
      long yn=0; uint8_t*y=slurp(op,&yn); int k1=y&&memmem(y,(size_t)yn,"\ncue_write=1\n",13)&&memmem(y,(size_t)yn,"\nzoom=3\n",8)&&!memmem(y,(size_t)yn,"cue_write=0",11); free(y);
      if(sv||na!=1||ca!=0||nb!=40||cb!=1||rs||!k1){ b5++; printf("    0, then the player's own file (cue_write=1): saved %d, keys %d then %d, cue_write %d then %d, its save %d, its file still says cue_write=1: %s\n",sv,na,nb,ca,cb,rs,k1?"yes":"no"); }
      load_txt(&S,p,"cue_write=0\n"); load_txt(&S,p,"Cue_Write = 1\r\n"); if(S.cue_write!=1){ b5++; printf("    0, then the same file edited to 'Cue_Write = 1' (CRLF): cue_write %d\n",S.cue_write); }
      load_txt(&S,p,"cue_write=0\n"); int nz=load_txt(&S,p,"zoom=2\n"); if(nz!=1||S.cue_write!=0){ b5++; printf("    0, then a file with no cue_write line: keys %d, cue_write %d (as it was: the third review's stick-4)\n",nz,S.cue_write); }
      load_txt(&S,p,"cue_write=1\n"); load_txt(&S,p,"zoom=2\n"); if(S.cue_write!=1){ b5++; printf("    1, then a file with no cue_write line: cue_write %d\n",S.cue_write); }
      { char lb[160],lc[160]; int ll=snprintf(lb,sizeof lb,"cue_write=1 "); for(int i=0;i<100;i++) lb[ll++]='x'; ll+=snprintf(lb+ll,sizeof lb-ll,"\ncue_write=1\n");
        int lk=snprintf(lc,sizeof lc,"cue_write=1\ncue_write=1 "); for(int i=0;i<100;i++) lc[lk++]='x'; snprintf(lc+lk,sizeof lc-lk,"\n");
        const char*one[]={"cue_write=0\nzoom=1\ncue_write=1\n","cue_write=1\ncue_write=0\n","cue_write=2\ncue_write=1\n","cue_write=off\ncue_write=1\n","cue_write: 0\ncue_write=1\n",lb,
          "cue_write=1\ncue_write=2\n","cue_write=1\ncue_write=off\n","cue_write=1\ncue_write: 0\n",lc};   /* in one file off wins, either way round: a 0, a bad value or an overlong
          * cue_write line, before or after a clean 1 (the check of the seventh round's fixes: no case had a bad value or an overlong line after a 1, and a rule
          * where the first such line wins passed every leg; the snapshot's reader set the field at each line, so it had held either way) */
        for(int i=0;i<(int)(sizeof one/sizeof *one);i++){ load_txt(&S,p,"cue_write=1\n"); load_txt(&S,p,one[i]); if(S.cue_write!=0){ b5++; printf("    1, then '%s' in one file: cue_write %d\n",esc_text(one[i]),S.cue_write); } } }
      { static const uint8_t u16b[]={0xff,0xfe,'c',0,'u',0,'e',0,'_',0,'w',0,'r',0,'i',0,'t',0,'e',0,'=',0,'1',0,'\n',0};   /* the fail-safe paths still force off, after a 1 */
        load_txt(&S,p,"cue_write=1\n"); load_buf(&S,p,(const char*)u16b,(long)sizeof u16b); int c16=S.cue_write,u16=S.unreadable;
        load_txt(&S,p,"cue_write=1\n"); int c1=S.cue_write,u1=S.unreadable;
        rec_on=0; rec_fopen_eio=1; int ne=mdj_settings_load(&S,p); rec_fopen_eio=0; int ce=S.cue_write;
        if(c16!=0||u16!=1||c1!=1||u1!=0||ne!=-1||ce!=0){ b5++; printf("    1, then UTF-16: cue_write %d unreadable %d; then cue_write=1: %d (unreadable %d); then an open that fails: %d (%d)\n",c16,u16,c1,u1,ce,ne); } }
      CHECK(!b5,"two loads into one struct (two sticks, or one edited on a PC; the seventh review's stick-3): 0, then the player's own file with cue_write=1: on, and its save keeps cue_write=1; 0, then 'Cue_Write = 1': on; 0 or 1, then no cue_write line: as it was; in one file off wins either way round (0 then 1, 1 then 0, a bad value, 'cue_write: 0' or an overlong cue_write line before or after a 1); UTF-16 or an open that fails, after a 1: off, and the next clean file decides again"); }
    /* the seventh review's stick-5: the reader knew cue_write only as a line's first token, so a line that named it otherwise left
     * write-back on: a no-break space (macOS Option+Space; UTF-8 or ANSI) or a zero-width space before it, 'cue-write=0',
     * 'cue write=0', 'cuewrite=0', a second key on one line ('zoom=1 cue_write=0'), and 'cue_write=0' after 95 or more blanks (dropped
     * with an overlong line's tail). Now a line that names it outside a comment, in any case and over its whole length, and is not a
     * clean cue_write=0 or cue_write=1 line turns write-back off -- also before a clean cue_write=1 in the same file. */
    { int b6=0; static const char*nm5[]={"\xc2\xa0" "cue_write=0\n","\xa0" "cue_write=0\n","\xe2\x80\x8b" "cue_write=0\n","\xef\xbb\xbf" "\xe2\x80\x8b" "cue_write=0\n",
        "cue-write=0\n","cue write=0\n","cuewrite=0\n","CUE-Write = 0\n","Cue" "\xc2\xa0" "Write=0\n","cu" "\xe2\x80\x8b" "e_write=0\n","zoom=1 cue_write=0\n","zoom=1\tCue_Write = 0 # off\n",
        "cue_write=1 cue_write=0\n","cue_write=1 zoom=2\n","cue_write=1;\n","cue_write=1.0\n","my_cue_write=0\n","x=cue_write\n"};
      /* t: the line alone (0), then a clean cue_write=1 (1), after one (2: the check of the seventh round's fixes -- no case had it, and
       * a rule where the first line that names cue_write wins passed every leg) */
      static const char*tw[]={"",", then cue_write=1",", after cue_write=1"};
      for(int i=0;i<(int)(sizeof nm5/sizeof *nm5);i++) for(int t=0;t<3;t++){ char buf[200]; int bl=snprintf(buf,sizeof buf,"%s%s%s",t==2?"cue_write=1\n":"",nm5[i],t==1?"cue_write=1\n":"");
          mdj_settings_t S; mdj_settings_defaults(&S); load_buf(&S,p,buf,bl); if(S.cue_write!=0||S.unreadable){ b6++; printf("    '%s'%s: cue_write %d\n",esc_line(nm5[i]),tw[t],S.cue_write); } }
      for(int w=0;w<3;w++) for(int t=0;t<3;t++){ char buf[400]; int bl=t==2?snprintf(buf,sizeof buf,"cue_write=1\n"):0;   /* overlong: 100 blanks, then cue_write=0; the name 300 characters into a line; 'cue-write=1' after 200 blanks */
          if(w==0){ for(int i=0;i<100;i++) buf[bl++]=' '; bl+=snprintf(buf+bl,sizeof buf-bl,"cue_write=0\n"); }
          else if(w==1){ bl+=snprintf(buf+bl,sizeof buf-bl,"zoom=1 "); for(int i=0;i<300;i++) buf[bl++]='x'; bl+=snprintf(buf+bl,sizeof buf-bl," cue_write=0\n"); }
          else { bl+=snprintf(buf+bl,sizeof buf-bl,"zoom=1"); for(int i=0;i<200;i++) buf[bl++]=' '; bl+=snprintf(buf+bl,sizeof buf-bl,"cue-write=1\n"); }
          if(t==1) bl+=snprintf(buf+bl,sizeof buf-bl,"cue_write=1\n");
          mdj_settings_t S; mdj_settings_defaults(&S); load_buf(&S,p,buf,bl); if(S.cue_write!=0){ b6++; printf("    overlong line %d%s: cue_write %d\n",w,tw[t],S.cue_write); } }
      for(int t=0;t<3;t++){ char buf[400]; int bl=t==2?snprintf(buf,sizeof buf,"cue_write=1\n"):0; buf[bl++]='#'; for(int i=0;i<299;i++) buf[bl++]='x'; buf[bl++]='\n';   /* a NUL past the first 256 bytes (there it makes the file "not text") */
          memcpy(buf+bl,"cue_write=1\0cue_write=0\n",24); bl+=24; if(t==1){ memcpy(buf+bl,"cue_write=1\n",12); bl+=12; }      /* a second cue_write hidden after a NUL, which the key's parse stops at */
          mdj_settings_t S; mdj_settings_defaults(&S); load_buf(&S,p,buf,bl); if(S.cue_write!=0||S.unreadable){ b6++; printf("    'cue_write=1\\x00cue_write=0' past byte 256%s: cue_write %d, unreadable %d\n",tw[t],S.cue_write,S.unreadable); } }
      CHECK(!b6,"a line that names cue_write but is not a clean cue_write=0 or 1 line turns write-back off, alone and before or after a clean cue_write=1 (the seventh review's stick-5): a no-break or zero-width space before it (UTF-8, ANSI, after a BOM, inside the name), 'cue-write=0', 'cue write=0', 'cuewrite=0', any case, a second key on the line either way round, junk after its value, a longer key, the name as a value, a second cue_write after a NUL; and over an overlong line's whole text, its dropped tail too");
      /* what does not name it leaves write-back as it was: a comment ('#' to the line's end), keys with 'cue' in them, and the player's
       * own file but its cue_write line -- nothing else in the file the player writes trips the rule */
      int b7=0; static const char*not5[]={"cue_write=1 # was cue_write=0\n","# cue_write=0\n","  # Cue-Write = 0\n","zoom=1 # cue_write=0\n","auto_cue=1\nhotcue_color=1\nhotcue_bank=1\nauto_cue_level=7\nhotcue_autoload=1\n"};
      for(int i=0;i<5;i++){ mdj_settings_t S; mdj_settings_defaults(&S); load_txt(&S,p,not5[i]); if(S.cue_write!=1){ b7++; printf("    '%s': cue_write %d\n",esc_line(not5[i]),S.cue_write); } }
      { char buf[300]; int bl=snprintf(buf,sizeof buf,"#"); for(int i=0;i<200;i++) buf[bl++]='x'; bl+=snprintf(buf+bl,sizeof buf-bl," cue_write=0\n");   /* an overlong comment */
        mdj_settings_t S; mdj_settings_defaults(&S); load_buf(&S,p,buf,bl); if(S.cue_write!=1){ b7++; printf("    an overlong comment naming it: cue_write %d\n",S.cue_write); } }
      { char op[720],oq[720]; snprintf(op,sizeof op,"%s/own_on.txt",d); snprintf(oq,sizeof oq,"%s/own_nocw.txt",d);
        mdj_settings_t W; mdj_settings_defaults(&W); snprintf(W.path,sizeof W.path,"%s",op); int sv=mdj_settings_save(&W); long yn=0; uint8_t*y=slurp(op,&yn), *z=y?memmem(y,(size_t)yn,"\ncue_write=1\n",13):0;
        int w=-1; if(z){ size_t o=(size_t)(z-y)+1; memmove(y+o,y+o+12,(size_t)yn-o-12); w=write_file(oq,y,yn-12); } free(y);
        for(int s0=0;s0<2;s0++){ mdj_settings_t S; mdj_settings_defaults(&S); S.cue_write=s0; int nk=w==0?mdj_settings_load(&S,oq):-9;
          if(sv||nk!=39||S.cue_write!=s0){ b7++; printf("    the player's own file without its cue_write line, into a struct at %d: keys %d, cue_write %d\n",s0,nk,S.cue_write); } }
        mdj_settings_t S; mdj_settings_defaults(&S); int nk=mdj_settings_load(&S,op); if(nk!=40||S.cue_write!=1){ b7++; printf("    the player's own file (cue_write=1): keys %d, cue_write %d\n",nk,S.cue_write); } }
      CHECK(!b7,"what does not name cue_write leaves write-back as it was: a comment ('# cue_write=0', after a value, overlong), keys with 'cue' in them (auto_cue, hotcue_*), and the player's own 40-key file but its cue_write line (39 keys, from 0 and from 1); the own file with cue_write=1 loads 40 keys, on"); }
    /* the order the cases above add up to on a stick: the player's own 40-key file (its cue_write=1 is line 11) with a line appended
     * that turns write-back off -- a clean 0, a bad value, a line that names cue_write uncleanly (the check of the seventh round's
     * fixes: no case had such a line after a clean 1, and a rule where the first one wins passed every leg). And what a settings
     * save makes of a file whose one cue_write line says 1 uncleanly: write-back is off, so the save writes cue_write=0 there, as
     * for 'cue_write=off' (the fail safe: the file then says what the player does) */
    { int b8=0; char oa[720]; snprintf(oa,sizeof oa,"%s/own_tail.txt",d); mdj_settings_t W; mdj_settings_defaults(&W); snprintf(W.path,sizeof W.path,"%s",oa);
      int sv=mdj_settings_save(&W); long on=0; uint8_t*ob=sv==0?slurp(oa,&on):0;
      static const char*tail[]={"cue_write=0\n","cue_write=off\n","cue_write=2\n","cue_write: 0\n","\xc2\xa0" "cue_write=0\n","cue-write=0\n","zoom=1 cue_write=0\n","cue_write=1;\n"};
      for(int i=0;i<(int)(sizeof tail/sizeof *tail);i++){ char buf[2048]; size_t tl=strlen(tail[i]); int ok=ob&&on>0&&(size_t)on+tl<sizeof buf;
        if(ok){ memcpy(buf,ob,(size_t)on); memcpy(buf+on,tail[i],tl); }
        mdj_settings_t S; mdj_settings_defaults(&S); int nk=ok?load_buf(&S,p,buf,on+(long)tl):-9;
        if(nk<40||S.cue_write!=0||S.unreadable){ b8++; printf("    the player's own file (cue_write=1), then '%s': keys %d, cue_write %d, unreadable %d\n",esc_line(tail[i]),nk,S.cue_write,S.unreadable); } }
      free(ob);
      static const char*un1[]={"cue_write=1;\n","cue_write=1 zoom=2\n","Cue-Write = 1\n","\xc2\xa0" "cue_write=1\n"};
      for(int i=0;i<(int)(sizeof un1/sizeof *un1);i++){ mdj_settings_t S; mdj_settings_defaults(&S); load_txt(&S,p,un1[i]); int c0=S.cue_write; S.zoom_i=3; int rs=mdj_settings_save(&S);
        long yn=0; uint8_t*y=slurp(p,&yn); int k0=y&&yn>22&&!memcmp(y,"# MDJ player settings\n",22)&&memmem(y,(size_t)yn,"\ncue_write=0\n",13)&&memmem(y,(size_t)yn,"\nzoom=3\n",8); free(y);
        if(c0!=0||rs||!k0){ b8++; printf("    '%s' as the one cue_write line: cue_write %d, its save %d, the file now the player's with cue_write=0: %s\n",esc_line(un1[i]),c0,rs,k0?"yes":"no"); } }
      CHECK(!b8,"an off line after a clean cue_write=1 (the check of the seventh round's fixes): the player's own 40-key file with a line appended (a clean 0, 'cue_write=off', '=2', ': 0', a no-break space before it, 'cue-write=0', a second key, 'cue_write=1;') has write-back off each time; and a file whose one cue_write line says 1 uncleanly ('cue_write=1;', a second key, 'Cue-Write = 1', a no-break space before it) loads with write-back off, and its next settings save writes cue_write=0 there, as for 'cue_write=off'"); }
    /* the reader's log: a notice for each line that turns write-back off, at most 10 a file, as for its other two notices (the check
     * of the seventh round's fixes: these had no cap, and a file of such lines logged one for each at every mount, into the player's
     * 1 MiB log). The cap is on the log only: each line still turns write-back off. The loads run in a child, their log captured */
    { int b9=0; char buf[4096]; int bl=0; char ov[120]; int ol=snprintf(ov,sizeof ov,"cue_write=0"); for(int i=0;i<100;i++) ov[ol++]='x'; ov[ol++]='\n'; ov[ol]=0;
      const char*f6[]={"cue-write=0\n","\xc2\xa0" "cue_write=0\n","cue_write=2\n","cue_write=off\n",ov,"zoom=1 cue_write=0\n"};
      for(int i=0;i<30;i++) bl+=snprintf(buf+bl,sizeof buf-bl,"%s",f6[i%6]);
      mdj_settings_t S; mdj_settings_defaults(&S); load_logged(&S,p,buf,bl); int c30=S.cue_write, n30=slog_count("cue write-back off\n"), l30=slog_lines();
      int f1=slog_count("s.txt line 1 names cue_write but is not a clean cue_write=0 or 1 line: cue write-back off\n")==1, f10=slog_count("s.txt line 10: cue_write is not 0 or 1: cue write-back off\n")==1;
      if(c30!=0||n30!=10||!f1||!f10||l30>25){ b9++; printf("    30 lines that turn it off: cue_write %d, %d notices (lines 1 and 10 among them: %s), %d log lines\n",c30,n30,f1&&f10?"yes":"no",l30); }
      bl=0; for(int i=0;i<12;i++) bl+=snprintf(buf+bl,sizeof buf-bl,"no such line %d\n",i); bl+=snprintf(buf+bl,sizeof buf-bl,"\xc2\xa0" "cue_write=0\ncue_write=1\n");
      mdj_settings_defaults(&S); load_logged(&S,p,buf,bl); int c13=S.cue_write, i13=slog_count(" ignored\n");
      int n13=slog_count("s.txt line 13 names cue_write but is not a clean cue_write=0 or 1 line: cue write-back off\n");
      if(c13!=0||n13!=1||i13!=10){ b9++; printf("    12 lines ignored, then a no-break space before cue_write=0, then cue_write=1: cue_write %d, its notice %d, ignored notices %d\n",c13,n13,i13); }
      mdj_settings_defaults(&S); load_logged(&S,p,"cue_write=off\n",14); int c1=S.cue_write, n1=slog_count("s.txt line 1: cue_write is not 0 or 1: cue write-back off\n"), l1=slog_lines();
      if(c1!=0||n1!=1||l1!=1){ b9++; printf("    'cue_write=off' alone: cue_write %d, its notice %d, %d log lines\n",c1,n1,l1); }
      CHECK(!b9,"the reader's log (the check of the seventh round's fixes): at most 10 notices a file for the lines that turn write-back off, as for its other two notices: 30 such lines (a no-break space, 'cue-write=0', '=2', '=off', overlong, a second key) log lines 1 to 10 and turn it off; that cap is its own (12 ignored lines, then one that turns it off: its notice logged), and one 'cue_write=off' logs its one notice (verify.sh's S5 leg greps it)"); }
    static const uint8_t rtf[]="{\\rtf1\\ansi\\ansicpg1252\\cocoartf2639\n{\\fonttbl\\f0\\fswiss\\fcharset0 Helvetica;}\n\\f0\\fs24 \\cf0 cue_write=0\\\n}";
    static const uint8_t u16[]={'c',0,'u',0,'e',0,'_',0,'w',0,'r',0,'i',0,'t',0,'e',0,'=',0,'0',0,'\r',0,'\n',0};
    const uint8_t*fx[]={rtf,u16}; const long fn[]={(long)sizeof rtf-1,(long)sizeof u16}; const char*nm[]={"an RTF file (TextEdit's default)","UTF-16 without a BOM"};
    for(int i=0;i<2;i++){ write_file(p,fx[i],fn[i]); mdj_settings_t S; mdj_settings_defaults(&S); int n=mdj_settings_load(&S,p); S.zoom_i=3; int r=mdj_settings_save(&S);
      long yn=0; uint8_t*y=slurp(p,&yn); int same=y&&yn==fn[i]&&!memcmp(y,fx[i],(size_t)yn); free(y);
      CHECK(n==0&&S.unreadable==1&&S.cue_write==0&&r==-1&&same,"%s: not read (%d keys), write-back off (%d), the save refused (%d) and the file as it was (%s)",nm[i],n,S.cue_write,r,same?"yes":"no"); }
    { char q[700]; snprintf(q,sizeof q,"%s/dir.txt",d); mkdir(q,0755); mdj_settings_t S; mdj_settings_defaults(&S); int n=mdj_settings_load(&S,q); S.zoom_i=3; int r=mdj_settings_save(&S); struct stat sb;
      CHECK(n==0&&S.unreadable==1&&S.cue_write==0&&r==-1&&stat(q,&sb)==0&&S_ISDIR(sb.st_mode),"a settings file whose read fails (a folder at its name, EISDIR: the fourth review): not read (%d keys), write-back off (%d), the save refused (%d)",n,S.cue_write,r); }
    /* the fifth review, player5-2: the file is there with cue_write=0 but will not OPEN (EIO: a bad sector in MDJ/). It must fail
     * safe, not read as empty with write-back on. rec_fopen returns NULL+EIO for the load's open; then a save must be refused. */
    { const char*z="cue_write=0\n"; write_file(p,(const uint8_t*)z,(long)strlen(z)); mdj_settings_t S; mdj_settings_defaults(&S); rec_on=0; rec_fopen_eio=1; int n=mdj_settings_load(&S,p); rec_fopen_eio=0;
      S.zoom_i=3; int r=mdj_settings_save(&S); long yn=0; uint8_t*y=slurp(p,&yn); int same=y&&yn==(long)strlen(z)&&!memcmp(y,z,(size_t)yn); free(y);
      CHECK(n==-1&&S.unreadable==1&&S.cue_write==0&&r==-1&&same,"a settings file that will not open (EIO, not ENOENT): fail safe — not read (%d), write-back off (%d), the save refused (%d), the file as it was (%s)",n,S.cue_write,r,same?"yes":"no"); }
#if defined(__GLIBC__)
    /* ... and a file that opens but errors AFTER some bytes are read (a dying stick mid-read): the keys before the error are
     * applied, but the post-loop ferror (mdj_settings.h, player4-2) turns write-back off and refuses the save. host gcc builds
     * only: the 32-bit build is x86-linux-musl, which (like ARM's musl) defines no __GLIBC__ and so does not run this case;
     * musl's fopencookie under qemu does not error the same way, and the open-fail case above covers ARM and the 32-bit build. */
    { mdj_settings_t S; mdj_settings_defaults(&S); rec_on=0; rec_fopen_cookie=1; mdj_settings_load(&S,p); rec_fopen_cookie=0;
      CHECK(S.zoom_i==2&&S.unreadable==1&&S.cue_write==0,"a settings stream that errors mid-read (after the header): the key read before it applies (zoom %d), but write-back is off (%d) and unreadable is set (%d)",S.zoom_i,S.cue_write,S.unreadable); }
    { mdj_settings_t S; mdj_settings_defaults(&S); rec_on=0; rec_cookie_txt="cue_write=1\n"; rec_fopen_cookie=1; mdj_settings_load(&S,p); rec_fopen_cookie=0; rec_cookie_txt="zoom=2\n";
      CHECK(S.unreadable==1&&S.cue_write==0,"... and one whose readable part says cue_write=1: write-back still off (%d; the file's own cue_write=1, which now decides per load, does not override the read error: the seventh review's stick-3)",S.cue_write); }
#endif
    }
  printf("[%d] the write-back keeps rekordbox's entry order (Addendum 58 review finding stick-7): unchanged entries go back in the file's order, new ones after\n",pairs+19);
  { /* in-memory: a list that names hot cue B (hot2) before hot cue A (hot1), as track B's files do, comes back B before A — not
       reordered to hot cues A..H then memory by time, which a write-back of track B swapped in both files before this fix */
    mdj_cues_t C; memset(&C,0,sizeof C); mdj_cue_t*c;
    c=&C.c[C.n++]; c->hot=2; c->type=1; c->time_ms=192; c->has_rgb=1; c->r=0x1a; c->g=0xff; c->color_code=0x16;
    c=&C.c[C.n++]; c->hot=1; c->type=1; c->time_ms=11363; c->has_rgb=1; c->r=0x1a; c->g=0xff; c->color_code=0x16;
    c=&C.c[C.n++]; c->hot=0; c->type=1; c->time_ms=30000; snprintf(c->comment,sizeof c->comment,"Mem");
    mdj_grid_t g; memset(&g,0,sizeof g); mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,44100u*400,44100,g); mdj_deck_load_cues(dk,&C);
    mdj_cues_t E; mdj_deck_export_cues(dk,&C,&E);
    CHECK(E.n==3&&E.c[0].hot==2&&E.c[1].hot==1&&E.c[2].hot==0,"the export keeps the loaded order: hot B, hot A, memory — not A..H (got %u %u %u)",E.c[0].hot,E.c[1].hot,E.c[2].hot);
    dk->quantize=0; mdj_deck_seek(dk,mdj_ms2f(dk,50000)); mdj_hot_press(dk,2,0);                              /* store hot cue C at 50 s */
    mdj_deck_export_cues(dk,&C,&E); int bi=-1,ai=-1,ci=-1; for(int i=0;i<E.n;i++){ if(E.c[i].hot==2)bi=i; else if(E.c[i].hot==1)ai=i; else if(E.c[i].hot==3)ci=i; }
    CHECK(E.n==4&&bi==0&&ai==1&&ci>ai,"a new hot cue C goes after the unchanged B,A (kept in the file's order): B %d A %d C %d",bi,ai,ci);
    mdj_deck_free(dk); free(dk); }
  for(int p=0;p<pairs;p++){ const char*dat=argv[2+p*2],*ext=argv[3+p*2]; long s0; long dn=0; uint8_t*db=slurp(dat,&dn); int has=db&&cue_run(db,dn,&s0)>0; free(db);
    if(!has) continue;                                                                                       /* a file with no cue tags (the synthetic track): there is no rekordbox order to keep */
    mdj_cues_t C; mdj_grid_t g; load_pair(dat,ext,&C,&g); mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,44100u*600,44100,g); mdj_deck_load_cues(dk,&C);
    mdj_cues_t E; mdj_deck_export_cues(dk,&C,&E);
    for(int k=0;k<2;k++){ const char*path=k?ext:dat; long bn=0; uint8_t*b=slurp(path,&bn); long on=0; uint8_t*o=b?mdj_anlz_rewrite_cues(b,bn,&E,k,&on):0;
      CHECK(o&&b&&on==bn&&!memcmp(o,b,(size_t)bn),"%s: an unchanged deck's export, rewritten, equals the file byte for byte (%ld B)",k?"EXT":"DAT",bn); free(o); free(b); }
    dk->quantize=0; dk->cue=mdj_ms2f(dk,45678); mdj_mem_store(dk); mdj_deck_export_cues(dk,&C,&E);            /* one MEMORY press: a new memory cue, the hot cues untouched */
    for(int k=0;k<2;k++){ const char*path=k?ext:dat; long bn=0; uint8_t*b=slurp(path,&bn); long on=0; uint8_t*o=b?mdj_anlz_rewrite_cues(b,bn,&E,k,&on):0;
      long h0l=0,h1l=0; const uint8_t*h0=b?hot_tag(b,bn,k,&h0l):0,*h1=o?hot_tag(o,on,k,&h1l):0;
      CHECK(o&&h0&&h1&&h0l==h1l&&!memcmp(h0,h1,(size_t)h0l),"%s: one MEMORY press keeps the hot-cue entries byte for byte, in the file's order (track B: B before A)",k?"EXT":"DAT"); free(o); free(b); }
    mdj_deck_free(dk); free(dk); free(g.b); }
  free(od0); free(oe0);
  printf("%s: %d failure(s)\n",fails?"FAILED":"PASSED",fails); return fails?1:0;
}
