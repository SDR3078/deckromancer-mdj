/* audio_safety_test — two audio paths that reach what is plugged into the unit (Addendum 58):
 *  AUD-6  the S/PDIF mirror's writes never block the real-time audio thread. The 2.6.31 PCM core takes a write's
 *         blocking mode from the substream's flags, which only the open and a PREPARE set (snd_pcm_attach_substream,
 *         snd_pcm_pre_prepare, read from the stock kernel: FINDINGS Addendum 57); fcntl(F_SETFL) changes the file's
 *         flags alone. Here mdj_audio.h's open, fcntl, ioctl and close go to a model of that rule, which records the
 *         mode of every write.
 *  AUD-7  a crash mutes the outputs first: a child installs the player's handler (mdj_lights.h) on an mdj_out_t whose
 *         ioctls are recorded into a pipe, then dies of each fatal signal (SIGSEGV by a real store to a PROT_NONE
 *         page); the parent finds the mute (E600 1) recorded and the child killed by that same signal (the crash itself
 *         unchanged).
 *  F30    a crash that is a stack overflow mutes too (Addendum 58 review): the kernel cannot push a signal frame onto a
 *         stack that has run out, so the handler runs on an alternate signal stack. A child overflows its main thread's
 *         stack (cut to 1 MiB; under qemu-user the guest keeps its 8 MiB), and another the 256 KiB stack of a thread
 *         started through mdj_thread_start: the mute recorded, the child killed by SIGSEGV.
 *  G4     --pcm and --pcm2 never reach an MTD or memory device (mdj_devguard.h): a model MTD node (char 90:0) and the
 *         real /dev/null are refused with EACCES before any ioctl.
 *   audio_safety_test   (exit code 1 when a check fails; under ASan run with ASAN_OPTIONS=allow_user_segv_handler=1) */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/sysmacros.h>
#include <pthread.h>
#include <sound/asound.h>
#include "check.h"

/* the PCM model: a stream per descriptor, the file's flags and the substream's (copied at the open and at each
 * PREPARE). The path MTD_PATH gives a node whose fstat says char 90:0 (an MTD device); /dev/null is opened for real
 * (char 1:3). Every ioctl that reaches either is counted (G4: none may). */
#define MTD_PATH "/model/mtd0"

typedef struct {
  int used, file_flags, sub_flags, full, xrun_next, prepares, blocking_writes, nonblock_writes, mtd;
} mt_pcm_t;

static mt_pcm_t mt[8];
static int refused_ioctls;

static mt_pcm_t *mt_get(int fd) {
  return fd >= 100 && fd < 108 && mt[fd - 100].used ? &mt[fd - 100] : 0;
}

static int mt_open(const char *path, int flags, ...) {
  if (!strcmp(path, "/dev/null"))
    return open(path, flags);
  for (int i = 0; i < 8; i++)
    if (!mt[i].used) {
      memset(&mt[i], 0, sizeof mt[i]);
      mt[i].used = 1;
      mt[i].file_flags = mt[i].sub_flags = flags;
      mt[i].mtd = !strcmp(path, MTD_PATH);
      return 100 + i;
    }
  errno = EMFILE;
  return -1;
}

static int mt_fstat(int fd, struct stat *st) {
  mt_pcm_t *p = mt_get(fd);
  if (!p)
    return fstat(fd, st);
  memset(st, 0, sizeof *st);
  st->st_mode = S_IFCHR | 0660;
  /* else a PCM node */
  st->st_rdev = p->mtd ? makedev(90, 0) : makedev(116, 16 + (fd - 100));
  return 0;
}

static int mt_fcntl(int fd, int cmd, ...) {
  mt_pcm_t *p = mt_get(fd);
  if (!p) {
    errno = EBADF;
    return -1;
  }
  va_list ap;
  va_start(ap, cmd);
  /* (every call in mdj_audio.h passes one) */
  int arg = va_arg(ap, int);
  va_end(ap);
  if (cmd == F_GETFL)
    return p->file_flags;
  /* the file's flags, not the substream's */
  if (cmd == F_SETFL) {
    p->file_flags = (p->file_flags & O_ACCMODE) | (arg & ~O_ACCMODE);
    return 0;
  }
  errno = EINVAL;
  return -1;
}

