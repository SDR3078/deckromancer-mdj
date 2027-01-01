/* prolink_test — the Pro DJ Link codec and the player-number claim (mdj_prolink.h, Addendum 55).
 *   prolink_test                  every encoder field by field against the published layouts, decode(encode) round
 *                                 trips, the parser on every truncation and on random bytes, and the claim on a
 *                                 simulated network: alone, a number asked for, numbers taken, conflicts both ways, a
 *                                 settled player cutting a series short, a mixer's channel port assigning the number, a
 *                                 full network, two of us at once;
 *                                 [13] our own packets from another of our addresses, or carrying our MAC, never a
 *                                 device, a claim or a conflict (FINDINGS Addendum 60: the first unit had a DHCP and a
 *                                 link-local address)
 *   prolink_test PACKETS.txt      the same, plus every packet of real captures (tests/pcap_extract.py output): each one
 *                                 decoded, invariants per device, and our encoders fed the decoded fields must give the
 *                                 real packet back byte for byte, but for the bytes we choose to differ in (listed
 *                                 below)
 * Exit code 1 when a check fails. */
#include "dj/mdj_prolink.h"
#include "only_tests.h"
#include <stdio.h>
#include <stdlib.h>
#include "check.h"

static const uint8_t MAC1[6] = {0x74, 0x5e, 0x1c, 0x56, 0xca, 0x54}, MAC2[6] = {0x74, 0x5e, 0x1c, 0x56, 0x67, 0xac};

static int be16_at(const uint8_t *o, int off, uint32_t v) {
  return mdj_be16(o + off) == v;
}

static int beat_eq(const mdj_pl_beat_t *x, const mdj_pl_beat_t *y) {
  return x->dev == y->dev && x->beat_in_bar == y->beat_in_bar && x->next_beat == y->next_beat &&
         x->second_beat == y->second_beat && x->next_bar == y->next_bar && x->fourth_beat == y->fourth_beat &&
         x->second_bar == y->second_bar && x->eighth_beat == y->eighth_beat && x->pitch == y->pitch &&
         x->bpm100 == y->bpm100;
}

static int be32_at(const uint8_t *o, int off, uint32_t v) {
  return mdj_be32(o + off) == v;
}

static int name_at(const uint8_t *o, int off, const char *nm) {
  char b[21];
  memcpy(b, o + off, 20);
  b[20] = 0;
  return !strcmp(b, nm) && !memcmp(o, MDJ_PL_MAGIC, 10);
}

/* ---- a simulated network: endpoints (ours, mdj_pl_t) and their queued datagrams delivered to everyone else ---- */
typedef struct {
  mdj_pl_t pl;
  uint32_t ip;
  uint8_t mac[6];
} node_t;

typedef struct {
  uint32_t from, to;
  uint16_t port;
  uint16_t len;
  uint8_t d[MDJ_PL_STATUS_LEN];
  int64_t t;
} wire_t;

static wire_t wlog[4096];
static int nwlog;

static void deliver(node_t *nodes, int nn, int64_t now) {
  for (int i = 0; i < nn; i++) {
    mdj_pl_t *pl = &nodes[i].pl;
    int k = pl->nout;
    mdj_pl_out_t q[MDJ_PL_OUTQ];
    memcpy(q, pl->out, sizeof q);
    mdj_pl_take(pl);
    for (int j = 0; j < k; j++) {
      if (nwlog < 4096) {
        wire_t *w = &wlog[nwlog++];
        w->from = nodes[i].ip;
        w->to = q[j].ip;
        w->port = q[j].port;
        w->len = q[j].len;
        memcpy(w->d, q[j].d, q[j].len);
        w->t = now;
      }
      for (int r = 0; r < nn; r++) {
        if (r == i)
          continue;
        if (q[j].ip != 0xffffffffu && q[j].ip != nodes[r].ip)
          continue;
        mdj_pl_msg_t m;
        if (mdj_pl_parse(q[j].d, q[j].len, q[j].port, nodes[i].ip, &m) == 0 && q[j].port == MDJ_PL_PORT_ANN)
          mdj_pl_rx_ann(&nodes[r].pl, &m, now);
      }
    }
  }
}

/* a foreign device's datagram into one of ours */
static void inject(mdj_pl_t *pl, const uint8_t *d, int len, uint32_t from, int64_t now) {
  mdj_pl_msg_t m;
  if (mdj_pl_parse(d, len, MDJ_PL_PORT_ANN, from, &m) == 0)
    mdj_pl_rx_ann(pl, &m, now);
}

static void run(node_t *nodes, int nn, int64_t *now, int64_t until, void (*each)(int64_t, void *), void *u) {
  while (*now < until) {
    *now += 10000;
    for (int i = 0; i < nn; i++)
      mdj_pl_tick(&nodes[i].pl, *now);
    if (each)
      each(*now, u);
    deliver(nodes, nn, *now);
  }
}

static int count(uint32_t from, uint16_t port, int kind, int64_t t0, int64_t t1) {
  int c = 0;
  for (int i = 0; i < nwlog; i++)
    if (wlog[i].from == from && wlog[i].port == port && wlog[i].d[0x0a] == kind && wlog[i].t >= t0 && wlog[i].t < t1)
      c++;
  return c;
}

static const wire_t *first_of(uint32_t from, int kind, uint32_t to) {
  for (int i = 0; i < nwlog; i++)
    if (wlog[i].from == from && wlog[i].d[0x0a] == kind && wlog[i].port == MDJ_PL_PORT_ANN && (!to || wlog[i].to == to))
      return &wlog[i];
  return 0;
}

/* a foreign device keeping a number alive (keep-alives every 2 s from t0 until t1) */
typedef struct {
  uint32_t ip;
  uint8_t num;
  int64_t until;
  int64_t next;
  const char *name;
  uint8_t type;
} fdev_t;

static fdev_t fdevs[16];
static int nfdev;
static node_t *fnodes;
static int fnn;

static void fdev_each(int64_t now, void *u) {
  (void)u;
  for (int i = 0; i < nfdev; i++) {
    fdev_t *f = &fdevs[i];
    if (now >= f->until || now < f->next)
      continue;
    f->next = now + 2000000;
    uint8_t d[64];
    uint8_t mac[6] = {2, 0, 0, 0, 0, (uint8_t)f->num};
    int n = mdj_pl_enc_keepalive(d, f->name, f->num, 0, mac, f->ip, 2);
    if (f->type == 2)
      d[0x34] = 2;
    for (int r = 0; r < fnn; r++)
      inject(&fnodes[r].pl, d, n, f->ip, now);
  }
}

