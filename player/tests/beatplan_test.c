/* beatplan_test — what is to become of our next beat for the other players (src/dj/app_beatpost.h): app_beat_decide by
 * a table of cases, app_beat_note, which writes the plan down, and app_beat_send, which tells the beat thread.
 *
 * The decision has several reasons to do nothing and several to do something, and a session hides one behind the other:
 * a beat that goes twice, or late, is seen only by the player that follows. So here a beat has been posted (`was`), one
 * is found next, and what comes of it has to be this. The figures stand at their bounds: where 5,000 us make a
 * difference there is a case at 5,000 and one at 5,001. That whole sessions send the right beats is for syncclock_test
 * and for the checks beats.*.
 *
 *   beatplan_test      in player/. The exit code is 1 when a case fails */
#define _GNU_SOURCE 1 /* (as mdj_player.c defines it) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define main mdj_player_main
#include "../src/mdj_player.c"
#undef main
#include "check.h"

enum { NOW = 1000000000, BEAT = 500000, LOAD = 3, SEVENTH = 7 };

/* ---------- the two beats of a case ---------- */
/* the seventh beat has gone, half a second ago */
static app_posted_t gone(void) {
  return (app_posted_t){.gen = LOAD, .idx = SEVENTH, .last_due = NOW - BEAT, .pnw = BEAT / 2};
}

/* it waits, and is due so much later than now */
static app_posted_t waits(int64_t due) {
  return (app_posted_t){.gen = LOAD, .idx = SEVENTH, .due_us = NOW + due, .last_due = NOW + due, .pnw = BEAT / 2};
}

static app_next_beat_t next(int64_t idx, int64_t due) {
  return (app_next_beat_t){.len = 96, .idx = idx, .due = NOW + due, .beat_us = BEAT, .heard = INT64_MIN};
}

static app_next_beat_t in_a_loop(app_next_beat_t n, int64_t loop) {
  n.loop_us = loop;
  return n;
}

/* the eighth beat is found, right behind the one that waits: by the latest estimate that is heard so much later than
 * now */
static app_next_beat_t behind(int64_t heard) {
  app_next_beat_t n = next(SEVENTH + 1, 30000);
  n.heard = NOW + heard;
  return n;
}

static app_next_beat_t none(void) {
  return (app_next_beat_t){.heard = INT64_MIN};
}

/* ---------- the table ---------- */
static const char *const DOES[] = {"nothing", "posted", "another time", "taken back"};
static const char *const PASSED[] = {"", ", not heard yet", ", held", ", superseded"};

/* one case: the beat posted last, the next one, and what has to come of it */
static void plan(const char *what, app_posted_t was, app_next_beat_t n, int does, int passed) {
  const app_beat_plan_t p = app_beat_decide(&was, &n, LOAD, NOW);
  char line[300];
  snprintf(line, sizeof line, "%s: %s%s", what, DOES[does], PASSED[passed]);
  if ((int)p.does != does || (int)p.passed != passed)
    snprintf(line + strlen(line), sizeof line - strlen(line), " (it says: %s%s)", DOES[p.does], PASSED[p.passed]);
  CHECK((int)p.does == does && (int)p.passed == passed, "%s", line);
}

static void nothing_waits(void) {
  printf("[1] no beat waits\n");
  plan("the next one in 40 ms", gone(), next(8, 40000), BEAT_POST, 0);
  plan("... in a microsecond more", gone(), next(8, 40001), BEAT_NOTHING, 0);
  plan("... almost 5 ms ago", gone(), next(8, -4999), BEAT_POST, 0);
  plan("... 5 ms ago", gone(), next(8, -5000), BEAT_NOTHING, 0);
  plan("the deck stands: there is none", gone(), none(), BEAT_NOTHING, 0);
  app_posted_t just = gone();
  just.last_due = NOW + 20000 - BEAT * 3 / 4;
  plan("the one that has gone is found again, 3/4 of a beat after it", just, next(SEVENTH, 20000), BEAT_POST, 0);
  just.last_due++;
  plan("... not quite", just, next(SEVENTH, 20000), BEAT_NOTHING, 0);
  just.last_due = NOW - 100;
  plan("another track's beat of that number, right after it",
       (app_posted_t){.gen = LOAD - 1, .idx = SEVENTH, .last_due = NOW - 100}, next(SEVENTH, 200), BEAT_POST, 0);
  plan("the next beat, right after it (a jump)", just, next(3, 200), BEAT_POST, 0);
}

