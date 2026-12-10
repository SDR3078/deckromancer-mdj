/*
 * initramfs_unit.c — the kernel code under test for L1 (compiled against the shim
 * <linux/...> headers in kinc/, NOT the host libc).
 *
 * It #includes the vendored, unmodified kernel source
 *   vendor/linux-2.6.31/init/initramfs.c
 * and supplies the handful of kernel-facing symbols that file expects —
 * panic/printk/simple_strtoul, the sys_* syscalls (routed to the sbx sandbox
 * backend), do_utimes, the initrd stubs, and decompress_method (which hands back
 * the real kernel gunzip from the separately-compiled lib/decompress_inflate.c +
 * lib/zlib_inflate/*). So the cpio state machine, hardlink handling
 * (find_link/maybe_link), path cleaning, and the gzip inflate are the kernel's
 * own code, byte-for-byte. The libc-facing driver lives in harness_main.c; the
 * two sides meet only across the scalar ABI in harness_api.h.
 */
#include <stdarg.h>

/* shim kernel headers (must precede the sys_* definitions and the vendored .c) */
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/stat.h>
#include <linux/time.h>
#include "sbx.h"
#include "harness_api.h"

/* libc prototypes we need WITHOUT pulling in <stdlib.h>/<stdio.h> (which would
 * drag sys/types.h in and clash with the kernel-shim loff_t/struct timespec). */
int vsnprintf(char *str, unsigned long size, const char *fmt, va_list ap);
unsigned long strtoul(const char *nptr, char **endptr, int base);

/* ---------- kernel-facing shims ---------- */
void panic(const char *fmt, ...)
{
    char b[256];
    va_list a; va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a); va_end(a);
    harness_on_panic(b);   /* never returns */
}
int printk(const char *fmt, ...) { (void)fmt; return 0; }  /* swallow kernel console */
unsigned long simple_strtoul(const char *cp, char **endp, unsigned int base)
{
    return strtoul(cp, endp, base);
}

/* sys_* -> sandbox backend */
long sys_open(const char *f, int fl, int m)          { return sbx_open(f, fl, (unsigned)m); }
long sys_close(int fd)                               { return sbx_close(fd); }
long sys_write(int fd, const char *b, unsigned long c){ return sbx_write(fd, b, c); }
long sys_mkdir(const char *p, int m)                 { return sbx_mkdir(p, (unsigned)m); }
long sys_mknod(const char *p, int m, unsigned d)     { return sbx_mknod(p, (unsigned)m, d); }
long sys_symlink(const char *o, const char *n)       { return sbx_symlink(o, n); }
long sys_link(const char *o, const char *n)          { return sbx_link(o, n); }
long sys_unlink(const char *p)                       { return sbx_unlink(p); }
long sys_rmdir(const char *p)                        { return sbx_rmdir(p); }
long sys_chmod(const char *p, mode_t m)              { return sbx_chmod(p, (unsigned)m); }
long sys_fchmod(int fd, mode_t m)                    { return sbx_fchmod(fd, (unsigned)m); }
long sys_chown(const char *p, uid_t u, gid_t g)      { return sbx_lchown(p, u, g); }
long sys_lchown(const char *p, uid_t u, gid_t g)     { return sbx_lchown(p, u, g); }
long sys_fchown(int fd, uid_t u, gid_t g)            { return sbx_fchown(fd, u, g); }
long sys_ftruncate(int fd, unsigned long len)        { return sbx_ftruncate(fd, (long)len); }
long sys_newlstat(const char *p, struct stat *st)
{
    unsigned m;
    if (sbx_lstat_mode(p, &m)) return -1;
    st->st_mode = m;
    return 0;
}

/* do_utime() in initramfs.c calls this */
long do_utimes(int dfd, char *filename, struct timespec *t, int flags)
{
    (void)dfd; (void)flags;
    return sbx_utime(filename, (long)t[1].tv_sec);
}

/* initrd/kexec stubs referenced by (unused) populate_rootfs/free_initrd */
unsigned long initrd_start = 0, initrd_end = 0;
void free_initrd_mem(unsigned long a, unsigned long b) { (void)a; (void)b; }
char __initramfs_start[1];
char __initramfs_end[1];

/* the real kernel gunzip, from the separately-compiled decompress_inflate.c */
extern int gunzip(unsigned char *inbuf, int len,
                  int (*fill)(void *, unsigned int),
                  int (*flush)(void *, unsigned int),
                  unsigned char *output,
                  int *posp,
                  void (*error)(char *x));

#include <linux/decompress/generic.h>
static int gunzip_wrap(unsigned char *in, int len,
                       int (*fill)(void *, unsigned int),
                       int (*flush)(void *, unsigned int),
                       unsigned char *out, int *pos, void (*err)(char *))
{
    return gunzip(in, len, fill, flush, out, pos, err);
}
/* minimal decompress_method: only gzip is present in these images */
decompress_fn decompress_method(const unsigned char *inbuf, int len, const char **name)
{
    if (len >= 10 && inbuf[0] == 0x1f && inbuf[1] == 0x8b && inbuf[2] == 0x08) {
        if (name) *name = "gzip";
        return gunzip_wrap;
    }
    if (name) *name = NULL;
    return NULL;
}

/* ---------- the kernel code under test, included verbatim ---------- */
#include "init/initramfs.c"

/* ---------- exported wrapper (the only entry the driver calls) ---------- */
char *harness_unpack(char *buf, unsigned len)
{
    return unpack_to_rootfs(buf, len);
}
