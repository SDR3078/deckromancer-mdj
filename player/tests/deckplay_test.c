/* deckplay_test.c — the deck's random play: its keys, the hand on the platter, BEAT SYNC, a pulled stick and what the
 * main loop does to it, in any order and at any moment. On tracks of every kind: of some seconds or a few frames, with
 * a beat grid, without one or with a damaged one, from memory or through a window that a decoder fills.
 *
 * After every action and every block of sound two things are asked:
 *   the rules    does the deck keep them (tests/deck_rules.h)?
 *   the record   a number for all that the deck knows, answers and gives out (tests/deck_fields.h). This test only says
 *                it: it must be the same on every kind of machine. tests/deck_beside.py lets two versions of the deck
 *                play the same and lays their records side by side, for a change of the code that is to change nothing
 *
 *   deckplay_test [FIRST PLAYS]           so many plays from this one on: a line a check, and the record's number
 *   deckplay_test --record FIRST PLAYS    a line for each action, with the numbers up to there
 *   deckplay_test --blocks FIRST PLAYS    the same, but asked after each block of sound alone
 *   deckplay_test --look PLAY ACTION      one play in words up to this action, then all that the deck knows
 * (What a key leaves for the next block to take away, --blocks does not see. --look tells the last action block by
 * block.)
 *
 * A play is one track and ACTIONS actions, and all that happens in it comes out of its number. What the player does
 * around the deck is done here as dj/app_keys.h, dj/app_beatsync.h, dj/app_syncstep.h and dj/app_walk.h have it, with a
 * master's beat wherever the dice say. FINDINGS Addendum 108 §8 */
#include "dj/mdj_deck.h"
#include "deck_fields.h"
#include "deck_rules.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

enum { ACTIONS = 150 };

/* what a play is about: everything; the jumps that wait for the beat, and loops; or how the deck stops and starts */
enum mood_e { EVERYTHING, ON_THE_BEAT, STOPS, MOODS };

static enum mood_e mood;

/* ---------- the dice ---------- */
static uint64_t dice;

/* (once in an expression, or it is the compiler that says which throw comes first) */
static uint32_t roll(uint32_t sides) {
  dice ^= dice >> 12;
  dice ^= dice << 25;
  dice ^= dice >> 27;
  return (uint32_t)(((dice * 0x2545f4914f6cdd1du >> 32) * sides) >> 32);
}

static int one_in(uint32_t n) {
  return !roll(n);
}

static int32_t between(int32_t from, int32_t to) {
  return from + (int32_t)roll((uint32_t)(to - from) + 1);
}

/* ---------- what is noted ---------- */
static struct {
  uint64_t fields, answers, sound, window; /* the numbers of this play */
  uint32_t play, action;
  uint64_t frames;          /* of output, in this play */
  uint64_t actions, blocks; /* in all plays */
  int broken;               /* so many times a rule was broken */
  uint64_t all;             /* the number of all plays */
} noted;

static char said[ACTIONS + 1][64]; /* what each action was */
static int64_t looks_at = -1;      /* this action is shown block by block */

static void say(const char *how, ...) {
  va_list what;
  va_start(what, how);
  vsnprintf(said[noted.action], sizeof said[0], how, what);
  va_end(what);
}

/* ---------- the track ---------- */
enum { LONGEST = 1 << 21, BEATS = 1000 }; /* 47 s at 44.1 kHz */

static int16_t sound[LONGEST * 2];
static mdj_beat_t beats[BEATS];
static mdj_deck_t *D;

/* a noise, so that a sound from another place is another sound; here and there silent, or as loud as can be */
static void make_sound(void) {
  uint32_t x = 1;
  for (int i = 0; i < LONGEST * 2; i++) {
    x = x * 1664525u + 1013904223u;
    const int part = (i >> 13) % 23;
    const int32_t loud = (int32_t)(x >> 16) - 32768;
    sound[i] = (int16_t)(part == 5 ? 0 : part == 11 ? loud : loud * 7 / 16);
  }
}

static uint32_t deal_length(uint32_t rate) {
  switch (mood == ON_THE_BEAT ? 2 + roll(20) : roll(12)) {
  case 0:
    return 1 + roll(400);
  case 1:
    return 1 + roll(rate);
  case 2:
  case 3:
    return rate + roll(6 * rate);
  default:
    return LONGEST - roll(LONGEST / 3);
  }
}

/* the beat grid: in whole milliseconds, as rekordbox writes it, and then none, one in whole frames, one whose tempo
 * wanders, one that begins late and ends early, a damaged one */
static mdj_grid_t deal_grid(uint32_t rate, uint32_t total) {
  enum { NONE, FRAMES, WANDERS, PART, DAMAGED, MILLISECONDS };

  const int kind = mood == ON_THE_BEAT ? 1 + (int)roll(8) : (int)roll(9);
  const uint32_t bar = roll(4);
  uint32_t bpm100 = 6000 + roll(12000), n = 0;
  uint64_t at_us = one_in(3) ? 0 : roll(900000);
  if (kind == PART)
    at_us += 2000000;
  if (kind == NONE)
    return (mdj_grid_t){beats, 0};
  for (; n < BEATS; n++) {
    const uint64_t frame = (kind == FRAMES ? at_us : at_us / 1000 * 1000) * rate / 1000000;
    if (frame >= total || (kind == PART && frame > total / 2))
      break;
    beats[n] = (mdj_beat_t){(uint32_t)frame, (uint16_t)bpm100, (uint8_t)((n + bar) % 4 + 1)};
    if (kind == DAMAGED && one_in(3))
      beats[n].bpm100 = 0;
    at_us += kind == DAMAGED && one_in(8) ? 1000 : kind == DAMAGED && one_in(12) ? 20000000 : 6000000000u / bpm100;
    if (kind == WANDERS)
      bpm100 += (uint32_t)between(-150, 150);
  }
  return (mdj_grid_t){beats, n};
}

/* a place on the track in ms: on a beat, near one, anywhere, at the start, at the end or behind it */
static uint32_t deal_ms(const mdj_deck_t *d) {
  const uint32_t beat = d->grid.n ? d->grid.b[roll(d->grid.n)].frame : roll(d->clk.src_frames);
  const uint32_t ms = (uint32_t)(((uint64_t)beat * 1000 + d->rate / 2) / d->rate);
  const uint32_t end = (uint32_t)((uint64_t)d->clk.src_frames * 1000 / d->rate);
  switch (roll(10)) {
  case 0:
    return roll(3);
  case 1:
    return end > 200 ? end - roll(200) : roll(end + 1);
  case 2:
    return end + (one_in(3) ? roll(5000) : 0);
  case 3:
  case 4:
    return roll(end + 1);
  case 5:
    return ms + roll(200);
  default:
    return ms;
  }
}

