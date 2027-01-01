/* app_loadjob.h — a track let go, and a track read: by a job on the loader thread, within the memory that is left.
 * A piece of app_load.h, which alone includes it, and whose head says which thread runs what.
 *
 * The job (app_ld_job) does all of a load that takes time. It opens the source, which for an MP3 means that the whole
 * file is read for its frame index, then the window, the analysis files, the cover, and AUTO CUE's search. That took
 * 1.2 to 3.0 s for an MP3 from the own stick, measured on the second unit, and the main loop draws, reads the keys and
 * keeps the network going meanwhile (DECISIONS Q285). app_loader.h has the rest: how a load begins, and how its deck is
 * put in place.
 *
 * While it runs (load.loading) it has dec.src, dec.win and a->ldr.ld to itself: no deck is in place and no decoder
 * thread runs. So it takes no lock. Between its steps it asks whether it is to stop, for a newer load or because the
 * stick was pulled (app_ld_stop). */

/* ---------- the old track let go ---------- */
/* takes back a beat of this deck that the beat thread was given and has not sent yet. The main loop's, which alone
 * writes that mailbox */
static void app_pl_beat_cancel(app_t *a) {
  if (a->net.bt.due_us && ((a->net.pln_open && a->net.pln.have_th) || (a->simu.sim && !a->simu.sim_net)))
    mdj_plnet_beat_post(&a->net.pln, 0, 0, 0);
  a->net.bt.due_us = 0;
  a->net.bt.idx = INT64_MIN;
}

/* is there a deck? The main loop alone may ask without the lock, for nobody else puts a deck there or takes it away
 * (tests/reach_check.py sees to both). Whoever looks into the deck takes the lock */
MDJ_MAIN_LOOP_ASKS
static int app_has_deck(const app_t *a) {
  return a->dk.deck != 0;
}

/* lets the loaded track go. A save takes its changed cue points along, then its decoder ends, and its deck goes */
MDJ_TAKES_DECK_LOCK
static void app_unload(app_t *a) {
  if (!a->trk.have_track)
    return;
  app_pl_beat_cancel(a); /* (so that none goes out while the next one loads) */
  app_cue_leave(a);
  if (MDJ_LOAD(a->dec.dec_run)) {
    MDJ_STORE(a->dec.dec_run, 0);
    pthread_join(a->dec.dec_th, 0);
    /* (no thread is left whose priority could be raised: mdj_decprio_kick) */
    MDJ_STORE(a->dec.dprio.tid, 0);
  }
  mdj_deck_t *od;
  pthread_mutex_lock(&a->dk.mx);
  od = a->dk.deck;
  a->dk.deck = 0;
  a->dk.oc_gen++;
  pthread_mutex_unlock(&a->dk.mx);
  /* freed after the lock: nothing is allocated or freed under it. The allocator's own lock spins: whoever waits for it
   * while he holds the deck lock would hold up the audio thread too, for 1 to 2 s (SAFETY D5). Nobody else has this
   * deck once it is gone from a->dk.deck */
  if (od) {
    mdj_deck_free(od);
    free(od);
  }
  a->simu.under_total += a->dec.win.underruns;
  a->usb.under_at_gone = 0;
  mdj_pcm_free(&a->dec.win);
  mdj_src_close(&a->dec.src);
  free(a->trk.grid.b);
  a->trk.grid.b = 0;
  a->trk.grid.n = 0;
  mdj_wave_free(&a->trk.wave);
  a->trk.have_track = 0;
}

/* how much of a track AUTO CUE looks through for its first sound, in seconds */
#define MDJ_AUTOCUE_MAX_S     20
/* and how long at most, in us, where the track comes over LINK. From the own stick 20 s of sound are decoded in about 1
 * s, and there it always looks through all of it */
#define MDJ_AUTOCUE_BUDGET_US 2500000

/* is the load under way to stop, for a newer one or because the stick was pulled? */
static int app_ld_stop(app_t *a) {
  return mdj_job_stopped(&a->load.ldj);
}

