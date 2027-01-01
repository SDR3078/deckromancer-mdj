/* two_units.h — two units in one process, both running the player's own code against modelled hardware (FINDINGS
 * Addendum 100 §7).
 *
 * The player's source is included whole. Each unit is an app_t of its own, driven as main drives it: app_sync_step once
 * a pass, the keys through act_key, the screen through app_draw. What stands in for the hardware:
 *   its kernel clock    shows `runs` of true time (0.9766 on the unit), in the unit's steps of 1/32,768 s; mdj_now_us
 *                       reads it
 *   its sound chip      44,100 frames in a true second; the audio thread keeps its buffer of PERIODS periods full and
 *                       publishes where the DAC is, with the player's own render and output clock, as app_audio.h does
 *   its main loop       a pass every 2 ms of kernel sleep plus its work; every 33 ms a frame is drawn, 19-28 ms (fitted
 *                       to the units: FINDINGS Addendum 100 §7)
 *   its beat thread     takes the player's own post from the mailbox and sends it, late as the real one is
 *                       (tests/lateness.h)
 *   the network         a queue: poll, recvmsg and sendto of the player's sockets end here; a datagram carries the
 *                       kernel's receive stamp
 * Unit 0 is the master. It can also be a unit that still runs A62 or A63 (its clock not corrected, its beat thread an
 * ordinary one), or a stand-in for a CDJ-2000nexus, whose beats are late as a real one's (tests/lateness.h).
 *
 * TU_UNITS 3, defined before this file: a third unit, a follower like the second. With two each datagram goes to the
 * other one, whatever its address; with three it goes where its address says.
 *
 * The truth is known: which frame each DAC plays at any true time. tu_beats holds, for every beat of the master's
 * MUSIC, how far off the follower's own beat is heard. Everything is drawn from seeds: a run repeats to the last bit.
 *
 * A test includes this file once, sets a tu_cfg_t, and calls tu_start (or tu_begin), tu_run and the actions below; its
 * main is tu_main. */
#ifndef TWO_UNITS_H
#define TWO_UNITS_H
#ifndef TU_UNITS
#define TU_UNITS 2
#endif
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <arpa/inet.h>
#include <errno.h>
#include <math.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

/* ---------- what stands in for the kernel ---------- */
#define MDJ_CLOCK_H /* (the player's one clock is ours) */
static int64_t mdj_now_us(void);
static int tu_poll(struct pollfd *p, nfds_t n, int ms);
static ssize_t tu_recvmsg(int fd, struct msghdr *mh, int flags);
static ssize_t tu_recvfrom(int fd, void *d, size_t n, int flags, struct sockaddr *from, socklen_t *fl);
static ssize_t tu_sendto(int fd, const void *d, size_t n, int flags, const struct sockaddr *to, socklen_t tl);
static int tu_clock_gettime(clockid_t c, struct timespec *t);
static int tu_uname(struct utsname *u);
#define poll(p, n, ms)               tu_poll(p, n, ms)
#define recvmsg(fd, mh, fl)          tu_recvmsg(fd, mh, fl)
#define recvfrom(fd, d, n, fl, a, l) tu_recvfrom(fd, d, n, fl, a, l)
#define sendto(fd, d, n, fl, to, tl) tu_sendto(fd, d, n, fl, to, tl)
#define clock_gettime(c, t)          tu_clock_gettime(c, t)
#define uname(u)                     tu_uname(u)
#define main                         mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#undef main
#include "check.h"
#include "lateness.h"

/* ---------- a session's settings ---------- */
enum { TU_6L = 0, TU_A63, TU_CDJ }; /* what the master is */

#define TU_UNIT_RUNS (32000.0 / 32768.0)

typedef struct {
  double bpm[TU_UNITS];      /* the tracks: the master's, the follower's (a third unit's too) */
  double first_ms[TU_UNITS]; /* where their first beat lies in the file (0: on its first frame) */
  double off_beat;           /* where the follower starts, in beats off the master */
  double runs[TU_UNITS];     /* the kernel clocks, as a share of true time */
  double ppm[TU_UNITS];      /* the sound chips' crystals */
  int master, late;          /* TU_6L ...; how late its beats leave: LATE_REALTIME ... (a CDJ's: always as a CDJ's) */
  double path_us, path_jitter_us; /* the network: a datagram's way, */
  double tail_share, tail_us;     /* ... this share of the beats up to tail_us longer, */
  double lost;                    /* ... this share of the beats lost */
  double draw_lo_us, draw_hi_us;  /* a drawing pass */
  int vinyl;                      /* the follower's deck in VINYL mode, the player's default (0: CDJ mode), */
  double start_ms, stop_ms; /* ... with its START and STOP TIME knobs at this: PLAY spins it up, PAUSE brakes it */
  int keylock;              /* ... and MASTER TEMPO on */
  uint64_t seed;
} tu_cfg_t;

static tu_cfg_t tu_defaults(void) {
  tu_cfg_t c;
  memset(&c, 0, sizeof c);
  c.bpm[0] = 144;
  c.bpm[1] = 142;
  c.off_beat = 0.02;
  c.runs[0] = c.runs[1] = TU_UNIT_RUNS;
  c.ppm[0] = 11;
  c.ppm[1] = -14;
  for (int i = 2; i < TU_UNITS; i++) {
    c.bpm[i] = 143;
    c.runs[i] = c.runs[1];
    c.ppm[i] = 5;
  }
  c.path_us = 250;
  c.path_jitter_us = 150;
  c.tail_share = 0.004;
  c.tail_us = 4000;
  c.lost = 0.008;
  c.draw_lo_us = 19000;
  c.draw_hi_us = 28000;
  c.seed = 1;
  return c;
}

/* ---------- the two units ---------- */
enum { TU_PERIOD = 256, TU_PERIODS = 4, TU_HIST = 1024, TU_QUEUE = 512 };

/* a jump inside a period (one that waited for its place in the beat): at the part `cut` of it, from the frame `till` to
 * the frame `land`. 1: none, and till is to */
/* a period as rendered: the source frames heard at its ends, the part of it that was silent first (BEAT SYNC times a
 * start), does the deck play */
typedef struct {
  double from, to, quiet, cut, till, land;
  int plays;
} tu_per_t;

typedef struct {
  app_t *a;
  mdj_deck_t deck;
  int id;
  double runs, clock0;        /* the kernel's clock: its share of true time, what it shows at true time 0 */
  double t;                   /* where this unit's processor is, true us */
  double frame_us, period_us; /* the DAC's frame and period, true us */
  double beat_frames, first;  /* a beat of its track, and where the first one lies, frames */
  int64_t playing;            /* the period the DAC plays */
  tu_per_t hist[TU_HIST];
  app_oc_piece_t piece[2]; /* the period in the writer's hands, as the output clock records it */
  int npiece;
  uint32_t piece_gen, last_jump;
  double next_period, next_pass, last_draw;
  double fire_at; /* when its beat thread sends the post it holds (true us; < 0: none) */
  uint32_t seq_seen;
  uint64_t passes, beats_sent, draws;
  double cost_us; /* CPU time still to add to this pass */
} tu_unit_t;

