/* app_simrun.h — a session of the simulator as it goes on: a block of sound at a time, the decoder's steps, a pass of
 * the main loop, and the records that stand in for the panel.
 * A piece of app_sim.h, which alone includes it, and whose head says which thread runs what. */

/* a session: its script, its sound, and what the simulator keeps for itself */
typedef struct {
  FILE *script, *out;
  /* the line that is played: its time, ms, the event, the numbers behind it (nn of them), the word there, and the
   * line as it stands */
  int64_t when;
  char ev[32], word[128], line[256];
  int n[6], nn;
  int trace;       /* MDJ_SIM_TRACE: the log says more */
  app_loop_t loop; /* the main loop's own words (app_pass) */
  /* the sound so far, in frames and in ms, and how many frames a block has (MDJ_SIM_PERIOD) */
  uint32_t frames, block;
  int64_t ms;
  int64_t net_t0; /* --net: the real clock at the first frame */
  /* the output clock: how many frames lie between a write and the DAC; JITTER: by how many its next look at the DAC is
   * off; STALL: the frame at which that is made up for; the deck's jump_gen at the last block. MDJ_SIM_BLOCKS */
  int64_t buffer, jitter;
  uint32_t stall_to, jumps;
  int say_blocks;
  /* the self-check (MDJ_SIM_REF): the track decoded from end to end, and how many blocks were not the same */
  int16_t *ref;
  uint64_t ref_n;
  int ref_bad;
  /* counted already: the window's underruns and copies, the deck's silent stops, and which deck that was */
  int under;
  uint32_t copies, stops, stops_gen;
  /* what SHOT draws into, and how many it has written */
  mdj_fb_t shot;
  int shots;
  /* MDJ_SIM_FPS: a model of fb0 that is given so many frames a second, and how it was at the last FRAMES; the time of
   * the next one; how many times it did not hold the frame after its flip */
  mdj_fb_t panel, panel_was;
  int fps;
  int64_t next_frame;
  uint32_t panel_bad;
} app_session_t;

/* a file in DIR: the folder of --shots, else the current one */
static void app_sim_path(const app_t *a, char path[300], const char *name) {
  snprintf(path, 300, "%s/%s", a->simu.shots ? a->simu.shots : ".", name);
}

/* ---------- the self-check, and the model of fb0 ---------- */
/* the self-check of what is decoded: mdj_pcm.h hands over each piece (MDJ_PCM_DEBUG), and it is compared with
 * MDJ_SIM_REF's */
static const int16_t *g_dbg_ref;
static uint32_t g_dbg_refn;
static int g_dbg_bad;

static void dbg_hook(uint32_t frame, const int16_t *pcm, uint32_t n, const char *where) {
  if (!g_dbg_ref)
    return;
  for (uint32_t i = 0; i < n && frame + i < g_dbg_refn; i++)
    if (pcm[i * 2] != g_dbg_ref[(frame + i) * 2] || pcm[i * 2 + 1] != g_dbg_ref[(frame + i) * 2 + 1]) {
      if (g_dbg_bad++ < 3)
        fprintf(stderr, "decoder hook: %s chunk at frame %u wrong from +%u (got %d,%d ref %d,%d)\n", where, frame, i,
                pcm[i * 2], pcm[i * 2 + 1], g_dbg_ref[(frame + i) * 2], g_dbg_ref[(frame + i) * 2 + 1]);
      return;
    }
}

/* does the model of fb0 hold the frame that was drawn? Turned by 180 degrees, that is the same pixels in reverse
 * order */
static int app_fb_shows(const mdj_fb_t *f) {
  const uint16_t *d = (const uint16_t *)f->map, *s = (const uint16_t *)f->ram;
  size_t n = (size_t)f->w * (size_t)f->h;
  for (size_t i = 0; i < n; i++)
    if (d[i] != s[f->rot ? n - 1 - i : i])
      return 0;
  return 1;
}

