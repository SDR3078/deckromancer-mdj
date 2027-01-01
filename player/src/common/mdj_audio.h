/* mdj_audio.h — the sound card through the kernel's own PCM ioctls: which card is the DAC, open, write and rewind it,
 * the second output, the power-up.
 *
 * Why without alsa-lib: the unit's libasound is linked against glibc 2.5, and the player is static with musl. The
 * kernel's interface (/dev/snd/pcmC?D0p, SNDRV_PCM_IOCTL_*) has been the same from 2.6 on, and there is no plugin layer
 * in the way.
 *
 * Which card: the stock app opens "hw:1,0" first and takes it for the DAC, for the i.MX23's DAC-error fix and the power
 * of the headphone amplifier go with it. Then it opens "hw:0,0" too and plays to both: the second one is the digital
 * out. mdj_alsa_pick() reads /proc/asound/cards. A card whose line says dac, adc, devb, codec or audioout is the DAC;
 * one that says spdif or usb is not. Of two cards with other names it takes card 1, as the stock app does; a single
 * card is the one. The other card, if there is one, becomes the mirror: it is opened non-blocking and gets the same
 * periods, and it can never hold the audio thread up. --pcm and --pcm2 name others.
 *
 * Power-up, as the stock app does it (read in cdmp_next): ext-mute on, open, the DAC fix, the "settle" signal, silence,
 * ext-mute off. The settle signal is 8192 frames of +32767, then a straight ramp down to 0 over 8191 frames, 371 ms in
 * all, in 64 chunks of 256. After the 31st chunk come "audio out enabled", which powers the amplifier, and "tied to
 * bias", which lets go of the hold to ground. mdj_alsa_settle() plays it. mdj_mute_t times the ext-mute: live after 0.3
 * s of clean output, muted again at an xrun, as in the stock app.
 *
 * The main thread picks the cards and opens the DAC's once; all the rest is the audio thread's (app_audio.h). FINDINGS
 * Addendum 38 */
#ifndef MDJ_AUDIO_H
#define MDJ_AUDIO_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sound/asound.h>
#include "mdj_devguard.h" /* --pcm and --pcm2 may name any node */
#include "mdj_thread.h"   /* MDJ_LOAD, MDJ_STORE */
/* how this code says something: stderr, but for the player, which defines MDJ_AUDIO_SAY before it includes this. A line
 * that the audio thread makes then goes to the main loop through mdj_aulog.h (app_au_say in app_audio.h), for that
 * thread never prints (SAFETY D5). MDJ_AUDIO_ERR is perror's text, "WHAT: why" */
#ifndef MDJ_AUDIO_SAY
#define MDJ_AUDIO_SAY(...) fprintf(stderr, __VA_ARGS__)
#endif
#define MDJ_AUDIO_ERR(what) MDJ_AUDIO_SAY("%s: %s\n", (what), strerror(errno))

/* ---- raw ALSA PCM ---- */
typedef struct {
  int fd;
  unsigned rate;
  unsigned period, bufsize;
  int running;
  uint32_t xruns;
} mdj_alsa_t;

/* helpers for the hw_params mask/interval API */
static inline void hw_mask_set(struct snd_pcm_hw_params *p, int idx, unsigned bit) {
  struct snd_mask *m = &p->masks[idx - SNDRV_PCM_HW_PARAM_FIRST_MASK];
  memset(m, 0, sizeof *m);
  m->bits[bit >> 5] |= 1u << (bit & 31);
}

