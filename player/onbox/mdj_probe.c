/* mdj_probe — "does a binary from our toolchain actually run on the real box?" (FINDINGS Addendum 40).
 *
 * Every ARM test so far ran under qemu-arm-static, which uses THIS machine's modern kernel. The box runs
 * Linux 2.6.31 (2009) on an ARM926EJ-S, and musl-static binaries lean on things qemu never exercises on an
 * old kernel: the ARMv5 kuser helper page (its cmpxchg, on which the player's atomic helpers in src/atomics_mt.c
 * loop, and its thread-pointer, cmpxchg and barrier helpers, which musl's own code calls on this core), SCHED_FIFO for
 * the audio thread, CLOCK_MONOTONIC, sub-ms nanosleep, pthreads. This binary exercises exactly those, prints one line
 * per check, and exits 0 (so the instrument image's logger can run it and keep going).
 * It opens NO control or flash device and starts no audio — safe to run while the stock app owns the hardware.
 *
 * It is NOT the player; it is a representative of the player's startup-critical syscalls, built with the same
 * toolchain and flags and linked with the player's own atomics_mt.c (Sander's decision, 2026-11-13). If it runs and
 * every line says OK, the player will at least start on the box. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sched.h>
#include <signal.h>
#include <pthread.h>
#include <sys/utsname.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <netinet/in.h>

static int fails = 0, warns = 0;
static void okf(int ok, const char *name, const char *fmt, ...) {
  char d[256]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
  printf("PROBE %-22s %s   %s\n", name, ok ? "OK  " : "FAIL", d); if (!ok) fails++;
}
static void warnf(const char *name, const char *fmt, ...) {
  char d[256]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
  printf("PROBE %-22s WARN  %s\n", name, d); warns++;
}

/* ring_barrier has the shape of a ring's handoff: the worker fills a buffer, then publishes an index with a release
 * store; the reader's acquire load of the index sees both. The two are the player's own (RING_ACQ and RING_REL below, as
 * src/mdj_outclock.h's MDJ_OC_ACQ and MDJ_OC_REL: Sander's decision at the ninth review's triage, 2026-11-13; before it
 * the handoff was __sync_synchronize, a call of the kernel's barrier helper, 0xffff0fa0, which the player never makes).
 * On ARMv5 the compiler makes the acquire load a call of __sync_val_compare_and_swap_4(p, 0, 0) and the release store one
 * of __sync_lock_test_and_set_4(p, v), as in the player; this probe links the player's atomics_mt.c (Sander's decision,
 * 2026-11-13; before it, atomics.c, a plain load, compare and store), where the exchange loops on the kernel's
 * compare-and-swap helper (0xffff0fc0) and the compare-and-swap calls it only when the word holds what it expects (for an
 * acquire load, 0), returning what it read otherwise: so each thread's release store calls the helper every round, and
 * the other thread's acquire loads read what it stored. So the check shows that a second thread starts and runs, which on
 * this core needs the kernel's helper page (musl calls it), that the player's acquire and release helpers return in both
 * threads, every round, the kernel's compare-and-swap among them, and that the 500 rounds complete, each buffer whole; on
 * one core it cannot show that they order anything, nor that the helper is atomic against a preemption inside it (the
 * kernel then restarts it). Its line gives the time the test took, from CLOCK_MONOTONIC (Sander's decision at the ninth
 * review's triage, 2026-11-13), so that a report measures the margin below. */
