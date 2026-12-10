/* sync_test — BEAT SYNC / MASTER (mdj_sync.h) over Pro DJ Link (Addendum 55; the scenarios of Addendum 53, on the protocol CDJs
 * speak): simulated players exchange real status and beat packets (encoded and decoded by mdj_prolink.h) and the handoff /
 * sync-control messages, with a one-way network delay: tempo match, the phase catch and hold, the wrap, the tempo takeover, the
 * range bound; MASTER by request and yield, the unsolicited handoff of a stopped master, a master that falls silent, two masters
 * at once, SYNC asking a peer, three units in a ring, a master taken away; a request nobody answers; a DJM as master; sync control.
 *   sync_test                 the simulation
 *   sync_test PACKETS.txt     + a real capture replayed (tests/pcap_extract.py of Sync-Master.pcapng): two CDJ-2000nexus and a
 *                             DJM-2000nexus handing master around; we stand in for player 2 and must do what it did
 * Each player has a grid (a constant BPM), a position in beats, a pitch and a sync instance. Steps of 2 ms, like the input poll. */
#include "mdj_sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
static int fails=0;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)

typedef struct { uint8_t num; uint32_t bpm100; double beats; int32_t pitch_q16; int playing, has_track, silent, deaf; uint32_t track; mdj_sync_t s; uint32_t packet; } player_t;
static void pl_init(player_t*p,uint8_t num,uint32_t bpm100,double beats,uint32_t track){ memset(p,0,sizeof *p); p->num=num; p->bpm100=bpm100; p->beats=beats; p->pitch_q16=65536; p->playing=1; p->has_track=1; p->track=track; mdj_sync_init(&p->s,num); }
static double pl_rate(const player_t*p){ return (p->playing&&p->has_track)?(double)p->bpm100/6e9*(p->pitch_q16/65536.0):0; }   /* beats per us */
static uint32_t pl_phase_q16(const player_t*p){ double f=p->beats-floor(p->beats); return (uint32_t)(f*65536.0)&0xffff; }
static uint8_t pl_bb(const player_t*p){ return (uint8_t)(((int64_t)floor(p->beats)%4+4)%4+1); }

/* the wire: messages in flight, delivered once their time has come */
enum { M_STATUS, M_BEAT, M_REQ, M_YIELD, M_CTL };
typedef struct { int kind; uint8_t from, to; int64_t at, sent; uint8_t d[MDJ_PL_STATUS_LEN]; int len; uint8_t cmd; } msg_t;
static msg_t q[4096]; static int nq;
static void post(int kind,uint8_t from,uint8_t to,int64_t sent,int64_t at,const uint8_t*d,int len,uint8_t cmd){ if(nq>=4096) return; msg_t*m=&q[nq++]; m->kind=kind; m->from=from; m->to=to; m->sent=sent; m->at=at; m->len=len; if(len) memcpy(m->d,d,(size_t)len); m->cmd=cmd; }
static void status_of(const player_t*p,mdj_pl_status_t*st){ memset(st,0,sizeof *st); st->dev=p->num; st->track_dev=p->has_track?p->num:0; st->track_slot=p->has_track?3:0; st->track_type=p->has_track?1:0; st->rekordbox_id=p->has_track?p->track:0;
  st->play_state=!p->has_track?0:p->playing?3:5; st->flags=(uint8_t)((p->playing&&p->has_track?MDJ_PL_F_PLAY:0)|mdj_sync_flags(&p->s)); st->p2=p->playing?MDJ_PL_P2_MOVING:MDJ_PL_P2_STOPPED;
  st->pitch1=st->pitch2=st->pitch3=st->pitch4=mdj_pl_pitch_from_q16(p->pitch_q16); st->mv=p->has_track?0x8000:0x7fff; st->bpm100=p->has_track&&p->bpm100?(uint16_t)p->bpm100:0xffff;
  st->mm=p->s.master?(p->bpm100?1:2):0; st->mh=p->s.mh; st->sync_n=p->s.sync_n; st->beat=p->has_track?(uint32_t)floor(p->beats)+1:0xffffffffu; st->beat_in_bar=p->has_track?pl_bb(p):0; st->cue=0x1ff; st->packet=p->packet; }
