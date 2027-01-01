#!/usr/bin/env python3
"""synth_stick.py OUT_DIR [--tracks N] [--long SECONDS] [--keymap TEXT] — a synthetic rekordbox stick (test player 6i, FINDINGS Addendum 96):
nothing of anyone's library, only tests/testdata/'s synthetic fixtures and made-up names. It writes:
  - PIONEER/rekordbox/export.pdb, DeviceSQL as rekordbox writes it and as the player's parser reads it (mdj_library.h; the page layout
    crate-digger's rekordbox_pdb.ksy describes): a header page and one data page per table — the tracks (N, 12 by default: ids 1..N, titles
    "SYNTH TRACK 01".., artists "SYNTH ARTIST A"/"B", album "SYNTH ALBUM", keys "8A"/"9A", 120.00-131.00 BPM), the artists, the album, the
    keys, the playlist tree (SYNTH LIST A with five entries, SYNTH LIST B with three, the folder SYNTH FOLDER holding SYNTH LIST C with two),
    the playlist entries; no artwork;
  - each track's audio under Contents/SYNTH/ (a copy of synth_caseD_lame.mp3) and its ANLZ0000.DAT/.EXT under PIONEER/USBANLZ/ (the
    synthetic analysis, synth_caseD.DAT/.EXT);
  - with --long S, the last track's audio is synth_caseA.mp3's frames back to back for S seconds (a load that reads more over LINK);
  - with --keymap TEXT, MDJ_KEYMAP.txt with TEXT (\\r and \\n as written: CRLF as Notepad saves it), or with --keymap-only TEXT that file
    alone (a stick without a library).
Exit 0, or 2 on a usage error."""
import os, shutil, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TD = os.path.join(HERE, "testdata")
PAGE = 4096


def dstr(s):
    """a DeviceSQL string: short ASCII, long ASCII from 127 letters on, or UTF-16 as rekordbox writes a text with any other letter in it. (Bytes: a string made
    elsewhere)"""
    if isinstance(s, bytes):
        return s
    if not s.isascii():
        u = s.encode("utf-16-le")
        return struct.pack("<BHB", 0x90, len(u) + 4, 0) + u
    b = s.encode("ascii")
    if len(b) > 126:
        return struct.pack("<BHB", 0x40, len(b) + 4, 0) + b
    return bytes([((len(b) + 1) << 1) | 1]) + b


def page(index, ttype, rows, nxt=0):
    """one data page: the rows in its heap from 0x28, the row index at its end (16 offsets and their present flags a group, from the end)"""
    p = bytearray(PAGE)
    heap = bytearray()
    offs = []
    for r in rows:
        offs.append(len(heap)); heap += r
        if len(heap) % 2: heap += b"\0"
    n = len(rows)
    ngroups = (n + 15) // 16
    assert 0x28 + len(heap) <= PAGE - ngroups * 0x24, "rows do not fit one page"
    struct.pack_into("<IIIIII", p, 0, 0, index, ttype, nxt, 1, 0)
    v = (n & 0x1fff) | (n << 13)                                      # num_row_offsets (low 13 bits), num_rows (high 11 bits)
    p[0x18:0x1b] = bytes([v & 255, (v >> 8) & 255, (v >> 16) & 255]); p[0x1b] = 0x24   # a data page (not an index page: no 0x40)
    struct.pack_into("<HH", p, 0x1c, PAGE - 0x28 - len(heap), len(heap))
    p[0x28:0x28 + len(heap)] = heap
    for g in range(ngroups):
        gend = PAGE - g * 0x24
        flags = 0
        for r in range(16):
            i = g * 16 + r
            if i >= n: break
            struct.pack_into("<H", p, gend - 6 - 2 * r, offs[i]); flags |= 1 << r
        struct.pack_into("<H", p, gend - 4, flags)
    return bytes(p)


def track_row(tid, title, artist_id, album_id, key_id, bpm100, duration, path, anlz):
    fixed = bytearray(0x88)
    struct.pack_into("<HH", fixed, 0, 0x24, 0)
    struct.pack_into("<I", fixed, 0x08, 44100)
    struct.pack_into("<I", fixed, 0x1c, 0)                            # artwork_id: none
    struct.pack_into("<I", fixed, 0x20, key_id)
    struct.pack_into("<I", fixed, 0x30, 192)
    struct.pack_into("<I", fixed, 0x38, bpm100)
    struct.pack_into("<I", fixed, 0x40, album_id)
    struct.pack_into("<I", fixed, 0x44, artist_id)
    struct.pack_into("<I", fixed, 0x48, tid)
    struct.pack_into("<H", fixed, 0x54, duration)
    strings = {14: anlz, 17: title, 20: path}
    body = bytearray()
    for k in range(21):
        struct.pack_into("<H", fixed, 0x5e + 2 * k, 0x88 + len(body))
        body += dstr(strings.get(k, ""))
    return bytes(fixed + body)


