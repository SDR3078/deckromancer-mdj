/* savesync_test — one of two players saves a hot cue onto a slow stick, and the other is in SYNC with it, or is its
 * MASTER. Each of them sends a status five times a second and a packet at each beat of its music, and after 3 s without
 * a status our player takes another one for gone. So nothing of that may wait for the stick (dj/app_save.h).
 *
 * The two units are those of tests/two_units.h. The one that saves makes the save's part of its pass as well (app_pass:
 * app_save_poll, app_cue_tick), and has a stick on which each fsync takes a second of its own time. A save has ten. The
 * job is a thread, as on the unit, and goes by that unit's clock: a pass lasts until it waits for a later moment, or
 * has ended. So a run repeats itself.
 *   master     the MASTER saves: its statuses and beats go out as ever, and the other one's beats lie on its own
 *   follower   the one in SYNC saves: its beats stay on the MASTER's
 *   held       no thread can be started, so the main loop writes the cue itself: what that does to the other player.
 *              (And so this test would see it)
 *
 *   savesync_test WORK_DIR [PART]      in player/ (the player's log goes to WORK_DIR/savesync.log)
 * It prints a line a check; the exit code is 1 when one fails. Built with tests/stack_paint.h it says in that log how
 * deep the job's stack has gone (the check stacks.save). FINDINGS Addendum 111 */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- the job's thread, by the clock of the unit that saves ---- */
static int no_thread; /* none can be started */
static pthread_t main_thread;
static uint32_t now_01ms; /* that unit's true time, in tenths of a millisecond: the word that the job reads */
static uint32_t wakes;    /* the moment that the job waits for; one that is over: it works */
static int over = 1;      /* it has ended */

typedef struct {
  void *(*fn)(void *);
  void *arg;
} start_t;

static void *the_thread(void *arg);
static int starts(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *name);
#ifdef MDJ_STACK_PAINT_H
#undef MDJ_THREAD_CREATE
#define A_THREAD(t, at, fn, arg, name) sp_create(t, at, fn, arg, name)
#else
#define A_THREAD(t, at, fn, arg, name) ((void)(name), pthread_create(t, at, fn, arg))
#endif
#define MDJ_THREAD_CREATE(t, attr, fn, arg, name) starts(t, attr, fn, arg, name)

/* ---- the stick: a folder; an fsync takes a second ---- */
static int slow_fsync(int fd);
static int remounted(unsigned long flags);
static int writable, fsyncs;
#define fsync(fd)            slow_fsync(fd)
#define mount(a, b, c, f, d) remounted(f)
#include "two_units.h"
#undef fsync
#undef mount

#define FSYNC_US 1000000

static void *the_thread(void *arg) {
  start_t s = *(start_t *)arg;
  free(arg);
  void *r = s.fn(s.arg);
  MDJ_STORE(over, 1);
  return r;
}

static int starts(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg, const char *name) {
  if (no_thread)
    return EAGAIN;
  start_t *s = malloc(sizeof *s);
  *s = (start_t){fn, arg};
  MDJ_STORE(wakes, now_01ms);
  MDJ_STORE(over, 0);
  return A_THREAD(t, at, the_thread, s, name);
}

static int slow_fsync(int fd) {
  (void)fd; /* (this computer's disk is not asked) */
  MDJ_STORE(fsyncs, MDJ_LOAD(fsyncs) + 1);
  if (pthread_equal(pthread_self(), main_thread)) {
    tu_spend(tu_cur, FSYNC_US); /* (the main loop waits, and only its real-time threads go on) */
    return 0;
  }
  const uint32_t till = MDJ_LOAD(now_01ms) + FSYNC_US / 100;
  MDJ_STORE(wakes, till);
  while ((int32_t)(MDJ_LOAD(now_01ms) - till) < 0)
    usleep(20);
  return 0;
}

static int remounted(unsigned long flags) {
  MDJ_STORE(writable, !(flags & MS_RDONLY));
  return 0;
}

/* ---- the unit that saves ---- */
static int saver;

static void its_pass(tu_unit_t *u) {
  app_t *a = u->a;
  if (u->id != saver)
    return;
  MDJ_STORE(now_01ms, (uint32_t)(u->t / 100));
  while (!MDJ_LOAD(over) && (int32_t)(MDJ_LOAD(wakes) - now_01ms) <= 0)
    usleep(20);
  app_save_poll(a);
  app_cue_tick(a, mdj_now_us());
}

/* what it has sent since `from`: the longest time without a status, and its beat packets */
static double from_us, last_status, longest;
static int beat_packets;

static void on_the_wire(int unit, int port, uint32_t to, const uint8_t *d, int n) {
  (void)to;
  if (unit != saver || n < 0x0b || TU[unit].t < from_us)
    return;
  beat_packets += port == 1 && d[0x0a] == MDJ_PL_BEAT;
  if (port != 2 || d[0x0a] != MDJ_PL_CDJSTAT)
    return;
  if (TU[unit].t - last_status > longest)
    longest = TU[unit].t - last_status;
  last_status = TU[unit].t;
}

static char stick[200];

static void file(char p[300], const char *ext) {
  snprintf(p, 300, "%s/PIONEER/ANLZ0000.%s", stick, ext);
}

