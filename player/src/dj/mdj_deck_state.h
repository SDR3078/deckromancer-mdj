/* mdj_deck_state.h — the deck: what it knows (mdj_deck_t), made and let go; what it is doing just now; SEARCH, the
 * stretcher and the key shift set. A piece of mdj_deck.h, which alone includes it.
 *
 * Words that all the pieces use:
 *   frame          of the track, at its own sample rate. An output frame is the DAC's, at 44.1 kHz. A place in the
 *                  track is 32.32: frames, with 32 bits behind the point
 *   the clock      where the deck renders (clk.pos)
 *   the ear        which frame is heard. Without the stretcher that is the clock's (the DAC's queue comes on top:
 *                  lead). With MASTER TEMPO or KEY SHIFT the clock is up to 95 ms ahead: the stretcher's look-ahead
 *   the shadow     with SLIP on, the place where the track would be by now (slip_pos)
 *   a relocation   the deck goes elsewhere at once, and all that it held for the ear is dropped (mdj_deck_seek)
 *   the stutter    what a CDJ gives out in CDJ mode while it is paused: the last 13/75 s before the place, again and
 *                  again. P is that place, where the paused deck stands
 *   the silent stop  backwards the clock can come to the edge of what is decoded: the sound fades out, and the clock
 *                  is held there (mdj_engine.h)
 *   a slot         the decoded sound at a cue point, kept for a jump to it (mdj_pcm.h)
 *   S(x)           the curve by which the sound fades at a loop's turn, a jump and CUE: 3x^2 - 2x^3, x from 0 to 1
 *                  (mdj_deck_loops.h)
 *   a word         a variable of 32 bits that threads share without a lock: one of them alone writes it
 *                  (../common/mdj_thread.h) */

#ifndef MDJ_SCRATCH_DEFAULT
/* how a new deck follows the hand: by its place (mdj_jog). scratch_model=0 in the settings: by its speed */
#define MDJ_SCRATCH_DEFAULT 1
#endif
#define MDJ_HOTCUES 8
/* so many runs of one rate are kept of what went into the stretcher (mdj_kl_ahead). Its look-ahead covers two or three
 * pushes */
#define MDJ_KL_RUNS 8

/* what goes through the track there, each in its own way */
enum mdj_way_e {
  MDJ_WAY_CLOCK,  /* the clock, and so the ear: the tempo and the key, PITCH BEND, REV, SEARCH, a ramp */
  MDJ_WAY_SHADOW, /* SLIP's shadow: at the tempo alone in a slip, and with the clock otherwise */
  MDJ_WAY_LINE,   /* what BEAT SYNC holds to the master's beat: the clock, but in a ramp at the tempo already. The deck
                     is on that line when the ramp has been heard */
  MDJ_WAYS
};

#define MDJ_MEMCUES         32
/* SEARCH held: 4x through the track, either way (our choice). The decoder keeps up with that: a second of an MP3 takes
 * it 18.7 M instructions */
#define MDJ_SCAN_Q16        (4 << 16)
/* SEARCH on a paused deck (DECISIONS Q118): a press moves the playhead one step, as on a CDJ, and held for so many
 * output frames, 300 ms, it scans. A quick tap holds the button for 50 to 150 ms, and the driver's 30 ms and a late
 * pass of the main loop, up to 60, come on top: it is over before 250. Counted in frames that are rendered, so it makes
 * no difference how often the keys are looked at */
#define MDJ_SEARCH_HOLD     13230
/* the step: 1/150 s of the track, half a CD frame (294 frames at 44.1 kHz, 320 at 48) */
#define MDJ_SEARCH_STEP_DEN 150
/* THE FINE ADJUSTMENT of a loop's end (mdj_adjust_key), in SEARCH's steps. So many of them to a turn of the jog: 5 ms
 * of the track to a degree. LOOP IN goes so many either way at most, 0.4 s. The loop keeps so many, 13 ms. And after so
 * many output frames without a hand, 10 s, it is over */
#define MDJ_ADJUST_TURN     270
#define MDJ_ADJUST_IN_MOST  60
#define MDJ_ADJUST_LEAST    2
#define MDJ_ADJUST_IDLE     (10 * MDJ_OUT_RATE)
/* PITCH BEND: 4 % of the tempo for as long as the button is held (our choice) */
#define MDJ_BEND_Q16        2621
/* the track follows the platter at 7.99x at most, as on a CDJ (mdj_jog): 1598 degrees a second. DECISIONS Q178 */
#define MDJ_FOLLOW_MDPS     1598000
/* the frame search on a paused deck (pj, below), in output frames: the playhead closes in on the place that was asked
 * for with a time constant of 20 ms. When it stands there its sound fades out, and with no count for 100 ms the search
 * is over. After 1 s it is over anyway: the window may have nothing there. The fades: so much a frame, Q15 */
#define MDJ_PJ_TAU          882
#define MDJ_PJ_HOLD         4410
#define MDJ_PJ_GIVEUP       44100
#define MDJ_PJ_FADE_IN      128
#define MDJ_PJ_FADE_OUT     16
/* the CDJ's stutter in pause (mdj_stut_loop), measured on its own firmware (DECISIONS Q243). What repeats: 13 CD
 * frames, 13/75 s of the track, 7644 frames at 44.1 kHz. And in output frames: the silence between the cut and the
 * first repeat (the CDJ has 1176, but cuts 268 late on average, which makes 908); the silence before PLAY is heard; the
 * fade at CUE */
#define MDJ_STUT_CDFR       13
#define MDJ_STUT_GAP        908
#define MDJ_STUT_PLAYZ      12
#define MDJ_STUT_FADE       16
/* CDJ mode switched on while paused: 29.5 ms of silence, then the stutter. And a fast turn forwards: where the place
 * that sounds is MDJ_STUT_FAR steps of 1/150 s behind P, it jumps MDJ_STUT_JUMP of them on. (The CDJ did so at 59
 * to 62) */
#define MDJ_STUT_VGAP       1300
#define MDJ_STUT_FAR        60
#define MDJ_STUT_JUMP       40
/* the dip at a loop's turn (mdj_deck_loops.h; DECISIONS Q252). Its length: 1 ms of the track, 44 frames at 44.1 kHz.
 * The shortest loop that has one: 92.9 ms, in frames at 44.1 kHz. (On the CDJ one of 4107 frames had it and one of 3864
 * had not. But one of 3846, set by hand, had it too, which this misses) */
#define MDJ_DIP_N(rate)     ((int)((rate) / 1000u))
#define MDJ_DIP_MIN         4096u
/* a loop made shorter: before it jumps back, the CDJ fades the track for so many frames. 17, 18, 19 and 25 were
 * measured */
#define MDJ_DIP_PRE         18
/* in place of dip_land: that jump lands in phase, where its fade will have ended (QUANTIZE, with a beat grid) */
#define MDJ_DIP_PHASE       INT64_MIN
/* the soft edge of a jump that waited for its beat (mdj_jump_edge), in output frames: 1 ms down to silence before it,
 * and 1 ms up after it, as at a loop's turn */
