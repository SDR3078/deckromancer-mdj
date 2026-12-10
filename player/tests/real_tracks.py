#!/usr/bin/env python3
"""real_tracks.py — finds the gate's three real tracks in an MDJ_REAL folder by what they are, not by their names (DECISIONS
Q85, Sander's decision of 2026-11-15: the gate's own checks name no track of his library; FINDINGS Addendum 82 §17).
The tracks, by their rows in the export: A, row 134 (122 BPM, the beat, cue and write-back sessions'); B, row 522 (the VBR
LAME file, artwork 179, the LINK sessions'); C, row 78 (no artwork). player/tests/real_dir.py lays each out as STEM.mp3,
.DAT, .EXT and .2EX; this finds STEM through the track's own analysis: the .DAT whose PPTH tag (the audio's path on the
stick, as rekordbox wrote it) is the row's file path in the export (read by tests/pdb_read.py). Each must be found exactly
once, its .mp3, .EXT and .2EX beside it, and the .mp3's size must be the row's file size: a folder laid out otherwise is
refused, never guessed at.
  real_tracks.py MDJ_REAL EXPORT.pdb     prints RA=... RB=... RC=...: shell words, each track's path without its extension
                                         (MDJ_REAL made absolute), exit 0; or the reason on stderr, nothing on stdout, exit 1
As a module: tracks(real, pdb) -> {"A": path, "B": path, "C": path} (the same paths), or ValueError; ROWS.
One of the gate's own checkers (HANDOVER.md §7, since release A59): it picks the files every real-track leg uses. It has no
selftest of its own: a set MDJ_REAL whose three tracks it does not all find fails verify.sh (§6), and release_run.sh refuses
to start.
"""
import os, shlex, struct, sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pdb_read

ROWS = {"A": 134, "B": 522, "C": 78}

def rows(pdb):
    """{row id: (file path, file size)} of the export's track rows"""
    d = open(pdb, "rb").read()
    _, _, ntab = struct.unpack_from("<III", d, 0); off = 0x1c; first = None
    for _ in range(ntab):
        t, _e, f, _l = struct.unpack_from("<4I", d, off); off += 16
        if t == 0: first = f
    out = {}
    for rp, _pt in pdb_read.walk_table(d, first):
        try: r = pdb_read.parse_track_row(d, rp)
        except Exception: continue
        out.setdefault(r["id"], (r["file_path"], struct.unpack_from("<I", d, rp + 0x10)[0]))   # crate-digger: file_size at 0x10
    return out

def ppth(dat):
    """the PPTH tag's path in an ANLZ .DAT (big-endian tags after the file header; the path UTF-16BE), or None"""
    d = open(dat, "rb").read()
    if d[:4] != b"PMAI" or len(d) < 12: return None
    pos = struct.unpack_from(">I", d, 4)[0]
    while pos + 16 <= len(d):
        tag = d[pos:pos + 4]; tl = struct.unpack_from(">I", d, pos + 8)[0]
        if tl < 12: return None
        if tag == b"PPTH":
            n = struct.unpack_from(">I", d, pos + 12)[0]
            return d[pos + 16:pos + 16 + n].decode("utf-16-be", "replace").rstrip("\x00")
        pos += tl
    return None

def tracks(real, pdb):
    real = os.path.abspath(real); by_row = rows(pdb); dats = {}
    for f in sorted(os.listdir(real)):
        p = os.path.join(real, f)
        if f.endswith(".DAT") and os.path.isfile(p): dats.setdefault(ppth(p), []).append(p[:-4])
    out = {}
    for name, row in ROWS.items():
        if row not in by_row: raise ValueError(f"track {name}: the export has no row {row}")
        path, size = by_row[row]; stems = dats.get(path, [])
        if len(stems) != 1: raise ValueError(f"track {name} (row {row}): {len(stems)} .DAT in {real} name its audio's path (one wanted)")
        s = stems[0]
        for x in (".mp3", ".EXT", ".2EX"):
            if not os.path.isfile(s + x): raise ValueError(f"track {name} (row {row}): no {os.path.basename(s)}{x} beside its .DAT")
        if os.path.getsize(s + ".mp3") != size:
            raise ValueError(f"track {name} (row {row}): its .mp3 is {os.path.getsize(s + '.mp3')} B, the row says {size} B")
        out[name] = s
    return out

def main(a):
    if len(a) != 2: print(__doc__, file=sys.stderr); return 2
    try: t = tracks(a[0], a[1])
    except (OSError, ValueError, struct.error) as e: print(f"real_tracks.py: {e}", file=sys.stderr); return 1
    print(" ".join(f"R{k}={shlex.quote(v)}" for k, v in sorted(t.items())))
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
