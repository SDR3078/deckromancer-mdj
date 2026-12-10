/* mdj_sync.h — BEAT SYNC / MASTER between players (Addenda 53, 55): the logic, with no sockets in it.
 *
 * Since Addendum 55 it speaks Pro DJ Link's terms (mdj_prolink.h), so CDJs, DJM mixers and our own players agree on one
 * tempo master. Every device's STATUS (port 50002, ~5 a second and on each change) says whether it plays, has a track,
 * is MASTER or synced, its tempo, its handoff field Mh and its Sync_n; a player's BEAT packet (50001) arrives on each beat
 * it plays — its arrival is the beat. From those a synced deck derives (the controller, unchanged since Addendum 53):
 *   tempo   pitch = master tempo / the local BPM of its own grid at the playhead (clamped to the tempo range: out of
 *           range -> the pitch sits at the bound and the screen says so, like a CDJ's flashing BPM);
 *   phase   the master's beat phase now = (now - its last beat) x tempo, against our own phase from the grid: the error,
 *           wrapped to the nearest half beat (beats, not bars — the CDJ's BEAT SYNC), is taken out by a bounded tempo
 *           offset: the full bound beyond 0.05 beat of error and proportional inside it — up to 8 % right after SYNC was
 *           pressed (the "catch"), 1.5 % once in (a nudge drifts back at that rate), with a 1 ms dead band.
 * MASTER, the protocol's way (the dysentery analysis, "Tempo Master Handoff", and the real CDJ/DJM capture tests/sync_test.c
 * replays): with no master anywhere a deck simply becomes master. Otherwise the deck that wants it sends the master a takeover
 * REQUEST (0x26); the master answers YIELD (0x27) and names the newcomer in Mh of its status; the newcomer, seeing its own
 * number there, asserts master; the old master, seeing that, drops it, sets Mh back to ff and its Sync_n to one more than any
 * other player's. A master that STOPS (paused, track ended or unloaded) while another deck is synced and playing names that deck
 * in Mh unasked (the "unsolicited handoff"), and it takes over. SYNC CONTROL packets (0x2a: sync on 10, off 20, become master 01,
 * as a DJM's touch screen sends) act as the buttons. A master that falls silent for 8 s is gone (four missed keep-alives, as the
 * device table counts: a player of ours loading a long track from the main loop is silent for seconds — Addendum 55 review finding 2):
 * a synced, playing deck takes master. SYNC is a button state of its own, kept across MASTER as a CDJ keeps it (the capture: a synced player that takes
 * master still shows SYNC, and follows the new master once it loses the role): a deck that loses master follows the new one if
 * its SYNC is on and stays free at its tempo if not. (Addendum 53 freed every deck that lost master, to spare a deck on air a
 * tempo step; a CDJ does not, and a mixed set of players must behave as one.) Our own choices where the protocol leaves them:
 *   - SYNC pressed with no master anywhere asks the peer it hears (playing first) to become master, with a sync control 01;
 *   - two masters with no handoff between them (two MASTER presses at once, a master back after a silence, a network split and
 *     joined): the deck that is PLAYING keeps it; both playing or both not, the lower player number. A deck that loses master this
 *     way while it plays does not follow the other master, whose tempo may be anything: its SYNC goes off and it stays at its tempo
 *     (the fader takes over where it passes through it); stopped, it follows as after a handoff (Addendum 55 review finding 2: an
 *     on-air deck jumped 6 % to a stalled master's new track);
 *   - MASTER needs a player number: before the claim is done (or with no free number) the button does nothing (two masters later);
 *   - the peer table never drops the master, the deck we follow or one a request is pending with to make room (review finding 3);
 *   - taking master keeps the tempo the deck plays at — for a synced deck the master's tempo it matched, without the phase
 *     correction of that moment (a catch runs up to 8 % off); the tempo fader of a synced deck is parked and takes over again
 *     only once it passes through that pitch (the CDJ's tempo takeover), so nothing jumps.
 * Time is the caller's monotonic microsecond clock (a beat's time is the kernel's receive time of its packet, minus the one-way
 * delay where it is known). Everything integer; it runs in the input loop, not in the audio thread. */
#ifndef MDJ_SYNC_H
#define MDJ_SYNC_H
#include <stdint.h>
#include <string.h>
#include "mdj_prolink.h"