static inline void hw_interval_set(struct snd_pcm_hw_params *p, int idx, unsigned min, unsigned max) {
  struct snd_interval *i = &p->intervals[idx - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
  i->min = min;
  i->max = max;
  i->integer = 1;
  i->openmin = i->openmax = 0;
  i->empty = 0;
}

static inline unsigned hw_interval_get(struct snd_pcm_hw_params *p, int idx) {
  return p->intervals[idx - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min;
}

static inline void mdj_alsa_hw_any(struct snd_pcm_hw_params *hw, unsigned rate, unsigned pmin, unsigned pmax,
                                   unsigned nmin, unsigned nmax) {
  memset(hw, 0, sizeof *hw);
  /* "any": all masks full, all intervals [0,UINT_MAX] */
  for (int i = SNDRV_PCM_HW_PARAM_FIRST_MASK; i <= SNDRV_PCM_HW_PARAM_LAST_MASK; i++) {
    struct snd_mask *m = &hw->masks[i - SNDRV_PCM_HW_PARAM_FIRST_MASK];
    memset(m, 0xff, sizeof *m);
  }
  for (int i = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; i <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; i++) {
    struct snd_interval *iv = &hw->intervals[i - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
    iv->min = 0;
    iv->max = ~0u;
  }
  hw->rmask = ~0u;
  hw->cmask = 0;
  hw->info = 0;
  hw_mask_set(hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
  hw_mask_set(hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
  hw_mask_set(hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
  hw_interval_set(hw, SNDRV_PCM_HW_PARAM_CHANNELS, 2, 2);
  hw_interval_set(hw, SNDRV_PCM_HW_PARAM_RATE, rate, rate);
  hw_interval_set(hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, pmin, pmax);
  hw_interval_set(hw, SNDRV_PCM_HW_PARAM_PERIODS, nmin, nmax);
}

/* the software parameters: the writer wakes for a period of room, the stream starts once `start` frames are queued, and
 * it stops (an xrun) when the queue is empty. The mirror starts at its own depth (mdj_mirror_open) */
static inline int mdj_alsa_sw(mdj_alsa_t *a, unsigned start) {
  struct snd_pcm_sw_params sw;
  memset(&sw, 0, sizeof sw);
  sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
  sw.period_step = 1;
  sw.sleep_min = 0;
  sw.avail_min = a->period;
  sw.start_threshold = start;
  sw.stop_threshold = a->bufsize;
  sw.silence_threshold = 0;
  sw.silence_size = 0;
  sw.boundary = a->bufsize;
  while (sw.boundary * 2 <= 0x7fffffffu / 2)
    sw.boundary *= 2;
  return ioctl(a->fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw);
}

static inline int mdj_alsa_open(mdj_alsa_t *a, const char *dev, unsigned rate, unsigned period_frames,
                                unsigned nperiods) {
  memset(a, 0, sizeof *a);
  a->rate = rate;
  /* O_NONBLOCK for the open itself: while another process holds the PCM, a blocking open waits forever, and a player
   * stuck there is a dark unit that the checker cannot tell from a slow start. EBUSY is tried again for ~2 s, then
   * said. The stream itself is switched back to blocking writes below. FINDINGS Addendum 42 */
  const char *path = dev ? dev : "/dev/snd/pcmC0D0p";
  for (int i = 0;; i++) {
    a->fd = open(path, O_RDWR | O_NONBLOCK);
    if (a->fd >= 0 || errno != EBUSY || i >= 20)
      break;
    usleep(100000);
  }
  if (a->fd < 0) {
    MDJ_AUDIO_ERR("pcm open");
    return -1;
  }
  /* before any ioctl reaches it */
  if (mdj_fd_forbidden(a->fd, path)) {
    close(a->fd);
    a->fd = -1;
    errno = EACCES;
    return -1;
  }
  {
    int fl = fcntl(a->fd, F_GETFL, 0);
    if (fl >= 0)
      fcntl(a->fd, F_SETFL, fl & ~O_NONBLOCK);
  }
  struct snd_pcm_hw_params hw;
  /* the wanted period/periods exactly; if the driver cannot do exactly that, the smallest it allows at or above
   * them, then anything down to half the period (the kernel's HW_PARAMS picks the lowest value of a range; the
   * stock app's *_near calls have the same tolerance) */
  static const unsigned tries[3][4] = {{1, 1, 1, 1}, {1, 4, 1, 4}, {2, 4, 2, 4}};
  int ok = 0;
  for (int t = 0; t < 3 && !ok; t++) {
    /* never a buffer of one period, whatever the tolerance */
    unsigned nmin = nperiods / tries[t][2];
    if (nmin < 2)
      nmin = 2;
    mdj_alsa_hw_any(&hw, rate, period_frames / tries[t][0], period_frames * tries[t][1], nmin, nperiods * tries[t][3]);
    if (ioctl(a->fd, SNDRV_PCM_IOCTL_HW_REFINE, &hw) == 0) {
      ok = 1;
      if (t)
        MDJ_AUDIO_SAY("pcm: %s cannot do period %u x %u exactly, taking the driver's nearest\n",
                      dev ? dev : "/dev/snd/pcmC0D0p", period_frames, nperiods);
    }
  }
  if (!ok) {
    MDJ_AUDIO_ERR("pcm hw_refine");
    return -1;
  }
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) {
    MDJ_AUDIO_ERR("pcm hw_params");
    return -1;
  }
  a->rate = hw_interval_get(&hw, SNDRV_PCM_HW_PARAM_RATE);
  a->period = hw_interval_get(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE);
  a->bufsize = hw_interval_get(&hw, SNDRV_PCM_HW_PARAM_BUFFER_SIZE);
  if (mdj_alsa_sw(a, a->bufsize - a->period) < 0) {
    MDJ_AUDIO_ERR("pcm sw_params");
    return -1;
  }
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
    MDJ_AUDIO_ERR("pcm prepare");
    return -1;
  }
  MDJ_AUDIO_SAY("pcm: %s rate=%u period=%u buffer=%u (%.1f ms latency)\n", dev ? dev : "/dev/snd/pcmC0D0p", a->rate,
                a->period, a->bufsize, 1000.0 * a->bufsize / a->rate);
  return 0;
}

static inline int mdj_alsa_recover(mdj_alsa_t *a) {
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
    MDJ_AUDIO_ERR("pcm prepare(recover)");
    return -1;
  }
  return 0;
}

/* write n frames (blocking). Returns frames written, 0 after a recovered xrun / EINTR, -1 on a fatal error. The audio
 * thread renders one period and writes it: this wait is what paces it */
static inline int mdj_alsa_write(mdj_alsa_t *a, const int16_t *frames, unsigned n) {
  struct snd_xferi x;
  x.result = 0;
  x.buf = (void *)frames;
  x.frames = n;
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
    /* xrun */
    if (errno == EPIPE) {
      a->xruns++;
      if (mdj_alsa_recover(a) < 0)
        return -1;
      return 0;
    }
    if (errno == EINTR || errno == EAGAIN)
      return 0;
    MDJ_AUDIO_ERR("pcm writei");
    return -1;
  }
  return (int)x.result;
}

/* frames queued ahead of the playback position (DELAY after an HWSYNC: everything written and not yet played, plus any
 * FIFO the driver reports), or -1 when the stream is in no state to answer (not set up, xrun). No STATUS ioctl: its
 * struct carries timespecs whose size — and so the ioctl number — depends on the toolchain's time_t; DELAY is a plain
 * frame count and the same on the 2.6.31 kernel and every header. */
static inline long mdj_alsa_queued(mdj_alsa_t *a) {
  ioctl(a->fd, SNDRV_PCM_IOCTL_HWSYNC);
  snd_pcm_sframes_t d = 0;
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_DELAY, &d) < 0)
    return -1;
  return d < 0 ? 0 : (long)d;
}