/* a loop's beat comes round, so many us after it went */
static void turn(const char *what, int64_t loop, int64_t after, int does) {
  app_posted_t was = gone();
  was.last_due = NOW + 20000 - after;
  plan(what, was, in_a_loop(next(SEVENTH, 20000), loop), does, 0);
}

static void a_loop_turns(void) {
  printf("[2] the same beat again, as a loop turns\n");
  turn("a loop of a beat, half a beat after it", BEAT, BEAT / 2, BEAT_POST);
  turn("... not quite", BEAT, BEAT / 2 - 1, BEAT_NOTHING);
  turn("a loop of half a beat, a whole beat on", BEAT / 2, BEAT, BEAT_POST);
  turn("... at the turn between", BEAT / 2, BEAT / 2, BEAT_NOTHING);
  turn("... at 3/4 of a beat, where the two part", BEAT / 2, BEAT * 3 / 4, BEAT_POST);
  turn("... just before that", BEAT / 2, BEAT * 3 / 4 - 1, BEAT_NOTHING);
  turn("a loop of four beats, half a beat after it", 4 * BEAT, BEAT / 2, BEAT_POST);
  turn("... not quite", 4 * BEAT, BEAT / 2 - 1, BEAT_NOTHING);
}

static void one_waits(void) {
  printf("[3] one waits\n");
  plan("it is found again, a millisecond later", waits(20000), next(SEVENTH, 21000), BEAT_NOTHING, 0);
  plan("... and a microsecond (the tempo)", waits(20000), next(SEVENTH, 21001), BEAT_MOVE, 0);
  plan("a millisecond earlier", waits(20000), next(SEVENTH, 19000), BEAT_NOTHING, 0);
  plan("... and a microsecond", waits(20000), next(SEVENTH, 18999), BEAT_MOVE, 0);
  plan("it is found far off", waits(20000), next(SEVENTH, 90000), BEAT_NOTHING, 0);
  plan("a jump: another one comes first", waits(20000), next(3, 9000), BEAT_POST, 0);
  plan("a jump back: the next one is far off", waits(20000), next(3, 90000), BEAT_DROP, 0);
  plan("the deck has stopped", waits(20000), none(), BEAT_DROP, 0);
  app_posted_t before_the_grid = waits(20000);
  before_the_grid.idx = 0;
  plan("... while a beat before the grid's first one waits", before_the_grid, none(), BEAT_DROP, 0);
  /* a loop of 1/16 beat: 31.25 ms, and half of that is 15,625 us */
  const int64_t loop = BEAT / 16;
  plan("a short loop's next turn, half the loop on: it is another time", waits(6000),
       in_a_loop(next(SEVENTH, 6000 + 15625), loop), BEAT_MOVE, 0);
  plan("... and a microsecond: it is that turn", waits(6000), in_a_loop(next(SEVENTH, 6000 + 15626), loop), BEAT_POST,
       0);
  plan("... so much before it", waits(21000), in_a_loop(next(SEVENTH, 21000 - 15625), loop), BEAT_MOVE, 0);
  plan("... and a microsecond", waits(21000), in_a_loop(next(SEVENTH, 21000 - 15626), loop), BEAT_POST, 0);
}

static void about_to_go(void) {
  printf("[4] one waits and is about to go\n");
  plan("in 5 ms, and a later one is found: that one has to wait", waits(5000), next(8, 30000), BEAT_NOTHING, 0);
  plan("... in a microsecond more: it is replaced", waits(5001), next(8, 30000), BEAT_POST, 0);
  plan("in 5 ms, and has another time", waits(5000), next(SEVENTH, 7000), BEAT_MOVE, 0);
  app_posted_t was = waits(3000);
  was.idx = INT64_MIN;
  plan("in 3 ms, and the deck has jumped since", was, next(3, 9000), BEAT_POST, 0);
  was = waits(3000);
  was.gen = LOAD - 1;
  plan("in 3 ms, and there is another track", was, next(8, 9000), BEAT_POST, 0);
  plan("in 3 ms, and the deck has stopped", waits(3000), none(), BEAT_DROP, 0);
  plan("at this moment: it has gone", waits(0), next(8, 30000), BEAT_POST, 0);
}