#define MDJ_SYNC_PEERS 12                    /* as many as the device table (mdj_prolink.h MDJ_PL_DEVS): players 1..6, mixers, rekordbox and Beat Link instances */
#define MDJ_SYNC_PEER_TIMEOUT_US   3000000   /* no status for 3 s: the peer is gone */
#define MDJ_SYNC_MASTER_GONE_US    8000000   /* ... but the master (and the deck we follow): 8 s, four missed keep-alives (review finding 2) */
#define MDJ_SYNC_STATUS_US          200000   /* our status: five a second while nothing changes (a CDJ's rate) */
#define MDJ_SYNC_REQ_TIMEOUT_US    2000000   /* a takeover request (or a handoff we offered) not completed in 2 s is dropped */
#define MDJ_SYNC_CATCH_Q16            5243   /* 8 %: the tempo offset bound right after SYNC */
#define MDJ_SYNC_HOLD_Q16              983   /* 1.5 %: the bound once the phase is in */
#define MDJ_SYNC_IN_Q16                655   /* 0.01 beat: the phase counts as caught */
#define MDJ_SYNC_DEAD_Q16              131   /* 0.002 beat (~1 ms): no correction inside this */
#define MDJ_SYNC_KNEE_Q16             3277   /* 0.05 beat: the full bound applies beyond this, proportional inside */

typedef struct {
  uint8_t num;                   /* the device number: players 1..6, 0x21 a DJM, 0x11+ rekordbox */
  uint32_t ip, bpm100, track_id, sync_n;   /* bpm100: the effective tempo x100 (the track's BPM at the playhead x pitch); 0 = none */
  int64_t  beat_us;              /* OUR clock at its last beat (a beat packet's arrival minus the one-way delay); 0 = none yet */
  int64_t  seen_us;              /* its last status */
  uint8_t  beat_no, playing, master, sync, has_track, is_mixer, mh;   /* mh: its handoff field (0xff: none) */
  int8_t   key, key_shift;       /* the track's key (mdj_keyname.h index, -1 unknown) and its key shift: from a CDJ-3000's status or an MDJ's beacon */
  char     name[21];
} mdj_peer_t;

enum { MDJ_SYNC_ACT_REQ=1, MDJ_SYNC_ACT_YIELD, MDJ_SYNC_ACT_CTL };   /* what the caller must send: a takeover request, a yield, a sync control */
typedef struct { uint8_t kind, to, cmd; } mdj_sync_act_t;
typedef struct {
  uint8_t my_num;                /* our player number (0 until the claim is done: no status, no actions) */
  int sync, master;              /* our SYNC and MASTER */
  uint8_t mh;                    /* our handoff field: 0xff, or the player we are handing master to */
  uint32_t sync_n;               /* our Sync_n */
  uint8_t req_to; int64_t req_us; int yielded;   /* our takeover request in flight: to whom, since when, answered */
  int64_t mh_us;                 /* when we named mh */
  uint8_t elect_num; int64_t elect_us;   /* the peer we asked to become master (SYNC with no master), and when */
  mdj_peer_t peer[MDJ_SYNC_PEERS]; int npeer;
  uint8_t follow_num;            /* the master we follow */
  int32_t  pitch_q16;            /* the pitch the sync drives the deck with (while synced, and parked after) */
  int32_t  target_q16;           /* the tempo match alone (the master's tempo / our grid's, in the range): what a synced deck keeps when it becomes master */
  int32_t  fader_q16;            /* the fader's own pitch, as the app last computed it */
  int      takeover;             /* SYNC released: the fader drives the deck again only once it has passed through pitch_q16 */
  int      catching;             /* first lock after SYNC: the wider correction bound until the phase is in */
  int      out_of_range;         /* the master's tempo is outside our tempo range: parked at the bound */
  int      locked;               /* the phase is within 0.02 beat of the master */
  int32_t  err_q16;              /* the last phase error, beats Q16, + = we are ahead (for the screen and the tests) */
  int64_t  tx_due_us; int changed;   /* status pacing: due time, and "send one now" after a state change */
  int      handovers;            /* statistics: times this deck took master by a handover it did not ask for */
  int      sync_wanted;          /* while master: the SYNC button (lit on a CDJ, followed once master is lost) */
  int      me_playing, me_track;  /* our deck, as the last tick saw it (the two-masters rule) */
  int64_t  master_us;             /* when we last took master */
  int      master_silent;         /* ... and whether because the master we followed fell silent */
  int      sync_dropped;          /* master lost to another master while playing: SYNC went off instead of following (for the app's toast; it clears it) */
  mdj_sync_act_t act[8]; int nact;   /* actions for the caller (mdj_sync_take_acts empties it) */
} mdj_sync_t;

