/* nocomm_shim — the stock kernel's /proc for a host build of mdj_netd (LD_PRELOAD): Linux 2.6.31, the unit's, has no
 * /proc/PID/comm (2.6.33 added it), so here an open of /proc/.../comm fails with ENOENT, as there; every other path
 * passes through. tests/netd_test.py --nocomm runs the daemon under it (DECISIONS Q96; FINDINGS Addendum 82 §18): its
 * RESTART and its beacon read comm and found no player on the unit ("RESTART -> player pid 0", FINDINGS Addendum 61
 * §1). Test player 2's proposal (its report §3), taken into the tree with the fix.
 *   gcc -O2 -std=gnu11 -Wall -Werror -shared -fPIC -o nocomm_shim.so tests/nocomm_shim.c -ldl */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
typedef FILE *(*fopen_t)(const char *, const char *);
typedef int (*open_t)(const char *, int, ...);
typedef int (*openat_t)(int, const char *, int, ...);

static int is_comm(const char *p) {
  size_t n = p ? strlen(p) : 0;
  return n > 11 && !strncmp(p, "/proc/", 6) && !strcmp(p + n - 5, "/comm");
}

static mode_t mode_of(int fl, va_list ap) {
  return (fl & (O_CREAT | O_TMPFILE)) ? va_arg(ap, mode_t) : 0;
}

FILE *fopen(const char *p, const char *m) {
  static fopen_t real;
  if (!real)
    real = (fopen_t)dlsym(RTLD_NEXT, "fopen");
  if (is_comm(p)) {
    errno = ENOENT;
    return 0;
  }
  return real(p, m);
}

FILE *fopen64(const char *p, const char *m) {
  static fopen_t real;
  if (!real)
    real = (fopen_t)dlsym(RTLD_NEXT, "fopen64");
  if (is_comm(p)) {
    errno = ENOENT;
    return 0;
  }
  return real(p, m);
}

int open(const char *p, int fl, ...) {
  static open_t real;
  if (!real)
    real = (open_t)dlsym(RTLD_NEXT, "open");
  va_list ap;
  va_start(ap, fl);
  mode_t md = mode_of(fl, ap);
  va_end(ap);
  if (is_comm(p)) {
    errno = ENOENT;
    return -1;
  }
  return real(p, fl, md);
}

int open64(const char *p, int fl, ...) {
  static open_t real;
  if (!real)
    real = (open_t)dlsym(RTLD_NEXT, "open64");
  va_list ap;
  va_start(ap, fl);
  mode_t md = mode_of(fl, ap);
  va_end(ap);
  if (is_comm(p)) {
    errno = ENOENT;
    return -1;
  }
  return real(p, fl, md);
}

int openat(int d, const char *p, int fl, ...) {
  static openat_t real;
  if (!real)
    real = (openat_t)dlsym(RTLD_NEXT, "openat");
  va_list ap;
  va_start(ap, fl);
  mode_t md = mode_of(fl, ap);
  va_end(ap);
  if (is_comm(p)) {
    errno = ENOENT;
    return -1;
  }
  return real(d, p, fl, md);
}