#define MDJ_SEAM            44
/* a press so many ms after its moment still counts as on time, by what the DJ hears, as on a CDJ-2000NXS2 ... */
#define MDJ_LATE_MS         20
/* ... and hardly any where that moment was a half or a quarter of a beat beside the target's own place in the beat
 * (QUANTIZE BEAT VALUE). FINDINGS Addendum 107 §6 */
#define MDJ_LATE_PART_MS    5
/* a hot cue that lies so many ms before its beat, or less, counts as on it where a loop turns round (mdj_jump_in_loop):
 * one that was set by ear does. 4 ms were measured on a CDJ-2000NXS2 */
#define MDJ_CUE_EARLY_MS    20
/* from the finger on a button to the deck: the driver reads the buttons every 6 ms and wants the same twice, and the
 * reader looks every 4 (docs/HARDWARE-ABI.md) */
#define MDJ_PANEL_MS        11
/* output frames from the rendering to the ear: the buffer's 4 periods of 256 and half a one (mdj_deck_t.lead) */
#define MDJ_LEAD            1152
#define MDJ_JUMP_TEMPO      (65536 / 4) /* slower than this nothing waits: a beat would last for seconds */
#define MDJ_NO_JUMP         UINT32_MAX  /* for a number of frames: no jump there */

/* which jump waits (mdj_deck_t.jump.what): none; hot cue n as n + 1; RELOOP; BEAT JUMP; SLIP's way back to the track;
 * REV's turn, which is a jump on the spot */
enum { MDJ_JUMP_NONE = 0, MDJ_JUMP_RELOOP = MDJ_HOTCUES + 1, MDJ_JUMP_BEATS, MDJ_JUMP_SLIP, MDJ_JUMP_TURN };

/* which end of the loop the jog moves (mdj_deck_t.adjusts) */
enum mdj_adjust_e { MDJ_ADJUST_NONE = 0, MDJ_ADJUST_IN, MDJ_ADJUST_OUT };

/* a hot cue's button as its jump comes. HELD: a finger is on it. UP: it was let go with SLIP off, and the deck stays
 * with the cue, though SLIP may be on by then. UP_IN_SLIP: it was let go in SLIP, and the cue does not come any more */
enum { MDJ_PAD_HELD = 0, MDJ_PAD_UP, MDJ_PAD_UP_IN_SLIP };

/* BEAT LOOP's sizes in quarters of a beat: 1/4 1/2 1 2 4 8 16 32 beats, as on a CDJ */
static const int MDJ_LOOP_SIZES_Q[8] = {1, 2, 4, 8, 16, 32, 64, 128};
#define MDJ_LOOP_SIZES_N 8
#define MDJ_NOCUE        0xffffffffu
#define MDJ_POS_MAX      0x7fffffff /* the last frame that a track can have: the clock's 32.32 has a sign */
#define MDJ_NOWHERE      INT64_MIN  /* no place in a track, as 32.32 */
/* KEY SHIFT by n semitones, -12 to 12: 2^(n/12) in Q16 */
static const int32_t MDJ_SEMITONE_Q16[25] = {32768, 34716, 36781,  38968,  41285,  43740,  46341, 49097, 52016,
                                             55109, 58386, 61858,  65536,  69433,  73562,  77936, 82570, 87480,
                                             92682, 98193, 104032, 110218, 116772, 123715, 131072};

static inline int32_t mdj_key_q16(int semis) {
  if (semis < -12)
    semis = -12;
  if (semis > 12)
    semis = 12;
  return MDJ_SEMITONE_Q16[semis + 12];
}

