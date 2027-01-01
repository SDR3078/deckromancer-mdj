/* mirror_test.c — the S/PDIF mirror of src/common/mdj_audio.h against a model of the two cards on one simulated clock,
 * as the stock 2.6.31 kernel runs them (test player 6c, FINDINGS Addendum 80 §1; DECISIONS Q179; the cause in the main
 * tree's FINDINGS Addendum 71, from the dropout study's bench/mirror_drift_test.c, work/dropout, which this extends
 * with [5]-[7]).
 *   - The DAC card (the main output) is fed as audio_thread feeds it: a blocking write of one 256-frame period, which
 *     returns when the period interrupt has made a period of room; the thread writes WR_US after that interrupt
 *     (wake-up and render).
 *   - The S/PDIF card is the mirror, driven through mdj_mirror_open/_write/_depth/_rewind themselves (open, fcntl,
 *     fstat, ioctl and close go to the model): ALSA's rules for it — the hardware pointer moves a period at a time
 *     (mxs_pcm_pointer: the DMA's buffer address), the stream starts when start_threshold frames are queued, a period
 *     interrupt that finds every queued frame played is an xrun (stop_threshold = the buffer), a non-blocking write
 *     takes what fits, DELAY is appl - hw, REWIND gives back what is queued, PREPARE empties it; HW_REFINE refuses more
 *     periods than the card's most (8 here, 4 in [6]), and HW_PARAMS takes each interval's smallest. Its clock runs PPM
 *     away.
 *   - An S/PDIF xrun stops the stream, and the stock driver's STOP (mxs_spdif_trigger: 15 busy-waits of 1 ms,
 *     interrupts off) holds the unit FREEZE_MS: the audio thread's next write comes no earlier than FREEZE_MS + POST_MS
 *     after the xrun. If the DAC card's queue ran dry before it, that is the dropout: the DAC card xruns too (counted,
 *     then refilled as after a PREPARE).
 *   [1] the S/PDIF's clock +-78 and +-300 ppm and 0 against the DAC card's, 10 minutes at 256 x 4: no mirror xrun, no
 *       dropout, no write refused; and its start at the main output's depth plus a period (its queue after a write over
 *       its first second at most that and half a period)
 *   [2] (info) how many of the mirror's xruns take the main output with them, by the time from the freeze to the next
 *       write
 *   [3] one 12 ms hold-up of the audio thread, which the DAC alone survives: no mirror xrun; [3b] 15 ms at +-78 ppm,
 *       the level corrected most
 *   [4] the main output stepped up to 256 x 5 after a dropout (mdj_mirror_depth, as audio_thread calls it after a
 *       reopen): no mirror xrun, and the mirror after each write at least as deep as the main output
 *   [5] rewind on jumps (audio_rewind, off by default): a jump every 2 s gives back the DAC's queue down to its margin,
 *       and the mirror as much (mdj_mirror_rewind, as audio_thread calls it): once the DAC is full again the mirror
 *       holds at least as much as it, as it does without jumps, and over 10 minutes at +78 ppm no mirror xrun (before,
 *       the mirror went down to the DAC's margin and came back a period under it)
 *   [6] an S/PDIF card that refuses 8 periods: the mirror takes the main output's own geometry, 256 x 4 (not the
 *       driver's nearest, 128 x 4), kept at three periods (its buffer less one, 6b's start), and its clock's drift
 *       corrected over 10 minutes at +-78 ppm
 *   [7] no mirror (--pcm2 none, or no second card): a mirror never opened, or with no device, makes no call at all and
 *       keeps no level
 * Since 6c's follow-up (FINDINGS Addendum 80 §10; the independent check's two lows on the fallback):
 *   [6b] a card that refuses 8 periods but takes 7, 6 or 5: the mirror opened at the most it takes (256 x 7, 6, 5), its
 *        drift corrected; how
 *       10-15 ms hold-ups fare on each geometry is printed (info: the 4-period fallback corrects drift, not hold-ups)
 *   [8] a busy S/PDIF device (EBUSY): one open's ~2 s of retries in the audio thread, not one for each geometry tried
 *       (6c: two, 4 s); a device that is not there: one open, no other geometry tried
 * Built with -DMIRROR_6B against test player 6b's src/common/mdj_audio.h (work/tp6c/base) it fails: the mirror ran dry
 * every ~149 s at +78 ppm (the dropouts), [1]'s start, [3] and [4]-[6] too (13 of the 16 checks). usage: mirror_test
 * (no arguments; exit 0 = PASSED) */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <math.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sound/asound.h>
