/* mdj_net.h — the network for whoever needs it: the port with its address, and a TCP connection on which every wait has
 * a deadline.
 *
 * The port (mdj_port_t). The LINK port's LAN9500 is usb0, which the stock udev rule renames eth0. The checker loads its
 * driver before the player starts. With MDJ_NET on the stick, mdj_netd runs udhcpc and zcip on it. Without, nobody
 * configures it, and the player does (mdj_port_check, every 2 s):
 *   - It takes the first eth or usb interface in /sys/class/net and brings it UP.
 *   - An interface that still has no address after 3 s gets a link-local one made of its MAC (169.254.x.y/16). That is
 *     what zcip would pick first, less the ARP probe: two units whose MACs agree in their last two bytes would have the
 *     same address, and nothing here would see it.
 *   - An address that someone else set (DHCP from netd, a static one) is left alone and used.
 * All of it is SIOC ioctls on a UDP socket: runtime state, nothing persistent, and nothing is written under /sys or
 * /proc.
 *
 * The connection. Whoever talks over one says until when it may take (mdj_net_until), and gives that to each write and
 * read. A peer that trickles its bytes or says nothing so costs a second or two, never hours. They wait for the
 * network, so nothing here is for the audio thread. FINDINGS Addendum 53 */
#ifndef MDJ_NET_H
#define MDJ_NET_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <net/if.h>
#include "mdj_now.h" /* mdj_now_us */

#define MDJ_PORT_OWN    8 /* the unit's own addresses kept (mdj_port_check) */
/* a request or a reply must move its bytes at least this fast, plus 1 s: a peer that trickles fails the request instead
 * of holding the caller (an MP3 needs 40 KB/s) */
#define MDJ_NET_MIN_BPS (128 * 1024)

/* the port. One thread looks at it (mdj_port_check) and reads it: the main loop */
typedef struct {
  char ifname[IFNAMSIZ];
  uint32_t my_ip, bcast;
  uint8_t mac[6];
  int have_mac;
  /* every IPv4 address of the unit but loopback: a datagram from one is ours */
  uint32_t own[MDJ_PORT_OWN];
  int nown;
  int64_t if_first_seen_us, next_if_us;
  int if_up, addr_ours;
  /* /sys/class/net, or a test directory; no_ifconfig: read the interface, never change it (tests, the --net sim) */
  const char *sysnet;
  int no_ifconfig;
} mdj_port_t;

/* an address of the network, as the kernel takes it; ip (INADDR_ANY: each of ours) and port as we write them */
__attribute__((noinline, unused)) static struct sockaddr_in mdj_net_addr(uint32_t ip, uint16_t port) {
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(ip);
  a.sin_port = htons(port);
  return a;
}

