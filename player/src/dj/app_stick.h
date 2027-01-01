/* app_stick.h — the stick: found, gone, mounted again; its keymap, its settings and its library taken.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * Threads: the main loop's, all of it: app_mount_stick at the start, and then a look once a second. Is the stick out,
 * app_stick_gone lets go of it. Has its mount vanished, app_stick_remount makes a new one. While there is no library,
 * app_mount_stick tries again. Neither of these two while a save is at work on the stick (app_unit_stick). No caller
 * holds the deck lock. It is taken to put the keymap in place and to let the library go.
 *
 * sysblock(), which names /sys/block, stands in mdj_player.c right above this part's line: firmware/brick_audit.py (R7)
 * allows that path in that file alone. */
#ifndef APP_STICK_H
#define APP_STICK_H

/* where the player makes a partition's node when /dev has none for it (mdj_stick_candidates) */
static const char *nodedir(void) {
  const char *e = getenv("MDJ_NODEDIR");
  return e && *e ? e : "/tmp/mdj_dev";
}

/* mounts it read-only, as a FAT with the options that the stock app uses, else as NTFS. 1: a FAT; 2: NTFS; 0:
 * neither */
static int stick_try_mount(const char *node, const char *dir) {
  return mount(node, dir, "vfat", MS_RDONLY | MS_NOATIME, "utf8") == 0 ? 1
         : mount(node, dir, "ntfs", MS_RDONLY, "nls=utf8") == 0        ? 2
                                                                       : 0;
}

/* is the device behind the mount still there? /sys says so without touching it (/sys/block/sda/sda1), and without /sys
 * the node itself, which udev removes. In the simulator its USB events say it */
static int app_stick_probe(app_t *a) {
  if (a->simu.sim)
    return !a->simu.sim_usb_absent;
  if (!a->usb.stick_dev[0])
    return 1;
  const char *base = strrchr(a->usb.stick_dev, '/');
  base = base ? base + 1 : a->usb.stick_dev;
  char disk[96];
  snprintf(disk, sizeof disk, "%s", base);
  /* sda1 -> sda */
  size_t l = strlen(disk);
  while (l > 1 && disk[l - 1] >= '0' && disk[l - 1] <= '9')
    disk[--l] = 0;
  char p[224];
  struct stat st;
  const char *sb = sysblock();
  if (stat(sb, &st) == 0) {
    if (strcmp(disk, base))
      snprintf(p, sizeof p, "%s/%s/%s", sb, disk, base);
    else
      snprintf(p, sizeof p, "%s/%s", sb, disk);
    return stat(p, &st) == 0;
  }
  return stat(a->usb.stick_dev, &st) == 0;
}

/* the stick is out: nothing touches it from here on, and its library and its mount go. The deck plays on with what is
 * decoded, up to 40 s, and is paused when that runs out (app_stick_dry). Nothing is written until a stick is back */