static inline void mdj_sync_init(mdj_sync_t*s,uint8_t my_num){ memset(s,0,sizeof *s); s->my_num=my_num; s->mh=0xff; s->pitch_q16=65536; s->fader_q16=65536; }
static inline void mdj_sync_act(mdj_sync_t*s,uint8_t kind,uint8_t to,uint8_t cmd){ if(s->nact<8){ s->act[s->nact].kind=kind; s->act[s->nact].to=to; s->act[s->nact].cmd=cmd; s->nact++; } }
static inline void mdj_sync_take_acts(mdj_sync_t*s){ s->nact=0; }
__attribute__((noinline,unused)) static mdj_peer_t* mdj_sync_peer(mdj_sync_t*s,uint8_t num){ for(int i=0;i<s->npeer;i++) if(s->peer[i].num==num) return &s->peer[i]; return 0; }
/* the master among the peers: one that says so — while a handoff runs both do, and the one not handing it over (mh ff) is it */
__attribute__((noinline,unused)) static mdj_peer_t* mdj_sync_master_peer(mdj_sync_t*s){
  mdj_peer_t*m=0; for(int i=0;i<s->npeer;i++){ mdj_peer_t*p=&s->peer[i]; if(!p->master) continue; if(!m||(m->mh!=0xff&&p->mh==0xff)||((p->mh==0xff)==(m->mh==0xff)&&p->num<m->num)) m=p; }
  return m;
}
static inline void mdj_sync_touch(mdj_sync_t*s){ s->changed=1; }   /* something a peer should hear of now (a transport press): our next status goes out at once */
/* taking master keeps the tempo the deck plays at: from a synced state (a handover, or MASTER pressed while synced) the pitch the sync
 * had set stays and the fader takes over only once it passes through it — no lurch to the fader's position; a takeover already armed
 * (SYNC went off before) stays armed for the same reason (Addendum 53 reviews) */
static inline void mdj_sync_take_master(mdj_sync_t*s){ int keep=(s->sync&&!s->master)||s->takeover; if(s->sync&&!s->master&&s->target_q16) s->pitch_q16=s->target_q16;   /* the matched tempo, without the phase correction of the moment (a catch's offset is up to 8 %) */
  if(!s->master) s->sync_wanted=s->sync; s->master=1; s->sync=0; s->mh=0xff;
  s->req_to=0; s->yielded=0; s->elect_num=0; s->catching=0; s->locked=0; s->out_of_range=0; s->follow_num=0; s->changed=1;
  s->takeover=keep&&(s->fader_q16>s->pitch_q16?s->fader_q16-s->pitch_q16:s->pitch_q16-s->fader_q16)>66; }
/* we stop being master: Sync_n = one more than any other player's; with SYNC on we follow the new master (catching its phase),
 * with SYNC off we stay free at our tempo. follow=0 (master lost to another master while we play: review finding 2): SYNC goes off
 * instead, the deck stays at its tempo and an armed fader takeover stays armed */
static inline void mdj_sync_drop_master_(mdj_sync_t*s,int follow){
  uint32_t mx=s->sync_n; for(int i=0;i<s->npeer;i++) if(s->peer[i].sync_n>mx) mx=s->peer[i].sync_n;
  s->master=0; s->mh=0xff; s->sync_n=mx+1; s->changed=1;
  if(s->sync_wanted&&follow){ s->sync=1; s->catching=1; s->locked=0; s->takeover=0; s->follow_num=0; }
  else if(s->sync_wanted){ s->sync=0; s->sync_dropped=1; s->takeover=(s->fader_q16>s->pitch_q16?s->fader_q16-s->pitch_q16:s->pitch_q16-s->fader_q16)>66; }
  s->sync_wanted=0; }
