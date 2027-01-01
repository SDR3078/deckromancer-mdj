/* mdj_prolink.h — Pro DJ Link, the network protocol of Pioneer DJ / AlphaTheta players, mixers and rekordbox: the
 * packets, the devices on the network, and the player-number claim.
 *
 * There are no sockets here (those are mdj_plnet.h's, and app_prolink.h uses both), so all of it runs in the host tests
 * and under qemu-arm on the unit's own code.
 *
 * Source: Deep Symmetry's public analysis of the protocol (James Elliott and contributors,
 * djl-analysis.deepsymmetry.org, from the dysentery project), checked byte for byte against the real CDJ-2000nexus /
 * DJM-2000nexus captures that project publishes (tests/prolink_test.c replays them). Values are big-endian on the wire.
 * Three UDP ports:
 *   50000  presence: the announcement, the three-stage claim of a player number (1..4), keep-alives every ~2 s,
 *          conflicts
 *   50001  beats (broadcast on each beat while playing), the tempo-master handoff, sync control, channels on air, fader
 *          start
 *   50002  status: every device unicasts its state to every other one ~5 times a second and on each change
 * Two header layouts. Port 50000 packets ("announce"): magic(10) kind subtype name(20) 01 structure len_p(2) — len_p is
 * the whole packet's length; payload from 0x24. Ports 50001/50002 ("status"): magic(10) kind name(20) 01 subtype D
 * len_r(2) — len_r is what follows it; payload from 0x24. Device numbers: 1..4 players (5, 6 on CDJ-3000s), 0x21 a DJM,
 * 0x11+ rekordbox.
 *
 * We announce ourselves as a player. The "structure" bytes are those of the CDJ-3000-compatible variants: older players
 * accept them, and they keep a CDJ-3000 on player 5 or 6 from dropping off the network. We claim a number (the
 * player-number setting, or the lowest free one), defend it, and send a status in the CDJ-2000nexus's format (0x11c
 * bytes) and beat packets. What the sync makes of what comes in is mdj_sync.h's. Nothing a packet says reaches anything
 * persistent.
 *
 * The main loop's alone. FINDINGS Addendum 55 */
#ifndef MDJ_PROLINK_H
#define MDJ_PROLINK_H
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "../common/mdj_parts.h" /* a number in bytes */

#define MDJ_PL_PORT_ANN    50000
#define MDJ_PL_PORT_BEAT   50001
#define MDJ_PL_PORT_STATUS 50002

/* kinds (byte 0x0a), by port */
/* 50000 */
enum {
  MDJ_PL_CLAIM1 = 0x00,
  MDJ_PL_MIX_INTENT = 0x01,
  MDJ_PL_CLAIM2 = 0x02,
  MDJ_PL_MIX_ASSIGN = 0x03,
  MDJ_PL_CLAIM3 = 0x04,
  MDJ_PL_MIX_DONE = 0x05,
  MDJ_PL_KEEPALIVE = 0x06,
  MDJ_PL_CONFLICT = 0x08,
  MDJ_PL_HELLO = 0x0a
};

/* 50001 */
enum {
  MDJ_PL_FADER = 0x02,
  MDJ_PL_ONAIR = 0x03,
  MDJ_PL_ABSPOS = 0x0b,
  MDJ_PL_MREQ = 0x26,
  MDJ_PL_MRESP = 0x27,
  MDJ_PL_BEAT = 0x28,
  MDJ_PL_SYNCCTL = 0x2a
};

enum { MDJ_PL_CDJSTAT = 0x0a, MDJ_PL_MIXSTAT = 0x29 }; /* 50002 */

#define MDJ_PL_SYNC_ON     0x10 /* sync control commands (0x2a) */
#define MDJ_PL_SYNC_OFF    0x20
#define MDJ_PL_SYNC_MASTER 0x01
#define MDJ_PL_STATUS_LEN  0x11c /* what we send: the CDJ-2000nexus / NXS2 status length */
/* P2 (0x8b) and A (0x27) in that 0x11c status, as the CDJ-2000nexus captures have them (prolink_test [12] counts them):
 * P2 0xfa while the deck moves and 0xfe when it is stopped, A always 0. (0x7a/0x7e and an A of 1 belong to the 0xd4
 * status of older firmware) */
#define MDJ_PL_P2_MOVING   0xfa
#define MDJ_PL_P2_STOPPED  0xfe
#define MDJ_PL_MAXPKT      0x200 /* the longest packet we read (CDJ-3000 status) */
static const uint8_t MDJ_PL_MAGIC[10] = {0x51, 0x73, 0x70, 0x74, 0x31, 0x57, 0x6d, 0x4a, 0x4f, 0x4c}; /* "Qspt1WmJOL" */

/* pitch on the wire: 0x100000 = +0 % (x1.0), 0 = -100 %, 0x200000 = +100 %; ours is Q16 (65536 = x1.0): exactly x16 */
static inline uint32_t mdj_pl_pitch_from_q16(int32_t q16) {
  if (q16 < 0)
    q16 = 0;
  if (q16 > 0x20000)
    q16 = 0x20000;
  return (uint32_t)q16 << 4;
}

static inline int32_t mdj_pl_pitch_to_q16(uint32_t raw) {
  if (raw > 0x200000)
    raw = 0x200000;
  return (int32_t)(raw >> 4);
}

/* the effective tempo x100 from a track BPM x100 and a wire pitch (0 when there is no BPM: 0xffff) */
static inline uint32_t mdj_pl_eff_bpm100(uint32_t bpm100, uint32_t pitch_raw) {
  if (!bpm100 || bpm100 == 0xffff)
    return 0;
  if (pitch_raw > 0x200000)
    pitch_raw = 0x200000;
  return (uint32_t)(((uint64_t)bpm100 * pitch_raw + 0x80000) >> 20);
}

