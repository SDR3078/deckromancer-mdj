/* mdj_fb.h — the screen: fb0 and its frame, the three ways by which a frame reaches the panel (flipped, copied, or
 * drawn live), and the console's blank.
 *
 * The MDJ's 4.3" panel is 480x272, landscape, RGB565: 960 bytes a row, 0x3FC00 a frame. The kernel says 272x480, for
 * its only panel entry is "lms430" with x_res and y_res that way round (the EVK BSP's quirk). But the LCDIF scans 480
 * pixels a line, and the stock app draws 480 wide. So mdj_fb_open takes the kernel's figures, but 480x272 with 960
 * bytes a row where these say 272x480 or a buffer of 0x3FC00. MDJ_FB_GEOM=WxH[:stride] sets others. 32 bits a pixel
 * (XRGB) work as well. FINDINGS Addendum 19
 *
 * The MDJ-900's panel scans a frame turned by 180 degrees (mdj_fb_unit_rot; ROTATE= in MDJ_KEYMAP.txt over it). Whoever
 * draws uses upright coordinates: the frame is turned on its way to the panel.
 *
 * Two buffers: what the unit uses, as the stock app does (DECISIONS Q97). One is fb0, the other the panel driver's own
 * (fb1: device3 of modexample.ko, char 252:0, docs/HARDWARE-ABI.md), and the driver's one ioctl flips the panel between
 * them. Each frame is drawn whole into the hidden one, turned as it is drawn where the panel needs that (turn), and
 * flipped, without a copy. What stands in the hidden one is two frames old. The terms are SAFETY D8's, and
 * firmware/brick_audit.py R9 pins every line that names the node, its descriptor, its flip, its number, its mapping and
 * the pan:
 *   - The node is opened once, by its fixed path, and mapped once, with the literal length 0x3FC00 at offset 0
 *     (mdj_fbuf_open). The driver maps from the start of fb1 whatever length is asked: a longer one would reach the
 *     memory behind it, and about 1 GB on the SoC's registers. That is the only way to a brick here, and it goes
 *     through our own length.
 *   - No store reaches a buffer before the settle after the flip that hid it, for the panel latches a flip at its next
 *     refresh (mdj_fb_backbuf).
 *   - Nothing reads a buffer back: fb0 is write-combined, fb1 write-back cached. So the tint of the loop's band is
 *     blended as its pixels are written (mdj_fb_tint_on).
 *   - fb0 is never panned while fb1 is mapped (mdj_fb_pan), and every exit of the device path leaves fb0 on show
 *     (mdj_fb_hand_back).
 *
 * One page: the way back when any of that fails. The stock kernel's fb0 has one page, and drawn straight into that
 * every half-drawn frame would show: the screen flickers. So the frame is drawn in RAM (mem), and mdj_fb_flip copies to
 * fb0 (map) what differs from the frame shown last (last), turned where that is needed. The whole frame took the unit
 * 5.6 to 8.4 ms a flip (FINDINGS Addendum 61 §2). Without the RAM the frame is drawn live. Where a kernel has two
 * pages, the frame is drawn in the hidden one, and the panel is panned to it (FBIOPAN_DISPLAY).
 *
 * The main thread alone draws and flips. The flips and their times are counted for the log. */
#ifndef MDJ_FB_H
#define MDJ_FB_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/fb.h>
#include "mdj_now.h"      /* mdj_now_us */
#include "mdj_devguard.h" /* --fb and --tty0 may name any node */
#include "mdj_unit.h"

typedef struct {
  int fd;
  uint8_t *mem;
  size_t len;
  int w, h, bpp, stride; /* stride in bytes */
  int pages;             /* 1 or 2 (virtual yres / yres) */
  int back;              /* index of the page we draw into */
  struct fb_var_screeninfo var;
  struct fb_fix_screeninfo fix;
  /* fb0 as mapped (len bytes); mem is where frames are drawn: map, or on one page `ram` (two buffers: the hidden
   * one) */
  uint8_t *map;
  /* one page: the frame of RAM drawn into and copied to map by mdj_fb_flip (0: drawn live, or two buffers) */
  uint8_t *ram;
  /* one page: the frame last presented, as drawn (in ram's allocation; 0: every flip copies the whole frame) */
  uint8_t *last;
  int rot; /* 180: the frame is turned 180 degrees on its way to the panel (mdj_fb_set_rot) */
  /* last holds what fb0 shows (0: the next flip copies the whole frame); flips since the last whole copy */
  int last_ok, since;
  /* the copies (or the two-page turn; two buffers: each frame drawn and flipped, from its buffer handed out to the
   * flip): how many, their worst and total µs; iv_max_us the worst since the caller last reset it (its periodic log) */
  uint32_t flips, copy_max_us, iv_max_us;
  uint64_t copy_sum_us;
  /* one page: the flips that wrote nothing, those that copied the whole frame; rows and 16-byte spans written to fb0 (a
   * whole copy: every one) */
  uint32_t idle, whole;
  uint64_t rows, spans;
  uint64_t idle_us, whole_us; /* their µs: the compare alone, and the whole frame (what the unit pays for each part) */
  /* two buffers (firmware/brick_audit.py R9 pins every line that names fbuf_fd) */
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  int fbuf_fd; /* the panel driver's node, open exactly while fb1 is mapped (-1: not open) */
  // clang-format on
  uint8_t *fb1; /* the driver's buffer, mapped 0x3FC00 B by the one pinned line (0: one buffer, the copy) */
  int odd;      /* the hidden buffer, the one mem points at: fb1 when 0, fb0 (map) when 1 — so fb1 is on show when 1 */
  int turn;     /* frames drawn turned 180 degrees (two buffers with rot 180; the copy turns them itself) */
  /* a flip (or the normalizing mmap) hid mem's buffer at flip_us: no store into it before the settle after
   * (mdj_fb_settle_us) */
  int pend;
  int64_t flip_us, draw_us; /* that flip; when this frame's drawing began (its buffer handed out) */
  uint32_t flip_fail;       /* flips the driver refused (the frame stays hidden and the next is drawn over it) */
  /* the panel's refresh, measured at the start (mdj_fbuf_open) or on a retry (mdj_fb_refresh_retry). 0 in settle_us or
   * gate_us: MDJ_FB_SETTLE_US, MDJ_FB_GATE_US */
  /* no store into a buffer before this long after the flip that hid it: 40 ms, or one measured refresh + 2 ms */
  int32_t settle_us;
  int32_t gate_us; /* the main loop's frame gate (mdj_fb_due): 40 ms, or 33.3 ms with the refresh measured */
  /* the measurement: the refresh (the median of 10), the fastest and the slowest of them, the first wait */
  int32_t vs_us, vs_lo_us, vs_hi_us, vs_first_us;
  /* the waits made; the last answer and its errno; why not taken (0: taken; 1 a wait answered otherwise, 2 not all ten
   * refreshes within 15-25 ms, 3 the ten more than 2 ms apart) */
  int vs_calls, vs_r, vs_err, vs_why;
  /* the measurement made again (mdj_fb_refresh_retry). The vs_ fields above then tell of the last measurement judged:
   * the start's, or retry vs_retry's */
  int vs_retry, vs_np; /* the retries judged so far; the current retry's passes kept so far (its refreshes, 0-9) */
  int32_t vs_f0;       /* the current retry's first wait (its first pass's) */
  /* when the start's measurement was made (the retries' 5 minutes count from it); when the last one was judged; no pass
   * before vs_next_us (0: no retry: taken, a wait answered otherwise, the retries over, or no measurement) */
  int64_t vs_t0_us, vs_at_us, vs_next_us;
  int64_t vs_d[10]; /* the current retry's refreshes, one a pass */
  /* vs_pend: the last pass's refresh (vs_d[vs_np]) is not kept yet; the next look keeps it if nothing played after the
   * look before it. vs_over: the retries are over, the first 5 minutes past */
  int vs_pend, vs_over;
  uint32_t vs_seq; /* the transport keys pressed by the last look (the player's ev_seq) */
  /* the tint window (mdj_fb_tint_on): what is drawn inside it is blended with (tr,tg,tb) at ta/256 as it is written; ta
   * 0: no window */
  int tx0, ty0, tx1, ty1, ta;
  uint8_t tr, tg, tb;
} mdj_fb_t;

