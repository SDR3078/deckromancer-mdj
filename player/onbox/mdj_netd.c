/* mdj_netd — the LAN debug daemon for the MDJ (FINDINGS Addendum 39). One static binary, no dependencies,
 * started by mdj_checker.sh only when a file MDJ_NET sits in the root of the stick at boot (off by default:
 * it hands a root shell to anyone on the LAN).
 *
 *   TCP base+0   shell   a root /bin/sh on a pty. `telnet BOX 7000` (full interactive: top, vi) or `nc BOX 7000`
 *                        (raw). Telnet is detected by the client's first byte (IAC) and negotiated minimally.
 *   UDP base+1   beacon  every 2 s, broadcast: "MDJ-NETD 1 unit=.. ip=.. build=.. up=.. player=.. base=.."
 *                        (`mdj_net.py find`), so the box's address is never a question.
 *   TCP base+2   log     the last 16 KB and then everything new of the checker log, the player log and
 *                        /syslog.log (where the stock klogd puts the kernel messages), tagged per source.
 *   TCP base+3   files   one request line, then data:  GET path | PUT path size | LS path | RESTART | SHOT |
 *                        DMESG. PUT + RESTART is how a new player binary goes onto the box without a reflash:
 *                        PUT it to the override path, RESTART kills the running player, the checker respawns
 *                        with the override. SHOT = the visible framebuffer page (RGB565). GET/LS read any path
 *                        (a debug tool with root); PUT writes under /tmp/ only, through no '..' and no symlink at
 *                        the file's own name (O_NOFOLLOW covers that last component only: a symlinked folder under
 *                        /tmp/ is followed) (Addendum 50: a root arbitrary-path write is as brick-capable as the shell).
 *   network       watches /sys/class/net for eth<n> and usb<n> (the LINK port's LAN9500 appears as usb0 and is renamed
 *                 eth0 by the stock udev rule; an ASIX AX88772 dongle on the front port is eth0/eth1) and runs
 *                 udhcpc on each new one, zcip (link-local, what the stock LINK feature uses) if no lease came
 *                 within 25 s.
 *
 * Everything lives in RAM (/tmp); with its default paths the daemon opens no flash device for writing. Its options are
 * not judged by a device guard (the player's mdj_devguard.h): --log is appended to as named, and --udhcpc, --zcip and
 * --shell name commands it runs as root, so an option can make it do what a typed command can (the checker passes fixed
 * /tmp paths; SAFETY C1 and E2, Addendum 58's sixth review, input-1). It makes /dev/ptmx and mounts devpts
 * itself if the stock init did not (it makes the directory, not the mount).
 *
 *   mdj_netd [--base 7000] [--log /tmp/mdj_checker.log] [--plog /tmp/mdj_player.log] [--syslog /syslog.log]
 *            [--override /tmp/mdj_player.override] [--fb /dev/fb0] [--netdir /sys/class/net] [--build /etc/mdj_build.txt]
 *            [--unit N] [--beacon-addr A.B.C.D] [--no-net] [--udhcpc CMD] [--zcip CMD] [--shell /bin/sh] [--once]
 *            [--token-str S | --token-file F]
 *
 * Auth (Addendum 50): with a token (--token-str/--token-file; the add-on's checker passes the first line of the
 * MDJ_NET stick file, surrounding whitespace trimmed, at most 255 bytes), the shell, log and files services require
 * `AUTH <token>\n` as their first line and drop the connection otherwise; a telnet client's leading option
 * negotiation is skipped, so `telnet BOX 7000` then typing `AUTH <token>` works. The beacon stays open (it carries no
 * secret). WITHOUT a token the daemon fails closed: the shell and the files service refuse every connection with an
 * ERR line; only the beacon and the log stream serve, so the box can be found and can say why (SAFETY E1/E2).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <time.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <sys/klog.h>
#include <sys/sysmacros.h>
#include <sys/sysinfo.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <linux/fb.h>
#include <termios.h>

static int g_base=7000, g_unit=-1, g_nonet=0, g_once=0;
static const char *g_log="/tmp/mdj_checker.log", *g_plog="/tmp/mdj_player.log", *g_syslog="/syslog.log",
  *g_override="/tmp/mdj_player.override", *g_fb="/dev/fb0", *g_netdir="/sys/class/net", *g_build="/etc/mdj_build.txt",
  *g_beacon_addr=0, *g_udhcpc="udhcpc -b -i %s -s /usr/share/udhcpc/default.script", *g_zcip="zcip -q %s /zcip.script",
  *g_shell="/bin/sh";
/* the shared secret: when set, the shell, log and files services require `AUTH <token>\n` as their first line before
 * anything else (the beacon stays open: it carries no secret). Empty/unset => unauthenticated (with a loud log line).
 * SAFETY E1: the add-on's checker passes the first line of the MDJ_NET stick file here via --token-file. */
