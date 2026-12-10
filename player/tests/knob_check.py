#!/usr/bin/env python3
"""knob_check.py LOG | --unit LOG_0x0d LOG_0x15 | --wav48 OUT — the START and STOP TIME knobs through the player (test player 6c; DECISIONS W46,
Q180, and Q181 since its follow-up: two knobs, like the CDJ; src/mdj_knob.h; FINDINGS Addendum 80 §5, §10), from tests/testdata/sim_knob.txt's
log (--unit 0x0d) or sim_knobunit.txt's two (--unit 0x0d and 0x15). The knobs' times are the CDJ's (the main tree's FINDINGS Addendum 70: 60 ms
at its byte 64, 330 at 128, 1,411 at 192), written here.
  LOG       the raw line: the three bytes and each knob's time on the CDJ's scale, when they change, at most once a second — exactly
            "127 0 0: start 330 ms, stop 0 ms", "64 0 0: start 60 ms, stop 0 ms", "64 191 7: start 60 ms, stop 1411 ms" (the default range
            0-254 since test player 6d, the ends the unit reads: 127 and 191 the CDJ's 128 and 192; with 6c's 0-255, 329 and 1367 ms; none for
            a change and its undoing within the second, nor when the records go on with the same bytes); the calibration's lines: "start byte 1,
            128-0; stop byte 1, 0-254" and "start byte 0, 0-254; stop byte 1, 0-254 (default)" (none for "start 3 0 255" nor for 6c's
            one-knob "1 0 255"); and the deck's ramps in each of the four PAUSE/PLAY traces (the "sim: bs" lines: the brake from the PAUSE
            until the deck stands, the start from the PLAY 1.7 s later until the tempo), within two 256-frame blocks and a millisecond of:
            0/60 ms (STOP at 0: instant, START at 64), 1,411/60 (STOP at 192; VINYL SPEED ADJUST on TOUCH routing nothing on an MDJ-900),
            1,411/0 (START reading knob[1] turned round: instant), 1,411/60 (the file gone: the defaults). The same log from a 48 kHz track
            passes alike: the ramps count output frames (6c's 6b-era count in the source's frames made them 8.8 % long)
  --unit    the same PAUSE/PLAY trace on an MDJ-900 (0x0d): the STOP knob's 330 ms brake and the START knob's 1,411 ms start, though VINYL
            SPEED ADJUST says TOUCH; on an MDJ-500 (0x15), no knobs: the settings' 500/250. Then a hand resting 1 s on the playing deck:
            on the MDJ-900 the let-go starts at the START knob's 1,411 ms, on the MDJ-500 it plays at once (VINYL SPEED ADJUST on TOUCH,
            the settings' as before)
  --wav48   writes a 20 s, 48 kHz, 16-bit stereo WAV of a quiet synthetic tone to OUT (the 48 kHz run's track)
Exit 0 and PASSED, else FAILED with what differs."""
import re
import sys

TOL = 2 * 256 / 44.1 + 1.0                # (the press falls in a 256-frame block, and so does the ramp's end)


def segments(log):
    """the PAUSE/PLAY traces' "sim: bs" lines, one list per JOGFILE: [(t_ms, ramp_dir, playing)]"""
    segs = []
    for line in open(log, errors="replace"):
        if line.startswith("sim: jogfile "):
            segs.append([])
        elif line.startswith("sim: bs ") and segs:
            f = line.split()
            segs[-1].append((int(f[2]) / 1000.0, int(f[7]), int(f[8])))
    return segs


def start_after(seg, t0):
    """how long the start ramp runs after t0 (ms): from the first block with ramp > 0 at or after t0 to the first with ramp 0 after it; 0 if none
    begins within 30 ms"""
    on = next((t for (t, r, p) in seg if t0 <= t <= t0 + 30 and r > 0), None)
    if on is None:
        return 0.0
    off = next((t for (t, r, p) in seg if t > on and r == 0), None)
    return None if off is None else off - t0