static int mt_ioctl(int fd, unsigned long req, ...) {
  mt_pcm_t *p = mt_get(fd);
  if (!p || p->mtd) {
    refused_ioctls++;
    errno = p ? ENOTTY : EBADF;
    return -1;
  }
  va_list ap;
  va_start(ap, req);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  if (req == SNDRV_PCM_IOCTL_HW_REFINE || req == SNDRV_PCM_IOCTL_SW_PARAMS || req == SNDRV_PCM_IOCTL_DROP ||
      req == SNDRV_PCM_IOCTL_DRAIN || req == SNDRV_PCM_IOCTL_HWSYNC)
    return 0;
  if (req == SNDRV_PCM_IOCTL_HW_PARAMS) {
    struct snd_pcm_hw_params *h = arg;
    const int F = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;
    h->intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - F].min =
        h->intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - F].min * h->intervals[SNDRV_PCM_HW_PARAM_PERIODS - F].min;
    return 0;
  }
  /* snd_pcm_pre_prepare */
  if (req == SNDRV_PCM_IOCTL_PREPARE) {
    p->sub_flags = p->file_flags;
    p->prepares++;
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_DELAY) {
    *(snd_pcm_sframes_t *)arg = 0;
    return 0;
  }
  if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
    struct snd_xferi *x = arg;
    if (p->xrun_next) {
      p->xrun_next = 0;
      errno = EPIPE;
      return -1;
    }
    if (p->sub_flags & O_NONBLOCK) {
      p->nonblock_writes++;
      if (p->full) {
        errno = EAGAIN;
        return -1;
      }
    } else
      /* on a full buffer: the caller sleeps until the device drains */
      p->blocking_writes++;
    x->result = (snd_pcm_sframes_t)x->frames;
    return 0;
  }
  errno = ENOTTY;
  return -1;
}

static int mt_close(int fd) {
  mt_pcm_t *p = mt_get(fd);
  if (p) {
    p->used = 0;
    return 0;
  }
  return close(fd);
}

#define open  mt_open
#define fstat mt_fstat
#define fcntl mt_fcntl
#define ioctl mt_ioctl
#define close mt_close
#include "common/mdj_audio.h"
#include "only_tests.h"
#undef open
#undef fstat
#undef fcntl
#undef ioctl
#undef close
#include "common/mdj_lights.h"

static int crash_pipe[2];

static int rec_ioctl(int fd, unsigned long cmd, unsigned long arg) {
  (void)fd;
  unsigned long v[2] = {cmd, arg};
  ssize_t w = write(crash_pipe[1], v, sizeof v);
  (void)w;
  return 0;
}

