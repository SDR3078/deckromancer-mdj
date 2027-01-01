/* mdj_settings.h — the player's settings: which there are, and their file on the stick, read and written.
 *
 * A new one is a field of mdj_settings_t and a row of MDJ_SETTINGS: the values at the start, the reading and the
 * writing go by that table (../common/mdj_keyval.h). Only cue_write is judged by itself: what is unclear turns it off.
 *
 * The file is MDJ/mdj_settings.txt, like My Settings on a CDJ's stick. The app sets its path when the stick is mounted.
 * Before that there is no path, and nothing is read or written: the player keeps off the NAND, the stock app's settings
 * UBIFS on mtd1 included (SAFETY C1). --settings FILE names another one (the sim). It is written as a temp file that
 * then takes the old one's place (mdj_fsync.h), 2 s after a change: a job does that, on a copy of the settings
 * (app_save.h). The main loop reads the file, when no such job runs. */
#ifndef MDJ_SETTINGS_H
#define MDJ_SETTINGS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <stddef.h>
#include "../common/mdj_fsync.h"
#include "../common/mdj_keyval.h"

typedef struct {
  int zoom_i, elapsed, range_i, quantize, master_tempo, vinyl, trim_mode, autoloop_beats_i;
  int browse_sort;
  /* write hot/memory cues back to the stick's ANLZ files (cue_write=0 disables; so does MDJ_READONLY in the stick
   * root) */
  int cue_write;
  int interp;    /* resampler: 1 = 16-tap windowed sinc (default), 0 = 4-tap Catmull-Rom */
  int wave_mode; /* waveform: 0 = RGB (PWV5), 1 = 3-band (PWV7 from the .2EX, when present), 2 = blue (classic) */
  /* the rest mirrors rekordbox's My Settings (mdj_mysetting.h); rb_settings=1 takes PIONEER/MYSETTING*.DAT from the
   * stick over these when it holds other ones than were taken last (rb_taken; app_rb_settings) */
  int auto_cue, auto_cue_level; /* auto cue on load: level 0:-36 .. 7:-78 dB, 8: first memory cue */
  int quantize_beat;            /* quantize resolution: 0 = 1 beat, 1 = 1/2, 2 = 1/4, 3 = 1/8 */
  int hotcue_color;             /* 1: pads/markers in rekordbox's colours, 0: green (loops amber) */
  /* kept and written back, but without effect: rekordbox's hot cues are always loaded (FINDINGS Addendum 31) */
  int hotcue_autoload;
  int beatjump;      /* BEAT JUMP size index: 0: 1/2, 1: 1, 2: 2, 3: 4, 4: 8, 5: 16, 6: 32, 7: 64 beats */
  int wave_pos;      /* detail playhead: 0 centre, 1 left */
  int key_alnum;     /* key display: 0 classic (Fm), 1 alphanumeric (4A) */
  int wave_phrase;   /* bar under the detail view: 1 phrases, 0 time scale */
  int overview_half; /* overview: 0 full (mirrored), 1 half */
  int play_mode;     /* 0 continue (the next track in the list plays at the end), 1 single (stop at the end) */
  int load_lock;     /* EJECT/LOAD LOCK: 1 = a track cannot be loaded while the deck plays */
  /* VINYL SPEED ADJUST times (0 = instant): brake on pause / platter touch, start on play / release */
  int brake_ms, start_ms;
  /* which events the times apply to: 0 touch+release, 1 touch, 2 release (rekordbox's VINYL SPEED ADJUST) */
  int vsa_mode;
  int rb_settings;
  /* the My Settings these settings know: their checksum (mdj_myset_t.sum), 0 where they know of none. The file's last
   * line, so that a file cut short claims nothing */
  int rb_taken;
  /* 1: a bare SHIFT tap flips the four HOT CUE buttons between cues A-D and E-H; 0: four cues, and SHIFT does nothing
   * on its own */
  int hotcue_bank;
  /* the sound's output: read when the PCM is opened, at the player's start or when the self-tuning opens it again */
  int audio_period;  /* ALSA period in frames (64..2048): the render granule and the slack unit */
  int audio_periods; /* periods in the buffer (2..16): latency = periods x period / 44.1 kHz */
  /* 1: an xrun while the outputs are live steps audio_periods up by one (saved to this file), at most once per 10 s */
  int audio_tune;
  /* 1: on an absolute jump (hot cue, cue, memory call, reloop, beat jump, search) the queued audio beyond the margin is
   * rewound and re-rendered: the jump is heard after the margin, not after the whole buffer */
  int audio_rewind;
  /* the scratch's model and its two figures (mdj_deck_jog.h) */
  int scratch_model;   /* 1: position tracking (default), 0: the velocity model */
  int scratch_window;  /* position tracking: the velocity is averaged over about this many encoder ticks (4..64; 16) */
  int scratch_corr_ms; /* position tracking: time constant of the pull onto the position estimate (5..200 ms; 20) */
  /* LINK: 1 = serve this stick read-only to the other player on the LINK port (and browse its stick); 0 = beat sync
   * only */
  int link_share;
  /* Pro DJ Link: 1 = join the network as a player (a number, status, beats, BEAT SYNC / MASTER with CDJs, mixers and
   * other MDJs); 0 = stay off it (no number, no SYNC; the LINK browse between MDJs still works) */
  int prolink;
  int player_number; /* the Pro DJ Link player number to claim: 1..4, or 0 = the lowest free one (a CDJ's "AUTO") */
  /* what the DAC adds after the ALSA buffer, in us (-20000..20000; 0): BEAT SYNC places what is heard that much later
   * (mdj_outclock.h; BRINGUP §6b measures it against a CDJ: positive when the MDJ is heard after the CDJ in a sync) */
  int sync_trim_us;
  char path[256];
  int dirty;
  int64_t dirty_since_us;
  /* the file is not one the player can read (not plain text, too long, a read error): cue write-back is off, and the
   * file is never overwritten */
  int unreadable;
} mdj_settings_t;

