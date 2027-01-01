/* mdj_link.h — the LINK port between two players: the beacons by which MDJs know each other, and the stick's files,
 * served and read. (The port itself, its interface and its address: mdj_net.h)
 *
 * The beacons. UDP broadcast on port 7010 (netd has 7000-7003): a fixed little-endian record of 72 bytes
 * (mdj_beacon_t), once a second and on each change. It carries what Pro DJ Link does not: that this is an MDJ, its Pro
 * DJ Link player number (so that the rest is put to the right player), whether it serves its stick, and its track's key
 * and key shift, for KEY SYNC between MDJs. (A CDJ-3000 sends its key in its status.) Tempo, phase and the master's
 * role travel over Pro DJ Link, for CDJs and mixers as well (mdj_prolink.h, mdj_sync.h). A beacon of version 1 is not
 * understood.
 *
 * A PING is answered with a PONG, and none is sent: the round trip says how busy the two main loops are, not how long
 * the cable takes. A unit with A64 or older does send them, and up to A63 it takes half of it off each of our beats, so
 * it is answered at once (FINDINGS Addendum 100 §4).
 *
 * The files. TCP port 7011: a read-only service over the stick (its root is the mount folder), with requests as text:
 *   OPEN <path>       OK <size>, or ERR <why>
 *   READ <off> <len>  DATA <n>\n and n bytes
 *   STAT <path>       OK <size> <mtime>
 * A path is relative to the stick, as long as the system opens it (4,095 bytes), without ".." and without a leading
 * "/". It is resolved with realpath, and must lie under the root (the stick is FAT, but a test directory could hold a
 * link) and inside Contents/ or PIONEER/: that is what a player reads from a rekordbox stick. Never a file of the
 * stick's root: MDJ_NET carries the LAN shell's token, and the keymap, the settings (MDJ/) and the reports are nobody
 * else's business.
 *
 * There are at most 4 connections and 256 KB a READ, and a connection that says nothing for 30 s is dropped. One server
 * thread, driven by poll(); the main thread only starts it and tells it when the stick is gone, and it then answers ERR
 * until it is back.
 *
 * The client (mdj_link_fopen) is what mdj_fopen() calls for "/@link/..." paths: one TCP connection for each open file,
 * a 64 KB read-ahead cache, and a broken connection made again (one retry a call).
 *
 * None of this runs on the audio thread. The decoder and the loader wait in the client's reads as they wait for USB.
 * FINDINGS Addendum 53 */
#ifndef MDJ_LINK_H
#define MDJ_LINK_H
#ifndef _GNU_SOURCE
#error "mdj_link.h needs _GNU_SOURCE defined before the first system include (fopencookie)"
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../common/mdj_thread.h"
#include "../common/mdj_now.h" /* mdj_now_us */
#include "../common/mdj_net.h" /* the port; a connection with a deadline */
#include <strings.h>
#include "../common/mdj_fopen.h"
#include "../common/mdj_parts.h" /* MDJ_FILE_MAX: the longest file either side takes; a file's length */

#define MDJ_LINK_UDP        7010
#define MDJ_LINK_TCP        7011
#define MDJ_LINK_BEACON_LEN 72
#define MDJ_LINK_MAXREAD    (256 * 1024)
/* room for a READ's reply line before its bytes: "DATA 262144\n" is 12 */
#define MDJ_LINK_HDR_ROOM   32
_Static_assert(MDJ_LINK_MAXREAD < 10000000,
               "a READ's reply line (\"DATA \", at most 7 digits, \"\\n\") fits MDJ_LINK_HDR_ROOM");
#define MDJ_LINK_CACHE        (64 * 1024)
#define MDJ_LINK_CONNS        4
#define MDJ_LINK_IDLE_S       30
#define MDJ_LINK_PEERS        8
/* an MDJ whose beacon has not been heard for 10 s is forgotten (no more pings to it) */
#define MDJ_LINK_PEER_GONE_US 10000000

/* the beacon (version 2): who we are among the MDJs, and what Pro DJ Link does not carry */
typedef struct {
  uint32_t id; /* from the LINK port's MAC (PING/PONG and our own looped-back beacons are told apart by it) */
  uint8_t num; /* our Pro DJ Link player number (0: not claimed yet, or Pro DJ Link off) */
  uint8_t serving, has_track; /* serving: the file service answers (a stick is in, link_share on) */
  int8_t key, key_shift; /* the loaded track's key (mdj_keyname.h index, -1 unknown) and its key shift (semitones) */
  uint32_t track_id;
  char name[16];
  uint32_t ip; /* (filled on receipt) the sender */
} mdj_beacon_t;

typedef struct {
  uint32_t ip, id;
  int64_t seen_us; /* its last beacon */
  uint8_t num, serving, has_track;
  int8_t key, key_shift;
  char name[16];
} mdj_link_peer_t;

