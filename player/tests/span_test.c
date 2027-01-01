/* span_test — the clock's runs (test player 5.1, FINDINGS Addendum 77 §10, §11): mdj_clock_render's copy at exactly 1.0
 * from a whole frame (mdj_pcm_span1) and its 16 taps from a run of the ring (mdj_pcm_span), against the per-frame loop
 * they replace — test player 5's mdj_clock_render, copied below as ref_render — bit for bit: the audio, the clock
 * (position, playing, ended, the sinc bank) and what the window was told (want, seek_req, underruns), at the ring's
 * wrap, the window's lower and upper edges, a cue's pre-roll (and where the ring or a pre-roll listed before it takes
 * over), the track's end, fractional positions, other rates and reverse, both interpolators, blocks of 1 to 4096
 * frames, flat buffers, and a randomized sweep over all of these; and that the runs are taken: at 1.0 from a whole
 * frame no lookup a frame, at +6 % and backwards one lookup a run (each check fails without its change). Host,
 * ASan+UBSan, 32-bit and ARMv5 (verify.sh). The window is made by hand (mdj_pcm.h's struct, no decoder): frame f of the
 * track is trk(f); ring slots outside the window hold other frames, and each pre-roll marks its frames in their lowest
 * bits, so a frame read from another slot or source than the per-frame loop's shows. */
#define MDJ_PCM_NO_ENGINE_GLUE
#include "dj/mdj_pcm.h"
#include <stdio.h>
#include "check.h"

/* the window's glue (mdj_pcm.h's, with MDJ_PCM_NO_ENGINE_GLUE), each call counted: defined at the end of the file, so
 * that the copy of the per-frame loop below compiles as it did in the player, against the weak declarations of
 * mdj_engine.h */
static unsigned n_taps, n_taps16, n_span, n_span1, n_miss;

/* test player 5's mdj_clock_render (src/dj/mdj_engine.h before test player 5.1), a frame at a time, as it was; but at
 * the track's end it comes to rest where the player's does since release A65, and goes back from there
 * (mdj_clock_within) */
static uint32_t ref_render(mdj_clock_t *c, int16_t *out, uint32_t n) {
  if (!c->playing || (!c->src && !c->win)) {
    memset(out, 0, n * 4);
    return 0;
  }
  uint32_t done = 0;
  if (!c->no_aa)
    c->aa_bank = mdj_sinc_bank_index(c->rate_q32, c->aa_bank);
  mdj_sinc_bank_t bank = mdj_sinc_bank(c->no_aa ? 0 : c->aa_bank);
  for (; done < n; done++) {
    int64_t ip = c->pos >> 32;
    /* Q16 */
    uint32_t frac = (uint32_t)((c->pos & 0xffffffff) >> 16);
    /* reverse hit start: hold */
    if (ip < 1) {
      c->pos = (int64_t)1 << 32;
      if (c->rate_q32 <= 0) {
        memset(out + done * 2, 0, (n - done) * 4);
        return n;
      }
      ip = 1;
      frac = 0;
    }
    /* end of track: the app sees `ended` (play mode CONTINUE, Addendum 35) */
    if (ip + 2 >= c->src_frames) {
      if (c->rate_q32 <= 0) {
        out[done * 2] = out[done * 2 + 1] = 0;
        c->pos += c->rate_q32;
        continue;
      }
      c->playing = 0;
      c->ended = 1;
      c->pos = mdj_clock_within(c, c->pos);
      memset(out + done * 2, 0, (n - done) * 4);
      break;
    }
    const int16_t *s;
    if (c->interp) { /* windowed sinc when all 16 taps are at hand, else the 4-tap path below (edges, cue cache) */
      const int16_t *s16 = 0;
      if (c->win) {
        if (mdj_pcm_taps16)
          mdj_pcm_taps16(c->win, (uint32_t)ip, &s16);
      } else if (ip >= 8 && ip + 9 <= c->src_frames)
        s16 = c->src + (ip - 7) * 2;
      if (s16) {
        mdj_sinc16b(bank, s16, frac, &out[done * 2], &out[done * 2 + 1]);
        c->pos += c->rate_q32;
        continue;
      }
    }
    /* underrun: hold position */
    if (c->win) {
      if (!mdj_pcm_taps(c->win, (uint32_t)ip, &s)) {
        mdj_pcm_miss_cb(c->win, (uint32_t)ip);
        memset(out + done * 2, 0, (n - done) * 4);
        break;
      }
    } else
      s = c->src + (ip - 1) * 2;
    out[done * 2] = mdj_crom(s[0], s[2], s[4], s[6], frac);
    out[done * 2 + 1] = mdj_crom(s[1], s[3], s[5], s[7], frac);
    c->pos += c->rate_q32;
  }
  return done;
}

