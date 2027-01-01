/* beatwait_test — the Pro DJ Link beat thread sleeps between beats whatever its wait returns (src/dj/mdj_plnet.h,
 * FINDINGS Addendum 75). On the third test player the thread never slept: the box's 2.6.31 ARM kernel has no ppoll (its
 * sys_call_table sends 336 to sys_ni_syscall; ARM wired ppoll in 2.6.32), musl's ppoll took that call and returned
 * -1/ENOSYS at once, and the thread, which ignored the result, went round its loop without blocking: ~60 % of the
 * unit's CPU, the decoder starved, the sound stuttered. This test stands in for the box's kernel: ppoll is defined here
 * to fail as it does there (-1, ENOSYS, at once), so a thread that still waits in ppoll spins here as it did on the
 * unit. Then the thread's own wait is made to fail or to return at once (MDJ_PLNET_SELECT: ENOSYS, EINTR, EBADF, 0
 * before its time): it must still sleep — about one look a millisecond at most — and every beat must still leave on
 * time. Each wait's end is counted by its reason (by a post, at its time, early, failed). What the thread costs is its
 * own CPU clock (pthread_getcpuclockid), over an idle 300 ms and over beats. Ports 53000-53002 send to 54000-54002 on
 * loopback.
 * Since test player 6l (FINDINGS Addendum 100 §5) the thread runs at SCHED_FIFO 45, for real where this run may (root):
 * one that went round its loop would keep the main loop from running at all. So all of the above holds at that priority
 * too, and [8] makes the nap after a failed wait return at once as well: the thread must notice, and be an ordinary
 * thread again within a tenth of a second.
 *   usage: beatwait_test [--no-timing]   (--no-timing: the beats' times are printed, not checked — the ARM build under
 *                                        qemu-arm; the
 *          CPU and the counts are checked either way) */
#define _GNU_SOURCE 1
#include <poll.h>
#include <signal.h>
#include <sched.h>
#include <sys/select.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

/* what the thread's wait is given, by sel_mode: the real select's answer, or at once -1 with an error, or 0 */
static const struct {
  int err;
  const char *what;
} GIVES[5] = {{0, "the real one's answer"},
              {ENOSYS, "-1 with ENOSYS (a call the kernel lacks)"},
              {EINTR, "-1 with EINTR (a signal)"},
              {EBADF, "-1 with EBADF"},
              {0, "0 before its time"}};

static int sel_mode;
static long sel_calls, ppoll_calls;

/* the box's kernel (2.6.31, ARM): syscall 336 is sys_ni_syscall, so musl's ppoll returns -1 with errno ENOSYS without
 * waiting */
int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *to, const sigset_t *mask) {
  (void)fds;
  (void)nfds;
  (void)to;
  (void)mask;
  __atomic_add_fetch(&ppoll_calls, 1, __ATOMIC_RELAXED);
  errno = ENOSYS;
  return -1;
}

/* (unused by an mdj_plnet.h that waits in ppoll. until: when the wait's time comes, as mdj_plnet_wait has it) */
static int test_select(int nfds, fd_set *rd, struct timeval *tv, int64_t until) __attribute__((unused));
#define MDJ_PLNET_SELECT(nfds, rd, tv) test_select((nfds), (rd), (tv), until)
/* the nap: the real one, or one that does not sleep. The priority: asked of the kernel, but in [8] (this machine is not
 * the unit, and a thread that loops in front of everything would only hurt the tests beside it); where this run may not
 * have it the thread is told it has, so that its own rules up there are tested all the same */
static int nap_mode, sched_pretend, sched_refused, sched_last = -1;
static long sched_gave_up_at = -1;
static int test_nap(const struct timespec *ts) __attribute__((unused));
static int test_setsched(int policy, const struct sched_param *sp) __attribute__((unused));
#define MDJ_PLNET_NAP(ts)              test_nap(ts)
#define MDJ_PLNET_SETSCHED(policy, sp) test_setsched((policy), (sp))
#include "dj/mdj_plnet.h"

static mdj_plnet_t A, B;

/* the thread has napped since it began its last wait (it alone writes this) */
static int napped;