#include "check.h"

/* ---- the model of the S/PDIF card ---- */
static double T; /* the simulated clock, s */
/* the DAC card: 6 MHz / (8 x (17 + 55/8192)) (the stock kernel's divider table) */
static const double RATE_DAC = 44100.23;

typedef struct {
  int used, flags;
  unsigned period, bufsize;
  uint64_t start_thr;
  double rate;
  int state; /* 0 prepared, 1 running, 2 xrun */
  double t_start, t_checked;
  uint64_t appl;
  int nxrun;
  double xrun_at;
  int refused;
} m_pcm_t;

static m_pcm_t mp;
static double model_ppm;
static unsigned model_max_periods = 8;
static long model_calls, model_opens, model_sleeps;
static int model_errno;

static uint64_t m_played_at(double t) {
  return t <= mp.t_start ? 0 : (uint64_t)floor((t - mp.t_start) * mp.rate);
}

/* a period at a time */
static uint64_t m_hw(double t) {
  return m_played_at(t) / mp.period * mp.period;
}

/* bring the stream to time t: the first period interrupt that finds the queue played out is an xrun */
static void m_advance(double t) {
  if (mp.state != 1 || t <= mp.t_checked) {
    if (t > mp.t_checked)
      mp.t_checked = t;
    return;
  }
  /* the k-th period ends at t_start + k*period/rate; the queue (appl frames) is played out at the end of period
   * appl/period */
  uint64_t kend = (mp.appl + mp.period - 1) / mp.period; /* the interrupt at which hw reaches appl */
  double tb = mp.t_start + (double)(kend * mp.period) / mp.rate;
  if (tb <= t) {
    mp.state = 2;
    mp.nxrun++;
    mp.xrun_at = tb;
  }
  mp.t_checked = t;
}

static int m_open(const char *path, int flags, ...) {
  (void)path;
  model_calls++;
  model_opens++;
  /* (a busy or absent device) */
  if (model_errno) {
    errno = model_errno;
    return -1;
  }
  memset(&mp, 0, sizeof mp);
  mp.used = 1;
  mp.flags = flags;
  mp.rate = RATE_DAC * (1 + model_ppm * 1e-6);
  return 100;
}

/* (mdj_alsa_open's EBUSY wait: counted, not slept) */
static int m_usleep(unsigned us) {
  (void)us;
  model_sleeps++;
  return 0;
}

static int m_fstat(int fd, struct stat *st) {
  (void)fd;
  model_calls++;
  memset(st, 0, sizeof *st);
  st->st_mode = S_IFCHR | 0660;
  st->st_rdev = makedev(116, 16);
  return 0;
}

static int m_fcntl(int fd, int cmd, ...) {
  (void)fd;
  model_calls++;
  va_list ap;
  va_start(ap, cmd);
  int arg = va_arg(ap, int);
  va_end(ap);
  if (cmd == F_GETFL)
    return mp.flags;
  if (cmd == F_SETFL) {
    mp.flags = arg;
    return 0;
  }
  errno = EINVAL;
  return -1;
}

static int m_close(int fd) {
  (void)fd;
  model_calls++;
  mp.used = 0;
  return 0;
}

