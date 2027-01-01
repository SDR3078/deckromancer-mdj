#!/usr/bin/env python3
"""fillorder_check.py --make DIR | --ref DIR | LOG SCRIPT | --stop LOG — a far hot cue and a big backspin 1, 2 and 3 s after it, then reverse play from a whole window,
through the player (test player 6d; the main tree's DECISIONS Q183, Q185; FINDINGS Addendum 81 §1-§2: the window's fill order after a jump,
Gemini's way, and behind first while the playhead moves backwards; src/dj/mdj_pcm.h).

--make DIR  writes DIR/fo.wav, a 100 s, 44.1 kHz, 16-bit mono WAV of a quiet synthetic tone (the session's track: the window's 20 s behind
            and 39 s ahead need room), and DIR/bigspin.csv, a backspin's jog trace, "t_us,counts,touch,playing" a line (tests/backspin_check.py's
            form: the MDJ-900's 3840 counts a turn, summed from the trace's start, a read every 1 ms, the driver's count every 6 ms): the hand
            winds the platter back to 1,600 degrees a second (8x) in 0.2 s and holds it 0.3 s, lets go, and it slows evenly to a stop in 2 s
            (about 11 s of track back); then 2 s still
--ref DIR   (test player 6f2) writes DIR/fo.raw, DIR/fo.wav's sequential decode as the player's window holds it (16-bit stereo, each mono
            sample on both channels): MDJ_SIM_REF's file for the sim's self-check, which compares every block played plainly at 1x with it
LOG SCRIPT  tests/testdata/sim_fillorder.txt's log (MDJ_SIM_TRACE=1, MDJ_SIM_PERIOD=512, --unit 0x0d, the track DIR/fo.wav with the synthetic
            analysis) and the script (its events' times). Three times a far jump back to 5 s, the window round it, then hot cue A (about
            60.1 s, outside the window) and, 1, 2 and 3 s after it, the backspin: each, from its trace's "sim: bs" lines (the frame heard after
            each block) over its 4.5 s, starts after the jump to A (heard at 55 s or later) and goes back at least 9 s of track, and no window
            underrun comes while it runs ("sim: underrun ... at T ms"), nor since test player 6f2 the silent stop's hold at the window's edge
            ("sim: silent stop at T ms": DECISIONS Q215; the silence that replaces the stutter going backwards is silence too). In the sim the decoder runs six steps a block (512 frames: about 13
            times the real time forward and 100 times back, faster than the unit), so test player 6c's player passes the backspins too: its
            2 s near margin behind is back-filled faster than any backspin there (tests/fillorder_test.c [4] has the unit's timing, on its
            model of the CPU). Then REV from about 72 s for 40 s, the window whole (20 s behind): back at least 35 s and no underrun nor silent
            stop (6c's window, full, could not grow behind, and the reverse play ran under its bottom once its 20 s behind were played:
            underruns there)
--stop LOG  (test player 6f2; DECISIONS Q215) tests/testdata/sim_silentstop.txt's log (MDJ_SIM_TRACE=1, MDJ_SIM_PERIOD=512, --unit 0x0d, the
            track DIR/fo.wav with the synthetic analysis): the stick pulled at 3 s with the window round 50 s, REV at 1x from 3.1 s: the silent
            stop comes when the playhead has played back to the window's lowest frame + 1 as it was at the pull (within two blocks of the
            time REV takes to get there), and holds there: every silent stop traced at that frame, going backwards, one a block until REV 0 at 28 s
            and none after it; the deck's frame at 27, 27.5 and 28 s is that frame; no window underrun from the pull to the end (the playhead
            never under the window: no re-centre asked); after REV 0 the deck plays on forwards from the held frame (a second later 0.9-1.1 s
            of track further on); the per-frame record (MDJ_SIM_FPS=30, written beside the log) counts the held renders (at least those
            traced) in frames spanning the hold
Exit 0 and PASSED, else FAILED with what differs."""
import math
import os
import re
import struct
import sys
sys.dont_write_bytecode = True                  # (python3 -I ignores PYTHONDONTWRITEBYTECODE: --stop imports tools/mdj_framerec.py, no cache in the tree)

RATE = 44100


def wav(path, secs=100):
    n = RATE * secs
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + n * 2) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16))
        f.write(b"data" + struct.pack("<I", n * 2))
        step = 1 << 16
        for a in range(0, n, step):
            m = min(step, n - a)
            f.write(struct.pack("<%dh" % m, *[int(1200 * math.sin(2 * math.pi * 220.0 * (a + i) / RATE)) for i in range(m)]))


