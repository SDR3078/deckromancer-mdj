/* mdj_src_flac.h — FLAC, every frame in its place, also in a damaged file; dr_flac decodes one frame at a time. A piece
 * of mdj_src.h, which alone includes it.
 *
 * dr_flac reads the header of a frame and decodes the frame. Which of the track's frames it is, is decided here, by the
 * place that its header gives: it is played there and nowhere else. What is missing is silence: a frame that fails its
 * checksum, or bytes that are no frame. So the time on the screen, the grid and the sound stay together behind a
 * damaged place, and a jump into one is an ordinary jump. dr_flac's own searches are not used: for a place that is not
 * there they read the whole file, twice, and give the sound of another place.
 *
 * dr_flac reads through our own FILE*, so that a stick that is gone and comes back is no other matter than with an MP3.
 * A read that fails is not damage: nothing is given up, and the same place is asked for again.
 * FINDINGS Addendum 102 §12 */

/* dr_flac's view of the file is the stream from the fLaC marker on: positions are translated by `base` here. `left`:
 * for one frame no more reads than the longest could need, so that a damaged one does not run on through the file */
static size_t src_flac_read(void *u, void *buf, size_t n) {
  mdj_src_t *s = (mdj_src_t *)u;
  if (s->offline || !s->flac.f) {
    s->io_error = 1;
    return 0;
  }
  if (!s->flac.left)
    return 0;
  s->flac.left--;
  size_t got;
  MDJ_SRC_IO(got = fread(buf, 1, n, s->flac.f));
  s->flac.reads++;
  s->flac.read_bytes += (uint32_t)got;
  if (got < n && !feof(s->flac.f))
    s->io_error = 1;
  return got;
}

/* where the stream stands: its place in *at, 1; or 0 */
static int src_flac_at(const mdj_src_t *s, uint64_t *at) {
  if (!s->flac.f)
    return 0;
  off_t p = ftello(s->flac.f);
  if (p < 0 || (uint64_t)p < s->flac.base)
    return 0;
  *at = (uint64_t)p - s->flac.base;
  return 1;
}

static drflac_bool32 src_flac_cb_seek(void *u, int off, drflac_seek_origin o) {
  mdj_src_t *s = (mdj_src_t *)u;
  if (s->offline || !s->flac.f)
    return DRFLAC_FALSE;
  uint64_t from = 0;
  if (o == DRFLAC_SEEK_END)
    from = s->flac.len;
  else if (o == DRFLAC_SEEK_CUR && !src_flac_at(s, &from))
    return DRFLAC_FALSE;
  uint64_t back = off < 0 ? (uint64_t)-(int64_t)off : 0;
  /* before the stream's start */
  if (back > from)
    return DRFLAC_FALSE;
  uint64_t to = off < 0 ? from - back : from + (uint64_t)off;
  if (to > s->flac.len)
    return DRFLAC_FALSE;
  if (mdj_file_at(s->flac.f, s->flac.base + to))
    return DRFLAC_TRUE;
  s->io_error = 1;
  return DRFLAC_FALSE;
}

static drflac_bool32 src_flac_tell(void *u, drflac_int64 *c) {
  uint64_t at;
  if (!src_flac_at((mdj_src_t *)u, &at))
    return DRFLAC_FALSE;
  *c = (drflac_int64)at;
  return DRFLAC_TRUE;
}

/* where dr_flac's bit stream stands: the offset of the next byte it gives (behind a header and behind a frame that is a
 * whole one). UINT64_MAX when the file does not say: that is a read that failed, not damage */
static uint64_t src_flac_where(mdj_src_t *s) {
  const drflac_bs *bs = &s->flac.fl->bs;
  uint64_t at;
  if (!src_flac_at(s, &at)) {
    s->io_error = 1;
    return UINT64_MAX;
  }
  uint64_t ahead = DRFLAC_CACHE_L1_BITS_REMAINING(bs) / 8 +
                   DRFLAC_CACHE_L2_LINES_REMAINING(bs) * sizeof bs->cacheL2[0] + bs->unalignedByteCount;
  return at - ahead;
}
#ifndef MDJ_FLAC_PROBE
#define MDJ_FLAC_PROBE (16 * 1024)
#endif
/* the longest a frame's header can be; the shortest has 6 bytes, and the shortest frame 10 */
#define SRC_FLAC_HDR_MAX 16

