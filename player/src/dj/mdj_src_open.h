/* mdj_src_open.h — what the player uses of a source: opened by what is in it, decoded, moved, gone with the stick and
 * opened again. A piece of mdj_src.h, which alone includes it. */

/* ---- the common API ---- */
static inline void mdj_src_close(mdj_src_t *s) {
  if (!s)
    return;
  if (s->kind == MDJ_SRC_MP3)
    mdj_mp3_close(&s->mp3);
  if (s->kind == MDJ_SRC_WAV || s->kind == MDJ_SRC_AIFF) {
    if (s->pcm.f)
      fclose(s->pcm.f);
    free(s->pcm.raw);
  }
  if (s->kind == MDJ_SRC_FLAC) {
    if (s->flac.fl)
      drflac_close(s->flac.fl);
    if (s->flac.f)
      fclose(s->flac.f);
    free(s->flac.tmp);
    free(s->flac.probe);
  }
  memset(s, 0, sizeof *s);
}

static inline int mdj_src_sniff(const uint8_t *h) {
  if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4))
    return MDJ_SRC_WAV;
  if (!memcmp(h, "FORM", 4) && (!memcmp(h + 8, "AIFF", 4) || !memcmp(h + 8, "AIFC", 4)))
    return MDJ_SRC_AIFF;
  if (!memcmp(h, "fLaC", 4))
    return MDJ_SRC_FLAC;
  return MDJ_SRC_MP3; /* a frame sync, or nothing we know: mdj_mp3_open decides */
}

/* an ID3v2 tag in front of anything (taggers put them on FLAC and even WAV/AIFF; the FLAC spec says to skip them): its
 * total size, else 0 */
static inline uint32_t mdj_src_id3_len(const uint8_t *h) {
  if (memcmp(h, "ID3", 3) || h[3] == 0xff || h[4] == 0xff || (h[6] | h[7] | h[8] | h[9]) & 0x80)
    return 0;
  return mdj_mp3_id3_len(h);
}

/* the highest sample rate that is played. More is too much for the unit's core: a 24/192 FLAC takes 42 M instructions a
 * second to decode, an MP3 20 M (counted under qemu-arm). And a header that says millions is damaged: the sums in the
 * window and the clock would wrap. FINDINGS Addendum 54 */
#define MDJ_SRC_MAX_RATE   192000
/* the most frames a track may have: 13.5 hours at 44.1 kHz. A longer claim is cut to it. The player counts frames in 32
 * bits, but a FLAC's header has 36 for its length: a damaged one near 2^32 would wrap where frames are added up, and
 * the minute marks under the waveform would be drawn for ever */
#define MDJ_SRC_MAX_FRAMES 0x7fffffff
#define MDJ_SRC_ERR_RATE   (-2) /* mdj_src_open: the file is audio, at a rate above MDJ_SRC_MAX_RATE */
/* mdj_src_open: a read of the file failed, as the stick is gone, or the other player's file service. That is no fault
 * of the track, and what was read so far is not played as if it were all of it */
#define MDJ_SRC_ERR_IO     (-3)

/* the first bytes of an open file: its kind, or -1 when they cannot be read or it is longer than a reader takes. *len
 * is its length, *skip the length of an ID3v2 tag in front, behind which was looked */
static inline int src_sniff_open(FILE *f, uint64_t *len, uint64_t *skip) {
  uint8_t h[12];
  if (fread(h, 1, 12, f) != 12)
    return -1;
  if (!mdj_file_len(f, len))
    return -1;
  *skip = mdj_src_id3_len(h);
  if (*skip && *skip + 12 <= *len) { /* look past the tag */
    if (!mdj_file_at(f, *skip) || fread(h, 1, 12, f) != 12)
      return -1;
  }
  return mdj_src_sniff(h);
}

static inline int mdj_src_open_any(mdj_src_t *s, const char *path, int trim) {
  memset(s, 0, sizeof *s);
  FILE *f = mdj_fopen(path, "rb");
  if (!f)
    return -1;
  uint64_t len = 0, skip = 0;
  int kind = src_sniff_open(f, &len, &skip);
  if (kind < 0) {
    int io = ferror(f) != 0;
    fclose(f);
    return io ? MDJ_SRC_ERR_IO : -1;
  }
  int r = -1;
  if (kind == MDJ_SRC_MP3) {
    fclose(f);
    r = mdj_mp3_open(&s->mp3, path, trim);
    if (r == 0) {
      s->kind = kind;
      s->rate = s->mp3.rate;
      s->channels = s->mp3.channels;
      s->total = s->mp3.total;
      s->bits = 16;
      s->kase = s->mp3.kase;
    }
    return r == MDJ_MP3_ERR_IO ? MDJ_SRC_ERR_IO : r;
  }
  if (kind == MDJ_SRC_WAV)
    r = src_pcm_open_wav(s, f, len, skip);
  else if (kind == MDJ_SRC_AIFF)
    r = src_pcm_open_aiff(s, f, len, skip);
  else
    r = src_flac_open(s, f, len, skip);
  if (!r && kind == MDJ_SRC_FLAC)
    r = src_flac_begin(s);
  if (r) {
    int io = ferror(f) != 0;
    fclose(f);
    memset(s, 0, sizeof *s);
    return io ? MDJ_SRC_ERR_IO : -1;
  }
  s->kind = kind;
  s->pos = 0;
  return 0;
}

