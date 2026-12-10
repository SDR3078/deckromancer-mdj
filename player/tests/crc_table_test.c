/* crc_table_test — the CRC lookup tables computed when the program starts instead of compiled in (the image's room):
 * dr_flac's CRC-8 (0x07) and CRC-16 (0x8005) tables (src/dr_flac.h, drflac__crc_tables_init) and libmad's CRC-16 table
 * (src/mp3/bit.c, mdj_crc_table_init) are the tables both shipped (tests/crc_tables.dat), all 768 entries, read back from
 * the arrays the decoders read, as the constructors left them before main(). FLAC's CRC-16 is also exercised end to end by
 * src_test's FLAC pairs (every frame's CRC checked); no test MP3 carries CRC-protected frames, so libmad's is pinned here.
 *   build: cc -DHAVE_CONFIG_H -Isrc -Isrc/mp3 tests/crc_table_test.c   -> "ALL CRC TABLE TESTS PASSED"; exit code = failures */
#include "bit.c"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_flac.h"
#include <stdio.h>
#include "crc_tables.dat"
int main(void){
  int bad8=0, bad16=0, badm=0;
  for(int i=0;i<256;i++){ bad8+=drflac__crc8_table[i]!=crc8_ref[i]; bad16+=drflac__crc16_table[i]!=crc16_ref[i]; badm+=crc_table[i]!=mad_crc_ref[i]; }
  printf("  %s dr_flac CRC-8: %d of 256 entries differ\n",bad8?"FAIL":"ok  ",bad8);
  printf("  %s dr_flac CRC-16: %d of 256 entries differ\n",bad16?"FAIL":"ok  ",bad16);
  printf("  %s libmad CRC-16: %d of 256 entries differ\n",badm?"FAIL":"ok  ",badm);
  int fails=(bad8>0)+(bad16>0)+(badm>0);
  if(fails) printf("CRC TABLE TESTS: %d failure(s)\n",fails); else printf("ALL CRC TABLE TESTS PASSED\n");
  return fails;
}
