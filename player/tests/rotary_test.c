/* rotary_test — the BROWSE knob's false counts dropped (src/common/mdj_rotary.h, FINDINGS Addendum 75), on a synthetic
 * knob modelled on what the MDJ-900 gave in test player 3's session (no recording of the unit is used here):
 *   - a true count is 1, now and then 2, the way the knob turns; a fast turn gives one every 2-30 ms, a slow click
 *     stands alone;
 *   - after some true counts comes a burst the OTHER way: 1-4 counts of 1-3 (3-6 in all), 16-80 us apart, starting 16
 *     us to 20.4 ms after the true count (20.4 ms: the longest seen, after the third of three slow clicks); turned
 *     left, one stray count of 1;
 *   - the driver adds every count to a delta that each read clears, and the player reads it once a main-loop pass:
 *     every 3.3 ms (the pass test player 3's log shows while it played), every 2.5-10 ms, the unit's pattern (2.5 ms
 *     passes, a 10 ms one for the frame drawn every 40 ms). A slow pass (30 ms and more: the unit's worst frames take
 *     ~55 ms) during a fast turn can still let a burst through: the read sums true counts with a burst and is dropped,
 *     and a burst after it may then come in a read that begins after the hold has run out. That case is printed, not
 *     checked (the 1 ms input reader planned next reads far more often).
 * Each read goes through mdj_rot_filter as the player's input handler passes it (the count, the read's time, the time
 * since the read before). Checked, at every cadence: a turn never moves the list the other way, however its bursts fall
 * into the reads; a clean turn (no bursts) and slow single clicks, either way and turned round after a pause, come out
 * exact; a hand that turns round after 150 ms is followed both ways, exactly; and how many true counts a fast turn
 * loses with its bursts (counts summed into a read with a burst) stays a small part. Built with -DMDJ_ROT_HOLD_US=0 (no
 * hold: the player before test player 4) the bursts move the list back.
 *   usage: rotary_test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "common/mdj_rotary.h"
#include "check.h"

static uint32_t rng = 12345;

static uint32_t rnd(uint32_t n) {
  rng = rng * 1103515245u + 12345u;
  return (rng >> 8) % n;
}

/* the counts the knob gives: (time us, count), in time order */
typedef struct {
  int64_t t;
  int c;
} ev_t;

static ev_t E[4096];
static int nE;

static void add(int64_t t, int c) {
  if (nE < 4096) {
    E[nE].t = t;
    E[nE].c = c;
    nE++;
  }
}

static int cmpev(const void *a, const void *b) {
  const ev_t *x = a, *y = b;
  return x->t < y->t ? -1 : x->t > y->t;
}

/* a burst the other way, `after` us after a true count at t (dir: the turn's way) */
static void burst(int64_t t, int dir, int64_t after) {
  int n = 1 + (int)rnd(4), left = 3 + (int)rnd(4);
  int64_t u = t + after;
  for (int i = 0; i < n && left > 0; i++) {
    int c = i == n - 1 ? left : 1 + (int)rnd(3);
    if (c > left)
      c = left;
    add(u, -dir * c);
    left -= c;
    u += 16 + rnd(65);
  }
}

/* a turn: k true counts from t0, dir its way, a gap of gmin..gmax us between them; a burst after every b-th one (0:
 * none); the end */
static int64_t turn(int64_t t0, int dir, int k, int gmin, int gmax, int b, int *true_sum) {
  int64_t t = t0;
  for (int i = 0; i < k; i++) {
    int c = rnd(5) ? 1 : 2;
    add(t, dir * c);
    *true_sum += dir * c;
    /* (the first burst of a turn at the longest gap seen) */
    if (b && i % b == b - 1)
      burst(t, dir, i == b - 1 ? 20400 : 16 + (int64_t)rnd(20400 - 16));
    t += gmin + rnd((uint32_t)(gmax - gmin + 1));
  }
  return t;
}

/* read the knob at a cadence from t0 to t1: kind 0 every 3.3 ms, 1 2.5-10 ms, 2 2.5 ms and a 10 ms pass every 16th (the
 * frame every 40 ms), 3 that with a 30-55 ms pass one in 100.
 * Each read's count through the filter; the accepted counts in order into acc[] (n returned); *moved_back: an accepted
 * count against dir */
static int read_knob(int kind, int64_t t0, int64_t t1, int dir, int *acc, int *sum, int *moved_back) {
  mdj_rot_t f;
  memset(&f, 0, sizeof f);
  qsort(E, (size_t)nE, sizeof *E, cmpev);
  int i = 0, n = 0, k = 0;
  int64_t t = t0, prev = t0 - 3300;
  *sum = 0;
  *moved_back = 0;
  while (t <= t1 + 100000) {
    int d = 0;
    while (i < nE && E[i].t <= t) {
      d += E[i].c;
      i++;
    }
    int a = mdj_rot_filter(&f, d, t, t - prev);
    if (a) {
      if (n < 4096)
        acc[n++] = a;
      *sum += a;
      if (dir && (a > 0 ? 1 : -1) != dir)
        *moved_back = 1;
    }
    prev = t;
    int64_t step = kind == 0 ? 3300 : kind == 1 ? 2500 + rnd(7501) : ++k % 16 ? 2500 : 10000;
    if (kind == 3 && !rnd(100))
      step = 30000 + rnd(25001);
    t += step;
  }
  return n;
}

