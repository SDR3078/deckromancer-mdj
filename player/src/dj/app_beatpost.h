/* app_beatpost.h — our own beats for the others: what is to become of the next one, decided, and the beat thread told.
 * A piece of app_sync.h, which alone includes it, and whose head says which thread runs what.
 *
 * Once a pass app_sync_step has app_pl_next_beat (app_prolink.h) find the beat that is heard next. app_beat_decide says
 * what is to be done, and does nothing itself; app_beat_note writes that down under the deck lock; app_beat_send tells
 * the beat thread (mdj_plnet.h), which sends the packet at its time. */

/* ---- a beat posted, or taken back ---- */
/* A beat just posted: are any missing since the one before it? The main loop posts a beat up to 40 ms ahead; away for
 * longer than that before one, it never posts it, and no follower gets it. Two beats of one load with no jump between
 * them, whose times are as far apart as their numbers, should be neighbours; a pause, a loop or a jump is not a gap.
 * (FINDINGS Addendum 100 §5) */
static void app_beat_count(app_t *a, int64_t idx, int64_t due_us) {
  __typeof__(&a->net.bn) b = &a->net.bn;
  int64_t on = idx - b->idx;
  int same_run = b->load == a->net.bt.gen && b->jump == a->net.bt.jump_gen;
  if (same_run && on > 1 && on <= 16) {
    int64_t off = due_us - b->due_us - on * b->beat_us;
    if (off < 0)
      off = -off;
    if (off < b->beat_us / 2)
      b->missed += (uint32_t)(on - 1);
  }
  b->load = a->net.bt.gen;
  b->jump = a->net.bt.jump_gen;
  b->idx = idx;
  b->due_us = due_us;
}

/* posts a beat to the beat thread; with a length of 0 it takes the last one back. 1: the thread had taken that one
 * already (mdj_plnet_beat_post). In the simulator the thread is played right here, after the post, or with POSTLATE so
 * much later */
static int app_beat_post(app_t *a, const uint8_t *pkt, int len, int64_t due, int64_t idx, int64_t tn) {
  if (len > 0)
    app_beat_count(a, idx, due);
  int r = mdj_plnet_beat_post(&a->net.pln, pkt, len, due);
  if (app_sim_alone(a)) {
    if (len > 0)
      a->net.bt.sidx = idx;
    app_sim_beat_take(a, tn + a->simu.sim_postlate);
  }
  return r;
}

/* ---- what is to become of the next one ---- */
/* the beat that is heard next (app_pl_next_beat): its packet and that one's length (0: there is none); when it is due,
 * which one it is; how long a beat is, and the loop (0: none); and when the one that waits is heard by the latest
 * estimate, if this one comes right behind it (INT64_MIN: it does not) */
typedef struct {
  uint8_t pkt[MDJ_PLNET_BEATMAX];
  int len;
  int64_t due, idx, beat_us, loop_us, heard;
} app_next_beat_t;

typedef struct {
  enum {
    BEAT_NOTHING, /* what waits goes at its time, and the next one is not near enough yet */
    BEAT_POST,    /* the next one goes to the beat thread, in the place of one that waits */
    BEAT_MOVE,    /* it waits there already, and gets another time */
    BEAT_DROP     /* the one that waits is taken back */
  } does;

  /* the clock shows the next one already, though the one that waits has not gone */
  enum { BEAT_IN_TIME, BEAT_UNHEARD, BEAT_HELD, BEAT_SUPERSEDED } passed;

  int64_t jump, ago; /* ... by the latest estimate that one was heard `ago` us ago, `jump` before its time */
  int64_t half;      /* so far its time may move, and it is the same beat: half a beat; half a loop shorter than one */
} app_beat_plan_t;

/* The clock shows the beat right after the one that waits: its estimate has passed that one.
 *   BEAT_UNHEARD      it is not heard yet, and goes at its time. (With a sync_trim_us the sound comes so much after the
 *                     DAC, and the walk passes a beat that long before it is heard.) The same where nobody can say: a
 *                     time that was reckoned across a seam of the stretcher is worth nothing (hseg)
 *   BEAT_HELD         heard, and moved by MDJ_PL_BEAT_HOLD_US at most, which is the estimate's jitter: it goes at its
 *                     time
 *   BEAT_SUPERSEDED   moved by more: a stall is being caught up, and the estimate still moves. Sent then, it would be
 *                     as late as the stall. It is dropped, unless the thread has taken it already.
 *
 * A move of more than half a beat, or half the loop, is none: the loop has changed under it */