/* AUTO CUE, as on a CDJ: the cue point, and the deck with it, at the first sound above AUTO CUE LEVEL, -36 to -78 dB.
 * With that level at MEMORY it is the first memory cue, or the first sound above -78 dB where there is none. It decodes
 * from the track's beginning, and what it has decoded stays in the window. It goes by the settings that the load began
 * with */
static void app_auto_cue(app_t *a, const app_ld_t *L, mdj_deck_t *dk) {
  if (!L->set.auto_cue)
    return;
  uint32_t found = 0;
  int how = 0, slow = 0;
  if (L->set.auto_cue_level == 8 && dk->mem_n > 0) {
    uint32_t best = 0xffffffffu;
    for (int i = 0; i < dk->mem_n; i++)
      if (dk->mem_in[i] < best)
        best = dk->mem_in[i];
    if (best != 0xffffffffu) {
      found = best;
      how = 1;
    }
  }
  if (!how) {
    /* 32768 * 10^(dB/20) */
    static const int thr[8] = {519, 260, 130, 65, 33, 16, 8, 4};
    int lvl = L->set.auto_cue_level > 7 ? 7 : L->set.auto_cue_level;
    int t = thr[lvl];
    uint32_t limit = L->rate * MDJ_AUTOCUE_MAX_S;
    if (limit > L->total)
      limit = L->total;
    uint32_t f = 0;
    int hit = 0;
    /* (not in the simulator, where every run is to be the same) */
    int64_t give_up = (a->simu.sim || !mdj_path_is_link(a->dec.mp3_path)) ? 0 : mdj_now_us() + MDJ_AUTOCUE_BUDGET_US;
    while (!hit && f < limit) {
      /* (the window begins at the track's first frame) */
      uint32_t avail = a->dec.win.base + a->dec.win.len;
      if (a->dec.win.base > f)
        break;
      if (app_ld_stop(a))
        return;
      if (give_up && mdj_now_us() > give_up) {
        slow = 1;
        break;
      }
      if (avail <= f) {
        if (!mdj_pcm_fill_step(&a->dec.win))
          break;
        continue;
      }
      for (; f < avail && f < limit; f++) {
        const int16_t *s = mdj_pcm_frame(&a->dec.win, f);
        int l = s[0] < 0 ? -s[0] : s[0], r = s[1] < 0 ? -s[1] : s[1];
        if (l >= t || r >= t) {
          hit = 1;
          break;
        }
      }
    }
    if (hit) {
      found = f;
      how = 2;
    }
  }
  if (how && found > 1) {
    dk->cue = found;
    mdj_deck_seek(dk, found);
  }
  fprintf(stderr, "auto cue: %s at %.3f s (level %s)\n",
          how == 1   ? "first memory cue"
          : how == 2 ? "first sound"
          : slow     ? "the source is too slow to scan, staying"
                     : "nothing within 20 s, staying",
          (double)found / L->rate, L->set.auto_cue_level == 8 ? "MEMORY" : "dB");
}

static int app_ppm_write(const char *path, const mdj_fb_t *fb);

/* the LOADING screen, which the main loop draws until the track's deck is there (app_draw) */
static void app_loading_draw(mdj_fb_t *f) {
  mdj_fb_clear(f, mdj_rgb565(6, 6, 10));
  mdj_fb_print(f, &MDJ_F_MED, (f->w - mdj_fb_textw(&MDJ_F_MED, "LOADING")) / 2, f->h / 2 - 8, "LOADING",
               mdj_rgb565(255, 200, 60), 0);
}

/* shows it at once, before the old track is let go: its decoder ends first, and the main loop waits for that. In the
 * simulator it is a picture, loading.ppm beside the shots. DECISIONS Q216 */
static void app_loading(app_t *a, const char *path) {
  mdj_fb_t *f = a->ui.have_fb ? &a->ui.fb : a->simu.sim_fb;
  if (!f)
    return;
  app_loading_draw(f);
  mdj_fb_flip(f);
  if (a->simu.sim) {
    char p[300];
    snprintf(p, sizeof p, "%s/loading.ppm", a->simu.shots ? a->simu.shots : ".");
    fprintf(stderr, "sim: LOADING on the screen before the load of %s%s\n", path,
            app_ppm_write(p, f) ? " (not written)" : "");
  }
}

