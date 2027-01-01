/* app_cover.h — the browser's covers, and the frame's way to the panel: which way round, by which buffers, and the
 * refresh measured.
 * A piece of app_screen.h, which alone includes it, and whose head says which thread runs what. */

/* ---------- the browser's covers, the frame's way to the panel ---------- */
/* the cover of a track on the other player's stick: at most this long, us, for a row's two files together, the 80 x 80
 * one and rekordbox 6's own copy. The main loop is held up for that time. A player that takes the connection and does
 * not answer would hold it for 2 s by the LINK client's own patience, and a pulled cable for about 4. So a cover that
 * is not here by then is not shown, and is asked for again when its row is selected again. DECISIONS Q289 */
#define MDJ_LINK_ART_US 250000

static int app_link_art(app_t *a, const char *pdb_path) {
  char p[2][640];
  int k = mdj_art_paths("", pdb_path, 0, p);
  int64_t until = mdj_now_us() + MDJ_LINK_ART_US;
  for (int i = 0; i < k; i++) {
    /* (over LINK a path has no '/' in front) */
    uint64_t n = 0;
    uint8_t *d =
        mdj_link_get(a->lnk.rlib_ip, mdj_link_client_port, p[i] + (p[i][0] == '/'), MDJ_ART_MAXFILE, until, &n);
    if (!d)
      continue;
    int r = mdj_art_mem(d, n, MDJ_ART_BROWSE, MDJ_ART_BROWSE, a->nav.br_art);
    free(d);
    if (r == 0)
      return 0;
  }
  return -1;
}

/* the cover of the selected row, read when another row is selected. Its decoding alone takes about 5 ms (mdj_art.h).
 * From the other player's stick it is asked for only while that player is heard (app_ip_alive), and from the own one
 * when no save is at work on it: a read would wait for that one's writes, and the main loop with it */
static void app_browse_art(app_t *a) {
  mdj_lib_t *L = app_lib(a);
  const mdj_track_t *t = (a->nav.br.mode != MDJ_BR_FOLDER) ? mdj_browse_track(&a->nav.br, L, a->nav.br.sel) : 0;
  uint32_t id = t ? t->artwork_id : 0;
  if (id && id != a->nav.br_art_id && !a->nav.browse_remote && a->sv.job.running) {
    mdj_browse_art_tile = 0;
    return;
  }
  if (id != a->nav.br_art_id) {
    a->nav.br_art_id = id;
    if (!id)
      a->nav.br_art_ok = 0;
    else if (!a->nav.browse_remote)
      a->nav.br_art_ok = mdj_art_load(a->usb.stick, mdj_lib_artwork_path(L, id), 0, MDJ_ART_BROWSE, MDJ_ART_BROWSE,
                                      a->nav.br_art) == 0;
    else
      a->nav.br_art_ok = app_ip_alive(a, a->lnk.rlib_ip) && app_link_art(a, mdj_lib_artwork_path(L, id)) == 0;
  }
  /* (with every frame: a source's button, or a stick that was pulled, takes the cover away) */
  mdj_browse_art_tile = a->nav.br_art_ok ? a->nav.br_art : 0;
}

/* a picture of the screen as a PPM file: the simulator's SHOT, and the diagnostics' prompt. Never into an MTD or memory
 * device, whatever name the script gives: that is judged before the file is opened (SAFETY C1) */
static int app_ppm_write(const char *path, const mdj_fb_t *fb) {
  struct stat ps;
  if (stat(path, &ps) == 0 && mdj_dev_forbidden(ps.st_mode, ps.st_rdev)) {
    fprintf(stderr, "%s: an MTD or memory device: refused, nothing written to it\n", path);
    return -1;
  }
  FILE *o = fopen(path, "wb");
  if (!o)
    return -1;
  fprintf(o, "P6\n480 272\n255\n");
  for (int y = 0; y < 272; y++)
    for (int x = 0; x < 480; x++) {
      uint16_t c = ((const uint16_t *)(fb->mem + y * 960))[x];
      uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 31) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3)};
      fwrite(rgb, 1, 3, o);
    }
  fclose(o);
  return 0;
}

/* which way round the frames go to the panel: ROTATE= in MDJ_KEYMAP.txt says it, or else the unit type
 * (mdj_fb_unit_rot). It is decided and logged once that type is known, and again with each keymap. Frames before that
 * go as they are drawn */
static void app_fb_rot(app_t *a, int first) {
  if (!a->ui.fb.map || !a->ui.fb_rot_on)
    return;
  int named = a->inp.km.rotate >= 0, r = named ? a->inp.km.rotate : mdj_fb_unit_rot(a->inp.unit_type);
  if (r == a->ui.fb.rot && !first)
    return;
  mdj_fb_set_rot(&a->ui.fb, r);
  fprintf(stderr, "fb: frames go to the panel %s (%s)%s\n", r ? "turned 180 degrees" : "as drawn",
          named ? "ROTATE= in MDJ_KEYMAP.txt" : "the unit type's default",
          r && !a->ui.fb.ram && !a->ui.fb.fb1 && a->ui.fb.pages != 2 ? ": drawn live, they cannot be turned" : "");
}

/* the log's line about the frames since the last such line, or, with `total`, since the start. With one buffer it is
 * about the copy to the panel: how many, what they took, which part of the rows and of the 16-byte pieces was written,
 * and how long the copies took that found nothing changed, and those that wrote it all. The first is the price of
 * comparing, the second that of the panel */
