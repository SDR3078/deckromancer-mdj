#!/usr/bin/env python3
"""jumpplan_check.py LOG SHOTS_DIR | --part2 LOG [--glass] | --make DIR — the jump plan through the player (test player 6f; DECISIONS Q199's first item, Q200's first item, Q203;
FINDINGS Addendum 85): tests/testdata/sim_jumpplan.txt's log (MDJ_SIM_TRACE=1, MDJ_SIM_PERIOD=512, MDJ_SIM_FPS=30, --unit 0x0d, the track
tests/fillorder_check.py --make's 100 s WAV with the synthetic analysis) and its shots folder, where the per-frame record was written.
  - the urgency rule's switch (src/mdj_decprio.h, app_urgency_poll): each URGENCY event's state after it in order — B/Q, B/R, B/R (C K
    ignored), N/K, A/K, U/W (rule U since test player 6f2, DECISIONS Q217), U/- (the file gone: the default, rule A until 6f2, U since),
    B/X — a toast of PRIORITY and the letter only for each change that names a letter (Q, R, K, K, W, X: six), none for the file gone or
    the ignored line, and a log line naming the rule for each change (seven)
  - the far hot cue at 9 s: one pre-roll copied into the window, from 4 s and 8 frames before the hot cue's frame (its frame the "pos" the
    trace gives after the HOT event at 200 ms) to 1 s after it (DECISIONS Q218; 2 s as test player 6f2 was first built, DECISIONS Q217,
    0.544 s before it) and at most five forward steps of 1152 frames more (the sim traces the window at the end of the block, and runs at
    most six decoder steps a block, the copy one of them: short of the 2 s the copy alone reached before), within 50 ms of the event; no
    window underrun from then on (the backspin 1 s after it included), nor since 6f2 a silent stop (DECISIONS Q215)
  - the VINYL lights (app_jog, mdj_pcm_backspin_ready): steady on at the start (the window from the track's start); blinking after the far
    jumps (an "off" within 0.6 s after the SEEK to 60 s and after the hot cue at 9 s), each change while blinking a multiple of 250 ms after
    the one before (within the 40 ms the jog display is updated at), on and steady again before the backspin
  - the per-frame record (src/mdj_framerec.h; tools/mdj_framerec.py reads it): written once, 400 frames or more, about 30 a second, none
    over 50 ms (the sim draws on its own clock), one far jump about 8 s into the recording with its pre-roll copied, the frames before the
    URGENCY event at 13 s under the default (rule U since test player 6f2) and those after it under rule B, the decoder's steps and the renders counted in the frames; since
    test player 6f's check (its low 5) the checkpoints in every deck frame (the detail waveform, the overview, the drawing's end, in that
    order) and the stick's reads timed (some time in at least one frame in ten with steps, never more than the steps' own time)
--part2 (tests/testdata/sim_jumpplan2.txt; the check's lows 4 and 5): on the LED ring (--unit 0x0d) the lights blink after the far jump
    in VINYL mode, go off with CDJ mode and stay off through a far jump there (no light on until VINYL again), and come on with VINYL; with
    --glass (--unit 0x05, the HT1621 glass) the VINYL icon follows the mode only: lit from the start, never off while in VINYL mode, off in
    CDJ mode, lit again with VINYL; on either, the two recorders one at a time: the per-frame record's flag waits while the jog recorder
    records (said once), its recording starting at the look that writes the jog recorder's file, and the reverse (those checks read the
    lines before the event at 3900 ms, where the script ended until DECISIONS Q211); and since Q211 (FINDINGS Addendum 85 §12) no recording
    above 48 kHz, on the TRACK events' WAVs (--make's): the jog recorder under way stops at the look after a 96 kHz track loads, its file
    written whole (read back by tools/mdj_jogrec.py: its records and bytes the stop line's), a per-frame record's flag that appears then waits,
    each pause said once (a 192 kHz load while paused says nothing), a flag that goes while paused writes nothing, the per-frame record
    starts at the look after a 44.1 kHz track loads (a 48 kHz one until DECISIONS Q220) and stops at the look after a 96 kHz one, its file
    written whole (tools/mdj_framerec.py), and the jog recorder starts at the look after none is loaded (a file not there: the track
    unloaded); since test player 6f2 (6f's second check, its low 2: the pause above 48 kHz, not from 96 kHz) the jog recorder under way
    stops at the look after an 88.2 kHz track loads, its file written whole, the pause said once (the checks before it read the lines before
    that load); since DECISIONS Q220 (FINDINGS Addendum 86 §13; no recording above 44.1 kHz, the pause lines naming Q211 and Q220) the jog
    recorder starts again at the look after a 44.1 kHz track loads, stops at the look after a 48 kHz one, its file written whole, the pause
    said once, and the per-frame record's flag that appears with the 48 kHz track waits, the pause said once (the 88.2 kHz part's checks
    read the lines before the 44.1 kHz load at 5000 ms); and since test player 6f2
    (DECISIONS Q216) the LOADING screen drawn and shown before each TRACK event's load (its line before the load's own, for each of the six,
    the missing file's too), its last one written beside the shots (loading.ppm: the word in the middle of a dark screen, nothing else)
--make DIR (the second part's tracks, beside fillorder_check.py --make's): DIR/q44.wav (since DECISIONS Q220), q48.wav, q88.wav (since
    test player 6f2), q96.wav and q192.wav, 2 s of a quiet 220 Hz tone, 16-bit mono at 44.1, 48, 88.2, 96 and 192 kHz
Exit 0 and PASSED, else FAILED with what differs."""
import math, os, re, struct, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import mdj_framerec, mdj_jogrec