static int test_nap(const struct timespec *ts) {
  napped = 1;
  return MDJ_LOAD(nap_mode) ? 0 : nanosleep(ts, 0);
}

static int test_setsched(int policy, const struct sched_param *sp) {
  if (policy == SCHED_OTHER)
    MDJ_STORE(sched_gave_up_at, MDJ_LOAD(sel_calls));
  MDJ_STORE(sched_last, policy);
  if (!MDJ_LOAD(sched_pretend))
    MDJ_STORE(sched_refused, pthread_setschedparam(pthread_self(), policy, sp));
  return 0;
}

#ifdef MDJ_PLNET_WAIT_COUNTS
#define W(f) MDJ_LOAD(A.f)

/* How a wait was counted is asked on the beat thread itself, as it begins the next one: nobody else writes its counts,
 * so none can move between the wait and the look. And each wait is held to what it was given, whatever this test has
 * switched to since. */
static struct {
  int mode;                            /* what the last wait was given (0: nothing that is judged) */
  int64_t until;                       /* when its time came */
  int64_t back;                        /* when it was given its answer */
  uint32_t early, failed, at_its_time; /* the counts as it began */
} last;

/* the waits, by what they were given: counted as that, or wrongly. A 0 "before its time" is counted as at its time
 * where that has come as the thread looks at the clock: some waits begin microseconds before their beat. A thread that
 * naps after such a wait, or was given it more than a millisecond early, had looked before that time */
static long as_given[5], wrongly[5], time_had_come;

static void judge_the_last(void) {
  const uint32_t early = W(w_early) - last.early, failed = W(w_failed) - last.failed;
  const uint32_t at_its_time = W(w_timeout) - last.at_its_time;
  const int err = GIVES[last.mode].err, once = early + failed + at_its_time == 1;
  if (once && (err ? failed == 1 && W(w_errno) == err : early == 1))
    MDJ_PLNET_INC(as_given[last.mode]);
  else if (once && !err && at_its_time == 1 && !napped && last.until - last.back <= 1000 && mdj_now_us() >= last.until)
    MDJ_PLNET_INC(time_had_come);
  else
    MDJ_PLNET_INC(wrongly[last.mode]);
}

static void begins_a_wait(int mode, int64_t until) {
  if (last.mode)
    judge_the_last();
  napped = 0;
  last.mode = mode;
  last.until = until;
  last.back = mdj_now_us();
  last.early = W(w_early);
  last.failed = W(w_failed);
  last.at_its_time = W(w_timeout);
}
#else
#define begins_a_wait(mode, until) ((void)(until))
#endif

static int test_select(int nfds, fd_set *rd, struct timeval *tv, int64_t until) {
  const int mode = MDJ_LOAD(sel_mode);
  __atomic_add_fetch(&sel_calls, 1, __ATOMIC_RELAXED);
  begins_a_wait(mode, until);
  if (!mode)
    return select(nfds, rd, 0, 0, tv);
  errno = GIVES[mode].err;
  return errno ? -1 : 0;
}

#include "beat_thread.h"

enum { BA = 53000, BB = 54000 };

