#!/usr/bin/env python3
"""packing_check.py — is an image's initramfs packed as the add-on's builder packs it? (DECISIONS Q90: the add-on's
builder packs with zopfli's blocksplittingmax 60; Q240: the player test image the same, so its room is the add-on's
packing's.)

It reads the image's initramfs gzip, the stream at the start of the kernel's initramfs region up to its end (the
builders pad the rest of the region with zeros), gunzips it to the cpio the kernel unpacks, packs that cpio again with
the installed zopfli (its version is not checked here: setup.sh installs 0.4.3, and verify.sh's pins of v2 and the
add-on hold the flashed images to its bytes) and the add-on builder's own options (build_addon_fw.ZOPFLI_OPTS, read
from it, not copied), and compares the two streams byte for byte. It also wants (FINDINGS Addendum 89 §10) the file the
stock image's length, as every image the builders write (another length is refused at once), the stream whole, ending
at its gzip trailer (nothing cut off), and after it zeros only, exactly to the region's end (INITRAMFS_CAP). The cpio
itself is not judged here: the builders' verify() and verify.sh's member legs do that. Exit 0 and the last line
"PACKED AS THE ADD-ON" when all of it holds; exit 1 and "NOT PACKED AS THE ADD-ON" otherwise, each part that fails
marked NOT on its line. An input it cannot read (a missing file, not an SB image, a stream cut inside the region) ends in a
traceback, exit 1 and no verdict line; a wrong number of arguments, exit 2. It packs a whole initramfs, so it takes about as long as a build's zopfli step (a minute or
two).

usage: packing_check.py IMAGE.gci
"""
import hashlib, os, sys, zlib
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import initramfs_rebuild as IR
from build_addon_fw import ZOPFLI_OPTS
import zopfli.gzip
STOCK_LEN = 11672096   # the length of Gemini's 6.10 file (IR.STOCK_SHA256's): IR.verify() wants every image this long

def main():
    if len(sys.argv) != 2: print(__doc__); sys.exit(2)
    img = sys.argv[1]; d = open(img, "rb").read(); name = os.path.basename(img)
    if len(d) != STOCK_LEN:
        print(f"{name}: {len(d)} B, NOT the stock image's {STOCK_LEN} B\nNOT PACKED AS THE ADD-ON"); sys.exit(1)
    sec, zoff, zlen, cpio, used = IR.read_initramfs(d)   # used: the gzip stream's length (the rest of the LOAD if it never ends)
    vm = bytes(sec[zoff+16:zoff+16+zlen]); gz = vm[IR.GZOFF:IR.GZOFF+used]; rest = vm[IR.GZOFF+used:IR.GZOFF+IR.INITRAMFS_CAP]
    dj = zlib.decompressobj(16+zlib.MAX_WBITS); dj.decompress(gz); ended = dj.eof and not dj.unused_data
    sha = lambda b: hashlib.sha256(b).hexdigest(); no = lambda good: "" if good else "NOT "
    print(f"{name}: {len(d)} B, the stock image's length; initramfs gzip {used} B of the {IR.INITRAMFS_CAP} B region (room "
          f"{IR.INITRAMFS_CAP-used} B), {no(ended)}ending at its gzip trailer, sha256 {sha(gz)[:16]}; it unpacks to a "
          f"{len(cpio)} B cpio, sha256 {sha(cpio)[:16]}")
    again = zopfli.gzip.compress(bytes(cpio), **ZOPFLI_OPTS)
    print(f"  that cpio packed again with zopfli and the add-on builder's options {ZOPFLI_OPTS!r}: {len(again)} B, sha256 "
          f"{sha(again)[:16]}, {no(again == gz)}the same stream")
    whole = len(rest) == IR.INITRAMFS_CAP - used; zeros = not any(rest)
    print(f"  the region after the stream: {len(rest)} B{'' if whole else f', NOT the {IR.INITRAMFS_CAP-used} B to its end'}, "
          f"{no(zeros)}zeros only")
    same = ended and again == gz and whole and zeros
    print("PACKED AS THE ADD-ON" if same else "NOT PACKED AS THE ADD-ON")
    sys.exit(0 if same else 1)

if __name__ == "__main__":
    main()
