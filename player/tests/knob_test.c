/* knob_test — the START and STOP TIME knobs on the CDJ-2000NXS2's scale (test player 6c; src/mdj_knob.h; DECISIONS W46, Q180, and Q181 since its
 * follow-up: two knobs, like the CDJ; FINDINGS Addendum 80 §5, §10 here; the CDJ's knob times measured on its own firmware, the main tree's
 * Addendum 70: work/cdj_backspin/REPORT.md's "Knob time T(v)" and cdjbackspin.py's step table, written again here, not taken from the header).
 *   [1] T(v): the CDJ's steps — T = 3 ms x 2^20 / step at each byte of its table (0-10 instant, 12-24 10 ms, 64 60 ms, 128 330 ms, 192 1,411 ms,
 *       255 5,548 ms ...), within 0.06 ms; linear in between (25 12.5 ms, 100 175.0 ms), 11 instant; never falling as v grows
 *   [2] the scale: v = 255 (k - kmin) / (kmax - kmin), rounded, held to 0-255 (the default 0-254 since test player 6d, FINDINGS Addendum 81 §5:
 *       the ends both knobs read on the unit, 2026-11-29; 20-230; a knob turned round, 230-20)
 *   [3] the two knobs (Q181): by default START reads knob[0] (record byte 37, the stock app's start) and STOP knob[1] (byte 38, its stop), each
 *       0-254, each instant fully left and 5,548 ms fully right at the unit's 254 (6c's 0-255 gave 5,464 ms there); a calibration that names
 *       one knob leaves the other at its default
 *   [4] the units with the knobs: 0x01, 0x05, 0x09, 0x0d (the MDJ-1000 and MDJ-900 types), not 0x11, 0x15 (MDJ-600, MDJ-500) or 0
 *   [5] the calibration file's content: a line for each knob it sets, "start <byte 0-2> <kmin> <kmax>" and "stop <byte 0-2> <kmin> <kmax>",
 *       one space between, line ends, trailing spaces and empty lines allowed; anything else refused (6c's one-knob line, a knob named twice,
 *       another word or case, a byte 3, 256, kmin = kmax, two spaces, a leading space, two numbers, more after it, commas, a fourth digit, a
 *       sign, a letter, a line that is not a knob's, nothing)
 *   [6] the file: absent -1 (the defaults again); valid 1; too long (64 bytes), a symbolic link to a good one, a folder, a FIFO (its open not
 *       blocking; one with a writer holding a good calibration left unread): 0, ignored
 * usage: knob_test DIR   (a scratch folder for [6]'s files). A run that does not end in 60 s fails, saying so. */
#define _GNU_SOURCE
#include "mdj_knob.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <sys/types.h>
static int fails = 0;
#define CHECK(cond, msg, ...) do { if (cond) printf("  ok   " msg "\n", ##__VA_ARGS__); else { printf("  FAIL " msg "\n", ##__VA_ARGS__); fails++; } } while (0)
static void on_alarm(int s) { (void)s; static const char m[] = "  FAIL the run did not end in 60 s (a FIFO's open blocking?)\nFAILED: timed out\n"; if (write(1, m, sizeof m - 1) < 0) {} _exit(1); }
/* the CDJ's steps per 3 ms pass, Q20 of nominal speed, by panel byte (cdjbackspin.py's STEP_Q20, read off the firmware's speed commands) */
static const int SV[37] = { 0, 10, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120, 128, 136, 144, 152, 160, 168, 176, 184, 192,
                            200, 208, 216, 224, 232, 240, 248, 252, 255 };
static const int SS[37] = { 0x100000, 0x100000, 0x4cccb, 0x4cccb, 0x4cccb, 0x4cccb, 0x26664, 0x26664, 0x19998, 0x13332, 0xf5c1, 0xcccc, 0x8886, 0x6fb4,
                            0x5e83, 0x51ea, 0x3d6e, 0x3333, 0x2be0, 0x253b, 0x1d40, 0x1818, 0x14d3, 0x11cd, 0xe1f, 0xbd0, 0xa26, 0x8b5, 0x6f9, 0x5d0,
                            0x501, 0x44d, 0x378, 0x2e5, 0x27c, 0x252, 0x237 };