static void app_beat_passed(const app_posted_t *was, const app_next_beat_t *next, int64_t now, app_beat_plan_t *p) {
  p->jump = was->due_us - next->heard;
  p->ago = now - next->heard;
  if (p->jump > was->pnw || p->jump < -was->pnw)
    return;
  p->passed = p->ago < 0 || was->hseg ? BEAT_UNHEARD : p->jump <= MDJ_PL_BEAT_HOLD_US ? BEAT_HELD : BEAT_SUPERSEDED;
}

/* a beat is near enough to be posted, and none waits: is it a new one? In a loop the same one comes round again. A loop
 * of a beat or more has it at each turn, a shorter one at the turn that is a whole beat on: so a follower gets beats
 * that are a beat apart. Never within half a beat, for the one just sent can still be a hair ahead by the latest
 * estimate. Outside a loop from 3/4 of a beat on */
static int app_beat_is_new(const app_posted_t *was, const app_next_beat_t *next, int same) {
  const int64_t beat = next->beat_us, loop = next->loop_us;
  const int64_t apart = !loop ? beat * 3 / 4 : beat - loop / 2 > beat / 2 ? beat - loop / 2 : beat / 2;
  return !same || next->due - was->last_due >= apart;
}

/* What is to become of our beats in this pass? It decides, and does nothing: `was` is the beat posted last, `load` the
 * load that the deck has now. tests/beatplan_test.c has a case for each of its lines */
static app_beat_plan_t app_beat_decide(const app_posted_t *was, const app_next_beat_t *next, uint32_t load,
                                       int64_t now) {
  app_beat_plan_t p = {.does = BEAT_NOTHING, .passed = BEAT_IN_TIME};
  p.half = (next->loop_us && next->loop_us < next->beat_us ? next->loop_us : next->beat_us) / 2;
  const int64_t moved = next->due - was->due_us;
  const int waits = was->due_us > now; /* it has not gone yet */
  /* the next one is the one posted last (or a loop's next one), and the same time round: its time has moved with the
   * tempo, and it is no short loop's next turn */
  const int same = next->idx == was->idx && load == was->gen;
  const int near = same && moved >= -p.half && moved <= p.half;
  /* it is about to go, and no jump or load came after its post (a jump takes was->idx away). A later beat waits for it,
   * though the clock shows that one already: the latest estimate can have this one heard a fraction of a millisecond
   * early */
  const int goes_now = waits && was->due_us - now <= MDJ_PL_BEAT_HOLD_US && was->idx != INT64_MIN && was->gen == load;
  if (waits && next->len && !near && next->heard != INT64_MIN)
    app_beat_passed(was, next, now, &p);
  if (p.passed != BEAT_IN_TIME) {
    p.does = p.passed == BEAT_SUPERSEDED ? BEAT_DROP : BEAT_NOTHING;
    return p;
  }
  /* stopped, reversed, no number: a wrong beat is worse than none */
  if (!next->len) {
    p.does = waits ? BEAT_DROP : BEAT_NOTHING;
    return p;
  }
  if (goes_now && !near)
    return p;
  /* (the next one is posted when it is near) */
  if (next->due - now > MDJ_PL_BEAT_AHEAD_US || next->due <= now - 5000) {
    /* the one that waits is not the next: a jump back */
    p.does = waits && !same ? BEAT_DROP : BEAT_NOTHING;
    return p;
  }
  /* another beat now comes first (a jump), or this one moved (the tempo): it replaces it */
  const int replaces = !same || moved > 1000 || moved < -1000;
  if (waits ? replaces : app_beat_is_new(was, next, same))
    p.does = waits && near ? BEAT_MOVE : BEAT_POST;
  return p;
}

/* the plan written down, under the lock. 1: it is said for the first time of the beat that waits that the clock has
 * passed it (held_this: 1 as not heard yet, 2 as held) */
MDJ_NEEDS_DECK_LOCK
static int app_beat_note(app_t *a, const app_beat_plan_t *p, const app_next_beat_t *next, int64_t now) {
  app_posted_t *was = &a->net.bt;
  const int saying = p->passed == BEAT_UNHEARD ? 1 : p->passed == BEAT_HELD ? 2 : 0;
  const int first = saying && !(was->held_this & saying);
  was->held_this |= saying;
  if (first && p->passed == BEAT_HELD)
    was->held++;
  if (p->does == BEAT_DROP)
    was->due_us = 0;
  if (p->does == BEAT_POST || p->does == BEAT_MOVE) {
    was->idx = next->idx;
    was->gen = a->dk.load_gen;
    was->due_us = was->last_due = next->due;
    was->posted++;
    was->posted_fb += was->fb;
    was->post_us = now;
    was->pframe = was->frame;
    was->pnw = p->half;
    was->held_this = 0;
  }
  return first;
}

