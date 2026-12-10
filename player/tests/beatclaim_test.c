/* beatclaim_test — a beat the beat thread has already taken is never counted as superseded, nor sent twice (Addendum 58 review F17):
 * mdj_plnet.h's claim word, with the real thread on the loopback interface (A's ports 53000-53002 send to B's 54000-54002).
 * The main loop drops a pending beat the clock's estimate jumped past (superseded unsent, counted) by posting a cancel; it decides on
 * a clock read some time before, and the thread may have sent the beat in between. mdj_plnet_beat_post says whether the post it
 * replaces had been taken (sent, or dropped as late): the player counts only a beat that was not.
 *   [1] a beat posted 2 ms ahead and cancelled 5 ms later (it went out): the cancel says taken; one posted 30 ms ahead and cancelled at
 *       once: not taken, and it never leaves;
 *   [2] the race: 300 beats, each posted 1.5 ms ahead and cancelled from 300 us before its time to 1.5 ms after it (a busy wait): each
 *       one either arrived and its cancel said taken, or never arrived and its cancel said not — never sent and counted (the count
 *       would let an uncounted loss through the network check: review F21), never neither; both ways at least 5 % of the time;
 *   [3] a beat posted again (its time moved), as the player posts it (the check of the review's fixes: the copy, then a cancel when the
 *       first had gone, let a copy due at once leave first): a cancel first, which says whether the first had gone, and the copy only if
 *       it had not — one the thread took arrives once, and the copy is never made; one it had not taken arrives once, as the copy.
 * Also built with -fsanitize=thread (no suppression) and for the unit (qemu-arm): the claim is atomic there (atomics_mt.c).
 *   usage: beatclaim_test [--no-timing]   (--no-timing: the times are not checked, the outcomes are; under qemu or ThreadSanitizer) */
#define _GNU_SOURCE 1
#include "mdj_plnet.h"
#include <stdio.h>
#include <stdlib.h>
static int fails=0, timing=1;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
enum { BA=53000, BB=54000, N_RACE=300 };
static int beat(uint8_t*o,uint32_t id){ mdj_pl_beat_t b; memset(&b,0,sizeof b); b.dev=1; b.beat_in_bar=1; b.next_beat=id; b.pitch=0x100000; b.bpm100=12800; return mdj_pl_enc_beat(o,"beatclaim test",&b); }
static uint32_t beat_id(const uint8_t*p){ return ((uint32_t)p[0x24]<<24)|((uint32_t)p[0x25]<<16)|((uint32_t)p[0x26]<<8)|p[0x27]; }
static void spin_until(int64_t t){ while(mdj_plnet_mono_us()<t){} }
/* every beat B has received within ms (0: what is there now): their ids counted into seen[] (ids < cap) */
static int drain(mdj_plnet_t*n,int*seen,int cap,int ms){ uint8_t buf[MDJ_PL_MAXPKT]; uint32_t ip; int64_t t, until=mdj_plnet_mono_us()+ms*1000ll; int got=0;
  for(;;){ int r=mdj_plnet_rx(n,1,buf,sizeof buf,&ip,&t); if(r>0x27){ uint32_t id=beat_id(buf); if(id<(uint32_t)cap) seen[id]++; got++; continue; }
    if(mdj_plnet_mono_us()>=until) break; usleep(200); }
  return got; }

