/* mdj_knob.h — the MDJ-900's and MDJ-1000's START and STOP TIME knobs on the CDJ-2000NXS2's scale (test player 6c; DECISIONS W46, Q178, Q180, and
 * Q181 since 6c's follow-up: "Two knobs, like the CDJ"; FINDINGS Addendum 80 §5, §10 here; the CDJ's knobs measured on its own firmware in the
 * main tree's Addendum 70, work/cdj_backspin/REPORT.md, "Knob time T(v)", and its model cdjbackspin.py, ramp_ms).
 *   the knobs  /dev/keyb's record carries three knob bytes (mdj_input.h's knob[]: bytes 37-39, knob_read(0..2) of the driver; byte 36
 *              repeats byte 39). Gemini's own app (cdmp_next, read-only, re_work/stock: FUN_0005d50c in ./hardAPI/cu.c reads bytes 36-38)
 *              takes byte 37, knob[0], as the start's time ("Start rotate", FUN_0005b900) and byte 38, knob[1], as the stop's ("Stop rotate",
 *              FUN_0005b8c8), each raw byte x 20 ms in a straight line (FUN_000192bc), 0 for none, only in its mode 3 (VINYL, inferred), 0 on
 *              unit types 0x11 and 0x15; byte 36 (= 39, knob[2]) is the FILTER, centred. On the unit (test player 6c's session, 2026-11-29,
 *              the raw line of mdj_player.c, the main tree's DECISIONS Q181) START moves byte 37 and STOP byte 38, each from 0 to 254
 *   the scale  each knob's byte k (its calibration's: START knob[0], STOP knob[1] by default, the stock app's) as the CDJ's v = 255 (k - kmin)
 *              / (kmax - kmin), rounded and held to 0-255 (default kmin 0, kmax 254, the ends measured; 255 until test player 6d), then
 *              the CDJ's time T(v): its table, linear between its points, 0 up to byte 11, 60 ms at 64, 330 at 128, 1,411 at 192, 5,548 at
 *              255 (the step its firmware takes each 3 ms pass, read off its commands: T = 3 ms x 2^20 / step); each knob fully left is instant
 *   the ramps  as the CDJ's two knobs: START (its RELEASE/START) the start after a coast, after a let-go of a still platter and after PLAY;
 *              STOP (its TOUCH/BRAKE) the brake of a resting hand and of PAUSE — on the units that have the knobs, unit types 0x01, 0x05
 *              (MDJ-900), 0x09, 0x0d (MDJ-900), where VINYL SPEED ADJUST routes nothing (the NXS2 has no such setting); elsewhere the settings'
 *              brake_ms, start_ms and vsa_mode as before. Up to 5,548 ms (the settings file's 5,000 ms cap stays for the file)
 *   the calibration  /tmp/mdj_knobcal (RAM on the unit): a line for each knob it sets, "start <byte 0-2> <kmin> <kmax>" and "stop <byte 0-2>
 *              <kmin> <kmax>" (one space between, kmin and kmax 0-255 and not equal; kmax under kmin turns the knob round), a knob it does not
 *              name at its default; read by the main loop about every 100 ms: valid content takes effect, the file gone puts the defaults back,
 *              anything else is ignored. Read as test player 6b read its nudge level's file: opened without following a link and without
 *              blocking, its type checked with fstat before anything reads it, a regular file only, at most 63 bytes
 * Pure integer, no allocation; mdj_knob_file is the main loop's only system call here. tests/knob_test.c */
#ifndef MDJ_KNOB_H
#define MDJ_KNOB_H
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

/* the CDJ's knob times, by panel byte (cdjbackspin.py's STEP_Q20: T = 3 ms x 2^20 / step), in tenths of a millisecond; linear in between */
static const uint8_t MDJ_KNOB_V[37] = { 0, 10, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120, 128, 136, 144, 152, 160, 168, 176,
                                        184, 192, 200, 208, 216, 224, 232, 240, 248, 252, 255 };
static const uint16_t MDJ_KNOB_T[37] = { 0, 0, 100, 100, 100, 100, 200, 200, 300, 400, 500, 600, 900, 1100, 1300, 1500, 2000, 2400, 2801, 3301, 4201,
                                         5100, 5901, 6903, 8702, 10403, 12108, 14113, 17623, 21141, 24557, 28572, 35425, 42452, 49461, 52958, 55480 };