typedef struct {
  mdj_clock_t clk;
  mdj_grid_t grid;
  uint32_t rate;
  /* the track's BPM x 100 in the library, which the screen shows (0: none). It stands in for a beat grid */
  uint32_t bpm100;
  /* the cue points */
  uint32_t cue;                  /* the CUE point */
  int cue_held;                  /* 1: CUE is held on the CUE point, and the deck plays from there for as long */
  uint32_t hot[MDJ_HOTCUES];     /* the hot cues, or MDJ_NOCUE */
  uint32_t hot_out[MDJ_HOTCUES]; /* a hot loop's end, or MDJ_NOCUE */
  uint8_t hot_rgb[MDJ_HOTCUES][3];
  uint8_t hot_has_rgb[MDJ_HOTCUES];
  /* the memory cues and loops, in the track's order */
  uint32_t mem_in[MDJ_MEMCUES], mem_out[MDJ_MEMCUES];
  int mem_n;
  /* 1: an active loop, which begins by itself as the playhead comes to it (mdj_active_loop_check) */
  uint8_t mem_active[MDJ_MEMCUES];
  /* their comments out of rekordbox, for the markers and the cue list ("": none). A marker shows 12 letters, of two
   * bytes at most */
  char mem_name[MDJ_MEMCUES][28];
  uint32_t al_jump_gen; /* jump_gen as the deck last played, or left a loop. Another: it was put elsewhere since */
  /* ... and how far the deck had come when BEAT SYNC put it back (mdj_sync_seek): an active loop that begins before
   * this has had its turn. 0: it was not put back */
  uint32_t al_from;
  /* the loop */
  uint32_t loop_in, loop_out; /* (loop_out MDJ_NOCUE: there is none) */
  uint32_t loop_cut;          /* by so much it was to be longer, but the track ends there (mdj_loop_ends) */
  int loop_active;
  /* where the loop begins that an AUTO LOOP button set, or gave its length: by this the button is lit, and pressed
   * again it leaves the loop */
  uint32_t auto_in;
  /* With QUANTIZE a new loop can begin on a beat that is still ahead. The music plays on into it: a jump there would
   * put the deck up to half a beat out of time. Until then this is that beginning (MDJ_NOCUE: nothing to wait for)
   * ... */
  uint32_t loop_pend;
  /* ... and so far before it the playhead may be: a beat, for QUANTIZE moves a place by half of one at most */
  uint32_t loop_pend_max;
  /* where the playhead stood as a button set this loop or made it shorter (32.32). The loop begins there, however far
   * behind the playhead it lies (mdj_loop_here). MDJ_NOWHERE: a render has seen to it */
  int64_t loop_at;
  /* where this pass ends, if not at loop_out: a loop that was made shorter behind the playhead with QUANTIZE plays the
   * beat out that runs before it goes back (mdj_loop_beat_end). 0: at loop_out */
  uint32_t loop_last;
  /* ... and where that pass has ended, once the clock has turned round: the ear is still in it (mdj_loop_end_heard). 0:
   * no such pass */
  uint32_t loop_ran;
  /* what the ear hears while the clock is in the loop's next pass already (mdj_loop_before): */
  /* the frame up to which the music played before the first pass of this loop, as it is now: its beginning, played
   * into; or the end of a longer pass */
  uint32_t loop_from;
  /* where the clock's pass has begun: loop_in, unless LOOP IN has moved that since (mdj_adjust_start) */
  uint32_t loop_began;
  uint8_t loop_since; /* how often the clock has turned round since (255: often) */
  /* the fine adjustment (mdj_adjust_key): */
  uint8_t adjusts; /* LOOP IN or LOOP OUT was pressed in the loop: the jog and SEARCH move that end of it */
  /* the platter is the loop's and not the music's. 2: a hand is on it. 1: until it stands. 0: it is the music's */
  uint8_t adjust_hand;
  uint32_t adjust_from; /* where that end was as it began */
  int32_t adjust_steps; /* ... and how many steps further on it is now */
  int32_t adjust_rest;  /* what the jog has turned short of a step: its counts, times MDJ_ADJUST_TURN */
  uint32_t adjust_idle; /* output frames since a hand was last there */
  /* SLIP */
  int slip;         /* it is on */
  int64_t slip_pos; /* the shadow, 32.32 */
  /* 1: the deck is elsewhere (a loop, a scratch, REV, a hot cue that is held), and the shadow runs on by itself. 0: it
   * goes with the clock */
  int slipping;
  /* 1: the DJ had stopped the deck when its track ended, or moved a stopped one to the end: CONTINUE does not go on
   * from there */
  int end_stopped;
  uint8_t from_end; /* a hand has taken the deck back from its track's end. In SLIP it does not slip: nothing runs on */
  /* SLIP PAUSE: PAUSE in VINYL mode with SLIP on. The deck is silent, or brakes, the shadow runs on, and PLAY goes on
   * from there */
  int slip_paused;
  /* 1: this PLAY began the slip, or a hot cue on a deck that stood, and nothing has been rendered since: a start that
   * BEAT SYNC times takes the shadow along (mdj_slip_sets_out) */
  int slip_at_play;
  int quantize;
  /* to what QUANTIZE puts a place: 0 the beat, 1 the half, 2 the quarter, 3 the eighth of one (QUANTIZE BEAT VALUE) */
  int quantize_beat;
  /* the platter */
  int vinyl; /* 1, VINYL mode: a hand on its top scratches. 0, CDJ mode: it always nudges */
  int touched;
  int32_t jog_vel_q16; /* the speed at which it drives the track, x nominal, Q16 */
  /* the nudge, as an addition to the factor 1.0 on the tempo, Q16 (mdj_nudge_rel_q16). Worked out at each read of the
   * jog and at each block (mdj_deck_nudge_eval). 0 on a paused deck, and under a hand that scratches */
  int32_t nudge_q16;
  mdj_nudge_t nudge; /* ... what it comes from: the reads that had counts */
  /* ... and how many output frames were rendered since the last read: between two reads that is its clock */
  uint32_t nudge_age;
  /* SEARCH scans, paused or not: -1 back, +1 forwards, at MDJ_SCAN_Q16. 0: it does not */
  int scan;
  /* the SEARCH button that is held: -1 back, +1 forwards, 0 none. On a paused deck it scans after MDJ_SEARCH_HOLD */
  int search_dir;
  uint32_t search_held; /* (output frames since the press, until it scans) */
  /* steps that were asked for and could not be made yet, for the stretcher still has something to play out. Below 0
   * back */
  int search_step;
  /* 1: the frame search goes to a step of SEARCH's, and PLAY plays from that step, the playhead there or not. 0: it
   * goes where the jog has put it, and PLAY plays from the playhead */
  int pj_land;
  int32_t bend_q16; /* PITCH BEND: +-MDJ_BEND_Q16 while it is held, beside the nudge; 0: it is not */
  /* 1: a nudge or PITCH BEND has moved the deck's beat since the main loop last looked (mdj_deck_own_timing). A hand
   * that scratches does not count */
  int own_timing;
  int master_tempo; /* MASTER TEMPO: the fader changes the tempo, and the key stays */
  /* KEY SHIFT in semitones, -12 to 12: the clock reads the track 2^(n/12) times as fast, and the stretcher takes the
   * tempo back */
  int key_shift;
  /* KEY SYNC: the main loop sets key_shift by the master's key (here it is for the screen) */
  int key_sync;
  /* the stretcher (mdj_keylock.h), which MASTER TEMPO and KEY SHIFT need */
  mdj_kl_t kl;
  int kl_ready;
  int16_t kl_src[8192 * 2]; /* what the clock renders for it */
  /* where the clock's last frame ends in its input, counted since it was last emptied. What was pushed after that,
   * while the deck stood, is silence */
  int64_t kl_real_end;
  /* how far the clock has gone in the track, 32.32: its own steps, forwards and back. No relocation is one, nor is a
   * loop's turn (mdj_deck_render_raw) */
  int64_t went;

  struct {
    int64_t end; /* where it ends, in the stretcher's input */
    /* how far each of them went in the track for a frame of it, 32.32 (enum mdj_way_e) */
    int64_t went[MDJ_WAYS];
    /* the stretcher's input in runs of one rate, the oldest first: up to 95 ms of it are still to be heard
     * (mdj_kl_ahead) */
  } kl_run[MDJ_KL_RUNS];

  int kl_runs;
  /* 1: the stretcher is empty and stands: the deck is paused, and what was rendered before has been heard. It begins
   * afresh at the clock as soon as the deck renders again (mdj_deck_render_stretch). DECISIONS Q140 */
  int kl_idle;
  int reverse;   /* REV: the deck plays backwards */
  int rev_asked; /* ... and what its key says. With QUANTIZE the two differ until the next mark (mdj_reverse) */
  /* ... and in SLIP REV is over by itself when the shadow comes to this place, 32.32 (mdj_rev_lets_go). MDJ_NOWHERE: it
   * is not counted yet */
  int64_t rev_end;
  int autoloop_i; /* BEAT LOOP's size: which of MDJ_LOOP_SIZES_Q */
  /* VINYL SPEED ADJUST: the deck brakes at PAUSE and under a hand that rests, and spins up at PLAY and when the hand
   * lets go. As on a CDJ the speed goes in a straight line. From the tempo to a stand or back it takes so many output
   * frames, at any tempo, and a part of the way takes its share of them. 0: at once. FINDINGS Addendum 80 §4 */
  int brake_frames, start_frames;
  /* what of it is on. 0, TOUCH and RELEASE: all of it. 1, TOUCH: not the start when the hand lets go. 2, RELEASE: not
   * the brake under a hand */
  int vsa_mode;
  /* the ramp of PLAY and PAUSE: a factor on the rate, and -1 while it brakes (the deck plays until it stands), +1 while
   * it spins up, 0 for none */
  int32_t ramp_q16;
  int ramp_dir;
  /* what a step of the ramp, or of the hand's brake, left over for the next one. Without it a ramp of 5.5 s would be
   * 0.8 % off, by its steps of 64 frames */
  int64_t ramp_rem, tb_rem;
  /* what the CDJ does around the hand (mdj_deck_jog.h; DECISIONS Q177): */
  /* the hand is off, and the platter still drives the track: -1 a backspin, +1 a spin forwards faster than the tempo.
   * 0: it does not (mdj_coast_check ends it) */
  int coast;
  /* ... the speed that it had at the last fresh count, x nominal, Q16, without a sign: from there the deck starts
   * again */
  int32_t coast_q16;
  /* 1: a hand rests on the platter of a deck that plays, and has not turned it yet: the deck brakes */
  int tb;
  int32_t tb_q16; /* ... its speed now, x nominal, Q16 */
  /* the platter's speed meter: every read's counts, the hand's too (mdj_nudge.h) */
  mdj_nudge_t plat;
  int64_t fol_rem;           /* what the limit of MDJ_FOLLOW_MDPS left over of the counts (mdj_jog) */
  uint32_t ticks_per_rev;    /* the jog's counts a turn */
  uint32_t platter_rpm_x100; /* 33.33 rpm is the platter's nominal speed, as on a CDJ */
  /* how the track follows the hand (mdj_jog): 1 by the platter's place, 0 by its speed alone. By its place: the hand's
   * speed is taken over sc_window counts, but over sc_tau_us at least and sc_tau_max_us at most, and what the track is
   * behind the hand it makes up within about sc_corr_us */
  int scratch_model;
  uint32_t sc_tau_us, sc_tau_max_us, sc_corr_us, sc_window;
  int64_t sc_plat; /* the counts since the hand came down */
  /* the clock's place from which they count, 32.32. When something else moves the clock, a loop's turn or SLIP's way
   * back, this moves as far: under the hand the track has gone on without a break */
  int64_t sc_grab_pos;
  int64_t sc_est_q16;   /* where the platter is by them, and between two of them: counts, Q16 */
  int32_t sc_vel_q16;   /* the hand's speed, x nominal, Q16 */
  uint32_t sc_jump_gen; /* jump_gen as the hand last moved the track: after a relocation it counts from there anew */
  /* 1: the clock could not follow the hand (the window had nothing, or the track was at its end): it counts from there
   * anew, and nothing is made up for */
  int sc_stalled;
  /* The frame search: on a paused deck in VINYL mode a turn of the rim, or a step of SEARCH, moves the playhead, 1.8 s
   * of the track a turn. The way there is heard as a short scrub, straight from the clock. The deck stays paused, and
   * CUE sets the CUE point where it ends */
  int pj; /* 1: it is on: the playhead is on its way, or has just come there */
  /* how loud it is, Q15: up within 6 ms as the playhead moves, down within 46 ms when it stands. So there is no click,
   * and the one frame that it stands on is not heard as a thump */
  int32_t pj_gain;
  /* where the playhead is to go, 32.32, within the track */
  int64_t pj_target;
  uint32_t pj_idle; /* output frames since the last count */
  uint32_t pj_gen;  /* jump_gen at its start: a relocation ends it */
  /* counts every change of a hot cue or a memory point: when it moves, the main loop has the list written to the
   * stick */
  uint32_t cue_gen;
  /* counts the relocations: a hot cue, CUE, CALL, RELOOP, BEAT JUMP, SEARCH. Not SLIP's way back. When it moves, the
   * audio thread takes back what is still queued, with audio_rewind=1 in the settings (app_audio.h) */
  uint32_t jump_gen;
  uint8_t slip_pad; /* SLIP: the hot cue whose button is held and which plays, n + 1. 0: none */
  /* ... and it plays up to this frame of the track, whatever the finger does then (mdj_pad_beats) */
  uint32_t slip_pad_end;
  /* ... and the frame whose sound its way back needs, asked for while it plays (mdj_pad_fetches). 0: none is */
  uint32_t pad_sound;
  /* 1: the last relocation left the deck's own beat running: a hot cue or RELOOP that waited for its place in the beat.
   * 0: it went at once where it was asked to, and the beat with it: the DJ's own timing (DECISIONS Q311). BEAT SYNC
   * asks, under the deck's lock, when jump_gen has moved */
  uint8_t jump_kept_beat;
  /* 1: the last relocation waited for its beat, or was BEAT SYNC's own (mdj_deck_skip, mdj_deck_seek_in_phase): it is
   * timed for the queue as it is, and its soft edge goes on from the last frame of it. So audio_rewind takes nothing
   * back */
  uint8_t jump_soft;
  /* output frames from the rendering to the ear, which the audio thread says (MDJ_LEAD until then): how late is a
   * press? (mdj_jump_in_time) */
  uint32_t lead;

  /* the jump that waits for its place in the beat (mdj_jump_ask), and its soft edge */
  struct {
    /* 1: one waits, or its edge still sounds, and the render goes through mdj_jump_render. A deck without one is asked
     * this alone */
    uint8_t busy;
    uint8_t what; /* what waits: hot cue n as n + 1, or one of MDJ_JUMP_* */
    uint8_t down; /* the edge: how far down the sound is, 0 (full) to MDJ_SEAM (silent) */
    uint8_t hand; /* 1: a hand came onto the platter meanwhile (VINYL), and holds the deck from the jump on (mdj_jog) */
    uint8_t pad;  /* its hot cue's button (MDJ_PAD_*) */
    uint8_t put_off; /* how often it was put off, for its sound was not there yet (mdj_jump_put_off) */
    /* 1: the frames that are rendered now are the last before it, and go straight on in the music where the stretcher's
     * sequence is played out (mdj_stretch_rest) */
    uint8_t straight;
    int16_t beats; /* BEAT JUMP: so many beats, back below 0 */
    /* the frame whose place in the beat counts: the cue, or the loop's beginning; and how many frames further on it
     * goes in, after a press just past the moment */
    uint32_t to, on;
    uint32_t sound; /* the frame whose sound has to be there (mdj_pcm_next) */
    uint32_t gen;   /* jump_gen at the press: after another relocation it does not come any more */
    /* the last render made one: at this output frame of it (MDJ_NO_JUMP: it made none), and which frame is heard from
     * there on (app_oc_period) */
    uint32_t at, landed;
    int64_t left; /* the music still to be heard before it, 32.32, by the deck's pace; below 0 after a late press ... */
    int64_t drift; /* ... and how much more of it has been heard than that says (mdj_jump_measure) */
  } jump;

  /* what BEAT SYNC needs of the deck (mdj_deck_sync.h): */
  /* 1: the main loop holds this deck to a master's beat (app_sync_drive). A start from a stand then waits until it has
   * been aimed */
  uint8_t follows;
  /* 1: in some block since the main loop last looked the deck did not run by itself (mdj_deck_by_itself), and its beat
   * is to be found again. (A touch can be over before the main loop comes by) */
  uint8_t strayed;
  uint8_t quiet_start; /* what comes after the silence (MDJ_QUIET_*) */
  /* output frames of silence still to come before the track goes on from where the clock stands. 0: none */
  uint32_t quiet;
  /* for how many frames of the last render the deck stood, if it kept such a silence; 0: it did not. For the output
   * clock (app_oc_period) */
  uint32_t quiet_was;
  /* the stutter in pause (mdj_stut_loop): */
  /* 1: paused by PAUSE, a tap of SEARCH or a turn of the jog. In CDJ mode that is heard. 0: the deck stands silent, on
   * a cue point or at the track's end */
  int stut;
  int stut_run; /* 1: it sounded in the last render, and its pass goes on. 0: a pass begins */
  /* where the pass is read, 32.32: from 13/75 s before P up to P, which is the clock's place */
  int64_t stut_rh;
  /* what the jog has turned short of a whole step, 32.32: P moves by whole steps of 1/150 s */
  int64_t stut_acc;
  uint32_t stut_gap; /* output frames of silence still to come before it begins */
  uint32_t stut_gen; /* jump_gen as the pass began: after a relocation the next one begins at once */
  /* output frames that were silent, for the window did not have them (for the tests and the log). Nobody is asked to
   * fetch them */
  uint32_t stut_miss;
  /* how much of CUE's fade is still to come, and of the silence before PLAY is heard; 1: the last mdj_deck_render_raw
   * gave the stutter; 1: the stretcher holds some of it, which goes when the stutter is over */
  uint8_t stut_fade, stut_zero, stut_out, kl_stut;
  /* 1: the deck stands silent on a cue point, after CUE, CALL, a preview or a load; or, silent as well, where it waits
   * for the master's beat (mdj_quiet_wait). Never together with stut. At the track's end both are 0 */
  uint8_t stut_cue;
  int16_t stut_hold[2], last_out[2]; /* what CUE's fade comes down from; the last frame that the deck gave out */
  /* the dip at a loop's turn, and the CDJ's jumps around loops (mdj_deck_loops.h). It is made on what the clock
   * renders, before the stretcher, by the place in the track */
  /* where the fade-in begins, 32.32: a loop's beginning, a jump's landing. dip_oz: a loop that is made shorter fades
   * before it jumps back, and this is the old end's silent frame, whose own dip goes into that fade (0: it had none) */
  int64_t dip_land, dip_oz;
  uint32_t dip_gen; /* jump_gen that all this belongs to: a relocation is a hard cut */
  uint8_t dip_in;   /* 1: the track fades in, the N - 1 frames from dip_land on */
  /* 1: LOOP OUT closed the loop with the playhead past its end already: its first turn is the CDJ's jump */
  uint8_t dip_first;
  /* a jump: of the dip_hlen frames in which the last value is held and faded so many are still to come, and then so
   * many of silence. dip_adv 1: the clock runs on meanwhile, to where the track would have been */
  uint8_t dip_hold, dip_hlen, dip_zero, dip_adv;
  /* ... and before them, for a loop that was made shorter, so many in which the track itself fades. After them the
   * clock goes to dip_land */
  uint8_t dip_pre;
  /* the value that is held; the last frame that the clock rendered (0: none) */
  int16_t dip_v[2], raw_last[2];
  /* the point on which CALL has stood the deck: PLAY from it starts without VINYL's ramp, as on a CDJ. MDJ_NOCUE: none.
   * DECISIONS Q251 */
  uint32_t call_cue;
} mdj_deck_t;

