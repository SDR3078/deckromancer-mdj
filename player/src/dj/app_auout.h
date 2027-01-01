/* app_auout.h — the output's life: the sound card powered up, written to, muted, lost and found again, opened with
 * another buffer, and the digital output beside it.
 * A piece of app_audio.h, which alone includes it. All of it is the audio thread's.
 *
 * It knows of no deck: whoever has a period of sound writes it with app_au_write. Of the player it takes the outputs'
 * ioctls (ui.out), four settings (audio_period and audio_periods; audio_rewind and audio_tune only for a line of the
 * log), and the words that it shares with the main loop (au.au_lost, au_periods_now, au_lat_frames, au_periods_want,
 * au_xrun_seq). */

/* switches the headphone amplifier on and lets go of its hold to ground, in the middle of the settle signal, as the
 * stock app does */
static void audio_hp_on(void *arg) {
  app_t *a = arg;
  if (a->ui.have_out) {
    mdj_out_hp_power(&a->ui.out, 1);
    mdj_out_hp_hold_gnd(&a->ui.out, 0);
  }
}

static int audio_periods_of(const mdj_alsa_t *al, int fallback) {
  return al->period ? (int)(al->bufsize / al->period) : fallback;
}

/* ---- the output lost, and found again ----
 * An underrun and an interrupted write are ordinary, and mdj_alsa_write deals with them. This PCM gives no more sound
 *   - after any other error of a write;
 *   - after an underrun that the driver does not get out of;
 *   - when for two seconds the underruns leave no 0.3 s between them.
 * The thread closes it and opens it again: at once the first time, then about once a second, for as long as it takes.
 * It is muted from the error on, and live again after 0.3 s of clean sound, as after any opening. The deck stands
 * meanwhile, for it moves only when it is rendered. au_lost tells the main loop, and that tells the DJ. All this begins
 * with a failed write, so nothing of it is in the way of a period that plays. It waits by sleeping. FINDINGS Addendum
 * 102 §3 */
#define MDJ_AU_RETRY_US 1000000

typedef struct {
  int down;         /* the PCM has to be opened again before the next write */
  unsigned tries;   /* how often it has failed since the outputs were live; 0: there is sound */
  int64_t muted_us; /* since when it is written to without being live; 0: it is not */
} app_au_loss_t;

/* the output has failed, and the main loop is told. The first three times say their lines, then one in 60, which is one
 * a minute: more would push everything else out of the log, which is cut at 1 MB (app_log_cap) */
__attribute__((noinline)) static void app_au_failed(app_t *a, app_au_loss_t *loss) {
  if (!loss->tries)
    app_au_say("audio: the output failed: opened again, about once a second until there is sound\n");
  MDJ_STORE(a->au.au_lost, 1);
  loss->down = 1;
  loss->muted_us = 0;
  loss->tries++;
  g_au_quiet = loss->tries > 3 && loss->tries % 60 != 0;
}

/* the outputs are live again */
static void app_au_found(app_t *a, app_au_loss_t *loss) {
  loss->tries = 0;
  g_au_quiet = 0;
  MDJ_STORE(a->au.au_lost, 0);
}

/* after each write that went through: 1 when the outputs have not been live for two seconds of them, or for one after a
 * try. (It asks for the time only while they are muted) */
static int app_au_silent(app_au_loss_t *loss, int live) {
  if (live) {
    loss->muted_us = 0;
    return 0;
  }
  const int64_t now = mdj_now_us();
  if (!loss->muted_us)
    loss->muted_us = now;
  return now - loss->muted_us >= (loss->tries ? MDJ_AU_RETRY_US : 2 * MDJ_AU_RETRY_US);
}

/* the output, from one period to the next */
typedef struct {
  int periods; /* so many the buffer has, as the driver gave it (au_periods_now) */
  int settled; /* the power-up signal has got through; below 0: not yet */
  mdj_mute_t mute;
  app_au_loss_t loss;
  uint32_t xruns;      /* the underruns that were seen */
  uint32_t xruns_live; /* those of them that came while the outputs were live */
  int idle;            /* writes in a row that came back with nothing written */
} app_au_out_t;

/* the buffer is what the driver has made of it, and the main loop is told */
static void app_au_depth(app_t *a, app_au_out_t *o, int asked) {
  o->periods = audio_periods_of(&g_alsa, asked);
  o->xruns = g_alsa.xruns;
  MDJ_STORE(a->au.au_periods_now, o->periods);
  MDJ_STORE(a->au.au_lat_frames, (uint32_t)o->periods * g_alsa.period + g_alsa.period / 2);
}

/* power-up. The DAC has been repaired before this thread began. Now comes the settle signal, with the outputs muted,
 * then silence, and after 0.3 s of clean sound they go live. The mirror, the digital output, is opened after the
 * signal, so that it never carries it */
static void app_au_power_up(app_t *a, app_au_out_t *o) {
  memset(o, 0, sizeof *o);
  o->settled = mdj_alsa_settle(mdj_alsa_write_frames, &g_alsa, audio_hp_on, a);
  if (o->settled < 0)
    app_au_say("audio: settle signal write failed at chunk %d\n", -o->settled);
  app_au_depth(a, o, a->cfg.set.audio_periods);
  if (g_pcm2[0] && strcmp(g_pcm2, "none")) {
    if (mdj_mirror_open(&g_mirror, g_pcm2, 44100, g_alsa.period, (unsigned)o->periods) == 0)
      app_au_say("audio: mirror %s open\n", g_pcm2);
    else
      app_au_say("audio: no mirror (%s)\n", g_pcm2);
  }
  app_au_say("audio: %u x %d (%.1f ms), rewind on jumps %s, self-tuning %s\n", g_alsa.period, o->periods,
             1000.0 * g_alsa.bufsize / g_alsa.rate, a->cfg.set.audio_rewind ? "ON" : "off",
             a->cfg.set.audio_tune ? "on" : "off");
  /* (the signal has to get through: it switches the amplifier on) */
  if (o->settled < 0)
    app_au_failed(a, &o->loss);
}

