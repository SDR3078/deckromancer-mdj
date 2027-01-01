/* periodmax — the largest period's executed ARM instructions in a qemu-user `-d exec,nochain,in_asm` log, split at a
 * marker function's entry (cpu_bench keylock_periods calls cpu_bench_mark() after each 256-frame period; test player 5,
 * FINDINGS Addendum 76 §1). Counted as tbcount.c counts (4 B an ARM instruction, every execution of a translated
 * block); adapted from the keylock bench checker's percall.c.
 *   qemu-arm-static -d exec,nochain,in_asm -D /dev/fd/3 BIN keylock_periods ... 3>&1 >/dev/null | periodmax MARKER_HEX
 * prints: "periods N, largest M instructions (period P), mean A" — the instructions between consecutive executions of
 * the marker's first block, the first marker (before the first period) opening the count */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define MAXA (64u << 20)

int main(int argc, char **argv) {
  if (argc < 2)
    return 2;
  uint32_t mark = (uint32_t)strtoul(argv[1], 0, 16);
  uint16_t *tbsize = calloc(MAXA / 4, 2);
  if (!tbsize)
    return 2;
  char line[4096];
  uint32_t cur = 0;
  uint64_t since = 0, largest = 0, total = 0, n = 0, at = 0;
  int started = 0;
  while (fgets(line, sizeof line, stdin)) {
    if (line[0] == '0' && line[1] == 'x') {
      cur = (uint32_t)strtoul(line, 0, 16);
      if (cur < MAXA)
        tbsize[cur / 4] = 0;
    } else if (!strncmp(line, "OBJD-T: ", 8)) {
      size_t k = strlen(line + 8);
      while (k && (line[8 + k - 1] == '\n' || line[8 + k - 1] == '\r' || line[8 + k - 1] == ' '))
        k--;
      if (cur < MAXA)
        tbsize[cur / 4] += (uint16_t)(k / 8);
    } else if (!strncmp(line, "Trace ", 6)) {
      const char *p = strchr(line, '[');
      if (!p)
        continue;
      p = strchr(p, '/');
      if (!p)
        continue;
      uint32_t pc = (uint32_t)strtoull(p + 1, 0, 16);
      if (pc >= MAXA)
        continue;
      if (pc == mark) {
        if (started) {
          n++;
          total += since;
          if (since > largest) {
            largest = since;
            at = n;
          }
        }
        started = 1;
        since = 0;
      }
      since += tbsize[pc / 4];
    }
  }
  printf("periods %llu, largest %llu instructions (period %llu), mean %llu\n", (unsigned long long)n,
         (unsigned long long)largest, (unsigned long long)at, (unsigned long long)(n ? total / n : 0));
  return n ? 0 : 1;
}
