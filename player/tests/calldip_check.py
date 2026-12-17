#!/usr/bin/env python3
"""calldip_check.py LOG RAW SCRIPT — CUE/LOOP CALL and the loop-repeat dip through the player (test player 6h; DECISIONS Q251, Q252, W59;
FINDINGS Addendum 91 §1, §2; src/mdj_deck.h's mdj_mem_call and mdj_dip_*), against the CDJ-2000NXS2's own program as measured in its
emulator (work/cdj_pause/CALL.md and LOOP.md, outside the tree: their rule tables; numbers only here).

The session tests/testdata/sim_calldip.txt on pause_check.py's 44.1 kHz ramp (--make DIR: DIR/p44.wav, whose frames name themselves: left
(frame & 0xffff) - 32768, right frame >> 16), --unit 0x0d, MDJ_SIM_TRACE=1: its log, its raw output (--sim RAW) and the script (an event acts
from the first 512-frame block whose start is at or past its time). S(x) = 3x^2 - 2x^3. Checks, each at the output frame its event acts from:
  LOOP OUT through the panel (2:1065), the playhead at the end: at once the last frame out held and faded over 43 frames by 1 - S((k+1)/44),
    2 zero frames, the loop from in + 33 faded in by S((i+1)/44); then every pass exactly out - in long, its last 44 frames by S(j/44), the
    last an exact zero, the next pass's first 43 by S((i+1)/44), the rest bit for bit, up to EXIT (RELOOP while looping)
  MEM stores the loop and, after CUE in pause, the cue (the trace: the cue point)
  CALL back while playing: exact zero from its block on (no fade), standing on the memory cue (the trace: playing 0, the position and the
    cue point there); PLAY: the track from it at once, bit for bit
  CALL back standing on it: the stored loop's in-point, silent, the loop armed, the cue point moved there; PLAY: the loop at once from its
    in-point (no fade-in), repeating with the dip; a back cue during it: its 16-frame fade, silence on the in-point, the loop still armed;
    PLAY: the loop again from its in-point
  CALL back during loop playback, the playhead in the loop's second half: LOOP 1/2X with the CDJ's jump (the track on for 18 frames by
    S(j/44) from j = 43 down, the last of them held and faded over 87 frames by 1 - S((k+1)/88), 10 zero frames, the loop from in + 69 faded
    in), the loop half as long; CALL forward: 2X, no jump
calldip_check.py --inphase LOG RAW SCRIPT (release A61; 6h's fresh look, work/tp6h/patches/CHECK2_6H.md, its L-D: the in-phase landing of DECISIONS
Q257 through the player): the session tests/testdata/sim_halveq.txt, QUANTIZE on, the synthetic ANLZ's 128 BPM grid. Checks:
  LOOP IN and OUT through the panel: the loop on the grid, one beat (20,639 frames as the grid has it, within 1 % of 128 BPM's), its end
    ahead of the playhead (no first-repeat jump): the track bit for bit to the end's dip, then whole passes with the dip up to the halving
  CALL back during loop playback, past the half: LOOP 1/2X, the CDJ's jump (18 frames on by S(j/44) from j = 43 down, the last held and faded
    over 87, 10 zeros), the loop from in + (the playhead + 115 - in) mod the new length faded in, bit for bit to the new end's dip, then the
    regular repeat
  the landing in phase: the first frame after the fade-in, as the ramp names it, where a seamless timeline has the track in the loop (the
    place kept as the wrap before 6h kept it), and not in + 69 (the CDJ's without a grid)
Exit 0 and PASSED, else FAILED with what differs."""
import re
import struct
import sys

OUT = 44100
BLOCK = 512


def at_frame(when):
    r = 0
    while r * 1000 // OUT < when:
        r += BLOCK
    return r


def S(x):
    if x <= 0:
        return 0.0
    if x >= 1:
        return 1.0
    return 3 * x * x - 2 * x * x * x


