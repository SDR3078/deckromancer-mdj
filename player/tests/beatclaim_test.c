/* beatclaim_test — a beat the beat thread has already taken is never counted as superseded, nor sent twice (Addendum 58
 * review F17): mdj_plnet.h's claim word, with the real thread on the loopback interface (A's ports 53000-53002 send to
 * B's 54000-54002). The main loop drops a pending beat the clock's estimate jumped past (superseded unsent, counted) by
 * posting a cancel; it decides on a clock read some time before, and the thread may have sent the beat in between.
 * mdj_plnet_beat_post says whether the post it replaces had been taken (sent, or dropped as late): the player counts
 * only a beat that was not.
 *   [1] a beat that went out, and is cancelled after it: the cancel says taken; one posted 30 ms ahead and cancelled
 *       before its time: not taken, and it never leaves;
 *   [2] the race as it comes: 300 beats, each posted 1.5 ms ahead and cancelled in the moment in which the thread takes
 *       it. Each one either left and its cancel said taken, or never left and its cancel said not. Never sent and
 *       counted (the count would let an uncounted loss through the network check: review F21), and never neither;
 *   [3] a beat posted again (its time moved), as the player posts it: a cancel first, which says whether the first had
 *       gone, and the copy only if it had not. One the thread took arrives once, and the copy is never made; one it had
 *       not taken arrives once, as the copy;
 *   [4] the race run on purpose. The thread reads the clock between its last look at the mailbox and its claim, and
 *       again between its claim and the send. The clock is this test's, and the cancel comes with that very reading:
 *       before the claim it says not taken, and the beat never leaves; behind it it says taken, and the beat arrives.
 *       A thread that sends whatever its claim says shows in [2] in one run of thirty, and here each time;
 *   [5] the claim word by itself: one thread takes a post and another cancels it, in the same moment, again and again.
 *       One of the two has it, never both and never neither. A claim or a cancel that looks first and writes then shows
 *       here, where two processors are free for it: elsewhere the two threads do not meet.
 * No limit here is a time. On a busy machine the thread wakes late, and drops a beat that it finds more than 20 ms
 * late; so the test waits until the thread has counted the beat, sent or dropped, and asks for the dropped one again.
 * How punctual the thread is, plnet_test asks. Also built with -fsanitize=thread (no suppression) and for the unit
 * (qemu-arm): the claim is atomic there (atomics_mt.c). usage: beatclaim_test */
#define _GNU_SOURCE 1
#include "common/mdj_now.h"
/* each reading of the clock in mdj_plnet.h, with the function that asks ([4]) */
static int64_t clock_read_in(const char *function);
#define mdj_now_us() clock_read_in(__func__)
#include "dj/mdj_plnet.h"
#undef mdj_now_us
#include <stdio.h>
#include <stdlib.h>
#include "check.h"

/* (the beats' numbers: those of [2], ten for the single ones, those of [4], and the one that closes a series) */
enum { BA = 53000, BB = 54000, N_RACE = 300, N_PLACED = 60, PLACED = N_RACE + 10, IDS = PLACED + 2 * N_PLACED + 1 };

static mdj_plnet_t A, B;
static int seen[IDS]; /* how often each beat has arrived at B */

static int beat(uint8_t *o, uint32_t id) {
  mdj_pl_beat_t b;
  memset(&b, 0, sizeof b);
  b.dev = 1;
  b.beat_in_bar = 1;
  b.next_beat = id;
  b.pitch = 0x100000;
  b.bpm100 = 12800;
  return mdj_pl_enc_beat(o, "beatclaim test", &b);
}

static uint32_t beat_id(const uint8_t *p) {
  return ((uint32_t)p[0x24] << 24) | ((uint32_t)p[0x25] << 16) | ((uint32_t)p[0x26] << 8) | p[0x27];
}

static void spin_until(int64_t t) {
  while (mdj_now_us() < t) {
  }
}

/* the beats that the thread has done with, each sent or dropped as too late */
static uint32_t done(void) {
  return MDJ_LOAD(A.beats_sent) + MDJ_LOAD(A.beats_dropped);
}

/* until it has done with so many. 0: not in half a minute, and that is no busy machine */
#define PATIENCE_US 30000000

static int until_done(uint32_t so_many) {
  for (int64_t end = mdj_now_us() + PATIENCE_US; (int32_t)(done() - so_many) < 0; usleep(200))
    if (mdj_now_us() > end)
      return 0;
  return 1;
}

