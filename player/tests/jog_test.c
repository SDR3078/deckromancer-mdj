/* jog_test — the jog center display driver (mdj_jogring.h) without hardware.
 * Frames are written to a temp file and decoded by an HT1621 / LED-ring emulator; the segment
 * map is checked against the table emulated from the stock firmware's own code (FINDINGS
 * Addendum 26), and the result is drawn to a PPM so the display can be looked at.
 * usage: jog_test [out.ppm] */
#include "common/mdj_jogring.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "check.h"

/* expected (addr,bit) per ring position, produced by emulating cdmp_next's draw routine in Python */
static const uint8_t EXP_A[58][2] = {
    {0, 0},  {0, 1},  {0, 2},  {0, 3},  {3, 3},  {3, 2},  {3, 1},  {3, 0},  {4, 0},  {4, 1},  {4, 2},  {4, 3},
    {7, 3},  {7, 2},  {7, 1},  {7, 0},  {8, 0},  {8, 1},  {8, 2},  {8, 3},  {11, 3}, {11, 2}, {11, 1}, {11, 0},
    {12, 0}, {12, 1}, {12, 2}, {12, 3}, {15, 3}, {15, 2}, {15, 1}, {15, 0}, {16, 0}, {16, 1}, {16, 2}, {16, 3},
    {19, 3}, {19, 2}, {19, 1}, {19, 0}, {20, 0}, {20, 1}, {20, 2}, {20, 3}, {23, 3}, {23, 2}, {23, 1}, {23, 0},
    {24, 0}, {24, 1}, {24, 2}, {24, 3}, {27, 3}, {27, 2}, {27, 1}, {27, 0}, {28, 1}, {28, 0}};
static const uint8_t EXP_B[58][2] = {
    {1, 0},  {1, 1},  {1, 2},  {1, 3},  {2, 3},  {2, 2},  {2, 1},  {2, 0},  {5, 0},  {5, 1},  {5, 2},  {5, 3},
    {6, 3},  {6, 2},  {6, 1},  {6, 0},  {9, 0},  {9, 1},  {9, 2},  {9, 3},  {10, 3}, {10, 2}, {10, 1}, {10, 0},
    {13, 0}, {13, 1}, {13, 2}, {13, 3}, {14, 3}, {14, 2}, {14, 1}, {14, 0}, {17, 0}, {17, 1}, {17, 2}, {17, 3},
    {18, 3}, {18, 2}, {18, 1}, {18, 0}, {21, 0}, {21, 1}, {21, 2}, {21, 3}, {22, 3}, {22, 2}, {22, 1}, {22, 0},
    {25, 0}, {25, 1}, {25, 2}, {25, 3}, {26, 3}, {26, 2}, {26, 1}, {26, 0}, {29, 1}, {29, 0}};

/* --- emulated hardware: replays the frames written to the file --- */
typedef struct {
  uint8_t ram[32];
  int led;
  int vinyl;
  int frames8, frames4, cmds;
} hw_t;

static void hw_replay(hw_t *h, int fd, int len) {
  lseek(fd, 0, SEEK_SET);
  uint8_t f[8];
  memset(h->ram, 0, 32);
  h->led = -1;
  h->vinyl = 0;
  h->frames8 = h->frames4 = h->cmds = 0;
  /* the real driver dispatches on the write length; a variant only ever uses one length, so the test file is a stream
   * of equal records */
  while (read(fd, f, len) == len) {
    if (len == 8) {
      h->frames8++;
      uint16_t is_cmd = f[0] | (f[1] << 8), addr = f[4] | (f[5] << 8), nib = f[6] | (f[7] << 8);
      if (is_cmd)
        h->cmds++;
      else if (addr < 32)
        h->ram[addr] = (uint8_t)(nib & 15);
    } else {
      h->frames4++;
      uint16_t led = f[0] | (f[1] << 8);
      if (f[3] == 0) {
        h->led = led <= 35 ? led : -1;
      } else
        h->vinyl = f[2] != 0;
    }
  }
}