/* the settings, in the order in which the file has them: the name there, the field, what a number may be (its rule, in
 * mdj_keyval.h), the value where the file says none, and the least and the most of the rules that have them.
 * (cue_write and rb_taken go by no rule: mdj_settings_load judges them by themselves) */
#define PLACE(field) (uint8_t)(offsetof(mdj_settings_t, field) / sizeof(int))
static const mdj_kv_row_t MDJ_SETTINGS[] = {
    {"zoom", PLACE(zoom_i), MDJ_KV_ANY, 1, 0, 0},
    {"elapsed", PLACE(elapsed), MDJ_KV_ON_OFF, 1, 0, 0},
    {"range", PLACE(range_i), MDJ_KV_ANY, 1, 0, 0},
    {"quantize", PLACE(quantize), MDJ_KV_ON_OFF, 1, 0, 0},
    {"master_tempo", PLACE(master_tempo), MDJ_KV_ON_OFF, 0, 0, 0},
    {"vinyl", PLACE(vinyl), MDJ_KV_ON_OFF, 1, 0, 0},
    {"mp3_trim", PLACE(trim_mode), MDJ_KV_ANY, 0, 0, 0},
    {"autoloop", PLACE(autoloop_beats_i), MDJ_KV_ANY, 4, 0, 0},
    {"browse_sort", PLACE(browse_sort), MDJ_KV_ANY, 0, 0, 0},
    {"cue_write", PLACE(cue_write), MDJ_KV_ON_OFF, 1, 0, 0},
    {"interp", PLACE(interp), MDJ_KV_ON_OFF, 1, 0, 0},
    {"wave", PLACE(wave_mode), MDJ_KV_OR_USUAL, 0, 0, 2},
    {"auto_cue", PLACE(auto_cue), MDJ_KV_ON_OFF, 1, 0, 0},
    {"auto_cue_level", PLACE(auto_cue_level), MDJ_KV_OR_USUAL, 7, 0, 8},
    {"quantize_beat", PLACE(quantize_beat), MDJ_KV_LOW_BITS, 0, 0, 3},
    {"hotcue_color", PLACE(hotcue_color), MDJ_KV_ON_OFF, 1, 0, 0},
    {"hotcue_autoload", PLACE(hotcue_autoload), MDJ_KV_OR_USUAL, 1, 0, 2},
    {"beatjump", PLACE(beatjump), MDJ_KV_LOW_BITS, 3, 0, 7},
    {"wave_pos", PLACE(wave_pos), MDJ_KV_ON_OFF, 0, 0, 0},
    {"key_alnum", PLACE(key_alnum), MDJ_KV_ON_OFF, 0, 0, 0},
    {"wave_phrase", PLACE(wave_phrase), MDJ_KV_ON_OFF, 1, 0, 0},
    {"overview_half", PLACE(overview_half), MDJ_KV_ON_OFF, 0, 0, 0},
    {"play_mode", PLACE(play_mode), MDJ_KV_ON_OFF, 0, 0, 0},
    {"rb_settings", PLACE(rb_settings), MDJ_KV_ON_OFF, 1, 0, 0},
    {"load_lock", PLACE(load_lock), MDJ_KV_ON_OFF, 0, 0, 0},
    {"brake_ms", PLACE(brake_ms), MDJ_KV_OR_USUAL, 0, 0, 5000},
    {"start_ms", PLACE(start_ms), MDJ_KV_OR_USUAL, 0, 0, 5000},
    {"vsa_mode", PLACE(vsa_mode), MDJ_KV_OR_USUAL, 0, 0, 2},
    {"hotcue_bank", PLACE(hotcue_bank), MDJ_KV_ON_OFF, 1, 0, 0},
    {"audio_period", PLACE(audio_period), MDJ_KV_NEAREST, 256, 64, 2048},
    {"audio_periods", PLACE(audio_periods), MDJ_KV_NEAREST, 4, 2, 16},
    {"audio_tune", PLACE(audio_tune), MDJ_KV_ON_OFF, 1, 0, 0},
    {"audio_rewind", PLACE(audio_rewind), MDJ_KV_ON_OFF, 0, 0, 0},
    {"scratch_model", PLACE(scratch_model), MDJ_KV_ON_OFF, 1, 0, 0},
    {"scratch_window", PLACE(scratch_window), MDJ_KV_NEAREST, 16, 4, 64},
    {"scratch_corr_ms", PLACE(scratch_corr_ms), MDJ_KV_NEAREST, 20, 5, 200},
    {"link_share", PLACE(link_share), MDJ_KV_ON_OFF, 1, 0, 0},
    {"prolink", PLACE(prolink), MDJ_KV_ON_OFF, 1, 0, 0},
    {"player_number", PLACE(player_number), MDJ_KV_OR_USUAL, 0, 0, 4},
    {"sync_trim_us", PLACE(sync_trim_us), MDJ_KV_NEAREST, 0, -20000, 20000},
    {"rb_taken", PLACE(rb_taken), MDJ_KV_ANY, 0, 0, 0},
};
#undef PLACE
#define MDJ_SETTINGS_N ((int)(sizeof MDJ_SETTINGS / sizeof *MDJ_SETTINGS))
_Static_assert(offsetof(mdj_settings_t, path) / sizeof(int) < 256, "a field's place fits its row");