static inline uint8_t src_crc8(const uint8_t *d, int n) {
  uint8_t c = 0;
  for (int i = 0; i < n; i++) {
    c ^= d[i];
    for (int b = 0; b < 8; b++)
      c = (uint8_t)((c & 0x80) ? (c << 1) ^ 0x07 : (c << 1));
  }
  return c;
}

/* a frame's header, found in the stream */
typedef struct {
  src_flac_pt_t p; /* its place, and where it begins */
  uint32_t n;      /* how many of the track's frames it has */
  uint64_t num;    /* its number */
  int flag;        /* 1: the bit is set that says the number counts the track's frames, not the stream's */
} src_flac_hdr_t;

/* The header of a frame of this stream at d (n bytes are there), all of it but its place in *h: its length, or 0 for
 * bytes that are none */
static inline int src_flac_hdr(const mdj_src_t *s, const uint8_t *d, int n, src_flac_hdr_t *h) {
  /* (0: as the stream says; 255: no such code, or one dr_flac does not know) */
  static const uint8_t width[8] = {0, 8, 12, 255, 16, 20, 24, 255};
  if (n < 6 || d[0] != 0xff || (d[1] & 0xfe) != 0xf8)
    return 0;
  int bs = d[2] >> 4, sr = d[2] & 15, ca = d[3] >> 4, ss = width[(d[3] >> 1) & 7];
  if (bs == 0 || sr == 15 || ca > 10 || (d[3] & 1))
    return 0;
  /* (another file's: dr_flac would not decode it) */
  if ((ca < 8 ? ca + 1 : 2) != (int)s->channels || (ss && ss != s->bits))
    return 0;
  int i = 4, extra;
  uint64_t v;
  uint8_t c = d[i];
  if (c < 0x80) {
    v = c;
    extra = 0;
  } else if ((c & 0xe0) == 0xc0) {
    v = c & 0x1f;
    extra = 1;
  } else if ((c & 0xf0) == 0xe0) {
    v = c & 0x0f;
    extra = 2;
  } else if ((c & 0xf8) == 0xf0) {
    v = c & 7;
    extra = 3;
  } else if ((c & 0xfc) == 0xf8) {
    v = c & 3;
    extra = 4;
  } else if ((c & 0xfe) == 0xfc) {
    v = c & 1;
    extra = 5;
  } else if (c == 0xfe) {
    v = 0;
    extra = 6;
  } else
    return 0;
  i++;
  for (int k = 0; k < extra; k++) {
    if (i >= n || (d[i] & 0xc0) != 0x80)
      return 0;
    v = (v << 6) | (d[i] & 0x3f);
    i++;
  }
  uint32_t blk = 0;
  if (bs == 1)
    blk = 192;
  else if (bs >= 2 && bs <= 5)
    blk = 576u << (bs - 2);
  else if (bs == 6) {
    if (i + 1 > n)
      return 0;
    blk = d[i] + 1;
    i++;
  } else if (bs == 7) {
    if (i + 2 > n)
      return 0;
    blk = ((d[i] << 8) | d[i + 1]) + 1;
    i += 2;
  } else
    blk = 256u << (bs - 8);
  if (sr == 12)
    i++;
  else if (sr == 13 || sr == 14)
    i += 2;
  if (i + 1 > n || blk > s->flac.fl->maxBlockSizeInPCMFrames)
    return 0;
  if (src_crc8(d, i) != d[i])
    return 0;
  h->num = v;
  h->flag = d[1] & 1;
  h->n = blk;
  return i + 1;
}

/* n bytes of the stream from its offset `at` on, into b: how many there are. dr_flac's bit stream loses its place with
 * that: it is put to one before each frame */
static size_t src_flac_bytes(mdj_src_t *s, uint64_t at, uint8_t *b, size_t n) {
  drflac__reset_cache(&s->flac.fl->bs);
  s->flac.left = 1;
  if (mdj_file_at(s->flac.f, s->flac.base + at))
    return src_flac_read(s, b, n);
  s->io_error = 1;
  return 0;
}

/* a stretch of the stream without a frame of the track's: one is remembered, the longest, and it grows where another
 * begins or ends in it */
