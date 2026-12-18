/* mdj_deck.h — deck logic on top of mdj_engine.h: CDJ-style cue, hot cues, loops with
 * quantize, slip mode, and the jog model (nudge when not touched, scratch when touched).
 *
 * Semantics follow Pioneer CDJ/rekordbox behaviour:
 *  - CUE: paused + CUE  -> set cue point at current position (snapped to grid if quantize)
 *         playing + CUE -> jump back to cue point and pause ("back cue")
 *         CUE held      -> "cue stutter": plays from cue while held, returns on release
 *  - PLAY/PAUSE toggles; pausing does not move the cue point.
 *  - HOT CUE n: empty -> store (snapped); set -> jump & play (CDJ default) ; SHIFT+hot -> delete
 *  - LOOP IN/OUT: manual loop; with quantize the points snap to the beat. Loop ACTIVE = engine
 *    wraps. Auto loop: N beats from the current (snapped) position; an in-point snapped ahead of the
 *    playhead is played into, not jumped to (Addendum 75). Loop EXIT ends.
 *  - SLIP: playback position keeps advancing in a shadow clock while you loop/scratch/stutter;
 *    on exit you land where the track "would have been".
 *  - JOG: not touched, or in CDJ mode = nudge: the CDJ-2000NXS2's, as its own firmware does it (test player 6b, mdj_nudge.h): a share of
 *    nominal speed added to the tempo while the rim turns faster than a dead zone, by its speed above it in 0.12 % steps, once a fixed 60 ms
 *    block has seen it move, back the moment it stops (with keylock a tempo change: the key stays);
 *    touched (vinyl mode) = scratch: platter velocity drives the rate directly, with the
 *    track position following the platter (including stop and reverse). On a paused deck a turn
 *    that is not a VINYL scratch is a frame search: 1.8 s a platter turn, heard as a scrub (Addendum 75).
 *    Since test player 6c the CDJ-2000NXS2's VINYL rule around the hand (DECISIONS Q177, Q178; the main tree's FINDINGS Addendum 70):
 *    let go during a backspin, or of a platter spinning forward faster than the tempo, the track keeps following the platter (a coast)
 *    until it turns back slower than 11 degrees a second or slows to the tempo, then starts forward from the size of its last speed at
 *    the start's rate (or plays on); let go creeping forward slower than the tempo, it plays at once; let go still, or turning back slower,
 *    the start ramp; a hand resting on a moving deck brakes it at the brake's rate until the platter turns (mdj_jog, mdj_coast_check).
 *  - PAUSE in CDJ mode (test player 6g; DECISIONS Q226, Q241, Q243-Q245, W59): the CDJ-2000NXS2's audible pause, as its own firmware does
 *    it (measured in its emulator and read in its code: work/cdj_pause/REPORT.md, CODE_CHECK.md, outside the tree). Two stopped states:
 *    paused (stut: the PAUSE, a SEARCH tap or a jog turn on a paused deck) stutters, standing on a cue point (CUE in pause, a back cue, a
 *    load) is silent. The stutter: the cut at the playhead P, 908 output frames of zero, then the track's [P - 13 CD frames, P) back to
 *    back with hard seams at unity gain, through the playback's rate path (the tempo, MASTER TEMPO's stretcher); the part before the
 *    track's start silent (Q244); the jog and SEARCH move P in half-frame steps, the running pass playing on to the new P (or stopping at
 *    once behind it, Q245); PLAY cuts it, 12 frames of zero, plays from P; CUE fades the last value over 16 frames (1 - smoothstep). VINYL
 *    mode stays silent in pause, its frame search as before (mdj_stut_*). Its fix round (DECISIONS Q248, Q249; the CDJ's program measured
 *    again: work/cdj_pause/MORE.md, MANUAL.md, outside the tree), as the CDJ's states have it: standing on a cue point (stut_cue) the jog is
 *    ignored and a SEARCH tap starts the loop with P unchanged; CUE while paused sets the cue at P and stands there, silent, held or not,
 *    and CUE on the cue point previews from it while held; a fast jog forward leaves the read point at most about 60 half-frame blocks
 *    behind P (it jumps 40 on); VINYL back to CDJ mode while paused gives 1300 frames of zero, then the loop.
 *  - CUE/LOOP CALL and loops (test player 6h; DECISIONS Q251, Q252, W59; the CDJ-2000NXS2's own program measured in its emulator:
 *    work/cdj_pause/CALL.md, LOOP.md, outside the tree): CALL stands the deck silent on the called point, a hard cut, the point the cue
 *    point (a stored loop armed on its in-point; while a loop plays the buttons halve and double it: mdj_mem_call); a back cue keeps a loop
 *    whose in-point is the cue point; every repeat of a loop of 93 ms and more dips for 2 ms (its last 1 ms of the track faded to an exact
 *    zero, the next pass's first faded in: mdj_dip_*), with the CDJ's jumps at LOOP OUT past the end, a halving behind or near the playhead
 *    (with QUANTIZE and a beat grid landing in phase, without on in + 69: DECISIONS Q257) and SLIP's return from a loop.
 * All integer, no allocations in the audio path. */
#ifndef MDJ_DECK_H
#define MDJ_DECK_H
#include "mdj_engine.h"
#include "mdj_keylock.h"
#include "mdj_cues.h"
#include "mdj_nudge.h"
#include <stdio.h>

#ifndef MDJ_SCRATCH_DEFAULT
#define MDJ_SCRATCH_DEFAULT 1   /* the scratch model a fresh deck starts with: position tracking (Addendum 52; tests/scratch_test.c has the numbers); the settings can put the velocity model back */
#endif
#define MDJ_HOTCUES 8
#define MDJ_KL_RUNS 8           /* runs of one clock pitch the deck keeps of the stretcher's input (mdj_kl_src_q16): its look-ahead spans two or three pushes */
#define MDJ_MEMCUES 32
#define MDJ_SCAN_Q16 (4<<16)    /* SEARCH: 4x through the track while the button is held, back or forward (a stated choice; the decoder's 18.7 M instructions a second of audio, Addendum 29, take a 4x scan) */
/* SEARCH on a paused deck (Addendum 76 §4, Sander's choice, DECISIONS Q118): a press moves the playhead one step, half a CD frame — 1/150 s of the
 * track, ~7 ms, the CDJs' step — heard as the frame search's scrub; held MDJ_SEARCH_HOLD output frames it scans at 4x, as it did from the press.
 * 300 ms: a quick tap is held 50-150 ms, and the press reaches the deck through the ladder driver's 30 ms latch and the main loop, whose passes the
 * first unit measured up to 60 ms late (FINDINGS Addendum 61 §2): a tap is under 250 ms as the deck sees it; and a hold scans within 300 ms,
 * about a keyboard's key-repeat delay (250-660 ms). Counted in the frames the deck renders (the audio's own time, whatever the input's cadence) */
#define MDJ_SEARCH_HOLD 13230
#define MDJ_SEARCH_STEP_DEN 150 /* the step: 1/150 s of the track (294 frames at 44.1 kHz, 320 at 48) */
#define MDJ_BEND_Q16 2621       /* PITCH BEND: 4 % of the rate while the button is held (a stated choice; the jog's nudge depends on how fast it turns: mdj_nudge.h) */
#define MDJ_FOLLOW_MDPS 1598000 /* (6c's follow-up; DECISIONS Q178) the CDJ follows the platter at 7.99x at most (its 799 %, 2 degrees a second each: 1,598
                                 * degrees a second), under the hand and in a coast alike (mdj_jog) */
/* the frame search on a paused deck (Addendum 75): the playhead follows the counts' target with a 20 ms time constant (the scratch's
 * own pull, sc_corr_us); once it stands there its sound fades out, and with no count for 100 ms it is over (1 s without getting there
 * — a window that cannot fill — ends it where it is). In output frames (44.1 kHz); the fades' steps in Q15 a frame */
#define MDJ_PJ_TAU 882
#define MDJ_PJ_HOLD 4410
#define MDJ_PJ_GIVEUP 44100
#define MDJ_PJ_FADE_IN 128
#define MDJ_PJ_FADE_OUT 16
/* the CDJ's audible pause (test player 6g, above; REPORT.md's rule table): the slice in CD frames (13/75 s of the track: 7644 frames at 44.1 kHz,
 * 8320 at 48, the DSP's 26 half-frame blocks, CODE_CHECK.md §1); the zero between the cut and the loop (the CDJ's 1176 less its cut's mean
 * 268 past the point: its mean 908); PLAY's zero before the play; the CUE's hold-and-fade, in output frames */
#define MDJ_STUT_CDFR 13
#define MDJ_STUT_GAP 908
#define MDJ_STUT_PLAYZ 12
#define MDJ_STUT_FADE 16
/* (its fix round) VINYL back to CDJ mode while paused: 29.5 ms of zero before the loop, output frames (MORE.md §4: the CDJ's 6 ms blip, a leftover
 * block of its pause entry, and its 23.5 ms of zero: silence for the leftover, as Q244 has it); a fast jog forward (MORE.md §2): at a block's
 * start the read point this many half-frame blocks of the track behind P (about: the CDJ's 59-62 measured, medium certainty) jumps that many on */
#define MDJ_STUT_VGAP 1300
#define MDJ_STUT_FAR 60
#define MDJ_STUT_JUMP 40
/* (test player 6h; DECISIONS Q252; work/cdj_pause/LOOP.md, outside the tree) the CDJ's loop-repeat dip: N frames of the track, 1 ms (44 at 44.1 kHz,
 * 48 at 48); loops shorter than MDJ_DIP_MIN frames of a 44.1 kHz track (92.9 ms of the track, scaled by its rate) join hard, as before (the CDJ:
 * none at 3,864 frames halved, the dip at 4,107; its hand-set 3,846 dipped, which this boundary misses: approximate). Its jumps, in output frames:
 * the first repeat after LOOP OUT with the playhead past the end (a hold-and-fade of 44, 2 zeros, the loop from in + 33 frames of 44) and a
 * halving whose end lies behind it or less than N frames ahead (MDJ_DIP_PRE frames of the track on by S(j/44), then 88, 10 zeros, in + 69 of 44;
 * with QUANTIZE and a beat grid in phase instead: DECISIONS Q257): medium certainty there (LOOP.md §4) */
#define MDJ_DIP_N(rate) ((int)((rate)/1000u))
#define MDJ_DIP_MIN 4096u
/* (6h's check, L3) before a halving's hold the CDJ plays on with the regular fade-out's curve, S(j/44) from j = 43 down, for some frames: LOOP.md's
 * data show 17 and 19 on the noise (la/noise.txt, la/jumps_n.txt), 18 and 25 on the tone (la/tone.txt T8): its count varies with the CDJ's timing;
 * 18 here, about the middle */
#define MDJ_DIP_PRE 18
/* (test player 6h, DECISIONS Q257 "In phase now, measure later") dip_land's value for a halving's jump with QUANTIZE on and a beat grid: its landing
 * computed where its pre-fade ends, in phase (mdj_deck_render_raw) */
#define MDJ_DIP_PHASE INT64_MIN
/* beat loop sizes in quarter beats: 1/4 1/2 1 2 4 8 16 32 (CDJ BEAT LOOP range) */
static const int MDJ_LOOP_SIZES_Q[8]={1,2,4,8,16,32,64,128};
#define MDJ_LOOP_SIZES_N 8
#define MDJ_NOCUE 0xffffffffu
/* 2^(n/12) in Q16 for n = -12..+12 (KEY SHIFT) */
static const int32_t MDJ_SEMITONE_Q16[25]={32768,34716,36781,38968,41285,43740,46341,49097,52016,55109,58386,61858,65536,69433,73562,77936,82570,87480,92682,98193,104032,110218,116772,123715,131072};
static inline int32_t mdj_key_q16(int semis){ if(semis<-12) semis=-12; if(semis>12) semis=12; return MDJ_SEMITONE_Q16[semis+12]; }

typedef struct {
  mdj_clock_t clk;
  mdj_grid_t  grid;
  uint32_t    rate;
  /* cue */
  uint32_t cue;                 /* main cue point (frame) */
  int      cue_held;            /* CUE button down -> stutter playback */
  uint32_t hot[MDJ_HOTCUES];    /* hot cue frames or MDJ_NOCUE */
  uint32_t hot_out[MDJ_HOTCUES];/* hot LOOP end frame, or MDJ_NOCUE for a plain hot cue */
  uint8_t  hot_rgb[MDJ_HOTCUES][3]; uint8_t hot_has_rgb[MDJ_HOTCUES];
  uint32_t mem_in[MDJ_MEMCUES], mem_out[MDJ_MEMCUES]; int mem_n;   /* memory cues/loops, sorted */
  uint8_t  mem_active[MDJ_MEMCUES];                              /* ACTIVE LOOP (rekordbox flag, Addendum 53): engaged by itself when the playhead reaches it */
  char     mem_name[MDJ_MEMCUES][24];                            /* the rekordbox comment, for the marker and the cue list (empty: none) */
  uint32_t al_last_pos; uint32_t al_jump_gen;                    /* active loops: where the last render ended, and the jump_gen it saw (a seek is not a crossing) */
  /* loop */
  uint32_t loop_in, loop_out;   /* frames; loop_out==MDJ_NOCUE -> no loop defined */
  int      loop_active;
  /* a loop whose in-point QUANTIZE put on a beat still ahead of the playhead is played into, not jumped to (Addendum 75, the DJ review's
   * TRANSPORT-3 and its check's M2): until the playhead gets there the loop waits — no forward jump (it kept the track up to half a beat
   * out of phase with the other deck), and a loop shorter than the way to it (SHIFT 1/8, 1/4 beat) is not taken for a relocation */
  uint32_t loop_pend;           /* that in-point while the playhead has not reached it (MDJ_NOCUE: none) */
  uint32_t loop_pend_max;       /* how far before it the playhead may be and still wait (a beat: the snap moves it at most half of one) */
  /* slip */
  int      slip;                /* slip mode on */
  int64_t  slip_pos;            /* shadow clock position (32.32) */
  int      slipping;            /* currently diverged from slip_pos (loop/scratch/stutter) */
  int      slip_paused;         /* SLIP PAUSE (Addendum 52): PLAY/PAUSE in slip mode — the audible clock is stopped, the shadow runs on; PLAY lands on it */
  int      slip_at_play;        /* the slip started at this PLAY (Addendum 76 §3), nothing rendered since: PLAY in phase's seek takes the shadow along (mdj_deck_seek_in_phase) */
  /* quantize */
  int      quantize;
  int      quantize_beat;       /* snap resolution: 0 = beat, 1 = 1/2, 2 = 1/4, 3 = 1/8 (QUANTIZE BEAT VALUE) */
  /* jog model */
  int      vinyl;               /* touch = scratch (vinyl mode) vs always-nudge */
  int      touched;
  int32_t  jog_vel_q16;         /* smoothed platter velocity, Q16 (65536 = 1x forward) */
  int32_t  nudge_q16;           /* the jog's nudge (test player 6b, mdj_nudge.h): the bend as a term of the rate's multiplier, Q16 — the CDJ's share of nominal
                                 * speed added to the tempo, taken over the tempo the deck plays at (mdj_nudge_rel_q16) — set from the jog's reads at each read
                                 * and at each render block (mdj_deck_nudge_eval); 0 on a paused deck and under a hand scratching (VINYL) */
  mdj_nudge_t nudge;            /* ... the reads that carried a count, on the reads' own clock */
  uint32_t nudge_age;           /* ... output frames rendered since the last read (the render's clock between two reads) */
  int      scan;                /* SEARCH scanning (the MDJ-900's buttons): -1 back, +1 forward, 0 none — the rate is MDJ_SCAN_Q16 that way, paused or not */
  int      search_dir;          /* the SEARCH button held (mdj_search): -1 back, +1 forward, 0 none. Paused, the scan waits MDJ_SEARCH_HOLD frames (Addendum 76 §4) */
  uint32_t search_held;         /* output frames rendered since the press while the scan waits */
  int      search_step;         /* steps a press asked for that the frame search could not take yet (the stretcher's tail first): signed, a step each */
  int      pj_land;             /* the frame search's target is a SEARCH step's: PLAY plays from there, as CUE sets the cue there, the scrub there or not
                                 * (a jog count's search: PLAY plays on from the playhead, Addendum 75 §11) */
  int32_t  bend_q16;            /* PITCH BEND held: +-MDJ_BEND_Q16 on the rate, beside the jog's nudge (0 = none) */
  /* master tempo (keylock) */
  int      master_tempo;        /* keylock on: pitch fader changes tempo only */
  int      key_shift;           /* KEY SHIFT (Addendum 53): semitones, -12..+12; the clock resamples by 2^(n/12) and the stretcher undoes the tempo change */
  int      key_sync;            /* KEY SYNC: the app sets key_shift from the master's key while this is on (deck-side it is a flag for the screen) */
  mdj_kl_t kl; int kl_ready;    /* the stretcher: SoundTouch's TDStretch (mdj_keylock.h, Addendum 76 §1). It keeps what is left of the sequence it
                                 * plays, so a block pulls what it needs straight out of it (the WSOLA's 30 ms hop outgrew a block: kl_left held its tail) */
  int16_t  kl_src[8192*2];      /* staging: clock-rendered frames fed into the stretcher */
  int64_t  kl_real_from, kl_real_end;        /* the stretcher's input (its indices): the last run the clock rendered starts at real_from and
                                              * the clock's last frame ends at real_end; zeros pushed while it stood (paused) are not track (Addendum 75) */
  int64_t  kl_run_end[MDJ_KL_RUNS]; int32_t kl_run_r[MDJ_KL_RUNS]; int kl_runs;   /* the stretcher's input in runs of one clock pitch (the stretch
                                              * path's rclk, Q16), oldest first: each run's end (its index) and pitch. Its look-ahead in source frames is
                                              * each run's frames at the pitch the clock rendered them at (mdj_kl_src_q16; Addendum 76 §1): a key step
                                              * changes the pitch while ~95 ms rendered at the old one are still to be heard */
  int      kl_idle;             /* the stretcher stands (test player 5.1, FINDINGS Addendum 77 §12; DECISIONS Q140): a paused deck whose stretcher has played out
                                 * what the clock rendered before the pause; emptied, nothing pushed or pulled until the deck renders again, when it starts afresh
                                 * at the clock (mdj_deck_render_stretch) */
  int      reverse;             /* DIRECTION REV: playback runs backwards (slip reverse when slip is on) */
  int      autoloop_i;          /* index into MDJ_LOOP_SIZES for the BEAT LOOP button */
  /* VINYL SPEED ADJUST (Addendum 35): brake on pause, start on play, start on platter release — linear ramps of the rate; since test player 6c
   * the CDJ's (FINDINGS Addendum 80 §4): straight lines in speed, a full swing between 0 and the tempo in the time at any tempo, a part of it
   * that share; the touch's brake while the hand rests, the start after a let-go or a coast (mdj_vinyl_start) */
  int      brake_frames, start_frames;   /* durations in output frames (0 = instant, the default and the old behaviour) */
  int      vsa_mode;            /* which events ramp: 0 touch+release (brake: pause, touch; start: play, release), 1 touch (brake: pause, touch; start: play), 2 release (brake: pause; start: play, release) */
  int32_t  ramp_q16; int ramp_dir;       /* PLAY/PAUSE ramp: multiplier on the rate, -1 braking (playing stays 1 until it reaches 0), +1 starting, 0 none */
  int64_t  ramp_rem, tb_rem;    /* (test player 6c) what a ramp's step left over, carried to the next: a 5.5 s ramp's 64-frame step of 17.1 lost 0.8 % */
  /* the CDJ's VINYL rule around the hand (test player 6c; DECISIONS Q177, Q178): */
  int      coast;               /* the top let go and the platter still drives the track, as under the hand: -1 a backspin (it turns back at 11 degrees a
                                 * second or more), +1 a forward spin faster than the tempo; 0 none (mdj_coast_check ends it) */
  int32_t  coast_q16;           /* ... the speed it followed at the last read that carried a count fresh (x nominal, Q16, its size): the start's beginning */
  int      tb;                  /* a hand resting on a moving deck (VINYL), the platter not turned since the touch: the speed runs down at the brake's rate */
  int32_t  tb_q16;              /* ... the speed now, x nominal, Q16, signed */
  mdj_nudge_t plat;             /* the platter's speed meter: every read's count, the hand's too (mdj_nudge.h's estimator, its history never let go) */
  int64_t  fol_rem;             /* (6c's follow-up) the CDJ's follow limit: what its scaling of the counts left over (mdj_jog) */
  uint32_t ticks_per_rev;       /* encoder resolution: ticks per platter revolution */
  uint32_t platter_rpm_x100;    /* nominal platter speed: 3333 = 33.33 rpm (CDJ default) */
  /* scratch model (Addendum 52): 0 = the velocity model (ticks per poll, light IIR), 1 = position tracking. In model 1 the
   * platter's tick count since the grab is the reference: a position ESTIMATE runs between the ticks (last estimate +
   * velocity x dt, clamped into the interval the count allows, so it is continuous and never more than one tick from the
   * truth), the velocity is averaged over the last ~sc_window ticks (a window in ticks, not in time: slow movement gets the
   * long average it needs, fast movement a short one; between sc_tau_us and sc_tau_max_us), and the audio follows the
   * estimate: command = velocity + (estimate - audio position) / sc_corr_us. */
  int      scratch_model; uint32_t sc_tau_us, sc_tau_max_us, sc_corr_us, sc_window;
  int64_t  sc_plat;             /* platter ticks since the grab */
  int64_t  sc_grab_pos;         /* clock position (32.32) the ticks are counted from. A clock move that is not the hand's doing — a loop wrap,
                                 * the slip return — moves it by the same amount, so the audio's progress stays continuous (Addendum 52 review) */
  int64_t  sc_est_q16;          /* position estimate, ticks since the grab, Q16 */
  int32_t  sc_vel_q16;          /* filtered hand velocity, x nominal, Q16 */
  uint32_t sc_jump_gen;         /* jump_gen last seen by the controller (a relocation re-anchors) */
  int      sc_stalled;          /* the render could not move the clock under the hand (window miss, end): the controller re-anchors instead of catching up */
  /* frame search on a paused deck (Addendum 75, the DJ review's PLATTER-8 and TRANSPORT-6): the jog turned while the deck is paused, but
   * not as a VINYL scratch (the top touched), moves the playhead 1.8 s a platter turn — the CDJ's frame search, and the scratch's own
   * scale — clamped to the track; the render plays the way there as a short scrub, by a follower of its own (not the scratch path: no
   * slip starts, the stretcher is left as it is, and the counts are heard at once, not through the stretcher's look-ahead). The deck
   * stays paused; CUE then sets the cue there. */
  int      pj;                  /* the frame search is on (counts came; the playhead is on its way or has just got there) */
  int32_t  pj_gain;             /* its sound's gain, Q15: up over 6 ms while the playhead moves, down over 46 ms once it stands (from and back to the pause's
                                 * silence without a click, and no thump from the one frame it stands on) */
  int64_t  pj_target;           /* where the counts put the playhead: the anchor + the counts x 1.8 s a turn, 32.32 source frames, inside the track */
  uint32_t pj_idle;             /* output frames rendered since the last count */
  uint32_t pj_gen;              /* jump_gen at its start: a relocation ends it */
  uint32_t cue_gen;             /* bumps on every hot/memory cue change: the app writes the list back to the stick when it moves */
  uint32_t jump_gen;            /* bumps on every absolute relocation (mdj_deck_seek: hot cue, cue, memory call, reloop, beat jump, search; NOT the
                                 * slip return): the device audio thread rewinds the queued output on it when audio_rewind is on (Addendum 51) */
  /* the CDJ's audible pause (test player 6g; the header's last item): */
  int      stut;                /* paused, the CDJ's way (PAUSE; a SEARCH tap or, in CDJ mode, a jog turn on a paused deck): the stutter sounds in CDJ mode;
                                 * 0 standing (on the cue point after CUE in pause, a back cue, a CUE preview's end, a load; the track's end): silent */
  int      stut_run;            /* the stutter sounded in the last render: its pass goes on; 0, a pass starts at P less the slice */
  int64_t  stut_rh;             /* the pass's read head, 32.32 source frames: from P less the slice up to P (the clock's position, which stands) */
  int64_t  stut_acc;            /* CDJ mode, a paused deck's jog: what its counts moved short of a whole step, 32.32 (P moves in whole steps) */
  uint32_t stut_gap;            /* output frames of zero still to come before the loop (the pause's cut; VINYL off while paused) */
  uint32_t stut_gen;            /* jump_gen the pass started at: a relocation (a beat jump, CALL) starts the next one at once */
  uint32_t stut_miss;           /* output frames whose slice the window did not hold (just after a far jump): zero, nothing asked of the decoder */
  uint8_t  stut_fade, stut_zero, stut_out, kl_stut;   /* the CUE's fade and PLAY's zero still to come; the last render_raw gave the stutter;
                                 * the stretcher holds the stutter (not track: no look-ahead, mdj_stretch_held_lag) */
  uint8_t  stut_cue;            /* (its fix round, DECISIONS Q248, Q249) standing on a cue point, the CDJ's other stopped state (CODE_CHECK.md §3): after CUE
                                 * in pause, a back cue, a CUE preview's end, a load; never with stut. The track's end is neither (stut 0, stut_cue 0) */
  int16_t  stut_hold[2], last_out[2];   /* the value the CUE's fade holds; the last frame the deck gave its caller */
  /* (test player 6h) the CDJ's loop-repeat dip (DECISIONS Q252; work/cdj_pause/LOOP.md): on the frames the clock renders (mdj_deck_render_raw: before
   * MASTER TEMPO's stretcher, as the CDJ's DSP), by their source position */
  int64_t  dip_land, dip_oz;    /* the fade-in's first source frame, 32.32: a repeat's in-point, a jump's landing; dip_oz (release A61, 6h's fresh look's L-B): a halving's old loop's last frame, whose end dip its pre-fade multiplies into (0: none) */
  uint32_t dip_gen;             /* jump_gen the dip's state belongs to: a relocation ends it (a hard cut, as before) */
  uint8_t  dip_in;              /* the fade-in runs: the N - 1 frames from dip_land scaled by S((i + 1)/N) */
  uint8_t  dip_first;           /* the loop was closed with the playhead at or past its end (LOOP OUT): its first repeat is the CDJ's jump */
  uint8_t  dip_hold, dip_hlen, dip_zero, dip_adv;   /* a jump: the hold-and-fade frames still to come of its dip_hlen (1 - S((k + 1)/hlen) on the held
                                 * value), then dip_zero zeros; dip_adv: the clock runs on meanwhile (SLIP's return: where the track would have been) */
  uint8_t  dip_pre;             /* (6h's check, L3) a halving's jump: the frames still to come of its pre-fade (the track playing on, S(j/44) from j = 43 down),
                                 * the clock going to dip_land at its end, where the hold begins */
  int16_t  dip_v[2], raw_last[2];   /* the held value; the last frame mdj_deck_render_raw rendered of the track (0: none) */
  uint32_t call_cue;            /* (CUE/LOOP CALL, DECISIONS Q251; work/cdj_pause/CALL.md) the point a CALL stood the deck on: PLAY from it, still standing
                                 * there, starts without VINYL's start ramp (CALL.md §6); MDJ_NOCUE: none */
} mdj_deck_t;

