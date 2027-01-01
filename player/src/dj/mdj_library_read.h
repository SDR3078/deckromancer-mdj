/* mdj_library_read.h — the rekordbox library read from export.pdb: tracks, names, covers, playlists, within the memory
 * it may take; and sorted. A piece of mdj_library.h, which alone includes it. */

#define PDB_PAGE      0x1000
#define MDJ_MAXTRACKS 4096

typedef struct {
  /* artwork_id @0x1c -> artwork table (type 13); rest: below */
  uint32_t id, artist_id, album_id, key_id, bpm100;
  uint16_t duration, rest;
  uint32_t artwork_id;
  /* (title: 46 letters of an alphabet that takes two bytes a letter, more than a list shows) */
  char title[96];
  char artist[48];
  char album[48];
  char key[8];
  char path[192]; /* /Contents/... audio path on the stick */
  /* /PIONEER/USBANLZ/P016/0000875E/ANLZ0000.DAT: 43 characters in rekordbox's form */
  char anlz[64];
} mdj_track_t;

_Static_assert(sizeof(mdj_track_t) == 484,
               "a track's row stays 484 B: a full library has 4,096 of them, and LINK holds two (SAFETY D4)");
/* A path cut short opens nothing, and one in letters of two or three bytes each can be longer than its field: a Russian
 * one from some 95 letters on. What does not fit is kept beside the rows, so that the libraries without such paths take
 * no byte more. A row's `rest` says where, from 1: first the rest of its path, then of its analysis path, each with its
 * end. 0: both are whole in the row. mdj_lib_file puts them together (FINDINGS Addendum 104 §9.1) */
/* pieces: 256 KB at most. A full library's tracks can all have paths of 250 bytes, or 60 of them the longest there
 * are */
#define MDJ_MAXREST 4096

typedef struct {
  char text[64];
} mdj_rest_t;

typedef struct {
  uint32_t id;
  char name[48];
} mdj_name_t;

/* artwork row (table 13): id @0, path string @4 -> /PIONEER/Artwork/000NN/aNNN.jpg (80x80 baseline JPEG; rekordbox 6
 * also writes aNNN_m.jpg) */
#define MDJ_MAXART 2048

typedef struct {
  uint32_t id;
  char path[48];
} mdj_art_t;

/* playlist_tree row (table 7): parent @0, sort_order @8, id @0xc, is_folder @0x10, name @0x14; playlist_entries row
 * (table 8): entry_index @0, track_id @4, playlist_id @8 */
#define MDJ_MAXPL  256
#define MDJ_MAXPLE 16384

/* ntracks: its entries, counted at the load */
typedef struct {
  uint32_t id, parent, sort;
  uint16_t is_folder, ntracks;
  char name[48];
} mdj_playlist_t;

_Static_assert(sizeof(mdj_playlist_t) == 64,
               "a playlist row stays 64 B (release A63 step 2: the count in the row, no block of its own)");

typedef struct {
  uint32_t idx, track_id, playlist_id;
} mdj_plentry_t;

#define MDJ_MAXNAMES 2048
#define MDJ_MAXKEYS  512
_Static_assert(MDJ_MAXKEYS <= MDJ_MAXNAMES && MDJ_MAXPLE <= 65535,
               "the name pairs' array holds the keys' too; a playlist's count fits its row");

/* What an export holds and the player has not: the rows past the limits above, or that found no memory, and the tables
 * whose pages end before their last one (a page that cannot be read, a link that leads nowhere). A library cut short
 * says so, in the log and on the screen: a track that is missing without a word is worse than a limit that is told
 * (FINDINGS Addendum 102 §4). All 0 for a whole one */
typedef struct {
  uint32_t tracks, playlists, entries, names, covers; /* names: artists, albums and keys */
  uint32_t broken;                                    /* tables */
} mdj_lib_left_t;

typedef struct {
  mdj_track_t *t;
  uint32_t n;
  mdj_name_t *artists;
  uint32_t nart;
  mdj_name_t *albums;
  uint32_t nalb;
  mdj_name_t *keys;
  uint32_t nkey;
  mdj_playlist_t *pl;
  uint32_t npl;
  mdj_plentry_t *ple;
  uint32_t nple;
  mdj_art_t *art;
  uint32_t nart_rows;
  mdj_rest_t *rest;
  uint32_t nrest;
  /* allocated rows: grown while parsing, trimmed after */
  uint32_t cap_t, cap_art, cap_alb, cap_key, cap_pl, cap_ple, cap_art_rows, cap_rest;
  /* 1: each playlist's entries were counted at the load, into its row's ntracks. 0: not counted (a library that no load
   * made): the browser then counts them for each row */
  int pl_counted;
  mdj_lib_left_t left;
} mdj_lib_t;

