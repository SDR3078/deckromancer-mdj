/* syncnet_test — three of our players on one network: who hears what of whom, and what becomes of MASTER when two
 * players have one number.
 *
 * The player's own code on each (tests/two_units.h, here with a third unit), every datagram by its address. Two units,
 * as in syncclock_test and syncdeck_test, cannot show what reaches only the first of the others. The parts, each a
 * name:
 *   heard     each of the three sends its status to both others, and knows both; two decks in SYNC follow the third
 *   number    two players that were alone, and so both player 1, get a cable between them. One has to take another
 *             number. It was MASTER: it is that no more, and says so; its deck plays on; pressed again, MASTER is had
 *             under the new number
 *   joined    two halves of a network are joined, a player 1 in each, one of them MASTER: the deck in SYNC stays on its
 *             beat until it gives the number up, and then is MASTER at its tempo
 *   fixed     a CDJ comes whose number is fixed, and is our MASTER's: the same with two decks in SYNC, of which one is
 *             MASTER then and the other follows it
 *   forever   two devices keep one number for good, and one of them is MASTER: that one is followed. Also where our own
 *             main loop stands still for longer than a silence may last
 *   moved     a player that goes on from another address: how soon it is followed again
 *   asked     MASTER is asked for by a second player 1: the first one, which has not asked, does not get it
 *   slipped   the MASTER changes hands while a deck in SYNC is in a loop in SLIP, and pushed off the beat there: by the
 *             MASTER key of another, and as above, by a number that two have
 *   beacons   what Pro DJ Link does not carry goes by our own beacon: a KEY SHIFT is known to the others at once. And
 *             whatever has come is taken in with the next pass, however much
 *   held      a pass of the main loop that is held up sends no beat at a wrong time: the next one goes as it is heard,
 *             and one that was heard meanwhile does not go at all
 *
 *   syncnet_test WORK_DIR [PART]    a line a check (the player's log goes to WORK_DIR/syncnet.log); the exit code is
 *                                   1 when one fails. FINDINGS Addendum 108 §14, §15 */
#define TU_UNITS 3
#include "two_units.h"

#define SYNC_OF(unit) (&TU[unit].a->net.sync)

/* ---------- what goes over the wire ---------- */
static int statuses[TU_UNITS][TU_UNITS]; /* from whom to whom */
static int as_master[TU_UNITS][8];       /* those that say MASTER, by the number that they come under */

static void look_at_the_wire(int unit, int port, uint32_t to, const uint8_t *d, int n) {
  mdj_pl_msg_t m;
  if (port != 2 || mdj_pl_parse(d, n, MDJ_PL_PORT_STATUS, tu_ip(unit), &m))
    return;
  for (int i = 0; i < TU_UNITS; i++)
    statuses[unit][i] += to == tu_ip(i);
  as_master[unit][m.st.dev & 7] += mdj_pl_master(&m.st);
}

static void look_anew(void) {
  memset(statuses, 0, sizeof statuses);
  memset(as_master, 0, sizeof as_master);
}

/* ---------- CDJs, of their packets alone ---------- */
/* One keeps its number whatever we say, and plays at a tempo of its own. (What a real one does with a number that is
 * taken is not measured: FINDINGS Addendum 108 §15) */
typedef struct {
  int on, master;
  uint8_t num;
  uint32_t ip;
  int unheard_by;                      /* this unit does not hear it (-1: all do) */
  double alive_at, status_at, beat_at; /* when the next one of each is due, true us */
} cdj_t;

static cdj_t cdj[2];

#define CDJ_BPM 100
#define CDJ_IP  0xa9fe0109u

static void cdj_comes(int which, uint8_t num, uint32_t ip, int master) {
  cdj[which] = (cdj_t){.on = 1,
                       .master = master,
                       .num = num,
                       .ip = ip,
                       .unheard_by = -1,
                       .alive_at = tu_now,
                       .status_at = tu_now,
                       .beat_at = tu_now};
}