/* gives back what is queued beyond `margin` frames: what was rendered before a jump and is not being read by the DMA
 * yet. The period that the caller renders next lands right behind the margin. Returns the frames given back (0: nothing
 * to do, not running, or the driver refused) */
static inline unsigned mdj_alsa_rewind(mdj_alsa_t *a, unsigned margin) {
  long q = mdj_alsa_queued(a);
  if (q <= (long)margin)
    return 0;
  snd_pcm_uframes_t r = (snd_pcm_uframes_t)(q - (long)margin);
  /* the kernel writes the frames it rewound back into r */
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_REWIND, &r) < 0)
    return 0;
  return (unsigned)r;
}

/* opens it again with another geometry (the self-tuning): drops what is queued, closes, opens. When that fails it tries
 * the old geometry again (1). -1 when neither opens: the caller keeps trying, muted */
static inline int mdj_alsa_reopen(mdj_alsa_t *a, const char *dev, unsigned rate, unsigned period_frames,
                                  unsigned nperiods) {
  unsigned op = a->period, on = a->period ? a->bufsize / a->period : nperiods;
  uint32_t xr = a->xruns;
  if (a->fd >= 0) {
    ioctl(a->fd, SNDRV_PCM_IOCTL_DROP);
    close(a->fd);
    a->fd = -1;
  }
  if (mdj_alsa_open(a, dev, rate, period_frames, nperiods) == 0) {
    a->xruns = xr;
    return 0;
  }
  if (a->fd >= 0) {
    close(a->fd);
    a->fd = -1;
  }
  if (op && mdj_alsa_open(a, dev, rate, op, on) == 0) {
    a->xruns = xr;
    return 1;
  }
  if (a->fd >= 0) {
    close(a->fd);
    a->fd = -1;
  }
  /* both failed: keep the old geometry on record so the next try can fall back to it again */
  a->rate = rate;
  a->period = op;
  a->bufsize = op * on;
  a->xruns = xr;
  return -1;
}

