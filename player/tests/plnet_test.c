/* plnet_test — the Pro DJ Link sockets and the beat thread (mdj_plnet.h, Addendum 55) on the loopback interface: kernel
 * receive times, and beats that leave at the time they were posted for — replaced by an earlier one at once, cancelled,
 * dropped when too late, sent at once when a little late, and on time on the coarse-timer path too. Two instances in
 * one process: A's ports 51000-51002 send to B's 52000-52002. The thread's statistics of why a beat was late (the first
 * unit's 8 of 20 later than 2 ms, FINDINGS Addendum 60): every beat sent in the lateness histogram, a beat seen only
 * past its time counted so and not as a wait, the waits and the clock read in a loop on the coarse-timer path; and its
 * scheduling as the kernel reports it for that thread (a nice value set on the thread's id from outside is read back).
 * Since test player 6l (FINDINGS Addendum 100 §5) the thread asks for SCHED_FIFO 45: [2] has it from the kernel where
 * this run may have it (root), [4] from this test's stand-in for the call, granted and refused, and not asked at all
 * with coarse timers; and in every part, once it has asked, it makes no allocator call, no stdio call and takes no lock
 * (SAFETY D5): each such name in what the thread runs is counted here. Also built with -fsanitize=thread by the gate:
 * the mailbox between the main loop and the beat thread is race-free with no suppression.
 *   usage: plnet_test [--no-timing]   (--no-timing: the times are printed, not checked — the ThreadSanitizer build,
 *                                     slowed down, looks for races) */
#define _GNU_SOURCE 1
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
/* what a beat thread may not call, counted on that thread from the moment it has asked for its priority (its start,
 * before that, frees a block) */
static __thread int t_up;
static int t_ups, t_calls;
static char t_first[32];

static void t_seen(const char *name) {
  if (!t_up)
    return;
  if (!__atomic_fetch_add(&t_calls, 1, __ATOMIC_ACQ_REL))
    memccpy(t_first, name, 0, sizeof t_first - 1);
}

#define malloc(n)             (t_seen("malloc"), malloc(n))
#define calloc(n, s)          (t_seen("calloc"), calloc(n, s))
#define realloc(p, n)         (t_seen("realloc"), realloc(p, n))
#define free(p)               (t_seen("free"), free(p))
#define printf(...)           (t_seen("printf"), printf(__VA_ARGS__))
#define fprintf(...)          (t_seen("fprintf"), fprintf(__VA_ARGS__))
#define perror(s)             (t_seen("perror"), perror(s))
#define puts(s)               (t_seen("puts"), puts(s))
#define fputs(s, f)           (t_seen("fputs"), fputs(s, f))
#define fwrite(p, s, n, f)    (t_seen("fwrite"), fwrite(p, s, n, f))
#define snprintf(...)         (t_seen("snprintf"), snprintf(__VA_ARGS__))
#define pthread_mutex_lock(m) (t_seen("pthread_mutex_lock"), pthread_mutex_lock(m))
#include "common/mdj_thread.h"

/* the kernel's answer to a priority asked for: its own, or this test's */
enum { T_KERNEL = 0, T_GRANT, T_REFUSE };

static int t_answer, t_asked, t_asked_policy, t_asked_prio;

static int t_setsched(int policy, const struct sched_param *sp) {
  MDJ_STORE(t_asked_policy, policy);
  MDJ_STORE(t_asked_prio, sp->sched_priority);
  int answer = MDJ_LOAD(t_answer);
  int e = answer == T_KERNEL ? pthread_setschedparam(pthread_self(), policy, sp) : answer == T_REFUSE ? EPERM : 0;
  __atomic_fetch_add(&t_asked, 1, __ATOMIC_ACQ_REL);
  __atomic_fetch_add(&t_ups, 1, __ATOMIC_ACQ_REL);
  t_up = 1;
  return e;
}

#define MDJ_PLNET_SETSCHED(policy, sp) t_setsched(policy, sp)
#include "dj/mdj_plnet.h"
#include "beat_thread.h"

enum { BA = 51000, BB = 52000 };

static uint32_t hist_sum(mdj_plnet_t *n) {
  uint32_t s = 0;
  for (int i = 0; i < 5; i++)
    s += MDJ_LOAD(n->lat_hist[i]);
  return s;
}

