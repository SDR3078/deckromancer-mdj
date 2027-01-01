/* mdj_plnet.h — the Pro DJ Link sockets, ports 50000, 50001 and 50002 on the LINK interface: when each datagram came,
 * and the thread that sends our beats on time.
 *
 * Receive: the main loop reads the sockets, which are non-blocking (mdj_plnet_rx). A follower places the master's beat
 * at the moment its packet ARRIVED, not when the main loop got round to reading it: that can be several ms later, while
 * a frame is drawn. The moment is the kernel's stamp (SO_TIMESTAMPNS, in CLOCK_REALTIME), turned into our
 * CLOCK_MONOTONIC with the offset between the two, read at the same moment. Where the kernel gives no stamp, the time
 * of the read is used, and counted (ts_missing).
 *
 * musl asks for the time64 option first (SO_TIMESTAMPNS_NEW, Linux 5.1). The unit's 2.6.31 refuses it, and musl falls
 * back to the old one (Linux 2.6.22) and converts its stamps for us. (tests/plnet_test.c takes that path on the build
 * machine's kernel, with MDJ_PLNET_TEST_OLD_TS in a 32-bit musl build. qemu-user has neither option: the read times are
 * used there.)
 *
 * Send: the main loop sends everything but the beats. For the CDJs that follow us the arrival of a beat packet IS the
 * beat, so it must leave when our beat is heard. The main loop works that moment out a few ms ahead and posts the
 * packet (mdj_plnet_beat_post). The beat thread waits for that moment and broadcasts it.
 *   - A newer post replaces one that has not gone yet (a seek, a tempo change). It wakes the thread at once through a
 *     pipe, so one that is due earlier is not held back. A post with no time cancels.
 *   - A beat more than 20 ms late is dropped: a wrong beat is worse than none.
 *   - Each post swaps a claim word (its sequence), and the thread takes a post by a compare-and-swap of that word just
 *     before it sends or drops it. So no post is taken that a later one has replaced, and the post that replaces a
 *     taken one says so: the main loop never counts a beat that went out as replaced.
 *
 * The wait: select on the pipe, with the time left (mdj_plnet_wait). With high-resolution timers that wakes within
 * microseconds. On a kernel without them (clock_getres says so: one tick, 10 ms at HZ=100) it wakes on a tick. The
 * thread then sleeps to one tick before the beat and reads the clock in a loop for the rest (spin_us, at most 10 ms a
 * beat). The log says at the start which it is (app_prolink.h).
 *
 * Not ppoll: the unit's 2.6.31 ARM kernel has none. Its sys_call_table sends 336 (ppoll), 335 (pselect6) and 346
 * (epoll_pwait) to sys_ni_syscall, for ARM got them in 2.6.32. musl's ppoll would return ENOSYS at once, and a thread
 * that goes round on that takes ~60 % of the CPU. select is the old _newselect (142). Each wait ends for one counted
 * reason: a post (a byte in the pipe), the timeout (its time), early (neither) or failed (-1, its errno kept). After an
 * early or a failed one the thread sleeps for up to 1 ms (nanosleep, 162), so it never goes round on a call that does
 * not wait. The counts are in the minute's line about the beat thread (app_prolink.h). FINDINGS Addendum 75
 *
 * Its priority: SCHED_FIFO 45 (MDJ_BEAT_PRIO), after the audio thread and before the main loop, which may be drawing a
 * frame for 28 ms. An ordinary thread waits for that, and then 15-18 % of the unit's beats leave more than 2 ms late.
 * With coarse timers it is an ordinary thread, for it reads the clock in a loop then. What it may do at that priority,
 * and why it cannot starve the player: SAFETY D5, D7. FINDINGS Addendum 100 §5
 *
 * The mailbox: one writer (the main loop), one reader (the thread), and a sequence word that is odd while the writer is
 * in it. That is a seqlock in C11's terms, without fences. The writer stores the odd sequence, then every word with
 * release (each one orders the odd sequence before it), then the even sequence with release. The reader loads the
 * sequence with acquire, every word with acquire (each one orders the second load of the sequence after it), then the
 * sequence again. A word that the writer has touched shows the odd or a later sequence, so a torn copy is read again.
 * That is right on any number of cores, and ThreadSanitizer can check it, for it knows acquire and release but no
 * fences.
 *
 * The ARMv5 has no atomic instruction: each of these is a call into the player's __sync helpers, which src/atomics_mt.c
 * makes atomic through the kernel's __kuser_cmpxchg (atomics.c's are not). That makes some 30 a post, two posts a
 * second. The 64-bit time travels as two 32-bit halves.
 *
 * Nothing here is persistent; nothing is written but sockets and the pipe. Tests and the sim put the three ports
 * elsewhere. */
