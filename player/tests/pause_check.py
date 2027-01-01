#!/usr/bin/env python3
"""pause_check.py --make DIR | LOG RAW SCRIPT [--48 | --load on|off] — the CDJ's audible pause through the player (test player 6g; DECISIONS Q226, Q241,
Q243-Q245, W59; FINDINGS Addendum 90 §1; src/dj/mdj_deck.h's mdj_stut_*), against the CDJ-2000NXS2's own rule as measured in its emulator and
read in its code (work/cdj_pause/REPORT.md's table, CODE_CHECK.md: outside the tree; their numbers only here).

--make DIR  writes DIR/p44.wav and DIR/p48.wav: 30 s of 16-bit stereo at 44.1 and 48 kHz, a ramp that names its frames (left
            (frame & 0xffff) - 32768, right frame >> 16: never a zero frame from frame 65536 on, the session's whole span; p48.wav's frame f
            named f + 20000, so that its slices cross no wrap of the left channel)
LOG RAW SCRIPT
            the log (MDJ_SIM_TRACE=1, --unit 0x0d, the track DIR/p44.wav with the synthetic analysis), the raw output (--sim RAW) and
            tests/testdata/sim_pause.txt (its events' times: an event acts from the first 512-frame block whose start is at or past its
            time). Checks, each at the output frame the event acts from:
              PAUSE at P (the trace's position): exactly 908 frames of zero (the CDJ's mean: its 1176 less its cut's mean 268 past the point),
                then the track's frames [P - 7644, P) (13 CD frames, 173.3 ms) bit for bit, pass after pass back to back up to the next event
                (hard seams: the frame after P - 1 is P - 7644; unity gain: bit for bit), at least ten whole passes;
              PLAY while looping: 12 frames of zero, then the track from P bit for bit;
              CUE in pause while looping: the last frame out held and faded over 15 frames by 1 - (3t^2 - 2t^3), t = k/16 (to the integer:
                32768 - 384k^2 + 16k^3 in Q15), then silence while CUE is held, the cue at P, no preview (since 6g's fix round, DECISIONS
                Q248: the CDJ sets the cue and goes silent, held or not); its release: nothing, silence up to the next event (standing on
                the cue point);
              SEARCH forward tapped there: the loop at once (no zero first) from P less 7644, P unchanged (6g's fix round, DECISIONS Q249:
                the CDJ's manual's step 1; it moved P 294 frames before);
              the jog, 384 counts (a tenth of a turn at 1.8 s a turn, 7939 frames): P 27 half-frame steps on, the running pass playing on to
                it, then passes of the new slice;
              VINYL pressed while looping: zero from its block on up to the next event; pressed again (CDJ mode, still paused): 1300 frames
                of zero (6g's fix round: the CDJ's 6 ms blip and 23.5 ms of zero as silence, MORE.md §4; 908 before), then the loop from P
                less 7644;
              the tempo +9 % while paused: a pass every 7644 / 1.09 output frames (within 0.6 on average), each from P less the slice;
              PLAY: 12 frames of zero, then the track from P; a back cue: the last frame played faded out, then silence on the cue point;
              (6g's fix round) on the cue point a JOG of 384 counts and a PUSH of a turn in 0.2 s through the 1 ms reader: ignored, silent,
                P unchanged (DECISIONS Q249, MORE.md §1); CUE held there: the preview from the cue at once, bit for bit; let go: its last
                frame faded, silence; a SEARCH tap there: the loop at once, P unchanged; then a PUSH of a turn in 0.2 s (9x): P 270
                half-frame steps on, every frame a copy of the track's with no seam but +1, a jump of 40 blocks (+11761) or a new pass
                from the final P less 7644, at least 3 jumps; the push over, it plays on to P within 60 blocks and loops [P - 7644, P)
                (MORE.md §2)
            --48: the same session on DIR/p48.wav: 908 frames of zero at each pause, then a pass every 7644 output frames (13/75 s of the
            track: 8320 of its frames; within 1), every frame read inside [P - 8320, P] (within the interpolator's few frames on the ramp);
            PLAY: 12 frames of zero, then the track from P
--load on|off (test player 6g's second fix round: its fresh check's L1; DECISIONS Q244, Q249; since test player 6h Q253): the state a load
            leaves by AUTO CUE, on DIR/p44.wav. on (tests/testdata/sim_pause_load.txt, the settings' default): the load stands on the cue
            AUTO CUE placed (its log line), silent; a JOG of 384 counts there ignored, P unchanged, silent; a SEARCH tap there: P unchanged
            (the loop from the cue: before the track's start here, zero), silent to the end. off (tests/testdata/sim_pause_loadoff.txt,
            --settings with auto_cue=0; test player 6h: work/cdj_pause/REPORT.md "Loads", CODE_CHECK.md §5): no cue placed (no such line);
            the load onto the empty deck (the session's --track) plays at once, the track from its start bit for bit (its line), as the
            CDJ; PAUSE: 908 frames of zero, then the stutter; the ramp loaded again onto the paused deck: paused where the load left it
            (frame 1), and silent from the load to the next action (the slice before the track's start, Q244: 6g's fresh look's L-c);
            the JOG moves P 27 half-frame steps and the loop follows (whole passes of [P - 7644, P)); a SEARCH tap moves P a step (294
            frames), the loop there; CUE while paused: the cue set at P, the last frame out faded over 15 frames, silence while held, no
            preview; let go: silence; the ramp loaded onto the deck standing on that cue point: playing at once, the track from its start
            bit for bit (its line), as the CDJ
Exit 0 and PASSED, else FAILED with what differs."""
import re
import struct
import sys