/* the cue points as the stick has them: hot cues, memory points, loops of whole beats, by hand, or far too short */
static mdj_cues_t loaded;

static void deal_cues(mdj_deck_t *d) {
  memset(&loaded, 0, sizeof loaded);
  loaded.n = one_in(40) ? MDJ_CUES_MAX : mood == EVERYTHING ? (int)roll(16) : 6 + (int)roll(20);
  for (int i = 0; i < loaded.n; i++) {
    mdj_cue_t *c = &loaded.c[i];
    const uint32_t beat_ms = d->grid.n && d->grid.b[0].bpm100 ? 6000000 / d->grid.b[0].bpm100 : 500;
    c->hot = (uint8_t)(one_in(3) ? 0 : 1 + roll(MDJ_HOTCUES));
    c->type = (uint8_t)(one_in(3) ? 2 : 1);
    c->time_ms = deal_ms(d);
    const uint32_t beats_16 = 2u << roll(9); /* (sixteenths of a beat: an eighth, up to 32 of them) */
    c->loop_ms = c->time_ms + (one_in(4) ? 1 + roll(3000) : beat_ms * beats_16 / 16);
    if (one_in(16))
      c->loop_ms = c->time_ms + 1 + roll(8);
    c->status = c->type == 2 && !c->hot && one_in(2) ? 4 : 0;
  }
  mdj_deck_load_cues(d, &loaded);
  /* (no list gives this one, but one that is damaged in the player's memory: it ends where it begins, or before) */
  if (one_in(30) && d->hot[0] != MDJ_NOCUE)
    d->hot_out[0] = one_in(2) ? d->hot[0] : roll(d->hot[0]);
}

/* ---------- the window: what the player has of the track, and a decoder that fills it (as dj/mdj_pcm.h) ---------- */
enum { AHEAD = 1 << 18, BEHIND = 1 << 17, SLOT = 11025 };

struct mdj_pcm {
  uint32_t total;
  uint32_t from, to;          /* it has the frames from .. to-1 */
  uint32_t slot_at, slot_n;   /* ... and these, for a jump or for SLIP's way back */
  uint32_t want, pin, shadow; /* where the deck is, what has to stay, where SLIP's track is */
  uint32_t next;              /* where the deck is about to jump to */
  uint32_t pace;              /* so many frames are decoded while a block is played */
  int slow;                   /* a seek takes so many blocks at most */
  int away;                   /* so many blocks until the one under way is done */
  int gone;                   /* the stick is out */
  uint32_t misses;            /* so often the deck asked for a frame that was not there */
};

static struct mdj_pcm window;

static void tell(uint64_t what) {
  noted.window = deck_mix(noted.window, what);
}

static int in_window(const struct mdj_pcm *w, uint32_t frame, uint32_t n) {
  return frame >= w->from && (uint64_t)frame + n <= w->to;
}

static int in_slot(const struct mdj_pcm *w, uint32_t frame, uint32_t n) {
  return frame >= w->slot_at && (uint64_t)frame + n <= (uint64_t)w->slot_at + w->slot_n;
}

static void come(struct mdj_pcm *w, uint32_t to) {
  if (!w->away)
    w->away = 1 + (int)(to % (uint32_t)w->slow);
  w->want = to;
}

int mdj_pcm_taps(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  if (ip < 1 || (!in_window(w, ip - 1, 4) && !in_slot(w, ip - 1, 4)))
    return 0;
  if (!in_window(w, ip - 1, 4))
    come(w, ip);
  *s = sound + (size_t)(ip - 1) * 2;
  return 1;
}

int mdj_pcm_taps16(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  if (ip < 8 || !in_window(w, ip - 7, 16))
    return 0;
  *s = sound + (size_t)(ip - 7) * 2;
  return 1;
}

uint32_t mdj_pcm_span(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  if (!in_window(w, ip, 1))
    return 0;
  *s = sound + (size_t)ip * 2;
  return w->to - ip < n ? w->to - ip : n;
}

uint32_t mdj_pcm_span1(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  const int16_t *taps;
  if (!mdj_pcm_taps(w, ip, &taps))
    return 0;
  const uint32_t top = in_window(w, ip - 1, 4) ? w->to : w->slot_at + w->slot_n;
  *s = sound + (size_t)ip * 2;
  return top - 2 - ip < n ? top - 2 - ip : n;
}

uint32_t mdj_pcm_floor(struct mdj_pcm *w, uint32_t ip) {
  return w->from && ip && in_window(w, ip - 1, 4) ? w->from + 1 : 0;
}

int mdj_pcm_holds(struct mdj_pcm *w, uint32_t frame, uint32_t n) {
  return in_window(w, frame, n);
}

void mdj_pcm_miss_cb(struct mdj_pcm *w, uint32_t ip) {
  tell(ip);
  w->misses++;
  come(w, ip);
}

void mdj_pcm_hint(struct mdj_pcm *w, uint32_t want, uint32_t pin) {
  tell((uint64_t)want << 32 | pin);
  w->want = want;
  w->pin = pin;
  if (!in_window(w, want, 1))
    come(w, want);
}

void mdj_pcm_shadow(struct mdj_pcm *w, uint32_t shadow) {
  tell(shadow);
  w->shadow = shadow;
}

int mdj_pcm_next(struct mdj_pcm *w, uint32_t to, uint32_t lead) {
  tell(to);
  w->next = to;
  if (!to)
    return 0;
  const uint32_t from = to > 8 ? to - 8 : 0, rest = w->total > from ? w->total - from : 0;
  const uint32_t half = SLOT / 2 + lead < SLOT ? SLOT / 2 + lead : SLOT, enough = rest < half ? rest : half;
  return in_window(w, from, enough) || in_slot(w, from, enough);
}