/* a child dies of `sig` with the handler installed: 1 if the mute was sent and the child died of that signal */
static int crash_one(int sig, unsigned long *cmd, unsigned long *arg, int *how) {
  *cmd = *arg = 0;
  *how = 0;
  if (pipe(crash_pipe))
    return 0;
  fflush(stdout);
  pid_t pid = fork();
  if (pid < 0)
    return 0;
  if (pid == 0) {
    /* the crash is the test: no core file in the working directory (the tree) */
    struct rlimit nocore = {0, 0};
    setrlimit(RLIMIT_CORE, &nocore);
    close(crash_pipe[0]);
    mdj_out_t o;
    memset(&o, 0, sizeof o);
    o.keyb_fd = -1;
    o.vfd_fd = -1;
    o.ioctl_fn = rec_ioctl;
    mdj_out_crash_mute_install(&o);
    /* a real fault */
    if (sig == SIGSEGV) {
      volatile int *p = (volatile int *)mmap(0, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (p != (volatile int *)MAP_FAILED)
        *p = 1;
    } else
      raise(sig);
    _exit(0);
  }
  close(crash_pipe[1]);
  int st = 0;
  waitpid(pid, &st, 0);
  unsigned long v[2] = {0, 0};
  ssize_t n = read(crash_pipe[0], v, sizeof v);
  close(crash_pipe[0]);
  *cmd = v[0];
  *arg = v[1];
  *how = WIFSIGNALED(st) ? WTERMSIG(st) : -WEXITSTATUS(st);
  return n == (ssize_t)sizeof v && v[0] == MDJ_IOCTL_EXT_MUTE && v[1] == 1 && WIFSIGNALED(st) && WTERMSIG(st) == sig;
}

/* F30: a stack overflow. Each frame touches its 1 KiB block at both ends, so the recursion meets the guard below the
 * stack (it never steps over it); the block is used after the call, so the recursion cannot become a loop; ovf_stop is
 * never reached (the stack runs out first) */
static volatile int ovf_stop = -1;

static int ovf(int n) {
  volatile char b[1024];
  b[0] = (char)n;
  b[sizeof b - 1] = (char)n;
  if (n == ovf_stop)
    return 0;
  int r = ovf(n + 1);
  b[0] = (char)(b[0] + r);
  return b[0] + b[sizeof b - 1];
}

static void *ovf_thread(void *p) {
  (void)p;
  ovf(0);
  return 0;
}

/* a child installs the handler and overflows a stack: its main thread's, or that of a thread mdj_thread_start started.
 * 1 if the mute was sent and the child died of SIGSEGV */
static int crash_overflow(int on_thread, unsigned long *cmd, unsigned long *arg, int *how) {
  *cmd = *arg = 0;
  *how = 0;
  if (pipe(crash_pipe))
    return 0;
  fflush(stdout);
  pid_t pid = fork();
  if (pid < 0)
    return 0;
  if (pid == 0) {
    struct rlimit nocore = {0, 0};
    setrlimit(RLIMIT_CORE, &nocore);
    /* the main stack ends at 1 MiB */
    if (!on_thread) {
      struct rlimit st = {1u << 20, 1u << 20};
      setrlimit(RLIMIT_STACK, &st);
    }
    close(crash_pipe[0]);
    mdj_out_t o;
    memset(&o, 0, sizeof o);
    o.keyb_fd = -1;
    o.vfd_fd = -1;
    o.ioctl_fn = rec_ioctl;
    mdj_out_crash_mute_install(&o);
    if (on_thread) {
      pthread_t th;
      if (mdj_thread_start(&th, ovf_thread, 0) == 0)
        pthread_join(th, 0);
    } else
      ovf(0);
    _exit(0);
  }
  close(crash_pipe[1]);
  int st = 0;
  waitpid(pid, &st, 0);
  unsigned long v[2] = {0, 0};
  ssize_t n = read(crash_pipe[0], v, sizeof v);
  close(crash_pipe[0]);
  *cmd = v[0];
  *arg = v[1];
  *how = WIFSIGNALED(st) ? WTERMSIG(st) : -WEXITSTATUS(st);
  return n == (ssize_t)sizeof v && v[0] == MDJ_IOCTL_EXT_MUTE && v[1] == 1 && WIFSIGNALED(st) &&
         WTERMSIG(st) == SIGSEGV;
}

int main(void) {
  printf("[1] AUD-6: the main output blocks (paced by the DAC), the mirror never does\n");
  mdj_alsa_t A;
  int r = mdj_alsa_open(&A, "/dev/snd/pcmC1D0p", 44100, 256, 4);
  mt_pcm_t *pa = mt_get(A.fd);
  CHECK(r == 0 && pa && !(pa->sub_flags & O_NONBLOCK),
        "the main output: opened (O_NONBLOCK for the open only), its writes blocking");
  mdj_mirror_t M;
  r = mdj_mirror_open(&M, "/dev/snd/pcmC0D0p", 44100, 256, 4);
  mt_pcm_t *pm = mt_get(M.fd);
  int16_t fr[256 * 2];
  memset(fr, 0, sizeof fr);
  if (pm) {
    pm->full = 1;
  }
  mdj_mirror_write(&M, fr, 256);
  CHECK(
      r == 0 && pm && pm->nonblock_writes == 1 && pm->blocking_writes == 0 && M.dropped == 1,
      "the mirror's first write, its buffer full: non-blocking, the period dropped, the audio thread never waits (%d blocking write(s))",
      pm ? pm->blocking_writes : -1);
  if (pm) {
    pm->full = 0;
    pm->xrun_next = 1;
  }
  mdj_mirror_write(&M, fr, 256);
  if (pm) {
    pm->full = 1;
  }
  mdj_mirror_write(&M, fr, 256);
  CHECK(pm && M.xruns == 1 && pm->blocking_writes == 0 && M.dropped == 2,
        "after a mirror xrun and its PREPARE: still non-blocking");
  mdj_mirror_close(&M);
  mdj_alsa_close(&A);

  printf("[2] AUD-7: a crash mutes the outputs first, then dies of its signal\n");
  static const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
  static const char *const names[] = {"SIGSEGV (a store to a PROT_NONE page)", "SIGBUS", "SIGILL", "SIGFPE", "SIGABRT"};
  for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) {
    unsigned long cmd, arg;
    int how;
    int ok = crash_one(sigs[i], &cmd, &arg, &how);
    CHECK(ok, "%s: ioctl 0x%lx(%lu) sent, the child ended by signal %d (exit code if negative)", names[i], cmd, arg,
          how);
  }

  printf("[3] F30: a stack overflow mutes the outputs too (the handler on its own signal stack)\n");
  for (int t = 0; t < 2; t++) {
    unsigned long cmd, arg;
    int how;
    int ok = crash_overflow(t, &cmd, &arg, &how);
    CHECK(ok, "%s overflows: ioctl 0x%lx(%lu) sent, the child ended by signal %d (exit code if negative)",
          t ? "a thread started through mdj_thread_start (256 KiB)" : "the main thread's stack", cmd, arg, how);
  }

  printf("[4] G4: --pcm and --pcm2 never reach an MTD or memory device\n");
  {
    refused_ioctls = 0;
    mdj_alsa_t B;
    errno = 0;
    int r1 = mdj_alsa_open(&B, MTD_PATH, 44100, 256, 4), e1 = errno;
    mdj_mirror_t N;
    int r2 = mdj_mirror_open(&N, MTD_PATH, 44100, 256, 4);
    errno = 0;
    int r3 = mdj_alsa_open(&B, "/dev/null", 44100, 256, 4), e3 = errno;
    CHECK(
        r1 < 0 && e1 == EACCES && r2 < 0 && N.fd < 0 && r3 < 0 && e3 == EACCES && B.fd < 0 && refused_ioctls == 0,
        "a model MTD node (char 90:0) as --pcm and --pcm2, /dev/null as --pcm: refused (EACCES) before any ioctl (%d reached them)",
        refused_ioctls);
  }
  return verdict();
}