typedef struct {
  int to, port, len;
  double at;
  uint32_t from_ip;
  int64_t stamp;
  uint8_t d[MDJ_PL_MAXPKT];
} tu_pkt_t;

static tu_unit_t TU[TU_UNITS], *tu_cur;
static tu_cfg_t tu_c;
static tu_pkt_t tu_q[TU_QUEUE];
static int tu_nq;
static uint64_t tu_nput;           /* datagrams put on the wire so far: each has its own chances */
static int tu_kind[TU_UNITS][256]; /* ... those a unit sent to port 50001, by their kind (MDJ_PL_BEAT ...) */
static uint8_t tu_flags[TU_UNITS]; /* the flags (F) in the last status each unit sent, */
static uint8_t tu_state[TU_UNITS]; /* ... and its play state */
static double tu_now;              /* the session's true time, us: everything before it has happened */
static double tu_net_off_until;
static int tu_half[TU_UNITS];               /* which half of a network each unit is on: a datagram stays in its own */
static void (*tu_after_pass)(tu_unit_t *u); /* a test's look at a unit right after each of its passes */
/* ... and at each datagram that a unit sends: to which port (3: the LINK port), to whom (0xffffffff: to all) */
static void (*tu_on_the_wire)(int unit, int port, uint32_t to, const uint8_t *d, int n);
static uint64_t tu_nread;               /* datagrams read so far, by either unit */
static int64_t tu_beat_stamp[TU_UNITS]; /* the kernel's stamp of the beat packet each unit read last */
/* the CDJ stand-in: when its next status goes, up to where it has looked for beats */
static double tu_cdj_next_status, tu_cdj_looked;
static mdj_grid_t tu_grid[TU_UNITS];
static const int16_t *tu_zeros; /* the tracks: silence, one page of it however long */
#define TU_TRACK_FRAMES (44100u * 4000u)

static int64_t tu_kernel_us(const tu_unit_t *u, double t) {
  double ticks = floor((u->clock0 + t * u->runs) * 0.032768);
  return (int64_t)(ticks / 0.032768);
}

static double tu_true_of(const tu_unit_t *u, int64_t kernel_us) {
  return ((double)kernel_us - u->clock0) / u->runs;
}

static uint64_t tu_asked; /* how often a unit's code asked its kernel for the time */

static int64_t mdj_now_us(void) {
  tu_asked++;
  return tu_cur ? tu_kernel_us(tu_cur, tu_cur->t) : 0;
}

/* CLOCK_REALTIME is the kernel's own too: it runs as slow, from another start */
#define TU_REAL_OFFSET 1700000000000000ll

static int tu_clock_gettime(clockid_t c, struct timespec *t) {
  int64_t us = mdj_now_us() + (c == CLOCK_REALTIME ? TU_REAL_OFFSET : 0);
  t->tv_sec = (time_t)(us / 1000000);
  t->tv_nsec = (long)(us % 1000000) * 1000;
  return 0;
}

static int tu_uname(struct utsname *u) {
  memset(u, 0, sizeof *u);
  snprintf(u->release, sizeof u->release, "%s", "2.6.31-207-g7286c01");
  return 0;
}

/* ---------- the truth ---------- */
typedef struct {
  double t;      /* when a beat of the master's music is heard, true s */
  double err_ms; /* the follower's own beat against it: + early (ahead), - late */
} tu_beat_t;

static tu_beat_t *tu_beats;
static int tu_nbeats, tu_capbeats;

/* the follower's tempo off the master's, %, in each period of its sound (at t, true s) */
typedef struct {
  float t, off;
} tu_tempo_t;

static tu_tempo_t *tu_tempos;
static int tu_ntempos, tu_captempos;
static int64_t tu_tempo_period; /* the follower's periods judged so far */
static double tu_heard[256];    /* the master's beats not judged yet, true us */
static int tu_nheard;
static double tu_music[4096]; /* ... and the last ones heard, for its packets' lateness */
static uint64_t tu_nmusic;
static double *tu_sent; /* the master's beat packets: when each left, true us */
static int tu_nsent, tu_capsent;

static double tu_wrap(double beats) {
  return beats - floor(beats + 0.5);
}

/* a source frame of unit u's track in beats of its music (the first beat: 0) */
static double tu_in_beats(const tu_unit_t *u, double frame) {
  return (frame - u->first) / u->beat_frames;
}

/* room for one more element of `size` bytes in a list of n (cap: its room) */
static void *tu_room(void *list, int n, int *cap, size_t size) {
  if (n < *cap)
    return list;
  *cap = *cap ? 2 * *cap : 4096;
  list = realloc(list, (size_t)*cap * size);
  if (!list)
    exit(99);
  return list;
}

/* the source frame at unit u's DAC at true time t, and frames a true us there; 0 when that period is not known */
static int tu_at_dac(const tu_unit_t *u, double t, double *frame, double *speed) {
  int64_t j = (int64_t)floor(t / u->period_us);
  if (j < 0 || j > u->playing || j <= u->playing - TU_HIST + TU_PERIODS + 2)
    return 0;
  const tu_per_t *p = &u->hist[j % TU_HIST];
  double part = (t - (double)j * u->period_us) / u->period_us;
  *frame = p->from;
  *speed = 0;
  if (part < p->quiet)
    return 0;
  const int landed = part >= p->cut;
  const double begins = landed ? p->cut : p->quiet, ends = landed ? 1 : p->cut;
  const double first = landed ? p->land : p->from, last = landed ? p->to : p->till;
  *frame = first + (last - first) * (part - begins) / (ends - begins);
  *speed = (last - first) / (ends - begins) / u->period_us;
  return p->plays;
}

/* the beats of the master's music inside the period that has just played out */
static void tu_note_stretch(const tu_unit_t *m, double begins, double ends, double first, double last) {
  if (ends <= begins || last <= first)
    return;
  for (double k = floor(tu_in_beats(m, first)) + 1; m->first + k * m->beat_frames <= last; k++) {
    const double at =
        (begins + (ends - begins) * (m->first + k * m->beat_frames - first) / (last - first)) * m->period_us;
    tu_music[tu_nmusic++ % 4096] = at;
    if (tu_nheard < 256)
      tu_heard[tu_nheard++] = at;
  }
}