/* ... and the beat thread told, without the lock. It may have taken the waiting beat meanwhile (1). So one that is
 * posted again is taken back first, and posted only if it had not gone: else it would go twice */
static int app_beat_send(app_t *a, const app_beat_plan_t *p, const app_next_beat_t *next, int64_t now) {
  int gone = 0;
  if (app_sim_alone(a) && a->simu.sim_postlate)
    app_sim_beat_take(a, now + a->simu.sim_postlate);
  if (p->does == BEAT_MOVE || p->does == BEAT_DROP)
    gone = app_beat_post(a, 0, 0, 0, 0, now);
  if (p->does == BEAT_MOVE && gone)
    a->net.bt.due_us = 0;
  if (p->does == BEAT_POST || (p->does == BEAT_MOVE && !gone))
    app_beat_post(a, next->pkt, next->len, next->due, next->idx, now);
  return gone;
}

/* a beat that a stall's catching up has passed (BEAT_SUPERSEDED) is counted, and said. One that had gone already is
 * only said */
static void app_beat_superseded(app_t *a, const app_beat_plan_t *p, int gone, int64_t now, int64_t pass_was) {
  app_posted_t *was = &a->net.bt;
  const char *who = a->simu.sim ? "sim: " : "prolink: ";
  const long long which = was->idx, jump = p->jump;
  if (p->passed != BEAT_SUPERSEDED)
    return;
  if (gone) {
    fprintf(stderr, "%sbeat %lld had gone when the clock jumped %lld us past it: not counted\n", who, which, jump);
    return;
  }
  if (was->held_this & 2)
    was->held--;
  was->superseded++;
  fprintf(stderr, "%sbeat %lld superseded unsent: the clock jumped %lld us past it (dropped, counted: %u)\n", who,
          which, jump, was->superseded);
  fprintf(stderr,
          "%ssuperseded beat %lld: last posted %lld us before this pass, the pass before %lld us before; timed by %s\n",
          who, which, (long long)(now - was->post_us), (long long)pass_was,
          was->fb ? "the buffer's average depth (no output clock)" : "the output clock");
}

/* the simulator's trace of them (MDJ_SIM_TRACE) */
static void app_beat_trace(app_t *a, const app_beat_plan_t *p, const app_next_beat_t *next, int first, int gone) {
  const app_posted_t *was = &a->net.bt;
  if (!a->simu.sim || (!first && p->does != BEAT_POST && p->does != BEAT_MOVE) || !getenv("MDJ_SIM_TRACE"))
    return;
  const long long which = was->idx, jump = p->jump, ago = p->ago;
  mdj_pl_msg_t m;
  if (first && p->passed == BEAT_HELD)
    fprintf(
        stderr,
        "sim: beat %lld held: the clock moved %lld us past it, heard %lld us ago by the latest estimate, stretch %d: it goes at its time (held: %u)\n",
        which, jump, ago, was->hseg, was->held);
  else if (first && ago < 0)
    fprintf(
        stderr,
        "sim: beat %lld not heard yet (in %lld us by the latest estimate, moved %lld us, stretch %d): it goes at its time\n",
        which, -ago, jump, was->hseg);
  else if (first)
    fprintf(
        stderr,
        "sim: beat %lld not judged: its successor is heard past a seam of the output clock or at the stretcher's transient rate (heard %lld us ago by it, moved %lld us, stretch %d%s): it goes at its time\n",
        which, ago, jump, was->hseg, was->hseg < 0 ? ", stretch 0's rate off the tempo" : "");
  else if (gone)
    fprintf(stderr, "sim: beat %lld had gone: not posted again\n", (long long)next->idx);
  else if (mdj_pl_parse(next->pkt, next->len, MDJ_PL_PORT_BEAT, 0, &m) == 0)
    fprintf(stderr, "sim: beat %lld (%u/4) due %lld us, next %u ms, bpm %u.%02u, pitch %+.2f%%, frame %u\n",
            (long long)next->idx, m.beat.beat_in_bar, (long long)next->due, m.beat.next_beat, m.beat.bpm100 / 100,
            m.beat.bpm100 % 100, (mdj_pl_pitch_to_q16(m.beat.pitch) - 65536) / 655.36, was->frame);
}