static char g_token[256]="";

static void logf_(const char*fmt,...) __attribute__((format(printf,1,2)));
static void logf_(const char*fmt,...){ va_list ap; char b[512]; va_start(ap,fmt); vsnprintf(b,sizeof b,fmt,ap); va_end(ap);
  FILE*f=fopen(g_log,"a"); if(f){ fprintf(f,"[mdj_netd] %s\n",b); fclose(f); } fprintf(stderr,"[mdj_netd] %s\n",b); }
static int64_t now_ms(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return (int64_t)ts.tv_sec*1000+ts.tv_nsec/1000000; }
static int write_all(int fd,const void*p,size_t n){ const char*c=p; while(n){ ssize_t w=write(fd,c,n); if(w<0){ if(errno==EINTR) continue; return -1; } c+=w; n-=(size_t)w; } return 0; }
static int read_line(int fd,char*buf,size_t n,int timeout_ms){ size_t k=0;
  while(k+1<n){ fd_set r; FD_ZERO(&r); FD_SET(fd,&r); struct timeval tv={timeout_ms/1000,(timeout_ms%1000)*1000};
    if(select(fd+1,&r,0,0,&tv)<=0){ return -1; }
    char c; ssize_t g=read(fd,&c,1); if(g<=0){ return -1; }
    if(c=='\n'){ break; }
    if(c!='\r'){ buf[k++]=c; } }
  buf[k]=0; return (int)k; }
static int listen_tcp(int port){ int s=socket(AF_INET,SOCK_STREAM,0); if(s<0) return -1; int one=1; setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
  struct sockaddr_in a={0}; a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_ANY); a.sin_port=htons((uint16_t)port);
  if(bind(s,(struct sockaddr*)&a,sizeof a)<0||listen(s,4)<0){ close(s); return -1; } return s; }
static void spawn_sh(const char*cmd){ pid_t p=fork(); if(p==0){ setsid(); int n=open("/dev/null",O_RDWR); if(n>=0){ dup2(n,0); } execl(g_shell,"sh","-c",cmd,(char*)0); _exit(127); } }

/* Access control, per connection, before any service runs (svc: 0 shell, 1 log, 2 files).
 *  - no token configured: the shell and the files service are DISABLED (fail closed: an empty MDJ_NET file must not be
 *    an open root shell on the LAN); the log stream stays available so the box can say why, and the beacon is UDP
 *    from the parent and never passes through here;
 *  - a token configured: every service must send `AUTH <token>\n` as its FIRST line. A telnet client's leading
 *    option negotiation (IAC WILL/WONT/DO/DONT triplets) is skipped so `telnet BOX 7000` can type the AUTH line too.
 * returns 1 to proceed, 0 to drop the connection (one ERR line is sent first). Plain strcmp: over a LAN with per-byte
 * reads any timing difference is noise, and the token is a bring-up secret, not a key. */