static void tu_note_beats(const tu_unit_t *m, int64_t j) {
  const tu_per_t *p = &m->hist[j % TU_HIST];
  if (!p->plays)
    return;
  tu_note_stretch(m, (double)j + p->quiet, (double)j + p->cut, p->from, p->till);
  if (p->cut < 1)
    tu_note_stretch(m, (double)j + p->cut, (double)j + 1, p->land, p->to);
}

/* unit f's beat against unit m's at true time t, ms, + early; 0 when either gives no sound then */
static int tu_apart_of(int m_id, int f_id, double t, double *ms) {
  const tu_unit_t *m = &TU[m_id], *f = &TU[f_id];
  double ff = 0, fs = 0, mf = 0, mspeed = 0;
  if (!tu_at_dac(f, t, &ff, &fs) || !tu_at_dac(m, t, &mf, &mspeed) || fs <= 0 || mspeed <= 0)
    return 0;
  *ms = tu_wrap(tu_in_beats(f, ff) - tu_in_beats(m, mf)) * m->beat_frames / mspeed / 1000;
  return 1;
}

/* the follower's against the master's */
static int tu_apart(double t, double *ms) __attribute__((unused));

static int tu_apart(double t, double *ms) {
  return tu_apart_of(0, 1, t, ms);
}

/* What the follower gave from true time `from` to `to`, s: when it first sounded after that, and from which frame; for
 * how long it was silent in all; when it was last more than 5 ms off the master's beat; and how far off it was at most
 * from `settled` on. (Its last 5 s are known) */
typedef struct {
  double first, frame, silent, out, most;
} tu_gave_t;

/* its first sound after true time `from`, s, of a frame below `below` (a jump back is heard only once the queue has
 * played out): when, s after `from`, and which. -1: none */
static double tu_first_sound(double from, double to, double below, double *frame) {
  const tu_unit_t *f = &TU[1];
  for (int64_t j = (int64_t)floor(from * 1e6 / f->period_us); j <= f->playing && (double)j * f->period_us < to * 1e6;
       j++) {
    const tu_per_t *p = &f->hist[j % TU_HIST];
    const int lands = p->from >= below && p->cut < 1 && p->land < below;
    if (!p->plays || (p->from >= below && !lands))
      continue;
    *frame = lands ? p->land : p->from;
    return fmax(((double)j + (lands ? p->cut : p->quiet)) * f->period_us / 1e6 - from, 0);
  }
  return -1;
}

static tu_gave_t tu_gave(double from, double to, double settled) __attribute__((unused));

static tu_gave_t tu_gave(double from, double to, double settled) {
  const tu_unit_t *f = &TU[1];
  tu_gave_t h = {-1, 0, 0, 0, 0};
  double step = f->period_us / 4;
  h.first = tu_first_sound(from, to, 1e18, &h.frame);
  for (double t = from * 1e6; t < to * 1e6; t += step) {
    double frame = 0, speed = 0, ms = 0;
    if (!tu_at_dac(f, t, &frame, &speed)) {
      h.silent += step / 1e6;
      continue;
    }
    if (!tu_apart(t, &ms))
      continue;
    if (fabs(ms) > 5)
      h.out = t / 1e6 - from;
    if (t / 1e6 >= settled)
      h.most = fmax(h.most, fabs(ms));
  }
  return h;
}

static void tu_judge(void) {
  const tu_unit_t *m = &TU[0], *f = &TU[1];
  double known = (double)f->playing * f->period_us;
  int k = 0;
  for (int i = 0; i < tu_nheard; i++) {
    double at = tu_heard[i], ff = 0, fs = 0, mf = 0, ms = 0;
    if (at >= known) {
      tu_heard[k++] = at;
      continue;
    }
    if (!tu_at_dac(f, at, &ff, &fs) || !tu_at_dac(m, at, &mf, &ms) || fs <= 0 || ms <= 0)
      continue;
    tu_beats = tu_room(tu_beats, tu_nbeats, &tu_capbeats, sizeof *tu_beats);
    tu_beat_t *b = &tu_beats[tu_nbeats++];
    double beat_ms = m->beat_frames / ms / 1000;
    b->t = at / 1e6;
    b->err_ms = tu_wrap(tu_in_beats(f, ff)) * beat_ms;
  }
  tu_nheard = k;
}

/* the follower's tempo in every period it has played out and the master's sound is known for */
static void tu_judge_tempo(void) {
  const tu_unit_t *m = &TU[0], *f = &TU[1];
  double known = (double)m->playing * m->period_us;
  for (; tu_tempo_period < f->playing; tu_tempo_period++) {
    double at = ((double)tu_tempo_period + 0.5) * f->period_us, ff, fs, mf, ms;
    if (at >= known)
      return;
    if (!tu_at_dac(f, at, &ff, &fs) || !tu_at_dac(m, at, &mf, &ms) || fs <= 0 || ms <= 0)
      continue;
    tu_tempos = tu_room(tu_tempos, tu_ntempos, &tu_captempos, sizeof *tu_tempos);
    tu_tempos[tu_ntempos].t = (float)(at / 1e6);
    tu_tempos[tu_ntempos].off = (float)(((fs / f->beat_frames) / (ms / m->beat_frames) - 1) * 100);
    tu_ntempos++;
  }
}

/* ---------- a unit's sound ---------- */
/* the frame heard next: the clock's, or with the stretcher in (MASTER TEMPO) that less its look-ahead */
static double tu_heard_frame(const mdj_deck_t *d) {
  return mdj_deck_on_stretch(d) ? (double)mdj_deck_heard_pos(d) : (double)d->clk.pos / 4294967296.0;
}

/* the period in hand is rendered, as app_au_render does it (app_auperiod.h) */
static void tu_render(tu_unit_t *u, int64_t index) {
  static int16_t buf[TU_PERIOD * 2];
  mdj_deck_t *d = u->a->dk.deck;
  tu_per_t *p = &u->hist[index % TU_HIST];
  memset(u->piece, 0, sizeof u->piece);
  u->npiece = 1;
  u->piece[0].n = TU_PERIOD;
  u->piece_gen = u->a->dk.oc_gen;
  p->plays = 0;
  p->from = p->to = p->quiet = p->till = p->land = 0;
  p->cut = 1;
  if (!d)
    return;
  uint32_t h0 = mdj_deck_heard_pos(d);
  p->from = tu_heard_frame(d);
  mdj_deck_render(d, buf, TU_PERIOD);
  p->to = tu_heard_frame(d);
  p->quiet = (double)d->quiet_was / TU_PERIOD;
  p->till = p->to;
  if (d->jump.at < TU_PERIOD) {
    p->cut = (double)d->jump.at / TU_PERIOD;
    p->till = p->from + (double)d->jump.at * d->clk.pitch_q16 / 65536 * d->clk.base_q16 / 65536;
    p->land = d->jump.landed;
  }
  p->plays = d->clk.playing && d->clk.rate_q32 > 0 && d->quiet_was < TU_PERIOD;
  int jumped = d->jump_gen != u->last_jump;
  u->last_jump = d->jump_gen;
  u->npiece = app_oc_period(d, h0, TU_PERIOD, jumped, u->piece);
}

