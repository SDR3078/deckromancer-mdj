/* beatclk_test — our clock of the master's beat (src/dj/mdj_beatclk.h) and what the log says of it
 * (src/dj/mdj_syncsum.h), alone. FINDINGS Addendum 100 §6-§8.
 *
 * The master is a list of beats with known times; each beat's packet is as late as the case says. The parts, each a
 * name:
 *   start    a new clock: the first packet, the next three, the running mean
 *   early    an early packet is believed at once
 *   late     a late one is doubted; two in a row are believed, three from a rough master, and that one half the way
 *   rough    what kind of master it is, learnt from single late packets only
 *   jump     the master jumps: one packet proves nothing, two that agree do; loops that are no whole number of beats
 *   once     two packets of one beat, and beats held back somewhere and let go together: no witnesses of their own
 *   silence  packets lost; a long silence begins the clock again
 *   tempo    the stated tempo changes, also to what no track has; a track whose tempo wanders
 *   hold     the correction of a deck that is on the beat
 *   play     what PLAY goes by while a jump waits for its second packet
 *   day      a steady master for 24 hours, late in four ways: how often our deck's tempo moves at all
 *   sums     the line of the log, against known packets
 *   fuzz     3,000,000 random packets: the clock's own rules never break (under UBSan: no undefined sum)
 *   real     with a file of packets (tests/pcap_extract.py): the real CDJ-2000nexus and DJM-2000nexus of Deep
 *            Symmetry's captures, followed
 *
 *   beatclk_test                 every part but the last
 *   beatclk_test PART            one of them
 *   beatclk_test real PACKETS    the last
 * It prints a line a check; the exit code is 1 when one fails. */
#include "dj/mdj_syncsum.h"
#include "lateness.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "check.h"

/* ---------- the master of a case: its beats, and the clock that hears them ---------- */
static mdj_beatclk_t c;
static int64_t beat_at; /* when its last beat was, us */
static uint32_t bpm;

static int64_t beat_len(void) {
  return (6000000000ll + bpm / 2) / bpm;
}

static void master(uint32_t bpm100) {
  mdj_bc_init(&c);
  bpm = bpm100;
  beat_at = 1000000000;
}

/* its next beat, the packet this late: what the clock did with it */
static int beat(int32_t late_us) {
  beat_at += beat_len();
  return mdj_bc_beat(&c, beat_at + late_us, bpm);
}

static void beats(int n, int32_t late_us) {
  for (int i = 0; i < n; i++)
    beat(late_us);
}

/* how far the clock is off the master's beat, us, to the nearest half beat */
static int64_t off(void) {
  int64_t len = beat_len(), d = (c.beat_us - beat_at) % len;
  if (d > len / 2)
    d -= len;
  if (d < -len / 2)
    d += len;
  return d;
}

/* a clock on the beat, of a punctual or a rough master */
static void steady(int rough) {
  master(12000);
  beats(20, 0);
  c.rough = rough ? 100 : 0;
}

static void part_start(void) {
  master(12000);
  int did = beat(700);
  CHECK(did == MDJ_BC_STARTED && off() == 700 && mdj_bc_runs(&c),
        "the first packet begins the clock where it is (%lld us)", (long long)off());
  beat(-200);
  int64_t second = off();
  beat(400);
  int64_t third = off();
  CHECK(second == -200 && third == 0,
        "until the fourth: an earlier one is taken whole (%lld), a later one shared among them (%lld)",
        (long long)second, (long long)third);
  beat(0);
  beat(500);
  CHECK(off() == 100 && c.n == 5, "then the mean runs on: the fifth moves it by a fifth (%lld)", (long long)off());
  beats(20, 0);
  int64_t before = off();
  beat(800 + (int32_t)before);
  CHECK(c.n == MDJ_BC_AVERAGE && off() - before == 100, "and from the eighth on by an eighth (%lld)",
        (long long)(off() - before));
}

static void part_early(void) {
  steady(0);
  int did = beat(-5000);
  CHECK(did == MDJ_BC_MOVED && off() == -4125,
        "5 ms early: the clock is there at once, but for the last millisecond, which is averaged (%lld us)",
        (long long)off());
  steady(1);
  did = beat(-5000);
  CHECK(did == MDJ_BC_MOVED && off() == -3250, "a rough master's: the last two milliseconds (%lld us)",
        (long long)off());
  steady(0);
  did = beat(-900);
  CHECK(did == MDJ_BC_AVERAGED && off() == -112, "0.9 ms early: averaged (%lld us)", (long long)off());
}

static void part_late(void) {
  steady(0);
  int did = beat(10000);
  int64_t one = off();
  beats(1, 0);
  CHECK(did == MDJ_BC_DOUBTED && one == 125 && off() < 125,
        "10 ms late, alone: doubted, the clock moves 0.1 ms (%lld us, then %lld)", (long long)one, (long long)off());
  steady(0);
  beat(10000);
  did = beat(8000);
  CHECK(did == MDJ_BC_MOVED && llabs(off() - 7125) <= 1,
        "the next one late too, 8 ms: the master fell back, by the least of the two (%lld us)", (long long)off());
  beats(12, 8000);
  CHECK(llabs(off() - 8000) < 200, "and the rest of it within a dozen beats (%lld us)", (long long)off());
  steady(0);
  beat(8000);
  beat(8000);
  int64_t moved = off();
  did = beat(8000 + 6000);
  CHECK(
      did == MDJ_BC_DOUBTED && off() - moved < 200,
      "right after such a move a single late one is doubted as ever: what came before is judged by where the clock stands now (%lld us)",
      (long long)(off() - moved));
  steady(1);
  beat(10000);
  beat(10000);
  int64_t two = off();
  did = beat(10000);
  CHECK(two <= 500 && did == MDJ_BC_MOVED && off() > 4000 && off() < 4800,
        "a rough master: two late ones say nothing (%lld us), the third moves the clock half the way (%lld)",
        (long long)two, (long long)off());
}