static inline void mdj_settings_defaults(mdj_settings_t *s) {
  /* (and no path until a stick sets one: never a NAND path) */
  memset(s, 0, sizeof *s);
  mdj_kv_set_usual(MDJ_SETTINGS, MDJ_SETTINGS_N, s);
}

/* one setting that comes from somewhere else than the file (the command line): the same limits hold */
static inline void mdj_settings_put(mdj_settings_t *s, const char *name, int v) {
  mdj_kv_put(MDJ_SETTINGS, MDJ_SETTINGS_N, s, name, v);
}

/* the letters of cue_write (mdj_kv_next) */
#define MDJ_CUE_WRITE_WORD 0x6375657772697465ull

/* what is unclear in a line that names cue_write, in words that go behind its number, or 0: it is one clean
 * "cue_write=0" or "cue_write=1", with nothing but blanks or a comment behind the value. Anything else turns write-back
 * off, which is the safe side:
 *   - a value that is neither: "cue_write=2", "cue_write: 0", "cue_write 0"
 *   - a line that is too long, whatever its value and wherever the name stands: it was cut, and may have lost the rest
 *   - a name that stands there in another way: "cue-write=0", "zoom=1 cue_write=0", "cue_write=1 cue_write=0", one
 *     behind a no-break space or a NUL
 * is_key: cue_write is the line's key; good: with a 0 or a 1; rest: what stands behind that */