#ifndef MDJ_PLNET_H
#define MDJ_PLNET_H
#ifndef _GNU_SOURCE
#error "mdj_plnet.h needs _GNU_SOURCE defined before the first system include"
#endif
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include <sys/resource.h>
#include <sched.h>
#include <poll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../common/mdj_thread.h"
#include "../common/mdj_now.h" /* mdj_now_us */
#include "../common/mdj_net.h" /* mdj_net_addr, mdj_net_nowait */
#include "mdj_prolink.h"

#define MDJ_PLNET_INC(x)    MDJ_STORE(x, MDJ_LOAD(x) + 1) /* single writer: a load and a store, not an atomic RMW */
#define MDJ_PLNET_ACQ(x)    __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define MDJ_PLNET_REL(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
/* the beat thread's SCHED_FIFO priority: between the 1 ms reader's 40 and the audio thread's 50 */
#define MDJ_BEAT_PRIO       45
/* the waits that did not wait are counted over this time. */
#define MDJ_PLNET_IDLE_US   100000
/* ... Each is followed by a nap of 1 ms, so at most 100 fit. When there are more than these, the naps do not sleep
 * either, and the thread gives its priority up (mdj_plnet_guard) */
#define MDJ_PLNET_IDLE_MOST 300
#define MDJ_PLNET_BEATMAX   0x60
#define MDJ_PLNET_LATE_US   20000 /* later than this: dropped */

typedef struct {
  /* our three ports: base+0..2 (50000..); where we send: dst_base+k (the same, but in tests) */
  int fd[3];
  uint16_t base, dst_base;
  /* the broadcast address of the LINK interface (host order; the main loop sets it, the beat thread reads it:
   * MDJ_LOAD/MDJ_STORE) */
  uint32_t bcast;
  uint32_t rx, tx, tx_fail, ts_missing; /* statistics, main loop */
  /* CLOCK_MONOTONIC's resolution; the last stretch of a beat wait read in a loop (0 with fine timers; read by the
   * thread) */
  int64_t res_ns;
  int spin_us;
  /* the beat mailbox (main loop writes, thread reads): seq odd while it is being written */
  uint32_t seq, m_due_lo, m_due_hi, m_len, m_pkt[MDJ_PLNET_BEATMAX / 4];
  /* the post the thread may still send (its sequence), or the one it took (the sequence | 1): a post swaps it, the
   * thread takes a post by a compare-and-swap */
  uint32_t claim;
  int wake[2]; /* a pipe: a byte per post wakes the thread */
  /* statistics, written by the thread (read with MDJ_LOAD) */
  uint32_t beats_sent, beats_late, beats_dropped, late_max_us;
  /* ... and why a beat was late. lat_hist: each beat sent by its lateness, <= 0.5, <= 1, <= 2, <= 5 and > 5 ms.
   * wake_: the waits that ended a beat's sleep, how late each woke against the time it was set for (the beat's time
   * less spin_us): their count, sum and worst. spin_: the clock read in a loop after it (the coarse timers' last
   * stretch), its sum and worst. seen_late: the beats that the thread first saw when their time had passed (posted
   * late, or the thread woken late by the pipe). tid: the thread's id, for the main loop's look at its scheduling
   * (mdj_plnet_sched) */
  uint32_t lat_hist[5], wake_n, wake_sum_us, wake_max_us, spin_sum_us, spin_max_us, seen_late;
  int32_t tid;
  /* ... and how each of the thread's waits ended: woken by a post, at its time, early (nothing to read and the time not
   * reached), failed (-1; w_errno the last errno) */
  uint32_t w_post, w_timeout, w_early, w_failed;
  int32_t w_errno;
  /* its priority: 1 granted, below 0 the refusal's error negated, 0 not asked for (coarse timers) or not yet */
  int32_t rt;
  uint32_t gave_up; /* 1: it gave the priority up again (mdj_plnet_guard) */
  /* the thread's own: its waits that did not wait, since when */
  int64_t idle_from_us;
  uint32_t idle_n;
  pthread_t th;
  int run, have_th;
} mdj_plnet_t;