/* (it is in the first unit's half of the network) */
static void cdj_sends(const cdj_t *c, int port, const uint8_t *d, int len) {
  for (int i = 0; i < TU_UNITS; i++)
    if (tu_half[i] == tu_half[0] && i != c->unheard_by)
      tu_put_from(c->ip, i, port, d, len, tu_now, 0);
}

static void cdj_step(cdj_t *c) {
  static const uint8_t mac[6] = {0, 0xe0, 0x36, 1, 2, 3};
  uint8_t o[MDJ_PL_STATUS_LEN];
  if (!c->on)
    return;
  if (tu_now >= c->alive_at) {
    c->alive_at = tu_now + 2e6;
    cdj_sends(c, 0, o, mdj_pl_enc_keepalive(o, "CDJ-2000nexus", c->num, 0, mac, c->ip, 4));
  }
  if (tu_now >= c->status_at) {
    const mdj_pl_status_t st = {.dev = c->num,
                                .track_dev = c->num,
                                .track_slot = 3,
                                .track_type = 1,
                                .play_state = 3,
                                .flags = (uint8_t)(MDJ_PL_F_PLAY | (c->master ? MDJ_PL_F_MASTER : 0)),
                                .pitch1 = 0x100000,
                                .pitch2 = 0x100000,
                                .pitch3 = 0x100000,
                                .pitch4 = 0x100000,
                                .bpm100 = CDJ_BPM * 100,
                                .mm = (uint8_t)c->master,
                                .mh = 0xff};
    c->status_at = tu_now + 2e5;
    cdj_sends(c, 2, o, mdj_pl_enc_status(o, "CDJ-2000nexus", &st));
  }
  if (tu_now >= c->beat_at) {
    const mdj_pl_beat_t b = {
        .dev = c->num, .beat_in_bar = 1, .next_beat = 60000 / CDJ_BPM, .pitch = 0x100000, .bpm100 = CDJ_BPM * 100};
    c->beat_at += 60e6 / CDJ_BPM;
    cdj_sends(c, 1, o, mdj_pl_enc_beat(o, "CDJ-2000nexus", &b));
  }
}

/* ---------- three units ---------- */
/* on, their decks playing. numbers: each has its own from its settings; else each takes the lowest that is free */
static void three_units(int numbers) {
  const tu_cfg_t c = tu_defaults();
  tu_start(&c);
  for (int i = 0; i < TU_UNITS; i++) {
    app_t *a = TU[i].a;
    mdj_link_t *l = &a->net.link;
    if (!numbers)
      a->cfg.set.player_number = 0;
    /* (the LINK port, as mdj_link_open leaves it; its address the harness has set) */
    a->net.link_open = 1;
    l->udp = tu_fd(i, 3);
    l->lfd = -1;
    l->tx_port = MDJ_LINK_UDP;
    l->my_id = 0x100u + (uint32_t)i;
    l->port.bcast = 0xffffffffu;
    l->port.next_if_us = INT64_MAX;
    snprintf(l->name, sizeof l->name, "MDJ %d", i + 1);
    TU[i].deck.clk.playing = 1;
  }
  look_anew();
  tu_on_the_wire = look_at_the_wire;
  cdj[0].on = cdj[1].on = 0;
}

/* so many seconds more, a CDJ in steps of 5 ms at most */
static void go_on(double seconds) {
  const double end = tu_now + seconds * 1e6;
  do {
    cdj_step(&cdj[0]);
    cdj_step(&cdj[1]);
    tu_run((cdj[0].on || cdj[1].on ? fmin(tu_now + 5000, end) : end) / 1e6);
  } while (tu_now < end - 0.5);
}

/* unit 0 MASTER, the two others in SYNC, for some seconds */
static void all_follow_the_first(void) {
  three_units(1);
  go_on(6);
  tu_key(0, K_MASTER);
  go_on(1);
  tu_key(1, K_SYNC);
  tu_key(2, K_SYNC);
  go_on(6);
}

