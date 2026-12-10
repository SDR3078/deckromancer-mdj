/* diag_test — the first-boot diagnostics' sysfs reader leaves cpuinfo_cur_freq unread (release A59's second step, FINDINGS Addendum 82
 * §13; DECISIONS Q45: on the unit's 2.6.31 kernel reading cpu0's cpuinfo_cur_freq asks the clock driver and runs the kernel's rate check,
 * so it is not a pure read; the report tool dropped it on 2026-11-13, and the player's MDJ_DIAG dump read it). src/mdj_diag.h is built
 * in with its fopen counted by path; mdj_diag_sysdir, the one function of the dump that reads a sysfs folder's files (the cpufreq
 * folder of cpu0 among the dump's folders, and each subfolder of it), is run on a folder made here as the unit's cpufreq folder is:
 *   [1] the folder: its other attributes read and listed with their values; cpuinfo_cur_freq neither opened nor listed
 *   [2] a subfolder holding one too (as stats/ beside it): the same
 * usage: diag_test WORKDIR. Prints "PASSED: 0 failure(s)" and exits 0, or a FAIL line per check and exits 1. */
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
static int dt_opens, dt_cur;                                /* the fopens of the reader, and of a file named cpuinfo_cur_freq */
static FILE *dt_fopen(const char *p, const char *m) { dt_opens++; const char *b = strrchr(p, '/'); if (!strcmp(b ? b + 1 : p, "cpuinfo_cur_freq")) dt_cur++; return fopen(p, m); }
#define fopen(p, m) dt_fopen(p, m)
#include "mdj_diag.h"
#undef fopen

static int fails;
#define CHECK(c, ...) do { if (c) { printf("  ok   "); printf(__VA_ARGS__); printf("\n"); } else { printf("  FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static void put(const char *d, const char *n, const char *v) { char p[700]; snprintf(p, sizeof p, "%s/%s", d, n); FILE *f = fopen(p, "w"); if (f) { fputs(v, f); fclose(f); } }
static char *slurp(const char *p) { FILE *f = fopen(p, "r"); if (!f) return 0; static char b[8192]; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; return b; }

int main(int argc, char **argv) {
  if (argc != 2) { fprintf(stderr, "usage: diag_test WORKDIR\n"); return 2; }
  setvbuf(stdout, 0, _IONBF, 0);
  char d[600], s[640], out[640]; snprintf(d, sizeof d, "%s/cpufreq", argv[1]); mkdir(d, 0755); snprintf(s, sizeof s, "%s/stats", d); mkdir(s, 0755);
  put(d, "cpuinfo_cur_freq", "454736\n"); put(d, "cpuinfo_max_freq", "454736\n"); put(d, "cpuinfo_min_freq", "24000\n"); put(d, "scaling_cur_freq", "360000\n");
  put(d, "scaling_governor", "userspace\n"); put(s, "cpuinfo_cur_freq", "454736\n"); put(s, "time_in_state", "360000 1234\n");

  printf("[1] cpu0's cpufreq folder: the other attributes read, cpuinfo_cur_freq not\n");
  { snprintf(out, sizeof out, "%s/sys1.txt", argv[1]); FILE *o = fopen(out, "w"); dt_opens = dt_cur = 0; mdj_diag_sysdir(d, o); fclose(o); char *t = slurp(out);
    CHECK(t && strstr(t, "  cpuinfo_max_freq = 454736") && strstr(t, "  cpuinfo_min_freq = 24000") && strstr(t, "  scaling_cur_freq = 360000") && strstr(t, "  scaling_governor = userspace") && dt_opens == 4,
          "the four other attributes listed with their values, each opened once (%d opens)", dt_opens);
    CHECK(dt_cur == 0 && t && !strstr(t, "cpuinfo_cur_freq"), "cpuinfo_cur_freq neither opened (%d) nor listed", dt_cur); }

  printf("[2] a subfolder of it holding one too\n");
  { snprintf(out, sizeof out, "%s/sys2.txt", argv[1]); FILE *o = fopen(out, "w"); dt_opens = dt_cur = 0; mdj_diag_sysdir(s, o); fclose(o); char *t = slurp(out);
    CHECK(t && strstr(t, "  time_in_state = 360000 1234") && dt_opens == 1 && dt_cur == 0 && !strstr(t, "cpuinfo_cur_freq"), "time_in_state listed, cpuinfo_cur_freq not opened (%d) nor listed", dt_cur); }

  if (fails) { printf("FAILED: %d failure(s)\n", fails); return 1; }
  printf("PASSED: 0 failure(s)\n"); return 0; }