/* ---- encoders: each writes a whole datagram into o (MDJ_PL_MAXPKT bytes) and returns its length ---- */
__attribute__((noinline, unused)) static int mdj_pl_hdr_ann(uint8_t *o, uint8_t kind, uint8_t subtype, const char *name,
                                                            uint8_t structure, int len) {
  memset(o, 0, (size_t)len);
  memcpy(o, MDJ_PL_MAGIC, 10);
  o[0x0a] = kind;
  o[0x0b] = subtype;
  size_t nl = name ? strlen(name) : 0;
  if (nl > 20)
    nl = 20;
  if (nl)
    memcpy(o + 0x0c, name, nl);
  o[0x20] = 1;
  o[0x21] = structure;
  mdj_put_be16(o + 0x22, (uint32_t)len);
  return len;
}

static inline int mdj_pl_hdr_st(uint8_t *o, uint8_t kind, const char *name, uint8_t subtype, uint8_t dev, int len) {
  memset(o, 0, (size_t)len);
  memcpy(o, MDJ_PL_MAGIC, 10);
  o[0x0a] = kind;
  size_t nl = name ? strlen(name) : 0;
  if (nl > 20)
    nl = 20;
  if (nl)
    memcpy(o + 0x0b, name, nl);
  o[0x1f] = 1;
  o[0x20] = subtype;
  o[0x21] = dev;
  mdj_put_be16(o + 0x22, (uint32_t)(len - 0x24));
  return len;
}

/* presence (port 50000). The structure byte: 04 announce / 03 claims (the CDJ-3000-compatible variants) / 02 the
 * rest */
static inline int mdj_pl_enc_hello(uint8_t *o, const char *name) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_HELLO, 0, name, 4, 0x26);
  o[0x24] = 1;
  o[0x25] = 0x40;
  return n;
}

static inline int mdj_pl_enc_claim1(uint8_t *o, const char *name, uint8_t n_, const uint8_t *mac) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_CLAIM1, 0, name, 3, 0x2c);
  o[0x24] = n_;
  o[0x25] = 1;
  memcpy(o + 0x26, mac, 6);
  return n;
}

static inline int mdj_pl_enc_claim2(uint8_t *o, const char *name, uint32_t ip, const uint8_t *mac, uint8_t dev,
                                    uint8_t n_, int auto_assign) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_CLAIM2, 0, name, 3, 0x32);
  mdj_put_be32(o + 0x24, ip);
  memcpy(o + 0x28, mac, 6);
  o[0x2e] = dev;
  o[0x2f] = n_;
  o[0x30] = 1;
  o[0x31] = auto_assign ? 1 : 2;
  return n;
}

static inline int mdj_pl_enc_claim3(uint8_t *o, const char *name, uint8_t dev, uint8_t n_) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_CLAIM3, 0, name, 3, 0x26);
  o[0x24] = dev;
  o[0x25] = n_;
  return n;
}

/* the answer to a mixer's "I will assign you a number" (0x01): a claim-2 with subtype 01, sent to the mixer, D = 0 */
static inline int mdj_pl_enc_assign_req(uint8_t *o, const char *name, uint32_t ip, const uint8_t *mac, uint8_t n_,
                                        int auto_assign) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_CLAIM2, 1, name, 2, 0x32);
  mdj_put_be32(o + 0x24, ip);
  memcpy(o + 0x28, mac, 6);
  o[0x2e] = 0;
  o[0x2f] = n_;
  o[0x30] = 1;
  o[0x31] = auto_assign ? 1 : 2;
  return n;
}

/* keep-alive: first = no other device was there when we started (byte 0x25: 02, else 01); peers = devices seen, us
 * included */
static inline int mdj_pl_enc_keepalive(uint8_t *o, const char *name, uint8_t dev, int first, const uint8_t *mac,
                                       uint32_t ip, uint8_t peers) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_KEEPALIVE, 0, name, 2, 0x36);
  o[0x24] = dev;
  o[0x25] = first ? 2 : 1;
  memcpy(o + 0x26, mac, 6);
  mdj_put_be32(o + 0x2c, ip);
  o[0x30] = peers;
  o[0x34] = 1;
  o[0x35] = 0x64;
  return n;
}

static inline int mdj_pl_enc_conflict(uint8_t *o, const char *name, uint8_t dev, uint32_t ip) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_CONFLICT, 0, name, 2, 0x29);
  o[0x24] = dev;
  mdj_put_be32(o + 0x25, ip);
  return n;
}

/* "assignment finished": a settled player sends it to one that is claiming, which then stops its claim series (D = the
 * sender's) */
static inline int mdj_pl_enc_assign_done(uint8_t *o, const char *name, uint8_t dev) {
  int n = mdj_pl_hdr_ann(o, MDJ_PL_MIX_DONE, 0, name, 2, 0x26);
  o[0x24] = dev;
  o[0x25] = 1;
  return n;
}

/* port 50001 */
static inline int mdj_pl_enc_master_req(uint8_t *o, const char *name, uint8_t dev) {
  int n = mdj_pl_hdr_st(o, MDJ_PL_MREQ, name, 0, dev, 0x28);
  o[0x27] = dev;
  return n;
}

static inline int mdj_pl_enc_master_resp(uint8_t *o, const char *name, uint8_t dev, int yield) {
  int n = mdj_pl_hdr_st(o, MDJ_PL_MRESP, name, 0, dev, 0x2c);
  o[0x27] = dev;
  o[0x2b] = yield ? 1 : 0;
  return n;
}

static inline int mdj_pl_enc_sync_ctl(uint8_t *o, const char *name, uint8_t dev, uint8_t cmd) {
  int n = mdj_pl_hdr_st(o, MDJ_PL_SYNCCTL, name, 0, dev, 0x2c);
  o[0x27] = dev;
  o[0x2b] = cmd;
  return n;
}

/* a beat: ms (at +0 %) to the next beat, the 2nd, the next bar, the 4th beat, the 2nd bar, the 8th beat (0xffffffff
 * past the track's end); the pitch on the wire, the track BPM x100 at the playhead, the beat within the bar (1..4) */
typedef struct {
  uint8_t dev, beat_in_bar;
  uint32_t next_beat, second_beat, next_bar, fourth_beat, second_bar, eighth_beat, pitch;
  uint32_t bpm100;
} mdj_pl_beat_t;

