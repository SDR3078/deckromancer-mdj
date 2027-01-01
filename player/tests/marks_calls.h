/* marks_calls.h — what the audio thread may ask of the system, each named once (SAFETY D5). Read only by
 * tests/clang_check.py, which compiles the player with it in front; the player itself never includes it.
 *
 * None of these allocates, prints or takes a lock that can spin. A call that is not here is a finding, a wanted one
 * too: add it only after reading what it does in musl and in Linux 2.6.31. FINDINGS Addendum 101. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define MAY_CALL __attribute__((nonallocating))

/* the sound card: opened again after an error or with another buffer, written to every period */
int open(const char *, int, ...) MAY_CALL;
int close(int) MAY_CALL;
int fcntl(int, int, ...) MAY_CALL;
int fstat(int, struct stat *) MAY_CALL;
int ioctl(int, int, ...) MAY_CALL;
ssize_t write(int, const void *, size_t) MAY_CALL;
int usleep(unsigned) MAY_CALL;
/* the deck lock (priority inheritance: whoever holds it runs at this thread's priority), its own priority, its
 * clocks */
int pthread_mutex_lock(pthread_mutex_t *) MAY_CALL;
int pthread_mutex_unlock(pthread_mutex_t *) MAY_CALL;
pthread_t pthread_self(void) MAY_CALL;
int pthread_setschedparam(pthread_t, int, const struct sched_param *) MAY_CALL;
int clock_gettime(clockid_t, struct timespec *) MAY_CALL;
int getrusage(int, struct rusage *) MAY_CALL;
/* its log lines, formatted into the ring that the main loop prints (musl's vsnprintf: a FILE of its own on the stack,
 * no lock) */
int vsnprintf(char *restrict, size_t, const char *restrict, va_list) MAY_CALL;
char *strerror(int) MAY_CALL;
int *__errno_location(void) MAY_CALL;
