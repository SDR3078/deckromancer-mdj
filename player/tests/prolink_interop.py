#!/usr/bin/env python3
"""prolink_interop.py — the player on a real network against another Pro DJ Link player (Addendum 55). Two network namespaces joined by a
cable (tests/netns_pair.py): in one, the player's sim with --net (Pro DJ Link exactly as on the box: the claim of its number, kernel receive
times, the beat thread; the sim paced to the wall clock), running tests/testdata/sim_prolink.txt; in the other, tools/mdj_prolink_peer.py as
player 2: a CDJ at 128 BPM that is MASTER, and that asks for master back at 24 s. What both sides log is then checked:
  the claim: we are player 1, and player 2 sees an "MDJ" at our address;
  following: SYNC at 5 s; locked (the trace: phase within 0.01 beat; 0.03 under qemu) from 10 s; player 2, which times our beat packets by their kernel
    receive time against its own beat clock, sees them land within 5 ms of its beats, the median within 2.5 ms;
  the takeover: MASTER at 15 s sends player 2 a request, it yields and names us, we assert, it drops; while we are master our beats stay
    on its clock (the matched tempo: as above; the interval 468.75 ms, within 1 ms in the median);
  the handoff back: player 2's request at 24 s; we yield, it asserts, we drop and, our SYNC button being on, follow it again (locked);
  the beat accounting (accounting(): the same code the selftest runs, review check of F8):
    the beat thread: at least 50 beats sent, at most three later than 2 ms and one more than 20 ms late (dropped: the build machine is a
    virtual machine whose CPU can stall that long; a wrong beat is worse than none); every datagram had a kernel time; at most one beat
    superseded unsent (the clock's estimate jumped past it: dropped, counted) in a session, in every mode (Addendum 58; its review, F8),
    and as many "superseded unsent" lines in the log as the counter says;
    every beat arrives: at player 2, our beat packets more than 1.5 beats apart (by the first one's "next beat") are a gap, and the beats
    a gap lacks (its length in beats, rounded, less one) must each be a beat the player superseded — its time inside that gap — or one the
    beat thread dropped as late (the thread does not say when): a beat lost uncounted (run #11's beat 42), two lost with one counted
    (review F21), and a beat counted as superseded that player 2 received anyway — the count would let a loss elsewhere through (F21's
    second case; F17) — are failures. The superseded beat's time is its last posting's in the trace (MDJ_SIM_TRACE: "sim: beat N ... due
    T us", our CLOCK_MONOTONIC), set against player 2's receive times (its CLOCK_MONOTONIC, from its start) by the offset that lines up
    our postings with the beats it received (within 3 ms, the median of them).
usage: prolink_interop.py [--arm|--tsan] PLAYER STICK WORKDIR   (root: namespaces; STICK: a stick layout with track 134)
       prolink_interop.py --selftest   (no root: the beat accounting above, accounting() itself, on made-up sessions — two missing beats in one
         gap are two, a second superseded beat fails in every mode, a beat counted as superseded that arrived fails — each case failing the
         way the review found the checker let it through; one just past each tolerance, which a widened bound lets through: four beats
         dropped in a slow session (3 allowed), a counted beat 140 ms from one received (150 ms), a beat received twice 0.4 beat apart
         (half a beat; Addendum 58 seventh review gate-10); and, since its eighth review (gate-5), a counted beat that is neither near
         one player 2 received nor inside a gap of its stream, one with no posting in the trace, and a gap of 1.58 beats. What the
         selftest's counts pin, and what they do not, is in selftest()'s docstring; the check's text in docs/gate-checks.md says
         the same)
       prolink_interop.py --check [--arm|--tsan] WORKDIR   (no root: every check above again on a session already run, its WORKDIR's
         net.out and peer.jsonl)
  --arm: PLAYER is the ARMv5 build, run under qemu-arm-static -strace (every syscall it makes, threads included, goes to
         WORKDIR/net.strace for tests/syscall_audit.py --extra). The same checks, the timing ones wider: qemu-user implements neither
         SO_TIMESTAMPNS option, so the player times the master's beats by when it read them (a few ms late), as the box would only if its
         kernel refused the option too.
  --tsan: PLAYER is a ThreadSanitizer build: the beat thread against the main loop on a real network, race-free with no suppression
         (no ThreadSanitizer report in its log); the timing checks as wide as under qemu (the instrumented code is slower).
Exit code: the number of failed checks; 77 when this machine cannot make namespaces (not root, no unshare/nsenter)."""
import bisect, json, os, re, shutil, statistics, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)                                             # (python3 -I leaves the script's folder off the path)
sys.dont_write_bytecode = True                                       # (and ignores PYTHONDONTWRITEBYTECODE)
import netns_pair                                                    # noqa: E402
SUPERSEDED_MAX = 1                                                   # beats superseded unsent allowed in a session, in every mode (review F8)
STATS = re.compile(r"(\d+) without a kernel time; beats sent (\d+), late \(> 2 ms\) (\d+), dropped (\d+), latest (\d+) us; superseded unsent (\d+), held (\d+)")
POSTED = re.compile(r"^sim: beat (-?\d+) \(\d/4\) due (\d+) us")
SUPER = re.compile(r"^sim: beat (-?\d+) superseded unsent: the clock jumped (-?\d+) us past it \(dropped, counted: (\d+)\)$")


