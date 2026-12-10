/*
 * sbx.c — sandbox filesystem backend for the imgverify L1 harness (see sbx.h).
 * Uses only the host libc. Every path from the cpio is taken relative to the
 * sandbox root; absolute paths and ".." escapes are refused and counted.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <errno.h>
#include "sbx.h"

static char g_root[4096];
static FILE *g_log;

unsigned long sbx_n_open, sbx_n_mkdir, sbx_n_mknod, sbx_n_symlink,
              sbx_n_link, sbx_n_link_fail, sbx_n_unlink, sbx_n_escape, sbx_bytes;

void sbx_init(const char *root, const char *oplog_path)
{
    snprintf(g_root, sizeof g_root, "%s", root);
    umask(0);
    g_log = oplog_path ? fopen(oplog_path, "w") : NULL;
    sbx_n_open = sbx_n_mkdir = sbx_n_mknod = sbx_n_symlink = sbx_n_link =
        sbx_n_link_fail = sbx_n_unlink = sbx_n_escape = sbx_bytes = 0;
}

static void logop(const char *fmt, ...)
{
    if (!g_log) return;
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
    fputc('\n', g_log);
}

/* Join root + a cpio path, confined to the sandbox. The kernel unpacks with the
 * new rootfs as both root and CWD, so an absolute member name ("/dev/null", or the
 * leaked LTIB build-dir "/home/<user>/...") resolves under the rootfs exactly like
 * its relative form. We mirror that by stripping leading slashes. A ".." component
 * could escape a real directory tree (the kernel can't, since rootfs IS /), so it
 * is still refused and counted — initramfs cpios never contain one. Returns 0 on
 * refusal. */
static int joinp(const char *path, char *out, size_t n)
{
    if (!path || !*path) return 0;
    while (*path == '/') path++;           /* absolute -> rootfs-relative */
    if (!*path) { snprintf(out, n, "%s", g_root); return 1; }   /* "/" itself */
    const char *p = path;
    while (*p) {
        if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || p[2] == '\0')
            && (p == path || p[-1] == '/')) {
            sbx_n_escape++; logop("ESCAPE dotdot %s", path); return 0;
        }
        p++;
    }
    snprintf(out, n, "%s/%s", g_root, path);
    return 1;
}

int sbx_open(const char *path, int flags, unsigned int mode)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    int fd = open(fp, flags, mode & 07777);
    logop("open %s flags=0%o mode=0%o -> %d", path, flags, mode, fd);
    if (fd >= 0) sbx_n_open++;
    return fd;
}
long sbx_write(int fd, const void *buf, unsigned long n)
{
    long w = write(fd, buf, n);
    if (w > 0) sbx_bytes += w;
    return w;
}
int sbx_close(int fd){ return close(fd); }

int sbx_mkdir(const char *path, unsigned int mode)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    int r = mkdir(fp, mode & 07777);
    logop("mkdir %s mode=0%o -> %d", path, mode, r);
    if (r == 0 || errno == EEXIST) { sbx_n_mkdir++; return 0; }
    return r;
}
int sbx_mknod(const char *path, unsigned int mode, unsigned int dev)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    int r = mknod(fp, mode, dev);
    logop("mknod %s mode=0%o dev=0x%x -> %d%s", path, mode, dev, r,
          (r < 0) ? " (emulated as placeholder)" : "");
    if (r < 0) {           /* unprivileged / unsupported: leave a placeholder so the path exists */
        int fd = open(fp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
    }
    sbx_n_mknod++;
    return 0;
}
int sbx_symlink(const char *oldp, const char *newp)
{
    char fp[8192]; if (!joinp(newp, fp, sizeof fp)) return -1;
    int r = symlink(oldp, fp);         /* target (oldp) stored verbatim, as the kernel does */
    logop("symlink %s -> %s (target %s) rc=%d", newp, fp, oldp, r);
    if (r == 0) sbx_n_symlink++;
    return r;
}
int sbx_link(const char *oldp, const char *newp)
{
    char fo[8192], fn[8192];
    if (!joinp(oldp, fo, sizeof fo) || !joinp(newp, fn, sizeof fn)) return -1;
    int r = link(fo, fn);
    logop("link %s -> %s rc=%d", oldp, newp, r);
    if (r == 0) sbx_n_link++; else sbx_n_link_fail++;
    return r;
}
int sbx_unlink(const char *path)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    int r = unlink(fp);
    logop("unlink %s rc=%d", path, r);
    if (r == 0) sbx_n_unlink++;
    return r;
}
int sbx_rmdir(const char *path)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    int r = rmdir(fp);
    logop("rmdir %s rc=%d", path, r);
    return r;
}
int sbx_chmod(const char *path, unsigned int mode)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    return chmod(fp, mode & 07777);
}
int sbx_lchown(const char *path, unsigned int u, unsigned int g)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    return lchown(fp, u, g);
}
int sbx_fchown(int fd, unsigned int u, unsigned int g){ return fchown(fd, u, g); }
int sbx_fchmod(int fd, unsigned int mode){ return fchmod(fd, mode & 07777); }
int sbx_ftruncate(int fd, long len){ return ftruncate(fd, len); }

int sbx_lstat_mode(const char *path, unsigned int *mode)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    struct stat st;
    if (lstat(fp, &st) != 0) return -1;
    *mode = st.st_mode;
    return 0;
}
int sbx_utime(const char *path, long mtime)
{
    char fp[8192]; if (!joinp(path, fp, sizeof fp)) return -1;
    struct timeval tv[2];
    tv[0].tv_sec = mtime; tv[0].tv_usec = 0;
    tv[1].tv_sec = mtime; tv[1].tv_usec = 0;
    return lutimes(fp, tv);
}
