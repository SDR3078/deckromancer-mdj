/* mdj_fsync.h — a file written to the stick made durable without sync(). A global sync() commits every mounted
 * filesystem, and after a takeover the stock app's settings UBIFS is often still mounted: each player sync() was a UBIFS
 * commit on mtd1, a NAND write outside the stick (INIT-8, Addendum 57; brick_audit.py R8 since Addendum 58).
 * What an fsync does on the unit's 2.6.31 vfat (read from its kernel, Addendum 58 review finding F2): fat_file_fsync, for a file
 * and a folder alike, is simple_fsync — the inode's own buffers, then its directory entry when the inode is dirty — plus the
 * FAT's buffers. A rename over a file only marks the moved inode dirty: its new directory entry reaches the stick when that
 * inode is written (an fsync of the renamed file, or the read-only remount, whose sync of the filesystem is the commit point).
 * The temp file's entry is marked deleted in its folder's buffers, and the replaced file's clusters are freed in the FAT when
 * its last user lets go — at the rename, for a file nobody holds open. So the folder fsyncs that used to follow the rename
 * wrote the FAT with the old file's clusters free while its entry still pointed at them, and dropped the temp's entry, while
 * the new entry stayed in RAM until the remount: a pull in between left a file on free clusters and the new data unnamed.
 * mdj_replace() orders it so that every state the stick can be cut in, between its calls, holds the old file or the new one,
 * whole, at worst beside a cluster chain no entry names (lost space, what a disk check reclaims) — provided the temp's folder
 * is itself on the stick: a folder made in this mount (MDJ/ on a fresh stick) keeps its blocks on its parent's buffer list,
 * which its own fsync does not write, so the player fsyncs PIONEER/ and the stick root after making it (app_mdj_dir,
 * mdj_player.c; Addendum 58 second review S1). The stick is mounted without
 * sync or dirsync (mdj_player.c), and the read-only remount after each write (app_stick_rw) syncs it as well.
 * When step 3 or 4 below fails (a folder that cannot be opened, an fsync that returns an error, a pull), the new entry is not
 * known to be on the stick, so the old file is not let go: it stays open (mdj_replace_held), its clusters allocated in every
 * FAT the kernel writes, until the read-only remount has synced the stick. On the unit's kernel that remount then fails with
 * EBUSY — after its sync — while a replaced file is open (do_remount_sb, fs_may_remount_ro; Linux 2.6.32 does the same), so
 * the player lets the files go and remounts again (app_stick_rw). Before, the old file was let go at once, and the next folder
 * fsync — the EXT's — wrote the FAT with the DAT's old clusters free while the DAT's entry still named them (the check of
 * review finding F2).
 * A removed temp file's folder is fsync'd at once (mdj_remove_synced): its entry leaves the stick before the FAT frees its
 * clusters. Left to the remount, which writes the device in block order, the FAT before the folders, a cut between could leave
 * a temp entry on free clusters, which the next write's takeover of that temp turns into a FAT error.
 * Not covered: a write the stick refused (EIO) is lost to the kernel too, so a folder whose write failed may still name the
 * temp file when the renamed file's entry is written — two entries, one chain, until a disk check. Nothing from user space can
 * tell. And the cuts above are between calls: inside one fsync the kernel writes a file's data, then its entry, then the FAT,
 * so a cut there can leave a new temp file's entry ahead of its clusters (the temp file only) — and inside the root's fsync
 * after MDJ/ is made, MDJ/'s entry ahead of its zeroed cluster: if that cluster held a folder deleted on a PC, its old entries
 * come back (the third review's stick-8; FINDINGS Addendum 58 §1.5). */
#ifndef MDJ_FSYNC_H
#define MDJ_FSYNC_H
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "mdj_devguard.h"                 /* a temp file's name may be a symlink or a node: never an MTD or memory device (S17) */
/* flush and fsync an open stream; 0 = ok */
static inline int mdj_fsync_stream(FILE*f){ return fflush(f)==0&&fsync(fileno(f))==0?0:-1; }
/* open a temp file for writing (the settings file's, the cue pair's), judged on its descriptor before anything is written to it
 * (mdj_devguard.h; Addendum 58 second review S17: `--settings PATH` wrote PATH.tmp unjudged, so a symlink there named any
 * device). Such a descriptor is closed unused, the name left as it is, and the open fails with EACCES. NULL = not opened. */
