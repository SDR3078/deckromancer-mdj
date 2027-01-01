/* boot_mock.c — the stand-in player for checker_test.sh and boot_soak.py (FINDINGS Addendum 42).
 * A HOST binary: this container cannot execute ARM ELFs, so the checker's ELF check runs with MDJ_ELF_EM=">"
 * (x86-64's e_machine byte) in the tests — the same code path, another constant.
 *
 * Behaviour per start comes from $MOCK_DIR/actions, one line consumed per start:
 *     RC SECS HB     exit with RC after SECS seconds. RC: a number, "segv" (die by SIGSEGV) or "hang" (never exit);
 *                    "ho" + any of those ("ho42", "hosegv", "hohang"): at SECS first write the hand-over note
 *                    ($MDJ_HANDOVER, as the player's app_shutdown(42) does), then exit 42 / crash / hang with the
 *                    heartbeat stopped (a shutdown stuck in sync() on a dying stick).
 *                    HB: "hb" (heartbeat every second, as the player does), "nohb" (an old build: never), or
 *                    "hbN" (heartbeat for N seconds, then silence while still running: a hung player)
 * An empty or missing file means "0 3600 hb" (a healthy player). --ping prints "mdj_player ping ok" unless
 * $MOCK_DIR/ping_bad exists (wrong answer) or $MOCK_DIR/ping_hang (never answers). SIGTERM: a clean exit 0.
 * Every start and exit is appended to $MOCK_DIR/trace together with argv[0] (which candidate ran).
 * Named cdmp_next (argv[0]), it is the stock app instead: "stock start" into $SIM/trace, alive 2 s, exit 0 — an ELF,
 * so pidof finds it the way it finds the real one (checker_wrapper.sh's keep-alive loop). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>

static char trace[512], me[256];

static void tr(const char *msg) {
  FILE *f = fopen(trace, "a");
  if (f) {
    fprintf(f, "%s %s %d\n", msg, me, (int)getpid());
    fclose(f);
  }
}

static volatile sig_atomic_t g_term;

static void on_term(int s) {
  (void)s;
  g_term = 1;
}

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
  /* named cdmp_next: the stock app (the wrapper tests): "stock start" into $SIM/trace, alive 2 s, exit 0 */
  {
    const char *b = strrchr(argv[0], '/');
    b = b ? b + 1 : argv[0];
    if (!strcmp(b, "cdmp_next")) {
      const char *sim = getenv("SIM");
      char p[600];
      snprintf(p, sizeof p, "%s/trace", sim ? sim : ".");
      FILE *f = fopen(p, "a");
      if (f) {
        fputs("stock start\n", f);
        fclose(f);
      }
      sleep(2);
      return 0;
    }
  }
  const char *dir = getenv("MOCK_DIR");
  if (!dir)
    dir = ".";
  snprintf(trace, sizeof trace, "%s/trace", dir);
  snprintf(me, sizeof me, "%s", argv[0]);
  char p[600];
  if (argc == 2 && !strcmp(argv[1], "--ping")) {
    snprintf(p, sizeof p, "%s/ping_hang", dir);
    if (access(p, F_OK) == 0) {
      tr("ping-hang");
      for (;;)
        pause();
    }
    snprintf(p, sizeof p, "%s/ping_bad", dir);
    if (access(p, F_OK) == 0) {
      puts("something else");
      return 0;
    }
    puts("mdj_player ping ok");
    return 0;
  }
  /* consume one action */
  char rc[32] = "0", hb[32] = "hb";
  double secs = 3600;
  snprintf(p, sizeof p, "%s/actions", dir);
  FILE *f = fopen(p, "r");
  if (f) {
    char first[256] = "", rest[8192] = "";
    size_t rl = 0;
    if (fgets(first, sizeof first, f)) {
      size_t n;
      while ((n = fread(rest + rl, 1, sizeof rest - 1 - rl, f)) > 0)
        rl += n;
    }
    fclose(f);
    rest[rl] = 0;
    if (first[0] && first[0] != '\n')
      sscanf(first, "%31s %lf %31s", rc, &secs, hb);
    f = fopen(p, "w");
    if (f) {
      fputs(rest, f);
      fclose(f);
    }
  }
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_term;
  sigaction(SIGTERM, &sa, 0);
  const char *hbf = getenv("MDJ_HEARTBEAT");
  double hb_until = !strcmp(hb, "hb") ? 1e18 : !strncmp(hb, "hb", 2) ? atof(hb + 2) : -1;
  {
    char m[300];
    snprintf(m, sizeof m, "start rc=%s secs=%g hb=%s", rc, secs, hb);
    tr(m);
  }
  int ho = !strncmp(rc, "ho", 2), marked = 0;
  char act[32];
  snprintf(act, sizeof act, "%s", ho ? rc + 2 : rc);
  double t0 = now(), last_hb = -10;
  for (;;) {
    double t = now() - t0;
    if (g_term) {
      tr("exit-sigterm 0");
      return 0;
    }
    if (hbf && *hbf && t < hb_until && t - last_hb >= 1.0) {
      last_hb = t;
      if (access(hbf, F_OK) != 0) {
        int fd = open(hbf, O_WRONLY | O_CREAT, 0644);
        if (fd >= 0)
          close(fd);
      }
    }
    if (t >= secs) {
      if (ho && !marked) {
        marked = 1;
        const char *hf = getenv("MDJ_HANDOVER");
        if (hf && *hf) {
          FILE *h = fopen(hf, "w");
          if (h) {
            fputs("mock hand-over\n", h);
            fclose(h);
          }
        }
        tr(hf && *hf ? "handover-note" : "handover-note-nowhere");
        if (!strcmp(act, "hang"))
          hb_until = -1;
      }
      if (strcmp(act, "hang"))
        break;
    }
    usleep(100000);
  }
  if (!strcmp(act, "segv")) {
    tr("exit-segv 139");
    signal(SIGSEGV, SIG_DFL);
    raise(SIGSEGV);
  }
  {
    char m[64];
    snprintf(m, sizeof m, "exit %d", atoi(act));
    tr(m);
  }
  return atoi(act);
}
