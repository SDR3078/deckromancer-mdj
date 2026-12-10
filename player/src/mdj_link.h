/* mdj_link.h — the LINK port between two players (Addendum 53): the network under BEAT SYNC (mdj_sync.h) and under
 * "play from the other player's stick".
 *
 *   interface   the LINK port's LAN9500 is usb0 (renamed eth0 by the stock udev rule); the checker loads its driver before
 *               the player starts, and with MDJ_NET on the stick mdj_netd runs udhcpc/zcip on it. Without MDJ_NET nobody
 *               configures it, so the player does: every 2 s it looks for an eth or usb interface in /sys/class/net, brings the first one
 *               UP, and if it still has no address after 3 s gives it a link-local one from its MAC (169.254.x.y/16 — what
 *               zcip would pick first, minus the ARP probe: two MACs agreeing in their last two bytes is the one collision,
 *               and a peer beacon from our own address with another id re-derives). An address that someone else set
 *               (DHCP from netd, a static one) is left alone and used. All of it is SIOC ioctls on a UDP socket: runtime
 *               state, nothing persistent, nothing under /sys or /proc is written.
 *   beacons     UDP broadcast on port 7010 (netd owns 7000-7003): a fixed 72-byte little-endian record (mdj_beacon_t, version 2
 *               since Addendum 55) once a second and on each change, plus PING/PONG between players once a second, so each side
 *               knows its one-way delay to the other (RTT/2, smoothed) and places the other MDJ's beats on its own clock that much
 *               earlier. Tempo, phase and the master role travel over Pro DJ Link since Addendum 55 (mdj_prolink.h, mdj_sync.h),
 *               shared with CDJs and mixers; the beacon carries what Pro DJ Link does not: that this is an MDJ, its Pro DJ Link
 *               player number (so the delay and the extras below attach to the right player), whether it serves its stick, and
 *               its track's key and key shift (KEY SYNC between MDJs; a CDJ-3000 sends its key in its status). A version-1 beacon
 *               (Addendum 53, 54) is not understood and counted as bad: both players need Addendum 55 or later.
 *   files       TCP port 7011: a read-only file service over the stick (root = the mount directory), text requests:
 *               OPEN <path> -> OK <size> | ERR <why>;  READ <off> <len> -> DATA <n>\n + n bytes;  STAT <path> -> OK <size> <mtime>.
 *               Paths are relative to the stick, no "..", no leading "/", resolved with realpath and checked to stay under the
 *               root (the stick is FAT, but a test directory could hold a link) AND inside Contents/ or PIONEER/ — what a
 *               player reads from a rekordbox stick. Never a file of the stick's root: MDJ_NET carries the LAN shell's token,
 *               and the keymap, the settings (MDJ/) and the reports are nobody else's business (Addendum 53 review finding 1). At most 4 connections, 256 KB per READ,
 *               a connection that says nothing for 30 s is dropped. One server thread, poll()-driven; the main thread only
 *               starts it and tells it when the stick is gone (it then answers ERR until it is back).
 *               The client side (mdj_link_fopen) is what mdj_fopen() calls for "/@link/..." paths: one TCP connection per
 *               open file, a 64 KB read-ahead cache, transparent reconnect on a broken connection (one retry per call).
 * Everything here runs outside the audio thread; the decoder thread blocks in the client reads like it blocks on USB. */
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
#include <dirent.h>
#include <poll.h>
#include <pthread.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <net/if.h>
#include "mdj_thread.h"
#include <strings.h>
#include "mdj_fopen.h"

#define MDJ_LINK_UDP 7010
#define MDJ_LINK_TCP 7011
#define MDJ_LINK_BEACON_LEN 72
#define MDJ_LINK_MAXREAD (256*1024)
#define MDJ_LINK_CACHE   (64*1024)
#define MDJ_LINK_CONNS 4
#define MDJ_LINK_IDLE_S 30
#define MDJ_LINK_MIN_BPS (128*1024)   /* every request (and every reply the server writes) must move its bytes at least this fast, plus 1 s:
                                       * a peer that trickles fails the request instead of holding the caller (an MP3 needs 40 KB/s) */
#define MDJ_LINK_PEERS 8
#define MDJ_LINK_PEER_GONE_US 10000000   /* an MDJ whose beacon has not been heard for 10 s is forgotten (no more pings to it) */
#define MDJ_LINK_OWN 8                   /* the box's own addresses kept (mdj_link_ifcheck) */

/* the beacon (version 2): who we are among the MDJs, and what Pro DJ Link does not carry */
typedef struct {
  uint32_t id;                   /* from the LINK port's MAC (PING/PONG and our own looped-back beacons are told apart by it) */
  uint8_t num;                   /* our Pro DJ Link player number (0: not claimed yet, or Pro DJ Link off) */
  uint8_t serving, has_track;    /* serving: the file service answers (a stick is in, link_share on) */
  int8_t key, key_shift;         /* the loaded track's key (mdj_keyname.h index, -1 unknown) and its key shift (semitones) */
  uint32_t track_id;
  char name[16];
  uint32_t ip;                   /* (filled on receipt) the sender */
} mdj_beacon_t;
typedef struct { uint32_t ip, id; int32_t delay_us; int64_t ping_t0_us, last_ping_us; int have_delay;
  int64_t seen_us; uint8_t num, serving, has_track; int8_t key, key_shift; char name[16]; } mdj_link_peer_t;   /* seen_us: its last beacon */