#define IAC_BYTE 255
static int auth_ok(int cfd,int svc){
  if(!g_token[0]){
    if(svc==1) return 1;
    const char*e="ERR no token configured: shell and files are disabled (put a token on the first line of the MDJ_NET file)\n";
    write_all(cfd,e,strlen(e)); return 0; }
  char line[300]; if(read_line(cfd,line,sizeof line,10000)<0) return 0;
  const char*p=line; while((unsigned char)p[0]==IAC_BYTE&&p[1]&&p[2]) p+=3;        /* telnet negotiation triplets */
  if(strncmp(p,"AUTH ",5)){ const char*e="ERR auth required (send: AUTH <token>)\n"; write_all(cfd,e,strlen(e)); return 0; }
  if(strcmp(p+5,g_token)){ const char*e="ERR auth\n"; write_all(cfd,e,strlen(e)); return 0; }
  return 1;
}

/* ---------------- pty + devpts ---------------- */
static void ensure_pts(void){
  struct stat st; if(stat("/dev/ptmx",&st)<0) mknod("/dev/ptmx",S_IFCHR|0666,makedev(5,2));
  mkdir("/dev/pts",0755); if(stat("/dev/pts/ptmx",&st)<0&&stat("/dev/pts/0",&st)<0) mount("devpts","/dev/pts","devpts",0,"mode=620"); }

/* ---------------- shell service ---------------- */
#define IAC 255
#define DONT 254
#define DO 253
#define WONT 252
#define WILL 251
#define SB 250
#define SE 240
static void serve_shell(int cfd){
  ensure_pts();
  int m=posix_openpt(O_RDWR|O_NOCTTY); if(m<0){ const char*e="no pty (devpts?)\r\n"; write_all(cfd,e,strlen(e)); return; }
  grantpt(m); unlockpt(m); const char*sn=ptsname(m); if(!sn){ close(m); return; }
  struct winsize ws={24,80,0,0}; ioctl(m,TIOCSWINSZ,&ws);
  pid_t pid=fork();
  if(pid==0){ close(m); setsid(); int s=open(sn,O_RDWR); if(s<0) _exit(1); ioctl(s,TIOCSCTTY,0); dup2(s,0); dup2(s,1); dup2(s,2); if(s>2) close(s);
    setenv("TERM","vt100",1); setenv("PS1","mdj# ",1); setenv("HOME","/",1); setenv("PATH","/sbin:/bin:/usr/sbin:/usr/bin",1);
    execl(g_shell,"sh","-i",(char*)0); _exit(127); }
  if(pid<0){ close(m); return; }
  /* telnet or raw? a telnet client starts with IAC within a few ms */
  int telnet=0; { fd_set r; FD_ZERO(&r); FD_SET(cfd,&r); struct timeval tv={0,300000}; if(select(cfd+1,&r,0,0,&tv)>0){ unsigned char c; if(recv(cfd,&c,1,MSG_PEEK)==1&&c==IAC) telnet=1; } }
  if(telnet){ unsigned char neg[]={IAC,WILL,1/*ECHO*/,IAC,WILL,3/*SGA*/,IAC,DO,3,IAC,DONT,34/*LINEMODE*/}; write_all(cfd,neg,sizeof neg); }
  int st=0; /* IAC parser state: 0 data, 1 after IAC, 2 after WILL/WONT/DO/DONT, 3 in SB, 4 SB after IAC; 5 after CR */
  unsigned char buf[4096], out[8192];
  for(;;){
    fd_set r; FD_ZERO(&r); FD_SET(cfd,&r); FD_SET(m,&r); int mx=cfd>m?cfd:m;
    if(select(mx+1,&r,0,0,0)<0){ if(errno==EINTR) continue; break; }
    if(FD_ISSET(cfd,&r)){ ssize_t n=read(cfd,buf,sizeof buf); if(n<=0) break; size_t o=0;
      for(ssize_t i=0;i<n;i++){ unsigned char c=buf[i];
        if(!telnet){ out[o++]=c; continue; }
        switch(st){
          case 0: if(c==IAC) st=1; else if(c=='\r'){ out[o++]='\r'; st=5; } else out[o++]=c; break;
          case 1: if(c==IAC){ out[o++]=IAC; st=0; } else if(c==SB) st=3; else if(c>=WILL&&c<=DONT) st=2; else st=0; break;
          case 2: st=0; break;
          case 3: if(c==IAC) st=4; break;
          case 4: st=(c==SE)?0:3; break;
          case 5: st=0; if(c=='\0'||c=='\n') break; if(c==IAC) st=1; else out[o++]=c; break; } }
      if(o&&write_all(m,out,o)<0) break; }
    if(FD_ISSET(m,&r)){ ssize_t n=read(m,buf,sizeof buf); if(n<=0) break; size_t o=0;
      for(ssize_t i=0;i<n;i++){ if(telnet&&buf[i]==IAC) out[o++]=IAC; out[o++]=buf[i]; }
      if(write_all(cfd,out,o)<0) break; }
  }
  kill(-pid,SIGHUP); kill(pid,SIGHUP); close(m);
}

