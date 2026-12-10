/* probe_tick_shim.c — an LD_PRELOAD library for a host build of onbox/mdj_probe.c (tests/probe_tick_test.py): the
 * unit's sched_yield(), and, for the tests of the probe's watchdog, a call that never returns and a shorter alarm.
 *
 * The unit's first report (an MDJ-900 on the stock 6.10 kernel, 2026-11-07) has the probe stopped by its own 30 s
 * watchdog in ring_barrier, whose two waits then called sched_yield(). The model (not measured on the unit): that
 * kernel's scheduler clock moves in 10 ms ticks (HZ=100; every time stamp in its dmesg is a multiple of 10 ms), and
 * 2.6.31's CFS sched_yield() only brings the yielding task's run time up to date, which stands still between ticks, so
 * a yielding task that is first in line is picked again until the next tick charges it. On the uniprocessor every
 * yield-based wait then holds the CPU until the next tick, and the other thread runs only after it; in the ring's
 * ping-pong each wait starts just after a tick, so it lasts a whole one: about 10 ms a handoff, about 40 s for the
 * 4000 handoffs of the 2000 rounds the ring had then (500 since Sander's decision of 2026-11-13: about 10 s).
 * With this library loaded, sched_yield() spends 10 ms of the calling thread's own CPU time (CLOCK_THREAD_CPUTIME_ID)
 * and then yields. The test runs the probe on ONE CPU (the ARM926 is a uniprocessor), so two waiting threads' ticks
 * cannot overlap, as they cannot on the unit. Nothing else changes unless asked: nanosleep, usleep and the rest are the
 * host's own (the unit's sleeps end on time: it runs high-resolution timers, and its probe measured them).
 *   MDJ_TICK_LOG=FILE    a line when loaded (with the number of CPUs the process may run on), one per sched_yield()
 *   MDJ_TICK_STALL=NAME  uname, pthread_create or socket never returns: a hang in that check, for the watchdog
 *   MDJ_TICK_ALARM=S     alarm() arms S seconds instead of what the probe asks (30): keeps the stall runs short
 *   gcc -O2 -Wall -Wextra -Werror -shared -fPIC -o probe_tick.so probe_tick_shim.c -ldl */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

static int g_log = -1;
static void say(const char *s) { if (g_log >= 0) { ssize_t w = write(g_log, s, strlen(s)); (void)w; } }

__attribute__((constructor)) static void tick_init(void) {
  const char *f = getenv("MDJ_TICK_LOG");
  if (f) g_log = open(f, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
  cpu_set_t s; char b[96];
  int n = sched_getaffinity(0, sizeof s, &s) == 0 ? CPU_COUNT(&s) : -1;
  snprintf(b, sizeof b, "tick model loaded: pid %d, %d CPU(s) to run on\n", (int)getpid(), n);
  say(b);
}

static long long cpu_ns(void) {
  struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1000000000LL + t.tv_nsec;
}

int sched_yield(void) {
  long long t0 = cpu_ns();
  while (cpu_ns() - t0 < 10000000LL) { }        /* one of the unit's 10 ms ticks, on the CPU */
  say("sched_yield: 10 ms of CPU\n");
  return (int)syscall(SYS_sched_yield);
}

static void stall(const char *name) {           /* MDJ_TICK_STALL=name: this call never returns */
  const char *s = getenv("MDJ_TICK_STALL");
  if (!s || strcmp(s, name) != 0) return;
  say("stall: "); say(name); say("\n");
  for (;;) pause();                             /* the probe's SIGALRM handler ends the process */
}

int uname(struct utsname *u) {
  stall("uname");
  int (*real)(struct utsname *) = (int (*)(struct utsname *))dlsym(RTLD_NEXT, "uname");
  return real(u);
}

int pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
  stall("pthread_create");
  int (*real)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *) =
    (int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *))dlsym(RTLD_NEXT, "pthread_create");
  return real(t, a, f, arg);
}

int socket(int domain, int type, int protocol) {
  stall("socket");
  int (*real)(int, int, int) = (int (*)(int, int, int))dlsym(RTLD_NEXT, "socket");
  return real(domain, type, protocol);
}

unsigned alarm(unsigned seconds) {
  const char *s = getenv("MDJ_TICK_ALARM");
  unsigned (*real)(unsigned) = (unsigned (*)(unsigned))dlsym(RTLD_NEXT, "alarm");
  return real(s ? (unsigned)atoi(s) : seconds);
}
