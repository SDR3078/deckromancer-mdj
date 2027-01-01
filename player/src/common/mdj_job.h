/* mdj_job.h — one way to run work beside the main loop: its thread, its state, the word that stops it, and when its
 * results may be read.
 *
 * Three jobs use it: the LINK job fetches the other player's library and reads it (app_link.h), the loader loads a
 * track, or reads a sample rate before one is loaded (app_loadjob.h), and the save writes to the stick (app_save.h).
 *
 *   mdj_job_start(j, fn, arg)  the owner: the stop word is cleared, the job is BUSY and running, and fn(arg) starts on
 *                              a thread of its own (mdj_thread_start). 1: started. 0: no thread could start; the owner
 *                              then runs fn itself, or gives the job up with mdj_job_join
 *   mdj_job_begin(j)           the same without a thread: the owner runs fn itself, right behind this
 *   mdj_job_done(j)            the job's last act: DONE. It touches nothing of its own after it
 *   mdj_job_busy(j)            the owner: is it not DONE yet?
 *   mdj_job_join(j)            the owner: the thread is joined, if one ran, and the job is IDLE. Its results are the
 *                              owner's from here
 *   mdj_job_cancel(j)          the owner: the job is to stop
 *   mdj_job_stopped(j)         the job, between its steps: am I to stop?
 *
 * The state's DONE is the job's to write; every other word is the owner's, the main loop. MDJ_LOAD and MDJ_STORE order
 * nothing by themselves: it is the join that puts all the job wrote before what the owner reads.
 *
 * What an owner does with a second request is his own. The LINK job refuses it ("LINK: LOADING LIBRARY..."). The loader
 * takes the newest and stops the one under way (app_load_track). A save lets one wait behind it (app_cue_leave). Where
 * no thread can start, the loader's work and the save's run on the main loop, and the LINK job is refused on the unit.
 * DECISIONS Q290 */
#ifndef MDJ_JOB_H
#define MDJ_JOB_H
#include "mdj_thread.h"

/* thread: one was started (joined by mdj_job_join); running: begun, not joined */
typedef struct {
  pthread_t th;
  int thread, running, state, cancel;
} mdj_job_t;

enum { MDJ_JOB_IDLE = 0, MDJ_JOB_BUSY, MDJ_JOB_DONE };

static inline void mdj_job_begin(mdj_job_t *j) {
  MDJ_STORE(j->cancel, 0);
  MDJ_STORE(j->state, MDJ_JOB_BUSY);
  j->running = 1;
  j->thread = 0;
}

__attribute__((noinline, unused)) static int mdj_job_start_(mdj_job_t *j, void *(*fn)(void *), void *arg,
                                                            const char *name) {
  mdj_job_begin(j);
  j->thread = mdj_thread_start_(&j->th, fn, arg, name) == 0;
  return j->thread;
}

/* (the thread bears the name of the job's function, for tests/stack_paint.h's report) */
#define mdj_job_start(j, fn, arg) mdj_job_start_((j), (fn), (arg), #fn)

static inline void mdj_job_done(mdj_job_t *j) {
  MDJ_STORE(j->state, MDJ_JOB_DONE);
}

static inline int mdj_job_busy(mdj_job_t *j) {
  return MDJ_LOAD(j->state) == MDJ_JOB_BUSY;
}

__attribute__((noinline, unused)) static void mdj_job_join(mdj_job_t *j) {
  if (j->thread) {
    pthread_join(j->th, 0);
    j->thread = 0;
  }
  j->running = 0;
  MDJ_STORE(j->state, MDJ_JOB_IDLE);
}

static inline void mdj_job_cancel(mdj_job_t *j) {
  MDJ_STORE(j->cancel, 1);
}

static inline int mdj_job_stopped(mdj_job_t *j) {
  return MDJ_LOAD(j->cancel);
}
#endif
