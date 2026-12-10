#!/usr/bin/env python3
"""coast_check.py --mysetting DIR | --vinyl LOG | --beats LOG — what the platter's drive leaves out, through the player (test player 6c's
follow-up; FINDINGS Addendum 80 §10; DECISIONS Q177, Q178).
  --mysetting DIR  writes DIR/PIONEER/ with the synthetic My Settings of tests/testdata/mysetting (rekordcrate's reference export), its
            MYSETTING.DAT saying JOG MODE CDJ (body byte 33, 0x80, its CRC16 again)
  --vinyl LOG   tests/testdata/sim_vinyloff.txt's log: VINYL switched off during a backspin's coast, once by the VINYL key (its ladder) and once
            by My Settings saying CDJ (a settings push), each 2.2 s into its trace: before it the deck coasts (coast -1 in the "sim: bs"
            lines in the 100 ms before); from two blocks after it to the trace's end no coast and no start ramp (ramp 0), the deck playing
            and its heard frame moving forward (the independent check's medium: the coast went on, and its end at about 2.48 s ran VINYL's
            start from 0.05x in CDJ mode); the My Settings load said in the log, CDJ
  --beats LOG   tests/testdata/sim_coastbeat.txt's log (MDJ_SIM_TRACE=1): no beat packet sent (the sim's beat thread, "sim: beat N sent (due
            D us)") due while a forward spin's coast drives the track, nor while a resting hand's brake runs (6c: app_pl_next_beat), and beats
            sent before and after each; PLAY during a backspin's coast pauses and starts nothing in phase, the PLAY after it starts in phase
            with player 2 (app_sync_align: one "sync: PLAY in phase" line, after the second PLAY)
Exit 0 and PASSED, else FAILED with what differs."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BLOCK_MS = 256 / 44.1


def segments(log):
    """each JOGFILE's "sim: bs" lines: [(t_ms from its start, heard, touched, coast, tb, ramp, playing)], and the JOGFILE's own time in the
    session (ms, from the sim's clock of its first line: the event time)"""
    segs = []
    for line in open(log, errors="replace"):
        if line.startswith("sim: jogfile "):
            segs.append([])
        elif line.startswith("sim: bs ") and segs:
            f = line.split()
            segs[-1].append((int(f[2]) / 1000.0, int(f[3])) + tuple(int(x) for x in f[4:9]))
    return segs


def mysetting(d):
    src = os.path.join(HERE, "testdata", "mysetting", "PIONEER")
    os.makedirs(os.path.join(d, "PIONEER"), exist_ok=True)
    for n in ("MYSETTING.DAT", "MYSETTING2.DAT", "DEVSETTING.DAT"):
        b = bytearray(open(os.path.join(src, n), "rb").read())
        if n == "MYSETTING.DAT":
            b[104 + 33] = 0x80                                   # JOG MODE: CDJ (0x81: VINYL)
            c = 0
            for x in b[104:144]:
                c ^= x << 8
                for _ in range(8):
                    c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
            b[144], b[145] = c & 0xFF, c >> 8
        open(os.path.join(d, "PIONEER", n), "wb").write(bytes(b))
    return 0


def vinyl(log):
    fails, figs = [], []
    segs = segments(log)
    if len(segs) != 2:
        print("FAILED: %d traces logged (wanted 2)" % len(segs)); return 1
    for k, (seg, how) in enumerate(zip(segs, ("the VINYL key", "My Settings (CDJ)"))):
        before = [r for r in seg if 2100 <= r[0] <= 2190]
        after = [r for r in seg if r[0] >= 2200 + 2 * BLOCK_MS]
        if not before or not all(r[3] == -1 for r in before):
            fails.append("%s: no coast before it (%r)" % (how, sorted(set(r[3] for r in before))))
        bad = [r for r in after if r[3] != 0 or r[5] != 0 or not r[6]]
        if not after or bad:
            fails.append("%s: after it %d of %d blocks coast, ramp or stand (the first at %.0f ms: coast %d, ramp %d, playing %d)"
                         % (how, len(bad), len(after), bad[0][0] if bad else -1, bad[0][3] if bad else 0, bad[0][5] if bad else 0, bad[0][6] if bad else 0))
        if after and after[-1][1] <= after[0][1]:
            fails.append("%s: the heard frame did not move forward after it (%d -> %d)" % (how, after[0][1], after[-1][1]))
        if after:
            figs.append("%s: coast to %.0f ms, then %d blocks in CDJ mode, no coast, no start, the track %.1f s on" % (how, before[-1][0] if before else -1, len(after), (after[-1][1] - after[0][1]) / 48000.0))
    txt = open(log, errors="replace").read()
    if not re.search(r"^my settings: loaded .* CDJ ", txt, re.M):
        fails.append("no 'my settings: loaded ... CDJ' line")
    if fails:
        print("FAILED: " + "; ".join(fails)); return 1
    print("PASSED: " + "; ".join(figs))
    return 0


def beats(log):
    fails = []
    lines = open(log, errors="replace").read().splitlines()
    sent = [int(m.group(1)) / 1000.0 for l in lines for m in [re.match(r"^sim: beat -?\d+ sent \(due (-?\d+) us\)", l)] if m]
    segs = segments(log)
    starts = [m for l in lines for m in [re.match(r"^sim: jogfile (\S+): (\d+) reads", l)] if m]
    t0s = [1000.0, 5000.0, 10000.0]                     # the JOGFILE events' times in sim_coastbeat.txt (ms)
    if len(segs) != 3:
        print("FAILED: %d traces logged (wanted 3)" % len(segs)); return 1
    figs = []
    for k, (col, how) in enumerate(((3, "a forward spin's coast"), (4, "a resting hand's brake"))):
        span = [r[0] for r in segs[k] if r[col] != 0]
        if not span:
            fails.append("%s: none seen" % how); continue
        a, b = t0s[k] + span[0], t0s[k] + span[-1]
        inside = [t for t in sent if a + BLOCK_MS < t < b]
        pre = [t for t in sent if a - 1500 < t < a]
        post = [t for t in sent if b < t < b + 1500]
        if inside:
            fails.append("%s (%.0f-%.0f ms): %d beat(s) sent due inside it, the first due at %.0f ms" % (how, a, b, len(inside), inside[0]))
        if not pre or not post:
            fails.append("%s: no beats around it (%d in the 1.5 s before, %d after)" % (how, len(pre), len(post)))
        figs.append("%s %.0f-%.0f ms: no beat (%d in the 1.5 s before, %d after)" % (how, a, b, len(pre), len(post)))
    ph = [i for i, l in enumerate(lines) if l.startswith("sync: PLAY in phase")]
    ev = {}
    for i, l in enumerate(lines):
        m = re.match(r"^sim: ev (\d+) PLAY ", l)
        if m:
            ev[int(m.group(1))] = i
    if 11000 not in ev or 12000 not in ev:
        fails.append("the PLAY events' trace lines missing (MDJ_SIM_TRACE=1?)")
    else:
        # the PLAY in phase line is printed by the PLAY event itself, before its trace line
        at11 = [i for i in ph if ev.get(10000 if 10000 in ev else -1, -1) < i < ev[11000]]
        at12 = [i for i in ph if ev[11000] < i < ev[12000]]
        coastat = [r for r in segs[2] if 980 <= r[0] <= 1000]
        if not coastat or coastat[-1][3] != -1:
            fails.append("the backspin was not coasting at the first PLAY")
        if len(at12) != 1 or len([i for i in ph if i < ev[11000]]) != 0:
            fails.append("PLAY in phase lines: %d before the PLAY during the coast, %d at the PLAY after it (wanted 0 and 1)" % (len([i for i in ph if i < ev[11000]]), len(at12)))
        figs.append("PLAY during the backspin's coast: paused, nothing in phase; the PLAY after it in phase (%d line)" % len(at12))
    if fails:
        print("FAILED: " + "; ".join(fails)); return 1
    print("PASSED: %d beats sent; " % len(sent) + "; ".join(figs))
    return 0


if __name__ == "__main__":
    a = sys.argv
    if len(a) == 3 and a[1] == "--mysetting":
        sys.exit(mysetting(a[2]))
    if len(a) == 3 and a[1] == "--vinyl":
        sys.exit(vinyl(a[2]))
    if len(a) == 3 and a[1] == "--beats":
        sys.exit(beats(a[2]))
    print(__doc__)
    sys.exit(2)