static inline void mdj_deck_init(mdj_deck_t *d, const int16_t *src, uint32_t frames, uint32_t rate, mdj_grid_t grid) {
  memset(d, 0, sizeof *d);
  mdj_clock_init(&d->clk, src, frames, rate);
  d->grid = grid;
  d->rate = rate;
  /* a loaded deck stands on its cue point. (With AUTO CUE off the load then has it play, or pause: mdj_stut_here) */
  d->cue = 1;
  d->loop_in = MDJ_NOCUE;
  d->loop_out = MDJ_NOCUE;
  d->loop_pend = MDJ_NOCUE;
  d->quantize = 1;
  d->vinyl = 1;
  d->stut_cue = 1;
  d->call_cue = MDJ_NOCUE;
  d->loop_at = MDJ_NOWHERE;
  d->rev_end = MDJ_NOWHERE;
  d->lead = MDJ_LEAD;
  d->jump.at = MDJ_NO_JUMP;
  d->jog_vel_q16 = 65536;
  d->nudge_q16 = 0;
  d->ticks_per_rev = 2048;
  d->platter_rpm_x100 = 3333;
  d->autoloop_i = 4;
  d->scratch_model = MDJ_SCRATCH_DEFAULT;
  d->sc_tau_us = 4000;
  d->sc_tau_max_us = 60000;
  d->sc_corr_us = 20000;
  d->sc_window = 16;
  for (int i = 0; i < MDJ_HOTCUES; i++) {
    d->hot[i] = MDJ_NOCUE;
    d->hot_out[i] = MDJ_NOCUE;
  }
  /* the stretcher works at the output's rate, whatever the track's is, for it gets what the clock renders */
  d->kl_ready = (mdj_kl_init(&d->kl, MDJ_OUT_RATE) == 0);
}