#define MDJ_PLNET_WAIT_COUNTS 1 /* (the wait counts above are here: tests/beatwait_test.c) */

static inline int64_t mdj_plnet_real_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* CLOCK_MONOTONIC minus CLOCK_REALTIME now: read real, monotonic, real; the pair whose two real readings are closest (a
 * preemption between the readings would shift a single sample by however long it lasted) */
static inline int64_t mdj_plnet_mono_minus_real(void) {
  int64_t best = 0, bw = INT64_MAX;
  for (int i = 0; i < 3; i++) {
    int64_t r1 = mdj_plnet_real_us(), m = mdj_now_us(), r2 = mdj_plnet_real_us();
    if (r2 - r1 < bw) {
      bw = r2 - r1;
      best = m - r1 - (r2 - r1) / 2;
    }
    if (bw <= 20)
      break;
  }
  return best;
}

__attribute__((noinline, unused)) static void mdj_plnet_close(mdj_plnet_t *n) {
  if (n->have_th) {
    MDJ_STORE(n->run, 0);
    if (write(n->wake[1], "q", 1) < 0) {
    }
    pthread_join(n->th, 0);
    n->have_th = 0;
  }
  for (int k = 0; k < 3; k++) {
    if (n->fd[k] >= 0)
      close(n->fd[k]);
    n->fd[k] = -1;
  }
  for (int k = 0; k < 2; k++) {
    if (n->wake[k] >= 0)
      close(n->wake[k]);
    n->wake[k] = -1;
  }
}

/* the three sockets and the pipe; 0, or -1 with errno from the first failure (everything closed again) */
static inline int mdj_plnet_open(mdj_plnet_t *n, uint16_t base, uint16_t dst_base) {
  memset(n, 0, sizeof *n);
  n->fd[0] = n->fd[1] = n->fd[2] = -1;
  n->wake[0] = n->wake[1] = -1;
  n->base = base;
  n->dst_base = dst_base;
  MDJ_STORE(n->bcast, 0xffffffffu);
  for (int k = 0; k < 3; k++) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
      goto fail;
    n->fd[k] = fd;
    /* (no SO_REUSEADDR: on UDP it would let a second program share the port and take our unicast) */
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
#if defined(MDJ_PLNET_TEST_OLD_TS)
    /* tests only: the old option straight away, as musl asks after the box's 2.6.31 refuses the time64 one */
    setsockopt(fd, SOL_SOCKET, 35, &one, sizeof one);
#elif defined(SO_TIMESTAMPNS)
    /* (refused — qemu-user refuses both — the read time is used, counted in ts_missing) */
    setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &one, sizeof one);