/* no call on this socket or pipe waits any more */
__attribute__((noinline, unused)) static void mdj_net_nowait(int fd) {
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

/* ---- the port ---- */
/* the first of the unit's network interfaces, by name: 1, or 0 for none */
static inline int mdj_port_find(mdj_port_t *p) {
  DIR *d = opendir(p->sysnet ? p->sysnet : "/sys/class/net");
  if (!d)
    return 0;
  struct dirent *e;
  char best[IFNAMSIZ] = "";
  while ((e = readdir(d))) {
    const char *n = e->d_name;
    if (strncmp(n, "eth", 3) && strncmp(n, "usb", 3))
      continue;
    if (strlen(n) >= IFNAMSIZ)
      continue;
    /* the lowest name: eth0 before eth1, usb0 (shorter than IFNAMSIZ: checked above) */
    if (!best[0] || strcmp(n, best) < 0)
      memcpy(best, n, strlen(n) + 1);
  }
  closedir(d);
  if (!best[0])
    return 0;
  snprintf(p->ifname, sizeof p->ifname, "%s", best);
  return 1;
}

/* looks at the interface and sets it up, every 2 s. sock: any socket, for the kernel is asked through one (-1: only the
 * interface is looked for) */
static inline void mdj_port_check(mdj_port_t *p, int sock, int64_t now_us) {
  if (now_us < p->next_if_us)
    return;
  p->next_if_us = now_us + 2000000;
  if (!p->ifname[0] && !mdj_port_find(p))
    return;
  if (!p->if_first_seen_us)
    p->if_first_seen_us = now_us;
  if (sock < 0)
    return;
  struct ifreq r;
  memset(&r, 0, sizeof r);
  snprintf(r.ifr_name, IFNAMSIZ, "%s", p->ifname);
  if (!p->have_mac && ioctl(sock, SIOCGIFHWADDR, &r) == 0) {
    memcpy(p->mac, r.ifr_hwaddr.sa_data, 6);
    p->have_mac = 1;
  }
  if (ioctl(sock, SIOCGIFFLAGS, &r) == 0) {
    p->if_up = (r.ifr_flags & IFF_UP) != 0;
    if (!p->if_up && !p->no_ifconfig) {
      r.ifr_flags |= IFF_UP | IFF_RUNNING;
      if (ioctl(sock, SIOCSIFFLAGS, &r) == 0)
        p->if_up = 1;
    }
  }
  memset(&r, 0, sizeof r);
  snprintf(r.ifr_name, IFNAMSIZ, "%s", p->ifname);
  /* which of the interface's addresses. It can have two: a DHCP lease and zcip's 169.254/16, which the stock
   * /zcip.script adds with `ip address add ... scope link`, so that the kernel lists it first and SIOCGIFADDR would
   * give that one. The address in use is kept while it is configured: Pro DJ Link knows a device by one address, and a
   * new one restarts the claim. When it is gone (udhcpc's script puts another in its place), a DHCP or static address
   * goes before a link-local one, which the devices of a DHCP network do not hear. SIOCGIFCONF lists every address in
   * the kernel's order. Each of the unit's but loopback goes into own[], for a datagram from any of them is ours.
   * Without the list: the first address. FINDINGS Addendum 60 */
  uint32_t pick = 0, ll = 0;
  int keep = 0, n = -1;
  p->nown = 0;
  {
    struct ifreq q[16];
    struct ifconf c;
    memset(&c, 0, sizeof c);
    c.ifc_len = (int)sizeof q;
    c.ifc_req = q;
    if (ioctl(sock, SIOCGIFCONF, &c) == 0)
      n = c.ifc_len / (int)sizeof q[0];
    for (int i = 0; i < n; i++) {
      const struct sockaddr_in *sa = (const struct sockaddr_in *)&q[i].ifr_addr;
      uint32_t ip = ntohl(sa->sin_addr.s_addr);
      if (sa->sin_family != AF_INET || !ip || (ip >> 24) == 127)
        continue;
      if (p->nown < MDJ_PORT_OWN)
        p->own[p->nown++] = ip;
      /* (another interface, or an alias with a label of its own) */
      if (strncmp(q[i].ifr_name, p->ifname, IFNAMSIZ))
        continue;
      if (ip == p->my_ip)
        keep = 1;
      if ((ip >> 16) == 0xa9feu) {
        if (!ll)
          ll = ip;
      } else if (!pick)
        pick = ip;
    }
  }
  if (n < 0) {
    if (ioctl(sock, SIOCGIFADDR, &r) == 0)
      pick = ntohl(((struct sockaddr_in *)&r.ifr_addr)->sin_addr.s_addr);
  } else if (keep)
    pick = p->my_ip;
  else if (!pick)
    pick = ll;
  if (pick)
    p->my_ip = pick;
  else {
    p->my_ip = 0;
    if (!p->no_ifconfig && p->have_mac && now_us - p->if_first_seen_us > 3000000) {
      /* nobody gave it an address in 3 s: link-local from the MAC (never in tests: no_ifconfig reads only) */
      uint8_t a = p->mac[4], b = p->mac[5];
      if (a == 0)
        a = 1;
      if (a == 255)
        a = 254;
      if (b == 0)
        b = 1;
      if (b == 255)
        b = 254;
      struct sockaddr_in *sa = (struct sockaddr_in *)&r.ifr_addr;
      memset(sa, 0, sizeof *sa);
      sa->sin_family = AF_INET;
      sa->sin_addr.s_addr = htonl(0xa9fe0000u | ((uint32_t)a << 8) | b);
      if (ioctl(sock, SIOCSIFADDR, &r) == 0) {
        p->addr_ours = 1;
        p->my_ip = 0xa9fe0000u | ((uint32_t)a << 8) | b;
        sa->sin_addr.s_addr = htonl(0xffff0000u);
        ioctl(sock, SIOCSIFNETMASK, &r);
        sa->sin_addr.s_addr = htonl(0xa9feffffu);
        ioctl(sock, SIOCSIFBRDADDR, &r);
      }
    }
  }
  memset(&r, 0, sizeof r);
  snprintf(r.ifr_name, IFNAMSIZ, "%s", p->ifname);
  /* the broadcast of the address in use (given an address, the kernel matches it: devinet_ioctl) */
  ((struct sockaddr_in *)&r.ifr_addr)->sin_family = AF_INET;
  ((struct sockaddr_in *)&r.ifr_addr)->sin_addr.s_addr = htonl(p->my_ip);
  if (p->my_ip && ioctl(sock, SIOCGIFBRDADDR, &r) == 0)
    p->bcast = ntohl(((struct sockaddr_in *)&r.ifr_broadaddr)->sin_addr.s_addr);
  if (!p->bcast)
    p->bcast = 0xffffffffu;
}

/* a datagram from this address is ours (any address of the box, as the last mdj_port_check listed them) */
static inline int mdj_port_own(const mdj_port_t *p, uint32_t ip) {
  for (int i = 0; i < p->nown; i++)
    if (p->own[i] == ip)
      return 1;
  return 0;
}

/* ---- a connection with a deadline ---- */
/* the deadline of one request or reply moving len bytes: 1 s plus the bytes at MDJ_NET_MIN_BPS */
__attribute__((noinline, unused)) static int64_t mdj_net_until(uint64_t len) {
  return mdj_now_us() + 1000000 + (int64_t)(len * 1000000 / MDJ_NET_MIN_BPS);
}

/* wait for fd to be readable (POLLIN) or writable (POLLOUT) until `until`: 1 ready, 0 too late, -1 error */
__attribute__((noinline, unused)) static int mdj_net_wait(int fd, short ev, int64_t until) {
  for (;;) {
    int64_t left = until - mdj_now_us();
    if (left <= 0)
      return 0;
    struct pollfd q = {fd, ev, 0};
    int r = poll(&q, 1, (int)((left + 999) / 1000));
    if (r < 0 && errno == EINTR)
      continue;
    return r < 0 ? -1 : r > 0 ? 1 : 0;
  }
}

/* write all of it by `until` (0: no deadline); MSG_NOSIGNAL: a peer that hung up is an error, never a SIGPIPE */
__attribute__((noinline, unused)) static int mdj_net_write_all_by(int fd, const void *d, size_t n, int64_t until) {
  const uint8_t *p = d;
  while (n) {
    ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
    if (w < 0) {
      if (errno == EINTR)
        continue;
      if ((errno == EAGAIN || errno == EWOULDBLOCK) && until && mdj_net_wait(fd, POLLOUT, until) == 1)
        continue;
      return -1;
    }
    p += w;
    n -= (size_t)w;
  }
  return 0;
}

__attribute__((noinline, unused)) static int mdj_net_write_all(int fd, const void *d, size_t n) {
  return mdj_net_write_all_by(fd, d, n, mdj_net_until(n));
}

/* a connection to port `port` of `ip`, made within timeout_ms: the socket, or -1 */
static inline int mdj_net_connect(uint32_t ip, uint16_t port, int timeout_ms) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  mdj_net_nowait(fd);
  struct sockaddr_in a = mdj_net_addr(ip, port);
  int r = connect(fd, (struct sockaddr *)&a, sizeof a);
  if (r < 0 && errno != EINPROGRESS) {
    close(fd);
    return -1;
  }
  if (r < 0) {
    struct pollfd p = {fd, POLLOUT, 0};
    if (poll(&p, 1, timeout_ms) <= 0) {
      close(fd);
      return -1;
    }
    int err = 0;
    socklen_t el = sizeof err;
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) || err) {
      close(fd);
      return -1;
    }
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
  /* 2 s without a byte = broken */
  struct timeval tv = {2, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  return fd;
}

/* reads with the request's deadline (a byte every 1.9 s would otherwise keep a 2-s socket timeout happy for hours). A
 * line: 0; -1, none by then, or too long; -2, the peer closed the connection */
__attribute__((noinline, unused)) static int mdj_net_read_line(int fd, char *line, size_t cap, int64_t until) {
  size_t n = 0;
  while (n + 1 < cap) {
    char ch;
    if (mdj_net_wait(fd, POLLIN, until) != 1)
      return -1;
    ssize_t g = read(fd, &ch, 1);
    if (g < 0 && errno == EINTR)
      continue;
    if (g <= 0)
      return -2;
    if (ch == '\n') {
      line[n] = 0;
      return 0;
    }
    line[n++] = ch;
  }
  return -1;
}

static inline int mdj_net_read_all(int fd, void *d, size_t n, int64_t until) {
  uint8_t *p = d;
  while (n) {
    if (mdj_net_wait(fd, POLLIN, until) != 1)
      return -1;
    ssize_t g = read(fd, p, n);
    if (g <= 0) {
      if (g < 0 && errno == EINTR)
        continue;
      return -1;
    }
    p += g;
    n -= (size_t)g;
  }
  return 0;
}
#endif
