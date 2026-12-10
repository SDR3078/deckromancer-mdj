/* mdj_devguard.h — the devices the player never writes to, whatever path names them (SAFETY C1; Addendum 58 review G4).
 * Every device the player opens for writing comes from a default path or from an option: --keyb, --vfd, --fb, --tty0,
 * --pcm, --pcm2, --jog, the sim's --sim and screenshots, MDJ_HANDOVER (mdj_output_test takes no paths: it opens /dev/keyb and
 * /dev/vfd only), and the write-back's temp files, whose names follow --settings and --stick (mdj_tmp_open, mdj_fsync.h;
 * second review S17). An option typed in the LAN shell can name any node. Before
 * this check, `--tty0 /dev/mtd0` (char 90:0; the stock kernel has mtdchar built in) would have had the console's ten
 * escape bytes programmed into the boot area, because mdj_console_disarm asked only for "a character device". So each of
 * those opens is checked on the descriptor itself, by its device number, before anything is written, mapped or sent to it:
 *   char 90    an MTD device (/dev/mtdN, /dev/mtdNro)
 *   block 31   an mtdblock (/dev/mtdblockN)
 *   char 1     a memory device (mem, kmem, null, port, zero, full, random, urandom, kmsg ...)
 *   char 10:63 the stock kernel's mxs_viim ("virtual IIM", also /dev/mxc_mem): its mmap maps, uncached, its two register
 *              resources — in Freescale's code DIGCTL and OCOTP, the fuse controller — for the length asked. A misc device:
 *              its minor is dynamic, 63 as the first one the stock kernel registers (the first unit's v2 report, dev.txt:
 *              `cr--r--r-- 10, 63 mxs_viim`, `mxc_mem -> mxs_viim`; FINDINGS Addendum 74). The other misc devices stay allowed
 * Such a descriptor is closed again unused, and the open fails with EACCES and a log line naming the path and the numbers.
 * The check goes by number, not by name: a symlink, a node made elsewhere or a path spelt another way is the same device.
 * By the 2.6.31 sources, the open itself changes nothing on these devices: mtdchar takes a reference, mtdblock sets up a
 * cache that this open never fills, and the memory devices check a capability. It is the write after the open that would
 * reach the device. UBI's nodes have no fixed number and are not judged here (the host runs' shim and the syscall audit
 * refuse them by name).
 *   mdj_dev_forbidden(st_mode, st_rdev)   1 for such a device (display_safety_test feeds it crafted numbers)
 *   mdj_fd_forbidden(fd, path)            1, and the log line, when the open descriptor fd is one (fstat); the caller
 *                                         closes it. A descriptor fstat cannot judge is not refused here. */
#ifndef MDJ_DEVGUARD_H
#define MDJ_DEVGUARD_H
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
/* what the guard says: stderr by default; the player routes it through app_au_say (mdj_player.c), so that a PCM the audio thread
 * opens and the guard refuses there (the mirror, a reopen) is said by the main loop, never by that thread (FINDINGS Addendum 82 §3) */
#ifndef MDJ_DEVGUARD_SAY
#define MDJ_DEVGUARD_SAY(...) fprintf(stderr,__VA_ARGS__)
#endif

static inline int mdj_dev_forbidden(mode_t mode,dev_t rdev){
  if(S_ISCHR(mode)) return major(rdev)==1||major(rdev)==90||(major(rdev)==10&&minor(rdev)==63);
  if(S_ISBLK(mode)) return major(rdev)==31;
  return 0; }
__attribute__((noinline,unused)) static int mdj_fd_forbidden(int fd,const char*path){   /* one copy, not one at each open */
  struct stat st; if(fd<0||fstat(fd,&st)!=0||!mdj_dev_forbidden(st.st_mode,st.st_rdev)) return 0;
  MDJ_DEVGUARD_SAY("%s: %s device %u:%u, %s: refused, nothing written to it\n",path?path:"(default path)",S_ISBLK(st.st_mode)?"block":"char",
          (unsigned)major(st.st_rdev),(unsigned)minor(st.st_rdev),major(st.st_rdev)==1?"a memory device":major(st.st_rdev)==10?"the chip's register window (mxs_viim)":"an MTD device");
  return 1; }
#endif