static void passed(void) {
  printf("[5] one waits, and the clock shows the beat behind it\n");
  plan("it is not heard yet, for a microsecond", waits(20000), behind(1), BEAT_NOTHING, BEAT_UNHEARD);
  plan("heard at this moment, 5 ms before its time", waits(5000), behind(0), BEAT_NOTHING, BEAT_HELD);
  plan("... a microsecond more: a stall is being caught up", waits(5001), behind(0), BEAT_DROP, BEAT_SUPERSEDED);
  plan("heard long ago, but 5 ms before its time", waits(2000), behind(-3000), BEAT_NOTHING, BEAT_HELD);
  plan("heard after its time", waits(2000), behind(-100), BEAT_NOTHING, BEAT_HELD);
  app_posted_t was = waits(30000);
  was.hseg = 1;
  plan("reckoned across a seam of the stretcher: nobody can say", was, behind(-9000), BEAT_NOTHING, BEAT_UNHEARD);
  was.hseg = -1;
  plan("... at the stretcher's own rate", was, behind(-9000), BEAT_NOTHING, BEAT_UNHEARD);
  was = waits(9000);
  was.pnw = 9000;
  plan("moved by half a short loop", was, behind(0), BEAT_DROP, BEAT_SUPERSEDED);
  was.pnw = 8999;
  plan("... by more than that: the loop has changed under it", was, behind(0), BEAT_POST, 0);
  was = waits(9000);
  was.pnw = 9000;
  plan("... the other way, by half of it", was, behind(18000), BEAT_NOTHING, BEAT_UNHEARD);
  was.pnw = 8999;
  plan("... and by more", was, behind(18000), BEAT_POST, 0);
  app_next_beat_t again = next(SEVENTH, 20000);
  again.heard = NOW - 9000;
  plan("it is the one that waits itself: that question is not asked", waits(20000), again, BEAT_NOTHING, 0);
  app_next_beat_t stopped = none();
  stopped.heard = NOW - 9000;
  plan("the deck has stopped: nor then", waits(20000), stopped, BEAT_DROP, 0);
  plan("it has gone: nor then", gone(), behind(-9000), BEAT_POST, 0);
}

/* ---------- the plan written down ---------- */
static app_t *a;

static int note(int does, int beats_passed, const app_next_beat_t *n) {
  const app_beat_plan_t p = {.does = does, .passed = beats_passed, .half = 1234};
  pthread_mutex_lock(&a->dk.mx);
  const int first = app_beat_note(a, &p, n, NOW);
  pthread_mutex_unlock(&a->dk.mx);
  return first;
}

static void written_down(void) {
  app_posted_t *was = &a->net.bt;
  const app_next_beat_t n = next(8, 30000);
  printf("[6] the plan is written down\n");
  a->dk.load_gen = LOAD;
  *was = waits(20000);
  const app_posted_t before = *was;
  CHECK(!note(BEAT_NOTHING, BEAT_IN_TIME, &n) && !memcmp(was, &before, sizeof before),
        "nothing to be done: nothing changes");
  CHECK(note(BEAT_NOTHING, BEAT_UNHEARD, &n) && !was->held && !note(BEAT_NOTHING, BEAT_UNHEARD, &n),
        "not heard yet: said once of this beat");
  CHECK(note(BEAT_NOTHING, BEAT_HELD, &n) && was->held == 1 && !note(BEAT_NOTHING, BEAT_HELD, &n) && was->held == 1,
        "held: said once as well, and counted once");
  CHECK(!note(BEAT_DROP, BEAT_SUPERSEDED, &n) && !was->due_us && was->idx == SEVENTH,
        "dropped: nothing waits any more, and which it was is still known");
  was->fb = 1;
  was->frame = 4711;
  was->last_due = 0;
  was->gen = 0;
  CHECK(!note(BEAT_POST, BEAT_IN_TIME, &n) && was->idx == 8 && was->gen == LOAD && was->due_us == NOW + 30000 &&
            was->last_due == NOW + 30000 && was->posted == 1 && was->posted_fb == 1 && was->post_us == NOW &&
            was->pframe == 4711 && was->pnw == 1234 && !was->held_this,
        "posted: which one, when it is due and all that the next pass asks");
  was->fb = 0;
  CHECK(note(BEAT_NOTHING, BEAT_HELD, &n) && was->held == 2, "the new one is held: said of it too");
  const app_next_beat_t later = next(8, 33000);
  CHECK(!note(BEAT_MOVE, BEAT_IN_TIME, &later) && was->due_us == NOW + 33000 && was->posted == 2 && was->posted_fb == 1,
        "another time: posted once more");
}

