/* lib_test — the library parser (mdj_library.h) on a real export.pdb: every row it keeps, printed so two builds can be
 * compared (--dump), and the arrays sized to the rows found (Addendum 55: they used to sit at their caps, ~2.5 MB
 * locked). Also the same export with its playlist tables hidden (their table types renamed, so the parser skips them):
 * tracks and no playlists, the empty tables freed — the browser's playlist view must open nothing there (Addendum 55
 * review finding 1).
 *   lib_test EXPORT.PDB [--dump]            -> "lib: N tracks ..." then checks; with --dump every row, one per line
 *   lib_test EXPORT.PDB --no-playlists OUT  -> also writes that playlist-less copy of the export to OUT (the gate's sim
 *                                           leg)
 * Exit code 1 when a check fails. */
#include "dj/mdj_library.h"
#include "only_tests.h"
#include <stdio.h>
#include "check.h"

static void lib_test_count_row(const uint8_t *d, uint32_t n, uint32_t rp, void *u) {
  (void)d;
  (void)n;
  (void)rp;
  (*(int *)u)++;
}

static size_t lib_bytes(const mdj_lib_t *L) {
  return (size_t)L->cap_t * sizeof *L->t + (size_t)(L->cap_art + L->cap_alb + L->cap_key) * sizeof(mdj_name_t) +
         (size_t)L->cap_pl * sizeof *L->pl + (size_t)L->cap_ple * sizeof *L->ple +
         (size_t)L->cap_art_rows * sizeof *L->art;
}

/* BROWSE's push on every row, from this level down: the playlists and folders opened, each BACK checked to land on the
 * row it came from */
