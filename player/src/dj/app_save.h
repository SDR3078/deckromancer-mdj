/* app_save.h — the settings and the cue points written to the stick, and rekordbox's My Settings taken from it.
 * A piece of app_load.h, which alone includes it, and whose head says which thread runs what.
 *
 * The stick is mounted read-only. For a write it is made writable (app_stick_rw). The new file is written first, and
 * then takes the old one's place in an order that a pulled cable cannot break (mdj_fsync.h). Then the stick is
 * read-only again. Nothing that the player writes to last goes anywhere else (SAFETY D3). A write that fails is tried
 * three times at most. After the third the screen says so, and it stops: the settings until the stick is mounted again,
 * the cue points until it is put in again. These stop at once where the stick cannot be made writable.
 *
 * That takes a second or more, so a job does it (app_save_job), one save at a time, and the main loop goes on. FINDINGS
 * Addendum 111
 *   - The main loop makes a copy of what is to be written (sv.now). The job has that and the stick, and nothing else of
 *     the player. What became of it the main loop takes over, once a pass (app_save_poll): the tries, the messages, the
 *     files' fingerprints.
 *   - A change that comes meanwhile is the next save. If its track leaves the deck before that, the copy is made then,
 *     and waits behind the save under way (sv.next). A load never waits for a save, but for two things: a third track's
 *     changes find no place here (app_save_full), and a track's own cue points are read when they are written
 *     (app_ld_t.after).
 *   - The job goes by the stick's path. So nobody mounts or unmounts anything there while it is at work
 *     (app_unit_stick, app_stick_gone): else it could go on in another stick.
 *   - The player's end waits for it (app_save_end). */

/* ---------- the stick made writable, the settings, then the cue points ---------- */
MDJ_NEEDS_DECK_LOCK
__attribute__((noinline, unused)) static int app_cue_frames(app_t *a, uint32_t *cf, int *nb);

/* makes the stick writable (rw), or read-only again; 0, or the errno. Read-only again also brings all that was written
 * to the stick, and that comes first: while a replaced file is held open (mdj_fsync.h) the kernel does it and then
 * refuses with EBUSY. Writable fails on a write-protected stick (EACCES). On NTFS it goes well and changes nothing. The
 * simulator mounts nothing. It refuses while a file is held, as the unit does, and MDJ_SIM_ROFAIL=n makes its next n
 * read-only remounts fail */
static int app_remount(app_t *a, int rw) {
  if (a->simu.sim) {
    static int left = -1;
    if (left < 0) {
      const char *e = getenv("MDJ_SIM_ROFAIL");
      left = e ? atoi(e) : 0;
    }
    if (!rw && mdj_replace_held())
      return EBUSY;
    if (!rw && left > 0) {
      left--;
      return EIO;
    }
    return 0;
  }
  return mount(0, a->usb.stick, 0, MS_REMOUNT | MS_NOATIME | (rw ? 0 : MS_RDONLY), 0) == 0 ? 0 : errno ? errno : EIO;
}

/* has the kernel locked the stick while the player had it writable? It does so when it finds the FAT damaged. The
 * next remount would undo that, and the next try write to the damaged FAT, so this is asked before each return to
 * read-only: is a write access refused with EROFS? On a FAT alone. NTFS is never writable on this kernel, and has
 * its three tries */
static int app_stick_kro(app_t *a) {
  return (a->simu.sim || a->usb.stick_fs == 1) && access(a->usb.stick, W_OK) != 0 && errno == EROFS;
}

/* the stick writable (rw), or read-only again: 0, or the errno (app_remount). By whoever has it: a save's job, or the
 * main loop as the player starts (app_diag) */
static int app_stick_rw(app_t *a, int rw) {
  if (!rw && !a->sv.locked && app_stick_kro(a)) {
    a->sv.locked = 1;
    fprintf(
        stderr,
        "usb: the kernel made %s read-only during a write (a damaged FAT?): nothing more is written to it until it is re-inserted\n",
        a->usb.stick);
  }
  int held = rw ? 0 : mdj_replace_held(), e = app_remount(a, rw);
  /* (for the tests: MDJ_SIM_RWFAIL=13 makes every try fail with that errno, EACCES, like a write-protected stick) */
  if (a->simu.sim && rw && !e) {
    const char *s = getenv("MDJ_SIM_RWFAIL");
    if (s && *s)
      e = atoi(s);
  }
  if (held) {
    mdj_replace_release();
    int e2 = e ? app_remount(a, rw) : 0;
    fprintf(stderr, "usb: the stick synced with %d replaced file(s) held open (the remount: %s), then let go\n", held,
            e ? strerror(e) : "ok");
    e = e2;
  }
  if (e)
    fprintf(stderr, "remount %s %s: %s\n", rw ? "rw" : "ro", a->usb.stick, strerror(e));
  return e;
}

/* did a write fail for want of the stick? It is out, or its mount has vanished under the save, which Gemini's
 * supervisor does (app_stick_remount). Then the change waits for it, and that was no failed try */
static int app_stick_away(app_t *a) {
  return !a->usb.stick_present || (!a->simu.sim && a->usb.stick_dev[0] && path_is_mountpoint(a->usb.stick) == 0);
}

/* once the kernel has locked the stick nothing more is written to it, until it is put in again */
static void app_stick_locked(app_t *a) {
  if (a->sv.locked)
    a->usb.stick_write = a->trk.cue_write = 0;
}

/* read-only again, at the end of each save. The kernel refuses that (EBUSY) as long as a file is open anywhere that was
 * replaced, and LINK's file service has one open while the other player loads the track. So it is asked for 2 s */
#define MDJ_SAVE_RO_US 2000000

static int app_stick_back(app_t *a) {
  int e = app_stick_rw(a, 0);
  for (int us = 0; e == EBUSY && us < MDJ_SAVE_RO_US && !mdj_job_stopped(&a->sv.job); us += 50000) {
    usleep(50000);
    e = app_remount(a, 0);
  }
  return e;
}

/* a setting has changed: the main loop writes it about 2 s later (app_settings_flush) */
static void app_settings_touch(app_t *a) {
  mdj_settings_touch(&a->cfg.set, app_now(a));
}

/* the settings that the main loop keeps copies of: the zoom, the time shown, the tempo range, TRIM and the waveform's
 * colours */
__attribute__((noinline, unused)) static void app_apply_settings(app_t *a) {
  a->cfg.zoom_i = a->cfg.set.zoom_i % MDJ_ZOOM_N;
  a->cfg.elapsed = a->cfg.set.elapsed;
  a->cfg.range_i = a->cfg.set.range_i & 3;
  a->cfg.trim_mode = a->cfg.set.trim_mode;
  if (a->trk.have_track)
    a->trk.wave.mode = a->cfg.set.wave_mode;
}

