/* stack_paint.h — how deep each of the player's stacks really goes (Addendum 54; verify.sh §8, under qemu-arm). Built
 * into a test copy of mdj_player.c ALONE with -include (each translation unit would get its own copy): every thread
 * mdj_thread_start() starts gets a 1 MiB stack painted 0xA5 (MDJ_THREAD_CREATE, the hook in mdj_thread.h), and a
 * constructor paints 512 KiB of the main stack below its frame. At exit one line reports, per stack, the deepest byte
 * that is no longer paint:
 *   stack: main 80304 B, mdj_link_server#0 20192 B, app_link_job#1 2792 B (the box gives each thread 256 KiB)
 * In the sim the decoder and the deck render run on the main thread (the sim pumps them), so "main" bounds the decoder
 * and audio threads' paths too. The painted stacks are never unmapped, so a thread that has ended still reports. */
#ifndef MDJ_STACK_PAINT_H
#define MDJ_STACK_PAINT_H
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1 /* as mdj_player.c's first line: this header's libc includes come first (-include) */
#endif
#include <pthread.h>
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SP_THREAD (1u << 20)
#define SP_MAIN   (1u << 19)
#define SP_PAINT  0xA5

static struct {
  const char *name;
  uint8_t *lo;
} sp_thr[32];

static int sp_n;
static uint8_t *volatile sp_main_lo;

static size_t sp_depth(const volatile uint8_t *lo, size_t sz) {
  size_t i = 0;
  while (i < sz && lo[i] == SP_PAINT)
    i++;
  return sz - i;
}

static int sp_create(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg, const char *name) {
  (void)attr;
  uint8_t *m = (uint8_t *)mmap(0, SP_THREAD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED)
    return 11;
  memset(m, SP_PAINT, SP_THREAD);
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstack(&a, m, SP_THREAD);
  int r = pthread_create(t, &a, fn, arg);
  pthread_attr_destroy(&a);
  if (!r && sp_n < 32) {
    sp_thr[sp_n].name = name;
    sp_thr[sp_n].lo = m;
    sp_n++;
  }
  return r;
}

#define MDJ_THREAD_CREATE(t, attr, fn, arg, name) sp_create(t, attr, fn, arg, name)

static void sp_report(void) {
  fprintf(stderr, "stack: main %zu B", sp_main_lo ? sp_depth(sp_main_lo, SP_MAIN) : (size_t)0);
  for (int i = 0; i < sp_n; i++)
    fprintf(stderr, ", %s#%d %zu B", sp_thr[i].name, i, sp_depth(sp_thr[i].lo, SP_THREAD));
  /* (no "<n> B" in this tail: verify.sh reads every "<n> B" as a depth) */
  fprintf(stderr, " (the box gives each thread 256 KiB)\n");
}

__attribute__((constructor, noinline)) static void sp_paint_main(void) {
  uint8_t big[SP_MAIN];
  memset(big, SP_PAINT, sizeof big);
  __asm__ volatile("" ::"r"(big) : "memory");
  sp_main_lo = big;
  atexit(sp_report);
}
#endif
