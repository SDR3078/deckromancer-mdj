/* app_report.h — what the player writes down for its makers: the first-boot diagnostics, and the per-frame record.
 * A piece of app_screen.h, which alone includes it, and whose head says which thread runs what. */

/* ---------- the first-boot diagnostics: MDJ_DIAG on the stick makes a report in MDJ/diag/N/ (mdj_diag.h) ---------- */
static void diag_screen(app_t *a, const char *l1, const char *l2, const char *l3, const char *l4) {
  if (!a->ui.have_fb)
    return;
  mdj_fb_t *f = &a->ui.fb;
  mdj_fb_clear(f, mdj_rgb565(0, 0, 0));
  mdj_fb_print(f, &MDJ_F_BIG, 10, 20, "DIAGNOSTICS", mdj_rgb565(255, 200, 60), 0);
  if (l1)
    mdj_fb_print(f, &MDJ_F_MED, 10, 80, l1, mdj_rgb565(255, 255, 255), 460);
  if (l2)
    mdj_fb_print(f, &MDJ_F_MED, 10, 110, l2, mdj_rgb565(255, 255, 255), 460);
  if (l3)
    mdj_fb_print(f, &MDJ_F_MED, 10, 140, l3, mdj_rgb565(200, 200, 200), 460);
  if (l4)
    mdj_fb_print(f, &MDJ_F_MED, 10, 200, l4, mdj_rgb565(120, 255, 140), 460);
  mdj_fb_flip(f);
}

/* the diagnostics cannot be made: the screen says why, for 5 s. A unit has no serial console, and the flag stays on the
 * stick: without this the DJ would see nothing, at every start again. The simulator does not wait */
static void diag_refused(app_t *a, const char *l1, const char *l2, const char *l3, const char *l4) {
  diag_screen(a, l1, l2, l3, l4);
  for (int i = 0; i < 10 && !a->simu.sim; i++) {
    usleep(500000);
    app_heartbeat(a);
  }
}

