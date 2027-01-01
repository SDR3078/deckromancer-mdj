/* mdj_library_browse.h — the browser: its levels, the playlists and their folders, the jump by letter, and its screen.
 * A piece of mdj_library.h, which alone includes it. */

/* ---- browse UI: list with highlight, CDJ-ish ---- */
/* the most entries of one playlist the browser lists: 2,048. A longer one says so (mdj_browse_of) */
#define MDJ_PLAYLIST_SHOWN (MDJ_MAXPLE / 8)

/* tracks of a playlist, in entry order; returns count; out[] holds indices into L->t */
static inline int mdj_lib_playlist_tracks(const mdj_lib_t *L, uint32_t playlist_id, uint32_t *out, int max) {
  int n = 0;
  uint32_t ids[MDJ_PLAYLIST_SHOWN];
  uint32_t idx[MDJ_PLAYLIST_SHOWN];
  int m = 0;
  for (uint32_t i = 0; i < L->nple && m < (int)(sizeof ids / sizeof ids[0]); i++)
    if (L->ple[i].playlist_id == playlist_id) {
      ids[m] = L->ple[i].track_id;
      idx[m] = L->ple[i].idx;
      m++;
    }
  /* by entry index */
  for (int i = 1; i < m; i++) {
    uint32_t ki = ids[i], kx = idx[i];
    int j = i;
    while (j > 0 && idx[j - 1] > kx) {
      ids[j] = ids[j - 1];
      idx[j] = idx[j - 1];
      j--;
    }
    ids[j] = ki;
    idx[j] = kx;
  }
  for (int i = 0; i < m && n < max; i++) {
    for (uint32_t t = 0; t < L->n; t++)
      if (L->t[t].id == ids[i]) {
        out[n++] = t;
        break;
      }
  }
  return n;
}

static inline int mdj_lib_playlist_count(const mdj_lib_t *L, uint32_t playlist_id) {
  int n = 0;
  for (uint32_t i = 0; i < L->nple; i++)
    if (L->ple[i].playlist_id == playlist_id)
      n++;
  return n;
}

/* the browser's lists (mdj_browse_t.mode). DECISIONS Q274 */
enum {
  MDJ_BR_TRACKS = 0,   /* all the tracks, sorted */
  MDJ_BR_FOLDER = 1,   /* the playlists and folders in one folder, or in none */
  MDJ_BR_PLAYLIST = 2, /* the tracks of a playlist */
  MDJ_BR_TOP = 3       /* the source's top: TRACK and PLAYLIST, in rekordbox's order, as on a CDJ */
};

#define MDJ_BROWSE_MAX 4096
#define MDJ_BR_NCAT    2
static const char *const mdj_br_cat[MDJ_BR_NCAT] = {"TRACK", "PLAYLIST"};

typedef struct {
  int sel, top, rows, sort;
  int mode; /* which list is on show: MDJ_BR_* */
  uint32_t playlist_id;
  uint32_t *idx;
  int nidx;
  char title[48];
  /* the other player's stick, over the LINK port */
  int remote;
  char remote_name[20];
  /* the source's info is shown (BACK at the top); the player draws it */
  int info;
  /* the open playlist's, all of them */
  uint32_t entries;
  /* MDJ_BR_FOLDER: the folder open, 0 at the top, and the rows of L->pl in it */
  uint32_t folder;
  int nlists;
  uint8_t lists[MDJ_MAXPL];
} mdj_browse_t;

_Static_assert(MDJ_MAXPL <= UINT8_MAX + 1, "a row of the playlists fits in a byte of mdj_browse_t.lists");

/* how many rows the list on show has */
__attribute__((noinline, unused)) static int mdj_browse_count(const mdj_browse_t *b, const mdj_lib_t *L) {
  return b->mode == MDJ_BR_TOP        ? MDJ_BR_NCAT
         : b->mode == MDJ_BR_FOLDER   ? b->nlists
         : b->mode == MDJ_BR_PLAYLIST ? b->nidx
                                      : (int)L->n;
}

/* how long the list shown would be if it were not cut short: the export's tracks or playlists, or a playlist's entries;
 * 0 for a whole list */
static inline uint32_t mdj_browse_of(const mdj_browse_t *b, const mdj_lib_t *L) {
  if (b->mode == MDJ_BR_TRACKS)
    return L->left.tracks ? L->n + L->left.tracks : 0;
  /* (where all are on one level: a folder's own number the export does not say) */
  if (b->mode == MDJ_BR_FOLDER)
    return L->left.playlists && b->nlists == (int)L->npl ? L->npl + L->left.playlists : 0;
  if (b->mode == MDJ_BR_PLAYLIST)
    return b->entries > MDJ_PLAYLIST_SHOWN ? b->entries : 0;
  return 0;
}

