/* anlz_read — native (ARMv5) rekordbox analysis reader.
 * Per ANLZ: PPTH (path) + PQTZ (beatgrid) + PCOB/PCO2 (cues/loops) -> one combined
 * .cross.xml that cdmp_next imports (matched by Location basename).
 * Usage: anlz_read OUT.cross.xml  file1.DAT [file2.DAT ...] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint32_t be32(const uint8_t *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint16_t be16(const uint8_t *p) {
  return (uint16_t)((p[0] << 8) | p[1]);
}

static void xml_escape_utf16be(FILE *x, const uint8_t *p, uint32_t nbytes) {
  for (uint32_t i = 0; i + 1 < nbytes; i += 2) {
    uint32_t c = be16(p + i);
    if (!c)
      break;
    if (c == '&')
      fputs("&amp;", x);
    else if (c == '<')
      fputs("&lt;", x);
    else if (c == '>')
      fputs("&gt;", x);
    else if (c == '"')
      fputs("&quot;", x);
    else if (c == '\\')
      /* normalise separators */
      fputc('/', x);
    else if (c < 0x80)
      fputc((int)c, x);
    else if (c < 0x800) {
      fputc(0xC0 | (c >> 6), x);
      fputc(0x80 | (c & 0x3F), x);
    } else {
      fputc(0xE0 | (c >> 12), x);
      fputc(0x80 | ((c >> 6) & 0x3F), x);
      fputc(0x80 | (c & 0x3F), x);
    }
  }
}

static int process(const char *path, FILE *x, int track_id) {
  FILE *f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "skip %s\n", path);
    return 0;
  }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *d = (uint8_t *)malloc(n);
  if (fread(d, 1, n, f) != (size_t)n) {
    free(d);
    fclose(f);
    return 0;
  }
  fclose(f);
  if (n < 16 || memcmp(d, "PMAI", 4)) {
    free(d);
    return 0;
  }
  const uint8_t *ppth = NULL;
  uint32_t ppth_len = 0;
  uint32_t first_bpm = 0, first_ms = 0;
  int have_grid = 0;

  /* cue buffer (defer writing until after TRACK open) */
  struct {
    int type;
    uint32_t t, loop;
    int num;
  } cue[64];

  int ncue = 0;
  long off = be32(d + 4);
  while (off + 12 <= n) {
    const uint8_t *t = d + off;
    uint32_t tlh = be32(t + 4), tlt = be32(t + 8);
    if (tlt < 12 || off + (long)tlt > n)
      break;
    if (!memcmp(t, "PPTH", 4)) {
      ppth_len = be32(t + 0x0c);
      ppth = t + 0x10;
    } else if (!memcmp(t, "PQTZ", 4)) {
      uint32_t cnt = be32(t + 0x14);
      const uint8_t *e = t + 0x18;
      for (uint32_t i = 0; i < cnt && e + 8 <= t + tlt; i++, e += 8) {
        if (!have_grid) {
          first_bpm = be16(e + 2);
          first_ms = be32(e + 4);
          have_grid = 1;
        }
      }
    } else if (!memcmp(t, "PCOB", 4) || !memcmp(t, "PCO2", 4)) {
      const uint8_t *e = t + tlh;
      while (e + 12 <= t + tlt) {
        uint32_t elt = be32(e + 8);
        if ((!memcmp(e, "PCPT", 4) || !memcmp(e, "PCP2", 4)) && e + 0x28 <= t + tlt && ncue < 64) {
          uint32_t hot = be32(e + 0x0c), tm = be32(e + 0x20), loop = be32(e + 0x24);
          uint8_t ty = e[0x1c];
          cue[ncue].type = (ty == 2 || loop != 0xffffffff) ? 4 : 0; /* anlz 2=loop ->xml4 ; else cue ->0 */
          cue[ncue].t = tm;
          cue[ncue].loop = loop;
          cue[ncue].num = hot ? (int)hot - 1 : -1;
          ncue++;
        }
        if (elt < 12)
          break;
        e += elt;
      }
    }
    off += tlt;
  }
  /* emit one TRACK */
  fprintf(x, "  <TRACK TrackID=\"%d\" Location=\"file://localhost", track_id);
  if (ppth && ppth_len)
    xml_escape_utf16be(x, ppth, ppth_len);
  else
    fputs("/unknown", x);
  fprintf(x, "\">\n");
  if (have_grid)
    fprintf(x, "   <TEMPO Inizio=\"%.3f\" Bpm=\"%.2f\" Metro=\"4/4\" Battito=\"1\"/>\n", first_ms / 1000.0,
            first_bpm / 100.0);
  for (int i = 0; i < ncue; i++) {
    fprintf(x, "   <POSITION_MARK Name=\"\" Type=\"%d\" Start=\"%.3f\" Num=\"%d\"", cue[i].type, cue[i].t / 1000.0,
            cue[i].num);
    if (cue[i].type == 4 && cue[i].loop != 0xffffffff)
      fprintf(x, " End=\"%.3f\"", cue[i].loop / 1000.0);
    fprintf(x, "/>\n");
  }
  fprintf(x, "  </TRACK>\n");
  fprintf(stderr, "  track %d: grid=%s bpm=%.2f cues=%d  (%.*s)\n", track_id, have_grid ? "yes" : "no",
          first_bpm / 100.0, ncue, 0, "");
  free(d);
  return 1;
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: %s OUT.cross.xml file1.DAT [...]\n", argv[0]);
    return 2;
  }
  FILE *x = fopen(argv[1], "wb");
  if (!x) {
    perror("out");
    return 1;
  }
  fprintf(x, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DJ_PLAYLISTS Version=\"1.0.0\">\n");
  fprintf(x, " <COLLECTION Entries=\"%d\">\n", argc - 2);
  int id = 1, ok = 0;
  for (int i = 2; i < argc; i++)
    ok += process(argv[i], x, id++);
  fprintf(x, " </COLLECTION>\n</DJ_PLAYLISTS>\n");
  fclose(x);
  fprintf(stderr, "wrote %s: %d tracks\n", argv[1], ok);
  return 0;
}