static void step_n(player_t**ps,int n,int64_t*now,int32_t range_q16,int32_t delay_us){
  const int64_t dt=2000; int64_t t0=*now; *now+=dt;
  for(int i=0;i<n;i++){ player_t*p=ps[i]; double r=pl_rate(p), b0=p->beats; p->beats+=r*dt;
    if(r>0&&floor(p->beats)>floor(b0)&&!p->silent&&p->s.my_num){ int64_t tc=t0+(int64_t)((ceil(b0)-b0)/r); if(ceil(b0)==b0) tc=t0;   /* the beat's exact time, between two polls */
      mdj_pl_beat_t b; memset(&b,0,sizeof b); b.dev=p->num; b.pitch=mdj_pl_pitch_from_q16(p->pitch_q16); b.bpm100=p->bpm100; b.beat_in_bar=(uint8_t)(((int64_t)floor(p->beats)%4+4)%4+1);
      uint8_t d[MDJ_PL_MAXPKT]; int len=mdj_pl_enc_beat(d,"P",&b); post(M_BEAT,p->num,0,tc,tc+delay_us,d,len,0); } }
  for(int i=0;i<n;i++){ player_t*p=ps[i]; mdj_sync_tick(&p->s,p->playing,p->has_track,*now);
    if(mdj_sync_control(&p->s,p->has_track?p->bpm100:0,pl_phase_q16(p),p->playing,*now,range_q16)) p->pitch_q16=p->s.pitch_q16; }
  for(int i=0;i<n;i++){ player_t*p=ps[i]; if(mdj_sync_tx_due(&p->s,*now)&&!p->silent){ mdj_pl_status_t st; status_of(p,&st); p->packet++; uint8_t d[MDJ_PL_MAXPKT]; int len=mdj_pl_enc_status(d,"P",&st); post(M_STATUS,p->num,0,*now,*now+delay_us,d,len,0); }
    for(int k=0;k<p->s.nact;k++){ mdj_sync_act_t*a=&p->s.act[k]; if(p->silent) continue; post(a->kind==MDJ_SYNC_ACT_REQ?M_REQ:a->kind==MDJ_SYNC_ACT_YIELD?M_YIELD:M_CTL,p->num,a->to,*now,*now+delay_us,0,0,a->cmd); }
    mdj_sync_take_acts(&p->s); }
  int k=0; for(int i=0;i<nq;i++){ msg_t*m=&q[i]; if(m->at>*now){ q[k++]=*m; continue; }
    for(int j=0;j<n;j++){ player_t*r=ps[j]; if(r->num==m->from||r->deaf) continue; if(m->to&&r->num!=m->to) continue; mdj_pl_msg_t pm;
      if(m->kind==M_STATUS){ if(mdj_pl_parse(m->d,m->len,MDJ_PL_PORT_STATUS,0x0a000000u|m->from,&pm)==0) mdj_sync_status_rx(&r->s,&pm.st,0x0a000000u|m->from,pm.name,*now); }
      else if(m->kind==M_BEAT){ if(mdj_pl_parse(m->d,m->len,MDJ_PL_PORT_BEAT,0,&pm)==0) mdj_sync_beat_rx(&r->s,pm.beat.dev,mdj_pl_eff_bpm100(pm.beat.bpm100,pm.beat.pitch),pm.beat.beat_in_bar,m->at-delay_us); }   /* the delay known (measured, as between our players) */
      else if(m->kind==M_REQ) mdj_sync_req_rx(&r->s,m->from,*now);
      else if(m->kind==M_YIELD) mdj_sync_resp_rx(&r->s,m->from,1);
      else if(m->kind==M_CTL) mdj_sync_ctl_rx(&r->s,m->cmd,*now); } }
  nq=k;
}
static void step(player_t*a,player_t*b,int64_t*now,int32_t range_q16,int32_t delay_us){ player_t*ps[2]={a,b}; step_n(ps,2,now,range_q16,delay_us); }
static double phase_err_beats(const player_t*a,const player_t*b){ double d=(a->beats-floor(a->beats))-(b->beats-floor(b->beats)); if(d>=0.5) d-=1; if(d<-0.5) d+=1; return d; }
static void run_s(player_t*a,player_t*b,int64_t*now,double secs,int32_t range,int32_t delay){ int n=(int)(secs*500); for(int i=0;i<n;i++) step(a,b,now,range,delay); }
static void fresh(void){ nq=0; }

