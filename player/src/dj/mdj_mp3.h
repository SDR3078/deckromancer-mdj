/* mdj_mp3.h — MP3, read through libmad: an index of its frames, so that a seek is exact, and a time axis that is
 * rekordbox's.
 *
 * mdj_mp3_open finds the first frame, behind an ID3v2 tag if there is one, and reads what its Xing/Info and LAME tags
 * say. Then it goes from header to header through the whole file, about 1 s of reading from the stick. The index keeps
 * where each frame begins: 4 bytes a frame, 64 KB for a track of 7 minutes. Nothing is decoded for it.
 *
 * Which frame is the track's first (`trim`) decides whether the grid, the cues and the waveform fit the sound.
 * MDJ_MP3_TRIM_REKORDBOX does as rekordbox 6 does, measured on real exports:
 *   case A   the file has no Xing/Info frame                the first
 *   case B   it has one, without a LAME tag                 the second: the Xing/Info frame holds no sound
 *   case C   it has one, with a LAME tag of a wrong CRC     the second
 *   case D   it has one, with a LAME tag of the right CRC   the first, which is decoded as 26 ms of silence
 * The three others are there to compare with (mp3_trim= in the settings): GAPLESS leaves out that frame and what the
 * encoder put before and behind the sound, as a gapless player does; CTRL always leaves out that frame, RAW nothing.
 *
 * mdj_mp3_seek finds the frame that has the place and decodes a few frames before it for nothing, as a frame can use
 * bytes and sound of those before it. So the next mdj_mp3_decode begins with this very sample, at a constant bit rate
 * and at a variable one. Mono comes out on both channels. All in whole numbers. FINDINGS Addendum 27 */
#ifndef MDJ_MP3_H
#define MDJ_MP3_H
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../mp3/mad.h"
#include "../common/mdj_fopen.h"
#include "../common/mdj_parts.h"

#define MDJ_MP3_BUF (32 * 1024)
#ifndef MDJ_SRC_IO
/* a read of the track's file: mdj_player.c times them for the per-frame record (mdj_framerec.h) */
#define MDJ_SRC_IO(stmt) \
  do {                   \
    stmt;                \
  } while (0)
#endif
/* frames decoded for nothing before a seek's target, at least: for the overlap and the synthesis */
#define MDJ_MP3_WARMUP 3
/* asked before each 32 KB that the scan for the index reads, and between the reads of a FLAC's first search
 * (mdj_src_flac.h). Not 0 stops the open (-1): the loader has a newer track to load, or the stick is gone. 0: nobody is
 * asked. DECISIONS Q285 */
static int (*mdj_mp3_stop_hook)(void) = 0;
#define MDJ_MP3_WARMUP_MAX 12 /* ... and at most: as many as hold the 511 bytes before it */
/* mdj_mp3_open: a read failed before the last frame, as the stick is gone, or the LINK peer does not answer. The track
 * would else be loaded cut short, without a word */
#define MDJ_MP3_ERR_IO     (-3)
/* the most entries that an index has: 13.5 hours at 44.1 kHz, where the player's count of a track's frames ends too
 * (MDJ_SRC_MAX_FRAMES in mdj_src_open.h). That is 7 MB at most, 0.55 MB an hour. It holds the first block as well: that
 * one is an estimate from the first frame, and a damaged first frame, or a quiet one, makes it many times too large.
 * FINDINGS Addendum 102 §1 */
#define MDJ_MP3_MAX_INDEX  (0x7fffffffu / 1152 + 2)

enum { MDJ_MP3_TRIM_REKORDBOX = 0, MDJ_MP3_TRIM_GAPLESS = 1, MDJ_MP3_TRIM_CTRL = 2, MDJ_MP3_TRIM_RAW = 3 };

#define MDJ_MP3_TRIM_NONE MDJ_MP3_TRIM_CTRL /* (the tests' name for it) */

