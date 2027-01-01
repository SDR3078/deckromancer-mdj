/* settings_test.c — the settings' file on a stick, as release A64 has written it: read, and written again byte for
 * byte.
 *
 * A stick carries its file from one release to the next. So the names in it and their order have to stay as they are,
 * and what a setting is where the file does not say it, and what becomes of a number that it cannot have.
 * testdata/settings/ has what A64's own reader and writer made:
 *   usual.txt     the file of a stick that had none
 *   every.txt     one in which each setting is something else than there
 *   limits.txt    a table: a row for each setting, and in it what became of each number of the first row
 * (and mysettings.txt, which is the check mysettings.sim's: the file once rekordbox's My Settings were taken.)
 * What is unclear about cue_write, files that are no text, and the order in which the file is written: cues_test.c.
 *
 * settings_test DIR     run in player/; DIR is an empty folder for what it writes */
#define _GNU_SOURCE 1
#include "dj/mdj_settings.h"
#include "check.h"

#define A64     "tests/testdata/settings/"
#define FIELDS  ((int)(offsetof(mdj_settings_t, path) / sizeof(int))) /* all the numbers stand before the path */
#define COLUMNS 32

/* the same bytes in both files? */
static int same(const char *a, const char *b) {
  FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
  int c = 0, d = 0;
  while (f && g && c == d && c != EOF) {
    c = getc(f);
    d = getc(g);
  }
  if (f)
    fclose(f);
  if (g)
    fclose(g);
  return f && g && c == d;
}

/* a file read into *s, over what a new player has: how many settings it says */
static int from(mdj_settings_t *s, const char *path) {
  mdj_settings_defaults(s);
  return mdj_settings_load(s, path);
}

/* *s saved in `dir`: is that byte for byte this file of A64's? */
static int saved_as(mdj_settings_t *s, const char *dir, const char *name) {
  char theirs[200];
  snprintf(theirs, sizeof theirs, A64 "%s", name);
  snprintf(s->path, sizeof s->path, "%.200s/%s", dir, name);
  return mdj_settings_save(s) == 0 && same(s->path, theirs);
}

/* what the player would write for this setting: the number behind its name */
static int written(const mdj_settings_t *s, const char *name) {
  char text[2000] = "", line[40];
  FILE *f = fmemopen(text, sizeof text, "w");
  mdj_kv_write(MDJ_SETTINGS, MDJ_SETTINGS_N, s, f);
  fclose(f);
  snprintf(line, sizeof line, "\n%s=", name);
  const char *at = strstr(text, line);
  return at                                          ? atoi(at + strlen(line))
         : strncmp(text, line + 1, strlen(line) - 1) ? -999999
                                                     : atoi(text + strlen(line) - 1);
}

/* one row of limits.txt: its name and its numbers, or 0 at the table's end */
static int row(FILE *f, char *name, int *numbers) {
  char line[400];
  int n = 0, used;
  if (!fgets(line, sizeof line, f) || sscanf(line, "%39s%n", name, &used) != 1)
    return 0;
  for (const char *p = line + used; n < COLUMNS && sscanf(p, "%d%n", &numbers[n], &used) == 1; p += used)
    n++;
  return n;
}

/* every number of the table's first row said by a file for every setting. How many did not become what A64 made of
 * them; *rows: how many settings the table has */
static int limits(const char *dir, int *rows) {
  FILE *table = fopen(A64 "limits.txt", "r");
  char name[40], path[300];
  int says[COLUMNS], was[COLUMNS], bad = 0;
  const int n = table ? row(table, name, says) : 0;
  mdj_settings_t s;
  snprintf(path, sizeof path, "%.200s/one.txt", dir);
  for (*rows = 0; n && row(table, name, was) == n; (*rows)++)
    for (int i = 0; i < n; i++) {
      FILE *f = fopen(path, "w");
      /* (rb_taken counts only in a file that has a setting as well) */
      fprintf(f, "zoom=1\n%s=%d\n", name, says[i]);
      fclose(f);
      from(&s, path);
      if (written(&s, name) != was[i]) {
        printf("       %s=%d became %d; on A64 it became %d\n", name, says[i], written(&s, name), was[i]);
        bad++;
      }
    }
  if (table)
    fclose(table);
  return bad;
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: settings_test DIR\n");
    return 2;
  }
  mdj_settings_t s, usual;
  printf("[1] A64's files, read and written\n");
  mdj_settings_defaults(&usual);
  s = usual;
  CHECK(saved_as(&s, argv[1], "usual.txt"), "a stick that had no file gets the same one as from A64");
  int n = from(&s, A64 "usual.txt");
  CHECK(n == 40 && !memcmp(&s, &usual, (size_t)FIELDS * sizeof(int)),
        "... and that says what is so without it (%d settings)", n);
  n = from(&s, A64 "every.txt");
  int other = 0;
  for (int i = 0; i < FIELDS; i++)
    other += ((int *)&s)[i] != ((int *)&usual)[i];
  CHECK(n == 40 && other == MDJ_SETTINGS_N,
        "a file with every setting changed: %d settings, %d of the %d numbers are others", n, other, FIELDS);
  CHECK(saved_as(&s, argv[1], "every.txt"), "... and it is written as it was");
  int rows, bad = limits(argv[1], &rows);
  CHECK(rows == MDJ_SETTINGS_N && !bad,
        "a number that a setting can have is taken, any other becomes what it became on A64 (%d settings, %d others)",
        rows, bad);

  printf("[2] a setting from the command line\n");
  mdj_settings_put(&s, "audio_period", 1);
  mdj_settings_put(&s, "audio_periods", 1);
  int least = s.audio_period == 64 && s.audio_periods == 2;
  mdj_settings_put(&s, "audio_period", 65536);
  mdj_settings_put(&s, "audio_periods", 17);
  int most = s.audio_period == 2048 && s.audio_periods == 16;
  mdj_settings_put(&s, "audio_period", 300);
  CHECK(least && most && s.audio_period == 300,
        "it has the file's limits: a period of 64 to 2048 frames, 2 to 16 of them");

  printf("[3] the table\n");
  int twice = 0, rows_for[256] = {0}, without = 0;
  for (int i = 0; i < MDJ_SETTINGS_N; i++) {
    rows_for[MDJ_SETTINGS[i].at]++;
    for (int j = 0; j < i; j++)
      twice += !strcmp(MDJ_SETTINGS[i].name, MDJ_SETTINGS[j].name);
  }
  for (int i = 0; i < FIELDS; i++) {
    twice += rows_for[i] > 1;
    without += !rows_for[i];
  }
  CHECK(!twice && !without, "each of the %d numbers has its row, and none has two", FIELDS);
  return verdict();
}
