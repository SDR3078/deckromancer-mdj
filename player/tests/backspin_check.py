#!/usr/bin/env python3
"""backspin_check.py --make DIR | --check DIR [--report] | --wav OUT — the CDJ's VINYL rule around the hand, through the player, against the CDJ's model
(test player 6c; DECISIONS Q177, Q178, W46; FINDINGS Addendum 80 §4-§5 here; the CDJ-2000NXS2 measured on its own firmware in the main
tree's Addendum 70, work/cdj_backspin: REPORT.md's "The rule" and its model cdjbackspin.py, whose simulate_cdj, ramp table, integration and
jog-trace input are copied below unchanged in what they compute).

--make DIR writes eight synthetic jog traces, "t_us,counts,touch,playing" a line (cdjbackspin.py's csv mode takes the same with t in ms; the
MDJ-900's 3840 counts a turn, summed from the trace's start, a read every 1 ms, the driver's count every 6 ms) and, for each at the knob's bytes 0, 128 and 192 (the CDJ's times 0, 330
and 1,411 ms), a sim script: PLAY, the START and STOP TIME knobs both at that byte (KNOB: knob[0] START, knob[1] STOP, the default
calibrations; since 6c's follow-up, DECISIONS Q181, the CDJ's two knobs: 6c's one knob drove both ramps; since test player 6d the raw bytes
0, 127 and 191, which the default range 0-254 makes the CDJ's 0, 128 and 192), the trace (JOGFILE). The traces:
  flick     a backspin: the hand winds the platter back to 1350 degrees a second and lets go; it slows evenly to a stop in 2 s — the CDJ
            follows it back (a coast) until it turns back slower than 11 degrees a second, then starts forward from that speed
  caught    the same flick caught by the hand 1.2 s after the let-go and held still 0.6 s: the track follows the catch, stands, and
            starts from 0 at the let-go
  creep     a scratch back and forth, then the hand lets go while it creeps forward at 50 degrees a second, slower than the tempo:
            play at once
  fwdspin   the hand spins the platter forward to 600 degrees a second (3x) and lets go; it slows evenly to a stop in 2.5 s — the
            track follows it (a coast) until it slows to the tempo, then plays, the nudge bending it as the platter slows on
  rest      a hand resting 1 s on the playing deck, the platter still: the brake at the knob's rate, then the start from where it got to
  slowback  the hand turns the platter back at 8 degrees a second and lets go: the start from that speed (0.04x)
  pause     PAUSE, then PLAY 1.7 s later (the trace's playing column): the brake and the start at the knob's rates
  pausetouch  (6c's follow-up) PAUSE, a hand resting on the platter 0.3-0.9 s after it, PLAY 2.2 s after it: the brake goes on from the
            ramp's speed under the hand, and let go the deck stays paused (6c as built stopped the track at once under the hand and let PAUSE's
            brake run again after the let-go)
and, since release A59 (FINDINGS Addendum 82 §2: the independent check of 6c's follow-up), three at 10x, past the CDJ's follow limit (7.99x,
the model's min(pct, 799) / 100), on a 45 s 44.1 kHz WAV of a quiet tone that --wav OUT writes (the 12.1 s synthetic track is too short for
them: a 1:1 backspin from 10.5 s ran into its start), each from 25 s into it:
  flick10   the hand winds the platter back to 2000 degrees a second (10x) and lets go; it slows evenly to a stop, as flick slows
            (675 degrees a second each second: 2.96 s)
  hold10    the hand holds it back at 10x for 0.4 s and lets go still turning at 10x; it slows evenly to a stop in 2 s
  fwd10     the hand spins it forward to 10x and lets go; it slows evenly to a stop in 2.5 s, as fwdspin does
(Not used, as outside this check's bounds for reasons that are not the follow limit, measured: a 10x flick slowing in 2 s ends its start
37.8 ms from the model at the knob's 192 (bound 30: its coast ends 22.9 ms late as the meter's look-back reads a steeper slowdown, and the
start's ramp from the meter's last speed is 15 ms longer), and a 10x hold slowing at flick's rate ends 29.3 ms from the model (bound 25):
the meter's lag against the model's centred window, FINDINGS Addendum 80 §9. The bounds are as before; release A59, Addendum 82 §2.)

--check DIR reads each session's log (DIR/<trace>_<byte>.log: the player's "sim: bs" lines, the frame heard and the deck's state after each
256-frame block) and runs the model on the same trace at the same knob byte (simulate_cdj, its passes of 2.95 ms; the platter's speed from a
centred 12 ms window of the counts, as its csv mode has it), and compares:
  - the states: the player's (the hand on the top: TOUCHED; a coast: COAST; paused or braking to it: PAUSE; the start's ramp: START; else
    PLAY) in the same order as the model's, each change within STATE_MS of the model's (the 5.8 ms blocks; the platter's speed over the last
    20 ms of counts, where the model's window looks 6 ms ahead and the CDJ's own pulse period is near instant);
  - the positions over time — the track's milliseconds moved since the trace's start, the player's from the frame heard, the model's
    integrated: at every block, within POS_MS of the model's at some moment within LAG_MS of it (the scratch's and the meter's lag at a
    backspin's 6.75x is ~15 ms, 100 ms of track), and at the end within END_MS (every ramp over by then).
Without the rule (test player 6b: the deck plays on at once when the top is let go, and a still hand stops it at once) the states differ in
every trace but the creep and the pause, and the positions by seconds; without 6c's follow-up pausetouch's positions differ by 0.3 s at the
knob's 192. The CDJ's follow limit, 7.99x, is held at deck level by tests/backspin_test.c [10] and, since release A59, end to end by the three
10x traces here: without it (the hand and the coast 1:1) flick10 ends seconds from the model. (Until then this said the sim's 1 ms feeds kept
the scratch at 10x from following its counts; the independent check of 6c's follow-up showed the 12.1 s track's start was the limit.)
Exit 0 and PASSED, else FAILED with what differs. --report prints every case's figures."""
import bisect
import math
import os
import sys

