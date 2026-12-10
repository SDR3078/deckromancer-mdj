#ifndef _KSHIM_FCNTL_H
#define _KSHIM_FCNTL_H
/* Values match the host Linux ABI so the harness can pass them straight to libc open(). */
#define O_RDONLY  0
#define O_WRONLY  1
#define O_RDWR    2
#define O_CREAT   0100
#define O_TRUNC   01000
#define AT_FDCWD            -100
#define AT_SYMLINK_NOFOLLOW 0x100
#endif
