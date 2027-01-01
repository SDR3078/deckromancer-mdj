#!/usr/bin/env python3
"""beat0_check.py --make DAT OUT_DAT | LOG — the phantom first beat (test player 6g; Sander's decision of 2026-12-01, DECISIONS Q200's
third item; FINDINGS Addendum 75 §17, Addendum 90 §6; src/dj/app_sync.h's app_no_beat0).

--make DAT OUT_DAT  writes OUT_DAT: the synthetic track's analysis (tests/testdata/synth_caseD.DAT) with every beat of its grid (PQTZ)
                    200 ms later: its first beat at frame 8820, the one before it extrapolated before the track's start (a rekordbox grid
                    starts at the first beat it detects, often some way in)
LOG                 tests/testdata/sim_beat0.txt's log (MDJ_SIM_TRACE=1, the synthetic track with that analysis): no beat numbered 0 or below
                    is sent (before the grid's first beat mdj_grid_prev_beat answers 0 once the beat extrapolated there would lie before the
                    track's start, and the beat walk took frame 0 for a beat at a jump: "beat 0 (4/4)" from frame 0, 0.43 beat before beat 1
                    on track A, Addendum 75 §17); the first beat sent after the PLAY from frame 1 and after the BEAT JUMP back to the start is
                    beat 1 at frame 8820; in the 1-beat loop from frame 1, at least four beats sent, each beat 1 at frame 8820 (the loop's
                    first beat: the phantom one before); since 6g's fix round (its independent check's L5: the other walk, app_pl_after,
                    had no test) a JITTER of 6.5 ms on the last pass before the loop's first beat: the clock's estimate past the pending
                    beat, the walk finds the one after it, the loop's first again (frame 8820 at the next wrap), and app_pl_after must
                    find the same, not frame 0, for the pending beat to be judged: it is dropped as superseded (counted), never sent late
Exit 0 and PASSED, else FAILED with what differs."""
import re
import struct
import sys


def make(src, out):
    b = bytearray(open(src, 'rb').read())
    i = struct.unpack('>I', b[4:8])[0]; n = 0
    while i + 12 <= len(b):
        tl = struct.unpack('>I', b[i + 8:i + 12])[0]
        if tl < 12 or i + tl > len(b):
            break
        if b[i:i + 4] == b'PQTZ':
            n = struct.unpack('>I', b[i + 0x14:i + 0x18])[0]
            for k in range(n):
                e = i + 0x18 + 8 * k
                b[e + 4:e + 8] = struct.pack('>I', struct.unpack('>I', b[e + 4:e + 8])[0] + 200)
        i += tl
    open(out, 'wb').write(b)
    print('PASSED: %d beats 200 ms later' % n if n else 'FAILED: no PQTZ')
    return 0 if n else 1


def main(argv):
    if len(argv) >= 3 and argv[0] == '--make':
        return make(argv[1], argv[2])
    if len(argv) != 1:
        print(__doc__); return 2
    decided = []                                                   # (beat, frame) as decided, in order
    sent = []                                                      # beat numbers sent, in order, each with the last event before it
    sent_due = []                                                  # (6g's fix round) their due times (us)
    sup = []                                                       # beats superseded unsent: (beat, us the clock jumped past it, the last event)
    ev = None
    for ln in open(argv[0], errors='replace'):
        m = re.match(r'sim: ev (\d+) (\S+)', ln)
        if m:
            ev = (int(m.group(1)), m.group(2)); continue
        m = re.match(r'sim: beat (-?\d+) \(\d/4\) due \d+ us, .* frame (\d+)', ln)
        if m:
            decided.append((int(m.group(1)), int(m.group(2)), ev)); continue
        m = re.match(r'sim: beat (-?\d+) sent \(due (\d+) us\)', ln)
        if m:
            sent.append((int(m.group(1)), ev)); sent_due.append(int(m.group(2))); continue
        m = re.match(r'sim: beat (-?\d+) superseded unsent: the clock jumped (\d+) us past it', ln)
        if m:
            sup.append((int(m.group(1)), int(m.group(2)), ev))
    fails = []; res = []

    def check(ok, what):
        res.append(('ok   ' if ok else 'FAIL ') + what)
        if not ok:
            fails.append(what)

    check(sent and all(b >= 1 for b, _ in sent) and all(b >= 1 for b, _, _ in decided), 'no beat numbered 0 or below decided or sent (%d sent: %s)'
          % (len(sent), ', '.join(str(b) for b, _ in sent[:12])))
    for t, name in ((200, 'PLAY'), (1500, 'JUMP')):
        after = [(b, f) for b, f, e in decided if e == (t, name)]
        check(after and after[0] == (1, 8820), 'the first beat after the %s at %d ms: %s (beat 1 at frame 8820)' % (name, t, after[0] if after else 'none'))
    loop = [(b, f) for b, f, e in decided if e and 3100 <= e[0] < 5500]      # (the loop's: from 3100 to its exit; since 6g's fix round a JITTER in it)
    sl = [b for b, e in sent if e and 3100 <= e[0] < 5500]
    check(len(sl) >= 4 and all(x == (1, 8820) for x in loop), 'the 1-beat loop from frame 1: %d beats sent, each beat 1 at frame 8820 (%s)' % (len(sl), sorted(set(loop))))
    js = [(b, us) for b, us, e in sup if e == (3315, 'JITTER')]
    check(len(sup) == 1 and len(js) == 1 and js[0][0] == 1 and js[0][1] > 5000 and 3334437 not in sent_due,
          '(6g\'s fix round) a JITTER of 6.5 ms on the last pass before the loop\'s first beat (due at 3334437 us): the beat after it found as the loop\'s first again by both walks (not frame 0), so the pending beat judged and dropped as superseded (%s), not sent' % (str(js[0]) if js else 'none'))
    for r in res:
        print('  ' + r)
    if fails:
        print('FAILED: %d of %d' % (len(fails), len(res))); return 1
    print('PASSED: %d checks' % len(res)); return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