/* the memory a library takes: the rows that are allocated for it. The most is one with as many of everything as the
 * player keeps */
static inline uint64_t mdj_lib_ram(const mdj_lib_t *L) {
  uint64_t n = (uint64_t)L->cap_t * sizeof *L->t;
  n += ((uint64_t)L->cap_art + L->cap_alb + L->cap_key) * sizeof *L->artists;
  n += (uint64_t)L->cap_pl * sizeof *L->pl + (uint64_t)L->cap_ple * sizeof *L->ple;
  return n + (uint64_t)L->cap_art_rows * sizeof *L->art + (uint64_t)L->cap_rest * sizeof *L->rest;
}

#define MDJ_LIB_RAM_MAX                                                                                       \
  (MDJ_MAXTRACKS * sizeof(mdj_track_t) + (2 * MDJ_MAXNAMES + MDJ_MAXKEYS) * sizeof(mdj_name_t) +              \
   MDJ_MAXPL * sizeof(mdj_playlist_t) + MDJ_MAXPLE * sizeof(mdj_plentry_t) + MDJ_MAXART * sizeof(mdj_art_t) + \
   MDJ_MAXREST * sizeof(mdj_rest_t))

/* room for one more row in *arr (n used of *cap): doubles from 32 up to max; 0 = there is room, -1 = at max or out of
 * memory (the row is left out, and its caller counts it: mdj_lib_left_t) */
__attribute__((noinline, unused)) static int mdj_lib_room(void **arr, uint32_t n, uint32_t *cap, size_t elem,
                                                          uint32_t max) {
  if (n < *cap)
    return 0;
  if (*cap >= max)
    return -1;
  uint32_t nc = *cap ? *cap * 2 : 32;
  if (nc > max)
    nc = max;
  void *p = realloc(*arr, (size_t)nc * elem);
  if (!p)
    return -1;
  *arr = p;
  *cap = nc;
  return 0;
}

/* the rows found and no more: realloc down (an array with no rows is freed: every reader is bounded by its count) */
__attribute__((noinline, unused)) static void mdj_lib_trim(void **arr, uint32_t n, uint32_t *cap, size_t elem) {
  if (!n) {
    free(*arr);
    *arr = 0;
    *cap = 0;
    return;
  }
  if (n == *cap)
    return;
  void *p = realloc(*arr, (size_t)n * elem);
  if (p) {
    *arr = p;
    *cap = n;
  }
}

/* DeviceSQL string -> UTF-8. crate-digger device_sql_string: first byte = length_and_kind.
 *  odd  : short ASCII, (b>>1)-1 chars follow (up to 126)
 *  0x40 : long ASCII  — u16 LE total length @+1, pad @+3, text @+4 (length-4 bytes)
 *  0x90 : long UTF-16LE — same header, UTF-16LE text @+4 (used for any non-ASCII title/artist) */
__attribute__((noinline, unused)) static void pdb_string(const uint8_t *d, uint32_t n, uint32_t pos, char *out,
                                                         int cap) {
  out[0] = 0;
  if (pos + 4 > n)
    return;
  uint8_t b = d[pos];
  if (b & 1) {
    int ln = (b >> 1) - 1;
    if (ln < 0)
      ln = 0;
    if (ln > cap - 1)
      ln = cap - 1;
    if ((uint32_t)ln > n - pos - 1)
      ln = (int)(n - pos - 1);
    memcpy(out, d + pos + 1, ln);
    out[ln] = 0;
    return;
  }
  int ln = mdj_le16(d + pos + 1) - 4;
  if (ln < 0)
    ln = 0;
  if ((uint32_t)ln > n - pos - 4)
    ln = (int)(n - pos - 4);
  const uint8_t *p = d + pos + 4;
  if (b == 0x40) {
    if (ln > cap - 1)
      ln = cap - 1;
    memcpy(out, p, ln);
    out[ln] = 0;
    return;
  }
  if (b == 0x90) {
    int o = 0;
    for (int i = 0; i + 1 < ln && o < cap - 4; i += 2) {
      uint32_t c = p[i] | (p[i + 1] << 8);
      if (!c)
        break;
      if (c >= 0xD800 && c < 0xE000)
        c = mdj_text_pair(c, i + 3 < ln ? p[i + 2] | (p[i + 3] << 8) : 0, &i);
      o += mdj_text_put(out + o, c);
    }
    out[o] = 0;
    return;
  }
}