static int hw_seg(const hw_t *h, int ring_b, int p) {
  uint8_t a, b;
  mdj_jog_seg(ring_b, p, &a, &b);
  return (h->ram[a] >> b) & 1;
}

static int hw_count(const hw_t *h, int ring_b) {
  int c = 0;
  for (int p = 0; p < 58; p++)
    c += hw_seg(h, ring_b, p);
  return c;
}

static int tmpfd(void) {
  char t[] = "/tmp/jogXXXXXX";
  int fd = mkstemp(t);
  if (fd >= 0)
    unlink(t);
  return fd;
}

/* --- PPM rendering of the glass --- */
#define W 240
#define H 240
static uint8_t img[H][W][3];

static void px(int x, int y, int r, int g, int b) {
  if (x < 0 || y < 0 || x >= W || y >= H)
    return;
  img[y][x][0] = r;
  img[y][x][1] = g;
  img[y][x][2] = b;
}

static void disc(int cx, int cy, int rad, int r, int g, int b) {
  for (int y = -rad; y <= rad; y++)
    for (int x = -rad; x <= rad; x++)
      if (x * x + y * y <= rad * rad)
        px(cx + x, cy + y, r, g, b);
}

/* integer sin/cos table for 58 positions (Q10), position 0 at 12 o'clock going clockwise */
static const int16_t SIN58[58] = {0,    111,  220,  327,  430,  528,  620,   704,   780,   848,   905,  951,
                                  987,  1011, 1022, 1022, 1011, 987,  951,   905,   848,   780,   704,  620,
                                  528,  430,  327,  220,  111,  0,    -111,  -220,  -327,  -430,  -528, -620,
                                  -704, -780, -848, -905, -951, -987, -1011, -1022, -1022, -1011, -987, -951,
                                  -905, -848, -780, -704, -620, -528, -430,  -327,  -220,  -111};

static void render(const hw_t *h, int kind, const char *path) {
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      int dx = x - W / 2, dy = y - H / 2;
      int in = dx * dx + dy * dy <= 110 * 110;
      px(x, y, in ? 24 : 0, in ? 26 : 0, in ? 30 : 0);
    }
  int n = kind == MDJ_JOG_HT1621 ? 58 : 36;
  for (int p = 0; p < n; p++) {
    int s = SIN58[(p * 58) / n], c = SIN58[((p * 58) / n + 15) % 58]; /* cos = sin(+quarter turn) */
    for (int ring = 0; ring < (kind == MDJ_JOG_HT1621 ? 2 : 1); ring++) {
      int rad = ring ? 78 : 98;
      int cx = W / 2 + (s * rad) / 1024, cy = H / 2 - (c * rad) / 1024;
      int on = kind == MDJ_JOG_HT1621 ? hw_seg(h, ring, p) : (h->led == p);
      if (kind == MDJ_JOG_HT1621) {
        if (ring == 0)
          disc(cx, cy, 5, on ? 255 : 40, on ? 255 : 40, on ? 255 : 48);
        else
          disc(cx, cy, 4, on ? 255 : 48, on ? 160 : 36, on ? 0 : 30);
      } else
        disc(cx, cy, 6, on ? 255 : 50, on ? 40 : 16, on ? 40 : 16);
    }
  }
  int vinyl = kind == MDJ_JOG_HT1621 ? (h->ram[MDJ_JOG_ICON_ADDR] & MDJ_JOG_ICON_VINYL) != 0 : h->vinyl;
  /* "VINYL" block letters, 3x5 font */
  static const char *gl[5] = {"X.X XXX X.X X.X X..", "X.X .X. XXX X.X X..", "X.X .X. X.X .X. X..",
                              "X.X .X. X.X .X. X..", ".X. XXX X.X .X. XXX"};
  for (int y = 0; y < 5; y++)
    for (int x = 0; x < 19; x++)
      if (gl[y][x] == 'X')
        for (int yy = 0; yy < 3; yy++)
          for (int xx = 0; xx < 3; xx++)
            px(W / 2 - 28 + x * 3 + xx, H / 2 + 40 + y * 3 + yy, vinyl ? 60 : 30, vinyl ? 140 : 34, vinyl ? 255 : 40);
  FILE *f = fopen(path, "wb");
  if (!f)
    return;
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  fwrite(img, 1, sizeof img, f);
  fclose(f);
}

