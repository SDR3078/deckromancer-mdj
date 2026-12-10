/* minimal config.h for libmad 0.15.1b without autotools (host + arm-linux-musleabi via zig) */
#define HAVE_ASSERT_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_ERRNO_H 1
#define SIZEOF_INT 4
#define SIZEOF_LONG __SIZEOF_LONG__
#define SIZEOF_LONG_LONG 8
#ifndef FPM_DEFAULT
# if defined(__arm__)
#  define FPM_ARM 1
# else
#  define FPM_64BIT 1
# endif
#endif
#define OPT_ACCURACY 1