static inline void mdj_deck_init(mdj_deck_t*d,const int16_t*src,uint32_t frames,uint32_t rate,mdj_grid_t grid){
  memset(d,0,sizeof *d); mdj_clock_init(&d->clk,src,frames,rate); d->grid=grid; d->rate=rate;
  d->cue=1; d->loop_in=MDJ_NOCUE; d->loop_out=MDJ_NOCUE; d->loop_pend=MDJ_NOCUE; d->quantize=1; d->vinyl=1; d->stut_cue=1;   /* (a load: on its cue point; with AUTO CUE off the player then
                                                                                    * plays it or pauses it there, mdj_stut_here: app_load_files) */
  d->call_cue=MDJ_NOCUE;
  d->jog_vel_q16=65536; d->nudge_q16=0; d->ticks_per_rev=2048; d->platter_rpm_x100=3333; d->autoloop_i=4; d->scratch_model=MDJ_SCRATCH_DEFAULT; d->sc_tau_us=4000; d->sc_tau_max_us=60000; d->sc_corr_us=20000; d->sc_window=16;
  for(int i=0;i<MDJ_HOTCUES;i++){ d->hot[i]=MDJ_NOCUE; d->hot_out[i]=MDJ_NOCUE; }
  d->kl_ready=(mdj_kl_init(&d->kl,MDJ_OUT_RATE)==0);      /* the stretcher is fed the CLOCK's output, which is always at the output rate: set up
                                                          * for the source's rate it made a 96 kHz track play 25 % fast with master tempo or a key
                                                          * shift (the WSOLA's hop outgrew kl_left) and cost 2-4x the RAM and search (Addendum 54) */
}
/* release the stretcher buffers (73 KB: it always runs at the output rate; the WSOLA's were 0.7 MB) — call before freeing/reusing a deck */
static inline void mdj_deck_free(mdj_deck_t*d){ if(d->kl_ready) mdj_kl_free(&d->kl); d->kl_ready=0; }
static inline int64_t mdj_deck_stretch_lag(const mdj_deck_t*d);   /* below: the stretcher's look-ahead in source frames */
__attribute__((noinline,unused)) static int64_t mdj_stretch_held_lag(const mdj_deck_t*d);   /* below: the same, off the stretcher's path too */
/* a stretcher reset throws away the look-ahead the clock rendered into it. The slip shadow runs in rendered time and counted
 * those frames, so they come out of it too — or a slip that a hot cue, a scratch grab or a MASTER TEMPO toggle started (each
 * resets the stretcher) came back ~30 ms late with MASTER TEMPO on (Addendum 54, second review). Not slipping: the shadow is
 * the clock, less the same; if no slip starts, the next render puts it back on the clock. */
static inline void mdj_slip_unrender(mdj_deck_t*d,int64_t lag){ if(!d->slip||lag<=0) return; int64_t to=(d->slipping?d->slip_pos:d->clk.pos)-(lag<<32); d->slip_pos=to<0?0:to; }
/* the stretcher emptied (a relocation, a slip return, a path change): its input's indices start again at 0, and the runs below with them */
__attribute__((noinline,unused)) static void mdj_stretch_restart(mdj_deck_t*d){ if(d->kl_ready) mdj_kl_reset(&d->kl); d->kl_real_from=d->kl_real_end=0; d->kl_runs=0; d->kl_stut=0; }
/* the stretcher's input up to `end` (its index) was rendered at the clock pitch r (the stretch path's rclk, Q16): a run of its own, or the
 * newest one longer (the oldest goes when all are taken: the look-ahead spans two or three pushes) */
static inline void mdj_kl_run_add(mdj_deck_t*d,int64_t end,int32_t r){
  if(d->kl_runs&&d->kl_run_r[d->kl_runs-1]==r){ d->kl_run_end[d->kl_runs-1]=end; return; }
  if(d->kl_runs==MDJ_KL_RUNS){ memmove(d->kl_run_end,d->kl_run_end+1,sizeof d->kl_run_end[0]*(MDJ_KL_RUNS-1)); memmove(d->kl_run_r,d->kl_run_r+1,sizeof d->kl_run_r[0]*(MDJ_KL_RUNS-1)); d->kl_runs--; }
  d->kl_run_end[d->kl_runs]=end; d->kl_run_r[d->kl_runs]=r; d->kl_runs++; }
/* the stretcher's input frames [from, to) in source frames at the clock's pitch, Q16 (the source/output ratio and the nudge not in it): each
 * run's frames at the pitch it was rendered at; frames older than the runs kept, or none kept, at `now` (Addendum 76 §1: the WSOLA's look-ahead
 * was all taken at the pitch of the moment, which a key step made up to ~3 ms wrong, and SoundTouch's twice that, for a sequence) */
__attribute__((noinline,unused)) static int64_t mdj_kl_src_q16(const mdj_deck_t*d,int64_t from,int64_t to,int32_t now){
  int64_t sum=0, hi=to;
  for(int i=d->kl_runs-1;i>=0&&hi>from;i--){ int64_t lo=i>0?d->kl_run_end[i-1]:from; if(lo<from) lo=from; if(lo>hi) lo=hi; sum+=(hi-lo)*d->kl_run_r[i]; hi=lo; }
  if(hi>from) sum+=(hi-from)*now;
  return sum; }
/* the platter drives the track (VINYL): the hand on it, or a coast after it (test player 6c) — the scratch's path */
static inline int mdj_deck_held(const mdj_deck_t*d){ return d->vinyl&&(d->touched||d->coast); }
/* the frame search is on (Addendum 75): the deck paused, no hand scratching (VINYL), SEARCH not held, no relocation since it began */
static inline int mdj_pj_on(const mdj_deck_t*d){ return d->pj&&!d->clk.playing&&!mdj_deck_held(d)&&!d->scan&&d->pj_gen==d->jump_gen; }
/* the CDJ's audible pause sounds (test player 6g): paused the CDJ's way, in CDJ mode, nothing else rendering (SEARCH's scan, VINYL's frame search
 * left running, SLIP PAUSE's background) */
static inline int mdj_stut_sounds(const mdj_deck_t*d){ return d->stut&&!d->vinyl&&!d->clk.playing&&!d->scan&&!d->pj&&!d->slip_paused; }
/* the deck still: the panel's refresh is measured again only while no track plays (test player 6e; Sander's decision of 2026-12-01,
 * DECISIONS Q202; mdj_fb.h's mdj_fb_refresh_retry). Not playing (a CUE preview and a hot cue held play too), no PLAY/PAUSE ramp, no
 * hand on the platter (a scratch, or one resting: tb), no coast or backspin, no frame search, SEARCH scan or step under way, no SLIP
 * PAUSE (its shadow runs on), no audible pause (test player 6g: it renders as playing does) */
static inline int mdj_deck_still(const mdj_deck_t*d){ return !d->clk.playing&&!d->ramp_dir&&!d->touched&&!d->tb&&!d->coast&&!d->pj&&!d->scan&&!d->search_step&&!d->slip_paused&&!mdj_stut_sounds(d); }
/* the deck's transport plays the track backwards (test player 6f2's check, its M1; Sander's decision of 2026-12-06, DECISIONS Q221: "While
 * the music plays backwards (REV or search back), prepare the sound behind in a hurry again, as today. Backspins stay as you chose"): DIRECTION
 * REV while the deck plays (a PLAY/PAUSE ramp, a CUE or hot cue preview too), or SEARCH scanning back, paused or not (REV turns the scan
 * round, as it turns the rate) — never the platter (a hand on it in VINYL, or its coast after a let-go: mdj_deck_held), a paused deck's frame
 * search or SEARCH step, or SLIP PAUSE. The main loop's, for the decoder's rule U (mdj_decprio.h) */
static inline int mdj_deck_back(const mdj_deck_t*d){ int dir=d->scan?d->scan:d->clk.playing; return !mdj_deck_held(d)&&(d->reverse?dir>0:dir<0); }
/* the frame search's target moved by `by` (32.32 source frames), clamped to the track; the search started at the playhead when it is not on (the
 * jog's counts on a paused deck, Addendum 75 §11; SEARCH's step, Addendum 76 §4). 0: not now — the stretcher still plays out what the clock rendered
 * before the pause (its last < 95 ms): the search starts once that is heard, so none of it is left to come out after the scrub (the stretcher is not
 * reset for it) */
__attribute__((noinline,unused)) static int mdj_pj_move(mdj_deck_t*d,int64_t by){
  if(!mdj_pj_on(d)){
    if(d->kl_ready&&(d->master_tempo||d->key_shift)&&mdj_kl_heard(&d->kl)<d->kl_real_end) return 0;
    d->pj=1; d->pj_gain=0; d->pj_target=d->clk.pos; d->pj_gen=d->jump_gen; }   /* anchored at the playhead */
  int64_t t=d->pj_target+by, lo=(int64_t)1<<32, hi=d->clk.src_frames>4?(int64_t)(d->clk.src_frames-3)<<32:lo;
  d->pj_target=t<lo?lo:t>hi?hi:t; d->pj_idle=0; return 1;
}
/* SEARCH's step on a paused deck, steps of 1/150 s each the way a scan would go (REV turns it round, as it turns the scan), 32.32 source frames */
static inline int64_t mdj_search_step(const mdj_deck_t*d,int steps){ return ((int64_t)(d->rate?d->rate:44100)<<32)/MDJ_SEARCH_STEP_DEN*(d->reverse?-steps:steps); }
/* the CDJ's audible pause (test player 6g): P, the paused deck's clock, moved by `by` (32.32 source frames: a SEARCH tap's step, the jog's whole
 * steps) in CDJ mode, clamped to the track as the frame search's target is; the deck paused the CDJ's way: its running pass plays on to the new
 * P, or ends at once when P moved behind it (mdj_stut_loop); from the cue point the loop starts (Q244, Q245). No relocation (jump_gen): the
 * stretcher, the slip shadow and the pre-rolls stay as they are */
__attribute__((noinline,unused)) static void mdj_stut_move(mdj_deck_t*d,int64_t by){
  int64_t t=d->clk.pos+by, lo=(int64_t)1<<32, hi=d->clk.src_frames>4?(int64_t)(d->clk.src_frames-3)<<32:lo;
  d->clk.pos=t<lo?lo:t>hi?hi:t; d->stut=1; d->stut_cue=0; if(d->dip_first&&(d->loop_out==MDJ_NOCUE||d->clk.pos<((int64_t)d->loop_out<<32))) d->dip_first=0; }   /* (A61's review, N1) P moved back into the loop: its first repeat the regular one, not LOOP OUT's jump (mdj_loop_out's test again) */
/* the sound to silence at CUE, the CDJ's way (its cue state, mode 4: CODE_CHECK.md §3): standing on the cue point; in CDJ mode the deck's last
 * output frame held and faded over MDJ_STUT_FADE frames by the next render (mdj_stut_pre). VINYL mode as before (a hard cut) */
static inline void mdj_stut_cue(mdj_deck_t*d){ d->stut=0; d->stut_cue=1; d->stut_gap=0; d->stut_acc=0;
  if(!d->vinyl&&(d->last_out[0]||d->last_out[1])){ d->stut_fade=MDJ_STUT_FADE-1; d->stut_hold[0]=d->last_out[0]; d->stut_hold[1]=d->last_out[1]; } }
/* paused the CDJ's way where the deck stands, P unchanged: a SEARCH tap on a cue point (6g's fix round, DECISIONS Q249) and a load without AUTO
 * CUE (the player's app_load_files; 6g's second check's L1, DECISIONS Q244: the CDJ stands on a cue only where AUTO CUE or CUE put it) */
static inline void mdj_stut_here(mdj_deck_t*d){ d->stut=1; d->stut_cue=0; d->stut_run=0; d->stut_acc=0; }
/* SEARCH pressed (dir -1 back, +1 forward) or let go (0), the MDJ-900's buttons (Addendum 76 §4, DECISIONS Q118). A playing deck scans at 4x
 * while it is held, as before. A paused one moves one step at the press, through the frame search (heard as a short scrub; CUE sets the cue
 * there, PLAY plays from there), and held MDJ_SEARCH_HOLD output frames it scans at 4x (mdj_deck_render counts them). A step the frame
 * search cannot take yet (the stretcher's tail) is taken by the first block that can; letting go does not cancel it (a tap is a step) */