def ramps(seg):
    """the brake's length (the PAUSE at 300 ms to the deck standing) and the start's (the PLAY at 2000 ms to the tempo), ms"""
    stood = next((t for (t, r, p) in seg if t >= 300 and not p), None)
    started = next((t for (t, r, p) in seg if t >= 2000 and p and r == 0), None)
    if stood is None or started is None:
        return None
    return stood - 300, started - 2000


def main(argv):
    fails = []
    if argv[1] == "--wav48":
        import math
        import struct
        n = 48000 * 20
        pcm = bytearray()
        for i in range(n):
            v = int(3000 * math.sin(2 * math.pi * 440.0 * i / 48000.0))
            pcm += struct.pack("<hh", v, v)
        with open(argv[2], "wb") as f:
            f.write(b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, 48000, 48000 * 4, 4, 16)
                    + b"data" + struct.pack("<I", len(pcm)) + bytes(pcm))
        return 0
    if argv[1] == "--unit":
        want = [(330, 1411), (500, 250)]
        got = []
        for k, log in enumerate(argv[2:4]):
            s = segments(log)
            r = ramps(s[0]) if s else None
            st = start_after(s[1], 1300) if len(s) > 1 else None
            got.append((r, st))
            if r is None or abs(r[0] - want[k][0]) > TOL or abs(r[1] - want[k][1]) > TOL:
                fails.append("%s: the brake and the start %r ms (wanted %r)" % (("0x0d", "0x15")[k], r, want[k]))
            ws = (1411, 0)[k]
            if st is None or abs(st - ws) > TOL:
                fails.append("%s: the start after the resting hand's let-go %r ms (wanted %d)" % (("0x0d", "0x15")[k], st, ws))
        if fails:
            print("FAILED: " + "; ".join(fails)); return 1
        print("PASSED: on an MDJ-900 the knobs' %.0f/%.0f ms and, after a resting hand, a start of %.0f ms (VINYL SPEED ADJUST routing nothing); "
              "on an MDJ-500 the settings' %.0f/%.0f and, VINYL SPEED ADJUST on TOUCH, the let-go at once (%.0f)"
              % (got[0][0] + (got[0][1],) + got[1][0] + (got[1][1],)))
        return 0
    log = argv[1]
    lines = open(log, errors="replace").read().splitlines()
    raw = [m.group(1) for l in lines for m in [re.match(r"^knob: (\d+ \d+ \d+: .*)$", l)] if m]
    if raw != ["127 0 0: start 330 ms, stop 0 ms", "64 0 0: start 60 ms, stop 0 ms", "64 191 7: start 60 ms, stop 1411 ms"]:
        fails.append("the raw lines %r (wanted 127 0 0: start 330 ms, stop 0 ms; 64 0 0: start 60 ms, stop 0 ms; 64 191 7: start 60 ms, stop 1411 ms)" % raw)
    cal = [m.group(1) for l in lines for m in [re.match(r"^knob: (start byte .*)$", l)] if m]
    want_cal = ["start byte 1, 128-0; stop byte 1, 0-254", "start byte 0, 0-254; stop byte 1, 0-254 (default)"]
    if cal != want_cal:
        fails.append("the calibration's lines %r (wanted %s)" % (cal, "; ".join(want_cal)))
    want = [(0, 60), (1411, 60), (1411, 0), (1411, 60)]
    segs = segments(log)
    got = [ramps(s) for s in segs]
    if len(got) != 4:
        fails.append("%d traces logged (wanted 4)" % len(got))
    else:
        for k, (g, w) in enumerate(zip(got, want)):
            if g is None or abs(g[0] - w[0]) > TOL or abs(g[1] - w[1]) > TOL:
                fails.append("trace %d: the brake and the start %r ms (wanted %r)" % (k + 1, g, w))
    if fails:
        print("FAILED: " + "; ".join(fails)); return 1
    print("PASSED: the raw lines %s; the calibration's %s; the ramps %s ms"
          % (", ".join(raw), ", ".join(cal), ", ".join("%.0f/%.0f" % g for g in got)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