/* (from app_beatsync.h and app_pads.h, further down: a synced deck starts on the beat; a new track for the sync; does
 * the deck wait for its beat; the cue points whose sound is kept ready) */
MDJ_NEEDS_DECK_LOCK
static void app_sync_start(app_t *a, app_start_t how);
MDJ_NEEDS_DECK_LOCK
static void app_sync_new_track(app_t *a);
MDJ_NEEDS_DECK_LOCK
static int app_sync_waits(app_t *a);
static int app_cue_frames_of(const mdj_deck_t *d, uint32_t *cf, int *nb);

/* ---- the job, and the memory it has ---- */
/* why a track did not load: FILE, it is not there, damaged, or of a kind the player does not play; RATE, above the
 * player's; IO, a read of the stick failed; LINK, the other player did not answer; NONE, none of these: no memory */
enum { LD_WHY_NONE = 0, LD_WHY_FILE, LD_WHY_RATE, LD_WHY_IO, LD_WHY_LINK };

static void app_ld_clear(app_ld_t *L) {
  L->r = 0;
  L->open_us = 0;
  L->rate = L->total = 0;
  memset(&L->grid, 0, sizeof L->grid);
  memset(&L->wave, 0, sizeof L->wave);
  memset(&L->cues, 0, sizeof L->cues);
  memset(L->anlz, 0, sizeof L->anlz);
  L->lossy = L->damaged = L->heals = 0;
  L->dk = 0;
  L->why = LD_WHY_NONE;
  L->big = 0;
}

/* did this file not come because the other player does not answer? (slurp_err is mdj_link.h's: ETIMEDOUT, no answer;
 * EIO, a read that failed.) 1: the load is over, and that is said, for the track would come up cut short or without its
 * analysis. A file that is not there (ENOENT) is another matter: the track loads without it */
static int app_ld_gone(app_t *a, const char *path) {
  if (!a->ldr.ld.remote || (slurp_err != ETIMEDOUT && slurp_err != EIO))
    return 0;
  a->ldr.ld.why = LD_WHY_LINK;
  fprintf(stderr, "load: %s: the other player's stick could not be read (%s): not loaded\n", path, strerror(slurp_err));
  return 1;
}

/* ---- the memory, all of it (SAFETY D4; FINDINGS Addendum 102 §12) ----
 * Every page the player allocates on the unit is RAM, locked and without swap. When there is none left the kernel ends
 * a process, and that would be the player. So what grows with what the DJ brings is added up: the two libraries, the
 * window with what is kept at the cue points, the track's own share. All of it may have MDJ_PLAYER_RAM. The unit has 35
 * MB for it: the rest is the kernel's reserve, the log and the stick's reads. An ordinary set takes about 20, and
 * counts as 23 to 24. Two full libraries, nine cue points and a track of hours are more than there is. Then the first
 * to go is the 3-band waveform (the RGB one is drawn), the next what is kept in front of the cue points (a scratch back
 * right after a jump onto one waits for the decoder); a file for which there is still no room is not read, and the DJ
 * reads that it is missing */
#define MDJ_PLAYER_RAM  (33u << 20)
/* ... and for the seconds in which files are in it: a track's as it loads, the other player's library as it comes */
#define MDJ_BRIEF_RAM   (34u << 20)
/* the player without a library or a track: the program, the screen, LINK's buffers, the threads' stacks. Measured */
#define MDJ_FIXED_RAM   (3u << 20)
/* the most that is counted for a track under load, seen from the main loop: its window and its files */
#define MDJ_LOADING_RAM (16u << 20)

static uint64_t app_ram_rest(const app_t *a) {
  return MDJ_FIXED_RAM + mdj_lib_ram(&a->nav.lib) + mdj_lib_ram(&a->lnk.rlib);
}