/* n beats, their packets late in this way; the least and the most the roughness was after the first `skip` */
static uint64_t hear_seed = 7;

static void hear(int how, int n, int skip, int *least, int *most) {
  *least = 255;
  *most = 0;
  for (int i = 0; i < n; i++) {
    double at = (double)(beat_at + beat_len());
    beat((int32_t)late_us(how, hear_seed, (uint64_t)i, at));
    if (i < skip)
      continue;
    if (c.rough < *least)
      *least = c.rough;
    if (c.rough > *most)
      *most = c.rough;
  }
}

static void part_rough(void) {
  int least, most;
  master(12800);
  CHECK(mdj_bc_is_rough(&c), "a master just heard is taken for a rough one");
  beats(1, 0);
  int n = 1;
  while (mdj_bc_is_rough(&c) && n < 100) {
    beats(1, 0);
    n++;
  }
  CHECK(n >= 60 && n <= 66, "one that is always in time is a punctual one after %d beats", n);
  master(12800);
  hear(LATE_REALTIME, 20000, 80, &least, &most);
  CHECK(most < MDJ_BC_ROUGH_ON,
        "this player, its beat thread before the main loop: punctual through 20,000 beats (at most %d)", most);
  int always = 255;
  for (int s = 0; s < 200; s++) { /* (the start is where it could slip: two hundred of them) */
    master(12800);
    hear_seed = (uint64_t)s;
    hear(LATE_ORDINARY, 300, 0, &least, &most);
    if (least < always)
      always = least;
  }
  hear_seed = 7;
  master(12800);
  hear(LATE_ORDINARY, 20000, 0, &least, &most);
  CHECK(least >= MDJ_BC_ROUGH_ON && always >= MDJ_BC_ROUGH_ON,
        "a unit up to A63: rough from the first beat on, through 20,000 beats and in 200 sessions (at least %d and %d)",
        least, always);
  steady(0);
  beats(1, 10000);
  beats(1, 0);
  int single = c.rough;
  steady(0);
  for (int i = 0; i < 30; i++)
    beat(10000 + i * 4000);
  CHECK(single == MDJ_BC_ROUGH_UP && c.rough == 0,
        "one late packet between two in time adds %d; a master that falls back for thirty beats adds nothing (%d)",
        single, c.rough);
}

/* the master's beats go on from `beats_on` further, as after a hot cue off the beat */
static void leap(double beats_on) {
  beat_at += (int64_t)(beats_on * (double)beat_len());
}

static void part_jump(void) {
  static const double J[] = {0.1, 0.25, 0.5, -0.1, -0.25, 0.45};
  int good = 0;
  for (int i = 0; i < 6; i++) {
    steady(0);
    int64_t was = c.beat_us;
    leap(J[i]);
    int first = beat(0);
    int stood = (c.beat_us - was) % beat_len() == 0;
    int second = beat(0);
    if (first == MDJ_BC_DOUBTED && stood && second == MDJ_BC_JUMPED && llabs(off()) <= 1)
      good++;
  }
  CHECK(
      good == 6,
      "0.1, 0.25, 0.5, -0.1, -0.25 and 0.45 beat: the first packet waits, the clock runs on; the second agrees, the clock is there (%d of 6)",
      good);
  steady(0);
  leap(0.5);
  int first = beat(-2000), second = beat(2000);
  CHECK(first == MDJ_BC_DOUBTED && second == MDJ_BC_JUMPED && llabs(off() + 2000) <= 1,
        "half a beat, one packet on either side of it: they agree, and the earlier one counts (%lld us)",
        (long long)off());
  steady(0);
  int64_t was = c.beat_us;
  first = beat(100000);
  second = beat(0);
  CHECK(first == MDJ_BC_DOUBTED && second == MDJ_BC_AVERAGED && (c.beat_us - was) % beat_len() == 0 && !c.jump,
        "one packet 100 ms late, alone: nothing");
  steady(0);
  first = beat(100000);
  second = beat(60000);
  int third = beat(60000);
  CHECK(first == MDJ_BC_DOUBTED && second == MDJ_BC_DOUBTED && third == MDJ_BC_JUMPED,
        "two far off that disagree: the later one waits for the third");
  /* a loop of 3/4 beat: a beat in every turn, each a quarter further off */
  steady(0);
  was = c.beat_us;
  int jumped = 0;
  for (int i = 0; i < 40; i++)
    jumped += mdj_bc_beat(&c, beat_at + (int64_t)((i + 1) * 0.75 * (double)beat_len()), bpm) == MDJ_BC_JUMPED;
  CHECK(!jumped && (c.beat_us - was) % beat_len() == 0,
        "a loop of 3/4 beat, forty turns: no jump, the clock keeps the beat it had");
  /* a loop of 3.9 beats: the music itself jumps by a tenth at every turn */
  steady(0);
  int turns = 0;
  for (int i = 0; i < 10; i++) {
    leap(-0.1);
    int a = beat(0), b = beat(0);
    beats(2, 0);
    turns += a == MDJ_BC_DOUBTED && b == MDJ_BC_JUMPED && llabs(off()) <= 1;
  }
  CHECK(turns == 10, "a loop of 3.9 beats: followed at each turn (%d of 10)", turns);
  /* what was known of the packets before a jump does not count after it */
  steady(0);
  leap(0.25);
  beat(2000);
  int moved = beat(2000);
  beat(0);
  CHECK(moved == MDJ_BC_JUMPED && off() == 0,
        "right after a jump the clock is a young one: an earlier packet is taken whole (%lld us)", (long long)off());
  steady(0);
  beat(10000);
  beat(100000);
  int again = beat(8000);
  CHECK(again == MDJ_BC_DOUBTED && off() < 300,
        "one late, one far off, one late: no two in a row, so the clock stays (%lld us)", (long long)off());
}