/* the pdb, one page at a time: page pi read into pg (kept while the next request is the same page); NULL past the end /
 * on a short read */
typedef struct {
  FILE *f;
  uint32_t npages, cur;
  int have;
  uint8_t pg[PDB_PAGE];
} pdb_src_t;

static inline const uint8_t *pdb_page(pdb_src_t *s, uint32_t pi) {
  if (pi >= s->npages)
    return 0;
  if (s->have && s->cur == pi)
    return s->pg;
  s->have = 0;
  if (!mdj_file_at(s->f, (uint64_t)pi * PDB_PAGE) || fread(s->pg, 1, PDB_PAGE, s->f) != PDB_PAGE)
    return 0;
  s->cur = pi;
  s->have = 1;
  return s->pg;
}

/* iterate present rows of ONE page (d = its PDB_PAGE bytes) via the end-of-page row index; cb(d, PDB_PAGE, row offset
 * in the page): places in a page, so 32 bits hold every sum of them */
typedef void (*pdb_rowcb)(const uint8_t *d, uint32_t n, uint32_t rp, void *u);

static inline void pdb_page_rows(const uint8_t *d, pdb_rowcb cb, void *u) {
  const uint32_t n = PDB_PAGE;
  /* the row slots to walk (crate-digger rekordbox_pdb.ksy, the page header): the low 13 bits of the little-endian
   * bytes 0x18-0x1a (num_row_offsets; the high 11 bits count the rows still present). The u16 at 0x22 is a
   * transaction field and no count: taken for one it loses rows. Index pages (page_flags 0x40 at 0x1b) hold no rows.
   * FINDINGS Addendum 57 */
  if (d[0x1b] & 0x40)
    return;
  uint32_t num_rows = ((uint32_t)d[0x18] | (uint32_t)d[0x19] << 8 | (uint32_t)d[0x1a] << 16) & 0x1fff;
  const uint32_t heap = 0x28;
  uint32_t ngroups = (num_rows + 15) / 16;
  /* row index (crate-digger row_group): group g ENDS at page_end - g*0x24; its presence flags are at end-4 and row r's
   * heap offset at end-(6+2r), i.e. the offsets run BACKWARDS from the end. Read forwards, a group that is only partly
   * filled pairs its flags with the wrong slots, and its rows are lost */
  for (uint32_t g = 0; g < ngroups && (g + 1) * 0x24 <= PDB_PAGE - heap; g++) {
    uint32_t gend = PDB_PAGE - g * 0x24;
    uint16_t flags = mdj_le16(d + gend - 4);
    for (uint32_t r = 0; r < 16; r++) {
      uint32_t idx = g * 16 + r;
      if (idx >= num_rows)
        break;
      if (!(flags & (1 << r)))
        continue;
      /* rows need >= 24 B of fixed fields */
      uint32_t rp = heap + mdj_le16(d + gend - 6 - 2 * r);
      if (rp + 24 <= n)
        cb(d, n, rp, u);
    }
  }
}

/* a table's rows: its chain of pages followed from the first to where it ends; a chain longer than the file has
 * pages is a loop (a corrupt file): stop there. 1 when the chain came by the page `last`, which the header names as
 * the table's last (in a good export it always does, and ends on an empty page after it); 0: some of the table is
 * missing */
static inline int pdb_walk_table(pdb_src_t *s, uint32_t first, uint32_t last, pdb_rowcb cb, void *u) {
  int whole = 0;
  uint32_t pi = first, guard = 0;
  while (pi && pi < s->npages && guard++ <= s->npages) {
    const uint8_t *p = pdb_page(s, pi);
    if (!p)
      break;
    if (pi == last)
      whole = 1;
    uint32_t next = mdj_le32(p + 0x0c);
    pdb_page_rows(p, cb, u);
    if (next == pi)
      break;
    pi = next;
  }
  return whole;
}

typedef struct {
  mdj_lib_t *L;
  int kind;
} pdb_ctx_t;

/* What of a track's two paths does not fit its row, put beside the rows: 1, or 0 where it finds no room. path_at,
 * anlz_at: where the page has them. A path longer than the system opens (PATH_MAX) is cut there: nothing can be read by
 * such a name */