/* the log's line about the flips since the last FRAMES: FRAMES has it, and the session's end */
static void app_frames_log(const app_session_t *s) {
  const mdj_fb_t *f = &s->panel, *o = &s->panel_was;
  uint32_t n = f->flips - o->flips;
  char b[48] = "every flip";
  if (s->panel_bad)
    snprintf(b, sizeof b, "%u of them NOT", s->panel_bad);
  fprintf(
      stderr,
      "sim: frames: %u flips (%s), %u wrote nothing, %u the whole frame; rows written %llu of %llu, 16-byte spans %llu of %llu; the model of fb0 held the frame after %s\n",
      n, f->rot ? "turned 180 degrees" : "as drawn", f->idle - o->idle, f->whole - o->whole,
      (unsigned long long)(f->rows - o->rows), (unsigned long long)n * (unsigned)f->h,
      (unsigned long long)(f->spans - o->spans), (unsigned long long)n * (unsigned)f->h * (unsigned)(f->w / 8), b);
}

/* ---------- a block of sound, and what comes with it ---------- */
/* does the deck play plainly? At the track's own speed, from a whole frame on, and with nothing that bends the rate or
 * the level: no jog, no ramp, no loop, no silence, no fade */
static int app_sim_plain(const mdj_deck_t *d) {
  return d->clk.playing && d->clk.rate_q32 == ((int64_t)1 << 32) && (d->clk.pos & 0xffffffffu) == 0 &&
         !d->loop_active && !d->master_tempo && !d->reverse && !d->touched && !d->coast && !d->tb &&
         d->nudge_q16 == 0 && d->jog_vel_q16 == 65536 && d->ramp_dir == 0 && !d->clk.edge && !d->clk.edge_in &&
         !d->stut_zero && !d->stut_fade && !d->dip_hlen && !d->dip_in && !d->quiet && !d->jump.busy;
}

/* n frames were rendered, and the deck played plainly as they began: so many of them it did. All of them, but for the
 * block in which a hot cue held in SLIP is over by itself (mdj_pad_lets_go): there it is those before the edge */
static uint32_t app_sim_plainly(const mdj_deck_t *d, uint32_t n) {
  if (!d->jump.busy)
    return n;
  return d->jump.at != MDJ_NO_JUMP ? d->jump.at - MDJ_SEAM : n - d->jump.down;
}

/* n frames that were played plainly, from frame `from` on: they have to be MDJ_SIM_REF's, sample for sample */
MDJ_NEEDS_DECK_LOCK
static void app_sim_compare(app_t *a, app_session_t *s, const int16_t *buf, uint32_t from, uint32_t n) {
  if (!s->ref || from + n > (uint32_t)s->ref_n)
    return;
  const int16_t *ref = s->ref + (size_t)from * 2;
  uint32_t i = 0;
  while (i < n && buf[i * 2] == ref[i * 2] && buf[i * 2 + 1] == ref[i * 2 + 1])
    i++;
  if (i == n || s->ref_bad++ >= 3)
    return;
  const int16_t *ring = mdj_pcm_frame(&a->dec.win, from + i);
  fprintf(stderr,
          "sim self-check: mismatch at frame %u (out %d,%d ring %d,%d ref %d,%d) window [%u,%u) rate %lld pos %lld\n",
          from + i, buf[i * 2], buf[i * 2 + 1], ring[0], ring[1], ref[i * 2], ref[i * 2 + 1], a->dec.win.base,
          a->dec.win.base + a->dec.win.len, (long long)a->dk.deck->clk.rate_q32, (long long)a->dk.deck->clk.pos);
}