/* ---------- heard ---------- */
static void part_heard(void) {
  int least = 1 << 30, most = 0, known = 0, follow = 0;
  double off[TU_UNITS] = {0};
  all_follow_the_first();
  look_anew();
  for (int i = 0; i < 100; i++) {
    go_on(0.1);
    for (int f = 1; f < TU_UNITS; f++) {
      double ms = 1e9;
      tu_apart_of(0, f, tu_now - 50000, &ms);
      off[f] = fmax(off[f], fabs(ms));
    }
  }
  for (int i = 0; i < TU_UNITS; i++) {
    for (int to = 0; to < TU_UNITS; to++)
      if (to != i) {
        least = statuses[i][to] < least ? statuses[i][to] : least;
        most = statuses[i][to] > most ? statuses[i][to] : most;
        known += mdj_sync_peer(SYNC_OF(i), (uint8_t)(to + 1)) != 0;
      }
    follow += SYNC_OF(i)->sync && SYNC_OF(i)->follow_num == 1;
  }
  CHECK(least >= 45 && most <= 55, "each of the three sends its status to both others: %d to %d in 10 s", least, most);
  CHECK(known == 6, "... and knows both others (%d of 6)", known);
  CHECK(follow == 2 && off[1] < 5 && off[2] < 5,
        "two decks in SYNC follow the MASTER, both on its beat: %.1f and %.1f ms off at most in 10 s", off[1], off[2]);
}

/* ---------- number ---------- */
static void part_number(void) {
  three_units(0);
  tu_half[0] = 1; /* (the first unit is alone; the two others have a cable between them) */
  go_on(6);
  tu_key(1, K_MASTER);
  go_on(1);
  const int both = SYNC_OF(0)->my_num == 1 && SYNC_OF(1)->my_num == 1 && SYNC_OF(1)->master;
  const int32_t tempo = TU[1].deck.clk.pitch_q16;
  const long log = ftell(stderr);
  look_anew();
  tu_half[0] = 0;
  go_on(8);
  const int num = SYNC_OF(1)->my_num;
  CHECK(both && SYNC_OF(0)->my_num == 1 && num > 2,
        "two players 1 get a cable between them: one stays player 1, the other becomes player %d", num);
  int as = 0;
  for (int k = 0; k < 8; k++)
    as += k != 1 ? as_master[1][k] : 0;
  CHECK(!SYNC_OF(1)->master && !as && log_count(log, "toast: ", "MASTER OFF: PLAYER NUMBER LOST") == 1,
        "... that one was MASTER: it is no more, says so on the screen, and in no status under its new number (%d)",
        as);
  CHECK(TU[1].deck.clk.playing && TU[1].deck.clk.pitch_q16 == tempo, "... its deck plays on at its tempo");
  tu_key(1, K_MASTER);
  go_on(1);
  const mdj_peer_t *p0 = mdj_sync_master_peer(SYNC_OF(0)), *p2 = mdj_sync_master_peer(SYNC_OF(2));
  CHECK(SYNC_OF(1)->master && p0 && p0->num == num && p2 && p2->num == num,
        "MASTER pressed again: it has it as player %d, and the two others know", num);
}

/* ---------- joined, fixed: a deck in SYNC while two devices have the MASTER's number ---------- */
/* a deck in SYNC, watched for a while */
typedef struct {
  double most_off;            /* its beat's distance from the MASTER's, ms */
  int32_t least, most;        /* its tempo, Q16 */
  int out;                    /* it was out of SYNC, and not MASTER either */
  int wrong_key, wrong_stick; /* it had the KEY SHIFT of the other device, or would go to its stick */
} seen_t;

static void look_at(seen_t *w, int master, int follower) {
  const mdj_sync_t *s = SYNC_OF(follower);
  const mdj_peer_t *p = mdj_sync_peer(SYNC_OF(follower), 1);
  const int32_t tempo = TU[follower].deck.clk.pitch_q16;
  double ms = 0;
  if (tu_apart_of(master, follower, tu_now - 50000, &ms))
    w->most_off = fmax(w->most_off, fabs(ms));
  w->least = !w->least || tempo < w->least ? tempo : w->least;
  w->most = tempo > w->most ? tempo : w->most;
  w->out += !s->sync && !s->master;
  w->wrong_key += p && p->key_shift != TU[master].deck.key_shift;
  w->wrong_stick += TU[follower].a->lnk.peer_ip != tu_ip(master);
}

