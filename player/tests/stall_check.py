#!/usr/bin/env python3
"""stall_check.py — our beat packets against when the beats are heard (Addendum 56 §5, the skipped beat; Addendum 58 and its review: F4,
F5, F17, F18, F34, F35, and the check of its fixes), from the sim's trace with MDJ_SIM_TRACE=1 and MDJ_SIM_BLOCKS=1, on the stick layout.
The truth is the model's own (review F35: not a beat's own send time): MDJ_SIM_BLOCKS has the sim log each period as the output clock
records it ("sim: block R from H n N sf S loop L LS LE": output frames R.. play source frames from H at S/65536 a frame, folded into
the loop), and each output frame is heard the buffer ("sim: blocks: heard Q frames after they are written") and sync_trim_us later.
STALL, JITTER, POSTLATE and SLOWPASS move only the clock's estimate or the main loop's timing, never the audio, so a beat's source frame
(its posting's "frame F") is heard at the output frame that plays it: (R + (F-H)*65536/S + Q) / 44100 s + sync_trim_us — every time it
plays, in a loop. Each beat sent (the sim's stand-in for the beat thread takes the post from the player's mailbox by the thread's own
claim, at its due time, and logs it) or superseded is matched to the time its frame is heard nearest its due.
  stall_check.py TRACE SCRIPT   SCRIPT: tests/testdata/sim_stalls.txt or sim_stalls_loop.txt (events aimed at beats by stall_gen.py):
    * none sent early or late: every beat sent within 1.05 ms before (the sim's clock counts whole milliseconds, so a due time computed
      on it is up to 1 ms early) and 1.55 ms after it is heard (a tempo step leaves the estimate up to 0.7 ms out);
    * none lost uncounted: no two beats in a row (sent or counted as superseded, by when they are heard) more than 1.5 beats apart, and
      outside a loop no beat number skipped; none both sent and counted, none sent twice;
    * each event met the outcome its script line names: STALL -> superseded, counted (the catch-up moved the estimate a period, 11.6 ms,
      past the pending beat: more than the hold, MDJ_PL_BEAT_HOLD_US); JITTER -> sent on time (the estimate moved past the pending beat
      by less than the hold, or the beat is not heard yet: it is kept — the trace says so — and goes at its time, as it is heard: the
      estimate's error is not in the audio); 6 or more of each (Addendum 58's check wanted 3 sent at once and 6 superseded: the review's
      check of the fixes), so a change of the player's timing that moves the events off their beats is noticed (regenerate the script
      with tests/stall_gen.py);
    * the counters: the last "held: N" and "counted: N" are the numbers of beats held and sent, and superseded.
  stall_check.py --trim TRACE SCRIPT [--moved N] [--seams N] [--unjudged N]   run with sync_trim_us set (review F4): the checks above against the TRIMMED
    heard time; none superseded; the walk passed at least 5 beats before they were heard ("not heard yet": the window the trim opens,
    where Addendum 58's rule sent the beat at once, up to the trim early, and the one before it lost it). SCRIPT tests/testdata/sim_trim.txt:
    its JITTER events (6.5 ms: more than the hold, but the beat is not heard yet) sent on time; with --moved, N of the beats passed before
    they were heard or more were posted again first, their time moved by a tempo step (TSan run #12's beat 14). SCRIPT sim_seams.txt, with
    --seams: N of them or more judged with their successor past a seam of the stretcher, a stretch of the output clock after the first
    (the trace's "stretch K", K > 0, on a "held" or "not heard yet" line: the check of the review's fixes — the rule looked in the first
    stretch only and cancelled the beat); --unjudged: N or more beats left unjudged, the successor heard past a seam or at a stretcher's
    transient rate (the trace's "not judged" lines: Addendum 58's second review S2, and its third review: the heard time came out 6-45 ms
    early and an on-time beat was dropped as superseded), which --seams does not count (they are not judged: the fourth review, boot4-6).
  stall_check.py --claim TRACE SCRIPT   SCRIPT: tests/testdata/sim_claim.txt, run with MDJ_SIM_PERIOD=96 (review F17: the beat thread
    sends a pending beat between the main loop's decision and its post): the first checks above, the counters, and each event's outcome:
    POSTLATE with a beat dropped -> sent, not counted ("had gone ... not counted"); with a beat held on the pass before -> sent, held, not
    counted (the held count is not taken back: it went at its time); POSTLATE with a beat posted again -> sent, not posted again (it would
    have gone twice); SLOWPASS -> sent, not judged (the decision on the clock read again, not the pass's start, after the beat went); 4 or
    more of each.
  stall_check.py --rate TRACE SCRIPT   SCRIPT: tests/testdata/sim_stalls_rate*.txt (Addendum 58's fourth review, player4-1): a STALL
    with a rate change inside its window, a fader step (PITCH) or a jog nudge (JOG), master tempo off: the first checks above, the
    counters, and every aimed stall's beat superseded and counted, as without the change (a stretch-0 rate check that took the
    nudge or the step for the stretcher's transient kept the beat and sent it as late as the stall).
  stall_check.py --sync TRACE   tests/testdata/sim_stalls_sync.txt (a follower, SYNC to the sim's player 2, stalls of 5 to 12 blocks): a
    characterisation of the phase control under the same stalls, which no fix of Addendum 58 or its review changes — locked before the
    stalls (under 0.01 beat); after each stall locked again within 250 ms and so until the next; the pitch inside the hold band around
    128/122 (1.6 %) throughout. The estimate's fall during a catch-up is an error the audio does not have: the phase control may react to
    it, briefly, and no more (Addendum 58 measured: under 0.01 beat again 58 to 134 ms on, the pitch at most 1.50 %).
  stall_check.py --trim ... [--early N]   up to N sent beats may be sent early by at most 2 ms (due - heard in [-2000, -1050) us,
    EARLY_TOL_US): the §1.7 residual at a tempo or key step with the stretcher on. A beat sent late, or more than 2 ms early, fails as
    without --early, and so do more than N early ones (the seventh review's gate-5: any N beats passed, late or early, by any amount).
    Default 0, so no other --trim leg changes. The leg still fails on any superseded or lost beat (Addendum 58 review whole-4: at the
    gate's pass rate the ks_mtoff session separates the master-tempo-only band from the tree, which supersedes none but sends one beat
    1.2 ms early).
  stall_check.py --selftest   synthetic traces, each planting one defect the gate relies on this checker to catch, and clean traces it
    must pass; a plant counts only when its own rule, and no other, fails it, and a plant that raises is a FAIL line, not a traceback.
    Prints the counts, a leg pins them. What they pin, and what they do not, is in selftest()'s docstring; the gate leg's text and
    player/README.md's row say the same, and no more than the eighth review's fix round and its fix-up round measured by dropping
    each rule in turn, severing each mode's use of each shared rule, and walking each bound value by value past its plant.
Exit 0 = passed."""
import re, sys
RATE = 44100
EARLY_US, LATE_US = 1050, 1550                                  # (the old check's 2.05 ms either way was against beat 1's own send time, 0.47 ms early: 1.58 ms late)
EARLY_TOL_US = 2000                                             # --trim --early N: a tolerated beat is sent early by at most this (the §1.7 residual, 1.2 ms; gate-5)
MIN_AIMS = 6                                                    # events of each outcome a stall session aims at (STALL, JITTER)
MIN_CLAIM = 4                                                   # ... and the claim session (each of its four: second review S14)
BLOCKS = re.compile(r"^sim: blocks: heard (\d+) frames after they are written, sync_trim_us (-?\d+)$")
BLOCK = re.compile(r"^sim: block (\d+) from (\d+) n (\d+) sf (-?\d+) loop (\d) (\d+) (\d+)$")
POSTED = re.compile(r"^sim: beat (-?\d+) \((\d)/4\) due (-?\d+) us, next (\d+) ms, .*, frame (\d+)$")
SENT = re.compile(r"^sim: beat (-?\d+) sent \(due (-?\d+) us\)$")
HELD = re.compile(r"^sim: beat (-?\d+) held: the clock moved (-?\d+) us past it, .*, stretch (\d+): it goes at its time \(held: (\d+)\)$")
UNHEARD = re.compile(r"^sim: beat (-?\d+) not heard yet \(in (\d+) us by the latest estimate, moved (-?\d+) us, stretch (-?\d+)\): it goes at its time$")
UNJUDGED = re.compile(r"^sim: beat (-?\d+) not judged: its successor is heard past a seam of the output clock or at the stretcher's transient rate \(heard (\d+) us ago by it, moved (-?\d+) us, stretch (-?\d+)(?:, stretch 0's rate off the tempo)?\): it goes at its time$")   # (third review rest-6)
SUPER = re.compile(r"^sim: beat (-?\d+) superseded unsent: the clock jumped (-?\d+) us past it \(dropped, counted: (\d+)\)$")
GONE = re.compile(r"^sim: beat (-?\d+) had gone when the clock jumped (-?\d+) us past it: not counted$")
NOREPOST = re.compile(r"^sim: beat (-?\d+) had gone: not posted again$")
AT_ONCE = re.compile(r"^sim: beat (-?\d+) sent at once")
STALL = re.compile(r"^sim: stall of (\d+) period\(s\) at (\d+) ms")
LOOPEV = re.compile(r"^sim: ev \d+ (LOOP|LOOP_EXIT) ")
OUTCOMES = ("sent on time", "superseded, counted", "sent, not counted", "sent, not posted again", "sent, not judged", "sent, held, not counted")
AIM = re.compile(r"^\d+\s+(STALL|JITTER|POSTLATE|SLOWPASS)\s+\d+\s+# beat (-?\d+) at (\d+) us(?: \(\+0 trim\))?: .* -> (" + "|".join(OUTCOMES) + r")$")
EV = re.compile(r"sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos \d+ playing (\d) .* pitch (-?\d+) sync (\d) master (\d) key (-?\d+) bpm (\d+) err (-?\d+) locked (\d) ")


