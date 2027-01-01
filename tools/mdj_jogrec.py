#!/usr/bin/env python3
"""mdj_jogrec.py — read the jog recorder's file (test player 6a; player/src/dj/mdj_jogrec.h; FINDINGS Addendum 78 §2).

On the unit, `: > /tmp/mdj_jogrec` starts a recording and removing the file stops it; the player then writes /tmp/mdj_jogrec.bin
(RAM), which `tools/mdj_net.py get /tmp/mdj_jogrec.bin` fetches. This prints its header and a summary: how long it ran, its reads, how
many carried a jog count and how far apart those came while the platter turned (the driver's sample), the touch line, the deck's
state as it changed (since test player 6b with the nudge's level, 1-3, in bits 5-6: DECISIONS Q170); --csv writes every record as a
line (t_us,kind,flags,jog,value), --state lists the state records.
Control data only (the reads of /dev/keyb and the deck's state), no audio.
  usage: mdj_jogrec.py FILE [--csv OUT.csv] [--state]
Exit 0, or 1 when the file is not one (its magic, sizes or length wrong). Reads the file only; writes only the --csv file it is given."""
import struct, sys

HDR, REC = 64, 12

def read(path):
    """(header dict, list of (t, kind, flags, jog, value)); raises ValueError when the file is not the recorder's"""
    with open(path, "rb") as f: b = f.read()
    if len(b) < HDR or b[:8] != b"MDJJOGR1": raise ValueError("not a jog recording (no MDJJOGR1 header)")
    hsize, rsize, n, flags, unit, cpt, jdir, rpm, period, lost = struct.unpack_from("<IIIIIIiIII", b, 8)
    t0, = struct.unpack_from("<q", b, 48)
    if hsize != HDR or rsize != REC or len(b) != HDR + REC * n: raise ValueError("sizes do not add up (%d records in %d bytes)" % (n, len(b)))
    h = dict(records=n, full=bool(flags & 1), unit=unit, counts_per_turn=cpt, jog_dir=jdir, rpm_x100=rpm, period_us=period, lost=lost, t0_us=t0)
    recs = [struct.unpack_from("<IBBhi", b, HDR + REC * i) for i in range(n)]
    return h, recs

STATE_BITS = ("playing", "VINYL", "loaded", "KEYLOCK", "REV")
def state_text(flags, value):
    on = [STATE_BITS[i] for i in range(5) if flags >> i & 1]
    lv = flags >> 5 & 3                                    # the nudge's level (test player 6b); 0 in test player 6a's files
    return "%s, tempo %+.2f %%%s" % (" ".join(on) if on else "paused, CDJ mode, no track", (value / 65536.0 - 1) * 100 if flags & 4 else 0.0,
                                     ", nudge level %d" % lv if lv else "")

def summary(h, recs):
    reads = [r for r in recs if r[1] == 0]; states = [r for r in recs if r[1] == 1]
    out = ["file: unit type 0x%02x, %d counts a turn (direction %+d), platter %.2f rpm, a read every %d us; %d records (%d reads, %d of the deck's state)%s" %
           (h["unit"], h["counts_per_turn"], h["jog_dir"], h["rpm_x100"] / 100.0, h["period_us"], h["records"], len(reads), len(states),
            ", the block FILLED: %d reads after it not recorded" % h["lost"] if h["full"] else "")]
    if reads:
        dur = (reads[-1][0] - reads[0][0]) / 1e6; cnt = [r for r in reads if r[2] & 2]
        gaps = sorted(r[4] for r in reads[1:]) or [0]
        out.append("reads: %.3f s, %d with a jog count (%.1f %%), counts summed %+d (%.2f turns); read intervals median %d us, longest %d us" %
                   (dur, len(cnt), 100.0 * len(cnt) / len(reads), sum(r[3] for r in reads), sum(r[3] for r in reads) / max(1, h["counts_per_turn"]),
                    gaps[len(gaps) // 2], gaps[-1]))
        iv = [b[0] - a[0] for a, b in zip(cnt, cnt[1:]) if 0 < b[0] - a[0] <= 50000]
        if iv: iv.sort(); out.append("the jog's counts while it turned: one every %d us on average (median %d, %d-%d us, %d intervals)" %
                                     (sum(iv) // len(iv), iv[len(iv) // 2], iv[0], iv[-1], len(iv)))
        tch = sum(1 for r in reads if r[2] & 1); edges = sum(1 for a, b in zip(reads, reads[1:]) if (a[2] ^ b[2]) & 1)
        out.append("touch: on in %d reads (%.1f %%), %d changes" % (tch, 100.0 * tch / len(reads), edges))
    for s in states[:3]: out.append("state at %.3f s: %s" % (s[0] / 1e6, state_text(s[2], s[4])))
    if len(states) > 3: out.append("... %d more state changes (--state lists them)" % (len(states) - 3))
    return out

def main(argv):
    if len(argv) < 2 or argv[1].startswith("-"): print("usage: mdj_jogrec.py FILE [--csv OUT.csv] [--state]"); return 2
    try: h, recs = read(argv[1])
    except (OSError, ValueError) as e: print("mdj_jogrec: %s: %s" % (argv[1], e)); return 1
    for l in summary(h, recs): print(l)
    if "--state" in argv:
        for r in recs:
            if r[1] == 1: print("  %10.6f s  %s" % (r[0] / 1e6, state_text(r[2], r[4])))
    if "--csv" in argv:
        i = argv.index("--csv")
        if i + 1 >= len(argv): print("--csv needs a file"); return 2
        with open(argv[i + 1], "w") as f:
            f.write("t_us,kind,flags,jog,value\n")
            for r in recs: f.write("%d,%d,%d,%d,%d\n" % (r[0], r[1], r[2], r[3], r[4]))
        print("csv: %d records in %s" % (len(recs), argv[i + 1]))
    return 0

if __name__ == "__main__": sys.exit(main(sys.argv))