static inline void mdj_search(mdj_deck_t*d,int dir){
  if(!dir){ d->search_dir=0; d->scan=0; d->search_held=0; return; }
  d->search_dir=dir; d->search_held=0;
  if(d->clk.playing){ d->scan=dir; d->search_step=0; return; }
  d->scan=0;
  if(!d->vinyl){ if(d->stut_cue) mdj_stut_here(d);                                    /* CDJ mode on a cue point (6g's fix round, DECISIONS Q249; REPORT.md,
                                                                                    * CODE_CHECK.md §3, the manual's step 1, MANUAL.md): the loop starts there, P unchanged */
    else mdj_stut_move(d,mdj_search_step(d,dir)); return; }                        /* CDJ mode, paused (test player 6g, DECISIONS Q245): P one step, the stutter follows;
                                                                                    * no scrub (VINYL's frame search as before) */
  d->stut=1; d->stut_cue=0;                                                        /* (VINYL: paused the CDJ's way, silent there; CDJ mode then loops) */
  if(!d->search_step&&mdj_pj_move(d,mdj_search_step(d,dir))) d->pj_land=1; else if(d->search_step>-8&&d->search_step<8) d->search_step+=dir;
}
/* the render goes through the stretcher: keylock or a key shift on, and neither a hand scratching nor the frame search, whose counts
 * are heard at once (through the stretcher's look-ahead each came 16-50 ms late: the DJ review's PLATTER-8 check) */
__attribute__((noinline,unused)) static int mdj_deck_on_stretch(const mdj_deck_t*d){ return (d->master_tempo||d->key_shift)&&d->kl_ready&&!mdj_deck_held(d)&&!mdj_pj_on(d); }
/* playback leaves the stretcher while the deck plays (a platter grab with keylock or a key shift on, keylock off with no key shift, the
 * key shift back to 0 with keylock off) or restarts it (keylock toggled under a key shift): the clock has rendered up to ~50 ms past
 * what is heard into it (the WSOLA's; SoundTouch's TDStretch's up to ~95 ms since Addendum 76), and the reset threw that away — the
 * track skipped 16-50 ms ahead, by the hop's phase, and a synced mix went that far out (Addendum 75, the DJ review's PLATTER-6). Now
 * the clock goes back to the frame being heard: the read position of the sequence being played plus what of it has gone out
 * (mdj_kl_heard; the nominal lag, mdj_deck_stretch_lag, is up to half the seek and the sequence's drift off it),
 * counting only frames a running clock rendered (the zeros pushed while it stood are no track), at the rate it rendered them (the
 * nudge as it is now). A landing inside a loop stays inside it (the look-ahead may span a wrap). The slip shadow, which ran in rendered
 * time over every frame pushed, gives back the stretcher's look-ahead as the slip return and a relocation do (mdj_stretch_held_lag:
 * output time, which the shadow keeps, not the frame heard). Paused (a hand, the frame search, keylock toggled), only the shadow's
 * book-keeping: the clock rendered nothing. Then the stretcher starts afresh. Called before the change, while the deck still describes
 * its input. */
static inline void mdj_stretch_land(mdj_deck_t*d){
  if(d->slip&&d->slipping){ int64_t to=d->slip_pos-(mdj_stretch_held_lag(d)<<32); d->slip_pos=to<0?0:to; }   /* (before the clock moves: as mdj_slip_unrender) */
  if(d->kl_ready&&(d->master_tempo||d->key_shift)){
    int64_t avail=mdj_kl_avail(&d->kl), h=mdj_kl_heard(&d->kl); if(h>avail) h=avail; if(h<0) h=0;
    int32_t k=mdj_key_q16(d->key_shift), rclk=d->master_tempo?k:(int32_t)(((int64_t)d->clk.pitch_q16*k)>>16); if(rclk<1024) rclk=1024;   /* the clock's pitch on the stretch path */
    int64_t from=h>d->kl_real_from?h:d->kl_real_from;
    if(d->clk.playing&&avail>from){
      int64_t back=mdj_kl_src_q16(d,from,avail,rclk)*d->clk.jog_q16; if(d->clk.base_q16!=65536) back=(back>>8)*d->clk.base_q16>>8; if(d->reverse) back=-back;   /* the source frames those
                                                                              * pushed frames are, 32.32: each run at the pitch it was rendered at (a key step just before) */
      int64_t to=d->clk.pos-back;
      if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in){ int64_t in_fx=(int64_t)d->loop_in<<32, out_fx=(int64_t)d->loop_out<<32, len=out_fx-in_fx;
        if(d->clk.pos>=in_fx&&d->clk.pos<out_fx){ if(to<in_fx) to+=((in_fx-to+len-1)/len)*len; else if(to>=out_fx) to-=((to-out_fx)/len+1)*len; } }
      if(to<((int64_t)1<<32)) to=(int64_t)1<<32;
      d->sc_grab_pos+=to-d->clk.pos; d->clk.pos=to; } }                                  /* (the clock moved, not a hand: a scratch's anchor moves with it) */
  if(d->slip&&!d->slipping) d->slip_pos=d->clk.pos;                                    /* (not slipping: the shadow is the clock) */
  mdj_stretch_restart(d);
}
static inline void mdj_stretch_reset(mdj_deck_t*d){ mdj_stretch_land(d); }   /* (before the toggle: the stretcher's input is the old path's) */
static inline void mdj_master_tempo(mdj_deck_t*d,int on){ on=on&&d->kl_ready; if(on!=d->master_tempo) mdj_stretch_reset(d); d->master_tempo=on; }   /* a toggle starts the stretcher afresh at the clock (its buffered input belongs to the other path) */
/* KEY SHIFT in semitones (-12..+12); 0 with keylock off returns to the plain path */
static inline void mdj_key_shift_set(mdj_deck_t*d,int semis){ if(semis<-12) semis=-12; if(semis>12) semis=12; if(!d->kl_ready) semis=0; if((semis!=0)!=(d->key_shift!=0)&&!d->master_tempo) mdj_stretch_reset(d); d->key_shift=semis; }

/* ---- grid snapping ---- */
__attribute__((noinline,unused)) static uint32_t mdj_snap(mdj_deck_t*d,uint32_t frame){
  if(!d->quantize||!d->grid.n) return frame;
  /* nearest beat: prev/next from the grid (extrapolated before the first and after the last anchor) */
  uint32_t prev=mdj_grid_prev_beat(&d->grid,frame,d->rate), next=mdj_grid_next_beat(&d->grid,frame,d->rate);
  if(prev>frame) prev=frame; if(next<frame) next=frame;
  if(d->quantize_beat>0&&next>prev){                                     /* 1/2, 1/4, 1/8 beat: nearest subdivision of this beat */
    uint32_t n=1u<<(d->quantize_beat&3), step=(next-prev)/n; if(step){ uint32_t k=(frame-prev+step/2)/step; if(k>n) k=n; uint32_t r=prev+k*step; return r<1?1:r; } }
  uint32_t r=(frame-prev <= next-frame) ? prev : next; return r<1?1:r;
}
/* relocate the deck (cue/hot cue/CALL): flush the stretcher so no pre-jump audio plays */
static inline void mdj_deck_seek(mdj_deck_t*d,uint32_t frame){ mdj_slip_unrender(d,mdj_stretch_held_lag(d)); mdj_clock_seek(&d->clk,frame); mdj_stretch_restart(d); d->jump_gen++; }
/* PLAY in phase with SYNC (the app's app_sync_align): a relocation right after PLAY; a slip that this PLAY started (a loop or REV set on a
 * plain pause, Addendum 76 §3) starts from the phased position with it, so leaving the loop or REV lands where the track, started in
 * phase, would have been (Sander's Q121: "from the PLAY on") — any other relocation leaves the slip's background where it is */
static inline void mdj_loop_arm(mdj_deck_t*d,uint32_t pos,uint32_t bl);   /* below */
__attribute__((noinline,unused)) static uint32_t mdj_beatlen_at(mdj_deck_t*d,uint32_t frame);
static inline void mdj_deck_seek_in_phase(mdj_deck_t*d,uint32_t frame){ int carry=d->slip&&d->slipping&&d->slip_at_play; mdj_deck_seek(d,frame); if(carry) d->slip_pos=d->clk.pos;
  if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&frame<d->loop_in){ uint32_t bl=mdj_beatlen_at(d,d->loop_in); if(d->loop_in-frame<=bl) mdj_loop_arm(d,frame,bl); } }   /* (test player 6g,
                                                                                    * DECISIONS Q199's fourth item) a loop the deck stood on (RELOOP, CALL) and the phase moved
                                                                                    * the playhead before: it plays into it, in phase, as AUTO LOOP's does (Addendum 75's TRANSPORT-3);
                                                                                    * the render pulled it onto the in-point, out of phase by the move */
/* SEARCH / needle drop: relocate; an active loop is left when the target is outside it (CDJ) */
static inline void mdj_deck_search(mdj_deck_t*d,uint32_t frame){ if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&(frame<d->loop_in||frame>=d->loop_out)) d->loop_active=0; mdj_deck_seek(d,frame); }
__attribute__((noinline,unused)) static uint32_t mdj_beatlen_at(mdj_deck_t*d,uint32_t frame){
  int i=mdj_grid_find(&d->grid,frame); if(i<0||!d->grid.b[i].bpm100) return (uint32_t)(((uint64_t)d->rate*60)/128);
  return (uint32_t)(((uint64_t)d->rate*6000u)/d->grid.b[i].bpm100);
}

/* ---- transport ---- */
static inline uint32_t mdj_pos(mdj_deck_t*d){ return mdj_clock_frame(&d->clk); }
static inline void mdj_slip_exit(mdj_deck_t*d);    /* defined below: land on the shadow clock when leaving a slipping state */
/* SLIP starts only from a running clock or a running background (Addendum 75, the DJ review's TRANSPORT-5 and its check's M3): a
 * hot cue, a loop, RELOOP, REV or a hand on the platter on a deck that is merely paused acts as with SLIP off — before, the shadow ran
 * on through the pause from the paused position and the release (or the loop's end) jumped ahead by the time held. In SLIP PAUSE the
 * shadow runs on, and slipping is already on. Asked before PLAY's own state change (mdj_hot_press sets the clock running itself) */
static inline int mdj_slip_runs(const mdj_deck_t*d){ return d->clk.playing||d->slip_paused; }
static void mdj_coast_pause(mdj_deck_t*d); static void mdj_plat_quit(mdj_deck_t*d,int slip);   /* below: PAUSE during a coast (test player 6c); the platter's quit (A61's third check, L-4: a back cue, the preview's end, CALL) */
static inline void mdj_play_pause(mdj_deck_t*d){
  if(d->coast){ if(d->clk.playing){ mdj_coast_pause(d); d->stut=1; d->stut_cue=0; return; } mdj_plat_quit(d,0); }   /* PLAY during a coast pauses (test player 6c); (A62, A61's final check's L-3) a coast a stop left on the deck (the track's end in a render, the app's USB stop, SLIP PAUSE's pad release l.490, a loop left in it l.728) quits as the next render would quit it (l.1071), and PLAY plays: it was taken as PAUSE before that render */
  if(d->cue_held){ d->cue_held=0;                                                       /* PLAY while CUE is held (Addendum 75, the DJ review's TRANSPORT-1, as Gemini's manual
                                                                                         * and the CDJs have it): the preview plays on from here, and the CUE release no longer returns */
    if(d->slip_paused){ d->slip_paused=0; d->slipping=0; d->slip_pos=d->clk.pos; }     /* (a preview started in SLIP PAUSE: playing on from here ends the pause, or the next PLAY jumped to the shadow) */
    return; }
  if(d->slip_paused){                                                                   /* SLIP PAUSE ends: play on from where the track would have been (Addendum 52) */
    int braking=d->ramp_dir<0; d->slip_paused=0; d->ramp_dir=0; mdj_slip_exit(d); d->clk.playing=1;
    if(d->vinyl&&d->start_frames>0){ if(!braking) d->ramp_q16=0; d->ramp_dir=+1; }       /* PLAY during the brake: spin up from the speed it had, on the shadow */
    return; }
  if(d->ramp_dir&&!d->clk.playing){ d->ramp_dir=0; d->ramp_q16=65536; } if(d->ramp_dir){ d->ramp_dir=-d->ramp_dir; if(d->ramp_dir<0&&d->clk.playing){ d->stut=1; d->stut_cue=0; d->stut_run=0; d->stut_acc=0; d->stut_gap=MDJ_STUT_GAP; d->stut_zero=0; } return; }   /* PLAY during a brake = spin back up from where it is (and vice versa); (A61's review, L2) PAUSE turning a start into a brake pauses the CDJ's way, as below (the start's renders had cleared it); a playing deck only (its fresh check, L1: a ramp the track's end left on a stopped deck is no pause); (its second check, M-a and L-a: the class) a ramp on a stopped deck is stale, whatever stopped it (the track's end, a CUE preview's end, a coast's end read after a back cue or CALL, the app's USB stop): PLAY drops it and starts the deck */
  if(d->clk.playing){
    if(d->slip&&d->vinyl){ d->slipping=1; d->slip_paused=1; }                         /* SLIP PAUSE: the sound stops (with the vinyl brake, if set), the shadow keeps running.
                                                                                    * In VINYL mode only (Addendum 76 §2, Sander's choice, DECISIONS Q116: as Pioneer's players do, the
                                                                                    * CDJ-2000NXS2's manual p.27 starting slip pause with "Set the jog mode to VINYL."): in CDJ mode it is a
                                                                                    * plain pause, and a slip already running (a loop, REV) holds its shadow until PLAY (mdj_deck_render_raw) */
    if(d->vinyl&&d->brake_frames>0&&!d->touched){ d->ramp_q16=65536; d->ramp_dir=-1; }  /* vinyl brake: the rate ramps to 0, then the deck is paused */
    else { if(!d->vinyl&&mdj_deck_on_stretch(d)) mdj_stretch_land(d); d->clk.playing=0; }   /* (test player 6g) CDJ mode: cut where the listener is, P (with
                                                                                    * keylock the clock back to the frame heard, the stretcher emptied) */
    d->stut=1; d->stut_cue=0; d->stut_run=0; d->stut_acc=0; d->stut_gap=MDJ_STUT_GAP; d->stut_zero=0;   /* paused, the CDJ's way: in CDJ mode the zero, then the loop (VINYL: silent) */
  } else {
    int called=d->stut_cue&&d->call_cue==d->cue&&mdj_pos(d)==d->cue;                   /* (test player 6h) standing on the point a CALL set: no VINYL start ramp (CALL.md §6) */
    if(d->pj_land&&mdj_pj_on(d)) d->clk.pos=d->pj_target;                              /* PLAY right after a SEARCH step plays from the step, the scrub there or not (Addendum 76 §4) */
    if(mdj_stut_sounds(d)) d->stut_zero=MDJ_STUT_PLAYZ;                                /* (test player 6g) the loop cut, a few frames of zero, play from P */
    d->stut=0; d->stut_cue=0; d->stut_gap=0;
    d->pj_land=0; d->clk.playing=1;
    if(d->slip&&!d->slipping&&(d->reverse||(d->loop_active&&d->loop_out!=MDJ_NOCUE))){ d->slipping=1; d->slip_pos=d->clk.pos; d->slip_at_play=1; }   /* a loop or REV set on a plain
                                                                                    * pause slips from this PLAY on (Addendum 76 §3, Sander's choice, DECISIONS Q121): the background runs
                                                                                    * from where the deck stood, so leaving the loop or REV lands where the track would have been. Nothing
                                                                                    * ran while it was paused (Addendum 75 §7: mdj_slip_runs) */
    if(d->vinyl&&d->start_frames>0&&!called){ d->ramp_q16=0; d->ramp_dir=+1; }         /* vinyl start: 0 -> nominal */
  }
}
static inline void mdj_cue_press(mdj_deck_t*d){
  int pz=!d->vinyl&&d->stut&&!d->clk.playing;     /* (6g's fix round, DECISIONS Q248; MORE.md §3) paused, CDJ mode: the CDJ's cue state decides, as its program does */
  mdj_stut_cue(d);                                 /* (test player 6g) standing on the cue point: the stutter, or the sound, ended by the CDJ's fade */
  if(!d->clk.playing){ if(d->coast) mdj_plat_quit(d,0);   /* paused: set cue (snapped), then stutter-play while held; (A62, A61's final check's L-3) a coast a stop left quits first, as in PLAY */
    if(mdj_pj_on(d)) d->clk.pos=d->pj_target;     /* the frame search (Addendum 75): the cue goes where the counts put the playhead, the scrub there or not */
    uint32_t p=mdj_pos(d); if(pz||d->vinyl||p!=d->cue) d->cue=mdj_snap(d,p); mdj_deck_seek(d,d->cue);   /* (CDJ mode on its cue point: the cue as it is, the
                                                                                    * CDJ's cue state sets nothing; VINYL mode as before) */
    if(!pz){ d->cue_held=1; d->clk.playing=1; }   /* (slip does not apply to a paused deck). CDJ mode paused: the cue set at P and the deck stands there,
                                                    * silent after the fade, held or not (the CDJ: no preview on that press); the next press, on the cue
                                                    * point, previews while held */
  } else {                                         /* playing: back-cue (cancels an active loop, like a CDJ) — but a loop whose in-point is the cue point stays
                                                    * armed, PLAY loops again (test player 6h: a called stored loop, DECISIONS Q251, CALL.md §4; the CDJ's LOOP IN
                                                    * sets the cue there too, and its back cue kept that loop, LOOP.md §4) */
    int keep=d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_in==d->cue;
    mdj_deck_seek(d,d->cue); d->clk.playing=0; d->ramp_dir=0; d->ramp_q16=65536; if(d->coast) mdj_plat_quit(d,0); d->loop_active=keep; if(keep) d->loop_pend=MDJ_NOCUE;   /* (A61's fresh check, M1; A60 too) a VINYL start or brake under way ends here, as CALL ends it: it ran on, the deck stopped, and swallowed the next PLAY; (its third check, L-4) a coast ends with the deck, mdj_plat_quit(d,0) as the render does: a read before the render no longer starts VINYL's start, a PLAY before it is no PAUSE */
  }
}
static inline void mdj_cue_release(mdj_deck_t*d){
  if(d->cue_held){ d->cue_held=0; mdj_stut_cue(d); mdj_deck_seek(d,d->cue); d->clk.playing=0; d->ramp_dir=0; d->ramp_q16=65536; if(d->coast) mdj_plat_quit(d,0); }   /* (the preview's end: back on the cue point, as a back cue; A61's second check, M-a: a start a let-go began during it ends here too; its third check, L-4: a coast too) */
}
static inline void mdj_hot_press(mdj_deck_t*d,int n,int shift){
  if(n<0||n>=MDJ_HOTCUES) return;
  if(shift){ if(d->hot[n]!=MDJ_NOCUE) d->cue_gen++; d->hot[n]=MDJ_NOCUE; d->hot_out[n]=MDJ_NOCUE; d->hot_has_rgb[n]=0; return; }
  if(d->hot[n]==MDJ_NOCUE){                         /* empty pad: store. During an active loop the LOOP is stored (hot loop), like a CDJ */
    if(d->loop_active&&d->loop_out!=MDJ_NOCUE){ d->hot[n]=d->loop_in; d->hot_out[n]=d->loop_out; d->hot_rgb[n][0]=0xff; d->hot_rgb[n][1]=0x8c; d->hot_rgb[n][2]=0x00; }
    else { d->hot[n]=mdj_snap(d,mdj_pos(d)); d->hot_out[n]=MDJ_NOCUE; d->hot_rgb[n][0]=0x1a; d->hot_rgb[n][1]=0xff; d->hot_rgb[n][2]=0x00; }
    d->hot_has_rgb[n]=1; d->cue_gen++; return; }
  if(d->coast&&!d->clk.playing) mdj_plat_quit(d,0); int runs=mdj_slip_runs(d); mdj_deck_seek(d,d->hot[n]); d->clk.playing=1;   /* (A62, A61's final check's L-3: a coast a stop left quits first, as in PLAY; the hot cue followed it) */
  if(d->hot_out[n]!=MDJ_NOCUE){ d->loop_in=d->hot[n]; d->loop_out=d->hot_out[n]; d->loop_active=1; }   /* hot loop */
  else d->loop_active=0;                                                                   /* a plain hot cue exits an active loop */
  if(d->slip&&runs) d->slipping=1;                                                         /* slip hot cue: momentary while held (from a plain pause: plays on, as with SLIP off) */
}
static inline void mdj_hot_release(mdj_deck_t*d,int n){ (void)n; if(d->slip&&d->slipping&&!d->loop_active){ if(d->slip_paused) d->clk.playing=0; else mdj_slip_exit(d); } }   /* in SLIP PAUSE: back to silence, the shadow runs on */
/* load the rekordbox cue list (mdj_cues.h) into the deck: hot cues A..H (+loops, colours) and
 * the memory cue list used by CUE/LOOP CALL */
