/*
 * harness_api.h — the scalar-only boundary between the two translation units of
 * the L1 harness: initramfs_unit.c (the kernel code under test, compiled against
 * the shim <linux/...> headers) and harness_main.c (the driver, compiled against
 * the host libc). Keeping them apart avoids the inevitable struct stat / loff_t /
 * struct timespec / O_* clashes between the kernel shims and the real libc.
 */
#ifndef IMGVERIFY_HARNESS_API_H
#define IMGVERIFY_HARNESS_API_H

/* Implemented in initramfs_unit.c: runs the real unpack_to_rootfs over buf[0..len)
 * and returns the kernel's error message (NULL on success). */
char *harness_unpack(char *buf, unsigned len);

/* Implemented in harness_main.c: called by the kernel-shim panic(); never returns
 * (longjmps back into main so a panic is reported, not aborted). */
void harness_on_panic(const char *msg);

#endif