/* a period has played out: there is room, so the one in hand is written, the output clock told, the next one
 * rendered */
static void tu_audio(tu_unit_t *u) {
  app_t *a = u->a;
  u->playing++;
  if (u->id == 0)
    tu_note_beats(u, u->playing - 1);
  double woke = u->t + 30 + 60 * late_chance(tu_c.seed, 10 + (uint64_t)u->id, (uint64_t)u->playing);
  int64_t last = u->playing + TU_PERIODS - 1; /* the period written now, the queue's last */
  double played = (woke - (double)u->playing * u->period_us) / u->frame_us;
  int64_t queued = (int64_t)TU_PERIODS * TU_PERIOD - (int64_t)floor(played);
  app_oc_record(&a->au.oc, u->piece, u->npiece, TU_PERIOD, 0, 0, 0, u->piece_gen);
  if (a->au.oc_on)
    mdj_oc_written(&a->au.oc, queued, TU_PERIOD, tu_kernel_us(u, woke));
  tu_render(u, last + 1);
  u->next_period = (double)(u->playing + 1) * u->period_us;
}

/* ---------- the network ---------- */
/* 169.254.1.1, .2 and .3, unless a test has given a unit another address */
static uint32_t tu_new_ip[TU_UNITS];

static uint32_t tu_ip(int unit) {
  return unit < TU_UNITS && tu_new_ip[unit] ? tu_new_ip[unit] : 0xa9fe0101u + (uint32_t)unit;
}

static int tu_fd(int unit, int port) {
  return 1000 + unit * 10 + port;
}

static void tu_put_from(uint32_t from_ip, int to, int port, const uint8_t *d, int len, double left_at, int beat) {
  uint64_t n = ++tu_nput;
  /* (the CDJ stand-in listens to nobody) */
  if (to == 0 && tu_c.master == TU_CDJ)
    return;
  if (left_at < tu_net_off_until)
    return;
  if (tu_nq >= TU_QUEUE || len > MDJ_PL_MAXPKT) {
    printf("two_units: %d datagrams wait unread, or one of %d bytes: the harness is wrong\n", tu_nq, len);
    exit(98);
  }
  if (beat && late_chance(tu_c.seed, 20, n) < tu_c.lost)
    return;
  double way = tu_c.path_us + tu_c.path_jitter_us * late_chance(tu_c.seed, 21, n);
  if (beat && late_chance(tu_c.seed, 22, n) < tu_c.tail_share)
    way += tu_c.tail_us * late_chance(tu_c.seed, 23, n);
  tu_pkt_t *p = &tu_q[tu_nq++];
  p->to = to;
  p->port = port;
  p->len = len;
  p->at = left_at + way;
  p->from_ip = from_ip;
  /* the kernel stamps it in its softirq */
  p->stamp = tu_kernel_us(&TU[to], p->at + 30 + 100 * late_chance(tu_c.seed, 24, n));
  memcpy(p->d, d, (size_t)len);
}

/* ... from the other one of the first two units */
static void tu_put(int to, int port, const uint8_t *d, int len, double left_at, int beat) {
  tu_put_from(tu_ip(1 - to), to, port, d, len, left_at, beat);
}

static int tu_first(int fd) {
  for (int i = 0; i < tu_nq; i++)
    if (tu_fd(tu_q[i].to, tu_q[i].port) == fd && tu_q[i].at + 130 <= tu_cur->t)
      return i;
  return -1;
}

static void tu_spend(tu_unit_t *u, double us);
/* this unit's next pass stands still until then, true us, once it has read its clock (0: it does not) */
static double tu_held_until[TU_UNITS];

static int tu_poll(struct pollfd *p, nfds_t n, int ms) {
  int ready = 0;
  (void)ms;
  const double held_until = tu_held_until[tu_cur->id];
  tu_held_until[tu_cur->id] = 0;
  if (held_until > tu_cur->t)
    tu_spend(tu_cur, held_until - tu_cur->t);
  for (nfds_t i = 0; i < n; i++) {
    p[i].revents = tu_first(p[i].fd) >= 0 ? POLLIN : 0;
    if (p[i].revents)
      ready++;
  }
  return ready;
}

static ssize_t tu_recvmsg(int fd, struct msghdr *mh, int flags) {
  (void)flags;
  int i = tu_first(fd);
  if (i < 0) {
    errno = EAGAIN;
    return -1;
  }
  tu_pkt_t p = tu_q[i];
  memmove(&tu_q[i], &tu_q[i + 1], (size_t)(tu_nq - i - 1) * sizeof tu_q[0]);
  tu_nq--;
  tu_nread++;
  if (p.port == 1 && p.d[0x0a] == MDJ_PL_BEAT)
    tu_beat_stamp[p.to] = p.stamp;
  size_t n = (size_t)p.len < mh->msg_iov[0].iov_len ? (size_t)p.len : mh->msg_iov[0].iov_len;
  memcpy(mh->msg_iov[0].iov_base, p.d, n);
  struct sockaddr_in *from = mh->msg_name;
  memset(from, 0, sizeof *from);
  from->sin_family = AF_INET;
  from->sin_addr.s_addr = htonl(p.from_ip);
  struct timespec ts;
  int64_t real = p.stamp + TU_REAL_OFFSET;
  ts.tv_sec = (time_t)(real / 1000000);
  ts.tv_nsec = (long)(real % 1000000) * 1000;
  struct cmsghdr *c = CMSG_FIRSTHDR(mh);
  c->cmsg_level = SOL_SOCKET;
  c->cmsg_type = SCM_TIMESTAMPNS;
  c->cmsg_len = CMSG_LEN(sizeof ts);
  memcpy(CMSG_DATA(c), &ts, sizeof ts);
  mh->msg_controllen = CMSG_SPACE(sizeof ts);
  tu_spend(tu_cur, 300); /* a datagram read and taken in */
  return (ssize_t)n;
}

