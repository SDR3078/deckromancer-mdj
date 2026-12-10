#!/usr/bin/env python3
"""ANLZ fixtures the gate's C tools cannot make, for the S6 load check (each file rewritten with the list as loaded must come
back byte for byte: Addendum 58 second review S6).

  anlz_odd.py DAT EXT OUT_DAT
      writes OUT_DAT: the DAT with the EXT's PCO2 tag appended after its own tags, the PMAI length updated (the tags still tile).
      A layout the writer does not keep: its DAT rewrite emits only the two PCOB tags, so a write-back would drop the PCO2 and its
      comments. The rewrite is SHORTER than the file, so it exercises the S6 check's on<bn side (verify.sh's one S6 leg).

  anlz_odd.py --s6grow DAT EXT OUT_DAT OUT_EXT
      writes the crafted pair of Addendum 58 review finding stick-4, whose DAT rewrite GROWS while it changes bytes, so it
      exercises the S6 check's "may add" (on>bn) side — the branch no gate leg reached. OUT_EXT is the EXT with four memory cues
      (30, 60, 90, 120 s) the DAT lacks, appended to its PCO2(0) tag as the writer writes them (so the EXT still round-trips).
      OUT_DAT is the DAT with its PCOB(0) dropped and OUT_EXT's PCO2(1) appended: it has the two hot cues but no memory cue tag.
      A write-back then rebuilds the DAT's PCOB(0) with the four memory cues and drops the appended PCO2, so the rewrite is LONGER
      than the file and its bytes differ where the PCO2 was — which S6 must refuse.

The player must leave such a track's files alone. Exit 0 = written."""
import struct, sys


def tags(b):
    """(fourcc, type|None, offset, length) of each tag after the PMAI header, while they tile the file"""
    i = struct.unpack(">I", b[4:8])[0]; out = []
    while i + 12 <= len(b):
        tl = struct.unpack(">I", b[i + 8:i + 12])[0]
        if tl < 12 or i + tl > len(b):
            break
        fourcc = b[i:i + 4]
        ty = struct.unpack(">I", b[i + 12:i + 16])[0] if fourcc in (b"PCOB", b"PCO2") and i + 16 <= len(b) else None
        out.append((fourcc, ty, i, tl)); i += tl
    return out


def mem_pcp2(time_ms):
    """one PCP2 memory-cue entry (hot 0, type cue, no comment, no colour), byte for byte as mdj_pcp2_put writes it (88 B)"""
    e = bytearray(88)
    e[0:4] = b"PCP2"
    struct.pack_into(">I", e, 4, 16)            # header length
    struct.pack_into(">I", e, 8, 88)            # entry length
    struct.pack_into(">I", e, 0x0c, 0)          # hot_cue = 0 (memory)
    e[0x10] = 1                                 # type = cue
    e[0x11] = 0; e[0x12] = 0x03; e[0x13] = 0xe8
    struct.pack_into(">I", e, 0x14, time_ms)    # time ms
    struct.pack_into(">I", e, 0x18, 0xffffffff) # loop end (0xffffffff = cue, not loop)
    e[0x1c] = 0                                 # color_id
    e[0x1d] = 1
    struct.pack_into(">H", e, 0x24, 0)          # loop numerator
    struct.pack_into(">H", e, 0x26, 0)          # loop denominator
    struct.pack_into(">I", e, 0x28, 0)          # len_comment
    e[0x2c] = 0                                 # color_code; no RGB
    return bytes(e)


def s6grow(dat_path, ext_path, out_dat, out_ext):
    dat = open(dat_path, "rb").read(); ext = open(ext_path, "rb").read()
    if dat[:4] != b"PMAI" or ext[:4] != b"PMAI":
        sys.exit("not ANLZ files")
    # OUT_EXT: append four memory cues to the EXT's PCO2(0) tag (and update its count, its length and the PMAI total)
    pco2_0 = [(i, tl) for fc, ty, i, tl in tags(ext) if fc == b"PCO2" and ty == 0]
    if not pco2_0:
        sys.exit("the EXT has no PCO2(0) (memory) tag")
    i, tl = pco2_0[0]
    entries = b"".join(mem_pcp2(t) for t in (30000, 60000, 90000, 120000))
    old_count = struct.unpack(">H", ext[i + 0x10:i + 0x12])[0]
    newtag = bytearray(ext[i:i + tl])
    struct.pack_into(">H", newtag, 0x10, old_count + 4)         # count
    struct.pack_into(">I", newtag, 8, tl + len(entries))        # tag length
    newtag += entries
    new_ext = bytearray(ext[:i] + bytes(newtag) + ext[i + tl:])
    struct.pack_into(">I", new_ext, 8, len(new_ext))            # PMAI total
    open(out_ext, "wb").write(new_ext)
    # OUT_DAT: drop the DAT's PCOB(0), append OUT_EXT's PCO2(1) (the hot cues) so the DAT has no memory cue tag
    hdr = struct.unpack(">I", dat[4:8])[0]
    body = b"".join(dat[i:i + tl] for fc, ty, i, tl in tags(dat) if not (fc == b"PCOB" and ty == 0))
    pco2_1 = [bytes(new_ext[i:i + tl]) for fc, ty, i, tl in tags(bytes(new_ext)) if fc == b"PCO2" and ty == 1]
    if not pco2_1:
        sys.exit("the EXT has no PCO2(1) (hot) tag")
    new_dat = bytearray(dat[:hdr] + body + pco2_1[0])
    struct.pack_into(">I", new_dat, 8, len(new_dat))            # PMAI total
    open(out_dat, "wb").write(new_dat)
    print(f"{out_dat}: {len(dat)} -> {len(new_dat)} B (PCOB(0) dropped, PCO2(1) appended); "
          f"{out_ext}: {len(ext)} -> {len(new_ext)} B (four memory cues)")


if len(sys.argv) == 6 and sys.argv[1] == "--s6grow":
    s6grow(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5])
elif len(sys.argv) == 4 and not sys.argv[1].startswith("--"):
    dat = open(sys.argv[1], "rb").read(); ext = open(sys.argv[2], "rb").read()
    if dat[:4] != b"PMAI" or ext[:4] != b"PMAI":
        sys.exit("not ANLZ files")
    pco2 = [(i, tl) for fc, ty, i, tl in tags(ext) if fc == b"PCO2"]
    if not pco2:
        sys.exit("the EXT has no PCO2 tag")
    i, tl = pco2[0]
    new = bytearray(dat + ext[i:i + tl]); new[8:12] = struct.pack(">I", len(new))
    open(sys.argv[3], "wb").write(new)
    print(f"{sys.argv[3]}: {len(dat)} + {tl} B (the EXT's PCO2 appended)")
else:
    sys.exit("usage: anlz_odd.py DAT EXT OUT_DAT | --s6grow DAT EXT OUT_DAT OUT_EXT")
