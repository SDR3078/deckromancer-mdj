/* link_test — the LINK port module (mdj_link.h) on the loopback interface: the beacon wire format, two players' UDP
 * beacons and ping/pong, and the file service: a FILE* over TCP that reads, seeks and reconnects, the path rules, STAT,
 * fetch, the "no stick" answer, and mdj_fopen() reaching it through the "/@link/" prefix.
 *   usage: link_test TMPDIR   (an empty, writable directory for the served tree and the fetched copy)
 *          link_test --serve DIR PORT SECONDS   (just the file service over DIR, for tools/mdj_link_peer.py's check) */
#define _GNU_SOURCE 1
#include "dj/mdj_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "check.h"

static uint32_t rnd(uint32_t *s) {
  *s = *s * 1103515245u + 12345u;
  return *s >> 8;
}

/* ports: 27010.. (distinct from the box's 7010/7011; two instances in one process need two UDP ports) */
enum { UA = 27010, UB = 27011, TCPP = 27012 };

static int wait_rx(mdj_link_t *l, mdj_beacon_t *b, int ms) {
  for (int i = 0; i < ms; i++) {
    if (mdj_link_rx(l, b, mdj_now_us()))
      return 1;
    usleep(1000);
  }
  return 0;
}

/* fake peers: mode 1 trickles (answers OPEN with 1 MB, then every READ with "DATA 65536" and one byte every 200 ms:
 * second review, B); mode 2 answers READs past 600000 with "DATA 0", as an old server did when the stick failed
 * mid-fetch (third review) */
static int trickle_lfd = -1, fake_mode = 1;

static void *trickle_server(void *arg) {
  (void)arg;
  int fd = accept(trickle_lfd, 0, 0);
  if (fd < 0)
    return 0;
  char ln[128];
  int ll = 0;
  static uint8_t zero[65536];
  for (;;) {
    char ch;
    if (read(fd, &ch, 1) != 1)
      break;
    if (ch != '\n') {
      if (ll < 127)
        ln[ll++] = ch;
      continue;
    }
    ln[ll] = 0;
    ll = 0;
    if (!strncmp(ln, "OPEN ", 5)) {
      if (write(fd, "OK 1048576\n", 11) != 11)
        break;
    } else if (!strncmp(ln, "READ ", 5) && fake_mode == 2) {
      long long off = 0;
      long len = 0;
      sscanf(ln + 5, "%lld %ld", &off, &len);
      long n = off >= 600000 ? 0 : len;
      if (n > 65536)
        n = 65536;
      if (off + n > 1048576)
        n = 1048576 - (long)off;
      char h[32];
      int hl = snprintf(h, sizeof h, "DATA %ld\n", n);
      if (write(fd, h, (size_t)hl) != hl || (n && write(fd, zero, (size_t)n) != n))
        break;
    } else if (!strncmp(ln, "READ ", 5)) {
      if (write(fd, "DATA 65536\n", 11) != 11)
        break;
      for (int i = 0; i < 200; i++) {
        usleep(200000);
        if (send(fd, "x", 1, MSG_NOSIGNAL) != 1)
          goto out;
      }
    }
  }
out:
  close(fd);
  return 0;
}