/* the LINK port's (port 3 here): a beacon of another MDJ */
static ssize_t tu_recvfrom(int fd, void *d, size_t n, int flags, struct sockaddr *from, socklen_t *fl) {
  (void)flags;
  const int i = tu_first(fd);
  if (i < 0) {
    errno = EAGAIN;
    return -1;
  }
  const tu_pkt_t p = tu_q[i];
  memmove(&tu_q[i], &tu_q[i + 1], (size_t)(tu_nq - i - 1) * sizeof tu_q[0]);
  tu_nq--;
  const size_t got = (size_t)p.len < n ? (size_t)p.len : n;
  memcpy(d, p.d, got);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(p.from_ip);
  memcpy(from, &a, sizeof a);
  *fl = sizeof a;
  tu_spend(tu_cur, 100);
  return (ssize_t)got;
}

/* (without an address: to all, as the beat thread's) */
static ssize_t tu_sendto(int fd, const void *d, size_t n, int flags, const struct sockaddr *to, socklen_t tl) {
  (void)flags;
  (void)tl;
  int unit = (fd - 1000) / 10, port = (fd - 1000) % 10;
  const uint32_t ip = to ? ntohl(((const struct sockaddr_in *)to)->sin_addr.s_addr) : 0xffffffffu;
  if (port == 1)
    tu_kind[unit][((const uint8_t *)d)[0x0a]]++;
  if (port == 2 && n > 0x89 && ((const uint8_t *)d)[0x0a] == MDJ_PL_CDJSTAT)
    tu_flags[unit] = ((const uint8_t *)d)[0x89], tu_state[unit] = ((const uint8_t *)d)[0x7b];
  if (tu_on_the_wire)
    tu_on_the_wire(unit, port, ip, d, (int)n);
  for (int i = 0; i < TU_UNITS; i++)
    if (i != unit && tu_half[i] == tu_half[unit] && (TU_UNITS == 2 || ip == 0xffffffffu || ip == tu_ip(i)))
      tu_put_from(tu_ip(unit), i, port, d, (int)n, TU[unit].t, port == 1 && ((const uint8_t *)d)[0x0a] == MDJ_PL_BEAT);
  return (ssize_t)n;
}

/* ---------- the beat thread ---------- */
static int tu_mail(const mdj_plnet_t *n, uint8_t *pkt, int64_t *due) {
  int len = (int)MDJ_LOAD(n->m_len);
  *due = (int64_t)(((uint64_t)MDJ_LOAD(n->m_due_hi) << 32) | MDJ_LOAD(n->m_due_lo));
  uint32_t w[MDJ_PLNET_BEATMAX / 4];
  for (int i = 0; i < MDJ_PLNET_BEATMAX / 4; i++)
    w[i] = MDJ_LOAD(n->m_pkt[i]);
  memcpy(pkt, w, sizeof w);
  return len;
}

/* a post since the last look: the thread is woken and sleeps until its time */
static void tu_thread_looks(tu_unit_t *u) {
  mdj_plnet_t *n = &u->a->net.pln;
  uint32_t seq = MDJ_LOAD(n->seq);
  if (seq == u->seq_seen)
    return;
  u->seq_seen = seq;
  uint8_t pkt[MDJ_PLNET_BEATMAX];
  int64_t due;
  int len = tu_mail(n, pkt, &due);
  u->fire_at = -1;
  if (!len || !due)
    return;
  double at = tu_true_of(u, due);
  if (at < u->t)
    at = u->t;
  u->fire_at = at + late_us(u->id == 0 ? tu_c.late : LATE_REALTIME, tu_c.seed, u->beats_sent, at);
}

/* ... and its time has come: taken and sent as mdj_plnet_beat_thread does it, with its counts */
static void tu_thread_sends(tu_unit_t *u) {
  mdj_plnet_t *n = &u->a->net.pln;
  uint8_t pkt[MDJ_PLNET_BEATMAX];
  int64_t due;
  int len = tu_mail(n, pkt, &due);
  double at = u->fire_at;
  u->fire_at = -1;
  if (!len || !due || !mdj_plnet_take(n, MDJ_LOAD(n->seq)))
    return;
  int64_t late = tu_kernel_us(u, at) - due;
  if (late > MDJ_PLNET_LATE_US) {
    MDJ_PLNET_INC(n->beats_dropped);
    return;
  }
  u->beats_sent++;
  MDJ_PLNET_INC(n->beats_sent);
  if (late > 2000)
    MDJ_PLNET_INC(n->beats_late);
  if (late > (int64_t)MDJ_LOAD(n->late_max_us))
    MDJ_STORE(n->late_max_us, (uint32_t)late);
  MDJ_PLNET_INC(n->lat_hist[late <= 500 ? 0 : late <= 1000 ? 1 : late <= 2000 ? 2 : late <= 5000 ? 3 : 4]);
  double keep = u->t;
  u->t = at;
  sendto(tu_fd(u->id, 1), pkt, (size_t)len, 0, 0, 0);
  u->t = keep;
  if (u->id != 0)
    return;
  tu_sent = tu_room(tu_sent, tu_nsent, &tu_capsent, sizeof *tu_sent);
  tu_sent[tu_nsent++] = at;
}

/* ---------- a unit's processor ---------- */
/* its main loop works for `us`: the audio thread and the beat thread run in between, when they are due */
static void tu_spend(tu_unit_t *u, double us) {
  double end = u->t + us;
  for (;;) {
    int beat = u->fire_at >= 0 && u->fire_at < u->next_period;
    double next = beat ? u->fire_at : u->next_period;
    if (next > end)
      break;
    if (next > u->t)
      u->t = next;
    if (beat)
      tu_thread_sends(u);
    else
      tu_audio(u);
  }
  u->t = end;
}

static void tu_pass(tu_unit_t *u) {
  tu_cur = u;
  u->t = u->next_pass;
  u->passes++;
  tu_spend(u, 40);
  int64_t kernel_now = mdj_now_us();
  app_sync_step(u->a, kernel_now);
  if (tu_after_pass)
    tu_after_pass(u);
  tu_thread_looks(u);
  double work = 150 + 100 * late_chance(tu_c.seed, 50 + (uint64_t)u->id, u->passes);
  if ((double)kernel_now - u->last_draw >= 33300) {
    u->last_draw = (double)kernel_now;
    u->draws++;
    work +=
        tu_c.draw_lo_us + (tu_c.draw_hi_us - tu_c.draw_lo_us) * late_chance(tu_c.seed, 52 + (uint64_t)u->id, u->draws);
  }
  tu_spend(u, work);
  u->next_pass = u->t + 2000 / u->runs + 20 + 130 * late_chance(tu_c.seed, 54 + (uint64_t)u->id, u->passes);
}

/* ---------- the CDJ stand-in ---------- */
/* it has a deck and a sound of its own (unit 0's), no player: a status five times a second, a beat packet at each beat
 * of its music, late as a real one's (LATE_CDJ) */