/* ---------------- log stream ---------------- */
typedef struct { const char*path; off_t pos; int first; } tailf_t;
static int tail_send(int cfd,tailf_t*t,int backlog){
  struct stat st; if(stat(t->path,&st)<0) return 0;
  if(t->first){ t->pos=backlog>0&&st.st_size>backlog?st.st_size-backlog:0; t->first=0; }
  if(st.st_size<t->pos) t->pos=0;                     /* rotated / truncated */
  if(st.st_size==t->pos) return 0;
  int fd=open(t->path,O_RDONLY); if(fd<0) return 0; lseek(fd,t->pos,SEEK_SET);
  char hdr[160]; snprintf(hdr,sizeof hdr,"\n--- %s ---\n",t->path); if(write_all(cfd,hdr,strlen(hdr))<0){ close(fd); return -1; }
  char b[4096]; ssize_t n; while((n=read(fd,b,sizeof b))>0){ t->pos+=n; if(write_all(cfd,b,(size_t)n)<0){ close(fd); return -1; } }
  close(fd); return 0; }
static void serve_log(int cfd){
  tailf_t t[3]={{g_log,0,1},{g_plog,0,1},{g_syslog,0,1}}; const char*hello="mdj_netd log stream: checker, player, syslog (kernel via klogd). Ctrl-C to leave.\n"; write_all(cfd,hello,strlen(hello));
  for(;;){ for(int i=0;i<3;i++) if(tail_send(cfd,&t[i],16384)<0) return;
    /* the client going away shows up as readable (EOF) */
    fd_set r; FD_ZERO(&r); FD_SET(cfd,&r); struct timeval tv={0,250000}; if(select(cfd+1,&r,0,0,&tv)>0){ char c; if(read(cfd,&c,1)<=0) return; } }
}

/* ---------------- files / control ---------------- */
/* a process whose name (the kernel's comm, 15 characters at most) begins mdj_player: the baked player, or a pushed one (comm
 * "mdj_player.over"). Read from /proc/PID/stat, "PID (comm) ...": the stock kernel, 2.6.31, has no /proc/PID/comm (Linux 2.6.33
 * added it), so RESTART found no player on the unit and the beacon said player=0 (FINDINGS Addendum 61 §1; DECISIONS Q96) */
static int is_player(const char*pid){ char p[320], c[96]={0}; snprintf(p,sizeof p,"/proc/%s/stat",pid); FILE*f=fopen(p,"r"); if(!f) return 0;
  const char*n=fgets(c,sizeof c,f)?strchr(c,'('):0; fclose(f); return n&&!strncmp(n+1,"mdj_player",10); }
static int kill_player(int sig){ DIR*d=opendir("/proc"); if(!d) return -1; struct dirent*e; int killed=0;
  while((e=readdir(d))){ if(!isdigit((unsigned char)e->d_name[0])||!is_player(e->d_name)) continue;
    pid_t pid=(pid_t)atoi(e->d_name); if(pid!=getpid()&&kill(pid,sig)==0) killed=pid; }
  closedir(d); return killed; }
