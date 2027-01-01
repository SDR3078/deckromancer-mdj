/* decprio_test — the decoder thread's priority (src/dj/mdj_decprio.h, FINDINGS Addendum 75; when it hurries: DECISIONS
 * Q217, Q221, FINDINGS Addendum 86). On the third test player the decoder ran at nice 10 throughout, and a busy
 * ordinary thread (the beat thread that never slept) with the main loop left it 6 % of the unit's core: the window ran
 * dry and the sound stuttered. Since test player 4 it runs at nice -5 while it must hurry and at nice 10 otherwise.
 *   [1] when it hurries (mdj_dec_urgent), on windows laid out by hand: a re-centre pending, the playhead outside what
 *       is decoded, an empty window; under 1 s ahead (0.9 s, not 1.1 s; once it hurries until 1.5 s: 1.4 s, not 1.6 s);
 *       nothing behind ever (0.1 s behind with room, 6.9 s, a full window); not at the track's end, decoded or parked
 *       there
 *   [2] the switching (mdj_decprio_update, its setpriority calls recorded through MDJ_DEC_SETPRIO): nice 10 at the
 *       start, -5 at a far jump's re-centre, 10 as soon as 1.5 s are ahead, -5 again under 1 s ahead, 10 when topped
 *       up: one call a change and none between
 *   [3] with --shares, and this part alone: what those two values give on this machine's scheduler. On one CPU with
 *       busy ordinary threads (one, then four: the player's main loop, beat thread, LINK file server and library job)
 *       the decoder's share of the time that they have together, at its urgent level and at its background level. By
 * the threads' own CPU clocks: what other programs take of that CPU meanwhile is in none of them. Nice values below 0
 *       need root in the first user namespace (the unit's player has it; a build container may not), so the levels here
 *       are the player's, moved up as far as they must be: the kernel's weights go by the distance (each nice step is a
 *       factor of 1.25). The urgent level must keep at least three times what an MP3 needs at 1x (15 % of the core, the
 *       high end of Addenda 29 and 54's figures) against one busy thread and at least twice against four; the
 * background level must stay under that need against one (it yields to the screen and the input, and that is why it
 * cannot be the only level). [4] the main loop's kick (mdj_decprio_kick, every pass; test player 6f's check, M1: a long
 * step at nice 10 in flight when a far jump came held the re-centre past the hot cue's 0.544 s pre-roll): no decoder
 * thread (its id 0), nothing; the playhead inside what is decoded, nothing; a re-centre pending, or the playhead at or
 * past the window's top short of the track's end, with the decoder at nice 10: one setpriority, nice -5 on the
 * decoder's thread, at once — once, until the decoder has judged; the decoder urgent already, none; the decoder's next
 *       judgement (mdj_decprio_update) after a kick: urgent, its own -5 (one stretch counted), or the request served
 *       meanwhile, back to nice 10 (the kick undone); parked at the track's end, none; and the decoder lowering its
 *       level: a kick from within its setpriority call (the main loop preempting it there) declines, `urgent` still 1,
 *       so it cannot land before the lowering and be lost; after the lowering it kicks; and the decoder judging just
 *       before the kick's own setpriority lands (the main loop preempted there) finds no kick yet, counted only after
 *       the call, so its next judgement undoes it (nice 10 last). Less than 1 s ahead kicks too (0.9 s, not 1.1 s, nor
 *       with the track's end all decoded, nor before the first window has told its margin); and a kick the decoder has
 *       not judged yet counts as urgent: kicked at 0.9 s ahead, judged at 1.2 s it still hurries, at 1.6 s not
 *   [5] while the deck's transport plays backwards (REV, SEARCH back: mdj_decprio_t.back, the main loop's; DECISIONS
 *       Q221: "While the music plays backwards (REV or search back), prepare the sound behind in a hurry again, as
 *       today. Backspins stay as you chose"): under 7 s behind it hurries (6.9 s, not 7.1 s; 0.1 s; a full window; not
 *       at the track's start, nor at its end parked or decoded); on a grid of windows exactly its answer without, or
 *       under 7 s behind inside the window where more lies behind; the switching (REV pressed: -5; refilled to 7 s: 10;
 *       under 7 s again: -5; REV off: 10 at once); the main loop's kick not for that reason: 6.9 s behind with the
 *       transport playing back not kicked, under 1 s ahead and past the window kicked, the decoder's next judgement
 *       urgent by its own answer
 *   (Until release A65 the player had three more rules beside this one, and a switch among them: DECISIONS Q203, Q308.
 *   [4] was [6] then, [5] was [8], and most of [1] and [2] stood in [7].)
 *   usage: decprio_test            [1], [2], [4], [5]
 *          decprio_test --shares   [3]. It needs 10 nice values above the one it starts with, or root to go down */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/resource.h>
