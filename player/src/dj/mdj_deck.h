/* mdj_deck.h — the deck: what the keys and the platter do to the track, as on a CDJ-2000NXS2, and the sound that comes
 * out.
 *
 * The deck stands between the keys and the audio thread, and mdj_deck_t holds all that it knows. A key, a turn of the
 * platter or BEAT SYNC changes that. The audio thread asks for the next period of sound, 256 frames as a rule
 * (mdj_deck_render). The main loop, the 1 ms reader and the audio thread are all at it, each with the deck's lock.
 * After mdj_deck_init nothing here allocates, waits, or asks the system for anything, and it is all whole numbers
 * (SAFETY D5).
 *
 * What the keys do:
 *   PLAY/PAUSE     The CUE point stays where it is. In CDJ mode a paused deck is heard: the last 13/75 s before the
 *                  place, again and again (mdj_stut_loop). In VINYL mode it is silent, and with SLIP the track runs on
 *                  behind it
 *   CUE            Playing: back to the CUE point, and stand there, silent. Paused: the CUE point is set here, on the
 *                  beat with QUANTIZE. Standing on it: plays for as long as it is held
 *   HOT CUE        Empty: stores the place, on the beat with QUANTIZE, or the loop that runs. Set: jumps there and
 *                  plays. SHIFT with it deletes it
 *   LOOP IN, OUT   A loop from here to there, on the beat with QUANTIZE. AUTO LOOP and BEAT LOOP make one of so many
 *                  beats. One that begins a little further on is played into. Each turn dips for 2 ms, as on the CDJ
 *   RELOOP/EXIT    Out of the loop that runs, or back into the last one
 *   BEAT JUMP      So many beats on, or back
 *   CALL           Stands the deck on the next memory point or the one before, silent, and that is the CUE point then.
 *                  While a loop plays, the two buttons halve and double it
 *   SLIP           Behind a loop, a scratch, REV or a hot cue that is held the track runs on, and the deck comes back
 *                  to where it would have been
 * With QUANTIZE on and a beat grid, a deck that plays does not jump at once. A hot cue, RELOOP, BEAT JUMP and SLIP's
 * way back wait until the music stands in its beat as the target does in its own, so the beat runs on (mdj_jump_ask in
 * mdj_deck_beat.h; DECISIONS Q310).
 *
 * The platter (mdj_deck_jog.h): in CDJ mode, and on the rim in VINYL mode, it bends the tempo for as long as it turns
 * (mdj_nudge.h). A hand on its top in VINYL mode holds the track as it holds a record: forwards, backwards, or still. A
 * spin that is let go plays out before the deck starts again. On a paused deck the jog looks for a place, frame by
 * frame.
 *
 * BEAT SYNC works out in the main loop where the deck is to be, and when (app_beatsync.h). The deck's part is to skip
 * there, or to start after a silence that is counted in frames (mdj_deck_sync.h).
 *
 * The words that its pieces use, the clock, the ear, the shadow, a relocation, P, stand explained at the head of
 * mdj_deck_state.h: begin there. */
#ifndef MDJ_DECK_H
#define MDJ_DECK_H
#include "mdj_engine.h"
#include "mdj_keylock.h"
#include "mdj_cues.h"
#include "mdj_nudge.h"
#include "../common/mdj_text.h"
#include <stdio.h>

/* in eight pieces; each uses what stands above it */
#include "mdj_deck_state.h"     /* what it knows (mdj_deck_t), SEARCH, the stretcher */
#include "mdj_deck_beat.h"      /* its place in the beat; a jump that waits for it */
#include "mdj_deck_transport.h" /* PLAY/PAUSE, CUE, the hot cues */
#include "mdj_deck_cues.h"      /* the list of cue points */
#include "mdj_deck_loops.h"     /* the loops, and SLIP switched */
#include "mdj_deck_sync.h"      /* what BEAT SYNC does to it */
#include "mdj_deck_jog.h"       /* the hand on the platter; REV, BEAT JUMP, BEAT LOOP */
#include "mdj_deck_render.h"    /* its sound, a period at a time */

#endif
