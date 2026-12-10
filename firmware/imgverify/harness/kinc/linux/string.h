#ifndef _KSHIM_STRING_H
#define _KSHIM_STRING_H
/* imgverify shim for <linux/string.h>: libc prototypes (link against libc). */
#include <stddef.h>
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);
int   memcmp(const void *, const void *, size_t);
char *strcpy(char *, const char *);
int   strcmp(const char *, const char *);
size_t strlen(const char *);
#endif
