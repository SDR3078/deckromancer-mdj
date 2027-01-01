/* mdj_marks.h — who holds the deck lock and what the audio thread may do, written at the functions for the compiler to
 * hold.
 *
 * In every build these words are nothing: the code is the same, byte for byte. Only the gate's checks clang.deck_lock
 * and clang.audio_thread (tests/clang_check.py) set MDJ_MARKS, and clang then judges every path through the source, run
 * by a test or not. A mark stands on a line of its own above its function:
 *
 *   MDJ_NEEDS_DECK_LOCK    it is called with the deck lock held (dk.mx of the player's state)
 *   MDJ_TAKES_DECK_LOCK    it takes the deck lock itself, so it is never called with it held
 *   MDJ_REAL_TIME          it runs on the audio thread: it and all it calls allocate nothing, print nothing and ask the
 *                          system only for what tests/marks_calls.h lists (SAFETY D5)
 *   MDJ_REAL_TIME_NO_LOCK  the same, and it takes no lock
 *
 * and MDJ_UNDER_DECK_LOCK behind the deck's pointer: only with the deck lock held is the pointer read, written or
 * handed on, and what it points to touched. One question is free of it, whether there is a deck, and only for the main
 * loop (app_has_deck).
 *
 * A new function that touches the deck without a mark fails the check. Give it the mark that is true; do not take the
 * check off: the functions whose bodies are not judged stand on a list in tests/clang_check.py. What the marks do not
 * see: a copy of the pointer made under the lock and used after it was let go, a call through a pointer, and the 1 ms
 * reader, which tries the lock itself (mdj_reader.h). FINDINGS Addendum 101. */
#ifndef MDJ_MARKS_H
#define MDJ_MARKS_H
#ifdef MDJ_MARKS

/* the deck lock's name for the compiler: never defined, never used by code */
struct __attribute__((capability("mutex"))) mdj_deck_lock_s {
  int unused;
};
extern struct mdj_deck_lock_s mdj_deck_lock;

#define MDJ_NEEDS_DECK_LOCK __attribute__((requires_capability(mdj_deck_lock)))
#define MDJ_TAKES_DECK_LOCK __attribute__((locks_excluded(mdj_deck_lock)))
#define MDJ_UNDER_DECK_LOCK __attribute__((guarded_by(mdj_deck_lock), pt_guarded_by(mdj_deck_lock)))

/* the three functions that take, try and let go the lock (mdj_player.c), whose own bodies are not judged */
#define MDJ_LOCKS_DECK     __attribute__((acquire_capability(mdj_deck_lock), no_thread_safety_analysis))
#define MDJ_TRIES_DECK     __attribute__((try_acquire_capability(0, mdj_deck_lock), no_thread_safety_analysis))
#define MDJ_UNLOCKS_DECK   __attribute__((release_capability(mdj_deck_lock), no_thread_safety_analysis))
/* the simulator, which has one thread; and app_has_deck, the main loop's question */
#define MDJ_ONE_THREAD     __attribute__((no_thread_safety_analysis))
#define MDJ_MAIN_LOOP_ASKS __attribute__((no_thread_safety_analysis))

#define MDJ_REAL_TIME         __attribute__((nonallocating))
#define MDJ_REAL_TIME_NO_LOCK __attribute__((nonblocking))

#else
#define MDJ_NEEDS_DECK_LOCK
#define MDJ_TAKES_DECK_LOCK
#define MDJ_UNDER_DECK_LOCK
#define MDJ_LOCKS_DECK
#define MDJ_TRIES_DECK
#define MDJ_UNLOCKS_DECK
#define MDJ_ONE_THREAD
#define MDJ_MAIN_LOOP_ASKS
#define MDJ_REAL_TIME
#define MDJ_REAL_TIME_NO_LOCK
#endif
#endif