/* ---------- the beat thread told ---------- */
/* what lies in its mailbox: when that is due, or 0 */
static int64_t in_the_mailbox(void) {
  const mdj_plnet_t *n = &a->net.pln;
  return MDJ_LOAD(n->m_len) ? (int64_t)(((uint64_t)MDJ_LOAD(n->m_due_hi) << 32) | MDJ_LOAD(n->m_due_lo)) : 0;
}

/* the thread takes what lies there, as it does when its time has come. 0: nothing lies there, or it was taken before */
static int the_thread_takes(void) {
  mdj_plnet_t *n = &a->net.pln;
  return in_the_mailbox() && mdj_plnet_take(n, MDJ_LOAD(n->seq));
}

/* the plan is written down and sent. 1: the beat that waited had gone */
static int told(int does, const app_next_beat_t *n) {
  const app_beat_plan_t p = {.does = does, .half = BEAT / 2};
  pthread_mutex_lock(&a->dk.mx);
  app_beat_note(a, &p, n, NOW);
  pthread_mutex_unlock(&a->dk.mx);
  return app_beat_send(a, &p, n, NOW);
}

static void sent(void) {
  const app_posted_t *was = &a->net.bt;
  const app_next_beat_t at_20 = next(8, 20000), at_23 = next(8, 23000), ninth = next(9, 30000);
  printf("[7] the beat thread is told\n");
  a->net.pln.wake[0] = a->net.pln.wake[1] = -1;
  CHECK(!told(BEAT_POST, &at_20) && in_the_mailbox() == at_20.due, "posted: it lies in the thread's mailbox");
  CHECK(!told(BEAT_MOVE, &at_23) && in_the_mailbox() == at_23.due && was->due_us == at_23.due,
        "another time: it lies there with that one");
  CHECK(!told(BEAT_NOTHING, &at_20) && in_the_mailbox() == at_23.due, "nothing: it lies there as it did");
  CHECK(!told(BEAT_DROP, &at_20) && !the_thread_takes() && !was->due_us,
        "taken back: the thread finds nothing to take");
  told(BEAT_POST, &at_20);
  CHECK(the_thread_takes() && told(BEAT_MOVE, &at_23) && !the_thread_takes() && !was->due_us,
        "another time, and the thread has taken it already: it does not go twice, and is known to have gone");
  told(BEAT_POST, &ninth);
  CHECK(the_thread_takes() && told(BEAT_DROP, &at_20) && !was->due_us,
        "taken back, and the thread has taken it already: that is told");
}

/* how far its time may move, and it is the same beat */
static void half_of(void) {
  const app_posted_t was = gone();
  static const int64_t LOOP[] = {0, BEAT / 4, BEAT, 4 * BEAT}, HALF[] = {BEAT / 2, BEAT / 8, BEAT / 2, BEAT / 2};
  int right = 0;
  for (int i = 0; i < 4; i++) {
    const app_next_beat_t n = in_a_loop(next(8, 20000), LOOP[i]);
    right += app_beat_decide(&was, &n, LOAD, NOW).half == HALF[i];
  }
  CHECK(right == 4,
        "so far its time may move, and it is the same beat: half a beat, half the loop in one shorter than a beat");
}

int main(void) {
  a = calloc(1, sizeof *a);
  if (!a)
    return 99;
  pthread_mutex_init(&a->dk.mx, 0);
  nothing_waits();
  a_loop_turns();
  one_waits();
  about_to_go();
  passed();
  written_down();
  sent();
  half_of();
  free(a);
  return verdict();
}