static int64_t cpu_us(mdj_plnet_t *n) {
  clockid_t c;
  struct timespec t;
  if (!n->have_th || pthread_getcpuclockid(n->th, &c) || clock_gettime(c, &t))
    return -1;
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static long calls(void) {
  return MDJ_LOAD(sel_calls) + MDJ_LOAD(ppoll_calls);
}

/* idle for ms, and until the thread has gone into its wait so often (half a minute at most, for a busy machine wakes it
 * late): its CPU time over it (us) and its waits (calls of select and ppoll). How long that was, in ms */
static int idle(mdj_plnet_t *n, int ms, long least, int64_t *cpu, long *nw) {
  int64_t c0 = cpu_us(n), t0 = mdj_now_us();
  long w0 = calls();
  usleep((useconds_t)ms * 1000);
  while (calls() - w0 < least && mdj_now_us() - t0 < 30000000)
    usleep(1000);
  *cpu = cpu_us(n) - c0;
  *nw = calls() - w0;
  return (int)((mdj_now_us() - t0) / 1000);
}

/* [8]: neither the wait nor the nap after it waits */
static void no_nap(void) {
  printf(
      "[8] the wait fails at once, and so does the nap after it (no kernel is known to do that; ppoll was not either)\n");
  /* the thread of [7] is gone, and the next one's counts begin at 0 */
  begins_a_wait(0, 0);
  /* it sleeps in the real wait until this test wakes it */
  MDJ_STORE(sel_mode, 0);
  MDJ_STORE(sched_pretend, 1);
  MDJ_STORE(sched_gave_up_at, -1);
  if (mdj_plnet_open(&A, BA, BB) || mdj_plnet_start_beats(&A)) {
    CHECK(0, "the thread starts");
    return;
  }
  for (int i = 0; i < 1000 && !MDJ_LOAD(A.rt); i++)
    usleep(1000);
  CHECK(MDJ_LOAD(A.rt) == 1 && MDJ_LOAD(sched_last) == SCHED_FIFO,
        "it runs in front of the main loop (as far as it knows)");
  long before = MDJ_LOAD(sel_calls);
  int64_t t0 = mdj_now_us(), c0 = cpu_us(&A);
  MDJ_STORE(nap_mode, 1);
  MDJ_STORE(sel_mode, 1);
  mdj_plnet_beat_post(&A, 0, 0, 0); /* (a cancel wakes it from the wait it sleeps in) */
  /* (by the processor time that it takes: so long it would keep the others from running) */
  while (!MDJ_LOAD(A.gave_up) && cpu_us(&A) - c0 < 2000000 && mdj_now_us() - t0 < 60000000)
    usleep(200);
  int64_t took = cpu_us(&A) - c0;
  long looks = MDJ_LOAD(sched_gave_up_at) - before;
  CHECK(MDJ_LOAD(A.gave_up) == 1 && MDJ_LOAD(sched_last) == SCHED_OTHER && took < 300000,
        "it gives the priority up by itself: an ordinary thread after %.1f ms", took / 1000.0);
  CHECK(looks > 250 && looks <= 310, "... after %ld looks that did not wait", looks);
  MDJ_STORE(nap_mode, 0);
  mdj_plnet_close(&A);
  MDJ_STORE(sel_mode, 0);
  MDJ_STORE(sched_pretend, 0);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "--no-timing"))
    timing = 0;
  int64_t cpu, med, worst;
  long nw;
  int posts;
  CHECK(mdj_plnet_open(&A, BA, BB) == 0 && mdj_plnet_open(&B, BB, BA) == 0, "A on %d-%d sends to B on %d-%d", BA,
        BA + 2, BB, BB + 2);
  MDJ_STORE(A.bcast, 0x7f000001u);
  MDJ_STORE(B.bcast, 0x7f000001u);
  CHECK(mdj_plnet_start_beats(&A) == 0 && cpu_us(&A) >= 0, "the beat thread starts, its CPU clock readable");
  usleep(50000);
  printf("  (its priority here: %s)\n", MDJ_LOAD(sched_refused) ? "an ordinary thread's: this run may have no other"
                                                                : "SCHED_FIFO 45, as on the unit");
  printf("[1] the box's kernel: ppoll fails at once with ENOSYS (2.6.31's ARM table), select works\n");
  idle(&A, 300, 0, &cpu, &nw);
  CHECK(
      cpu < 15000 && nw <= 3,
      "idle 300 ms, nothing posted: the thread sleeps (%lld us of CPU, %ld wait call(s); spinning on ppoll's failure it took the whole 300 ms)",
      (long long)cpu, nw);
  CHECK(MDJ_LOAD(ppoll_calls) == 0, "... and never calls ppoll, which the box's kernel lacks (%ld calls)",
        MDJ_LOAD(ppoll_calls));
  {
    int64_t c0 = cpu_us(&A), t0 = mdj_now_us();
    int got = beats_from_their_times(&A, &B, 10, 20000, 1000, &med, &worst, &posts);
    int64_t c = cpu_us(&A) - c0, el = mdj_now_us() - t0;
    TCHECK(got == 10 && med < 1000 && worst < 5000,
           "10 beats posted 20-29 ms ahead: %d arrived, median %lld us, worst %lld us from their times", got,
           (long long)med, (long long)worst);
    CHECK(got == 10 && c * 10 < el, "... the thread slept between them: %lld us of CPU in %lld us", (long long)c,
          (long long)el);
  }