static void tu_cdj_status(tu_unit_t *u) {
  mdj_pl_status_t st;
  memset(&st, 0, sizeof st);
  st.dev = 1;
  st.track_dev = 1;
  st.track_slot = 3;
  st.track_type = 1;
  int plays = u->deck.clk.playing;
  st.play_state = plays ? 3 : 5;
  st.flags = (uint8_t)((plays ? MDJ_PL_F_PLAY : 0) | MDJ_PL_F_MASTER);
  st.pitch1 = st.pitch3 = mdj_pl_pitch_from_q16(u->deck.clk.pitch_q16);
  st.pitch2 = st.pitch4 = plays ? st.pitch1 : 0;
  st.bpm100 = (uint16_t)(tu_c.bpm[0] * 100 + 0.5);
  st.mm = 1;
  st.mh = 0xff;
  uint8_t o[MDJ_PL_STATUS_LEN];
  int len = mdj_pl_enc_status(o, "CDJ-2000nexus", &st);
  tu_put(1, 2, o, len, u->t, 0);
}

static void tu_cdj_alive(tu_unit_t *u) {
  static const uint8_t mac[6] = {2, 0, 0, 0, 0, 1};
  uint8_t o[MDJ_PL_MAXPKT];
  int len = mdj_pl_enc_keepalive(o, "CDJ-2000nexus", 1, 0, mac, tu_ip(0), 2);
  tu_put(1, 0, o, len, u->t, 0);
}

static void tu_cdj_pass(tu_unit_t *u) {
  tu_cur = u;
  double from = tu_cdj_looked;
  u->t = u->next_pass;
  tu_cdj_looked = u->t;
  tu_spend(u, 0);
  if (u->t >= tu_cdj_next_status) {
    tu_cdj_next_status = u->t + 200000;
    tu_cdj_status(u);
    if (u->passes++ % 10 == 0)
      tu_cdj_alive(u);
  }
  double f0 = 0, f1 = 0, s0 = 0, s1 = 0;
  if (tu_at_dac(u, from, &f0, &s0) && tu_at_dac(u, u->t, &f1, &s1) &&
      floor(tu_in_beats(u, f1)) != floor(tu_in_beats(u, f0)) && f1 > f0) {
    double k = floor(tu_in_beats(u, f1));
    double at = u->t - (f1 - u->first - k * u->beat_frames) / s1; /* the beat since the last look */
    double late = late_us(LATE_CDJ, tu_c.seed, (uint64_t)k, at);
    mdj_pl_beat_t b;
    memset(&b, 0, sizeof b);
    b.dev = 1;
    b.beat_in_bar = (uint8_t)((int64_t)k % 4 + 1);
    b.next_beat = (uint32_t)(60000 / tu_c.bpm[0] + 0.5);
    b.pitch = mdj_pl_pitch_from_q16(u->deck.clk.pitch_q16);
    b.bpm100 = (uint32_t)(tu_c.bpm[0] * 100 + 0.5);
    uint8_t o[MDJ_PL_MAXPKT];
    int len = mdj_pl_enc_beat(o, "CDJ-2000nexus", &b);
    tu_put(1, 1, o, len, at + late, 1);
    u->beats_sent++;
    tu_sent = tu_room(tu_sent, tu_nsent, &tu_capsent, sizeof *tu_sent);
    tu_sent[tu_nsent++] = at + late;
  }
  u->next_pass = u->t + 1000;
}

/* ---------- a session ---------- */
/* a track of `bpm` as rekordbox writes its grid: every beat on a whole millisecond, the first at first_ms */
static void tu_make_grid(mdj_grid_t *g, double bpm, double first_ms) {
  double beat_ms = 60000.0 / bpm;
  uint32_t n = (uint32_t)((TU_TRACK_FRAMES / 44.1 - first_ms) / beat_ms);
  free(g->b);
  g->b = malloc((size_t)n * sizeof *g->b);
  if (!g->b)
    exit(99);
  g->n = n;
  for (uint32_t k = 0; k < n; k++) {
    double ms = floor(first_ms + (double)k * beat_ms + 0.5);
    g->b[k].frame = (uint32_t)(ms * 44.1 + 0.5);
    g->b[k].bpm100 = (uint16_t)(bpm * 100 + 0.5);
    g->b[k].beat = (uint8_t)(k % 4 + 1);
  }
}

static void tu_put_track(tu_unit_t *u, double bpm, double at_beat) {
  app_t *a = u->a;
  tu_make_grid(&tu_grid[u->id], bpm, tu_c.first_ms[u->id]);
  u->first = tu_c.first_ms[u->id] * 44.1;
  if (a->dk.deck)
    mdj_deck_free(a->dk.deck);
  mdj_deck_init(&u->deck, tu_zeros, TU_TRACK_FRAMES, 44100, tu_grid[u->id]);
  u->beat_frames = 44100.0 * 60 / bpm;
  mdj_clock_seek(&u->deck.clk, (uint32_t)(u->first + at_beat * u->beat_frames));
  u->deck.clk.pitch_q16 = a->dk.pitch_q16;
  mdj_clock_update_rate(&u->deck.clk);
  u->deck.vinyl = u->id && tu_c.vinyl;
  u->deck.start_frames = u->id ? (int)(tu_c.start_ms * 44.1) : 0;
  u->deck.brake_frames = u->id ? (int)(tu_c.stop_ms * 44.1) : 0;
  u->deck.ticks_per_rev = 3840;
  if (u->id)
    mdj_master_tempo(&u->deck, tu_c.keylock);
  a->dk.deck = &u->deck;
  a->dk.oc_gen++;
  a->dk.load_gen++;
  a->trk.have_track = 1;
  a->trk.rate = 44100;
  a->trk.total = TU_TRACK_FRAMES;
  a->trk.grid = tu_grid[u->id];
  a->trk.cur_track_id = 100 + (uint32_t)u->id;
  a->trk.meta.bpm100 = (uint32_t)(bpm * 100 + 0.5);
  u->last_jump = u->deck.jump_gen;
  app_sync_new_track(a);
}

/* the player's state as main makes it, its network up: the ports open, an address, its beat thread there
 * (tu_thread_*) */