/* the sound card opened anew, muted, with a buffer of so many periods. 1: there is sound again. 0: not yet, and a
 * second has gone by */
static int app_au_reopen(app_t *a, app_au_out_t *o, int want) {
  if (a->ui.have_out)
    mdj_out_ext_mute(&a->ui.out, 1);
  o->mute.live = 0;
  o->mute.good = 0;
  const int r = mdj_alsa_reopen(&g_alsa, g_pcm, 44100, (unsigned)a->cfg.set.audio_period, (unsigned)want);
  if (r < 0)
    app_au_say("audio: reopen with %d x %d FAILED (%s), retrying in 1 s\n", a->cfg.set.audio_period, want,
               strerror(errno));
  else {
    o->loss.down = 0;
    if (a->ui.have_out)
      mdj_out_dac_fix(&a->ui.out);
    /* (the settle signal has not got through yet: now) */
    if (o->settled < 0)
      o->settled = mdj_alsa_settle(mdj_alsa_write_frames, &g_alsa, audio_hp_on, a);
  }
  if (r < 0 || o->settled < 0) {
    app_au_failed(a, &o->loss);
    usleep(MDJ_AU_RETRY_US);
    return 0;
  }
  app_au_depth(a, o, want);
  mdj_mirror_depth(&g_mirror, (unsigned)o->periods);
  if (r == 1)
    app_au_say("audio: %d periods refused by the driver, back on %u x %d\n", want, g_alsa.period, o->periods);
  else
    app_au_say("audio: reopened with %u x %d (%.1f ms)\n", g_alsa.period, o->periods,
               1000.0 * g_alsa.bufsize / g_alsa.rate);
  /* (refused: not asked again with every period) */
  if (o->periods != want)
    MDJ_STORE(a->au.au_periods_want, 0);
  return 1;
}

/* does the next write need another opening first: the output is lost, or the main loop wants another buffer? How many
 * periods then; 0: no */
static int app_au_wants(const app_t *a, const app_au_out_t *o) {
  const int want = MDJ_LOAD(a->au.au_periods_want);
  if (o->loss.down && want <= 0)
    return o->periods; /* (opened again as it was) */
  return o->loss.down || (want > 0 && want != o->periods) ? want : 0;
}

/* a period's length, frames */
static unsigned app_au_frames(void) {
  const unsigned n = g_alsa.period;
  return n > MDJ_AUDIO_MAXP ? MDJ_AUDIO_MAXP : n < 32 ? 32 : n;
}

/* what is queued beyond a margin is taken back: a period and a half, or all but two of the periods where there are more
 * than three. So many frames; the mirror by as much, so that it stays its period behind */
static unsigned app_au_take_back(const app_au_out_t *o, unsigned n) {
  unsigned margin = n + n / 2;
  if (o->periods > 3 && (unsigned)(o->periods - 2) * n > margin)
    margin = (unsigned)(o->periods - 2) * n;
  const unsigned back = mdj_alsa_rewind(&g_alsa, margin);
  mdj_mirror_rewind(&g_mirror, back);
  return back;
}

/* a period goes to both. The write blocks until there is room. Below 0: no more sound from this PCM (app_au_wants) */
static int app_au_write(app_t *a, app_au_out_t *o, int16_t *buf, unsigned n) {
  const int w = mdj_alsa_write(&g_alsa, buf, n);
  if (w > 0)
    mdj_mirror_write(&g_mirror, buf, (unsigned)w);
  if (w < 0) {
    if (o->loss.tries)
      usleep(MDJ_AU_RETRY_US);
    app_au_failed(a, &o->loss);
  }
  return w;
}

/* ... and it has been written, w frames of it: are the outputs live now, or muted after an underrun, or silent for so
 * long that the output counts as lost? */
static void app_au_wrote(app_t *a, app_au_out_t *o, int w) {
  const int xrun = g_alsa.xruns != o->xruns;
  o->xruns = g_alsa.xruns;
  const int m = mdj_mute_step(&o->mute, w > 0 ? (uint32_t)w : 0, xrun);
  if (m > 0 && o->loss.tries)
    app_au_found(a, &o->loss);
  if (m && a->ui.have_out) {
    mdj_out_ext_mute(&a->ui.out, m < 0);
    if (m > 0)
      app_au_say("audio: outputs live\n");
    else
      app_au_say("audio: xrun -> muted, live again after %u clean frames\n", MDJ_UNMUTE_FRAMES);
  }
  /* (the main loop may lengthen the buffer) */
  if (m < 0)
    MDJ_STORE(a->au.au_xrun_seq, ++o->xruns_live);
  if (app_au_silent(&o->loss, o->mute.live)) {
    app_au_say("audio: one underrun after the other\n");
    app_au_failed(a, &o->loss);
  }
  /* (a write that comes back without having waited, twice in a row: a real-time thread must never spin) */
  o->idle = w ? 0 : o->idle + 1;
  if (o->idle >= 2)
    usleep(2000);
}
