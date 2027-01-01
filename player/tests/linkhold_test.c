/* linkhold_test — test player 6i (FINDINGS Addendum 96 §3-§4; DECISIONS Q274): the LINK source through the other
 * player's silences and its loss, and the network while a load reads from its stick — the player's own functions
 * (src/mdj_player.c included whole, its main renamed), on loopback: the player's LINK socket, the other player played
 * by this test (its beacons on a socket of its own, a thread recording ours) and its file service (mdj_link.h's server
 * over STICK, a synthetic stick: tests/synth_stick.py with --long, its last track the long one).
 *   [1] the clock of the network step (§4, the second unit's seven losses, each after a load from the other stick): the
 *       main loop held 3.5 s while the other player's beacons wait in the socket, then the step run with the pass's
 *       clock (from before): the other player is heard now (app_ip_alive), not 3.5 s ago — before the fix its beacons
 *       were stamped with that clock and it looked silent
 *   [2] the network during a load from the other stick (§4): the file service slowed (each read of the stick 40 ms, so
 *       that the load holds the main loop more than 3 s: its frame index reads the whole MP3), the load
 *       (app_load_track, as the browser's BROWSE): the other player hears our beacons all through it (no gap over
 *       1.5 s) and we hear its (alive right after it); the network step ran inside it. As the --net sim runs (its clock
 *       the wall clock, the decoder pumped by the load itself, no decoder thread, as rdmain_test: its stop flag was a
 *       plain word ThreadSanitizer reported until release A63's second step put it on mdj_thread.h's pair)
 *   [3] stay on LINK through blips (§3), on the sim's clock: the other player silent 5 s — LINK still picked, its
 *       library kept, no LINK LOST, a load refused with a toast that does not say LINK LOST; silent 10 s with its file
 *       service up — asked, it answers: nothing changes; its service gone — asked, no answer: LINK LOST, the source
 *       still LINK, the library kept, a load refused; heard again and its service back — its library browsed again,
 *       unchanged, not fetched (STAT), at the source's top
 *   [4] the source's info (§2): its lines (the tracks, the playlists, the export's date, the own stick's space or the
 *       other player's name), drawn on the screen and nothing said in the log; since test player 6k (FINDINGS Addendum
 *       98 §4; 6i's check L4) the own stick's space read once an opening of the info (statvfs, which counts a FAT's
 *       free clusters on 2.6.31), not each frame drawn
 * Since test player 6k (FINDINGS Addendum 98 §4: 6i's independent check, CHECK_6I.md, its L1, L2, L3, L5):
 *   [2] the network step ran on the main loop's thread only (the loader thread reads through the LINK client too: its
 *       wait hook there must return at once — 6i's check's N8, which passed here and under TSan); [3] the library not
 *       fetched over the whole of [3] (its fetched0 was counted from an empty log)
 *   [5] the LINK LOST rule's thresholds, its file service down from the silence's start (a cable blip): silent 5 s and
 *       9.5 s, no request and no LINK LOST, at 10.5 s asked, no answer: LINK LOST (N1: 5 s passed [3]); with a load
 *       under way, no request until it ends (N19); answered with ERR, a refusal: no LINK LOST, and a silence's probes
 *       said once (L5: two lines every 5 s); a peer that takes the connection and never replies: no answer, LINK LOST
 *       (N3, N16)
 *   [6] the device's way (the LINK job on its thread): USB pressed while the LINK job runs, the job's library arriving
 *       after it: the source stays USB and no toast names the other stick (N4, L5); a probe's no answer arriving after
 *       the library browsed changed hands: said as no answer, not as an answer (L5)
 * Since release A63's second step (FINDINGS Addendum 99 §2.5, §2.8):
 *   [9] the LINK job through mdj_job.h, the device's way: a second request while it runs refused (its toast; one job,
 *       its library arriving once) — the LINK job's own rule, the loader's being that the newer request wins ([4] of
 *       tests/loadoff_test.c)
 * Prints its checks, then "PASSED: 0 failure(s)" and exits 0, or "FAILED: N failure(s)" and exits 1; 2 for a usage
 * error.
 * usage: linkhold_test STICK WORK_DIR   (WORK_DIR: the player's log, linkhold.log, goes there) */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "common/mdj_thread.h" /* MDJ_LOAD, MDJ_STORE (release A63 step 2: the one pair) */

/* the file service's reads of the stick slowed while lh_slow_us is set (every pread of the player's sources: the
 * server's, mdj_link.h) */
static volatile int lh_slow_us;

static ssize_t lh_pread(int fd, void *b, size_t n, off_t o) {
  int d = MDJ_LOAD(lh_slow_us);
  if (d && n >= 16384)
    usleep((useconds_t)d);
  return pread(fd, b, n, o);
}

#define pread(fd, b, n, o) lh_pread(fd, b, n, o)
/* (test player 6k) the network steps by thread (the player's MDJ_STEP_HOOK), and statvfs's calls (the info's space) */
#include <sys/statvfs.h>
/* (release A63's first step) a cover for [7]: a 16x16 baseline JPEG (two blocks of colour, made with Pillow for this
 * test; no image of anyone's) */