typedef struct {
  FILE *f;
  uint64_t file_len;
  /* what was read last, and where it stands in the file (-1: nothing was) */
  uint8_t *buf;
  size_t buf_len;
  int64_t buf_file_pos;
  struct mad_stream stream;
  struct mad_frame frame;
  struct mad_synth synth;
  uint32_t rate, channels, spf; /* spf: samples of one MP3 frame, 1152 (MPEG-1) or 576 (MPEG-2, 2.5) */
  /* where the frames begin, behind a Xing/Info frame that is left out, and where they end: before an ID3v1 tag */
  uint64_t data_start, data_end;
  int has_xing, has_lame, lame_crc_ok, enc_delay, enc_padding;
  char kase;
  char encoder[10];
  int ctrl_len, ctrl_skipped;
  int trim;
  /* where each MP3 frame begins in the file */
  uint32_t *index;
  uint32_t nframes;
  /* how many entries it has room for: an estimate first, more when needed, and nframes when the scan is done */
  uint32_t index_cap;
  uint32_t index_cap0;   /* ... and had room for at first: src_test looks that this is not the most there can be */
  uint32_t skip;         /* samples left out at the start (GAPLESS) */
  int64_t total;         /* the track's length in frames, and with `skip` gone from them */
  int64_t pos;           /* the frame that the next decode() begins with */
  uint32_t cur_frame;    /* the MP3 frame that is decoded next */
  uint32_t pend_discard; /* samples of it that are left out: a seek's place lies within it */
  int synth_valid;
  /* the MP3 frame that is decoded and not all given out yet */
  int16_t fbuf[1152 * 2];
  uint32_t fbuf_n, fbuf_off;
  volatile int offline; /* the stick is gone: a read fails at once, and does not go to a device that is not there */
  int io_error; /* the last read failed, or came up short: that is not the track's end, and the caller asks again */
  /* the file was opened again: the next decode() seeks to `pos` first, for libmad needs the frames before it */
  int resync;
} mdj_mp3_t;

