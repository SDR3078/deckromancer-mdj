/*
 * sbsecdump.c — independent decryptor for Freescale/SigmaTel SB v2 (.sb/.gci)
 * boot streams, for the imgverify L0 byte-level diff.
 *
 * It is deliberately NOT our project's packer/unpacker and NOT pycryptodome:
 * it links the vendored Rockbox tomcrypt (AES + CBC) and reimplements only the
 * SB framing needed to (1) locate the key dictionary, (2) recover the data key
 * with the all-zero KEK via the header CBC-MAC, and (3) AES-128-CBC decrypt the
 * single boot section. The decrypted section bytes are written to a file so a
 * pure-byte diff (no crypto) can compare our images against stock.
 *
 * Layout and constants mirror Rockbox utils/imxtools/sbtools/sb.h exactly.
 *
 * Usage: sbsecdump IN.gci OUT.secbin
 *   stdout: one line per field (KEY_SLOT, DEK, SEC_OFF, SEC_LEN, HDR_SHA1_*).
 *   exit 0 on success, nonzero if the file is not a zero-key SB v2 image.
 *
 * This file is original to imgverify (MIT-style, do what you want); the tomcrypt
 * it links is BSD/WTFPL (see vendor/rockbox/utils/tomcrypt/LICENSE).
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "tomcrypt.h"

#define BLOCK 16

static void sha1(const uint8_t *in, long len, uint8_t out[20])
{
    hash_state md; sha1_init(&md); sha1_process(&md, in, len); sha1_done(&md, out);
}

static uint16_t rd16(const uint8_t *p){ return p[0] | (p[1]<<8); }
static uint32_t rd32(const uint8_t *p){ return (uint32_t)p[0] | (p[1]<<8) | (p[2]<<16) | ((uint32_t)p[3]<<24); }

/* AES-128-CBC: encrypt (for CBC-MAC) or decrypt a run of 16-byte blocks. */
static int aes_cbc(const uint8_t key[16], const uint8_t iv[16],
                   const uint8_t *in, uint8_t *out, int nblocks, int encrypt)
{
    int cipher = register_cipher(&aes_desc);
    symmetric_CBC cbc;
    if (cbc_start(cipher, iv, key, 16, 0, &cbc) != CRYPT_OK) return -1;
    int rc;
    if (encrypt) rc = cbc_encrypt(in, out, nblocks*BLOCK, &cbc);
    else         rc = cbc_decrypt(in, out, nblocks*BLOCK, &cbc);
    /* no cbc_done(): the vendored tomcrypt subset omits it and the CBC state
     * holds no heap resources, so there is nothing to release. */
    return rc == CRYPT_OK ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: %s IN.gci OUT.secbin\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 2; }
    fseek(f, 0, SEEK_END); long fsz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc(fsz);
    if (fread(d, 1, fsz, f) != (size_t)fsz) { fprintf(stderr, "read error\n"); return 2; }
    fclose(f);

    if (memcmp(d + 0x14, "STMP", 4) != 0) { fprintf(stderr, "not an SB image (no STMP)\n"); return 3; }
    uint16_t nr_keys   = rd16(d + 0x28);
    uint16_t header_sz = rd16(d + 0x2c);   /* in blocks */
    uint16_t nr_sec    = rd16(d + 0x2e);   /* number of sections */

    const uint8_t *IV = d;                 /* IV = first 16 bytes of the file */
    uint8_t zero[16]; memset(zero, 0, 16);

    /* CBC-MAC over header + section-header table with the all-zero KEK. */
    int macblocks = header_sz + nr_sec;
    uint8_t *tmp = malloc(macblocks * BLOCK);
    uint8_t mac[16];
    if (aes_cbc(zero, zero, d, tmp, macblocks, 1) != 0) { fprintf(stderr, "cbc-mac failed\n"); return 4; }
    memcpy(mac, tmp + (macblocks-1)*BLOCK, 16);
    free(tmp);

    /* Find the key-dictionary slot whose stored CBC-MAC matches, then unwrap DEK. */
    long dict = (long)(header_sz + nr_sec) * BLOCK;
    int slot = -1; uint8_t dek[16];
    for (int i = 0; i < nr_keys; i++) {
        const uint8_t *e = d + dict + i*32;
        if (memcmp(e, mac, 16) == 0) {
            if (aes_cbc(zero, IV, e + 16, dek, 1, 0) != 0) { fprintf(stderr, "dek unwrap failed\n"); return 4; }
            slot = i; break;
        }
    }
    if (slot < 0) { fprintf(stderr, "zero KEK did not match any key slot\n"); return 5; }

    /* Section-header table entry 0 (the single bootable section): id,off,size,flags. */
    const uint8_t *sh = d + (long)header_sz*BLOCK;
    uint32_t s_off = rd32(sh + 4);         /* in blocks */
    uint32_t s_size = rd32(sh + 8);        /* in blocks */
    long pos  = (long)s_off * BLOCK;
    long size = (long)s_size * BLOCK;

    uint8_t *sec = malloc(size);
    if (aes_cbc(dek, IV, d + pos, sec, size/BLOCK, 0) != 0) { fprintf(stderr, "section decrypt failed\n"); return 4; }

    FILE *o = fopen(argv[2], "wb");
    if (!o) { perror("open out"); return 2; }
    fwrite(sec, 1, size, o);
    fclose(o);

    /* --- file-level invariants, independent of sbtoelf (which aborts early on a
     *     bad instruction checksum and so never reaches its own File SHA-1 check) --- */
    /* header SHA-1: SHA1(d[0x14 .. header_sz*16]) == d[0:20] */
    uint8_t hsha[20];
    sha1(d + 0x14, (long)header_sz*BLOCK - 0x14, hsha);
    int hdr_ok = memcmp(hsha, d, 20) == 0;
    /* final file SHA-1: decrypt last 32 bytes (2 blocks) with DEK, IV=file[:16];
     * first 20 == SHA1(file[:filesize-32]). (Rockbox notes the ROM may ignore it,
     * but a correct packer must keep it valid; stock does.) */
    uint8_t dec32[32], fsha[20];
    aes_cbc(dek, IV, d + fsz - 32, dec32, 2, 0);
    sha1(d, fsz - 32, fsha);
    int file_ok = memcmp(dec32, fsha, 20) == 0;

    printf("KEY_SLOT %d\n", slot);
    printf("DEK ");
    for (int i = 0; i < 16; i++) printf("%02x", dek[i]);
    printf("\n");
    printf("SEC_OFF %ld\nSEC_LEN %ld\n", pos, size);
    printf("HDR_SHA1 %s\n", hdr_ok ? "OK" : "FAIL");
    printf("FILE_SHA1 %s\n", file_ok ? "OK" : "FAIL");
    free(sec); free(d);
    return (hdr_ok && file_ok) ? 0 : 10;
}
