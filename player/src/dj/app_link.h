/* app_link.h — LINK, the other player's stick: its library fetched and kept, and the two sources; and the browser's
 * keys and knob.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * USB and LINK pick the source that the browser shows (app_src), and nothing else ever changes it. The other player's
 * library is fetched, parsed and sorted by a job (app_link_job), and the main loop takes the result (app_link_poll). A
 * player that falls silent is asked whether it is there, and only without an answer the link is lost (app_link_auto).
 * DECISIONS Q274
 *
 * Threads: the main loop's, without the deck lock: the browser and the libraries are its own, and no other thread reads
 * them. Three things run elsewhere. app_link_job, with app_link_room, is the LINK job's thread, and touches a->lnk.lj
 * and that job's words alone. app_link_wait is called by the LINK client, on whatever thread reads through it, and does
 * its work on the main thread only. app_mp3_stop is asked by the thread that searches through a file, which is the
 * loader's. */
#ifndef APP_LINK_H
#define APP_LINK_H

/* ---------- LINK: the other player's stick ---------- */
/* the player whose library is shown is asked whether it is there after so much silence (app_link_auto). The link layer
 * forgets it after as long (MDJ_LINK_PEER_GONE_US) */
#define MDJ_LINK_LOST_US  10000000
#define MDJ_LINK_RETRY_US 5000000 /* app_link_auto starts a job this often at most */
/* the network's step while the main loop waits for a load: this often at most (app_link_wait) */
#define MDJ_LINK_PUMP_US  100000
/* BACK held for so long goes to the deck's screen from anywhere in the browser (app_input_drain). DECISIONS Q284 */
#define MDJ_BACK_HOLD_US  1000000

/* the browser at the top of the source that it shows, on its categories. The index of a playlist (MDJ_BROWSE_MAX
 * entries) stays for the next one: app_browse_open allocates it once */
static void app_browse_reset(app_t *a, int remote) {
  uint32_t *keep = a->nav.br.idx;
  memset(&a->nav.br, 0, sizeof a->nav.br);
  a->nav.info_ok = 0;
  a->nav.br.idx = keep;
  a->nav.br.rows = 18;
  a->nav.br.sort = a->cfg.set.browse_sort & 3;
  a->nav.br.remote = remote;
  a->nav.br.mode = MDJ_BR_TOP;
  if (remote)
    snprintf(a->nav.br.remote_name, sizeof a->nav.br.remote_name, "%s",
             a->lnk.peer_name[0] ? a->lnk.peer_name : "player");
  a->nav.br_art_id = 0;
  a->nav.br_art_ok = 0;
}

/* a library's rows in the browser's order; lib_srt and rlib_srt say which one each library is in. Sorted without the
 * deck lock: under it, the sort of the other player's library outlasted the sound in the buffer, seen on the second
 * unit. FINDINGS Addendum 96 §6 */
static void app_lib_sorted(app_t *a, int remote) {
  uint8_t *s = remote ? &a->lnk.rlib_srt : &a->nav.lib_srt;
  int want = a->nav.br.sort & 3;
  if ((remote ? a->lnk.have_rlib : a->nav.have_lib) && *s != want) {
    mdj_lib_sort(remote ? &a->lnk.rlib : &a->nav.lib, want);
    *s = (uint8_t)want;
  }
}

/* a library cut short (mdj_library.h's limits, or a damaged file) is said once as it loads: in the log, and with `show`
 * on the screen. How much is missing then stays on the browser's screens (mdj_browse_of, app_info_lines). Counts only:
 * no name of the library goes into the log */
static void app_lib_left_say(app_t *a, const mdj_lib_t *L, int show) {
  const mdj_lib_left_t *x = &L->left;
  if (!x->broken && !x->tracks && !x->playlists && !x->entries && !x->names && !x->covers)
    return;
  fprintf(
      stderr,
      "library: cut short: left out %u of %u tracks, %u of %u playlists, %u of %u playlist entries, %u artists, albums and keys, %u covers; %u table(s) broken off\n",
      x->tracks, L->n + x->tracks, x->playlists, L->npl + x->playlists, x->entries, L->nple + x->entries, x->names,
      x->covers, x->broken);
  char m[48];
  if (show && mdj_lib_left_text(L, m, sizeof m))
    app_toast(a, m);
}

