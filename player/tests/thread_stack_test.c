/* thread_stack_test.c — a thread of the player's has the stack of mdj_thread.h, not the library's default, because
 * every page of it is locked in RAM on the unit (SAFETY D4). The thread itself asks how large its stack is, so it does
 * not matter how the start is written: a second size set after the first, or attributes that are not passed on, fail
 * here and passed the check of the source (source.thread_starts; the review of release A63's fix round, its note 6).
 *
 *   thread_stack_test
 *
 *   [1] a thread started with mdj_thread_start, and one with mdj_job_start: at least MDJ_THREAD_STACK, at most 64 KiB
 *       more (what the C library adds of its own: its thread record, whole pages)
 *   [2] the library's own default is outside that range, so [1] would notice it
 *
 * On the host, as a 32-bit binary and as ARMv5 under qemu-arm (the last two with musl, as on the unit). FINDINGS
 * Addendum 101. */
#define _GNU_SOURCE 1
#include <stdio.h>
#include "common/mdj_job.h"
#include "check.h"

#define LIBRARY_SHARE (64 * 1024)
#define KIB(bytes)    ((unsigned long)(bytes) / 1024)

/* the size of the calling thread's stack, 0 when it cannot be read */
static size_t own_stack(void) {
  pthread_attr_t attributes;
  void *address;
  size_t bytes = 0;
  if (pthread_getattr_np(pthread_self(), &attributes) != 0)
    return 0;
  if (pthread_attr_getstack(&attributes, &address, &bytes) != 0)
    bytes = 0;
  pthread_attr_destroy(&attributes);
  return bytes;
}

static void *measure(void *result) {
  *(size_t *)result = own_stack();
  return 0;
}

static int as_wanted(size_t bytes) {
  return bytes >= MDJ_THREAD_STACK && bytes <= MDJ_THREAD_STACK + LIBRARY_SHARE;
}

int main(void) {
  pthread_t thread;
  mdj_job_t job = {0};
  size_t started = 0, worked = 0, library = 0;

  if (mdj_thread_start(&thread, measure, &started) == 0)
    pthread_join(thread, 0);
  CHECK(as_wanted(started), "[1] a thread started with mdj_thread_start has its own stack's size: %lu KiB",
        KIB(started));
  mdj_job_start(&job, measure, &worked);
  mdj_job_join(&job);
  CHECK(as_wanted(worked), "[1] a job's thread too: %lu KiB", KIB(worked));

  if (pthread_create(&thread, 0, measure, &library) == 0)
    pthread_join(thread, 0);
  CHECK(library != 0 && !as_wanted(library), "[2] the library's default is another: %lu KiB", KIB(library));

  if (fails)
    return verdict();
  printf("THREAD STACK TEST PASSED\n"); /* verify.sh asks for this line */
  return 0;
}