/* what the player holds, with `points` of the nine cue points set. The main loop's */
static uint64_t app_ram_sum(const app_t *a, int points) {
  uint64_t n = app_ram_rest(a);
  /* (that track is the loader's: it counts for itself, app_ld_left) */
  if (a->load.loading)
    return n + MDJ_LOADING_RAM;
  if (!a->trk.have_track)
    return n;
  n += a->ldr.ld.ram_src + mdj_pcm_ram(&a->dec.win) + mdj_pcm_ram_parts(&a->dec.win, points);
  return n + (uint64_t)a->trk.grid.n * sizeof *a->trk.grid.b + mdj_wave_ram(&a->trk.wave);
}

/* 1: there is room for `more` bytes beside that, `limit` in all. Where only the 3-band waveform of the track in place
 * is in the way, it is given up. The main loop's */
static int app_ram_fit(app_t *a, uint64_t more, int points, uint64_t limit) {
  const uint64_t all = app_ram_sum(a, points) + more, bands = a->load.loading ? 0 : (uint64_t)a->trk.wave.b3_n * 3;
  if (all <= limit)
    return 1;
  if (!bands || all - bands > limit)
    return 0;
  mdj_wave_drop3(&a->trk.wave);
  fprintf(stderr, "memory: the 3-band waveform given up for what else is loaded, %u kB: the RGB one is shown\n",
          (unsigned)(bands >> 10));
  return 1;
}

/* what is left of `limit` for the track under load once `more` is set aside; below 0: that is too much already. The
 * loader's */
static int64_t app_ld_left(const app_t *a, uint64_t limit, uint64_t more) {
  const app_ld_t *L = &a->ldr.ld;
  const uint64_t used = L->ram_rest + L->ram_src + mdj_pcm_ram(&a->dec.win) + (uint64_t)L->grid.n * sizeof *L->grid.b +
                        mdj_wave_ram(&L->wave) + more;
  return (int64_t)limit - (int64_t)used;
}

/* the most bytes the next file of the track under load may have: `max`, or what is left of `limit` */
__attribute__((noinline)) static uint64_t app_ld_room(const app_t *a, uint64_t limit, uint64_t max, uint64_t more) {
  const int64_t left = app_ld_left(a, limit, more);
  if (left <= 0)
    return 0;
  return (uint64_t)left < max ? (uint64_t)left : max;
}

/* reads an analysis file of the track into memory, at most max bytes: the block, and its length in *n. 0: it is not
 * there; or the other player does not answer for it, and the load is over (app_ld_gone); or it is there, but cannot be
 * read or is longer than max. That last case is said and counted in *unread, and no cue points are written back then:
 * only the other file of the pair would get them, and the two would not agree */
static uint8_t *app_ld_anlz(app_t *a, const char *path, uint64_t max, uint64_t *n, int *unread) {
  uint8_t *d = slurp(path, max, n);
  if (d || app_ld_gone(a, path) || slurp_err == ENOENT || slurp_err == ENOTDIR)
    return d;
  (*unread)++;
  fprintf(stderr, "cues: %s is there but cannot be read (%s)\n", path, strerror(slurp_err));
  return 0;
}

/* would a write-back of the cue points change anything else in this file? 1, and said: then none is made. The file,
 * rewritten with the cue points as they were loaded, has to come out byte for byte. A count of the entries is not
 * enough, for it misses what the player does not keep: tags that the writer always makes anew, their order, stray
 * bytes. rekordbox's own files come out the same (cues_test, three tracks). Something may be added: a file without any
 * cue tags gets an empty run of them. *old: the lists that this player wrote so that a CDJ does not read them, or not
 * all of them (MDJ_OLD_*): the write-back puts them right */
static int app_ld_cues_differ(app_t *a, const char *path, const uint8_t *d, uint64_t n, int which, int *old) {
  /* (a file that is not whole is never written: that is counted apart) */
  if (!d || !mdj_anlz_whole(d, n))
    return 0;
  *old = mdj_anlz_changes(d, n, &a->ldr.ld.cues, which);
  if (*old != 1)
    return 0;
  fprintf(stderr, "cues: %s: a write-back would change bytes the player does not model\n", path);
  return 1;
}

/* the waveform of an analysis file (n bytes at d), where there is room for it beside `held`, the files in memory; else
 * the DJ reads that there is none */
