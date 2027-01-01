/* linkreply_test.c — the LINK file service sends a READ's reply in one piece (release A63's second step, its item 6;
 * DECISIONS Q291; FINDINGS Addendum 99 §2.6).
 *
 * The service (src/dj/mdj_link.h, mdj_link_serve_line) wrote a READ's reply line ("DATA n\n") and its bytes with two
 * writes. With Nagle on its socket the bytes, a segment smaller than a full one, waited for the client's ACK of the
 * line, which the client's TCP delays (about 40 ms on Linux): measured here, 41 ms a small READ on loopback (release
 * A63's first step saw it, STEP1_A63.md); a 64 KiB READ, whose bytes go in full-size segments that the client ACKs at
 * once, did not wait (0.1 ms either way). Now the line and the bytes go out in one write. The bytes on the wire are the
 * same.
 *
 *   linkreply_test TMPDIR [PORT]     (an empty, writable directory: a small tree is served from it on loopback)
 *
 *   [1] the wire: a READ's reply read raw from the socket is "DATA n\n" and the file's n bytes, nothing else, for a
 *       small READ, a 64 KiB one, one past the file's end (DATA 0) and one cut at MDJ_LINK_MAXREAD
 *   [2] 40 small READs (5,000 B, a cover's size) through the player's client (mdj_link_file_fetch, one connection, as
 *       mdj_link_get and the loader read): their bytes right, and all of them within 400 ms (10 ms each; written apart
 *       they took 41 ms each, 1.65 s: the check that fails without the fix)
 *   [3] a 2 MiB file read through mdj_link_fopen in 64 KiB pieces (the client's cache: an MP3's frame index over LINK),
 *       32 READs: the bytes right, within 600 ms (3 ms on the host, 7 ms as ARMv5 under qemu-arm, with the fix and
 *       without it: a bound against a slower way)
 * Since release A63's fix round (its review's finding 3; FINDINGS Addendum 99 §5.3), the file service's four places: a
 * load over LINK failed although the other player was there and well, its next file's connection turned away in the
 * moment before the last one's place was free.
 *   [4] the client: turned away once (the connection taken and closed, as A62's service does with its places taken), it
 *       asks once more: a file opened and read, a STAT, a cover (mdj_link_get), two connections each; turned away every
 *       time it gives up after two, within 300 ms, no answer (ETIMEDOUT); a peer that takes the connection and never
 *       answers is not asked twice
 *   [5] the service: its four places taken, one of them closed while it is busy with a read, a new connection right
 *       after: served (it took the new one before it let the closed one go); with four open and none closed a fifth is
 *       turned away, as before
 *   [4] too (the second review of A63, its L4): a peer that answers a cover's OPEN and then nothing: its READ is cut at
 *       the row's deadline as well
 *   [6] a READ's reply that says more than 2^32 bytes: a failed read, not the few its low 32 bits say (the 32-bit build
 *       took them)
 * It prints each run's time (before and after: FINDINGS Addendum 99 §2.6). It runs as verify.sh runs it: on the host,
 * under ASan+UBSan, as a 32-bit binary, as ARMv5 under qemu-arm, and under ThreadSanitizer (the service's thread beside
 * the client). */
#define _GNU_SOURCE 1
#include <sys/types.h>
#include <unistd.h>
#include <time.h>
static int lr_hold, lr_held; /* [5] the service held inside a read of its stick while lr_hold is set */

static ssize_t lr_pread(int fd, void *b, size_t n, off_t o) {
  if (__atomic_load_n(&lr_hold, __ATOMIC_ACQUIRE)) {
    __atomic_store_n(&lr_held, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < 5000 && __atomic_load_n(&lr_hold, __ATOMIC_ACQUIRE); i++)
      usleep(1000);
  }
  return pread(fd, b, n, o);
}

#define pread(fd, b, n, o) lr_pread(fd, b, n, o)
#include "dj/mdj_link.h"
#undef pread
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "check.h"

static uint32_t rnd(uint32_t *s) {
  *s = *s * 1103515245u + 12345u;
  return *s >> 8;
}

#define BIG (2u << 20)
static uint8_t data[BIG];