/* opens the playlist on the browser's row, from app_input_drain, without the deck lock: its index is made entry by
 * entry, in a block that is allocated the first time and then kept. 1: opened */
static int app_browse_open(app_t *a) {
  if (!a->nav.br.idx) {
    uint32_t *x = calloc(MDJ_BROWSE_MAX, sizeof *x);
    if (!x) {
      fprintf(stderr, "browse: no memory for a playlist's list\n");
      return 0;
    }
    a->nav.br.idx = x;
  }
  if (!mdj_browse_open_selected(&a->nav.br, app_lib(a)))
    return 0;
  uint32_t of = mdj_browse_of(&a->nav.br, app_lib(a));
  if (of)
    fprintf(stderr, "browse: a playlist of %u entries: %u of them are listed\n", of, (unsigned)MDJ_PLAYLIST_SHOWN);
  return 1;
}

enum { LJ_OK = 1, LJ_FAIL, LJ_SAME }; /* the job's result, lj.st. LJ_SAME: the library is the one that we have */

enum { LJ_ROOM = -1, LJ_NO_ROOM = -2 }; /* the main loop's answer to lj.asks */

/* why the job runs: the DJ pressed LINK; a silent player is asked whether it is there; a player is heard at last */
enum { LJ_WHY_USER = 0, LJ_WHY_PROBE, LJ_WHY_HEARD };

#define MDJ_LINK_PDB     "PIONEER/rekordbox/export.pdb"
/* about 1.5 KB a track in a big library, so more than the 4,096 tracks need that the parser takes */
#define MDJ_LINK_PDB_MAX (8u << 20)

/* the main loop's answer when the job asks for room (lj.asks): it alone knows what else is in memory, and can give the
 * 3-band waveform up. The cue points that are set count here, not all nine: this is for the seconds of a fetch */
static void app_link_answer(app_t *a) {
  const int asks = MDJ_LOAD(a->lnk.lj.asks);
  if (asks <= 0)
    return;
  uint32_t cf[MDJ_PCM_NCUE];
  int points = 0;
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck)
    app_cue_frames_of(a->dk.deck, cf, &points);
  pthread_mutex_unlock(&a->dk.mx);
  MDJ_STORE(a->lnk.lj.asks, app_ram_fit(a, (uint64_t)asks, points, MDJ_BRIEF_RAM) ? LJ_ROOM : LJ_NO_ROOM);
}

/* (the job's) is there room for the other player's library: `size` bytes in /tmp, which is RAM (MDJ_LINK_PDB_MAX at
 * most), and what is made of them? */
static int app_link_room(app_t *a, int64_t size) {
  MDJ_STORE(a->lnk.lj.asks, (int)(size + (int64_t)MDJ_LIB_RAM_MAX));
  while (MDJ_LOAD(a->lnk.lj.asks) > 0 && !mdj_job_stopped(&a->lnk.ljob)) {
    /* (in a simulation without a thread for the job) */
    if (pthread_equal(pthread_self(), a->proc.main_th))
      app_link_answer(a);
    else
      usleep(2000);
  }
  return MDJ_LOAD(a->lnk.lj.asks) == LJ_ROOM;
}

/* the LINK library job. It asks the other player for the size and the date of its export.pdb. Where they are those of
 * the copy that we have, that is all. Else it fetches the file into /tmp, which is RAM on the unit, and parses and
 * sorts it into lj.lib. The copy in a->lnk.rlib may be on the screen meanwhile: it stays until the main loop puts the
 * new one in its place. lj.noans: there was no answer at all, which is not a refusal */