static void app_ld_wave(app_t *a, const uint8_t *d, uint64_t n, uint64_t held) {
  app_ld_t *L = &a->ldr.ld;
  if ((int64_t)mdj_wave_find(d, n).n * 2 > app_ld_left(a, MDJ_BRIEF_RAM, held)) {
    L->big |= 2;
    fprintf(stderr, "load: no memory for the waveform beside what else is loaded\n");
    return;
  }
  mdj_wave_load(&L->wave, d, n);
}

/* the 3-band waveform (rekordbox 6), from the .2EX beside the .EXT: 0, or -1 when the other player does not answer for
 * it (the load is over). It stays with the track, so room is kept beside it for `others`: what will be kept at the
 * track's cue points */
static int app_ld_bands(app_t *a, const char *ext, uint64_t others) {
  char p[600];
  size_t l = strlen(ext);
  if (l <= 4 || l >= sizeof p || strcmp(ext + l - 4, ".EXT"))
    return 0;
  memcpy(p, ext, l + 1);
  memcpy(p + l - 4, ".2EX", 4);
  const uint64_t max = app_ld_room(a, MDJ_PLAYER_RAM, MDJ_2EX_MAX, others);
  uint64_t n;
  uint8_t *d = slurp(p, max, &n);
  /* (the block is the waveform's from here on) */
  if (d)
    mdj_wave_take3(&a->ldr.ld.wave, d, n);
  else if (app_ld_gone(a, p))
    return -1;
  else if (slurp_err == EFBIG)
    fprintf(stderr, "load: %s is longer than there is room for (%u bytes): the RGB waveform is shown\n", p,
            (unsigned)max);
  return 0;
}

/* reads the track's analysis: the .DAT's beat grid and cue points, the .EXT's waveform and cue points, the .2EX's
 * 3-band waveform. It also finds out whether cue points may be written back (L->anlz, L->lossy, L->damaged). 0; or -1:
 * the load is over, and the caller frees what was made. The files of a long track are megabytes, so none stays longer
 * than it is needed: the .DAT and the .EXT go before the .2EX comes, and checking them makes no copy. FINDINGS Addendum
 * 102 §1 */
