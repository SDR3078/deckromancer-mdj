/* ui_test — renders deck + browse screens from a real ANLZ .EXT/.DAT + export.pdb into PPM (fake 480x272 RGB565 fb —
 * the MDJ panel, Addendum 19). Host validation of mdj_wave.h + mdj_library.h; also builds for ARMv5. */
#include "dj/mdj_wave.h"
#include "dj/mdj_library.h"
#include "dj/mdj_engine.h"
#include "dj/mdj_cues.h"
#include "dj/mdj_anlz.h"
#include "dj/mdj_ui.h"
#include "only_tests.h"
#include <stdio.h>

/* fake fb: create mdj_fb_t pointing at malloc'd RGB565 */
static void fb_fake(mdj_fb_t *f, int w, int h) {
  memset(f, 0, sizeof *f);
  f->w = w;
  f->h = h;
  f->bpp = 16;
  f->stride = w * 2;
  f->pages = 1;
  f->len = w * h * 2;
  f->mem = calloc(f->len, 1);
  f->fd = -1;
}

static void fb_dump(mdj_fb_t *f, const char *fn) {
  FILE *o = fopen(fn, "wb");
  fprintf(o, "P6\n%d %d\n255\n", f->w, f->h);
  for (int y = 0; y < f->h; y++)
    for (int x = 0; x < f->w; x++) {
      uint16_t c = ((uint16_t *)(f->mem + y * f->stride))[x];
      uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 31) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3)};
      fwrite(rgb, 1, 3, o);
    }
  fclose(o);
}

static uint8_t *slurp(const char *p, long *n) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = malloc(*n);
  fread(d, 1, *n, f);
  fclose(f);
  return d;
}

/* PPTH: the track's audio path (UTF-16BE) inside the ANLZ file — used to find the track row in
 * export.pdb (the real player goes the other way: pdb row -> analyze_path -> ANLZ file). */
static const mdj_track_t *lib_find_path(const mdj_lib_t *L, const char *path) {
  for (uint32_t i = 0; i < L->n; i++)
    if (!strcmp(L->t[i].path, path))
      return &L->t[i];
  return 0;
}

static const char *lib_name(const mdj_name_t *a, uint32_t n, uint32_t id) {
  for (uint32_t i = 0; i < n; i++)
    if (a[i].id == id)
      return a[i].name;
  return "";
}

