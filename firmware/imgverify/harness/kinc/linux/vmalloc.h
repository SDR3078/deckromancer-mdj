#ifndef _KSHIM_VMALLOC_H
#define _KSHIM_VMALLOC_H
#include <stddef.h>
void *malloc(size_t);
void  free(void *);
static inline void *vmalloc(size_t n){ return malloc(n); }
static inline void  vfree(void *p){ free(p); }
#endif