MDJ_TAKES_DECK_LOCK
static void app_stick_gone(app_t *a) {
  if (!a->usb.stick_present)
    return;
  /* (the next stick is looked at afresh, for MDJ_STOCK and for a keymap. While a track loads the window is the
   * loader's, so its underruns are read only with a track in place) */
  a->usb.stick_present = 0;
  a->usb.stick_write = 0;
  a->trk.cue_write = 0;
  a->usb.under_at_gone = a->trk.have_track ? a->dec.win.underruns : 0;
  a->usb.hatch_checked = 0;
  a->usb.km_read = 0;
  /* a load from the stick stops, and one from it that waits for its turn is dropped */
  if (a->load.loading && !a->ldr.ld.remote) {
    mdj_job_cancel(&a->load.ldj);
    fprintf(stderr, "usb: the stick is out: the load from it stops\n");
  }
  if (a->load.ld_have_next && !a->load.ld_next.remote)
    a->load.ld_have_next = 0;
  /* (TRACK SEARCH or CONTINUE, on its way along one of its lists) */
  if (a->load.walk.dir && !a->load.walk.remote) {
    a->load.walk.dir = 0;
    app_ld_await(a);
  }
  /* (a library that could not be read is tried again) */
  a->usb.bad_pdb_size = a->usb.bad_pdb_mtime = a->usb.bad_pdb_ino = 0;
  a->usb.bad_pdb = 0;
  if (a->trk.have_track && !a->trk.track_remote)
    mdj_src_offline(&a->dec.src, 1);
  if (a->net.link_serving)
    mdj_link_serve_on(&a->net.link, 0);
  /* (freed after the lock: nothing is allocated or freed under it) */
  mdj_lib_t old = a->nav.lib;
  int had = a->nav.have_lib;
  pthread_mutex_lock(&a->dk.mx);
  /* (the browser's index of a playlist stays: app_browse_reset) */
  if (had) {
    memset(&a->nav.lib, 0, sizeof a->nav.lib);
    a->nav.have_lib = 0;
    if (!a->nav.browse_remote) {
      uint32_t *keep = a->nav.br.idx;
      memset(&a->nav.br, 0, sizeof a->nav.br);
      a->nav.br.idx = keep;
      a->nav.br_art_ok = 0;
      a->nav.br_art_id = 0;
    }
  }
  if (a->ui.screen == SCREEN_BROWSE && !a->nav.browse_remote)
    a->ui.screen = SCREEN_DECK;
  pthread_mutex_unlock(&a->dk.mx);
  if (had)
    mdj_lib_free(&old);
  if (a->sv.job.running) {
    /* (a save is at work there. Its paths are to lead to this stick until it has ended: app_save_poll) */
    mdj_job_cancel(&a->sv.job);
    a->sv.umount = 1;
  } else if (!a->simu.sim)
    umount2(a->usb.stick, MNT_DETACH);
  a->trk.meta.no_usb = 1;
  fprintf(stderr, "usb: %s removed (track %s)\n", a->usb.stick_dev[0] ? a->usb.stick_dev : "stick",
          a->trk.have_track ? "keeps playing from the window" : "none loaded");
  app_toast(a, "USB REMOVED");
}

/* the stick is out, and what was decoded has run out: the deck is paused. Once a pass */
MDJ_TAKES_DECK_LOCK
static void app_stick_dry(app_t *a) {
  if (a->usb.stick_present || a->trk.track_remote || !app_has_deck(a) || a->dec.win.underruns <= a->usb.under_at_gone)
    return;
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck->clk.playing) {
    mdj_deck_stop(a->dk.deck, MDJ_STANDS_HERE);
    app_toast(a, "USB REMOVED: PAUSED");
  }
  pthread_mutex_unlock(&a->dk.mx);
}

/* the device is there, but our mount of it is gone: Gemini's cdmp_supervisor unmounts it when EJECT is held for long
 * (`umount -l /tmp/0`; mdj_hatch.h). It is mounted again, and all goes on. The track in place reads on through the old
 * mount, and the library in memory names the same paths */
static void app_stick_remount(app_t *a) {
  int fs = a->simu.sim ? !a->simu.sim_usb_absent : stick_try_mount(a->usb.stick_dev, a->usb.stick);
  if (fs) {
    /* (in the simulator the state of its USB says whether the mount goes well) */
    if (!a->simu.sim)
      a->usb.stick_fs = fs;
    a->sv.rw = 0;
    app_settings_rearm(a); /* (the settings have three tries for each mount, and this is one) */
    fprintf(stderr, "usb: the mount of %s on %s had vanished (long-EJECT umount?): mounted again\n", a->usb.stick_dev,
            a->usb.stick);
    return;
  }
  fprintf(stderr, "usb: the mount of %s on %s vanished and the device will not mount again: treated as removed\n",
          a->usb.stick_dev, a->usb.stick);
  app_stick_gone(a);
}

