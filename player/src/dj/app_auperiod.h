/* app_auperiod.h — one period of the deck: rendered under the deck lock, and what the output clock and the latency
 * probe have to know about it once it is written. A piece of app_audio.h, which alone includes it. All of it is the
 * audio thread's. Of the sound card it asks three things: how much is queued (mdj_alsa_queued), how often it has run
 * dry and at what rate it plays (g_alsa.xruns, .rate). */

#define MDJ_NOT_TOLD UINT32_MAX

typedef struct {
  /* from one period to the next: which deck has been told how deep the queue is, the last of its jumps, and the
   * underruns that the output clock knows of. A deck is known by its generation (dk.oc_gen), which is another one with
   * each deck that comes. Its address is not: a new one can have it again */
  uint32_t told, jump, xruns;
  /* this period, for the output clock: its pieces, the loop that runs, the deck's generation */
  app_oc_piece_t piece[2];
  int npiece, loops;
  uint32_t loop_in, loop_end, gen;
  int may_rewind; /* the deck has jumped: what is queued may be taken back */
  /* the key that was pressed last (dk.ev_*) */
  uint32_t ev;
  int ev_key;
  int64_t ev_t_us, ev_gap_us;
  /* the latency probe: the key that was timed last, and what the timed ones took */
  uint32_t seen, timed, rewinds;
  int64_t least, most, sum, said_us;
  int64_t counted_us; /* the per-frame record: when this thread last counted for it */
} app_au_period_t;

/* the queue is another one: it has been opened anew, or an underrun has emptied it. The output clock's history went
 * with it */
static void app_au_queue_gone(app_t *a, app_au_period_t *p, int periods) {
  p->xruns = g_alsa.xruns;
  mdj_oc_reset(&a->au.oc, (uint32_t)periods);
}

/* the deck gives its next n frames; without a deck they are silent */
MDJ_NEEDS_DECK_LOCK
static void app_au_deck_frames(app_t *a, app_au_period_t *p, int16_t *buf, unsigned n, int periods) {
  mdj_deck_t *d = a->dk.deck;
  if (!d) {
    memset(buf, 0, n * 4);
    p->piece[0].n = n;
    return;
  }
  /* (d->lead: so much later what is rendered now is heard. mdj_jump_in_time asks) */
  if (p->told != p->gen) {
    p->told = p->gen;
    p->jump = d->jump_gen;
    d->lead = (unsigned)periods * n + n / 2;
  }
  const uint32_t heard = mdj_deck_heard_pos(d); /* (where the deck was before this period) */
  p->loops = d->loop_active && d->loop_out != MDJ_NOCUE;
  p->loop_in = d->loop_in;
  p->loop_end = mdj_loop_end(d);
  const uint32_t given = mdj_deck_render(d, buf, n);
  if (given < n)
    memset(buf + given * 2, 0, (n - given) * 4);
  const int jumped = d->jump_gen != p->jump;
  p->jump = d->jump_gen;
  /* (jumps of BEAT SYNC's, and those that waited for their beat, are timed for the queue as it is: it is left alone) */
  p->may_rewind = jumped && !d->jump_soft;
  p->npiece = app_oc_period(d, heard, n, jumped, p->piece);
}

MDJ_TAKES_DECK_LOCK
static void app_au_render(app_t *a, app_au_period_t *p, int16_t *buf, unsigned n, int periods) {
  memset(p->piece, 0, sizeof p->piece);
  p->npiece = 1;
  p->loops = p->may_rewind = 0;
  p->loop_in = p->loop_end = 0;
  pthread_mutex_lock(&a->dk.mx);
  p->gen = a->dk.oc_gen;
  app_au_deck_frames(a, p, buf, n, periods);
  p->ev = a->dk.ev_seq;
  p->ev_t_us = a->dk.ev_t_us;
  p->ev_gap_us = a->dk.ev_gap_us;
  p->ev_key = a->dk.ev_key;
  pthread_mutex_unlock(&a->dk.mx);
}

/* the same with the per-frame record on: how long the render takes, with the wait for the lock; and once a second,
 * after the lock, this thread's own counts */
MDJ_TAKES_DECK_LOCK
static void app_au_render_timed(app_t *a, app_au_period_t *p, int16_t *buf, unsigned n, int periods) {
  const int64_t began = mdj_now_us();
  app_au_render(a, p, buf, n, periods);
  const uint32_t took = (uint32_t)(mdj_now_us() - began);
  MDJ_STORE(g_fr_au.renders, g_fr_au.renders + 1);
  if (took > MDJ_LOAD(g_fr_au.max_us))
    MDJ_STORE(g_fr_au.max_us, took);
  if (began - p->counted_us >= 1000000) {
    p->counted_us = began;
    app_fr_ru(g_fr_ru[1]);
  }
}

/* the first period rendered after a key has been written: the DAC plays it once `ahead` frames are through. `back`:
 * so many were taken back for it */
static void app_au_key_heard(app_au_period_t *p, int64_t queued, int w, unsigned back) {
  if (queued < 0 || !p->ev_t_us)
    return;
  const int64_t now = mdj_now_us();
  const int64_t ahead = queued > w ? queued - w : 0;
  const int64_t took = now + ahead * 1000000 / g_alsa.rate - p->ev_t_us;
  if (!p->timed || took < p->least)
    p->least = took;
  if (!p->timed || took > p->most)
    p->most = took;
  p->sum += took;
  p->timed++;
  if (now - p->said_us <= 1000000)
    return;
  p->said_us = now;
  const char *key = p->ev_key >= 0 && p->ev_key < K__N ? mdj_key_names[p->ev_key] : "?";
  if (back)
    app_au_say("latency: %s -> DAC %.1f ms (+ up to %.1f ms poll gap before the read; queued %lld fr, rewound %u fr)\n",
               key, took / 1000.0, p->ev_gap_us / 1000.0, (long long)queued, back);
  else
    app_au_say("latency: %s -> DAC %.1f ms (+ up to %.1f ms poll gap before the read; queued %lld fr)\n", key,
               took / 1000.0, p->ev_gap_us / 1000.0, (long long)queued);
}

/* the period has been written, w of its n frames: the output clock is told what was in it, and where the DAC is. The
 * driver is asked for that after each write while somebody reads the output clock (oc_on), otherwise only to time a
 * key */
static void app_au_period_written(app_t *a, app_au_period_t *p, unsigned n, int w, int periods, unsigned back) {
  /* (an underrun has emptied the queue) */
  if (g_alsa.xruns != p->xruns)
    app_au_queue_gone(a, p, periods);
  if (w <= 0)
    return;
  app_oc_record(&a->au.oc, p->piece, p->npiece, (uint32_t)w, p->loops, p->loop_in, p->loop_end, p->gen);
  int64_t queued = -1;
  if (a->au.oc_on || p->ev != p->seen) {
    queued = mdj_alsa_queued(&g_alsa);
    if (queued >= 0)
      mdj_oc_written(&a->au.oc, queued, n, mdj_now_us());
  }
  if (p->ev == p->seen)
    return;
  p->seen = p->ev;
  app_au_key_heard(p, queued, w, back);
}

static void app_au_say_latency(const app_au_period_t *p) {
  if (p->timed)
    app_au_say(
        "latency: %u timed events: min %.1f ms, avg %.1f ms, max %.1f ms event -> DAC (the stamp is up to one input-poll gap late); %u rewinds; %u xruns\n",
        p->timed, p->least / 1000.0, (double)p->sum / p->timed / 1000.0, p->most / 1000.0, p->rewinds, g_alsa.xruns);
}