static inline const char *mdj_cue_write_unclear(const mdj_kv_line_t *l, int is_key, int good, const char *rest) {
  if (l->cut)
    return " names cue_write but is longer than 95 characters";
  if (is_key && !good)
    return ": cue_write is not 0 or 1";
  while (*rest == ' ' || *rest == '\t')
    rest++;
  if (!is_key || l->named != 1 || (*rest && *rest != '#'))
    return " names cue_write but is not a clean cue_write=0 or 1 line";
  return 0;
}

/* a line with nothing in it, or only a comment */
static inline int mdj_settings_blank(const char *q) {
  while (*q == ' ' || *q == '\t' || (unsigned char)*q == 0xef || (unsigned char)*q == 0xbb || (unsigned char)*q == 0xbf)
    q++;
  return !*q || *q == '#';
}

/* the file read into *s: how many settings it says, or -1 where there is none to read. (path: 0, the one that *s has.)
 * What it does not say stays as it is */
static inline int mdj_settings_load(mdj_settings_t *s, const char *path) {
  if (path)
    snprintf(s->path, sizeof s->path, "%s", path);
  s->unreadable = 0;
  if (!s->path[0])
    return -1;
  FILE *f = fopen(s->path, "r");
  if (!f) {
    /* the file is there but will not open (EIO: a bad sector in MDJ/; EACCES; EMFILE). That is taken like one that
     * cannot be read to its end: write-back off. ENOENT and ENOTDIR are no file at all: the defaults stand, write-back
     * is on, and a first save makes it */
    if (errno != ENOENT && errno != ENOTDIR) {
      s->unreadable = 1;
      s->cue_write = 0;
      fprintf(stderr, "settings: %s cannot be opened: cue write-back is off, and the file is not overwritten\n",
              s->path);
    }
    return -1;
  }
  /* not text the player reads: fail safe, as with a value it cannot read. Taken for an empty file it would leave
   * write-back on, and the next save would write cue_write=1 over what stood there */
  const char *refused = mdj_kv_refused(f);
  if (refused) {
    fprintf(stderr, "settings: %s %s; nothing in it is read, cue write-back is off, and the file is not overwritten\n",
            s->path, refused);
    s->unreadable = 1;
    s->cue_write = 0;
    fclose(f);
    return 0;
  }
  int taken = 0; /* rb_taken, by this file */
  /* cw: what this file's own lines say of cue_write: -1 none names it, 1 a clean cue_write=1, 0 off. said, cuts, cws:
   * the lines logged of each kind, at most 10 a file. That bounds the log only: each such line still turns it off */
  int n = 0, said = 0, cuts = 0, cw = -1, cws = 0;
  mdj_kv_line_t l = {.number = 0};
  while (mdj_kv_next(f, MDJ_CUE_WRITE_WORD, &l)) {
    if (l.cut && cuts++ < 10)
      fprintf(stderr, "settings: %s line %d is longer than %d characters: the rest of it is ignored\n", s->path,
              l.number, (int)sizeof l.text - 1);
    char k[32] = "";
    int v = 0;
    const char *rest = l.text;
    int r = mdj_kv_parse(l.text, k, sizeof k, &v, &rest), is_cw = !strcmp(k, "cue_write");
    /* cue_write=2: neither 0 nor 1 */
    if (r == 1 && is_cw && v != 0 && v != 1)
      r = 2;
    if (l.named) {
      const char *why = mdj_cue_write_unclear(&l, is_cw, r == 1, rest);
      if (why && cws++ < 10)
        fprintf(stderr, "settings: %s line %d%s: cue write-back off\n", s->path, l.number, why);
      /* (a 0 stays, whatever stands below it) */
      cw = !why && v && cw != 0;
    }
    if (r != 1) {
      if (!is_cw && !mdj_settings_blank(l.text) && said++ < 10)
        fprintf(stderr, "settings: %s line %d ignored\n", s->path, l.number);
    } else if (is_cw) {
      n++; /* (judged above, and set after the loop) */
    } else if (!strcmp(k, "rb_taken")) {
      taken = v; /* (no setting: not counted as one) */
    } else if (mdj_kv_put(MDJ_SETTINGS, MDJ_SETTINGS_N, s, k, v)) {
      n++;
    } else if (said++ < 10)
      fprintf(stderr, "settings: %s line %d ignored (no such key)\n", s->path, l.number);
  }
  /* (these settings are the file's now, and it says which My Settings they know, or none. A file with no setting in it
   * changes none) */
  if (n)
    s->rb_taken = taken;
  /* this file's own lines decide, at each load. A 0 turns write-back off, and so does a bad value, a line that is too
   * long, or one that names cue_write in another way: a cue_write=1 further down does not undo that. Else a clean 1
   * turns it on. Where no line names it, the field stays as it was: the default, or what the last stick said. So one
   * stick's 0 does not hold for the next stick that says 1. A file that cannot be read turns it off in any case */
  if (cw >= 0)
    s->cue_write = cw;
  if (ferror(f)) {
    s->unreadable = 1;
    s->cue_write = 0;
    fprintf(stderr,
            "settings: %s could not be read to its end: cue write-back is off, and the file is not overwritten\n",
            s->path);
  }
  fclose(f);
  return n;
}