static double percent(int32_t from, int32_t to) {
  return (to - from) / 655.36;
}

static int masters(void) {
  int n = 0;
  for (int i = 0; i < TU_UNITS; i++)
    n += SYNC_OF(i)->master != 0;
  return n;
}

static void part_joined(void) {
  seen_t before = {0}, then = {0};
  three_units(0);
  tu_half[0] = 1;
  /* (the first unit, alone, plays with a KEY SHIFT; it and the MASTER have a stick to share) */
  mdj_key_shift_set(&TU[0].deck, 3);
  for (int i = 0; i < 2; i++)
    TU[i].a->net.link_serving = TU[i].a->usb.stick_present = 1;
  go_on(6);
  tu_key(1, K_MASTER);
  go_on(1);
  tu_key(2, K_SYNC);
  go_on(8);
  const long log = ftell(stderr);
  const int both = SYNC_OF(0)->my_num == 1 && SYNC_OF(1)->my_num == 1 && SYNC_OF(2)->sync;
  const double joined = tu_now;
  tu_half[0] = 0;
  while (SYNC_OF(1)->my_num == 1 && tu_now < joined + 10e6) {
    go_on(0.01);
    /* (as if it had heard the other one first) */
    mdj_link_peer_t *heard = TU[2].a->net.link.peers;
    if (TU[2].a->net.link.npeers == 2 && heard[0].ip == tu_ip(1)) {
      const mdj_link_peer_t first = heard[0];
      heard[0] = heard[1];
      heard[1] = first;
    }
    look_at(&before, 1, 2);
  }
  const double given_up = tu_now;
  CHECK(
      both && given_up < joined + 5e6 && !before.out && before.most_off < 3,
      "two halves of a network are joined, a player 1 in each, one of them MASTER: until it gives the number up (%.1f "
      "s) the deck in SYNC stays on its beat, %.1f ms off at most",
      (given_up - joined) / 1e6, before.most_off);
  CHECK(!before.wrong_key && !before.wrong_stick,
        "... the KEY SHIFT it knows of the MASTER is the MASTER's, and LINK would go to the MASTER's stick");
  while (!SYNC_OF(2)->master && tu_now < given_up + 10e6) {
    go_on(0.01);
    look_at(&then, 1, 2);
  }
  const double taken = (tu_now - given_up) / 1e6;
  go_on(5);
  look_at(&then, 1, 2);
  CHECK(taken < 1.4 && !then.out && percent(then.least, then.most) < 0.03,
        "... %.1f s later it is MASTER, at its tempo (within %.3f %%)", taken, percent(then.least, then.most));
  CHECK(masters() == 1 && SYNC_OF(2)->master && SYNC_OF(1)->my_num == 3 && !log_count(log, "toast: MASTER MOVED", ""),
        "... it is the only one, and no screen says that MASTER has moved");
}

/* three units, the first of them MASTER, and a CDJ whose number is fixed to that one's. together: the two decks in SYNC
 * have their passes at the same moments, so that both would take MASTER at once */