OUT = 44100
BLOCK = 512
L44 = 7644


OFF48 = 20000                       # p48.wav names frame f as f + OFF48: the session's slices there cross no wrap of the left channel's 16 bits


def make(d):
    for rate in (44100, 48000):
        n = rate * 30
        off = OFF48 if rate == 48000 else 0
        with open('%s/p%d.wav' % (d, rate // 1000), 'wb') as f:
            f.write(b'RIFF' + struct.pack('<I', 36 + n * 4) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, rate, rate * 4, 4, 16))
            f.write(b'data' + struct.pack('<I', n * 4))
            buf = bytearray()
            for i in range(n):
                v = i + off
                buf += struct.pack('<hh', (v & 0xffff) - 32768, v >> 16)
                if len(buf) >= 1 << 20:
                    f.write(buf); buf = bytearray()
            f.write(buf)
    print('PASSED: wrote p44.wav and p48.wav')
    return 0


def at_frame(when):
    """the output frame an event at `when` ms acts from: the first block start R with R * 1000 // 44100 >= when"""
    r = 0
    while r * 1000 // OUT < when:
        r += BLOCK
    return r


def main(argv):
    if len(argv) >= 2 and argv[0] == '--make':
        return make(argv[1])
    if len(argv) < 3:
        print(__doc__); return 2
    log, raw, script = argv[0], argv[1], argv[2]
    r48 = '--48' in argv
    load = argv[argv.index('--load') + 1] if '--load' in argv and argv.index('--load') + 1 < len(argv) else None
    if '--load' in argv and load not in ('on', 'off'):
        print(__doc__); return 2
    cues = {}
    autocue = False
    for ln in open(log, errors='replace'):
        m = re.match(r'sim: ev (\d+) (\S+) .* cue (\d+) ', ln)
        if m:
            cues[(int(m.group(1)), m.group(2))] = int(m.group(3))
        if ln.startswith('auto cue: '):
            autocue = True
    events = []
    for ln in open(script):
        ln = ln.split('#')[0].split()
        if len(ln) >= 2 and ln[0].isdigit():
            events.append((int(ln[0]), ln[1]))
    trace = []
    for ln in open(log, errors='replace'):
        m = re.match(r'sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos (\d+) playing (\d+)', ln)
        if m:
            trace.append((int(m.group(1)), m.group(2), int(m.group(5)), int(m.group(6))))
    data = open(raw, 'rb').read()
    n = len(data) // 4
    fr = struct.unpack('<%dh' % (n * 2), data[:n * 4])

    off = OFF48 if r48 else 0

    def pos(i):
        return fr[2 * i + 1] * 65536 + fr[2 * i] + 32768 - off

    def zero(i):
        return fr[2 * i] == 0 and fr[2 * i + 1] == 0

    def zrun(i, lim=None):
        k = 0
        lim = n if lim is None else min(lim, n)
        while i + k < lim and zero(i + k):
            k += 1
        return k

    def same(i, src, cnt):
        """output frames [i, i+cnt) are the track's [src, src+cnt), bit for bit"""
        if i + cnt > n or src < 1:
            return False
        for k in range(cnt):
            if pos(i + k) != src + k:
                return False
        return True

    def passes(i, p, length, lim):
        k = 0
        while i + length <= lim and same(i, p - length, length):
            i += length; k += 1
        return k, i

    def faded(i, held):
        for k in range(1, 16):
            g = 32768 - 384 * k * k + 16 * k * k * k
            w = (int(held[0] * g) >> 15, int(held[1] * g) >> 15)
            if (fr[2 * (i + k - 1)], fr[2 * (i + k - 1) + 1]) != w:
                return False
        return True

    fails = []
    results = []

    def check(ok, what):
        results.append(('ok   ' if ok else 'FAIL ') + what)
        if not ok:
            fails.append(what)

    ev = {}
    for t, name, p, pl in trace:
        ev.setdefault((t, name), []).append((p, pl))
    times = [t for t, _ in events]

    def nxt(t):
        later = [u for u in times if u > t]
        return at_frame(later[0]) if later else n

    def tpos(t, name):
        v = ev.get((t, name))
        return v[-1][0] if v else None

    if load == 'on':
        P0 = tpos(100, 'TRACE'); c = cues.get((100, 'TRACE')); a = at_frame(300); b = at_frame(1300)
        check(autocue and P0 is not None and tpos(300, 'JOG') == P0 and tpos(1300, 'LADDER') is not None and zrun(0, b) == b,
              'AUTO CUE on (the settings\' default): the load stands on the cue AUTO CUE placed (its line: %s; P %s, the cue %s), silent; a JOG of 384 counts there '
              'ignored: P unchanged (%s), silent (%d frames from the start; DECISIONS Q249)' % ('said' if autocue else 'NOT said', P0, c, tpos(300, 'JOG'), b))
        P1 = tpos(1300, 'LADDER')
        check(P1 == P0 and zrun(b) == n - b, 'a SEARCH tap there: P unchanged (%s), the loop from the cue (before the track\'s start here: zero), CUE and its release '
              'after it: silence to the end (%d frames)' % (P1, n - b))
    elif load == 'off':
        said = [ln.strip() for ln in open(log, errors='replace') if ln.startswith('load: AUTO CUE off, the deck was ')]
        def tpl(t, name):
            v = ev.get((t, name))
            return v[-1][1] if v else None
        e1 = at_frame(1000)
        check(not autocue and tpl(100, 'TRACE') == 1 and same(0, 1, e1) and len(said) == 2 and said[0].startswith('load: AUTO CUE off, the deck was empty: playing at once'),
              'AUTO CUE off (--settings auto_cue=0), the load onto the empty deck (the session\'s --track): no cue placed (no AUTO CUE line), playing at once (its line), '
              'the track from its start (frame 1) bit for bit up to the PAUSE (%d frames; DECISIONS Q253: as the CDJ)' % e1)
        P = tpos(1000, 'PLAY'); z = zrun(e1); k = passes(e1 + z, P, L44, at_frame(2000))[0] if P is not None and P > L44 else 0
        check(P is not None and tpl(1000, 'PLAY') == 0 and z == 908 and k >= 3, 'PAUSE at %s: %d frames of zero, then %d whole passes of [P - 7644, P)' % (P, z, k))
        l2 = at_frame(2000); j3 = at_frame(3000)
        check(tpos(2100, 'TRACE') == 1 and tpl(2100, 'TRACE') == 0 and zrun(l2, j3) == j3 - l2,
              'the ramp loaded again onto the paused deck: paused where the load left it (P %s, not playing), silent from the load to the JOG (%d frames: the slice before the '
              'track\'s start, DECISIONS Q244; 6g\'s fresh look\'s L-c)' % (tpos(2100, 'TRACE'), j3 - l2))
        P0 = tpos(2100, 'TRACE'); a = j3; b = at_frame(4000); P1 = tpos(3000, 'JOG')
        st = next((i for i in range(a, b) if same(i, P1 - L44, L44)), None) if P1 is not None and P1 > L44 else None
        k1 = passes(st, P1, L44, b)[0] if st is not None else 0
        check(P0 is not None and P1 == P0 + 27 * 294 and k1 >= 3,
              'a JOG of 384 counts: P %s (+27 half-frame steps from %s), the loop at the new P: %d whole passes of [P - 7644, P) (DECISIONS Q244: the CDJ\'s paused state)' % (P1, P0, k1))
        P2 = tpos(4000, 'LADDER'); e = at_frame(5000)
        st = next((i for i in range(b, e) if same(i, P2 - L44, L44)), None) if P2 is not None and P1 is not None else None
        k2 = passes(st, P2, L44, e)[0] if st is not None else 0
        check(P1 is not None and P2 == P1 + 294 and k2 >= 3, 'a SEARCH tap: P a step on (%s: +294, 1/150 s), the loop at the new P: %d whole passes' % (P2, k2))
        a = e; held = (fr[2 * (a - 1)], fr[2 * (a - 1) + 1]); lim = at_frame(5200)
        check(held != (0, 0) and faded(a, held) and zrun(a + 15, lim) == lim - a - 15 and cues.get((5200, 'CUE_UP')) == P2 and tpos(5200, 'CUE_UP') == P2,
              'CUE while paused, held 200 ms: the cue set at P (%s), the last frame out %s faded over 15 frames, then silence while held (%d frames), no preview '
              '(DECISIONS Q248)' % (cues.get((5200, 'CUE_UP')), held, lim - a - 15))
        l6 = at_frame(6000)
        check(zrun(lim, l6) == l6 - lim, 'CUE let go: nothing, silence on the cue point up to the next load (%d frames)' % (l6 - lim))
        check(tpl(6100, 'TRACE') == 1 and same(l6, 1, n - l6) and len(said) == 2 and said[1].startswith('load: AUTO CUE off, the deck was standing on a cue point: playing at once'),
              'the ramp loaded onto the deck standing on that cue point: playing at once (its line), the track from its start bit for bit to the end (%d frames; DECISIONS Q253: as the CDJ)' % (n - l6))
    elif r48:
        for t, want in ((2200, 8), (5200, 3)):
            P = tpos(t, 'PLAY'); a = at_frame(t); z = zrun(a); b = a + z; lim = nxt(t)
            seams = []
            inside = True
            for i in range(b + 1, lim):
                x, y = pos(i), pos(i - 1)
                if x < y - 4000:
                    seams.append(i)
                if not (P - 8320 - 24 <= x <= P + 24):
                    inside = False
            iv = [seams[k + 1] - seams[k] for k in range(len(seams) - 1)]
            check(P is not None and z == 908 and len(iv) >= want and all(7643 <= v <= 7645 for v in iv) and inside,
                  '48 kHz, PAUSE at %s: %d frames of zero, then a pass every %s output frames (7644: 13/75 s, 8320 of the track\'s), every frame read '
                  'inside [P - 8320, P] (within 24: the interpolator on the ramp)' % (P, z, sorted(set(iv))))
        a = at_frame(4200); P = tpos(2200, 'PLAY'); z = zrun(a); sp = 48000 / 44100.0
        check(z == 12 and all(abs(pos(a + 12 + k) - (P + k * sp)) <= 24 for k in range(4000)),
              '48 kHz, PLAY while looping: %d frames of zero, then the track from P (%d), 1.0884 of its frames an output frame (within 24: the interpolator on the ramp)' % (z, P))
    else:
        # PAUSE at 2200
        P1 = tpos(2200, 'PLAY'); a = at_frame(2200); z = zrun(a); k, e = passes(a + z, P1, L44, nxt(2200))
        check(P1 is not None and z == 908 and k >= 10, 'PAUSE at %s: %d frames of zero (908), then %d whole passes of the track\'s frames [P - 7644, P), bit for bit, back to back (hard seams, unity gain)' % (P1, z, k))
        # PLAY at 4200: 12 zeros, then P1 on (the part pass before it: the stutter up to the block)
        a = at_frame(4200); z = zrun(a)
        check(z == 12 and same(a + 12, P1, 20000), 'PLAY while looping: %d frames of zero (12), then the track from P (%s) bit for bit' % (z, P1))
        # PAUSE at 5200
        P2 = tpos(5200, 'PLAY'); a = at_frame(5200); z = zrun(a); k, e = passes(a + z, P2, L44, nxt(5200))
        check(P2 is not None and z == 908 and k >= 4, 'PAUSE again at %s: %d frames of zero, %d whole passes' % (P2, z, k))
        # CUE_DOWN at 6200: the fade of the last frame out, then silence while held (no preview: 6g's fix round, DECISIONS Q248)
        a = at_frame(6200); held = (fr[2 * (a - 1)], fr[2 * (a - 1) + 1]); lim = nxt(6200)
        check(held != (0, 0) and faded(a, held) and zrun(a + 15, lim) == lim - a - 15 and tpos(6400, 'CUE_UP') == P2,
              'CUE in pause while looping, held 200 ms: the last frame out %s held and faded over 15 frames (1 - smoothstep(k/16)), then silence while held (%d frames), the cue at P %s, no preview' % (held, lim - a - 15, P2))
        a = at_frame(6400); lim = nxt(6400)
        check(zrun(a, lim) == lim - a, 'CUE let go: nothing, silence on the cue point (%d frames, up to the next event)' % (lim - a))
        # SEARCH tap at 7400: the loop at once, P unchanged (6g's fix round, DECISIONS Q249)
        a = at_frame(7400); P3 = tpos(7400, 'LADDER'); k, e = passes(a, P3, L44, nxt(7400))
        check(P3 == P2 and not zero(a) and k >= 4, 'SEARCH forward tapped on the cue point: the loop at once (no zero first), P unchanged (%s), %d whole passes' % (P3, k))
        # JOG at 8400: 27 steps; the running pass plays on to the new P, then passes of the new slice
        a = at_frame(8400); P4 = tpos(8400, 'JOG'); lim = nxt(8400); x0 = pos(a); ok = P4 == P3 + 27 * 294
        run_on = P4 - x0 if ok else 0
        ok = ok and same(a, x0, run_on) and passes(a + run_on, P4, L44, lim)[0] >= 4
        check(ok, 'the jog, 384 counts (a tenth of a turn): P %s (+27 half-frame steps), the running pass played on from %d to the new P (%d frames), then whole passes of [P - 7644, P)' % (P4, x0, run_on))
        # VINYL at 9400: zero; CDJ again at 10400: 1300 zeros (6g's fix round; 908 before), then the loop
        a = at_frame(9400); lim = nxt(9400)
        check(zrun(a, lim) == lim - a, 'VINYL pressed while looping: zero from its block on, %d frames' % (lim - a))
        a = at_frame(10400); z = zrun(a); k, e = passes(a + z, P4, L44, nxt(10400))
        check(z == 1300 and k >= 4, 'CDJ mode again while paused: %d frames of zero (1300: 29.5 ms), then the loop from its start, %d whole passes' % (z, k))
        # PITCH 9 at 11400: passes every 7644 / s
        a = at_frame(11400); lim = nxt(11400); seams = []
        for i in range(a + 1, lim):
            if pos(i) < pos(i - 1) - 4000:
                seams.append(i)
        s = (65536 + 65536 * 9 // 100) / 65536.0
        iv = [seams[j + 1] - seams[j] for j in range(len(seams) - 1)]
        mean = sum(iv) / len(iv) if iv else 0
        starts_ok = all(P4 - L44 - 8 <= pos(i) <= P4 - L44 + 9 for i in seams)
        check(len(iv) >= 6 and abs(mean - L44 / s) < 0.6 and starts_ok, 'the tempo +9 %% while paused: %d passes, one every %.2f output frames (7644 / %.4f = %.2f), each from P less the slice (the ramp through the sinc within 8 frames)' % (len(iv), mean, s, L44 / s))
        # PLAY at 13000
        a = at_frame(13000); z = zrun(a)
        check(z == 12 and same(a + 12, P4, 20000), 'PLAY: %d frames of zero, then the track from P (%s) bit for bit' % (z, P4))
        # back cue at 14000
        a = at_frame(14000); held = (fr[2 * (a - 1)], fr[2 * (a - 1) + 1]); lim = nxt(14100)
        check(held != (0, 0) and faded(a, held) and zrun(a + 15, lim) == lim - a - 15 and lim - a - 15 > 40000 and tpos(14100, 'CUE_UP') == P2,
              'a back cue: the last frame played %s faded over 15 frames, then silence on the cue point (%s) up to the next event (%d frames)' % (held, P2, lim - a - 15))
        # (6g's fix round) the jog on the cue point (15100: 384 counts, 15300: a turn in 0.2 s through the reader): ignored
        a = at_frame(15100); lim = nxt(15300)
        check(zrun(a, lim) == lim - a and tpos(15300, 'PUSH') == P2 and tpos(16000, 'CUE_DOWN') == P2,
              'on the cue point, a JOG of 384 counts and a PUSH of a turn in 0.2 s through the 1 ms reader: silent (%d frames), P unchanged (%s, %s; DECISIONS Q249)' % (lim - a, tpos(15300, 'PUSH'), tpos(16000, 'CUE_DOWN')))
        # CUE held on the cue point (16000-16500): the preview from it at once; let go: faded, silence
        a = at_frame(16000); lim = at_frame(16500)
        check(same(a, P2, lim - a), 'CUE held on the cue point: the preview from it (%s) at once, bit for bit from its first frame, %d frames' % (P2, lim - a))
        held = (fr[2 * (lim - 1)], fr[2 * (lim - 1) + 1]); e2 = nxt(16500)
        check(held != (0, 0) and faded(lim, held) and zrun(lim + 15, e2) == e2 - lim - 15, 'its release: the preview\'s last frame %s faded over 15 frames, then silence on the cue point (%d frames)' % (held, e2 - lim - 15))
        # SEARCH tap at 17000 on the cue point: the loop at once, P unchanged
        a = at_frame(17000); P5 = tpos(17000, 'LADDER'); k, e = passes(a, P5, L44, nxt(17000))
        check(P5 == P2 and not zero(a) and k >= 4, 'SEARCH forward tapped on the cue point again: the loop at once, P unchanged (%s), %d whole passes' % (P5, k))
        # the fast jog at 18000: a turn in 0.2 s through the reader (MORE.md §2)
        a = at_frame(18000); P6 = tpos(19000, 'TRACE'); bad = jumps = 0; first = None
        for i in range(a + 1, n):
            x, y = pos(i), pos(i - 1)
            if zero(i):
                bad += 1
            elif x == y + 1:
                pass
            elif x == y + 1 + 40 * 294:
                jumps += 1
            elif x == y + 1 - L44:                     # a new pass: the read point reached P (the P of that moment)
                if first is None and P6 is not None and x == P6 - L44:
                    first = i
            else:
                bad += 1
        push_end = at_frame(18000 + 200)
        tail = first is not None and passes(first, P6, L44, n)[0] == (n - first) // L44 and (n - first) // L44 >= 5
        check(P6 is not None and P6 == P5 + 270 * 294 and not bad and jumps >= 3 and tail and first - push_end <= 61 * 294,
              'a PUSH of a turn in 0.2 s (9x) while looping: P %s (+%s: 270 half-frame steps, 1.8 s), every frame a copy of the track\'s, no seam but +1, '
              '%d jumps of 40 blocks and new passes from P less 7644; it reached the final P %.0f ms after the push (at most 60 blocks: 400) and looped [P - 7644, P) to the end'
              % (P6, None if P6 is None else P6 - P5, jumps, (first - push_end) * 1000.0 / OUT if first is not None else -1))
    for r in results:
        print('  ' + r)
    if fails:
        print('FAILED: %d of %d' % (len(fails), len(results)))
        return 1
    print('PASSED: %d checks' % len(results))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
