/* refresh_retry_test — the panel's refresh measured again (test player 6e, FINDINGS Addendum 84; Sander's decision of
 * 2026-12-01, DECISIONS Q202: "if the start-up measurement is disturbed, the player measures again a few seconds later,
 * only while no track is playing, until one is clean, with your same strict rule (Q136)", which changes Q130's "If the
 * measurement fails, it keeps the 40 ms"; and his decision of 2026-12-03, DECISIONS Q205: "Retries only in the first 5
 * minutes after the player starts; after that the screen keeps the pace it has (a restart over the network still
 * helps)").
 * At the unit's power-on the start's ten refreshes came out ragged twice (the unit still busy with its boot) and the
 * screen kept its 40 ms pace for the whole run. mdj_fb.h's open, ioctl, mmap and clock go to a model of the stock
 * kernel, as in display_safety_test: fb0 (char 29:0, one page of 480x272 RGB565), the panel driver's node (char 252:0:
 * its flip, its one mapping), the LCDIF latching NEXT_BUF at each refresh (at the VSYNC edge, 4 lines before it or 12
 * after it), and FBIO_WAITFORVSYNC on fb0: a VSYNC edge every refresh, its status latched whether or not a wait is
 * armed, a wait ending at once on a latched status (its waiter does not sleep: 0.06-0.16 ms, as the unit's 61 and 92
 * us) and else at the next edge, the waiter running again 0.15-0.45 ms after it — up to 10 ms while "the unit is busy"
 * — every edge until then handled (the interrupt stays enabled until the waiter's way out), a 0.1 s timeout. The main
 * loop as mdj_player.c runs it as far as the screen goes: a pass every 2-2.5 ms, a frame when mdj_fb_due says so, drawn
 * in 5-10 ms and flipped, and right after the flip app_fb_retry's call, mdj_fb_refresh_retry with whether a track plays
 * and the transport keys pressed so far, as the player reads them under the deck lock then (the deck lock,
 * mdj_deck_still and ev_seq are the player's; [8] checks mdj_deck_still): a track plays over [from, to), its PLAY (or
 * CUE, or a hot cue) pressed at from and, stopped by PAUSE, PAUSE pressed at to (a CUE let go is no press); a key may
 * land during a pass's waits (the 1 ms reader acts on it without the main loop). Each test fails without its change:
 *  [1] disturbed first, clean later: the start's twelve waits and every retry refused while the unit is busy (the
 *      waiter up to 10 ms late), the first retry 5 s after the start's measurement and each next 5 s after the last,
 *      one pass a frame, ten judged as one set by Q136's rule; the first retry once the unit is quiet taken, its line
 *      the start's wording after "retry N, S s after the start"; a waiter 2-6 ms late refused on every retry, one
 *      within 0.3 ms taken at once; a latched first wait whose waiter ran 1-4 ms late (taken for an edge) leaves every
 *      set refused, never one taken short; a start taken: no retry, no wait after its twelve; Q136's rule on the
 *      retry's own path, its range (a 26 ms panel refused on every retry; 15 and 25 ms taken, 14.999 and 25.001
 *      refused) and its spread (one refresh 2 ms over the other nine taken; 2.001, 2.5 and 3 ms refused)
 *  [2] never while a track plays: no wait in a look that finds a track playing or a key pressed since the look before,
 *      a set a track interrupts dropped, the next only 1 s after the look that found it stopped; a PLAY landing during
 *      a set's tenth pass, left playing or tapped within the pass, keeps that pass out and the set unjudged; a CUE tap
 *      begun and ended between two looks drops the set and holds the next pass 1 s
 *  [3] a pass's bound, a track loaded and paused: at most 3 waits, one refresh, kept by the next look, at most two
 *      refreshes + 1 ms + the last wake-up (38.8 ms at the first unit's 18.68 ms), its first wait latched or not, at
 *      15, 18.68, 19.116 and 25 ms panels; every refresh a pass counts a whole one; with the unit busy (the waiter up
 *      to 10 ms late) within two refreshes + 1 ms + 10.15 ms (48.5 ms at 18.68 ms); 2,000 retries at random 15-25 ms
 *      panels and phases, half with every latched first wait's waiter 1-3 ms late: none taken with a settle short of
 *      the true refresh; in the main loop the longest pass
 *  [4] the switch to the refresh's pace: the median + 2 ms and the 33.3 ms gate from the frame after the set is judged,
 *      no frame into the buffer on show or about to be latched across it, about 29 frames a second after it against
 *      about 20 before
 *  [5] a timeout or an error stays final: at the start (no retry at all) and in a retry's pass (no wait after it; 40 ms
 *      kept); its line says which wait of a pass of 2 or 3
 *  [6] the log bounded: the first 3 retries refused in full, the 3rd saying the rest are only counted, nothing for the
 *      rest, the one taken in full
 *  [7] the minute's line says where the refresh stands: taken at the start or on retry N, not taken yet after N
 *      retries, not taken after N, none after the first 5 minutes, not measured; every line fits the player's buffers
 *      (MDJ_FB_LINE_FULL, MDJ_FB_LINE_BRIEF) at its widest
 *  [8] mdj_deck_still: a loaded deck paused is still; playing, a CUE preview, a hot cue, a VINYL brake or start, SLIP
 *      PAUSE, a hand on the platter or resting on it, a coast, a backspin, the frame search and SEARCH are not, nor a
 *      ramp on its own (the term itself)
 *  [9] only in the first 5 minutes (DECISIONS Q205): no pass begins later than 300 s after the start's measurement, by
 *      the loop's time or by the clock just before it; a set begun then is dropped; one line says the retries ended and
 *      how many; the minute's line says so; the 40 ms pace for the rest of the run; whether the unit stays busy, a
 *      track plays across the limit or the panel is out of the range (never to be taken); since test player 6f (6e's
 *      last check, low 1) no set judged after the limit either: one whose tenth pass began 10 ms before it dropped at
 *      the look after it (no pace switch), one whose look came before it judged and taken, one whose look's loop time
 *      was before it but the clock after it dropped
 *   refresh_retry_test   (exit code 1 when a check fails; the same output in every build: the model's clock and its
 *                        random numbers are its own) */
#define _GNU_SOURCE
#include "dj/mdj_deck.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <linux/fb.h>
#include "check.h"

/* the model: fb0 (char 29:0) and the panel driver's node (char 252:0), their memories, the LCDIF's NEXT_BUF and CUR_BUF
 * (m_scan) */
#define FB_PATH  "/model/fb0"
#define FB_FD    77
#define FBUF_FD  81
#define FB0_PHYS 0x40800000u
#define FB1_PHYS 0x41800000u
static uint8_t fbmem[0x3fc00] __attribute__((aligned(4096))), fb1mem[0x40000] __attribute__((aligned(4096)));
static uint32_t next_buf, m_rec, m_scan;
static int nb_open, nb_flips, nb_maps;
/* the clock (clock_gettime and usleep go to it), the VSYNC edge every m_per µs, the latch m_latch from it, the status
 * latched */
static int64_t m_now, m_per, m_next_edge, m_latch, m_next_latch, busy_until;
static int m_status;
static uint32_t lcg = 1;
static int vs_calls, vs_badarg, vs_badfd, vs_mode, vs_fail_at;
static int64_t lat_lo = 150, lat_q = 300, lat_busy = 10000, once_lo = 60, once_q = 100;
/* a retry's passes counted (call_new: the main loop is about to call it), a failure at wait fail_w of pass fail_pass */
static int call_new, pass_no, wait_in_pass, fail_pass, fail_w;
/* the times a track plays: [from, to), its key pressed at from and, when key_end (PAUSE), at to */
static int64_t play_from[8], play_to[8];
static int play_key_end[8], nplay;
/* a key landing during a pass: at wait tap_wait of pass tap_pass a track plays for tap_len (PAUSE at its end when
 * tap_key_end); a CUE tap while a frame is drawn once a set has tap_np passes kept and one more made (run_loop); the
 * waiter of pass late_pass's third wait late_us later; the latest pass begun and the latest wait made */
static int tap_pass, tap_wait, tap_key_end, tap_np, late_pass;
static int64_t tap_len, late_us, pass_t_max, wait_t_max;

static uint32_t rnd(void) {
  lcg = lcg * 1103515245u + 12345u;
  return lcg >> 8;
}

static void m_tick_to(int64_t t) {
  for (;;) {
    int lat = m_next_latch <= t, edg = m_next_edge <= t;
    if (!lat && !edg)
      break;
    if (lat && (!edg || m_next_latch <= m_next_edge)) {
      m_now = m_next_latch;
      m_scan = next_buf;
      m_next_latch += m_per;
    } else {
      m_now = m_next_edge;
      m_status = 1;
      m_next_edge += m_per;
    }
  }
  m_now = t;
}

static void m_adv(int64_t dt) {
  m_tick_to(m_now + dt);
}

/* the waiter runs again lat_lo + up to lat_q µs after its edge, up to lat_busy while the unit is busy; on a latched
 * status it does not sleep: it returns once_lo + up to once_q µs after the call (61 and 92 us on the unit at power-on,
 * busy as it was) */
static int64_t wake(void) {
  int64_t L = m_now < busy_until ? lat_busy : lat_q;
  return lat_lo + (L > 0 ? (int64_t)(rnd() % (uint32_t)L) : 0);
}

static int64_t wake_once(void) {
  return once_lo + (once_q > 0 ? (int64_t)(rnd() % (uint32_t)once_q) : 0);
}

/* mxsfb_ioctl's FBIO_WAITFORVSYNC as HARDWARE-ABI reads it: the count noted, the interrupt enabled; a status latched
 * before the call moves the count at once (10); else the next edge, or ETIMEDOUT after 0.1 s; every edge until the
 * waiter's way out is handled (the status cleared); the ticks left, 1-10. vs_mode from the vs_fail_at-th wait on: 1 a
 * timeout, 2 a signal, 3 EINVAL, 4 answers 0, 5 11 */