def allowed(loose):
    """the beat thread's and the player's counted losses a session may have: (later than 2 ms or None: any, dropped as late, superseded)"""
    return (None if loose else 3), (3 if loose else 1), SUPERSEDED_MAX


def beat_gaps(rb):
    """our beat packets at player 2 more than 1.5 beats apart (by the first one's 'next beat'): (at s, ms, the beats the gap lacks: its
    length in beats, rounded, less one, the time it starts, the time it ends); and the beats missing in all (review F21: two lost in a row
    are one gap and two beats)"""
    gaps = [(round(a["at"], 3), round((b["at"] - a["at"]) * 1000, 1), round((b["at"] - a["at"]) * 1000 / (a.get("next_ms") or 500)) - 1, a["at"], b["at"])
            for a, b in zip(rb, rb[1:]) if (b["at"] - a["at"]) * 1000 > 1.5 * (a.get("next_ms") or 500)]
    return gaps, sum(g[2] for g in gaps)


def clock_offset(dues, rb):
    """player 2's clock less ours (s): the offset that puts the most of our postings (due, us) within 3 ms of a beat it received, refined
    to the median over those; (offset, how many lined up), or (None, 0)"""
    ats = sorted(r["at"] for r in rb); best = (0, None)
    if not dues or not ats: return None, 0
    def near(c, tol):
        out = []
        for d in dues:
            x = d / 1e6 + c; i = bisect.bisect_left(ats, x)
            j = min((k for k in (i - 1, i) if 0 <= k < len(ats)), key=lambda k: abs(ats[k] - x))
            if abs(ats[j] - x) < tol: out.append(ats[j] - d / 1e6)
        return out
    for a in ats[:8]:
        for d in dues:
            n = len(near(a - d / 1e6, 0.003))
            if n > best[0]: best = (n, a - d / 1e6)
    if best[1] is None: return None, 0
    m = near(best[1], 0.003); return statistics.median(m), len(m)