static int app_ld_analysis(app_t *a, app_ld_t *L) {
  /* (a save still writes this track's own cue points: they are read when they are there) */
  while (L->after && (int32_t)(MDJ_LOAD(a->sv.done) - L->after) < 0 && !app_ld_stop(a))
    usleep(2000);
  const char *path[2] = {L->has_dat ? L->dat : 0, L->has_ext ? L->ext : 0};
  uint8_t *d[2] = {0, 0};
  uint64_t n[2] = {0, 0};
  int unread = 0, whole = 1, differ = 0, over = 0;
  for (int k = 0; k < 2 && !over; k++) {
    if (path[k]) {
      /* (beside the .EXT: the .DAT, and the blue waveform's copy of its data) */
      const uint64_t max =
          k ? app_ld_room(a, MDJ_BRIEF_RAM, MDJ_EXT_MAX, 2 * n[0]) : app_ld_room(a, MDJ_BRIEF_RAM, MDJ_DAT_MAX, 0);
      d[k] = app_ld_anlz(a, path[k], max, &n[k], &unread);
      if (!d[k] && slurp_err == EFBIG)
        L->big |= 1 << k;
    }
    if (d[k]) {
      if (k)
        app_ld_wave(a, d[k], n[k], 2 * n[0] + n[1]);
      else
        mdj_grid_load(&L->grid, d[k], n[k], L->rate);
      L->anlz[k].fp = mdj_anlz_fp(d[k], n[k]);
      whole &= mdj_anlz_whole(d[k], n[k]);
    }
    over = L->why != LD_WHY_NONE || app_ld_stop(a);
  }
  /* (one of the two was not there. Or the stick's mount went between the two reads, which Gemini's supervisor does, and
   * may be back by now. Then a cue point would go into the other file alone, and the two would not agree any more. So
   * both are looked for once more) */
  for (int k = 0; k < 2 && !over && !unread && !L->remote; k++)
    if (path[k] && !d[k] && d[!k] && (access(path[k], F_OK) == 0 || access(path[!k], F_OK) != 0)) {
      unread++;
      fprintf(stderr, "cues: %s was not there to be read, for the stick's mount had gone\n", path[k]);
    }
  if (!over) {
    /* (the .EXT's first: mdj_cues_dead) */
    mdj_cues_load(&L->cues, d[1], n[1]);
    mdj_cues_load(&L->cues, d[0], n[0]);
    /* the .DAT's PWV3: the whole waveform where there is no colour data, else the blue mode's whiteness */
    if (d[0] && !L->wave.det && !(L->big & 2))
      app_ld_wave(a, d[0], n[0], n[0] + n[1]);
    else if (d[0])
      mdj_wave_load_mono(&L->wave, d[0], n[0]);
    int old[2] = {0, 0};
    for (int k = 0; k < 2; k++)
      differ += app_ld_cues_differ(a, path[k], d[k], n[k], mdj_file_which(k, d[1] != 0, old[0]), &old[k]);
    L->heals = mdj_anlz_heals(old, n[1]);
  }
  free(d[0]);
  free(d[1]);
  if (over || (path[1] && app_ld_bands(a, path[1], mdj_pcm_ram_parts(&a->dec.win, MDJ_PCM_POINTS))))
    return -1;
  /* (the 3-band waveform is given up for a library that comes later: app_ram_fit) */
  if (app_ld_left(a, MDJ_PLAYER_RAM, mdj_pcm_ram_parts(&a->dec.win, MDJ_PCM_POINTS) + L->ram_later) +
          (int64_t)L->wave.b3_n * 3 <
      0) {
    a->dec.win.before = 0;
    fprintf(stderr, "load: a long track beside full libraries: nothing is kept in front of its cue points\n");
  }
  L->wave.mode = L->set.wave_mode;
  /* a track from the other player's stick: no cue write-back (its stick is read-only to us) */
  const int link = mdj_path_is_link(L->mp3);
  /* (only a file that was read here, and has its fingerprint, is ever written back) */
  for (int k = 0; k < 2; k++)
    snprintf(L->anlz[k].path, sizeof L->anlz[k].path, "%s", path[k] && L->anlz[k].fp && !link ? path[k] : "");
  /* (a path in the library that does not end in .DAT gives both files one name, and a write-back would write it
   * twice) */
  int same = L->anlz[0].path[0] && !strcmp(L->anlz[0].path, L->anlz[1].path);
  if (same)
    fprintf(stderr, "cues: the DAT and EXT name one file (%s): no cue write-back for this track\n", L->anlz[0].path);
  int odd = 0;
  L->lossy = mdj_deck_cues_lost(&L->cues, L->rate, &odd) + !whole + unread + differ + same;
  L->damaged = odd + !whole + unread + differ + same;
  if (L->lossy && (L->anlz[0].path[0] || L->anlz[1].path[0]))
    fprintf(
        stderr,
        "cues: no cue write-back for this track: the player holds its cue list only in part (%d left out%s%s), and a write would delete the rest from the stick\n",
        L->lossy, odd ? "; entries not as rekordbox writes them" : "",
        whole ? "" : "; an ANLZ file has a tag that does not parse");
  return app_ld_stop(a) ? -1 : 0;
}
#ifndef MDJ_LD_END_HOOK
/* (for tests/loadoff_test.c, which holds a job here, after it has looked for the last time whether to stop. No build of
 * the player defines it) */
#define MDJ_LD_END_HOOK(a) ((void)0)
#endif
/* the job of a load, on the loader thread, or on the main loop where no thread could start. 0: the deck is in
 * a->ldr.ld.dk; -1: the track does not load, for the reason in L->why; -3: it was stopped. In both of these cases all
 * that it made is freed */