static void app_fb_log(app_t *a, int total) {
  mdj_fb_t *f = &a->ui.fb;
  uint32_t n = total ? f->flips : f->flips - a->ui.fb_flips0;
  uint64_t s = total ? f->copy_sum_us : f->copy_sum_us - a->ui.fb_sum0;
  if (a->ui.fb_two) {
    /* (two buffers: how many flips, how many a minute, how long a frame takes with its drawing, and where the measured
     * refresh stands: mdj_fb_refresh_text) */
    char r[40] = "", m[MDJ_FB_LINE_BRIEF];
    if (f->flip_fail)
      snprintf(r, sizeof r, "; %u flips refused", f->flip_fail);
    int64_t t = mdj_now_us(), el = t - (total ? a->ui.fb_t0_us : a->ui.fb_iv0_us);
    if (el < 1)
      el = 1;
    mdj_fb_refresh_text(f, m, sizeof m, 1);
    if (n)
      fprintf(
          stderr,
          "fb: %s%u flips in %lld.%lld s, %u a minute (two buffers%s; %s), each frame drawn and flipped: mean %u us, max %u us%s\n",
          total ? "this run: " : "", n, (long long)(el / 1000000), (long long)(el / 100000 % 10),
          (unsigned)((uint64_t)n * 60000000u / (uint64_t)el), f->rot ? ", drawn turned 180 degrees" : "", m,
          (unsigned)(s / n), total ? f->copy_max_us : f->iv_max_us, r);
    if (!total) {
      a->ui.fb_flips0 = f->flips;
      a->ui.fb_sum0 = f->copy_sum_us;
      f->iv_max_us = 0;
      a->ui.fb_iv0_us = t;
    }
    return;
  }
  uint64_t rw = total ? f->rows : f->rows - a->ui.fb_rows0, sp = total ? f->spans : f->spans - a->ui.fb_spans0,
           all = (uint64_t)(n ? n : 1) * (uint64_t)(f->h > 0 ? f->h : 1);
  uint32_t ni = total ? f->idle : f->idle - a->ui.fb_idle0, nw = total ? f->whole : f->whole - a->ui.fb_whole0;
  uint64_t iu = total ? f->idle_us : f->idle_us - a->ui.fb_idleus0,
           wu = total ? f->whole_us : f->whole_us - a->ui.fb_wholeus0;
  unsigned rpm = (unsigned)(rw * 1000 / all),
           spm = (unsigned)(sp * 1000 / (all * (uint64_t)(f->w >= 8 ? f->w / 8 : 1)));
  char c[192] = "";
  if (f->ram)
    snprintf(
        c, sizeof c,
        "; rows written %u.%u%%, 16-byte spans %u.%u%%; %u wrote nothing (mean %u us), %u the whole frame (mean %u us)",
        rpm / 10, rpm % 10, spm / 10, spm % 10, ni, (unsigned)(ni ? iu / ni : 0), nw, (unsigned)(nw ? wu / nw : 0));
  if (n)
    fprintf(stderr, "fb: %s%u flips, the copy to the panel%s: mean %u us, max %u us%s\n", total ? "this run: " : "", n,
            f->rot ? " (turned 180 degrees)" : "", (unsigned)(s / n), total ? f->copy_max_us : f->iv_max_us, c);
  if (!total) {
    a->ui.fb_flips0 = f->flips;
    a->ui.fb_sum0 = f->copy_sum_us;
    f->iv_max_us = 0;
    a->ui.fb_rows0 = f->rows;
    a->ui.fb_spans0 = f->spans;
    a->ui.fb_idle0 = f->idle;
    a->ui.fb_whole0 = f->whole;
    a->ui.fb_idleus0 = f->idle_us;
    a->ui.fb_wholeus0 = f->whole_us;
  }
}

/* the screen's two buffers (mdj_fb.h, SAFETY D8), tried once: after nothing hands the unit back at the start, and only
 * while /dev/keyb is ours, for the stock app keeps the panel driver to itself as long as it lives. Where that fails,
 * each frame is copied to fb0. The log says which, and why */
static void app_fb_two(app_t *a) {
  const char *why = a->ui.have_out ? mdj_fbuf_open(&a->ui.fb) : "/dev/keyb is not this player's";
  if (!why) {
    char m[512];
    a->ui.fb_two = 1;
    a->ui.fb_t0_us = a->ui.fb_iv0_us = mdj_now_us();
    mdj_fb_refresh_text(&a->ui.fb, m, sizeof m, 0);
    fprintf(
        stderr,
        "fb: two buffers: fb0 and the panel driver's own (char 252:0), each frame drawn into the hidden one and flipped; its state normalized (one flip, 100 ms, then its one mapping, 0x3FC00 B)\n");
    /* (the panel's refresh as mdj_fbuf_open measured it, or why it could not) */
    fprintf(stderr, "fb: %s\n", m);
    return;
  }
  fprintf(stderr, "fb: one buffer, copied to fb0 (the fallback): the panel driver's buffer is not used: %s\n", why);
  mdj_fb_pan0(&a->ui.fb);
}

/* the panel's refresh measured again, after a frame's flip, as long as a retry is planned: in the first five minutes,
 * while no track plays. Whether one plays, and which transport key was the last, is read under the deck lock. The
 * waiting is done after it, so that neither the reader nor the audio thread waits for this. DECISIONS Q202 */
MDJ_TAKES_DECK_LOCK
static void app_fb_retry(app_t *a, int64_t t) {
  if (!a->ui.fb.vs_next_us)
    return;
  int still = 1;
  uint32_t seq;
  char m[MDJ_FB_LINE_FULL];
  pthread_mutex_lock(&a->dk.mx);
  if (a->dk.deck)
    still = mdj_deck_still(a->dk.deck);
  seq = a->dk.ev_seq;
  pthread_mutex_unlock(&a->dk.mx);
  if (mdj_fb_refresh_retry(&a->ui.fb, t, still, seq, m, sizeof m))
    fprintf(stderr, "fb: %s\n", m);
}
