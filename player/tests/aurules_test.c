/* aurules_test — the player's own audio_thread (src/dj/app_audio.h), held to ten rules on a stand-in sound card.
 *
 * The card runs dry, fails, is lost and comes back; it takes a write in part or not at all, and refuses buffers. The
 * digital output beside it does the same. Round the thread a main loop asks for other buffers, and decks jump, stop,
 * loop, come and go. All of that falls by dice, the same way each time. The clock is this test's own: 2,000 runs of
 * 20 s take some 20 s.
 *
 * After those runs comes a quarter as many with SLIP on, every other one in VINYL mode. A hot cue that is held there
 * lets go by itself, in the middle of a period, and no key has asked for it. The line [slip] says how many did.
 *
 * The track's frames say their numbers, so the sound that the card plays says by itself where the deck was. No older
 * build is needed beside it. The rules:
 *   [clock]   the output clock names the frame that the DAC plays, as the sound has it. While the DAC stands it names
 *             none
 *   [ahead]   ... and the frame that comes first behind a jump that is still queued, and when
 *   [depth]   the deck is told how much later it is heard (lead), and so is the main loop (au_lat_frames,
 *             au_periods_now): by the buffer that the card has now
 *   [left]    a jump that was timed for the queue as it is takes nothing back from it (jump_soft: BEAT SYNC's, and
 *             those that waited for their place in the beat)
 *   [mute]    after a failure and after an underrun the outputs are muted before the next sound. They are live again
 *             after 0.3 s of clean sound, and not before. At the end they are muted
 *   [repair]  a card that was opened again gets its DAC repaired before it gets sound
 *   [opened]  a card that plays is opened again once for each time that the main loop asks, and never by itself
 *   [idle]    after two writes that took nothing no third one comes without a sleep between them
 *   [mirror]  what a jump takes back from the DAC's queue is taken back from the digital output's too
 *   [lost]    the main loop is told that there is no sound, and that it is back
 * FINDINGS Addendum 108 §13.
 *
 *   usage: aurules_test [RUNS [FIRST [say]]]   a line a rule; the exit code is 1 when one was broken.
 *                                              (SLIP_RUNS + n: the n-th with SLIP on.)
 *                                              With `say` every write and every jump is told, for one run by itself */
#define _GNU_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <sound/asound.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

/* ---- the time, us ---- */
static double t_now;

static int64_t mdj_now_us(void) {
  return (int64_t)t_now;
}

#define MDJ_CLOCK_H

static int card_ioctl(int fd, unsigned long what, ...);
static int card_open(const char *path, int flags, ...);
static int card_close(int fd);
static int card_fcntl(int fd, int cmd, ...);
static int card_fstat(int fd, struct stat *st);
static int thread_sleeps(useconds_t us);

static int not_asked(pthread_t t, int p, const struct sched_param *s) {
  (void)t;
  (void)p;
  (void)s;
  return 0;
}

#define ioctl(...)                     card_ioctl(__VA_ARGS__)
#define open(...)                      card_open(__VA_ARGS__)
#define close(fd)                      card_close(fd)
#define fcntl(...)                     card_fcntl(__VA_ARGS__)
#define fstat(fd, st)                  card_fstat(fd, st)
#define usleep(us)                     thread_sleeps(us)
#define pthread_setschedparam(t, p, s) not_asked(t, p, s)
#define main                           mdj_player_main
#include "../src/mdj_player.c"
#undef main
#undef ioctl
#undef open
#undef close
#undef fcntl
#undef fstat
#undef usleep
#include "check.h"

/* ---- the dice: one for the card, one for those round the thread ---- */
static uint64_t card_die, others_die;

static uint32_t die(uint64_t *r, uint32_t n) {
  *r = *r * 6364136223846793005ull + 1442695040888963407ull;
  uint64_t x = *r;
  x = (x ^ x >> 33) * 0xff51afd7ed558ccdull;
  return (uint32_t)((x ^ x >> 33) % n);
}

static int one_in(uint64_t *r, uint32_t n) {
  return !die(r, n);
}

/* ---- the rules ---- */
enum { CLOCK, AHEAD, DEPTH, LEFT, MUTE, REPAIR, OPENED, IDLE, MIRROR, LOST, RULES };

static const char *const RULE[RULES] = {"clock",  "ahead",  "depth", "left",   "mute",
                                        "repair", "opened", "idle",  "mirror", "lost"};
