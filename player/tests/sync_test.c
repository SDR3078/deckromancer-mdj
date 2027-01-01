/* sync_test — BEAT SYNC / MASTER (mdj_sync.h) over Pro DJ Link (Addendum 55; the scenarios of Addendum 53, on the
 * protocol CDJs speak): simulated players exchange real status and beat packets (encoded and decoded by mdj_prolink.h)
 * and the handoff / sync-control messages, with a one-way network delay: tempo match, the skip, the slide and the hold
 * (release A65: DECISIONS Q309), the wrap, the tempo takeover, how far SYNC follows; a track without beats; a CDJ's
 * PLAY flag; MASTER by request and yield, the unsolicited handoff of a stopped master, a master that falls silent, two
 * masters at once, SYNC asking a peer, three units in a ring, a master taken away; a request nobody answers; a DJM as
 * master; sync control; two devices with one number.
 *   sync_test                 the simulation
 *   sync_test PACKETS.txt     + a real capture replayed (tests/pcap_extract.py of Sync-Master.pcapng): two
 *                             CDJ-2000nexus and a DJM-2000nexus handing master around; we stand in for player 2 and
 *                             must do what it did
 * Each player has a grid (a constant BPM), a position in beats, a pitch and a sync instance. Steps of 2 ms, like the
 * input poll. */
#include "dj/mdj_sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "check.h"

/* the address of a player on this bus */
#define BUS_IP(num) (0x0a000000u | (num))

typedef struct {
  uint8_t num;
  uint32_t bpm100;
  double beats;
  int32_t pitch_q16;
  int playing, has_track, silent, deaf, loops;
  uint32_t track;
  mdj_sync_t s;
  uint32_t packet;
} player_t;

static void pl_init(player_t *p, uint8_t num, uint32_t bpm100, double beats, uint32_t track) {
  memset(p, 0, sizeof *p);
  p->num = num;
  p->bpm100 = bpm100;
  p->beats = beats;
  p->pitch_q16 = 65536;
  p->playing = 1;
  p->has_track = 1;
  p->track = track;
  mdj_sync_init(&p->s, num);
}

/* beats per us */
static double pl_rate(const player_t *p) {
  return (p->playing && p->has_track) ? (double)p->bpm100 / 6e9 * (p->pitch_q16 / 65536.0) : 0;
}

static uint32_t pl_phase_q16(const player_t *p) {
  double f = p->beats - floor(p->beats);
  return (uint32_t)(f * 65536.0) & 0xffff;
}

static int pl_judged(const player_t *p) {
  return !p->playing ? MDJ_SYNC_UNJUDGED : p->loops ? MDJ_SYNC_IN_A_LOOP : MDJ_SYNC_JUDGED;
}

static uint8_t pl_bb(const player_t *p) {
  return (uint8_t)(((int64_t)floor(p->beats) % 4 + 4) % 4 + 1);
}

/* the wire: messages in flight, delivered once their time has come */
enum { M_STATUS, M_BEAT, M_REQ, M_YIELD, M_CTL };

typedef struct {
  int kind;
  uint8_t from, to;
  int64_t at, sent;
  uint8_t d[MDJ_PL_STATUS_LEN];
  int len;
  uint8_t cmd;
} msg_t;

static msg_t q[4096];
static int nq;

static void post(int kind, uint8_t from, uint8_t to, int64_t sent, int64_t at, const uint8_t *d, int len, uint8_t cmd) {
  if (nq >= 4096)
    return;
  msg_t *m = &q[nq++];
  m->kind = kind;
  m->from = from;
  m->to = to;
  m->sent = sent;
  m->at = at;
  m->len = len;
  if (len)
    memcpy(m->d, d, (size_t)len);
  m->cmd = cmd;
}

static void status_of(const player_t *p, mdj_pl_status_t *st) {
  memset(st, 0, sizeof *st);
  st->dev = p->num;
  st->track_dev = p->has_track ? p->num : 0;
  st->track_slot = p->has_track ? 3 : 0;
  st->track_type = p->has_track ? 1 : 0;
  st->rekordbox_id = p->has_track ? p->track : 0;
  st->play_state = !p->has_track ? 0 : p->playing ? 3 : 5;
  st->flags = (uint8_t)((p->playing && p->has_track ? MDJ_PL_F_PLAY : 0) | mdj_sync_flags(&p->s));
  st->p2 = p->playing ? MDJ_PL_P2_MOVING : MDJ_PL_P2_STOPPED;
  st->pitch1 = st->pitch2 = st->pitch3 = st->pitch4 = mdj_pl_pitch_from_q16(p->pitch_q16);
  st->mv = p->has_track ? 0x8000 : 0x7fff;
  st->bpm100 = p->has_track && p->bpm100 ? (uint16_t)p->bpm100 : 0xffff;
  st->mm = p->s.master ? (p->bpm100 ? 1 : 2) : 0;
  st->mh = p->s.mh;
  st->sync_n = p->s.sync_n;
  st->beat = p->has_track ? (uint32_t)floor(p->beats) + 1 : 0xffffffffu;
  st->beat_in_bar = p->has_track ? pl_bb(p) : 0;
  st->cue = 0x1ff;
  st->packet = p->packet;
}

/* what the app does with the deck (app_sync.h): one that does not play is away, or that runs in a loop beside the beat;
 * one that is to be lined up goes to the master's beat at once */
static void pl_line_up(player_t *p, int64_t now) {
  if (!p->s.sync || p->s.master)
    return;
  if (!p->loops)
    p->s.loop_apart = 0;
  if (!p->playing || p->s.loop_apart)
    mdj_sync_away(&p->s);
  if (p->s.loop_apart)
    return;
  int32_t err = p->s.line_up && p->playing ? mdj_sync_play_err(&p->s, pl_phase_q16(p), now) : MDJ_SYNC_NOERR;
  if (err == MDJ_SYNC_NOERR)
    return;
  p->beats -= err / 65536.0;
  mdj_sync_lined_up(&p->s, now);
}

static void step_n(player_t **ps, int n, int64_t *now, int32_t delay_us) {
  const int64_t dt = 2000;
  int64_t t0 = *now;
  *now += dt;
  for (int i = 0; i < n; i++) {
    player_t *p = ps[i];
    double r = pl_rate(p), b0 = p->beats;
    p->beats += r * dt;
    if (r > 0 && floor(p->beats) > floor(b0) && !p->silent && p->s.my_num) {
      /* the beat's exact time, between two polls */
      int64_t tc = t0 + (int64_t)((ceil(b0) - b0) / r);
      if (ceil(b0) == b0)
        tc = t0;
      mdj_pl_beat_t b;
      memset(&b, 0, sizeof b);
      b.dev = p->num;
      b.pitch = mdj_pl_pitch_from_q16(p->pitch_q16);
      b.bpm100 = p->bpm100;
      b.beat_in_bar = (uint8_t)(((int64_t)floor(p->beats) % 4 + 4) % 4 + 1);
      uint8_t d[MDJ_PL_MAXPKT];
      int len = mdj_pl_enc_beat(d, "P", &b);
      post(M_BEAT, p->num, 0, tc, tc + delay_us, d, len, 0);
    }
  }
  for (int i = 0; i < n; i++) {
    player_t *p = ps[i];
    mdj_sync_tick(&p->s, p->playing, p->has_track, *now);
    pl_line_up(p, *now);
    if (mdj_sync_control(&p->s, p->has_track ? p->bpm100 : 0, pl_phase_q16(p), pl_judged(p), *now))
      p->pitch_q16 = p->s.pitch_q16;
  }
  for (int i = 0; i < n; i++) {
    player_t *p = ps[i];
    if (mdj_sync_tx_due(&p->s, *now) && !p->silent) {
      mdj_pl_status_t st;
      status_of(p, &st);
      p->packet++;
      uint8_t d[MDJ_PL_MAXPKT];
      int len = mdj_pl_enc_status(d, "P", &st);
      post(M_STATUS, p->num, 0, *now, *now + delay_us, d, len, 0);
    }
    for (int k = 0; k < p->s.nact; k++) {
      mdj_sync_act_t *a = &p->s.act[k];
      if (p->silent)
        continue;
      post(a->kind == MDJ_SYNC_ACT_REQ     ? M_REQ
           : a->kind == MDJ_SYNC_ACT_YIELD ? M_YIELD
                                           : M_CTL,
           p->num, a->to, *now, *now + delay_us, 0, 0, a->cmd);
    }
    mdj_sync_take_acts(&p->s);
  }
  int k = 0;
  for (int i = 0; i < nq; i++) {
    msg_t *m = &q[i];
    if (m->at > *now) {
      q[k++] = *m;
      continue;
    }
    for (int j = 0; j < n; j++) {
      player_t *r = ps[j];
      if (r->num == m->from || r->deaf)
        continue;
      if (m->to && r->num != m->to)
        continue;
      mdj_pl_msg_t pm;
      if (m->kind == M_STATUS) {
        if (mdj_pl_parse(m->d, m->len, MDJ_PL_PORT_STATUS, BUS_IP(m->from), &pm) == 0)
          mdj_sync_status_rx(&r->s, &pm.st, BUS_IP(m->from), pm.name, *now);
      } else if (m->kind == M_BEAT) {
        /* the delay known (measured, as between our players) */
        if (mdj_pl_parse(m->d, m->len, MDJ_PL_PORT_BEAT, 0, &pm) == 0)
          mdj_sync_beat_rx(&r->s, pm.beat.dev, mdj_pl_eff_bpm100(pm.beat.bpm100, pm.beat.pitch), m->at - delay_us);
      } else if (m->kind == M_REQ)
        mdj_sync_req_rx(&r->s, m->from, *now);
      else if (m->kind == M_YIELD)
        mdj_sync_resp_rx(&r->s, m->from, 1);
      else if (m->kind == M_CTL)
        mdj_sync_ctl_rx(&r->s, m->cmd, *now);
    }
  }
  nq = k;
}

