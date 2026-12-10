#ifndef _KSHIM_SYSCALLS_H
#define _KSHIM_SYSCALLS_H
/* imgverify shim for <linux/syscalls.h>: the sys_* the initramfs unpacker calls.
 * Implemented by the harness (initramfs_harness.c) over a sandbox directory. */
#include <linux/types.h>
long sys_open(const char *filename, int flags, int mode);
long sys_close(int fd);
long sys_write(int fd, const char *buf, unsigned long count);
long sys_mkdir(const char *path, int mode);
long sys_mknod(const char *path, int mode, unsigned dev);
long sys_symlink(const char *old, const char *new_);
long sys_link(const char *old, const char *new_);
long sys_unlink(const char *path);
long sys_rmdir(const char *path);
long sys_chmod(const char *path, mode_t mode);
long sys_fchmod(int fd, mode_t mode);
long sys_chown(const char *path, uid_t user, gid_t group);
long sys_lchown(const char *path, uid_t user, gid_t group);
long sys_fchown(int fd, uid_t user, gid_t group);
long sys_ftruncate(int fd, unsigned long length);
long sys_newlstat(const char *path, struct stat *st);
#endif
