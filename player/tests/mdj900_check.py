#!/usr/bin/env python3
"""mdj900_check.py — the MDJ-900's buttons in the player (test player part B: the panel's layout as the defaults of unit types
0x05/0x0d, its SHIFT layer, and the functions the layout needed). Reads the log of tests/testdata/sim_900.txt as verify.sh runs it
(--unit 0x05 --save-cues, MDJ_SIM_TRACE=1, on a copy of the stick layout with no MDJ_KEYMAP.txt and the audio of row 683, the title
before track A (the export's row 134), linked to track C's MP3 (row 78's), and that of row 523, a playlist's entry, linked to
tests/testdata/synth_src.flac) and the settings file that run left on the stick, and checks:
  - every key edge, event by event, against the scenario (raw ladder records through the real decode and input handler): the
    plain keys and, with SHIFT held at the press, the shifted ones; nothing for the buttons and SHIFT labels without a function;
    the layer kept while a button is held (SHIFT pressed or let go meanwhile changes nothing);
  - SEARCH 4x while held, back and forward, paused too (on a paused deck from 300 ms held since test player 5: FINDINGS Addendum 76 §4,
    DECISIONS Q118; from the press before); PITCH BEND +-4 % while held; the rates from the positions the trace prints, over the frames
    the sim rendered between the events (512-frame blocks);
  - SEARCH tapped on a paused deck (test player 5): one step of 294 frames (1/150 s, half a CD frame) forward, one back; held, the step
    at the press, still the step 200 ms on, and the 4x scan from the first block 300 ms (13230 frames) after the press: 13312 frames; the
    session's deck in CDJ mode there (VINYL pressed at 13.1 s): since test player 6g (DECISIONS Q245) each step at the tap itself, as the
    CDJ's, its pause loop following (before, the frame search's scrub got there by the next event); since 6g's fix round (DECISIONS Q249)
    the first tap, on the cue point the back cue left the deck on, starts the pause loop there with P unchanged (the CDJ's manual's step 1),
    the held press forward then a step on and the scan, and the tap back after it one step back (since 6g's second fix round, its fresh
    check's L3: the tap back came first, at the session's cue, the track's first frame, where the step is clamped);
  - REV a switch (test player 4, FINDINGS Addendum 75; until then it reversed only while held): one press backwards at x-1, the next
    forwards at x1; with SLIP on (its button) the first press slips and the second lands where the track would have been, exactly
    the frames rendered on from the press; SLIP off again;
  - AUTO LOOP 2/4/8/16 and 1/8, 1/4, 1/2, 1 beat, each in-point a beat the beat lines name (quantize on), the same button again
    exiting; /2 and X2; LOOP ROLL a loop of the BEAT LOOP size with slip, landing where the track would have been, slip off again;
  - SYNC, MASTER, TIME, WAVE, QUANTIZE, AUTO CUE (a toast), RANGE (a toast since test player C), VINYL, as the settings file and the
    trace show them;
  - TRACK SEARCH: the track's start beyond 3 s, the title before within 3 s (loaded, playing on), the next (an .m4a, passed over with
    the 49 titles after it, whose files are not on this stick, the playing track kept: release A64, DECISIONS Q305; then track A
    loaded), and a playlist's own order, twice, while the browser shows another list, the second time to a file that is not on the
    stick (passed over, the track on the deck kept);
  - SHIFT+HOT CUE deleting the cue (one cue write; the reload has one cue), and the hot cue bank: no flip after SHIFT with a button
    that has no function, one after a bare tap;
  - (test player 6i, DECISIONS Q274) SOURCE SELECT USB and LINK: their keys; LINK with no other player says so (NO PLAYER ON THE LINK PORT),
    USB back to the own stick; the playing track plays on.

The tracks' titles and file names it compares, and the paths of the two links, come from the stick's own export at run time (rows
by id, tests/pdb_read.py), the titles and file names pinned by tests/libpin.py: the tree names no track of the library (DECISIONS
Q85; FINDINGS Addendum 82 §17). The check's export is the stick copy's, SETTINGS_FILE's stick (STICK/MDJ/mdj_settings.txt).

    python3 -I tests/mdj900_check.py --prepare STICK_COPY STICK   makes the two links in a copy of MDJ_REAL's stick/ (STICK)
    python3 -I tests/mdj900_check.py SIM_LOG SETTINGS_FILE        prints a line per check; exit code = failures
"""
import os, re, sys
sys.dont_write_bytecode = True                                   # (python3 -I ignores PYTHONDONTWRITEBYTECODE: no cache in the tree)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import libpin, real_tracks