/* ---- header parsing ---- */
__attribute__((noinline, unused)) static int mdj_mp3_hdr(const uint8_t *h, uint32_t *rate, int *mpeg1, int *chans,
                                                         uint32_t *spf) {
  if (h[0] != 0xff || (h[1] & 0xe0) != 0xe0)
    return 0;
  int ver = (h[1] >> 3) & 3, layer = (h[1] >> 1) & 3, br = (h[2] >> 4) & 15, sri = (h[2] >> 2) & 3,
      pad = (h[2] >> 1) & 1, mode = (h[3] >> 6) & 3;
  /* (Layer III alone, of MPEG-1, 2 and 2.5) */
  if (ver == 1 || layer != 1 || br == 0 || br == 15 || sri == 3)
    return 0;
  static const int br1[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0},
                   br2[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
  static const int srs[] = {44100, 48000, 32000};
  int m1 = (ver == 3);
  int sr = srs[sri];
  if (!m1)
    sr /= 2;
  if (ver == 0)
    sr /= 2;
  int kbps = m1 ? br1[br] : br2[br];
  int len = (m1 ? 144 : 72) * kbps * 1000 / sr + pad;
  if (rate)
    *rate = (uint32_t)sr;
  if (mpeg1)
    *mpeg1 = m1;
  if (chans)
    *chans = (mode == 3) ? 1 : 2;
  if (spf)
    *spf = m1 ? 1152 : 576;
  return len;
}

static inline uint16_t mdj_mp3_crc16(const uint8_t *d, int n) {
  uint16_t c = 0;
  for (int i = 0; i < n; i++) {
    c ^= d[i];
    for (int b = 0; b < 8; b++)
      c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
  }
  return c;
}

/* how long the ID3v2 tag is that begins with these 10 bytes. The caller has seen its "ID3" */
static inline uint32_t mdj_mp3_id3_len(const uint8_t *h) {
  uint32_t size = ((h[6] & 0x7fu) << 21) | ((h[7] & 0x7fu) << 14) | ((h[8] & 0x7fu) << 7) | (h[9] & 0x7fu);
  return 10 + size + ((h[5] & 0x10) ? 10 : 0);
}

/* errno stays: it says why an open failed (ENOMEM: no memory), and the open closes before it returns */
__attribute__((noinline, unused)) static void mdj_mp3_close(mdj_mp3_t *m) {
  if (!m)
    return;
  const int why = errno;
  if (m->synth_valid) {
    mad_synth_finish(&m->synth);
    mad_frame_finish(&m->frame);
    mad_stream_finish(&m->stream);
  }
  free(m->index);
  free(m->buf);
  if (m->f)
    fclose(m->f);
  memset(m, 0, sizeof *m);
  errno = why;
}

static inline int mdj_mp3_open(mdj_mp3_t *m, const char *path, int trim) {
  memset(m, 0, sizeof *m);
  m->f = mdj_fopen(path, "rb");
  if (!m->f)
    return -1;
  if (!mdj_file_len(m->f, &m->file_len) || m->file_len < 1024) {
    mdj_mp3_close(m);
    return -1;
  }
  uint8_t hd[10];
  uint64_t p = 0; /* the frames are looked for from here on */
  if (mdj_file_at(m->f, 0) && fread(hd, 1, 10, m->f) == 10 && !memcmp(hd, "ID3", 3))
    p = mdj_mp3_id3_len(hd);
  m->data_end = m->file_len;
  {
    uint8_t t[128];
    if (mdj_file_at(m->f, m->file_len - 128) && fread(t, 1, 128, m->f) == 128 && !memcmp(t, "TAG", 3))
      m->data_end -= 128;
  }
  /* the first frame: a header, and another one where it says that the next frame is. (No memory to look for it:
   * refused, as with the index and the buffer below) */
  uint8_t *scan = malloc(64 * 1024);
  if (!scan) {
    mdj_mp3_close(m);
    return -1;
  }
  size_t sn = mdj_file_at(m->f, p) ? fread(scan, 1, 64 * 1024, m->f) : 0;
  int mpeg1 = 0;
  int64_t first = -1;
  uint32_t rate = 0, spf = 0;
  int chans = 0;
  for (size_t i = 0; i + 4 < sn; i++) {
    int len = mdj_mp3_hdr(scan + i, &rate, &mpeg1, &chans, &spf);
    if (len >= 24 && i + len + 4 <= sn && mdj_mp3_hdr(scan + i + len, 0, 0, 0, 0)) {
      first = (int64_t)(p + i);
      break;
    }
  }
  /* (no frame: not an MP3, or its first read failed) */
  if (first < 0) {
    free(scan);
    int io = ferror(m->f) != 0;
    mdj_mp3_close(m);
    return io ? MDJ_MP3_ERR_IO : -1;
  }
  m->rate = rate;
  m->channels = (uint32_t)chans;
  m->spf = spf;
  m->data_start = (uint64_t)first;
  /* Xing/Info + LAME tag in the first frame */
  uint32_t est = 0; /* how many frames there will be: by the Xing tag, else by the file's length */
  const uint8_t *at0 = scan + ((uint64_t)first - p); /* the first frame, as it was read */
  {
    const uint8_t *f = at0;
    int len = mdj_mp3_hdr(f, 0, 0, 0, 0);
    int side = mpeg1 ? (chans == 1 ? 17 : 32) : (chans == 1 ? 9 : 17);
    const uint8_t *x = f + 4 + side;
    if (x + 8 <= f + len && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4))) {
      m->has_xing = 1;
      uint32_t flags = (x[4] << 24) | (x[5] << 16) | (x[6] << 8) | x[7];
      const uint8_t *q = x + 8;
      if ((flags & 1) && x + 12 <= f + len)
        est = ((uint32_t)x[8] << 24) | ((uint32_t)x[9] << 16) | ((uint32_t)x[10] << 8) | x[11];
      if (flags & 1)
        q += 4;
      if (flags & 2)
        q += 4;
      if (flags & 4)
        q += 100;
      if (flags & 8)
        q += 4;
      if (q + 36 <= f + len) {
        memcpy(m->encoder, q, 9);
        m->encoder[9] = 0;
        int lame = !memcmp(q, "LAME", 4) || !memcmp(q, "L3.99", 5);
        if (lame || !memcmp(q, "Lavc", 4) || !memcmp(q, "Lavf", 4)) {
          m->has_lame = lame;
          m->enc_delay = (q[21] << 4) | (q[22] >> 4);
          m->enc_padding = ((q[22] & 15) << 8) | q[23];
          uint16_t crc = (uint16_t)((q[34] << 8) | q[35]);
          m->lame_crc_ok = (crc != 0 && crc == mdj_mp3_crc16(f, (int)(q + 34 - f)));
        }
      }
      m->ctrl_len = len;
    }
  }
  m->kase = !m->has_xing ? 'A' : (!m->has_lame ? 'B' : (!m->lame_crc_ok ? 'C' : 'D'));
  /* is that frame left out? (`trim`, at this file's head) */
  m->ctrl_skipped = m->has_xing && !(trim == MDJ_MP3_TRIM_RAW || (trim == MDJ_MP3_TRIM_REKORDBOX && m->kase == 'D'));
  if (m->ctrl_skipped)
    m->data_start += (uint32_t)m->ctrl_len;
  uint64_t span = m->data_end > (uint64_t)first ? m->data_end - (uint64_t)first : 0;
  {
    int l0 = mdj_mp3_hdr(at0, 0, 0, 0, 0);
    /* exact with a constant bit rate, within a few times with a variable one */
    uint32_t span_est = l0 >= 24 ? (uint32_t)(span / (uint32_t)l0) : 0;
    /* (a count that no real file has comes from a damaged tag, and would make the first block the largest there can be:
     * the length decides then) */
    if (est && span_est && (uint64_t)est > 4ull * span_est + 1024)
      est = 0;
    if (!est)
      est = span_est;
  }
  free(scan);
  /* the index, from header to header. Its block begins with the estimate and an eighth more, doubles when that does not
   * do, and is cut to the frames that were found. Every page of it is RAM, for the player locks its memory (mlockall).
   * One for the worst case, frames of 24 bytes, would take a sixth of the file: 24 MB for a mix of 60 minutes. That
   * stays the most there can be, with MDJ_MP3_MAX_INDEX. FINDINGS Addendum 54 §3 */
  uint32_t maxcap = (uint32_t)(m->file_len / 24 + 16);
  if (maxcap > MDJ_MP3_MAX_INDEX)
    maxcap = MDJ_MP3_MAX_INDEX;
  uint64_t cap0 = (uint64_t)est + est / 8 + 1024;
  uint32_t cap = cap0 > maxcap ? maxcap : (uint32_t)cap0;
  m->index = malloc((size_t)cap * 4);
  if (!m->index) {
    mdj_mp3_close(m);
    return -1;
  }
  m->index_cap0 = cap;
  m->buf = malloc(MDJ_MP3_BUF + MAD_BUFFER_GUARD);
  if (!m->buf) {
    mdj_mp3_close(m);
    return -1;
  }
  {
    /* q: where the next frame should begin. win: what was read last, from wpos on */
    uint64_t q = m->data_start, wpos = 0;
    uint8_t win[MDJ_MP3_BUF];
    size_t wlen = 0;
    int rerr = 0;
    while (q + 4 <= m->data_end && m->nframes < maxcap) {
      if (m->nframes == cap) {
        uint32_t nc = cap > maxcap / 2 ? maxcap : cap * 2;
        uint32_t *ni = (uint32_t *)realloc(m->index, (size_t)nc * 4);
        if (!ni) {
          mdj_mp3_close(m);
          return -1;
        }
        m->index = ni;
        cap = nc;
      }
      if (q + 4 > wpos + wlen) {
        if (mdj_mp3_stop_hook && mdj_mp3_stop_hook()) {
          mdj_mp3_close(m);
          return -1;
        }
        wpos = q;
        wlen = mdj_file_at(m->f, q) ? fread(win, 1, sizeof win, m->f) : 0;
        /* (short of the frames' end: the file is longer than that, so the read failed) */
        if (wlen < 4) {
          rerr = 1;
          break;
        }
      }
      int len = mdj_mp3_hdr(win + (q - wpos), 0, 0, 0, 0);
      /* (rubbish: on byte by byte, to the next header) */
      if (len < 24) {
        q++;
        continue;
      }
      m->index[m->nframes++] = (uint32_t)q;
      q += (uint32_t)len;
    }
    /* (no track is loaded cut short) */
    if (rerr) {
      mdj_mp3_close(m);
      return MDJ_MP3_ERR_IO;
    }
  }
  if (!m->nframes) {
    mdj_mp3_close(m);
    return -1;
  }
  /* (is that refused, the larger block stays) */
  if (m->nframes < cap) {
    uint32_t *ni = (uint32_t *)realloc(m->index, (size_t)m->nframes * 4);
    if (ni) {
      m->index = ni;
      cap = m->nframes;
    }
  }
  m->index_cap = cap;
  m->trim = trim;
  m->skip = trim == MDJ_MP3_TRIM_GAPLESS ? (uint32_t)(m->enc_delay + 529) : 0;
  int64_t raw = (int64_t)m->nframes * m->spf;
  int64_t pad = (trim == MDJ_MP3_TRIM_GAPLESS && m->enc_padding > 529) ? m->enc_padding - 529 : 0;
  m->total = raw - m->skip - pad;
  if (m->total < 0)
    m->total = 0;
  mad_stream_init(&m->stream);
  mad_frame_init(&m->frame);
  mad_synth_init(&m->synth);
  m->synth_valid = 1;
  m->cur_frame = 0;
  m->pos = 0;
  m->pend_discard = m->skip;
  m->buf_file_pos = -1;
  m->buf_len = 0;
  return 0;
}