static void app_diag(app_t *a, int kfd) {
  char flag[320];
  snprintf(flag, sizeof flag, "%s/MDJ_DIAG", a->usb.stick);
  struct stat st;
  if (stat(flag, &st) != 0)
    return;
  if (!a->usb.stick_present) {
    fprintf(stderr, "diag: MDJ_DIAG seen but the stick is not mounted?\n");
    return;
  }
  char dir[360];
  int n = 0;
  snprintf(dir, sizeof dir, "%s/PIONEER", a->usb.stick);
  if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
    /* (a new folder is made to last by an fsync of PIONEER/, an old folder, which writes the FAT, then of the folders
     * above the new one, up to the stick's root: app_fsync_chain. Without PIONEER/ nothing is made at all) */
    fprintf(
        stderr,
        "diag: no PIONEER/ on the stick: the diagnostics need a stick with a rekordbox export; nothing written, MDJ_DIAG kept\n");
    diag_refused(a, "The diagnostics need a stick with a rekordbox",
                 "export (PIONEER/): nothing written, MDJ_DIAG kept.", "Starting the player...", 0);
    return;
  }
  if (app_stick_rw(a, 1)) {
    /* (it is left read-only and nothing is tried. No remount either: its check would take a stick that was never
     * writable for one that the kernel has locked, and stop all writes until it is put in again) */
    fprintf(stderr, "diag: the stick cannot be made writable: nothing written, MDJ_DIAG kept\n");
    diag_refused(a, "Could not make this stick writable (write-", "protected?): nothing written, MDJ_DIAG kept.",
                 "Starting the player...", 0);
    return;
  }
  /* one folder after the other, MDJ/, MDJ/diag/, MDJ/diag/N/, and each made to last before anything goes into it
   * (app_fsync_chain). The first two may be there already. Where one fails, nothing more is made */
  for (int lv = 0; lv < 3; lv++) {
    if (lv < 2)
      snprintf(dir, sizeof dir, lv ? "%s/MDJ/diag" : "%s/MDJ", a->usb.stick);
    else
      for (n = 0; n < 1000; n++) {
        snprintf(dir, sizeof dir, "%s/MDJ/diag/%d", a->usb.stick, n);
        if (stat(dir, &st) != 0)
          break;
      }
    if (mkdir(dir, 0755) != 0 && (lv == 2 || errno != EEXIST)) {
      fprintf(stderr, "diag: cannot create %s: %s\n", dir, strerror(errno));
      app_stick_rw(a, 0);
      diag_refused(a, "Could not make the folder for the report on this",
                   "stick: use one that can be written (not NTFS,", "write-protected or full). MDJ_DIAG kept.",
                   "Starting the player...");
      return;
    }
    if (app_fsync_chain(a, dir, 2 - lv) != 0) {
      fprintf(stderr, "diag: %s could not be made durable (%s): nothing written in it\n", dir, strerror(errno));
      app_stick_rw(a, 0);
      diag_refused(a, "The folder for the report did not reach this", "stick: use one that can be written (not NTFS,",
                   "write-protected or full). MDJ_DIAG kept.", "Starting the player...");
      return;
    }
  }
  fprintf(stderr, "diag: writing %s\n", dir);
  /* the flag goes FIRST. The report takes about 53 s, and a crash in the middle would otherwise start it again at every
   * start */
  {
    char fl[400];
    snprintf(fl, sizeof fl, "%s/MDJ_DIAG.done", dir);
    if (rename(flag, fl) != 0)
      fprintf(stderr, "diag: could not rename MDJ_DIAG: %s\n", strerror(errno));
    else {
      mdj_fsync_dir_of(flag);
      mdj_fsync_dir_of(fl);
    }
  }
  diag_screen(a, "Collecting kernel + system information...", 0, 0, 0);
  int found = mdj_diag_system(dir);
  char p[400];
  snprintf(p, sizeof p, "%s/report.txt", dir);
  FILE *r = fopen(p, "w");
  if (r) {
    fprintf(
        r,
        "mdj_player diagnostics\n%d system files copied\nstick: %s on %s\nframebuffer: %s (%dx%d, %d bpp, stride %d, %d page(s))\ncontrol device: %s (unit type ioctl 0x%x -> %s, %d pads, jog display %s)\ninput device: %s\naudio: %s\nlibrary: %u tracks, %u playlists\nsettings: %s\n",
        found, a->usb.stick, a->usb.stick_dev[0] ? a->usb.stick_dev : "(directory)",
        a->ui.have_fb ? "open" : "NOT OPEN", a->ui.fb.w, a->ui.fb.h, a->ui.fb.bpp, a->ui.fb.stride, a->ui.fb.pages,
        a->ui.have_out ? "open" : "NOT OPEN", a->inp.unit_type, a->ui.have_out ? mdj_unit_name(a->inp.unit_type) : "-",
        a->inp.npads,
        a->ui.jog.kind == MDJ_JOG_HT1621    ? "HT1621 rings"
        : a->ui.jog.kind == MDJ_JOG_LEDRING ? "36-LED ring"
                                            : "none",
        kfd >= 0 ? "open" : "NOT OPEN",
        a->au.have_audio      ? "ALSA open"
        : a->au.au_thread_err ? "ALSA open, NO AUDIO THREAD"
                              : "NOT OPEN",
        a->nav.lib.n, a->nav.lib.npl, a->cfg.set.path);
  }
  /* on the unit only: each LED in turn, and then 40 s in which the DJ presses everything once */
  if (a->ui.have_out && !a->simu.sim) {
    if (r)
      fprintf(
          r,
          "LED walk: bit 0 .. bit 31 of the driver's LED state, one at a time, 400 ms each (film the panel; the screen names each step); the USB mux field stays MSD\n");
    for (int bit = 0; bit < 32; bit++) {
      char l[64];
      snprintf(l, sizeof l, "LED WALK  bit %d", bit);
      mdj_out_probe_bit(&a->ui.out, bit);
      diag_screen(a, "Which LED is lit? (film this)", l, 0, 0);
      usleep(400000);
      app_heartbeat(a);
    }
    mdj_out_probe_bit(&a->ui.out, -1);
  }
  if (kfd >= 0 && !a->simu.sim) {
    snprintf(p, sizeof p, "%s/input.txt", dir);
    FILE *o = fopen(p, "w");
    uint8_t rec[MDJ_KEYB_REC], prev[MDJ_KEYB_REC];
    memset(prev, 0, sizeof prev);
    long nrec = 0, lines = 0;
    int64_t t0 = mdj_now_us(), last_draw = 0;
    mdj_input_t in;
    while (mdj_now_us() - t0 < 40 * 1000000LL) {
      int64_t t = mdj_now_us();
      int k = read(kfd, rec, MDJ_KEYB_REC);
      if (k == MDJ_KEYB_REC) {
        nrec++;
        if (memcmp(rec, prev, MDJ_KEYB_REC) || nrec == 1) {
          memcpy(prev, rec, MDJ_KEYB_REC);
          mdj_input_decode(rec, &in);
          if (o) {
            fprintf(
                o,
                "[%ld %.3fs] keys=%08x %08x %08x pitch=%+d rot=%+d jog=%+d touch=%u shift=%u eject=%u knobs=%u,%u,%u raw=",
                nrec, (double)(t - t0) / 1e6, in.keys[0], in.keys[1], in.keys[2], (int)in.pitch, in.rotary, in.jog,
                in.touch, in.shift, in.eject, in.knob[0], in.knob[1], in.knob[2]);
            for (int i = 0; i < MDJ_KEYB_REC; i++)
              fprintf(o, "%02x", rec[i]);
            fputc('\n', o);
            lines++;
          }
        }
      }
      if (t - last_draw > 100000) {
        last_draw = t;
        mdj_input_decode(prev, &in);
        char l3[96], l4[64];
        snprintf(l3, sizeof l3, "keys %08x %08x %08x  pitch %+d  jog %+d", in.keys[0], in.keys[1], in.keys[2],
                 (int)in.pitch, in.jog);
        snprintf(l4, sizeof l4, "%d s left   (%ld records, %ld changes)", (int)(40 - (t - t0) / 1000000), nrec, lines);
        diag_screen(a, "Press every button once. Jog: both ways + touch.",
                    "Pitch fader: end to end. Browse knob: turn + push.", l3, l4);
      }
      app_heartbeat(a);
      usleep(2000);
    }
    if (o)
      fclose(o);
    if (r)
      fprintf(r, "input capture: %ld records in 40 s, %ld changes written to input.txt\n", nrec, lines);
  }
  if (r)
    fclose(r);
  if (a->simu.sim && a->simu.shots) { /* the simulator draws that prompt once, for the gallery of pictures */
    mdj_fb_t fb;
    memset(&fb, 0, sizeof fb);
    fb.w = 480;
    fb.h = 272;
    fb.bpp = 16;
    fb.stride = 960;
    fb.pages = 1;
    fb.len = 480 * 272 * 2;
    fb.mem = calloc(fb.len, 1);
    fb.fd = -1;
    mdj_fb_t keep = a->ui.fb;
    int kf = a->ui.have_fb;
    a->ui.fb = fb;
    a->ui.have_fb = 1;
    diag_screen(a, "Press every button once. Jog: both ways + touch.",
                "Pitch fader: end to end. Browse knob: turn + push.",
                "keys 00000000 00000000 00000000  pitch +0  jog +0", "33 s left   (3512 records, 41 changes)");
    snprintf(p, sizeof p, "%s/diag_screen.ppm", a->simu.shots);
    app_ppm_write(p, &fb);
    a->ui.fb = keep;
    a->ui.have_fb = kf;
    free(fb.mem);
  }
  app_stick_rw(a, 0); /* (the read-only remount brings everything to the stick) */
  fprintf(stderr, "diag: done (%d system files)\n", found);
  diag_screen(a, "Diagnostics written to MDJ/diag/ on the stick.", "Starting the player...", 0, 0);
}