/* the audio thread's work: a block is rendered under the deck lock, noted for the output clock, and written */
MDJ_TAKES_DECK_LOCK
static void app_sim_render(app_t *a, app_session_t *s) {
  int16_t buf[PERIOD * 2];
  uint32_t heard = 0, loop_in = 0, loop_end = 0;
  int looped = 0, np = 1;
  app_oc_piece_t pc[2];
  memset(pc, 0, sizeof pc);
  /* (after an XRUN: opened anew, with the longer buffer that the main loop has asked for) */
  if (a->au.au_periods_want > 0) {
    a->au.au_periods_now = a->au.au_periods_want;
    a->au.au_periods_want = 0;
  }
  pthread_mutex_lock(&a->dk.mx);
  const uint32_t gen = a->dk.oc_gen;
  mdj_deck_t *d = a->dk.deck;
  if (d) {
    const uint32_t jumps = d->jump_gen, from = mdj_pos(d);
    const int plain = app_sim_plain(d);
    heard = mdj_deck_heard_pos(d);
    looped = d->loop_active && d->loop_out != MDJ_NOCUE;
    loop_in = d->loop_in;
    loop_end = mdj_loop_end(d);
    const uint32_t n = mdj_deck_render(d, buf, s->block);
    if (n < s->block)
      memset(buf + n * 2, 0, (s->block - n) * 4);
    /* (the per-frame record: this stands in for the audio thread) */
    if (a->rec.fr.on)
      MDJ_STORE(g_fr_au.renders, g_fr_au.renders + 1);
    if (plain && n == s->block)
      app_sim_compare(a, s, buf, from, app_sim_plainly(d, n));
    np = app_oc_period(d, heard, s->block, d->jump_gen != jumps || d->jump_gen != s->jumps, pc);
    s->jumps = d->jump_gen;
  } else {
    memset(buf, 0, s->block * 4);
    pc[0].n = s->block;
  }
  pthread_mutex_unlock(&a->dk.mx);
  app_oc_record(&a->au.oc, pc, np, s->block, looped, loop_in, loop_end, gen);
  if (s->say_blocks)
    for (int i = 0, r = 0; i < np; r += (int)pc[i].n, i++)
      fprintf(stderr, "sim: block %u from %u n %u sf %d loop %d %u %u\n", s->frames + (uint32_t)r, pc[i].h0, pc[i].n,
              pc[i].sf, looped, loop_in, loop_end);
  fwrite(buf, 4, s->block, s->out);
  /* (the DAC's clock, whatever the track's rate) */
  s->frames += s->block;
  s->ms = (int64_t)s->frames * 1000 / MDJ_OUT_RATE;
}

/* JOGFILE: the frame heard after each block, and the deck's state */
MDJ_TAKES_DECK_LOCK
static void app_sim_heard(app_t *a, const app_session_t *s) {
  if (s->ms * 1000 >= a->simu.sim_jf.end)
    return;
  pthread_mutex_lock(&a->dk.mx);
  const mdj_deck_t *d = a->dk.deck;
  if (d)
    fprintf(stderr, "sim: bs %lld %u %d %d %d %d %d\n",
            (long long)((int64_t)s->frames * 1000000 / MDJ_OUT_RATE - a->simu.sim_jf.t0), mdj_deck_heard_pos(d),
            d->touched, d->coast, d->tb, d->ramp_dir, d->clk.playing);
  pthread_mutex_unlock(&a->dk.mx);
}

/* MDJ_SIM_FPS: a frame to the model of fb0; with FRAMEREC its record as well */
static void app_sim_frame(app_t *a, app_session_t *s) {
  if (!s->fps || s->ms < s->next_frame)
    return;
  s->next_frame += 1000 / s->fps;
  a->rec.sim_fr_t = s->ms * 1000;
  app_draw(a, &s->panel);
  mdj_fb_flip(&s->panel);
  s->panel_bad += !app_fb_shows(&s->panel);
  if (a->rec.fr.on)
    app_fr_end(a, &s->panel);
}

/* (the stick is out, and the track is one of its) */
static int app_sim_offline(const app_t *a) {
  return !a->usb.stick_present && !a->trk.track_remote;
}