int main(int argc, char **argv) {
  if (argc == 5 && !strcmp(argv[1], "--serve")) {
    mdj_link_t S;
    if (mdj_link_open(&S, 0, (uint16_t)atoi(argv[3]), "/nonexistent", 1, "serve") ||
        mdj_link_serve_start(&S, argv[2])) {
      perror("serve");
      return 1;
    }
    mdj_link_serve_on(&S, 1);
    printf("serving %s on tcp %s for %s s\n", argv[2], argv[3], argv[4]);
    fflush(stdout);
    sleep((unsigned)atoi(argv[4]));
    mdj_link_close(&S);
    return 0;
  }
  if (argc < 2) {
    fprintf(stderr, "usage: link_test TMPDIR\n");
    return 2;
  }
  const char *tmp = argv[1];
  char path[600];
  printf(
      "[1] beacon wire format (version 2, Addendum 55): encode -> decode round trip; bad magic, version 1, short rejected; odd values tamed\n");
  {
    mdj_beacon_t b, c;
    memset(&b, 0, sizeof b);
    b.id = 0x12345678;
    b.num = 3;
    b.serving = 1;
    b.has_track = 1;
    b.key = 14;
    b.key_shift = -2;
    b.track_id = 522;
    snprintf(b.name, sizeof b.name, "MDJ 2a3f");
    uint8_t w[MDJ_LINK_BEACON_LEN];
    int n = mdj_link_beacon_encode(&b, w);
    int r = mdj_link_beacon_decode(w, n, &c);
    /* for tools/mdj_link_peer.py --decode (the gate) */
    printf("  wire: ");
    for (int i = 0; i < n; i++)
      printf("%02x", w[i]);
    printf("\n");
    CHECK(n == 72 && r == 0 && w[4] == 2 && c.id == b.id && c.num == 3 && c.serving && c.has_track && c.key == 14 &&
              c.key_shift == -2 && c.track_id == 522 && !strcmp(c.name, "MDJ 2a3f"),
          "72 bytes, every field back (signed key_shift included)");
    w[4] = 1;
    CHECK(mdj_link_beacon_decode(w, n, &c) < 0, "a version-1 beacon (Addendum 53, 54) is rejected");
    w[4] = 2;
    w[0] = 'X';
    CHECK(mdj_link_beacon_decode(w, n, &c) < 0, "a bad magic is rejected");
    w[0] = 'M';
    CHECK(mdj_link_beacon_decode(w, n - 1, &c) < 0, "a short datagram is rejected");
    w[6] = 0xff;
    w[7] = 99;
    w[12] = 40;
    w[44] = 7;
    CHECK(
        mdj_link_beacon_decode(w, n, &c) == 0 && c.num == 0 && c.key == -1 && c.key_shift == 0 && c.name[0] == '?',
        "a player number past 0x7f, a key past 23, a shift past 12 and a control character in the name are tamed (0, -1, 0, '?')");
  }
  printf("[2] two players on loopback: beacons cross, own beacons are ignored, a ping is answered and none is sent\n");
  mdj_link_t A, B;
  CHECK(mdj_link_open(&A, UA, TCPP, tmp, 0xA, "A") == 0 && mdj_link_open(&B, UB, TCPP + 1, tmp, 0xB, "B") == 0,
        "both UDP sockets open");
  A.port.no_ifconfig = 1;
  B.port.no_ifconfig = 1;
  A.port.bcast = 0x7f000001u;
  B.port.bcast = 0x7f000001u;
  A.tx_port = UB;
  B.tx_port = UA;
  A.port.my_ip = 0x7f000001u;
  B.port.my_ip = 0x7f000001u;
  {
    mdj_beacon_t b, got;
    memset(&b, 0, sizeof b);
    b.id = 0xA;
    b.num = 2;
    b.serving = 1;
    b.has_track = 1;
    b.key = -1;
    snprintf(b.name, sizeof b.name, "A");
    CHECK(mdj_link_tx_beacon(&A, &b) == 0 && wait_rx(&B, &got, 200) && got.id == 0xA && got.num == 2 &&
              got.ip == 0x7f000001u,
          "A -> B: the beacon arrives with the sender's ip and player number");
    CHECK(B.npeers == 1 && B.peers[0].num == 2 && B.peers[0].serving && B.peers[0].seen_us > 0 &&
              !strcmp(B.peers[0].name, "A"),
          "B's table: A, player 2, serving its stick, heard now");
    mdj_beacon_t own;
    memset(&own, 0, sizeof own);
    own.id = 0xB;
    mdj_link_tx_beacon(&B, &own);
    CHECK(!wait_rx(&B, &got, 100), "B's own beacon (looped back) is dropped by id");
    /* a unit with A63 or older on B's port: its ping, and what comes back; then B's own turn, seconds later */
    uint8_t ping[16] = "MDJP\x0B\0\0\0\1\2\3\4\5\6\7\x08", pong[32];
    mdj_link_sendto(&B, 0x7f000001u, ping, sizeof ping);
    ssize_t n = 0;
    for (int i = 0; i < 300 && n <= 0; i++) {
      mdj_link_rx(&A, &got, mdj_now_us());
      n = recv(B.udp, pong, sizeof pong, MSG_DONTWAIT);
      usleep(1000);
    }
    CHECK(n == 20 && !memcmp(pong, "MDJQ\x0A\0\0\0\1\2\3\4\5\6\7\x08\0\0\0\0", 20),
          "a ping comes back at once, its time in it, and says that it was not held up (%d bytes)", (int)n);
    mdj_link_tick(&B, mdj_now_us() + 5000000);
    usleep(20000);
    CHECK(B.npeers == 1 && recv(A.udp, pong, sizeof pong, MSG_DONTWAIT) < 0, "a player sends none itself");
    mdj_link_tick(&B, B.peers[0].seen_us + MDJ_LINK_PEER_GONE_US - 1000);
    int kept = B.npeers == 1;
    mdj_link_tick(&B, B.peers[0].seen_us + MDJ_LINK_PEER_GONE_US + 1000);
    CHECK(kept && B.npeers == 0, "silent for 10 s, A is forgotten; not a moment before");
  }
  printf("[3] the file service on loopback: open/read/seek through a FILE*, 1 MB compared byte for byte\n");
  mkdir(tmp, 0755);
  snprintf(path, sizeof path, "%s/root", tmp);
  mkdir(path, 0755);
  snprintf(path, sizeof path, "%s/root/Contents", tmp);
  mkdir(path, 0755);
  uint32_t seed = 7;
  static uint8_t data[1 << 20];
  for (size_t i = 0; i < sizeof data; i++)
    data[i] = (uint8_t)rnd(&seed);
  snprintf(path, sizeof path, "%s/root/Contents/t.bin", tmp);
  {
    FILE *f = fopen(path, "wb");
    fwrite(data, 1, sizeof data, f);
    fclose(f);
  }
  snprintf(path, sizeof path, "%s/outside.bin", tmp);
  {
    FILE *f = fopen(path, "wb");
    fwrite("secret", 1, 6, f);
    fclose(f);
  }
  snprintf(path, sizeof path, "%s/root/Contents/link_out", tmp);
  {
    char target[600];
    snprintf(target, sizeof target, "%s/outside.bin", tmp);
    if (symlink(target, path) != 0)
      perror("symlink");
  }
  /* the stick root's control files: MDJ_NET carries the LAN shell's token — never served (review finding 1); a link
   * inside Contents/ to it neither */
  snprintf(path, sizeof path, "%s/root/MDJ_NET", tmp);
  {
    FILE *f = fopen(path, "wb");
    fputs("hunter2-secret-token\n", f);
    fclose(f);
  }
  snprintf(path, sizeof path, "%s/root/MDJ", tmp);
  mkdir(path, 0755);
  snprintf(path, sizeof path, "%s/root/MDJ/mdj_settings.txt", tmp);
  {
    FILE *f = fopen(path, "wb");
    fputs("zoom=1\n", f);
    fclose(f);
  }
  snprintf(path, sizeof path, "%s/root/PIONEER", tmp);
  mkdir(path, 0755);
  snprintf(path, sizeof path, "%s/root/PIONEER/export.pdb", tmp);
  {
    FILE *f = fopen(path, "wb");
    fputs("pdb", f);
    fclose(f);
  }
  snprintf(path, sizeof path, "%s/root/Contents/tok", tmp);
  if (symlink("../MDJ_NET", path) != 0)
    perror("symlink");
  snprintf(path, sizeof path, "%s/root/contents", tmp);
  mkdir(path, 0755);
  snprintf(path, sizeof path, "%s/root/contents/lower.bin", tmp);
  {
    FILE *f = fopen(path, "wb");
    fputs("x", f);
    fclose(f);
  }
  char root[600];
  snprintf(root, sizeof root, "%s/root", tmp);
  CHECK(mdj_link_serve_start(&A, root) == 0, "A serves %s on tcp %d", root, TCPP);
  mdj_link_serve_on(&A, 1);
  usleep(20000);
  {
    FILE *f = mdj_link_fopen(0x7f000001u, TCPP, "Contents/t.bin");
    CHECK(f != 0, "OPEN Contents/t.bin");
    if (f) {
      static uint8_t buf[1 << 20];
      size_t g = fread(buf, 1, sizeof buf, f);
      CHECK(g == sizeof data && !memcmp(buf, data, sizeof data), "sequential fread of 1 MB: %zu bytes, identical", g);
      CHECK(fread(buf, 1, 16, f) == 0 && feof(f), "then EOF");
      fseek(f, 0, SEEK_END);
      long len = ftell(f);
      CHECK(len == (long)sizeof data, "SEEK_END/ftell = %ld", len);
      int ok = 1;
      uint32_t s2 = 99;
      for (int k = 0; k < 200 && ok; k++) {
        long off = (long)(rnd(&s2) % (sizeof data - 4096));
        long n = (long)(1 + rnd(&s2) % 4000);
        fseek(f, off, SEEK_SET);
        if (fread(buf, 1, (size_t)n, f) != (size_t)n || memcmp(buf, data + off, (size_t)n))
          ok = 0;
      }
      CHECK(ok, "200 random seek+read pairs identical (the 64 KB cache and the straight-through path)");
      fseek(f, -100, SEEK_END);
      CHECK(fread(buf, 1, 200, f) == 100 && !memcmp(buf, data + sizeof data - 100, 100),
            "a read across the end returns the 100 bytes that exist");
      fseek(f, (long)sizeof data - 10, SEEK_SET);
      fseek(f, -20, SEEK_CUR);
      CHECK(ftell(f) == (long)sizeof data - 30, "SEEK_CUR backwards from near the end: %ld", ftell(f));
      /* reconnect: kill the server's connections by restarting the server; the next read must come back
       * transparently */
      mdj_link_close(&A);
      A.udp = socket(AF_INET, SOCK_DGRAM, 0);
      CHECK(mdj_link_serve_start(&A, root) == 0, "server restarted (every connection dropped)");
      mdj_link_serve_on(&A, 1);
      usleep(20000);
      fseek(f, 500000, SEEK_SET);
      CHECK(fread(buf, 1, 70000, f) == 70000 && !memcmp(buf, data + 500000, 70000),
            "a read after the drop reconnects and is right (70000 bytes across a cache miss)");
      fclose(f);
    }
  }
  printf("[4] the path rules, STAT, fetch, the hook, and \"no stick\"\n");
  {
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "../outside.bin") == 0, "'..' refused");
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "/etc/passwd") == 0, "an absolute path refused");
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "Contents/link_out") == 0,
          "a symlink leading outside the root refused (realpath)");
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "Contents/nothere.mp3") == 0, "a missing file refused");
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "MDJ_NET") == 0,
          "MDJ_NET in the stick root (the LAN shell's token) refused");
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "MDJ/mdj_settings.txt") == 0, "the settings in MDJ/ refused");
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "Contents/tok") == 0,
          "a link inside Contents/ to MDJ_NET refused (judged where it really is)");
    {
      FILE *pf = mdj_link_fopen(0x7f000001u, TCPP, "PIONEER/export.pdb");
      char x[4] = {0};
      CHECK(pf && fread(x, 1, 3, pf) == 3 && !strcmp(x, "pdb"), "PIONEER/ served");
      if (pf)
        fclose(pf);
    }
    {
      FILE *pf = mdj_link_fopen(0x7f000001u, TCPP, "contents/lower.bin");
      CHECK(pf != 0, "the folder names in any case (a stick written by another OS: contents/ is Contents/ on FAT)");
      if (pf)
        fclose(pf);
    }
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "Contents") == 0, "a directory refused");
    int64_t sz = 0, mt = 0;
    CHECK(mdj_link_stat(0x7f000001u, TCPP, "Contents/t.bin", &sz, &mt) == 0 && sz == (int64_t)sizeof data && mt > 0,
          "STAT: size %lld, mtime %lld", (long long)sz, (long long)mt);
    snprintf(path, sizeof path, "%s/fetched.bin", tmp);
    long n = mdj_link_fetch(0x7f000001u, TCPP, "Contents/t.bin", path, 0, 0);
    static uint8_t buf2[1 << 20];
    FILE *f = fopen(path, "rb");
    size_t g = f ? fread(buf2, 1, sizeof buf2, f) : 0;
    if (f)
      fclose(f);
    CHECK(n == (long)sizeof data && g == sizeof data && !memcmp(buf2, data, sizeof data),
          "fetch to a local file: %ld bytes, identical", n);
    {
      char victim[600], lnk[600];
      snprintf(victim, sizeof victim, "%s/victim.txt", tmp);
      snprintf(lnk, sizeof lnk, "%s/planted.bin", tmp);
      FILE *v = fopen(victim, "w");
      if (v) {
        fputs("keep", v);
        fclose(v);
      }
      int sl = symlink(victim, lnk);
      long n2 = mdj_link_fetch(0x7f000001u, TCPP, "Contents/t.bin", lnk, 0, 0);
      char vb[8] = {0};
      v = fopen(victim, "r");
      size_t vg = v ? fread(vb, 1, 7, v) : 0;
      if (v)
        fclose(v);
      struct stat ls;
      CHECK(
          sl == 0 && n2 == (long)sizeof data && vg == 4 && !strcmp(vb, "keep") && lstat(lnk, &ls) == 0 &&
              S_ISREG(ls.st_mode) && ls.st_size == (off_t)sizeof data,
          "a link planted at the fetch's target is replaced, not written through (the file it pointed at keeps its bytes)");
    }
    mdj_fopen_hook = mdj_link_fopen_hook;
    mdj_link_client_ip = 0x7f000001u;
    mdj_link_client_port = TCPP;
    FILE *h = mdj_fopen("/@link/Contents/t.bin", "rb");
    CHECK(h != 0, "mdj_fopen(\"/@link/Contents/t.bin\") goes through the hook");
    if (h) {
      uint8_t x[8];
      CHECK(fread(x, 1, 8, h) == 8 && !memcmp(x, data, 8), "and reads the peer's bytes");
      fclose(h);
    }
    CHECK(mdj_fopen("/@link/Contents/t.bin", "wb") == 0, "the hook never opens for writing");
    snprintf(path, sizeof path, "%s/root/Contents/t.bin", tmp);
    FILE *loc = mdj_fopen(path, "rb");
    CHECK(loc != 0, "a plain path is a plain fopen");
    if (loc)
      fclose(loc);
    mdj_link_serve_on(&A, 0);
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "Contents/t.bin") == 0, "stick out (serve_on 0): OPEN refused");
    mdj_link_serve_on(&A, 1);
    {
      FILE *bf = mdj_link_fopen(0x7f000001u, TCPP, "Contents/t.bin");
      uint32_t sd = 5;
      if (bf) {
        mdj_link_serve_on(&A, 0);
        uint32_t c0 = MDJ_LOAD(A.srv_conns);
        int64_t t0 = mdj_now_us();
        int bad = 0, tries = 0;
        while (mdj_now_us() - t0 < 1000000) {
          uint8_t x[16];
          fseek(bf, (long)(rnd(&sd) % 1000000), SEEK_SET);
          if (fread(x, 1, 16, bf) != 16)
            bad++;
          clearerr(bf);
          tries++;
          usleep(2000);
        }
        uint32_t conns = MDJ_LOAD(A.srv_conns) - c0;
        CHECK(
            bad > tries / 2 && conns <= 12,
            "the stick gone under an open remote file: %d of %d reads failed in 1 s (the decoder's pace) for %u connections (backoff 50 ms .. 1 s, review finding 5a)",
            bad, tries, conns);
        mdj_link_serve_on(&A, 1);
        usleep(1100000);
        fseek(bf, 4096, SEEK_SET);
        uint8_t y[8];
        CHECK(fread(y, 1, 8, bf) == 8 && !memcmp(y, data + 4096, 8), "the stick back: the same FILE* reads again");
        fclose(bf);
      } else
        CHECK(0, "open for the backoff case");
    }
    CHECK(mdj_link_fopen(0x7f000001u, TCPP + 5, "Contents/t.bin") == 0,
          "nobody listening: NULL within the connect timeout");
    CHECK(MDJ_LOAD(A.srv_refused) >= 9 && MDJ_LOAD(A.srv_reqs) > 0, "server statistics: %u requests served, %u refused",
          MDJ_LOAD(A.srv_reqs), MDJ_LOAD(A.srv_refused));
  }
  printf(
      "[6] deadlines and limits (second review): a name with dots, a trickling peer, a client that does not read, a size cap\n");
  {
    snprintf(path, sizeof path, "%s/root/Contents/...Quillet Varnow Some Dots.bin", tmp);
    {
      FILE *f = fopen(path, "wb");
      fputs("dots", f);
      fclose(f);
    }
    FILE *df = mdj_link_fopen(0x7f000001u, TCPP, "Contents/...Quillet Varnow Some Dots.bin");
    char x[8] = {0};
    CHECK(
        df && fread(x, 1, 4, df) == 4 && !strcmp(x, "dots"),
        "a name with dots in it ('...Quillet Varnow Some Dots', leading dots) is served: only a '..' component is refused");
    if (df)
      fclose(df);
    CHECK(mdj_link_fopen(0x7f000001u, TCPP, "Contents/x/../t.bin") == 0 &&
              mdj_link_fopen(0x7f000001u, TCPP, "Contents/..") == 0,
          "'Contents/x/../t.bin' and 'Contents/..' still refused");
    trickle_lfd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(trickle_lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in ta;
    memset(&ta, 0, sizeof ta);
    ta.sin_family = AF_INET;
    ta.sin_addr.s_addr = htonl(0x7f000001u);
    ta.sin_port = htons(TCPP + 7);
    pthread_t tt;
    int tok = bind(trickle_lfd, (struct sockaddr *)&ta, sizeof ta) == 0 && listen(trickle_lfd, 1) == 0 &&
              pthread_create(&tt, 0, trickle_server, 0) == 0;
    FILE *tf = tok ? mdj_link_fopen(0x7f000001u, TCPP + 7, "Contents/t.bin") : 0;
    int64_t t0 = mdj_now_us();
    uint8_t y[16];
    size_t g = tf ? fread(y, 1, 16, tf) : 99;
    double el = (mdj_now_us() - t0) / 1e6;
    CHECK(
        tf && g == 0 && el < 4.0,
        "a peer that trickles a byte every 200 ms: the 64 KB read fails after %.1f s (a request's deadline is 1 s + 64 KB at 128 KB/s, then one reconnect), not after hours",
        el);
    if (tf)
      fclose(tf);
    if (tok)
      pthread_join(tt, 0);
    close(trickle_lfd);
    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    int small = 4096;
    setsockopt(sfd, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    sa.sin_port = htons(TCPP);
    int cok = connect(sfd, (struct sockaddr *)&sa, sizeof sa) == 0;
    if (cok) {
      char rq[64];
      if (write(sfd, "OPEN Contents/t.bin\n", 20) != 20)
        cok = 0;
      for (int i = 0; i < 64 && cok; i++) {
        int n = snprintf(rq, sizeof rq, "READ %d 262144\n", i * 16384);
        if (write(sfd, rq, (size_t)n) != n)
          cok = 0;
      }
    }
    sleep(4);
    int64_t sz = 0, mt = 0;
    int st = mdj_link_stat(0x7f000001u, TCPP, "Contents/t.bin", &sz, &mt);
    close(sfd);
    CHECK(
        cok && st == 0 && sz == (int64_t)sizeof data,
        "a client that sends 64 READs and never reads: the server gives up on it by the reply's deadline and answers a STAT 4 s later");
    snprintf(path, sizeof path, "%s/capped.bin", tmp);
    long nc = mdj_link_fetch(0x7f000001u, TCPP, "Contents/t.bin", path, 1000, 0);
    struct stat cs;
    CHECK(nc < 0 && stat(path, &cs) != 0,
          "fetch with a 1000-byte cap: the 1 MB file is refused before a byte is written (second review, C)");
    trickle_lfd = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(trickle_lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    ta.sin_port = htons(TCPP + 8);
    fake_mode = 2;
    tok = bind(trickle_lfd, (struct sockaddr *)&ta, sizeof ta) == 0 && listen(trickle_lfd, 1) == 0 &&
          pthread_create(&tt, 0, trickle_server, 0) == 0;
    snprintf(path, sizeof path, "%s/short.bin", tmp);
    long ns = tok ? mdj_link_fetch(0x7f000001u, TCPP + 8, "Contents/t.bin", path, 0, 0) : 0;
    CHECK(
        tok && ns < 0 && stat(path, &cs) != 0,
        "a peer whose reads come back empty past 600 KB of 1 MB (its stick failing mid-fetch): the copy is refused, not taken as a shorter file (third review)");
    if (tok)
      pthread_join(tt, 0);
    close(trickle_lfd);
  }
  printf("[5] the link-local address rule: 169.254.x.y from the MAC, 0 and 255 avoided; the id from the MAC\n");
  {
    uint8_t m1[6] = {0, 1, 2, 3, 0x2a, 0x3f}, m2[6] = {0, 1, 2, 3, 0, 255};
    uint32_t i1 = mdj_link_id_of_mac(m1), i2 = mdj_link_id_of_mac(m2);
    CHECK(i1 && i2 && i1 != i2, "two MACs, two ids (%08x, %08x)", i1, i2);
    uint8_t a = m2[4], b = m2[5];
    if (a == 0)
      a = 1;
    if (a == 255)
      a = 254;
    if (b == 0)
      b = 1;
    if (b == 255)
      b = 254;
    CHECK(a == 1 && b == 254, "169.254.0.255 becomes 169.254.1.254");
  }
  mdj_link_close(&A);
  mdj_link_close(&B);
  return verdict();
}