static int m_ioctl(int fd, unsigned long req, ...) {
  (void)fd;
  model_calls++;
  va_list ap;
  va_start(ap, req);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  m_advance(T);
  const int F = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;
  if (req == SNDRV_PCM_IOCTL_HW_REFINE) {
    struct snd_pcm_hw_params *h = arg;
    if (h->intervals[SNDRV_PCM_HW_PARAM_PERIODS - F].min > model_max_periods) {
      errno = EINVAL;
      return -1;
    }
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_DROP || req == SNDRV_PCM_IOCTL_DRAIN || req == SNDRV_PCM_IOCTL_HWSYNC)
    return 0;
  if (req == SNDRV_PCM_IOCTL_HW_PARAMS) {
    struct snd_pcm_hw_params *h = arg;
    mp.period = h->intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - F].min;
    mp.bufsize = mp.period * h->intervals[SNDRV_PCM_HW_PARAM_PERIODS - F].min;
    h->intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - F].min = mp.bufsize;
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_SW_PARAMS) {
    struct snd_pcm_sw_params *s = arg;
    mp.start_thr = s->start_threshold;
    /* (the model knows only the stop at an empty queue) */
    if (s->stop_threshold != mp.bufsize) {
      errno = EINVAL;
      return -1;
    }
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_PREPARE) {
    mp.state = 0;
    mp.appl = 0;
    mp.t_start = mp.t_checked = T;
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_DELAY) {
    if (mp.state == 2) {
      errno = EPIPE;
      return -1;
    }
    *(snd_pcm_sframes_t *)arg = (snd_pcm_sframes_t)(mp.state == 1 ? mp.appl - m_hw(T) : mp.appl);
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_REWIND) {
    snd_pcm_uframes_t *r = arg;
    if (mp.state == 2) {
      errno = EPIPE;
      return -1;
    }
    uint64_t q = mp.state == 1 ? mp.appl - m_hw(T) : mp.appl;
    if (*r > q)
      *r = (snd_pcm_uframes_t)q;
    mp.appl -= *r;
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
    struct snd_xferi *x = arg;
    if (mp.state == 2) {
      errno = EPIPE;
      return -1;
    }
    uint64_t queued = mp.state == 1 ? mp.appl - m_hw(T) : mp.appl, room = mp.bufsize - queued;
    if (!room) {
      mp.refused++;
      errno = EAGAIN;
      return -1;
    }
    uint64_t n = x->frames < room ? x->frames : room;
    mp.appl += n;
    x->result = (snd_pcm_sframes_t)n;
    if (mp.state == 0 && mp.appl >= mp.start_thr) {
      mp.state = 1;
      mp.t_start = mp.t_checked = T;
    }
    return 0;
  }
  errno = ENOTTY;
  return -1;
}

/* the stream's played position restarts from 0 at its start; appl counts from the PREPARE, so at the start appl frames
 * are queued */
#define open      m_open
#define fstat     m_fstat
#define fcntl     m_fcntl
#define ioctl     m_ioctl
#define close     m_close
#define usleep    m_usleep
#define perror(s) ((void)0)
#include "common/mdj_audio.h"
#undef open
#undef fstat
#undef fcntl
#undef ioctl
#undef close
#undef usleep
#undef perror

/* the real-audio queue of the mirror at time t, frames (what is written and not yet played) */
static double m_real(double t) {
  return mp.state == 1 ? (double)mp.appl - (t - mp.t_start) * mp.rate : (double)mp.appl;
}

/* ---- one case: the audio thread for `minutes`, the DAC card at 256 x dac_periods ---- */
typedef struct {
  int mirror_xruns, dac_xruns;
  double first_xrun_s, min_real, max_real, min_over, max_early;
  uint32_t topped, trimmed, refused;
  unsigned m_period, m_bufsize;
  long m_target;
} result_t;