static inline int mdj_src_open(mdj_src_t *s, const char *path, int trim) {
  int r = mdj_src_open_any(s, path, trim);
  if (r)
    return r;
  /* (below 8 kHz the readers refuse it themselves) */
  if (s->rate < 8000 || s->rate > MDJ_SRC_MAX_RATE) {
    mdj_src_close(s);
    return MDJ_SRC_ERR_RATE;
  }
  if (s->total > MDJ_SRC_MAX_FRAMES)
    s->total = MDJ_SRC_MAX_FRAMES;
  return 0;
}

/* 1: the path ends in .mp3, in small or in large letters. mdj_src_rate_of does not open such a file, and the loader
 * need not ask for its rate */
static inline int mdj_src_path_mp3(const char *path) {
  size_t pl = strlen(path);
  return pl >= 4 && path[pl - 4] == '.' && (path[pl - 3] | 32) == 'm' && (path[pl - 2] | 32) == 'p' &&
         path[pl - 1] == '3';
}

/* the rate that a WAV, an AIFF or a FLAC says in its header. The loader asks before it lets go of the track that
 * plays. The file is opened only once for it, as over LINK each open is a connection.
 * 0 for an MP3: its rates end at 48 kHz, so one whose path says .mp3 is not even opened. (A file that lies about that
 * is judged by mdj_src_open.) 0 also where the file gives no rate, and errno says why:
 *   0                  an MP3, or bytes that only its reader can judge: the load will show it
 *   ETIMEDOUT, EIO     no answer: it could not be read
 *   EINVAL             it was read, and holds no sound that the player plays: damaged, or a compressed AIFF
 *   ENOENT and others  it does not open: it is not there */
static inline uint32_t mdj_src_rate_of(const char *path) {
  errno = 0;
  if (mdj_src_path_mp3(path))
    return 0;
  FILE *f = mdj_fopen(path, "rb");
  if (!f)
    return 0;
  uint64_t len = 0, skip = 0;
  int kind = src_sniff_open(f, &len, &skip);
  if (kind != MDJ_SRC_WAV && kind != MDJ_SRC_AIFF && kind != MDJ_SRC_FLAC) {
    int io = ferror(f) != 0;
    fclose(f);
    errno = io ? EIO : kind < 0 ? EINVAL : 0;
    return 0;
  }
  mdj_src_t t;
  memset(&t, 0, sizeof t);
  int r = kind == MDJ_SRC_WAV    ? src_pcm_open_wav(&t, f, len, skip)
          : kind == MDJ_SRC_AIFF ? src_pcm_open_aiff(&t, f, len, skip)
                                 : src_flac_open(&t, f, len, skip);
  if (r) {
    int io = ferror(f) != 0;
    fclose(f);
    errno = io ? EIO : EINVAL;
    return 0;
  }
  /* (f is closed with t) */
  t.kind = kind;
  uint32_t rate = t.rate;
  mdj_src_close(&t);
  errno = 0;
  return rate;
}

static inline int mdj_src_seek(mdj_src_t *s, int64_t pcm) {
  if (pcm < 0)
    pcm = 0;
  if (pcm > s->total)
    pcm = s->total;
  switch (s->kind) {
  case MDJ_SRC_MP3: {
    int r = mdj_mp3_seek(&s->mp3, pcm);
    s->pos = s->mp3.pos;
    s->io_error = s->mp3.io_error;
    return r;
  }
  /* (a frame's place is reckoned at the read) */
  case MDJ_SRC_WAV:
  case MDJ_SRC_AIFF:
    s->pos = pcm;
    return 0;
  case MDJ_SRC_FLAC:
    s->pos = pcm;
    s->io_error = s->offline;
    if (!s->offline && !src_flac_seek(s, pcm))
      return 0;
    s->io_error = 1;
    /* (not there yet: the next decode goes there first. Else it would give the sound of the place before) */
    s->resync = 1;
    return -1;
  default:
    return -1;
  }
}