/* one request on a raw connection: its reply read whole until the peer has sent nothing for 300 ms (raw: what is on the
 * wire) */
static long raw_reply(int fd, const char *req, uint8_t *out, long cap) {
  if (mdj_net_write_all(fd, req, strlen(req)))
    return -1;
  long n = 0;
  for (;;) {
    struct pollfd q = {fd, POLLIN, 0};
    if (poll(&q, 1, 300) <= 0)
      break;
    ssize_t g = read(fd, out + n, (size_t)(cap - n));
    if (g <= 0)
      break;
    n += g;
    if (n >= cap)
      break;
  }
  return n;
}

/* the reply is "DATA want\n" and data[off..off+want), nothing more */
static int raw_ok(int fd, long off, long len, long want) {
  static uint8_t got[MDJ_LINK_MAXREAD + 64];
  char req[64];
  snprintf(req, sizeof req, "READ %ld %ld\n", off, len);
  long n = raw_reply(fd, req, got, sizeof got);
  char hdr[32];
  int hl = snprintf(hdr, sizeof hdr, "DATA %ld\n", want);
  return n == hl + want && !memcmp(got, hdr, (size_t)hl) && !memcmp(got + hl, data + off, (size_t)want);
}

/* [4], [6] a peer of the test's own on one port: it counts the connections it takes and closes the first `turn` of them
 * at once; the others it serves (a file of 5,000 bytes, data's first), or, mute 1, never answers, mute 2, answers an
 * OPEN and no READ, or, big, says 2^32 + 5 bytes and sends 5 */
static int st_fd = -1, st_stop, st_n, st_turn, st_mute, st_big;

static void *stub(void *u) {
  (void)u;
  int fds[16], nf = 0;
  while (!__atomic_load_n(&st_stop, __ATOMIC_ACQUIRE)) {
    struct pollfd q = {st_fd, POLLIN, 0};
    if (poll(&q, 1, 20) <= 0)
      continue;
    int fd = accept(st_fd, 0, 0);
    if (fd < 0)
      continue;
    int k = __atomic_add_fetch(&st_n, 1, __ATOMIC_ACQ_REL);
    if (k <= __atomic_load_n(&st_turn, __ATOMIC_ACQUIRE)) {
      close(fd);
      continue;
    }
    int mu = __atomic_load_n(&st_mute, __ATOMIC_ACQUIRE);
    if (mu) {
      char l[700];
      if (mu == 2 && mdj_net_read_line(fd, l, sizeof l, mdj_net_until(0)) == 0)
        mdj_net_write_all(fd, "OK 5000\n", 8);
      if (nf < 16)
        fds[nf++] = fd;
      else
        close(fd);
      continue;
    }
    char ln[700];
    long off, len;
    while (mdj_net_read_line(fd, ln, sizeof ln, mdj_net_until(0)) == 0) {
      static uint8_t o[6000];
      int h = 0;
      if (!strncmp(ln, "OPEN ", 5))
        h = snprintf((char *)o, 64, "OK 5000\n");
      else if (!strncmp(ln, "STAT ", 5))
        h = snprintf((char *)o, 64, "OK 5000 1700000000\n");
      else if (sscanf(ln, "READ %ld %ld", &off, &len) == 2 && off >= 0 && off <= 5000) {
        if (len > 5000 - off)
          len = 5000 - off;
        int b = __atomic_load_n(&st_big, __ATOMIC_ACQUIRE);
        if (b)
          len = 5;
        h = b ? snprintf((char *)o, 64, "DATA 4294967301\n") : snprintf((char *)o, 64, "DATA %ld\n", len);
        memcpy(o + h, data + off, (size_t)len);
        h += (int)len;
      }
      if (!h || mdj_net_write_all(fd, o, (size_t)h))
        break;
    }
    close(fd);
  }
  while (nf)
    close(fds[--nf]);
  return 0;
}

static void st_set(int turn, int mute, int big) {
  __atomic_store_n(&st_turn, turn, __ATOMIC_RELEASE);
  __atomic_store_n(&st_mute, mute, __ATOMIC_RELEASE);
  __atomic_store_n(&st_big, big, __ATOMIC_RELEASE);
  __atomic_store_n(&st_n, 0, __ATOMIC_RELEASE);
}