/* the screen's clock in ms, for what blinks and for how long a message stands: by app_now, so that two runs of one
 * simulation draw the same. DECISIONS Q290 */
static uint32_t app_ui_ms(app_t *a) {
  int64_t d = app_now(a) - a->ui.t0_us;
  return d > 0 ? (uint32_t)(d / 1000) : 0;
}

/* a message on the screen, for 2.5 s. One that says that something is not saved stands for 2 s of them whatever comes:
 * another one waits behind it (toast_next), the newest alone, but for such a one there */
#define MDJ_TOAST_MS 2500

static void app_toast_show(app_t *a, const char *msg) {
  snprintf(a->ui.toast, sizeof a->ui.toast, "%s", msg);
  a->ui.toast_until_ms = app_ui_ms(a) + MDJ_TOAST_MS;
  a->trk.meta.toast = a->ui.toast;
  a->trk.meta.toast_until_ms = a->ui.toast_until_ms;
}

static int app_toast_stays(app_t *a) {
  return strstr(a->ui.toast, "NOT SAVED") && app_ui_ms(a) + MDJ_TOAST_MS - 2000 < a->ui.toast_until_ms;
}

/* once a pass: the one that has waited */
static void app_toast_step(app_t *a) {
  if (!a->ui.toast_next[0] || app_toast_stays(a))
    return;
  app_toast_show(a, a->ui.toast_next);
  a->ui.toast_next[0] = 0;
}

static void app_toast(app_t *a, const char *msg) {
  fprintf(stderr, "toast: %s\n", msg);
  app_toast_step(a);
  if (!app_toast_stays(a) || !strcmp(a->ui.toast, msg))
    app_toast_show(a, msg);
  else if (strstr(msg, "NOT SAVED") || !strstr(a->ui.toast_next, "NOT SAVED"))
    snprintf(a->ui.toast_next, sizeof a->ui.toast_next, "%s", msg);
}

/* the colours of the hot cues: rekordbox's own with HOT CUE COLOR on, else green, and orange for a loop, as on a CDJ */
static void app_hotcue_colours(app_t *a, mdj_deck_t *dk) {
  for (int i = 0; i < a->trk.cues.n; i++) {
    const mdj_cue_t *c = &a->trk.cues.c[i];
    if (c->hot < 1 || c->hot > MDJ_HOTCUES)
      continue;
    int n = c->hot - 1;
    if (dk->hot[n] == MDJ_NOCUE)
      continue;
    if (a->cfg.set.hotcue_color) {
      mdj_cue_rgb(c, &dk->hot_rgb[n][0], &dk->hot_rgb[n][1], &dk->hot_rgb[n][2]);
      dk->hot_has_rgb[n] = 1;
    } else {
      int lp = dk->hot_out[n] != MDJ_NOCUE;
      dk->hot_rgb[n][0] = lp ? 0xff : 0x1a;
      dk->hot_rgb[n][1] = lp ? 0x8c : 0xff;
      dk->hot_rgb[n][2] = 0x00;
      dk->hot_has_rgb[n] = 1;
    }
  }
}

/* how long the platter takes to its speed and to a stand, into the deck, under its lock. On a unit with the START and
 * STOP TIME knobs these say it, once a record of them has been read, and there is no VINYL SPEED ADJUST, as on the CDJ
 * (DECISIONS Q181). Elsewhere the settings do. In frames of the output, for the ramps count those */
static void app_ramp_frames(app_t *a, mdj_deck_t *dk) {
  uint32_t b = (uint32_t)a->cfg.set.brake_ms * 1000u, st = (uint32_t)a->cfg.set.start_ms * 1000u;
  int vsa = a->cfg.set.vsa_mode;
  if (mdj_knob_unit(a->inp.unit_type) && a->inp.knob_have) {
    st = a->inp.knob_us[0];
    b = a->inp.knob_us[1];
    vsa = 0;
  }
  dk->brake_frames = (int)((uint64_t)b * MDJ_OUT_RATE / 1000000u);
  dk->start_frames = (int)((uint64_t)st * MDJ_OUT_RATE / 1000000u);
  dk->vsa_mode = vsa;
}

MDJ_NEEDS_DECK_LOCK
static void act_pitch(app_t *a, uint32_t raw);

/* the settings that live in the deck, the waveform and the deck's screen: put there after a load and after each
 * change */
MDJ_TAKES_DECK_LOCK
static void app_push_settings(app_t *a) {
  a->trk.wave.mode = a->cfg.set.wave_mode;
  a->trk.wave.pos_left = a->cfg.set.wave_pos;
  a->trk.wave.overview_half = a->cfg.set.overview_half;
  a->trk.meta.time_scale = !a->cfg.set.wave_phrase;
  if (a->trk.have_track)
    mdj_keyname_format(a->trk.key_raw, a->cfg.set.key_alnum, a->trk.meta.key, sizeof a->trk.meta.key);
  /* (the deck under its lock, which no caller holds: the audio thread and the 1 ms reader are at it at any time.
   * Nothing here allocates or waits) */
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck) {
    mdj_deck_t *dk = a->dk.deck;
    dk->quantize = a->cfg.set.quantize;
    dk->quantize_beat = a->cfg.set.quantize_beat;
    mdj_vinyl_set(dk, a->cfg.set.vinyl);
    mdj_master_tempo(dk, a->cfg.set.master_tempo);
    dk->autoloop_i = a->cfg.set.autoloop_beats_i;
    app_hotcue_colours(a, dk);
    if (a->inp.have_pitch)
      act_pitch(a, a->inp.in.pitch);
    app_ramp_frames(a, dk);
    dk->scratch_model = a->cfg.set.scratch_model;
    dk->sc_window = (uint32_t)a->cfg.set.scratch_window;
    dk->sc_corr_us = (uint32_t)a->cfg.set.scratch_corr_ms * 1000u;
  }
  pthread_mutex_unlock(&a->dk.mx);
}