/* what B has received. A beat that the thread has counted as sent is there, for on the loopback a send delivers */
static void drain(void) {
  uint8_t buf[MDJ_PL_MAXPKT];
  uint32_t ip;
  int64_t t;
  for (int r; (r = mdj_plnet_rx(&B, 1, buf, sizeof buf, &ip, &t)) > 0;)
    if (r > 0x27 && beat_id(buf) < IDS)
      seen[beat_id(buf)]++;
}

static int post(int id, int64_t due) {
  uint8_t o[MDJ_PL_MAXPKT];
  return mdj_plnet_beat_post(&A, o, beat(o, (uint32_t)id), due);
}

static int cancel(void) {
  return mdj_plnet_beat_post(&A, 0, 0, 0);
}

/* the beat has left: posted 2 ms ahead, and again while the thread comes too late for it. 0: it has not */
static int goes_out(int id) {
  const uint32_t sent = MDJ_LOAD(A.beats_sent);
  for (int64_t end = mdj_now_us() + PATIENCE_US; mdj_now_us() < end;) {
    const uint32_t before = done();
    post(id, mdj_now_us() + 2000);
    if (!until_done(before + 1))
      return 0;
    if (MDJ_LOAD(A.beats_sent) != sent)
      return 1;
  }
  return 0;
}

/* a beat posted 30 ms ahead and cancelled: 1 when the cancel says that it had not gone. Again where the cancel itself
 * came too late */
static int cancelled_in_time(int id) {
  for (int64_t end = mdj_now_us() + PATIENCE_US; mdj_now_us() < end;) {
    const int64_t due = mdj_now_us() + 30000;
    const uint32_t before = done();
    post(id, due);
    const int taken = cancel();
    if (mdj_now_us() < due)
      return !taken;
    if (taken)
      until_done(before + 1);
    drain();
    seen[id] = 0;
  }
  return 0;
}

/* ---- [4]: a cancel at a place of the thread's own ---- */
enum { NOWHERE, BEFORE_ITS_CLAIM, BEHIND_ITS_CLAIM };

static struct {
  uint32_t post; /* of which post (its sequence) */
  int64_t due;   /* when that is due */
  int where;     /* NOWHERE again once it has come */
  int said;      /* what it said: had the beat been taken */
} placed;

/* The first reading in the thread's function at or past the beat's time is the last thing before its claim; the first
 * one with the claim made is the last thing before the send. The cancel comes on the thread itself: nobody else posts
 * until it has come */
static int64_t clock_read_in(const char *function) {
  const int64_t now = mdj_now_us();
  const int where = __atomic_load_n(&placed.where, __ATOMIC_ACQUIRE);
  if (where == NOWHERE || now < placed.due || strcmp(function, "mdj_plnet_beat_thread") ||
      MDJ_LOAD(A.seq) != placed.post || MDJ_LOAD(A.claim) != (placed.post | (where == BEHIND_ITS_CLAIM)))
    return now;
  placed.said = cancel();
  __atomic_store_n(&placed.where, NOWHERE, __ATOMIC_RELEASE);
  return now;
}

/* a beat, and its cancel at this place: what that said. -1: the thread never came there */
static int cancelled_at(int where, int id) {
  placed.post = MDJ_LOAD(A.seq) + 2;
  placed.due = mdj_now_us() + 1500;
  __atomic_store_n(&placed.where, where, __ATOMIC_RELEASE);
  post(id, placed.due);
  for (const int64_t end = mdj_now_us() + PATIENCE_US; __atomic_load_n(&placed.where, __ATOMIC_ACQUIRE) != NOWHERE;
       usleep(100))
    if (mdj_now_us() > end)
      return -1;
  return placed.said;
}

/* ---- [5]: the claim word by itself ---- */
static mdj_plnet_t C;              /* (never opened: its mailbox and its claim alone) */
static uint32_t offered, answered; /* the post that is to be taken now, by its sequence; the one that `got` is about */
static int got;                    /* has the taker got it */

enum { ROUNDS = 300000, LONGEST = 5000, NO_MORE = 1 }; /* (a post's sequence is even) */

/* this thread on the processor of that number among those it may have (0: the first), or where it is: with one alone
 * there is no choice */
static void on_processor(int nth) {
  cpu_set_t may, one;
  if (sched_getaffinity(0, sizeof may, &may) || nth >= CPU_COUNT(&may))
    return;
  CPU_ZERO(&one);
  for (int c = 0; c < CPU_SETSIZE; c++)
    if (CPU_ISSET(c, &may) && !nth--)
      CPU_SET(c, &one);
  sched_setaffinity(0, sizeof one, &one);
}