static void part_a(void) {
  uint8_t o[MDJ_PL_MAXPKT];
  mdj_pl_msg_t m;
  int n;
  printf("[1] presence packets (port 50000), field by field\n");
  n = mdj_pl_enc_hello(o, "MDJ-900");
  CHECK(n == 0x26 && o[0x0a] == 0x0a && o[0x0b] == 0 && name_at(o, 0x0c, "MDJ-900") && o[0x20] == 1 && o[0x21] == 4 &&
            be16_at(o, 0x22, 0x26) && o[0x24] == 1 && o[0x25] == 0x40,
        "announce: 0x26 bytes, structure 04, payload 01 40 (the CDJ-3000-compatible variant)");
  n = mdj_pl_enc_claim1(o, "MDJ-900", 2, MAC1);
  CHECK(n == 0x2c && o[0x0a] == 0 && o[0x21] == 3 && be16_at(o, 0x22, 0x2c) && o[0x24] == 2 && o[0x25] == 1 &&
            !memcmp(o + 0x26, MAC1, 6),
        "claim 1: N at 0x24, 01 (a player) at 0x25, the MAC at 0x26");
  n = mdj_pl_enc_claim2(o, "MDJ-900", 0xa9feca54u, MAC1, 3, 1, 0);
  CHECK(n == 0x32 && o[0x0a] == 2 && o[0x0b] == 0 && be32_at(o, 0x24, 0xa9feca54u) && !memcmp(o + 0x28, MAC1, 6) &&
            o[0x2e] == 3 && o[0x2f] == 1 && o[0x30] == 1 && o[0x31] == 2,
        "claim 2: IP 0x24, MAC 0x28, D 0x2e, N 0x2f, 01, a = 02 (a specific number)");
  n = mdj_pl_enc_claim2(o, "MDJ-900", 0xa9feca54u, MAC1, 3, 1, 1);
  CHECK(o[0x31] == 1, "claim 2 auto-assigning: a = 01");
  n = mdj_pl_enc_claim3(o, "MDJ-900", 3, 2);
  CHECK(n == 0x26 && o[0x0a] == 4 && be16_at(o, 0x22, 0x26) && o[0x24] == 3 && o[0x25] == 2,
        "claim 3: D 0x24, N 0x25, 0x26 bytes");
  n = mdj_pl_enc_keepalive(o, "MDJ-900", 3, 1, MAC1, 0xa9feca54u, 2);
  CHECK(
      n == 0x36 && o[0x0a] == 6 && o[0x21] == 2 && o[0x24] == 3 && o[0x25] == 2 && !memcmp(o + 0x26, MAC1, 6) &&
          be32_at(o, 0x2c, 0xa9feca54u) && o[0x30] == 2 && o[0x34] == 1 && o[0x35] == 0x64,
      "keep-alive: D, 02 (first on the network), MAC 0x26, IP 0x2c, peers 0x30, 01 (a player) 0x34, 64 at 0x35 (the CDJ-3000-compatible value)");
  n = mdj_pl_enc_conflict(o, "MDJ-900", 3, 0xa9feca54u);
  CHECK(n == 0x29 && o[0x0a] == 8 && o[0x24] == 3 && be32_at(o, 0x25, 0xa9feca54u),
        "conflict: D 0x24, the defender's IP 0x25, 0x29 bytes");
  n = mdj_pl_enc_assign_done(o, "MDJ-900", 3);
  CHECK(n == 0x26 && o[0x0a] == 5 && o[0x24] == 3 && o[0x25] == 1, "assignment finished: D 0x24, 01");
  n = mdj_pl_enc_assign_req(o, "MDJ-900", 0xa9feca54u, MAC1, 1, 1);
  CHECK(n == 0x32 && o[0x0a] == 2 && o[0x0b] == 1 && o[0x2e] == 0 && o[0x31] == 1,
        "device number request to a mixer: claim 2 with subtype 01 at 0x0b and D = 0");
  printf("[2] beat, handoff, sync control (port 50001)\n");
  mdj_pl_beat_t b = {3, 2, 454, 909, 1363, 1818, 2727, 3636, 0x00100000, 13201};
  n = mdj_pl_enc_beat(o, "MDJ-900", &b);
  /* for tools/mdj_prolink_peer.py --decode-beat (the gate) */
  printf("  beat wire: ");
  for (int i = 0; i < n; i++)
    printf("%02x", o[i]);
  printf("\n");
  CHECK(n == 0x60 && o[0x0a] == 0x28 && name_at(o, 0x0b, "MDJ-900") && o[0x1f] == 1 && o[0x20] == 0 && o[0x21] == 3 &&
            be16_at(o, 0x22, 0x3c) && be32_at(o, 0x24, 454) && be32_at(o, 0x28, 909) && be32_at(o, 0x2c, 1363) &&
            be32_at(o, 0x30, 1818) && be32_at(o, 0x34, 2727) && be32_at(o, 0x38, 3636),
        "beat: name at 0x0b, 01, subtype 00, D, len_r 0x3c, the six timings from 0x24");
  int ff = 1;
  for (int i = 0x3c; i < 0x54; i++)
    if (o[i] != 0xff)
      ff = 0;
  CHECK(ff && be32_at(o, 0x54, 0x100000) && be16_at(o, 0x5a, 13201) && o[0x5c] == 2 && o[0x5f] == 3,
        "beat: 0x18 x ff, pitch 0x54, BPM 0x5a, beat in bar 0x5c, D again at 0x5f");
  n = mdj_pl_enc_master_req(o, "MDJ-900", 2);
  CHECK(n == 0x28 && o[0x0a] == 0x26 && o[0x21] == 2 && be16_at(o, 0x22, 4) && o[0x27] == 2,
        "master takeover request: len_r 4, D at 0x27");
  n = mdj_pl_enc_master_resp(o, "MDJ-900", 3, 1);
  CHECK(n == 0x2c && o[0x0a] == 0x27 && be16_at(o, 0x22, 8) && o[0x27] == 3 && o[0x2b] == 1,
        "master takeover response: len_r 8, D 0x27, yield 0x2b");
  n = mdj_pl_enc_sync_ctl(o, "MDJ-900", 3, MDJ_PL_SYNC_ON);
  CHECK(n == 0x2c && o[0x0a] == 0x2a && o[0x27] == 3 && o[0x2b] == 0x10, "sync control: D 0x27, command 0x2b");
  printf("[3] status (port 50002): the CDJ-2000nexus layout with our state\n");
  mdj_pl_status_t s;
  memset(&s, 0, sizeof s);
  s.dev = 2;
  s.activity = 1;
  s.track_dev = 2;
  s.track_slot = 3;
  s.track_type = 1;
  s.rekordbox_id = 200;
  s.track_no = 1;
  s.play_state = 3;
  memcpy(s.firmware, "A.55", 4);
  s.sync_n = 7;
  s.flags = MDJ_PL_F_PLAY | MDJ_PL_F_MASTER;
  s.p2 = MDJ_PL_P2_MOVING;
  s.p3 = 9;
  s.pitch1 = s.pitch2 = s.pitch3 = s.pitch4 = 0x000f8312;
  s.mv = 0x8000;
  s.bpm100 = 13201;
  s.mm = 1;
  s.mh = 0xff;
  s.beat = 33;
  s.cue = 0x1ff;
  s.beat_in_bar = 1;
  s.packet = 99;
  s.usb_in = 1;
  n = mdj_pl_enc_status(o, "MDJ-900", &s);
  /* for tools/mdj_prolink_peer.py --decode-status (the gate) */
  printf("  status wire: ");
  for (int i = 0; i < n; i++)
    printf("%02x", o[i]);
  printf("\n");
  CHECK(n == 0x11c && o[0x0a] == 0x0a && o[0x1f] == 1 && o[0x20] == 4 && o[0x21] == 2 && be16_at(o, 0x22, 0xf8) &&
            o[0x24] == 2 && o[0x27] == 1 && o[0x28] == 2 && o[0x29] == 3 && o[0x2a] == 1 && be32_at(o, 0x2c, 200) &&
            be32_at(o, 0x30, 1),
        "status header and track: subtype 04, len_r 0xf8, A, Dr, Sr, Tr, rekordbox id, track number");
  CHECK(o[0x7b] == 3 && !memcmp(o + 0x7c, "A.55", 4) && be32_at(o, 0x84, 7) && o[0x89] == (0x84 | 0x60) &&
            o[0x8a] == 0xff && o[0x8b] == 0xfa && be32_at(o, 0x8c, 0xf8312) && be16_at(o, 0x90, 0x8000) &&
            be16_at(o, 0x92, 13201),
        "P1 0x7b, firmware 0x7c, Sync_n 0x84, F 0x89 (0x80|0x04 always set), P2, Pitch1 0x8c, Mv 0x90, BPM 0x92");
  CHECK(
      be32_at(o, 0x98, 0xf8312) && o[0x9d] == 9 && o[0x9e] == 1 && o[0x9f] == 0xff && be32_at(o, 0xa0, 33) &&
          be16_at(o, 0xa4, 0x1ff) && o[0xa6] == 1 && be32_at(o, 0xc0, 0xf8312) && be32_at(o, 0xc4, 0xf8312) &&
          be32_at(o, 0xc8, 99) && o[0xcc] == 0x0f && be32_at(o, 0xd0, 0x12345678),
      "Pitch2 0x98, P3, Mm 0x9e, Mh 0x9f, Beat 0xa0, Cue 0xa4, Bb 0xa6, Pitch3/4, packet counter 0xc8, nx 0x0f, settings block");
  printf("[4] decode(encode) for every kind\n");
  {
    int ok = 1;
    n = mdj_pl_enc_keepalive(o, "MDJ-900", 3, 0, MAC2, 0xa9fe67acu, 4);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_ANN, 0xa9fe67acu, &m) == 0 && m.kind == 6 && m.dev == 3 && !m.first &&
          !memcmp(m.mac, MAC2, 6) && m.ip == 0xa9fe67acu && m.peers == 4 && m.devtype == 1 &&
          !strcmp(m.name, "MDJ-900");
    n = mdj_pl_enc_claim2(o, "X", 0x0a000001u, MAC2, 4, 3, 1);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_ANN, 1, &m) == 0 && m.kind == 2 && m.dev == 4 && m.n == 3 && m.auto_assign &&
          m.ip == 0x0a000001u;
    n = mdj_pl_enc_claim3(o, "X", 4, 2);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_ANN, 1, &m) == 0 && m.kind == 4 && m.dev == 4 && m.n == 2;
    n = mdj_pl_enc_conflict(o, "X", 4, 0x0a000002u);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_ANN, 1, &m) == 0 && m.kind == 8 && m.dev == 4 && m.ip == 0x0a000002u;
    /* (field by field: memcmp read the struct's padding, which an -O2 build leaves unset — second review) */
    n = mdj_pl_enc_beat(o, "X", &b);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_BEAT, 1, &m) == 0 && m.kind == 0x28 && beat_eq(&m.beat, &b);
    n = mdj_pl_enc_master_resp(o, "X", 3, 1);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_BEAT, 1, &m) == 0 && m.kind == 0x27 && m.dev == 3 && m.yield;
    n = mdj_pl_enc_sync_ctl(o, "X", 0x21, MDJ_PL_SYNC_MASTER);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_BEAT, 1, &m) == 0 && m.kind == 0x2a && m.dev == 0x21 && m.cmd == 1;
    uint8_t on[4] = {0, 1, 1, 0};
    n = mdj_pl_enc_onair(o, "DJM", 0x21, on);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_BEAT, 1, &m) == 0 && m.kind == 3 && m.nch == 4 && !m.on[0] && m.on[1] &&
          m.on[2] && !m.on[3];
    n = mdj_pl_enc_status(o, "X", &s);
    ok &= mdj_pl_parse(o, n, MDJ_PL_PORT_STATUS, 1, &m) == 0 && m.st.dev == 2 && m.st.rekordbox_id == 200 &&
          m.st.play_state == 3 && mdj_pl_beats(&m.st) && mdj_pl_plays(&m.st) && mdj_pl_master(&m.st) &&
          !mdj_pl_synced(&m.st) && m.st.sync_n == 7 && m.st.bpm100 == 13201 && m.st.mh == 0xff && m.st.mm == 1 &&
          m.st.beat == 33 && m.st.beat_in_bar == 1 && m.st.pitch1 == 0xf8312 && !m.st.is_mixer && m.st.key == -1;
    CHECK(ok,
          "keep-alive, claims, conflict, beat, handoff response, sync control, on air and status: every field back");
  }
  CHECK(mdj_pl_eff_bpm100(13201, 0x000f8312) == 12798 && mdj_pl_eff_bpm100(12000, 0x100000) == 12000 &&
            mdj_pl_eff_bpm100(0xffff, 0x100000) == 0,
        "effective tempo: 132.01 BPM at -3.06 %% = %.2f BPM; no BPM (ffff) = 0",
        mdj_pl_eff_bpm100(13201, 0x000f8312) / 100.0);
  CHECK(mdj_pl_pitch_from_q16(65536) == 0x100000 && mdj_pl_pitch_to_q16(0x100000) == 65536 &&
            mdj_pl_pitch_from_q16(0x20000) == 0x200000 && mdj_pl_pitch_from_q16(-5) == 0,
        "pitch: Q16 x16 = the wire's 0x100000 for x1.0, clamped to 0 .. +100 %%");
  CHECK(mdj_pl_key_index(0, 0) == 14 && mdj_pl_key_index(0, 1) == 15 && mdj_pl_key_index(8, 0) == 6 &&
            mdj_pl_key_index(9, 1) == 21 && mdj_pl_key_index(12, 0) == -1,
        "CDJ-3000 key bytes: 00 00 = Am (8A), 00 01 = C (8B), 08 00 = Fm (4A), 09 01 = A (11B)");
  printf("[5] the parser: every truncation of every packet, and random bytes\n");
  {
    int bad = 0, total = 0;
    uint8_t buf[MDJ_PL_MAXPKT];
    int kinds[][2] = {{MDJ_PL_PORT_ANN, 0},      {MDJ_PL_PORT_ANN, 2},     {MDJ_PL_PORT_ANN, 4},
                      {MDJ_PL_PORT_ANN, 6},      {MDJ_PL_PORT_ANN, 8},     {MDJ_PL_PORT_ANN, 5},
                      {MDJ_PL_PORT_ANN, 0x0a},   {MDJ_PL_PORT_BEAT, 0x28}, {MDJ_PL_PORT_BEAT, 0x27},
                      {MDJ_PL_PORT_STATUS, 0x0a}};
    for (unsigned k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
      int len = 0;
      int port = kinds[k][0], kd = kinds[k][1];
      if (port == MDJ_PL_PORT_ANN) {
        if (kd == 0)
          len = mdj_pl_enc_claim1(buf, "T", 1, MAC1);
        else if (kd == 2)
          len = mdj_pl_enc_claim2(buf, "T", 1, MAC1, 1, 1, 1);
        else if (kd == 4)
          len = mdj_pl_enc_claim3(buf, "T", 1, 1);
        else if (kd == 6)
          len = mdj_pl_enc_keepalive(buf, "T", 1, 1, MAC1, 1, 1);
        else if (kd == 8)
          len = mdj_pl_enc_conflict(buf, "T", 1, 1);
        else if (kd == 5)
          len = mdj_pl_enc_assign_done(buf, "T", 1);
        else
          len = mdj_pl_enc_hello(buf, "T");
      } else if (port == MDJ_PL_PORT_BEAT)
        len = kd == 0x28 ? mdj_pl_enc_beat(buf, "T", &b) : mdj_pl_enc_master_resp(buf, "T", 1, 1);
      else
        len = mdj_pl_enc_status(buf, "T", &s);
      /* (ASan: an exact-size copy, so a read past it is caught) */
      for (int cut = 0; cut <= len; cut++) {
        uint8_t *c = (uint8_t *)malloc(cut ? cut : 1);
        memcpy(c, buf, cut);
        int r = mdj_pl_parse(c, cut, port, 1, &m);
        total++;
        if (cut == len && r != 0)
          bad++;
        free(c);
      }
    }
    srand(55);
    for (int i = 0; i < 20000; i++) {
      int len = rand() % MDJ_PL_MAXPKT;
      uint8_t *c = (uint8_t *)malloc(len ? len : 1);
      for (int j = 0; j < len; j++)
        c[j] = (uint8_t)rand();
      if (len >= 11) {
        memcpy(c, MDJ_PL_MAGIC, 10);
      }
      mdj_pl_parse(c, len, 50000 + i % 3, 1, &m);
      free(c);
      total++;
    }
    CHECK(
        !bad,
        "%d parses (every length 0..full of every kind, 20000 random datagrams with the magic): no read past a datagram (ASan), every full packet decodes",
        total);
  }
}