def ref(d):
    b = open(os.path.join(d, "fo.wav"), "rb").read()
    k = b.index(b"data") + 8
    n = struct.unpack_from("<I", b, k - 4)[0]
    with open(os.path.join(d, "fo.raw"), "wb") as f:
        for a in range(k, k + n, 1 << 17):
            c = b[a:min(a + (1 << 17), k + n)]
            o = bytearray(len(c) * 2)
            o[0::4] = c[0::2]; o[1::4] = c[1::2]; o[2::4] = c[0::2]; o[3::4] = c[1::2]
            f.write(o)
    return 0


def spin_dps(ms):
    if ms < 200:
        return -1600.0 * ms / 200
    if ms < 500:
        return -1600.0
    if ms < 2500:
        return -1600.0 + 1600.0 * (ms - 500) / 2000
    return 0.0


def trace(path, end=4500):
    ang, rows = 0.0, []
    angs = []
    for t in range(0, end + 1):
        angs.append(ang)
        ang += spin_dps(t) / 1000.0
    with open(path, "w") as f:
        for t in range(0, end + 1):
            s = t // 6 * 6
            a = angs[s]
            c = int(math.floor(a * 3840 / 360.0 + 1e-9)) if a >= 0 else -int(math.floor(-a * 3840 / 360.0 + 1e-9))
            f.write("%d,%d,%d,1\n" % (t * 1000, c, 1 if t < 500 else 0))


def check(log, script):
    ev = []
    for line in open(script):
        f = line.split()
        if len(f) >= 2 and f[0].isdigit():
            ev.append((int(f[0]), f[1], f[2] if len(f) > 2 else ""))
    jogs = [t for (t, e, a) in ev if e == "JOGFILE"]
    rev = [t for (t, e, a) in ev if e == "REV"]
    segs, under, pos = [], [], {}
    for line in open(log, errors="replace"):
        if line.startswith("sim: jogfile "):
            segs.append({"reads": int(line.split()[3]), "bs": []})
        elif line.startswith("sim: bs ") and segs:
            f = line.split()
            segs[-1]["bs"].append((int(f[2]) / 1000.0, int(f[3])))
        m = re.match(r"^sim: underrun #\d+ at (\d+) ms", line) or re.match(r"^sim: silent stop at (\d+) ms", line)
        if m:
            under.append(int(m.group(1)))
        m = re.match(r"^sim: ev (\d+) REV \d+ \d+ -> pos (\d+)", line)
        if m:
            pos[int(m.group(1))] = int(m.group(2))
    fails, got = [], []
    if len(segs) != 3 or len(jogs) != 3:
        fails.append("%d backspins logged, %d in the script (wanted 3)" % (len(segs), len(jogs)))
    for k, s in enumerate(segs[:len(jogs)]):
        bs = [b for b in s["bs"] if b[0] < 4500.0]
        if s["reads"] != 4501 or not bs:
            fails.append("backspin %d: %d reads, %d blocks logged" % (k + 1, s["reads"], len(bs)))
            continue
        start, low = bs[0][1] / float(RATE), min(b[1] for b in bs) / float(RATE)
        n = sum(1 for t in under if jogs[k] <= t < jogs[k] + 4500)
        got.append((start, start - low, n))
        if start < 55.0:
            fails.append("backspin %d: it starts at %.2f s of the track (wanted after the jump to A, about 60 s)" % (k + 1, start))
        if start - low < 9.0:
            fails.append("backspin %d: back %.2f s (wanted at least 9)" % (k + 1, start - low))
        if n:
            fails.append("backspin %d: %d window underruns or silent stops while it ran" % (k + 1, n))
    if len(rev) != 2 or rev[0] not in pos or rev[1] not in pos:
        fails.append("the REV events %r, their positions %r" % (rev, pos))
    else:
        back = (pos[rev[0]] - pos[rev[1]]) / float(RATE)
        n = sum(1 for t in under if rev[0] <= t < rev[1])
        if back < 35.0:
            fails.append("REV went back %.2f s (wanted at least 35)" % back)
        if n:
            fails.append("REV: %d window underruns or silent stops" % n)
        got.append((back, n))
    if fails:
        print("FAILED: " + "; ".join(fails))
        return 1
    print("PASSED: three backspins 1, 2 and 3 s after a far hot cue, from %s s of the track back %s s, no window underrun nor silent stop; REV %.2f s back, "
          "no window underrun nor silent stop" % ("/".join("%.2f" % g[0] for g in got[:3]), "/".join("%.2f" % g[1] for g in got[:3]), got[3][0]))
    return 0