static inline uint32_t mdj_ms2f(const mdj_deck_t*d,uint32_t ms){ uint64_t f=((uint64_t)ms*d->rate)/1000; return f<1?1:(uint32_t)f; }
static inline void mdj_deck_load_cues(mdj_deck_t*d,const mdj_cues_t*C){
  d->mem_n=0;
  for(int i=0;i<C->n;i++){ const mdj_cue_t*c=&C->c[i];
    if(c->hot>=1&&c->hot<=MDJ_HOTCUES){ int n=c->hot-1; d->hot[n]=mdj_ms2f(d,c->time_ms);
      d->hot_out[n]=(c->type==2&&c->loop_ms>c->time_ms)?mdj_ms2f(d,c->loop_ms):MDJ_NOCUE;
      mdj_cue_rgb(c,&d->hot_rgb[n][0],&d->hot_rgb[n][1],&d->hot_rgb[n][2]); d->hot_has_rgb[n]=1; }
    else if(d->mem_n<MDJ_MEMCUES){ uint32_t in=mdj_ms2f(d,c->time_ms), out=(c->type==2&&c->loop_ms>c->time_ms)?mdj_ms2f(d,c->loop_ms):MDJ_NOCUE;
      int k=d->mem_n; while(k>0&&d->mem_in[k-1]>in){ d->mem_in[k]=d->mem_in[k-1]; d->mem_out[k]=d->mem_out[k-1]; d->mem_active[k]=d->mem_active[k-1]; memcpy(d->mem_name[k],d->mem_name[k-1],sizeof d->mem_name[k]); k--; }
      d->mem_in[k]=in; d->mem_out[k]=out; d->mem_active[k]=(uint8_t)(out!=MDJ_NOCUE&&mdj_cue_active(c)); snprintf(d->mem_name[k],sizeof d->mem_name[k],"%s",c->comment); d->mem_n++; }
  }
}
/* a cue time (ms) the deck can hold: the deck stores cue positions as uint32 frames (mdj_ms2f), so a time past about 2^32 frames
 * (~27 h at 44.1 kHz) wraps or lands on MDJ_NOCUE, and the export would write it back at the wrong time with rekordbox's metadata
 * gone (Addendum 58 review finding stick-8). 1 = the time survives mdj_f2ms(mdj_ms2f(t))==t and is not MDJ_NOCUE. Checked at the
 * 44.1 kHz of Sander's exports (mdj_deck_cues_lost has no deck/rate; only a corrupt or crafted file holds such a time). */
static inline int mdj_cue_ms_holds(uint32_t ms){
  uint64_t f64=((uint64_t)ms*44100u)/1000u; uint32_t f=f64<1?1:(uint32_t)f64;           /* mdj_ms2f at 44100 */
  if(f==MDJ_NOCUE) return 0;
  return (uint32_t)(((uint64_t)f*1000u+44100u/2)/44100u)==ms;                           /* == mdj_f2ms(mdj_ms2f(ms)) */
}
/* the entries of a loaded cue list that a write-back would delete or change on the stick, because the export rebuilds the list
 * from the deck: what the reader did not keep (C->lost) or would not give back as it is (C->odd), memory points past
 * MDJ_MEMCUES, hot cues past H, a hot letter listed twice, a loop that ends where or before it starts (the deck holds it as a
 * plain cue), a type other than cue (1) and loop (2) (both written back as something else: Addendum 58 review finding F12), and
 * a time or loop end the deck's 32-bit frame cannot hold (mdj_cue_ms_holds: stick-8). The player writes no such track back
 * (Addendum 58: 40 memory cues came back as 32). *odd, when given: the part that is not one of the player's limits — what a file
 * as rekordbox writes it does not hold (the toast says FILE DAMAGED, not LIST TOO BIG). */
static inline int mdj_deck_cues_lost(const mdj_cues_t*C,int*odd){
  int lim=C->lost, od=C->odd, mem=0; uint32_t hot_seen=0;
  for(int i=0;i<C->n;i++){ const mdj_cue_t*c=&C->c[i];
    if(c->hot>MDJ_HOTCUES||(!c->hot&&++mem>MDJ_MEMCUES)){ lim++; continue; }            /* past what the deck holds: dropped */
    if((c->type!=1&&c->type!=2)||(c->type==2&&c->loop_ms<=c->time_ms)) od++;           /* held, but written back as something else */
    else if(!mdj_cue_ms_holds(c->time_ms)||(c->type==2&&!mdj_cue_ms_holds(c->loop_ms))) od++;   /* a time the deck's frame cannot hold (stick-8) */
    else if(c->hot){ if(hot_seen>>c->hot&1) od++; else hot_seen|=1u<<c->hot; } }
  if(odd) *odd=od;
  return lim+od; }
/* MEMORY: store the current cue point (or the active loop) as a memory cue/loop; DELETE removes the
 * memory point at/nearest the current position (within a beat). Lists stay sorted. Returns index or -1.
 * A point that is already there (the same in and out) changes nothing, and a memory loop from the same in point takes the new
 * length; a cue and a loop at one position are two points (as the reader keeps them): MEMORY there used to change the first
 * point at that frame, whatever it was, so a loop listed before a cue became a cue, and the write-back deleted the loop
 * (Addendum 58 review finding F12). */
static inline int mdj_mem_store(mdj_deck_t*d){
  uint32_t in,out; if(d->loop_active&&d->loop_out!=MDJ_NOCUE){ in=d->loop_in; out=d->loop_out; } else { in=d->cue; out=MDJ_NOCUE; }
  for(int i=0;i<d->mem_n;i++) if(d->mem_in[i]==in&&d->mem_out[i]==out) return i;                                      /* already there */
  for(int i=0;i<d->mem_n;i++) if(d->mem_in[i]==in&&d->mem_out[i]!=MDJ_NOCUE&&out!=MDJ_NOCUE){ d->mem_out[i]=out; d->cue_gen++; return i; }   /* the loop's new length */
  if(d->mem_n>=MDJ_MEMCUES) return -1;
  int k=d->mem_n; while(k>0&&d->mem_in[k-1]>in){ d->mem_in[k]=d->mem_in[k-1]; d->mem_out[k]=d->mem_out[k-1]; d->mem_active[k]=d->mem_active[k-1]; memcpy(d->mem_name[k],d->mem_name[k-1],sizeof d->mem_name[k]); k--; }
  d->mem_in[k]=in; d->mem_out[k]=out; d->mem_active[k]=0; d->mem_name[k][0]=0; d->mem_n++; d->cue_gen++; return k;
}
static inline int mdj_mem_delete(mdj_deck_t*d){
  if(!d->mem_n) return -1; uint32_t pos=mdj_pos(d); uint32_t tol=mdj_beatlen_at(d,pos); int best=-1; uint32_t bd=tol;
  for(int i=0;i<d->mem_n;i++){ uint32_t dd=d->mem_in[i]>pos?d->mem_in[i]-pos:pos-d->mem_in[i]; if(dd<=bd){ bd=dd; best=i; } }
  if(best<0) return -1; for(int i=best;i+1<d->mem_n;i++){ d->mem_in[i]=d->mem_in[i+1]; d->mem_out[i]=d->mem_out[i+1]; d->mem_active[i]=d->mem_active[i+1]; memcpy(d->mem_name[i],d->mem_name[i+1],sizeof d->mem_name[i]); } d->mem_n--; d->cue_gen++; return best;
}
/* loop length as a beat fraction for the PCO2 numerator/denominator: whole beats n/1, or 1/2 1/4 1/8;
 * anything else (free loop) is 0/0 like rekordbox writes for unquantized loops */
static inline void mdj_loop_fraction(uint32_t len,uint32_t bl,uint16_t*num,uint16_t*den){
  *num=0; *den=0; if(!bl||!len) return; uint32_t tol=bl/32;
  for(uint32_t n=1;n<=64;n++){ uint64_t t=(uint64_t)bl*n; uint64_t dd=t>len?t-len:len-t; if(dd<=tol){ *num=(uint16_t)n; *den=1; return; } }
  for(uint32_t q=2;q<=8;q*=2){ uint32_t t=bl/q; uint32_t dd=t>len?t-len:len-t; if(dd<=tol/q+1){ *num=1; *den=(uint16_t)q; return; } }
}
static inline uint32_t mdj_f2ms(const mdj_deck_t*d,uint32_t f){ return (uint32_t)(((uint64_t)f*1000+d->rate/2)/d->rate); }
/* the cue entry in `orig` (the list loaded from the stick) that this deck point came from, if unchanged: the same letter (or a
 * memory point), the same type, the time and loop end within 1 ms (the deck holds frames). An exact match first, and each entry
 * of orig pairs with one point only (`taken`, one bit per entry: MDJ_CUES_MAX is 64) — two memory cues at one position came back
 * as two copies of the first, its comment and colour on both (Addendum 58 review finding F12). */
static inline const mdj_cue_t* mdj_cue_orig(const mdj_cues_t*orig,uint8_t hot,int type,uint32_t t_ms,uint32_t l_ms,uint64_t*taken){
  if(!orig) return 0;
  for(uint32_t tol=0;tol<=1;tol++)
    for(int i=0;i<orig->n;i++){ const mdj_cue_t*c=&orig->c[i]; if((*taken>>i&1)||c->hot!=hot||c->type!=type) continue;
      uint32_t dt=c->time_ms>t_ms?c->time_ms-t_ms:t_ms-c->time_ms; if(dt>tol) continue;
      if(type==2){ uint32_t dl=c->loop_ms>l_ms?c->loop_ms-l_ms:l_ms-c->loop_ms; if(dl>tol) continue; }
      *taken|=1ull<<i; return c; }
  return 0;
}
/* export the deck's cue state for writing back to the stick: hot cues A..H + memory cues/loops.
 * Entries that are unchanged from `orig` (the list the track was loaded with) are copied through
 * whole, so rekordbox colours, palette codes and comments survive a round trip; new points get
 * rekordbox's defaults (hot cue green 0x16, loop orange 0x24, memory points uncoloured). */
static inline void mdj_deck_export_cues(const mdj_deck_t*d,const mdj_cues_t*orig,mdj_cues_t*C){
  memset(C,0,sizeof *C); uint64_t taken=0; int src[MDJ_CUES_MAX];                        /* each emitted entry's index in `orig`, -1 = new */
  for(int i=0;i<MDJ_HOTCUES&&C->n<MDJ_CUES_MAX;i++) if(d->hot[i]!=MDJ_NOCUE){
    int type=d->hot_out[i]!=MDJ_NOCUE?2:1; uint32_t t=mdj_f2ms(d,d->hot[i]), l=type==2?mdj_f2ms(d,d->hot_out[i]):0;
    const mdj_cue_t*o=mdj_cue_orig(orig,(uint8_t)(i+1),type,t,l,&taken); src[C->n]=o?(int)(o-orig->c):-1; mdj_cue_t*c=&C->c[C->n++];
    if(o){ *c=*o; continue; }
    c->hot=(uint8_t)(i+1); c->type=(uint8_t)type; c->time_ms=t; c->loop_ms=l;
    c->has_rgb=1; if(d->hot_has_rgb[i]){ c->r=d->hot_rgb[i][0]; c->g=d->hot_rgb[i][1]; c->b=d->hot_rgb[i][2]; }
    else if(type==2){ c->r=0xff; c->g=0x8c; c->b=0x00; } else { c->r=0x1a; c->g=0xff; c->b=0x00; }
    c->color_code=(c->r==0x1a&&c->g==0xff&&c->b==0x00)?MDJ_CCODE_HOT:(c->r==0xff&&c->g==0x8c&&c->b==0x00)?MDJ_CCODE_LOOP:0;
    if(type==2) mdj_loop_fraction(d->hot_out[i]-d->hot[i],mdj_beatlen_at((mdj_deck_t*)d,d->hot[i]),&c->loop_beats,&c->loop_den); }
  for(int i=0;i<d->mem_n&&C->n<MDJ_CUES_MAX;i++){
    int type=d->mem_out[i]!=MDJ_NOCUE?2:1; uint32_t t=mdj_f2ms(d,d->mem_in[i]), l=type==2?mdj_f2ms(d,d->mem_out[i]):0;
    const mdj_cue_t*o=mdj_cue_orig(orig,0,type,t,l,&taken); src[C->n]=o?(int)(o-orig->c):-1; mdj_cue_t*c=&C->c[C->n++];
    if(o){ *c=*o; continue; }
    c->hot=0; c->type=(uint8_t)type; c->time_ms=t; c->loop_ms=l;
    if(type==2) mdj_loop_fraction(d->mem_out[i]-d->mem_in[i],mdj_beatlen_at((mdj_deck_t*)d,d->mem_in[i]),&c->loop_beats,&c->loop_den); }
  /* within each group — hot cues, then memory points, the two the writer emits as separate tags (mdj_anlz_write.h) — unchanged
   * entries go back in the order they were loaded (the file's order), new ones after them: a write-back then changes only what was
   * edited (stick-7). Before Addendum 58 the hot cues were exported A..H and memory by time, so a write-back of a track whose file
   * lists its hot cues out of letter order (track B, the test export's row 522: B before A) swapped them in both files, breaking §1.2's 'every byte comes
   * back where it was'. A selection sort by key: the group (hot before memory) times a base above every within-group key, plus the
   * within-group key — an unchanged entry's orig index, or a new one's orig->n + its emit position (all distinct, so the order is
   * total; the two groups stay apart, as the written tags keep them, and a reload comes back in this same order). */
  int on=orig?orig->n:0; long key[MDJ_CUES_MAX], base=(long)on+C->n+1;
  for(int a=0;a<C->n;a++) key[a]=(C->c[a].hot?0:1)*base+(src[a]>=0?src[a]:(long)on+a);   /* keyed once (emit position a): the key travels with the entry when swapped */
  for(int a=0;a<C->n;a++){ int best=a;
    for(int b=a+1;b<C->n;b++) if(key[b]<key[best]) best=b;
    if(best!=a){ long tk=key[a]; key[a]=key[best]; key[best]=tk; mdj_cue_t tc=C->c[a]; C->c[a]=C->c[best]; C->c[best]=tc; } }
}
/* CUE/LOOP CALL: dir<0 = previous memory cue (more than 50 ms before the current position: standing on one, the one before), dir>0 = next;
 * none that way: nothing. Since test player 6h as the CDJ-2000NXS2 (DECISIONS Q251; work/cdj_pause/CALL.md, outside the tree; before, the deck
 * jumped there and went on doing what it did, the cue point unchanged): playing, paused (the stutter) or standing on a cue point, the deck
 * stands SILENT on the called point, a hard cut (no fade, no VINYL brake), and the point is the cue point (the old one gone: a back cue
 * returns there): the CDJ's "standing on a cue" (stut_cue: in CDJ mode the jog ignored, a SEARCH tap starts the stutter; CUE previews while
 * held). A stored loop stands on its in-point with the loop armed: PLAY loops at once, a back cue returns there with the loop still armed
 * (mdj_cue_press), CUE held previews it looping. While a loop plays the two buttons are LOOP 1/2X and 2X instead (the manual, p.24; CALL.md
 * §4). PLAY from the called point starts without VINYL's start ramp (call_cue; CALL.md §6). Returns the point's index, -1 none, -2 the loop
 * halved or doubled */
static inline void mdj_loop_halve(mdj_deck_t*d); static inline void mdj_loop_double(mdj_deck_t*d);   /* below */
static inline int mdj_mem_call(mdj_deck_t*d,int dir){
  if(d->clk.playing&&d->ramp_dir>=0&&!d->cue_held&&d->loop_active&&d->loop_out!=MDJ_NOCUE){ if(dir<0) mdj_loop_halve(d); else mdj_loop_double(d); return -2; }   /* (not
                                                                                    * during PAUSE's VINYL brake, which plays on to its stop: 6h's check, L2) */
  if(!d->mem_n) return -1; uint32_t pos=mdj_pos(d); int k=-1;
  if(dir>0){ for(int i=0;i<d->mem_n;i++) if(d->mem_in[i]>pos+d->rate/20){ k=i; break; } }
  else     { for(int i=d->mem_n-1;i>=0;i--) if(d->mem_in[i]+d->rate/20<pos){ k=i; break; } }
  if(k<0) return -1;
  mdj_deck_seek(d,d->mem_in[k]); d->cue=d->call_cue=d->mem_in[k];                    /* (a relocation: the stretcher's look-ahead and the dip's state go) */
  d->clk.playing=0; d->cue_held=0; d->ramp_dir=0; d->ramp_q16=65536; d->pj=0; d->pj_land=0; d->search_step=0; if(d->coast) mdj_plat_quit(d,0);   /* (A61's third check, L-4: a coast ends with the deck, as the render ends it, l.1071) */
  d->stut=0; d->stut_cue=1; d->stut_gap=0; d->stut_acc=0; d->stut_fade=0; d->stut_zero=0;   /* standing on its cue point, silent: no fade, no PLAY zero, no stutter */
  if(d->slip){ d->slipping=0; d->slip_paused=0; d->slip_pos=d->clk.pos; }             /* (SLIP: the deck stands; nothing runs on behind it, and PLAY starts from the point:
                                                                                    * a called loop slips from that PLAY on, Q121) */
  d->loop_pend=MDJ_NOCUE;
  if(d->mem_out[k]!=MDJ_NOCUE){ d->loop_in=d->mem_in[k]; d->loop_out=d->mem_out[k]; d->loop_active=1; } else d->loop_active=0;
  return k;
}

/* beat countdown (CDJ-3000): bars and beats from the playhead to the next memory cue/loop ahead; 0 = none ahead.
 * Beats to the nearest at the grid's local beat length; bars.beats as the screen shows it ("12.3" = 12 bars + 3 beats). */
static inline int mdj_mem_countdown(mdj_deck_t*d,uint32_t*bars,uint32_t*beats){
  uint32_t pos=mdj_pos(d); int k=-1; for(int i=0;i<d->mem_n;i++) if(d->mem_in[i]>pos){ k=i; break; }
  if(k<0) return 0; uint32_t bl=mdj_beatlen_at(d,pos); if(!bl) return 0; uint32_t b=(d->mem_in[k]-pos+bl/2)/bl; *bars=b/4; *beats=b%4; return 1;   /* to the nearest beat */
}
/* ACTIVE LOOP (Addendum 53): a memory loop rekordbox flagged active is engaged when the playhead crosses its in-point while playing
 * forward, free (no loop running, no hand on the platter). Called after every render with where it started; a seek between
 * renders (jump_gen moved) is a relocation, not a crossing, and playing on past the in-point after LOOP EXIT does not re-arm it —
 * the playhead must come back to before the loop and cross again, as on a CDJ. */