static int calls_n, calls_tid[64], calls_nice[64];
static void nest_kick(void);   /* [4]: the main loop's kick tried from within the decoder's lowering call */
static void nest_update(void); /* [4]: the decoder judging just before the kick's setpriority lands */

static int rec_setprio(int tid, int nice) {
  if (nice == -5)
    nest_update();
  if (calls_n < 64) {
    calls_tid[calls_n] = tid;
    calls_nice[calls_n] = nice;
  }
  calls_n++;
  if (nice == 10)
    nest_kick();
  return 0;
}

#define MDJ_DEC_SETPRIO(tid, nice) rec_setprio((tid), (nice))
#include "dj/mdj_decprio.h"
#include "check.h"

static mdj_decprio_t *nest_s;
static int nest_r = -1;

static void nest_kick(void) {
  if (!nest_s)
    return;
  mdj_decprio_t *s = nest_s;
  nest_s = 0;
  nest_r = mdj_decprio_kick(s, 1, 0, 0, 0, 300 * 44100);
}

static mdj_decprio_t *nest_u;
static int nest_uc = -1;

static void nest_update(void) {
  if (!nest_u)
    return;
  mdj_decprio_t *s = nest_u;
  nest_u = 0;
  /* a window holding its margins: nothing urgent */
  int c = calls_n;
  mdj_decprio_update(s, 0, 120 * 44100, 100 * 44100, 40 * 44100, 300 * 44100, 7 * 44100, 20 * 44100);
  nest_uc = calls_n - c;
}

enum { R = 44100, BACKROOM = 8 * 1152 /* a piece of the fill behind (mdj_pcm.h's MDJ_PCM_BACKCHUNK MP3 frames) */ };

/* (mdj_pcm_init's at 44.1 kHz) */
static const uint32_t NEAR = 2 * R, B_LO = 7 * R, KEEP = 20 * R, CAP = 60 * R, TOTAL = 300 * R;

/* the window [base, base+len), the playhead want, no re-centre pending; back: the transport plays backwards; was: the
 * last answer */
static int urgb(uint32_t want, uint32_t base, uint32_t len, int back, int was) {
  return mdj_dec_urgent(0, want, base, len, TOTAL, NEAR, B_LO, KEEP, back, was);
}

static int urg(uint32_t want, uint32_t base, uint32_t len, int was) {
  return urgb(want, base, len, 0, was);
}

/* the decoder's judgement; ask: a re-centre pending */
static void upd(mdj_decprio_t *s, int ask, uint32_t w, uint32_t b, uint32_t len) {
  mdj_decprio_update(s, ask, w, b, len, TOTAL, B_LO, KEEP);
}

/* one kick on a fresh decoder state (its thread at nice 10, nothing unjudged): 1 when it raised the thread (one
 * setpriority, nice -5), 0 when it made no call, -1 otherwise */