int main(int argc, char **argv) {
  const char *out = argc > 1 ? argv[1] : "jog_display.ppm";
  printf("[1] segment map == stock firmware mapping\n");
  {
    int bad = 0;
    for (int p = 0; p < 58; p++) {
      uint8_t a, b;
      mdj_jog_seg(0, p, &a, &b);
      if (a != EXP_A[p][0] || b != EXP_A[p][1])
        bad++;
      mdj_jog_seg(1, p, &a, &b);
      if (a != EXP_B[p][0] || b != EXP_B[p][1])
        bad++;
    }
    CHECK(bad == 0, "all 116 ring segments map to the stock (address,bit) pairs");
    int used[32][4] = {{0}};
    int dup = 0;
    for (int p = 0; p < 58; p++)
      for (int r = 0; r < 2; r++) {
        uint8_t a, b;
        mdj_jog_seg(r, p, &a, &b);
        if (used[a][b]++)
          dup++;
      }
    CHECK(dup == 0 && !used[29][2] && !used[29][3], "no segment shared; icon bits 29.2/29.3 free");
  }

  printf("[2] HT1621 variant: frames, angles, markers\n");
  {
    enum { RL = 8 };

    int fd = tmpfd();
    mdj_jog_t j;
    mdj_jog_attach(&j, fd, MDJ_UNIT_1000_VFD);
    hw_t h;
    CHECK(j.kind == MDJ_JOG_HT1621, "unit type 0x01 -> HT1621 rings");
    mdj_jog_update(&j, 0, 44100, MDJ_JOG_NOCUE, 1, 1, 0);
    hw_replay(&h, fd, RL);
    CHECK(hw_seg(&h, 0, 0) && hw_seg(&h, 0, 1) && hw_seg(&h, 0, 57) && hw_count(&h, 0) == 3,
          "position 0, playing: 3-segment marker at 57,0,1 on ring A");
    CHECK(hw_count(&h, 1) == 0, "no cue marker without a cue");
    CHECK((h.ram[29] & MDJ_JOG_ICON_VINYL) && !(h.ram[29] & MDJ_JOG_ICON_TOUCH), "VINYL icon lit, touch icon off");
    int w0 = j.writes;
    mdj_jog_update(&j, 0, 44100, MDJ_JOG_NOCUE, 1, 1, 0);
    CHECK(j.writes == w0, "identical state -> no writes");
    /* 0.9 s = half a revolution */
    mdj_jog_update(&j, 44100 * 9 / 10, 44100, MDJ_JOG_NOCUE, 1, 1, 0);
    hw_replay(&h, fd, RL);
    CHECK(hw_seg(&h, 0, 29) && hw_seg(&h, 0, 28) && hw_seg(&h, 0, 30) && hw_count(&h, 0) == 3,
          "0.9 s -> marker at 29 (half turn)");
    mdj_jog_update(&j, 44100 * 9 / 5, 44100, MDJ_JOG_NOCUE, 1, 1, 0);
    hw_replay(&h, fd, RL);
    CHECK(hw_seg(&h, 0, 0) && hw_count(&h, 0) == 3, "1.8 s -> back at 0 (one revolution = 1.8 s)");
    /* paused: single segment; cue at 0.45 s -> ring B position 14 */
    mdj_jog_update(&j, 44100 * 9 / 5, 44100, 44100 * 9 / 20, 0, 0, 1);
    hw_replay(&h, fd, RL);
    CHECK(hw_count(&h, 0) == 1 && hw_seg(&h, 0, 0), "paused -> 1-segment marker");
    CHECK(hw_count(&h, 1) == 1 && hw_seg(&h, 1, 14), "cue at 0.45 s -> ring B segment 14 (quarter turn)");
    CHECK(!(h.ram[29] & MDJ_JOG_ICON_VINYL) && (h.ram[29] & MDJ_JOG_ICON_TOUCH), "vinyl off + touched -> icons follow");
    CHECK(hw_seg(&h, 1, 14) && (h.ram[29] & 3) == 0,
          "ring B's last nibble (29) keeps its two ring bits separate from the icons");
    /* cost of a full revolution at 25 fps: ~45 steps */
    int w1 = j.writes;
    for (int t = 0; t <= 1800; t += 40)
      mdj_jog_update(&j, (uint32_t)(44100ull * t / 1000), 44100, 44100 * 9 / 20, 1, 1, 0);
    int per = (j.writes - w1);
    hw_replay(&h, fd, RL);
    CHECK(per <= 46 * 4, "one revolution at 25 fps = %d nibble writes (<= 4 per step)", per);
    CHECK(h.cmds == 0 && h.frames4 == 0, "only data frames on the HT1621 variant (driver inits the controller)");
    CHECK(j.errors == 0, "no write errors");
    if (argc > 1) {
      mdj_jog_update(&j, (uint32_t)(44100ull * 1300 / 1000), 44100, 44100 * 9 / 20, 1, 1, 0);
      hw_replay(&h, fd, RL);
      render(&h, MDJ_JOG_HT1621, out);
      printf("  wrote %s\n", out);
    }
    close(fd);
  }

  printf("[3] LED ring variant\n");
  {
    enum { RL = 4 };

    int fd = tmpfd();
    mdj_jog_t j;
    mdj_jog_attach(&j, fd, MDJ_UNIT_1000_LED);
    hw_t h;
    CHECK(j.kind == MDJ_JOG_LEDRING, "unit type 0x09 -> 36-LED ring");
    mdj_jog_update(&j, 44100 * 9 / 10, 44100, 0, 1, 1, 0);
    hw_replay(&h, fd, RL);
    CHECK(h.led == 18 && h.vinyl == 1, "0.9 s -> LED 18 of 36, VINYL LEDs on (got led %d vinyl %d)", h.led, h.vinyl);
    int w = j.writes;
    mdj_jog_update(&j, 44100 * 9 / 10 + 100, 44100, 0, 1, 1, 0);
    CHECK(j.writes == w, "sub-LED movement -> no write");
    mdj_jog_update(&j, 44100 * 9 / 10 + 100, 44100, 0, 1, 0, 0);
    hw_replay(&h, fd, RL);
    CHECK(h.vinyl == 0 && h.led == 18, "vinyl off -> only the VINYL frame written, LED kept");
    CHECK(h.frames8 == 0, "no 8-byte frames on the LED variant");
    if (argc > 1) {
      char p[512];
      snprintf(p, sizeof p, "%s.led.ppm", out);
      render(&h, MDJ_JOG_LEDRING, p);
      printf("  wrote %s\n", p);
    }
    close(fd);
  }

  printf("[4] units without a jog display\n");
  {
    mdj_jog_t j;
    mdj_jog_attach(&j, -1, MDJ_UNIT_500);
    CHECK(j.kind == MDJ_JOG_NONE, "MDJ-500 (0x11) -> nothing to drive");
    mdj_jog_update(&j, 1000, 44100, 0, 1, 1, 0);
    CHECK(j.writes == 0, "no writes at all");
    mdj_jog_attach(&j, -1, -1);
    CHECK(j.kind == MDJ_JOG_NONE, "unknown unit type -> safe no-op");
  }

  return verdict();
}