def accounting(out, rb, loose):
    """the beat thread's and the player's counts against what player 2 received (the docstring's beat accounting): ([failures], numbers)"""
    fails = []
    st = next((l for l in out if l.startswith("sim: prolink: ")), "")
    m = STATS.search(st)
    if not m:
        return ["no Pro DJ Link statistics line"], None
    nots, sent, late, dropped, latest, superseded, held = map(int, m.groups())
    late_max, drop_max, sup_max = allowed(loose)
    if not (sent >= 50 and (late_max is None or late <= late_max) and dropped <= drop_max):   # (a virtual machine's vCPU can stall 20 ms: one beat dropped then is the design)
        fails.append(f"the beat thread: {sent} sent, {late} later than 2 ms, {dropped} dropped")
    if superseded > sup_max:                                         # (Addendum 58; review F8)
        fails.append(f"{superseded} beat(s) superseded unsent (the clock's estimate jumped past them: a stall of the player; at most {sup_max} in every mode)")
    # each superseded beat: its last posting's due time, from the trace
    due = {}; sups = []
    for l in out:
        if p := POSTED.match(l): due[int(p.group(1))] = int(p.group(2))
        elif s := SUPER.match(l): sups.append((int(s.group(1)), due.get(int(s.group(1)))))
    if len(sups) != superseded:
        fails.append(f"the statistics line counts {superseded} beat(s) superseded, the log names {len(sups)}: {[k for k, _ in sups][:6]}")
    gaps, missing = beat_gaps(rb)
    dups = [(round(a["at"], 3), round((b["at"] - a["at"]) * 1000, 1)) for a, b in zip(rb, rb[1:]) if (b["at"] - a["at"]) * 1000 < 0.5 * (a.get("next_ms") or 500)]
    if dups:                                                         # (runs #11-#14: never under 0.91 beat apart; a loss is ~1.9)
        fails.append(f"player 2 received our beats less than half a beat apart (at s, ms): {dups[:6]}: a beat sent twice (review F17)")
    off, lined = clock_offset(sorted(due.values()), rb)
    left = [g[2] for g in gaps]                                      # the beats each gap lacks, less those superseded in it
    for k, d in sups:
        if d is None or off is None:
            fails.append(f"beat {k} superseded: " + ("its posting is not in the trace" if d is None else "our postings and player 2's beats do not line up (no clock offset)")); continue
        x = d / 1e6 + off; nearest = min((abs(r["at"] - x) for r in rb), default=9)
        g = next((i for i, g in enumerate(gaps) if g[3] < x < g[4]), None)
        if nearest < 0.15 or g is None:
            fails.append(f"beat {k} counted as superseded, but player 2 received a beat {nearest * 1000:.1f} ms from its time (not lost: the count would let a loss elsewhere through — review F21, F17)")
        elif left[g] > 0: left[g] -= 1
    unexplained = sum(left)
    if len(rb) < 40 or unexplained > dropped:
        fails.append(f"player 2 received {len(rb)} beats from us; gaps of more than 1.5 beats (at s, ms, beats missing): {[g[:3] for g in gaps][:6]}, {missing} missing, "
                     f"{missing - unexplained} of them superseded in their gap; beats dropped as late: {dropped}, superseded: {superseded}")
    return fails, dict(nots=nots, sent=sent, late=late, dropped=dropped, latest=latest, superseded=superseded, held=held, gaps=gaps, missing=missing, lined=lined)