/* the player's one clock under another name, for the two vsync lines below that firmware/brick_audit.py R9 pins byte
 * for byte (mdj_fbuf_open's measurement, a retry's pass) */
#define mdj_fb_now_us() mdj_now_us()

static inline uint16_t mdj_rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* sleeps until the monotonic clock reaches `until` (a signal that cuts a sleep short does not shorten the wait) */
static inline void mdj_fb_wait(int64_t until) {
  for (int64_t n; (n = mdj_now_us()) < until;)
    usleep((useconds_t)(until - n));
}

/* Two buffers: the panel latches a flip at its next refresh, so the buffer that a flip hides is still scanned until
 * then. A refresh takes 18.68 ms (53.5 Hz), measured on the unit with the kernel's own wait; by the boot stream's
 * clocks it would be 19.1 ms (52.3 Hz, MDJ_FB_VS_CALC_US). 40 ms cover either with a margin. That is the wait after
 * each flip, unless the refresh was measured and taken (mdj_fb_refresh_judge): then it is one measured refresh + 2 ms
 * (settle_us, 20.7 ms at 18.68 ms). FINDINGS Addenda 76 §15 and 77 §1 */
#define MDJ_FB_SETTLE_US    40000
/* mdj_fbuf_open: from its normalizing flip to the mmap, at least three refreshes */
#define MDJ_FBUF_LATCH_US   100000
/* the main loop: a frame at most every 40 ms (25 a second), and with the refresh measured */
#define MDJ_FB_GATE_US      40000
#define MDJ_FB_GATE_SYNC_US 33333 /* every 33.3 ms (30 a second; DECISIONS Q130) */
#define MDJ_FB_VS_MIN_US    15000 /* a refresh that is plausible for this panel: 15-25 ms (DECISIONS Q136) */
#define MDJ_FB_VS_MAX_US    25000
/* the settle's margin over the refresh measured, and so how closely the ten refreshes must agree */
#define MDJ_FB_VS_MARGIN_US 2000
/* the refresh computed from the boot stream, a sanity check only: Gemini's LCD bootlet divides the crystal's 24 MHz by
 * 3 and sets a frame of 531 x 288 = 152,928 clocks, and the kernel never changes that */
#define MDJ_FB_VS_CALC_US   19116
/* a measurement refused: measured again 5 s later, while no track plays (DECISIONS Q202; mdj_fb_refresh_retry) */
#define MDJ_FB_VS_RETRY_US  5000000
#define MDJ_FB_VS_QUIET_US  1000000 /* ... and none has played for 1 s */
/* ... in the first 5 minutes only: no pass begins later than 300 s after the start's measurement (DECISIONS Q205) */
#define MDJ_FB_VS_UNTIL_US  300000000
/* a retry's pass: a first wait over within 1 ms ended at once, on the VSYNC status latched before it */
#define MDJ_FB_VS_ONCE_US   1000
/* the first 3 retries refused are logged whole, the rest counted in the minute's line */
#define MDJ_FB_VS_LOGGED    3
/* the player's buffers for a retry's line (app_fb_retry) and the minute's (app_fb_log): refresh_retry_test [7] checks
 * each line fits at its widest, verify.sh's source leg that the player's buffers are these */
#define MDJ_FB_LINE_FULL    640
#define MDJ_FB_LINE_BRIEF   256

/* where the frame is drawn: the page drawn into (two pages), the frame of RAM (one page), or the hidden buffer (two
 * buffers). Every store of a frame comes through here, so this is where the two buffers' guarantee is kept: after a
 * flip (pend) the first store waits until the settle after it (mdj_fb_settle_us). That is at least one refresh of the
 * panel, which then scans the other buffer. The main loop asks mdj_fb_ready first (in mdj_fb_due) and never waits here;
 * the rare drawers (the diagnostics' screens, the hand-over's last frame) may */
static inline int64_t mdj_fb_settle_us(const mdj_fb_t *f) {
  return f->settle_us > 0 ? f->settle_us : MDJ_FB_SETTLE_US;
}

__attribute__((noinline, unused)) static void mdj_fb_settle(mdj_fb_t *f) {
  mdj_fb_wait(f->flip_us + mdj_fb_settle_us(f));
  f->pend = 0;
  f->draw_us = mdj_now_us();
}

