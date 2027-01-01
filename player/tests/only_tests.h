/* only_tests.h — what only the tests and the benches ask of the player's files: small functions that the player itself
 * does not need, each under the name of the file that it belongs to.
 *
 * A test includes this directly behind the player's files that it takes, where its own open, close or malloc still
 * stand for the system's, and gets what belongs to those files. Nothing here is on the unit. */
#ifndef ONLY_TESTS_H
#define ONLY_TESTS_H

#ifdef MDJ_AUDIO_H /* src/common/mdj_audio.h */
/* the card closed, after what is still to be heard */
static inline void mdj_alsa_close(mdj_alsa_t *a) {
  if (a->fd >= 0) {
    ioctl(a->fd, SNDRV_PCM_IOCTL_DRAIN);
    close(a->fd);
    a->fd = -1;
  }
}
#endif

#ifdef MDJ_AULOG_H /* src/common/mdj_aulog.h */
/* a line into the ring, as mdj_aulog_vput takes it from the audio thread: 0, or -1 when the ring is full */
__attribute__((format(printf, 2, 3), unused)) static int mdj_aulog_put(mdj_aulog_t *l, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = mdj_aulog_vput(l, fmt, ap);
  va_end(ap);
  return r;
}
#endif

#ifdef MDJ_FB_H /* src/common/mdj_draw.h */
/* the display let go: the player leaves that to its end, and only hands the panel back */
static inline void mdj_fb_close(mdj_fb_t *f) {
  mdj_fb_hand_back(f);
  if (f->map)
    munmap(f->map, f->len);
  free(f->ram);
  f->ram = 0;
  f->last = 0;
  f->map = 0;
  f->mem = 0;
  if (f->fd >= 0)
    close(f->fd);
}
#endif

#ifdef MDJ_READER_H /* src/dj/mdj_reader.h */
/* how many events wait in the reader's mailbox */
static inline uint32_t mdj_rd_waiting(const mdj_rd_t *r) {
  return r->tail - r->head;
}
#endif

#ifdef MDJ_KEYLOCK_H /* src/dj/mdj_keylock.h */
/* how many frames of the sequence that plays have gone out */
static inline int mdj_kl_seq_pos(const mdj_kl_t *b) {
  return b->have_seq ? b->seq_len - b->ob_n : 0;
}
#endif

#ifdef MDJ_DECK_H /* src/dj/mdj_deck_loops.h */
/* mdj_dip_sr with the division in it */
static inline int32_t mdj_dip_s(int64_t num, int den) {
  if (den < 1)
    den = 1;
  if (den > 255)
    den = 255;
  return mdj_dip_sr(num, den, 0xffffffffu / (uint32_t)den);
}
#endif

#ifdef MDJ_ANLZ_H /* src/dj/mdj_anlz.h */
/* PPTH, the track's path (UTF-16BE), as UTF-8: its length, or -1 */
static inline int mdj_anlz_path(const uint8_t *d, uint64_t n, char *out, int cap) {
  uint32_t tlh, tlt;
  const uint8_t *t = mdj_anlz_tag(d, n, "PPTH", &tlh, &tlt);
  out[0] = 0;
  if (!t || tlt < 0x10)
    return -1;
  uint32_t len = mdj_be32(t + 0x0c);
  if (len > tlt - 0x10)
    len = tlt - 0x10;
  int o = 0;
  for (uint32_t i = 0; i + 1 < len && o < cap - 4; i += 2) {
    uint32_t ch = mdj_be16(t + 0x10 + i);
    if (!ch)
      break;
    o += mdj_text_put(out + o, ch);
  }
  out[o] = 0;
  return o;
}

/* PVBR, the seek table that a CDJ uses for an MP3: 400 places in the file @0x10, one for each 1/400 of the track, and
 * u32 how many samples the track has, in the last 4 bytes (1152 for each MP3 frame). For a constant bit rate rekordbox
 * leaves the 400 at zero. How many are not zero; -1: there is no such tag. The player has an index of its own instead
 * (mdj_mp3.h) */
static inline int mdj_anlz_vbr(const uint8_t *d, uint64_t n, uint32_t *offs400, uint32_t *total_samples) {
  uint32_t tlh, tlt;
  const uint8_t *t = mdj_anlz_tag(d, n, "PVBR", &tlh, &tlt);
  if (!t || tlt < 0x10 + 400 * 4 + 4)
    return -1;
  int nz = 0;
  for (int i = 0; i < 400; i++) {
    offs400[i] = mdj_be32(t + 0x10 + i * 4);
    if (offs400[i])
      nz++;
  }
  if (total_samples)
    *total_samples = mdj_be32(t + tlt - 4);
  return nz;
}
#endif

#ifdef MDJ_CUES_H /* src/dj/mdj_cues.h */
/* where the hot cue `hot` stands in the list (0: the first memory point at time_ms), or -1 */
static inline int mdj_cues_find(const mdj_cues_t *C, uint8_t hot, uint32_t time_ms) {
  for (int i = 0; i < C->n; i++)
    if (C->c[i].hot == hot && (hot || C->c[i].time_ms == time_ms))
      return i;
  return -1;
}
#endif

