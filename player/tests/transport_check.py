#!/usr/bin/env python3
"""transport_check.py — reads the log of tests/testdata/sim_transport.txt as verify.sh runs it (--unit 0x0d, MDJ_SIM_TRACE=1, the
synthetic 128 BPM track) and checks test player 4's deck fixes (FINDINGS Addendum 75):
  - CUE held, PLAY pressed (the DJ review's TRANSPORT-1), by the sim's events: the preview plays on through PLAY and the CUE release,
    1.2 s of play from the cue at 1.3 s; by the panel's buttons: the CUE key down, then in one record PLAY down before CUE up, and
    the deck playing on from the cue, 0.7 s on at 2.3 s;
  - SLIP from a paused deck: a hot cue held 0.5 s on a paused deck with SLIP on, let go: the music goes on from the paused place, as if
    PLAY had been pressed there with the button (release A65, FINDINGS Addendum 107 §3d; 0.7 s on from it at 3.4 s); a hand 1 s on the
    paused platter, still: paused where it was, never slipping (TRANSPORT-5, M3);
  - KEYLOCK pressed twice: "keylock: MASTER TEMPO on", then "... off", in the log; and once more by MT 1 and MT 0, which press it too;
  - the jog on a paused deck (PLATTER-8, TRANSPORT-6): one record of +384 counts (a tenth of the MDJ-900's 3840-count platter turn,
    through the real decode and input handler) moves the paused playhead 7939 frames (0.18 s: 1.8 s a turn), +-1, the deck paused;
    CUE then sets the cue exactly there, and its release goes back to it, paused;
  - AUTO LOOP with QUANTIZE pressed 0.3-0.5 beat before its in-point (TRANSPORT-3, M2): AUTO LOOP 4 is played into — a period later
    the playhead has moved by exactly what was rendered, and at 6.5 s too, inside the loop — and a 1/8 beat loop, shorter than the
    way to its in-point, is kept, played into and looped (where the rendered frames put it, round the loop);
  - KEYLOCK off while playing (PLATTER-6), the landing itself (since Sander's decision of 2026-11-21, DECISIONS Q132, FINDINGS
    Addendum 76 §10, in place of the WSOLA-era bound of 5-70 ms on the clock's lead over the frame heard, which SoundTouch's
    look-ahead, 73.9 ms at the check's 8 s, passed): with MASTER TEMPO on at 0 % the stretcher plays its input frame for frame from
    where it started (its output at 1.0 is the input: keylock_test pins it), so the frame being heard when KEYLOCK goes off is that
    start plus the frames played since, and the clock must land exactly on it; 50 ms before, the clock was 5 ms or more ahead of the
    frame heard (the stretcher's look-ahead: it was in the path); and the sound goes on from it: the frames out from a block before
    MASTER TEMPO on to 50 ms after it went off are the track's frame for frame (SIM_RAW against REF_RAW, the track's sequential
    decode); then it plays on frame for frame. Not pinned here: at 0 % the stretcher's nominal read position is the frame heard, so a
    landing by it passes (keylock_test [4] and deck_test [21] check the exact landing at other tempos);
  test player 5 (FINDINGS Addendum 76), by the panel's buttons:
  - SLIP PAUSE in VINYL mode only (DECISIONS Q116): in CDJ mode (VINYL pressed) with SLIP on, PLAY/PAUSE is a plain pause — not
    slipping, the position and the shadow standing 1 s — and PLAY plays on from there frame for frame; back in VINYL mode PLAY/PAUSE is
    the SLIP PAUSE as before (slipping, the shadow running), and PLAY 0.5 s later lands exactly the frames rendered since the pause on;
  - a loop set on a plain pause slips from PLAY on (DECISIONS Q121): a 1-beat loop set on the paused deck in CDJ mode (no slip, the
    shadow on the paused position for 0.5 s), PLAY (slipping from there), 1.5 s round the loop, LOOP EXIT: exactly the frames rendered
    since the PLAY on;
  - PLAY in phase carries that slip (Addendum 76 §3; this check since §19): CDJ mode, a plain pause, the sim's player 2 (128 BPM, master)
    and SYNC on, a 1-beat loop set on the pause (no slip, the shadow on the paused position for 0.5 s); PLAY: app_sync_start moves the
    playhead into phase, by 0.1 beat or more (the log's "PLAY in phase ... moved" line, exactly one), and the slip that PLAY started moves
    with it (mdj_deck_seek_in_phase: slipping, the shadow on the new position; mdj_deck_seek left it on the paused one), locked in phase
    50 ms later; 1.5 s round the loop, LOOP EXIT: where the track, started in phase, would have been — the frames rendered since the
    PLAY on from the phased position (within 0.01 beat: the sync's tempo corrections), and in phase with player 2 at 14.8 and 14.9 s
    (within 0.01 beat, locked). It pins Build A's reading of Q121 for a synced deck (the track started in phase), which Addendum 76 §3
    put to Sander.
usage: transport_check.py SIM_LOG SIM_RAW REF_RAW   SIM_RAW: the session's audio (the sim's --sim file); REF_RAW: the synthetic track's
  sequential decode (verify.sh's mp3dump, by the same build's libmad: the ARMv5 one decodes with FPM_ARM); prints a line per check;
  exit code = failures"""
