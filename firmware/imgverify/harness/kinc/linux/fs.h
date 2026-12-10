#ifndef _KSHIM_FS_H
#define _KSHIM_FS_H
/* imgverify shim for <linux/fs.h>: only what init/initramfs.c touches. */
#include <linux/types.h>
#include <linux/stat.h>
#include <linux/fcntl.h>
#include <linux/time.h>
#include <linux/list.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
/* device-number helpers (rdev is only consumed by sys_mknod) */
#define MKDEV(ma,mi)        (((ma) << 8) | (mi))
static inline unsigned new_encode_dev(unsigned dev){ return dev; }
/* struct stat as seen by init/initramfs.c (clean_path reads only st_mode). */
struct stat { unsigned int st_mode; unsigned long st_ino; unsigned int st_nlink; };
/* do_utimes is provided by the harness */
struct timespec;
long do_utimes(int dfd, char *filename, struct timespec *t, int flags);
#endif