#ifdef MDJ_ANLZ_WRITE_H /* src/dj/mdj_anlz_write.h */
/* the rewrite in memory: a malloc'd block and its length, or 0 for a file that is not whole */
static inline uint8_t *mdj_anlz_rewrite_cues(const uint8_t *d, uint64_t n, const mdj_cues_t *C, int is_ext,
                                             uint64_t *out_len) {
  const mdj_anlz_from_t from = {d, 0, n};
  if (mdj_anlz_whole_from(&from) <= 0)
    return 0;
  uint64_t len = mdj_anlz_rewrite_len(&from, C, is_ext);
  mdj_anlz_to_t to;
  memset(&to, 0, sizeof to);
  to.mem = (uint8_t *)malloc((size_t)len);
  if (!to.mem)
    return 0;
  *out_len = mdj_anlz_rewrite(&to, &from, C, is_ext, len);
  return to.mem;
}

/* the file at `path` replaced by its rewrite, by itself: the temp file, then mdj_replace. `from` is that file, and is
 * closed here. 0: done, *fp (if given) is the new fingerprint. 1: written, but not known to be on the stick. -1: it
 * failed, and the file is as it was. -3: the file is not whole */
static inline int mdj_anlz_write_cues(const char *path, mdj_anlz_from_t *from, const mdj_cues_t *C, int is_ext,
                                      const char *tmpdir, uint64_t *fp) {
  char tmp[600];
  uint64_t f = 0;
  mdj_anlz_tmp(tmp, sizeof tmp, path, tmpdir, is_ext);
  int r = mdj_anlz_stage_cues(tmp, from, C, is_ext, &f);
  mdj_anlz_close_from(from);
  if (r)
    return r;
  r = mdj_replace(tmp, path);
  if (r >= 0 && fp)
    *fp = f;
  return r;
}

/* one file read, changed and written back, whichever it is. 0: done, -1: it failed, 1: there is none */
static inline int mdj_anlz_save_cues(const char *path, const mdj_cues_t *C, int is_ext) {
  mdj_anlz_from_t from;
  uint64_t was;
  int r = mdj_anlz_open_for_write(path, 0, 0, &from, &was);
  if (r)
    return r;
  return mdj_anlz_write_cues(path, &from, C, is_ext, 0, 0) < 0 ? -1 : 0;
}
#endif

#ifdef MDJ_WAVE_H /* src/dj/mdj_wave.h */
/* the three numbers of the tag PWVC in a .2EX: near 100, perhaps a gain for each band in percent; 0 where there is no
 * such tag. (The player does not use them) */
static inline void mdj_wave_gains(const uint8_t *d, uint64_t n, uint16_t gain[3]) {
  mdj_walk_t tags;
  mdj_part_t t;
  gain[0] = gain[1] = gain[2] = 0;
  for (int tagged = mdj_walk_tags(&tags, d, n); tagged && mdj_walk_next(&tags, &t);)
    if (!memcmp(t.p, "PWVC", 4) && t.len >= 20)
      for (int k = 0; k < 3; k++)
        gain[k] = mdj_be16(t.p + 14 + 2 * k);
}

/* mdj_wave_take3 with bytes that stay the caller's */
static inline int mdj_wave_load3(mdj_wave_t *w, const uint8_t *d, uint64_t n) {
  uint8_t *copy = n ? (uint8_t *)malloc((size_t)n) : 0;
  if (!copy)
    return -1;
  memcpy(copy, d, (size_t)n);
  return mdj_wave_take3(w, copy, n);
}
#endif

#ifdef MDJ_LIBRARY_H /* src/dj/mdj_library_read.h */
/* the name with this id in one of the export's tables: the first of them, or "" */
static inline const char *mdj_lib_name(const mdj_name_t *a, uint32_t n, uint32_t id) {
  for (uint32_t i = 0; i < n; i++)
    if (a[i].id == id)
      return a[i].name;
  return "";
}
#endif

#ifdef MDJ_UI_H /* src/dj/mdj_ui.h */
/* the deck's screen of a unit with eight pads */
static inline void mdj_ui_deck(mdj_fb_t *f, const mdj_deck_t *d, const mdj_wave_t *w, const mdj_ui_meta_t *meta,
                               int zoom_ms, int elapsed, uint32_t total_frames, uint32_t t_ms) {
  mdj_ui_deck_pads(f, d, w, meta, zoom_ms, elapsed, total_frames, t_ms, 8, -1);
}
#endif

#ifdef MDJ_MYSETTING_H /* src/dj/mdj_mysetting.h */
/* rekordbox's own file again from what was read of it: a field at -1 is written as rekordbox's default */
static inline uint8_t mdj_myset_w(int v, int base, int def) {
  return (uint8_t)(base + (v < 0 ? def : v));
}

