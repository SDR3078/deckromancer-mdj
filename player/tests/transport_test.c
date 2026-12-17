/* transport_test — four transport fixes of test player 4 in the deck (src/mdj_deck.h, FINDINGS Addendum 75), from the DJ review:
 *   [1] CUE held, PLAY pressed (TRANSPORT-1): the preview plays on from where it has got to, and the CUE release no longer returns to
 *       the cue (Gemini's MDJ-900 manual p. 9, the CDJ-2000NXS2's cue point sampler); a preview started in SLIP PAUSE leaves no stale
 *       pause behind. The review's own sketch test (11 checks) is here, with the hold of CUE alone, two PLAYs and the back cue kept.
 *   [2] SLIP from a paused deck (TRANSPORT-5 and its check's M3): a hot cue held, LOOP IN/OUT, AUTO LOOP, RELOOP, REV and a hand on the
 *       platter (VINYL) on a deck that is merely paused act as with SLIP off — the shadow does not run through the pause, and nothing
 *       jumps ahead by the time held when it ends; from a running clock, and in SLIP PAUSE, each still slips as before.
 *   [3] AUTO LOOP with QUANTIZE pressed before the beat (TRANSPORT-3 and the check's M2): the in-point on the beat ahead is played into,
 *       the playhead going on frame by frame into the loop and round it, in phase (it jumped to the in-point, up to half a beat ahead);
 *       loops shorter than the way to their in-point (1/8, 1/4 beat) are kept (they were dropped as relocations); a paused deck stays
 *       where it is; a beat jump meanwhile moves the loop and the wait with it; a seek that lands just before the waiting in-point (PLAY
 *       in phase with SYNC) keeps the wait; LOOP IN on the beat ahead then LOOP OUT at once waits too.
 *   [4] the jog on a paused deck (PLATTER-8, TRANSPORT-6 and their checks): a turn that is not a VINYL scratch moves the playhead 1.8 s a
 *       platter turn (3840 counts: the MDJ-900's), either way, the other way with REV, clamped to the track (no end of track), heard as a
 *       short scrub that fades back to silence; CUE then sets the cue there (where the counts put it, the scrub there or not); no slip;
 *       with MASTER TEMPO on the scrub is heard at once and the stretcher is left as it was, and a turn right after a pause waits for the
 *       stretcher's tail (nothing from before the pause after the scrub); PLAY, a hand or SEARCH ends it; a window that cannot fill ends
 *       it 1 s after the last count; a playing deck's jog still nudges.
 *   test player 5 (FINDINGS Addendum 76), Sander's choices of 2026-11-17:
 *   [5] SLIP PAUSE in VINYL mode only (DECISIONS Q116, "Do what Pioneer does on their players"; the CDJ-2000NXS2's manual p.27 starts slip
 *       pausing with "Set the jog mode to VINYL."): in CDJ mode PLAY/PAUSE with SLIP on is a plain pause — nothing runs on, PLAY plays on from
 *       where it stopped — and a slip already running then (a loop, REV) holds its shadow until PLAY; in VINYL mode the slip pause as it was
 *       (Addendum 52); the mode at the pause decides.
 *   [6] a loop or REV set on a plain pause with SLIP on slips from PLAY on (DECISIONS Q121): leaving the loop or REV lands where the track
 *       would have been since that PLAY — not since the pause (test player 4's rule stays: nothing runs during it), and not where it is;
 *       with PLAY in phase (SYNC) from the phased position.
 *   [7] SEARCH on a paused deck (DECISIONS Q118): a tap moves one step, half a CD frame (1/150 s: 294 frames at 44.1 kHz, 320 at 48), heard
 *       as the frame search's scrub, the deck still paused; held, the 4x scan from MDJ_SEARCH_HOLD frames (300 ms) after the press; CUE and
 *       PLAY right after a step take the step; a playing deck scans at once, as before.
 *   test player 6g (FINDINGS Addendum 90 §4; Sander's decision of 2026-12-01, DECISIONS Q199's fourth item):
 *   [8] PLAY with SYNC onto a loop the deck stands on (RELOOP, a memory loop's CALL): PLAY in phase moves the playhead up to half a beat
 *       before the in-point, and it plays into the loop from there, in phase, as AUTO LOOP's waiting loop does ([3]); the render pulled it
 *       onto the in-point, out of phase by the move (test player 4's check, its low 2; Addendum 75 §17). Moved past the in-point it plays
 *       inside the loop as before; more than a beat before, a relocation, as before.
 * [1] to [4]'s lines end at a line of their own (verify.sh's [4] leg reads up to it), and [5] to [7]'s too ([7]'s).
 * A 20 s ramp track (each sample is its frame / 8), 128 BPM from frame 0, 44.1 kHz. */
#include "mdj_deck.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RATE 44100
static int fails=0;
#define CHECK(cond,msg,...) do{ if(cond) printf("  ok   " msg "\n",##__VA_ARGS__); else { printf("  FAIL " msg "\n",##__VA_ARGS__); fails++; } }while(0)
static void run(mdj_deck_t*d,uint32_t frames){ static int16_t buf[1024*2]; while(frames){ uint32_t n=frames>1024?1024:frames; mdj_deck_render(d,buf,n); frames-=n; } }
/* the hand on the platter, still, for `frames` (2 ms polls, rendering between them) */
static void hold_still(mdj_deck_t*d,uint32_t frames){ static int16_t buf[88*2]; for(uint32_t f=0;f<frames;f+=88){ mdj_jog(d,0,2000,1); mdj_deck_render(d,buf,88); } }
static uint32_t shadow(const mdj_deck_t*d){ return (uint32_t)(d->slip_pos>>32); }
/* [3]: where a forward playhead from `start` is after `n` frames at 1.0 through the loop [in,out) */
static uint32_t looped(uint32_t start,uint32_t n,uint32_t in,uint32_t out){ uint32_t p=start+n; while(p>=out) p-=out-in; return p; }
/* [4]: `polls` input polls 2 ms apart, `cnt` counts each — the jog model's feed and, since test player 6b, the nudge's (every read: mdj_nudge.h) —
 * the deck rendered between them (88 frames); what came out, summed (|L|). g_jexp: the frames a playing deck should move in those renders at the
 * rate each poll left it (Q16 frames, 88 x (1 + the nudge)) */
static int64_t g_jexp;
static long jogp(mdj_deck_t*d,int polls,int cnt,int touched){ static int16_t b[88*2]; long e=0; for(int i=0;i<polls;i++){ mdj_jog(d,(int16_t)cnt,2000,touched); mdj_deck_nudge_read(d,cnt,2000);
    g_jexp+=88*(int64_t)(65536+d->nudge_q16); mdj_deck_render(d,b,88); for(int k=0;k<88;k++) e+=labs((long)b[k*2]); } return e; }
/* [4]: SLIP on, MASTER TEMPO on, playing 0.5 s from P, PLAY (SLIP PAUSE), 0.3 s, 20 polls of `cnt` counts (0: the same time without a
 * search), CUE pressed and let go when `cue`, then PLAY: where it lands (on the shadow, less what the stretcher holds) */
static uint32_t slip_mt_landing(mdj_deck_t*d,const int16_t*src,uint32_t F,mdj_grid_t g,uint32_t P,int cnt,int cue){
  mdj_deck_free(d); mdj_deck_init(d,src,F,RATE,g); d->quantize=0; d->ticks_per_rev=3840; mdj_clock_seek(&d->clk,P); mdj_slip_set(d,1); mdj_master_tempo(d,1); d->clk.playing=1;
  run(d,RATE/2); mdj_play_pause(d); run(d,RATE*3/10); jogp(d,20,cnt,0); if(cue){ mdj_cue_press(d); mdj_cue_release(d); } mdj_play_pause(d); return mdj_pos(d); }