/* the decoder, while a block is played: first the slot, then the window, forwards, and what lies behind */
static void decodes(struct mdj_pcm *w) {
  if (w->gone || (w->away && --w->away))
    return;
  const uint32_t aside = w->next ? w->next : w->shadow == MDJ_NOCUE ? 0 : w->shadow;
  const uint32_t from = aside > 8 ? aside - 8 : 0;
  if (aside && aside < w->total && !in_window(w, from, 64) && !in_slot(w, from, 64) && w->slot_at != from) {
    w->slot_at = from;
    w->slot_n = 0;
    w->away = 1 + (int)(from % (uint32_t)w->slow);
    return;
  }
  if (aside && from == w->slot_at && w->slot_n < SLOT && from + w->slot_n < w->total)
    w->slot_n = w->total - from < SLOT ? w->total - from : w->slot_n + w->pace / 2;
  if (w->want >= w->total)
    return;
  if (!in_window(w, w->want, 1))
    w->from = w->to = w->want > 100 ? w->want - 100 : 0;
  const uint32_t top = w->total - w->want < AHEAD ? w->total : w->want + AHEAD;
  if (w->to < top)
    w->to = top - w->to < w->pace ? top : w->to + w->pace;
  else if (w->from && w->from + BEHIND > w->want)
    w->from = w->from < w->pace ? 0 : w->from - w->pace;
  if (w->want > w->from + 2 * BEHIND && w->pin >= w->from + BEHIND)
    w->from += BEHIND;
}

/* ---------- the hand, and the platter under it ---------- */
static struct {
  int down;      /* on the platter's top */
  int64_t place; /* the platter's, in 1/256 of a count */
  int32_t speed; /* ... and its speed, for each millisecond */
  int reads;     /* so many reads of the jog a block: 0, none comes */
  int last;      /* the next block's are the last for a while */
} hand;

/* the reads of the jog since the last block */
static void hand_moves(uint32_t block) {
  const int64_t block_us = (int64_t)block * 1000000 / MDJ_OUT_RATE;
  for (int i = 0; i < hand.reads; i++) {
    const int64_t us = block_us / hand.reads, was = hand.place >> 8;
    hand.place += hand.speed * us / 1000;
    const int32_t counts = (int32_t)((hand.place >> 8) - was);
    mdj_jog(D, (int16_t)counts, (uint32_t)us, hand.down);
    mdj_deck_nudge_read(D, counts, us);
  }
  if (hand.last)
    hand.reads = hand.last = 0;
  else if (!hand.reads && one_in(60))
    hand.reads = 6;
  /* (let go it runs down by itself) */
  if (!hand.down)
    hand.speed -= hand.speed / 16 + (hand.speed > 0) - (hand.speed < 0);
}

/* ---------- what the player does around the deck: dj/app_keys.h, dj/app_beatsync.h, dj/app_walk.h ---------- */
/* how a deck is started that BEAT SYNC puts on the beat (app_start_t) */
enum { BY_KEY, BY_ITSELF, INTO_LOOP };

static struct {
  int in_sync;     /* BEAT SYNC is on, and there is a master */
  int waits, how;  /* the deck waits for the master's beat, and how it was started */
  int roll;        /* LOOP ROLL is held; 2: it has switched SLIP on */
  int button;      /* the AUTO LOOP button that was pressed last */
  uint32_t start;  /* where the track begins: its auto cue */
  uint32_t misses; /* the window's, as the stick was pulled */
  /* the buttons that are held: CUE, SEARCH, PITCH BEND, the pads (a bit each); the pad that was moved last */
  int cue, search, bend, pads, pad;
} app;

static uint32_t a_beat(void) {
  return mdj_beatlen_at(D, mdj_deck_heard_pos(D));
}

static int in_track(int64_t frame) {
  return frame >= 1 && frame < D->clk.src_frames;
}

/* a deck that has just been told to play: it waits for the beat, or starts further on (app_sync_start). The master's
 * beat is where the dice say. `left`: so long it waited already */
static void sync_starts(int how, uint32_t left) {
  if (!app.in_sync || !D->follows || mdj_deck_stopped(D))
    return;
  mdj_quiet_none(D);
  if (mdj_deck_held(D))
    return;
  if (!app.waits)
    mdj_sound_ends(D);
  if (D->ramp_dir > 0)
    D->ramp_q16 = 0;
  const uint32_t heard = mdj_deck_heard_pos(D);
  if (heard != mdj_pos(D))
    mdj_deck_seek_in_phase(D, heard);
  D->strayed = 0;
  const int64_t to = mdj_deck_moved(D, roll(a_beat()));
  if (how != INTO_LOOP && one_in(2)) {
    app.waits = 1;
    app.how = how;
    mdj_quiet_wait(D, left ? left : 1 + roll(a_beat()));
  } else if (in_track(to) && !one_in(3))
    mdj_deck_seek_in_phase(D, (uint32_t)to);
}

static void sync_waited(void) {
  if (!app.waits)
    return;
  if (!mdj_deck_waits(D)) {
    app.waits = 0;
    return;
  }
  if (mdj_deck_held(D) && !one_in(30)) {
    D->quiet = MDJ_OUT_RATE;
    return;
  }
  if (D->quiet <= MDJ_OUT_RATE / 20 && D->follows)
    return;
  const uint32_t left = D->quiet;
  mdj_quiet_over(D);
  sync_starts(app.how, left > 300 ? left - 300 : left);
  if (D->clk.playing)
    app.waits = 0;
}

static void sync_wait_ends(void) {
  app.waits = 0;
  mdj_quiet_none(D);
}

/* the skip to the nearest beat (app_sync_line_up) */
static void sync_lines_up(void) {
  const int32_t beat = (int32_t)a_beat(), by = between(-beat / 2, beat / 2);
  const int64_t to = mdj_deck_moved(D, by);
  if (one_in(3) || !in_track(to)) {
    if (D->quiet)
      mdj_quiet_over(D);
    return;
  }
  mdj_deck_skip(D, (uint32_t)to, by);
}

/* BEAT SYNC's look at the deck, once a pass (app_sync_drive) */
static void sync_looks(void) {
  const int strayed = D->strayed;
  D->own_timing = D->strayed = 0;
  if (!app.in_sync) {
    D->follows = 0;
    if (mdj_quiet_aims(D))
      mdj_quiet_over(D);
    return;
  }
  sync_waited();
  const int is_free = mdj_deck_by_itself(D) && !mdj_loop_uneven(D);
  if (is_free && mdj_quiet_by_key(D))
    sync_starts(D->quiet_start == MDJ_QUIET_AIM_LOOP ? INTO_LOOP : BY_KEY, 0);
  else if (is_free && !mdj_deck_waits(D) && (strayed || D->quiet || one_in(40)))
    sync_lines_up();
  D->follows = !one_in(60);
  if (mdj_quiet_aims(D) && (!D->follows || (!is_free && mdj_quiet_by_key(D))))
    mdj_quiet_over(D);
}