/* rekordbox's My Settings into the player's. What its files do not say stays as it is */
MDJ_TAKES_DECK_LOCK
static void app_apply_myset(app_t *a) {
  const mdj_myset_t *m = &a->cfg.myset;
  mdj_settings_t *s = &a->cfg.set;
  if (m->quantize >= 0)
    s->quantize = m->quantize;
  if (m->quantize_beat >= 0)
    s->quantize_beat = m->quantize_beat;
  if (m->auto_cue >= 0)
    s->auto_cue = m->auto_cue;
  if (m->auto_cue_level >= 0)
    s->auto_cue_level = m->auto_cue_level;
  if (m->time_mode >= 0)
    s->elapsed = !m->time_mode;
  if (m->jog_mode >= 0)
    s->vinyl = m->jog_mode;
  if (m->master_tempo >= 0)
    s->master_tempo = m->master_tempo;
  if (m->tempo_range >= 0)
    s->range_i = m->tempo_range & 3;
  if (m->hotcue_color >= 0)
    s->hotcue_color = m->hotcue_color;
  if (m->hotcue_autoload >= 0)
    s->hotcue_autoload = m->hotcue_autoload;
  if (m->play_mode >= 0)
    s->play_mode = m->play_mode;
  if (m->eject_lock >= 0)
    s->load_lock = m->eject_lock;
  if (m->vinyl_speed_adjust >= 0)
    s->vsa_mode = m->vinyl_speed_adjust;
  if (m->beat_jump >= 0)
    s->beatjump = m->beat_jump & 7;
  if (m->waveform_divisions >= 0)
    s->wave_phrase = m->waveform_divisions;
  if (m->waveform_color >= 0)
    s->wave_mode = (m->waveform_color == 4) ? 1 : (m->waveform_color == 1) ? 2 : 0;
  if (m->key_display >= 0)
    s->key_alnum = (m->key_display == 2);
  if (m->waveform_position >= 0)
    s->wave_pos = (m->waveform_position == 2);
  if (m->overview_waveform >= 0)
    s->overview_half = (m->overview_waveform == 1);
  app_apply_settings(a);
  app_push_settings(a);
  app_settings_touch(a);
}

/* are the stick's My Settings, just read, to be taken without being asked? By what they say, not by their date. The
 * unit has no clock, so what it writes has the oldest date a stick can hold: by the dates My Settings would win at
 * every start, and take back whatever the DJ has set. The player's settings know which ones they took last (rb_taken),
 * and only others are taken. Where they know of none, their file was made on a computer or by release A63 or an older
 * one: there the newer file wins, and `when` is the date of My Settings. Without a settings file, or with one that
 * cannot be read, they are taken */
static int app_myset_due(const app_t *a, time_t when) {
  const mdj_settings_t *s = &a->cfg.set;
  struct stat own;
  if (s->rb_taken)
    return s->rb_taken != a->cfg.myset.sum;
  if (a->cfg.settings_from_arg || s->unreadable || stat(s->path, &own) != 0)
    return 1;
  return when > own.st_mtime;
}

/* reads PIONEER/MYSETTING*.DAT and takes it: when the DJ asks for it (force), or as a stick is mounted, with
 * rb_settings=1 and where app_myset_due says so. 1: taken */
MDJ_TAKES_DECK_LOCK
static int app_rb_settings(app_t *a, int force) {
  char p[640];
  struct stat st;
  snprintf(p, sizeof p, "%s/PIONEER/MYSETTING.DAT", a->usb.stick);
  if (stat(p, &st) != 0) {
    if (force)
      app_toast(a, "NO MY SETTINGS ON USB");
    return 0;
  }
  if (!force && !a->cfg.set.rb_settings)
    return 0;
  if (!mdj_myset_load(&a->cfg.myset, a->usb.stick)) {
    if (force)
      app_toast(a, "MY SETTINGS: BAD FILE");
    return 0;
  }
  if (!force && a->cfg.myset.unread) {
    /* (so nobody can say whether these are other ones. Taken, they would be taken once more at the start that can read
     * them all) */
    fprintf(stderr,
            "my settings: %d of rekordbox's files on this stick cannot be read: the settings stay as they are\n",
            a->cfg.myset.unread);
    return 0;
  }
  const int due = force || app_myset_due(a, st.st_mtime);
  a->cfg.set.rb_taken = a->cfg.myset.sum; /* (known from here on, taken or not. Written with the next change) */
  if (!due) {
    fprintf(stderr, "my settings: rekordbox's on this stick are known: the settings stay as they are\n");
    return 0;
  }
  app_apply_myset(a);
  fprintf(
      stderr,
      "my settings: loaded rekordbox %s (files %d/3)%s: quantize %d/%d auto cue %d lvl %d %s %s mt %d range %d colours %d jump %d wave %d key %s pos %s overview %s\n",
      a->cfg.myset.version, (a->cfg.myset.have & 1) + ((a->cfg.myset.have >> 1) & 1) + ((a->cfg.myset.have >> 2) & 1),
      force ? " (requested)" : " (not known before)", a->cfg.set.quantize, a->cfg.set.quantize_beat,
      a->cfg.set.auto_cue, a->cfg.set.auto_cue_level, a->cfg.set.elapsed ? "ELAPSED" : "REMAIN",
      a->cfg.set.vinyl ? "VINYL" : "CDJ", a->cfg.set.master_tempo, a->cfg.set.range_i, a->cfg.set.hotcue_color,
      a->cfg.set.beatjump, a->cfg.set.wave_mode, a->cfg.set.key_alnum ? "alnum" : "classic",
      a->cfg.set.wave_pos ? "left" : "centre", a->cfg.set.overview_half ? "half" : "full");
  app_toast(a, "MY SETTINGS LOADED");
  return 1;
}

/* makes a folder last that has just been made on the stick, before anything goes into it. 0: it does. -1, and errno: an
 * fsync failed, and nothing may be made in it. `left` is how many levels the caller will still make below it.
 *
 * On the unit's kernel the first blocks of a new folder are written with its parent, not with itself. If the cable is
 * pulled in between, the stick can have two names for one file, or a folder that shows what was there before it. So an
 * old folder is synced first, PIONEER/, which writes the FAT, and then the parent of each level from `dir` up to the
 * stick's root. This holds for one new level at a time: a caller that needs two makes the first, comes here, and only
 * then makes the second. A stick without PIONEER/ fails, but a cue point or a setting is never written to one, and
 * app_diag looks for it first. FINDINGS Addendum 58 §1.5 */
__attribute__((noinline)) static int app_fsync_chain(app_t *a, const char *dir, int left) {
  char p[640];
  /* (for the tests: MDJ_SIM_FSYNC_FAIL=n makes the last n levels fail, as a pulled cable does; 1 is the folder that is
   * written in) */
  if (a->simu.sim) {
    const char *e = getenv("MDJ_SIM_FSYNC_FAIL");
    if (e && atoi(e) > left) {
      errno = EIO;
      return -1;
    }
  }
  snprintf(p, sizeof p, "%s/PIONEER/.", a->usb.stick);
  if (mdj_fsync_dir_of(p))
    return -1;
  snprintf(p, sizeof p, "%s", dir);
  size_t sl = strlen(a->usb.stick);
  /* (mdj_fsync_dir_of syncs the folder that holds p: so this goes up to the stick's root) */
  while (strlen(p) > sl) {
    if (mdj_fsync_dir_of(p))
      return -1;
    char *s = strrchr(p, '/');
    if (!s)
      break;
    *s = 0;
  }
  return 0;
}

/* MDJ/ on the stick, for the cue points and the settings, made to last before anything goes into it. Each time, also
 * when it is there: this same mount may have made it. 0, or -1 and errno: nothing may be written there */