static int m_vsync(const void *arg) {
  vs_calls++;
  if (m_now > wait_t_max)
    wait_t_max = m_now;
  if (call_new) {
    call_new = 0;
    pass_no++;
    wait_in_pass = 0;
    if (m_now > pass_t_max)
      pass_t_max = m_now;
  }
  wait_in_pass++;
  /* (from then on, as a broken wait would) */
  if (fail_pass && pass_no == fail_pass && wait_in_pass == fail_w)
    vs_fail_at = vs_calls;
  if (tap_pass && pass_no == tap_pass && wait_in_pass == tap_wait && nplay < 8) {
    play_from[nplay] = m_now;
    play_to[nplay] = m_now + tap_len;
    play_key_end[nplay] = tap_key_end;
    nplay++;
    tap_pass = 0;
  }
  if (!arg) {
    errno = EINVAL;
    return -1;
  }
  if (*(const uint32_t *)arg != 0)
    vs_badarg++;
  int mode = vs_calls >= vs_fail_at ? vs_mode : 0;
  if (mode == 1) {
    m_adv(100000);
    m_status = 0;
    errno = ETIMEDOUT;
    return -1;
  }
  if (mode == 2) {
    m_adv(3000);
    m_status = 0;
    errno = EINTR;
    return -1;
  }
  if (mode == 3) {
    errno = EINVAL;
    return -1;
  }
  if (mode == 4)
    return 0;
  if (mode == 5)
    return 11;
  int64_t t0 = m_now;
  if (m_status)
    m_adv(wake_once());
  else {
    if (m_next_edge - t0 > 100000) {
      m_adv(100000);
      errno = ETIMEDOUT;
      return -1;
    }
    m_tick_to(m_next_edge);
    m_adv(wake() + (late_pass && pass_no == late_pass && wait_in_pass == 3 ? late_us : 0));
  }
  m_status = 0;
  int left = 10 - (int)((m_now - t0) / 10000);
  return left < 1 ? 1 : left;
}

__attribute__((unused)) static int mt_clock_gettime(clockid_t c, struct timespec *t) {
  (void)c;
  t->tv_sec = (time_t)(m_now / 1000000);
  t->tv_nsec = (long)(m_now % 1000000) * 1000;
  return 0;
}

__attribute__((unused)) static int mt_usleep(useconds_t us) {
  m_adv((int64_t)us);
  return 0;
}

__attribute__((unused)) static int mt_open(const char *path, int flags, ...) {
  (void)flags;
  if (!strcmp(path, "/dev/fbuf")) {
    if (nb_open) {
      errno = EBUSY;
      return -1;
    }
    nb_open = 1;
    return FBUF_FD;
  }
  if (!strcmp(path, FB_PATH))
    return FB_FD;
  errno = ENOENT;
  return -1;
}

__attribute__((unused)) static int mt_fstat(int fd, struct stat *st) {
  if (fd != FB_FD && fd != FBUF_FD)
    return fstat(fd, st);
  memset(st, 0, sizeof *st);
  st->st_mode = S_IFCHR | 0600;
  st->st_rdev = fd == FB_FD ? makedev(29, 0) : makedev(252, 0);
  return 0;
}

__attribute__((unused)) static int mt_close(int fd) {
  if (fd == FBUF_FD) {
    nb_open = 0;
    return 0;
  }
  if (fd == FB_FD)
    return 0;
  return close(fd);
}

__attribute__((unused)) static int mt_ioctl(int fd, unsigned long req, ...) {
  va_list ap;
  va_start(ap, req);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  if (req == 0x40044620u && fd != FB_FD)
    vs_badfd++;
  if (fd == FB_FD && req == 0x40044620u)
    return m_vsync(arg);
  if (fd == FBUF_FD && req == 0x4004E800u) {
    next_buf = m_rec == FB0_PHYS ? FB1_PHYS : FB0_PHYS;
    m_rec = next_buf;
    nb_flips++;
    return 0;
  }
  if (fd == FB_FD && req == FBIOGET_VSCREENINFO) {
    struct fb_var_screeninfo *v = arg;
    memset(v, 0, sizeof *v);
    v->xres = v->xres_virtual = 480;
    v->yres = v->yres_virtual = 272;
    v->bits_per_pixel = 16;
    return 0;
  }
  if (fd == FB_FD && req == FBIOGET_FSCREENINFO) {
    struct fb_fix_screeninfo *x = arg;
    memset(x, 0, sizeof *x);
    snprintf(x->id, sizeof x->id, "mxs");
    x->smem_start = FB0_PHYS;
    x->smem_len = 0x3fc00;
    x->line_length = 960;
    return 0;
  }
  errno = ENOTTY;
  return -1;
}

__attribute__((unused)) static void *mt_mmap(void *a, size_t len, int prot, int flags, int fd, off_t off) {
  (void)a;
  (void)prot;
  (void)flags;
  (void)off;
  if (fd == FBUF_FD) {
    nb_maps++;
    if (m_scan != FB0_PHYS) {
      m_rec = FB0_PHYS;
      next_buf = FB0_PHYS;
    }
    return len == 0x3FC00 ? (void *)fb1mem : MAP_FAILED;
  }
  if (fd == FB_FD)
    return len <= sizeof fbmem ? (void *)fbmem : MAP_FAILED;
  return MAP_FAILED;
}

__attribute__((unused)) static int mt_munmap(void *a, size_t len) {
  (void)len;
  return a == (void *)fb1mem || a == (void *)fbmem ? 0 : -1;
}

#define open          mt_open
#define fstat         mt_fstat
#define close         mt_close
#define ioctl         mt_ioctl
#define mmap          mt_mmap
#define munmap        mt_munmap
#define clock_gettime mt_clock_gettime
#define usleep        mt_usleep
#include "common/mdj_fb.h"
#include "only_tests.h"
#undef open
#undef fstat
#undef close
#undef ioctl
#undef mmap
#undef munmap
#undef clock_gettime
#undef usleep

static uint32_t m_phys(const uint8_t *p) {
  return p == fbmem ? FB0_PHYS : p == fb1mem ? FB1_PHYS : 0;
}

/* the model reset: a refresh every per µs, the next edge `phase` µs away, the LCDIF's latch `latch` µs from each edge;
 * the unit busy for `busy` µs (the waiter up to 10 ms late), quiet after it (0.15-0.45 ms); nothing failing, no track,
 * no key; the panel and the record on fb0 */
static void m_reset(int64_t per, int64_t phase, int64_t latch, int64_t busy, uint32_t seed) {
  m_now = 1000000;
  m_per = per;
  m_next_edge = m_now + phase;
  m_latch = latch;
  m_next_latch = m_next_edge + latch;
  while (m_next_latch <= m_now)
    m_next_latch += per;
  m_status = 1;
  busy_until = m_now + busy;
  lcg = seed;
  lat_lo = 150;
  lat_q = 300;
  lat_busy = 10000;
  once_lo = 60;
  once_q = 100;
  vs_calls = vs_badarg = vs_badfd = vs_mode = 0;
  vs_fail_at = 1 << 30;
  call_new = pass_no = wait_in_pass = fail_pass = fail_w = 0;
  next_buf = m_rec = m_scan = FB0_PHYS;
  nb_open = nb_flips = nb_maps = 0;
  nplay = 0;
  tap_pass = tap_wait = tap_key_end = late_pass = 0;
  tap_np = -1;
  tap_len = late_us = pass_t_max = wait_t_max = 0;
}

/* a start as main() makes it: fb0 opened, then the two buffers and the start's measurement (app_fb_two) */
static const char *start(mdj_fb_t *g) {
  return mdj_fb_open(g, FB_PATH) == 0 ? mdj_fbuf_open(g) : "fb0";
}

/* the main loop for dur µs (above), the deck's state from playing() and keys() at each look; what it saw */
typedef struct {
  int frames, lines, waits_playing, waits_ns, bad_buf, max_waits, passes, retries_begun, nframes_win[2];
  int64_t max_pass, taken_at, ns_t, ns_look, ns_prev_look, last_t, look_t, begun[64], begun_prev[64], begun_ns[64],
      begun_nsl[64], begun_nspl[64], judged[64], line_t[8];
  /* (begun_prev: the frame before; begun_ns: the last look not still before it, its time and the look's before that:
   * begun_nsl, begun_nspl) */
  char line[8][MDJ_FB_LINE_FULL];
} run_t;

static int playing(int64_t t) {
  for (int i = 0; i < nplay; i++)
    if (t >= play_from[i] && t < play_to[i])
      return 1;
  return 0;
}

static uint32_t keys(int64_t t) {
  uint32_t k = 0;
  for (int i = 0; i < nplay; i++)
    k += (uint32_t)(play_from[i] <= t) + (uint32_t)(play_key_end[i] && play_to[i] <= t);
  return k;
}

static int64_t win0, win1; /* frames counted in [win0-10 s, win0) and [win1, win1+10 s) */

static void run_loop(mdj_fb_t *g, int64_t dur, run_t *R) {
  int64_t t0 = m_now, last = 0;
  while (m_now - t0 < dur) {
    int64_t t = m_now;
    if (mdj_fb_due(g, t, last)) {
      last = t;
      uint32_t ph = m_phys(mdj_fb_backbuf(g));
      if (ph == m_scan || ph == next_buf)
        R->bad_buf++;
      /* a CUE tap while this frame is drawn */
      if (tap_np >= 0 && g->vs_next_us && g->vs_pend && g->vs_np == tap_np && nplay < 8) {
        play_from[nplay] = m_now + 1000;
        play_to[nplay] = m_now + 4000;
        play_key_end[nplay] = 0;
        nplay++;
        tap_np = -1;
      }
      {
        int x = (int)(rnd() % 400), y = (int)(rnd() % 200);
        uint16_t c = (uint16_t)rnd();
        mdj_fb_fill(g, x, y, 80, 72, c);
      }
      m_adv(5000 + (int64_t)(rnd() % 5001));
      if (ph == m_scan || ph == next_buf)
        R->bad_buf++;
      mdj_fb_flip(g);
      R->frames++;
      if (t >= win0 - 10000000 && t < win0)
        R->nframes_win[0]++;
      if (t >= win1 && t < win1 + 10000000)
        R->nframes_win[1]++;
      /* app_fb_retry: whether a track plays and the keys pressed so far, as the deck lock gives them now, then the
       * retry's step */
      if (g->vs_next_us) {
        int pl = playing(m_now);
        uint32_t sq = keys(m_now);
        int ns = pl || sq != g->vs_seq;
        if (ns) {
          R->ns_t = t;
          R->ns_look = m_now;
          R->ns_prev_look = R->look_t;
        }
        R->look_t = m_now;
        int v0 = vs_calls, np0 = g->vs_np, pd0 = g->vs_pend, r0 = g->vs_retry, why0 = g->vs_why;
        int64_t p0 = m_now;
        char m[MDJ_FB_LINE_FULL];
        call_new = 1;
        int r = mdj_fb_refresh_retry(g, t, !pl, sq, m, sizeof m);
        call_new = 0;
        int nw = vs_calls - v0;
        int64_t pd = m_now - p0;
        if (pl)
          R->waits_playing += nw;
        if (ns)
          R->waits_ns += nw;
        if (nw) {
          R->passes++;
          if (nw > R->max_waits)
            R->max_waits = nw;
          if (pd > R->max_pass)
            R->max_pass = pd;
          if (!np0 && !pd0 && R->retries_begun < 64) {
            int i = R->retries_begun++;
            R->begun[i] = t;
            R->begun_prev[i] = R->last_t;
            R->begun_ns[i] = R->ns_t;
            R->begun_nsl[i] = R->ns_look;
            R->begun_nspl[i] = R->ns_prev_look;
          }
        }
        if (g->vs_retry != r0 && g->vs_retry <= 64)
          R->judged[g->vs_retry - 1] = g->vs_at_us;
        if (why0 && !g->vs_why)
          R->taken_at = t;
        if (r && R->lines < 8) {
          R->line_t[R->lines] = t;
          snprintf(R->line[R->lines++], sizeof R->line[0], "%s", m);
        }
      }
      R->last_t = t;
    }
    m_adv(2000 + (int64_t)(rnd() % 501));
  }
}

