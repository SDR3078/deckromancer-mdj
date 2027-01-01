/* ended — a test that ends the way it is told to: what verify.sh's run64 is itself tested on (release A64; FINDINGS
 * Addendum 102 §12). Checks that looked at a test's last line alone let a race and a leak pass: a sanitizer speaks
 * through the exit code, and into the log that the test made of its stderr.
 *
 *   good    two checks, PASSED, 0
 *   leak    the same, and a block is lost (LeakSanitizer reports it after the last line)
 *   race    the same, and two threads write one word (ThreadSanitizer reports it into own.log)
 *   exit    the same, and it ends with 3
 *   short   one check instead of two
 *   fail    a check fails
 *
 * usage: ended FOLDER good|leak|race|exit|short|fail */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int word;

static void *writer(void *arg) {
  (void)arg;
  word++;
  return 0;
}

static int race(const char *folder) {
  char log[700];
  pthread_t t;
  snprintf(log, sizeof log, "%s/own.log", folder);
  if (!freopen(log, "w", stderr) || pthread_create(&t, 0, writer, 0))
    return 1;
  word++;
  return pthread_join(t, 0);
}

static void leak(void) {
  void *volatile block = malloc(77);
  block = 0;
  (void)block;
}

int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  const char *how = argv[2];
  if (!strcmp(how, "race") && race(argv[1]))
    return 2;
  if (!strcmp(how, "leak"))
    leak();
  puts("  ok   one");
  if (strcmp(how, "short"))
    puts("  ok   two");
  if (!strcmp(how, "fail")) {
    puts("  FAIL three\nFAILED: 1 failure(s)");
    return 1;
  }
  puts("PASSED: 0 failure(s)");
  return strcmp(how, "exit") ? 0 : 3;
}