#ifdef MDJ_PLNET_WAIT_COUNTS
  CHECK(
      W(w_post) >= 10 && W(w_timeout) + MDJ_LOAD(A.seen_late) >= 10 && (int)W(w_timeout) <= posts && W(w_early) == 0 &&
          W(w_failed) == 0,
      "its waits, by why they ended: %u by a post (each post wakes it), %u at their time (one a beat), %u early, %u failed",
      W(w_post), W(w_timeout), W(w_early), W(w_failed));
#else
  CHECK(0, "its waits are counted by why they ended (this mdj_plnet.h counts nothing)");
#endif
  for (int mode = 1; mode < 5; mode++) {
    printf("[%d] the wait itself returns at once: %s\n", mode + 1, GIVES[mode].what);
    MDJ_STORE(sel_mode, mode);
    /* (a cancel wakes it from the real wait it sleeps in) */
    mdj_plnet_beat_post(&A, 0, 0, 0);
    usleep(20000);
    const int ms = idle(&A, 300, 50, &cpu, &nw);
    CHECK(
        cpu < 250 * ms && nw >= 50 && nw * 10 <= 16 * ms,
        "idle %d ms: the thread still sleeps between looks (%lld us of CPU, %ld looks: about one a millisecond, never a loop on the immediate return)",
        ms, (long long)cpu, nw);
    int got = beats_from_their_times(&A, &B, 5, 20000, 1000, &med, &worst, &posts);
    TCHECK(got == 5 && med < 1500 && worst < 5000,
           "5 beats posted 20-24 ms ahead: %d arrived, median %lld us, worst %lld us from their times", got,
           (long long)med, (long long)worst);
#ifdef MDJ_PLNET_WAIT_COUNTS
    const long right = MDJ_LOAD(as_given[mode]), wrong = MDJ_LOAD(wrongly[mode]);
    if (GIVES[mode].err)
      CHECK(right > 50 && !wrong, "counted as failed, the error kept (%s): %ld; wrongly: %ld",
            strerror(GIVES[mode].err), right, wrong);
    else
      CHECK(right > 50 && !wrong, "counted as early: %ld; as at their time, which had come by then: %ld; wrongly: %ld",
            right, MDJ_LOAD(time_had_come), wrong);
#else
    CHECK(0, "counted by why it ended (this mdj_plnet.h counts nothing)");
#endif
  }
  printf("[6] the real wait again\n");
  MDJ_STORE(sel_mode, 0);
  mdj_plnet_beat_post(&A, 0, 0, 0);
  usleep(20000);
  idle(&A, 300, 0, &cpu, &nw);
  CHECK(cpu < 15000 && nw <= 3, "idle 300 ms: asleep in the wait again (%lld us of CPU, %ld wait call(s))",
        (long long)cpu, nw);
  {
    int got = beats_from_their_times(&A, &B, 5, 20000, 1000, &med, &worst, &posts);
    TCHECK(got == 5 && med < 1000 && worst < 5000, "5 beats: %d arrived, median %lld us, worst %lld us", got,
           (long long)med, (long long)worst);
  }
  CHECK(MDJ_LOAD(A.rt) == 1 && MDJ_LOAD(A.gave_up) == 0,
        "through all of that it kept its priority: a wait that fails and a nap that sleeps are no loop");
  printf("[7] close while the wait fails: the thread is joined at once\n");
  MDJ_STORE(sel_mode, 1);
  mdj_plnet_beat_post(&A, 0, 0, 0);
  usleep(20000);
  {
    int64_t t0 = mdj_now_us();
    mdj_plnet_close(&A);
    int64_t d = mdj_now_us() - t0;
    CHECK(!A.have_th && A.wake[0] < 0, "closed");
    WALL_CHECK(d < 100000, "... in %lld us", (long long)d);
  }
  mdj_plnet_close(&B);
  no_nap();
  say_thrown_away();
  return verdict();
}
