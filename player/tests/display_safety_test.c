/* display_safety_test — the two display failures a takeover can leave behind (Addendum 58, SAFETY D1), and the devices
 * an option may name in place of a display or control device (Addendum 58 review G4), and the frame's way to the panel
 * (the first unit's report, FINDINGS Addendum 60: one page, so drawing into it flickered; the MDJ-900's panel scans it
 * turned 180 degrees):
 *  INIT-5  the panel scans what HW_LCDIF_NEXT_BUF points at, and the killed stock app may have left it on its own
 *          buffer (/dev/fbuf). mdj_fb.h's open, ioctl and mmap go to a model of the stock fbdev here (480x272, one
 *          page, FBIOPAN_DISPLAY = mxsfb_pan_display's checks, then NEXT_BUF = fb0 + yoffset lines; NEXT_BUF starts on
 *          the stock app's buffer): mdj_fb_open alone leaves NEXT_BUF where it was (Addendum 58 review G1: the pan
 *          leaves modexample's flip state stale, so main() pans only after its start hand-over check, and a test of
 *          main's order, devstart_test.py, needs an open that does not pan); after mdj_fb_pan0 the panel shows fb0's
 *          page 0; no blank of any kind was asked for.
 *  INIT-6  the console's 600 s blank timer: mdj_console_disarm writes the stock app's two escapes to tty0 — here a
 *          pty's slave (a terminal), whose master must read exactly ESC[?25l ESC[9]. A regular file, a missing path,
 *          /dev/null (a character device, which was all the check asked before the review) and a character device that
 *          is not a terminal (the model's 10:229, as /dev/fuse or a node of the control driver) in its place are left
 *          alone: nothing written, nothing created.
 *  G4      the device guard (mdj_devguard.h): an MTD device (char 90), an mtdblock (block 31) and a memory device
 *          (char 1) are refused by their numbers. mdj_dev_forbidden is fed crafted numbers (no mknod here); then every
 *          open the player makes from an option (--fb, --tty0, --keyb and --vfd: mdj_out_open then mdj_out_guard, as
 *          main() does; and the jog display's own open) is given model MTD nodes and the real /dev/null, /dev/zero and
 *          /dev/full: each must fail with EACCES before any ioctl, mmap, isatty or write reaches the device.
 *  OFF-SCREEN  [4] the model's one page: the open draws into a frame of RAM, not the mapped fb0; nothing drawn reaches
 *              fb0 before
 *          mdj_fb_flip, which copies the frame in one pass — the same pixels, or turned 180 degrees (rot 180: for
 *          RGB565 with stride = width x 2 the frame's pixels in reverse order); the frame drawn (what a screenshot
 *          reads) stays upright; no pan, no other ioctl; the copies counted. [5] the way round: mdj_fb_unit_rot turns
 *          the MDJ-900's two unit types (0x0d measured, 0x05 assumed) and no other; MDJ_KEYMAP.txt's ROTATE=0|180
 *          parses, anything else is refused (logged and ignored by the load, like the other lines). [6] a model with
 *          two pages: the pan-based flip as before, the page drawn turned in place before the pan when rot is 180.
 *  CHANGED ONLY  [7] (the test player's part C: the whole copy took 5.6-8.4 ms a flip on the first unit) one page: the
 *                open allocates
 *          the frame last presented with the frame drawn; the first flip copies the whole frame; the same frame again
 *          writes nothing to fb0 (bytes put there behind its back stay); one changed pixel writes exactly its 8-pixel
 *          span, upright or turned; 400 frames of random edits, upright, turned, upright: after each flip exactly the
 *          16-byte spans that differ from the frame presented before reached fb0 and nothing else, but at a whole copy
 *          (the first, a change of the way round, every 128th: there fb0 holds the whole frame); the rows and spans
 *          written, the flips that wrote nothing and the whole copies counted, each kind's time only on its own flips;
 *          without the frame last presented every flip copies the whole frame.
 *  TWO BUFFERS  (the third test player, FINDINGS Addendum 74, SAFETY D8) the model adds the panel driver's node
 *               /dev/fbuf (device3:
 *          char 252:0, single-open, fb1 = fb1mem; its flip 0x4004E800 sets NEXT_BUF and its record cur_fb_addr to fb1
 *          when the record was fb0, else both to fb0; its mmap re-points both at fb0 when the panel is not on fb0, then
 *          maps fb1 for the length asked), the LCDIF's CUR_BUF (the buffer the panel scans), which latches NEXT_BUF at
 *          each refresh of the model's clock (clock_gettime and usleep go to it), and the fb0 pan's NEXT_BUF as before
 *          (G1). [8] the normalization from all 8 states of record, NEXT_BUF and panel at 4 refresh phases: one open of
 *          the fixed path O_RDWR|O_CLOEXEC, one flip, at least 100 ms, exactly one mmap of 0x3FC00 B RW MAP_SHARED at
 *          offset 0; the record and NEXT_BUF on fb0 after it, the panel within a refresh; why each step is needed; a
 *          previous run's pan then a start; 40 frames at 60, 31 and 25 Hz refreshes, upright and turned, with callers
 *          early and late: each drawn whole into the hidden buffer (fb1 even, fb0 odd), never into the buffer the panel
 *          scans or is about to latch nor before a refresh has passed since the flip that hid it (mdj_fb_backbuf's
 *          settle; mdj_fb_ready), shown by the next refresh; no pan (mdj_fb_pan0 and mdj_fb_pan refuse); a flip with
 *          nothing drawn skipped; the exits — clean with either buffer on show (mdj_fb_hand_back: fb0 on show with the
 *          last frame, the record agreeing, fb1 unmapped, the node closed), a crash with fb1 on show, right after a
 *          flip, inside the normalization, a crash and our next start — each followed by a stock app (its mmap, its
 *          frames drawn into fb1 first) that shows every frame it draws, and the fallback's pan seen to put it out of
 *          phase; every refusal (the node missing or held, another number, a memory, MTD or mxs_viim device behind it,
 *          the flip or the mapping refused, fb0 not the kernel's or not 480x272) leaving the copy as it was; the node
 *          and mxs_viim (10:63) refused as --fb. [9] 300 random frames (fills, lines, pixels, images, text, a random
 *          tint window): drawn turned == drawn upright and turned, the tint applied as written == the old read-back
 *          tint (mdj_fb_tint until Addendum 74); the overview and the detail view with a loop (mdj_wave_draw_overview,
 *          mdj_wave_draw_detail_loop) == their read-back versions, upright and turned.
 *  THE REFRESH  (test player 5, FINDINGS Addendum 76 §15, DECISIONS Q130) the model adds the stock kernel's
 *               FBIO_WAITFORVSYNC on fb0;
 *          [8] and [10] check the measurement made once at the start and what the main loop does with it. Since test
 *          player 5.1 (FINDINGS Addendum 77) it is judged by Sander's rule of 2026-11-22 (DECISIONS Q136): taken when
 *          the ten refreshes after the second wait are at most 2 ms apart and all within 15-25 ms, the boot stream's
 *          19.12 ms only a sanity check in the log;
 *          [10] takes the first unit's measured 18.68 ms (refused before: 2.3 % off the boot stream's figure), refuses
 *          a spread over 2 ms and 14, 26 ms panels (and the 12.7, 31.9 and 38.2 ms ones the boot stream's dividers took
 *          before), feeds the rule its edges, its worst pattern (a 2 ms spread with the wake-ups 10 ms later at the 2nd
 *          wait than at the 12th: the settle 0.2 ms over the true refresh; at a 3 ms spread it would be 0.2 ms short,
 *          and is refused) and 4,000 random measurements.
 *   display_safety_test   (exit code 1 when a check fails) */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/sysmacros.h>
#include <termios.h>
#include <time.h>
#include <linux/fb.h>
#include "check.h"

/* the fbdev model: the stock kernel's fb0 (V_INIT: var 480x272, yres_virtual 272, line_length 960, 0x3fc00 bytes) */
#define FB_PATH      "/model/fb0"
#define FB_FD        77
#define NB_STOCK     0xDEAD0000u /* NEXT_BUF on the stock app's buffer (modexample's pFrameBuf) */
#define FB0_PHYS     0x40800000u
/* the device model's other nodes: a character device that is not a terminal, the boot area's MTD device, an mtdblock */
#define CHR_PATH     "/model/chr10"
#define CHR_FD       78
#define MTD_PATH     "/model/mtd0"
#define MTD_FD       79
#define MTDB_PATH    "/model/mtdblock0"
#define MTDB_FD      80
/* the panel driver's node (FINDINGS Addendum 74, HARDWARE-ABI "/dev/fbuf"): device3 of modexample.ko, char 252:0,
 * single-open; its own buffer fb1 at FB1_PHYS (fb1mem here). The LCDIF: NEXT_BUF (next_buf, which the fb0 pan writes
 * too) and CUR_BUF (m_scan, the buffer the panel scans), which latches NEXT_BUF at every refresh of the model's clock;
 * the driver's record cur_fb_addr (m_rec). device3_ioctl's flip and device3_mmap's resync as the driver check read
 * them; release and close reset nothing */
#define FBUF_PATH    "/dev/fbuf"
#define FBUF_FD      81
#define N252_PATH    "/model/node252" /* the same device under another name, given as --fb */
#define N252_FD      82
#define VIIM_PATH    "/model/mxs_viim" /* the stock kernel's mxs_viim (char 10:63), given as --fb */
#define VIIM_FD      83
#define FB1_PHYS     0x41800000u
#define MODEL_FD(fd) ((fd) >= FB_FD && (fd) <= VIIM_FD)
static uint32_t next_buf = NB_STOCK;
static int pans, other_ioctls;
static unsigned long last_other;
/* (page-aligned, as a mapping is: a 32-bit build placed it unaligned) */
static uint8_t fbmem[2 * 0x3fc00] __attribute__((aligned(4096)));
static unsigned model_pages = 1; /* the stock kernel's one page; [6] gives the model two */
static uint8_t fb1mem[0x40000] __attribute__((aligned(4096))); /* fb1: the driver's 0x40000 B (order-6 pages) */
static uint32_t m_rec = FB0_PHYS, m_scan = FB0_PHYS;           /* cur_fb_addr, CUR_BUF */
/* the model's clock (m_clock: on); a refresh every m_frame_us */
static int m_clock;
static int64_t m_now, m_frame_us = 32000, m_next_refresh;
static unsigned m_refreshes;
static int nb_err, nb_watch, nb_isopen, nb_opens, nb_flags, nb_flips, nb_mmaps, nb_munmaps, nb_closes, nb_other,
    nb_flip_refuse, nb_map_refuse, fb0_rdev_minor;
static int64_t nb_flip_t, nb_map_t;
static unsigned nb_map_rf;
static size_t nb_len, nb_unmap_len;
static int nb_prot, nb_mflags;
static long long nb_off;
static dev_t nb_rdev;
static mode_t nb_mode;
/* FBIO_WAITFORVSYNC on fb0 (test player 5, FINDINGS Addendum 76 §15; mxsfb_ioctl as HARDWARE-ABI reads it): the LCDIF's
 * VSYNC edge every m_frame_us (m_next_edge), its status latched at every edge whether the interrupt is enabled or not
 * (m_vs_status: set at the start, as it has never been cleared on a unit), and the panel's latch of NEXT_BUF
 * m_latch_off from the edge (m_next_refresh: 0 at the edge, -4 lines before it, +12 lines after it). The wait: a status
 * already latched ends it at once (10); else the next edge, after which the handler clears the status and the waiter
 * wakes vs_lat (+ up to vs_jit) µs later; no edge within 0.1 s: ETIMEDOUT. vs_mode from the vs_fail_at-th wait on: 1
 * the interrupt never comes (0.1 s, ETIMEDOUT), 2 a signal (EINTR), 3 refused (EINVAL), 4 answers 0, 5 answers 11.
 * Counted: the waits on fb0 (vs_calls), the vsync number on any other descriptor (vs_badfd), an argument not a pointer
 * to 0 (vs_badarg) */
static int64_t m_next_edge, m_latch_off;
static int m_vs_status;
static unsigned m_edges;
static int vs_calls, vs_badfd, vs_badarg, vs_mode, vs_fail_at = 1;
static int64_t vs_lat = 150, vs_jit;
static uint32_t vs_lcg = 1;

static void m_tick_to(int64_t t) {
  for (;;) {
    int lat = m_next_refresh <= t, edg = m_next_edge <= t;
    if (!lat && !edg)
      break;
    if (lat && (!edg || m_next_refresh <= m_next_edge)) {
      m_now = m_next_refresh;
      m_scan = next_buf;
      m_refreshes++;
      m_next_refresh += m_frame_us;
    } else {
      m_now = m_next_edge;
      m_vs_status = 1;
      m_edges++;
      m_next_edge += m_frame_us;
    }
  }
  m_now = t;
}

static void m_adv(int64_t dt) {
  m_tick_to(m_now + dt);
}

static int64_t vs_latency(void) {
  vs_lcg = vs_lcg * 1103515245u + 12345u;
  return vs_lat + (vs_jit ? (int64_t)((vs_lcg >> 8) % (uint32_t)vs_jit) : 0);
}