static inline uint8_t *mdj_fb_backbuf(mdj_fb_t *f) {
  if (f->pend)
    mdj_fb_settle(f);
  return f->mem + (size_t)f->back * f->stride * f->h;
}

static inline int mdj_fb_ready(const mdj_fb_t *f, int64_t now) {
  return !f->pend || now - f->flip_us >= mdj_fb_settle_us(f);
}

/* the main loop's next frame (mdj_player.c): due once its gate has passed since the last frame began (gate_us: 40 ms,
 * or 33.3 ms with the refresh measured) and the hidden buffer may be drawn (mdj_fb_ready) */
static inline int mdj_fb_due(const mdj_fb_t *f, int64_t now, int64_t last) {
  return now - last > (f->gate_us > 0 ? f->gate_us : MDJ_FB_GATE_US) && mdj_fb_ready(f, now);
}

/* the panel driver's flip (device3_ioctl): its number, here only, and the one call, on its own node's descriptor. The
 * driver ignores the argument and waits for nothing: NEXT_BUF and its record cur_fb_addr go to fb1 when the record was
 * fb0, else both to fb0, and the LCDIF latches NEXT_BUF at its next refresh (HARDWARE-ABI). Never on /dev/keyb, never
 * in mdj_out_ioctl. */
// clang-format off: firmware/brick_audit.py compares these lines with its own
#define MDJ_FBUF_FLIP 0x4004E800u
static inline int mdj_fbuf_flip(mdj_fb_t*f){ return ioctl(f->fbuf_fd,MDJ_FBUF_FLIP,0); }

// clang-format on

/* the only FBIOPAN_DISPLAY in the code (firmware/brick_audit.py R9), and none while fb1 is mapped. A pan points
 * NEXT_BUF at fb0 behind the flips' back and leaves the driver's record as it was: so with two buffers fb0 is never
 * panned. FINDINGS Addendum 58 */
// clang-format off: firmware/brick_audit.py compares these lines with its own
static inline int mdj_fb_pan(mdj_fb_t*f,struct fb_var_screeninfo*v){ return f->fb1?-1:ioctl(f->fd,FBIOPAN_DISPLAY,v); }

// clang-format on
/* FBIO_WAITFORVSYNC: the stock kernel's wait for the panel's next refresh (Freescale's mxsfb_ioctl, the one such call
 * in Gemini's firmware, which no stock program makes: docs/HARDWARE-ABI.md "/dev/fbuf"). On fb0 it enables the LCDIF's
 * VSYNC interrupt and sleeps until the next VSYNC edge or 10 ticks (0.1 s: then ETIMEDOUT, and one line in the kernel's
 * log). It disables the interrupt again on every way out, and answers the ticks left, 1-10, never 0; a signal ends it
 * (EINTR). It writes nothing that outlasts the call.
 *
 * Its number and its one call are here only (firmware/brick_audit.py R9, SAFETY D8): on fb0's descriptor, only while
 * fb1 is mapped (fb0 is then checked to be the kernel's, char 29:0), with a pointer to 0, which the driver reads and
 * ignores. Two pinned lines call it: mdj_fbuf_open's measurement at the start, and a retry's pass in the first 5
 * minutes (mdj_fb_refresh_pass) */
// clang-format off: firmware/brick_audit.py compares these lines with its own
_Static_assert(FBIO_WAITFORVSYNC==0x40044620u,"the number the stock kernel's mxsfb_ioctl compares");
static inline int mdj_fb_vsync(mdj_fb_t*f){ uint32_t z=0; return f->fb1?ioctl(f->fd,FBIO_WAITFORVSYNC,&z):-1; }

// clang-format on

/* The measurement judged (DECISIONS Q136): the measured refresh is used when the measurements agree closely with each
 * other and lie in a range that is plausible for this panel. The computed figure (MDJ_FB_VS_CALC_US) decides nothing;
 * the log says how far the median is from it.
 *
 * mdj_fb_refresh_set gets the start's times: t[0] read before the first wait, t[1..n] after each of the n waits that
 * answered 1-10, r the last answer, err its errno when that is -1. Judged are the ten refreshes between t[2] and t[12],
 * when all 12 waits answered. (The first wait may end at once, for nothing cleared the VSYNC status before it, so t[1]
 * .. t[2] is only a part of a refresh.) mdj_fb_refresh_judge is the rule on ten, the start's and every retry's; it
 * sorts them in place.
 *   - Close: the slowest at most 2 ms (MDJ_FB_VS_MARGIN_US) over the fastest. Two wake-ups differ by tens of µs at the
 *     start, when the player is alone on the CPU. What is wrong spreads far more: a missed edge, an early return or a
 *     clock that counts in ticks puts one of the ten at least 7.5 ms off, half the shortest plausible refresh.
 *   - In range: every one of the ten within 15-25 ms (MDJ_FB_VS_MIN_US .. MAX_US), and so their median.
 * Taken: a buffer is drawn again the median + 2 ms after the flip that hid it, which is never shorter than any of the
 * ten, and the main loop's gate is 33.3 ms. Else both stay 40 ms.
 *
 * A refresh + 2 ms is enough, wherever in the frame the LCDIF latches NEXT_BUF: it does that once a frame at a fixed
 * point, and scans a frame only between two latches. The flip wrote NEXT_BUF before flip_us, so one refresh later
 * nothing reads the buffer that the flip hid. The 2 ms are for the measurement's spread and the clock's reads; a sleep
 * ends late, never early.
 *
 * The times are kept to 0-999,999,999 µs, for the log. FINDINGS Addendum 77 */
static inline int32_t mdj_fb_vs_us(int64_t v) {
  return v < 0 ? 0 : v > 999999999 ? 999999999 : (int32_t)v;
}

__attribute__((noinline, unused)) static void mdj_fb_refresh_judge(mdj_fb_t *f, int64_t *d) {
  for (int i = 1; i < 10; i++)
    for (int j = i; j > 0 && d[j - 1] > d[j]; j--) {
      int64_t x = d[j];
      d[j] = d[j - 1];
      d[j - 1] = x;
    }
  f->vs_lo_us = mdj_fb_vs_us(d[0]);
  f->vs_hi_us = mdj_fb_vs_us(d[9]);
  /* the median of the ten */
  f->vs_us = mdj_fb_vs_us((d[4] + d[5]) / 2);
  /* not close: more than 2 ms apart; not all within 15-25 ms */
  f->vs_why = d[9] - d[0] > MDJ_FB_VS_MARGIN_US ? 3 : d[0] < MDJ_FB_VS_MIN_US || d[9] > MDJ_FB_VS_MAX_US ? 2 : 0;
  if (!f->vs_why) {
    f->settle_us = f->vs_us + MDJ_FB_VS_MARGIN_US;
    f->gate_us = MDJ_FB_GATE_SYNC_US;
  }
}