static void a_cdj_with_our_number(int together) {
  seen_t before[2] = {{0}}, then[2] = {{0}};
  all_follow_the_first();
  mdj_key_shift_set(&TU[0].deck, 2);
  go_on(3);
  const long log = ftell(stderr);
  const double came = tu_now;
  cdj_comes(0, 1, CDJ_IP, 0);
  while (SYNC_OF(0)->my_num == 1 && tu_now < came + 10e6) {
    go_on(0.01);
    look_at(&before[0], 0, 1);
    look_at(&before[1], 0, 2);
  }
  const double given_up = tu_now;
  while (tu_now < given_up + 6e6) {
    go_on(0.001);
    if (together)
      TU[1].next_pass = TU[2].next_pass = fmax(TU[1].next_pass, TU[2].next_pass);
    look_at(&then[0], 0, 1);
    look_at(&then[1], 0, 2);
  }
  CHECK(
      given_up < came + 5e6 && !before[0].out && !before[1].out && before[0].most_off < 3 && before[1].most_off < 3,
      "a CDJ comes whose number is fixed, and is our MASTER's%s: until that one gives it up (%.1f s) two decks in SYNC "
      "stay on its beat, %.1f and %.1f ms off at most",
      together ? " (both decks look at the same moment)" : "", (given_up - came) / 1e6, before[0].most_off,
      before[1].most_off);
  const int one = SYNC_OF(1)->master ? 1 : 2, other = 3 - one;
  CHECK(masters() == 1 && SYNC_OF(one)->master && SYNC_OF(other)->sync &&
            SYNC_OF(other)->follow_num == SYNC_OF(one)->my_num,
        "... then one of the two is MASTER, and the other follows it");
  CHECK(percent(then[0].least, then[0].most) < 0.05 && percent(then[1].least, then[1].most) < 0.05 &&
            !log_count(log, "toast: ", "SYNC OFF"),
        "... their tempo stays (within %.3f and %.3f %%), and no screen says that SYNC is off",
        percent(then[0].least, then[0].most), percent(then[1].least, then[1].most));
  const mdj_peer_t *p = mdj_sync_peer(SYNC_OF(1), 1);
  CHECK(p && p->ip == CDJ_IP && !p->key_shift && log_count(log, "prolink: ", " has number 1 too: passed over") == 2,
        "... player 1 is the CDJ now, without the KEY SHIFT of the one before; each deck's log said once that it was "
        "passed over");
}

static void part_fixed(void) {
  a_cdj_with_our_number(0);
  a_cdj_with_our_number(1);
}

/* ---------- forever: two devices that keep one number ---------- */
/* Two CDJs with one number for good, one of them MASTER: first the MASTER is heard and then the other one, or the other
 * way round. Two decks in SYNC: how many follow the MASTER, and not the other one's beat */
static int follow_the_right_one(int master_first) {
  int right = 0;
  three_units(1);
  go_on(6);
  cdj_comes(0, 4, CDJ_IP + (uint32_t)!master_first, master_first);
  go_on(1.3);
  cdj_comes(1, 4, CDJ_IP + (uint32_t)master_first, !master_first);
  go_on(2);
  tu_key(1, K_SYNC);
  tu_key(2, K_SYNC);
  go_on(12);
  for (int i = 1; i < TU_UNITS; i++) {
    const mdj_peer_t *p = mdj_sync_peer(SYNC_OF(i), 4);
    right += SYNC_OF(i)->sync && SYNC_OF(i)->follow_num == 4 && p && p->ip == CDJ_IP && SYNC_OF(i)->locked;
  }
  return right;
}

static void part_forever(void) {
  const int after = follow_the_right_one(1), before = follow_the_right_one(0);
  CHECK(after == 2 && before == 2,
        "two CDJs keep one number for good, one of them MASTER: two decks in SYNC follow that one, whether it is heard "
        "first (%d) or second (%d)",
        after, before);
  /* our main loop stands still for 1.1 s, twenty times: what waits then may begin with the other one */
  int wrong = 0;
  all_follow_the_first();
  cdj_comes(0, 1, CDJ_IP, 0);
  cdj[0].unheard_by = 0; /* (so the MASTER keeps its number) */
  go_on(3);
  for (int i = 0; i < 20; i++) {
    go_on(1 + 0.017 * i);
    tu_held_until[1] = tu_now + 1.1e6;
    for (int k = 0; k < 160; k++) {
      go_on(0.01);
      wrong += !SYNC_OF(1)->sync || SYNC_OF(1)->master;
    }
  }
  CHECK(
      !wrong,
      "a second device has the MASTER's number, and our main loop stands still for 1.1 s, twenty times: the deck stays "
      "in SYNC with the MASTER (%d)",
      wrong);
}

/* ---------- moved: a player comes back from another address ---------- */
/* A CDJ is MASTER, and we follow it. It falls silent, and after so long goes on from this address, its beat as it was:
 * how long until we have it again, s. *stayed: our deck was in SYNC with it all the while, and did not take MASTER */
