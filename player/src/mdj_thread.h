/* mdj_thread.h — every thread the player starts, with an explicit stack size (Addendum 54) and a signal stack of its own
 * (Addendum 58 review F30).
 *
 * Why: zig's linker writes a 16 MiB stack size into PT_GNU_STACK, and musl turns that into the default stack of every
 * pthread started with no attributes (capped at 8 MiB). The device path calls mlockall(MCL_CURRENT|MCL_FUTURE)
 * (Addendum 51), and mlock makes every page of a writable mapping resident: the audio thread and the LINK file server,
 * started before that call, held 8 MiB of RAM each on any kernel, and a thread started after it does on kernels newer than
 * the box's 2.6.31 (which faults such a stack in as it is used). Measured with painted stacks under qemu-arm (verify.sh §8,
 * tests/stack_paint.h): the sim's main thread, which runs the track load, the decoder and the deck render all at once (the
 * render's 32 KB staging block, the load's 32 KB scan window, a FLAC re-open), reaches 57 KB in this build — 90 KB in an
 * earlier build of this addendum, whose rate check stacked a second 33 KB open on the load's 36 KB frame; the LINK server
 * 20 KB, its library job 3 KB; the decoder and audio threads each run a part of the first. MDJ_THREAD_STACK is more than
 * twice the worst seen; the gate measures every build and fails if any path reaches half of it.
 *
 *   mdj_thread_start(&th, fn, arg)   pthread_create with MDJ_THREAD_STACK; 0 or an errno value, as pthread_create
 *
 * The signal stack: a thread that runs out of stack takes a SIGSEGV that the kernel cannot deliver on that stack, and the
 * process dies without running the crash handler, which mutes the outputs (mdj_output.h, AUD-7). So the thread maps
 * MDJ_ALTSTACK bytes and makes them its alternate signal stack before fn runs, and unmaps them when fn returns. A new
 * thread starts without one, since sigaltstack is per thread. The crash handler is installed SA_ONSTACK, and the main
 * thread gets its stack when the handler is installed. The mapping is made as the thread starts, never in its loop
 * (SAFETY D5: the audio thread has it before it turns real-time). A stack already in place (a sanitizer's) is kept. One
 * that cannot be mapped is not fatal: a stack overflow on that thread then dies unmuted, as before. MDJ_ALTSTACK holds the
 * kernel's signal frame and the handler's few calls many times over: musl's ARM MINSIGSTKSZ is 2 KiB and SIGSTKSZ 8 KiB,
 * and the x86-64 host of the gate container asked 3.3 KiB (AT_MINSIGSTKSZ). The device's mlockall pins it, 16 KiB a
 * thread.
 *
 * No other file may call pthread_create (verify.sh §5 checks it). MDJ_THREAD_CREATE is the hook tests/stack_paint.h
 * replaces to give each thread a painted stack; production builds never define it. */
#ifndef MDJ_THREAD_H
#define MDJ_THREAD_H
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>

#define MDJ_THREAD_STACK (256*1024)
#define MDJ_ALTSTACK (16*1024)
#ifndef MDJ_THREAD_CREATE
#define MDJ_THREAD_CREATE(t,attr,fn,arg,name) pthread_create(t,attr,fn,arg)
#endif

/* the calling thread's alternate signal stack: the mapping (for mdj_altstack_off), or 0 when one was in place already or
 * none could be set */
__attribute__((noinline,unused)) static void* mdj_altstack_on(void){
  stack_t ss;
  if(sigaltstack(0,&ss)==0&&!(ss.ss_flags&SS_DISABLE)) return 0;
  void*m=mmap(0,MDJ_ALTSTACK,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
  if(m==MAP_FAILED) return 0;
  memset(&ss,0,sizeof ss); ss.ss_sp=m; ss.ss_size=MDJ_ALTSTACK; ss.ss_flags=0;
  if(sigaltstack(&ss,0)!=0){ munmap(m,MDJ_ALTSTACK); return 0; }
  return m; }
static inline void mdj_altstack_off(void*m){
  if(!m) return;
  stack_t ss; memset(&ss,0,sizeof ss); ss.ss_flags=SS_DISABLE;
  if(sigaltstack(&ss,0)==0) munmap(m,MDJ_ALTSTACK); }
typedef struct { void*(*fn)(void*); void*arg; } mdj_thread_boot_t;
static inline void* mdj_thread_boot_(void*p){
  mdj_thread_boot_t b=*(mdj_thread_boot_t*)p; free(p);
  void*alt=mdj_altstack_on(); void*r=b.fn(b.arg); mdj_altstack_off(alt); return r; }
__attribute__((noinline,unused)) static int mdj_thread_start_(pthread_t*t,void*(*fn)(void*),void*arg,const char*name){
  (void)name; mdj_thread_boot_t*b=(mdj_thread_boot_t*)malloc(sizeof *b); if(!b) return ENOMEM;
  b->fn=fn; b->arg=arg;
  pthread_attr_t a; int r=pthread_attr_init(&a); if(r){ free(b); return r; }
  r=pthread_attr_setstacksize(&a,MDJ_THREAD_STACK);
  if(!r) r=MDJ_THREAD_CREATE(t,&a,mdj_thread_boot_,b,name);
  pthread_attr_destroy(&a);
  if(r) free(b);                                                 /* not started: the boot record is still ours */
  return r;
}
#define mdj_thread_start(t,fn,arg) mdj_thread_start_((t),(fn),(arg),#fn)
#endif
