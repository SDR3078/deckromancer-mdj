#!/usr/bin/env python3
"""libpin.py — the facts of Sander's library that the gate checks, kept out of the tree's text (DECISIONS Q85, Sander's
decision of 2026-11-15: "the gate's own checks get neutral wording in the next add-on release"; FINDINGS Addendum 82 §17).
A check that held a track's title, artist or file name, or the library's size, as a literal now takes the value from the
export at run time (the track rows as tests/pdb_read.py reads them; the artist table read here) and uses it exactly as it
used the literal: the same string, compared the same way. Every value is pinned: before it is handed out, a keyed sha256 of
it must equal its pin below, made from the literal the check held. The key is sha256 over a fixed prefix and the export's
own bytes, so a pin can be checked or made only with the private export (the export's plain sha256, which
release/inputs/private.sha256 publishes, does not give it). An export other than the pinned one fails every value, as it
failed the literal checks.

  libpin.py EXPORT.pdb NAME          prints NAME's value, exit 0; nothing printed and exit 1 if it is not the pinned one
  libpin.py EXPORT.pdb --shell       one line of shell assignments (verify.sh evals it): LIB_TRACKS, A_TITLE, A_ARTIST,
                                     A_FILE, B_TITLE, B_ARTIST; exit 1 and nothing printed if any value fails its pin
  libpin.py EXPORT.pdb --make NAME   NAME's pin as this export gives it (to pin a value anew: needs the private export)
  libpin.py --selftest EXPORT.pdb    value() hands out every value of the pinned export, and refuses each one character off
                                     and every value of a copy of the export with one byte changed: 14 cases, each an "ok"
                                     line ("LIBPIN SELFTEST PASSED (13 values)"; verify.sh pins both)
As a module: value(pdb, name) (ValueError when not pinned); VALUES.
One of the gate's own checkers (HANDOVER.md §7, since release A59), with its selftest's 14 cases and 13 values pinned.
"""
import hashlib, os, shlex, struct, sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pdb_read

# name: (what it is, the recipe, the pin). The rows: 134 is track A, 522 track B, 78 track C (tests/real_tracks.py); 683 the
# title before A in the title list, 580 the one after it (an .m4a), 523 a playlist's entry with 524 after it, 404 the title
# list's entry after 523 (tests/mdj900_check.py).
VALUES = {
    "tracks":      ("the number of tracks tests/pdb_read.py parses (its 'parsed N tracks' line)", ("count",),
                    "6a1e5e0c4980041b69d287f804b829cd87a5054d5605e782b2eb98253a2e8ca6"),
    "A.title":     ("row 134's title", ("title", 134), "326af6856fca27616c470e3383e3c0fb40696d9bb9d9957f550bee7befd06e85"),
    "A.artist":    ("row 134's artist", ("artist", 134), "4d9d934c3bf9e86ac2918e723e4488966b2cd5842d8fb5fad9334391d53e757d"),
    "A.file":      ("row 134's file name", ("file", 134), "f708317ae0dad9bf4509c2d91223f32792aee4e1e5728dd62604299a22e6107a"),
    "B.title":     ("row 522's title", ("title", 522), "63846a7865d7deeaea3ff71f80ab010fd4ab49392745b4ba98d93d715b11108e"),
    "B.artist":    ("row 522's artist", ("artist", 522), "65829c4d35c3f0f0c0a616522b4bcbc39450b0d4c5672c839ebdd2585a20f42b"),
    "683.title":   ("row 683's title", ("title", 683), "c09684643ddb2d59c9968f7c464d8c117f33bd7e7e929fa67821cf9d9cc68d2e"),
    "683.file":    ("row 683's file name", ("file", 683), "b29dbaaceba1197cb39f57cff65c90b7e51e873b06204bb9869ec147049975c2"),
    "580.prefix":  ("the first 14 characters of row 580's title", ("title14", 580), "0e61c9e67907dac0847a7a52fe1ab3b24b2d85263da9ec38318a5e610cda6d40"),
    "523.title":   ("row 523's title", ("title", 523), "6e399a18dcbeb8b597858bb7abdd8207bd5d02c577d0ee10bb5ca66024998321"),
    "523.file":    ("row 523's file name", ("file", 523), "f861193859394f8a60c4744ff07b46dfc03f0da0507e9551f8a0875f0b2320ac"),
    "524.title":   ("row 524's title", ("title", 524), "a93553c5c78888bad0e1d98e771d34d6c71d5fae48a1cd250af34b93072923e0"),
    "404.prefix":  ("the first 18 characters of row 404's title", ("title18", 404), "976d60321a0f3c17eecbb2b9b9b51dd9dab235f3e800c876a71425f2a7c9e65e"),
}
SHELL = (("LIB_TRACKS", "tracks"), ("A_TITLE", "A.title"), ("A_ARTIST", "A.artist"), ("A_FILE", "A.file"),
         ("B_TITLE", "B.title"), ("B_ARTIST", "B.artist"))

def _key(blob):
    return hashlib.sha256(b"mdj libpin v1 (DECISIONS Q85)\0" + blob).digest()