static int kick1(uint32_t near, int back, uint32_t want, uint32_t base, uint32_t len) {
  mdj_decprio_t s;
  memset(&s, 0, sizeof s);
  mdj_decprio_init(&s, 4248);
  s.near = near;
  s.back = back;
  int c = calls_n, k = mdj_decprio_kick(&s, 0, want, base, len, TOTAL);
  return k && calls_n == c + 1 && calls_nice[c] == -5 && calls_tid[c] == 4248 ? 1 : !k && calls_n == c ? 0 : -1;
}

static int64_t mono_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* the CPU time that this thread has had */
static int64_t cpu_us(pthread_t th) {
  clockid_t c;
  struct timespec t;
  if (pthread_getcpuclockid(th, &c) || clock_gettime(c, &t))
    return 0;
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int busy_run, ok_nice = 1;

/* a thread that has work all the time, at this nice value */
static void *busy(void *nice) {
  if (setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), (int)(intptr_t)nice))
    MDJ_STORE(ok_nice, 0);
  volatile unsigned long x = 0;
  while (MDJ_LOAD(busy_run))
    x++;
  return 0;
}

/* the decoder at `level` beside so many busy threads at the player's 0: its share of the time that all of them have
 * had, once that is a second. `base`: the lowest nice value to be had here. -1: they have not had it in a minute */
static double share(int base, int level, int others) {
  const int zero = level < 0 ? base - level : base;
  pthread_t th[5]; /* the decoder, and the others */
  int64_t had[5], all = 0, its = 0;
  MDJ_STORE(busy_run, 1);
  for (int i = 0; i <= others; i++)
    pthread_create(&th[i], 0, busy, (void *)(intptr_t)(i ? zero : zero + level));
  usleep(50000);
  for (int i = 0; i <= others; i++)
    had[i] = cpu_us(th[i]);
  for (int64_t end = mono_us() + 60000000; all < 1000000 && mono_us() < end; usleep(10000)) {
    its = cpu_us(th[0]) - had[0];
    all = its;
    for (int i = 1; i <= others; i++)
      all += cpu_us(th[i]) - had[i];
  }
  MDJ_STORE(busy_run, 0);
  for (int i = 0; i <= others; i++)
    pthread_join(th[i], 0);
  return all < 1000000 ? -1 : (double)its / (double)all;
}

