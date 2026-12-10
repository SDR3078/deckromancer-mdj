/* mdj_fb.h — framebuffer layer for the MDJ replacement player.
 * Target: the MDJ's 4.3" panel = 480x272 landscape RGB565, stride 960 B, 0x3FC00 B per frame
 * (Addendum 19: the kernel's only panel entry is "lms430" and lists x_res/y_res as 272/480 —
 * the EVK BSP quirk — while the LCDIF scans 480 px per line and the stock player addresses the
 * buffer 480 wide; the boot stream even pre-clears exactly 0x3FC00 B for the boot logo).
 * So: read the geometry from the kernel, but if it reports the swapped 272x480 (or a 0x3FC00
 * buffer), use 480x272 / stride 960. Override with MDJ_FB_GEOM=WxH[:stride] for bring-up.
 * Handles 16bpp RGB565 (expected) and 32bpp XRGB fallback.
 * Double-buffering via FBIOPAN_DISPLAY when the driver exposes 2 virtual pages. With ONE page (the MDJ's stock kernel: the first
 * unit's log, `pages=1`, FINDINGS Addendum 60) drawing into fb0 itself showed every half-drawn frame (flicker): so the open
 * allocates one frame of RAM, everything is drawn there (mem), and mdj_fb_flip copies it to the mapped fb0 (map) in one pass. If
 * that allocation fails, the frame is drawn live as before. The panel of the MDJ-900 scans fb0 turned 180 degrees (its stock app
 * stores its frame that way, Addendum 60): mdj_fb_set_rot(f,180) makes the copy turn it (mdj_fb_unit_rot: by unit type, with
 * MDJ_KEYMAP.txt's ROTATE= over it). mem is always the upright frame, so a screenshot reads it. The copy's cost is counted
 * (flips, mean and max microseconds) for the player's log.
 * The copy writes only what changed (the test player's part C: the whole frame took 5.6-8.4 ms a flip on the first unit, FINDINGS
 * Addendum 61 §2): the open allocates a second frame of RAM with the first, the frame last presented (last, upright), and the flip
 * compares the frame drawn with it 16 bytes (8 pixels) at a time, writes to fb0 only the spans that differ, turned as the frame
 * is, and copies them into last; a frame that differs nowhere writes nothing to fb0. The whole frame is copied at the first flip,
 * after a change of the way round, and at every flip when there is no RAM for last or a row is not whole spans (not the MDJ's
 * 480x272 RGB565); every MDJ_FB_REFRESH-th flip writes every span (whatever else might draw on fb0 lasts that long at most). The
 * rows and spans written are counted for the log, and so are the flips that wrote nothing and those that wrote the whole frame, with
 * the µs of each kind (the compare alone, the whole frame on top of it).
 * TWO BUFFERS (the third test player, FINDINGS Addendum 74; Sander's decision of 2026-11-16, DECISIONS W31 and Q97): the copy still
 * takes the CPU and the memory bus every frame. The stock app draws instead into two buffers, fb0 and the panel driver's own (fb1,
 * device3 of modexample.ko, char 252:0: HARDWARE-ABI), and flips the panel between them with the driver's one ioctl. mdj_fbuf_open
 * does the same on these terms (SAFETY D8; firmware/brick_audit.py R9 pins every line that names the node, its descriptor, its
 * flip, its number, its mapping and the pan): the node opened once by its fixed path and checked to be char 252:0; its inherited
 * state normalized (one flip, at least 100 ms, then the mmap, whose resync leaves the driver's record and the panel on fb0 from
 * every state a stock app or a previous run can leave); ONE mapping, of the literal length 0x3FC00 at offset 0 — the driver maps
 * from the start of fb1 whatever length is asked, so a longer one would reach the memory after it, and about 1 GB on the SoC's
 * registers: the only brick path, through our own length. Then each frame is drawn whole straight into the hidden buffer (fb1 on
 * even frames, fb0 on odd ones; it is two frames old), turned 180 degrees as it is drawn where the panel needs it (turn), and
 * flipped: no copy, and no RAM frames (freed). No store reaches a buffer before the settle after the flip that hid it
 * (mdj_fb_backbuf: the panel latches a flip at its next refresh): MDJ_FB_SETTLE_US, or, once mdj_fbuf_open has measured the panel's
 * refresh at the start with the kernel's own wait (FBIO_WAITFORVSYNC on fb0, twelve times: test player 5, FINDINGS Addendum 76 §15;
 * Sander's decision of 2026-11-21, DECISIONS Q130) and taken by his rule of 2026-11-22 (the twelve agreeing closely and within 15-25 ms,
 * the boot stream's figure only a sanity check: DECISIONS Q136, test player 5.1, FINDINGS Addendum 77) — or, refused at the start,
 * measured again while no track plays until taken, in the first 5 minutes only (test player 6e, FINDINGS Addendum 84; DECISIONS Q202,
 * Q205: mdj_fb_refresh_retry) —, one
 * measured refresh + 2 ms, with the main loop's frame gate at 33.3 ms (about 30 frames a second, mdj_fb_due) in place of 40 ms; nothing reads
 * either buffer back (fb0 is write-combined, fb1
 * write-back cached: the loop band's tint is applied as its pixels are written, mdj_fb_tint_on); fb0 is never panned while fb1 is
 * mapped (mdj_fb_pan); every exit of the device path leaves fb0 on show (mdj_fb_hand_back). Anything that fails on the way falls
 * back to the copy above, with its pan. The flips are counted with each frame's draw time for the log.
 * Pure C, no deps; header-only so the engine can inline the hot pixel path. */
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
#include "mdj_devguard.h"                 /* --fb and --tty0 may name any node: never an MTD or memory device (G4) */

typedef struct {
  int fd; uint8_t *mem; size_t len;
  int w, h, bpp, stride;          /* stride in bytes */
  int pages;                      /* 1 or 2 (virtual yres / yres) */
  int back;                       /* index of the page we draw into */
  struct fb_var_screeninfo var; struct fb_fix_screeninfo fix;
  uint8_t *map;                   /* fb0 as mapped (len bytes); mem is where frames are drawn: map, or on one page `ram` (two buffers: the hidden one) */
  uint8_t *ram;                   /* one page: the frame of RAM drawn into and copied to map by mdj_fb_flip (0: drawn live, or two buffers) */
  uint8_t *last;                  /* one page: the frame last presented, as drawn (in ram's allocation; 0: every flip copies the whole frame) */
  int rot;                        /* 180: the frame is turned 180 degrees on its way to the panel (mdj_fb_set_rot) */
  int last_ok, since;             /* last holds what fb0 shows (0: the next flip copies the whole frame); flips since the last whole copy */
  uint32_t flips, copy_max_us, iv_max_us; uint64_t copy_sum_us;   /* the copies (or the two-page turn; two buffers: each frame drawn and flipped, from
                                                                   * its buffer handed out to the flip): how many, their worst and total µs;
                                                                   * iv_max_us the worst since the caller last reset it (its periodic log) */
  uint32_t idle, whole; uint64_t rows, spans;   /* one page: the flips that wrote nothing, those that copied the whole frame; rows and
                                                 * 16-byte spans written to fb0 (a whole copy: every one) */
  uint64_t idle_us, whole_us;                   /* their µs: the compare alone, and the whole frame (what the unit pays for each part) */
  /* two buffers (Addendum 74; every line naming fbuf_fd is pinned by brick_audit.py R9) */
  int fbuf_fd;                    /* the panel driver's node, open exactly while fb1 is mapped (-1: not open) */
  uint8_t *fb1;                   /* the driver's buffer, mapped 0x3FC00 B by the one pinned line (0: one buffer, the copy) */
  int odd;                        /* the hidden buffer, the one mem points at: fb1 when 0, fb0 (map) when 1 — so fb1 is on show when 1 */
  int turn;                       /* frames drawn turned 180 degrees (two buffers with rot 180; the copy turns them itself) */
  int pend;                       /* a flip (or the normalizing mmap) hid mem's buffer at flip_us: no store into it before the settle after (mdj_fb_settle_us) */
  int64_t flip_us, draw_us;       /* that flip; when this frame's drawing began (its buffer handed out) */
  uint32_t flip_fail;             /* flips the driver refused (the frame stays hidden and the next is drawn over it) */
  /* the panel's refresh, measured at the start (mdj_fbuf_open; DECISIONS Q130, taken by Q136's rule) or on a retry (mdj_fb_refresh_retry;
   * DECISIONS Q202, Q205). 0 in settle_us or gate_us: MDJ_FB_SETTLE_US, MDJ_FB_GATE_US */
  int32_t settle_us;              /* no store into a buffer before this long after the flip that hid it: 40 ms, or one measured refresh + 2 ms */
  int32_t gate_us;                /* the main loop's frame gate (mdj_fb_due): 40 ms, or 33.3 ms with the refresh measured */
  int32_t vs_us, vs_lo_us, vs_hi_us, vs_first_us;   /* the measurement: the refresh (the median of 10), the fastest and the slowest of them, the first wait */
  int vs_calls, vs_r, vs_err, vs_why;               /* the waits made; the last answer and its errno; why not taken (0: taken; 1 a wait answered
                                                     * otherwise, 2 not all ten refreshes within 15-25 ms, 3 the ten more than 2 ms apart) */
  /* the measurement made again (test player 6e; Sander's decision of 2026-12-01, DECISIONS Q202, which changes Q130's "measure once"):
   * mdj_fb_refresh_retry. The vs_ fields above then tell of the last measurement judged: the start's, or retry vs_retry's */
  int vs_retry, vs_np;                              /* the retries judged so far; the current retry's passes kept so far (its refreshes, 0-9) */
  int32_t vs_f0;                                    /* the current retry's first wait (its first pass's) */
  int64_t vs_t0_us, vs_at_us, vs_next_us;           /* the start's measurement made (the reference of Q205's 5 minutes); the last judged; no pass
                                                     * before vs_next_us (0: no retry: taken, a wait answered otherwise, the retries over, or no
                                                     * measurement) */
  int64_t vs_d[10];                                 /* the current retry's refreshes, one a pass */
  int vs_pend, vs_over;                             /* the last pass's refresh (vs_d[vs_np]) not kept yet: the next look keeps it if nothing played
                                                     * since the look before it; the retries over, the first 5 minutes past (DECISIONS Q205) */
  uint32_t vs_seq;                                  /* the transport keys pressed by the last look (the player's ev_seq) */
  int tx0, ty0, tx1, ty1, ta; uint8_t tr, tg, tb;   /* the tint window (mdj_fb_tint_on): what is drawn inside it is blended with (tr,tg,tb)
                                                     * at ta/256 as it is written; ta 0: no window */
} mdj_fb_t;