static void src_flac_bare(mdj_src_t *s, uint64_t from, uint64_t to) {
  if (to < from + MDJ_FLAC_PROBE)
    return;
  if (from <= s->flac.bare_end && to >= s->flac.bare) {
    if (from < s->flac.bare)
      s->flac.bare = from;
    if (to > s->flac.bare_end)
      s->flac.bare_end = to;
  } else if (to - from > s->flac.bare_end - s->flac.bare) {
    s->flac.bare = from;
    s->flac.bare_end = to;
  }
}

/* the first header of this stream in the n bytes at b, which begin at the stream's offset `at`; none that begins at
 * `end` or behind it: 1, and it is in *h. One whose flag is another, one of another size than all but the last have,
 * and one from before the track's beginning are another file's. any 1: the first there is */
static int src_flac_scan(const mdj_src_t *s, const uint8_t *b, size_t n, uint64_t at, uint64_t end, int any,
                         src_flac_hdr_t *h) {
  const uint8_t *top = b + n;
  for (const uint8_t *p = b; p < top && (p = (const uint8_t *)memchr(p, 0xff, (size_t)(top - p))) != 0; p++) {
    h->p.off = at + (uint64_t)(p - b);
    if (h->p.off >= end)
      return 0;
    if (!src_flac_hdr(s, p, (int)(top - p), h))
      continue;
    if (any)
      return 1;
    if (h->flag != s->flac.flag)
      continue;
    uint64_t place = s->flac.variable ? h->num : h->num * s->flac.blocksize;
    if (place < s->flac.first_at)
      continue;
    h->p.at = (int64_t)(place - s->flac.first_at);
    if (!s->flac.variable && h->n != s->flac.blocksize && h->p.at + h->n != s->total)
      continue;
    return 1;
  }
  return 0;
}

/* the first frame's header that begins at `at` or behind it, in front of `end`: 1. 0: there is none. -1: not known, as
 * a read failed or the reader is to stop. any 1: any file's */
static int src_flac_find(mdj_src_t *s, uint64_t at, uint64_t end, int any, src_flac_hdr_t *h) {
  if (!s->flac.probe)
    s->flac.probe = (uint8_t *)malloc(MDJ_FLAC_PROBE);
  if (!s->flac.probe)
    return -1;
  const uint64_t from = at;
  while (at < end) {
    if (at >= s->flac.bare && at < s->flac.bare_end) {
      at = s->flac.bare_end;
      continue;
    }
    if (s->stopped && s->stopped())
      return -1;
    size_t n = src_flac_bytes(s, at, s->flac.probe, MDJ_FLAC_PROBE);
    if (s->io_error)
      return -1;
    if (src_flac_scan(s, s->flac.probe, n, at, end, any, h)) {
      src_flac_bare(s, from, h->p.off);
      return 1;
    }
    /* the stream's end */
    if (n < MDJ_FLAC_PROBE)
      break;
    at += n - (SRC_FLAC_HDR_MAX - 1); /* (a header may lie across two of these reads) */
  }
  src_flac_bare(s, from, end);
  return 0;
}

/* How the stream numbers its frames: as the first two headers in it that can be read do. The second's number is higher
 * by one, or by as many of the track's frames as the first one has: some encoders' flag says the wrong thing. A piece
 * that was cut out of a longer file keeps the numbers it had there. Asked once, before the first number is used: 0; -1:
 * not known yet */
static int src_flac_numbers(mdj_src_t *s) {
  if (s->flac.numbered)
    return 0;
  src_flac_hdr_t a, b;
  const int one = src_flac_find(s, s->flac.first, s->flac.len, 1, &a);
  const int two = one > 0 ? src_flac_find(s, a.p.off + 1, s->flac.len, 1, &b) : one;
  if (two < 0)
    return -1;
  if (one) {
    s->flac.flag = s->flac.variable = a.flag;
    if (two && b.num == a.num + 1)
      s->flac.variable = 0;
    if (two && b.num == a.num + a.n)
      s->flac.variable = 1;
  }
  if (one && a.p.off == s->flac.first) {
    /* (else the first header itself is damaged: STREAMINFO's block, and the numbers from 0) */
    if (!s->flac.variable && a.n < s->total)
      s->flac.blocksize = a.n;
    s->flac.first_at = s->flac.variable ? a.num : a.num * s->flac.blocksize;
  }
  s->flac.numbered = 1;
  return 0;
}