__attribute__((noinline)) static int pdb_track_rest(mdj_lib_t *L, mdj_track_t *t, const uint8_t *d, uint32_t n,
                                                    uint32_t path_at, uint32_t anlz_at) {
  char path[PATH_MAX], anlz[PATH_MAX];
  pdb_string(d, n, path_at, path, sizeof path);
  pdb_string(d, n, anlz_at, anlz, sizeof anlz);
  const char *const rest[2] = {path + strlen(t->path), anlz + strlen(t->anlz)};
  const size_t size[2] = {strlen(rest[0]) + 1, strlen(rest[1]) + 1};
  /* (both just fill their fields) */
  if (size[0] + size[1] == 2)
    return 1;
  const uint32_t first = L->nrest,
                 end = first + (uint32_t)((size[0] + size[1] + sizeof *L->rest - 1) / sizeof *L->rest);
  while (L->nrest < end) {
    if (mdj_lib_room((void **)&L->rest, L->nrest, &L->cap_rest, sizeof *L->rest, MDJ_MAXREST)) {
      L->nrest = first;
      return 0;
    }
    L->nrest++;
  }
  char *to = (char *)(L->rest + first);
  memcpy(to, rest[0], size[0]);
  memcpy(to + size[0], rest[1], size[1]);
  t->rest = (uint16_t)(first + 1);
  return 1;
}

static void pdb_track_cb(const uint8_t *d, uint32_t n, uint32_t rp, void *u) {
  pdb_ctx_t *c = u;
  mdj_lib_t *L = c->L;
  if (rp + 136 > n)
    return;
  mdj_track_t t;
  memset(&t, 0, sizeof t);
  t.bpm100 = mdj_le32(d + rp + 0x38);
  t.id = mdj_le32(d + rp + 0x48);
  t.duration = mdj_le16(d + rp + 0x54);
  t.artist_id = mdj_le32(d + rp + 0x44);
  /* crate-digger track_row: artwork_id@0x1c, key_id@0x20, album_id@0x40 (0x28/0x30 are label_id/bitrate) */
  t.album_id = mdj_le32(d + rp + 0x40);
  t.key_id = mdj_le32(d + rp + 0x20);
  t.artwork_id = mdj_le32(d + rp + 0x1c);
  uint16_t so[21];
  for (int k = 0; k < 21; k++)
    so[k] = mdj_le16(d + rp + 94 + (2 * k));
/* where the page has the row's text k (n: it has none) */
#define AT(k) (so[k] > 0 && so[k] < PDB_PAGE ? rp + so[k] : n)
  const uint32_t anlz_at = AT(14), title_at = AT(17), path_at = AT(20);
#undef AT
  pdb_string(d, n, anlz_at, t.anlz, sizeof t.anlz);
  pdb_string(d, n, title_at, t.title, sizeof t.title);
  pdb_string(d, n, path_at, t.path, sizeof t.path);
  if (!t.id || (!t.path[0] && !t.title[0]) || t.bpm100 > 100000)
    return;
  /* dedupe */
  for (uint32_t i = 0; i < L->n; i++)
    if (L->t[i].id == t.id)
      return;
  if (mdj_lib_room((void **)&L->t, L->n, &L->cap_t, sizeof *L->t, MDJ_MAXTRACKS)) {
    L->left.tracks++; /* (one whose row stands twice counts twice: it is not kept to compare with) */
    return;
  }
  /* (pdb_string stops up to four bytes before a field's end: with a byte there the text may go on) */
  const int full = t.path[sizeof t.path - 5] || t.anlz[sizeof t.anlz - 5];
  if (full && !pdb_track_rest(L, &t, d, n, path_at, anlz_at)) {
    L->left.tracks++; /* (a track that cannot be opened is no use in the list: it is told as one that is missing) */
    return;
  }
  L->t[L->n++] = t;
}

/* the whole path of a track's sound, or of its analysis (anlz 1), after `root`: its stick's folder, or the other
 * player's (app_root) */
__attribute__((noinline, unused)) static void mdj_lib_file(const mdj_lib_t *L, const mdj_track_t *t, int anlz,
                                                           const char *root, char *out, size_t cap) {
  const char *rest = t->rest ? L->rest[t->rest - 1].text : "";
  /* (the sound's comes first) */
  if (t->rest && anlz)
    rest += strlen(rest) + 1;
  snprintf(out, cap, "%s%s%s", root, anlz ? t->anlz : t->path, rest);
}