static const unsigned char lh_jpeg[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00,
    0x00, 0xff, 0xdb, 0x00, 0x43, 0x00, 0x0d, 0x09, 0x0a, 0x0b, 0x0a, 0x08, 0x0d, 0x0b, 0x0a, 0x0b, 0x0e, 0x0e, 0x0d,
    0x0f, 0x13, 0x20, 0x15, 0x13, 0x12, 0x12, 0x13, 0x27, 0x1c, 0x1e, 0x17, 0x20, 0x2e, 0x29, 0x31, 0x30, 0x2e, 0x29,
    0x2d, 0x2c, 0x33, 0x3a, 0x4a, 0x3e, 0x33, 0x36, 0x46, 0x37, 0x2c, 0x2d, 0x40, 0x57, 0x41, 0x46, 0x4c, 0x4e, 0x52,
    0x53, 0x52, 0x32, 0x3e, 0x5a, 0x61, 0x5a, 0x50, 0x60, 0x4a, 0x51, 0x52, 0x4f, 0xff, 0xdb, 0x00, 0x43, 0x01, 0x0e,
    0x0e, 0x0e, 0x13, 0x11, 0x13, 0x26, 0x15, 0x15, 0x26, 0x4f, 0x35, 0x2d, 0x35, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f,
    0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f,
    0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f,
    0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0x4f, 0xff, 0xc0, 0x00, 0x11, 0x08, 0x00, 0x10, 0x00, 0x10, 0x03, 0x01, 0x11, 0x00,
    0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xc4, 0x00, 0x1f, 0x00, 0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a,
    0x0b, 0xff, 0xc4, 0x00, 0xb5, 0x10, 0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05, 0x05, 0x04, 0x04, 0x00,
    0x00, 0x01, 0x7d, 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62,
    0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a,
    0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85,
    0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6,
    0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7,
    0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7,
    0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xff, 0xc4, 0x00, 0x1f, 0x01, 0x00,
    0x03, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03,
    0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0xff, 0xc4, 0x00, 0xb5, 0x11, 0x00, 0x02, 0x01, 0x02, 0x04, 0x04,
    0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31,
    0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09,
    0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a,
    0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a,
    0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75,
    0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96,
    0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7,
    0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8,
    0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9,
    0xfa, 0xff, 0xda, 0x00, 0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00, 0xe5, 0x2b, 0xeb, 0x8c,
    0x02, 0x80, 0x34, 0xab, 0xe0, 0x8f, 0xb5, 0x0a, 0x00, 0xff, 0xd9,
};
static pthread_t lh_main_th;
static volatile int lh_step_other;
static int lh_statvfs_n;

static void lh_step(void) {
  if (!pthread_equal(pthread_self(), lh_main_th))
    __atomic_fetch_add(&lh_step_other, 1, __ATOMIC_RELAXED);
}

static int lh_statvfs(const char *p, struct statvfs *v) {
  lh_statvfs_n++;
  return statvfs(p, v);
}

#define MDJ_STEP_HOOK(a) lh_step()
#define statvfs(p, v)    lh_statvfs(p, v)
#define main             mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#undef main
#undef pread
#undef statvfs
#include "check.h"
#define P_PLAYER 27461 /* the player's LINK socket (UDP) */
#define P_PEER   27462 /* the other player's (UDP) */
#define P_FILES  27463 /* its file service (TCP) */
#define LO       0x7f000001u

/* ---- the other player: its beacons (on its own, once a second while lh_auto; or one now), and ours as they
 * arrive ---- */
static int lh_sock = -1;
static volatile int lh_auto, lh_stop;
static int64_t lh_rx[4096];
static volatile int lh_nrx;
static pthread_t lh_th;

static void lh_send_one(void) {
  mdj_beacon_t b;
  memset(&b, 0, sizeof b);
  b.id = 0x7777;
  b.serving = 1;
  snprintf(b.name, sizeof b.name, "MDJ peer");
  uint8_t o[MDJ_LINK_BEACON_LEN];
  mdj_link_beacon_encode(&b, o);
  struct sockaddr_in to;
  memset(&to, 0, sizeof to);
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(LO);
  to.sin_port = htons(P_PLAYER);
  sendto(lh_sock, o, sizeof o, 0, (struct sockaddr *)&to, sizeof to);
}

static void *lh_peer(void *u) {
  (void)u;
  int64_t next = 0;
  while (!MDJ_LOAD(lh_stop)) {
    uint8_t p[256];
    for (;;) {
      ssize_t n = recv(lh_sock, p, sizeof p, MSG_DONTWAIT);
      if (n < 4)
        break;
      if (!memcmp(p, "MDJB", 4)) {
        int k = MDJ_LOAD(lh_nrx);
        if (k < 4096) {
          lh_rx[k] = mdj_now_us();
          __atomic_store_n(&lh_nrx, k + 1, __ATOMIC_RELEASE);
        }
      }
    }
    int64_t t = mdj_now_us();
    if (MDJ_LOAD(lh_auto) && t >= next) {
      lh_send_one();
      next = t + 1000000;
    }
    usleep(20000);
  }
  return 0;
}

/* the longest gap between our beacons heard by the other player from t0 to t1 (from t0 to the first, between them, from
 * the last to t1) */
static int64_t lh_gap(int64_t t0, int64_t t1) {
  int n = __atomic_load_n(&lh_nrx, __ATOMIC_ACQUIRE);
  int64_t last = t0, g = 0;
  for (int i = 0; i < n; i++) {
    if (lh_rx[i] < t0 || lh_rx[i] > t1)
      continue;
    if (lh_rx[i] - last > g)
      g = lh_rx[i] - last;
    last = lh_rx[i];
  }
  return t1 - last > g ? t1 - last : g;
}

/* the player's log: its stderr into a file, read back from an offset */
static char lh_logp[600];
static long lh_off;

static char *lh_log_from(long off) {
  static char b[1 << 17];
  fflush(stderr);
  FILE *f = fopen(lh_logp, "r");
  size_t n = 0;
  if (f) {
    fseek(f, off, SEEK_SET);
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
  }
  b[n] = 0;
  return b;
}

static char *lh_log(void) {
  return lh_log_from(lh_off);
}

static void lh_mark(void) {
  fflush(stderr);
  struct stat st;
  lh_off = stat(lh_logp, &st) == 0 ? (long)st.st_size : 0;
}

static int lh_count(const char *s, const char *w) {
  int n = 0;
  for (const char *c = s; (c = strstr(c, w)); c++)
    n++;
  return n;
}

/* an app as main sets one up (the device's way unless sim): its LINK socket on loopback, the other player at P_PEER,
 * its files at P_FILES */