/* ---------- once ---------- */
/* the packet of the beat heard last once more, `after_us` later: what the clock did with it */
static int copy(int32_t late_us, int32_t after_us) {
  return mdj_bc_beat(&c, beat_at + late_us + after_us, bpm);
}

static void part_once(void) {
  steady(0);
  int first = beat(10000), second = copy(10000, 300);
  CHECK(first == MDJ_BC_DOUBTED && second == MDJ_BC_NONE && off() == 125,
        "10 ms late, and once more 0.3 ms after: one witness, doubted (%lld us)", (long long)off());
  steady(0);
  first = beat(100000);
  second = copy(100000, 300);
  int third = beat(0);
  CHECK(first == MDJ_BC_DOUBTED && second == MDJ_BC_NONE && third == MDJ_BC_AVERAGED && off() == 0 && !c.jump,
        "100 ms late, and once more: no jump, and the next one in time ends the doubt (%lld us)", (long long)off());
  steady(0);
  first = beat(100000);
  second = mdj_bc_beat(&c, beat_at + beat_len(), bpm);
  CHECK(first == MDJ_BC_DOUBTED && beat_len() - 100000 > beat_len() / 2 && second == MDJ_BC_AVERAGED,
        "100 ms late, then the next beat's in time: that one counts, it is more than half a beat after (%d)", second);
  steady(0);
  first = beat(300000);
  int waited = c.jump;
  second = mdj_bc_beat(&c, beat_at + beat_len(), bpm);
  CHECK(first == MDJ_BC_DOUBTED && waited && second == MDJ_BC_NONE && !c.jump && off() == 0,
        "300 ms late, then the next beat's in time, 200 ms after: it ends the doubt (%lld us)", (long long)off());
  /* every packet twice for 2,000 beats, one beat in seven late by up to 40 ms: to the last bit the clock of a network
   * that does not */
  int same = 0;
  static int64_t where[2][2000];
  for (int twice = 0; twice < 2; twice++) {
    steady(0);
    for (int i = 0; i < 2000; i++) {
      int32_t late = i % 7 == 0 ? (int32_t)(late_chance(9, 1, (uint64_t)i) * 40000) : 0;
      beat(late);
      if (twice)
        copy(late, 300);
      where[twice][i] = c.beat_us;
    }
  }
  for (int i = 0; i < 2000; i++)
    same += where[0][i] == where[1][i];
  CHECK(
      same == 2000,
      "every packet twice, one beat in seven up to 40 ms late: the same clock as without the copies, after each of 2,000 beats (%d)",
      same);
  /* beats held back for 0.3 to 3.3 s and then delivered 60 us apart; the next one in time again */
  int bad = 0, bursts = 0;
  int64_t most = 0;
  for (int i = 0; i < 600; i++) {
    steady(i % 2);
    int64_t from = beat_at + (int64_t)(late_chance(9, 2, (uint64_t)i) * (double)beat_len()),
            until = from + 300000 + (int64_t)i * 5000;
    int n = 0, jumped = 0, moved = 0;
    while (beat_at + beat_len() < until) {
      beat_at += beat_len();
      if (beat_at < from) {
        mdj_bc_beat(&c, beat_at, bpm);
        continue;
      }
      int did = mdj_bc_beat(&c, until + 60 * n, bpm);
      jumped += did == MDJ_BC_JUMPED;
      moved += did == MDJ_BC_MOVED;
      n++;
    }
    bursts += n > 1;
    bad += jumped || moved;
    for (int k = 0; k < 4; k++) {
      if (beat(0) == MDJ_BC_JUMPED)
        bad++;
      if (llabs(off()) > most)
        most = llabs(off());
    }
  }
  CHECK(
      !bad && bursts > 400 && most < 600,
      "beats held back for 0.3 to 3.3 s and let go together, 600 times: no jump, no move (%d), the clock within %.2f ms",
      bad, (double)most / 1000);
  /* The master jumps on by a part of a beat: believed when a second packet has come from its new place. One within half
   * a beat of the packet before is no witness, so from half a beat on that takes a packet more. The same where the
   * network sends every packet twice: the copy of one far off the beat neither confirms the jump nor ends the doubt */
  static const double BY[6] = {0.1, 0.3, 0.45, 0.55, 0.7, 0.9};
  int right[2] = {0, 0};
  for (int twice = 0; twice < 2; twice++)
    for (int j = 0; j < 6; j++) {
      steady(0);
      beat_at -= (int64_t)(BY[j] * (double)beat_len());
      int believed = 0;
      for (int n = 1; n <= 5 && !believed; n++) {
        if (beat(0) == MDJ_BC_JUMPED)
          believed = n;
        if (twice && copy(0, 300) == MDJ_BC_JUMPED)
          believed = 99;
      }
      right[twice] += believed == (BY[j] < 0.5 ? 2 : 3);
    }
  CHECK(
      right[0] == 6,
      "the master jumps on by 0.1, 0.3 and 0.45 beat: believed at the second packet from there; by 0.55, 0.7 and 0.9: at the third (%d of 6)",
      right[0]);
  CHECK(right[1] == 6, "... with every packet twice: the same (%d of 6)", right[1]);
  /* a real early one after a gap is believed as soon as the next one agrees */
  steady(0);
  beat_at += beat_len();
  first = beat(-6000);
  int64_t one = off();
  second = beat(-6000);
  CHECK(
      first == MDJ_BC_DOUBTED && one == 0 && second == MDJ_BC_MOVED && off() == -5125,
      "6 ms early right after a beat that did not come: it waits; the next one, early too, is believed as ever (%lld us, then %lld)",
      (long long)one, (long long)off());
}