#endif
    struct sockaddr_in a = mdj_net_addr(INADDR_ANY, (uint16_t)(base + k));
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0)
      goto fail;
    mdj_net_nowait(fd);
  }
  if (pipe(n->wake) < 0) {
    n->wake[0] = n->wake[1] = -1;
    goto fail;
  }
  for (int k = 0; k < 2; k++)
    mdj_net_nowait(n->wake[k]);
  {
    struct timespec r;
    n->res_ns = clock_getres(CLOCK_MONOTONIC, &r) == 0 ? (int64_t)r.tv_sec * 1000000000 + r.tv_nsec : 0;
    /* coarse timers (no hrtimers): spin the last tick */
    MDJ_STORE(n->spin_us, n->res_ns > 1000000 ? (int)(n->res_ns / 1000 > 10000 ? 10000 : n->res_ns / 1000) : 0);
  }
  return 0;
fail: {
  int e = errno;
  mdj_plnet_close(n);
  errno = e;
}
  return -1;
}

/* one datagram from port base+k, if any: its length (0: none), the sender's IPv4 (host order), its arrival on our
 * monotonic clock */
static inline int mdj_plnet_rx(mdj_plnet_t *n, int k, uint8_t *buf, int cap, uint32_t *src_ip, int64_t *t_us) {
  if (n->fd[k] < 0)
    return 0;
  struct sockaddr_in from;
  struct iovec iov = {buf, (size_t)cap};

  union {
    char b[256];
    struct cmsghdr align;
  } ctl;
  struct msghdr mh;
  memset(&mh, 0, sizeof mh);
  mh.msg_name = &from;
  mh.msg_namelen = sizeof from;
  mh.msg_iov = &iov;
  mh.msg_iovlen = 1;
  mh.msg_control = ctl.b;
  mh.msg_controllen = sizeof ctl.b;
  ssize_t r = recvmsg(n->fd[k], &mh, MSG_DONTWAIT);
  if (r <= 0)
    return 0;
  *src_ip = ntohl(from.sin_addr.s_addr);
  int64_t mono = mdj_now_us();
  *t_us = mono;
  int got = 0;
#ifdef SCM_TIMESTAMPNS
  for (struct cmsghdr *c = CMSG_FIRSTHDR(&mh); c; c = CMSG_NXTHDR(&mh, c))
    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_TIMESTAMPNS &&
        c->cmsg_len >= CMSG_LEN(sizeof(struct timespec))) {
      struct timespec ts;
      memcpy(&ts, CMSG_DATA(c), sizeof ts);
      int64_t real = (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
      /* (a stamp more than 1 s old, or from the future: the realtime clock moved — the read time) */
      int64_t t = real + mdj_plnet_mono_minus_real();
      if (t <= mono + 1000 && mono - t < 1000000) {
        *t_us = t < mono ? t : mono;
        got = 1;
      }
    }
#endif
  if (!got)
    n->ts_missing++;
  n->rx++;
  return (int)r;
}

__attribute__((noinline, unused)) static int mdj_plnet_send(mdj_plnet_t *n, int k, uint32_t ip, const uint8_t *d,
                                                            int len) {
  if (k < 0 || k > 2 || n->fd[k] < 0 || !ip)
    return -1;
  struct sockaddr_in a = mdj_net_addr(ip == 0xffffffffu ? MDJ_LOAD(n->bcast) : ip, (uint16_t)(n->dst_base + k));
  if (sendto(n->fd[k], d, (size_t)len, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a) == (ssize_t)len) {
    n->tx++;
    return 0;
  }
  n->tx_fail++;
  return -1;
}

/* (tests put a select here that fails or returns at once: tests/beatwait_test.c) */
#ifndef MDJ_PLNET_SELECT
#define MDJ_PLNET_SELECT(nfds, rd, tv) select((nfds), (rd), 0, 0, (tv))
#endif
/* the nap, and the kernel's answer to a priority asked for: tests put their own there too (tests/beatwait_test.c,
 * plnet_test.c) */
#ifndef MDJ_PLNET_NAP
#define MDJ_PLNET_NAP(ts) nanosleep((ts), 0)
#endif
#ifndef MDJ_PLNET_SETSCHED
#define MDJ_PLNET_SETSCHED(policy, sp) pthread_setschedparam(pthread_self(), (policy), (sp))
#endif
/* the thread asks for its priority, once, as it starts. Refused (a run without root), it goes on as an ordinary thread;
 * the main loop says so */