def selftest():
    """accounting() on made-up sessions: 57 beats 468.75 ms apart, posted on our clock, received by player 2 on its own (an offset of
    -1000.5 s), some lost; the statistics line and the trace's 'superseded unsent' lines as the player writes them. A session on which
    accounting() raises is a failure of its own, so a dropped rule gives a FAIL line, not a traceback.
    Measured by the eighth review's fix round and its fix-up round, which dropped each rule of accounting() and of clock_offset() and
    each arm of them in turn (its controlling `if` made False) and moved each bound, 67 edits in all with the eighth review's gate
    reviewer's 25; 54 fail the selftest and the 13 rows that do not are the 10 distinct edits named below:
      - each of these has a session only it catches, so dropping it fails the selftest: the statistics-line guard; the beat thread's
        three limits (50 sent, the late count, the dropped count) together and one by one; the superseded limit; the count against the
        log's own lines; the beat-sent-twice rule; the no-posting arm; the superseded rule and both its arms (a beat player 2 received
        anyway, and one neither near a received beat nor inside a gap -- gate-5); a superseded beat no longer explaining a beat its gap
        lacks; the 40-beat minimum at player 2 and the unexplained-loss rule; and the bounds SUPERSEDED_MAX, the slow sessions' late
        and dropped limits, the native dropped limit, the gap rule's 1.5 beats and its use of the posting's own "next beat", a gap's
        missing count less one, the half-beat rule and the 150 ms received-anyway rule.
    Not pinned by the counts, and nothing else is claimed:
      - three guards and a default no session can reach, so dropping any of them changes no verdict: the no-offset half of the
        no-posting arm (unreachable while the beat has a posting: the offsets are computed from the postings, and an empty receive
        list fails the 40-beat rule first); clock_offset()'s empty-input return and its no-offset return (the seed pair always lines
        up with itself, so `best[1]` is None only when the empty-input return has already fired); and accounting()'s `default=9` for
        the nearest received beat (with 0 the superseded rule still fires, there being no gap either). The last three are the
        adversarial checker's G-chk1-6: unnoticed by the sweep and, until now, named in neither list.
      - clock_offset()'s 3 ms search tolerance (both uses), its eight-beat seed and its median (the two tolerances §15 carries as
        left for later, G-chk-2 and G-chk-3).
      - a bound moved by less than its session's margin: 150 to 149 ms, half a beat to 0.41 (the sessions sit at 140 ms and 0.4).
      - the selftest's own three standalone checks, which no session can pin."""
    fails = 0
    raised = []
    def acc(out, rb, loose):                                         # (a rule dropped: its own FAIL line and a failure, not a traceback)
        try: return accounting(out, rb, loose)
        except Exception as e: raised.append(f"{type(e).__name__}: {e}"); return [f"accounting() raised {type(e).__name__}: {e}"], None
    # (what, lost at player 2, beats superseded (named in the log), dropped as late, passes natively, passes loose)
    cases = [("nothing lost", (), (), 0, True, True),
             ("one lost, uncounted (run #11's beat 42)", (20,), (), 0, False, False),
             ("one lost, dropped as late", (20,), (), 1, True, True),
             ("one lost, superseded", (20,), (20,), 0, True, True),
             ("two lost in a row, one superseded (review F21: one gap)", (20, 21), (20,), 0, False, False),
             ("two lost in a row, one superseded, one dropped as late", (20, 21), (21,), 1, True, True),
             ("three lost in a row, one superseded, one dropped", (20, 21, 22), (20,), 1, False, False),
             ("beat 30 arrived but counted as superseded, beat 40 lost uncounted (review F21's M5)", (40,), (30,), 0, False, False),
             ("beat 30 arrived but counted as superseded, nothing lost (F17: the claim)", (), (30,), 0, False, False),
             # (Addendum 58 eighth review gate-5) the superseded rule's other arm: the beat is not near one player 2 received, but no
             # gap in its stream holds its time either, so nothing it counted explains a loss -- F21's own class, and it had no case
             ("beat 30 counted as superseded, its posting 200 ms from any beat player 2 received and no gap in its stream", (), (30,), 0, False, False, {"shift": {30: 0.2}}),
             ("beat 30 counted as superseded with no posting of it in the trace", (), (30,), 0, False, False, {"nopost": (30,)}),
             ("two lost, both superseded (review F8: one per session in every mode)", (20, 30), (20, 30), 0, False, False),
             ("two lost, dropped as late (the slow sessions allow 3, natively 1)", (20, 30), (), 2, False, True),
             ("beat 30 arrived but counted as superseded, its last posting 1 ms after it arrived, inside the gap beat 31's loss opens "
              "(the second check's M5b: only the 150 ms rule sees it)", (31,), (30,), 0, False, False, {"shift": {30: 0.001}}),
             ("beat 25 received twice, 2 ms apart (F17: a beat sent twice)", (), (), 0, False, False, {"dup": 25}),
             # one just past each tolerance the cases above leave loose (Addendum 58 seventh review gate-10: the slow sessions' 3 dropped
             # raised to 9, the 150 ms rule narrowed to 10 ms and the half beat to 0.1 beat, and the selftest still passed)
             ("four lost, dropped as late (one more than the slow sessions' 3)", (10, 20, 30, 40), (), 4, False, False),
             ("beat 30 arrived but counted as superseded, its last posting 140 ms after it arrived, inside the gap beat 31's loss opens "
              "(10 ms inside the 150 ms rule)", (31,), (30,), 0, False, False, {"shift": {30: 0.140}}),
             ("beat 25 received again 0.4 beat after it (a beat sent twice, 0.1 beat inside the half-beat rule)", (), (), 0, False, False,
              {"dup": 25, "dup_at": 0.0004 + 0.4 * 0.46875}),
             # (the eighth review's fix round) a gap of 1.58 beats, between the 1.5 the rule uses and the 2 a lost beat makes: the
             # bound is the posting's own "next beat" (469 ms), not 500
             ("beat 20 lost, every beat from 21 on received 197.5 ms earlier: one gap of 740 ms, one beat missing", (20,), (), 0, False, False,
              {"rb_shift": (21, -0.1975)})]
    for what, lost, sup, dropped, native, loose_ok, *x in cases:
        ex = x[0] if x else {}
        base = 4007395.0                                             # (s, our clock)
        out = []
        for i in range(57):
            if i not in ex.get("nopost", ()):                        # ("nopost": its posting left out of the trace)
                out.append(f"sim: beat {i} ({i % 4 + 1}/4) due {round((base + i * 0.46875 + ex.get('shift', {}).get(i, 0)) * 1e6)} us, next 469 ms, bpm 128.00, pitch +0.00%, frame {i * 20672}")
            if i in sup: out.append(f"sim: beat {i} superseded unsent: the clock jumped 11609 us past it (dropped, counted: {sup.index(i) + 1})")
        sent = 57 - len(lost) + sum(k not in lost for k in sup)
        out.append(f"sim: prolink: rx 297 tx 171 (0 failed), 0 unparsed, 0 without a kernel time; beats sent {sent}, late (> 2 ms) 0, dropped {dropped}, latest 75 us; superseded unsent {len(sup)}, held 0")
        sh = ex.get("rb_shift", (99, 0))                             # ("rb_shift": player 2 received every beat from N on this much later)
        rb = [dict(at=base - 1000.5 + i * 0.46875 + 0.0004 + (sh[1] if i >= sh[0] else 0), next_ms=469) for i in range(57) if i not in lost]
        if "dup" in ex: rb = sorted(rb + [dict(at=base - 1000.5 + ex["dup"] * 0.46875 + ex.get("dup_at", 0.0024), next_ms=469)], key=lambda r: r["at"])
        if not lost and not sup and not dropped and not ex: out0, rb0 = out, rb    # (the clean session: the figures below are changed on it)
        for loose, want in ((False, native), (True, loose_ok)):
            f, _ = acc(out, rb, loose)
            if (not f) != want:
                fails += 1; print(f"  FAIL {what} ({'loose' if loose else 'native'}): {'passes' if not f else 'fails: ' + '; '.join(f)}")
    def edit(stat, n):                                               # (the clean session's log with one figure of its statistics line changed)
        return [re.sub(re.escape(stat) + r" \d+", f"{stat} {n}", l) if l.startswith("sim: prolink: ") else l for l in out0]
    figs = (("49 beats sent", edit("beats sent", 49), rb0, (False, False)), ("4 beats later than 2 ms", edit("late (> 2 ms)", 4), rb0, (False, True)),
            ("39 beats at player 2", out0, rb0[:39], (False, False)))  # (counted in the summary line, as the sessions are: the leg pins both)
    for what, o, r, want in figs:
        for loose, w in zip((False, True), want):
            f, _ = acc(o, r, loose)
            if (not f) != w: fails += 1; print(f"  FAIL {what} ({'loose' if loose else 'native'}): {'passes' if not f else 'fails'}")
    f, _ = acc(["sim: prolink: (none)"], [], False)
    if not f: fails += 1; print("  FAIL a session without the statistics line passes")
    out1 = [l.replace("superseded unsent 0,", "superseded unsent 1,") if l.startswith("sim: prolink: ") else l for l in out]   # (the last session's log, counting one without naming it)
    f, _ = acc(out1, rb, True)
    if not any("the log names 0" in x for x in f): fails += 1; print("  FAIL a superseded count without its 'superseded unsent' line passes")
    if allowed(True)[2] != 1 or allowed(False)[2] != 1:
        fails += 1; print("  FAIL more than one superseded beat allowed in a mode")
    for r in raised:                                                 # accounting() must not raise on any of the sessions above
        fails += 1; print(f"  FAIL accounting() raised {r}")
    print("prolink_interop selftest: " + (f"passed ({len(cases)} sessions and {len(figs)} figures changed on the clean one, each natively and with the slow sessions' limits; a session "
                                          "without the statistics line, a count without its log line)" if not fails else f"{fails} failure(s)")); return 1 if fails else 0