static int app_mdj_dir(app_t *a, const char *mdj) {
  if (mkdir(mdj, 0755) != 0 && errno != EEXIST)
    return -1;
  return app_fsync_chain(a, mdj, 0);
}

/* how often the stick was mounted, or mounted again under the player (app_stick_remount): the settings have three tries
 * for each */
static unsigned g_stick_mounts;

/* the stick is mounted, or mounted again: three more tries for the settings, and a change that was given up is due
 * again (a mount that reads the stick's own settings drops it, app_mount_stick). The time is only brought nearer. A
 * mount that keeps vanishing comes here every second, and with the time set to that of each call the change would never
 * be written, and never said to be unwritten */
static void app_settings_rearm(app_t *a) {
  g_stick_mounts++;
  if (a->cfg.set.dirty) {
    const int64_t t = app_now(a);
    if (a->cfg.set.dirty_since_us > t)
      a->cfg.set.dirty_since_us = t;
  }
}

/* ---------- the job ---------- */
/* the settings S->set into their file, by the job. S->res[0]: 0, written; 1, but the stick may not have it: an fsync
 * failed; -1, not written; -2, MDJ/ could not be made to last. S->err is the errno, or 0 where mdj_settings_save has
 * said the reason itself */
static void app_save_settings(app_t *a, app_save_t *S) {
  char d[300];
  snprintf(d, sizeof d, "%s/MDJ", a->usb.stick);
  S->rwe = S->own_file ? 0 : app_stick_rw(a, 1);
  if (S->rwe)
    return;
  S->res[0] = S->own_file || !app_mdj_dir(a, d) ? 0 : -2;
  if (!S->res[0]) {
    /* (mdj_settings_save syncs the file. The player never calls sync(): that would write to the unit's own memory too,
     * SAFETY C1) */
    errno = 0;
    S->res[0] = mdj_settings_save(&S->set);
  }
  S->err = S->res[0] ? errno : 0;
  if (!S->own_file)
    S->ro = app_stick_back(a);
}

/* the cue points S->cues into the track's two ANLZ files, by the job. S->r says of each file how it was opened
 * (mdj_anlz_open_for_write, 2: it is not to be written), S->res how it was written (mdj_anlz_write_pair), S->err why
 * not */
static void app_save_files(app_t *a, app_save_t *S) {
  /* both files are opened and checked before the stick is made writable. Each has to be the one that the track was
   * loaded from, or that was written last: another stick can have a file of that name */
  /* (they stay open, and are read piece by piece: SAFETY D4) */
  mdj_anlz_file_t *F = S->anlz;
  mdj_anlz_from_t from[2];
  memset(from, 0, sizeof from);
  uint64_t was[2] = {0, 0};
  int *r = S->r, *res = S->res;
  for (int k = 0; k < 2; k++) {
    r[k] = F[k].path[0] && !(k && S->let_be) ? mdj_anlz_open_for_write(F[k].path, F[k].fp, F[k].alt, &from[k], &was[k])
                                             : 2;
    res[k] = 2;
  }
  /* (one of them cannot be read: neither is written, and it is tried again) */
  const int go = r[0] >= 0 && r[1] >= 0 && (r[0] == 0 || r[1] == 0);
  if (go && !(S->rwe = app_stick_rw(a, 1))) {
    /* the new files are written into MDJ/ on the stick, not beside rekordbox's. In a simulation the track may lie
     * elsewhere, and then they stand beside the old ones. Both are written before either takes an old one's place, so
     * that a full stick changes neither (mdj_anlz_write_pair) */
    const char *fp0 = F[0].path[0] ? F[0].path : F[1].path;
    size_t sl = strlen(a->usb.stick);
    char tmpdir[300];
    const char *td = 0;
    int mkok = 1;
    /* (MDJ/ was not made to last: a failed try, and both files are as they were) */
    if (sl && !strncmp(fp0, a->usb.stick, sl) && fp0[sl] == '/') {
      snprintf(tmpdir, sizeof tmpdir, "%s/MDJ", a->usb.stick);
      if (app_mdj_dir(a, tmpdir) != 0) {
        mkok = 0;
        S->err = errno;
      } else
        td = tmpdir;
    }
    if (mkok)
      mdj_anlz_write_pair(F, from, was, &S->cues, td, res, &S->err);
    mdj_anlz_close_from(&from[0]);
    mdj_anlz_close_from(&from[1]);
    S->ro = app_stick_back(a);
    /* this brings it all to the stick. Where it fails, the stick may have either file, and the next write takes both
     * for the right one (mdj_anlz_unsure). (Refused with EBUSY it has done so all the same: the kernel syncs first) */
    if (S->ro && S->ro != EBUSY) {
      if (!S->err)
        S->err = S->ro;
      for (int k = 0; k < 2; k++)
        if (res[k] == 0 || res[k] == 1) {
          mdj_anlz_unsure(&F[k], was[k]);
          res[k] = 1;
        }
    }
  }
  mdj_anlz_close_from(&from[0]);
  mdj_anlz_close_from(&from[1]);
}

/* the job at the decoder's ordinary level: whoever is in a hurry goes before it, on the processor and at the stick, for
 * the unit's kernel serves a disk by the nice as well: the one that a thread has when it first asks (CFQ,
 * HARDWARE-ABI). For its last step it comes back to the main loop's level, for that one waits for it there
 * (mdj_job_join) */
static void app_save_nice(app_t *a, int nice) {
  if (!a->simu.sim && !pthread_equal(pthread_self(), a->proc.main_th))
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), nice);
}

/* one save, sv.now */
static void *app_save_job(void *arg) {
  app_t *a = arg;
  app_save_t *S = &a->sv.now;
  app_save_nice(a, MDJ_DEC_NICE_BG);
  if (S->what == APP_SAVE_CUES)
    app_save_files(a, S);
  else if (S->what == APP_SAVE_SETTINGS)
    app_save_settings(a, S);
  else
    S->ro = app_stick_back(a);
  app_save_nice(a, 0);
  mdj_job_done(&a->sv.job);
  return 0;
}

/* ---------- a save begun ---------- */
/* a save that is due may wait for the decoder: while that one hurries the stick is its own. At most so long, us, after
 * the change */
#define MDJ_SAVE_LATER_US 12000000

/* may a save begin, `since` us after the change that it is for? One runs at a time */
static int app_save_may(app_t *a, int64_t since) {
  if (a->sv.job.running)
    return 0;
  return since > MDJ_SAVE_LATER_US || !MDJ_LOAD(a->dec.dec_run) || !mdj_decprio_high(&a->dec.dprio);
}

MDJ_TAKES_DECK_LOCK
static int app_save_poll(app_t *a);