static inline int mdj_pl_enc_beat(uint8_t *o, const char *name, const mdj_pl_beat_t *b) {
  int n = mdj_pl_hdr_st(o, MDJ_PL_BEAT, name, 0, b->dev, 0x60);
  mdj_put_be32(o + 0x24, b->next_beat);
  mdj_put_be32(o + 0x28, b->second_beat);
  mdj_put_be32(o + 0x2c, b->next_bar);
  mdj_put_be32(o + 0x30, b->fourth_beat);
  mdj_put_be32(o + 0x34, b->second_bar);
  mdj_put_be32(o + 0x38, b->eighth_beat);
  memset(o + 0x3c, 0xff, 0x18);
  mdj_put_be32(o + 0x54, b->pitch);
  mdj_put_be16(o + 0x5a, b->bpm100 > 0xffff ? 0xffff : b->bpm100);
  o[0x5c] = b->beat_in_bar;
  o[0x5f] = b->dev;
  return n;
}

/* ---- status (port 50002) ---- */
typedef struct {
  uint8_t dev, is_mixer; /* the sender; a mixer's (0x29) or rekordbox's status carries a subset */
  /* A; where the loaded track came from: device, slot (3 = USB), type (1 = rekordbox) */
  uint8_t activity, track_dev, track_slot, track_type;
  uint32_t rekordbox_id, track_no;
  /* P1: 0 none, 2 loading, 3 playing, 4 looping, 5 paused, 6 paused at cue, 7 cue play, 9 search, 0x11 ended */
  uint8_t play_state;
  uint8_t flags; /* F: 0x40 playing, 0x20 master, 0x10 synced, 0x08 on air, 0x02 BPM-only sync */
  /* Mm: 1 master (2: master without a usable tempo); Mh: 0xff, or the number taking master over */
  uint8_t p2, p3, mm, mh, beat_in_bar;
  /* bpm100: the track's BPM x100 at the playhead (0xffff none) */
  uint32_t sync_n, pitch1, pitch2, pitch3, pitch4, beat, packet;
  uint16_t mv, bpm100, cue;
  char firmware[5];
  int len;
  /* CDJ-3000 only: the key (mdj_keyname.h index, -1 unknown), the shift (semitones) */
  int has_key;
  int8_t key;
  int8_t key_shift;
  uint8_t master_tempo;
  uint8_t usb_in; /* (ours, sent) a stick is in the USB slot: bytes 0x6f and 0x75 */
} mdj_pl_status_t;

#define MDJ_PL_F_PLAY    0x40
#define MDJ_PL_F_MASTER  0x20
#define MDJ_PL_F_SYNC    0x10
#define MDJ_PL_F_ONAIR   0x08
#define MDJ_PL_F_BPMSYNC 0x02

/* the PLAY flag: it plays, and its beat can be followed. A CDJ clears it while a hand holds the platter, while CUE is
 * held, in a loop that is not whole beats and on a track without beats, though it sounds (FINDINGS Addendum 107) */
static inline int mdj_pl_beats(const mdj_pl_status_t *s) {
  return (s->flags & MDJ_PL_F_PLAY) != 0;
}

/* it plays: by its play state, 3 playing, 4 in a loop. (A mixer has only the flag.) 9: SEARCH is held on it */
enum { MDJ_PL_PLAYING = 3, MDJ_PL_LOOPING = 4, MDJ_PL_SEARCHING = 9 };

static inline int mdj_pl_plays(const mdj_pl_status_t *s) {
  return mdj_pl_beats(s) || s->play_state == MDJ_PL_PLAYING || s->play_state == MDJ_PL_LOOPING;
}

static inline int mdj_pl_master(const mdj_pl_status_t *s) {
  return (s->flags & MDJ_PL_F_MASTER) != 0;
}

static inline int mdj_pl_synced(const mdj_pl_status_t *s) {
  return (s->flags & MDJ_PL_F_SYNC) != 0;
}

static inline uint32_t mdj_pl_status_eff_bpm100(const mdj_pl_status_t *s) {
  return mdj_pl_eff_bpm100(s->bpm100, s->pitch1);
}

/* our status, CDJ-2000nexus layout (a real one, tests/prolink_test.c, with our values in the fields that carry state).
 * name: ours; the caller fills a status struct with dev, track fields, play_state, flags, pitch1..4 (= ours), mv,
 * bpm100, mm, mh, beat, beat_in_bar, cue, sync_n, packet */
static inline int mdj_pl_enc_status(uint8_t *o, const char *name, const mdj_pl_status_t *s) {
  int n = mdj_pl_hdr_st(o, MDJ_PL_CDJSTAT, name, 4, s->dev, MDJ_PL_STATUS_LEN);
  o[0x24] = s->dev;
  o[0x27] = s->activity;
  o[0x28] = s->track_dev;
  o[0x29] = s->track_slot;
  o[0x2a] = s->track_type;
  mdj_put_be32(o + 0x2c, s->rekordbox_id);
  mdj_put_be32(o + 0x30, s->track_no);
  /* no USB/SD activity; USB in or not; no SD; media to share */
  o[0x68] = 1;
  o[0x6a] = 4;
  o[0x6b] = 4;
  o[0x6f] = s->usb_in ? 0 : 4;
  o[0x73] = 4;
  o[0x75] = s->usb_in ? 1 : 0;
  o[0x7b] = s->play_state;
  memcpy(o + 0x7c, s->firmware[0] ? s->firmware : "1.00", 4);
  mdj_put_be32(o + 0x84, s->sync_n);
  o[0x89] = (uint8_t)(0x84 | (s->flags & 0x7a));
  o[0x8a] = 0xff;
  o[0x8b] = s->p2;
  mdj_put_be32(o + 0x8c, s->pitch1);
  mdj_put_be16(o + 0x90, s->mv);
  mdj_put_be16(o + 0x92, s->bpm100);
  mdj_put_be16(o + 0x94, 0x7fff);
  mdj_put_be16(o + 0x96, 0xffff);
  mdj_put_be32(o + 0x98, s->pitch2);
  o[0x9d] = s->p3;
  o[0x9e] = s->mm;
  o[0x9f] = s->mh;
  mdj_put_be32(o + 0xa0, s->beat);
  mdj_put_be16(o + 0xa4, s->cue);
  o[0xa6] = s->beat_in_bar;
  o[0xb6] = 1;
  mdj_put_be32(o + 0xc0, s->pitch3);
  mdj_put_be32(o + 0xc4, s->pitch4);
  mdj_put_be32(o + 0xc8, s->packet);
  o[0xcc] = 0x0f;
  o[0xcd] = 0x01;
  /* settings block 1 (waveform 1/blue, centre) */
  static const uint8_t blk[14] = {0x12, 0x34, 0x56, 0x78, 0, 0, 0, 1, 1, 1, 1, 1, 2, 1};
  memcpy(o + 0xd0, blk, sizeof blk);
  o[0x113] = 5;
  return n;
}