int main(int argc, char **argv) {
  if (argc < 5) {
    fprintf(
        stderr,
        "usage: ui_test ANLZ.EXT ANLZ.DAT export.pdb DECK.ppm [BROWSE.ppm]   (it writes those, and browse_playlists.ppm and browse_playlist.ppm beside DECK.ppm)\n");
    return 1;
  }
  const char *deck_out = argv[4];
  const char *browse_out = argc > 5 ? argv[5] : NULL;
  long n;
  uint8_t *ext = slurp(argv[1], &n);
  mdj_wave_t w = {0};
  if (mdj_wave_load(&w, ext, n) < 0) {
    printf("wave load failed\n");
    return 1;
  }
  {
    const char *x2 = getenv("X2EX");
    if (x2) {
      long n2;
      uint8_t *d2 = slurp(x2, &n2);
      if (d2) {
        int r = mdj_wave_load3(&w, d2, n2);
        uint16_t gain[3];
        mdj_wave_gains(d2, n2, gain);
        printf("3-band waveform %s: %s (%u entries, PWVC %u/%u/%u)\n", x2, r == 0 ? "loaded" : "FAILED", w.b3_n,
               gain[0], gain[1], gain[2]);
        free(d2);
      }
    }
    const char *wm = getenv("WAVE");
    w.mode = wm ? atoi(wm) : 0;
  }
  printf("wave: %u detail entries (%s), overview ready\n", w.det_n, w.det_is_colour ? "COLOUR PWV5" : "mono PWV3");
  /* grid for beat ticks from the .DAT */
  long n2;
  uint8_t *dat = slurp(argv[2], &n2);
  mdj_grid_t G;
  int ng = mdj_grid_load(&G, dat, n2, 44100);
  if (ng < 0)
    ng = 0;
  uint32_t *bf = malloc((ng + 1) * 4);
  uint8_t *bn = malloc(ng + 1);
  uint32_t nb = (uint32_t)ng;
  for (int i = 0; i < ng; i++) {
    bf[i] = G.b[i].frame;
    bn[i] = G.b[i].beat;
  }
  printf("grid: %u beats\n", nb);
  /* cues: PCO2 from the .EXT (colours, loop beats), PCOB from the .DAT as fallback */
  mdj_cues_t C = {0};
  mdj_cues_load(&C, ext, n);
  mdj_cues_load(&C, dat, n2);
  mdj_marker_t mk[MDJ_CUES_MAX];
  int nmk = 0;
  uint32_t first_hot = 0;
  for (int i = 0; i < C.n; i++) {
    const mdj_cue_t *c = &C.c[i];
    mdj_marker_t *m = &mk[nmk++];
    m->frame = (uint32_t)((uint64_t)c->time_ms * 44100 / 1000);
    m->out = (c->type == 2 && c->loop_ms > c->time_ms) ? (uint32_t)((uint64_t)c->loop_ms * 44100 / 1000) : MDJ_NOCUE;
    mdj_cue_rgb(c, &m->r, &m->g, &m->b);
    m->label = c->hot ? (char)('A' + c->hot - 1) : 0;
    printf("cue: %s%c %s %u ms%s%u ms  rgb %02x%02x%02x  %u beats  '%s'\n", c->hot ? "hot " : "memory ",
           c->hot ? 'A' + c->hot - 1 : ' ', c->type == 2 ? "LOOP" : "CUE ", c->time_ms, c->type == 2 ? ".." : "",
           c->loop_ms, m->r, m->g, m->b, c->loop_beats, c->comment);
    if (c->hot && !first_hot)
      first_hot = m->frame;
  }
  uint32_t total = (uint32_t)((uint64_t)w.det_n * 44100 / 150);
  /* playhead just after hot A, else 30% */
  uint32_t pos = first_hot ? first_hot + 3 * 44100 : total * 3 / 10;
  /* --- library: find this track's row by its audio path (PPTH) --- */
  mdj_lib_t L;
  int nt = mdj_lib_load(&L, argv[3]);
  printf("library: %d tracks, %u artists, %u albums, %u keys, %u artwork rows\n", nt, L.nart, L.nalb, L.nkey,
         L.nart_rows);
  {
    int with = 0;
    for (uint32_t i = 0; i < L.n; i++)
      if (L.t[i].artwork_id && mdj_lib_artwork_path(&L, L.t[i].artwork_id)[0])
        with++;
    printf("artwork: %d tracks reference a valid artwork row; e.g. id %u -> %s\n", with, L.n ? L.t[0].artwork_id : 0,
           L.n ? mdj_lib_artwork_path(&L, L.t[0].artwork_id) : "");
  }
  char ppth[192];
  mdj_anlz_path(dat, n2, ppth, sizeof ppth);
  const mdj_track_t *tr = lib_find_path(&L, ppth);
  char title[64] = "(unknown)", artist[48] = "", bpm[16] = "---.--", key[8] = "--";
  if (tr) {
    snprintf(title, sizeof title, "%s", tr->title);
    snprintf(artist, sizeof artist, "%s", lib_name(L.artists, L.nart, tr->artist_id));
    snprintf(bpm, sizeof bpm, "%u.%02u", tr->bpm100 / 100, tr->bpm100 % 100);
    snprintf(key, sizeof key, "%s", lib_name(L.keys, L.nkey, tr->key_id));
  }
  printf("PPTH %s -> %s | %s | %s BPM | %s | %u s (pdb) vs %.1f s (PWV5)\n", ppth, title, artist, bpm, key,
         tr ? tr->duration : 0, w.det_n / 150.0);
  /* the MDJ panel: 480x272 RGB565 */
  mdj_fb_t f;
  fb_fake(&f, 480, 272);
  /* --- deck screen, drawn by the player's own mdj_ui_deck on a deck object loaded like the app does --- */
  mdj_deck_t *dk = calloc(1, sizeof *dk);
  mdj_deck_init(dk, NULL, total, 44100, G);
  mdj_deck_load_cues(dk, &C);
  dk->clk.playing = 1;
  mdj_clock_seek(&dk->clk, pos);
  /* show hot loop A active, like after pressing it */
  if (first_hot && dk->hot[0] != MDJ_NOCUE && dk->hot_out[0] != MDJ_NOCUE) {
    dk->loop_in = dk->hot[0];
    dk->loop_out = dk->hot_out[0];
    dk->loop_active = 1;
  }
  if (getenv("MEMDEMO")) {
    /* Addendum 53: a named active loop 2 bars ahead and a named cue 8 bars ahead, for the countdown + names render */
    mdj_cues_t M;
    memset(&M, 0, sizeof M);
    uint32_t bl = mdj_beatlen_at(dk, pos);
    mdj_cue_t *c = &M.c[M.n++];
    c->hot = 0;
    c->type = 2;
    c->status = 4;
    c->time_ms = (uint32_t)((uint64_t)(pos + 8 * bl) * 1000 / 44100);
    c->loop_ms = (uint32_t)((uint64_t)(pos + 16 * bl) * 1000 / 44100);
    snprintf(c->comment, sizeof c->comment, "DROP");
    c = &M.c[M.n++];
    c->hot = 0;
    c->type = 1;
    c->time_ms = (uint32_t)((uint64_t)(pos + 32 * bl) * 1000 / 44100);
    snprintf(c->comment, sizeof c->comment, "BREAKDOWN");
    mdj_deck_load_cues(dk, &M);
    printf("MEMDEMO: %d memory points (active loop DROP, cue BREAKDOWN)\n", dk->mem_n);
  }
  mdj_ui_meta_t meta;
  memset(&meta, 0, sizeof meta);
  snprintf(meta.title, sizeof meta.title, "%s", title);
  snprintf(meta.artist, sizeof meta.artist, "%s", artist);
  snprintf(meta.key, sizeof meta.key, "%s", key);
  meta.bpm100 = tr ? tr->bpm100 : 0;
  {
    int mood = 0;
    int k = mdj_anlz_phrases(ext, n, meta.phr, 64, &mood);
    if (k > 0) {
      meta.nphr = k;
      meta.mood = mood;
      printf("phrases: %d (mood %d):", k, mood);
      for (int i = 0; i < k; i++)
        printf(" %s@%u", mdj_phrase_name(mood, meta.phr[i].kind), meta.phr[i].beat);
      printf("\n");
    }
  }
  /* artwork: the real path — this track's artwork_id -> artwork table -> /PIONEER/Artwork/... under STICK=dir (ART=file
   * overrides, for synthetic tests) */
  {
    const char *art = getenv("ART"), *stick = getenv("STICK");
    static uint16_t btile[MDJ_ART_BROWSE * MDJ_ART_BROWSE];
    if (stick && tr) {
      const char *ap = mdj_lib_artwork_path(&L, tr->artwork_id);
      meta.has_art = ap[0] && mdj_art_load(stick, ap, 0, MDJ_ART_DECK, MDJ_ART_DECK, meta.art) == 0;
      printf("artwork via library: id %u -> '%s': %s\n", tr->artwork_id, ap,
             meta.has_art ? "decoded"
             : ap[0]      ? "FAILED"
                          : "none (placeholder)");
    } else if (art) {
      meta.has_art = mdj_art_file(art, MDJ_ART_DECK, MDJ_ART_DECK, meta.art) == 0;
      if (mdj_art_file(art, MDJ_ART_BROWSE, MDJ_ART_BROWSE, btile) == 0)
        mdj_browse_art_tile = btile;
      printf("artwork %s: %s\n", art, meta.has_art ? "decoded" : "FAILED");
    }
  }
  {
    const char *zz = getenv("ZOOM");
    int zoom_ms = zz ? atoi(zz) : 6000;
    mdj_ui_deck(&f, dk, &w, &meta, zoom_ms, 1, total, 0);
  }
  fb_dump(&f, deck_out);
  printf("wrote %s\n", deck_out);
  if (!browse_out)
    return 0;
  /* --- browser screen on the real library --- */
  mdj_lib_sort(&L, 0);
  mdj_browse_t b = {0, 0, 18, 0};
  int sel = 7;
  {
    const char *fnd = getenv("FIND");
    if (fnd) {
      for (uint32_t i = 0; i < L.n; i++)
        if (strstr(L.t[i].title, fnd)) {
          sel = (int)i;
          break;
        }
    }
  }
  mdj_browse_move(&b, &L, sel);
  {
    /* selected row's own artwork, like the app */
    const char *stick = getenv("STICK");
    static uint16_t btile2[MDJ_ART_BROWSE * MDJ_ART_BROWSE];
    const mdj_track_t *st = mdj_browse_track(&b, &L, b.sel);
    if (stick && st) {
      const char *ap = mdj_lib_artwork_path(&L, st->artwork_id);
      mdj_browse_art_tile =
          (ap[0] && mdj_art_load(stick, ap, 0, MDJ_ART_BROWSE, MDJ_ART_BROWSE, btile2) == 0) ? btile2 : 0;
      printf("browser: selected '%s' artwork id %u -> %s\n", st->title, st->artwork_id,
             mdj_browse_art_tile ? ap : "none");
    }
  }
  for (int i = 0; i < 5; i++)
    printf("  [%3u] %-30.30s | %-20.20s | %3u.%02u | %s\n", L.t[i].id, L.t[i].title, L.t[i].artist, L.t[i].bpm100 / 100,
           L.t[i].bpm100 % 100, L.t[i].key);
  mdj_fb_clear(&f, mdj_rgb565(6, 6, 10));
  mdj_browse_draw(&f, &L, &b, 0, 0, 480, 272);
  fb_dump(&f, browse_out);
  printf("wrote %s\n", browse_out);
  if (tr)
    printf("album of this track: '%s'\n", tr->album);
  /* playlists: list, then the contents of one (PLAYLIST=name env, default: first non-empty) */
  printf("playlists: %u, entries: %u\n", L.npl, L.nple);
  for (uint32_t i = 0; i < L.npl; i++)
    printf("  [%u] %s%s (%d tracks)\n", L.pl[i].id, L.pl[i].is_folder ? "[folder] " : "", L.pl[i].name,
           mdj_lib_playlist_count(&L, L.pl[i].id));
  {
    mdj_browse_t pb = {0};
    pb.rows = 18;
    mdj_browse_open_folder(&pb, &L, 0);
    mdj_browse_move(&pb, &L, 2);
    const char *sl = strrchr(deck_out, '/');
    char pp[2][700];
    for (int i = 0; i < 2; i++)
      snprintf(pp[i], sizeof pp[i], "%.*s/browse_playlist%s.ppm", sl ? (int)(sl - deck_out) : 1, sl ? deck_out : ".",
               i ? "" : "s");
    /* (beside the deck's picture since release A63's fix round: they stood in /tmp, pictures of a private library left
     * behind) */
    mdj_fb_clear(&f, mdj_rgb565(6, 6, 10));
    mdj_browse_draw(&f, &L, &pb, 0, 0, 480, 272);
    fb_dump(&f, pp[0]);
    const char *want = getenv("PLAYLIST");
    uint32_t pid = 0;
    for (uint32_t i = 0; i < L.npl; i++) {
      if (want ? !strcmp(L.pl[i].name, want) : (!L.pl[i].is_folder && mdj_lib_playlist_count(&L, L.pl[i].id) > 0)) {
        pid = L.pl[i].id;
        break;
      }
    }
    if (pid) {
      mdj_browse_open_playlist(&pb, &L, pid);
      mdj_browse_move(&pb, &L, 3);
      mdj_fb_clear(&f, mdj_rgb565(6, 6, 10));
      mdj_browse_draw(&f, &L, &pb, 0, 0, 480, 272);
      fb_dump(&f, pp[1]);
      printf("playlist '%s': %d tracks resolved; first: %s | %s\n", pb.title, pb.nidx,
             pb.nidx ? L.t[pb.idx[0]].title : "-", pb.nidx ? L.t[pb.idx[0]].artist : "-");
    }
  }
  return 0;
}
