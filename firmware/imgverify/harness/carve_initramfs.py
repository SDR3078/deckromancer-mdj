#!/usr/bin/env python3
"""
carve_initramfs.py — carve the exact __initramfs_start..__initramfs_end blob from
a DECRYPTED SB v2 boot section (sbsecdump output), and report the gzip facts the
2.6.31 kernel cares about. zlib stdlib only; no crypto, no project packer.

How the span is determined (and justified):
  The initramfs is linked into vmlinux as the .init.ramfs blob: the gzip-compressed
  cpio at __initramfs_start, occupying a fixed reserved length (CAP) up to
  __initramfs_end, after which the rest of the kernel follows. In this image the
  LOAD@<kernel-addr> payload IS that uncompressed vmlinux. We therefore:
    1. find the kernel LOAD payload,
    2. find the gzip member inside it by magic (1f 8b 08) that decompresses to a
       newc cpio (its offset is reported, to cross-check the known 0x16AC0),
    3. take CAP from the --cap argument (the link-time reserved length, measured
       once from stock) so every image's blob is exactly the bytes the kernel's
       gunzip is handed: the gzip stream followed by zero padding to CAP.
  If --cap is omitted we fall back to "gzip stream length" (correct for an
  unpadded image such as stock) and print it so the caller can reuse it.

Usage: carve_initramfs.py SECTION.secbin OUT.blob [--cap N] [--kaddr 0x40008000]
Prints KEY=VALUE lines (GZOFF, CAP, GZLEN, FLG, FLG_OK, TRAILER_PAD_OK, CPIO_LEN).
Exit 0 if the carve is coherent (gzip found, flags handled by 2.6.31, pad clean).
"""
import sys, struct, zlib, argparse

def walk_find_load(sec, kaddr):
    off = 0
    while off + 16 <= len(sec):
        op = sec[off+1]
        if op == 2:
            addr, ln, crc = struct.unpack_from('<III', sec, off+4)
            if addr == kaddr:
                return off+16, off+16+ln
            off += 16 + ((ln + 15) & ~15)
        elif op in (0, 1, 3, 4, 5, 6):
            off += 16
        else:
            break
    return None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('section'); ap.add_argument('outblob')
    ap.add_argument('--cap', type=int, default=0)
    ap.add_argument('--kaddr', default='0x40008000')
    a = ap.parse_args()
    kaddr = int(a.kaddr, 16)
    sec = open(a.section, 'rb').read()

    pl = walk_find_load(sec, kaddr)
    if not pl:
        print(f"CARVE_OK 0\nERROR no LOAD@{kaddr:#x}"); return 1
    p0, p1 = pl

    # find gzip member inside payload
    i = p0; gz = None
    while True:
        i = sec.find(b'\x1f\x8b\x08', i, p1)
        if i < 0: break
        try:
            d = zlib.decompressobj(16 + zlib.MAX_WBITS)
            cpio = d.decompress(sec[i:p1]) + d.flush()
        except Exception:
            i += 1; continue
        if cpio[:6] == b'070701':
            gz = (i, (p1 - i) - len(d.unused_data), cpio); break
        i += 1
    if not gz:
        print("CARVE_OK 0\nERROR no gzip-cpio in kernel LOAD payload"); return 1
    gzabs, gzlen, cpio = gz
    gzoff = gzabs - p0

    # gzip header FLG byte (offset 3). 2.6.31 gunzip only skips FNAME (0x08); any
    # of FEXTRA(0x04)/FCOMMENT(0x10)/FHCRC(0x02)/reserved would break it.
    flg = sec[gzabs+3]
    flg_ok = (flg & ~0x08) == 0

    cap = a.cap if a.cap else gzlen
    blobstart = gzabs
    blobend = gzabs + cap
    if blobend > p1:
        print(f"CARVE_OK 0\nERROR cap {cap} overruns payload"); return 1
    blob = sec[blobstart:blobend]

    # bytes after the gzip stream up to CAP must be zero padding (kernel skips them)
    pad = sec[gzabs+gzlen:gzabs+cap]
    pad_ok = all(b == 0 for b in pad)

    open(a.outblob, 'wb').write(blob)
    print(f"CARVE_OK 1")
    print(f"GZOFF {gzoff:#x}")
    print(f"CAP {cap}")
    print(f"GZLEN {gzlen}")
    print(f"PAD_LEN {len(pad)}")
    print(f"FLG {flg:#04x}")
    print(f"FLG_OK {int(flg_ok)}")
    print(f"TRAILER_PAD_OK {int(pad_ok)}")
    print(f"CPIO_LEN {len(cpio)}")
    return 0 if (flg_ok and pad_ok) else 1

if __name__ == '__main__':
    sys.exit(main())