/* The ARM926 is a UNIPROCESSOR: a bare busy-wait handoff only progresses when the spinner's timeslice runs out, so
 * each wait sleeps 1 ms and the other thread runs. The waits used to sched_yield(), expected to cost one context
 * switch a handoff and the ring's 2000 rounds then "well under a second" there. On the unit (an MDJ-900 on the stock
 * 6.10 kernel, its first report, 2026-11-07) the probe printed nothing after its nanosleep line until the 30 s watchdog
 * stopped it. The model (not measured): that kernel's scheduler clock moves in 10 ms ticks (HZ=100; every dmesg time is
 * a multiple of 10 ms), and 2.6.31's CFS yield only brings the yielder's run time up to date, which stands still
 * between ticks, so a yielder that is first in line runs on until the tick: about 10 ms a handoff, 40 s for the 4000
 * handoffs of those 2000 rounds (tests/probe_tick_test.py runs this model). A sleep gives the CPU away at once, and the
 * unit's sleeps end on time (high-resolution timers: a 5 ms nanosleep slept 5157 us, a 2 ms usleep 2.197 ms), so a 1 ms
 * wait costs about 1.2 ms there: the 500 rounds about 0.6 s, twice that if every round waited twice. Were its wake-ups
 * tick-bound after all, about 10 ms a wait, the 500 rounds would take about 5 s, 10 s at two waits a round, under the
 * 30 s watchdog, where 2000 would take 20 to 40 s: for that margin RING_ROUNDS went from 2000 to 500 (Sander's decision,
 * 2026-11-13). The watchdog (alarm) still ends the probe if anything hangs, so it can never wedge the instrument logger
 * that runs it (Addendum 41); its line names the check it stopped. */
#define RING_ROUNDS 500
#define STR_(x) #x
#define STR(x) STR_(x)
#define RING_ACQ(x)   __atomic_load_n(&(x),__ATOMIC_ACQUIRE)        /* the player's acquire load (MDJ_OC_ACQ) */
#define RING_REL(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)   /* ... and its release store (MDJ_OC_REL) */
static const struct timespec ring_nap = {0, 1000000};   /* each wait of the handshake: 1 ms */
static uint32_t g_req, g_ack;   /* consumer asks for round r (g_req), producer answers (g_ack): only through RING_ACQ/REL */
static uint32_t g_buf[256];
static void *ring_thread(void *a) {
  (void)a;
  uint32_t r = 0;
  while (r < RING_ROUNDS) {
    while (RING_ACQ(g_req) == r) nanosleep(&ring_nap, 0);   /* wait for the next request */
    r = RING_ACQ(g_req);
    for (int i = 0; i < 256; i++) g_buf[i] = r;     /* produce the whole buffer */
    RING_REL(g_ack, r);                              /* publish: the buffer is written before it */
  }
  return 0;
}

/* the watchdog's line names the check it stopped (g_check, set as each check starts) and, in ring_barrier, the rounds
 * done (g_rounds). The handler reads only those two sig_atomic_t words and calls only write(2) and _exit(2), so it is
 * async-signal-safe in whichever thread the alarm lands. */
enum { AT_START, AT_UNAME, AT_CLOCK, AT_NANOSLEEP, AT_RING, AT_FIFO, AT_MMAP, AT_SOCKETS, AT_MALLOC, AT_SUMMARY };
static const char *const at_name[] = { "startup", "uname", "clock_monotonic", "nanosleep", "ring_barrier", "sched_fifo",
                                       "mmap", "sockets", "malloc_2mb", "summary" };
static volatile sig_atomic_t g_check = AT_START, g_rounds;
static size_t put(char *m, size_t n, const char *s) { while (*s && n < 256) m[n++] = *s++; return n; }
static void on_alarm(int sig) {
  char m[256], d[12]; size_t n = 0; int k = 0, c = g_check; unsigned v = (unsigned)g_rounds;
  (void)sig;
  n = put(m, n, "PROBE watchdog               FAIL   the probe took longer than 30 s (a hang) in ");
  n = put(m, n, c >= AT_START && c <= AT_SUMMARY ? at_name[c] : "?");
  if (c == AT_RING) {
    do d[k++] = (char)('0' + v % 10); while ((v /= 10) != 0);
    n = put(m, n, ", ");
    while (k > 0 && n < 256) m[n++] = d[--k];
    n = put(m, n, " of " STR(RING_ROUNDS) " rounds done");
  }
  n = put(m, n, " — stopped\n== mdj_probe done: watchdog ==\n");
  ssize_t w = write(1, m, n); (void)w; _exit(0);
}