/* the bytes of MP3 frame k into the buffer, and as many behind it as fit: 0, or -1 */
static inline int mdj_mp3_fill(mdj_mp3_t *m, uint32_t k) {
  int64_t off = m->index[k], end = m->buf_file_pos + (int64_t)m->buf_len;
  /* they are there already with 4 KB from its beginning on, more than two of the largest frames, or with the end:
   * libmad reads the header of the next frame as well */
  if (m->buf_file_pos >= 0 && off >= m->buf_file_pos && (off <= end - 4096 || end >= (int64_t)m->data_end))
    return 0;
  if (m->offline) {
    m->io_error = 1;
    return -1;
  }
  int64_t want = (int64_t)m->data_end - off;
  if (want > MDJ_MP3_BUF)
    want = MDJ_MP3_BUF;
  if (want <= 0)
    return -1;
  int there = mdj_file_at(m->f, (uint64_t)off);
  MDJ_SRC_IO(m->buf_len = there ? fread(m->buf, 1, (size_t)want, m->f) : 0);
  m->buf_file_pos = off;
  memset(m->buf + m->buf_len, 0, MAD_BUFFER_GUARD);
  /* the index was made from this very file, so a read that comes up short is the stick's fault, not the file's: the
   * caller asks again */
  if ((int64_t)m->buf_len < want) {
    m->io_error = 1;
    m->buf_file_pos = -1;
    m->buf_len = 0;
    return -1;
  }
  m->io_error = 0;
  return 0;
}