typedef struct {
  int udp, lfd; uint16_t udp_port, tcp_port, tx_port;                            /* tx_port: where beacons/pings go (= udp_port; tests run two instances in one process) */
  char ifname[IFNAMSIZ]; uint32_t my_ip, bcast, my_id; uint8_t mac[6]; int have_mac; char name[16];
  uint32_t own[MDJ_LINK_OWN]; int nown;                       /* every IPv4 address of the box but loopback (mdj_link_ifcheck): a datagram from one is ours */
  int64_t if_first_seen_us, next_if_us; int if_up, addr_ours;
  const char*sysnet; int no_ifconfig;                       /* /sys/class/net, or a test directory; no_ifconfig: read the interface, never change it (tests, the --net sim) */
  mdj_link_peer_t peers[MDJ_LINK_PEERS]; int npeers;
  uint32_t tx, rx, bad, pongs;                              /* statistics */
  /* file service */
  /* shared with the server thread, each word with ONE writer, through relaxed atomic loads/stores (plain ldr/str on the ARMv5:
   * no read-modify-write, which that CPU cannot do atomically — Addendum 51): srv_run and srv_on written by the caller, the
   * statistics by the server thread. root/root_real are set before the thread starts and never change. */
  pthread_t srv_th; int srv_run, srv_on; char root[PATH_MAX]; char root_real[PATH_MAX];
  uint32_t srv_reqs, srv_bytes_k, srv_conns, srv_refused;
} mdj_link_t;