static void part_claims(void) {
  printf(
      "[6] the claim, alone on the network: announce x3, claim 1 x3, claim 2 x3, claim 3 x3 at 300 ms, then a keep-alive every 2 s\n");
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0101u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 10000000, 0, 0);
    int h = count(N[0].ip, MDJ_PL_PORT_ANN, 0x0a, 0, 1000000), c1 = count(N[0].ip, MDJ_PL_PORT_ANN, 0, 0, 2000000),
        c2 = count(N[0].ip, MDJ_PL_PORT_ANN, 2, 0, 3000000), c3 = count(N[0].ip, MDJ_PL_PORT_ANN, 4, 0, 4000000),
        ka = count(N[0].ip, MDJ_PL_PORT_ANN, 6, 0, 10000000);
    const wire_t *w2 = first_of(N[0].ip, 2, 0);
    const wire_t *k = first_of(N[0].ip, 6, 0);
    const wire_t *h0 = first_of(N[0].ip, 0x0a, 0);
    const wire_t *c30 = first_of(N[0].ip, 4, 0);
    CHECK(h == 3 && c1 == 3 && c2 == 3 && c3 == 3 && N[0].pl.num == 1 && N[0].pl.state == MDJ_PL_ST_DONE,
          "3 + 3 + 3 + 3 packets, player 1 (state: %s)", mdj_pl_state_name(N[0].pl.state));
    CHECK(
        w2 && w2->d[0x2e] == 1 && w2->d[0x31] == 1 && k && k->d[0x25] == 2 && k->d[0x30] == 1 && h0 && c30 &&
            c30->t - h0->t == 2700000,
        "claim 2 auto-assigning (a = 01); keep-alive: first on the network (02), 1 peer (us); the first claim 3 2.7 s after the first announce (each stage 300 ms after the last)");
    CHECK(ka == 4, "keep-alives: %d in the 6.4 s after the claim (every 2 s)", ka);
  }
  printf(
      "[7] the setting asks for 3; players 1 and 2 already there: they keep theirs, we get 3 (a = 02), keep-alive says 01 (not first) and 3 peers\n");
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0109u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 3);
    nwlog = 0;
    int64_t now = 0;
    nfdev = 2;
    fdevs[0] = (fdev_t){0xa9fe0201u, 1, 1 << 30, 0, "CDJ-2000nexus", 1};
    fdevs[1] = (fdev_t){0xa9fe0202u, 2, 1 << 30, 0, "CDJ-2000nexus", 1};
    fnodes = N;
    fnn = 1;
    run(N, 1, &now, 500000, fdev_each, 0);
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 9000000, fdev_each, 0);
    const wire_t *w2 = first_of(N[0].ip, 2, 0);
    const wire_t *k = first_of(N[0].ip, 6, 0);
    CHECK(N[0].pl.num == 3 && w2 && w2->d[0x31] == 2 && k && k->d[0x25] == 1 && k->d[0x30] == 3,
          "player 3 (specific: a = 02), keep-alive 01, peers %d", k ? k->d[0x30] : 0);
    mdj_pl_init(&N[0].pl, "MDJ-900", 2);
    nwlog = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, now + 9000000, fdev_each, 0);
    CHECK(N[0].pl.num == 3, "the setting asks for 2, which player 2 holds: the lowest free one instead (%d)",
          N[0].pl.num);
    nfdev = 0;
  }
  printf(
      "[8] conflicts: claiming 1, a player defends it -> 2; settled on 1, a newcomer claims 1 -> it gets our conflict\n");
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0105u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 2000000, 0, 0);
    uint8_t d[64];
    int n = mdj_pl_enc_conflict(d, "CDJ-2000nexus", 1, 0xa9fe0201u);
    inject(&N[0].pl, d, n, 0xa9fe0201u, now);
    run(N, 1, &now, now + 5000000, 0, 0);
    CHECK(N[0].pl.num == 2 && N[0].pl.conflicts_rx == 1, "after the conflict for 1 during claim 2: player %d",
          N[0].pl.num);
    nwlog = 0;
    n = mdj_pl_enc_claim2(d, "CDJ-2000nexus", 0xa9fe0207u, MAC2, 2, 1, 0);
    inject(&N[0].pl, d, n, 0xa9fe0207u, now);
    run(N, 1, &now, now + 100000, 0, 0);
    const wire_t *c = first_of(N[0].ip, 8, 0xa9fe0207u);
    CHECK(c && c->d[0x24] == 2 && mdj_be32(c->d + 0x25) == N[0].ip && N[0].pl.num == 2,
          "a claim 2 for our 2 from 169.254.2.7: a conflict sent straight to it (D 2, our IP), we stay 2");
    nwlog = 0;
    n = mdj_pl_enc_claim3(d, "CDJ-2000nexus", 3, 1);
    inject(&N[0].pl, d, n, 0xa9fe0208u, now);
    run(N, 1, &now, now + 100000, 0, 0);
    c = first_of(N[0].ip, 5, 0xa9fe0208u);
    CHECK(c && c->d[0x24] == 2,
          "a newcomer's final claim for 3: we answer 'assignment finished' (D = our 2), as a settled CDJ does");
  }
  /* review finding 6: a CDJ holding 1, its keep-alive heard only after our pick (1.8 s in), a higher IP, never
   * answering a claim */
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0a01u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    nfdev = 1;
    fdevs[0] = (fdev_t){0xa9fe0a63u, 1, 1 << 30, 1900000, "CDJ-2000nexus", 1};
    fnodes = N;
    fnn = 1;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 9000000, fdev_each, 0);
    const wire_t *w = first_of(N[0].ip, 2, 0);
    int c2for1 = 0;
    for (int i = 0; i < nwlog; i++)
      if (wlog[i].from == N[0].ip && wlog[i].d[0x0a] == 2 && wlog[i].d[0x2e] == 1)
        c2for1++;
    CHECK(
        w && w->d[0x2e] == 1 && c2for1 >= 1 && N[0].pl.num == 2 && N[0].pl.state == MDJ_PL_ST_DONE,
        "player 1's keep-alive at 1.9 s, after we picked 1: taken as a conflict, we settle on 2 (we got %d; the CDJ keeps 1)",
        N[0].pl.num);
    nfdev = 0;
  }
  /* settled on 1, a CDJ (higher IP) turns up keeping 1 alive and ignores our conflict: it keeps 1, we claim again */
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0a02u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 5000000, 0, 0);
    int was = N[0].pl.num;
    nfdev = 1;
    fdevs[0] = (fdev_t){0xa9fe0a64u, 1, 1 << 30, 5000000, "CDJ-2000nexus", 1};
    fnodes = N;
    fnn = 1;
    run(N, 1, &now, 6500000, fdev_each, 0);
    int still = N[0].pl.num;
    const wire_t *c = first_of(N[0].ip, 8, 0xa9fe0a64u);
    run(N, 1, &now, 14000000, fdev_each, 0);
    CHECK(
        was == 1 && still == 1 && c && c->d[0x24] == 1 && N[0].pl.num == 2 && N[0].pl.state == MDJ_PL_ST_DONE,
        "settled on 1, a CDJ with a higher IP keeps 1 alive: our conflict at its first keep-alive, at its second (2 s on) we yield and claim 2 (%d -> %d -> %d)",
        was, still, N[0].pl.num);
    nfdev = 0;
  }
  /* the same with the device table full (second review): 12 devices on numbers 0x11-0x1c fill it, then a 13th, a CDJ
   * with a higher IP, keeps our 1 alive and ignores our conflict — not kept in the table, still checked against our
   * number: our conflict, then we yield and claim 2 */
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0a03u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 5000000, 0, 0);
    int was = N[0].pl.num;
    nfdev = 13;
    for (int i = 0; i < 12; i++)
      fdevs[i] = (fdev_t){0xa9fe0c01u + (uint32_t)i, (uint8_t)(0x11 + i), 1 << 30, 5000000, "rekordbox", 1};
    fdevs[12] = (fdev_t){0xa9fe0a65u, 1, 1 << 30, 5500000, "CDJ-2000nexus", 1};
    fnodes = N;
    fnn = 1;
    run(N, 1, &now, 7000000, fdev_each, 0);
    int full = N[0].pl.ndev, still = N[0].pl.num;
    const wire_t *c = first_of(N[0].ip, 8, 0xa9fe0a65u);
    run(N, 1, &now, 15000000, fdev_each, 0);
    CHECK(
        was == 1 && full == MDJ_PL_DEVS && still == 1 && c && c->d[0x24] == 1 && N[0].pl.num == 2 &&
            N[0].pl.state == MDJ_PL_ST_DONE,
        "the table full (%d devices), a 13th keeps our 1 alive: our conflict at its first keep-alive, at its second we yield and claim 2 (%d -> %d -> %d)",
        full, was, still, N[0].pl.num);
    nfdev = 0;
  }
  /* two of ours that settled on the same number (they could not hear each other's claims): the higher IP yields at
   * once */
  {
    node_t N[2];
    memset(N, 0, sizeof N);
    for (int i = 0; i < 2; i++) {
      N[i].ip = 0xa9fe0b01u + (uint32_t)i;
      memcpy(N[i].mac, i ? MAC2 : MAC1, 6);
      mdj_pl_init(&N[i].pl, "MDJ-900", 0);
    }
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(&N[0], 1, &now, 4000000, 0, 0);
    int64_t t1 = now;
    mdj_pl_start(&N[1].pl, N[1].ip, N[1].mac, now);
    run(&N[1], 1, &now, t1 + 4000000, 0, 0);
    int a0 = N[0].pl.num, a1 = N[1].pl.num;
    run(N, 2, &now, now + 8000000, 0, 0);
    CHECK(a0 == 1 && a1 == 1 && N[0].pl.num == 1 && N[1].pl.num == 2 && N[1].pl.restarts >= 1 && !N[0].pl.restarts,
          "both settled on 1 apart; together: the lower IP keeps 1, the higher yields and takes 2 (%d, %d)",
          N[0].pl.num, N[1].pl.num);
  }
  printf("[9] a settled player cuts our final claims short; a mixer's channel port assigns our number\n");
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0106u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 2750000, 0, 0);
    CHECK(N[0].pl.state == MDJ_PL_ST_CLAIM3, "in claim 3 at 2.75 s");
    uint8_t d[64];
    int n = mdj_pl_enc_assign_done(d, "CDJ-2000nexus", 2);
    inject(&N[0].pl, d, n, 0xa9fe0202u, now);
    run(N, 1, &now, now + 3000000, 0, 0);
    CHECK(N[0].pl.state == MDJ_PL_ST_DONE && N[0].pl.num == 1 && count(N[0].ip, MDJ_PL_PORT_ANN, 4, 0, 1 << 30) == 1,
          "one final claim, then the 'finished' from player 2: settled on 1 at once");
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    int64_t t0 = now;
    run(N, 1, &now, now + 1100000, 0, 0);
    uint32_t mix = 0xa9fe0221u;
    n = mdj_pl_hdr_ann(d, MDJ_PL_MIX_INTENT, 0, "DJM-2000nexus", 2, 0x2f);
    mdj_put_be32(d + 0x24, mix);
    d[0x2e] = 1;
    inject(&N[0].pl, d, n, mix, now);
    run(N, 1, &now, now + 50000, 0, 0);
    const wire_t *rq = first_of(N[0].ip, 2, mix);
    CHECK(rq && rq->d[0x0b] == 1 && rq->d[0x2e] == 0 && N[0].pl.state == MDJ_PL_ST_MIXWAIT,
          "the mixer says it will assign: our request goes to it (subtype 01, D 0), we wait");
    n = mdj_pl_hdr_ann(d, MDJ_PL_MIX_ASSIGN, 1, "DJM-2000nexus", 2, 0x27);
    d[0x24] = 3;
    inject(&N[0].pl, d, n, mix, now);
    run(N, 1, &now, now + 50000, 0, 0);
    n = mdj_pl_enc_assign_done(d, "DJM-2000nexus", 0x21);
    inject(&N[0].pl, d, n, mix, now);
    run(N, 1, &now, now + 2500000, 0, 0);
    CHECK(N[0].pl.num == 3 && N[0].pl.state == MDJ_PL_ST_DONE && count(N[0].ip, MDJ_PL_PORT_ANN, 4, t0, 1 << 30) == 1 &&
              count(N[0].ip, MDJ_PL_PORT_ANN, 2, t0, 1 << 30) == 1,
          "channel 3 assigned: one final claim for 3 (no claim 2 series of our own), settled on 3");
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, now + 1100000, 0, 0);
    n = mdj_pl_hdr_ann(d, MDJ_PL_MIX_INTENT, 0, "XDJ-XZ", 2, 0x2f);
    mdj_put_be32(d + 0x24, mix);
    inject(&N[0].pl, d, n, mix, now);
    run(N, 1, &now, now + 6000000, 0, 0);
    CHECK(N[0].pl.num == 1 && N[0].pl.state == MDJ_PL_ST_DONE,
          "a mixer that announces an assignment and never sends it: after 2 s we claim as usual (player %d)",
          N[0].pl.num);
  }
  printf("[10] a full network: players 1-4 there -> no number, retried every 10 s; one leaves -> its number\n");
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = 0xa9fe0107u;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    nfdev = 4;
    for (int i = 0; i < 4; i++)
      fdevs[i] = (fdev_t){0xa9fe0301u + (uint32_t)i, (uint8_t)(i + 1), i == 2 ? 12000000 : 1 << 30, 0, "CDJ", 1};
    fnodes = N;
    fnn = 1;
    run(N, 1, &now, 500000, fdev_each, 0);
    mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
    run(N, 1, &now, 5000000, fdev_each, 0);
    CHECK(N[0].pl.state == MDJ_PL_ST_NOFREE && !N[0].pl.num && !count(N[0].ip, MDJ_PL_PORT_ANN, 6, 0, 1 << 30),
          "four players: no free number, no claim 2, no keep-alive (state: %s)", mdj_pl_state_name(N[0].pl.state));
    run(N, 1, &now, 30000000, fdev_each, 0);
    CHECK(N[0].pl.num == 3, "player 3 stops at 12 s, is forgotten 8 s later; the next retry claims 3 (player %d)",
          N[0].pl.num);
    nfdev = 0;
  }
  printf("[11] two of ours powered up together, both set to AUTO, then both set to 1: different numbers every time\n");
  {
    for (int want = 0; want < 2; want++) {
      node_t N[2];
      memset(N, 0, sizeof N);
      for (int i = 0; i < 2; i++) {
        N[i].ip = 0xa9fe0400u + (uint32_t)i + 1;
        memcpy(N[i].mac, i ? MAC2 : MAC1, 6);
        mdj_pl_init(&N[i].pl, "MDJ-900", want);
      }
      nwlog = 0;
      int64_t now = 0;
      mdj_pl_start(&N[0].pl, N[0].ip, N[0].mac, now);
      mdj_pl_start(&N[1].pl, N[1].ip, N[1].mac, now);
      run(N, 2, &now, 15000000, 0, 0);
      CHECK(N[0].pl.num && N[1].pl.num && N[0].pl.num != N[1].pl.num && N[0].pl.state == MDJ_PL_ST_DONE &&
                N[1].pl.state == MDJ_PL_ST_DONE,
            "%s: players %d and %d", want ? "both asked for 1" : "auto", N[0].pl.num, N[1].pl.num);
    }
  }
}