def make(d):
    """the second part's tracks (DECISIONS Q211): 2 s of a quiet 220 Hz tone, 16-bit mono, at 44.1 (since DECISIONS Q220), 48, 88.2 (since test player 6f2), 96 and 192 kHz"""
    os.makedirs(d, exist_ok=True)
    for rate in (44100, 48000, 88200, 96000, 192000):
        n = 2 * rate
        with open(os.path.join(d, "q%d.wav" % (rate // 1000)), "wb") as f:
            f.write(b"RIFF" + struct.pack("<I", 36 + n * 2) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16))
            f.write(b"data" + struct.pack("<I", n * 2) + struct.pack("<%dh" % n, *[int(1200 * math.sin(2 * math.pi * 220.0 * i / rate)) for i in range(n)]))
    return 0

def events(log):
    """(index of the log line, time, event) of each MDJ_SIM_TRACE event line"""
    return [(i, int(m.group(1)), m.group(2)) for i, m in ((i, re.match(r"sim: ev (\d+) (\w+)", l)) for i, l in enumerate(log)) if m]

def part2(argv):
    glass = "--glass" in argv; args = [a for a in argv[2:] if a != "--glass"]
    if len(args) != 1: print("usage: jumpplan_check.py --part2 LOG [--glass]"); return 2
    log = open(args[0], errors="replace").read().splitlines(); bad = []
    ev = events(log)
    vl = [(m.group(1), int(m.group(2))) for m in (re.match(r"sim: vinyl lights (on|off) at (\d+) ms", l) for l in log) if m]
    def lit_at(t):
        s = None
        for v, tv in vl:
            if tv <= t: s = v
        return s
    if not vl or vl[0][0] != "on" or vl[0][1] > 100: bad.append("the lights at the start: %s" % vl[:1])
    if glass:
        if [v for v in vl if v[0] == "off" and v[1] < 1500]: bad.append("the glass's icon off in VINYL mode before CDJ was pressed: %s" % [v for v in vl if v[1] < 1500])
    elif not [v for v in vl if v[0] == "off" and 100 <= v[1] <= 700]: bad.append("the ring's lights not blinking after the far jump in VINYL mode")
    if lit_at(1650) != "off" or [v for v in vl if v[0] == "on" and 1500 < v[1] < 2300]: bad.append("the lights in CDJ mode (VINYL pressed at 1500 ms, a far jump at 1700): %s" % [v for v in vl if 1500 <= v[1] < 2300])
    if lit_at(2400) != "on": bad.append("the lights not on after VINYL again at 2300 ms: %s" % [v for v in vl if v[1] >= 2300][:3])
    if glass and [v for v in vl if v[0] == "off" and 2300 <= v[1] < 3900]: bad.append("the glass's icon off in VINYL mode after 2300 ms")   # (from 3900 ms the tracks change: Q211's part)
    def at(t):
        k = [i for i, tv, e in ev if tv == t]; return k[0] if k else None
    def first(pat, after):
        for i in range(after, len(log)):
            if log[i].startswith(pat): return i
        return None
    i3000, i3100, i3300, i3400, i3600, i3700, i3800, i3900 = (at(t) for t in (3000, 3100, 3300, 3400, 3600, 3700, 3800, 3900))
    if None in (i3000, i3100, i3300, i3400, i3600, i3700, i3800, i3900): bad.append("the recorders' events not all traced")
    else:
        old = lambda p: [i for i, l in enumerate(log[:i3900]) if l.startswith(p)]   # the lines before Q211's part, where the script ended until Q211
        fw = old("framerec: waits:"); jw = old("jogrec: waits:")
        fs = old("framerec: recording"); js = old("jogrec: recording")
        jg = old("jogrec: the flag is gone"); fg = old("framerec: the flag is gone")
        if not (len(fw) == 1 and i3100 < fw[0] < i3300 + 1 and len(jw) == 1 and i3400 < jw[0] < i3600 + 3): bad.append("the waits said once each: framerec %s, jogrec %s" % (fw, jw))
        if not (len(fs) == 1 and len(jg) == 2 and i3300 < jg[0] < fs[0] < i3400): bad.append("the per-frame record not started at the look that wrote the jog recorder's file")
        if not (len(js) == 2 and i3000 < js[0] < i3100 and len(fg) == 1 and i3600 < fg[0] and i3700 < js[1] < i3800 and fg[0] < js[1] < jg[1]): bad.append("the jog recorder not started at the look after the per-frame record's file was written")
        # DECISIONS Q211 (FINDINGS Addendum 85 §12): no recording above 48 kHz, since Q220 above 44.1 kHz. TRACK at 4000 q96, 4200 q192, 4400 q44
        # (q48 until Q220), 4500 q96, 4800 none.wav (not there: none loaded, no trace line: its "load: cannot open" line instead), 4900 q88, and
        # since Q220 5000 q44, 5100 q48
        T = dict((t, at(t)) for t in (3950, 4000, 4100, 4200, 4300, 4400, 4500, 4600, 4700, 4900, 5000, 5050, 5100, 5200))
        inone = first("load: cannot open", T[4700]) if T[4700] is not None else None
        iend = next((i for i, l in enumerate(log) if re.match(r"sim: \d+ frames \(", l)), None)
        i88 = next((i for i, l in enumerate(log) if re.match(r"loaded .*/q88\.wav: ", l)), None)   # (test player 6f2: the 88.2 kHz load, the end of the part before it)
        if None in T.values() or inone is None or iend is None or i88 is None or not log[inone].endswith("/none.wav"): bad.append("Q211's events not all traced")
        else:
            new = lambda p: [i for i, l in enumerate(log) if i3900 < i < i88 and l.startswith(p)]   # (6f2: up to the 88.2 kHz load)
            ld = [(m.group(1), int(m.group(2))) for m in (re.match(r"loaded .*/(q\d+\.wav): WAV (\d+) Hz ", l) for l in log) if m]
            if ld != [("q96.wav", 96000), ("q192.wav", 192000), ("q44.wav", 44100), ("q96.wav", 96000), ("q88.wav", 88200), ("q44.wav", 44100), ("q48.wav", 48000)]:
                bad.append("Q211's and Q220's tracks loaded: %s" % ld)
            jp = new("jogrec: paused:"); fp = new("framerec: paused:"); jt = new("jogrec: stopped:"); ft = new("framerec: stopped:")
            pz = "%s: paused: a 96000 Hz track, no recording above 44.1 kHz (DECISIONS Q211, Q220)"
            if not (len(jp) == 2 and T[4000] < jp[0] < T[4100] and T[4700] < jp[1] < inone and all(log[i] == pz % "jogrec" for i in jp)):
                bad.append("the jog recorder's pauses not said once each, at the 96 kHz load and at its flag with that track: %s" % [log[i] for i in jp])
            if not (len(fp) == 2 and T[4100] < fp[0] < T[4200] and T[4500] < fp[1] < T[4600] and all(log[i] == pz % "framerec" for i in fp)):
                bad.append("the per-frame record's pauses not said once each, at its flag with the 96 kHz track and at the 96 kHz load: %s" % [log[i] for i in fp])
            if not (len(jt) == 1 and len(jp) == 2 and jp[0] < jt[0] < T[4100] and len(ft) == 1 and len(fp) == 2 and fp[1] < ft[0] < T[4600]):
                bad.append("a recording under way not stopped at the look after a 96 kHz track loaded: jogrec %s, framerec %s" % (jt, ft))
            if new("jogrec: the flag is gone") or new("framerec: the flag is gone") or new("jogrec: waits:") or new("framerec: waits:"):
                bad.append("a file written for a flag gone while paused, or a wait for the other recorder, in Q211's part")
            js2 = new("jogrec: recording"); fs2 = new("framerec: recording")
            if not (len(js2) == 2 and i3900 < js2[0] < T[3950] and inone < js2[1] < i88): bad.append("the jog recorder not started at 3900 ms and at the look after none was loaded: %s" % js2)
            later = lambda p: [i for i, l in enumerate(log) if i88 < i < T[5000] and l.startswith(p)]   # (test player 6f2: 88.2 kHz, the 6f check's low 2; up to Q220's part)
            jp8 = later("jogrec: paused:"); jt8 = later("jogrec: stopped:")
            if not (len(jp8) == 1 and T[4900] < jp8[0] and log[jp8[0]] == "jogrec: paused: a 88200 Hz track, no recording above 44.1 kHz (DECISIONS Q211, Q220)" and len(jt8) == 1 and T[4900] < jt8[0]
                    and not later("jogrec: recording") and not later("framerec: recording")):
                bad.append("the jog recorder not stopped and paused at the look after an 88.2 kHz track loaded: %s" % [log[i] for i in jp8 + jt8])
            else:
                m = re.match(r"jogrec: stopped: (\d+) records \((\d+) reads, (\d+) of the deck's state\) written to (.+), (\d+) bytes$", log[jt8[0]])
                try:
                    h, recs = mdj_jogrec.read(m.group(4))
                    if not (h["records"] == int(m.group(1)) >= 1 and os.path.getsize(m.group(4)) == int(m.group(5))): bad.append("the jog recorder's file at its 88.2 kHz stop: %s" % log[jt8[0]])
                except (AttributeError, OSError, ValueError) as e: bad.append("the jog recorder's file at its 88.2 kHz stop: %s (%s)" % (e, log[jt8[0]]))
            if not (len(fs2) == 1 and T[4400] < fs2[0] < T[4500]): bad.append("the per-frame record not started at the look after the 44.1 kHz track loaded: %s" % fs2)
            # DECISIONS Q220 (FINDINGS Addendum 86 §13): 48 kHz pauses too, 44.1 kHz does not. 5000 q44: the jog recorder (its flag there since 4700)
            # starts; 5050 a read; 5100 q48: it stops, its file written whole, the pause said once; 5200 the per-frame record's flag: paused, said once
            q220 = lambda p: [i for i, l in enumerate(log) if T[5000] < i < iend and l.startswith(p)]
            js3 = q220("jogrec: recording"); jt3 = q220("jogrec: stopped:"); jp3 = q220("jogrec: paused:"); fp3 = q220("framerec: paused:")
            p48 = "%s: paused: a 48000 Hz track, no recording above 44.1 kHz (DECISIONS Q211, Q220)"
            if not (len(js3) == 1 and T[5000] < js3[0] < T[5050]): bad.append("DECISIONS Q220: the jog recorder not started again at the look after a 44.1 kHz track loaded: %s" % [log[i] for i in js3])
            if not (len(jp3) == 1 and len(jt3) == 1 and T[5100] < jp3[0] < jt3[0] < T[5200] and log[jp3[0]] == p48 % "jogrec"):
                bad.append("DECISIONS Q220: the jog recorder under way not stopped at the look after a 48 kHz track loaded, its pause said once: %s" % [log[i] for i in jp3 + jt3])
            else:
                m = re.match(r"jogrec: stopped: (\d+) records \((\d+) reads, (\d+) of the deck's state\) written to (.+), (\d+) bytes$", log[jt3[0]])
                try:
                    h, recs = mdj_jogrec.read(m.group(4))
                    if not (h["records"] == int(m.group(1)) >= 2 and sum(1 for r in recs if r[1] == 0) == int(m.group(2)) >= 1 and os.path.getsize(m.group(4)) == int(m.group(5))):
                        bad.append("DECISIONS Q220: the jog recorder's file at its 48 kHz stop: %s, %d records" % (log[jt3[0]], h["records"]))
                except (AttributeError, OSError, ValueError) as e: bad.append("DECISIONS Q220: the jog recorder's file at its 48 kHz stop: %s (%s)" % (e, log[jt3[0]]))
            if not (len(fp3) == 1 and T[5200] < fp3[0] and log[fp3[0]] == p48 % "framerec" and not q220("framerec: recording") and not q220("framerec: stopped:")):
                bad.append("DECISIONS Q220: the per-frame record's flag with the 48 kHz track not paused, said once: %s" % [log[i] for i in fp3])
            if q220("jogrec: the flag is gone") or q220("framerec: the flag is gone") or q220("jogrec: waits:") or q220("framerec: waits:"):
                bad.append("DECISIONS Q220: a file written for a flag gone, or a wait for the other recorder, in Q220's part")
            if len(jt) == 1:   # the files the stops wrote (nothing written over them since): whole, as their readers read them
                m = re.match(r"jogrec: stopped: (\d+) records \((\d+) reads, (\d+) of the deck's state\) written to (.+), (\d+) bytes$", log[jt[0]])
                try:
                    h, recs = mdj_jogrec.read(m.group(4))
                    if not (h["records"] == int(m.group(1)) >= 2 and sum(1 for r in recs if r[1] == 0) == int(m.group(2)) >= 1 and os.path.getsize(m.group(4)) == int(m.group(5))):
                        bad.append("the jog recorder's file at its stop: %s, %d records" % (log[jt[0]], h["records"]))
                except (AttributeError, OSError, ValueError) as e: bad.append("the jog recorder's file at its stop: %s (%s)" % (e, log[jt[0]]))
            if len(ft) == 1:
                m = re.match(r"framerec: stopped: (\d+) records \((\d+) overwritten\), (.+): (\d+) bytes$", log[ft[0]])
                try:
                    h, frames, seconds = mdj_framerec.read(m.group(3))
                    if not (h["records"] == int(m.group(1)) == len(frames) + len(seconds) >= 1 and os.path.getsize(m.group(3)) == int(m.group(4))):
                        bad.append("the per-frame record's file at its stop: %s, %d records" % (log[ft[0]], h["records"]))
                except (AttributeError, OSError, ValueError) as e: bad.append("the per-frame record's file at its stop: %s (%s)" % (e, log[ft[0]]))
    loads = [(i, m.group(1) or m.group(2)) for i, m in ((i, re.match(r"loaded (.+): WAV \d+ Hz |load: cannot open (.+)$", l)) for i, l in enumerate(log)) if m]
    shown = [(i, l[len("sim: LOADING on the screen before the load of "):]) for i, l in enumerate(log) if l.startswith("sim: LOADING on the screen before the load of ")]
    if len(loads) != 9 or len(shown) != 8 or [k for k, (i, f) in enumerate(loads[1:]) if not (shown[k][1] == f and loads[k][0] < shown[k][0] < i)]:   # (the first: the --track at the start; since Q220 eight TRACK loads)
        bad.append("the LOADING screen not shown before each TRACK load (DECISIONS Q216): %d loads, %d screens" % (len(loads), len(shown)))
    ppm = os.path.join(os.path.dirname(os.path.abspath(args[0])), "loading.ppm")   # (the log beside the shots, as verify.sh writes them)
    if ppm:
        try:
            b = open(ppm, "rb").read(); hd = b"P6\n480 272\n255\n"; px = b[len(hd):]
            pts = [(k % 480, k // 480) for k in range(len(px) // 3) if px[3 * k:3 * k + 3] != b"\x00\x04\x08"]
            cols = set(px[3 * k:3 * k + 3] for k in range(0, len(px) // 3, 7))
            if not (b.startswith(hd) and len(px) == 480 * 272 * 3 and len(pts) >= 200 and all(px[3 * (y * 480 + x):3 * (y * 480 + x) + 3] == b"\xf8\xc8\x38" for x, y in pts)
                    and 128 <= min(y for x, y in pts) and max(y for x, y in pts) < 144 and abs(min(x for x, y in pts) + max(x for x, y in pts) - 479) <= 8 and len(cols) <= 2):
                bad.append("loading.ppm is not the LOADING screen (%d pixels drawn)" % len(pts))
        except (OSError, ValueError) as e: bad.append("loading.ppm: %s" % e)
    print("FAILED: " + "; ".join(bad) if bad else "PASSED: the %s in CDJ mode and through a far jump there off, %s; the two recorders one at a time, each wait said once; no recording above 48 kHz (DECISIONS Q211), above 44.1 kHz since Q220: a recording under way stopped at the look after a 96 kHz track loaded, its file read back whole, each pause said once, recording again at the first look with 44.1 kHz or none loaded, stopped again at the look after an 88.2 kHz one and, since Q220, after a 48 kHz one, its file read back whole, a flag with the 48 kHz track paused; the LOADING screen before each load (DECISIONS Q216)" %
          ("glass's VINYL icon" if glass else "LED ring's VINYL lights", "the icon following the mode only, never blinking" if glass else "blinking after a far jump in VINYL mode"))
    return 1 if bad else 0

def main(argv):
    if len(argv) > 1 and argv[1] == "--part2": return part2(argv)
    if len(argv) == 3 and argv[1] == "--make": return make(argv[2])
    if len(argv) != 3: print("usage: jumpplan_check.py LOG SHOTS_DIR | --part2 LOG [--glass] | --make DIR"); return 2
    log = open(argv[1], errors="replace").read().splitlines(); bad = []
    st = [m.groups() for m in (re.match(r"sim: urgency rule (\w), letter (.)$", l) for l in log) if m]
    want = [("B", "Q"), ("B", "R"), ("B", "R"), ("N", "K"), ("A", "K"), ("U", "W"), ("U", "-"), ("B", "X")]
    if st != want: bad.append("the rule after each URGENCY event: %s, not %s" % (st, want))
    toasts = [l[7:] for l in log if l.startswith("toast: PRIORITY")]
    if toasts != ["PRIORITY Q", "PRIORITY R", "PRIORITY K", "PRIORITY K", "PRIORITY W", "PRIORITY X"]: bad.append("the toasts: %s" % toasts)
    ul = [l for l in log if l.startswith("urgency: ")]
    rules = [re.search(r": (rule [UABN]):", l).group(1) if re.search(r": (rule [UABN]):", l) else "?" for l in ul]
    if rules != ["rule B", "rule B", "rule N", "rule A", "rule U", "rule U", "rule B"] or "the file gone: the default" not in ul[5]:
        bad.append("the urgency lines: %s" % rules)
    pos = None
    for l in log:
        m = re.match(r"sim: ev 200 HOT 0 \d+ -> pos (\d+) ", l)
        if m: pos = int(m.group(1)); break
    cp = [tuple(map(int, m.groups())) for m in (re.match(r"sim: a pre-roll copied into the window at (\d+) ms: \[(\d+),(\d+)\)$", l) for l in log) if m]
    if pos is None: bad.append("no trace of the hot cue's frame after the HOT event at 200 ms")
    elif len(cp) != 1: bad.append("%d pre-roll copies (one wanted)" % len(cp))
    else:
        t, lo, hi = cp[0]
        if not (9000 <= t <= 9050 and lo == pos - 8 - 176400 and 0 <= hi - (pos - 8 + 44100) <= 5 * 1152):   # (1 s from the point: DECISIONS Q218)
            bad.append("the copy at %d ms: [%d,%d), the hot cue at %d" % (t, lo, hi, pos))
    und = [int(m.group(1)) for m in (re.match(r"sim: underrun #\d+ at (\d+) ms", l) or re.match(r"sim: silent stop at (\d+) ms", l) for l in log) if m]
    if [u for u in und if u >= 9000]: bad.append("window underruns or silent stops from the far hot cue on: %s" % [u for u in und if u >= 9000])
    vl = [(m.group(1), int(m.group(2))) for m in (re.match(r"sim: vinyl lights (on|off) at (\d+) ms", l) for l in log) if m]
    if not vl or vl[0][0] != "on" or vl[0][1] > 100: bad.append("the lights at the start: %s" % vl[:1])
    for t0 in (100, 9000):
        if not [v for v in vl if v[0] == "off" and t0 <= v[1] <= t0 + 600]: bad.append("no blinking within 0.6 s after the jump at %d ms" % t0)
    before = [v for v in vl if 9000 <= v[1] < 10000]
    if not before or before[-1][0] != "on": bad.append("the lights not steady on before the backspin: %s" % before)
    blink = [v for v in vl if 9000 <= v[1] < 9600]
    for (a, ta), (b, tb) in zip(blink, blink[1:]):
        d = tb - ta; k = round(d / 250.0)
        if k < 1 or abs(d - 250 * k) > 40: bad.append("a blink change %d ms after the one before" % d)
    fr = os.path.join(argv[2], "mdj_framerec.bin")
    writes = [l for l in log if l.startswith("framerec: the flag is gone:")]
    try: h, frames, seconds = mdj_framerec.read(fr)
    except (OSError, ValueError) as e: bad.append("the record: %s" % e); frames = []
    if len(writes) != 1: bad.append("%d record files written" % len(writes))
    if frames:
        dur = (frames[-1]["t"] - frames[0]["t"]) / 1e6
        fj = mdj_framerec.far_jumps(frames)
        if len(frames) < 400 or not 28 <= (len(frames) - 1) / dur <= 32: bad.append("%d frames over %.2f s" % (len(frames), dur))
        if max(r["since"] for r in frames[1:]) > 50000: bad.append("a frame over 50 ms in the sim")
        if len(fj) != 1 or not fj[0][1] or not 7.9e6 <= frames[fj[0][0]]["t"] <= 8.2e6: bad.append("the far jumps found: %s" % [(frames[i]["t"], c) for i, c in fj])
        ra = set(chr(r["rule"]) for r in frames if r["t"] < 11.95e6); rb = set(chr(r["rule"]) for r in frames if r["t"] > 12.1e6)
        if ra != {"U"} or rb != {"B"}: bad.append("the rules in the record: %s before 13 s, %s after" % (ra, rb))
        if sum(1 for r in frames if r["steps"] > 0) < len(frames) // 2 or min(r["renders"] for r in frames[1:]) < 1: bad.append("the decoder's steps or the renders not counted")
        deck = [r for r in frames if r["flags"] & 64]
        if not deck or [r for r in deck if r["detail"] == mdj_framerec.NONE or r["overview"] == mdj_framerec.NONE or not r["detail"] <= r["overview"] <= r["drawn"]]:
            bad.append("the checkpoints not in every deck frame, in order (%d deck frames)" % len(deck))
        st = [r for r in frames if r["steps"] > 0]
        if sum(1 for r in st if r["io_us"] > 0) * 10 < len(st) or [r for r in frames if r["io_us"] > r["dec_us"]]: bad.append("the stick's reads not timed (%d of %d frames with steps)" % (sum(1 for r in st if r["io_us"] > 0), len(st)))
    print("FAILED: " + "; ".join(bad) if bad else "PASSED: the urgency switch (%d changes, 6 toasts of the letter only), one pre-roll copy at the far hot cue and no underrun after it, the VINYL lights blinking after the far jumps and steady when ready, the per-frame record (%d frames, its far jump found, the rule, the checkpoints and the stick's read time in each)" % (len(ul), len(frames)))
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main(sys.argv))
