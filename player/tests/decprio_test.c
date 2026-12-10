/* decprio_test — the decoder thread's priority (src/mdj_decprio.h, FINDINGS Addendum 75; its thresholds since test player 6d, Addendum 81 §3).
 * On the third test player the decoder ran at nice 10 throughout, and a busy ordinary thread (the beat thread that never slept) with
 * the main loop left it 6 % of the unit's core: the window ran dry and the sound stuttered. Since test player 4 it runs at nice -5 while it
 * is short of its margins and at nice 10 otherwise; until test player 6d the margins were the near ones (2 s each side, once short until
 * 3 s ahead), since 6d (the main tree's DECISIONS Q185) 4 s ahead and 7 s behind (once short until 4.5 s ahead).
 *   [1] when it is short (mdj_dec_urgent) on windows laid out by hand: a re-centre pending, the playhead outside what is decoded,
 *       less than 4 s ahead (3.9 short, 4.1 not; 6c: short only under 2 s) or 7 s behind (6.9 short, 7.1 not; 6c: under 2 s) where there
 *       is more to decode, the hysteresis ahead (to 4.5 s), the track's ends, a full window (short behind only while the playhead moves
 *       backwards: the fill step then makes the room);
 *   [2] the switching (mdj_decprio_update, its setpriority calls recorded through MDJ_DEC_SETPRIO): nice 10 at the start, -5 at a far
 *       jump's re-centre, through the near margins, 4.5 s ahead and the behind side to 7 s (the fill step's order since 6d), 10 at 7 s
 *       behind, -5 again under 4 s ahead, 10 when refilled, one call a change and none between;
 *   [3] what those two values give on this machine's scheduler: on one CPU with busy ordinary threads (one, then four: the player's
 *       main loop, beat thread, LINK file server and library job), the decoder's share of the core at its urgent level and at its
 *       background level. Nice values below 0 need root in the first user namespace (the unit's player has it; a build container
 *       may not), and a thread may not lower its own nice value back without it, so every level here is the player's plus 5, which
 *       keeps the kernel's weight ratios (each nice step is a factor of 1.25): the busy threads at 5 for the player's 0, the decoder
 *       at 0 for -5 and 15 for 10. The urgent level must keep at least three times what an MP3 needs at 1x (15 % of the core, the
 *       high end of Addenda 29 and 54's figures) against one busy thread and at least twice against four; the background level
 *       must stay under that need against one (it yields to the screen and the input, and that is why it cannot be the only level).
 *   [4] (test player 6f; DECISIONS Q203, the jump study's options) the three rules (mdj_dec_urgent_rule): A, today's, exactly mdj_dec_urgent
 *       on every window of a grid; B, urgent for what playback needs: A's answer but behind, where it is short only under the near margin
 *       (2 s) while the playhead moves forwards and under 7 s while it moves backwards (1.9 s short, 2.1 s not, 6.9 s short moving back);
 *       N, the near margins only: 6c's rule (under 2 s ahead, once short to 3 s; under 2 s behind with room), nothing at 3.9 s ahead or
 *       6.9 s behind; a missing near margin takes rule A; the switching through mdj_decprio_update follows the rule set in the struct
 *       (a far jump's refill: under B nice 10 at 2 s behind with 4.5 s ahead, where A stays at -5 to 7 s)
 *   [5] (test player 6f) the switch's file, /tmp/mdj_urgency's "<A|B|N> <letter>" (mdj_dec_rule_parse, mdj_dec_rule_file): each rule
 *       with its letter (a lower-case one upper-cased; spaces, tabs and line ends after it), anything else refused (another rule letter,
 *       no space, two spaces, two letters, a digit, a letter missing, more after it); the file absent -1 (rule A); a FIFO, a folder and a
 *       link not read (0); 16 bytes or more refused; since test player 6f's check (its low 5) a FIFO with a writer holding "B X" too (the
 *       type check alone keeps it unread: a FIFO without a writer reads nothing either way)
 *   [6] (test player 6f's check, M1: a long step at nice 10 in flight when a far jump came held the re-centre past the hot cue's 0.544 s
 *       pre-roll) the main loop's kick (mdj_decprio_kick, every pass): no decoder thread (its id 0), nothing; the playhead inside what is
 *       decoded, nothing; a re-centre pending, or the playhead past what is decoded short of the track's end, with the decoder at nice 10:
 *       one setpriority, nice -5 on the decoder's thread, at once — once, until the decoder has judged; the decoder urgent already, none;
 *       the decoder's next judgement (mdj_decprio_update) after a kick: urgent, its own -5 (one stretch counted), or the request served
 *       meanwhile, back to nice 10 (the kick undone); parked at the track's end, none; and the decoder lowering its level: a kick from
 *       within its setpriority call (the main loop preempting it there) declines, `urgent` still 1, so it cannot land before the
 *       lowering and be lost; after the lowering it kicks; and the decoder judging just before the kick's own setpriority lands (the
 *       main loop preempted there) finds no kick yet, counted only after the call, so its next judgement undoes it (nice 10 last); since
 *       test player 6f2 the playhead exactly at the window's top short of the track's end kicks (6f's second check, its low 3, bend K2)
 *   [7] (test player 6f2; Sander's decision of 2026-12-04, DECISIONS Q217, which changes Q212: "your idea (hurry only while under 1 s of
 *       sound is ready ahead)", the jump study's U1, work/jump_screen/REPORT.md, outside the tree) rule U: urgent on a re-centre pending or
 *       the playhead outside what is decoded, and under 1 s ahead (0.9 s short, 1.1 s not; once short until 1.5 s: 1.4 s short, 1.6 s
 *       not), nothing behind ever (0.1 s behind with room, moving forwards or backwards, not short; 6.9 s behind moving back, which B and
 *       A hurry, not short); the track's end decoded or parked there, not; no near margin, A's answers; the far jump's refill through
 *       mdj_decprio_update: -5 at the re-centre, 10 as soon as 1.5 s are ahead (B stays at -5 to 4.5 s); U is the default: 0, a zeroed
 *       struct's, and the file's absence (-1) in the player; the kick under U also when less than 1 s is ahead (0.9 s: kicked, 1.1 s
 *       not, the track's end all decoded not), under B not (6f's first clause only); a kick the decoder has not judged yet counts as urgent
 *       for the rule's hysteresis: kicked at 0.9 s ahead, judged at 1.2 s still urgent, at 1.6 s not
 *   [8] (test player 6f2's check, its M1; Sander's decision of 2026-12-06, DECISIONS Q221: "While the music plays backwards (REV or search
 *       back), prepare the sound behind in a hurry again, as today. Backspins stay as you chose") rule U while the deck's transport plays
 *       backwards (mdj_decprio_t.back, the main loop's): under 7 s behind short (6.9 s short, 7.1 s not, no hysteresis behind; 0.1 s, also
 *       before the window reads the direction; a full window), as B moving back; without it (the platter: a backspin, touched or coasting)
 *       nothing behind, as [7]; the track's start behind, the track's end parked or decoded, not; on [4]'s grid U with it exactly U without
 *       it or under 7 s behind inside the window where more lies behind, A, B and N alike with it and without it, U without a near margin
 *       rule A's answers; the switching through mdj_decprio_update (REV pressed: -5; refilled to 7 s: 10; under 7 s again: -5; REV off:
 *       10 at once; a backspin there: no call); the main loop's kick as before, not for that clause (on the check's model a kick for it
 *       changed nothing in reverse play): 6.9 s behind with the transport playing back not kicked, under 1 s ahead and past the window
 *       kicked, the decoder's next judgement urgent by its own rule
 *   usage: decprio_test   (needs a nice value of at most 4 to start with; a CPU of its own is best, as the gate gives it) */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <fcntl.h>