SEC, BLOCK = 44100, 512          # the DAC's rate; the sim's render block (PERIOD, MDJ_SIM_PERIOD unset)
BEAT = 44100 * 6000 // 12200     # track A, 122 BPM: mdj_beatlen_at's 21688 frames

def rendered_at(ms):             # the frames the sim has rendered when it handles an event at ms (whole blocks, t_ms >= ms)
    r = 0
    while r * 1000 // SEC < ms: r += BLOCK
    return r

KEYS = {500: ['PLAY'], 1000: ['HOT1'], 5850: ['QUANTIZE'], 5900: ['DIR_REVERSE'], 6150: ['DIR_REVERSE'], 6200: ['SLIP'], 6250: ['DIR_REVERSE'], 6400: ['DIR_REVERSE'],
        6450: ['SLIP'], 6470: ['QUANTIZE'], 6500: ['SYNC'], 7500: ['AUTO_LOOP_2'], 7700: ['AUTO_LOOP_2'], 7800: ['AUTO_LOOP_4'],
        8000: ['AUTO_LOOP_8'], 8200: ['AUTO_LOOP_16'], 8400: ['AUTO_LOOP_16'], 8500: ['AUTO_LOOP_1_8'], 8700: ['AUTO_LOOP_1_4'],
        8900: ['AUTO_LOOP_1_2'], 9100: ['AUTO_LOOP_1'], 9300: ['LOOP_HALF'], 9500: ['LOOP_DOUBLE'], 9800: ['RELOOP'],
        11200: ['TIME_MODE'], 11400: ['WAVE'], 11600: ['QUANTIZE'], 11800: ['AUTO_CUE'], 12000: ['TEMPO_RANGE'], 13100: ['VINYL'],
        13300: ['USB'], 13500: ['LINK'], 13550: ['USB'], 13700: ['TRACK_SEARCH_BACK'], 13900: ['TRACK_SEARCH_FWD'], 14100: ['TRACK_SEARCH_BACK'], 15000: ['TRACK_SEARCH_FWD'],
        15500: ['CUE'], 15550: ['SEARCH_FWD'], 16250: ['SEARCH_BACK'], 17400: ['BACK'], 17500: ['TRACK_SEARCH_FWD'], 17700: ['TRACK_SEARCH_FWD']}
HELD = {2000: 'SEARCH_FWD down', 3000: 'SEARCH_FWD up', 3100: 'SEARCH_BACK down', 3600: 'SEARCH_BACK up', 3700: 'PITCH_BEND_UP down',
        4700: 'PITCH_BEND_UP up', 4800: 'PITCH_BEND_DOWN down', 5800: 'PITCH_BEND_DOWN up', 6800: 'SEARCH_BACK down', 7000: 'SEARCH_BACK up', 7200: 'MASTER down', 7400: 'MASTER up',
        10000: 'LOOP_ROLL down', 11000: 'LOOP_ROLL up', 15700: 'SEARCH_FWD down', 16200: 'SEARCH_FWD up'}

# the files the scenario's loads need that the stick does not have, by the export's rows: (the row whose audio path in the copy
# is made, the row whose audio on the real stick it links to, or the fixture in testdata/); the paths are the rows' own
LINKS = ((683, 78, None), (523, None, 'synth_src.flac'))
VALS = ('A.title', 'A.file', '683.title', '683.file', '580.prefix', '523.title', '523.file', '524.title', '404.prefix')

