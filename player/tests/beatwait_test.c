/* beatwait_test — the Pro DJ Link beat thread sleeps between beats whatever its wait returns (src/mdj_plnet.h, FINDINGS Addendum 75).
 * On the third test player the thread never slept: the box's 2.6.31 ARM kernel has no ppoll (its sys_call_table sends 336 to
 * sys_ni_syscall; ARM wired ppoll in 2.6.32), musl's ppoll took that call and returned -1/ENOSYS at once, and the thread, which
 * ignored the result, went round its loop without blocking: ~60 % of the unit's CPU, the decoder starved, the sound stuttered.
 * This test stands in for the box's kernel: ppoll is defined here to fail as it does there (-1, ENOSYS, at once), so a thread that
 * still waits in ppoll spins here as it did on the unit. Then the thread's own wait is made to fail or to return at once
 * (MDJ_PLNET_SELECT: ENOSYS, EINTR, EBADF, 0 before its time): it must still sleep — about one look a millisecond at most — and
 * every beat must still leave on time. Each wait's end is counted by its reason (by a post, at its time, early, failed).
 * What the thread costs is its own CPU clock (pthread_getcpuclockid), over an idle 300 ms and over beats. Ports 53000-53002 send to
 * 54000-54002 on loopback.
 *   usage: beatwait_test [--no-timing]   (--no-timing: the beats' times are printed, not checked — the ARM build under qemu-arm; the
 *          CPU and the counts are checked either way) */
#define _GNU_SOURCE 1
#include <poll.h>
#include <signal.h>
#include <sys/select.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
static int sel_mode, timing=1;                 /* 0: the real select; 1: -1 ENOSYS; 2: -1 EINTR; 3: -1 EBADF; 4: 0 at once (all at once) */
static long sel_calls, ppoll_calls;
/* the box's kernel (2.6.31, ARM): syscall 336 is sys_ni_syscall, so musl's ppoll returns -1 with errno ENOSYS without waiting */
int ppoll(struct pollfd*fds,nfds_t nfds,const struct timespec*to,const sigset_t*mask){ (void)fds; (void)nfds; (void)to; (void)mask;
  __atomic_add_fetch(&ppoll_calls,1,__ATOMIC_RELAXED); errno=ENOSYS; return -1; }
static int test_select(int nfds,fd_set*rd,struct timeval*tv) __attribute__((unused));   /* (unused by an mdj_plnet.h that waits in ppoll) */
#define MDJ_PLNET_SELECT(nfds,rd,tv) test_select((nfds),(rd),(tv))
#include "mdj_plnet.h"
static int test_select(int nfds,fd_set*rd,struct timeval*tv){ __atomic_add_fetch(&sel_calls,1,__ATOMIC_RELAXED);
  switch(__atomic_load_n(&sel_mode,__ATOMIC_RELAXED)){ case 1: errno=ENOSYS; return -1; case 2: errno=EINTR; return -1; case 3: errno=EBADF; return -1;
    case 4: return 0; default: return select(nfds,rd,0,0,tv); } }
