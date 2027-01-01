/* check.h — how a test of this folder says what it has found: a line for each check, and the verdict as its last line.
 *
 *   CHECK(n == 3, "three beats have come (%d)", n);
 *
 *     "  ok   three beats have come (3)"      it holds
 *     "  FAIL three beats have come (2)"      it does not, and the line below says where it stands:
 *     "       at tests/a_test.c:41"
 *
 *   return verdict();                         the end of main:
 *
 *     "PASSED: 0 failure(s)"                  and exit code 0
 *     "FAILED: 2 failure(s)"                  and exit code 1
 *
 * verify.sh counts the lines that begin with "  ok ", and asks for the last line word for word. What begins with
 * "  FAIL " is what tools/gate_why.py and tests/sync_faults.py show of a failure. The place has a line of its own,
 * further in: so they take it for more about that failure, and never for a check. Of a CHECK that takes several lines
 * gcc names the first, clang the last.
 *
 * A test whose last line is another where all is well prints that itself, with the reason beside it. */
#ifndef CHECK_H
#define CHECK_H
#include <stdarg.h>
#include <stdio.h>

static int fails, oks;  /* the checks that do not hold, and those that do */
static int check_holds; /* did the last one hold? A test can show more below one that did not */

/* the condition is looked at before the text is put together: that can show what the condition has done. The answer is
 * this check's own: another one, of a thread or of a function that the text asks, does not change it */
#define CHECK(condition, ...)                                    \
  do {                                                           \
    const int this_one_holds = !!(condition);                    \
    check_says(this_one_holds, __FILE__, __LINE__, __VA_ARGS__); \
    check_holds = this_one_holds;                                \
  } while (0)

__attribute__((format(printf, 4, 5))) static inline void check_says(int holds, const char *file, int line,
                                                                    const char *text, ...) {
  va_list values;
  va_start(values, text);
  printf(holds ? "  ok   " : "  FAIL ");
  vprintf(text, values);
  printf("\n");
  va_end(values);
  if (holds)
    oks++;
  else {
    printf("       at %s:%d\n", file, line);
    fails++;
  }
}

static inline int verdict(void) {
  printf("%s: %d failure(s)\n", fails ? "FAILED" : "PASSED", fails);
  return fails ? 1 : 0;
}
#endif
