#ifndef _KSHIM_KERNEL_H
#define _KSHIM_KERNEL_H
/* imgverify shim for <linux/kernel.h>. */
#include <linux/types.h>
#include <linux/compiler.h>
int snprintf(char *, size_t, const char *, ...);
#ifndef min
#define min(a,b) ((a) < (b) ? (a) : (b))
#endif
#ifndef max
#define max(a,b) ((a) > (b) ? (a) : (b))
#endif
#ifndef offsetof
#define offsetof(T,m) __builtin_offsetof(T,m)
#endif
#define container_of(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define KERN_INFO
#define KERN_EMERG
#define KERN_WARNING
int printk(const char *, ...);
void panic(const char *fmt, ...);
unsigned long simple_strtoul(const char *cp, char **endp, unsigned int base);
#endif