/* the frame that begins at the stream's offset `off`, decoded and held: 1. 0: none begins there, or it fails its
 * checksum; then none is held */
static int src_flac_take(mdj_src_t *s, uint64_t off) {
  drflac *fl = s->flac.fl;
  drflac_frame_header h;
  s->flac.n = 0;
  if (src_flac_where(s) != off && !drflac__seek_to_byte(&fl->bs, off))
    return 0;
  s->flac.left = 1;
  if (!drflac__read_next_flac_frame_header(&fl->bs, fl->bitsPerSample, &h))
    return 0;
  /* (dr_flac looks further by itself: that can be the frame behind the one that begins here) */
  if (src_flac_where(s) > off + SRC_FLAC_HDR_MAX)
    return 0;
  /* (twice what its samples take uncompressed) */
  s->flac.left = 2 + fl->maxBlockSizeInPCMFrames * (uint32_t)fl->channels * (fl->bitsPerSample / 8u + 1) /
                         (DR_FLAC_BUFFER_SIZE / 2);
  fl->currentFLACFrame.header = h;
  if (drflac__decode_flac_frame(fl) != DRFLAC_SUCCESS)
    return 0;
  const uint64_t end = src_flac_where(s);
  if (end == UINT64_MAX)
    return 0;
  s->flac.n = h.blockSizeInPCMFrames;
  s->flac.here = end;
  return 1;
}

/* A frame's place and where it begins, kept for the seeks. In one file the two rise together: a frame that contradicts
 * what is known is not kept */
static void src_flac_learn(mdj_src_t *s, int64_t at, uint64_t off) {
  src_flac_pt_t *pt = s->flac.pt;
  int i = 1;
  while (i < s->flac.npt - 1 && pt[i].at < at)
    i++;
  if (at <= pt[i - 1].at || off <= pt[i - 1].off || at >= pt[i].at || off >= pt[i].off)
    return;
  if (s->flac.npt == (int)(sizeof s->flac.pt / sizeof s->flac.pt[0]))
    return;
  memmove(&pt[i + 1], &pt[i], (size_t)(s->flac.npt - i) * sizeof *pt);
  pt[i] = (src_flac_pt_t){at, off};
  s->flac.npt++;
}

/* Can two of the stream's frames be `frames` apart in the track and `bytes` in the stream? Not when those frames would
 * take more than they do uncompressed, and a quarter: then one of the two is another file's */
static int src_flac_fits(const mdj_src_t *s, int64_t frames, uint64_t bytes) {
  const uint64_t raw = (uint64_t)frames * s->channels * ((uint32_t)(s->bits + 7) / 8u);
  return bytes <= raw + raw / 4 + 65536;
}

/* ... and behind a damaged place, are they no further apart than two seconds, `more`, and three times what so many
 * bytes hold on the track's average? */
static int src_flac_near(const mdj_src_t *s, int64_t frames, uint64_t bytes, int64_t more) {
  /* (the second is a little further back: the same bytes are there twice) */
  if (frames < 0)
    return 1;
  const int64_t average = (int64_t)(bytes * (uint64_t)s->total / (s->flac.len - s->flac.first));
  return src_flac_fits(s, frames, bytes) && frames <= 2 * (int64_t)s->rate + more + 3 * average;
}

/* the frame p, which comes behind the damage that began at `from`: 1 when it is held then */
static int src_flac_over(mdj_src_t *s, uint64_t from, src_flac_pt_t p) {
  if (!src_flac_take(s, p.off))
    return 0;
  s->flac.at = p.at;
  src_flac_bare(s, from, p.off);
  s->flac.over_from = from;
  s->flac.over = p;
  return 1;
}

/* The next frame that can be played behind the stream's offset `from`, where the one for the place `due` is lost:
 * decoded and held, 1. 0: there is none. -1: not known.
 * The bytes in between can be another FLAC's of the same shape, one that was on the stick before, and only the places
 * of its frames give it away. So the frames are looked at run by run, frames that follow each other, and the first run
 * that is the track's counts:
 * - it is near, or begins a few frames before `due` and comes to it: the same bytes are there twice;
 * - or it goes on to the track's last frame, and no nearer one comes behind it, one that begins earlier in the track:
 *   then it is the damage that is longer or shorter than it looks, as bytes are missing or too many. (The track's own
 *   last bytes can lie in the middle of it as well, where an older copy of it was on the stick);
 * - or the same, but there is other damage behind it: then the frame that comes after that is near, by all the bytes
 * since `from`, and near to the run's end, give or take a 32nd of the run. (A run behind which the file ends too early,
 * or goes on with another file, is not believed: nothing tells it from another FLAC's) */
