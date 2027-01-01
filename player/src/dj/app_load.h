/* app_load.h — the stick's writes, and the track: read, taken over, let go, and followed by the next one.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * Threads: the main loop's, but for two jobs. app_ld_thread, app_ld_job and what they call (app_auto_cue, app_ld_stop,
 * app_ld_gone) read a track, on the loader thread. app_save_job and what it calls (app_save_files, app_save_settings,
 * app_stick_back) write to the stick, on a thread of its own. Where no thread can start the main loop does it.
 * The deck is written under its lock: a function here takes it itself, or says that its caller holds it. */
#ifndef APP_LOAD_H
#define APP_LOAD_H

/* in this order; each uses what stands above it */
#include "app_save.h"    /* the stick's writes */
#include "app_loadjob.h" /* a track unloaded; the job that reads one */
#include "app_loader.h"  /* a load begun, taken over, asked for */
#include "app_walk.h"    /* TRACK SEARCH and CONTINUE */

#endif
