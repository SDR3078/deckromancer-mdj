/* app_walk.h — TRACK SEARCH and CONTINUE: along the list that the loaded track came from.
 * A piece of app_load.h, which alone includes it, and whose head says which thread runs what.
 *
 * The list is the one the loaded track was picked from, whatever the browser shows meanwhile: all the tracks of its
 * library, in the order in which they stand, or a playlist. A track that cannot be played is passed over. One that is
 * found bad at once (app_ld_refused) leaves the deck as it is. An MP3 is known to be bad only once it loads, and that
 * load has taken the old track off the deck.
 *
 * A step is one track. The main loop makes one a pass, so a row of bad ones never holds it up, and a load runs on its
 * own thread. The keys wait meanwhile, for the track that is found. A walk ends with a track that loads, or with a
 * message: at the list's end, or after MDJ_WALK_MAX tracks. It ends without one of its own where something else says
 * why: a pick from the browser, a pulled stick, LOAD LOCK, another player that does not answer. DECISIONS Q305 */

#define MDJ_WALK_MAX 50 /* a stick whose files are gone has thousands of rows */

/* the row of a track in its library's order as it stands, -1 without one */
static int app_track_row(const mdj_lib_t *L, uint32_t id) {
  for (uint32_t i = 0; i < L->n; i++)
    if (L->t[i].id == id)
      return (int)i;
  return -1;
}

/* the entry of the playlist a walk goes to: the nearest past its place, in its direction. While it has no place yet,
 * the entry of the track it begins at, the first where the list holds it twice. 0 without one */
static const mdj_plentry_t *app_walk_entry(const mdj_lib_t *L, const app_walk_t *w) {
  const mdj_plentry_t *best = 0;
  for (uint32_t i = 0; i < L->nple; i++) {
    const mdj_plentry_t *p = &L->ple[i];
    if (p->playlist_id != w->list)
      continue;
    if (!w->placed) {
      if (p->track_id == w->id && (!best || p->idx < best->idx))
        best = p;
    } else if (w->dir > 0) {
      if (p->idx > w->entry && (!best || p->idx < best->idx))
        best = p;
    } else if (p->idx < w->entry && (!best || p->idx > best->idx))
      best = p;
  }
  return best;
}

/* moves a walk on to the next track of its list. 1: *t is it; 0: the list ends there, or does not hold the track it
 * stood at, for another library has come; -1: an entry of the playlist whose track the library does not have */
static int app_walk_on(app_t *a, app_walk_t *w, const mdj_track_t **t) {
  const mdj_lib_t *L = w->remote ? &a->lnk.rlib : &a->nav.lib;
  if (!w->id || !(w->remote ? a->lnk.have_rlib : a->nav.have_lib))
    return 0;
  int row;
  if (w->mode == MDJ_BR_PLAYLIST) {
    const mdj_plentry_t *at = w->placed ? 0 : app_walk_entry(L, w);
    if (!w->placed && !at)
      return 0;
    if (at)
      w->entry = at->idx;
    w->placed = 1;
    const mdj_plentry_t *to = app_walk_entry(L, w);
    if (!to)
      return 0;
    w->entry = to->idx;
    w->id = to->track_id;
    row = app_track_row(L, w->id);
    if (row < 0)
      return -1;
  } else {
    row = app_track_row(L, w->id);
    if (row < 0)
      return 0;
    row += w->dir;
    if (row < 0 || row >= (int)L->n)
      return 0;
    w->id = L->t[row].id;
  }
  *t = &L->t[row];
  return 1;
}

/* back to where the loaded track began, which is where AUTO CUE put it. A deck that does not play then stands on its
 * cue point, silent and with CUE lit, as a load leaves it, if that is still the point that AUTO CUE set. Under the
 * lock. DECISIONS Q244 */
MDJ_NEEDS_DECK_LOCK
static void app_track_restart(app_t *a) {
  mdj_deck_t *d = a->dk.deck;
  const int waits = app_sync_waits(a);
  const int stands = !d->clk.playing && !d->slip_paused && !waits;
  fprintf(stderr, "track search: to the track's start\n");
  if (stands && a->cfg.set.auto_cue && a->trk.ts_start == d->cue)
    mdj_stut_cue(d);
  mdj_deck_search(d, a->trk.ts_start);
  a->net.wait.by_us = 0;
  /* (it was about to play: its start is timed anew) */
  if (waits)
    mdj_quiet_over(d);
  app_sync_start(a, APP_START_TRACK); /* (a synced deck that plays goes on on the beat) */
}

/* no track is left that plays. What is on the deck stays; TRACK SEARCH back goes to its start, as at the first track of
 * a list */
static void app_walk_end(app_t *a, const app_walk_t *w) {
  if (w->dir < 0 && !w->emptied) {
    pthread_mutex_lock(&a->dk.mx);
    if (a->dk.deck)
      app_track_restart(a);
    pthread_mutex_unlock(&a->dk.mx);
  }
  if (!w->passed) {
    if (w->dir > 0)
      fprintf(stderr, "%s\n",
              w->show ? "track search: no next track in its list" : "end of track: nothing to continue with");
    return;
  }
  fprintf(stderr, "list: %d track(s) passed over, none of them plays\n", w->passed);
  char m[48];
  snprintf(m, sizeof m,
           w->passed < MDJ_WALK_MAX ? "NO MORE TRACKS THAT CAN BE PLAYED" : "%d TRACKS IN A ROW CANNOT BE PLAYED",
           w->passed);
  app_toast(a, m);
  if (w->passed < MDJ_WALK_MAX)
    return;
  a->load.rest = *w; /* (TRACK SEARCH pressed again goes on from here: app_walk_begin) */
  a->load.rest_load = a->dk.load_gen;
}