/* ---- the mirror: the second output, as well as it can ----
 * The S/PDIF card has a clock of its own. Measured on the unit, the mirror's queue fell by about 3.4 frames a second
 * against the DAC's (~78 ppm). Fed exactly the DAC's frames and started at three periods, it would run dry every 149 s.
 * The stock S/PDIF driver then stops the stream with 15 busy-waits of 1 ms inside the period's interrupt, interrupts
 * off (mxs_spdif_trigger). The whole unit stands still for ~16 ms, which the DAC's buffer of 23.2 ms cannot always
 * bridge, and the sound drops out.
 *
 * So the mirror must not run dry:
 *   - It is opened with twice the DAC's periods, and starts when it holds the DAC's depth and one period more (target).
 *   - Every MDJ_MIRROR_CHECK writes its DELAY is read. Below the target, the period's last MDJ_MIRROR_STEP frames go
 *     out once more. Above it by more than a period, the next write is that much shorter. So its clock never empties
 *     it, and the digital out comes ~6 ms behind the analogue one.
 *   - A driver that refuses twice the periods gets the most it takes (7, 6 or 5 at the default), else the DAC's own
 *     geometry, kept at its buffer less a period. There the drift is corrected, but a hold-up of 10 to 15 ms can still
 *     empty it.
 *   - A device that will not open at all (busy for ~2 s, or not there) is not tried again.
 * No call of it blocks: the writes are non-blocking, and the level costs an HWSYNC and a DELAY every 0.19 s.
 * tests/mirror_test.c; FINDINGS Addendum 80 §1 */
#define MDJ_MIRROR_STEP  8u  /* frames repeated or left out at a correction (0.18 ms) */
#define MDJ_MIRROR_CHECK 32u /* writes between two looks at the level (a power of two) */

typedef struct {
  int fd;
  unsigned period, bufsize, trim;
  long target;
  uint32_t written, dropped, xruns, topped, trimmed, n;
} mdj_mirror_t;

/* the level that is kept: the DAC's depth (nperiods periods) and a period, at most the mirror's buffer less a period.
 * Called at the open, and when the DAC's buffer grew; a mirror that was never opened keeps 0. DELAY moves by a period
 * at a time, so the queue can lie up to a period below this. A buffer of the DAC's own periods is kept at three of its
 * four */
static inline void mdj_mirror_depth(mdj_mirror_t *m, unsigned nperiods) {
  long tg = (long)m->period * (nperiods + 1), cap = (long)m->bufsize - (long)m->period;
  m->target = tg < cap ? tg : cap;
}

