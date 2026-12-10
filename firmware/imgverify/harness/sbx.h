/*
 * sbx.h — sandbox backend for the imgverify L1 kernel-initramfs harness.
 *
 * The harness compiles the real Linux 2.6.31 init/initramfs.c against shim
 * <linux/...> headers (kinc/), so that translation unit cannot also include the
 * host libc headers (conflicting struct stat, O_* values, …). The actual file
 * operations therefore live in sbx.c, which includes only real libc headers and
 * exposes this scalar-only ABI. Every path is confined under the sandbox root.
 */
#ifndef IMGVERIFY_SBX_H
#define IMGVERIFY_SBX_H

void sbx_init(const char *root, const char *oplog_path);
int  sbx_open(const char *path, int flags, unsigned int mode);
long sbx_write(int fd, const void *buf, unsigned long n);
int  sbx_close(int fd);
int  sbx_mkdir(const char *path, unsigned int mode);
int  sbx_mknod(const char *path, unsigned int mode, unsigned int dev);
int  sbx_symlink(const char *oldp, const char *newp);
int  sbx_link(const char *oldp, const char *newp);
int  sbx_unlink(const char *path);
int  sbx_rmdir(const char *path);
int  sbx_chmod(const char *path, unsigned int mode);
int  sbx_lchown(const char *path, unsigned int u, unsigned int g);
int  sbx_fchown(int fd, unsigned int u, unsigned int g);
int  sbx_fchmod(int fd, unsigned int mode);
int  sbx_ftruncate(int fd, long len);
int  sbx_lstat_mode(const char *path, unsigned int *mode);  /* 0 ok, -1 ENOENT */
int  sbx_utime(const char *path, long mtime);

/* counters for the harness summary */
extern unsigned long sbx_n_open, sbx_n_mkdir, sbx_n_mknod, sbx_n_symlink,
                     sbx_n_link, sbx_n_link_fail, sbx_n_unlink, sbx_n_escape,
                     sbx_bytes;

#endif