int main(void) {
  setvbuf(stdout, 0, _IONBF, 0);
  signal(SIGALRM, on_alarm); alarm(30);                 /* never wedge the logger that runs us */
  printf("== mdj_probe: does our toolchain's output run on this kernel? ==\n");

  g_check = AT_UNAME;
  struct utsname u;
  if (uname(&u) == 0) okf(1, "uname", "%s %s %s", u.sysname, u.release, u.machine);
  else okf(0, "uname", "errno %d", errno);

  /* CLOCK_MONOTONIC: the player's whole clock (now_us). Must be present and advance. */
  g_check = AT_CLOCK;
  struct timespec t0, t1;
  int c0 = clock_gettime(CLOCK_MONOTONIC, &t0);
  usleep(2000);  /* the player's main-loop tick */
  int c1 = clock_gettime(CLOCK_MONOTONIC, &t1);
  long long dns = c0 == 0 && c1 == 0 ? ((long long)(t1.tv_sec - t0.tv_sec) * 1000000000LL + (t1.tv_nsec - t0.tv_nsec)) : -1;
  okf(c0 == 0 && c1 == 0 && dns > 0, "clock_monotonic", "dt=%lld ns over a 2 ms usleep", dns);

  /* a real sub-100ms nanosleep resolution check (the audio pump sleeps 2 ms) */
  g_check = AT_NANOSLEEP;
  struct timespec s0, s1; clock_gettime(CLOCK_MONOTONIC, &s0);
  struct timespec req = {0, 5000000}; nanosleep(&req, 0); clock_gettime(CLOCK_MONOTONIC, &s1);
  long long slept = (long long)(s1.tv_sec - s0.tv_sec) * 1000000000LL + (s1.tv_nsec - s0.tv_nsec);
  if (slept >= 4000000 && slept <= 50000000) okf(1, "nanosleep", "asked 5 ms, slept %lld us", slept / 1000);
  else warnf("nanosleep", "asked 5 ms, slept %lld us (coarse timer; the pump tolerates it)", slept / 1000);

  /* the lockstep producer/consumer handshake (ring_thread, above): the player's acquire loads and release stores, whose
   * release stores call the kernel's compare-and-swap helper on ARMv5 (atomics_mt.c), in both threads every round, so
   * it checks the second thread, that helper and the 500 rounds; its line gives the time from before the thread starts
   * to its join */
  g_check = AT_RING;
  g_req = 0; g_ack = 0; memset(g_buf, 0, sizeof g_buf);
  struct timespec r0, r1; int k0 = clock_gettime(CLOCK_MONOTONIC, &r0);
  pthread_t th;
  int pc = pthread_create(&th, 0, ring_thread, 0);
  if (pc == 0) {
    int torn = 0, done = 0;
    for (uint32_t r = 1; r <= RING_ROUNDS; r++) {
      RING_REL(g_req, r);                                     /* request round r */
      while (RING_ACQ(g_ack) != r) nanosleep(&ring_nap, 0);   /* wait for the producer: then its buffer is written */
      for (int i = 0; i < 256; i++) if (g_buf[i] != r) { torn = (int)r; break; }
      if (torn) break;
      done = (int)r; g_rounds = done;                   /* for the watchdog's line */
    }
    if (torn) {   /* say so at once; then ask for the last round: the producer answers it and returns, so the join does too */
      okf(0, "ring_barrier", "torn buffer in round %d of %d", torn, RING_ROUNDS);
      RING_REL(g_req, RING_ROUNDS);
    }
    pthread_join(th, 0);
    int k1 = clock_gettime(CLOCK_MONOTONIC, &r1);   /* the time in ms; -1 if the clock could not be read */
    long long rms = k0 == 0 && k1 == 0 ? ((long long)(r1.tv_sec - r0.tv_sec) * 1000000000LL + (r1.tv_nsec - r0.tv_nsec)) / 1000000 : -1;
    if (!torn) okf(done == RING_ROUNDS, "ring_barrier", "%d lockstep acquire/release handshakes, no torn buffer, in %lld ms", done, rms);
  } else okf(0, "ring_barrier", "pthread_create errno %d", pc);

  /* SCHED_FIFO: the audio thread runs at SCHED_FIFO prio 50. On the box this needs CONFIG_RT and privilege.
   * A failure here is NOT fatal — the player still runs, just without a real-time audio thread — so WARN.
   * pthread_setschedparam returns the kernel's answer: 0 is SCHED_FIFO prio 50 accepted. The image's build cannot read
   * the policy back, on any kernel, the unit's too: zig's C library, musl, makes sched_getscheduler a stub that fails
   * without a syscall, so there an accepted request WARNs, and its line says so (Sander's decision, 2026-11-13; it put
   * the failed readback on qemu before). A glibc build (verify.sh's host leg) reads the policy back. */
  g_check = AT_FIFO;
  struct sched_param sp; memset(&sp, 0, sizeof sp); sp.sched_priority = 50;
  int rf = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
  if (rf == 0) {
    int pol = sched_getscheduler(0);                 /* musl's: a stub, -1 (ENOSYS) without a syscall */
    if (pol == SCHED_FIFO) okf(1, "sched_fifo", "SCHED_FIFO prio 50 accepted and confirmed");
    else warnf("sched_fifo", "kernel accepted SCHED_FIFO prio 50; policy can't be read back (sched_getscheduler=%d: a stub in the C library)", pol);
    struct sched_param z = {0}; pthread_setschedparam(pthread_self(), SCHED_OTHER, &z);
  } else warnf("sched_fifo", "denied (errno %d): the audio thread would run SCHED_OTHER — xruns possible under load", rf);

  /* mmap: the framebuffer path mmaps; just prove anonymous mmap + mprotect work */
  g_check = AT_MMAP;
  void *m = mmap(0, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m != MAP_FAILED) { memset(m, 0xA5, 65536); int pr = mprotect(m, 65536, PROT_READ); okf(pr == 0 && ((uint8_t *)m)[0] == 0xA5, "mmap", "64 KB anon rw, mprotect ro"); munmap(m, 65536); }
  else okf(0, "mmap", "errno %d", errno);

  /* sockets: mdj_netd opens TCP + a broadcast UDP socket */
  g_check = AT_SOCKETS;
  int st = socket(AF_INET, SOCK_STREAM, 0), su = socket(AF_INET, SOCK_DGRAM, 0);
  okf(st >= 0 && su >= 0, "sockets", "tcp fd %d, udp fd %d", st, su);
  if (st >= 0) close(st);
  if (su >= 0) close(su);

  /* a large malloc + touch (the PCM window is ~10 MB; the loader mmaps the pdb). Prove the allocator on this libc/kernel.
   * The volatile pointer makes the allocation escape, so the compiler cannot remove it, as it removed the 12 MB one this
   * replaces, whose line said OK without allocating (Addendum 44 §1). 2 MiB: the stock app runs beside the probe. One
   * byte per 4 KiB page is written, the pages are read back into a sum, and the sum is checked before free. */
  g_check = AT_MALLOC;
  size_t n = 2u << 20; unsigned char *volatile p = malloc(n);
  if (p) {
    unsigned sum = 0;
    for (size_t i = 0; i < n; i += 4096) p[i] = 1;
    for (size_t i = 0; i < n; i += 4096) sum += p[i];
    okf(sum == n / 4096, "malloc_2mb", "allocated %zu MiB, a byte in each of its %zu pages written and read back (sum %u)", n >> 20, n / 4096, sum);
    free(p);
  } else okf(0, "malloc_2mb", "malloc(%zu) failed", n);

  g_check = AT_SUMMARY;
  printf("== mdj_probe done: %d fail, %d warn ==\n", fails, warns);
  return 0;  /* always 0: the logger runs this and must continue; read the report, not the exit code */
}