static inline uint32_t mdj_src_decode(mdj_src_t *s, int16_t *out, uint32_t max) {
  if (s->resync) {
    s->resync = 0;
    int64_t at = s->pos;
    if (mdj_src_seek(s, at))
      return 0;
  }
  switch (s->kind) {
  case MDJ_SRC_MP3: {
    s->mp3.offline = s->offline;
    uint32_t n = mdj_mp3_decode(&s->mp3, out, max);
    s->pos = s->mp3.pos;
    s->io_error = s->mp3.io_error;
    return n;
  }
  case MDJ_SRC_WAV:
  case MDJ_SRC_AIFF:
    return src_pcm_decode(s, out, max);
  case MDJ_SRC_FLAC:
    return src_flac_decode(s, out, max);
  default:
    return 0;
  }
}

/* the stick is gone: nothing more is read, until mdj_src_reopen has the file again */
static inline void mdj_src_offline(mdj_src_t *s, int off) {
  s->offline = off;
  if (s->kind == MDJ_SRC_MP3)
    s->mp3.offline = off;
}

static inline int mdj_src_reopen(mdj_src_t *s, const char *path) {
  if (s->kind == MDJ_SRC_MP3) {
    int r = mdj_mp3_reopen(&s->mp3, path);
    if (r == 0) {
      s->offline = 0;
      s->io_error = 0;
    }
    return r;
  }
  FILE *f = mdj_fopen(path, "rb");
  if (!f)
    return -1;
  if (s->kind == MDJ_SRC_FLAC) {
    /* what dr_flac holds (its cache, a frame) and what the seeks have found belong to the old stream: all of it anew,
     * on the new file */
    drflac_close(s->flac.fl);
    s->flac.fl = NULL;
    if (s->flac.f)
      fclose(s->flac.f);
    s->offline = 0;
    s->io_error = 0;
    uint64_t len = 0;
    int there = mdj_file_len(f, &len) && len >= s->flac.base && !src_flac_start(s, f, len - s->flac.base);
    s->flac.f = f;
    int64_t n = there ? (int64_t)s->flac.fl->totalPCMFrameCount : 0;
    /* (cut as mdj_src_open cut it) */
    if (n > MDJ_SRC_MAX_FRAMES)
      n = MDJ_SRC_MAX_FRAMES;
    int same = there && s->flac.fl->sampleRate == s->rate && s->flac.fl->channels == s->channels &&
               s->flac.fl->bitsPerSample == s->bits && n == s->total;
    if (!same) {
      drflac_close(s->flac.fl);
      s->flac.fl = NULL;
      s->offline = 1;
      return -1;
    }
  } else {
    if (s->pcm.f)
      fclose(s->pcm.f);
    s->pcm.f = f;
  }
  /* the next decode goes to the frame where it was */
  s->offline = 0;
  s->io_error = 0;
  s->resync = 1;
  return 0;
}

/* how much memory an open source takes by what its file says: an MP3's index of frames, a FLAC's decoded block, a WAV's
 * or an AIFF's raw read. The most is a FLAC's: its header can say blocks of 65,535 frames, 2 MB with 8 channels */
static inline uint64_t mdj_src_ram(const mdj_src_t *s) {
  if (s->kind == MDJ_SRC_MP3)
    return (uint64_t)s->mp3.index_cap * sizeof *s->mp3.index;
  if (s->kind == MDJ_SRC_FLAC && s->flac.fl)
    return (uint64_t)s->flac.fl->maxBlockSizeInPCMFrames * s->channels * 4;
  return (uint64_t)MDJ_SRC_PCM_BUF * (uint32_t)s->pcm.block;
}

static inline const char *mdj_src_name(int kind) {
  return kind == MDJ_SRC_MP3    ? "MP3"
         : kind == MDJ_SRC_WAV  ? "WAV"
         : kind == MDJ_SRC_AIFF ? "AIFF"
         : kind == MDJ_SRC_FLAC ? "FLAC"
                                : "?";
}

/* 1: a path that ends as AAC does. rekordbox exports it, and it is the one format of its that the player does not
 * play */
static inline int mdj_src_unsupported_ext(const char *path) {
  const char *e = strrchr(path, '.');
  if (!e)
    return 0;
  e++;
  static const char *bad[] = {"m4a", "M4A", "mp4", "MP4", "aac", "AAC", "m4p", "M4P", 0};
  for (int i = 0; bad[i]; i++)
    if (!strcmp(e, bad[i]))
      return 1;
  return 0;
}