/* ---- the real capture: we are player 2 ---- */
static int hexin(const char*h,uint8_t*o,int cap){ int n=0; while(h[0]&&h[1]&&n<cap){ unsigned v; if(sscanf(h,"%2x",&v)!=1) break; o[n++]=(uint8_t)v; h+=2; } return n; }
static uint32_t ipof(const char*s){ unsigned a,b,c,d; if(sscanf(s,"%u.%u.%u.%u",&a,&b,&c,&d)!=4) return 0; return (a<<24)|(b<<16)|(c<<8)|d; }
static void replay(const char*path){
  printf("[15] the real capture: two CDJ-2000nexus (players 2, 3) and a DJM-2000nexus pass master around; we are player 2\n");
  FILE*f=fopen(path,"r"); if(!f){ printf("  FAIL cannot read %s\n",path); fails++; return; }
  /* find the Sync-Master capture's packets: the file holds every capture; this one is the run whose sync controls come from 172.16.42.3 */
  static char line[4096]; mdj_sync_t s; mdj_sync_init(&s,2); int64_t now=0; double tprev=-1; int infile=0, done=0;
  uint32_t ME=ipof("172.16.42.4"); int n_req_ok=0,n_req=0,n_yield=0,n_yield_ok=0,n_master_ok=0,n_master=0,n_mh=0,n_mh_ok=0,n_sn=0,n_sn_ok=0,n_sync=0,n_sync_ok=0; char why[200]="";
  int asked=0;                                                                           /* we queued a request (after the DJM's sync control 01) */
  int myplay=0, n_play=0;                                                                /* our deck plays when the real player 2 did (its last status): the unsolicited handoff's rule sees it (review note) */
  while(!done&&fgets(line,sizeof line,f)){ double t; char src[32],dst[32],hex[3000]; int port; if(sscanf(line,"%lf %31s %31s %d %2999s",&t,src,dst,&port,hex)!=5) continue;
    if(t<tprev||tprev<0){ if(infile) done=1; } tprev=t; if(done) break; uint32_t sip=ipof(src), dip=ipof(dst);
    uint8_t p[MDJ_PL_MAXPKT]; int n=hexin(hex,p,sizeof p); mdj_pl_msg_t m; if(mdj_pl_parse(p,n,port,sip,&m)) continue;
    if(port==MDJ_PL_PORT_BEAT&&m.kind==MDJ_PL_SYNCCTL&&sip==ipof("172.16.42.3")&&dip==ME) infile=1;   /* the Sync-Master run: the DJM's sync controls to player 2 */
    if(!infile&&!(sip==ME||dip==ME)) continue;
    now=(int64_t)(t*1e6)+1000000; mdj_sync_tick(&s,myplay,1,now);
    for(int k=0;k<s.nact;k++) if(s.act[k].kind==MDJ_SYNC_ACT_REQ) asked=1;
    if(sip==ME){                                                                         /* what the real player 2 sent: we must have done the same */
      if(port==MDJ_PL_PORT_BEAT&&m.kind==MDJ_PL_MREQ){ n_req++; if(asked) n_req_ok++; else if(!why[0]) snprintf(why,sizeof why,"at %.3f s the real player 2 asked for master; we did not",t); asked=0; mdj_sync_take_acts(&s); }
      else if(port==MDJ_PL_PORT_BEAT&&m.kind==MDJ_PL_MRESP){ n_yield++; int ok=0; for(int k=0;k<s.nact;k++) if(s.act[k].kind==MDJ_SYNC_ACT_YIELD) ok=1; if(ok) n_yield_ok++; else if(!why[0]) snprintf(why,sizeof why,"at %.3f s the real player 2 yielded; we did not",t); mdj_sync_take_acts(&s); }
      else if(port==MDJ_PL_PORT_STATUS&&m.kind==MDJ_PL_CDJSTAT&&infile){ const mdj_pl_status_t*st=&m.st; int rm=mdj_pl_master(st); myplay=mdj_pl_playing(st); n_play+=myplay;
        if(!s.sync_n) s.sync_n=st->sync_n;                                               /* (our Sync_n starts where the real one was when the capture began) */
        n_master++; if(rm==s.master) n_master_ok++; else if(!why[0]) snprintf(why,sizeof why,"at %.3f s the real player 2 says master=%d, we %d",t,rm,s.master);
        n_mh++; if(st->mh==s.mh) n_mh_ok++; else if(!why[0]) snprintf(why,sizeof why,"at %.3f s the real Mh %02x, ours %02x",t,st->mh,s.mh);
        n_sn++; if(st->sync_n==s.sync_n) n_sn_ok++; else if(!why[0]) snprintf(why,sizeof why,"at %.3f s the real Sync_n %u, ours %u",t,st->sync_n,s.sync_n);
        n_sync++; if(((st->flags&MDJ_PL_F_SYNC)!=0)==((mdj_sync_flags(&s)&MDJ_PL_F_SYNC)!=0)) n_sync_ok++; else if(!why[0]) snprintf(why,sizeof why,"at %.3f s the real SYNC flag %d, ours %d",t,(st->flags&MDJ_PL_F_SYNC)!=0,(mdj_sync_flags(&s)&MDJ_PL_F_SYNC)!=0); }
      continue; }
    if(dip!=ME) continue;                                                                /* only what reached player 2 */
    if(port==MDJ_PL_PORT_STATUS) mdj_sync_status_rx(&s,&m.st,sip,m.name,now);
    else if(port==MDJ_PL_PORT_BEAT&&m.kind==MDJ_PL_SYNCCTL) mdj_sync_ctl_rx(&s,m.cmd,now);
    else if(port==MDJ_PL_PORT_BEAT&&m.kind==MDJ_PL_MREQ) mdj_sync_req_rx(&s,m.dev,now);
    else if(port==MDJ_PL_PORT_BEAT&&m.kind==MDJ_PL_MRESP) mdj_sync_resp_rx(&s,m.dev,m.yield);
    for(int k=0;k<s.nact;k++) if(s.act[k].kind==MDJ_SYNC_ACT_REQ) asked=1;
  }
  fclose(f);
  CHECK(n_req>=2&&n_req_ok==n_req,"each time the DJM told it to become master, the real player asked player 3 for it: so did we (%d of %d)",n_req_ok,n_req);
  CHECK(n_yield>=2&&n_yield_ok==n_yield,"each time player 3 or the DJM asked for master, the real player yielded: so did we (%d of %d)",n_yield_ok,n_yield);
  CHECK(n_master>50&&n_master_ok==n_master&&n_mh_ok==n_mh,"in every status the real player 2 sent, our MASTER and Mh were the same (%d statuses)%s%s",n_master,why[0]?": ":"",why);
  CHECK(n_sn_ok==n_sn,"and our Sync_n: one more than any other player's each time master left us (%d of %d)",n_sn_ok,n_sn);
  CHECK(n_sync>50&&n_sync_ok==n_sync,"and the SYNC flag: on and off at the DJM's commands, kept while master and after losing it, as the real one (%d of %d)",n_sync_ok,n_sync);
  printf("  (our deck played whenever the real player 2 did: in %d of its statuses. It never played in this capture, and no capture holds a\n"
         "   stopped master's unsolicited handoff — that rule rests on the protocol analysis alone, not on hardware)\n",n_play);
}

