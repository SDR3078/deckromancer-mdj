/* mdj_ui.h — the deck's screen, 480x272: title and artist, BPM, key and pitch, the waveform with its beats and cues,
 * the overview, the time, the hot cues.
 *
 * Pure drawing: it takes the state of the deck, of the waveform and of the track, and writes it into the frame
 * (mdj_draw.h). The main loop draws with it, from a copy of the deck (app_draw.h). The browser's screen is
 * mdj_library_browse.h's. */
#ifndef MDJ_UI_H
#define MDJ_UI_H
#ifndef MDJ_UI_MARK
/* the per-frame record's two checkpoints in the deck view (mdj_player.c, mdj_framerec.h): 0 the detail waveform drawn,
 * 1 the overview */
#define MDJ_UI_MARK(k) ((void)0)
#endif
#include "../common/mdj_fb.h"
#include "mdj_wave.h"
#include "mdj_cues.h"
#include "mdj_deck.h"
#include "mdj_anlz.h"
#include "mdj_art.h"
#include "mdj_keyname.h"
#include <stdio.h>

typedef struct {
  /* from the library row (bpm100 = analysed tempo) */
  char title[96], artist[48], key[8];
  uint32_t bpm100;
  /* PSSI phrases (0 = none) */
  mdj_phrase_t phr[64];
  int nphr, mood;
  /* album art tile (mdj_art.h), 0 = draw the placeholder */
  uint16_t art[MDJ_ART_DECK * MDJ_ART_DECK];
  int has_art;
  int time_scale; /* bar under the detail view: 0 phrases (default), 1 minute ticks (WAVEFORM DIVISIONS = TIME SCALE) */
  /* a one-line message in the status area until t_ms passes toast_until_ms (0 = none) */
  const char *toast;
  uint32_t toast_until_ms;
  int no_usb; /* the stick is out: "NO USB" in the status area, blinking */
  /* BEAT SYNC / MASTER: synced (in, or on its way), master, the master's tempo beyond the deck's */
  int sync, master, sync_locked, sync_range;
  int sync_no_beats; /* synced, on a track without beats: SYNC waits for the next one (DECISIONS Q309) */
  /* the track's key as an index (mdj_keyname.h), -1 unknown: the header shows the shifted key when the deck shifts */
  int key_index;
  int key_alnum; /* KEY DISPLAY FORMAT for the shifted key */
  /* the other player on the LINK port (name from its beacon), and whether it is heard */
  char peer[16];
  int peer_seen;
  int track_remote; /* the loaded track streams from the other player's stick (LINK) */
  /* Pro DJ Link: our player number (0: none yet), the mixer's on-air for it */
  int player_num, on_air;
  int bpm_sync;          /* in SYNC, but off the beat by the DJ's own timing: BPM SYNC (DECISIONS Q297, Q309) */
  int32_t tempo_q16;     /* while the sync drives the deck: the tempo it matches (0: the deck's own pitch), ... */
  uint32_t tempo_bpm100; /* ... and the master's BPM as it states it, x100 (0: the track's own at that tempo) */
} mdj_ui_meta_t;

/* ---- a tempo as it is written: on the deck's screen, and in the message that says where the fader takes over ---- */
/* a track's BPM (x100) at a tempo, to the nearest 0.01. As the network's packets round it (mdj_pl_eff_bpm100), so two
 * decks at one tempo show one number. (Cut off instead, a deck matched to 126.00 would show 125.99) */
static inline uint32_t mdj_ui_bpm100(uint32_t bpm100, int32_t tempo_q16) {
  return (uint32_t)(((uint64_t)bpm100 * (uint32_t)tempo_q16 + 0x8000) >> 16);
}

/* a tempo in percent, to the nearest 0.01 and with its sign. (With the whole percents and the rest printed apart, -0.39
 * % would show as +0.39 %) */
static inline void mdj_ui_percent_text(int32_t tempo_q16, char *o, size_t cap) {
  int64_t x = ((int64_t)tempo_q16 - 65536) * 10000;
  int hundredths = (int)((x + (x < 0 ? -32768 : 32768)) / 65536);
  int size = hundredths < 0 ? -hundredths : hundredths;
  snprintf(o, cap, "%c%d.%02d%%", hundredths < 0 ? '-' : '+', size / 100, size % 100);
}