/* begins the save that stands in sv.now. now: the time that the tries count from; t: since when the main loop is at it.
 * Where no thread can start the main loop does it all. So it does in the simulator: then every run is the same, and its
 * calls of the system stand in their order (tests/replace_order.py reads them) */
MDJ_TAKES_DECK_LOCK
static void app_save_begin(app_t *a, int64_t now, int64_t t) {
  app_save_t *S = &a->sv.now;
  memset(S->r, 0, sizeof S->r);
  memset(S->res, 0, sizeof S->res);
  S->err = S->rwe = 0;
  S->ro = -1;
  a->sv.t0_us = now;
  a->sv.begun_us = t;
  a->sv.slow = 0;
  if (a->simu.sim)
    mdj_job_begin(&a->sv.job);
  else if (!mdj_job_start(&a->sv.job, app_save_job, a))
    fprintf(stderr, "save: no thread could start: the main loop does it\n");
  if (!a->sv.job.thread)
    app_save_job(a);
  a->sv.held_us = mdj_now_us() - t;
  if (!mdj_job_busy(&a->sv.job))
    app_save_poll(a);
}

/* ---------- the settings ---------- */
/* writes the settings, if they have changed, to MDJ/mdj_settings.txt on the stick, or to the file that --settings
 * names. The main loop calls it 2 s after a change, and the player's end does */
MDJ_TAKES_DECK_LOCK
static void app_settings_flush(app_t *a) {
  if (!a->cfg.set.dirty || a->sv.job.running)
    return;
  /* (MDJ_READONLY on the stick, or no stick: the change waits in RAM) */
  if (!a->cfg.settings_from_arg && (!a->usb.stick_write || !a->usb.stick_present))
    return;
  if (!a->cfg.settings_from_arg) {
    /* mounted again: three more tries */
    if (a->sv.set_mount != g_stick_mounts) {
      a->sv.set_mount = g_stick_mounts;
      a->sv.set_fails = 0;
    }
    /* (at the player's end too) */
    if (a->sv.set_fails >= 3)
      return;
  }
  const int64_t t = mdj_now_us();
  app_save_t *S = &a->sv.now;
  S->what = APP_SAVE_SETTINGS;
  S->no = ++a->sv.no;
  S->set = a->cfg.set;
  S->own_file = a->cfg.settings_from_arg;
  a->cfg.set.dirty = 0; /* (what is changed from here on is another save's) */
  app_save_begin(a, app_now(a), t);
}

/* the settings could not be written. The change stays pending in RAM, the try is counted, and the log says why. The
 * next one comes in 10 s. After the third, or where the kernel has locked the stick (stick_write is 0 then,
 * app_stick_locked), the screen says so, and it stops until the stick is mounted again (app_settings_rearm). ro: the
 * stick could not be made writable. e: the errno, or 0 where mdj_settings_save has said the reason itself */
static void app_settings_failed(app_t *a, int e, int ro, const char *what) {
  a->cfg.set.dirty = 1;
  if (app_stick_away(a)) {
    a->cfg.set.dirty_since_us = app_now(a);
    fprintf(stderr, "settings: %s: the stick went out meanwhile, and they wait for it\n", what);
    return;
  }
  const int fails = ++a->sv.set_fails, last = fails >= 3 || !a->usb.stick_write;
  fprintf(stderr, "settings: %s (%s): settings stay pending (try %d of 3%s)\n", what,
          e ? strerror(e) : "the reason is in the line above", fails,
          last ? "; not again until the stick is mounted again" : ", the next in 10 s");
  if (last)
    app_toast(a, ro || e == EROFS || !a->usb.stick_write ? "USB READ-ONLY: SETTINGS NOT SAVED"
                                                         : "USB WRITE ERROR: SETTINGS NOT SAVED");
  /* (8 s, and a change is written 2 s after its time) */
  a->cfg.set.dirty_since_us = last ? INT64_MAX / 2 : app_now(a) + 8000000;
}

/* what became of a save of the settings */
static void app_settings_saved(app_t *a, const app_save_t *S) {
  if (S->own_file) {
    /* (--settings: that file is not on the stick, and one that perhaps did not last counts as written. What fails is
     * said once, and not tried again) */
    if (S->res[0] < 0)
      fprintf(stderr, "settings: could not write %s\n", S->set.path);
    return;
  }
  char w[340];
  if (S->rwe)
    /* (a failed try of its own: the screen says that the stick is read-only, and nothing else was tried on it) */
    app_settings_failed(a, S->rwe, 1, "the stick cannot be made writable");
  else if (S->res[0] == -2)
    app_settings_failed(a, S->err, 0, "MDJ/ could not be made durable on the stick");
  else if (S->res[0]) {
    /* 1: the file has been replaced, but an fsync failed, and the stick may have either one. That is a failed try as
     * well */
    snprintf(w, sizeof w, S->res[0] > 0 ? "%s is not known to be on the stick" : "could not write %s", S->set.path);
    app_settings_failed(a, S->err, 0, w);
  } else
    a->sv.set_fails = 0;
}

/* ---------- the cue points ---------- */
/* a change of the cue points that will not be written: the log says why, and `toast` on the screen. A simulation
 * without --save-cues writes none on purpose, and says nothing */
static void app_cue_dropped(app_t *a, const char *why, const char *toast) {
  if (a->simu.sim && !a->simu.sim_save_cues)
    return;
  fprintf(stderr, "cues: not written: %s\n", why);
  if (toast)
    app_toast(a, toast);
}

/* there is nothing more to be done for the deck's change `gen` */
MDJ_TAKES_DECK_LOCK
static void app_cue_settled(app_t *a, uint32_t gen) {
  pthread_mutex_lock(&a->dk.mx);
  a->trk.saved_gen = gen;
  pthread_mutex_unlock(&a->dk.mx);
}

/* has the deck a change of the DJ's that no save has taken yet? (Old lists alone are none of his) */
MDJ_TAKES_DECK_LOCK
static int app_cue_pending(app_t *a) {
  /* (under the lock: the 1 ms reader sets cue points) */
  pthread_mutex_lock(&a->dk.mx);
  const uint32_t g = a->dk.deck && a->trk.have_track ? a->dk.deck->cue_gen : a->trk.saved_gen;
  pthread_mutex_unlock(&a->dk.mx);
  return g != a->trk.saved_gen && g != a->trk.saving_gen && g != a->trk.heal_gen;
}