static app_t *lh_app(const char *stick) {
  app_t *a = calloc(1, sizeof *a);
  a->au.run = 1;
  {
    pthread_mutexattr_t at;
    pthread_mutexattr_init(&at);
#if defined(PTHREAD_PRIO_INHERIT) || defined(__GLIBC__)
    pthread_mutexattr_setprotocol(&at, PTHREAD_PRIO_INHERIT);
#endif
    if (pthread_mutex_init(&a->dk.mx, &at) != 0)
      pthread_mutex_init(&a->dk.mx, 0);
    pthread_mutexattr_destroy(&at);
  }
  a->dk.pitch_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  mdj_rd_init(&a->inp.rd);
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->cfg.set);
  a->cfg.set.prolink = 0;
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  app_apply_settings(a);
  mdj_sync_init(&a->net.sync, 0);
  mdj_pl_init(&a->net.pl, "MDJ", a->cfg.set.player_number);
  a->net.pl_state_was = MDJ_PL_ST_OFF;
  a->simu.sp.mh = 0xff;
  a->net.bt.idx = INT64_MIN;
  a->dk.fader_q16 = 65536;
  a->ui.out.keyb_fd = -1;
  a->ui.out.vfd_fd = -1;
  mdj_fopen_hook = mdj_link_fopen_hook;
  /* (as main sets them) */
  a->proc.main_th = pthread_self();
  g_link_app = a;
  mdj_link_wait_hook = app_link_wait;
  a->nav.lib_srt = a->lnk.rlib_srt = 0xff;
  if (mdj_link_open(&a->net.link, P_PLAYER, 0, "/nonexistent", 0x6161, "MDJ test") != 0) {
    printf("the player's LINK socket: %s\n", strerror(errno));
    exit(2);
  }
  a->net.link.port.no_ifconfig = 1;
  a->net.link.tx_port = P_PEER;
  /* (its broadcasts stay on loopback) */
  a->net.link.port.bcast = LO;
  a->net.link_open = 1;
  mdj_link_client_port = P_FILES;
  return a;
}