static result_t run(double ppm, int dac_periods, double minutes, double post_ms, double late_at_s, double late_ms,
                    double jump_every_s) {
  /* the mirror is opened once, at the start's 256 x 4; a step-up reopens the main output only */
  const int open_periods = 4;
  const double P = 256, WR_US = 600, FREEZE_MS = 15.0;
  model_ppm = ppm;
  T = 0;
  result_t r;
  memset(&r, 0, sizeof r);
  r.first_xrun_s = -1;
  r.min_real = 1e9;
  r.max_real = -1e9;
  r.min_over = 1e9;
  r.max_early = -1e9;
  mdj_mirror_t M;
  static int16_t buf[256 * 2];
  for (int i = 0; i < 512; i++)
    buf[i] = (int16_t)(i * 37);
  /* the DAC card: full after the settle signal, its DMA from t = 0; then the mirror is opened, as audio_thread does */
  double dac_rate = RATE_DAC;
  uint64_t appl_d = (uint64_t)P * dac_periods;
  double dac_t0 = 0;
  if (mdj_mirror_open(&M, "/model/spdif", 44100, 256, (unsigned)open_periods) != 0) {
    printf("  mirror open failed\n");
    r.mirror_xruns = -1;
    return r;
  }
#ifndef MIRROR_6B
  /* as audio_thread does after a reopen */
  if (dac_periods != open_periods)
    mdj_mirror_depth(&M, (unsigned)dac_periods);
  r.m_bufsize = M.bufsize;
  r.m_target = M.target;
#endif
  r.m_period = M.period;
  int late_done = 0;
  double end = minutes * 60, next_jump = jump_every_s > 0 ? jump_every_s : 1e18, settle_until = -1;
  /* audio_thread's */
  unsigned margin = (unsigned)(P + P / 2);
  if (dac_periods > 3 && (unsigned)(dac_periods - 2) * P > margin)
    margin = (unsigned)((dac_periods - 2) * P);
  while (T < end) {
    /* the next write: when the DAC card has a period of room (its next period interrupt after the queue fell to
     * bufsize - P) */
    /* played = appl - buffer + P */
    double t_room = dac_t0 + (double)(appl_d - (uint64_t)P * dac_periods + (uint64_t)P) / dac_rate;
    double tw = t_room + WR_US * 1e-6;
    if (tw < T)
      tw = T;
    /* the audio thread held up once */
    if (!late_done && late_at_s > 0 && tw >= late_at_s) {
      late_done = 1;
      tw += late_ms * 1e-3;
    }
    /* an S/PDIF xrun before that write freezes the box FREEZE_MS (interrupts off): the write waits for it and POST_MS
     * more */
    int before = mp.nxrun;
    m_advance(tw);
    if (mp.nxrun > before) {
      double tf = mp.xrun_at + (FREEZE_MS + post_ms) * 1e-3;
      if (tw < tf)
        tw = tf;
      if (r.first_xrun_s < 0)
        r.first_xrun_s = mp.xrun_at;
    }
    /* the DAC card: played out at appl_d / rate after its start; a write after that is too late: the dropout */
    double t_dry = dac_t0 + (double)appl_d / dac_rate;
    /* (refilled at once, as after a PREPARE: the model's bookkeeping only) */
    if (tw > t_dry) {
      r.dac_xruns++;
      dac_t0 = tw;
      appl_d = 0;
    }
    T = tw;
    if (T >= next_jump) {
      /* [5] a jump with audio_rewind on: the DAC's queue back to the margin, then the mirror as much */
      next_jump += jump_every_s;
      uint64_t played = (uint64_t)floor((T - dac_t0) * dac_rate) / (uint64_t)P * (uint64_t)P,
               q = appl_d > played ? appl_d - played : 0;
      if (q > margin) {
        unsigned rew = (unsigned)(q - margin);
        appl_d -= rew;
        settle_until = T + 0.05;
#ifdef MIRROR_6B
        mdj_mirror_rewind(&M, margin); /* (6b's audio_thread: the mirror down to the DAC's margin) */
#else
        mdj_mirror_rewind(&M, rew);
#endif
      }
    }
    appl_d += (uint64_t)P;
    /* (the refill after a dropout) */
    if (appl_d < (uint64_t)P * dac_periods) {
      appl_d = (uint64_t)P * dac_periods;
    }
    mdj_mirror_write(&M, buf, 256);
    /* its first second: where it started */
    if (mp.state == 1 && T - mp.t_start <= 1.0) {
      double q = m_real(T);
      if (q > r.max_early)
        r.max_early = q;
    }
    if (mp.state == 1 && T - mp.t_start > 0.05) {
      double q = m_real(T);
      if (q < r.min_real)
        r.min_real = q;
      if (q > r.max_real)
        r.max_real = q;
      /* the mirror's queue over the DAC's */
      if (T > settle_until) {
        double qd = (double)appl_d - (T - dac_t0) * dac_rate, over = q - qd;
        if (over < r.min_over)
          r.min_over = over;
      }
    }
  }
  r.mirror_xruns = mp.nxrun;
  r.refused = (uint32_t)mp.refused;
#ifndef MIRROR_6B
  r.topped = M.topped;
  r.trimmed = M.trimmed;
#endif
  mdj_mirror_close(&M);
  return r;
}