/* ---------- the per-frame record (mdj_framerec.h) ---------- */
/* `: > /tmp/mdj_framerec` starts a recording, removing the file ends it */
#define MDJ_FR_FLAG "/tmp/mdj_framerec"
/* what it has recorded: tools/mdj_net.py fetches it, tools/mdj_framerec.py reads it */
#define MDJ_FR_OUT  "/tmp/mdj_framerec.bin"

/* a frame begins, app_draw's first step: the time, how much is decoded around the playhead, the decoder's level and
 * rule, and the flips so far. The window's words are read without a lock, as hints */
static void app_fr_begin(app_t *a, const mdj_fb_t *f) {
  mdj_fr_rec_t *x = &a->rec.fr_cur;
  memset(x, 0, sizeof *x);
  a->rec.fr_t0 = mdj_now_us();
  a->rec.sim_fr_t = a->simu.sim ? a->rec.sim_fr_t : a->rec.fr_t0;
  x->kind = MDJ_FR_FRAME;
  x->ck[0] = x->ck[1] = MDJ_FR_NONE;
  g_ui_mark[0] = g_ui_mark[1] = 0;
  if (mdj_decprio_high(&a->dec.dprio))
    x->flags |= MDJ_FR_URG0;
  if (a->trk.have_track) {
    uint32_t b = a->dec.win.base, l = a->dec.win.len, w = a->dec.win.want, top = b + l;
    x->ahead_cs = mdj_fr_cs(w >= b && top > w ? top - w : 0, a->trk.rate);
    x->behind_cs = mdj_fr_cs(w > b && w <= top ? w - b : 0, a->trk.rate);
  }
  x->rule = 'U';
  a->rec.fr_copy0 = f->copy_sum_us;
  a->rec.fr_flips0 = f->flips;
}

