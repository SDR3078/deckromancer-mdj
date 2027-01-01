/* mdj_deck_cues.h — the cue points as a list: taken from the track, stored, deleted, called, counted down to, and
 * handed on to be written back. A piece of mdj_deck.h, which alone includes it. */

/* a time in ms as a frame of the track, 1 at least */
static inline uint32_t mdj_ms2f(const mdj_deck_t *d, uint32_t ms) {
  uint64_t f = ((uint64_t)ms * d->rate) / 1000;
  return f < 1 ? 1 : (uint32_t)f;
}

/* the list out of the track's files (mdj_cues.h) into the deck: the hot cues A to H, and the memory points in the
 * track's order */
static inline void mdj_deck_load_cues(mdj_deck_t *d, const mdj_cues_t *C) {
  d->mem_n = 0;
  for (int i = 0; i < C->n; i++) {
    const mdj_cue_t *c = &C->c[i];
    if (c->hot >= 1 && c->hot <= MDJ_HOTCUES) {
      int n = c->hot - 1;
      d->hot[n] = mdj_ms2f(d, c->time_ms);
      d->hot_out[n] = (c->type == 2 && c->loop_ms > c->time_ms) ? mdj_ms2f(d, c->loop_ms) : MDJ_NOCUE;
      mdj_cue_rgb(c, &d->hot_rgb[n][0], &d->hot_rgb[n][1], &d->hot_rgb[n][2]);
      d->hot_has_rgb[n] = 1;
    } else if (d->mem_n < MDJ_MEMCUES) {
      uint32_t in = mdj_ms2f(d, c->time_ms),
               out = (c->type == 2 && c->loop_ms > c->time_ms) ? mdj_ms2f(d, c->loop_ms) : MDJ_NOCUE;
      int k = d->mem_n;
      while (k > 0 && d->mem_in[k - 1] > in) {
        d->mem_in[k] = d->mem_in[k - 1];
        d->mem_out[k] = d->mem_out[k - 1];
        d->mem_active[k] = d->mem_active[k - 1];
        memcpy(d->mem_name[k], d->mem_name[k - 1], sizeof d->mem_name[k]);
        k--;
      }
      d->mem_in[k] = in;
      d->mem_out[k] = out;
      d->mem_active[k] = (uint8_t)(out != MDJ_NOCUE && mdj_cue_active(c));
      mdj_text_copy(d->mem_name[k], sizeof d->mem_name[k], c->comment);
      d->mem_n++;
    }
  }
}

/* does this time come back as it was, in a track of this rate? The deck keeps a place as a frame in 32 bits (mdj_ms2f;
 * MDJ_NOCUE is none), so one beyond 27 hours at 44.1 kHz, or 6 at 192, would be written back as another. Only a damaged
 * file has such a time */
static inline int mdj_cue_ms_holds(uint32_t ms, uint32_t rate) {
  return (uint64_t)ms * rate / 1000 < MDJ_NOCUE;
}

/* How many entries of a loaded list would a write-back delete or change? It makes the list anew out of the deck, so
 * none is made for a track that has one of these:
 *   - what the reader could not keep, or would give back otherwise (lost and odd in mdj_cues_t);
 *   - memory points beyond MDJ_MEMCUES, hot cues beyond H, a letter that is there twice;
 *   - a loop that ends where it begins or before; an entry that is neither a cue nor a loop; a time that the deck
 *     cannot keep.
 * *odd, if given: how many of them rekordbox itself would never write. Then the DJ reads FILE DAMAGED, else LIST TOO
 * BIG. FINDINGS Addendum 58 §1.2 */