# ---------------------------------------------------------------- the CDJ's model (cdjbackspin.py, work/cdj_backspin)
PASS_MS = 2.95
PASS_NOMINAL_MS = 3.0
CPT = 3240.0
# the VINYL SPEED ADJUST ramps: the change of speed per firmware pass (Q20 of nominal speed, 0x100000 = instant) for each pot byte, read off
# the speed MAIN commands; a full 0 <-> 1x ramp takes 2^20 / step passes of 3 ms: T(v) = 3 ms * 2^20 / step, linear in between
STEP_Q20 = [(0, 0x100000), (10, 0x100000), (12, 0x4cccb), (16, 0x4cccb), (20, 0x4cccb), (24, 0x4cccb), (28, 0x26664),
            (32, 0x26664), (40, 0x19998), (48, 0x13332), (56, 0xf5c1), (64, 0xcccc), (72, 0x8886), (80, 0x6fb4),
            (88, 0x5e83), (96, 0x51ea), (104, 0x3d6e), (112, 0x3333), (120, 0x2be0), (128, 0x253b), (136, 0x1d40),
            (144, 0x1818), (152, 0x14d3), (160, 0x11cd), (168, 0xe1f), (176, 0xbd0), (184, 0xa26), (192, 0x8b5),
            (200, 0x6f9), (208, 0x5d0), (216, 0x501), (224, 0x44d), (232, 0x378), (240, 0x2e5), (248, 0x27c),
            (252, 0x252), (255, 0x237)]


def ramp_ms(v):
    v = max(0, min(255, int(round(v))))
    pts = [(a, 0.0 if s >= 0x100000 else PASS_NOMINAL_MS * 1048576.0 / s) for a, s in STEP_Q20]
    for (a, ta), (b, tb) in zip(pts, pts[1:]):
        if a <= v <= b:
            if v == a:
                return ta
            if v == b:
                return tb
            if ta == 0.0:
                return 0.0
            return ta + (tb - ta) * (v - a) / float(b - a)
    return pts[-1][1]