static void step(player_t *a, player_t *b, int64_t *now, int32_t delay_us) {
  player_t *ps[2] = {a, b};
  step_n(ps, 2, now, delay_us);
}

static double phase_err_beats(const player_t *a, const player_t *b) {
  double d = (a->beats - floor(a->beats)) - (b->beats - floor(b->beats));
  if (d >= 0.5)
    d -= 1;
  if (d < -0.5)
    d += 1;
  return d;
}

static void run_s(player_t *a, player_t *b, int64_t *now, double secs, int32_t delay) {
  int n = (int)(secs * 500);
  for (int i = 0; i < n; i++)
    step(a, b, now, delay);
}

static void fresh(void) {
  nq = 0;
}

/* ---- the real capture: we are player 2 ---- */
static int hexin(const char *h, uint8_t *o, int cap) {
  int n = 0;
  while (h[0] && h[1] && n < cap) {
    unsigned v;
    if (sscanf(h, "%2x", &v) != 1)
      break;
    o[n++] = (uint8_t)v;
    h += 2;
  }
  return n;
}

static uint32_t ipof(const char *s) {
  unsigned a, b, c, d;
  if (sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4)
    return 0;
  return (a << 24) | (b << 16) | (c << 8) | d;
}

static void replay(const char *path) {
  printf(
      "[15] the real capture: two CDJ-2000nexus (players 2, 3) and a DJM-2000nexus pass master around; we are player 2\n");
  FILE *f = fopen(path, "r");
  if (!f) {
    CHECK(0, "cannot read %s", path);
    return;
  }
  /* find the Sync-Master capture's packets: the file holds every capture; this one is the run whose sync controls come
   * from 172.16.42.3 */
  static char line[4096];
  mdj_sync_t s;
  mdj_sync_init(&s, 2);
  int64_t now = 0;
  double tprev = -1;
  int infile = 0, done = 0;
  uint32_t ME = ipof("172.16.42.4");
  int n_req_ok = 0, n_req = 0, n_yield = 0, n_yield_ok = 0, n_master_ok = 0, n_master = 0, n_mh = 0, n_mh_ok = 0,
      n_sn = 0, n_sn_ok = 0, n_sync = 0, n_sync_ok = 0;
  char why[200] = "";
  int asked = 0; /* we queued a request (after the DJM's sync control 01) */
  /* our deck plays when the real player 2 did (its last status): the unsolicited handoff's rule sees it (review
   * note) */
  int myplay = 0, n_play = 0;
  while (!done && fgets(line, sizeof line, f)) {
    double t;
    char src[32], dst[32], hex[3000];
    int port;
    if (sscanf(line, "%lf %31s %31s %d %2999s", &t, src, dst, &port, hex) != 5)
      continue;
    if (t < tprev || tprev < 0) {
      if (infile)
        done = 1;
    }
    tprev = t;
    if (done)
      break;
    uint32_t sip = ipof(src), dip = ipof(dst);
    uint8_t p[MDJ_PL_MAXPKT];
    int n = hexin(hex, p, sizeof p);
    mdj_pl_msg_t m;
    if (mdj_pl_parse(p, n, port, sip, &m))
      continue;
    /* the Sync-Master run: the DJM's sync controls to player 2 */
    if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_SYNCCTL && sip == ipof("172.16.42.3") && dip == ME)
      infile = 1;
    if (!infile && !(sip == ME || dip == ME))
      continue;
    now = (int64_t)(t * 1e6) + 1000000;
    mdj_sync_tick(&s, myplay, 1, now);
    for (int k = 0; k < s.nact; k++)
      if (s.act[k].kind == MDJ_SYNC_ACT_REQ)
        asked = 1;
    if (sip == ME) { /* what the real player 2 sent: we must have done the same */
      if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_MREQ) {
        n_req++;
        if (asked)
          n_req_ok++;
        else if (!why[0])
          snprintf(why, sizeof why, "at %.3f s the real player 2 asked for master; we did not", t);
        asked = 0;
        mdj_sync_take_acts(&s);
      } else if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_MRESP) {
        n_yield++;
        int ok = 0;
        for (int k = 0; k < s.nact; k++)
          if (s.act[k].kind == MDJ_SYNC_ACT_YIELD)
            ok = 1;
        if (ok)
          n_yield_ok++;
        else if (!why[0])
          snprintf(why, sizeof why, "at %.3f s the real player 2 yielded; we did not", t);
        mdj_sync_take_acts(&s);
      } else if (port == MDJ_PL_PORT_STATUS && m.kind == MDJ_PL_CDJSTAT && infile) {
        const mdj_pl_status_t *st = &m.st;
        int rm = mdj_pl_master(st);
        myplay = mdj_pl_plays(st);
        n_play += myplay;
        /* (our Sync_n starts where the real one was when the capture began) */
        if (!s.sync_n)
          s.sync_n = st->sync_n;
        n_master++;
        if (rm == s.master)
          n_master_ok++;
        else if (!why[0])
          snprintf(why, sizeof why, "at %.3f s the real player 2 says master=%d, we %d", t, rm, s.master);
        n_mh++;
        if (st->mh == s.mh)
          n_mh_ok++;
        else if (!why[0])
          snprintf(why, sizeof why, "at %.3f s the real Mh %02x, ours %02x", t, st->mh, s.mh);
        n_sn++;
        if (st->sync_n == s.sync_n)
          n_sn_ok++;
        else if (!why[0])
          snprintf(why, sizeof why, "at %.3f s the real Sync_n %u, ours %u", t, st->sync_n, s.sync_n);
        n_sync++;
        if (((st->flags & MDJ_PL_F_SYNC) != 0) == ((mdj_sync_flags(&s) & MDJ_PL_F_SYNC) != 0))
          n_sync_ok++;
        else if (!why[0])
          snprintf(why, sizeof why, "at %.3f s the real SYNC flag %d, ours %d", t, (st->flags & MDJ_PL_F_SYNC) != 0,
                   (mdj_sync_flags(&s) & MDJ_PL_F_SYNC) != 0);
      }
      continue;
    }
    /* only what reached player 2 */
    if (dip != ME)
      continue;
    if (port == MDJ_PL_PORT_STATUS)
      mdj_sync_status_rx(&s, &m.st, sip, m.name, now);
    else if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_SYNCCTL)
      mdj_sync_ctl_rx(&s, m.cmd, now);
    else if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_MREQ)
      mdj_sync_req_rx(&s, m.dev, now);
    else if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_MRESP)
      mdj_sync_resp_rx(&s, m.dev, m.yield);
    for (int k = 0; k < s.nact; k++)
      if (s.act[k].kind == MDJ_SYNC_ACT_REQ)
        asked = 1;
  }
  fclose(f);
  CHECK(n_req >= 2 && n_req_ok == n_req,
        "each time the DJM told it to become master, the real player asked player 3 for it: so did we (%d of %d)",
        n_req_ok, n_req);
  CHECK(n_yield >= 2 && n_yield_ok == n_yield,
        "each time player 3 or the DJM asked for master, the real player yielded: so did we (%d of %d)", n_yield_ok,
        n_yield);
  CHECK(n_master > 50 && n_master_ok == n_master && n_mh_ok == n_mh,
        "in every status the real player 2 sent, our MASTER and Mh were the same (%d statuses)%s%s", n_master,
        why[0] ? ": " : "", why);
  CHECK(n_sn_ok == n_sn, "and our Sync_n: one more than any other player's each time master left us (%d of %d)",
        n_sn_ok, n_sn);
  CHECK(
      n_sync > 50 && n_sync_ok == n_sync,
      "and the SYNC flag: on and off at the DJM's commands, kept while master and after losing it, as the real one (%d of %d)",
      n_sync_ok, n_sync);
  printf(
      "  (our deck played whenever the real player 2 did: in %d of its statuses. It never played in this capture, and no capture holds a\n"
      "   stopped master's unsolicited handoff — that rule rests on the protocol analysis alone, not on hardware)\n",
      n_play);
}

