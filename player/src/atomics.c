/* ARMv5 (ARM926EJ-S) has no native atomic instructions; this single-threaded helper
 * only needs these symbols to satisfy the linker. asm-labels avoid the builtin clash. */
#include <stdint.h>
uint8_t  a1(volatile void*p,uint8_t v)  __asm__("__sync_lock_test_and_set_1");
uint8_t  a1(volatile void*p,uint8_t v){ volatile uint8_t*q=p; uint8_t o=*q; *q=v; return o; }
uint16_t a2(volatile void*p,uint16_t v) __asm__("__sync_lock_test_and_set_2");
uint16_t a2(volatile void*p,uint16_t v){ volatile uint16_t*q=p; uint16_t o=*q; *q=v; return o; }
uint32_t a4(volatile void*p,uint32_t v) __asm__("__sync_lock_test_and_set_4");
uint32_t a4(volatile void*p,uint32_t v){ volatile uint32_t*q=p; uint32_t o=*q; *q=v; return o; }
uint8_t  c1(volatile void*p,uint8_t c,uint8_t n)  __asm__("__sync_val_compare_and_swap_1");
uint8_t  c1(volatile void*p,uint8_t c,uint8_t n){ volatile uint8_t*q=p; uint8_t o=*q; if(o==c)*q=n; return o; }
uint16_t c2(volatile void*p,uint16_t c,uint16_t n) __asm__("__sync_val_compare_and_swap_2");
uint16_t c2(volatile void*p,uint16_t c,uint16_t n){ volatile uint16_t*q=p; uint16_t o=*q; if(o==c)*q=n; return o; }
uint32_t c4(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_val_compare_and_swap_4");
uint32_t c4(volatile void*p,uint32_t c,uint32_t n){ volatile uint32_t*q=p; uint32_t o=*q; if(o==c)*q=n; return o; }
_Bool b1(volatile void*p,uint8_t c,uint8_t n) __asm__("__sync_bool_compare_and_swap_1");
_Bool b1(volatile void*p,uint8_t c,uint8_t n){ volatile uint8_t*q=p; if(*q==c){*q=n;return 1;}return 0; }
_Bool b4(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_bool_compare_and_swap_4");
_Bool b4(volatile void*p,uint32_t c,uint32_t n){ volatile uint32_t*q=p; if(*q==c){*q=n;return 1;}return 0; }
uint32_t f4(volatile void*p,uint32_t v) __asm__("__sync_fetch_and_add_4");
uint32_t f4(volatile void*p,uint32_t v){ volatile uint32_t*q=p; uint32_t o=*q; *q=o+v; return o; }
void sy(void) __asm__("__sync_synchronize");
void sy(void){}

/* ---- memcpy / memmove / memset ----
 * zig 0.17's compiler_rt resolves these to its byte-at-a-time "small" versions in a -Os static link
 * (6 instructions per byte; measured at 8 % of a playback session's instructions — FINDINGS
 * Addendum 29). An object file beats an archive member, so these word-wise versions take over in
 * every binary that links atomics.c. no_builtin keeps clang from turning the loops back into
 * calls to themselves. Same alignment of src and dst is the common case here (PCM blocks, pixel
 * rows, structs); mismatched alignment falls back to bytes. */
#if defined(__arm__) && defined(__clang__)
#include <stddef.h>
typedef uint32_t __attribute__((__may_alias__)) mdj_w32;
__attribute__((no_builtin)) void* memcpy(void*restrict d,const void*restrict s,size_t n){
  unsigned char*dp=d; const unsigned char*sp=s;
  if(n>=16&&((((uintptr_t)dp^(uintptr_t)sp)&3)==0)){
    while(((uintptr_t)dp&3)&&n){ *dp++=*sp++; n--; }
    mdj_w32*dw=(mdj_w32*)dp; const mdj_w32*sw=(const mdj_w32*)sp;
    while(n>=32){ dw[0]=sw[0]; dw[1]=sw[1]; dw[2]=sw[2]; dw[3]=sw[3]; dw[4]=sw[4]; dw[5]=sw[5]; dw[6]=sw[6]; dw[7]=sw[7]; dw+=8; sw+=8; n-=32; }
    while(n>=4){ *dw++=*sw++; n-=4; }
    dp=(unsigned char*)dw; sp=(const unsigned char*)sw; }
  while(n--) *dp++=*sp++;
  return d;
}
__attribute__((no_builtin)) void* memmove(void*d,const void*s,size_t n){
  unsigned char*dp=d; const unsigned char*sp=s;
  if(dp==sp||!n) return d;
  if(dp<sp||dp>=sp+n){                                   /* forward copy is safe */
    if(n>=16&&((((uintptr_t)dp^(uintptr_t)sp)&3)==0)){
      while(((uintptr_t)dp&3)&&n){ *dp++=*sp++; n--; }
      mdj_w32*dw=(mdj_w32*)dp; const mdj_w32*sw=(const mdj_w32*)sp;
      while(n>=32){ dw[0]=sw[0]; dw[1]=sw[1]; dw[2]=sw[2]; dw[3]=sw[3]; dw[4]=sw[4]; dw[5]=sw[5]; dw[6]=sw[6]; dw[7]=sw[7]; dw+=8; sw+=8; n-=32; }
      while(n>=4){ *dw++=*sw++; n-=4; }
      dp=(unsigned char*)dw; sp=(const unsigned char*)sw; }
    while(n--) *dp++=*sp++;
    return d; }
  dp+=n; sp+=n;                                           /* overlapping, dst above src: copy backwards */
  if(n>=16&&((((uintptr_t)dp^(uintptr_t)sp)&3)==0)){
    while(((uintptr_t)dp&3)&&n){ *--dp=*--sp; n--; }
    mdj_w32*dw=(mdj_w32*)dp; const mdj_w32*sw=(const mdj_w32*)sp;
    while(n>=32){ dw-=8; sw-=8; dw[7]=sw[7]; dw[6]=sw[6]; dw[5]=sw[5]; dw[4]=sw[4]; dw[3]=sw[3]; dw[2]=sw[2]; dw[1]=sw[1]; dw[0]=sw[0]; n-=32; }
    while(n>=4){ *--dw=*--sw; n-=4; }
    dp=(unsigned char*)dw; sp=(const unsigned char*)sw; }
  while(n--) *--dp=*--sp;
  return d;
}
__attribute__((no_builtin)) void* memset(void*d,int c,size_t n){
  unsigned char*dp=d; unsigned char b=(unsigned char)c;
  if(n>=16){ uint32_t w=b|((uint32_t)b<<8); w|=w<<16;
    while(((uintptr_t)dp&3)&&n){ *dp++=b; n--; }
    mdj_w32*dw=(mdj_w32*)dp;
    while(n>=32){ dw[0]=w; dw[1]=w; dw[2]=w; dw[3]=w; dw[4]=w; dw[5]=w; dw[6]=w; dw[7]=w; dw+=8; n-=32; }
    while(n>=4){ *dw++=w; n-=4; }
    dp=(unsigned char*)dw; }
  while(n--) *dp++=b;
  return d;
}
#endif /* __arm__ && __clang__ */