static inline int mdj_active_loop_check(mdj_deck_t*d,uint32_t p_before){
  uint32_t p_after=mdj_pos(d); int hit=-1;
  if(d->al_jump_gen==d->jump_gen&&!d->loop_active&&d->clk.playing&&d->clk.rate_q32>0&&!mdj_deck_held(d)&&!d->reverse&&p_after>p_before)
    for(int i=0;i<d->mem_n;i++) if(d->mem_active[i]&&d->mem_out[i]!=MDJ_NOCUE&&d->mem_out[i]>d->mem_in[i]&&d->mem_in[i]>p_before&&d->mem_in[i]<=p_after){ hit=i; break; }
  if(hit>=0){ d->loop_in=d->mem_in[hit]; d->loop_out=d->mem_out[hit]; d->loop_active=1; if(d->slip) d->slipping=1; }
  d->al_last_pos=p_after; d->al_jump_gen=d->jump_gen; return hit;
}

/* ---- the CDJ's loop-repeat dip (test player 6h; DECISIONS Q252; work/cdj_pause/LOOP.md, outside the tree; its rule table) ----
 * Every repeat of a loop long enough (MDJ_DIP_MIN) dips for 2 ms: its last N frames of the track scaled by S(j/N), j the frames before its
 * last frame, which is an exact zero, and the next pass's first N - 1 frames by S((i + 1)/N), N = 1 ms of the track (MDJ_DIP_N); each pass
 * exactly out - in long. Applied to the frames the clock renders, by their source position (mdj_deck_render_raw: before the stretcher, so it
 * scales with the tempo and MASTER TEMPO's stretcher smears it, as the CDJ's). No dip at LOOP IN, EXIT, PLAY from the in-point, RELOOP from
 * outside the loop (a hard jump), a relocation; REV keeps the hard join (not measured on the CDJ); the pause's stutter keeps its hard seams
 * (Q241: another mechanism). The CDJ's jumps (LOOP.md §4): the first repeat after LOOP OUT with the playhead already past the end, a halving
 * whose end lies behind it or near, and SLIP's return from a loop: the last frame rendered held and faded (mdj_dip_jump; a halving's after its
 * pre-fade, mdj_dip_shrunk), zeros, the fade-in.
 * S(x) = 3x^2 - 2x^3 (smoothstep: the CUE fade's curve) at x = num/den, num 32.32, den a count up to 255 (N is 192 at 192 kHz), in Q15: 0 at or
 * below 0, 32768 at or above 1. Integers (the ARM926 has no FPU and no divider): x in Q24 by den's reciprocal (rcp = 0xffffffff / den: a
 * division a call of mdj_dip_apply and a render's part of a jump's hold, not a frame: a software division costs the ARM926 about 340
 * instructions; 6h's check's note: the hold divided a frame before), x^2 (3 - 2x) in Q24, rounded to Q15 (within half a step of S) */
static inline int32_t mdj_dip_sr(int64_t num,int den,uint32_t rcp){
  if(num<=0) return 0; if(num>=((int64_t)den<<32)) return 32768;
  uint32_t t=(uint32_t)((((uint64_t)num>>8)*rcp)>>32); uint64_t t2=((uint64_t)t*t)>>24;
  return (int32_t)((((t2*((3ull<<24)-2ull*t))>>24)+256)>>9); }
static inline int32_t mdj_dip_s(int64_t num,int den){ if(den<1) den=1; if(den>255) den=255; return mdj_dip_sr(num,den,0xffffffffu/(uint32_t)den); }
/* the loop the dip belongs to: active, at least MDJ_DIP_MIN frames of a 44.1 kHz track long (in track time: 92.9 ms), not REV */
static inline int mdj_dip_loop(const mdj_deck_t*d){
  return d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in&&!d->reverse&&(uint64_t)(d->loop_out-d->loop_in)*44100u>=(uint64_t)MDJ_DIP_MIN*(d->rate?d->rate:44100u); }
/* a jump with the CDJ's dip: the last frame the clock rendered (raw_last) held and faded over hlen - 1 output frames by 1 - S((k + 1)/hlen), then
 * `zeros` frames of zero, then the track from where the clock stands with the fade-in (mdj_deck_render_raw); adv: the clock runs on meanwhile */
static inline void mdj_dip_jump(mdj_deck_t*d,int hlen,int zeros,int adv){
  d->dip_v[0]=d->raw_last[0]; d->dip_v[1]=d->raw_last[1]; d->dip_hlen=(uint8_t)hlen; d->dip_hold=(uint8_t)(hlen-1); d->dip_zero=(uint8_t)zeros; d->dip_adv=(uint8_t)adv;
  d->dip_pre=0; d->dip_in=0; d->dip_first=0; d->dip_gen=d->jump_gen; }
/* a running loop made shorter with its end now at or behind the playhead, or less than N frames ahead of it (LOOP.md: "behind or near"; 6h's check,
 * L8: before, a new end a few frames ahead began the fade-out mid-curve) (LOOP 1/2X, a smaller BEAT LOOP size; old_out its end before), the deck
 * playing it forwards: the CDJ's jump — the track playing on with the regular fade-out's curve for MDJ_DIP_PRE frames (6h's check, L3: LOOP.md's
 * data), then the last of them held and faded over 88 output frames, 10 zeros, the loop from in + 69 frames of the track's 44 (1.6 ms) with the
 * fade-in (LOOP.md §4: medium certainty, the trigger inferred; the CDJ also jumped at every halving to 1,439 frames or less and at the first
 * doublings from its shortest loop: not copied). Before 6h the render wrapped it to in + (the playhead - the new end): the place in the beat kept.
 * DECISIONS Q257 (the CDJ with a beat grid not measured: Q255, work/cdj_pause/GRID.md): with QUANTIZE on and a beat grid the jump sounds the same but
 * lands in phase — where that wrap had the track when the fade-in begins (the playhead on through the pre-fade, the hold and the zeros, wrapped into
 * the loop: mdj_deck_render_raw); without (QUANTIZE off, no grid) on in + 69, the CDJ's measured */
static inline void mdj_dip_shrunk(mdj_deck_t*d,uint32_t old_out){
  if(!d->loop_active||d->loop_out==MDJ_NOCUE||d->reverse||!d->clk.playing||mdj_deck_held(d)||d->loop_pend==d->loop_in) return;
  int N=MDJ_DIP_N(d->rate?d->rate:44100u); if(N<1) N=1;
  int64_t in_fx=(int64_t)d->loop_in<<32, out_fx=(int64_t)d->loop_out<<32, len=out_fx-in_fx;
  if(len<=0||d->loop_out>=old_out||d->clk.pos<=out_fx-((int64_t)N<<32)||d->clk.pos>=((int64_t)old_out<<32)) return;   /* (N or more ahead: the regular fade-out's
                                                                                    * whole curve still to come; the loop not shorter: nothing) */
  int64_t land=in_fx+((((int64_t)69*N)<<32)/44); if(land>=out_fx) land=in_fx+(land-in_fx)%len;
  mdj_dip_jump(d,88,10,0); d->dip_pre=MDJ_DIP_PRE; d->dip_land=d->quantize&&d->grid.n?MDJ_DIP_PHASE:land; d->dip_oz=(uint64_t)(old_out-d->loop_in)*44100u>=(uint64_t)MDJ_DIP_MIN*(d->rate?d->rate:44100u)?((int64_t)old_out<<32)-((int64_t)1<<32):0; }   /* (the clock plays on through the pre-fade, then goes
                                                                                    * to the landing: mdj_deck_render_raw; A61, L-B: the old loop's end dip, if it dipped, runs on into the pre-fade) */
/* the dip on k frames the clock rendered from source position p at the rate r (32.32, r > 0): the loop's fade-out to its last frame z (zfx;
 * INT64_MIN: no loop to wrap), the frames between z and the out-point rising to the next pass's first, and the fade-in from dip_land */
__attribute__((noinline,unused)) static void mdj_dip_apply(mdj_deck_t*d,int16_t*o,uint32_t k,int64_t p,int64_t r,int64_t zfx){
  int N=MDJ_DIP_N(d->rate?d->rate:44100u); if(N<1) N=1; if(N>255) N=255;
  int64_t one=(int64_t)1<<32, nfx=(int64_t)N<<32, e=p+(int64_t)(k-1)*r, ie=d->dip_land+nfx-one;   /* e: the last frame's position; ie: the fade-in's end */
  int oz=zfx!=INT64_MIN&&e>zfx-nfx, iz=d->dip_in&&p<ie; uint32_t rcp=0xffffffffu/(uint32_t)N, i0=0, i1=k;
  if(oz&&!iz){ int64_t s0=zfx-nfx-p; if(s0>=0){ uint64_t q=(uint64_t)s0/(uint64_t)r+1; i0=q>k?k:(uint32_t)q; } }   /* (only the frames in a zone: the chunk of the stretcher's
                                                                                    * input can be thousands of frames) */
  else if(iz&&!oz){ int64_t s1=ie-p; uint64_t q=s1<=0?0:((uint64_t)s1+(uint64_t)r-1)/(uint64_t)r; if(q<k) i1=(uint32_t)q; }
  if(oz||iz) for(uint32_t i=i0;i<i1;i++){ int64_t q=p+(int64_t)i*r; int32_t g=32768;
    if(oz){ int64_t x=zfx-q; if(x<0) x=-x; if(x<nfx) g=mdj_dip_sr(x,N,rcp); }
    if(iz&&q>=d->dip_land&&q<ie) g=(int32_t)(((int64_t)g*mdj_dip_sr(q-d->dip_land+one,N,rcp))>>15);
    if(g<32768){ o[i*2]=(int16_t)((o[i*2]*g)>>15); o[i*2+1]=(int16_t)((o[i*2+1]*g)>>15); } }
  if(d->dip_in&&e>=ie) d->dip_in=0; }

/* ---- loops ---- */
/* the loop just set has its in-point ahead of the playhead (QUANTIZE put it on the next beat), the deck going forward: it waits for the
 * playhead, which plays into it (Addendum 75, the DJ review's TRANSPORT-3 and M2; the render's loop rule) */
static inline void mdj_loop_arm(mdj_deck_t*d,uint32_t pos,uint32_t bl){
  if(d->loop_in!=MDJ_NOCUE&&d->loop_in>pos&&!d->reverse){ d->loop_pend=d->loop_in; d->loop_pend_max=bl?bl:1; } else d->loop_pend=MDJ_NOCUE; }
static inline void mdj_loop_in(mdj_deck_t*d){ d->loop_in=mdj_snap(d,mdj_pos(d)); d->loop_out=MDJ_NOCUE; d->loop_active=0; d->loop_pend=MDJ_NOCUE; }
static inline void mdj_loop_out(mdj_deck_t*d){
  if(d->loop_in==MDJ_NOCUE) return;
  uint32_t pos=mdj_pos(d), bl=mdj_beatlen_at(d,d->loop_in), o=mdj_snap(d,pos); if(o<=d->loop_in) o=d->loop_in+bl;
  d->loop_out=o; d->loop_active=1; mdj_loop_arm(d,pos,bl); if(d->slip&&mdj_slip_runs(d)){ d->slipping=1; }
  d->dip_first=d->clk.pos>=((int64_t)o<<32); d->dip_gen=d->jump_gen;   /* (test player 6h) the end at or behind the playhead: the first repeat is the CDJ's jump (mdj_deck_render_raw) */
}
static inline void mdj_auto_loop(mdj_deck_t*d,int beats){        /* beats: 1,2,4,8... (or 1/2,1/4 via negative: -2 = 1/2 beat) */
  uint32_t pos=mdj_pos(d), in=mdj_snap(d,pos); uint32_t bl=mdj_beatlen_at(d,in);
  uint32_t len= beats>0 ? bl*(uint32_t)beats : bl/(uint32_t)(-beats);
  if(len<64) len=64;
  d->loop_in=in; d->loop_out=in+len; d->loop_active=1; mdj_loop_arm(d,pos,bl); if(d->slip&&mdj_slip_runs(d)) d->slipping=1;
  d->dip_first=d->clk.pos>=((int64_t)(in+len)<<32); d->dip_gen=d->jump_gen;   /* (6h: a loop QUANTIZE put behind the playhead, as LOOP OUT's) */
}
static inline void mdj_loop_exit(mdj_deck_t*d){ int sl=d->loop_active&&d->slip&&d->slipping&&!d->slip_paused&&d->clk.playing&&!d->reverse&&!mdj_deck_held(d);
  d->loop_active=0; d->loop_pend=MDJ_NOCUE; d->dip_first=0; if(d->slip_paused) d->clk.playing=0; else mdj_slip_exit(d);   /* slip loop: exit lands on the shadow; in SLIP PAUSE (a hot loop pressed meanwhile) back to the silence, PLAY ends the pause (review finding 4) */
  if(sl) mdj_dip_jump(d,44,2,1); }                                 /* (test player 6h) SLIP's return from a loop with the CDJ's dip: 43 frames down, 2 zeros, the
                                                                    * fade-in, the clock running on meanwhile (where the track would have been; LOOP.md §4: one sighting) */
/* RELOOP/EXIT when not looping: jump back to the stored loop and loop it (CDJ "reloop") */
static inline int mdj_reloop(mdj_deck_t*d){ if(d->loop_active){ mdj_loop_exit(d); return 0; } if(d->loop_out==MDJ_NOCUE||d->loop_in>=d->loop_out) return -1;
  mdj_deck_seek(d,d->loop_in); d->loop_active=1; if(d->slip&&mdj_slip_runs(d)) d->slipping=1; return 1; }
static inline void mdj_loop_halve(mdj_deck_t*d){ if(d->loop_out!=MDJ_NOCUE){ uint32_t len=(d->loop_out-d->loop_in)/2, o=d->loop_out; if(len>=64){ d->loop_out=d->loop_in+len; mdj_dip_shrunk(d,o); } } }
static inline void mdj_loop_double(mdj_deck_t*d){ if(d->loop_out!=MDJ_NOCUE){ d->loop_out=d->loop_in+(d->loop_out-d->loop_in)*2; } }

/* ---- slip ---- */
static inline void mdj_slip_set(mdj_deck_t*d,int on){
  d->slip=on; if(on){ d->slip_pos=d->clk.pos; d->slipping=0; } else d->slip_paused=0;   /* slip off during SLIP PAUSE: an ordinary paused deck, where it is */
}

/* ---- the CDJ's VINYL rule around the hand (test player 6c; DECISIONS Q177, Q178, W46; FINDINGS Addendum 80 §4; the CDJ-2000NXS2 measured on its own
 * firmware in the main tree's Addendum 70: work/cdj_backspin/REPORT.md's "The rule", its model cdjbackspin.py) ----
 * The platter's speed is the meter's (mdj_nudge.h's estimator on every read's count, the hand's too, on the reads' clock: the last 20 ms of counts,
 * the MDJ's 3840 a turn), in thousandths of a degree a second, signed; its whole percent of 33 1/3 rpm the CDJ's (mdj_nudge_pct: 11 degrees a
 * second is its 6) */
static inline int64_t mdj_plat_mdps(const mdj_deck_t*d){ return mdj_nudge_speed_mdps(&d->plat,d->plat.now,d->ticks_per_rev?d->ticks_per_rev:2048); }
/* ... as x nominal speed (200 degrees a second, 33 1/3 rpm), Q16, its size, at most 16x (65536 / 200000 = 1024 / 3125) */
static inline int32_t mdj_plat_q16(int64_t mdps){ int64_t a=mdps<0?-mdps:mdps; return a>3200000?16*65536:(int32_t)((uint32_t)a*1024u/3125u); }
/* the platter as the CDJ's decoder sees it: its speed now (*w), whether its counter moved in the meter's last whole fixed 60 ms block (the
 * decoder's sample: *moved), and the CDJ's whole percent of the speed */
__attribute__((noinline,unused)) static int32_t mdj_plat_look(const mdj_deck_t*d,int64_t*w,int*moved){
  *w=mdj_plat_mdps(d); *moved=mdj_nudge_change(&d->plat,d->plat.now)!=0; return mdj_nudge_pct(*w); }
/* the way the platter last turned: the newest count's sign (the CDJ panel's direction bit) */
static inline int mdj_plat_dir(const mdj_deck_t*d){ return d->plat.n?(d->plat.c[(d->plat.head-1)&(MDJ_NUDGE_HIST-1)]<0?-1:1):0; }
/* the start: forward from `from` (x nominal, Q16, a size) up to the tempo at the start's rate — a straight line in speed, the whole swing in
 * start_frames at any tempo, a part of it that share (the PLAY ramp's, ramp_q16, from that share); at once with no start time or VINYL SPEED
 * ADJUST on TOUCH (vsa_mode 1), or from the tempo or more */
__attribute__((noinline,unused)) static void mdj_vinyl_start(mdj_deck_t*d,int32_t from){
  d->jog_vel_q16=65536; d->ramp_dir=0; d->ramp_q16=65536;
  if(d->start_frames<=0||d->vsa_mode==1) return;
  int64_t f=(int64_t)from*65536/(d->clk.pitch_q16>1024?d->clk.pitch_q16:1024);
  if(f<65536){ d->ramp_q16=(int32_t)(f<0?0:f); d->ramp_dir=+1; } }
/* the platter no longer drives the track (a let-go not into a coast, a coast's end; `slip` 0: a coast on a deck no longer playing, a back cue, a
 * load): the stretcher afresh at the clock (the scratch's path left it empty), a slip scratch back to its shadow (but in SLIP PAUSE, whose silence
 * resumes; the shadow runs on) */
__attribute__((noinline,unused)) static void mdj_plat_quit(mdj_deck_t*d,int slip){ d->coast=0; mdj_stretch_restart(d); if(slip&&d->slip&&d->slipping&&!d->loop_active&&!d->slip_paused) mdj_slip_exit(d); }
#define mdj_plat_off(d) mdj_plat_quit((d),1)
/* PAUSE during a coast: the coast ends and the deck pauses at once (the CDJ brakes from the coast's speed: not reproduced, not measured) */
__attribute__((noinline,unused)) static void mdj_coast_pause(mdj_deck_t*d){ mdj_plat_off(d); d->jog_vel_q16=65536; d->ramp_dir=0; d->ramp_q16=65536; d->clk.playing=0; }
/* the coast, at each read (mdj_deck_nudge_read): a backspin's ends when the platter turns back slower than 11 degrees a second (pct 5 or less)
 * or its counter stood a whole block — the start forward from the size of the speed it followed at the last read with a fresh count; a forward
 * spin's when it slows to the tempo or stands — play on, the nudge from its next block. `stood` 1: no read for MDJ_COAST_NOREAD output frames
 * (the render's clock, mdj_deck_render): the counter seen standing, as the CDJ's block would see it at the latest, so a coast never outlives
 * its reads (a stalled reader, the sim's sparse JOG events) */
#define MDJ_COAST_NOREAD (MDJ_OUT_RATE*120/1000)
__attribute__((noinline,unused)) static void mdj_coast_check(mdj_deck_t*d,int stood){
  if(!d->clk.playing){ mdj_plat_quit(d,0); return; } int64_t w; int moved; int32_t pct=mdj_plat_look(d,&w,&moved); if(stood) moved=0;   /* (A61's third check, L-3: on a stopped deck the coast quits, as the render quits it, and no start begins there) */
  if(d->coast<0){ if(moved&&w<0&&pct>=6){ if(d->plat.now-d->plat.t[(d->plat.head-1)&(MDJ_NUDGE_HIST-1)]<MDJ_NUDGE_LATE_US) d->coast_q16=mdj_plat_q16(w); return; }
    mdj_plat_off(d); mdj_vinyl_start(d,d->coast_q16); }
  else { if(moved&&w>0&&(int64_t)pct*65536>(int64_t)d->clk.pitch_q16*100) return;
    mdj_plat_off(d); mdj_vinyl_start(d,16*65536); } }                       /* (from above the tempo: at once) */
/* the hand comes off a playing deck (VINYL). A hand that rested (the brake running, the platter not turned): the start from where the brake got
 * to. Else by the platter as the CDJ's decoder sees it — its counter moved in the last whole 60 ms block, its way, its speed: turning back at 11
 * degrees a second or more, or forward faster than the tempo, a coast (the track follows it as under the hand); forward slower, play at once;
 * still, or back slower, the start from its speed's size */
