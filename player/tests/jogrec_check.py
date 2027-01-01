#!/usr/bin/env python3
"""jogrec_check.py FILE — the jog recorder's file from tests/testdata/sim_jogrec.txt (test player 6a, FINDINGS Addendum 78 §2), read
from the format in player/src/dj/mdj_jogrec.h's header comment (not from the writer's code): the header (MDJJOGR1, 64 and 12 bytes,
unit type 0x0d, the MDJ-900's 3840 counts a turn, JOG_DIR 1 (no MDJ_KEYMAP.txt), 33.33 rpm, a read every 1000 us, not filled) and exactly the session's
records: its nine reads between JOGREC 1 and JOGREC 0 (the record at 50 ms before it and the one at 400 ms after it not there), each
with its time from the first (0, 10, 20, 30, 40, 42, 44, 46, 100 ms), the count as the driver gave it (5, -3, 0, 0, 0, 0, 0, 0, 7), the
touch line (on at 120 and 130 ms), the count flag, the 2 ms between the sim's records; and the deck's state as it changed: at the
first read playing, VINYL mode (the settings' default), a track loaded, tempo 1.0; at the read after VINYL went down (the main loop
acts on it after the read that saw it) CDJ mode; at 210 ms the tempo PITCH 3 set, 1.03 (67502/65536); in every state the nudge's level
1 (A, the start's: bits 5-6, since test player 6b). Exit 0 and PASSED, else FAILED with what differs."""
import struct, sys
b = open(sys.argv[1], "rb").read(); fails = []
def need(c, what):
    if not c: fails.append(what)
need(b[:8] == b"MDJJOGR1", "magic")
hs, rs, n, fl, unit, cpt, jd, rpm, per, lost = struct.unpack_from("<IIIIIIiIII", b, 8)
need((hs, rs, fl, unit, cpt, jd, rpm, per, lost) == (64, 12, 0, 0x0d, 3840, 1, 3333, 1000, 0), "header %r" % ((hs, rs, fl, unit, cpt, jd, rpm, per, lost),))
need(len(b) == 64 + 12 * n, "length %d for %d records" % (len(b), n))
recs = [struct.unpack_from("<IBBhi", b, 64 + 12 * i) for i in range(n)] if len(b) == 64 + 12 * n else []
reads = [r for r in recs if r[1] == 0]; states = [r for r in recs if r[1] == 1]
want_reads = [(0, 0, 5), (10000, 1, -3), (20000, 1, 0), (30000, 0, 0), (40000, 0, 0), (42000, 0, 0), (44000, 0, 0), (46000, 0, 0), (100000, 0, 7)]
got = [(r[0], r[2] & 1, r[3]) for r in reads]
need(got == want_reads, "reads %r" % (got,))
need(all((r[2] >> 1 & 1) == (r[3] != 0) for r in reads), "the count flags")
need(all(r[4] == 2000 for r in reads), "the reads' intervals %r" % ([r[4] for r in reads],))
want_states = [(0, 1 | 2 | 4 | 1 << 5, 65536), (42000, 1 | 4 | 1 << 5, 65536), (100000, 1 | 4 | 1 << 5, 67502)]   # (1 << 5: the nudge's level 1)
need([(s[0], s[2], s[4]) for s in states] == want_states, "states %r" % ([(s[0], s[2], s[4]) for s in states],))
need(n == len(want_reads) + len(want_states), "%d records" % n)
print("FAILED: " + "; ".join(fails) if fails else "PASSED: %d reads, %d state records, the header" % (len(reads), len(states)))
sys.exit(1 if fails else 0)
