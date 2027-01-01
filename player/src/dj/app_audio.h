/* app_audio.h — the audio thread: a period rendered under the deck lock, then written to the sound card and its mirror.
 * A part of the player: mdj_player.c alone includes it, and it uses what stands above that line there (app_t, the deck
 * lock's wrappers, the headers).
 *
 * Threads: the audio thread (SCHED_FIFO 50) runs audio_thread and what that calls. It never allocates, never prints,
 * and takes no lock but the deck's (SAFETY D5). The main loop installs the crash handler at the start. Then, once a
 * pass, it takes the audio thread's lines (app_au_take), lengthens the buffer after an underrun (app_audio_step), and
 * says on the screen that the sound is lost (app_au_lost_show). app_au_crash runs in the crash handler, on whichever
 * thread has crashed. */
#ifndef APP_AUDIO_H
#define APP_AUDIO_H

/* ---------- audio thread ---------- */
/* the lines of the audio thread, and those of mdj_audio.h when it makes them. It does not print: stdio's lock knows no
 * priorities, so a lower thread in the middle of a print would hold it up. They go into a ring, which takes no lock, no
 * memory and no system call (mdj_aulog.h), and the main loop writes them out. A line of any other thread is printed as
 * it comes. The audio thread makes itself known (g_au_self) before its first line */
static mdj_aulog_t g_aulog;
static pthread_t g_au_self;
static int g_au_self_set;
static int g_au_quiet; /* (the audio thread's own word) its lines are dropped for now: app_au_failed */

__attribute__((format(printf, 1, 2))) static void app_au_say(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  if (!__atomic_load_n(&g_au_self_set, __ATOMIC_ACQUIRE) || !pthread_equal(pthread_self(), g_au_self))
    vfprintf(stderr, fmt, ap);
  else if (!g_au_quiet)
    mdj_aulog_vput(&g_aulog, fmt, ap);
  va_end(ap);
}

static void app_au_take(void) {
  mdj_aulog_take(&g_aulog, stderr);
}

/* at a crash, after the mute: the lines that the main loop has not taken yet */
static void app_au_crash(void) {
  mdj_aulog_crash(&g_aulog, 2);
  /* (and those said under the deck lock that are not out yet, app_fprintf. With write(2) alone: no lock) */
  uint32_t n = g_ml_n;
  for (const char *b = g_ml_buf; n && n <= sizeof g_ml_buf;) {
    ssize_t w = write(2, b, n);
    if (w <= 0)
      break;
    b += w;
    n -= (uint32_t)w;
  }
}

static void app_crash_install(mdj_out_t *o) {
  mdj_crash_flush = app_au_crash;
  mdj_out_crash_mute_install(o);
}

#define MDJ_AUDIO_SAY(...) app_au_say(__VA_ARGS__)
#include "../common/mdj_audio.h"
/* (-1: not opened. With 0 it would be stdin that is written, rewound and closed) */
static mdj_alsa_t g_alsa;
static mdj_mirror_t g_mirror = {.fd = -1};
static char g_pcm2[64];
static char g_pcm[64];

#define MDJ_AUDIO_MAXP 2048

#ifdef MDJ_MARKS
/* the render, and calls that the compiler cannot follow to their end: through a pointer, or in a branch that is another
 * thread's. Each is judged by itself, and what is found in it stands with its reason on the list of
 * tests/clang_check.py */
MDJ_REAL_TIME_NO_LOCK static uint32_t mdj_deck_render(mdj_deck_t *d, int16_t *out, uint32_t n);
MDJ_REAL_TIME_NO_LOCK static int mdj_sinc_bank_index(int64_t rate_q32, int cur);
MDJ_REAL_TIME static void app_au_say(const char *fmt, ...);
MDJ_REAL_TIME static int app_mx_unlock(pthread_mutex_t *m);
MDJ_REAL_TIME static int mdj_out_ioctl(mdj_out_t *o, unsigned long cmd, unsigned long arg);
MDJ_REAL_TIME static int mdj_alsa_settle(int (*write_fn)(void *, const int16_t *, unsigned), void *ctx,
                                         void (*at_hp)(void *), void *ctx2);
MDJ_REAL_TIME static int mdj_alsa_write_frames(void *ctx, const int16_t *frames, unsigned n);
MDJ_REAL_TIME static void audio_hp_on(void *arg);
#endif
#include "app_auout.h"    /* the output's life */
#include "app_auperiod.h" /* one period of the deck */

/* a period, not from malloc: the allocator has a spin lock, and at real time on one core this thread would spin on it
 * for as long as a lower one has it (SAFETY D5) */
static int16_t g_au_buf[MDJ_AUDIO_MAXP * 2];

/* HOW A PERIOD GOES. One period is rendered under the deck lock and written after it. The write blocks until there is
 * room, and so paces the thread and keeps the buffer full. A key is heard after the whole buffer has played out:
 * audio_periods x audio_period frames, 23 ms with the default of 4 x 256.
 *
 * With audio_rewind on, a jump of the deck (its jump_gen has moved) takes back what is queued beyond a margin: a period
 * and a half, or, where the buffer has more than three periods, all but two of them. The jump is heard after that
 * margin then. Not so for SLIP's way back (mdj_slip_exit leaves jump_gen alone): the background's place counts the
 * frames rendered, and would come too early by what is taken back.
 *
 * Self-tuning. This thread counts the underruns that came while the outputs were live (au_xrun_seq). The main loop then
 * asks for one period more (au_periods_want). The PCM is opened anew here, muted, and is live again after 0.3 s of
 * clean sound. au_periods_now says what the PCM really runs with. Each of the three words has one writer.
 *
 * The latency probe. A transport key leaves a stamp (ev_t_us, ev_seq, ev_gap_us). The first period rendered after it is
 * timed to the DAC, by what is queued behind the write. That is logged once a second at most, and summed up at the
 * exit. FINDINGS Addendum 51 */
