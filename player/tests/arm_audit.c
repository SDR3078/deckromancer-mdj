/* arm_audit.c — compile-only translation unit that pulls in every hot header and references the
 * per-sample / per-pixel paths, so verify.sh can list the __aeabi_* helpers the HEADERS need
 * (no test-code printf doubles). Expect integer division helpers only, no soft-float. */
#include "dj/mdj_deck.h"
#include "dj/mdj_wave.h"
#include "dj/mdj_cues.h"
#include "dj/mdj_anlz.h"
#include "dj/mdj_library.h"
#include "common/mdj_input.h"
#include "common/mdj_jogring.h"
#include "common/mdj_jpeg.h"
#include "dj/mdj_art.h"

void arm_audit_entry(mdj_deck_t *d, int16_t *out, uint32_t n, mdj_fb_t *f, const mdj_wave_t *w, const uint8_t *buf,
                     long len, mdj_input_t *in, mdj_jog_t *j, uint16_t *tile) {
  d->clk.interp = 1;
  mdj_deck_render(d, out, n);
  d->clk.interp = 0;
  mdj_deck_render(d, out, n);
  mdj_jog_update(j, d->clk.pos >> 32, 44100, d->cue, 1, 1, 0);
  {
    uint8_t *rgb;
    int w2, h2;
    if (mdj_jpeg_decode(buf, len, &rgb, &w2, &h2) == 0) {
      mdj_img_scale_565(rgb, w2, h2, tile, 40, 40, 40);
      free(rgb);
    }
  }
  mdj_jog(d, 3, 2000, 1);
  mdj_jog_apply(d, 512);
  mdj_hot_press(d, 0, 0);
  mdj_mem_call(d, 1);
  mdj_auto_loop(d, 4);
  mdj_slip_exit(d);
  mdj_wave_draw_detail(f, w, 0, 0, 480, 110, d->clk.pos >> 32, 44100, 6000, 0, 0, 0);
  mdj_wave_draw_overview(f, w, 0, 0, 480, 40, 1, 2, 0, MDJ_NOCUE, MDJ_NOCUE);
  mdj_cues_t C = {0};
  mdj_cues_load(&C, buf, len);
  mdj_grid_t g;
  mdj_grid_load(&g, buf, len, 44100);
  mdj_input_decode(buf, in);
  mdj_fb_print(f, &MDJ_F_SMALL, 0, 0, "x", 0, 0);
}