/* ---- what the pieces below say over and over ---- */
/* a loop runs */
static inline int mdj_deck_loops(const mdj_deck_t *d) {
  return d->loop_active && d->loop_out != MDJ_NOCUE;
}

/* a place outside a loop, brought into it by whole lengths: there it is the same place in the loop. In frames, or all
 * three as 32.32. (Asked first, for a division is dear) */
static inline int64_t mdj_loop_fold(int64_t at, int64_t in, int64_t len) {
  if (at >= in && at < in + len)
    return at;
  const int64_t into = (at - in) % len;
  return in + (into < 0 ? into + len : into);
}

/* the ramp of PLAY or PAUSE is over */
static inline void mdj_ramp_end(mdj_deck_t *d) {
  d->ramp_dir = 0;
  d->ramp_q16 = 65536;
}

static inline int32_t mdj_clock_bend(const mdj_deck_t *d); /* below */

/* how far the shadow goes with each of the clock's frames, 32.32: at the tempo, with a nudge or PITCH BEND in it. That
 * is the DJ's correction of the beat, for the track as well as for the music in front of it, as on a CDJ (FINDINGS
 * Addendum 107 §3f). In the stretcher the clock has to give more or less for a nudge, and the shadow goes with it */
static inline int64_t mdj_slip_rate(const mdj_deck_t *d) {
  return mdj_clock_frames(&d->clk, (int64_t)d->clk.pitch_q16 * (65536 + mdj_clock_bend(d)));
}

/* THE SHADOW RUNS ON by n of the clock's frames. It is the track, from where the music was as the slip began: a loop, a
 * hot cue, REV, a hand or SLIP PAUSE took the deck away. Nothing else that the deck does in front of it touches it, no
 * spin-up either, as on a CDJ */
static inline void mdj_slip_runs_on(mdj_deck_t *d, uint32_t n) {
  d->slip_pos += mdj_slip_rate(d) * n;
}

/* A SLIP IS OVER, and the deck stays where it is: nothing runs on behind it, and the next slip begins from here. (The
 * deck goes back to the shadow: mdj_slip_exit) */
static inline void mdj_slip_over(mdj_deck_t *d) {
  d->slipping = 0;
  d->slip_paused = 0;
  d->slip_pad = 0;
  d->rev_end = MDJ_NOWHERE; /* (REV slips anew with the next one) */
  d->slip_pos = d->clk.pos;
}

/* how fast the clock reads the track for the stretcher, Q16: with MASTER TEMPO at the key alone, for the stretcher
 * makes the tempo, and without it at the tempo and the key. (At a tenth of the tempo and below:
 * mdj_deck_render_stretch) */
static inline int32_t mdj_stretch_clock(const mdj_deck_t *d) {
  const int32_t key = mdj_key_q16(d->key_shift);
  const int32_t rate = d->master_tempo ? key : (int32_t)(((int64_t)d->clk.pitch_q16 * key) >> 16);
  return rate < 1024 ? 1024 : rate;
}

/* the jump that waits is not to come any more. A key says so that turns the deck round or takes it elsewhere. The
 * render would see it by itself (mdj_jump_waits), but two such keys can come between two renders */
