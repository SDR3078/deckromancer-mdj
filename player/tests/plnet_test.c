/* plnet_test — the Pro DJ Link sockets and the beat thread (mdj_plnet.h, Addendum 55) on the loopback interface: kernel receive times, and
 * beats that leave at the time they were posted for — replaced by an earlier one at once, cancelled, dropped when too late, sent at once
 * when a little late, and on time on the coarse-timer path too. Two instances in one process: A's ports 51000-51002 send to B's 52000-52002.
 * The thread's statistics of why a beat was late (the first unit's 8 of 20 later than 2 ms, FINDINGS Addendum 60): every beat sent
 * in the lateness histogram, a beat seen only past its time counted so and not as a wait, the waits and the clock read in a loop
 * on the coarse-timer path; and its scheduling as the kernel reports it for that thread (a nice value set on the thread's id from
 * outside is read back).
 * Also built with -fsanitize=thread by the gate: the mailbox between the main loop and the beat thread is race-free with no suppression.
 *   usage: plnet_test [--no-timing]   (--no-timing: the times are printed, not checked — the ThreadSanitizer build, slowed down, looks for races) */
#define _GNU_SOURCE 1
#include "mdj_plnet.h"
#include <stdio.h>
#include <stdlib.h>
static int fails=0, timing=1;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
#define TCHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else if(!timing) printf("  (late) " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
enum { BA=51000, BB=52000 };
/* wait up to ms for a datagram on B's port k; its arrival (kernel time) in *t, length returned (0: none) */
static int wait_rx(mdj_plnet_t*n,int k,uint8_t*buf,int64_t*t,int ms){ uint32_t ip; int64_t until=mdj_plnet_mono_us()+ms*1000ll;
  while(mdj_plnet_mono_us()<until){ int r=mdj_plnet_rx(n,k,buf,MDJ_PL_MAXPKT,&ip,t); if(r>0) return r; usleep(200); } return 0; }
static int beat(uint8_t*o,int no){ mdj_pl_beat_t b; memset(&b,0,sizeof b); b.dev=1; b.beat_in_bar=(uint8_t)(no%4+1); b.next_beat=468; b.pitch=0x100000; b.bpm100=12800; return mdj_pl_enc_beat(o,"plnet test",&b); }
static int beat_no(const uint8_t*p){ return p[0x5c]; }
static uint32_t hist_sum(mdj_plnet_t*n){ uint32_t s=0; for(int i=0;i<5;i++) s+=MDJ_PLNET_GET(n->lat_hist[i]); return s; }