static int app_ld_job(app_t *a) {
  app_ld_t *L = &a->ldr.ld;
  const char *mp3 = L->mp3, *ext = L->has_ext ? L->ext : 0;
  mdj_deck_t *dk = 0;
  {
    int64_t to = mdj_now_us();
    errno = 0;
    int so = mdj_src_open(&a->dec.src, mp3, L->trim), e = errno;
    L->open_us = mdj_now_us() - to;
    if (so) {
      if (app_ld_stop(a))
        return -3;
      /* (whose fault it was: a walk goes on to its next track only where it was this one's, app_ld_failed) */
      L->why = so == MDJ_SRC_ERR_RATE                                  ? LD_WHY_RATE
               : L->remote && (so == MDJ_SRC_ERR_IO || e == ETIMEDOUT) ? LD_WHY_LINK
               : so == MDJ_SRC_ERR_IO || e == EIO                      ? LD_WHY_IO
               : e == ENOMEM                                           ? LD_WHY_NONE
                                                                       : LD_WHY_FILE;
      fprintf(stderr, "load: cannot open %s%s\n", mp3,
              L->why == LD_WHY_RATE   ? " (sample rate above 192 kHz)"
              : L->why == LD_WHY_LINK ? " (the other player's stick could not be read)"
              : L->why == LD_WHY_IO   ? " (a read of it failed)"
                                      : "");
      return -1;
    }
  }
  L->rate = a->dec.src.rate;
  L->total = (uint32_t)a->dec.src.total;
  L->ram_src = mdj_src_ram(&a->dec.src);
  if (app_ld_stop(a) || mdj_pcm_init(&a->dec.win, &a->dec.src, WINDOW_S, BEHIND_S)) {
    int st = app_ld_stop(a);
    mdj_src_close(&a->dec.src);
    return st ? -3 : -1;
  }
  if (app_ld_analysis(a, L))
    goto stop;
  dk = calloc(1, sizeof *dk);
  if (!dk) {
    fprintf(stderr, "load: %s: no memory for the deck\n", mp3);
    goto stop;
  }
  mdj_deck_init(dk, NULL, L->total, L->rate, L->grid);
  dk->clk.win = (struct mdj_pcm *)&a->dec.win;
  mdj_deck_load_cues(dk, &L->cues);
  dk->clk.pitch_q16 = L->pitch;
  mdj_clock_update_rate(&dk->clk);
  dk->quantize = L->set.quantize;
  dk->quantize_beat = L->set.quantize_beat;
  dk->vinyl = L->set.vinyl;
  mdj_master_tempo(dk, L->set.master_tempo);
  dk->autoloop_i = L->set.autoloop_beats_i;
  dk->clk.interp = L->set.interp;
  dk->ticks_per_rev = L->ticks;
  /* (what follows the settings of the moment is set in app_ld_finish) */
  dk->scratch_model = L->set.scratch_model;
  dk->sc_window = (uint32_t)L->set.scratch_window;
  dk->sc_corr_us = (uint32_t)L->set.scratch_corr_ms * 1000u;
  if (!L->has_meta) {
    memset(&L->meta, 0, sizeof L->meta);
    const char *b = strrchr(mp3, '/');
    snprintf(L->meta.title, sizeof L->meta.title, "%s", b ? b + 1 : mp3);
    if (L->grid.n)
      L->meta.bpm100 = L->grid.b[0].bpm100;
  } else {
    /* the cover, from the 80 x 80 file: 2.6 million instructions. rekordbox's larger one takes 11 to 18 million, and at
     * 40 x 40 nobody would see it. FINDINGS Addendum 29 */
    errno = 0;
    L->meta.has_art = L->art[0] && mdj_art_load(L->root, L->art, 0, MDJ_ART_DECK, MDJ_ART_DECK, L->meta.art) == 0;
    /* (errno is the LINK client's, from its last read) */
    if (!L->meta.has_art && L->art[0]) {
      slurp_err = errno;
      if (app_ld_gone(a, L->art))
        goto stop;
    }
  }
  dk->bpm100 = L->meta.bpm100; /* (its beats, should it have no beat grid) */
  if (app_ld_stop(a))
    goto stop;
  uint64_t n;
  uint8_t *d;
  L->meta.nphr = 0;
  if (ext && (d = slurp(ext, app_ld_room(a, MDJ_BRIEF_RAM, MDJ_EXT_MAX, 0), &n))) {
    int mood = 0;
    int k = mdj_anlz_phrases(d, n, L->meta.phr, 64, &mood);
    if (k > 0) {
      L->meta.nphr = k;
      L->meta.mood = mood;
    }
    free(d);
  } else if (ext && app_ld_gone(a, ext))
    goto stop;
  app_auto_cue(a, L, dk);
  if (app_ld_stop(a))
    goto stop;
  /* (AUTO CUE's search may have met a read that failed) */
  if (L->remote && a->dec.src.io_error) {
    L->why = LD_WHY_LINK;
    fprintf(stderr, "load: %s: the other player's stick could not be read (its audio): not loaded\n", mp3);
    goto stop;
  }
  /* without AUTO CUE no cue point is set. A deck that was empty, or stood on a cue point, plays the new track at once,
   * as on a CDJ (app_ld_finish, DECISIONS Q253). Any other is paused at the track's beginning: there the jog and SEARCH
   * move it, and CUE sets the cue point. For a deck that played, what a CDJ does has not been measured */
  if (!L->set.auto_cue && !L->was)
    mdj_stut_here(dk);
  dk->key_sync = L->key_sync;
  /* the sound at the cue point, the hot cues and the memory cues is made ready. (Nobody else reads the window yet) */
  {
    uint32_t cf[MDJ_PCM_NCUE];
    int nb = 0, nc = app_cue_frames_of(dk, cf, &nb);
    mdj_pcm_set_cues(&a->dec.win, cf, nc, nb);
  }
  MDJ_LD_END_HOOK(a);
  L->dk = dk;
  return 0;
stop: {
  int st = app_ld_stop(a);
  if (dk) {
    mdj_deck_free(dk);
    free(dk);
  }
  mdj_pcm_free(&a->dec.win);
  mdj_src_close(&a->dec.src);
  free(L->grid.b);
  memset(&L->grid, 0, sizeof L->grid);
  mdj_wave_free(&L->wave);
  return st ? -3 : -1;
}
}