def step_of(v):
    t = ramp_ms(v)
    return 1.0 if t <= PASS_NOMINAL_MS else PASS_NOMINAL_MS / t


def pct_of(P):
    if not P or P >= 0xFFFF:
        return None
    return (277780 // P + 5) // 10


def nudge_bend(pct, dirn, moving_ok):
    if pct is None or not moving_ok or pct <= 50:
        return 0.0
    return dirn * min(0.42, 0.0012 * (pct - 50))


class Inputs:
    def __init__(self):
        self.t, self.P, self.dir, self.mov, self.touch, self.cnt = [], [], [], [], [], []
        self.play_t = []

    def add(self, t, P, dirn, mov, touch, cnt):
        self.t.append(t); self.P.append(P); self.dir.append(dirn); self.mov.append(mov); self.touch.append(touch); self.cnt.append(cnt)

    def paused_at(self, t):
        return bisect.bisect_right(self.play_t, t) % 2 == 1 if self.play_t else False

    def at(self, t):
        i = bisect.bisect_right(self.t, t) - 1
        if i < 0:
            return 0, 1, 0, 0, self.cnt[0] if self.cnt else 0
        return self.P[i], self.dir[i], self.mov[i], self.touch[i], self.cnt[i]


def simulate_cdj(inp, t0, t1, brake=0, release=0, tempo=1.0, block_ms=60.0, gate=42, phase_ms=0.0, start_speed=None):
    db, dr = [x if x >= 1.0 else x * tempo * PASS_MS / PASS_NOMINAL_MS for x in (step_of(brake), step_of(release))]
    scratched = False
    paused = False
    state = "PLAY"
    speed = tempo
    if start_speed is not None and 0 <= start_speed < tempo - 0.005:
        state, speed = "START", start_speed
    last_touch = 0
    last_follow = None
    last_pct = None
    out = []
    next_blk = t0 + (phase_ms or block_ms)
    blk_prev_cnt = inp.at(t0)[4]
    cnt_moving = False
    nudge_ok = False
    bend = 0.0
    wait_block = False
    prev_state = state
    t = t0
    while t <= t1:
        P, dirn, mov, touch, cnt = inp.at(t)
        if t >= next_blk:
            blk_delta = abs(cnt - blk_prev_cnt)
            cnt_moving = blk_delta > 0
            nudge_ok = blk_delta >= gate
            blk_prev_cnt = cnt
            next_blk += block_ms
            wait_block = False
        pct = pct_of(P)
        if pct is not None:
            last_follow = dirn * min(pct, 799) / 100.0
            last_pct = pct
        follow = last_follow if last_follow is not None else 0.0
        turning = bool(mov) and (pct is not None or last_follow is not None)
        pz = inp.paused_at(t)
        if pz and not paused and not touch:
            state = "PAUSE"
        elif not pz and paused and not touch:
            state = "START"
            speed = abs(speed)
        paused = pz
        if touch and not last_touch:
            state = "TOUCHED"
            scratched = False
        elif not touch and last_touch:
            q = pct if pct is not None else last_pct
            if paused:
                state = "PAUSE"
                speed = 0.0
            elif cnt_moving and dirn < 0 and q is not None and q >= 6:
                state = "COAST"
            elif cnt_moving and dirn > 0 and q is not None and q / 100.0 > tempo:
                state = "COAST"
            elif cnt_moving and dirn > 0:
                state = "PLAY"
                speed = tempo
            else:
                state = "START"
                speed = abs(speed)
        last_touch = touch
        if state == "TOUCHED":
            if turning and pct is not None and pct >= 1:
                speed = follow
                scratched = True
            elif scratched:
                speed = 0.0
            else:
                mag = max(0.0, abs(speed) - db)
                speed = math.copysign(mag, speed) if speed else 0.0
        elif state == "PAUSE":
            speed = max(0.0, abs(speed) - db)
        elif state == "COAST":
            if dirn < 0:
                if (pct is not None and pct <= 5) or not mov or not cnt_moving:
                    state = "START"
                    speed = abs(speed)
                else:
                    speed = follow
            else:
                if (pct is not None and pct / 100.0 <= tempo) or not mov or not cnt_moving:
                    state = "PLAY"
                    speed = tempo
                else:
                    speed = follow
        if state == "START":
            speed = min(tempo, abs(speed) + dr)
            if speed >= tempo:
                state = "PLAY"
        if state == "PLAY":
            if prev_state != "PLAY":
                bend, wait_block = 0.0, True
            if not cnt_moving or not mov:
                bend = 0.0
            elif pct is not None and nudge_ok and not wait_block:
                bend = nudge_bend(pct, dirn, True)
            speed = tempo + bend
        prev_state = state
        out.append((t, speed, state))
        t += PASS_MS
    return out


def integrate(passes):
    pos, out = 0.0, []
    for k, (t, sp, st) in enumerate(passes):
        dt = passes[k + 1][0] - t if k + 1 < len(passes) else PASS_MS
        out.append((t, pos))
        pos += sp * dt
    return out


def at_series(series, x):
    ts = [s[0] for s in series]
    i = bisect.bisect_left(ts, x)
    if i <= 0:
        return series[0][1]
    if i >= len(series):
        return series[-1][1]
    (a, pa), (b, pb) = series[i - 1], series[i]
    return pa + (pb - pa) * (x - a) / (b - a) if b > a else pa


def model(rows, brake, release, cpt=3840.0, win=12.0, tempo=1.0, tail_ms=2500.0):
    """cdjbackspin.py's csv mode: the CDJ's passes for a jog trace [(t_ms, counts, touch, playing)]"""
    inp = Inputs()
    was = 1
    ts = [r[0] for r in rows]
    for k, (t, c, touch, playing) in enumerate(rows):
        if playing != was:
            inp.play_t.append(t)
            was = playing
        a = bisect.bisect_left(ts, t - win / 2)
        b = min(len(rows) - 1, bisect.bisect_right(ts, t + win / 2) - 1)
        dps = (rows[b][1] - rows[a][1]) / cpt * 360.0 / ((rows[b][0] - rows[a][0]) / 1000.0) if rows[b][0] > rows[a][0] else 0
        P = int(round(55556.0 / abs(dps))) if abs(dps) >= 0.9 else 0
        inp.add(t, min(P, 65535), 1 if dps >= 0 else -1, 1 if P else 0, touch, int(round(c * CPT / cpt)))
    return simulate_cdj(inp, rows[0][0], rows[-1][0] + tail_ms, brake=brake, release=release, tempo=tempo)


# ---------------------------------------------------------------- the synthetic traces
KNOBS = (0, 128, 192)                     # the knob's bytes: the CDJ's 0, 330 and 1,411 ms
RAW = {0: 0, 128: 127, 192: 191}          # the MDJ's raw bytes for them on the default 0-254 (test player 6d: v = 255 k / 254, rounded)
STATE_MS, POS_MS, LAG_MS, END_MS = 30.0, 20.0, 30, 25.0


def platter(segs, t_end):
    """the platter's angle (degrees) from speed segments [(t0_ms, t1_ms, v0_dps, v1_dps)] (linear in between), sampled every 1 ms"""
    ang, a, out = 0.0, 0.0, []
    for t in range(0, int(t_end) + 1):
        v = 0.0
        for (s0, s1, v0, v1) in segs:
            if s0 <= t < s1:
                v = v0 + (v1 - v0) * (t - s0) / float(s1 - s0)
        out.append(a)
        a += v / 1000.0
    return out


def trace(name):
    """[(t_ms, counts, touch, playing)]: a read every 1 ms, the driver's count every 6 ms (the angle at its last sample)"""
    P, T = [], []                         # the platter's speed segments, the touch spans
    pl = []                               # the PAUSE spans
    if name == "flick":
        end = 4000; P = [(300, 500, 0, -1350), (500, 2500, -1350, 0)]; T = [(250, 500)]
    elif name == "caught":
        end = 4500; P = [(300, 500, 0, -1350), (500, 1700, -1350, -810), (1700, 1800, -810, 0)]; T = [(250, 500), (1700, 2400)]
    elif name == "creep":
        end = 2500; P = [(300, 400, 0, 300), (400, 600, 300, -300), (600, 700, -300, 0), (700, 900, 50, 50)]; T = [(250, 900)]
    elif name == "fwdspin":
        end = 4000; P = [(300, 450, 0, 600), (450, 2950, 600, 0)]; T = [(250, 450)]
    elif name == "rest":
        end = 2500; T = [(300, 1300)]
    elif name == "slowback":
        end = 2500; P = [(300, 1000, -8, -8)]; T = [(250, 1000)]
    elif name == "pause":
        end = 3500; pl = [(300, 2000)]
    elif name == "pausetouch":
        end = 4000; T = [(600, 1200)]; pl = [(300, 2500)]
    elif name == "flick10":                # (slowing as flick does, 675 degrees a second each second)
        end = 5500; P = [(300, 500, 0, -2000), (500, 3463, -2000, 0)]; T = [(250, 500)]
    elif name == "hold10":                 # (slowing to a stop in 2 s)
        end = 5000; P = [(300, 500, 0, -2000), (500, 900, -2000, -2000), (900, 2900, -2000, 0)]; T = [(250, 900)]
    elif name == "fwd10":
        end = 4000; P = [(300, 450, 0, 2000), (450, 2950, 2000, 0)]; T = [(250, 450)]

    ang = platter(P, end)
    rows = []
    for t in range(0, end + 1):
        s = t // 6 * 6
        c = int(math.floor(ang[s] * 3840 / 360.0 + 1e-9)) if ang[s] >= 0 else -int(math.floor(-ang[s] * 3840 / 360.0 + 1e-9))
        touch = 1 if any(a <= t < b for (a, b) in T) else 0
        playing = 0 if any(a <= t < b for (a, b) in pl) else 1
        rows.append((float(t), c, touch, playing))
    return rows


NAMES = ("flick", "caught", "creep", "fwdspin", "rest", "slowback", "pause", "pausetouch")
X10 = ("flick10", "hold10", "fwd10")      # on the 45 s WAV (--wav), from 25 s into it (release A59)
ALL = NAMES + X10


def wav(path):
    """a 45 s, 44.1 kHz, 16-bit stereo WAV of a quiet 441 Hz tone (100 frames a cycle), for the 10x traces"""
    import struct
    one = b"".join(struct.pack("<hh", v, v) for v in (int(3000 * math.sin(2 * math.pi * i / 100.0)) for i in range(100)))
    pcm = one * (441 * 45)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, 44100, 44100 * 4, 4, 16)
                + b"data" + struct.pack("<I", len(pcm)) + pcm)
    return 0