/* ---- the decoder ---- */
typedef struct {
  int port, kind, sub, len;
  char name[21];
  uint32_t src_ip;
  uint8_t dev; /* D of the sender (or the number a presence packet is about) */
  /* port 50000 */
  uint8_t n, auto_assign, first, peers, devtype, mac[6];
  uint32_t ip;
  /* 50001 */
  uint8_t yield, cmd, on[6];
  int nch;
  mdj_pl_beat_t beat;
  /* 50002 */
  mdj_pl_status_t st;
} mdj_pl_msg_t;

/* CDJ-3000 key bytes -> mdj_keyname.h index: note n is semitones above A for a minor key, above C for a major one */
static inline int mdj_pl_key_index(uint8_t note, uint8_t major) {
  if (note > 11 || major > 1)
    return -1;
  int root = major ? note : (note + 9) % 12;
  /* (mdj_keyname.h's mdj_key_tonic, inline here) */
  for (int i = 0; i < 24; i++) {
    int num = i / 2 + 1, mj = i & 1;
    if (mj == major && (7 * num + (mj ? 4 : 1)) % 12 == root)
      return i;
  }
  return -1;
}

/* Reading a packet: a function for each kind, as each one that we send has a function above that writes it. 0, or -1
 * for a packet that is shorter than what is read of it. m comes all zeros, but for what mdj_pl_parse has read of the
 * header */

/* port 50000. The announcement: here is a device, without a number yet */
static inline int mdj_pl_dec_hello(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x25)
    return -1;
  m->devtype = p[0x24];
  return 0;
}

static inline int mdj_pl_dec_claim1(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x2c)
    return -1;
  m->n = p[0x24];
  m->devtype = p[0x25];
  memcpy(m->mac, p + 0x26, 6);
  return 0;
}

/* a mixer's "I will assign you a number" has the same beginning as the second claim */
static inline int mdj_pl_dec_intent(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x2f)
    return -1;
  m->ip = mdj_be32(p + 0x24);
  memcpy(m->mac, p + 0x28, 6);
  return 0;
}

static inline int mdj_pl_dec_claim2(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (mdj_pl_dec_intent(p, n, m) || n < 0x32)
    return -1;
  m->dev = p[0x2e];
  m->n = p[0x2f];
  m->auto_assign = p[0x31] == 1;
  return 0;
}

/* the third claim, and the number that a mixer assigns */
static inline int mdj_pl_dec_claim3(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x26)
    return -1;
  m->dev = p[0x24];
  m->n = p[0x25];
  return 0;
}

static inline int mdj_pl_dec_assign_done(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x25)
    return -1;
  m->dev = p[0x24];
  return 0;
}

static inline int mdj_pl_dec_keepalive(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x35)
    return -1;
  m->dev = p[0x24];
  m->first = p[0x25] == 2;
  memcpy(m->mac, p + 0x26, 6);
  m->ip = mdj_be32(p + 0x2c);
  m->peers = p[0x30];
  m->devtype = p[0x34];
  return 0;
}

static inline int mdj_pl_dec_conflict(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x29)
    return -1;
  m->dev = p[0x24];
  m->ip = mdj_be32(p + 0x25);
  return 0;
}

static inline int mdj_pl_dec_presence(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  switch (m->kind) {
  case MDJ_PL_HELLO:
    return mdj_pl_dec_hello(p, n, m);
  case MDJ_PL_CLAIM1:
    return mdj_pl_dec_claim1(p, n, m);
  case MDJ_PL_CLAIM2:
    return mdj_pl_dec_claim2(p, n, m);
  case MDJ_PL_MIX_INTENT:
    return mdj_pl_dec_intent(p, n, m);
  case MDJ_PL_CLAIM3:
  case MDJ_PL_MIX_ASSIGN:
    return mdj_pl_dec_claim3(p, n, m);
  case MDJ_PL_MIX_DONE:
    return mdj_pl_dec_assign_done(p, n, m);
  case MDJ_PL_KEEPALIVE:
    return mdj_pl_dec_keepalive(p, n, m);
  case MDJ_PL_CONFLICT:
    return mdj_pl_dec_conflict(p, n, m);
  }
  return -1;
}

/* port 50001 */
static inline int mdj_pl_dec_beat(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x60)
    return -1;
  mdj_pl_beat_t *b = &m->beat;
  b->dev = p[0x21];
  b->next_beat = mdj_be32(p + 0x24);
  b->second_beat = mdj_be32(p + 0x28);
  b->next_bar = mdj_be32(p + 0x2c);
  b->fourth_beat = mdj_be32(p + 0x30);
  b->second_bar = mdj_be32(p + 0x34);
  b->eighth_beat = mdj_be32(p + 0x38);
  b->pitch = mdj_be32(p + 0x54);
  b->bpm100 = mdj_be16(p + 0x5a);
  b->beat_in_bar = p[0x5c];
  return 0;
}

/* the master's request, the answer to it, and what a mixer orders name their device once more; where that is 0 it is
 * the sender */
static inline int mdj_pl_dec_master_req(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x28)
    return -1;
  if (p[0x27])
    m->dev = p[0x27];
  return 0;
}