static inline void mdj_sync_drop_master(mdj_sync_t*s){ mdj_sync_drop_master_(s,1); }
static inline mdj_peer_t* mdj_sync_pick(mdj_sync_t*s){ mdj_peer_t*best=0; for(int i=0;i<s->npeer;i++){ mdj_peer_t*p=&s->peer[i]; if(!p->has_track||p->is_mixer) continue; if(!best||(p->playing&&!best->playing)) best=p; } return best; }
/* a peer the table must keep when it is full (review finding 3: with 9 devices the master was the one dropped, and its follower took
 * master again and again): the master, the deck we follow, one we asked or named or asked to be master */
static inline int mdj_sync_peer_kept(const mdj_sync_t*s,const mdj_peer_t*q){
  return q->master||(s->follow_num&&q->num==s->follow_num)||(s->req_to&&q->num==s->req_to)||(s->mh!=0xff&&q->num==s->mh)||(s->elect_num&&q->num==s->elect_num); }
/* how long a silent peer stays: the master and the deck we follow 8 s, the others 3 s */
static inline int64_t mdj_sync_peer_life(const mdj_sync_t*s,const mdj_peer_t*q){ return q->master||(s->follow_num&&q->num==s->follow_num)?MDJ_SYNC_MASTER_GONE_US:MDJ_SYNC_PEER_TIMEOUT_US; }
/* a status arrived (a CDJ's or a mixer's, decoded by mdj_prolink.h; or the sim's PEER event) */
static inline void mdj_sync_status_rx(mdj_sync_t*s,const mdj_pl_status_t*st,uint32_t ip,const char*name,int64_t now_us){
  if(!st->dev||st->dev==s->my_num) return;
  mdj_peer_t*p=mdj_sync_peer(s,st->dev);
  if(!p){ if(s->npeer>=MDJ_SYNC_PEERS){ int old=-1;                                   /* full: the least recently heard that matters to nobody */
      for(int i=0;i<s->npeer;i++){ const mdj_peer_t*q=&s->peer[i]; if(mdj_sync_peer_kept(s,q)) continue; if(old<0||q->seen_us<s->peer[old].seen_us) old=i; }
      if(old<0) return; p=&s->peer[old]; } else p=&s->peer[s->npeer++];
    memset(p,0,sizeof *p); p->num=st->dev; p->key=-1; }
  p->ip=ip; p->seen_us=now_us; p->is_mixer=st->is_mixer; p->sync_n=st->sync_n; p->mh=st->mh;
  p->playing=mdj_pl_playing(st); p->master=mdj_pl_master(st)||(!st->is_mixer&&st->mm); p->sync=mdj_pl_synced(st);
  p->has_track=st->is_mixer?(st->bpm100&&st->bpm100!=0xffff):(st->play_state!=0&&st->track_type!=0);
  p->bpm100=st->is_mixer?(st->bpm100==0xffff?0:st->bpm100):mdj_pl_status_eff_bpm100(st); if(!p->has_track) p->bpm100=0;
  p->track_id=st->rekordbox_id^((uint32_t)st->track_dev<<24)^((uint32_t)st->track_slot<<16);
  if(st->beat_in_bar) p->beat_no=st->beat_in_bar;
  if(st->has_key){ p->key=st->key; p->key_shift=st->key_shift; }
  if(name) snprintf(p->name,sizeof p->name,"%s",name);                                  /* (a string of any length: the packet field is 20 bytes, the sim passes shorter ones) */
  if(!s->my_num) return;
  /* the handoff: the master names us -> we assert master (asked for, or unsolicited) */
  if(p->master&&p->mh==s->my_num&&!s->master){ int asked=s->req_to==p->num; mdj_sync_take_master(s); s->master_us=now_us; s->master_silent=0; if(!asked) s->handovers++; return; }
  /* we handed master to this player and it has asserted it: we drop it */
  if(s->master&&s->mh==p->num&&p->master&&p->mh!=s->my_num){ mdj_sync_drop_master(s); return; }
  /* two masters and no handoff between us (two presses at once, a master back after a silence): the playing deck keeps it, then the
   * lower number. We follow the other (SYNC on) unless we play as an established master: one that took over from a silent master, or
   * has been master for 2 s — the other is a master back from a silence, whose tempo may be anything (review finding 2). A tie inside
   * 2 s of an election (two SYNCs asking each other, two presses at once) follows: the SYNC the DJ pressed, as on a CDJ. */
  if(s->master&&p->master&&s->mh==0xff&&p->mh!=s->my_num){ int keep=s->me_playing!=p->playing?s->me_playing:s->my_num<p->num;
    if(!keep) mdj_sync_drop_master_(s,!s->me_playing||(!s->master_silent&&now_us-s->master_us<MDJ_SYNC_REQ_TIMEOUT_US)); }
}
/* a beat packet from player num: its beat is now (t_us, our clock, delay already taken off), at bpm100 effective */
static inline void mdj_sync_beat_rx(mdj_sync_t*s,uint8_t num,uint32_t bpm100,uint8_t beat_in_bar,int64_t t_us){
  mdj_peer_t*p=mdj_sync_peer(s,num); if(!p) return;                                  /* (a beat before its first status: the status comes within 200 ms) */
  p->beat_us=t_us?t_us:1; if(bpm100) p->bpm100=bpm100; if(beat_in_bar) p->beat_no=beat_in_bar;
}
/* MDJ extras (our beacon): the key and key shift of a player of ours */
static inline void mdj_sync_extra_rx(mdj_sync_t*s,uint8_t num,int8_t key,int8_t key_shift){ mdj_peer_t*p=mdj_sync_peer(s,num); if(p){ p->key=key; p->key_shift=key_shift; } }
/* a takeover request from player num: if we are master we yield (0x27 back, Mh = num in our status) */
static inline void mdj_sync_req_rx(mdj_sync_t*s,uint8_t num,int64_t now_us){
  if(!s->my_num||!s->master||!num||num==s->my_num) return;
  mdj_sync_act(s,MDJ_SYNC_ACT_YIELD,num,1); s->mh=num; s->mh_us=now_us; s->changed=1; }