static double back_after(double silence, uint32_t from_ip, int *stayed) {
  three_units(1);
  cdj_comes(0, 4, CDJ_IP, 1);
  go_on(6);
  tu_key(1, K_SYNC);
  go_on(5);
  const long log = ftell(stderr);
  double beat_at = cdj[0].beat_at;
  cdj[0].on = 0;
  go_on(silence);
  while (beat_at < tu_now)
    beat_at += 60e6 / CDJ_BPM;
  const mdj_peer_t *p = mdj_sync_peer(SYNC_OF(1), 4);
  const int64_t last_heard = p ? p->seen_us : 0;
  const double back = tu_now;
  cdj_comes(0, 4, from_ip, 1);
  cdj[0].beat_at = beat_at;
  do {
    go_on(0.005);
    p = mdj_sync_peer(SYNC_OF(1), 4);
  } while ((!p || p->ip != from_ip || p->seen_us == last_heard) && tu_now < back + 10e6);
  const double took = (tu_now - back) / 1e6;
  go_on(3);
  *stayed = SYNC_OF(1)->sync && SYNC_OF(1)->follow_num == 4 && !log_count(log, "toast: ", "MASTER");
  return took;
}

static void part_moved(void) {
  int stayed[4];
  const double same = back_after(0.5, CDJ_IP, &stayed[0]), at_once = back_after(0, 0xa9fe010au, &stayed[1]),
               soon = back_after(0.5, 0xa9fe010au, &stayed[2]), late = back_after(2, 0xa9fe010au, &stayed[3]);
  CHECK(same < 0.3 && stayed[0],
        "a MASTER that was off for half a second, back at its address: followed again after %.2f s", same);
  CHECK(at_once > 0.9 && at_once < 1.3 && soon < 0.8 && late < 0.3 && stayed[1] && stayed[2] && stayed[3],
        "... back at another address, a new lease: after %.2f s without a pause between, %.2f after half a second off, "
        "%.2f after two; SYNC stays on",
        at_once, soon, late);
  /* one of ours: it claims its number again, and is silent meanwhile */
  all_follow_the_first();
  tu_new_ip[0] = 0xa9fe010bu;
  TU[0].a->net.link.port.my_ip = TU[0].a->net.link.port.own[0] = tu_new_ip[0];
  const double moved = tu_now;
  double number = 0;
  const mdj_peer_t *p = 0;
  while ((!(p = mdj_sync_peer(SYNC_OF(1), 1)) || p->ip != tu_new_ip[0]) && tu_now < moved + 20e6) {
    go_on(0.005);
    if (!number && SYNC_OF(0)->my_num && tu_now > moved + 1e5)
      number = tu_now;
  }
  CHECK(
      number && (tu_now - number) / 1e6 < 0.3,
      "one of our players gets a new address: it has a number again after %.1f s, and the others have it %.2f s later",
      (number - moved) / 1e6, (tu_now - number) / 1e6);
}

/* ---------- asked: MASTER is asked for by a second device ---------- */
static void part_asked(void) {
  uint8_t o[64];
  int moved = 0;
  three_units(1);
  go_on(6);
  tu_key(1, K_MASTER);
  go_on(1);
  /* (the first unit has that number, and gives it up only after two seconds) */
  cdj_comes(0, 1, CDJ_IP, 0);
  go_on(1);
  tu_put_from(CDJ_IP, 1, 1, o, mdj_pl_enc_master_req(o, "CDJ-2000nexus", 1), tu_now, 0);
  for (int i = 0; i < 100; i++) {
    go_on(0.005);
    moved += !SYNC_OF(1)->master || SYNC_OF(0)->master;
  }
  CHECK(SYNC_OF(0)->my_num == 1 && !moved,
        "MASTER is asked for by a second player 1: the first one, which has not asked, does not get it (%d)", moved);
}

/* ---------- slipped: the MASTER changes hands while a deck is in a slip ---------- */
/* how far the music of our second deck is ahead of the first one's, as both are heard: the mean of two seconds, ms.
 * of_beat: only its place in the beat, for in a loop the music goes back again and again */
