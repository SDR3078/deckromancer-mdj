#ifndef _KSHIM_INITRD_H
#define _KSHIM_INITRD_H
extern unsigned long initrd_start, initrd_end;
void free_initrd_mem(unsigned long start, unsigned long end);
#endif