/* the track: frame f, channel ch (a hash: every frame differs from its neighbours and from the frames a ring's length
 * away) */
static int16_t trk(uint32_t f, int ch) {
  uint32_t x = (f + 1u) * 2654435761u;
  x ^= x >> 15;
  x *= ch ? 0x2c1b3c6du : 0x297a2d39u;
  x ^= x >> 12;
  return (int16_t)(x >> 16);
}

#define MAXCAP 24000u
#define NCUE_T 4
static mdj_pcm_t W; /* (static: mdj_pcm_t carries its decode buffers) */
static int16_t ring_mem[MAXCAP * 2], cue_mem[NCUE_T][MDJ_PCM_PREROLL * 2];

typedef struct {
  uint32_t cap, base, len, total;
  uint32_t cst[NCUE_T], clen[NCUE_T];
  int cvalid[NCUE_T];
} geo_t;

static void win_make(const geo_t *g) {
  if (g->cap > MAXCAP || g->cap < 1) {
    CHECK(0, "a window of %u frames: the test holds %u", g->cap, MAXCAP);
    exit(verdict());
  }
  memset(&W, 0, sizeof W);
  W.cap = g->cap;
  W.ring = ring_mem;
  W.total = g->total;
  W.pin = MDJ_PCM_NOPIN;
  W.shadow = MDJ_PCM_NOPIN;
  /* slots outside the window: other frames */
  for (uint32_t s = 0; s < g->cap; s++) {
    uint32_t f = s + (7u + s % 3u) * g->cap + 99991u;
    ring_mem[s * 2] = trk(f, 0);
    ring_mem[s * 2 + 1] = trk(f, 1);
  }
  for (uint32_t f = g->base; f < g->base + g->len; f++) {
    uint32_t s = f % g->cap;
    ring_mem[s * 2] = trk(f, 0);
    ring_mem[s * 2 + 1] = trk(f, 1);
  }
  W.base = g->base;
  W.len = g->len;
  for (int i = 0; i < NCUE_T; i++) {
    W.cue[i].buf = cue_mem[i];
    W.cue[i].start = g->cst[i];
    W.cue[i].len = g->clen[i];
    W.cue[i].valid = g->cvalid[i];
    /* (each pre-roll its own mark in the lowest bits: a frame read from another source than the per-frame path's
     * shows) */
    for (uint32_t j = 0; j < MDJ_PCM_PREROLL; j++) {
      cue_mem[i][j * 2] = (int16_t)(trk(g->cst[i] + j, 0) ^ (i + 1));
      cue_mem[i][j * 2 + 1] = (int16_t)(trk(g->cst[i] + j, 1) ^ (i + 1));
    }
  }
}

/* the window's state a render changes; each side of a comparison keeps its own */
typedef struct {
  uint32_t want;
  int seek_req, underruns;
} wst_t;

static wst_t wst_get(void) {
  wst_t s = {W.want, W.seek_req, W.underruns};
  return s;
}

static void wst_set(wst_t s) {
  W.want = s.want;
  W.seek_req = s.seek_req;
  W.underruns = s.underruns;
}

static mdj_clock_t clk_make(uint32_t total, int64_t pos, int64_t rate, int interp, int no_aa) {
  mdj_clock_t c;
  mdj_clock_init(&c, NULL, total, 44100);
  c.win = (struct mdj_pcm *)&W;
  c.playing = 1;
  c.pos = pos;
  c.rate_q32 = rate;
  c.interp = interp;
  c.no_aa = no_aa;
  return c;
}

