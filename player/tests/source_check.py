#!/usr/bin/env python3
"""source_check.py — the source buttons and the browser's levels on the MDJ-900 (test player 6i, FINDINGS Addendum 96 §1, §2, §5; DECISIONS
Q274: the CDJ's model, work/cdj_pause/SOURCE.md). Reads the log of tests/testdata/sim_source.txt as verify.sh runs it (--unit 0x0d,
MDJ_SIM_TRACE=1, a synthetic stick from tests/synth_stick.py with the second unit's MDJ_KEYMAP.txt, the first unit's five lines and
MENU=B1:2336; the same synthetic stick served on loopback as the other player's) and checks:
  - the keymap: read, its count on a line of its own ("keymap overrides: 6"); MENU=B1:2336 not applied on the LINK button, one line saying
    so; no MENU key anywhere, LINK where the LINK button was pressed;
  - every key edge, in order (raw ladder records through the real decode and input handler);
  - the source and the browser's level after each step (BROWSER): the deck screen; BROWSE's push opens the browser at the source's top
    (TRACK, PLAYLIST); the playlists, a playlist's tracks; BACK one level up, to the row it came from, at the top the source's info and
    BACK again the deck screen (a turn opens the browser where it was); TRACK, a track loaded (the deck screen); BROWSE's push back where it
    was; LINK: the other player's stick at its top,
    BACK there its info and never another source; a playlist over LINK, a track of it loaded, BACK on the deck screen back where it was,
    BACK held 1.3 s the deck screen (since test player 6k, DECISIONS Q284: its top in 6i) and BACK there back where it was; LINK again its
    top; USB the own stick's top, SHIFT+USB the same; at the end (6k) a playlist opened, BACK held 0.5 s one level up (a short press), USB on
    that level its top (the active source's button);
  - the loads (the own stick's track 5, the other stick's track 9, the own stick's 11) and the LINK library fetched once, unchanged the
    second and third time; play mode CONTINUE with the browser at the source's top: the next track of the list the playing one came from
    (12); then twice from SYNTH LIST B with the browser on the playlists: 4 after 2 and 6 after 4 (the list kept across CONTINUE's own load);
    (6k) a track of the other stick playing with the browser on the own stick: CONTINUE takes the next one of the other stick's (6i's check,
    its N17: before, only verify.sh's reading of the source's text held that);
  - the LEDs (the dark phase's, and those that blink): since test player 6k (DECISIONS Q283) the source picked lit and the source of the track
    loaded lit too, solid, both at once; none blinking (6i: the loaded one's blinked);
  - (since 6k, 6i's check L3: its two checks here passed on A62's player) the source changed only by the source buttons: each browser line
    names the source the last USB or LINK press picked (USB before the first); each info screen drawn (its lines' colour, 500 pixels more
    than the source's top shot just before it), and the two infos different.
With --nolib, the log of tests/testdata/sim_source_nolib.txt (a stick with MDJ_KEYMAP.txt alone, PLAY=B1:1580): the file read with no library
(its count on a line of its own), PLAY on the SETTINGS button, USB showing no library (since 6k its shot read: the header's USB in its colour
and the message in its own, where 6i's check took any file over 1000 B), LINK the other player's stick; and since release A63's fix round the
source LEDs (DECISIONS Q294, "Light it, like a CDJ"): USB lit while it is the source picked, library or not, LINK alone once LINK is picked.
With --nostick, the log of the same session with no stick at all: no file read, the SETTINGS button nothing, the rest the same.

    python3 -I tests/source_check.py SIM_LOG SHOTS_DIR          prints a line per check; exit code = failures
    python3 -I tests/source_check.py --nolib SIM_LOG SHOTS_DIR
    python3 -I tests/source_check.py --nostick SIM_LOG SHOTS_DIR
"""
import os, re, sys

def B(src, screen, level, sel, info=0, lib=1, pl=0, track=0):
    return 'sim: browser %s screen %s level %s sel %d info %d lost 0 library %d playlist %d track %d' % (src, screen, level, sel, info, lib, pl, track)