/* the longest MDJ_KEYMAP.txt that is read. The 1,000 lines that are looked at need no more. It is read by the main
 * loop, a character at a time, and on a damaged FAT it could claim to have 2 GB. FINDINGS Addendum 102 §2 */
#define MDJ_KEYMAP_MAX (128u << 10)

/* the keymap made afresh for this stick: the defaults, then its MDJ_KEYMAP.txt, then what this type of unit has for the
 * keys that the file does not name. (At the first mount the type is not known yet: km_unit.) So nothing that one
 * stick's file has set holds on the next. PLAY and CUE are the exception, for only the MDJ-900 has them by default.
 * Where neither the defaults nor the file give them a button, they keep the one they have, unless the file takes it
 * away (PLAY=-). It returns how many lines of the file count; *kold: how many are of the old form NAME=word:bit, which
 * is ignored */
MDJ_TAKES_DECK_LOCK
static int app_km_build(app_t *a, int *kold) {
  char p[300];
  snprintf(p, sizeof p, "%s/MDJ_KEYMAP.txt", a->usb.stick);
  mdj_keymap_t km;
  mdj_keymap_default(&km);
  mdj_led_reset();
  int ov = 0;
  struct stat st;
  if (!stat(p, &st) && st.st_size > (off_t)MDJ_KEYMAP_MAX)
    fprintf(stderr, "keymap: MDJ_KEYMAP.txt is longer than %u KB: nothing in it is read\n", MDJ_KEYMAP_MAX >> 10);
  else
    ov = mdj_keymap_load(&km, p, kold, mdj_led_map_line);
  if (a->inp.km_unit) {
    mdj_keymap_unit(&km, a->inp.unit_type);
    mdj_led_unit(a->inp.unit_type);
  }
  for (int i = 0; i < 2; i++) {
    int k = i ? K_CUE : K_PLAY;
    if (km.bank[k] < 0 && !km.named[k] && a->inp.km.bank[k] >= 0) {
      km.bank[k] = a->inp.km.bank[k];
      km.centre[k] = a->inp.km.centre[k];
      km.win[k] = a->inp.km.win[k];
      km.layer[k] = a->inp.km.layer[k];
    }
  }
  /* (made in a copy and put in place under the lock, for the 1 ms reader decodes the keys with it. The track in place
   * keeps the JOG= it was loaded with) */
  pthread_mutex_lock(&a->dk.mx);
  a->inp.km = km;
  pthread_mutex_unlock(&a->dk.mx);
  return ov;
}

/* the stick's export.pdb has no track this player can read (n: what mdj_lib_load gave): it is not looked at again until
 * it changes. A damaged one says so, here and where the list would stand: NO REKORDBOX LIBRARY ON THE STICK would send
 * the DJ to look for another fault */
static int app_lib_unread(app_t *a, const char *p, const struct stat *st, int n) {
  a->usb.bad_pdb_size = st->st_size;
  a->usb.bad_pdb_mtime = st->st_mtime;
  a->usb.bad_pdb_ino = st->st_ino;
  a->usb.bad_pdb = n < 0 || a->nav.lib.left.broken;
  memset(&a->nav.lib, 0, sizeof a->nav.lib); /* (mdj_lib_load has freed what it took) */
  fprintf(stderr, "library: %s has no track this player can read: browsing stays off until it changes%s\n", p,
          a->usb.bad_pdb ? " (it is damaged)" : "");
  if (a->usb.bad_pdb)
    app_toast(a, MDJ_LIB_LOST);
  return -1;
}

/* looks for a stick where none is mounted, and takes what is on it: the hatch, the keymap, the library, the settings,
 * My Settings. How many tracks there are, or -1: no library, or the unit is handed to the stock app */
