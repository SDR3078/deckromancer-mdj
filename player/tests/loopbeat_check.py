#!/usr/bin/env python3
"""loopbeat_check.py — our beat packets inside loops (Addendum 55 review finding 5), from the sim's trace of
tests/testdata/sim_loopbeats.txt (MDJ_SIM_TRACE=1: a "sim: beat N (b/4) due T us, ..., frame F" line for every beat posted to the
beat thread, F the beat's source frame, and a "sim: beat N sent (due T us)" line when its time came without it being cancelled or
replaced: the beats checked are the ones sent — second review, finding 2).
Before the fix, every wrap of a 2-beat loop over beats 6-7 sent "beat 8 (4/4)" (the grid beat past the loop's end, never reached),
a 1-beat loop sent the next bar's beat, and a half-beat loop sent nothing. A loop shorter than a beat sends its beat at the wraps a
whole beat apart (every other wrap of a half-beat loop): a follower that took every wrap for a beat would be pulled half a beat to and
fro. (The second review found the quarter-beat loop sending its beat every third wrap, 3/4 of a beat apart, the eighth- and
sixteenth-beat ones 3/4 to 15/16 apart, and the next wrap of a 31 ms loop replacing a beat about to go out: the session has those
loops too, and a 1/32-beat one held 10 s: with the old rules 27 of its 29 beats went out, 3/4 to 13/16 of a beat apart.) Checks,
with the loop's bounds from the trace:
  * playing straight: the beat number goes up by one, the beat in the bar 1-2-3-4, one beat (60 s / 122) apart, within 2 ms (the grid
    stores its beats in whole milliseconds);
  * every beat sent while a loop is on lies inside the loop (its frame in [in, out), 2 ms of slack before the in-point);
  * a 2-beat loop: the loop's two beats in turn, each with its own place in the bar, a beat apart;
  * a 1-beat loop pressed before its beat (an auto loop snapped to the next beat, which the playhead plays into since test player 4,
    FINDINGS Addendum 75 §12; it was pulled onto it before): its one beat — the first as the playhead reaches it — a beat apart; a
    half-, quarter-, eighth- and sixteenth-beat loop starting on a beat and a thirty-second-beat one (held 10 s): its beat, a beat apart;
  * after each LOOP_EXIT straight again; no beat packet more than 1.5 beats after the one before while playing, and none sent twice
    within half a beat (a 2-beat loop held 30 s: the beat just sent went out again 0.17 ms later before the threshold's floor).
usage: loopbeat_check.py TRACE.txt   (exit 0 = passed)"""
import re, sys

BEAT = re.compile(r"^sim: beat (\d+) \((\d)/4\) due (\d+) us.*, frame (\d+)$")
SENT = re.compile(r"^sim: beat (\d+) sent \(due (\d+) us\)$")
EV = re.compile(r"^sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos (\d+) playing (\d) loop (\d) \[(\d+),(\d+)\)")


