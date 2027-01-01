/* mdj_mysetting.h — rekordbox's My Settings on the stick: PIONEER/MYSETTING.DAT, MYSETTING2.DAT and DEVSETTING.DAT.
 *
 * These are the files that a CDJ loads with [MY SETTINGS] > [LOAD], and that rekordbox writes on export (Preferences >
 * My Settings). DJMMYSETTING.DAT is the mixer's and is ignored. The layout is rekordcrate's (Holzhaus) and
 * pyrekordbox's, checked against rekordcrate's reference export:
 *   u32 len_strings = 0x60 | brand[32] | software[32] | version[32]
 *   u32 len_data | data[len_data] | u16 CRC-16/XMODEM over data | u16 0
 * The brand is "PIONEER" for MYSETTING and MYSETTING2, with bodies of 40 bytes, and "PIONEER DJ" for DEVSETTING,
 * with 32. An enumerated value counts from 0x80 in the MYSETTING files and from 0 or 1 in DEVSETTING. A field that we
 * cannot interpret is left at -1.
 *
 * The player reads them when the stick is mounted (app_rb_settings) and never writes them. That we know the layout
 * mysetting_test shows, which makes rekordbox's own files again from what was read, byte for byte. */
#ifndef MDJ_MYSETTING_H
#define MDJ_MYSETTING_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../common/mdj_parts.h"

typedef struct {
  int have; /* bit 0 MYSETTING, bit 1 MYSETTING2, bit 2 DEVSETTING parsed OK */
  /* what these settings are known by: a checksum of the bodies that were read, 1 to 2^31 - 1 (mdj_myset_load) */
  int sum;
  /* how many of the three files are there and the stick does not read. (A damaged one is read: what it holds stays as
   * it is) */
  int unread;
  char version[32]; /* rekordbox version string from MYSETTING.DAT */
  /* MYSETTING.DAT */
  int on_air_display, lcd_brightness /*1..5*/, quantize,
      auto_cue_level /*0:-36 1:-42 2:-48 3:-54 4:-60 5:-66 6:-72 7:-78 dB, 8: memory*/, language,
      jog_ring_brightness /*0 off 1 dark 2 bright*/, jog_ring_indicator, slip_flashing, disc_slot_illumination,
      eject_lock, sync_on, play_mode /*0 continue 1 single*/, quantize_beat /*0 1 beat, 1 half, 2 quarter, 3 eighth*/,
      hotcue_autoload /*0 off 1 on 2 rekordbox*/, hotcue_color, needle_lock, time_mode /*0 elapsed 1 remain*/,
      jog_mode /*0 cdj 1 vinyl*/, auto_cue, master_tempo, tempo_range /*0 +-6 1 +-10 2 +-16 3 wide*/, phase_meter;
  /* MYSETTING2.DAT */
  int vinyl_speed_adjust /*0 touch+release 1 touch 2 release*/, jog_display_mode /*0 auto 1 info 2 simple 3 artwork*/,
      pad_button_brightness /*1..4*/, jog_lcd_brightness /*1..5*/, waveform_divisions /*0 time scale 1 phrase*/,
      waveform /*0 waveform 1 phase meter*/, beat_jump /*0: 1/2, 1:1, 2:2, 3:4, 4:8, 5:16, 6:32, 7:64 beats*/;
  /* DEVSETTING.DAT */
  int overview_waveform /*1 half 2 full*/, waveform_color /*1 blue 3 rgb 4 3band*/,
      key_display /*1 classic 2 alphanumeric*/, waveform_position /*1 center 2 left*/;
} mdj_myset_t;

static inline uint16_t mdj_crc16_xmodem(const uint8_t *d, size_t n) {
  uint16_t c = 0;
  for (size_t i = 0; i < n; i++) {
    c ^= (uint16_t)d[i] << 8;
    for (int k = 0; k < 8; k++)
      c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
  }
  return c;
}

static inline void mdj_myset_clear(mdj_myset_t *m) {
  memset(m, 0, sizeof *m);
  int *p = &m->on_air_display;
  for (size_t i = 0; i < (sizeof *m - offsetof(mdj_myset_t, on_air_display)) / sizeof(int); i++)
    p[i] = -1;
  m->have = 0;
}

/* validate the container; returns the body or NULL. kind: 0 MYSETTING, 1 MYSETTING2, 2 DEVSETTING */
static inline const uint8_t *mdj_myset_body(const uint8_t *d, uint64_t n, int kind, char *version) {
  static const char *brand[3] = {"PIONEER", "PIONEER", "PIONEER DJ"};
  static const uint32_t blen[3] = {40, 40, 32};
  if (n < 108 || mdj_le32(d) != 0x60)
    return 0;
  if (strncmp((const char *)d + 4, brand[kind], 32) != 0)
    return 0;
  uint32_t ld = mdj_le32(d + 100);
  if (ld != blen[kind] || 104 + ld + 4 > n)
    return 0;
  uint16_t crc = (uint16_t)(d[104 + ld] | (d[105 + ld] << 8));
  if (crc != mdj_crc16_xmodem(d + 104, ld))
    return 0;
  if (version) {
    memcpy(version, d + 68, 31);
    version[31] = 0;
  }
  return d + 104;
}

