#ifndef _KSHIM_INIT_H
#define _KSHIM_INIT_H
#include <linux/compiler.h>
/* registration macros collapse to nothing; the harness calls the functions directly */
#define __setup(str, fn)
#define rootfs_initcall(fn)
#define core_initcall(fn)
#define device_initcall(fn)
#define LIST_HEAD_INIT(name) { &(name), &(name) }
#endif