static void *app_link_job(void *arg) {
  app_t *a = arg;
  int st = LJ_FAIL;
  int64_t t0 = mdj_now_us();
  a->lnk.lj.msg = "LINK: NO LIBRARY ON THE OTHER PLAYER";
  int sr = mdj_link_stat(a->lnk.lj.ip, mdj_link_client_port, MDJ_LINK_PDB, &a->lnk.lj.size, &a->lnk.lj.mt);
  a->lnk.lj.noans = sr == -2;
  if (a->lnk.lj.noans)
    a->lnk.lj.msg = "LINK: THE OTHER PLAYER DOES NOT ANSWER";
  if (sr == 0) {
    if (a->lnk.lj.size > MDJ_LINK_PDB_MAX)
      a->lnk.lj.msg = "LINK: LIBRARY TOO BIG";
    else if (a->lnk.lj.have_prev && a->lnk.lj.prev_ip == a->lnk.lj.ip && a->lnk.lj.prev_mt == a->lnk.lj.mt &&
             a->lnk.lj.prev_size == a->lnk.lj.size)
      st = LJ_SAME;
    else if (!app_link_room(a, a->lnk.lj.size))
      a->lnk.lj.msg = "LINK: NO MEMORY FOR ITS LIBRARY";
    else {
      a->lnk.lj.bytes = mdj_link_fetch(a->lnk.lj.ip, mdj_link_client_port, MDJ_LINK_PDB, a->lnk.lj.path,
                                       MDJ_LINK_PDB_MAX, &a->lnk.ljob.cancel);
      if (a->lnk.lj.bytes <= 0)
        a->lnk.lj.msg = "LINK: LIBRARY FETCH FAILED";
      else {
        int k = mdj_lib_load(&a->lnk.lj.lib, a->lnk.lj.path);
        unlink(a->lnk.lj.path);
        if (k > 0) {
          mdj_lib_sort(&a->lnk.lj.lib, a->lnk.lj.sort);
          st = LJ_OK;
        } else {
          /* (a library with no tracks is freed too: it held its tables) */
          mdj_lib_free(&a->lnk.lj.lib);
          a->lnk.lj.msg = "LINK: BAD LIBRARY";
        }
      }
    }
  }
  a->lnk.lj.us = mdj_now_us() - t0;
  a->lnk.lj.st = st;
  mdj_job_done(&a->lnk.ljob);
  return 0;
}

/* takes the LINK job's result, once a pass, also while a track loads. 1: a library to browse; -1: it failed; 0: nothing
 * has ended. Without the deck lock. What follows depends on why the job ran:
 *   - the DJ pressed LINK: the source's top, and a message;
 *   - a silent player was asked. No answer: LINK LOST, and both the library and the source stay. An answer proves that
 *     it is there, and nothing changes, but for a library that is another one;
 *   - a player is heard at last: its library, at the source's top. */