static int src_flac_resume(mdj_src_t *s, int64_t due, uint64_t from) {
  const uint64_t damage = from;
  const int64_t few = 16 * (int64_t)s->flac.blocksize;
  src_flac_hdr_t h, first; /* first: the first frame of the run that is not from before `due` */
  /* the same of the run that came to the track's last frame; before there is one, the track's end */
  src_flac_hdr_t end;
  int64_t begins = 0, follows = -1; /* the places of its first frame of all, and of the one that goes on with it */
  uint64_t last = 0;                /* where its last frame begins */
  int r;
  first.p.at = -1;
  end.p.at = s->total;
  for (uint64_t look = from + 1; (r = src_flac_find(s, look, s->flac.len, 0, &h)) >= 0; look = h.p.off + 1) {
    int sure = 0; /* the run is the track's, as its end says; its beginning lies far off */
    if (!r) {     /* (no more frames) */
      if (end.p.at == s->total)
        return 0;
      first = end;
      end.p.at = s->total;
      sure = 1;
    } else if (h.p.at != follows) {
      const int64_t run = follows - first.p.at;
      sure = first.p.at >= 0 && h.p.at >= follows - few && src_flac_near(s, h.p.at - due, h.p.off - from, 0) &&
             src_flac_near(s, h.p.at - follows, h.p.off - last, run / 32);
      /* (h begins a run of its own) */
      if (!sure)
        first.p.at = -1;
      begins = h.p.at;
    }
    if (!sure) {
      follows = h.p.at + h.n;
      last = h.p.off;
      if (first.p.at < 0 && h.p.at >= due && h.p.at < end.p.at)
        first = h;
      if (first.p.at < 0)
        continue;
      if (follows == s->total)
        end = first;
      if (begins < due - few || !src_flac_near(s, first.p.at - due, first.p.off - from, 0))
        continue;
    }
    if (src_flac_over(s, damage, first.p))
      return 1;
    if (s->io_error)
      return -1;
    if (sure) { /* (its first frame is damaged itself: on from there) */
      due = first.p.at + first.n;
      from = first.p.off;
    }
    h.p.off = first.p.off;
    first.p.at = follows = -1;
  }
  return r;
}

/* The frame behind the last one, or the next there is behind a damaged place, decoded and held: 1. 0: there is none up
 * to the track's end. -1: not known yet, as a read failed or the reader is to stop; asked again, it looks again */
static int src_flac_next(mdj_src_t *s) {
  const int64_t due = s->flac.at + s->flac.n; /* the place of the frame that comes now */
  const uint64_t from = s->flac.here;
  s->flac.at = due;
  s->flac.n = 0;
  if (s->stopped && s->stopped())
    return -1;
  /* (the end, or looked for already and not found) */
  if (from >= s->flac.len)
    return 0;
  if (src_flac_take(s, from))
    return 1;
  if (!s->io_error && from == s->flac.over_from && src_flac_over(s, from, s->flac.over))
    return 1;
  if (s->io_error || src_flac_numbers(s) < 0)
    return -1;
  int r = src_flac_resume(s, due, from);
  if (r)
    return r;
  src_flac_bare(s, from, s->flac.len);
  s->flac.here = s->flac.len;
  return 0;
}

/* how far behind the last known frame to look for one `in` frames further on, when the next known is `samples` further
 * on and `bytes` behind it: where it would begin if the bytes were spread evenly, less a frame and a margin. When that
 * has not found it for a while: in the middle */
static uint64_t src_flac_guess(const mdj_src_t *s, int round, uint64_t bytes, int64_t samples, int64_t in) {
  uint64_t g = bytes / 2;
  if (round < 8) {
    int64_t ratio = ((int64_t)bytes << 20) / samples; /* bytes a frame, times 2^20 (bytes < 2^31) */
    int64_t there = (ratio * in) >> 20;
    int64_t less = ((ratio * s->flac.blocksize) >> 20) + 1024;
    g = there > less ? (uint64_t)(there - less) : 1;
  }
  if (g >= bytes)
    g = bytes - 1;
  return g ? g : 1;
}

