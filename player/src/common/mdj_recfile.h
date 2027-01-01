/* mdj_recfile.h — a recorder's memory, and the file into which it goes at the end.
 *
 * The player has two recorders for the tests at the unit, the jog's (mdj_jogrec.h) and the frames' (mdj_framerec.h).
 * Each writes its records into memory that is all there before the first of them, so that nobody waits for a page. When
 * the recording ends the main loop writes the file: a regular one or none, never a device, whatever its name leads to
 * (SAFETY C1). */
#ifndef MDJ_RECFILE_H
#define MDJ_RECFILE_H
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>

/* len bytes, every page touched here; or 0. munmap lets them go */
__attribute__((noinline, unused)) static void *mdj_rec_map(size_t len) {
  void *m = mmap(0, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED)
    return 0;
  memset(m, 0, len);
  return m;
}

/* the file, begun anew: opened without following a link and without waiting, and refused before a byte goes into it
 * where it is no regular one. -1 and errno: it is not open */
__attribute__((noinline, unused)) static int mdj_rec_open(const char *path) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644);
  if (fd < 0)
    return -1;
  struct stat st;
  if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
    return fd;
  close(fd);
  errno = EACCES;
  return -1;
}

/* n bytes into it: 0, or -1 and errno, and then the file is closed */
__attribute__((noinline, unused)) static int mdj_rec_write(int fd, const void *what, size_t n) {
  const uint8_t *b = what;
  while (n) {
    ssize_t w = write(fd, b, n);
    if (w < 0 && errno == EINTR)
      continue;
    if (w <= 0) {
      int e = w ? errno : EIO;
      close(fd);
      errno = e;
      return -1;
    }
    b += w;
    n -= (size_t)w;
  }
  return 0;
}
#endif
