/* mdj_aulog.h — the audio thread's log lines, handed to the main loop (release A59: FINDINGS Addendum 82 §3; test player 6c's
 * report, Addendum 80 §6).
 *
 * Why: the real-time audio thread (SCHED_FIFO 50) printed to stderr, and musl's stdio locks a FILE for each call once the
 * process has a second thread (zig 0.17's musl arms stderr's lock as the second thread starts; src/stdio/vfprintf.c FLOCK,
 * src/stdio/__lockfile.c a compare-and-swap, then FUTEX_WAIT): a lock that does not spin but has no priority inheritance. The
 * main loop and the other threads, all below the audio thread, print to stderr too, so one preempted inside a print held the
 * audio thread up for as long as it stayed off the one CPU: a lower-priority thread making it wait (SAFETY D5).
 *
 * How: the audio thread never calls stdio. It formats each line into a slot of this ring with vsnprintf — musl's works on a
 * FILE of its own on the stack whose lock is -1, so it takes no lock, allocates nothing and makes no system call
 * (src/stdio/vsnprintf.c) — and publishes the slot with a release store of its head. The main loop takes the lines once a pass
 * (an acquire load of the head; a release store of the tail frees each slot again) and writes them to stderr itself. One
 * producer, one consumer, no lock, no allocation: the indices are single-writer words, as the PCM ring's (mdj_audio.h), so the
 * ARMv5 build needs no atomic read-modify-write (src/atomics_mt.c's helpers make the acquire loads and release stores). A full
 * ring never makes the producer wait: the line is dropped and counted, and the main loop says how many with the next lines it
 * takes. A line longer than a slot is cut, its newline kept.
 *
 *   mdj_aulog_put(l, fmt, ...)   the producer (the audio thread): format a line into the next slot; 0, or -1 when the ring is full
 *   mdj_aulog_take(l, out)       the consumer (the main loop): write every published line to out, and the dropped count when it
 *                                moved; returns how many lines it wrote
 *   mdj_aulog_crash(l, fd)       a crash (release A59, the independent check's finding 7 on its first step: FINDINGS Addendum 82
 *                                §19): the published lines not taken yet, written to fd with write(2) alone, from the crash handler
 *                                after the mute (src/mdj_output.h's mdj_crash_mute, through mdj_crash_flush): before, they were lost
 * tests/aulog_test.c: the ring, and the player's audio thread (src/mdj_player.c's audio_thread) on a stand-in PCM, its lines
 * taken by the main loop's own function and no stdio call made on it. */
#ifndef MDJ_AULOG_H
#define MDJ_AULOG_H
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>

#define MDJ_AULOG_SLOTS 16u                /* a power of two: lines in flight (the audio thread makes a few a second at most) */
#define MDJ_AULOG_LEN 256u                 /* bytes a line, its NUL included (the longest it makes, the latency summary: ~150) */
typedef struct { uint32_t head, tail, dropped; char line[MDJ_AULOG_SLOTS][MDJ_AULOG_LEN]; uint32_t dropped_said; } mdj_aulog_t;

__attribute__((format(printf,2,0),unused)) static int mdj_aulog_vput(mdj_aulog_t*l,const char*fmt,va_list ap){
  uint32_t head=__atomic_load_n(&l->head,__ATOMIC_RELAXED), tail=__atomic_load_n(&l->tail,__ATOMIC_ACQUIRE);
  if(head-tail>=MDJ_AULOG_SLOTS){ __atomic_store_n(&l->dropped,__atomic_load_n(&l->dropped,__ATOMIC_RELAXED)+1,__ATOMIC_RELAXED); return -1; }
  char*s=l->line[head&(MDJ_AULOG_SLOTS-1)]; int n=vsnprintf(s,MDJ_AULOG_LEN,fmt,ap);
  if(n<0) s[0]=0; else if((unsigned)n>=MDJ_AULOG_LEN){ s[MDJ_AULOG_LEN-2]='\n'; s[MDJ_AULOG_LEN-1]=0; }   /* cut: the newline kept */
  __atomic_store_n(&l->head,head+1,__ATOMIC_RELEASE); return 0; }
__attribute__((format(printf,2,3),unused)) static int mdj_aulog_put(mdj_aulog_t*l,const char*fmt,...){
  va_list ap; va_start(ap,fmt); int r=mdj_aulog_vput(l,fmt,ap); va_end(ap); return r; }
__attribute__((unused)) static int mdj_aulog_take(mdj_aulog_t*l,FILE*out){
  uint32_t tail=__atomic_load_n(&l->tail,__ATOMIC_RELAXED), head=__atomic_load_n(&l->head,__ATOMIC_ACQUIRE); int n=0;
  for(;tail!=head;tail++,n++){ fputs(l->line[tail&(MDJ_AULOG_SLOTS-1)],out); __atomic_store_n(&l->tail,tail+1,__ATOMIC_RELEASE); }
  uint32_t d=__atomic_load_n(&l->dropped,__ATOMIC_RELAXED);
  if(d!=l->dropped_said){ fprintf(out,"audio: %u line(s) of the audio thread's log dropped (the main loop did not take them in time)\n",d-l->dropped_said); l->dropped_said=d; }
  return n; }
/* (the crash handler's: no stdio, no lock, no allocation, nothing moved, so on any thread at any point; a line the main loop was
 * writing as the crash came may come twice, one the audio thread was formatting, unpublished, not at all) */
__attribute__((unused)) static void mdj_aulog_crash(const mdj_aulog_t*l,int fd){
  uint32_t head=__atomic_load_n(&l->head,__ATOMIC_ACQUIRE), tail=__atomic_load_n(&l->tail,__ATOMIC_ACQUIRE);
  if(head-tail>MDJ_AULOG_SLOTS) return;                                /* not a state the ring makes (written over): nothing */
  for(;tail!=head;tail++){ const char*s=l->line[tail&(MDJ_AULOG_SLOTS-1)]; size_t n=0; while(n<MDJ_AULOG_LEN&&s[n]) n++;
    while(n){ ssize_t w=write(fd,s,n); if(w<=0) return; s+=w; n-=(size_t)w; } } }
#endif