TRACE = re.compile(r"sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos \d+ playing (\d) .* pitch (-?\d+) sync (\d) master (\d) key (-?\d+) bpm (\d+) err (-?\d+) locked (\d) num (\d+) mh (-?\d+) req (\d+)")


def check(w, arm, tsan, rc):
    """every check of a session run in WORKDIR w (net.out, peer.jsonl); rc: the sim's exit code. Returns the number of failures."""
    out = open(os.path.join(w, "net.out"), encoding="utf-8", errors="replace").read().splitlines()
    pj = [json.loads(l) for l in open(os.path.join(w, "peer.jsonl"))]
    fails = []; OFF, MED, ERR = (20.0, 12.0, 0.03) if arm or tsan else (5.0, 2.5, 0.01)   # (under qemu the master's beats are timed when the sim's 11.6 ms block reads them)
    loose = arm or tsan

    def has(pat):
        return any(re.search(pat, l) for l in out)

    def need(cond, msg):
        if not cond:
            fails.append(msg)

    need(rc == 0, f"the sim exited {rc}")
    need(not tsan or not any("ThreadSanitizer" in l for l in out), "ThreadSanitizer reported a race")
    need(has(r"^prolink: we are player 1 "), "the player did not claim number 1")
    need(has(r"^prolink: player 2 \(CDJ-2000nexus\) at 169\.254\.10\.2"), "the player did not hear player 2's status")
    tr = []
    for l in out:
        m = TRACE.search(l)
        if m:
            t, ev, a1, a2, playing, pitch, sync, master, key, bpm, err, locked, num, mh, req = m.groups()
            tr.append(dict(t=int(t), ev=ev, playing=int(playing), pitch=int(pitch) / 65536, sync=int(sync), master=int(master), err=int(err) / 65536, locked=int(locked)))
    win = lambda lo, hi: [e for e in tr if lo <= e["t"] <= hi]
    f1, ms, f2 = win(10000, 14500), win(16000, 23000), win(26000, 29500)
    need(f1 and all(e["sync"] and not e["master"] and (e["locked"] or loose) and abs(e["err"]) < ERR for e in f1),
         f"not locked to player 2 from 10 s: {[(e['t'], e['sync'], e['locked'], round(e['err'], 4)) for e in f1 if not (e['locked'] and abs(e['err']) < ERR)][:4]}")
    need(has(r"^sync: MASTER: asking player 2 \(CDJ-2000nexus\) to hand it over") and has(r"^sync: player 2 \(CDJ-2000nexus\) yields master")
         and has(r"^sync: master taken \(handoff with player 2\)"), "the takeover by request is not in the player's log")
    need(ms and all(e["master"] for e in ms), f"not master from 16 to 23 s: {[(e['t'], e['master']) for e in ms if not e['master']][:4]}")
    need(has(r"^sync: player 2 \(CDJ-2000nexus\) asks for master: handing it over") and has(r"^sync: master moved to player 2 \(CDJ-2000nexus\): our SYNC is on, we follow it"),
         "the handoff back is not in the player's log")
    need(f2 and all(e["sync"] and not e["master"] and (e["locked"] or loose) and abs(e["err"]) < ERR for e in f2),
         f"not following player 2 again by 26 s: {[(e['t'], e['sync'], e['master'], e['locked'], round(e['err'], 4)) for e in f2][:4]}")
    # player 2's side
    ev = lambda name: [r for r in pj if r["ev"] == name]
    need(any(r.get("number") == 1 and r.get("name") == "MDJ" and r.get("ip") == "169.254.10.1" for r in ev("device")), "player 2 never saw an MDJ as player 1 at 169.254.10.1")
    need(any(r.get("number") == 1 and r.get("sync") == 1 for r in ev("status")), "player 2 never saw our SYNC flag")
    rq = [r for r in ev("rx_request") if r.get("frm") == 1]
    need(len(rq) == 1 and 14.5 <= rq[0]["t"] <= 17.0, f"player 2's takeover requests from us: {[(r['t']) for r in rq]}")
    need(any(r.get("to") == 1 for r in ev("tx_yield")) and any(r.get("to") == 1 for r in ev("master_dropped")), "player 2 did not yield to us and drop master")
    need(any(r.get("to") == 1 for r in ev("tx_request")) and any(r.get("frm") == 1 and r.get("yield_") == 1 for r in ev("rx_response"))
         and any(r.get("named_by") == 1 for r in ev("master_taken")), "the request back: our yield and its takeover are not in player 2's log")
    rep = lambda lo, hi: [r["players"]["1"] for r in ev("report") if lo <= r["t"] <= hi and "1" in r["players"]]
    def steady(offs, n):                                                 # (the median, 85 % within OFF, none past 4 x OFF: a build machine has hiccups the box will not)
        return len(offs) >= n and abs(statistics.median(offs)) < MED and sum(abs(o) < OFF for o in offs) >= 0.85 * len(offs) and all(abs(o) < 4 * OFF for o in offs)
    o1 = [o for p in rep(10.5, 14.8) for o in p["offsets_ms"]]
    need(steady(o1, 6), f"our beats against player 2's clock while following: {o1}")
    om = [o for p in rep(16.5, 23.5) for o in p["offsets_ms"]]; iv = [x for p in rep(17.5, 23.5) for x in p["beat_iv_ms"]]
    need(steady(om, 8), f"our beats against player 2's clock while we are master (the matched tempo): {om}")
    need(len(iv) >= 8 and statistics.median(abs(x - 468.75) for x in iv) < 1 and sum(abs(x - 468.75) < 2 for x in iv) >= 0.85 * len(iv), f"our beat interval while master: {iv}")
    o2 = [o for p in rep(26.5, 30.0) for o in p["offsets_ms"]]
    need(steady(o2, 4), f"our beats against player 2's clock after the handoff back: {o2}")
    # the beat accounting: the beat thread, the superseded beats, every beat arriving (accounting(), as the selftest runs it)
    rb = [r for r in ev("rx_beat") if r.get("frm") == 1]
    acc_fails, n = accounting(out, rb, loose)
    fails.extend(acc_fails)
    if n:
        need(n["nots"] == 0 or arm, f"{n['nots']} datagram(s) without a kernel receive time")
    if fails:
        print(f"PRO DJ LINK INTEROP FAILED ({netns_pair.IN_REAL_TIME}):")
        for f in fails:
            print("  " + f)
        return len(fails)
    print(f"prolink interop{' (ARMv5 under qemu-arm: read times, not kernel times)' if arm else ' (ThreadSanitizer build: no race)' if tsan else ''}: player 1 claimed; locked to player 2 (a CDJ stand-in at 128 BPM) after SYNC, our beats {min(o1):+.2f}..{max(o1):+.2f} ms "
          f"(median {statistics.median(o1):+.2f}) from its beats by their kernel receive time; MASTER by request (it yielded and dropped), our beats "
          f"{min(om):+.2f}..{max(om):+.2f} ms on its clock at {min(iv):.2f}..{max(iv):.2f} ms a beat; its request back yielded, followed again "
          f"({min(o2):+.2f}..{max(o2):+.2f} ms); beat thread: {n['sent']} sent, {n['late']} later than 2 ms (latest {n['latest']} us){'' if arm else ', every datagram kernel-timed'}; {n['superseded']} superseded, {n['held']} held; "
          f"player 2 received {len(rb)} beats ({n['lined']} lined up with our postings), {len(n['gaps'])} gap(s) over 1.5 beats ({n['missing']} missing)")
    return 0