/* phrase colours (CDJ-3000 palette, roughly): intro blue, verse/up green, down purple, bridge yellow, chorus red, outro
 * grey */
static inline uint16_t mdj_phrase_colour(int mood, int kind) {
  const char *n = mdj_phrase_name(mood, kind);
  if (!strcmp(n, "INTRO"))
    return mdj_rgb565(60, 120, 255);
  if (!strcmp(n, "CHORUS"))
    return mdj_rgb565(255, 70, 70);
  if (!strcmp(n, "OUTRO"))
    return mdj_rgb565(130, 130, 150);
  if (!strcmp(n, "DOWN"))
    return mdj_rgb565(170, 80, 255);
  if (!strcmp(n, "BRIDGE"))
    return mdj_rgb565(255, 210, 60);
  return mdj_rgb565(70, 210, 110);
}

/* title marquee: if the text is wider than `maxw`, scroll it back and forth with time */
static inline void mdj_ui_marquee(mdj_fb_t *f, const mdj_font_t *F, int x, int y, const char *s, uint16_t c, int maxw,
                                  uint32_t t_ms) {
  int w = mdj_fb_textw(F, s);
  if (w <= maxw) {
    mdj_fb_print(f, F, x, y, s, c, maxw);
    return;
  }
  int over = w - maxw;
  uint32_t period = (uint32_t)(over * 40 + 3000);
  uint32_t t = t_ms % period;
  int off;
  if (t < 1500)
    off = 0;
  else if (t < 1500 + (uint32_t)over * 20)
    off = (int)((t - 1500) / 20);
  else if (t < 3000 + (uint32_t)over * 20)
    off = over;
  else
    off = over - (int)((t - 3000 - (uint32_t)over * 20) / 20);
  /* the letters that begin within [x, x+maxw), the text shifted left by `off` pixels */
  int lx = x - off;
  for (uint32_t letter; lx < x + maxw && (letter = mdj_text_letter(&s)); lx += F->w)
    if (lx >= x)
      mdj_fb_glyph(f, F, lx, y, mdj_text_glyph(letter), c);
}

static inline void mdj_ui_markers(const mdj_deck_t *d, mdj_marker_t *mk, int *n) {
  int k = 0;
  for (int i = 0; i < MDJ_HOTCUES && k < MDJ_CUES_MAX; i++)
    if (d->hot[i] != MDJ_NOCUE) {
      mdj_marker_t *m = &mk[k++];
      m->frame = d->hot[i];
      m->out = d->hot_out[i];
      m->label = (char)('A' + i);
      m->name = 0;
      m->active = 0;
      if (d->hot_has_rgb[i]) {
        m->r = d->hot_rgb[i][0];
        m->g = d->hot_rgb[i][1];
        m->b = d->hot_rgb[i][2];
      } else {
        m->r = 0x1a;
        m->g = 0xff;
        m->b = 0x00;
      }
    }
  for (int i = 0; i < d->mem_n && k < MDJ_CUES_MAX; i++) {
    mdj_marker_t *m = &mk[k++];
    m->frame = d->mem_in[i];
    m->out = d->mem_out[i];
    m->label = 0;
    m->r = 255;
    m->g = 70;
    m->b = 50;
    if (m->out != MDJ_NOCUE) {
      m->r = 255;
      m->g = 140;
      m->b = 0;
    }
    m->name = d->mem_name[i][0] ? d->mem_name[i] : 0;
    m->active = d->mem_active[i];
  }
  *n = k;
}

/* a loop's length as the screen says it: in whole beats, or the part of a beat it is. (Half a beat is such a part, also
 * where a beat has an even number of frames) */
static inline void mdj_ui_loop_text(const mdj_deck_t *d, char *o, size_t cap) {
  if (d->loop_out == MDJ_NOCUE) {
    snprintf(o, cap, "LOOP  --");
    return;
  }
  if (!d->loop_active) {
    snprintf(o, cap, "RELOOP");
    return;
  }
  const uint32_t beat = mdj_beatlen_at((mdj_deck_t *)d, d->loop_in);
  const int64_t size = mdj_loop_size(d);
  const uint32_t len = size > 0 ? (uint32_t)size : 1;
  if (len > beat / 2) {
    const uint32_t beats = (len + beat / 2) / beat;
    snprintf(o, cap, "LOOP %u beat%s", beats, beats == 1 ? "" : "s");
  } else
    snprintf(o, cap, "LOOP 1/%u", (beat + len / 2) / len);
}