import re, sys

SEC, BLOCK = 44100, 512          # the DAC's rate; the sim's render block
BEAT = SEC * 6000 // 12800       # the synthetic track's beat in frames, as the deck takes it (128 BPM: 20671)
PLAYZ = 12                       # (test player 6g) PLAY after the CDJ's pause loop begins with 12 frames of zero (src/dj/mdj_deck_state.h's MDJ_STUT_PLAYZ)

def rendered_at(ms):             # the frames the sim has rendered when it handles an event at ms (whole blocks)
    r = 0
    while r * 1000 // SEC < ms: r += BLOCK
    return r

def looped(start, n, lin, lout):  # where a forward playhead from start is after n frames at 1.0 through the loop [lin, lout)
    p = start + n
    while p >= lout: p -= lout - lin
    return p

def first_diff(raw, ref, at, frm, n):
    """the first of the n frames of raw from output frame `at` that is not ref's frame frm + i (i from 0), as i; -1: all the same;
    n: one of them is missing (a file too short, or not given)"""
    if raw is None or ref is None or at < 0 or frm < 0: return n
    a, b = raw[at * 4:(at + n) * 4], ref[frm * 4:(frm + n) * 4]
    if len(a) != n * 4 or len(b) != n * 4: return n
    if a == b: return -1
    return next(i for i in range(n) if a[i * 4:i * 4 + 4] != b[i * 4:i * 4 + 4])