/* the stick is back: the file opened anew, at the same place in the track */
static inline int mdj_mp3_reopen(mdj_mp3_t *m, const char *path) {
  FILE *f = mdj_fopen(path, "rb");
  if (!f)
    return -1;
  if (m->f)
    fclose(m->f);
  m->f = f;
  m->buf_file_pos = -1;
  m->buf_len = 0;
  m->offline = 0;
  m->io_error = 0;
  m->resync = 1;
  return 0;
}

static inline int16_t mdj_mp3_s16(mad_fixed_t v) {
  v += (1L << (MAD_F_FRACBITS - 16));
  if (v >= MAD_F_ONE)
    v = MAD_F_ONE - 1;
  else if (v < -MAD_F_ONE)
    v = -MAD_F_ONE;
  return (int16_t)(v >> (MAD_F_FRACBITS + 1 - 16));
}

/* decodes MP3 frame k into fbuf: how many samples, or below 0 where it could not be read. A damaged frame is silence of
 * the same length */
static inline int mdj_mp3_decode_frame(mdj_mp3_t *m, uint32_t k) {
  if (k >= m->nframes)
    return -1;
  if (mdj_mp3_fill(m, k) < 0)
    return -1;
  /* (inside the buffer: mdj_mp3_fill) */
  size_t off = (size_t)((int64_t)m->index[k] - m->buf_file_pos), avail = m->buf_len - off;
  mad_stream_buffer(&m->stream, m->buf + off, avail + MAD_BUFFER_GUARD);
  if (mad_frame_decode(&m->frame, &m->stream)) {
    if (MAD_RECOVERABLE(m->stream.error)) {
      m->fbuf_n = m->spf;
      memset(m->fbuf, 0, m->spf * 4);
      return (int)m->spf;
    }
    return -1;
  }
  mad_synth_frame(&m->synth, &m->frame);
  unsigned n = m->synth.pcm.length;
  unsigned ch = m->synth.pcm.channels;
  for (unsigned i = 0; i < n; i++) {
    int16_t l = mdj_mp3_s16(m->synth.pcm.samples[0][i]);
    int16_t r = ch > 1 ? mdj_mp3_s16(m->synth.pcm.samples[1][i]) : l;
    m->fbuf[i * 2] = l;
    m->fbuf[i * 2 + 1] = r;
  }
  m->fbuf_n = n;
  return (int)n;
}

