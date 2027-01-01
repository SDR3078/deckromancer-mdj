/* tbcount — aggregate a qemu-user `-d exec,nochain,in_asm` log into executed-instruction counts
 * (the ARMv5 CPU budget measurements of FINDINGS Addendum 29; driven by armcount.sh).
 * usage: qemu-arm-static -d exec,nochain,in_asm -D /dev/fd/3 BIN ... 3>&1 >/dev/null | tbcount [nm_sorted.txt
 * [callsites.txt]]
 * Each translated block (TB) is logged once with its bytes (OBJD-T lines, ARM mode: 4 B/insn) and
 * once per execution as "Trace N: host [flags/GUEST_PC/...]" (-d nochain: every execution is logged).
 * Output: total executed instructions; with a `nm -n` list, the top functions by self cost (static
 * inline functions show under whatever they were inlined into); with a "HEXADDR label" list, how
 * often the block ending at each address ran (a `bl` ends its block: executions == calls). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define MAXA (64u << 20) /* guest text addresses below 64 MB */
static uint16_t *tbsize;
static uint32_t *execs;

typedef struct {
  uint32_t addr;
  char name[64];
} sym_t;

static sym_t *syms;
static int nsyms;
static uint32_t *site_cnt;
static uint32_t nsites;
static sym_t *sites;

static int symcmp(const void *a, const void *b) {
  uint32_t x = ((const sym_t *)a)->addr, y = ((const sym_t *)b)->addr;
  return x < y ? -1 : x > y;
}

int main(int argc, char **argv) {
  tbsize = calloc(MAXA / 4, 2);
  execs = calloc(MAXA / 4, 4);
  if (!tbsize || !execs)
    return 2;
  if (argc > 1) {
    FILE *f = fopen(argv[1], "r");
    char l[300];
    syms = malloc(sizeof(sym_t) * 200000);
    while (f && fgets(l, sizeof l, f)) {
      unsigned a;
      char t, n[200];
      if (sscanf(l, "%x %c %199s", &a, &t, n) == 3 && (t == 'T' || t == 't' || t == 'W' || t == 'w') && n[0] != '$' &&
          nsyms < 200000) {
        syms[nsyms].addr = a;
        snprintf(syms[nsyms].name, sizeof syms[nsyms].name, "%.63s", n);
        nsyms++;
      }
    }
    if (f)
      fclose(f);
    qsort(syms, nsyms, sizeof(sym_t), symcmp);
  }
  if (argc > 2) {
    FILE *f = fopen(argv[2], "r");
    char l[300];
    sites = malloc(sizeof(sym_t) * 100000);
    site_cnt = calloc(MAXA / 4, 4);
    while (f && fgets(l, sizeof l, f)) {
      unsigned a;
      char n[200];
      if (sscanf(l, "%x %199s", &a, n) == 2 && nsites < 100000) {
        sites[nsites].addr = a;
        snprintf(sites[nsites].name, sizeof sites[nsites].name, "%.63s", n);
        nsites++;
      }
    }
    if (f)
      fclose(f);
  }
  char line[4096];
  uint32_t cur = 0;
  uint64_t total = 0, ntrace = 0;
  while (fgets(line, sizeof line, stdin)) {
    if (line[0] == '0' && line[1] == 'x') {
      cur = (uint32_t)strtoul(line, 0, 16);
      if (cur < MAXA)
        tbsize[cur / 4] = 0;
    } else if (!strncmp(line, "OBJD-T: ", 8)) {
      size_t n = strlen(line + 8);
      while (n && (line[8 + n - 1] == '\n' || line[8 + n - 1] == '\r' || line[8 + n - 1] == ' '))
        n--;
      if (cur < MAXA)
        tbsize[cur / 4] += (uint16_t)(n / 8);
    } else if (!strncmp(line, "Trace ", 6)) {
      const char *p = strchr(line, '[');
      if (!p)
        continue;
      p = strchr(p, '/');
      if (!p)
        continue;
      uint32_t pc = (uint32_t)strtoull(p + 1, 0, 16);
      if (pc < MAXA) {
        uint16_t s = tbsize[pc / 4];
        total += s;
        execs[pc / 4]++;
        ntrace++;
        if (site_cnt && s) {
          uint32_t last = pc + 4u * (s - 1);
          if (last < MAXA)
            site_cnt[last / 4]++;
        }
      }
    }
  }
  printf("executed ARM instructions: %llu  (TB executions: %llu)\n", (unsigned long long)total,
         (unsigned long long)ntrace);
  if (nsyms) { /* self cost per function */
    uint64_t *cost = calloc(nsyms, 8);
    for (uint32_t i = 0; i < MAXA / 4; i++)
      if (execs[i]) {
        uint32_t pc = i * 4;
        int lo = 0, hi = nsyms - 1, best = -1;
        while (lo <= hi) {
          int m = (lo + hi) / 2;
          if (syms[m].addr <= pc) {
            best = m;
            lo = m + 1;
          } else
            hi = m - 1;
        }
        if (best >= 0)
          cost[best] += (uint64_t)execs[i] * tbsize[i];
      }
    int *idx = malloc(sizeof(int) * nsyms);
    for (int i = 0; i < nsyms; i++)
      idx[i] = i;
    /* simple selection of the top 25 */
    for (int k = 0; k < 25 && k < nsyms; k++) {
      int b = k;
      for (int i = k + 1; i < nsyms; i++)
        if (cost[idx[i]] > cost[idx[b]])
          b = i;
      int t = idx[k];
      idx[k] = idx[b];
      idx[b] = t;
      if (!cost[idx[k]])
        break;
      printf("  %6.2f%%  %12llu  %s\n", 100.0 * cost[idx[k]] / (total ? total : 1), (unsigned long long)cost[idx[k]],
             syms[idx[k]].name);
    }
  }
  if (nsites) {
    printf("call sites (executions of the block ending at the call):\n");
    for (uint32_t i = 0; i < nsites; i++) {
      uint32_t c = sites[i].addr < MAXA ? site_cnt[sites[i].addr / 4] : 0;
      if (c)
        printf("  %10u  %08x  %s\n", c, sites[i].addr, sites[i].name);
    }
  }
  return 0;
}