static void part_silence(void) {
  steady(0);
  int64_t was = c.beat_us;
  beat_at += 4 * beat_len();
  int did = beat(0);
  int64_t on = (c.beat_us - was) / beat_len();
  CHECK(did == MDJ_BC_AVERAGED && on == 5 && off() == 0,
        "four beats without a packet: the clock ran on, the next one is in time (%lld beats on)", (long long)on);
  int worst = 0, n = 0;
  steady(0);
  for (int i = 0; i < 2000; i++) {
    if (late_chance(5, 1, (uint64_t)i) < 0.2) {
      beat_at += beat_len();
      continue;
    }
    beat((int32_t)late_us(LATE_REALTIME, 5, (uint64_t)i, 0));
    n++;
    if (llabs(off()) > worst)
      worst = (int)llabs(off());
  }
  CHECK(n > 1500 && worst < 500, "one packet in five lost, 2,000 beats: the clock within %.2f ms", worst / 1000.0);
  steady(0);
  beat_at += MDJ_BC_LOST_BEATS * beat_len() + beat_len() / 3;
  did = beat(0);
  CHECK(did == MDJ_BC_STARTED && off() == 0, "more than %d beats of silence: the clock begins again",
        MDJ_BC_LOST_BEATS);
  steady(0);
  c.rough = 77;
  mdj_bc_stop(&c);
  int32_t none = mdj_bc_err(&c, 100, beat_at);
  did = beat(3000);
  CHECK(none == MDJ_BC_NOPHASE && did == MDJ_BC_STARTED && off() == 3000 && c.rough == 77,
        "the master stops: no clock; its next beat begins one, and what kind of master it is stays known");
}

static void part_tempo(void) {
  steady(0);
  int64_t now = beat_at + 200000;
  int32_t before = mdj_bc_err(&c, 0, now);
  mdj_bc_tempo(&c, 12720, now);
  int32_t after = mdj_bc_err(&c, 0, now);
  CHECK(labs(before - after) <= 1 && c.len_us == 471698,
        "another tempo in the middle of a beat: the beat goes on from where it is (%.4f and %.4f beat)",
        before / 65536.0, after / 65536.0);
  steady(0);
  int64_t stood = c.beat_us;
  mdj_bc_tempo(&c, 13000, stood - 50000);
  CHECK(
      c.beat_us == stood && c.bpm100 == 13000,
      "another tempo stated for a moment before the last beat (a status that lay unread): that beat stays where it was (%lld us)",
      (long long)(c.beat_us - stood));
  static const uint32_t ODD[] = {0, 1, 1999, 60001, 65534, 65535};
  int none = 0;
  for (int i = 0; i < 6; i++) {
    steady(0);
    int did = mdj_bc_beat(&c, beat_at + 500000, ODD[i]);
    none += did == MDJ_BC_NONE && !mdj_bc_runs(&c) && mdj_bc_err(&c, 0, beat_at) == MDJ_BC_NOPHASE;
  }
  CHECK(none == 6, "0, 0.01, 19.99, 600.01, 655.34 and 655.35 BPM: no clock (%d of 6)", none);
  mdj_bc_tempo(&c, 12000, beat_at);
  int still = !mdj_bc_runs(&c);
  int did = beat(0);
  CHECK(still && did == MDJ_BC_STARTED, "back at 120.00: the next beat begins one");
  int runs = 0;
  static const uint32_t EDGE[] = {2000, 60000};
  for (int i = 0; i < 2; i++) {
    master(EDGE[i]);
    beats(50, 0);
    runs += mdj_bc_runs(&c) && off() == 0;
  }
  CHECK(runs == 2, "20.00 and 600.00 BPM: followed");
  /* a live band: every beat has its own tempo, and its packet says so */
  steady(0);
  int64_t worst = 0;
  for (int i = 0; i < 400; i++) {
    beat_at += beat_len(); /* (the beat at the tempo the last packet stated; this one states the next) */
    bpm = 12000 + (uint32_t)(300 * sin(i * 0.21) + 0.5) + (uint32_t)(80 * late_chance(3, 2, (uint64_t)i));
    mdj_bc_beat(&c, beat_at + (int32_t)late_us(LATE_REALTIME, 3, (uint64_t)i, 0), bpm);
    if (i > 20 && llabs(off()) > worst)
      worst = llabs(off());
  }
  CHECK(worst < 500, "a track whose tempo wanders by 3 %% from beat to beat: the clock within %.2f ms",
        (double)worst / 1000);
}

static void part_hold(void) {
  steady(0);
  int32_t ms = 65536 * 2 / 1000; /* a millisecond at 120 BPM, as a share of the beat */
  CHECK(mdj_bc_hold(&c, 0) == 0 && mdj_bc_hold(&c, ms) == -(ms / 8) && mdj_bc_hold(&c, -ms) == ms / 8,
        "on the beat: nothing; 1 ms ahead: slower by an eighth of it a beat, behind: faster (%d)", mdj_bc_hold(&c, ms));
  CHECK(mdj_bc_hold(&c, 3 * ms) == -(ms / 8 + 2 * ms) && mdj_bc_hold(&c, 3 * ms + 0) < 0,
        "3 ms ahead: the two beyond it gone in a beat (%d)", mdj_bc_hold(&c, 3 * ms));
  int32_t punctual = mdj_bc_hold(&c, 3 * ms);
  int most = 1;
  for (int32_t e = -32768; e < 32768; e += 7)
    if (mdj_bc_hold(&c, e) > MDJ_BC_HOLD_Q16 || mdj_bc_hold(&c, e) < -MDJ_BC_HOLD_Q16 ||
        (e > 0 && mdj_bc_hold(&c, e) > 0) || (e < 0 && mdj_bc_hold(&c, e) < 0))
      most = 0;
  CHECK(most && mdj_bc_hold(&c, 32767) == -MDJ_BC_HOLD_Q16, "never more than 1.5 %%, always towards the beat");
  c.rough = 100;
  CHECK(mdj_bc_hold(&c, 3 * ms) == punctual / 2, "behind a rough master in two (%d)", mdj_bc_hold(&c, 3 * ms));
}