static int lh_serve(mdj_link_t *s, const char *stick) {
  if (mdj_link_open(s, 0, P_FILES, "/nonexistent", 0x7777, "srv") != 0 || mdj_link_serve_start(s, stick) != 0)
    return -1;
  mdj_link_serve_on(s, 1);
  return 0;
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: linkhold_test STICK WORK_DIR\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  signal(SIGPIPE, SIG_IGN);
  lh_main_th = pthread_self();
  const char *stick = argv[1];
  snprintf(lh_logp, sizeof lh_logp, "%s/linkhold.log", argv[2]);
  int lfd = open(lh_logp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (lfd < 0) {
    perror(lh_logp);
    return 2;
  }
  dup2(lfd, 2);
  close(lfd);
  setvbuf(stderr, 0, _IONBF, 0);
  lh_sock = socket(AF_INET, SOCK_DGRAM, 0);
  {
    struct sockaddr_in me;
    memset(&me, 0, sizeof me);
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = htonl(LO);
    me.sin_port = htons(P_PEER);
    int one = 1;
    setsockopt(lh_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(lh_sock, (struct sockaddr *)&me, sizeof me) != 0) {
      printf("the other player's socket: %s\n", strerror(errno));
      return 2;
    }
  }
  mdj_link_t srv;
  if (lh_serve(&srv, stick) != 0) {
    printf("the file service on %d: %s\n", P_FILES, strerror(errno));
    return 2;
  }
  app_t *a = lh_app(stick);
  pthread_create(&lh_th, 0, lh_peer, 0);

  printf(
      "[1] the network step's clock: the main loop held 3.5 s while the other player's beacons wait, then the step with the pass's clock\n");
  {
    lh_send_one();
    usleep(100000);
    int64_t t0 = mdj_now_us();
    app_sync_step(a, t0);
    int heard = a->lnk.peer_ip == LO && app_ip_alive(a, LO);
    /* (a load: no pass meanwhile; the other player's beacons, once a second, wait) */
    MDJ_STORE(lh_auto, 1);
    usleep(3500000);
    app_sync_step(a, t0);
    int alive = app_ip_alive(a, LO);
    mdj_link_peer_t *p = mdj_link_peer(&a->net.link, LO, 0);
    CHECK(
        heard && alive && p && mdj_now_us() - p->seen_us < 1500000,
        "heard before the hold, and after it, read with the pass's clock (%lld ms old): heard now (last %lld ms ago), not 3.5 s ago (before the fix it looked silent: alive %d)",
        (long long)((mdj_now_us() - t0) / 1000), p ? (long long)((mdj_now_us() - p->seen_us) / 1000) : -1LL, alive);
  }

  printf("[2] the network during a load from the other stick, its reads slowed to hold the main loop more than 3 s\n");
  {
    /* (the --net sim: the job waited for in app_link_start) */
    lh_mark();
    a->simu.sim = 1;
    a->simu.sim_net = 1;
    a->simu.sim_now_us = mdj_now_us();
    app_src(a, 1);
    const mdj_track_t *t = 0;
    /* (the last track: the long one) */
    for (uint32_t i = 0; a->lnk.have_rlib && i < a->lnk.rlib.n; i++)
      if (!t || a->lnk.rlib.t[i].id > t->id)
        t = &a->lnk.rlib.t[i];
    CHECK(a->nav.browse_remote && a->lnk.have_rlib && app_have_lib(a) && t && strstr(t->path, "synth"),
          "LINK picked: the other stick's library fetched and browsed (%u tracks)", a->lnk.rlib.n);
    MDJ_STORE(lh_slow_us, 40000);
    uint32_t p0 = a->load.pumps;
    int64_t t0 = mdj_now_us();
    int lr = t ? app_load_track(a, t, 1) : -9;
    int64_t t1 = mdj_now_us();
    MDJ_STORE(lh_slow_us, 0);
    a->simu.sim_now_us = mdj_now_us();
    app_sync_step(a, a->simu.sim_now_us);
    int64_t gap = lh_gap(t0, t1);
    mdj_link_peer_t *p = mdj_link_peer(&a->net.link, LO, 0);
    char *lg = lh_log();
    CHECK(
        lr == 0 && a->trk.have_track && a->trk.track_remote && t1 - t0 > 3200000,
        "the long track loaded from the other stick in %lld ms, the main loop held all that time (more than 3.2 s: what the test needs)",
        (long long)((t1 - t0) / 1000));
    CHECK(
        gap <= 1500000,
        "the other player heard our beacons all through it: the longest gap %lld ms (before the fix: none from the load's start to its end)",
        (long long)(gap / 1000));
    CHECK(
        app_ip_alive(a, LO) && p && t1 - p->seen_us < 1500000 && a->load.pumps - p0 >= 20,
        "and we heard its: last %lld ms before the load's end; the network step ran %u times inside the load (app_link_wait)",
        p ? (long long)((t1 - p->seen_us) / 1000) : -1LL, a->load.pumps - p0);
    CHECK(
        strstr(lg, "load: ") &&
            strstr(lg, " s on the main loop from the other player's stick, the source opened in ") &&
            !strstr(lg, "LINK LOST") && !strstr(lg, "is gone"),
        "its line says how long the load held the main loop and how often the network went on; nothing was lost, no one gone");
    CHECK(
        MDJ_LOAD(lh_step_other) == 0,
        "(test player 6k) the network step ran on the main loop's thread only: the load read on the loader thread, whose LINK requests call the wait hook too (%d on another thread)",
        MDJ_LOAD(lh_step_other));
    a->trk.cue_write = 0;
    app_unload(a);
    a->simu.sim_net = 0;
  }

  printf(
      "[3] stay on LINK through blips, on the sim's clock: silent 5 s, silent 10 s answering, unanswered (LINK LOST), back\n");
  {
    MDJ_STORE(lh_auto, 0);
    usleep(100000);
    a->simu.sim = 1;
    a->simu.sim_now_us = 100000000;
    a->lnk.link_try_us = 0;
    app_sync_step(a, a->simu.sim_now_us);
    lh_send_one();
    usleep(50000);
    app_sync_step(a, a->simu.sim_now_us);
    /* ([3]'s log from here: its fetches counted at its end, 6k) */
    lh_mark();
    long off3 = lh_off;
    const mdj_track_t *t0 = a->lnk.have_rlib ? &a->lnk.rlib.t[0] : 0, *t = a->lnk.have_rlib ? &a->lnk.rlib.t[1] : 0;
    /* a track of the other stick, playing */
    int l0 = t0 ? app_load_track(a, t0, 1) : -9;
    uint32_t id0 = a->trk.cur_track_id;
    if (l0 == 0 && a->dk.deck)
      mdj_play_pause(a->dk.deck);
    a->simu.sim_now_us = 105000000;
    app_sync_step(a, a->simu.sim_now_us);
    int lr = t ? app_load_track(a, t, 1) : -9;
    char *lg = lh_log();
    CHECK(
        a->nav.browse_remote && a->lnk.have_rlib && !a->lnk.link_lost && app_have_lib(a) && lr == -1 &&
            strstr(lg, "toast: LINK: PLAYER SILENT, NOT LOADED") && !strstr(lg, "LINK LOST") && l0 == 0 &&
            a->trk.have_track && a->trk.track_remote && a->trk.cur_track_id == id0 && a->dk.deck &&
            a->dk.deck->clk.playing,
        "silent 5 s: LINK still picked, its library kept and browsable, no LINK LOST; a load refused with its own toast, the track playing from the other stick plays on (before: back to our own stick, LINK LOST)");
    lh_mark();
    a->simu.sim_now_us = 110500000;
    app_sync_step(a, a->simu.sim_now_us);
    lg = lh_log();
    CHECK(!a->lnk.link_lost && a->nav.browse_remote && app_have_lib(a) && strstr(lg, "asking it for its library") &&
              strstr(lg, "is silent but answered: its library unchanged"),
          "silent 10 s, its file service up: asked, it answers (unchanged): nothing changes");
    mdj_link_close(&srv);
    lh_mark();
    a->simu.sim_now_us = 116000000;
    app_sync_step(a, a->simu.sim_now_us);
    lr = t ? app_load_track(a, t, 1) : -9;
    lg = lh_log();
    CHECK(
        a->lnk.link_lost && a->nav.browse_remote && a->lnk.have_rlib && !app_have_lib(a) &&
            strstr(lg, "toast: LINK LOST") && strstr(lg, "does not answer: LINK LOST (the source stays LINK)") &&
            lr == -1 && strstr(lg, "toast: LINK LOST: NOT LOADED") && a->trk.have_track && a->trk.cur_track_id == id0 &&
            a->dk.deck && a->dk.deck->clk.playing,
        "its file service gone: asked, no answer: LINK LOST, the source still LINK, the library kept (not shown), a load refused; the playing track not stopped by it (its own reads decide)");
    int sv = lh_serve(&srv, stick);
    lh_mark();
    a->simu.sim_now_us = 120000000;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, a->simu.sim_now_us);
    int early = a->lnk.link_lost;
    a->simu.sim_now_us = 122000000;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, a->simu.sim_now_us);
    lg = lh_log();
    CHECK(
        sv == 0 && early && !a->lnk.link_lost && a->nav.browse_remote && app_have_lib(a) &&
            a->nav.br.mode == MDJ_BR_TOP && strstr(lg, "unchanged since our copy") &&
            lh_count(lh_log_from(off3), "bytes in ") == 0,
        "heard again, its service back: browsed again at the source's top, its library unchanged and not fetched in all of [3] (a job at most every 5 s: not at once)");
    app_src(a, 0);
    CHECK(!a->nav.browse_remote && !a->lnk.link_lost, "USB: the own stick picked");
    a->trk.cue_write = 0;
    app_unload(a);
    a->simu.sim = 0;
  }

  printf("[4] the source's info: on the screen, never in the log\n");
  {
    char pdb[700];
    snprintf(pdb, sizeof pdb, "%s/PIONEER/rekordbox/export.pdb", stick);
    struct stat st;
    int ok = mdj_lib_load(&a->nav.lib, pdb) > 0 && stat(pdb, &st) == 0;
    a->nav.have_lib = ok;
    a->nav.lib_mt = ok ? (int64_t)st.st_mtime : 0;
    a->nav.browse_remote = 0;
    app_browse_reset(a, 0);
    char l[6][40];
    int n = app_info_lines(a, l);
    struct tm tm;
    time_t tt = (time_t)a->nav.lib_mt;
    char d[24];
    gmtime_r(&tt, &tm);
    snprintf(d, sizeof d, "UPDATED     %04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    CHECK(ok && n == 5 && !strcmp(l[0], "TRACKS      12") && !strcmp(l[1], "PLAYLISTS   4") && !strcmp(l[2], d) &&
              !strncmp(l[3], "USED        ", 12) && strstr(l[3], " GB OF ") && !strncmp(l[4], "FREE        ", 12),
          "the own stick: %d lines (%s | %s | %s | %s | %s)", n, l[0], l[1], n > 2 ? l[2] : "", n > 3 ? l[3] : "",
          n > 4 ? l[4] : "");
    a->nav.browse_remote = 1;
    app_browse_reset(a, 1);
    snprintf(a->nav.br.remote_name, sizeof a->nav.br.remote_name, "MDJ peer");
    n = app_info_lines(a, l);
    CHECK(n == 4 && !strcmp(l[0], "TRACKS      12") && !strcmp(l[1], "PLAYLISTS   4") &&
              !strncmp(l[2], "UPDATED     ", 12) && !strcmp(l[3], "PLAYER      MDJ peer"),
          "the other player's: %d lines, its name last", n);
    mdj_fb_t fb;
    memset(&fb, 0, sizeof fb);
    fb.w = 480;
    fb.h = 272;
    fb.bpp = 16;
    fb.stride = 960;
    fb.pages = 1;
    fb.len = 480 * 272 * 2;
    fb.mem = calloc(fb.len, 1);
    fb.fd = -1;
    a->ui.screen = SCREEN_BROWSE;
    a->nav.br.info = 1;
    lh_mark();
    app_draw(a, &fb);
    a->nav.browse_remote = 0;
    app_browse_reset(a, 0);
    a->nav.br.info = 1;
    int sv0 = lh_statvfs_n;
    app_draw(a, &fb);
    int lit = 0;
    for (size_t i = 0; i < fb.len / 2; i++)
      lit += ((uint16_t *)fb.mem)[i] == mdj_rgb565(205, 205, 215);
    CHECK(lit > 200 && lh_log()[0] == 0, "both drawn (%d pixels of their text), nothing in the log", lit);
    for (int i = 0; i < 9; i++)
      app_draw(a, &fb);
    int sv1 = lh_statvfs_n;
    a->nav.br.info = 0;
    a->nav.br.mode = MDJ_BR_TOP;
    app_br_up(a);
    app_draw(a, &fb);
    app_draw(a, &fb);
    CHECK(
        sv1 - sv0 == 1 && lh_statvfs_n - sv1 == 1 && a->nav.br.info,
        "(test player 6k, 6i's check L4) the own stick's space read once an opening of the info: 10 frames drawn, statvfs %d time(s) (6i: every frame); opened again, once more (%d)",
        sv1 - sv0, lh_statvfs_n - sv1);
    free(fb.mem);
  }

  printf(
      "[5] (test player 6k, 6i's check L1) the LINK LOST rule's thresholds: a blip with the file service down, a load under way, an answer of ERR, a peer that never replies\n");
  {
    mdj_link_close(&srv);
    a->simu.sim = 1;
    a->nav.browse_remote = 1;
    a->lnk.link_lost = 0;
    a->lnk.link_want = 0;
    a->lnk.link_said = 0;
    a->lnk.link_try_us = 0;
    a->ui.screen = SCREEN_BROWSE;
    /* (heard at B; its file service down: a cable blip) */
    int64_t B = 200000000;
    a->simu.sim_now_us = B;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, B);
    lh_mark();
    a->simu.sim_now_us = B + 5000000;
    app_sync_step(a, a->simu.sim_now_us);
    int l5 = a->lnk.link_lost;
    a->simu.sim_now_us = B + 9500000;
    app_sync_step(a, a->simu.sim_now_us);
    int l95 = a->lnk.link_lost;
    char *lg = lh_log();
    CHECK(
        !l5 && !l95 && !strstr(lg, "asking it") && !strstr(lg, "LINK LOST") && a->nav.browse_remote && app_have_lib(a),
        "silent 5 s and 9.5 s, its file service down from the start: no request made, no LINK LOST, the library browsable");
    lh_mark();
    a->load.loading = 1;
    a->simu.sim_now_us = B + 10500000;
    app_sync_step(a, a->simu.sim_now_us);
    int during = a->lnk.link_lost || a->lnk.ljob.running || strstr(lh_log(), "asking it") != 0;
    a->load.loading = 0;
    a->simu.sim_now_us = B + 10600000;
    app_sync_step(a, a->simu.sim_now_us);
    lg = lh_log();
    CHECK(!during && a->lnk.link_lost && strstr(lg, "asking it for its library") &&
              strstr(lg, "does not answer: LINK LOST (the source stays LINK)"),
          "silent 10.5 s with a load under way: no request until it ends; then asked, no answer: LINK LOST");
    /* (heard again: its library asked for, unchanged) */
    int sv = lh_serve(&srv, stick);
    a->simu.sim_now_us = B + 20000000;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, a->simu.sim_now_us);
    int back = !a->lnk.link_lost;
    /* (it answers ERR: "no stick") */
    mdj_link_serve_on(&srv, 0);
    lh_mark();
    a->simu.sim_now_us = B + 30500000;
    app_sync_step(a, a->simu.sim_now_us);
    int e1 = a->lnk.link_lost;
    a->simu.sim_now_us = B + 35600000;
    app_sync_step(a, a->simu.sim_now_us);
    lg = lh_log();
    CHECK(
        sv == 0 && back && !e1 && !a->lnk.link_lost && lh_count(lg, "asking it for its library") == 1 &&
            lh_count(lg, "is silent but answered: LINK: NO LIBRARY ON THE OTHER PLAYER") == 1 &&
            a->lnk.link_try_us == B + 35600000,
        "heard again; then silent 10.5 s and 15.6 s, answering ERR (its stick out): a refusal is an answer, no LINK LOST; its two probes said once, the ask and its answer (6i: two lines every 5 s)");
    mdj_link_close(&srv);
    int bh = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(bh, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in me;
    memset(&me, 0, sizeof me);
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = htonl(LO);
    me.sin_port = htons(P_FILES);
    /* (a peer that takes the connection and never replies) */
    int ok = bind(bh, (struct sockaddr *)&me, sizeof me) == 0 && listen(bh, 4) == 0;
    lh_mark();
    a->simu.sim_now_us = B + 40700000;
    int64_t w0 = mdj_now_us();
    app_sync_step(a, a->simu.sim_now_us);
    int64_t w = mdj_now_us() - w0;
    lg = lh_log();
    close(bh);
    CHECK(
        ok && a->lnk.link_lost && strstr(lg, "does not answer: LINK LOST (the source stays LINK)") && w >= 900000,
        "a peer that takes the connection and never replies: no answer by the request's deadline (%lld ms): LINK LOST",
        (long long)(w / 1000));
    sv = lh_serve(&srv, stick);
    a->simu.sim_now_us = B + 50000000;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, a->simu.sim_now_us);
    a->simu.sim_now_us = B + 56000000;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, a->simu.sim_now_us);
    CHECK(sv == 0 && !a->lnk.link_lost && a->nav.browse_remote && app_have_lib(a),
          "heard again, its service back: browsed again");
    a->simu.sim = 0;
  }

  printf(
      "[6] (test player 6k, 6i's check L2, L5) the device's way, the LINK job on its thread: USB pressed while it runs; a probe's no answer after the library changed hands\n");
  {
    a->simu.sim = 0;
    a->lnk.link_try_us = 0;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, mdj_now_us());
    lh_mark();
    app_src(a, 1);
    int run = a->lnk.ljob.running;
    app_src(a, 0);
    for (int i = 0; i < 3000 && a->lnk.ljob.running; i++) {
      usleep(1000);
      app_link_poll(a);
    }
    char *lg = lh_log();
    CHECK(
        run && !a->lnk.ljob.running && !a->nav.browse_remote && a->ui.screen == SCREEN_BROWSE &&
            !strstr(lg, "toast: LINK: THE OTHER PLAYER'S STICK") && strstr(lg, "unchanged since our copy"),
        "LINK, then USB while its job runs: the job's answer taken (its library unchanged), the source stays USB, no toast naming the other stick (6i: its toast; a job never picks the source)");
    /* (its service down: a probe made now finds no answer) */
    mdj_link_close(&srv);
    a->nav.browse_remote = 1;
    a->lnk.link_lost = 0;
    a->lnk.link_said = 0;
    lh_mark();
    a->lnk.link_try_us = 0;
    app_link_start(a, a->lnk.rlib_ip, "MDJ peer", LJ_WHY_PROBE);
    int pr = a->lnk.ljob.running;
    uint32_t ip0 = a->lnk.rlib_ip;
    /* (the library browsed now another's) */
    a->lnk.rlib_ip = 0x7f000002u;
    for (int i = 0; i < 5000 && a->lnk.ljob.running; i++) {
      usleep(1000);
      app_link_poll(a);
    }
    a->lnk.rlib_ip = ip0;
    lg = lh_log();
    CHECK(
        pr && !a->lnk.ljob.running && !a->lnk.link_lost &&
            strstr(lg, "is silent and does not answer (no longer the player whose stick we browse)") &&
            !strstr(lg, "is silent but answered"),
        "a probe unanswered after the library browsed changed hands: no LINK LOST, its line says no answer (6i: \"is silent but answered: ... DOES NOT ANSWER\")");
    int sv = lh_serve(&srv, stick);
    (void)sv;
    a->nav.browse_remote = 0;
  }

  printf(
      "[7] (release A63's first step; DECISIONS Q289) the browser's covers over LINK, on the main loop: shown from a player that answers; a player that takes the connection and does not answer holds a row at most MDJ_LINK_ART_US (%d ms); none asked of a silent one\n",
      MDJ_LINK_ART_US / 1000);
  {
    a->simu.sim = 0;
    a->lnk.link_lost = 0;
    a->nav.browse_remote = 0;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, mdj_now_us());
    app_src(a, 1);
    for (int i = 0; i < 3000 && a->lnk.ljob.running; i++) {
      usleep(1000);
      app_link_poll(a);
    }
    /* (the other stick's library; its rows given covers below: the synthetic export has none) */
    mdj_lib_t *L = &a->lnk.rlib;
    int got = a->lnk.have_rlib && L->n >= 6 && a->lnk.rlib_ip == LO;
    char dir[700];
    snprintf(dir, sizeof dir, "%s/PIONEER/Artwork", stick);
    mkdir(dir, 0755);
    snprintf(dir, sizeof dir, "%s/PIONEER/Artwork/00001", stick);
    mkdir(dir, 0755);
    free(L->art);
    L->art = calloc(6, sizeof *L->art);
    L->nart_rows = L->cap_art_rows = L->art ? 6 : 0;
    int wr = L->art != 0;
    for (uint32_t i = 0; i < L->nart_rows; i++) {
      L->art[i].id = 900 + i;
      snprintf(L->art[i].path, sizeof L->art[i].path, "/PIONEER/Artwork/00001/a%u.jpg", 900 + i);
      char f[800];
      snprintf(f, sizeof f, "%s%s", stick, L->art[i].path);
      FILE *o = fopen(f, "wb");
      wr &= o && fwrite(lh_jpeg, 1, sizeof lh_jpeg, o) == sizeof lh_jpeg;
      if (o)
        fclose(o);
    }
    mdj_fb_t fb;
    memset(&fb, 0, sizeof fb);
    fb.w = 480;
    fb.h = 272;
    fb.bpp = 16;
    fb.stride = 960;
    fb.pages = 1;
    fb.len = 480 * 272 * 2;
    fb.mem = calloc(fb.len, 1);
    fb.fd = -1;
    a->ui.screen = SCREEN_BROWSE;
    app_br_enter(a, 0);
    /* (the browser's rows 0-5: a cover each) */
    for (int r = 0; r < 6; r++) {
      mdj_track_t *tr = (mdj_track_t *)mdj_browse_track(&a->nav.br, L, r);
      if (tr)
        tr->artwork_id = 900 + r;
      else
        got = 0;
    }
    a->nav.br.sel = 0;
    a->nav.br_art_id = 0;
    int64_t t0 = mdj_now_us();
    app_draw(a, &fb);
    int64_t ta = mdj_now_us() - t0;
    int shown = a->nav.br_art_ok && mdj_browse_art_tile != 0;
    CHECK(got && wr && shown && ta < MDJ_LINK_ART_US,
          "a row of the other stick, its player answering: its cover fetched and shown in %lld ms",
          (long long)(ta / 1000));
    {
      app_src(a, 0);
      app_browser_key(a, K_BROWSE_PUSH, 1, mdj_now_us());
      const mdj_track_t *t0r = mdj_browse_track(&a->nav.br, &a->nav.lib, 0);
      int bare = a->nav.have_lib && a->nav.br.mode == 0 && a->nav.br.sel == 0 && t0r && !t0r->artwork_id;
      app_draw(a, &fb);
      uint8_t *with = malloc(fb.len);
      memcpy(with, fb.mem, fb.len);
      int tile = mdj_browse_art_tile != 0;
      /* (the rows as they are without any tile; the top bar may hold a message) */
      mdj_browse_art_tile = 0;
      mdj_browse_draw(&fb, &a->nav.lib, &a->nav.br, 0, 0, 480, 272);
      int same = !memcmp(with + 16 * 960, fb.mem + 16 * 960, fb.len - 16 * 960);
      free(with);
      CHECK(
          shown && bare && !tile && same,
          "that cover on show, USB pressed and TRACK opened: its first track has no cover, and none stands beside it (release A63's fix round, its review's finding 6: the old one did)");
      app_src(a, 1);
      for (int i = 0; i < 3000 && a->lnk.ljob.running; i++) {
        usleep(1000);
        app_link_poll(a);
      }
      app_br_enter(a, 0);
    }
    mdj_link_close(&srv);
    int bh = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(bh, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in me;
    memset(&me, 0, sizeof me);
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = htonl(LO);
    me.sin_port = htons(P_FILES);
    /* (a player that takes the connection and never replies) */
    int ok = bind(bh, (struct sockaddr *)&me, sizeof me) == 0 && listen(bh, 16) == 0;
    fcntl(bh, F_SETFL, fcntl(bh, F_GETFL) | O_NONBLOCK);
    lh_send_one();
    usleep(50000);
    app_sync_step(a, mdj_now_us());
    int64_t worst = 0;
    int none = 1, alive = app_ip_alive(a, LO);
    for (int r = 1; r <= 4; r++) {
      a->nav.br.sel = r;
      t0 = mdj_now_us();
      app_draw(a, &fb);
      int64_t d = mdj_now_us() - t0;
      if (d > worst)
        worst = d;
      none &= !a->nav.br_art_ok;
    }
    int conn = 0;
    for (int fd; (fd = accept(bh, 0, 0)) >= 0;) {
      conn++;
      close(fd);
    }
    CHECK(
        ok && alive && none && conn >= 4 && MDJ_LINK_ART_US == 250000 && worst <= MDJ_LINK_ART_US + 50000,
        "its player heard but its file service taking the connection and never replying: four rows, each held the main loop at most %lld ms (the bound %d ms, the one stated; 6k: 2.0 s a row), no cover shown (%d connection(s))",
        (long long)(worst / 1000), MDJ_LINK_ART_US / 1000, conn);
    t0 = mdj_now_us();
    for (int i = 0; i < 25; i++)
      app_draw(a, &fb);
    int64_t d25 = mdj_now_us() - t0;
    usleep(20000);
    int again = 0;
    for (int fd; (fd = accept(bh, 0, 0)) >= 0;) {
      again++;
      close(fd);
    }
    CHECK(
        ok && again == 0 && d25 < 200000,
        "and that row drawn 25 times more, a second of frames: its cover not asked for again (%d connection(s), %lld ms in all; the second review of A63, its L4: at every frame the main loop would have stood still 250 ms)",
        again, (long long)(d25 / 1000));
    /* (its beacons 4 s old: silent) */
    mdj_link_peer_t *p = mdj_link_peer(&a->net.link, LO, 0);
    if (p)
      p->seen_us -= 4000000;
    int silent = !app_ip_alive(a, LO);
    worst = 0;
    none = 1;
    for (int r = 1; r <= 4; r++) {
      a->nav.br.sel = r + 1;
      t0 = mdj_now_us();
      app_draw(a, &fb);
      int64_t d = mdj_now_us() - t0;
      if (d > worst)
        worst = d;
      none &= !a->nav.br_art_ok;
    }
    usleep(50000);
    conn = 0;
    for (int fd; (fd = accept(bh, 0, 0)) >= 0;) {
      conn++;
      close(fd);
    }
    close(bh);
    CHECK(
        silent && none && conn == 0 && worst < 20000,
        "its player silent (its beacons 4 s old): no cover asked for (%d connection(s); 6k: each row asked), each row drawn in %lld ms at most",
        conn, (long long)(worst / 1000));
    int sv = lh_serve(&srv, stick);
    (void)sv;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, mdj_now_us());
    a->nav.browse_remote = 0;
    free(fb.mem);
  }

  /* CHANGED by test player 6l with the line itself (src/dj/mdj_syncsum.h; FINDINGS Addendum 100 §8): the player's own
   * way in for a beat (app_pl_beat_in) and its measurement (app_sync_measure), fed a master's beats. Until then: A63's
   * app_sync_sum and its line through the packets */
  printf(
      "[8] the sync's ten-second line, the player's own way in for a beat and its measurement fed a master's beats: how long they really are; a jump of the master's\n");
  {
    const int64_t L = 6000000000ll / 13000; /* (130.00 BPM) */
    const int64_t T0 = 1000000000;
    double length[2] = {99, 99};
    int over[2] = {0, 0}, moved = -1, jumped[2] = {-1, -1};
    for (int c = 0; c < 2; c++) {
      memset(&a->net.sync, 0, sizeof a->net.sync);
      mdj_sync_init(&a->net.sync, 0);
      a->net.sync.sync = 1;
      a->net.sum_num = 0;
      mdj_peer_t *m = &a->net.sync.peer[0];
      a->net.sync.npeer = 1;
      memset(m, 0, sizeof *m);
      m->num = 2;
      m->master = 1;
      m->mh = 0xff;
      m->playing = 1;
      m->bpm100 = 13000;
      mdj_bc_init(&m->clk);
      snprintf(m->name, sizeof m->name, "PEER");
      lh_mark();
      app_sync_measure(a, 0, app_true_us(a, T0 - 1000)); /* (the window begins) */
      for (int n = 0; n <= 20; n++) {
        int64_t late = (int64_t)((n * 7919) % 11) * 200; /* (each packet 0-2.0 ms late, fixed) */
        /* (c 1: a jump of 200 ms after the 11th) */
        int64_t at = c == 0 ? T0 + n * (L + L * 300 / 1000000) + late /* (c 0: their clock 300 ppm slow) */
                            : T0 + n * L + (n > 10 ? 200000 : 0) + late;
        app_pl_beat_in(a, 2, 13000, at);
        app_sync_measure(a, 0, app_true_us(a, at + 1000));
      }
      app_sync_measure(a, 0, app_true_us(a, T0 - 1000 + 10000000));
      const char *l = strstr(lh_log(), "its beats ");
      if (l)
        sscanf(l, "its beats %lf %% off the stated length (over %d); the clock moved %d, jumped %d", &length[c],
               &over[c], &moved, &jumped[c]);
    }
    CHECK(
        length[0] > 0.02 && length[0] < 0.04 && over[0] == 20 && !jumped[0],
        "their clock 300 ppm off ours, each packet 0-2.0 ms late: the line says their beats are %+.3f %% off the stated length (+0.030; over %d beats)",
        length[0], over[0]);
    CHECK(
        jumped[1] == 1 && over[1] == 10 && length[1] > -0.03 && length[1] < 0.03,
        "the master jumping 200 ms after its 11th packet: said (%d), and the beats' length taken from one side of it only (%+.3f %% over %d; across it: about +4 %%)",
        jumped[1], length[1], over[1]);
    memset(&a->net.sync, 0, sizeof a->net.sync);
    mdj_sync_init(&a->net.sync, 0);
    a->net.sum_num = 0;
  }

  printf(
      "[9] (release A63's second step; DECISIONS Q290) the LINK job through mdj_job.h, the device's way: a second request while it runs refused, one job\n");
  {
    a->simu.sim = 0;
    a->lnk.link_lost = 0;
    a->nav.browse_remote = 0;
    lh_send_one();
    usleep(50000);
    app_sync_step(a, mdj_now_us());
    {
      pthread_mutex_lock(&a->dk.mx);
      mdj_lib_t old = a->lnk.rlib;
      memset(&a->lnk.rlib, 0, sizeof a->lnk.rlib);
      int had = a->lnk.have_rlib;
      a->lnk.have_rlib = 0;
      pthread_mutex_unlock(&a->dk.mx);
      /* (our copy dropped: the job fetches and parses it, not "unchanged") */
      if (had)
        mdj_lib_free(&old);
    }
    /* (the fetch slowed: the job runs a while) */
    MDJ_STORE(lh_slow_us, 300000);
    lh_mark();
    int s0 = app_link_start(a, LO, "MDJ peer", LJ_WHY_USER), run = a->lnk.ljob.running;
    pthread_t th0 = a->lnk.ljob.th;
    int s1 = app_link_start(a, LO, "MDJ peer", LJ_WHY_USER),
        one = a->lnk.ljob.running && pthread_equal(th0, a->lnk.ljob.th);
    MDJ_STORE(lh_slow_us, 0);
    for (int i = 0; i < 8000 && a->lnk.ljob.running; i++) {
      usleep(1000);
      app_link_poll(a);
    }
    char *lg = lh_log();
    int toasts = lh_count(lg, "toast: LINK: LOADING LIBRARY...");
    CHECK(
        s0 == 0 && s1 == 0 && run && one && !a->lnk.ljob.running && toasts >= 2 && a->lnk.have_rlib &&
            a->lnk.rlib.n >= 6 && lh_count(lg, "link: library of ") == 1,
        "a second LINK request while the job runs: refused (its toast, %d in all), the one job's library arriving once (%u tracks)",
        toasts, a->lnk.rlib.n);
  }

  MDJ_STORE(lh_stop, 1);
  pthread_join(lh_th, 0);
  mdj_link_close(&srv);
  mdj_link_close(&a->net.link);
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->lnk.have_rlib)
    mdj_lib_free(&a->lnk.rlib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a);
  return verdict();
}
