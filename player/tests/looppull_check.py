#!/usr/bin/env python3
"""looppull_check.py — a loop pulling the playhead onto its in-point inside a render, and the beat there sent (Addendum 55's second review,
finding 1; test player 4, FINDINGS Addendum 75 §17), from the sim's trace of tests/testdata/sim_looppull.txt with MDJ_SIM_TRACE=1 and
MDJ_SIM_BLOCKS=1, on the stick layout.
The render pulls a playhead that stands before an active loop's in-point, going forward and by less than the loop's length, onto the
in-point (mdj_deck_render's loop rule); app_oc_period then records that period from the in-point ("pulled at the period's start: all of
it from the in-point on"), and the walk that places our beat packets (app_pl_next_beat) finds the in-point's beat as the period is heard.
Addendum 55's second review found the device recording the period from where the playhead had been: the in-point's beat never went out.
The loop-beat session (sim_loopbeats.txt, its 1-beat loop pressed before its beat and pulled onto it) was that fix's regression test; since
test player 4 AUTO LOOP waits for the playhead instead (Addendum 75 §12) and that session pulls no more, so this one reaches the pull
another way: BEAT JUMP -1, QUANTIZE off, from inside a loop on track A's first beat (0.43 beat into the track) puts the playhead before
the loop, which cannot follow (its in-point would fall before the track's start), and the next render pulls the playhead onto the
in-point; in a 4-beat loop, then in a 1-beat loop.
Checks, for each of the session's two BEAT JUMPs:
  * the session reaches the pull: the jump leaves the deck playing, its loop active and the playhead before the in-point by less than the
    loop's length (further away, the render would leave the loop), and at the TRACE after it the playhead stands exactly as many frames
    past the in-point as the sim rendered since the jump (its blocks): pulled at the start of the first period after the jump. A change
    that stops the session reaching the pull fails here, not silently (the loop-beat session's re-timing lost it unnoticed);
  * the output clock records that period from the in-point: the first block the sim logs after the jump starts there (the record the
    device and the sim both make, app_oc_record; the second review found the device's starting where the playhead had been);
  * the loop's first beat goes out: the first beat sent after the jump is the in-point's (its frame within 2 ms of the in-point, its
    number and place in the bar those of the in-point's beat sent before the jump), due when that period is heard — its first output
    frame plus the buffer ("sim: blocks: heard Q frames"), plus sync_trim_us — from 1.05 ms before to 1.55 ms after (stall_check.py's
    bounds: the sim's clock counts whole milliseconds);
  * the loop's beats from then to its LOOP_EXIT: 3 or more, each sent from inside the loop (2 ms of slack before the in-point), one beat
    apart (within 2 ms), the loop's beats in turn (the 4-beat loop's 1-2-3-4, the 1-beat loop's one beat).
With the period recorded from where the playhead had been (the record's fix reverted: measured, FINDINGS Addendum 75 §17) the second and
third checks fail at both jumps: the in-point's beat is not sent, and a phantom beat 0 from frame 0 goes out as the jump is heard instead
(the walk finds the grid extrapolated before the track's start there).
usage: looppull_check.py TRACE.txt   (exit 0 = passed)"""
import re, sys

RATE = 44100
EARLY_US, LATE_US = 1050, 1550                                   # stall_check.py's bounds (a due time on the sim's whole-millisecond clock)
TOL = RATE // 500                                                 # 2 ms: a beat this close before the loop's start counts as at it (app_pl_after)
JUMPS = 2                                                         # the session's BEAT JUMPs, each a pull
BLOCKS = re.compile(r"^sim: blocks: heard (\d+) frames after they are written, sync_trim_us (-?\d+)$")
BLOCK = re.compile(r"^sim: block (\d+) from (\d+) n (\d+) sf (-?\d+) loop (\d) (\d+) (\d+)$")
BEAT = re.compile(r"^sim: beat (-?\d+) \((\d)/4\) due (-?\d+) us, next \d+ ms, bpm (\d+)\.(\d+), .*, frame (\d+)$")
SENT = re.compile(r"^sim: beat (-?\d+) sent \(due (-?\d+) us\)$")
EV = re.compile(r"^sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos (\d+) playing (\d) loop (\d) \[(\d+),(\d+)\)")


