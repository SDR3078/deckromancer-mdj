#ifndef _KSHIM_SLAB_H
#define _KSHIM_SLAB_H
/* imgverify shim for <linux/slab.h>: kernel allocators -> libc. */
#include <stddef.h>
#define GFP_KERNEL 0
void *malloc(size_t);
void  free(void *);
char *strdup(const char *);
static inline void *kmalloc(size_t n, int f){ (void)f; return malloc(n); }
static inline void *kzalloc(size_t n, int f){ (void)f; void *p=malloc(n); if(p){char*c=p; for(size_t i=0;i<n;i++)c[i]=0;} return p; }
static inline void  kfree(void *p){ free(p); }
static inline char *kstrdup(const char *s, int f){ (void)f; return strdup(s); }
#endif