static inline uint16_t mdj_rgb565(uint8_t r,uint8_t g,uint8_t b){ return (uint16_t)(((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3)); }
__attribute__((noinline,unused)) static int64_t mdj_fb_now_us(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
/* sleeps until the monotonic clock reaches `until` (a signal that cuts a sleep short does not shorten the wait) */
static inline void mdj_fb_wait(int64_t until){ for(int64_t n;(n=mdj_fb_now_us())<until;) usleep((useconds_t)(until-n)); }
/* Two buffers: the panel latches a flip at its next refresh, so the buffer a flip hides is still scanned until then. How long a
 * refresh takes: the first unit's clock registers run the pixel clock from the 24 MHz crystal (its v2 report: CLKSEQ's BYPASS_PIX
 * set), and Gemini's LCD bootlet in the boot stream divides it by 3 and sets a frame of 531 x 288 clocks, which the kernel never
 * changes (it never applies its panel entry's 200 ns pixel clock, FINDINGS Addendum 19): 152,928 clocks at 8 MHz, 19.1 ms, 52.3 Hz
 * (test player 5's reading of the boot stream and the kernel, FINDINGS Addendum 76 §15; computed; the tree's earlier 31-32 ms took
 * the 200 ns as applied). Measured on the first unit with the kernel's own wait (test player 5's session of 2026-11-22, FINDINGS
 * Addendum 77 §1): 18.68 ms, 53.5 Hz, 2.3 % under the computed figure. MDJ_FB_SETTLE_US, 40 ms, covers a refresh at any of these
 * figures with a margin: it is the wait after each flip unless mdj_fbuf_open measured the refresh at the start (Sander's decision of
 * 2026-11-21, DECISIONS Q130) and took it (his rule of 2026-11-22, Q136: mdj_fb_refresh_set), which then waits one measured refresh +
 * 2 ms (settle_us, 20.7 ms at the first unit's 18.68 ms) and lets the main loop draw every 33.3 ms. */
#define MDJ_FB_SETTLE_US 40000
#define MDJ_FBUF_LATCH_US 100000          /* mdj_fbuf_open: from its normalizing flip to the mmap, at least three refreshes */
#define MDJ_FB_GATE_US 40000              /* the main loop: a frame at most every 40 ms (25 a second), and with the refresh measured */
#define MDJ_FB_GATE_SYNC_US 33333         /* every 33.3 ms (30 a second; DECISIONS Q130) */
#define MDJ_FB_VS_MIN_US 15000            /* a refresh plausible for this panel: 15-25 ms (Sander's range, DECISIONS Q136) */
#define MDJ_FB_VS_MAX_US 25000
#define MDJ_FB_VS_MARGIN_US 2000          /* the settle's margin over the refresh measured, and so how closely the ten refreshes must agree */
#define MDJ_FB_VS_CALC_US 19116           /* the boot stream's refresh, computed: 531 x 288 = 152,928 pixel clocks at 24 MHz/3 (a sanity check only) */
#define MDJ_FB_VS_RETRY_US 5000000        /* a measurement refused: measured again 5 s later, while no track plays (DECISIONS Q202; mdj_fb_refresh_retry) */
#define MDJ_FB_VS_QUIET_US 1000000        /* ... and none has played for 1 s */
#define MDJ_FB_VS_UNTIL_US 300000000      /* ... in the first 5 minutes only: no pass begins later than 300 s after the start's measurement (DECISIONS Q205) */
#define MDJ_FB_VS_ONCE_US 1000            /* a retry's pass: a first wait over within 1 ms ended at once, on the VSYNC status latched before it */
#define MDJ_FB_VS_LOGGED 3                /* the first 3 retries refused are logged whole, the rest counted in the minute's line */
#define MDJ_FB_LINE_FULL 640              /* the player's buffers for a retry's line (app_fb_retry) and the minute's (app_fb_log): refresh_retry_test [7]
                                           * checks each line fits at its widest, verify.sh's source leg that the player's buffers are these */
#define MDJ_FB_LINE_BRIEF 256
/* where the frame is drawn: the page drawn into (two pages), the frame of RAM (one page), or the hidden buffer (two buffers).
 * Every store of a frame comes through here, so this is where the two buffers' guarantee is kept: after a flip (pend), the first
 * store waits until the settle after it (mdj_fb_settle_us: MDJ_FB_SETTLE_US, or one measured refresh + 2 ms) — at least one refresh
 * of the panel, which then scans the other buffer. The main loop asks mdj_fb_ready first (in mdj_fb_due) and never waits here; the
 * rare drawers (the diagnostics' screens, the hand-over's last frame) may. */
static inline int64_t mdj_fb_settle_us(const mdj_fb_t*f){ return f->settle_us>0?f->settle_us:MDJ_FB_SETTLE_US; }
__attribute__((noinline,unused)) static void mdj_fb_settle(mdj_fb_t*f){ mdj_fb_wait(f->flip_us+mdj_fb_settle_us(f)); f->pend=0; f->draw_us=mdj_fb_now_us(); }
static inline uint8_t* mdj_fb_backbuf(mdj_fb_t*f){ if(f->pend) mdj_fb_settle(f); return f->mem + (size_t)f->back*f->stride*f->h; }
static inline int mdj_fb_ready(const mdj_fb_t*f,int64_t now){ return !f->pend||now-f->flip_us>=mdj_fb_settle_us(f); }
/* the main loop's next frame (mdj_player.c): due once its gate has passed since the last frame began (gate_us: 40 ms, or 33.3 ms with the
 * refresh measured) and the hidden buffer may be drawn (mdj_fb_ready) */
static inline int mdj_fb_due(const mdj_fb_t*f,int64_t now,int64_t last){ return now-last>(f->gate_us>0?f->gate_us:MDJ_FB_GATE_US)&&mdj_fb_ready(f,now); }

/* the panel driver's flip (device3_ioctl): its number, here only, and the one call, on its own node's descriptor. The driver
 * ignores the argument and waits for nothing: NEXT_BUF and its record cur_fb_addr go to fb1 when the record was fb0, else both
 * to fb0, and the LCDIF latches NEXT_BUF at its next refresh (HARDWARE-ABI). Never on /dev/keyb, never in mdj_out_ioctl. */
#define MDJ_FBUF_FLIP 0x4004E800u
static inline int mdj_fbuf_flip(mdj_fb_t*f){ return ioctl(f->fbuf_fd,MDJ_FBUF_FLIP,0); }
/* the only FBIOPAN_DISPLAY in the code (brick_audit.py R9): none while fb1 is mapped. A pan points NEXT_BUF at fb0 behind the
 * flips' back and leaves the driver's record as it was (Addendum 58's G1), so in the two buffers fb0 is never panned. */
static inline int mdj_fb_pan(mdj_fb_t*f,struct fb_var_screeninfo*v){ return f->fb1?-1:ioctl(f->fd,FBIOPAN_DISPLAY,v); }
/* FBIO_WAITFORVSYNC: the stock kernel's wait for the panel's next refresh (Freescale's mxsfb_ioctl, the one such call in Gemini's
 * firmware, which no stock program makes: HARDWARE-ABI "/dev/fbuf"). On fb0 it enables the LCDIF's VSYNC interrupt, sleeps until the
 * next VSYNC edge or 10 ticks (0.1 s: then ETIMEDOUT, and one line in the kernel log), disables it again on every way out, and answers
 * the ticks left, 1-10, never 0; a signal ends it (EINTR). It writes nothing that outlasts the call. Its number and its one call are
 * here only (brick_audit.py R9, SAFETY D8): on fb0's descriptor, only while fb1 is mapped (fb0 then checked to be the kernel's, char
 * 29:0), with a pointer to 0 (the driver reads the word and ignores it); and only from mdj_fbuf_open's measurement, at the start, and
 * since test player 6e (DECISIONS Q202) a retry's passes in the first 5 minutes (Q205; mdj_fb_refresh_pass), each on its one pinned line */
_Static_assert(FBIO_WAITFORVSYNC==0x40044620u,"the number the stock kernel's mxsfb_ioctl compares");
static inline int mdj_fb_vsync(mdj_fb_t*f){ uint32_t z=0; return f->fb1?ioctl(f->fd,FBIO_WAITFORVSYNC,&z):-1; }
/* the measurement judged (mdj_fbuf_open's; display_safety_test [10] feeds it times too) by Sander's rule of 2026-11-22 (DECISIONS
 * Q136, "Trust a clean measurement": the measured refresh is used whenever the 12 measurements agree closely with each other and lie
 * in a plausible range for this panel, 15-25 ms; the calculation only as a sanity check; test player 5.1, FINDINGS Addendum 77). t[0]
 * is read before the first wait and t[1..n] after each of the n waits that answered 1-10, r the last answer (err its errno when -1).
 * Taken only when all 12 waits answered and the 10 refreshes between t[2] .. t[12] (the first wait may end at once, the VSYNC status
 * never having been cleared before it, so the interval it starts, t[1] .. t[2], is only part of a refresh and not counted):
 *  - agree closely: the slowest at most 2 ms (MDJ_FB_VS_MARGIN_US) over the fastest. Why 2 ms, from what spreads a measurement: each
 *    of the ten is one refresh plus the difference of two wake-ups (from a VSYNC edge to the clock read after its wait returned), and
 *    at the start, before the audio thread, the player is alone on the CPU: tens of µs (the host's shim, a real-time grid on a busy
 *    host: 50 µs, FINDINGS Addendum 76 §17); 2 ms admits a wake-up 1 ms late against its neighbours. A wrong measurement spreads far
 *    more: an edge missed puts in two refreshes as one, an early return (a status latched while a wake-up came more than a refresh
 *    late) splits one, a clock that counts in ticks steps by 10 ms; each puts one of the ten at least 7.5 ms (half the shortest
 *    plausible refresh) from the others. And 2 ms is the settle's own margin: with the ten within it, their median + 2 ms is never
 *    shorter than any refresh measured, and the median is within 0.8 ms (0.4 x the spread) of their mean, the true refresh to a tenth
 *    of how much later the 2nd wait woke than the 12th;
 *  - lie in 15-25 ms (MDJ_FB_VS_MIN_US .. MAX_US): every one of the ten, so their median too.
 * Taken: a buffer is drawn again one refresh (the median of the ten) + 2 ms after the flip that hid it, and the main loop's gate is
 * 33.3 ms; else both stay 40 ms, as before. The boot stream's figure (MDJ_FB_VS_CALC_US) decides nothing: the log shows how far the
 * median is from it (mdj_fb_refresh_text). Why the refresh + 2 ms is enough whatever point of the frame the LCDIF latches NEXT_BUF
 * at: it latches it once a frame at a fixed point and scans a frame only between two latches, and the flip wrote it before flip_us;
 * the next latch comes within a refresh after, so from flip_us + a refresh on nothing reads the buffer the flip hid (the 2 ms: the
 * measurement's spread, the clocks' reads; a sleep ends late, never early). The times are kept to 0-999,999,999 µs (the log's).
 * mdj_fb_refresh_judge is the rule on the ten (sorted in place), the start's and, since test player 6e, every retry's (DECISIONS Q202) */
static inline int32_t mdj_fb_vs_us(int64_t v){ return v<0?0:v>999999999?999999999:(int32_t)v; }
__attribute__((noinline,unused)) static void mdj_fb_refresh_judge(mdj_fb_t*f,int64_t*d){
  for(int i=1;i<10;i++) for(int j=i;j>0&&d[j-1]>d[j];j--){ int64_t x=d[j]; d[j]=d[j-1]; d[j-1]=x; }
  f->vs_lo_us=mdj_fb_vs_us(d[0]); f->vs_hi_us=mdj_fb_vs_us(d[9]); f->vs_us=mdj_fb_vs_us((d[4]+d[5])/2);   /* the median of the ten */
  f->vs_why=d[9]-d[0]>MDJ_FB_VS_MARGIN_US?3:d[0]<MDJ_FB_VS_MIN_US||d[9]>MDJ_FB_VS_MAX_US?2:0;   /* not close: more than 2 ms apart; not all within 15-25 ms */
  if(!f->vs_why){ f->settle_us=f->vs_us+MDJ_FB_VS_MARGIN_US; f->gate_us=MDJ_FB_GATE_SYNC_US; } }
__attribute__((noinline,unused)) static void mdj_fb_refresh_set(mdj_fb_t*f,const int64_t*t,int n,int r,int err){
  f->settle_us=MDJ_FB_SETTLE_US; f->gate_us=MDJ_FB_GATE_US; f->vs_calls=n<12?n+1:12; f->vs_r=r; f->vs_err=err; f->vs_why=1;
  f->vs_first_us=n>=1?mdj_fb_vs_us(t[1]-t[0]):0; f->vs_us=f->vs_lo_us=f->vs_hi_us=0;
  if(n<12) return;                                                                    /* a wait answered otherwise: not measured */
  int64_t d[10]; for(int i=0;i<10;i++) d[i]=t[i+3]-t[i+2];
  mdj_fb_refresh_judge(f,d); }
/* the measurement for the log: in full (the start, app_fb_two, 512 B; a retry's after "retry N, S s after the start: ", app_fb_retry,
 * MDJ_FB_LINE_FULL) or brief (the line once a minute and at the end, app_fb_log, MDJ_FB_LINE_BRIEF; and the line that ends the retries,
 * after "the retries ended S s after the start (DECISIONS Q205): "), which since test player 6e (DECISIONS Q202) says where the refresh
 * stands: taken at the start or on retry N, not taken yet after N retries (the last one's figures; at the start's when none), not taken
 * after N retries, none after the first 5 minutes (DECISIONS Q205), not measured at the start or on retry N. A retry's wait that failed
 * is "wait K of a pass's 2" or "3" (3 when its first ended within 1 ms), or "of a pass's 2 or 3" (its first). Times in ms to 0.01
 * (rounded), the settle to 0.1. A judged measurement (all 12 answered; a retry's ten passes) gives in full the ten refreshes' fastest and
 * slowest, their median, the first wait, and the sanity check: the boot stream's figure and how far the median is from it */
__attribute__((noinline,unused)) static void mdj_fb_refresh_text(const mdj_fb_t*f,char*b,size_t n,int brief){
  int s=(int)mdj_fb_settle_us(f), r=(f->vs_us+5)/10, lo=(f->vs_lo_us+5)/10, hi=(f->vs_hi_us+5)/10, hz=f->vs_us>0?(int)((100000000/f->vs_us+5)/10):0, sd=(s+50)/100;
  if(!f->vs_calls){ snprintf(b,n,"the refresh not measured (no wait made); drawn again %d.%d ms after each flip",sd/10,sd%10); return; }
  char w[320], at[96]="at the start"; const char*why=f->vs_why==3?": more than 2 ms apart":f->vs_why==2?": not all within 15-25 ms":"";
  long long ds=(f->vs_at_us-f->vs_t0_us+50000)/100000; if(f->vs_retry) snprintf(at,sizeof at,"on retry %d, %lld.%lld s after the start",f->vs_retry,ds/10,ds%10);
  if(f->vs_why==1){ const char*of=!f->vs_retry?"12":f->vs_calls<2?"a pass's 2 or 3":f->vs_first_us<MDJ_FB_VS_ONCE_US?"a pass's 3":"a pass's 2";
    if(f->vs_r==-1) snprintf(w,sizeof w,"FBIO_WAITFORVSYNC, wait %d of %s: %s",f->vs_calls,of,f->vs_err==ETIMEDOUT?"timed out, no VSYNC interrupt within 0.1 s":f->vs_err==EINTR?"a signal ended it":strerror(f->vs_err));
    else snprintf(w,sizeof w,"FBIO_WAITFORVSYNC, wait %d of %s: it answered %d, not the wait",f->vs_calls,of,f->vs_r); }
  else if(brief) snprintf(w,sizeof w,"%s: 10 refreshes measured %d.%02d-%d.%02d ms%s",f->vs_retry?"the last":"at the start",lo/100,lo%100,hi/100,hi%100,why);
  else { int c=(int)(((int64_t)(f->vs_us-MDJ_FB_VS_CALC_US)*1000+(f->vs_us<MDJ_FB_VS_CALC_US?-MDJ_FB_VS_CALC_US/2:MDJ_FB_VS_CALC_US/2))/MDJ_FB_VS_CALC_US), a=c<0?-c:c;   /* in 0.1 % of it */
    char m[32]="", k[40]="the same to 0.1 %"; if(f->vs_why) snprintf(m,sizeof m,", their median %d.%02d ms",r/100,r%100);
    if(c) snprintf(k,sizeof k,"%d.%d %% %s",a/10,a%10,c<0?"faster":"slower");
    snprintf(w,sizeof w,"10 refreshes measured %d.%02d-%d.%02d ms%s%s; the first wait %d us; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured %s",
             lo/100,lo%100,hi/100,hi%100,m,f->vs_why?why:", at most 2 ms apart and all within 15-25 ms",(int)f->vs_first_us,k); }
  if(!f->vs_why){ if(brief) snprintf(b,n,"the refresh taken %s: %d.%02d ms, %d.%d Hz; drawn again %d.%d ms after each flip",at,r/100,r%100,hz/10,hz%10,sd/10,sd%10);
    else snprintf(b,n,"the panel refreshes every %d.%02d ms, %d.%d Hz (%s): a buffer is drawn again %d.%d ms after the flip that hid it, a frame at most every 33.3 ms",r/100,r%100,hz/10,hz%10,w,sd/10,sd%10);
    return; }
  if(brief&&f->vs_why>1) snprintf(b,n,f->vs_over?"the refresh not taken after %d retr%s, none after the first 5 minutes (%s); drawn again %d.%d ms after each flip"
                                                :"the refresh not taken yet after %d retr%s (%s); drawn again %d.%d ms after each flip",f->vs_retry,f->vs_retry==1?"y":"ies",w,sd/10,sd%10);
  else snprintf(b,n,brief?"the refresh %s %s (%s); drawn again %d.%d ms after each flip":"the refresh %s%.0s (%s): a buffer is drawn again %d.%d ms after the flip that hid it, a frame at most every 40 ms, as before",
                f->vs_why==1?"not measured":"not taken",at,w,sd/10,sd%10); }

/* one page: the frames of RAM, allocated once, here (never in the audio thread, SAFETY D5): the frame drawn (ram, which mem then points
 * at) and, in the same allocation, the frame last presented (last); without the RAM for both, the frame drawn alone (every flip copies
 * the whole frame), without that either nothing (drawn live). mdj_fb_open's, and the sim's model of fb0 (mdj_player.c, MDJ_SIM_FPS) */
static inline void mdj_fb_offscreen(mdj_fb_t*f){ size_t fl=(size_t)f->stride*(size_t)f->h;
  if(f->pages!=1||f->w<=0||f->h<=0||fl>f->len) return;
  if((f->ram=(uint8_t*)calloc(2,fl))) f->last=f->ram+fl; else f->ram=(uint8_t*)calloc(1,fl);
  if(f->ram) f->mem=f->ram; }
static inline int mdj_fb_open(mdj_fb_t*f,const char*dev){
  memset(f,0,sizeof *f);
  f->fbuf_fd=-1;
  f->fd=open(dev?dev:"/dev/fb0",O_RDWR); if(f->fd<0){perror("fb open");return -1;}
  if(mdj_fd_forbidden(f->fd,dev?dev:"/dev/fb0")){ close(f->fd); f->fd=-1; errno=EACCES; return -1; }   /* before any ioctl or mmap */
  { struct stat st; if(fstat(f->fd,&st)==0&&S_ISCHR(st.st_mode)&&major(st.st_rdev)==252){   /* the panel driver's node: its mmap maps any length asked from its
                                                                                              * buffer on, so only its own pinned line maps it (Addendum 74) */
      fprintf(stderr,"%s: the panel driver's node (char 252): refused as fb0, nothing mapped\n",dev?dev:"/dev/fb0"); close(f->fd); f->fd=-1; errno=EACCES; return -1; } }
  if(ioctl(f->fd,FBIOGET_VSCREENINFO,&f->var)<0||ioctl(f->fd,FBIOGET_FSCREENINFO,&f->fix)<0){perror("fb ioctl");return -1;}
  f->w=f->var.xres; f->h=f->var.yres; f->bpp=f->var.bits_per_pixel; f->stride=f->fix.line_length;
  f->pages=(f->var.yres_virtual>=2u*f->var.yres)?2:1;
  f->len=f->fix.smem_len?f->fix.smem_len:(size_t)f->stride*f->var.yres_virtual;
  /* MDJ quirk: panel entry says 272x480 but the scan is 480 px/line (see header) */
  if(f->bpp==16&&((f->w==272&&f->h==480)||(f->len==0x3FC00&&f->w!=480))){ f->w=480; f->h=272; f->stride=960; f->pages=(f->len>=2*0x3FC00)?2:1; }
  { const char*g=getenv("MDJ_FB_GEOM"); int W,H,S; if(g){ int n=sscanf(g,"%dx%d:%d",&W,&H,&S); if(n>=2){ f->w=W; f->h=H; f->stride=(n==3)?S:W*(f->bpp/8); } } }
  f->map=mmap(0,f->len,PROT_READ|PROT_WRITE,MAP_SHARED,f->fd,0);
  if(f->map==MAP_FAILED){perror("fb mmap");f->map=0;return -1;}
  f->mem=f->map; f->back = f->pages==2 ? 1 : 0;
  mdj_fb_offscreen(f);                                      /* one page: the frames of RAM */
  fprintf(stderr,"fb: %dx%d %dbpp stride=%d pages=%d mem=%zu (%s)%s\n",f->w,f->h,f->bpp,f->stride,f->pages,f->len,f->fix.id,
          f->pages==2?"":f->last?": drawn off screen, copied to the panel where it changed":f->ram?": drawn off screen, copied to the panel":": NO RAM for an off-screen frame: drawn live (flicker), never turned");
  return 0;                                  /* opened and mapped: the panel still shows what it showed (no pan: mdj_fb_pan0) */
}
/* INIT-5: the panel scans what HW_LCDIF_NEXT_BUF points at, and the stock app flips it between fb0 and its own buffer on
 * every pass (/dev/fbuf, 0x4004E800): killed by the takeover, it leaves it on its own about half the time, and the panel
 * shows its frozen frame for the whole session (Addendum 57). One pan to page 0 points it at fb0 (mxsfb_pan_display:
 * NEXT_BUF = fb0's address, latched at the next frame; 0 + yres <= yres_virtual holds on one page). Not fatal if refused
 * (-1). It is apart from the open because of what it leaves behind: modexample's own record of the buffer on show
 * (cur_fb_addr) goes stale, so a stock app started later in the same boot can draw one flip out of phase (tearing) until a
 * power cycle (Addendum 58 review G1, SAFETY D1). So main() pans once the stick is known not to hand the unit back at the
 * start: an MDJ_STOCK start, or a run that crashes while it reads the stick, leaves the panel as the stock app left it.
 * The pan takes the console semaphore, as the tty0 write does; the console's blank is disarmed before the stick is read
 * (mdj_console_disarm, F29), so no blank can have fired and still hold that semaphore when this pan comes.
 * Since Addendum 74 main() pans only when the two buffers are not used (mdj_fbuf_open refused them): their normalization points
 * the panel at fb0 with the driver's record agreeing, and while fb1 is mapped mdj_fb_pan refuses (-1, no ioctl). */
static inline int mdj_fb_pan0(mdj_fb_t*f){
  struct fb_var_screeninfo v=f->var; v.xoffset=0; v.yoffset=0;
  if(f->fb1) return -1;
  if(mdj_fb_pan(f,&v)<0){ perror("fb pan to page 0"); return -1; }
  return 0; }
/* the two buffers (SAFETY D8). Called once, by main() after its start hand-over check, in place of the pan, and only while the
 * player holds /dev/keyb: the stock app holds this node for its whole life (single-open: EBUSY until it has exited), and the
 * player's start already waits for that before the panel is touched. Needs fb0 to be the kernel's (char 29:0, one page of
 * 480x272 RGB565): the flips alternate the panel between it and fb1, and its memory is where the odd frames are drawn.
 *  1. the node by its fixed path, O_RDWR|O_CLOEXEC: no option or setting names another; refused unless the descriptor passes the
 *     device guard (an MTD or memory device behind the path: mdj_devguard.h) and is char 252:0, the driver's device3;
 *  2. its inherited state normalized: one flip, then at least 100 ms (three refreshes: the panel has latched it), then the mmap,
 *     which re-points NEXT_BUF and the driver's record at fb0 whenever the panel is not on fb0. Whatever the start — the stock
 *     app killed after a flip to either buffer, a previous run's pan (A58's G1: the record on fb1, the panel on fb0), a previous
 *     run of ours crashed on either buffer — the record and NEXT_BUF are fb0 after it, and the panel is within a refresh
 *     (display_safety_test [8] walks all eight states of record, NEXT_BUF and the panel);
 *  3. the one mapping: mmap(NULL, 0x3FC00, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0), the length a literal, here only;
 *  4. the panel's refresh measured at the start (test player 5; Sander's decision of 2026-11-21, DECISIONS Q130): FBIO_WAITFORVSYNC on fb0 up
 *     to 12 times back to back (mdj_fb_vsync), stopping at the first answer that is not 1-10; judged by mdj_fb_refresh_set (Sander's
 *     rule of 2026-11-22, DECISIONS Q136): taken, a buffer is drawn again one refresh + 2 ms after the flip that hid it and the main
 *     loop draws every 33.3 ms, else 40 ms each, as before. About 0.22 s at the first unit's 18.68 ms (0.1 s on a timeout), before
 *     the audio thread starts. Since test player 6e (Sander's decision of 2026-12-01, DECISIONS Q202, which changes Q130's "If the
 *     measurement fails, it keeps the 40 ms"): when all 12 answered but the rule refused the ten, the main loop measures again from
 *     MDJ_FB_VS_RETRY_US on, while no track plays, until a measurement is taken (mdj_fb_refresh_retry), in the first 5 minutes only
 *     (Sander's decision of 2026-12-03, DECISIONS Q205: no pass begins later than 300 s after this measurement); a wait that answered
 *     otherwise stays final, as before.
 * Then fb1 is the first hidden buffer (pend: no store before the settle after the mmap), the frames of RAM are freed (on the
 * main thread, before mlockall: SAFETY D4) and the descriptor stays open while mapped. Returns 0, or why not: then nothing is
 * mapped, the node is closed, and the copy goes on (the caller pans fb0 as before). A refused mapping after the flip leaves the
 * record as that flip left it, which the pan then makes A58's G1 state: the documented fallback. */
__attribute__((unused)) static const char* mdj_fbuf_open(mdj_fb_t*f){ struct stat st; const char*why=0;
  if(!f->map||f->pages!=1||f->bpp!=16||f->w!=480||f->h!=272||f->stride!=960||f->len<(size_t)960*272) return "fb0 is not one page of 480x272 RGB565";
  if(fstat(f->fd,&st)!=0||!S_ISCHR(st.st_mode)||st.st_rdev!=makedev(29,0)) return "fb0 is not the kernel's (char 29:0)";
  f->fbuf_fd=open("/dev/fbuf",O_RDWR|O_CLOEXEC);
  if(f->fbuf_fd<0) return errno==EBUSY?"its node is busy (another program holds it)":errno==ENOENT?"its node is missing":"its node does not open";
  if(mdj_fd_forbidden(f->fbuf_fd,"the panel driver's node")||fstat(f->fbuf_fd,&st)!=0||!S_ISCHR(st.st_mode)||st.st_rdev!=makedev(252,0)) why="its node is not char 252:0";
  else if(mdj_fbuf_flip(f)<0) why="the driver refused the flip";
  else { mdj_fb_wait(mdj_fb_now_us()+MDJ_FBUF_LATCH_US);
    f->fb1=mmap(NULL,0x3FC00,PROT_READ|PROT_WRITE,MAP_SHARED,f->fbuf_fd,0);
    if(f->fb1==MAP_FAILED){ f->fb1=0; why="the driver refused the mapping"; } }
  if(why){ close(f->fbuf_fd); f->fbuf_fd=-1; return why; }
  free(f->ram); f->ram=f->last=0; f->last_ok=0; f->mem=f->fb1; f->odd=0; f->turn=f->rot==180; f->flip_us=mdj_fb_now_us(); f->pend=1;
  /* 4. the panel's refresh, measured at the start, here (DECISIONS Q130; brick_audit.py R9 pins the line): up to 12 waits back to back,
   *    the time after each; the first answer that is not 1-10 (a timeout, a signal, a refusal, a 0) ends it, and no wait comes after.
   *    All 12 answered but the ten refused (DECISIONS Q202): a retry planned MDJ_FB_VS_RETRY_US from now (mdj_fb_refresh_retry); vs_t0_us,
   *    now, is the start Q205's 5 minutes count from */
  { int64_t t[13]; int n=0, r=0; t[0]=mdj_fb_now_us(); while(n<12&&(r=mdj_fb_vsync(f))>=1&&r<=10) t[++n]=mdj_fb_now_us();
    mdj_fb_refresh_set(f,t,n,r,errno); f->vs_t0_us=f->vs_at_us=mdj_fb_now_us(); f->vs_next_us=f->vs_why>1?f->vs_t0_us+MDJ_FB_VS_RETRY_US:0; }
  return 0; }
/* the measurement made again (test player 6e; Sander's decision of 2026-12-01, DECISIONS Q202: "if the start-up measurement is
 * disturbed, the player measures again a few seconds later, only while no track is playing, until one is clean, with your same strict
 * rule (Q136)"). At the unit's power-on the start's ten came out ragged twice (9.13-28.56 and 16.36-21.03 ms: more than 2 ms apart),
 * while the unit was still busy with its boot, and the screen kept its 40 ms pace for the whole run; restarted over the LAN later, the
 * same player took 18.56-18.80 ms.
 * mdj_fb_refresh_pass, one main-loop pass's share: ONE refresh, from at most three waits back to back on fb0, the first answer that is
 * not 1-10 ending it (brick_audit.py R9 pins the line, as it pins the start's). Its first wait ends at once on the VSYNC status latched
 * since the last wait ended (the stock kernel's LCDIF latches it whether or not its interrupt is enabled: the start's first wait ended
 * so on the unit, 61 and 92 us), or, when the last wait ended less than a refresh before, at the next edge. Ended at an edge (1 ms or
 * more), the second wait ends one refresh later and the pass counts that refresh (2 waits). Ended at once (under 1 ms,
 * MDJ_FB_VS_ONCE_US), the second ends at the next edge, a part of a refresh not counted, as the start's second interval is not, and the
 * third one refresh later (3 waits). So a pass waits at most two refreshes, 1 ms and a wake-up — at the first unit's 18.68 ms about
 * 38.5 ms with the unit quiet, about 47 ms with it busy (its waiter up to 10 ms late, as at power-on: refresh_retry_test [3]) — before
 * the main loop goes on with the keys, the jog's ring, the LEDs and the next frame (the audio thread, the 1 ms reader and the decoder
 * never wait for it: they run on). A first wait that ended at once but whose waiter ran 1 ms or more late is taken for one that ended at
 * an edge: the pass counts a part of a refresh, about 1 ms or more short of it, so its set is refused for the spread, or, when at least
 * one of the ten is a whole refresh, all ten lie within 2 ms under it and their median + 2 ms still covers it: a settle short of the
 * refresh practically never (ten passes all misread with like delays could make one; refresh_retry_test [3]: none in 2,000 retries), and
 * a short settle could only tear a frame, never darken or freeze the screen. Returns the refresh (µs) and the first wait's time in
 * *first, or -1 after an answer that is not 1-10 (vs_r, vs_err; vs_calls: which wait of the pass) */
__attribute__((noinline,unused)) static int64_t mdj_fb_refresh_pass(mdj_fb_t*f,int64_t*first){
  { int64_t u[4]; int k=0, q=0; u[0]=mdj_fb_now_us(); while(k<3&&(k<2||u[1]-u[0]<MDJ_FB_VS_ONCE_US)&&(q=mdj_fb_vsync(f))>=1&&q<=10) u[++k]=mdj_fb_now_us();
    *first=k?u[1]-u[0]:0;
    if(q>=1&&q<=10) return k==3?u[3]-u[2]:u[2]-u[1];                                 /* (3 waits, or 2 after a first that ended at an edge) */
    f->vs_r=q; f->vs_err=errno; f->vs_calls=k+1; return -1; } }
/* a retry judged, or its wait failed (mdj_fb_refresh_retry): its line for the log, "retry N, S s after the start: " and the start's
 * words (S from the start's measurement to vs_at_us); a failure ends "; no more retries", the last refusal logged whole "; the next
 * retries only counted, in the minute's line". Returns 1 */
__attribute__((noinline,unused)) static int mdj_fb_refresh_said(const mdj_fb_t*f,char*b,size_t n){
  long long ds=(f->vs_at_us-f->vs_t0_us+50000)/100000; int k=snprintf(b,n,"retry %d, %lld.%lld s after the start: ",f->vs_retry,ds/10,ds%10);
  if(k>0&&(size_t)k<n) mdj_fb_refresh_text(f,b+k,n-(size_t)k,0);
  size_t l=strlen(b); if(f->vs_why==1) snprintf(b+l,n-l,"; no more retries"); else if(f->vs_why&&f->vs_retry==MDJ_FB_VS_LOGGED) snprintf(b+l,n-l,"; the next retries only counted, in the minute's line");
  return 1; }
/* the retries over (Sander's decision of 2026-12-03, DECISIONS Q205): the first look after the 5 minutes, or a pass about to begin
 * after them, ends them for the run: a set begun is dropped, the 40 ms pace stays (every measurement so far refused), and one line says
 * so and how many retries were judged (the minute's brief words after "the retries ended S s after the start (DECISIONS Q205): ").
 * Returns 1 */
__attribute__((noinline,unused)) static int mdj_fb_refresh_over(mdj_fb_t*f,int64_t at,char*b,size_t n){
  f->vs_next_us=0; f->vs_np=f->vs_pend=0; f->vs_over=1;
  long long ds=(at-f->vs_t0_us+50000)/100000; int k=snprintf(b,n,"the retries ended %lld.%lld s after the start (DECISIONS Q205): ",ds/10,ds%10);
  if(k>0&&(size_t)k<n) mdj_fb_refresh_text(f,b+k,n-(size_t)k,1);
  return 1; }
/* mdj_fb_refresh_retry, the main loop's (mdj_player.c, app_fb_retry): called once a frame, right after its flip, so no flip comes
 * during a pass's waits, with what the player read under the deck lock just before: `still`, no track playing (mdj_deck_still: no deck
 * playing, scratching, coasting, ramping or in a backspin, nor searching, nor in a SLIP PAUSE; or none loaded), and `seq`, the
 * transport keys pressed so far (its ev_seq: PLAY, CUE, the hot cues, ...). Only after the start's 12 waits all answered and the rule
 * refused the ten (a spread over 2 ms, or a refresh outside 15-25 ms); a retry MDJ_FB_VS_RETRY_US after the start's measurement and
 * after each retry refused, and only once no track has played for MDJ_FB_VS_QUIET_US: then one pass a frame, ten passes judged as one
 * set by the start's rule (mdj_fb_refresh_judge, DECISIONS Q136 unchanged).
 * A look that finds a track playing, or a transport key pressed since the look before (seq moved: a CUE or PLAY tap begun and ended
 * between two looks, or a PLAY landing during a pass's waits — the 1 ms reader acts on these without the main loop), drops what the
 * retry collected and holds the next pass MDJ_FB_VS_QUIET_US. So a pass's refresh is kept only by the next look, once nothing played
 * from the look before the pass to that one (vs_pend until then), and a tenth pass completes a set only then (the independent check's
 * low 5): the set judged at the frame after its tenth pass.
 * Only in the first 5 minutes (Sander's decision of 2026-12-03, DECISIONS Q205: "Retries only in the first 5 minutes after the player
 * starts; after that the screen keeps the pace it has (a restart over the network still helps). Keeps the wait away from later in a
 * set."): no pass begins later than MDJ_FB_VS_UNTIL_US after the start's own measurement (vs_t0_us, the reference: its end, as the
 * player takes the screen, before its audio thread starts), by the loop's time and by the clock read just before the pass, and since
 * test player 6f no set is judged later than that either (the look's time, and the clock read before the judgement): a set whose
 * last pass began before the limit is dropped, so the pace never switches after it; then mdj_fb_refresh_over.
 * Taken: drawn again the median + 2 ms after each flip and a frame every 33.3 ms from the next frame on, exactly as when taken at the
 * start (the settle the flip already made waits for is the panel's, whenever it was measured), and no retry after. A wait that
 * answered otherwise (a timeout, a signal, an error, 0 or 11) ends the retries for the run, as at the start: the kernel's wait does
 * not work. Returns 1 with the line for the log in b — the retry taken or its wait failed, in full; refused, the first
 * MDJ_FB_VS_LOGGED in full (the minute's line counts the rest); the retries over — else 0 */
__attribute__((noinline,unused)) static int mdj_fb_refresh_retry(mdj_fb_t*f,int64_t now,int still,uint32_t seq,char*b,size_t n){
  if(!f->vs_next_us||!f->fb1) return 0;
  if(seq!=f->vs_seq){ f->vs_seq=seq; still=0; }                                    /* a transport key since the last look: as a track played */
  if(now-f->vs_t0_us>MDJ_FB_VS_UNTIL_US) return mdj_fb_refresh_over(f,now,b,n);    /* first: a set whose last pass began before the limit is dropped here, not judged after
                                                                                    * it (test player 6f, the last check of 6e's fixes, low 1: no pace switch after the 5 minutes) */
  if(!still){ f->vs_np=f->vs_pend=0; if(f->vs_next_us<now+MDJ_FB_VS_QUIET_US) f->vs_next_us=now+MDJ_FB_VS_QUIET_US; }   /* the set dropped, the last pass's refresh with it */
  else if(f->vs_pend){ f->vs_pend=0;                                               /* the last pass's refresh kept: nothing played from the look before it to this one */
    if(++f->vs_np==10){ int64_t c=mdj_fb_now_us(); if(c-f->vs_t0_us>MDJ_FB_VS_UNTIL_US) return mdj_fb_refresh_over(f,c,b,n);   /* (the clock past the limit: dropped too) */
      int64_t s[10]; memcpy(s,f->vs_d,sizeof s); f->vs_retry++; f->vs_at_us=c; f->vs_np=0; f->vs_first_us=f->vs_f0;
      mdj_fb_refresh_judge(f,s); f->vs_next_us=f->vs_why?f->vs_at_us+MDJ_FB_VS_RETRY_US:0;   /* the set judged; taken: no retry after it */
      return !f->vs_why||f->vs_retry<=MDJ_FB_VS_LOGGED?mdj_fb_refresh_said(f,b,n):0; } }
  if(!still||now<f->vs_next_us) return 0;
  int64_t p=mdj_fb_now_us(); if(p-f->vs_t0_us>MDJ_FB_VS_UNTIL_US) return mdj_fb_refresh_over(f,p,b,n);   /* (the pass would begin after them) */
  int64_t fw=0, d=mdj_fb_refresh_pass(f,&fw);
  if(d>=0){ if(!f->vs_np) f->vs_f0=mdj_fb_vs_us(fw); f->vs_d[f->vs_np]=d; f->vs_pend=1; return 0; }   /* kept, or not, by the next look */
  f->vs_retry++; f->vs_at_us=mdj_fb_now_us(); f->vs_next_us=0; f->vs_np=0; f->vs_why=1; f->vs_first_us=mdj_fb_vs_us(fw); f->vs_us=f->vs_lo_us=f->vs_hi_us=0;
  return mdj_fb_refresh_said(f,b,n); }
/* the hand-back (every exit of the device path goes through app_shutdown: the clean stop on SIGTERM or SIGINT, the hand-overs
 * 42 — SHIFT+EJECT, MDJ_STOCK found later — and 43, the main loop's end): fb0 left on show with the driver's record agreeing,
 * which is what a stock app started next assumes after its own mmap, when it draws into the driver's buffer first. If the last
 * flip showed fb1, the frame on show is copied into fb0 (once the settle has passed) and flipped once more. fb1 is read here once
 * and never written again, so no line of it can be left dirty in the cache. Then the mapping and the node are let go. A crash or
 * a kill skips this, and the state it leaves is repaired by the next mmap of the node: the stock app's (the panel not on fb0 ->
 * both re-pointed at fb0) or our own next start's normalization. */
static inline void mdj_fb_hand_back(mdj_fb_t*f){
  if(!f->fb1) return;
  if(f->odd){ mdj_fb_wait(f->flip_us+mdj_fb_settle_us(f)); memcpy(f->map,f->fb1,(size_t)f->stride*(size_t)f->h);
    if(mdj_fbuf_flip(f)==0) f->odd=0; else f->flip_fail++; }
  munmap(f->fb1,0x3FC00); close(f->fbuf_fd); f->fb1=0; f->fbuf_fd=-1; f->mem=f->map; f->pend=0; f->turn=0;
}
/* the console's 600 s blank timer, armed at boot and disarmed only by the stock app's "init lcd" — which a takeover may kill
 * before it runs. A blank on this kernel oopses the panel driver (release_panel: clk_put(NULL)) and the LCD stays dark
 * until a power-cycle (INIT-6, Addendum 57; SAFETY D1). Disarmed as the stock app does it, its own bytes in its order:
 * ESC[?25l (fbcon's cursor off) then ESC[9] (blank interval 0: the timer deleted, never re-armed) to tty0. They are written
 * only to a terminal (isatty: a VT or a pty answers it; /dev/null, an MTD or a memory device does not, Addendum 58 review
 * G4: a character device was enough before), never to an MTD or memory device (mdj_devguard.h, judged first, so not even
 * isatty's ioctl reaches one), and tty0 is never created. O_NONBLOCK keeps the write from waiting on the tty, but the write
 * still takes the console semaphore, as the pan does. If a blank had already fired, its oops would have left that
 * semaphore held, and both would block. So main() disarms before it reads the stick: a first run that is slow or crashes
 * there has still disarmed the timer, and the pan, which waits for the start hand-over check (mdj_fb_pan0, G1), comes
 * once no blank can fire (F29). 0 = written. */
static inline int mdj_console_disarm(const char*tty){
  static const char esc[]="\033[?25l\033[9]"; const char*p=tty?tty:"/dev/tty0";
  int fd=open(p,O_WRONLY|O_NOCTTY|O_NONBLOCK); if(fd<0) return -1;
  int ok=!mdj_fd_forbidden(fd,p)&&isatty(fd)&&write(fd,esc,sizeof esc-1)==(ssize_t)(sizeof esc-1);
  close(fd); return ok?0:-1; }

/* ---- drawing. Every primitive takes the frame's own coordinates (upright); with turn (two buffers on a panel that scans its
 * frames turned) pixel (x,y) lands at (w-1-x, h-1-y), so a rectangle lands as the rectangle (w-x-w', h-y-h'). Inside the tint
 * window (mdj_fb_tint_on) the colour is blended as it is written. No primitive reads the frame. ---- */
static inline uint32_t mdj_fb_c32(uint16_t c){ uint32_t r=(c>>11)&31,g=(c>>5)&63,b=c&31; return ((r<<3)<<16)|((g<<2)<<8)|(b<<3); }
/* the tint's blend of one RGB565 colour: (tr,tg,tb) at ta/256, per channel, as mdj_fb_tint computed it from the pixel it read */
static inline uint16_t mdj_fb_blend(const mdj_fb_t*f,uint16_t c){ int cr=(c>>11)&31,cg=(c>>5)&63,cb=c&31,a=f->ta;
  cr+=((f->tr>>3)-cr)*a>>8; cg+=((f->tg>>2)-cg)*a>>8; cb+=((f->tb>>3)-cb)*a>>8; return (uint16_t)((cr<<11)|(cg<<5)|cb); }
static inline void mdj_fb_pixel(mdj_fb_t*f,int x,int y,uint16_t c565){
  if((unsigned)x>=(unsigned)f->w||(unsigned)y>=(unsigned)f->h) return;
  if(f->ta&&x>=f->tx0&&x<f->tx1&&y>=f->ty0&&y<f->ty1) c565=mdj_fb_blend(f,c565);
  if(f->turn){ x=f->w-1-x; y=f->h-1-y; }
  uint8_t*row=mdj_fb_backbuf(f)+(size_t)y*f->stride;
  if(f->bpp==16){ ((uint16_t*)row)[x]=c565; }
  else if(f->bpp==32){ ((uint32_t*)row)[x]=mdj_fb_c32(c565); }
}
/* a rectangle already clipped to the frame, in one colour, where it lands (turned when turn is set; no tint window here) */
__attribute__((noinline,unused)) static void mdj_fb_fill0(mdj_fb_t*f,int x,int y,int w,int h,uint16_t c){
  if(w<=0||h<=0) return;
  if(f->turn){ x=f->w-x-w; y=f->h-y-h; }
  if(f->bpp==16){ uint32_t cc=((uint32_t)c<<16)|c; uint8_t*base=mdj_fb_backbuf(f)+(size_t)y*f->stride+(size_t)x*2;
    for(int yy=0;yy<h;yy++,base+=f->stride){ uint16_t*row=(uint16_t*)base; int n=w;
      if(((uintptr_t)row&2)&&n){ *row++=c; n--; }                              /* word-align, then two pixels per store (the ARM926 has no cache write-allocate: */
      uint32_t*rw=(uint32_t*)row; int n2=n>>1;                                   /* every pixel store goes out through the write buffer, so fewer, wider stores matter) */
      while(n2>=8){ rw[0]=cc; rw[1]=cc; rw[2]=cc; rw[3]=cc; rw[4]=cc; rw[5]=cc; rw[6]=cc; rw[7]=cc; rw+=8; n2-=8; }
      while(n2-->0) *rw++=cc;
      if(n&1) *(uint16_t*)rw=c; } }
  else if(f->bpp==32){ uint32_t c32=mdj_fb_c32(c); for(int yy=y;yy<y+h;yy++){ uint32_t*row=(uint32_t*)(mdj_fb_backbuf(f)+(size_t)yy*f->stride); for(int xx=x;xx<x+w;xx++) row[xx]=c32; } }
}
__attribute__((noinline,unused)) static void mdj_fb_fill(mdj_fb_t*f,int x,int y,int w,int h,uint16_t c){
  if(x<0){w+=x;x=0;} if(y<0){h+=y;y=0;} if(x+w>f->w)w=f->w-x; if(y+h>f->h)h=f->h-y;
  if(w<=0||h<=0)return;
  if(f->ta){ int ix0=x>f->tx0?x:f->tx0, ix1=x+w<f->tx1?x+w:f->tx1, iy0=y>f->ty0?y:f->ty0, iy1=y+h<f->ty1?y+h:f->ty1;   /* the part in the tint window */
    if(ix0<ix1&&iy0<iy1){ mdj_fb_fill0(f,x,y,w,iy0-y,c); mdj_fb_fill0(f,x,iy1,w,y+h-iy1,c); mdj_fb_fill0(f,x,iy0,ix0-x,iy1-iy0,c);
      mdj_fb_fill0(f,ix1,iy0,x+w-ix1,iy1-iy0,c); mdj_fb_fill0(f,ix0,iy0,ix1-ix0,iy1-iy0,mdj_fb_blend(f,c)); return; } }
  mdj_fb_fill0(f,x,y,w,h,c);
}
/* vertical 1-pixel line, y0..y0+h-1 (the waveform strips are made of these) */
__attribute__((noinline,unused)) static void mdj_fb_vline(mdj_fb_t*f,int x,int y,int h,uint16_t c){
  if(x<0||x>=f->w) return; if(y<0){h+=y;y=0;} if(y+h>f->h)h=f->h-y; if(h<=0) return;
  if(f->bpp!=16||(f->ta&&x>=f->tx0&&x<f->tx1&&y<f->ty1&&y+h>f->ty0)){ mdj_fb_fill(f,x,y,1,h,c); return; }   /* (in the tint window: the fill splits it) */
  if(f->turn){ x=f->w-1-x; y=f->h-y-h; }
  uint8_t*p=mdj_fb_backbuf(f)+(size_t)y*f->stride+(size_t)x*2; int st=f->stride;
  while(h>=4){ *(uint16_t*)p=c; *(uint16_t*)(p+st)=c; *(uint16_t*)(p+2*st)=c; *(uint16_t*)(p+3*st)=c; p+=4*st; h-=4; }
  while(h-->0){ *(uint16_t*)p=c; p+=st; }
}
static inline void mdj_fb_clear(mdj_fb_t*f,uint16_t c){ mdj_fb_fill(f,0,0,f->w,f->h,c); }
/* the active-loop band (mdj_ui.h, mdj_wave.h): colour (r,g,b) blended at alpha a/256 into everything drawn inside the rectangle
 * from here to mdj_fb_tint_off. Set before the strip under the band is drawn and cleared after it, so every pixel of the band is
 * blended as it is written. Until Addendum 74 the band was blended afterwards by reading the frame back (mdj_fb_tint); with two
 * buffers the frame is drawn straight into the panel's memory, where a read is slow (fb0, write-combined) or would leave a line
 * dirty in the cache unless it is cleaned before the flip (fb1, write-back cached), so nothing reads it back. The pixels are the
 * read-back's exactly when everything under the band is drawn while the window is on: the strips' own background fills cover it
 * (display_safety_test [9] compares the two). */
static inline void mdj_fb_tint_on(mdj_fb_t*f,int x,int y,int w,int h,uint8_t r,uint8_t g,uint8_t b,int a){ f->tx0=x; f->ty0=y; f->tx1=x+w; f->ty1=y+h; f->tr=r; f->tg=g; f->tb=b; f->ta=a; }
static inline void mdj_fb_tint_off(mdj_fb_t*f){ f->ta=0; }
/* copy a w x h RGB565 image (row-major, stride w) to (x,y) */
static inline void mdj_fb_blit565(mdj_fb_t*f,int x,int y,int w,int h,const uint16_t*src){
  for(int yy=0;yy<h;yy++){ if((unsigned)(y+yy)>=(unsigned)f->h) continue; if(f->bpp==16&&x>=0&&x+w<=f->w&&!f->turn&&!f->ta){ memcpy((uint16_t*)(mdj_fb_backbuf(f)+(size_t)(y+yy)*f->stride)+x,src+(size_t)yy*w,(size_t)w*2); } else for(int xx=0;xx<w;xx++) mdj_fb_pixel(f,x+xx,y+yy,src[(size_t)yy*w+xx]); }
}

/* the panel's way round: the MDJ-900 (unit type 0x0d, the 36-LED ring) scans fb0 turned 180 degrees — measured on the first unit,
 * whose stock app stores its frame that way (FINDINGS Addendum 60). 0x05, the MDJ-900 with the segment LCD jog, is assumed to have
 * the same panel: not measured. The other units: upright until one shows otherwise. MDJ_KEYMAP.txt's ROTATE=0|180 overrides it. */
static inline int mdj_fb_unit_rot(int unit_type){ return unit_type==0x05||unit_type==0x0d?180:0; }
/* 180 (turned) or 0; anything else is 0. Takes effect at the next flip, which then copies the whole frame (fb0 holds the last one the
 * other way round); with two buffers at the next frame drawn, which is drawn whole anyway. A frame drawn live (one page, no RAM for
 * the off-screen frame) cannot be turned: it stays upright */
static inline void mdj_fb_set_rot(mdj_fb_t*f,int deg){ int r=deg==180?180:0; if(r!=f->rot) f->last_ok=0; f->rot=r; f->turn=f->fb1&&r; }
/* src's frame turned 180 degrees into dst (dst == src: in place): row y becomes row h-1-y, its pixels in reverse order. For RGB565
 * with stride = width x 2 that is the frame's pixels in reverse order; two pixels a word, the word's halves swapped */
__attribute__((noinline,unused)) static void mdj_fb_rot180(uint8_t*dst,const uint8_t*src,int w,int h,int stride,int bpp){
  if(dst==src){ for(int y=0;y<(h+1)/2;y++){ uint8_t*a=dst+(size_t)y*stride, *b=dst+(size_t)(h-1-y)*stride; int n=a==b?w/2:w;   /* (in place: pairs swapped) */
      if(bpp==32) for(int x=0;x<n;x++){ uint32_t t=((uint32_t*)a)[x]; ((uint32_t*)a)[x]=((uint32_t*)b)[w-1-x]; ((uint32_t*)b)[w-1-x]=t; }
      else for(int x=0;x<n;x++){ uint16_t t=((uint16_t*)a)[x]; ((uint16_t*)a)[x]=((uint16_t*)b)[w-1-x]; ((uint16_t*)b)[w-1-x]=t; } }
    return; }
  for(int y=0;y<h;y++){ const uint8_t*s=src+(size_t)y*stride; uint8_t*d=dst+(size_t)(h-1-y)*stride;
    if(bpp==32){ const uint32_t*i=(const uint32_t*)s+w; uint32_t*o=(uint32_t*)d; for(int n=w;n>0;n--) *o++=*--i; }
    else if(!(w&1)&&!(((uintptr_t)s|(uintptr_t)d)&3)){ const uint32_t*i=(const uint32_t*)(s+(size_t)w*2); uint32_t*o=(uint32_t*)d; int n=w>>1;
      for(;n>=4;n-=4,o+=4){ i-=4; uint32_t a0=i[3],a1=i[2],a2=i[1],a3=i[0];                 /* (four words a step: the stores to the panel's memory
                                                                                              * go out as bursts) */
        o[0]=a0>>16|a0<<16; o[1]=a1>>16|a1<<16; o[2]=a2>>16|a2<<16; o[3]=a3>>16|a3<<16; }
      for(;n>0;n--){ uint32_t v=*--i; *o++=v>>16|v<<16; } }
    else { const uint16_t*i=(const uint16_t*)s+w; uint16_t*o=(uint16_t*)d; for(int n=w;n>0;n--) *o++=*--i; } } }
#define MDJ_FB_REFRESH 128              /* every 128th flip (5 s at the player's 25 a second) writes the whole frame */
/* one page: the frame drawn (ram) to fb0 (map), only what changed. Row by row, 16 bytes (8 pixels, 4 words) at a time (a tight loop up
 * to the row's first difference, most rows having none): a span that differs from the frame last presented (last) is copied into last
 * and written to fb0 — turned when rot is 180: row y to row h-1-y, span k of the row's n to span n-1-k, its words in reverse order,
 * each word's halves swapped (the frame's pixels in reverse order, as mdj_fb_rot180), four words a store. Spans that do not differ are
 * not written. Every MDJ_FB_REFRESH-th flip writes every span all the same (whatever else might draw on fb0 lasts that long at most).
 * The whole frame instead (mdj_fb_rot180 or memcpy, and into last) at the first flip, after a change of rot, and when there is no last
 * or a row is not whole spans of 16-bit pixels. Counted: the rows and spans written, the flips that wrote nothing, and the whole ones */
__attribute__((noinline,unused)) static void mdj_fb_copy(mdj_fb_t*f){
  const int h=f->h, st=f->stride, n=f->w/8;                                         /* 16-byte spans a row */
  if(!f->last||!f->last_ok||f->bpp!=16||f->w%8||st%4||((uintptr_t)f->ram|(uintptr_t)f->map)%4){
    if(f->rot) mdj_fb_rot180(f->map,f->ram,f->w,h,st,f->bpp); else memcpy(f->map,f->ram,(size_t)st*(size_t)h);
    if(f->last){ memcpy(f->last,f->ram,(size_t)st*(size_t)h); f->last_ok=1; }
    f->since=0; f->whole++; f->rows+=(uint64_t)h; f->spans+=(uint64_t)h*(uint64_t)n; return; }
  int all=++f->since>=MDJ_FB_REFRESH; if(all){ f->since=0; f->whole++; }           /* the refresh: every span, last kept as it is */
  uint32_t rows=0, spans=0;
  for(int y=0;y<h;y++){ const uint32_t*s=(const uint32_t*)(f->ram+(size_t)y*st); uint32_t*l=(uint32_t*)(f->last+(size_t)y*st);
    int k=0; if(!all) for(;k<n;k++,s+=4,l+=4) if((s[0]^l[0])|(s[1]^l[1])|(s[2]^l[2])|(s[3]^l[3])) break;   /* the row's first span that
                                                                                      * differs (a tighter loop than the one below: most rows do not change) */
    if(k==n) continue;
    uint32_t*d=(uint32_t*)(f->map+(size_t)(f->rot?h-1-y:y)*st); uint32_t was=spans;
    for(;k<n;k++,s+=4,l+=4){ uint32_t a0=s[0],a1=s[1],a2=s[2],a3=s[3];
      if((a0^l[0])|(a1^l[1])|(a2^l[2])|(a3^l[3])){ l[0]=a0; l[1]=a1; l[2]=a2; l[3]=a3; }
      else if(!all) continue;                                                          /* the same 8 pixels as on the panel */
      spans++;
      if(f->rot){ uint32_t*o=d+4*(n-1-k); o[0]=a3>>16|a3<<16; o[1]=a2>>16|a2<<16; o[2]=a1>>16|a1<<16; o[3]=a0>>16|a0<<16; }
      else { uint32_t*o=d+4*k; o[0]=a0; o[1]=a1; o[2]=a2; o[3]=a3; } }
    rows+=spans!=was; }
  f->rows+=rows; f->spans+=spans; f->idle+=!spans; }
/* present the frame: two buffers, flip the panel to the buffer just drawn and hand out the other (no store into it before the settle:
 * mdj_fb_backbuf), each frame's time from its buffer handed out to the flip counted, a flip with nothing drawn since the last one
 * skipped (the hidden buffer is two frames old); two pages, pan to the one drawn (turned in place first when rot is 180); one page,
 * copy the frame of RAM to fb0, what changed since the frame last presented (mdj_fb_copy; turned when rot is 180); one page without
 * it, nothing (drawn live). The copy, or the turn, is timed. */
static inline void mdj_fb_flip(mdj_fb_t*f){
  if(f->fb1){ if(f->pend) return;
    if(mdj_fbuf_flip(f)<0){ f->flip_fail++; return; }                               /* refused: the panel keeps its frame, the next one is drawn here again */
    int64_t t=mdj_fb_now_us(); uint32_t d=(uint32_t)(t-f->draw_us); f->flips++; f->copy_sum_us+=d; if(d>f->copy_max_us) f->copy_max_us=d; if(d>f->iv_max_us) f->iv_max_us=d;
    f->odd^=1; f->mem=f->odd?f->map:f->fb1; f->flip_us=t; f->pend=1; return; }
  if(f->pages==2){
    if(f->rot){ int64_t t0=mdj_fb_now_us(); uint8_t*p=mdj_fb_backbuf(f); mdj_fb_rot180(p,p,f->w,f->h,f->stride,f->bpp); t0=mdj_fb_now_us()-t0;
      f->flips++; f->copy_sum_us+=(uint64_t)t0; if(t0>f->copy_max_us) f->copy_max_us=(uint32_t)t0; if(t0>f->iv_max_us) f->iv_max_us=(uint32_t)t0; }
    f->var.yoffset = f->back ? (unsigned)f->h : 0;
    f->var.activate = FB_ACTIVATE_VBL;
    if(mdj_fb_pan(f,&f->var)<0){ /* driver may not pan: fall back to single page */
      f->pages=1; f->back=0; return; }
    f->back ^= 1;
  }
  else if(f->ram&&f->map){ int64_t t0=mdj_fb_now_us(); uint32_t i0=f->idle, w0=f->whole; mdj_fb_copy(f);
    t0=mdj_fb_now_us()-t0; f->flips++; f->copy_sum_us+=(uint64_t)t0; if(t0>f->copy_max_us) f->copy_max_us=(uint32_t)t0; if(t0>f->iv_max_us) f->iv_max_us=(uint32_t)t0;
    if(f->idle!=i0) f->idle_us+=(uint64_t)t0; if(f->whole!=w0) f->whole_us+=(uint64_t)t0; }
}
static inline void mdj_fb_close(mdj_fb_t*f){ mdj_fb_hand_back(f); if(f->map)munmap(f->map,f->len); free(f->ram); f->ram=0; f->last=0; f->map=0; f->mem=0; if(f->fd>=0)close(f->fd); }


/* --- tiny 5x7 font for status text (digits, A-Z, a few symbols) --- */
static const uint8_t mdj_font5x7[][5]={
 {0x00,0x00,0x00,0x00,0x00},/*   */{0x3E,0x51,0x49,0x45,0x3E},/* 0 */{0x00,0x42,0x7F,0x40,0x00},/* 1 */
 {0x42,0x61,0x51,0x49,0x46},/* 2 */{0x21,0x41,0x45,0x4B,0x31},/* 3 */{0x18,0x14,0x12,0x7F,0x10},/* 4 */
 {0x27,0x45,0x45,0x45,0x39},/* 5 */{0x3C,0x4A,0x49,0x49,0x30},/* 6 */{0x01,0x71,0x09,0x05,0x03},/* 7 */
 {0x36,0x49,0x49,0x49,0x36},/* 8 */{0x06,0x49,0x49,0x29,0x1E},/* 9 */{0x00,0x36,0x36,0x00,0x00},/* : */
 {0x00,0x60,0x60,0x00,0x00},/* . */{0x08,0x08,0x08,0x08,0x08},/* - */{0x08,0x08,0x3E,0x08,0x08},/* + */
 {0x7E,0x11,0x11,0x11,0x7E},/* A */{0x7F,0x49,0x49,0x49,0x36},/* B */{0x3E,0x41,0x41,0x41,0x22},/* C */
 {0x7F,0x41,0x41,0x22,0x1C},/* D */{0x7F,0x49,0x49,0x49,0x41},/* E */{0x7F,0x09,0x09,0x09,0x01},/* F */
 {0x3E,0x41,0x49,0x49,0x7A},/* G */{0x7F,0x08,0x08,0x08,0x7F},/* H */{0x00,0x41,0x7F,0x41,0x00},/* I */
 {0x20,0x40,0x41,0x3F,0x01},/* J */{0x7F,0x08,0x14,0x22,0x41},/* K */{0x7F,0x40,0x40,0x40,0x40},/* L */
 {0x7F,0x02,0x0C,0x02,0x7F},/* M */{0x7F,0x04,0x08,0x10,0x7F},/* N */{0x3E,0x41,0x41,0x41,0x3E},/* O */
 {0x7F,0x09,0x09,0x09,0x06},/* P */{0x3E,0x41,0x51,0x21,0x5E},/* Q */{0x7F,0x09,0x19,0x29,0x46},/* R */
 {0x46,0x49,0x49,0x49,0x31},/* S */{0x01,0x01,0x7F,0x01,0x01},/* T */{0x3F,0x40,0x40,0x40,0x3F},/* U */
 {0x1F,0x20,0x40,0x20,0x1F},/* V */{0x3F,0x40,0x38,0x40,0x3F},/* W */{0x63,0x14,0x08,0x14,0x63},/* X */
 {0x07,0x08,0x70,0x08,0x07},/* Y */{0x61,0x51,0x49,0x45,0x43},/* Z */{0x00,0x00,0x5F,0x00,0x00},/* ! */
 {0x14,0x7F,0x14,0x7F,0x14},/* # */{0x00,0x08,0x1C,0x3E,0x00},/* > (play) */{0x7F,0x41,0x41,0x41,0x7F},/* [] (stop) */
};
static inline int mdj_font_index(char c){
  if(c==' ')return 0; if(c>='0'&&c<='9')return 1+(c-'0'); if(c==':')return 11; if(c=='.')return 12;
  if(c=='-')return 13; if(c=='+')return 14; if(c>='A'&&c<='Z')return 15+(c-'A'); if(c>='a'&&c<='z')return 15+(c-'a');
  if(c=='!')return 41; if(c=='#')return 42; if(c=='>')return 43; if(c=='[')return 44; return 0;
}
static inline void mdj_fb_text(mdj_fb_t*f,int x,int y,const char*s,uint16_t c,int scale){
  for(;*s;s++,x+=6*scale){ const uint8_t*g=mdj_font5x7[mdj_font_index(*s)];
    for(int col=0;col<5;col++) for(int row=0;row<7;row++) if(g[col]&(1<<row))
      mdj_fb_fill(f,x+col*scale,y+row*scale,scale,scale,c); }
}

/* ---- proper bitmap fonts (Spleen 6x12 / 8x16 / 16x32, full ASCII incl. lowercase + punctuation) ---- */
#include "mdj_fonts.h"
typedef struct { const uint8_t*glyphs; int w,h,bpr; } mdj_font_t;
static const mdj_font_t MDJ_F_SMALL ={ (const uint8_t*)font_6x12,  FONT_6X12_W,  FONT_6X12_H,  FONT_6X12_BPR  };
static const mdj_font_t MDJ_F_MED   ={ (const uint8_t*)font_8x16,  FONT_8X16_W,  FONT_8X16_H,  FONT_8X16_BPR  };
static const mdj_font_t MDJ_F_BIG   ={ (const uint8_t*)font_16x32, FONT_16X32_W, FONT_16X32_H, FONT_16X32_BPR };
/* UTF-8 -> glyph index. ASCII and Latin-1 have glyphs; common typographic marks from tag data
 * (curly quotes, dashes, ellipsis) fold to their ASCII look-alikes; anything else draws '?'. */
static inline int mdj_utf8_next(const char**sp){
  const unsigned char*s=(const unsigned char*)*sp; unsigned c=s[0]; int len=1; unsigned cp=c;
  if(c>=0xF0&&(s[1]&0xC0)==0x80&&(s[2]&0xC0)==0x80&&(s[3]&0xC0)==0x80){ cp=((c&7)<<18)|((s[1]&63)<<12)|((s[2]&63)<<6)|(s[3]&63); len=4; }
  else if(c>=0xE0&&(s[1]&0xC0)==0x80&&(s[2]&0xC0)==0x80){ cp=((c&15)<<12)|((s[1]&63)<<6)|(s[2]&63); len=3; }
  else if(c>=0xC0&&(s[1]&0xC0)==0x80){ cp=((c&31)<<6)|(s[1]&63); len=2; }
  *sp=(const char*)(s+len);
  if(cp>=0x20&&cp<0x7F) return (int)cp-0x20;
  if(cp>=0xA0&&cp<0x100) return FONT_LATIN1_BASE+(int)cp-0xA0;
  switch(cp){ case 0x2018: case 0x2019: case 0x201A: case 0x2032: return '\''-0x20;
              case 0x201C: case 0x201D: case 0x201E: case 0x2033: return '"'-0x20;
              case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2212: return '-'-0x20;
              case 0x2026: return '.'-0x20; case 0x00A0: return 0; default: return '?'-0x20; }
}
static inline int mdj_utf8_len(const char*s){ int n=0; while(*s){ mdj_utf8_next(&s); n++; } return n; }
/* draw text; returns x after the last glyph. maxw>0 clips (for list columns). A glyph wholly inside the frame, with no tint window
 * and 16 bpp, is stored row by row from one address (turned when turn is set: its rows from the bottom up, each right to left);
 * any other glyph pixel by pixel through mdj_fb_pixel. The same pixels either way (display_safety_test [9]) */
__attribute__((noinline,unused)) static int mdj_fb_print(mdj_fb_t*f,const mdj_font_t*F,int x,int y,const char*s,uint16_t c,int maxw){
  int x0=x;
  while(*s){
    int gi=mdj_utf8_next(&s); if(gi<0||gi>=FONT_NGLYPHS) gi='?'-0x20;
    if(maxw>0 && x+F->w>x0+maxw) break;
    const uint8_t*g=F->glyphs+gi*(F->h*F->bpr);
    if(f->bpp==16&&!f->ta&&x>=0&&y>=0&&x+F->w<=f->w&&y+F->h<=f->h){ uint8_t*base=mdj_fb_backbuf(f); int st=f->stride, d=f->turn?-1:1;
      for(int row=0;row<F->h;row++){ const uint8_t*rb=g+row*F->bpr;
        uint16_t*o=f->turn?(uint16_t*)(base+(size_t)(f->h-1-y-row)*st)+(f->w-1-x):(uint16_t*)(base+(size_t)(y+row)*st)+x;
        for(int col=0;col<F->w;col++) if(rb[col>>3]&(0x80>>(col&7))) o[col*d]=c; } }
    else for(int row=0;row<F->h;row++){ const uint8_t*rb=g+row*F->bpr;
      for(int col=0;col<F->w;col++){ if(rb[col>>3]&(0x80>>(col&7))) mdj_fb_pixel(f,x+col,y+row,c); } }
    x+=F->w;
  }
  return x;
}
static inline int mdj_fb_textw(const mdj_font_t*F,const char*s){ return mdj_utf8_len(s)*F->w; }
/* right-aligned helper */
__attribute__((noinline,unused)) static void mdj_fb_print_r(mdj_fb_t*f,const mdj_font_t*F,int xr,int y,const char*s,uint16_t c){ mdj_fb_print(f,F,xr-mdj_fb_textw(F,s),y,s,c,0); }
#endif