/* set i began at the first frame at or after `at`: its frame's time at or after it, the frame before earlier */
static int first_at(const run_t *R, int i, int64_t at) {
  return i < R->retries_begun && R->begun[i] >= at && R->begun_prev[i] < at;
}

/* the last look not still before set i was the first look at or after `at` (a key pressed or a track stopped then) */
static int seen_at(const run_t *R, int i, int64_t at) {
  return i < R->retries_begun && R->begun_nsl[i] >= at && R->begun_nspl[i] < at;
}

static int has(const char *s, const char *w) {
  return strstr(s, w) != 0;
}

static int starts(const char *s, const char *w) {
  return !strncmp(s, w, strlen(w));
}

static int64_t want_settle(const mdj_fb_t *g) {
  return g->vs_us + 2000;
}

/* one retry made by hand on the retry's own path: the start refused (the unit busy for its waits), quiet after it, the
 * waiter then always 0.15 ms late after an edge (each pass counts exactly the panel's refresh), a pass every 45 ms from
 * the retry's due time until it is judged; `late`: the 5th pass's last waiter that much later (its refresh that much
 * over the other nine). The judged retry's why (-1: the start not refused; -2: not judged) */
static int one_retry(mdj_fb_t *g, int64_t per, int64_t late, uint32_t seed) {
  char m[MDJ_FB_LINE_FULL];
  m_reset(per, 7777, 0, 400000, seed);
  start(g);
  lat_q = 0;
  if (!g->vs_why || !g->vs_next_us)
    return -1;
  m_adv(g->vs_next_us - m_now);
  late_pass = 5;
  late_us = late;
  for (int k = 0; k < 12 && !g->vs_retry; k++) {
    call_new = 1;
    mdj_fb_refresh_retry(g, m_now, 1, 0, m, sizeof m);
    call_new = 0;
    m_adv(45000);
  }
  late_pass = 0;
  return g->vs_retry == 1 ? g->vs_why : -2;
}

