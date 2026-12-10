/* mdj_jpeg.h — a small integer baseline-JPEG decoder for rekordbox artwork (PIONEER/Artwork/…/aN.jpg).
 *
 * Scope: baseline + extended-sequential Huffman (SOF0/SOF1), 8-bit samples, 1 or 3 components with
 * any sampling factors (4:4:4, 4:2:2, 4:2:0, 4:1:1 …), restart intervals, APPn/COM skipped.
 * Not handled (returns -2): progressive (SOF2), arithmetic coding, 12-bit, lossless. rekordbox writes
 * the exported artwork itself as baseline JPEG, so this is all a player needs.
 * Everything is integer: separable 8x8 IDCT with Q13 cosines (DC-only shortcut for flat blocks),
 * libjpeg-style "fancy" (triangle) chroma upsampling for 2x factors (nearest for others),
 * YCbCr->RGB in Q16. Output is an 8-bit RGB buffer (w*h*3, malloc'd), plus a box scaler to RGB565.
 * Bounds: every read goes through the byte reader (EOF = zeros), tables are size-checked, so a
 * corrupt file produces garbage pixels, never a crash (fuzzed in art_test). */
#ifndef MDJ_JPEG_H
#define MDJ_JPEG_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t  bits[17]; uint8_t vals[256]; int32_t maxcode[18]; int32_t valptr[17]; int32_t mincode[17];
                 uint8_t  fast_len[512]; uint8_t fast_sym[512]; int ok; } mdj_jhuff_t;
typedef struct { int id, h, v, tq, td, ta; int dc; uint8_t*plane; int pw, ph, bw, bh; } mdj_jcomp_t;
typedef struct {
  const uint8_t*p,*end; uint32_t bitbuf; int bits; int marker_hit;
  uint16_t qt[4][64]; int qt_ok[4]; mdj_jhuff_t hd[4], ha[4];
  mdj_jcomp_t c[3]; int ncomp, w, h, hmax, vmax, mcux, mcuy, restart, sof_seen, progressive;
} mdj_jpeg_t;