static void reply(int cfd,const char*s){ write_all(cfd,s,strlen(s)); }
static void serve_files(int cfd){
  char line[600]; if(read_line(cfd,line,sizeof line,10000)<0) return; char cmd[16]={0}, path[512]={0}; long long size=-1;
  sscanf(line,"%15s %511s %lld",cmd,path,&size);
  if(!strcmp(cmd,"GET")){ int fd=open(path,O_RDONLY); if(fd<0){ char e[600]; snprintf(e,sizeof e,"ERR %s\n",strerror(errno)); reply(cfd,e); return; }
    reply(cfd,"OK\n"); char b[16384]; ssize_t n; while((n=read(fd,b,sizeof b))>0) if(write_all(cfd,b,(size_t)n)<0) break; close(fd); return; }
  if(!strcmp(cmd,"PUT")){ if(size<0||size>(64<<20)){ reply(cfd,"ERR size\n"); return; }
    /* PUT writes only under /tmp (RAM: the override, the stick the stock app mounts at /tmp/0) and never through a
     * '..' component or a symlink at the file's own name: a root arbitrary-path write would be as brick-capable as the
     * shell (SAFETY E2), so the files service is kept to what hot-deploy needs. The temp file is created fresh (unlinked,
     * then opened O_EXCL|O_NOFOLLOW) and renamed over PATH, which replaces a link there rather than following it.
     * O_NOFOLLOW covers the last component only: a symlinked folder under /tmp/ is followed, and only a root shell can
     * plant one (Addendum 58's sixth review, input-1). */
    if(strncmp(path,"/tmp/",5)||strstr(path,"/../")||!strcmp(path+strlen(path)-3,"/..")){ reply(cfd,"ERR PUT is allowed under /tmp/ only\n"); return; }
    char tmp[560]; snprintf(tmp,sizeof tmp,"%s.tmp",path); unlink(tmp);
    int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0755); if(fd<0){ char e[600]; snprintf(e,sizeof e,"ERR %s\n",strerror(errno)); reply(cfd,e); return; }
    reply(cfd,"GO\n"); long long got=0; char b[16384];
    while(got<size){ ssize_t n=read(cfd,b,(size_t)((size-got)<(long long)sizeof b?(size-got):(long long)sizeof b)); if(n<=0) break; if(write_all(fd,b,(size_t)n)<0) break; got+=n; }
    close(fd); if(got!=size){ unlink(tmp); reply(cfd,"ERR short\n"); return; }
    if(rename(tmp,path)<0){ char e[600]; snprintf(e,sizeof e,"ERR %s\n",strerror(errno)); reply(cfd,e); unlink(tmp); return; }
    char ok[600]; snprintf(ok,sizeof ok,"OK %lld %s\n",got,path); reply(cfd,ok); logf_("PUT %s (%lld bytes)",path,got); return; }
  if(!strcmp(cmd,"LS")){ DIR*d=opendir(path[0]?path:"/"); if(!d){ char e[600]; snprintf(e,sizeof e,"ERR %s\n",strerror(errno)); reply(cfd,e); return; } reply(cfd,"OK\n");
    struct dirent*e; while((e=readdir(d))){ char p[1100]; snprintf(p,sizeof p,"%s/%s",path,e->d_name); struct stat st; if(lstat(p,&st)<0) continue;
      char l[1200]; snprintf(l,sizeof l,"%06o %10lld %s%s\n",st.st_mode&0177777,(long long)st.st_size,e->d_name,S_ISDIR(st.st_mode)?"/":""); reply(cfd,l); } closedir(d); return; }
  if(!strcmp(cmd,"RESTART")||!strcmp(cmd,"KILL")){ if(!strcmp(cmd,"RESTART")) chmod(g_override,0755);
    int k=kill_player(SIGTERM); char o[128]; snprintf(o,sizeof o,"OK killed %d%s\n",k,access(g_override,X_OK)==0?" (override armed)":""); reply(cfd,o); logf_("%s -> player pid %d",cmd,k); return; }
  if(!strcmp(cmd,"SHOT")){ int fd=open(g_fb,O_RDONLY); if(fd<0){ char e[600]; snprintf(e,sizeof e,"ERR %s\n",strerror(errno)); reply(cfd,e); return; }
    struct fb_var_screeninfo v; struct fb_fix_screeninfo fx; unsigned w=480,h=272,bpp=16,stride=960,yoff=0;
    if(ioctl(fd,FBIOGET_VSCREENINFO,&v)==0&&ioctl(fd,FBIOGET_FSCREENINFO,&fx)==0){ w=v.xres; h=v.yres; bpp=v.bits_per_pixel; stride=fx.line_length; yoff=v.yoffset;
      if(bpp==16&&((w==272&&h==480)||(fx.smem_len==0x3FC00&&w!=480))){ w=480; h=272; stride=960; } }   /* the mdj_fb.h quirk */
    char hdr[128]; snprintf(hdr,sizeof hdr,"OK %u %u %u %u\n",w,h,bpp,stride); reply(cfd,hdr);
    lseek(fd,(off_t)yoff*stride,SEEK_SET); size_t left=(size_t)stride*h; char b[16384];
    while(left){ ssize_t n=read(fd,b,left<sizeof b?left:sizeof b); if(n<=0) break; if(write_all(cfd,b,(size_t)n)<0) break; left-=(size_t)n; } close(fd); return; }
  if(!strcmp(cmd,"DMESG")){ static char kb[65536]; int n=klogctl(3,kb,sizeof kb-1); if(n<0){ char e[200]; snprintf(e,sizeof e,"ERR %s\n",strerror(errno)); reply(cfd,e); return; } reply(cfd,"OK\n"); write_all(cfd,kb,(size_t)n); return; }
  if(!strcmp(cmd,"PING")){ reply(cfd,"OK mdj_netd\n"); return; }
  reply(cfd,"ERR unknown command (GET path | PUT path size | LS path | RESTART | KILL | SHOT | DMESG | PING)\n");
}