def build(out, ntracks=12, long_s=0, keymap=None, keymap_only=False):
    if os.path.exists(out): shutil.rmtree(out)
    os.makedirs(out)
    if keymap is not None:
        with open(os.path.join(out, "MDJ_KEYMAP.txt"), "w", newline="") as f: f.write(keymap)
        if keymap_only: return 0
    os.makedirs(os.path.join(out, "PIONEER", "rekordbox")); os.makedirs(os.path.join(out, "Contents", "SYNTH"))
    tracks = []
    for i in range(1, ntracks + 1):
        path = "/Contents/SYNTH/synth%02d.mp3" % i
        anlz = "/PIONEER/USBANLZ/P0%02d/0000%04X/ANLZ0000.DAT" % (i % 4, 0xA000 + i)
        title = "SYNTH TRACK %02d" % i
        tracks.append(track_row(i, title, 1 + (i % 2), 1, 1 + (i % 2), 12000 + 100 * (i - 1), 12, path, anlz))
        dst = os.path.join(out, path.lstrip("/"))
        src = os.path.join(TD, "synth_caseD_lame.mp3")
        if long_s and i == ntracks:
            a = open(os.path.join(TD, "synth_caseA.mp3"), "rb").read()
            with open(dst, "wb") as f:
                for _ in range(max(1, (long_s + 11) // 12)): f.write(a)
        else:
            shutil.copyfile(src, dst)
        ad = os.path.join(out, os.path.dirname(anlz.lstrip("/"))); os.makedirs(ad, exist_ok=True)
        shutil.copyfile(os.path.join(TD, "synth_caseD.DAT"), os.path.join(ad, "ANLZ0000.DAT"))
        shutil.copyfile(os.path.join(TD, "synth_caseD.EXT"), os.path.join(ad, "ANLZ0000.EXT"))
    artists = [struct.pack("<HHIBB", 0x60, 0, aid, 3, 10) + dstr(name) for aid, name in ((1, "SYNTH ARTIST A"), (2, "SYNTH ARTIST B"))]
    albums = [struct.pack("<HHIIIIBB", 0x80, 0, 0, 1, 1, 0, 3, 22) + dstr("SYNTH ALBUM")]
    keys = [struct.pack("<II", kid, kid) + dstr(name) for kid, name in ((1, "8A"), (2, "9A"))]
    # the playlist tree: (parent, sort, id, folder, name)
    tree = [(0, 0, 1, 0, "SYNTH LIST A"), (0, 1, 2, 0, "SYNTH LIST B"), (0, 2, 3, 1, "SYNTH FOLDER"), (3, 0, 4, 0, "SYNTH LIST C")]
    pls = [struct.pack("<IIIII", parent, 0, sort, pid, folder) + dstr(name) for parent, sort, pid, folder, name in tree]
    entries = []
    for pid, ids in ((1, (5, 3, 9, 1, 7)), (2, (2, 4, 6)), (4, (8, 10))):
        for idx, tid in enumerate(ids):
            if tid <= ntracks: entries.append(struct.pack("<III", idx + 1, tid, pid))
    tables = [(0, tracks), (2, artists), (3, albums), (5, keys), (7, pls), (8, entries)]
    pages, hdr = [], bytearray(PAGE)
    struct.pack_into("<IIII", hdr, 0, 0, PAGE, len(tables), len(tables) + 1)
    for i, (ttype, rows) in enumerate(tables):
        pi = i + 1
        struct.pack_into("<IIII", hdr, 0x1c + 16 * i, ttype, 0, pi, pi)
        pages.append(page(pi, ttype, rows))
    with open(os.path.join(out, "PIONEER", "rekordbox", "export.pdb"), "wb") as f:
        f.write(bytes(hdr)); [f.write(p) for p in pages]
    return 0


def main(argv):
    if len(argv) < 2 or argv[1].startswith("-"):
        print(__doc__); return 2
    out, n, long_s, km, only = argv[1], 12, 0, None, False
    i = 2
    while i < len(argv):
        a = argv[i]
        if a == "--tracks" and i + 1 < len(argv): n = int(argv[i + 1]); i += 2
        elif a == "--long" and i + 1 < len(argv): long_s = int(argv[i + 1]); i += 2
        elif a in ("--keymap", "--keymap-only") and i + 1 < len(argv): km = argv[i + 1].replace("\\r", "\r").replace("\\n", "\n"); only = a == "--keymap-only"; i += 2
        else: print(__doc__); return 2
    if not 1 <= n <= 60: print("--tracks: 1 to 60 (one page of rows)"); return 2
    return build(out, n, long_s, km, only)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