int main(void) {
#ifdef MIRROR_6B
  printf("the mirror as test player 6b has it (its src/mdj_audio.h): expected to FAIL\n");
#else
  printf(
      "the mirror as test player 6c has it (a deeper buffer, started at the main output's depth plus a period, its level kept)\n");
#endif
  printf(
      "[1] the S/PDIF clock against the DAC card's, 10 minutes, the main output at 256 x 4 (23.2 ms), 1.5 ms after a freeze to the next write\n");
  static const double ppms[] = {78, 300, 0, -78, -300};
  double early = -1e9;
  long tgt0 = 0;
  unsigned per0 = 0;
  for (unsigned i = 0; i < sizeof ppms / sizeof *ppms; i++) {
    result_t r = run(ppms[i], 4, 10, 1.5, -1, 0, 0);
    if (r.max_early > early)
      early = r.max_early;
    tgt0 = r.m_target;
    per0 = r.m_period;
    CHECK(
        r.mirror_xruns == 0 && r.dac_xruns == 0 && r.refused == 0,
        "%+5.0f ppm: %d mirror xrun(s) (the first at %.1f s), %d dropout(s) of the main output they caused, %u mirror write(s) refused; its queue after a write %.0f-%.0f frames (%.1f-%.1f ms); %u top-up(s), %u trim(s)",
        ppms[i], r.mirror_xruns, r.first_xrun_s, r.dac_xruns, r.refused, r.min_real, r.max_real, r.min_real / 44.1,
        r.max_real / 44.1, r.topped, r.trimmed);
  }
  CHECK(
      early >= 0 && early <= (double)tgt0 + per0 / 2,
      "it starts at the main output's depth plus a period (mdj_alsa_sw's start threshold, %ld frames): its queue after a write over its first second at most %.0f frames (%.1f ms; test player 6b's start was its buffer less a period)",
      tgt0, early, early / 44.1);
  printf(
      "[2] (info) the 15 ms freeze's slack: how many of the mirror's xruns, at +78 ppm over 30 minutes, take the main output with them\n");
  for (double post = 0.5; post <= 3.01; post += 0.5) {
    result_t r = run(78, 4, 30, post, -1, 0, 0);
    printf(
        "  info %.1f ms from the freeze's end to the next write: %d mirror xrun(s), %d dropout(s) of the main output\n",
        post, r.mirror_xruns, r.dac_xruns);
  }
  printf("[3] the audio thread held up once by 12 ms at 60 s (the main output, 23.2 ms, survives that alone)\n");
  {
    result_t r = run(0, 4, 2, 1.5, 60, 12, 0);
    CHECK(
        r.mirror_xruns == 0 && r.dac_xruns == 0,
        "no drift, one 12 ms hold-up: %d mirror xrun(s), %d dropout(s) of the main output (its queue after a write at least %.1f ms)",
        r.mirror_xruns, r.dac_xruns, r.min_real / 44.1);
  }
  printf(
      "[3b] the same with the S/PDIF's clock off (its level corrected the most): a 15 ms hold-up at 300 s, which the main output survives alone\n");
  for (int i = 0; i < 2; i++) {
    double pp = i ? -78 : 78;
    result_t r = run(pp, 4, 6, 1.5, 300, 15, 0);
    CHECK(r.mirror_xruns == 0 && r.dac_xruns == 0,
          "%+.0f ppm, one 15 ms hold-up: %d mirror xrun(s), %d dropout(s) of the main output", pp, r.mirror_xruns,
          r.dac_xruns);
  }
  printf("[4] the main output stepped up to 256 x 5 (29.0 ms) after a dropout: +78 ppm, 10 minutes\n");
  {
    result_t r = run(78, 5, 10, 1.5, -1, 0, 0);
    CHECK(r.mirror_xruns == 0,
          "%d mirror xrun(s) (each a 15 ms freeze of the whole box), %d dropout(s) of the main output", r.mirror_xruns,
          r.dac_xruns);
    CHECK(
        r.min_over >= 0,
        "the mirror's level follows the step-up (mdj_mirror_depth): after each write it holds at least as much as the DAC's 256 x 5 (its least %.0f frames over)",
        r.min_over);
  }
  printf(
      "[5] rewind on jumps (audio_rewind, off by default): a jump every 2 s, the DAC's queue back to its margin (384 frames) and the mirror as much\n");
  {
    result_t r = run(78, 4, 10, 1.5, -1, 0, 2.0);
    result_t r0 = run(78, 4, 10, 1.5, -1, 0, 0);
    CHECK(
        r.min_over >= 0 && r.min_over >= r0.min_over - 2,
        "50 ms after each jump the mirror holds at least as much as the DAC again: its least %.0f frames over the DAC's queue after a write (%.1f ms; without jumps %.0f: DELAY moves a period at a time); before, it went down to the DAC's margin and came back under it",
        r.min_over, r.min_over / 44.1, r0.min_over);
    CHECK(
        r.mirror_xruns == 0 && r.dac_xruns == 0 && r.refused == 0,
        "+78 ppm, 300 jumps in 10 minutes: %d mirror xrun(s), %d dropout(s), %u write(s) refused; the mirror's queue after a write %.0f-%.0f frames",
        r.mirror_xruns, r.dac_xruns, r.refused, r.min_real, r.max_real);
  }
  printf("[6] an S/PDIF card that refuses 8 periods (at most 4): the main output's own geometry\n");
  {
    model_max_periods = 4;
    int ok_geo = 1, ok_drift = 1;
    double lo = 1e9, hi = -1e9;
    long tg = -1;
    unsigned per = 0, bs = 0;
    for (int i = 0; i < 2; i++) {
      result_t r = run(i ? -78 : 78, 4, 10, 1.5, -1, 0, 0);
      per = r.m_period;
      bs = r.m_bufsize;
      tg = r.m_target;
      if (r.m_period != 256 || r.m_bufsize != 1024 || r.m_target != 768)
        ok_geo = 0;
      if (r.mirror_xruns || r.dac_xruns || r.refused)
        ok_drift = 0;
      if (r.min_real < lo)
        lo = r.min_real;
      if (r.max_real > hi)
        hi = r.max_real;
    }
    model_max_periods = 8;
    CHECK(
        ok_geo,
        "the mirror opened at 256 x 4 (%u x %u frames), not the driver's nearest at twice the periods (128 x 4), and kept at its buffer less a period (%ld frames, test player 6b's start)",
        per, bs, tg);
    CHECK(
        ok_drift,
        "+-78 ppm over 10 minutes: no mirror xrun, no dropout, no write refused; its queue after a write %.0f-%.0f frames (%.1f-%.1f ms: test player 6b's depth, its drift corrected)",
        lo, hi, lo / 44.1, hi / 44.1);
  }
#ifndef MIRROR_6B
  printf("[6b] an S/PDIF card that refuses 8 periods but takes 7, 6 or 5 (6c's follow-up): the most it takes\n");
  {
    int ok_geo = 1, ok_drift = 1;
    char got[96] = "";
    size_t gl = 0;
    for (unsigned mx = 7; mx >= 5; mx--) {
      model_max_periods = mx;
      for (int i = 0; i < 2; i++) {
        result_t r = run(i ? -78 : 78, 4, 10, 1.5, -1, 0, 0);
        if (r.m_period != 256 || r.m_bufsize != 256 * mx || r.m_target != (long)(256 * (mx >= 6 ? 5 : 4)))
          ok_geo = 0;
        if (r.mirror_xruns || r.dac_xruns || r.refused)
          ok_drift = 0;
        if (!i)
          gl += (size_t)snprintf(got + gl, sizeof got - gl, "%s%u x %u (kept at %ld)", mx < 7 ? ", " : "", r.m_period,
                                 r.m_bufsize / 256, r.m_target);
      }
    }
    model_max_periods = 8;
    CHECK(
        ok_geo,
        "at most 7, 6, 5 periods: the mirror opened at %s, not the main output's 256 x 4 (6c as built: 256 x 4 on each)",
        got);
    CHECK(ok_drift, "+-78 ppm over 10 minutes on each: no mirror xrun, no dropout, no write refused");
    for (unsigned mx = 8; mx >= 4; mx--) {
      model_max_periods = mx;
      int bad = 0, tot = 0;
      for (int ms = 10; ms <= 15; ms++)
        for (int at = 0; at < 8; at++)
          for (int i = 0; i < 2; i++) {
            result_t r = run(i ? -78 : 78, 4, 2, 1.5, 20 + at * 11.3, ms, 0);
            bad += r.mirror_xruns || r.dac_xruns;
            tot++;
          }
      printf(
          "  info at most %u periods: one hold-up of 10-15 ms at 8 moments, +-78 ppm: %d of %d runs with a mirror xrun or a dropout\n",
          mx, bad, tot);
    }
    model_max_periods = 8;
  }
#endif
  printf("[7] no mirror (--pcm2 none, or no second card)\n");
  {
    long c0 = model_calls, o0 = model_opens;
    mdj_mirror_t M = {.fd = -1};
    static int16_t b[256 * 2];
    for (int i = 0; i < 64; i++)
      mdj_mirror_write(&M, b, 256);
    mdj_mirror_rewind(&M, 512);
    int r_open = mdj_mirror_open(&M, "", 44100, 256, 4);
#ifndef MIRROR_6B
    mdj_mirror_depth(&M, 5);
    long tgt = M.target;
#else
    long tgt = 0;
#endif
    mdj_mirror_close(&M);
    CHECK(
        model_calls == c0 && model_opens == o0 && r_open == -1 && M.fd == -1 && tgt == 0,
        "a mirror never opened: 64 writes, a rewind, an open with no device, a depth and a close make no call at all (%ld), it keeps no level (%ld)",
        model_calls - c0, tgt);
  }
#ifndef MIRROR_6B
  printf("[8] a busy S/PDIF device, and one that is not there (6c's follow-up)\n");
  {
    mdj_mirror_t M;
    long o0 = model_opens, s0 = model_sleeps;
    model_errno = EBUSY;
    int r1 = mdj_mirror_open(&M, "/model/spdif", 44100, 256, 4);
    long o1 = model_opens - o0, s1 = model_sleeps - s0;
    o0 = model_opens;
    s0 = model_sleeps;
    model_errno = ENOENT;
    int r2 = mdj_mirror_open(&M, "/model/spdif", 44100, 256, 4);
    long o2 = model_opens - o0, s2 = model_sleeps - s0;
    model_errno = 0;
    CHECK(
        r1 == -1 && o1 == 21 && s1 == 20 && r2 == -1 && o2 == 1 && s2 == 0 && M.fd == -1,
        "busy: no mirror after one open's tries (%ld opens, %ld waits of 0.1 s: ~2 s in the audio thread; 6c as built tried the 4-period fallback too, 42 and 40); not there: %ld open, %ld waits, no other geometry",
        o1, s1, o2, s2);
  }
#endif
  return verdict();
}