static void part_play(void) {
  steady(0);
  int32_t clock = mdj_bc_err(&c, 20000, beat_at + 100000), play = mdj_bc_play_err(&c, 20000, beat_at + 100000);
  leap(0.25);
  beat(0);
  int64_t now = beat_at + 100000;
  uint32_t on_it = (uint32_t)(100000 * 65536ll / beat_len()); /* our phase, were we on the master's new beat */
  int32_t waits = mdj_bc_play_err(&c, on_it, now), still = mdj_bc_err(&c, on_it, now);
  beat(0);
  int32_t agreed = mdj_bc_err(&c, on_it, beat_at + 100000);
  CHECK(
      clock == play && labs(waits) <= 2 && labs(still + 16384) <= 2 && labs(agreed) <= 2,
      "PLAY goes by the clock; by the packet that saw a jump while it waits (%d); the clock itself still by the old beat (%.3f), then by the new",
      waits, still / 65536.0);
}

/* ---------- a deck that follows, for as long as it takes ---------- */
typedef struct {
  double sweep, worst;
  int moves2, moves3;
  double rms, mean;
} day_t;

/* our deck runs at the stated tempo and is held to the clock, looked at every 20 ms; the packets come 0.3-0.5 ms after
 * they left */
static day_t follow(int how, uint32_t bpm100, double seconds, uint64_t seed) {
  day_t d;
  memset(&d, 0, sizeof d);
  master(bpm100);
  static double sweeps[9000];
  int windows = 0, over2 = 0, over3 = 0;
  double phase = 0, lo = 1e9, hi = -1e9, sum = 0, sq = 0, corr = 0, from = 30e6, next_window = from + 10e6;
  int64_t start = beat_at, len = beat_len(), passes = 0;
  uint64_t k = 0;
  double left = late_us(how, seed, 0, (double)(start + len));
  for (int64_t t = start; t < start + (int64_t)(seconds * 1e6); t += 20000) {
    while ((double)(beat_at + len) + left + 400 <= (double)t) {
      beat((int32_t)(left + 300 + 200 * late_chance(seed, 3, k)));
      k++;
      left = late_us(how, seed, k, (double)(beat_at + len));
    }
    phase += corr * 20000 / (double)len; /* beats ahead of the master's music */
    if (!mdj_bc_runs(&c))
      continue;
    double ours = (double)(t - start) / (double)len + phase;
    int32_t err = mdj_bc_err(&c, (uint32_t)((ours - floor(ours)) * 65536) & 0xffff, t);
    corr = mdj_bc_hold(&c, err) / 65536.0;
    if ((double)(t - start) < from)
      continue;
    double p = corr * 100, ms = phase * (double)len / 1000;
    if (p < lo)
      lo = p;
    if (p > hi)
      hi = p;
    sum += ms;
    sq += ms * ms;
    passes++;
    int is2 = fabs(p) > 0.2, is3 = fabs(p) > 0.3;
    d.moves2 += is2 && !over2;
    d.moves3 += is3 && !over3;
    over2 = is2;
    over3 = is3;
    if ((double)(t - start) < next_window)
      continue;
    next_window += 10e6;
    if (windows < 9000)
      sweeps[windows++] = hi - lo;
    if (hi - lo > d.worst)
      d.worst = hi - lo;
    lo = 1e9;
    hi = -1e9;
  }
  for (int i = 1; i < windows; i++) { /* (the median: sorted in place) */
    double x = sweeps[i];
    int j = i - 1;
    for (; j >= 0 && sweeps[j] > x && windows < 200; j--)
      sweeps[j + 1] = sweeps[j];
    sweeps[j + 1] = x;
  }
  d.sweep = windows ? sweeps[windows / 2] : 0;
  d.mean = passes ? sum / (double)passes : 0;
  double var = passes ? sq / (double)passes - d.mean * d.mean : 0;
  d.rms = var > 0 ? sqrt(var) : 0;
  return d;
}

static void part_day(void) {
  day_t own = follow(LATE_REALTIME, 14400, 86400, 1);
  CHECK(own.moves3 == 0 && own.moves2 <= 3 && own.rms < 0.15,
        "this player as master, 24 hours at 144 BPM: %d moves over 0.2 %% of tempo, %d over 0.3 (its beat %.2f ms rms)",
        own.moves2, own.moves3, own.rms);
  day_t old = follow(LATE_ORDINARY, 14400, 86400, 1);
  CHECK(old.moves3 <= 3, "a unit up to A63: %d over 0.2 %%, %d over 0.3 (%.2f ms rms)", old.moves2, old.moves3,
        old.rms);
  day_t bad = follow(LATE_BURSTS, 14400, 86400, 1);
  CHECK(bad.moves3 <= 40, "one whose beats come late in bursts: %d over 0.2 %%, %d over 0.3 (%.2f ms rms)", bad.moves2,
        bad.moves3, bad.rms);
  static const uint32_t BPM[] = {9000,  10000, 11800, 12000, 12400, 12500, 12600,
                                 12800, 13000, 14000, 14400, 15000, 16500, 17400};
  double sweep = 0, worst = 0, rms = 0;
  uint32_t at = 0;
  for (int i = 0; i < 14; i++) {
    day_t cdj = follow(LATE_CDJ, BPM[i], 1200, (uint64_t)i + 1);
    if (cdj.sweep > sweep)
      sweep = cdj.sweep;
    if (cdj.worst > worst) {
      worst = cdj.worst;
      at = BPM[i];
    }
    rms = fmax(rms, cdj.rms);
  }
  CHECK(
      sweep < 0.12 && worst < 0.25 && rms < 0.4,
      "a CDJ-2000nexus and its 3 ms raster, 20 minutes at each of fourteen tempos: the tempo sweeps %.3f %% in ten seconds at the most of them, %.3f at worst (%.2f BPM)",
      sweep, worst, at / 100.0);
}