static inline int mdj_pl_dec_master_resp(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x2c)
    return -1;
  m->yield = p[0x2b] == 1;
  return mdj_pl_dec_master_req(p, n, m);
}

static inline int mdj_pl_dec_sync_ctl(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x2c)
    return -1;
  m->cmd = p[0x2b];
  return mdj_pl_dec_master_req(p, n, m);
}

/* which of a mixer's channels are on air: four, and with the subtype 3 six */
static inline int mdj_pl_dec_onair(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  if (n < 0x28)
    return -1;
  m->nch = 4;
  memcpy(m->on, p + 0x24, 4);
  if (n >= 0x35 && m->sub == 3) {
    m->on[4] = p[0x2d];
    m->on[5] = p[0x2e];
    m->nch = 6;
  }
  return 0;
}

static inline int mdj_pl_dec_timing(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  switch (m->kind) {
  case MDJ_PL_BEAT:
    return mdj_pl_dec_beat(p, n, m);
  case MDJ_PL_MREQ:
    return mdj_pl_dec_master_req(p, n, m);
  case MDJ_PL_MRESP:
    return mdj_pl_dec_master_resp(p, n, m);
  case MDJ_PL_SYNCCTL:
    return mdj_pl_dec_sync_ctl(p, n, m);
  case MDJ_PL_ONAIR:
    return mdj_pl_dec_onair(p, n, m);
  case MDJ_PL_FADER: /* (these two are known, and nothing in them is used) */
    return n < 0x28 ? -1 : 0;
  case MDJ_PL_ABSPOS:
    return n < 0x3c ? -1 : 0;
  }
  return -1;
}

/* port 50002. A mixer's status, or rekordbox's: it has a tempo and flags, but no track */
static inline int mdj_pl_dec_mixer_status(const uint8_t *p, int n, mdj_pl_status_t *s) {
  if (n < 0x38)
    return -1;
  s->is_mixer = 1;
  s->flags = p[0x27];
  s->pitch1 = s->pitch2 = s->pitch3 = s->pitch4 = mdj_be32(p + 0x28);
  s->bpm100 = (uint16_t)mdj_be16(p + 0x2e);
  s->mh = p[0x36];
  s->beat_in_bar = p[0x37];
  s->mm = (s->flags & MDJ_PL_F_MASTER) ? 1 : 0;
  s->beat = 0xffffffffu;
  s->mv = 0x8000;
  return 0;
}

/* what a CDJ-3000 says besides: MASTER TEMPO, the key and how far it is shifted */
static inline void mdj_pl_dec_status_key(const uint8_t *p, mdj_pl_status_t *s) {
  s->master_tempo = p[0x158];
  const int k = mdj_pl_key_index(p[0x15c], p[0x15d]);
  if (k >= 0) {
    s->has_key = 1;
    s->key = (int8_t)k;
  }
  int64_t cents = (int64_t)(((uint64_t)mdj_be32(p + 0x164) << 32) | mdj_be32(p + 0x168));
  /* (an octave either way: the rounding below would overflow on extreme values) */
  if (cents > 1200)
    cents = 1200;
  if (cents < -1200)
    cents = -1200;
  s->key_shift = (int8_t)(cents >= 0 ? (cents + 50) / 100 : -((-cents + 50) / 100));
}

/* a player's status: 0xd0 bytes before the nexus, nexus 0xd4, NXS2 0x11c, XDJ 0x11b, CDJ-3000 0x200 */
static inline int mdj_pl_dec_player_status(const uint8_t *p, int n, mdj_pl_status_t *s) {
  if (n < 0xcc)
    return -1;
  s->activity = p[0x27];
  s->track_dev = p[0x28];
  s->track_slot = p[0x29];
  s->track_type = p[0x2a];
  s->rekordbox_id = mdj_be32(p + 0x2c);
  s->track_no = mdj_be32(p + 0x30);
  s->play_state = p[0x7b];
  memcpy(s->firmware, p + 0x7c, 4);
  for (int i = 0; i < 4; i++)
    if ((unsigned char)s->firmware[i] < 0x20 || (unsigned char)s->firmware[i] > 0x7e)
      s->firmware[i] = '?';
  s->sync_n = mdj_be32(p + 0x84);
  s->flags = p[0x89];
  s->p2 = p[0x8b];
  s->pitch1 = mdj_be32(p + 0x8c);
  s->mv = (uint16_t)mdj_be16(p + 0x90);
  s->bpm100 = (uint16_t)mdj_be16(p + 0x92);
  s->pitch2 = mdj_be32(p + 0x98);
  s->p3 = p[0x9d];
  s->mm = p[0x9e];
  s->mh = p[0x9f];
  s->beat = mdj_be32(p + 0xa0);
  s->cue = (uint16_t)mdj_be16(p + 0xa4);
  s->beat_in_bar = p[0xa6];
  s->pitch3 = mdj_be32(p + 0xc0);
  s->pitch4 = mdj_be32(p + 0xc4);
  s->packet = mdj_be32(p + 0xc8);
  if (n >= 0x16c)
    mdj_pl_dec_status_key(p, s);
  return 0;
}

static inline int mdj_pl_dec_status(const uint8_t *p, int n, mdj_pl_msg_t *m) {
  m->st.len = n;
  m->st.dev = p[0x21];
  m->st.key = -1;
  switch (m->kind) {
  case MDJ_PL_MIXSTAT:
    return mdj_pl_dec_mixer_status(p, n, &m->st);
  case MDJ_PL_CDJSTAT:
    return mdj_pl_dec_player_status(p, n, &m->st);
  }
  return -1;
}

/* a datagram of n bytes that came to this port, into m: 0, or -1 for one that is not of this protocol, of a kind that
 * we do not know, or too short. How long it is says n; the lengths written in it are not asked */