/* The last frame that begins at `target` or before it, by the headers: *lo, which holds one that is known. None that
 * begins at hi.off or behind it (a known one too, and further on in the track). 0; -1: not known yet. The headers say
 * where they are, so each look at one leaves less than half of what is between: a few reads of 16 KB */
static int src_flac_close_in(mdj_src_t *s, int64_t target, src_flac_pt_t *lo, src_flac_pt_t hi) {
  for (int round = 0; round < 64 && target - lo->at >= (int64_t)s->flac.blocksize && hi.off > lo->off + 1; round++) {
    const uint64_t guess = lo->off + src_flac_guess(s, round, hi.off - lo->off, hi.at - lo->at, target - lo->at);
    src_flac_hdr_t h;
    const int r = src_flac_find(s, guess, hi.off, 0, &h);
    if (r < 0)
      return -1;
    const int between = r && h.p.at > lo->at && h.p.at < hi.at && src_flac_fits(s, h.p.at - lo->at, h.p.off - lo->off);
    if (between)
      src_flac_learn(s, h.p.at, h.p.off);
    if (between && h.p.at <= target) {
      *lo = h.p;
    } else {
      if (between)
        hi.at = h.p.at;
      hi.off = guess; /* (nothing that helps begins between the guess and that) */
    }
  }
  return 0;
}

/* The frame that has `target` is held then, or the last good one before it: 0. -1: not known yet. A header counts once
 * its frame has been decoded, as a few bytes can look like one: a frame that fails is left behind, and the last one
 * before it is looked for */
static int src_flac_seek(mdj_src_t *s, int64_t target) {
  if (target >= s->total)
    return 0;
  if (s->flac.n && target >= s->flac.at && target < s->flac.at + s->flac.n)
    return 0;
  if (src_flac_numbers(s) < 0)
    return -1;
  src_flac_pt_t hi = {INT64_MAX, s->flac.len};
  for (;;) {
    const src_flac_pt_t *pt = s->flac.pt;
    int k = 0; /* the last known one before both */
    while (k + 2 < s->flac.npt && pt[k + 1].at <= target && pt[k + 1].off < hi.off)
      k++;
    src_flac_pt_t lo = pt[k];
    if (pt[k + 1].at < hi.at)
      hi.at = pt[k + 1].at;
    if (pt[k + 1].off < hi.off)
      hi.off = pt[k + 1].off;
    if (src_flac_close_in(s, target < hi.at ? target : hi.at - 1, &lo, hi) < 0)
      return -1;
    s->flac.at = lo.at;
    s->flac.here = lo.off;
    if (src_flac_take(s, lo.off))
      return 0;
    if (s->io_error || (s->stopped && s->stopped()))
      return -1;
    /* (the first frame itself is lost) */
    if (lo.off == s->flac.first)
      return 0;
    hi = lo;
  }
}

/* up to max of the track's frames out of the one that is held, from `pos` on, as stereo */
static uint32_t src_flac_copy(mdj_src_t *s, int16_t *out, uint32_t max) {
  const uint32_t have = (uint32_t)(s->flac.at + s->flac.n - s->pos);
  if (max > have)
    max = have;
  if (s->flac.chans != 2 && max > s->flac.tmp_cap)
    max = s->flac.tmp_cap;
  s->flac.fl->currentFLACFrame.pcmFramesRemaining = have;
  drflac_read_pcm_frames_s16(s->flac.fl, max, s->flac.chans == 2 ? out : s->flac.tmp);
  if (s->flac.chans == 2)
    return max;
  const int16_t *t = s->flac.tmp;
  for (uint32_t i = 0; i < max; i++, t += s->flac.chans) {
    out[i * 2] = t[0];
    out[i * 2 + 1] = s->flac.chans > 1 ? t[1] : t[0];
  }
  return max;
}