static void pdb_name_cb(const uint8_t *d, uint32_t n, uint32_t rp, void *u) {
  pdb_ctx_t *c = u;
  mdj_lib_t *L = c->L;
  mdj_name_t e;
  memset(&e, 0, sizeof e);
  /* artist/album/key rows: id @+4 (artist/album) or @+0 (key), name offset byte @+... (crate-digger) */
  if (c->kind == 2) {
    /* artist_row: subtype 0x64 = far name offset */
    e.id = mdj_le32(d + rp + 4);
    uint16_t sub = mdj_le16(d + rp);
    uint32_t ofs = (sub == 0x64) ? mdj_le16(d + rp + 10) : d[rp + 9];
    if (rp + ofs < n)
      pdb_string(d, n, rp + ofs, e.name, sizeof e.name);
    if (!mdj_lib_room((void **)&L->artists, L->nart, &L->cap_art, sizeof e, MDJ_MAXNAMES))
      L->artists[L->nart++] = e;
    else
      L->left.names++;
  } else if (c->kind == 3) {
    /* album_row: id @0xc (artist_id @8) */
    e.id = mdj_le32(d + rp + 12);
    uint8_t ofs = d[rp + 21];
    if (rp + ofs < n)
      pdb_string(d, n, rp + ofs, e.name, sizeof e.name);
    if (!mdj_lib_room((void **)&L->albums, L->nalb, &L->cap_alb, sizeof e, MDJ_MAXNAMES))
      L->albums[L->nalb++] = e;
    else
      L->left.names++;
  } else if (c->kind == 7) {
    if (!mdj_lib_room((void **)&L->pl, L->npl, &L->cap_pl, sizeof *L->pl, MDJ_MAXPL)) {
      mdj_playlist_t *pl = &L->pl[L->npl++];
      pl->parent = mdj_le32(d + rp);
      pl->sort = mdj_le32(d + rp + 8);
      pl->id = mdj_le32(d + rp + 12);
      pl->is_folder = mdj_le32(d + rp + 16) != 0;
      pl->ntracks = 0;
      pdb_string(d, n, rp + 20, pl->name, sizeof pl->name);
    } else
      L->left.playlists++;
  } else if (c->kind == 8) {
    if (!mdj_lib_room((void **)&L->ple, L->nple, &L->cap_ple, sizeof *L->ple, MDJ_MAXPLE)) {
      mdj_plentry_t *pe = &L->ple[L->nple++];
      pe->idx = mdj_le32(d + rp);
      pe->track_id = mdj_le32(d + rp + 4);
      pe->playlist_id = mdj_le32(d + rp + 8);
    } else
      L->left.entries++;
  } else if (c->kind == 5) {
    e.id = mdj_le32(d + rp);
    pdb_string(d, n, rp + 8, e.name, sizeof e.name);
    if (!mdj_lib_room((void **)&L->keys, L->nkey, &L->cap_key, sizeof e, MDJ_MAXKEYS))
      L->keys[L->nkey++] = e;
    else
      L->left.names++;
  } else if (c->kind == 13) {
    if (mdj_lib_room((void **)&L->art, L->nart_rows, &L->cap_art_rows, sizeof *L->art, MDJ_MAXART))
      L->left.covers++;
    else {
      mdj_art_t *a = &L->art[L->nart_rows];
      a->id = mdj_le32(d + rp);
      a->path[0] = 0;
      pdb_string(d, n, rp + 4, a->path, sizeof a->path);
      if (a->id && a->path[0])
        L->nart_rows++;
    }
  }
}

/* each track's artist, album and key, found through the table's (id, index) pairs, sorted once: the first row of an id
 * in the table's order. A pass over the tables for each track would cost 48 M ARM instructions for
 * 4,000 tracks over 2,000 artists and 2,000 albums, on the main loop at a mount. The pairs are the caller's array, on
 * its stack (mdj_lib_load says why) */
static int mdj_lib_paircmp(const void *a, const void *b) {
  const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b;
  return x[0] < y[0] ? -1 : x[0] > y[0] ? 1 : x[1] < y[1] ? -1 : x[1] > y[1];
}

static void mdj_lib_pairs(const mdj_name_t *a, uint32_t n, uint32_t *s) {
  for (uint32_t i = 0; i < n; i++) {
    s[2 * i] = a[i].id;
    s[2 * i + 1] = i;
  }
  qsort(s, n, 2 * sizeof *s, mdj_lib_paircmp);
}

__attribute__((noinline, unused)) static const char *mdj_lib_name_s(const mdj_name_t *a, const uint32_t *s, uint32_t n,
                                                                    uint32_t id) {
  uint32_t lo = 0, hi = n;
  while (lo < hi) {
    uint32_t m = (lo + hi) / 2;
    if (s[2 * m] < id)
      lo = m + 1;
    else
      hi = m;
  }
  return lo < n && s[2 * lo] == id ? a[s[2 * lo + 1]].name : "";
}