/* [3] */
static void shares(void) {
  const int up = mdj_dec_nice(1), down = mdj_dec_nice(0);
  printf("[3] what the two levels give on this machine's scheduler\n");
  /* (root may go down again) */
  setpriority(PRIO_PROCESS, 0, 0);
  errno = 0;
  const int base = getpriority(PRIO_PROCESS, 0);
  cpu_set_t cs;
  int cpu = 0;
  CPU_ZERO(&cs);
  sched_getaffinity(0, sizeof cs, &cs);
  while (cpu < CPU_SETSIZE && !CPU_ISSET(cpu, &cs))
    cpu++;
  CPU_ZERO(&cs);
  if (cpu < CPU_SETSIZE)
    CPU_SET(cpu, &cs);
  const int pinned = !sched_setaffinity(0, sizeof cs, &cs), room = base + down <= 19 && base - up <= 19;
  CHECK(!errno && room && pinned,
        "it runs from nice %d on (at most %d: the background level is %d above the player's 0), on CPU %d alone", base,
        19 - down, down, cpu);
  if (!room || !pinned)
    return;
  const double u1 = share(base, up, 1), b1 = share(base, down, 1), u4 = share(base, up, 4);
  CHECK(MDJ_LOAD(ok_nice), "every level set");
  CHECK(
      u1 >= 0.45,
      "urgent (nice %d) beside one busy ordinary thread: the decoder has %.0f %% of what the two get (the kernel's weights: 75 %%), at least three times an MP3's 15 %%",
      up, u1 * 100);
  CHECK(u4 >= 0.30, "... beside four: %.0f %% (the weights: 43 %%), at least twice an MP3's need", u4 * 100);
  CHECK(
      b1 >= 0 && b1 < 0.15,
      "not urgent (nice %d) beside one busy thread: %.0f %% (the weights: 10 %%), under an MP3's need — the long fill yields, and so the level must rise when the sound runs short",
      down, b1 * 100);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "--shares")) {
    shares();
    return verdict();
  }
  printf("[1] when it hurries (mdj_dec_urgent; 44.1 kHz, 20 s kept behind, a 60 s window; DECISIONS Q217)\n");
  CHECK(mdj_dec_urgent(1, 0, 0, 0, TOTAL, NEAR, B_LO, KEEP, 0, 0) &&
            mdj_dec_urgent(1, 10 * R, 0, 40 * R, TOTAL, NEAR, B_LO, KEEP, 0, 0),
        "a re-centre pending: urgent (a load, a far jump), whatever the window holds");
  CHECK(urg(0, 0, 0, 0), "an empty window: urgent");
  CHECK(urg(31 * R, 10 * R, 20 * R, 0) && urg(5 * R, 10 * R, 20 * R, 0),
        "the playhead past what is decoded, or under it (a backward scratch, reverse play): urgent");
  CHECK(!urg(30 * R, 10 * R, 59 * R, 0) && !urg(30 * R, 10 * R, 59 * R, 1), "39 s ahead and 20 s behind: not urgent");
  CHECK(urg(30 * R, 10 * R, 21 * R - R / 10, 0) && !urg(30 * R, 10 * R, 21 * R + R / 10, 0),
        "ahead (20 s behind): 0.9 s urgent, 1.1 s not");
  CHECK(urg(30 * R, 10 * R, 21 * R + R / 10, 1) && urg(30 * R, 10 * R, 21 * R + R / 2 - 1, 1) &&
            !urg(30 * R, 10 * R, 21 * R + R / 2, 1),
        "once urgent it stays so until 1.5 s ahead (1.1 s and 1.49 s still urgent, 1.5 s not)");
  CHECK(!urg(30 * R, 30 * R - R / 10, 10 * R + R / 10, 0) && !urg(30 * R, 23 * R + R / 10, 17 * R - R / 10, 0) &&
            !urg(30 * R, 24 * R, CAP - 1000, 0),
        "behind (10 s ahead): never urgent: 0.1 s and 6.9 s where more of the track lies behind, a full window");
  CHECK(!urg(299 * R, 280 * R, 20 * R, 0) && !urg(300 * R - R / 2, 280 * R, 20 * R, 1) &&
            !urg(TOTAL, 280 * R, 20 * R, 1),
        "1 s and 0.5 s before the track's end with all of it decoded, and parked at the end: not urgent");
  printf("[2] the switching (mdj_decprio_update): its setpriority calls\n");
  {
    mdj_decprio_t s;
    memset(&s, 0, sizeof s);
    s.near = NEAR;
    calls_n = 0;
    mdj_decprio_init(&s, 4242);
    CHECK(calls_n == 1 && calls_tid[0] == 4242 && calls_nice[0] == 10,
          "at the start: nice 10 on the decoder's thread (%d call, nice %d)", calls_n, calls_nice[0]);
    uint32_t b = 100 * R, top = b, w = b; /* a far jump: the window re-centred at 100 s, empty */
    upd(&s, 1, w, b, 0);
    CHECK(calls_n == 2 && calls_nice[1] == -5 && s.urgent && MDJ_LOAD(s.stretches) == 1,
          "the re-centre: nice -5 (call %d, nice %d)", calls_n, calls_nice[calls_n - 1]);
    int extra = 0;
    for (top = b + 1152; top - w < NEAR / 4 * 3; top += 1152) {
      upd(&s, 0, w, b, top - b);
      if (calls_n != 2)
        extra = 1;
    }
    CHECK(!extra && s.urgent, "up to 1.5 s decoded ahead, a frame at a time: no call (still urgent: -5 already)");
    upd(&s, 0, w, b, top - b);
    CHECK(calls_n == 3 && calls_nice[2] == 10 && !s.urgent,
          "1.5 s ahead: back to nice 10 (call %d, nice %d), the rest of the fill yielding", calls_n,
          calls_nice[calls_n - 1]);
    for (; w - b < KEEP - BACKROOM; b -= BACKROOM)
      upd(&s, 0, w, b, top - b);
    for (; top - w >= NEAR / 2; w += 1152)
      upd(&s, 0, w, b, top - b);
    CHECK(
        calls_n == 3 && !s.urgent,
        "the behind side filling, then the playhead playing on with nothing more decoded: no call while 1 s is ahead");
    upd(&s, 0, w, b, top - b);
    CHECK(calls_n == 4 && calls_nice[3] == -5 && MDJ_LOAD(s.stretches) == 2,
          "under 1 s ahead: nice -5 again (call %d, nice %d), the second urgent stretch (the top-up)", calls_n,
          calls_nice[calls_n - 1]);
    upd(&s, 0, w, b, top - b + R / 2 - 1152);
    upd(&s, 0, w, b, top - b + R / 2 + 1152);
    CHECK(calls_n == 5 && calls_nice[4] == 10, "topped up to 1.5 s: nice 10 (%d calls in all, one a change)", calls_n);
  }
  printf("[4] the main loop's kick (mdj_decprio_kick; test player 6f's check, M1)\n");
  {
    mdj_decprio_t s;
    memset(&s, 0, sizeof s);
    s.near = NEAR;
    calls_n = 0;
    uint32_t b = 10 * R, len = 40 * R;
    /* no decoder thread yet */
    int k0 = mdj_decprio_kick(&s, 1, 100 * R, b, len, TOTAL);
    int c0 = calls_n;
    mdj_decprio_init(&s, 4245);
    int ci = calls_n;
    /* the playhead inside the window */
    int k1 = mdj_decprio_kick(&s, 0, 30 * R, b, len, TOTAL);
    int c1 = calls_n;
    CHECK(
        !k0 && c0 == 0 && ci == 1 && !k1 && c1 == 1,
        "no decoder thread (its id 0): no kick, no call; its thread at nice 10, the playhead inside what is decoded: no kick (%d call%s)",
        c1, c1 == 1 ? "" : "s");
    /* a far jump: the audio thread asks a re-centre */
    int k2 = mdj_decprio_kick(&s, 1, 100 * R, b, len, TOTAL);
    int c2 = calls_n, n2 = calls_nice[c2 - 1], t2 = calls_tid[c2 - 1];
    /* the next pass, the decoder still in its step */
    int k3 = mdj_decprio_kick(&s, 1, 100 * R, b, len, TOTAL);
    int c3 = calls_n;
    int h3 = mdj_decprio_high(&s); /* (the per-frame record's flag: at the urgent level) */
    CHECK(
        k2 && c2 == 2 && n2 == -5 && t2 == 4245 && !k3 && c3 == 2 && !s.urgent && h3,
        "a re-centre pending with the decoder at nice 10 (a step in flight): nice -5 on its thread at once (call %d, nice %d, thread %d); the next pass, the decoder not having judged yet: no second kick; the record's flag: at the urgent level",
        c2, n2, t2);
    upd(&s, 1, 100 * R, b, len);
    int c4 = calls_n, n4 = calls_nice[c4 - 1];
    uint32_t st4 = MDJ_LOAD(s.stretches);
    int k4 = mdj_decprio_kick(&s, 1, 100 * R, b, len, TOTAL);
    int c5 = calls_n;
    CHECK(
        c4 == 3 && n4 == -5 && s.urgent && st4 == 1 && s.kicks_seen == s.kicks && !k4 && c5 == 3,
        "the decoder's next judgement, the re-centre still pending: urgent by its own answer (call %d, nice %d), one stretch counted (%u); urgent: no kick",
        c4, n4, st4);
    /* refilled: 20 s behind, 20 s ahead */
    b = 100 * R;
    len = 40 * R;
    upd(&s, 0, b + 20 * R, b, len);
    int c6 = calls_n, n6 = calls_nice[c6 - 1];
    /* the playhead past the top (no request yet) */
    int k6 = mdj_decprio_kick(&s, 0, b + len + R, b, len, TOTAL);
    int c7 = calls_n, n7 = calls_nice[c7 - 1];
    /* the request served meanwhile: nothing urgent */
    upd(&s, 0, b + 20 * R, b, len);
    int c8 = calls_n, n8 = calls_nice[c8 - 1];
    uint32_t st8 = MDJ_LOAD(s.stretches);
    int h8 = mdj_decprio_high(&s);
    CHECK(
        c6 == 4 && n6 == 10 && k6 && c7 == 5 && n7 == -5 && c8 == 6 && n8 == 10 && !s.urgent && st8 == 1 &&
            s.kicks == 2 && s.kicks_seen == 2 && !h8,
        "refilled: nice 10 (call %d); the playhead past what is decoded: kicked (call %d, nice %d); the decoder's judgement finding nothing urgent: the kick undone, nice 10 (call %d), no stretch counted, the record's flag clear",
        c6, c7, n7, c8);
    /* parked at the track's end, all of it decoded */
    int k9 = mdj_decprio_kick(&s, 0, TOTAL, TOTAL - 20 * R, 20 * R, TOTAL);
    int c9 = calls_n;
    /* urgent again (a re-centre) ... */
    upd(&s, 1, 100 * R, b, len);
    /* ... then lowered, the main loop trying a kick from within the call */
    nest_s = &s;
    nest_r = -1;
    upd(&s, 0, b + 20 * R, b, len);
    int lowered = !s.urgent && calls_nice[calls_n - 1] == 10, c10 = calls_n;
    int k10 = mdj_decprio_kick(&s, 1, 100 * R, b, len, TOTAL);
    int c11 = calls_n, n11 = calls_nice[c11 - 1];
    CHECK(
        !k9 && c9 == 6 && nest_r == 0 && lowered && k10 && c11 == c10 + 1 && n11 == -5,
        "parked at the track's end: no kick; the decoder lowering its level: a kick tried from within its setpriority call declines (it found urgent still 1: %d), so it cannot land before the lowering and be lost; after it, a re-centre kicks (nice %d)",
        nest_r, n11);
    /* judged: not urgent, nice 10 */
    upd(&s, 0, b + 20 * R, b, len);
    /* a kick, the decoder judging just before its call lands */
    nest_u = &s;
    nest_uc = -1;
    int k12 = mdj_decprio_kick(&s, 1, 100 * R, b, len, TOTAL);
    upd(&s, 0, b + 20 * R, b, len);
    int n12 = calls_nice[calls_n - 1];
    CHECK(
        k12 && nest_uc == 0 && n12 == 10 && !s.urgent && s.kicks == s.kicks_seen,
        "a kick whose setpriority lands just after the decoder judged (preempted between them): that judgement found no kick yet (%d calls: counted after the call), and the next one undoes it: nice %d last",
        nest_uc, n12);
  }
  {
    int k0 = kick1(NEAR, 0, 120 * R, 100 * R, 20 * R), k1 = kick1(NEAR, 0, TOTAL, TOTAL - 20 * R, 20 * R),
        k2 = kick1(NEAR, 0, 120 * R - R * 9 / 10, 100 * R, 20 * R),
        k3 = kick1(NEAR, 0, 120 * R - R * 11 / 10, 100 * R, 20 * R),
        k4 = kick1(NEAR, 0, TOTAL - R / 2, TOTAL - 20 * R, 20 * R),
        k5 = kick1(0, 0, 120 * R - R * 9 / 10, 100 * R, 20 * R);
    CHECK(
        k0 == 1 && k1 == 0,
        "the playhead exactly at the window's top short of the track's end: kicked (%d); at the track's end all decoded: not (%d)",
        k0, k1);
    CHECK(
        k2 == 1 && k3 == 0 && k4 == 0 && k5 == 0,
        "also under 1 s ahead (0.9 s: %d; 1.1 s: %d; 0.5 s before the track's end all decoded: %d); not before the first window has told its margin (%d)",
        k2, k3, k4, k5);
  }
  {
    /* kicked at 0.9 s ahead, the decoder judging at 1.2 s, then 1.6 s */
    mdj_decprio_t s;
    memset(&s, 0, sizeof s);
    calls_n = 0;
    mdj_decprio_init(&s, 4249);
    s.near = NEAR;
    uint32_t b = 100 * R, len = 20 * R;
    int k = mdj_decprio_kick(&s, 0, b + len - R * 9 / 10, b, len, TOTAL);
    int c0 = calls_n;
    upd(&s, 0, b + len - R * 12 / 10, b, len);
    int u1 = s.urgent, c1 = calls_n, n1 = calls_nice[c1 - 1];
    upd(&s, 0, b + len - R * 16 / 10, b, len);
    int u2 = s.urgent, c2 = calls_n, n2 = calls_nice[c2 - 1];
    CHECK(
        k && c0 == 2 && u1 && c1 == 3 && n1 == -5 && !u2 && c2 == 4 && n2 == 10,
        "kicked at 0.9 s ahead: the decoder judging at 1.2 s stays urgent, its own -5 (nice %d: once urgent, until 1.5 s), at 1.6 s back to nice %d",
        n1, n2);
  }
  printf(
      "[5] while the deck's transport plays backwards (REV or SEARCH back; DECISIONS Q221: the sound behind hurried too)\n");
  CHECK(
      urgb(30 * R, 23 * R + R / 10, 17 * R - R / 10, 1, 0) && !urgb(30 * R, 23 * R - R / 10, 17 * R + R / 10, 1, 0) &&
          !urgb(30 * R, 23 * R - R / 10, 17 * R + R / 10, 1, 1) &&
          urgb(30 * R, 30 * R - R / 10, 10 * R + R / 10, 1, 0) && urgb(30 * R, 24 * R, CAP - 1000, 1, 0),
      "behind (10 s ahead): 6.9 s urgent, 7.1 s not (once urgent or not: no hysteresis behind), 0.1 s urgent, a full window urgent (the fill step makes the room)");
  CHECK(
      !urgb(5 * R, 0, 15 * R, 1, 0) && !urgb(TOTAL, 280 * R, 20 * R, 1, 1) && !urgb(299 * R, 280 * R, 20 * R, 1, 0) &&
          urgb(5 * R, 10 * R, 20 * R, 1, 0) && urgb(30 * R, 10 * R, 21 * R - R / 10, 1, 0) &&
          !urgb(30 * R, 10 * R, 22 * R, 1, 0),
      "the track's start behind (5 s, nothing more) not urgent, parked at the track's end or all of it decoded with 19 s behind not; under the window urgent; ahead as in [1] (0.9 s urgent; 2 s ahead, 20 s behind not)");
  {
    int bad = 0, n = 0;
    for (uint32_t b = 0; b <= 40 * R; b += 5 * R / 2)
      for (uint32_t l = 0; l <= CAP; l += 7 * R / 2)
        for (uint32_t w = b > 3 * R ? b - 3 * R : 0; w <= b + l + 3 * R; w += R / 3)
          for (int was = 0; was < 2; was++)
            for (int sk = 0; sk < 2; sk++) {
              n++;
              uint32_t fl = w > KEEP ? w - KEEP : 0;
              int u0 = mdj_dec_urgent(sk, w, b, l, TOTAL, NEAR, B_LO, KEEP, 0, was),
                  u1 = mdj_dec_urgent(sk, w, b, l, TOTAL, NEAR, B_LO, KEEP, 1, was);
              if (u1 != (u0 || (w >= b && w < b + l && b > fl && w - b < B_LO)))
                bad++;
            }
    CHECK(
        !bad && n > 10000,
        "on %d windows (a re-centre pending or not, urgent before or not): its answer without, or under 7 s behind inside the window where more lies behind (%d differ)",
        n, bad);
  }
  {
    /* a far jump's refill at 3 s ahead and 2 s behind, at nice 10 */
    mdj_decprio_t s;
    memset(&s, 0, sizeof s);
    s.near = NEAR;
    calls_n = 0;
    mdj_decprio_init(&s, 4250);
    uint32_t b = 100 * R, w = b + 2 * R, top = w + 3 * R;
    upd(&s, 0, w, b, top - b);
    int c0 = calls_n;
    /* REV pressed */
    MDJ_STORE(s.back, 1);
    upd(&s, 0, w, b, top - b);
    int c1 = calls_n, n1 = calls_nice[c1 - 1], u1 = s.urgent;
    /* the behind side refilled a chunk at a time */
    int extra = 0;
    for (; w - b + BACKROOM < B_LO; b -= BACKROOM) {
      upd(&s, 0, w, b, top - b);
      if (calls_n != c1)
        extra = 1;
    }
    /* 7 s behind */
    b -= BACKROOM;
    upd(&s, 0, w, b, top - b);
    int c2 = calls_n, n2 = calls_nice[c2 - 1], u2 = s.urgent;
    /* REV on, 1 s back: under 7 s again */
    w -= R;
    upd(&s, 0, w, b, top - b);
    int c3 = calls_n, n3 = calls_nice[c3 - 1];
    uint32_t st3 = MDJ_LOAD(s.stretches);
    /* REV off */
    MDJ_STORE(s.back, 0);
    upd(&s, 0, w, b, top - b);
    int c4 = calls_n, n4 = calls_nice[c4 - 1], u4 = s.urgent;
    CHECK(
        c0 == 1 && c1 == 2 && n1 == -5 && u1 && !extra && c2 == 3 && n2 == 10 && !u2 && c3 == 4 && n3 == -5 &&
            st3 == 2 && c4 == 5 && n4 == 10 && !u4,
        "the switching (mdj_decprio_update, the struct's back): REV pressed at 2 s behind, -5 (nice %d); no call while the behind side refills; 7 s behind, 10 (nice %d); 1 s further back under REV, -5 again (nice %d, two stretches); REV off, 10 at once (nice %d)",
        n1, n2, n3, n4);
  }
  {
    int k1 = kick1(NEAR, 1, 30 * R, 23 * R + R / 10, 17 * R - R / 10),
        k2 = kick1(NEAR, 1, 120 * R - R * 9 / 10, 100 * R, 20 * R), k3 = kick1(NEAR, 1, 31 * R, 10 * R, 20 * R);
    /* REV pressed, 6.9 s behind */
    mdj_decprio_t s;
    memset(&s, 0, sizeof s);
    s.near = NEAR;
    calls_n = 0;
    mdj_decprio_init(&s, 4251);
    MDJ_STORE(s.back, 1);
    uint32_t w = 30 * R, b = 23 * R + R / 10, len = 17 * R - R / 10;
    int k = mdj_decprio_kick(&s, 0, w, b, len, TOTAL);
    int c0 = calls_n;
    upd(&s, 0, w, b, len);
    int c1 = calls_n, n1 = calls_nice[c1 - 1], u1 = s.urgent;
    uint32_t st = MDJ_LOAD(s.stretches);
    CHECK(
        !k1 && k2 == 1 && k3 == 1 && !k && c0 == 1 && c1 == 2 && n1 == -5 && u1 && st == 1,
        "the kick not for that reason (on farjump_test's model it changed nothing in reverse play): with the transport playing back, 6.9 s behind not kicked (%d), under 1 s ahead and past the window kicked (%d, %d); the decoder's next judgement urgent by its own answer (nice %d, one stretch)",
        k1, k2, k3, n1);
  }
  return verdict();
}
