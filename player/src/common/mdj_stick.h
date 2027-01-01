/* mdj_stick.h — which block devices the player tries for the USB stick, and in which order.
 *
 * Every sd* disk that sysfs knows, in the order of their names (sda, sdb, ... sdz, sdaa). Of each disk its partitions
 * in the order of their numbers, or the whole disk when it has none: a stick can be formatted without a partition
 * table. mdj_checker.sh goes the same way at boot (peek_once), so both see a marker on any partition of any stick.
 *
 * The node is /dev/NAME when udev made it with the numbers that sysfs gives. Else it is one of our own under `nodedir`,
 * made with those numbers, so a stick works without udev as well.
 *
 * Only names of "sd" and letters, and their numbered partitions, are ever looked at. So the player never makes or opens
 * a node for anything else: the NAND is mtd and ubi. FINDINGS Addendum 42 */
#ifndef MDJ_STICK_H
#define MDJ_STICK_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <errno.h>

#define MDJ_STICK_MAXCAND 32

typedef struct {
  char name[16];
  char node[96];
  unsigned maj, min;
} mdj_stick_cand_t;

/* "sd" followed by 1..3 lower-case letters, nothing else */
static inline int mdj_stick_is_disk(const char *n) {
  if (strncmp(n, "sd", 2))
    return 0;
  int k = 2;
  while (n[k] >= 'a' && n[k] <= 'z')
    k++;
  return k > 2 && k <= 5 && n[k] == 0;
}

/* `disk` followed by 1..3 digits: its partition number, else 0 */
static inline int mdj_stick_part_no(const char *disk, const char *n) {
  size_t l = strlen(disk);
  if (strncmp(n, disk, l))
    return 0;
  int k = (int)l, v = 0;
  if (!(n[k] >= '0' && n[k] <= '9'))
    return 0;
  while (n[k] >= '0' && n[k] <= '9' && k - (int)l < 3)
    v = v * 10 + (n[k++] - '0');
  return n[k] == 0 ? v : 0;
}

static inline int mdj_stick_disk_cmp(const void *a, const void *b) { /* sdz before sdaa */
  const char *x = (const char *)a, *y = (const char *)b;
  size_t lx = strlen(x), ly = strlen(y);
  return lx != ly ? (lx < ly ? -1 : 1) : strcmp(x, y);
}

static inline int mdj_stick_read_dev(const char *path, unsigned *maj, unsigned *min) {
  FILE *f = fopen(path, "r");
  if (!f)
    return -1;
  int ok = fscanf(f, "%u:%u", maj, min) == 2;
  fclose(f);
  return ok ? 0 : -1;
}

/* a block node at `path` with exactly these numbers? */
static inline int mdj_stick_node_ok(const char *path, unsigned maj, unsigned min) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISBLK(st.st_mode) && major(st.st_rdev) == maj && minor(st.st_rdev) == min;
}

static inline int mdj_stick_add(mdj_stick_cand_t *out, int n, int max, const char *name, const char *devfile,
                                const char *devdir, const char *nodedir) {
  if (n >= max)
    return n;
  mdj_stick_cand_t *c = &out[n];
  memset(c, 0, sizeof *c);
  if (mdj_stick_read_dev(devfile, &c->maj, &c->min) < 0)
    return n;
  snprintf(c->name, sizeof c->name, "%s", name);
  snprintf(c->node, sizeof c->node, "%s/%s", devdir, name);
  if (mdj_stick_node_ok(c->node, c->maj, c->min))
    return n + 1;
  if (!nodedir)
    return n;
  mkdir(nodedir, 0755);
  snprintf(c->node, sizeof c->node, "%s/%s", nodedir, name);
  if (mdj_stick_node_ok(c->node, c->maj, c->min))
    return n + 1;
  unlink(c->node);
  if (mknod(c->node, S_IFBLK | 0600, makedev(c->maj, c->min)) == 0)
    return n + 1;
  return n;
}

/* fills `out` (at most `max`), returns the count; -1 when `sysblock` cannot be read (no sysfs: the caller falls
 * back) */
static inline int mdj_stick_candidates(const char *sysblock, const char *devdir, const char *nodedir,
                                       mdj_stick_cand_t *out, int max) {
  DIR *d = opendir(sysblock);
  if (!d)
    return -1;
  char disks[16][8];
  int nd = 0;
  struct dirent *e;
  /* (such a name has 5 letters at most) */
  while ((e = readdir(d)) && nd < 16)
    if (mdj_stick_is_disk(e->d_name))
      memcpy(disks[nd++], e->d_name, strlen(e->d_name) + 1);
  closedir(d);
  qsort(disks, (size_t)nd, sizeof disks[0], mdj_stick_disk_cmp);
  int n = 0;
  char p[300];
  for (int i = 0; i < nd && n < max; i++) {
    int parts[64], np = 0;
    snprintf(p, sizeof p, "%s/%s", sysblock, disks[i]);
    DIR *dd = opendir(p);
    if (dd) {
      while ((e = readdir(dd)) && np < 64) {
        int v = mdj_stick_part_no(disks[i], e->d_name);
        if (v > 0)
          parts[np++] = v;
      }
      closedir(dd);
    }
    for (int a = 1; a < np; a++) {
      int v = parts[a], b = a - 1;
      while (b >= 0 && parts[b] > v) {
        parts[b + 1] = parts[b];
        b--;
      }
      parts[b + 1] = v;
    }
    if (np == 0) {
      snprintf(p, sizeof p, "%s/%s/dev", sysblock, disks[i]);
      n = mdj_stick_add(out, n, max, disks[i], p, devdir, nodedir);
    }
    for (int k = 0; k < np && n < max; k++) {
      char nm[16];
      snprintf(nm, sizeof nm, "%s%d", disks[i], parts[k]);
      snprintf(p, sizeof p, "%s/%s/%s/dev", sysblock, disks[i], nm);
      n = mdj_stick_add(out, n, max, nm, p, devdir, nodedir);
    }
  }
  return n;
}
#endif