static inline int mdj_deck_cues_lost(const mdj_cues_t *C, uint32_t rate, int *odd) {
  int lim = C->lost, od = C->odd, mem = 0;
  uint32_t hot_seen = 0;
  for (int i = 0; i < C->n; i++) {
    const mdj_cue_t *c = &C->c[i];
    /* (beyond what the deck holds: left out) */
    if (c->hot > MDJ_HOTCUES || (!c->hot && ++mem > MDJ_MEMCUES)) {
      lim++;
      continue;
    }
    /* (held, but it would be written back as something else) */
    if ((c->type != 1 && c->type != 2) || (c->type == 2 && c->loop_ms <= c->time_ms))
      od++;
    else if (!mdj_cue_ms_holds(c->time_ms, rate) || (c->type == 2 && !mdj_cue_ms_holds(c->loop_ms, rate)))
      /* (a time that the deck cannot keep) */
      od++;
    else if (c->hot) {
      if (hot_seen >> c->hot & 1)
        od++;
      else
        hot_seen |= 1u << c->hot;
    }
  }
  if (odd)
    *odd = od;
  return lim + od;
}

/* MEMORY: the CUE point, or the loop that runs, becomes a memory point. If it is there already nothing changes. A
 * memory loop that begins there gets the new length. A cue and a loop at one place are two points. Which one it is in
 * the list, or -1: the list is full */
static inline int mdj_mem_store(mdj_deck_t *d) {
  uint32_t in = d->cue, out = MDJ_NOCUE, whole = MDJ_NOCUE;
  if (mdj_deck_loops(d)) {
    in = d->loop_in;
    out = d->loop_out;
    whole = out + d->loop_cut;
  }
  /* already there. (One off the stick that ends behind the track is cut there as it is called: it is that one all the
   * same, and stays as it is) */
  for (int i = 0; i < d->mem_n; i++)
    if (d->mem_in[i] == in && (d->mem_out[i] == out || d->mem_out[i] == whole))
      return i;
  /* (the loop's new length) */
  for (int i = 0; i < d->mem_n; i++)
    if (d->mem_in[i] == in && d->mem_out[i] != MDJ_NOCUE && out != MDJ_NOCUE) {
      d->mem_out[i] = out;
      d->cue_gen++;
      return i;
    }
  if (d->mem_n >= MDJ_MEMCUES)
    return -1;
  int k = d->mem_n;
  while (k > 0 && d->mem_in[k - 1] > in) {
    d->mem_in[k] = d->mem_in[k - 1];
    d->mem_out[k] = d->mem_out[k - 1];
    d->mem_active[k] = d->mem_active[k - 1];
    memcpy(d->mem_name[k], d->mem_name[k - 1], sizeof d->mem_name[k]);
    k--;
  }
  d->mem_in[k] = in;
  d->mem_out[k] = out;
  d->mem_active[k] = 0;
  d->mem_name[k][0] = 0;
  d->mem_n++;
  d->cue_gen++;
  return k;
}

/* DELETE: the memory point that is nearest to the playhead goes, if one is within a beat of it. Which one it was, or
 * -1 */
static inline int mdj_mem_delete(mdj_deck_t *d) {
  if (!d->mem_n)
    return -1;
  uint32_t pos = mdj_pos(d);
  uint32_t tol = mdj_beatlen_at(d, pos);
  int best = -1;
  uint32_t bd = tol;
  for (int i = 0; i < d->mem_n; i++) {
    uint32_t dd = d->mem_in[i] > pos ? d->mem_in[i] - pos : pos - d->mem_in[i];
    if (dd <= bd) {
      bd = dd;
      best = i;
    }
  }
  if (best < 0)
    return -1;
  for (int i = best; i + 1 < d->mem_n; i++) {
    d->mem_in[i] = d->mem_in[i + 1];
    d->mem_out[i] = d->mem_out[i + 1];
    d->mem_active[i] = d->mem_active[i + 1];
    memcpy(d->mem_name[i], d->mem_name[i + 1], sizeof d->mem_name[i]);
  }
  d->mem_n--;
  d->cue_gen++;
  return best;
}

/* a loop's length in beats, as rekordbox writes it: 1 to 64 over 1, or 1 over 2, 4 or 8. Any other length is 0 over 0,
 * as rekordbox writes a loop that was set by hand */