#define MDJ_LINK_GET(x)    __atomic_load_n(&(x),__ATOMIC_RELAXED)
#define MDJ_LINK_SET(x,v)  __atomic_store_n(&(x),(v),__ATOMIC_RELAXED)
#define MDJ_LINK_ADD(x,v)  MDJ_LINK_SET(x,MDJ_LINK_GET(x)+(v))   /* single writer: a load and a store, not an atomic RMW */
/* ---- little-endian wire helpers ---- */
static inline void lw32(uint8_t*p,uint32_t v){ p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
static inline uint32_t lr32(const uint8_t*p){ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static inline void lw64(uint8_t*p,int64_t v){ lw32(p,(uint32_t)(uint64_t)v); lw32(p+4,(uint32_t)((uint64_t)v>>32)); }
static inline int64_t lr64(const uint8_t*p){ return (int64_t)(((uint64_t)lr32(p+4)<<32)|lr32(p)); }
/* beacon v2: "MDJB" 2 flags(1 serving, 2 track) num key | id | key_shift pad(3) | track_id | (zero to 44) | name(16) | pad to 72 */
static inline int mdj_link_beacon_encode(const mdj_beacon_t*b,uint8_t*o){
  memset(o,0,MDJ_LINK_BEACON_LEN); memcpy(o,"MDJB",4); o[4]=2; o[5]=(uint8_t)((b->serving?1:0)|(b->has_track?2:0)); o[6]=b->num; o[7]=(uint8_t)b->key;
  lw32(o+8,b->id); o[12]=(uint8_t)b->key_shift; lw32(o+16,b->track_id); memcpy(o+44,b->name,15); return MDJ_LINK_BEACON_LEN;
}
static inline int mdj_link_beacon_decode(const uint8_t*p,int n,mdj_beacon_t*b){
  if(n<MDJ_LINK_BEACON_LEN||memcmp(p,"MDJB",4)||p[4]!=2) return -1; memset(b,0,sizeof *b);
  b->serving=p[5]&1; b->has_track=(p[5]>>1)&1; b->num=p[6]; b->key=(int8_t)p[7]; b->id=lr32(p+8); b->key_shift=(int8_t)p[12]; b->track_id=lr32(p+16);
  memcpy(b->name,p+44,15); b->name[15]=0; for(int i=0;b->name[i];i++) if((unsigned char)b->name[i]<0x20||(unsigned char)b->name[i]>0x7e) b->name[i]='?';   /* (it is shown on screen) */
  if(b->num>0x7f) b->num=0; if(b->key<-1||b->key>23) b->key=-1; if(b->key_shift<-12||b->key_shift>12) b->key_shift=0;
  return 0;
}

/* ---- the interface ---- */
static inline int mdj_link_find_if(mdj_link_t*l){
  DIR*d=opendir(l->sysnet?l->sysnet:"/sys/class/net"); if(!d) return 0; struct dirent*e; char best[IFNAMSIZ]="";
  while((e=readdir(d))){ const char*n=e->d_name; if(strncmp(n,"eth",3)&&strncmp(n,"usb",3)) continue; if(strlen(n)>=IFNAMSIZ) continue;
    if(!best[0]||strcmp(n,best)<0) memcpy(best,n,strlen(n)+1); }              /* the lowest name: eth0 before eth1, usb0 (shorter than IFNAMSIZ: checked above) */
  closedir(d); if(!best[0]) return 0; snprintf(l->ifname,sizeof l->ifname,"%s",best); return 1;
}
static inline uint32_t mdj_link_id_of_mac(const uint8_t*m){ uint32_t h=2166136261u; for(int i=0;i<6;i++){ h^=m[i]; h*=16777619u; } return h?h:1; }
/* read / configure the interface through SIOC ioctls on the UDP socket (all runtime state) */
static inline void mdj_link_ifcheck(mdj_link_t*l,int64_t now_us){
  if(now_us<l->next_if_us) return; l->next_if_us=now_us+2000000;
  if(!l->ifname[0]&&!mdj_link_find_if(l)) return;
  if(!l->if_first_seen_us) l->if_first_seen_us=now_us;
  if(l->udp<0) return; struct ifreq r; memset(&r,0,sizeof r); snprintf(r.ifr_name,IFNAMSIZ,"%s",l->ifname);
  if(!l->have_mac&&ioctl(l->udp,SIOCGIFHWADDR,&r)==0){ memcpy(l->mac,r.ifr_hwaddr.sa_data,6); l->have_mac=1; if(!l->my_id) l->my_id=mdj_link_id_of_mac(l->mac);
    if(!l->name[0]) snprintf(l->name,sizeof l->name,"MDJ %02x%02x",l->mac[4],l->mac[5]); }
  if(ioctl(l->udp,SIOCGIFFLAGS,&r)==0){ l->if_up=(r.ifr_flags&IFF_UP)!=0; if(!l->if_up&&!l->no_ifconfig){ r.ifr_flags|=IFF_UP|IFF_RUNNING; if(ioctl(l->udp,SIOCSIFFLAGS,&r)==0) l->if_up=1; } }
  memset(&r,0,sizeof r); snprintf(r.ifr_name,IFNAMSIZ,"%s",l->ifname);
  /* which of the interface's addresses (FINDINGS Addendum 60: the first unit had two, its DHCP lease and zcip's 169.254/16, which the
   * stock /zcip.script adds with `ip address add ... scope link`, so the kernel lists it first, and SIOCGIFADDR, the first, moved
   * to it): the one in use while it is configured — Pro DJ Link knows a device by one address, and a new one restarts the claim — and
   * when it is gone (udhcpc's script replaces the interface's first address; a renewal onto another) a DHCP or static address before
   * a link-local one, which a DHCP network's devices do not hear. SIOCGIFCONF lists every address in the kernel's order; each one of
   * the box but loopback goes into own[] (a datagram from any of them is ours). Without the list: the first address, as before. */
  uint32_t pick=0, ll=0; int keep=0, n=-1; l->nown=0;
  { struct ifreq q[16]; struct ifconf c; memset(&c,0,sizeof c); c.ifc_len=(int)sizeof q; c.ifc_req=q; if(ioctl(l->udp,SIOCGIFCONF,&c)==0) n=c.ifc_len/(int)sizeof q[0];
    for(int i=0;i<n;i++){ const struct sockaddr_in*sa=(const struct sockaddr_in*)&q[i].ifr_addr; uint32_t ip=ntohl(sa->sin_addr.s_addr);
      if(sa->sin_family!=AF_INET||!ip||(ip>>24)==127) continue;
      if(l->nown<MDJ_LINK_OWN) l->own[l->nown++]=ip;
      if(strncmp(q[i].ifr_name,l->ifname,IFNAMSIZ)) continue;                          /* (another interface, or an alias with a label of its own) */
      if(ip==l->my_ip) keep=1;
      if((ip>>16)==0xa9feu){ if(!ll) ll=ip; } else if(!pick) pick=ip; } }
  if(n<0){ if(ioctl(l->udp,SIOCGIFADDR,&r)==0) pick=ntohl(((struct sockaddr_in*)&r.ifr_addr)->sin_addr.s_addr); }
  else if(keep) pick=l->my_ip; else if(!pick) pick=ll;
  if(pick) l->my_ip=pick;
  else { l->my_ip=0;
    if(!l->no_ifconfig&&l->have_mac&&now_us-l->if_first_seen_us>3000000){          /* nobody gave it an address in 3 s: link-local from the MAC (never in tests: no_ifconfig reads only) */
      uint8_t a=l->mac[4],b=l->mac[5]; if(a==0) a=1; if(a==255) a=254; if(b==0) b=1; if(b==255) b=254;
      struct sockaddr_in*sa=(struct sockaddr_in*)&r.ifr_addr; memset(sa,0,sizeof *sa); sa->sin_family=AF_INET; sa->sin_addr.s_addr=htonl(0xa9fe0000u|((uint32_t)a<<8)|b);
      if(ioctl(l->udp,SIOCSIFADDR,&r)==0){ l->addr_ours=1; l->my_ip=0xa9fe0000u|((uint32_t)a<<8)|b;
        sa->sin_addr.s_addr=htonl(0xffff0000u); ioctl(l->udp,SIOCSIFNETMASK,&r);
        sa->sin_addr.s_addr=htonl(0xa9feffffu); ioctl(l->udp,SIOCSIFBRDADDR,&r); } } }
  memset(&r,0,sizeof r); snprintf(r.ifr_name,IFNAMSIZ,"%s",l->ifname);
  ((struct sockaddr_in*)&r.ifr_addr)->sin_family=AF_INET; ((struct sockaddr_in*)&r.ifr_addr)->sin_addr.s_addr=htonl(l->my_ip);   /* the broadcast of the
                                                                                      * address in use (given an address, the kernel matches it: devinet_ioctl) */
  if(l->my_ip&&ioctl(l->udp,SIOCGIFBRDADDR,&r)==0) l->bcast=ntohl(((struct sockaddr_in*)&r.ifr_broadaddr)->sin_addr.s_addr);
  if(!l->bcast) l->bcast=0xffffffffu;
}
/* a datagram from this address is ours (any address of the box, as the last mdj_link_ifcheck listed them) */
static inline int mdj_link_own(const mdj_link_t*l,uint32_t ip){ for(int i=0;i<l->nown;i++) if(l->own[i]==ip) return 1; return 0; }

/* ---- sockets ---- */
static inline int mdj_link_open(mdj_link_t*l,uint16_t udp_port,uint16_t tcp_port,const char*sysnet,uint32_t my_id,const char*name){
  memset(l,0,sizeof *l); l->udp=-1; l->lfd=-1; l->udp_port=udp_port; l->tx_port=udp_port; l->tcp_port=tcp_port; l->sysnet=sysnet; l->my_id=my_id; l->bcast=0xffffffffu;
  if(name) snprintf(l->name,sizeof l->name,"%s",name);
  l->udp=socket(AF_INET,SOCK_DGRAM,0); if(l->udp<0) return -1;
  int one=1; setsockopt(l->udp,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one); setsockopt(l->udp,SOL_SOCKET,SO_BROADCAST,&one,sizeof one);
  struct sockaddr_in a; memset(&a,0,sizeof a); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_ANY); a.sin_port=htons(udp_port);
  if(bind(l->udp,(struct sockaddr*)&a,sizeof a)<0){ close(l->udp); l->udp=-1; return -1; }
  fcntl(l->udp,F_SETFL,fcntl(l->udp,F_GETFL)|O_NONBLOCK);
  return 0;
}
static inline void mdj_link_close(mdj_link_t*l){ if(MDJ_LINK_GET(l->srv_run)){ MDJ_LINK_SET(l->srv_run,0); pthread_join(l->srv_th,0); } if(l->udp>=0) close(l->udp); if(l->lfd>=0) close(l->lfd); l->udp=-1; l->lfd=-1; }
static inline mdj_link_peer_t* mdj_link_peer(mdj_link_t*l,uint32_t ip,int make){
  for(int i=0;i<l->npeers;i++) if(l->peers[i].ip==ip) return &l->peers[i];
  if(!make) return 0; mdj_link_peer_t*p; if(l->npeers<MDJ_LINK_PEERS) p=&l->peers[l->npeers++]; else { p=&l->peers[0]; for(int i=1;i<l->npeers;i++) if(l->peers[i].seen_us<p->seen_us) p=&l->peers[i]; }   /* full: the one heard least recently goes */
  memset(p,0,sizeof *p); p->ip=ip; return p;
}
__attribute__((noinline,unused)) static int mdj_link_sendto(mdj_link_t*l,uint32_t ip,const void*d,size_t n){
  if(l->udp<0||!l->tx_port) return -1; struct sockaddr_in a; memset(&a,0,sizeof a); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(ip); a.sin_port=htons(l->tx_port);
  return sendto(l->udp,d,n,MSG_DONTWAIT,(struct sockaddr*)&a,sizeof a)==(ssize_t)n?0:-1;
}
/* the beacon goes to the interface's broadcast address (and to each known peer directly, in case broadcast is filtered) */
static inline int mdj_link_tx_beacon(mdj_link_t*l,const mdj_beacon_t*b){
  uint8_t o[MDJ_LINK_BEACON_LEN]; mdj_link_beacon_encode(b,o); int r=mdj_link_sendto(l,l->bcast,o,sizeof o);
  for(int i=0;i<l->npeers;i++) if(l->peers[i].ip!=l->bcast) mdj_link_sendto(l,l->peers[i].ip,o,sizeof o);
  if(r==0) l->tx++; return r;
}
/* once a second to every peer: PING "MDJP" id t0(8); the answer PONG "MDJQ" id t0(8) hold_us(4). A peer silent for 10 s is forgotten. */
static inline void mdj_link_tick(mdj_link_t*l,int64_t now_us){
  mdj_link_ifcheck(l,now_us);
  for(int i=0;i<l->npeers;){ if(now_us-l->peers[i].seen_us>MDJ_LINK_PEER_GONE_US) l->peers[i]=l->peers[--l->npeers]; else i++; }
  for(int i=0;i<l->npeers;i++){ mdj_link_peer_t*p=&l->peers[i]; if(now_us-p->last_ping_us<1000000) continue; p->last_ping_us=now_us; p->ping_t0_us=now_us;
    uint8_t o[16]; memcpy(o,"MDJP",4); lw32(o+4,l->my_id); lw64(o+8,now_us); mdj_link_sendto(l,p->ip,o,sizeof o); }
}
/* one datagram, if any: 1 = a beacon decoded into *b (its sender's one-way delay in *delay_us, 0 if not yet measured), 0 = nothing / handled internally */
static inline int mdj_link_rx(mdj_link_t*l,mdj_beacon_t*b,int32_t*delay_us,int64_t now_us){
  if(l->udp<0) return 0; uint8_t p[256]; struct sockaddr_in from; socklen_t fl=sizeof from;
  ssize_t n=recvfrom(l->udp,p,sizeof p,MSG_DONTWAIT,(struct sockaddr*)&from,&fl); if(n<4) return 0;
  uint32_t ip=ntohl(from.sin_addr.s_addr);
  if(!memcmp(p,"MDJP",4)&&n>=16){ if(lr32(p+4)==l->my_id) return 0; uint8_t o[20]; memcpy(o,"MDJQ",4); lw32(o+4,l->my_id); memcpy(o+8,p+8,8); lw32(o+16,0); mdj_link_sendto(l,ip,o,sizeof o); return 0; }
  if(!memcmp(p,"MDJQ",4)&&n>=20){ if(lr32(p+4)==l->my_id) return 0; mdj_link_peer_t*pe=mdj_link_peer(l,ip,0); if(!pe) return 0;
    int64_t t0=lr64(p+8); if(t0!=pe->ping_t0_us) return 0; int64_t rtt=now_us-t0-(int64_t)lr32(p+16); if(rtt<0) rtt=0; if(rtt>500000) return 0;
    int32_t d=(int32_t)(rtt/2); pe->delay_us=pe->have_delay?(pe->delay_us*3+d)/4:d; pe->have_delay=1; l->pongs++; return 0; }
  if(mdj_link_beacon_decode(p,(int)n,b)!=0){ l->bad++; return 0; }
  if(b->id==l->my_id){ if(ip!=l->my_ip&&!mdj_link_own(l,ip)&&l->my_ip&&l->addr_ours){ l->my_id=mdj_link_id_of_mac(l->mac)^0x5bd1e995u; }   /* our id from another address: a MAC-tail collision — re-derive (not from
                                                                                      * another address of ours: our own beacon) */
    return 0; }
  b->ip=ip; mdj_link_peer_t*pe=mdj_link_peer(l,ip,1); pe->id=b->id; pe->seen_us=now_us; pe->num=b->num; pe->serving=b->serving; pe->has_track=b->has_track; pe->key=b->key; pe->key_shift=b->key_shift; memcpy(pe->name,b->name,sizeof pe->name);
  *delay_us=pe->have_delay?pe->delay_us:0; l->rx++; return 1;
}

/* ---- the file service: server ---- */
typedef struct { int fd, file; int64_t size; char line[640]; int ll; int64_t last_us; } mdj_link_conn_t;
__attribute__((noinline,unused)) static int64_t mdj_link_now_us(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
/* the deadline of one request or reply moving len bytes: 1 s plus the bytes at MDJ_LINK_MIN_BPS (second review, B) */
__attribute__((noinline,unused)) static int64_t mdj_link_until(long len){ return mdj_link_now_us()+1000000+(int64_t)(len>0?len:0)*1000000/MDJ_LINK_MIN_BPS; }
/* wait for fd to be readable (POLLIN) or writable (POLLOUT) until `until`: 1 ready, 0 too late, -1 error */
__attribute__((noinline,unused)) static int mdj_link_wait(int fd,short ev,int64_t until){
  for(;;){ int64_t left=until-mdj_link_now_us(); if(left<=0) return 0; struct pollfd q={fd,ev,0}; int r=poll(&q,1,(int)((left+999)/1000));
    if(r<0&&errno==EINTR) continue; return r<0?-1:r>0?1:0; } }
/* write all of it by `until` (0: no deadline); MSG_NOSIGNAL: a peer that hung up is an error, never a SIGPIPE */
static inline int mdj_link_write_all_by(int fd,const void*d,size_t n,int64_t until){ const uint8_t*p=d;
  while(n){ ssize_t w=send(fd,p,n,MSG_NOSIGNAL); if(w<0){ if(errno==EINTR) continue; if((errno==EAGAIN||errno==EWOULDBLOCK)&&until&&mdj_link_wait(fd,POLLOUT,until)==1) continue; return -1; } p+=w; n-=(size_t)w; }
  return 0; }
__attribute__((noinline,unused)) static int mdj_link_write_all(int fd,const void*d,size_t n){ return mdj_link_write_all_by(fd,d,n,mdj_link_until((long)n)); }
/* a ".." path COMPONENT (a name with dots in it, such as "a..b", is fine: realpath and the subtree rule below judge where it really is) */
static inline int mdj_link_dotdot(const char*p){ for(;;){ const char*e=strchr(p,'/'); size_t k=e?(size_t)(e-p):strlen(p); if(k==2&&p[0]=='.'&&p[1]=='.') return 1; if(!e) return 0; p=e+1; } }
/* a request path -> an absolute path under the root, or NULL (".." / absolute / escaping through a link / too long) */
static inline const char* mdj_link_resolve(mdj_link_t*l,const char*req,char*out,size_t cap){
  if(!req[0]||req[0]=='/'||mdj_link_dotdot(req)||strlen(req)>400) return 0;
  char joined[PATH_MAX+512]; int jl=snprintf(joined,sizeof joined,"%s/%s",l->root,req); if(jl<0||jl>=(int)sizeof joined) return 0;
  if(!realpath(joined,out)) return 0; size_t rl=strlen(l->root_real); if(strncmp(out,l->root_real,rl)||(out[rl]!='/'&&out[rl]!=0)) return 0;
  const char*rel=out+rl; while(*rel=='/') rel++;                                   /* where it REALLY is, links resolved: only the music and its analysis */
  if(strncasecmp(rel,"Contents/",9)&&strncasecmp(rel,"PIONEER/",8)) return 0;
  (void)cap; return out;
}
static inline void mdj_link_conn_close(mdj_link_conn_t*c){ if(c->file>=0) close(c->file); if(c->fd>=0) close(c->fd); c->fd=-1; c->file=-1; }
static inline int mdj_link_serve_line(mdj_link_t*l,mdj_link_conn_t*c,char*line){
  char resp[128]; char path[PATH_MAX];
  if(!MDJ_LINK_GET(l->srv_on)){ snprintf(resp,sizeof resp,"ERR no stick\n"); MDJ_LINK_ADD(l->srv_refused,1); return mdj_link_write_all(c->fd,resp,strlen(resp)); }
  if(!strncmp(line,"OPEN ",5)||!strncmp(line,"STAT ",5)){ const char*p=mdj_link_resolve(l,line+5,path,sizeof path); struct stat st;
    if(!p||stat(p,&st)!=0||!S_ISREG(st.st_mode)){ snprintf(resp,sizeof resp,"ERR not found\n"); MDJ_LINK_ADD(l->srv_refused,1); return mdj_link_write_all(c->fd,resp,strlen(resp)); }
    if(line[0]=='O'){ int fd=open(p,O_RDONLY); if(fd<0){ snprintf(resp,sizeof resp,"ERR open\n"); return mdj_link_write_all(c->fd,resp,strlen(resp)); } if(c->file>=0) close(c->file); c->file=fd; c->size=(int64_t)st.st_size;
      snprintf(resp,sizeof resp,"OK %lld\n",(long long)st.st_size); }
    else snprintf(resp,sizeof resp,"OK %lld %lld\n",(long long)st.st_size,(long long)st.st_mtime);
    MDJ_LINK_ADD(l->srv_reqs,1); return mdj_link_write_all(c->fd,resp,strlen(resp)); }
  if(!strncmp(line,"READ ",5)){ long long off=-1; long len=-1; if(sscanf(line+5,"%lld %ld",&off,&len)!=2||off<0||len<0||c->file<0){ snprintf(resp,sizeof resp,"ERR read\n"); return mdj_link_write_all(c->fd,resp,strlen(resp)); }
    if(len>MDJ_LINK_MAXREAD) len=MDJ_LINK_MAXREAD; static uint8_t*buf=0; if(!buf) buf=(uint8_t*)malloc(MDJ_LINK_MAXREAD); if(!buf) return -1;   /* (the server thread is the only caller) */
    ssize_t got=len?pread(c->file,buf,(size_t)len,(off_t)off):0;
    if(got<0){ snprintf(resp,sizeof resp,"ERR read\n"); return mdj_link_write_all(c->fd,resp,strlen(resp)); }   /* a failing stick is an error, never "DATA 0" (which reads as the end of the file: third review) */
    snprintf(resp,sizeof resp,"DATA %ld\n",(long)got); int64_t until=mdj_link_until((long)got);   /* a client that does not read stalls this thread at most that long */
    if(mdj_link_write_all_by(c->fd,resp,strlen(resp),until)) return -1; MDJ_LINK_ADD(l->srv_reqs,1); MDJ_LINK_ADD(l->srv_bytes_k,(uint32_t)(got/1024));
    return got?mdj_link_write_all_by(c->fd,buf,(size_t)got,until):0; }
  snprintf(resp,sizeof resp,"ERR request\n"); return mdj_link_write_all(c->fd,resp,strlen(resp));
}
static void* mdj_link_server(void*arg){
  mdj_link_t*l=arg; mdj_link_conn_t c[MDJ_LINK_CONNS]; for(int i=0;i<MDJ_LINK_CONNS;i++){ c[i].fd=-1; c[i].file=-1; c[i].ll=0; }
  while(MDJ_LINK_GET(l->srv_run)){
    struct pollfd pf[MDJ_LINK_CONNS+1]; int n=0; pf[n].fd=l->lfd; pf[n].events=POLLIN; n++;
    for(int i=0;i<MDJ_LINK_CONNS;i++) if(c[i].fd>=0){ pf[n].fd=c[i].fd; pf[n].events=POLLIN; n++; }
    int r=poll(pf,(nfds_t)n,200); int64_t now=mdj_link_now_us(); if(r<0&&errno!=EINTR) break;
    if(r>0&&(pf[0].revents&POLLIN)){ int fd=accept(l->lfd,0,0); if(fd>=0){ int k=-1; for(int i=0;i<MDJ_LINK_CONNS;i++) if(c[i].fd<0){ k=i; break; }
        if(k<0){ close(fd); MDJ_LINK_ADD(l->srv_refused,1); } else { fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK); c[k].fd=fd; c[k].file=-1; c[k].ll=0; c[k].last_us=now; MDJ_LINK_ADD(l->srv_conns,1); } } }   /* non-blocking: every write has a deadline */
    int j=1; for(int i=0;i<MDJ_LINK_CONNS;i++){ if(c[i].fd<0) continue; int ev=j<n?pf[j].revents:0; j++;
      if(ev&(POLLIN|POLLHUP|POLLERR)){ ssize_t g=read(c[i].fd,c[i].line+c[i].ll,sizeof c[i].line-1-(size_t)c[i].ll); if(g<0&&(errno==EAGAIN||errno==EINTR)) continue; if(g<=0){ mdj_link_conn_close(&c[i]); continue; } c[i].ll+=(int)g; c[i].last_us=now;
        for(;;){ char*nl=memchr(c[i].line,'\n',(size_t)c[i].ll); if(!nl){ if(c[i].ll>=(int)sizeof c[i].line-1){ mdj_link_conn_close(&c[i]); } break; }
          *nl=0; if(nl>c[i].line&&nl[-1]=='\r') nl[-1]=0; int rr=mdj_link_serve_line(l,&c[i],c[i].line); int used=(int)(nl-c[i].line)+1; memmove(c[i].line,c[i].line+used,(size_t)(c[i].ll-used)); c[i].ll-=used;
          if(rr<0){ mdj_link_conn_close(&c[i]); break; } } }
      else if(now-c[i].last_us>(int64_t)MDJ_LINK_IDLE_S*1000000) mdj_link_conn_close(&c[i]); }
  }
  for(int i=0;i<MDJ_LINK_CONNS;i++) mdj_link_conn_close(&c[i]); return 0;
}
/* start serving `root` (the stick's mount directory) on tcp_port; srv_on says whether requests are answered (the stick is in) */
static inline int mdj_link_serve_start(mdj_link_t*l,const char*root){
  snprintf(l->root,sizeof l->root,"%s",root); if(!realpath(root,l->root_real)) snprintf(l->root_real,sizeof l->root_real,"%s",root);
  l->lfd=socket(AF_INET,SOCK_STREAM,0); if(l->lfd<0) return -1; int one=1; setsockopt(l->lfd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
  struct sockaddr_in a; memset(&a,0,sizeof a); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_ANY); a.sin_port=htons(l->tcp_port);
  if(bind(l->lfd,(struct sockaddr*)&a,sizeof a)<0||listen(l->lfd,4)<0){ close(l->lfd); l->lfd=-1; return -1; }
  fcntl(l->lfd,F_SETFL,fcntl(l->lfd,F_GETFL)|O_NONBLOCK);
  MDJ_LINK_SET(l->srv_run,1); int tr=mdj_thread_start(&l->srv_th,mdj_link_server,l);   /* a 256 KiB stack, not musl's 8 MiB default (Addendum 54) */
  if(tr){ MDJ_LINK_SET(l->srv_run,0); close(l->lfd); l->lfd=-1; errno=tr; return -1; }
  return 0;
}
static inline void mdj_link_serve_on(mdj_link_t*l,int on){ if(on&&!l->root_real[0]) return; MDJ_LINK_SET(l->srv_on,on?1:0); }   /* the stick came or went: answer requests or ERR (root_real was fixed at the start) */

/* ---- the file service: client (a FILE* over TCP) ---- */
typedef struct { int fd; uint32_t ip; uint16_t port; char path[400]; int64_t size, pos; uint8_t*cache; int64_t coff; int clen; int fails; int64_t retry_at_us; int backoff_ms; } mdj_link_file_t;   /* retry_at/backoff: no reconnect storm while the peer refuses (review finding 5a) */
static uint32_t mdj_link_client_ip=0; static uint16_t mdj_link_client_port=MDJ_LINK_TCP;   /* the peer mdj_fopen("/@link/...") talks to (the app sets it) */
static inline int mdj_link_connect(uint32_t ip,uint16_t port,int timeout_ms){
  int fd=socket(AF_INET,SOCK_STREAM,0); if(fd<0) return -1; fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK);
  struct sockaddr_in a; memset(&a,0,sizeof a); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(ip); a.sin_port=htons(port);
  int r=connect(fd,(struct sockaddr*)&a,sizeof a); if(r<0&&errno!=EINPROGRESS){ close(fd); return -1; }
  if(r<0){ struct pollfd p={fd,POLLOUT,0}; if(poll(&p,1,timeout_ms)<=0){ close(fd); return -1; } int err=0; socklen_t el=sizeof err; if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&el)||err){ close(fd); return -1; } }
  fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)&~O_NONBLOCK); struct timeval tv={2,0}; setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv); setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);   /* 2 s without a byte = broken */
  int one=1; setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one); return fd;
}
/* reads with the request's deadline (a byte every 1.9 s would otherwise keep a 2-s socket timeout happy for hours: second review, B) */
static inline int mdj_link_read_line(int fd,char*line,size_t cap,int64_t until){ size_t n=0;
  while(n+1<cap){ char ch; if(mdj_link_wait(fd,POLLIN,until)!=1) return -1; ssize_t g=read(fd,&ch,1); if(g<0&&errno==EINTR) continue; if(g<=0) return -1; if(ch=='\n'){ line[n]=0; return 0; } line[n++]=ch; }
  return -1; }