__attribute__((noinline, unused)) static void mdj_fb_refresh_set(mdj_fb_t *f, const int64_t *t, int n, int r, int err) {
  f->settle_us = MDJ_FB_SETTLE_US;
  f->gate_us = MDJ_FB_GATE_US;
  f->vs_calls = n < 12 ? n + 1 : 12;
  f->vs_r = r;
  f->vs_err = err;
  f->vs_why = 1;
  f->vs_first_us = n >= 1 ? mdj_fb_vs_us(t[1] - t[0]) : 0;
  f->vs_us = f->vs_lo_us = f->vs_hi_us = 0;
  /* a wait answered otherwise: not measured */
  if (n < 12)
    return;
  int64_t d[10];
  for (int i = 0; i < 10; i++)
    d[i] = t[i + 3] - t[i + 2];
  mdj_fb_refresh_judge(f, d);
}

/* The measurement in words, for the log. In full: at the start (app_fb_two, 512 B), and for a retry behind "retry N, S
 * s after the start: " (app_fb_retry, MDJ_FB_LINE_FULL). Brief: once a minute and at the end (app_fb_log,
 * MDJ_FB_LINE_BRIEF), and in the line that ends the retries. That one says where the refresh stands, and after a
 * refusal the last measurement's figures. A retry's wait that failed is "wait K of a pass's 2" or "3" (3 when its first
 * ended within 1 ms), or "of a pass's 2 or 3" when it was the first itself. The times are in ms, rounded to 0.01, the
 * settle to 0.1 */
__attribute__((noinline, unused)) static void mdj_fb_refresh_text(const mdj_fb_t *f, char *b, size_t n, int brief) {
  int s = (int)mdj_fb_settle_us(f), r = (f->vs_us + 5) / 10, lo = (f->vs_lo_us + 5) / 10, hi = (f->vs_hi_us + 5) / 10,
      hz = f->vs_us > 0 ? (int)((100000000 / f->vs_us + 5) / 10) : 0, sd = (s + 50) / 100;
  if (!f->vs_calls) {
    snprintf(b, n, "the refresh not measured (no wait made); drawn again %d.%d ms after each flip", sd / 10, sd % 10);
    return;
  }
  char w[320], at[96] = "at the start";
  const char *why = f->vs_why == 3 ? ": more than 2 ms apart" : f->vs_why == 2 ? ": not all within 15-25 ms" : "";
  long long ds = (f->vs_at_us - f->vs_t0_us + 50000) / 100000;
  if (f->vs_retry)
    snprintf(at, sizeof at, "on retry %d, %lld.%lld s after the start", f->vs_retry, ds / 10, ds % 10);
  if (f->vs_why == 1) {
    const char *of = !f->vs_retry                         ? "12"
                     : f->vs_calls < 2                    ? "a pass's 2 or 3"
                     : f->vs_first_us < MDJ_FB_VS_ONCE_US ? "a pass's 3"
                                                          : "a pass's 2";
    if (f->vs_r == -1)
      snprintf(w, sizeof w, "FBIO_WAITFORVSYNC, wait %d of %s: %s", f->vs_calls, of,
               f->vs_err == ETIMEDOUT ? "timed out, no VSYNC interrupt within 0.1 s"
               : f->vs_err == EINTR   ? "a signal ended it"
                                      : strerror(f->vs_err));
    else
      snprintf(w, sizeof w, "FBIO_WAITFORVSYNC, wait %d of %s: it answered %d, not the wait", f->vs_calls, of, f->vs_r);
  } else if (brief)
    snprintf(w, sizeof w, "%s: 10 refreshes measured %d.%02d-%d.%02d ms%s", f->vs_retry ? "the last" : "at the start",
             lo / 100, lo % 100, hi / 100, hi % 100, why);
  else {
    /* in 0.1 % of it */
    int c = (int)(((int64_t)(f->vs_us - MDJ_FB_VS_CALC_US) * 1000 +
                   (f->vs_us < MDJ_FB_VS_CALC_US ? -MDJ_FB_VS_CALC_US / 2 : MDJ_FB_VS_CALC_US / 2)) /
                  MDJ_FB_VS_CALC_US),
        a = c < 0 ? -c : c;
    char m[32] = "", k[40] = "the same to 0.1 %";
    if (f->vs_why)
      snprintf(m, sizeof m, ", their median %d.%02d ms", r / 100, r % 100);
    if (c)
      snprintf(k, sizeof k, "%d.%d %% %s", a / 10, a % 10, c < 0 ? "faster" : "slower");
    snprintf(
        w, sizeof w,
        "10 refreshes measured %d.%02d-%d.%02d ms%s%s; the first wait %d us; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured %s",
        lo / 100, lo % 100, hi / 100, hi % 100, m, f->vs_why ? why : ", at most 2 ms apart and all within 15-25 ms",
        (int)f->vs_first_us, k);
  }
  if (!f->vs_why) {
    if (brief)
      snprintf(b, n, "the refresh taken %s: %d.%02d ms, %d.%d Hz; drawn again %d.%d ms after each flip", at, r / 100,
               r % 100, hz / 10, hz % 10, sd / 10, sd % 10);
    else
      snprintf(
          b, n,
          "the panel refreshes every %d.%02d ms, %d.%d Hz (%s): a buffer is drawn again %d.%d ms after the flip that hid it, a frame at most every 33.3 ms",
          r / 100, r % 100, hz / 10, hz % 10, w, sd / 10, sd % 10);
    return;
  }
  if (brief && f->vs_why > 1)
    snprintf(
        b, n,
        f->vs_over
            ? "the refresh not taken after %d retr%s, none after the first 5 minutes (%s); drawn again %d.%d ms after each flip"
            : "the refresh not taken yet after %d retr%s (%s); drawn again %d.%d ms after each flip",
        f->vs_retry, f->vs_retry == 1 ? "y" : "ies", w, sd / 10, sd % 10);
  else
    snprintf(
        b, n,
        brief
            ? "the refresh %s %s (%s); drawn again %d.%d ms after each flip"
            : "the refresh %s%.0s (%s): a buffer is drawn again %d.%d ms after the flip that hid it, a frame at most every 40 ms, as before",
        f->vs_why == 1 ? "not measured" : "not taken", at, w, sd / 10, sd % 10);
}

