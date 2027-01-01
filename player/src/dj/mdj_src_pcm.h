/* mdj_src_pcm.h — a source of sound (mdj_src_t), and WAV and AIFF read by our own reader. A piece of mdj_src.h, which
 * alone includes it.
 * In a WAV or an AIFF the sound lies as it is: a frame's place in the file follows from its number, and a seek reads
 * nothing. */

enum { MDJ_SRC_NONE = 0, MDJ_SRC_MP3 = 1, MDJ_SRC_WAV = 2, MDJ_SRC_AIFF = 3, MDJ_SRC_FLAC = 4 };

#define MDJ_SRC_PCM_BUF      4096 /* frames per raw read (WAV/AIFF) */
/* the most channels a WAV or an AIFF may have: 8, as many as a FLAC. A good file has no more (7.1), and the first two
 * are played. The buffer of a raw read grows with them, to 128 KB at most. A damaged header that says 8,000 would ask
 * for 65 MB. FINDINGS Addendum 102 §1 */
#define MDJ_SRC_MAX_CHANNELS 8

/* a frame of a FLAC: its place in the track, and where it begins in the stream */
typedef struct {
  int64_t at;
  uint64_t off;
} src_flac_pt_t;

typedef struct {
  int kind;
  mdj_mp3_t mp3; /* MDJ_SRC_MP3 */

  struct { /* WAV / AIFF */
    FILE *f;
    uint64_t data_off;
    int64_t frames;
    int channels, bits, fmt /*1 PCM, 3 float*/, be;
    int block;
    uint8_t *raw; /* MDJ_SRC_PCM_BUF frames of raw bytes */
  } pcm;

  struct { /* FLAC */
    /* the stream begins at the fLaC marker, `base` bytes into the file (an ID3 tag can stand before it), and is `len`
     * bytes long. dr_flac is shown the stream alone: its reader of the metadata takes it that nothing stands before.
     * It gives all `chans` channels, into tmp; the player gets the first two of them */
    FILE *f;
    uint64_t len;
    uint64_t base;
    drflac *fl;
    int chans;
    int16_t *tmp;
    uint32_t tmp_cap;
    uint32_t reads, read_bytes; /* how often and how much was read: the tests ask what a seek costs */
    uint32_t left;              /* how many reads dr_flac may still make: src_flac_read */
    /* the frame that is held, decoded (dr_flac's currentFLACFrame), and where the next one is taken from */
    int64_t at;    /* its place: which of the track's frames is its first. With none held: the place of the next */
    uint32_t n;    /* how many it has; 0: none is held */
    uint64_t here; /* the next one: its offset in the stream */
    /* how the stream is laid out. The seeks find their way by that: most FLACs of a DJ library have no seek table, for
     * ffmpeg writes none. FINDINGS Addendum 36 */
    uint64_t first;     /* where its first frame begins */
    uint32_t blocksize; /* how many of the track's frames each of its frames has (the last one may have fewer) */
    int numbered;       /* 1: the three below are known (src_flac_numbers) */
    int flag;           /* the bit in its headers that says what their numbers count; the same in all of them */
    int variable;       /* what they do count: 1 the track's frames, so a header gives a place; 0 the stream's */
    uint64_t first_at;  /* the place its first frame gives itself: 0, but in a piece cut out of a longer file */
    /* frames the seeks have found, by place; the stream's beginning and its end are the first and the last */
    src_flac_pt_t pt[512];
    int npt;
    /* the longest stretch a search went through without a frame that is the track's: not looked at again */
    uint64_t bare, bare_end;
    /* the damage that was looked through last: where it begins, and the frame that comes after it */
    uint64_t over_from;
    src_flac_pt_t over;
    /* the first place that was given as silence because its frame is lost; -1: none was; -2: said in the log */
    int64_t silent_at;
    uint8_t *probe; /* MDJ_FLAC_PROBE bytes of the stream, for the searches */
  } flac;

  uint32_t rate, channels;
  /* how many frames the track has */
  int64_t total;
  int64_t pos; /* the frame the next decode() returns */
  /* offline: the stick is gone, and nothing is read. io_error: the last read failed. resync: the next decode() goes to
   * `pos` first. An MP3 has the first two of its own as well (mdj_mp3_t), and they are kept the same */
  volatile int offline;
  int io_error;
  int resync;
  /* a FLAC's: asked between the reads of a search, 1 when the thread that reads is to stop. As the file is opened that
   * is the loader's (mdj_mp3_stop_hook), later the decoder's own. 0: nobody is asked */
  int (*stopped)(void);
  int bits;  /* source sample width (16 for MP3), for the log line */
  char kase; /* MP3: A-D (mdj_mp3.h); W (WAV) I (AIFF) F (FLAC) */
} mdj_src_t;