MDJ_TAKES_DECK_LOCK
static int app_link_poll(app_t *a) {
  if (!a->lnk.ljob.running)
    return 0;
  int why = a->lnk.lj.why;
  /* (the message stands for as long as it takes) */
  if (mdj_job_busy(&a->lnk.ljob)) {
    app_link_answer(a);
    if (why != LJ_WHY_PROBE && app_ui_ms(a) + 300 > a->ui.toast_until_ms)
      app_toast(a, "LINK: LOADING LIBRARY...");
    return 0;
  }
  /* (after the join, the job's fields are ours) */
  mdj_job_join(&a->lnk.ljob);
  int st = a->lnk.lj.st;
  if (st == LJ_FAIL) {
    if (why == LJ_WHY_PROBE) {
      /* (each silence is said once, by what was answered) */
      int say = !a->lnk.link_said;
      a->lnk.link_said = 1;
      if (a->lnk.lj.noans && a->lnk.have_rlib && a->lnk.lj.ip == a->lnk.rlib_ip && !a->lnk.link_lost) {
        a->lnk.link_lost = 1;
        a->lnk.link_want = 1;
        a->lnk.link_said = 0;
        app_toast(a, "LINK LOST");
        fprintf(stderr, "link: %s has been silent %d s and does not answer: LINK LOST (the source stays LINK)\n",
                a->lnk.lj.name, MDJ_LINK_LOST_US / 1000000);
      } else if (a->lnk.lj.noans)
        fprintf(stderr, "link: %s is silent and does not answer (no longer the player whose stick we browse)\n",
                a->lnk.lj.name);
      else if (say)
        fprintf(stderr, "link: %s is silent but answered: %s\n", a->lnk.lj.name, a->lnk.lj.msg);
      return -1;
    }
    /* a refusal, no library, or one too big or bad: LINK asks again, the player by itself does not */
    a->lnk.link_msg = a->lnk.lj.msg;
    if (!a->lnk.lj.noans)
      a->lnk.link_want = 0;
    if (why == LJ_WHY_USER || !a->lnk.lj.noans) {
      app_toast(a, a->lnk.lj.msg);
      fprintf(stderr, "link: %s's library: %s\n", a->lnk.lj.name, a->lnk.lj.msg);
    }
    return -1;
  }
  /* (the copy that it replaces is freed after the lock) */
  mdj_lib_t old = a->lnk.rlib;
  int had = st == LJ_OK && a->lnk.have_rlib, lost = a->lnk.link_lost, show = why != LJ_WHY_PROBE || st == LJ_OK || lost;
  /* (the job has sorted it in the browser's order of then. app_lib_sorted, below, does it again only where the DJ has
   * changed that meanwhile) */
  pthread_mutex_lock(&a->dk.mx);
  if (st == LJ_OK) {
    a->lnk.rlib = a->lnk.lj.lib;
    memset(&a->lnk.lj.lib, 0, sizeof a->lnk.lj.lib);
    a->lnk.have_rlib = 1;
    a->lnk.rlib_ip = a->lnk.lj.ip;
    a->lnk.rlib_mtime = a->lnk.lj.mt;
    a->lnk.rlib_size = a->lnk.lj.size;
    a->lnk.rlib_srt = (uint8_t)a->lnk.lj.sort;
  }
  a->lnk.link_lost = 0;
  a->lnk.link_want = 0;
  a->lnk.link_msg = 0;
  pthread_mutex_unlock(&a->dk.mx);
  if (a->nav.browse_remote && show) {
    /* the source's top */
    app_browse_reset(a, 1);
    snprintf(a->nav.br.remote_name, sizeof a->nav.br.remote_name, "%s", a->lnk.lj.name);
    app_lib_sorted(a, 1);
    /* the browser shows it, unless the DJ has gone to another screen meanwhile */
    if (why == LJ_WHY_USER && a->ui.screen == a->lnk.lj.screen)
      a->ui.screen = SCREEN_BROWSE;
  }
  /* (after the lock: mem_str opens a file, and that allocates) */
  if (st == LJ_OK)
    fprintf(stderr, "link: library of %s: %lld bytes in %.2f s, %u tracks, %u playlists%s\n", a->lnk.lj.name,
            (long long)a->lnk.lj.bytes, a->lnk.lj.us / 1e6, a->lnk.rlib.n, a->lnk.rlib.npl, mem_str());
  else if (why == LJ_WHY_PROBE) {
    if (!a->lnk.link_said)
      fprintf(stderr, "link: %s is silent but answered: its library unchanged\n", a->lnk.lj.name);
    a->lnk.link_said = 1;
  } else
    /* LJ_SAME */
    fprintf(stderr, "link: library of %s unchanged since our copy (%u tracks): not fetched again\n", a->lnk.lj.name,
            a->lnk.rlib.n);
  if (had)
    mdj_lib_free(&old);
  /* (not where the DJ has gone to USB meanwhile) */
  if (show && a->nav.browse_remote)
    app_toast(a, "LINK: THE OTHER PLAYER'S STICK");
  if (st == LJ_OK)
    app_lib_left_say(a, &a->lnk.rlib, show && a->nav.browse_remote);
  return 1;
}

/* starts the LINK job for the player at ip; name is for the log. 0: started; -1: it cannot be. The simulator waits for
 * it right here, so that every run is the same; the job has its thread there too, for TSan to look at the hand-over.
 * Without the deck lock */