static void tu_make_app(tu_unit_t *u) {
  app_t *a = calloc(1, sizeof *a);
  if (!a)
    exit(99);
  u->a = a;
  pthread_mutex_init(&a->dk.mx, 0);
  mdj_settings_defaults(&a->cfg.set);
  mdj_keymap_default(&a->inp.km);
  mdj_rd_init(&a->inp.rd);
  a->au.run = 1;
  a->au.au_periods_now = TU_PERIODS;
  a->au.au_lat_frames = TU_PERIODS * TU_PERIOD + TU_PERIOD / 2;
  a->cfg.set.player_number = u->id + 1;
  a->cfg.range_i = 2; /* +-16 % */
  a->dk.pitch_q16 = a->dk.fader_q16 = 65536;
  a->dk.ev_key = -1;
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  a->inp.unit_type = 0x0d;
  a->inp.npads = mdj_unit_pads(0x0d);
  a->proc.min_log_us = INT64_MAX / 2;
  mdj_sync_init(&a->net.sync, 0);
  mdj_pl_init(&a->net.pl, "MDJ", a->cfg.set.player_number);
  a->net.pl_state_was = MDJ_PL_ST_OFF;
  a->simu.sp.mh = 0xff;
  a->net.bt.idx = INT64_MIN;
  a->net.link.port.my_ip = tu_ip(u->id);
  a->net.link.port.own[0] = tu_ip(u->id);
  a->net.link.port.nown = 1;
  a->net.link.port.have_mac = 1;
  a->net.link.port.mac[0] = 2;
  a->net.link.port.mac[5] = (uint8_t)(u->id + 1);
  mdj_plnet_t *n = &a->net.pln;
  for (int k = 0; k < 3; k++)
    n->fd[k] = tu_fd(u->id, k);
  n->wake[0] = n->wake[1] = -1;
  n->res_ns = 1;
  n->have_th = 1;
  a->net.pln_open = 1;
#ifdef MDJ_TCLK_H
  app_clock_start(a);
#endif
  mdj_oc_reset(&a->au.oc, 0);
}

static void tu_end(void) {
  for (int i = 0; i < TU_UNITS; i++) {
    if (!TU[i].a)
      continue;
    mdj_deck_free(&TU[i].deck);
    free(TU[i].a->ui.deck_snap);
    free(TU[i].a);
    TU[i].a = 0;
    free(tu_grid[i].b);
    tu_grid[i].b = 0;
  }
  free(tu_beats);
  free(tu_tempos);
  free(tu_sent);
  tu_beats = 0;
  tu_tempos = 0;
  tu_sent = 0;
  tu_nbeats = tu_capbeats = 0;
  tu_ntempos = tu_captempos = 0;
  tu_nsent = tu_capsent = 0;
}

/* the units on, each deck standing on a beat, the network silent; nothing has run yet */
static void tu_start(const tu_cfg_t *c) {
  tu_end();
  tu_c = *c;
  tu_nq = 0;
  tu_nput = 0;
  memset(tu_kind, 0, sizeof tu_kind);
  memset(tu_flags, 0, sizeof tu_flags);
  memset(tu_state, 0, sizeof tu_state);
  tu_nheard = 0;
  tu_nmusic = 0;
  tu_tempo_period = 0;
  tu_now = 0;
  tu_net_off_until = 0;
  memset(tu_half, 0, sizeof tu_half);
  memset(tu_new_ip, 0, sizeof tu_new_ip);
  memset(tu_held_until, 0, sizeof tu_held_until);
  tu_cdj_next_status = tu_cdj_looked = 0;
  if (!tu_zeros) {
    size_t bytes = (size_t)TU_TRACK_FRAMES * 4;
    void *m = mmap(0, bytes, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED) {
      perror("two_units: the silent track");
      exit(99);
    }
    tu_zeros = m;
  }
  for (int i = 0; i < TU_UNITS; i++) {
    tu_unit_t *u = &TU[i];
    memset(u, 0, sizeof *u);
    u->id = i;
    u->runs = c->runs[i];
    u->clock0 = 5e6 + 4e6 * i + 1e6 * late_chance(c->seed, 1, (uint64_t)i);
    u->frame_us = 1e6 / (44100 * (1 + c->ppm[i] * 1e-6));
    u->period_us = TU_PERIOD * u->frame_us;
    u->next_period = u->period_us;
    u->next_pass = 700 + 800 * i;
    u->fire_at = -1;
    tu_cur = u;
    tu_make_app(u);
    u->piece[0].n = TU_PERIOD;
    u->npiece = 1;
    tu_put_track(u, c->bpm[i], i == 0 ? 8 : 8 + c->off_beat);
  }
#ifdef MDJ_TCLK_H
  if (c->master == TU_A63) { /* a unit before 6l: the kernel's clock as it is, never measured */
    mdj_tclk_init(&TU[0].a->net.tclk, 0, 0);
    TU[0].a->net.tclk.looked_us = INT64_MAX / 2;
  }
#endif
}

/* on to true time `seconds` */
static void tu_run(double seconds) {
  double end = seconds * 1e6;
  for (;;) {
    tu_unit_t *u = &TU[0];
    for (int i = 1; i < TU_UNITS; i++)
      if (TU[i].next_pass < u->next_pass)
        u = &TU[i];
    if (u->next_pass > end)
      break;
    tu_cur = u;
    if (u->next_pass > u->t)
      tu_spend(u, u->next_pass - u->t);
    if (u->id == 0 && tu_c.master == TU_CDJ)
      tu_cdj_pass(u);
    else
      tu_pass(u);
    tu_judge();
    tu_judge_tempo();
  }
  tu_now = end;
}

/* ---------- what a hand does ---------- */
static void tu_key(int unit, int key) {
  tu_unit_t *u = &TU[unit];
  tu_cur = u;
  pthread_mutex_lock(&u->a->dk.mx);
  act_key(u->a, key, 1, 0);
  mdj_sync_touch(&u->a->net.sync);
  pthread_mutex_unlock(&u->a->dk.mx);
}

/* one read of the jog, as the 1 ms reader hands it to the deck: its counts, and whether the platter's top is touched */
static void tu_jog(int unit, int counts, int touched) __attribute__((unused));

static void tu_jog(int unit, int counts, int touched) {
  tu_unit_t *u = &TU[unit];
  pthread_mutex_lock(&u->a->dk.mx);
  mdj_jog(&u->deck, (int16_t)counts, 1000, touched);
  mdj_deck_nudge_read(&u->deck, counts, 1000);
  pthread_mutex_unlock(&u->a->dk.mx);
}

/* the deck runs `share` faster for `seconds` (PITCH BEND's term of the rate; a jog held evenly does the same) */
static void tu_bend(int unit, double share, double seconds) {
  TU[unit].deck.bend_q16 = (int32_t)lround(share * 65536);
  tu_run(tu_now / 1e6 + seconds);
  TU[unit].deck.bend_q16 = 0;
}

/* the tempo fader from where it is to `tempo` (1 = 0 %) in `seconds` */
static void tu_fader(int unit, double tempo, double seconds) {
  app_t *a = TU[unit].a;
  double from = a->dk.fader_q16 / 65536.0, t0 = tu_now / 1e6;
  int steps = (int)(seconds * 100) + 1;
  for (int i = 1; i <= steps; i++) {
    a->dk.fader_q16 = (int32_t)lround((from + (tempo - from) * i / steps) * 65536);
    a->dk.pitch_q16 = mdj_sync_fader(&a->net.sync, a->dk.fader_q16, app_range_q16(a));
    app_set_pitch(a);
    tu_run(t0 + seconds * i / steps);
  }
}