/* the deck's cue points into *S, for a save. 0: there is no deck, or they cannot be written, and that is said */
MDJ_TAKES_DECK_LOCK
static int app_cue_copy(app_t *a, app_save_t *S) {
  const mdj_anlz_file_t *F = a->trk.anlz;
  pthread_mutex_lock(&a->dk.mx);
  if (!a->dk.deck || !a->trk.have_track) {
    pthread_mutex_unlock(&a->dk.mx);
    return 0;
  }
  mdj_deck_export_cues(a->dk.deck, &a->trk.cues, &S->cues);
  S->gen = a->dk.deck->cue_gen;
  pthread_mutex_unlock(&a->dk.mx);
  S->heals = S->gen == a->trk.heal_gen;
  const char *why = 0, *toast = 0;
  char w[96];
  if (!a->trk.cue_write) {
    /* switched off by cue_write=0 or by MDJ_READONLY on the stick: on the screen once a load, not with each press. (Old
     * lists that were to be put right are none of the DJ's: they go without a word, and his own first press still has
     * it) */
    why = "cue write-back is off";
    if (!S->heals && a->trk.wb_off_gen != a->dk.load_gen) {
      a->trk.wb_off_gen = a->dk.load_gen;
      toast = "CUES NOT SAVED: WRITE-BACK OFF";
    }
  } else if (!F[0].path[0] && !F[1].path[0]) {
    why = a->trk.cue_other      ? "the stick holds another file at this track's path"
          : a->trk.track_remote ? "the track is on the other player's stick"
                                : "the track had no ANLZ file at load";
    toast = a->trk.cue_other      ? "OTHER USB: CUES NOT SAVED"
            : a->trk.track_remote ? "CUES NOT SAVED: LINK TRACK"
                                  : "CUES NOT SAVED: NO ANLZ FILE";
  } else if (a->trk.cue_lossy) {
    snprintf(w, sizeof w, "the player holds this track's cue list only in part (%d left out)", a->trk.cue_lossy);
    why = w;
    toast = a->trk.cue_damaged ? "CUES NOT SAVED: FILE DAMAGED" : "CUES NOT SAVED: LIST TOO BIG";
  }
  if (why) {
    app_cue_settled(a, S->gen);
    app_cue_dropped(a, why, S->heals ? 0 : toast);
    return 0;
  }
  S->what = APP_SAVE_CUES;
  S->no = ++a->sv.no;
  memcpy(S->anlz, F, sizeof S->anlz);
  S->load = a->dk.load_gen;
  /* (old memory points alone are the .DAT's matter: the .EXT is let be, which is the longer one by far) */
  S->let_be = S->heals && a->trk.heals == MDJ_OLD_POINTS;
  S->last = 0;
  a->trk.saving_gen = S->gen;
  return 1;
}

/* writes the deck's cue points, with what rekordbox had stored with them, into the track's two ANLZ files. Without a
 * stick the change waits for one. now: the time that a next try counts from */
MDJ_TAKES_DECK_LOCK
static void app_save_cues(app_t *a, int64_t now) {
  const int64_t t = mdj_now_us();
  /* (the stick asked for first: cue_write is 0 as long as it is out) */
  if (!a->usb.stick_present || a->sv.job.running)
    return;
  if (app_cue_copy(a, &a->sv.now))
    app_save_begin(a, now, t);
}

/* is there no place for the changes of the track on the deck? One save is under way, another waits behind it, and the
 * deck has a change that neither has. A load waits then (app_ld_begin) */
MDJ_TAKES_DECK_LOCK
static int app_save_full(app_t *a) {
  return a->sv.next.what && app_cue_pending(a);
}

/* the track is about to leave the deck: what has changed in its cue points goes with a save, now or behind the one
 * under way. (Old lists alone are left for the track's next load) */
MDJ_TAKES_DECK_LOCK
static void app_cue_leave(app_t *a) {
  const int64_t t = mdj_now_us();
  while (app_save_full(a)) { /* (not by a load, which has waited already) */
    app_save_poll(a);
    usleep(2000);
  }
  if (!app_cue_pending(a))
    return;
  if (!a->usb.stick_present) {
    app_cue_dropped(a, "the stick is out, and the track is unloaded", "CUES NOT SAVED: USB REMOVED");
    return;
  }
  const int waits = a->sv.job.running;
  app_save_t *S = waits ? &a->sv.next : &a->sv.now;
  if (!app_cue_copy(a, S))
    return;
  S->last = 1;
  if (!waits)
    app_save_begin(a, mdj_now_us(), t);
}

/* three tries have failed, or the stick cannot be written at all: none more until it is mounted anew. Old lists alone
 * are given up by themselves: what the DJ sets has tries of its own, and the words for it. What the log says of it */
MDJ_TAKES_DECK_LOCK
static const char *app_cue_give_up(app_t *a, const app_save_t *S, int here) {
  if (here)
    app_cue_settled(a, S->gen);
  if (S->heals)
    a->trk.heal_fail = 3;
  else
    a->trk.cue_write = 0;
  return a->trk.cue_write ? "old lists stay as they are" : "cue write-back off";
}

/* the stick went out while the cue points were being written. Those of the track on the deck (here) wait for it */
static void app_cues_cut(app_t *a, const app_save_t *S, int here) {
  if (here) {
    a->trk.cue_change_us = app_now(a);
    fprintf(stderr, "cues: the stick went out during the write: the change waits for it\n");
  } else
    app_cue_dropped(a, "the stick is out, and the track is unloaded", S->heals ? 0 : "CUES NOT SAVED: USB REMOVED");
}

/* a write of the cue points has failed: it is tried again, or it was the last try. 1: again, and now, for its track has
 * left the deck meanwhile. c, w: of each file its error, and whether it was written */
MDJ_TAKES_DECK_LOCK
static int app_cues_failed(app_t *a, const app_save_t *S, int here, const int c[2], const int w[2]) {
  int *fail = S->heals ? &a->trk.heal_fail : &a->trk.cue_fail;
  a->trk.cue_save_errors++;
  ++*fail;
  const char *why = S->err ? strerror(S->err) : "",
             *chg = w[0]   ? (w[1] ? "both" : "the DAT only")
                    : w[1] ? "the EXT only"
                           : "neither file",
             *uns = c[0] == 1 || c[1] == 1 ? ", not known to be on the stick" : "";
  if (*fail >= 3 || !a->trk.cue_write) {
    /* (cue_write is 0: the kernel has locked the stick during this write, app_stick_rw. No other try) */
    const int kro = !a->trk.cue_write, tries = *fail;
    fprintf(
        stderr,
        "cues: write failed %d times in a row (DAT %d, EXT %d%s%s; %s written%s): %s until the stick is re-inserted\n",
        tries, c[0], c[1], *why ? ": " : "", why, chg, uns, app_cue_give_up(a, S, here));
    if (!S->heals)
      app_toast(a, kro ? "USB READ-ONLY: CUES NOT SAVED" : "USB WRITE ERROR: CUES NOT SAVED");
    return 0;
  }
  /* (the try that a track's unload has: of what the DJ has set, if no newer change of it waits) */
  const int more = !here && !S->last && !S->heals && !(a->sv.next.what && a->sv.next.load == S->load);
  /* (made at once, so the two count as one: else a bad moment, as two tracks leave the deck, would use up all three) */
  *fail -= more;
  const int64_t back = *fail == 1 ? 3500000 : 13500000;
  char tl[64];
  snprintf(tl, sizeof tl,
           S->last ? ", and the track is unloaded: not tried again"
           : here  ? " — retry in %d s"
           : more  ? ", and the track is unloaded: once more"
                   : ", and the track is unloaded",
           (int)((back + 1500000) / 1000000));
  fprintf(stderr, "cues: write failed (DAT %d, EXT %d%s%s; %s written%s)%s\n", c[0], c[1], *why ? ": " : "", why, chg,
          uns, tl);
  /* (old lists that were to be put right do not put off what the DJ has set meanwhile) */
  if (here && !(S->heals && app_cue_pending(a)))
    a->trk.cue_change_us = (a->simu.sim ? a->sv.t0_us : mdj_now_us()) + back;
  if (S->last)
    app_cue_dropped(a, "the write failed, and the track is unloaded", "USB WRITE ERROR: CUES NOT SAVED");
  return more;
}