static inline int mdj_pl_parse(const uint8_t *p, int n, int port, uint32_t src_ip, mdj_pl_msg_t *m) {
  if (n < 0x24 || memcmp(p, MDJ_PL_MAGIC, 10))
    return -1;
  memset(m, 0, sizeof *m);
  m->port = port;
  m->kind = p[0x0a];
  m->len = n;
  m->src_ip = src_ip;
  if (port == MDJ_PL_PORT_ANN) {
    memcpy(m->name, p + 0x0c, 20);
    m->sub = p[0x0b];
    return mdj_pl_dec_presence(p, n, m);
  }
  /* (the two others have a header of their own) */
  memcpy(m->name, p + 0x0b, 20);
  m->sub = p[0x20];
  m->dev = p[0x21];
  if (port == MDJ_PL_PORT_BEAT)
    return mdj_pl_dec_timing(p, n, m);
  if (port == MDJ_PL_PORT_STATUS)
    return mdj_pl_dec_status(p, n, m);
  return -1;
}

/* ---- the devices on the network (from their keep-alives) ---- */
#define MDJ_PL_DEVS           12
#define MDJ_PL_DEV_TIMEOUT_US 8000000 /* four missed keep-alives (a CDJ sends one every 2.0 s) */

/* type: 1 player, 2 mixer (keep-alive byte 0x34) */
typedef struct {
  uint8_t num, type;
  char name[21];
  uint32_t ip;
  uint8_t mac[6];
  int64_t seen_us;
} mdj_pl_dev_t;

/* ---- us: identity, the claim, the table, and the datagrams to send now ---- */
enum {
  MDJ_PL_ST_OFF,
  MDJ_PL_ST_HELLO,
  MDJ_PL_ST_CLAIM1,
  MDJ_PL_ST_CLAIM2,
  MDJ_PL_ST_CLAIM3,
  MDJ_PL_ST_MIXWAIT,
  MDJ_PL_ST_DONE,
  MDJ_PL_ST_NOFREE
};

/* ip 0xffffffff: the broadcast address */
typedef struct {
  uint32_t ip;
  uint16_t port;
  uint16_t len;
  uint8_t d[MDJ_PL_STATUS_LEN];
} mdj_pl_out_t;

#define MDJ_PL_OUTQ 8

typedef struct {
  char name[21];
  uint8_t mac[6];
  uint32_t ip;
  int want; /* the player-number setting: 0 = auto (the lowest free of 1..4), 1..4 */
  /* the claim: a series of three packets per stage, 300 ms apart */
  int state, step;
  int64_t next_us;
  uint8_t num, try_num; /* our number once claimed (0 before), the one being claimed */
  uint8_t refused[5];   /* numbers a conflict told us are taken (index 1..4), cleared on a restart */
  int first;            /* nobody else was on the network when we started */
  uint32_t mixer_ip;    /* a mixer's channel port is assigning our number */
  mdj_pl_dev_t dev[MDJ_PL_DEVS];
  int ndev;
  /* what the caller must send now (mdj_pl_take) */
  mdj_pl_out_t out[MDJ_PL_OUTQ];
  int nout;
  /* a device keeping our number alive although we hold it (when it was first seen) */
  uint32_t dup_ip;
  int64_t dup_us;
  uint32_t conflicts_sent, conflicts_rx, restarts; /* statistics */
  /* the box's other addresses (the caller's list: mdj_port_check's): a datagram from one is ours */
  uint32_t own[8];
  int nown;
  /* the address we claimed on before this one, for a while after it changed (mdj_pl_start) */
  uint32_t old_ip;
  int64_t old_us;
} mdj_pl_t;

/* a datagram that we sent ourselves: from our address, from the one before it (sent before it changed, read after), or
 * from any other address of the unit, which can have two; and on port 50000 one that carries our MAC (the keep-alive
 * and the first two claims), from wherever it came. It is never a device, a claim or a conflict. A keep-alive of ours
 * from our other address would look like a device that holds our number: we would answer it with a conflict to
 * ourselves, or give the number up. FINDINGS Addendum 60 */
static inline int mdj_pl_own(const mdj_pl_t *pl, const mdj_pl_msg_t *m) {
  uint32_t s = m->src_ip;
  if (!pl->ip)
    return 0;
  if (s == pl->ip || (s && s == pl->old_ip))
    return 1;
  for (int i = 0; i < pl->nown && i < 8; i++)
    if (s == pl->own[i])
      return 1;
  return m->port == MDJ_PL_PORT_ANN &&
         (m->kind == MDJ_PL_KEEPALIVE || m->kind == MDJ_PL_CLAIM1 || m->kind == MDJ_PL_CLAIM2) &&
         !memcmp(m->mac, pl->mac, 6);
}

static inline void mdj_pl_init(mdj_pl_t *pl, const char *name, int want) {
  memset(pl, 0, sizeof *pl);
  snprintf(pl->name, sizeof pl->name, "%s", name ? name : "MDJ");
  pl->want = want >= 1 && want <= 4 ? want : 0;
}

__attribute__((noinline, unused)) static mdj_pl_out_t *mdj_pl_queue(mdj_pl_t *pl, uint32_t ip, uint16_t port) {
  if (pl->nout >= MDJ_PL_OUTQ)
    return 0;
  mdj_pl_out_t *o = &pl->out[pl->nout++];
  o->ip = ip;
  o->port = port;
  o->len = 0;
  return o;
}

/* the device of this number, which is where our status goes: of two that have it, the one heard last. Whose status
 * counts for the sync is another rule (mdj_sync_status_rx) */
static inline mdj_pl_dev_t *mdj_pl_dev(mdj_pl_t *pl, uint8_t num) {
  for (int i = 0; i < pl->ndev; i++)
    if (pl->dev[i].num == num)
      return &pl->dev[i];
  return 0;
}

static inline int mdj_pl_num_used(mdj_pl_t *pl, uint8_t num) {
  return mdj_pl_dev(pl, num) != 0 || (num < 5 && pl->refused[num]);
}