/* the master's answer to our request */
static inline void mdj_sync_resp_rx(mdj_sync_t*s,uint8_t num,int yield){
  if(!s->req_to||num!=s->req_to) return; if(yield) s->yielded=1; else { s->req_to=0; s->yielded=0; s->changed=1; } }
/* MASTER button (or a sync control 01): take it — straight away when nobody is master, else ask the master; pressed while master: release */
static inline void mdj_sync_master_press(mdj_sync_t*s,int64_t now_us){
  if(s->master){ if(s->mh==0xff){ s->master=0; s->sync=s->sync_wanted; s->sync_wanted=0; if(s->sync){ s->catching=1; s->locked=0; s->follow_num=0; } s->changed=1; } return; }   /* released by its own button (not while handing it over); its SYNC as it was */
  if(s->req_to||!s->my_num) return;                                                      /* asked already (the answer is on its way); no player number yet: no MASTER (review note) */
  mdj_peer_t*m=mdj_sync_master_peer(s);
  if(!m){ mdj_sync_take_master(s); s->master_us=now_us; s->master_silent=0; return; }
  s->req_to=m->num; s->req_us=now_us; s->yielded=0; mdj_sync_act(s,MDJ_SYNC_ACT_REQ,m->num,0); }
/* SYNC button (or a sync control 10/20): on = follow the master (asking a peer to become one if there is none), off = tempo takeover */
static inline void mdj_sync_press(mdj_sync_t*s,int64_t now_us){
  if(s->master){ s->sync_wanted=!s->sync_wanted; s->changed=1; return; }                /* the master follows nobody: the button's state is kept for later */
  if(s->sync){ s->sync=0; s->catching=0; s->locked=0; s->out_of_range=0; s->follow_num=0;
    s->takeover=(s->fader_q16>s->pitch_q16?s->fader_q16-s->pitch_q16:s->pitch_q16-s->fader_q16)>66;   /* parked until the fader passes through (within 0.1 %: already there) */
    s->changed=1; return; }
  s->sync=1; s->catching=1; s->locked=0; s->takeover=0; s->changed=1; s->follow_num=0;
  if(!mdj_sync_master_peer(s)&&s->my_num){ mdj_peer_t*best=mdj_sync_pick(s); if(best){ s->elect_num=best->num; s->elect_us=now_us; mdj_sync_act(s,MDJ_SYNC_ACT_CTL,best->num,MDJ_PL_SYNC_MASTER); } }
}
/* a sync control packet: what a DJM's touch screen (or another player's SYNC with no master) asks of us */
static inline void mdj_sync_ctl_rx(mdj_sync_t*s,uint8_t cmd,int64_t now_us){
  int on=s->master?s->sync_wanted:s->sync;
  if(cmd==MDJ_PL_SYNC_ON){ if(!on) mdj_sync_press(s,now_us); }
  else if(cmd==MDJ_PL_SYNC_OFF){ if(on) mdj_sync_press(s,now_us); }
  else if(cmd==MDJ_PL_SYNC_MASTER&&!s->master) mdj_sync_master_press(s,now_us);
}
/* the tempo fader moved (or the range changed): the pitch the deck should run with. range_q16 = the tempo range (0: not known) */
static inline int32_t mdj_sync_fader(mdj_sync_t*s,int32_t fader_q16,int32_t range_q16){
  int32_t prev=s->fader_q16; s->fader_q16=fader_q16;
  if(s->sync&&!s->master&&mdj_sync_master_peer(s)) return s->pitch_q16;                 /* parked: the sync drives the pitch — only while there IS a master */
  if(s->takeover){ int through=(prev<=s->pitch_q16&&fader_q16>=s->pitch_q16)||(prev>=s->pitch_q16&&fader_q16<=s->pitch_q16);
    int at_end=range_q16>0&&((fader_q16>=65536+range_q16&&s->pitch_q16>65536+range_q16)||(fader_q16<=65536-range_q16&&s->pitch_q16<65536-range_q16));   /* parked beyond a range narrowed since: the fader's end of travel takes over */
    if(through||at_end) s->takeover=0; else return s->pitch_q16; }
  s->pitch_q16=fader_q16; return fader_q16;
}
/* housekeeping once per input poll: peers that fell silent, requests that went unanswered, the master handoffs. Returns 1 when
 * our role changed here (the status and request handlers change it too). playing/has_track: our deck's */