/* the stick is out, and its sound has run dry (mdj_player.c) */
static void runs_dry(void) {
  if (D->clk.playing)
    mdj_deck_stop(D, MDJ_STANDS_HERE);
}

/* a pass of the main loop */
static void main_loop(void) {
  if (window.gone && window.misses != app.misses)
    runs_dry();
  D->clk.ended = 0;
  sync_looks();
}

/* a key other than PLAY has started a deck that stood (app_key_started) */
static void key_started(enum mdj_quiet_e how) {
  if (!D->clk.playing)
    return;
  mdj_quiet_none(D);
  if (!D->slipping || D->slip_at_play)
    mdj_quiet_aim(D, how);
}

/* ---------- the actions ---------- */
/* what a key of the deck gives back */
static void gives(int back) {
  noted.answers = deck_mix(noted.answers, (uint32_t)back);
}

static void do_play(void) {
  say("PLAY");
  if (mdj_deck_waits(D)) {
    sync_wait_ends();
    mdj_deck_stop(D, MDJ_STANDS_HERE);
    D->stut_cue = 0;
    return;
  }
  const int stood = !D->clk.playing || D->slip_paused;
  mdj_play_pause(D);
  if (stood)
    sync_starts(BY_KEY, 0);
}

static void do_cue(void) {
  app.cue = !app.cue;
  say("CUE %s", app.cue ? "down" : "up");
  if (!app.cue) {
    mdj_cue_release(D);
    return;
  }
  mdj_cue_press(D);
  sync_wait_ends();
}

static void do_call(void) {
  const int to = one_in(2) ? 1 : -1;
  say("CALL %+d", to);
  const int called = mdj_mem_call(D, to);
  gives(called);
  if (called >= 0)
    sync_wait_ends();
}

/* the button of a hot cue: down if it is up, else up */
static void press_pad(int n) {
  app.pad = n;
  if (app.pads >> n & 1) {
    app.pads &= ~(1 << n);
    say("hot cue %c up", 'A' + n);
    mdj_hot_release(D, n);
    return;
  }
  const int shift = one_in(16), stood = !D->clk.playing;
  app.pads |= 1 << n;
  say("%shot cue %c down", shift ? "SHIFT + " : "", 'A' + n);
  mdj_hot_press(D, n, shift);
  /* (now and then without the player's care: the deck sees to it by itself then) */
  if (stood && !one_in(12))
    key_started(MDJ_QUIET_AIM_PLAY);
}

static void do_pad(void) {
  press_pad((int)roll(one_in(3) ? MDJ_HOTCUES : 3));
}

/* the last one again: let go, or pressed once more */
static void do_same_pad(void) {
  press_pad(app.pad);
}

static void do_reloop(void) {
  const int stood = !D->clk.playing;
  say("RELOOP");
  gives(mdj_reloop(D));
  if (stood)
    key_started(MDJ_QUIET_AIM_LOOP);
}

static void do_loop_in(void) {
  say("LOOP IN");
  mdj_loop_in(D);
}

static void do_loop_out(void) {
  say("LOOP OUT");
  mdj_loop_out(D);
}

static void do_auto_loop(void) {
  static const int8_t BUTTONS[8] = {2, 4, 8, 16, -8, -4, -2, 1};
  const int button = mood == ON_THE_BEAT && one_in(2) ? 4 + (int)roll(4) : (int)roll(8);
  say("AUTO LOOP %d", BUTTONS[button]);
  if (app.button == button + 1 && D->loop_active && D->loop_in == D->auto_in)
    mdj_loop_leave(D);
  else if (mdj_auto_loop_key(D, BUTTONS[button]))
    app.button = button + 1;
}

/* a loop so short that it turns more than once before a hot cue's beat, and while the stretcher looks ahead */
static void do_short_loop(void) {
  const int part = 2 << roll(3), halved = (int)roll(3);
  say("AUTO LOOP -%d, halved %d times", part, halved);
  mdj_auto_loop_key(D, -part);
  for (int i = 0; i < halved; i++)
    mdj_loop_halve(D);
}

static void do_halve(void) {
  say("LOOP 1/2X");
  mdj_loop_halve(D);
}

static void do_double(void) {
  say("LOOP 2X");
  mdj_loop_double(D);
}

static void do_beat_loop(void) {
  say("BEAT LOOP");
  mdj_beat_loop(D);
}

static void do_loop_size(void) {
  const int by = one_in(2) ? 1 : -1;
  say("LOOP SIZE %+d", by);
  mdj_beat_loop_size(D, by);
}

static void do_roll(void) {
  say("LOOP ROLL %s", app.roll ? "up" : "down");
  if (app.roll) {
    mdj_loop_exit(D);
    if (app.roll == 2)
      mdj_slip_set(D, 0);
    app.roll = 0;
  } else if (D->clk.playing && !D->slip_paused && !mdj_jump_asked(D)) {
    app.roll = 1 + !D->slip;
    if (!D->slip)
      mdj_slip_set(D, 1);
    const int quarters = MDJ_LOOP_SIZES_Q[D->autoloop_i];
    mdj_auto_loop(D, quarters >= 4 ? quarters / 4 : -(4 / quarters));
  }
}

static void do_beat_jump(void) {
  const int beats = 1 << roll(6), by = one_in(2) ? beats : -beats;
  say("BEAT JUMP %+d", by);
  mdj_beat_jump(D, by);
}

static void do_slip(void) {
  say("SLIP %s", D->slip ? "off" : "on");
  mdj_slip_set(D, !D->slip);
}

static void do_reverse(void) {
  say("REV %s", D->rev_asked ? "off" : "on");
  mdj_reverse(D, !D->rev_asked);
}

static void do_search(void) {
  app.search = app.search ? 0 : one_in(2) ? 1 : -1;
  say("SEARCH %+d", app.search);
  mdj_search(D, app.search);
}

static void do_memory(void) {
  const int deletes = one_in(3);
  say(deletes ? "DELETE" : "MEMORY");
  gives(deletes ? mdj_mem_delete(D) : mdj_mem_store(D));
}