/* ---- the playlists' tree: rekordbox keeps for each playlist and folder the folder it is in, 0 at the top (DECISIONS
 * Q300) ---- */
/* the row of the playlist or folder with that number, -1 without one */
static inline int mdj_lib_list_row(const mdj_lib_t *L, uint32_t id) {
  for (uint32_t i = 0; i < L->npl; i++)
    if (L->pl[i].id == id)
      return (int)i;
  return -1;
}

/* folders inside each other: more than this is a ring, which only a damaged library has */
#define MDJ_FOLDERS_DEEP 32

/* the folder a row is shown in, 0 for the top. A damaged library's row whose folder is not there, or leads round in a
 * ring, is shown at the top: every playlist can be reached */
__attribute__((noinline, unused)) static uint32_t mdj_lib_folder_of(const mdj_lib_t *L, int row) {
  uint32_t up = L->pl[row].parent;
  for (int deep = 0; up; deep++) {
    const int at = mdj_lib_list_row(L, up);
    if (at < 0 || !L->pl[at].is_folder || deep == MDJ_FOLDERS_DEEP)
      return 0;
    up = L->pl[at].parent;
  }
  return L->pl[row].parent;
}

static inline int mdj_lib_folder_count(const mdj_lib_t *L, uint32_t folder) {
  int n = 0;
  for (uint32_t i = 0; i < L->npl; i++)
    n += L->pl[i].parent == folder && mdj_lib_folder_of(L, (int)i) == folder;
  return n;
}

/* the browser on what is in a folder (0: at the top), in rekordbox's order: the rows are sorted by it (mdj_lib_load) */
__attribute__((noinline, unused)) static void mdj_browse_open_folder(mdj_browse_t *b, const mdj_lib_t *L,
                                                                     uint32_t folder) {
  const int row = folder ? mdj_lib_list_row(L, folder) : -1;
  snprintf(b->title, sizeof b->title, "%s", row < 0 ? "" : L->pl[row].name);
  b->mode = MDJ_BR_FOLDER;
  b->folder = folder;
  b->nlists = 0;
  b->sel = 0;
  b->top = 0;
  for (uint32_t i = 0; i < L->npl; i++)
    if (mdj_lib_folder_of(L, (int)i) == folder)
      b->lists[b->nlists++] = (uint8_t)i;
}

static inline void mdj_browse_open_playlist(mdj_browse_t *b, const mdj_lib_t *L, uint32_t playlist_id) {
  if (!b->idx)
    b->idx = (uint32_t *)calloc(MDJ_BROWSE_MAX, sizeof(uint32_t));
  /* (no memory for the list: an empty one) */
  b->nidx = b->idx ? mdj_lib_playlist_tracks(L, playlist_id, b->idx, MDJ_BROWSE_MAX) : 0;
  b->mode = MDJ_BR_PLAYLIST;
  b->playlist_id = playlist_id;
  b->sel = 0;
  b->top = 0;
  b->entries = (uint32_t)mdj_lib_playlist_count(L, playlist_id);
  b->title[0] = 0;
  for (uint32_t i = 0; i < L->npl; i++)
    if (L->pl[i].id == playlist_id) {
      snprintf(b->title, sizeof b->title, "%s", L->pl[i].name);
      break;
    }
}

/* BROWSE in a list of playlists: open the selected playlist, or folder. 1 = opened. 0 when the list has no such row: an
 * export with tracks and no playlists shows an empty list, and its table is freed (NULL) */
static inline int mdj_browse_open_selected(mdj_browse_t *b, const mdj_lib_t *L) {
  if (b->mode != MDJ_BR_FOLDER || b->sel < 0 || b->sel >= b->nlists || !L->pl)
    return 0;
  const mdj_playlist_t *pl = &L->pl[b->lists[b->sel]];
  if (pl->is_folder)
    mdj_browse_open_folder(b, L, pl->id);
  else
    mdj_browse_open_playlist(b, L, pl->id);
  return 1;
}

__attribute__((noinline, unused)) static const mdj_track_t *mdj_browse_track(const mdj_browse_t *b, const mdj_lib_t *L,
                                                                             int row) {
  if (b->mode == MDJ_BR_PLAYLIST)
    return row < b->nidx ? &L->t[b->idx[row]] : 0;
  /* (no track on a row of the playlist list, or of the top) */
  if (b->mode == MDJ_BR_FOLDER || b->mode == MDJ_BR_TOP || row < 0)
    return 0;
  return row < (int)L->n ? &L->t[row] : 0;
}

/* the text of track i that the list is sorted by */
__attribute__((noinline, unused)) static const char *mdj_browse_field(const mdj_browse_t *b, const mdj_lib_t *L,
                                                                      int i) {
  const mdj_track_t *t = mdj_browse_track(b, L, i);
  if (!t)
    return "";
  return b->sort == 1 ? t->artist : b->sort == 3 ? t->key : t->title;
}

