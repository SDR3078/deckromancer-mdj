#!/usr/bin/env python3
"""nudge_check.py LOG JOGREC — tests/testdata/sim_nudge.txt through the player (test player 6b; DECISIONS Q154, Q155, Q170, and since
test player 6c Q174, level A only; src/dj/mdj_nudge.h; FINDINGS Addendum 79 §1, §3 and §6, Addendum 80 §2):
  - one level: test player 6b's level switch is gone (Q174): its sim events NUDGELEVEL and NUDGEGONE are unknown to the player (3 and 1
    "sim: unknown event" lines), no "NUDGE" toast at all, every push at level A (6b's player switched to B and C at them, and its shifts
    then differ from level A's model below);
  - the pushes, for CONSISTENCY with the C code: each one's shift (the frame heard against the deck's tempo, the player's own line) against
    this checker's model, which is the same algorithm as src/dj/mdj_nudge.h written again in Python — the rim's speed over the last 20 ms of
    counts (each count spread over the time since the read with the count before it, a movement's first over at least 6 ms; the window
    ending at the last count, or 8 ms before now once none came for 8 ms), the movement check on fixed 60 ms blocks of the nudge's clock
    (the player's line gives the clock at the push's start: 0, then each push's start the last one's plus its reads, as only the PUSHes
    read here) needing 42 of the CDJ's 3240 counts a turn, the speed as the CDJ's P (55556 / degrees a second, rounded) and its whole
    percent (277780 / P + 5) // 10, 0.12 % for each above 50 %, at most 42 %, integrated over 1 ms steps; within 8 % and 0.4 ms (the
    render's 256-frame periods), with keylock within 12 % and 1.5 ms (the stretcher's frame heard). It shows that the player feeds and
    applies the estimator as the estimator's own rule says, read by read through the real decode, the reader's step and the render; it does
    not show that the rule is the CDJ's (nudge_test [1] checks the rule against the measured figures);
  - FIDELITY, against figures measured on the CDJ's own firmware in the emulator (the main tree's FINDINGS Addendum 68, REPORT.md §2), not
    against the code: a 1 s push at 180 degrees a second moves the track within 2 ms of the CDJ's 46.2 ms (its three repeats 46.1-46.9;
    its engage, 17-89 ms after the first count, moves a 1 s push by up to 1.7 ms either way), and a push at 90 degrees a second not at all
    (the CDJ: 0.0 ms at +-90); besides: the three 400 ms pushes at 180 the same, a turn back moving it back as far;
  - the jog recorder's file: its state records carry the level, always 1 (A), never 0.
Exit 0 and PASSED, else FAILED with what differs."""
import re, struct, sys

RULE = (50, 12, 42)                                           # the zero (% of 33 1/3 rpm), the step (1/100 %), the check (CDJ counts a block)
CPT, RATE, BLOCK = 3840, 44100, 60
CDJ_180_1S_MS = 46.2                                          # REPORT.md §2: the emulated CDJ, +180 degrees a second for 1 s, keylock off