static inline int mdj_settings_save(mdj_settings_t *s) {
  /* no stick has set a path yet: nothing is written */
  if (!s->path[0])
    return -1;
  if (s->unreadable) {
    fprintf(stderr, "settings: %s not overwritten: it is not text the player reads\n", s->path);
    return -1;
  }
  char tmp[300];
  snprintf(tmp, sizeof tmp, "%s.tmp", s->path);
  FILE *f = mdj_tmp_open(tmp, "w");
  if (!f)
    return -1;
  fputs("# MDJ player settings\n", f);
  mdj_kv_write(MDJ_SETTINGS, MDJ_SETTINGS_N, s, f);
  int bad = mdj_fsync_stream(f) != 0;
  if (fclose(f) != 0)
    bad = 1;
  if (bad) {
    mdj_remove_synced(tmp);
    return -1;
  }
  /* onto the stick in an order that a pull cannot break (mdj_fsync.h) */
  int r = mdj_replace(tmp, s->path);
  if (r < 0)
    return -1;
  /* replaced, but not known to be on the stick: an fsync failed, and the stick may hold either file. The change stays
   * pending, and the caller counts a failed try. Marked as saved, it could be lost unseen */
  if (r > 0)
    return 1;
  s->dirty = 0;
  return 0;
}

/* a setting was changed. The file is written 2 s after the first change that is not saved yet (app_settings_flush) */
__attribute__((noinline, unused)) static void mdj_settings_touch(mdj_settings_t *s, int64_t now_us) {
  if (!s->dirty)
    s->dirty_since_us = now_us;
  s->dirty = 1;
}
#endif