/* ---- little helpers ---- */
/* the bits of an IEEE float32 as 16 bits, in whole numbers. What is louder than 1.0 is cut to it */
static inline int16_t src_f32_to_s16(uint32_t u) {
  int e = (int)((u >> 23) & 0xff) - 127;
  uint32_t m = (u & 0x7fffff) | 0x800000;
  int neg = (int)(u >> 31);
  /* too quiet for 16 bits; and 1.0 or more */
  if (e < -16)
    return 0;
  if (e >= 0)
    return neg ? -32768 : 32767;
  /* the value is m * 2^(e-23), so as 16 bits (times 32768) m * 2^(e-8) */
  int sh = 8 - e;
  uint32_t v = sh >= 32 ? 0 : (m >> sh);
  if (v > 32767)
    v = 32767;
  return (int16_t)(neg ? -(int32_t)v : (int32_t)v);
}

/* an AIFF's sample rate, an 80-bit float, as whole Hz */
static inline uint32_t src_ext80(const uint8_t *p) {
  int exp = (int)(((p[0] & 0x7f) << 8) | p[1]) - 16383;
  uint64_t mant = ((uint64_t)mdj_be32(p + 2) << 32) | mdj_be32(p + 6);
  if (exp < 0 || exp > 62)
    return 0;
  int sh = 63 - exp;
  uint64_t v = sh >= 64 ? 0 : (mant >> sh);
  uint64_t rem = sh > 0 && sh < 64 ? (mant >> (sh - 1)) & 1 : 0;
  return (uint32_t)(v + rem);
}

/* ---- WAV / AIFF ----
 * Both are chunks (mdj_parts.h's walk): one that says what the sound is ("fmt ", "COMM") and one that holds it ("data",
 * "SSND"). */
typedef struct {
  int fmt; /* 1 PCM, 3 float */
  int channels, bits, be;
  int block; /* bytes of one frame */
  uint32_t rate;
  int64_t frames;   /* how many it says there are (AIFF), or -1 */
  uint64_t at, len; /* where the sound begins, and its bytes as the file has them */
} src_pcm_t;

/* the first 12 bytes of the file from `start` on, into h: the form's name and its kind. The walk then begins behind
 * them */
static inline int src_pcm_form(mdj_walk_t *w, FILE *f, uint64_t len, uint64_t start, uint8_t h[12], int kind) {
  mdj_walk_chunks(w, f, start, len, kind);
  if (!mdj_walk_read(w, start, h, 12))
    return 0;
  w->at = start + 12;
  return 1;
}

/* takes a sound that the player plays into s: 0. -1 for any other. No frame is counted that does not lie whole in the
 * file */
static inline int src_pcm_take(mdj_src_t *s, FILE *f, const src_pcm_t *m, char kase) {
  if (m->channels < 1 || m->channels > MDJ_SRC_MAX_CHANNELS || m->rate < 8000)
    return -1;
  if (m->fmt != 1 && m->fmt != 3)
    return -1;
  if (m->fmt == 3 && m->bits != 32)
    return -1;
  if (m->bits != 8 && m->bits != 16 && m->bits != 24 && m->bits != 32)
    return -1;
  int block = m->channels * (m->bits / 8);
  if (m->block && m->block != block)
    return -1;
  int64_t frames = (int64_t)(m->len / (uint32_t)block);
  if (m->frames >= 0 && m->frames < frames)
    frames = m->frames;
  s->pcm.f = f;
  s->pcm.data_off = m->at;
  s->pcm.frames = frames;
  s->pcm.channels = m->channels;
  s->pcm.bits = m->bits;
  s->pcm.fmt = m->fmt;
  s->pcm.be = m->be;
  s->pcm.block = block;
  s->rate = m->rate;
  s->channels = (uint32_t)m->channels;
  s->total = frames;
  s->bits = m->bits;
  s->kase = kase;
  return 0;
}