MDJ_REAL_TIME
static void *audio_thread(void *arg) {
  /* (from here on its lines go to the main loop) */
  app_t *a = arg;
  g_au_self = pthread_self();
  __atomic_store_n(&g_au_self_set, 1, __ATOMIC_RELEASE);
  thread_prio_audio();
  int16_t *buf = g_au_buf;
  app_au_out_t out;
  app_au_period_t period = {.told = MDJ_NOT_TOLD};
  app_au_power_up(a, &out);
  /* (the output clock says nothing until the settle signal has played out: its frames are not the deck's) */
  app_au_queue_gone(a, &period, 0);
  while (MDJ_LOAD(a->au.run)) { /* its stop word */
    const int want = app_au_wants(a, &out);
    if (want && !app_au_reopen(a, &out, want))
      continue;
    if (want) {
      app_au_queue_gone(a, &period, out.periods);
      period.told = MDJ_NOT_TOLD;
    }
    /* one period of the deck */
    const unsigned n = app_au_frames();
    if (MDJ_LOAD(g_fr_on))
      app_au_render_timed(a, &period, buf, n, out.periods);
    else
      app_au_render(a, &period, buf, n, out.periods);
    const unsigned back = period.may_rewind && a->cfg.set.audio_rewind ? app_au_take_back(&out, n) : 0;
    if (back) {
      period.rewinds++;
      mdj_oc_rewound(&a->au.oc, back);
    }
    const int w = app_au_write(a, &out, buf, n);
    if (w < 0)
      continue;
    app_au_period_written(a, &period, n, w, out.periods, back);
    app_au_wrote(a, &out, w);
  }
  g_au_quiet = 0;
  app_au_say_latency(&period);
  if (a->ui.have_out)
    mdj_out_ext_mute(&a->ui.out, 1);
  mdj_mirror_close(&g_mirror);
  return 0;
}

/* the mirror's counters, once a minute when they have moved: its underruns, how often its level was put right up and
 * down, the writes it refused. Their one writer is the audio thread */
static void app_mirror_log(app_t *a) {
  uint32_t v[4] = {MDJ_LOAD(g_mirror.xruns), MDJ_LOAD(g_mirror.topped), MDJ_LOAD(g_mirror.trimmed),
                   MDJ_LOAD(g_mirror.dropped)};
  if (g_mirror.fd < 0 || !memcmp(v, a->au.mir_logged, sizeof v))
    return;
  memcpy(a->au.mir_logged, v, sizeof v);
  fprintf(stderr, "mirror: %u xruns, %u up, %u down, %u refused\n", v[0], v[1], v[2], v[3]);
}

/* the output is lost (au_lost): the screen says so for as long as that lasts, and once more when the sound is back. Any
 * other message has its time first. Once a pass */
static void app_au_lost_show(app_t *a) {
  static const char msg[] = "NO SOUND: OUTPUT FAILED, TRYING AGAIN";
  const int lost = MDJ_LOAD(a->au.au_lost);
  if (!lost) {
    if (a->au.lost_shown)
      app_toast(a, "SOUND IS BACK");
    a->au.lost_shown = 0;
    return;
  }
  const uint32_t now = app_ui_ms(a);
  if (!a->au.lost_shown || now >= a->ui.toast_until_ms)
    app_toast(a, msg);
  a->au.lost_shown = 1;
  if (strcmp(a->ui.toast, msg))
    return;
  a->ui.toast_until_ms = now + 2500; /* (it stays on, without a line in the log each time) */
  a->trk.meta.toast_until_ms = a->ui.toast_until_ms;
}

/* self-tuning, once a pass. After an underrun while the outputs were live: one period more than the PCM really runs
 * with, not than the settings say, for a stick put in later may bring other ones. At most once in 10 s, and up to 8.
 * The settings keep it, and are written about 2 s later. Where nothing may be written it holds for this run alone, and
 * the line says which */
static void app_audio_step(app_t *a, int64_t t) {
  uint32_t seq = MDJ_LOAD(a->au.au_xrun_seq);
  if (seq == a->au.au_xrun_seen)
    return;
  a->au.au_xrun_seen = seq;
  int live = MDJ_LOAD(a->au.au_periods_now);
  if (a->cfg.set.audio_tune && live > 0 && live < 8 && t - a->au.au_step_us > 10000000) {
    a->au.au_step_us = t;
    a->cfg.set.audio_periods = live + 1;
    app_settings_touch(a);
    MDJ_STORE(a->au.au_periods_want, live + 1);
    fprintf(stderr, "audio: xrun while live: stepping the buffer up to %d x %d (%.1f ms), %s\n",
            a->cfg.set.audio_period, live + 1, 1000.0 * a->cfg.set.audio_period * (live + 1) / 44100.0,
            a->cfg.settings_from_arg || (a->usb.stick_write && a->usb.stick_present) ? "to be saved in the settings"
                                                                                     : "kept for this run only");
  } else
    fprintf(stderr, "audio: xrun while live at %d x %d (%s)\n", a->cfg.set.audio_period, live,
            !a->cfg.set.audio_tune ? "self-tuning off"
            : live >= 8            ? "at the 8-period cap: raise audio_period in the settings"
                                   : "within 10 s of the last step");
}

#endif