static const char *const CAD[4] = {"every 3.3 ms", "every 2.5-10 ms",
                                   "the unit's way: 2.5 ms, 10 ms every 16th (a frame every 40 ms)",
                                   "the unit's way with a 30-55 ms pass one in 100 (a slow frame)"};

int main(void) {
  static int acc[4096];
  int sum, back, n;
  printf("[1] three slow clicks to the right, a burst of +5 20.4 ms after the third (the recording's shape)\n");
  for (int k = 0; k < 2; k++) {
    nE = 0;
    add(0, -1);
    add(690000, -2);
    add(1284000, -1);
    add(1284000 + 20400, 1);
    add(1284000 + 20416, 2);
    add(1284000 + 20432, 2);
    n = read_knob(k, -1000, 1400000, -1, acc, &sum, &back);
    CHECK(sum == -4 && !back, "read %s: the list moves 4 down (%+d), never up", CAD[k], -sum);
  }
  for (int kind = 0; kind < 3; kind++) {
    rng = 777 + kind;
    printf("[%d] reads %s\n", kind + 2, CAD[kind]);
    int ok = 1, lost_max = 0, ts_all = 0, as_all = 0;
    char why[160] = "";
    for (int rep = 0; rep < 40; rep++) {
      int ts = 0;
      nE = 0;
      int dir = rep & 1 ? 1 : -1;
      int64_t end = turn(0, dir, 40, 2000, 30000, 3, &ts);
      /* (turned left: one stray count the other way, 3.3 ms after a true one) */
      if (dir > 0)
        add(E[nE / 2].t + 3300, -1);
      n = read_knob(kind, -2000, end, dir, acc, &sum, &back);
      int lost = abs(ts) - abs(sum);
      ts_all += abs(ts);
      as_all += abs(sum);
      if (back || abs(sum) > abs(ts)) {
        ok = 0;
        snprintf(why, sizeof why, "turn %d (%s): %s, %+d of %+d", rep, dir < 0 ? "right" : "left",
                 back ? "moved back" : "more than the turn", sum, ts);
      }
      if (lost > lost_max)
        lost_max = lost;
    }
    CHECK(
        ok,
        "40 fast turns (20 each way, 40 true counts each, a burst after every third, 1.6-20.4 ms after it): the list never moves the other way%s%s",
        why[0] ? ": " : "", why);
    CHECK(
        as_all * 10 >= ts_all * 8,
        "... and follows the turn: %d of %d true counts kept (at most %d lost in a turn: a true count read together with a burst goes with it)",
        as_all, ts_all, lost_max);
    {
      int ts = 0;
      nE = 0;
      int64_t end = turn(0, -1, 40, 2000, 30000, 0, &ts);
      n = read_knob(kind, -2000, end, -1, acc, &sum, &back);
      CHECK(sum == ts && !back, "a clean fast turn (no burst): exact (%+d of %+d)", sum, ts);
    }
    {
      /* (a turn round G after the last count is exact when G >= 50 ms + the two reads' lengths: 115 ms after a 55 ms
       * pass) */
      int ts = 0, gap = 150000;
      nE = 0;
      int64_t t = turn(0, -1, 6, 60000, 60000, 0, &ts);
      t = turn(t + gap - 60000, 1, 6, 60000, 60000, 0, &ts);
      n = read_knob(kind, -2000, t, 0, acc, &sum, &back);
      int down = 0, up = 0, order = 1, seen_up = 0;
      for (int i = 0; i < n; i++) {
        if (acc[i] < 0) {
          down -= acc[i];
          if (seen_up)
            order = 0;
        } else {
          up += acc[i];
          seen_up = 1;
        }
      }
      int want_d = 0, want_u = 0;
      for (int i = 0; i < nE; i++) {
        if (E[i].c < 0)
          want_d -= E[i].c;
        else
          want_u += E[i].c;
      }
      CHECK(down == want_d && up == want_u && order,
            "right 6 clicks 60 ms apart, %d ms still, left 6: followed both ways, exactly (%d down, %d up)", gap / 1000,
            down, up);
    }
    {
      nE = 0;
      int64_t t = 0;
      int want = 0;
      for (int i = 0; i < 12; i++) {
        int c = i % 3 == 2 ? 1 : -1;
        add(t, c);
        want += c;
        t += 300000;
      }
      n = read_knob(kind, -2000, t, 0, acc, &sum, &back);
      int seq = 1;
      for (int i = 0, j = 0; i < nE; i++) {
        if (j >= n || acc[j] != E[i].c)
          seq = 0;
        j++;
      }
      CHECK(sum == want && n == nE && seq,
            "single clicks 300 ms apart, turned round every third: each one exact (%d of %d, the sum %+d)", n, nE, sum);
    }
  }
  {
    rng = 4242;
    int bad = 0, kept = 0, all = 0;
    for (int rep = 0; rep < 40; rep++) {
      int ts = 0;
      nE = 0;
      int dir = rep & 1 ? 1 : -1;
      int64_t end = turn(0, dir, 40, 2000, 30000, 3, &ts);
      read_knob(3, -2000, end, dir, acc, &sum, &back);
      bad += back;
      kept += sum * dir > 0 ? sum * dir : 0;
      all += abs(ts);
    }
    printf("  (not checked: %s: %d of 40 fast turns moved back at least once, %d of %d true counts kept)\n", CAD[3],
           bad, kept, all);
  }
  printf("rotary: hold %d us\n", MDJ_ROT_HOLD_US);
  return verdict();
}