__attribute__((noinline,unused)) static FILE*mdj_tmp_open(const char*tmp,const char*mode){
  FILE*f=fopen(tmp,mode); if(f&&mdj_fd_forbidden(fileno(f),tmp)){ fclose(f); errno=EACCES; f=0; } return f; }
/* fsync the directory that holds `path`; 0 = ok (one copy, not inlined at each call: the image's room) */
__attribute__((noinline)) static inline int mdj_fsync_dir_of(const char*path){
  char d[600]; snprintf(d,sizeof d,"%s",path); char*s=strrchr(d,'/');
  if(!s) snprintf(d,sizeof d,"."); else if(s==d) d[1]=0; else *s=0;
  int fd=open(d,O_RDONLY|O_DIRECTORY); if(fd<0) return -1; int r=fsync(fd); close(fd); return r; }
/* remove a temp file and fsync its folder (above); errno is kept */
static inline void mdj_remove_synced(const char*p){ int e=errno; if(remove(p)==0) mdj_fsync_dir_of(p); errno=e; }
/* the replaced files mdj_replace keeps open (above): how many, and letting them go (their clusters freed, in RAM) */
#define MDJ_HELD_MAX 8
static int mdj_held_fd[MDJ_HELD_MAX], mdj_held_n;
static inline int mdj_replace_held(void){ return mdj_held_n; }
static inline void mdj_replace_release(void){ while(mdj_held_n>0) close(mdj_held_fd[--mdj_held_n]); }
/* replace `path` by `tmp` (written and fsync'd, on the same filesystem), in the order above:
 *   1. open the old file: its clusters stay allocated while we hold it;
 *   2. rename the temp file over it;
 *   3. fsync the temp file's folder: the temp's entry is gone, the new data a chain no entry names yet;
 *   4. open and fsync the renamed file: its new entry is written, the new file in place, the old chain unnamed;
 *   5. close the old file: its clusters are freed (in RAM);
 *   6. fsync the file's folder: the FAT is written with them free, the stick clean before the remount.
 * 0 = replaced, on the stick; 1 = replaced, but step 3 or 4 failed (a pull?): the stick may hold either file, the old one
 * stays open until mdj_replace_release(), and the temp's folder is fsync'd once more (a failure that wrote nothing — the folder
 * could not be opened — is written now, the temp's entry off the stick before the remount writes the new one);
 * -1 = not replaced: the temp removed, the file as it was (errno says why). */
static inline int mdj_replace(const char*tmp,const char*path){
  int ofd=open(path,O_RDONLY), e=errno, r=-1;
  if(ofd>=0||e==ENOENT){ r=rename(tmp,path); e=errno; }                    /* (no old file: nothing to hold) */
  if(r!=0){ if(ofd>=0) close(ofd); mdj_remove_synced(tmp); errno=e; return -1; }
  r=mdj_fsync_dir_of(tmp);
  if(r==0){ int nfd=open(path,O_RDONLY); r=nfd<0?-1:fsync(nfd); e=errno; if(nfd>=0) close(nfd); errno=e; }   /* (not after a failed
                                                                             * step 3: the temp's entry may still be on the stick, and
                                                                             * two entries would then name one chain) */
  if(r!=0){ e=errno; mdj_fsync_dir_of(tmp);
    if(ofd>=0&&mdj_held_n<MDJ_HELD_MAX) mdj_held_fd[mdj_held_n++]=ofd;      /* (a full list: it stays open, untracked) */
    errno=e; return 1; }
  if(ofd>=0) close(ofd);
  mdj_fsync_dir_of(path);                                                    /* (the new file is in place whatever this gives) */
  return 0;
}
#endif
