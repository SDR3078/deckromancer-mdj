/* bigfont_test — the big font (MDJ_F_BIG, Spleen 16x32) has glyphs only for what the player draws in it
 * (gen/mkfonts.py's BIG_HAS, the image's room): the BPM ("%u.%02u"), the time ("%s%02u:%02u.%03u", "-" or "") and
 * "DIAGNOSTICS", plus '?'. Each of those characters draws ink, and a blanked one (here 'B') draws none, so this pins
 * the set both ways; verify.sh counts the uses of MDJ_F_BIG in src/ beside it: a new use with other characters would
 * draw blanks (add them to BIG_HAS).
 *   build: cc -Isrc tests/bigfont_test.c   -> "PASSED: 0 failure(s)" */
#include "common/mdj_fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

static int ink(const char *s) {
  mdj_fb_t f;
  memset(&f, 0, sizeof f);
  f.w = 480;
  f.h = 272;
  f.bpp = 16;
  f.stride = 960;
  f.pages = 1;
  f.len = 480 * 272 * 2;
  f.fd = -1;
  f.mem = calloc(f.len, 1);
  if (!f.mem)
    return -1;
  mdj_fb_print(&f, &MDJ_F_BIG, 0, 0, s, 0xFFFF, 0);
  int n = 0;
  for (size_t i = 0; i < f.len; i += 2)
    n += f.mem[i] || f.mem[i + 1];
  free(f.mem);
  return n;
}

int main(void) {
  const char *drawn = "0123456789.:-DIAGNOSTICS?";
  for (const char *p = drawn; *p; p++) {
    char s[2] = {*p, 0};
    if (ink(s) <= 0)
      CHECK(0, "'%c' draws nothing in MDJ_F_BIG", *p);
  }
  if (ink("B") != 0)
    CHECK(0, "'B' draws in MDJ_F_BIG: the font is not the trimmed one");
  CHECK(!fails, "MDJ_F_BIG draws each of \"%s\" and nothing for a character outside them", drawn);
  return verdict();
}