/* one step of the walk that is under way: 1, a track was asked for. The main loop, without the deck lock */
static int app_walk_step(app_t *a) {
  app_walk_t w = a->load.walk;
  if (!w.dir)
    return 0;
  const mdj_track_t *t = 0;
  const int found = w.passed < MDJ_WALK_MAX ? app_walk_on(a, &w, &t) : 0;
  if (found < 0) {
    w.passed++;
    a->load.walk = w;
    return 0;
  }
  a->load.walk.dir = 0; /* (what follows brings it back where the track is bad: app_ld_bad) */
  int asked = 0;
  if (!found)
    app_walk_end(a, &w);
  else {
    if (w.show)
      fprintf(stderr, "track search: %s '%s'\n", w.dir < 0 ? "previous" : "next", t->title);
    else
      fprintf(stderr, "end of track (play mode CONTINUE): next is '%s'\n", t->title);
    /* (from the loaded track's library, whatever source the browser is on) */
    asked = app_load_for(a, &w, t, w.remote) == 0;
  }
  app_ld_await(a);
  return asked;
}

/* begins a walk at the loaded track, with its first step at once. TRACK SEARCH after a walk that gave up begins where
 * that one stood. The keys and the jog wait from here on, so that no cue point is set on a deck that is about to go.
 * The deck's screen comes up with TRACK SEARCH's key, and not again with each load of the walk: the DJ may be in the
 * browser by then, looking for another track */
static int app_walk_begin(app_t *a, int dir, int play, int show) {
  app_walk_t w = {.dir = dir,
                  .play = play,
                  .show = show,
                  .remote = a->trk.track_remote,
                  .mode = a->trk.ts_mode,
                  .list = a->trk.ts_pl,
                  .id = a->trk.cur_track_id};
  const app_walk_t *rest = &a->load.rest;
  if (show && rest->dir == dir && a->load.rest_load == a->dk.load_gen) { /* (the same way, from the same track) */
    w.id = rest->id;
    w.entry = rest->entry;
    w.placed = rest->placed;
  }
  a->load.rest.dir = 0;
  a->load.walk = w;
  app_ld_await(a);
  const int asked = app_walk_step(a);
  if (show && (asked || a->load.walk.dir))
    a->ui.screen = SCREEN_DECK;
  return asked;
}

/* once a pass: a walk's next step, and what follows a track's end. With CONTINUE the next one of its list is loaded and
 * played. With SINGLE the deck stays at the end, and so does one that the DJ had stopped. 1: a track was asked for */
MDJ_TAKES_DECK_LOCK
static int app_track_ended(app_t *a) {
  if (app_walk_step(a))
    return 1;
  /* (a pick's sample rate is being read, or it waits for a save, or a walk is under way: the end waits. The track that
   * comes takes this one's place, and where none comes, CONTINUE goes on then. Begun here, its load would push out the
   * DJ's pick as the newer one) */
  if (a->load.ld_chk || a->load.walk.dir)
    return 0;
  int ended = 0;
  pthread_mutex_lock(&a->dk.mx);
  /* the decoder has met the track's end before the one that the source had promised, as with an MP3 whose last frames
   * do not decode. The clock ends there, as at any end. Else the deck would stand at the window's edge, miss every
   * period, and keep the decoder in a hurry for nothing */
  if (a->dk.deck && a->dec.win.total > 2 && a->dec.win.total < a->dk.deck->clk.src_frames)
    mdj_deck_shorter(a->dk.deck, a->dec.win.total);
  /* (one that the DJ had stopped has rolled to its end: nobody asked for another track. FINDINGS Addendum 100 §17) */
  if (a->dk.deck && a->dk.deck->clk.ended) {
    a->dk.deck->clk.ended = 0;
    ended = !a->dk.deck->end_stopped;
  }
  pthread_mutex_unlock(&a->dk.mx);
  if (!ended)
    return 0;
  if (a->cfg.set.play_mode != 0) {
    fprintf(stderr, "end of track (play mode SINGLE)\n");
    return 0;
  }
  return app_walk_begin(a, 1, 1, 0);
}

/* TRACK SEARCH, two buttons of the MDJ-900. Forward: the next track in the loaded one's list. Back: the start of this
 * track, where AUTO CUE put it; within 3 s of that start the track before it, as a CD player does. The track is loaded
 * as the browser loads one, LOAD LOCK and all, and plays if the deck does as its old track goes (app_ld_begin). Called
 * under the lock, which it lets go for the walk */
MDJ_NEEDS_DECK_LOCK
static void app_track_search(app_t *a, int dir) {
  mdj_deck_t *d = a->dk.deck;
  if (!d)
    return;
  if (dir < 0 && mdj_pos(d) >= a->trk.ts_start + 3 * a->trk.rate) {
    app_track_restart(a);
    return;
  }
  pthread_mutex_unlock(&a->dk.mx);
  app_walk_begin(a, dir, 0, 1);
  pthread_mutex_lock(&a->dk.mx);
}