/* a WAV's format chunk c into m: 0, or -1 for one too short to hold a format */
static inline int src_wav_fmt(mdj_walk_t *w, const mdj_part_t *c, src_pcm_t *m) {
  uint8_t b[40];
  size_t n = c->len - 8 < sizeof b ? (size_t)(c->len - 8) : sizeof b;
  if (n < 16 || !mdj_walk_read(w, c->at + 8, b, n))
    return -1;
  m->fmt = mdj_le16(b);
  m->channels = mdj_le16(b + 2);
  m->rate = mdj_le32(b + 4);
  m->block = mdj_le16(b + 12);
  m->bits = mdj_le16(b + 14);
  /* WAVE_FORMAT_EXTENSIBLE: the sub-format's first two bytes */
  if (m->fmt == 0xfffe && n >= 26)
    m->fmt = mdj_le16(b + 24);
  return 0;
}

static inline int src_pcm_open_wav(mdj_src_t *s, FILE *f, uint64_t len, uint64_t start) {
  uint8_t h[12];
  mdj_walk_t w;
  mdj_part_t c;
  if (!src_pcm_form(&w, f, len, start, h, MDJ_CHUNKS_LE) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
    return -1;
  src_pcm_t m;
  memset(&m, 0, sizeof m);
  m.frames = -1;
  while (!m.at && mdj_walk_next(&w, &c)) {
    if (!memcmp(c.p, "fmt ", 4)) {
      if (src_wav_fmt(&w, &c, &m))
        return -1;
    } else if (!memcmp(c.p, "data", 4)) {
      m.at = c.at + 8;
      /* (longer than the file, or 0xffffffff, its length not written: to the file's end) */
      m.len = (c.len < c.left ? c.len : c.left) - 8;
    }
  }
  /* (a sound without a format chunk before it has 0 channels, and is refused) */
  return m.at ? src_pcm_take(s, f, &m, 'W') : -1;
}

/* an AIFF's COMM chunk c into m: 0, or -1 for one too short, or of a compressed AIFF-C */
static inline int src_aiff_comm(mdj_walk_t *w, const mdj_part_t *c, int aifc, src_pcm_t *m) {
  uint8_t b[26];
  size_t n = c->len - 8 < sizeof b ? (size_t)(c->len - 8) : sizeof b;
  if (n < 18 || !mdj_walk_read(w, c->at + 8, b, n))
    return -1;
  m->channels = mdj_be16(b);
  m->frames = mdj_be32(b + 2);
  m->bits = mdj_be16(b + 6);
  m->rate = src_ext80(b + 8);
  if (aifc && n >= 22) {
    /* AIFF-C: 'sowt' = little-endian PCM (Apple), 'NONE' = big-endian; anything else is compressed */
    if (!memcmp(b + 18, "sowt", 4))
      m->be = 0;
    else if (memcmp(b + 18, "NONE", 4))
      return -1;
  }
  return 0;
}

/* an AIFF's SSND chunk c into m: 0, or -1 for one whose sound begins past the file's end. Its first 8 bytes say how far
 * in the sound begins */
static inline int src_aiff_ssnd(mdj_walk_t *w, const mdj_part_t *c, src_pcm_t *m) {
  uint8_t b[8];
  if (!mdj_walk_read(w, c->at + 8, b, 8))
    return -1;
  uint64_t in = 16 + (uint64_t)mdj_be32(b); /* the chunk's header and these 8 bytes before it */
  if (in > c->left)
    return -1;
  m->at = c->at + in;
  m->len = c->left - in;
  /* (a chunk that ends before its own sound begins: its length says nothing) */
  if (c->len > in && c->len - in < m->len)
    m->len = c->len - in;
  return 0;
}

static inline int src_pcm_open_aiff(mdj_src_t *s, FILE *f, uint64_t len, uint64_t start) {
  uint8_t h[12];
  mdj_walk_t w;
  mdj_part_t c;
  if (!src_pcm_form(&w, f, len, start, h, MDJ_CHUNKS_BE) || memcmp(h, "FORM", 4))
    return -1;
  const int aifc = !memcmp(h + 8, "AIFC", 4);
  if (!aifc && memcmp(h + 8, "AIFF", 4))
    return -1;
  src_pcm_t m;
  memset(&m, 0, sizeof m);
  m.fmt = 1;
  m.be = 1;
  while (!m.at && mdj_walk_next(&w, &c)) {
    if (!memcmp(c.p, "COMM", 4)) {
      if (src_aiff_comm(&w, &c, aifc, &m))
        return -1;
    } else if (!memcmp(c.p, "SSND", 4)) {
      if (src_aiff_ssnd(&w, &c, &m))
        return -1;
    }
  }
  return m.at ? src_pcm_take(s, f, &m, 'I') : -1;
}

/* one read: up to MDJ_SRC_PCM_BUF frames from `pos` on, as stereo in 16 bits. How many there are; 0 at the end, or when
 * the read fails (io_error) */
static inline uint32_t src_pcm_decode1(mdj_src_t *s, int16_t *out, uint32_t max) {
  if (s->offline) {
    s->io_error = 1;
    return 0;
  }
  if (s->pos >= s->total)
    return 0;
  if (!s->pcm.raw) {
    s->pcm.raw = (uint8_t *)malloc((size_t)MDJ_SRC_PCM_BUF * (size_t)s->pcm.block);
    if (!s->pcm.raw)
      return 0;
  }
  uint32_t n = max;
  if (n > MDJ_SRC_PCM_BUF)
    n = MDJ_SRC_PCM_BUF;
  if ((int64_t)n > s->total - s->pos)
    n = (uint32_t)(s->total - s->pos);
  if (!mdj_file_at(s->pcm.f, s->pcm.data_off + (uint64_t)(s->pos * s->pcm.block))) {
    s->io_error = 1;
    return 0;
  }
  /* a read that comes up short is the stick's fault: what came is given, and io_error says so */
  size_t got;
  MDJ_SRC_IO(got = fread(s->pcm.raw, (size_t)s->pcm.block, n, s->pcm.f));
  if (got < n) {
    s->io_error = 1;
    if (!got)
      return 0;
    n = (uint32_t)got;
  } else
    s->io_error = 0;
  int ch = s->pcm.channels, bps = s->pcm.bits / 8, be = s->pcm.be;
  const uint8_t *r = s->pcm.raw;
  for (uint32_t i = 0; i < n; i++, r += s->pcm.block) {
    int16_t l, rr;
    const uint8_t *p0 = r;
    const uint8_t *p1 = ch > 1 ? r + bps : r;
#define SRC_S16(p, v)                                                                                   \
  do {                                                                                                  \
    if (s->pcm.fmt == 3) {                                                                              \
      v = src_f32_to_s16(be ? mdj_be32(p) : mdj_le32(p));                                               \
    } else if (bps == 1) {                                                                              \
      v = (int16_t)(s->kind == MDJ_SRC_AIFF ? ((int)(int8_t)(p)[0] << 8) : (((int)(p)[0] - 128) << 8)); \
    } /* AIFF 8-bit is signed, WAV 8-bit unsigned */                                                    \
    else if (bps == 2) {                                                                                \
      v = (int16_t)(be ? mdj_be16(p) : mdj_le16(p));                                                    \
    } else if (bps == 3) {                                                                              \
      v = (int16_t)(be ? (((p)[0] << 8) | (p)[1]) : (((p)[2] << 8) | (p)[1]));                          \
    } else {                                                                                            \
      v = (int16_t)((be ? mdj_be32(p) : mdj_le32(p)) >> 16);                                            \
    }                                                                                                   \
  } while (0)
    SRC_S16(p0, l);
    SRC_S16(p1, rr);
#undef SRC_S16
    out[i * 2] = l;
    out[i * 2 + 1] = rr;
  }
  s->pos += n;
  return n;
}

/* ... and as many reads as `max` frames need: the window's fill behind the playhead wants its step whole, as the MP3
 * decoder gives it */
static inline uint32_t src_pcm_decode(mdj_src_t *s, int16_t *out, uint32_t max) {
  uint32_t done = 0;
  while (done < max) {
    uint32_t n = src_pcm_decode1(s, out + done * 2, max - done);
    if (!n)
      break;
    done += n;
    if (s->io_error)
      break;
  }
  return done;
}
