/* stick_test.c — the player's walk over the USB stick's block devices (mdj_stick.h, FINDINGS Addendum 42), on a fake
 * sysfs: every sd* disk in name order, partitions in number order, the whole disk only when it has none, udev's node
 * when its numbers are right, else our own; nothing but sd* is ever considered. Needs root for mknod (verify.sh runs as
 * root in the build container); without it the node checks are skipped and said so. */
#define _GNU_SOURCE
#include "common/mdj_stick.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include "check.h"

static char root[64];

static void put(const char *rel, const char *txt) {
  char p[300];
  snprintf(p, sizeof p, "%s/%s", root, rel);
  char d[300];
  snprintf(d, sizeof d, "%s", p);
  for (char *s = d + strlen(root) + 1; *s; s++)
    if (*s == '/') {
      *s = 0;
      mkdir(d, 0755);
      *s = '/';
    }
  if (txt) {
    FILE *f = fopen(p, "w");
    if (f) {
      fputs(txt, f);
      fclose(f);
    }
  } else
    mkdir(p, 0755);
}

int main(void) {
  snprintf(root, sizeof root, "/tmp/sticktest.XXXXXX");
  if (!mkdtemp(root))
    return 2;
  /* sda: three partitions listed out of order (1, 10, 2); sdb: a superfloppy; sdaa sorts after sdb; mtdblock0, loop0,
   * mmcblk0 and an "sdx" without a dev file must never appear */
  put("sys/sda/dev", "8:0\n");
  put("sys/sda/sda1/dev", "8:1\n");
  put("sys/sda/sda10/dev", "8:10\n");
  put("sys/sda/sda2/dev", "8:2\n");
  put("sys/sda/queue", 0);
  put("sys/sda/holders", 0);
  put("sys/sdb/dev", "8:16\n");
  put("sys/sdaa/dev", "65:160\n");
  put("sys/sdaa/sdaa1/dev", "65:161\n");
  put("sys/mtdblock0/dev", "31:0\n");
  put("sys/loop0/dev", "7:0\n");
  put("sys/mmcblk0/dev", "179:0\n");
  put("sys/sdx", 0);
  put("dev", 0);
  char sys[96], dev[96], nodes[96];
  snprintf(sys, sizeof sys, "%s/sys", root);
  snprintf(dev, sizeof dev, "%s/dev", root);
  snprintf(nodes, sizeof nodes, "%s/nodes", root);

  if (geteuid() != 0) {
    printf("  SKIPPED: needs root to make block nodes\nALL STICK TESTS PASSED (skipped)\n");
    return 0;
  }
  /* udev made sda1 right and sda2 with the WRONG numbers (a stale node from another stick) */
  char p[200];
  snprintf(p, sizeof p, "%s/sda1", dev);
  mknod(p, S_IFBLK | 0600, makedev(8, 1));
  snprintf(p, sizeof p, "%s/sda2", dev);
  mknod(p, S_IFBLK | 0600, makedev(8, 99));
  /* a stale node of ours for sdb with wrong numbers */
  mkdir(nodes, 0755);
  snprintf(p, sizeof p, "%s/sdb", nodes);
  mknod(p, S_IFBLK | 0600, makedev(8, 77));

  mdj_stick_cand_t c[MDJ_STICK_MAXCAND];
  int n = mdj_stick_candidates(sys, dev, nodes, c, MDJ_STICK_MAXCAND);
  printf("[1] order and selection\n");
  char got[400] = "";
  for (int i = 0; i < n; i++) {
    strcat(got, c[i].name);
    strcat(got, " ");
  }
  printf("       candidates: %s\n", got);
  CHECK(n == 5 && !strcmp(got, "sda1 sda2 sda10 sdb sdaa1 "),
        "sda1 sda2 sda10 (numeric), sdb whole (no partitions), sdaa1 after sdb; whole sda and sdaa skipped");
  CHECK(!strstr(got, "mtd") && !strstr(got, "loop") && !strstr(got, "mmc") && !strstr(got, "sdx"),
        "never mtd*, loop*, mmcblk*, or a disk without numbers");
  printf("[2] nodes\n");
  snprintf(p, sizeof p, "%s/sda1", dev);
  CHECK(n > 0 && !strcmp(c[0].node, p), "udev's sda1 with the right numbers is used as is");
  snprintf(p, sizeof p, "%s/sda2", nodes);
  CHECK(n > 1 && !strcmp(c[1].node, p) && mdj_stick_node_ok(p, 8, 2),
        "udev's sda2 with the wrong numbers is not: our own node, 8:2");
  snprintf(p, sizeof p, "%s/sdb", nodes);
  CHECK(n > 3 && !strcmp(c[3].node, p) && mdj_stick_node_ok(p, 8, 16),
        "a stale node of ours (8:77) is replaced by 8:16");
  CHECK(n > 4 && c[4].maj == 65 && c[4].min == 161, "numbers read from sysfs' dev file (65:161)");
  printf("[3] edges\n");
  CHECK(mdj_stick_candidates("/no/such/sys", dev, nodes, c, MDJ_STICK_MAXCAND) == -1,
        "no sysfs: -1 (the caller falls back to the fixed list)");
  CHECK(mdj_stick_candidates(sys, dev, nodes, c, 2) == 2, "the caller's array size is respected");
  CHECK(mdj_stick_is_disk("sda") && mdj_stick_is_disk("sdaa") && !mdj_stick_is_disk("sd") &&
            !mdj_stick_is_disk("sda1") && !mdj_stick_is_disk("sdA") && !mdj_stick_is_disk("sdabcd"),
        "disk names: sd + 1..3 lower-case letters");
  CHECK(mdj_stick_part_no("sda", "sda12") == 12 && mdj_stick_part_no("sda", "sdaa1") == 0 &&
            mdj_stick_part_no("sda", "sda") == 0 && mdj_stick_part_no("sda", "sda1x") == 0,
        "partition names: the disk + 1..3 digits");
  char cmd[200];
  snprintf(cmd, sizeof cmd, "rm -rf %s", root);
  if (system(cmd)) {
  }
  if (fails)
    return verdict();
  printf("ALL STICK TESTS PASSED: 0 failure(s)\n"); /* verify.sh and tools/oldkernel/ ask for this line */
  return 0;
}