class Trace:
    """the trace in order: the output clock's records (the truth) and what became of each beat posted"""
    def __init__(self, path):
        self.q = None; self.trim = 0; self.blocks = []; self.events = []; self.held_n = self.sup_n = None
        self.unheard = self.moved_unheard = self.at_once = self.loops = self.seamed = self.unjudged = 0
        cur = None                                                     # the beat posted last (its occurrence): index, due, frame, next ms, held, not heard yet, posts
        for l in (path if isinstance(path, list) else open(path, encoding="utf-8", errors="replace").read().splitlines()):   # a list of lines: the --selftest's synthetic traces
            if m := BLOCK.match(l):
                r, h, n, sf, lp, ls, le = map(int, m.groups())
                if sf > 0: self.blocks.append((r, h, n, sf, lp, ls, le))
            elif m := POSTED.match(l):
                k, due = int(m.group(1)), int(m.group(3))
                again = cur is not None and cur["k"] == k and abs(cur["due"] - due) < 100000      # the same beat posted again: its time moved
                cur = dict(k=k, due=due, frame=int(m.group(5)), next=int(m.group(4)), held=again and cur["held"], unheard=again and cur["unheard"], posts=cur["posts"] + 1 if again else 1)
            elif m := SENT.match(l):
                k = int(m.group(1)); c = cur if cur and cur["k"] == k else None
                self.events.append(dict(kind="sent", k=k, due=int(m.group(2)), frame=c and c["frame"], occ=c or {}, next=c["next"] if c else 491))
            elif m := HELD.match(l):
                if cur and cur["k"] == int(m.group(1)): cur["held"] = True
                self.held_n = int(m.group(4)); self.seamed += int(m.group(3)) > 0
            elif m := UNHEARD.match(l):
                self.unheard += 1; self.seamed += int(m.group(4)) > 0
                if cur and cur["k"] == int(m.group(1)):
                    cur["unheard"] = True; self.moved_unheard += cur["posts"] > 1
            elif m := UNJUDGED.match(l):                               # heard by the estimate, but at a transient rate: kept, as one not heard yet
                self.unjudged += 1                                     # (not one judged past a seam: --seams counts none of these, the fourth review's boot4-6)
                if cur and cur["k"] == int(m.group(1)): cur["unheard"] = True
            elif m := SUPER.match(l):
                k = int(m.group(1)); c = cur if cur and cur["k"] == k else None
                self.events.append(dict(kind="superseded", k=k, due=c and c["due"], frame=c and c["frame"], jump=int(m.group(2)), occ=c or {}, next=c["next"] if c else 491))
                self.sup_n = int(m.group(3))
            elif m := GONE.match(l):
                if cur and cur["k"] == int(m.group(1)): cur["gone"] = True
            elif m := NOREPOST.match(l):
                if cur and cur["k"] == int(m.group(1)): cur["norepost"] = True
            elif AT_ONCE.match(l): self.at_once += 1
            elif m := BLOCKS.match(l): self.q, self.trim = int(m.group(1)), int(m.group(2))
            elif LOOPEV.match(l): self.loops += 1

    def heard(self, frame, near_us):
        """when source frame `frame` is heard (us, the trim in it): of the times it plays, the one nearest near_us; None: never"""
        best = None
        for r, h, n, sf, lp, ls, le in self.blocks:
            end = h + n * sf / 65536.0
            if lp and le > ls and ls <= frame < le:                    # in a loop: each pass of it (positions past its end fold back)
                L = le - ls; u = frame if frame >= h else frame + ((h - frame + L - 1) // L) * L; cands = []
                while u < end: cands.append(u); u += L
            elif lp and frame >= le: cands = []
            else: cands = [frame] if h <= frame < end else []
            for u in cands:
                t = (r + (u - h) * 65536.0 / sf + self.q) * 1e6 / RATE + self.trim
                if best is None or abs(t - near_us) < abs(best - near_us): best = t
        return best


def kept(e):
    """a beat sent that the rule kept (held, or not heard yet): the trace said so about its occurrence"""
    return bool(e["occ"].get("held") or e["occ"].get("unheard"))


def judge(tr, fails, early=0):
    """each beat sent or superseded, timed by when it is heard; the early/late, lost and twice checks. Returns them in heard order.
    early=N (--trim --early N): up to N sent beats may be sent early by at most EARLY_TOL_US (due - heard in [-2000, -1050) us: the
      older §1.7 residual, an estimate 1-2 ms out right after a tempo or key step with the stretcher on); a beat sent late, or earlier
      than that, fails as without it, and so do more than N early ones (the seventh review's gate-5). Default 0: every other mode
      is unchanged."""
    if tr.q is None or not tr.blocks:
        fails.append("no block trace in the trace (run the sim with MDJ_SIM_BLOCKS=1)"); return []
    if tr.at_once: fails.append(f"{tr.at_once} beat(s) 'sent at once' (Addendum 58's rule, which its review replaced)")
    timed = []
    for e in tr.events:
        if e["frame"] is None or e["due"] is None:
            fails.append(f"beat {e['k']} {e['kind']} without its posting in the trace"); continue
        t = tr.heard(e["frame"], e["due"])
        if t is None: fails.append(f"beat {e['k']} (frame {e['frame']}) {e['kind']}: its frame is never heard"); continue
        e["truth"] = t; timed.append(e)
    early_ok = lambda e: -EARLY_TOL_US <= e["due"] - e["truth"] < -EARLY_US                 # sent early, by at most EARLY_TOL_US: --early's residual
    off = [e for e in timed if e["kind"] == "sent" and not -EARLY_US <= e["due"] - e["truth"] <= LATE_US]
    tol = [e for e in off if early_ok(e)] if early else []
    bad = off if len(tol) > early else [e for e in off if not (early and early_ok(e))]   # (early 0: every beat outside the window)
    tr.off = [(e["k"], round(e["due"] - e["truth"])) for e in tol]
    if bad: fails.append(f"beats sent more than {EARLY_US / 1000:.2f} ms before or {LATE_US / 1000:.2f} ms after they are heard (beat, us): {[(e['k'], round(e['due'] - e['truth'])) for e in bad][:8]}"
                         + (f" (--early {early}: at most {early} sent early by at most {EARLY_TOL_US / 1000:.2f} ms are tolerated, none late)" if early else ""))
    timed.sort(key=lambda e: e["truth"])
    twice = [(a["k"], a["kind"], b["kind"]) for a, b in zip(timed, timed[1:]) if a["k"] == b["k"] and b["truth"] - a["truth"] < 5000]
    if twice: fails.append(f"a beat sent twice, or sent and counted as superseded (beat, what, what): {twice[:6]}")
    gaps = [(a["k"], b["k"], round((b["truth"] - a["truth"]) / 1000)) for a, b in zip(timed, timed[1:]) if b["truth"] - a["truth"] > 1500 * a["next"]]
    if gaps: fails.append(f"beats lost uncounted: none sent or counted between (beat, beat, ms apart): {gaps[:6]}")
    if not tr.loops:
        ks = sorted({e["k"] for e in timed}); skipped = [k for k in range(ks[0], ks[-1] + 1) if k not in ks] if ks else []
        if skipped: fails.append(f"beat numbers never sent nor counted: {skipped[:8]}")
    return timed


def aimed(tr, timed, script, fails):
    """the outcome each event of the script is aimed at: [(beat, ms, wanted)]"""
    aims = [(int(m.group(2)), int(m.group(3)), m.group(4)) for m in (AIM.match(l.rstrip("\n")) for l in (script if isinstance(script, list) else open(script, encoding="utf-8"))) if m]
    missed = []
    for k, t, want in aims:
        e = min((e for e in timed if e["k"] == k and abs(e["truth"] - tr.trim - t) < 100000), key=lambda e: abs(e["truth"] - tr.trim - t), default=None)
        got = ("nothing" if e is None else "superseded, counted" if e["kind"] == "superseded"
               else "sent off time" if not -EARLY_US <= e["due"] - e["truth"] <= LATE_US
               else ("sent, held, not counted" if e["occ"].get("held") else "sent, not counted") if e["occ"].get("gone") else "sent, not posted again" if e["occ"].get("norepost")
               else "sent on time" if kept(e) else "sent, not judged")
        if got != want: missed.append((k, t // 1000, want, got))
    if missed: fails.append(f"events that missed their outcome (beat, ms, wanted, got): {missed[:8]} -- regenerate the script with tests/stall_gen.py?")
    return aims


def counters(tr, timed, fails):
    """the counters against the trace: beats held and sent, and superseded"""
    held = [e for e in timed if e["kind"] == "sent" and e["occ"].get("held")]; sup = [e for e in timed if e["kind"] == "superseded"]
    if (tr.held_n or 0) != len(held): fails.append(f"the held counter says {tr.held_n}, the trace shows {len(held)} beats held and sent")
    if (tr.sup_n or 0) != len(sup): fails.append(f"the superseded counter says {tr.sup_n}, the trace shows {len(sup)}")
    return held, sup


def report(timed):
    s = [e["due"] - e["truth"] for e in timed if e["kind"] == "sent"]
    return f"{len(s)} sent, {min(s) / 1000:+.2f}..{max(s) / 1000:+.2f} ms from when they are heard" if s else "none sent"


def trim_main(path, script, moved, seams, unjudged=0, early=0):
    tr = Trace(path); fails = []; timed = judge(tr, fails, early=early); aims = aimed(tr, timed, script, fails); counters(tr, timed, fails)
    sup = [e for e in timed if e["kind"] == "superseded"]
    if sup: fails.append(f"beats superseded in a session without stalls: {[e['k'] for e in sup][:8]}")
    if len([e for e in timed if e["kind"] == "sent"]) < 50: fails.append(f"{len(timed)} beats sent (50 or more wanted)")
    if seams is None and len(aims) < 5: fails.append(f"{len(aims)} aimed event(s) in the script (5 or more wanted)")
    if tr.trim < 1000 or tr.unheard < 5: fails.append(f"sync_trim_us {tr.trim}, {tr.unheard} beat(s) passed by the walk before they were heard (1000 and 5 or more wanted: the window the trim opens)")
    if tr.moved_unheard < moved: fails.append(f"{tr.moved_unheard} beat(s) posted again as the tempo moved and then passed by the walk before they were heard ({moved} or more wanted)")
    if seams is not None and tr.seamed < seams: fails.append(f"{tr.seamed} beat(s) judged with their successor past a seam, a stretch after the first ({seams} or more wanted)")
    if tr.unjudged < unjudged: fails.append(f"{tr.unjudged} beat(s) left unjudged, their successor heard at a stretcher's transient rate ({unjudged} or more wanted)")
    if fails:
        print("TRIM CHECK FAILED:"); [print("  " + f) for f in fails]; return 1
    print(f"trim check: sync_trim_us {tr.trim}: {report(timed)} (their trimmed time); {tr.unheard} passed by the walk before they were heard "
          f"({tr.moved_unheard} of them posted again first, as the tempo moved; {tr.seamed} judged past a seam of the stretcher) and {tr.unjudged} left unjudged, past a seam or at its transient rate, each sent as it was heard; "
          + (f"all {len(aims)} jitters of 6.5 ms past a beat not heard yet kept; " if aims else "")
          + (f"{len(tr.off)} early send(s) tolerated ({early} allowed, each early by at most {EARLY_TOL_US / 1000:.2f} ms, the §1.7 residual: beat {tr.off[0][0]} {tr.off[0][1] / 1000:+.2f} ms); " if early and tr.off else "")
          + "none lost, none superseded")
    return 0


def claim_main(path, script):
    tr = Trace(path); fails = []; timed = judge(tr, fails); aims = aimed(tr, timed, script, fails); held, sup = counters(tr, timed, fails)
    n = {o: sum(w == o for *_, w in aims) for o in OUTCOMES[2:]}
    if min(n.values()) < MIN_CLAIM: fails.append(f"the script aims {n} ({MIN_CLAIM} of each at least wanted)")
    if sup: fails.append(f"beats superseded in a session without stalls: {[e['k'] for e in sup][:8]}")
    if len([e for e in timed if e["kind"] == "sent"]) < 50: fails.append(f"{len(timed)} beats sent (50 or more wanted)")
    if fails:
        print("CLAIM CHECK FAILED:"); [print("  " + f) for f in fails]; return 1
    print(f"claim check: {report(timed)}; the beat thread sent the pending beat before the main loop's post landed: {n['sent, not counted']} dropped "
          f"by then — sent once, not counted as superseded; {n['sent, held, not counted']} held, then dropped by then — still counted as held; "
          f"{n['sent, not posted again']} posted again by then — sent once, the copy not posted; {n['sent, not judged']} sent before the decision "
          f"(SLOWPASS) — not judged on the pass's stale start; {len(held)} held in all; none lost, none twice")
    return 0


def sync_main(path):
    tr = []; stalls = []
    for l in open(path, encoding="utf-8", errors="replace").read().splitlines():
        if (m := EV.match(l)) and m.group(2) == "TRACE": tr.append((int(m.group(1)), int(m.group(6)) / 65536.0, int(m.group(11)) / 65536.0, int(m.group(12))))
        elif m := STALL.match(l): stalls.append(int(m.group(2)))
    fails = []; target = 128 / 122
    if len(stalls) != 6 or len(tr) < 200:
        print(f"STALL SYNC CHECK FAILED: {len(stalls)} stalls and {len(tr)} trace points in the trace (6 and 200 or more wanted)"); return 1
    pre = [e for e in tr if 4000 <= e[0] < stalls[0]]
    if not pre or any(abs(e[2]) >= 0.01 or not e[3] for e in pre): fails.append(f"not locked before the first stall: {[(e[0], round(e[2], 4), e[3]) for e in pre if abs(e[2]) >= 0.01 or not e[3]][:4]}")
    relock = []
    for i, st in enumerate(stalls):
        nxt = stalls[i + 1] if i + 1 < len(stalls) else 10 ** 9; w = [e for e in tr if st < e[0] < nxt]
        ok = next((e[0] - st for e in w if abs(e[2]) < 0.01 and e[3]), None); relock.append(ok)
        if ok is None or ok > 250: fails.append(f"the stall at {st} ms: not locked again within 250 ms (first under 0.01 beat at +{ok} ms)")
        elif any(abs(e[2]) >= 0.01 or not e[3] for e in w if e[0] - st > ok): fails.append(f"the stall at {st} ms: unlocked again after +{ok} ms")
    bad = [(e[0], round((e[1] / target - 1) * 100, 2)) for e in tr if e[0] >= 4000 and abs(e[1] / target - 1) > 0.016]
    if bad: fails.append(f"the pitch left the 1.6 % band around 128/122 (t, %): {bad[:6]}")
    if fails:
        print("STALL SYNC CHECK FAILED:"); [print("  " + f) for f in fails]; return 1
    w = [e for e in tr if e[0] >= stalls[0]]
    print(f"stall sync check (a characterisation of the phase control): locked before the stalls; after each of the {len(stalls)} stalls locked again within {min(relock)}-{max(relock)} ms; "
          f"the pitch {min((e[1] / target - 1) * 100 for e in w):+.2f}..{max((e[1] / target - 1) * 100 for e in w):+.2f} % of 128/122 (the hold band 1.5 %)")
    return 0


def rate_main(path, script):
    tr = Trace(path); fails = []; timed = judge(tr, fails); aims = aimed(tr, timed, script, fails); counters(tr, timed, fails)
    rates = sum(1 for l in open(script, encoding="utf-8") if re.match(r"^\d+\s+(PITCH|JOG)\s", l))
    if not aims or rates < len(aims) or any(w != "superseded, counted" for *_, w in aims):
        fails.append(f"the script aims {len(aims)} stall(s) with {rates} rate change(s) (one or more stalls, each superseded, a rate change each, wanted)")
    if fails:
        print("RATE CHECK FAILED:"); [print("  " + f) for f in fails]; return 1
    print(f"rate check: {report(timed)}; {len(aims)} stall(s) with a rate change in the window: the beat superseded and counted, as without it")
    return 0


def stall_main(path, script):
    tr = Trace(path); fails = []; timed = judge(tr, fails); aims = aimed(tr, timed, script, fails)
    n_time = sum(w == "sent on time" for *_, w in aims); n_sup = sum(w == "superseded, counted" for *_, w in aims)
    if n_time < MIN_AIMS or n_sup < MIN_AIMS or n_time + n_sup != len(aims):
        fails.append(f"the script aims {n_time} event(s) at a beat sent on time and {n_sup} at one superseded, of {len(aims)} ({MIN_AIMS} and {MIN_AIMS} at least wanted, nothing else)")
    held, sup = counters(tr, timed, fails)
    if fails:
        print("STALL CHECK FAILED:"); [print("  " + f) for f in fails]; return 1
    print(f"stall check: {report(timed)}; {len(held)} held (sent {min(e['due'] - e['truth'] for e in held) / 1000:+.2f}..{max(e['due'] - e['truth'] for e in held) / 1000:+.2f} ms from when they are heard: on time), "
          f"{len(sup)} superseded and counted (the estimate {min(e['jump'] for e in sup)}-{max(e['jump'] for e in sup)} us past them); none lost uncounted; all {len(aims)} events met their aim")
    return 0


def selftest():
    """synthetic traces, each planting one defect the gate relies on this checker to catch, and clean traces it must pass (critic-3:
    every leg otherwise feeds only the tree's own passing traces, so a loosened rule changes no gate result; the seventh review's
    gate-1: a plant just outside each bound and count). A plant counts as caught only when its own rule fails it and no other does,
    so one that drifted onto another rule's ground is noticed; a plant that raises is a FAIL line, not a traceback (the eighth
    review's gate-2 on the sister checker); the clean traces sit at the bounds (the aim counts met exactly, the --early residual, a
    frame heard on a loop's second pass, a beat posted again before the walk passed it) and must pass their mode. The plants' numbers
    are written out, not derived from the bounds, so a loosened bound does not move its plant along. The printed counts are pinned by
    a leg.
    Measured by the eighth review's fix round (gate-3, gate-4, beats-1) and its fix-up round, which dropped each of the 28 rules in
    turn (its controlling `if` made False, so the objection and the `continue`/`return` with it), severed each mode's use of judge(),
    aimed() and counters() one at a time and replaced each mode's body with `return 0`, and loosened each bound, flag test and
    parsing step: 212 single edits in all -- 30 rule drops (the 28 rules, two of them written twice because their text appears in
    two modes), 30 severings of a mode's use of a helper or of a mode's whole body, and 152 loosenings (the eighth review's gate
    reviewer's 75, its beats reviewer's list and the bounds they left out). Six further edits as those lists wrote them matched two
    places or none; the fix-up round re-anchored all six, and walked each numeric bound value by value to find the exact margin its
    plant leaves (work/fix8/G2/sweep/bounds_sc.txt and sc_extra.txt):
      - each of these rules has a plant only it catches, so dropping it fails the selftest. judge(): the block-trace guard, 'sent at
        once', a send or count without its posting, a frame never heard, the early/late window, the twice rule (and its other half, a
        beat both sent and counted), the gap rule, a skipped number. aimed(): an aim that missed its outcome. counters(): both, each
        planted one short and one over, so neither can be loosened to one side. The trim mode: its superseded guard, its 50 beats, its
        five-aim guard, its sync_trim_us and walk minimums (a plant per arm), --moved, --seams, --unjudged. The claim mode: its
        per-outcome aim count, its superseded guard, its 50 beats. The rate mode: 'an aimed stall with a rate change, each
        superseded' (a plant per arm). The stall mode: 'six of each, nothing else' (one plant for the per-outcome arm, one for the
        total). The sync mode: its stall-and-point count (a plant per arm), its lock before the first stall (one for the 0.01-beat
        band, one for the locked flag), its 250 ms relock, its unlocked-again arm, its pitch band.
      - each mode's use of each shared rule has one too: the trim, claim, rate and stall modes each forward judge()'s, aimed()'s and
        the counters' failures, and a mode body replaced by `return 0` is noticed, the sync mode's included.
      - 202 of the 212 edits fail the selftest, among them EARLY_US to 1.2 ms, LATE_US past 1.7 ms, EARLY_TOL_US to 2.15, MIN_AIMS
        by one on either stall outcome, MIN_CLAIM by one, the twice window down to 4 ms, the gap rule up to 1.503 beats, aimed()'s
        100 ms match window and its off-time arm, kept(), the sync bands and windows, the rate mode's PITCH/JOG pattern, and
        Trace.heard's loop folding and its nearest-to-due choice.
    Not pinned by the counts, and nothing beyond the above is claimed. Of the 212 edits, 10 rows -- 8 distinct -- leave the counts
    unchanged (4 bound margins, the tolerated-early list, main()'s three); walking the bounds then showed two further margins that
    neither list held, the twice window's and the gap rule's. All of them:
      - a bound moved by less than its plant's margin, each margin walked value by value: EARLY_US up to 1.199 ms (the plant is
        1.2 ms early), LATE_US up to 1.700 ms (the plant is 1.7003 ms late), EARLY_TOL_US up to 2.149 ms (the plant is 2.15 ms
        early), the twice window down to 4.037 ms (its plant's two sends are 4.036 ms apart) and the gap rule up to 1.502 beats
        (its plant is at exactly 1.5). The adversarial checker's G-chk1-1 was this list claiming the twice window when its plant
        sat at 3.991 ms, so 4 ms was inside the margin: the plant was moved to 4.036 ms and the margin measured.
      - the tolerated-early list computed when --early is 0 (no verdict changes: it is only printed when --early is given).
      - main()'s own argument handling -- the --early default, the option set --trim accepts, and --selftest with an extra argument
        -- which no plant drives (one of the three makes selftest() call itself, so a plant for it would rest on a RecursionError)."""
    import io, contextlib, os, tempfile
    Q = 1024
    def due(frame): return round((frame + Q) * 1e6 / RATE)             # a block from source frame 0 at 1x, heard Q frames on (Trace.heard)
    F = [20000 + i * 21688 for i in range(6)]                          # six beats ~491 ms (122 BPM, the gate rate) apart
    head = [f"sim: blocks: heard {Q} frames after they are written, sync_trim_us 0", "sim: block 0 from 0 n 4000000 sf 65536 loop 0 0 0"]
    posted = lambda k, fr, d: f"sim: beat {k} ({(k - 1) % 4 + 1}/4) due {d} us, next 491 ms, bpm 122.00, pitch +0.00%, frame {fr}"
    sent = lambda k, d: f"sim: beat {k} sent (due {d} us)"
    good = head[:]
    for i, fr in enumerate(F): good += [posted(i + 1, fr, due(fr)), sent(i + 1, due(fr))]
    at_once = head + [posted(1, F[0], due(F[0])), "sim: beat 1 sent at once, 1.8 ms early"] + good[4:]            # the draft's 'sent at once'
    late = head + [posted(1, F[0], due(F[0]) + 3000), sent(1, due(F[0]) + 3000)] + good[4:]                      # one sent 3 ms after it is heard
    twice = head + [posted(1, F[0], due(F[0])), sent(1, due(F[0])), sent(1, due(F[0]))] + good[4:]               # one sent twice
    twice4 = head + [posted(1, 20000, due(20000)), sent(1, due(20000)),                                         # ... and one sent twice 178 frames (4.036 ms) apart: the rule's window
                     posted(1, 20178, due(20178)), sent(1, due(20178))] + good[4:]                              #     is 5 ms, and each send is on time for its own frame (G-chk1-1: at
                                                                                                                #     176 frames, 3.991 ms, the window could be lowered to 4 ms unseen)
    noblk = [l for l in good if not l.startswith("sim: block")]                                                 # no MDJ_SIM_BLOCKS records
    supt = head[:]                                                    # a valid stall trace (3 held + 3 superseded) so a loosened aim-count guard accepts it (no crash) and the plant shows
    for i, fr in enumerate(F):
        supt.append(posted(i + 1, fr, due(fr)))
        if i < 3: supt += [f"sim: beat {i + 1} held: the clock moved 3000 us past it, heard 100 us ago by the latest estimate, stretch 0: it goes at its time (held: {i + 1})", sent(i + 1, due(fr))]
        else: supt.append(f"sim: beat {i + 1} superseded unsent: the clock jumped 12000 us past it (dropped, counted: {i - 2})")
    script = [f"1000 JITTER 3 # beat 1 at {due(F[0])} us: x -> sent on time", f"2000 STALL 5 # beat 4 at {due(F[3])} us: x -> superseded, counted"]   # only 2 aims (< MIN_AIMS)

    def mk(spec, trim=0, hoff=0, soff=0):
        """a trace from (beat, slot, us off its heard time, what): slot i is source frame 20000 + 21688 i (122 BPM); what: s sent,
        x superseded and counted, h held, u not heard yet, g had gone (not counted), n not posted again; the held and superseded
        counters the trace prints off by hoff, soff"""
        L = [f"sim: blocks: heard {Q} frames after they are written, sync_trim_us {trim}", head[1]]; nh = ns = 0
        for k, i, off, what in spec:
            fr = 20000 + i * 21688; d = due(fr) + trim + off; L.append(posted(k, fr, d))
            if "u" in what: L.append(f"sim: beat {k} not heard yet (in 500 us by the latest estimate, moved 0 us, stretch 0): it goes at its time")
            if "h" in what: nh += 1; L.append(f"sim: beat {k} held: the clock moved 3000 us past it, heard 100 us ago by the latest estimate, stretch 0: it goes at its time (held: {nh + hoff})")
            if "g" in what: L.append(f"sim: beat {k} had gone when the clock jumped 3000 us past it: not counted")
            if "n" in what: L.append(f"sim: beat {k} had gone: not posted again")
            if "x" in what: ns += 1; L.append(f"sim: beat {k} superseded unsent: the clock jumped 12000 us past it (dropped, counted: {ns + soff})")
            else: L.append(sent(k, d))
        return L
    def aim(k, i, ev, want): return f"1000 {ev} 3 # beat {k} at {due(20000 + i * 21688)} us: x -> {want}"
    six = [(k, k - 1, 0, "s") for k in range(1, 7)]                                            # six beats in a row, each on time
    early12 = mk([(1, 0, -1200, "s")] + six[1:])                                                # one sent 1.2 ms before it is heard (EARLY_US: 1.05)
    late17 = mk([(1, 0, 1700, "s")] + six[1:])                                                  # one sent 1.7 ms after (LATE_US: 1.55)
    lost = mk([(k, k - 1 + (k > 3), 0, "s") for k in range(1, 7)])                              # beats 1-3, then 4-6 a beat later: a beat's time with nothing, the numbers in a row
    gfr = [20000, 52532] + [52532 + j * 21688 for j in range(1, 5)]                             # beat 2 exactly 1.5 beats (32532 frames, 737.7 ms) after beat 1, then a beat apart
    gapnext = head + [l for k, fr in enumerate(gfr, 1) for l in (posted(k, fr, due(fr)), sent(k, due(fr)))]   # (the gap rule's bound is the posting's own "next", 491 ms, not 500)
    loopt = ([f"sim: blocks: heard {Q} frames after they are written, sync_trim_us 0", "sim: block 0 from 0 n 400000 sf 65536 loop 1 0 100000"]
             + [posted(1, 20000, due(120000)), sent(1, due(120000))])                            # a frame inside a loop, heard on its second pass: the one nearest the due time
    skip = mk([(k + (k > 3), k - 1, 0, "s") for k in range(1, 7)])                              # numbers 1-3 and 5-7 on six beats in a row: 4 never sent
    nopost = [l for l in mk(six) if not l.startswith("sim: beat 1 (")]                          # beat 1 sent with no posting before it
    unheard = mk(six + [(7, 300, 0, "s")])                                                      # beat 7's frame past the block records' end
    heldc = mk([(k, k - 1, 0, "hs" if k <= 3 else "s") for k in range(1, 7)], hoff=-1)          # 3 held and sent, the counter says 2
    supc = mk([(k, k - 1, 0, "x" if k in (4, 5) else "s") for k in range(1, 7)], soff=-1)       # 2 superseded, the counter says 1
    heldo = mk([(k, k - 1, 0, "hs" if k <= 3 else "s") for k in range(1, 7)], hoff=1)           # 3 held and sent, the counter says 4 (one over)
    supo = mk([(k, k - 1, 0, "x" if k in (4, 5) else "s") for k in range(1, 7)], soff=1)        # 2 superseded, the counter says 3 (one over)
    stall = [(k, k - 1, 0, "hs" if k % 3 == 1 else "x" if k % 3 == 2 else "s") for k in range(1, 19)]   # 6 held and sent, 6 superseded, 6 plain
    st_aims = [aim(k, i, "JITTER", "sent on time") if w == "hs" else aim(k, i, "STALL", "superseded, counted") for k, i, _, w in stall if w != "s"]   # 6 and 6: MIN_AIMS each, met exactly
    st5 = st_aims[:-1]                                                                          # 6 and 5 (beat 17's aim left out): one short of MIN_AIMS
    st5t = [a for a in st_aims if "# beat 16 at" not in a]                                      # 5 and 6 (beat 16's aim left out): the other outcome one short
    stmiss = st_aims + [aim(3, 2, "JITTER", "sent on time")]                                    # beat 3 went out unjudged (neither held nor not heard yet): its aim misses
    st3rd = st_aims + [aim(3, 2, "SLOWPASS", "sent, not judged")]                               # 6 and 6, and beat 3's aim met but of neither stall outcome
    WANT = {"gs": "sent, not counted", "hgs": "sent, held, not counted", "ns": "sent, not posted again", "s": "sent, not judged"}
    claim = [(k, k - 1, 0, ("g", "hg", "n", "")[(k - 1) % 4] + "s" if k <= 16 else "s") for k in range(1, 61)]   # 60 sent; beats 1-16 four of each claim outcome
    claimsup = mk([(k, i, o, "x" if k == 20 else w) for k, i, o, w in claim])                   # ... with beat 20 superseded (a session without stalls)
    cl_aims = [aim(k, i, "SLOWPASS" if w == "s" else "POSTLATE", WANT[w]) for k, i, _, w in claim[:16]]   # MIN_CLAIM (4) of each, met exactly
    cl3 = cl_aims[:-1]                                                                          # 3 sent before the decision (beat 16's aim left out): one short of MIN_CLAIM
    trim60 = lambda offs: mk([(k, k - 1, offs.get(k, 0), "us" if k <= 6 else "s") for k in range(1, 61)], trim=20000)   # sync_trim_us 20000, 60 sent, 6 passed by the walk before heard
    jf = lambda lines: (lambda f: (judge(Trace(lines), f), f)[1])([])                           # judge's own failures
    def jc(lines):                                                                              # ... and the counters'
        tr = Trace(lines); f = []; counters(tr, judge(tr, f), f); return f
    def mode(fn, *args):                                                                        # a mode's failures, as it prints them (its own exit status)
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf): rc = fn(*args)
        out = buf.getvalue().splitlines(); fl = [l[2:] for l in out[1:] if l.startswith("  ")]
        return [] if rc == 0 else fl or [f"exit {rc} without a failure line: {out[:1]}"]
    early1 = lambda lines: mode(trim_main, lines, [], 0, 0, 0, 1)                               # --trim ... --seams 0 --early 1, as the ksmtoff leg runs it
    early1a = lambda lines, script: mode(trim_main, lines, script, 0, 0, 0, 1)                   # ... with a script, so aimed() is reached
    # -- (the eighth review: gate-3, gate-4, beats-1) the trim, claim, rate and sync modes' wiring and their own session checks
    trimh = mk([(k, k - 1, 0, "us" if k <= 6 else "hs" if k == 10 else "s") for k in range(1, 61)], trim=20000, hoff=1)   # a trim session, the held counter one over
    trimsup = mk([(k, k - 1, 0, "us" if k <= 6 else "x" if k == 30 else "s") for k in range(1, 61)], trim=20000)   # ... with one beat superseded
    trimshort = mk([(k, k - 1, 0, "us" if k <= 6 else "s") for k in range(1, 11)], trim=20000)                    # ... 10 beats sent, not 50
    trimheard = mk([(k, k - 1, 0, "s") for k in range(1, 61)], trim=20000)                                        # ... none passed by the walk before it was heard
    trimnotrim = mk([(k, k - 1, 0, "us" if k <= 6 else "s") for k in range(1, 61)])                               # ... sync_trim_us 0
    i3 = 20000 + 2 * 21688                                                                      # beat 3's frame: posted twice, its time moved, then passed by the walk before it was heard
    trimmoved = (lambda L, p: L[:L.index(p)] + [posted(3, i3, due(i3) + 20000 - 3000)] + L[L.index(p):])(trim60({}), posted(3, i3, due(i3) + 20000))
    stall12 = [(k, k - 1, 0, "hs" if k % 2 else "s") for k in range(1, 25)]                     # 12 held and sent, none superseded (the stall count's per-outcome arm)
    st12 = [aim(k, i, "JITTER", "sent on time") for k, i, _, w in stall12 if w == "hs"]         # 12 aims at one stall outcome, none at the other
    far = f"1000 JITTER 3 # beat 1 at {due(20000) + 200000} us: x -> sent on time"              # an aim 200 ms from its event (aimed() matches within 100 ms)
    PITCH = "2000 PITCH 1000 # a fader step"                                                    # a rate change (rate_main's `rates` count), not an aim
    with tempfile.TemporaryDirectory(prefix="stallself.") as TD:                                # rate_main's `rates` count and sync_main read their file by path
        # (the eighth review's fix-up, G-chk1-9: the mkdtemp this replaces leaked the folder whenever anything below raised, as a mutant sweep makes it)
        def tf(name, lines):
            p = os.path.join(TD, name); open(p, "w", encoding="utf-8").write("".join(l + "\n" for l in lines)); return p
        def syncl(stalls=6, pts=241, err=lambda t: 0.0, locked=lambda t: 1, pitch=lambda t: 68760):
            """a --sync trace: `stalls` stalls a second apart from 5 s, `pts` trace points 50 ms apart from 3 s, locked, the pitch at 128/122"""
            return [f"sim: stall of 5 period(s) at {5000 + 1000 * i} ms" for i in range(stalls)] + [
                f"sim: ev {t} TRACE 0 0 -> pos 0 playing 1 beat 0 pitch {pitch(t)} sync 1 master 0 key 0 bpm 12800 err {round(err(t) * 65536)} locked {locked(t)} "
                for t in (3000 + 50 * k for k in range(pts))]
        WIN = "beats sent more than"
        plants = [("a beat sent at once", lambda: jf(at_once), "'sent at once'"),                   # (what, its failures, the rule that alone must catch it)
                  ("a beat sent 3 ms late", lambda: jf(late), WIN),
                  ("a beat sent twice", lambda: jf(twice), "a beat sent twice"),
                  ("a beat sent twice, 4.04 ms apart (the rule's window is 5 ms)", lambda: jf(twice4), "a beat sent twice"),
                  ("a trace with no block records", lambda: jf(noblk), "no block trace"),
                  ("a stall script with 2 aims", lambda: mode(stall_main, supt, script), "at a beat sent on time and"),
                  ("a beat sent 1.2 ms early", lambda: jf(early12), WIN),
                  ("a beat sent 1.7 ms late", lambda: jf(late17), WIN),
                  ("a lost beat, the numbers in a row", lambda: jf(lost), "beats lost uncounted"),
                  ("two beats 1.5 beats apart by their postings' next (491 ms), not 500", lambda: jf(gapnext), "beats lost uncounted"),
                  ("a skipped beat number", lambda: jf(skip), "beat numbers never sent nor counted"),
                  ("a beat sent without its posting", lambda: jf(nopost), "without its posting"),
                  ("a beat whose frame is never heard", lambda: jf(unheard), "its frame is never heard"),
                  ("the held counter one short", lambda: jc(heldc), "the held counter says"),
                  ("the superseded counter one short", lambda: jc(supc), "the superseded counter says"),
                  ("the held counter one over", lambda: jc(heldo), "the held counter says"),
                  ("the superseded counter one over", lambda: jc(supo), "the superseded counter says"),
                  ("a stall script with 5 aims at a superseded beat (6 at one sent on time)", lambda: mode(stall_main, mk(stall), st5), "at a beat sent on time and"),
                  ("a stall script with 5 aims at a beat sent on time (6 at one superseded)", lambda: mode(stall_main, mk(stall), st5t), "at a beat sent on time and"),
                  ("a stall script with an aim of a third outcome", lambda: mode(stall_main, mk(stall), st3rd), "at a beat sent on time and"),
                  ("an aim that misses its outcome", lambda: mode(stall_main, mk(stall), stmiss), "events that missed their outcome"),
                  ("a claim script with 3 aims of one outcome", lambda: mode(claim_main, mk(claim), cl3), "of each at least wanted"),
                  ("a beat sent and counted as superseded", lambda: jf(mk(six) + ["sim: beat 6 superseded unsent: the clock jumped 12000 us past it (dropped, counted: 1)"]), "a beat sent twice"),
                  ("the stall mode: a beat sent 3 ms late", lambda: mode(stall_main, mk(stall[:-1] + [(18, 17, 3000, "s")]), st_aims), WIN),
                  ("the stall mode: the held counter one over", lambda: mode(stall_main, mk(stall, hoff=1), st_aims), "the held counter says"),
                  ("the claim mode: a beat sent 3 ms late", lambda: mode(claim_main, mk(claim[:-1] + [(60, 59, 3000, "s")]), cl_aims), WIN),
                  ("the claim mode: the held counter one over", lambda: mode(claim_main, mk(claim, hoff=1), cl_aims), "the held counter says"),
                  ("a claim script with 3 sent, not counted", lambda: mode(claim_main, mk(claim), [a for a in cl_aims if "# beat 13 at" not in a]), "of each at least wanted"),
                  ("a claim script with 3 sent, held, not counted", lambda: mode(claim_main, mk(claim), [a for a in cl_aims if "# beat 14 at" not in a]), "of each at least wanted"),
                  ("a claim script with 3 sent, not posted again", lambda: mode(claim_main, mk(claim), [a for a in cl_aims if "# beat 15 at" not in a]), "of each at least wanted"),
                  ("--early 1: a beat sent 3 ms late", lambda: early1(trim60({30: 3000})), WIN),
                  ("--early 1: a beat sent 1.7 ms late", lambda: early1(trim60({30: 1700})), WIN),
                  ("--early 1: a beat sent 2.5 ms early", lambda: early1(trim60({30: -2500})), WIN),
                  ("--early 1: a beat sent 2.15 ms early", lambda: early1(trim60({30: -2150})), WIN),
                  ("--early 1: two beats sent 1.2 ms early", lambda: early1(trim60({20: -1200, 30: -1200})), WIN),
                  # (the eighth review: gate-3, gate-4, beats-1) each mode's use of each shared rule, and the sync and rate modes' own checks
                  ("the trim mode: an aim that misses its outcome", lambda: mode(trim_main, trim60({}), [aim(30, 29, "JITTER", "superseded, counted")], 0, 0), "events that missed their outcome"),
                  ("the trim mode: the held counter one over", lambda: mode(trim_main, trimh, [], 0, 0), "the held counter says"),
                  ("the claim mode: an aim that misses its outcome", lambda: mode(claim_main, mk(claim), cl_aims + [aim(20, 19, "POSTLATE", "sent, not counted")]), "events that missed their outcome"),
                  ("a stall script with 12 aims at one outcome and none at the other", lambda: mode(stall_main, mk(stall12), st12), "at a beat sent on time and"),
                  ("--early 1: an aim met only by the early send judge() tolerates (aimed() has no tolerance)", lambda: early1a(trim60({3: -1200}), [aim(3, 2, "JITTER", "sent on time")]), "events that missed their outcome"),
                  ("an aim 200 ms from its event", lambda: mode(stall_main, mk(stall), st_aims + [far]), "events that missed their outcome"),
                  ("the rate mode: a beat sent 3 ms late", lambda: mode(rate_main, mk(stall[:-1] + [(18, 17, 3000, "s")]), tf("rate_late.txt", [PITCH, aim(2, 1, "STALL", "superseded, counted")])), WIN),
                  ("the rate mode: an aim that misses its outcome", lambda: mode(rate_main, mk(stall), tf("rate_aim.txt", [PITCH, aim(1, 0, "STALL", "superseded, counted")])), "events that missed their outcome"),
                  ("the rate mode: the held counter one over", lambda: mode(rate_main, mk(stall, hoff=1), tf("rate_held.txt", [PITCH, aim(2, 1, "STALL", "superseded, counted")])), "the held counter says"),
                  ("the rate mode: a script with an aimed stall but no rate change", lambda: mode(rate_main, mk(stall), tf("rate_norate.txt", [aim(2, 1, "STALL", "superseded, counted")])), "rate change(s)"),
                  ("the rate mode: a script with a rate change but no aimed stall", lambda: mode(rate_main, mk(stall), tf("rate_noaim.txt", [PITCH])), "rate change(s)"),
                  ("the rate mode: an aimed event of another outcome", lambda: mode(rate_main, mk(stall), tf("rate_other.txt", [PITCH, aim(1, 0, "JITTER", "sent on time")])), "rate change(s)"),
                  ("the sync mode: 5 stalls in the trace", lambda: mode(sync_main, tf("sync5.txt", syncl(stalls=5))), "stalls and"),
                  ("the sync mode: 150 trace points", lambda: mode(sync_main, tf("sync150.txt", syncl(pts=150))), "trace points in the trace"),
                  ("the sync mode: the phase 0.012 beat out before the first stall", lambda: mode(sync_main, tf("syncpre.txt", syncl(err=lambda t: 0.012 if 4000 <= t < 5000 else 0.0))), "not locked before the first stall"),
                  ("the sync mode: the locked flag off before the first stall", lambda: mode(sync_main, tf("syncpreflag.txt", syncl(locked=lambda t: 0 if 4000 <= t < 5000 else 1))), "not locked before the first stall"),
                  ("the sync mode: not locked again within 250 ms of a stall", lambda: mode(sync_main, tf("syncrelock.txt", syncl(err=lambda t: 0.02 if 5000 < t < 5450 else 0.0))), "not locked again within 250 ms"),
                  ("the sync mode: unlocked again after it had locked", lambda: mode(sync_main, tf("syncunlock.txt", syncl(err=lambda t: 0.02 if 5400 < t < 5600 else 0.0))), "unlocked again after"),
                  ("the sync mode: the pitch outside the 1.6 % band", lambda: mode(sync_main, tf("syncpitch.txt", syncl(pitch=lambda t: 70000 if t >= 6000 else 68760))), "the pitch left the 1.6 % band"),
                  # ... and the trim and claim modes' own session checks (the seventh review's gate-1 left them unpinned)
                  ("the trim mode: a beat superseded in a session without stalls", lambda: mode(trim_main, trimsup, [], 0, 0), "beats superseded in a session without stalls"),
                  ("the trim mode: 10 beats sent, not 50", lambda: mode(trim_main, trimshort, [], 0, 0), "beats sent (50 or more wanted)"),
                  ("the trim mode: one aimed event and no --seams", lambda: mode(trim_main, trim60({}), [aim(3, 2, "JITTER", "sent on time")], 0, None), "aimed event(s) in the script"),
                  ("the trim mode: no beat passed by the walk before it was heard", lambda: mode(trim_main, trimheard, [], 0, 0), "passed by the walk before they were heard"),
                  ("the trim mode: sync_trim_us 0", lambda: mode(trim_main, trimnotrim, [], 0, 0), "passed by the walk before they were heard"),
                  ("the trim mode: --moved 1 and none posted again", lambda: mode(trim_main, trim60({}), [], 1, 0), "posted again as the tempo moved"),
                  ("the trim mode: --seams 1 and none judged past a seam", lambda: mode(trim_main, trim60({}), [], 0, 1), "judged with their successor past a seam"),
                  ("the trim mode: --unjudged 1 and none left unjudged", lambda: mode(trim_main, trim60({}), [], 0, 0, 1), "left unjudged"),
                  ("the claim mode: a beat superseded in a session without stalls", lambda: mode(claim_main, claimsup, cl_aims), "beats superseded in a session without stalls"),
                  ("the claim mode: 16 beats sent, not 50", lambda: mode(claim_main, mk(claim[:16]), cl_aims), "beats sent (50 or more wanted)")]
        clean = [("six beats on time", lambda: jf(good)),
                 ("a stall session with 6 and 6 aims", lambda: mode(stall_main, mk(stall), st_aims)),
                 ("a claim session with 4 aims of each outcome", lambda: mode(claim_main, mk(claim), cl_aims)),
                 ("--early 1: one beat sent 1.2 ms early (the ksmtoff leg's residual)", lambda: early1(trim60({30: -1200}))),
                 ("a trim session with its aim met", lambda: mode(trim_main, trim60({}), [aim(3, 2, "JITTER", "sent on time")], 0, 0)),
                 ("a rate session with its aimed stall and a rate change", lambda: mode(rate_main, mk(stall), tf("rate_ok.txt", [PITCH, aim(2, 1, "STALL", "superseded, counted")]))),
                 ("a sync session locked before and after each of 6 stalls", lambda: mode(sync_main, tf("sync_ok.txt", syncl()))),
                 ("a beat whose frame is in a loop, heard on the pass nearest its due time", lambda: jf(loopt)),
                 ("a trim session with a beat posted again, its time moved, then passed before it was heard (--moved 1)", lambda: mode(trim_main, trimmoved, [], 1, 0))]
        bad = []
        for name, run, rule in plants:
            try: f = run()
            except Exception as e: bad.append(f"plant raised: {name}: {type(e).__name__}: {e}"); continue   # (a rule dropped: a FAIL line, not a traceback)
            if not f: bad.append(f"plant missed: {name}")
            elif not all(rule in x for x in f): bad.append(f"plant not caught by its own rule alone: {name}: {f}")
        for name, run in clean:
            try: f = run()
            except Exception as e: bad.append(f"clean trace raised: {name}: {type(e).__name__}: {e}"); continue
            if f: bad.append(f"clean trace rejected: {name}: {'; '.join(f)}")
    if bad:
        print("STALL CHECK SELFTEST FAILED:"); [print("  " + b) for b in bad]; return 1
    print(f"STALL CHECK SELFTEST PASSED ({len(plants)} plants, {len(clean)} clean traces)")
    return 0


def main():
    a = sys.argv[1:]
    if len(a) == 1 and a[0] == "--selftest": return selftest()
    if len(a) == 2 and a[0] == "--sync": return sync_main(a[1])
    if len(a) == 3 and a[0] == "--claim": return claim_main(a[1], a[2])
    if len(a) == 3 and a[0] == "--rate": return rate_main(a[1], a[2])
    if a and a[0] == "--trim" and len(a) >= 3:
        opt = dict(zip(a[3::2], a[4::2]))
        if len(a) % 2 == 1 and set(opt) <= {"--moved", "--seams", "--unjudged", "--early"} and all(v.isdigit() for v in opt.values()):
            return trim_main(a[1], a[2], int(opt.get("--moved", 0)), int(opt["--seams"]) if "--seams" in opt else None, int(opt.get("--unjudged", 0)), int(opt.get("--early", 0)))
    if len(a) != 2 or a[0].startswith("--"):
        print(__doc__); return 2
    return stall_main(a[0], a[1])


if __name__ == "__main__":
    sys.exit(main())
