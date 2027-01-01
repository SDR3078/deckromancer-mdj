#!/usr/bin/env python3
"""stall_gen.py plain|loop|trim|claim|seams|kssteps TRACE OUT_SCRIPT — writes tests/testdata/sim_stalls.txt (plain), sim_stalls_loop.txt
(loop), sim_trim.txt (trim), sim_claim.txt (claim), sim_seams.txt (seams) or sim_kssteps.txt (kssteps), the sessions of tests/stall_check.py
(Addendum 58 and its review; seams and kssteps since test player 5, FINDINGS Addendum 76 §11), with events aimed at beats. TRACE is the
MDJ_SIM_TRACE output, on the stick layout, of the session without its events, which
`stall_gen.py PROFILE --base OUT` writes: its "sim: beat N (b/4) due T us" lines say when each beat is heard (each time it is, in a loop).
The sim renders 512-frame blocks (11.6 ms; claim: 96, run with MDJ_SIM_PERIOD=96, its base trace too), the main loop passing after each,
at the block's end (whole milliseconds).
plain and loop: events in turn, three beats or more apart:
  * STALL n, aimed so that the beat comes while the player stalls: it starts more than 45 ms before the beat (the posting horizon is
    40 ms, so the beat is not posted yet) and ends after it; the catch-up posts the beat and passes it a block (11.6 ms) a write, more
    than MDJ_PL_BEAT_HOLD_US (5 ms): it must be dropped and counted (superseded);
  * JITTER us on the last pass before a beat, just past it (at most 1.9 ms), 3 ms and 4.5 ms: the estimate moved past the pending beat
    by less than 5 ms; the audio is unchanged, so the beat must be held and go at its time (sent on time).
  plain: track A (the export's row 134) straight through, six STALLs or more and nine JITTERs or more (Addendum 58's session had five and eight: the review's
  check of the fixes). loop: track A in a 2-beat loop (review F18: the loop's last beat, which the wrap overtakes, and its first), then in a
  half-beat loop (F34: the beat after the loop's beat is that beat again, half a beat on, not a beat on), six of each or more.
trim (review F4; TSan run #12's beat 14, posted again as the tempo moved and then passed), no stall:
  * PITCH steps between +16 % and -16 % on the pass where a beat is posted 27-32 ms ahead: the step reaches the DAC (a buffer, 1024
    frames, after it) while the beat is 4-9 ms ahead, its time moves 1-3 ms and it is posted again — and with sync_trim_us=8000 the
    walk, which goes by the DAC, passes it on the next pass, before it is heard. The steps are placed with the sim's own model: from
    PLAY's position, block by block at each step's tempo;
  * JITTER 6500 on the last pass before a beat 3.8-6.2 ms ahead, a beat clear of the steps: the walk passes the beat and the estimate
    moved 6.5 ms, more than the hold, but with sync_trim_us 3000 or 8000 the beat is not heard yet: it must be kept and sent on time.
claim (review F17: the beat thread may send the pending beat between the main loop's decision and its post), run with MDJ_SIM_PERIOD=96
  (96-frame blocks: the main loop passes every 2.2 ms, as on the device), on the passes just before a beat, in turn, three beats or more
  apart, each a JITTER with a POSTLATE or a SLOWPASS on the same pass:
  * JITTER 6500 (past the beat by more than the hold: dropped) and POSTLATE (the cancel lands after the beat's time): the thread sent the
    beat first — it must be sent once, on time, and not counted as superseded ("had gone ... not counted");
  * JITTER 1.5-3 ms short of the beat (the beat still ahead, its time moved: posted again) and POSTLATE past the beat's time: the thread sent
    it first — it must go once, on time, the copy not posted ("had gone: not posted again");
  * JITTER past the beat by at most 4.5 ms (held, if judged) and SLOWPASS past the beat's time (the decision that late after the pass's
    start): the thread sent the beat meanwhile — the decision, on the clock read again, must not judge it ("sent, not judged");
  * a JITTER past the beat by at most 5 ms on the pass before the last (held), then JITTER 6500 and POSTLATE on the last: the thread sent
    the held beat before the cancel landed — it must stay counted as held ("sent, held, not counted"; the count was taken back at the
    decision, before the post said whether the beat had gone);
  and last a JITTER just past a beat (held, sent on time), whose "held: N" shows the count after all of them.
seams and kssteps (Sander's decision of 2026-11-21, DECISIONS Q133, "New scenarios"; FINDINGS Addendum 76 §11): since the SoundTouch keylock
  (Addendum 76 §1) takes its look-ahead at the pitch each frame was rendered at, a key or tempo step leaves no seam of the output clock (a
  period more than 2 frames off the one before, no jump), where the WSOLA-era book-keeping left one at every step, and the old sessions
  (KEYSHIFT -3 with the fader stepping every 36 ms; the key stepped every 300 ms with master tempo on) reach none of the rules they were
  for. A seam remains where playback leaves the stretcher (mdj_stretch_land): the output clock's heard position jumps from the stretcher's
  nominal read position (smooth, by the tempo) to the frame heard. Inside the stretcher's first sequence after a restart SoundTouch plays
  its input frame for frame (no splice yet), so a KEY SHIFT of k semitones switched on with master tempo off (the stretcher starts afresh
  at the clock) and back to 0 `out` frames later lands (k-1)·out frames from the nominal: ahead for k > 0, behind for k < 0. The blips
  are placed by an exact model of that arithmetic (blip(): mdj_keylock.h's sequence and sampleReq, mdj_deck.h's held lag and landing,
  the clock's 32.32 position), from PLAY's position, landing by landing.
  * seams (F4, run with sync_trim_us=20000 at the gate's 512-frame blocks, stall_check.py --trim --seams N): a blip of KEYSHIFT -3 for
    2048 frames (46 ms; the heard position 326 frames, 7.4 ms, behind: a seam no frame falls into, the estimate moving later) on the
    block grid, landing so that the first pass after the DAC passes a beat sees that seam queued ahead of it — the beat not heard yet
    (the trim), its successor past the seam: judged as in the first stretch, kept and sent as heard (the rule looked in the first
    stretch only and cancelled it uncounted); aimed at every beat it can be;
  * kssteps (Addendum 58's second review S2 and third review rest-2, run with sync_trim_us=3000 and 20000 at the device's 96-frame passes,
    MDJ_SIM_PERIOD=96, and at 20000 at the gate's 512, stall_check.py --trim --unjudged N): every event on a grid of 1536 frames (a block
    end at both 96 and 512 frames, so the three runs land alike); a blip of KEYSHIFT +7 for 3072 frames (70 ms; the heard position 1531
    frames, 34.7 ms, ahead) landing 932-1018 frames after a beat's output frame: the first pass after the DAC passes the beat sees the seam
    queued, the successor past it, and the estimate puts the beat heard 34.7 ms earlier — more than either trim before it is due: left
    unjudged (judged, it was dropped as superseded although on time: S2), and it goes at its time, before the seam reaches the DAC (at the
    gate's 11.6 ms passes too: the beat is taken on the pass where it would be judged at stretch 0); steering blips (KEYSHIFT +5 to +12 for
    1536 or 3072 frames, landing between two beats, none pending) set the next beat's place on the grid; and last, the rest-2 event:
    MASTER TEMPO on at key 0 (the stretcher afresh at tempo 1.0) and KEYSHIFT +6 before its first splice, so that from that splice on the
    input rendered before the step plays at the new tempo, 0.71 times the track's rate, a period 1/16 or more off the tempo with the
    stretcher in the path, reaching the DAC 640-740 frames (14.5-16.8 ms) after a beat (the trim 20 ms): judged at that rate, the beat would
    come out 6.0-6.9 ms heard already and be dropped as superseded (rest-2: from about 18 ms of trim beat 50 was); master tempo stays on.
Deterministic. Rerun it if the player's timing ever changes (stall_check then says an event missed its outcome, or, for seams and
kssteps, that fewer beats were judged past a seam or left unjudged than the leg wants)."""
import math, re, sys
B = 512; RATE = 44100; BLOCK_US = B * 1e6 / RATE
PERIODS = {"claim": 96}                                          # the profiles run with MDJ_SIM_PERIOD (their base trace too)
clock_us = lambda frames: (frames * 1000 // RATE) * 1000         # the sim's clock at a block's end: whole milliseconds
HEAD = {
    "trim": ["# a beat posted again as the tempo moves, then passed by the walk before it is heard (Addendum 58 review F4; TSan run #12's beat",
             "# 14; tests/stall_check.py --trim, run with sync_trim_us=3000 and 8000): track A (122 BPM) plays; each PITCH step, aimed at a beat",
             "# by tests/stall_gen.py (trim), moves the pending beat 1-3 ms as it reaches the DAC; each JITTER 6500 pushes the estimate 6.5 ms",
             "# past a pending beat that is not heard yet (the trim): kept, sent on time. Every beat must go out as it is heard, the",
             "# trim included: none early (the old rule sent a beat the walk had passed at once, up to the trim early), none lost (the rule",
             "# before it replaced it), none superseded.", "#"],
    "plain": ["# the skipped beat (Addendum 56 §5; Addendum 58 and its review; tests/stall_check.py): track A (122 BPM) plays while the output",
              "# clock's estimate is pushed past pending beats, each event aimed at one beat by tests/stall_gen.py (plain):"],
    "loop": ["# the skipped beat in loops (Addendum 58 review F18, F34; tests/stall_check.py): track A (122 BPM) in a 2-beat loop over beats 6",
             "# and 7 (the wrap overtakes beat 7: its successor is beat 6), then in a half-beat loop (its beat follows itself, half a beat",
             "# on), while the output clock's estimate is pushed past pending beats, each event aimed at one by tests/stall_gen.py (loop):"],
    "claim": ["# the beat thread between the main loop's decision and its post (Addendum 58 review F17; tests/stall_check.py --claim, run with",
              "# MDJ_SIM_PERIOD=96: the main loop every 2.2 ms, as on the device): track A (122 BPM) plays; on the passes just before a beat, aimed",
              "# by tests/stall_gen.py (claim), a JITTER moves the estimate and",
              "#   POSTLATE us: the pass's beat posts land that long after its decision, the beat thread running meanwhile — it sends the beat",
              "#     first: a beat dropped (JITTER 6500, past it by more than the hold) must be sent once and not counted as superseded; one",
              "#     posted again (its time moved, the beat still ahead) must not be posted again (it would go twice);",
              "#   SLOWPASS us: the pass's beat decision that long after its start (the clock is read again for it), the thread sending the",
              "#     beat meanwhile: the decision must not judge it (on the pass's own start it was still pending, and held);",
              "#   a beat held on the pass before (a JITTER past it by less than the hold), then dropped with a POSTLATE: it went at its time",
              "#     and stays counted as held.",
              "# Every beat must go out once, as it is heard (the sim's output-clock records: MDJ_SIM_BLOCKS): none early or late, none lost."],
    "seams": ["# a seam of the output clock with the trim at its limit (the check of Addendum 58 review's fixes, F4; tests/stall_check.py --trim",
              "# --seams, run with sync_trim_us=20000), test player 5's scenario (Sander's decision of 2026-11-21, DECISIONS Q133; FINDINGS",
              "# Addendum 76 §11): track A (122 BPM) plays, master tempo off; before each beat it can be aimed at (tests/stall_gen.py seams), a",
              "# blip of KEYSHIFT -3 for 2048 frames: the stretcher starts afresh, plays its first sequence frame for frame, and KEYSHIFT 0 lands",
              "# the clock on the frame heard, 326 frames (7.4 ms) behind the output clock's estimate (the stretcher's nominal read position): a",
              "# seam of the output clock, no jump, a stretch of its own. The landing is placed so that the first pass after the DAC passes the",
              "# beat sees the seam queued ahead of it: the walk passes the beat before it is heard (the trim) and its successor shows past the",
              "# seam: the beat must be kept and go at its time (it was cancelled, uncounted: the rule looked in the first stretch only). Every",
              "# beat must go out as it is heard: none early or late, none lost. (The session before test player 5, KEYSHIFT -3 with the fader",
              "# stepping every 36 ms, left seams only through the WSOLA-era book-keeping and reaches none with the SoundTouch keylock.)", "#"],
    "kssteps": ["# key blips at the device's pass rate (Addendum 58 second review S2 and third review rest-2; tests/stall_check.py --trim --unjudged,",
                "# run with sync_trim_us=3000 and 20000 at MDJ_SIM_PERIOD=96 and at 20000 at the gate's 512-frame blocks), test player 5's",
                "# scenario (Sander's decision of 2026-11-21, DECISIONS Q133; FINDINGS Addendum 76 §11): track A (122 BPM) plays, master tempo",
                "# off, every event on a grid of 1536 frames (a block end at 96 and at 512 frames: the three runs land alike). Aimed at beats by",
                "# tests/stall_gen.py (kssteps): KEYSHIFT +7 for 3072 frames, the stretcher's first sequence played frame for frame, KEYSHIFT 0",
                "# landing the clock on the frame heard, 1531 frames (34.7 ms) ahead of the output clock's estimate — a seam — 932-1018 frames",
                "# after the beat: the first pass after the DAC passes the beat sees it queued, the successor past it, and the beat heard by that",
                "# estimate 34.7 ms before (more than either trim): it must be left unjudged and go at its time, before the seam reaches the DAC",
                "# (judged at that seam it was dropped as superseded although on time: S2). Steering blips between beats (KEYSHIFT +5 to +12,",
                "# no beat pending) move the next beat on the grid. Last, rest-2: MASTER TEMPO on at key 0 and KEYSHIFT +6 before the",
                "# stretcher's first splice: from it the input rendered before the step plays at 0.71 of the track's rate, a period 1/16 or more",
                "# off the tempo, reaching the DAC 640-740 frames after a beat (the trim 20 ms): judged at that rate the beat came out heard",
                "# already and was dropped as superseded although on time. Every beat must go out as it is heard: none early or late, none lost,",
                "# none superseded. (The session before test player 5, the key stepped every 300 ms with master tempo on, left seams only through",
                "# the WSOLA-era book-keeping and reaches neither rule with the SoundTouch keylock.)", "#"]}
TAIL = ["#   STALL n: the player stalls, its main loop and its audio both (the clock runs n blocks on, then the audio writes them back to",
        "#     back, the main loop passing between the writes: the estimate jumps a block, 11.6 ms, a write — run #11's session); the beat",
        "#     comes during the stall and the catch-up passes it by more than 5 ms: superseded, counted;",
        "#   JITTER us: the next estimate is that far ahead (a DELAY read off), past the pending beat by less than 5 ms: held, sent on time.",
        "# Every beat must go out as it is heard (the sim's output-clock records: MDJ_SIM_BLOCKS) or be counted as superseded: none sent",
        "# early or late, none lost uncounted."]
BASE = {"plain": [(0, "LOAD   134"), (300, "PLAY")], "trim": [(0, "LOAD   134"), (300, "PLAY"), (1000, "PITCH  16")], "kssteps": [(0, "LOAD   134"), (313, "PLAY")],
        "loop": [(0, "LOAD  134"), (300, "PLAY"), (3000, "LOOP  2"), (21000, "LOOP_EXIT"), (23000, "LOOP  -2"), (37000, "LOOP_EXIT")],
        "claim": [(0, "LOAD   134"), (300, "PLAY")], "seams": [(0, "LOAD   134"), (300, "PLAY")]}
END = {"plain": 31000, "loop": 39000, "trim": 29000, "claim": 29000, "seams": 29000, "kssteps": 29000}
WINDOWS = {"trim": [], "seams": [], "kssteps": [],
           "plain": [(2700000, 30500000, [("stall", None), ("jitter_3", None), ("stall", None), ("jitter_45", None), ("stall", None), ("jitter_now", None),
                                          ("jitter_3", None), ("stall", None), ("jitter_45", None)])],                       # (us) where, and what in turn:
           "loop": [(3300000, 20500000, [("stall", 7), ("jitter_now", 6), ("stall", 6), ("jitter_3", 7), ("stall", 7), ("jitter_45", 6), ("stall", 6), ("jitter_45", 7)]),
                    (23600000, 36600000, [("stall", None), ("jitter_now", None), ("stall", None), ("jitter_3", None), ("jitter_45", None)])],   # (kind, aimed at beat)
           "claim": [(2700000, 26000000, [("gone", None), ("again", None), ("slow", None), ("heldgone", None)]), (26000000, 28500000, [("jitter_now", None)])]}


def occurrences(path):
    """(beat, due) each time a beat is posted for a new occurrence (a re-post of the same one within 100 ms is not one)"""
    occ = []
    for l in open(path, encoding="utf-8", errors="replace"):
        m = re.match(r"^sim: beat (-?\d+) \(\d/4\) due (\d+) us", l)
        if m:
            k, t = int(m.group(1)), int(m.group(2))
            if occ and occ[-1][0] == k and abs(occ[-1][1] - t) < 100000: continue
            occ.append((k, t))
    return occ


def trim_steps(path):
    """PITCH steps aimed at beats, by the sim's model (see the docstring); [(ms, 'PITCH  p', comment)]"""
    frames = {}; pos0 = None
    for l in open(path, encoding="utf-8", errors="replace"):
        if m := re.match(r"^sim: beat (\d+) \(\d/4\) due \d+ us.*, frame (\d+)$", l): frames.setdefault(int(m.group(1)), int(m.group(2)))
        elif m := re.match(r"^sim: ev 300 PLAY \S+ \S+ -> pos (\d+) ", l): pos0 = int(m.group(1))
    r = B
    while (r * 1000) // RATE < 300: r += B
    q = lambda pct: 65536 + pct * 65536 // 100                   # the fader's pitch, Q16, as the sim's PITCH sets it
    seg = [(r, float(pos0), 65536)]                              # (from output frame, the position there, the pitch): PLAY at +0 %
    def step_at(r1, pct):
        r0, p0, q0 = seg[-1]; seg.append((r1, p0 + (r1 - r0) * q0 / 65536.0, q(pct)))
    r1 = B
    while (r1 * 1000) // RATE < 1000: r1 += B
    step_at(r1, 16)
    out = []; pct = 16; last_r = r1
    lastk = -9
    for k in sorted(frames):
        if k < 6 or k < lastk + 5: continue
        r0, p0, q0 = seg[-1]; F = frames[k]
        if F < p0: continue
        U = (r0 + (F - p0) * 65536.0 / q0 + 1024) * 1e6 / RATE         # when the beat is heard (+0 trim): the output frame that plays it, a buffer on
        cands = [x for x in range(last_r + 40 * B, int(U * RATE / 1e6) + B, B) if 27000 <= U - clock_us(x) <= 32000]
        if not cands or U > 28000000: continue
        x = min(cands, key=lambda x: abs(U - clock_us(x) - 29500)); pct = -pct; step_at(x, pct); last_r = x; lastk = k
        out.append(((x * 1000) // RATE, f"PITCH  {pct}", f"beat {k} at {round(U)} us (+0 trim): posted {round(U - clock_us(x))} us ahead -> moved, sent as it is heard"))
    # JITTER 6500 on the last pass before a beat 3.8-6.2 ms ahead (a beat clear of the steps): the walk passes it, the
    # estimate 6.5 ms ahead — more than the hold — but with sync_trim_us 3000 or 8000 not yet heard: kept, sent on time (review F4)
    steps = sorted(x for x, *_ in [(r0,) for r0, p0, q0 in seg[2:]])
    for k in sorted(frames):
        F = frames[k]; sg = [x for x in seg if x[1] <= F]
        if not sg or k < 8: continue
        r0, p0, q0 = sg[-1]; U = (r0 + (F - p0) * 65536.0 / q0 + 1024) * 1e6 / RATE
        if U > 28000000 or any(abs(U - clock_us(x)) < 600000 for x in steps): continue    # (a beat clear of the tempo steps)
        first = math.ceil(U * RATE / 1e6 / B) * B
        while clock_us(first) <= U: first += B
        r_last = first - B; gap = U - clock_us(r_last)
        if not 3800 <= gap <= 6200: continue
        if out and any(abs(w * 1000 - (r_last * 1000 // RATE) * 1000) < 1000000 for w, e, c in out if e.startswith("JITTER")): continue
        out.append((((r_last - B) * 1000) // RATE, "JITTER 6500", f"beat {k} at {round(U)} us (+0 trim): the estimate 6500 us ahead, {round(gap)} us before the beat -> sent on time"))
    return sorted(out)


# ---- seams and kssteps (FINDINGS Addendum 76 §11): key blips placed by an exact model of the heard position the output clock records ----
SEMI = (32768, 34716, 36781, 38968, 41285, 43740, 46341, 49097, 52016, 55109, 58386, 61858, 65536, 69433, 73562, 77936, 82570, 87480, 92682,
        98193, 104032, 110218, 116772, 123715, 131072)          # src/dj/mdj_deck_state.h's MDJ_SEMITONE_Q16: a key shift's ratio, Q16
OVL = 256                                                        # src/dj/mdj_keylock.h's overlap at 44.1 kHz
QF = 1024                                                        # the sim's buffer: a frame written is heard this many frames later
ONE = 1 << 32                                                    # a frame in the clock's 32.32 position


def kl_seq(tq):
    """src/dj/mdj_keylock.h's mdj_kl__calc_seq at 44.1 kHz: the sequence and the seek, in frames, at the stretcher's tempo tq (Q16)"""
    u = 65536; s3 = 320 * u - 100 * tq; k3 = 65 * u - 10 * tq
    seq_ms = 40 if s3 < 40 * 3 * u else 90 if s3 > 90 * 3 * u else (2 * s3 + 3 * u) // (6 * u)
    seek_ms = 15 if k3 < 15 * 3 * u else 20 if k3 > 20 * 3 * u else (2 * k3 + 3 * u) // (6 * u)
    return max(RATE * seq_ms // 1000, 2 * OVL), RATE * seek_ms // 1000


def blip(pos, k, out):
    """KEYSHIFT k with master tempo off at pitch 0 — the stretcher starts afresh at the clock (pos, 32.32), its tempo 1/k, the clock rendering
    its input at rclk = k — and KEYSHIFT 0 `out` output frames later, inside its first sequence, which plays its input frame for frame.
    Returns (the heard position the output clock records at the landing, before it: the clock less the look-ahead by the stretcher's nominal
    read position, mdj_stretch_held_lag; after it: the frame heard, where mdj_stretch_land puts the clock; the clock after it, 32.32; the
    heard position n output frames after the restart). Its first render pushes its sampleReq (mdj_kl_set_tempo_q16), and need() is 0 while
    the first sequence plays: nothing more is pushed before the landing."""
    rclk = SEMI[k + 12]; tq = (65536 << 16) // rclk; seq, seek = kl_seq(tq)
    if not 0 < out < seq - 2 * OVL: raise ValueError(f"KEYSHIFT {k} for {out} frames does not stay in the first sequence ({seq - 2 * OVL})")
    avail = max(((tq * (seq - OVL) + 32768) >> 16) + OVL, seq) + seek
    clock = pos + avail * (rclk << 16)
    heard = lambda n: (pos >> 32) if n <= 0 else (clock >> 32) - (((avail - ((tq * n) >> 16)) * rclk) >> 16)
    after = pos + out * (rclk << 16)
    return heard(out), after >> 32, after, heard


def beats_of(path):
    """the beats' source frames in the base trace (each beat's first posting) and the cue PLAY starts from"""
    frames, cue = {}, None
    for l in open(path, encoding="utf-8", errors="replace"):
        if m := re.match(r"^sim: beat (\d+) \(\d/4\) due \d+ us.*, frame (\d+)$", l): frames.setdefault(int(m.group(1)), int(m.group(2)))
        elif m := re.match(r"^sim: ev \d+ PLAY \S+ \S+ -> pos (\d+) ", l): cue = int(m.group(1))
    return [(k, frames[k]) for k in sorted(frames)], cue


def key_blips(path, prof):
    """the seams or kssteps session's events: [(ms, event, comment)] (see the docstring)"""
    beats, cue = beats_of(path)
    G = 512 if prof == "seams" else 1536                         # the events' grid (kssteps: a block end at both 96 and 512 frames)
    R0 = 26 * 512 if prof == "seams" else 9 * 1536              # PLAY (300 ms; kssteps 313 ms): the first block end at or after it
    st = dict(pos=cue << 32, ref=R0, last=R0 + 2 * G)           # the clock (32.32) at output frame ref, on the plain path at 1.0 from there
    ms = lambda r: r * 1000 // RATE                              # an event at this ms is handled at this grid frame, at 96 and 512 alike
    up = lambda r: -(-r // G) * G
    at = lambda r: st["pos"] + ((r - st["ref"]) << 32)
    plain_r = lambda f: st["ref"] + max(0, ((f << 32) - st["pos"] + ONE - 1) >> 32)   # the output frame where the plain path plays frame f
    ev = []; aimed = []; steers = 0
    def in_blip(f, ra, k, out):                                   # the output frame where a blip restarted at ra plays frame f (the model's)
        heard = blip(at(ra), k, out)[3]; n = 0
        while heard(n) < f: n += 1
        return ra + n
    def place(ra, k, out, what):
        before, after_f, after, _ = blip(at(ra), k, out)
        ev.extend([(ms(ra), f"KEYSHIFT {k}", ""), (ms(ra + out), "KEYSHIFT 0", what)])
        st.update(pos=after, ref=ra + out, last=ra + out)
        return after_f - before
    if prof == "seams":                                          # KEYSHIFT -3 for 2048 frames, the landing 532-1003 frames after the beat's output frame
        k, out, lo, hi = -3, 2048, 532, 1003
        for n, f in beats:
            rb = up(plain_r(f) + lo)
            if rb - out < st["last"] + 2 * G or plain_r(f) > 28000 * RATE // 1000: continue
            rf = in_blip(f, rb - out, k, out)
            if not lo <= rb - rf <= hi: continue
            e = place(rb - out, k, out, f"beat {n}: its first pass after the DAC passes it sees the seam queued, {rb - rf} frames on: not heard yet, the successor past the seam ({e_of(k, out)} frames)")
            aimed.append(n)
        return ev, f"{len(aimed)} beats aimed at (KEYSHIFT -3 for 2048 frames, the heard position moved back by a seam each)"
    STEER = [(k, o) for o in (3072, 1536) for k in range(5, 13)]
    lo, hi = 932, 1018                                           # the landing after the beat: the gate's pass takes it first (927), the device's sees the seam queued (1023)
    end_r = 23000 * RATE // 1000
    def aim_kssteps(n, f, prev_r):
        """the steering (or none) and the landing for beat n, or None"""
        for sk in [None] + STEER:
            save = dict(st)
            if sk:
                ra = up(max(st["last"] + 2 * G, prev_r + QF + 882 + 2 * G))
                ra_end = ra + sk[1]
                try: e = blip(at(ra), sk[0], sk[1])
                except ValueError: continue
                st.update(pos=e[2], ref=ra_end, last=ra_end)
                if ra_end + e[1] - e[0] + QF + 2 * G + 2000 > plain_r(f): st.clear(); st.update(save); continue
            rb = up(plain_r(f) + lo)
            if rb - 3072 >= st["last"] + 2 * G and plain_r(f) < end_r:
                rf = in_blip(f, rb - 3072, 7, 3072)
                if lo <= rb - rf <= hi:
                    return sk, rb, rf, save
            st.clear(); st.update(save)
        return None
    prev_r = R0
    for n, f in beats:
        if n < 4: continue
        a = aim_kssteps(n, f, prev_r)
        if a:
            sk, rb, rf, save = a; st.clear(); st.update(save)
            if sk:
                ra = up(max(st["last"] + 2 * G, prev_r + QF + 882 + 2 * G))
                place(ra, sk[0], sk[1], "(a steering blip: no beat near it)"); steers += 1
            place(rb - 3072, 7, 3072, f"beat {n}: its first pass after the DAC passes it sees the seam queued, {rb - rf} frames on: heard {e_of(7, 3072)} frames earlier by it -> not judged")
            aimed.append(n)
            prev_r = rf
        else:
            prev_r = plain_r(f)
        if plain_r(f) >= end_r: break
    # the rest-2 event: MASTER TEMPO on at key 0 (the stretcher afresh at 1.0: its first sequence plays 2707 frames, input frame for frame),
    # KEYSHIFT +6 1536 frames later; from the first splice on the input rendered before the step plays at 0.71 of the track's rate
    seq1, _ = kl_seq(65536); xs = seq1 - 2 * OVL
    r2 = None
    def rest2_at(f, lo_r):
        for c in range(up(lo_r), plain_r(f), G):
            rf = c + f - (at(c) >> 32)
            if 640 <= c + xs - rf <= 740: return c, rf
        return None
    prev_r = st["last"]
    for n, f in beats:
        if plain_r(f) <= st["last"] + 4 * G + QF + 882 or plain_r(f) > 27500 * RATE // 1000: prev_r = max(prev_r, plain_r(f)); continue
        for sk in [None] + STEER:
            save = dict(st)
            if sk:
                ra = up(max(st["last"] + 2 * G, prev_r + QF + 882 + 2 * G)); ra_end = ra + sk[1]
                try: e = blip(at(ra), sk[0], sk[1])
                except ValueError: continue
                st.update(pos=e[2], ref=ra_end, last=ra_end)
                if ra_end + e[1] - e[0] + QF + 2 * G + 3000 > plain_r(f): st.clear(); st.update(save); continue
            got = rest2_at(f, st["last"] + 2 * G)
            if got:
                st.clear(); st.update(save)
                if sk: place(up(max(st["last"] + 2 * G, prev_r + QF + 882 + 2 * G)), sk[0], sk[1], "(a steering blip: no beat near it)"); steers += 1
                got = rest2_at(f, st["last"] + 2 * G); r2 = (n, got[0], got[1]); break
            st.clear(); st.update(save)
        if r2: break
        prev_r = plain_r(f)
    if r2:
        n, c, rf = r2
        ev.extend([(ms(c), "MT     1", ""), (ms(c + G), "KEYSHIFT 6", f"beat {n}: heard {c + xs - rf} frames before the stretcher's first splice, from which it plays the input rendered before the step at 0.71 of the track's rate: rest-2")])
    return ev, f"{len(aimed)} beats aimed at (KEYSHIFT +7 for 3072 frames, the heard position moved {e_of(7, 3072)} frames ahead), {steers} steering blips, " + (f"the rest-2 event at beat {r2[0]}" if r2 else "NO rest-2 event")


def e_of(k, out):
    """a blip's move of the heard position at the landing from a clock on a whole frame (for the comments)"""
    b, a, *_ = blip(0, k, out); return a - b


def aim(kind, k, tk):
    """the events for `kind` aimed at beat k heard at tk (us), or None when that beat does not suit it: ([(ms, event, comment)], r_until)"""
    first = math.ceil(tk * RATE / 1e6 / B) * B                    # the first block end at or after the beat (frames)
    while clock_us(first) <= tk: first += B
    r_last = first - B; gap = tk - clock_us(r_last)               # the last pass before the beat, and how far before it
    r_ev = r_last - B; w = (r_ev * 1000) // RATE                  # processed one block earlier: the next publication and pass are r_last's
    gap2 = tk - clock_us(r_last - B); w2 = ((r_last - 2 * B) * 1000) // RATE   # the pass before it
    if kind == "again" and gap < 2100 and B < 512:                # (2.2 ms passes: the last one is too close for the beat to stay ahead)
        r_last, gap, w = r_last - B, gap2, w2
    if kind == "heldgone":                                        # held on the pass before the last, dropped on the last, the cancel landing after its time
        if B >= 512 or gap2 + 500 > 5000 or gap + 400 > 6500: return None
        return [(w2, f"JITTER {gap2 + 500:<5}", ""), (w, "JITTER 6500", ""),
                (w, f"POSTLATE {gap + 1500:<5}", f"beat {k} at {tk} us: held {gap2} us before it (the estimate {gap2 + 500} us ahead), then the estimate 6500 us ahead {gap} us before it (dropped), the cancel {gap + 1500} us after the decision -> sent, held, not counted")], r_last
    if kind == "gone":                                            # JITTER past it by more than the hold, the cancel landing after its time
        if gap + 400 > 6500: return None
        return [(w, "JITTER 6500", ""), (w, f"POSTLATE {gap + 1500:<5}", f"beat {k} at {tk} us: the pass {gap} us before it, the estimate 6500 us ahead (dropped), the cancel {gap + 1500} us after the decision -> sent, not counted")], r_last
    if kind == "again":                                           # JITTER short of it (still ahead, moved: posted again), the post landing after its time
        j = min(gap - 1500, 3000)
        if j < 1500: return None
        return [(w, f"JITTER {j:<5}", ""), (w, f"POSTLATE {gap + 1500:<5}", f"beat {k} at {tk} us: the pass {gap} us before it, the estimate {j} us ahead (posted again), the post {gap + 1500} us after the decision -> sent, not posted again")], r_last
    if kind == "slow":                                            # JITTER past it by at most 4.5 ms (held if judged), the decision after its time
        j = gap + 600
        if j > 4500: return None
        return [(w, f"JITTER {j:<5}", ""), (w, f"SLOWPASS {gap + 1500:<5}", f"beat {k} at {tk} us: the pass {gap} us before it, the estimate {j} us ahead (held, if judged), the decision {gap + 1500} us after the pass's start -> sent, not judged")], r_last
    if kind == "stall":
        return None
    j = gap + 300 if kind == "jitter_now" else 3000 if kind == "jitter_3" else 4500
    if not (j <= 1900 if kind == "jitter_now" else gap + 400 <= j): return None
    return [(w, f"JITTER {j:<5}", f"beat {k} at {tk} us: the estimate {j} us ahead, {gap} us before the beat -> sent on time")], r_last


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in BASE:
        print(__doc__); return 2
    prof = sys.argv[1]; global B, BLOCK_US
    B = PERIODS.get(prof, 512); BLOCK_US = B * 1e6 / RATE
    if sys.argv[2] == "--base":                                       # the session without its events, for TRACE
        open(sys.argv[3], "w").write("\n".join([f"{w:<5} {e}" for w, e in BASE[prof]] + [f"{END[prof]} END"]) + "\n"); return 0
    if prof == "trim":
        out = trim_steps(sys.argv[2])
        lines = [(w, e) for w, e in BASE[prof]] + [(w, f"{e}  # {c}" if c else e) for w, e, c in out]
        body = [f"{w:<5} {e}" for w, e in sorted(lines, key=lambda x: x[0])] + [f"{END[prof]} END"]
        open(sys.argv[3], "w").write("\n".join(HEAD[prof] + body) + "\n")
        print(f"{sum(e.startswith('PITCH') for w, e, c in out)} tempo steps and {sum(e.startswith('JITTER') for w, e, c in out)} jitters aimed at beats")
        return 0
    if prof in ("seams", "kssteps"):
        out, summary = key_blips(sys.argv[2], prof)
        lines = [(w, e) for w, e in BASE[prof]] + [(w, f"{e:<11} # {c}" if c else e) for w, e, c in out]
        body = [f"{w:<5} {e}" for w, e in sorted(lines, key=lambda x: x[0])] + [f"{END[prof]} END"]
        open(sys.argv[3], "w").write("\n".join(HEAD[prof] + body) + "\n")
        print(summary)
        return 0
    allocc = occurrences(sys.argv[2])
    out = []; last = 0; js = [1, 2, 1, 3]; jsi = 0
    for lo, hi, pattern in WINDOWS[prof]:
        occ = [o for o in allocc if lo <= o[1] <= hi]; ki = 0; i = 0
        while i < len(occ):
            k, tk = occ[i]; kind, want = pattern[ki % len(pattern)]; ev = None
            if want is not None and k != want:
                i += 1; continue
            if kind == "stall":
                first = math.ceil(tk * RATE / 1e6 / B) * B            # the first block end at or after the beat (frames)
                while clock_us(first) <= tk: first += B
                r_end = first + (js[jsi % len(js)] - 1) * B; ago = clock_us(r_end) - tk
                n = math.ceil((ago + 46000) / BLOCK_US); r0 = r_end - n * B
                if r0 > last: ev = ([((r0 * 1000) // RATE, f"STALL  {n:<5}", f"beat {k} at {tk} us: comes {ago} us before the stall ends -> superseded, counted")], r_end); jsi += 1
            else:
                a = aim(kind, k, tk)
                if a and a[1] - B > last: ev = a
            if ev:
                out.extend(ev[0]); last = ev[1]; ki += 1; i += 3
            else: i += 1
    lines = [(w, e) for w, e in BASE[prof]] + [(w, f"{e}  # {c}" if c else f"{e}  # (with the next line)") for w, e, c in out]
    lines.sort(key=lambda x: x[0])
    body = [f"{w:<5} {e}" for w, e in lines] + [f"{END[prof]} END"]
    open(sys.argv[3], "w").write("\n".join(HEAD[prof] + (TAIL if prof != "claim" else []) + body) + "\n")
    outs = [c.rsplit("-> ", 1)[1] for *_, c in out if c]
    print(f"{len(outs)} events: " + ", ".join(f"{outs.count(o)} {o}" for o in dict.fromkeys(outs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