def main():
    if len(sys.argv) != 2:
        print(__doc__); return 2
    lines = open(sys.argv[1], encoding="utf-8", errors="replace").read().splitlines()
    q = trim = None; blocks = []; posted = []; sent = set(); evs = []
    for i, l in enumerate(lines):
        m = BLOCKS.match(l)
        if m:
            q, trim = int(m.group(1)), int(m.group(2)); continue
        m = BLOCK.match(l)
        if m:
            blocks.append((i,) + tuple(int(x) for x in m.groups())); continue               # (line, R, H, n, sf, loop, ls, le)
        m = BEAT.match(l)
        if m:                                                                               # (number, place in the bar, due us, ms a beat, frame)
            posted.append((int(m.group(1)), int(m.group(2)), int(m.group(3)), 60000.0 / (int(m.group(4)) + int(m.group(5)) / 100.0), int(m.group(6))))
            continue
        m = SENT.match(l)
        if m:
            sent.add((int(m.group(1)), int(m.group(2)))); continue
        m = EV.match(l)
        if m:                                                                               # (line, ms, event, arg, pos, playing, loop, in, out)
            evs.append((i, int(m.group(1)), m.group(2), int(m.group(3)), int(m.group(5)), int(m.group(6)), int(m.group(7)), int(m.group(8)), int(m.group(9))))
    if q is None or not blocks:
        print("LOOP PULL CHECK FAILED: no block lines in the trace (run the sim with MDJ_SIM_TRACE=1 and MDJ_SIM_BLOCKS=1)"); return 1
    out = {}                                                                                # what went out, once per (number, due): a beat posted
    for b in posted:                                                                        # again at the same due time went out once
        if (b[0], b[2]) in sent:
            out[(b[0], b[2])] = b
    beats = sorted(out.values(), key=lambda b: b[2])
    jumps = [k for k, e in enumerate(evs) if e[2] == "JUMP"]
    if len(jumps) != JUMPS:
        print(f"LOOP PULL CHECK FAILED: the session's {JUMPS} BEAT JUMPs are not there ({len(jumps)} in the trace)"); return 1
    fails = []; done = []
    for k in jumps:
        li, t, _, arg, pos, playing, loop, ls, le = evs[k]
        tag = f"the BEAT JUMP {arg:+d} at {t} ms"
        if not (playing and loop and le > ls and pos < ls and pos + (le - ls) >= ls):
            fails.append(f"{tag} leaves pos {pos}, playing {playing}, loop {loop} [{ls},{le}): not before the active loop's in-point by less "
                         f"than its length, so the render does not pull it onto the in-point (the session no longer reaches the pull)"); continue
        nxt = evs[k + 1] if k + 1 < len(evs) else None
        first = [b for b in blocks if b[0] > li]
        if not nxt or nxt[2] != "TRACE" or not first:
            fails.append(f"{tag}: no TRACE event, or no block, after it in the trace"); continue
        r0, h0, sf0 = first[0][1], first[0][2], first[0][4]
        upto = [b for b in blocks if li < b[0] < nxt[0]]
        r1 = upto[-1][1] + upto[-1][3] if upto else r0
        want = ls + (((r1 - r0) * sf0) >> 16)
        if nxt[4] != want or not nxt[6]:
            fails.append(f"{tag}: at the TRACE {nxt[1]} ms the playhead is at {nxt[4]} (loop {nxt[6]}), not {want}, the in-point {ls} plus the "
                         f"{r1 - r0} frames rendered since: not pulled onto the in-point at the start of the period after the jump (the session no "
                         f"longer reaches the pull)"); continue
        if h0 != ls:
            fails.append(f"{tag}: the period after it (output frame {r0}) recorded from source frame {h0}, not the loop's in-point {ls}: the "
                         f"output clock has the playhead where it was before the pull (Addendum 55's second review, finding 1)")
        heard = (r0 + q) * 1000000 / RATE + trim
        after = [b for b in beats if b[2] > t * 1000]
        if not after:
            fails.append(f"{tag}: no beat sent after it"); continue
        b = after[0]
        same = [p for p in beats if abs(p[4] - ls) <= TOL and p[2] < t * 1000]                  # the in-point's beat as it went out before the jump
        if abs(b[4] - ls) > TOL or (same and (same[-1][0], same[-1][1]) != (b[0], b[1])) or not -EARLY_US <= b[2] - heard <= LATE_US:
            fails.append(f"{tag}: the first beat sent after it is beat {b[0]} ({b[1]}/4) from frame {b[4]}, due {b[2]} us — the loop's first beat "
                         f"is the in-point's (frame {ls}{', beat %d (%d/4)' % same[-1][:2] if same else ''}), due as the period from it is heard, "
                         f"{heard:.0f} us (sent {(b[2] - heard) / 1000:+.2f} ms off; Addendum 55's second review, finding 1)")
            continue
        ex = [e for e in evs[k + 1:] if e[2] == "LOOP_EXIT"]
        if not ex:
            fails.append(f"{tag}: no LOOP_EXIT after it"); continue
        span = [p for p in after if p[2] < ex[0][1] * 1000]
        bl = b[3]; nb = max(1, round((le - ls) / (bl * RATE / 1000)))
        outside = [(p[0], p[4]) for p in span if not ls - TOL <= p[4] < le]
        gaps = [round((y[2] - x[2]) / 1000, 2) for x, y in zip(span, span[1:])]
        order = [p[0] for p in span]
        if len(span) < 3 or outside or any(abs(g - bl) > 2.0 for g in gaps) or any((n - order[0]) % nb != j % nb for j, n in enumerate(order)):
            fails.append(f"{tag}: the loop's beats after the pull up to its exit: {len(span)} sent (3 or more), from outside the loop {outside[:4]}, "
                         f"gaps {gaps[:8]} ms (one beat, {bl:.1f}), numbers {order[:8]} (the loop's {nb} in turn)")
            continue
        done.append((nb, ls - pos, (b[2] - heard) / 1000, len(span)))
    if fails:
        print("LOOP PULL CHECK FAILED:")
        for f in fails:
            print("  " + f)
        return 1
    print(f"loop pull check: {len(done)} pulls onto a loop's in-point after a BEAT JUMP the loop could not follow ("
          + "; ".join(f"a {nb}-beat loop, {d} frames on: the period recorded from the in-point, its beat sent {o:+.2f} ms from when it is heard, "
                      f"then {n - 1} more a beat apart inside the loop" for nb, d, o, n in done)
          + f"); {len(beats)} beat packets in the session")
    return 0


if __name__ == "__main__":
    sys.exit(main())