static const uint8_t MDJ_JZZ[64]={0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
/* cos((2x+1)*u*pi/16) * C(u) in Q13, C(0)=1/sqrt2 */
static const int16_t MDJ_JCOS[8][8]={
 {5793,8035,7568,6811,5793,4551,3135,1598},{5793,6811,3135,-1598,-5793,-8035,-7568,-4551},{5793,4551,-3135,-8035,-5793,1598,7568,6811},{5793,1598,-7568,-4551,5793,6811,-3135,-8035},
 {5793,-1598,-7568,4551,5793,-6811,-3135,8035},{5793,-4551,-3135,8035,-5793,-1598,7568,-6811},{5793,-6811,3135,1598,-5793,8035,-7568,4551},{5793,-8035,7568,-6811,5793,-4551,3135,-1598}};

static inline uint8_t jp_u8(mdj_jpeg_t*j){ return j->p<j->end?*j->p++:0; }
static inline uint16_t jp_u16(mdj_jpeg_t*j){ uint16_t a=jp_u8(j); return (uint16_t)((a<<8)|jp_u8(j)); }
static inline uint8_t jp_clamp(int v){ return (uint8_t)(v<0?0:v>255?255:v); }

/* --- Huffman table build (JPEG Annex C) --- */
static inline int jp_huff_build(mdj_jhuff_t*h){
  int code=0,k=0; for(int l=1;l<=16;l++){ h->valptr[l]=k; h->mincode[l]=code; code+=h->bits[l]; k+=h->bits[l]; h->maxcode[l]=h->bits[l]?code-1:-1; if(code>(1<<l)||k>256) return -1; code<<=1; }   /* over-full code = corrupt table */
  h->maxcode[17]=0x7fffffff;
  memset(h->fast_len,0,sizeof h->fast_len);
  /* 9-bit fast lookup */
  int c=0,i=0; for(int l=1;l<=9;l++){ for(int n=0;n<h->bits[l];n++){ int sh=9-l; for(int m=0;m<(1<<sh);m++){ int idx=(c<<sh)|m; if(idx<512){ h->fast_len[idx]=(uint8_t)l; h->fast_sym[idx]=h->vals[i]; } } c++; i++; } c<<=1; }
  h->ok=1; return 0;
}
/* --- bit reader with marker/stuffing handling --- */
static inline void jp_fill(mdj_jpeg_t*j){
  while(j->bits<=24){ uint32_t b=0;
    if(j->marker_hit||j->p>=j->end){ b=0; }
    else { b=*j->p++; if(b==0xFF){ uint8_t n=j->p<j->end?*j->p:0; if(n==0) j->p++; else { j->marker_hit=1; j->p--; b=0; } } }
    j->bitbuf|=b<<(24-j->bits); j->bits+=8; }
}
static inline int jp_getbits(mdj_jpeg_t*j,int n){ if(!n) return 0; if(j->bits<n) jp_fill(j); int v=(int)(j->bitbuf>>(32-n)); j->bitbuf<<=n; j->bits-=n; return v; }
static inline int jp_getbit(mdj_jpeg_t*j){ return jp_getbits(j,1); }
static inline int jp_decode(mdj_jpeg_t*j,const mdj_jhuff_t*h){
  if(j->bits<16) jp_fill(j);
  int look=(int)(j->bitbuf>>23); int l=h->fast_len[look];
  if(l){ j->bitbuf<<=l; j->bits-=l; return h->fast_sym[look]; }
  int code=look; j->bitbuf<<=9; j->bits-=9;
  for(l=10;l<=16;l++){ code=(code<<1)|jp_getbit(j); if(h->maxcode[l]>=0&&code<=h->maxcode[l]&&code>=h->mincode[l]){ int idx=h->valptr[l]+code-h->mincode[l]; return idx<256?h->vals[idx]:0; } }
  return 0;    /* corrupt stream */
}
static inline int jp_extend(int v,int t){ return t==0?0:(v<(1<<(t-1))?v-(1<<t)+1:v); }
static inline int jp_receive_extend(mdj_jpeg_t*j,int t){ if(t>16) t=16; return jp_extend(jp_getbits(j,t),t); }
static inline void jp_reset_bits(mdj_jpeg_t*j){ j->bitbuf=0; j->bits=0; j->marker_hit=0; }

/* --- IDCT: 8x8 coefficients (natural order, dequantised) -> 8x8 samples --- */
static inline void jp_idct(const int32_t*F,uint8_t*out,int stride){
  int32_t tmp[64];
  int ac=0; for(int i=1;i<64;i++) if(F[i]){ ac=1; break; }
  if(!ac){ int32_t d=F[0]; uint8_t v=jp_clamp((d+(d>=0?4:-4))/8+128); for(int y=0;y<8;y++) memset(out+y*stride,v,8); return; }   /* flat block: (1/4)*C(0)^2*F = F/8 */
  for(int y=0;y<8;y++){ const int32_t*r=F+y*8; int32_t*t=tmp+y*8;      /* rows: t[x] = sum_u C(u) F[u] cos(..) */
    if(!r[1]&&!r[2]&&!r[3]&&!r[4]&&!r[5]&&!r[6]&&!r[7]){ int32_t v=(r[0]*5793+4096)>>13; for(int x=0;x<8;x++) t[x]=v; continue; }
    for(int x=0;x<8;x++){ const int16_t*c=MDJ_JCOS[x]; int32_t s=r[0]*c[0]+r[1]*c[1]+r[2]*c[2]+r[3]*c[3]+r[4]*c[4]+r[5]*c[5]+r[6]*c[6]+r[7]*c[7]; t[x]=(s+4096)>>13; } }
  /* |F|<=4095 (clamped in jp_block) keeps every sum inside int32: row <= 4095*43284, column <= 32760*43284 */
  for(int x=0;x<8;x++){ for(int y=0;y<8;y++){ const int16_t*c=MDJ_JCOS[y]; int32_t s=0; for(int u=0;u<8;u++) s+=tmp[u*8+x]*c[u]; out[y*stride+x]=jp_clamp(((s+(1<<14))>>15)+128); } }   /* (1/4)*(s/8192) + 128 */
}
static inline int jp_block(mdj_jpeg_t*j,mdj_jcomp_t*c,uint8_t*out,int stride){
  int32_t F[64]; memset(F,0,sizeof F); const uint16_t*q=j->qt[c->tq&3];
  int t=jp_decode(j,&j->hd[c->td&3]); int diff=jp_receive_extend(j,t); c->dc+=diff; if(c->dc>32767) c->dc=32767; if(c->dc<-32768) c->dc=-32768;
  #define JP_CL(v) ((v)>4095?4095:(v)<-4095?-4095:(v))
  { int32_t v=c->dc*(int32_t)q[0]; F[0]=JP_CL(v); }
  for(int k=1;k<64;){ int rs=jp_decode(j,&j->ha[c->ta&3]); int r=rs>>4,s=rs&15;
    if(s==0){ if(r==15){ k+=16; continue; } break; }
    k+=r; if(k>63) break; { int32_t v=jp_receive_extend(j,s)*(int32_t)q[k]; F[MDJ_JZZ[k]]=JP_CL(v); } k++; }
  #undef JP_CL
  jp_idct(F,out,stride); return 0;
}
static inline void jp_free(mdj_jpeg_t*j){ for(int i=0;i<3;i++){ free(j->c[i].plane); j->c[i].plane=0; } }

/* chroma upsampling: 2x = libjpeg's triangle filter (3/4 near + 1/4 far, correct half-sample siting), other factors nearest */
static inline uint8_t* jp_upsample(const uint8_t*src,int sw,int sh,int fx,int fy){
  int dw=sw*fx, dh=sh*fy; uint8_t*tmp=(uint8_t*)malloc((size_t)dw*sh); if(!tmp) return 0;
  for(int y=0;y<sh;y++){ const uint8_t*r=src+(size_t)y*sw; uint8_t*o=tmp+(size_t)y*dw;
    if(fx==2){ for(int x=0;x<sw;x++){ int c=r[x], l=r[x>0?x-1:0], rr=r[x+1<sw?x+1:sw-1]; o[2*x]=(uint8_t)((3*c+l+1)>>2); o[2*x+1]=(uint8_t)((3*c+rr+2)>>2); } }
    else if(fx==1) memcpy(o,r,(size_t)sw); else for(int x=0;x<dw;x++) o[x]=r[x/fx]; }
  if(fy==1) return tmp;
  uint8_t*out=(uint8_t*)malloc((size_t)dw*dh); if(!out){ free(tmp); return 0; }
  for(int y=0;y<sh;y++){ const uint8_t*c=tmp+(size_t)y*dw,*u=tmp+(size_t)(y>0?y-1:0)*dw,*d=tmp+(size_t)(y+1<sh?y+1:sh-1)*dw;
    if(fy==2){ uint8_t*o0=out+(size_t)(2*y)*dw,*o1=o0+dw; for(int x=0;x<dw;x++){ o0[x]=(uint8_t)((3*c[x]+u[x]+1)>>2); o1[x]=(uint8_t)((3*c[x]+d[x]+2)>>2); } }
    else for(int k=0;k<fy;k++) memcpy(out+(size_t)(y*fy+k)*dw,c,(size_t)dw); }
  free(tmp); return out;
}
/* Decode a JPEG in memory. Returns 0 and *out = malloc'd RGB888 (w*h*3), or -1 (corrupt/unsupported), -2 (progressive). */
static inline int mdj_jpeg_decode(const uint8_t*data,long n,uint8_t**out,int*w,int*h){
  mdj_jpeg_t J; memset(&J,0,sizeof J); mdj_jpeg_t*j=&J; j->p=data; j->end=data+(n>0?n:0); *out=0; *w=*h=0;
  if(n<4||data[0]!=0xFF||data[1]!=0xD8) return -1; j->p+=2;
  int done=0, rc=-1, comps_done=0, after_scan=0;
  while(!done&&j->p<j->end){ after_scan=0;
    uint8_t m=jp_u8(j); if(m!=0xFF) continue; while(j->p<j->end&&*j->p==0xFF) j->p++; m=jp_u8(j);
    if(m==0xD8||(m>=0xD0&&m<=0xD7)||m==0x01||m==0) continue;
    if(m==0xD9) break;
    uint16_t len=jp_u16(j); if(len<2) break; const uint8_t*seg=j->p; const uint8_t*segend=seg+len-2; if(segend>j->end) segend=j->end;
    if(m==0xDB){ while(j->p<segend){ int pq=jp_u8(j); int id=pq&3; for(int k=0;k<64;k++) j->qt[id][k]=(pq>>4)?jp_u16(j):jp_u8(j); j->qt_ok[id]=1; } }
    else if(m==0xC4){ while(j->p<segend){ int tc=jp_u8(j); mdj_jhuff_t*t=(tc>>4)?&j->ha[tc&3]:&j->hd[tc&3]; memset(t,0,sizeof *t); int tot=0; for(int l=1;l<=16;l++){ t->bits[l]=jp_u8(j); tot+=t->bits[l]; } if(tot>256){ jp_free(j); return -1; } for(int i=0;i<tot;i++) t->vals[i]=jp_u8(j); if(jp_huff_build(t)<0){ jp_free(j); return -1; } } }
    else if(m==0xDD){ j->restart=jp_u16(j); }
    else if(m==0xC0||m==0xC1||m==0xC2||m==0xC3||(m>=0xC5&&m<=0xC7)||(m>=0xC9&&m<=0xCB)||(m>=0xCD&&m<=0xCF)){
      if(m!=0xC0&&m!=0xC1){ jp_free(j); return m==0xC2?-2:-1; }
      int prec=jp_u8(j); j->h=jp_u16(j); j->w=jp_u16(j); j->ncomp=jp_u8(j);
      if(prec!=8||j->w<1||j->h<1||j->w>4096||j->h>4096||(j->ncomp!=1&&j->ncomp!=3)){ jp_free(j); return -1; }
      j->hmax=j->vmax=1;
      for(int i=0;i<j->ncomp;i++){ mdj_jcomp_t*c=&j->c[i]; c->id=jp_u8(j); int hv=jp_u8(j); c->h=hv>>4; c->v=hv&15; c->tq=jp_u8(j)&3; if(c->h<1||c->h>4||c->v<1||c->v>4){ jp_free(j); return -1; } if(c->h>j->hmax) j->hmax=c->h; if(c->v>j->vmax) j->vmax=c->v; }
      if(j->ncomp==1){ j->c[0].h=j->c[0].v=1; j->hmax=j->vmax=1; }
      j->mcux=(j->w+8*j->hmax-1)/(8*j->hmax); j->mcuy=(j->h+8*j->vmax-1)/(8*j->vmax);
      for(int i=0;i<j->ncomp;i++){ mdj_jcomp_t*c=&j->c[i]; c->bw=j->mcux*c->h; c->bh=j->mcuy*c->v; c->pw=c->bw*8; c->ph=c->bh*8;
        if((long)c->pw*c->ph>64L*1024*1024){ jp_free(j); return -1; } c->plane=(uint8_t*)malloc((size_t)c->pw*c->ph); if(!c->plane){ jp_free(j); return -1; } memset(c->plane,128,(size_t)c->pw*c->ph); }
      j->sof_seen=1;
    }
    else if(m==0xDA){
      if(!j->sof_seen){ jp_free(j); return -1; }
      int ns=jp_u8(j); if(ns<1||ns>3){ jp_free(j); return -1; }
      mdj_jcomp_t*sc[3]; int nsc=0;
      for(int i=0;i<ns;i++){ int cid=jp_u8(j), tt=jp_u8(j); for(int k=0;k<j->ncomp&&nsc<3;k++) if(j->c[k].id==cid){ j->c[k].td=tt>>4; j->c[k].ta=tt&15; sc[nsc++]=&j->c[k]; } }
      jp_u8(j); jp_u8(j); jp_u8(j);   /* Ss, Se, Ah/Al */
      if(nsc!=ns){ jp_free(j); return -1; }
      for(int i=0;i<nsc;i++){ if(!j->hd[sc[i]->td&3].ok||!j->ha[sc[i]->ta&3].ok||!j->qt_ok[sc[i]->tq]){ jp_free(j); return -1; } }
      j->p=segend; jp_reset_bits(j); for(int i=0;i<3;i++) j->c[i].dc=0;
      if(nsc==1){   /* non-interleaved: one block per MCU, component's own block grid (ceil(w*h_i/hmax/8)) */
        mdj_jcomp_t*c=sc[0]; int bw=(j->w*c->h/j->hmax+7)/8, bh=(j->h*c->v/j->vmax+7)/8; int todo=0;
        for(int by=0;by<bh;by++) for(int bx=0;bx<bw;bx++){
          if(j->restart&&todo==j->restart){ todo=0; jp_reset_bits(j); while(j->p<j->end&&*j->p==0xFF) j->p++; if(j->p<j->end&&(*j->p&0xF8)==0xD0) j->p++; c->dc=0; }
          jp_block(j,c,c->plane+(by*8)*c->pw+bx*8,c->pw); todo++; }
      } else {
        int todo=0;
        for(int my=0;my<j->mcuy;my++) for(int mx=0;mx<j->mcux;mx++){
          if(j->restart&&todo==j->restart){ todo=0; jp_reset_bits(j); while(j->p<j->end&&*j->p==0xFF) j->p++; if(j->p<j->end&&(*j->p&0xF8)==0xD0) j->p++; for(int i=0;i<nsc;i++) sc[i]->dc=0; }
          for(int i=0;i<nsc;i++){ mdj_jcomp_t*c=sc[i]; for(int v=0;v<c->v;v++) for(int hh=0;hh<c->h;hh++) jp_block(j,c,c->plane+((my*c->v+v)*8)*c->pw+(mx*c->h+hh)*8,c->pw); }
          todo++; }
      }
      /* skip to the next marker */
      while(j->p<j->end){ if(*j->p==0xFF&&j->p+1<j->end&&j->p[1]!=0&&!(j->p[1]>=0xD0&&j->p[1]<=0xD7)) break; j->p++; }
      comps_done+=nsc; rc=0; after_scan=1; if(comps_done>=j->ncomp) done=1;
    }
    else { /* APPn, COM, DNL, etc. */ }
    if(!done&&!after_scan) j->p=segend;
  }
  if(rc!=0||!j->sof_seen){ jp_free(j); return rc==0?-1:rc; }
  /* colour convert / upsample into RGB888 */
  uint8_t*rgb=(uint8_t*)malloc((size_t)j->w*j->h*3); if(!rgb){ jp_free(j); return -1; }
  const uint8_t*Yp=j->c[0].plane; int ys=j->c[0].pw;
  if(j->ncomp==1){ for(int y=0;y<j->h;y++){ uint8_t*o=rgb+(size_t)y*j->w*3; const uint8_t*Y=Yp+(size_t)y*ys; for(int x=0;x<j->w;x++){ o[x*3]=o[x*3+1]=o[x*3+2]=Y[x]; } } }
  else {
    uint8_t*up[2]={0,0}; const uint8_t*C[2]; int cs[2];
    for(int i=0;i<2;i++){ mdj_jcomp_t*c=&j->c[i+1]; int fx=j->hmax/c->h, fy=j->vmax/c->v;
      if(fx*c->h!=j->hmax||fy*c->v!=j->vmax||fx<1||fy<1){ free(rgb); for(int k=0;k<2;k++) free(up[k]); jp_free(j); return -1; }
      if(fx==1&&fy==1){ C[i]=c->plane; cs[i]=c->pw; } else { up[i]=jp_upsample(c->plane,c->pw,c->ph,fx,fy); if(!up[i]){ free(rgb); free(up[0]); jp_free(j); return -1; } C[i]=up[i]; cs[i]=c->pw*fx; } }
    for(int y=0;y<j->h;y++){ uint8_t*o=rgb+(size_t)y*j->w*3; const uint8_t*Y=Yp+(size_t)y*ys,*Cb=C[0]+(size_t)y*cs[0],*Cr=C[1]+(size_t)y*cs[1];
      for(int x=0;x<j->w;x++){ int yy=Y[x]<<16, cb=Cb[x]-128, cr=Cr[x]-128;
        o[x*3]=jp_clamp((yy+91881*cr+32768)>>16); o[x*3+1]=jp_clamp((yy-22554*cb-46802*cr+32768)>>16); o[x*3+2]=jp_clamp((yy+116130*cb+32768)>>16); } }
    free(up[0]); free(up[1]);
  }
  jp_free(j); *out=rgb; *w=j->w; *h=j->h; return 0;
}

/* box-filter scale RGB888 (sw x sh) to RGB565 (dw x dh); dst stride in pixels */
static inline uint16_t mdj_jpeg_565(int r,int g,int b){ return (uint16_t)(((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3)); }
static inline void mdj_img_scale_565(const uint8_t*src,int sw,int sh,uint16_t*dst,int dw,int dh,int dstride){
  if(sw<=0||sh<=0||dw<=0||dh<=0) return;
  if(sw>4096||sh>4096||dw>4096||dh>4096) return;   /* 32-bit products below */
  for(int y=0;y<dh;y++){ int y0=(int)((uint32_t)y*(uint32_t)sh/(uint32_t)dh), y1=(int)((uint32_t)(y+1)*(uint32_t)sh/(uint32_t)dh); if(y1<=y0) y1=y0+1; if(y1>sh) y1=sh;
    for(int x=0;x<dw;x++){ int x0=(int)((uint32_t)x*(uint32_t)sw/(uint32_t)dw), x1=(int)((uint32_t)(x+1)*(uint32_t)sw/(uint32_t)dw); if(x1<=x0) x1=x0+1; if(x1>sw) x1=sw;
      uint32_t r=0,g=0,b=0,n=0; for(int yy=y0;yy<y1;yy++){ const uint8_t*p=src+((size_t)yy*sw+x0)*3; for(int xx=x0;xx<x1;xx++){ r+=p[0]; g+=p[1]; b+=p[2]; p+=3; n++; } }
      dst[y*dstride+x]=mdj_jpeg_565((int)(r/n),(int)(g/n),(int)(b/n)); } }
}
#endif
