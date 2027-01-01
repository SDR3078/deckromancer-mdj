/* mdj_devguard.h — the devices that the player never writes to, whatever path names them (SAFETY C1).
 *
 * What the player opens for writing comes from a default path or from an option: --keyb, --vfd, --fb, --tty0, --pcm,
 * --pcm2, --jog, the sim's --sim and screenshots, MDJ_HANDOVER, and the write-back's temp files, whose names follow
 * --settings and --stick (mdj_tmp_open in mdj_fsync.h). An option typed in the LAN shell can name any node. `--tty0
 * /dev/mtd0` would send the console's ten escape bytes into the boot area: it is a character device too, and the stock
 * kernel has mtdchar built in. So each of those opens is checked on its descriptor, by the device's number, before
 * anything is written, mapped or sent to it. (MDJ_HANDOVER, --sim and the screenshots are asked for by stat on the
 * path, before the open; the hand-over's at the start only: SAFETY C1.) What is refused:
 *   char 90     an MTD device (/dev/mtdN, /dev/mtdNro)
 *   block 31    an mtdblock (/dev/mtdblockN)
 *   char 1      a memory device (mem, kmem, null, port, zero, full, random, urandom, kmsg ...)
 *   char 10:63  the stock kernel's mxs_viim ("virtual IIM", also /dev/mxc_mem). Its mmap maps two register windows,
 *               uncached, for the length asked: in Freescale's code DIGCTL and OCOTP, the fuse controller. A misc
 *               device's minor is dynamic, and 63 is the first one the stock kernel gives out: so it stands in a unit's
 *               /dev (FINDINGS Addendum 74). The other misc devices are allowed
 *
 * The number holds where a name does not: a symlink, a node made elsewhere and a path spelt another way are the same
 * device. Such a descriptor is closed unused, and the open fails with EACCES and a line in the log. The open itself
 * changes nothing on these devices. Read in the 2.6.31 sources: mtdchar takes a reference, mtdblock sets up a cache
 * that this open never fills, and the memory devices check a capability. UBI's nodes have no fixed number, so they are
 * not judged here: the host runs' shim and the syscall audit refuse them by name.
 *
 *   mdj_dev_forbidden(st_mode, st_rdev)  1 for such a device (display_safety_test feeds it numbers)
 *   mdj_fd_forbidden(fd, path)           1, and the line in the log, for such a descriptor; the caller closes it. One
 *                                        that fstat cannot judge is not refused */
#ifndef MDJ_DEVGUARD_H
#define MDJ_DEVGUARD_H
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
/* how the guard says it. The player sends it through app_au_say (app_audio.h): the audio thread opens a PCM as well,
 * and that thread never prints (SAFETY D5) */
#ifndef MDJ_DEVGUARD_SAY
#define MDJ_DEVGUARD_SAY(...) fprintf(stderr, __VA_ARGS__)
#endif

static inline int mdj_dev_forbidden(mode_t mode, dev_t rdev) {
  if (S_ISCHR(mode))
    return major(rdev) == 1 || major(rdev) == 90 || (major(rdev) == 10 && minor(rdev) == 63);
  if (S_ISBLK(mode))
    return major(rdev) == 31;
  return 0;
}

/* one copy, not one at each open */
__attribute__((noinline, unused)) static int mdj_fd_forbidden(int fd, const char *path) {
  struct stat st;
  if (fd < 0 || fstat(fd, &st) != 0 || !mdj_dev_forbidden(st.st_mode, st.st_rdev))
    return 0;
  MDJ_DEVGUARD_SAY("%s: %s device %u:%u, %s: refused, nothing written to it\n", path ? path : "(default path)",
                   S_ISBLK(st.st_mode) ? "block" : "char", (unsigned)major(st.st_rdev), (unsigned)minor(st.st_rdev),
                   major(st.st_rdev) == 1    ? "a memory device"
                   : major(st.st_rdev) == 10 ? "the chip's register window (mxs_viim)"
                                             : "an MTD device");
  return 1;
}
#endif