/* [4]: a decoded-PCM window that cannot fill past w_hole (the real player's mdj_pcm.h, which the engine reads through weak references; a
 * window miss there renders nothing and asks the decoder again): frames below it come from the track, each read counted */
struct mdj_pcm { int unused; };
static const int16_t*w_src; static uint32_t w_hole; static long w_reads, w_misses;
int mdj_pcm_taps(struct mdj_pcm*w,uint32_t ip,const int16_t**s){ (void)w; w_reads++; if(ip+2>=w_hole) return 0; *s=w_src+(ip-1)*2; return 1; }
int mdj_pcm_taps16(struct mdj_pcm*w,uint32_t ip,const int16_t**s){ (void)w; (void)ip; (void)s; return 0; }
void mdj_pcm_miss_cb(struct mdj_pcm*w,uint32_t ip){ (void)w; (void)ip; w_misses++; }

int main(void){
  uint32_t F=RATE*20; int16_t*src=malloc((size_t)F*4); for(uint32_t i=0;i<F;i++){ src[2*i]=(int16_t)((i/8)&0x7fff); src[2*i+1]=src[2*i]; }
  static mdj_beat_t b[64]; uint32_t BL=(uint32_t)((uint64_t)RATE*6000/12800); for(int i=0;i<64;i++){ b[i].frame=(uint32_t)i*BL; b[i].bpm100=12800; b[i].beat=(uint8_t)(i%4+1); }
  mdj_grid_t g={b,64}; mdj_deck_t d;
  printf("[1] CUE held, then PLAY (TRANSPORT-1)\n");
  mdj_deck_init(&d,src,F,RATE,g); mdj_clock_seek(&d.clk,3*BL);
  mdj_cue_press(&d); run(&d,RATE/2); uint32_t p1=mdj_pos(&d);
  mdj_play_pause(&d); CHECK(d.clk.playing,"paused, CUE held (the preview), PLAY: it keeps playing (playing %d)",d.clk.playing);
  run(&d,RATE/4); mdj_cue_release(&d); CHECK(d.clk.playing&&mdj_pos(&d)>p1,"CUE let go after PLAY: still playing, not back at the cue (pos %u > %u, cue %u)",mdj_pos(&d),p1,d.cue);
  run(&d,RATE/4); CHECK(d.clk.playing&&mdj_pos(&d)>p1+RATE/2-64,"plays on: pos %u",mdj_pos(&d));
  mdj_cue_press(&d); CHECK(!d.clk.playing&&mdj_pos(&d)==d.cue,"CUE while playing: back cue, paused (as before)");
  mdj_cue_release(&d); mdj_cue_press(&d); run(&d,RATE/2); mdj_cue_release(&d); CHECK(!d.clk.playing&&mdj_pos(&d)==d.cue,"CUE held alone, then let go: back at the cue, paused (as before)");
  mdj_play_pause(&d); run(&d,RATE/2); mdj_cue_press(&d); mdj_play_pause(&d); run(&d,RATE/4); mdj_cue_release(&d);
  CHECK(d.clk.playing&&mdj_pos(&d)>=d.cue+RATE/4-64,"back cue, PLAY while CUE is still held, CUE let go: playing on from the cue (pos %u, cue %u)",mdj_pos(&d),d.cue);
  mdj_cue_press(&d); mdj_cue_release(&d); mdj_cue_press(&d); run(&d,RATE/4); mdj_play_pause(&d); mdj_play_pause(&d); uint32_t p2=mdj_pos(&d);
  mdj_cue_release(&d); CHECK(!d.clk.playing&&mdj_pos(&d)==p2,"PLAY twice during the preview: the second pauses, and CUE let go leaves it there (pos %u, cue %u)",mdj_pos(&d),d.cue);
  mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); mdj_clock_seek(&d.clk,3*BL); mdj_slip_set(&d,1); mdj_play_pause(&d); run(&d,RATE/2); mdj_play_pause(&d); run(&d,RATE/2);
  CHECK(d.slip_paused&&d.slipping,"SLIP on, PLAY and PLAY: SLIP PAUSE (the shadow runs on)");
  mdj_cue_press(&d); run(&d,RATE/4); mdj_play_pause(&d); mdj_cue_release(&d); run(&d,RATE/4); uint32_t p3=mdj_pos(&d);
  CHECK(d.clk.playing&&!d.slip_paused&&!d.slipping,"a preview from SLIP PAUSE, PLAY, CUE let go: playing on from the preview, the pause over (playing %d, slip paused %d, slipping %d)",d.clk.playing,d.slip_paused,d.slipping);
  mdj_play_pause(&d); CHECK(!d.clk.playing&&mdj_pos(&d)>=p3&&mdj_pos(&d)<p3+64,"the next PLAY pauses where it is, no jump to a stale shadow (pos %u, was %u)",mdj_pos(&d),p3);
  mdj_deck_free(&d);

  printf("[2] SLIP from a paused deck (TRANSPORT-5, M3): SLIP on, the deck paused at beat 8, each held or left 1 s\n");
  #define FRESH() do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=0; mdj_clock_seek(&d.clk,8*BL); mdj_slip_set(&d,1); }while(0)
  /* a hot cue held 0.5 s and let go: it played from the cue and plays on from there (it jumped to the paused position + 0.5 s before) */
  FRESH(); d.hot[0]=2*BL; mdj_hot_press(&d,0,0); int s0=d.slipping; run(&d,RATE/2); mdj_hot_release(&d,0); run(&d,RATE/4);
  CHECK(!s0&&!d.slipping&&d.clk.playing&&mdj_pos(&d)>2*BL+RATE*3/4-300&&mdj_pos(&d)<2*BL+RATE*3/4+300,
        "a hot cue held 0.5 s, let go, 0.25 s on: playing on the cue's timeline (beat %.2f; %.2f expected, not the paused 8 + 0.75 s), no slip",(double)mdj_pos(&d)/BL,(2*BL+RATE*3/4.0)/BL);
  /* the hand on the platter, still, 2 s, then off: the paused deck stays where the hand left it (it moved on by the 2 s before) */
  FRESH(); uint32_t p=mdj_pos(&d); hold_still(&d,2*RATE); int s1=d.slipping; mdj_jog(&d,0,2000,0); run(&d,RATE/4);
  CHECK(!s1&&!d.slipping&&!d.clk.playing&&mdj_pos(&d)==p&&shadow(&d)==p,"VINYL: the hand on the paused platter 2 s, still, then off: still paused at beat %.2f (was %.2f), no slip, the shadow on it",(double)mdj_pos(&d)/BL,(double)p/BL);
  /* LOOP IN / OUT, AUTO LOOP, RELOOP and REV while paused: no slip, the shadow stays on the paused clock; PLAY then plays the loop (or backwards) */
  FRESH(); mdj_loop_in(&d); mdj_clock_seek(&d.clk,10*BL); mdj_loop_out(&d); int sl=d.slipping; run(&d,RATE); uint32_t sh=shadow(&d), pc=mdj_pos(&d);
  CHECK(d.loop_active&&!sl&&!d.slipping&&sh==pc,"LOOP IN at beat 8, LOOP OUT at 10, paused: the loop set, no slip, the shadow on the clock after 1 s (%u = %u)",sh,pc);
  mdj_play_pause(&d); run(&d,3*BL); CHECK(d.clk.playing&&d.loop_active&&mdj_pos(&d)>=8*BL&&mdj_pos(&d)<10*BL,"PLAY: it plays the loop (beat %.2f)",(double)mdj_pos(&d)/BL);
  mdj_loop_exit(&d); { uint32_t q=mdj_pos(&d); run(&d,BL/4); CHECK(!d.loop_active&&mdj_pos(&d)>q&&mdj_pos(&d)<q+BL/4+300,"LOOP EXIT: plays on out of the loop from where it was (beat %.2f), no jump by the paused time",(double)mdj_pos(&d)/BL); }
  FRESH(); mdj_auto_loop(&d,4); sl=d.slipping; run(&d,RATE); sh=shadow(&d); pc=mdj_pos(&d);
  CHECK(d.loop_active&&!sl&&!d.slipping&&sh==pc&&pc==8*BL,"AUTO LOOP 4 while paused: the loop set, no slip, the shadow on the paused clock after 1 s");
  FRESH(); d.loop_in=4*BL; d.loop_out=6*BL; mdj_reloop(&d); sl=d.slipping; run(&d,RATE); sh=shadow(&d); pc=mdj_pos(&d);
  CHECK(d.loop_active&&!sl&&!d.slipping&&sh==pc&&pc==4*BL,"RELOOP while paused: at the loop's in-point, looping, no slip, the shadow on the paused clock after 1 s");
  FRESH(); mdj_reverse(&d,1); sl=d.slipping; run(&d,RATE); sh=shadow(&d); pc=mdj_pos(&d);
  CHECK(d.reverse&&!sl&&!d.slipping&&sh==pc&&pc==8*BL,"REV while paused: reverse on, no slip, the shadow on the paused clock after 1 s");
  mdj_play_pause(&d); run(&d,BL); mdj_reverse(&d,0); run(&d,BL/4);
  CHECK(!d.reverse&&d.clk.playing&&mdj_pos(&d)>9*BL+BL/4-300&&mdj_pos(&d)<9*BL+BL/4+300,"PLAY: a beat backwards, REV off: where the track would have been since the PLAY (beat %.2f, 9.25 expected; 7.25, forward from there, until test player 5: a REV set on a plain pause slips from the PLAY on, FINDINGS Addendum 76 §3, DECISIONS Q121), no jump by the paused second (10.25)",(double)mdj_pos(&d)/BL);
  printf("    ... from a running clock and in SLIP PAUSE, each slips as before\n");
  FRESH(); d.clk.playing=1; d.hot[0]=2*BL; mdj_hot_press(&d,0,0); s0=d.slipping; run(&d,RATE/2); mdj_hot_release(&d,0);
  CHECK(s0&&!d.slipping&&mdj_pos(&d)>8*BL+RATE/2-300&&mdj_pos(&d)<8*BL+RATE/2+300,"playing: a hot cue held 0.5 s slips, and its release lands where the track would have been (beat %.2f)",(double)mdj_pos(&d)/BL);
  FRESH(); d.clk.playing=1; mdj_jog(&d,0,2000,1); s1=d.slipping; mdj_jog(&d,0,2000,0); CHECK(s1,"playing: a hand on the platter slips");
  FRESH(); d.clk.playing=1; mdj_loop_in(&d); run(&d,BL); mdj_loop_out(&d); CHECK(d.slipping,"playing: LOOP OUT slips");
  FRESH(); d.clk.playing=1; mdj_auto_loop(&d,4); CHECK(d.slipping,"playing: AUTO LOOP slips");
  FRESH(); d.clk.playing=1; d.loop_in=4*BL; d.loop_out=6*BL; mdj_reloop(&d); CHECK(d.slipping,"playing: RELOOP slips");
  FRESH(); d.clk.playing=1; mdj_reverse(&d,1); CHECK(d.slipping,"playing: REV slips");
  FRESH(); d.clk.playing=1; run(&d,BL); mdj_play_pause(&d); CHECK(d.slip_paused&&d.slipping,"SLIP PAUSE: the shadow runs on");
  d.hot[0]=2*BL; mdj_hot_press(&d,0,0); run(&d,RATE/4); CHECK(d.slipping&&d.clk.playing,"... a hot cue held in SLIP PAUSE plays and slips");
  mdj_hot_release(&d,0); CHECK(!d.clk.playing&&d.slip_paused&&d.slipping,"... let go: back to the silence, the shadow running");
  mdj_jog(&d,0,2000,1); CHECK(d.slipping,"... a hand on the platter in SLIP PAUSE: slipping"); mdj_jog(&d,0,2000,0);

  printf("[3] AUTO LOOP with QUANTIZE pressed before the beat (TRANSPORT-3, M2): the in-point on the beat ahead is played into, in phase\n");
  #define AT(x100) ((uint32_t)((uint64_t)BL*(x100)/100))                                  /* a position in hundredths of a beat */
  #define FRESH3(x100,play) do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=1; mdj_clock_seek(&d.clk,AT(x100)); d.clk.playing=(play); }while(0)
  { uint32_t q0, R;
    FRESH3(760,1); q0=mdj_pos(&d); mdj_auto_loop(&d,4);
    CHECK(d.loop_active&&d.loop_in==8*BL&&d.loop_out==12*BL&&mdj_pos(&d)==q0,"playing 0.4 beat before beat 8, AUTO LOOP 4: the loop 8..12, the playhead where it was");
    run(&d,256); CHECK(mdj_pos(&d)==q0+256,"a period later it has played on, %u frames (it jumped %u frames to the in-point before: 188 ms)",mdj_pos(&d)-q0,8*BL-q0);
    R=8*BL-q0+BL; run(&d,R-256); CHECK(d.loop_active&&mdj_pos(&d)==9*BL,"into the loop on its own: at beat %.3f after the 0.4 beat and one more, frame for frame (the beat in phase)",(double)mdj_pos(&d)/BL);
    run(&d,4*BL); R+=4*BL; CHECK(d.loop_active&&mdj_pos(&d)==looped(q0,R,8*BL,12*BL)&&mdj_pos(&d)==9*BL,"four beats on: round the loop once, at beat %.3f again",(double)mdj_pos(&d)/BL);
    static const int sz[2]={-8,-4}; static const char*szn[2]={"1/8","1/4"};
    for(int i=0;i<2;i++){ FRESH3(760,1); q0=mdj_pos(&d); mdj_auto_loop(&d,sz[i]); uint32_t in=d.loop_in, out=d.loop_out; run(&d,256);
      CHECK(d.loop_active&&mdj_pos(&d)==q0+256,"%s beat (%u frames), pressed 0.4 beat (%u frames) before beat 8: kept and played on towards it (it was dropped as a relocation: the press did nothing)",szn[i],out-in,in-q0);
      R=in-q0+3*(out-in)+100; run(&d,R-256); CHECK(d.loop_active&&mdj_pos(&d)==looped(q0,R,in,out)&&mdj_pos(&d)>=in&&mdj_pos(&d)<out,"... and looping it, three times round (frame %u of %u..%u)",mdj_pos(&d),in,out); }
    FRESH3(781,1); q0=mdj_pos(&d); mdj_auto_loop(&d,-2); run(&d,256);
    CHECK(d.loop_active&&d.loop_in==8*BL&&mdj_pos(&d)==q0+256,"1/2 beat pressed 0.19 beat before beat 8: played on (it jumped %u frames ahead)",8*BL-q0);
    FRESH3(810,1); q0=mdj_pos(&d); mdj_auto_loop(&d,4); run(&d,256);
    CHECK(d.loop_active&&d.loop_in==8*BL&&mdj_pos(&d)==q0+256,"pressed 0.1 beat after beat 8: the loop from beat 8, the playhead inside it, playing on (as before)");
    FRESH3(760,0); q0=mdj_pos(&d); mdj_auto_loop(&d,4); run(&d,4096);
    CHECK(d.loop_active&&!d.clk.playing&&mdj_pos(&d)==q0,"paused 0.4 beat before beat 8, AUTO LOOP 4: the paused deck stays where it is (it was moved to the in-point)");
    mdj_play_pause(&d); run(&d,8*BL-q0+BL); CHECK(d.loop_active&&mdj_pos(&d)==9*BL,"PLAY: it plays into the loop (beat %.3f)",(double)mdj_pos(&d)/BL);
    FRESH3(760,1); mdj_auto_loop(&d,4); run(&d,256); mdj_beat_jump(&d,4); uint32_t j=mdj_pos(&d); run(&d,256);
    CHECK(d.loop_active&&d.loop_in==12*BL&&d.loop_out==16*BL&&j==11*BL&&mdj_pos(&d)==j+256,"BEAT JUMP +4 while the loop waits: the loop moved to 12..16, the playhead to beat 11, still playing towards the in-point (%u frames on)",mdj_pos(&d)-j);
    run(&d,BL+BL/2); CHECK(d.loop_active&&mdj_pos(&d)==12*BL+BL/2+256,"... and into it");
    FRESH3(760,1); mdj_auto_loop(&d,4); run(&d,256); mdj_deck_seek(&d,AT(770)); uint32_t s7=mdj_pos(&d); run(&d,256);
    CHECK(d.loop_active&&d.loop_in==8*BL&&mdj_pos(&d)==s7+256,"a seek to 0.3 beat before the waiting in-point (PLAY in phase with SYNC moves the playhead so, up to half a beat): still waiting, %u frames on (ended by the relocation, the wait gave way to the render's pull: %u frames to the in-point)",mdj_pos(&d)-s7,8*BL-s7);
    run(&d,8*BL-s7+BL-256); CHECK(d.loop_active&&mdj_pos(&d)==9*BL,"... and into the loop, in phase (beat %.3f)",(double)mdj_pos(&d)/BL);
    FRESH3(760,1); q0=mdj_pos(&d); mdj_loop_in(&d); mdj_loop_out(&d); run(&d,256);
    CHECK(d.loop_active&&d.loop_in==8*BL&&d.loop_out==9*BL&&mdj_pos(&d)==q0+256,"LOOP IN 0.4 beat before beat 8 (on beat 8), LOOP OUT at once: a beat's loop 8..9 that waits for the playhead");
    FRESH3(760,1); q0=mdj_pos(&d); mdj_slip_set(&d,1); mdj_auto_loop(&d,4); R=8*BL-q0+6*BL; run(&d,R); mdj_loop_exit(&d);
    CHECK(!d.loop_active&&!d.slipping&&mdj_pos(&d)==q0+R,"SLIP on: pressed 0.4 beat early, six beats in the loop, LOOP EXIT: where the track would have been (%u = %u)",mdj_pos(&d),q0+R);
    FRESH3(760,1); d.quantize=0; q0=mdj_pos(&d); mdj_auto_loop(&d,4); run(&d,256); CHECK(d.loop_in==q0&&mdj_pos(&d)==q0+256,"QUANTIZE off: the loop from the playhead, as before"); }
  #undef FRESH3

  printf("[4] the jog on a paused deck (PLATTER-8, TRANSPORT-6): 1.8 s a platter turn (3840 counts), heard as a short scrub; CUE sets the cue there\n");
  #define FRESH4(at) do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=0; d.ticks_per_rev=3840; mdj_clock_seek(&d.clk,(at)); }while(0)
  { double fpt=(double)RATE*6000.0/(3333.0*3840.0);                                          /* source frames a count: 20.674 */
    uint32_t P=5*RATE, want=P+(uint32_t)(384*fpt+0.5); long e1,e2;
    FRESH4(P); e1=jogp(&d,48,8,0); e2=jogp(&d,150,0,0);
    { static int16_t b[2205*2]; mdj_deck_render(&d,b,2205); int quiet=1; for(int i=0;i<2205*2;i++) if(b[i]) quiet=0;
      CHECK(abs((int)mdj_pos(&d)-(int)want)<=1&&!d.clk.playing&&e1>0&&quiet,"VINYL, the platter turned by its side a tenth of a turn (384 counts in 96 ms): the playhead %+d frames (%.3f s; %+d expected), still paused, heard while it moved (%ld), silent after%s",
            (int)(mdj_pos(&d)-P),(mdj_pos(&d)-P)/(double)RATE,(int)(want-P),e1,quiet?"":" NOT"); }
    (void)e2;
    { static int16_t b[88*2]; FRESH4(P); int first=-1, last=0, quiet=0, i; for(i=0;i<400&&quiet<1000;i++){ mdj_jog(&d,i<48?8:0,2000,0); mdj_deck_render(&d,b,88);   /* the scrub's edges */
        for(int k=0;k<88;k++){ int v=b[k*2]; if(first<0&&v) first=abs(v); if(v){ last=abs(v); quiet=0; } else if(first>=0) quiet++; } }
      CHECK(first>=0&&first<=256&&last<=64&&quiet>=1000,"... out of the pause's silence and back without a click: the first sample %d, the last before the silence %d (the ramp at that frame is ~%d)",first,last,(int)((P/8)&0x7fff)); }
    FRESH4(P); d.vinyl=0; jogp(&d,48,8,1); jogp(&d,150,0,1); CHECK(mdj_pos(&d)==P&&!d.clk.playing&&d.stut_cue&&!d.stut,"CDJ mode on its cue point (a fresh deck), the hand on the top: the turn ignored, the playhead where it was (%+d frames; test player 6g's fix round, DECISIONS Q249: \"Nothing, like the CDJ\")",(int)(mdj_pos(&d)-P));
    mdj_search(&d,1); mdj_search(&d,0); jogp(&d,48,8,1); jogp(&d,150,0,1); CHECK(abs((int)mdj_pos(&d)-(int)want)<=1&&!d.clk.playing,"... a SEARCH tap first (paused the CDJ's way there, P unchanged), then the same turn: the same place, in whole half-frame steps since test player 6g (DECISIONS Q245: no scrub, the pause loop follows; %+d frames)",(int)(mdj_pos(&d)-P));
    FRESH4(P); jogp(&d,48,-8,0); jogp(&d,150,0,0); CHECK(abs((int)mdj_pos(&d)-(int)(2*P-want))<=1,"turned back: %+d frames",(int)(mdj_pos(&d)-P));
    FRESH4(P); mdj_reverse(&d,1); jogp(&d,48,8,0); jogp(&d,150,0,0); CHECK(abs((int)mdj_pos(&d)-(int)(2*P-want))<=1,"REV on, turned forward: backwards, as the hand drives the track there (%+d frames)",(int)(mdj_pos(&d)-P));
    FRESH4(RATE/20); jogp(&d,8,-500,0); jogp(&d,200,0,0); CHECK(mdj_pos(&d)==1&&!d.clk.playing,"0.05 s in, a full turn back (1.8 s): clamped at the track's start (frame %u)",mdj_pos(&d));
    FRESH4(F-1000); jogp(&d,8,500,0); jogp(&d,200,0,0); CHECK(mdj_pos(&d)<F-2&&mdj_pos(&d)>=F-5&&!d.clk.playing&&!d.clk.ended,"1000 frames before the end, a turn forward: clamped inside the track (%u of %u), no end of track, paused",mdj_pos(&d),F);
    FRESH4(P); jogp(&d,48,8,0); jogp(&d,150,0,0); uint32_t at=mdj_pos(&d); mdj_cue_press(&d); uint32_t c=d.cue; run(&d,RATE/10); mdj_cue_release(&d);
    CHECK(c==at&&mdj_pos(&d)==at&&!d.clk.playing,"CUE: the cue there (%u), the preview, back to it, paused",c);
    FRESH4(P); jogp(&d,1,384,0); mdj_cue_press(&d); c=d.cue; mdj_cue_release(&d);
    CHECK(abs((int)c-(int)want)<=1,"CUE pressed while the scrub is still on its way: the cue where the counts put the playhead (%u; %u)",c,want);
    FRESH4(P); mdj_slip_set(&d,1); int sl=0; for(int i=0;i<48;i++){ jogp(&d,1,8,0); sl|=d.slipping; } jogp(&d,150,0,0);
    CHECK(!sl&&!d.slipping&&shadow(&d)==mdj_pos(&d)&&abs((int)mdj_pos(&d)-(int)want)<=1,"SLIP on, a plain pause: no slip, the shadow on the playhead");
    FRESH4(P); mdj_master_tempo(&d,1); run(&d,RATE); int64_t ib=d.kl.in_abs, il=d.kl.in_n, nq=d.kl.ob_n+((int64_t)d.kl.nseq<<32);   /* (TDStretch's FIFOs and its sequences made, Addendum 76) */
    { static int16_t b[88*2]; mdj_jog(&d,8,2000,0); mdj_deck_render(&d,b,88); int heard=0; for(int k=0;k<88;k++) if(b[k*2]) heard=1;
      jogp(&d,47,8,0); jogp(&d,20,0,0); int kept=d.kl.in_abs==ib&&d.kl.in_n==il&&d.kl.ob_n+((int64_t)d.kl.nseq<<32)==nq; jogp(&d,130,0,0);   /* (the stretcher looked at while the scrub is on) */
      CHECK(heard&&abs((int)mdj_pos(&d)-(int)want)<=1&&kept,"MASTER TEMPO on: the first count heard at once (through the stretcher the first 30-50 ms were its silent look-ahead: %s), the playhead %+d frames, the stretcher left as it was meanwhile (not fed, not reset: %s)",heard?"heard":"silent",(int)(mdj_pos(&d)-P),kept?"yes":"no"); }
    mdj_play_pause(&d); run(&d,RATE/2); CHECK(d.clk.playing&&mdj_pos(&d)>want+RATE/2-4096&&mdj_pos(&d)<want+RATE/2+4096,"... PLAY: playing on from there (%+d frames 0.5 s later)",(int)(mdj_pos(&d)-want));
    FRESH4(P); jogp(&d,30,8,0); mdj_play_pause(&d); uint32_t pp=mdj_pos(&d); g_jexp=0; jogp(&d,10,8,0); int64_t jx=g_jexp>>16;   /* (the jog already turning a whole 60 ms block, the
                                                                                    * CDJ's movement check: it nudges from the first poll) */
    CHECK(d.clk.playing&&d.nudge_q16>0&&jx>880&&llabs((int64_t)mdj_pos(&d)-pp-jx)<=1,"PLAY in the middle of it: playing on from the playhead, the jog nudging again (%+d frames in 20 ms, the nudge's %lld)",(int)(mdj_pos(&d)-pp),(long long)jx);
    FRESH4(P); jogp(&d,10,8,0); uint32_t ph=mdj_pos(&d); jogp(&d,50,0,1); CHECK(!d.clk.playing&&mdj_pos(&d)==ph,"a hand on the top (VINYL) meanwhile: the scratch holds the record where it is");
    FRESH4(P); d.clk.playing=1; g_jexp=0; jogp(&d,40,8,0); jx=g_jexp>>16; CHECK(d.nudge_q16>0&&jx>3520&&llabs((int64_t)mdj_pos(&d)-P-jx)<=1,"playing: the jog nudges once a whole 60 ms block saw it turn (the CDJ's check) (%+d frames in 80 ms, the nudge's %lld)",(int)(mdj_pos(&d)-P),(long long)jx);
    FRESH4(P); mdj_slip_set(&d,1); d.clk.playing=1; run(&d,RATE/2); mdj_play_pause(&d); uint32_t sp0=mdj_pos(&d); jogp(&d,48,8,0); jogp(&d,150,0,0);
    CHECK(d.slip_paused&&d.slipping&&mdj_pos(&d)>sp0+7000,"SLIP PAUSE: the search moves the paused playhead (%+d frames), the shadow runs on",(int)(mdj_pos(&d)-sp0));
    mdj_play_pause(&d); CHECK(d.clk.playing&&mdj_pos(&d)>sp0+RATE*396/1000-600&&mdj_pos(&d)<sp0+RATE*396/1000+600,"... PLAY lands on the shadow, %.3f s on (as with a hand)",(mdj_pos(&d)-sp0)/(double)RATE);
    for(int cue=0;cue<2;cue++){ uint32_t l0=slip_mt_landing(&d,src,F,g,P,0,cue), l1=slip_mt_landing(&d,src,F,g,P,8,cue);
      CHECK(d.clk.playing&&abs((int)l1-(int)l0)<=64,"SLIP PAUSE with MASTER TEMPO, the search still on%s, PLAY: it lands where it lands without the search (%+d frames; the stretcher's frozen look-ahead given back to the shadow, not ~40 ms late)",cue?", a CUE pressed and let go meanwhile":"",(int)(l1-l0)); }
    /* MASTER TEMPO on, playing, PLAY (pause), the platter turned at once: the stretcher first plays out what the clock rendered before the
     * pause (its last < 50 ms), then the scrub, then silence. A search started at once would leave that tail in the stretcher, which the
     * search does not feed, and it came out after the scrub had faded: music from before the pause, out of nowhere */
    { static int16_t b[88*2]; FRESH4(P); mdj_master_tempo(&d,1); d.clk.playing=1; run(&d,RATE/2); mdj_play_pause(&d); uint32_t pz=mdj_pos(&d);   /* where the clock stops */
      int16_t*t2=malloc((size_t)F*4); for(uint32_t i=0;i<F;i++){ t2[2*i]=src[2*i]; t2[2*i+1]=(int16_t)(i<pz?20000:-20000); }   /* R: + before it, - after (a gain keeps the sign) */
      mdj_deck_free(&d); mdj_deck_init(&d,t2,F,RATE,g); d.quantize=0; d.ticks_per_rev=3840; mdj_clock_seek(&d.clk,P); mdj_master_tempo(&d,1); d.clk.playing=1; run(&d,RATE/2); mdj_play_pause(&d);
      int pre=0, scrub=0, late=0; for(int i=0;i<400;i++){ mdj_jog(&d,(int16_t)(i<48?8:0),2000,0); mdj_deck_render(&d,b,88);
        for(int k=0;k<88;k++){ int r=b[k*2+1]; if(r<0) scrub++; else if(r>0){ if(scrub) late++; else pre++; } } }
      CHECK(mdj_pos(&d)>pz&&pre>0&&scrub>0&&!late&&!d.clk.playing,"MASTER TEMPO on, playing, PLAY, the platter turned at once (384 counts in 96 ms): the stretcher's tail (%d frames of the music before the pause), then the scrub (%d), and none of that music after it (%d frames), the playhead %+d frames (the counts while the tail played not taken), paused",pre,scrub,late,(int)(mdj_pos(&d)-pz));
      mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); free(t2); }
    /* a search into a window that cannot fill (the decoder's window ends 2000 frames ahead): the playhead stops at the hole, and 1 s after
     * the last count the search fades and ends, its forced render with it (its fade went by the frames rendered, none: it read the window
     * every period, a miss each time, for as long as the deck stayed paused) */
    { static struct mdj_pcm W; FRESH4(P); w_src=src; w_hole=P+2000; w_reads=0; w_misses=0; d.clk.win=&W;
      jogp(&d,48,8,0); long r1=w_reads, m1=w_misses; uint32_t at=mdj_pos(&d); jogp(&d,600,0,0); long r2=w_reads; long e3=jogp(&d,100,0,0);
      CHECK(r1>0&&m1>0&&at>P+1000&&at<P+2000&&w_reads==r2&&!e3&&!d.clk.playing,"a search into a window that cannot fill 2000 frames ahead: stopped at %+d frames, %ld misses; 1.2 s after the last count no more reads (%ld in the last 0.2 s), silent, paused",(int)(at-P),m1,w_reads-r2);
      d.clk.win=0; } }
  #undef FRESH4
  printf("TRANSPORT TEST [1] to [4] end here; test player 5's [5] to [7] follow (FINDINGS Addendum 76)\n");

  printf("[5] SLIP PAUSE in VINYL mode only (Q116): in CDJ mode PLAY/PAUSE with SLIP on is a plain pause\n");
  #define FRESH5(vin) do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=0; d.vinyl=(vin); mdj_clock_seek(&d.clk,8*BL); mdj_slip_set(&d,1); d.clk.playing=1; }while(0)
  { uint32_t p, q, sh0; int sp, sl;
    FRESH5(0); run(&d,BL); mdj_play_pause(&d); p=mdj_pos(&d); sp=d.slip_paused; sl=d.slipping; run(&d,RATE);
    CHECK(!d.clk.playing&&!sp&&!sl&&!d.slip_paused&&!d.slipping&&mdj_pos(&d)==p&&shadow(&d)==p,"CDJ mode, SLIP on, playing, PLAY/PAUSE: a plain pause, no SLIP PAUSE, nothing running on (1 s later the deck at %u, the shadow on it: %u)",mdj_pos(&d),shadow(&d));
    mdj_play_pause(&d); run(&d,BL/4); CHECK(d.clk.playing&&mdj_pos(&d)==p+BL/4-MDJ_STUT_PLAYZ,"... PLAY: plays on from where it stopped (%+d frames, %u rendered less the 12 frames of zero the CDJ's PLAY begins with after its pause loop: test player 6g, DECISIONS Q244), no jump by the paused second",(int)(mdj_pos(&d)-p),BL/4);
    FRESH5(1); run(&d,BL); mdj_play_pause(&d); p=mdj_pos(&d); sp=d.slip_paused; run(&d,RATE);
    CHECK(sp&&d.slipping&&!d.clk.playing&&mdj_pos(&d)==p&&shadow(&d)>p+RATE-64&&shadow(&d)<p+RATE+64,"VINYL mode: the SLIP PAUSE as before (Addendum 52), paused, the shadow 1 s on (%+d frames)",(int)(shadow(&d)-p));
    mdj_play_pause(&d); CHECK(d.clk.playing&&!d.slipping&&mdj_pos(&d)>p+RATE-64&&mdj_pos(&d)<p+RATE+64,"... PLAY lands where the track would have been (%+d frames)",(int)(mdj_pos(&d)-p));
    FRESH5(0); run(&d,BL); mdj_auto_loop(&d,1); q=mdj_pos(&d); run(&d,2*BL); sl=d.slipping; mdj_play_pause(&d); sh0=shadow(&d); run(&d,RATE);
    CHECK(sl&&!d.clk.playing&&!d.slip_paused&&d.slipping&&shadow(&d)==sh0,"CDJ mode, a 1-beat slip loop 2 beats on, PLAY/PAUSE: a plain pause, the slip held (its shadow at beat %.3f, 1 s later still at %.3f)",(double)sh0/BL,(double)shadow(&d)/BL);
    mdj_play_pause(&d); run(&d,BL); mdj_loop_exit(&d);
    CHECK(d.clk.playing&&!d.loop_active&&!d.slipping&&mdj_pos(&d)==q+3*BL-MDJ_STUT_PLAYZ,"... PLAY, a beat more, LOOP EXIT: beat %.3f, the loop's start and the 3 beats played less PLAY's 12 frames of zero after the pause loop (%.3f; a SLIP PAUSE ran the shadow on through the paused second: %.3f)",(double)mdj_pos(&d)/BL,(double)(q+3*BL-MDJ_STUT_PLAYZ)/BL,(double)(q+3*BL+RATE)/BL);
    FRESH5(0); run(&d,BL); q=mdj_pos(&d); mdj_reverse(&d,1); run(&d,BL); mdj_play_pause(&d); run(&d,RATE); mdj_play_pause(&d); run(&d,BL); mdj_reverse(&d,0);
    CHECK(d.clk.playing&&!d.reverse&&!d.slipping&&mdj_pos(&d)==q+2*BL-MDJ_STUT_PLAYZ,"CDJ mode, slip reverse a beat, a plain pause 1 s, PLAY, a beat more backwards, REV off: beat %.3f, where REV started and the 2 beats played less PLAY's 12 frames of zero after the pause loop (%.3f)",(double)mdj_pos(&d)/BL,(double)(q+2*BL-MDJ_STUT_PLAYZ)/BL);
    FRESH5(1); run(&d,BL); mdj_auto_loop(&d,1); q=mdj_pos(&d); run(&d,2*BL); mdj_play_pause(&d); run(&d,RATE);
    CHECK(d.slip_paused&&d.slipping&&!d.clk.playing&&shadow(&d)>q+2*BL+RATE-64&&shadow(&d)<q+2*BL+RATE+64,"VINYL mode, the same slip loop, PLAY/PAUSE: SLIP PAUSE, its shadow running on (beat %.3f)",(double)shadow(&d)/BL);
    FRESH5(0); run(&d,BL); mdj_play_pause(&d); d.vinyl=1; run(&d,BL); mdj_play_pause(&d); run(&d,BL/4); mdj_play_pause(&d); p=mdj_pos(&d); run(&d,BL);
    CHECK(!d.clk.playing&&d.slip_paused&&shadow(&d)>p+BL-64&&shadow(&d)<p+BL+64,"a plain pause in CDJ mode, VINYL on, PLAY, PLAY/PAUSE: a SLIP PAUSE now (the mode at the pause decides)");
    FRESH5(1); run(&d,BL); mdj_play_pause(&d); d.vinyl=0; run(&d,RATE); p=mdj_pos(&d); mdj_play_pause(&d);
    CHECK(d.clk.playing&&!d.slip_paused&&!d.slipping&&mdj_pos(&d)>p+RATE-64&&mdj_pos(&d)<p+RATE+64,"a SLIP PAUSE in VINYL mode, CDJ mode meanwhile, PLAY: it lands on the shadow as before (%+d frames)",(int)(mdj_pos(&d)-p)); }
  #undef FRESH5

  printf("[6] a loop or REV set on a plain pause with SLIP on slips from PLAY on (Q121)\n");
  #define FRESH6(vin) do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=0; d.vinyl=(vin); mdj_clock_seek(&d.clk,8*BL); mdj_slip_set(&d,1); }while(0)
  for(int vin=0;vin<2;vin++){ const char*mode=vin?"VINYL":"CDJ"; int sl, s1; uint32_t sh;
    FRESH6(vin); mdj_auto_loop(&d,4); run(&d,RATE); sl=d.slipping; sh=shadow(&d); mdj_play_pause(&d); s1=d.slipping; run(&d,6*BL); mdj_loop_exit(&d);
    CHECK(!sl&&sh==8*BL&&s1&&!d.loop_active&&!d.slipping&&mdj_pos(&d)==14*BL,"%s mode, paused at beat 8, AUTO LOOP 4, 1 s (no slip, the shadow on the paused clock: %s), PLAY, 6 beats round the loop, LOOP EXIT: beat %.3f, the 6 beats since the PLAY (14; it played on at 10 before)",mode,!sl&&sh==8*BL?"yes":"no",(double)mdj_pos(&d)/BL);
    FRESH6(vin); mdj_loop_in(&d); mdj_clock_seek(&d.clk,10*BL); mdj_loop_out(&d); run(&d,RATE); mdj_play_pause(&d); run(&d,5*BL); mdj_loop_exit(&d);
    CHECK(!d.loop_active&&!d.slipping&&mdj_pos(&d)==13*BL,"%s mode, LOOP IN and OUT on a paused deck (beats 8 to 10), PLAY, 5 beats, LOOP EXIT: beat %.3f (13)",mode,(double)mdj_pos(&d)/BL);
    FRESH6(vin); d.loop_in=4*BL; d.loop_out=6*BL; mdj_reloop(&d); run(&d,RATE); mdj_play_pause(&d); run(&d,3*BL); mdj_loop_exit(&d);
    CHECK(!d.loop_active&&!d.slipping&&mdj_pos(&d)==7*BL,"%s mode, RELOOP on a paused deck (to the loop 4..6), PLAY, 3 beats, LOOP EXIT: beat %.3f (7: where it stood at the PLAY, and the 3 beats)",mode,(double)mdj_pos(&d)/BL);
    FRESH6(vin); mdj_reverse(&d,1); run(&d,RATE); mdj_play_pause(&d); run(&d,2*BL); mdj_reverse(&d,0);
    CHECK(d.clk.playing&&!d.slipping&&mdj_pos(&d)==10*BL,"%s mode, REV on a paused deck, PLAY, 2 beats backwards, REV off: beat %.3f (10: where the track would have been)",mode,(double)mdj_pos(&d)/BL); }
  { FRESH6(0); mdj_slip_set(&d,0); mdj_auto_loop(&d,4); mdj_play_pause(&d); run(&d,6*BL); mdj_loop_exit(&d);
    CHECK(!d.slipping&&mdj_pos(&d)==10*BL,"SLIP off: 6 beats in the loop (8 to 12, round once), LOOP EXIT plays on where it is: beat %.3f (10)",(double)mdj_pos(&d)/BL);
    FRESH6(0); run(&d,RATE); mdj_play_pause(&d); CHECK(d.clk.playing&&!d.slipping,"no loop, no REV: PLAY is a plain PLAY, no slip");
    FRESH6(1); d.start_frames=RATE/4; mdj_auto_loop(&d,4); mdj_play_pause(&d); run(&d,6*BL); mdj_loop_exit(&d);
    CHECK(!d.slipping&&mdj_pos(&d)==14*BL,"VINYL mode with a 250 ms start (VINYL SPEED ADJUST): the shadow runs at the tempo from the PLAY, LOOP EXIT at beat %.3f (14)",(double)mdj_pos(&d)/BL);
    mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=1; mdj_clock_seek(&d.clk,(uint32_t)((uint64_t)BL*760/100)); mdj_slip_set(&d,1); uint32_t q0=mdj_pos(&d);
    mdj_auto_loop(&d,4); run(&d,RATE/2); mdj_play_pause(&d); run(&d,8*BL-q0+6*BL); mdj_loop_exit(&d);
    CHECK(!d.loop_active&&!d.slipping&&mdj_pos(&d)==q0+8*BL-q0+6*BL,"AUTO LOOP 4 with QUANTIZE on a deck paused 0.4 beat before the beat (the loop waits for the playhead, Addendum 75 §12), PLAY, into the loop and 6 beats round it, LOOP EXIT: where the track would have been since the PLAY (%u = %u)",mdj_pos(&d),q0+8*BL-q0+6*BL);
    /* PLAY in phase with SYNC: the app moves the playhead right after the PLAY (app_sync_align, through mdj_deck_seek_in_phase); the slip that
     * PLAY started begins at the phased position, so LOOP EXIT lands where the track, started in phase, would have been. Any other relocation
     * (a hot cue's mdj_deck_seek) leaves the background where it is, and a later in-phase seek too */
    FRESH6(0); mdj_auto_loop(&d,4); mdj_play_pause(&d); mdj_deck_seek_in_phase(&d,8*BL+BL/4); run(&d,6*BL); mdj_loop_exit(&d);
    CHECK(!d.slipping&&mdj_pos(&d)==8*BL+BL/4+6*BL,"AUTO LOOP 4 on a plain pause at beat 8, PLAY, PLAY in phase moving the playhead to beat 8.25 at once, 6 beats, LOOP EXIT: beat %.3f (14.25: the phased start and the 6 beats; 14 if the background stayed behind)",(double)mdj_pos(&d)/BL);
    FRESH6(0); mdj_auto_loop(&d,4); mdj_play_pause(&d); mdj_deck_seek(&d,9*BL); run(&d,BL/4); mdj_deck_seek_in_phase(&d,10*BL); run(&d,6*BL-BL/4); mdj_loop_exit(&d);
    CHECK(!d.slipping&&mdj_pos(&d)==14*BL,"... a hot cue's relocation right after the PLAY, and an in-phase one after a render: the background stays on the PLAY's timeline, LOOP EXIT at beat %.3f (14)",(double)mdj_pos(&d)/BL); }
  #undef FRESH6

  printf("[7] SEARCH on a paused deck (Q118): a tap moves one step, half a CD frame; held, 4x from 300 ms\n");
  #define FRESH7(at) do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=0; mdj_clock_seek(&d.clk,(at)); }while(0)
  { uint32_t P=5*RATE; static int16_t b7[256*2]; long e;
    #define PER(np) do{ e=0; for(int _i=0;_i<(np);_i++){ mdj_deck_render(&d,b7,256); for(int _k=0;_k<256;_k++) e+=labs((long)b7[_k*2]); } }while(0)
    FRESH7(P); mdj_search(&d,+1); mdj_search(&d,0); PER(40); long e1=e; PER(40);
    CHECK(mdj_pos(&d)==P+294&&!d.clk.playing&&e1>0&&!e&&!d.scan,"paused, SEARCH forward tapped: the playhead %+d frames (294: 1/150 s, half a CD frame), heard as a scrub (%ld), silent after, still paused",(int)(mdj_pos(&d)-P),e1);
    FRESH7(P); mdj_search(&d,-1); mdj_search(&d,0); PER(40); CHECK(mdj_pos(&d)==P-294&&!d.clk.playing,"SEARCH back tapped: %+d frames",(int)(mdj_pos(&d)-P));
    FRESH7(P); mdj_search(&d,1); mdj_search(&d,0); PER(2); mdj_search(&d,1); mdj_search(&d,0); PER(40); CHECK(mdj_pos(&d)==P+588,"two taps 12 ms apart: %+d frames",(int)(mdj_pos(&d)-P));
    FRESH7(P); mdj_reverse(&d,1); mdj_search(&d,1); mdj_search(&d,0); PER(40); CHECK(mdj_pos(&d)==P-294,"REV on, SEARCH forward tapped: %+d frames (backwards, as its scan goes)",(int)(mdj_pos(&d)-P));
    { mdj_deck_t d48; uint32_t F48=48000*10; int16_t*s48=malloc((size_t)F48*4); for(uint32_t i=0;i<F48;i++){ s48[i*2]=s48[i*2+1]=(int16_t)((i/8)&0x7fff); } mdj_grid_t g0={0,0};
      mdj_deck_init(&d48,s48,F48,48000,g0); mdj_clock_seek(&d48.clk,5*48000); mdj_search(&d48,1); mdj_search(&d48,0); for(int i=0;i<40;i++) mdj_deck_render(&d48,b7,256);
      CHECK(mdj_pos(&d48)==5*48000+320,"a 48 kHz track: %+d source frames (320: 1/150 s of it)",(int)(mdj_pos(&d48)-5*48000)); mdj_deck_free(&d48); free(s48); }
    FRESH7(P); mdj_search(&d,1); PER(34); uint32_t p200=mdj_pos(&d); int sc200=d.scan; PER(18); uint32_t p52=mdj_pos(&d); int sc52=d.scan; PER(8); uint32_t p60=mdj_pos(&d); mdj_search(&d,0); PER(20);
    CHECK(p200==P+294&&!sc200&&p52==P+294&&p60==P+294+4*256*8&&!d.clk.playing&&!d.scan&&mdj_pos(&d)==p60,"held: 200 ms on the step only (%+d), no scan; 52 periods (13312 frames, 302 ms: the first period that starts 300 ms after the press) still the step (%+d, scan %d); 8 periods on at 4x (%u frames); let go: stopped, still paused",(int)(p200-P),(int)(p52-P),sc52,p60-p52);
    FRESH7(P); mdj_search(&d,1); PER(51); mdj_search(&d,0); PER(20); CHECK(mdj_pos(&d)==P+294&&!d.scan,"let go after 51 periods (13056 frames, 296 ms): the step only (%+d)",(int)(mdj_pos(&d)-P));
    FRESH7(P); d.clk.playing=1; mdj_search(&d,1); int sc=d.scan; PER(10); mdj_search(&d,0); PER(10);
    CHECK(sc==1&&mdj_pos(&d)==P+4*2560+2560,"playing: the scan from the press, as before (4x for 10 periods, then 1x: %+d frames)",(int)(mdj_pos(&d)-P));
    FRESH7(P); mdj_search(&d,1); mdj_search(&d,0); mdj_cue_press(&d); uint32_t c=d.cue; mdj_cue_release(&d); CHECK(c==P+294,"CUE right after the tap: the cue on the step (%u; %u)",c,P+294);
    FRESH7(P); mdj_search(&d,1); mdj_search(&d,0); PER(2); uint32_t pm=mdj_pos(&d); mdj_play_pause(&d); uint32_t pl=mdj_pos(&d); PER(4);
    CHECK(pm>P&&pm<P+294&&pl==P+294&&mdj_pos(&d)==P+294+4*256,"a tap, PLAY 12 ms later with the scrub at %+d: it plays from the step (%+d), as CUE sets the cue there",(int)(pm-P),(int)(pl-P));
    FRESH7(P); jogp(&d,1,8,0); PER(1); uint32_t pj0=mdj_pos(&d), tj=(uint32_t)(d.pj_target>>32); mdj_play_pause(&d);
    CHECK(pj0<tj&&mdj_pos(&d)==pj0,"a jog count, PLAY before its scrub is there: from the playhead, as before (Addendum 75 §11: %u, its target %u)",mdj_pos(&d),tj);
    FRESH7(RATE/1000); mdj_search(&d,-1); mdj_search(&d,0); PER(40); CHECK(mdj_pos(&d)==1,"44 frames in, SEARCH back tapped: clamped at the track's start (frame %u)",mdj_pos(&d));
    FRESH7(P); mdj_master_tempo(&d,1); d.clk.playing=1; run(&d,RATE/2); mdj_play_pause(&d); uint32_t pz=mdj_pos(&d); mdj_search(&d,1); mdj_search(&d,0); int pend=d.search_step; PER(60);
    CHECK(pend==1&&!d.search_step&&mdj_pos(&d)==pz+294,"MASTER TEMPO on, a tap at once after a pause: taken once the stretcher's tail has played (pending at the press: %d), %+d frames",pend,(int)(mdj_pos(&d)-pz));
    FRESH7(P); mdj_search(&d,1); mdj_play_pause(&d); PER(4); mdj_search(&d,0);
    CHECK(d.clk.playing&&mdj_pos(&d)==P+294+4*1024,"PLAY while SEARCH is held: from the step, the scan from then on (%+d frames in 4 periods after it)",(int)(mdj_pos(&d)-P-294));
    #undef PER
  }
  #undef FRESH7
  printf("TRANSPORT TEST [5] to [7] end here; test player 6g's [8] follows (FINDINGS Addendum 90)\n");

  printf("[8] PLAY with SYNC onto a loop the deck stands on (Q199): the phase's move before the in-point is played into, in phase\n");
  #define FRESH8() do{ mdj_deck_free(&d); mdj_deck_init(&d,src,F,RATE,g); d.quantize=1; }while(0)
  { /* RELOOP: a 2-beat loop at beats 8-10, the deck paused somewhere else, RELOOP takes it to the in-point; PLAY, and PLAY in phase moves the
     * playhead 0.3 beat before it (app_sync_align's seek, the master a third of a beat behind) */
    FRESH8(); mdj_clock_seek(&d.clk,AT(1200)); d.loop_in=8*BL; d.loop_out=10*BL; mdj_reloop(&d); uint32_t r0=mdj_pos(&d);
    mdj_play_pause(&d); mdj_deck_seek_in_phase(&d,AT(770)); uint32_t s0=mdj_pos(&d); run(&d,256);
    CHECK(r0==8*BL&&d.loop_active&&mdj_pos(&d)==s0+256&&s0==AT(770),"RELOOP on a paused deck (to the in-point, beat 8), PLAY, PLAY in phase 0.3 beat before it: a period later the playhead has moved by exactly the frames played (%+d of 256), not pulled onto the in-point (%u frames ahead)",(int)(mdj_pos(&d)-s0),8*BL-s0);
    run(&d,8*BL-AT(770)-256+BL); CHECK(d.loop_active&&mdj_pos(&d)==9*BL,"... into the loop, in phase: at beat %.3f (9: the in-point reached 0.3 beat after the PLAY, a beat on)",(double)mdj_pos(&d)/BL);
    run(&d,2*BL); CHECK(d.loop_active&&mdj_pos(&d)==9*BL,"... and round it (beat %.3f after a whole loop more)",(double)mdj_pos(&d)/BL);
    /* a memory loop's CALL (beats 12-14), the same */
    FRESH8(); mdj_clock_seek(&d.clk,AT(200)); d.mem_in[0]=12*BL; d.mem_out[0]=14*BL; d.mem_n=1; int k=mdj_mem_call(&d,1); uint32_t c0=mdj_pos(&d);
    mdj_play_pause(&d); mdj_deck_seek_in_phase(&d,AT(1160)); run(&d,256);
    CHECK(k==0&&c0==12*BL&&d.loop_active&&mdj_pos(&d)==AT(1160)+256,"a memory loop's CALL on a paused deck (to beat 12), PLAY, PLAY in phase 0.4 beat before it: played on, not pulled (%+d frames from the phased position)",(int)(mdj_pos(&d)-AT(1160)));
    run(&d,12*BL-AT(1160)-256+BL/2); CHECK(d.loop_active&&mdj_pos(&d)==12*BL+BL/2,"... into the loop in phase (beat %.3f)",(double)mdj_pos(&d)/BL);
    /* moved past the in-point: inside the loop as before; more than a beat before: a relocation (the loop left) */
    FRESH8(); d.loop_in=8*BL; d.loop_out=10*BL; mdj_reloop(&d); mdj_play_pause(&d); mdj_deck_seek_in_phase(&d,AT(830)); run(&d,256);
    CHECK(d.loop_active&&mdj_pos(&d)==AT(830)+256&&d.loop_pend==MDJ_NOCUE,"moved 0.3 beat into the loop: plays on inside it (%+d), nothing waits",(int)(mdj_pos(&d)-AT(830)));
    FRESH8(); d.loop_in=8*BL; d.loop_out=10*BL; mdj_reloop(&d); mdj_play_pause(&d); mdj_deck_seek_in_phase(&d,AT(650)); run(&d,256);
    CHECK(d.loop_active&&mdj_pos(&d)==8*BL+256,"moved 1.5 beats before it (no phase move goes so far, half a beat at most): the render's rule as before, pulled onto the in-point (%+d frames past it)",(int)(mdj_pos(&d)-8*BL));
    FRESH8(); d.loop_in=8*BL; d.loop_out=10*BL; mdj_reloop(&d); mdj_play_pause(&d); mdj_deck_seek_in_phase(&d,AT(770)); int pend=d.loop_pend==d.loop_in;
    CHECK(pend,"(the wait is armed by the in-phase seek: the loop's in-point waits for the playhead)");
  }
  #undef FRESH8
  #undef AT
  mdj_deck_free(&d); free(src);
  printf(fails?"TRANSPORT TEST: %d FAILED\n":"TRANSPORT TEST PASSED (%d failures)\n",fails); return fails!=0;
}
