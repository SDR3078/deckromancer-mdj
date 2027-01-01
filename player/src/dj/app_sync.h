/* app_sync.h — what the keys do to the deck, BEAT SYNC, and the network: Pro DJ Link and the LINK port.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * Threads: the main loop's. app_sync_step runs once a pass and takes the deck lock itself; the others run under it
 * where they say so. The 1 ms reader runs some of this under the lock too (app_rd_step, app_input.h): the keys that
 * touch nothing but the deck (act_deck_key, and what that calls: tests/reach_check.py follows it), and with them
 * app_key_deck_only, app_key_is and app_pad_logical_b. The job that reads a track calls app_cue_frames_of on the deck
 * it builds (app_load.h). The beat thread and the LINK file service run nothing of this: they are in mdj_plnet.h and
 * mdj_link.h. */
#ifndef APP_SYNC_H
#define APP_SYNC_H

/* in this order; each uses what stands above it */
#include "app_pads.h"     /* the fader, the pads, a changed setting */
#include "app_beatsync.h" /* SYNC, MASTER, KEY SYNC; a start that waits for the beat */
#include "app_prolink.h"  /* what we tell the network, and what comes in */
#include "app_simcdj.h"   /* the simulator's CDJ */
#include "app_beatpost.h" /* our own beats for the others */
#include "app_syncstep.h" /* the network step, once a pass */
#include "app_keys.h"     /* what each key does (act_key) */

#endif
