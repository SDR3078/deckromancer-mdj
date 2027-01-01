/* mdj_fsync.h — a file on the stick replaced so that a pull at any moment leaves the old one or the new one, whole; and
 * without sync().
 *
 * Why no sync(): it commits every filesystem that is mounted, and after a takeover the stock app's settings UBIFS often
 * still is. That would be a write to the NAND (SAFETY C1; firmware/brick_audit.py R8).
 *
 * What the unit's 2.6.31 vfat does with a stick that is mounted without sync and dirsync (app_stick.h), read in its
 * kernel:
 *   - An fsync, of a file or of a folder, writes its own buffers, then its directory entry when the inode is dirty,
 *     then the FAT's buffers.
 *   - A rename over a file only marks the moved inode dirty. Its new entry reaches the stick when that inode is
 *     written: by an fsync of the renamed file, or by the read-only remount, which syncs the filesystem. The player
 *     remounts after each write (app_stick_rw).
 *   - The replaced file's clusters are freed in the FAT when its last user lets go of it: at the rename, when nobody
 *     holds it open.
 * So an fsync of the folder right after the rename would write the FAT with the old file's clusters free, while the old
 * entry still names them. mdj_replace keeps an order in which every state between its calls holds the old file or the
 * new one, whole. At worst some clusters are left that no entry names, and a disk check gives those back.
 *
 * What it takes besides:
 *   - The temp file's folder must be on the stick itself. A new folder's own blocks are not written by its fsync but by
 *     its parent's: the player fsyncs PIONEER/ and the stick's root when it has made MDJ/ (app_mdj_dir in app_save.h).
 *   - When step 3 or 4 of mdj_replace fails, the new entry may not be on the stick. The old file then stays open
 *     (mdj_replace_held), and its clusters stay taken in every FAT the kernel writes. The read-only remount syncs the
 *     stick, and then fails with EBUSY because a replaced file is open: the player lets the files go and remounts once
 *     more (app_stick_rw).
 *   - The folder of a temp file that is removed is fsynced at once (mdj_remove_synced). The remount writes the blocks
 *     in their order on the stick, the FAT before the folders. A cut between the two would leave the temp's entry on
 *     free clusters, and the next write of that temp would break the FAT.
 *
 * What it does not cover:
 *   - A write that the stick refused (EIO) is lost to the kernel too. A folder whose write failed may still name the
 *     temp file when the renamed file's entry is written: two entries on one chain, until a disk check. Nothing in user
 *     space can tell.
 *   - A cut inside one fsync. The kernel writes a file's data, then its entry, then the FAT: a new temp file's entry
 *     can stand ahead of its clusters. In the root's fsync after MDJ/ is made, MDJ/'s entry can stand ahead of its
 *     zeroed cluster. Had that cluster held a folder that was deleted on a PC, its old entries would come back.
 * FINDINGS Addendum 58 §1.5 */
#ifndef MDJ_FSYNC_H
#define MDJ_FSYNC_H
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "mdj_devguard.h" /* a temp file's name may be a symlink or a node */

/* flush and fsync an open stream; 0 = ok */
static inline int mdj_fsync_stream(FILE *f) {
  return fflush(f) == 0 && fsync(fileno(f)) == 0 ? 0 : -1;
}

/* opens a temp file for writing: the settings file's, the cue pair's. It is judged on its descriptor before anything is
 * written to it (mdj_devguard.h), for its name may be a symlink to any device. Such a descriptor is closed unused, the
 * name is left as it is, and errno is EACCES. NULL: not opened */
__attribute__((noinline, unused)) static FILE *mdj_tmp_open(const char *tmp, const char *mode) {
  FILE *f = fopen(tmp, mode);
  if (f && mdj_fd_forbidden(fileno(f), tmp)) {
    fclose(f);
    errno = EACCES;
    f = 0;
  }
  return f;
}

/* fsync the directory that holds `path`; 0 = ok (one copy, not one at each call: the image's room) */
__attribute__((noinline)) static inline int mdj_fsync_dir_of(const char *path) {
  char d[600];
  snprintf(d, sizeof d, "%s", path);
  char *s = strrchr(d, '/');
  if (!s)
    snprintf(d, sizeof d, ".");
  else if (s == d)
    d[1] = 0;
  else
    *s = 0;
  int fd = open(d, O_RDONLY | O_DIRECTORY);
  if (fd < 0)
    return -1;
  int r = fsync(fd);
  close(fd);
  return r;
}

/* remove a temp file and fsync its folder (the file's head says why); errno is kept */
static inline void mdj_remove_synced(const char *p) {
  int e = errno;
  if (remove(p) == 0)
    mdj_fsync_dir_of(p);
  errno = e;
}

/* the replaced files that mdj_replace keeps open (the file's head): how many there are, and letting them go, which
 * frees their clusters in RAM */
#define MDJ_HELD_MAX 8
static int mdj_held_fd[MDJ_HELD_MAX], mdj_held_n;

static inline int mdj_replace_held(void) {
  return mdj_held_n;
}

static inline void mdj_replace_release(void) {
  while (mdj_held_n > 0)
    close(mdj_held_fd[--mdj_held_n]);
}

/* replace `path` by `tmp`, which is written and fsynced and stands on the same filesystem, in this order (the file's
 * head says why):
 *   1. open the old file: its clusters stay taken while we hold it;
 *   2. rename the temp file over it;
 *   3. fsync the temp file's folder: the temp's entry is gone, and no entry names the new data yet;
 *   4. open and fsync the renamed file: its new entry is written, the new file is in place, and no entry names the old
 *      data;
 *   5. close the old file: its clusters are freed, in RAM;
 *   6. fsync the file's folder: the FAT is written with them free, and the stick is clean before the remount.
 * It returns:
 *    0  replaced, and on the stick
 *    1  replaced, but step 3 or 4 failed (a pull?), and the stick may hold either file. The old one stays open until
 *       mdj_replace_release(). The temp's folder is fsynced once more: where step 3 could not even open it, the temp's
 *       entry leaves the stick now, before the remount writes the new one
 *   -1  not replaced: the temp is removed and the file is as it was; errno says why */
static inline int mdj_replace(const char *tmp, const char *path) {
  int ofd = open(path, O_RDONLY), e = errno, r = -1;
  /* (no old file: nothing to hold) */
  if (ofd >= 0 || e == ENOENT) {
    r = rename(tmp, path);
    e = errno;
  }
  if (r != 0) {
    if (ofd >= 0)
      close(ofd);
    mdj_remove_synced(tmp);
    errno = e;
    return -1;
  }
  r = mdj_fsync_dir_of(tmp);
  /* (not after a failed step 3: the temp's entry may still be on the stick, and two entries would then name one
   * chain) */
  if (r == 0) {
    int nfd = open(path, O_RDONLY);
    r = nfd < 0 ? -1 : fsync(nfd);
    e = errno;
    if (nfd >= 0)
      close(nfd);
    errno = e;
  }
  if (r != 0) {
    e = errno;
    mdj_fsync_dir_of(tmp);
    /* (a full list: it stays open, and nobody closes it) */
    if (ofd >= 0 && mdj_held_n < MDJ_HELD_MAX)
      mdj_held_fd[mdj_held_n++] = ofd;
    errno = e;
    return 1;
  }
  if (ofd >= 0)
    close(ofd);
  mdj_fsync_dir_of(path); /* (the new file is in place whatever this gives) */
  return 0;
}
#endif