static void do_quantize(void) {
  if (one_in(2))
    D->quantize = !D->quantize;
  else
    D->quantize_beat = (int)roll(4);
  say("QUANTIZE %d, 1/%d beat", D->quantize, 1 << D->quantize_beat);
}

static void do_vinyl(void) {
  say("VINYL %s", D->vinyl ? "off" : "on");
  mdj_vinyl_set(D, !D->vinyl);
}

/* VINYL SPEED ADJUST, its two knobs */
static void do_knobs(void) {
  D->brake_frames = one_in(3) ? 0 : 1 + (int)roll(one_in(4) ? 60000 : 5000);
  D->start_frames = one_in(3) ? 0 : 1 + (int)roll(one_in(4) ? 60000 : 5000);
  D->vsa_mode = one_in(2) ? 0 : (int)roll(3);
  say("the brake takes %d, the start %d, mode %d", D->brake_frames, D->start_frames, D->vsa_mode);
}

static void do_master_tempo(void) {
  say("MASTER TEMPO %s", D->master_tempo ? "off" : "on");
  mdj_master_tempo(D, !D->master_tempo);
}

static void do_key_shift(void) {
  const int to = one_in(2) ? 0 : between(-13, 13);
  say("KEY SHIFT %+d", to);
  mdj_key_shift_set(D, to);
}

static void do_fader(void) {
  static const int32_t AT[4] = {65536, 0, 131072, 16000};
  D->clk.pitch_q16 = one_in(5) ? AT[roll(4)] : one_in(6) ? (int32_t)roll(131073) : between(55000, 76000);
  mdj_clock_update_rate(&D->clk);
  say("the fader to %d/65536", D->clk.pitch_q16);
}

static void do_bend(void) {
  app.bend = app.bend ? 0 : one_in(2) ? 1 : -1;
  say("PITCH BEND %+d", app.bend);
  D->bend_q16 = app.bend * MDJ_BEND_Q16;
}

/* the hand comes down, or goes: from a platter that stands, turns with the track, or was thrown */
static void do_hand(void) {
  hand.down = !hand.down;
  if (!one_in(3))
    hand.speed = one_in(4) ? 0 : between(-3000, 3000);
  say("the hand %s, the platter at %d", hand.down ? "comes down" : "goes", hand.speed);
}

static void a_block(uint32_t n); /* below */
static int at_once;              /* so many actions come without a block of sound before the next */

/* the music goes on to the last millisecond of a loop's pass, in which its sound comes down: the next key comes there
 */
static void do_to_the_turn(void) {
  say("on to the loop's turn");
  for (int i = 0; i < 400 && mdj_deck_loops(D) && D->clk.playing && D->clk.rate_q32 > 0; i++) {
    const int64_t left = ((int64_t)mdj_loop_end(D) << 32) - D->clk.pos;
    const int64_t frames = left / D->clk.rate_q32 - roll(50);
    if (left > 0 && frames <= 0) {
      at_once = 1;
      return;
    }
    a_block(frames > 0 && frames < 256 ? (uint32_t)frames : 256);
  }
}

/* the platter is thrown: a hand comes down, turns it, and is gone while it still spins. Now and then no read comes
 * after that for a while */
static void do_throw(void) {
  hand.down = 1;
  const int32_t fast = between(300, one_in(3) ? 6000 : 1500), speed = one_in(3) ? fast : -fast;
  hand.speed = speed;
  for (uint32_t i = 4 + roll(12); i; i--)
    a_block(256);
  hand.down = 0;
  hand.last = one_in(4);
  say("the platter is thrown at %d%s", speed, hand.last ? ", and no read comes any more" : "");
  a_block(256);
}

static void do_turn(void) {
  hand.speed = one_in(4) ? 0 : one_in(3) ? between(-6000, 6000) : between(-900, 900);
  say("the platter at %d%s", hand.speed, hand.down ? "" : ", by its rim");
}

static void do_reads(void) {
  static const int8_t READS[5] = {6, 6, 2, 1, 0};
  hand.reads = READS[roll(5)];
  say("%d reads of the jog a block", hand.reads);
}

/* TRACK SEARCH back: to the track's start (app_track_restart) */
static void do_restart(void) {
  const int waits = mdj_deck_waits(D);
  say("TRACK SEARCH back");
  if (!D->clk.playing && !D->slip_paused && !waits && D->cue == app.start)
    mdj_stut_cue(D);
  mdj_deck_search(D, app.start);
  app.waits = 0;
  if (waits)
    mdj_quiet_over(D);
  sync_starts(BY_ITSELF, 0);
}

/* (no key: for the track's end, and places far off) */
static void do_seek(void) {
  const uint32_t total = D->clk.src_frames;
  const uint32_t to = one_in(2) && total > 30000 ? total - roll(30000) : roll(total);
  say("put at %u of %u", to, total);
  mdj_deck_search(D, to);
}

static void do_sync(void) {
  app.in_sync = !app.in_sync;
  D->follows = (uint8_t)app.in_sync;
  say("BEAT SYNC %s", app.in_sync ? "on" : "off");
}

static void do_stick(void) {
  window.gone = !window.gone;
  app.misses = window.misses;
  say("the stick is %s", window.gone ? "out" : "in again");
}

static void do_run_dry(void) {
  say("the stick is out, and the sound has run dry");
  runs_dry();
}

/* an action, and how often it comes in a play of each mood */
typedef struct {
  void (*does)(void);
  uint8_t weight[MOODS];
} action_t;