def main():
    if len(sys.argv) != 4:
        print(__doc__); return 2
    log = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
    def slurp(p):
        try:
            return open(p, 'rb').read()
        except OSError:
            return None
    raw, ref = slurp(sys.argv[2]), slurp(sys.argv[3])
    tr = re.compile(r'sim: ev (\d+) (\S+) .* -> pos (\d+) playing (\d) loop (\d) \[(\d+),(\d+)\) slip (\d) slipping (\d) shadow (\d+) rev (\d) cue (\d+) ')
    sy = re.compile(r' pitch (-?\d+) sync (\d) master (\d) key (-?\d+) bpm (\d+) err (-?\d+) locked (\d) ')   # (the same line: BEAT SYNC's state)
    moved = re.compile(r'sync: PLAY in phase with .*: moved ([-+]\d+\.\d+) beat$')
    ev, at = {}, {}
    for i, l in enumerate(log):
        m = tr.match(l)
        if m:
            g = m.groups(); t = int(g[0])
            ev[t] = dict(name=g[1], pos=int(g[2]), playing=int(g[3]), loop=int(g[4]), lin=int(g[5]), lout=int(g[6]), slip=int(g[7]),
                         slipping=int(g[8]), shadow=int(g[9]), cue=int(g[11])); at[t] = i
            s = sy.search(l)
            if s:
                ev[t].update(sync=int(s.group(2)), master=int(s.group(3)), err=int(s.group(6)), locked=int(s.group(7)))
    fails = 0
    def check(ok, what):
        nonlocal fails
        print(('  ok   ' if ok else '  FAIL ') + what); fails += 0 if ok else 1
    try:
        c1 = ev[100]['cue']
        check(ev[100]['playing'] == 1 and ev[600]['playing'] == 1 and ev[1100]['playing'] == 1 and ev[1300]['playing'] == 1
              and ev[1300]['pos'] >= c1 + rendered_at(1300) - rendered_at(100) - BLOCK,
              'CUE held (100 ms), PLAY (600), CUE let go (1100): playing throughout, at 1.3 s %d frames past the cue %d (%d rendered since the press)'
              % (ev[1300]['pos'] - c1, c1, rendered_at(1300) - rendered_at(100)))
        keys = [l for l in log[at[1500] + 1:at[1600]] if l.startswith('sim: key ')]
        k2100 = [l for l in log[at[1600] + 1:at[2100]] if l.startswith('sim: key ')]
        c2 = ev[1600]['cue']
        check(keys[:1] == ['sim: key CUE down'] and k2100[:2] == ['sim: key PLAY down', 'sim: key CUE up'] and ev[1600]['playing'] == 1
              and ev[2100]['playing'] == 1 and ev[2300]['playing'] == 1 and ev[2300]['pos'] >= c2 + rendered_at(2300) - rendered_at(1600) - BLOCK,
              "the panel: CUE held (its ladder), then PLAY, whose record lets CUE go (%s): playing on from the cue %d, %d frames past it at 2.3 s"
              % ('; '.join(k2100[:3]), c2, ev[2300]['pos'] - c2))
        stood, a = ev[2650]['pos'], ev[2700]['pos']                           # (the second: where hot cue A is, stored at 1 s, on its beat)
        check(ev[2650]['slip'] == 1 and ev[2650]['playing'] == 0 and stood > 5 * SEC and a < 2 * SEC and ev[2700]['slipping'] == 1
              and ev[3200]['slipping'] == 0 and ev[3400]['playing'] == 1 and ev[3400]['pos'] == stood + rendered_at(3400) - rendered_at(2700),
              'SLIP on, paused at 6 s (%d), hot cue A (%d) held 0.5 s and let go: the music goes on from the pause, %d frames on at 3.4 s (%d rendered since the button)'
              % (stood, a, ev[3400]['pos'] - stood, rendered_at(3400) - rendered_at(2700)))
        p = ev[3650]['pos']
        check(ev[3650]['slip'] == 1 and ev[3650]['playing'] == 0 and ev[3700]['slipping'] == 0 and ev[4700]['slipping'] == 0
              and ev[4800]['playing'] == 0 and ev[4800]['pos'] == p and ev[4800]['slipping'] == 0,
              'SLIP on, a plain pause: a hand on the platter 1 s, still, then off: paused at %d (was %d), never slipping' % (ev[4800]['pos'], p))
        p0, p1 = ev[5150]['pos'], ev[5700]['pos']
        check(ev[5150]['playing'] == 0 and ev[5700]['playing'] == 0 and abs((p1 - p0) - 7939) <= 1,
              "the jog on a paused deck, one record of +384 counts (a tenth of the MDJ-900's 3840-count turn): the paused playhead %+d frames "
              "(1.8 s a turn: 7939), still paused" % (p1 - p0))
        check(ev[5750]['cue'] == p1 and ev[5900]['pos'] == p1 and ev[5900]['playing'] == 0,
              'CUE then: the cue there (%d, the playhead %d), its release back to it, paused' % (ev[5750]['cue'], p1))
        pr, li, lo = ev[6100]['pos'], ev[6100]['lin'], ev[6100]['lout']
        r1, r2 = rendered_at(6150) - rendered_at(6100), rendered_at(6500) - rendered_at(6100)
        check(ev[6100]['loop'] == 1 and lo - li == 4 * BEAT and 3 * BEAT // 10 <= li - pr <= BEAT // 2 and ev[6150]['loop'] == 1
              and ev[6150]['pos'] == pr + r1 and ev[6500]['loop'] == 1 and ev[6500]['pos'] == looped(pr, r2, li, lo) and li <= ev[6500]['pos'] < lo,
              'AUTO LOOP 4 pressed %.2f beat before its in-point (QUANTIZE on): played on, %+d frames a period later (not to the in-point, %+d), '
              'and into the loop frame for frame (%d at 6.5 s, the loop %d..%d)' % ((li - pr) / BEAT, ev[6150]['pos'] - pr, li - pr, ev[6500]['pos'], li, lo))
        ps, si, so = ev[6650]['pos'], ev[6650]['lin'], ev[6650]['lout']
        r3, r4 = rendered_at(6700) - rendered_at(6650), rendered_at(6900) - rendered_at(6650)
        check(ev[6650]['loop'] == 1 and so - si == BEAT // 8 and si - ps > so - si and ev[6700]['loop'] == 1 and ev[6700]['pos'] == ps + r3
              and ev[6900]['loop'] == 1 and ev[6900]['pos'] == looped(ps, r4, si, so) and si <= ev[6900]['pos'] < so,
              'a 1/8 beat loop (%d frames) pressed %.2f beat before its in-point: kept (not taken for a relocation), played into and looped '
              '(%d at 6.9 s, the loop %d..%d)' % (so - si, (si - ps) / BEAT, ev[6900]['pos'], si, so))
        # KEYLOCK off while playing: the landing itself (DECISIONS Q132). MASTER TEMPO went on at 7 s at 0 %: the stretcher started
        # afresh at the clock, ev[7000]'s position, and at tempo 1.0 it plays its input frame for frame (keylock_test pins that output),
        # so at 8.05 s the frame being heard is that start plus the frames played since. lead: how far the clock was ahead of the frame
        # heard at 8 s, the stretcher's look-ahead (what the WSOLA-era check bounded, 5-70 ms, as "given back"): the stretcher was in the path
        p0, r0, r1, r2 = ev[7000]['pos'], rendered_at(7000), rendered_at(8050), rendered_at(8100)
        heard = p0 + r1 - r0
        lead = ev[8000]['pos'] - (p0 + rendered_at(8000) - r0)
        snd = first_diff(raw, ref, r0 - BLOCK, p0 - BLOCK, r2 - r0 + BLOCK)   # the sound: a block before MASTER TEMPO on, to 8.1 s
        check(ev[7000]['name'] == 'MT' and ev[8000]['playing'] == 1 and ev[8050]['playing'] == 1 and ev[8050]['pos'] == heard and lead >= 5 * SEC // 1000
              and ev[8100]['pos'] == ev[8050]['pos'] + r2 - r1 and snd < 0,
              'KEYLOCK off while playing (MASTER TEMPO on 1 s, at 0 %%; DECISIONS Q132): the clock lands exactly on the frame being heard, %d (%+d; '
              'the stretcher\'s start %d plus the %d frames it played; at 8 s the clock was %d frames, %.1f ms, ahead of the frame heard, the '
              'stretcher\'s look-ahead); the sound goes on from it: %s; then it plays on frame for frame'
              % (ev[8050]['pos'], ev[8050]['pos'] - heard, p0, r1 - r0, lead, lead * 1000.0 / SEC,
                 'the %d frames out from a block before MASTER TEMPO on to 8.1 s are the track\'s from %d, frame for frame' % (r2 - r0 + BLOCK, p0 - BLOCK)
                 if snd < 0 else 'the audio is not the track\'s from %d: %s' % (p0 - BLOCK, 'missing (no audio or no decode)' if snd >= r2 - r0 + BLOCK
                                                                           else 'output frame %d differs' % (r0 - BLOCK + snd))))
        e0, e1, e2 = ev[8250], ev[9250], ev[9500]
        check(ev[8150]['slip'] == 0 and ev[8200]['slip'] == 1 and e0['playing'] == 0 and e0['slipping'] == 0 and e1['playing'] == 0 and e1['slipping'] == 0
              and e1['pos'] == e0['pos'] and e1['shadow'] == e0['pos'] and e2['playing'] == 1 and e2['pos'] == e0['pos'] + rendered_at(9500) - rendered_at(9300) - PLAYZ,
              'CDJ mode (VINYL pressed), SLIP on, PLAY/PAUSE: a plain pause (not slipping; 1 s later at %d, the shadow at %d), PLAY plays on from there (+%d '
              'frames, %d rendered less the 12 frames of zero the CDJ\'s PLAY begins with after its pause loop: test player 6g; test player 5, DECISIONS Q116)'
              % (e1['pos'], e1['shadow'], e2['pos'] - e0['pos'], rendered_at(9500) - rendered_at(9300)))
        v0, v1, v2 = ev[9600], ev[10100], ev[10150]
        check(v0['playing'] == 0 and v0['slipping'] == 1 and v1['pos'] == v0['pos'] and v1['shadow'] > v0['pos'] and v2['playing'] == 1 and v2['slipping'] == 0
              and v2['pos'] == v0['pos'] + rendered_at(10150) - rendered_at(9600),
              'VINYL mode again, PLAY/PAUSE: the SLIP PAUSE as before (slipping, standing at %d, the shadow on), PLAY 0.5 s later lands %+d frames on (%d rendered)'
              % (v1['pos'], v2['pos'] - v0['pos'], rendered_at(10150) - rendered_at(9600)))
        l0, l1, l2, l3 = ev[10400], ev[10900], ev[10950], ev[12450]
        check(ev[10300]['playing'] == 0 and ev[10300]['slipping'] == 0 and l0['loop'] == 1 and l0['lout'] - l0['lin'] == BEAT and l0['slipping'] == 0
              and l1['playing'] == 0 and l1['slipping'] == 0 and l1['pos'] == l0['pos'] and l1['shadow'] == l0['pos'] and l2['playing'] == 1 and l2['slipping'] == 1
              and l3['loop'] == 0 and l3['slipping'] == 0 and l3['pos'] == l2['pos'] + rendered_at(12450) - rendered_at(10950) - PLAYZ and ev[12500]['playing'] == 1,
              'CDJ mode, a plain pause, a 1-beat loop set on it (no slip, the shadow on the paused %d), PLAY: slipping from there; 1.5 s round the loop, LOOP EXIT '
              'lands %+d frames on (%d rendered since the PLAY less PLAY\'s 12 frames of zero after the pause loop, test player 6g; test player 5, DECISIONS Q121)'
              % (l1['pos'], l3['pos'] - l2['pos'], rendered_at(12450) - rendered_at(10950)))
        # PLAY in phase carries the slip that PLAY started (FINDINGS Addendum 76 §3; checked since §19): app_sync_start moves the playhead into
        # phase right after PLAY with mdj_deck_seek_in_phase, which moves the background of a slip this PLAY started with it; mdj_deck_seek left
        # it on the paused position, and LOOP EXIT landed out of phase by the move (0.28 beat here). The sync's err: beats Q16, + = we are ahead
        q0, q1, q2, q3, q4, q5, q6 = ev[12550], ev[12700], ev[13200], ev[13250], ev[13300], ev[14750], ev[14800]
        mv = [float(x.group(1)) for x in (moved.search(l) for l in log[at[13200] + 1:at[13250]]) if x]
        land = q3['pos'] + rendered_at(14750) - rendered_at(13250)
        inphase = [e for e in (q4, q6, ev[14900]) if e['locked'] == 1 and abs(e['err']) < 655]
        check(q0['playing'] == 0 and q0['slipping'] == 0 and ev[12650]['sync'] == 1 and ev[12650]['master'] == 0 and q1['loop'] == 1
              and q1['lout'] - q1['lin'] == BEAT and q2['playing'] == 0 and q2['slipping'] == 0 and q2['pos'] == q1['pos'] and q2['shadow'] == q1['pos']
              and len(mv) == 1 and abs(mv[0]) >= 0.1 and abs(q3['pos'] - q2['pos']) >= BEAT // 10 and q3['playing'] == 1 and q3['slipping'] == 1
              and q3['shadow'] == q3['pos'] and q5['loop'] == 0 and q5['slipping'] == 0 and abs(q5['pos'] - land) <= BEAT // 100 and len(inphase) == 3,
              'SYNC to player 2 on a plain pause in CDJ mode, a 1-beat loop set on it, PLAY: in phase (%s; the playhead %+d frames), slipping from there, '
              'the background with it (the shadow %d, the playhead %d; Addendum 76 §3); 1.5 s round the loop, LOOP EXIT lands %+d frames from the '
              'phased start plus the %d rendered since, in phase with player 2 (err %s beat at 13.3, 14.8 and 14.9 s, locked %s)'
              % ('moved %+.3f beat' % mv[0] if len(mv) == 1 else '%d "PLAY in phase" lines' % len(mv), q3['pos'] - q2['pos'], q3['shadow'], q3['pos'],
                 q5['pos'] - land, rendered_at(14750) - rendered_at(13250), ', '.join('%+.4f' % (e['err'] / 65536.0) for e in (q4, q6, ev[14900])),
                 '/'.join(str(e['locked']) for e in (q4, q6, ev[14900]))))
    except (KeyError, IndexError) as e:
        check(False, 'the log has no trace line for event %s' % e)
    kl = [l for l in log if l.startswith('keylock: ')]
    check(kl == ['keylock: MASTER TEMPO on', 'keylock: MASTER TEMPO off'] * 2, 'KEYLOCK pressed twice, and twice more by MT 1 and MT 0: the log says %s' % (kl or 'nothing'))
    print('%s: %d failure(s)' % ('PASSED' if not fails else 'FAILED', fails))
    return fails

if __name__ == '__main__':
    sys.exit(main())