def prepare(copy, stick):
    rows = real_tracks.rows(os.path.join(stick, 'PIONEER', 'rekordbox', 'export.pdb'))
    for row, real, fixture in LINKS:
        p = os.path.join(copy, rows[row][0].lstrip('/')); os.makedirs(os.path.dirname(p), exist_ok=True)
        if os.path.lexists(p): os.remove(p)
        os.symlink(os.path.join(stick, rows[real][0].lstrip('/')) if real else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'testdata', fixture), p)
    return 0

def main():
    if len(sys.argv) == 4 and sys.argv[1] == '--prepare': return prepare(sys.argv[2], sys.argv[3])
    if len(sys.argv) != 3:
        print(__doc__); return 2
    log = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
    sett = {}
    for l in open(sys.argv[2], encoding='utf-8', errors='replace').read().splitlines():
        if '=' in l and not l.startswith('#'): k, v = l.split('=', 1); sett[k] = v
    fails = 0
    # the titles and file names the checks compare: the stick copy's export, its values pinned (tests/libpin.py); a value that is
    # not the pinned one fails every check that uses it (a NUL cannot be in a log line)
    pdb = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(sys.argv[2]))), 'PIONEER', 'rekordbox', 'export.pdb')
    try: V = {n: libpin.value(pdb, n) for n in VALS}
    except (OSError, ValueError) as e: V = {n: '\0' for n in VALS}; print('  (the export gives no pinned value: %s)' % e)
    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what); fails += 0 if ok else 1
    ev, edges, lines, pend, cur, beats = {}, {}, {}, [], [], set()
    tr = re.compile(r'sim: ev (\d+) \S+ .* -> pos (\d+) playing (\d) loop (\d) \[(\d+),(\d+)\) slip (\d) slipping (\d) shadow (\d+) rev (\d) cue (\d+) '
                    r'pitch -?\d+ sync (\d) master (\d)')
    for l in log:
        m = re.match(r'sim: key (\S+) (down|up)$', l)
        if m: pend.append(m.group(1) + ' ' + m.group(2)); continue
        m = re.match(r'sim: beat \d+ .* frame (\d+)$', l)
        if m: beats.add(int(m.group(1)))
        m = tr.match(l)
        if m:
            t = int(m.group(1)); g = [int(x) for x in m.groups()]
            ev[t] = dict(pos=g[1], playing=g[2], loop=g[3], lin=g[4], lout=g[5], slip=g[6], slipping=g[7], shadow=g[8], rev=g[9], cue=g[10], sync=g[11], master=g[12])
            edges[t], lines[t], pend, cur = pend, cur, [], []; continue
        cur.append(l)
    edges['end'], lines['end'] = pend, cur                                     # after the last event: nothing is pressed
    script = [int(l.split()[0]) for l in open(__file__.replace('mdj900_check.py', 'testdata/sim_900.txt')).read().splitlines() if l[:1].isdigit()]
    want = {t: [] for t in script if t != 18000}                                 # (END: the sim stops there)
    for t, ks in KEYS.items(): want[t] = sum(([k + ' down', k + ' up'] for k in ks), [])
    for t, e in HELD.items(): want[t] = [e]
    want['end'] = []
    got = {t: edges.get(t) for t in want}
    bad = [(t, want[t], got[t]) for t in want if got[t] != want[t]]
    check(not bad and len(ev) == len(want) - 1, 'every key edge as the scenario says, event by event (%d events): the plain keys, the shifted ones with SHIFT, USB and LINK '
          '(since test player 6i), nothing for SETTINGS/MIDI/BPM TAP or for SHIFT with TRACK SEARCH forward (TEXT), BACK (SEARCH WINDOW), PITCH BEND + (BPM MODE) or BPM TAP (LOCK); '
          'the layer kept while a button is held (6900, 7300)%s' % (len(ev), '' if not bad else ': ' + '; '.join('%s want %s got %s' % b for b in bad[:6])))
    def rate(t0, t1): return (ev[t1]['pos'] - ev[t0]['pos']) / (rendered_at(t1) - rendered_at(t0))
    def near(x, y, tol=0.002): return abs(x - y) <= tol
    try:
        r = [rate(2000, 3000), rate(3100, 3600), rate(3700, 4700), rate(4800, 5800), rate(5900, 6150), rate(6800, 7000), rate(7200, 7400), rate(16100, 16200)]
        check(near(r[0], 4) and near(r[1], -4) and near(r[5], -4) and near(r[7], 4), 'SEARCH held: 4x forward, 4x back, 4x back on through SHIFT pressed meanwhile, 4x '
              'forward with the deck paused (from 300 ms held since test player 5: from 400 to 500 ms after the press) (%s)' % ', '.join('%.4f' % x for x in (r[0], r[1], r[5], r[7])))
        check(near(r[2], 1 + 2621 / 65536) and near(r[3], 1 - 2621 / 65536) and near(r[4], -1) and near(r[6], 1),
              'PITCH BEND + and - held: x%.4f and x%.4f (4 %%); REV pressed: x%.4f; SHIFT+SEARCH forward (MASTER) held with SHIFT let go: x%.4f, no scan'
              % (r[2], r[3], r[4], r[6]))
        check(ev[5900]['rev'] == 1 and ev[6150]['rev'] == 0 and near(rate(6150, 6200), 1) and ev[15700]['playing'] == 0 and ev[16200]['playing'] == 0 and ev[2000]['playing'] == 1,
              'REV a switch (test player 4): pressed, backwards (x%.4f) until pressed again (rev %d, then %d), then forwards (x%.4f); the paused deck stays paused after its scan'
              % (r[4], ev[5900]['rev'], ev[6150]['rev'], rate(6150, 6200)))
        c0, h0 = ev[15500]['pos'], rendered_at(15700) + 13312        # the cue; the first block that starts MDJ_SEARCH_HOLD (13230) frames after the held press
        p1 = ev[16200]['pos']                                        # where the held press left P (its release): the back tap's step from there, far from the start
        check(all(ev[t]['playing'] == 0 for t in (15500, 15550, 15700, 15900, 16100, 16200, 16250)) and ev[15550]['pos'] == c0
              and ev[15700]['pos'] == c0 + 294 and ev[15900]['pos'] == c0 + 294 and ev[16100]['pos'] == c0 + 294 + 4 * (rendered_at(16100) - h0)
              and p1 > c0 + 294 + 294 and ev[16250]['pos'] == p1 - 294,
              'SEARCH on the paused deck (test player 5, FINDINGS Addendum 76 §4, DECISIONS Q118), in CDJ mode (VINYL pressed at 13.1 s): tapped forward on the cue point '
              'the back cue left it on (frame %d), the pause loop there with P unchanged (%+d; since test player 6g\'s fix round, DECISIONS Q249, the CDJ\'s manual\'s step 1: '
              'it moved a step before); held forward: the step at the press (%+d at once, %+d 200 ms on, no scan), the 4x scan from the first block 300 ms after it (%+d at '
              '400 ms: %d frames scanned); tapped back after it, a step back from where the scan left P (%+d frames at the tap itself: -294, 1/150 s, half a CD frame; since '
              'test player 6g, DECISIONS Q245, the CDJ\'s: no scrub, its pause loop follows; since its second fix round, its fresh check\'s L3, after the held press, where '
              'the step is not clamped at the track\'s first frame); paused throughout'
              % (c0, ev[15550]['pos'] - c0, ev[15700]['pos'] - c0, ev[15900]['pos'] - c0, ev[16100]['pos'] - c0, rendered_at(16100) - h0, ev[16250]['pos'] - p1))
        a, b = ev[6250], ev[6400]
        check(ev[6200]['slip'] == 1 and a['rev'] == 1 and a['slipping'] == 1 and near(rate(6250, 6350), -1) and ev[6350]['slipping'] == 1 and b['rev'] == 0
              and b['slipping'] == 0 and b['pos'] == a['pos'] + rendered_at(6400) - rendered_at(6250) and ev[6450]['slip'] == 0,
              'with SLIP on (its button): REV pressed slips backwards (x%.4f), pressed again it lands where the track would have been, %d (%d + %d frames); SLIP off again'
              % (rate(6250, 6350), b['pos'], a['pos'], rendered_at(6400) - rendered_at(6250)))
        L = {t: ev[t]['lout'] - ev[t]['lin'] for t in ev}
        loops = [(7500, 2 * BEAT), (7800, 4 * BEAT), (8000, 8 * BEAT), (8200, 16 * BEAT), (8500, BEAT // 8), (8700, BEAT // 4), (8900, BEAT // 2), (9100, BEAT)]
        check(all(ev[t]['loop'] == 1 and L[t] == n and ev[t]['lin'] in beats for t, n in loops),
              'AUTO LOOP 2, 4, 8, 16 and with SHIFT 1/8, 1/4, 1/2, 1: a loop of exactly that many beats (%s frames), each in-point a beat of the grid (quantize on)'
              % ', '.join('%d' % L[t] for t, _ in loops))
        check(ev[7700]['loop'] == 0 and ev[8400]['loop'] == 0 and ev[8000]['loop'] == 1, 'the same AUTO LOOP button again exits its loop (2, 16); another one (8 after 4) sets its own')
        check(L[9300] == BEAT // 2 and L[9500] == BEAT and ev[9300]['lin'] == ev[9100]['lin'] and ev[9800]['loop'] == 0,
              'SHIFT+LOOP IN halves the 1-beat loop (%d), SHIFT+LOOP OUT doubles it back (%d); RELOOP exits it' % (L[9300], L[9500]))
        a, b = ev[10000], ev[11000]
        check(ev[9800]['slip'] == 0 and a['loop'] == 1 and a['slip'] == 1 and a['slipping'] == 1 and L[10000] == 4 * BEAT and a['lin'] in beats
              and b['loop'] == 0 and b['slip'] == 0 and b['pos'] == a['pos'] + rendered_at(11000) - rendered_at(10000),
              'LOOP ROLL (SHIFT+RELOOP) held 1 s: a 4-beat loop (the BEAT LOOP size) with slip turned on; let go, the loop ends at %d, where the track would '
              'have been (%d + %d frames), slip off again' % (b['pos'], a['pos'], rendered_at(11000) - rendered_at(10000)))
    except KeyError as e:
        check(False, 'the trace has no line for event %s' % e)
    check(ev.get(6500, {}).get('sync') == 1 and 'toast: SYNC: NO PLAYER ON THE LINK' in lines.get(6500, []) and ev.get(6900, {}).get('sync') == 1
          and sum(l.startswith('toast: SYNC') for l in log) == 1, 'SHIFT+SEARCH back is SYNC (on, no other player), once: not again when SHIFT came while SEARCH back was held')
    check(ev.get(7200, {}).get('master') == 1 and 'toast: MASTER' in lines.get(7200, []), 'SHIFT+SEARCH forward is MASTER')
    check(sett.get('elapsed') == '0' and sett.get('wave') == '1' and sett.get('quantize') == '0' and sett.get('auto_cue') == '0' and sett.get('range') == '2'
          and sett.get('vinyl') == '0' and 'toast: AUTO CUE OFF' in lines.get(11800, []) and 'toast: TEMPO RANGE ±16%' in lines.get(12000, []),
          'SHIFT+TRACK SEARCH back TIME, SHIFT+REV WAVE, SHIFT+VINYL QUANTIZE, SHIFT+KEYLOCK AUTO CUE (toast AUTO CUE OFF), SHIFT+PITCH BEND - RANGE (toast TEMPO RANGE ±16%%, test player C), VINYL: '
          'the settings file has elapsed=%s wave=%s quantize=%s auto_cue=%s range=%s vinyl=%s' % tuple(sett.get(k) for k in ('elapsed', 'wave', 'quantize', 'auto_cue', 'range', 'vinyl')))
    l13, l139, l141, l15 = (lines.get(t, []) for t in (13700, 13900, 14100, 15000))
    check("track search: to the track's start" in l13 and ev.get(13700, {}).get('pos') == 9185 and ev.get(13700, {}).get('playing') == 1,
          'TRACK SEARCH back more than 3 s into track A: its start, frame 9185 (its auto cue), playing on')
    # (a title a pass of the main loop: the search is over 0.6 s after its key, and the back key of 14,100 ms waits for that)
    walk = l139 + l141 + l15
    over = next((i for i, l in enumerate(walk) if l == 'toast: 50 TRACKS IN A ROW CANNOT BE PLAYED'), 0)
    check(any(l.startswith("track search: next '" + V['580.prefix']) for l in l139) and sum(l.startswith("track search: next '") for l in walk[:over]) == 50
          and not any(l.startswith(('loaded ', 'sim: LOADING')) for l in walk[:over]) and ev.get(14100, {}).get('playing') == 1 and ev.get(14100, {}).get('pos', 0) > ev.get(13900, {}).get('pos', 0) > 9185,
          'TRACK SEARCH forward: the next title of the list track A came from (all tracks by title, row 580), an .m4a: passed over, and the 49 after it that this stick does not have; said, and track A plays on')
    check("track search: previous '%s'" % V['683.title'] in walk[over:] and any(l.startswith('loaded ') and V['683.file'] in l for l in walk[over:])
          and "track search: previous '%s'" % V['683.title'] not in walk[:over], 'TRACK SEARCH back within 3 s of the start, pressed meanwhile: then the title before (row 683), loaded as the browser loads one')
    check("track search: next '%s'" % V['A.title'] in l15 and any(l.startswith('loaded ') and V['A.file'] in l and ', 1 cues' in l for l in l15) and ev.get(15000, {}).get('playing') == 1,
          'TRACK SEARCH forward from it: track A again, playing on, with one cue left (SHIFT+HOT CUE 1 deleted hot cue A, as before)')
    l175 = lines.get(17500, [])
    check("track search: next '%s'" % V['523.title'] in l175 and any(l.startswith('loaded ') and V['523.file'] in l for l in l175)
          and "track search: next '%s'" % V['524.title'] in lines.get(17700, []) and not any(V['404.prefix'] in l for l in log),
          "from a playlist (id 6), the browser gone up to the playlist list: TRACK SEARCH forward takes the playlist's next (row 523), not the "
          "title list's (row 404), and from the track it loaded the playlist's next again (row 524)")
    # (until release A64 that load was tried, and left the deck empty: FINDINGS Addendum 102 §5; it is passed over: Addendum 105 §8g)
    rest, stays = lines.get(17700, []) + lines['end'], ev.get(17500) is not None and ev.get(17700) == ev.get(17500)
    check(stays and sum(l.startswith("track search: next '") for l in rest) > 1 and not any(l.startswith(('loaded ', 'sim: LOADING')) for l in rest),
          "row 524's file is not on this stick: passed over for the ones after it, nothing is unloaded for it, and the track of row 523 stays where it stands")
    check(ev.get(15500, {}).get('playing') == 0 and ev.get(15500, {}).get('pos') == ev.get(15500, {}).get('cue'), 'CUE while playing: back to the cue, paused')
    check('toast: NO PLAYER ON THE LINK PORT' in lines.get(13500, []) and not any('LINK LOST' in l for l in log) and ev.get(13550, {}).get('playing') == 1,
          '(test player 6i, DECISIONS Q274) LINK with no other player on the network: NO PLAYER ON THE LINK PORT; USB back to the own stick (the playlist below is its); track A plays on through both')
    flips = [i for i, l in enumerate(log) if 'hot cue bank: the buttons now drive' in l]
    at17 = [i for i, l in enumerate(log) if l.startswith('sim: ev 17000 ')]
    check(len(flips) == 1 and 'E-H' in log[flips[0]] and at17 and flips[0] < at17[0] and not any(l.startswith('sim: ev 16800 ') for l in log[flips[0]:]),
          'the hot cue bank: SHIFT held with a button (one without a function among them) never flips it; a bare SHIFT tap does, once')
    check('sim: 1 cue write(s), 0 error(s)' in log and not any('unknown event' in l for l in log), 'one cue write (the deleted hot cue), no event the sim did not know')
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())