/* ... it is drawn, app_draw's last step: the checkpoints, and the deck as it was drawn, from its copy */
static void app_fr_drawn(app_t *a, const mdj_deck_t *d) {
  mdj_fr_rec_t *x = &a->rec.fr_cur;
  if (x->kind != MDJ_FR_FRAME)
    return;
  int64_t n = mdj_now_us();
  x->ck[2] = mdj_fr_us(n - a->rec.fr_t0);
  if (g_ui_mark[0])
    x->ck[0] = mdj_fr_us(g_ui_mark[0] - a->rec.fr_t0);
  if (g_ui_mark[1])
    x->ck[1] = mdj_fr_us(g_ui_mark[1] - a->rec.fr_t0);
  if (!d)
    return;
  x->flags |= MDJ_FR_DECK | (d->touched ? MDJ_FR_TOUCHED : 0) | (d->coast ? MDJ_FR_COAST : 0) |
              (d->master_tempo ? MDJ_FR_KEYLOCK : 0) | (d->clk.playing ? MDJ_FR_PLAYING : 0);
  x->jump = d->jump_gen;
  x->rate = d->clk.base_q16 ? (int32_t)(d->clk.rate_q32 / (int64_t)d->clk.base_q16) : 0;
  /* (what the silent stop has held since the last frame; a new deck counts from 0) */
  uint32_t sn = d->clk.stops;
  if (a->rec.fr_stops == 0xffffffffu)
    a->rec.fr_stops = sn;
  x->res = mdj_fr_u16(sn >= a->rec.fr_stops ? sn - a->rec.fr_stops : sn);
  a->rec.fr_stops = sn;
}

/* once a second: each thread's time on the processor and its context switches. The main loop asks for its own here, the
 * others have left theirs */
static void app_fr_second(app_t *a, int64_t t) {
  mdj_fr_rec_t x;
  memset(&x, 0, sizeof x);
  x.kind = MDJ_FR_SECOND;
  volatile uint32_t m[3] = {0, 0, 0};
  app_fr_ru(m);
  x.since = m[0];
  x.flip = m[1];
  x.ck[0] = m[2];
  x.ck[1] = MDJ_LOAD(g_fr_dec.ru[0]);
  x.ck[2] = MDJ_LOAD(g_fr_dec.ru[1]);
  x.dec_us = MDJ_LOAD(g_fr_dec.ru[2]);
  /* (from byte 36 on: mdj_framerec.h) */
  uint32_t v[6];
  for (int i = 0; i < 6; i++)
    v[i] = MDJ_LOAD(g_fr_ru[i / 3][i % 3]);
  memcpy((uint8_t *)&x + 36, v, sizeof v);
  x.flags = (uint8_t)((a->inp.rd_thread ? 1 : 0) | (a->au.have_audio ? 2 : 0));
  mdj_fr_put(&a->rec.fr, t, &x);
}

/* ... it is flipped, or was not: what the decoder and the audio thread have done since the last frame's flip, and the
 * record goes into the ring */