/* ---- release A65 (DECISIONS Q309, Q311; FINDINGS Addendum 107) ---- */
/* A master (128), B follows it in sync, lined up */
static void follow(player_t *A, player_t *B, int64_t *now) {
  fresh();
  pl_init(A, 1, 12800, 0.0, 11);
  pl_init(B, 2, 12400, 0.2, 22);
  *now = 1000000;
  run_s(A, B, now, 0.3, 300);
  mdj_sync_master_press(&A->s, *now);
  run_s(A, B, now, 0.3, 300);
  mdj_sync_press(&B->s, *now);
  run_s(A, B, now, 5, 300);
}

/* A's beat jumps by `beats`. How long after the packet that confirms it B is within 5 ms of it for good, and the most
 * its tempo was off the match, % */
static double slide_of(player_t *A, player_t *B, int64_t *now, double beats, double *most) {
  A->beats += beats;
  int64_t slide = 0, out = 0;
  *most = 0;
  for (int i = 0; i < 500 * 6; i++) {
    step(A, B, now, 300);
    if (!slide && B->s.slide_end_us > *now)
      slide = *now;
    if (!slide)
      continue;
    double off = fabs(B->pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) * 100;
    if (off > *most)
      *most = off;
    if (fabs(phase_err_beats(B, A)) * 468.75 > 5)
      out = *now;
  }
  return slide ? (double)(out - slide) / 1e6 : -1;
}

static void slides(void) {
  printf(
      "[21] the master's beat jumps: B slides after it, in after 2.0 s whatever the size; no slide for a single late packet, nor for a jump that the hold takes in as fast\n");
  static const double JUMP[4] = {-0.13, 0.25, -0.4, 0.49};
  for (int k = 0; k < 4; k++) {
    player_t A, B;
    int64_t now;
    double most = 0;
    follow(&A, &B, &now);
    double took = slide_of(&A, &B, &now, JUMP[k], &most);
    double even = fabs(JUMP[k]) * 468.75 / 2000 * 100;
    /* (5 ms from the beat a little before its end; it begins 50 ms after the jump is seen) */
    double expected = 2 - 5 / (fabs(JUMP[k]) * 468.75) * 2;
    CHECK(fabs(took - expected) < 0.06 && fabs(most - even) < 0.35 && B.s.locked,
          "a jump of %+.2f beat: within 5 ms after %.2f s (%.2f by an even bend of 2.0 s), at %.2f %% (%.2f)", JUMP[k],
          took, expected, most, even);
  }
  {
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    A.beats += 0.05;
    int64_t t0 = now, out = now, slid = 0;
    double most = 0;
    for (int i = 0; i < 500 * 4; i++) {
      step(&A, &B, &now, 300);
      double off = fabs(B.pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) * 100;
      if (off > most)
        most = off;
      if (fabs(phase_err_beats(&B, &A)) * 468.75 > 5)
        out = now;
      if (B.s.slide_end_us > now)
        slid = now;
    }
    CHECK(
        !slid && (out - t0) / 1e6 < 2.4 && most < 1.51,
        "a jump of +0.05 beat, 23 ms: no jump to our clock, and the hold has it in as fast (within 5 ms after %.2f s, at %.2f %% at most)",
        (out - t0) / 1e6, most);
  }
  {
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    mdj_peer_t *m = mdj_sync_master_peer(&B.s);
    /* one packet 60 ms late, the others on time: A is not heard for that beat */
    int64_t at = m->clk.beat_us + m->clk.len_us + 60000;
    A.silent = 1;
    while (now < at - 300)
      step(&A, &B, &now, 300);
    mdj_sync_beat_rx(&B.s, 1, 12800, at);
    A.silent = 0;
    int64_t slid = B.s.slide_end_us;
    int32_t lo = B.pitch_q16, hi = lo;
    for (int i = 0; i < 500 * 3; i++) {
      step(&A, &B, &now, 300);
      if (B.pitch_q16 < lo)
        lo = B.pitch_q16;
      if (B.pitch_q16 > hi)
        hi = B.pitch_q16;
      if (B.s.slide_end_us > now)
        slid = now;
    }
    CHECK(slid <= now - 3000000 && (hi - lo) / 655.36 < 0.3,
          "one packet 60 ms late: no slide, the tempo within %.2f %%", (hi - lo) / 655.36);
  }
  {
    /* another player's jump in the middle of the slide */
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    mdj_pl_status_t st;
    status_of(&A, &st);
    st.dev = 3;
    st.flags = MDJ_PL_F_PLAY;
    st.mm = 0;
    mdj_sync_status_rx(&B.s, &st, 3, "CDJ", now);
    for (int i = 0; i < 5; i++)
      mdj_sync_beat_rx(&B.s, 3, 12800, now - 3000000 + i * 468750ll);
    A.beats += 0.25;
    while (B.s.slide_end_us <= now)
      step(&A, &B, &now, 300);
    const int64_t end = B.s.slide_end_us;
    int jumps = 0;
    for (int i = 0; i < 3; i++)
      jumps += mdj_sync_beat_rx(&B.s, 3, 12800, now - 500000 + i * 468750ll + 150000) == MDJ_BC_JUMPED;
    CHECK(jumps == 1 && B.s.slide_end_us == end && !B.s.line_up,
          "another player jumps in the middle of it (%d): not the one we follow, the slide goes on", jumps);
  }
  {
    /* one look that is wrong, as while the audio thread catches up after a stall */
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    const uint32_t wrong = pl_phase_q16(&B) + 20000;
    mdj_sync_control(&B.s, 12400, wrong & 0xffff, 1, now);
    const int seen = B.s.err_q16 > 19000;
    step(&A, &B, &now, 300);
    CHECK(seen && B.s.slide_end_us <= now && !B.s.far_us && fabs(B.pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) < 0.002,
          "one wrong look at our beat, 0.3 beat off: nothing slides for it");
  }
  {
    /* B runs in a loop as A's beat jumps: left alone, and put right as the loop is left */
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    B.loops = 1;
    A.beats += 0.3;
    double bend = 0;
    for (int i = 0; i < 500 * 5; i++) {
      step(&A, &B, &now, 300);
      bend = fmax(bend, fabs(B.pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) * 100);
    }
    const double apart = phase_err_beats(&B, &A);
    const int left = B.s.loop_apart && B.s.slide_end_us <= now;
    B.loops = 0;
    run_s(&A, &B, &now, 0.1, 300);
    CHECK(
        left && fabs(apart + 0.3) < 0.01 && bend < 0.3 && fabs(phase_err_beats(&B, &A)) < 0.01 && B.s.locked,
        "it jumps by 0.3 beat while B runs in a loop: %.2f beat behind five seconds later, nothing bends for it (%.2f %%); out of the loop B is on the beat (%.4f)",
        -apart, bend, phase_err_beats(&B, &A));
  }
  {
    /* no packet for four beats: the clock runs on, but it is a guess */
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    A.silent = 1;
    run_s(&A, &B, &now, 1, 300);
    const int known = B.s.err_known;
    run_s(&A, &B, &now, 1, 300);
    CHECK(known && !B.s.err_known && B.pitch_q16 == B.s.target_q16 && B.s.driving,
          "no beat of the master's for more than four beats: nothing to compare with, and B plays on at the match");
  }
  {
    /* a clock that begins again with a packet 60 ms late */
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    mdj_peer_t *m = mdj_sync_master_peer(&B.s);
    mdj_bc_stop(&m->clk);
    const int64_t at = m->clk.beat_us + 2 * m->clk.len_us;
    A.silent = 1;
    while (now < at + 60000)
      step(&A, &B, &now, 300);
    mdj_sync_beat_rx(&B.s, 1, 12800, at + 60000);
    int32_t lo = B.pitch_q16, hi = lo;
    for (int i = 0; i < 200; i++) {
      step(&A, &B, &now, 300);
      if (B.pitch_q16 < lo)
        lo = B.pitch_q16;
      if (B.pitch_q16 > hi)
        hi = B.pitch_q16;
    }
    CHECK(
        m->clk.n == 1 && B.s.err_known && fabs(B.s.err_q16 / 65536.0 * 468.75) > 50 && hi - lo < 70,
        "a new clock's first packet is 60 ms late (our beat seems %.0f ms off): nothing bends for it before the second (%.2f %%)",
        B.s.err_q16 / 65536.0 * 468.75, (hi - lo) / 655.36);
  }
  {
    player_t A, B;
    int64_t now;
    double most = 0;
    follow(&A, &B, &now);
    mdj_sync_own_timing(&B.s);
    double before = phase_err_beats(&B, &A), took = slide_of(&A, &B, &now, 0.25, &most);
    CHECK(B.s.bpm_sync && took < 0 && fabs(phase_err_beats(&B, &A) - before + 0.25) < 0.002,
          "B off the beat by the DJ's own timing: no slide, the offset goes with the jump (%+.3f -> %+.3f)", before,
          phase_err_beats(&B, &A));
  }
  {
    player_t A, B;
    int64_t now;
    follow(&A, &B, &now);
    A.beats += 0.3; /* A jumps; B's SYNC is pressed, off and on, before a packet of the new beat came */
    mdj_sync_press(&B.s, now);
    mdj_sync_press(&B.s, now);
    double worst = 0;
    int64_t in = 0;
    for (int i = 0; i < 500 * 4; i++) {
      step(&A, &B, &now, 300);
      double off = fabs(B.pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) * 100;
      if (off > worst)
        worst = off;
      if (!in && fabs(phase_err_beats(&B, &A)) * 468.75 < 5)
        in = now;
    }
    CHECK(
        in && worst < 1.51 && fabs(phase_err_beats(&B, &A)) < 0.01,
        "SYNC just after the master's jump: the skip once more when the jump is known, no slide (the tempo within %.2f %%)",
        worst);
  }
}