/* may this run have a real-time priority at all? asked on a thread of its own, as the player's threads do */
static void *t_try(void *got) {
  struct sched_param sp;
  memset(&sp, 0, sizeof sp);
  sp.sched_priority = MDJ_BEAT_PRIO;
  *(int *)got = (pthread_setschedparam)(pthread_self(), SCHED_FIFO, &sp);
  return 0;
}

static int t_kernel_refuses(void) {
  pthread_t th;
  int e = EAGAIN;
  if (pthread_create(&th, 0, t_try, &e) == 0)
    pthread_join(th, 0);
  return e;
}

/* the thread's answer is in (it asks as it starts) */
static int t_rt(mdj_plnet_t *n) {
  for (int i = 0; i < 2000 && !MDJ_LOAD(n->rt); i++)
    usleep(1000);
  return MDJ_LOAD(n->rt);
}

/* [4]: a thread started with this answer to its request, and with coarse timers or not */
static void t_priority(int answer, int coarse, int want_rt, const char *what) {
  mdj_plnet_t A, B;
  int64_t median = 0, worst = 0;
  int posts;
  MDJ_STORE(t_answer, answer);
  __atomic_store_n(&t_asked, 0, __ATOMIC_RELEASE);
  if (mdj_plnet_open(&A, BA, BB) || mdj_plnet_open(&B, BB, BA)) {
    CHECK(0, "%s: the sockets", what);
    return;
  }
  MDJ_STORE(A.bcast, 0x7f000001u);
  if (coarse)
    MDJ_STORE(A.spin_us, 3000);
  int started = mdj_plnet_start_beats(&A);
  int got = beats_from_their_times(&A, &B, 3, 20000, 0, &median, &worst, &posts);
  int rt = coarse ? MDJ_LOAD(A.rt) : t_rt(&A);
  int asked = __atomic_load_n(&t_asked, __ATOMIC_ACQUIRE);
  mdj_plnet_close(&A);
  mdj_plnet_close(&B);
  if (coarse)
    CHECK(started == 0 && !asked && rt == 0, "%s: not asked for (%d times), it stays an ordinary thread", what, asked);
  else
    CHECK(started == 0 && asked == 1 && MDJ_LOAD(t_asked_policy) == SCHED_FIFO && MDJ_LOAD(t_asked_prio) == 45 &&
              rt == want_rt,
          "%s: SCHED_FIFO 45 asked for once, the answer kept for the main loop to say (%d)", what, rt);
  TCHECK(got == 3 && median < 1500,
         "... and its beats leave at their times all the same: %d of 3, %lld us from them at the middle", got,
         (long long)median);
}