/* ---------- the log's line ---------- */
static mdj_syncsum_t m;

static void hears(int32_t late) {
  int did = beat(late);
  mdj_ss_packet(&m, &c, did);
}

static void part_sums(void) {
  static const int32_t LATE[] = {0, 0, -700, 400, 900, -100, 1500, 0, 4000, 0, 12000, 0, 0, 0};
  steady(0);
  mdj_ss_begin(&m, beat_at);
  for (size_t i = 0; i < sizeof LATE / sizeof LATE[0]; i++)
    hears(LATE[i]);
  beat_at += 2 * beat_len(); /* two beats without a packet */
  hears(0);
  uint32_t *l = m.late;
  CHECK(m.packets == 15 && m.missed == 2 && l[MDJ_SS_EARLY] == 1 && l[MDJ_SS_ON] == 10 && l[MDJ_SS_TO1] == 1 &&
            l[MDJ_SS_TO2] == 1 && l[MDJ_SS_TO5] == 1 && l[MDJ_SS_LATER] == 1,
        "fifteen packets, two missed; by lateness %u, %u, %u, %u, %u, %u", l[0], l[1], l[2], l[3], l[4], l[5]);
  CHECK(m.late_least < -600 && m.late_least > -800 && m.late_most > 11600 && m.late_most < 12000,
        "the earliest %.1f ms, the latest %.1f", m.late_least / 1e3, m.late_most / 1e3);
  mdj_ss_pass(&m, -300, 20);
  mdj_ss_pass(&m, 500, -40);
  mdj_ss_pass(&m, 100, 0);
  char line[600];
  mdj_ss_say(&m, &c, beat_at - 17 * beat_len() + 10000000, 65536 + 1024, line, sizeof line);
  const char *want =
      "10 s: 15 packets, 2 beat(s) missed; against our clock of its beat 1 over 0.5 ms early, 10 within 0.5, 1 to 1, 1 to 2, 1 to 5, 1 later (-0.7..+11.7 ms); its beats ";
  CHECK(!strncmp(line, want, strlen(want)), "the line: %s", line);
  const char *rest = strstr(line, "our beat");
  CHECK(rest &&
            !strcmp(
                rest,
                "our beat against the clock -0.3..+0.5 ms, rms 0.34; the correction -0.06..+0.03 %, the match +1.56 %"),
        "... and its end");
  /* the beat's length: a master whose clock, or ours, is wrong */
  static const double LONGER[] = {0, 0.0003, -0.0234375, 0.024};
  int good = 0;
  double said[4];
  for (int i = 0; i < 4; i++) {
    master(12800);
    mdj_ss_begin(&m, beat_at);
    double at = (double)beat_at;
    for (int k = 0; k < 24; k++) {
      at += (double)beat_len() * (1 + LONGER[i]);
      int did = mdj_bc_beat(&c, (int64_t)at + (int64_t)(300 * late_chance(9, 1, (uint64_t)k)), bpm);
      mdj_ss_packet(&m, &c, did);
    }
    int over = 0;
    said[i] = mdj_ss_length(&m, &over);
    good += fabs(said[i] - LONGER[i] * 100) < 0.004 && over >= 8;
  }
  CHECK(
      good == 4,
      "the beats' real length: as stated, 300 ppm more, and what a unit's slow clock makes of it (-2.344 and +2.400 %%): said %+.3f, %+.3f, %+.3f, %+.3f %%",
      said[0], said[1], said[2], said[3]);
  /* a jump, and another tempo, begin the run again: no bend in the line */
  steady(0);
  mdj_ss_begin(&m, beat_at);
  for (int i = 0; i < 10; i++)
    hears(0);
  leap(0.3);
  for (int i = 0; i < 13; i++)
    hears(0);
  int over = 0;
  double jump = mdj_ss_length(&m, &over);
  uint32_t jumps = m.jumps;
  bpm = 12600;
  for (int i = 0; i < 14; i++)
    hears(0);
  int over2 = 0;
  double tempo = mdj_ss_length(&m, &over2);
  CHECK(jumps == 1 && fabs(jump) < 0.001 && over == 12 && fabs(tempo) < 0.001 && over2 == 13,
        "the master jumps, then its fader moves: each run by itself (%+.3f %% over %d beats, %+.3f over %d)", jump,
        over, tempo, over2);
  mdj_ss_next(&m, beat_at);
  beat_at += beat_len();
  hears(0);
  CHECK(m.missed == 1 && m.packets == 1, "a beat missed between one ten seconds and the next is counted (%u)",
        m.missed);
  mdj_ss_begin(&m, beat_at);
  for (int i = 0; i < 12; i++) {
    hears(0);
    int did = mdj_bc_beat(&c, beat_at + 300, bpm);
    mdj_ss_packet(&m, &c, did);
  }
  int over3 = 0;
  double twice = mdj_ss_length(&m, &over3);
  CHECK(!m.missed && m.packets == 12 && over3 == 11 && fabs(twice) < 0.001,
        "every packet twice: the line counts each once (%u), no beat missed (%u), the length known (%+.3f %% over %d)",
        m.packets, m.missed, twice, over3);
  mdj_ss_begin(&m, beat_at);
  for (int i = 0; i < 4; i++)
    hears(0);
  mdj_ss_say(&m, &c, beat_at, 65536, line, sizeof line);
  CHECK(strstr(line, "off the stated length (over 0)") != 0, "four packets: no length said (over 0)");
}