static int calls_n, calls_tid[64], calls_nice[64];
static void nest_kick(void);   /* [6]: the main loop's kick tried from within the decoder's lowering call */
static void nest_update(void);   /* [6]: the decoder judging just before the kick's setpriority lands */
static int rec_setprio(int tid,int nice){ if(nice==-5) nest_update(); if(calls_n<64){ calls_tid[calls_n]=tid; calls_nice[calls_n]=nice; } calls_n++; if(nice==10) nest_kick(); return 0; }
#define MDJ_DEC_SETPRIO(tid,nice) rec_setprio((tid),(nice))
#include "mdj_decprio.h"
static mdj_decprio_t*nest_s; static int nest_r=-1;
static void nest_kick(void){ if(!nest_s) return; mdj_decprio_t*s=nest_s; nest_s=0; nest_r=mdj_decprio_kick(s,1,0,0,0,300*44100); }
static mdj_decprio_t*nest_u; static int nest_uc=-1;
static void nest_update(void){ if(!nest_u) return; mdj_decprio_t*s=nest_u; nest_u=0; int c=calls_n;   /* a window holding its margins: nothing urgent */
  mdj_decprio_update(s,0,120*44100,100*44100,40*44100,300*44100,4*44100,4*44100+22050,7*44100,20*44100,60*44100,0); nest_uc=calls_n-c; }
static int fails=0;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
enum { R=44100 };
static const uint32_t NEAR=2*R, A_LO=4*R, A_HI=4*R+R/2, B_LO=7*R, KEEP=20*R, CAP=60*R, TOTAL=300*R;   /* (mdj_pcm_init's at 44.1 kHz) */
/* the window [base, base+len), the playhead want, the track's total, no re-centre pending; rev: the playhead moving backwards; was: the last answer */
static int urgr(uint32_t want,uint32_t base,uint32_t len,uint32_t total,int rev,int was){ return mdj_dec_urgent(0,want,base,len,total,A_LO,A_HI,B_LO,KEEP,CAP,rev,was); }
static int urg(uint32_t want,uint32_t base,uint32_t len,uint32_t total,int was){ return urgr(want,base,len,total,0,was); }
static void upd(mdj_decprio_t*s,uint32_t w,uint32_t b,uint32_t len){ mdj_decprio_update(s,0,w,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); }

/* [6], [7]: one kick on a fresh decoder state (its thread at nice 10, nothing unjudged) under a rule: 1 when it raised the thread (one setpriority, nice -5), 0
 * when it made no call, -1 otherwise */
static int kick1b(int rule,uint32_t near,int back,uint32_t want,uint32_t base,uint32_t len,uint32_t total){ mdj_decprio_t s; memset(&s,0,sizeof s); mdj_decprio_init(&s,4248);
  s.near=near; s.rule=rule; s.back=back; int c=calls_n, k=mdj_decprio_kick(&s,0,want,base,len,total);   /* ([8]: back, the deck's transport playing backwards) */
  return k&&calls_n==c+1&&calls_nice[c]==-5&&calls_tid[c]==4248?1:!k&&calls_n==c?0:-1; }
static int kick1(int rule,uint32_t near,uint32_t want,uint32_t base,uint32_t len,uint32_t total){ return kick1b(rule,near,0,want,base,len,total); }
static int64_t mono_us(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
static int64_t cpu_us(void){ struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t); return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
static volatile int hog_run; static int hog_nice, ok_nice=1;
static void* hog(void*arg){ (void)arg; if(setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),hog_nice)) ok_nice=0; volatile unsigned long x=0; while(__atomic_load_n(&hog_run,__ATOMIC_RELAXED)) x++; return 0; }
typedef struct { int nice; double share; } dec_t;
/* the decoder at a level: busy for 1 s of wall time beside the hogs, its share of the core from its own CPU clock */
static void* dec(void*arg){ dec_t*d=arg; if(setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),d->nice)) ok_nice=0;
  int64_t w0=mono_us(), c0=cpu_us(); volatile unsigned long x=0; while(mono_us()-w0<1000000) x++;
  d->share=(double)(cpu_us()-c0)/(double)(mono_us()-w0); return 0; }
static double share(int nice,int hogs){ pthread_t h[4], t; dec_t d={nice,0}; hog_run=1;
  for(int i=0;i<hogs;i++) pthread_create(&h[i],0,hog,0);
  usleep(50000); pthread_create(&t,0,dec,&d); pthread_join(t,0);
  __atomic_store_n(&hog_run,0,__ATOMIC_RELAXED); for(int i=0;i<hogs;i++) pthread_join(h[i],0); return d.share; }