static inline void mdj_jump_drop(mdj_deck_t *d) {
  d->jump.what = MDJ_JUMP_NONE;
  d->jump.hand = 0;
}

/* gives the stretcher's memory back, 73 KB: before a deck is let go or made anew */
static inline void mdj_deck_free(mdj_deck_t *d) {
  if (d->kl_ready)
    mdj_kl_free(&d->kl);
  d->kl_ready = 0;
}

/* below: how far the clock is ahead of the ear ... */
static inline int64_t mdj_deck_stretch_lag(const mdj_deck_t *d);
/* ... and as the shadow counts it, also while the stretcher is not listened to */
static inline int64_t mdj_stretch_held_lag(const mdj_deck_t *d);

/* The stretcher is about to be emptied, and what the clock had rendered into it will never be heard. The shadow has
 * counted that, and gives it back here: else SLIP would come back that much too late */
__attribute__((noinline, unused)) static void mdj_slip_unrender(mdj_deck_t *d) {
  if (!d->slipping)
    return;
  const int64_t to = d->slip_pos - mdj_stretch_held_lag(d);
  d->slip_pos = to < 0 ? 0 : to;
}

/* A slip begins, and the stretcher may still hold music that went backwards, in REV. The track goes forwards from the
 * frame that is heard: so for the shadow that music goes forwards too, and it stands as much further on */
__attribute__((noinline, unused)) static void mdj_slip_forwards(mdj_deck_t *d) {
  const int64_t lag = mdj_stretch_held_lag(d);
  for (int i = 0; i < d->kl_runs; i++) {
    int64_t *const went = &d->kl_run[i].went[MDJ_WAY_SHADOW];
    if (*went < 0)
      *went = -*went;
  }
  d->slip_pos += mdj_stretch_held_lag(d) - lag;
}

/* the stretcher emptied: after a relocation, SLIP's way back, or when the sound begins to go through it. Its input
 * counts from 0 again, and the runs with it */
__attribute__((noinline, unused)) static void mdj_stretch_restart(mdj_deck_t *d) {
  if (d->kl_ready)
    mdj_kl_reset(&d->kl);
  d->kl_real_end = 0;
  d->kl_runs = 0;
  d->kl_stut = 0;
  d->loop_from = d->loop_began = d->loop_in; /* (nothing of an earlier pass is still to be heard) */
  d->loop_since = 0;
}

/* what was pushed into the stretcher up to `end`: so far did each go for a frame of it. A new run, or the last one gets
 * longer. When all places are taken the oldest goes */
static inline void mdj_kl_run_add(mdj_deck_t *d, int64_t end, const int64_t *went) {
  int n = d->kl_runs, same = n > 0;
  for (int i = 0; same && i < MDJ_WAYS; i++)
    same = d->kl_run[n - 1].went[i] == went[i];
  if (same) {
    d->kl_run[n - 1].end = end;
    return;
  }
  if (n == MDJ_KL_RUNS) {
    n--;
    memmove(d->kl_run, d->kl_run + 1, sizeof d->kl_run[0] * (MDJ_KL_RUNS - 1));
  }
  d->kl_run[n].end = end;
  memcpy(d->kl_run[n].went, went, sizeof d->kl_run[0].went);
  d->kl_runs = n + 1;
}

/* how far has it gone since a place in the stretcher's input (Q16), in the track, 32.32? Below 0: back. (What is older
 * than all the runs counts as the oldest of them) */
__attribute__((noinline, unused)) static int64_t mdj_kl_ahead(const mdj_deck_t *d, int64_t place_q16,
                                                              enum mdj_way_e way) {
  const int64_t from = place_q16 >> 16;
  int64_t sum = 0, rate = 0, hi = mdj_kl_avail(&d->kl);
  for (int i = d->kl_runs - 1; i >= 0 && hi > from; i--) {
    const int64_t begins = i > 0 ? d->kl_run[i - 1].end : from, lo = begins > from ? begins : from;
    rate = d->kl_run[i].went[way];
    sum += (hi - lo) * rate;
    hi = lo;
  }
  return sum - ((place_q16 & 0xffff) * rate >> 16);
}

/* THE DJ'S OWN TIMING: with a nudge or PITCH BEND he has put the deck's beat where it is, by ear. BEAT SYNC then keeps
 * the master's tempo and lets the beat be, until he presses SYNC again (DECISIONS Q311). Called where it happens, under
 * the deck's lock. A hot cue or RELOOP says it by jump_kept_beat instead. Halving a loop does not count, though it may
 * move the beat: a loop beside the beat is put right as it is left */
static inline void mdj_deck_own_timing(mdj_deck_t *d) {
  d->own_timing = 1;
}

/* the platter drives the track (VINYL): a hand is on it, or it still spins after one */
static inline int mdj_deck_held(const mdj_deck_t *d) {
  return d->vinyl && (d->touched || d->coast);
}

/* A slip lasts as long as something holds it: a loop, the button of a hot cue, REV, SLIP PAUSE, a hand; or a jump that
 * waits, which brings the deck back or somewhere else */
static inline int mdj_slip_held(const mdj_deck_t *d) {
  return d->loop_active || d->slip_pad || d->reverse || d->slip_paused || mdj_deck_held(d) ||
         d->jump.what != MDJ_JUMP_NONE;
}

/* the frame search is on: the deck is paused, nobody scratches or holds SEARCH, and there was no relocation since */
static inline int mdj_pj_on(const mdj_deck_t *d) {
  return d->pj && !d->clk.playing && !mdj_deck_held(d) && !d->scan && d->pj_gen == d->jump_gen;
}

/* the stutter sounds: paused in CDJ mode, and nothing else is heard (SEARCH, a frame search that VINYL mode left
 * behind, SLIP PAUSE) */
static inline int mdj_stut_sounds(const mdj_deck_t *d) {
  return d->stut && !d->vinyl && !d->clk.playing && !d->scan && !d->pj && !d->slip_paused;
}

/* BEAT SYNC times the deck: what comes after a silence (quiet_start; mdj_deck_sync.h says it of each) */
enum mdj_quiet_e { MDJ_QUIET_AIM_SKIP = 0, MDJ_QUIET_AIM_PLAY, MDJ_QUIET_AIM_LOOP, MDJ_QUIET_PLAY, MDJ_QUIET_SPIN };

static inline void mdj_quiet_none(mdj_deck_t *d) {
  d->quiet = 0;
  d->quiet_start = 0;
}

/* the deck stands, and will start by itself: it waits for the master's beat */
static inline int mdj_deck_waits(const mdj_deck_t *d) {
  return d->quiet && d->quiet_start >= MDJ_QUIET_PLAY && !d->clk.playing;
}

/* ... in a slip from before that start: PLAY in a loop after SLIP PAUSE. The track behind it does not wait */
static inline int mdj_slip_waits(const mdj_deck_t *d) {
  return d->slipping && !d->slip_at_play && mdj_deck_waits(d);
}

/* HAS THE DECK PLAYED ITS TRACK THROUGH, and nobody stopped it? For the DJ it plays, and has nothing left: CUE goes
 * back to the CUE point, and from SEARCH back, and from a hand that turns the platter back, it plays on by itself. The
 * lights are those of a deck that plays. As on a CDJ (FINDINGS Addendum 107 §3h) */