/* the address is known (or changed): (re)start from the announcement */
static inline void mdj_pl_start(mdj_pl_t *pl, uint32_t ip, const uint8_t *mac, int64_t now_us) {
  /* (its datagrams may still be queued: ours) */
  if (pl->ip && pl->ip != ip) {
    pl->old_ip = pl->ip;
    pl->old_us = now_us;
  }
  pl->ip = ip;
  memcpy(pl->mac, mac, 6);
  pl->state = MDJ_PL_ST_HELLO;
  pl->step = 0;
  pl->next_us = now_us;
  pl->num = 0;
  pl->try_num = 0;
  pl->mixer_ip = 0;
  memset(pl->refused, 0, sizeof pl->refused);
  pl->dup_ip = 0;
  pl->first = pl->ndev == 0;
}

static inline uint8_t mdj_pl_pick(mdj_pl_t *pl) {
  if (pl->want && !mdj_pl_num_used(pl, (uint8_t)pl->want))
    return (uint8_t)pl->want;
  for (uint8_t k = 1; k <= 4; k++)
    if (!mdj_pl_num_used(pl, k))
      return k;
  return 0;
}

static inline int mdj_pl_peers(mdj_pl_t *pl) {
  return pl->ndev + 1;
}

/* the number `taken` is another player's: the next free one is claimed, from the time `when` on */
static inline void mdj_pl_another(mdj_pl_t *pl, uint8_t taken, int64_t when) {
  if (taken < 5)
    pl->refused[taken] = 1;
  pl->state = MDJ_PL_ST_CLAIM2;
  pl->step = 0;
  pl->try_num = 0;
  pl->next_us = when;
}

/* time steps the claim and the keep-alive; queues what is due */
static inline void mdj_pl_tick(mdj_pl_t *pl, int64_t now_us) {
  /* (a device that left) */
  for (int i = 0; i < pl->ndev;) {
    if (now_us - pl->dev[i].seen_us > MDJ_PL_DEV_TIMEOUT_US)
      pl->dev[i] = pl->dev[--pl->ndev];
    else
      i++;
  }
  /* (another device may be given that address later) */
  if (pl->old_ip && now_us - pl->old_us > MDJ_PL_DEV_TIMEOUT_US)
    pl->old_ip = 0;
  if (pl->state == MDJ_PL_ST_OFF || now_us < pl->next_us)
    return;
  mdj_pl_out_t *o = 0;
  switch (pl->state) {
  case MDJ_PL_ST_HELLO:
    if (!(o = mdj_pl_queue(pl, 0xffffffffu, MDJ_PL_PORT_ANN)))
      return;
    o->len = (uint16_t)mdj_pl_enc_hello(o->d, pl->name);
    if (++pl->step >= 3) {
      pl->state = MDJ_PL_ST_CLAIM1;
      pl->step = 0;
    }
    pl->next_us = now_us + 300000;
    return;
  case MDJ_PL_ST_CLAIM1:
    if (!(o = mdj_pl_queue(pl, 0xffffffffu, MDJ_PL_PORT_ANN)))
      return;
    o->len = (uint16_t)mdj_pl_enc_claim1(o->d, pl->name, (uint8_t)(pl->step + 1), pl->mac);
    if (++pl->step >= 3) {
      pl->state = MDJ_PL_ST_CLAIM2;
      pl->step = 0;
      pl->try_num = 0;
    }
    pl->next_us = now_us + 300000;
    return;
  case MDJ_PL_ST_CLAIM2:
    /* four players already: try again in 10 s */
    if (!pl->try_num) {
      pl->try_num = mdj_pl_pick(pl);
      if (!pl->try_num) {
        pl->state = MDJ_PL_ST_NOFREE;
        pl->next_us = now_us + 10000000;
        return;
      }
    }
    if (!(o = mdj_pl_queue(pl, 0xffffffffu, MDJ_PL_PORT_ANN)))
      return;
    o->len =
        (uint16_t)mdj_pl_enc_claim2(o->d, pl->name, pl->ip, pl->mac, pl->try_num, (uint8_t)(pl->step + 1), !pl->want);
    if (++pl->step >= 3) {
      pl->state = MDJ_PL_ST_CLAIM3;
      pl->step = 0;
    }
    pl->next_us = now_us + 300000;
    return;
  case MDJ_PL_ST_CLAIM3:
    if (!(o = mdj_pl_queue(pl, 0xffffffffu, MDJ_PL_PORT_ANN)))
      return;
    o->len = (uint16_t)mdj_pl_enc_claim3(o->d, pl->name, pl->try_num, (uint8_t)(pl->step + 1));
    if (++pl->step >= 3) {
      pl->state = MDJ_PL_ST_DONE;
      pl->num = pl->try_num;
      pl->step = 0;
    }
    pl->next_us = now_us + 300000;
    return;
  /* the mixer never assigned: claim as usual */
  case MDJ_PL_ST_MIXWAIT:
    if (now_us - pl->next_us >= 0) {
      pl->state = MDJ_PL_ST_CLAIM2;
      pl->step = 0;
      pl->try_num = 0;
      pl->mixer_ip = 0;
    }
    return;
  case MDJ_PL_ST_NOFREE:
    pl->state = MDJ_PL_ST_CLAIM2;
    pl->step = 0;
    pl->try_num = 0;
    memset(pl->refused, 0, sizeof pl->refused);
    pl->restarts++;
    return;
  case MDJ_PL_ST_DONE:
    if (!(o = mdj_pl_queue(pl, 0xffffffffu, MDJ_PL_PORT_ANN)))
      return;
    o->len =
        (uint16_t)mdj_pl_enc_keepalive(o->d, pl->name, pl->num, pl->first, pl->mac, pl->ip, (uint8_t)mdj_pl_peers(pl));
    pl->next_us = now_us + 2000000;
    return;
  }
}