static int16_t outa[4096 * 2], outb[4096 * 2];
static char why[200];

/* the clock c rendered by ref_render and by mdj_clock_render, block by block (sizes from bl[], nb of them), from the
 * same window state: 1 when everything matches; the frames rendered by the runs counted into *frames */
static int same(mdj_clock_t c, const uint32_t *bl, int nb, uint64_t *frames) {
  mdj_clock_t ca = c, cb = c;
  wst_t s0 = wst_get(), sa = s0, sb = s0;
  for (int i = 0; i < nb; i++) {
    uint32_t n = bl[i];
    for (uint32_t k = 0; k < n * 2; k++) {
      outa[k] = (int16_t)0x5a5a;
      outb[k] = (int16_t)0x5a5a;
    }
    wst_set(sa);
    uint32_t ra = ref_render(&ca, outa, n);
    sa = wst_get();
    wst_set(sb);
    uint32_t rb = mdj_clock_render(&cb, outb, n);
    sb = wst_get();
    if (frames)
      *frames += rb;
    if (ra != rb) {
      snprintf(why, sizeof why, "block %d: rendered %u / %u", i, ra, rb);
      wst_set(s0);
      return 0;
    }
    for (uint32_t k = 0; k < n * 2; k++)
      if (outa[k] != outb[k]) {
        snprintf(why, sizeof why, "block %d frame %u: %d / %d", i, k / 2, outa[k], outb[k]);
        wst_set(s0);
        return 0;
      }
    if (ca.pos != cb.pos || ca.playing != cb.playing || ca.ended != cb.ended || ca.aa_bank != cb.aa_bank) {
      snprintf(why, sizeof why, "block %d: the clock (pos %lld / %lld)", i, (long long)ca.pos, (long long)cb.pos);
      wst_set(s0);
      return 0;
    }
    if (sa.want != sb.want || sa.seek_req != sb.seek_req || sa.underruns != sb.underruns) {
      snprintf(why, sizeof why, "block %d: the window (want %u / %u, seek_req %d / %d, underruns %d / %d)", i, sa.want,
               sb.want, sa.seek_req, sb.seek_req, sa.underruns, sb.underruns);
      wst_set(s0);
      return 0;
    }
  }
  wst_set(s0);
  return 1;
}

static const uint32_t BL_MIX[] = {256, 1, 3, 96, 1024, 7, 4096, 64};
static uint32_t rnd_s = 12345u;

static uint32_t rnd(void) {
  rnd_s = rnd_s * 1664525u + 1013904223u;
  return rnd_s >> 8;
}