/* the next decode() begins with frame `pcm` of the track */
__attribute__((noinline, unused)) static int mdj_mp3_seek(mdj_mp3_t *m, int64_t pcm) {
  if (pcm < 0)
    pcm = 0;
  if (pcm > m->total)
    pcm = m->total;
  uint64_t raw = (uint64_t)pcm + m->skip;
  uint32_t k = (uint32_t)(raw / m->spf), rem = (uint32_t)(raw % m->spf);
  /* where the decoding for nothing begins: MDJ_MP3_WARMUP frames before, and further back until 512 bytes lie between.
   * A frame can use up to 511 bytes of those before it, and an encoder with a variable bit rate writes silence in
   * frames of 104 bytes. MDJ_MP3_WARMUP_MAX frames at most */
  uint32_t start = k >= MDJ_MP3_WARMUP ? k - MDJ_MP3_WARMUP : 0;
  /* (k is nframes in a seek to the very end, and the index has no entry there) */
  uint32_t at = k < m->nframes ? m->index[k] : (uint32_t)m->data_end;
  while (start > 0 && k - start < MDJ_MP3_WARMUP_MAX && at - m->index[start] < 512)
    start--;
  /* what libmad has kept of the frames before (their bytes, the overlap, the synthesis) belongs to another place: it
   * goes, and the frames before k build it up anew. With the old count of bytes left in md_len, libmad would put new
   * ones behind old ones until its buffer is full */
  m->stream.md_len = 0;
  m->stream.sync = 0;
  mad_frame_mute(&m->frame);
  mad_synth_mute(&m->synth);
  for (uint32_t j = start; j < k; j++)
    mdj_mp3_decode_frame(m, j);
  m->cur_frame = k;
  m->pend_discard = rem;
  m->fbuf_n = 0;
  m->fbuf_off = 0;
  m->pos = pcm;
  return 0;
}

/* up to max frames of the track, as stereo: how many; 0 at the end, or where a read failed (io_error) */
static inline uint32_t mdj_mp3_decode(mdj_mp3_t *m, int16_t *out, uint32_t max) {
  uint32_t done = 0;
  /* (after a reopen) */
  if (m->resync) {
    m->resync = 0;
    int64_t at = m->pos;
    mdj_mp3_seek(m, at);
    if (m->io_error)
      return 0;
  }
  while (done < max) {
    if (m->fbuf_off >= m->fbuf_n) {
      if (m->pos >= m->total)
        break;
      int n = mdj_mp3_decode_frame(m, m->cur_frame);
      if (n <= 0)
        break;
      m->cur_frame++;
      m->fbuf_off = 0;
      if (m->pend_discard) {
        uint32_t dsc = m->pend_discard < (uint32_t)n ? m->pend_discard : (uint32_t)n;
        m->fbuf_off = dsc;
        m->pend_discard -= dsc;
      }
    }
    uint32_t take = m->fbuf_n - m->fbuf_off;
    if (take > max - done)
      take = max - done;
    int64_t left = m->total - m->pos;
    if ((int64_t)take > left)
      take = (uint32_t)left;
    if (!take)
      break;
    memcpy(out + done * 2, m->fbuf + m->fbuf_off * 2, (size_t)take * 4);
    m->fbuf_off += take;
    done += take;
    m->pos += take;
  }
  return done;
}
#endif