def main():
    args = sys.argv[1:]
    if args == ["--selftest"]:
        return selftest()
    replay = bool(args) and args[0] == "--check"
    if replay:
        args = args[1:]
    arm = bool(args) and args[0] == "--arm"; tsan = bool(args) and args[0] == "--tsan"
    if arm or tsan:
        args = args[1:]
    if replay:
        if len(args) != 1:
            print(__doc__); return 2
        return check(args[0], arm, tsan, 0)
    if len(args) != 3:
        print(__doc__); return 2
    player, stick, w = args
    if os.geteuid() != 0 or not shutil.which("unshare") or not shutil.which("nsenter"):
        print("prolink_interop: needs root, unshare and nsenter (network namespaces): skipped"); return 77
    shutil.rmtree(w, ignore_errors=True); os.makedirs(os.path.join(w, "sysnet", "eth0")); os.makedirs(os.path.join(w, "shots"))
    shutil.copytree(stick, os.path.join(w, "stick"), symlinks=True)
    na, nb = netns_pair.own_names("mdjA", "mdjB")
    netns_pair.up(na, nb)                                            # (a failed `up` takes down what it made)
    peer = None
    try:
        with open(os.path.join(w, "peer.out"), "w") as po:
            peer = subprocess.Popen(["nsenter", f"--net={netns_pair.ns_path(nb)}", sys.executable, "-I", os.path.join(ROOT, "tools", "mdj_prolink_peer.py"), "--iface", "eth0",
                                     "--number", "2", "--json", os.path.join(w, "peer.jsonl"), "player", "--bpm", "128", "--master", "--seconds", "32", "--request-at", "24"],
                                    stdout=po, stderr=subprocess.STDOUT)
            time.sleep(0.3)
            with open(os.path.join(w, "net.out"), "w") as so:
                env = dict(os.environ, MDJ_SIM_TRACE="1")
                sim = subprocess.run(["nsenter", f"--net={netns_pair.ns_path(na)}"] + (["qemu-arm-static", "-strace", "-D", os.path.join(w, "net.strace")] if arm else []) + [player, "--sim", os.path.join(w, "net.raw"), os.path.join(HERE, "testdata", "sim_prolink.txt"),
                                      "--stick", os.path.join(w, "stick"), "--shots", os.path.join(w, "shots"), "--net", os.path.join(w, "sysnet")],
                                     stdout=so, stderr=subprocess.STDOUT, env=env, cwd=os.path.dirname(HERE), timeout=120)
            peer.wait(timeout=60)
    finally:
        if peer is not None and peer.poll() is None:                      # (the sim timed out or failed: the stand-in does not outlive the run — review note)
            peer.kill(); peer.wait()
        netns_pair.down(na, nb)
    return check(w, arm, tsan, sim.returncode)


if __name__ == "__main__":
    sys.exit(main())