#define Q32(x) ((int64_t)((x) * 4294967296.0))

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  static const int64_t RATES[] = {(int64_t)1 << 32, Q32(1.02), Q32(1.06),           Q32(0.94),  Q32(1.08), Q32(1.3),
                                  Q32(2.5),         Q32(0.5),  -((int64_t)1 << 32), -Q32(1.06), 0,         Q32(0.0003)};
  const int NR = (int)(sizeof RATES / sizeof RATES[0]);
  uint64_t fr = 0;
  int bad;

  printf(
      "[1] the ring's wrap: the window straddles the ring's end; from 48 positions around it, at 1.0 (whole and fractional), +2, +6 %%, -1.0 and 1.3, both interpolators, blocks of 1 to 4096\n");
  {
    geo_t g = {5000, 5000 * 3 - 300, 4000, 60000, {0}, {0}, {0}};
    win_make(&g);
    bad = 0;
    int n = 0;
    for (int d = -24; d < 24; d++)
      for (int r = 0; r < 6; r++)
        for (int it = 0; it < 2; it++) {
          static const int64_t RR[] = {(int64_t)1 << 32, (int64_t)1 << 32,    Q32(1.02),
                                       Q32(1.06),        -((int64_t)1 << 32), Q32(1.3)};
          int64_t pos = ((int64_t)(15000 + d) << 32) + (r == 1 ? ((int64_t)0x9e37 << 16) : 0);
          mdj_clock_t c = clk_make(60000, pos, RR[r], it, 0);
          uint32_t bl[3] = {BL_MIX[(d + 30) % 8], BL_MIX[(r + 3) % 8], 300};
          n++;
          if (!same(c, bl, 3, &fr)) {
            if (!bad)
              printf("        (%s, at %+d, rate %d, interp %d)\n", why, d, r, it);
            bad++;
          }
        }
    CHECK(
        !bad,
        "%d renders across the ring's end, %llu frames: the same audio, clock and window as the per-frame loop (%d differ)",
        n, (unsigned long long)fr, bad);
  }

  printf(
      "[2] the window's lower edge: the playhead at base-3 .. base+12, forward at 1.0 and +6 %%, back at -1.0; no pre-roll (a miss) and a pre-roll holding it\n");
  for (int pre = 0; pre < 2; pre++) {
    geo_t g = {20000, 40000, 12000, 100000, {40000 - 600, 0, 0, 0}, {pre ? 2000u : 0u, 0, 0, 0}, {pre, 0, 0, 0}};
    win_make(&g);
    bad = 0;
    int n = 0;
    fr = 0;
    for (int d = -3; d <= 12; d++)
      for (int r = 0; r < 3; r++)
        for (int it = 0; it < 2; it++) {
          static const int64_t RR[] = {(int64_t)1 << 32, Q32(1.06), -((int64_t)1 << 32)};
          mdj_clock_t c = clk_make(100000, (int64_t)(40000 + d) << 32, RR[r], it, 0);
          uint32_t bl[2] = {r == 2 ? 40u : 256u, 64};
          if (r == 2)
            c.pos = (int64_t)(40000 + d + 30) << 32;
          n++;
          if (!same(c, bl, 2, &fr)) {
            if (!bad)
              printf("        (%s, at %+d, rate %d, interp %d)\n", why, d, r, it);
            bad++;
          }
        }
    CHECK(
        !bad,
        "%s: %d renders at the window's bottom, %llu frames: identical, the window told the same (want, seek_req, underruns; %d differ)",
        pre ? "with a pre-roll under it" : "no pre-roll", n, (unsigned long long)fr, bad);
  }

  printf(
      "[3] the window's upper edge: the playhead runs out of the window's top (the run stops at its frame base+len-3, the 4-tap path at the edge, then the miss)\n");
  {
    geo_t g = {20000, 40000, 12000, 100000, {0}, {0}, {0}};
    win_make(&g);
    bad = 0;
    int n = 0;
    fr = 0;
    for (int d = -300; d <= 4; d += 7)
      for (int r = 0; r < 4; r++)
        for (int it = 0; it < 2; it++) {
          static const int64_t RR[] = {(int64_t)1 << 32, (int64_t)1 << 32, Q32(1.06), Q32(0.94)};
          mdj_clock_t c =
              clk_make(100000, ((int64_t)(52000 + d) << 32) + (r == 1 ? ((int64_t)1 << 31) : 0), RR[r], it, 0);
          uint32_t bl[2] = {256, 256};
          n++;
          if (!same(c, bl, 2, &fr)) {
            if (!bad)
              printf("        (%s, at %+d, rate %d, interp %d)\n", why, d, r, it);
            bad++;
          }
        }
    CHECK(!bad, "%d renders into the window's top, %llu frames: identical (%d differ)", n, (unsigned long long)fr, bad);
  }

  printf(
      "[4] a cue's pre-roll: a jump outside the window at 1.0 (and +6 %%), to the pre-roll's end and the miss; a pre-roll that leads into the window (the ring takes over at base+1); two overlapping pre-rolls, the one listed later met first (the earlier one takes over at its start); an invalid entry skipped\n");
  {
    geo_t g = {20000,
               60000,
               12000,
               100000,
               {70000 + 3000, 30000, 30000 + 500, 59000},
               {2000, MDJ_PCM_PREROLL, MDJ_PCM_PREROLL, 1500},
               {1, 1, 0, 1}};
    bad = 0;
    int n = 0;
    fr = 0;
    /* cue 0 far above the window; cue 1 at 30000; cue 2 invalid; cue 3 at 59000, running into the window (60000) */
    for (int v = 0; v < 2; v++) {
      g.cvalid[2] = v;
      win_make(&g);
      static const uint32_t AT[] = {73001, 73500, 74990, 74995, 30001, 30200, 59001, 59100, 59990, 59998, 60000};
      for (int a = 0; a < (int)(sizeof AT / sizeof AT[0]); a++)
        for (int r = 0; r < 3; r++)
          for (int it = 0; it < 2; it++) {
            static const int64_t RR[] = {(int64_t)1 << 32, Q32(1.06), (int64_t)1 << 32};
            mdj_clock_t c = clk_make(100000, ((int64_t)AT[a] << 32) + (r == 2 ? ((int64_t)3 << 29) : 0), RR[r], it, 0);
            uint32_t bl[3] = {256, 4096, 256};
            W.seek_req = 0;
            W.want = 12345;
            n++;
            if (!same(c, bl, 3, &fr)) {
              if (!bad)
                printf("        (%s, from %u, rate %d, interp %d, entry 2 %s)\n", why, AT[a], r, it,
                       v ? "valid" : "invalid");
              bad++;
            }
          }
    }
    CHECK(
        !bad,
        "%d renders through pre-rolls, %llu frames: identical, the re-centre asked as the per-frame path asks it (%d differ)",
        n, (unsigned long long)fr, bad);
    /* the overlap: entry 2 (valid now, listed before entry 3) starts inside entry 3's frames; entry 3 is met first at
     * 59001... set up so */
    geo_t h = {20000, 60000, 12000, 100000, {0, 0, 58500, 58000}, {0, 0, 1600, 1600}, {0, 0, 1, 1}};
    win_make(&h);
    bad = 0;
    n = 0;
    uint32_t k0 = 0;
    for (uint32_t at = 58001; at < 58600; at += 37) {
      mdj_clock_t c = clk_make(100000, (int64_t)at << 32, (int64_t)1 << 32, 1, 0);
      uint32_t bl[2] = {1024, 512};
      n++;
      n_span1 = 0;
      if (!same(c, bl, 2, &fr)) {
        if (!bad)
          printf("        (%s, from %u)\n", why, at);
        bad++;
      }
      if (at < 58500 && n_span1 > k0)
        k0 = n_span1;
    }
    CHECK(
        !bad && k0 >= 3,
        "%d renders where a pre-roll listed before the one playing begins (58,500 inside 58,000-59,600): identical, the run cut there (up to %u lookups a render; %d differ)",
        n, k0, bad);
    geo_t q = {20000, 60000, 12000, 100000, {0, 0, 0, 59000}, {0, 0, 0, 1500}, {0, 0, 0, 1}};
    win_make(&q);
    bad = 0;
    n = 0;
    k0 = 0;
    for (uint32_t at = 59001; at < 60001; at += 53) {
      mdj_clock_t c = clk_make(100000, (int64_t)at << 32, (int64_t)1 << 32, 1, 0);
      uint32_t bl[1] = {2048};
      n++;
      n_span1 = 0;
      if (!same(c, bl, 1, &fr)) {
        if (!bad)
          printf("        (%s, from %u)\n", why, at);
        bad++;
      }
      if (n_span1 > k0)
        k0 = n_span1;
    }
    CHECK(
        !bad && k0 >= 2,
        "%d renders from a pre-roll into the window (base 60,000): identical, the run cut at base+1 (%u lookups a render at most; %d differ)",
        n, k0, bad);
  }

  printf(
      "[5] the track's end: at 1.0, +6 %% and 0.94 the last frames and `ended`, with the window holding the end and with a pre-roll there\n");
  {
    geo_t g = {24000, 76000, 24000, 100000, {99000, 0, 0, 0}, {1000, 0, 0, 0}, {1, 0, 0, 0}};
    bad = 0;
    int n = 0;
    fr = 0;
    for (int w = 0; w < 2; w++) {
      g.base = w ? 76000 : 20000;
      win_make(&g);
      for (int d = -600; d <= 0; d += 23)
        for (int r = 0; r < 3; r++)
          for (int it = 0; it < 2; it++) {
            static const int64_t RR[] = {(int64_t)1 << 32, Q32(1.06), Q32(0.94)};
            mdj_clock_t c = clk_make(100000, (int64_t)(99990 + d) << 32, RR[r], it, 0);
            uint32_t bl[2] = {512, 512};
            n++;
            if (!same(c, bl, 2, &fr)) {
              if (!bad)
                printf("        (%s, at %+d, rate %d, interp %d)\n", why, d, r, it);
              bad++;
            }
          }
    }
    CHECK(!bad, "%d renders to the track's end, %llu frames: identical, `ended` and the position as before (%d differ)",
          n, (unsigned long long)fr, bad);
  }

  printf(
      "[6] positions at 1.0: a fraction (the 16-tap run, not the copy), and a Q16 fraction of 0 with lower bits set (the copy: the per-frame path reads only the Q16 fraction)\n");
  {
    geo_t g = {20000, 40000, 15000, 100000, {0}, {0}, {0}};
    win_make(&g);
    bad = 0;
    int n = 0;
    fr = 0;
    for (int k = 0; k < 64; k++)
      for (int it = 0; it < 2; it++) {
        int64_t fx = k < 32 ? ((int64_t)(rnd() & 0xffff) << 16) | (rnd() & 0xffff) : (int64_t)(rnd() & 0xffff);
        mdj_clock_t c = clk_make(100000, ((int64_t)(45000 + k * 97) << 32) + fx, (int64_t)1 << 32, it, 0);
        uint32_t bl[3] = {256, 4096, 96};
        n++;
        if (!same(c, bl, 3, &fr)) {
          if (!bad)
            printf("        (%s, k %d)\n", why, k);
          bad++;
        }
      }
    CHECK(!bad, "%d renders at 1.0 from fractional positions, %llu frames: identical (%d differ)", n,
          (unsigned long long)fr, bad);
  }

  printf(
      "[7] other rates and the interpolators: +-2, 6, 8 %%, 1.3 and 2.5 (anti-aliasing banks), 0.5, reverse, hold, a crawl; Catmull-Rom only; no_aa; blocks of 1 to 4096\n");
  {
    geo_t g = {24000, 40000, 23000, 100000, {0}, {0}, {0}};
    win_make(&g);
    bad = 0;
    int n = 0;
    fr = 0;
    for (int r = 0; r < NR; r++)
      for (int it = 0; it < 2; it++)
        for (int na = 0; na < 2; na++)
          for (int b = 0; b < 8; b++) {
            mdj_clock_t c = clk_make(100000, ((int64_t)(51000 + b * 31) << 32) + ((int64_t)b << 29), RATES[r], it, na);
            uint32_t bl[2] = {BL_MIX[b], BL_MIX[(b + 1) % 8]};
            n++;
            if (!same(c, bl, 2, &fr)) {
              if (!bad)
                printf("        (%s, rate %d, interp %d, no_aa %d)\n", why, r, it, na);
              bad++;
            }
          }
    CHECK(!bad, "%d renders, %llu frames: identical (%d differ)", n, (unsigned long long)fr, bad);
  }

  printf("[8] flat buffers (no window: the tests' and hello_deck's clock): unchanged\n");
  {
    uint32_t N = 60000;
    int16_t *t = malloc((size_t)N * 4);
    for (uint32_t f = 0; f < N; f++) {
      t[f * 2] = trk(f, 0);
      t[f * 2 + 1] = trk(f, 1);
    }
    bad = 0;
    int n = 0;
    for (int r = 0; r < NR; r++)
      for (int it = 0; it < 2; it++)
        for (int b = 0; b < 8; b++) {
          mdj_clock_t c;
          mdj_clock_init(&c, t, N, 44100);
          c.playing = 1;
          c.interp = it;
          c.rate_q32 = RATES[r];
          c.pos = ((int64_t)(b ? 30000 + b * 13 : 59000) << 32) + (b & 1 ? ((int64_t)1 << 30) : 0);
          mdj_clock_t ca = c, cb = c;
          uint32_t n1 = BL_MIX[b];
          uint32_t ra = ref_render(&ca, outa, n1), rb = mdj_clock_render(&cb, outb, n1);
          n++;
          if (ra != rb || memcmp(outa, outb, (size_t)n1 * 4) || ca.pos != cb.pos || ca.ended != cb.ended) {
            if (!bad)
              printf("        (rate %d, interp %d, block %d)\n", r, it, b);
            bad++;
          }
        }
    CHECK(!bad, "%d renders from a flat buffer: identical (%d differ)", n, bad);
    free(t);
  }

  printf(
      "[9] a randomized sweep: windows of 64 to 24,000 frames anywhere in the track and across the ring's end, up to four pre-rolls near them, playheads near every edge, the rates above, both interpolators, blocks of 1 to 4096\n");
  {
    bad = 0;
    int n = 0;
    fr = 0;
    rnd_s = 20261122u;
    for (int it = 0; it < 1500; it++) {
      geo_t g;
      memset(&g, 0, sizeof g);
      g.cap = 64 + rnd() % (MAXCAP - 64);
      g.total = 2000 + rnd() % 120000;
      g.len = rnd() % (g.cap + 1);
      if (g.len > g.total)
        g.len = g.total;
      g.base = g.total > g.len ? rnd() % (g.total - g.len + 1) : 0;
      for (int i = 0; i < NCUE_T; i++) {
        g.cvalid[i] = rnd() % 3 != 0;
        g.clen[i] = rnd() % 5 == 0 ? rnd() % 6 : rnd() % MDJ_PCM_PREROLL;
        uint32_t near = rnd() % 2 ? g.base : g.base + g.len;
        g.cst[i] = near > 3000 ? near - 3000 + rnd() % 6000 : rnd() % 6000;
      }
      win_make(&g);
      for (int k = 0; k < 3; k++) {
        uint32_t pts[6] = {g.base,         g.base + g.len, g.cst[rnd() % NCUE_T], g.total, (g.base / g.cap + 1) * g.cap,
                           rnd() % g.total};
        int64_t p = (int64_t)pts[rnd() % 6] + (int64_t)(rnd() % 64) - 48;
        if (p < 0)
          p = rnd() % 64;
        int64_t pos = (p << 32) + (rnd() % 2 ? 0 : (((int64_t)(rnd() & 0xffff) << 16) | (rnd() & 0xffff)));
        int64_t rate = rnd() % 2 ? ((int64_t)1 << 32) : RATES[rnd() % NR];
        mdj_clock_t c = clk_make(g.total, pos, rate, (int)(rnd() % 4 != 0), (int)(rnd() % 4 == 0));
        uint32_t bl[3] = {BL_MIX[rnd() % 8], BL_MIX[rnd() % 8], 1 + rnd() % 700};
        W.seek_req = (int)(rnd() % 2);
        n++;
        if (!same(c, bl, 3, &fr)) {
          if (bad < 3)
            printf("        (%s; cap %u base %u len %u total %u pos %lld rate %lld)\n", why, g.cap, g.base, g.len,
                   g.total, (long long)pos, (long long)rate);
          bad++;
        }
      }
    }
    CHECK(!bad, "%d random renders, %llu frames: identical (%d differ)", n, (unsigned long long)fr, bad);
  }

  printf("[10] the runs are taken (each check fails without its change): a 256-frame period in the ring\n");
  {
    geo_t g = {24000, 40000, 23000, 100000, {70000, 0, 0, 0}, {2000, 0, 0, 0}, {1, 0, 0, 0}};
    win_make(&g);
    static int16_t o[4096 * 2];
#define COUNT0() (n_taps = n_taps16 = n_span = n_span1 = n_miss = 0)
    mdj_clock_t c = clk_make(100000, (int64_t)50000 << 32, (int64_t)1 << 32, 1, 0);
    COUNT0();
    ref_render(&c, o, 256);
    unsigned r16 = n_taps16, r4 = n_taps;
    c = clk_make(100000, (int64_t)50000 << 32, (int64_t)1 << 32, 1, 0);
    COUNT0();
    uint32_t got = mdj_clock_render(&c, o, 256);
    CHECK(
        got == 256 && n_span1 == 1 && n_taps16 == 0 && n_taps == 0 && n_span == 0,
        "at exactly 1.0 from a whole frame (keylock at 0 %%, plain play at 0.00 %%): one copy for the period, %u run lookup(s), %u lookups a frame (the per-frame loop: %u + %u)",
        n_span1, n_taps16 + n_taps, r16, r4);
    c = clk_make(100000, (int64_t)50000 << 32, (int64_t)1 << 32, 1, 0);
    COUNT0();
    got = mdj_clock_render(&c, o, 4096);
    CHECK(got == 4096 && n_span1 == 1 && n_taps16 + n_taps == 0,
          "the keylock's push of a sequence's input at 1.0 (4096 frames): one copy, %u lookup(s)", n_span1);
    c = clk_make(100000, (int64_t)50000 << 32, Q32(1.06), 1, 0);
    COUNT0();
    ref_render(&c, o, 256);
    r16 = n_taps16;
    c = clk_make(100000, (int64_t)50000 << 32, Q32(1.06), 1, 0);
    COUNT0();
    got = mdj_clock_render(&c, o, 256);
    CHECK(
        got == 256 && n_span == 1 && n_taps16 == 0,
        "at +6 %% (the plain path's pitch): the 16 taps from one run, %u run lookup(s), %u lookups a frame (the per-frame loop: %u)",
        n_span, n_taps16, r16);

    /* (REV; and KEYLOCK's push in it, 4,096 frames, in one piece of the ring and over its end, frame 48,000) */
    static const struct {
      double rate;
      uint32_t from, n;
      unsigned lookups;
    } BACK[4] = {{-1, 60000, 256, 1}, {-1.06, 60000, 256, 1}, {-1, 60000, 4096, 1}, {-1, 50000, 4096, 48}};

    for (int k = 0; k < 4; k++) {
      c = clk_make(100000, (int64_t)BACK[k].from << 32, Q32(BACK[k].rate), 1, 0);
      COUNT0();
      got = mdj_clock_render(&c, o, BACK[k].n);
      CHECK(got == BACK[k].n && n_span <= BACK[k].lookups && n_taps16 <= 16,
            "backwards at %.2f, %u frames from %u on: %u run lookup(s), %u lookups a frame", BACK[k].rate, BACK[k].n,
            BACK[k].from, n_span, n_taps16);
    }
    c = clk_make(100000, (int64_t)70001 << 32, (int64_t)1 << 32, 1, 0);
    W.seek_req = 0;
    COUNT0();
    got = mdj_clock_render(&c, o, 256);
    CHECK(
        got == 256 && n_span1 == 1 && n_taps + n_taps16 == 0 && W.seek_req == 1 && W.want == 70001,
        "from a cue's pre-roll at 1.0 (a hot cue outside the window): one copy, the re-centre asked at its first frame (want %u), as the per-frame path asks it",
        W.want);
#undef COUNT0
  }
  if (fails)
    return verdict();
  printf("\nALL SPAN TESTS PASSED (0 failures)\n"); /* verify.sh asks for this line */
  return 0;
}

/* the glue */
int mdj_pcm_taps(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  n_taps++;
  return mdj_pcm_taps_inline((mdj_pcm_t *)w, ip, s);
}

int mdj_pcm_taps16(struct mdj_pcm *w, uint32_t ip, const int16_t **s) {
  n_taps16++;
  return mdj_pcm_taps16_inline((mdj_pcm_t *)w, ip, s);
}

void mdj_pcm_miss_cb(struct mdj_pcm *w, uint32_t ip) {
  n_miss++;
  mdj_pcm_miss((mdj_pcm_t *)w, ip);
}

uint32_t mdj_pcm_span(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  n_span++;
  return mdj_pcm_span_inline((mdj_pcm_t *)w, ip, n, s);
}

uint32_t mdj_pcm_span1(struct mdj_pcm *w, uint32_t ip, uint32_t n, const int16_t **s) {
  n_span1++;
  return mdj_pcm_span1_inline((mdj_pcm_t *)w, ip, n, s);
}