def pin(blob, name, val):
    return hashlib.sha256(_key(blob) + name.encode() + b"\0" + val.encode("utf-8")).hexdigest()

def _tables(d):
    _, _, ntab = struct.unpack_from("<III", d, 0); off = 0x1c; firsts = {}
    for _ in range(ntab):
        t, _e, f, _l = struct.unpack_from("<4I", d, off); off += 16; firsts[t] = f
    return firsts

def _tracks(d):
    """the track rows as pdb_read.py's main() counts them: a row with an id, a title or file path and a tempo in range, once per id"""
    out = {}
    for rp, _pt in pdb_read.walk_table(d, _tables(d).get(0)):
        try: t = pdb_read.parse_track_row(d, rp)
        except Exception: continue
        if t["id"] and (t["file_path"] or t["title"]) and 0 < t["bpm"] < 1000: out.setdefault(t["id"], t)
    return out

def _artists(d):
    """the artist table (crate-digger artist_row): id at 4, the name's offset a byte at 9, or a u16 at 0x0a when subtype is 0x64"""
    out = {}
    for rp, _pt in pdb_read.walk_table(d, _tables(d).get(2)):
        st = struct.unpack_from("<H", d, rp)[0]; aid = struct.unpack_from("<I", d, rp + 4)[0]
        o = struct.unpack_from("<H", d, rp + 0x0a)[0] if st == 0x64 else d[rp + 9]
        out.setdefault(aid, pdb_read.dsql_string(d, rp + o))
    return out

def raw(blob, name):
    """NAME's value as this export gives it, unchecked"""
    recipe = VALUES[name][1]; tr = _tracks(blob)
    if recipe[0] == "count": return str(len(tr))
    row = tr.get(recipe[1])
    if row is None: raise ValueError(f"{name}: the export has no row {recipe[1]}")
    if recipe[0] == "title": return row["title"]
    if recipe[0] == "title14": return row["title"][:14]
    if recipe[0] == "title18": return row["title"][:18]
    if recipe[0] == "file": return row["file_path"].rsplit("/", 1)[-1]
    if recipe[0] == "artist": return _artists(blob).get(row["artist_id"], "")
    raise ValueError(name)

def value(pdb, name, blob=None):
    """NAME's value from the export at pdb, after its pin: ValueError when it is not the pinned value"""
    blob = open(pdb, "rb").read() if blob is None else blob
    v = raw(blob, name)
    if pin(blob, name, v) != VALUES[name][2]: raise ValueError(f"{name} ({VALUES[name][0]}): not the pinned value")
    return v

def selftest(pdb):
    """value(), the function every leg's value comes through, hands out each value of the pinned export, and refuses the same
    value one character off (raw() made to answer it) and every value of the export with one byte changed: a pin check that
    stopped comparing fails here"""
    global raw
    blob = open(pdb, "rb").read(); fails = 0; real_raw = raw
    for name in VALUES:
        try: v = value(pdb, name, blob); good = True
        except ValueError: v, good = "", False
        refused = True
        if v:
            off = v[:-1] + chr(ord(v[-1]) ^ 1)
            raw = lambda b, n, _off=off, _name=name: _off if n == _name else real_raw(b, n)
            try: value(pdb, name, blob); refused = False
            except ValueError: pass
            finally: raw = real_raw
        print(f"  {'ok  ' if good and refused else 'FAIL'}  {name}: {VALUES[name][0]}: value() hands out its pinned value, and refuses "
              f"it one character off")
        fails += not (good and refused)
    other = bytearray(blob); other[len(other) // 2] ^= 1; other = bytes(other); handed = 0
    for name in VALUES:
        try: value(pdb, name, other); handed += 1
        except (ValueError, IndexError, struct.error): pass
    print(f"  {'ok  ' if handed == 0 else 'FAIL'}  the export with one byte changed: value() hands out {handed} of its {len(VALUES)} "
          f"values (0 wanted)")
    fails += handed != 0
    print(f"LIBPIN SELFTEST {'PASSED' if not fails else 'FAILED'} ({len(VALUES)} values{'' if not fails else f', {fails} failure(s)'})")
    return 1 if fails else 0

def main(a):
    if len(a) == 2 and a[0] == "--selftest": return selftest(a[1])
    if len(a) == 3 and a[1] == "--make":
        blob = open(a[0], "rb").read(); print(pin(blob, a[2], raw(blob, a[2]))); return 0
    if len(a) == 2 and a[1] == "--shell":
        blob = open(a[0], "rb").read()
        try: out = [f"{var}={shlex.quote(value(a[0], name, blob))}" for var, name in SHELL]
        except ValueError as e: print(f"libpin.py: {e}", file=sys.stderr); return 1
        print(" ".join(out)); return 0
    if len(a) == 2 and a[1] in VALUES:
        try: print(value(a[0], a[1]))
        except ValueError as e: print(f"libpin.py: {e}", file=sys.stderr); return 1
        return 0
    print(__doc__, file=sys.stderr); return 2

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
