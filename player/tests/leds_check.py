#!/usr/bin/env python3
"""leds_check.py — the MDJ-900's LEDs from the player's state (test player C: mdj_output.h's map for unit types 0x0d/0x05, measured on
the first unit, and mdj_player.c's app_led_state). Reads the log of tests/testdata/sim_leds.txt as verify.sh runs it (--unit 0x0d,
MDJ_SIM_TRACE=1, on a copy of the stick layout with the same stick served as the other player's, no MDJ_KEYMAP.txt): each LEDS event
logs the LEDs the state asks for ("sim: leds 0x..."; the sim blinks nothing, so a blinking LED reads dark). Checks each against the
state the session puts the player in, and that the trace agrees with that state:
  - no track: USB (bit 13) while the browser shows the stick's library, LINK (bit 6) instead while it shows the other player's;
  - track A (row 134) loaded and paused: CUE (2), VINYL (7: the jog mode, vinyl by default), HOT CUE 1 and 2 (9, 10: its hot cues A and B), USB;
    playing: PLAY (0) for CUE; VINYL pressed: dark; KEYLOCK pressed: KEYLOCK (12, the master tempo); REV pressed: REV (20), pressed
    again: dark (a switch since test player 4, FINDINGS Addendum 75; until then REV was held, then let go, with the same LEDs);
  - AUTO LOOP 4: its LED (17) with LOOP IN and LOOP OUT (4, 5); SHIFT+AUTO LOOP 16 (a 1-beat loop): the AUTO LOOP 16 button's LED (19),
    not 4's; the same again (out of the loop): no AUTO LOOP LED, LOOP IN and LOOP OUT still lit (the loop is stored);
  - never a bit the MDJ-900 has no LED for: 1 and 3 (a second PLAY and CUE signal), 14 (SETTINGS), 15 (MIDI), 22 and up.

    python3 -I tests/leds_check.py SIM_LOG        prints a line per check; exit code = failures
"""
import re, sys

B = dict(PLAY=0, CUE=2, LOOP_IN=4, LOOP_OUT=5, LINK=6, VINYL=7, HOT4=8, HOT1=9, HOT2=10, HOT3=11, KEYLOCK=12, USB=13, AL2=16, AL4=17, AL8=18, AL16=19, REV=20, SLIP=21)
def m(*names): return sum(1 << B[n] for n in names)
DECK = ('HOT1', 'HOT2', 'USB')                    # track A's hot cues A and B, the stick's library
WANT = [(0, 'no track, the browser on the stick: USB', m('USB')),
        (200, 'browsing the other player\'s stick (LINK): LINK, not USB', m('LINK')),
        (400, 'back to the stick: USB', m('USB')),
        (600, 'track A loaded, paused: CUE, VINYL, HOT CUE 1 and 2, USB', m('CUE', 'VINYL', *DECK)),
        (1000, 'playing: PLAY (CUE blinks: dark here)', m('PLAY', 'VINYL', *DECK)),
        (1300, 'VINYL pressed: its LED dark (CDJ mode)', m('PLAY', *DECK)),
        (1600, 'KEYLOCK pressed: KEYLOCK lit (the master tempo)', m('PLAY', 'KEYLOCK', *DECK)),
        (1900, 'REV pressed: REV lit', m('PLAY', 'KEYLOCK', 'REV', *DECK)),
        (2100, 'REV pressed again: dark', m('PLAY', 'KEYLOCK', *DECK)),
        (2400, 'AUTO LOOP 4: its LED, LOOP IN, LOOP OUT', m('PLAY', 'KEYLOCK', 'AL4', 'LOOP_IN', 'LOOP_OUT', *DECK)),
        (2700, 'SHIFT+AUTO LOOP 16 (1 beat): the AUTO LOOP 16 button\'s LED, not 4\'s', m('PLAY', 'KEYLOCK', 'AL16', 'LOOP_IN', 'LOOP_OUT', *DECK)),
        (3000, 'the same again, out of the loop: no AUTO LOOP LED; LOOP IN and OUT still lit', m('PLAY', 'KEYLOCK', 'LOOP_IN', 'LOOP_OUT', *DECK))]

def names(v): return ' '.join(n for n, b in sorted(B.items(), key=lambda x: x[1]) if v >> b & 1) + ('' if not v & ~sum(1 << b for b in B.values()) else ' +0x%x' % (v & ~sum(1 << b for b in B.values())))

def main():
    if len(sys.argv) != 2:
        print(__doc__); return 2
    log = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
    fails = 0
    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what); fails += 0 if ok else 1
    leds, ev = {}, {}
    tr = re.compile(r'sim: ev (\d+) LEDS .* -> pos \d+ playing (\d) loop (\d) \[\d+,\d+\) slip \d slipping \d shadow \d+ rev (\d) ')
    got = None
    for l in log:
        x = re.match(r'sim: leds 0x([0-9a-f]+)$', l)
        if x: got = int(x.group(1), 16); continue
        x = tr.match(l)
        if x and got is not None: leds[int(x.group(1))] = got; ev[int(x.group(1))] = tuple(int(v) for v in x.groups()[1:]); got = None
    # the LEDS events before a track is loaded have no trace line (no deck): take them in order
    early = [int(x.group(1), 16) for x in (re.match(r'sim: leds 0x([0-9a-f]+)$', l) for l in log) if x]
    for i, t in enumerate((0, 200, 400)):
        if i < len(early) and t not in leds: leds[t] = early[i]
    check(sum(1 for l in log if l.startswith('sim: leds ')) == len(WANT), '%d LEDS lines, one per LEDS event' % len(WANT))
    for t, what, want in WANT:
        g = leds.get(t)
        check(g == want, '%d ms, %s: 0x%06x = %s' % (t, what, g if g is not None else 0, names(g) if g is not None else 'none') + ('' if g == want else ' (want 0x%06x = %s)' % (want, names(want))))
    check(all(not (v & (1 << 1 | 1 << 3 | 1 << 14 | 1 << 15 | 0xffc00000)) for v in leds.values()),
          'never bit 1 or 3 (a second PLAY or CUE signal), 14 (SETTINGS), 15 (MIDI), or 22 and up (no LED)')
    check(ev.get(1000, (0,))[0] == 1 and ev.get(1900, (0, 0, 0))[2] == 1 and ev.get(2100, (0, 0, 0))[2] == 0 and ev.get(2400, (0, 0))[1] == 1
          and ev.get(2700, (0, 0))[1] == 1 and ev.get(3000, (0, 1))[1] == 0,
          'the trace agrees: playing from 1000 ms, reverse at 1900 and not at 2100, a loop at 2400 and 2700, none at 3000')
    check(any('LINK -> browsing the other player\'s stick' in l for l in log), 'the LINK library was browsed (the other player\'s stick on loopback)')
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())