MDJ_TAKES_DECK_LOCK
static int app_link_start(app_t *a, uint32_t ip, const char *name, int why) {
  /* (one at a time: a second request refused) */
  if (a->lnk.ljob.running) {
    if (why == LJ_WHY_USER)
      app_toast(a, "LINK: LOADING LIBRARY...");
    return 0;
  }
  if (!ip) {
    if (why == LJ_WHY_USER)
      app_toast(a, "NO PLAYER ON THE LINK PORT");
    return -1;
  }
  memset(&a->lnk.lj, 0, sizeof a->lnk.lj);
  a->lnk.lj.ip = ip;
  a->lnk.lj.why = why;
  snprintf(a->lnk.lj.name, sizeof a->lnk.lj.name, "%s", name && name[0] ? name : "the other player");
  a->lnk.link_try_us = app_now(a);
  a->lnk.lj.have_prev = a->lnk.have_rlib;
  a->lnk.lj.prev_ip = a->lnk.rlib_ip;
  a->lnk.lj.prev_mt = a->lnk.rlib_mtime;
  a->lnk.lj.prev_size = a->lnk.rlib_size;
  a->lnk.lj.screen = a->ui.screen;
  a->lnk.lj.sort = a->nav.br.sort & 3;
  /* (/tmp is RAM on the unit, and the file goes as soon as it is parsed) */
  int pl = snprintf(a->lnk.lj.path, sizeof a->lnk.lj.path, "%s/mdj_link_export.pdb",
                    a->simu.sim && a->simu.shots ? a->simu.shots : "/tmp");
  /* (only a path given with --shots can be that long) */
  if (pl < 0 || pl >= (int)sizeof a->lnk.lj.path) {
    app_toast(a, "LINK: CANNOT START");
    return -1;
  }
  /* (no thread could start: refused on the unit, done here in the simulator) */
  if (!mdj_job_start(&a->lnk.ljob, app_link_job, a)) {
    if (!a->simu.sim) {
      mdj_job_join(&a->lnk.ljob);
      app_toast(a, "LINK: CANNOT START");
      return -1;
    }
    app_link_job(a);
  }
  if (a->simu.sim) {
    while (mdj_job_busy(&a->lnk.ljob)) {
      app_link_answer(a);
      usleep(1000);
    }
    return app_link_poll(a) > 0 ? 0 : -1;
  }
  if (why != LJ_WHY_PROBE)
    app_toast(a, "LINK: LOADING LIBRARY...");
  return 0;
}

/* USB and LINK: the source that the browser shows, the own stick or the other player's, and the browser opens at its
 * top. The source stays until the other button is pressed. LINK asks the other player for its library as well; with no
 * player heard, as soon as one is (app_link_auto). Without the deck lock */
static void app_src(app_t *a, int link) {
  a->nav.browse_remote = link;
  a->ui.screen = SCREEN_BROWSE;
  app_browse_reset(a, link);
  app_lib_sorted(a, link);
  if (link) {
    a->lnk.link_want = 1;
    app_link_start(a, a->lnk.peer_ip, a->lnk.peer_name, LJ_WHY_USER);
  }
}

/* what LINK does by itself, never while a track loads. The player whose library is shown is silent for
 * MDJ_LINK_LOST_US: it is asked for its library, and only without an answer the link is lost (app_link_poll), so a
 * short silence changes nothing. LINK was pressed with no player there, or the link was lost: once a player is heard
 * its library is fetched. One job at a time. Without the deck lock */