static const action_t ACTIONS_OF[] = {
    {do_play, {12, 7, 24}},     {do_cue, {8, 5, 12}},      {do_pad, {14, 40, 8}},      {do_reloop, {6, 12, 5}},
    {do_loop_in, {3, 5, 2}},    {do_loop_out, {4, 6, 3}},  {do_auto_loop, {6, 18, 4}}, {do_halve, {4, 14, 2}},
    {do_double, {4, 6, 2}},     {do_beat_loop, {2, 2, 1}}, {do_loop_size, {2, 3, 1}},  {do_roll, {3, 3, 2}},
    {do_beat_jump, {4, 7, 2}},  {do_slip, {6, 6, 10}},     {do_reverse, {5, 3, 3}},    {do_search, {6, 3, 5}},
    {do_call, {5, 3, 6}},       {do_memory, {2, 1, 1}},    {do_quantize, {3, 2, 1}},   {do_vinyl, {5, 2, 8}},
    {do_knobs, {1, 1, 3}},      {do_fader, {4, 3, 2}},     {do_bend, {3, 3, 1}},       {do_key_shift, {2, 3, 2}},
    {do_restart, {2, 1, 3}},    {do_hand, {9, 4, 14}},     {do_turn, {7, 3, 6}},       {do_reads, {1, 1, 2}},
    {do_seek, {2, 2, 2}},       {do_sync, {2, 1, 2}},      {do_stick, {1, 1, 2}},      {do_master_tempo, {3, 5, 3}},
    {do_run_dry, {1, 1, 6}},    {do_same_pad, {8, 20, 5}}, {do_throw, {2, 1, 5}},      {do_short_loop, {1, 5, 0}},
    {do_to_the_turn, {1, 3, 0}}};

enum { KINDS = sizeof ACTIONS_OF / sizeof ACTIONS_OF[0] };

/* Some things happen only when certain keys come one behind the other. One such row is played now and then, with other
 * keys in between now and then */
typedef void (*row_t[6])(void);

static const row_t ROWS[] = {
    /* SLIP PAUSE, a hot cue tapped in it, and SLIP off, or PLAY: what is left of the brake? */
    {do_slip, do_play, do_pad, do_same_pad, do_slip, do_play},
    {do_play, do_pad, do_same_pad, do_slip, do_pad},
    {do_play, do_cue, do_play, do_cue, do_play},
    /* the deck stops, by itself or by a key, while the platter spins on after a hand */
    {do_throw, do_run_dry, do_play, do_play},
    {do_throw, do_run_dry, do_cue, do_cue},
    {do_throw, do_run_dry, do_pad},
    {do_throw, do_run_dry, do_call, do_play},
    {do_throw, do_play, do_play},
    {do_throw, do_cue, do_cue, do_play},
    {do_throw, do_vinyl, do_play},
    /* a hand while PAUSE brakes, or PLAY spins up; and VINYL off then */
    {do_play, do_hand, do_hand, do_play},
    {do_play, do_vinyl, do_play},
    /* a hot cue let go in SLIP: the track is back on the next beat, and a key comes before that */
    {do_pad, do_same_pad, do_play, do_play},
    {do_pad, do_same_pad, do_cue, do_cue, do_play},
    {do_pad, do_same_pad, do_call, do_play},
    {do_pad, do_same_pad, do_hand, do_hand},
    /* a deck that waits for the master's beat, and a key */
    {do_play, do_play, do_cue, do_cue},
    {do_play, do_play, do_call, do_play},
    {do_play, do_play, do_pad, do_play},
    /* a loop or REV that is set on a paused deck, a loop that CALL has brought, a step of SEARCH */
    {do_auto_loop, do_play, do_reloop},
    {do_reverse, do_play, do_reverse},
    /* REV waits for its mark, and a key or a hand comes first */
    {do_reverse, do_pad, do_same_pad},
    {do_reverse, do_hand, do_hand, do_reverse},
    {do_reverse, do_slip, do_reverse, do_reverse},
    /* an end of the loop in his hand: the jog, SEARCH, the other key, and what ends it */
    {do_auto_loop, do_loop_in, do_turn, do_loop_out, do_turn, do_reloop},
    {do_auto_loop, do_loop_in, do_hand, do_turn, do_loop_in, do_hand},
    {do_auto_loop, do_hand, do_loop_in, do_turn, do_cue, do_play},
    {do_beat_loop, do_loop_out, do_search, do_pad, do_same_pad},
    {do_short_loop, do_loop_out, do_turn, do_search, do_play, do_play},
    {do_call, do_play, do_cue, do_cue, do_play},
    {do_search, do_search, do_play},
    /* a loop halved behind the playhead, and changed again before its beat is over */
    {do_auto_loop, do_halve, do_halve, do_double},
    {do_auto_loop, do_halve, do_halve, do_to_the_turn, do_double},
    /* a key in the last millisecond of a loop's pass */
    {do_auto_loop, do_to_the_turn, do_pad},
    {do_auto_loop, do_to_the_turn, do_reloop},
    {do_auto_loop, do_to_the_turn, do_auto_loop},
    /* a hot cue out of a loop that turns before the cue's beat comes, and KEYLOCK then; back into such a loop */
    {do_short_loop, do_pad, do_same_pad},
    {do_short_loop, do_pad, do_master_tempo},
    {do_short_loop, do_double, do_pad, do_reloop},
    {do_short_loop, do_reloop, do_reloop, do_reloop}};

static struct {
  const row_t *row; /* the one that is being played, or 0 */
  int at;
} rows;

/* the next of a row. 0: none is being played */
static int of_a_row(void) {
  if (!rows.row && one_in(mood == ON_THE_BEAT ? 10 : 20)) {
    rows.row = &ROWS[roll(sizeof ROWS / sizeof ROWS[0])];
    rows.at = 0;
  }
  if (!rows.row || one_in(8))
    return 0;
  (*rows.row)[rows.at++]();
  at_once = (int)roll(2);
  if (rows.at == 6 || !(*rows.row)[rows.at])
    rows.row = 0;
  return 1;
}

/* how often each comes in this play. (Some never come, and others often: so what needs three of them in a row is
 * played too) */
static uint32_t often[KINDS], in_all;

static void deal_actions(void) {
  in_all = 0;
  for (int i = 0; i < KINDS; i++) {
    often[i] = one_in(3) ? 0 : ACTIONS_OF[i].weight[mood] * (1 + roll(4));
    in_all += often[i];
  }
  /* (PLAY always does: else a deck that stands stays so) */
  if (!often[0]) {
    often[0] = ACTIONS_OF[0].weight[mood];
    in_all += often[0];
  }
}

static void an_action(void) {
  /* (without its stick the deck does not play for long) */
  if (window.gone && one_in(5)) {
    do_stick();
    return;
  }
  /* (while a jump waits, any key: each does something of its own then) */
  if (D->jump.what != MDJ_JUMP_NONE && one_in(3)) {
    ACTIONS_OF[roll(KINDS)].does();
    return;
  }
  if (of_a_row())
    return;
  uint32_t k = roll(in_all);
  int i = 0;
  while (k >= often[i])
    k -= often[i++];
  ACTIONS_OF[i].does();
}