static inline int mdj_mirror_open(mdj_mirror_t *m, const char *dev, unsigned rate, unsigned period_frames,
                                  unsigned nperiods) {
  memset(m, 0, sizeof *m);
  m->fd = -1;
  if (!dev || !*dev)
    return -1;
  mdj_alsa_t t;
  for (unsigned k = 2 * nperiods;; k--) {
    int ok = mdj_alsa_open(&t, dev, rate, period_frames, k) == 0;
    /* the device itself would not open: busy ~2 s, or gone (one wait, not one a try) */
    if (t.fd < 0)
      return -1;
    if (ok && (k <= nperiods || (t.period == period_frames && t.bufsize >= k * period_frames)))
      break;
    /* fewer periods, down to the DAC's geometry. (This one never started: so there is no stop, and no freeze.) A failed
     * open's descriptor is closed */
    close(t.fd);
    if (k <= nperiods)
      return -1;
  }
  /* a full buffer must never block the audio thread */
  int fl = fcntl(t.fd, F_GETFL, 0);
  fcntl(t.fd, F_SETFL, fl | O_NONBLOCK);
  m->period = t.period;
  m->bufsize = t.bufsize;
  mdj_mirror_depth(m, nperiods);
  /* started at its depth, not at its buffer less a period */
  if (mdj_alsa_sw(&t, (unsigned)m->target) < 0) {
    MDJ_AUDIO_ERR("pcm sw_params(mirror)");
    close(t.fd);
    return -1;
  }
  /* ...which takes a PREPARE. The PCM core takes a write's blocking mode from the substream's flags, and only the open
   * and a PREPARE copy the file's flags there (2.6.31: snd_pcm_attach_substream, snd_pcm_pre_prepare); fcntl changes
   * the file's alone. So the mirror's writes are non-blocking from the first one on, not only after its first xrun. A
   * PREPARE in the PREPARED state is legal. FINDINGS Addendum 58 §1.3 */
  if (ioctl(t.fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
    MDJ_AUDIO_ERR("pcm prepare(mirror)");
    close(t.fd);
    return -1;
  }
  m->fd = t.fd;
  return 0;
}

/* the DAC's queue gave back `frames` (a rewind at a jump, audio_rewind). The mirror gives back as many, as far as its
 * own queue less a period allows, so it keeps the period that it holds more than the DAC. Rewound to the DAC's margin
 * instead, it would be no deeper than the DAC once both are filled again */
static inline void mdj_mirror_rewind(mdj_mirror_t *m, unsigned frames) {
  if (m->fd < 0 || !frames)
    return;
  ioctl(m->fd, SNDRV_PCM_IOCTL_HWSYNC);
  snd_pcm_sframes_t d = 0;
  if (ioctl(m->fd, SNDRV_PCM_IOCTL_DELAY, &d) < 0 || d <= (snd_pcm_sframes_t)m->period)
    return;
  snd_pcm_uframes_t r = frames;
  if ((snd_pcm_sframes_t)r > d - (snd_pcm_sframes_t)m->period)
    r = (snd_pcm_uframes_t)(d - (snd_pcm_sframes_t)m->period);
  ioctl(m->fd, SNDRV_PCM_IOCTL_REWIND, &r);
}

static inline void mdj_mirror_write(mdj_mirror_t *m, int16_t *frames, unsigned n) {
  if (m->fd < 0) {
    return;
  }
  struct snd_xferi x;
  x.result = 0;
  x.buf = frames;
  x.frames = n;
  if (m->trim && n > m->trim) {
    x.frames = n - m->trim;
    m->trimmed++;
  }
  m->trim = 0;
  if (ioctl(m->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
    const int full = errno == EAGAIN || errno == EINTR; /* (the period does not fit: the next one may) */
    if (errno == EPIPE)
      m->xruns++;
    else
      m->dropped++;
    /* an xrun, or a state that it does not leave by itself: without this, the digital out would stay silent for the
     * rest of the run */
    if (!full)
      ioctl(m->fd, SNDRV_PCM_IOCTL_PREPARE);
    return;
  }
  m->written += (uint32_t)x.result;
  /* the level, every MDJ_MIRROR_CHECK periods */
  if (++m->n & (MDJ_MIRROR_CHECK - 1))
    return;
  snd_pcm_sframes_t d = 0;
  ioctl(m->fd, SNDRV_PCM_IOCTL_HWSYNC);
  if (ioctl(m->fd, SNDRV_PCM_IOCTL_DELAY, &d) < 0)
    return;
  /* (a full buffer is too much: its next write would not fit) */
  long hi = m->target + (long)m->period;
  if (hi > (long)m->bufsize - 1)
    hi = (long)m->bufsize - 1;
  if (d < m->target && n >= MDJ_MIRROR_STEP) {
    x.result = 0;
    x.buf = frames + (n - MDJ_MIRROR_STEP) * 2;
    x.frames = MDJ_MIRROR_STEP;
    if (ioctl(m->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) == 0)
      m->topped++;
  } else if (d > hi)
    m->trim = MDJ_MIRROR_STEP;
}

static inline void mdj_mirror_close(mdj_mirror_t *m) {
  if (m->fd >= 0) {
    close(m->fd);
    m->fd = -1;
  }
}

/* ---- which card is the DAC: /proc/asound/cards ----
 * " 0 [stmp3xxx       ]: stmp3xxx-adc - stmp3xxx_adc" -> index + the rest of the line, lower-cased. */
static inline int mdj_alsa_cards(const char *path, int idx[8], char names[8][96]) {
  FILE *f = fopen(path ? path : "/proc/asound/cards", "r");
  if (!f)
    return 0;
  char ln[256];
  int n = 0;
  while (fgets(ln, sizeof ln, f) && n < 8) {
    char *p = ln;
    while (*p == ' ')
      p++;
    if (!isdigit((unsigned char)*p))
      continue;
    idx[n] = (int)strtol(p, &p, 10);
    size_t k = 0;
    for (; *p && *p != '\n' && k < 95; p++)
      names[n][k++] = (char)tolower((unsigned char)*p);
    names[n][k] = 0;
    n++;
  }
  fclose(f);
  return n;
}

__attribute__((noinline, unused)) static int mdj_alsa_name_is_dac(const char *s) {
  return strstr(s, "dac") || strstr(s, "adc") || strstr(s, "devb") || strstr(s, "codec") || strstr(s, "audioout") ||
         strstr(s, "stmp3xxx_a") || strstr(s, "mxs-a");
}

__attribute__((noinline, unused)) static int mdj_alsa_name_is_other(const char *s) {
  return strstr(s, "spdif") || strstr(s, "usb") || strstr(s, "hdmi") || strstr(s, "saif");
}

/* main device into dev[], the other playback card into mirror[] ("" if none). Returns the main card index (-1: none
 * listed). */
static inline int mdj_alsa_pick(const char *cards_path, const char *dev_fmt, char *dev, size_t dn, char *mirror,
                                size_t mn, char *why, size_t wn) {
  int idx[8];
  char nm[8][96];
  int n = mdj_alsa_cards(cards_path, idx, nm);
  const char *fmt = dev_fmt ? dev_fmt : "/dev/snd/pcmC%dD0p";
  dev[0] = 0;
  mirror[0] = 0;
  if (why) {
    why[0] = 0;
  }
  if (n <= 0) {
    snprintf(dev, dn, fmt, 0);
    if (why) {
      snprintf(why, wn, "no /proc/asound/cards: card 0");
    }
    return -1;
  }
  int main_i = -1, known = 0;
  const char *reason = "";
  for (int i = 0; i < n; i++) {
    if (mdj_alsa_name_is_dac(nm[i]) || mdj_alsa_name_is_other(nm[i]))
      known++;
  }
  for (int i = 0; i < n && main_i < 0; i++) {
    if (mdj_alsa_name_is_dac(nm[i]) && !mdj_alsa_name_is_other(nm[i])) {
      main_i = i;
      reason = "named like the DAC";
    }
  }
  if (main_i < 0 && known > 0) {
    for (int i = 0; i < n && main_i < 0; i++) {
      if (!mdj_alsa_name_is_other(nm[i])) {
        main_i = i;
        reason = "the card not named spdif/usb";
      }
    }
  }
  if (main_i < 0) {
    main_i = 0;
    for (int i = 0; i < n; i++) {
      if (idx[i] == 1)
        main_i = i;
    }
    reason = n > 1 ? "unrecognised names: card 1 like the stock app" : "the only card";
  }
  snprintf(dev, dn, fmt, idx[main_i]);
  for (int i = 0; i < n; i++) {
    if (i != main_i) {
      snprintf(mirror, mn, fmt, idx[i]);
      break;
    }
  }
  if (why) {
    snprintf(why, wn, "card %d (%s)%s%s", idx[main_i], reason, mirror[0] ? ", mirror " : "", mirror[0] ? mirror : "");
  }
  return idx[main_i];
}

/* ---- the device node: the stock udev script never replays boot-time events (udevtrigger is commented out), so a
 * /dev/snd/pcmC?D0p node for a built-in card may be missing; sysfs knows the numbers ("/sys/class/sound/pcmC1D0p/dev"
 * = "116:48"). Creates the node (and /dev/snd) when it is absent. Returns 0 if the node exists afterwards. */
static inline int mdj_alsa_ensure_node(const char *dev, const char *sysclass) {
  if (access(dev, F_OK) == 0)
    return 0;
  const char *base = strrchr(dev, '/');
  base = base ? base + 1 : dev;
  char sp[160];
  snprintf(sp, sizeof sp, "%s/%s/dev", sysclass ? sysclass : "/sys/class/sound", base);
  FILE *f = fopen(sp, "r");
  if (!f)
    return -1;
  unsigned maj = 0, mn = 0;
  int n = fscanf(f, "%u:%u", &maj, &mn);
  fclose(f);
  if (n != 2 || !maj)
    return -1;
  char dir[160];
  snprintf(dir, sizeof dir, "%s", dev);
  char *sl = strrchr(dir, '/');
  if (sl && sl != dir) {
    *sl = 0;
    mkdir(dir, 0755);
  }
  if (mknod(dev, S_IFCHR | 0660, makedev(maj, mn)) < 0 && errno != EEXIST)
    return -1;
  return access(dev, F_OK) == 0 ? 0 : -1;
}

/* ---- the stock app's power-up "settle" signal ---- */
#define MDJ_SETTLE_FRAMES   16384u
#define MDJ_SETTLE_CHUNK    256u
#define MDJ_SETTLE_HP_CHUNK 30u /* after the write with this index (the 31st) the HP amp is powered up */

static inline int16_t mdj_settle_frame(uint32_t f) {
  if (f < 8192u)
    return 32767;
  if (f >= 16383u)
    return 0;

  /* exactly the stock arithmetic: (int)(float)((double)(float)i * (-32767.0/8191.0) + 32767.0), soft-float on the box
   * gives the same IEEE results; the constant is the double in the binary (0xC0100060_03001801) */
  union {
    uint64_t u;
    double d;
  } c;

  c.u = 0xC010006003001801ull;
  double d = (double)(float)(int)(f - 8192u) * c.d + 32767.0;
  float fl = (float)d;
  return (int16_t)(int)fl;
}

/* write_fn(ctx, frames, n) returns 0 on success; at_hp(ctx2) is called after chunk MDJ_SETTLE_HP_CHUNK, like the stock
 * app. Returns the number of chunks written, negative on a write failure. */
static inline int mdj_alsa_settle(int (*write_fn)(void *, const int16_t *, unsigned), void *ctx, void (*at_hp)(void *),
                                  void *ctx2) {
  int16_t buf[MDJ_SETTLE_CHUNK * 2];
  int done = 0;
  for (uint32_t k = 0; k < MDJ_SETTLE_FRAMES / MDJ_SETTLE_CHUNK; k++) {
    for (uint32_t i = 0; i < MDJ_SETTLE_CHUNK; i++) {
      int16_t v = mdj_settle_frame(k * MDJ_SETTLE_CHUNK + i);
      buf[i * 2] = v;
      buf[i * 2 + 1] = v;
    }
    if (write_fn(ctx, buf, MDJ_SETTLE_CHUNK) < 0)
      return -(int)(k + 1);
    done++;
    if (k == MDJ_SETTLE_HP_CHUNK && at_hp)
      at_hp(ctx2);
  }
  return done;
}

/* the default write_fn: blocking WRITEI on an mdj_alsa_t (xrun: prepare and go on, the settle signal tolerates it) */
static inline int mdj_alsa_write_frames(void *ctx, const int16_t *frames, unsigned n) {
  mdj_alsa_t *a = ctx;
  struct snd_xferi x;
  x.result = 0;
  x.buf = (void *)frames;
  x.frames = n;
  if (ioctl(a->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
    if (errno == EPIPE) {
      ioctl(a->fd, SNDRV_PCM_IOCTL_PREPARE);
      return 0;
    }
    return -1;
  }
  return 0;
}

/* ---- ext-mute timing: live after MDJ_UNMUTE_FRAMES of clean output, muted again on an xrun ---- */
#define MDJ_UNMUTE_FRAMES 13230u /* 0.3 s at 44.1 kHz */

typedef struct {
  uint32_t good;
  int live;
} mdj_mute_t;

/* call per period: frames written (0 on an idle round), xrun = the pump recovered from EPIPE this round.
 * returns +1: switch the outputs live now, -1: mute now, 0: nothing to do */
static inline int mdj_mute_step(mdj_mute_t *m, uint32_t frames, int xrun) {
  if (xrun) {
    m->good = 0;
    if (m->live) {
      m->live = 0;
      return -1;
    }
    return 0;
  }
  if (m->live)
    return 0;
  m->good += frames;
  if (m->good >= MDJ_UNMUTE_FRAMES) {
    m->live = 1;
    return +1;
  }
  return 0;
}
#endif