int main(int argc,char**argv){
  const int32_t R16=(int32_t)(0.16*65536), R6=(int32_t)(0.06*65536);
  printf("[1] SYNC on B with no master: B asks A to become master (sync control 01); A is master, B matches A's tempo and catches the phase\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.30,22); int64_t now=1000000; run_s(&A,&B,&now,0.5,R16,500);
    CHECK(A.s.npeer==1&&B.s.npeer==1&&!A.s.master&&!B.s.master,"both hear each other's status, nobody is master yet");
    double e0=phase_err_beats(&B,&A); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,0.4,R16,500);
    CHECK(A.s.master&&!B.s.master&&B.s.sync&&mdj_sync_master_peer(&B.s)&&mdj_sync_master_peer(&B.s)->num==A.num,"B asked A; A took master, B follows A");
    int32_t pmax=0,pmin=1<<30; for(int i=0;i<500*4;i++){ step(&A,&B,&now,R16,500); if(B.pitch_q16>pmax) pmax=B.pitch_q16; if(B.pitch_q16<pmin) pmin=B.pitch_q16; }
    double e1=phase_err_beats(&B,&A); double tgt=12800.0/12400.0;
    CHECK(fabs(e0)>0.1&&fabs(e1)<0.01,"phase: %.3f beat off at SYNC, %.4f after 4.4 s (the catch, from beat packets)",e0,e1);
    CHECK(fabs(B.pitch_q16/65536.0-tgt)<0.001,"tempo: B runs at %.4fx (128/124 = %.4f)",B.pitch_q16/65536.0,tgt);
    CHECK(pmax<=(int32_t)(tgt*65536*1.081)&&pmin>=(int32_t)(tgt*65536*0.919),"the correction never left the 8 %% catch band around the target (%.3f .. %.3f)",pmin/65536.0,pmax/65536.0);
    CHECK(B.s.locked&&!B.s.catching,"B reports locked, no longer catching");
    run_s(&A,&B,&now,10,R16,500); double e2=phase_err_beats(&B,&A);
    CHECK(fabs(e2)<0.004,"after 14 s the phase holds within 0.004 beat (%.4f) at 0.5 ms of network delay",e2);
    CHECK(B.pitch_q16/65536.0>tgt*0.985&&B.pitch_q16/65536.0<tgt*1.015,"and the hold band is the 1.5 %% one (%.4fx)",B.pitch_q16/65536.0);
    B.beats+=0.9; int32_t p0=B.pitch_q16; run_s(&A,&B,&now,1.2,R16,500);
    CHECK(B.s.err_q16<0||B.pitch_q16>p0,"0.9 beat ahead reads as 0.1 behind: B speeds up (pitch %.4f -> %.4f)",p0/65536.0,B.pitch_q16/65536.0);
    run_s(&A,&B,&now,6,R16,500); CHECK(fabs(phase_err_beats(&B,&A))<0.004,"and is back in within 7 s (%.4f)",phase_err_beats(&B,&A));
    printf("[2] SYNC off: tempo takeover — the pitch stays until the fader passes through it\n");
    int32_t synced=B.pitch_q16; mdj_sync_press(&B.s,now); CHECK(!B.s.sync&&B.s.takeover,"SYNC off: parked, takeover armed (fader at 0.00 %%, deck at %+.2f %%)",(synced-65536)/655.36);
    CHECK(mdj_sync_fader(&B.s,65536+1000,R16)==synced,"the fader at +1.5 %% (below the parked +3.2 %%): the deck keeps %+.2f %%",(synced-65536)/655.36);
    CHECK(mdj_sync_fader(&B.s,65536+3000,R16)==65536+3000&&!B.s.takeover,"the fader passing through to +4.6 %%: the deck follows it again");
    CHECK(mdj_sync_fader(&B.s,65536,R16)==65536,"and from then on every move");
    printf("[3] MASTER on B while A is master: B asks A, A yields and names B (Mh), B asserts, A drops it with Sync_n = one more; pressed again: released\n");
    uint32_t sn=A.s.sync_n; mdj_sync_master_press(&B.s,now); CHECK(B.s.req_to==A.num&&!B.s.master,"B's request is out to A; B is not master yet");
    int seen_mh=0; for(int i=0;i<150;i++){ step(&A,&B,&now,R16,500); if(A.s.master&&A.s.mh==B.num) seen_mh=1; }
    CHECK(B.s.master&&!A.s.master&&seen_mh&&A.s.sync_n==sn+1&&A.s.mh==0xff&&!B.s.req_to,"B is master, A dropped it after naming B in Mh; A's Sync_n %u -> %u, Mh back to ff",sn,A.s.sync_n);
    mdj_sync_master_press(&B.s,now); run_s(&A,&B,&now,0.3,R16,500); CHECK(!B.s.master&&!A.s.master,"released: nobody is master"); }
  printf("[4] the unsolicited handoff: master A's track is unloaded while B is synced and playing -> A names B, B takes master\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12800,0.25,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,3,R16,300);
    CHECK(A.s.master&&B.s.sync&&B.s.locked,"A master, B synced and locked");
    A.has_track=0; A.playing=0; run_s(&A,&B,&now,0.5,R16,300);
    CHECK(B.s.master&&!B.s.sync&&!A.s.master&&B.s.handovers==1,"A has no track: it named B, B is master now, A is not");
    A.has_track=1; A.playing=1; A.track=12; A.beats=0.4; mdj_sync_press(&A.s,now); run_s(&A,&B,&now,4,R16,300);
    CHECK(A.s.sync&&!A.s.master&&fabs(phase_err_beats(&A,&B))<0.01,"A loads a track and presses SYNC: it follows B now (phase %.4f)",phase_err_beats(&A,&B));
    B.playing=0; run_s(&A,&B,&now,0.5,R16,300);
    CHECK(A.s.master&&!B.s.master,"master B pauses while A is synced and playing: B hands master to A (a CDJ does the same)");
    printf("[5] a master that falls silent: kept 8 s (a player of ours loading a long track is silent for seconds), then forgotten and the synced, playing deck takes master\n");
    B.playing=1; run_s(&A,&B,&now,2,R16,300); CHECK(B.s.sync&&A.s.master&&B.s.locked,"B kept its SYNC through losing master: it follows A, locked");
    int64_t t0=now; A.silent=1; for(int i=0;i<500*4;i++) step(&A,&B,&now,R16,300);
    CHECK(!B.s.master&&B.s.sync&&mdj_sync_peer(&B.s,A.num)!=0,"A silent for 4 s: still its follower (no takeover inside 8 s)");
    for(int i=0;i<500*5;i++) step(&A,&B,&now,R16,300);
    CHECK(B.s.master&&mdj_sync_peer(&B.s,A.num)==0&&now-t0>=8000000,"A silent for 9 s: forgotten after 8 s, B took master"); }
  printf("[6] out of range: a 150 BPM master, a 100 BPM track, ±6 %%: parked at the bound and flagged; a 140 BPM track at ±16 %% fits\n");
  { fresh(); player_t A,B; pl_init(&A,1,15000,0.0,11); pl_init(&B,2,10000,0.0,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R6,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R6,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,1,R6,300);
    CHECK(B.s.out_of_range&&B.pitch_q16==65536+R6,"150/100 = 1.5x: out of range, pitch parked at +6 %% (%.3fx)",B.pitch_q16/65536.0);
    B.bpm100=14000; mdj_sync_resync(&B.s); run_s(&A,&B,&now,6,R16,300);
    CHECK(!B.s.out_of_range&&fabs(B.pitch_q16/65536.0-15000.0/14000.0)<0.002,"a 140 BPM track at ±16 %% (resync on load): in range, %.4fx",B.pitch_q16/65536.0); }
  printf("[7] two MASTER presses at once with no master: the lower number keeps it; a status carrying our own number is ignored; a master with no tempo is not followed\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12800,0.0,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); mdj_sync_master_press(&B.s,now); CHECK(A.s.master&&B.s.master,"both took it (nobody was master)");
    run_s(&A,&B,&now,0.3,R16,300); CHECK(A.s.master&&!B.s.master,"A (player 1) keeps master, B dropped it");
    mdj_pl_status_t me; memset(&me,0,sizeof me); me.dev=1; me.flags=MDJ_PL_F_MASTER; mdj_sync_status_rx(&A.s,&me,1,"X",now); CHECK(A.s.master&&A.s.npeer==1,"a status carrying our own number changes nothing");
    mdj_sync_press(&B.s,now); A.bpm100=0; run_s(&A,&B,&now,1,R16,300);
    CHECK(B.s.sync&&B.pitch_q16==65536,"the master without a tempo (no grid): B stays at its own pitch"); }
  printf("[8] SYNC on with no player to follow never deadens the fader; a master appearing takes over, SYNC off hands back by takeover\n");
  { mdj_sync_t s; mdj_sync_init(&s,3); mdj_sync_press(&s,1000000); CHECK(s.sync&&!mdj_sync_master_peer(&s),"SYNC on, nobody on the network");
    CHECK(mdj_sync_fader(&s,65536+2000,R16)==65536+2000&&mdj_sync_fader(&s,65536-3000,R16)==65536-3000,"the fader drives the pitch (no master to follow)");
    mdj_pl_status_t st; memset(&st,0,sizeof st); st.dev=4; st.flags=MDJ_PL_F_MASTER|MDJ_PL_F_PLAY; st.mm=1; st.mh=0xff; st.bpm100=12800; st.pitch1=0x100000; st.play_state=3; st.track_type=1; mdj_sync_status_rx(&s,&st,1,"CDJ",1000000); mdj_sync_beat_rx(&s,4,12800,1,1000000);
    CHECK(mdj_sync_control(&s,12000,0,1,1000000,(int32_t)(0.16*65536))&&s.pitch_q16>65536+4000,"a master appears: the sync sets the pitch (%.4fx)",s.pitch_q16/65536.0);
    CHECK(mdj_sync_fader(&s,65536,R16)==s.pitch_q16,"and the fader is parked");
    mdj_sync_press(&s,1000000); CHECK(!s.sync&&s.takeover,"SYNC off away from the fader: takeover armed"); }
  printf("[9] the handover keeps the tempo: B (124 BPM) synced to A (128) takes master when A stops — still at 128, the fader takes over only when moved through it\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,5,R16,300); double tgt=12800.0/12400.0;
    CHECK(B.s.sync&&B.s.locked&&fabs(B.pitch_q16/65536.0-tgt)<0.002,"B synced and locked at %.4fx (fader at 0.00 %%)",B.pitch_q16/65536.0);
    A.has_track=0; A.playing=0; run_s(&A,&B,&now,0.5,R16,300); int32_t p=mdj_sync_fader(&B.s,65536,R16);
    CHECK(B.s.master&&!B.s.sync&&B.s.takeover&&fabs(p/65536.0-tgt)<0.002,"A's track ended: B is master and still plays at %.4fx, not the fader's 1.0000x (takeover armed)",p/65536.0);
    CHECK(mdj_sync_fader(&B.s,65536+1311,R16)==p,"the fader to +2 %% (short of the %+.2f %% B plays at): the tempo stays",(p-65536)/655.36);
    CHECK(mdj_sync_fader(&B.s,65536+2621,R16)==65536+2621&&!B.s.takeover,"the fader through it to +4 %%: the fader has the tempo again"); }
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,5,R16,300);
    int32_t ps=B.s.pitch_q16; mdj_sync_master_press(&B.s,now); run_s(&A,&B,&now,0.3,R16,300); int32_t p=mdj_sync_fader(&B.s,65536,R16);
    CHECK(B.s.master&&!A.s.master&&abs(p-ps)<200&&B.s.takeover,"MASTER pressed on the synced B: request, yield, B is master at the synced %.4fx (takeover armed), A dropped it",p/65536.0); }
  printf("[10] SYNC on both decks with no master: they ask each other — the lower number keeps master, the other goes back to SYNC and follows\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12600,0.3,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_press(&A.s,now); mdj_sync_press(&B.s,now); CHECK(A.s.elect_num==B.num&&B.s.elect_num==A.num,"each asked the other (sync control 01)");
    run_s(&A,&B,&now,5,R16,300);
    CHECK(A.s.master&&!B.s.master&&B.s.sync&&B.s.locked&&fabs(phase_err_beats(&B,&A))<0.01,"A (player 1) is master, B is synced and locked (phase %.4f), not left unsynced",phase_err_beats(&B,&A)); }
  { fresh(); player_t A,B; pl_init(&A,1,12000,0.0,11); pl_init(&B,2,12800,0.3,22); A.has_track=0; A.playing=0; int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_press(&B.s,now); run_s(&A,&B,&now,0.5,R16,300);
    mdj_sync_press(&A.s,now); CHECK(A.s.elect_num==B.num&&!B.s.elect_num,"A (no track yet) presses SYNC and asks B; B has asked nobody (A has no track)"); run_s(&A,&B,&now,0.5,R16,300);
    CHECK(B.s.master,"B, asked, takes master although its SYNC is on");
    A.has_track=1; A.playing=1; run_s(&A,&B,&now,5,R16,300);
    CHECK(B.s.master&&!A.s.master&&A.s.sync&&B.pitch_q16==65536&&fabs(A.pitch_q16/65536.0-12800.0/12000.0)<0.002,"A loads a 120 BPM track and follows B (%.4fx); B, on air, keeps 1.0000x",A.pitch_q16/65536.0); }
  printf("[11] three units, SYNC pressed on all with nobody master and the requests in a ring: one master, the other two synced to it\n");
  { static const uint8_t nums[2][3]={{1,2,3},{1,3,2}};
    for(int v=0;v<2;v++){ fresh(); player_t P[3]; player_t*ps[3]={&P[0],&P[1],&P[2]}; int64_t now=1000000;
      for(int i=0;i<3;i++) pl_init(&P[i],nums[v][i],12000+400*(uint32_t)i,0.1*i,30+(uint32_t)i);
      for(int i=0;i<150;i++) step_n(ps,3,&now,R16,300);
      for(int i=0;i<3;i++){ P[i].s.sync=1; P[i].s.catching=1; P[i].s.elect_num=P[(i+1)%3].num; P[i].s.elect_us=now; mdj_sync_act(&P[i].s,MDJ_SYNC_ACT_CTL,P[(i+1)%3].num,MDJ_PL_SYNC_MASTER); }   /* each asks the next: a ring */
      for(int i=0;i<500*6;i++) step_n(ps,3,&now,R16,300);
      int nm=0,ns=0,lk=0; for(int k=0;k<3;k++){ nm+=P[k].s.master; ns+=P[k].s.sync&&!P[k].s.master; lk+=P[k].s.locked; }
      CHECK(nm==1&&ns==2&&lk==2,"ring %d->%d->%d->%d: %d master, %d synced and %d locked after 6 s",nums[v][0],nums[v][1],nums[v][2],nums[v][0],nm,ns,lk); } }
  printf("[12] master taken away by the other deck's MASTER: a deck whose SYNC is on follows the new master, one with SYNC off stays free at its tempo (as a CDJ)\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,5,R16,300);
    A.has_track=0; A.playing=0; run_s(&A,&B,&now,0.5,R16,300); int32_t pb=B.pitch_q16; CHECK(B.s.master&&B.s.sync_wanted&&(mdj_sync_flags(&B.s)&MDJ_PL_F_SYNC),"A's track ended: B is master by handover at %.4fx, its SYNC still lit (status F: master + sync)",pb/65536.0);
    A.has_track=1; A.playing=1; A.track=12; A.bpm100=12000; A.pitch_q16=65536; mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,5,R16,300);
    CHECK(A.s.master&&!B.s.master&&B.s.sync&&B.s.locked&&fabs(B.pitch_q16/65536.0-12000.0/12400.0)<0.002,"A loads a 120 BPM track and presses MASTER: B's SYNC is on, so it follows A — %.4fx (120/124)",B.pitch_q16/65536.0); }
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&B.s,now); run_s(&A,&B,&now,0.3,R16,300); int32_t pb=B.pitch_q16;
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,3,R16,300);
    CHECK(A.s.master&&!B.s.master&&!B.s.sync&&B.pitch_q16==pb,"B was master with SYNC off; A takes MASTER: B stays free at %.4fx",B.pitch_q16/65536.0);
    mdj_sync_master_press(&B.s,now); run_s(&A,&B,&now,0.5,R16,300); mdj_sync_press(&B.s,now); CHECK(B.s.master&&B.s.sync_wanted&&!B.s.sync,"SYNC pressed while master: lit (kept for later), nothing to follow now");
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,3,R16,300); CHECK(A.s.master&&B.s.sync&&B.s.locked,"so when A takes master back, B follows it"); }
  printf("[13] a request nobody answers (a master that ignores it): dropped after 2 s, still not master; the master leaving lets the next press take it at once\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12800,0.0,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); A.deaf=1; mdj_sync_master_press(&B.s,now); run_s(&A,&B,&now,1,R16,300);
    CHECK(B.s.req_to==A.num&&!B.s.master,"B asked, A (deaf) did not answer: B waits");
    run_s(&A,&B,&now,1.5,R16,300); CHECK(!B.s.req_to&&!B.s.master&&A.s.master,"2 s on: the request is dropped, A is still master");
    A.deaf=0; A.silent=1; run_s(&A,&B,&now,8.5,R16,300); mdj_sync_master_press(&B.s,now); CHECK(B.s.master,"A gone (8 s): MASTER on B takes it at once"); }
  printf("[14] a DJM as tempo master (mixer status, its beat packets): B follows its tempo and phase\n");
  { mdj_sync_t s; mdj_sync_init(&s,2); int64_t now=1000000; double beats=0.37; int32_t pitch=65536; const uint32_t mbpm=12000, my=11600;
    for(int i=0;i<500*8;i++){ now+=2000; double mb=(now-1000000)*mbpm/6e9;
      if(i%100==0){ mdj_pl_status_t st; memset(&st,0,sizeof st); st.dev=0x21; st.is_mixer=1; st.flags=0xf0; st.bpm100=(uint16_t)mbpm; st.pitch1=0x100000; st.mh=0xff; mdj_sync_status_rx(&s,&st,0x21,"DJM-2000nexus",now); }
      if(floor(mb)>floor(mb-2000*mbpm/6e9)) mdj_sync_beat_rx(&s,0x21,mbpm,1,now-(int64_t)((mb-floor(mb))*6e9/mbpm));
      if(i==10) mdj_sync_press(&s,now);
      beats+=2000*my/6e9*(pitch/65536.0); double f=beats-floor(beats); if(mdj_sync_control(&s,my,(uint32_t)(f*65536.0)&0xffff,1,now,R16)) pitch=s.pitch_q16; }
    double mb=(now-1000000)*mbpm/6e9, d=(beats-floor(beats))-(mb-floor(mb)); if(d>=0.5) d-=1; if(d<-0.5) d+=1;
    CHECK(mdj_sync_master_peer(&s)&&mdj_sync_master_peer(&s)->is_mixer&&fabs(pitch/65536.0-120.0/116.0)<0.002&&fabs(d)<0.01,"B follows the mixer at %.4fx (120/116), %.4f beat off",pitch/65536.0,d); }
  printf("[16] sync control from a DJM: 10 sync on, 20 off, 01 become master (by request to the master there is)\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12800,0.0,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_ctl_rx(&B.s,MDJ_PL_SYNC_ON,now); CHECK(B.s.sync,"10: SYNC on"); mdj_sync_ctl_rx(&B.s,MDJ_PL_SYNC_OFF,now); CHECK(!B.s.sync,"20: SYNC off");
    mdj_sync_ctl_rx(&B.s,MDJ_PL_SYNC_MASTER,now); run_s(&A,&B,&now,0.5,R16,300); CHECK(B.s.master&&!A.s.master,"01: B asked A for master and has it"); }
  printf("[17] a master that stalls (a long track load runs in our main loop: no status meanwhile): 3.5 s is no takeover — back with a new track,\n"
         "     stopped, it hands master to the synced, playing deck (the unsolicited handoff) and that deck's tempo never moves (review finding 2)\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,5,R16,300);
    double tgt=12800.0/12400.0; int32_t lo=B.pitch_q16,hi=B.pitch_q16;
    A.silent=1; A.playing=0; for(int i=0;i<500*35/10;i++){ step(&A,&B,&now,R16,300); if(B.pitch_q16<lo) lo=B.pitch_q16; if(B.pitch_q16>hi) hi=B.pitch_q16; }
    CHECK(!B.s.master&&B.s.sync&&!B.s.handovers,"A silent 3.5 s while loading: B still follows A, no takeover");
    A.silent=0; A.bpm100=12000; A.track=12; A.beats=0.0; for(int i=0;i<500*2;i++){ step(&A,&B,&now,R16,300); if(B.pitch_q16<lo) lo=B.pitch_q16; if(B.pitch_q16>hi) hi=B.pitch_q16; }
    CHECK(B.s.master&&!A.s.master&&B.s.handovers==1&&fabs(lo/65536.0-tgt)<0.016&&fabs(hi/65536.0-tgt)<0.016,"A back with a stopped 120 BPM track: it named B, B is master at %.4f..%.4fx (it played %.4fx), no step to A's new tempo",lo/65536.0,hi/65536.0,tgt); }
  printf("[18] two masters after a long silence: the playing deck keeps master; both playing, the lower number keeps it and the other, on air,\n"
         "     turns SYNC off at its tempo instead of jumping to the other's (review finding 2: -6.3 %% in the review's run)\n");
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,5,R16,300); double tgt=12800.0/12400.0;
    A.silent=1; A.deaf=1; A.playing=0; run_s(&A,&B,&now,9,R16,300);
    CHECK(B.s.master&&A.s.master&&B.s.handovers==1,"A silent and deaf 9 s (stalled): B took master after 8 s, A still thinks it is master");
    int32_t pb=B.pitch_q16; A.silent=0; A.deaf=0; A.bpm100=12000; A.track=12; run_s(&A,&B,&now,1,R16,300);
    CHECK(B.s.master&&!A.s.master&&B.pitch_q16==pb&&fabs(pb/65536.0-tgt)<0.016,"A back stopped (a new 120 BPM track): two masters, B plays and keeps it at %.4fx; A dropped it",B.pitch_q16/65536.0); }
  { fresh(); player_t A,B; pl_init(&A,1,12800,0.0,11); pl_init(&B,2,12400,0.2,22); int64_t now=1000000; run_s(&A,&B,&now,0.3,R16,300);
    mdj_sync_master_press(&A.s,now); run_s(&A,&B,&now,0.3,R16,300); mdj_sync_press(&B.s,now); run_s(&A,&B,&now,5,R16,300);
    A.silent=1; A.deaf=1; run_s(&A,&B,&now,9,R16,300); int32_t pb=B.pitch_q16;
    A.silent=0; A.deaf=0; A.bpm100=12000; A.track=12; A.beats=0.0; int32_t lo=pb,hi=pb; for(int i=0;i<500*3;i++){ step(&A,&B,&now,R16,300); if(B.pitch_q16<lo) lo=B.pitch_q16; if(B.pitch_q16>hi) hi=B.pitch_q16; }
    CHECK(A.s.master&&!B.s.master&&!B.s.sync&&B.s.sync_dropped&&lo==pb&&hi==pb,"A back playing a 120 BPM track (CONTINUE): both play, A (player 1) keeps master; B's SYNC goes off and B stays at %.4fx (not 120/124 = %.4f)",pb/65536.0,12000.0/12400.0);
    CHECK(mdj_sync_fader(&B.s,65536,R16)==pb&&B.s.takeover,"B's fader (at 0 %%) takes over only where it passes through %.4fx",pb/65536.0); }
  printf("[19] a network of 15 devices (14 others: more than the table's 12): the master and the deck we follow are never dropped to make room\n"
         "     (review finding 3: with 9 the master was dropped every few statuses and its follower took master 1200 times in 20 s)\n");
  { fresh(); player_t P[15]; player_t*ps[15]; int64_t now=1000000; static const uint8_t nums[15]={1,2,3,4,5,6,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19};
    for(int i=0;i<15;i++){ pl_init(&P[i],nums[i],12000+50*(uint32_t)i,0.1*i,40+(uint32_t)i); ps[i]=&P[i]; if(i>=2) P[i].playing=i%2; }
    for(int i=0;i<150;i++) step_n(ps,15,&now,R16,300);
    mdj_sync_master_press(&P[0].s,now); for(int i=0;i<150;i++) step_n(ps,15,&now,R16,300); mdj_sync_press(&P[1].s,now);
    int flips=0, lost=0, was=P[1].s.master; for(int i=0;i<500*20;i++){ step_n(ps,15,&now,R16,300); if(P[1].s.master!=was){ flips++; was=P[1].s.master; } if(!mdj_sync_peer(&P[1].s,1)) lost++; }
    CHECK(P[1].s.npeer==MDJ_SYNC_PEERS&&!flips&&!lost&&!P[1].s.handovers&&P[0].s.master&&P[1].s.sync&&P[1].s.locked,"20 s: the table full (%d), the master never dropped (%d polls without it), no takeover (%d flips), player 2 locked to player 1",P[1].s.npeer,lost,flips); }
  printf("[20] MASTER needs a player number: before the claim is done the button does nothing\n");
  { mdj_sync_t s; mdj_sync_init(&s,0); mdj_sync_master_press(&s,1000000); CHECK(!s.master&&!s.req_to,"no number: MASTER not taken");
    s.my_num=3; mdj_sync_master_press(&s,1000000); CHECK(s.master,"player 3: MASTER taken (nobody else had it)"); }
  if(argc>1) replay(argv[1]);
  printf("%s: %d failure(s)\n",fails?"FAILED":"PASSED",fails); return fails?1:0;
}