static inline int mdj_link_read_all(int fd,void*d,size_t n,int64_t until){ uint8_t*p=d;
  while(n){ if(mdj_link_wait(fd,POLLIN,until)!=1) return -1; ssize_t g=read(fd,p,n); if(g<=0){ if(g<0&&errno==EINTR) continue; return -1; } p+=g; n-=(size_t)g; }
  return 0; }
/* (re)open the connection and the file on the peer: 0 ok (size known), -1 */
static inline int mdj_link_file_connect(mdj_link_file_t*f){
  if(f->fd>=0){ close(f->fd); f->fd=-1; }
  int fd=mdj_link_connect(f->ip,f->port,2000); if(fd<0) return -1;
  char req[480]; int n=snprintf(req,sizeof req,"OPEN %s\n",f->path); if(mdj_link_write_all(fd,req,(size_t)n)){ close(fd); return -1; }
  char line[64]; long long sz; if(mdj_link_read_line(fd,line,sizeof line,mdj_link_until(0))||sscanf(line,"OK %lld",&sz)!=1||sz<0||sz>0x7fffffffLL){ close(fd); return -1; }   /* a size the readers' 32-bit long can hold, or nothing (review finding 5b) */
  f->fd=fd; f->size=sz; return 0;
}
/* fetch [off, off+len) into buf through one READ; returns bytes, 0 at EOF, -1 on a broken connection (after one reconnect) */
static inline long mdj_link_file_fetch(mdj_link_file_t*f,int64_t off,uint8_t*buf,long len){
  int64_t now=mdj_link_now_us(); if(now<f->retry_at_us) return -1;                /* backing off: the decoder retries every few ms, the peer is not asked */
  for(int attempt=0;attempt<2;attempt++){
    if(f->fd<0&&mdj_link_file_connect(f)) continue;
    char req[64]; int n=snprintf(req,sizeof req,"READ %lld %ld\n",(long long)off,len); char line[64]; long got; int64_t until=mdj_link_until(len);
    if(mdj_link_write_all(f->fd,req,(size_t)n)==0&&mdj_link_read_line(f->fd,line,sizeof line,until)==0&&sscanf(line,"DATA %ld",&got)==1&&got>=0&&got<=len&&(got==0||mdj_link_read_all(f->fd,buf,(size_t)got,until)==0)){ f->backoff_ms=0; return got; }
    close(f->fd); f->fd=-1; f->fails++; }
  f->backoff_ms=f->backoff_ms?(f->backoff_ms*2>1000?1000:f->backoff_ms*2):50; f->retry_at_us=mdj_link_now_us()+(int64_t)f->backoff_ms*1000;   /* 50 ms, doubling, at most 1 s */
  return -1;
}
static ssize_t mdj_link_cookie_read(void*ck,char*buf,size_t n){
  mdj_link_file_t*f=ck; size_t done=0;
  while(done<n){ if(f->pos>=f->size) break;
    if(f->cache&&f->pos>=f->coff&&f->pos<f->coff+f->clen){ long k=(long)(f->coff+f->clen-f->pos); if((size_t)k>n-done) k=(long)(n-done); memcpy(buf+done,f->cache+(f->pos-f->coff),(size_t)k); f->pos+=k; done+=(size_t)k; continue; }
    long want=(long)(n-done); if(want<MDJ_LINK_CACHE) want=MDJ_LINK_CACHE; if((int64_t)want>f->size-f->pos) want=(long)(f->size-f->pos);
    if(want<=MDJ_LINK_CACHE){ long got=mdj_link_file_fetch(f,f->pos,f->cache,want); if(got<=0){ if(!done) return got<0?-1:0; break; } f->coff=f->pos; f->clen=(int)got; }
    else { long got=mdj_link_file_fetch(f,f->pos,(uint8_t*)buf+done,want>MDJ_LINK_MAXREAD?MDJ_LINK_MAXREAD:want); if(got<=0){ if(!done) return got<0?-1:0; break; } f->pos+=got; done+=(size_t)got; }   /* a big read goes straight through */
  }
  return (ssize_t)done;
}
static int mdj_link_cookie_seek(void*ck,off_t*off,int whence){ mdj_link_file_t*f=ck; int64_t to=whence==SEEK_SET?*off:whence==SEEK_CUR?f->pos+*off:f->size+*off; if(to<0) return -1; f->pos=to; *off=to; return 0; }
static int mdj_link_cookie_close(void*ck){ mdj_link_file_t*f=ck; if(f->fd>=0) close(f->fd); free(f->cache); free(f); return 0; }
/* a FILE* on a file of the peer's stick (read-only, no buffering beyond the 64 KB cache); NULL if the peer is unreachable or the file is not there */
static inline FILE* mdj_link_fopen(uint32_t ip,uint16_t port,const char*path){
  mdj_link_file_t*f=(mdj_link_file_t*)calloc(1,sizeof *f); if(!f) return 0; f->fd=-1; f->ip=ip; f->port=port; snprintf(f->path,sizeof f->path,"%s",path);
  f->cache=(uint8_t*)malloc(MDJ_LINK_CACHE); if(!f->cache||mdj_link_file_connect(f)){ free(f->cache); free(f); return 0; }
  cookie_io_functions_t io={mdj_link_cookie_read,0,mdj_link_cookie_seek,mdj_link_cookie_close};
  FILE*fp=fopencookie(f,"rb",io); if(!fp){ mdj_link_cookie_close(f); return 0; } setvbuf(fp,0,_IOFBF,16384); return fp;
}
/* the mdj_fopen() hook: "/@link/<path>" -> the current peer */
static FILE* mdj_link_fopen_hook(const char*path,const char*mode){ if(mode[0]!='r'||!mdj_link_client_ip) return 0; return mdj_link_fopen(mdj_link_client_ip,mdj_link_client_port,path+MDJ_LINK_PREFIX_LEN); }
/* STAT a file on the peer: 0 with size/mtime, -1 */
static inline int mdj_link_stat(uint32_t ip,uint16_t port,const char*path,int64_t*size,int64_t*mtime){
  int fd=mdj_link_connect(ip,port,2000); if(fd<0) return -1; char req[480]; int n=snprintf(req,sizeof req,"STAT %s\n",path); int r=-1; char line[96]; long long sz,mt;
  if(mdj_link_write_all(fd,req,(size_t)n)==0&&mdj_link_read_line(fd,line,sizeof line,mdj_link_until(0))==0&&sscanf(line,"OK %lld %lld",&sz,&mt)==2&&sz>=0&&sz<=0x7fffffffLL){ *size=sz; *mtime=mt; r=0; }
  close(fd); return r;
}
/* copy a file of the peer's stick to a local path (the export.pdb goes to RAM, /tmp on the box, before the library parser reads it);
 * bytes, or -1. max (0: none): a bigger file is refused before a byte is copied, and the copy stops there should it grow. cancel (may
 * be 0): another thread sets it to stop the copy between chunks; a request in flight ends by its deadline. Runs on the player's LINK
 * job thread: no shared state here. */