/* A is master, B follows it, C plays beside them with its beat elsewhere, and takes MASTER. B gets another master, and
 * slides after it; A has given MASTER up, with its SYNC on, and is put on C's beat at once. (Both measured on a CDJ:
 * FINDINGS Addendum 107) */
static void run_three(player_t **all, int64_t *now, double seconds) {
  for (int i = 0; i < (int)(seconds * 500); i++)
    step_n(all, 3, now, 300);
}

static void another_master(void) {
  printf(
      "[24] another player takes MASTER: the deck that gives it up skips onto the new beat, the one that followed slides\n");
  player_t A, B, C;
  player_t *all[3] = {&A, &B, &C};
  int64_t now = 1000000;
  fresh();
  pl_init(&A, 1, 12800, 0.0, 11);
  pl_init(&B, 2, 12400, 0.2, 22);
  pl_init(&C, 3, 12800, 0.35, 33);
  run_three(all, &now, 0.3);
  mdj_sync_master_press(&A.s, now);
  mdj_sync_press(&A.s, now); /* (its SYNC is on, kept for when it is not master) */
  run_three(all, &now, 0.3);
  mdj_sync_press(&B.s, now);
  run_three(all, &now, 5);
  const double apart = phase_err_beats(&B, &C);
  mdj_sync_master_press(&C.s, now);
  int64_t given = 0, slide = 0, in = 0, soon = 0;
  double bend = 0;
  for (int i = 0; i < 500 * 5; i++) {
    step_n(all, 3, &now, 300);
    if (!given && !A.s.master)
      given = now;
    if (given && !soon && fabs(phase_err_beats(&A, &C)) < 0.01)
      soon = now;
    if (!slide && B.s.slide_end_us > now)
      slide = now;
    if (slide)
      bend = fmax(bend, fabs(B.pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) * 100);
    if (fabs(phase_err_beats(&B, &C)) * 468.75 > 5)
      in = now;
  }
  const double even = fabs(apart) * 468.75 / 2000 * 100;
  CHECK(given && C.s.master && A.s.sync && soon && soon - given < 10000 && A.s.locked,
        "A gives MASTER up, its SYNC on: on C's beat %.0f ms later, by a skip of %.2f beat",
        (double)(soon - given) / 1000, fabs(apart));
  CHECK(slide && B.s.follow_num == 3 && (double)(in - slide) / 1e6 > 1.8 && (double)(in - slide) / 1e6 < 2.05 &&
            fabs(bend - even) < 0.35 && B.s.locked,
        "B, which followed A, follows C: it slides, in after %.2f s, at %.2f %% (%.2f)", (double)(in - slide) / 1e6,
        bend, even);
}

/* a CDJ on which PAUSE is pressed just on a beat sends that beat's packet with tempo 0 (seen five times:
 * Addendum 107) */
static void tempo_nought(void) {
  player_t A, B;
  int64_t now;
  follow(&A, &B, &now);
  mdj_pl_beat_t b;
  mdj_pl_msg_t m;
  uint8_t d[MDJ_PL_MAXPKT];
  memset(&b, 0, sizeof b);
  b.dev = 1;
  b.bpm100 = 12800;
  b.beat_in_bar = 1;
  b.pitch = 0;
  const int len = mdj_pl_enc_beat(d, "CDJ", &b);
  const int read = mdj_pl_parse(d, len, MDJ_PL_PORT_BEAT, 0, &m) == 0;
  const uint32_t tempo = read ? mdj_pl_eff_bpm100(m.beat.bpm100, m.beat.pitch) : 1;
  const mdj_peer_t *p = mdj_sync_master_peer(&B.s);
  const int64_t at = p->clk.beat_us + p->clk.len_us;
  A.silent = 1;
  while (now < at)
    step(&A, &B, &now, 300);
  mdj_sync_beat_rx(&B.s, 1, tempo, at);
  int right = 1;
  for (int i = 0; i < 500 * 2; i++) {
    if (i == 40)
      A.silent = 0;
    step(&A, &B, &now, 300);
    right &= B.s.driving && !B.s.out_of_range && fabs(B.pitch_q16 / 65536.0 / (12800.0 / 12400) - 1) < 0.003 &&
             B.s.slide_end_us <= now;
  }
  CHECK(
      read && !tempo && right && fabs(phase_err_beats(&B, &A)) < 0.01,
      "a beat packet with tempo 0, as a CDJ sends one when PAUSE is pressed just on a beat: B keeps its tempo and its beat");
}

static void no_beats(void) {
  printf(
      "[22] a track without beats while SYNC is on: its own fader's tempo at once, the fader works, SYNC stays on for the next track (DECISIONS Q309)\n");
  const int32_t R16 = (int32_t)(0.16 * 65536);
  player_t A, B;
  int64_t now;
  follow(&A, &B, &now);
  int32_t synced = B.pitch_q16;
  mdj_sync_fader(&B.s, 65536 - 1300, R16);
  CHECK(mdj_sync_fader(&B.s, 65536 - 1311, R16) == B.s.pitch_q16 && abs(B.s.pitch_q16 - synced) < 1100,
        "in SYNC the fader at -2 %% does nothing");
  mdj_sync_new_track(&B.s, 0);
  CHECK(B.s.sync && B.s.pitch_q16 == 65536 - 1311 && !B.s.takeover,
        "the track without beats: the fader's -2.00 %% from the load on");
  CHECK(mdj_sync_fader(&B.s, 65536 + 3000, R16) == 65536 + 3000, "the fader works at once");
  mdj_sync_master_press(&B.s, now);
  B.pitch_q16 = B.s.pitch_q16;
  B.bpm100 = 0;
  run_s(&A, &B, &now, 0.5, 300);
  CHECK(B.s.master && B.s.pitch_q16 == 65536 + 3000 && !B.s.takeover,
        "MASTER taken with it: the tempo it plays at stays, not the match of the track before");
  mdj_sync_master_press(&A.s, now);
  run_s(&A, &B, &now, 0.5, 300);
  CHECK(A.s.master && B.s.sync && !B.s.driving, "MASTER back with A: B's SYNC is on, and drives nothing");
  B.bpm100 = 12400;
  mdj_sync_new_track(&B.s, 1);
  run_s(&A, &B, &now, 2, 300);
  CHECK(B.s.sync && B.s.driving && B.s.locked && mdj_sync_fader(&B.s, 65536, R16) == B.s.pitch_q16,
        "the next track has beats: in SYNC by itself, on the beat (%.4f), the fader parked", phase_err_beats(&B, &A));
}

/* a CDJ's PLAY flag says "it plays, and its beat can be followed" (Addendum 107): whether it plays is in its play
 * state */
static void flags_of_a_cdj(void) {
  printf(
      "[23] a CDJ whose PLAY flag goes off though it plays (a hand on the platter, an uneven loop): it plays on for the roles, and gives no beat\n");
  player_t A, B;
  int64_t now;
  follow(&A, &B, &now);
  mdj_peer_t *m = mdj_sync_master_peer(&B.s);
  mdj_pl_status_t st;
  status_of(&A, &st);
  st.flags &= (uint8_t)~MDJ_PL_F_PLAY;
  mdj_sync_status_rx(&B.s, &st, BUS_IP(1), "CDJ", now);
  CHECK(m->playing && !m->beats && mdj_sync_play_err(&B.s, 0, now) == MDJ_SYNC_NOERR,
        "play state 3 without the flag: it plays, and there is no beat to go by");
  st.play_state = 4;
  mdj_sync_status_rx(&B.s, &st, BUS_IP(1), "CDJ", now);
  CHECK(m->playing && !m->beats, "in a loop (play state 4): the same");
  mdj_sync_control(&B.s, 12400, 0, 1, now);
  CHECK(B.s.driving && !B.s.err_known && B.s.pitch_q16 == B.s.target_q16, "B keeps its tempo and is not pulled");
  st.play_state = 5;
  mdj_sync_status_rx(&B.s, &st, BUS_IP(1), "CDJ", now);
  CHECK(!m->playing, "paused: it does not play");
  /* a deck that is MASTER and stops hands it to one in SYNC that plays: also to one under a hand */
  follow(&A, &B, &now);
  mdj_sync_status_rx(&A.s,
                     &(mdj_pl_status_t){.dev = 2,
                                        .track_type = 1,
                                        .play_state = 3,
                                        .flags = MDJ_PL_F_SYNC,
                                        .bpm100 = 12400,
                                        .pitch1 = 0x100000,
                                        .mh = 0xff},
                     BUS_IP(2), "CDJ", now);
  mdj_sync_tick(&A.s, 0, 1, now);
  CHECK(A.s.mh == 2, "our MASTER deck stops while the other, in SYNC, plays under a hand: MASTER is handed to it");
  /* two masters at once: the one that plays keeps it, though a hand is on its platter */
  mdj_sync_t s;
  mdj_sync_init(&s, 1);
  mdj_sync_master_press(&s, 1000000);
  mdj_sync_tick(&s, 0, 1, 1000000);
  mdj_sync_status_rx(&s,
                     &(mdj_pl_status_t){.dev = 2,
                                        .track_type = 1,
                                        .play_state = 3,
                                        .flags = MDJ_PL_F_MASTER,
                                        .mm = 1,
                                        .bpm100 = 12400,
                                        .pitch1 = 0x100000,
                                        .mh = 0xff},
                     1, "CDJ", 1000000);
  CHECK(!s.master, "two masters, ours stands and the other plays under a hand: ours lets go");
}