/* ---------------- network bring-up + beacon ---------------- */
typedef struct { char name[IFNAMSIZ]; int64_t seen_ms; int dhcp, zcip; } nif_t;
static nif_t g_if[8]; static int g_nif=0;
static int if_has_addr(const char*name){ int s=socket(AF_INET,SOCK_DGRAM,0); if(s<0) return 0; struct ifreq r; memset(&r,0,sizeof r); memcpy(r.ifr_name,name,strnlen(name,IFNAMSIZ-1));
  int ok=ioctl(s,SIOCGIFADDR,&r)==0; close(s); return ok; }
static void netwatch(void){
  if(g_nonet){ return; }
  DIR*d=opendir(g_netdir); if(!d){ return; }
  struct dirent*e;
  while((e=readdir(d))){ if(strncmp(e->d_name,"eth",3)&&strncmp(e->d_name,"usb",3)) continue; int k; for(k=0;k<g_nif;k++) if(!strcmp(g_if[k].name,e->d_name)) break;
    if(k==g_nif&&g_nif<8&&strlen(e->d_name)<IFNAMSIZ){ strncpy(g_if[g_nif].name,e->d_name,IFNAMSIZ-1); g_if[g_nif].name[IFNAMSIZ-1]=0; g_if[g_nif].seen_ms=now_ms(); g_if[g_nif].dhcp=g_if[g_nif].zcip=0; g_nif++; logf_("interface %s appeared",e->d_name); } }
  closedir(d);
  for(int k=0;k<g_nif;k++){ nif_t*n=&g_if[k]; char cmd[256];
    if(!n->dhcp){ char c2[200]; snprintf(c2,sizeof c2,g_udhcpc,n->name); snprintf(cmd,sizeof cmd,"ifconfig %s up; %s",n->name,c2); spawn_sh(cmd); n->dhcp=1; logf_("%s: %s",n->name,cmd); }
    else if(!n->zcip&&now_ms()-n->seen_ms>25000&&!if_has_addr(n->name)){ snprintf(cmd,sizeof cmd,g_zcip,n->name); spawn_sh(cmd); n->zcip=1; logf_("%s: no DHCP lease in 25 s -> link-local: %s",n->name,cmd); } }
}
static int player_pid(void){ DIR*d=opendir("/proc"); if(!d) return 0; struct dirent*e; int pid=0;
  while((e=readdir(d))&&!pid) if(isdigit((unsigned char)e->d_name[0])&&is_player(e->d_name)) pid=atoi(e->d_name);
  closedir(d); return pid; }