WANT = [B('USB', 'deck', 'top', 0), B('USB', 'browse', 'top', 0), B('USB', 'browse', 'playlist', 0, pl=2, track=2), B('USB', 'browse', 'playlists', 1),
        B('USB', 'browse', 'top', 1), B('USB', 'browse', 'top', 1, info=1), B('USB', 'deck', 'top', 1), B('USB', 'deck', 'tracks', 4, track=5),
        B('USB', 'browse', 'tracks', 4, track=5), B('LINK', 'browse', 'top', 0), B('LINK', 'browse', 'top', 0, info=1),
        B('LINK', 'deck', 'playlist', 2, pl=1, track=9), B('LINK', 'browse', 'playlist', 2, pl=1, track=9),
        B('LINK', 'deck', 'playlist', 2, pl=1, track=9), B('LINK', 'browse', 'playlist', 2, pl=1, track=9),   # (6k) held 1.3 s: the deck screen; BACK: back where it was
        B('LINK', 'browse', 'top', 0), B('USB', 'browse', 'top', 0), B('USB', 'browse', 'top', 0), B('USB', 'browse', 'top', 0), B('USB', 'browse', 'top', 0),
        B('USB', 'browse', 'playlists', 1), B('USB', 'browse', 'playlists', 1),
        B('USB', 'browse', 'playlist', 0, pl=2, track=2), B('USB', 'browse', 'playlists', 1), B('USB', 'browse', 'top', 0),   # (6k) LIST B; BACK 0.5 s up; USB: its top
        B('USB', 'browse', 'top', 0)]                                                                                      # (6k) the LINK track's CONTINUE, the browser on USB
KEYS = ['BROWSE_PUSH'] * 3 + ['BACK'] * 4 + ['BROWSE_PUSH'] * 3 + ['LINK', 'BACK', 'BACK'] + ['BROWSE_PUSH'] * 3 + ['BACK', 'BACK', 'BACK', 'LINK', 'USB', 'USB'] \
       + ['BROWSE_PUSH', 'BROWSE_PUSH', 'BACK', 'BACK'] + ['BROWSE_PUSH'] * 3 + ['BACK', 'BACK'] + ['BROWSE_PUSH', 'BACK', 'USB', 'LINK', 'BROWSE_PUSH', 'BROWSE_PUSH', 'USB']
USB_B, LINK_B = 1 << 13, 1 << 6                    # the MDJ-900's source LEDs (HARDWARE-ABI)
LEDS = [(USB_B, 0), (USB_B | LINK_B, 0), (LINK_B, 0), (USB_B | LINK_B, 0)]   # (lit, blinking) of the two at 2100, 2600, 3600, 5800: solid since 6k (Q283)

def ppm(path):
    """a shot's pixels: (width, height, rgb bytes), or None"""
    try:
        d = open(path, 'rb').read()
    except OSError:
        return None
    if not d.startswith(b'P6\n480 272\n255\n'):
        return None
    return 480, 272, d[len(b'P6\n480 272\n255\n'):]

def count(shot, rgb, y0, y1):
    """the pixels of colour rgb (the shot's: mdj_rgb565's bits widened, app_ppm_write) in rows y0..y1-1"""
    if not shot:
        return -1
    w, h, px = shot; c = bytes(rgb); n = 0
    for y in range(y0, min(y1, h)):
        row = px[y * w * 3:(y + 1) * w * 3]
        n += sum(1 for x in range(w) if row[3 * x:3 * x + 3] == c)
    return n
INFO_RGB, HEAD_USB_RGB, MSG_RGB = (200, 204, 208), (248, 180, 0), (200, 200, 216)   # mdj_rgb565(205,205,215), (255,180,0), (200,200,220) as shot

