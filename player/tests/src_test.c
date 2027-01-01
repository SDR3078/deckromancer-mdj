/* src_test — mdj_src.h: WAV / AIFF readers against files this test writes itself (every sample
 * width, float, mono, little/big endian, AIFF-C 'sowt', WAVE_FORMAT_EXTENSIBLE), sample-accurate
 * seeks, the offline/reopen protocol; and FLAC (dr_flac) against a WAV of the same audio:
 *   src_test                      the synthetic WAV/AIFF matrix
 *   src_test A B [...]            pairs: A (FLAC, AIFF, WAV, MP3) must decode bit-exactly to B, seek
 *                                 exactly, survive an outage; a file at another rate just reports it
 * Exit code 1 when a check fails. */
#include "dj/mdj_src.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

static uint32_t xr(void) {
  static uint32_t s = 0x1234567u;
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

/* the pattern: L = (frame*37) as int16 (wraps), R = -L - 1 */
static int16_t patL(uint32_t i) {
  return (int16_t)(i * 37u);
}

static int16_t patR(uint32_t i) {
  return (int16_t)(-patL(i) - 1);
}

static void put16le(FILE *f, uint32_t v) {
  fputc(v & 255, f);
  fputc((v >> 8) & 255, f);
}

static void put32le(FILE *f, uint32_t v) {
  put16le(f, v & 0xffff);
  put16le(f, v >> 16);
}

static void put16be(FILE *f, uint32_t v) {
  fputc((v >> 8) & 255, f);
  fputc(v & 255, f);
}

static void put32be(FILE *f, uint32_t v) {
  put16be(f, v >> 16);
  put16be(f, v & 0xffff);
}

static uint32_t f32bits(double x) {
  float g = (float)x;
  uint32_t u;
  memcpy(&u, &g, 4);
  return u;
}

/* one sample of `bits` width holding the 16-bit value v (exactly representable in every width but 8) */
static void put_sample(FILE *f, int16_t v, int bits, int be, int isfloat, int aiff) {
  if (isfloat) {
    uint32_t u = f32bits(v / 32768.0);
    if (be)
      put32be(f, u);
    else
      put32le(f, u);
    return;
  }
  if (bits == 8) {
    fputc(aiff ? (uint8_t)(v >> 8) : (uint8_t)((v >> 8) + 128), f);
    return;
  }
  if (bits == 16) {
    if (be)
      put16be(f, (uint16_t)v);
    else
      put16le(f, (uint16_t)v);
    return;
  }
  if (bits == 24) {
    int32_t w = (int32_t)v << 8;
    if (be) {
      fputc((w >> 16) & 255, f);
      fputc((w >> 8) & 255, f);
      fputc(w & 255, f);
    } else {
      fputc(w & 255, f);
      fputc((w >> 8) & 255, f);
      fputc((w >> 16) & 255, f);
    }
    return;
  }
  {
    int32_t w = (int32_t)v << 16;
    if (be)
      put32be(f, (uint32_t)w);
    else
      put32le(f, (uint32_t)w);
  }
}

static void write_wav(const char *path, uint32_t frames, int ch, int bits, int isfloat, int extensible, uint32_t rate) {
  FILE *f = fopen(path, "wb");
  int bps = bits / 8;
  uint32_t data = frames * ch * bps;
  int fmtlen = extensible ? 40 : 16;
  fwrite("RIFF", 1, 4, f);
  put32le(f, 4 + 8 + fmtlen + 8 + 6 + 8 + data);
  fwrite("WAVE", 1, 4, f);
  fwrite("fmt ", 1, 4, f);
  put32le(f, fmtlen);
  put16le(f, extensible ? 0xfffe : (isfloat ? 3 : 1));
  put16le(f, ch);
  put32le(f, rate);
  put32le(f, rate * ch * bps);
  put16le(f, ch * bps);
  put16le(f, bits);
  if (extensible) {
    put16le(f, 22);
    put16le(f, bits);
    put32le(f, ch == 2 ? 3 : 4);
    put16le(f, isfloat ? 3 : 1);
    fwrite("\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 1, 14, f);
  }
  /* an odd-sized chunk in the way, padded */
  fwrite("LIST", 1, 4, f);
  put32le(f, 5);
  fwrite("INFOx\0", 1, 6, f);
  fwrite("data", 1, 4, f);
  put32le(f, data);
  for (uint32_t i = 0; i < frames; i++) {
    put_sample(f, patL(i), bits, 0, isfloat, 0);
    if (ch == 2)
      put_sample(f, patR(i), bits, 0, isfloat, 0);
  }
  fclose(f);
}

static void write_aiff(const char *path, uint32_t frames, int ch, int bits, int sowt, uint32_t rate) {
  FILE *f = fopen(path, "wb");
  int bps = bits / 8;
  uint32_t data = frames * ch * bps;
  int aifc = sowt;
  int commlen = aifc ? 22 + 2 : 18;
  fwrite("FORM", 1, 4, f);
  put32be(f, 4 + 8 + commlen + 8 + 8 + data + (aifc ? 12 : 0));
  fwrite(aifc ? "AIFC" : "AIFF", 1, 4, f);
  if (aifc) {
    fwrite("FVER", 1, 4, f);
    put32be(f, 4);
    put32be(f, 0xA2805140u);
  }
  fwrite("COMM", 1, 4, f);
  put32be(f, commlen);
  put16be(f, ch);
  put32be(f, frames);
  put16be(f, bits);
  { /* 80-bit float sample rate */
    int e = 0;
    uint32_t r = rate;
    while ((r >> e) > 1)
      e++;
    uint64_t mant = (uint64_t)rate << (63 - e);
    put16be(f, 16383 + e);
    put32be(f, (uint32_t)(mant >> 32));
    put32be(f, (uint32_t)mant);
  }
  if (aifc) {
    fwrite(sowt ? "sowt" : "NONE", 1, 4, f);
    put16be(f, 0);
  }
  fwrite("SSND", 1, 4, f);
  put32be(f, 8 + data);
  put32be(f, 0);
  put32be(f, 0);
  for (uint32_t i = 0; i < frames; i++) {
    put_sample(f, patL(i), bits, !sowt, 0, 1);
    if (ch == 2)
      put_sample(f, patR(i), bits, !sowt, 0, 1);
  }
  fclose(f);
}

static int same(int16_t got, int16_t want, int bits) {
  if (bits == 8)
    return (got >> 8) == (want >> 8) && (got & 255) == 0;
  return got == want;
}

static void check_file(const char *path, uint32_t frames, int ch, int bits, uint32_t rate, int kind,
                       const char *label) {
  mdj_src_t s;
  int r = mdj_src_open(&s, path, MDJ_MP3_TRIM_REKORDBOX);
  CHECK(r == 0 && s.kind == kind && s.rate == rate && s.channels == (uint32_t)ch && s.total == (int64_t)frames &&
            s.bits == bits,
        "%s: open -> %s %u Hz %u ch %d-bit %lld frames", label, mdj_src_name(s.kind), s.rate, s.channels, s.bits,
        (long long)s.total);
  if (r)
    return;
  int16_t *buf = malloc((size_t)frames * 4 + 16);
  uint32_t n = 0;
  while (n < frames) {
    uint32_t g = mdj_src_decode(&s, buf + n * 2, frames - n + 7);
    if (!g)
      break;
    n += g;
  }
  int bad = 0;
  for (uint32_t i = 0; i < n && bad < 3; i++) {
    int16_t wl = patL(i), wr = ch == 2 ? patR(i) : patL(i);
    if (!same(buf[i * 2], wl, bits) || !same(buf[i * 2 + 1], wr, bits)) {
      if (!bad)
        printf("        first bad frame %u: got %d,%d want %d,%d\n", i, buf[i * 2], buf[i * 2 + 1], wl, wr);
      bad++;
    }
  }
  CHECK(n == frames && !bad, "%s: full decode %u frames, %s", label, n,
        bits == 8 ? "8-bit values match in their top byte" : "bit-exact");
  int seekbad = 0;
  for (int t = 0; t < 200; t++) {
    uint32_t at = t < 3 ? (uint32_t[]){0, 1, frames - 1}[t] : xr() % frames;
    mdj_src_seek(&s, at);
    int16_t v[2 * 4];
    uint32_t g = mdj_src_decode(&s, v, 4);
    if (g < 1 || !same(v[0], patL(at), bits))
      seekbad++;
  }
  CHECK(!seekbad, "%s: 200 random seeks land on the exact frame", label);
  /* offline: reads fail at once and flag io_error, nothing is mistaken for the end; reopen resumes where it was */
  mdj_src_seek(&s, frames / 2);
  int16_t v[2 * 16];
  mdj_src_decode(&s, v, 8);
  int64_t at = s.pos;
  mdj_src_offline(&s, 1);
  uint32_t g = mdj_src_decode(&s, v, 8);
  CHECK(g == 0 && s.io_error && s.pos == at, "%s: offline -> decode 0 with io_error, position kept", label);
  CHECK(mdj_src_reopen(&s, path) == 0 && mdj_src_decode(&s, v, 8) == 8 && same(v[0], patL((uint32_t)at), bits) &&
            !s.io_error,
        "%s: reopen -> continues at frame %lld bit-exact", label, (long long)at);
  free(buf);
  mdj_src_close(&s);
}

int main(int argc, char **argv) {
  if (argc > 1) {
    for (int a = 1; a + 1 < argc; a += 2) {
      const char *fl = argv[a], *wv = argv[a + 1];
      mdj_src_t F, Wv;
      printf("[pair] %s vs %s\n", fl, wv);
      if (mdj_src_open(&F, fl, 0) || mdj_src_open(&Wv, wv, 0)) {
        CHECK(0, "open %s / %s", fl, wv);
        continue;
      }
      CHECK(F.kind != MDJ_SRC_NONE, "%s: %s %u Hz %u ch %d-bit, %lld frames", fl, mdj_src_name(F.kind), F.rate,
            F.channels, F.bits, (long long)F.total);
      if (F.rate != Wv.rate) {
        printf("        (rate differs from the WAV: header check only)\n");
        mdj_src_close(&F);
        mdj_src_close(&Wv);
        continue;
      }
      CHECK(F.total == Wv.total, "same length as the WAV (%lld)", (long long)Wv.total);
      uint32_t N = (uint32_t)Wv.total;
      int16_t *ref = malloc((size_t)N * 4 + 16), *got = malloc((size_t)N * 4 + 16);
      uint32_t nr = 0, ng = 0;
      while (nr < N) {
        uint32_t g = mdj_src_decode(&Wv, ref + nr * 2, N - nr);
        if (!g)
          break;
        nr += g;
      }
      while (ng < N) {
        uint32_t g = mdj_src_decode(&F, got + ng * 2, 1152 * 3);
        if (!g)
          break;
        ng += g;
      }
      CHECK(nr == N && ng == N && !memcmp(ref, got, (size_t)N * 4), "full decode bit-exact against the WAV (%u frames)",
            ng);
      int seekbad = 0;
      for (int t = 0; t < 300; t++) {
        uint32_t at = t < 4 ? (uint32_t[]){0, 1, 4095, 4096}[t] : xr() % (N - 2048);
        mdj_src_seek(&F, at);
        int16_t v[2048 * 2];
        uint32_t g = mdj_src_decode(&F, v, 2048);
        if (g != 2048 || memcmp(v, ref + at * 2, 2048 * 4)) {
          if (seekbad < 2)
            printf("        seek %u: got %u frames, first %d,%d want %d,%d\n", at, g, v[0], v[1], ref[at * 2],
                   ref[at * 2 + 1]);
          seekbad++;
        }
      }
      if (F.kind == MDJ_SRC_FLAC) {
        uint32_t r0 = F.flac.reads, b0 = F.flac.read_bytes;
        for (int t = 0; t < 50; t++) {
          mdj_src_seek(&F, xr() % (N - 2048));
          int16_t v[2048 * 2];
          mdj_src_decode(&F, v, 2048);
        }
        printf("        FLAC seek cost: %.1f reads / %.0f KB per random seek+2048 frames (%d probe points learned)\n",
               (F.flac.reads - r0) / 50.0, (F.flac.read_bytes - b0) / 50.0 / 1024, F.flac.npt);
      }
      CHECK(!seekbad, "300 random seeks: 2048 frames each, bit-exact (no seek table needed)");
      mdj_src_seek(&F, N / 3);
      int16_t v[2 * 16];
      mdj_src_decode(&F, v, 8);
      int64_t at = F.pos;
      mdj_src_offline(&F, 1);
      uint32_t g = mdj_src_decode(&F, v, 8);
      CHECK(g == 0 && F.io_error && F.pos == at, "offline -> decode 0 with io_error, position kept");
      int16_t *big = malloc(16384 * 4);
      int ok = mdj_src_reopen(&F, fl) == 0 && mdj_src_decode(&F, big, 16384) == 16384 &&
               !memcmp(big, ref + at * 2, 16384 * 4) && !F.io_error;
      free(big);
      CHECK(ok, "reopen -> continues at frame %lld, the next 16384 frames (several FLAC frames) bit-exact",
            (long long)at);
      free(ref);
      free(got);
      mdj_src_close(&F);
      mdj_src_close(&Wv);
    }
    if (fails)
      return verdict();
    printf("\nSRC PAIR TESTS PASSED (%d/%d)\n", oks, oks); /* verify.sh asks for this line, and for the last one */
    return 0;
  }
  const char *T = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
  char p[512];
  uint32_t N = 44100 * 3 + 1234;
  printf("[WAV]\n");

  struct {
    int ch, bits, isfloat, ext;
    uint32_t rate;
    const char *label;
  } wv[] = {{2, 16, 0, 0, 44100, "stereo 16-bit"},
            {1, 16, 0, 0, 44100, "mono 16-bit"},
            {2, 24, 0, 0, 48000, "stereo 24-bit 48 kHz"},
            {2, 32, 0, 0, 44100, "stereo 32-bit"},
            {2, 8, 0, 0, 22050, "stereo 8-bit unsigned"},
            {2, 32, 1, 0, 44100, "stereo float32"},
            {2, 24, 0, 1, 96000, "EXTENSIBLE 24-bit 96 kHz"},
            {1, 32, 1, 1, 44100, "EXTENSIBLE mono float32"}};

  for (size_t i = 0; i < sizeof wv / sizeof wv[0]; i++) {
    snprintf(p, sizeof p, "%s/src_%zu.wav", T, i);
    write_wav(p, N, wv[i].ch, wv[i].bits, wv[i].isfloat, wv[i].ext, wv[i].rate);
    check_file(p, N, wv[i].ch, wv[i].bits, wv[i].rate, MDJ_SRC_WAV, wv[i].label);
    remove(p);
  }
  printf("[AIFF]\n");

  struct {
    int ch, bits, sowt;
    uint32_t rate;
    const char *label;
  } af[] = {{2, 16, 0, 44100, "stereo 16-bit"},      {2, 24, 0, 44100, "stereo 24-bit"},
            {1, 16, 0, 48000, "mono 16-bit 48 kHz"}, {2, 8, 0, 44100, "stereo 8-bit signed"},
            {2, 16, 1, 44100, "AIFF-C sowt 16-bit"}, {2, 32, 0, 44100, "stereo 32-bit"}};

  for (size_t i = 0; i < sizeof af / sizeof af[0]; i++) {
    snprintf(p, sizeof p, "%s/src_%zu.aiff", T, i);
    write_aiff(p, N, af[i].ch, af[i].bits, af[i].sowt, af[i].rate);
    check_file(p, N, af[i].ch, af[i].bits, af[i].rate, MDJ_SRC_AIFF, af[i].label);
    remove(p);
  }
  printf("[misc]\n");
  CHECK(mdj_src_unsupported_ext("/Contents/x/y.m4a") && mdj_src_unsupported_ext("a.AAC") &&
            !mdj_src_unsupported_ext("a.flac") && !mdj_src_unsupported_ext("a.mp3") &&
            !mdj_src_unsupported_ext("noext"),
        "AAC containers are recognised as unsupported, the rest is not");
  CHECK(src_f32_to_s16(f32bits(0.5)) == 16384 && src_f32_to_s16(f32bits(-0.5)) == -16384 &&
            src_f32_to_s16(f32bits(1.5)) == 32767 && src_f32_to_s16(f32bits(-2.0)) == -32768 &&
            src_f32_to_s16(f32bits(0.0)) == 0 && src_f32_to_s16(f32bits(1.0 / 32768)) == 1,
        "float32 -> s16 in integers: 0.5, -0.5, clamps, 0, 1 LSB");
  {
    mdj_src_t s;
    snprintf(p, sizeof p, "%s/src_bad.wav", T);
    FILE *f = fopen(p, "wb");
    fwrite("RIFF\x10\0\0\0WAVEjunk", 1, 16, f);
    fclose(f);
    CHECK(mdj_src_open(&s, p, 0) != 0, "a WAV without fmt/data is refused");
    remove(p);
  }
  /* an ID3v2 tag in front of a WAV and an AIFF (taggers and content-credential tools do this): skipped, everything else
   * as before */
  for (int k = 0; k < 2; k++) {
    char q[512];
    snprintf(q, sizeof q, "%s/src_plain.%s", T, k ? "aiff" : "wav");
    if (k)
      write_aiff(q, N, 2, 16, 0, 44100);
    else
      write_wav(q, N, 2, 16, 0, 0, 44100);
    snprintf(p, sizeof p, "%s/src_id3.%s", T, k ? "aiff" : "wav");
    FILE *o = fopen(p, "wb");
    uint8_t id3[10] = {'I', 'D', '3', 4, 0, 0, 0, 0, 0, 90};
    fwrite(id3, 1, 10, o);
    for (int i = 0; i < 90; i++)
      fputc(i, o);
    FILE *i = fopen(q, "rb");
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof b, i)) > 0)
      fwrite(b, 1, n, o);
    fclose(i);
    fclose(o);
    check_file(p, N, 2, 16, 44100, k ? MDJ_SRC_AIFF : MDJ_SRC_WAV,
               k ? "AIFF behind an ID3v2 tag" : "WAV behind an ID3v2 tag");
    remove(p);
    remove(q);
  }
  printf("[rate cap] (Addendum 54)\n");
  {
    struct {
      uint32_t rate;
      int aiff, ok;
      const char *label;
    } rc[] = {{192000, 0, 1, "a 192 kHz WAV plays"},
              {176400, 1, 1, "a 176.4 kHz AIFF plays"},
              {384000, 0, 0, "a 384 kHz WAV is refused"},
              {352800, 1, 0, "a 352.8 kHz AIFF is refused"},
              {4000000000u, 0, 0, "a WAV whose rate field says 4 GHz (a damaged header) is refused"}};

    for (size_t i = 0; i < sizeof rc / sizeof rc[0]; i++) {
      snprintf(p, sizeof p, "%s/src_rate%zu.%s", T, i, rc[i].aiff ? "aiff" : "wav");
      if (rc[i].aiff)
        write_aiff(p, 4096, 2, 16, 0, rc[i].rate);
      else
        write_wav(p, 4096, 2, 16, 0, 0, rc[i].rate);
      mdj_src_t s;
      int r = mdj_src_open(&s, p, 0);
      uint32_t ro = mdj_src_rate_of(p);
      CHECK(rc[i].ok ? (r == 0 && s.rate == rc[i].rate) : (r == MDJ_SRC_ERR_RATE), "%s (open %d, mdj_src_rate_of %u)",
            rc[i].label, r, ro);
      CHECK(ro == rc[i].rate, "mdj_src_rate_of reads %u Hz from the header without keeping the file", rc[i].rate);
      if (!r)
        mdj_src_close(&s);
      remove(p);
    }
    FILE *m = fopen("tests/testdata/synth_caseA.mp3", "rb");
    if (m) {
      fclose(m);
      CHECK(mdj_src_rate_of("tests/testdata/synth_caseA.mp3") == 0,
            "mdj_src_rate_of: 0 for an MP3 (its rates stop at 48 kHz)");
    } else
      printf("        (run from player/: tests/testdata/synth_caseA.mp3 not found, the MP3 case not checked)\n");
  }
  printf("[mp3 index] (Addendum 54)\n");
  {
    /* a 320 kbps first frame, then 9213 frames at 32 kbps: the index starts at the estimate from the first frame (~900
     * entries + slack), must grow three times and end trimmed to the frames found, every offset right. 9214 frames: the
     * trimmed array (36,856 B) plus the allocator's 8-byte header ends exactly on a page under the ARM build's
     * allocator, so reading one entry past it (a seek to the very end did, review finding 1) faults there — the ARM leg
     * of this test would crash */
    snprintf(p, sizeof p, "%s/src_idx.mp3", T);
    FILE *f = fopen(p, "wb");
    uint8_t z[1100];
    memset(z, 0, sizeof z);
    /* MPEG-1 Layer III, 44.1 kHz, no padding: 1044 and 104 bytes */
    uint8_t h320[4] = {0xff, 0xfb, 0xe0, 0x00}, h32[4] = {0xff, 0xfb, 0x10, 0x00};
    fwrite(h320, 1, 4, f);
    fwrite(z, 1, 1040, f);
    for (int i = 0; i < 9213; i++) {
      fwrite(h32, 1, 4, f);
      fwrite(z, 1, 100, f);
    }
    fclose(f);
    mdj_mp3_t m;
    int r = mdj_mp3_open(&m, p, MDJ_MP3_TRIM_RAW);
    int off_ok = r == 0 && m.nframes == 9214 && m.index[0] == 0;
    if (off_ok)
      for (uint32_t k = 1; k < m.nframes; k++)
        if (m.index[k] != 1044 + (k - 1) * 104) {
          off_ok = 0;
          break;
        }
    CHECK(
        r == 0 && m.nframes == 9214 && m.index_cap == m.nframes,
        "VBR without a frame count: grown past the first estimate and trimmed (%u frames, %u entries allocated; the old size was file/24 = %ld)",
        m.nframes, m.index_cap, (long)(m.file_len / 24 + 16));
    CHECK(off_ok, "every one of the 9214 offsets is right after the growth");
    if (!r) {
      int16_t v[64];
      int ok = mdj_mp3_seek(&m, m.total) == 0 && mdj_mp3_decode(&m, v, 32) == 0 && mdj_mp3_seek(&m, m.total - 1) == 0;
      CHECK(ok, "a seek to the very end (frame index == nframes) and one before it: no read past the trimmed index");
      mdj_mp3_close(&m);
    }
    remove(p);
    /* a damaged Xing frame count (0x7fffffff) on a CBR file: ignored, the first block is sized from the span (review
     * finding 4) */
    snprintf(p, sizeof p, "%s/src_xing.mp3", T);
    f = fopen(p, "wb");
    /* 128 kbps: 417 B */
    uint8_t xf[417];
    memset(xf, 0, sizeof xf);
    xf[0] = 0xff;
    xf[1] = 0xfb;
    xf[2] = 0x90;
    xf[3] = 0x00;
    memcpy(xf + 4 + 32, "Xing", 4);
    /* flags: frames; count 0x7fffffff */
    xf[4 + 32 + 7] = 1;
    xf[4 + 32 + 8] = 0x7f;
    xf[4 + 32 + 9] = 0xff;
    xf[4 + 32 + 10] = 0xff;
    xf[4 + 32 + 11] = 0xff;
    fwrite(xf, 1, sizeof xf, f);
    memset(xf + 4, 0, sizeof xf - 4);
    for (int i = 0; i < 3000; i++)
      fwrite(xf, 1, sizeof xf, f);
    fclose(f);
    r = mdj_mp3_open(&m, p, MDJ_MP3_TRIM_REKORDBOX);
    CHECK(
        r == 0 && m.has_xing && m.nframes == 3000 && m.index_cap == m.nframes && m.index_cap0 < 3000 * 2,
        "a Xing count of 0x7fffffff on 3000 frames behind the Xing frame: the first block %u entries (the span decides; the worst case would be %ld), %u at the end",
        r ? 0 : m.index_cap0, (long)(m.file_len / 24 + 16), r ? 0 : m.index_cap);
    if (!r)
      mdj_mp3_close(&m);
    remove(p);
    const char *tf[] = {"tests/testdata/synth_caseD_lame.mp3", "tests/testdata/synth_caseA.mp3"};
    for (int i = 0; i < 2; i++) {
      if (mdj_mp3_open(&m, tf[i], MDJ_MP3_TRIM_REKORDBOX)) {
        printf("        (%s not found: run from player/)\n", tf[i]);
        continue;
      }
      CHECK(m.index_cap == m.nframes && (uint64_t)m.index_cap * 4 <= (uint64_t)m.file_len / 64,
            "%s (%s): %u entries for %u frames, %u bytes of index for a %ld-byte file (was %ld)", tf[i] + 15,
            i ? "no Xing: estimated from the first frame" : "the Xing frame count", m.index_cap, m.nframes,
            m.index_cap * 4, (long)m.file_len, (long)(m.file_len / 24 + 16) * 4);
      int16_t v[64];
      CHECK(mdj_mp3_seek(&m, m.total) == 0 && mdj_mp3_decode(&m, v, 32) == 0,
            "%s: a seek to the very end decodes nothing and reads nothing past the index", tf[i] + 15);
      mdj_mp3_close(&m);
    }
  }
  if (fails)
    return verdict();
  printf("\nALL SRC TESTS PASSED (%d/%d)\n", oks, oks);
  return 0;
}