static inline int mdj_sync_tick(mdj_sync_t*s,int playing,int has_track,int64_t now_us){
  int changed=0; s->me_playing=playing; s->me_track=has_track;
  for(int i=0;i<s->npeer;){ if(now_us-s->peer[i].seen_us>mdj_sync_peer_life(s,&s->peer[i])){ s->peer[i]=s->peer[--s->npeer]; changed=1; } else i++; }
  if(s->req_to&&(now_us-s->req_us>MDJ_SYNC_REQ_TIMEOUT_US||!mdj_sync_peer(s,s->req_to))){ s->req_to=0; s->yielded=0; s->changed=1; }   /* no handoff came of it */
  if(s->elect_num&&(!mdj_sync_peer(s,s->elect_num)||now_us-s->elect_us>MDJ_SYNC_REQ_TIMEOUT_US)) s->elect_num=0;   /* the deck we asked has gone, or did not: ask again below */
  if(s->master){
    if(s->mh!=0xff&&(now_us-s->mh_us>MDJ_SYNC_REQ_TIMEOUT_US||!mdj_sync_peer(s,s->mh))){ s->mh=0xff; s->changed=1; }   /* named a successor that never took it */
    if(s->mh==0xff&&(!playing||!has_track)){ for(int i=0;i<s->npeer;i++){ mdj_peer_t*p=&s->peer[i]; if(p->sync&&p->playing&&!p->master&&!p->is_mixer){ s->mh=p->num; s->mh_us=now_us; s->changed=1; break; } } } }   /* stopped: unsolicited handoff to a synced, playing deck */
  else if(s->sync){
    mdj_peer_t*m=mdj_sync_master_peer(s);
    if(m){ if(m->num!=s->follow_num){ s->follow_num=m->num; s->catching=1; } s->elect_num=0; }   /* a (new) master: catch its phase */
    else if(s->follow_num&&playing&&has_track&&s->my_num){ mdj_sync_take_master(s); s->master_us=now_us; s->master_silent=1; s->handovers++; changed=1; }   /* the master we followed fell silent (or let go): a synced, playing deck takes it */
    else if(!s->elect_num&&s->my_num){ s->follow_num=0; mdj_peer_t*best=mdj_sync_pick(s); if(best){ s->elect_num=best->num; s->elect_us=now_us; mdj_sync_act(s,MDJ_SYNC_ACT_CTL,best->num,MDJ_PL_SYNC_MASTER); } }   /* nobody to follow yet: ask the peer */
  }
  if(changed) s->changed=1;
  return changed;
}
/* the phase error against the master now, beats Q16 wrapped to the nearest half beat (+ = we are ahead); MDJ_SYNC_NOERR when there is
 * nothing to compare (no master, not playing, no beat heard yet) */