static int m_vsync(const void *arg) {
  vs_calls++;
  /* get_user faults: -EINVAL, no wait */
  if (!arg) {
    errno = EINVAL;
    return -1;
  }
  if (*(const uint32_t *)arg != 0)
    vs_badarg++;
  int mode = vs_calls >= vs_fail_at ? vs_mode : 0;
  if (mode == 1) {
    m_adv(100000);
    errno = ETIMEDOUT;
    return -1;
  }
  if (mode == 2) {
    m_adv(3000);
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
  /* latched before the call: at once */
  if (m_vs_status) {
    m_vs_status = 0;
    m_adv(vs_latency());
    return 10;
  }
  int64_t t0 = m_now;
  if (m_next_edge - t0 > 100000) {
    m_adv(100000);
    errno = ETIMEDOUT;
    return -1;
  }
  /* the edge; the handler clears the status */
  m_tick_to(m_next_edge);
  m_vs_status = 0;
  m_adv(vs_latency());
  int left = 10 - (int)((m_now - t0) / 10000);
  return left < 1 ? 1 : left;
}

static uint8_t *m_mem(uint32_t phys) {
  return phys == FB0_PHYS ? fbmem : phys == FB1_PHYS ? fb1mem : 0;
}

static uint32_t m_phys(const uint8_t *p) {
  return p == fbmem ? FB0_PHYS : p == fb1mem ? FB1_PHYS : 0;
}

__attribute__((unused)) static int mt_clock_gettime(clockid_t c, struct timespec *t) {
  if (!m_clock)
    return clock_gettime(c, t);
  t->tv_sec = (time_t)(m_now / 1000000);
  t->tv_nsec = (long)(m_now % 1000000) * 1000;
  return 0;
}

__attribute__((unused)) static int mt_usleep(useconds_t us) {
  if (!m_clock)
    return usleep(us);
  m_adv((int64_t)us);
  return 0;
}

/* a descriptor that nothing may reach: a memory or MTD device (real or modelled) and the model's non-terminal;
 * `touched` counts what did reach one (an ioctl, an mmap, an isatty probe, a write) — the non-terminal's one isatty
 * probe aside. (The hooks are marked unused: code under test that stops calling one must fail a check here, not the
 * -Werror build.) */
static unsigned char watched[1024];
static int touched, chr_isatty;

static int watched_fd(int fd) {
  return fd >= 0 && fd < (int)sizeof watched && watched[fd];
}

__attribute__((unused)) static int mt_open(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  int mode = (flags & O_CREAT) ? va_arg(ap, int) : 0;
  va_end(ap);
  if (!strcmp(path, FBUF_PATH)) {
    nb_opens++;
    nb_flags = flags;
    if (nb_err) {
      errno = nb_err;
      return -1;
    }
    /* single-open */
    if (nb_isopen) {
      errno = EBUSY;
      return -1;
    }
    nb_isopen = 1;
    /* (nb_watch: a memory or MTD device behind the path, which nothing may reach) */
    watched[FBUF_FD] = (unsigned char)nb_watch;
    return FBUF_FD;
  }
  int fd = !strcmp(path, FB_PATH)     ? FB_FD
           : !strcmp(path, CHR_PATH)  ? CHR_FD
           : !strcmp(path, MTD_PATH)  ? MTD_FD
           : !strcmp(path, MTDB_PATH) ? MTDB_FD
           : !strcmp(path, N252_PATH) ? N252_FD
           : !strcmp(path, VIIM_PATH) ? VIIM_FD
                                      : open(path, flags, mode);
  if (fd >= 0 && fd < (int)sizeof watched)
    watched[fd] = fd == CHR_FD || fd == MTD_FD || fd == MTDB_FD || fd == N252_FD || fd == VIIM_FD ||
                  !strcmp(path, "/dev/null") || !strcmp(path, "/dev/zero") || !strcmp(path, "/dev/full");
  return fd;
}

__attribute__((unused)) static int mt_fstat(int fd, struct stat *st) {
  if (!MODEL_FD(fd))
    return fstat(fd, st);
  memset(st, 0, sizeof *st);
  st->st_mode = (fd == MTDB_FD ? S_IFBLK : S_IFCHR) | 0600;
  if (fd == FBUF_FD) {
    st->st_mode = nb_mode;
    st->st_rdev = nb_rdev;
    return 0;
  }
  st->st_rdev = fd == FB_FD     ? makedev(29, (unsigned)fb0_rdev_minor)
                : fd == CHR_FD  ? makedev(10, 229)
                : fd == MTD_FD  ? makedev(90, 0)
                : fd == N252_FD ? makedev(252, 0)
                : fd == VIIM_FD ? makedev(10, 63)
                                : makedev(31, 0);
  return 0;
}

__attribute__((unused)) static int mt_isatty(int fd) {
  if (fd == CHR_FD)
    chr_isatty++;
  else if (watched_fd(fd))
    touched++;
  if (MODEL_FD(fd)) {
    errno = ENOTTY;
    return 0;
  }
  return isatty(fd);
}

__attribute__((unused)) static ssize_t mt_write(int fd, const void *b, size_t n) {
  if (watched_fd(fd))
    touched++;
  if (MODEL_FD(fd))
    return (ssize_t)n;
  return write(fd, b, n);
}

__attribute__((unused)) static int mt_close(int fd) {
  if (fd == FBUF_FD) {
    nb_isopen = 0;
    nb_closes++;
  }
  if (MODEL_FD(fd))
    return 0;
  return close(fd);
}

__attribute__((unused)) static int mt_ioctl(int fd, unsigned long req, ...) {
  va_list ap;
  va_start(ap, req);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  /* the vsync wait anywhere but fb0 */
  if (req == 0x40044620u && fd != FB_FD)
    vs_badfd++;
  if (watched_fd(fd)) {
    touched++;
    if (MODEL_FD(fd)) {
      errno = ENOTTY;
      return -1;
    }
  }
  /* mxsfb_ioctl's FBIO_WAITFORVSYNC */
  if (fd == FB_FD && req == 0x40044620u)
    return m_vsync(arg);
  if (fd == FBUF_FD) {
    /* device3_ioctl: "unknown ioctl", 0 */
    if (req != 0x4004E800u) {
      nb_other++;
      return 0;
    }
    if (nb_flip_refuse) {
      errno = EINVAL;
      return -1;
    }
    /* the flip: no vsync wait, the argument ignored */
    next_buf = m_rec == FB0_PHYS ? FB1_PHYS : FB0_PHYS;
    m_rec = next_buf;
    nb_flips++;
    nb_flip_t = m_now;
    return 0;
  }
  if (fd != FB_FD)
    return ioctl(fd, req, arg);
  if (req == FBIOGET_VSCREENINFO) {
    struct fb_var_screeninfo *v = arg;
    memset(v, 0, sizeof *v);
    v->xres = v->xres_virtual = 480;
    v->yres = 272;
    v->yres_virtual = 272 * model_pages;
    v->bits_per_pixel = 16;
    return 0;
  }
  if (req == FBIOGET_FSCREENINFO) {
    struct fb_fix_screeninfo *x = arg;
    memset(x, 0, sizeof *x);
    snprintf(x->id, sizeof x->id, "mxs");
    x->smem_start = FB0_PHYS;
    x->smem_len = 0x3fc00 * model_pages;
    x->line_length = 960;
    return 0;
  }
  if (req == FBIOPAN_DISPLAY) {
    const struct fb_var_screeninfo *v = arg;
    pans++;
    /* mxsfb_pan_display's two checks */
    if (v->xoffset != 0 || v->yoffset + 272 > 272 * model_pages) {
      errno = EINVAL;
      return -1;
    }
    next_buf = FB0_PHYS + v->yoffset * 960;
    return 0;
  }
  /* FBIOBLANK and anything else: counted */
  other_ioctls++;
  last_other = req;
  errno = ENOTTY;
  return -1;
}

__attribute__((unused)) static void *mt_mmap(void *a, size_t len, int prot, int flags, int fd, off_t off) {
  if (watched_fd(fd))
    touched++;
  if (fd == FBUF_FD && !watched_fd(fd)) {
    nb_mmaps++;
    nb_len = len;
    nb_prot = prot;
    nb_mflags = flags;
    nb_off = (long long)off;
    nb_map_t = m_now;
    nb_map_rf = m_refreshes;
    /* device3_mmap's resync: the panel not on fb0 -> both at fb0 */
    if (m_scan != FB0_PHYS) {
      m_rec = FB0_PHYS;
      next_buf = FB0_PHYS;
    }
    /* (a longer length would map the memory after fb1) */
    return nb_map_refuse || len != 0x3FC00 ? MAP_FAILED : (void *)fb1mem;
  }
  if (fd == FB_FD)
    return len <= sizeof fbmem ? fbmem : MAP_FAILED;
  if (MODEL_FD(fd))
    return MAP_FAILED;
  return mmap(a, len, prot, flags, fd, off);
}

/* (the model's fb0 and fb1 are this file's arrays) */
__attribute__((unused)) static int mt_munmap(void *a, size_t len) {
  if (a == (void *)fb1mem) {
    nb_munmaps++;
    nb_unmap_len = len;
    return 0;
  }
  if (a == (void *)fbmem)
    return 0;
  return munmap(a, len);
}

#define open          mt_open
#define fstat         mt_fstat
#define isatty        mt_isatty
#define write         mt_write
#define close         mt_close
#define ioctl         mt_ioctl
#define mmap          mt_mmap
#define munmap        mt_munmap
#define clock_gettime mt_clock_gettime
#define usleep        mt_usleep
#include "common/mdj_fb.h"
#include "dj/mdj_wave.h"
#include "common/mdj_lights.h"
#include "common/mdj_jogring.h"
#include "common/mdj_keymap.h"
#include "only_tests.h"
#undef open
#undef fstat
#undef isatty
#undef write
#undef close
#undef ioctl
#undef mmap
#undef munmap
#undef clock_gettime
#undef usleep

/* a frame in which every pixel differs from its neighbours and from the pixel 180 degrees round it (the salt varies it
 * frame to frame), drawn as the player draws: mdj_fb_pixel into the back buffer */
static void draw_pattern(mdj_fb_t *f, unsigned salt) {
  for (int y = 0; y < f->h; y++)
    for (int x = 0; x < f->w; x++)
      mdj_fb_pixel(f, x, y, (uint16_t)(((unsigned)y * 480u + (unsigned)x) * 40503u + salt));
}

static int all_bytes(const uint8_t *p, size_t n, uint8_t v) {
  for (size_t i = 0; i < n; i++)
    if (p[i] != v)
      return 0;
  return 1;
}

/* dst is src turned 180 degrees: pixel i of a w x h RGB565 frame (stride w x 2) is src's pixel w*h-1-i */
static int is_turned(const uint8_t *dst, const uint8_t *src, int w, int h) {
  const uint16_t *d = (const uint16_t *)dst, *s = (const uint16_t *)src;
  size_t n = (size_t)w * h;
  for (size_t i = 0; i < n; i++)
    if (d[i] != s[n - 1 - i])
      return 0;
  return 1;
}

/* [8]: the model reset to a start state — the driver's record (cur_fb_addr), NEXT_BUF and the buffer the panel scans
 * — with the model's clock on and the next refresh `phase` µs away; the node closed, answering as the device (char
 * 252:0) */
static void m_reset(uint32_t rec, uint32_t nxt, uint32_t scan, int64_t phase) {
  m_clock = 1;
  m_now = 1000000;
  m_next_edge = m_now + phase;
  m_next_refresh = m_next_edge + m_latch_off;
  while (m_next_refresh <= m_now)
    m_next_refresh += m_frame_us;
  m_refreshes = 0;
  m_edges = 0;
  m_vs_status = 1;
  vs_calls = vs_badfd = vs_badarg = vs_mode = 0;
  vs_fail_at = 1;
  vs_lat = 150;
  vs_jit = 0;
  vs_lcg = 1;
  m_rec = rec;
  next_buf = nxt;
  m_scan = scan;
  nb_err = nb_watch = nb_isopen = nb_opens = nb_flags = nb_flips = nb_mmaps = nb_munmaps = nb_closes = nb_other =
      nb_flip_refuse = nb_map_refuse = fb0_rdev_minor = 0;
  nb_flip_t = nb_map_t = 0;
  nb_len = nb_unmap_len = 0;
  nb_prot = nb_mflags = 0;
  nb_off = -1;
  nb_rdev = makedev(252, 0);
  nb_mode = S_IFCHR | 0644;
  model_pages = 1;
  pans = 0;
  other_ioctls = 0;
  touched = 0;
  memset(fbmem, 0xa5, sizeof fbmem);
  memset(fb1mem, 0x3c, sizeof fb1mem);
}

static const char *phys_name(uint32_t p) {
  return p == FB0_PHYS ? "fb0" : p == FB1_PHYS ? "fb1" : "?";
}

/* a stock app started after us, as the driver check read cdmp_next: seconds later; it maps the node (0x3FC00 B, whose
 * mmap re-points NEXT_BUF and the record at fb0 when the panel is not on fb0), assumes the record is fb0, then draws
 * its frames into the two buffers alternately, the node's first, and flips after each. 1 when it never drew into the
 * buffer the panel scans or is about to latch, and the panel showed every frame it drew; the node must be free (EBUSY
 * otherwise: it would have no panel) */
static int stock_app(int nframes) {
  m_adv(2000000);
  if (nb_isopen)
    return 0;
  nb_isopen = 1;
  if (mt_mmap(0, 0x3FC00, PROT_READ | PROT_WRITE, MAP_SHARED, FBUF_FD, 0) != (void *)fb1mem) {
    nb_isopen = 0;
    return 0;
  }
  int ok = 1;
  for (int k = 0; k < nframes; k++) {
    uint32_t buf = k & 1 ? FB0_PHYS : FB1_PHYS;
    m_adv(40000 + (k % 3) * 7000);
    if (buf == m_scan || buf == next_buf)
      ok = 0;
    memset(m_mem(buf), 0x10 + k, 0x3fc00);
    mt_ioctl(FBUF_FD, 0x4004E800u, (void *)0);
    m_adv(m_frame_us);
    if (m_scan != buf || m_mem(m_scan)[0x1234] != (uint8_t)(0x10 + k) || m_mem(m_scan)[0x3fbff] != (uint8_t)(0x10 + k))
      ok = 0;
  }
  mt_munmap(fb1mem, 0x3FC00);
  mt_close(FBUF_FD);
  return ok;
}

/* [9]: the band's tint as it was until Addendum 74 (mdj_fb_tint): blended afterwards, by reading the frame back */
static void ref_tint(mdj_fb_t *f, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, int a) {
  if (x < 0) {
    w += x;
    x = 0;
  }
  if (y < 0) {
    h += y;
    y = 0;
  }
  if (x + w > f->w)
    w = f->w - x;
  if (y + h > f->h)
    h = f->h - y;
  if (w <= 0 || h <= 0)
    return;
  for (int yy = y; yy < y + h; yy++) {
    uint16_t *row = (uint16_t *)(f->mem + (size_t)yy * f->stride) + x;
    for (int i = 0; i < w; i++) {
      uint16_t c = row[i];
      int cr = (c >> 11) & 31, cg = (c >> 5) & 63, cb = c & 31;
      cr += ((r >> 3) - cr) * a >> 8;
      cg += ((g >> 2) - cg) * a >> 8;
      cb += ((b >> 3) - cb) * a >> 8;
      row[i] = (uint16_t)((cr << 11) | (cg << 5) | cb);
    }
  }
}

/* mdj_wave_draw_overview as it was until Addendum 74, with its read-back tint (the reference for the new one) */
static void ref_overview(mdj_fb_t *f, const mdj_wave_t *w, int x0, int y0, int wd, int ht, uint32_t pos_frame,
                         uint32_t total_frames, uint32_t cue_frame, uint32_t loop_in, uint32_t loop_out) {
  mdj_fb_fill(f, x0, y0, wd, ht, mdj_rgb565(12, 12, 16));
  if (!w->have_ov || !total_frames)
    return;
  int half = w->overview_half;
  int mid = half ? y0 + ht - 1 : y0 + ht / 2;
  int hmaxpx = half ? ht - 2 : ht / 2 - 1;
  int px = (int)((uint64_t)pos_frame * wd / total_frames);
  int ylo = y0, yhi = y0 + ht - 1;
  int sx = 0, sacc = 0;
  {
    uint8_t h31[32];
    for (int v = 0; v < 32; v++)
      h31[v] = (uint8_t)(v * hmaxpx / 31);
    for (int x = 0; x < wd; x++) {
      int h = h31[w->ov_h[sx] & 31];
      uint16_t c = mdj_wave_col(w, w->ov_i[sx]);
      if (x < px) {
        c = mdj_rgb565((uint8_t)(((c >> 11) & 31) * 4), (uint8_t)(((c >> 5) & 63) * 2), (uint8_t)((c & 31) * 4));
      }
      mdj_wave_vline(f, x0 + x, mid - h, 2 * h + 1, c, ylo, yhi);
      sacc += MDJ_OV_W;
      while (sacc >= wd) {
        sx++;
        sacc -= wd;
      }
    }
  }
  if (loop_out != 0xffffffffu && loop_in < loop_out) {
    int lx = (int)((uint64_t)loop_in * wd / total_frames), rx = (int)((uint64_t)loop_out * wd / total_frames);
    if (rx <= lx)
      rx = lx + 1;
    ref_tint(f, x0 + lx, y0, rx - lx, ht, 255, 150, 0, 90);
    mdj_fb_fill(f, x0 + lx, y0, 1, ht, mdj_rgb565(255, 140, 0));
    mdj_fb_fill(f, x0 + rx, y0, 1, ht, mdj_rgb565(255, 140, 0));
  }
  if (cue_frame) {
    int cx = (int)((uint64_t)cue_frame * wd / total_frames);
    mdj_fb_fill(f, x0 + cx, y0, 1, ht, mdj_rgb565(255, 80, 80));
  }
  mdj_fb_fill(f, x0 + px, y0, 1, ht, mdj_rgb565(255, 255, 255));
}

/* mdj_ui.h's detail view with a loop as it was until Addendum 74: the strip, then the read-back band, its bar and
 * lines */
static void ref_detail_loop(mdj_fb_t *f, const mdj_wave_t *w, uint32_t pos, uint32_t rate, int zoom_ms,
                            const uint32_t *tf, uint32_t nt, const uint8_t *tn, int loop, uint32_t li, uint32_t lo) {
  mdj_wave_draw_detail(f, w, 0, 46, 480, 104, pos, rate, zoom_ms, tf, nt, tn);
  if (loop) {
    int64_t span = mdj_wave_span_frames(w, 480, rate, zoom_ms);
    int px = mdj_wave_px(w, 480);
    int64_t xi = (((int64_t)li - (int64_t)pos) * 480) / span + px,
            xo = (((int64_t)lo - (int64_t)pos) * 480) / span + px;
    if (xo > 0 && xi < 480) {
      int a = xi < 0 ? 0 : (int)xi, b = xo > 480 ? 480 : (int)xo;
      if (b > a) {
        ref_tint(f, a, 46, b - a, 104, 255, 150, 0, 70);
        mdj_fb_fill(f, a, 146, b - a, 4, mdj_rgb565(255, 150, 0));
      }
      if (xi >= 0 && xi < 480)
        mdj_fb_fill(f, (int)xi, 46, 2, 104, mdj_rgb565(255, 170, 30));
      if (xo >= 0 && xo < 480)
        mdj_fb_fill(f, (int)xo - 1, 46, 2, 104, mdj_rgb565(255, 170, 30));
    }
  }
}

static uint32_t rnd(uint32_t *s) {
  *s = *s * 1103515245u + 12345u;
  return *s >> 8;
}

/* n random drawing calls: fills, vertical lines, pixels, images, text in two sizes, partly off the frame too */
static void scene(mdj_fb_t *f, uint32_t seed, int n) {
  uint32_t s = seed;
  static uint16_t img[24 * 20];
  for (int i = 0; i < n; i++) {
    uint32_t k = rnd(&s) % 6;
    int x = (int)(rnd(&s) % 560) - 40, y = (int)(rnd(&s) % 340) - 34, w = (int)(rnd(&s) % 130),
        h = (int)(rnd(&s) % 100);
    uint16_t c = (uint16_t)rnd(&s);
    if (k == 0)
      mdj_fb_fill(f, x, y, w, h, c);
    else if (k == 1)
      mdj_fb_vline(f, x, y, h, c);
    else if (k == 2)
      mdj_fb_pixel(f, x, y, c);
    else if (k == 3) {
      for (int j = 0; j < 24 * 20; j++)
        img[j] = (uint16_t)rnd(&s);
      mdj_fb_blit565(f, x, y, 24, 20, img);
    } else if (k == 4)
      mdj_fb_print(f, &MDJ_F_MED, x, y, "Turn BROWSE 180", c, 0);
    else
      mdj_fb_print(f, &MDJ_F_SMALL, x, y, "MDJ 900", c, 0);
  }
}

static void ram_fb(mdj_fb_t *f, uint8_t *mem) {
  memset(f, 0, sizeof *f);
  f->w = 480;
  f->h = 272;
  f->bpp = 16;
  f->stride = 960;
  f->pages = 1;
  f->len = 0x3fc00;
  f->mem = mem;
  f->fd = -1;
  f->fbuf_fd = -1;
}

/* [8], [10]: the settle a clean measurement must take for a panel refreshing every p µs, read from the rule as Sander
 * chose it, not from the code: one refresh + 2 ms (DECISIONS Q130) when p lies in 15-25 ms (Q136, the waits agreeing
 * closely: the model's wake-ups do not jitter unless a case says so), else 40 ms. The boot stream's figure decides
 * nothing (Q136; until test player 5.1 a clean measurement had to lie within 2 % of 6,372 µs times a divider from 2
 * to 6) */
static int64_t want_settle(int64_t p) {
  return p >= 15000 && p <= 25000 ? p + 2000 : 40000;
}

/* [8], [10]: the main loop as mdj_player.c runs it, for dur µs of the model's clock: a pass every 2-2.5 ms (its
 * usleep(2000) and the rest), a frame begun when mdj_fb_due says so and drawn in 5-10 ms (the first unit's frames: a
 * mean of 7.8-9.1 ms), then flipped. Counted into *bad: a frame handed a buffer the panel scans or is about to latch,
 * at the start or the end of its drawing. Returns the frames */
static int loop_run(mdj_fb_t *g, int64_t dur, uint32_t seed, int *bad) {
  int64_t t0 = m_now, last = 0;
  int frames = 0;
  uint32_t s = seed;
  while (m_now - t0 < dur) {
    if (mdj_fb_due(g, m_now, last)) {
      last = m_now;
      uint32_t ph = m_phys(mdj_fb_backbuf(g));
      if (ph == m_scan || ph == next_buf)
        (*bad)++;
      mdj_fb_fill(g, (int)(rnd(&s) % 400), (int)(rnd(&s) % 200), 80, 72, (uint16_t)rnd(&s));
      m_adv(5000 + (int64_t)(rnd(&s) % 5001));
      if (ph == m_scan || ph == next_buf)
        (*bad)++;
      mdj_fb_flip(g);
      frames++;
    }
    m_adv(2000 + (int64_t)(rnd(&s) % 501));
  }
  return frames;
}

int main(void) {
  printf("[1] INIT-5: the open leaves the panel alone; the pan points it at fb0\n");
  mdj_fb_t f;
  int r = mdj_fb_open(&f, FB_PATH);
  CHECK(r == 0 && f.w == 480 && f.h == 272 && f.pages == 1, "fb0 opened: 480x272, one page");
  CHECK(next_buf == NB_STOCK && pans == 0,
        "the open pans nothing: NEXT_BUF still on the stock app's buffer (0x%08x, %d pans; G1)", next_buf, pans);
  r = mdj_fb_pan0(&f);
  CHECK(r == 0 && next_buf == FB0_PHYS && pans == 1,
        "mdj_fb_pan0: one pan to page 0, NEXT_BUF = fb0 (0x%08x; it was on the stock app's buffer)", next_buf);
  CHECK(other_ioctls == 0, "no other framebuffer ioctl, no blank (%d others, the last 0x%lx)", other_ioctls,
        last_other);
  mdj_fb_close(&f); /* (its frame of RAM: [4]) */

  printf("[2] INIT-6: the console blank disarmed as the stock app does it, on a terminal only\n");
  int m = posix_openpt(O_RDWR | O_NOCTTY);
  char slave[128] = "";
  int pty = m >= 0 && grantpt(m) == 0 && unlockpt(m) == 0 && ptsname_r(m, slave, sizeof slave) == 0;
  if (pty) {
    /* kept open: the bytes wait in the pty */
    int s = open(slave, O_RDWR | O_NOCTTY);
    if (s >= 0) {
      struct termios t;
      if (tcgetattr(s, &t) == 0) {
        cfmakeraw(&t);
        tcsetattr(s, TCSANOW, &t);
      }
    }
    r = mdj_console_disarm(slave);
    char got[64];
    ssize_t n = 0;
    usleep(100000);
    int fl = fcntl(m, F_GETFL, 0);
    fcntl(m, F_SETFL, fl | O_NONBLOCK);
    n = read(m, got, sizeof got);
    CHECK(r == 0 && n == 10 && !memcmp(got, "\033[?25l\033[9]", 10),
          "a terminal (a pty): exactly ESC[?25l ESC[9] written (%zd bytes)", n);
  } else
    CHECK(0, "a pty to stand in for tty0 (posix_openpt: %s)", strerror(errno));
  const char *td = getenv("TMPDIR");
  char dir[512];
  snprintf(dir, sizeof dir, "%s/display_safety_XXXXXX", td && *td ? td : "/tmp");
  char reg[600] = "", reg2[600] = "", none[600] = "";
  if (mkdtemp(dir)) {
    snprintf(reg, sizeof reg, "%s/tty0", dir);
    snprintf(reg2, sizeof reg2, "%s/keyb", dir);
    snprintf(none, sizeof none, "%s/missing_tty0", dir);
    int fd = open(reg, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0)
      close(fd);
    fd = open(reg2, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0)
      close(fd);
    struct stat st;
    int r1 = mdj_console_disarm(reg), regsz = stat(reg, &st) == 0 ? (int)st.st_size : -1, r2 = mdj_console_disarm(none),
        made = stat(none, &st) == 0;
    CHECK(r1 < 0 && regsz == 0, "a regular file in tty0's place: refused, nothing written (%d bytes)", regsz);
    CHECK(r2 < 0 && !made, "a missing tty0: refused, nothing created");
  } else
    CHECK(0, "a scratch directory (%s)", strerror(errno));
  touched = 0;
  r = mdj_console_disarm("/dev/null");
  CHECK(
      r < 0 && touched == 0,
      "/dev/null in tty0's place (a character device, all the check asked before the review): refused, nothing written");
  touched = 0;
  chr_isatty = 0;
  r = mdj_console_disarm(CHR_PATH);
  CHECK(r < 0 && touched == 0 && chr_isatty == 1,
        "a character device that is not a terminal (10:229): asked isatty, refused, nothing written");

  printf("[3] G4: an MTD device, an mtdblock or a memory device is refused, whatever path names it\n");

  static const struct {
    mode_t mode;
    unsigned ma, mi;
    int bad;
    const char *what;
  } dv[] = {{S_IFCHR, 90, 0, 1, "char 90:0 (mtd0, the boot area)"},
            {S_IFCHR, 90, 1, 1, "char 90:1 (mtd0ro)"},
            {S_IFCHR, 90, 6, 1, "char 90:6 (mtd3)"},
            {S_IFBLK, 31, 0, 1, "block 31:0 (mtdblock0)"},
            {S_IFBLK, 31, 3, 1, "block 31:3 (mtdblock3)"},
            {S_IFCHR, 1, 1, 1, "char 1:1 (mem)"},
            {S_IFCHR, 1, 2, 1, "char 1:2 (kmem)"},
            {S_IFCHR, 1, 3, 1, "char 1:3 (null)"},
            {S_IFCHR, 1, 4, 1, "char 1:4 (port)"},
            {S_IFCHR, 1, 5, 1, "char 1:5 (zero)"},
            {S_IFCHR, 1, 11, 1, "char 1:11 (kmsg)"},
            {S_IFCHR, 29, 0, 0, "char 29:0 (fb0)"},
            {S_IFCHR, 4, 0, 0, "char 4:0 (tty0)"},
            {S_IFCHR, 136, 2, 0, "char 136:2 (a pty)"},
            {S_IFCHR, 116, 48, 0, "char 116:48 (pcmC1D0p)"},
            {S_IFCHR, 251, 0, 0, "char 251:0 (a control-driver node: its major is dynamic)"},
            {S_IFBLK, 8, 1, 0, "block 8:1 (sda1, the stick)"},
            {S_IFREG, 90, 0, 0, "a regular file whose st_rdev reads 90:0"}};

  int nbad = 0, nok = 0;
  for (unsigned i = 0; i < sizeof dv / sizeof *dv; i++) {
    int got = mdj_dev_forbidden(dv[i].mode | 0600, makedev(dv[i].ma, dv[i].mi));
    if (got == dv[i].bad) {
      if (got)
        nbad++;
      else
        nok++;
    } else
      CHECK(0, "%s: %s, want %s", dv[i].what, got ? "refused" : "allowed", dv[i].bad ? "refused" : "allowed");
  }
  CHECK(
      nbad == 11 && nok == 7,
      "mdj_dev_forbidden on crafted numbers: char 90 (3), block 31 (2) and char 1 (6) refused; fb0, tty0, a pty, the PCM, a control-driver node, the stick and a regular file allowed");
  static const char *const bad[] = {MTD_PATH, MTDB_PATH, "/dev/null", "/dev/zero", "/dev/full"};
  static const char *const badname[] = {"a model MTD node (char 90:0)", "a model mtdblock (block 31:0)",
                                        "/dev/null (1:3)", "/dev/zero (1:5)", "/dev/full (1:7)"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
    const char *p = bad[i];
    touched = 0;
    mdj_fb_t g;
    errno = 0;
    int rf = mdj_fb_open(&g, p), ef = errno;
    int rt = mdj_console_disarm(p);
    mdj_out_t o;
    mdj_out_open(&o, p, p);
    mdj_out_guard(&o, p, p);
    int oo = o.keyb_fd < 0 && o.keyb_errno == EACCES && o.vfd_fd < 0 && o.vfd_errno == EACCES;
    mdj_out_write(&o, 1, 0);
    mdj_out_ext_mute(&o, 1);
    mdj_out_close(&o);
    CHECK(
        rf < 0 && ef == EACCES && g.fd < 0 && rt < 0 && oo && touched == 0,
        "%s as --fb, --tty0, --keyb and --vfd: each open refused (EACCES), nothing reached it (%d ioctl/mmap/isatty/write)",
        badname[i], touched);
  }
  if (reg[0]) {
    mdj_out_t o;
    int ro = mdj_out_open(&o, reg2, reg);
    mdj_out_guard(&o, reg2, reg);
    CHECK(ro == 0 && o.keyb_fd >= 0 && o.vfd_fd >= 0,
          "regular files in keyb's and vfd's places (the tests' stand-ins) still open");
    mdj_out_close(&o);
    unlink(reg2);
  }
  if (reg[0]) {
    unlink(reg);
    rmdir(dir);
  }

  printf(
      "[4] one page (the stock kernel's fb0): frames drawn off screen, copied to the panel in one pass, upright or turned 180 degrees\n");
  {
    static uint8_t keep[0x3fc00], keep2[0x3fc00];
    const size_t FL = 0x3fc00;
    model_pages = 1;
    pans = 0;
    other_ioctls = 0;
    memset(fbmem, 0xa5, sizeof fbmem); /* what the panel showed before (the stock app's frame) */
    mdj_fb_t g;
    int r = mdj_fb_open(&g, FB_PATH);
    uint8_t *bb = r == 0 ? mdj_fb_backbuf(&g) : 0;
    CHECK(r == 0 && g.pages == 1 && g.map == fbmem && g.ram && bb == g.ram && g.mem == g.ram && g.rot == 0,
          "fb0 opened, one page: frames are drawn into a frame of RAM, not the mapped fb0 (%p, fb0 %p)", (void *)bb,
          (void *)fbmem);
    if (r == 0 && g.ram) {
      draw_pattern(&g, 1);
      mdj_fb_fill(&g, 0, 0, 100, 20, mdj_rgb565(255, 0, 0));
      mdj_fb_print(&g, &MDJ_F_MED, 10, 30, "MDJ", mdj_rgb565(255, 255, 255), 0);
      memcpy(keep, g.ram, FL);
      CHECK(
          all_bytes(fbmem, FL, 0xa5),
          "a whole frame drawn (pixels, a fill, text): nothing reached fb0 before the flip (the panel still shows the frame before)");
      mdj_fb_flip(&g);
      CHECK(!memcmp(fbmem, keep, FL) && g.flips == 1,
            "the flip, upright (rot 0): fb0 holds the frame exactly, copied in one flip (%u)", g.flips);
      CHECK(!memcmp(g.ram, keep, FL) && mdj_fb_backbuf(&g) == g.ram,
            "the frame drawn is unchanged by the flip, and the next one is drawn there again");
      draw_pattern(&g, 7);
      mdj_fb_fill(&g, 0, 0, 100, 20, mdj_rgb565(0, 255, 0));
      memcpy(keep2, g.ram, FL);
      CHECK(!memcmp(fbmem, keep, FL), "the next frame drawn: fb0 still holds the last one flipped");
      mdj_fb_set_rot(&g, 180);
      mdj_fb_flip(&g);
      CHECK(
          is_turned(fbmem, keep2, 480, 272) && !memcmp(fbmem, keep2 + FL - 2, 2) && !memcmp(fbmem + FL - 2, keep2, 2),
          "the flip, turned (rot 180): fb0 is the frame's pixels in reverse order (its top-left pixel is fb0's bottom-right)");
      CHECK(
          !memcmp(g.ram, keep2, FL),
          "the frame drawn stays upright (a screenshot reads it: mdj_player's PPMs come from the frame drawn, not from fb0)");
      draw_pattern(&g, 9);
      memcpy(keep, g.ram, FL);
      mdj_fb_flip(&g);
      CHECK(is_turned(fbmem, keep, 480, 272), "every flip after it turned too");
      mdj_fb_set_rot(&g, 0);
      mdj_fb_flip(&g);
      CHECK(!memcmp(fbmem, keep, FL), "rot 0 again: as drawn");
      mdj_fb_set_rot(&g, 90);
      CHECK(g.rot == 0, "a way round other than 0 or 180 is taken as 0");
      CHECK(pans == 0 && other_ioctls == 0,
            "the flips pan nothing and ask no other ioctl, no blank (%d pans, %d others)", pans, other_ioctls);
      CHECK(g.flips == 4 && g.copy_sum_us >= g.copy_max_us && g.iv_max_us == g.copy_max_us,
            "the copies counted: %u flips, %llu us in all, the worst %u us", g.flips, (unsigned long long)g.copy_sum_us,
            g.copy_max_us);
    }
    mdj_fb_close(&g);
    /* the frame drawn live, as before, when there is no RAM for it: a frame the size of a page that does not fit the
     * mapping */
    memset(fbmem, 0xa5, sizeof fbmem);
    setenv("MDJ_FB_GEOM", "480x273", 1);
    r = mdj_fb_open(&g, FB_PATH);
    unsetenv("MDJ_FB_GEOM");
    CHECK(r == 0 && !g.ram && mdj_fb_backbuf(&g) == fbmem,
          "a frame larger than the mapping (MDJ_FB_GEOM 480x273): no frame of RAM, drawn live into fb0 as before");
    if (r == 0) {
      mdj_fb_set_rot(&g, 180);
      mdj_fb_fill(&g, 0, 0, 4, 1, 0x1234);
      mdj_fb_flip(&g);
      uint16_t *p = (uint16_t *)fbmem;
      CHECK(p[0] == 0x1234 && p[3] == 0x1234 && p[4] == 0xa5a5 && g.flips == 0,
            "... and the flip leaves it as drawn (it cannot be turned; nothing copied)");
    }
    mdj_fb_close(&g);
  }

  printf("[5] the way round: the unit type's default, MDJ_KEYMAP.txt's ROTATE= over it\n");
  {
    static const int ut[] = {0x0d, 0x05, 0x01, 0x09, 0x11, 0x15, 0, -1};
    static const int want[] = {180, 180, 0, 0, 0, 0, 0, 0};
    int ok = 1;
    for (unsigned i = 0; i < sizeof ut / sizeof *ut; i++)
      if (mdj_fb_unit_rot(ut[i]) != want[i]) {
        ok = 0;
        printf("  unit type 0x%x: %d\n", ut[i], mdj_fb_unit_rot(ut[i]));
      }
    CHECK(
        ok,
        "turned on the MDJ-900's unit types 0x0d (measured) and 0x05 (assumed the same panel); upright on 0x01, 0x09, 0x11, 0x15, unknown and none");
    mdj_keymap_t k;
    mdj_keymap_default(&k);
    CHECK(k.rotate == -1, "no ROTATE= line: -1, the unit type decides");
    int r1 = mdj_keymap_line(&k, "ROTATE=180", 0), v1 = k.rotate, r2 = mdj_keymap_line(&k, "ROTATE=0", 0),
        v2 = k.rotate, r3 = mdj_keymap_line(&k, "ROTATE=180 # the MDJ-900", 0), v3 = k.rotate;
    CHECK(r1 == 1 && v1 == 180 && r2 == 1 && v2 == 0 && r3 == 1 && v3 == 180,
          "ROTATE=180, ROTATE=0, and with a comment after it: applied (%d %d, %d %d, %d %d)", r1, v1, r2, v2, r3, v3);
    static const char *const bad[] = {"ROTATE=90",   "ROTATE=270",  "ROTATE=",     "ROTATE=180x",
                                      "ROTATE=-180", "ROTATE=+180", "ROTATE=1800", "ROTATE=yes"};
    int nb = 0;
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
      int rr = mdj_keymap_line(&k, bad[i], 0);
      if (rr == -1 && k.rotate == 180)
        nb++;
      else
        printf("  %s: %d (rotate %d)\n", bad[i], rr, k.rotate);
    }
    CHECK(
        nb == 8,
        "ROTATE=90, 270, nothing, 180x, -180, +180, 1800 and yes: each a value the player does not read (-1: logged and ignored by the load), the setting unchanged");
    const char *td = getenv("TMPDIR");
    char kf[600];
    snprintf(kf, sizeof kf, "%s/display_safety_keymap_%d.txt", td && *td ? td : "/tmp", (int)getpid());
    FILE *o = fopen(kf, "w");
    int wrote = 0;
    if (o) {
      fputs("\xEF\xBB\xBFROTATE = 0\r\nROTATE=45\r\n", o);
      wrote = fclose(o) == 0;
    }
    mdj_keymap_default(&k);
    int n = wrote ? mdj_keymap_load(&k, kf, 0, 0) : -9;
    unlink(kf);
    CHECK(
        n == 1 && k.rotate == 0,
        "MDJ_KEYMAP.txt as Notepad writes it (a BOM, CRLF, blanks round the '='): ROTATE = 0 applied, ROTATE=45 ignored (%d override, rotate %d)",
        n, k.rotate);
  }

  printf("[6] two pages: the pan-based flip as before, the page drawn turned in place first when rot is 180\n");
  {
    const size_t FL = 0x3fc00;
    static uint8_t keep[0x3fc00];
    model_pages = 2;
    pans = 0;
    other_ioctls = 0;
    memset(fbmem, 0xa5, sizeof fbmem);
    mdj_fb_t g;
    int r = mdj_fb_open(&g, FB_PATH);
    CHECK(r == 0 && g.pages == 2 && !g.ram && g.back == 1 && mdj_fb_backbuf(&g) == fbmem + FL,
          "two pages: no frame of RAM, drawn into the page not shown (page 1)");
    if (r == 0 && g.pages == 2) {
      draw_pattern(&g, 3);
      memcpy(keep, fbmem + FL, FL);
      mdj_fb_flip(&g);
      CHECK(pans == 1 && next_buf == FB0_PHYS + 272 * 960 && !memcmp(fbmem + FL, keep, FL) && g.back == 0 &&
                g.flips == 0,
            "rot 0: the pan to page 1 (NEXT_BUF 0x%08x), the page as drawn, the next frame on page 0", next_buf);
      mdj_fb_set_rot(&g, 180);
      draw_pattern(&g, 5);
      memcpy(keep, fbmem, FL);
      mdj_fb_flip(&g);
      CHECK(pans == 2 && next_buf == FB0_PHYS && is_turned(fbmem, keep, 480, 272) && g.back == 1 && g.flips == 1,
            "rot 180: page 0 turned in place, then the pan to it (NEXT_BUF 0x%08x)", next_buf);
      CHECK(other_ioctls == 0, "no other ioctl, no blank");
    }
    mdj_fb_close(&g);
    model_pages = 1;
  }

  printf(
      "[7] one page: only what changed reaches fb0 (the test player's part C), turned or not; nothing when nothing changed\n");
  {
    static uint16_t prev[480 * 272];
    static uint8_t sp[480 * 272 / 8];
    const size_t FL = 0x3fc00;
    model_pages = 1;
    pans = 0;
    other_ioctls = 0;
    memset(fbmem, 0xa5, sizeof fbmem);
    mdj_fb_t g;
    int r = mdj_fb_open(&g, FB_PATH);
    CHECK(r == 0 && g.ram && g.last == g.ram + FL && g.mem == g.ram && !g.last_ok,
          "the open allocates the frame last presented with the frame drawn, in one allocation, once");
    if (r == 0 && g.last) {
      uint16_t *fr = (uint16_t *)g.ram, *pn = (uint16_t *)fbmem;
      draw_pattern(&g, 11);
      mdj_fb_flip(&g);
      CHECK(g.whole == 1 && g.rows == 272 && g.spans == 272 * 60 && !memcmp(fbmem, g.ram, FL) &&
                !memcmp(g.last, g.ram, FL) && g.last_ok,
            "the first flip copies the whole frame (fb0 held the stock app's), and the frame into last");
      memset(fbmem, 0x5a, FL);
      mdj_fb_flip(&g);
      CHECK(
          all_bytes(fbmem, FL, 0x5a) && g.idle == 1 && g.rows == 272 && g.spans == 272 * 60 && g.flips == 2,
          "the same frame again: nothing written to fb0 (the bytes put there behind its back stay), counted as a flip that wrote nothing");
      for (int rot = 0; rot <= 180; rot += 180) {
        /* (rot 180: a change of the way round, a whole copy) */
        mdj_fb_set_rot(&g, rot);
        memcpy(prev, fr, FL);
        mdj_fb_flip(&g);
        uint32_t whole = g.whole;
        uint64_t r0 = g.rows, s0 = g.spans;
        memset(fbmem, 0x5a, FL);
        fr[45 * 480 + 123] ^= 0x0821;
        mdj_fb_flip(&g);
        int ok1 = whole == g.whole && g.rows == r0 + 1 && g.spans == s0 + 1;
        for (int i = 0; i < 480 * 272 && ok1; i++) {
          int j = rot ? 480 * 272 - 1 - i : i;
          ok1 = pn[i] == (j / 480 == 45 && (j % 480) / 8 == 123 / 8 ? fr[j] : 0x5a5a);
        }
        CHECK(
            ok1,
            "%s: one pixel changed (x 123, y 45): fb0 gets exactly its 8-pixel span, %s, and nothing else (1 row, 1 span)",
            rot ? "turned 180 degrees" : "upright",
            rot ? "at row 226, span 44, its pixels in reverse order" : "at row 45, span 15");
      }
      /* 400 frames of random edits, upright then turned then upright: after every flip each 16-byte span that
       * differs from the frame presented before is in fb0 (turned when rot is 180) and nothing else was written, but
       * at a whole copy (the first, a change of the way round, every 128th): there fb0 holds the whole frame. The
       * counters follow */
      uint32_t lcg = 12345u;
      /* (since: the flips since the last whole copy, as the flip counts them) */
      int bad = 0, n_idle = 0, n_whole = 0, since = g.since, rotnow = g.rot;
      uint32_t idle0 = g.idle, whole0 = g.whole;
      uint64_t rows0 = g.rows, spans0 = g.spans, rw = 0, sw = 0;
      for (int k = 0; k < 400; k++) {
        int rot = k < 100 ? 0 : k < 250 ? 180 : 0;
        if (rot != rotnow) {
          mdj_fb_set_rot(&g, rot);
          rotnow = rot;
          since = -1;
        }
        memcpy(prev, fr, FL);
        lcg = lcg * 1103515245u + 12345u;
        int kind = (int)(lcg >> 28);
        if (kind < 3) {
        } else if (kind < 12) {
          lcg = lcg * 1103515245u + 12345u;
          int x = (int)(lcg >> 16) % 480, y = (int)(lcg >> 8) % 272, w = 1 + (int)(lcg >> 3) % 64,
              h = 1 + (int)(lcg >> 20) % 9;
          mdj_fb_fill(&g, x, y, w, h, (uint16_t)(lcg ^ (lcg >> 13)));
        } else if (kind < 15) {
          for (int t = 0; t < 20; t++) {
            lcg = lcg * 1103515245u + 12345u;
            mdj_fb_pixel(&g, (int)(lcg >> 12) % 480, (int)(lcg >> 4) % 272, (uint16_t)(lcg >> 16));
          }
        } else
          draw_pattern(&g, lcg);
        int nsp = 0, nrow = 0;
        for (int y = 0; y < 272; y++) {
          int any = 0;
          for (int s = 0; s < 60; s++) {
            sp[y * 60 + s] = memcmp(fr + y * 480 + s * 8, prev + y * 480 + s * 8, 16) != 0;
            nsp += sp[y * 60 + s];
            any |= sp[y * 60 + s];
          }
          nrow += any;
        }
        int w_exp = since < 0 || ++since >= 128;
        if (w_exp)
          since = 0;
        memset(fbmem, 0x5a, FL);
        uint32_t wh = g.whole, ic = g.idle;
        uint64_t iu = g.idle_us, wu = g.whole_us;
        mdj_fb_flip(&g);
        int was_whole = g.whole != wh;
        /* (each kind's µs only on its own flips) */
        if (was_whole != w_exp || (g.idle_us != iu && g.idle == ic) || (g.whole_us != wu && !was_whole)) {
          bad++;
          continue;
        }
        if (was_whole) {
          n_whole++;
          rw += 272;
          sw += 272 * 60;
          if (!(rot ? is_turned(fbmem, g.ram, 480, 272) : !memcmp(fbmem, g.ram, FL)))
            bad++;
          continue;
        }
        if (!nsp)
          n_idle++;
        rw += (uint64_t)nrow;
        sw += (uint64_t)nsp;
        for (int i = 0; i < 480 * 272; i++) {
          int j = rot ? 480 * 272 - 1 - i : i;
          if (pn[i] != (sp[(j / 480) * 60 + (j % 480) / 8] ? fr[j] : 0x5a5a)) {
            bad++;
            break;
          }
        }
      }
      CHECK(
          !bad && g.idle - idle0 == (uint32_t)n_idle && g.whole - whole0 == (uint32_t)n_whole && g.rows - rows0 == rw &&
              g.spans - spans0 == sw && n_whole == 5 && n_idle > 10 && g.idle_us + g.whole_us <= g.copy_sum_us,
          "400 frames of random edits (fills, pixels, a whole new frame, none), upright, turned, upright: after each flip exactly the spans that changed reached fb0, turned as the frame is, or at the first flip, the two changes of the way round and every 128th the whole frame (%d of them); %d wrote nothing; the rows and spans written counted (%llu, %llu), and the time of the flips that wrote nothing and of the whole ones each only on its own kind%s",
          n_whole, n_idle, (unsigned long long)rw, (unsigned long long)sw,
          bad ? " — a flip wrote what did not change, or missed what did, or a time went to the wrong kind" : "");
      CHECK(!memcmp(g.last, g.ram, FL), "last holds the frame presented");
      /* the frame last presented missing (no RAM for it): every flip copies the whole frame, as before */
      draw_pattern(&g, 99);
      mdj_fb_flip(&g);
      uint8_t *keep_last = g.last;
      g.last = 0;
      uint32_t wh = g.whole;
      memset(fbmem, 0x5a, FL);
      mdj_fb_flip(&g);
      CHECK(g.whole == wh + 1 && !memcmp(fbmem, g.ram, FL),
            "without the frame last presented: the same frame copied whole again (%u)", g.whole - wh);
      g.last = keep_last;
      CHECK(pans == 0 && other_ioctls == 0, "no pan, no other ioctl, no blank (%d pans, %d others)", pans,
            other_ioctls);
    }
    mdj_fb_close(&g);
  }

  printf(
      "[8] two buffers (FINDINGS Addendum 74, SAFETY D8): the panel driver's node and the LCDIF modelled, the player's whole sequence\n");
  {
    const uint32_t P0 = FB0_PHYS, P1 = FB1_PHYS;
    static uint8_t up[0x3fc00];
    const size_t FL = 0x3fc00;
    /* the normalization from every state the driver's record, NEXT_BUF and the panel can be in, at four phases of
     * the refresh; on a panel refreshing every 32 ms (the model's own) and, since test player 5.1, on the first
     * unit's measured 18.68 ms (the phases scaled to it), so that the measurement after each start is seen refused
     * and taken */
    static const int64_t pn[2] = {32000, 18680};
    int nst = 0, nok = 0;
    for (int pi = 0; pi < 2; pi++) {
      int64_t p = pn[pi], phase[4] = {1, p * 5000 / 32000, p * 17000 / 32000, p - 1};
      m_frame_us = p;
      for (int st = 0; st < 8; st++)
        for (int ph = 0; ph < 4; ph++) {
          uint32_t rec = st & 1 ? P1 : P0, nxt = st & 2 ? P1 : P0, scan = st & 4 ? P1 : P0;
          m_reset(rec, nxt, scan, phase[ph]);
          mdj_fb_t g;
          int r = mdj_fb_open(&g, FB_PATH);
          const char *why = r == 0 ? mdj_fbuf_open(&g) : "fb0 not opened";
          int ok = r == 0 && !why && nb_opens == 1 && nb_flags == (O_RDWR | O_CLOEXEC) && nb_flips == 1 &&
                   nb_mmaps == 1 && nb_map_t - nb_flip_t >= 100000 && nb_len == 0x3FC00 &&
                   nb_prot == (PROT_READ | PROT_WRITE) && nb_mflags == MAP_SHARED && nb_off == 0 && m_rec == P0 &&
                   next_buf == P0 && g.fb1 == fb1mem && g.mem == fb1mem && !g.ram && !g.last && g.pend && pans == 0 &&
                   other_ioctls == 0 && nb_other == 0 && nb_isopen && vs_calls == 12 && !vs_badfd && !vs_badarg &&
                   g.vs_why == (p == 18680 ? 0 : 2) && mdj_fb_settle_us(&g) == want_settle(m_frame_us);
          m_adv(m_frame_us);
          ok = ok && m_scan == P0;
          nst++;
          nok += ok;
          if (!ok)
            printf(
                "  start: record %s, NEXT_BUF %s, panel %s, phase %lld of %lld: %s; %d flip(s), %d mmap(s) (0x%zx, %lld us after the flip); after: record %s, NEXT_BUF %s, panel %s; why %d, settle %d\n",
                phys_name(rec), phys_name(nxt), phys_name(scan), (long long)phase[ph], (long long)p,
                why ? why : "two buffers", nb_flips, nb_mmaps, nb_len, (long long)(nb_map_t - nb_flip_t),
                phys_name(m_rec), phys_name(next_buf), phys_name(m_scan), g.vs_why, (int)g.settle_us);
          mdj_fb_close(&g);
        }
    }
    m_frame_us = 32000;
    CHECK(
        nok == nst && nst == 64,
        "the normalization, from all 8 states of the driver's record, NEXT_BUF and the panel and 4 phases of the refresh, on a 32 ms panel and on the first unit's 18.68 ms one (%d of %d): the node opened once by its path, O_RDWR|O_CLOEXEC; one flip, at least 100 ms, then exactly one mmap, of 0x3FC00 B, RW, MAP_SHARED, offset 0; after it the record and NEXT_BUF on fb0, the panel within a refresh; fb1 the first buffer drawn, the frames of RAM freed; no pan; then the panel's refresh measured (test player 5, DECISIONS Q130): 12 waits on fb0, each with a pointer to 0, judged by Sander's rule (DECISIONS Q136): the 18.68 ms panel taken (drawn again 20.68 ms after each flip), the 32 ms one refused (not within 15-25 ms: 40 ms as before)",
        nok, nst);
    /* why each step: the mmap alone leaves a pan's state (record fb1, panel fb0) as it is; the flip without the wait,
     * before the panel latched it, leaves the record and NEXT_BUF on fb1 */
    m_reset(P1, P0, P0, 9000);
    nb_isopen = 1;
    mt_mmap(0, 0x3FC00, PROT_READ | PROT_WRITE, MAP_SHARED, FBUF_FD, 0);
    int g1 = m_rec == P1;
    m_reset(P0, P0, P0, 20000);
    nb_isopen = 1;
    mt_ioctl(FBUF_FD, 0x4004E800u, (void *)0);
    mt_mmap(0, 0x3FC00, PROT_READ | PROT_WRITE, MAP_SHARED, FBUF_FD, 0);
    m_adv(m_frame_us);
    int nowait = m_rec == P1 && m_scan == P1;
    CHECK(
        g1 && nowait,
        "(the model: the mmap alone leaves a pan's record on fb1; a flip with no wait before the mmap leaves the record and the panel on fb1: each step of the normalization is needed)");
    /* a previous run's pan, through the real code (A58's G1: the record left on fb1, the panel on fb0), then a start in
     * the two buffers */
    m_reset(P1, P1, P1, 9000);
    {
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fb_pan0(&g);
      m_adv(m_frame_us);
      int pan = pans == 1 && m_rec == P1 && next_buf == P0 && m_scan == P0;
      mdj_fb_close(&g);
      mdj_fb_t h;
      const char *why = mdj_fb_open(&h, FB_PATH) == 0 ? mdj_fbuf_open(&h) : "fb0";
      int ok = !why && m_rec == P0 && next_buf == P0;
      m_adv(m_frame_us);
      CHECK(
          pan && ok && m_scan == P0,
          "a previous run's pan (record fb1, panel fb0: G1) then a start in the two buffers: the record and the panel on fb0 (%s)",
          why ? why : "two buffers");
      mdj_fb_close(&h);
    }
    /* frames: the stock app killed on fb1; then 40 frames, the caller's gaps 0, 10, 40 ms and random: each frame drawn
     * whole into the hidden buffer (fb1 on even frames, fb0 on odd), never into the one the panel scans or is about to
     * latch, never before a refresh has passed since the flip that hid it; after each flip the panel shows the frame
     * just drawn, upright or turned 180 degrees */
    for (int rot = 0; rot <= 180; rot += 180) {
      static const int64_t period[4] = {16667, 18680, 32000, 39999};
      int bad_hand = 0, bad_settle = 0, bad_show = 0, bad_ready = 0, bad_count = 0, waited = 0, runs = 0;
      for (int pi = 0; pi < 4; pi++) {
        /* panels refreshing at 60, 53.5 (the first unit's), 31 and 25 Hz */
        m_frame_us = period[pi];
        m_reset(P1, P1, P1, 12345);
        mdj_fb_t g;
        const char *why = mdj_fb_open(&g, FB_PATH) == 0 ? mdj_fbuf_open(&g) : "fb0";
        mdj_fb_set_rot(&g, rot);
        /* (fb1 hidden since the mapping) */
        unsigned rf = nb_map_rf;
        uint32_t lcg = 99;
        /* (60 and 53.5 Hz taken: 18.7 and 20.7 ms; 31 and 25 Hz not within 15-25 ms: 40 ms) */
        int64_t want = want_settle(m_frame_us);
        int vs0 = vs_calls;
        for (int k = 0; k < 40 && !why; k++) {
          int64_t gap = k % 4 == 0 ? 0 : k % 4 == 1 ? 10000 : k % 4 == 2 ? 40000 : (int64_t)(rnd(&lcg) % 60000);
          m_adv(gap);
          if (mdj_fb_ready(&g, m_now) != (m_now - g.flip_us >= want))
            bad_ready++;
          int64_t t0 = m_now;
          uint8_t *bb = mdj_fb_backbuf(&g);
          waited += m_now > t0;
          uint32_t ph = m_phys(bb);
          if (ph != (k & 1 ? P0 : P1))
            bad_hand++;
          if (ph == m_scan || ph == next_buf || m_refreshes == rf || m_now - g.flip_us < want)
            bad_settle++;
          draw_pattern(&g, (unsigned)k * 7919u);
          {
            mdj_fb_t u;
            ram_fb(&u, up);
            draw_pattern(&u, (unsigned)k * 7919u);
          }
          mdj_fb_flip(&g);
          rf = m_refreshes;
          m_tick_to(m_next_refresh);
          if (m_scan != ph || !(rot ? is_turned(m_mem(m_scan), up, 480, 272) : !memcmp(m_mem(m_scan), up, FL)))
            bad_show++;
        }
        /* (the 12 waits at the open, none with the frames) */
        bad_count += why || g.flips != 40 || nb_flips != 41 || nb_mmaps != 1 || pans || other_ioctls || nb_other ||
                     mdj_fb_pan0(&g) != -1 || mdj_fb_pan(&g, &g.var) != -1 || pans || g.copy_sum_us < g.copy_max_us ||
                     g.iv_max_us != g.copy_max_us || g.flip_fail || vs0 != 12 || vs_calls != 12 || vs_badfd ||
                     vs_badarg || mdj_fb_settle_us(&g) != want;
        runs++;
        mdj_fb_close(&g);
      }
      m_frame_us = 32000;
      CHECK(
          !bad_hand && !bad_settle && !bad_show && !bad_ready && !bad_count && waited > 0 && runs == 4,
          "%s, panels refreshing at 60, 53.5 (the first unit's), 31 and 25 Hz: 40 frames each, drawn whole into the hidden buffer (fb1, fb0, fb1 ...: %d wrong), never into the one the panel scans or is about to latch nor before a refresh has passed since the flip that hid it (%d; the guard waited %d times for callers that came early), and shown by the next refresh (%d not); mdj_fb_ready true exactly from the settle after a flip, the one the measurement at the open took (%d ms for the 31 and 25 Hz panels, refused; 18.7 and 20.7 ms for the 60 and 53.5 Hz ones, taken; %d wrong); 40 flips counted with their times, the one mapping, the 12 waits at the open and none after, no pan (mdj_fb_pan0 and mdj_fb_pan refused), no other ioctl (%d runs wrong)",
          rot ? "turned 180 degrees" : "upright", bad_hand, bad_settle, waited, bad_show, MDJ_FB_SETTLE_US / 1000,
          bad_ready, bad_count);
    }
    /* the refresh measured at the start (test player 5, FINDINGS Addendum 76 §15; DECISIONS Q130, taken by Q136's rule
     * since test player 5.1): the main loop as it runs (loop_run), at the first unit's measured 53.5 Hz (18.68 ms), the
     * boot stream's 52.3 Hz and the ends of the plausible range, 15 and 25 ms (until test player 5.1: 52.3 and 31.4 Hz,
     * the 31.4 Hz panel now refused), the LCDIF latching NEXT_BUF at the VSYNC edge, 4 lines before it (the end of the
     * active lines) or 12 lines after it (the first active line), 4 s each: never a frame drawn into the buffer on show
     * or about to be latched, and the frame rate; then the same with the fixed 40 ms wait and 40 ms gate of the player
     * before (its frame rate) */
    {
      static const int64_t per[4] = {18680, 19116, 15000, 25000};
      int bad = 0, badset = 0, runs = 0;
      double lo[4][2], hi[4][2];
      for (int i = 0; i < 4; i++)
        for (int j = 0; j < 2; j++) {
          lo[i][j] = 1e9;
          hi[i][j] = 0;
        }
      for (int pi = 0; pi < 4; pi++)
        for (int li = 0; li < 3; li++)
          for (int old = 0; old < 2; old++) {
            int64_t line = per[pi] / 288;
            m_frame_us = per[pi];
            m_latch_off = li == 0 ? 0 : li == 1 ? -4 * line : 12 * line;
            m_reset(P1, P1, P1, 7777);
            mdj_fb_t g;
            const char *why = mdj_fb_open(&g, FB_PATH) == 0 ? mdj_fbuf_open(&g) : "fb0";
            if (why || vs_calls != 12 || g.vs_why != 0 || mdj_fb_settle_us(&g) != want_settle(per[pi]) ||
                g.gate_us != MDJ_FB_GATE_SYNC_US)
              badset++;
            /* the player before test player 5 */
            if (old) {
              g.settle_us = MDJ_FB_SETTLE_US;
              g.gate_us = MDJ_FB_GATE_US;
            }
            int b = 0, fr = why ? 0 : loop_run(&g, 4000000, 1234u + (uint32_t)(pi * 7 + li * 3 + old), &b);
            double r = fr / 4.0;
            bad += b;
            runs++;
            if (r < lo[pi][old])
              lo[pi][old] = r;
            if (r > hi[pi][old])
              hi[pi][old] = r;
            if (vs_calls != 12)
              badset++;
            mdj_fb_close(&g);
          }
      m_latch_off = 0;
      m_frame_us = 32000;
      double ho = 0;
      for (int i = 0; i < 4; i++)
        if (hi[i][1] > ho)
          ho = hi[i][1];
      CHECK(
          !bad && !badset && runs == 24 && lo[0][0] >= 28 && lo[1][0] >= 28 && lo[2][0] >= 28 && lo[3][0] >= 27 &&
              ho < 21.5,
          "the refresh measured at the start (DECISIONS Q130) and taken (Q136), the main loop as it runs (a pass every 2-2.5 ms, frames drawn in 5-10 ms), 4 s at each of the first unit's 53.5 Hz (18.68 ms), the boot stream's 52.3 Hz and the range's ends, 15 and 25 ms, the LCDIF latching NEXT_BUF at the VSYNC edge, 4 lines before it or 12 lines after it: no frame drawn into the buffer the panel scans or is about to latch (%d), the waits and the settle as measured (%d wrong); %.2f-%.2f frames a second at 53.5 Hz, %.2f-%.2f at 52.3 Hz and %.2f-%.2f at 15 ms (28 at least), %.2f-%.2f at 25 ms (27 at least: its settle, 27 ms, outlasts some frames' gate); with the fixed 40 ms wait and 40 ms gate of the player before, at most %.2f (under 21.5)",
          bad, badset, lo[0][0], hi[0][0], lo[1][0], hi[1][0], lo[2][0], hi[2][0], lo[3][0], hi[3][0], ho);
    }
    /* a flip with nothing drawn since the last one shows nothing: the hidden buffer is two frames old */
    m_reset(P0, P0, P0, 3000);
    {
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fbuf_open(&g);
      draw_pattern(&g, 5);
      mdj_fb_flip(&g);
      int f1 = nb_flips;
      m_adv(100000);
      mdj_fb_flip(&g);
      CHECK(nb_flips == f1 && g.flips == 1,
            "a flip with nothing drawn since the last one is skipped (the hidden buffer holds a frame two flips old)");
      mdj_fb_close(&g);
    }
    /* the exits: each leaves the panel on fb0 with the record agreeing, or a state the next mmap of the node
     * repairs; a stock app started afterwards (its mmap, its frames drawn into the node's buffer first) shows every
     * frame it draws */
    for (int n = 1; n <= 2; n++) {
      m_reset(P1, P1, P1, 7000);
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fbuf_open(&g);
      mdj_fb_set_rot(&g, 180);
      for (int k = 0; k < n; k++) {
        m_adv(45000);
        draw_pattern(&g, (unsigned)k + 11u);
        mdj_fb_flip(&g);
      }
      {
        mdj_fb_t u;
        ram_fb(&u, up);
        draw_pattern(&u, (unsigned)n - 1u + 11u);
      }
      int shown1 = g.odd == 1, f0 = nb_flips;
      int64_t tf = g.flip_us;
      m_adv(5000);
      /* (fb0 is written once the settle has passed) */
      mdj_fb_hand_back(&g);
      int64_t tb = nb_flip_t;
      m_adv(m_frame_us);
      int ok = m_rec == P0 && next_buf == P0 && m_scan == P0 && is_turned(fbmem, up, 480, 272) &&
               nb_flips == f0 + (shown1 ? 1 : 0) && (!shown1 || tb - tf >= want_settle(m_frame_us)) &&
               nb_munmaps == 1 && nb_unmap_len == 0x3FC00 && !nb_isopen && nb_closes == 1 && !g.fb1 && g.fbuf_fd == -1;
      CHECK(
          ok && stock_app(6),
          "the clean exit (SIGTERM, the hand-overs 42 and 43: app_shutdown's mdj_fb_hand_back) with %s on show: %s; fb0 on show holding the last frame, the record and NEXT_BUF on fb0, fb1 unmapped (0x3FC00), the node closed; a stock app started afterwards shows every frame",
          shown1 ? "fb1" : "fb0",
          shown1 ? "the frame copied into fb0 once a refresh has passed since the last flip, one more flip"
                 : "no flip");
      mdj_fb_close(&g);
    }
    m_reset(P0, P1, P0, 7000);
    {
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fbuf_open(&g);
      m_adv(45000);
      draw_pattern(&g, 3);
      mdj_fb_flip(&g);
      m_adv(50000);
      /* a crash: the kernel closes the node */
      nb_isopen = 0;
      CHECK(
          m_scan == P1 && m_rec == P1 && stock_app(6),
          "a crash (or a kill) with fb1 on show: the stock app's own mmap re-points NEXT_BUF and the record at fb0 and it shows every frame");
    }
    m_reset(P0, P0, P0, 31000);
    {
      /* dead right after the flip, before the panel latched it */
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fbuf_open(&g);
      m_adv(45000);
      draw_pattern(&g, 4);
      mdj_fb_flip(&g);
      nb_isopen = 0;
      CHECK(stock_app(6),
            "a crash right after a flip, before the panel latched it: the stock app (seconds later) shows every frame");
    }
    /* dead between the normalizing flip and the mmap */
    m_reset(P0, P0, P0, 500);
    nb_isopen = 1;
    mt_ioctl(FBUF_FD, 0x4004E800u, (void *)0);
    nb_isopen = 0;
    CHECK(stock_app(6),
          "a crash inside the normalization, between its flip and its mmap: the stock app shows every frame");
    m_reset(P1, P1, P1, 500);
    {
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fbuf_open(&g);
      m_adv(45000);
      draw_pattern(&g, 4);
      mdj_fb_flip(&g);
      m_adv(45000);
      draw_pattern(&g, 5);
      mdj_fb_flip(&g);
      nb_isopen = 0;
      /* the checker restarts the player */
      mdj_fb_t h;
      const char *why = mdj_fb_open(&h, FB_PATH) == 0 ? mdj_fbuf_open(&h) : "fb0";
      m_adv(m_frame_us);
      CHECK(!why && m_rec == P0 && next_buf == P0 && m_scan == P0,
            "a crash, then our own next start: its normalization puts the record and the panel on fb0 (%s)",
            why ? why : "two buffers");
      mdj_fb_close(&h);
      m_adv(1000);
      CHECK(stock_app(6), "... and a stock app after that one's clean exit shows every frame");
    }
    m_reset(P1, P1, P1, 500);
    {
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      mdj_fb_pan0(&g);
      m_adv(m_frame_us);
      mdj_fb_close(&g);
      CHECK(
          !stock_app(6),
          "(the model sees the difference: after the fallback's pan, A58's G1 state, a stock app draws one flip out of phase — the documented leftover of the copy, which the two buffers do not leave)");
    }

    /* every refusal leaves the copy as it was: nothing mapped, the node closed, the frames of RAM kept, the caller's
     * pan allowed */
    struct {
      int err, busy, flip, map, minor, watch;
      mode_t mode;
      unsigned ma, mi;
      const char *what, *want;
    } fbk[] = {
        {ENOENT, 0, 0, 0, 0, 0, S_IFCHR, 252, 0, "the node missing (ENOENT)", "its node is missing"},
        {0, 1, 0, 0, 0, 0, S_IFCHR, 252, 0, "the node held (EBUSY: a stock app still running)",
         "its node is busy (another program holds it)"},
        {0, 0, 0, 0, 0, 0, S_IFCHR, 252, 1, "char 252:1", "its node is not char 252:0"},
        {0, 0, 0, 0, 0, 0, S_IFCHR, 251, 0, "char 251:0", "its node is not char 252:0"},
        {0, 0, 0, 0, 0, 0, S_IFBLK, 252, 0, "block 252:0", "its node is not char 252:0"},
        {0, 0, 0, 0, 0, 1, S_IFCHR, 1, 3, "a memory device (char 1:3)", "its node is not char 252:0"},
        {0, 0, 0, 0, 0, 1, S_IFCHR, 90, 0, "an MTD device (char 90:0)", "its node is not char 252:0"},
        {0, 0, 0, 0, 0, 1, S_IFCHR, 10, 63, "mxs_viim (char 10:63)", "its node is not char 252:0"},
        {0, 0, 1, 0, 0, 0, S_IFCHR, 252, 0, "the flip refused", "the driver refused the flip"},
        {0, 0, 0, 1, 0, 0, S_IFCHR, 252, 0, "the mapping refused", "the driver refused the mapping"},
        {0, 0, 0, 0, 1, 0, S_IFCHR, 252, 0, "fb0 not the kernel's (char 29:1)", "fb0 is not the kernel's (char 29:0)"}};

    int nf = 0, nfok = 0;
    for (unsigned i = 0; i < sizeof fbk / sizeof *fbk; i++) {
      m_reset(P1, P1, P1, 700);
      nb_err = fbk[i].err;
      nb_isopen = fbk[i].busy;
      nb_flip_refuse = fbk[i].flip;
      nb_map_refuse = fbk[i].map;
      fb0_rdev_minor = fbk[i].minor;
      nb_watch = fbk[i].watch;
      nb_mode = fbk[i].mode | 0644;
      nb_rdev = makedev(fbk[i].ma, fbk[i].mi);
      mdj_fb_t g;
      int r = mdj_fb_open(&g, FB_PATH);
      const char *why = r == 0 ? mdj_fbuf_open(&g) : "fb0 not opened";
      int ok = r == 0 && why && !strcmp(why, fbk[i].want) && !g.fb1 && g.fbuf_fd == -1 && g.ram && g.mem == g.ram &&
               nb_isopen == fbk[i].busy && touched == 0 && (fbk[i].minor ? nb_opens == 0 : nb_opens == 1) &&
               nb_flips == (fbk[i].map ? 1 : 0) && nb_mmaps == (fbk[i].map ? 1 : 0) && mdj_fb_pan0(&g) == 0 &&
               pans == 1 && vs_calls == 0;
      draw_pattern(&g, 1);
      mdj_fb_flip(&g);
      ok = ok && !memcmp(fbmem, g.ram, FL);
      nf++;
      nfok += ok;
      if (!ok)
        printf("  %s: %s\n", fbk[i].what, why ? why : "(two buffers)");
      mdj_fb_close(&g);
    }
    m_reset(P1, P1, P1, 700);
    setenv("MDJ_FB_GEOM", "480x273", 1);
    {
      mdj_fb_t g;
      int r = mdj_fb_open(&g, FB_PATH);
      unsetenv("MDJ_FB_GEOM");
      const char *why = r == 0 ? mdj_fbuf_open(&g) : "fb0";
      nf++;
      nfok += why && !strcmp(why, "fb0 is not one page of 480x272 RGB565") && nb_opens == 0;
      mdj_fb_close(&g);
    }
    CHECK(
        nfok == nf && nf == 12,
        "every refusal (the node missing or held, char 252:1, 251:0, block 252:0, a memory, MTD or mxs_viim device behind the path — nothing reaching those —, the flip or the mapping refused, fb0 not the kernel's or not 480x272: %d of %d) says why, maps nothing, leaves the node closed and the copy as it was (its frames of RAM, its pan, a frame copied to fb0), and makes no wait for the refresh",
        nfok, nf);
    /* the panel driver's node or mxs_viim given as --fb: refused before any ioctl or mmap reaches it */
    m_reset(P1, P1, P1, 700);
    int bad = 0;
    for (int i = 0; i < 2; i++) {
      mdj_fb_t g;
      errno = 0;
      int r = mdj_fb_open(&g, i ? VIIM_PATH : N252_PATH);
      bad += !(r < 0 && errno == EACCES && g.fd < 0);
    }
    CHECK(
        !bad && touched == 0,
        "the panel driver's node (char 252:0, any name) and mxs_viim (char 10:63) given as --fb: refused (EACCES), no ioctl or mmap reached them");
    m_clock = 0;
  }

  printf(
      "[9] the frame drawn turned 180 degrees as it is drawn, and the loop band's tint applied as it is written (Addendum 74): nothing read back\n");
  {
    static uint8_t ma[0x3fc00], mb[0x3fc00], mc[0x3fc00], md[0x3fc00];
    const size_t FL = 0x3fc00;
    int bad_ref = 0, bad_turn = 0, n = 0;
    for (uint32_t sd = 1; sd <= 300; sd++) {
      uint32_t s = sd * 2654435761u;
      int wx = (int)(rnd(&s) % 540) - 30, wy = (int)(rnd(&s) % 300) - 14, ww = (int)(rnd(&s) % 300),
          wh = (int)(rnd(&s) % 200);
      uint8_t r = (uint8_t)rnd(&s), gg = (uint8_t)rnd(&s), b = (uint8_t)rnd(&s);
      int al = 1 + (int)(rnd(&s) % 255);
      uint16_t bg = (uint16_t)rnd(&s);
      int n1 = (int)(rnd(&s) % 40), n2 = (int)(rnd(&s) % 20);
      mdj_fb_t A, B, C;
      ram_fb(&A, ma);
      ram_fb(&B, mb);
      ram_fb(&C, mc);
      C.turn = 1;
      mdj_fb_clear(&A, bg);
      scene(&A, sd, n1);
      ref_tint(&A, wx, wy, ww, wh, r, gg, b, al);
      scene(&A, sd + 7777u, n2);
      mdj_fb_t *fs[2] = {&B, &C};
      for (int i = 0; i < 2; i++) {
        mdj_fb_tint_on(fs[i], wx, wy, ww, wh, r, gg, b, al);
        mdj_fb_clear(fs[i], bg);
        scene(fs[i], sd, n1);
        mdj_fb_tint_off(fs[i]);
        scene(fs[i], sd + 7777u, n2);
      }
      bad_ref += memcmp(ma, mb, FL) != 0;
      bad_turn += !is_turned(mc, mb, 480, 272);
      n++;
    }
    CHECK(
        !bad_ref && !bad_turn && n == 300,
        "300 random frames (fills, lines, pixels, images, text, partly off the frame; a random tint window, everything under it drawn while it is on): the tint applied as written == the old read-back tint, pixel for pixel (%d differ); drawn turned == drawn upright and turned (%d differ)",
        bad_ref, bad_turn);
    /* the waveform strips with a loop: mdj_wave_draw_overview and mdj_wave_draw_detail_loop (mdj_ui.h's deck view)
     * against their read-back references, upright and turned */
    static mdj_wave_t wv;
    static uint16_t det[6000];
    static uint32_t tf[40];
    static uint8_t tn[40];
    uint32_t s = 77;
    memset(&wv, 0, sizeof wv);
    for (int i = 0; i < 6000; i++)
      det[i] = (uint16_t)rnd(&s);
    wv.det = det;
    wv.det_n = 6000;
    wv.det_is_colour = 1;
    wv.det_per_sec = 150;
    wv.have_ov = 1;
    for (int i = 0; i < MDJ_OV_W; i++) {
      wv.ov_h[i] = (uint8_t)(rnd(&s) & 31);
      wv.ov_i[i] = rnd(&s) % 6000;
    }
    for (int i = 0; i < 40; i++) {
      tf[i] = (uint32_t)i * 20000u;
      tn[i] = (uint8_t)(1 + i % 4);
    }
    int bw = 0, bt = 0, nw = 0;
    uint32_t total = 6000u * 44100u / 150u;
    for (int k = 0; k < 60; k++) {
      uint32_t pos = rnd(&s) % total, li = rnd(&s) % total,
               lo = k % 5 == 0 ? 0xffffffffu : li + 1 + rnd(&s) % (total / 3), cue = rnd(&s) % total;
      int loop = k % 7 != 0;
      wv.pos_left = k & 1;
      wv.overview_half = (k >> 1) & 1;
      mdj_fb_t A, B, C;
      ram_fb(&A, ma);
      ram_fb(&B, mb);
      ram_fb(&C, mc);
      C.turn = 1;
      memset(ma, 0, FL);
      memset(mb, 0, FL);
      memset(mc, 0, FL);
      ref_overview(&A, &wv, 0, 160, 480, 40, pos, total, cue, li, lo);
      ref_detail_loop(&A, &wv, pos, 44100, 6000, tf, 40, tn, loop && lo != 0xffffffffu, li, lo);
      for (int i = 0; i < 2; i++) {
        mdj_fb_t *F = i ? &C : &B;
        mdj_wave_draw_overview(F, &wv, 0, 160, 480, 40, pos, total, cue, li, lo);
        mdj_wave_draw_detail_loop(F, &wv, 0, 46, 480, 104, pos, 44100, 6000, tf, 40, tn, loop && lo != 0xffffffffu, li,
                                  lo);
      }
      bw += memcmp(ma, mb, FL) != 0;
      bt += !is_turned(mc, mb, 480, 272);
      nw++;
      (void)md;
    }
    CHECK(
        !bw && !bt && nw == 60,
        "the overview and the detail view with a loop (its band, bar and lines), 60 positions and loops, the playhead centred or left, the overview mirrored or half: == the read-back versions they replace (%d differ); drawn turned == drawn upright and turned (%d differ)",
        bw, bt);
  }
  printf(
      "[10] the panel's refresh measured once, at the start (test player 5, FINDINGS Addendum 76 §15; Sander's decision of 2026-11-21, DECISIONS Q130), judged by his rule of 2026-11-22 (DECISIONS Q136; test player 5.1, FINDINGS Addendum 77)\n");
  {
    const uint32_t P1 = FB1_PHYS;
    char txt[512];
    m_clock = 1;

    /* taken: the first unit's measured 18.68 ms (refused until test player 5.1: 2.3 % off the boot stream's 19.116 ms),
     * the boot stream's 19.116 ms, the plausible range's ends (15 and 25 ms), a 60 Hz and a 22 ms panel (both refused
     * before: no divider of the boot stream's frame), 19.116 ms with an edge inside the first wait's wake-up, and the
     * first unit's 18.68 ms with the waiter waking 0-0.9 ms late (the ten then up to 1.8 ms apart); each 12 waits on
     * fb0 with a pointer to 0, the first at once (its status latched), the log's line as it should read, the boot
     * stream's figure in it as a sanity check */
    /* (an edge 100 us into the first wait's wake-up: the second ends at once too, 0.2 ms after that edge; still
     * taken) */
    static const struct {
      int64_t p, ph, jit;
      int settle;
      const char *a, *b;
    } tk[] = {
        {18680, 7777, 0, 20680,
         "the panel refreshes every 18.68 ms, 53.5 Hz (10 refreshes measured 18.68-18.68 ms, at most 2 ms apart and all within 15-25 ms; the first wait 150 us; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured 2.3 % faster)",
         "): a buffer is drawn again 20.7 ms after the flip that hid it, a frame at most every 33.3 ms"},
        {19116, 7777, 0, 21116,
         "the panel refreshes every 19.12 ms, 52.3 Hz (10 refreshes measured 19.12-19.12 ms, at most 2 ms apart and all within 15-25 ms; the first wait 150 us; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured the same to 0.1 %)",
         "): a buffer is drawn again 21.1 ms after the flip that hid it, a frame at most every 33.3 ms"},
        {15000, 7777, 0, 17000, "the panel refreshes every 15.00 ms, 66.7 Hz (10 refreshes measured 15.00-15.00 ms,",
         "measured 21.5 % faster): a buffer is drawn again 17.0 ms after the flip that hid it, a frame at most every 33.3 ms"},
        {25000, 7777, 0, 27000, "the panel refreshes every 25.00 ms, 40.0 Hz (10 refreshes measured 25.00-25.00 ms,",
         "measured 30.8 % slower): a buffer is drawn again 27.0 ms after the flip that hid it, a frame at most every 33.3 ms"},
        {16667, 7777, 0, 18667, "the panel refreshes every 16.67 ms, 60.0 Hz (10 refreshes measured 16.67-16.67 ms,",
         "measured 12.8 % faster): a buffer is drawn again 18.7 ms after the flip that hid it"},
        {22000, 7777, 0, 24000, "the panel refreshes every 22.00 ms, 45.5 Hz (10 refreshes measured 22.00-22.00 ms,",
         "measured 15.1 % slower): a buffer is drawn again 24.0 ms after the flip that hid it"},
        {19116, 4520, 0, 21116, "the panel refreshes every 19.12 ms, 52.3 Hz (10 refreshes measured 19.07-19.12 ms,",
         "drawn again 21.1 ms after the flip that hid it"},
        {18680, 7777, 900, 0, "the panel refreshes every 18.",
         "ms, at most 2 ms apart and all within 15-25 ms; the first wait "}};

    int nt = 0, okt = 0;
    for (unsigned i = 0; i < sizeof tk / sizeof *tk; i++) {
      m_frame_us = tk[i].p;
      m_reset(P1, P1, P1, tk[i].ph);
      vs_jit = tk[i].jit;
      mdj_fb_t g;
      const char *why = mdj_fb_open(&g, FB_PATH) == 0 ? mdj_fbuf_open(&g) : "fb0";
      mdj_fb_refresh_text(&g, txt, sizeof txt, 0);
      /* (the gate judged once the settle has passed) */
      m_adv(50000);
      int ok = !why && vs_calls == 12 && !vs_badfd && !vs_badarg && g.vs_why == 0 && g.gate_us == MDJ_FB_GATE_SYNC_US &&
               g.settle_us == g.vs_us + 2000 && g.vs_hi_us - g.vs_lo_us <= 2000 && g.settle_us >= g.vs_hi_us &&
               g.vs_first_us < 1000 + tk[i].jit && strstr(txt, tk[i].a) && strstr(txt, tk[i].b) &&
               !mdj_fb_due(&g, m_now, m_now - 33333) && mdj_fb_due(&g, m_now, m_now - 33334) &&
               (tk[i].settle ? g.settle_us == tk[i].settle && mdj_fb_settle_us(&g) == want_settle(tk[i].p) &&
                                   g.vs_us == tk[i].p &&
                                   (tk[i].ph != 4520 || (g.vs_lo_us == tk[i].p - 50 && g.vs_hi_us == tk[i].p))
                             : g.vs_lo_us >= tk[i].p - 900 && g.vs_hi_us <= tk[i].p + 900 && g.vs_hi_us > g.vs_lo_us &&
                                   g.settle_us >= tk[i].p + 1000);
      nt++;
      okt += ok;
      if (!ok)
        printf("  %lld us (jitter %lld): %s (%d waits, why %d, settle %d, gate %d, first %d us, measured %d-%d)\n",
               (long long)tk[i].p, (long long)tk[i].jit, txt, vs_calls, g.vs_why, (int)g.settle_us, (int)g.gate_us,
               (int)g.vs_first_us, (int)g.vs_lo_us, (int)g.vs_hi_us);
      mdj_fb_close(&g);
    }
    vs_jit = 0;
    CHECK(
        okt == nt && nt == 8,
        "taken (%d of %d): the first unit's measured 18.68 ms (refused until test player 5.1, 2.3 %% off the boot stream's figure), the boot stream's 19.116 ms, the range's ends 15 and 25 ms, a 60 Hz and a 22 ms panel (refused before: no divider of the boot stream's frame), 19.116 ms with an edge in the first wait's wake-up (one interval 50 us short) and 18.68 ms with the waiter waking 0-0.9 ms late: 12 waits on fb0, each with a pointer to 0, the first ended at once (the status latched); drawn again one refresh (the median) + 2 ms after each flip (20,680, 21,116, 17,000, 27,000, 18,667 and 24,000 us; with the jitter at least the slowest refresh measured and 1 ms over the true one), the main loop's gate 33.3 ms (a frame 33,334 us after the last, not 33,333); the log's line says so, with the fastest and slowest of the ten and the boot stream's 19.12 ms as a sanity check (2.3 %% faster, the same, 21.5 %% faster ...)",
        okt, nt);

    /* refused: each leaves 40 ms and the 40 ms gate, says why, and makes no wait after the first answer that is not
     * 1-10 */
    static const struct {
      int mode, at;
      int64_t p, jit;
      int calls, why;
      const char *say;
    } no[] = {
        {1, 1, 19116, 0, 1, 1,
         "the refresh not measured (FBIO_WAITFORVSYNC, wait 1 of 12: timed out, no VSYNC interrupt within 0.1 s)"},
        {1, 5, 19116, 0, 5, 1, "the refresh not measured (FBIO_WAITFORVSYNC, wait 5 of 12: timed out"},
        {2, 1, 19116, 0, 1, 1, "the refresh not measured (FBIO_WAITFORVSYNC, wait 1 of 12: a signal ended it)"},
        {3, 1, 19116, 0, 1, 1, "the refresh not measured (FBIO_WAITFORVSYNC, wait 1 of 12: Invalid argument)"},
        {4, 1, 19116, 0, 1, 1,
         "the refresh not measured (FBIO_WAITFORVSYNC, wait 1 of 12: it answered 0, not the wait)"},
        {5, 3, 19116, 0, 3, 1,
         "the refresh not measured (FBIO_WAITFORVSYNC, wait 3 of 12: it answered 11, not the wait)"},
        {0, 1, 18680, 4000, 12, 3, "ms: more than 2 ms apart; the first wait "},
        {0, 1, 14000, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 14.00-14.00 ms, their median 14.00 ms: not all within 15-25 ms; the first wait 150 us; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured 26.8 % faster)"},
        {0, 1, 26000, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 26.00-26.00 ms, their median 26.00 ms: not all within 15-25 ms; the first wait 150 us;"},
        {0, 1, 12744, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 12.74-12.74 ms, their median 12.74 ms: not all within 15-25 ms;"},
        {0, 1, 31860, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 31.86-31.86 ms, their median 31.86 ms: not all within 15-25 ms;"},
        {0, 1, 38232, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 38.23-38.23 ms, their median 38.23 ms: not all within 15-25 ms;"},
        {0, 1, 8000, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 8.00-8.00 ms, their median 8.00 ms: not all within 15-25 ms;"},
        {0, 1, 50000, 0, 12, 2,
         "the refresh not taken (10 refreshes measured 50.00-50.00 ms, their median 50.00 ms: not all within 15-25 ms;"}};

    int nn = 0, okn = 0;
    int64_t tmo_us = 0;
    for (unsigned i = 0; i < sizeof no / sizeof *no; i++) {
      m_frame_us = no[i].p;
      m_reset(P1, P1, P1, 7777);
      vs_mode = no[i].mode;
      vs_fail_at = no[i].at;
      vs_jit = no[i].jit;
      mdj_fb_t g;
      int64_t t0 = m_now;
      const char *why = mdj_fb_open(&g, FB_PATH) == 0 ? mdj_fbuf_open(&g) : "fb0";
      if (i == 0)
        tmo_us = m_now - t0;
      mdj_fb_refresh_text(&g, txt, sizeof txt, 0);
      m_adv(50000); /* (the gate judged once the settle has passed) */
      int ok =
          !why && g.fb1 && vs_calls == no[i].calls && !vs_badfd && !vs_badarg && g.vs_why == no[i].why &&
          g.settle_us == MDJ_FB_SETTLE_US && g.gate_us == MDJ_FB_GATE_US && strstr(txt, no[i].say) &&
          strstr(
              txt,
              "a buffer is drawn again 40.0 ms after the flip that hid it, a frame at most every 40 ms, as before") &&
          !mdj_fb_due(&g, m_now, m_now - 40000) && mdj_fb_due(&g, m_now, m_now - 40001) &&
          (no[i].why == 1 || strstr(txt, "the refresh not taken (10 refreshes measured "));
      nn++;
      okn += ok;
      if (!ok)
        printf("  case %u: %s (%d waits, why %d, settle %d, gate %d)\n", i, txt, vs_calls, g.vs_why, (int)g.settle_us,
               (int)g.gate_us);
      mdj_fb_close(&g);
    }
    vs_jit = 0;
    CHECK(
        okn == nn && nn == 14 && tmo_us <= 200000 + 1000,
        "refused (%d of %d), each with 40 ms after a flip and the 40 ms gate, as before, the reason in the log's line: the interrupt never coming (exactly 1 wait; the open, its 100 ms normalization included, over within %lld ms), or not from the 5th wait on (5 waits), a signal, EINVAL and an answer of 0 (1 wait each), of 11 at the 3rd (3 waits); the first unit's 18.68 ms panel with a waiter waking 0-4 ms late (more than 2 ms apart); 14 and 26 ms panels (not within Sander's 15-25 ms), the 12.74, 31.86 and 38.23 ms ones (the boot stream's frame over the dividers 2, 5 and 6, which the rule took until test player 5.1), 8 and 50 ms panels: 12 waits each, the fastest and slowest of the ten, their median and the boot stream's figure in the line",
        okn, nn, (long long)(tmo_us / 1000));

    /* the rule's edges, fed to mdj_fb_refresh_set directly: t[1] the first wait (at once), t[2] the second (a part of a
     * refresh), neither interval counted; then 10 refreshes, na of them a and the rest b */
    /* a clock counting in 10 ms ticks: 10 and 20 ms */
    struct {
      int64_t first, part, a, b;
      int na, why, settle;
    } ed[] = {
        {50, 7000, 18680, 18680, 10, 0, 20680}, /* the first unit's: refused until test player 5.1 (2.3 % off 19,116) */
        {50, 1, 19116, 19116, 10, 0, 21116},
        {50, 80000, 19116, 19116, 10, 0, 21116}, /* the first two intervals not counted, whatever they are */
        /* 2 % over and under the boot stream's figure (refused before): taken */
        {50, 7000, 19499, 19499, 10, 0, 21499},
        {50, 7000, 18733, 18733, 10, 0, 20733},
        {50, 7000, 15000, 15000, 10, 0, 17000},
        {50, 7000, 14999, 14999, 10, 2, 40000}, /* the range's floor in, 1 us under it out */
        {50, 7000, 25000, 25000, 10, 0, 27000},
        {50, 7000, 25001, 25001, 10, 2, 40000}, /* its ceiling in, 1 us over it out */
        {50, 7000, 14999, 15500, 1, 2, 40000},
        {50, 7000, 24500, 25001, 9, 2, 40000}, /* one of the ten outside, their median inside: out */
        {50, 7000, 17680, 19680, 5, 0, 20680},
        {50, 7000, 17680, 19681, 5, 3, 40000}, /* 2 ms apart in (the median 18,680 + 2 ms: the slowest), 2.001 ms out */
        {50, 7000, 17616, 20616, 5, 3, 40000}, /* 3 ms apart (the median 19,116: taken until test player 5.1): out */
        {50, 7000, 18680, 37360, 9, 3, 40000}, /* an edge missed: one of the ten two refreshes */
        {50, 7000, 10000, 20000, 4, 3, 40000}};

    int ne = 0, oke = 0;
    for (unsigned i = 0; i < sizeof ed / sizeof *ed; i++) {
      int64_t t[13];
      t[0] = 5000000;
      t[1] = t[0] + ed[i].first;
      t[2] = t[1] + ed[i].part;
      for (int j = 0; j < 10; j++)
        t[j + 3] = t[j + 2] + (j < ed[i].na ? ed[i].a : ed[i].b);
      mdj_fb_t g;
      memset(&g, 0, sizeof g);
      mdj_fb_refresh_set(&g, t, 12, 10, 0);
      int ok = g.vs_why == ed[i].why && mdj_fb_settle_us(&g) == ed[i].settle &&
               g.gate_us == (ed[i].why ? MDJ_FB_GATE_US : MDJ_FB_GATE_SYNC_US) && g.vs_calls == 12 &&
               g.vs_first_us == ed[i].first;
      ne++;
      oke += ok;
      if (!ok)
        printf("  edge %u: why %d, settle %lld, gate %d\n", i, g.vs_why, (long long)mdj_fb_settle_us(&g),
               (int)g.gate_us);
    }
    {
      int64_t t[13] = {0};
      mdj_fb_t g;
      memset(&g, 0, sizeof g);
      for (int j = 1; j < 12; j++)
        t[j] = t[j - 1] + 19116;
      /* the 12th wait timed out */
      mdj_fb_refresh_set(&g, t, 11, -1, ETIMEDOUT);
      ne++;
      oke += g.vs_why == 1 && g.vs_calls == 12 && g.settle_us == MDJ_FB_SETTLE_US && g.gate_us == MDJ_FB_GATE_US;
    }
    {
      /* an early return: the 7th wait woke 19 ms late, past the next edge, */
      int64_t t[13];
      mdj_fb_t g;
      memset(&g, 0, sizeof g);
      t[0] = 0;
      t[1] = 150;
      t[2] = 7000;
      for (int j = 3; j <= 12; j++)
        t[j] = t[2] + (j - 2) * 18680;
      t[7] += 19000;
      /* whose latched status ended the 8th at once */
      t[8] = t[7] + 150;
      mdj_fb_refresh_set(&g, t, 12, 10, 0);
      ne++;
      oke += g.vs_why == 3 && g.settle_us == MDJ_FB_SETTLE_US && g.vs_lo_us == 150 && g.vs_hi_us == 18680 + 19000;
    }
    CHECK(
        oke == ne && ne == 18,
        "the rule's edges (%d of %d): the first two intervals never counted (1 us or 80 ms); the first unit's 18.68 ms and 2 %% over and under the boot stream's 19,116 us (refused until test player 5.1) taken; 15 and 25 ms in, 14.999 and 25.001 ms out, also as one of the ten with their median inside; the slowest 2 ms over the fastest in (drawn again the median + 2 ms, the slowest refresh), 2.001 ms out, and 3 ms (taken before) out; an edge missed, an early return after a late wake-up and a clock in 10 ms ticks out; a timeout at the 12th wait: not taken",
        oke, ne);
    /* the tolerance's worst case: the median under the true refresh by the most a 2 ms spread allows (6 of the ten at
     * the fastest, 4 at the slowest: 0.8 ms under their mean) with the wake-ups 10 ms later at the 2nd wait than at the
     * 12th (the mean 1 ms under the true refresh): the settle is still 0.2 ms over the true refresh. The same pattern
     * at a 3 ms spread (the tolerance until test player 5.1, its median on the boot stream's divider 3, which that rule
     * then took) would leave the settle 0.2 ms short of it: refused */
    {
      static const int up2[10] = {1, 0, 1, 0, 1, 0, 1, 0, 0, 0};
      int wc = 0;
      for (int w = 0; w < 2; w++) {
        int64_t sp = w ? 3000 : 2000, dn = w ? 2200 : 1800, hg = sp - dn, m = w ? 19116 : 18680, T = m + dn,
                lam = 10000, t[13];
        mdj_fb_t g;
        memset(&g, 0, sizeof g);
        /* (each wake-up: its edge + lam; the edges T apart) */
        t[0] = 0;
        t[1] = 150;
        t[2] = 6000 + lam;
        for (int j = 0; j < 10; j++) {
          int64_t step = up2[j] ? hg : -dn;
          lam += step;
          t[j + 3] = t[j + 2] + T + step;
        }
        mdj_fb_refresh_set(&g, t, 12, 10, 0);
        if (!w)
          wc += g.vs_why == 0 && g.vs_lo_us == m && g.vs_hi_us == m + sp && g.vs_us == m && g.settle_us == T + 200 &&
                lam == 0;
        else
          wc += g.vs_why == 3 && g.vs_lo_us == m && g.vs_hi_us == m + sp && g.vs_us == m &&
                g.settle_us == MDJ_FB_SETTLE_US && lam == 0 && m + 2000 == T - 200;
      }
      CHECK(
          wc == 2,
          "the tolerance's worst case (6 of the ten at the fastest, 4 at the slowest, the wake-ups 10 ms later at the 2nd wait than at the 12th): at the 2 ms spread taken with the settle 0.2 ms over the true refresh (20,680 us for 20,480); at a 3 ms spread, which the rule until test player 5.1 took (its median 19,116 us on the boot stream's divider 3: drawn again 21,116 us after each flip, 0.2 ms under the true 21,316), refused (%d of 2)",
          wc);
    }
    /* 4,000 random measurements: a true refresh T in 15-25 ms, the second wait a part of a refresh after the first,
     * each wake-up after an edge 0-L µs late, L 1 ms (2,000) or 10 ms (2,000). Wake-ups within 1 ms of each other and T
     * in 16-24 ms (every refresh measured then within 15-25 ms): always taken. Every measurement taken: the settle at
     * least the slowest refresh measured, and over the true refresh by at least 1 ms (L 1 ms) or 0.2 ms (L 10 ms) */
    {
      uint32_t s = 20261122u;
      int nr = 0, must = 0, took = 0, bad = 0, wrong = 0;
      for (int k = 0; k < 4000; k++) {
        int64_t L = k < 2000 ? 1000 : 10000, T = 15000 + (int64_t)(rnd(&s) % 10001), t[13], e;
        mdj_fb_t g;
        memset(&g, 0, sizeof g);
        t[0] = 0;
        t[1] = 150;
        e = t[1] + 1 + (int64_t)(rnd(&s) % (uint32_t)T);
        for (int j = 2; j <= 12; j++, e += T)
          t[j] = e + (int64_t)(rnd(&s) % (uint32_t)L);
        mdj_fb_refresh_set(&g, t, 12, 10, 0);
        nr++;
        int in = L == 1000 && T >= 16000 && T <= 24000;
        must += in;
        if (g.vs_why == 0) {
          took++;
          if (g.settle_us < g.vs_hi_us || g.settle_us < T + (L == 1000 ? 1000 : 200))
            wrong++;
        } else if (in)
          bad++;
      }
      CHECK(
          nr == 4000 && !bad && !wrong && must > 1000,
          "4,000 random measurements (a true refresh of 15-25 ms, the wake-ups after each edge up to 1 ms late, or up to 10 ms): all %d with the wake-ups within 1 ms and the refresh 16-24 ms taken (%d not); every one taken (%d) left a settle at least the slowest refresh measured and over the true refresh by 1 ms (within 1 ms) or 0.2 ms (within 10 ms) (%d not)",
          must, bad, took, wrong);
    }
    /* the lines' room: app_fb_two's 512 B and app_fb_log's 200 B hold the widest figures (each time 999,999,999 us, the
     * longest reason) */
    {
      mdj_fb_t g;
      memset(&g, 0, sizeof g);
      char b4[512], b2[200];
      int fit = 0;
      g.vs_calls = 12;
      g.vs_why = 3;
      g.vs_us = g.vs_hi_us = g.vs_first_us = 999999999;
      g.vs_lo_us = 0;
      g.settle_us = MDJ_FB_SETTLE_US;
      g.gate_us = MDJ_FB_GATE_US;
      mdj_fb_refresh_text(&g, b4, sizeof b4, 0);
      mdj_fb_refresh_text(&g, b2, sizeof b2, 1);
      fit += strlen(b4) < sizeof b4 - 1 && strstr(b4, ", as before") && strlen(b2) < sizeof b2 - 1 &&
             strstr(b2, "after each flip");
      g.vs_why = 2;
      mdj_fb_refresh_text(&g, b4, sizeof b4, 0);
      mdj_fb_refresh_text(&g, b2, sizeof b2, 1);
      fit += strlen(b4) < sizeof b4 - 1 && strstr(b4, ", as before") && strlen(b2) < sizeof b2 - 1 &&
             strstr(b2, "after each flip");
      g.vs_why = 0;
      g.vs_us = g.vs_lo_us = g.vs_hi_us = 25000;
      g.settle_us = 27000;
      g.gate_us = MDJ_FB_GATE_SYNC_US;
      mdj_fb_refresh_text(&g, b4, sizeof b4, 0);
      mdj_fb_refresh_text(&g, b2, sizeof b2, 1);
      fit += strlen(b4) < sizeof b4 - 1 && strstr(b4, "a frame at most every 33.3 ms") && strlen(b2) < sizeof b2 - 1 &&
             strstr(b2, "after each flip");
      g.vs_why = 1;
      g.vs_r = -1;
      g.vs_err = EILSEQ;
      g.settle_us = MDJ_FB_SETTLE_US;
      mdj_fb_refresh_text(&g, b4, sizeof b4, 0);
      mdj_fb_refresh_text(&g, b2, sizeof b2, 1);
      fit += strlen(b4) < sizeof b4 - 1 && strstr(b4, ", as before") && strlen(b2) < sizeof b2 - 1 &&
             strstr(b2, "after each flip");
      CHECK(
          fit == 4,
          "the log's lines fit the player's buffers whole (the start's 512 B, the minute's 200 B) with every figure at its widest, taken, refused and not measured (%d of 4)",
          fit);
    }
    /* none in the copy (one buffer), and none once the main loop runs: 10 s of frames and the hand-back after the 12 of
     * the start */
    m_frame_us = 19116;
    m_reset(P1, P1, P1, 700);
    nb_err = ENOENT;
    {
      mdj_fb_t g;
      mdj_fb_open(&g, FB_PATH);
      const char *why = mdj_fbuf_open(&g);
      int r = mdj_fb_vsync(&g);
      int64_t n0 = m_now;
      CHECK(
          why && r == -1 && vs_calls == 0 && !g.fb1 && mdj_fb_settle_us(&g) == MDJ_FB_SETTLE_US &&
              !mdj_fb_due(&g, n0, n0 - 40000) && mdj_fb_due(&g, n0, n0 - 40001),
          "one buffer (the node missing: %s): no wait made, mdj_fb_vsync refuses without a call (%d), and the copy keeps its 40 ms gate",
          why ? why : "-", r);
      mdj_fb_close(&g);
    }
    m_reset(P1, P1, P1, 700);
    {
      mdj_fb_t g;
      const char *why = mdj_fb_open(&g, FB_PATH) == 0 ? mdj_fbuf_open(&g) : "fb0";
      int v0 = vs_calls, b = 0, fr = why ? 0 : loop_run(&g, 10000000, 99u, &b);
      m_adv(50000);
      mdj_fb_hand_back(&g);
      CHECK(
          !why && v0 == 12 && vs_calls == 12 && !b && fr >= 280 && !vs_badfd && !vs_badarg,
          "the waits only at the start: 12 at the open, none in 10 s of the main loop (%d frames, none into the buffer on show) nor at the hand-back (%d in all)",
          fr, vs_calls);
      mdj_fb_close(&g);
    }
    m_frame_us = 32000;
    m_clock = 0;
  }
  return verdict();
}