/* ---- our own packets (FINDINGS Addendum 60): the first unit had its DHCP address and zcip's link-local one; a
 * datagram of ours from the other address was another device holding our number. A = the DHCP address the node claims
 * on, B = the box's link-local one (lower than A, as 169.254 is below 192.168: the lower address keeps a number, so
 * ours was given up at once) ---- */
static void part_own(void) {
  const uint32_t A = 0xc0a80114u, B = 0xa9fe4d14u, C = 0xc0a80115u, D = 0xc0a8011eu;
  uint8_t d[64];
  int n;
  printf(
      "[13] our own packets from another of our addresses, or carrying our MAC: never a device, a claim or a conflict\n");
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = A;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    mdj_pl_start(&N[0].pl, A, MAC1, now);
    run(N, 1, &now, 5000000, 0, 0);
    int was = N[0].pl.num;
    /* (the box's addresses not given: our MAC alone) */
    for (int i = 0; i < 3; i++) {
      n = mdj_pl_enc_keepalive(d, "MDJ-900", 1, 0, MAC1, B, 1);
      inject(&N[0].pl, d, n, B, now);
      run(N, 1, &now, now + 1000000, 0, 0);
    }
    CHECK(
        was == 1 && N[0].pl.num == 1 && N[0].pl.state == MDJ_PL_ST_DONE && N[0].pl.ndev == 0 &&
            !N[0].pl.conflicts_sent && !N[0].pl.restarts,
        "our keep-alive from our other address (169.254.77.20, our MAC, our number 1) three times over 3 s: still player 1, no device in the table, no conflict sent, no restart (player %d, %d devices, %u conflicts, %u restarts)",
        N[0].pl.num, N[0].pl.ndev, N[0].pl.conflicts_sent, N[0].pl.restarts);
    n = mdj_pl_enc_keepalive(d, "CDJ-2000nexus", 2, 0, MAC2, C, 2);
    inject(&N[0].pl, d, n, C, now);
    CHECK(N[0].pl.ndev == 1 && N[0].pl.dev[0].num == 2 && N[0].pl.dev[0].ip == C,
          "another device's keep-alive is still one: player 2 at 192.168.1.21 in the table");
    n = mdj_pl_enc_keepalive(d, "CDJ-2000nexus", 1, 0, MAC2, D, 2);
    inject(&N[0].pl, d, n, D, now);
    run(N, 1, &now, now + 1000000, 0, 0);
    CHECK(
        N[0].pl.num == 1 && N[0].pl.conflicts_sent == 1 && N[0].pl.ndev == 2,
        "a device keeping our number alive (another MAC, another address) still gets our conflict (%u conflicts, %d devices)",
        N[0].pl.conflicts_sent, N[0].pl.ndev);
  }
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = A;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    /* (the box's addresses: mdj_port_check's list) */
    N[0].pl.own[0] = B;
    N[0].pl.nown = 1;
    mdj_pl_start(&N[0].pl, A, MAC1, now);
    run(N, 1, &now, 2750000, 0, 0);
    int st = N[0].pl.state, tn = N[0].pl.try_num;
    n = mdj_pl_enc_claim3(d, "MDJ-900", 1, 1);
    inject(&N[0].pl, d, n, B, now);
    run(N, 1, &now, 5000000, 0, 0);
    CHECK(
        st == MDJ_PL_ST_CLAIM3 && tn == 1 && N[0].pl.num == 1 && !N[0].pl.refused[1],
        "a final-stage claim of 1 from the box's other address while we claim 1 (no MAC in it: the address alone): ours, not a second claimant with the lower address — player %d",
        N[0].pl.num);
    n = mdj_pl_enc_conflict(d, "MDJ-900", 1, B);
    inject(&N[0].pl, d, n, B, now);
    run(N, 1, &now, now + 500000, 0, 0);
    CHECK(N[0].pl.num == 1 && N[0].pl.state == MDJ_PL_ST_DONE && !N[0].pl.conflicts_rx,
          "a conflict for our number from it: ours, the number kept (player %d, %u conflicts read)", N[0].pl.num,
          N[0].pl.conflicts_rx);
  }
  {
    node_t N[1];
    memset(N, 0, sizeof N);
    N[0].ip = B;
    memcpy(N[0].mac, MAC1, 6);
    mdj_pl_init(&N[0].pl, "MDJ-900", 0);
    nwlog = 0;
    int64_t now = 0;
    /* settled on the link-local address; then it is gone, and the DHCP one used */
    mdj_pl_start(&N[0].pl, B, MAC1, now);
    run(N, 1, &now, 5000000, 0, 0);
    mdj_pl_start(&N[0].pl, A, MAC1, now);
    run(N, 1, &now, now + 2750000, 0, 0);
    int st = N[0].pl.state;
    n = mdj_pl_enc_claim3(d, "MDJ-900", 1, 3);
    inject(&N[0].pl, d, n, B, now);
    run(N, 1, &now, now + 3000000, 0, 0);
    CHECK(
        st == MDJ_PL_ST_CLAIM3 && N[0].pl.old_ip == B && N[0].pl.num == 1,
        "our address changed (169.254.77.20 gone, 192.168.1.20 used): a claim of ours from the old one, read after the change, is ours — player %d again",
        N[0].pl.num);
    run(N, 1, &now, now + 6000000, 0, 0);
    uint32_t cs = N[0].pl.conflicts_sent;
    n = mdj_pl_enc_claim3(d, "CDJ-2000nexus", 1, 1);
    inject(&N[0].pl, d, n, B, now);
    CHECK(!N[0].pl.old_ip && N[0].pl.conflicts_sent == cs + 1,
          "8 s on the old address is forgotten: a device given it later, claiming our number, gets our conflict");
  }
}

