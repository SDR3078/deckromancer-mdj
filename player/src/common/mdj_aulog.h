/* mdj_aulog.h — the audio thread's lines for the log: a ring that the main loop empties, for that thread never prints
 * itself (SAFETY D5).
 *
 * Why: a print would make the audio thread wait for a slower one. musl locks a FILE at each call once the process has a
 * second thread, and that lock has no priority inheritance (src/stdio/vfprintf.c FLOCK, src/stdio/__lockfile.c: a
 * compare-and-swap, then FUTEX_WAIT). The main loop prints to stderr too. Pushed aside in the middle of a print, it
 * would hold the audio thread up for as long as it is off the one CPU.
 *
 * How: the audio thread formats its line into a slot with vsnprintf, which takes no lock, allocates nothing and makes
 * no system call (musl's src/stdio/vsnprintf.c works on a FILE on the stack). It publishes the slot by moving the head.
 * The main loop takes the lines once a pass, writes them to stderr, and frees each slot by moving the tail. One
 * producer and one consumer: each index has one writer, so there is no lock and no atomic read-modify-write, which this
 * ARMv5 does not have. A full ring makes nobody wait: the line is dropped and counted, and the main loop says how many.
 * A line longer than a slot is cut, and keeps its newline.
 *
 *   mdj_aulog_vput(l, fmt, ap)   the audio thread: one line; 0, or -1 when the ring is full
 *   mdj_aulog_take(l, out)       the main loop: every line there is goes to out, and the count of the dropped ones when
 *                                it moved; how many lines it wrote
 *   mdj_aulog_crash(l, fd)       the crash handler, after the mute (mdj_crash_flush in app_audio.h): the lines nobody
 *                                has taken yet, with write(2) alone
 * tests/aulog_test.c; FINDINGS Addendum 82 §3 */
#ifndef MDJ_AULOG_H
#define MDJ_AULOG_H
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include "mdj_thread.h" /* MDJ_LOAD, MDJ_STORE */

/* a power of two: the lines on their way (the audio thread makes a few a second at most) */
#define MDJ_AULOG_SLOTS 16u
#define MDJ_AULOG_LEN   256u /* bytes of a line, with its NUL (the longest, the latency's summary, has some 150) */

typedef struct {
  uint32_t head, tail, dropped;
  char line[MDJ_AULOG_SLOTS][MDJ_AULOG_LEN];
  uint32_t dropped_said;
} mdj_aulog_t;

__attribute__((format(printf, 2, 0), unused)) static int mdj_aulog_vput(mdj_aulog_t *l, const char *fmt, va_list ap) {
  uint32_t head = MDJ_LOAD(l->head), tail = __atomic_load_n(&l->tail, __ATOMIC_ACQUIRE);
  if (head - tail >= MDJ_AULOG_SLOTS) {
    MDJ_STORE(l->dropped, MDJ_LOAD(l->dropped) + 1);
    return -1;
  }
  char *s = l->line[head & (MDJ_AULOG_SLOTS - 1)];
  int n = vsnprintf(s, MDJ_AULOG_LEN, fmt, ap);
  /* cut: the newline kept */
  if (n < 0)
    s[0] = 0;
  else if ((unsigned)n >= MDJ_AULOG_LEN) {
    s[MDJ_AULOG_LEN - 2] = '\n';
    s[MDJ_AULOG_LEN - 1] = 0;
  }
  __atomic_store_n(&l->head, head + 1, __ATOMIC_RELEASE);
  return 0;
}

__attribute__((unused)) static int mdj_aulog_take(mdj_aulog_t *l, FILE *out) {
  uint32_t tail = MDJ_LOAD(l->tail), head = __atomic_load_n(&l->head, __ATOMIC_ACQUIRE);
  int n = 0;
  for (; tail != head; tail++, n++) {
    fputs(l->line[tail & (MDJ_AULOG_SLOTS - 1)], out);
    __atomic_store_n(&l->tail, tail + 1, __ATOMIC_RELEASE);
  }
  uint32_t d = MDJ_LOAD(l->dropped);
  if (d != l->dropped_said) {
    fprintf(out, "audio: %u line(s) of the audio thread's log dropped (the main loop did not take them in time)\n",
            d - l->dropped_said);
    l->dropped_said = d;
  }
  return n;
}

/* (for any thread at any point: it moves nothing, takes no lock and allocates nothing. A line that the main loop was
 * writing may come twice, one that the audio thread was formatting does not come) */
__attribute__((unused)) static void mdj_aulog_crash(const mdj_aulog_t *l, int fd) {
  uint32_t head = __atomic_load_n(&l->head, __ATOMIC_ACQUIRE), tail = __atomic_load_n(&l->tail, __ATOMIC_ACQUIRE);
  /* the ring makes no such state: its memory was written over */
  if (head - tail > MDJ_AULOG_SLOTS)
    return;
  for (; tail != head; tail++) {
    const char *s = l->line[tail & (MDJ_AULOG_SLOTS - 1)];
    size_t n = 0;
    while (n < MDJ_AULOG_LEN && s[n])
      n++;
    while (n) {
      ssize_t w = write(fd, s, n);
      if (w <= 0)
        return;
      s += w;
      n -= (size_t)w;
    }
  }
}
#endif