int main(int argc,char**argv){
  if(argc>1&&!strcmp(argv[1],"--no-timing")) timing=0;
  mdj_plnet_t A,B; uint8_t o[MDJ_PL_MAXPKT],in[MDJ_PL_MAXPKT],in2[MDJ_PL_MAXPKT]; int64_t t;
  printf("[1] the sockets: three ports each, a datagram across with the kernel's receive time\n");
  CHECK(mdj_plnet_open(&A,BA,BB)==0&&mdj_plnet_open(&B,BB,BA)==0,"A on %d-%d, B on %d-%d",BA,BA+2,BB,BB+2);
  MDJ_PLNET_SET(A.bcast,0x7f000001u); MDJ_PLNET_SET(B.bcast,0x7f000001u);
  { mdj_plnet_t C; errno=0; int r=mdj_plnet_open(&C,BB,BA); int e=errno; if(r==0) mdj_plnet_close(&C);
    CHECK(r<0&&e==EADDRINUSE&&C.fd[0]<0&&C.fd[1]<0&&C.fd[2]<0&&C.wake[0]<0,"a second program on B's ports is refused (EADDRINUSE: no port sharing, which would hand it our unicast) and leaves nothing open"); }
  int n=mdj_pl_enc_hello(o,"plnet test"); { uint32_t ip; mdj_plnet_send(&A,2,0x7f000001u,o,n); usleep(100000); mdj_plnet_rx(&B,2,in,sizeof in,&ip,&t); }   /* a warm-up: the kernel turns
                                                                   receive stamping on through a deferred switch, and a datagram that beats it is stamped when read */
  int64_t t0=mdj_plnet_mono_us(); CHECK(mdj_plnet_send(&A,2,0x7f000001u,o,n)==0,"A sends to B's status port");
  usleep(20000); int64_t read_at=mdj_plnet_mono_us(); uint32_t ip=0; int r=mdj_plnet_rx(&B,2,in,sizeof in,&ip,&t);
  CHECK(r==n&&!memcmp(in,o,(size_t)n)&&ip==0x7f000001u,"B reads it whole, from 127.0.0.1");
  TCHECK(B.ts_missing==0&&t>=t0&&t<read_at-15000,"its time is the kernel's receive time (%lld us after the send, %lld us before the read 20 ms later), not the read's",(long long)(t-t0),(long long)(read_at-t));
  CHECK(mdj_plnet_rx(&B,2,in,sizeof in,&ip,&t)==0,"nothing more to read");
  printf("[2] the beat thread: a beat leaves at the time it was posted for (timer resolution %lld ns, spin %d us)\n",(long long)A.res_ns,A.spin_us);
  CHECK(mdj_plnet_start_beats(&A)==0,"the thread starts (through mdj_thread_start)");
  uint32_t h0[5]; for(int i=0;i<5;i++) h0[i]=MDJ_PLNET_GET(A.lat_hist[i]);
  { int64_t worst=0, d10[10]; int got=0;                                       /* (median within 1 ms, none past 5 ms: a busy build machine has hiccups the box will not) */
    for(int i=0;i<10;i++){ int64_t due=mdj_plnet_mono_us()+20000+i*1000; n=beat(o,i); mdj_plnet_beat_post(&A,o,n,due);
      int k=wait_rx(&B,1,in,&t,200); if(k==n&&beat_no(in)==i%4+1){ int64_t d=t-due; if(d<0) d=-d; d10[got++]=d; if(d>worst) worst=d; } }
    for(int i=0;i<got;i++) for(int j=i+1;j<got;j++) if(d10[j]<d10[i]){ int64_t x=d10[i]; d10[i]=d10[j]; d10[j]=x; }
    TCHECK(got==10&&d10[4]<1000&&worst<5000,"10 beats posted 20-29 ms ahead: all arrived, median %lld us, worst %lld us from their times",(long long)(got?d10[got/2-1]:-1),(long long)worst);
    uint32_t h[5]; for(int i=0;i<5;i++) h[i]=MDJ_PLNET_GET(A.lat_hist[i])-h0[i];
    CHECK(h[0]+h[1]+h[2]+h[3]+h[4]==MDJ_PLNET_GET(A.beats_sent),"the lateness histogram holds every beat sent: %u/%u/%u/%u/%u (<= 0.5/1/2/5/> 5 ms), %u sent",h[0],h[1],h[2],h[3],h[4],MDJ_PLNET_GET(A.beats_sent));
    TCHECK(MDJ_PLNET_GET(A.beats_sent)==10&&h[0]+h[1]>=5&&h[4]==0,"... all 10, most of them within 1 ms (as their median), none past 5 ms");
    TCHECK(MDJ_PLNET_GET(A.wake_n)==10,"each of the 10 slept until its time: 10 waits (%u), woken %u us late on average, at most %u",MDJ_PLNET_GET(A.wake_n),MDJ_PLNET_GET(A.wake_n)?MDJ_PLNET_GET(A.wake_sum_us)/MDJ_PLNET_GET(A.wake_n):0,MDJ_PLNET_GET(A.wake_max_us)); }
  { int64_t now=mdj_plnet_mono_us(); n=beat(o,1); mdj_plnet_beat_post(&A,o,n,now+80000); usleep(10000); n=beat(o,2); int64_t due=now+30000; mdj_plnet_beat_post(&A,o,n,due);
    int k=wait_rx(&B,1,in,&t,150); int k2=wait_rx(&B,1,in2,&t0,100);
    TCHECK(k==n&&beat_no(in)==3&&t-due<20000&&t-due>-1000&&k2==0,"a beat for +80 ms replaced by one for +30 ms: the second arrives at +30 ms (%+lld us: not held back to +80 ms), the first never",(long long)(t-due)); }
  { int64_t now=mdj_plnet_mono_us(); n=beat(o,1); mdj_plnet_beat_post(&A,o,n,now+40000); usleep(5000); mdj_plnet_beat_post(&A,0,0,0);
    CHECK(wait_rx(&B,1,in,&t,120)==0,"a beat cancelled before its time never leaves"); }
  { uint32_t d0=MDJ_PLNET_GET(A.beats_dropped); n=beat(o,1); mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us()-30000);
    CHECK(wait_rx(&B,1,in,&t,60)==0&&MDJ_PLNET_GET(A.beats_dropped)==d0+1,"a beat posted 30 ms after its time is dropped (a wrong beat is worse than none)"); }
  { uint32_t l0=MDJ_PLNET_GET(A.beats_late), s0=MDJ_PLNET_GET(A.seen_late), w0=MDJ_PLNET_GET(A.wake_n), hs=hist_sum(&A), h4=MDJ_PLNET_GET(A.lat_hist[3])+MDJ_PLNET_GET(A.lat_hist[4]);
    int64_t due=mdj_plnet_mono_us()-5000; n=beat(o,1); mdj_plnet_beat_post(&A,o,n,due); int k=wait_rx(&B,1,in,&t,60);
    TCHECK(k==n&&t-due<9000&&MDJ_PLNET_GET(A.beats_late)==l0+1,"a beat posted 5 ms late goes at once (%lld us after its time), counted late",(long long)(t-due));
    CHECK(k!=n||(MDJ_PLNET_GET(A.seen_late)==s0+1&&MDJ_PLNET_GET(A.wake_n)==w0&&hist_sum(&A)==hs+1&&MDJ_PLNET_GET(A.lat_hist[3])+MDJ_PLNET_GET(A.lat_hist[4])==h4+1),
          "... counted as seen only past its time (the post was late, not the thread), not as a wait, and in the histogram past 2 ms"); }   /* (sent: the check above, timed) */
  { int keep=MDJ_PLNET_GET(A.spin_us); MDJ_PLNET_SET(A.spin_us,3000); int64_t worst=0, d5[5]; int got=0;   /* (the thread reads spin_us after each post: set before posting, between beats) */
    uint32_t sp0=MDJ_PLNET_GET(A.spin_sum_us), w0=MDJ_PLNET_GET(A.wake_n);
    for(int i=0;i<5;i++){ int64_t due=mdj_plnet_mono_us()+25000; n=beat(o,i); mdj_plnet_beat_post(&A,o,n,due); int k=wait_rx(&B,1,in,&t,150); if(k==n){ int64_t d=t-due; if(d<0) d=-d; d5[got++]=d; if(d>worst) worst=d; } }
    for(int i=0;i<got;i++) for(int j=i+1;j<got;j++) if(d5[j]<d5[i]){ int64_t x=d5[i]; d5[i]=d5[j]; d5[j]=x; }
    MDJ_PLNET_SET(A.spin_us,keep); TCHECK(got==5&&d5[2]<1000&&worst<5000,"the coarse-timer path (sleep to 3 ms before, then read the clock): 5 beats, median %lld us, worst %lld us",(long long)(got==5?d5[2]:-1),(long long)worst);
    uint32_t sp=MDJ_PLNET_GET(A.spin_sum_us)-sp0;
    TCHECK(MDJ_PLNET_GET(A.wake_n)==w0+5&&sp>=5000&&MDJ_PLNET_GET(A.spin_max_us)<=3000+5000,"... each slept to 3 ms before its time (5 waits) and read the clock for the rest: %u us in all, at most %u us a beat "
           "(3 ms, and more when the thread is preempted while it reads: the worst above bounds it)",sp,MDJ_PLNET_GET(A.spin_max_us)); }
  { int64_t now=mdj_plnet_mono_us(); for(int i=0;i<2000;i++){ n=beat(o,i&3); mdj_plnet_beat_post(&A,o,n,now+150000+i); } int64_t due=now+40000; n=beat(o,2); mdj_plnet_beat_post(&A,o,n,due);
    int k=wait_rx(&B,1,in,&t,200); int k2=wait_rx(&B,1,in2,&t0,200);
    TCHECK(k==n&&beat_no(in)==3&&t-due<20000&&t-due>-1000&&k2==0,"2000 posts in a burst, then the real one: exactly that one leaves, on time (%+lld us)",(long long)(t-due)); }
  printf("  (beats sent %u, later than 2 ms %u, dropped %u, latest %u us; by lateness <= 0.5/1/2/5/> 5 ms %u/%u/%u/%u/%u, %u seen only past their time; %u waits, %u us late in all, at most %u; the clock read in a loop %u us in all, at most %u)\n",
         MDJ_PLNET_GET(A.beats_sent),MDJ_PLNET_GET(A.beats_late),MDJ_PLNET_GET(A.beats_dropped),MDJ_PLNET_GET(A.late_max_us),MDJ_PLNET_GET(A.lat_hist[0]),MDJ_PLNET_GET(A.lat_hist[1]),MDJ_PLNET_GET(A.lat_hist[2]),
         MDJ_PLNET_GET(A.lat_hist[3]),MDJ_PLNET_GET(A.lat_hist[4]),MDJ_PLNET_GET(A.seen_late),MDJ_PLNET_GET(A.wake_n),MDJ_PLNET_GET(A.wake_sum_us),MDJ_PLNET_GET(A.wake_max_us),MDJ_PLNET_GET(A.spin_sum_us),MDJ_PLNET_GET(A.spin_max_us));
  CHECK(hist_sum(&A)==MDJ_PLNET_GET(A.beats_sent),"every beat sent is in the lateness histogram, once (%u of %u); none dropped there",hist_sum(&A),MDJ_PLNET_GET(A.beats_sent));
  { int pol=-1,pri=-1,ni=-99; int r=mdj_plnet_sched(&A,&pol,&pri,&ni); int tid=MDJ_PLNET_GET(A.tid); errno=0; int mine=getpriority(PRIO_PROCESS,0);
    CHECK(r==0&&tid>0&&tid!=(int)getpid()&&pol==SCHED_OTHER&&pri==0&&ni==mine,"the beat thread's scheduling as the kernel reports it: thread %d, policy %d (SCHED_OTHER, inherited from the main thread), priority %d, nice %d (the main thread's %d)",tid,pol,pri,ni,mine);
    int set=setpriority(PRIO_PROCESS,(id_t)tid,mine+3); int ni2=-99; r=mdj_plnet_sched(&A,&pol,&pri,&ni2); errno=0;
    CHECK(set==0&&r==0&&ni2==mine+3&&getpriority(PRIO_PROCESS,0)==mine,"its nice value set to %d on its id from outside: read back %d, the main thread's still %d (the kernel's figure for that thread, not the process's)",mine+3,ni2,getpriority(PRIO_PROCESS,0)); }
  printf("[3] close: the thread is joined, every descriptor closed\n");
  mdj_plnet_close(&A); mdj_plnet_close(&B);
  CHECK(!A.have_th&&A.fd[0]<0&&A.fd[1]<0&&A.fd[2]<0&&A.wake[0]<0&&A.wake[1]<0&&B.fd[0]<0,"closed");
  { int pol,pri,ni; CHECK(mdj_plnet_sched(&A,&pol,&pri,&ni)==-1,"no thread: its scheduling is not read"); }
  CHECK(mdj_plnet_open(&A,BA,BB)==0,"the ports are free again"); mdj_plnet_close(&A);
  printf(fails?"FAILED: %d failure(s)\n":"PASSED: %d failure(s)\n",fails); return fails?1:0;
}