/* ---------- a play ---------- */
/* a rule is broken: said once for each */
static void breaks(const char *rule) {
  static struct {
    const char *rule;
    int times;
  } broken[32];

  int i = 0;
  while (broken[i].rule && strcmp(broken[i].rule, rule))
    i++;
  broken[i].rule = rule;
  noted.broken++;
  if (broken[i].times++)
    return;
  printf("  FAIL play %u, action %u, %.3f s: %s\n       after:", noted.play, noted.action,
         (double)noted.frames / MDJ_OUT_RATE, rule);
  for (uint32_t k = noted.action > 9 ? noted.action - 9 : 0; k <= noted.action; k++)
    printf(" %s;", said[k]);
  printf("\n");
}

static void rules(enum deck_when_e when) {
  const char *rule = deck_breaks(D, when);
  if (rule)
    breaks(rule);
}

/* a deck that stands is silent, once it has given out what the stretcher held: a tenth of a second of the track, which
 * lasts for one with the fader far down. Not under a hand, in SEARCH or a frame search, or while it stutters in CDJ
 * mode. `stood`: before this block too */
static void rule_of_silence(const int16_t *out, uint32_t n, int stood) {
  static uint32_t stands;
  const int heard = mdj_deck_held(D) || D->scan || D->pj || D->jump.down || mdj_stut_sounds(D);
  if (!stood || D->clk.playing || heard)
    stands = 0;
  else
    stands += n;
  int silent = 1;
  for (uint32_t i = 0; i < n * 2; i++)
    silent &= !out[i];
  if (stands > MDJ_OUT_RATE * 5 / 4 && !silent)
    breaks("a deck that stands is silent");
}

static deck_answers_t answers;

static int blocks_alone; /* the record is made after each block of sound, and not after a key */

/* all that there is to see of the deck, now */
static void note(void) {
  deck_answers(D, &answers);
  noted.answers = deck_answers_sum(noted.answers, &answers);
  noted.fields = deck_fields_sum(noted.fields, D);
}

/* the deck in words: where it is, what it does */
static void look(uint32_t blocks) {
  printf(
      "%4u %8.3f s  %-44s %4u blocks: at %.2f%s%s%s%s, loop %d %u-%u, slip %d%d%d %.2f, ramp %d %d, jump %u, quiet %u\n",
      noted.action, (double)noted.frames / MDJ_OUT_RATE, said[noted.action], blocks, D->clk.pos / 4294967296.0,
      D->clk.playing ? " plays" : " stands", D->stut ? " paused" : "", D->stut_cue ? " on a cue" : "",
      D->cue_held ? " (held)" : "", D->loop_active, D->loop_in, D->loop_out, D->slip, D->slipping, D->slip_paused,
      D->slip_pos / 4294967296.0, D->ramp_dir, D->ramp_q16, D->jump.what, D->quiet);
}

static void a_block(uint32_t n) {
  static int16_t out[1024 * 2];
  const int read = hand.reads;
  hand_moves(n);
  rules(AFTER_A_KEY);
  if (read && D->slip && !D->slipping && D->vinyl && D->touched && D->clk.playing && !D->from_end)
    breaks("with SLIP on the hand holds a slip, on a deck that plays, once the jog has been read");
  const int played = D->clk.playing, starts = mdj_deck_waits(D);
  const int in_a_loop = played && !D->clk.ended && mdj_deck_loops(D) && D->clk.pos >= (int64_t)D->loop_in << 32 &&
                        D->clk.pos < (int64_t)D->loop_out << 32;
  /* (a finger, and a key: no sound, no stop and no pass of the main loop ends them) */
  const int cue_held = D->cue_held, slip_paused = D->slip_paused;
  const uint32_t got = mdj_deck_render(D, out, n);
  if (got < n)
    memset(out + got * 2, 0, (size_t)(n - got) * 4);
  noted.sound = deck_mix(deck_mix_bytes(noted.sound, out, n * 4), got);
  noted.frames += n;
  noted.blocks++;
  if (D->clk.win)
    decodes(D->clk.win);
  note();
  if (looks_at == noted.action)
    look(1);
  rules(played && !D->clk.playing ? STOPPED_IN_A_BLOCK : AFTER_A_BLOCK);
  /* (one that waited for the beat can set out and be at the end of a very short track in one block) */
  const int set_out = starts && !mdj_deck_waits(D);
  rule_of_silence(out, n, !played && !set_out);
  if (!played && !starts && D->clk.playing)
    breaks("a deck that stands does not start by itself");
  if (in_a_loop && D->loop_active && D->clk.ended)
    breaks("a loop that plays never comes to the track's end");
  if (one_in(2)) {
    main_loop();
    if (!blocks_alone)
      note();
    rules(AFTER_A_KEY);
  }
  if (cue_held && !D->cue_held)
    breaks("CUE is let go of by its button alone");
  if (slip_paused && !D->slip_paused)
    breaks("SLIP PAUSE ends by a key alone");
}

/* what is heard until the next action: nothing (two keys at once, or a few of them), some blocks, or a hundred. Less
 * while a jump waits: it does so for a beat at most, and there should be time for a key */
static uint32_t deal_blocks(void) {
  if (at_once) {
    at_once--;
    return 0;
  }
  at_once = one_in(12) ? 1 + (int)roll(3) : 0;
  switch (roll(D->jump.what == MDJ_JUMP_NONE ? 12 : 10)) {
  case 0:
  case 1:
  case 2:
    return 0;
  case 3:
  case 4:
    return 1;
  case 5:
  case 6:
  case 7:
    return 2 + roll(5);
  case 8:
  case 9:
  case 10:
    return 7 + roll(24);
  default:
    return 31 + roll(70);
  }
}

static void deal_settings(mdj_deck_t *d) {
  static const uint32_t TICKS[4] = {3840, 3840, 2048, 100};
  d->clk.interp = !one_in(6);
  d->quantize = mood == ON_THE_BEAT || !one_in(3);
  d->quantize_beat = one_in(2) ? 0 : (int)roll(4);
  d->vinyl = mood == STOPS ? !one_in(4) : (int)roll(2);
  d->ticks_per_rev = TICKS[roll(4)];
  d->scratch_model = !one_in(6);
  d->lead = 256 * (2 + roll(7)) + 128;
  d->autoloop_i = (int)roll(MDJ_LOOP_SIZES_N);
  d->bpm100 = one_in(4) ? 0 : one_in(12) ? 700000 : one_in(12) ? 1 : 6000 + roll(12000);
  do_knobs();
  if (one_in(2))
    do_fader();
  if (one_in(mood == ON_THE_BEAT ? 2 : 3))
    mdj_master_tempo(d, 1);
  if (one_in(6))
    mdj_key_shift_set(d, between(-12, 12));
  if (one_in(mood == EVERYTHING ? 3 : 2))
    mdj_slip_set(d, 1);
}