int main(int argc,char**argv){
  if(argc>1&&!strcmp(argv[1],"--no-timing")) timing=0;
  static int seen[N_RACE+16]; mdj_plnet_t A,B; uint8_t o[MDJ_PL_MAXPKT];
  CHECK(mdj_plnet_open(&A,BA,BB)==0&&mdj_plnet_open(&B,BB,BA)==0,"A on %d-%d, B on %d-%d",BA,BA+2,BB,BB+2);
  MDJ_PLNET_SET(A.bcast,0x7f000001u); MDJ_PLNET_SET(B.bcast,0x7f000001u);
  CHECK(mdj_plnet_start_beats(&A)==0,"the beat thread starts");
  printf("[1] a beat that went out, a beat that did not\n");
  { int n=beat(o,N_RACE+1); memset(seen,0,sizeof seen); mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us()+2000); usleep(timing?5000:60000);
    int taken=mdj_plnet_beat_post(&A,0,0,0); drain(&B,seen,N_RACE+16,timing?20:200);
    CHECK(seen[N_RACE+1]==1&&taken,"posted 2 ms ahead, cancelled after its time: it arrived once, and the cancel says it was taken (a superseded count would be wrong)"); }
  { int n=beat(o,N_RACE+2); memset(seen,0,sizeof seen); mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us()+30000); int taken=mdj_plnet_beat_post(&A,0,0,0); drain(&B,seen,N_RACE+16,timing?60:300);
    CHECK(seen[N_RACE+2]==0&&!taken,"posted 30 ms ahead, cancelled at once: it never left, and the cancel says it was not taken (counted)"); }
  printf("[2] the race: %d beats cancelled from 300 us before their time to 1.5 ms after it\n",N_RACE);
  { static int took[N_RACE]; int both=0, neither=0, sent=0, nt=0; memset(seen,0,sizeof seen);
    for(int i=0;i<N_RACE;i++){ int n=beat(o,(uint32_t)i); int64_t due=mdj_plnet_mono_us()+1500; mdj_plnet_beat_post(&A,o,n,due);
      spin_until(due-300+(int64_t)(i%61)*30); took[i]=mdj_plnet_beat_post(&A,0,0,0); usleep(timing?3000:20000); drain(&B,seen,N_RACE+16,0); }   /* (read as it goes: B's socket buffer holds some 220) */
    drain(&B,seen,N_RACE+16,timing?50:500);
    for(int i=0;i<N_RACE;i++){ if(seen[i]) sent++; if(took[i]) nt++; if(seen[i]>1) both++; if(seen[i]&&!took[i]) both++; if(!seen[i]&&took[i]) neither++; }
    CHECK(both==0&&neither==0,"each beat arrived exactly when its cancel said it was taken: %d arrived, %d taken; %d sent and counted (or twice), %d neither",sent,nt,both,neither);
    if(timing) CHECK(sent>=N_RACE/20&&sent<=N_RACE-N_RACE/20,"both ways happened (%d of %d went out before their cancel): the race was run",sent,N_RACE); }
  printf("[3] a beat posted again, as the player posts it: a cancel first, the copy only if the first had not gone\n");
  { int n=beat(o,N_RACE+3); memset(seen,0,sizeof seen); mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us()+2000); usleep(timing?5000:60000);
    int gone=mdj_plnet_beat_post(&A,0,0,0); if(!gone) mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us());   /* (the copy due at once: the old order's case) */
    drain(&B,seen,N_RACE+16,timing?30:300);
    CHECK(gone&&seen[N_RACE+3]==1,"after the thread took it: the cancel says it had gone, no copy is made: the beat arrived %d time(s)",seen[N_RACE+3]); }
  { int n=beat(o,N_RACE+4); memset(seen,0,sizeof seen); mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us()+30000);
    int gone=mdj_plnet_beat_post(&A,0,0,0); if(!gone) mdj_plnet_beat_post(&A,o,n,mdj_plnet_mono_us()+2000);
    drain(&B,seen,N_RACE+16,timing?60:300);
    CHECK(!gone&&seen[N_RACE+4]==1,"before the thread took it: the cancel says it had not gone, the copy goes: the beat arrived %d time(s)",seen[N_RACE+4]); }
  printf("  (beats sent %u, later than 2 ms %u, dropped %u)\n",MDJ_PLNET_GET(A.beats_sent),MDJ_PLNET_GET(A.beats_late),MDJ_PLNET_GET(A.beats_dropped));
  mdj_plnet_close(&A); mdj_plnet_close(&B);
  printf(fails?"FAILED: %d failure(s)\n":"PASSED: %d failure(s)\n",fails); return fails?1:0;
}