#define MDJ_SYNC_NOERR 0x7fffffff
static inline int32_t mdj_sync_phase_err(mdj_sync_t*s,uint32_t my_phase_q16,int64_t now_us){
  mdj_peer_t*m=mdj_sync_master_peer(s); if(!m||!m->playing||!m->beat_us||!m->bpm100) return MDJ_SYNC_NOERR;
  int64_t el=now_us-m->beat_us; if(el<0) el=0;
  if(el>(int64_t)4*6000000000ll/m->bpm100) return MDJ_SYNC_NOERR;                      /* no beat for four beats (it stopped sending): extrapolating that far is a guess */
  uint32_t mph=(uint32_t)((((el*(int64_t)m->bpm100)/6000ll)<<16)/1000000ll)&0xffff;    /* the master's phase now: beats since its last one, fractional part, Q16 */
  int32_t err=(int32_t)(my_phase_q16&0xffff)-(int32_t)mph; if(err>=32768) err-=65536;
  if(err<-32768) err+=65536;
  return err;
}
/* the controller: our grid at the playhead (local BPM x100, beat phase Q16) -> the pitch to run with; range_q16 = the tempo range (0.16 x 65536 for ±16 %).
 * Returns 1 when the deck's pitch should be set to s->pitch_q16 (synced to a master with a tempo), else 0. */
static inline int mdj_sync_control(mdj_sync_t*s,uint32_t my_bpm100,uint32_t my_phase_q16,int playing,int64_t now_us,int32_t range_q16){
  if(!s->sync||s->master) return 0;
  mdj_peer_t*m=mdj_sync_master_peer(s); if(!m||!m->bpm100||!my_bpm100) return 0;
  int64_t target=((int64_t)m->bpm100<<16)/my_bpm100;                                     /* tempo match */
  int32_t lo=65536-range_q16, hi=65536+range_q16; s->out_of_range=target<lo||target>hi; s->target_q16=(int32_t)(target<lo?lo:target>hi?hi:target<1024?1024:target);
  int32_t corr=0;
  int32_t err=playing?mdj_sync_phase_err(s,my_phase_q16,now_us):MDJ_SYNC_NOERR;
  if(err!=MDJ_SYNC_NOERR){
    s->err_q16=err; int32_t aerr=err<0?-err:err;
    if(s->catching&&aerr<MDJ_SYNC_IN_Q16) s->catching=0;
    s->locked=aerr<MDJ_SYNC_IN_Q16*2;
    if(aerr>MDJ_SYNC_DEAD_Q16){ int32_t bound=s->catching?MDJ_SYNC_CATCH_Q16:MDJ_SYNC_HOLD_Q16;
      corr=(int32_t)(-(int64_t)err*bound/MDJ_SYNC_KNEE_Q16);                            /* the full bound from 0.05 beat of error on, proportional below */
      if(corr>bound) corr=bound;
      if(corr<-bound) corr=-bound; }
  } else { s->err_q16=0; s->locked=0; }
  int64_t p=target+((target*corr)>>16); if(p<lo) p=lo;
  if(p>hi) p=hi;
  if(p<1024) p=1024;
  s->pitch_q16=(int32_t)p; return 1;
}
/* a new track on a synced deck, or a new master: catch the phase again with the wide bound (a CDJ keeps SYNC on across a load) */
static inline void mdj_sync_resync(mdj_sync_t*s){ if(s->sync&&!s->master){ s->catching=1; s->locked=0; s->changed=1; } }
/* status pacing: one every MDJ_SYNC_STATUS_US, or now after a change */
static inline int mdj_sync_tx_due(mdj_sync_t*s,int64_t now_us){ if(s->changed||now_us>=s->tx_due_us){ s->changed=0; s->tx_due_us=now_us+MDJ_SYNC_STATUS_US; return 1; } return 0; }
/* our flags for the status: master (F bit 5, Mm), SYNC (F bit 4: a master shows the SYNC it had, as a CDJ does), Mh, Sync_n */
static inline uint8_t mdj_sync_flags(const mdj_sync_t*s){ return (uint8_t)((s->master?MDJ_PL_F_MASTER:0)|((s->sync||(s->master&&s->sync_wanted))?MDJ_PL_F_SYNC:0)); }
#endif
