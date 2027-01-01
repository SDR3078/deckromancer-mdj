#!/usr/bin/env python3
"""slip_check.py — reads the MDJ_SIM_TRACE lines of a sim run of tests/testdata/sim_slip.txt and checks SLIP PAUSE
(FINDINGS Addendum 52): PLAY in slip mode holds the position while the shadow runs on; a hot cue pressed meanwhile
plays from before the pause point, and with its release the pause is over: the track plays on, where it would have been
(Addendum 107 §3d); PLAY twice more: a slip pause again, and about 2.4 s after the first one the track lands 2.4 s
further on, playing, no longer slipping. usage: slip_check.py SIM_LOG"""
import re, sys
ev = {}
for l in open(sys.argv[1]):
    m = re.match(r"sim: ev (\d+) (\S+).*-> pos (\d+) playing (\d) .*slipping (\d) shadow (\d+)", l)
    if m: ev[int(m.group(1))] = (m.group(2), int(m.group(3)), int(m.group(4)), int(m.group(5)), int(m.group(6)))
def need(t): 
    if t not in ev: print("slip pause: no trace line for the event at %d ms" % t); sys.exit(1)
    return ev[t]
e2000, e2500, e3000, e3800, e4000, e4400 = (need(t) for t in (2000, 2500, 3000, 3800, 4000, 4400))
p2000 = e2000[1]; bad = []
if not (e2000[2] == 0 and e2000[3] == 1): bad.append("PLAY at 2.0 s did not slip-pause (playing %d slipping %d)" % (e2000[2], e2000[3]))
if not (e2500[1] == p2000 and e2500[4] > p2000 + 20000): bad.append("at 2.5 s the position moved (%d vs %d) or the shadow did not run ~0.5 s on (%d)" % (e2500[1], p2000, e2500[4]))
if not (e3000[2] == 1 and e3000[1] < p2000): bad.append("the hot cue during slip pause did not play from before the pause point (playing %d pos %d)" % (e3000[2], e3000[1]))
def lands(e, s): return e[2] == 1 and e[3] == 0 and abs(e[1] - (p2000 + s * 44100)) <= 1024
if not lands(e3800, 1.8): bad.append("0.6 s after the hot cue release the track does not play on where it would have been (pos %d, expected ~%d, playing %d slipping %d)" % (e3800[1], p2000 + 1.8 * 44100, e3800[2], e3800[3]))
if not (e4000[2] == 0 and e4000[3] == 1): bad.append("PLAY at 4.0 s did not slip-pause again (playing %d slipping %d)" % (e4000[2], e4000[3]))
if not lands(e4400, 2.4): bad.append("PLAY at 4.4 s did not land ~2.4 s further on, playing (pos %d, expected ~%d, playing %d slipping %d)" % (e4400[1], p2000 + 2.4 * 44100, e4400[2], e4400[3]))
if bad:
    for b in bad: print("  FAIL slip pause:", b)
    sys.exit(1)
print("slip pause: pause held at %d while the shadow ran to %d; hot cue played from %d, and after it the track from %d on; a second pause, and PLAY landed at %d (%+d frames of 2.4 s)" % (p2000, e2500[4], e3000[1], e3800[1], e4400[1], e4400[1] - (p2000 + 2.4 * 44100)))