/* artwork path on the stick for an artwork_id ("" if none) */
__attribute__((noinline, unused)) static const char *mdj_lib_artwork_path(const mdj_lib_t *L, uint32_t artwork_id) {
  if (!artwork_id || !L->art)
    return "";
  for (uint32_t i = 0; i < L->nart_rows; i++)
    if (L->art[i].id == artwork_id)
      return L->art[i].path;
  return "";
}

__attribute__((noinline, unused)) static void mdj_lib_free(mdj_lib_t *L) {
  free(L->t);
  free(L->artists);
  free(L->albums);
  free(L->keys);
  free(L->pl);
  free(L->ple);
  free(L->art);
  free(L->rest);
  memset(L, 0, sizeof *L);
}

/* (by the id) */
static int mdj_lib_idcmp(const void *a, const void *b) {
  uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
  return x < y ? -1 : x > y;
}

/* the names that lists are sorted by, their accents put to their letters (FINDINGS Addendum 104 §3); a path stays as
 * the stick has it */
__attribute__((noinline, unused)) static void mdj_lib_join(mdj_lib_t *L) {
  for (uint32_t i = 0; i < L->n; i++)
    mdj_text_join(L->t[i].title);
  for (uint32_t i = 0; i < L->nart; i++)
    mdj_text_join(L->artists[i].name);
}

/* reads the library at pdb_path into L. The number of its tracks, or -1 when there is no file to read: it is not there,
 * too short for a header, or longer than MDJ_FILE_MAX. With no track in it (an empty or a damaged export) everything is
 * freed and the answer is 0, with L->left saying what is missing: a caller that tries again every second must not leak,
 * for with mlockall each lost copy would be locked RAM */