static void app_link_auto(app_t *a, int64_t now) {
  if (!a->nav.browse_remote || a->lnk.ljob.running || a->load.loading || a->simu.sim_link ||
      now - a->lnk.link_try_us < MDJ_LINK_RETRY_US)
    return;
  if (a->lnk.have_rlib && !a->lnk.link_lost) {
    mdj_link_peer_t *p = mdj_link_peer(&a->net.link, a->lnk.rlib_ip, 0);
    if (p && now - p->seen_us < MDJ_LINK_LOST_US) {
      a->lnk.link_said = 0;
      return;
    }
    if (!a->lnk.link_said)
      fprintf(
          stderr,
          "link: the player whose stick we browse has been silent %d s or more: asking it for its library (every %d s while it is silent)\n",
          MDJ_LINK_LOST_US / 1000000, MDJ_LINK_RETRY_US / 1000000);
    app_link_start(a, a->lnk.rlib_ip, a->nav.br.remote_name, LJ_WHY_PROBE);
    return;
  }
  if (a->lnk.link_want && a->lnk.peer_ip && app_ip_alive(a, a->lnk.peer_ip))
    app_link_start(a, a->lnk.peer_ip, a->lnk.peer_name, LJ_WHY_HEARD);
}

/* (for the two hooks below, which are not told whose they are) */
static app_t *g_link_app;

/* the stop hook of mdj_mp3.h's frame index and mdj_src.h's searches: a newer load, or a pulled stick, ends them */
static int app_mp3_stop(void) {
  app_t *a = g_link_app;
  return a && app_ld_stop(a);
}

/* mdj_link.h's wait hook, called between the LINK client's requests. While the main loop itself waits for a load
 * (ld_sync), this keeps the network going: our beacons go out and the other player's come in, else the two would lose
 * each other. That happens where no loader thread could start, and in the simulator with --net. It does nothing on
 * another thread, under the deck lock, or within itself */
static void app_link_wait(void) {
  /* (main_th: written before any thread starts) */
  app_t *a = g_link_app;
  if (!a || !pthread_equal(pthread_self(), a->proc.main_th))
    return;
  if (!a->load.ld_sync || a->load.pumping || (a->simu.sim && !a->simu.sim_net) ||
      pthread_equal(MDJ_LOAD(g_ml_owner), pthread_self()))
    return;
  int64_t t = mdj_now_us();
  if (t - a->load.pump_us < MDJ_LINK_PUMP_US)
    return;
  a->load.pump_us = t;
  a->load.pumping = 1;
  if (a->simu.sim)
    a->simu.sim_now_us = t;
  app_sync_step(a, t);
  a->load.pumping = 0;
  a->load.pumps++;
}

/* the browser's levels: the top (TRACK, PLAYLIST), all the tracks or the playlists with their folders, a playlist's
 * tracks. A push of BROWSE goes in, and BACK one level up. At the top BACK shows the source's info, and from there the
 * deck's screen, for the MDJ-900 has no BROWSE button to go back with; held for a second it goes there from anywhere.
 * On the deck's screen it shows the browser where it was. It never changes the source. The main loop's, without the
 * deck lock. DECISIONS Q274 */
static void app_br_enter(app_t *a, int c) {
  mdj_browse_t *b = &a->nav.br;
  b->info = 0;
  b->sel = 0;
  b->top = 0;
  if (c == 0) {
    app_lib_sorted(a, a->nav.browse_remote);
    b->mode = MDJ_BR_TRACKS;
  } else
    mdj_browse_open_folder(b, app_lib(a), 0);
}

static void app_br_up(app_t *a) {
  mdj_browse_t *b = &a->nav.br;
  mdj_lib_t *L = app_lib(a);
  /* (the source and its level stay) */
  if (!app_have_lib(a) || (b->mode == MDJ_BR_TOP && b->info)) {
    b->info = 0;
    a->ui.screen = SCREEN_DECK;
    return;
  }
  /* (the info is read anew each time it is opened) */
  if (b->mode == MDJ_BR_TOP) {
    b->info = 1;
    a->nav.info_ok = 0;
  } else if (b->mode == MDJ_BR_PLAYLIST || (b->mode == MDJ_BR_FOLDER && b->folder))
    mdj_browse_to_playlists(b, L);
  else
    mdj_browse_to_top(b, L, b->mode == MDJ_BR_FOLDER);
}

