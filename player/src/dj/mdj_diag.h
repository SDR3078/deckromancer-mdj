/* mdj_diag.h — the diagnostics' system files: what the kernel, /proc, /sys and /dev say about a unit, copied to the
 * stick.
 *
 * When a file MDJ_DIAG stands in the stick's root, the player writes MDJ/diag/N/ before its main loop begins (app_diag
 * in app_report.h). It holds what the bring-up needs and nobody can read without a serial console. mdj_diag_system
 * writes the first part of it: the kernel's ring buffer, /proc (cpu, memory, mounts, partitions, devices, interrupts,
 * modules, the mtd table, input devices, ALSA cards), a list of /dev with its numbers, the attributes of fb0 and others
 * in sysfs, the checker's log and the syslog.
 *
 * app_diag adds the player's own view, and on the unit two things more. It lights the LEDs one after the other, bit 0
 * to 31, 400 ms each ("LED WALK bit N" on the screen: film the panel). Then it records /dev/keyb for 40 s while the
 * screen asks for every control to be touched (input.txt: the raw records and their fields, a line for each change). At
 * last MDJ_DIAG is moved into the folder, so it runs once for each time it is asked for.
 *
 * It reads /proc, /sys, the kernel's log and the stick, and never the node of a flash device. FINDINGS Addendum 35 */
#ifndef MDJ_DIAG_H
#define MDJ_DIAG_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/sysmacros.h>
#include <sys/klog.h>
#include <errno.h>

static inline int64_t mdj_diag_copy(const char *src, const char *dst, int64_t cap) {
  FILE *i = fopen(src, "rb");
  if (!i)
    return -1;
  FILE *o = fopen(dst, "wb");
  if (!o) {
    fclose(i);
    return -1;
  }
  char b[4096];
  int64_t n = 0;
  size_t r;
  while ((r = fread(b, 1, sizeof b, i)) > 0 && n < cap) {
    fwrite(b, 1, r, o);
    n += (int64_t)r;
  }
  fclose(i);
  fclose(o);
  return n;
}

static inline void mdj_diag_dmesg(const char *dst) {
  int n = klogctl(10, 0, 0);
  if (n <= 0)
    n = 65536;
  if (n > 1 << 20)
    n = 1 << 20;
  char *b = (char *)malloc((size_t)n);
  if (!b)
    return;
  int got = klogctl(3, b, n);
  FILE *o = fopen(dst, "wb");
  if (o) {
    if (got > 0)
      fwrite(b, 1, (size_t)got, o);
    else
      fprintf(o, "(klogctl failed: %s)\n", strerror(errno));
    fclose(o);
  }
  free(b);
}

static inline void mdj_diag_devlist(const char *dir, FILE *o, int depth) {
  DIR *d = opendir(dir);
  if (!d)
    return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
      continue;
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (lstat(p, &st))
      continue;
    char t = S_ISCHR(st.st_mode)   ? 'c'
             : S_ISBLK(st.st_mode) ? 'b'
             : S_ISDIR(st.st_mode) ? 'd'
             : S_ISLNK(st.st_mode) ? 'l'
                                   : '-';
    if (t == 'c' || t == 'b')
      fprintf(o, "%c %3u:%-3u %s\n", t, (unsigned)major(st.st_rdev), (unsigned)minor(st.st_rdev), p);
    else if (t == 'l') {
      char l[256];
      ssize_t k = readlink(p, l, sizeof l - 1);
      if (k < 0)
        k = 0;
      l[k] = 0;
      fprintf(o, "l %s -> %s\n", p, l);
    } else
      fprintf(o, "%c %s\n", t, p);
    if (t == 'd' && depth > 0)
      mdj_diag_devlist(p, o, depth - 1);
  }
  closedir(d);
}

/* the small text attributes of one sysfs directory (name, bits_per_pixel, ...). Not cpuinfo_cur_freq in cpu0's cpufreq
 * folder: on the unit's 2.6.31 its read asks the clock driver and runs the kernel's rate check, so it is not a pure
 * read (DECISIONS Q45) */
