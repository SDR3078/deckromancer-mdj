/* mdj_thread.h — how the player starts a thread, how one is told to stop, and the pair by which threads share a word.
 *
 * Every thread starts through mdj_thread_start(&th, fn, arg): pthread_create with a stack of MDJ_THREAD_STACK, and the
 * same results. No other file may call pthread_create (the check source.thread_starts).
 *
 * The stack: zig's linker writes 16 MiB into PT_GNU_STACK, and musl makes that the stack of every thread that asks for
 * none (8 MiB at most). The player locks its memory with mlockall. That puts a stack into RAM as a whole where its
 * thread runs already, and page by page, as it is used, where it starts later (the unit's 2.6.31). Measured with
 * painted stacks on the unit's build under qemu-arm (tests/stack_paint.h): the sim's main thread went 57 KB deep, for
 * it runs a track's load, the decoder and the deck's render, which are three threads' work on the unit. The LINK
 * service went 34 KB deep and the LINK job 26 KB. The gate measures every build and fails when one reaches half of what
 * it has. FINDINGS Addendum 54
 *
 * The signal stack: a thread that has run out of stack takes a SIGSEGV that the kernel cannot deliver on that stack.
 * The process would die without the crash handler, which mutes the outputs (mdj_lights.h, AUD-7). So each thread has a
 * second stack of MDJ_ALTSTACK for signals. It is mapped before fn runs, never in the thread's loop (SAFETY D5), and
 * unmapped when fn returns. The handler is installed with SA_ONSTACK, and the main thread gets its signal stack there.
 * One that is in place already (a sanitizer's) is kept. Where none can be mapped, an overflow on that thread ends
 * without the mute. Its 16 KiB hold the kernel's frame and the handler's few calls many times over: musl's ARM
 * MINSIGSTKSZ is 2 KiB.
 *
 * The player has eight threads beside the main loop's: what each does, and by which weight, says the head of
 * mdj_player.c.
 *
 * How each is told to stop: it has one stop word, which its owner writes with MDJ_STORE and it reads with MDJ_LOAD.
 * What it waits in ends soon by itself.
 *   the audio thread   run (0: stop; the main loop's too)  each period, a plain load (SAFETY D5: no system call, lock
 *                                                          or allocation); its ALSA write returns every period
 *   the decoder        dec_run (0: stop)                   each step, and between the reads of a FLAC's search
 *                                                          (mdj_src.h, stopped); it sleeps 2 ms when it has nothing to
 *                                                          do; joined
 *   the 1 ms reader    rd.stop (1: stop)                   each period, under the deck lock; it sleeps 1 or 4 ms; not
 *                                                          joined (FINDINGS Addendum 78 §1)
 *   the beat thread    run (0: stop; mdj_plnet.h)          at each wait; a byte on its wake pipe ends that; joined
 *   the LINK service   srv_run (0: stop; mdj_link.h)       at each poll, 200 ms at most; joined
 *   the LINK job       its cancel (mdj_job.h)              between its reads, each with a deadline; waited for at most
 *                                                          3 s at the exit
 *   the loader         its cancel (mdj_job.h)              between its steps, in an MP3's frame-index scan
 *                                                          (mdj_mp3_stop_hook) and in a FLAC's searches (stopped);
 *                                                          joined
 *   the save           its cancel (mdj_job.h)              while it waits for the stick to be read-only again; for the
 *                                                          rest it ends by itself, soon where the stick is out; waited
 *                                                          for at most 30 s at the exit (app_save_end)
 * A run word also says that the thread is there: a join asks for it, and the main loop's own loop. */
#ifndef MDJ_THREAD_H
#define MDJ_THREAD_H
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>

/* The one way a word is shared between threads: a relaxed load and a relaxed store of an aligned word. The ARM926 does
 * each in one instruction and never tears the word, so a signal handler can use them too. There is no
 * read-modify-write: that CPU has none that is atomic, so a word has one writer, and a count is a load and a store
 * (MDJ_LINK_ADD, MDJ_PLNET_INC). They order nothing: where that matters, in the rings and the seqlocks, acquire and
 * release are written out. DECISIONS Q290 */
#define MDJ_LOAD(x)     __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define MDJ_STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)

#define MDJ_THREAD_STACK (256 * 1024)
#define MDJ_ALTSTACK     (16 * 1024)
/* (tests/stack_paint.h puts its own here, to give each thread a painted stack; the player never does) */
#ifndef MDJ_THREAD_CREATE
#define MDJ_THREAD_CREATE(t, attr, fn, arg, name) pthread_create(t, attr, fn, arg)
#endif

/* the calling thread's alternate signal stack: the mapping (for mdj_altstack_off), or 0 when one was in place already
 * or none could be set */
__attribute__((noinline, unused)) static void *mdj_altstack_on(void) {
  stack_t ss;
  if (sigaltstack(0, &ss) == 0 && !(ss.ss_flags & SS_DISABLE))
    return 0;
  void *m = mmap(0, MDJ_ALTSTACK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED)
    return 0;
  memset(&ss, 0, sizeof ss);
  ss.ss_sp = m;
  ss.ss_size = MDJ_ALTSTACK;
  ss.ss_flags = 0;
  if (sigaltstack(&ss, 0) != 0) {
    munmap(m, MDJ_ALTSTACK);
    return 0;
  }
  return m;
}

static inline void mdj_altstack_off(void *m) {
  if (!m)
    return;
  stack_t ss;
  memset(&ss, 0, sizeof ss);
  ss.ss_flags = SS_DISABLE;
  if (sigaltstack(&ss, 0) == 0)
    munmap(m, MDJ_ALTSTACK);
}

typedef struct {
  void *(*fn)(void *);
  void *arg;
} mdj_thread_boot_t;

static inline void *mdj_thread_boot_(void *p) {
  mdj_thread_boot_t b = *(mdj_thread_boot_t *)p;
  free(p);
  void *alt = mdj_altstack_on();
  void *r = b.fn(b.arg);
  mdj_altstack_off(alt);
  return r;
}

__attribute__((noinline, unused)) static int mdj_thread_start_(pthread_t *t, void *(*fn)(void *), void *arg,
                                                               const char *name) {
  (void)name;
  mdj_thread_boot_t *b = (mdj_thread_boot_t *)malloc(sizeof *b);
  if (!b)
    return ENOMEM;
  b->fn = fn;
  b->arg = arg;
  pthread_attr_t a;
  int r = pthread_attr_init(&a);
  if (r) {
    free(b);
    return r;
  }
  r = pthread_attr_setstacksize(&a, MDJ_THREAD_STACK);
  if (!r)
    r = MDJ_THREAD_CREATE(t, &a, mdj_thread_boot_, b, name);
  pthread_attr_destroy(&a);
  /* not started: the boot record is still ours */
  if (r)
    free(b);
  return r;
}

#define mdj_thread_start(t, fn, arg) mdj_thread_start_((t), (fn), (arg), #fn)
#endif