/* one page: the frames of RAM, allocated once, here (never in the audio thread, SAFETY D5). In one allocation the frame
 * drawn (ram, which mem then points at) and the frame shown last (last). Without the RAM for both, the frame drawn
 * alone: every flip then copies the whole frame. Without that either, nothing: drawn live. mdj_fb_open calls it, and
 * the sim for its model of fb0 (MDJ_SIM_FPS in app_sim.h) */
static inline void mdj_fb_offscreen(mdj_fb_t *f) {
  size_t fl = (size_t)f->stride * (size_t)f->h;
  if (f->pages != 1 || f->w <= 0 || f->h <= 0 || fl > f->len)
    return;
  if ((f->ram = (uint8_t *)calloc(2, fl)))
    f->last = f->ram + fl;
  else
    f->ram = (uint8_t *)calloc(1, fl);
  if (f->ram)
    f->mem = f->ram;
}

static inline int mdj_fb_open(mdj_fb_t *f, const char *dev) {
  memset(f, 0, sizeof *f);
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  f->fbuf_fd=-1;
  // clang-format on
  f->fd = open(dev ? dev : "/dev/fb0", O_RDWR);
  if (f->fd < 0) {
    perror("fb open");
    return -1;
  }
  /* before any ioctl or mmap */
  if (mdj_fd_forbidden(f->fd, dev ? dev : "/dev/fb0")) {
    close(f->fd);
    f->fd = -1;
    errno = EACCES;
    return -1;
  }
  {
    /* the panel driver's node: its mmap maps any length that is asked, from its buffer on, so its own pinned line alone
     * maps it */
    struct stat st;
    if (fstat(f->fd, &st) == 0 && S_ISCHR(st.st_mode) && major(st.st_rdev) == 252) {
      fprintf(stderr, "%s: the panel driver's node (char 252): refused as fb0, nothing mapped\n",
              dev ? dev : "/dev/fb0");
      close(f->fd);
      f->fd = -1;
      errno = EACCES;
      return -1;
    }
  }
  if (ioctl(f->fd, FBIOGET_VSCREENINFO, &f->var) < 0 || ioctl(f->fd, FBIOGET_FSCREENINFO, &f->fix) < 0) {
    perror("fb ioctl");
    return -1;
  }
  f->w = f->var.xres;
  f->h = f->var.yres;
  f->bpp = f->var.bits_per_pixel;
  f->stride = f->fix.line_length;
  f->pages = (f->var.yres_virtual >= 2u * f->var.yres) ? 2 : 1;
  f->len = f->fix.smem_len ? f->fix.smem_len : (size_t)f->stride * f->var.yres_virtual;
  /* MDJ quirk: panel entry says 272x480 but the scan is 480 px/line (see header) */
  if (f->bpp == 16 && ((f->w == 272 && f->h == 480) || (f->len == 0x3FC00 && f->w != 480))) {
    f->w = 480;
    f->h = 272;
    f->stride = 960;
    f->pages = (f->len >= 2 * 0x3FC00) ? 2 : 1;
  }
  {
    const char *g = getenv("MDJ_FB_GEOM");
    int W, H, S;
    if (g) {
      int n = sscanf(g, "%dx%d:%d", &W, &H, &S);
      if (n >= 2) {
        f->w = W;
        f->h = H;
        f->stride = (n == 3) ? S : W * (f->bpp / 8);
      }
    }
  }
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  f->map=mmap(0,f->len,PROT_READ|PROT_WRITE,MAP_SHARED,f->fd,0);
  // clang-format on
  if (f->map == MAP_FAILED) {
    perror("fb mmap");
    f->map = 0;
    return -1;
  }
  f->mem = f->map;
  f->back = f->pages == 2 ? 1 : 0;
  mdj_fb_offscreen(f); /* one page: the frames of RAM */
  fprintf(stderr, "fb: %dx%d %dbpp stride=%d pages=%d mem=%zu (%s)%s\n", f->w, f->h, f->bpp, f->stride, f->pages,
          f->len, f->fix.id,
          f->pages == 2 ? ""
          : f->last     ? ": drawn off screen, copied to the panel where it changed"
          : f->ram      ? ": drawn off screen, copied to the panel"
                        : ": NO RAM for an off-screen frame: drawn live (flicker), never turned");
  return 0; /* opened and mapped: the panel still shows what it showed (no pan: mdj_fb_pan0) */
}

/* Points the panel at fb0, where the two buffers are not used (mdj_fbuf_open refused them). The panel scans what
 * HW_LCDIF_NEXT_BUF points at, and the stock app flips that between fb0 and its own buffer on every pass (/dev/fbuf,
 * 0x4004E800). Killed by the takeover, it leaves it on its own about half the time, and the panel would show its frozen
 * frame for the whole session. One pan to page 0 points it at fb0 (mxsfb_pan_display: NEXT_BUF = fb0's address, latched
 * at the next frame; 0 + yres <= yres_virtual holds on one page). -1: refused, which is not fatal.
 *
 * It is apart from the open because of what it leaves behind. modexample's own record of the buffer on show
 * (cur_fb_addr) is wrong after a pan. A stock app started later in the same boot can then draw one flip out of phase
 * (tearing), until a power cycle (SAFETY D1). So main() pans once it knows that the stick does not hand the unit back
 * at the start: an MDJ_STOCK start, or a run that crashes while it reads the stick, leaves the panel as the stock app
 * left it.
 *
 * The pan takes the console semaphore, as the write to tty0 does. The console's blank is disarmed before the stick is
 * read (mdj_console_disarm), so none can have fired and still hold it. With the two buffers there is no pan: their open
 * has pointed the panel at fb0 with the driver's record agreeing, and mdj_fb_pan refuses. FINDINGS Addendum 57 */