def main():
    if len(sys.argv) != 2:
        print(__doc__); return 2
    lines = open(sys.argv[1], encoding="utf-8", errors="replace").read().splitlines()
    beats = []; evs = []; sent = set()
    for l in lines:
        m = BEAT.match(l)
        if m:
            beats.append((int(m.group(1)), int(m.group(2)), int(m.group(3)) / 1000.0, int(m.group(4))))
        m = SENT.match(l)
        if m:
            sent.add((int(m.group(1)), int(m.group(2)) / 1000.0))
        m = EV.match(l)
        if m:
            evs.append((int(m.group(1)), m.group(2), int(m.group(3)), int(m.group(8)), int(m.group(9))))
    fails = []
    beats = [b for b in beats if (b[0], b[2]) in sent]                # what went out (a beat re-posted when its time moved went out once)
    BL = 60000.0 / 122.0                                                # ms a beat
    if not beats:
        print("LOOP BEAT CHECK FAILED: no beat lines with their frames in the trace"); return 1
    loops = [(t, a, ls, le) for t, e, a, ls, le in evs if e == "LOOP"]; exits = [t for t, e, a, ls, le in evs if e == "LOOP_EXIT"]
    if len(loops) != 8 or len(exits) != 8:
        print(f"LOOP BEAT CHECK FAILED: the session's events are not there ({loops}, {exits})"); return 1
    def span(lo, hi):
        return [b for b in beats if lo <= b[2] < hi]
    # straight: up to the first loop, between loops (after the first beat past an exit), and at the end
    end = max([t for t, e, a, ls, le in evs if e == "END"] or [1e9])
    straight = [span(300, loops[0][0])] + [span(exits[k] + BL, loops[k + 1][0]) for k in range(len(loops) - 1)] + [span(exits[-1] + BL, end)]
    for k, s in enumerate(straight):
        bad = [(a, b) for a, b in zip(s, s[1:]) if b[0] != a[0] + 1 or (b[1] - a[1]) % 4 != 1 or abs(b[2] - a[2] - BL) > 2.0]
        if len(s) < 2 or bad:
            fails.append(f"playing straight (stretch {k + 1}): {len(s)} beats, out of step: {bad[:3]}")
    # the loops: from the first wrap (a beat number repeats) to the exit
    tol = 44100 // 500
    for (t0, size, ls, le), t1, want_n, want_gap in zip(loops, exits, (2, 1, 1, 1, 1, 1, 1, 2), (BL,) * 8):
        s = span(t0, t1); nums = sorted(set(b[0] for b in s))
        outside = [(b[0], b[3]) for b in s if not ls - tol <= b[3] < le]
        if outside:
            fails.append(f"LOOP {size} over frames [{ls},{le}): beats sent from outside it (beat, frame) {outside[:4]}")
        if len(nums) > want_n + (1 if size == 2 else 0):
            fails.append(f"LOOP {size}: beat numbers {nums} (expected the loop's {want_n})")
        tail = s[2:] if size == 2 else s[1:]
        gaps = [round(b[2] - a[2], 2) for a, b in zip(s, s[1:])]
        if len(tail) < 3 or any(abs(g - want_gap) > 2.0 for g in gaps):
            fails.append(f"LOOP {size}: {len(s)} beats, gaps {gaps[:8]} ms (expected {want_gap:.1f})")
        inloop = sorted(set((b[0], b[1]) for b in tail))
        if len(inloop) != want_n or any((n - inloop[0][0]) % 4 != (bb - inloop[0][1]) % 4 for n, bb in inloop):
            fails.append(f"LOOP {size}: (beat, beat in the bar) sent inside it {inloop} (expected the loop's {want_n}, each with its own place in the bar)")
    twice = [(a[0], round(a[2]), round(b[2] - a[2], 2)) for a, b in zip(beats, beats[1:]) if a[0] == b[0] and b[2] - a[2] < BL / 2]
    if twice:
        fails.append(f"a beat sent twice within half a beat (beat, at ms, apart ms): {twice[:4]}")
    allgaps = [b[2] - a[2] for a, b in zip(beats, beats[1:])]
    if not beats or max(allgaps) > 1.5 * BL:
        fails.append(f"a gap of {max(allgaps) if allgaps else 0:.0f} ms between two beat packets while playing")
    if fails:
        print("LOOP BEAT CHECK FAILED:")
        for f in fails:
            print("  " + f)
        return 1
    l2 = sorted(set((b[0], b[1]) for b in span(loops[0][0], exits[0])))
    print(f"loop beat check: {len(beats)} beat packets; straight: one beat apart, counting; the 2-beat loop sent its beats {l2} in turn a beat apart, "
          f"the 1-beat loop its beat a beat apart (the first as the playhead played into it), the half-, quarter-, eighth-, sixteenth- and thirty-second-beat "
          f"loops their beat a whole beat apart (every 2nd, 4th, 8th, 16th, 32nd wrap), a 2-beat loop for 30 s none twice; after each exit straight again")
    return 0


if __name__ == "__main__":
    sys.exit(main())