static inline void mdj_plnet_ask_prio(mdj_plnet_t *n) {
  /* coarse timers: up to 10 ms a beat in a loop on the clock, which only an ordinary thread may */
  if (MDJ_LOAD(n->spin_us))
    return;
  struct sched_param sp;
  memset(&sp, 0, sizeof sp);
  sp.sched_priority = MDJ_BEAT_PRIO;
  int e = MDJ_PLNET_SETSCHED(SCHED_FIFO, &sp);
  MDJ_STORE(n->rt, e ? -e : 1);
}

/* after a wait that did not wait, and its nap. At this priority a nap that does not sleep either would leave the thread
 * going round in front of everything but the sound, so it counts these, and when there are more than naps allow it is
 * an ordinary thread again, for the rest of the run */
static inline void mdj_plnet_guard(mdj_plnet_t *n) {
  int64_t now = mdj_now_us();
  if (now - n->idle_from_us > MDJ_PLNET_IDLE_US) {
    n->idle_from_us = now;
    n->idle_n = 0;
  }
  n->idle_n++;
  if (n->idle_n <= MDJ_PLNET_IDLE_MOST || MDJ_LOAD(n->rt) != 1 || MDJ_LOAD(n->gave_up))
    return;
  struct sched_param sp;
  memset(&sp, 0, sizeof sp);
  MDJ_PLNET_SETSCHED(SCHED_OTHER, &sp);
  MDJ_STORE(n->gave_up, 1);
}

/* the thread's wait: up to `us` microseconds (-1: until woken), and back early when the pipe has a byte (drained here).
 * Each end is counted by its reason. A wait that ended neither by a post nor at its time (failed, or back before the
 * time with nothing to read) is followed by a sleep of up to 1 ms, whatever the call returned. So the caller looks
 * again about once a millisecond at most */
static inline void mdj_plnet_wait(mdj_plnet_t *n, int64_t us) {
  int64_t until = us >= 0 ? mdj_now_us() + us : INT64_MAX;
  int fd = n->wake[0], r = -1, e = EBADF;
  if (fd >= 0 && fd < FD_SETSIZE) {
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(fd, &rd);
    struct timeval tv, *tp = 0;
    if (us >= 0) {
      tv.tv_sec = (time_t)(us / 1000000);
      tv.tv_usec = (suseconds_t)(us % 1000000);
      tp = &tv;
    }
    errno = 0;
    r = MDJ_PLNET_SELECT(fd + 1, &rd, tp);
    e = errno;
  }
  if (r > 0) {
    char drain[64];
    int got = 0;
    while (read(fd, drain, sizeof drain) > 0)
      got = 1;
    /* woken by a post */
    if (got) {
      MDJ_PLNET_INC(n->w_post);
      return;
    }
  } else if (r == 0 && mdj_now_us() >= until) {
    /* its time came */
    MDJ_PLNET_INC(n->w_timeout);
    return;
  }
  if (r < 0) {
    MDJ_PLNET_INC(n->w_failed);
    MDJ_STORE(n->w_errno, (int32_t)e);
  } else
    MDJ_PLNET_INC(n->w_early);
  /* a failed or early end: sleep a little anyway */
  int64_t left = until - mdj_now_us();
  if (left > 1000)
    left = 1000;
  if (left > 0) {
    struct timespec ts = {0, (long)(left * 1000)};
    MDJ_PLNET_NAP(&ts);
  }
  mdj_plnet_guard(n);
}