def main(argv):
    inphase = bool(argv) and argv[0] == '--inphase'
    if inphase:
        argv = argv[1:]
    if len(argv) < 3:
        print(__doc__); return 2
    log, raw, script = argv[0], argv[1], argv[2]
    trace = {}
    for ln in open(log, errors='replace'):
        m = re.match(r'sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos (\d+) playing (\d+) loop (\d+) \[(\d+),(\d+)\).* cue (\d+) ', ln)
        if m:
            trace[(int(m.group(1)), m.group(2))] = dict(pos=int(m.group(5)), playing=int(m.group(6)), loop=int(m.group(7)),
                                                         lin=int(m.group(8)), lout=int(m.group(9)), cue=int(m.group(10)))
    data = open(raw, 'rb').read()
    n = len(data) // 4
    fr = struct.unpack('<%dh' % (n * 2), data[:n * 4])

    def val(f):                                    # the ramp's frame f
        return ((f & 0xffff) - 32768, f >> 16)

    def same(i, f, cnt):
        if i + cnt > n or f < 1:
            return False
        for k in range(cnt):
            if (fr[2 * (i + k)], fr[2 * (i + k) + 1]) != val(f + k):
                return False
        return True

    def zero(i):
        return fr[2 * i] == 0 and fr[2 * i + 1] == 0

    def scaled(i, f, g):                           # output frame i: the track's frame f times g (within 2), an exact zero where g is 0
        if g <= 0:
            return zero(i)
        v = val(f)
        return abs(fr[2 * i] - v[0] * g) <= 2 and abs(fr[2 * i + 1] - v[1] * g) <= 2

    def held(i, h, cnt, hl):                       # cnt frames from i: the held frame h faded by 1 - S((k+1)/hl)
        for k in range(cnt):
            g = 1 - S((k + 1) / hl)
            if abs(fr[2 * (i + k)] - h[0] * g) > 1.5 or abs(fr[2 * (i + k) + 1] - h[1] * g) > 1.5:
                return False
        return True

    def pass_ok(i, lin, length, fin, cut=None):    # a pass of the loop [lin, lin+length) from output frame i (cut: only its first frames)
        m = length if cut is None else cut
        if i + m > n:
            return False
        for k in range(m):
            g = 1.0
            j = length - 1 - k
            if j < 44:
                g = S(j / 44)
            if fin and k < 43:
                g *= S((k + 1) / 44)
            if g >= 1:
                if (fr[2 * (i + k)], fr[2 * (i + k) + 1]) != val(lin + k):
                    return False
            elif not scaled(i + k, lin + k, g):
                return False
        return True

    def tr(t, name):
        return trace.get((t, name))

    fails = []
    results = []

    def check(ok, what):
        results.append(('ok   ' if ok else 'FAIL ') + what)
        if not ok:
            fails.append(what)

    if inphase:
        return inphase_checks(tr, check, results, fails, fr, n, val, same, zero, scaled, held, pass_ok)

    # LOOP OUT at 1200: the first repeat's jump, then regular passes up to EXIT at 2200
    t0 = tr(1200, 'LADDER')
    a = at_frame(1200)
    if t0 and t0['loop']:
        lin, lout = t0['lin'], t0['lout']
        L = lout - lin
        h = (fr[2 * (a - 1)], fr[2 * (a - 1) + 1])
        ok = held(a, h, 43, 44) and zero(a + 43) and zero(a + 44)
        ok = ok and all(scaled(a + 45 + i, lin + 33 + i, S((i + 1) / 44)) for i in range(43)) and same(a + 88, lin + 76, L - 76 - 44)
        b = a + 45 + (L - 33)
        e = at_frame(2200)
        np = 0
        while b + L <= e and pass_ok(b, lin, L, True):
            b += L
            np += 1
        check(L >= 4096 and h == val(lout - 1) and ok and np >= 2,
              'LOOP OUT through the panel at the playhead: the loop [%d, %d) (%d frames); at once its last frame out %s held and faded over 43 frames by '
              '1 - S((k+1)/44), 2 zero frames, the loop from in + 33 faded in; then %d whole passes, each %d frames, its last 44 frames by S(j/44) (the '
              'last an exact zero), the next one\'s first 43 by S((i+1)/44), the rest bit for bit (LOOP.md\'s rule)' % (lin, lout, L, h, np, L))
    else:
        check(False, 'LOOP OUT through the panel: no loop in the trace at 1200')
        lin = lout = L = None
    # the memory points: the loop (2000) and the cue (3700)
    m1, c3 = tr(2000, 'MEM'), tr(3700, 'MEM')
    P3 = c3['cue'] if c3 else None
    check(m1 is not None and c3 is not None and lin is not None and P3 > lout,
          'MEM stored the loop (at 2000) and, after CUE in pause, its cue %s (at 3700)' % P3)
    # CALL back while playing at 5000
    c5 = tr(5000, 'CALL')
    a = at_frame(5000)
    e = at_frame(5300)
    check(c5 is not None and c5['playing'] == 0 and c5['pos'] == P3 and c5['cue'] == P3 and not zero(a - 1) and all(zero(i) for i in range(a, e)),
          'CALL back while playing: the last frame out the track\'s (%s), exact zero from the CALL\'s block on (%d frames: no fade), standing on the memory cue (%s), '
          'the cue point there, not playing' % ((fr[2 * (a - 1)], fr[2 * (a - 1) + 1]), e - a, c5 and c5['pos']))
    a = e
    e = at_frame(5800)
    check(P3 is not None and same(a, P3, e - a), 'PLAY: the track from the called point at once, bit for bit (%d frames)' % (e - a))
    # CALL back standing on it at 6000: the loop's in-point, armed, the cue moved
    c6 = tr(6000, 'CALL')
    a6 = at_frame(5800) + 16
    e = at_frame(6500)
    check(c6 is not None and lin is not None and c6['pos'] == lin and c6['cue'] == lin and c6['loop'] == 1 and c6['lin'] == lin and c6['lout'] == lout
          and c6['playing'] == 0 and all(zero(i) for i in range(a6, e)),
          'CALL back standing on the memory cue: the stored loop\'s in-point (%s), silent, the loop armed [%s, %s), the cue point moved there (%s)'
          % (c6 and c6['pos'], c6 and c6['lin'], c6 and c6['lout'], c6 and c6['cue']))
    # PLAY at 6500: the loop at once, its first pass from the in-point (no fade-in), then repeats with the dip, up to the back cue at 7500
    a = at_frame(6500)
    e = at_frame(7500)
    ok = lin is not None and pass_ok(a, lin, L, False)
    b = a + (L if L else 0)
    np = 0
    while ok and b + L <= e and pass_ok(b, lin, L, True):
        b += L
        np += 1
    check(ok and np >= 2, 'PLAY: the loop at once from its in-point (no fade-in), then %d whole passes with the dip at each repeat' % np)
    # the back cue at 7500: fade, silence on the in-point, the loop armed
    c7 = tr(7550, 'CUE_UP')
    a = at_frame(7500)
    e = at_frame(8000)
    h = (fr[2 * (a - 1)], fr[2 * (a - 1) + 1])
    fade = all((fr[2 * (a + j - 1)], fr[2 * (a + j - 1) + 1]) == ((h[0] * (32768 - 384 * j * j + 16 * j * j * j)) >> 15, (h[1] * (32768 - 384 * j * j + 16 * j * j * j)) >> 15)
               for j in range(1, 16))
    check(c7 is not None and c7['pos'] == lin and c7['loop'] == 1 and fade and all(zero(i) for i in range(a + 15, e)),
          'a back cue during the loop: its 16-frame fade, silence on the in-point (%s), the loop still armed (%s)' % (c7 and c7['pos'], c7 and c7['loop']))
    # PLAY at 8000: the loop again from its in-point
    a = at_frame(8000)
    e = at_frame(8350)
    check(lin is not None and pass_ok(a, lin, L, False, cut=min(L, e - a)), 'PLAY: the loop again from its in-point, bit for bit to its dip')
    # CALL back during loop playback at 8350: LOOP 1/2X with the jump
    c8 = tr(8350, 'CALL')
    a = at_frame(8350)
    played = a - at_frame(8000)
    ph = played % L if L else 0
    half = L // 2 if L else 0
    pre = lin is not None and all(scaled(a + k, lin + ph + k, S((43 - k) / 44)) for k in range(18))   # (6h's check, L3) the CDJ's pre-fade
    h = (fr[2 * (a + 17)], fr[2 * (a + 17) + 1])
    b = a + 18
    ok = c8 is not None and c8['loop'] == 1 and c8['lout'] == lin + half and ph > half and pre and held(b, h, 87, 88) and all(zero(i) for i in range(b + 87, b + 97))
    ok = ok and all(scaled(b + 97 + i, lin + 69 + i, S((i + 1) / 44)) for i in range(43)) and same(b + 140, lin + 112, half - 112 - 44)
    check(ok, 'CALL back during loop playback (the playhead at in + %d, past the half): LOOP 1/2X, out %s, the track on for 18 frames by S(j/44) from j = 43, '
              'the last of them %s held and faded over 87 frames, 10 zero frames, the loop from in + 69 faded in, bit for bit to its end\'s dip' % (ph, c8 and c8['lout'], h))
    c9 = tr(8700, 'CALL')
    a = at_frame(8700)
    check(c9 is not None and c9['loop'] == 1 and c9['lout'] == lout and c9['playing'] == 1 and not zero(a),
          'CALL forward during loop playback: LOOP 2X, out back to %s, playing on (no call, no jump)' % (c9 and c9['lout']))
    for r in results:
        print('  ' + r)
    if fails:
        print('FAILED: %d of %d' % (len(fails), len(results)))
        return 1
    print('PASSED: %d checks' % len(results))
    return 0