static void a_track(void) {
  static const uint32_t RATES[8] = {44100, 44100, 44100, 44100, 48000, 96000, 22050, 88200};
  const uint32_t rate = RATES[roll(8)], total = deal_length(rate);
  D = calloc(1, sizeof *D);
  if (!D)
    exit(99);
  mdj_deck_init(D, sound, total, rate, deal_grid(rate, total));
  if (one_in(50)) /* (no memory for the stretcher) */
    mdj_deck_free(D);
  memset(&window, 0, sizeof window);
  window.total = total;
  window.pace = one_in(3) ? 300 + roll(500) : 1000 + roll(8000);
  window.slow = one_in(3) ? 200 : 6;
  if (one_in(2)) {
    D->clk.src = 0;
    D->clk.win = &window;
  }
  deal_cues(D);
  deal_settings(D);
  memset(&app, 0, sizeof app);
  memset(&hand, 0, sizeof hand);
  hand.reads = 6;
  app.in_sync = one_in(3);
  D->follows = (uint8_t)app.in_sync;
  app.start = 1 + (one_in(2) || total < 4 ? 0 : roll(total - 2));
  mdj_deck_seek(D, app.start);
  D->cue = app.start;
  if (one_in(2)) { /* the next track by itself */
    D->clk.playing = 1;
    sync_starts(BY_ITSELF, 0);
  }
  say("a track of %u at %u Hz, %u beats", total, rate, D->grid.n);
}

/* a play, and `each` after every action */
static void a_play(uint32_t play, uint32_t actions, void (*each)(uint32_t blocks)) {
  noted.play = play;
  noted.action = 0;
  noted.frames = 0;
  noted.fields = noted.answers = noted.sound = noted.window = 0;
  dice = ((uint64_t)play + 1) * 0x9e3779b97f4a7c15u;
  mood = (enum mood_e)roll(MOODS);
  rows.row = 0;
  at_once = 0;
  deal_actions();
  a_track();
  /* (the player's own block, or another, or another each time) */
  const uint32_t size = one_in(6) ? 32u << roll(4) : 256, any = one_in(12);
  for (uint32_t i = 0; i < actions; i++) {
    noted.action = i;
    if (i)
      an_action();
    if (!blocks_alone)
      note();
    rules(AFTER_A_KEY);
    const uint32_t blocks = deal_blocks();
    for (uint32_t k = 0; k < blocks; k++)
      a_block(any ? 32u << roll(6) : size);
    noted.actions++;
    if (each)
      each(blocks);
  }
  static mdj_cues_t written;
  mdj_deck_export_cues(D, &loaded, &written);
  noted.fields = deck_mix_bytes(noted.fields, &written, sizeof written);
  noted.all = deck_mix(noted.all, deck_mix(noted.fields, noted.answers) ^ deck_mix(noted.sound, noted.window));
}

static void play_over(void) {
  static const int16_t nothing[2];
  rule_of_silence(nothing, 0, 0);
  mdj_deck_free(D);
  free(D);
  D = 0;
}

static void record_line(uint32_t blocks) {
  (void)blocks;
  printf("%u %u %016llx %016llx %016llx %016llx\n", noted.play, noted.action, (unsigned long long)noted.fields,
         (unsigned long long)noted.answers, (unsigned long long)noted.sound, (unsigned long long)noted.window);
}

/* all that the deck knows and answers, by its name */
static void show_all(void) {
  for (uint32_t i = 0; i < DECK_COUNT(DECK_FIELDS); i++) {
    const deck_field_t *f = &DECK_FIELDS[i];
    printf("= %s", f->name);
    for (uint32_t at = 0; at < f->size; at += f->one) {
      int64_t v = 0;
      memcpy(&v, (const uint8_t *)D + f->at + at, f->one < 8 ? f->one : 8);
      printf(" %lld", (long long)(f->one == 4 ? (int32_t)v : f->one == 2 ? (int16_t)v : v));
    }
    printf("\n");
  }
  deck_answers(D, &answers);
  for (int i = 0; i < answers.n; i++)
    printf("= %s: %lld\n", answers.asked[i], (long long)answers.said[i]);
  printf("= the sound so far: %016llx\n= what the window was told: %016llx\n", (unsigned long long)noted.sound,
         (unsigned long long)noted.window);
}

int main(int argc, char **argv) {
  blocks_alone = argc > 1 && !strcmp(argv[1], "--blocks");
  const int records = blocks_alone || (argc > 1 && !strcmp(argv[1], "--record"));
  const int shows = argc > 1 && !strcmp(argv[1], "--look");
  const char *const *number = (const char *const *)argv + 1 + (records || shows);
  const uint32_t first = number[0] ? (uint32_t)strtoul(number[0], 0, 0) : 1;
  const uint32_t second = number[0] && number[1] ? (uint32_t)strtoul(number[1], 0, 0) : 200;
  int forgotten = -1;
  make_sound();
  if (shows) {
    looks_at = second;
    a_play(first, second + 1, look);
    show_all();
    return 0;
  }
  for (uint32_t play = first; play < first + second; play++) {
    a_play(play, ACTIONS, records ? record_line : 0);
    if (forgotten < 0)
      forgotten = deck_forgotten(D);
    play_over();
  }
  if (records)
    return 0;
  printf("%u plays, %llu actions, %llu blocks of sound\n", second, (unsigned long long)noted.actions,
         (unsigned long long)noted.blocks);
  CHECK(!noted.broken, "the deck keeps its rules after every action and every block of sound");
  if (noted.broken)
    printf("       (broken %d times)\n", noted.broken);
  CHECK(forgotten < 0, "the record has every field that the deck uses");
  if (forgotten >= 0)
    printf("       (byte %d of mdj_deck_t is in no field of tests/deck_fields.h)\n", forgotten);
  printf("THE RECORD: %016llx\n", (unsigned long long)noted.all);
  return verdict();
}