static inline int mdj_myset_build(const mdj_myset_t *m, int kind, const char *version, uint8_t *out, size_t cap) {
  static const char *brand[3] = {"PIONEER", "PIONEER", "PIONEER DJ"};
  static const uint32_t blen[3] = {40, 40, 32};
  uint32_t ld = blen[kind];
  if (cap < 104 + ld + 4)
    return -1;
  memset(out, 0, 104 + ld + 4);
  out[0] = 0x60;
  snprintf((char *)out + 4, 32, "%s", brand[kind]);
  snprintf((char *)out + 36, 32, "rekordbox");
  snprintf((char *)out + 68, 32, "%s", version ? version : "6.6.1");
  out[100] = (uint8_t)ld;
  uint8_t *b = out + 104;
  if (kind == 0) {
    static const uint8_t u1[8] = {0x78, 0x56, 0x34, 0x12, 0x02, 0, 0, 0};
    memcpy(b, u1, 8);
    b[8] = mdj_myset_w(m->on_air_display, 0x80, 1);
    b[9] = mdj_myset_w(m->lcd_brightness, 0x80, 3);
    b[10] = mdj_myset_w(m->quantize, 0x80, 1);
    b[11] = mdj_myset_w(m->auto_cue_level, 0x80, 8);
    b[12] = mdj_myset_w(m->language, 0x80, 1);
    b[13] = 1;
    b[14] = mdj_myset_w(m->jog_ring_brightness, 0x80, 2);
    b[15] = mdj_myset_w(m->jog_ring_indicator, 0x80, 1);
    b[16] = mdj_myset_w(m->slip_flashing, 0x80, 1);
    b[17] = b[18] = b[19] = 1;
    b[20] = mdj_myset_w(m->disc_slot_illumination, 0x80, 2);
    b[21] = mdj_myset_w(m->eject_lock, 0x80, 0);
    b[22] = mdj_myset_w(m->sync_on, 0x80, 0);
    b[23] = mdj_myset_w(m->play_mode, 0x80, 1);
    b[24] = mdj_myset_w(m->quantize_beat, 0x80, 0);
    b[25] = mdj_myset_w(m->hotcue_autoload, 0x80, 1);
    b[26] = mdj_myset_w(m->hotcue_color, 0x80, 0);
    b[29] = mdj_myset_w(m->needle_lock, 0x80, 1);
    b[32] = mdj_myset_w(m->time_mode, 0x80, 1);
    b[33] = mdj_myset_w(m->jog_mode, 0x80, 1);
    b[34] = mdj_myset_w(m->auto_cue, 0x80, 1);
    b[35] = mdj_myset_w(m->master_tempo, 0x80, 0);
    b[36] = mdj_myset_w(m->tempo_range, 0x80, 1);
    b[37] = mdj_myset_w(m->phase_meter, 0x80, 0);
  } else if (kind == 1) {
    b[0] = mdj_myset_w(m->vinyl_speed_adjust, 0x80, 1);
    b[1] = mdj_myset_w(m->jog_display_mode, 0x80, 0);
    b[2] = mdj_myset_w(m->pad_button_brightness, 0x80, 3);
    b[3] = mdj_myset_w(m->jog_lcd_brightness, 0x80, 3);
    b[4] = mdj_myset_w(m->waveform_divisions, 0x80, 1);
    b[10] = mdj_myset_w(m->waveform, 0x80, 0);
    b[11] = 0x81;
    b[12] = mdj_myset_w(m->beat_jump, 0x80, 5);
  } else {
    static const uint8_t u1[9] = {0x78, 0x56, 0x34, 0x12, 0x01, 0, 0, 0, 0x01};
    memcpy(b, u1, 9);
    b[9] = mdj_myset_w(m->overview_waveform, 0, 1);
    b[10] = mdj_myset_w(m->waveform_color, 0, 1);
    b[11] = 1;
    b[12] = mdj_myset_w(m->key_display, 0, 1);
    b[13] = mdj_myset_w(m->waveform_position, 0, 1);
  }
  uint16_t crc = mdj_crc16_xmodem(b, ld);
  out[104 + ld] = (uint8_t)crc;
  out[105 + ld] = (uint8_t)(crc >> 8);
  return (int)(104 + ld + 4);
}
#endif

#ifdef MDJ_PROLINK_H /* src/dj/mdj_prolink.h */
/* a mixer's packet: which of its four channels are on air */
static inline int mdj_pl_enc_onair(uint8_t *o, const char *name, uint8_t dev, const uint8_t on[4]) {
  int n = mdj_pl_hdr_st(o, MDJ_PL_ONAIR, name, 0, dev, 0x2d);
  for (int i = 0; i < 4; i++)
    o[0x24 + i] = on[i] ? 1 : 0;
  return n;
}

/* how far the claim of a player number is, in words */
static inline const char *mdj_pl_state_name(int st) {
  static const char *const n[] = {"off",     "announcing",      "claim 1", "claim 2",
                                  "claim 3", "mixer assigning", "player",  "no free number"};
  return st >= 0 && st <= MDJ_PL_ST_NOFREE ? n[st] : "?";
}
#endif
#endif