static inline int mdj_deck_at_end(const mdj_deck_t *d) {
  return !d->clk.playing && !d->end_stopped && !d->stut && !d->stut_cue && d->clk.pos >= mdj_clock_end(&d->clk);
}

/* the deck plays, or it waits for the beat, or its track is over. For the DJ all that is the same: CUE and CALL do as
 * on one that plays */
static inline int mdj_deck_goes(const mdj_deck_t *d) {
  return d->clk.playing || mdj_deck_waits(d) || mdj_deck_at_end(d);
}

/* the deck stands, and nothing is under way: no ramp, no hand, no spin, no search, no SLIP PAUSE, no stutter, no start
 * that BEAT SYNC has timed. Only then the panel's refresh rate is measured once more (mdj_fb_refresh_retry in mdj_fb.h;
 * DECISIONS Q202) */
static inline int mdj_deck_still(const mdj_deck_t *d) {
  return !d->clk.playing && !d->quiet && !d->ramp_dir && !d->touched && !d->tb && !d->coast && !d->pj && !d->scan &&
         !d->search_step && !d->slip_paused && !mdj_stut_sounds(d);
}

/* has the DJ stopped this deck? That is not the same as "it does not play": a deck that brakes still sounds, and so
 * does a preview. Whoever starts a deck unasked, or lets the next track go on for this one, asks here. FINDINGS
 * Addendum 100 §17 */
static inline int mdj_deck_stopped(const mdj_deck_t *d) {
  return !d->clk.playing || d->ramp_dir < 0 || d->cue_held;
}

/* the deck plays the track backwards: REV while it plays, or SEARCH back, paused or not. (REV turns SEARCH round as
 * well.) Not the platter, and not a step of SEARCH or a frame search. The main loop asks it for the decoder's priority
 * (mdj_decprio.h; DECISIONS Q221) */
static inline int mdj_deck_back(const mdj_deck_t *d) {
  int dir = d->scan ? d->scan : d->clk.playing;
  return !mdj_deck_held(d) && (d->reverse ? dir > 0 : dir < 0);
}

/* the frame search goes `by` further on, 32.32, and begins at the playhead if it is not on. 0: not now. The stretcher
 * still plays out what was rendered before the pause, 95 ms at most, and that is to be heard before the scrub, not
 * after it */
__attribute__((noinline, unused)) static int mdj_pj_move(mdj_deck_t *d, int64_t by) {
  if (!mdj_pj_on(d)) {
    if (d->kl_ready && (d->master_tempo || d->key_shift) && mdj_kl_heard(&d->kl) < d->kl_real_end)
      return 0;
    /* (it begins) */
    d->pj = 1;
    d->pj_gain = 0;
    d->pj_target = d->clk.pos;
    d->pj_gen = d->jump_gen;
  }
  int64_t t = d->pj_target + by, lo = (int64_t)1 << 32,
          hi = d->clk.src_frames > 4 ? (int64_t)(d->clk.src_frames - 3) << 32 : lo;
  d->pj_target = t < lo ? lo : t > hi ? hi : t;
  d->pj_idle = 0;
  return 1;
}

/* so many steps of SEARCH's, 32.32. REV turns them round, as it turns a scan */
__attribute__((noinline, unused)) static int64_t mdj_search_step(const mdj_deck_t *d, int steps) {
  return ((int64_t)(d->rate ? d->rate : 44100) << 32) / MDJ_SEARCH_STEP_DEN * (d->reverse ? -steps : steps);
}

/* P goes `by` further on, 32.32, and the deck is paused with the stutter: a tap of SEARCH, the jog's whole steps. The
 * pass that sounds goes on to the new P, or ends at once when P is behind it (mdj_stut_loop). It is no relocation: the
 * stretcher, the shadow and the sound kept at the cue points stay as they are. DECISIONS Q245 */
__attribute__((noinline, unused)) static void mdj_stut_move(mdj_deck_t *d, int64_t by) {
  int64_t t = d->clk.pos + by, lo = (int64_t)1 << 32,
          hi = d->clk.src_frames > 4 ? (int64_t)(d->clk.src_frames - 3) << 32 : lo;
  d->clk.pos = t < lo ? lo : t > hi ? hi : t;
  d->stut = 1;
  d->stut_cue = 0;
  /* (back inside the loop: its first turn will be an ordinary one) */
  if (d->dip_first && (d->loop_out == MDJ_NOCUE || d->clk.pos < ((int64_t)d->loop_out << 32)))
    d->dip_first = 0;
}

/* the sound ends here: the next render fades the last frame out over MDJ_STUT_FADE frames (mdj_stut_pre), as the CDJ
 * does at CUE */
static inline void mdj_sound_ends(mdj_deck_t *d) {
  if (!d->last_out[0] && !d->last_out[1])
    return;
  d->stut_fade = MDJ_STUT_FADE - 1;
  d->stut_hold[0] = d->last_out[0];
  d->stut_hold[1] = d->last_out[1];
}

/* the deck stands on a cue point, silent */
static inline void mdj_stands_on_cue(mdj_deck_t *d) {
  d->stut = 0;
  d->stut_cue = 1;
  d->stut_gap = 0;
  d->stut_acc = 0;
}

/* ... after CUE: in CDJ mode the sound is faded out, in VINYL mode it is cut */
static inline void mdj_stut_cue(mdj_deck_t *d) {
  mdj_stands_on_cue(d);
  if (!d->vinyl)
    mdj_sound_ends(d);
}

/* the deck is paused by PAUSE: in CDJ mode a silence comes, and then the stutter */
static inline void mdj_stands_paused(mdj_deck_t *d) {
  d->stut = 1;
  d->stut_cue = 0;
  d->stut_run = 0;
  d->stut_acc = 0;
  d->stut_gap = MDJ_STUT_GAP;
  d->stut_zero = 0;
}

/* paused where the deck stands, so that it stutters: a tap of SEARCH on a cue point, or a load without AUTO CUE. (On a
 * CDJ a deck stands silent only where CUE or AUTO CUE has put it.) DECISIONS Q249 */
static inline void mdj_stut_here(mdj_deck_t *d) {
  d->stut = 1;
  d->stut_cue = 0;
  d->stut_run = 0;
  d->stut_acc = 0;
}

static inline void mdj_slip_back(mdj_deck_t *d); /* below */

static inline void mdj_quiet_aim(mdj_deck_t *d, enum mdj_quiet_e how); /* below */

/* an end of the loop that runs is in the DJ's hand */
static inline int mdj_adjusts(const mdj_deck_t *d) {
  return d->adjusts && mdj_deck_loops(d) && d->clk.playing && !d->slip_paused;
}

/* below: it goes so many steps on, or back */
__attribute__((noinline, unused)) static void mdj_adjust_by(mdj_deck_t *d, int steps);