__attribute__((noinline,unused)) static void mdj_vinyl_let_go(mdj_deck_t*d){
  if(d->tb){ int32_t t=d->tb_q16<0?-d->tb_q16:d->tb_q16; d->tb=0; mdj_plat_off(d); mdj_vinyl_start(d,t); return; }
  int64_t w; int moved; int32_t pct=mdj_plat_look(d,&w,&moved); int dir=w<0?-1:w>0?1:mdj_plat_dir(d);
  if(moved&&dir<0&&pct>=6){ d->coast=-1; d->coast_q16=mdj_plat_q16(w); return; }
  if(moved&&dir>0&&(int64_t)pct*65536>(int64_t)d->clk.pitch_q16*100){ d->coast=+1; d->coast_q16=mdj_plat_q16(w); return; }
  mdj_plat_off(d); mdj_vinyl_start(d,moved&&dir>0?16*65536:mdj_plat_q16(w)); }
/* VINYL on or off: the VINYL key, a settings push (6c's follow-up). Off ends what only VINYL mode runs, as CDJ mode has it: a coast (the
 * stretcher afresh at the clock, a slip scratch back to its shadow), the touch's brake, a start (the tempo at once), PAUSE's brake (paused at
 * once). Set straight, a coast went on, and its end ran VINYL's start in CDJ mode (the independent check's medium) */
__attribute__((noinline,unused)) static void mdj_vinyl_set(mdj_deck_t*d,int on){
  if(!on&&d->vinyl){ if(d->coast) mdj_plat_off(d); d->tb=0; if(d->ramp_dir<0) d->clk.playing=0; d->ramp_dir=0; d->ramp_q16=65536;
    if(d->stut){ d->stut_gap=MDJ_STUT_VGAP; d->stut_run=0; } }                   /* (test player 6g) back to CDJ mode while paused: the zero (its fix round: 29.5 ms,
                                                                                    * the CDJ's blip as silence, MORE.md §4), then the loop from its start; to VINYL the loop is
                                                                                    * cut (mdj_stut_sounds) */
  d->vinyl=on; }

/* ---- jog model ----
 * Called per input poll with the tick delta since last poll and the poll interval (us).
 * ticks_per_rev + platter_rpm give the platter's nominal tick rate:
 *   nominal_ticks_per_us = ticks_per_rev * rpm/60 / 1e6
 * velocity (x nominal) = delta / (nominal_ticks_per_us * dt_us)   -> Q16 */
static inline void mdj_jog(mdj_deck_t*d,int16_t delta,uint32_t dt_us,int touched){
  int was_touched=d->touched, was_held=mdj_deck_held(d), grab=0;
  if(was_touched!=touched&&d->vinyl){                                       /* the hand onto or off the scratch path, which bypasses the stretcher */
    if(touched){
      if(!was_held) mdj_stretch_land(d);                                     /* a grab: off the stretcher where the listener is (PLATTER-6, Addendum 75; it
                                                                              * skipped the look-ahead before), the shadow given back what nobody heard (a catch
                                                                              * of a coast is on the scratch's path already) */
      d->coast=0; d->tb=0;                                                   /* (test player 6c) a catch: the platter goes on driving, under the hand now */
      if(!was_held&&d->clk.playing){                                        /* a hand on a playing, starting or pausing deck: a start ends (the let-go decides anew),
                                                                              * PAUSE's brake runs on (the deck pauses at its end; 6c's follow-up), and with a brake time
                                                                              * it brakes from the speed it had until the platter turns */
        int32_t sp=(int32_t)(((int64_t)d->clk.pitch_q16*d->clk.jog_q16)>>16); if(d->ramp_dir>=0){ d->ramp_dir=0; d->ramp_q16=65536; }
        if(d->brake_frames>0&&d->vsa_mode!=2&&d->scratch_model){ d->tb=1; d->tb_q16=sp; } } }
    else if(d->clk.playing&&d->ramp_dir>=0) mdj_vinyl_let_go(d);           /* a let-go (test player 6c): a coast, play at once, or the start */
    else { if(d->ramp_dir<0){ d->ramp_dir=0; d->ramp_q16=65536; d->clk.playing=0; }   /* braking to its pause: paused at once, as the CDJ's model (6c's follow-up;
                                                                              * PAUSE's brake resumed before) */
      d->tb=0; mdj_plat_off(d); } }                                         /* a release on a paused deck: afresh at the clock, as before.
                                                                              * In CDJ mode a touch changes no path: its reset skipped the look-ahead too, and is gone */
  d->touched=touched;
  /* nominal ticks in dt: ticks_per_rev * rpm_x100/100 / 60 * dt_us/1e6 */
  uint64_t nominal_q16 = ((uint64_t)d->ticks_per_rev * d->platter_rpm_x100 * dt_us << 16) / (100ull*60ull*1000000ull);
  if(nominal_q16==0) nominal_q16=1;
  if(mdj_deck_held(d)){                                                     /* (6c's follow-up) the CDJ follows the platter at 7.99x at most, under the hand and in a
                                                                             * coast alike (the main tree's Addendum 70: min(pct, 799) / 100): while the platter's meter
                                                                             * reads faster, its counts are taken at 7.99x's share (the remainder carried), the rest
                                                                             * dropped, never caught up; slower, every count as before */
    int64_t w=mdj_plat_mdps(d); if(w<0) w=-w;
    if(w>MDJ_FOLLOW_MDPS){ int64_t num=(int64_t)delta*MDJ_FOLLOW_MDPS+d->fol_rem, q=num/w; d->fol_rem=num-q*w; delta=(int16_t)q; } else d->fol_rem=0; }
  int64_t v64=((int64_t)delta*((int64_t)1<<32))/(int64_t)nominal_q16; if(v64>(16<<16))v64=16<<16; if(v64<-(16<<16))v64=-(16<<16);   /* clamp ±16x: a hard backspin is ~5-9x; the window keeps 20 s behind the playhead (Addendum 33) */
  int32_t vel_q16=(int32_t)v64;                                             /* delta/nominal in Q16 */
  if(mdj_deck_held(d)){                                                     /* the hand on the platter, or a coast after it (test player 6c): the scratch's path */
    if(d->tb){ if(!delta) return; d->tb=0; grab=1; }                         /* the brake while the hand rests (mdj_jog_apply); the platter turned: the scratch from here */
    if(d->scratch_model){
      /* position tracking (Addendum 52), all in platter ticks since the grab (Q16 where fractional):
       *   count    the encoder's integer position (sum of the deltas): the truth lies in [count, count+1)
       *   est      a continuous estimate: est += vel x dt, then clamped into that interval
       *   vel      the hand velocity averaged over the last ~sc_window ticks: tau = window / tick rate, within [tau, tau_max]
       *   aud      the audio's progress since the grab: frames x ticks-per-frame (one revolution = 6000/rpm_x100 s at 1x)
       *   command  vel + (est - aud) / corr  — feed-forward plus a gentle pull onto the estimate */
      uint32_t tau_min=d->sc_tau_us?d->sc_tau_us:4000, tau_max=d->sc_tau_max_us?d->sc_tau_max_us:60000, corr=d->sc_corr_us?d->sc_corr_us:20000, K=d->sc_window?d->sc_window:16;
      int64_t nom_tps_q16=((int64_t)d->ticks_per_rev*d->platter_rpm_x100<<16)/6000ll;                                     /* nominal ticks per second, Q16 */
      int64_t tpf_q20=((int64_t)d->ticks_per_rev*d->platter_rpm_x100<<20)/(6000ll*(int64_t)(d->rate?d->rate:44100));     /* ticks per source frame, Q20 (Q16 lost 0.8 % at 100 ticks/rev) */
      int64_t err_q16=0;
      int anchor=!was_held||grab||d->sc_jump_gen!=d->jump_gen||d->sc_stalled;   /* grab; a relocation under the hand; the render could not follow (window miss, end of track, the hold at the start): no catching up on what the audio never played */
      if(!was_held||grab) d->sc_vel_q16=vel_q16;                            /* grab: the velocity as measured (a CDJ stops dead under the hand) */
      else {
        /* velocity: an exponential average whose time constant holds ~K ticks: tau = K / (|vel| x nominal ticks per second) — on every poll under
         * the hand, anchored or not (a stall that re-anchors each poll must still see the hand turn round) */
        int64_t speed_q16=d->sc_vel_q16<0?-(int64_t)d->sc_vel_q16:(int64_t)d->sc_vel_q16; if(speed_q16<256) speed_q16=256;
        int64_t tps_q16=(speed_q16*nom_tps_q16)>>16; if(tps_q16<1) tps_q16=1;                                              /* current ticks per second, Q16 */
        int64_t tau=((int64_t)K<<16)*1000000ll/tps_q16; if(tau<(int64_t)tau_min) tau=tau_min; if(tau>(int64_t)tau_max) tau=tau_max;
        int32_t alpha=(int32_t)(((int64_t)dt_us<<16)/(tau+dt_us)); d->sc_vel_q16+=(int32_t)(((int64_t)(vel_q16-d->sc_vel_q16)*alpha)>>16);
      }
      if(!anchor){
        /* estimate: run on at the velocity, then into the interval the count allows */
        d->sc_est_q16+=((int64_t)d->sc_vel_q16*(int64_t)(((int64_t)dt_us*nom_tps_q16)/1000000ll))>>16;               /* vel (x nominal) x nominal ticks in dt -> ticks Q16 */
        d->sc_plat+=delta;
        { int64_t lo=d->sc_plat*65536, hi=lo+65535; if(d->sc_est_q16<lo) d->sc_est_q16=lo; if(d->sc_est_q16>hi) d->sc_est_q16=hi; }   /* (products, not shifts: the count goes negative, and a shift of a negative value is undefined) */
        int64_t aud_q16=(((d->clk.pos-d->sc_grab_pos)>>16)*tpf_q20)>>20;                                                /* audio since the grab, ticks Q16 (sc_grab_pos moved with every loop wrap / slip return: continuous) */
        if(d->reverse) aud_q16=-aud_q16;                                                                                  /* DIRECTION REV: the hand drives the clock backwards (review finding 1: without this the loop ran away) */
        err_q16=d->sc_est_q16-aud_q16;                                                                                    /* > 0: the hand is ahead */
        if(err_q16>((int64_t)d->ticks_per_rev<<15)||err_q16<-((int64_t)d->ticks_per_rev<<15)) anchor=1;                  /* more than half a revolution apart: something else moved the clock — start over here */
      }
      if(anchor){   /* the estimate AT the audio (no half-tick creep), this poll's ticks counted from there */
        d->sc_plat=0; d->sc_grab_pos=d->clk.pos; d->sc_est_q16=0; d->sc_jump_gen=d->jump_gen; d->sc_stalled=0;
        d->sc_plat+=delta; { int64_t lo=d->sc_plat*65536, hi=lo+65535; if(d->sc_est_q16<lo) d->sc_est_q16=lo; if(d->sc_est_q16>hi) d->sc_est_q16=hi; }
        err_q16=d->sc_est_q16; }
      int64_t nom_corr_q16=(nom_tps_q16*(int64_t)corr)/1000000ll; if(nom_corr_q16<1) nom_corr_q16=1;                     /* ticks the platter covers in corr at 1x, Q16 */
      int64_t v=(int64_t)d->sc_vel_q16+(err_q16*65536)/nom_corr_q16; if(v>(16<<16)) v=16<<16; if(v<-(16<<16)) v=-(16<<16);
      d->jog_vel_q16=(int32_t)v;
    } else {
      /* velocity model: platter velocity drives the rate directly. On the touch transition the platter is
       * "grabbed": velocity becomes the measured value immediately (a CDJ stops dead when you
       * put your hand down); afterwards smooth lightly (IIR 3/4 old, 1/4 new) for feel. */
      if(!was_held||grab) d->jog_vel_q16 = vel_q16;
      else d->jog_vel_q16 = (d->jog_vel_q16*3 + vel_q16)/4;
    }
    if(!d->clk.playing){ /* scratching a paused deck still moves it */ }
    if(d->slip && !d->slipping && mdj_slip_runs(d)) d->slipping=1;                    /* slip scratch: not from a plain pause (the hand cueing a paused deck); a PLAY under the hand starts it at the next poll */
  } else if(!d->clk.playing&&!d->scan){
    /* frame search (Addendum 75): on a paused deck the counts move the playhead, 1.8 s a platter turn — the scratch's scale, a turn being
     * 6000/rpm_x100 s; 20.7 frames a count with the MDJ-900's 3840 — the other way with REV (the hand drives the track backwards there,
     * as when scratching), clamped to the track; the render follows (mdj_jog_apply). No nudge: there is no playback to bend */
    if(delta){
      int64_t fpt_q16=(((int64_t)(d->rate?d->rate:44100)*6000)<<16)/((int64_t)(d->platter_rpm_x100?d->platter_rpm_x100:3333)*(d->ticks_per_rev?d->ticks_per_rev:2048));   /* source frames a count, Q16 */
      int64_t by=(int64_t)delta*fpt_q16*65536*(d->reverse?-1:1);
      if(!d->vinyl){ if(!d->stut_cue){ int64_t st=mdj_search_step(d,1), k; if(st<0) st=-st; d->stut_acc+=by; k=d->stut_acc/st;   /* CDJ mode (test player 6g, DECISIONS
                                                                              * Q245): at the same scale, P in whole steps of 1/150 s, the stutter following it. On a cue
                                                                              * point (its fix round, DECISIONS Q249: "Nothing, like the CDJ"; MORE.md §1, MANUAL.md)
                                                                              * the jog is ignored, any turn: silent, neither P nor the cue moves; a SEARCH tap first */
        if(k){ d->stut_acc-=k*st; mdj_stut_move(d,k*st); } } }
      else if(mdj_pj_move(d,by)) d->pj_land=0; }                            /* (the counts while the stretcher plays out its tail are not taken: mdj_pj_move;
                                                                              * a count's search plays on from the playhead at PLAY, a SEARCH step's from the step) */
  }   /* a playing deck's jog, its top not touched (or in CDJ mode): the nudge, which every read feeds (mdj_deck_nudge_read: test player 6b; the
       * feed's summed counts added speed/8 a call to a bend that decayed a 16th a block before, so its strength grew with the calls, PLATTER-9) */
}
/* the nudge now (test player 6b, mdj_nudge.h), at time `at` of the reads' clock: on a playing deck whose top is not under a hand in VINYL mode
 * (there the hand scratches), the CDJ's bend from the reads' counts, a share of nominal speed added to the tempo as the CDJ adds it (the
 * fader's tempo here: render_stretch swaps the clock's pitch only inside its own call); else 0 */
static inline void mdj_deck_nudge_eval(mdj_deck_t*d,int64_t at){
  mdj_nudge_expire(&d->nudge,at);
  d->nudge_q16=d->clk.playing&&!mdj_deck_held(d)?mdj_nudge_rel_q16(mdj_nudge_bend_q16(&d->nudge,at,d->ticks_per_rev),d->clk.pitch_q16):0; }
/* one read of the jog (the 1 ms reader's every read, or the main loop's): its count (JOG_DIR= applied) and the time since the read before.
 * The nudge applies when the top is not touched: in CDJ mode always, in VINYL mode on the rim (DECISIONS Q154, Q170, Q174); under a
 * hand in VINYL mode the counts are the scratch's (mdj_jog), and the nudge starts afresh after it — and after a coast (test player 6c). The bend is
 * set at once (the CDJ's has no smoothing): the speed over the last 20 ms of counts, while the last whole 60 ms block saw the jog move. Every read
 * also feeds the platter's speed meter (plat), the hand's counts too, and looks at a coast (mdj_coast_check) */
static inline void mdj_deck_nudge_read(mdj_deck_t*d,int32_t count,int64_t dt_us){
  d->nudge_age=0;
  mdj_nudge_read(&d->plat,count,dt_us); if(d->coast) mdj_coast_check(d,0);
  if(mdj_deck_held(d)){ mdj_nudge_reset(&d->nudge); count=0; }
  mdj_nudge_read(&d->nudge,count,dt_us); mdj_deck_nudge_eval(d,d->nudge.now); }
/* called every render block to apply the jog model + decay */
static inline void mdj_jog_apply(mdj_deck_t*d,uint32_t n){
  if(mdj_deck_held(d)){
    if(d->tb){ int64_t bf=d->brake_frames>0?d->brake_frames:1, num=(int64_t)d->clk.pitch_q16*n+d->tb_rem; int32_t step=(int32_t)(num/bf); d->tb_rem=num-step*bf;   /* the hand resting
                                                                              * (test player 6c): the speed's size down at the brake's rate, the tempo's speed in brake_frames,
                                                                              * then standing */
      if(d->tb_q16>0){ d->tb_q16-=step; if(d->tb_q16<0) d->tb_q16=0; } else if(d->tb_q16<0){ d->tb_q16+=step; if(d->tb_q16>0) d->tb_q16=0; } d->jog_vel_q16=d->tb_q16; }
    d->clk.jog_q16 = d->jog_vel_q16;                      /* velocity model: rate = pitch * velocity (0 = stopped, <0 = reverse); position tracking: the rate is set below, the fader does not enter */
  } else {
    int32_t nudge=d->master_tempo&&mdj_deck_on_stretch(d)?0:d->nudge_q16;   /* with keylock the nudge is the stretcher's tempo, the key kept (test player 6b,
                                                                              * DECISIONS Q155: in the clock ahead of the stretcher it bent the key); without, the rate */
    d->clk.jog_q16 = d->scan ? d->scan*MDJ_SCAN_Q16 : 65536 + nudge + d->bend_q16;   /* SEARCH held: 4x that way; PITCH BEND beside the nudge, in the clock as before */
    if(d->jog_vel_q16!=65536){ int32_t e=65536-d->jog_vel_q16; if(e>-8&&e<8) d->jog_vel_q16=65536; else d->jog_vel_q16 += e/8; }   /* the hand's velocity left
                                                                              * over (VINYL turned off under it): back to nominal, unheard. Since test player 6c the
                                                                              * let-go's start is the PLAY ramp's (mdj_vinyl_start): it was this velocity ramped up */
  }
  if(d->ramp_dir){                                                                             /* PLAY/PAUSE brake or start ramp */
    int64_t frames=d->ramp_dir<0?d->brake_frames:d->start_frames; if(frames<1) frames=1;
    int64_t num=(int64_t)65536*n+d->ramp_rem; int32_t step=(int32_t)(num/frames); d->ramp_rem=num-step*frames;   /* (the remainder carried: exact over the ramp) */
    if(d->ramp_dir<0){ d->ramp_q16-=step; if(d->ramp_q16<=0){ d->ramp_q16=65536; d->ramp_dir=0; d->clk.playing=0; } }
    else { d->ramp_q16+=step; if(d->ramp_q16>=65536){ d->ramp_q16=65536; d->ramp_dir=0; } }
    if(d->ramp_dir) d->clk.jog_q16=(int32_t)(((int64_t)d->clk.jog_q16*d->ramp_q16)>>16); }
  mdj_clock_update_rate(&d->clk);
  if(mdj_deck_held(d)&&d->scratch_model){ int64_t r=(int64_t)d->jog_vel_q16*65536;    /* position tracking: the hand's speed IS the rate, 1:1 whatever the tempo fader says (vinyl; 1 rev = 1.8 s) — a deck at WIDE -100 % still scratches (review finding 5); a coast too */
    d->clk.rate_q32=d->clk.base_q16==65536?r:(int64_t)((r>>8)*d->clk.base_q16>>8); }
  if(d->reverse) d->clk.rate_q32=-d->clk.rate_q32;                       /* DIRECTION REV */
  if(mdj_pj_on(d)){                                                        /* the frame search: the playhead runs to where the counts put it, a first-order
                                                                            * follow that never passes it (the step at most the distance) — the way there is the
                                                                            * scrub heard; REV is in the target already */
    int64_t e=d->pj_target-d->clk.pos, den=n>MDJ_PJ_TAU?(int64_t)n:MDJ_PJ_TAU, r=e/den, lim=(int64_t)16<<32; d->clk.rate_q32=r>lim?lim:r<-lim?-lim:r; }
}
/* ---- reverse, beat jump, beat loop size ---- */
static inline void mdj_reverse(mdj_deck_t*d,int on){
  on=!!on; if(on==d->reverse) return;
  if(on){ d->reverse=1; if(d->slip&&mdj_slip_runs(d)) d->slipping=1; }   /* slip reverse: the shadow keeps going forward (not from a plain pause) */
  else { d->reverse=0; if(d->slip&&d->slipping&&!d->loop_active&&!d->slip_paused) mdj_slip_exit(d); }
}
/* BEAT JUMP: move by `beats` (signed) whole beats from the current beat boundary, quantized to the grid */
static inline void mdj_beat_jump(mdj_deck_t*d,int beats){
  if(!d->grid.n||!beats) return; uint32_t pos=mdj_pos(d); uint32_t ref=d->quantize?mdj_grid_prev_beat(&d->grid,pos,d->rate):pos;
  uint32_t bl=mdj_beatlen_at(d,ref); int64_t tgt=(int64_t)ref+(int64_t)beats*(int64_t)bl; if(tgt<1) tgt=1; if(tgt>=(int64_t)d->clk.src_frames) tgt=(int64_t)d->clk.src_frames-1;
  int pend=d->loop_active&&d->loop_pend==d->loop_in;   /* a loop waiting for the playhead (Addendum 75) moves with it, and still waits */
  if(d->loop_active&&d->loop_out!=MDJ_NOCUE){ int64_t len=(int64_t)d->loop_out-d->loop_in; int64_t nin=(int64_t)d->loop_in+(int64_t)beats*(int64_t)bl; if(nin>=1&&nin+len<(int64_t)d->clk.src_frames){ d->loop_in=(uint32_t)nin; d->loop_out=(uint32_t)(nin+len); } }   /* loop move */
  mdj_deck_seek(d,(uint32_t)tgt);
  if(pend) mdj_loop_arm(d,mdj_pos(d),bl);
}
/* BEAT LOOP: loop of the selected size from the current (snapped) position; press again = exit (reloop keeps the points) */
static inline void mdj_beat_loop(mdj_deck_t*d){
  if(d->loop_active){ mdj_loop_exit(d); return; }
  int q=MDJ_LOOP_SIZES_Q[d->autoloop_i]; if(q>=4) mdj_auto_loop(d,q/4); else mdj_auto_loop(d,-(4/q));
}
static inline void mdj_beat_loop_size(mdj_deck_t*d,int delta){ int i=d->autoloop_i+delta; if(i<0)i=0; if(i>=MDJ_LOOP_SIZES_N)i=MDJ_LOOP_SIZES_N-1; d->autoloop_i=i;
  if(d->loop_active&&d->loop_out!=MDJ_NOCUE){ uint32_t bl=mdj_beatlen_at(d,d->loop_in), o=d->loop_out; uint32_t len=(uint32_t)(((uint64_t)bl*MDJ_LOOP_SIZES_Q[i])/4); if(len<64)len=64; d->loop_out=d->loop_in+len;
    if(d->loop_out<o) mdj_dip_shrunk(d,o); } }   /* resize a running loop (test player 6h: made shorter behind the playhead, the halving's jump) */