int main(void){
  printf("[1] short of 4 s ahead or 7 s behind (mdj_dec_urgent; 44.1 kHz, 20 s kept behind, a 60 s window; test player 6d, DECISIONS Q185)\n");
  CHECK(mdj_dec_urgent(1,0,0,0,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0,0)&&mdj_dec_urgent(1,10*R,0,40*R,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0,0),"a re-centre pending: short (a load, a far jump), whatever the window holds");
  CHECK(urg(0,0,0,TOTAL,0),"an empty window: short");
  CHECK(!urg(30*R,10*R,59*R,TOTAL,0)&&!urg(30*R,10*R,59*R,TOTAL,1)&&!urgr(30*R,10*R,59*R,TOTAL,1,1),"39 s ahead and 20 s behind: not short (moving backwards or not)");
  CHECK(urg(30*R,10*R,22*R-R/10,TOTAL,0)&&urg(30*R,10*R,24*R-R/10,TOTAL,0)&&!urg(30*R,10*R,24*R+R/10,TOTAL,0),"ahead (20 s behind): 1.9 s short (the near margin, as before), 3.9 s short, 4.1 s not (6c: short only under 2 s)");
  CHECK(urg(30*R,10*R,24*R+R/10,TOTAL,1)&&urg(30*R,10*R,24*R+R/2-1,TOTAL,1)&&!urg(30*R,10*R,24*R+R/2,TOTAL,1),"once short it stays so until 4.5 s ahead (4.1 s and 4.49 s still short, 4.5 s not; 6c: until 3 s)");
  CHECK(urg(30*R,23*R+R/10,7*R-R/10+10*R,TOTAL,0)&&!urg(30*R,23*R-R/10,7*R+R/10+10*R,TOTAL,0)&&urg(30*R,29*R,11*R,TOTAL,0),
        "behind (10 s ahead): 6.9 s where more of the track lies behind and the window has room: short; 7.1 s not; 1 s short (the near margin, as before) (6c: short only under 2 s)");
  CHECK(!urg(299*R,280*R,20*R,TOTAL,0)&&!urg(TOTAL,280*R,20*R,TOTAL,1),"1 s before the track's end with all of it decoded, and parked at the end: not short");
  CHECK(urg(31*R,10*R,20*R,TOTAL,0)&&urg(5*R,10*R,20*R,TOTAL,0),"the playhead past what is decoded, or under it (a backward scratch, reverse play): short");
  CHECK(!urg(5*R,0,15*R,TOTAL,0)&&!urg(R,0,10*R,TOTAL,0),"behind: 5 s and 1 s at the track's start (nothing more behind): not short");
  CHECK(!urg(30*R,24*R,CAP-1000,TOTAL,0)&&!urg(30*R,29*R,CAP-1000,TOTAL,0),"behind: 6 s and 1 s with the window full, the playhead moving forwards (no room for a back-fill): not short");
  CHECK(urgr(30*R,24*R,CAP-1000,TOTAL,1,0)&&urgr(30*R,29*R,CAP-1000,TOTAL,1,0)&&!urgr(30*R,23*R-R/10,CAP-1000,TOTAL,1,0),"... the playhead moving backwards (the fill step gives up the newest frames for the back-fill): 6 s and 1 s short, 7.1 s not");
  printf("[2] the switching (mdj_decprio_update): its setpriority calls\n");
  { mdj_decprio_t s; memset(&s,0,sizeof s); calls_n=0; mdj_decprio_init(&s,4242);
    CHECK(calls_n==1&&calls_tid[0]==4242&&calls_nice[0]==10,"at the start: nice 10 on the decoder's thread (%d call, nice %d)",calls_n,calls_nice[0]);
    uint32_t b=100*R, top=b, w=b;                                                      /* a far jump: the window re-centred at 100 s, empty */
    mdj_decprio_update(&s,1,w,b,0,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0);
    CHECK(calls_n==2&&calls_nice[1]==-5&&s.urgent&&__atomic_load_n(&s.stretches,__ATOMIC_RELAXED)==1,"the re-centre: nice -5 (call %d, nice %d)",calls_n,calls_nice[calls_n-1]);
    int extra=0;                                                                       /* the fill step's order since 6d: 2 s ahead, 2 s behind, ahead to 4.5 s, then behind */
    for(top=b;top<b+NEAR;top+=1152){ upd(&s,w,b,top-b); if(calls_n!=2) extra=1; }
    for(;w-b<NEAR;b-=MDJ_DEC_BACKROOM){ upd(&s,w,b,top-b); if(calls_n!=2) extra=1; }
    for(;top-w<A_HI;top+=1152){ upd(&s,w,b,top-b); if(calls_n!=2) extra=1; }
    for(;w-b+MDJ_DEC_BACKROOM<B_LO;b-=MDJ_DEC_BACKROOM){ upd(&s,w,b,top-b); if(calls_n!=2) extra=1; }
    CHECK(!extra&&s.urgent,"2 s decoded ahead, 2 s back-filled behind, ahead to 4.5 s, behind to just under 7 s, a frame (a chunk behind) at a time: no call (still short: -5 already; 6c went back to 10 at 3 s ahead)");
    b-=MDJ_DEC_BACKROOM; upd(&s,w,b,top-b);
    CHECK(calls_n==3&&calls_nice[2]==10&&!s.urgent,"7 s behind and 4.5 s ahead: back to nice 10 (call %d, nice %d), the rest of the fill yielding",calls_n,calls_nice[calls_n-1]);
    for(;w-b<KEEP-MDJ_DEC_BACKROOM&&top-w>=A_LO+1152;b-=MDJ_DEC_BACKROOM,w+=1152) upd(&s,w,b,top-b);
    for(;top-w>=A_LO+1152;w+=1152) upd(&s,w,b,top-b);
    CHECK(calls_n==3&&!s.urgent,"the behind side filling on while the playhead plays on with nothing more decoded ahead: no call while 4 s or more are ahead");
    w+=1152; upd(&s,w,b,top-b);
    CHECK(calls_n==4&&calls_nice[3]==-5&&__atomic_load_n(&s.stretches,__ATOMIC_RELAXED)==2,"under 4 s ahead: nice -5 again (call %d, nice %d), the second short stretch (the top-up)",calls_n,calls_nice[calls_n-1]);
    upd(&s,w,b,top-b+R/2-1152); upd(&s,w,b,top-b+R/2+1152);
    CHECK(calls_n==5&&calls_nice[4]==10,"topped up to 4.5 s: nice 10 (%d calls in all, one a change)",calls_n); }
  printf("[3] the two levels on this machine's scheduler, one CPU, every level the player's plus 5\n");
  { int n0; errno=0; n0=getpriority(PRIO_PROCESS,0); cpu_set_t cs; CPU_ZERO(&cs); int cpu=-1;
    if(!sched_getaffinity(0,sizeof cs,&cs)) for(int i=0;i<CPU_SETSIZE;i++) if(CPU_ISSET(i,&cs)){ cpu=i; break; }
    CPU_ZERO(&cs); if(cpu>=0) CPU_SET(cpu,&cs);
    int pinned=cpu>=0&&!sched_setaffinity(0,sizeof cs,&cs);
    CHECK(!errno&&n0<=4&&pinned,"this test at nice %d (at most 4: room for +15), its threads on CPU %d alone",n0,cpu);
    if(!errno&&n0<=4&&pinned){ hog_nice=n0+5;
      double u1=share(n0+5+mdj_dec_nice(1),1), b1=share(n0+5+mdj_dec_nice(0),1), u4=share(n0+5+mdj_dec_nice(1),4);
      CHECK(ok_nice,"every level set (the hogs at %d, the decoder at %d and %d)",n0+5,n0+5+mdj_dec_nice(1),n0+5+mdj_dec_nice(0));
      CHECK(u1>=0.45,"short of its margins (nice %d) beside one busy ordinary thread: the decoder keeps %.0f %% of the core (the kernel's weights: 75 %%), at least three times an MP3's 15 %%",mdj_dec_nice(1),u1*100);
      CHECK(u4>=0.30,"... beside four: %.0f %% (the weights: 43 %%), at least twice an MP3's need",u4*100);
      CHECK(b1<0.15,"holding its margins (nice %d) beside one busy thread: %.0f %% (the weights: 10 %%), under an MP3's need — the long fill yields, and so the level must rise when the margins run short",mdj_dec_nice(0),b1*100); } }
  printf("[4] the rules A, B and N (mdj_dec_urgent_rule; test player 6f, DECISIONS Q203)\n");
  { int bad=0, n=0;                                                                     /* A is mdj_dec_urgent on a grid of windows */
    for(uint32_t b=0;b<=40*R;b+=5*R/2) for(uint32_t l=0;l<=CAP;l+=7*R/2) for(uint32_t w=b>3*R?b-3*R:0;w<=b+l+3*R;w+=R/3) for(int rev=0;rev<2;rev++) for(int was=0;was<2;was++) for(int sk=0;sk<2;sk++){ n++;
      if(mdj_dec_urgent_rule(MDJ_DEC_RULE_A,sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,rev,0,was)!=mdj_dec_urgent(sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,rev,was)) bad++; }
    CHECK(!bad&&n>10000,"A: exactly today's rule (mdj_dec_urgent) on %d windows, rev and hysteresis each way (%d differ)",n,bad); }
#define UB(w,b,l,rev,was) mdj_dec_urgent_rule(MDJ_DEC_RULE_B,0,(w),(b),(l),TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,(rev),0,(was))
#define UN(w,b,l,rev,was) mdj_dec_urgent_rule(MDJ_DEC_RULE_N,0,(w),(b),(l),TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,(rev),0,(was))
  CHECK(mdj_dec_urgent_rule(MDJ_DEC_RULE_B,1,10*R,0,40*R,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,0,0,0)&&UB(31*R,10*R,20*R,0,0)&&UB(5*R,10*R,20*R,0,0)
        &&mdj_dec_urgent_rule(MDJ_DEC_RULE_N,1,10*R,0,40*R,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,0,0,0)&&UN(31*R,10*R,20*R,0,0)&&UN(5*R,10*R,20*R,0,0),
        "B and N: a re-centre pending, the playhead past or under what is decoded: short");
  CHECK(UB(30*R,10*R,24*R-R/10,0,0)&&!UB(30*R,10*R,24*R+R/10,0,0)&&UB(30*R,10*R,24*R+R/10,0,1)&&!UB(30*R,10*R,24*R+R/2,0,1),"B ahead (20 s behind): as A: 3.9 s short, 4.1 s not, once short until 4.5 s");
  CHECK(UB(30*R,28*R+R/10,12*R-R/10,0,0)&&!UB(30*R,28*R-R/10,12*R+R/10,0,0)&&!UB(30*R,23*R+R/10,17*R-R/10,0,0),
        "B behind (10 s ahead), the playhead moving forwards: 1.9 s short, 2.1 s not, 6.9 s not (A: short to 7 s)");
  CHECK(UB(30*R,23*R+R/10,17*R-R/10,1,0)&&!UB(30*R,23*R-R/10,17*R+R/10,1,0)&&UB(30*R,24*R,CAP-1000,1,0)&&!UB(30*R,29*R,CAP-1000,0,0),
        "B behind, the playhead moving backwards (the platter turned back): 6.9 s short, 7.1 s not, as A, a full window too (A's room clause); forwards with a full window not");
  CHECK(UN(30*R,10*R,22*R-R/10,0,0)&&!UN(30*R,10*R,22*R+R/10,0,0)&&UN(30*R,10*R,23*R-R/10,0,1)&&!UN(30*R,10*R,23*R+R/10,0,1)&&!UN(30*R,10*R,24*R-R/10,0,0),
        "N ahead (20 s behind): 1.9 s short, 2.1 s not, once short until 3 s (2.9 short, 3.1 not), 3.9 s not (A: short to 4 s)");
  CHECK(UN(30*R,28*R+R/10,12*R-R/10,0,0)&&!UN(30*R,28*R-R/10,12*R+R/10,0,0)&&!UN(30*R,23*R+R/10,17*R-R/10,1,0)&&!UN(30*R,29*R,CAP-1000,1,0),
        "N behind (10 s ahead): 1.9 s short, 2.1 s not, 6.9 s not even moving back, a full window not (6c's rule)");
  CHECK(!UB(299*R,280*R,20*R,0,0)&&!UN(299*R,280*R,20*R,0,0)&&!UB(5*R,0,15*R,0,0)&&!UN(R,0,10*R,0,0),"B and N: the track's end all decoded, the track's start behind: not short");
  CHECK(mdj_dec_urgent_rule(MDJ_DEC_RULE_B,0,30*R,23*R+R/10,17*R-R/10,TOTAL,A_LO,A_HI,B_LO,0,KEEP,CAP,0,0,0)&&mdj_dec_urgent_rule(MDJ_DEC_RULE_N,0,30*R,10*R,24*R-R/10,TOTAL,A_LO,A_HI,B_LO,0,KEEP,CAP,0,0,0),
        "B and N without a near margin (0): rule A's answers (6.9 s behind, 3.9 s ahead: short)");
  { mdj_decprio_t s; memset(&s,0,sizeof s); s.near=NEAR; calls_n=0; mdj_decprio_init(&s,4243); s.rule=MDJ_DEC_RULE_B;   /* a far jump's refill under B */
    uint32_t b=100*R, top=b, w=b; mdj_decprio_update(&s,1,w,b,0,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int c1=calls_n, u1=s.urgent;
    for(top=b;top<b+NEAR;top+=1152) upd(&s,w,b,top-b);
    for(;w-b<NEAR;b-=MDJ_DEC_BACKROOM) upd(&s,w,b,top-b);
    for(;top-w<A_HI;top+=1152) upd(&s,w,b,top-b);
    upd(&s,w,b,top-b); int u2=s.urgent, c2=calls_n; s.rule=MDJ_DEC_RULE_A; upd(&s,w,b,top-b); int u3=s.urgent, c3=calls_n;
    CHECK(c1==2&&u1&&!u2&&c2==3&&calls_nice[2]==10&&u3&&c3==4&&calls_nice[3]==-5,"the rule in the struct: a far jump under B, -5 at the re-centre, 10 once 4.5 s are ahead and 2 s behind (call %d, nice %d); switched to A there, -5 again (call %d, nice %d: 7 s behind wanted)",c2,calls_nice[2],c3,calls_nice[3]); }
  printf("[5] the switch's file (mdj_dec_rule_parse, mdj_dec_rule_file; test player 6f)\n");
  { static const struct { const char*s; int r; char l; } P[]={ {"A K",MDJ_DEC_RULE_A+1,'K'},{"B q\n",MDJ_DEC_RULE_B+1,'Q'},{"N Z \t\r\n",MDJ_DEC_RULE_N+1,'Z'},{"A a",MDJ_DEC_RULE_A+1,'A'},
      {"U W",MDJ_DEC_RULE_U+1,'W'},{"u W",0,0},{"C K",0,0},{"AK",0,0},{"A  K",0,0},{"A KK",0,0},{"A 1",0,0},
      {"A ",0,0},{"a K",0,0},{"b K",0,0},{" A K",0,0},{"A K x",0,0},{"1 K",0,0},{"",0,0},{"N",0,0} };
    int bad=0; for(size_t i=0;i<sizeof P/sizeof P[0];i++){ char l=0; int r=mdj_dec_rule_parse(P[i].s,strlen(P[i].s),&l); if(r!=P[i].r||(r&&l!=P[i].l)) bad++; }
    CHECK(!bad,"\"A K\", \"B q\", \"N Z\" with blanks after it, \"A a\", and since 6f2 \"U W\" taken (each rule + 1, the letter upper-cased); another rule letter, no space, two spaces, two letters, a digit, no letter, a lower-case rule (\"u W\" too), a leading space, more after it, empty: refused (%d wrong)",bad); }
  { char dir[]="/tmp/decprio_testXXXXXX"; int ok=0, tot=0; if(mkdtemp(dir)){ char p[300], q[300], l=0; FILE*f;
      snprintf(p,sizeof p,"%s/u",dir); tot++; ok+=mdj_dec_rule_file(p,&l)==-1;                                           /* absent */
      if((f=fopen(p,"w"))){ fputs("B X\n",f); fclose(f); } tot++; ok+=mdj_dec_rule_file(p,&l)==MDJ_DEC_RULE_B+1&&l=='X';
      if((f=fopen(p,"w"))){ fputs("B X              \n",f); fclose(f); } tot++; ok+=mdj_dec_rule_file(p,&l)==0;           /* 16 bytes or more */
      if((f=fopen(p,"w"))){ fputs("D X\n",f); fclose(f); } tot++; ok+=mdj_dec_rule_file(p,&l)==0;
      snprintf(q,sizeof q,"%s/l",dir); if((f=fopen(p,"w"))){ fputs("N Y",f); fclose(f); } tot++; ok+=!symlink(p,q)&&mdj_dec_rule_file(q,&l)==0;   /* a link: not followed */
      unlink(q); tot++; ok+=!mkfifo(q,0600)&&mdj_dec_rule_file(q,&l)==0; unlink(q);                                        /* a FIFO: not read, the open not waiting */
      tot++; ok+=!mkdir(q,0700)&&mdj_dec_rule_file(q,&l)==0; rmdir(q);                                                     /* a folder */
      tot++; if(!mkfifo(q,0600)){ int wfd=open(q,O_RDWR|O_NONBLOCK); ok+=wfd>=0&&write(wfd,"B X\n",4)==4&&mdj_dec_rule_file(q,&l)==0; if(wfd>=0) close(wfd); } unlink(q);   /* a FIFO with a writer
                                                                                    * holding a valid line: not read (the type check; low 5) */
      unlink(p); rmdir(dir); }
    CHECK(ok==tot&&tot==8,"the file: absent -1 (rule A); \"B X\" rule B, letter X; 16 bytes refused; \"D X\" refused; a link, a FIFO, a folder and a FIFO with a writer holding \"B X\" not read (%d of %d)",ok,tot); }
  printf("[6] the main loop's kick (mdj_decprio_kick; test player 6f's check, M1)\n");
  { mdj_decprio_t s; memset(&s,0,sizeof s); s.near=NEAR; calls_n=0; uint32_t b=10*R, len=40*R;
    int k0=mdj_decprio_kick(&s,1,100*R,b,len,TOTAL); int c0=calls_n;                   /* no decoder thread yet */
    mdj_decprio_init(&s,4245); int ci=calls_n;
    int k1=mdj_decprio_kick(&s,0,30*R,b,len,TOTAL); int c1=calls_n;                    /* the playhead inside the window */
    CHECK(!k0&&c0==0&&ci==1&&!k1&&c1==1,"no decoder thread (its id 0): no kick, no call; its thread at nice 10, the playhead inside what is decoded: no kick (%d call%s)",c1,c1==1?"":"s");
    int k2=mdj_decprio_kick(&s,1,100*R,b,len,TOTAL); int c2=calls_n, n2=calls_nice[c2-1], t2=calls_tid[c2-1];   /* a far jump: the audio thread asks a re-centre */
    int k3=mdj_decprio_kick(&s,1,100*R,b,len,TOTAL); int c3=calls_n;                    /* the next pass, the decoder still in its step */
    int h3=mdj_decprio_high(&s);                                                         /* (the per-frame record's flag: at the urgent level) */
    CHECK(k2&&c2==2&&n2==-5&&t2==4245&&!k3&&c3==2&&!s.urgent&&h3,"a re-centre pending with the decoder at nice 10 (a step in flight): nice -5 on its thread at once (call %d, nice %d, thread %d); the next pass, the decoder not having judged yet: no second kick; the record's flag: at the urgent level",c2,n2,t2);
    mdj_decprio_update(&s,1,100*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int c4=calls_n, n4=calls_nice[c4-1]; uint32_t st4=__atomic_load_n(&s.stretches,__ATOMIC_RELAXED);
    int k4=mdj_decprio_kick(&s,1,100*R,b,len,TOTAL); int c5=calls_n;
    CHECK(c4==3&&n4==-5&&s.urgent&&st4==1&&s.kicks_seen==s.kicks&&!k4&&c5==3,"the decoder's next judgement, the re-centre still pending: urgent by its rule (call %d, nice %d), one stretch counted (%u); urgent: no kick",c4,n4,st4);
    b=100*R; len=40*R; mdj_decprio_update(&s,0,b+20*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int c6=calls_n, n6=calls_nice[c6-1];   /* refilled: 20 s behind, 20 s ahead */
    int k6=mdj_decprio_kick(&s,0,b+len+R,b,len,TOTAL); int c7=calls_n, n7=calls_nice[c7-1];   /* the playhead past the top (no request yet) */
    mdj_decprio_update(&s,0,b+20*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int c8=calls_n, n8=calls_nice[c8-1];   /* the request served meanwhile: nothing urgent */
    uint32_t st8=__atomic_load_n(&s.stretches,__ATOMIC_RELAXED); int h8=mdj_decprio_high(&s);
    CHECK(c6==4&&n6==10&&k6&&c7==5&&n7==-5&&c8==6&&n8==10&&!s.urgent&&st8==1&&s.kicks==2&&s.kicks_seen==2&&!h8,
          "refilled: nice 10 (call %d); the playhead past what is decoded: kicked (call %d, nice %d); the decoder's judgement finding nothing urgent: the kick undone, nice 10 (call %d), no stretch counted, the record's flag clear",c6,c7,n7,c8);
    int k9=mdj_decprio_kick(&s,0,TOTAL,TOTAL-20*R,20*R,TOTAL); int c9=calls_n;           /* parked at the track's end, all of it decoded */
    mdj_decprio_update(&s,1,100*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0);               /* urgent again (a re-centre) ... */
    nest_s=&s; nest_r=-1; mdj_decprio_update(&s,0,b+20*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0);   /* ... then lowered, the main loop trying a kick from within the call */
    int lowered=!s.urgent&&calls_nice[calls_n-1]==10, c10=calls_n;
    int k10=mdj_decprio_kick(&s,1,100*R,b,len,TOTAL); int c11=calls_n, n11=calls_nice[c11-1];
    CHECK(!k9&&c9==6&&nest_r==0&&lowered&&k10&&c11==c10+1&&n11==-5,"parked at the track's end: no kick; the decoder lowering its level: a kick tried from within its setpriority call declines (it found urgent still 1: %d), so it cannot land before the lowering and be lost; after it, a re-centre kicks (nice %d)",nest_r,n11);
    mdj_decprio_update(&s,0,b+20*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0);               /* judged: not urgent, nice 10 */
    nest_u=&s; nest_uc=-1; int k12=mdj_decprio_kick(&s,1,100*R,b,len,TOTAL);              /* a kick, the decoder judging just before its call lands */
    mdj_decprio_update(&s,0,b+20*R,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int n12=calls_nice[calls_n-1];
    CHECK(k12&&nest_uc==0&&n12==10&&!s.urgent&&s.kicks==s.kicks_seen,"a kick whose setpriority lands just after the decoder judged (preempted between them): that judgement found no kick yet (%d calls: counted after the call), and the next one undoes it: nice %d last",nest_uc,n12); }
  { int ka=kick1(MDJ_DEC_RULE_A,NEAR,100*R+20*R,100*R,20*R,TOTAL), ku=kick1(MDJ_DEC_RULE_U,NEAR,100*R+20*R,100*R,20*R,TOTAL), ke=kick1(MDJ_DEC_RULE_A,NEAR,TOTAL,TOTAL-20*R,20*R,TOTAL);
    CHECK(ka==1&&ku==1&&ke==0,"(test player 6f2; 6f's second check, its low 3, bend K2) the playhead exactly at the window's top short of the track's end: kicked under A and U (%d, %d); at the track's end all decoded: not (%d)",ka,ku,ke); }
  printf("[7] rule U (test player 6f2; DECISIONS Q217: urgent only while under 1 s is ready ahead, nothing behind)\n");
#define UU(w,b,l,rev,was) mdj_dec_urgent_rule(MDJ_DEC_RULE_U,0,(w),(b),(l),TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,(rev),0,(was))
  CHECK(mdj_dec_urgent_rule(MDJ_DEC_RULE_U,1,10*R,0,40*R,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,0,0,0)&&UU(31*R,10*R,20*R,0,0)&&UU(5*R,10*R,20*R,0,0)&&UU(5*R,10*R,20*R,1,0)&&UU(0,0,0,0,0),
        "U: a re-centre pending, the playhead past or under what is decoded (moving backwards too), an empty window: short");
  CHECK(UU(30*R,10*R,21*R-R/10,0,0)&&!UU(30*R,10*R,21*R+R/10,0,0)&&UU(30*R,10*R,21*R+R/10,0,1)&&UU(30*R,10*R,21*R+4*R/10,0,1)&&!UU(30*R,10*R,21*R+6*R/10,0,1)&&!UU(30*R,10*R,24*R-R/10,0,0)&&UB(30*R,10*R,24*R-R/10,0,0),
        "U ahead (20 s behind): 0.9 s short, 1.1 s not; once short until 1.5 s (1.1 and 1.4 s short, 1.6 s not); 3.9 s not (B: short to 4 s)");
  CHECK(!UU(30*R,30*R-R/10,10*R+R/10,0,0)&&!UU(30*R,30*R-R/10,10*R+R/10,1,0)&&!UU(30*R,23*R+R/10,17*R-R/10,1,0)&&!UU(30*R,24*R,CAP-1000,1,0)&&UB(30*R,30*R-R/10,10*R+R/10,0,0)&&UB(30*R,23*R+R/10,17*R-R/10,1,0)&&urgr(30*R,23*R+R/10,17*R-R/10,TOTAL,1,0),
        "U behind (10 s ahead): nothing ever short: 0.1 s with room, moving forwards or backwards; 6.9 s moving back; a full window moving back (B and A: short at 0.1 s and at 6.9 s moving back)");
  CHECK(!UU(299*R,280*R,20*R,0,0)&&!UU(300*R-R/2,280*R,20*R,0,1)&&!UU(TOTAL,280*R,20*R,0,1)&&mdj_dec_urgent_rule(MDJ_DEC_RULE_U,0,30*R,23*R+R/10,17*R-R/10,TOTAL,A_LO,A_HI,B_LO,0,KEEP,CAP,0,0,0),
        "U: the track's end all decoded (1 s and 0.5 s before it) or parked there: not short; without a near margin (0): rule A's answers (6.9 s behind: short)");
  { mdj_decprio_t s; memset(&s,0,sizeof s); s.near=NEAR; calls_n=0; mdj_decprio_init(&s,4246);   /* rule U: a zeroed struct's */
    uint32_t b=100*R, top=b, w=b; mdj_decprio_update(&s,1,w,b,0,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int c1=calls_n, u1=s.urgent, n1=calls_nice[c1-1];
    int extra=0; for(top=b+1152;top-w<NEAR/4*3;top+=1152){ upd(&s,w,b,top-b); if(calls_n!=c1) extra=1; }
    upd(&s,w,b,top-b); int c2=calls_n, u2=s.urgent, n2=calls_nice[c2-1];
    for(;w-b<NEAR;b-=MDJ_DEC_BACKROOM) upd(&s,w,b,top-b);
    int c3=calls_n;
    for(;top-w>=NEAR/2;w+=1152) upd(&s,w,b,top-b);
    upd(&s,w,b,top-b); int c4=calls_n, n4=calls_nice[c4-1];                             /* (the playhead now under 1 s from the top) */
    CHECK(MDJ_DEC_RULE_U==0&&s.rule==MDJ_DEC_RULE_U&&c1==2&&u1&&n1==-5&&!extra&&c2==3&&!u2&&n2==10&&c3==3&&c4==4&&n4==-5&&__atomic_load_n(&s.stretches,__ATOMIC_RELAXED)==2,
          "the refill after a far jump under U, the default (0, a zeroed struct's): -5 at the re-centre (nice %d), no call up to 1.5 s ahead, 10 there (nice %d; B: -5 to 4.5 s), none while the behind side fills, -5 again under 1 s ahead (nice %d), two stretches",n1,n2,n4); }
  { char dir[]="/tmp/decprio_testXXXXXX"; int v=-2; if(mkdtemp(dir)){ char p[300], l=0; snprintf(p,sizeof p,"%s/u",dir); v=mdj_dec_rule_file(p,&l); rmdir(dir); }
    int k1=kick1(MDJ_DEC_RULE_U,NEAR,100*R+20*R-R*9/10,100*R,20*R,TOTAL), k2=kick1(MDJ_DEC_RULE_U,NEAR,100*R+20*R-R*11/10,100*R,20*R,TOTAL), k3=kick1(MDJ_DEC_RULE_U,NEAR,TOTAL-R/2,TOTAL-20*R,20*R,TOTAL),
        k4=kick1(MDJ_DEC_RULE_B,NEAR,100*R+20*R-R*9/10,100*R,20*R,TOTAL), k5=kick1(MDJ_DEC_RULE_A,NEAR,100*R+20*R-R*9/10,100*R,20*R,TOTAL), k6=kick1(MDJ_DEC_RULE_U,0,100*R+20*R-R*9/10,100*R,20*R,TOTAL);
    CHECK(v==-1&&k1==1&&k2==0&&k3==0&&k4==0&&k5==0&&k6==0,"the file absent: -1 (the player's default, U); the kick under U also under 1 s ahead (0.9 s: %d; 1.1 s: %d; 0.5 s before the track's end all decoded: %d), under B and A not (%d, %d: 6f's first clause only), nor under U without a near margin (%d)",k1,k2,k3,k4,k5,k6); }
  { mdj_decprio_t s; memset(&s,0,sizeof s); calls_n=0; mdj_decprio_init(&s,4249); s.near=NEAR;   /* rule U: kicked at 0.9 s ahead, the decoder judging at 1.2 s, then 1.6 s */
    uint32_t b=100*R, len=20*R; int k=mdj_decprio_kick(&s,0,b+len-R*9/10,b,len,TOTAL); int c0=calls_n;
    mdj_decprio_update(&s,0,b+len-R*12/10,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int u1=s.urgent, c1=calls_n, n1=calls_nice[c1-1];
    mdj_decprio_update(&s,0,b+len-R*16/10,b,len,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,0); int u2=s.urgent, c2=calls_n, n2=calls_nice[c2-1];
    CHECK(k&&c0==2&&u1&&c1==3&&n1==-5&&!u2&&c2==4&&n2==10,"(the hysteresis after a kick) kicked under U at 0.9 s ahead: the decoder judging at 1.2 s stays urgent, its own -5 (nice %d: once urgent, until 1.5 s), at 1.6 s back to nice %d",n1,n2); }
  printf("[8] rule U while the deck's transport plays backwards (test player 6f2's check, M1; DECISIONS Q221: REV or SEARCH back, the sound behind hurried as B does)\n");
#define UUb(w,b,l,rev,back,was) mdj_dec_urgent_rule(MDJ_DEC_RULE_U,0,(w),(b),(l),TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,(rev),(back),(was))
  CHECK(UUb(30*R,23*R+R/10,17*R-R/10,1,1,0)&&!UUb(30*R,23*R-R/10,17*R+R/10,1,1,0)&&!UUb(30*R,23*R-R/10,17*R+R/10,1,1,1)&&UUb(30*R,30*R-R/10,10*R+R/10,1,1,0)
        &&UUb(30*R,30*R-R/10,10*R+R/10,0,1,0)&&UUb(30*R,24*R,CAP-1000,0,1,0)&&UB(30*R,23*R+R/10,17*R-R/10,1,0)&&!UB(30*R,23*R-R/10,17*R+R/10,1,0),
        "U behind (10 s ahead) while the transport plays back: 6.9 s short, 7.1 s not (once short or not: no hysteresis behind), 0.1 s short, also before the window reads the direction, a full window short (the fill step makes the room); B moving back alike (6.9 s short, 7.1 s not)");
  CHECK(!UUb(30*R,23*R+R/10,17*R-R/10,1,0,0)&&!UUb(30*R,30*R-R/10,10*R+R/10,1,0,0)&&!UUb(30*R,24*R,CAP-1000,1,0,0),
        "... the playhead moving back without it (the platter: a backspin, touched or coasting): nothing behind short, as [7] (6.9 s, 0.1 s, a full window)");
  CHECK(!UUb(5*R,0,15*R,1,1,0)&&!UUb(TOTAL,280*R,20*R,0,1,1)&&!UUb(299*R,280*R,20*R,1,1,0)&&UUb(5*R,10*R,20*R,1,1,0)&&UUb(30*R,10*R,21*R-R/10,1,1,0)&&!UUb(30*R,10*R,22*R,1,1,0),
        "... with it: the track's start behind (5 s, nothing more) not short, parked at the track's end or all of it decoded with 19 s behind not; under the window short; ahead as [7] (0.9 s short; 2 s ahead, 20 s behind not)");
  { int bad=0, bad0=0, badn=0, n=0;
    for(uint32_t b=0;b<=40*R;b+=5*R/2) for(uint32_t l=0;l<=CAP;l+=7*R/2) for(uint32_t w=b>3*R?b-3*R:0;w<=b+l+3*R;w+=R/3) for(int rev=0;rev<2;rev++) for(int was=0;was<2;was++) for(int sk=0;sk<2;sk++){ n++;
      uint32_t fl=w>KEEP?w-KEEP:0; int u0=mdj_dec_urgent_rule(MDJ_DEC_RULE_U,sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,rev,0,was), u1=mdj_dec_urgent_rule(MDJ_DEC_RULE_U,sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,rev,1,was);
      if(u1!=(u0||(w>=b&&w<b+l&&b>fl&&w-b<B_LO))) bad++;
      for(int r=MDJ_DEC_RULE_A;r<=MDJ_DEC_RULE_N;r++) if(mdj_dec_urgent_rule(r,sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,rev,1,was)!=mdj_dec_urgent_rule(r,sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,NEAR,KEEP,CAP,rev,0,was)) bad0++;
      if(mdj_dec_urgent_rule(MDJ_DEC_RULE_U,sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,0,KEEP,CAP,rev,1,was)!=mdj_dec_urgent(sk,w,b,l,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,rev,was)) badn++; }
    CHECK(!bad&&!bad0&&!badn&&n>10000,"on [4]'s %d windows (a re-centre pending or not, rev and the hysteresis each way): U with the transport playing back is U without it, or under 7 s behind inside the window where more lies behind (%d differ); A, B and N alike with it and without it (%d differ); U without a near margin rule A's answers with it too (%d differ)",n,bad,bad0,badn); }
  { mdj_decprio_t s; memset(&s,0,sizeof s); s.near=NEAR; calls_n=0; mdj_decprio_init(&s,4250);   /* rule U (0): a far jump's refill at 3 s ahead and 2 s behind, at nice 10 */
    uint32_t b=100*R, w=b+2*R, top=w+3*R; upd(&s,w,b,top-b); int c0=calls_n;
    __atomic_store_n(&s.back,1,__ATOMIC_RELAXED); upd(&s,w,b,top-b); int c1=calls_n, n1=calls_nice[c1-1], u1=s.urgent;   /* REV pressed */
    int extra=0; for(;w-b+MDJ_DEC_BACKROOM<B_LO;b-=MDJ_DEC_BACKROOM){ upd(&s,w,b,top-b); if(calls_n!=c1) extra=1; }   /* the behind side refilled a chunk at a time */
    b-=MDJ_DEC_BACKROOM; upd(&s,w,b,top-b); int c2=calls_n, n2=calls_nice[c2-1], u2=s.urgent;                       /* 7 s behind */
    w-=R; upd(&s,w,b,top-b); int c3=calls_n, n3=calls_nice[c3-1]; uint32_t st3=__atomic_load_n(&s.stretches,__ATOMIC_RELAXED);   /* REV on, 1 s back: under 7 s again */
    __atomic_store_n(&s.back,0,__ATOMIC_RELAXED); upd(&s,w,b,top-b); int c4=calls_n, n4=calls_nice[c4-1], u4=s.urgent;   /* REV off */
    mdj_decprio_update(&s,0,w,b,top-b,TOTAL,A_LO,A_HI,B_LO,KEEP,CAP,1); int c5=calls_n;                                /* a backspin (the window reading backwards), back 0 */
    CHECK(c0==1&&c1==2&&n1==-5&&u1&&!extra&&c2==3&&n2==10&&!u2&&c3==4&&n3==-5&&st3==2&&c4==5&&n4==10&&!u4&&c5==5,
          "the switching (mdj_decprio_update, the struct's back): REV pressed at 2 s behind, -5 (nice %d); no call while the behind side refills; 7 s behind, 10 (nice %d); 1 s further back under REV, -5 again (nice %d, two stretches); REV off, 10 at once (nice %d); a backspin there (the window reading backwards, back 0): no call",n1,n2,n3,n4); }
  { int k1=kick1b(MDJ_DEC_RULE_U,NEAR,1,30*R,23*R+R/10,17*R-R/10,TOTAL), k2=kick1b(MDJ_DEC_RULE_U,NEAR,1,100*R+20*R-R*9/10,100*R,20*R,TOTAL), k3=kick1b(MDJ_DEC_RULE_U,NEAR,1,31*R,10*R,20*R,TOTAL);
    mdj_decprio_t s; memset(&s,0,sizeof s); s.near=NEAR; calls_n=0; mdj_decprio_init(&s,4251); __atomic_store_n(&s.back,1,__ATOMIC_RELAXED);   /* REV pressed, 6.9 s behind */
    uint32_t w=30*R, b=23*R+R/10, len=17*R-R/10; int k=mdj_decprio_kick(&s,0,w,b,len,TOTAL); int c0=calls_n;
    upd(&s,w,b,len); int c1=calls_n, n1=calls_nice[c1-1], u1=s.urgent; uint32_t st=__atomic_load_n(&s.stretches,__ATOMIC_RELAXED);
    CHECK(!k1&&k2==1&&k3==1&&!k&&c0==1&&c1==2&&n1==-5&&u1&&st==1,"the kick as before (the check's model: a kick for the clause behind changed nothing in reverse play): with the transport playing back, 6.9 s behind not kicked (%d), under 1 s ahead and past the window kicked (%d, %d); the decoder's next judgement urgent by its own rule (nice %d, one stretch)",k1,k2,k3,n1); }
  printf(fails?"FAILED: %d failure(s)\n":"PASSED: %d failure(s)\n",fails); return fails?1:0;
}