static double ahead(int of_beat) {
  double sum = 0;
  for (int i = 0; i < 200; i++) {
    double here = 0, there = 0, speed = 0;
    go_on(0.01);
    if (!tu_at_dac(&TU[1], tu_now - 50000, &here, &speed) || !tu_at_dac(&TU[0], tu_now - 50000, &there, &speed))
      return 1e9;
    const double off = tu_in_beats(&TU[1], here) - tu_in_beats(&TU[0], there);
    sum += (of_beat ? tu_wrap(off) : off) * TU[0].beat_frames / speed / 1000;
  }
  return sum / 200;
}

/* The first deck is MASTER, ours follows it: SLIP, a loop of 4 beats, and a push of 10 ms, which goes for the track
 * behind the loop too (FINDINGS Addendum 107 §3f). In the loop the MASTER changes hands. The first deck plays on at its
 * tempo whatever happens, so ours is held against it all along */
static void a_push_in_a_slip(int way) {
  static const char *const WAY[] = {"a third deck presses MASTER",
                                    "a CDJ takes the MASTER's number, and one of two decks in SYNC takes over",
                                    "a CDJ takes the MASTER's number, and that deck takes over"};
  all_follow_the_first();
  const mdj_sync_t *s = SYNC_OF(1);
  const mdj_deck_t *d = &TU[1].deck;
  if (way == 2) /* (then ours is the only one in SYNC) */
    tu_key(2, K_SYNC);
  const double track = ahead(0), beat = ahead(1);
  const long log = ftell(stderr);
  tu_key(1, K_SLIP);
  tu_key(1, K_AUTO_LOOP_4);
  go_on(0.6);
  TU[1].deck.bend_q16 = 1638;
  go_on(0.4);
  TU[1].deck.bend_q16 = 0;
  go_on(1);
  const double pushed = ahead(1) - beat;
  if (way)
    cdj_comes(0, 1, CDJ_IP, 0);
  else
    tu_key(2, K_MASTER);
  int32_t least = d->clk.pitch_q16, most = least;
  int lost = 0;
  for (int i = 0; i < 700; i++) {
    go_on(0.01);
    least = d->clk.pitch_q16 < least ? d->clk.pitch_q16 : least;
    most = d->clk.pitch_q16 > most ? d->clk.pitch_q16 : most;
    lost += !s->sync && !s->master;
  }
  const int changed = masters() == 1 && !SYNC_OF(0)->master && (way == 1 || SYNC_OF(way ? 1 : 2)->master);
  const int in_it = d->slipping && d->loop_active;
  const double then = ahead(1) - beat;
  CHECK(changed && in_it && !lost && fabs(pushed - 10) < 2 && fabs(then - pushed) < 1 && percent(least, most) < 0.03,
        "a deck in SYNC, SLIP, a loop, pushed by %.1f ms, and %s: it stays so (%.1f ms), at its tempo (within %.3f %%)",
        pushed, WAY[way], then, percent(least, most));
  tu_key(1, K_AUTO_LOOP_4);
  go_on(1);
  const double out = ahead(0) - track;
  const int bpm = s->master || (s->sync && s->bpm_sync);
  go_on(8);
  const double later = ahead(0) - track;
  const int skips = log_count(log, "sync: on the beat of", "skipped");
  double again = 0;
  tu_key(1, K_SLIP);
  if (!s->master) { /* (SYNC off, and on again) */
    tu_key(1, K_SYNC);
    tu_key(1, K_SYNC);
    go_on(4);
    again = ahead(1) - beat;
  }
  CHECK(
      !d->slipping && bpm && fabs(out - pushed) < 1 && fabs(later - out) < 1 && !skips && fabs(again) < 2,
      "... out of the loop its track is where it would have been, and the push with it (%.1f ms, and %.1f ten seconds "
      "on), nothing skips%s",
      out, later, s->master ? "" : "; SYNC off and on: on the beat of the new MASTER");
}

static void part_slipped(void) {
  for (int way = 0; way < 3; way++)
    a_push_in_a_slip(way);
}