static void beacon(int us){
  char ips[256]="", brd[8][24]; int nb=0; { int s=socket(AF_INET,SOCK_DGRAM,0); if(s>=0){ struct ifreq rq[16]; struct ifconf c={.ifc_len=sizeof rq,.ifc_req=rq};
      if(ioctl(s,SIOCGIFCONF,&c)==0){ int n=c.ifc_len/(int)sizeof(struct ifreq); for(int i=0;i<n;i++){ struct sockaddr_in*a=(struct sockaddr_in*)&rq[i].ifr_addr; if(a->sin_family!=AF_INET) continue;
          char ip[24]; snprintf(ip,sizeof ip,"%s",inet_ntoa(a->sin_addr)); if(!strcmp(ip,"127.0.0.1")) continue; if(ips[0]) strncat(ips,",",sizeof ips-strlen(ips)-1); strncat(ips,ip,sizeof ips-strlen(ips)-1);
          struct ifreq b=rq[i]; if(nb<8&&ioctl(s,SIOCGIFBRDADDR,&b)==0){ struct sockaddr_in*ba=(struct sockaddr_in*)&b.ifr_broadaddr; snprintf(brd[nb++],24,"%s",inet_ntoa(ba->sin_addr)); } } } close(s); } }
  char build[80]="?"; { FILE*f=fopen(g_build,"r"); if(f){ if(fgets(build,sizeof build,f)){ build[strcspn(build,"\r\n")]=0; } fclose(f); } }
  struct sysinfo si; sysinfo(&si);
  char msg[512]; snprintf(msg,sizeof msg,"MDJ-NETD 1 unit=0x%02x ip=%s build=%s up=%ld player=%d base=%d\n",g_unit<0?0:g_unit,ips[0]?ips:"none",build,si.uptime,player_pid(),g_base);
  struct sockaddr_in a={0}; a.sin_family=AF_INET; a.sin_port=htons((uint16_t)(g_base+1));
  if(g_beacon_addr){ a.sin_addr.s_addr=inet_addr(g_beacon_addr); sendto(us,msg,strlen(msg),0,(struct sockaddr*)&a,sizeof a); return; }
  a.sin_addr.s_addr=htonl(INADDR_BROADCAST); sendto(us,msg,strlen(msg),0,(struct sockaddr*)&a,sizeof a);
  for(int i=0;i<nb;i++){ a.sin_addr.s_addr=inet_addr(brd[i]); sendto(us,msg,strlen(msg),0,(struct sockaddr*)&a,sizeof a); }
}