static inline int mdj_lib_load(mdj_lib_t *L, const char *pdb_path) {
  memset(L, 0, sizeof *L);
  FILE *f = fopen(pdb_path, "rb");
  if (!f)
    return -1;
  struct stat st;
  if (fstat(fileno(f), &st) || st.st_size < 0x1c || st.st_size > (off_t)MDJ_FILE_MAX) {
    fclose(f);
    return -1;
  }

  /* (8 KB, off the stack: the LINK job thread runs this too) */
  struct {
    pdb_src_t s;
    uint8_t h[PDB_PAGE];
  } *w = malloc(sizeof *w);

  if (!w) {
    fclose(f);
    return -1;
  }
  w->s.f = f;
  w->s.npages = (uint32_t)(st.st_size / PDB_PAGE);
  w->s.have = 0;
  w->s.cur = 0;
  /* the header and its table list: the first page */
  uint32_t hn = (uint32_t)fread(w->h, 1, PDB_PAGE, f);
  if (hn < 0x1c) {
    free(w);
    fclose(f);
    return -1;
  }
  uint32_t numtab = mdj_le32(w->h + 8);
  if (numtab > (hn - 0x1c) / 16)
    numtab = (hn - 0x1c) / 16;
  pdb_ctx_t c = {L, 0}; /* (every array starts empty and grows: mdj_lib_room) */
  /* the types looked at, a bit each: an export has one table of each, and a damaged header full of them would have the
   * whole file read once for every one */
  uint32_t walked = 0;
  for (uint32_t i = 0; i < numtab; i++) {
    const uint8_t *tab = w->h + 0x1c + i * 16; /* type, (a page to come), first page, last page */
    uint32_t type = mdj_le32(tab), first = mdj_le32(tab + 8), last = mdj_le32(tab + 12);
    if (type != 0 && type != 2 && type != 3 && type != 5 && type != 7 && type != 8 && type != 13)
      continue;
    if (walked >> type & 1)
      continue;
    walked |= 1u << type;
    c.kind = (int)type;
    if (!pdb_walk_table(&w->s, first, last, type ? pdb_name_cb : pdb_track_cb, &c))
      L->left.broken++;
  }
  free(w);
  fclose(f);
  /* (its tracks' table is not even named: an empty export has one) */
  if (!(walked & 1))
    L->left.broken++;
  if (!L->n) {
    const mdj_lib_left_t left = L->left; /* (why there is none is the caller's to say) */
    mdj_lib_free(L);
    L->left = left;
    return 0;
  }
  mdj_lib_trim((void **)&L->t, L->n, &L->cap_t, sizeof *L->t);
  mdj_lib_trim((void **)&L->artists, L->nart, &L->cap_art, sizeof *L->artists);
  mdj_lib_trim((void **)&L->albums, L->nalb, &L->cap_alb, sizeof *L->albums);
  mdj_lib_trim((void **)&L->keys, L->nkey, &L->cap_key, sizeof *L->keys);
  mdj_lib_trim((void **)&L->pl, L->npl, &L->cap_pl, sizeof *L->pl);
  mdj_lib_trim((void **)&L->ple, L->nple, &L->cap_ple, sizeof *L->ple);
  mdj_lib_trim((void **)&L->art, L->nart_rows, &L->cap_art_rows, sizeof *L->art);
  mdj_lib_trim((void **)&L->rest, L->nrest, &L->cap_rest, sizeof *L->rest);
  mdj_lib_join(L);
  /* playlists in rekordbox order (sort_order within parent) */
  for (uint32_t i = 1; i < L->npl; i++) {
    mdj_playlist_t k = L->pl[i];
    uint32_t j = i;
    while (j > 0 &&
           (L->pl[j - 1].parent > k.parent || (L->pl[j - 1].parent == k.parent && L->pl[j - 1].sort > k.sort))) {
      L->pl[j] = L->pl[j - 1];
      j--;
    }
    L->pl[j] = k;
  }
  /* each playlist's entries, counted once: the browser would else pass over every entry for each row shown (up to 18 x
   * 16,384 a frame: 1.5 M of the frame's 2.2 M ARM instructions). By id, as mdj_lib_playlist_count counts: two
   * playlists of one id both get its entries.
   *
   * No heap block for this list, nor for the names' pairs below. zig's allocator (its SmpAllocator, behind malloc)
   * takes a slab of 64 KiB the first time a size class is used and never gives it back, and mlockall locks what is
   * mapped: small blocks in three classes cost 192 kB for good. So the counts live in the rows (ntracks), and the
   * sorted (id, index) lists on the stack: 2 KiB at MDJ_MAXPL here, 16 KiB at MDJ_MAXNAMES below, one table at a time.
   * FINDINGS Addendum 99 §2.1 */
  {
    uint32_t s[2 * MDJ_MAXPL];
    for (uint32_t i = 0; i < L->npl; i++) {
      s[2 * i] = L->pl[i].id;
      s[2 * i + 1] = i;
      L->pl[i].ntracks = 0;
    }
    qsort(s, L->npl, 2 * sizeof *s, mdj_lib_idcmp);
    for (uint32_t e = 0; e < L->nple; e++) {
      uint32_t id = L->ple[e].playlist_id, lo = 0, hi = L->npl;
      while (lo < hi) {
        uint32_t m = (lo + hi) / 2;
        if (s[2 * m] < id)
          lo = m + 1;
        else
          hi = m;
      }
      /* (on the first of the playlists with that id in s's order) */
      if (lo < L->npl && s[2 * lo] == id)
        L->pl[s[2 * lo + 1]].ntracks++;
    }
    /* (the others of that id: the same count) */
    for (uint32_t k = 1; k < L->npl; k++)
      if (s[2 * k] == s[2 * k - 2])
        L->pl[s[2 * k + 1]].ntracks = L->pl[s[2 * k - 1]].ntracks;
    L->pl_counted = 1;
  }
  /* resolve names into tracks, one table's pairs at a time */
  {
    uint32_t s[2 * MDJ_MAXNAMES];
    mdj_lib_pairs(L->artists, L->nart, s);
    for (uint32_t i = 0; i < L->n; i++)
      strncpy(L->t[i].artist, mdj_lib_name_s(L->artists, s, L->nart, L->t[i].artist_id), sizeof L->t[i].artist - 1);
    mdj_lib_pairs(L->albums, L->nalb, s);
    for (uint32_t i = 0; i < L->n; i++)
      strncpy(L->t[i].album, mdj_lib_name_s(L->albums, s, L->nalb, L->t[i].album_id), sizeof L->t[i].album - 1);
    mdj_lib_pairs(L->keys, L->nkey, s);
    for (uint32_t i = 0; i < L->n; i++)
      strncpy(L->t[i].key, mdj_lib_name_s(L->keys, s, L->nkey, L->t[i].key_id), sizeof L->t[i].key - 1);
  }
  return (int)L->n;
}

/* what is missing from a library cut short, for the player's message (the deck's screen shows 39 characters of one): 1,
 * or 0 for a whole library. The covers left out are in the log alone: a track without its cover is found and played as
 * any other */