/* a number belongs to the address whose status comes under it, for as long as that one is heard */
static void one_number(void) {
  enum { ONE = 0x0a000001, OTHER = 0x0a000009, SECOND_ONE = 0x0a00000a };

  mdj_sync_t s;
  mdj_sync_init(&s, 2);
  mdj_pl_status_t st = {.dev = 1, .play_state = 3, .track_type = 1, .bpm100 = 12800, .pitch1 = 0x100000, .mh = 0xff};
  st.flags = MDJ_PL_F_PLAY | MDJ_PL_F_MASTER;
  const int64_t t = 1000000;
  printf("  two devices with one number\n");
  mdj_sync_status_rx(&s, &st, ONE, "THE FIRST", t);
  mdj_peer_t *p = mdj_sync_peer(&s, 1);
  mdj_sync_beat_rx(&s, 1, 12800, t);
  mdj_sync_beat_rx(&s, 1, 12800, t + 468750);
  mdj_sync_extra_rx(&s, 1, 5, 2);
  st.flags = MDJ_PL_F_PLAY;
  CHECK(!mdj_sync_second(p, OTHER, t) && mdj_sync_beat_is_its(p, OTHER, t),
        "another address by itself is no second device: a unit can have two");
  mdj_sync_status_rx(&s, &st, OTHER, "THE SECOND", t + MDJ_SYNC_NUMBER_US - 1);
  CHECK(p->ip == ONE && p->master && !strcmp(p->name, "THE FIRST") && p->key == 5 && p->clk.n,
        "a status from another address, a hair under a second after the first one's: passed over");
  CHECK(mdj_sync_second(p, OTHER, t + 1100000) && !mdj_sync_second(p, ONE, t + 1100000) &&
            !mdj_sync_second(p, SECOND_ONE, t + 1100000) && !mdj_sync_second(p, OTHER, t + 2 * MDJ_SYNC_NUMBER_US),
        "... that one is a second device now, for a second; no other address is");
  p->own_beat_us = t;
  CHECK(!mdj_sync_beat_is_its(p, SECOND_ONE, t + 2 * MDJ_SYNC_NUMBER_US - 1) &&
            mdj_sync_beat_is_its(p, SECOND_ONE, t + 2 * MDJ_SYNC_NUMBER_US),
        "a beat from elsewhere is not its, for two seconds after one that came from its own address");
  mdj_sync_status_rx(&s, &st, OTHER, "THE SECOND", t + MDJ_SYNC_NUMBER_US);
  CHECK(s.npeer == 1 && p->ip == OTHER && !p->master && p->key == -1 && !p->key_shift && !p->clk.n,
        "a second after the first one's last status the number is the second one's, and nothing of the first is left");
  /* the second one is MASTER, the first is not */
  mdj_pl_status_t idle = st, leads = st, other = st;
  idle.flags = MDJ_PL_F_PLAY;
  leads.flags = other.flags = MDJ_PL_F_PLAY | MDJ_PL_F_MASTER;
  other.dev = 3;
  mdj_sync_init(&s, 2);
  mdj_sync_status_rx(&s, &idle, ONE, "THE FIRST", t);
  mdj_sync_status_rx(&s, &leads, OTHER, "THE SECOND", t + 1000);
  p = mdj_sync_peer(&s, 1);
  CHECK(p->ip == OTHER && p->master,
        "the first one is no MASTER, the second is: with no other MASTER it has the number at once");
  mdj_sync_status_rx(&s, &idle, ONE, "THE FIRST", t + 2000);
  CHECK(p->ip == OTHER && p->master, "... and keeps it while the first one goes on");
  mdj_sync_init(&s, 2);
  mdj_sync_status_rx(&s, &other, SECOND_ONE, "PLAYER 3", t);
  mdj_sync_status_rx(&s, &idle, ONE, "THE FIRST", t);
  mdj_sync_status_rx(&s, &leads, OTHER, "THE SECOND", t + 1000);
  CHECK(mdj_sync_peer(&s, 1)->ip == ONE,
        "player 3 is MASTER: the second player 1 is passed over (a half of the network has just been joined)");
  mdj_sync_init(&s, 2);
  s.master = 1;
  s.master_us = t - 10000000;
  mdj_sync_status_rx(&s, &idle, ONE, "THE FIRST", t);
  mdj_sync_status_rx(&s, &leads, OTHER, "THE SECOND", t + 1000);
  CHECK(mdj_sync_peer(&s, 1)->ip == ONE && s.master, "we are MASTER: it is passed over too");
}