/* the sample rate of a WAV, an AIFF or a FLAC from its header, and *err: why there is none. An MP3 has no such header:
 * it is not opened, only looked for if it is the own stick's */
static uint32_t app_ld_look(const char *mp3, int remote, int *err) {
  const uint32_t sr = mdj_src_rate_of(mp3);
  *err = sr ? 0 : errno;
  if (!remote && !sr && !*err && access(mp3, F_OK))
    *err = errno;
  return sr;
}

/* ... before the track in place is let go, over LINK, or while a save keeps the own stick busy. It touches nothing but
 * sr, sr_err and why */
static void app_ld_rate(app_ld_t *L) {
  L->sr = app_ld_look(L->mp3, L->remote, &L->sr_err);
  /* (no answer is another thing than no rate) */
  L->why = L->remote && (L->sr_err == ETIMEDOUT || L->sr_err == EIO) ? LD_WHY_LINK : LD_WHY_NONE;
}

/* the loader thread: a load's job, or only the read of its sample rate (check 1) */
static void *app_ld_thread(void *arg) {
  app_t *a = arg;
  if (a->ldr.ld.check == 1)
    app_ld_rate(&a->ldr.ld);
  else {
    int r = app_ld_job(a);
    /* (the result read after the join) */
    a->ldr.ld.r = r;
  }
  mdj_job_done(&a->load.ldj);
  return 0;
}

static int app_ld_spawn(app_t *a) {
  return mdj_job_start(&a->load.ldj, app_ld_thread, a);
}

static void app_ld_join(app_t *a) {
  mdj_job_join(&a->load.ldj);
}

static void app_link_wait(void);

/* the main loop waits for the job: in the simulator, so that every run is the same. The network goes on from here */
static void app_ld_wait(app_t *a) {
  a->load.ld_sync = 1;
  while (mdj_job_busy(&a->load.ldj)) {
    usleep(1000);
    app_link_wait();
  }
  a->load.ld_sync = 0;
}

MDJ_TAKES_DECK_LOCK
static int app_ld_finish(app_t *a);
