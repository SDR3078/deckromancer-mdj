/* mad_layers_test.c — libmad as the player builds it decodes Layer III only (src/mp3/frame.c, synth.c: MODIFIED for the
 * MDJ player): a Layer I and a Layer II frame are refused (MAD_ERROR_BADLAYER) and a free-format Layer III frame too
 * (MAD_ERROR_LOSTSYNC), each recoverable, so mdj_mp3_decode_frame would play a frame of silence;
 * MAD_OPTION_HALFSAMPLERATE no longer halves the synthesis, a frame's duration is not calculated; and, as before the
 * change, mdj_mp3_open refuses a Layer II file and a free-format one (mdj_mp3_hdr), so the player never hands libmad
 * such a frame. Checks 1-3, 5 and 6 fail on the unmodified libmad.
 *   mad_layers_test DIR   (DIR: where it may write its two small files) -> "ALL MAD LAYER TESTS PASSED" */
#include "dj/mdj_mp3.h"
#include <stdio.h>
#include <string.h>
#include "check.h"

static unsigned char buf[8192];

/* one frame header at buf[at] */
static void hdr(int at, unsigned char b1, unsigned char b2) {
  buf[at] = 0xff;
  buf[at + 1] = b1;
  buf[at + 2] = b2;
  buf[at + 3] = 0x00;
}

static int dur_zero;

static int dec(int *err, int options, unsigned *pcmlen) {
  struct mad_stream st;
  struct mad_frame fr;
  struct mad_synth sy;
  mad_stream_init(&st);
  mad_frame_init(&fr);
  mad_synth_init(&sy);
  st.options = options;
  mad_stream_buffer(&st, buf, sizeof buf);
  int r = mad_frame_decode(&fr, &st);
  *err = st.error;
  dur_zero = fr.header.duration.seconds == 0 && fr.header.duration.fraction == 0;
  if (r == 0 && pcmlen) {
    mad_synth_frame(&sy, &fr);
    *pcmlen = sy.pcm.length;
  }
  mad_synth_finish(&sy);
  mad_frame_finish(&fr);
  mad_stream_finish(&st);
  return r;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : ".";
  int err;
  unsigned len = 0;
  /* MPEG-1 Layer II, 128 kbps, 44.1 kHz, no CRC */
  memset(buf, 0, sizeof buf);
  hdr(0, 0xfd, 0x80);
  CHECK(dec(&err, 0, 0) == -1 && err == MAD_ERROR_BADLAYER && MAD_RECOVERABLE(err),
        "a Layer II frame is refused, recoverably (BADLAYER)");
  /* MPEG-1 Layer I, 128 kbps */
  memset(buf, 0, sizeof buf);
  hdr(0, 0xff, 0x40);
  CHECK(dec(&err, 0, 0) == -1 && err == MAD_ERROR_BADLAYER && MAD_RECOVERABLE(err),
        "a Layer I frame is refused, recoverably (BADLAYER)");
  /* free-format Layer III frames 417 B apart (128 kbps) */
  memset(buf, 0, sizeof buf);
  hdr(0, 0xfb, 0x00);
  hdr(417, 0xfb, 0x00);
  hdr(834, 0xfb, 0x00);
  CHECK(dec(&err, 0, 0) == -1 && err == MAD_ERROR_LOSTSYNC && MAD_RECOVERABLE(err),
        "a free-format Layer III frame is refused, recoverably (LOSTSYNC)");
  /* MPEG-1 Layer III, 128 kbps, silent */
  memset(buf, 0, sizeof buf);
  hdr(0, 0xfb, 0x90);
  hdr(417, 0xfb, 0x90);
  CHECK(dec(&err, 0, &len) == 0 && len == 1152, "a Layer III frame decodes: 1152 samples");
  CHECK(dur_zero, "its duration is not calculated (header.duration stays mad_timer_zero: nothing reads it)");
  CHECK(dec(&err, MAD_OPTION_HALFSAMPLERATE, &len) == 0 && len == 1152,
        "MAD_OPTION_HALFSAMPLERATE is not supported: still 1152 samples");
  /* the player's own reader refuses such files at open, as it did before (the first header it takes is a Layer III
   * one) */
  char p[512];
  mdj_mp3_t m;
  FILE *f;
  snprintf(p, sizeof p, "%s/mad_layers_l2.mp3", dir);
  f = fopen(p, "wb");
  for (int i = 0; i < 40; i++) {
    memset(buf, 0, sizeof buf);
    hdr(0, 0xfd, 0x80);
    fwrite(buf, 1, 417, f);
  }
  fclose(f);
  CHECK(mdj_mp3_open(&m, p, 0) != 0, "mdj_mp3_open refuses a Layer II file");
  snprintf(p, sizeof p, "%s/mad_layers_ff.mp3", dir);
  f = fopen(p, "wb");
  for (int i = 0; i < 40; i++) {
    memset(buf, 0, sizeof buf);
    hdr(0, 0xfb, 0x00);
    fwrite(buf, 1, 417, f);
  }
  fclose(f);
  CHECK(mdj_mp3_open(&m, p, 0) != 0, "mdj_mp3_open refuses a free-format file");
  if (fails)
    return verdict();
  printf("ALL MAD LAYER TESTS PASSED\n"); /* verify.sh asks for this line */
  return 0;
}
