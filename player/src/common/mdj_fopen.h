/* mdj_fopen.h — the one place through which every reader opens its files.
 * A path under MDJ_LINK_PREFIX is a file on the other player's stick, and comes over the LINK port (mdj_link.h). Any
 * other path is a plain fopen. The readers do not know the difference: the LINK client hands them a FILE* as well, made
 * with fopencookie. It reads 64 KB ahead, so a track of the other stick costs one request for each 64 KB, and a seek
 * costs one. The player sets the hook. Tests and tools never do, and get fopen. */
#ifndef MDJ_FOPEN_H
#define MDJ_FOPEN_H
#include <stdio.h>
#include <string.h>
#define MDJ_LINK_PREFIX     "/@link/" /* "/@link/Contents/x.mp3" = Contents/x.mp3 on the peer's stick */
#define MDJ_LINK_PREFIX_LEN 7
static FILE *(*mdj_fopen_hook)(const char *path, const char *mode) = 0;

static inline int mdj_path_is_link(const char *path) {
  return path && !strncmp(path, MDJ_LINK_PREFIX, MDJ_LINK_PREFIX_LEN);
}

__attribute__((noinline, unused)) static FILE *mdj_fopen(const char *path, const char *mode) {
  if (mdj_path_is_link(path))
    return mdj_fopen_hook ? mdj_fopen_hook(path, mode) : NULL;
  return fopen(path, mode);
}
#endif