static double t_ms(int i) { return SS[i] >= 0x100000 ? 0.0 : 3.0 * 1048576.0 / SS[i]; }

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: knob_test DIR\n"); return 2; }
  setvbuf(stdout, 0, _IOLBF, 0); signal(SIGALRM, on_alarm); alarm(60);
  printf("[1] T(v), the CDJ's knob times\n");
  { int ok = 1; double worst = 0; for (int i = 0; i < 37; i++) { double got = mdj_knob_t_us(SV[i]) / 1000.0, d = fabs(got - t_ms(i)); if (d > worst) worst = d; if (d > 0.06) { ok = 0; printf("  (%d: %.3f ms, the CDJ's %.3f)\n", SV[i], got, t_ms(i)); } }
    CHECK(ok, "at each byte of the CDJ's table, its time within 0.06 ms (worst %.3f): 64 -> %.1f ms, 128 -> %.1f, 192 -> %.1f, 255 -> %.1f", worst,
          mdj_knob_t_us(64) / 1000.0, mdj_knob_t_us(128) / 1000.0, mdj_knob_t_us(192) / 1000.0, mdj_knob_t_us(255) / 1000.0);
    int mono = 1; uint32_t last = 0; for (int v = 0; v <= 255; v++) { uint32_t t = mdj_knob_t_us(v); if (t < last) mono = 0; last = t; }
    CHECK(mdj_knob_t_us(0) == 0 && mdj_knob_t_us(10) == 0 && mdj_knob_t_us(11) == 0 && fabs(mdj_knob_t_us(25) / 1000.0 - 12.5) < 0.06 && fabs(mdj_knob_t_us(100) / 1000.0 - 175.0) < 0.06 && mono,
          "linear in between: 25 -> %.2f ms (12.5), 100 -> %.2f (175.0); 0 up to 11; never falling as v grows", mdj_knob_t_us(25) / 1000.0, mdj_knob_t_us(100) / 1000.0); }
  printf("[2] the scale\n");
  { mdj_knob_cal_t d2[2], c; mdj_knob_cal_default(d2); c = d2[0]; int id = 1;
    for (int k = 0; k < 256; k++) { int w = (int)floor(255.0 * k / 254.0 + 0.5); if (w > 255) w = 255; if (mdj_knob_v(&d2[0], k) != w || mdj_knob_v(&d2[1], k) != w) id = 0; }
    CHECK(d2[0].kmin == 0 && d2[0].kmax == 254 && d2[1].kmin == 0 && d2[1].kmax == 254 && id && mdj_knob_v(&d2[0], 127) == 128 && mdj_knob_v(&d2[1], 254) == 255 && mdj_knob_v(&d2[0], 255) == 255,
          "the defaults: each knob 0-254, the ends the unit reads (2026-11-29): v = 255 k / 254 rounded at every k (127 -> 128, 254 -> 255; a 255 held at 255)");
    c.kmin = 20; c.kmax = 230; int ok = 1; for (int k = 0; k < 256; k++) { int w = (int)floor(255.0 * (k - 20) / 210.0 + 0.5); if (w < 0) w = 0; if (w > 255) w = 255; if (mdj_knob_v(&c, k) != w) ok = 0; }
    c.kmin = 230; c.kmax = 20; int rev = mdj_knob_v(&c, 230) == 0 && mdj_knob_v(&c, 20) == 255 && mdj_knob_v(&c, 125) == 128 && mdj_knob_v(&c, 240) == 0 && mdj_knob_v(&c, 5) == 255;
    CHECK(ok && rev, "20-230: v = 255 (k - 20) / 210 rounded and held to 0-255 at every k; 230-20 turns it round (230 -> 0, 125 -> 128, 20 -> 255)"); }
  printf("[3] the two knobs (Q181)\n");
  { mdj_knob_cal_t c[2]; mdj_knob_cal_default(c); int ends = 1; for (int k = 0; k < 2; k++) if (mdj_knob_t_us(mdj_knob_v(&c[k], 0)) != 0 || mdj_knob_t_us(mdj_knob_v(&c[k], 254)) != 5548000) ends = 0;
    CHECK(c[0].byte == 0 && c[1].byte == 1 && ends, "by default START reads knob[0] (record byte 37, the stock app's start) and STOP knob[1] (byte 38, its stop); each fully left (0) instant, fully right (254, the unit's end) 5,548 ms, no calibration file needed");
    mdj_knob_cal_t a[2] = {{9, 9, 9}, {9, 9, 9}}, b[2] = {{9, 9, 9}, {9, 9, 9}};
    int ra = mdj_knob_parse("stop 2 10 240\n", 14, a), rb = mdj_knob_parse("start 1 0 99", 12, b);
    CHECK(ra == 1 && a[0].byte == 0 && a[0].kmin == 0 && a[0].kmax == 254 && a[1].byte == 2 && a[1].kmin == 10 && a[1].kmax == 240 && rb == 1 && b[0].byte == 1 && b[0].kmax == 99 && b[1].byte == 1 && b[1].kmin == 0 && b[1].kmax == 254,
          "a calibration that names one knob leaves the other at its default: \"stop 2 10 240\" (START knob[0], 0-254), \"start 1 0 99\" (STOP knob[1], 0-254)"); }
  printf("[4] the units with the knobs\n");
  { CHECK(mdj_knob_unit(0x01) && mdj_knob_unit(0x05) && mdj_knob_unit(0x09) && mdj_knob_unit(0x0d) && !mdj_knob_unit(0x11) && !mdj_knob_unit(0x15) && !mdj_knob_unit(0) && !mdj_knob_unit(0x03),
          "0x01, 0x05, 0x09, 0x0d (MDJ-1000, MDJ-900): the knob; 0x11, 0x15 (MDJ-600, MDJ-500), 0 and 0x03: the settings' times"); }
  printf("[5] the calibration file's content\n");
  { static const struct { const char *s; int b0, lo0, hi0, b1, lo1, hi1; } V[] = { {"start 0 0 255", 0, 0, 255, 1, 0, 254}, {"stop 1 20 230\n", 0, 0, 254, 1, 20, 230},
      {"start 2 230 20\r\nstop 0 5 250\n", 2, 230, 20, 0, 5, 250}, {"stop 1 5 250  \t\n\nstart 1 007 99\n\n", 1, 7, 99, 1, 5, 250}, {"\nstart 0 1 254\r\n", 0, 1, 254, 1, 0, 254} };
    static const char *X[] = { "0 0 255", "1 20 230\n", "start 3 0 255", "stop 1 0 256", "start 1 255 255", "start  1 0 255", " start 1 0 255", "start 1 0", "start 1 0 255 x", "", "\n\n  \n",
      "start,1,0,255", "start 1 0255 9", "start 1 0 255\nstart 2 0 255", "stop 1 0 255\nstop 1 0 255\n", "stop 1 0 255\nfoo", "begin 1 0 255", "Start 1 0 255", "starts 1 0 255",
      "start -1 0 255", "start 1 0 25a", "start 1 0 255\rstop 1 0 255", "stop 1 0 255\n1 0 255", "start\t1 0 255" };
    int ok = 1; for (unsigned i = 0; i < sizeof V / sizeof *V; i++) { mdj_knob_cal_t c[2] = {{9, 9, 9}, {9, 9, 9}};
      if (mdj_knob_parse(V[i].s, strlen(V[i].s), c) != 1 || c[0].byte != V[i].b0 || c[0].kmin != V[i].lo0 || c[0].kmax != V[i].hi0 || c[1].byte != V[i].b1 || c[1].kmin != V[i].lo1 || c[1].kmax != V[i].hi1) { ok = 0; printf("  (\"%s\" not as wanted)\n", V[i].s); } }
    CHECK(ok, "\"start 0 0 255\", \"stop 1 20 230\\n\", \"start 2 230 20\\r\\nstop 0 5 250\\n\", \"stop 1 5 250  \\t\\n\\nstart 1 007 99\\n\\n\", \"\\nstart 0 1 254\\r\\n\": taken, each knob as named, the other at its default");
    ok = 1; for (unsigned i = 0; i < sizeof X / sizeof *X; i++) { mdj_knob_cal_t c[2] = {{9, 9, 9}, {9, 9, 9}}; if (mdj_knob_parse(X[i], strlen(X[i]), c) || c[0].byte != 9 || c[0].kmin != 9 || c[0].kmax != 9 || c[1].byte != 9 || c[1].kmax != 9) { ok = 0; printf("  (\"%s\" taken)\n", X[i]); } }
    CHECK(ok, "refused, both calibrations untouched (%u contents): 6c's one-knob line, a knob named twice, another word or case, a byte 3, 256, kmin = kmax, two spaces, a leading space, two numbers, more after it, only empty lines, commas, a fourth digit, a line that is not a knob's, a carriage return inside, a sign, a letter, a tab between, nothing", (unsigned)(sizeof X / sizeof *X)); }
  printf("[6] the file\n");
  { char p[512], q[512]; mdj_knob_cal_t c[2]; int r1, r2, r3, r3b, r4 = -9, r5 = -9, r6 = -9, r7 = -9; char left[32] = {0}; ssize_t nleft = -1;
    snprintf(p, sizeof p, "%s/knobcal", argv[1]); unlink(p); mdj_knob_cal_default(c); r1 = mdj_knob_file(p, c);
    FILE *f = fopen(p, "w"); if (f) { fputs("start 1 20 230\nstop 2 5 250\n", f); fclose(f); } r2 = mdj_knob_file(p, c); int got = c[0].byte == 1 && c[0].kmin == 20 && c[0].kmax == 230 && c[1].byte == 2 && c[1].kmin == 5 && c[1].kmax == 250;
    char big[80]; snprintf(big, sizeof big, "start 1 20 230%*s\nstop 2 5 250%*s\n", 24, "", 12, "");   /* (64 bytes: more than a calibration holds) */
    f = fopen(p, "w"); if (f) { fputs(big, f); fclose(f); } mdj_knob_cal_default(c); r3 = mdj_knob_file(p, c); size_t n64 = strlen(big);
    int un = c[0].byte == 0 && c[1].byte == 1;
    snprintf(big, sizeof big, "start 1 20 230%*s\nstop 2 5 250%*s\n", 24, "", 11, "");                   /* (63 bytes: taken) */
    f = fopen(p, "w"); if (f) { fputs(big, f); fclose(f); } r3b = mdj_knob_file(p, c); size_t n63 = strlen(big);
    CHECK(r1 == -1 && r2 == 1 && got && r3 == 0 && un && r3b == 1 && n64 == 64 && n63 == 63, "absent: -1 (the defaults again); \"start 1 20 230\\nstop 2 5 250\\n\": taken; %u bytes: refused, the calibrations untouched; %u bytes: taken", (unsigned)n64, (unsigned)n63);
    mdj_knob_cal_default(c); f = fopen(p, "w"); if (f) { fputs("stop 2 0 255\n", f); fclose(f); }
    snprintf(q, sizeof q, "%s/knobcal_link", argv[1]); unlink(q); if (symlink(p, q) == 0) r4 = mdj_knob_file(q, c);
    snprintf(q, sizeof q, "%s/knobcal_dir", argv[1]); rmdir(q); if (mkdir(q, 0755) == 0) r5 = mdj_knob_file(q, c);
    snprintf(q, sizeof q, "%s/knobcal_fifo", argv[1]); unlink(q); if (mkfifo(q, 0644) == 0) r6 = mdj_knob_file(q, c);
    CHECK(r4 == 0 && r5 == 0 && r6 == 0 && c[1].byte == 1, "a symbolic link to a good file, a folder, a FIFO (its open not waiting for a writer): ignored (%d %d %d)", r4, r5, r6);
    snprintf(q, sizeof q, "%s/knobcal_fifo2", argv[1]); unlink(q);
    if (mkfifo(q, 0644) == 0) { int w = open(q, O_RDWR | O_NONBLOCK); if (w >= 0) { if (write(w, "stop 2 0 255\n", 13) == 13) { r7 = mdj_knob_file(q, c); nleft = read(w, left, sizeof left - 1); } close(w); } }
    CHECK(r7 == 0 && nleft == 13 && !strcmp(left, "stop 2 0 255\n") && c[1].byte == 1, "a FIFO with a writer holding \"stop 2 0 255\\n\": ignored, its content still unread after (the type checked with fstat before anything reads it: %d, %d bytes left)", r7, (int)nleft); }
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "PASSED", fails); return fails != 0; }