int main(int argc,char**argv){
  for(int i=1;i<argc;i++){ const char*a=argv[i]; const char*v=(i+1<argc)?argv[i+1]:"";
    if(!strcmp(a,"--base")){ g_base=atoi(v); i++; } else if(!strcmp(a,"--log")){ g_log=v; i++; } else if(!strcmp(a,"--plog")){ g_plog=v; i++; }
    else if(!strcmp(a,"--syslog")){ g_syslog=v; i++; } else if(!strcmp(a,"--override")){ g_override=v; i++; } else if(!strcmp(a,"--fb")){ g_fb=v; i++; }
    else if(!strcmp(a,"--netdir")){ g_netdir=v; i++; } else if(!strcmp(a,"--build")){ g_build=v; i++; } else if(!strcmp(a,"--unit")){ g_unit=(int)strtol(v,0,0); i++; }
    else if(!strcmp(a,"--beacon-addr")){ g_beacon_addr=v; i++; } else if(!strcmp(a,"--no-net")) g_nonet=1; else if(!strcmp(a,"--once")) g_once=1;
    else if(!strcmp(a,"--udhcpc")){ g_udhcpc=v; i++; } else if(!strcmp(a,"--zcip")){ g_zcip=v; i++; } else if(!strcmp(a,"--shell")){ g_shell=v; i++; }
    else if(!strcmp(a,"--token-str")){ snprintf(g_token,sizeof g_token,"%s",v); i++; }
    else if(!strcmp(a,"--token-file")){ FILE*f=fopen(v,"r"); if(f){ if(fgets(g_token,sizeof g_token,f)) g_token[strcspn(g_token,"\r\n")]=0; else g_token[0]=0; fclose(f); } i++; }
    else { fprintf(stderr,"mdj_netd: unknown option %s\n",a); return 2; } }
  { /* the token is the first line of the MDJ_NET file as the owner typed it: trim surrounding whitespace on this end
       exactly as the PC client does, so a stray space or tab can't make every AUTH fail */
    char*s=g_token; while(*s==' '||*s=='\t') s++; if(s!=g_token) memmove(g_token,s,strlen(s)+1);
    size_t n=strlen(g_token); while(n&&(g_token[n-1]==' '||g_token[n-1]=='\t')) g_token[--n]=0; }
  if(g_token[0]) logf_("auth: shell/log/files require a token (AUTH <token> as the first line); the beacon is open");
  else logf_("auth: NO TOKEN — the shell and the files service are DISABLED (fail closed); beacon and log only. Put a token on the first line of the MDJ_NET file");
  signal(SIGCHLD,SIG_IGN); signal(SIGPIPE,SIG_IGN);
  int ls=listen_tcp(g_base), ll=listen_tcp(g_base+2), lf=listen_tcp(g_base+3);
  int us=socket(AF_INET,SOCK_DGRAM,0); { int one=1; setsockopt(us,SOL_SOCKET,SO_BROADCAST,&one,sizeof one); }
  if(ls<0||ll<0||lf<0||us<0){ logf_("cannot listen on %d/%d/%d: %s",g_base,g_base+2,g_base+3,strerror(errno));
    /* close the ones that did open (Addendum 41 static analysis; process-exit would reclaim them, but be tidy) */
    if(ls>=0){ close(ls); }
    if(ll>=0){ close(ll); }
    if(lf>=0){ close(lf); }
    if(us>=0){ close(us); }
    return 1; }
  logf_("up: shell %d, beacon udp %d, log %d, files %d",g_base,g_base+1,g_base+2,g_base+3);
  int64_t next=0; int served=0;
  for(;;){
    fd_set r; FD_ZERO(&r); FD_SET(ls,&r); FD_SET(ll,&r); FD_SET(lf,&r); int mx=ls; if(ll>mx) mx=ll; if(lf>mx) mx=lf;
    struct timeval tv={0,500000}; int n=select(mx+1,&r,0,0,&tv); if(n<0&&errno!=EINTR) break;
    if(now_ms()>=next){ next=now_ms()+2000; netwatch(); beacon(us); }
    int which[3]={ls,ll,lf};
    for(int k=0;k<3;k++) if(n>0&&FD_ISSET(which[k],&r)){ int c=accept(which[k],0,0); if(c<0) continue; served++;
      pid_t p=fork(); if(p==0){ close(ls); close(ll); close(lf); close(us);
        if(auth_ok(c,k)){ if(k==0) serve_shell(c); else if(k==1) serve_log(c); else serve_files(c); }
        close(c); _exit(0); }
      close(c); }
    if(g_once&&served>=3) break;
  }
  return 0;
}