static int st_cnt(void) {
  return __atomic_load_n(&st_n, __ATOMIC_ACQUIRE);
}

static int line_is(int fd, const char *want) {
  char l[96];
  return fd >= 0 && mdj_net_read_line(fd, l, sizeof l, mdj_net_until(0)) == 0 && !strncmp(l, want, strlen(want));
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: linkreply_test TMPDIR [PORT]\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  const char *tmp = argv[1];
  uint16_t port = (uint16_t)(argc > 2 ? atoi(argv[2]) : 27230);
  char p[700];
  printf("linkreply_test: the LINK file service's READ reply in one piece (release A63's second step)\n");
  mkdir(tmp, 0755);
  snprintf(p, sizeof p, "%s/root", tmp);
  mkdir(p, 0755);
  snprintf(p, sizeof p, "%s/root/Contents", tmp);
  mkdir(p, 0755);
  uint32_t seed = 11;
  for (size_t i = 0; i < sizeof data; i++)
    data[i] = (uint8_t)rnd(&seed);
  snprintf(p, sizeof p, "%s/root/Contents/r.bin", tmp);
  {
    FILE *f = fopen(p, "wb");
    if (!f || fwrite(data, 1, sizeof data, f) != sizeof data) {
      CHECK(0, "cannot write %s", p);
      return verdict();
    }
    fclose(f);
  }
  mdj_link_t S;
  snprintf(p, sizeof p, "%s/root", tmp);
  if (mdj_link_open(&S, 0, port, "/nonexistent", 0x5e, "S") || mdj_link_serve_start(&S, p)) {
    CHECK(0, "the file service does not start on port %u", port);
    return verdict();
  }
  mdj_link_serve_on(&S, 1);
  /* [1] the wire */
  {
    int fd = mdj_net_connect(0x7f000001u, port, 2000);
    uint8_t buf[256];
    long n = fd >= 0 ? raw_reply(fd, "OPEN Contents/r.bin\n", buf, sizeof buf) : -1;
    char want[32];
    int wl = snprintf(want, sizeof want, "OK %u\n", BIG);
    CHECK(fd >= 0 && n == wl && !memcmp(buf, want, (size_t)wl), "[1] OPEN: \"OK %u\\n\", nothing else", BIG);
    CHECK(fd >= 0 && raw_ok(fd, 1000, 5000, 5000),
          "[1] a small READ (5,000 B at 1,000): \"DATA 5000\\n\" and the file's 5,000 bytes, nothing else");
    CHECK(fd >= 0 && raw_ok(fd, 65536, 65536, 65536), "[1] a 64 KiB READ: \"DATA 65536\\n\" and its bytes");
    CHECK(fd >= 0 && raw_ok(fd, BIG - 100, 5000, 100) && raw_ok(fd, BIG, 5000, 0),
          "[1] a READ over the file's end: \"DATA 100\\n\" and the last 100 bytes; one at it: \"DATA 0\\n\"");
    CHECK(fd >= 0 && raw_ok(fd, 0, MDJ_LINK_MAXREAD + 4096, MDJ_LINK_MAXREAD),
          "[1] a READ past MDJ_LINK_MAXREAD: cut at %d bytes, \"DATA %d\\n\" and those", MDJ_LINK_MAXREAD,
          MDJ_LINK_MAXREAD);
    if (fd >= 0)
      close(fd);
  }
  /* [2] small READs through the player's client, one connection */
  {
    mdj_link_file_t f;
    memset(&f, 0, sizeof f);
    f.fd = -1;
    f.ip = 0x7f000001u;
    f.port = port;
    snprintf(f.path, sizeof f.path, "Contents/r.bin");
    static uint8_t b[5000];
    int good = 0, n = 0;
    int64_t t0 = 0, t1 = 0, worst = 0;
    if (mdj_link_file_connect(&f) == 0) {
      t0 = mdj_now_us();
      for (int i = 0; i < 40; i++) {
        int64_t a = mdj_now_us();
        long off = 7000L * i + 13, got = mdj_link_file_fetch(&f, off, b, 5000);
        int64_t d = mdj_now_us() - a;
        if (d > worst)
          worst = d;
        n++;
        if (got == 5000 && !memcmp(b, data + off, 5000))
          good++;
      }
      t1 = mdj_now_us();
      close(f.fd);
    }
    printf("  (40 small READs: %.1f ms in all, %.2f ms each on average, the slowest %.1f ms)\n", (t1 - t0) / 1e3,
           n ? (t1 - t0) / 1e3 / n : 0.0, worst / 1e3);
    CHECK(
        n == 40 && good == 40,
        "[2] 40 small READs (5,000 B, a cover's size) through mdj_link_file_fetch on one connection: each one's bytes right (%d of %d)",
        good, n);
    CHECK(n == 40 && t1 - t0 <= 400000,
          "[2] and all 40 within 400 ms: %.1f ms (the reply in two writes: about 40 ms each on loopback)",
          (t1 - t0) / 1e3);
  }
  /* [3] a 2 MiB file through mdj_link_fopen in 64 KiB pieces */
  {
    snprintf(p, sizeof p, "Contents/r.bin");
    mdj_link_client_port = port;
    FILE *f = mdj_link_fopen(0x7f000001u, port, p);
    static uint8_t got[BIG];
    size_t n = 0;
    int64_t t0 = mdj_now_us(), t1;
    if (f) {
      for (;;) {
        size_t g = fread(got + n, 1, 4096, f);
        if (!g)
          break;
        n += g;
        if (n >= sizeof got)
          break;
      }
      fclose(f);
    }
    t1 = mdj_now_us();
    printf("  (a 2 MiB file in 64 KiB READs through the client's cache: %.1f ms, %.2f ms a READ)\n", (t1 - t0) / 1e3,
           (t1 - t0) / 1e3 / (BIG / 65536));
    CHECK(
        f && n == BIG && !memcmp(got, data, BIG),
        "[3] a 2 MiB file read through mdj_link_fopen (its 64 KiB cache: 32 READs, an MP3's frame index over LINK): every byte right");
    CHECK(f && t1 - t0 <= 600000,
          "[3] and within 600 ms: %.1f ms (in two writes the same on loopback: full-size segments)", (t1 - t0) / 1e3);
  }
  /* [5] the service's four places */
  {
    int c[5];
    const char *op = "OPEN Contents/r.bin\n";
    int ok = 1;
    for (int i = 0; i < 4; i++) {
      c[i] = mdj_net_connect(0x7f000001u, port, 2000);
      ok &= c[i] >= 0 && !mdj_net_write_all(c[i], op, strlen(op)) && line_is(c[i], "OK ");
    }
    c[4] = mdj_net_connect(0x7f000001u, port, 2000);
    int turned = c[4] >= 0;
    if (turned) {
      mdj_net_write_all(c[4], op, strlen(op));
      char l[96];
      turned = mdj_net_read_line(c[4], l, sizeof l, mdj_net_until(0)) == -2;
    }
    if (c[4] >= 0)
      close(c[4]);
    CHECK(ok && turned, "[5] four connections open at the service, a fifth: turned away (closed at once), as before");
    __atomic_store_n(&lr_held, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&lr_hold, 1, __ATOMIC_RELEASE);
    int w = ok && !mdj_net_write_all(c[0], "READ 0 1000\n", 12);
    for (int i = 0; i < 3000 && !__atomic_load_n(&lr_held, __ATOMIC_ACQUIRE); i++)
      usleep(1000);
    int held = __atomic_load_n(&lr_held, __ATOMIC_ACQUIRE);
    close(c[3]);
    c[3] = mdj_net_connect(0x7f000001u, port, 2000);
    w &= c[3] >= 0 && !mdj_net_write_all(c[3], op, strlen(op));
    usleep(20000);
    __atomic_store_n(&lr_hold, 0, __ATOMIC_RELEASE);
    int served = line_is(c[3], "OK ");
    CHECK(w && held && served,
          "[5] one of the four closed while the service is busy with a read, a new connection right after: %s",
          served ? "served" : "turned away, though a place was free");
    for (int i = 0; i < 4; i++)
      if (c[i] >= 0)
        close(c[i]);
  }
  mdj_link_close(&S);
  /* [4] turned away; [6] a count past 2^32 */
  {
    st_fd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(st_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons(port);
    int up = bind(st_fd, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(st_fd, 16) == 0;
    pthread_t th;
    if (up)
      pthread_create(&th, 0, stub, 0);
    static uint8_t b[5000];
    st_set(1, 0, 0);
    FILE *f = up ? mdj_link_fopen(0x7f000001u, port, "Contents/s.bin") : 0;
    size_t g = f ? fread(b, 1, sizeof b, f) : 0;
    if (f)
      fclose(f);
    int nf = st_cnt();
    CHECK(
        f && g == 5000 && !memcmp(b, data, 5000) && nf == 2,
        "[4] a file's connection turned away once: asked once more, opened and read whole (%zu bytes, %d connections)",
        g, nf);
    st_set(1, 0, 0);
    int64_t sz = 0, mt = 0;
    int sr = mdj_link_stat(0x7f000001u, port, "Contents/s.bin", &sz, &mt), ns = st_cnt();
    st_set(1, 0, 0);
    uint64_t gn = 0;
    uint8_t *d = mdj_link_get(0x7f000001u, port, "Contents/s.bin", 100000, mdj_now_us() + 1000000, &gn);
    int ng = st_cnt();
    CHECK(sr == 0 && sz == 5000 && ns == 2 && d && gn == 5000 && !memcmp(d, data, 5000) && ng == 2,
          "[4] a STAT and a cover's fetch turned away once: the same (a STAT of %lld bytes, a cover of %ld)",
          (long long)sz, (long)gn);
    free(d);
    st_set(1000, 0, 0);
    int64_t t0 = mdj_now_us();
    f = mdj_link_fopen(0x7f000001u, port, "Contents/s.bin");
    int e = errno;
    int64_t t1 = mdj_now_us();
    int na = st_cnt();
    CHECK(!f && e == ETIMEDOUT && na == 2 && t1 - t0 < 300000,
          "[4] turned away every time: given up after %d connections, %.0f ms, no answer", na, (t1 - t0) / 1e3);
    if (f)
      fclose(f);
    st_set(0, 1, 0);
    t0 = mdj_now_us();
    f = mdj_link_fopen(0x7f000001u, port, "Contents/s.bin");
    e = errno;
    t1 = mdj_now_us();
    int nm = st_cnt();
    CHECK(
        !f && e == ETIMEDOUT && nm == 1 && t1 - t0 < 1500000,
        "[4] a peer that takes the connection and never answers: asked once (%d), given up at the reply's deadline (%.1f s)",
        nm, (t1 - t0) / 1e6);
    if (f)
      fclose(f);
    st_set(0, 2, 0);
    t0 = mdj_now_us();
    d = mdj_link_get(0x7f000001u, port, "Contents/s.bin", 100000, t0 + 250000, &gn);
    e = errno;
    t1 = mdj_now_us();
    CHECK(
        !d && e == ETIMEDOUT && st_cnt() == 1 && t1 - t0 >= 240000 && t1 - t0 < 300000,
        "[4] a peer that answers a cover's OPEN and not its READ, 250 ms given: given up after %.0f ms (on the READ's own deadline: 1,040 ms a row, the main loop standing still)",
        (t1 - t0) / 1e3);
    free(d);
    st_set(0, 0, 1);
    mdj_link_file_t q;
    memset(&q, 0, sizeof q);
    q.fd = -1;
    q.ip = 0x7f000001u;
    q.port = port;
    snprintf(q.path, sizeof q.path, "Contents/s.bin");
    long r = mdj_link_file_connect(&q) == 0 ? mdj_link_file_fetch(&q, 0, b, 5000) : -9;
    if (q.fd >= 0)
      close(q.fd);
    CHECK(r == -1, "[6] a READ's reply that says 4,294,967,301 bytes: a failed read (%ld)", r);
    __atomic_store_n(&st_stop, 1, __ATOMIC_RELEASE);
    if (up)
      pthread_join(th, 0);
    close(st_fd);
  }
  return verdict();
}