typedef struct {
  /* tx_port: where the beacons go: the port that we listen on, except in a test with two of these in one process */
  int udp, lfd;
  uint16_t tcp_port, tx_port;
  mdj_port_t port; /* the interface, its address (mdj_net.h) */
  uint32_t my_id;
  char name[16];
  mdj_link_peer_t peers[MDJ_LINK_PEERS];
  int npeers;
  /* file service */
  /* shared with the server thread, each word with ONE writer, through MDJ_LOAD and MDJ_STORE: srv_run and srv_on
   * written by the caller, the statistics by the server thread. root_real, the stick's folder, is set before the thread
   * starts and never changes */
  pthread_t srv_th;
  int srv_run, srv_on;
  char root_real[256];
  uint32_t srv_reqs, srv_bytes_k, srv_conns, srv_refused;
} mdj_link_t;

#define MDJ_LINK_ADD(x, v) MDJ_STORE(x, MDJ_LOAD(x) + (v)) /* single writer: a load and a store, not an atomic RMW */

/* ---- little-endian wire helpers ---- */

/* beacon v2: "MDJB" 2 flags(1 serving, 2 track) num key | id | key_shift pad(3) | track_id | (zero to 44) | name(16) |
 * pad to 72 */
static inline int mdj_link_beacon_encode(const mdj_beacon_t *b, uint8_t *o) {
  memset(o, 0, MDJ_LINK_BEACON_LEN);
  memcpy(o, "MDJB", 4);
  o[4] = 2;
  o[5] = (uint8_t)((b->serving ? 1 : 0) | (b->has_track ? 2 : 0));
  o[6] = b->num;
  o[7] = (uint8_t)b->key;
  mdj_put_le32(o + 8, b->id);
  o[12] = (uint8_t)b->key_shift;
  mdj_put_le32(o + 16, b->track_id);
  memcpy(o + 44, b->name, 15);
  return MDJ_LINK_BEACON_LEN;
}

static inline int mdj_link_beacon_decode(const uint8_t *p, int n, mdj_beacon_t *b) {
  if (n < MDJ_LINK_BEACON_LEN || memcmp(p, "MDJB", 4) || p[4] != 2)
    return -1;
  memset(b, 0, sizeof *b);
  b->serving = p[5] & 1;
  b->has_track = (p[5] >> 1) & 1;
  b->num = p[6];
  b->key = (int8_t)p[7];
  b->id = mdj_le32(p + 8);
  b->key_shift = (int8_t)p[12];
  b->track_id = mdj_le32(p + 16);
  /* (it is shown on screen) */
  memcpy(b->name, p + 44, 15);
  b->name[15] = 0;
  for (int i = 0; b->name[i]; i++)
    if ((unsigned char)b->name[i] < 0x20 || (unsigned char)b->name[i] > 0x7e)
      b->name[i] = '?';
  if (b->num > 0x7f)
    b->num = 0;
  if (b->key < -1 || b->key > 23)
    b->key = -1;
  if (b->key_shift < -12 || b->key_shift > 12)
    b->key_shift = 0;
  return 0;
}

/* ---- who we are ---- */
static inline uint32_t mdj_link_id_of_mac(const uint8_t *m) {
  uint32_t h = mdj_fnv(MDJ_FNV0, m, 6);
  return h ? h : 1;
}

/* the port looked at (mdj_port_check), and our id and our name from its MAC, where the caller gave none */
static inline void mdj_link_ifcheck(mdj_link_t *l, int64_t now_us) {
  mdj_port_check(&l->port, l->udp, now_us);
  if (!l->port.have_mac)
    return;
  if (!l->my_id)
    l->my_id = mdj_link_id_of_mac(l->port.mac);
  if (!l->name[0])
    snprintf(l->name, sizeof l->name, "MDJ %02x%02x", l->port.mac[4], l->port.mac[5]);
}