/* where each setting stands: the field, which of the three files, the byte in that one's body, how its value 0 is
 * written there, and the most that it can be */
typedef struct {
  uint8_t at; /* the field's place in mdj_myset_t, counted in ints */
  uint8_t file, byte, zero, most;
} mdj_myset_row_t;

#define PLACE(field) (uint8_t)(offsetof(mdj_myset_t, field) / sizeof(int))
static const mdj_myset_row_t MDJ_MYSET[] = {
    {PLACE(on_air_display), 0, 8, 0x80, 1},
    {PLACE(lcd_brightness), 0, 9, 0x80, 5},
    {PLACE(quantize), 0, 10, 0x80, 1},
    {PLACE(auto_cue_level), 0, 11, 0x80, 8},
    {PLACE(language), 0, 12, 0x80, 18},
    {PLACE(jog_ring_brightness), 0, 14, 0x80, 2},
    {PLACE(jog_ring_indicator), 0, 15, 0x80, 1},
    {PLACE(slip_flashing), 0, 16, 0x80, 1},
    {PLACE(disc_slot_illumination), 0, 20, 0x80, 2},
    {PLACE(eject_lock), 0, 21, 0x80, 1},
    {PLACE(sync_on), 0, 22, 0x80, 1},
    {PLACE(play_mode), 0, 23, 0x80, 1},
    {PLACE(quantize_beat), 0, 24, 0x80, 3},
    {PLACE(hotcue_autoload), 0, 25, 0x80, 2},
    {PLACE(hotcue_color), 0, 26, 0x80, 1},
    {PLACE(needle_lock), 0, 29, 0x80, 1},
    {PLACE(time_mode), 0, 32, 0x80, 1},
    {PLACE(jog_mode), 0, 33, 0x80, 1},
    {PLACE(auto_cue), 0, 34, 0x80, 1},
    {PLACE(master_tempo), 0, 35, 0x80, 1},
    {PLACE(tempo_range), 0, 36, 0x80, 3},
    {PLACE(phase_meter), 0, 37, 0x80, 1},
    {PLACE(vinyl_speed_adjust), 1, 0, 0x80, 2},
    {PLACE(jog_display_mode), 1, 1, 0x80, 3},
    {PLACE(pad_button_brightness), 1, 2, 0x80, 4},
    {PLACE(jog_lcd_brightness), 1, 3, 0x80, 5},
    {PLACE(waveform_divisions), 1, 4, 0x80, 1},
    {PLACE(waveform), 1, 10, 0x80, 1},
    {PLACE(beat_jump), 1, 12, 0x80, 7},
    {PLACE(overview_waveform), 2, 9, 0, 2},
    {PLACE(waveform_color), 2, 10, 0, 4},
    {PLACE(key_display), 2, 12, 0, 2},
    {PLACE(waveform_position), 2, 13, 0, 2},
};
#undef PLACE

/* one of the three files taken into *m: 0, or -1 where it is none. A value that the setting cannot have: -1 */
static inline int mdj_myset_parse(mdj_myset_t *m, const uint8_t *d, uint64_t n, int kind) {
  const uint8_t *b = mdj_myset_body(d, n, kind, kind == 0 ? m->version : 0);
  if (!b)
    return -1;
  for (size_t i = 0; i < sizeof MDJ_MYSET / sizeof *MDJ_MYSET; i++) {
    const mdj_myset_row_t *r = &MDJ_MYSET[i];
    if (r->file != kind)
      continue;
    int v = b[r->byte] - r->zero;
    ((int *)m)[r->at] = v >= 0 && v <= r->most ? v : -1;
  }
  m->have |= 1 << kind;
  return 0;
}

#define MDJ_MYSET_MAX 4096 /* the most of one of the three taken into memory: rekordbox's have 148 bytes at most */

/* read the three files from <stick>/PIONEER/; returns the `have` mask (0 = no usable file). m->sum tells these settings
 * from others: it is made of the settings themselves, so a file written again with the same ones (its version string is
 * rekordbox's own) has the same. It fits the settings file's numbers, and 0, "none", is never one */
static inline int mdj_myset_load(mdj_myset_t *m, const char *stick) {
  static const char *names[3] = {"MYSETTING.DAT", "MYSETTING2.DAT", "DEVSETTING.DAT"};
  uint32_t sum = MDJ_FNV0;
  mdj_myset_clear(m);
  for (int k = 0; k < 3; k++) {
    char p[640];
    snprintf(p, sizeof p, "%s/PIONEER/%s", stick, names[k]);
    uint64_t n;
    uint8_t *d = mdj_file_whole(p, MDJ_MYSET_MAX, &n);
    if (!d) {
      if (errno != ENOENT && errno != EFBIG)
        m->unread++;
      continue;
    }
    if (mdj_myset_parse(m, d, n, k) == 0)
      sum = mdj_fnv(sum, d + 104, mdj_le32(d + 100));
    free(d);
  }
  m->sum = (int)(sum & 0x7fffffffu);
  if (!m->sum)
    m->sum = 1;
  return m->have;
}

#endif
