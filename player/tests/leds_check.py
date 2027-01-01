#!/usr/bin/env python3
"""leds_check.py — the MDJ-900's LEDs from the player's state (test player C: mdj_lights.h's map for unit types 0x0d/0x05, measured on
the first unit, and app_draw.h's app_led_state). Reads the log of tests/testdata/sim_leds.txt as verify.sh runs it (--unit 0x0d,
MDJ_SIM_TRACE=1, on a copy of the stick layout with the same stick served as the other player's, no MDJ_KEYMAP.txt): each LEDS event
logs the LEDs the state asks for ("sim: leds 0x... blinking 0x...": those lit in the dark phase, and those that blink; since test player 6i:
before, a blinking LED read dark and nothing more). Checks each against the state the session puts the player in, and that the trace agrees
with that state:
  - no track: USB (bit 13) while USB is the source picked (with a library or without one since release A63's fix round, DECISIONS Q294:
    tests/source_check.py --nolib and --nostick have those), LINK (bit 6) instead while LINK is;
  - track A (row 134) loaded and paused: CUE (2), VINYL (7: the jog mode, vinyl by default), HOT CUE 1 and 2 (9, 10: its hot cues A and B);
    PLAY blinking; USB, the source of the track loaded, lit (since test player 6k, DECISIONS Q283: solid, as the source browsed; test player 6i
    blinked it, the CDJ's, DECISIONS Q274);
    playing: PLAY (0) and CUE (both lit since release A64, as on a CDJ: FINDINGS Addendum 105 §8a; CUE blinked); VINYL pressed: dark; KEYLOCK pressed: KEYLOCK (12, the master tempo); REV pressed: REV (20), pressed
    again: dark (a switch since test player 4, FINDINGS Addendum 75; until then REV was held, then let go, with the same LEDs);
  - AUTO LOOP 4: its LED (17) with LOOP IN and LOOP OUT (4, 5); SHIFT+AUTO LOOP 16 (a 1-beat loop): the AUTO LOOP 16 button's LED (19),
    not 4's; LOOP IN in that loop: LOOP IN blinks, LOOP OUT dark (the jog moves the loop's start: release A65); LOOP OUT: the other way round; again:
    both lit; the loop's button again (out of the loop): no AUTO LOOP LED, LOOP IN and LOOP OUT still lit (the loop is stored);
  - never a bit the MDJ-900 has no LED for: 1 and 3 (a second PLAY and CUE signal), 14 (SETTINGS), 15 (MIDI), 22 and up.

    python3 -I tests/leds_check.py SIM_LOG        prints a line per check; exit code = failures
"""
import re, sys