int main(int argc, char **argv) {
  const int32_t R16 = (int32_t)(0.16 * 65536);
  printf(
      "[1] SYNC on B with no master: B asks A to become master (sync control 01); A is master, B matches A's tempo and is on its beat\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.30, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.5, 500);
    CHECK(A.s.npeer == 1 && B.s.npeer == 1 && !A.s.master && !B.s.master,
          "both hear each other's status, nobody is master yet");
    double e0 = phase_err_beats(&B, &A);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 0.4, 500);
    CHECK(A.s.master && !B.s.master && B.s.sync && mdj_sync_master_peer(&B.s) &&
              mdj_sync_master_peer(&B.s)->num == A.num,
          "B asked A; A took master, B follows A");
    int32_t pmax = 0, pmin = 1 << 30;
    for (int i = 0; i < 500 * 4; i++) {
      step(&A, &B, &now, 500);
      if (B.pitch_q16 > pmax)
        pmax = B.pitch_q16;
      if (B.pitch_q16 < pmin)
        pmin = B.pitch_q16;
    }
    double e1 = phase_err_beats(&B, &A);
    double tgt = 12800.0 / 12400.0;
    CHECK(fabs(e0) > 0.1 && fabs(e1) < 0.01,
          "phase: %.3f beat off at SYNC, %.4f after 4.4 s (the skip, by A's beat packets)", e0, e1);
    CHECK(fabs(B.pitch_q16 / 65536.0 - tgt) < 0.001, "tempo: B runs at %.4fx (128/124 = %.4f)", B.pitch_q16 / 65536.0,
          tgt);
    CHECK(pmax <= (int32_t)(tgt * 65536 * 1.0151) && pmin >= (int32_t)(tgt * 65536 * 0.9849),
          "no bend for it: the tempo never left the hold's 1.5 %% around the match (%.3f .. %.3f; DECISIONS Q309)",
          pmin / 65536.0, pmax / 65536.0);
    CHECK(B.s.locked && !B.s.line_up, "B reports locked, no skip due any more");
    run_s(&A, &B, &now, 10, 500);
    double e2 = phase_err_beats(&B, &A);
    CHECK(fabs(e2) < 0.004, "after 14 s the phase holds within 0.004 beat (%.4f) at 0.5 ms of network delay", e2);
    CHECK(B.pitch_q16 / 65536.0 > tgt * 0.985 && B.pitch_q16 / 65536.0 < tgt * 1.015,
          "and the hold band is the 1.5 %% one (%.4fx)", B.pitch_q16 / 65536.0);
    B.beats += 0.9;
    int32_t p0 = B.pitch_q16;
    run_s(&A, &B, &now, 1.2, 500);
    CHECK(B.s.err_q16 < 0 && B.pitch_q16 > p0,
          "0.9 beat ahead, and by no doing of its own, reads as 0.1 behind: B speeds up (pitch %.4f -> %.4f)",
          p0 / 65536.0, B.pitch_q16 / 65536.0);
    run_s(&A, &B, &now, 1, 500);
    CHECK(fabs(phase_err_beats(&B, &A)) < 0.004, "and is in after 2.2 s, by the slide (%.4f)", phase_err_beats(&B, &A));
    printf("[2] SYNC off: tempo takeover — the pitch stays until the fader passes through it\n");
    int32_t synced = B.pitch_q16;
    mdj_sync_press(&B.s, now);
    CHECK(!B.s.sync && B.s.takeover, "SYNC off: parked, takeover armed (fader at 0.00 %%, deck at %+.2f %%)",
          (synced - 65536) / 655.36);
    CHECK(mdj_sync_fader(&B.s, 65536 + 1000, R16) == synced,
          "the fader at +1.5 %% (below the parked +3.2 %%): the deck keeps %+.2f %%", (synced - 65536) / 655.36);
    CHECK(mdj_sync_fader(&B.s, 65536 + 3000, R16) == 65536 + 3000 && !B.s.takeover,
          "the fader passing through to +4.6 %%: the deck follows it again");
    CHECK(mdj_sync_fader(&B.s, 65536, R16) == 65536, "and from then on every move");
    printf(
        "[3] MASTER on B while A is master: B asks A, A yields and names B (Mh), B asserts, A drops it with Sync_n = one more; pressed again: released\n");
    uint32_t sn = A.s.sync_n;
    mdj_sync_master_press(&B.s, now);
    CHECK(B.s.req_to == A.num && !B.s.master, "B's request is out to A; B is not master yet");
    int seen_mh = 0;
    for (int i = 0; i < 150; i++) {
      step(&A, &B, &now, 500);
      if (A.s.master && A.s.mh == B.num)
        seen_mh = 1;
    }
    CHECK(B.s.master && !A.s.master && seen_mh && A.s.sync_n == sn + 1 && A.s.mh == 0xff && !B.s.req_to,
          "B is master, A dropped it after naming B in Mh; A's Sync_n %u -> %u, Mh back to ff", sn, A.s.sync_n);
    mdj_sync_master_press(&B.s, now);
    run_s(&A, &B, &now, 0.3, 500);
    CHECK(!B.s.master && !A.s.master, "released: nobody is master");
  }
  printf(
      "[4] the unsolicited handoff: master A's track is unloaded while B is synced and playing -> A names B, B takes master\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12800, 0.25, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 3, 300);
    CHECK(A.s.master && B.s.sync && B.s.locked, "A master, B synced and locked");
    A.has_track = 0;
    A.playing = 0;
    run_s(&A, &B, &now, 0.5, 300);
    CHECK(B.s.master && !B.s.sync && !A.s.master && B.s.handovers == 1,
          "A has no track: it named B, B is master now, A is not");
    A.has_track = 1;
    A.playing = 1;
    A.track = 12;
    A.beats = 0.4;
    mdj_sync_press(&A.s, now);
    run_s(&A, &B, &now, 4, 300);
    CHECK(A.s.sync && !A.s.master && fabs(phase_err_beats(&A, &B)) < 0.01,
          "A loads a track and presses SYNC: it follows B now (phase %.4f)", phase_err_beats(&A, &B));
    B.playing = 0;
    run_s(&A, &B, &now, 0.5, 300);
    CHECK(A.s.master && !B.s.master,
          "master B pauses while A is synced and playing: B hands master to A (a CDJ does the same)");
    printf(
        "[5] a master that falls silent: kept 8 s (a player of ours loading a long track is silent for seconds), then forgotten and the synced, playing deck takes master\n");
    B.playing = 1;
    run_s(&A, &B, &now, 2, 300);
    CHECK(B.s.sync && A.s.master && B.s.locked, "B kept its SYNC through losing master: it follows A, locked");
    int64_t t0 = now;
    A.silent = 1;
    for (int i = 0; i < 500 * 4; i++)
      step(&A, &B, &now, 300);
    CHECK(!B.s.master && B.s.sync && mdj_sync_peer(&B.s, A.num) != 0,
          "A silent for 4 s: still its follower (no takeover inside 8 s)");
    for (int i = 0; i < 500 * 5; i++)
      step(&A, &B, &now, 300);
    CHECK(B.s.master && mdj_sync_peer(&B.s, A.num) == 0 && now - t0 >= 8000000,
          "A silent for 9 s: forgotten after 8 s, B took master");
  }
  printf(
      "[6] the tempo SYNC follows to (DECISIONS Q309): the fader's range is no bound; from +100 %% on the deck stands there, flagged, and no beat is held\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 15000, 0.0, 11);
    pl_init(&B, 2, 10000, 0.3, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 4, 300);
    CHECK(!B.s.out_of_range && B.s.locked && fabs(B.pitch_q16 / 65536.0 - 1.5) < 0.002,
          "150/100: followed at %.3fx, on the beat (%.4f)", B.pitch_q16 / 65536.0, phase_err_beats(&B, &A));
    B.bpm100 = 33400;
    mdj_sync_new_track(&B.s, 1);
    run_s(&A, &B, &now, 4, 300);
    CHECK(!B.s.out_of_range && B.s.locked && fabs(B.pitch_q16 / 65536.0 - 150.0 / 334) < 0.002,
          "a 334 BPM track: at %.3fx, on the beat (%.4f)", B.pitch_q16 / 65536.0, phase_err_beats(&B, &A));
    B.bpm100 = 7000;
    mdj_sync_new_track(&B.s, 1);
    int32_t lo = INT32_MAX, hi = 0;
    run_s(&A, &B, &now, 0.5, 300);
    for (int i = 0; i < 500 * 5; i++) {
      step(&A, &B, &now, 300);
      if (B.pitch_q16 < lo)
        lo = B.pitch_q16;
      if (B.pitch_q16 > hi)
        hi = B.pitch_q16;
    }
    CHECK(B.s.out_of_range && lo == 131072 && hi == 131072 && !B.s.locked,
          "a 70 BPM track, 150/70 = 2.14x: the deck stands at +100 %% and flagged, and does not swing (%.3f..%.3fx)",
          lo / 65536.0, hi / 65536.0);
    B.bpm100 = 14000;
    mdj_sync_new_track(&B.s, 1);
    run_s(&A, &B, &now, 4, 300);
    CHECK(!B.s.out_of_range && B.s.locked && fabs(B.pitch_q16 / 65536.0 - 15000.0 / 14000.0) < 0.002,
          "a 140 BPM track then: %.4fx, on the beat again", B.pitch_q16 / 65536.0);

    /* half the master's tempo exactly is out of range, too: at the bound there is nothing left to catch up with */
    static const struct {
      uint32_t master, track;
      int32_t stands; /* (0: it follows) */
    } AT[] = {{17400, 8800, 0}, {17400, 8700, 131072}, {17400, 8600, 131072}, {200, 12800, 1024}};

    for (unsigned k = 0; k < sizeof AT / sizeof *AT; k++) {
      A.bpm100 = AT[k].master;
      B.bpm100 = AT[k].track;
      mdj_sync_new_track(&B.s, 1);
      run_s(&A, &B, &now, 4, 300);
      A.beats += 0.3; /* (the deck is behind now) */
      int steady = 1;
      for (int i = 0; i < 500 * 20; i++) {
        step(&A, &B, &now, 300);
        steady &= B.pitch_q16 == AT[k].stands;
      }
      const double off = phase_err_beats(&B, &A);
      const int follows = !B.s.out_of_range && B.s.locked && fabs(off) < 0.01;
      CHECK(AT[k].stands ? B.s.out_of_range && !B.s.locked && steady : follows,
            "a master at %.2f that jumps 0.3 beat ahead, a track of %.2f: %s (%.4fx, %.3f beat off after 20 s)",
            AT[k].master / 100.0, AT[k].track / 100.0,
            AT[k].stands ? "the deck stands at the bound, flagged and steady" : "on its beat again",
            B.pitch_q16 / 65536.0, off);
    }
  }
  printf(
      "[7] two MASTER presses at once with no master: the lower number keeps it; a status carrying our own number is ignored; a master with no tempo is not followed\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12800, 0.0, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    mdj_sync_master_press(&B.s, now);
    CHECK(A.s.master && B.s.master, "both took it (nobody was master)");
    run_s(&A, &B, &now, 0.3, 300);
    CHECK(A.s.master && !B.s.master, "A (player 1) keeps master, B dropped it");
    mdj_pl_status_t me;
    memset(&me, 0, sizeof me);
    me.dev = 1;
    me.flags = MDJ_PL_F_MASTER;
    mdj_sync_status_rx(&A.s, &me, 1, "X", now);
    CHECK(A.s.master && A.s.npeer == 1, "a status carrying our own number changes nothing");
    mdj_sync_press(&B.s, now);
    A.bpm100 = 0;
    run_s(&A, &B, &now, 1, 300);
    CHECK(B.s.sync && B.pitch_q16 == 65536, "the master without a tempo (no grid): B stays at its own pitch");
  }
  printf(
      "[8] SYNC on with no player to follow never deadens the fader; a master appearing takes over, SYNC off hands back by takeover\n");
  {
    mdj_sync_t s;
    mdj_sync_init(&s, 3);
    mdj_sync_press(&s, 1000000);
    CHECK(s.sync && !mdj_sync_master_peer(&s), "SYNC on, nobody on the network");
    CHECK(mdj_sync_fader(&s, 65536 + 2000, R16) == 65536 + 2000 &&
              mdj_sync_fader(&s, 65536 - 3000, R16) == 65536 - 3000,
          "the fader drives the pitch (no master to follow)");
    mdj_pl_status_t st;
    memset(&st, 0, sizeof st);
    st.dev = 4;
    st.flags = MDJ_PL_F_MASTER | MDJ_PL_F_PLAY;
    st.mm = 1;
    st.mh = 0xff;
    st.bpm100 = 12800;
    st.pitch1 = 0x100000;
    st.play_state = 3;
    st.track_type = 1;
    mdj_sync_status_rx(&s, &st, 1, "CDJ", 1000000);
    mdj_sync_beat_rx(&s, 4, 12800, 1000000);
    CHECK(mdj_sync_control(&s, 12000, 0, 1, 1000000) && s.pitch_q16 > 65536 + 4000,
          "a master appears: the sync sets the pitch (%.4fx)", s.pitch_q16 / 65536.0);
    CHECK(mdj_sync_fader(&s, 65536, R16) == s.pitch_q16, "and the fader is parked");
    mdj_sync_press(&s, 1000000);
    CHECK(!s.sync && s.takeover, "SYNC off away from the fader: takeover armed");
  }
  printf(
      "[9] the handover keeps the tempo: B (124 BPM) synced to A (128) takes master when A stops — still at 128, the fader takes over only when moved through it\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 5, 300);
    double tgt = 12800.0 / 12400.0;
    CHECK(B.s.sync && B.s.locked && fabs(B.pitch_q16 / 65536.0 - tgt) < 0.002,
          "B synced and locked at %.4fx (fader at 0.00 %%)", B.pitch_q16 / 65536.0);
    A.has_track = 0;
    A.playing = 0;
    run_s(&A, &B, &now, 0.5, 300);
    int32_t p = mdj_sync_fader(&B.s, 65536, R16);
    CHECK(B.s.master && !B.s.sync && B.s.takeover && fabs(p / 65536.0 - tgt) < 0.002,
          "A's track ended: B is master and still plays at %.4fx, not the fader's 1.0000x (takeover armed)",
          p / 65536.0);
    CHECK(mdj_sync_fader(&B.s, 65536 + 1311, R16) == p,
          "the fader to +2 %% (short of the %+.2f %% B plays at): the tempo stays", (p - 65536) / 655.36);
    CHECK(mdj_sync_fader(&B.s, 65536 + 2621, R16) == 65536 + 2621 && !B.s.takeover,
          "the fader through it to +4 %%: the fader has the tempo again");
  }
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 5, 300);
    int32_t ps = B.s.pitch_q16;
    mdj_sync_master_press(&B.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    int32_t p = mdj_sync_fader(&B.s, 65536, R16);
    CHECK(
        B.s.master && !A.s.master && abs(p - ps) < 200 && B.s.takeover,
        "MASTER pressed on the synced B: request, yield, B is master at the synced %.4fx (takeover armed), A dropped it",
        p / 65536.0);
  }
  printf(
      "[10] SYNC on both decks with no master: they ask each other — the lower number keeps master, the other goes back to SYNC and follows\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12600, 0.3, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&A.s, now);
    mdj_sync_press(&B.s, now);
    CHECK(A.s.elect_num == B.num && B.s.elect_num == A.num, "each asked the other (sync control 01)");
    run_s(&A, &B, &now, 5, 300);
    CHECK(A.s.master && !B.s.master && B.s.sync && B.s.locked && fabs(phase_err_beats(&B, &A)) < 0.01,
          "A (player 1) is master, B is synced and locked (phase %.4f), not left unsynced", phase_err_beats(&B, &A));
  }
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12000, 0.0, 11);
    pl_init(&B, 2, 12800, 0.3, 22);
    A.has_track = 0;
    A.playing = 0;
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 0.5, 300);
    mdj_sync_press(&A.s, now);
    CHECK(A.s.elect_num == B.num && !B.s.elect_num,
          "A (no track yet) presses SYNC and asks B; B has asked nobody (A has no track)");
    run_s(&A, &B, &now, 0.5, 300);
    CHECK(B.s.master, "B, asked, takes master although its SYNC is on");
    A.has_track = 1;
    A.playing = 1;
    run_s(&A, &B, &now, 5, 300);
    CHECK(B.s.master && !A.s.master && A.s.sync && B.pitch_q16 == 65536 &&
              fabs(A.pitch_q16 / 65536.0 - 12800.0 / 12000.0) < 0.002,
          "A loads a 120 BPM track and follows B (%.4fx); B, on air, keeps 1.0000x", A.pitch_q16 / 65536.0);
  }
  printf(
      "[11] three units, SYNC pressed on all with nobody master and the requests in a ring: one master, the other two synced to it\n");
  {
    static const uint8_t nums[2][3] = {{1, 2, 3}, {1, 3, 2}};
    for (int v = 0; v < 2; v++) {
      fresh();
      player_t P[3];
      player_t *ps[3] = {&P[0], &P[1], &P[2]};
      int64_t now = 1000000;
      for (int i = 0; i < 3; i++)
        pl_init(&P[i], nums[v][i], 12000 + 400 * (uint32_t)i, 0.1 * i, 30 + (uint32_t)i);
      for (int i = 0; i < 150; i++)
        step_n(ps, 3, &now, 300);
      /* each asks the next: a ring */
      for (int i = 0; i < 3; i++) {
        P[i].s.sync = 1;
        mdj_sync_line_up(&P[i].s);
        P[i].s.elect_num = P[(i + 1) % 3].num;
        P[i].s.elect_us = now;
        mdj_sync_act(&P[i].s, MDJ_SYNC_ACT_CTL, P[(i + 1) % 3].num, MDJ_PL_SYNC_MASTER);
      }
      for (int i = 0; i < 500 * 6; i++)
        step_n(ps, 3, &now, 300);
      int nm = 0, ns = 0, lk = 0;
      for (int k = 0; k < 3; k++) {
        nm += P[k].s.master;
        ns += P[k].s.sync && !P[k].s.master;
        lk += P[k].s.locked;
      }
      CHECK(nm == 1 && ns == 2 && lk == 2, "ring %d->%d->%d->%d: %d master, %d synced and %d locked after 6 s",
            nums[v][0], nums[v][1], nums[v][2], nums[v][0], nm, ns, lk);
    }
  }
  printf(
      "[12] master taken away by the other deck's MASTER: a deck whose SYNC is on follows the new master, one with SYNC off stays free at its tempo (as a CDJ)\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 5, 300);
    A.has_track = 0;
    A.playing = 0;
    run_s(&A, &B, &now, 0.5, 300);
    int32_t pb = B.pitch_q16;
    CHECK(B.s.master && B.s.sync_wanted && (mdj_sync_flags(&B.s) & MDJ_PL_F_SYNC),
          "A's track ended: B is master by handover at %.4fx, its SYNC still lit (status F: master + sync)",
          pb / 65536.0);
    A.has_track = 1;
    A.playing = 1;
    A.track = 12;
    A.bpm100 = 12000;
    A.pitch_q16 = 65536;
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 5, 300);
    CHECK(A.s.master && !B.s.master && B.s.sync && B.s.locked &&
              fabs(B.pitch_q16 / 65536.0 - 12000.0 / 12400.0) < 0.002,
          "A loads a 120 BPM track and presses MASTER: B's SYNC is on, so it follows A — %.4fx (120/124)",
          B.pitch_q16 / 65536.0);
  }
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&B.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    int32_t pb = B.pitch_q16;
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 3, 300);
    CHECK(A.s.master && !B.s.master && !B.s.sync && B.pitch_q16 == pb,
          "B was master with SYNC off; A takes MASTER: B stays free at %.4fx", B.pitch_q16 / 65536.0);
    mdj_sync_master_press(&B.s, now);
    run_s(&A, &B, &now, 0.5, 300);
    mdj_sync_press(&B.s, now);
    CHECK(B.s.master && B.s.sync_wanted && !B.s.sync,
          "SYNC pressed while master: lit (kept for later), nothing to follow now");
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 3, 300);
    CHECK(A.s.master && B.s.sync && B.s.locked, "so when A takes master back, B follows it");
  }
  printf(
      "[13] a request nobody answers (a master that ignores it): dropped after 2 s, still not master; the master leaving lets the next press take it at once\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12800, 0.0, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    A.deaf = 1;
    mdj_sync_master_press(&B.s, now);
    run_s(&A, &B, &now, 1, 300);
    CHECK(B.s.req_to == A.num && !B.s.master, "B asked, A (deaf) did not answer: B waits");
    run_s(&A, &B, &now, 1.5, 300);
    CHECK(!B.s.req_to && !B.s.master && A.s.master, "2 s on: the request is dropped, A is still master");
    A.deaf = 0;
    A.silent = 1;
    run_s(&A, &B, &now, 8.5, 300);
    mdj_sync_master_press(&B.s, now);
    CHECK(B.s.master, "A gone (8 s): MASTER on B takes it at once");
  }
  printf("[14] a DJM as tempo master (mixer status, its beat packets): B follows its tempo and phase\n");
  {
    mdj_sync_t s;
    mdj_sync_init(&s, 2);
    int64_t now = 1000000;
    double beats = 0.37;
    int32_t pitch = 65536;
    const uint32_t mbpm = 12000, my = 11600;
    for (int i = 0; i < 500 * 8; i++) {
      now += 2000;
      double mb = (now - 1000000) * mbpm / 6e9;
      if (i % 100 == 0) {
        mdj_pl_status_t st;
        memset(&st, 0, sizeof st);
        st.dev = 0x21;
        st.is_mixer = 1;
        st.flags = 0xf0;
        st.bpm100 = (uint16_t)mbpm;
        st.pitch1 = 0x100000;
        st.mh = 0xff;
        mdj_sync_status_rx(&s, &st, 0x21, "DJM-2000nexus", now);
      }
      if (floor(mb) > floor(mb - 2000 * mbpm / 6e9))
        mdj_sync_beat_rx(&s, 0x21, mbpm, now - (int64_t)((mb - floor(mb)) * 6e9 / mbpm));
      if (i == 10)
        mdj_sync_press(&s, now);
      beats += 2000 * my / 6e9 * (pitch / 65536.0);
      double f = beats - floor(beats);
      uint32_t ph = (uint32_t)(f * 65536.0) & 0xffff;
      int32_t e = s.line_up ? mdj_sync_play_err(&s, ph, now) : MDJ_SYNC_NOERR;
      if (e != MDJ_SYNC_NOERR) {
        beats -= e / 65536.0;
        ph -= (uint32_t)e;
        mdj_sync_lined_up(&s, now);
      }
      if (mdj_sync_control(&s, my, ph & 0xffff, 1, now))
        pitch = s.pitch_q16;
    }
    double mb = (now - 1000000) * mbpm / 6e9, d = (beats - floor(beats)) - (mb - floor(mb));
    if (d >= 0.5)
      d -= 1;
    if (d < -0.5)
      d += 1;
    CHECK(mdj_sync_master_peer(&s) && mdj_sync_master_peer(&s)->is_mixer &&
              fabs(pitch / 65536.0 - 120.0 / 116.0) < 0.002 && fabs(d) < 0.01,
          "B follows the mixer at %.4fx (120/116), %.4f beat off", pitch / 65536.0, d);
  }
  printf("[16] sync control from a DJM: 10 sync on, 20 off, 01 become master (by request to the master there is)\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12800, 0.0, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_ctl_rx(&B.s, MDJ_PL_SYNC_ON, now);
    CHECK(B.s.sync, "10: SYNC on");
    mdj_sync_ctl_rx(&B.s, MDJ_PL_SYNC_OFF, now);
    CHECK(!B.s.sync, "20: SYNC off");
    mdj_sync_ctl_rx(&B.s, MDJ_PL_SYNC_MASTER, now);
    run_s(&A, &B, &now, 0.5, 300);
    CHECK(B.s.master && !A.s.master, "01: B asked A for master and has it");
  }
  printf(
      "[17] a master that stalls (a long track load runs in our main loop: no status meanwhile): 3.5 s is no takeover — back with a new track,\n"
      "     stopped, it hands master to the synced, playing deck (the unsolicited handoff) and that deck's tempo never moves (review finding 2)\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 5, 300);
    double tgt = 12800.0 / 12400.0;
    int32_t lo = B.pitch_q16, hi = B.pitch_q16;
    A.silent = 1;
    A.playing = 0;
    for (int i = 0; i < 500 * 35 / 10; i++) {
      step(&A, &B, &now, 300);
      if (B.pitch_q16 < lo)
        lo = B.pitch_q16;
      if (B.pitch_q16 > hi)
        hi = B.pitch_q16;
    }
    CHECK(!B.s.master && B.s.sync && !B.s.handovers, "A silent 3.5 s while loading: B still follows A, no takeover");
    A.silent = 0;
    A.bpm100 = 12000;
    A.track = 12;
    A.beats = 0.0;
    for (int i = 0; i < 500 * 2; i++) {
      step(&A, &B, &now, 300);
      if (B.pitch_q16 < lo)
        lo = B.pitch_q16;
      if (B.pitch_q16 > hi)
        hi = B.pitch_q16;
    }
    CHECK(
        B.s.master && !A.s.master && B.s.handovers == 1 && fabs(lo / 65536.0 - tgt) < 0.016 &&
            fabs(hi / 65536.0 - tgt) < 0.016,
        "A back with a stopped 120 BPM track: it named B, B is master at %.4f..%.4fx (it played %.4fx), no step to A's new tempo",
        lo / 65536.0, hi / 65536.0, tgt);
  }
  printf(
      "[18] two masters after a long silence: the playing deck keeps master; both playing, the lower number keeps it and the other, on air,\n"
      "     turns SYNC off at its tempo instead of jumping to the other's (review finding 2: -6.3 %% in the review's run)\n");
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 5, 300);
    double tgt = 12800.0 / 12400.0;
    A.silent = 1;
    A.deaf = 1;
    A.playing = 0;
    run_s(&A, &B, &now, 9, 300);
    CHECK(B.s.master && A.s.master && B.s.handovers == 1,
          "A silent and deaf 9 s (stalled): B took master after 8 s, A still thinks it is master");
    int32_t pb = B.pitch_q16;
    A.silent = 0;
    A.deaf = 0;
    A.bpm100 = 12000;
    A.track = 12;
    run_s(&A, &B, &now, 1, 300);
    CHECK(B.s.master && !A.s.master && B.pitch_q16 == pb && fabs(pb / 65536.0 - tgt) < 0.016,
          "A back stopped (a new 120 BPM track): two masters, B plays and keeps it at %.4fx; A dropped it",
          B.pitch_q16 / 65536.0);
  }
  {
    fresh();
    player_t A, B;
    pl_init(&A, 1, 12800, 0.0, 11);
    pl_init(&B, 2, 12400, 0.2, 22);
    int64_t now = 1000000;
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_master_press(&A.s, now);
    run_s(&A, &B, &now, 0.3, 300);
    mdj_sync_press(&B.s, now);
    run_s(&A, &B, &now, 5, 300);
    A.silent = 1;
    A.deaf = 1;
    run_s(&A, &B, &now, 9, 300);
    int32_t pb = B.pitch_q16;
    A.silent = 0;
    A.deaf = 0;
    A.bpm100 = 12000;
    A.track = 12;
    A.beats = 0.0;
    int32_t lo = pb, hi = pb;
    for (int i = 0; i < 500 * 3; i++) {
      step(&A, &B, &now, 300);
      if (B.pitch_q16 < lo)
        lo = B.pitch_q16;
      if (B.pitch_q16 > hi)
        hi = B.pitch_q16;
    }
    CHECK(
        A.s.master && !B.s.master && !B.s.sync && B.s.sync_dropped && lo == pb && hi == pb,
        "A back playing a 120 BPM track (CONTINUE): both play, A (player 1) keeps master; B's SYNC goes off and B stays at %.4fx (not 120/124 = %.4f)",
        pb / 65536.0, 12000.0 / 12400.0);
    CHECK(mdj_sync_fader(&B.s, 65536, R16) == pb && B.s.takeover,
          "B's fader (at 0 %%) takes over only where it passes through %.4fx", pb / 65536.0);
  }
  printf(
      "[19] a network of 15 devices (14 others: more than the table's 12): the master and the deck we follow are never dropped to make room\n"
      "     (review finding 3: with 9 the master was dropped every few statuses and its follower took master 1200 times in 20 s)\n");
  {
    fresh();
    player_t P[15];
    player_t *ps[15];
    int64_t now = 1000000;
    static const uint8_t nums[15] = {1, 2, 3, 4, 5, 6, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19};
    for (int i = 0; i < 15; i++) {
      pl_init(&P[i], nums[i], 12000 + 50 * (uint32_t)i, 0.1 * i, 40 + (uint32_t)i);
      ps[i] = &P[i];
      if (i >= 2)
        P[i].playing = i % 2;
    }
    for (int i = 0; i < 150; i++)
      step_n(ps, 15, &now, 300);
    mdj_sync_master_press(&P[0].s, now);
    for (int i = 0; i < 150; i++)
      step_n(ps, 15, &now, 300);
    mdj_sync_press(&P[1].s, now);
    int flips = 0, lost = 0, was = P[1].s.master;
    for (int i = 0; i < 500 * 20; i++) {
      step_n(ps, 15, &now, 300);
      if (P[1].s.master != was) {
        flips++;
        was = P[1].s.master;
      }
      if (!mdj_sync_peer(&P[1].s, 1))
        lost++;
    }
    CHECK(
        P[1].s.npeer == MDJ_SYNC_PEERS && !flips && !lost && !P[1].s.handovers && P[0].s.master && P[1].s.sync &&
            P[1].s.locked,
        "20 s: the table full (%d), the master never dropped (%d polls without it), no takeover (%d flips), player 2 locked to player 1",
        P[1].s.npeer, lost, flips);
  }
  printf("[20] MASTER needs a player number: before the claim is done the button does nothing\n");
  {
    mdj_sync_t s;
    mdj_sync_init(&s, 0);
    mdj_sync_master_press(&s, 1000000);
    CHECK(!s.master && !s.req_to, "no number: MASTER not taken");
    s.my_num = 3;
    mdj_sync_master_press(&s, 1000000);
    CHECK(s.master, "player 3: MASTER taken (nobody else had it)");
  }
  slides();
  no_beats();
  flags_of_a_cdj();
  tempo_nought();
  another_master();
  one_number();
  if (argc > 1)
    replay(argv[1]);
  return verdict();
}