/* what became of a save of the cue points. 1: it is to be tried once more, now. here: its track is on the deck, and
 * stays there. (One that is about to leave it is there still where the save has ended at once, as on a stick that has
 * just gone: app_cue_leave) */
MDJ_TAKES_DECK_LOCK
static int app_cues_saved(app_t *a, app_save_t *S) {
  const int here = a->trk.have_track && S->load == a->dk.load_gen && !S->last, *r = S->r, *res = S->res;
  if (here) {
    memcpy(a->trk.anlz, S->anlz, sizeof a->trk.anlz);
    a->trk.saving_gen = 0;
  }
  /* a file that was written but perhaps did not reach the stick (1) counts as failed, and is written again. If it
   * counted as saved, and the stick had kept the old file, the change would be lost */
  /* w: it was written. c: its error; 1 for perhaps not on the stick, 0 for none, or none of this file's */
  int w[2], c[2];
  for (int k = 0; k < 2; k++) {
    w[k] = res[k] == 0 || res[k] == 1;
    c[k] = r[k] < 0 ? r[k] : res[k] < 0 && res[k] != -4 ? res[k] : res[k] == 1;
  }
  if (!S->rwe && !c[0] && !c[1] && (w[0] || w[1])) {
    if (here) {
      pthread_mutex_lock(&a->dk.mx);
      a->trk.cues = S->cues;
      a->trk.saved_gen = S->gen;
      pthread_mutex_unlock(&a->dk.mx);
    }
    a->trk.cue_saves++;
    *(S->heals ? &a->trk.heal_fail : &a->trk.cue_fail) = 0;
    fprintf(stderr, "cues: wrote %d entries (DAT %s, EXT %s)\n", S->cues.n, res[0] == 0 ? "ok" : "absent",
            res[1] == 0 ? "ok"
            : S->let_be ? "let be"
                        : "absent");
    return 0;
  }
  if (app_stick_away(a)) {
    app_cues_cut(a, S, here);
    return 0;
  }
  if (r[0] == -2 || r[1] == -2) {
    S->anlz[0].path[0] = S->anlz[1].path[0] = 0;
    if (here) {
      a->trk.anlz[0].path[0] = a->trk.anlz[1].path[0] = 0;
      a->trk.cue_other = 1;
      app_cue_settled(a, S->gen);
    }
    fprintf(
        stderr,
        "cues: the stick's %s is not the file this track was loaded from, or is gone (another stick?): not written, no cue write-back for this track\n",
        r[0] == -2 ? "DAT" : "EXT");
    if (!S->heals)
      app_toast(a, "OTHER USB: CUES NOT SAVED");
    return 0;
  }
  if (S->rwe) {
    /* (no new try every 1.5 s on a stick that cannot be written: it is off until the stick is put in again) */
    a->trk.cue_save_errors++;
    fprintf(stderr, "cues: %s cannot be written (%s): %s until the stick is re-inserted\n", a->usb.stick,
            strerror(S->rwe), app_cue_give_up(a, S, here));
    if (!S->heals)
      app_toast(a, "USB READ-ONLY: CUES NOT SAVED");
    return 0;
  }
  return app_cues_failed(a, S, here, c, w);
}

/* ---------- a save taken over ---------- */
static int app_stick_probe(app_t *a);
MDJ_TAKES_DECK_LOCK
static void app_stick_gone(app_t *a);

static const char *app_save_name(const app_save_t *S) {
  return S->what == APP_SAVE_CUES       ? "the cue points"
         : S->what == APP_SAVE_SETTINGS ? "the settings"
                                        : "read-only again";
}

/* a save that has not ended after so long, us: the stick does not answer. Said once a save, for the watchdog sees the
 * main loop alone. DECISIONS Q290 */
#define MDJ_SAVE_SLOW_US 20000000

static void app_save_slow(app_t *a, int64_t t) {
  const app_save_t *S = &a->sv.now;
  if (a->sv.slow || t - a->sv.begun_us < MDJ_SAVE_SLOW_US)
    return;
  a->sv.slow = 1;
  fprintf(stderr, "save: %s: not done after %d s: the stick does not answer\n", app_save_name(S),
          MDJ_SAVE_SLOW_US / 1000000);
  if (S->what != APP_SAVE_RO && !(S->what == APP_SAVE_CUES && S->heals))
    app_toast(a, "USB SLOW: NOT SAVED YET");
}

/* the stick is still writable, since a save could not make it read-only again: that alone is tried again, after 5 s, 10
 * s, 20 s, and at last once a minute. Not while the deck has something to write, for that ends with it too. at_once:
 * the player's end, which does not wait for that */
MDJ_TAKES_DECK_LOCK
static void app_save_ro(app_t *a, int at_once) {
  const int due = at_once || (app_now(a) >= a->sv.rw_us && !app_cue_pending(a));
  if (!a->sv.rw || !a->usb.stick_present || !due)
    return;
  a->sv.now.what = APP_SAVE_RO;
  a->sv.now.no = ++a->sv.no;
  app_save_begin(a, app_now(a), mdj_now_us());
}

/* the save that waited begins. If it is of the same track as the one before it, its files are as that one has left
 * them. Where it cannot be made any more the screen says so, whatever became of the one before: that one may have gone
 * well, with the kernel's lock found at its end, or it was of old lists, or of the settings */