static inline int mdj_lib_left_text(const mdj_lib_t *L, char *out, size_t cap) {
  const mdj_lib_left_t *x = &L->left;
  if (x->broken)
    snprintf(out, cap, "LIBRARY FILE DAMAGED: PARTS MISSING");
  else if (x->tracks)
    snprintf(out, cap, "LIBRARY: ONLY %u OF %u TRACKS", L->n, L->n + x->tracks);
  else if (x->playlists)
    snprintf(out, cap, "LIBRARY: ONLY %u OF %u PLAYLISTS", L->npl, L->npl + x->playlists);
  else if (x->entries)
    snprintf(out, cap, "LIBRARY: SOME PLAYLISTS CUT SHORT");
  else if (x->names)
    snprintf(out, cap, "LIBRARY: SOME ARTISTS OR ALBUMS MISSING");
  else
    return 0;
  return 1;
}

/* ---- sorting (by title / artist / bpm) ---- */
__attribute__((noinline)) static int cmp_title(const void *a, const void *b) {
  const mdj_track_t *x = (const mdj_track_t *)a, *y = (const mdj_track_t *)b;
  const int r = mdj_text_cmp(x->title, y->title);
  return r ? r : x->id < y->id ? -1 : x->id > y->id; /* (an id has 32 bits: a difference of two may not fit) */
}

static int cmp_artist(const void *a, const void *b) {
  int r = mdj_text_cmp(((const mdj_track_t *)a)->artist, ((const mdj_track_t *)b)->artist);
  if (r)
    return r;
  return cmp_title(a, b);
}

static int cmp_bpm(const void *a, const void *b) {
  uint32_t x = ((const mdj_track_t *)a)->bpm100, y = ((const mdj_track_t *)b)->bpm100;
  if (x != y)
    return x < y ? -1 : 1;
  return cmp_title(a, b);
}

static int cmp_key(const void *a, const void *b) {
  int r = mdj_text_cmp(((const mdj_track_t *)a)->key, ((const mdj_track_t *)b)->key);
  if (r)
    return r;
  return cmp_title(a, b);
}

/* the rows sorted through pointers to them, then each moved once to its place. qsort on the rows themselves swaps the
 * 484-byte rows byte by byte (zig's libc does): 88 % of a sort's 109 M ARM instructions for 4,000 tracks, on the main
 * loop at a mount, a SORT and a source's opening. The comparators end on the id, so the order is the same. The pointers
 * stand on the stack (16 KiB at MDJ_MAXTRACKS on the unit), for a heap block could cost a slab (mdj_lib_load). A
 * library of more rows, which the parser never makes, is sorted by the rows themselves */
static int cmpp_title(const void *a, const void *b) {
  return cmp_title(*(const mdj_track_t *const *)a, *(const mdj_track_t *const *)b);
}

static int cmpp_artist(const void *a, const void *b) {
  return cmp_artist(*(const mdj_track_t *const *)a, *(const mdj_track_t *const *)b);
}

static int cmpp_bpm(const void *a, const void *b) {
  return cmp_bpm(*(const mdj_track_t *const *)a, *(const mdj_track_t *const *)b);
}

static int cmpp_key(const void *a, const void *b) {
  return cmp_key(*(const mdj_track_t *const *)a, *(const mdj_track_t *const *)b);
}

__attribute__((noinline, unused)) static void mdj_lib_sort(mdj_lib_t *L, int mode) {
  uint32_t n = L->n;
  if (n < 2)
    return;
  const mdj_track_t *p[MDJ_MAXTRACKS];
  if (n > MDJ_MAXTRACKS) {
    qsort(L->t, n, sizeof(mdj_track_t), mode == 1 ? cmp_artist : mode == 2 ? cmp_bpm : mode == 3 ? cmp_key : cmp_title);
    return;
  }
  for (uint32_t i = 0; i < n; i++)
    p[i] = &L->t[i];
  qsort(p, n, sizeof *p, mode == 1 ? cmpp_artist : mode == 2 ? cmpp_bpm : mode == 3 ? cmpp_key : cmpp_title);
  /* place j takes the row p[j] points at: each cycle with one row held aside */
  mdj_track_t tmp;
  for (uint32_t i = 0; i < n; i++) {
    if (p[i] == &L->t[i])
      continue;
    tmp = L->t[i];
    uint32_t j = i;
    for (;;) {
      uint32_t k = (uint32_t)(p[j] - L->t);
      p[j] = &L->t[j];
      if (k == i) {
        L->t[j] = tmp;
        break;
      }
      L->t[j] = L->t[k];
      j = k;
    }
  }
}

#define MDJ_SORT_N 4
static const char *const mdj_sort_names[MDJ_SORT_N] = {"TITLE", "ARTIST", "BPM", "KEY"};
