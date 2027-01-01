/* mdj_art.h — a track's cover as a small picture for the screens: its file found, decoded (mdj_jpeg.h) and scaled to
 * RGB565.
 *
 * The export's artwork table (type 13) leads from a track's artwork_id to /PIONEER/Artwork/000NN/aNNN.jpg, a baseline
 * JPEG of 80x80 that rekordbox writes. rekordbox 6 and later also write aNNN_m.jpg next to it, a larger copy. The
 * loader's thread makes the deck's tile (app_loadjob.h), the main loop the browser's (app_cover.h), the audio thread
 * neither. Measured on the model, the 80x80 file costs 2.6 M instructions for the deck's tile and 1.7 M for the
 * browser's, which makes about 7 and 5 ms on the unit; a 240x240 copy took 11 to 18 M, 30 to 50 ms. FINDINGS Addendum
 * 29 */
#ifndef MDJ_ART_H
#define MDJ_ART_H
#include "../common/mdj_jpeg.h"
#include "../common/mdj_parts.h"
#include <stdio.h>
#include <string.h>

#define MDJ_ART_DECK    40 /* deck screen tile, px */
#define MDJ_ART_BROWSE  14 /* browser: tile in the selected row (row height), px */
/* the most of an artwork file taken into memory: rekordbox's have a few KB (80x80) to a few tens of KB (240x240) */
#define MDJ_ART_MAXFILE (768 * 1024)

/* Decode an image in memory (n bytes at d) into dst (w*h RGB565). 0 = ok, -1 = undecodable. (The browser's covers over
 * LINK come this way: mdj_link_get reads them with a deadline of their own) */
static inline int mdj_art_mem(const uint8_t *d, uint64_t n, int w, int h, uint16_t *dst) {
  uint8_t *rgb;
  int iw, ih;
  if (mdj_jpeg_decode(d, n, &rgb, &iw, &ih))
    return -1;
  mdj_img_scale_565(rgb, iw, ih, dst, w, h, w);
  free(rgb);
  return 0;
}

/* Decode `path` (a file on disk) into dst (w*h RGB565). 0 = ok, -1 = unreadable/undecodable. */
static inline int mdj_art_file(const char *path, int w, int h, uint16_t *dst) {
  uint64_t n;
  uint8_t *d = mdj_file_whole(path, MDJ_ART_MAXFILE, &n);
  if (!d)
    return -1;
  int r = mdj_art_mem(d, n, w, h, dst);
  free(d);
  return r;
}

/* the files an artwork row names, in the order tried: prefer_large=1 the rekordbox-6 "_m" copy first (for the deck
 * tile), else the 80x80 one; under `stick` (a mount, "/@link" for the other player's, or "": the path on its stick).
 * The count (2), 0 for no path */
static inline int mdj_art_paths(const char *stick, const char *pdb_path, int prefer_large, char p[2][640]) {
  if (!pdb_path || !pdb_path[0])
    return 0;
  const char *ext = strrchr(pdb_path, '.');
  if (!ext)
    ext = pdb_path + strlen(pdb_path);
  snprintf(p[prefer_large ? 0 : 1], 640, "%s%.*s_m%s", stick, (int)(ext - pdb_path), pdb_path, ext);
  snprintf(p[prefer_large ? 1 : 0], 640, "%s%s", stick, pdb_path);
  return 2;
}

/* The track's artwork from the stick: `pdb_path` is the artwork table's path (/PIONEER/Artwork/...).
 * prefer_large=1 tries the rekordbox-6 "_m" copy first (for the deck tile), else the 80x80 one. */
static inline int mdj_art_load(const char *stick, const char *pdb_path, int prefer_large, int w, int h, uint16_t *dst) {
  char p[2][640];
  int n = mdj_art_paths(stick, pdb_path, prefer_large, p);
  for (int i = 0; i < n; i++)
    if (mdj_art_file(p[i], w, h, dst) == 0)
      return 0;
  return -1;
}

/* placeholder tile when a track has no artwork: dark square with a lighter disc */
static inline void mdj_art_placeholder(int w, int h, uint16_t *dst) {
  int cx = w / 2, cy = h / 2, r = (w < h ? w : h) * 5 / 12;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int dx = x - cx, dy = y - cy;
      int d2 = dx * dx + dy * dy;
      uint16_t c = mdj_jpeg_565(28, 28, 36);
      if (d2 <= r * r)
        c = mdj_jpeg_565(70, 70, 84);
      if (d2 <= (r / 4) * (r / 4))
        c = mdj_jpeg_565(28, 28, 36);
      dst[y * w + x] = c;
    }
}
#endif