/* dr_flac on the stream in f, of which nothing is known yet but its two ends: 0, or -1 */
static int src_flac_start(mdj_src_t *s, FILE *f, uint64_t len) {
  s->flac.f = f;
  s->flac.len = len;
  s->flac.left = UINT32_MAX;
  if (!mdj_file_at(f, s->flac.base))
    return -1;
  drflac *fl = drflac_open(src_flac_read, src_flac_cb_seek, src_flac_tell, s, NULL);
  if (!fl)
    return -1;
  s->flac.fl = fl;
  s->flac.first = fl->firstFLACFramePosInBytes;
  s->flac.blocksize = fl->maxBlockSizeInPCMFrames;
  s->flac.flag = s->flac.variable = s->flac.numbered = 0;
  s->flac.first_at = 0;
  s->flac.at = s->flac.n = 0;
  s->flac.here = s->flac.first;
  s->flac.pt[0] = (src_flac_pt_t){0, s->flac.first};
  s->flac.pt[1] = (src_flac_pt_t){(int64_t)fl->totalPCMFrameCount, len};
  s->flac.npt = 2;
  s->flac.bare = s->flac.bare_end = s->flac.over_from = 0;
  s->flac.silent_at = -1;
  return 0;
}

__attribute__((noinline, unused)) static int src_flac_open(mdj_src_t *s, FILE *f, uint64_t len, uint64_t base) {
  if (base > len)
    return -1;
  s->flac.base = base;
  if (src_flac_start(s, f, len - base))
    return -1;
  drflac *fl = s->flac.fl;
  /* (the last: cut off before its first frame) */
  if (fl->channels < 1 || fl->sampleRate < 8000 || fl->totalPCMFrameCount == 0 || s->flac.first >= s->flac.len) {
    drflac_close(fl);
    return -1;
  }
  s->flac.chans = fl->channels;
  s->flac.tmp_cap = 4096;
  s->flac.tmp = (int16_t *)malloc((size_t)s->flac.tmp_cap * (size_t)s->flac.chans * 2);
  if (!s->flac.tmp) {
    drflac_close(fl);
    return -1;
  }
  s->rate = fl->sampleRate;
  s->channels = fl->channels;
  s->total = (int64_t)fl->totalPCMFrameCount;
  s->bits = fl->bitsPerSample;
  s->kase = 'F';
  s->io_error = 0;
  return 0;
}

/* ... and its first frame, or the next there is, decoded and held: 0. -1: there is none in the whole file, as when its
 * header has the shape of another (or it is not known: a read failed, the loader is to stop). Such a file is not played
 * for silence: it is damaged, and the DJ reads so */
static int src_flac_begin(mdj_src_t *s) {
  s->stopped = mdj_mp3_stop_hook;
  if (src_flac_next(s) > 0) {
    s->io_error = 0;
    return 0;
  }
  drflac_close(s->flac.fl);
  free(s->flac.tmp);
  free(s->flac.probe);
  return -1;
}

/* up to max frames from `pos` on: the track's, or silence for as long as they are missing. 0 at the end, or (io_error)
 * while they cannot be read */
static inline uint32_t src_flac_decode1(mdj_src_t *s, int16_t *out, uint32_t max) {
  if (s->offline) {
    s->io_error = 1;
    return 0;
  }
  if (s->pos >= s->total)
    return 0;
  if ((int64_t)max > s->total - s->pos)
    max = (uint32_t)(s->total - s->pos);
  s->io_error = 0;
  int there = 1;
  while (there > 0 && s->pos >= s->flac.at + s->flac.n)
    there = src_flac_next(s);
  if (there < 0) {
    s->io_error = 1;
    return 0;
  }
  const int64_t missing = there ? s->flac.at - s->pos : (int64_t)max;
  if (missing > 0) {
    if ((int64_t)max > missing)
      max = (uint32_t)missing;
    if (s->flac.silent_at == -1)
      s->flac.silent_at = s->pos;
    memset(out, 0, (size_t)max * 4);
  } else {
    max = src_flac_copy(s, out, max);
  }
  s->pos += max;
  return max;
}

static inline uint32_t src_flac_decode(mdj_src_t *s, int16_t *out, uint32_t max) {
  uint32_t done = 0;
  while (done < max) {
    uint32_t n = src_flac_decode1(s, out + done * 2, max - done);
    if (!n)
      break;
    done += n;
    if (s->io_error)
      break;
  }
  return done;
}