static inline void mdj_diag_sysdir(const char *dir, FILE *o) {
  DIR *d = opendir(dir);
  if (!d) {
    fprintf(o, "%s: %s\n", dir, strerror(errno));
    return;
  }
  struct dirent *e;
  fprintf(o, "== %s\n", dir);
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.' || !strcmp(e->d_name, "cpuinfo_cur_freq"))
      continue;
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(p, &st) || !S_ISREG(st.st_mode))
      continue;
    FILE *f = fopen(p, "r");
    if (!f)
      continue;
    char b[200];
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    for (size_t i = 0; i < n; i++)
      if (b[i] == '\n')
        b[i] = ' ';
    fprintf(o, "  %s = %s\n", e->d_name, b);
  }
  closedir(d);
}

/* copies the system-level files into <dir>; returns how many were found */
static inline int mdj_diag_system(const char *dir) {
  static const char *files[][2] = {{"/proc/version", "version.txt"},
                                   {"/proc/cmdline", "cmdline.txt"},
                                   {"/proc/cpuinfo", "cpuinfo.txt"},
                                   {"/proc/meminfo", "meminfo.txt"},
                                   {"/proc/mounts", "mounts.txt"},
                                   {"/proc/partitions", "partitions.txt"},
                                   {"/proc/devices", "devices.txt"},
                                   {"/proc/interrupts", "interrupts.txt"},
                                   {"/proc/modules", "modules.txt"},
                                   {"/proc/iomem", "iomem.txt"},
                                   {"/proc/mtd", "mtd.txt"},
                                   {"/proc/bus/input/devices", "input_devices.txt"},
                                   {"/proc/asound/cards", "asound_cards.txt"},
                                   {"/proc/asound/devices", "asound_devices.txt"},
                                   {"/proc/asound/pcm", "asound_pcm.txt"},
                                   {"/proc/uptime", "uptime.txt"},
                                   {"/proc/loadavg", "loadavg.txt"},
                                   {"/tmp/mdj_checker.log", "checker.log"},
                                   {"/syslog.log", "syslog.txt"},
                                   {"/etc/mdj_build.txt", "build.txt"},
                                   {"/etc/inittab", "inittab.txt"},
                                   {"/proc/sys/kernel/hotplug", "hotplug.txt"}};
  int found = 0;
  char dst[512];
  for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
    snprintf(dst, sizeof dst, "%s/%s", dir, files[i][1]);
    if (mdj_diag_copy(files[i][0], dst, 1 << 20) >= 0)
      found++;
  }
  snprintf(dst, sizeof dst, "%s/dmesg.txt", dir);
  mdj_diag_dmesg(dst);
  snprintf(dst, sizeof dst, "%s/dev.txt", dir);
  FILE *o = fopen(dst, "w");
  if (o) {
    mdj_diag_devlist("/dev", o, 2);
    fclose(o);
  }
  snprintf(dst, sizeof dst, "%s/sys_class.txt", dir);
  o = fopen(dst, "w");
  if (o) {
    static const char *dirs[] = {
        "/sys/class/graphics/fb0", "/sys/class/backlight", "/sys/class/leds",
        "/sys/class/input",        "/sys/class/sound",     "/sys/class/block",
        "/sys/class/net",          "/sys/class/misc",      "/sys/devices/system/cpu/cpu0/cpufreq",
        "/sys/module/modexample"};
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
      mdj_diag_sysdir(dirs[i], o);
      DIR *d = opendir(dirs[i]);
      if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
          if (e->d_name[0] == '.')
            continue;
          char p[512];
          snprintf(p, sizeof p, "%s/%s", dirs[i], e->d_name);
          struct stat st;
          if (!stat(p, &st) && S_ISDIR(st.st_mode))
            mdj_diag_sysdir(p, o);
          else {
            char l[256];
            ssize_t k = readlink(p, l, sizeof l - 1);
            if (k > 0) {
              l[k] = 0;
              fprintf(o, "  %s -> %s\n", e->d_name, l);
            }
          }
        }
        closedir(d);
      }
    }
    fclose(o);
  }
  return found;
}
#endif