static void open_all(mdj_browse_t *b, const mdj_lib_t *L, int *lists, int *folders, int *lost) {
  const int rows = mdj_browse_count(b, L);
  const uint32_t level = b->folder;
  for (int row = 0; row < rows; row++) {
    b->sel = row;
    if (!mdj_browse_open_selected(b, L))
      continue;
    if (b->mode == 1) {
      ++*folders;
      open_all(b, L, lists, folders, lost);
    } else
      ++*lists;
    mdj_browse_to_playlists(b, L);
    *lost += b->mode != 1 || b->folder != level || b->sel != row;
  }
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: lib_test EXPORT.PDB [--dump | --no-playlists OUT.PDB]\n");
    return 2;
  }
  int dump = argc > 2 && !strcmp(argv[2], "--dump");
  const char *nopl_out = argc > 3 && !strcmp(argv[2], "--no-playlists") ? argv[3] : 0;
  mdj_lib_t L;
  int n = mdj_lib_load(&L, argv[1]);
  printf(
      "lib: %d tracks, %u artists, %u albums, %u keys, %u playlists, %u entries, %u artwork rows: %zu bytes of arrays\n",
      n, L.nart, L.nalb, L.nkey, L.npl, L.nple, L.nart_rows, lib_bytes(&L));
  if (dump) {
    for (uint32_t i = 0; i < L.n; i++) {
      const mdj_track_t *t = &L.t[i];
      printf("T %u %u %u %u %u %u %u %u|%s|%s|%s|%s|%s|%s\n", t->id, t->artist_id, t->album_id, t->key_id, t->bpm100,
             t->duration, t->artwork_id, i, t->title, t->artist, t->album, t->key, t->path, t->anlz);
    }
    for (uint32_t i = 0; i < L.nart; i++)
      printf("A %u|%s\n", L.artists[i].id, L.artists[i].name);
    for (uint32_t i = 0; i < L.nalb; i++)
      printf("B %u|%s\n", L.albums[i].id, L.albums[i].name);
    for (uint32_t i = 0; i < L.nkey; i++)
      printf("K %u|%s\n", L.keys[i].id, L.keys[i].name);
    for (uint32_t i = 0; i < L.npl; i++)
      printf("P %u %u %u %d|%s\n", L.pl[i].id, L.pl[i].parent, L.pl[i].sort, L.pl[i].is_folder, L.pl[i].name);
    for (uint32_t i = 0; i < L.nple; i++)
      printf("E %u %u %u\n", L.ple[i].idx, L.ple[i].track_id, L.ple[i].playlist_id);
    for (uint32_t i = 0; i < L.nart_rows; i++)
      printf("W %u|%s\n", L.art[i].id, L.art[i].path);
    mdj_lib_free(&L);
    return 0;
  }
  CHECK(n > 0, "the export parses: %d tracks", n);
  CHECK(L.cap_t == L.n && L.cap_art == L.nart && L.cap_alb == L.nalb && L.cap_key == L.nkey && L.cap_pl == L.npl &&
            L.cap_ple == L.nple && L.cap_art_rows == L.nart_rows,
        "every array holds exactly its rows (trimmed)");
  size_t old = (size_t)MDJ_MAXTRACKS * sizeof(mdj_track_t) +
               (size_t)(MDJ_MAXNAMES * 2 + MDJ_MAXKEYS) * sizeof(mdj_name_t) +
               (size_t)MDJ_MAXPL * sizeof(mdj_playlist_t) + (size_t)MDJ_MAXPLE * sizeof(mdj_plentry_t) +
               (size_t)MDJ_MAXART * sizeof(mdj_art_t);
  CHECK(lib_bytes(&L) * 4 < old,
        "%zu bytes of arrays, not the caps' %zu (%.1f MB saved, all of it locked RAM on the unit)", lib_bytes(&L), old,
        (old - lib_bytes(&L)) / 1048576.0);
  /* the readers are bounded by the counts, so arrays with no rows are NULL: names, playlists and artwork of a track
   * still resolve */
  int named = 0;
  for (uint32_t i = 0; i < L.n; i++)
    if (L.t[i].artist[0])
      named++;
  CHECK(named > 0, "artist names resolved into %d of the %u tracks", named, L.n);
  mdj_lib_t E;
  memset(&E, 0, sizeof E);
  CHECK(!strcmp(mdj_lib_artwork_path(&E, 5), "") && mdj_lib_playlist_count(&E, 1) == 0 &&
            !strcmp(mdj_lib_name(E.artists, E.nart, 3), ""),
        "an empty library (NULL arrays) answers every lookup with nothing");
  /* growth past a cap: rows past it are dropped, as before */
  {
    mdj_name_t *a = 0;
    uint32_t cap = 0, cnt = 0;
    int refused = 0;
    for (int i = 0; i < 3000; i++) {
      if (mdj_lib_room((void **)&a, cnt, &cap, sizeof *a, MDJ_MAXNAMES))
        refused++;
      else {
        a[cnt].id = (uint32_t)i;
        cnt++;
      }
    }
    CHECK(cnt == MDJ_MAXNAMES && cap == MDJ_MAXNAMES && refused == 3000 - MDJ_MAXNAMES &&
              a[MDJ_MAXNAMES - 1].id == MDJ_MAXNAMES - 1,
          "3000 rows into a 2048 cap: 2048 kept in order, %d refused, the array never past the cap", refused);
    mdj_lib_trim((void **)&a, cnt, &cap, sizeof *a);
    free(a);
  }
  mdj_lib_free(&L);
  {
    mdj_lib_t Z;
    CHECK(mdj_lib_load(&Z, "/nonexistent/export.pdb") == -1 && !Z.t, "a missing export: -1, nothing allocated");
  }
  /* the page header's packed row count (Addendum 57): bytes 0x18-0x1a hold num_row_offsets (low 13 bits, the slots to
   * walk) and num_rows (high 11 bits). A playlist_entries page of the real export has 284 slots: the byte at 0x18 alone
   * reads 28, the u16 at 0x22 (a transaction field) 175, and the old rule, which took that u16 when it exceeded the
   * byte, walked 175 slots: 109 rows lost on this page, and the last slot on five pages where the u16 reads 283 (the
   * entries read short, Addendum 58 review finding F41). Here a data page laid out like that one (1c 81 23, flags 0x24,
   * 175 at 0x22) with 284 rows present, and an index page, which holds none. */
  {
    static uint8_t pg[PDB_PAGE];
    int cnt = 0;
    memset(pg, 0, sizeof pg);
    uint32_t slots = 284, v = slots | (slots << 13);
    pg[0x18] = (uint8_t)v;
    pg[0x19] = (uint8_t)(v >> 8);
    pg[0x1a] = (uint8_t)(v >> 16);
    pg[0x1b] = 0x24;
    pg[0x22] = 175;
    for (uint32_t g = 0; g * 16 < slots; g++) {
      long gend = PDB_PAGE - (long)g * 0x24;
      uint32_t in = slots - g * 16 > 16 ? 16 : slots - g * 16;
      uint16_t f = (uint16_t)((1u << in) - 1);
      /* every heap offset 0: the rows share the heap's first bytes */
      pg[gend - 4] = (uint8_t)f;
      pg[gend - 3] = (uint8_t)(f >> 8);
    }
    pdb_page_rows(pg, lib_test_count_row, &cnt);
    CHECK(cnt == 284, "a data page with 284 row slots (header 1c 81 23, 175 at 0x22): all %d rows read (284 expected)",
          cnt);
    memset(pg, 0, sizeof pg);
    v = 16 | (16u << 13);
    pg[0x18] = (uint8_t)v;
    pg[0x19] = (uint8_t)(v >> 8);
    pg[0x1a] = (uint8_t)(v >> 16);
    pg[0x1b] = 0x64;
    pg[PDB_PAGE - 4] = 0xff;
    pg[PDB_PAGE - 3] = 0xff;
    cnt = 0;
    pdb_page_rows(pg, lib_test_count_row, &cnt);
    CHECK(cnt == 0, "an index page (flags 0x64) holds no rows: %d read", cnt);
    /* a corrupt header claiming 8191 slots (the 13-bit maximum: 512 groups, more than a page holds), every group's
     * flags set and every offset 0: the walk stops where the row index would reach the heap (112 groups) and reads
     * nothing outside the page */
    memset(pg, 0, sizeof pg);
    v = 0x1fff | (0x7ffu << 13);
    pg[0x18] = (uint8_t)v;
    pg[0x19] = (uint8_t)(v >> 8);
    pg[0x1a] = (uint8_t)(v >> 16);
    pg[0x1b] = 0x24;
    for (long gend = PDB_PAGE; gend - 0x24 >= 0x28; gend -= 0x24) {
      pg[gend - 4] = 0xff;
      pg[gend - 3] = 0xff;
    }
    cnt = 0;
    pdb_page_rows(pg, lib_test_count_row, &cnt);
    CHECK(cnt == 112 * 16,
          "a corrupt page claiming 8191 row slots: %d rows read (the 112 groups the page holds), none past it", cnt);
  }
  /* the playlist view with playlists: BROWSE opens the selected one, a row past the list opens nothing */
  {
    mdj_lib_t P;
    mdj_lib_load(&P, argv[1]);
    mdj_browse_t b;
    memset(&b, 0, sizeof b);
    b.rows = 10;
    int lists = 0, folders = 0, lost = 0, all_folders = 0;
    for (uint32_t i = 0; i < P.npl; i++)
      all_folders += P.pl[i].is_folder != 0;
    mdj_browse_open_folder(&b, &P, 0);
    open_all(&b, &P, &lists, &folders, &lost);
    CHECK(
        P.npl > 0 && lists == (int)P.npl - all_folders && folders == all_folders && !lost,
        "the playlist view: BROWSE from the top down opens each of the %d playlists and %d folders once, BACK back to its row (%d not)",
        lists, folders, lost);
    mdj_browse_open_folder(&b, &P, 0);
    b.sel = mdj_browse_count(&b, &P);
    CHECK(mdj_browse_open_selected(&b, &P) == 0 && b.mode == 1, "... and a row past the list opens nothing");
    free(b.idx);
    mdj_lib_free(&P);
  }
  /* tracks and no playlists: the export with its playlist tables (types 7 and 8) renamed, as a stick exported without
   * playlists reads */
  {
    FILE *f = fopen(argv[1], "rb");
    long sz = 0;
    uint8_t *d = 0;
    if (f) {
      fseek(f, 0, SEEK_END);
      sz = ftell(f);
      fseek(f, 0, SEEK_SET);
      d = malloc((size_t)(sz > 0 ? sz : 1));
      if (d && fread(d, 1, (size_t)sz, f) != (size_t)sz) {
        free(d);
        d = 0;
      }
      fclose(f);
    }
    int hidden = 0;
    if (d && sz >= 0x1c) {
      uint32_t nt = mdj_le32(d + 8);
      for (uint32_t i = 0; i < nt && 0x1c + i * 16 + 16 <= (uint32_t)sz; i++) {
        uint8_t *e = d + 0x1c + i * 16;
        uint32_t t = mdj_le32(e);
        if (t == 7 || t == 8) {
          e[0] = 0x7f;
          e[1] = 0x7f;
          e[2] = 0;
          e[3] = 0;
          hidden++;
        }
      }
    }
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", nopl_out ? nopl_out : "");
    if (!nopl_out) {
      const char *td = getenv("TMPDIR");
      snprintf(tmp, sizeof tmp, "%s/lib_test_nopl.pdb", td && *td ? td : "/tmp");
    }
    int wrote = 0;
    if (d && hidden) {
      FILE *o = fopen(tmp, "wb");
      if (o) {
        wrote = fwrite(d, 1, (size_t)sz, o) == (size_t)sz;
        if (fclose(o))
          wrote = 0;
      }
    }
    free(d);
    mdj_lib_t N;
    int nn = wrote ? mdj_lib_load(&N, tmp) : -1;
    CHECK(
        wrote && hidden == 2 && nn == n && N.npl == 0 && !N.pl && N.nple == 0 && !N.ple,
        "tracks and no playlists (the playlist tables hidden): %d tracks, %u playlists, the empty tables freed (NULL)",
        nn, wrote ? N.npl : 0);
    if (nn > 0) {
      mdj_browse_t b;
      memset(&b, 0, sizeof b);
      b.rows = 10;
      mdj_browse_open_folder(&b, &N, 0);
      int c0 = mdj_browse_count(&b, &N);
      int o1 = mdj_browse_open_selected(&b, &N);
      mdj_browse_move(&b, &N, 1);
      int o2 = mdj_browse_open_selected(&b, &N);
      b.sel = 3;
      int o3 = mdj_browse_open_selected(&b, &N);
      mdj_fb_t fb;
      memset(&fb, 0, sizeof fb);
      fb.w = 480;
      fb.h = 272;
      fb.bpp = 16;
      fb.stride = 960;
      fb.pages = 1;
      fb.len = 480 * 272 * 2;
      fb.mem = calloc(fb.len, 1);
      fb.fd = -1;
      if (fb.mem) {
        b.sel = 0;
        mdj_browse_draw(&fb, &N, &b, 0, 20, 480, 230);
        free(fb.mem);
      }
      CHECK(
          c0 == 0 && o1 == 0 && o2 == 0 && o3 == 0 && b.mode == 1 && !b.idx,
          "MENU then BROWSE there (the review's crash): an empty playlist view, BROWSE opens nothing at any row, the view draws");
      mdj_lib_free(&N);
    }
    if (!nopl_out)
      unlink(tmp);
  }
  return verdict();
}
