#ifndef _KSHIM_TIME_H
#define _KSHIM_TIME_H
#include <linux/types.h>
struct timespec { time_t tv_sec; long tv_nsec; };
#endif