/* SORT: the list in its next order, which the settings keep. The main loop's, WITHOUT the deck lock */
static void app_sort_next(app_t *a) {
  mdj_browse_t *b = &a->nav.br;
  if (!app_have_lib(a) || (b->mode != MDJ_BR_TRACKS && b->mode != MDJ_BR_PLAYLIST))
    return;
  b->sort = (b->sort + 1) % MDJ_SORT_N;
  a->cfg.set.browse_sort = b->sort;
  app_settings_touch(a);
  /* (a playlist keeps its own order) */
  if (b->mode == MDJ_BR_PLAYLIST)
    return;
  app_lib_sorted(a, a->nav.browse_remote);
  b->sel = 0;
  b->top = 0;
}

/* a key of the browser's or of the two sources', from app_input_drain, without the deck lock. nd: it went down, else
 * up; t: the time of the read that saw it */
MDJ_TAKES_DECK_LOCK
static void app_browser_key(app_t *a, int k, int nd, int64_t t) {
  mdj_browse_t *b = &a->nav.br;
  if (k == K_USB || k == K_LINK) {
    if (nd)
      app_src(a, k == K_LINK);
    return;
  }
  if (k == K_BACK) {
    /* on the deck's screen BACK shows the browser where it was. In the browser it acts as it is let go, for held for a
     * second it means the deck's screen (app_input_drain) */
    if (nd) {
      if (a->ui.screen != SCREEN_BROWSE) {
        a->ui.screen = SCREEN_BROWSE;
        a->nav.back_on = 0;
      } else {
        a->nav.back_on = 1;
        a->nav.back_long = 0;
        a->nav.back_t = t;
      }
    } else if (a->nav.back_on) {
      /* (by the times of the two reads, for the main loop may get the press and the release in one pass) */
      a->nav.back_on = 0;
      if (!a->nav.back_long) {
        if (t - a->nav.back_t >= MDJ_BACK_HOLD_US)
          a->ui.screen = SCREEN_DECK;
        else
          app_br_up(a);
      }
    }
    return;
  }
  if (!nd)
    return;
  /* BROWSE's push and MENU on the deck screen: the browser, where it was */
  if (a->ui.screen != SCREEN_BROWSE && k != K_SORT) {
    a->ui.screen = SCREEN_BROWSE;
    return;
  }
  if (!app_have_lib(a))
    return;
  mdj_lib_t *L = app_lib(a);
  if (k == K_SORT) {
    app_sort_next(a);
    return;
  }
  if (b->info) {
    b->info = 0;
    return;
  }
  /* (on units that have MENU: from the top to TRACK, on to PLAYLIST, and back. It never leaves the source) */
  if (k == K_MENU) {
    if (b->mode == MDJ_BR_TOP)
      app_br_enter(a, 0);
    else if (b->mode == MDJ_BR_TRACKS)
      app_br_enter(a, 1);
    else
      mdj_browse_to_top(b, L, 1);
    return;
  }
  if (b->mode == MDJ_BR_TOP) {
    app_br_enter(a, b->sel);
    return;
  }
  if (b->mode == MDJ_BR_FOLDER) {
    app_browse_open(a);
    return;
  }
  const mdj_track_t *tr = mdj_browse_track(b, L, b->sel);
  if (tr) {
    app_load_track(a, tr, a->nav.browse_remote);
    a->ui.screen = SCREEN_DECK;
  }
}

/* a turn of the BROWSE knob, from app_input_drain, without the deck lock: so many rows, or with SHIFT to the next
 * letter. On the deck's screen it opens the browser where it was. The info closes */
static void app_browser_turn(app_t *a, int rot, int shift) {
  if (!rot || !app_have_lib(a))
    return;
  if (a->ui.screen != SCREEN_BROWSE)
    a->ui.screen = SCREEN_BROWSE;
  if (a->nav.br.info) {
    a->nav.br.info = 0;
    return;
  }
  if (shift)
    mdj_browse_jump_letter(&a->nav.br, app_lib(a), rot > 0 ? 1 : -1);
  else
    mdj_browse_move(&a->nav.br, app_lib(a), rot);
}

#endif