static void *taker(void *arg) {
  uint32_t last = 0;
  on_processor(1);
  for (uint32_t s; (s = __atomic_load_n(&offered, __ATOMIC_ACQUIRE)) != NO_MORE;) {
    if (s == last) {
      sched_yield();
      continue;
    }
    got = mdj_plnet_take(&C, s);
    last = s;
    __atomic_store_n(&answered, s, __ATOMIC_RELEASE);
  }
  return arg;
}

/* nothing posted before this can leave any more: a later beat has (the thread has one place for them) */
static int fence(void) {
  return goes_out(IDS - 1);
}

int main(void) {
  CHECK(mdj_plnet_open(&A, BA, BB) == 0 && mdj_plnet_open(&B, BB, BA) == 0, "A on %d-%d, B on %d-%d", BA, BA + 2, BB,
        BB + 2);
  MDJ_STORE(A.bcast, 0x7f000001u);
  MDJ_STORE(B.bcast, 0x7f000001u);
  CHECK(mdj_plnet_start_beats(&A) == 0, "the beat thread starts");
  printf("[1] a beat that went out, a beat that did not\n");
  {
    enum { ID = N_RACE + 1 };

    const int went = goes_out(ID), taken = cancel();
    drain();
    CHECK(
        went && seen[ID] == 1 && taken,
        "a beat that has gone, then cancelled: it arrived once, and the cancel says it was taken (a superseded count would be wrong)");
  }
  {
    enum { ID = N_RACE + 2 };

    const int in_time = cancelled_in_time(ID), after = fence();
    drain();
    CHECK(
        in_time && after && seen[ID] == 0,
        "posted 30 ms ahead, cancelled before its time: it never left, and the cancel says it was not taken (counted)");
  }
  printf("[2] the race: %d beats cancelled as the thread takes them\n", N_RACE);
  {
    int took[N_RACE] = {0}, late[N_RACE] = {0}, stuck = 0;
    /* when the cancel comes, us after the beat's time: sooner when the thread had taken the last one, later when it had
     * not, in steps that grow until the answer turns. So it stays at the thread's heels, however late that wakes */
    int64_t at = 600, step = 20;
    for (int i = 0; i < N_RACE && !stuck; i++) {
      const uint32_t before = done(), dropped = MDJ_LOAD(A.beats_dropped);
      const int64_t due = mdj_now_us() + 1500;
      post(i, due);
      spin_until(due + at);
      took[i] = cancel();
      stuck = took[i] && !until_done(before + 1);
      late[i] = took[i] && MDJ_LOAD(A.beats_dropped) != dropped;
      step = i && took[i] == took[i - 1] ? (step < 4000 ? step * 2 : step) : 20;
      at += took[i] ? -step : step;
      at = at < -300 ? -300 : at > 40000 ? 40000 : at;
      /* (read as it goes: B's socket buffer holds some 220) */
      drain();
    }
    const int after = fence();
    drain();
    int both = 0, neither = 0, sent = 0, taken = 0, dropped = 0;
    for (int i = 0; i < N_RACE; i++) {
      sent += seen[i] > 0;
      taken += took[i];
      dropped += late[i];
      both += seen[i] > took[i];
      neither += took[i] && !late[i] && !seen[i];
    }
    CHECK(
        after && !stuck && both == 0 && neither == 0,
        "each beat arrived exactly when its cancel said it was taken: %d arrived, %d taken (%d of them dropped, the thread more than 20 ms late); %d sent and counted (or twice), %d neither%s",
        sent, taken, dropped, both, neither, stuck ? ", and one that the thread never had" : "");
    CHECK(taken >= N_RACE / 20 && taken <= N_RACE - N_RACE / 20,
          "both ways happened (%d of %d were taken before their cancel): the race was run", taken, N_RACE);
  }
  printf("[3] a beat posted again, as the player posts it: a cancel first, the copy only if the first had not gone\n");
  {
    enum { ID = N_RACE + 3 };

    const int went = goes_out(ID), gone = cancel();
    /* (the copy due at once: the old order's case) */
    if (!gone)
      post(ID, mdj_now_us());
    const int after = fence();
    drain();
    CHECK(went && gone && after && seen[ID] == 1,
          "after the thread took it: the cancel says it had gone, no copy is made: the beat arrived %d time(s)",
          seen[ID]);
  }
  {
    enum { ID = N_RACE + 4 };

    const int in_time = cancelled_in_time(ID), went = in_time && goes_out(ID), after = fence();
    drain();
    CHECK(went && after && seen[ID] == 1,
          "before the thread took it: the cancel says it had not gone, the copy goes: the beat arrived %d time(s)",
          seen[ID]);
  }
  printf("[4] a cancel between the thread's last look and its claim, and between its claim and the send\n");
  {
    int not_taken = 0, taken = 0, left = 0, arrived = 0, gone = 1;
    for (int i = 0; i < N_PLACED; i++)
      not_taken += cancelled_at(BEFORE_ITS_CLAIM, PLACED + i) == 0;
    const uint32_t before = done(), dropped = MDJ_LOAD(A.beats_dropped);
    for (int i = 0; i < N_PLACED && gone; i++) {
      taken += cancelled_at(BEHIND_ITS_CLAIM, PLACED + N_PLACED + i) == 1;
      gone = until_done(before + (uint32_t)i + 1);
      drain();
    }
    const int late = (int)(MDJ_LOAD(A.beats_dropped) - dropped), after = fence();
    drain();
    for (int i = 0; i < N_PLACED; i++) {
      left += seen[PLACED + i];
      arrived += seen[PLACED + N_PLACED + i];
    }
    CHECK(after && not_taken == N_PLACED && left == 0,
          "right before the claim: %d of %d cancels say not taken, and none of these beats leaves (%d)", not_taken,
          N_PLACED, left);
    CHECK(
        gone && taken == N_PLACED && arrived + late == N_PLACED,
        "right behind it: %d of %d say taken, and each of these beats arrives (%d, and %d dropped, the thread more than 20 ms late)",
        taken, N_PLACED, arrived, late);
  }
  printf("[5] the claim word by itself: one thread takes, another cancels\n");
  {
    pthread_t th;
    uint8_t o[MDJ_PL_MAXPKT];
    const int n = beat(o, 0), started = pthread_create(&th, 0, taker, 0) == 0;
    /* (each on its own processor, or they might share one for as long as this takes, and never meet) */
    on_processor(0);
    int rounds = 0, both = 0, neither = 0, taken = 0;
    /* so long the cancel waits: less when the taker was first, more when it was not, in steps that grow until the
     * answer turns. So the two come to it together, however fast they are. The longest wait has no end but the taker's
     * answer: on a machine that gives it no processor in time, too, it is first now and then */
    int wait = 0, step = 1, last = 0;
    C.wake[0] = C.wake[1] = -1;
    for (const int64_t end = mdj_now_us() + 2000000; started && rounds < ROUNDS && (rounds < 200 || mdj_now_us() < end);
         rounds++) {
      const uint32_t s = MDJ_LOAD(C.seq) + 2;
      mdj_plnet_beat_post(&C, o, n, 1);
      __atomic_store_n(&offered, s, __ATOMIC_RELEASE);
      for (int i = 0; (i < wait || wait == LONGEST) && __atomic_load_n(&answered, __ATOMIC_RELAXED) != s; i++)
        if (i >= LONGEST)
          sched_yield();
      const int said = mdj_plnet_beat_post(&C, 0, 0, 0);
      while (__atomic_load_n(&answered, __ATOMIC_ACQUIRE) != s)
        sched_yield();
      both += got && !said;
      neither += said && !got;
      taken += got;
      step = got == last ? (step < 1024 ? step * 2 : step) : 1;
      wait += got ? -step : step;
      wait = wait < 0 ? 0 : wait > LONGEST ? LONGEST : wait;
      last = got;
    }
    __atomic_store_n(&offered, NO_MORE, __ATOMIC_RELEASE);
    if (started)
      pthread_join(th, 0);
    CHECK(started && both == 0 && neither == 0,
          "%d times, and one of the two has it each time (%d the taker): %d both, %d neither", rounds, taken, both,
          neither);
    CHECK(taken > rounds / 100 && taken < rounds - rounds / 100, "both ways happened");
  }
  printf("  (beats sent %u, later than 2 ms %u, dropped %u)\n", MDJ_LOAD(A.beats_sent), MDJ_LOAD(A.beats_late),
         MDJ_LOAD(A.beats_dropped));
  mdj_plnet_close(&A);
  mdj_plnet_close(&B);
  return verdict();
}
