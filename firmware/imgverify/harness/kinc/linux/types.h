#ifndef _KSHIM_TYPES_H
#define _KSHIM_TYPES_H
/* imgverify shim for <linux/types.h>: just the integer/typedefs the vendored
 * init/initramfs.c and zlib_inflate code reference in userspace. */
#include <stdint.h>
#include <stddef.h>
typedef unsigned int   mode_t;
typedef unsigned int   uid_t;
typedef unsigned int   gid_t;
typedef long           time_t;
typedef long long      loff_t;
typedef uint8_t        u8;
typedef uint16_t       u16;
typedef uint32_t       u32;
typedef uint64_t       u64;
typedef unsigned long  ulong;
#endif