MDJ_TAKES_DECK_LOCK
static int app_mount_stick(app_t *a) {
  if (a->simu.sim && a->simu.sim_usb_absent)
    return -1;
  char p[300];
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox/export.pdb", a->usb.stick);
  struct stat st;
  if (stat(p, &st) != 0 && !a->usb.stick_present && !a->simu.sim) {
    mkdir(a->usb.stick, 0755);
    /* every partition of every stick, as mdj_checker.sh does it at the unit's start (mdj_stick.h). The first with a
     * library is taken, else the first that can be mounted. MDJ_STOCK on any of them hands the unit to the stock app */
    mdj_stick_cand_t c[MDJ_STICK_MAXCAND];
    int n = mdj_stick_candidates(sysblock(), "/dev", nodedir(), c, MDJ_STICK_MAXCAND);
    if (n < 0) {
      /* (without /sys: the usual names) */
      static const char *fb[] = {"/dev/sda1", "/dev/sda", "/dev/sdb1", "/dev/sdb",
                                 "/dev/sdc1", "/dev/sdc", "/dev/sdd1", "/dev/sdd"};
      n = 0;
      for (int i = 0; i < (int)(sizeof fb / sizeof *fb); i++) {
        memset(&c[n], 0, sizeof c[n]);
        snprintf(c[n].node, sizeof c[n].node, "%s", fb[i]);
        snprintf(c[n].name, sizeof c[n].name, "%s", fb[i] + 5);
        n++;
      }
    }
    int first = -1, use = -1;
    for (int i = 0; i < n && use < 0; i++) {
      int fs = stick_try_mount(c[i].node, a->usb.stick);
      if (!fs)
        continue;
      a->usb.stick_fs = fs;
      if (mdj_hatch_dir(a->usb.stick)) {
        snprintf(a->usb.stick_dev, sizeof a->usb.stick_dev, "%s", c[i].node);
        a->usb.stick_present = 1;
        a->usb.hatch_checked = 1;
        fprintf(stderr, "usb: MDJ_STOCK on %s: handing the unit to the stock app\n", c[i].node);
        app_request_handover(a, "MDJ_STOCK on the stick");
        return -1;
      }
      if (stat(p, &st) == 0)
        use = i;
      else {
        if (first < 0)
          first = i;
        umount2(a->usb.stick, MNT_DETACH);
      }
    }
    int fs = use < 0 && first >= 0 ? stick_try_mount(c[first].node, a->usb.stick) : 0;
    if (fs) {
      use = first;
      a->usb.stick_fs = fs;
    }
    if (use >= 0) {
      snprintf(a->usb.stick_dev, sizeof a->usb.stick_dev, "%s", c[use].node);
      a->usb.stick_present = 1;
      a->usb.hatch_checked = 1;
    }
  }
  /* MDJ_STOCK on the stick hands the unit to the stock app, asked once for each stick. It needs no library: a stick
   * with only that file and the stock firmware on it has to work. mdj_checker.sh looks for it as the unit starts, and
   * this finds it on a stick that is put in later */
  if ((a->usb.stick_present || a->simu.sim) && !a->usb.hatch_checked) {
    a->usb.hatch_checked = 1;
    if (mdj_hatch_dir(a->usb.stick)) {
      fprintf(stderr, "usb: MDJ_STOCK on the stick: handing the unit to the stock app\n");
      app_request_handover(a, "MDJ_STOCK on the stick");
      return -1;
    }
  }
  /* its MDJ_KEYMAP.txt, once for each stick, with or without a library on it. DECISIONS Q274 */
  if ((a->usb.stick_present || a->simu.sim) && !a->usb.km_read) {
    a->usb.km_read = 1;
    int kold = 0, ov = app_km_build(a, &kold);
    if (kold)
      fprintf(
          stderr,
          "keymap: %d line(s) of MDJ_KEYMAP.txt in the old NAME=word:bit form ignored: the buttons are ladder values, NAME=Bbank:centre (mdj_input_test shows them)\n",
          kold);
    fprintf(stderr, "keymap overrides: %d\n", ov);
    /* (for its ROTATE=) */
    app_fb_rot(a, 0);
  }
  if (stat(p, &st) != 0)
    return -1;
  /* (the one that could not be read a second ago: app_lib_unread) */
  if ((int64_t)st.st_size == a->usb.bad_pdb_size && (int64_t)st.st_mtime == a->usb.bad_pdb_mtime &&
      (int64_t)st.st_ino == a->usb.bad_pdb_ino)
    return -1;
  /* (a long track of the other player's can be in place. Where the library needs the room, its 3-band waveform goes) */
  app_ram_fit(a, MDJ_LIB_RAM_MAX, MDJ_PCM_POINTS, MDJ_PLAYER_RAM);
  int n = mdj_lib_load(&a->nav.lib, p);
  if (n <= 0)
    return app_lib_unread(a, p, &st, n);
  a->usb.bad_pdb = 0;
  a->nav.have_lib = 1;
  a->nav.lib_mt = (int64_t)st.st_mtime;
  /* (dec.src is the loader's while a track loads, so it is read only with a track in place) */
  int back = !a->usb.stick_present || (a->trk.have_track && a->dec.src.offline);
  a->usb.stick_present = 1;
  a->trk.meta.no_usb = 0;
  if (a->net.link_serving)
    mdj_link_serve_on(&a->net.link, 1);
  /* (the decoder opens the track's file anew, and goes on) */
  if (a->trk.have_track && a->dec.src.offline) {
    a->dec.mp3_reopen = 1;
  }
  if (back && a->trk.have_track) {
    app_toast(a, "USB READY");
    fprintf(stderr, "usb: stick back (%s), library reloaded\n", a->usb.stick_dev[0] ? a->usb.stick_dev : a->usb.stick);
  }
  /* (MDJ_READONLY in the stick's root, in any case and with any extension, for Notepad makes it MDJ_READONLY.txt) */
  a->usb.stick_write = !mdj_dir_readonly(a->usb.stick);
  a->sv.locked = a->sv.rw = 0;
  a->trk.cue_fail = a->trk.heal_fail = 0;
  /* this stick's own settings win over a change that is still pending from the one before */
  if (!a->cfg.settings_from_arg) {
    snprintf(a->cfg.set.path, sizeof a->cfg.set.path, "%s/MDJ/mdj_settings.txt", a->usb.stick);
    int ns = mdj_settings_load(&a->cfg.set, NULL);
    app_audio_cli(a);
    a->cfg.set.dirty = 0;
    app_settings_rearm(a);
    if (ns > 0)
      app_apply_settings(a);
    fprintf(stderr, "settings: %s (%d keys)\n", a->cfg.set.path, ns > 0 ? ns : 0);
  }
  /* (after the stick's settings are read, for they can say cue_write=0) */
  a->trk.cue_write = a->cfg.set.cue_write && a->usb.stick_write && (!a->simu.sim || a->simu.sim_save_cues);
  app_rb_settings(a, 0);
  /* the browser at the source's top, and the list in the order that this stick's settings name: so this comes after
   * them */
  if (!a->nav.browse_remote) {
    a->nav.br.sort = a->cfg.set.browse_sort & 3;
    a->nav.br.rows = 18;
    a->nav.br.mode = MDJ_BR_TOP;
    a->nav.br.sel = 0;
    a->nav.br.top = 0;
    a->nav.br.info = 0;
  }
  mdj_lib_sort(&a->nav.lib, a->cfg.set.browse_sort & 3);
  a->nav.lib_srt = (uint8_t)(a->cfg.set.browse_sort & 3);
  fprintf(stderr, "library: %d tracks, %u playlists; cue write-back %s\n", n, a->nav.lib.npl,
          a->trk.cue_write ? "on" : "off");
  app_lib_left_say(a, &a->nav.lib, 1); /* (the last, so that its message stays on the screen) */
  return n;
}

#endif
