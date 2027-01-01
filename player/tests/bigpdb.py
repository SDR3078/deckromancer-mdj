#!/usr/bin/env python3
"""bigpdb.py OUT.pdb N_TRACKS N_PLAYLISTS ENTRIES_PER_PLAYLIST [--names] [--letters | --broken] — a synthetic export.pdb of many pages (release A63's second step;
the efficiency review of A63's scratch tool, `work/rel63/scratch/eff/tools/bigpdb.py` and its `_names` variant, put into the tree for the
gate's library and browser legs): made-up names only, nothing of anyone's library. Built with tests/synth_stick.py's own row and page
writers: the track table over as many pages as it takes (each page's next the one after it, the last its own), N_TRACKS tracks ("SYNTH X
TRACK 00001".., their titles' first letters spread over A-Z), 200 artists and 300 albums (with --names 2,000 of each, each track's artist and
album spread over them), 24 keys, N_PLAYLISTS playlists ("SYNTH LIST 001"..) of ENTRIES_PER_PLAYLIST entries each. The same bytes as the
review's for the same arguments. With --letters the titles are as long and as much alike, but in letters with accents, Greek and Cyrillic by turns, a
quarter of them with each accent apart from its letter, as a Mac writes a file's name (release A64, FINDINGS Addendum 104): what the sort and the browser
cost then. With --broken the titles are no text at all: 95 bytes that only go on with a letter and never begin one, all but the last ones the same. Exit 0, or 2
on a usage error."""
import os, struct, sys, unicodedata

sys.dont_write_bytecode = True                  # (python3 -I ignores PYTHONDONTWRITEBYTECODE: no cache in the tree)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import synth_stick as S                                   # noqa: E402 (its row and page writers)


def chunks(rows):
    """the rows split into pages: as many as one page holds, then the next"""
    pages, cur = [], []
    for r in rows:
        cur.append(r)
        try: S.page(0, 0, cur)
        except AssertionError: cur.pop(); pages.append(cur); cur = [r]
    if cur: pages.append(cur)
    return pages


def write_tables(out, tables):
    """an export.pdb of (table type, rows), each table over as many pages as it takes; the pages written (tests/screens_stick.py's export too)"""
    pages, hdr, pi = [], bytearray(S.PAGE), 1
    struct.pack_into("<IIII", hdr, 0, 0, S.PAGE, len(tables), 0)
    for i, (ttype, rows) in enumerate(tables):
        groups = chunks(rows); first = pi
        for k, g in enumerate(groups):
            nxt = pi + 1 if k + 1 < len(groups) else pi
            pages.append(S.page(pi, ttype, g, nxt)); pi += 1
        struct.pack_into("<IIII", hdr, 0x1c + 16 * i, ttype, 0, first, pi - 1)
    struct.pack_into("<I", hdr, 12, pi)
    with open(out, "wb") as f:
        f.write(bytes(hdr)); [f.write(p) for p in pages]
    return pi


# a title of --letters: its words, and the letters its middle one runs through as the plain titles' runs through A-Z
WORDS = (("SÝŃTH", "ŤŘÄÇK", "ÀÁÂÃÄÅĀĂĄÇĆĈĊČĎÈÉÊËĒĔĖĘĚĜĞ"), ("СИНТЙ", "ТРЕКЪ", "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩ"),
         ("ΣΎΝΘΆ", "ΉΧΟΣΏ", "ΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΤΥΦΧΨΩΆΈ"), ("ŚŸÑŢĤ", "ŢŔÅĊĶ", "ŠŞŤŨŪŬŮŰŲŴŶŹŻŽŁŃŅŇŌŎŐŔŖŘÑÒ"))


def broken_title(i):
    """a title as a damaged export may have it, its string marked as plain ASCII: 90 bytes from 0x80 to 0xBF, the same in every title, and five that are its number"""
    text = bytes(0x80 + (7 * k) % 64 for k in range(90)) + bytes(0x80 + int(digit) for digit in "%05d" % ((i * 7919) % 100000))
    return struct.pack("<BHB", 0x40, len(text) + 4, 0) + text


def title(i, letters):
    spread = (i * 7919) % 26
    if not letters:
        return "SYNTH %s TRACK %05d" % ("ABCDEFGHIJKLMNOPQRSTUVWXYZ"[spread], i)
    first, second, middle = WORDS[i % 4]
    return unicodedata.normalize("NFD" if i % 16 < 4 else "NFC", "%s %s %s %05d" % (first, middle[spread], second, i))


def build(out, nt, npl, per, names=False, letters=False, broken=False):
    na, nb = (2000, 2000) if names else (200, 300)
    art = (lambda i: 1 + (i * 7) % na) if names else (lambda i: 1 + i % na)
    alb = (lambda i: 1 + (i * 13) % nb) if names else (lambda i: 1 + i % nb)
    tracks = [S.track_row(i, broken_title(i) if broken else title(i, letters), art(i), alb(i), 1 + i % 24,
                          9000 + (i * 37) % 9000, 180 + i % 200, "/Contents/SYNTH/%03d/synth%05d.mp3" % (i % 100, i),
                          "/PIONEER/USBANLZ/P%03X/%08X/ANLZ0000.DAT" % (i % 256, 0xA0000 + i)) for i in range(1, nt + 1)]
    artists = [struct.pack("<HHIBB", 0x60, 0, a, 3, 10) + S.dstr("SYNTH ARTIST %03d" % a) for a in range(1, na + 1)]
    albums = [struct.pack("<HHIIIIBB", 0x80, 0, 0, 1, a, 0, 3, 22) + S.dstr("SYNTH ALBUM %03d" % a) for a in range(1, nb + 1)]
    keys = [struct.pack("<II", k, k) + S.dstr("%d%s" % ((k - 1) // 2 + 1, "AB"[k % 2])) for k in range(1, 25)]
    pls = [struct.pack("<IIIII", 0, 0, p - 1, p, 0) + S.dstr("SYNTH LIST %03d" % p) for p in range(1, npl + 1)]
    entries = [struct.pack("<III", e + 1, 1 + (p * 131 + e * 17) % nt, p) for p in range(1, npl + 1) for e in range(per)]
    tables = [(0, tracks), (2, artists), (3, albums), (5, keys), (7, pls), (8, entries)]
    return write_tables(out, tables)


def main(argv):
    a = [x for x in argv[1:] if x not in ("--names", "--letters", "--broken")]
    if len(a) != 4 or not all(x.isdigit() for x in a[1:]) or int(a[1]) < 1:
        print(__doc__.split("\n")[0], file=sys.stderr); return 2
    names = "--names" in argv
    nt, npl, per = int(a[1]), int(a[2]), int(a[3])
    pi = build(a[0], nt, npl, per, names, "--letters" in argv, "--broken" in argv)
    print("%s: %d tracks, %d artists, %d albums, %d playlists x %d entries, %d pages, %d bytes" % (
        a[0], nt, 2000 if names else 200, 2000 if names else 300, npl, per, pi, os.path.getsize(a[0])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