def make(d):
    os.makedirs(d, exist_ok=True)
    for n in ALL:
        with open(os.path.join(d, n + ".csv"), "w") as f:
            for (t, c, touch, playing) in trace(n):
                f.write("%d,%d,%d,%d\n" % (int(t * 1000), c, touch, playing))
        for k in KNOBS:
            at = 25000 if n in X10 else 10500 if n in ("flick", "caught") else 1000   # (a backspin from late in the synthetic track, 12.1 s: it goes back 7 s; the 10x ones from 25 s into the WAV)
            with open(os.path.join(d, "%s_%d.txt" % (n, k)), "w") as f:
                f.write("# backspin_check.py --make: %s at the knobs' byte %d\n0 PLAY\n100 KNOB %d %d 0\n%d JOGFILE %s.csv\n%d END\n"
                        % (n, k, RAW[k], RAW[k], at, n, at + len(trace(n)) + 2600))
    return 0


def read_csv(path):
    """a trace as the sim reads it, t in us: [(t_ms, counts, touch, playing)]"""
    rows = []
    for line in open(path):
        f = line.strip().split(",")
        if len(f) >= 3:
            rows.append((int(f[0]) / 1000.0, float(f[1]), int(f[2]), int(f[3]) if len(f) > 3 else 1))
    return rows


