#!/usr/bin/env python3
"""pyrb_read.py FOLDER — every .DAT and .EXT of the folder read by pyrekordbox, a reader that is not ours: all its tags, and in its cue tags as many entries
as they say. Prints how many entries that were; ends with 1 when a file is not read, has no cue tag, or there are fewer than six entries in all.

pyrekordbox 0.4.4 knows only the entries that rekordbox writes. Of those that a CDJ writes, and this player for a new memory point (dj/mdj_cues.h, FINDINGS
Addendum 109), it is told two things: the word @0x14 of a PCPT may be 0, and a PCP2 may have 44 bytes, which end with the length of its comment."""
import glob, sys
from construct import If, Int8ub, Int32ub, OneOf, Padding, this
from pyrekordbox.anlz import AnlzFile, structs


def instead(struct, which, new):
    """the one part of a struct for which which(part) holds becomes `new`, under its name"""
    at = [i for i, part in enumerate(struct.subcons) if which(part)]
    assert len(at) == 1, "pyrekordbox describes an entry otherwise than 0.4.4 does"
    struct.subcons[at[0]] = struct.subcons[at[0]].name / new if struct.subcons[at[0]].name else new


instead(structs.AnlzCuePoint, lambda p: p.name == "u1", OneOf(Int32ub, (0x10000, 0)))
for name in ("color_code", "color_red", "color_green", "color_blue"):
    instead(structs.AnlzCuePoint2, lambda p: p.name == name, If(this.len_entry != 44, Int8ub))
last = structs.AnlzCuePoint2.subcons[-1]
instead(structs.AnlzCuePoint2, lambda p: p is last, If(this.len_entry != 44, Padding(this.len_entry - 48 - this.len_comment)))

n = 0
for p in glob.glob(sys.argv[1] + "/*.DAT") + glob.glob(sys.argv[1] + "/*.EXT"):
    f = AnlzFile.parse_file(p)
    assert "PCOB" in [t.type for t in f.tags], p
    n += sum(len(t.content.entries) for t in f.tags if t.type in ("PCOB", "PCO2"))
print("entries parsed:", n)
sys.exit(0 if n >= 6 else 1)