/* (a letter as the list is sorted: É is E, and every Cyrillic letter is one of its own: mdj_text_first) */
__attribute__((noinline, unused)) static uint32_t mdj_browse_letter(const mdj_browse_t *b, const mdj_lib_t *L, int i) {
  return mdj_text_first(mdj_browse_field(b, L, i));
}

/* letter search (SHIFT + BROWSE on a CDJ): to the next track whose sort field begins with another letter, or back to
 * the first one of the letter before */
static inline void mdj_browse_jump_letter(mdj_browse_t *b, const mdj_lib_t *L, int dir) {
  const int cnt = mdj_browse_count(b, L);
  if (cnt < 2 || b->mode == MDJ_BR_FOLDER || b->mode == MDJ_BR_TOP)
    return;
  int i = b->sel;
  uint32_t letter = mdj_browse_letter(b, L, i);
  if (dir > 0) {
    while (i + 1 < cnt && mdj_browse_letter(b, L, i + 1) == letter)
      i++;
    if (i + 1 < cnt)
      i++;
  } else {
    while (i > 0 && mdj_browse_letter(b, L, i - 1) == letter)
      i--;
    if (i > 0) { /* (on the first of its letter: to the first of the one before) */
      i--;
      letter = mdj_browse_letter(b, L, i);
      while (i > 0 && mdj_browse_letter(b, L, i - 1) == letter)
        i--;
    }
  }
  b->sel = i;
  if (b->sel < b->top)
    b->top = b->sel;
  if (b->sel >= b->top + b->rows)
    b->top = b->sel - b->rows + 1;
  if (b->top < 0)
    b->top = 0;
}

static inline void mdj_browse_move(mdj_browse_t *b, const mdj_lib_t *L, int delta) {
  int cnt = mdj_browse_count(b, L);
  b->sel += delta;
  if (b->sel < 0)
    b->sel = 0;
  if (b->sel >= cnt)
    b->sel = cnt - 1;
  if (b->sel < 0)
    b->sel = 0;
  if (b->sel < b->top)
    b->top = b->sel;
  if (b->sel >= b->top + b->rows)
    b->top = b->sel - b->rows + 1;
  if (b->top < 0)
    b->top = 0;
}

/* BACK, one level up, with the row selected that was come from, as on a CDJ. mdj_browse_to_top: to the top, category c
 * selected. mdj_browse_to_playlists: from a playlist's tracks or from a folder to the list it stands in */
static inline void mdj_browse_to_top(mdj_browse_t *b, const mdj_lib_t *L, int c) {
  b->mode = MDJ_BR_TOP;
  b->info = 0;
  b->sel = 0;
  b->top = 0;
  mdj_browse_move(b, L, c);
}

static inline void mdj_browse_to_playlists(mdj_browse_t *b, const mdj_lib_t *L) {
  const int row = mdj_lib_list_row(L, b->mode == MDJ_BR_PLAYLIST ? b->playlist_id : b->folder);
  mdj_browse_open_folder(b, L, row < 0 ? 0 : mdj_lib_folder_of(L, row));
  int at = 0;
  while (at < b->nlists && b->lists[at] != row)
    at++;
  if (at < b->nlists)
    mdj_browse_move(b, L, at);
}

/* optional artwork tile of the selected track for the header (MDJ_ART_BROWSE square, RGB565) — set by the app, NULL =
 * none */
static const uint16_t *mdj_browse_art_tile;