__attribute__((noinline, unused)) static void mdj_loop_fraction(uint32_t len, uint32_t bl, uint16_t *num,
                                                                uint16_t *den) {
  *num = 0;
  *den = 0;
  if (!bl || !len)
    return;
  uint32_t tol = bl / 32;
  for (uint32_t n = 1; n <= 64; n++) {
    uint64_t t = (uint64_t)bl * n;
    uint64_t dd = t > len ? t - len : len - t;
    if (dd <= tol) {
      *num = (uint16_t)n;
      *den = 1;
      return;
    }
  }
  for (uint32_t q = 2; q <= 8; q *= 2) {
    uint32_t t = bl / q;
    uint32_t dd = t > len ? t - len : len - t;
    if (dd <= tol / q + 1) {
      *num = 1;
      *den = (uint16_t)q;
      return;
    }
  }
}

/* a place in ms, as the analysis files have it: the nearest. But one in the track stays in it: a loop that was cut at
 * the track's end would else end up to half a millisecond behind it. (A place that came from the stick goes back as it
 * came, wherever it lies) */
static inline uint32_t mdj_f2ms(const mdj_deck_t *d, uint32_t f) {
  const uint64_t ms = ((uint64_t)f * 1000 + d->rate / 2) / d->rate, end = d->clk.src_frames;
  return (uint32_t)(f < end && ms * d->rate > end * 1000 ? ms - 1 : ms);
}

/* the entry of the loaded list from which this point of the deck came: the same letter (or a memory point), the same
 * time and loop's end (0: a cue), and as ACTIVE. The deck keeps frames, and each millisecond comes out of them as it
 * went in. An entry stands for one point only (`taken`, a bit for each: MDJ_CUES_MAX is 64), so two cues at one place
 * each keep their own comment and colour.
 * name: a memory point's, as the deck has it. A loop of these can have got a new length from MEMORY, and then it is the
 * entry that ends elsewhere. (Without a name, where that entry has one, it is a new loop: the DJ has deleted the old
 * one, and stored this at its place.) Points at one place stand in the deck as in the list, for MEMORY puts a new one
 * behind them and DELETE takes the last: so a loop with a new length does not take another one's entry */
__attribute__((noinline, unused)) static const mdj_cue_t *mdj_cue_orig(const mdj_cues_t *orig, uint8_t hot,
                                                                       uint32_t t_ms, uint32_t l_ms, int active,
                                                                       const char *name, uint64_t *taken) {
  for (int i = 0; orig && i < orig->n; i++) {
    const mdj_cue_t *c = &orig->c[i];
    if ((*taken >> i & 1) || c->hot != hot || c->type != (l_ms ? 2 : 1) || c->time_ms != t_ms ||
        mdj_cue_active(c) != active)
      continue;
    if (l_ms && c->loop_ms != l_ms && (!name || !name[0] != !c->comment[0]))
      continue;
    *taken |= 1ull << i;
    return c;
  }
  return 0;
}

/* The deck's points as a list to be written to the stick: the hot cues A to H, then the memory points by their time (in
 * which order they stand in a file is its own matter: mdj_anlz_write.h). One that has not changed goes back as it came
 * (`orig`, the list with which the track was loaded), with its colour and its comment. A new one gets what rekordbox
 * gives it: a hot cue green, a loop orange, a memory point no colour */