/* ---------- beacons ---------- */
static int waited; /* datagrams that had come before a pass began, and were still there behind it */

static void nothing_waits(tu_unit_t *u) {
  /* (next_pass is still the time at which this pass began) */
  for (int i = 0; i < tu_nq; i++)
    waited += tu_q[i].to == u->id && tu_q[i].at + 130 <= u->next_pass;
}

/* the KEY SHIFT of player 1, as this unit knows it (100: it does not know that player) */
static int shift_known_to(int unit) {
  const mdj_peer_t *p = mdj_sync_peer(SYNC_OF(unit), 1);
  return p ? p->key_shift : 100;
}

static void part_beacons(void) {
  double latest = 0;
  all_follow_the_first();
  waited = 0;
  tu_after_pass = nothing_waits;
  /* (at ten moments of the second in which the beacon goes by itself) */
  for (int i = 1; i <= 10; i++) {
    const double pressed = tu_now;
    pthread_mutex_lock(&TU[0].a->dk.mx);
    app_key_shift(TU[0].a, i % 2 ? 1 : -1);
    pthread_mutex_unlock(&TU[0].a->dk.mx);
    const int shift = TU[0].deck.key_shift;
    while (tu_now < pressed + 2e6 && (shift_known_to(1) != shift || shift_known_to(2) != shift))
      go_on(0.001);
    latest = fmax(latest, (tu_now - pressed) / 1000);
    go_on(1.1);
  }
  tu_after_pass = 0;
  CHECK(latest < 100, "KEY SHIFT pressed: both others know it at once, %.0f ms later at most", latest);
  CHECK(!waited, "what has come before a pass is taken in with it, from every port: %d were left lying", waited);
}

/* ---------- held ---------- */
static int held[2];   /* the passes of unit 0 that were held up: until past a beat, until shortly before one */
static double beside; /* that beat: when it is heard, true us */

/* A beat is posted 40 ms before it is heard. This pass was a little too early for that. The next one stands still until
 * the beat has been heard 10 ms ago, or, the next time, until it is heard in 20 ms */
static void hold_it_up(tu_unit_t *u) {
  double frame = 0, speed = 0;
  if (u->id || !tu_at_dac(u, u->t, &frame, &speed) || speed <= 0)
    return;
  const double beat = tu_in_beats(u, frame), left = (ceil(beat) - beat) * u->beat_frames / speed;
  if (left < 41000 || left > 60000 || u->t + left < beside + 3e6)
    return;
  const int before_it = held[0] > held[1];
  beside = u->t + left;
  tu_held_until[0] = beside + (before_it ? -20000 : 10000);
  held[before_it]++;
}

static void part_held(void) {
  all_follow_the_first();
  held[0] = held[1] = 0;
  beside = tu_now;
  const uint32_t missed = TU[0].a->net.bn.missed;
  tu_after_pass = hold_it_up;
  go_on(120);
  tu_after_pass = 0;
  go_on(2);
  const double early = tu_packets_late(0.0), late = tu_packets_late(1.0);
  CHECK(
      held[0] > 10 && held[1] > 10 && early > -1 && late < 5,
      "the MASTER's main loop held up inside a pass, %d times until past a beat and %d until shortly before one: every "
      "beat that goes out does so as it is heard (%+.1f to %+.1f ms)",
      held[0], held[1], early, late);
  CHECK(TU[0].a->net.bn.missed - missed == (uint32_t)held[0], "... and those that were heard meanwhile do not (%u)",
        TU[0].a->net.bn.missed - missed);
}

int main(int argc, char **argv) {
  static const tu_part_t PART[] = {{"heard", part_heard}, {"number", part_number},   {"joined", part_joined},
                                   {"fixed", part_fixed}, {"forever", part_forever}, {"moved", part_moved},
                                   {"asked", part_asked}, {"slipped", part_slipped}, {"beacons", part_beacons},
                                   {"held", part_held}};
  return tu_main(argc, argv, "syncnet", PART, (int)(sizeof PART / sizeof *PART));
}