/* ---- the deck's screen, a function for each area of it, from the top down. pos: the frame that is heard. total: the
 * track's length, in frames ---- */
/* what lies under the rest. (The two waveforms, y 46 to 149 and 160 to 199, bring their own) */
static inline void mdj_ui_ground(mdj_fb_t *f) {
  const uint16_t bg = mdj_rgb565(6, 6, 10);
  mdj_fb_fill(f, 0, 0, f->w, 46, bg);
  mdj_fb_fill(f, 0, 150, f->w, 10, bg);
  mdj_fb_fill(f, 0, 200, f->w, f->h - 200, bg);
}

/* the cover, the title and the artist; and our number in Pro DJ Link, red while the mixer has us on air */
static inline void mdj_ui_track(mdj_fb_t *f, const mdj_ui_meta_t *meta, uint32_t t_ms) {
  uint16_t ph[MDJ_ART_DECK * MDJ_ART_DECK];
  const uint16_t *tile = meta->art;
  if (!meta->has_art) {
    mdj_art_placeholder(MDJ_ART_DECK, MDJ_ART_DECK, ph);
    tile = ph;
  }
  mdj_fb_blit565(f, 4, 3, MDJ_ART_DECK, MDJ_ART_DECK, tile);
  mdj_ui_marquee(f, &MDJ_F_MED, 50, 3, meta->title[0] ? meta->title : "(no track)", mdj_rgb565(255, 255, 255), 286,
                 t_ms);
  mdj_ui_marquee(f, &MDJ_F_SMALL, 50, 21, meta->artist, mdj_rgb565(160, 160, 180), 286, t_ms);
  if (meta->player_num > 0 && meta->player_num < 10) {
    char n[4];
    snprintf(n, sizeof n, "%d", meta->player_num);
    uint16_t c = meta->on_air ? mdj_rgb565(255, 60, 60) : mdj_rgb565(80, 200, 255);
    mdj_fb_fill(f, 342, 5, 22, 20, c);
    mdj_fb_print(f, &MDJ_F_MED, 342 + (22 - mdj_fb_textw(&MDJ_F_MED, n)) / 2, 6, n, mdj_rgb565(6, 6, 10), 0);
  }
}

/* the track's key, and with KEY SHIFT the one that sounds: "8A>10A", or "8A +2" where the key is not one we know */
static inline void mdj_ui_key_text(const mdj_deck_t *d, const mdj_ui_meta_t *meta, char *o, size_t cap) {
  const char *key = meta->key[0] ? meta->key : "--";
  snprintf(o, cap, "%s", key);
  if (d->key_shift && meta->key_index >= 0) {
    int ki = mdj_key_transpose(meta->key_index, d->key_shift);
    if (ki >= 0)
      snprintf(o, cap, "%s>%s", meta->key, meta->key_alnum ? MDJ_KEYS[ki].camelot : MDJ_KEYS[ki].classic);
  } else if (d->key_shift)
    snprintf(o, cap, "%s %+d", key, d->key_shift);
}

/* the BPM, and under it the key and the pitch: in SYNC those of the match, which stands still, and not of the deck,
 * which the sync corrects all the time */