static inline void mdj_deck_export_cues(const mdj_deck_t *d, const mdj_cues_t *orig, mdj_cues_t *C) {
  memset(C, 0, sizeof *C);
  C->over = orig ? orig->over : 0;
  uint64_t taken = 0;
  for (int i = 0; i < MDJ_HOTCUES && C->n < MDJ_CUES_MAX; i++)
    if (d->hot[i] != MDJ_NOCUE) {
      int type = d->hot_out[i] != MDJ_NOCUE ? 2 : 1;
      uint32_t t = mdj_f2ms(d, d->hot[i]), l = type == 2 ? mdj_f2ms(d, d->hot_out[i]) : 0;
      const mdj_cue_t *o = mdj_cue_orig(orig, (uint8_t)(i + 1), t, l, 0, 0, &taken);
      mdj_cue_t *c = &C->c[C->n++];
      if (o) {
        *c = *o;
        continue;
      }
      c->hot = (uint8_t)(i + 1);
      c->type = (uint8_t)type;
      c->time_ms = t;
      c->loop_ms = l;
      c->has_rgb = 1;
      if (d->hot_has_rgb[i]) {
        c->r = d->hot_rgb[i][0];
        c->g = d->hot_rgb[i][1];
        c->b = d->hot_rgb[i][2];
      } else if (type == 2) {
        c->r = 0xff;
        c->g = 0x8c;
        c->b = 0x00;
      } else {
        c->r = 0x1a;
        c->g = 0xff;
        c->b = 0x00;
      }
      c->color_code = (c->r == 0x1a && c->g == 0xff && c->b == 0x00)   ? MDJ_CCODE_HOT
                      : (c->r == 0xff && c->g == 0x8c && c->b == 0x00) ? MDJ_CCODE_LOOP
                                                                       : 0;
      if (type == 2)
        mdj_loop_fraction(d->hot_out[i] - d->hot[i], mdj_beatlen_at((mdj_deck_t *)d, d->hot[i]), &c->loop_beats,
                          &c->loop_den);
    }
  for (int i = 0; i < d->mem_n && C->n < MDJ_CUES_MAX; i++) {
    const uint32_t in = mdj_f2ms(d, d->mem_in[i]), end = d->mem_out[i] == MDJ_NOCUE ? 0 : mdj_f2ms(d, d->mem_out[i]);
    const mdj_cue_t *o = mdj_cue_orig(orig, 0, in, end, d->mem_active[i], d->mem_name[i], &taken);
    mdj_cue_t *c = &C->c[C->n++];
    if (o)
      *c = *o;
    if (o && c->loop_ms == end)
      continue;
    /* (a new one; or a loop's new length: its name, its colour and that it is ACTIVE stay) */
    c->type = end ? 2 : 1;
    c->time_ms = in;
    c->loop_ms = end;
    if (end)
      mdj_loop_fraction(d->mem_out[i] - d->mem_in[i], mdj_beatlen_at((mdj_deck_t *)d, d->mem_in[i]), &c->loop_beats,
                        &c->loop_den);
  }
}

/* below */
static inline void mdj_loop_halve(mdj_deck_t *d);
static inline void mdj_loop_double(mdj_deck_t *d);

/* CUE/LOOP CALL: the next memory point, or below 0 the one before. That lies 50 ms at least before the playhead, so
 * from one point it goes to the one before. As on a CDJ the deck then stands on it, silent, with a hard cut, whatever
 * it was doing, and it is the CUE point. A stored loop stands at its beginning and is armed: PLAY loops, and CUE comes
 * back to it. While a loop plays, the two buttons are LOOP 1/2X and 2X instead. Which point it is; -1: there is none
 * that way; -2: the loop was halved or doubled. DECISIONS Q251 */
