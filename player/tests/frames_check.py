#!/usr/bin/env python3
"""frames_check.py — the screen copied to the panel only where it changed (test player C; mdj_fb.h's mdj_fb_copy). Reads the log of
tests/testdata/sim_frames.txt as verify.sh runs it (MDJ_SIM_FPS=25 --unit 0x0d on a copy of the stick layout): a frame every 40 ms of
the sim's time, drawn by the player and presented through mdj_fb_flip to a model of fb0, turned 180 degrees as on the MDJ-900, and a
"sim: frames:" line at each FRAMES event and at the end. Checks:
  - after every flip the model of fb0 held the frame drawn, turned (no span missed, none written wrong), in every phase;
  - 25 flips a second of the sim's time in each phase (one more or less at its edges);
  - the whole frame copied at the first flip and then every 128th, no more (the periodic refresh);
  - track A (row 134) playing 10 s (the waveform moving): between 30 and 65 % of the rows written and between 4 and 35 % of the 16-byte spans
    (the first unit's whole copy wrote every row and span), at most 5 flips with nothing to write;
  - paused 5 s, and the browser idle 5 s: at least 90 % / 95 % of the flips wrote nothing;
  - the browser with BROWSE turned a row every 100 ms: at most 40 % of the rows and 20 % of the spans, some flips writing nothing.
The shares go into the log for the record (the report's measurements).

    python3 -I tests/frames_check.py SIM_LOG        prints a line per check; exit code = failures
"""
import re, sys

PHASES = (('the load', 200), ('playing', 10100), ('paused', 5100), ('to the browser', 600), ('browsing', 5100), ('browser idle', 5000))

def main():
    if len(sys.argv) != 2:
        print(__doc__); return 2
    log = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
    rx = re.compile(r'sim: frames: (\d+) flips \((turned 180 degrees|as drawn)\), (\d+) wrote nothing, (\d+) the whole frame; rows written (\d+) of (\d+), '
                    r'16-byte spans (\d+) of (\d+); the model of fb0 held the frame after (every flip|\d+ of them NOT)$')
    fr = [m.groups() for m in (rx.match(l) for l in log) if m]
    fails = 0
    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what); fails += 0 if ok else 1
    check(len(fr) == len(PHASES) + 1, '%d frames lines: one per FRAMES event (%d) and one at the end' % (len(fr), len(PHASES)))
    if len(fr) != len(PHASES) + 1:
        print('FAILED: %d failure(s)' % fails); return fails
    P = [dict(flips=int(g[0]), turned=g[1] == 'turned 180 degrees', idle=int(g[2]), whole=int(g[3]), rows=int(g[4]), rows_all=int(g[5]),
              spans=int(g[6]), spans_all=int(g[7]), held=g[8] == 'every flip') for g in fr]
    check(all(p['held'] and p['turned'] for p in P), 'after every flip the model of fb0 held the frame drawn, turned 180 degrees (unit type 0x0d)')
    for (name, ms), p in zip(PHASES, P):
        print('        %-15s %4d flips, %4d wrote nothing, %d whole; rows written %5.1f %%, 16-byte spans %5.1f %%' % (name, p['flips'], p['idle'], p['whole'],
              100.0 * p['rows'] / max(1, p['rows_all']), 100.0 * p['spans'] / max(1, p['spans_all'])))
    check(all(abs(p['flips'] - ms / 40) <= 1.01 for (name, ms), p in zip(PHASES, P)), '25 flips a second of the sim\'s time in each phase')
    total = sum(p['flips'] for p in P)
    check(P[0]['whole'] >= 1 and sum(p['whole'] for p in P) == 1 + (total - 1) // 128,
          'the whole frame copied at the first flip and every 128th after it: %d of %d flips' % (sum(p['whole'] for p in P), total))
    pl = P[1]; r, s = pl['rows'] / pl['rows_all'], pl['spans'] / pl['spans_all']
    check(0.30 <= r <= 0.65 and 0.04 <= s <= 0.35 and pl['idle'] <= 5,
          'track A playing (the waveform moving): %.1f %% of the rows and %.1f %% of the 16-byte spans written (the whole copy: every one), %d flips with nothing to write'
          % (100 * r, 100 * s, pl['idle']))
    check(P[2]['idle'] >= 0.90 * P[2]['flips'] and P[5]['idle'] >= 0.95 * P[5]['flips'],
          'paused, and the browser idle: %d of %d and %d of %d flips wrote nothing' % (P[2]['idle'], P[2]['flips'], P[5]['idle'], P[5]['flips']))
    b = P[4]; rb, sb = b['rows'] / b['rows_all'], b['spans'] / b['spans_all']
    check(rb <= 0.40 and sb <= 0.20 and b['idle'] >= 0.2 * b['flips'],
          'the browser with BROWSE turned a row every 100 ms: %.1f %% of the rows and %.1f %% of the spans written, %d of %d flips nothing' % (100 * rb, 100 * sb, b['idle'], b['flips']))
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())