static void app_fr_end(app_t *a, const mdj_fb_t *f) {
  mdj_fr_rec_t *x = &a->rec.fr_cur;
  if (!a->rec.fr.on || x->kind != MDJ_FR_FRAME)
    return;
  int64_t ts = a->rec.sim_fr_t;
  if (f->flips != a->rec.fr_flips0) {
    x->flags |= MDJ_FR_FLIPPED;
    x->flip = mdj_fr_us((int64_t)(f->copy_sum_us - a->rec.fr_copy0));
  }
  x->since = a->rec.fr_prev_t ? mdj_fr_us(ts - a->rec.fr_prev_t) : 0;
  a->rec.fr_prev_t = ts;
  if (mdj_decprio_high(&a->dec.dprio))
    x->flags |= MDJ_FR_URG1;
  uint32_t st = MDJ_LOAD(g_fr_dec.steps), du = MDJ_LOAD(g_fr_dec.dec_us), io = MDJ_LOAD(g_fr_dec.io_us);
  /* (while a track loads, the window is the loader's: its old count stands in) */
  uint32_t rn = MDJ_LOAD(g_fr_au.renders),
           un = a->trk.have_track ? (uint32_t)a->dec.win.underruns : a->rec.fr_last.under;
  x->steps = mdj_fr_u16(st - a->rec.fr_last.steps);
  x->dec_us = du - a->rec.fr_last.dec_us;
  x->io_us = io - a->rec.fr_last.io_us;
  x->renders = mdj_fr_u16(rn - a->rec.fr_last.renders);
  x->underruns = mdj_fr_u16(un - a->rec.fr_last.under);
  a->rec.fr_last.steps = st;
  a->rec.fr_last.dec_us = du;
  a->rec.fr_last.io_us = io;
  a->rec.fr_last.renders = rn;
  a->rec.fr_last.under = un;
  x->render_max_us = __atomic_exchange_n(&g_fr_au.max_us, 0, __ATOMIC_RELAXED);
  x->step = (uint8_t)MDJ_LOAD(g_fr_dec.kind);
  if (a->trk.have_track) {
    x->recentres = (uint16_t)a->dec.win.recentres;
    x->copies = (uint16_t)a->dec.win.copies;
  }
  mdj_fr_put(&a->rec.fr, ts, x);
  x->kind = 0xff;
  if (!a->simu.sim && ts - a->rec.fr_sec_us >= 1000000) {
    a->rec.fr_sec_us = ts;
    app_fr_second(a, ts);
  }
}

/* the main loop's look at the flag, every 100 ms; in the simulator FRAMEREC stands in for the file. The other threads
 * count while g_fr_on is set: from after the ring has come until before it goes. What they have counted by then is the
 * first frame's zero */
static int app_rec_gate(app_t *a, int flag, int mine, int other, int bit, const char *who);

static void app_framerec_poll(app_t *a, int flag, const char *out) {
  flag = app_rec_gate(a, flag, a->rec.fr.rec != 0, a->rec.jrp.block != 0, 2, "framerec");
  long w = 0;
  if (!flag && a->rec.fr.rec)
    MDJ_STORE(g_fr_on, 0);
  int r = mdj_fr_poll(&a->rec.fr, flag, out, MDJ_FR_CAP, (uint32_t)a->inp.unit_type, &w);
  if (r == 1) {
    a->rec.fr_last.steps = g_fr_dec.steps;
    a->rec.fr_last.dec_us = g_fr_dec.dec_us;
    a->rec.fr_last.io_us = g_fr_dec.io_us;
    a->rec.fr_last.renders = g_fr_au.renders;
    a->rec.fr_last.under = a->trk.have_track ? (uint32_t)a->dec.win.underruns : 0;
    a->rec.fr_prev_t = 0;
    a->rec.fr_sec_us = 0;
    a->rec.fr_cur.kind = 0xff;
    a->rec.fr_stops = 0xffffffffu;
    MDJ_STORE(g_fr_au.max_us, 0);
    MDJ_STORE(g_fr_on, 1);
    fprintf(stderr,
            "framerec: recording each frame drawn while the flag is there (a ring of %u records: the newest kept)\n",
            MDJ_FR_CAP);
  } else if (r == 2)
    /* (stopped: a track above 44.1 kHz was loaded, app_rec_gate) */
    fprintf(stderr, "framerec: %s: %u records (%u overwritten), %s: %ld bytes%s%s\n",
            a->rec.rec_said & 8 ? "stopped" : "the flag is gone", a->rec.fr.n, a->rec.fr.lost, out, w,
            w < 0 ? ", not written: " : "", w < 0 ? strerror(errno) : "");
  else if (r == 3)
    fprintf(stderr, "framerec: no RAM for the ring: not started, tried again while the flag is there\n");
}