static int copied(const char *from, const char *to) {
  char b[8192];
  FILE *i = fopen(from, "rb"), *o = i ? fopen(to, "wb") : 0;
  const size_t n = i ? fread(b, 1, sizeof b, i) : 0;
  const int ok = o && n && fwrite(b, 1, n, o) == n;
  if (i)
    fclose(i);
  if (o)
    fclose(o);
  return ok;
}

/* its stick in, with the two files of the track that plays */
static void put_the_stick_in(app_t *a) {
  char p[300];
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  mkdir(stick, 0755);
  snprintf(p, sizeof p, "%s/PIONEER", stick);
  mkdir(p, 0755);
  file(p, "DAT");
  if (!copied("tests/testdata/synth_caseD.DAT", p))
    exit(99);
  snprintf(a->trk.anlz[0].path, sizeof a->trk.anlz[0].path, "%s", p);
  file(p, "EXT");
  if (!copied("tests/testdata/synth_caseD.EXT", p))
    exit(99);
  snprintf(a->trk.anlz[1].path, sizeof a->trk.anlz[1].path, "%s", p);
  a->usb.stick_present = a->usb.stick_write = a->usb.stick_fs = 1;
  a->trk.cue_write = 1;
  a->proc.main_th = main_thread;
  a->trk.synced_cue = a->dk.deck->cue;
}

typedef struct {
  double took_ms, status_ms; /* the save; the longest time without a status of its */
  int beats, due;            /* the beat packets that it sent in these 20 s, and how many beats its music had */
  tu_fig_t other;            /* the follower's beats against the MASTER's meanwhile */
  int follows;               /* is it in SYNC still, with the same MASTER? */
} save_t;

/* a session under way for 40 s; then `who` sets a hot cue, and the next 20 s are looked at */
static save_t a_save(int who) {
  save_t s;
  memset(&s, 0, sizeof s);
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_unit_t *u = &TU[who];
  app_t *a = u->a;
  put_the_stick_in(a);
  saver = who;
  tu_after_pass = its_pass;
  tu_run(40);
  const long log = ftell(stderr);
  from_us = last_status = tu_now;
  longest = 0;
  beat_packets = 0;
  tu_on_the_wire = on_the_wire;
  pthread_mutex_lock(&a->dk.mx);
  mdj_hot_press(a->dk.deck, 0, 0);
  mdj_hot_release(a->dk.deck, 0);
  pthread_mutex_unlock(&a->dk.mx);
  MDJ_STORE(fsyncs, 0);
  double t = 40;
  while (t < 60 && !a->sv.job.running && !a->trk.cue_saves)
    tu_run(t += 0.01);
  const double began = t;
  while (t < 60 && !a->trk.cue_saves)
    tu_run(t += 0.01);
  s.took_ms = (t - began) * 1000;
  tu_run(60);
  s.status_ms = longest / 1000;
  s.beats = beat_packets;
  s.due = (int)(20 * tu_c.bpm[0] / 60);
  s.other = tu_figures(40, 60);
  s.follows = TU[1].a->net.sync.sync && !TU[1].a->net.sync.master && TU[0].a->net.sync.master;
  tu_on_the_wire = 0;
  tu_after_pass = 0;
  const int saved = log_count(log, "cues: wrote 1 entries (DAT ok, EXT ok)", "") == 1;
  if (!saved || MDJ_LOAD(writable) || MDJ_LOAD(fsyncs) != 10)
    s.took_ms = -1;
  tu_end();
  return s;
}

static void part_master(void) {
  const save_t s = a_save(0);
  CHECK(s.took_ms > 9900 && s.took_ms < 10300 && s.status_ms < 260 && s.beats >= s.due - 1 && s.beats <= s.due + 1,
        "the MASTER saves a cue for %.1f s: a status at least every %.0f ms, and %d beat packets in 20 s (%d beats)",
        s.took_ms / 1000, s.status_ms, s.beats, s.due);
  CHECK(s.follows && s.other.beats >= s.due - 1 && s.other.least_ms > -3 && s.other.most_ms < 3,
        "the other one is in SYNC with it all the time, its beats %+.1f to %+.1f ms from the MASTER's",
        s.other.least_ms, s.other.most_ms);
}

static void part_follower(void) {
  const save_t s = a_save(1);
  CHECK(s.took_ms > 9900 && s.took_ms < 10300 && s.status_ms < 260 && s.follows && s.other.beats >= s.due - 1 &&
            s.other.least_ms > -3 && s.other.most_ms < 3,
        "the one in SYNC saves a cue for %.1f s: its beats stay %+.1f to %+.1f ms from the MASTER's, and its status "
        "comes at least every %.0f ms",
        s.took_ms / 1000, s.other.least_ms, s.other.most_ms, s.status_ms);
}

static void part_held(void) {
  no_thread = 1;
  const save_t s = a_save(0);
  no_thread = 0;
  CHECK(s.status_ms > 9000 && s.beats < s.due - 15,
        "no thread can be started, and the MASTER's main loop saves the cue itself: no status for %.1f s, and %d beat "
        "packets instead of %d",
        s.status_ms / 1000, s.beats, s.due);
}

int main(int argc, char **argv) {
  static const tu_part_t PART[] = {{"master", part_master}, {"follower", part_follower}, {"held", part_held}};
  main_thread = pthread_self();
  if (argc > 1)
    snprintf(stick, sizeof stick, "%s/stick", argv[1]);
  return tu_main(argc, argv, "savesync", PART, (int)(sizeof PART / sizeof PART[0]));
}
