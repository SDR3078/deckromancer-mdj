/* mdj_src.h — a track's sound, read from its file: MP3, WAV, AIFF and FLAC behind one set of functions.
 *
 * The window (mdj_pcm.h) and the player know only these (mdj_src_open.h):
 *   mdj_src_open(path, trim)   what the file is, says its content: a path can lie
 *   mdj_src_seek(frame)        to this very frame, in every format
 *   mdj_src_decode(out, max)   stereo, 16 bit, at the file's own rate. 0 at the end, or when a read fails (io_error).
 *                              What a damaged MP3 or FLAC has lost comes out as silence of the same length
 *   mdj_src_offline, mdj_src_reopen   the stick is gone, and is back
 *
 * MP3 is decoded by libmad (mdj_mp3.h) and FLAC by the integer path of dr_flac (mdj_src_flac.h): the unit's core has no
 * floating point. WAV and AIFF have a reader of our own (mdj_src_pcm.h), for whole numbers of 8 to 32 bits and for
 * 32-bit float.
 * Frame 0 is where rekordbox has its 0 ms. In a WAV, an AIFF or a FLAC that is the first frame. For an MP3 mdj_mp3.h
 * works it out. The rate may be up to 192 kHz (MDJ_SRC_MAX_RATE): the clock brings it down to the DAC's 44.1 kHz
 * (base_q16 in mdj_engine.h). FINDINGS Addendum 36 */
#ifndef MDJ_SRC_H
#define MDJ_SRC_H
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "mdj_mp3.h"
#include "../common/mdj_fopen.h"
#include "../common/mdj_parts.h"
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_SIMD
#define DR_FLAC_BUFFER_SIZE 16384 /* (its own 4 KB took 16 reads for a seek, these 7) */
/* drflac_open asks for no metadata, so dr_flac's readers of it are not built (dr_flac.h, MDJ) */
#define DR_FLAC_MDJ_NO_METADATA_CALLBACK
/* the file's own seek table is not loaded: src_flac_seek does without, and a damaged file can say that it has 16 MB
 * (dr_flac.h, MDJ) */
#define DR_FLAC_MDJ_NO_SEEKTABLE
/* so many blocks of metadata are looked at. A good FLAC has a few, one for each picture among them. Rubbish in their
 * place is given up early (dr_flac.h, MDJ) */
#define DR_FLAC_MDJ_MAX_BLOCKS 1024
#define DR_FLAC_IMPLEMENTATION
#include "../dr_flac.h"

/* the reader in its pieces; each uses what stands above it */
#include "mdj_src_pcm.h"  /* a source; WAV and AIFF */
#include "mdj_src_flac.h" /* FLAC */
#include "mdj_src_open.h" /* opened, decoded, moved, opened again */

#endif