/* ---------- fuzz ---------- */
static uint64_t fz = 88172645463325252ull;

static uint32_t rnd(uint32_t n) {
  fz ^= fz << 13;
  fz ^= fz >> 7;
  fz ^= fz << 17;
  return (uint32_t)(fz >> 20) % n;
}

static void part_fuzz(void) {
  long bad = 0, did[6] = {0};
  int64_t t = 1;
  uint32_t b = 12800;
  mdj_bc_init(&c);
  mdj_ss_begin(&m, 0);
  for (long i = 0; i < 3000000; i++) {
    uint32_t what = rnd(1000);
    int64_t len = b >= 1000 ? 6000000000ll / b : 4000000;
    if (what < 3)
      mdj_bc_stop(&c);
    else if (what < 10) {
      b = rnd(4) ? 2000 + rnd(58001) : rnd(65536);
      t += rnd(200000);
      mdj_bc_tempo(&c, b, t);
    } else if (what < 30 && b > 20)
      b += rnd(41) - 20;
    uint32_t how = rnd(100);
    int64_t step = len;
    if (how < 20)
      step += rnd(20000);
    else if (how < 22)
      step += len * rnd(100) / 100;
    else if (how < 23)
      step *= 2 + rnd(40);
    else if (how < 40)
      step += (int64_t)rnd(4000) - 2000;
    else if (how < 41)
      step = 0;
    else if (how < 42)
      step = -(int64_t)rnd(1000000);
    t += step;
    if (t < 1)
      t = 1;
    int r = mdj_bc_beat(&c, t, b);
    did[r]++;
    mdj_ss_packet(&m, &c, r);
    int64_t now = t + (int64_t)rnd(2000000) - 3000;
    int32_t e = mdj_bc_err(&c, rnd(65536), now), p = mdj_bc_play_err(&c, rnd(65536), now);
    int runs = mdj_bc_runs(&c);
    if (runs) {
      if (e < -32768 || e > 32767 || p < -32768 || p > 32767)
        bad++;
      int32_t h = mdj_bc_hold(&c, e);
      if (h > MDJ_BC_HOLD_Q16 || h < -MDJ_BC_HOLD_Q16)
        bad++;
      mdj_ss_pass(&m, (int32_t)((int64_t)e * c.len_us / 65536), h);
      int taken = r != MDJ_BC_NONE; /* (a packet that says nothing leaves the lateness of the one before) */
      if (c.n > MDJ_BC_AVERAGE || c.nbefore > 2 || c.rough > MDJ_BC_ROUGH_MOST ||
          (taken && (c.late_us > c.len_us / 2 + 1 || c.late_us < -c.len_us / 2 - 1)))
        bad++;
      if (c.bpm100 < MDJ_BC_BPM_LOW || c.bpm100 > MDJ_BC_BPM_HIGH || c.len_us < 100000 || c.len_us > 3000000)
        bad++;
      /* (never on the master's next beat) */
      if (c.beat_us > t + c.len_us / 2 + 1)
        bad++;
    } else if (e != MDJ_BC_NOPHASE || p != MDJ_BC_NOPHASE || r != MDJ_BC_NONE)
      bad++;
    if (i % 50000 == 49999) {
      char line[600];
      mdj_ss_say(&m, &c, t, 65536, line, sizeof line);
      if (!strstr(line, "the match") || strlen(line) > 520)
        bad++;
      mdj_ss_begin(&m, t);
    }
  }
  CHECK(
      !bad && did[MDJ_BC_NONE] > 1000 && did[MDJ_BC_STARTED] > 1000 && did[MDJ_BC_AVERAGED] > 1000 &&
          did[MDJ_BC_MOVED] > 1000 && did[MDJ_BC_DOUBTED] > 1000 && did[MDJ_BC_JUMPED] > 1000,
      "3,000,000 random packets, %ld rules broken (no clock %ld, begun %ld, averaged %ld, moved %ld, doubted %ld, jumped %ld)",
      bad, did[0], did[1], did[2], did[3], did[4], did[5]);
}

/* ---------- real players ---------- */
typedef struct {
  double at;
  int dev;
  uint32_t bpm100;
} heard_t;

static heard_t *H;
static int nh;

static int hex2(const char *h) {
  unsigned v;
  return sscanf(h, "%2x", &v) == 1 ? (int)v : -1;
}