/* ---- real captures ---- */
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

static int diff_masked(const uint8_t *a, const uint8_t *b, int n, const int (*mask)[2], int nm, int *first) {
  int d = 0;
  *first = -1;
  for (int i = 0; i < n; i++) {
    int skip = 0;
    for (int k = 0; k < nm; k++)
      if (i >= mask[k][0] && i <= mask[k][1])
        skip = 1;
    if (!skip && a[i] != b[i]) {
      d++;
      if (*first < 0)
        *first = i;
    }
  }
  return d;
}

static void part_b(const char *path) {
  FILE *f = fopen(path, "r");
  if (!f) {
    CHECK(0, "cannot read %s", path);
    return;
  }
  printf("[12] every DJ Link packet of the real captures (%s)\n", path);
  static char line[4096];
  int total = 0, parsed = 0, unknown = 0, badlen = 0;
  int bykind[3][256];
  memset(bykind, 0, sizeof bykind);
  uint32_t ka_ip[64];
  uint8_t ka_dev[64];
  int nka = 0;
  int ka_ipmismatch = 0, dev_mismatch = 0, bpm_odd = 0;
  int cmp[8] = {0}, cmpbad[8] = {0};
  int firstbad[8];
  for (int i = 0; i < 8; i++)
    firstbad[i] = -1;
  char badwhat[8][96];
  memset(badwhat, 0, sizeof badwhat);
  static const char *cn[8] = {"keep-alive",
                              "claim 1",
                              "claim 2",
                              "claim 3",
                              "assignment finished",
                              "beat",
                              "takeover request/response, sync control",
                              "status (0x11c)"};
  double tprev = -1;
  int files = 0;
  /* A and P2 in the real 0x11c statuses: the values our status sends */
  int st11c = 0, a_nonzero = 0, mov = 0, mov_p2 = 0, stp = 0, stp_p2 = 0;
  while (fgets(line, sizeof line, f)) {
    double t;
    char src[32], dst[32], hex[3000];
    int port;
    if (sscanf(line, "%lf %31s %31s %d %2999s", &t, src, dst, &port, hex) != 5)
      continue;
    /* a new capture (its clock starts at 0): devices may hold other numbers there */
    if (t < tprev || tprev < 0) {
      nka = 0;
      files++;
    }
    tprev = t;
    uint8_t p[MDJ_PL_MAXPKT];
    int n = hexin(hex, p, sizeof p);
    if (n < 0x24)
      continue;
    total++;
    uint32_t sip = ipof(src);
    mdj_pl_msg_t m;
    /* (50003/50004: touch audio and media, not ours) */
    if (port > MDJ_PL_PORT_STATUS) {
      continue;
    }
    int r = mdj_pl_parse(p, n, port, sip, &m);
    int kidx = port - MDJ_PL_PORT_ANN;
    int known = (port == MDJ_PL_PORT_ANN) ||
                (port == MDJ_PL_PORT_BEAT && (p[10] == 0x02 || p[10] == 0x03 || p[10] == 0x0b || p[10] == 0x26 ||
                                              p[10] == 0x27 || p[10] == 0x28 || p[10] == 0x2a)) ||
                (port == MDJ_PL_PORT_STATUS && (p[10] == 0x0a || p[10] == 0x29));
    if (r != 0) {
      if (known) {
        badlen++;
        if (badlen < 4)
          printf("        (did not decode: port %d kind %02x, %d bytes)\n", port, p[10], n);
      } else
        unknown++;
      continue;
    }
    parsed++;
    bykind[kidx][p[10]]++;
    uint8_t o[MDJ_PL_MAXPKT];
    int on = 0, ci = -1;
    static const int mann[][2] = {{0x21, 0x21}}, mka[][2] = {{0x21, 0x21}, {0x35, 0x35}};
    if (port == MDJ_PL_PORT_ANN && m.kind == MDJ_PL_KEEPALIVE) {
      if (m.ip != sip)
        ka_ipmismatch++;
      int k;
      for (k = 0; k < nka; k++)
        if (ka_ip[k] == sip)
          break;
      if (k == nka && nka < 64) {
        ka_ip[nka] = sip;
        ka_dev[nka] = m.dev;
        nka++;
      }
      on = mdj_pl_enc_keepalive(o, m.name, m.dev, m.first, m.mac, m.ip, m.peers);
      o[0x34] = m.devtype;
      ci = 0;
      int fb;
      if (on == n && !diff_masked(o, p, n, mka, 2, &fb))
        cmp[ci]++;
      else {
        cmpbad[ci]++;
        firstbad[ci] = fb;
        snprintf(badwhat[ci], 96, "%s %d bytes", src, n);
      }
      continue;
    }
    if (port == MDJ_PL_PORT_ANN &&
        (m.kind == MDJ_PL_CLAIM1 || m.kind == MDJ_PL_CLAIM2 || m.kind == MDJ_PL_CLAIM3 || m.kind == MDJ_PL_MIX_DONE) &&
        m.sub == 0) {
      if (m.kind == MDJ_PL_CLAIM1) {
        on = mdj_pl_enc_claim1(o, m.name, m.n, m.mac);
        o[0x25] = m.devtype;
        ci = 1;
      } else if (m.kind == MDJ_PL_CLAIM2) {
        on = mdj_pl_enc_claim2(o, m.name, m.ip, m.mac, m.dev, m.n, m.auto_assign);
        ci = 2;
        if (n >= 0x32 && p[0x31] != 1 && p[0x31] != 2)
          o[0x31] = p[0x31];
        if (n >= 0x31)
          o[0x30] = p[0x30];
      } else if (m.kind == MDJ_PL_CLAIM3) {
        on = mdj_pl_enc_claim3(o, m.name, m.dev, m.n);
        ci = 3;
      } else {
        on = mdj_pl_enc_assign_done(o, m.name, m.dev);
        o[0x21] = p[0x21];
        ci = 4;
      }
      int fb;
      if (on == n && !diff_masked(o, p, n, mann, 1, &fb))
        cmp[ci]++;
      else {
        cmpbad[ci]++;
        firstbad[ci] = fb;
        snprintf(badwhat[ci], 96, "%s %d bytes", src, n);
      }
      continue;
    }
    if (port == MDJ_PL_PORT_BEAT && m.kind == MDJ_PL_BEAT) {
      on = mdj_pl_enc_beat(o, m.name, &m.beat);
      ci = 5;
      int fb;
      if (on == n && !diff_masked(o, p, n, 0, 0, &fb))
        cmp[ci]++;
      else {
        cmpbad[ci]++;
        firstbad[ci] = fb;
        snprintf(badwhat[ci], 96, "%s %d bytes", src, n);
      }
      for (int k = 0; k < nka; k++)
        if (ka_ip[k] == sip && ka_dev[k] != m.beat.dev)
          dev_mismatch++;
      continue;
    }
    if (port == MDJ_PL_PORT_BEAT && (m.kind == MDJ_PL_MREQ || m.kind == MDJ_PL_MRESP || m.kind == MDJ_PL_SYNCCTL)) {
      on = m.kind == MDJ_PL_MREQ    ? mdj_pl_enc_master_req(o, m.name, p[0x21])
           : m.kind == MDJ_PL_MRESP ? mdj_pl_enc_master_resp(o, m.name, p[0x21], m.yield)
                                    : mdj_pl_enc_sync_ctl(o, m.name, p[0x21], m.cmd);
      ci = 6;
      int fb;
      if (on == n && !diff_masked(o, p, n, 0, 0, &fb))
        cmp[ci]++;
      else {
        cmpbad[ci]++;
        firstbad[ci] = fb;
        snprintf(badwhat[ci], 96, "%s kind %02x %d bytes", src, m.kind, n);
      }
      continue;
    }
    if (port == MDJ_PL_PORT_STATUS && m.kind == MDJ_PL_CDJSTAT) {
      const mdj_pl_status_t *s = &m.st;
      for (int k = 0; k < nka; k++)
        if (ka_ip[k] == sip && ka_dev[k] != s->dev)
          dev_mismatch++;
      if (s->bpm100 != 0xffff && s->bpm100 && (s->bpm100 < 2000 || s->bpm100 > 30000 || s->pitch1 > 0x200000))
        bpm_odd++;
      if (n == MDJ_PL_STATUS_LEN && p[0x20] == 4) {
        st11c++;
        if (p[0x27])
          a_nonzero++;
        if (p[0x89] & MDJ_PL_F_PLAY) {
          mov++;
          if (p[0x8b] == MDJ_PL_P2_MOVING)
            mov_p2++;
        } else if (p[0x7b] == 5 || p[0x7b] == 6) {
          stp++;
          if (p[0x8b] == MDJ_PL_P2_STOPPED)
            stp_p2++;
        }
        mdj_pl_status_t e = *s;
        e.usb_in = p[0x6f] == 0;
        on = mdj_pl_enc_status(o, m.name, &e);
        ci = 7;
        /* the bytes we do not reproduce: the browse context the track was loaded from (0x34-0x67: sort, menu,
         * categories, list length, the one-packet update triggers), the media slots and their activity blink
         * (0x68-0x77, which also depend on what the OTHER players hold), the cue-update trigger 0x88, 0x8a (ff, but 33
         * from some models), a block of rarely set bytes (0xa7-0xbf), the display-settings blocks (at 0xd0 on a nexus,
         * 0xf0 on others, none on some), P4 (0x113, undecoded) and the bar-position words a paused master sends. Every
         * byte that carries a player's state is compared. */
        static const int mst[][2] = {{0x25, 0x26}, {0x34, 0x67}, {0x68, 0x77},  {0x88, 0x88},   {0x8a, 0x8a},
                                     {0x9c, 0x9c}, {0xa7, 0xbf}, {0xd0, 0x10f}, {0x113, 0x113}, {0x116, 0x11b}};
        int fb;
        if (on == n && !diff_masked(o, p, n, mst, 10, &fb))
          cmp[ci]++;
        else {
          cmpbad[ci]++;
          if (firstbad[ci] < 0) {
            firstbad[ci] = fb;
            snprintf(badwhat[ci], 96, "%s %d bytes, byte %03x: ours %02x, real %02x", src, n, fb, fb >= 0 ? o[fb] : 0,
                     fb >= 0 ? p[fb] : 0);
          }
        }
      }
      continue;
    }
  }
  fclose(f);
  printf("        %d datagrams on 50000-50002: %d decoded; ann:", total, parsed);
  for (int k = 0; k < 256; k++)
    if (bykind[0][k])
      printf(" %02x x%d", k, bykind[0][k]);
  printf("; beat port:");
  for (int k = 0; k < 256; k++)
    if (bykind[1][k])
      printf(" %02x x%d", k, bykind[1][k]);
  printf("; status port:");
  for (int k = 0; k < 256; k++)
    if (bykind[2][k])
      printf(" %02x x%d", k, bykind[2][k]);
  printf("\n");
  CHECK(total > 1000 && !badlen, "every packet of a known kind decodes (%d decoded, %d of other kinds, %d refused)",
        parsed, unknown, badlen);
  CHECK(
      files >= 10 && !ka_ipmismatch && !dev_mismatch && !bpm_odd,
      "%d captures: every keep-alive's IP is its sender's, every beat and status says the number its sender keeps alive, every tempo is a tempo (%d/%d/%d)",
      files, ka_ipmismatch, dev_mismatch, bpm_odd);
  for (int i = 0; i < 8; i++)
    CHECK(cmp[i] > 0 && !cmpbad[i], "%s: our encoder gives the real packet back for all %d%s%s", cn[i], cmp[i],
          cmpbad[i] ? " — not for " : "", cmpbad[i] ? badwhat[i] : "");
  CHECK(
      st11c > 1000 && !a_nonzero && mov > 100 && mov_p2 == mov && stp > 100 && stp_p2 * 10 >= stp * 9,
      "the values our status sends are the real 0x11c ones: A is 0 in all %d (we sent 1 while playing until the review), P2 0x%02x in all %d with the play flag, "
      "0x%02x in %d of %d paused or at the cue (0x7a/0x7e are the 0xd4 status's)",
      st11c, MDJ_PL_P2_MOVING, mov, MDJ_PL_P2_STOPPED, stp_p2, stp);
}

int main(int argc, char **argv) {
  part_a();
  part_claims();
  if (argc > 1)
    part_b(argv[1]);
  part_own();
  return verdict();
}