/* the frames that the deck wanted and that were not decoded, counted for the session's last line */
MDJ_TAKES_DECK_LOCK
static void app_sim_underruns(app_t *a, app_session_t *s) {
  const mdj_pcm_t *w = &a->dec.win;
  if (!a->trk.have_track || w->underruns == s->under)
    return;
  if (app_sim_offline(a))
    a->simu.under_offline += w->underruns - s->under;
  s->under = w->underruns;
  if (!s->trace)
    return;
  pthread_mutex_lock(&a->dk.mx);
  mdj_deck_t *d = a->dk.deck;
  fprintf(
      stderr,
      "sim: underrun #%d at %lld ms (last event: %lld %s %d %d) pos %u window [%u,%u) want %u pin %u playing %d loop %d slip %d rev %d mt %d\n",
      w->underruns, (long long)s->ms, (long long)s->when, s->ev, s->n[0], s->n[1], d ? mdj_pos(d) : 0, w->base,
      w->base + w->len, w->want, w->pin, d ? d->clk.playing : 0, d ? d->loop_active : 0, d ? d->slipping : 0,
      d ? d->reverse : 0, d ? d->master_tempo : 0);
  pthread_mutex_unlock(&a->dk.mx);
}

/* what the deck's silent stop held back, counted like the underruns. A new deck counts from 0 */
MDJ_TAKES_DECK_LOCK
static void app_sim_stops(app_t *a, app_session_t *s) {
  pthread_mutex_lock(&a->dk.mx);
  mdj_deck_t *d = a->dk.deck;
  if (d && s->stops_gen != a->dk.oc_gen) {
    s->stops_gen = a->dk.oc_gen;
    s->stops = 0;
  }
  if (d && d->clk.stops != s->stops) {
    a->simu.sim_stops += d->clk.stops - s->stops;
    if (app_sim_offline(a))
      a->simu.sim_stops_off += d->clk.stops - s->stops;
    s->stops = d->clk.stops;
    if (s->trace)
      fprintf(stderr, "sim: silent stop at %lld ms (last event: %lld %s %d %d) pos %u window [%u,%u) rev %d\n",
              (long long)s->ms, (long long)s->when, s->ev, s->n[0], s->n[1], mdj_pos(d), a->dec.win.base,
              a->dec.win.base + a->dec.win.len, d->clk.rate_q32 < 0);
  }
  pthread_mutex_unlock(&a->dk.mx);
}

/* the decoder's thread: six steps a block. A far jump onto a point whose sound was kept ready copies that into the
 * window, which the log says; with each load that count begins again */
static void app_sim_decode(app_t *a, app_session_t *s) {
  for (int i = 0; i < 6 && a->trk.have_track && app_dec_step(a); i++) {
  }
  app_sim_stops(a, s);
  const mdj_pcm_t *w = &a->dec.win;
  if (!a->trk.have_track || w->copies == s->copies)
    return;
  if (w->copies > s->copies && s->trace)
    fprintf(stderr, "sim: a pre-roll copied into the window at %lld ms: [%u,%u)\n", (long long)s->ms, w->base,
            w->base + w->len);
  s->copies = w->copies;
}

/* the decoder's head start after a load, about 2.6 s of sound, before anyone can press PLAY. The new window counts its
 * underruns from 0 */
static void app_sim_head_start(app_t *a, app_session_t *s) {
  s->under = 0;
  for (int i = 0; i < 100 && mdj_pcm_fill_step(&a->dec.win); i++) {
  }
}

/* ---------- the panel ---------- */
/* a record of the driver with no button down: 0xFFFFFFFF on each ladder, and in a record held is 0 for EJECT and for
 * SHIFT. The jog's counts, and whether its top is touched */
static void app_sim_record(uint8_t r[MDJ_KEYB_REC], int jog, int touched) {
  memset(r, 0, MDJ_KEYB_REC);
  memset(r, 0xff, 12);
  r[30] = 1;
  r[32] = 1;
  r[34] = (uint8_t)(touched != 0);
  r[41] = (uint8_t)(jog & 0xff);
  r[42] = (uint8_t)((jog >> 8) & 0xff);
}