/* T(v) in microseconds, v 0-255 (0: instant) */
static inline uint32_t mdj_knob_t_us(int v) {
  if (v <= 0) return 0; if (v >= 255) return (uint32_t)MDJ_KNOB_T[36] * 100;
  int i = 0; while (MDJ_KNOB_V[i + 1] < v) i++;
  int a = MDJ_KNOB_V[i], b = MDJ_KNOB_V[i + 1]; uint32_t ta = (uint32_t)MDJ_KNOB_T[i] * 100, tb = (uint32_t)MDJ_KNOB_T[i + 1] * 100;
  if (v == b) return tb; if (!ta) return 0;   /* (bytes 0-11 instant: none measured between 10 and 12) */
  return ta + (uint32_t)(((uint64_t)(tb - ta) * (uint32_t)(v - a) + (uint32_t)(b - a) / 2) / (uint32_t)(b - a)); }
/* a knob's calibration: which knob byte (0-2: knob[0..2], record bytes 37-39) and its raw ends; the player keeps two, [0] START and [1] STOP */
typedef struct { int byte, kmin, kmax; } mdj_knob_cal_t;
static inline void mdj_knob_cal_default(mdj_knob_cal_t c[2]) { for (int k = 0; k < 2; k++) { c[k].byte = k; c[k].kmin = 0; c[k].kmax = 254; } }   /* (the unit's ends, 6d) */
/* the raw byte k on the CDJ's scale: 255 (k - kmin) / (kmax - kmin), rounded, held to 0-255 */
static inline int mdj_knob_v(const mdj_knob_cal_t *c, int k) {
  int span = c->kmax - c->kmin; if (!span) return 0;
  int num = 255 * (k - c->kmin); if (span < 0) { span = -span; num = -num; }
  int v = num < 0 ? -((-num + span / 2) / span) : (num + span / 2) / span;
  return v < 0 ? 0 : v > 255 ? 255 : v; }
/* the units whose panel has the knob: the MDJ-1000 and MDJ-900 types (HARDWARE-ABI: "the 900/1000 add two knobs (FILTER, START/STOP TIME)") */
static inline int mdj_knob_unit(int unit_type) { return unit_type == 0x01 || unit_type == 0x05 || unit_type == 0x09 || unit_type == 0x0d; }
/* a number 0-255 at *p, its digits only (at most three), and where it ends; -1 if none */
static inline int mdj_knob_num(const char **p, const char *e) {
  int v = 0, n = 0; while (*p < e && **p >= '0' && **p <= '9' && n < 4) { v = v * 10 + (**p - '0'); (*p)++; n++; }
  return n && n < 4 && v <= 255 ? v : -1; }
/* the file's content: lines "start <byte 0-2> <kmin> <kmax>" and "stop <byte 0-2> <kmin> <kmax>", each knob at most once, one space between
 * the words, trailing spaces, tabs and carriage returns, empty lines; a knob not named at its default. 1 and both of *c set, or 0 for anything
 * else (c untouched) */
static inline int mdj_knob_parse(const char *b, size_t n, mdj_knob_cal_t c[2]) {
  mdj_knob_cal_t t[2]; mdj_knob_cal_default(t); int seen = 0; const char *p = b, *e = b + n;
  while (p < e) {
    const char *l = p; while (p < e && *p != '\n') p++;
    const char *q = p; while (q > l && (q[-1] == ' ' || q[-1] == '\t' || q[-1] == '\r')) q--;
    if (p < e) p++; if (q == l) continue;                                    /* (a line [l, q) without its trailing blanks; an empty one) */
    int k = q - l > 6 && !memcmp(l, "start ", 6) ? 0 : q - l > 5 && !memcmp(l, "stop ", 5) ? 1 : -1; if (k < 0 || seen >> k & 1) return 0;
    const char *r = l + 6 - k; int v[3];
    for (int i = 0; i < 3; i++) { if (i) { if (r >= q || *r != ' ') return 0; r++; } if ((v[i] = mdj_knob_num(&r, q)) < 0) return 0; }
    if (r != q || v[0] > 2 || v[1] == v[2]) return 0;
    t[k].byte = v[0]; t[k].kmin = v[1]; t[k].kmax = v[2]; seen |= 1 << k; }
  if (!seen) return 0;
  c[0] = t[0]; c[1] = t[1]; return 1; }
/* the file read (the main loop's, about every 100 ms): opened without following a link (O_NOFOLLOW) and without blocking (O_NONBLOCK: a FIFO's
 * open does not wait), its type checked with fstat before anything reads it — a regular file only (SAFETY C1: a FIFO, a device or a folder is
 * closed unread) — and at most 63 bytes of it (6c's one line: 31). 1: valid, both of c set; 0: there but not valid (ignored); -1: absent */
static inline int mdj_knob_file(const char *path, mdj_knob_cal_t c[2]) {
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC); if (fd < 0) return errno == ENOENT ? -1 : 0;
  struct stat st; char b[64]; ssize_t n = -1;
  if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) n = read(fd, b, sizeof b);
  close(fd);
  return n > 0 && n < (ssize_t)sizeof b ? mdj_knob_parse(b, (size_t)n, c) : 0; }
#endif
