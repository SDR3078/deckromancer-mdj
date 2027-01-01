/* app_screen.h — the screen: the covers, the frame's way to the panel, the screens and the lights, and the records made
 * of them.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * Threads: the main loop's, all of it. The deck is copied under its lock and drawn from the copy, without it
 * (app_deck_snap). Which LEDs are to be lit is worked out under the lock, and the 1 ms reader writes them
 * (app_rd_dev_led, app_input.h). The per-frame record reads single words that the other threads count in (g_fr_dec,
 * g_fr_au, g_fr_ru: mdj_player.c). Each has one writer, but for the longest render, which the main loop takes by an
 * exchange. */
#ifndef APP_SCREEN_H
#define APP_SCREEN_H

/* in this order; each uses what stands above it */
#include "app_cover.h"  /* the covers; the frame's way to the panel */
#include "app_report.h" /* the diagnostics and the per-frame record */
#include "app_draw.h"   /* the screens, the jog's display, the LEDs */

#endif