static long asked[RULES], broken[RULES], run_now;
static char first[RULES][200];

__attribute__((format(printf, 3, 4))) static void rule(int r, int holds, const char *fmt, ...) {
  asked[r]++;
  if (holds || broken[r]++)
    return;
  const int n = snprintf(first[r], sizeof first[r], "run %ld at %.3f s: ", run_now, t_now / 1e6);
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(first[r] + n, sizeof first[r] - (size_t)n, fmt, ap);
  va_end(ap);
}

/* ---- the track, whose frames say their number ---- */
enum { FRAMES = 44100 * 60, BEAT = 21000 };

static int16_t track[FRAMES * 2];
static mdj_beat_t beats[FRAMES / BEAT];

static void name_frames(void) {
  for (uint32_t f = 0; f < FRAMES; f++) {
    track[f * 2] = (int16_t)(4096 + (f & 8191));
    track[f * 2 + 1] = (int16_t)(4096 + (f >> 13));
  }
  for (uint32_t i = 0; i < FRAMES / BEAT; i++)
    beats[i] = (mdj_beat_t){.frame = i * BEAT, .bpm100 = 12600, .beat = (uint8_t)(i % 4 + 1)};
}

/* ---- the cards: 0 the DAC's, 1 the digital output's ---- */
enum { NEW, READY, RUNS, DRY };

typedef struct {
  int used, which, state, flags, flags_now;
  unsigned period, buffer, start;
  double since;    /* when it began to play */
  int64_t written; /* since then, and before it */
} card_t;

static card_t cards[8];
/* what this run has in store: when each of the two is lost, and the most periods that it takes; when one underrun
 * follows the other; does a call fail now and then */
static double lost_from[2], lost_to[2], storm_from, storm_to;
static unsigned most_periods[2];
static int faults;
static int say; /* tell every write and every jump */

/* what the DAC's card was given, by its number: the last of it */
enum { KEPT = 1 << 16 };

static int16_t kept[KEPT * 2];
static int64_t given;
/* what the thread has to do before its next sound: mute the outputs, repair the DAC, take so many frames back from the
 * digital output too */
static int owes_mute, owes_repair;
static unsigned owes_back;
/* may it open the card again? When the main loop has asked for another buffer (wish), when the card has failed, or has
 * run dry with the outputs muted (ill), and while it has not played since it was opened. And has the main loop to be
 * told that there is no sound (failed)? */
static int wish, ill, has_sound, failed;
static int muted;        /* the outputs, as switched */
static int64_t clean;    /* frames written since the last underrun or failure */
static int took_nothing; /* so many writes in a row */
static int slept;        /* since the last write */
static int not_said;     /* the DAC's card has not said how much it still has: the clock knows the last period later */
static app_t *A;
static void others(void);
static void asks_the_clock(void);

static card_t *card_of(int fd) {
  return fd >= 700 && fd < 708 && cards[fd - 700].used ? &cards[fd - 700] : 0;
}

static card_t *card_now(int which) {
  for (int i = 0; i < 8; i++)
    if (cards[i].used && cards[i].which == which)
      return &cards[i];
  return 0;
}

/* the frames that wait in its queue */
static int64_t level(card_t *c) {
  if (c->state == READY)
    return c->written;
  if (c->state != RUNS)
    return 0;
  const double rate = c->which ? 44100 * 1.00008 : 44100;
  const int64_t left = c->written - (int64_t)((t_now - c->since) * rate / 1e6);
  if (left > 0)
    return left;
  c->state = DRY;
  return 0;
}

static int is_lost(int which) {
  return t_now >= lost_from[which] && t_now < lost_to[which];
}

static int fail_with(int e) {
  errno = e;
  return -1;
}

static int card_open(const char *path, int flags, ...) {
  const int which = strstr(path, "C1D0") != 0;
  if (A->au.run && !which) {
    rule(OPENED, wish || ill || !has_sound,
         "the card played, nobody had asked for another buffer, and it was opened again");
    if (failed)
      rule(LOST, A->au.au_lost == 1, "it has failed, and the main loop is not told");
    if (has_sound) /* (one attempt may open it more often: with the new buffer and the old one, and while it is busy. A
                      wish that comes meanwhile is the next one's) */
      wish = has_sound = 0;
  }
  others();
  t_now += 50 + die(&card_die, 300);
  if (is_lost(which) || (faults && one_in(&card_die, 40)))
    return fail_with(die(&card_die, 2) ? ENODEV : EBUSY);
  for (int i = 0; i < 8; i++)
    if (!cards[i].used) {
      cards[i] = (card_t){.used = 1, .which = which, .flags = flags, .flags_now = flags};
      if (!which && A->au.run) {
        owes_repair = 1;
        took_nothing = 0;
      }
      return 700 + i;
    }
  return fail_with(EMFILE);
}

