/* job_test.c — mdj_job.h, the one way the player runs work beside its main loop (release A63's second step, its item 5;
 * DECISIONS Q290; FINDINGS Addendum 99 §2.5): the LINK library job and the loader both run through it, each with its
 * own rule (the LINK job refuses a second request while one runs: tests/linkhold_test.c [9]; the loader's newer request
 * wins: tests/loadoff_test.c [4]).
 *
 *   job_test
 *
 *   [1] start: a thread of the job's own, the job BUSY until its last act (mdj_job_done), joined: IDLE, not running,
 *       its result the owner's
 *   [2] cancel: the owner's stop word seen by the job between its steps (it ends early); the next start clears it
 *   [3] no thread (the start refused: the MDJ_THREAD_CREATE hook): mdj_job_start answers 0, the job BUSY and running;
 *       the owner runs it itself (the loader's way, the sim's) or gives it up (the LINK job's way on the unit): either
 *       way joined, IDLE, not running
 *   [4] a hundred jobs one after another (start, busy, cancel, join), as a load after a load: every one joined, none
 *       left BUSY
 * It runs as verify.sh runs it: on the host, under ASan+UBSan, as a 32-bit binary, as ARMv5 under qemu-arm and under
 * ThreadSanitizer (the hand-over of the result through the join, the stop word through the pair: no race). */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <errno.h>
static int jt_refuse; /* the thread start refused (no thread could start) */

static int jt_create(pthread_t *t, const pthread_attr_t *at, void *(*fn)(void *), void *arg) {
  if (jt_refuse)
    return EAGAIN;
  return pthread_create(t, at, fn, arg);
}

#define MDJ_THREAD_CREATE(t, attr, fn, arg, name) jt_create(t, attr, fn, arg)
#include "common/mdj_job.h"
#include "check.h"

/* gate: the job waits for it (MDJ_LOAD), set by the owner */
typedef struct {
  mdj_job_t j;
  int gate, steps, result;
  pthread_t ran_on;
} work_t;

static void *work(void *arg) {
  work_t *w = arg;
  w->ran_on = pthread_self();
  for (w->steps = 0; w->steps < 1000 && !mdj_job_stopped(&w->j); w->steps++) {
    if (!MDJ_LOAD(w->gate)) {
      w->steps--;
      usleep(500);
      continue;
    }
    if (w->steps >= 50)
      break;
  }
  w->result = 42;
  mdj_job_done(&w->j);
  return 0;
}

int main(void) {
  setvbuf(stdout, 0, _IOLBF, 0);
  printf("job_test: mdj_job.h, the one way to run work beside the main loop (release A63's second step)\n");
  /* [1] */
  {
    work_t *w = calloc(1, sizeof *w);
    int s = mdj_job_start(&w->j, work, w);
    int busy = mdj_job_busy(&w->j), run = w->j.running;
    usleep(20000);
    int still = mdj_job_busy(&w->j);
    MDJ_STORE(w->gate, 1);
    for (int i = 0; i < 5000 && mdj_job_busy(&w->j); i++)
      usleep(1000);
    int done = !mdj_job_busy(&w->j);
    mdj_job_join(&w->j);
    CHECK(
        s == 1 && busy && run && still && done && !w->j.running && !w->j.thread &&
            MDJ_LOAD(w->j.state) == MDJ_JOB_IDLE && w->result == 42 && w->steps == 50 &&
            !pthread_equal(w->ran_on, pthread_self()),
        "[1] a job on a thread of its own: BUSY while it runs (%d), DONE at its last act, joined: IDLE, not running, its result the owner's (%d)",
        still, w->result);
    free(w);
  }
  /* [2] */
  {
    work_t *w = calloc(1, sizeof *w);
    mdj_job_start(&w->j, work, w);
    usleep(10000);
    mdj_job_cancel(&w->j);
    for (int i = 0; i < 5000 && mdj_job_busy(&w->j); i++)
      usleep(1000);
    mdj_job_join(&w->j);
    int st1 = w->steps;
    int s = mdj_job_start(&w->j, work, w);
    int cleared = !mdj_job_stopped(&w->j);
    MDJ_STORE(w->gate, 1);
    for (int i = 0; i < 5000 && mdj_job_busy(&w->j); i++)
      usleep(1000);
    mdj_job_join(&w->j);
    CHECK(
        st1 == 0 && s == 1 && cleared && w->steps == 50,
        "[2] the stop word seen by the job between its steps (it ended after %d of 50), and cleared by the next start (that one ran all %d)",
        st1, w->steps);
    free(w);
  }
  /* [3] */
  {
    work_t *w = calloc(1, sizeof *w);
    jt_refuse = 1;
    int s = mdj_job_start(&w->j, work, w);
    int busy = mdj_job_busy(&w->j), run = w->j.running;
    /* (the owner runs it itself: the loader's way) */
    MDJ_STORE(w->gate, 1);
    work(w);
    int done = !mdj_job_busy(&w->j);
    mdj_job_join(&w->j);
    int ok1 = s == 0 && busy && run && done && !w->j.running && MDJ_LOAD(w->j.state) == MDJ_JOB_IDLE &&
              pthread_equal(w->ran_on, pthread_self()) && w->result == 42;
    /* (or gives it up: the LINK job's on the unit) */
    memset(w, 0, sizeof *w);
    s = mdj_job_start(&w->j, work, w);
    mdj_job_join(&w->j);
    int ok2 = s == 0 && !w->j.running && MDJ_LOAD(w->j.state) == MDJ_JOB_IDLE && w->result == 0;
    jt_refuse = 0;
    CHECK(
        ok1 && ok2,
        "[3] no thread could start: mdj_job_start answers 0, the job BUSY and running; run by its owner, or given up: joined, IDLE, not running");
    free(w);
  }
  /* [4] */
  {
    work_t *w = calloc(1, sizeof *w);
    int bad = 0;
    for (int k = 0; k < 100; k++) {
      w->steps = 0;
      w->result = 0;
      MDJ_STORE(w->gate, k & 1);
      if (mdj_job_start(&w->j, work, w) != 1)
        bad++;
      if (k % 3 == 0)
        mdj_job_cancel(&w->j);
      MDJ_STORE(w->gate, 1);
      for (int i = 0; i < 5000 && mdj_job_busy(&w->j); i++)
        usleep(200);
      mdj_job_join(&w->j);
      if (w->j.running || MDJ_LOAD(w->j.state) != MDJ_JOB_IDLE || w->result != 42)
        bad++;
    }
    CHECK(bad == 0,
          "[4] a hundred jobs one after another (a third told to stop): each started, joined, IDLE (%d wrong)", bad);
    free(w);
  }
  return verdict();
}
