/*
 * harness_main.c — libc-world driver for the L1 kernel-initramfs harness.
 *
 * Reads the carved __initramfs blob, sets up the sandbox, calls the kernel code
 * (harness_unpack, in initramfs_unit.c) and reports the result. Compiled against
 * the host libc only; it never includes the kernel shim headers.
 *
 * Usage: initramfs_harness INITRAMFS_BLOB SANDBOX_DIR [OPLOG]
 *   Exit 0 on a clean unpack; 2 if the kernel would emit any error
 *   ("junk in compressed archive", "uncompression error", …); 3 on a panic.
 */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include "sbx.h"
#include "harness_api.h"

static jmp_buf g_jb;
static char    g_panic_msg[256];

void harness_on_panic(const char *msg)
{
    snprintf(g_panic_msg, sizeof g_panic_msg, "%s", msg ? msg : "(null)");
    longjmp(g_jb, 1);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s INITRAMFS_BLOB SANDBOX_DIR [OPLOG]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open blob"); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = malloc(n ? n : 1);
    if (!buf || fread(buf, 1, n, f) != (size_t)n) { fprintf(stderr, "read error\n"); return 2; }
    fclose(f);

    sbx_init(argv[2], argc > 3 ? argv[3] : NULL);

    if (setjmp(g_jb)) {
        printf("UNPACK panic: %s\n", g_panic_msg);
        return 3;
    }

    char *msg = harness_unpack(buf, (unsigned)n);

    printf("UNPACK %s\n", msg ? "FAIL" : "OK");
    if (msg) printf("UNPACK message: %s\n", msg);
    printf("SBX open=%lu mkdir=%lu mknod=%lu symlink=%lu link=%lu link_fail=%lu "
           "unlink=%lu escape=%lu bytes=%lu\n",
           sbx_n_open, sbx_n_mkdir, sbx_n_mknod, sbx_n_symlink, sbx_n_link,
           sbx_n_link_fail, sbx_n_unlink, sbx_n_escape, sbx_bytes);
    return msg ? 2 : 0;
}