static inline void mdj_ui_tempo(mdj_fb_t *f, const mdj_deck_t *d, const mdj_ui_meta_t *meta) {
  int32_t tempo = meta->tempo_q16 ? meta->tempo_q16 : d->clk.pitch_q16;
  /* (the library's; where that has none, the beats') */
  const uint32_t own = meta->bpm100 ? meta->bpm100 : d->grid.n ? d->grid.b[0].bpm100 : 0;
  uint32_t eff = meta->tempo_bpm100 ? meta->tempo_bpm100 : mdj_ui_bpm100(own, tempo);
  char s[48], percent[16], keys[24];
  mdj_text_bpm(s, sizeof s, own, eff);
  mdj_fb_print_r(f, &MDJ_F_BIG, 474, 0, s, d->master_tempo ? mdj_rgb565(255, 180, 0) : mdj_rgb565(255, 255, 255));
  mdj_ui_percent_text(tempo, percent, sizeof percent);
  mdj_ui_key_text(d, meta, keys, sizeof keys);
  snprintf(s, sizeof s, "BPM   %s   %s", keys, percent);
  mdj_fb_print_r(f, &MDJ_F_SMALL, 474, 33, s,
                 (d->key_shift || d->key_sync) ? mdj_rgb565(80, 200, 255)
                 : meta->sync                  ? mdj_rgb565(255, 180, 0)
                                               : mdj_rgb565(160, 160, 180));
}

/* the beats from the last one before the frame `from` to the frame `to`, `most` at most: where they are, and their
 * numbers in the bar. How many. (None on the file's first frame, which is no beat) */
static inline int mdj_ui_beats(const mdj_deck_t *d, int64_t from, int64_t to, uint32_t *at, uint8_t *number, int most) {
  if (!d->grid.n)
    return 0;
  if (from < 1)
    from = 1;
  const int64_t before = mdj_grid_prev_beat(&d->grid, (uint32_t)from, d->rate);
  uint32_t beat = before < 0 ? mdj_grid_next_beat(&d->grid, (uint32_t)from, d->rate) : (uint32_t)before;
  int n = 0;
  while (n < most && (int64_t)beat < to) {
    at[n] = beat;
    number[n++] = mdj_grid_beat_number(&d->grid, beat, d->rate);
    const uint32_t next = mdj_grid_next_beat(&d->grid, beat, d->rate);
    if (next <= beat)
      break;
    beat = next;
  }
  return n;
}

/* the waveform around the playhead, with its beats and its cue points. An active loop is an amber band over what it
 * plays, as on a CDJ (mdj_wave_draw_detail_loop). An empty strip says why, at its end, where no playhead comes:
 * rekordbox has not analysed the track, or only the waveform is missing. FINDINGS Addendum 104 §1, §9.3 */
static inline void mdj_ui_detail(mdj_fb_t *f, const mdj_deck_t *d, const mdj_wave_t *w, const mdj_ui_meta_t *meta,
                                 uint32_t pos, int zoom_ms, const mdj_marker_t *mk, int nmk) {
  static uint32_t beat_at[512];
  static uint8_t beat_number[512];
  /* (a second more on each side) */
  const int64_t half = mdj_wave_span_frames(w, 480, d->rate, zoom_ms) / 2 + d->rate;
  const int beats = mdj_ui_beats(d, (int64_t)pos - half, (int64_t)pos + half, beat_at, beat_number, 512);
  mdj_wave_draw_detail_loop(f, w, 0, 46, 480, 104, pos, d->rate, zoom_ms, beat_at, (uint32_t)beats, beat_number,
                            d->loop_active && d->loop_out != MDJ_NOCUE && d->loop_out > d->loop_in, d->loop_in,
                            d->loop_out);
  if (!w->det_n) {
    const char *why = meta->bpm100 || d->grid.n ? "NO WAVEFORM" : "NO REKORDBOX ANALYSIS";
    const int wide = mdj_fb_textw(&MDJ_F_SMALL, why);
    /* (the lines of the beats pass behind the words) */
    mdj_fb_fill(f, 472 - wide, 134, wide + 4, 12, mdj_rgb565(8, 8, 12));
    mdj_fb_print(f, &MDJ_F_SMALL, 474 - wide, 134, why, mdj_rgb565(120, 120, 140), 0);
  }
  mdj_wave_draw_markers_detail(f, w, 0, 46, 480, 104, pos, d->rate, zoom_ms, mk, nmk);
}

/* the bar between the two waveforms has the minutes, every fifth of them bright ... */
static inline void mdj_ui_minutes(mdj_fb_t *f, uint32_t rate, uint32_t total) {
  uint32_t step = rate * 60;
  for (uint32_t fr = 0; fr < total; fr += step) {
    int x = (int)((uint64_t)fr * 480 / total);
    mdj_fb_fill(f, x, 152, 1, 6, fr % (step * 5) ? mdj_rgb565(90, 90, 110) : mdj_rgb565(200, 200, 220));
  }
  mdj_fb_fill(f, 0, 155, 480, 1, mdj_rgb565(50, 50, 60));
}