def main():
    nostick = len(sys.argv) == 4 and sys.argv[1] == '--nostick'
    nolib = nostick or len(sys.argv) == 4 and sys.argv[1] == '--nolib'
    if len(sys.argv) != 3 + nolib:
        print(__doc__); return 2
    log = open(sys.argv[1 + nolib], encoding='utf-8', errors='replace').read().splitlines(); shots = sys.argv[2 + nolib]
    fails = 0
    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what); fails += 0 if ok else 1
    br = [l for l in log if l.startswith('sim: browser ')]
    keys = [m.group(1) + ' ' + m.group(2) for m in (re.match(r'sim: key (\S+) (down|up)$', l) for l in log) if m]
    leds = [(int(m.group(1), 16), int(m.group(2), 16)) for m in (re.match(r'sim: leds 0x([0-9a-f]+) blinking 0x([0-9a-f]+)$', l) for l in log) if m]
    got = [(l & (USB_B | LINK_B), b & (USB_B | LINK_B)) for l, b in leds]
    if nolib:
        want = [B('USB', 'deck', 'tracks', 0, lib=0), B('USB', 'browse', 'top', 0, lib=0), B('USB', 'deck', 'top', 0, lib=0), B('LINK', 'browse', 'top', 0)]
        rest = ['USB down', 'USB up', 'BACK down', 'BACK up', 'LINK down', 'LINK up']
        if nostick:
            check([l for l in log if 'keymap overrides' in l] == ['keymap overrides: 0'] and not any(l.startswith('library:') for l in log), 'no stick: nothing of an MDJ_KEYMAP.txt read ("keymap overrides: 0") and no library')
            check(keys == rest, 'the SETTINGS button nothing (no key of the built-in map); USB, BACK, LINK (%s)' % ', '.join(keys))
        else:
            check(log.count('keymap overrides: 1') == 1 and not any(l.startswith('library:') for l in log),
                  'a stick with MDJ_KEYMAP.txt and no library: the file read, "keymap overrides: 1" on a line of its own (before test player 6i it was read only with a library)')
            check(keys == ['PLAY down', 'PLAY up'] + rest, 'PLAY=B1:1580 in force: the SETTINGS button gives PLAY; USB, BACK, LINK (%s)' % ', '.join(keys))
        check(br == want, 'USB shows the stick has no library, BACK there the deck screen (the source kept); LINK the other player\'s stick at its top%s' % ('' if br == want else ': got %s' % br))
        sh = ppm(os.path.join(shots, 'usb_nolib.ppm')); hu, ms = count(sh, HEAD_USB_RGB, 0, 16), count(sh, MSG_RGB, 100, 170)
        check(hu >= 20 and ms >= 100, 'the no-library screen shot: the header\'s USB in its colour (%d pixels) and the message in its own (%d) (6i\'s check took any file over 1000 B: its L3)' % (hu, ms))
        check(got == [(USB_B, 0)] * 3 + [(LINK_B, 0)], 'the source LEDs: USB, the source picked, lit with no library to show, as the player starts, as USB is pressed and on the deck screen after it; '
              'LINK\'s alone once LINK is picked (release A63\'s fix round, DECISIONS Q294: USB\'s dark before) (%s)' % ', '.join('0x%x/0x%x' % x for x in got))
        print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails)); return fails
    check(log.count('keymap overrides: 6') == 1 and not any('keymap overrides' in l for l in log if l.startswith('library:')),
          'the second unit\'s MDJ_KEYMAP.txt read: "keymap overrides: 6" on a line of its own, not on the library line')
    nm = [l for l in log if l.startswith('keymap: ')]
    check(nm == ['keymap: MDJ_KEYMAP.txt puts MENU on the panel\'s LINK button (bank 1 at 2336): not applied, the button stays LINK (LINK=- frees it)'],
          'MENU=B1:2336 not applied on the LINK button, one line saying so and nothing else (the first unit\'s five lines on their own buttons)')
    want_keys = sum(([k + ' down', k + ' up'] for k in KEYS), [])
    check(keys == want_keys and not any(k.startswith('MENU') for k in keys), 'every key edge in order (%d), LINK where the LINK button was pressed, never MENU%s'
          % (len(want_keys), '' if keys == want_keys else ': got %s' % ', '.join(keys)))
    bad = [(i, w, g) for i, (w, g) in enumerate(zip(WANT, br)) if w != g]
    check(len(br) == len(WANT) and not bad, 'the source and the browser\'s level after each of the %d steps: the top, the playlists, a playlist, BACK to the row it came from, '
          'the info at the top, TRACK, a load, back where it was; LINK at its top, its info, a playlist, a load, back, held 1.3 s the deck screen (6k, Q284; 6i: its top) and BACK '
          'back where it was, LINK again, USB; a load and BACK twice to the top; a playlist\'s track loaded and BACK twice to the playlists, two ends of track later the same; '
          'a playlist opened, BACK held 0.5 s one level up, USB there its top%s'
          % (len(WANT), '' if not bad and len(br) == len(WANT) else ': %d lines; first difference %s' % (len(br), bad[:1])))
    loads = [l for l in log if l.startswith('loaded ')]
    own = [l.split(':')[0].rsplit('/', 1)[-1] for l in loads if not l.startswith('loaded /@link/')]
    check(len(loads) == 9 and loads[0].split(':')[0].endswith('/Contents/SYNTH/synth05.mp3') and not loads[0].startswith('loaded /@link/')
          and loads[1].startswith('loaded /@link/Contents/SYNTH/synth09.mp3:') and own == ['synth05.mp3', 'synth11.mp3', 'synth12.mp3', 'synth02.mp3', 'synth04.mp3', 'synth06.mp3']
          and loads[7].startswith('loaded /@link/Contents/SYNTH/synth01.mp3:'),
          'the loads: the own stick\'s track 5 (TRACK, the fifth row), the other stick\'s track 9 (LIST A\'s third), the own stick\'s track 11 and 12 after it, '
          'LIST B\'s 2 and 4 and 6 after it, the other stick\'s track 1 (%s)' % ', '.join(own))
    check(log.count("end of track (play mode CONTINUE): next is 'SYNTH TRACK 12'") == 1 and not any('nothing to continue with' in l for l in log),
          'play mode CONTINUE with the browser at the source\'s top: the next track of the list the playing one came from (TRACK: 12 after 11) loads (before 6i: the list the browser showed, none at the top)')
    ends = [l[len('end of track (play mode CONTINUE): next is '):] for l in log if l.startswith('end of track (play mode CONTINUE): next is ')]
    check(ends[:3] == ["'SYNTH TRACK 12'", "'SYNTH TRACK 04'", "'SYNTH TRACK 06'"],
          'play mode CONTINUE twice from SYNTH LIST B with the browser on the playlists: 4 after 2, then 6 after 4 — the list kept across CONTINUE\'s own load (before: 5, '
          'all tracks, the browser\'s level\'s list) (%s)' % ', '.join(ends))
    check(sum('link: library of MDJ sim: ' in l and ' bytes in ' in l for l in log) == 1 and sum('unchanged since our copy (12 tracks): not fetched again' in l for l in log) == 2,
          'the other player\'s library fetched once (LINK), and LINK again on LINK and later: its top, the library unchanged, not fetched again')
    check(ends[3:] == ["'SYNTH TRACK 02'"] and len(loads) == 9 and loads[8].startswith('loaded /@link/Contents/SYNTH/synth02.mp3:'),
          '(test player 6k, 6i\'s check N17) the other stick\'s track 1 playing, the browser on the own stick (USB): at its end CONTINUE loads the next of the other stick\'s list, '
          'its track 2 over LINK, not the own stick\'s (%s; %s)' % (', '.join(ends[3:]), loads[8].split(':')[0] if len(loads) > 8 else 'no load'))
    check(got == LEDS, 'the source LEDs (lit, blinking), solid since test player 6k (DECISIONS Q283): a USB track, USB picked: USB lit; LINK picked: LINK lit and USB, the track\'s; '
          'a LINK track, LINK picked: LINK lit, USB dark; USB picked: USB lit and LINK, the track\'s; none blinking (6i: the track\'s blinked) (%s)' % ', '.join('0x%x/0x%x' % x for x in got))
    src, bad = 'USB', []
    for l in log:
        m = re.match(r'sim: key (USB|LINK) down$', l)
        if m: src = m.group(1)
        elif l.startswith('sim: browser ') and l.split()[2] != src: bad.append(l)
    check(not bad and not any('LINK LOST' in l or 'back to our own' in l for l in log), 'the source changed only by USB and LINK: each browser line\'s source the one the last source button '
          'picked (BACK, the loads, the deck screen and the ends of track keep it), never LINK LOST%s' % ('' if not bad else ': %s' % bad[:1]))
    iu, il, tu, tl = (ppm(os.path.join(shots, n)) for n in ('info_usb.ppm', 'info_link.ppm', 'top_usb.ppm', 'top_link.ppm'))
    ni = [count(x, INFO_RGB, 30, 272) for x in (iu, il, tu, tl)]
    check(min(ni) >= 0 and ni[0] >= ni[2] + 500 and ni[1] >= ni[3] + 500 and iu[2] != il[2], 'each source\'s info screen drawn (%d and %d pixels in its lines\' colour), where its top, shot just '
          'before it, has few (%d, %d), and the two infos different (6i\'s check passed on any two different shots: its L3)' % tuple(ni))
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())
