#ifndef _KSHIM_COMPILER_H
#define _KSHIM_COMPILER_H
/* imgverify shim: replaces <linux/compiler.h> for the userspace harness. */
#define __user
#define __force
#define __init
#define __initdata
#define __exit
#define likely(x)   (x)
#define unlikely(x) (x)
#ifndef __attribute_const__
#define __attribute_const__
#endif
#endif