/* the frame at which the phrase i begins: at its beat of the grid, or at the track's end */
static inline uint32_t mdj_ui_phrase_at(const mdj_deck_t *d, const mdj_ui_meta_t *meta, int i, uint32_t total) {
  if (i >= meta->nphr)
    return total;
  const uint32_t beat = meta->phr[i].beat > 0 ? meta->phr[i].beat - 1 : 0;
  return beat < d->grid.n ? d->grid.b[beat].frame : total;
}

/* ... or the phrases (PSSI) in their colours. The one that plays stands by its name on the detail's left */
static inline void mdj_ui_phrases(mdj_fb_t *f, const mdj_deck_t *d, const mdj_ui_meta_t *meta, uint32_t pos,
                                  uint32_t total) {
  const char *cur = 0;
  uint16_t curc = 0;
  for (int i = 0; i < meta->nphr; i++) {
    const uint32_t f0 = mdj_ui_phrase_at(d, meta, i, total), f1 = mdj_ui_phrase_at(d, meta, i + 1, total);
    int x0 = (int)((uint64_t)f0 * 480 / total), x1 = (int)((uint64_t)f1 * 480 / total);
    if (x1 <= x0)
      x1 = x0 + 1;
    uint16_t c = mdj_phrase_colour(meta->mood, meta->phr[i].kind);
    mdj_fb_fill(f, x0, 152, x1 - x0 - 1, 6, c);
    if (pos >= f0 && pos < f1) {
      cur = mdj_phrase_name(meta->mood, meta->phr[i].kind);
      curc = c;
    }
  }
  if (cur) {
    mdj_fb_fill(f, 0, 46, 56, 12, mdj_rgb565(0, 0, 0));
    mdj_fb_print(f, &MDJ_F_SMALL, 3, 47, cur, curc, 0);
  }
}

/* that bar: the minutes where WAVEFORM DIVISIONS says so, and for a track without a waveform */
static inline void mdj_ui_bar(mdj_fb_t *f, const mdj_deck_t *d, const mdj_wave_t *w, const mdj_ui_meta_t *meta,
                              uint32_t pos, uint32_t total) {
  if ((meta->time_scale || !w->have_ov) && total)
    mdj_ui_minutes(f, d->rate, total);
  else if (meta->nphr > 0 && d->grid.n && total)
    mdj_ui_phrases(f, d, meta, pos, total);
}

static inline void mdj_ui_zoom(mdj_fb_t *f, int zoom_ms) {
  char zl[24];
  snprintf(zl, 24, "ZOOM %gs", zoom_ms / 1000.0);
  mdj_fb_print_r(f, &MDJ_F_SMALL, 474, 48, zl, mdj_rgb565(120, 120, 140));
}

/* the time that has passed, or what is left. As on a CDJ it flashes red, twice a second, while a deck that plays has
 * less than 30 s to go */
static inline void mdj_ui_time(mdj_fb_t *f, const mdj_deck_t *d, uint32_t pos, uint32_t total, int elapsed,
                               uint32_t t_ms) {
  uint32_t fr = elapsed ? pos : (total > pos ? total - pos : 0);
  uint32_t ms = (uint32_t)((uint64_t)fr * 1000 / d->rate);
  char s[32];
  snprintf(s, 32, "%s%02u:%02u.%03u", elapsed ? "" : "-", ms / 60000, (ms / 1000) % 60, ms % 1000);
  int alert = total > pos && total - pos < 30 * d->rate && d->clk.playing;
  uint16_t tc =
      alert ? (((t_ms / 250) & 1) ? mdj_rgb565(255, 60, 60) : mdj_rgb565(120, 20, 20)) : mdj_rgb565(255, 255, 255);
  mdj_fb_print(f, &MDJ_F_SMALL, 6, 222, elapsed ? "ELAPSED" : "REMAIN",
               alert ? mdj_rgb565(255, 60, 60) : mdj_rgb565(120, 120, 140), 0);
  mdj_fb_print(f, &MDJ_F_BIG, 6, 236, s, tc, 0);
}