static inline int mdj_fb_pan0(mdj_fb_t *f) {
  struct fb_var_screeninfo v = f->var;
  v.xoffset = 0;
  v.yoffset = 0;
  if (f->fb1)
    return -1;
  if (mdj_fb_pan(f, &v) < 0) {
    perror("fb pan to page 0");
    return -1;
  }
  return 0;
}

/* The two buffers opened (SAFETY D8). main() calls it once, after its hand-over check at the start, in place of the
 * pan, and only while the player holds /dev/keyb. The stock app holds this node for its whole life (single-open: EBUSY
 * until it has exited), and the player's start has waited for that before it touches the panel. fb0 must be the
 * kernel's (char 29:0) and one page of 480x272 RGB565, for the odd frames are drawn in its memory.
 *  1. The node by its fixed path, O_RDWR|O_CLOEXEC: no option or setting names another. It is refused unless the
 *     descriptor passes the device guard (mdj_devguard.h) and is char 252:0, the driver's device3.
 *  2. Its state is made a known one: one flip, then at least 100 ms (three refreshes, so the panel has latched it),
 *     then the mmap. That points NEXT_BUF and the driver's record at fb0 again whenever the panel is not on fb0. After
 *     it both are on fb0, and the panel is within a refresh, whatever was before: the stock app killed after a flip to
 *     either buffer, an earlier run's pan (the record on fb1, the panel on fb0), a run of ours that crashed on either
 *     buffer. display_safety_test [8] walks all eight states of record, NEXT_BUF and panel.
 *  3. The one mapping: mmap(NULL, 0x3FC00, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0). The length is a literal, here
 *     only.
 *  4. The panel's refresh is measured: FBIO_WAITFORVSYNC on fb0 up to 12 times back to back (mdj_fb_vsync), until an
 *     answer that is not 1-10, and mdj_fb_refresh_set judges it. That takes about 0.22 s at 18.68 ms a refresh (0.1 s
 *     on a timeout), before the audio thread starts. When all 12 answered but the rule refused the ten, the main loop
 *     measures again later (mdj_fb_refresh_retry). A wait that answered otherwise is final.
 * Then fb1 is the first hidden buffer (pend: no store before the settle after the mmap), the frames of RAM are freed
 * (on the main thread, before mlockall: SAFETY D4), and the descriptor stays open while it is mapped.
 *
 * Returns 0, or why not: then nothing is mapped, the node is closed, and the copy goes on, with the caller's pan. A
 * mapping that is refused after the flip leaves the driver's record as that flip left it, and the pan does not put it
 * right: that is the state mdj_fb_pan0 tells of. DECISIONS Q130 */
__attribute__((unused)) static const char *mdj_fbuf_open(mdj_fb_t *f) {
  struct stat st;
  const char *why = 0;
  if (!f->map || f->pages != 1 || f->bpp != 16 || f->w != 480 || f->h != 272 || f->stride != 960 ||
      f->len < (size_t)960 * 272)
    return "fb0 is not one page of 480x272 RGB565";
  if (fstat(f->fd, &st) != 0 || !S_ISCHR(st.st_mode) || st.st_rdev != makedev(29, 0))
    return "fb0 is not the kernel's (char 29:0)";
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  f->fbuf_fd=open("/dev/fbuf",O_RDWR|O_CLOEXEC);
  if(f->fbuf_fd<0) return errno==EBUSY?"its node is busy (another program holds it)":errno==ENOENT?"its node is missing":"its node does not open";
  if(mdj_fd_forbidden(f->fbuf_fd,"the panel driver's node")||fstat(f->fbuf_fd,&st)!=0||!S_ISCHR(st.st_mode)||st.st_rdev!=makedev(252,0)) why="its node is not char 252:0";
  // clang-format on
  else if (mdj_fbuf_flip(f) < 0)
    why = "the driver refused the flip";
  else {
    mdj_fb_wait(mdj_now_us() + MDJ_FBUF_LATCH_US);
    // clang-format off: firmware/brick_audit.py compares these lines with its own
    f->fb1=mmap(NULL,0x3FC00,PROT_READ|PROT_WRITE,MAP_SHARED,f->fbuf_fd,0);
    // clang-format on
    if (f->fb1 == MAP_FAILED) {
      f->fb1 = 0;
      why = "the driver refused the mapping";
    }
  }
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  if(why){ close(f->fbuf_fd); f->fbuf_fd=-1; return why; }
  // clang-format on
  free(f->ram);
  f->ram = f->last = 0;
  f->last_ok = 0;
  f->mem = f->fb1;
  f->odd = 0;
  f->turn = f->rot == 180;
  f->flip_us = mdj_now_us();
  f->pend = 1;
  /* 4. the panel's refresh: up to 12 waits back to back, the time after each (firmware/brick_audit.py R9 pins the
   * line). The first answer that is not 1-10 (a timeout, a signal, a refusal, a 0) ends it, and no wait comes after.
   * All 12 answered but the ten refused: a retry is planned MDJ_FB_VS_RETRY_US from now. The retries' 5 minutes count
   * from vs_t0_us, now */
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  { int64_t t[13]; int n=0, r=0; t[0]=mdj_fb_now_us(); while(n<12&&(r=mdj_fb_vsync(f))>=1&&r<=10) t[++n]=mdj_fb_now_us();
    // clang-format on
    mdj_fb_refresh_set(f, t, n, r, errno);
    f->vs_t0_us = f->vs_at_us = mdj_now_us();
    f->vs_next_us = f->vs_why > 1 ? f->vs_t0_us + MDJ_FB_VS_RETRY_US : 0;
  }
  return 0;
}