/* SEARCH pressed (dir -1 back, +1 forwards) or let go (0). A deck that plays scans for as long as it is held. A paused
 * one goes one step at once and scans when it is held for MDJ_SEARCH_HOLD (mdj_deck_render_part counts). In VINYL mode
 * the step is a frame search, in CDJ mode P moves. A step that cannot be made yet is made by the first block that can,
 * though the button may be up by then: a tap is a step. DECISIONS Q118. While an end of the loop is in his hand, a
 * press is a step of that, and nothing more */
static inline void mdj_search(mdj_deck_t *d, int dir) {
  if (!dir) {
    const int ran = d->scan && d->clk.playing;
    d->search_dir = 0;
    d->scan = 0;
    d->search_held = 0;
    if (ran)
      mdj_quiet_aim(d, MDJ_QUIET_AIM_PLAY);
    return;
  }
  if (mdj_adjusts(d)) {
    mdj_adjust_by(d, dir);
    return;
  }
  /* (what waited was SLIP's way back, or a hot cue in its place: back now) */
  mdj_jump_drop(d);
  if (d->slipping && !mdj_slip_held(d))
    mdj_slip_back(d);
  if (mdj_deck_at_end(d)) {
    if (d->reverse ? dir < 0 : dir > 0) /* (further on there is nothing) */
      return;
    d->clk.playing = 1;
  }
  d->search_dir = dir;
  d->search_held = 0;
  if (d->clk.playing) {
    d->scan = dir;
    d->search_step = 0;
    return;
  }
  d->scan = 0;
  if (!d->vinyl) {
    /* CDJ mode, on a cue point: the first tap only begins the stutter, and P stays */
    if (d->stut_cue)
      mdj_stut_here(d);
    else
      /* CDJ mode, paused: P goes one step, and the stutter follows */
      mdj_stut_move(d, mdj_search_step(d, dir));
    return;
  }
  /* (VINYL mode: silent, but should CDJ mode be switched on, it stutters) */
  d->stut = 1;
  d->stut_cue = 0;
  if (!d->search_step && mdj_pj_move(d, mdj_search_step(d, dir)))
    d->pj_land = 1;
  else if (d->search_step > -8 && d->search_step < 8)
    d->search_step += dir;
}

/* the sound goes through the stretcher: MASTER TEMPO or KEY SHIFT is on. Not while a hand scratches or a frame search
 * runs: there each count is to be heard at once */
__attribute__((noinline, unused)) static int mdj_deck_on_stretch(const mdj_deck_t *d) {
  return (d->master_tempo || d->key_shift) && d->kl_ready && !mdj_deck_held(d) && !mdj_pj_on(d);
}

static inline int64_t mdj_loop_before(const mdj_deck_t *d, int64_t back); /* below */

/* The clock runs in a loop, and the deck lands on `to`, the frame that is heard, 32.32. That can be one of the passes
 * before, or the music before the first of them: then the deck plays into the loop once more (loop_pend), or the longer
 * pass out that the loop had before it was made shorter (loop_last) */
static inline int64_t mdj_loop_land_heard(mdj_deck_t *d, int64_t to) {
  const int64_t one = (int64_t)1 << 32, in = d->loop_in * one, out = d->loop_out * one, began = d->loop_began * one;
  if (d->clk.pos < began || d->clk.pos >= out)
    return to;
  if (d->reverse || to >= out)
    return mdj_loop_fold(to, in, out - in);
  const int64_t back = to < began ? (began - to + one - 1) / one : 0; /* in whole frames, up */
  const int64_t heard = back ? mdj_loop_before(d, back) * one + (back * one - (began - to)) : to;
  if (heard < in) {
    d->loop_pend = d->loop_in;
    d->loop_pend_max = (uint32_t)((in - heard) / one + 1);
  } else if (heard >= out && heard < d->loop_ran * one)
    d->loop_last = d->loop_ran;
  return heard;
}

/* The deck plays, and its sound is to leave the stretcher (a hand on the platter, MASTER TEMPO off, KEY SHIFT to 0), or
 * the stretcher is to begin afresh. Up to 95 ms are in it that the clock has rendered and nobody has heard. So the
 * clock goes back to the frame that is heard, by the stretcher's exact place (mdj_kl_heard). Else the track would skip
 * ahead by that much, and a synced mix would be off by it. In a loop the place stays in the loop, for it may have
 * turned round since. The shadow gives back what it has counted. On a paused deck the clock has rendered nothing, and
 * only the shadow is put right.
 * To be called before the change, while the deck still says how the stretcher's input was made */
static inline void mdj_stretch_land(mdj_deck_t *d) {
  /* (before the clock moves) */
  mdj_slip_unrender(d);
  if (d->kl_ready && (d->master_tempo || d->key_shift) && d->clk.playing) {
    int64_t to = d->clk.pos - mdj_kl_ahead(d, mdj_kl_heard(&d->kl) * 65536, MDJ_WAY_CLOCK);
    if (mdj_deck_loops(d))
      to = mdj_loop_land_heard(d, to);
    to = mdj_clock_within(&d->clk, to);
    /* (that was no hand: the scratch goes on from there) */
    d->sc_grab_pos += to - d->clk.pos;
    d->clk.pos = to;
  }
  /* (the shadow goes with the clock) */
  if (d->slip && !d->slipping)
    d->slip_pos = d->clk.pos;
  mdj_stretch_restart(d);
}

/* THE TRACK IS OVER FOR THE CLOCK, BUT NOT YET FOR THE EAR: the stretcher still plays its last 95 ms at most. A key
 * that would do something with a deck that plays finds one: the clock goes back to the frame that is heard. So it does
 * when the clock is within `room` frames of the end, where a loop would find none */
static inline void mdj_deck_still_heard(mdj_deck_t *d, uint32_t room) {
  const int over = mdj_deck_at_end(d) && mdj_kl_heard(&d->kl) < d->kl_real_end;
  const int near = d->clk.playing && d->clk.pos > mdj_clock_end(&d->clk) - ((int64_t)room << 32);
  if (!mdj_deck_on_stretch(d) || (!over && !near))
    return;
  d->clk.playing = 1;
  d->clk.ended = 0;
  mdj_stretch_land(d);
}

/* (to be called before MASTER TEMPO or KEY SHIFT is changed) */
static inline void mdj_stretch_reset(mdj_deck_t *d) {
  mdj_stretch_land(d);
}

static inline void mdj_jump_moved(mdj_deck_t *d); /* below */

/* MASTER TEMPO on or off. The stretcher begins afresh: what it holds was rendered for the other */
__attribute__((noinline, unused)) static void mdj_master_tempo(mdj_deck_t *d, int on) {
  on = on && d->kl_ready;
  if (on == d->master_tempo)
    return;
  mdj_stretch_reset(d);
  d->master_tempo = on;
  mdj_jump_moved(d);
}

/* KEY SHIFT in semitones, -12 to 12 */
__attribute__((noinline, unused)) static void mdj_key_shift_set(mdj_deck_t *d, int semis) {
  if (semis < -12)
    semis = -12;
  if (semis > 12)
    semis = 12;
  if (!d->kl_ready)
    semis = 0;
  const int other_path = (semis != 0) != (d->key_shift != 0) && !d->master_tempo;
  if (other_path)
    mdj_stretch_reset(d);
  d->key_shift = semis;
  if (other_path)
    mdj_jump_moved(d);
}