/* the bars and beats to the next memory cue ahead, as a CDJ-3000 counts them down: amber in the last bar */
static inline void mdj_ui_countdown(mdj_fb_t *f, const mdj_deck_t *d) {
  uint32_t bars = 0, beats = 0;
  if (!d->grid.n || !mdj_mem_countdown((mdj_deck_t *)d, &bars, &beats))
    return;
  char s[24];
  if (bars > 99)
    snprintf(s, sizeof s, "NEXT CUE  99+");
  else
    snprintf(s, sizeof s, "NEXT CUE  %u.%u", bars, beats);
  mdj_fb_print(f, &MDJ_F_SMALL, 100, 222, s, bars == 0 ? mdj_rgb565(255, 180, 0) : mdj_rgb565(120, 120, 140), 0);
}

/* MASTER, or SYNC: that blinks while the deck is on its way, and where the master's tempo is out of its range. On a
 * track without beats there is nothing to line up: grey, and steady */
static inline void mdj_ui_sync(mdj_fb_t *f, const mdj_ui_meta_t *meta, uint32_t t_ms) {
  if (meta->master)
    mdj_fb_print(f, &MDJ_F_SMALL, 436, 206, "MASTER", mdj_rgb565(255, 180, 0), 0);
  else if (meta->sync && meta->sync_no_beats)
    mdj_fb_print(f, &MDJ_F_SMALL, 448, 206, "SYNC", mdj_rgb565(120, 120, 140), 0);
  else if (meta->sync && meta->bpm_sync && !meta->sync_range)
    mdj_fb_print(f, &MDJ_F_SMALL, 428, 206, "BPM SYNC", mdj_rgb565(255, 180, 0), 0);
  else if (meta->sync)
    mdj_fb_print(f, &MDJ_F_SMALL, 448, 206, "SYNC",
                 (meta->sync_locked && !meta->sync_range) || ((t_ms / 250) & 1)
                     ? (meta->sync_range ? mdj_rgb565(255, 80, 80) : mdj_rgb565(255, 180, 0))
                     : mdj_rgb565(90, 70, 20),
                 0);
}

/* the other player on the LINK port: the track comes from its stick, or it is there */
static inline void mdj_ui_link(mdj_fb_t *f, const mdj_ui_meta_t *meta) {
  char pl[24];
  if (meta->track_remote)
    snprintf(pl, sizeof pl, "FROM %s", meta->peer[0] ? meta->peer : "LINK");
  else if (meta->peer_seen && !meta->master && !meta->sync)
    snprintf(pl, sizeof pl, "LINK %s", meta->peer);
  else
    return;
  mdj_fb_print(f, &MDJ_F_SMALL, 100, 206, pl, mdj_rgb565(80, 200, 255), 140);
}

/* two lines of words: what the deck does, and what is switched on */
static inline void mdj_ui_words(mdj_fb_t *f, const mdj_deck_t *d, const mdj_ui_meta_t *meta, uint32_t t_ms) {
  if (mdj_deck_at_end(d)) /* (blinking, so that nobody takes it for a pause that PLAY would end) */
    mdj_fb_print(f, &MDJ_F_SMALL, 250, 206, "END",
                 ((t_ms / 250) & 1) ? mdj_rgb565(90, 45, 30) : mdj_rgb565(255, 120, 80), 0);
  else
    mdj_fb_print(f, &MDJ_F_SMALL, 250, 206, mdj_deck_goes(d) ? "PLAY" : "PAUSE",
                 mdj_deck_goes(d) ? mdj_rgb565(80, 255, 120) : mdj_rgb565(255, 120, 80), 0);
  if (d->master_tempo && !d->key_sync)
    mdj_fb_print(f, &MDJ_F_SMALL, 300, 206, "MASTER TEMPO", mdj_rgb565(255, 180, 0), 0);
  if (d->slip)
    mdj_fb_print(f, &MDJ_F_SMALL, 400, 206, "SLIP",
                 mdj_slip_away(d) ? mdj_rgb565(255, 80, 80) : mdj_rgb565(255, 180, 0), 0);
  mdj_ui_sync(f, meta, t_ms);
  if (d->key_sync)
    mdj_fb_print(f, &MDJ_F_SMALL, 300, 206, d->master_tempo ? "MT  KEY SYNC" : "KEY SYNC", mdj_rgb565(80, 200, 255), 0);
  mdj_ui_link(f, meta);
  char lt[32];
  mdj_ui_loop_text(d, lt, sizeof lt);
  mdj_fb_print(f, &MDJ_F_SMALL, 250, 220, lt, d->loop_active ? mdj_rgb565(255, 140, 0) : mdj_rgb565(120, 120, 140), 0);
  if (d->quantize)
    mdj_fb_print(f, &MDJ_F_SMALL, 380, 220, "QUANTIZE", mdj_rgb565(80, 200, 255), 0);
  if (meta->no_usb)
    mdj_fb_print(f, &MDJ_F_SMALL, 440, 220, "NO USB",
                 ((t_ms / 500) & 1) ? mdj_rgb565(255, 70, 70) : mdj_rgb565(150, 40, 40), 0);
}