def inphase_checks(tr, check, results, fails, fr, n, val, same, zero, scaled, held, pass_ok):
    """(release A61, L-D) sim_halveq.txt: a halving's jump with QUANTIZE on and a beat grid, through the player"""
    t1, t2, t3 = tr(1000, 'LADDER'), tr(1200, 'LADDER'), tr(2650, 'CALL')
    lin = lout = L = None
    if t1 and t2 and t2['loop'] and t2['lin'] == t1['lin']:
        lin, lout = t2['lin'], t2['lout']
        L = lout - lin
    a = at_frame(1200)
    e = at_frame(2650)
    ok = L is not None and abs(L - 44100 * 60 / 128) <= 0.01 * 44100 * 60 / 128 and t1['pos'] > lin and lout > t2['pos']
    np = 0
    if ok:
        p2 = t2['pos']
        k = lout - 44 - p2                                              # the first pass: the track bit for bit up to its dip, then the dip
        ok = same(a, p2, k) and all(scaled(a + k + i, lout - 44 + i, S((43 - i) / 44)) for i in range(44))
        b = a + (lout - p2)
        while ok and b + L <= e and pass_ok(b, lin, L, True):
            b += L
            np += 1
    check(ok and np >= 2, 'LOOP IN and OUT through the panel with QUANTIZE on: the loop [%s, %s) (%s frames: one beat of the grid, within 1 %% of 128 BPM\'s), '
          'its end ahead of the playhead: the track bit for bit to its dip, then %d whole passes, each with the dip' % (lin, lout, L, np))
    ok = t3 is not None and lin is not None and t3['loop'] == 1 and t3['lin'] == lin and t3['lout'] == lin + L // 2 and t3['playing'] == 1
    half = L // 2 if L else 1
    p = t3['pos'] if t3 else 0
    a = at_frame(2650)
    land = lin + (p + 115 - lin) % half if ok else 0
    ok = ok and p - lin > half and same(a - 1, p - 1, 1) and all(scaled(a + k, p + k, S((43 - k) / 44)) for k in range(18))
    h = (fr[2 * (a + 17)], fr[2 * (a + 17) + 1])
    ok = ok and held(a + 18, h, 87, 88) and all(zero(i) for i in range(a + 105, a + 115))
    ok = ok and all(scaled(a + 115 + i, land + i, S((i + 1) / 44)) for i in range(43)) and same(a + 158, land + 43, lin + half - 44 - land - 43)
    r = a + 115 + (lin + half - land)
    ok = ok and pass_ok(r, lin, half, True)
    check(ok, 'CALL back during loop playback (the playhead at in + %d, past the half): LOOP 1/2X, out %s, the track on for 18 frames by S(j/44) from j = 43, '
              'the last of them %s held and faded over 87 frames, 10 zero frames, the loop from in + %d faded in (in phase: in + (the playhead + 115 - in) '
              'mod %d), bit for bit to its end\'s dip, then the regular repeat' % (p - lin, t3 and t3['lout'], h, land - lin, half))
    s1 = ((fr[2 * (a + 158)] + 32768) & 0xffff) | ((fr[2 * (a + 158) + 1] & 0xffff) << 16) if a + 158 < n else 0
    m1 = p + 158
    check(t3 is not None and s1 >= lin and (s1 - lin) % half == (m1 - lin) % half and land != lin + 69,
          'the landing in phase: the first frame after the fade-in is the track\'s %d (as the ramp names it), in + %d, where a seamless timeline has '
          'the track in the loop (in + %d mod %d), not in + 69 (the CDJ\'s without a grid)' % (s1, s1 - lin if s1 else 0, (m1 - lin) % half, half))
    for x in results:
        print('  ' + x)
    if fails:
        print('FAILED: %d of %d' % (len(fails), len(results)))
        return 1
    print('PASSED: %d checks' % len(results))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