/* One main-loop pass's share of a measurement that is made again (mdj_fb_refresh_retry): one refresh, from at most
 * three waits back to back on fb0. The first answer that is not 1-10 ends it (firmware/brick_audit.py R9 pins the line,
 * as it pins the start's).
 *
 * The first wait ends at once when a VSYNC came after the last wait had ended: the stock kernel's LCDIF latches its
 * status whether the interrupt is enabled or not (61 and 92 us on the unit). When the last wait ended less than a
 * refresh before, it ends at the next edge.
 *   - Ended at an edge (1 ms or more): the second wait ends one refresh later, and that refresh counts. 2 waits.
 *   - Ended at once (under 1 ms, MDJ_FB_VS_ONCE_US): the second ends at the next edge, a part of a refresh that does
 *     not count, and the third one refresh later. 3 waits.
 * So a pass holds the main loop for at most two refreshes, 1 ms and a wake-up: about 38.5 ms at 18.68 ms a refresh with
 * the unit quiet, about 47 ms with it busy (on the model, its waiter up to 10 ms late: refresh_retry_test [3]). The
 * audio thread, the 1 ms reader and the decoder never wait for it.
 *
 * A first wait that ended at once, but whose waiter ran 1 ms or more late, is taken for one that ended at an edge, and
 * the pass counts too little. Such a set is refused for its spread, or its median + 2 ms still covers a refresh. Only
 * ten passes misread with like delays would give too short a settle (none in 2,000 retries on the model), and that
 * could tear a frame, never darken or freeze the screen.
 *
 * Returns the refresh (µs) and the first wait's time in *first, or -1 after an answer that is not 1-10 (vs_r, vs_err;
 * vs_calls: which wait of the pass). FINDINGS Addendum 84 */
__attribute__((noinline, unused)) static int64_t mdj_fb_refresh_pass(mdj_fb_t *f, int64_t *first) {
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  { int64_t u[4]; int k=0, q=0; u[0]=mdj_fb_now_us(); while(k<3&&(k<2||u[1]-u[0]<MDJ_FB_VS_ONCE_US)&&(q=mdj_fb_vsync(f))>=1&&q<=10) u[++k]=mdj_fb_now_us();
    // clang-format on
    *first = k ? u[1] - u[0] : 0;
    /* (3 waits, or 2 after a first that ended at an edge) */
    if (q >= 1 && q <= 10)
      return k == 3 ? u[3] - u[2] : u[2] - u[1];
    f->vs_r = q;
    f->vs_err = errno;
    f->vs_calls = k + 1;
    return -1;
  }
}

/* a retry judged, or its wait failed (mdj_fb_refresh_retry): its line for the log, "retry N, S s after the start: " and
 * the start's words (S from the start's measurement to vs_at_us); a failure ends "; no more retries", the last refusal
 * logged whole "; the next retries only counted, in the minute's line". Returns 1 */
__attribute__((noinline, unused)) static int mdj_fb_refresh_said(const mdj_fb_t *f, char *b, size_t n) {
  long long ds = (f->vs_at_us - f->vs_t0_us + 50000) / 100000;
  int k = snprintf(b, n, "retry %d, %lld.%lld s after the start: ", f->vs_retry, ds / 10, ds % 10);
  if (k > 0 && (size_t)k < n)
    mdj_fb_refresh_text(f, b + k, n - (size_t)k, 0);
  size_t l = strlen(b);
  if (f->vs_why == 1)
    snprintf(b + l, n - l, "; no more retries");
  else if (f->vs_why && f->vs_retry == MDJ_FB_VS_LOGGED)
    snprintf(b + l, n - l, "; the next retries only counted, in the minute's line");
  return 1;
}

/* the retries are over (DECISIONS Q205): the first look after the 5 minutes, or a pass about to begin after them, ends
 * them for the run. A set begun is dropped, and the 40 ms pace stays. One line says so and how many retries were judged
 * ("the retries ended S s after the start (DECISIONS Q205): " and the minute's brief words). Returns 1 */
__attribute__((noinline, unused)) static int mdj_fb_refresh_over(mdj_fb_t *f, int64_t at, char *b, size_t n) {
  f->vs_next_us = 0;
  f->vs_np = f->vs_pend = 0;
  f->vs_over = 1;
  long long ds = (at - f->vs_t0_us + 50000) / 100000;
  int k = snprintf(b, n, "the retries ended %lld.%lld s after the start (DECISIONS Q205): ", ds / 10, ds % 10);
  if (k > 0 && (size_t)k < n)
    mdj_fb_refresh_text(f, b + k, n - (size_t)k, 1);
  return 1;
}

/* The measurement made again, when the start's 12 waits all answered and the rule refused the ten (DECISIONS Q202). At
 * power-on the unit is still busy with its boot: there the ten came out ragged twice (9.13-28.56 and 16.36-21.03 ms),
 * and the screen would keep its 40 ms pace for the whole run. Restarted later, the same player took 18.56-18.80 ms.
 *
 * The main loop calls it once a frame, right after its flip, so that no flip comes during a pass's waits (app_fb_retry
 * in app_cover.h). It hands over what it read under the deck lock just before: `still`, no track playing
 * (mdj_deck_still: none loaded, or no deck playing, scratching, coasting, ramping, in a backspin, searching or in a
 * SLIP PAUSE), and `seq`, the transport keys pressed so far (its ev_seq: PLAY, CUE, the hot cues, ...).
 *   - A retry comes MDJ_FB_VS_RETRY_US after the start's measurement, and after each retry that was refused, and only
 *     once no track has played for MDJ_FB_VS_QUIET_US. Then it is one pass a frame (mdj_fb_refresh_pass), and ten
 *     passes are judged as one set by the start's rule (mdj_fb_refresh_judge).
 *   - A look that finds a track playing, or a transport key pressed after the look before, drops what the retry has
 *     collected and holds the next pass for MDJ_FB_VS_QUIET_US. The keys count because the 1 ms reader acts on them
 *     without the main loop: a tap on CUE or PLAY can begin and end between two looks, or land during a pass's waits.
 *     So only the next look keeps a pass's refresh (vs_pend until then), and a set is judged at the frame after its
 *     tenth pass.
 *   - They end 5 minutes after the start, so that no wait comes later in a DJ's set (DECISIONS Q205). No pass begins
 *     and no set is judged later than MDJ_FB_VS_UNTIL_US after the start's measurement (vs_t0_us), by the loop's time
 *     and by the clock read just before. A set that is not judged by then is dropped, so the pace never switches after
 *     it. Then mdj_fb_refresh_over.
 * Taken: from the next frame on a buffer is drawn again the median + 2 ms after each flip, and a frame comes every 33.3
 * ms, as when it is taken at the start. No retry comes after. A wait that answered otherwise (a timeout, a signal, an
 * error, 0 or 11) ends the retries for the run: the kernel's wait does not work.
 *
 * Returns 1 with a line for the log in b: a retry that was taken or whose wait failed, in full; one that was refused,
 * in full for the first MDJ_FB_VS_LOGGED (the minute's line counts the rest); or that the retries are over. Else 0 */
