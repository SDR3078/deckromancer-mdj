/* app_pads.h — the tempo fader, the cue points that the decoder keeps ready, a setting that has changed, and the hot
 * cue bank.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what. */

/* ---------- the deck's actions, all under the deck lock ---------- */
/* the fader's raw value as a tempo: the range's percent on either side of the centre. Where its ends and its centre lie
 * is the unit's own (PITCH=MIN:CENTRE:MAX in MDJ_KEYMAP.txt) */
MDJ_NEEDS_DECK_LOCK
static void act_pitch(app_t *a, uint32_t raw) {
  int lo = a->inp.km.pitch_min, mid = a->inp.km.pitch_mid, hi = a->inp.km.pitch_max;
  int r = (int)raw;
  if (r < lo)
    r = lo;
  if (r > hi)
    r = hi;
  int range = PITCH_RANGES[a->cfg.range_i];
  int32_t full = 65536 * range / 100;
  int32_t dev =
      r >= mid ? (int32_t)((int64_t)(r - mid) * full / (hi - mid)) : (int32_t)(-(int64_t)(mid - r) * full / (mid - lo));
  /* (half a percent of the range around the centre counts as the centre) */
  if (dev > -full / 200 && dev < full / 200)
    dev = 0;
  /* while BEAT SYNC drives the deck the fader does nothing. After SYNC off it has the deck back where it passes the
   * tempo that the sync has left (mdj_sync_fader) */
  a->dk.fader_q16 = 65536 + dev;
  a->dk.pitch_q16 = mdj_sync_fader(&a->net.sync, a->dk.fader_q16, app_range_q16(a));
  if (a->dk.deck) {
    a->dk.deck->clk.pitch_q16 = a->dk.pitch_q16;
    mdj_clock_update_rate(&a->dk.deck->clk);
  }
}

/* the cue points whose sound is to be kept ready, read from the deck: how many, or -1 without a deck. The caller hands
 * them to mdj_pcm_set_cues once the lock is let go, for that allocates */
static int app_cue_frames_of(const mdj_deck_t *d, uint32_t *cf, int *nb) {
  int nc = 0;
  /* (the CUE point first: PLAY after CUE has to start at once) */
  if (d->cue > 1)
    cf[nc++] = d->cue;
  for (int i = 0; i < MDJ_HOTCUES && nc < MDJ_PCM_NCUE; i++)
    if (d->hot[i] != MDJ_NOCUE)
      cf[nc++] = d->hot[i];
  /* the first nb of them, the CUE point and the hot cues, have 4 s kept ready before the point as well
   * (mdj_pcm_set_cues) */
  *nb = nc;
  for (int i = 0; i < d->mem_n && nc < MDJ_PCM_NCUE; i++)
    cf[nc++] = d->mem_in[i];
  return nc;
}

MDJ_NEEDS_DECK_LOCK
__attribute__((noinline, unused)) static int app_cue_frames(app_t *a, uint32_t *cf, int *nb) {
  mdj_deck_t *d = a->dk.deck;
  if (!d)
    return -1;
  a->trk.synced_cue = d->cue;
  return app_cue_frames_of(d, cf, nb);
}

/* the settings as they stand now, to be written. The order of the browser's list is not among them: SORT alone changes
 * that one (app_sort_next) */
MDJ_NEEDS_DECK_LOCK
static void app_setting_changed(app_t *a) {
  a->cfg.set.zoom_i = a->cfg.zoom_i;
  a->cfg.set.elapsed = a->cfg.elapsed;
  a->cfg.set.range_i = a->cfg.range_i;
  if (a->dk.deck) {
    a->cfg.set.quantize = a->dk.deck->quantize;
    a->cfg.set.vinyl = a->dk.deck->vinyl;
    a->cfg.set.master_tempo = a->dk.deck->master_tempo;
    a->cfg.set.autoloop_beats_i = a->dk.deck->autoloop_i;
  }
  app_settings_touch(a);
}

/* which cue does HOT CUE button i drive, from 0? -1: this unit has no such button. An MDJ has four of them, and with
 * the bank on they drive A to D or E to H. npads is 0 on an unknown unit and in the simulator: a row of eight, A to
 * H */
MDJ_NEEDS_DECK_LOCK
static int app_pad_logical_b(const app_t *a, int i, int bank_on) {
  int np = a->inp.npads ? a->inp.npads : 8;
  if (i < 0 || i >= np)
    return -1;
  int n = (np < 8 && bank_on) ? a->dk.hot_bank * np + i : i;
  return n < MDJ_HOTCUES ? n : -1;
}

/* (the 1 ms reader has its own copy of the setting, and calls the one above) */
MDJ_NEEDS_DECK_LOCK
static int app_pad_logical(const app_t *a, int i) {
  return app_pad_logical_b(a, i, a->cfg.set.hotcue_bank);
}
