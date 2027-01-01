/* seen.h — is this text on the screen? (release A64; FINDINGS Addendum 102 §5) For the tests that include the player
 * whole (after src/mdj_player.c).
 *
 * A message in the log is not a message the DJ sees. So a frame is drawn as the player draws it (app_draw), and the
 * place where the text should stand is compared, pixel by pixel, with the same text drawn alone and in full: a line cut
 * off at the edge, another line over it, or none at all fails. */
#ifndef SEEN_H
#define SEEN_H

/* a picture in memory */
static mdj_fb_t *seen_fb(void) {
  mdj_fb_t *f = calloc(1, sizeof *f);
  f->w = 480;
  f->h = 272;
  f->bpp = 16;
  f->stride = 960;
  f->pages = 1;
  f->fd = -1;
  f->len = 480 * 272 * 2;
  f->mem = calloc(f->len, 1);
  return f;
}

static uint16_t seen_px(const mdj_fb_t *f, int x, int y) {
  return ((const uint16_t *)(const void *)f->mem)[y * 480 + x];
}

/* text alone, drawn in full in font F at (x, y) on a ground of one colour */
static mdj_fb_t *seen_alone(const mdj_font_t *F, int x, int y, const char *text, uint16_t ink, uint16_t ground) {
  mdj_fb_t *f = seen_fb();
  mdj_fb_clear(f, ground);
  mdj_fb_print(f, F, x, y, text, ink, 0);
  return f;
}

/* 1 when the player's frame f shows it, whole: every pixel of the w x h at (x0, y0) as in the text alone, and what the
 * text has outside that */
static int seen_in(const mdj_fb_t *f, const mdj_font_t *F, int x, int y, const char *text, uint16_t ink,
                   uint16_t ground, int x0, int y0, int w, int h) {
  mdj_fb_t *t = seen_alone(F, x, y, text, ink, ground);
  int same = 1, some = 0;
  for (int py = 0; py < 272; py++)
    for (int px = 0; px < 480; px++) {
      const int in = px >= x0 && px < x0 + w && py >= y0 && py < y0 + h,
                is = seen_px(t, px, py) == ink && ink != ground;
      if (in && seen_px(f, px, py) != seen_px(t, px, py))
        same = 0;
      /* (cut off there) */
      if (!in && is && seen_px(f, px, py) != ink)
        same = 0;
      some += is;
    }
  free(t->mem);
  free(t);
  return same && some > 20;
}

/* the player's message (app_toast) as it stands now, on the screen shown: 1 when this text is there, whole. The deck's
 * screen has its own line for it; the others show it over their top bar, LOADING and the empty deck at the height of
 * the deck's line */
static int seen_message(app_t *a, const char *text) {
  mdj_fb_t *f = seen_fb();
  app_draw(a, f);
  const uint16_t ink = mdj_rgb565(255, 220, 80);
  int r;
  if (a->ui.screen != SCREEN_BROWSE && a->dk.deck)
    r = seen_in(f, &MDJ_F_SMALL, 6, 207, text, ink, 0, 0, 206, 244, 12);
  else {
    const int y = a->ui.screen == SCREEN_BROWSE ? 0 : 206;
    r = seen_in(f, &MDJ_F_MED, 6, y, text, ink, 0, 0, y, 480, 16);
  }
  free(f->mem);
  free(f);
  return r;
}
#endif