__attribute__((noinline, unused)) static int mdj_fb_refresh_retry(mdj_fb_t *f, int64_t now, int still, uint32_t seq,
                                                                  char *b, size_t n) {
  if (!f->vs_next_us || !f->fb1)
    return 0;
  /* a transport key since the last look: as a track played */
  if (seq != f->vs_seq) {
    f->vs_seq = seq;
    still = 0;
  }
  /* first: a set whose last pass began before the limit is dropped here, not judged after it */
  if (now - f->vs_t0_us > MDJ_FB_VS_UNTIL_US)
    return mdj_fb_refresh_over(f, now, b, n);
  /* the set dropped, the last pass's refresh with it */
  if (!still) {
    f->vs_np = f->vs_pend = 0;
    if (f->vs_next_us < now + MDJ_FB_VS_QUIET_US)
      f->vs_next_us = now + MDJ_FB_VS_QUIET_US;
  } else if (f->vs_pend) {
    /* the last pass's refresh kept: nothing played from the look before it to this one */
    f->vs_pend = 0;
    if (++f->vs_np == 10) {
      /* (the clock past the limit: dropped too) */
      int64_t c = mdj_now_us();
      if (c - f->vs_t0_us > MDJ_FB_VS_UNTIL_US)
        return mdj_fb_refresh_over(f, c, b, n);
      int64_t s[10];
      memcpy(s, f->vs_d, sizeof s);
      f->vs_retry++;
      f->vs_at_us = c;
      f->vs_np = 0;
      f->vs_first_us = f->vs_f0;
      /* the set judged; taken: no retry after it */
      mdj_fb_refresh_judge(f, s);
      f->vs_next_us = f->vs_why ? f->vs_at_us + MDJ_FB_VS_RETRY_US : 0;
      return !f->vs_why || f->vs_retry <= MDJ_FB_VS_LOGGED ? mdj_fb_refresh_said(f, b, n) : 0;
    }
  }
  if (!still || now < f->vs_next_us)
    return 0;
  int64_t p = mdj_now_us();
  /* (the pass would begin after them) */
  if (p - f->vs_t0_us > MDJ_FB_VS_UNTIL_US)
    return mdj_fb_refresh_over(f, p, b, n);
  int64_t fw = 0, d = mdj_fb_refresh_pass(f, &fw);
  /* kept, or not, by the next look */
  if (d >= 0) {
    if (!f->vs_np)
      f->vs_f0 = mdj_fb_vs_us(fw);
    f->vs_d[f->vs_np] = d;
    f->vs_pend = 1;
    return 0;
  }
  f->vs_retry++;
  f->vs_at_us = mdj_now_us();
  f->vs_next_us = 0;
  f->vs_np = 0;
  f->vs_why = 1;
  f->vs_first_us = mdj_fb_vs_us(fw);
  f->vs_us = f->vs_lo_us = f->vs_hi_us = 0;
  return mdj_fb_refresh_said(f, b, n);
}

/* The hand-back. Every exit of the device path goes through app_shutdown: the clean stop on SIGTERM or SIGINT, the
 * hand-overs 42 (SHIFT+EJECT, an MDJ_STOCK found later) and 43, the main loop's end. fb0 is left on show with the
 * driver's record agreeing. A stock app that is started next assumes just that after its own mmap, when it draws into
 * the driver's buffer first. If the last flip showed fb1, the frame on show is copied into fb0 (once the settle has
 * passed) and flipped once more. fb1 is read here once and never written again, so no line of it can be left dirty in
 * the cache. Then the mapping and the node are let go.
 *
 * A crash or a kill skips this. The next mmap of the node repairs the state it leaves: the stock app's (the panel not
 * on fb0: both are pointed at fb0 again), or our own next start's */
static inline void mdj_fb_hand_back(mdj_fb_t *f) {
  if (!f->fb1)
    return;
  if (f->odd) {
    mdj_fb_wait(f->flip_us + mdj_fb_settle_us(f));
    memcpy(f->map, f->fb1, (size_t)f->stride * (size_t)f->h);
    if (mdj_fbuf_flip(f) == 0)
      f->odd = 0;
    else
      f->flip_fail++;
  }
  // clang-format off: firmware/brick_audit.py compares these lines with its own
  munmap(f->fb1,0x3FC00); close(f->fbuf_fd); f->fb1=0; f->fbuf_fd=-1; f->mem=f->map; f->pend=0; f->turn=0;
  // clang-format on
}

/* Disarms the console's blank: a timer of 600 s, armed at boot. Only the stock app's "init lcd" disarms it, and a
 * takeover may kill that app before it gets there. A blank on this kernel oopses the panel driver (release_panel:
 * clk_put(NULL)), and the LCD stays dark until a power cycle (SAFETY D1).
 *
 * It is done as the stock app does it, its own bytes in its order: ESC[?25l (fbcon's cursor off), then ESC[9] (blank
 * interval 0: the timer is deleted and never armed again), to tty0. They are written only to a terminal (isatty: a VT
 * or a pty answers it; /dev/null, an MTD or a memory device does not). The device guard judges first, so not even
 * isatty's ioctl reaches an MTD or memory device. tty0 is never created.
 *
 * O_NONBLOCK keeps the write from waiting on the tty, but the write still takes the console semaphore, as the pan does.
 * A blank that had fired would have left it held, by its oops, and both would block. So main() disarms before it reads
 * the stick: a first run that is slow or crashes there has still disarmed the timer, and the pan comes when no blank
 * can fire (mdj_fb_pan0). 0 = written. FINDINGS Addendum 57 */
static inline int mdj_console_disarm(const char *tty) {
  static const char esc[] = "\033[?25l\033[9]";
  const char *p = tty ? tty : "/dev/tty0";
  int fd = open(p, O_WRONLY | O_NOCTTY | O_NONBLOCK);
  if (fd < 0)
    return -1;
  int ok = !mdj_fd_forbidden(fd, p) && isatty(fd) && write(fd, esc, sizeof esc - 1) == (ssize_t)(sizeof esc - 1);
  close(fd);
  return ok ? 0 : -1;
}

/* the drawing uses all that stands above */
#include "mdj_draw.h" /* boxes, pictures, text; the frame onto the panel */

#endif