/* a message, over what stands there */
static inline void mdj_ui_toast(mdj_fb_t *f, const mdj_ui_meta_t *meta, uint32_t t_ms) {
  if (!meta->toast || !meta->toast[0] || t_ms >= meta->toast_until_ms)
    return;
  mdj_fb_fill(f, 0, 206, 244, 12, mdj_rgb565(0, 0, 0));
  mdj_fb_print(f, &MDJ_F_SMALL, 6, 207, meta->toast, mdj_rgb565(255, 220, 80), 238);
}

/* a hot cue's pad, `wide` pixels at x: its letter on its colour, with two bars for a hot loop. An empty one is dark,
 * and one that no button drives now is dim (live: one does) */
static inline void mdj_ui_pad(mdj_fb_t *f, const mdj_deck_t *d, int i, int x, int wide, int live) {
  const char l[2] = {(char)('A' + i), 0};
  if (d->hot[i] == MDJ_NOCUE) {
    mdj_fb_fill(f, x, 238, wide, 18, live ? mdj_rgb565(30, 30, 40) : mdj_rgb565(16, 16, 22));
    mdj_fb_print(f, &MDJ_F_SMALL, x + wide / 2 - 3, 241, l, live ? mdj_rgb565(90, 90, 110) : mdj_rgb565(50, 50, 62), 0);
    return;
  }
  uint8_t r = 0x1a, g = 0xff, b = 0x00;
  if (d->hot_has_rgb[i]) {
    r = d->hot_rgb[i][0];
    g = d->hot_rgb[i][1];
    b = d->hot_rgb[i][2];
  }
  if (!live) {
    r = (uint8_t)(r / 3);
    g = (uint8_t)(g / 3);
    b = (uint8_t)(b / 3);
  }
  const uint16_t ink = live ? mdj_rgb565(0, 0, 0) : mdj_rgb565(150, 150, 160);
  mdj_fb_fill(f, x, 238, wide, 18, mdj_rgb565(r, g, b));
  mdj_fb_print(f, &MDJ_F_SMALL, x + 4, 241, l, ink, 0);
  if (d->hot_out[i] != MDJ_NOCUE) {
    mdj_fb_fill(f, x + wide - 10, 242, 2, 10, ink);
    mdj_fb_fill(f, x + wide - 6, 242, 2, 10, ink);
  }
}

/* the row of hot cues: a pad for each button of the unit, four wide ones or eight. With banks (0: A to D, 1: E to H)
 * all eight, and a line under the four that the buttons drive */
static inline void mdj_ui_pads(mdj_fb_t *f, const mdj_deck_t *d, int pads, int bank) {
  if (pads < 1)
    pads = 1;
  if (pads > 8)
    pads = 8;
  const int row = bank >= 0 ? 8 : pads, wide = row <= 4 ? 52 : 24, step = row <= 4 ? 56 : 28;
  const int live0 = bank >= 0 ? bank * pads : 0;
  int live1 = bank >= 0 ? bank * pads + pads : row;
  if (live1 > 8)
    live1 = 8;
  for (int i = 0; i < row; i++)
    mdj_ui_pad(f, d, i, 250 + i * step, wide, i >= live0 && i < live1);
  if (bank >= 0) {
    int x0 = 250 + live0 * step, x1 = 250 + (live1 - 1) * step + wide;
    mdj_fb_fill(f, x0, 257, x1 - x0, 2, mdj_rgb565(255, 255, 255));
  }
}