B = dict(PLAY=0, CUE=2, LOOP_IN=4, LOOP_OUT=5, LINK=6, VINYL=7, HOT4=8, HOT1=9, HOT2=10, HOT3=11, KEYLOCK=12, USB=13, AL2=16, AL4=17, AL8=18, AL16=19, REV=20, SLIP=21)
def m(*names): return sum(1 << B[n] for n in names)
DECK = ('HOT1', 'HOT2')                           # track A's hot cues A and B
DECK = DECK + ('USB',)                             # ... and USB, the source of the track loaded, lit solid (test player 6k, DECISIONS Q283; 6i blinked it)
P = m('PLAY')                                     # blinking: standing on the cue point, PLAY
PLAYING = DECK + ('PLAY', 'CUE')
WANT = [(0, 'no track, the browser on the stick: USB', m('USB'), 0),
        (200, 'browsing the other player\'s stick (LINK): LINK, not USB', m('LINK'), 0),
        (400, 'back to the stick: USB', m('USB'), 0),
        (600, 'track A loaded, paused: CUE, VINYL, HOT CUE 1 and 2, USB lit (the track\'s source, solid); PLAY blinking', m('CUE', 'VINYL', *DECK), P),
        (1000, 'playing: PLAY, CUE, USB lit', m(*PLAYING, 'VINYL'), 0),
        (1300, 'VINYL pressed: its LED dark (CDJ mode)', m(*PLAYING), 0),
        (1600, 'KEYLOCK pressed: KEYLOCK lit (the master tempo)', m(*PLAYING, 'KEYLOCK'), 0),
        (1900, 'REV pressed: REV lit', m(*PLAYING, 'KEYLOCK', 'REV'), 0),
        (2500, '... and so a beat later, when the deck has turned round (QUANTIZE is on)', m(*PLAYING, 'KEYLOCK', 'REV'), 0),
        (2700, 'REV pressed again: dark', m(*PLAYING, 'KEYLOCK'), 0),
        (3000, 'AUTO LOOP 4: its LED, LOOP IN, LOOP OUT', m(*PLAYING, 'KEYLOCK', 'AL4', 'LOOP_IN', 'LOOP_OUT'), 0),
        (3300, 'SHIFT+AUTO LOOP 16 (1 beat): the AUTO LOOP 16 button\'s LED, not 4\'s', m(*PLAYING, 'KEYLOCK', 'AL16', 'LOOP_IN', 'LOOP_OUT'), 0),
        (3600, 'LOOP IN in that loop: it blinks, LOOP OUT is dark', m(*PLAYING, 'KEYLOCK', 'AL16'), m('LOOP_IN')),
        (3900, 'LOOP OUT: that one blinks, LOOP IN is dark', m(*PLAYING, 'KEYLOCK', 'AL16'), m('LOOP_OUT')),
        (4200, 'LOOP OUT again: both lit', m(*PLAYING, 'KEYLOCK', 'AL16', 'LOOP_IN', 'LOOP_OUT'), 0),
        (4500, 'the AUTO LOOP button again, out of the loop: no AUTO LOOP LED; LOOP IN and OUT still lit', m(*PLAYING, 'KEYLOCK', 'LOOP_IN', 'LOOP_OUT'), 0)]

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
    lre = re.compile(r'sim: leds 0x([0-9a-f]+) blinking 0x([0-9a-f]+)$')
    for l in log:
        x = lre.match(l)
        if x: got = (int(x.group(1), 16), int(x.group(2), 16)); continue
        x = tr.match(l)
        if x and got is not None: leds[int(x.group(1))] = got; ev[int(x.group(1))] = tuple(int(v) for v in x.groups()[1:]); got = None
    # the LEDS events before a track is loaded have no trace line (no deck): take them in order
    early = [(int(x.group(1), 16), int(x.group(2), 16)) for x in (lre.match(l) for l in log) if x]
    for i, t in enumerate((0, 200, 400)):
        if i < len(early) and t not in leds: leds[t] = early[i]
    check(sum(1 for l in log if l.startswith('sim: leds ')) == len(WANT), '%d LEDS lines, one per LEDS event' % len(WANT))
    for t, what, want, wb in WANT:
        g, gb = leds.get(t, (None, None))
        check(g == want and gb == wb, '%d ms, %s: 0x%06x = %s, blinking %s' % (t, what, g if g is not None else 0, names(g) if g is not None else 'none', names(gb) if gb is not None else 'none')
              + ('' if g == want and gb == wb else ' (want 0x%06x = %s, blinking %s)' % (want, names(want), names(wb))))
    check(all(not ((v | b) & (1 << 1 | 1 << 3 | 1 << 14 | 1 << 15 | 0xffc00000)) for v, b in leds.values()),
          'never bit 1 or 3 (a second PLAY or CUE signal), 14 (SETTINGS), 15 (MIDI), or 22 and up (no LED)')
    check(ev.get(1000, (0,))[0] == 1 and ev.get(2500, (0, 0, 0))[2] == 1 and ev.get(3300, (0, 0, 1))[2] == 0 and all(ev.get(t, (0, 0))[1] == 1 for t in (3000, 3300, 4200))
          and ev.get(4500, (0, 1))[1] == 0,
          'the trace agrees: playing from 1000 ms, reverse at 2500 and not at 3300, a loop at 3000, 3300 and 4200, none at 4500')
    check(any('LINK -> browsing the other player\'s stick' in l for l in log), 'the LINK library was browsed (the other player\'s stick on loopback)')
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())