def stop(log):
    """the silent stop's session (sim_silentstop.txt)"""
    pos, stops, under, win = {}, [], [], None
    for line in open(log, errors="replace"):
        m = re.match(r"^sim: ev (\d+) (\w+) -?\d+ -?\d+ -> pos (\d+) ", line)
        if m:
            pos[(int(m.group(1)), m.group(2))] = int(m.group(3))
        m = re.match(r"^sim: USB 0 -> removed \(window \[(\d+),(\d+)\), pos (\d+)\)", line)
        if m:
            win = (int(m.group(1)), int(m.group(2)))
        m = re.match(r"^sim: silent stop at (\d+) ms .* pos (\d+) window \[(\d+),(\d+)\) rev (\d)$", line)
        if m:
            stops.append(tuple(int(g) for g in m.groups()))
        m = re.match(r"^sim: underrun #\d+ at (\d+) ms", line)
        if m:
            under.append(int(m.group(1)))
    need = [(3100, "REV"), (27000, "ZOOM"), (27500, "ZOOM"), (28000, "REV"), (29000, "ZOOM")]
    if win is None or [k for k in need if k not in pos]:
        print("FAILED: the session's events or the pull not traced (%s, %s)" % (win, sorted(pos)))
        return 1
    fails, lo, blk = [], win[0] + 1, 512 * 1000.0 / RATE
    edge = 3100 + (pos[(3100, "REV")] - lo) * 1000.0 / RATE           # (REV at 1x: a frame of the track an output frame)
    if not 15 * RATE <= pos[(3100, "REV")] - lo <= 25 * RATE or edge >= 26500:
        fails.append("the window at the pull [%d,%d), the playhead at %d at REV: not 15-25 s behind" % (win[0], win[1], pos[(3100, "REV")]))
    t0 = stops[0][0] if stops else None
    if t0 is None or not edge <= t0 <= edge + 2 * blk:                 # (the event acted on at the end of a block, the stop traced at the end of its own)
        fails.append("the first silent stop at %s ms (the window's lowest frame reached at %.0f ms)" % (t0, edge))
    bad = [x for x in stops if x[1] != lo or x[2] != win[0] or x[4] != 1 or x[0] > 28000 + blk]
    if bad:
        fails.append("silent stops elsewhere than at the window's lowest frame + 1 (%d) going backwards before REV 0: %s" % (lo, bad[:3]))
    if t0 is not None and len(stops) < (28000 - t0) / blk - 1:
        fails.append("%d silent stops traced from %d ms to 28 s (one a block wanted)" % (len(stops), t0))
    if pos[(27000, "ZOOM")] != lo or pos[(27500, "ZOOM")] != lo or pos[(28000, "REV")] != lo:
        fails.append("the deck's frame at 27, 27.5 and 28 s: %d, %d, %d (the held frame %d)" % (pos[(27000, "ZOOM")], pos[(27500, "ZOOM")], pos[(28000, "REV")], lo))
    try:                                                                # the per-frame record (MDJ_SIM_FPS): its frames count the held renders
        import importlib.util, os.path
        spec = importlib.util.spec_from_file_location("mdj_framerec", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "mdj_framerec.py"))
        fr = importlib.util.module_from_spec(spec); spec.loader.exec_module(fr)
        h, frames, seconds = fr.read(os.path.join(os.path.dirname(os.path.abspath(log)), "mdj_framerec.bin"))
        held = sum(r["stops"] for r in frames); hf = [r["t"] for r in frames if r["stops"]]
        if not frames or held < len(stops) or not hf or (hf[-1] - hf[0]) / 1e6 < (28000 - (t0 or 28000)) / 1000.0 - 0.2:
            fails.append("the record: %d renders held by the silent stop in %d frames (%d traced)" % (held, len(hf), len(stops)))
    except (OSError, ValueError, ImportError) as e:
        fails.append("the record: %s" % e)
    on = pos[(29000, "ZOOM")] - lo
    if not 0.9 * RATE <= on <= 1.1 * RATE:
        fails.append("forwards from the held frame: %.3f s on a second later" % (on / float(RATE)))
    if [u for u in under if u >= 3000]:
        fails.append("window underruns from the pull on: %s" % [u for u in under if u >= 3000][:5])
    if fails:
        print("FAILED: " + "; ".join(fails))
        return 1
    print("PASSED: the stick pulled with the window [%.2f, %.2f) s; REV: the silent stop at the window's lowest frame + 1 at %d ms (reached at %.0f ms), "
          "held silent (%d blocks traced) with no window underrun; forwards again: on from the held frame, %.2f s a second later" %
          (win[0] / float(RATE), win[1] / float(RATE), t0, edge, len(stops), on / float(RATE)))
    return 0


def main(argv):
    if len(argv) == 3 and argv[1] == "--stop":
        return stop(argv[2])
    if len(argv) == 3 and argv[1] == "--ref":
        return ref(argv[2])
    if len(argv) == 3 and argv[1] == "--make":
        os.makedirs(argv[2], exist_ok=True)
        wav(os.path.join(argv[2], "fo.wav"))
        trace(os.path.join(argv[2], "bigspin.csv"))
        return 0
    if len(argv) == 3 and not argv[1].startswith("-"):
        return check(argv[1], argv[2])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