/* a record is read as the 1 ms reader would, at its own time, and then comes the main loop's pass over the mailbox */
MDJ_TAKES_DECK_LOCK
static void app_sim_read(app_t *a, const uint8_t *rec, int64_t t, int64_t dt) {
  /* (the knobs' bytes and the fader stand in every record, as on the unit) */
  mdj_input_t in;
  uint8_t r[MDJ_KEYB_REC];
  memcpy(r, rec, sizeof r);
  memcpy(r + 37, a->simu.sim_knob, 3);
  mdj_input_decode(r, &in);
  in.pitch = (uint32_t)a->simu.sim_fader;
  pthread_mutex_lock(&a->dk.mx);
  app_rd_step(a, &in, t, dt);
  pthread_mutex_unlock(&a->dk.mx);
  if (!a->simu.sim_drain_block)
    app_input_drain(a);
}

/* the end of an event's records: what the jog has added up is fed. On the unit more reads would follow */
MDJ_TAKES_DECK_LOCK
static void app_sim_read_end(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  app_rd_jog_take(a);
  pthread_mutex_unlock(&a->dk.mx);
}

/* the simulator's PUSH: the jog turned evenly, by dps degrees a second for so many ms, touched or not. It makes a
 * record for every millisecond up to `upto`, the time that has been rendered. As from the driver, the counts come every
 * 6 ms, and there are as many to a turn as the unit has. After 150 ms more of reads it says how far the track has moved
 * against its tempo, by the frame heard, and where the nudge's blocks of 60 ms fell (tests/nudge_check.py) */
MDJ_TAKES_DECK_LOCK
static void app_sim_push(app_t *a, int64_t upto, uint32_t rendered) {
  while (a->simu.sim_push.on && a->simu.sim_push.next <= upto) {
    int64_t t = a->simu.sim_push.next, k = (t - a->simu.sim_push.t0) / 6000 * 6000,
            m = (int64_t)a->simu.sim_push.ms * 1000;
    if (k > m)
      k = m;
    int64_t v = a->simu.sim_push.dps < 0 ? -(int64_t)a->simu.sim_push.dps : a->simu.sim_push.dps,
            c = v * (a->inp.km.jog_ticks > 0 ? a->inp.km.jog_ticks : 2048) * k / 360000000;
    if (a->simu.sim_push.dps < 0)
      c = -c;
    uint8_t r[MDJ_KEYB_REC];
    app_sim_record(r, (int)(c - a->simu.sim_push.done), a->simu.sim_push.touched);
    a->simu.sim_push.done = c;
    app_sim_read(a, r, t, 1000);
    a->simu.sim_push.next += 1000;
    if (a->simu.sim_push.next > a->simu.sim_push.end) {
      a->simu.sim_push.on = 0;
      app_sim_read_end(a);
      pthread_mutex_lock(&a->dk.mx);
      mdj_deck_t *d = a->dk.deck;
      int64_t mv = d ? (int64_t)mdj_deck_heard_pos(d) - a->simu.sim_push.h0 : 0,
              fr = (int64_t)rendered - a->simu.sim_push.r0,
              nom = d ? ((fr * d->clk.pitch_q16 >> 16) * d->clk.base_q16 >> 16) : 0, sh = mv - nom;
      uint32_t rt = a->trk.rate ? a->trk.rate : 44100;
      fprintf(
          stderr,
          "sim: push %+d deg/s for %d ms (%lld counts%s, nudge clock %lld us): the track moved %+lld frames against the tempo's (%+lld tenths of a ms)\n",
          (int)a->simu.sim_push.dps, a->simu.sim_push.ms, (long long)c, d && d->master_tempo ? ", KEYLOCK" : "",
          (long long)a->simu.sim_push.n0, (long long)sh, (long long)(sh * 10000 / (int64_t)rt));
      pthread_mutex_unlock(&a->dk.mx);
    }
  }
}