/* ---- sockets ---- */
static inline int mdj_link_open(mdj_link_t *l, uint16_t udp_port, uint16_t tcp_port, const char *sysnet, uint32_t my_id,
                                const char *name) {
  memset(l, 0, sizeof *l);
  l->udp = -1;
  l->lfd = -1;
  l->tx_port = udp_port;
  l->tcp_port = tcp_port;
  l->port.sysnet = sysnet;
  l->my_id = my_id;
  l->port.bcast = 0xffffffffu;
  if (name)
    snprintf(l->name, sizeof l->name, "%s", name);
  l->udp = socket(AF_INET, SOCK_DGRAM, 0);
  if (l->udp < 0)
    return -1;
  int one = 1;
  setsockopt(l->udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  setsockopt(l->udp, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
  struct sockaddr_in a = mdj_net_addr(INADDR_ANY, udp_port);
  if (bind(l->udp, (struct sockaddr *)&a, sizeof a) < 0) {
    close(l->udp);
    l->udp = -1;
    return -1;
  }
  mdj_net_nowait(l->udp);
  return 0;
}

static inline void mdj_link_close(mdj_link_t *l) {
  if (MDJ_LOAD(l->srv_run)) {
    MDJ_STORE(l->srv_run, 0);
    pthread_join(l->srv_th, 0);
  }
  if (l->udp >= 0)
    close(l->udp);
  if (l->lfd >= 0)
    close(l->lfd);
  l->udp = -1;
  l->lfd = -1;
}

__attribute__((noinline, unused)) static mdj_link_peer_t *mdj_link_peer(mdj_link_t *l, uint32_t ip, int make) {
  for (int i = 0; i < l->npeers; i++)
    if (l->peers[i].ip == ip)
      return &l->peers[i];
  if (!make)
    return 0;
  mdj_link_peer_t *p;
  if (l->npeers < MDJ_LINK_PEERS)
    p = &l->peers[l->npeers++];
  else {
    /* full: the one heard least recently goes */
    p = &l->peers[0];
    for (int i = 1; i < l->npeers; i++)
      if (l->peers[i].seen_us < p->seen_us)
        p = &l->peers[i];
  }
  memset(p, 0, sizeof *p);
  p->ip = ip;
  return p;
}

__attribute__((noinline, unused)) static int mdj_link_sendto(mdj_link_t *l, uint32_t ip, const void *d, size_t n) {
  if (l->udp < 0 || !l->tx_port)
    return -1;
  struct sockaddr_in a = mdj_net_addr(ip, l->tx_port);
  return sendto(l->udp, d, n, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a) == (ssize_t)n ? 0 : -1;
}

/* the beacon goes to the interface's broadcast address (and to each known peer directly, in case broadcast is
 * filtered) */
static inline int mdj_link_tx_beacon(mdj_link_t *l, const mdj_beacon_t *b) {
  uint8_t o[MDJ_LINK_BEACON_LEN];
  mdj_link_beacon_encode(b, o);
  int r = mdj_link_sendto(l, l->port.bcast, o, sizeof o);
  for (int i = 0; i < l->npeers; i++)
    if (l->peers[i].ip != l->port.bcast)
      mdj_link_sendto(l, l->peers[i].ip, o, sizeof o);
  return r;
}

/* once a pass: the port looked at, and an MDJ forgotten whose beacon has not come for MDJ_LINK_PEER_GONE_US */
static inline void mdj_link_tick(mdj_link_t *l, int64_t now_us) {
  mdj_link_ifcheck(l, now_us);
  for (int i = 0; i < l->npeers;) {
    if (now_us - l->peers[i].seen_us > MDJ_LINK_PEER_GONE_US)
      l->peers[i] = l->peers[--l->npeers];
    else
      i++;
  }
}

/* one datagram, if any: 1 = a beacon decoded into *b; 0 = nothing, or dealt with here: a PING, "MDJP" id t0(8), which
 * gets its PONG, "MDJQ" id t0(8) and 0, for it was not held up */
static inline int mdj_link_rx(mdj_link_t *l, mdj_beacon_t *b, int64_t now_us) {
  if (l->udp < 0)
    return 0;
  uint8_t p[256];
  struct sockaddr_in from;
  socklen_t fl = sizeof from;
  ssize_t n = recvfrom(l->udp, p, sizeof p, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
  if (n < 4)
    return 0;
  uint32_t ip = ntohl(from.sin_addr.s_addr);
  if (!memcmp(p, "MDJP", 4) && n >= 16) {
    if (mdj_le32(p + 4) == l->my_id)
      return 0;
    uint8_t o[20];
    memcpy(o, "MDJQ", 4);
    mdj_put_le32(o + 4, l->my_id);
    memcpy(o + 8, p + 8, 8);
    mdj_put_le32(o + 16, 0);
    mdj_link_sendto(l, ip, o, sizeof o);
    return 0;
  }
  if (mdj_link_beacon_decode(p, (int)n, b) != 0)
    return 0;
  if (b->id == l->my_id) {
    /* our own id from an address that is not ours: another unit has it too, so we take another */
    if (ip != l->port.my_ip && !mdj_port_own(&l->port, ip) && l->port.my_ip && l->port.addr_ours) {
      l->my_id = mdj_link_id_of_mac(l->port.mac) ^ 0x5bd1e995u;
    }
    return 0;
  }
  b->ip = ip;
  mdj_link_peer_t *pe = mdj_link_peer(l, ip, 1);
  pe->id = b->id;
  pe->seen_us = now_us;
  pe->num = b->num;
  pe->serving = b->serving;
  pe->has_track = b->has_track;
  pe->key = b->key;
  pe->key_shift = b->key_shift;
  memcpy(pe->name, b->name, sizeof pe->name);
  return 1;
}

/* ---- the file service: server ---- */
/* (line: a verb and the longest path the system opens) */
typedef struct {
  int fd, file;
  int64_t size;
  char line[PATH_MAX + 16];
  int ll;
  int64_t last_us;
} mdj_link_conn_t;

/* a ".." path COMPONENT (a name with dots in it, such as "a..b", is fine: realpath and the subtree rule below judge
 * where it really is) */
static inline int mdj_link_dotdot(const char *p) {
  for (;;) {
    const char *e = strchr(p, '/');
    size_t k = e ? (size_t)(e - p) : strlen(p);
    if (k == 2 && p[0] == '.' && p[1] == '.')
      return 1;
    if (!e)
      return 0;
    p = e + 1;
  }
}

/* a request path -> an absolute path under the root, or NULL (".." / absolute / escaping through a link / too long) */
static inline const char *mdj_link_resolve(mdj_link_t *l, const char *req, char *out, size_t cap) {
  if (!req[0] || req[0] == '/' || mdj_link_dotdot(req) || strlen(req) >= PATH_MAX)
    return 0;
  char joined[PATH_MAX + 512];
  int jl = snprintf(joined, sizeof joined, "%s/%s", l->root_real, req);
  if (jl < 0 || jl >= (int)sizeof joined)
    return 0;
  if (!realpath(joined, out))
    return 0;
  size_t rl = strlen(l->root_real);
  if (strncmp(out, l->root_real, rl) || (out[rl] != '/' && out[rl] != 0))
    return 0;
  /* where it REALLY is, links resolved: only the music and its analysis */
  const char *rel = out + rl;
  while (*rel == '/')
    rel++;
  if (strncasecmp(rel, "Contents/", 9) && strncasecmp(rel, "PIONEER/", 8))
    return 0;
  (void)cap;
  return out;
}

__attribute__((noinline, unused)) static void mdj_link_conn_close(mdj_link_conn_t *c) {
  if (c->file >= 0)
    close(c->file);
  if (c->fd >= 0)
    close(c->fd);
  c->fd = -1;
  c->file = -1;
}

static inline int mdj_link_serve_line(mdj_link_t *l, mdj_link_conn_t *c, char *line) {
  char resp[128];
  char path[PATH_MAX];
  if (!MDJ_LOAD(l->srv_on)) {
    snprintf(resp, sizeof resp, "ERR no stick\n");
    MDJ_LINK_ADD(l->srv_refused, 1);
    return mdj_net_write_all(c->fd, resp, strlen(resp));
  }
  if (!strncmp(line, "OPEN ", 5) || !strncmp(line, "STAT ", 5)) {
    const char *p = mdj_link_resolve(l, line + 5, path, sizeof path);
    struct stat st;
    if (!p || stat(p, &st) != 0 || !S_ISREG(st.st_mode)) {
      snprintf(resp, sizeof resp, "ERR not found\n");
      MDJ_LINK_ADD(l->srv_refused, 1);
      return mdj_net_write_all(c->fd, resp, strlen(resp));
    }
    if (line[0] == 'O') {
      int fd = open(p, O_RDONLY);
      if (fd < 0) {
        snprintf(resp, sizeof resp, "ERR open\n");
        return mdj_net_write_all(c->fd, resp, strlen(resp));
      }
      if (c->file >= 0)
        close(c->file);
      c->file = fd;
      c->size = (int64_t)st.st_size;
      snprintf(resp, sizeof resp, "OK %lld\n", (long long)st.st_size);
    } else
      snprintf(resp, sizeof resp, "OK %lld %lld\n", (long long)st.st_size, (long long)st.st_mtime);
    MDJ_LINK_ADD(l->srv_reqs, 1);
    return mdj_net_write_all(c->fd, resp, strlen(resp));
  }
  if (!strncmp(line, "READ ", 5)) {
    long long off = -1, len = -1;
    if (sscanf(line + 5, "%lld %lld", &off, &len) != 2 || off < 0 || len < 0 || c->file < 0) {
      snprintf(resp, sizeof resp, "ERR read\n");
      return mdj_net_write_all(c->fd, resp, strlen(resp));
    }
    if (len > MDJ_LINK_MAXREAD)
      len = MDJ_LINK_MAXREAD;
    /* (the server thread is the only caller) */
    static uint8_t *buf = 0;
    if (!buf)
      buf = (uint8_t *)malloc(MDJ_LINK_HDR_ROOM + MDJ_LINK_MAXREAD);
    if (!buf)
      return -1;
    ssize_t got = len ? pread(c->file, buf + MDJ_LINK_HDR_ROOM, (size_t)len, (off_t)off) : 0;
    /* a failing stick is an error, never "DATA 0", which reads as the end of the file */
    if (got < 0) {
      snprintf(resp, sizeof resp, "ERR read\n");
      return mdj_net_write_all(c->fd, resp, strlen(resp));
    }
    int hl = snprintf(resp, sizeof resp, "DATA %u\n", (unsigned)got);
    /* a client that does not read stalls this thread at most that long */
    int64_t until = mdj_net_until((uint64_t)got);
    /* the reply's line and the bytes behind it go out in one write, the line put right before the bytes. In two, the
     * last of the bytes would wait until the client has acknowledged the line: about 40 ms a READ, measured on loopback
     * (Nagle's algorithm and the delayed ACK). DECISIONS Q291 */
    memcpy(buf + MDJ_LINK_HDR_ROOM - hl, resp, (size_t)hl);
    if (mdj_net_write_all_by(c->fd, buf + MDJ_LINK_HDR_ROOM - hl, (size_t)hl + (size_t)got, until))
      return -1;
    MDJ_LINK_ADD(l->srv_reqs, 1);
    MDJ_LINK_ADD(l->srv_bytes_k, (uint32_t)(got / 1024));
    return 0;
  }
  snprintf(resp, sizeof resp, "ERR request\n");
  return mdj_net_write_all(c->fd, resp, strlen(resp));
}

static void *mdj_link_server(void *arg) {
  mdj_link_t *l = arg;
  mdj_link_conn_t c[MDJ_LINK_CONNS];
  for (int i = 0; i < MDJ_LINK_CONNS; i++) {
    c[i].fd = -1;
    c[i].file = -1;
    c[i].ll = 0;
  }
  while (MDJ_LOAD(l->srv_run)) {
    struct pollfd pf[MDJ_LINK_CONNS + 1] = {{l->lfd, POLLIN, 0}};
    int n = 1;
    for (int i = 0; i < MDJ_LINK_CONNS; i++)
      if (c[i].fd >= 0) {
        pf[n].fd = c[i].fd;
        pf[n].events = POLLIN;
        n++;
      }
    int r = poll(pf, (nfds_t)n, 200);
    int64_t now = mdj_now_us();
    if (r < 0 && errno != EINTR)
      break;
    int j = 1;
    for (int i = 0; i < MDJ_LINK_CONNS; i++) {
      if (c[i].fd < 0)
        continue;
      int ev = pf[j++].revents;
      if (ev & (POLLIN | POLLHUP | POLLERR)) {
        ssize_t g = read(c[i].fd, c[i].line + c[i].ll, sizeof c[i].line - 1 - (size_t)c[i].ll);
        if (g < 0 && (errno == EAGAIN || errno == EINTR))
          continue;
        if (g <= 0) {
          mdj_link_conn_close(&c[i]);
          continue;
        }
        c[i].ll += (int)g;
        c[i].last_us = now;
        for (;;) {
          char *nl = memchr(c[i].line, '\n', (size_t)c[i].ll);
          if (!nl) {
            if (c[i].ll >= (int)sizeof c[i].line - 1) {
              mdj_link_conn_close(&c[i]);
            }
            break;
          }
          *nl = 0;
          if (nl > c[i].line && nl[-1] == '\r')
            nl[-1] = 0;
          int rr = mdj_link_serve_line(l, &c[i], c[i].line);
          int used = (int)(nl - c[i].line) + 1;
          memmove(c[i].line, c[i].line + used, (size_t)(c[i].ll - used));
          c[i].ll -= used;
          if (rr < 0) {
            mdj_link_conn_close(&c[i]);
            break;
          }
        }
      } else if (now - c[i].last_us > (int64_t)MDJ_LINK_IDLE_S * 1000000)
        mdj_link_conn_close(&c[i]);
    }
    /* a new connection last: one that the client has closed has given its place back by now. Taken first, a file's
     * connection that comes right after another's end could find the four places taken, and the load over LINK that it
     * is for would fail */
    if (r > 0 && (pf[0].revents & POLLIN)) {
      int fd = accept(l->lfd, 0, 0);
      if (fd >= 0) {
        int k = -1;
        for (int i = 0; i < MDJ_LINK_CONNS; i++)
          if (c[i].fd < 0) {
            k = i;
            break;
          }
        if (k < 0) {
          close(fd);
          MDJ_LINK_ADD(l->srv_refused, 1);
        } else {
          /* non-blocking: every write has a deadline */
          mdj_net_nowait(fd);
          c[k].fd = fd;
          c[k].file = -1;
          c[k].ll = 0;
          c[k].last_us = now;
          MDJ_LINK_ADD(l->srv_conns, 1);
        }
      }
    }
  }
  for (int i = 0; i < MDJ_LINK_CONNS; i++)
    mdj_link_conn_close(&c[i]);
  return 0;
}

/* start serving `root` (the stick's mount directory) on tcp_port; srv_on says whether requests are answered (the stick
 * is in) */
static inline int mdj_link_serve_start(mdj_link_t *l, const char *root) {
  char real[PATH_MAX];
  const char *dir = realpath(root, real) ? real : root;
  const size_t n = strlen(dir);
  if (n >= sizeof l->root_real) { /* (longer than any name the player gives the stick's folder) */
    errno = ENAMETOOLONG;
    return -1;
  }
  memcpy(l->root_real, dir, n + 1);
  l->lfd = socket(AF_INET, SOCK_STREAM, 0);
  if (l->lfd < 0)
    return -1;
  int one = 1;
  setsockopt(l->lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  struct sockaddr_in a = mdj_net_addr(INADDR_ANY, l->tcp_port);
  if (bind(l->lfd, (struct sockaddr *)&a, sizeof a) < 0 || listen(l->lfd, 4) < 0) {
    close(l->lfd);
    l->lfd = -1;
    return -1;
  }
  mdj_net_nowait(l->lfd);
  MDJ_STORE(l->srv_run, 1);
  int tr = mdj_thread_start(&l->srv_th, mdj_link_server, l);
  if (tr) {
    MDJ_STORE(l->srv_run, 0);
    close(l->lfd);
    l->lfd = -1;
    errno = tr;
    return -1;
  }
  return 0;
}

/* the stick came or went: answer requests or ERR (root_real was fixed at the start) */
static inline void mdj_link_serve_on(mdj_link_t *l, int on) {
  if (on && !l->root_real[0])
    return;
  MDJ_STORE(l->srv_on, on ? 1 : 0);
}

/* ---- the file service: client (a FILE* over TCP) ---- */
/* retry_at/backoff: no reconnect storm while the peer refuses */
typedef struct {
  int fd;
  uint32_t ip;
  uint16_t port;
  char path[PATH_MAX];
  int64_t size, pos;
  uint8_t *cache;
  int64_t coff;
  int clen;
  int fails;
  int64_t retry_at_us;
  int backoff_ms;
} mdj_link_file_t;

/* the peer mdj_fopen("/@link/...") talks to (the app sets it) */
static uint32_t mdj_link_client_ip = 0;
static uint16_t mdj_link_client_port = MDJ_LINK_TCP;
/* called before each request the client makes (a file's OPEN, each READ), on whichever thread reads. Where the main
 * loop itself waits for a load from the other player's stick, the player keeps its LINK beacons and Pro DJ Link going
 * from there (app_link_wait). Such a load reads a whole MP3 for its frame index, seconds on the unit, and the units
 * would lose each other meanwhile. 0: nothing */
static void (*mdj_link_wait_hook)(void) = 0;

/* a connection to the peer, the request `verb path` on it and its reply's line: the socket, or -1 and ETIMEDOUT for no
 * answer (no connection within 2 s, the request not taken, no line within its deadline). Every wait is cut at `until`
 * where that is not 0 (mdj_link_get). A file service has four places, and turns a connection away by closing it at
 * once. It is then asked once more, 10 ms later: the next file's connection can come before the last one's place is
 * free, though the other player is there and well */
__attribute__((noinline, unused)) static int mdj_link_ask(uint32_t ip, uint16_t port, const char *verb,
                                                          const char *path, char *line, size_t cap, int64_t until) {
  char req[PATH_MAX + 16];
  int n = snprintf(req, sizeof req, "%s %s\n", verb, path);
  for (int k = 0; k < 2 && n < (int)sizeof req; k++) {
    int64_t left = until ? until - mdj_now_us() : 2000000;
    if (left <= 0)
      break;
    if (k)
      usleep(10000);
    int fd = mdj_net_connect(ip, port, (int)((left + 999) / 1000));
    if (fd < 0)
      break;
    int r = mdj_net_write_all_by(fd, req, (size_t)n, until ? until : mdj_net_until((uint64_t)n))
                ? -2
                : mdj_net_read_line(fd, line, cap, until ? until : mdj_net_until(0));
    if (!r)
      return fd;
    close(fd);
    if (r != -2)
      break;
  }
  errno = ETIMEDOUT;
  return -1;
}

/* (re)open the connection and the file on the peer: 0 ok (size known), -1. errno says which: ETIMEDOUT, no answer (no
 * connection, the request not taken, no reply line by its deadline); ENOENT, an answer that is not OK (the file is not
 * there, its stick is out, a size the readers cannot hold). By that the player's loader fails a load from a peer that
 * does not answer, instead of loading it cut short */
static inline int mdj_link_file_connect(mdj_link_file_t *f) {
  if (f->fd >= 0) {
    close(f->fd);
    f->fd = -1;
  }
  if (mdj_link_wait_hook)
    mdj_link_wait_hook();
  char line[64];
  long long sz;
  int fd = mdj_link_ask(f->ip, f->port, "OPEN", f->path, line, sizeof line, 0);
  if (fd < 0)
    return -1;
  /* a size the readers take, or nothing */
  if (sscanf(line, "OK %lld", &sz) != 1 || sz < 0 || sz > (long long)MDJ_FILE_MAX) {
    close(fd);
    errno = ENOENT;
    return -1;
  }
  f->fd = fd;
  f->size = sz;
  return 0;
}

/* fetch [off, off+len) into buf through one READ; returns bytes, 0 at EOF, -1 on a broken connection (after one
 * reconnect) */
static inline int64_t mdj_link_file_fetch(mdj_link_file_t *f, int64_t off, uint8_t *buf, uint32_t len) {
  /* backing off: the decoder retries every few ms, the peer is not asked */
  int64_t now = mdj_now_us();
  if (now < f->retry_at_us)
    return -1;
  for (int attempt = 0; attempt < 2; attempt++) {
    if (f->fd < 0 && mdj_link_file_connect(f))
      continue;
    if (mdj_link_wait_hook)
      mdj_link_wait_hook();
    /* (long long: a count past 2^32 is no small one on the unit) */
    char req[64];
    int n = snprintf(req, sizeof req, "READ %lld %u\n", (long long)off, len);
    char line[64];
    long long got;
    int64_t until = mdj_net_until(len);
    if (mdj_net_write_all(f->fd, req, (size_t)n) == 0 && mdj_net_read_line(f->fd, line, sizeof line, until) == 0 &&
        sscanf(line, "DATA %lld", &got) == 1 && got >= 0 && got <= len &&
        (got == 0 || mdj_net_read_all(f->fd, buf, (size_t)got, until) == 0)) {
      f->backoff_ms = 0;
      return got;
    }
    close(f->fd);
    f->fd = -1;
    f->fails++;
  }
  /* 50 ms, doubling, at most 1 s */
  f->backoff_ms = f->backoff_ms ? (f->backoff_ms * 2 > 1000 ? 1000 : f->backoff_ms * 2) : 50;
  f->retry_at_us = mdj_now_us() + (int64_t)f->backoff_ms * 1000;
  return -1;
}

static ssize_t mdj_link_cookie_read(void *ck, char *buf, size_t n) {
  mdj_link_file_t *f = ck;
  size_t done = 0;
  while (done < n) {
    if (f->pos >= f->size)
      break;
    if (f->cache && f->pos >= f->coff && f->pos < f->coff + f->clen) {
      size_t k = (size_t)(f->coff + f->clen - f->pos);
      if (k > n - done)
        k = n - done;
      memcpy(buf + done, f->cache + (f->pos - f->coff), k);
      f->pos += (int64_t)k;
      done += k;
      continue;
    }
    uint64_t want = n - done;
    if (want < MDJ_LINK_CACHE)
      want = MDJ_LINK_CACHE;
    if (want > (uint64_t)(f->size - f->pos))
      want = (uint64_t)(f->size - f->pos);
    if (want <= MDJ_LINK_CACHE) {
      int64_t got = mdj_link_file_fetch(f, f->pos, f->cache, (uint32_t)want);
      if (got <= 0) {
        if (!done) {
          if (got < 0)
            errno = EIO;
          return got < 0 ? -1 : 0;
        }
        break;
      }
      f->coff = f->pos;
      f->clen = (int)got;
    } else {
      /* a big read goes straight through (one that fails: EIO) */
      int64_t got = mdj_link_file_fetch(f, f->pos, (uint8_t *)buf + done,
                                        want > MDJ_LINK_MAXREAD ? MDJ_LINK_MAXREAD : (uint32_t)want);
      if (got <= 0) {
        if (!done) {
          if (got < 0)
            errno = EIO;
          return got < 0 ? -1 : 0;
        }
        break;
      }
      f->pos += got;
      done += (size_t)got;
    }
  }
  return (ssize_t)done;
}

static int mdj_link_cookie_seek(void *ck, off_t *off, int whence) {
  mdj_link_file_t *f = ck;
  int64_t to = whence == SEEK_SET ? *off : whence == SEEK_CUR ? f->pos + *off : f->size + *off;
  if (to < 0)
    return -1;
  f->pos = to;
  *off = to;
  return 0;
}

static int mdj_link_cookie_close(void *ck) {
  mdj_link_file_t *f = ck;
  if (f->fd >= 0)
    close(f->fd);
  free(f->cache);
  free(f);
  return 0;
}

/* a FILE* on a file of the peer's stick (read-only, no buffering beyond the 64 KB cache); NULL if the peer is
 * unreachable or the file is not there (errno: mdj_link_file_connect's, ETIMEDOUT or ENOENT, or ENOMEM) */
static inline FILE *mdj_link_fopen(uint32_t ip, uint16_t port, const char *path) {
  mdj_link_file_t *f = (mdj_link_file_t *)calloc(1, sizeof *f);
  if (!f)
    return 0;
  f->fd = -1;
  f->ip = ip;
  f->port = port;
  snprintf(f->path, sizeof f->path, "%s", path);
  f->cache = (uint8_t *)malloc(MDJ_LINK_CACHE);
  if (!f->cache || mdj_link_file_connect(f)) {
    int e = f->cache ? errno : ENOMEM;
    free(f->cache);
    free(f);
    errno = e;
    return 0;
  }
  cookie_io_functions_t io = {mdj_link_cookie_read, 0, mdj_link_cookie_seek, mdj_link_cookie_close};
  FILE *fp = fopencookie(f, "rb", io);
  if (!fp) {
    mdj_link_cookie_close(f);
    return 0;
  }
  setvbuf(fp, 0, _IOFBF, 16384);
  return fp;
}

/* the mdj_fopen() hook: "/@link/<path>" -> the current peer */
static FILE *mdj_link_fopen_hook(const char *path, const char *mode) {
  if (mode[0] != 'r' || !mdj_link_client_ip)
    return 0;
  return mdj_link_fopen(mdj_link_client_ip, mdj_link_client_port, path + MDJ_LINK_PREFIX_LEN);
}

/* STAT a file on the peer: 0 with size/mtime; -1 it answered otherwise (ERR, a reply it cannot read); -2 no answer at
 * all, no connection or no reply line by its deadline. (Only no answer makes a silent player LINK LOST) */
static inline int mdj_link_stat(uint32_t ip, uint16_t port, const char *path, int64_t *size, int64_t *mtime) {
  char line[96];
  long long sz, mt;
  int fd = mdj_link_ask(ip, port, "STAT", path, line, sizeof line, 0), r = -1;
  if (fd < 0)
    return -2;
  if (sscanf(line, "OK %lld %lld", &sz, &mt) == 2 && sz >= 0 && sz <= (long long)MDJ_FILE_MAX) {
    *size = sz;
    *mtime = mt;
    r = 0;
  }
  close(fd);
  return r;
}

/* a small file of the peer's stick read into memory, with every wait cut at `until` (mdj_now_us's clock): one
 * connection, its OPEN, READs of at most MDJ_LINK_MAXREAD, each with the client's own deadline or `until`, whichever
 * comes first. It is for the browser's covers over LINK, which the main loop fetches: through mdj_fopen, with 2 s for a
 * connection and 1 s for a reply, a peer that takes the connection and does not answer would hold the screen, the keys
 * and the network for 2 s a row. The bytes (malloc'd; *n their count), or 0: not there, empty, bigger than max (errno
 * ENOENT), no answer by `until` (ETIMEDOUT), no memory (ENOMEM). No shared state: any thread. DECISIONS Q289 */
__attribute__((noinline, unused)) static uint8_t *mdj_link_get(uint32_t ip, uint16_t port, const char *path,
                                                               uint64_t max, int64_t until, uint64_t *n) {
  char req[64], line[64];
  long long sz = 0;
  uint8_t *d = 0;
  int fd = mdj_link_ask(ip, port, "OPEN", path, line, sizeof line, until), e = ENOENT;
  if (fd < 0)
    return 0;
  if (sscanf(line, "OK %lld", &sz) == 1 && sz > 0 && (uint64_t)sz <= max) {
    e = ENOMEM;
    d = (uint8_t *)malloc((size_t)sz);
    uint32_t off = 0;
    while (d && off < (uint64_t)sz) {
      uint32_t want = (uint64_t)sz - off > MDJ_LINK_MAXREAD ? MDJ_LINK_MAXREAD : (uint32_t)((uint64_t)sz - off);
      long long got = -1;
      int64_t u = mdj_net_until(want);
      if (u > until)
        u = until;
      e = ETIMEDOUT;
      int k = snprintf(req, sizeof req, "READ %u %u\n", off, want);
      if (mdj_net_write_all_by(fd, req, (size_t)k, u) || mdj_net_read_line(fd, line, sizeof line, u) ||
          sscanf(line, "DATA %lld", &got) != 1 || got <= 0 || got > want ||
          mdj_net_read_all(fd, d + off, (size_t)got, u)) {
        free(d);
        d = 0;
        break;
      }
      off += (uint32_t)got;
    }
  }
  close(fd);
  if (!d) {
    errno = e;
    return 0;
  }
  *n = (uint64_t)sz;
  return d;
}

/* copy a file of the peer's stick to a local path (the export.pdb goes to RAM, /tmp on the box, before the library
 * parser reads it); bytes, or -1. max (0: none): a bigger file is refused before a byte is copied, and the copy stops
 * there should it grow. cancel (may be 0): another thread sets it to stop the copy between chunks; a request in flight
 * ends by its deadline. Runs on the player's LINK job thread: no shared state here. */
static inline int64_t mdj_link_fetch(uint32_t ip, uint16_t port, const char *path, const char *local, uint64_t max,
                                     int *cancel) {
  FILE *in = mdj_link_fopen(ip, port, path);
  if (!in)
    return -1;
  if (cancel && MDJ_LOAD(*cancel)) {
    fclose(in);
    return -1;
  }
  /* the size the OPEN answered (no network) */
  uint64_t want;
  if (!mdj_file_len(in, &want) || (max && want > max) || !mdj_file_at(in, 0)) {
    fclose(in);
    return -1;
  }
  /* a fresh file: never written through a stale one or a planted link */
  unlink(local);
  int ofd = open(local, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  FILE *out = ofd >= 0 ? fdopen(ofd, "wb") : 0;
  if (!out) {
    if (ofd >= 0)
      close(ofd);
    fclose(in);
    return -1;
  }
  uint8_t *buf = (uint8_t *)malloc(MDJ_LINK_CACHE);
  if (!buf) {
    fclose(in);
    fclose(out);
    unlink(local);
    return -1;
  }
  uint64_t total = 0;
  int bad = 0;
  int64_t until = mdj_now_us() + 30000000; /* a peer that trickles is given 30 s for the whole file */
  for (;;) {
    if (cancel && MDJ_LOAD(*cancel)) {
      bad = 1;
      break;
    }
    size_t g = fread(buf, 1, MDJ_LINK_CACHE, in);
    if (!g) {
      if (ferror(in))
        bad = 1;
      break;
    }
    if (fwrite(buf, 1, g, out) != g) {
      bad = 1;
      break;
    }
    total += g;
    if (mdj_now_us() > until || (max && total > max)) {
      bad = 1;
      break;
    }
  }
  /* all of it or nothing: a copy cut short by the peer (its stick pulled mid-fetch) is not a library */
  free(buf);
  fclose(in);
  if (fclose(out) != 0)
    bad = 1;
  if (total != want)
    bad = 1;
  if (bad) {
    unlink(local);
    return -1;
  }
  return (int64_t)total;
}
#endif