/* the deck jumps by so many beats, as a hot cue without QUANTIZE does */
static void tu_jump(int unit, double beats) {
  tu_unit_t *u = &TU[unit];
  double to = (double)u->deck.clk.pos / 4294967296.0 + beats * u->beat_frames;
  mdj_deck_seek(&u->deck, (uint32_t)(to + 0.5));
}

/* the network carries nothing for `seconds` */
static void tu_silence(double seconds) {
  tu_net_off_until = tu_now + seconds * 1e6;
}

/* a session under way: both play, unit 0 MASTER, unit 1 in SYNC since five seconds */
static void tu_begin(const tu_cfg_t *c) {
  tu_start(c);
  tu_run(5); /* the player numbers are claimed, the units hear each other */
  TU[0].deck.clk.playing = 1;
  TU[1].deck.clk.playing = 1;
  TU[0].a->dk.pitch_q16 = 65536;
  double match = c->bpm[0] / c->bpm[1];
  TU[1].deck.clk.pitch_q16 = (int32_t)lround(match * 65536);
  mdj_clock_update_rate(&TU[1].deck.clk);
  tu_run(6);
  if (c->master != TU_CDJ)
    tu_key(0, K_MASTER);
  tu_run(7);
  tu_key(1, K_SYNC);
}

/* ---------- a test's parts, and the player's log ---------- */
static char log_path[600];

/* the log from a place on (ftell(stderr) at some moment) */
static FILE *log_from(long at) {
  fflush(stderr);
  FILE *f = fopen(log_path, "r");
  if (!f)
    exit(99);
  fseek(f, at, SEEK_SET);
  return f;
}

/* its lines that begin with this and have that in them */
static int log_count(long at, const char *start, const char *with) __attribute__((unused));

static int log_count(long at, const char *start, const char *with) {
  char line[1000];
  int n = 0;
  FILE *f = log_from(at);
  while (fgets(line, sizeof line, f))
    if (!strncmp(line, start, strlen(start)) && strstr(line, with))
      n++;
  fclose(f);
  return n;
}

typedef struct {
  const char *name;
  void (*run)(void);
} tu_part_t;

/* NAME_test WORK_DIR [PART]: the player's log goes to WORK_DIR/NAME.log; every part, or the one named */
static int tu_main(int argc, char **argv, const char *name, const tu_part_t *part, int nparts) {
  int ran = 0;
  if (argc < 2) {
    printf("usage: %s_test WORK_DIR [PART]\n", name);
    return 2;
  }
  snprintf(log_path, sizeof log_path, "%s/%s.log", argv[1], name);
  if (!freopen(log_path, "w", stderr)) {
    perror(log_path);
    return 2;
  }
  for (int i = 0; i < nparts; i++) {
    if (argc > 2 && strcmp(argv[2], part[i].name))
      continue;
    printf("[%s]\n", part[i].name);
    part[i].run();
    ran++;
  }
  if (!ran) {
    printf("no part \"%s\"\n", argv[2]);
    return 2;
  }
  return verdict();
}

/* ---------- figures ---------- */
static int tu_order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

/* the value a share p of the n values lies under (they are sorted here) */
static double tu_share(double *v, int n, double p) {
  if (!n)
    return 0;
  qsort(v, (size_t)n, sizeof *v, tu_order);
  double at = p * (n - 1);
  int i = (int)at;
  return i + 1 < n ? v[i] + (v[i + 1] - v[i]) * (at - i) : v[i];
}

typedef struct {
  int beats;
  double mean_ms, rms_ms; /* the follower's beat against the master's; its spread about that mean */
  double least_ms, most_ms;
  double sweep, worst_sweep; /* its tempo's range within 10 s, %: the median and the worst window */
  double off;                /* its tempo's largest distance from the master's, % */
} tu_fig_t;

/* what was heard between two true times, s */
static tu_fig_t tu_figures(double from, double to) {
  tu_fig_t f;
  memset(&f, 0, sizeof f);
  double sum = 0, sq = 0;
  f.least_ms = 1e9;
  f.most_ms = -1e9;
  for (int i = 0; i < tu_nbeats; i++) {
    const tu_beat_t *b = &tu_beats[i];
    if (b->t < from || b->t >= to)
      continue;
    f.beats++;
    sum += b->err_ms;
    sq += b->err_ms * b->err_ms;
    if (b->err_ms < f.least_ms)
      f.least_ms = b->err_ms;
    if (b->err_ms > f.most_ms)
      f.most_ms = b->err_ms;
  }
  if (!f.beats)
    return f;
  f.mean_ms = sum / f.beats;
  double var = sq / f.beats - f.mean_ms * f.mean_ms;
  f.rms_ms = var > 0 ? sqrt(var) : 0;
  static double sweeps[4096];
  int nw = 0;
  double lo = 1e9, hi = -1e9, window = from;
  for (int i = 0; i < tu_ntempos; i++) {
    double t = tu_tempos[i].t, off = tu_tempos[i].off;
    if (t < from || t >= to)
      continue;
    if (fabs(off) > f.off)
      f.off = fabs(off);
    if (t >= window + 10) {
      if (nw < 4096 && hi >= lo)
        sweeps[nw++] = hi - lo;
      window += 10;
      lo = 1e9;
      hi = -1e9;
    }
    if (off < lo)
      lo = off;
    if (off > hi)
      hi = off;
  }
  f.sweep = tu_share(sweeps, nw, 0.5);
  f.worst_sweep = nw ? sweeps[nw - 1] : 0;
  return f;
}

/* how late the master's beat packets left after the beat of its music was heard, ms: the value a share p of them lies
 * under */
static double __attribute__((unused)) tu_packets_late(double p) {
  static double late[4096];
  int n = 0;
  uint64_t first = tu_nmusic > 4096 ? tu_nmusic - 4096 : 0;
  for (int i = 0; i < tu_nsent && n < 4096; i++) {
    double best = 1e18;
    /* (the last second: its beats may not have been heard yet) */
    if (tu_sent[i] < tu_music[first % 4096] || tu_sent[i] > tu_now - 1e6)
      continue;
    for (uint64_t k = first; k < tu_nmusic; k++) {
      double d = tu_sent[i] - tu_music[k % 4096];
      if (fabs(d) < fabs(best))
        best = d;
    }
    late[n++] = best / 1000;
  }
  return tu_share(late, n, p);
}
#endif