static inline void mdj_browse_draw(mdj_fb_t *f, const mdj_lib_t *L, const mdj_browse_t *b, int x0, int y0, int wd,
                                   int ht) {
  mdj_fb_fill(f, x0, y0, wd, ht, mdj_rgb565(10, 10, 14));
  const char *hdr = mdj_sort_names[b->sort & 3];
  char line[128];
  int cnt = mdj_browse_count(b, L);
  /* header bar */
  mdj_fb_fill(f, x0, y0, wd, 16, mdj_rgb565(24, 24, 34));
  {
    char where[40] = "";
    if (b->remote)
      snprintf(where, sizeof where, "LINK %s  ", b->remote_name);
    if (b->mode == MDJ_BR_TOP)
      snprintf(line, sizeof line, "%s", b->remote ? where : "USB");
    else if (b->mode == MDJ_BR_FOLDER)
      snprintf(line, sizeof line, b->folder ? "%sPLAYLISTS  %s" : "%sPLAYLISTS", where, b->title);
    else if (b->mode == MDJ_BR_PLAYLIST)
      snprintf(line, sizeof line, "%sPLAYLIST  %s", where, b->title);
    else
      snprintf(line, sizeof line, "%sBROWSE  %s", where, hdr);
  }
  char place[40];
  int room = 80; /* what the place in the list takes of the bar */
  const uint32_t of = mdj_browse_of(b, L);
  snprintf(place, sizeof place, "%d/%d", cnt ? b->sel + 1 : 0, cnt);
  if (of) { /* a list cut short: how long it is in the export */
    size_t k = strlen(place);
    snprintf(place + k, sizeof place - k, " OF %u", of);
    room = mdj_fb_textw(&MDJ_F_SMALL, place) + 16;
  }
  mdj_fb_print(f, &MDJ_F_SMALL, x0 + 6, y0 + 2, line, b->remote ? mdj_rgb565(80, 200, 255) : mdj_rgb565(255, 180, 0),
               wd - room);
  mdj_fb_print_r(f, &MDJ_F_SMALL, x0 + wd - 6, y0 + 2, place, mdj_rgb565(170, 170, 190));
  /* title | artist | key | bpm */
  int rowh = 14;
  int y = y0 + 18;
  int wt = wd * 50 / 100, wa = wd * 32 / 100, wk = wd * 8 / 100;
  if (b->mode == MDJ_BR_TOP) {
    /* the categories */
    for (int i = 0; i < MDJ_BR_NCAT; i++, y += rowh + 6) {
      int selr = i == b->sel;
      if (selr)
        mdj_fb_fill(f, x0 + 2, y - 1, wd - 4, rowh + 4, mdj_rgb565(0, 70, 140));
      mdj_fb_print(f, &MDJ_F_MED, x0 + 12, y, mdj_br_cat[i],
                   selr ? mdj_rgb565(255, 255, 255) : mdj_rgb565(205, 205, 215), 0);
    }
    return;
  }
  if (b->mode == MDJ_BR_FOLDER) {
    for (int r = 0; r < b->rows; r++) {
      int i = b->top + r;
      if (i >= b->nlists)
        break;
      const mdj_playlist_t *pl = &L->pl[b->lists[i]];
      int selr = (i == b->sel);
      if (selr)
        mdj_fb_fill(f, x0 + 2, y - 1, wd - 4, rowh, mdj_rgb565(0, 70, 140));
      uint16_t c = selr ? mdj_rgb565(255, 255, 255) : mdj_rgb565(205, 205, 215);
      mdj_fb_print(f, &MDJ_F_SMALL, x0 + 6, y, pl->is_folder ? "[+]" : "   ", mdj_rgb565(255, 180, 0), 0);
      mdj_fb_print(f, &MDJ_F_SMALL, x0 + 30, y, pl->name, c, wd - 120);
      if (pl->is_folder) {
        const int n = mdj_lib_folder_count(L, pl->id);
        snprintf(line, sizeof line, "%d item%s", n, n == 1 ? "" : "s");
      } else
        snprintf(line, sizeof line, "%d tracks", L->pl_counted ? (int)pl->ntracks : mdj_lib_playlist_count(L, pl->id));
      mdj_fb_print_r(f, &MDJ_F_SMALL, x0 + wd - 6, y, line, mdj_rgb565(150, 150, 170));
      y += rowh;
    }
    return;
  }
  for (int r = 0; r < b->rows; r++) {
    int i = b->top + r;
    if (i >= cnt)
      break;
    const mdj_track_t *t = mdj_browse_track(b, L, i);
    if (!t)
      break;
    int selr = (i == b->sel);
    if (selr)
      mdj_fb_fill(f, x0 + 2, y - 1, wd - 4, rowh, mdj_rgb565(0, 70, 140));
    uint16_t c = selr ? mdj_rgb565(255, 255, 255) : mdj_rgb565(205, 205, 215),
             c2 = selr ? mdj_rgb565(220, 230, 255) : mdj_rgb565(150, 150, 170);
    /* selected row: artwork tile (set by the app) */
    int tx = x0 + 6;
    if (selr && mdj_browse_art_tile) {
      mdj_fb_blit565(f, x0 + 4, y - 1, MDJ_ART_BROWSE, MDJ_ART_BROWSE, mdj_browse_art_tile);
      tx += MDJ_ART_BROWSE + 2;
    }
    mdj_fb_print(f, &MDJ_F_SMALL, tx, y, t->title[0] ? t->title : "(untitled)", c, wt - 8 - (tx - x0 - 6));
    mdj_fb_print(f, &MDJ_F_SMALL, x0 + 6 + wt, y, t->artist, c2, wa - 8);
    mdj_fb_print(f, &MDJ_F_SMALL, x0 + 6 + wt + wa, y, t->key, c2, wk - 4);
    mdj_text_bpm(line, sizeof line, t->bpm100, t->bpm100);
    mdj_fb_print_r(f, &MDJ_F_SMALL, x0 + wd - 6, y, line, c);
    y += rowh;
  }
}