/* four lamps: which beat of the bar it is */
static inline void mdj_ui_lamps(mdj_fb_t *f, const mdj_deck_t *d, uint32_t pos) {
  uint16_t bpm = 0;
  uint8_t beat = 0;
  if (d->grid.n)
    mdj_grid_phase_q16(&d->grid, pos, &bpm, &beat, d->rate);
  /* (before the grid's first beat the lamp in front of that one's, standing still, as on a CDJ) */
  if (beat && pos < d->grid.b[0].frame)
    beat = (uint8_t)((beat + 2) % 4 + 1);
  for (int i = 0; i < 4; i++)
    mdj_fb_fill(f, 250 + i * 13, 260, 11, 6, (beat == i + 1) ? mdj_rgb565(255, 80, 80) : mdj_rgb565(50, 50, 60));
}

/* the small waveform: the whole track with its cues, and where the deck is in it. In a slip also where the track is
 * that runs on behind the music; and dark, as played, is all up to the further of the two, as in a CDJ's bar */
static inline void mdj_ui_overview(mdj_fb_t *f, const mdj_deck_t *d, const mdj_wave_t *w, uint32_t pos, uint32_t total,
                                   const mdj_marker_t *mk, int nmk) {
  const uint32_t line = d->slipping ? mdj_frame_at(mdj_slip_line(d)) : pos;
  mdj_wave_draw_overview(f, w, 0, 160, 480, 40, line > pos ? line : pos, total, d->cue,
                         d->loop_active ? d->loop_in : MDJ_NOCUE, d->loop_active ? d->loop_out : MDJ_NOCUE);
  mdj_wave_draw_markers_overview(f, 0, 160, 480, 40, total, mk, nmk);
  if (d->slip)
    mdj_wave_draw_slip(f, 0, 160, 480, 40, pos, line, total);
}

/* the whole of it. `elapsed`: the time that has passed, or what is left. `pads`: hot cue buttons on this unit (every
 * MDJ has 4; 8 = a full A-H row). `bank` < 0: no banks, the row shows `pads` cues (A-D on a 4-button unit, E-H exist
 * only as markers). `bank` 0/1: all eight cues are drawn, the four that the buttons drive (A-D or E-H) at full colour
 * with a bright underline, the other four dimmed */
static inline void mdj_ui_deck_pads(mdj_fb_t *f, const mdj_deck_t *d, const mdj_wave_t *w, const mdj_ui_meta_t *meta,
                                    int zoom_ms, int elapsed, uint32_t total_frames, uint32_t t_ms, int pads,
                                    int bank) {
  /* the frame heard, not the clock's, which runs ahead in steps with the keylock (FINDINGS Addendum 77 §9) */
  uint32_t pos = mdj_deck_shown_pos(d);
  mdj_marker_t mk[MDJ_CUES_MAX];
  int nmk;
  mdj_ui_markers(d, mk, &nmk);
  mdj_ui_ground(f);
  mdj_ui_track(f, meta, t_ms);
  mdj_ui_tempo(f, d, meta);
  mdj_ui_detail(f, d, w, meta, pos, zoom_ms, mk, nmk);
  MDJ_UI_MARK(0);
  mdj_ui_bar(f, d, w, meta, pos, total_frames);
  mdj_ui_zoom(f, zoom_ms);
  mdj_ui_overview(f, d, w, pos, total_frames, mk, nmk);
  MDJ_UI_MARK(1);
  mdj_ui_time(f, d, pos, total_frames, elapsed, t_ms);
  mdj_ui_countdown(f, d);
  mdj_ui_words(f, d, meta, t_ms);
  mdj_ui_toast(f, meta, t_ms);
  mdj_ui_pads(f, d, pads, bank);
  mdj_ui_lamps(f, d, pos);
}
#endif