static inline long mdj_link_fetch(uint32_t ip,uint16_t port,const char*path,const char*local,long max,int*cancel){
  FILE*in=mdj_link_fopen(ip,port,path); if(!in) return -1; if(cancel&&MDJ_LINK_GET(*cancel)){ fclose(in); return -1; }
  long want=-1; if(fseek(in,0,SEEK_END)==0) want=ftell(in); if(want<0||(max>0&&want>max)||fseek(in,0,SEEK_SET)!=0){ fclose(in); return -1; }   /* the size the OPEN answered (no network) */
  unlink(local); int ofd=open(local,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);   /* a fresh file: never written through a stale one or a planted link */
  FILE*out=ofd>=0?fdopen(ofd,"wb"):0; if(!out){ if(ofd>=0) close(ofd); fclose(in); return -1; }
  uint8_t*buf=(uint8_t*)malloc(MDJ_LINK_CACHE); if(!buf){ fclose(in); fclose(out); unlink(local); return -1; } long total=0; int bad=0;
  int64_t until=mdj_link_now_us()+30000000;                                        /* a peer that trickles is given 30 s for the whole file */
  for(;;){ if(cancel&&MDJ_LINK_GET(*cancel)){ bad=1; break; } size_t g=fread(buf,1,MDJ_LINK_CACHE,in); if(!g){ if(ferror(in)) bad=1; break; } if(fwrite(buf,1,g,out)!=g){ bad=1; break; } total+=(long)g; if(mdj_link_now_us()>until||(max>0&&total>max)){ bad=1; break; } }
  free(buf); fclose(in); if(fclose(out)!=0) bad=1; if(total!=want) bad=1; if(bad){ unlink(local); return -1; } return total;   /* all of it or nothing: a copy cut short by the peer (its stick pulled mid-fetch) is not a library (third review) */
}
#endif