int main(void) {
  char txt[MDJ_FB_LINE_FULL];
  printf(
      "[1] disturbed first, clean later: measured again 5 s after the start's measurement and every 5 s, while no track plays, until one is taken (DECISIONS Q202)\n");
  {
    /* busy for the first 24 s of the run */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 24000000, 20261201u);
    const char *why = start(&g);
    int sw = g.vs_why, sv = vs_calls;
    mdj_fb_refresh_text(&g, txt, sizeof txt, 0);
    CHECK(
        !why && sv == 12 && sw == 3 && g.vs_next_us == g.vs_t0_us + 5000000 &&
            has(txt, ": more than 2 ms apart; the first wait ") && g.gate_us == MDJ_FB_GATE_US &&
            mdj_fb_settle_us(&g) == 40000,
        "the start, the unit busy (the waiter up to 10 ms late): 12 waits, refused (%s), 40 ms and 40 ms, a retry planned 5 s after its measurement",
        txt);
    win0 = 0;
    win1 = 0;
    run_loop(&g, 40000000, &R);
    int cad = R.retries_begun >= 5 && first_at(&R, 0, g.vs_t0_us + 5000000), n = R.retries_begun;
    int64_t g0 = n ? R.begun[0] - g.vs_t0_us : 0;
    for (int i = 1; i < n; i++)
      if (!first_at(&R, i, R.judged[i - 1] + 5000000))
        cad = 0;
    CHECK(
        cad,
        "retries begun %d, the first %lld.%03lld s after the start's measurement (at the first frame 5 s after it), each next at the first frame 5 s after the last was judged",
        n, (long long)(g0 / 1000000), (long long)(g0 / 1000 % 1000));
    int tk = g.vs_why == 0 && g.vs_retry == n && n == 5 && R.taken_at >= busy_until &&
             R.taken_at - busy_until < 6000000 && g.vs_next_us == 0;
    CHECK(
        tk,
        "taken on retry %d (the first begun after the unit grew quiet, %lld.%lld s after the start: retries 1-%d refused, more than 2 ms apart), %lld.%03lld s after the start; no retry after it",
        g.vs_retry, (long long)((busy_until - g.vs_t0_us) / 1000000),
        (long long)((busy_until - g.vs_t0_us) / 100000 % 10), n - 1, (long long)((g.vs_at_us - g.vs_t0_us) / 1000000),
        (long long)((g.vs_at_us - g.vs_t0_us) / 1000 % 1000));
    int st = g.vs_hi_us - g.vs_lo_us <= 2000 && g.vs_lo_us >= 18680 - 300 && g.vs_hi_us <= 18680 + 300 &&
             g.settle_us == want_settle(&g) && g.settle_us >= g.vs_hi_us && g.settle_us >= 18680 + 1000 &&
             g.gate_us == MDJ_FB_GATE_SYNC_US;
    CHECK(
        st,
        "its ten refreshes %d-%d us (the panel's 18,680 within the waiter's 0.3 ms), drawn again the median + 2 ms after each flip (%d us: at least the slowest measured and 1 ms over the true refresh), a frame at most every 33.3 ms",
        (int)g.vs_lo_us, (int)g.vs_hi_us, (int)g.settle_us);
    const char *L = R.lines ? R.line[R.lines - 1] : "";
    char pre[128];
    long long ds = (g.vs_at_us - g.vs_t0_us + 50000) / 100000;
    snprintf(pre, sizeof pre, "retry 5, %lld.%lld s after the start: the panel refreshes every 18.", ds / 10, ds % 10);
    CHECK(
        !strncmp(L, pre, strlen(pre)) && has(L, ", at most 2 ms apart and all within 15-25 ms; the first wait ") &&
            has(L,
                "; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured 2.") &&
            has(L, "): a buffer is drawn again 20.") &&
            has(L, " ms after the flip that hid it, a frame at most every 33.3 ms") && !has(L, "40 ms"),
        "the success in full, the start's wording after which retry and how long after the start: \"%s\"", L);
    CHECK(
        R.passes == 5 * 10 && R.max_waits <= 3 && !vs_badarg && !vs_badfd && !R.bad_buf,
        "one pass a frame, ten a retry (%d passes for 5 retries), at most 3 waits a pass (%d), each on fb0 with a pointer to 0; no frame drawn into the buffer on show or about to be latched (%d)",
        R.passes, R.max_waits, R.bad_buf);
    mdj_fb_close(&g);
  }
  /* the rule is the start's (Q136): a waiter 2-4 ms late spreads the ten over 2 ms, so every retry is refused; one
   * within 0.3 ms late is taken at once */
  {
    /* "busy" the whole run: 2-6 ms late */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 3333, 0, 500000000, 77u);
    lat_lo = 2000;
    lat_busy = 4000;
    start(&g);
    win0 = win1 = 0;
    run_loop(&g, 60000000, &R);
    int r1 = g.vs_retry, w1 = g.vs_why;
    mdj_fb_close(&g);
    memset(&R, 0, sizeof R);
    m_reset(18680, 3333, 0, 2000000, 78u);
    lat_busy = 10000;
    start(&g);
    int s0 = g.vs_why;
    run_loop(&g, 12000000, &R);
    CHECK(
        r1 >= 10 && w1 == 3 && s0 == 3 && g.vs_retry == 1 && g.vs_why == 0,
        "Q136's rule unchanged on a retry: with the waiter 2-6 ms late after an edge every one of %d retries refused (more than 2 ms apart); the unit quiet from 2 s on, the first retry taken (retry %d)",
        r1, g.vs_retry);
    mdj_fb_close(&g);
    /* a first wait that ended at once (a latched status) but whose waiter ran 1-4 ms late (preempted) looks like one
     * that ended at an edge: the pass counts a part of a refresh, its set spreads far over 2 ms and is refused; never
     * taken with a settle short of the refresh */
    memset(&R, 0, sizeof R);
    m_reset(18680, 3333, 0, 500000, 79u);
    once_lo = 1000;
    once_q = 3000;
    start(&g);
    run_loop(&g, 60000000, &R);
    int bad = 0;
    for (int i = 0; i < R.lines; i++)
      if (!has(R.line[i], "the refresh not taken (10 refreshes measured ") ||
          !has(R.line[i], ": more than 2 ms apart; "))
        bad++;
    CHECK(
        g.vs_retry >= 10 && g.vs_why == 3 && !bad && g.settle_us == MDJ_FB_SETTLE_US,
        "a latched first wait whose waiter ran 1-4 ms late (taken for an edge: the pass counts a part of a refresh): all %d retries refused, more than 2 ms apart (%d lines otherwise), 40 ms kept",
        g.vs_retry, bad);
    mdj_fb_close(&g);
  }
  /* a start taken: no retry, no wait after its twelve */
  {
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 0, 5u);
    start(&g);
    int w = g.vs_why;
    int64_t nx = g.vs_next_us;
    win0 = win1 = 0;
    run_loop(&g, 30000000, &R);
    CHECK(
        w == 0 && nx == 0 && vs_calls == 12 && g.vs_retry == 0 && R.lines == 0,
        "the start's measurement taken (the unit quiet): no retry planned, no wait in 30 s of the main loop after its 12 (%d in all), nothing logged",
        vs_calls);
    mdj_fb_close(&g);
  }
  /* Q136's rule on the retry's own path (the independent check's low 1: a loosening there alone): its range, and its
   * spread */
  {
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(26000, 7777, 0, 0, 301u);
    start(&g);
    int s26 = g.vs_why;
    win0 = win1 = 0;
    run_loop(&g, 30000000, &R);
    int r26 = g.vs_retry, w26 = g.vs_why, ok26 = g.settle_us == MDJ_FB_SETTLE_US && g.gate_us == MDJ_FB_GATE_US;
    mdj_fb_close(&g);
    int a = one_retry(&g, 25000, 0, 302u);
    int ta = a == 0 && g.settle_us == 27000;
    mdj_fb_close(&g);
    int b = one_retry(&g, 25001, 0, 303u);
    mdj_fb_close(&g);
    int c = one_retry(&g, 15000, 0, 304u);
    int tc = c == 0 && g.settle_us == 17000;
    mdj_fb_close(&g);
    int d = one_retry(&g, 14999, 0, 305u);
    mdj_fb_close(&g);
    CHECK(
        s26 == 2 && r26 >= 4 && w26 == 2 && ok26 && ta && b == 2 && tc && d == 2,
        "Q136's range on a retry: a 26 ms panel refused on each of %d retries in 30 s (not all within 15-25 ms), 40 ms kept; the start refused, a retry of a panel of exactly 25 ms and of 15 ms taken (drawn again 27 and 17 ms after each flip), of 25.001 and 14.999 ms refused, not all within 15-25 ms (%d %d %d %d)",
        r26, a, b, c, d);
    int e = one_retry(&g, 18680, 2000, 306u);
    int lo = g.vs_lo_us, hi = g.vs_hi_us;
    mdj_fb_close(&g);
    int f = one_retry(&g, 18680, 2000 + 1, 307u);
    int f2 = g.vs_hi_us - g.vs_lo_us;
    mdj_fb_close(&g);
    int h = one_retry(&g, 18680, 2500, 308u);
    mdj_fb_close(&g);
    int i = one_retry(&g, 18680, 3000, 309u);
    mdj_fb_close(&g);
    CHECK(
        e == 0 && lo == 18680 && hi == 18680 + 2000 && f == 3 && f2 == 2000 + 1 && h == 3 && i == 3,
        "Q136's spread on a retry: one refresh of the ten exactly 2 ms over the other nine taken (%d-%d us), 2.001, 2.5 and 3 ms over refused, more than 2 ms apart (%d %d %d %d)",
        lo, hi, e, f, h, i);
  }

  printf(
      "[2] never while a track plays: no deck playing, scratching, coasting, ramping or in a backspin (mdj_deck_still, [8]), nor a transport key pressed since the look before\n");
  {
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 9000000, 99u);
    /* loaded within seconds, PLAY at 3.5 s, PAUSE at 31 s (the first retry was due at about 6.3 s) */
    nplay = 3;
    play_from[0] = 3500000;
    play_to[0] = 31000000;
    play_key_end[0] = 1;
    /* a retry begins about 1 s later, a PLAY 0.2 s into it interrupts it, PAUSE 0.2 s on */
    play_from[1] = 32200000;
    play_to[1] = 32400000;
    play_key_end[1] = 1;
    /* (taken by then: nothing to retry) */
    play_from[2] = 50000000;
    play_to[2] = 70000000;
    play_key_end[2] = 1;
    start(&g);
    int64_t t0 = g.vs_t0_us;
    win0 = win1 = 0;
    run_loop(&g, 80000000, &R);
    int ok = R.waits_playing == 0 && R.waits_ns == 0 && R.retries_begun == 2 && seen_at(&R, 0, 31000000) &&
             first_at(&R, 0, R.begun_ns[0] + 1000000);
    CHECK(
        ok,
        "no wait in a look that found a track playing or a key pressed since the look before (%d, %d); the retry due 5 s after the start (%lld.%lld s) waited for the track: begun %lld.%03lld s, at the first frame 1 s after the first look that found it stopped (%lld.%03lld s: its PAUSE at 31 s)",
        R.waits_playing, R.waits_ns, (long long)((t0 + 5000000) / 1000000), (long long)((t0 + 5000000) / 100000 % 10),
        (long long)(R.begun[0] / 1000000), (long long)(R.begun[0] / 1000 % 1000), (long long)(R.begun_ns[0] / 1000000),
        (long long)(R.begun_ns[0] / 1000 % 1000));
    int dropped = R.retries_begun == 2 && seen_at(&R, 1, 32400000) && first_at(&R, 1, R.begun_ns[1] + 1000000) &&
                  g.vs_retry == 1 && g.vs_why == 0 && R.taken_at < 50000000 && R.passes >= 13;
    CHECK(
        dropped,
        "a retry a PLAY interrupted 0.2 s in (%d passes made in all) was dropped, not judged: the next begun at the first frame 1 s after the first look that found the track stopped again (%lld.%03lld s), ten passes again, and taken (retry %d: the unit quiet since 10 s)",
        R.passes, (long long)(R.begun[1] / 1000000), (long long)(R.begun[1] / 1000 % 1000), g.vs_retry);
    mdj_fb_close(&g);
  }
  {
    /* a set a track interrupts loses what it collected (vs_np, and the last pass's refresh not yet kept, back to 0),
     * whatever it had */
    mdj_fb_t g;
    m_reset(18680, 7777, 0, 500000000, 7u);
    start(&g);
    char m[MDJ_FB_LINE_FULL];
    int bad = 0;
    m_adv(g.vs_next_us - m_now);
    for (int k = 0; k < 7; k++) {
      mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
      m_adv(45000);
    }
    int np = g.vs_np + g.vs_pend, v0 = vs_calls;
    m_adv(45000);
    mdj_fb_refresh_retry(&g, m_now, 0, 0, m, sizeof m);
    int np1 = g.vs_np + g.vs_pend;
    bad += np1 != 0 || vs_calls != v0 || g.vs_next_us < m_now + 1000000;
    m_adv(500000);
    v0 = vs_calls;
    mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    bad += vs_calls != v0;
    m_adv(600000);
    mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    bad += vs_calls == v0 || g.vs_np != 0 || g.vs_pend != 1;
    CHECK(
        np == 7 && !bad,
        "a look with a track playing drops the 7 refreshes collected (%d left, the last one not yet kept among them) and makes no wait; 0.5 s after it none either; 1.1 s after it a new set begins (its 1st pass, not yet kept)",
        np1);
    mdj_fb_close(&g);
  }
  {
    /* a PLAY landing during a set's tenth pass (the 1 ms reader acts on it while the main loop waits): that pass is not
     * kept and the set not judged, whether the track is left playing (the next look finds it) or tapped, PAUSE 5 ms on,
     * within the pass (only the keys show it) */
    int ok = 1;
    int64_t gap[2] = {0, 0};
    int pas[2] = {0, 0};
    for (int v = 0; v < 2; v++) {
      mdj_fb_t g;
      run_t R;
      memset(&R, 0, sizeof R);
      m_reset(18680, 7777, 0, 400000, (uint32_t)(220 + v));
      start(&g);
      int sw = g.vs_why;
      /* PLAY during the tenth pass's second wait; PAUSE 2 s or 5 ms later */
      tap_pass = 10;
      tap_wait = 2;
      tap_len = v ? 5000 : 2000000;
      tap_key_end = 1;
      win0 = win1 = 0;
      run_loop(&g, 20000000, &R);
      pas[v] = R.passes;
      gap[v] = R.retries_begun >= 2 ? R.begun[1] - R.begun_ns[1] : 0;
      ok &= sw != 0 && nplay == 1 && R.retries_begun == 2 && R.passes == 20 && g.vs_retry == 1 && g.vs_why == 0 &&
            R.lines == 1 && seen_at(&R, 1, play_to[0]) && first_at(&R, 1, R.begun_ns[1] + 1000000);
      mdj_fb_close(&g);
    }
    CHECK(
        ok,
        "a PLAY landing during a set's tenth pass, the track left playing 2 s or tapped (PAUSE 5 ms on, within the pass): that pass not kept, the set not judged but dropped, the next begun at the first frame 1 s after the first look that found the track stopped (%lld.%03lld and %lld.%03lld s after it), ten passes again and taken (%d and %d passes in all)",
        (long long)(gap[0] / 1000000), (long long)(gap[0] / 1000 % 1000), (long long)(gap[1] / 1000000),
        (long long)(gap[1] / 1000 % 1000), pas[0], pas[1]);
  }
  {
    /* a CUE tap shorter than a frame, pressed and let go between two looks (while a frame is drawn), the deck still at
     * both looks: only the key shows it — the set dropped and the next pass held 1 s from the look that saw it */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 400000, 230u);
    start(&g);
    int sw = g.vs_why;
    tap_np = 4;
    win0 = win1 = 0;
    run_loop(&g, 20000000, &R);
    int64_t gp = R.retries_begun >= 2 ? R.begun[1] - R.begun_ns[1] : 0;
    CHECK(
        sw && tap_np < 0 && nplay == 1 && R.retries_begun == 2 && R.passes == 15 && g.vs_retry == 1 && g.vs_why == 0 &&
            seen_at(&R, 1, play_to[0]) && R.begun_nspl[1] < play_from[0] && first_at(&R, 1, R.begun_ns[1] + 1000000),
        "a CUE tap pressed and let go while a frame is drawn, a set's 5th pass not yet kept (the deck still at both looks; the key counted): the set dropped (%d passes in all: 5 dropped, 10 taken), the next begun at the first frame 1 s after the look that saw it (%lld.%03lld s after it)",
        R.passes, (long long)(gp / 1000000), (long long)(gp / 1000 % 1000));
    mdj_fb_close(&g);
  }

  printf(
      "[3] a pass's bound, a track loaded and paused: at most 3 waits, one refresh, at most two refreshes + 1 ms + the last wake-up\n");
  {
    static const int64_t per[4] = {15000, 18680, 19116, 25000};
    int bad = 0, n2 = 0, n3 = 0, nall = 0, badref = 0, judged = 0;
    int64_t worst[4] = {0};
    for (int pi = 0; pi < 4; pi++) {
      mdj_fb_t g;
      m_reset(per[pi], (int64_t)(pi * 4111 + 977), 0, 0, (uint32_t)(31 + pi));
      start(&g);
      /* (a retry due: as after a refused start) */
      g.vs_why = 3;
      g.vs_next_us = m_now;
      char m[MDJ_FB_LINE_FULL];
      for (int k = 0, np = 0; np < 400 && k < 2000; k++) {
        m_adv((int64_t)(rnd() % 60000));
        int v0 = vs_calls, c0 = g.vs_np + g.vs_pend, r0 = g.vs_retry;
        int64_t p0 = m_now;
        mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
        int nw = vs_calls - v0;
        int64_t pd = m_now - p0;
        if (g.vs_retry != r0) {
          /* the set judged at the look after its tenth pass, no pass in it (taken: due again, to go on measuring) */
          judged++;
          if (nw)
            bad++;
          g.vs_why = 3;
          g.vs_next_us = m_now;
          g.settle_us = MDJ_FB_SETTLE_US;
          g.gate_us = MDJ_FB_GATE_US;
          continue;
        }
        np++;
        nall++;
        if (nw == 2)
          n2++;
        else if (nw == 3)
          n3++;
        else
          bad++;
        /* (the bound's 1 ms a literal: a change of MDJ_FB_VS_ONCE_US cannot move it) */
        if (pd > 2 * per[pi] + 1000 + lat_lo + lat_q)
          bad++;
        if (pd > worst[pi])
          worst[pi] = pd;
        /* one refresh a pass, kept by the next look */
        if (g.vs_np + g.vs_pend != c0 + 1 || !g.vs_pend)
          bad++;
        {
          int64_t d = g.vs_d[g.vs_np];
          if (d < per[pi] - lat_q || d > per[pi] + lat_q)
            badref++;
        }
      }
      mdj_fb_close(&g);
    }
    CHECK(
        !bad && !badref && nall == 1600 && judged == 4 * 39 && n2 > 100 && n3 > 100 && worst[1] <= 40000,
        "%d passes at 15, 18.68, 19.116 and 25 ms panels, called 0-60 ms apart: %d of 2 waits (the first ended at an edge), %d of 3 (at once, latched), none other; each one refresh, a whole one (%d not), kept by the next look (%d sets judged there, no pass in it); the longest %lld.%lld, %lld.%lld, %lld.%lld and %lld.%lld ms, within two refreshes + 1 ms + the last wake-up (at the first unit's 18.68 ms at most 40 ms)",
        nall, n2, n3, badref, judged, (long long)(worst[0] / 1000), (long long)(worst[0] / 100 % 10),
        (long long)(worst[1] / 1000), (long long)(worst[1] / 100 % 10), (long long)(worst[2] / 1000),
        (long long)(worst[2] / 100 % 10), (long long)(worst[3] / 1000), (long long)(worst[3] / 100 % 10));
  }
  {
    /* the same with the unit busy (the waiter up to 10 ms late after an edge, as at power-on, when the retries run):
     * the stated bound holds */
    static const int64_t per[4] = {15000, 18680, 19116, 25000};
    int bad = 0, nall = 0;
    int64_t worst[4] = {0};
    for (int pi = 0; pi < 4; pi++) {
      mdj_fb_t g;
      m_reset(per[pi], (int64_t)(pi * 4111 + 977), 0, 500000000, (uint32_t)(41 + pi));
      start(&g);
      g.vs_why = 3;
      g.vs_next_us = m_now;
      char m[MDJ_FB_LINE_FULL];
      for (int k = 0, np = 0; np < 400 && k < 2000; k++) {
        m_adv((int64_t)(rnd() % 60000));
        int v0 = vs_calls, r0 = g.vs_retry;
        int64_t p0 = m_now;
        mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
        int nw = vs_calls - v0;
        int64_t pd = m_now - p0;
        if (g.vs_retry != r0) {
          if (nw)
            bad++;
          g.vs_why = 3;
          g.vs_next_us = m_now;
          g.settle_us = MDJ_FB_SETTLE_US;
          g.gate_us = MDJ_FB_GATE_US;
          continue;
        }
        np++;
        nall++;
        if (nw < 2 || nw > 3)
          bad++;
        if (pd > 2 * per[pi] + 1000 + lat_lo + lat_busy)
          bad++;
        if (pd > worst[pi])
          worst[pi] = pd;
      }
      mdj_fb_close(&g);
    }
    CHECK(
        !bad && nall == 1600 && worst[1] > 40000 && worst[1] <= 2 * 18680 + 1000 + 150 + 10000,
        "the unit busy (the waiter up to 10 ms late after an edge, as at power-on), %d passes: the longest %lld.%lld, %lld.%lld, %lld.%lld and %lld.%lld ms, within two refreshes + 1 ms + the waiter's 10.15 ms (at the first unit's 18.68 ms at most 48.5 ms; quiet, above, at most 38.8 ms)",
        nall, (long long)(worst[0] / 1000), (long long)(worst[0] / 100 % 10), (long long)(worst[1] / 1000),
        (long long)(worst[1] / 100 % 10), (long long)(worst[2] / 1000), (long long)(worst[2] / 100 % 10),
        (long long)(worst[3] / 1000), (long long)(worst[3] / 100 % 10));
  }
  {
    /* 2,000 retries on panels of 15-25 ms at random phases, the passes 0-60 ms apart (2 or 3 waits), the waiter
     * 0.15-0.45 ms late after an edge, and in half of them every latched first wait's waiter 1-3 ms late (taken for an
     * edge: the pass counts a part of a refresh). Every retry taken leaves a settle at least the true refresh and the
     * slowest refresh measured: a part of a refresh is 1 ms or more short of it, so its set is refused for the spread,
     * or all ten lie within 2 ms under the refresh */
    int took = 0, took_mis = 0, short_ = 0, refused = 0;
    char m[MDJ_FB_LINE_FULL];
    for (int k = 0; k < 2000; k++) {
      mdj_fb_t g;
      lcg = (uint32_t)(900 + k);
      int64_t T = 15000 + (int64_t)(rnd() % 10001), ph = 1 + (int64_t)(rnd() % (uint32_t)T);
      m_reset(T, ph, 0, 0, (uint32_t)(900 + k));
      if (k & 1) {
        once_lo = 1000;
        once_q = 2000;
      }
      start(&g);
      /* (a retry due, as after a refused start) */
      g.vs_why = 3;
      g.vs_next_us = m_now;
      g.settle_us = MDJ_FB_SETTLE_US;
      g.gate_us = MDJ_FB_GATE_US;
      for (int j = 0; j < 40 && g.vs_retry == 0; j++) {
        m_adv((int64_t)(rnd() % 60000));
        mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
      }
      if (g.vs_retry && !g.vs_why) {
        took++;
        took_mis += k & 1;
        if (g.settle_us < T || g.settle_us < g.vs_hi_us)
          short_++;
      } else if (g.vs_retry)
        refused++;
      mdj_fb_close(&g);
    }
    CHECK(
        !short_ && took + refused == 2000 && took >= 900,
        "2,000 retries at 15-25 ms panels, random phases, passes 0-60 ms apart, half with every latched first wait's waiter 1-3 ms late (taken for an edge): %d taken (%d of them with such waiters), %d refused; every one taken drawn again at least the true refresh and the slowest measured after each flip (%d not)",
        took, took_mis, refused, short_);
  }
  {
    /* in the main loop, a track loaded and paused: what a retry adds to anything the loop does next (a key through the
     * mailbox, the jog's ring, a frame) */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 1234, 0, 0, 41u);
    start(&g);
    g.vs_why = 3;
    g.vs_next_us = m_now + 5000000;
    win0 = win1 = 0;
    run_loop(&g, 20000000, &R);
    CHECK(
        R.passes >= 10 && R.max_pass <= 2 * 18680 + 1000 + lat_lo + lat_q && R.max_pass <= 40000,
        "in the main loop (a pass right after each frame's flip): the longest pass %lld.%lld ms, the most a retry adds to a key's handling, the jog's ring or the next frame (about a frame: 40 ms)",
        (long long)(R.max_pass / 1000), (long long)(R.max_pass / 100 % 10));
    mdj_fb_close(&g);
  }

  printf("[4] the switch to the refresh's pace: from the frame after the set is judged, as when taken at the start\n");
  {
    int bad = 0, runs = 0;
    double lo_b = 1e9, hi_b = 0, lo_a = 1e9;
    static const int64_t lat[3] = {0, -4 * 65, 12 * 65};
    for (int li = 0; li < 3; li++) {
      mdj_fb_t g;
      run_t R;
      memset(&R, 0, sizeof R);
      m_reset(18680, 7777, lat[li], 24000000, (uint32_t)(500 + li));
      start(&g);
      win0 = 1000000 + 24000000;
      win1 = 1000000 + 40000000;
      run_loop(&g, 60000000, &R);
      double b = R.nframes_win[0] / 10.0, a = R.nframes_win[1] / 10.0;
      if (b < lo_b)
        lo_b = b;
      if (b > hi_b)
        hi_b = b;
      if (a < lo_a)
        lo_a = a;
      bad += R.bad_buf || g.vs_why || g.gate_us != MDJ_FB_GATE_SYNC_US || mdj_fb_settle_us(&g) != want_settle(&g);
      runs++;
      /* the gate: a frame 33,334 us after the last one began is due, 33,333 not (40 ms before) */
      bad += mdj_fb_due(&g, m_now + 100000, m_now + 100000 - 33333) ||
             !mdj_fb_due(&g, m_now + 100000, m_now + 100000 - 33334);
      mdj_fb_close(&g);
    }
    {
      mdj_fb_t g;
      m_reset(18680, 7777, 0, 500000000, 9u);
      start(&g);
      g.vs_next_us = m_now;
      lat_busy = 0;
      busy_until = 0;
      char m[MDJ_FB_LINE_FULL];
      int pre = 0;
      int64_t lf = m_now;
      for (int k = 0; k < 11; k++) {
        pre += mdj_fb_due(&g, lf + 40000, lf) || !mdj_fb_due(&g, lf + 40001, lf);
        m_adv(45000);
        mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
        lf = m_now;
      }
      bad += pre || g.vs_why || g.vs_retry != 1 || !mdj_fb_due(&g, lf + 33334, lf) ||
             mdj_fb_settle_us(&g) != want_settle(&g);
      CHECK(
          !bad && runs == 3 && lo_b <= 21.5 && lo_a >= 28,
          "taken on a retry: the 40 ms gate until the set is judged, at the look after its tenth pass (%d wrong), the 33.3 ms one and the median + 2 ms from the next frame on; in the main loop at the LCDIF's three latch points (at the edge, 4 lines before it, 12 after): no frame into the buffer on show or about to be latched, %.1f-%.1f frames a second in the 10 s before (retries running), at least %.1f in 10 s after (28 at least)",
          pre, lo_b, hi_b, lo_a);
      mdj_fb_close(&g);
    }
  }

  printf("[5] a timeout or an error of the wait stays final: the kernel's wait does not work\n");
  {
    static const struct {
      int mode;
      const char *say;
    } fm[5] = {{1, "timed out, no VSYNC interrupt within 0.1 s"},
               {2, "a signal ended it"},
               {3, "Invalid argument"},
               {4, "it answered 0, not the wait"},
               {5, "it answered 11, not the wait"}};

    int okS = 0, okR = 0;
    for (int i = 0; i < 5; i++) {
      mdj_fb_t g;
      run_t R;
      memset(&R, 0, sizeof R);
      m_reset(18680, 7777, 0, 0, (uint32_t)(60 + i));
      vs_mode = fm[i].mode;
      vs_fail_at = 1;
      start(&g);
      int v0 = vs_calls;
      win0 = win1 = 0;
      run_loop(&g, 30000000, &R);
      okS += g.vs_why == 1 && v0 == 1 && vs_calls == 1 && g.vs_next_us == 0 && R.lines == 0 &&
             g.gate_us == MDJ_FB_GATE_US && mdj_fb_settle_us(&g) == 40000;
      mdj_fb_close(&g);
    }
    CHECK(
        okS == 5,
        "at the start (a timeout, a signal, EINVAL, an answer of 0 or 11 at the first wait): no retry planned, no wait in 30 s of the main loop after the one, 40 ms kept (%d of 5)",
        okS);
    /* (pass, wait): the first pass's three (its first latched, so 3 waits), the 6th's first */
    static const int fp[4][2] = {{1, 1}, {1, 2}, {1, 3}, {6, 1}};
    static const char *const of[4] = {"2 or 3", "3", "3", "2 or 3"}; /* (a pass's first wait: 2 or 3 to come) */
    for (int i = 0; i < 5; i++)
      for (int c = 0; c < 4; c++) {
        mdj_fb_t g;
        run_t R;
        memset(&R, 0, sizeof R);
        m_reset(18680, 7777, 0, 500000, (uint32_t)(70 + i * 4 + c));
        start(&g);
        /* (the unit quiet after the start) */
        vs_mode = fm[i].mode;
        fail_pass = fp[c][0];
        fail_w = fp[c][1];
        win0 = win1 = 0;
        run_loop(&g, 9000000, &R);
        int v = vs_calls;
        run_loop(&g, 60000000, &R);
        const char *L = R.lines ? R.line[0] : "";
        char say[96];
        snprintf(say, sizeof say, "the refresh not measured (FBIO_WAITFORVSYNC, wait %d of a pass's %s: ", fp[c][1],
                 of[c]);
        int ok =
            v == vs_fail_at && pass_no == fp[c][0] && vs_calls == v && g.vs_why == 1 && g.vs_retry == 1 &&
            g.vs_next_us == 0 && R.lines == 1 && starts(L, "retry 1, ") && g.vs_calls == fp[c][1] &&
            has(L, " s after the start: ") && has(L, say) && has(L, fm[i].say) &&
            has(L,
                "): a buffer is drawn again 40.0 ms after the flip that hid it, a frame at most every 40 ms, as before; no more retries") &&
            g.gate_us == MDJ_FB_GATE_US && mdj_fb_settle_us(&g) == 40000;
        okR += ok;
        if (!ok)
          printf("  mode %d at pass %d wait %d: %d/%d waits, why %d, retry %d, lines %d: %s\n", fm[i].mode, fp[c][0],
                 fp[c][1], v, vs_calls, g.vs_why, g.vs_retry, R.lines, L);
        if (i == 0 && c == 1) {
          mdj_fb_refresh_text(&g, txt, sizeof txt, 1);
          okR +=
              10 *
              (starts(txt, "the refresh not measured on retry 1, ") &&
               has(txt,
                   " s after the start (FBIO_WAITFORVSYNC, wait 2 of a pass's 3: timed out, no VSYNC interrupt within 0.1 s); drawn again 40.0 ms after each flip"));
        }
        mdj_fb_close(&g);
      }
    CHECK(
        okR == 20 + 10,
        "in a retry's pass, at the 1st, 2nd or 3rd wait of its first pass or the 1st of its 6th (a timeout, a signal, EINVAL, 0, 11): that retry ends with one line, \"retry 1, S s after the start: the refresh not measured (FBIO_WAITFORVSYNC, wait N of a pass's 3 | 2 or 3: WHY): ... 40 ms, as before; no more retries\", no wait in the next 60 s, 40 ms kept, the minute's line \"not measured on retry 1, ...\" (%d of 30)",
        okR);
  }
  {
    /* which wait of which pass: a pass begun less than a refresh after the last wait ended (its first wait ends at the
     * next edge) has 2 */
    mdj_fb_t g;
    m_reset(18680, 7777, 0, 400000, 240u);
    start(&g);
    lat_q = 0;
    int sw = g.vs_why;
    char m[MDJ_FB_LINE_FULL] = "";
    m_adv(g.vs_next_us - m_now);
    /* pass 1: its first wait latched, 3 waits */
    call_new = 1;
    mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    call_new = 0;
    int w1 = vs_calls;
    /* pass 2, 1 ms after: its first wait ends at the next edge */
    m_adv(1000);
    vs_mode = 1;
    fail_pass = 2;
    fail_w = 2;
    call_new = 1;
    int r = mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    call_new = 0;
    CHECK(
        sw && w1 == 12 + 3 && r == 1 && g.vs_why == 1 && g.vs_calls == 2 && g.vs_retry == 1 &&
            has(m,
                ": the refresh not measured (FBIO_WAITFORVSYNC, wait 2 of a pass's 2: timed out, no VSYNC interrupt within 0.1 s)") &&
            has(m, "; no more retries"),
        "a pass begun 1 ms after the last (its first wait ended at an edge: a pass of 2 waits) whose second wait timed out: \"%s\"",
        m);
    mdj_fb_close(&g);
  }

  printf("[6] the log bounded: the first 3 retries refused in full, the rest only counted; the one taken in full\n");
  {
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 60000000, 123u);
    start(&g);
    win0 = win1 = 0;
    run_loop(&g, 80000000, &R);
    int ok = R.lines == 4 && g.vs_why == 0 && g.vs_retry >= 11;
    for (int i = 0; i < 3 && ok; i++) {
      char pre[32];
      snprintf(pre, sizeof pre, "retry %d, ", i + 1);
      const char *L = R.line[i];
      ok =
          !strncmp(L, pre, strlen(pre)) &&
          has(L, " s after the start: the refresh not taken (10 refreshes measured ") && has(L, "; the first wait ") &&
          has(L,
              "): a buffer is drawn again 40.0 ms after the flip that hid it, a frame at most every 40 ms, as before") &&
          (i < 2 ? !has(L, "; the next retries")
                 : has(L, "as before; the next retries only counted, in the minute's line"));
    }
    char pre[32];
    snprintf(pre, sizeof pre, "retry %d, ", g.vs_retry);
    ok = ok && !strncmp(R.line[3], pre, strlen(pre)) &&
         has(R.line[3], " s after the start: the panel refreshes every 18.");
    CHECK(
        ok,
        "the unit busy for 60 s: %d retries, 4 lines (%d): retries 1-3 refused in full, the 3rd saying the rest are only counted, nothing for retries 4-%d, and retry %d taken in full",
        g.vs_retry, R.lines, g.vs_retry - 1, g.vs_retry);
    if (!ok)
      for (int i = 0; i < R.lines; i++)
        printf("    %s\n", R.line[i]);
    mdj_fb_close(&g);
  }

  printf(
      "[7] the minute's line (mdj_fb_refresh_text, brief) says where the refresh stands; every line fits the player's buffers\n");
  {
    mdj_fb_t g;
    char b[MDJ_FB_LINE_BRIEF], m[MDJ_FB_LINE_FULL] = "";
    int ok = 0;
    m_reset(18680, 7777, 0, 0, 1u);
    /* (the waiter always 0.15 ms late: the ten exactly 18.68 ms) */
    lat_q = 0;
    start(&g);
    mdj_fb_refresh_text(&g, b, sizeof b, 1);
    ok += !strcmp(b, "the refresh taken at the start: 18.68 ms, 53.5 Hz; drawn again 20.7 ms after each flip");
    if (!ok)
      printf("    %s\n", b);
    mdj_fb_close(&g);
    m_reset(18680, 7777, 0, 500000000, 2u);
    start(&g);
    mdj_fb_refresh_text(&g, b, sizeof b, 1);
    ok += starts(b, "the refresh not taken yet after 0 retries (at the start: 10 refreshes measured ") &&
          has(b, " ms: more than 2 ms apart); drawn again 40.0 ms after each flip");
    {
      int64_t t;
      /* (bounded: 90 s of frames) */
      for (int k = 0; g.vs_retry < 1 && k < 2000; k++) {
        m_adv(45000);
        t = m_now;
        mdj_fb_refresh_retry(&g, t, 1, 0, m, sizeof m);
      }
      mdj_fb_refresh_text(&g, b, sizeof b, 1);
      ok += starts(b, "the refresh not taken yet after 1 retry (the last: 10 refreshes measured ") &&
            has(b, ": more than 2 ms apart); drawn again 40.0 ms after each flip");
      for (int k = 0; g.vs_retry < 2 && k < 2000; k++) {
        m_adv(45000);
        t = m_now;
        mdj_fb_refresh_retry(&g, t, 1, 0, m, sizeof m);
      }
      mdj_fb_refresh_text(&g, b, sizeof b, 1);
      ok += starts(b, "the refresh not taken yet after 2 retries (the last: 10 refreshes measured ");
      busy_until = 0;
      for (int k = 0; g.vs_why && k < 2000; k++) {
        m_adv(45000);
        t = m_now;
        mdj_fb_refresh_retry(&g, t, 1, 0, m, sizeof m);
      }
      char w[96];
      long long ds = (g.vs_at_us - g.vs_t0_us + 50000) / 100000;
      snprintf(w, sizeof w, "the refresh taken on retry 3, %lld.%lld s after the start: 18.", ds / 10, ds % 10);
      mdj_fb_refresh_text(&g, b, sizeof b, 1);
      ok += starts(b, w) && has(b, " Hz; drawn again 20.") && has(b, " ms after each flip");
    }
    mdj_fb_close(&g);
    /* a 26 ms panel: refused for the range, a retry all the same */
    m_reset(26000, 7777, 0, 0, 3u);
    start(&g);
    mdj_fb_refresh_text(&g, b, sizeof b, 1);
    ok += g.vs_why == 2 && g.vs_next_us != 0 &&
          starts(b, "the refresh not taken yet after 0 retries (at the start: 10 refreshes measured 25.") &&
          has(b, " ms: not all within 15-25 ms); drawn again 40.0 ms after each flip");
    /* the first look after 5 minutes (DECISIONS Q205) */
    m_adv(g.vs_t0_us + MDJ_FB_VS_UNTIL_US + 1 - m_now);
    int r = mdj_fb_refresh_retry(&g, m_now, 0, 0, m, sizeof m);
    mdj_fb_refresh_text(&g, b, sizeof b, 1);
    ok +=
        r && g.vs_over &&
        starts(
            b,
            "the refresh not taken after 0 retries, none after the first 5 minutes (at the start: 10 refreshes measured 25.") &&
        has(b, " ms: not all within 15-25 ms); drawn again 40.0 ms after each flip") &&
        starts(m, "the retries ended 300.0 s after the start (DECISIONS Q205): ") &&
        !strcmp(m + strlen("the retries ended 300.0 s after the start (DECISIONS Q205): "), b);
    mdj_fb_close(&g);
    m_reset(18680, 7777, 0, 0, 4u);
    vs_mode = 1;
    vs_fail_at = 1;
    start(&g);
    mdj_fb_refresh_text(&g, b, sizeof b, 1);
    ok += !strcmp(
        b,
        "the refresh not measured at the start (FBIO_WAITFORVSYNC, wait 1 of 12: timed out, no VSYNC interrupt within 0.1 s); drawn again 40.0 ms after each flip");
    mdj_fb_close(&g);
    if (ok != 8)
      printf("    %s\n", b);
    CHECK(
        ok == 8,
        "taken at the start; not taken yet after 0 retries (the start's figures), after 1 retry and after 2 (the last one's); taken on retry 3, S s after the start; a 26 ms panel not taken yet (not all within 15-25 ms), then, its 5 minutes past, not taken after 0 retries, none after the first 5 minutes (the same words in the line that ends them); not measured at the start, as before (%d of 8: \"%s\")",
        ok, b);
    /* the widest figures: every time 999,999,999 us, the retries 2^31-1, the start and the last judged 2^62 us apart,
     * the longest reason; each line in a buffer of the player's size, MDJ_FB_LINE_FULL or MDJ_FB_LINE_BRIEF, with a
     * byte to spare (no truncation) */
    mdj_fb_t z;
    int fit = 0;
    size_t wf = 0, wb = 0;
    char full[MDJ_FB_LINE_FULL], brief[MDJ_FB_LINE_BRIEF];
    for (int k = 0; k < 7; k++) {
      memset(&z, 0, sizeof z);
      z.vs_calls = 12;
      z.vs_retry = 2147483647;
      z.vs_t0_us = 0;
      z.vs_at_us = (int64_t)1 << 62;
      z.vs_us = z.vs_lo_us = z.vs_hi_us = z.vs_first_us = 999999999;
      /* (0 taken; 1, 2 a wait failed: its 12th, its 1st of a pass's 2 or 3; 3, 4 refused; 5, 6 refused, the retries
       * over) */
      z.settle_us = k == 0 ? 999999999 : MDJ_FB_SETTLE_US;
      z.vs_why = k < 5 ? (k < 2 ? k : k - 1) : k - 3;
      if (k == 2)
        z.vs_calls = 1;
      if (z.vs_why == 1) {
        z.vs_r = -1;
        z.vs_err = EILSEQ;
      }
      if (k < 5) {
        mdj_fb_refresh_said(&z, full, sizeof full);
      } else
        mdj_fb_refresh_over(&z, (int64_t)1 << 62, full, sizeof full);
      mdj_fb_refresh_text(&z, brief, sizeof brief, 1);
      /* (its last words, as the 3rd refused retry's) */
      size_t lf = strlen(full) +
                  (k == 3 || k == 4 ? strlen("; the next retries only counted, in the minute's line") : 0),
             lb = strlen(brief);
      fit += lf < sizeof full - 1 && lb < sizeof brief - 1 && has(brief, "after each flip") &&
             (k < 5 ? has(full, k == 1 || k == 2 ? "; no more retries" : "a frame at most every")
                    : has(full, "none after the first 5 minutes"));
      if (z.vs_why != 1) {
        if (lf > wf)
          wf = lf;
        if (lb > wb)
          wb = lb;
      }
    }
    CHECK(
        fit == 7,
        "at their widest (2^31-1 retries, 2^62 us after the start, every figure 999,999,999 us, the longest reason) a retry's line and the one that ends the retries fit the player's buffer for them, MDJ_FB_LINE_FULL (%d B; the widest but a failure's %d B, with its last words), the minute's line its MDJ_FB_LINE_BRIEF (%d B; %d B): taken, a wait failed, refused, the retries over (%d of 7)",
        MDJ_FB_LINE_FULL, (int)wf, MDJ_FB_LINE_BRIEF, (int)wb, fit);
  }

  printf(
      "[8] mdj_deck_still: a track loaded and paused is still; a deck playing, scratching, coasting, ramping or in a backspin is not\n");
  {
    uint32_t F = 44100 * 20;
    int16_t *src = malloc((size_t)F * 4);
    for (uint32_t i = 0; i < F; i++) {
      src[2 * i] = (int16_t)((i / 8) & 0x7fff);
      src[2 * i + 1] = src[2 * i];
    }
    static mdj_beat_t bt[64];
    uint32_t BL = (uint32_t)((uint64_t)44100 * 6000 / 12800);
    for (int i = 0; i < 64; i++) {
      bt[i].frame = (uint32_t)i * BL;
      bt[i].bpm100 = 12800;
      bt[i].beat = (uint8_t)(i % 4 + 1);
    }
    mdj_grid_t gr = {bt, 64};
    static mdj_deck_t d;
    static int16_t buf[1024 * 2];
    int ok = 0, n = 0;
#define FRESH()                           \
  do {                                    \
    mdj_deck_free(&d);                    \
    mdj_deck_init(&d, src, F, 44100, gr); \
    d.quantize = 0;                       \
    d.ticks_per_rev = 3840;               \
    mdj_clock_seek(&d.clk, 8 * BL);       \
  } while (0)
#define RUN(fr)                            \
  do {                                     \
    uint32_t r_ = (fr);                    \
    while (r_) {                           \
      uint32_t k_ = r_ > 1024 ? 1024 : r_; \
      mdj_deck_render(&d, buf, k_);        \
      r_ -= k_;                            \
    }                                      \
  } while (0)
#define IS(c, still)                                            \
  do {                                                          \
    n++;                                                        \
    ok += (c) && mdj_deck_still(&d) == (still);                 \
    if (!((c) && mdj_deck_still(&d) == (still)))                \
      printf("    case %d: still %d\n", n, mdj_deck_still(&d)); \
  } while (0)
    /* loaded, paused */
    memset(&d, 0, sizeof d);
    FRESH();
    IS(1, 1);
    /* PLAY, then PAUSE (CDJ mode: no brake) */
    mdj_play_pause(&d);
    IS(d.clk.playing, 0);
    RUN(4410);
    mdj_play_pause(&d);
    IS(!d.clk.playing, 1);
    /* the CUE preview */
    mdj_cue_press(&d);
    IS(d.cue_held && d.clk.playing, 0);
    mdj_cue_release(&d);
    IS(!d.clk.playing, 1);
    /* a hot cue pressed on a paused deck plays */
    d.hot[0] = 4 * BL;
    mdj_hot_press(&d, 0, 0);
    IS(d.clk.playing, 0);
    FRESH();
    /* VINYL: the start ramp */
    d.vinyl = 1;
    d.brake_frames = 44100;
    d.start_frames = 44100;
    mdj_play_pause(&d);
    IS(d.ramp_dir > 0, 0);
    /* the brake, then paused */
    RUN(44100 + 2048);
    mdj_play_pause(&d);
    IS(d.ramp_dir < 0, 0);
    RUN(44100 + 2048);
    IS(!d.clk.playing && !d.ramp_dir, 1);
    /* SLIP PAUSE */
    FRESH();
    d.vinyl = 1;
    mdj_slip_set(&d, 1);
    mdj_play_pause(&d);
    RUN(4410);
    mdj_play_pause(&d);
    IS(d.slip_paused && !d.clk.playing, 0);
    /* a hand on the platter */
    FRESH();
    d.vinyl = 1;
    mdj_jog(&d, 0, 2000, 1);
    IS(d.touched, 0);
    mdj_jog(&d, 0, 2000, 0);
    RUN(2048);
    IS(!d.touched && !d.coast, 1);
    /* a hand resting on a moving deck; a coast; a backspin (the jog model sets them: backspin_test and scratch_test
     * drive it) */
    FRESH();
    d.tb = 1;
    IS(1, 0);
    d.tb = 0;
    d.coast = +1;
    IS(1, 0);
    d.coast = -1;
    IS(1, 0);
    d.coast = 0;
    IS(1, 1);
    /* SEARCH's step on a paused deck, then the frame search fades out */
    FRESH();
    mdj_search(&d, +1);
    IS(d.pj || d.search_step, 0);
    mdj_search(&d, 0);
    RUN(44100);
    IS(!d.pj && !d.search_step, 1);
    /* the jog turned on a paused deck (CDJ mode): the frame search */
    FRESH();
    mdj_jog(&d, 96, 2000, 0);
    IS(d.pj, 0);
    RUN(44100);
    IS(!d.pj, 1);
    FRESH();
    d.scan = +1;
    IS(1, 0);
    d.scan = 0;
    d.search_step = 2;
    IS(1, 0);
    d.search_step = 0;
    IS(1, 1);
    /* a ramp on its own (the deck's ramps above play too: the term itself) */
    FRESH();
    d.ramp_dir = +1;
    IS(1, 0);
    d.ramp_dir = -1;
    IS(1, 0);
    d.ramp_dir = 0;
    IS(1, 1);
    CHECK(
        ok == n && n == 26,
        "%d of %d: still when loaded and paused, and after PAUSE, the CUE release, the brake's end, the hand let go and the frame search's fade; not still playing, in the CUE preview, on a hot cue, in VINYL's start ramp and brake, in SLIP PAUSE, with a hand on the platter or resting on a moving deck, in a coast or a backspin, in the frame search, SEARCH's step or scan, or a ramp on its own",
        ok, n);
    mdj_deck_free(&d);
    free(src);
  }

  printf(
      "[9] only in the first 5 minutes (DECISIONS Q205): no pass begins later than 300 s after the start's measurement; then one line, and the 40 ms pace for the rest of the run\n");
  { /* the unit busy for the whole run: every retry refused, every 5 s, until the limit */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 1000000000, 905u);
    start(&g);
    int64_t T0 = g.vs_t0_us;
    win0 = win1 = 0;
    run_loop(&g, 400000000, &R);
    char b[MDJ_FB_LINE_BRIEF];
    mdj_fb_refresh_text(&g, b, sizeof b, 1);
    int ends = 0, last = -1;
    for (int i = 0; i < R.lines; i++)
      if (starts(R.line[i], "the retries ended ")) {
        ends++;
        last = i;
      }
    const char *E = "the retries ended 300.0 s after the start (DECISIONS Q205): ";
    char want[192];
    snprintf(
        want, sizeof want,
        "%sthe refresh not taken after %d retries, none after the first 5 minutes (the last: 10 refreshes measured ", E,
        g.vs_retry);
    const char *L = last >= 0 ? R.line[last] : "";
    int ok = ends == 1 && last == 3 && R.lines == 4 && starts(L, want) &&
             has(L, ": more than 2 ms apart); drawn again 40.0 ms after each flip") && !strcmp(b, L + strlen(E)) &&
             g.vs_over && !g.vs_next_us && g.vs_why == 3 && g.vs_retry >= 40 && pass_t_max <= T0 + MDJ_FB_VS_UNTIL_US &&
             pass_t_max > T0 + MDJ_FB_VS_UNTIL_US - 10000000 && wait_t_max <= T0 + MDJ_FB_VS_UNTIL_US + 50000 &&
             R.line_t[3] - T0 >= MDJ_FB_VS_UNTIL_US - 10000 && R.line_t[3] - T0 <= MDJ_FB_VS_UNTIL_US + 45000 &&
             g.gate_us == MDJ_FB_GATE_US && mdj_fb_settle_us(&g) == 40000;
    CHECK(
        ok,
        "the unit busy for 400 s (every retry refused): %d retries, the last pass begun %lld.%03lld s after the start's measurement, no wait after it; at the first look after 300 s one line, \"%s\"; the minute's line its words; 40 ms kept",
        g.vs_retry, (long long)((pass_t_max - T0) / 1000000), (long long)((pass_t_max - T0) / 1000 % 1000), L);
    mdj_fb_close(&g);
  }
  {
    /* a track playing from 2 s to 350 s, the unit quiet after the start: no pass at all; the retries end at the first
     * look after 300 s, while it plays */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(18680, 7777, 0, 400000, 906u);
    start(&g);
    int sw = g.vs_why;
    int64_t T0 = g.vs_t0_us;
    nplay = 1;
    play_from[0] = 2000000;
    play_to[0] = 350000000;
    play_key_end[0] = 1;
    win0 = win1 = 0;
    run_loop(&g, 360000000, &R);
    const char *L = R.lines ? R.line[0] : "";
    int ok =
        sw && R.lines == 1 &&
        starts(
            L,
            "the retries ended 300.0 s after the start (DECISIONS Q205): the refresh not taken after 0 retries, none after the first 5 minutes (at the start: 10 refreshes measured ") &&
        has(L, ": more than 2 ms apart); drawn again 40.0 ms after each flip") && playing(R.line_t[0]) &&
        R.line_t[0] - T0 > MDJ_FB_VS_UNTIL_US && R.line_t[0] - T0 <= MDJ_FB_VS_UNTIL_US + 45000 && !R.passes &&
        g.vs_over && !g.vs_retry;
    CHECK(
        ok,
        "a track playing from 2 s to 350 s: no pass; the retries ended at the first look after 300 s (%lld.%03lld s), the track playing: \"%s\"",
        (long long)((R.lines ? R.line_t[0] - T0 : 0) / 1000000),
        (long long)((R.lines ? R.line_t[0] - T0 : 0) / 1000 % 1000), L);
    mdj_fb_close(&g);
  }
  {
    /* a 26 ms panel: refused for the range at the start and on every retry, never to be taken (the independent check's
     * low 3): retried until the limit only */
    mdj_fb_t g;
    run_t R;
    memset(&R, 0, sizeof R);
    m_reset(26000, 7777, 0, 0, 907u);
    start(&g);
    int64_t T0 = g.vs_t0_us;
    win0 = win1 = 0;
    run_loop(&g, 330000000, &R);
    const char *L = R.lines >= 4 ? R.line[3] : "";
    int ok = g.vs_why == 2 && g.vs_over && g.vs_retry >= 40 && R.lines == 4 &&
             starts(L, "the retries ended 300.0 s after the start (DECISIONS Q205): the refresh not taken after ") &&
             has(L, ": not all within 15-25 ms); drawn again 40.0 ms after each flip") &&
             pass_t_max <= T0 + MDJ_FB_VS_UNTIL_US && wait_t_max <= T0 + MDJ_FB_VS_UNTIL_US + 60000 &&
             mdj_fb_settle_us(&g) == 40000;
    CHECK(
        ok,
        "a 26 ms panel (refused for the range, at the start and on each retry): %d retries, the last pass begun %lld.%03lld s after the start's measurement, then over: \"%s\"",
        g.vs_retry, (long long)((pass_t_max - T0) / 1000000), (long long)((pass_t_max - T0) / 1000 % 1000), L);
    mdj_fb_close(&g);
  }
  { /* at the limit, by hand (the start refused, the unit quiet after it) */
    char m[MDJ_FB_LINE_FULL] = "";
    int ok = 0, lines = 0, v0, r;
    mdj_fb_t g;
    int64_t T0;
    /* a set begun 0.2 s before it: five passes, 45 ms apart; the look after the limit ends the retries, the set dropped
     * unjudged */
    m_reset(18680, 7777, 0, 400000, 908u);
    start(&g);
    lat_q = 0;
    T0 = g.vs_t0_us;
    m_adv(T0 + MDJ_FB_VS_UNTIL_US - 200000 - m_now);
    g.vs_next_us = m_now;
    v0 = vs_calls;
    for (int k = 0; k < 10 && g.vs_next_us; k++) {
      int64_t at = T0 + MDJ_FB_VS_UNTIL_US - 200000 + k * 45000;
      if (at > m_now)
        m_adv(at - m_now);
      call_new = 1;
      lines += mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
      call_new = 0;
    }
    ok +=
        lines == 1 && vs_calls - v0 >= 10 && vs_calls - v0 <= 15 && pass_no == 5 &&
        pass_t_max <= T0 + MDJ_FB_VS_UNTIL_US && !g.vs_retry && g.vs_over && !g.vs_np && !g.vs_pend &&
        starts(m, "the retries ended 300.0 s after the start (DECISIONS Q205): the refresh not taken after 0 retries");
    mdj_fb_close(&g);
    /* a pass due at exactly 300 s begins; due at 300 s and 1 us, none: the retries end */
    m_reset(18680, 7777, 0, 400000, 909u);
    start(&g);
    T0 = g.vs_t0_us;
    m_adv(T0 + MDJ_FB_VS_UNTIL_US - m_now);
    g.vs_next_us = m_now;
    v0 = vs_calls;
    r = mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    ok += !r && vs_calls > v0 && g.vs_pend && !g.vs_over;
    mdj_fb_close(&g);
    m_reset(18680, 7777, 0, 400000, 909u);
    start(&g);
    T0 = g.vs_t0_us;
    m_adv(T0 + MDJ_FB_VS_UNTIL_US + 1 - m_now);
    g.vs_next_us = m_now;
    v0 = vs_calls;
    r = mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    ok += r && vs_calls == v0 && g.vs_over && !g.vs_next_us;
    mdj_fb_close(&g);
    /* the loop's time 5 ms before the limit, the clock 3 ms after it (the frame drawn that long): no pass, the retries
     * end */
    m_reset(18680, 7777, 0, 400000, 910u);
    start(&g);
    T0 = g.vs_t0_us;
    m_adv(T0 + MDJ_FB_VS_UNTIL_US + 3000 - m_now);
    g.vs_next_us = T0 + MDJ_FB_VS_UNTIL_US - 5000;
    v0 = vs_calls;
    r = mdj_fb_refresh_retry(&g, T0 + MDJ_FB_VS_UNTIL_US - 5000, 1, 0, m, sizeof m);
    ok += r && vs_calls == v0 && g.vs_over && starts(m, "the retries ended 300.0 s after the start (DECISIONS Q205): ");
    /* after the end nothing, ever: no wait, no line */
    v0 = vs_calls;
    int any = 0;
    for (int k = 0; k < 100; k++) {
      m_adv(45000);
      any += mdj_fb_refresh_retry(&g, m_now, k & 1, (uint32_t)k, m, sizeof m);
    }
    ok += !any && vs_calls == v0;
    mdj_fb_close(&g);
    CHECK(
        ok == 5,
        "at the limit, by hand: a set begun 0.2 s before it ends with its 5th pass, dropped unjudged, the retries over; a pass due at exactly 300 s begins, one due at 300 s and 1 us does not; the loop's time 5 ms before it but the clock 3 ms after (the frame drawn long): no pass; after the end no wait and no line (%d of 5)",
        ok);
  }

  {
    /* (test player 6f, 6e's last check, low 1) no set judged after the limit: its tenth pass begun 10 ms before it, the
     * next look 35 ms after it drops the set (old: judged there and taken, the pace switched after the 5 minutes);
     * begun 200 ms before it, the look 150 ms before it judges and takes it; the look's loop time 5 ms before the limit
     * but the clock 3 ms after it (the frame drawn long): dropped */
    char m[MDJ_FB_LINE_FULL] = "";
    int ok = 0, lines = 0, ten = 0, r;
    mdj_fb_t g;
    int64_t T0, s0;
    m_reset(18680, 7777, 0, 400000, 911u);
    start(&g);
    lat_q = 0;
    T0 = g.vs_t0_us;
    s0 = T0 + MDJ_FB_VS_UNTIL_US - 10000 - 9 * 45000;
    m_adv(s0 - m_now);
    g.vs_next_us = m_now;
    for (int k = 0; k < 10 && g.vs_next_us; k++) {
      int64_t at = s0 + k * 45000;
      if (at > m_now)
        m_adv(at - m_now);
      call_new = 1;
      lines += mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
      call_new = 0;
    }
    ten = pass_no == 10 && g.vs_pend && g.vs_np == 9 && !g.vs_over && pass_t_max <= T0 + MDJ_FB_VS_UNTIL_US;
    m_adv(T0 + MDJ_FB_VS_UNTIL_US + 35000 - m_now);
    r = mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    ok +=
        ten && !lines && r && g.vs_over && !g.vs_retry && !g.vs_np && !g.vs_pend && !g.vs_next_us &&
        g.gate_us == MDJ_FB_GATE_US && mdj_fb_settle_us(&g) == 40000 &&
        starts(m, "the retries ended 300.0 s after the start (DECISIONS Q205): the refresh not taken after 0 retries");
    mdj_fb_close(&g);
    m_reset(18680, 7777, 0, 400000, 912u);
    start(&g);
    lat_q = 0;
    T0 = g.vs_t0_us;
    s0 = T0 + MDJ_FB_VS_UNTIL_US - 200000 - 9 * 45000;
    m_adv(s0 - m_now);
    g.vs_next_us = m_now;
    lines = 0;
    for (int k = 0; k < 10 && g.vs_next_us; k++) {
      int64_t at = s0 + k * 45000;
      if (at > m_now)
        m_adv(at - m_now);
      call_new = 1;
      lines += mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
      call_new = 0;
    }
    m_adv(T0 + MDJ_FB_VS_UNTIL_US - 150000 - m_now);
    r = mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
    ok += !lines && r && g.vs_retry == 1 && !g.vs_why && !g.vs_over && g.gate_us == MDJ_FB_GATE_SYNC_US &&
          g.vs_at_us <= T0 + MDJ_FB_VS_UNTIL_US && starts(m, "retry 1, ");
    mdj_fb_close(&g);
    m_reset(18680, 7777, 0, 400000, 913u);
    start(&g);
    lat_q = 0;
    T0 = g.vs_t0_us;
    s0 = T0 + MDJ_FB_VS_UNTIL_US - 20000 - 9 * 45000;
    m_adv(s0 - m_now);
    g.vs_next_us = m_now;
    lines = 0;
    for (int k = 0; k < 10 && g.vs_next_us; k++) {
      int64_t at = s0 + k * 45000;
      if (at > m_now)
        m_adv(at - m_now);
      call_new = 1;
      lines += mdj_fb_refresh_retry(&g, m_now, 1, 0, m, sizeof m);
      call_new = 0;
    }
    m_adv(T0 + MDJ_FB_VS_UNTIL_US + 3000 - m_now);
    r = mdj_fb_refresh_retry(&g, T0 + MDJ_FB_VS_UNTIL_US - 5000, 1, 0, m, sizeof m);
    ok += !lines && r && g.vs_over && !g.vs_retry && g.gate_us == MDJ_FB_GATE_US && mdj_fb_settle_us(&g) == 40000 &&
          starts(m, "the retries ended 300.0 s after the start (DECISIONS Q205): ");
    mdj_fb_close(&g);
    CHECK(
        ok == 3,
        "no set judged after the limit (6e's last check, low 1): its tenth pass begun 10 ms before it, the look 35 ms after it drops the set, the 40 ms pace kept; its look 150 ms before it judges and takes it; the look's loop time 5 ms before it but the clock 3 ms after: dropped (%d of 3)",
        ok);
  }
  return verdict();
}