/* copy the mailbox as of sequence s1, which was loaded with acquire: 1 if it held still meanwhile */
static inline int mdj_plnet_box_read(mdj_plnet_t *n, uint32_t s1, uint8_t *pkt, int *len, int64_t *due) {
  uint32_t l = MDJ_PLNET_ACQ(n->m_len), lo = MDJ_PLNET_ACQ(n->m_due_lo), hi = MDJ_PLNET_ACQ(n->m_due_hi);
  uint32_t w[MDJ_PLNET_BEATMAX / 4];
  if (l > MDJ_PLNET_BEATMAX)
    l = 0;
  for (uint32_t i = 0; i < (l + 3) / 4; i++)
    w[i] = MDJ_PLNET_ACQ(n->m_pkt[i]);
  if (MDJ_LOAD(n->seq) != s1)
    return 0;
  if (l)
    memcpy(pkt, w, l);
  *len = (int)l;
  *due = (int64_t)(((uint64_t)hi << 32) | lo);
  return 1;
}

/* the thread takes post s1 just before it sends or drops it: 0 when a later post has replaced it (the claim word) */
static inline int mdj_plnet_take(mdj_plnet_t *n, uint32_t s1) {
  uint32_t open = s1;
  return __atomic_compare_exchange_n(&n->claim, &open, s1 | 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

/* (the thread's statistics: one writer, a load and a store each, no lock) */
static inline void mdj_plnet_stat(uint32_t *sum, uint32_t *max, int64_t v) {
  if (v < 0)
    v = 0;
  MDJ_STORE(*sum, MDJ_LOAD(*sum) + (uint32_t)v);
  if (v > (int64_t)MDJ_LOAD(*max))
    MDJ_STORE(*max, (uint32_t)v);
}

/* the beat thread */
static void *mdj_plnet_beat_thread(void *arg) {
  mdj_plnet_t *n = arg;
  uint32_t done = 0;
  MDJ_STORE(n->tid, (int32_t)syscall(SYS_gettid)); /* (mdj_plnet_sched asks the kernel about this thread) */
  mdj_plnet_ask_prio(n);
  while (MDJ_LOAD(n->run)) {
    uint32_t s1 = MDJ_PLNET_ACQ(n->seq);
    /* the main loop is writing it: a moment */
    if (s1 & 1) {
      mdj_plnet_wait(n, 1000);
      continue;
    }
    /* nothing new: sleep until a post */
    if (s1 == done) {
      mdj_plnet_wait(n, -1);
      continue;
    }
    uint8_t pkt[MDJ_PLNET_BEATMAX];
    int len = 0;
    int64_t due = 0;
    /* rewritten while copied: again */
    if (!mdj_plnet_box_read(n, s1, pkt, &len, &due))
      continue;
    done = s1;
    /* a cancel */
    if (!due || len <= 0)
      continue;
    /* (never posted that far ahead: a clock mix-up) */
    int64_t now = mdj_now_us(), seen = now;
    if (due - now > 200000) {
      if (mdj_plnet_take(n, s1))
        MDJ_PLNET_INC(n->beats_dropped);
      continue;
    }
    int moved = 0, waited = 0, spin = MDJ_LOAD(n->spin_us);
    /* sleep to the beat's time, less the last stretch with coarse timers; a newer post ends it, and that one is next */
    while (!moved && (now = mdj_now_us()) < due - spin) {
      waited = 1;
      mdj_plnet_wait(n, due - spin - now);
      if (MDJ_LOAD(n->seq) != s1 || !MDJ_LOAD(n->run))
        moved = 1;
    }
    int64_t woke = now; /* (the clock as the wait ended: at or past due - spin) */
    /* coarse timers: the last stretch read off the clock */
    while (!moved && spin && (now = mdj_now_us()) < due) {
      if (MDJ_LOAD(n->seq) != s1)
        moved = 1;
    }
    if (moved)
      continue;
    int64_t spun = now - woke;
    /* replaced or cancelled since: not ours */
    if (!mdj_plnet_take(n, s1))
      continue;
    now = mdj_now_us();
    int64_t late = now - due;
    if (late > MDJ_PLNET_LATE_US) {
      MDJ_PLNET_INC(n->beats_dropped);
      continue;
    }
    struct sockaddr_in a = mdj_net_addr(MDJ_LOAD(n->bcast), (uint16_t)(n->dst_base + 1));
    if (sendto(n->fd[1], pkt, (size_t)len, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a) == (ssize_t)len) {
      MDJ_PLNET_INC(n->beats_sent);
      if (late > 2000)
        MDJ_PLNET_INC(n->beats_late);
      if (late > (int64_t)MDJ_LOAD(n->late_max_us))
        MDJ_STORE(n->late_max_us, (uint32_t)late);
      MDJ_PLNET_INC(n->lat_hist[late <= 500 ? 0 : late <= 1000 ? 1 : late <= 2000 ? 2 : late <= 5000 ? 3 : 4]);
      if (waited) {
        MDJ_PLNET_INC(n->wake_n);
        mdj_plnet_stat(&n->wake_sum_us, &n->wake_max_us, woke - (due - spin));
      }
      mdj_plnet_stat(&n->spin_sum_us, &n->spin_max_us, spun);
      if (seen > due)
        MDJ_PLNET_INC(n->seen_late);
    } else
      MDJ_PLNET_INC(n->beats_dropped);
  }
  return 0;
}

/* the beat thread's scheduling as the kernel reports it for that thread (main loop: pthread_getschedparam asks for its
 * policy and priority, getpriority its nice value, by its id): 0, or -1 while it is not running */
static inline int mdj_plnet_sched(mdj_plnet_t *n, int *policy, int *prio, int *nice) {
  int tid = MDJ_LOAD(n->tid);
  struct sched_param sp;
  memset(&sp, 0, sizeof sp);
  if (!n->have_th || tid <= 0 || pthread_getschedparam(n->th, policy, &sp))
    return -1;
  *prio = sp.sched_priority;
  errno = 0;
  *nice = getpriority(PRIO_PROCESS, (id_t)tid);
  if (errno)
    *nice = 99;
  return 0;
}

static inline int mdj_plnet_start_beats(mdj_plnet_t *n) {
  if (n->have_th)
    return 0;
  if (n->wake[0] < 0 || n->fd[1] < 0) {
    errno = EBADF;
    return -1;
  }
  MDJ_STORE(n->run, 1);
  int r = mdj_thread_start(&n->th, mdj_plnet_beat_thread, n);
  if (r) {
    MDJ_STORE(n->run, 0);
    errno = r;
    return -1;
  }
  n->have_th = 1;
  return 0;
}

/* post the next beat (main loop only): it goes out at due_us (our monotonic clock); due_us 0 cancels a pending one.
 * Returns 1 when the post this one replaces had already been taken by the thread (sent, or dropped as late): that beat
 * is gone, whatever this post says */
static inline int mdj_plnet_beat_post(mdj_plnet_t *n, const uint8_t *pkt, int len, int64_t due_us) {
  if (len < 0 || len > MDJ_PLNET_BEATMAX)
    return 0;
  uint32_t w[MDJ_PLNET_BEATMAX / 4];
  memset(w, 0, sizeof w);
  if (len > 0 && pkt)
    memcpy(w, pkt, (size_t)len);
  /* the old post can no longer be taken */
  uint32_t s = MDJ_LOAD(n->seq), was = __atomic_exchange_n(&n->claim, s + 2, __ATOMIC_ACQ_REL);
  MDJ_STORE(n->seq, s + 1); /* odd: being written */
  for (int i = 0; i < (len + 3) / 4; i++)
    MDJ_PLNET_REL(n->m_pkt[i], w[i]);
  MDJ_PLNET_REL(n->m_len, (uint32_t)len);
  MDJ_PLNET_REL(n->m_due_lo, (uint32_t)(uint64_t)due_us);
  MDJ_PLNET_REL(n->m_due_hi, (uint32_t)((uint64_t)due_us >> 32));
  MDJ_PLNET_REL(n->seq, s + 2); /* even: whole */
  if (n->wake[1] >= 0 && write(n->wake[1], "b", 1) < 0) {
  }
  return was == (s | 1u);
}
#endif