int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "--no-timing"))
    timing = 0;
  int refused = t_kernel_refuses();
  mdj_plnet_t A, B;
  uint8_t o[MDJ_PL_MAXPKT], in[MDJ_PL_MAXPKT], in2[MDJ_PL_MAXPKT];
  int64_t t;
  printf("[1] the sockets: three ports each, a datagram across with the kernel's receive time\n");
  CHECK(mdj_plnet_open(&A, BA, BB) == 0 && mdj_plnet_open(&B, BB, BA) == 0, "A on %d-%d, B on %d-%d", BA, BA + 2, BB,
        BB + 2);
  MDJ_STORE(A.bcast, 0x7f000001u);
  MDJ_STORE(B.bcast, 0x7f000001u);
  {
    mdj_plnet_t C;
    errno = 0;
    int r = mdj_plnet_open(&C, BB, BA);
    int e = errno;
    if (r == 0)
      mdj_plnet_close(&C);
    CHECK(
        r < 0 && e == EADDRINUSE && C.fd[0] < 0 && C.fd[1] < 0 && C.fd[2] < 0 && C.wake[0] < 0,
        "a second program on B's ports is refused (EADDRINUSE: no port sharing, which would hand it our unicast) and leaves nothing open");
  }
  /* a warm-up: the kernel turns receive stamping on through a deferred switch, and a datagram that beats it is stamped
   * when read */
  int n = mdj_pl_enc_hello(o, "plnet test");
  {
    uint32_t ip;
    mdj_plnet_send(&A, 2, 0x7f000001u, o, n);
    usleep(100000);
    mdj_plnet_rx(&B, 2, in, sizeof in, &ip, &t);
  }
  int64_t t0 = mdj_now_us();
  CHECK(mdj_plnet_send(&A, 2, 0x7f000001u, o, n) == 0, "A sends to B's status port");
  usleep(20000);
  int64_t read_at = mdj_now_us();
  uint32_t ip = 0;
  int r = mdj_plnet_rx(&B, 2, in, sizeof in, &ip, &t);
  CHECK(r == n && !memcmp(in, o, (size_t)n) && ip == 0x7f000001u, "B reads it whole, from 127.0.0.1");
  TCHECK(
      B.ts_missing == 0 && t >= t0 && t < read_at - 15000,
      "its time is the kernel's receive time (%lld us after the send, %lld us before the read 20 ms later), not the read's",
      (long long)(t - t0), (long long)(read_at - t));
  CHECK(mdj_plnet_rx(&B, 2, in, sizeof in, &ip, &t) == 0, "nothing more to read");
  printf("[2] the beat thread: a beat leaves at the time it was posted for (timer resolution %lld ns, spin %d us)\n",
         (long long)A.res_ns, A.spin_us);
  CHECK(mdj_plnet_start_beats(&A) == 0, "the thread starts (through mdj_thread_start)");
  uint32_t h0[5];
  for (int i = 0; i < 5; i++)
    h0[i] = MDJ_LOAD(A.lat_hist[i]);
  {
    int64_t median, worst;
    int posts;
    const int got = beats_from_their_times(&A, &B, 10, 20000, 1000, &median, &worst, &posts);
    TCHECK(got == 10 && median < 1000 && worst < 5000,
           "10 beats posted 20-29 ms ahead: %d arrived, median %lld us, worst %lld us from their times", got,
           (long long)median, (long long)worst);
    uint32_t h[5], sent = MDJ_LOAD(A.beats_sent), waits = MDJ_LOAD(A.wake_n), seen = MDJ_LOAD(A.seen_late);
    for (int i = 0; i < 5; i++)
      h[i] = MDJ_LOAD(A.lat_hist[i]) - h0[i];
    CHECK(h[0] + h[1] + h[2] + h[3] + h[4] == sent && sent >= 10,
          "the lateness histogram holds every beat sent: %u/%u/%u/%u/%u (<= 0.5/1/2/5/> 5 ms), %u sent", h[0], h[1],
          h[2], h[3], h[4], sent);
    /* (the thread reads the clock before it sends, the other side is told the time behind it) */
    CHECK(h[2] + h[3] + h[4] <= past_1ms && h[4] <= past_5ms,
          "... none in it later than it arrived: past 1 ms %u of %u, past 5 ms %u of %u", h[2] + h[3] + h[4], past_1ms,
          h[4], past_5ms);
    /* (kept waiting for 19 ms it can come only past the beat's time) */
    CHECK(waits == sent || (kept_most > 19000 && waits > 0 && waits + seen == sent),
          "each slept until its time: %u waits (%u seen past it), woken %u us late on average, at most %u", waits, seen,
          waits ? MDJ_LOAD(A.wake_sum_us) / waits : 0, MDJ_LOAD(A.wake_max_us));
  }
  {
    int posts = 0;
    n = beat(o, 1);
    mdj_plnet_beat_post(&A, o, n, mdj_now_us() + 80000);
    usleep(10000);
    const int64_t d = beat_from_its_time(&A, &B, 2, 20000, &posts);
    const int k2 = wait_rx(&B, 1, in2, &t0, 100);
    TCHECK(
        d >= 0 && d < 5000 && k2 == 0,
        "a beat for +80 ms replaced by one for +30 ms: the second arrives at +30 ms (%lld us from it: not held back to +80 ms), the first never",
        (long long)d);
  }
  {
    /* (again where the cancel itself came too late, and the beat had gone) */
    int gone = 1;
    for (int again = 1; again;) {
      const uint32_t before = done_with(&A);
      const int64_t due = mdj_now_us() + 40000;
      n = beat(o, 1);
      mdj_plnet_beat_post(&A, o, n, due);
      usleep(5000);
      gone = mdj_plnet_beat_post(&A, 0, 0, 0);
      again = gone && thrown_away(mdj_now_us() >= due, 0);
      if (gone && until_done_with(&A, before + 1))
        wait_rx(&B, 1, in, &t, 1);
    }
    CHECK(!gone && wait_rx(&B, 1, in, &t, 120) == 0, "a beat cancelled before its time never leaves");
  }
  {
    uint32_t d0 = MDJ_LOAD(A.beats_dropped), before = done_with(&A);
    n = beat(o, 1);
    mdj_plnet_beat_post(&A, o, n, mdj_now_us() - 30000);
    until_done_with(&A, before + 1);
    CHECK(wait_rx(&B, 1, in, &t, 60) == 0 && MDJ_LOAD(A.beats_dropped) == d0 + 1,
          "a beat posted 30 ms after its time is dropped (a wrong beat is worse than none)");
  }
  {
    /* (dropped, that is more than 20 ms late: again, where the machine has kept the thread waiting, or this test. If it
     * has not, the drop is the thread's own doing) */
    uint32_t l0 = 0, s0 = 0, w0 = 0, hs = 0, h4 = 0;
    int64_t own = 0;
    int k = 0;
    for (int i = 0, again = 1; i < 100 && again; i++) {
      const uint32_t before = done_with(&A);
      const int64_t kept = counted(MDJ_LOAD(A.tid)).waited;
      l0 = MDJ_LOAD(A.beats_late), s0 = MDJ_LOAD(A.seen_late), w0 = MDJ_LOAD(A.wake_n), hs = hist_sum(&A);
      h4 = MDJ_LOAD(A.lat_hist[3]) + MDJ_LOAD(A.lat_hist[4]);
      n = beat(o, 1);
      const int64_t due = mdj_now_us() - 5000;
      mdj_plnet_beat_post(&A, o, n, due);
      const int64_t posted = mdj_now_us();
      until_done_with(&A, before + 1);
      const int64_t machines = counted(MDJ_LOAD(A.tid)).waited - kept;
      own = -machines - posted;
      k = wait_rx(&B, 1, in, &t, 60);
      again = !k && thrown_away(posted - due >= 10000, machines >= 10000);
    }
    own = k ? own + t : -1;
    TCHECK(k == n && own < 4000 && MDJ_LOAD(A.beats_late) == l0 + 1,
           "a beat posted 5 ms late goes at once (%lld us after the post; -1: never), counted late", (long long)own);
    CHECK(
        k != n || (MDJ_LOAD(A.seen_late) == s0 + 1 && MDJ_LOAD(A.wake_n) == w0 && hist_sum(&A) == hs + 1 &&
                   MDJ_LOAD(A.lat_hist[3]) + MDJ_LOAD(A.lat_hist[4]) == h4 + 1),
        "... counted as seen only past its time (the post was late, not the thread), not as a wait, and in the histogram past 2 ms");
  }
  {
    /* (the thread reads spin_us after each post: set before posting, between beats) */
    int keep = MDJ_LOAD(A.spin_us);
    MDJ_STORE(A.spin_us, 3000);
    int64_t median, worst;
    int posts;
    uint32_t sp0 = MDJ_LOAD(A.spin_sum_us), w0 = MDJ_LOAD(A.wake_n), s0 = MDJ_LOAD(A.seen_late),
             b0 = MDJ_LOAD(A.beats_sent);
    const int got = beats_from_their_times(&A, &B, 5, 25000, 0, &median, &worst, &posts);
    MDJ_STORE(A.spin_us, keep);
    TCHECK(got == 5 && median < 1000 && worst < 5000,
           "the coarse-timer path (sleep to 3 ms before, then read the clock): %d beats, median %lld us, worst %lld us",
           got, (long long)median, (long long)worst);
    uint32_t sp = MDJ_LOAD(A.spin_sum_us) - sp0;
    const uint32_t waits = MDJ_LOAD(A.wake_n) - w0, seen = MDJ_LOAD(A.seen_late) - s0;
    const uint32_t sent = MDJ_LOAD(A.beats_sent) - b0;
    CHECK(waits == sent || (kept_most > 19000 && waits > 0 && waits + seen <= sent),
          "... each slept to 3 ms before its time (%u waits, %u seen past it)", waits, seen);
    TCHECK(
        sp + kept_in_all >= 5000 && MDJ_LOAD(A.spin_max_us) <= 3000 + 5000 + kept_most,
        "... and read the clock for the rest: %u us in all, at most %u us a beat (3 ms, and more when the thread is preempted while it reads)",
        sp, MDJ_LOAD(A.spin_max_us));
  }
  {
    int posts = 0;
    for (int i = 0; i < 2000; i++) {
      n = beat(o, i & 3);
      mdj_plnet_beat_post(&A, o, n, mdj_now_us() + 150000);
    }
    const int64_t d = beat_from_its_time(&A, &B, 2, 40000, &posts);
    const int k2 = wait_rx(&B, 1, in2, &t0, 200);
    TCHECK(d >= 0 && d < 5000 && k2 == 0,
           "2000 posts in a burst, then the real one: exactly that one leaves, on time (%lld us from it)",
           (long long)d);
  }
  printf(
      "  (beats sent %u, later than 2 ms %u, dropped %u, latest %u us; by lateness <= 0.5/1/2/5/> 5 ms %u/%u/%u/%u/%u, %u seen only past their time; %u waits, %u us late in all, at most %u; the clock read in a loop %u us in all, at most %u)\n",
      MDJ_LOAD(A.beats_sent), MDJ_LOAD(A.beats_late), MDJ_LOAD(A.beats_dropped), MDJ_LOAD(A.late_max_us),
      MDJ_LOAD(A.lat_hist[0]), MDJ_LOAD(A.lat_hist[1]), MDJ_LOAD(A.lat_hist[2]), MDJ_LOAD(A.lat_hist[3]),
      MDJ_LOAD(A.lat_hist[4]), MDJ_LOAD(A.seen_late), MDJ_LOAD(A.wake_n), MDJ_LOAD(A.wake_sum_us),
      MDJ_LOAD(A.wake_max_us), MDJ_LOAD(A.spin_sum_us), MDJ_LOAD(A.spin_max_us));
  CHECK(hist_sum(&A) == MDJ_LOAD(A.beats_sent),
        "every beat sent is in the lateness histogram, once (%u of %u); none dropped there", hist_sum(&A),
        MDJ_LOAD(A.beats_sent));
  {
    int pol = -1, pri = -1, ni = -99;
    int r = mdj_plnet_sched(&A, &pol, &pri, &ni);
    int tid = MDJ_LOAD(A.tid);
    errno = 0;
    int mine = getpriority(PRIO_PROCESS, 0);
    /* CHANGED ON PURPOSE by test player 6l, for a review of its own: until then this check wanted SCHED_OTHER, an
     * ordinary thread (SAFETY D5, D7) */
    int rt = t_rt(&A), up = pol == SCHED_FIFO && pri == 45 && rt == 1,
        down = pol == SCHED_OTHER && pri == 0 && rt == -refused;
    CHECK(
        r == 0 && tid > 0 && tid != (int)getpid() && (refused ? down : up) && ni == mine,
        "the beat thread's scheduling as the kernel reports it: thread %d, policy %d priority %d (%s), nice %d (the main thread's %d)",
        tid, pol, pri,
        refused ? "SCHED_OTHER: this run may have no real-time priority, and the thread knows it"
                : "SCHED_FIFO 45, as it asked",
        ni, mine);
    const int other = mine > 16 ? 19 : mine + 3; /* (above 19 there is none) */
    int set = setpriority(PRIO_PROCESS, (id_t)tid, other);
    int ni2 = -99;
    r = mdj_plnet_sched(&A, &pol, &pri, &ni2);
    errno = 0;
    CHECK(
        set == 0 && r == 0 && ni2 == other && getpriority(PRIO_PROCESS, 0) == mine,
        "its nice value set to %d on its id from outside: read back %d, the main thread's still %d (the kernel's figure for that thread, not the process's)",
        other, ni2, getpriority(PRIO_PROCESS, 0));
  }
  printf("[3] close: the thread is joined, every descriptor closed\n");
  mdj_plnet_close(&A);
  mdj_plnet_close(&B);
  CHECK(!A.have_th && A.fd[0] < 0 && A.fd[1] < 0 && A.fd[2] < 0 && A.wake[0] < 0 && A.wake[1] < 0 && B.fd[0] < 0,
        "closed");
  {
    int pol, pri, ni;
    CHECK(mdj_plnet_sched(&A, &pol, &pri, &ni) == -1, "no thread: its scheduling is not read");
  }
  CHECK(mdj_plnet_open(&A, BA, BB) == 0, "the ports are free again");
  mdj_plnet_close(&A);
  printf("[4] the priority asked for, granted and refused; coarse timers\n");
  t_priority(T_GRANT, 0, 1, "granted");
  t_priority(T_REFUSE, 0, -EPERM, "refused");
  t_priority(T_GRANT, 1, 0, "coarse timers (it reads the clock in a loop before a beat)");
  printf("[5] what it may not do up there (SAFETY D5)\n");
  {
    int calls = __atomic_load_n(&t_calls, __ATOMIC_ACQUIRE), ups = __atomic_load_n(&t_ups, __ATOMIC_ACQUIRE);
    CHECK(ups == 3 && !calls,
          "the %d threads that asked, from then to their end: no allocator call, no stdio call, no lock taken (%d%s%s)",
          ups, calls, calls ? ", the first " : "", t_first);
  }
  say_thrown_away();
  return verdict();
}