static int fails=0;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
#define TCHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else if(!timing) printf("  (late) " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
enum { BA=53000, BB=54000 };
static int64_t cpu_us(mdj_plnet_t*n){ clockid_t c; struct timespec t; if(!n->have_th||pthread_getcpuclockid(n->th,&c)||clock_gettime(c,&t)) return -1; return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
static long calls(void){ return __atomic_load_n(&sel_calls,__ATOMIC_RELAXED)+__atomic_load_n(&ppoll_calls,__ATOMIC_RELAXED); }
static int wait_rx(mdj_plnet_t*n,int k,uint8_t*buf,int64_t*t,int ms){ uint32_t ip; int64_t until=mdj_plnet_mono_us()+ms*1000ll;
  while(mdj_plnet_mono_us()<until){ int r=mdj_plnet_rx(n,k,buf,MDJ_PL_MAXPKT,&ip,t); if(r>0) return r; usleep(200); } return 0; }
static int beat(uint8_t*o,int no){ mdj_pl_beat_t b; memset(&b,0,sizeof b); b.dev=1; b.beat_in_bar=(uint8_t)(no%4+1); b.next_beat=468; b.pitch=0x100000; b.bpm100=12800; return mdj_pl_enc_beat(o,"beatwait test",&b); }
/* idle for ms: the thread's CPU time over it (us) and its waits (calls of select and ppoll) */
static void idle(mdj_plnet_t*n,int ms,int64_t*cpu,long*nw){ int64_t c0=cpu_us(n); long w0=calls(); usleep((useconds_t)ms*1000); *cpu=cpu_us(n)-c0; *nw=calls()-w0; }
/* k beats posted 20..20+k-1 ms ahead, one after another: how many arrived, their median and worst distance from their time (us) */
static int beats(mdj_plnet_t*A,mdj_plnet_t*B,int k,int64_t*med,int64_t*worst){ uint8_t o[MDJ_PL_MAXPKT], in[MDJ_PL_MAXPKT]; int64_t d[16], t; int got=0; *worst=0;
  for(int i=0;i<k&&i<16;i++){ int64_t due=mdj_plnet_mono_us()+20000+i*1000; int n=beat(o,i); mdj_plnet_beat_post(A,o,n,due);
    if(wait_rx(B,1,in,&t,200)==n){ int64_t x=t-due; if(x<0) x=-x; d[got++]=x; if(x>*worst) *worst=x; } }
  for(int i=0;i<got;i++) for(int j=i+1;j<got;j++) if(d[j]<d[i]){ int64_t x=d[i]; d[i]=d[j]; d[j]=x; }
  *med=got?d[(got-1)/2]:-1; return got; }
#ifdef MDJ_PLNET_WAIT_COUNTS
#define W(f) MDJ_PLNET_GET(A.f)
#endif

int main(int argc,char**argv){
  if(argc>1&&!strcmp(argv[1],"--no-timing")) timing=0;
  mdj_plnet_t A,B; int64_t cpu, med, worst; long nw;
  CHECK(mdj_plnet_open(&A,BA,BB)==0&&mdj_plnet_open(&B,BB,BA)==0,"A on %d-%d sends to B on %d-%d",BA,BA+2,BB,BB+2);
  MDJ_PLNET_SET(A.bcast,0x7f000001u); MDJ_PLNET_SET(B.bcast,0x7f000001u);
  CHECK(mdj_plnet_start_beats(&A)==0&&cpu_us(&A)>=0,"the beat thread starts, its CPU clock readable");
  usleep(50000);
  printf("[1] the box's kernel: ppoll fails at once with ENOSYS (2.6.31's ARM table), select works\n");
  idle(&A,300,&cpu,&nw);
  CHECK(cpu<15000&&nw<=3,"idle 300 ms, nothing posted: the thread sleeps (%lld us of CPU, %ld wait call(s); spinning on ppoll's failure it took the whole 300 ms)",(long long)cpu,nw);
  CHECK(__atomic_load_n(&ppoll_calls,__ATOMIC_RELAXED)==0,"... and never calls ppoll, which the box's kernel lacks (%ld calls)",__atomic_load_n(&ppoll_calls,__ATOMIC_RELAXED));
  { int64_t c0=cpu_us(&A), t0=mdj_plnet_mono_us(); int got=beats(&A,&B,10,&med,&worst); int64_t c=cpu_us(&A)-c0, el=mdj_plnet_mono_us()-t0;
    TCHECK(got==10&&med<1000&&worst<5000,"10 beats posted 20-29 ms ahead: %d arrived, median %lld us, worst %lld us from their times",got,(long long)med,(long long)worst);
    CHECK(got==10&&c*10<el,"... the thread slept between them: %lld us of CPU in %lld us",(long long)c,(long long)el); }
#ifdef MDJ_PLNET_WAIT_COUNTS
  CHECK(W(w_post)>=10&&W(w_timeout)==10&&W(w_early)==0&&W(w_failed)==0,"its waits, by why they ended: %u by a post (each post wakes it), %u at their time (one a beat), %u early, %u failed",
        W(w_post),W(w_timeout),W(w_early),W(w_failed));
#else
  CHECK(0,"its waits are counted by why they ended (this mdj_plnet.h counts nothing)");
#endif
  static const struct { int mode, err; const char*what; } F[]={{1,ENOSYS,"-1 with ENOSYS (a call the kernel lacks)"},{2,EINTR,"-1 with EINTR (a signal)"},{3,EBADF,"-1 with EBADF"},{4,0,"0 before its time"}};
  for(unsigned f=0;f<sizeof F/sizeof *F;f++){
    printf("[%u] the wait itself returns at once: %s\n",f+2,F[f].what);
#ifdef MDJ_PLNET_WAIT_COUNTS
    uint32_t e0=W(w_early), f0=W(w_failed), t0=W(w_timeout);
#endif
    __atomic_store_n(&sel_mode,F[f].mode,__ATOMIC_RELAXED); mdj_plnet_beat_post(&A,0,0,0); usleep(20000);   /* (a cancel wakes it from the real wait it sleeps in) */
    idle(&A,300,&cpu,&nw);
    CHECK(cpu<75000&&nw>=50&&nw<=480,"idle 300 ms: the thread still sleeps between looks (%lld us of CPU, %ld looks: about one a millisecond, never a loop on the immediate return)",(long long)cpu,nw);
    int got=beats(&A,&B,5,&med,&worst);
    TCHECK(got==5&&med<1500&&worst<5000,"5 beats posted 20-24 ms ahead: %d arrived, median %lld us, worst %lld us from their times",got,(long long)med,(long long)worst);
#ifdef MDJ_PLNET_WAIT_COUNTS
    if(F[f].mode==4) CHECK(W(w_early)>e0+50&&W(w_failed)==f0&&W(w_timeout)==t0,"counted as early (%u more), not failed, not at their time",W(w_early)-e0);
    else CHECK(W(w_failed)>f0+50&&W(w_early)==e0&&W(w_timeout)==t0&&W(w_errno)==F[f].err,"counted as failed (%u more), the last error kept (%s)",W(w_failed)-f0,strerror(W(w_errno)));
#else
    CHECK(0,"counted by why it ended (this mdj_plnet.h counts nothing)");
#endif
  }
  printf("[6] the real wait again\n");
  __atomic_store_n(&sel_mode,0,__ATOMIC_RELAXED); mdj_plnet_beat_post(&A,0,0,0); usleep(20000);
  idle(&A,300,&cpu,&nw);
  CHECK(cpu<15000&&nw<=3,"idle 300 ms: asleep in the wait again (%lld us of CPU, %ld wait call(s))",(long long)cpu,nw);
  { int got=beats(&A,&B,5,&med,&worst); TCHECK(got==5&&med<1000&&worst<5000,"5 beats: %d arrived, median %lld us, worst %lld us",got,(long long)med,(long long)worst); }
  printf("[7] close while the wait fails: the thread is joined at once\n");
  __atomic_store_n(&sel_mode,1,__ATOMIC_RELAXED); mdj_plnet_beat_post(&A,0,0,0); usleep(20000);
  { int64_t t0=mdj_plnet_mono_us(); mdj_plnet_close(&A); int64_t d=mdj_plnet_mono_us()-t0;
    CHECK(!A.have_th&&A.wake[0]<0&&d<100000,"closed in %lld us",(long long)d); }
  mdj_plnet_close(&B);
  printf(fails?"FAILED: %d failure(s)\n":"PASSED: %d failure(s)\n",fails); return fails?1:0;
}
