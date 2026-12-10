/* atomics_mt.c — the player's __sync_* helpers, ATOMIC (Addendum 55): the player, and every ARM build of its code the tests
 * run, links this file instead of atomics.c, and so does mdj_probe (Sander's decision, 2026-11-13).
 * ARMv5 (ARM926EJ-S) has no atomic instruction, so the compiler turns what needs one into calls of __sync_* helpers: in the
 * player, the acquire loads and release stores of the output clock's and the beat mailbox's seqlocks (Addendum 55) and, in
 * zig 0.17's C library, malloc's lock (heap.SmpAllocator.Thread.lock: a 1-byte compare-and-swap). atomics.c answers those
 * calls with a plain load, compare and store: right for one thread, not for several — a thread preempted between its load
 * and its store wipes what another wrote in between: an "acquire load" (a compare-and-swap of 0 with 0) can store a stale 0
 * over a word the audio thread has just published, and two threads can hold malloc's lock at once. Here every helper is a
 * loop on the kernel's user helper __kuser_cmpxchg (0xffff0fc0, Linux 2.6.12 on; on a uniprocessor the kernel restarts it
 * when it is interrupted, so it is atomic against any preemption) — the helper musl's own locks use on this core, and
 * whose absence stops a musl program at start-up, before any of this runs. 1- and 2-byte operations work on the aligned word
 * that holds them. __sync_synchronize is __kuser_memory_barrier (0xffff0fa0), called as musl calls it: when the helper
 * page's version word says it is there (3 and up: 2.6.15 on; the unit's 2.6.31 has 3), a compiler barrier otherwise (a
 * uniprocessor needs no more). qemu-user implements the helpers, so tests/atomics_test.c checks these under emulation,
 * with threads that really run in parallel. In mdj_probe, the ring's __sync_synchronize (four calls a round) and zig's
 * allocator in its malloc check reach these on the unit before the player ever runs. atomics.c stays for the programs whose
 * threads share nothing through these helpers (mdj_netd forks; the input and output tests have one thread); the word-wise
 * memcpy, memmove and memset at the end are atomics.c's, copied unchanged. */
#include <stdint.h>
#if defined(__arm__)
typedef int (mdj_kcas_t)(int oldval,int newval,volatile int*ptr);        /* 0 = *ptr was oldval and is newval now */
#define mdj_kcas (*(mdj_kcas_t*)0xffff0fc0)
typedef void (mdj_kmb_t)(void);
#define mdj_kmb (*(mdj_kmb_t*)0xffff0fa0)
/* The compiler calls these with a 1- or 2-byte value in a register whose upper bits it does not clear (an expected 0xff
 * arrives as 0xffffffff, o + 1 as 0x100 — seen in its output), while a uint8_t or uint16_t parameter is one the callee may
 * take as already cleared. So every value parameter here is a full uint32_t, masked before use, and every result comes back
 * zero-extended, as the callers assume (they compare it with a zero-extending load). atomics_test checks both ways in. */
static uint32_t mdj_cas_field(volatile uint32_t*w,unsigned sh,uint32_t mask,uint32_t cmp,uint32_t nv){   /* the old value of the field */
  cmp&=mask; nv&=mask;
  for(;;){ uint32_t cur=*w, old=(cur>>sh)&mask; if(old!=cmp) return old;
    if(!mdj_kcas((int)cur,(int)((cur&~(mask<<sh))|(nv<<sh)),(volatile int*)w)) return old; } }   /* (another writer of the word: again) */
static uint32_t mdj_xchg_field(volatile uint32_t*w,unsigned sh,uint32_t mask,uint32_t nv){
  nv&=mask;
  for(;;){ uint32_t cur=*w; if(!mdj_kcas((int)cur,(int)((cur&~(mask<<sh))|(nv<<sh)),(volatile int*)w)) return (cur>>sh)&mask; } }
static uint32_t mdj_add_word(volatile uint32_t*w,uint32_t v){
  for(;;){ uint32_t cur=*w; if(!mdj_kcas((int)cur,(int)(cur+v),(volatile int*)w)) return cur; } }
#define W(p) ((volatile uint32_t*)((uintptr_t)(p)&~(uintptr_t)3))
#define SH(p) ((unsigned)(((uintptr_t)(p)&3)*8))                         /* (little-endian: the i.MX23) */
uint32_t a1(volatile void*p,uint32_t v) __asm__("__sync_lock_test_and_set_1");
uint32_t a1(volatile void*p,uint32_t v){ return mdj_xchg_field(W(p),SH(p),0xffu,v); }
uint32_t a2(volatile void*p,uint32_t v) __asm__("__sync_lock_test_and_set_2");
uint32_t a2(volatile void*p,uint32_t v){ return mdj_xchg_field(W(p),SH(p),0xffffu,v); }
uint32_t a4(volatile void*p,uint32_t v) __asm__("__sync_lock_test_and_set_4");
uint32_t a4(volatile void*p,uint32_t v){ return mdj_xchg_field((volatile uint32_t*)p,0,0xffffffffu,v); }
uint32_t c1(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_val_compare_and_swap_1");
uint32_t c1(volatile void*p,uint32_t c,uint32_t n){ return mdj_cas_field(W(p),SH(p),0xffu,c,n); }
uint32_t c2(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_val_compare_and_swap_2");
uint32_t c2(volatile void*p,uint32_t c,uint32_t n){ return mdj_cas_field(W(p),SH(p),0xffffu,c,n); }
uint32_t c4(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_val_compare_and_swap_4");
uint32_t c4(volatile void*p,uint32_t c,uint32_t n){ return mdj_cas_field((volatile uint32_t*)p,0,0xffffffffu,c,n); }
uint32_t b1(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_bool_compare_and_swap_1");
uint32_t b1(volatile void*p,uint32_t c,uint32_t n){ return mdj_cas_field(W(p),SH(p),0xffu,c,n)==(c&0xffu); }
uint32_t b2(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_bool_compare_and_swap_2");
uint32_t b2(volatile void*p,uint32_t c,uint32_t n){ return mdj_cas_field(W(p),SH(p),0xffffu,c,n)==(c&0xffffu); }
uint32_t b4(volatile void*p,uint32_t c,uint32_t n) __asm__("__sync_bool_compare_and_swap_4");
uint32_t b4(volatile void*p,uint32_t c,uint32_t n){ return mdj_cas_field((volatile uint32_t*)p,0,0xffffffffu,c,n)==c; }
uint32_t f4(volatile void*p,uint32_t v) __asm__("__sync_fetch_and_add_4");
uint32_t f4(volatile void*p,uint32_t v){ return mdj_add_word((volatile uint32_t*)p,v); }
void sy(void) __asm__("__sync_synchronize");
void sy(void){ if(*(volatile int*)0xffff0ffc>=3) mdj_kmb(); else __asm__ __volatile__("":::"memory"); }   /* helper version 3 (2.6.15 on) has the barrier; as musl */
#endif /* __arm__ */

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