/* the stretcher's look-ahead in source frames: what the clock has rendered and the stretcher read past what is being heard
 * (Addendum 76: SoundTouch's TDStretch reads a sequence and its seek before it plays the sequence, so up to ~95 ms just after a
 * sequence is made, ~6-25 ms before the next; the WSOLA's was its N + seek, ~50 ms, plus its hop's tail not yet delivered), by the
 * tempo alone (mdj_kl_heard_nom_q16: smooth, where the frame heard jumps by the search at each splice); 0 off the stretcher path (keylock and key shift off, or
 * scratching). lag_in is in the stretcher's frames, i.e. the clock's output frames: to source frames by the clock's rate AND
 * the source/output ratio (without base_q16 a 96 kHz track was phased ~50 ms off: Addendum 54). The slip return uses it too.
 * Two readings since Addendum 75: what the stretcher holds, which the slip shadow counted when it was pushed (the slip return and a
 * relocation give it back) — every way off the stretcher's path empties it (a grab, keylock off) but the frame search on a paused
 * deck, which leaves it as it is; and what lies between the clock and the ear, which is nothing off the path (the frame search is
 * heard straight from the clock). */
__attribute__((noinline,unused)) static int64_t mdj_stretch_held_lag(const mdj_deck_t*d){
  if(!((d->master_tempo||d->key_shift)&&d->kl_ready)||d->kl_stut) return 0;     /* (test player 6g: the stutter in it is no track's look-ahead) */
  int32_t k=mdj_key_q16(d->key_shift); int32_t rclk=d->master_tempo?k:(int32_t)(((int64_t)d->clk.pitch_q16*k)>>16); if(rclk<1024) rclk=1024;
  int64_t avail=mdj_kl_avail(&d->kl), nominal=mdj_kl_heard_nom_q16(&d->kl)>>16; if(avail<=nominal) return 0;
  return ((mdj_kl_src_q16(d,nominal,avail,rclk)>>16)*d->clk.base_q16)>>16;   /* (each run at the pitch it was rendered at: mdj_kl_src_q16) */
}
static inline int64_t mdj_deck_stretch_lag(const mdj_deck_t*d){ return mdj_deck_on_stretch(d)?mdj_stretch_held_lag(d):0; }
/* the source frame being HEARD: the clock's position minus that look-ahead. BEAT SYNC phases on this, not on the clock, so
 * turning MASTER TEMPO or KEY SHIFT on does not move the beat by the look-ahead (Addendum 53). */
static inline uint32_t mdj_deck_heard_pos(const mdj_deck_t*d){
  uint32_t pos=mdj_clock_frame(&d->clk); int64_t lag=mdj_deck_stretch_lag(d);
  if(d->reverse&&lag>0){ int64_t to=(int64_t)pos+lag;                          /* (test player 6g, DECISIONS Q200's second item) with REV the clock has run on BACKWARDS
                                                                                    * past the ear, which is the look-ahead behind it, the other way: before, up to 175 ms off
                                                                                    * (test player 5.1's check, its low 5) for BEAT SYNC, the output clock and Pro DJ Link; inside
                                                                                    * an active loop folded into it, as mdj_deck_shown_pos does */
    if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in&&pos>=d->loop_in&&pos<d->loop_out&&to>=d->loop_out) to-=(((to-d->loop_out)/(d->loop_out-d->loop_in))+1)*(int64_t)(d->loop_out-d->loop_in);
    return to<(int64_t)d->clk.src_frames?(uint32_t)to:pos; }
  if((int64_t)pos>lag) pos=(uint32_t)((int64_t)pos-lag);
  return pos;
}
/* the position the screen and the jog display show (test player 5.1, FINDINGS Addendum 77 §9; DECISIONS Q139): the frame being heard. With the
 * stretcher in, the clock renders a sequence's input at a time (~3000 frames at 1.0, 65-70 ms) and stands between, so drawn at the clock a
 * picture in four stood still and ran 15-83 ms ahead of the sound. This is the clock less the stretcher's look-ahead of TRACK frames, its input up
 * to kl_real_end (the zeros pushed while the deck stood are no track: a pause settles on the clock once its tail has played out), each run at the
 * pitch it was rendered at, from the read position by the tempo alone (mdj_kl_heard_nom_q16: smooth) — while playing, mdj_deck_heard_pos. With REV
 * the look-ahead lies the other way, and inside an active loop it is folded into the loop, as mdj_stretch_land lands */
static inline uint32_t mdj_deck_shown_pos(const mdj_deck_t*d){
  uint32_t pos=mdj_clock_frame(&d->clk); if(!mdj_deck_on_stretch(d)) return pos;
  int32_t k=mdj_key_q16(d->key_shift); int32_t rclk=d->master_tempo?k:(int32_t)(((int64_t)d->clk.pitch_q16*k)>>16); if(rclk<1024) rclk=1024;
  int64_t end=d->kl_real_end, nominal=mdj_kl_heard_nom_q16(&d->kl)>>16; if(end<=nominal) return pos;
  int64_t lag=((mdj_kl_src_q16(d,nominal,end,rclk)>>16)*d->clk.base_q16)>>16, to=d->reverse?(int64_t)pos+lag:(int64_t)pos-lag;
  if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in&&pos>=d->loop_in&&pos<d->loop_out){ int64_t in=d->loop_in, out=d->loop_out, len=out-in;
    if(to<in) to+=((in-to+len-1)/len)*len; else if(to>=out) to-=((to-out)/len+1)*len; }
  return to>0&&to<(int64_t)d->clk.src_frames?(uint32_t)to:pos;
}
/* ---- render with loop wrap + slip shadow ---- */
static inline uint32_t mdj_deck_render_raw(mdj_deck_t*d,int16_t*out,uint32_t n);
static inline uint32_t mdj_deck_render_stretch(mdj_deck_t*d,int16_t*out,uint32_t n);
/* the CDJ's audible pause (test player 6g): what a block begins with — the CUE's hold-and-fade (the held value scaled by 1 - (3t^2 - 2t^3),
 * t = k/16, k = 1..15: 32768 - 384k^2 + 16k^3 in Q15, exactly), PLAY's zero, the pause's zero before the loop while the stutter sounds — the
 * frames written at out (the rest of the block is the deck's render) */
static inline uint32_t mdj_stut_pre(mdj_deck_t*d,int16_t*out,uint32_t n){
  uint32_t k=0;
  for(;k<n&&d->stut_fade;k++,d->stut_fade--){ int32_t j=MDJ_STUT_FADE-d->stut_fade, g=32768-384*j*j+16*j*j*j;
    out[k*2]=(int16_t)((d->stut_hold[0]*g)>>15); out[k*2+1]=(int16_t)((d->stut_hold[1]*g)>>15); }
  for(;k<n&&d->stut_zero;k++,d->stut_zero--) out[k*2]=out[k*2+1]=0;
  if(mdj_stut_sounds(d)) for(;k<n&&d->stut_gap;k++,d->stut_gap--) out[k*2]=out[k*2+1]=0;
  return k; }
/* ... and its loop, in mdj_deck_render_raw's place (as the stretcher's input on its path): the slice [P - 13 CD frames, P) read at the playback's
 * rate (the tempo and the source/output ratio; the stretch path's clock pitch, which mdj_deck_render_stretch sets around the call: MASTER TEMPO
 * keeps the pitch), forwards (REV too), back to back: each pass from P less the slice, carrying the last frame's overshoot past P (a hard seam
 * at any rate, as the CDJ's period of 7644 / s output frames); P moved behind the read head (the jog back) ends the pass at once, P moved on
 * leaves it to play on to it (CODE_CHECK.md's jog trace, REPORT.md's table). Before the track's start: zero (Q244). Read through a copy of the
 * clock (the deck's stands at P), from the ring only where it holds the frames: a slice the window does not hold yet (just after a far jump,
 * the behind side not filled) is zero, counted (stut_miss), nothing asked of the decoder — no re-centre, no underrun. Integers; no lock, no
 * allocation, no system call (SAFETY D5). Its fix round (MORE.md §2: a fast jog forward, Q245's "copy the CDJ"): the read point goes on in blocks
 * of 1/150 s of the track (B, half a CD frame: P's own steps), and at a block's start, MDJ_STUT_FAR blocks or more behind P (P run ahead faster than
 * 1x), it jumps MDJ_STUT_JUMP blocks on, a hard join; slower, or back, or with P standing, it never lags that far (the slice is 26 blocks). P moves
 * only between renders, so a chunk ends at a block's start only while the read point is that far behind */
__attribute__((noinline,unused)) static uint32_t mdj_stut_loop(mdj_deck_t*d,int16_t*out,uint32_t n){
  int64_t P=d->clk.pos, h=((int64_t)(d->rate?d->rate:44100)<<32)/75, L=h*MDJ_STUT_CDFR, B=h>>1, F=(int64_t)(MDJ_STUT_FAR-1)*B, r=(int64_t)d->clk.pitch_q16<<16;   /* (B: 1/150 s,
                                                                                    * as mdj_search_step's; the slice's one division shared) */
  if(d->clk.base_q16!=65536) r=(r>>8)*d->clk.base_q16>>8;
  if(!d->stut_run||d->stut_gen!=d->jump_gen){ d->stut_rh=P-L; d->stut_gen=d->jump_gen; }   /* a pass from the start: a new pause, a resume, a relocation */
  d->stut_run=1;
  if(r<(int64_t)1<<26){ memset(out,0,(size_t)n*4); return n; }                     /* (a tempo under 1/64: it stands) */
  mdj_clock_t c=d->clk; c.playing=1; c.rate_q32=r; c.edge=c.edge_in=0;
  for(uint32_t done=0,k;done<n;done+=k){ int16_t*o=out+done*2;
    if(d->stut_rh>=P){ int64_t v=d->stut_rh-P; d->stut_rh=P-L+(v<r?v:0); }      /* the seam: the next pass, the overshoot carried; P moved behind: at once */
    else { int64_t g=P-d->stut_rh, q; if(g>F&&(!(q=g%B)||B-q<r)) d->stut_rh+=(int64_t)MDJ_STUT_JUMP*B; }   /* (its fix round) a block's
                                                                                    * first frame, MDJ_STUT_FAR blocks or more from P: the jump on (the sub-block phase kept) */
    int64_t g=P-d->stut_rh, f=g>F?((g%B?g%B:B)+r-1)/r:(g+r-1)/r; k=n-done; if(f<(int64_t)k) k=(uint32_t)f;   /* far behind, up to the
                                                                                    * next block's start (the jump judged there); else up to P (P stands within a render:
                                                                                    * no block of it can begin that far behind, so the passes cost what they did before) */
    if(d->stut_rh<(int64_t)1<<32){ f=(((int64_t)1<<32)-d->stut_rh+r-1)/r; if(f<(int64_t)k) k=(uint32_t)f; memset(o,0,(size_t)k*4); }
    else { uint32_t ip=(uint32_t)(d->stut_rh>>32), lo=ip>8?ip-8:0, hi=(uint32_t)((d->stut_rh+(int64_t)(k-1)*r)>>32)+10, got=0; if(hi>d->clk.src_frames) hi=d->clk.src_frames;   /* (the taps
                                                                                    * past the track's end are never read: the 4-tap path takes over there) */
      if(!c.win||!mdj_pcm_holds||mdj_pcm_holds(c.win,lo,hi-lo)){ c.pos=d->stut_rh; got=mdj_clock_render(&c,o,k); }
      if(got<k){ memset(o+got*2,0,(size_t)(k-got)*4); d->stut_miss+=k-got; } }
    d->stut_rh+=(int64_t)k*r; }
  d->clk.aa_bank=c.aa_bank; return n; }
/* one block of output; afterwards the active-loop rule looks at what the playhead crossed (Addendum 53) */
static inline uint32_t mdj_deck_render(mdj_deck_t*d,int16_t*out,uint32_t n){
  d->slip_at_play=0;                                                                                /* (rendered since: PLAY in phase is over) */
  if(d->clk.playing&&d->ramp_dir>=0) d->stut=d->stut_cue=0;                                         /* (test player 6g) playing: no longer paused (PAUSE's brake still
                                                                                                    * pauses: VINYL) — a hot cue, a preview, the track's continue */
  if(d->coast&&!d->clk.playing) mdj_plat_quit(d,0);                                                 /* a coast, the touch's brake: only on a playing deck (a back cue, a
                                                                                                    * pause under the hand: test player 6c) */
  if(d->tb&&!d->touched) d->tb=0; else if(d->tb&&!d->clk.playing) d->tb_q16=0;                    /* (6c's follow-up) a deck paused under the resting hand (PAUSE's
                                                                                                    * brake run out, a back cue) stands; the brake's rest goes on until the platter turns,
                                                                                                    * then a grab (mdj_jog): the scratch's state was stale */
  if(d->coast&&d->nudge_age>MDJ_COAST_NOREAD) mdj_coast_check(d,1);                                /* no read for 120 ms: the counter stood */
  if(d->nudge.n||d->nudge_q16) mdj_deck_nudge_eval(d,d->nudge.now+(int64_t)d->nudge_age*1000000/MDJ_OUT_RATE);   /* the nudge between two reads: the render's
                                                                                                    * own time since the last one (it ends 28 ms after the counts stop, with no read) */
  d->nudge_age=d->nudge_age>0x7fffffffu-n?0x7fffffffu:d->nudge_age+n;
  if(d->search_step){ if(d->clk.playing) d->search_step=0;                                          /* SEARCH (Addendum 76 §4): steps still to take (the deck played meanwhile: none) */
    else if(mdj_pj_move(d,mdj_search_step(d,d->search_step))){ d->search_step=0; d->pj_land=1; } }
  if(d->search_dir&&!d->scan){ if(d->clk.playing||d->search_held>=MDJ_SEARCH_HOLD) d->scan=d->search_dir; else d->search_held+=n; }   /* held: the scan from the first block
                                                                                                    * MDJ_SEARCH_HOLD frames after the press on a paused deck, at once on a playing one */
  uint32_t p0=mdj_pos(d), k=mdj_stut_pre(d,out,n), r=k+(k<n?mdj_deck_render_stretch(d,out+k*2,n-k):0);   /* (test player 6g: a fade or a zero first) */
  if(n&&r>=n){ d->last_out[0]=out[n*2-2]; d->last_out[1]=out[n*2-1]; } else d->last_out[0]=d->last_out[1]=0;   /* (what the caller gives the DAC last: the rest is zero-filled) */
  mdj_active_loop_check(d,p0); return r;
}
/* the stretcher has nothing left to give but silence (test player 5.1, FINDINGS Addendum 77 §12): what it reads from here on, its input from
 * in_abs, is the zeros pushed after the track's last frame (kl_real_end; the next sequence starts there or later), and what is left of the
 * sequence it plays and the frames the next one fades in over (mid) are zeros — pulled on, it would give zeros for ever */
static inline int mdj_kl_quiet(const mdj_deck_t*d){
  const mdj_kl_t*b=&d->kl; if(b->in_abs<d->kl_real_end) return 0;
  const int16_t*o=b->ob+(size_t)b->ob_beg*2; for(int i=0;i<b->ob_n*2;i++) if(o[i]) return 0;
  for(int i=0;i<b->ovl*2;i++) if(b->mid[i]) return 0;
  return 1; }