/* the simulator's JOGFILE: a trace of the jog, read by read up to `upto`: the change of its count, its touch line, and
 * PLAY pressed where its play state changes */
MDJ_TAKES_DECK_LOCK
static void app_sim_jogfile(app_t *a, int64_t upto) {
  struct mdj_jf_rd *q = a->simu.sim_jf.r;
  while (a->simu.sim_jf.i < a->simu.sim_jf.n && a->simu.sim_jf.t0 + q[a->simu.sim_jf.i].t <= upto) {
    int i = a->simu.sim_jf.i++, j = i ? i - 1 : 0;
    if (q[i].pl != q[j].pl) {
      pthread_mutex_lock(&a->dk.mx);
      if (a->dk.deck)
        mdj_play_pause(a->dk.deck);
      pthread_mutex_unlock(&a->dk.mx);
    }
    int32_t dl = q[i].c - q[j].c;
    if (dl > 32767)
      dl = 32767;
    if (dl < -32768)
      dl = -32768;
    uint8_t r[MDJ_KEYB_REC];
    app_sim_record(r, dl, q[i].tl);
    app_sim_read(a, r, a->simu.sim_jf.t0 + q[i].t, i ? q[i].t - q[j].t : 1000);
  }
  if (a->simu.sim_jf.n && a->simu.sim_jf.i >= a->simu.sim_jf.n) {
    app_sim_read_end(a);
    free(q);
    a->simu.sim_jf.r = 0;
    a->simu.sim_jf.n = a->simu.sim_jf.i = 0;
  }
}

/* ---------- the clock, and the main loop's pass ---------- */
/* the time at which the pass behind this block begins, and where the output clock then finds the DAC: the block was
 * written just now, and no other is in hand. The clock is the sound rendered so far; with --net it is the real one, and
 * this waits for it, so that the block is heard now. A STALL's blocks are all written at its end */
static void app_sim_clock(app_t *a, app_session_t *s) {
  if (a->simu.sim_net) {
    const int64_t w = s->net_t0 + (int64_t)s->frames * 1000000 / MDJ_OUT_RATE - mdj_now_us();
    if (w > 0)
      usleep((useconds_t)w);
    a->simu.sim_now_us = mdj_now_us();
  } else
    a->simu.sim_now_us = (s->frames < s->stall_to ? (int64_t)s->stall_to * 1000 / MDJ_OUT_RATE : s->ms) * 1000;
  mdj_oc_written(&a->au.oc, s->buffer - s->jitter, 0, a->simu.sim_now_us);
  s->jitter = 0;
}

/* a pass of the main loop, the unit's own (app_pass). It finds no panel here and draws nothing: the frames are
 * MDJ_SIM_FPS's (app_sim_frame). Where CONTINUE has brought the next track, its decoder gets a head start.
 * MDJ_SIM_DRAIN=block: the reader's mailbox is emptied here alone */
MDJ_TAKES_DECK_LOCK
static void app_sim_pass(app_t *a, app_session_t *s) {
  const uint32_t load = a->dk.load_gen;
  app_pass(a, &s->loop, a->simu.sim_now_us);
  if (a->dk.load_gen != load)
    app_sim_head_start(a, s);
  if (a->simu.sim_drain_block)
    app_input_drain(a);
}

/* a block, and all that the unit's threads and its main loop do meanwhile */
MDJ_TAKES_DECK_LOCK
static void app_sim_block(app_t *a, app_session_t *s) {
  /* (PUSH and JOGFILE: their reads up to this block) */
  const int64_t now = (int64_t)s->frames * 1000000 / MDJ_OUT_RATE;
  if (a->simu.sim_push.on)
    app_sim_push(a, now, s->frames);
  if (a->simu.sim_jf.n)
    app_sim_jogfile(a, now);
  app_sim_render(a, s);
  app_sim_heard(a, s);
  app_sim_frame(a, s);
  app_sim_underruns(a, s);
  app_sim_decode(a, s);
  app_sim_clock(a, s);
  app_sim_pass(a, s);
}
