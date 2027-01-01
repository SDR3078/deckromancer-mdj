/* brbench.c — the library's and the browser's costs as the player has them, for the gate's CPU budget (verify.sh §9;
 * release A63's second step, its item 8: the legs that fail without the efficiency review of A63's speed changes,
 * DECISIONS Q288 — spd-01, spd-02, spd-03, spd-04, spd-05; FINDINGS Addendum 99 §2.8). Seeded from the review's scratch
 * bench (work/rel63/scratch/eff/bench/brbench.c, its P4). The player's own functions (src/mdj_player.c included whole,
 * its main renamed), so that the frame is the player's app_draw (the clear it makes or not), on a 480x272 frame in
 * memory:
 *   brbench load PDB               the library's load (mdj_lib_load), nothing more
 *   brbench sort PDB               the load, then the sort by title (mdj_lib_sort): the sort's cost is the difference
 *   brbench frames PDB VIEW N      the load, the sort, then N frames of the browser as the player draws them
 *                                  (app_draw), VIEW 0 the tracks, 1 the playlists; the selection moving a row every 8
 *                                  frames, as cpu_bench's: a frame is (N - 0) / N
 * Counted under qemu-arm (bench/armcount.sh); the exports are tests/bigpdb.py's (made-up names only). Only the player's
 * functions that every tree since test player 6k has are used, so that it built on release A63's base until its third
 * step renamed the state (where its legs failed). Prints one line and exits 0; 1 when the export gives no library, 2
 * for a usage error. */
#define main mdj_player_main
#include "../src/mdj_player.c"
#undef main

int main(int argc, char **argv) {
  if (argc < 3 || (strcmp(argv[1], "load") && strcmp(argv[1], "sort") && strcmp(argv[1], "frames")) ||
      (!strcmp(argv[1], "frames") && argc < 5)) {
    fprintf(stderr, "usage: brbench load|sort PDB | brbench frames PDB VIEW N\n");
    return 2;
  }
  app_t *a = calloc(1, sizeof *a);
  if (!a)
    return 1;
  int nt = mdj_lib_load(&a->nav.lib, argv[2]);
  if (nt <= 0) {
    fprintf(stderr, "brbench: %s gives no library\n", argv[2]);
    return 1;
  }
  a->nav.have_lib = 1;
  if (!strcmp(argv[1], "load")) {
    printf("brbench: load: %d tracks, %u playlists, %u entries\n", nt, a->nav.lib.npl, a->nav.lib.nple);
    return 0;
  }
  mdj_lib_sort(&a->nav.lib, 0);
  a->nav.lib_srt = 0;
  if (!strcmp(argv[1], "sort")) {
    printf("brbench: sort: %d tracks by title\n", nt);
    return 0;
  }
  int view = atoi(argv[3]), frames = atoi(argv[4]);
  mdj_fb_t f;
  memset(&f, 0, sizeof f);
  f.w = 480;
  f.h = 272;
  f.bpp = 16;
  f.stride = 960;
  f.pages = 1;
  f.len = 480 * 272 * 2;
  f.mem = calloc(f.len, 1);
  f.fd = -1;
  if (!f.mem)
    return 1;
  a->ui.screen = SCREEN_BROWSE;
  a->nav.br.rows = 18;
  a->nav.br.sort = 0;
  a->nav.br.mode = 0;
  a->nav.br.sel = 0;
  a->nav.br.top = 0;
  if (view == 1)
    mdj_browse_open_folder(&a->nav.br, app_lib(a), 0);
  for (int i = 0; i < frames; i++) {
    app_draw(a, &f);
    if ((i & 7) == 7)
      mdj_browse_move(&a->nav.br, app_lib(a), 1);
  }
  long sum = 0;
  for (uint32_t i = 0; i < f.len / 2; i++)
    sum += ((uint16_t *)f.mem)[i];
  printf("brbench: %d frames of the browser (%s), %d tracks, %u playlists, %u entries, checksum %ld\n", frames,
         view == 1 ? "the playlists" : "the tracks", nt, a->nav.lib.npl, a->nav.lib.nple, sum);
  return 0;
}