/* a presence packet (port 50000) from someone else: the table, conflicts, a mixer assigning our number */
static inline void mdj_pl_rx_ann(mdj_pl_t *pl, const mdj_pl_msg_t *m, int64_t now_us) {
  /* our own broadcast, from any of our addresses */
  if (mdj_pl_own(pl, m))
    return;
  mdj_pl_out_t *o;
  switch (m->kind) {
  case MDJ_PL_KEEPALIVE: {
    if (!m->dev)
      return;
    mdj_pl_dev_t extra, *d = mdj_pl_dev(pl, m->dev);
    /* a full table: not kept, but still checked against our number below */
    if (!d) {
      d = pl->ndev < MDJ_PL_DEVS ? &pl->dev[pl->ndev++] : &extra;
      memset(d, 0, sizeof *d);
      d->num = m->dev;
    }
    d->type = m->devtype;
    memcpy(d->name, m->name, sizeof d->name);
    d->ip = m->ip ? m->ip : m->src_ip;
    memcpy(d->mac, m->mac, 6);
    d->seen_us = now_us;
    if (pl->state == MDJ_PL_ST_HELLO || pl->state == MDJ_PL_ST_CLAIM1)
      pl->first = 0;
    if ((pl->state == MDJ_PL_ST_CLAIM2 || pl->state == MDJ_PL_ST_CLAIM3) && pl->try_num && m->dev == pl->try_num &&
        d->ip != pl->ip) {
      /* a device already holds the number we are claiming: its keep-alive came after our pick, 1.8 s into the claim (a
       * CDJ sends one every 2 s). As after a conflict, take another */
      pl->conflicts_rx++;
      mdj_pl_another(pl, pl->try_num, now_us + 300000);
    }
    if (pl->state == MDJ_PL_ST_DONE && m->dev == pl->num && d->ip != pl->ip) {
      /* someone else keeps our number alive: one of us must go. Between players of ours the lower IP keeps it at once
       * (the other yields on the first keep-alive or on our conflict). A device that still keeps it 1.5 s after our
       * conflict wins: we are the guest, and two players on one number is worse. (What a CDJ does with a conflict is
       * not measured: no capture holds one. FINDINGS Addendum 108 §15) */
      if (d->ip < pl->ip || (pl->dup_ip == d->ip && now_us - pl->dup_us >= 1500000 && now_us - pl->dup_us <= 6000000)) {
        pl->restarts++;
        mdj_pl_another(pl, pl->num, now_us);
        pl->num = 0;
        pl->dup_ip = 0;
      } else if (pl->dup_ip != d->ip || now_us - pl->dup_us > 6000000) {
        pl->dup_ip = d->ip;
        pl->dup_us = now_us;
        /* defended once */
        if ((o = mdj_pl_queue(pl, d->ip, MDJ_PL_PORT_ANN))) {
          o->len = (uint16_t)mdj_pl_enc_conflict(o->d, pl->name, pl->num, pl->ip);
          pl->conflicts_sent++;
        }
      }
    }
    return;
  }
  case MDJ_PL_CLAIM2:
  case MDJ_PL_CLAIM3: {
    uint8_t mine = pl->state == MDJ_PL_ST_DONE ? pl->num : 0;
    if (!mine || m->dev != mine) {
      /* a settled player cuts a newcomer's series short */
      if (pl->state == MDJ_PL_ST_DONE && m->kind == MDJ_PL_CLAIM3 && m->dev &&
          (o = mdj_pl_queue(pl, m->src_ip, MDJ_PL_PORT_ANN)))
        o->len = (uint16_t)mdj_pl_enc_assign_done(o->d, pl->name, pl->num);
      if ((pl->state == MDJ_PL_ST_CLAIM2 || pl->state == MDJ_PL_ST_CLAIM3) && m->dev == pl->try_num &&
          m->src_ip < pl->ip) {
        /* two claiming the same number at once: the lower IP goes on */
        mdj_pl_another(pl, pl->try_num, now_us + 300000);
      }
      return;
    }
    /* our number: defended */
    if ((o = mdj_pl_queue(pl, m->src_ip, MDJ_PL_PORT_ANN))) {
      o->len = (uint16_t)mdj_pl_enc_conflict(o->d, pl->name, pl->num, pl->ip);
      pl->conflicts_sent++;
    }
    return;
  }
  case MDJ_PL_CONFLICT:
    if ((pl->state == MDJ_PL_ST_CLAIM2 || pl->state == MDJ_PL_ST_CLAIM3) && m->dev == pl->try_num) {
      pl->conflicts_rx++;
      mdj_pl_another(pl, pl->try_num, now_us + 300000);
    } else if (pl->state == MDJ_PL_ST_DONE && m->dev == pl->num && m->ip != pl->ip) {
      pl->conflicts_rx++;
      mdj_pl_another(pl, pl->num, now_us + 300000);
      pl->num = 0;
      pl->restarts++;
    }
    return;
  /* the series cut short */
  case MDJ_PL_MIX_DONE:
    if (pl->state == MDJ_PL_ST_CLAIM3) {
      pl->state = MDJ_PL_ST_DONE;
      pl->num = pl->try_num;
      pl->next_us = now_us;
    }
    return;
  case MDJ_PL_MIX_INTENT: /* a mixer's channel port: it will hand us a number */
    if (pl->state == MDJ_PL_ST_HELLO || pl->state == MDJ_PL_ST_CLAIM1 || pl->state == MDJ_PL_ST_CLAIM2 ||
        pl->state == MDJ_PL_ST_MIXWAIT) {
      if ((o = mdj_pl_queue(pl, m->src_ip, MDJ_PL_PORT_ANN)))
        o->len = (uint16_t)mdj_pl_enc_assign_req(o->d, pl->name, pl->ip, pl->mac, 1, !pl->want);
      pl->mixer_ip = m->src_ip;
      pl->state = MDJ_PL_ST_MIXWAIT;
      pl->next_us = now_us + 2000000;
    }
    return;
  case MDJ_PL_MIX_ASSIGN:
    /* the final-stage claims from N = 1; the mixer's "finished" cuts them short */
    if (pl->state == MDJ_PL_ST_MIXWAIT && m->src_ip == pl->mixer_ip && m->dev >= 1 && m->dev <= 6) {
      pl->try_num = m->dev;
      pl->state = MDJ_PL_ST_CLAIM3;
      pl->step = 0;
      pl->next_us = now_us;
    }
    return;
  }
}

/* the datagrams queued by tick/rx: the caller sends them and calls this to empty the queue */
static inline void mdj_pl_take(mdj_pl_t *pl) {
  pl->nout = 0;
}

#endif