/* the beat packets of the file, a copy of one within 5 ms left out (the captures hold each datagram twice) */
static int real_read(const char *path) {
  FILE *f = fopen(path, "r");
  static char line[4000];
  if (!f)
    return -1;
  while (fgets(line, sizeof line, f)) {
    double at;
    char src[40], dst[40];
    int port, n = 0;
    if (sscanf(line, "%lf %39s %39s %d %n", &at, src, dst, &port, &n) != 4 || !n)
      continue;
    const char *h = line + n;
    if (port != 50001 || strlen(h) < 2 * 0x60 || hex2(h + 2 * 0x0a) != 0x28)
      continue;
    uint32_t pitch = 0, stated = 0;
    for (int i = 0; i < 4; i++)
      pitch = pitch << 8 | (uint32_t)hex2(h + 2 * (0x54 + i));
    for (int i = 0; i < 2; i++)
      stated = stated << 8 | (uint32_t)hex2(h + 2 * (0x5a + i));
    heard_t x = {at * 1e6, hex2(h + 2 * 0x21), (uint32_t)(((uint64_t)stated * pitch + 0x80000) >> 20)};
    int again = 0;
    for (int i = nh - 1; i >= 0 && i >= nh - 4; i--)
      again |= H[i].dev == x.dev && fabs(H[i].at - x.at) < 5000;
    if (again)
      continue;
    if (nh % 4096 == 0) {
      H = realloc(H, (size_t)(nh + 4096) * sizeof *H);
      if (!H)
        exit(99);
    }
    H[nh++] = x;
  }
  fclose(f);
  return nh;
}

/* one player's beats i..j-1, at one tempo with none missing: how our deck follows, against the straight line through
 * them */
static void real_run(int i, int j, double *sweep, double *apart) {
  int n = j - i;
  double sk = 0, st = 0, skk = 0, skt = 0;
  for (int k = 0; k < n; k++) {
    double t = H[i + k].at - H[i].at;
    sk += k;
    st += t;
    skk += (double)k * k;
    skt += k * t;
  }
  double len = (n * skt - sk * st) / (n * skk - sk * sk), first = (st - len * sk) / n;
  double lo = 1e9, hi = -1e9, ours = 0, corr = 0, was = 0;
  int q = i, on = 0;
  mdj_bc_init(&c);
  *apart = 0;
  for (double t = H[i].at; t < H[j - 1].at; t += 2000) {
    for (; q < j && H[q].at <= t; q++)
      mdj_bc_beat(&c, (int64_t)H[q].at + 1000000000, H[q].bpm100);
    int64_t now = (int64_t)t + 1000000000;
    if (!on && q - i >= 3) {
      on = 1;
      ours = (double)(now - c.beat_us) / (double)c.len_us;
      was = t;
    }
    if (!on)
      continue;
    ours += (t - was) / (double)c.len_us * (1 + corr / 65536);
    was = t;
    corr = mdj_bc_hold(&c, mdj_bc_err(&c, (uint32_t)((ours - floor(ours)) * 65536) & 0xffff, now));
    if (t - H[i].at < 3e6)
      continue;
    double line = (t - H[i].at - first) / len, d = ours - line, p = corr / 655.36;
    d = (d - floor(d + 0.5)) * len / 1000;
    lo = fmin(lo, p);
    hi = fmax(hi, p);
    *apart = fmax(*apart, fabs(d));
  }
  *sweep = hi - lo;
}

static void part_real(const char *path) {
  if (real_read(path) < 0) {
    CHECK(0, "%s: cannot be read", path);
    return;
  }
  int runs[2] = {0, 0}, beats_[2] = {0, 0};
  double sweep[2] = {0, 0}, apart[2] = {0, 0};
  for (int i = 0; i < nh;) {
    int j = i + 1;
    while (j < nh && H[j].dev == H[i].dev && H[j].bpm100 == H[i].bpm100 && H[i].bpm100 &&
           fabs((H[j].at - H[j - 1].at) * H[i].bpm100 / 6e9 - 1) < 0.05)
      j++;
    if (j - i >= 16) {
      double s, a;
      real_run(i, j, &s, &a);
      int mixer = H[i].dev > 6;
      runs[mixer]++;
      beats_[mixer] += j - i;
      sweep[mixer] = fmax(sweep[mixer], s);
      apart[mixer] = fmax(apart[mixer], a);
      printf(
          "  (%s %d at %.2f BPM: %d beats; our tempo sweeps %.3f %%, our beat within %.2f ms of the line through them)\n",
          mixer ? "mixer" : "player", H[i].dev, H[i].bpm100 / 100.0, j - i, s, a);
    }
    i = j;
  }
  CHECK(
      runs[0] >= 4 && beats_[0] >= 100 && sweep[0] < 0.15 && apart[0] < 4,
      "a real CDJ-2000nexus as master, %d stretches, %d beats: our tempo sweeps %.3f %% at most, our beat within %.1f ms of its line",
      runs[0], beats_[0], sweep[0], apart[0]);
  CHECK(runs[1] >= 2 && beats_[1] >= 200 && sweep[1] < 0.05 && apart[1] < 1,
        "a real DJM-2000nexus, %d stretches, %d beats: %.3f %%, %.1f ms", runs[1], beats_[1], sweep[1], apart[1]);
  free(H);
}

static const struct {
  const char *name;
  void (*run)(void);
} PART[] = {
    {"start", part_start}, {"early", part_early},     {"late", part_late},   {"rough", part_rough}, {"jump", part_jump},
    {"once", part_once},   {"silence", part_silence}, {"tempo", part_tempo}, {"hold", part_hold},   {"play", part_play},
    {"day", part_day},     {"sums", part_sums},       {"fuzz", part_fuzz},
};

int main(int argc, char **argv) {
  const char *only = argc > 1 ? argv[1] : 0;
  int ran = 0;
  for (size_t i = 0; i < sizeof PART / sizeof PART[0]; i++) {
    if (only && strcmp(only, PART[i].name))
      continue;
    printf("[%s]\n", PART[i].name);
    PART[i].run();
    ran++;
  }
  if (only && !strcmp(only, "real") && argc > 2) {
    printf("[real]\n");
    part_real(argv[2]);
    ran++;
  }
  if (!ran) {
    printf("usage: beatclk_test [PART] | beatclk_test real PACKETS\n");
    return 2;
  }
  return verdict();
}