def cdj_x100(w):
    """the CDJ's bend for w degrees a second: its P, rounded; its whole percent; the step over its zero; at most 42 %; 1/100 %"""
    zero, step, _ = RULE
    a = abs(w)
    if a == 0:
        return 0
    p = max(1, int(55556.0 / a + 0.5))
    pct = (277780 // p + 5) // 10
    if pct <= zero:
        return 0
    b = min(4200, step * (pct - zero))
    return b if w > 0 else -b


def model_shift_ms(dps, ms, clock0_ms):
    """the shift of a PUSH dps ms (its count the driver's sample every 6 ms from the push's start, read every 1 ms, 150 ms of reads after),
    the nudge's clock at clock0_ms when it starts"""
    gate = -(-RULE[2] * CPT // 3240)                          # the check in this jog's counts, rounded up (49.8 -> 50)
    v = abs(dps); sign = 1 if dps >= 0 else -1
    done = 0; hist = []; prev_read = clock0_ms; shift = 0.0
    blk = clock0_ms // BLOCK; net = 0; last = 0
    for t in range(1, ms + 150 + 1):                          # ms of reads; the bend held for the millisecond after each
        now = clock0_ms + t
        s = min(t // 6 * 6, ms)
        c = sign * (v * CPT * s * 1000 // 360000000)          # (the counts made to the last sample, as the sim's integers)
        d = c - done; done = c
        if now // BLOCK != blk:                               # a block ended: its change is the last whole one's (none if more ended)
            last = abs(net) if now // BLOCK == blk + 1 else 0
            blk = now // BLOCK; net = 0
        if d:
            net += d
            if hist and prev_read - hist[-1][0] < 8:
                frm = hist[-1][0]
            else:
                frm = now - max(6, now - prev_read)
            hist.append((now, frm, d))
        prev_read = now
        bend = 0.0
        if hist and last >= gate:
            end = max(hist[-1][0], now - 8); beg = end - 20; cnt = 0.0
            for (tt, ff, dd) in hist:
                a, b = max(ff, beg), min(tt, end)
                if b > a:
                    cnt += dd * (b - a) / (tt - ff)
            w = cnt / 0.020 * 360.0 / CPT                     # degrees a second
            bend = cdj_x100(w) / 100.0
        shift += bend / 100.0                                 # ms of track per ms
    return shift


def main(log_path, rec_path):
    fails = []
    log = open(log_path, encoding="utf-8", errors="replace").read().splitlines()
    toasts = [l for l in log if re.match(r"^toast: NUDGE", l) or re.match(r"^nudge: ", l)]
    if toasts:
        fails.append("a level switch's toast or line %r (the switch is gone: DECISIONS Q174)" % toasts[:3])
    unknown = [m.group(1) for l in log for m in [re.match(r"^sim: unknown event (NUDGELEVEL|NUDGEGONE)$", l)] if m]
    if unknown != ["NUDGELEVEL", "NUDGEGONE", "NUDGELEVEL", "NUDGELEVEL"]:
        fails.append("the player's answer to 6b's switch events %r (wanted unknown: NUDGELEVEL, NUDGEGONE, NUDGELEVEL, NUDGELEVEL)" % unknown)
    pushes = []
    for l in log:
        m = re.match(r"^sim: push ([+-]\d+) deg/s for (\d+) ms \((-?\d+) counts(, KEYLOCK)?, nudge clock (\d+) us\): the track moved ([+-]\d+) frames against", l)
        if m:
            pushes.append((int(m.group(1)), int(m.group(2)), bool(m.group(4)), int(m.group(6)) * 1000.0 / RATE, int(m.group(5))))
    want = [(180, 400, False), (180, 400, False), (180, 400, False), (90, 400, False), (90, 400, False), (180, 400, True), (-180, 400, False), (180, 1000, False)]
    if [(p[0], p[1], p[2]) for p in pushes] != want:
        fails.append("the pushes %r (wanted %r)" % ([(p[0], p[1], p[2]) for p in pushes], want))
    else:
        exp_clk = 0                                           # only the PUSHes read the jog here: each starts where the last one's reads ended
        for dps, ms, kl, got, clk in pushes:
            if clk != exp_clk:
                fails.append("PUSH %+d %d: the nudge's clock at its start %d us, not the %d us its reads before it make" % (dps, ms, clk, exp_clk))
            exp_clk = clk + (ms + 150) * 1000
            if clk % 1000:
                fails.append("PUSH %+d %d: the nudge's clock %d us is not on the millisecond the reads keep" % (dps, ms, clk))
                continue
            exp = model_shift_ms(dps, ms, clk // 1000)
            tol = max(0.12 * abs(exp), 1.5) if kl else max(0.08 * abs(exp), 0.4)
            if abs(got - exp) > tol:
                fails.append("PUSH %+d %d%s: %.2f ms, level A's model %.2f" % (dps, ms, " with keylock" if kl else "", got, exp))
        a, a2, a3, a90, a90b, akl, aback, a1s = (p[3] for p in pushes)
        if a90 != 0.0 or a90b != 0.0: fails.append("a push at 90 degrees a second, under the dead zone, moved the track %.2f and %.2f ms (the CDJ: 0.0)" % (a90, a90b))
        if abs(a1s - CDJ_180_1S_MS) > 2.0: fails.append("a 1 s push at 180 degrees a second moved the track %.2f ms, the CDJ's %.1f (within 2)" % (a1s, CDJ_180_1S_MS))
        if max(a, a2, a3) - min(a, a2, a3) > 0.1 * a + 0.4: fails.append("the three pushes at 180 for 400 ms, the same level throughout: %.2f %.2f %.2f ms" % (a, a2, a3))
        if abs(aback + a) > 0.05 * a + 0.1: fails.append("the turn back moved it %.2f ms against %.2f forward" % (aback, a))
    b = open(rec_path, "rb").read()
    if b[:8] != b"MDJJOGR1" or len(b) < 64:
        fails.append("the jog recorder's file")
    else:
        n, = struct.unpack_from("<I", b, 16)
        recs = [struct.unpack_from("<IBBhi", b, 64 + 12 * i) for i in range(n)] if len(b) == 64 + 12 * n else []
        levels = [r[2] >> 5 & 3 for r in recs if r[1] == 1]
        if not levels or set(levels) != {1}:
            fails.append("the levels in the recorder's state records %r (wanted 1, A, in every one)" % sorted(set(levels)))
    if fails:
        print("FAILED: " + "; ".join(fails)); return 1
    print("PASSED: level A only (6b's switch events unknown, no toast), %d pushes against level A's model of the C code (%s), the 1 s push at 180 against the CDJ's measured %.1f ms (%.1f), the recorder's level A in every state"
          % (len(pushes), ", ".join("%+.1f/%+.1f ms" % (p[3], model_shift_ms(p[0], p[1], p[4] // 1000)) for p in pushes), CDJ_180_1S_MS, pushes[-1][3]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