def player(log):
    """the player's "sim: bs" lines: [(t_ms since the trace's start, frame heard, its state)]"""
    out = []
    for line in open(log, errors="replace"):
        if line.startswith("sim: bs "):
            f = line.split()
            touched, coast, tb, ramp, playing = (int(x) for x in f[4:9])
            st = "TOUCHED" if touched else "COAST" if coast else "PAUSE" if not playing or ramp < 0 else "START" if ramp > 0 else "PLAY"
            out.append((int(f[2]) / 1000.0, int(f[3]), st))
    return out


def segments(seq):
    out = []
    for t, s in seq:
        if not out or out[-1][1] != s:
            out.append((t, s))
    return out


def check(d, report):
    fails = []
    lines = []
    for n in ALL:
        rows = read_csv(os.path.join(d, n + ".csv"))
        for k in KNOBS:
            got = player(os.path.join(d, "%s_%d.log" % (n, k)))
            if len(got) < 100:
                fails.append("%s at %d: %d blocks logged" % (n, k, len(got)))
                continue
            passes = model(rows, k, k)
            mpos = integrate(passes)
            ms, ps = segments([(p[0], p[2]) for p in passes]), segments([(g[0], g[2]) for g in got])
            seq_ok = [s for _, s in ms] == [s for _, s in ps]
            worst_t = max(abs(a[0] - b[0]) for a, b in zip(ms[1:], ps[1:])) if seq_ok and len(ms) > 1 else 0.0
            t0, h0 = got[0][0], got[0][1]
            m0 = at_series(mpos, t0)
            worst, wt = 0.0, 0.0
            for (t, h, st) in got[1:]:
                p = (h - h0) / 44.1
                e = min(abs(p - (at_series(mpos, t + s) - m0)) for s in range(-LAG_MS, LAG_MS + 1))
                if e > worst:
                    worst, wt = e, t
            endd = (got[-1][1] - h0) / 44.1 - (at_series(mpos, got[-1][0]) - m0)
            back_p = (got[-1][1] - h0) / 44.1 - (got[-1][0] - t0)          # where the track ends up against playing straight on
            back_m = (at_series(mpos, got[-1][0]) - m0) - (got[-1][0] - t0)
            lines.append("%-8s %3d (%4.0f ms): %s; the player %+8.1f ms against straight play, the CDJ's model %+8.1f, at the end %+5.1f apart; the states' changes within %4.1f ms; positions within %.1f ms of the model's within %d ms"
                         % (n, k, ramp_ms(k), " ".join(s for _, s in ps), back_p, back_m, endd, worst_t, worst, LAG_MS))
            if not seq_ok:
                fails.append("%s at %d: the states %s, the model's %s" % (n, k, " ".join(s for _, s in ps), " ".join(s for _, s in ms)))
            elif worst_t > STATE_MS:
                fails.append("%s at %d: a change of state %.0f ms from the model's (at most %.0f)" % (n, k, worst_t, STATE_MS))
            if worst > POS_MS:
                fails.append("%s at %d: at %.0f ms the position %.1f ms from the model's within %d ms (at most %.0f)" % (n, k, wt, worst, LAG_MS, POS_MS))
            if abs(endd) > END_MS:
                fails.append("%s at %d: %+.1f ms from the model at the end (at most %.0f)" % (n, k, endd, END_MS))
    if report or fails:
        print("\n".join(lines))
    if fails:
        print("FAILED: " + "; ".join(fails))
        return 1
    print("PASSED: %d sessions (%d traces x the knob's bytes 0, 128, 192): the CDJ's model's states in its order, each change within %.0f ms; the positions within %.0f ms of the model's within %d ms, at the end within %.0f ms"
          % (len(ALL) * len(KNOBS), len(ALL), STATE_MS, POS_MS, LAG_MS, END_MS))
    return 0


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "--make":
        sys.exit(make(sys.argv[2]))
    if len(sys.argv) >= 3 and sys.argv[1] == "--wav":
        sys.exit(wav(sys.argv[2]))
    if len(sys.argv) >= 3 and sys.argv[1] == "--check":
        sys.exit(check(sys.argv[2], "--report" in sys.argv))
    print(__doc__)
    sys.exit(2)