static inline uint32_t mdj_deck_render_stretch(mdj_deck_t*d,int16_t*out,uint32_t n){
  if(d->kl_stut&&!mdj_stut_sounds(d)) mdj_stretch_restart(d);                    /* (test player 6g) the stutter ended (PLAY, CUE, VINYL on): what the stretcher holds
                                                                                    * of it goes, a hard cut, as off the stretcher (PLAY on time: Q140) */
  if(!mdj_deck_on_stretch(d)) {   /* keylock and key shift off, or scratching, or the frame search (Addendum 75: its counts heard at once): plain resampling path */
    return mdj_deck_render_raw(d,out,n);
  }
  /* a paused deck (test player 5.1, FINDINGS Addendum 77 §12; Sander's choice, DECISIONS Q140): the stretcher plays out what the clock rendered
   * before the pause, as before, and then stands, emptied — it worked on the zeros pushed while the deck stood (30 M instructions a second, 11 %
   * of the CPU), and PLAY after a pause began with the ~95 ms of them it held (heard 18-78 ms late). Standing, the deck renders as off the
   * stretcher (silence; the window's hint, the jog's decay), and when it renders again (PLAY, a SEARCH scan) the stretcher starts afresh at the
   * clock: heard from the first period. Not in SLIP PAUSE, whose background runs on through the stretcher (Addendum 52, 76 §2) */
  if(!d->clk.playing&&!d->scan&&!d->slip_paused&&!mdj_stut_sounds(d)){              /* (test player 6g: the stutter goes through it, as playback does) */
    if(!d->kl_idle&&mdj_kl_quiet(d)){ mdj_stretch_restart(d); d->kl_idle=1; }
    if(d->kl_idle){ mdj_deck_render_raw(d,out,n); memset(out,0,(size_t)n*4); return n; } }   /* (n zeros, as the stretcher gave them; a paused render_raw
                                                                                    * in a ramp leaves the block to its caller) */
  d->kl_idle=0;
  /* keylock: the clock at pitch 1.0 (PITCH BEND still applies), the stretcher consumes `pitch` frames per output frame, and the jog's nudge with it
   * (test player 6b, DECISIONS Q155: a tempo change, the key kept; mdj_jog_apply leaves it out of the clock then): pitch x (1 + nudge_q16), the
   * tempo plus the CDJ's share of nominal speed (mdj_nudge_rel_q16).
   * KEY SHIFT (Addendum 53) by k = 2^(n/12): the clock resamples by k (pitch AND tempo up by k), the stretcher brings the
   * tempo back to `pitch`: with keylock the clock runs at k and the stretcher at pitch/k; without, the fader's pitch is in
   * the sound as on vinyl, so the clock runs at pitch x k and the stretcher at 1/k. k = 1 and keylock on is the old path. */
  int32_t pitch=d->clk.pitch_q16; int32_t k=mdj_key_q16(d->key_shift);
  int32_t rclk=d->master_tempo?k:(int32_t)(((int64_t)pitch*k)>>16); if(rclk<1024) rclk=1024;
  d->clk.pitch_q16=rclk;
  int32_t nk=d->master_tempo&&!d->scan?d->nudge_q16:0;                           /* (SEARCH held: its 4x, no nudge, as off the stretcher) */
  mdj_kl_set_tempo_q16(&d->kl,(int32_t)(((int64_t)pitch*(65536+nk))/rclk));
  uint32_t done=0;
  while(done<n){                                                                   /* (the stretcher keeps the sequence it plays: a pull takes what the block still
                                                                                    * needs, and makes its share of the next sequence's search, mdj_keylock.h) */
    int need;
    while((need=mdj_kl_need(&d->kl))>0){ if(need>MDJ_KL_MAX_PUSH) need=MDJ_KL_MAX_PUSH;
      uint32_t got=mdj_deck_render_raw(d,d->kl_src,(uint32_t)need); int z=!got; if(z){ memset(d->kl_src,0,(size_t)need*4); got=(uint32_t)need; }
      if(d->stut_out){ z=1; d->kl_stut=1; }                                        /* (test player 6g: the stutter is no track either) */
      if(!mdj_kl_push(&d->kl,d->kl_src,(int)got)) break;                           /* (no room: never, by the FIFO's size; the block would end short, not spin) */
      { int64_t e=mdj_kl_avail(&d->kl); if(z) d->kl_real_from=e; else d->kl_real_end=e; mdj_kl_run_add(d,e,rclk); } }   /* (which input is track: mdj_stretch_land;
                                                                                    * at which pitch it was rendered: mdj_kl_src_q16) */
    int got=mdj_kl_pull(&d->kl,out+done*2,(int)(n-done)); if(!got) break;
    done+=(uint32_t)got;
  }
  d->clk.pitch_q16=pitch; mdj_clock_update_rate(&d->clk);
  return done;
}
/* (mdj_pcm_hint: window hints, audio thread -> decoder: playhead + loop in-point to keep; declared in mdj_engine.h) */
static inline uint32_t mdj_deck_render_raw(mdj_deck_t*d,int16_t*out,uint32_t n){
  if(d->pj&&!mdj_pj_on(d)) d->pj=0;                                         /* the deck played, a hand took over, SEARCH, a relocation: the frame search is over */
  int pj=d->pj, pj_still=0;
  if(pj){ int64_t e=d->pj_target-d->clk.pos; if(e<0) e=-e;                   /* there (or 1 s on, a window that cannot fill): it stands, and its sound fades out */
    pj_still=e<((int64_t)1<<32)||d->pj_idle>=MDJ_PJ_GIVEUP;
    if(e<((int64_t)1<<32)) d->clk.pos=d->pj_target; }                         /* (the last part of a frame: it stands exactly where the counts put it) */
  int ramping=d->ramp_dir||d->tb;
  mdj_jog_apply(d,ramping?64:n);
  if(d->clk.win&&mdj_pcm_hint){ uint32_t pin=(d->loop_active&&d->loop_out!=MDJ_NOCUE)?d->loop_in:0xffffffffu;          /* keep the loop in-point ... */
    uint32_t sh=(d->slip&&d->slipping)?(uint32_t)(d->slip_pos>>32):0xffffffffu; if(sh<pin) pin=sh;                         /* ... and the slip shadow (the return point) decoded */
    mdj_pcm_hint(d->clk.win,mdj_pos(d),pin); if(mdj_pcm_shadow) mdj_pcm_shadow(d->clk.win,sh); }
  int was_playing=d->clk.playing;
  int force=(mdj_deck_held(d)||d->scan||pj)&&!d->clk.playing;   /* scratching, SEARCH held, or the frame search (Addendum 75), while paused */
  if(force) d->clk.playing=1;
  uint32_t done=0;
  if(d->dip_gen!=d->jump_gen||d->reverse){ d->dip_hold=d->dip_zero=d->dip_hlen=d->dip_pre=0; d->dip_in=d->dip_first=0; d->dip_gen=d->jump_gen; } if(!was_playing&&!force) d->dip_hlen=d->dip_hold=d->dip_zero=d->dip_pre=d->dip_in=0;   /* (test player 6h) a relocation
                                                                                    * or REV ends the loop dip's state: a hard cut, as before; (A61's review, L1) a deck that does not play drops a jump not finished, as the loop below does (a paused CDJ deck's block is the stutter's: it never got there, and PLAY played the stale jump), and a fade-in still to end (P moved back before it in pause, it dipped there after PLAY) */
  if((d->stut_out=(uint8_t)(!force&&mdj_stut_sounds(d)))) done=mdj_stut_loop(d,out,n); else d->stut_run=0;   /* (test player 6g) paused in CDJ mode: the CDJ's
                                                                                    * stutter (the clock stands at P) */
  while(done<n){
    uint32_t chunk=n-done;
    if(ramping){ if(chunk>64) chunk=64; if(done) mdj_jog_apply(d,chunk); if(!d->clk.playing&&!force) break; }   /* ramps move in 64-frame steps (1.5 ms) */
    if(d->dip_hlen){                                                                  /* (test player 6h) a jump: a halving's pre-fade, its hold-and-fade, then its zeros
                                                                                    * (mdj_dip_jump, mdj_dip_shrunk) */
      if(!was_playing||mdj_deck_held(d)){ d->dip_hlen=d->dip_hold=d->dip_zero=d->dip_pre=0; }   /* (paused meanwhile, a hand on the platter: dropped) */
      else if(d->dip_pre){                                                            /* (6h's check, L3) the pre-fade: the track playing on, S(j/44) from j = 43 down, a frame
                                                                                    * each; at its end the clock goes to the landing and the hold begins at its last frame; (A61, L-B) multiplied into the old loop's end dip where it runs (LOOP.md: "multiplied into a fade already running"), zero from its last frame on */
        uint32_t k=chunk<d->dip_pre?chunk:d->dip_pre, rcp=0xffffffffu/44u, orc=0; int16_t*o=out+done*2; int64_t q=d->clk.pos, r=d->clk.rate_q32; int dn=MDJ_DIP_N(d->rate?d->rate:44100u); if(dn<1) dn=1; if(dn>255) dn=255; uint32_t got=mdj_clock_render(&d->clk,o,k);
        for(uint32_t i=0;i<got;i++,q+=r){ int j=43-(MDJ_DIP_PRE-d->dip_pre)-(int)i; int32_t g=mdj_dip_sr((int64_t)j<<32,44,rcp); if(d->dip_oz&&r>0){ int64_t x=d->dip_oz-q; if(x<=0) g=0; else if(x<((int64_t)dn<<32)){ if(!orc) orc=0xffffffffu/(uint32_t)dn; g=(int32_t)(((int64_t)g*mdj_dip_sr(x,dn,orc))>>15); } }   /* (the division only where the zones meet) */
          o[i*2]=(int16_t)((o[i*2]*g)>>15); o[i*2+1]=(int16_t)((o[i*2+1]*g)>>15); }
        if(got){ d->raw_last[0]=o[got*2-2]; d->raw_last[1]=o[got*2-1]; }
        d->dip_pre=got<k?0:(uint8_t)(d->dip_pre-k);                                    /* (the track's end or a window miss: the hold from what was played) */
        if(!d->dip_pre){ int64_t to=d->dip_land; d->dip_v[0]=d->raw_last[0]; d->dip_v[1]=d->raw_last[1];
          if(to==MDJ_DIP_PHASE){                                                      /* (Q257) in phase: where the track will be when the fade-in begins, the hold and the
                                                                                    * zeros played on, wrapped into the loop as before 6h (a loop left meanwhile: no wrap) */
            to=d->clk.pos+(d->clk.rate_q32>0?(int64_t)(d->dip_hold+d->dip_zero)*d->clk.rate_q32:0);
            if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in){ int64_t a=(int64_t)d->loop_in<<32, L=((int64_t)d->loop_out<<32)-a; if(to>=a+L) to=a+(to-a)%L; } }
          d->sc_grab_pos+=to-d->clk.pos; d->clk.pos=to; }
        done+=got; if(!got&&!d->dip_hold) d->dip_hlen=0; continue; }
      else { uint32_t k=0, rcp=0xffffffffu/(uint32_t)d->dip_hlen; int16_t*o=out+done*2;   /* (the reciprocal once: no division a frame, 6h's check's note) */
        for(;k<chunk&&d->dip_hold;k++,d->dip_hold--){ int32_t g=32768-mdj_dip_sr((int64_t)(d->dip_hlen-d->dip_hold)<<32,d->dip_hlen,rcp);
          o[k*2]=(int16_t)((d->dip_v[0]*g)>>15); o[k*2+1]=(int16_t)((d->dip_v[1]*g)>>15); }
        for(;k<chunk&&d->dip_zero;k++,d->dip_zero--) o[k*2]=o[k*2+1]=0;
        if(d->dip_adv&&d->clk.rate_q32>0) d->clk.pos+=(int64_t)k*d->clk.rate_q32;   /* (SLIP's return: where the track would have been when the fade-in begins) */
        if(!d->dip_hold&&!d->dip_zero){ d->dip_hlen=0; d->dip_in=1; d->dip_land=d->clk.pos; }   /* the fade-in from where the clock stands */
        done+=k; continue; } }
    int64_t zfx=INT64_MIN;                                                            /* (6h) the loop's last frame, where its dip reaches zero (none: INT64_MIN) */
    if(d->loop_active && d->loop_out!=MDJ_NOCUE){
      int64_t out_fx=(int64_t)d->loop_out<<32, in_fx=(int64_t)d->loop_in<<32, len_fx=out_fx-in_fx;
      /* a position more than one loop length outside the loop is a relocation (search/seek), not a
       * wrap: leave the loop (points kept for reloop) instead of spiralling back one length per
       * block — that spiral cost a window re-centre per block on a real track (Addendum 27) */
      int pend=d->loop_pend==d->loop_in&&d->clk.pos<in_fx&&in_fx-d->clk.pos<=((int64_t)d->loop_pend_max<<32);   /* its in-point still ahead, set so (mdj_loop_arm,
                                                                                         * Addendum 75): played into, not jumped to, and not a relocation however short — a seek that lands
                                                                                         * within a beat before it too (PLAY in phase with SYNC moves the playhead up to half a beat) */
      if(!pend) d->loop_pend=MDJ_NOCUE;                                               /* reached (or the playhead went more than a beat back): an ordinary loop from here */
      if(!pend&&(d->clk.pos>=out_fx+len_fx||d->clk.pos+len_fx<in_fx)){ d->loop_active=0; }
      else {
        int64_t before=d->clk.pos; int dip=mdj_dip_loop(d)&&d->clk.rate_q32>0, jmp=0;
        if(d->clk.pos>=out_fx){ int64_t ov=d->clk.pos-out_fx;
          if(dip&&d->dip_first&&was_playing&&!mdj_deck_held(d)){                       /* (test player 6h) the first repeat after LOOP OUT with the playhead already past the
                                                                                    * end (LOOP.md §4): at once, the frame playing held and faded over 43 frames, 2 zeros, the loop
                                                                                    * from in + 33 frames of 44 with the fade-in (the overshoot carried: under a frame unquantized,
                                                                                    * as the CDJ's landing; QUANTIZE's end behind the playhead keeps the place in the beat) */
            if(done){ d->raw_last[0]=out[done*2-2]; d->raw_last[1]=out[done*2-1]; }
            int64_t land=in_fx+ov+((((int64_t)33*MDJ_DIP_N(d->rate?d->rate:44100u))<<32)/44); if(land>=out_fx) land=in_fx+(land-in_fx)%len_fx;
            mdj_dip_jump(d,44,2,0); d->clk.pos=land; jmp=1; }
          else { d->clk.pos=in_fx+ov; d->dip_in=(uint8_t)dip; if(dip) d->dip_land=in_fx; }    /* wrap, carrying the sub-frame overshoot (seamless at any rate); (6h) the next pass's fade-in; (A61) a loop too short to dip: a jump's fade-in still running ends here, its hard join kept (it faded every pass) */
          d->dip_first=0; }
        else if(!pend&&d->clk.pos<in_fx){ d->clk.pos=d->clk.rate_q32<0?out_fx-(in_fx-d->clk.pos):in_fx; }   /* reverse play loops backwards: in -> out */
        d->sc_grab_pos+=d->clk.pos-before;                                            /* the wrap moved the clock, not the hand: the scratch anchor moves with it (review finding 2: a loop shorter than half a revolution spun at 16x under the hand) */
        if(pj) d->pj_target+=d->clk.pos-before;                                       /* ... and the frame search's target, or a short loop would spin at 16x after it */
        if(jmp) continue;                                                             /* (the hold-and-fade first: above) */
        /* render exactly the output frames whose source position stays inside the loop */
        int64_t r=d->clk.rate_q32;
        if(r>0){ int64_t rem=out_fx-d->clk.pos; uint64_t to_out=(uint64_t)((rem+r-1)/r); if(to_out<chunk) chunk=(uint32_t)(to_out?to_out:1); }
        else if(r<0){ int64_t rem=d->clk.pos-in_fx; uint64_t to_in=(uint64_t)((rem-r)/(-r)); if(to_in<chunk) chunk=(uint32_t)(to_in?to_in:1); }
        if(mdj_dip_loop(d)) zfx=out_fx-((int64_t)1<<32);
      }
    }
    int64_t p_before=d->clk.pos;
    uint32_t got=mdj_clock_render(&d->clk,out+done*2,chunk);
    if(got&&d->clk.rate_q32>0&&(zfx!=INT64_MIN||d->dip_in)) mdj_dip_apply(d,out+done*2,got,p_before,d->clk.rate_q32,zfx);   /* (test player 6h) the loop's dip */
    if((d->touched||d->coast)&&d->scratch_model&&(got<chunk||(d->clk.pos==p_before&&d->clk.rate_q32!=0))) d->sc_stalled=1;   /* the audio could not follow the hand (window miss, the end, the hold at the start): the controller starts over there instead of chasing (review finding 6) */
    if(!got){ if(force) d->clk.playing=was_playing; memset(out+done*2,0,(n-done)*4); break; }
    done+=got;
    if(got<chunk){ memset(out+done*2,0,(n-done)*4); break; }   /* the engine stopped inside the chunk (a window miss or the end) and zero-filled
                                                                    * its part; calling it again at the same position would only miss again and count
                                                                    * a second underrun for the same silent period (Addendum 41) */
  }
  if(d->stut_out||!done||!was_playing){ d->raw_last[0]=d->raw_last[1]=0; } else { d->raw_last[0]=out[done*2-2]; d->raw_last[1]=out[done*2-1]; }   /* (6h: the frame a jump's
                                                                                    * hold-and-fade holds; silence while the deck stood) */
  /* reverse/stopped scratch: render() can't step backwards; handle sign by negative rate */
  if(force) d->clk.playing=was_playing; if(!d->clk.playing&&d->ramp_dir&&!(d->slip_paused&&d->ramp_dir<0)){ d->ramp_dir=0; d->ramp_q16=65536; }   /* (A61's third check, L-3) a stopped deck keeps no VINYL start or brake: one the track's end stopped in this render, or any stop since the last, ends here (a hot cue, CUE, LOAD LOCK, Pro DJ Link and the sync see it no more), but SLIP PAUSE's brake (PLAY there reads it, l.431-433; A62, A61's final check's L-1: a start there, which nothing reads, ends too) */
  if(pj){ int32_t g=d->pj_gain; for(uint32_t i=0;i<n;i++){ g=pj_still?(g>MDJ_PJ_FADE_OUT?g-MDJ_PJ_FADE_OUT:0):(g<32768-MDJ_PJ_FADE_IN?g+MDJ_PJ_FADE_IN:32768);
      if(i<done){ out[i*2]=(int16_t)((out[i*2]*g)>>15); out[i*2+1]=(int16_t)((out[i*2+1]*g)>>15); } }   /* (over the whole block: a window that cannot
                                                                    * fill renders nothing, and the search must still fade out and end) */
    d->pj_gain=g; d->pj_idle=d->pj_idle>0xffffffffu-n?0xffffffffu:d->pj_idle+n;
    if(pj_still&&!g&&d->pj_idle>=MDJ_PJ_HOLD) d->pj=0; }                      /* faded out, no count for 100 ms: paused as before */
  /* slip shadow clock: while diverged it advances at the pitch rate; otherwise it simply
   * follows the real clock, so cue/hot-cue/CALL relocations and nudges carry it along */
  if(d->slip){ if(d->slipping){ if(d->clk.playing||d->slip_paused) d->slip_pos += (int64_t)d->clk.pitch_q16 * d->clk.base_q16 * (int64_t)n; } else d->slip_pos=d->clk.pos; }   /* x base_q16: a 48 kHz
                                                                    * track's 2 s slip landed 0.16 s short, a 96 kHz one 1.08 s (Addendum 54 review, finding 3). It runs while the deck
                                                                    * plays or slip-pauses, not through a plain pause (Addendum 76 §2: in CDJ mode a pause during a slip is one; Addendum
                                                                    * 75 §7: no slip runs through a plain pause) */
  return done;
}
/* leaving a slip-diverging state: land where the track would have been */
static inline void mdj_slip_exit(mdj_deck_t*d){
  if(d->slip && d->slipping){                                            /* not a jump_gen bump: the shadow runs in rendered time, a rewind would land it early (Addendum 51 review) */
    int64_t to=d->slip_pos-(mdj_stretch_held_lag(d)<<32); if(to<0) to=0; /* rendered time is the CLOCK's: with the stretcher in, what is heard is its look-ahead
                                                                    * behind, so the return lands that much back — it skipped ~40 ms with MASTER TEMPO (Addendum 54 review) */
    d->sc_grab_pos+=to-d->clk.pos;                                     /* the return moved the clock, not the hand: a scratch going on keeps its anchor (review finding 3: a slip hot cue released under the hand was dragged back) */
    d->clk.pos=to; d->slipping=0;
    mdj_stretch_restart(d); }                                            /* like every other relocation: the stretcher's tail is audio from before the return */
  d->slip_paused=0;                                                      /* landing on the shadow ends a SLIP PAUSE by definition (never with slipping=0 and the flag set: PLAY would be swallowed) */
}
#endif