static int card_close(int fd) {
  card_t *c = card_of(fd);
  if (c)
    c->used = 0;
  return 0;
}

static int card_fstat(int fd, struct stat *st) {
  memset(st, 0, sizeof *st);
  st->st_mode = S_IFCHR | 0660;
  st->st_rdev = makedev(116, (unsigned)(fd - 700));
  return 0;
}

static int card_fcntl(int fd, int cmd, ...) {
  va_list ap;
  va_start(ap, cmd);
  const int flags = va_arg(ap, int);
  va_end(ap);
  card_t *c = card_of(fd);
  if (!c)
    return fail_with(EBADF);
  if (cmd == F_GETFL)
    return c->flags;
  c->flags = flags;
  return 0;
}

static int thread_sleeps(useconds_t us) {
  slept = 1;
  for (const double until = t_now + us; t_now < until; t_now += 1000)
    others();
  return 0;
}

static struct snd_interval *number(struct snd_pcm_hw_params *h, int k) {
  return &h->intervals[k - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static int card_params(card_t *c, struct snd_pcm_hw_params *h, int set) {
  const unsigned period = number(h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min,
                 periods = number(h, SNDRV_PCM_HW_PARAM_PERIODS)->min;
  if (periods > most_periods[c->which] || (faults && one_in(&card_die, 80)))
    return fail_with(EINVAL);
  if (!set)
    return 0;
  c->period = period;
  c->buffer = period * periods;
  number(h, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min = c->buffer;
  number(h, SNDRV_PCM_HW_PARAM_RATE)->min = 44100;
  return 0;
}

/* the outputs' switches */
static int switched(unsigned long what, unsigned long arg) {
  if (what == MDJ_IOCTL_DAC_FIX)
    owes_repair = 0;
  if (what != MDJ_IOCTL_EXT_MUTE)
    return 0;
  if (!arg && muted) {
    rule(MUTE, clean >= 13230, "live after %lld clean frames", (long long)clean);
    rule(LOST, A->au.au_lost == 0, "the outputs are live, and the main loop is still told that there is no sound");
    ill = failed = 0;
  }
  muted = arg != 0;
  owes_mute &= !muted;
  return 0;
}

/* is this the power-up signal, 64 writes of it? Both sides are the same there, and not silent. Once it has got through
 * it does not come again */
static int signal_writes;

static int is_signal(const int16_t *b, int64_t n) {
  if (signal_writes >= 64)
    return 0;
  for (int64_t i = 0; i < n; i++)
    if (b[i * 2] != b[i * 2 + 1])
      return 0;
  return b[0] != 0;
}

static int card_write(card_t *c, struct snd_xferi *x) {
  const int64_t n = (int64_t)x->frames;
  const int dac = !c->which;
  if (say && dac)
    printf("%.6f write %lld (%d %d), queued %lld, state %d, signal %d, nothing %d, ill %d failed %d told %d muted %d\n",
           t_now / 1e6, (long long)n, ((int16_t *)x->buf)[0], ((int16_t *)x->buf)[1], (long long)level(c), c->state,
           signal_writes, took_nothing, ill, failed, A->au.au_lost, muted);
  if (dac) {
    const int16_t *b = x->buf;
    if (!is_signal(b, n)) {
      const mdj_deck_t *d = A->dk.deck;
      if (d)
        rule(DEPTH, d->lead == c->buffer + c->period / 2, "the deck is told %u frames, the buffer has %u of %u",
             d->lead, c->buffer, c->period);
      rule(DEPTH,
           A->au.au_lat_frames == c->buffer + c->period / 2 && (unsigned)A->au.au_periods_now * c->period == c->buffer,
           "the main loop is told %u frames and %d periods, the buffer has %u of %u", A->au.au_lat_frames,
           A->au.au_periods_now, c->buffer, c->period);
    }
    others();
    /* the render's time; now and then the thread is held up */
    t_now += one_in(&card_die, 900) ? 5000 + die(&card_die, 60000) : 100 + die(&card_die, 900);
    rule(MUTE, !owes_mute || !A->ui.have_out, "sound after a failure, and the outputs are live");
    rule(REPAIR, !owes_repair, "sound, and the DAC was not repaired after the opening");
    rule(IDLE, took_nothing < 2 || slept, "a third write after two that took nothing, and no sleep between");
    rule(MIRROR, !owes_back, "%u frames taken back from the DAC's queue, none from the digital output's", owes_back);
    owes_back = 0;
    slept = 0;
  }
  int64_t queued = level(c), takes = n;
  int e = 0;
  const int signal = dac && is_signal(x->buf, n);
  if (is_lost(c->which))
    e = ENODEV;
  else if (c->state == DRY || (dac && t_now >= storm_from && t_now < storm_to && one_in(&card_die, 3)))
    e = EPIPE;
  else if (c->state == NEW)
    e = EBADFD;
  else if (faults && one_in(&card_die, 600))
    e = (int[]){EINTR, EAGAIN, EIO}[die(&card_die, 3)];
  else if (queued + n > c->buffer) {
    if (c->flags_now & O_NONBLOCK)
      e = EAGAIN;
    else
      t_now += (double)(queued + n - c->buffer) * 1e6 / 44100 + die(&card_die, 150); /* it waits for room */
  }
  if (!e && dac && faults && one_in(&card_die, 500))
    takes = die(&card_die, 2) ? n / 2 : 0;
  if (e == EPIPE)
    c->state = DRY;
  if (dac) {
    took_nothing = (e || !takes) && !signal ? took_nothing + 1 : 0;
    if (e && signal) {
      ill = 1;
      failed |= e != EPIPE;
      signal_writes = e == EPIPE ? signal_writes + 1 : 0; /* (an underrun does not end it) */
    }
    if (e && e != EINTR && e != EAGAIN) {
      clean = 0;
      owes_mute = !muted;
      failed |= e != EPIPE;
      ill |= e != EPIPE || muted;
    }
  }
  if (e)
    return fail_with(e);
  if (dac) {
    const int16_t *b = x->buf;
    if (is_signal(b, n))
      signal_writes = b[0] == INT16_MAX && b[n * 2 - 1] == INT16_MAX && !signal_writes ? 1 : signal_writes + 1;
    for (int64_t i = 0; i < takes; i++)
      memcpy(&kept[(given + i) % KEPT * 2], &b[i * 2], 4);
    given += takes;
    clean += takes;
    has_sound = 1;
  }
  c->written += takes;
  if (c->state == READY && c->written >= c->start) {
    c->state = RUNS;
    c->since = t_now;
  }
  x->result = takes;
  return 0;
}

static int card_ioctl(int fd, unsigned long what, ...) {
  va_list ap;
  va_start(ap, what);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  if (fd == 900)
    return switched(what, (unsigned long)arg);
  card_t *c = card_of(fd);
  if (!c)
    return fail_with(EBADF);
  switch (what) {
  case SNDRV_PCM_IOCTL_HW_REFINE:
    return card_params(c, arg, 0);
  case SNDRV_PCM_IOCTL_HW_PARAMS:
    return card_params(c, arg, 1);
  case SNDRV_PCM_IOCTL_SW_PARAMS:
    c->start = (unsigned)((struct snd_pcm_sw_params *)arg)->start_threshold;
    return 0;
  case SNDRV_PCM_IOCTL_PREPARE:
    if (is_lost(c->which) || (faults && one_in(&card_die, 80))) {
      if (!c->which) {
        ill = 1;
        failed |= c->state == DRY; /* (else it is being opened: the thread tries the old buffer at once) */
      }
      return fail_with(ENODEV);
    }
    c->state = READY;
    c->written = 0;
    c->flags_now = c->flags;
    return 0;
  case SNDRV_PCM_IOCTL_DELAY:
    t_now += 2;
    if (!c->which)
      not_said = 1;
    if (c->state == DRY || c->state == NEW || is_lost(c->which) || (faults && one_in(&card_die, 300)))
      return fail_with(EPIPE);
    if (!c->which)
      not_said = 0;
    *(snd_pcm_sframes_t *)arg = level(c);
    return 0;
  case SNDRV_PCM_IOCTL_REWIND: {
    const int64_t there = level(c), wanted = (int64_t)*(snd_pcm_uframes_t *)arg;
    int64_t back = wanted < there - 64 ? wanted : there - 64;
    if (c->state != RUNS || back <= 0)
      return fail_with(EBADFD);
    if (one_in(&card_die, 12))
      back = back / 2 + 1;
    c->written -= back;
    if (c->which)
      owes_back = 0;
    else {
      rule(LEFT, A->dk.deck && !A->dk.deck->jump_soft,
           "%lld frames taken back for a jump that was timed for the queue as it is", (long long)back);
      given -= back;
      card_t *mirror = card_now(1);
      if (mirror && mirror->state == RUNS && level(mirror) > (int64_t)mirror->period + 8 && !faults && !is_lost(1))
        owes_back = (unsigned)back;
    }
    *(snd_pcm_uframes_t *)arg = (snd_pcm_uframes_t)back;
    return 0;
  }
  case SNDRV_PCM_IOCTL_WRITEI_FRAMES:
    return card_write(c, arg);
  }
  return 0; /* (HWSYNC, DROP: taken. After a DROP comes the close) */
}

/* ---- the frame that a place in the DAC's queue plays, `later` frames from the one at the DAC now: -1 where the sound
 * does not say it (silence, a soft edge, or nothing is there yet) ---- */
static int64_t plays(int64_t queued, int64_t later) {
  const int64_t at = given - queued + later;
  if (later < 0 || later + 3 > queued || at < 0 || at + KEPT < given)
    return -1;
  int64_t frame = -1;
  for (int i = 0; i < 3; i++) { /* (three in a row, each the next one) */
    const int16_t *k = &kept[(at + i) % KEPT * 2];
    const int low = k[0] - 4096, high = k[1] - 4096;
    if (low < 0 || low > 8191 || high < 0 || high > FRAMES >> 13)
      return -1;
    const int64_t f = (int64_t)high << 13 | low;
    if (i && f != frame + i)
      return -1;
    if (!i)
      frame = f;
  }
  return frame;
}

/* what the clock says is what is played. (Past a loop's end it is the place in the loop, and so does everybody read it
 * who asks: app_pl_next_beat, app_dac_pos_at. The DJ may have left that loop, or changed it, while its sound was still
 * queued) */
static double loop_was; /* when it was last there, us */
static int64_t loop_long;

static int is_there(int64_t played, int64_t said) {
  const int64_t off = llabs(played - said);
  const int64_t beside = loop_long ? off % loop_long : off;
  return off <= 3 || (loop_long && t_now - loop_was < 200000 &&
                      (beside <= 16 || loop_long - beside <= 16)); /* (16 frames: a loop pressed behind its end) */
}

static void asks_the_clock(void) {
  card_t *c = card_now(0);
  if (!c || !A->au.oc_on || !A->dk.deck || is_lost(0))
    return;
  mdj_oc_seg_t s[3];
  const int n = mdj_oc_segments(&A->au.oc, mdj_now_us(), 44100, s);
  if (n && c->state == READY && t_now > 600000) /* (an underrun in the last of the power-up signal aside) */
    rule(CLOCK, 0, "the DAC does not play yet, and the clock names the frame %u", s[0].pos);
  const int64_t queued = level(c);
  if (!n || c->state != RUNS || s[0].gen != A->dk.oc_gen)
    return;
  const int64_t here = plays(queued, 0);
  if (say)
    printf("%.6f queued %lld here %lld; clock n %d: %u sf %d len %lld | %u len %lld | %u\n", t_now / 1e6,
           (long long)queued, (long long)here, n, s[0].pos, s[0].sf, (long long)s[0].len, n > 1 ? s[1].pos : 0,
           n > 1 ? (long long)s[1].len : 0, n > 2 ? s[2].pos : 0);
  if (here >= 0 && s[0].sf == 65536)
    rule(CLOCK, is_there(here, s[0].pos), "the DAC plays the frame %lld, the clock says %u", (long long)here, s[0].pos);
  /* behind the first jump that is queued, 300 frames on: past its soft edge */
  if (t_now - loop_was <
      200000) /* (a loop pressed behind its end folds the deck into it: the clock tells that a period later) */
    return;
  if (n < 2 || s[1].sf != 65536 || s[1].gen != A->dk.oc_gen || (s[1].len >= 0 && s[1].len < 310) || not_said)
    return;
  const int64_t there = plays(queued, s[0].len + 300);
  if (there >= 0)
    rule(AHEAD, is_there(there, (int64_t)s[1].pos + 300),
         "in %lld frames the DAC plays the frame %lld, the clock says %u", (long long)s[0].len, (long long)there - 300,
         s[1].pos);
}

/* ---- those round the thread ---- */
enum { SLIP_RUNS = 1000000 };

static mdj_deck_t deck[2];
static int which_deck, no_deck_for;
static int slip;       /* this run's decks have SLIP on, 2: in VINYL mode */
static int pad_was;    /* the hot cue whose button was held in it, as others() last looked */
static long by_itself; /* so many have let go without a key */
static double ends_at, next_pass, next_wish;

static void deck_comes(void) {
  mdj_deck_t *d = &deck[which_deck ^= die(&others_die, 2)]; /* (at the old one's place, or at another) */
  if (d->clk.src_frames)
    mdj_deck_free(d);
  memset(d, 0, sizeof *d);
  mdj_deck_init(d, track, FRAMES, 44100, (mdj_grid_t){beats, FRAMES / BEAT});
  d->quantize = one_in(&others_die, 2);
  d->hot[0] = 30 * BEAT;
  d->hot[1] = 50 * BEAT + 7000;
  mdj_clock_seek(&d->clk, (5 + die(&others_die, 40)) * BEAT + die(&others_die, BEAT));
  mdj_clock_update_rate(&d->clk);
  d->clk.playing = !one_in(&others_die, 6);
  d->slip = slip != 0;
  d->vinyl = slip == 2;
  A->dk.deck = d;
  A->dk.oc_gen++;
}

static void a_hand(mdj_deck_t *d) {
  const uint32_t at = mdj_pos(d);
  const uint32_t what = die(&others_die, 8);
  if (say)
    printf("%.3f hand %u at %u, playing %d loop %d\n", t_now / 1e6, what, at, d->clk.playing, d->loop_active);
  switch (what) {
  case 0:
    mdj_beat_jump(d, die(&others_die, 2) ? 4 : -4);
    break;
  case 1:
    if (!d->loop_active)
      mdj_deck_seek(d, (3 + die(&others_die, 60)) * BEAT);
    break;
  case 2:
    mdj_play_pause(d);
    break;
  case 3:
    mdj_auto_loop(d, die(&others_die, 2) ? 1 : -4);
    break;
  case 4:
    if (d->loop_active)
      mdj_loop_leave(d);
    break;
  case 5:
    if (d->clk.playing && !d->loop_active && at + 30000 < FRAMES)
      mdj_deck_skip(d, at + 9000, 9000);
    break; /* (BEAT SYNC's) */
  case 6:
    mdj_hot_press(d, (int)die(&others_die, 2), 0);
    break;
  case 7:
    mdj_hot_release(d, (int)die(&others_die, 2));
    break;
  }
}

static void others(void) {
  static int inside;
  if (inside)
    return;
  inside = 1;
  if (t_now >= ends_at)
    MDJ_STORE(A->au.run, 0);
  if (A->dk.deck && A->dk.deck->loop_active) {
    loop_was = t_now;
    loop_long = 5250; /* (the shortest one here, a quarter of a beat; the others are as many of them) */
  }
  asks_the_clock();
  if (A->dk.deck && pad_was && !A->dk.deck->slip_pad)
    by_itself++;
  if (A->dk.deck && one_in(&others_die, 40))
    a_hand(A->dk.deck);
  if (one_in(&others_die, 60)) {
    A->dk.ev_seq++;
    A->dk.ev_t_us = mdj_now_us() - (int64_t)die(&others_die, 9000);
    A->dk.ev_key = K_HOT1;
  }
  if (A->dk.deck && one_in(&others_die, 700)) {
    A->dk.deck = 0;
    A->dk.oc_gen++;
    no_deck_for = (int)die(&others_die, 40);
  }
  if (!A->dk.deck && no_deck_for-- <= 0)
    deck_comes();
  pad_was = A->dk.deck ? A->dk.deck->slip_pad : 0;
  if (one_in(&others_die, 900))
    A->cfg.set.audio_rewind = !A->cfg.set.audio_rewind;
  if (t_now >= next_wish) { /* another buffer */
    next_wish = t_now + 1500000 + die(&others_die, 6000000);
    MDJ_STORE(A->au.au_periods_want, 2 + (int)die(&others_die, 7));
    wish = 1;
  }
  if (t_now >= next_pass) { /* the main loop's own part */
    next_pass = t_now + 8000;
    const int had = A->au.au_periods_want;
    app_au_take();
    app_audio_step(A, mdj_now_us());
    app_au_lost_show(A);
    wish |= A->au.au_periods_want != had;
  }
  inside = 0;
}

static void one_run(long n) {
  run_now = n;
  slip = n >= SLIP_RUNS ? 1 + (int)(n & 1) : 0;
  pad_was = not_said = 0;
  card_die = (uint64_t)n * 0x9e3779b97f4a7c15ull + 3;
  others_die = (uint64_t)n * 0xc2b2ae3d27d4eb4full + 9;
  t_now = 0;
  given = clean = signal_writes = 0;
  muted = 1;
  owes_mute = owes_repair = wish = has_sound = ill = failed = took_nothing = slept = faults = 0;
  owes_back = 0;
  memset(cards, 0, sizeof cards);
  most_periods[0] = most_periods[1] = 16;
  lost_from[0] = lost_to[0] = lost_from[1] = lost_to[1] = storm_from = storm_to = -1;
  A = calloc(1, sizeof *A);
  if (!A)
    exit(99);
  pthread_mutex_init(&A->dk.mx, 0);
  mdj_settings_defaults(&A->cfg.set);
  A->cfg.set.audio_period = (int[]){256, 256, 128, 512}[die(&others_die, 4)];
  A->cfg.set.audio_periods = 2 + (int)die(&others_die, 6);
  A->cfg.set.audio_rewind = one_in(&others_die, 2);
  A->au.oc_on = 1;
  A->ui.have_out = 1;
  A->ui.out.keyb_fd = 900;
  g_mirror.fd = g_alsa.fd = -1;
  snprintf(g_pcm, sizeof g_pcm, "/dev/snd/pcmC0D0p");
  snprintf(g_pcm2, sizeof g_pcm2, "%s", one_in(&others_die, 4) ? "none" : "/dev/snd/pcmC1D0p");
  next_pass = 0;
  next_wish = 1e6 + die(&others_die, 5000000);
  no_deck_for = 0;
  loop_was = loop_long = 0;
  ends_at = 1e12;
  deck_comes();
  if (mdj_alsa_open(&g_alsa, g_pcm, 44100, (unsigned)A->cfg.set.audio_period, (unsigned)A->cfg.set.audio_periods) < 0)
    exit(98);
  /* of four runs one has a card that is always well; in one the calls fail now and then, and the card is lost for a
   * while; in one it is only lost; and in one it runs dry again and again, and refuses larger buffers */
  faults = n % 4 == 1;
  if (n % 4 == 2 || n % 4 == 1) {
    lost_from[0] = die(&card_die, 12000000);
    lost_to[0] = lost_from[0] + (double[]){3000, 400000, 2500000}[die(&card_die, 3)];
    lost_from[1] = die(&card_die, 12000000);
    lost_to[1] = lost_from[1] + die(&card_die, 2000000);
  }
  if (n % 4 == 3) {
    storm_from = die(&card_die, 12000000);
    storm_to = storm_from + die(&card_die, 5000000);
    most_periods[0] = (unsigned)A->cfg.set.audio_periods + die(&card_die, 3); /* (what it has now it can always have) */
  }
  ends_at = 20e6;
  MDJ_STORE(A->au.run, 1);
  audio_thread(A);
  app_au_take();
  rule(MUTE, muted, "the thread has ended, and the outputs are live");
  rule(MIRROR, !card_now(1), "the thread has ended, and the digital output is still open");
  free(A);
}

int main(int argc, char **argv) {
  const long runs = argc > 1 ? atol(argv[1]) : 400, from = argc > 2 ? atol(argv[2]) : 0;
  say = argc > 3;
  if (!say && !freopen("/dev/null", "w", stderr))
    return 99;
  name_frames();
  for (long n = from; n < from + runs; n++)
    one_run(n);
  for (long n = 0; n < runs / 4; n++)
    one_run(SLIP_RUNS + from + n);
  for (int r = 0; r < RULES; r++) {
    char was_broken[260] = "";
    if (broken[r])
      snprintf(was_broken, sizeof was_broken, ", broken %ld times; first: %.200s", broken[r], first[r]);
    CHECK(asked[r] && !broken[r], "[%s] asked %ld times%s", RULE[r], asked[r], was_broken);
  }
  if (runs >= 4)
    CHECK(by_itself, "[slip] %ld hot cues held in SLIP have let go by themselves", by_itself);
  return verdict();
}