MDJ_TAKES_DECK_LOCK
static void app_save_next(app_t *a) {
  app_save_t *S = &a->sv.now, *N = &a->sv.next;
  const int ro = S->rwe || !a->usb.stick_write;
  if (S->what == APP_SAVE_CUES && S->load == N->load)
    memcpy(N->anlz, S->anlz, sizeof N->anlz);
  *S = *N;
  N->what = 0;
  const char *why = 0, *toast = 0;
  if (!a->usb.stick_present) {
    why = "the stick is out, and the track is unloaded";
    toast = "CUES NOT SAVED: USB REMOVED";
  } else if (!a->trk.cue_write) {
    why = "cue write-back is off";
    toast = ro ? "USB READ-ONLY: CUES NOT SAVED" : "USB WRITE ERROR: CUES NOT SAVED";
  } else if (!S->anlz[0].path[0] && !S->anlz[1].path[0]) {
    why = "the stick holds another file at this track's path";
    toast = "OTHER USB: CUES NOT SAVED";
  }
  if (!why) {
    app_save_begin(a, app_now(a), mdj_now_us());
    return;
  }
  app_cue_dropped(a, why, toast);
  MDJ_STORE(a->sv.done, S->no);
}

/* once a pass, and at the player's end: a save that has ended is taken over, and what waits behind it begins. 1: a save
 * is under way */
MDJ_TAKES_DECK_LOCK
static int app_save_poll(app_t *a) {
  app_save_t *S = &a->sv.now;
  const int64_t t = mdj_now_us();
  if (!a->sv.job.running) {
    app_stick_locked(a);
    app_save_ro(a, 0);
    return a->sv.job.running;
  }
  if (mdj_job_busy(&a->sv.job)) {
    app_save_slow(a, t);
    return 1;
  }
  mdj_job_join(&a->sv.job);
  app_stick_locked(a);
  /* (a pull is looked for once a second, app_unit_stick; and here, where it may be why a write has failed) */
  if ((S->err || S->rwe || S->r[0] < 0 || S->r[1] < 0) && a->usb.stick_present && !app_stick_probe(a))
    app_stick_gone(a);
  if (S->ro >= 0) {
    a->sv.rw_back = !a->sv.rw ? 5000000 : a->sv.rw_back < 30000000 ? 2 * a->sv.rw_back : 60000000;
    a->sv.rw = S->ro && !app_stick_away(a);
    a->sv.rw_us = app_now(a) + a->sv.rw_back;
  }
  if (a->sv.umount) {
    a->sv.umount = 0;
    umount2(a->usb.stick, MNT_DETACH);
  }
  int again = 0;
  if (S->what == APP_SAVE_CUES)
    again = app_cues_saved(a, S);
  else if (S->what == APP_SAVE_SETTINGS)
    app_settings_saved(a, S);
  if (!a->simu.sim || a->simu.sim_net)
    fprintf(stderr, "save: %s: %lld ms; the main loop was held for %.1f ms\n", app_save_name(S),
            (long long)((t - a->sv.begun_us) / 1000), (double)(a->sv.held_us + mdj_now_us() - t) / 1e3);
  if (again) {
    S->last = 1;
    app_save_begin(a, app_now(a), mdj_now_us());
    return a->sv.job.running;
  }
  MDJ_STORE(a->sv.done, S->no);
  if (a->sv.next.what)
    app_save_next(a);
  return a->sv.job.running;
}

/* the save of one of these two files that is not over yet: its number, or 0. A load of that track waits for it
 * (app_ld_t.after) */
static uint32_t app_save_of(const app_t *a, const char *dat, const char *ext) {
  const app_save_t *all[2] = {a->sv.next.what ? &a->sv.next : 0, a->sv.job.running ? &a->sv.now : 0};
  for (int i = 0; i < 2; i++)
    if (all[i] && all[i]->what == APP_SAVE_CUES &&
        ((*dat && !strcmp(all[i]->anlz[0].path, dat)) || (*ext && !strcmp(all[i]->anlz[1].path, ext))))
      return all[i]->no;
  return 0;
}

/* the main loop waits for all of them: only where it has to read a track itself, for no thread could start */
MDJ_TAKES_DECK_LOCK
static void app_save_wait(app_t *a) {
  while (app_save_poll(a))
    usleep(2000);
}

/* the player's end: the save under way, and then what is still to be written, the cue points before the settings; and
 * the stick read-only. All that in so long, us, at most. A save that is at work after that ends with the process, and
 * to the stick this is as if it had been pulled there: each file is the old one or the new one, whole. Nobody else has
 * the stick meanwhile: the checker waits for the player's end without a limit of its own, and that comes only when the
 * last of its threads has left the kernel (SAFETY B3) */
#define MDJ_SAVE_END_US 30000000

MDJ_TAKES_DECK_LOCK
static void app_save_end(app_t *a) {
  const int64_t until = mdj_now_us() + MDJ_SAVE_END_US;
  a->proc.hb_last_us = 0;
  for (int step = 0;;) {
    app_heartbeat(a);
    if (app_save_poll(a)) {
      if (mdj_now_us() > until) {
        fprintf(stderr, "save: %s: not done after %d s: left to itself\n", app_save_name(&a->sv.now),
                MDJ_SAVE_END_US / 1000000);
        break;
      }
      usleep(5000);
      continue;
    }
    if (++step > 3 || !a->usb.stick_present)
      break;
    if (step == 1 && app_cue_pending(a))
      app_save_cues(a, mdj_now_us());
    if (step == 2)
      app_settings_flush(a);
    if (step == 3)
      app_save_ro(a, 1);
  }
  /* (what comes behind this has a minute of its own before the checker ends the player) */
  a->proc.hb_last_us = 0;
  app_heartbeat(a);
}

/* in each pass while every 16th frame stands, so for a moment about twice a second: the decoder learns of a CUE point
 * that has moved, and the cue points are written 1.5 s after their last change. Old lists alone wait until the decoder
 * has filled the window too: until then it reads the stick all the time */
MDJ_TAKES_DECK_LOCK
static void app_cue_tick(app_t *a, int64_t now) {
  /* (under the lock: the 1 ms reader moves the CUE point too) */
  uint32_t cf[MDJ_PCM_NCUE], gen = 0;
  int nc = -1, nb = 0;
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck && a->dk.deck->cue != a->trk.synced_cue)
    nc = app_cue_frames(a, cf, &nb);
  if (a->dk.deck)
    gen = a->dk.deck->cue_gen;
  pthread_mutex_unlock(&a->dk.mx);
  if (nc >= 0)
    mdj_pcm_set_cues(&a->dec.win, cf, nc, nb);
  if (!gen) /* (no deck, or nothing has changed on it. While a track loads the window is the loader's) */
    return;
  if (gen != a->trk.seen_gen) {
    a->trk.seen_gen = gen;
    a->trk.cue_change_us = now;
  }
  if (gen != a->trk.saved_gen && now - a->trk.cue_change_us > 1500000 &&
      (gen != a->trk.heal_gen || a->dec.win.kind == MDJ_PCM_K_IDLE) && app_save_may(a, now - a->trk.cue_change_us))
    app_save_cues(a, now);
}