static inline int mdj_mem_call(mdj_deck_t *d, int dir) {
  /* (not while PAUSE brakes) */
  if (mdj_deck_goes(d) && d->ramp_dir >= 0 && !d->cue_held && mdj_deck_loops(d)) {
    if (dir < 0)
      mdj_loop_halve(d);
    else
      mdj_loop_double(d);
    return -2;
  }
  if (!d->mem_n)
    return -1;
  uint32_t pos = mdj_pos(d);
  int k = -1;
  if (dir > 0) {
    for (int i = 0; i < d->mem_n; i++)
      if (d->mem_in[i] > pos + d->rate / 20) {
        k = i;
        break;
      }
  } else {
    for (int i = d->mem_n - 1; i >= 0; i--)
      if (d->mem_in[i] + d->rate / 20 < pos) {
        k = i;
        break;
      }
  }
  if (k < 0)
    return -1;
  mdj_deck_seek(d, d->mem_in[k]);
  d->cue = d->call_cue = mdj_pos(d); /* (of a point behind the track's end that is the end) */
  d->slip_paused = 0;                /* (nothing runs on behind the deck. A loop that was called slips from PLAY on) */
  mdj_deck_stop(d, MDJ_STANDS_ON_CUE);
  d->cue_held = 0;
  d->pj = 0;
  d->pj_land = 0;
  d->search_step = 0;
  /* (without a fade) */
  d->stut_fade = 0;
  d->stut_zero = 0;
  d->loop_pend = MDJ_NOCUE;
  if (d->mem_out[k] != MDJ_NOCUE) {
    mdj_loop_set(d, d->mem_in[k], d->mem_out[k]);
    d->loop_active = 1;
  } else
    d->loop_active = 0;
  return k;
}

/* the countdown of a CDJ-3000: bars and beats from the playhead to the next memory point, "12.3" being 12 bars and 3
 * beats, by the length of a beat at the playhead. 0: there is none ahead */
static inline int mdj_mem_countdown(mdj_deck_t *d, uint32_t *bars, uint32_t *beats) {
  uint32_t pos = mdj_pos(d);
  int k = -1;
  for (int i = 0; i < d->mem_n; i++)
    if (d->mem_in[i] > pos) {
      k = i;
      break;
    }
  if (k < 0)
    return 0;
  uint32_t bl = mdj_beatlen_at(d, pos);
  if (!bl)
    return 0;
  /* (to the nearest beat) */
  uint32_t b = (d->mem_in[k] - pos + bl / 2) / bl;
  *bars = b / 4;
  *beats = b % 4;
  return 1;
}

/* An active loop begins when the playhead comes to it: the deck plays forwards by itself, and no other loop runs.
 * Called after every render, with the place where that began. A deck that was just put there takes a loop that begins
 * in this very place, too: a hot cue on its start does, as on a CDJ-2000NXS2, and PLAY from it. The loop does not begin
 * again while the deck plays on after LOOP EXIT: the playhead has to come from before it once more, as on a CDJ. When
 * BEAT SYNC puts the deck back, by half a beat at most, that does not count as such: the loop that the DJ has just left
 * would begin again (al_from). Which memory point it is, or -1 */
static inline int mdj_active_loop_check(mdj_deck_t *d, uint32_t p_before) {
  const uint32_t p_after = mdj_pos(d);
  const int put = d->al_jump_gen != d->jump_gen;
  int hit = -1;
  if (d->clk.playing)
    d->al_jump_gen = d->jump_gen;
  if (put || p_after < p_before)
    d->al_from = 0;
  /* (the deck comes to what lies behind this) */
  const uint32_t from = put ? p_before - 1 : p_before > d->al_from ? p_before : d->al_from;
  if (p_after >= p_before && !d->loop_active && d->clk.playing && d->clk.rate_q32 > 0 && !mdj_deck_held(d) &&
      !d->reverse)
    for (int i = 0; i < d->mem_n; i++) {
      const uint32_t in = d->mem_in[i] ? d->mem_in[i] : 1; /* (the deck is never before frame 1) */
      if (d->mem_active[i] && d->mem_out[i] != MDJ_NOCUE && d->mem_out[i] > in && in > from && in <= p_after) {
        hit = i;
        break;
      }
    }
  /* (it begins here: in the block that came to it, the deck has played on, past the end of a very short one) */
  if (hit >= 0) {
    mdj_loop_set(d, d->mem_in[hit], d->mem_out[hit]);
    mdj_loop_cues(d);
    d->loop_active = 1;
    mdj_loop_here(d);
    mdj_slip_begins(d);
  }
  return hit;
}
