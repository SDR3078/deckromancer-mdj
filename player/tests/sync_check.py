#!/usr/bin/env python3
"""sync_check.py — checks the trace of tests/testdata/sim_sync.txt (MDJ_SIM_TRACE=1): BEAT SYNC / MASTER / KEY SYNC over Pro DJ Link
(Addendum 55; Addendum 53's checks, carried over to the protocol's master handoff).

The session: track A (the export's row 134: 122 BPM, Fm) plays as player 1; the sim's player 2 (a CDJ as far as the sync goes: its status every 200 ms, a beat
packet at each beat, the handoff answers) plays 128 BPM, key C, as master. SYNC at 1000 ms (the skip onto its beat while playing); PAUSE at
5000, PLAY at 5500 (a synced deck starts in phase, after half a beat of silence at most); KEY SYNC on at 6100; PAUSE at 7200, PLAY at 7600 with the key shift on; the fader to
+3 % while synced (8000), SYNC off (8100), the fader to +6 % (8200: through the synced pitch, it takes over); player 2's track in G (8600); MASTER at 9000 while player 2
has it (the request, its yield, our takeover, it lets go); KEY SYNC off (10000); a key shift of -3 by hand (10100); MASTER released
(10200: nobody is master); SYNC (10300) asks player 2 to be master and follows it; player 2's track ends (16000: it hands master to us,
the unsolicited handoff); the fader to +7 % (16200), then to +4 % (16300: through the kept tempo); player 2 plays a new track (16500);
MASTER released with our SYNC button still on (16600): we ask player 2 to be master and follow it; the master jumps half a beat while
playing (18000); SYNC off (21000), MASTER (21100: by request, the parked tempo kept), the fader to +5 % (21300: away from it) and to
+2 % (21400: through it);
player 2 asks us for master (21500: we yield, SYNC off: free at our tempo); a mixer's sync control: SYNC on (21700), become master
(22200: by request; the matched tempo), SYNC off (22500: kept while master); MASTER released (22600), SYNC (22700); player
2 falls silent while master (26000): 8 s later we take master (not at 7 s: a player of ours loading a long track is silent for seconds).
Checks:
  * SYNC skips onto the beat, half a beat at most (release A65, DECISIONS Q309): the log says how far; at the first trace after it the phase error is
    under 0.01 beat and the deck reports locked, and stays so until SYNC goes off (except while paused); the pitch stays inside the 1.5 % hold band
    around 128/122 all the while: nothing is bent for it;
  * PLAY on the synced deck after a pause starts in phase (5850 ms), also with the key shift on (7900 ms: it counts from the HEARD position, not the
    stretcher's read-ahead clock); the log says how, twice: it waits half a beat at most, or starts so much further on, never further back (Q312);
  * KEY SYNC: +4 semitones (Fm -> Am, the relative of player 2's C, which it sends in its status as a CDJ-3000 does); and with no key pressed -1
    (Fm -> Em) as soon as player 2 has a track in G (8600 ms): while it is on it follows;
  * the fader at +3 % while synced does not move the pitch; SYNC off keeps it; the fader at +6 % takes over (exactly +6.00 %);
  * MASTER while player 2 has it: a request first (not master yet, the request out to player 2), then master by its yield, and player
    2 lets go; the tempo is the fader's +6.00 % (nothing was parked);
  * KEY SYNC off: key 0; KEYSHIFT -3: key -3; MASTER released: nobody is master, SYNC off as it was;
  * SYNC with no master: player 2 is asked to be master (sync control 01), and the deck locks to it by 15700 ms;
  * the handover when player 2's track ends: master, SYNC lit (kept), at exactly the matched tempo 128/122 — NOT the fader's +6 % —
    and the toast; the fader to +7 % leaves it there; through it to +4 %: exactly +4.00 %;
  * MASTER released with the SYNC button on: SYNC on at once, player 2 asked to be master again, locked by 17900 ms;
  * the master's half-beat jump: the follower slides after it, an even bend of half a beat in 2.0 s (11.7 %), and is in after that (Q309);
  * SYNC off then MASTER: the request, then master at exactly the parked tempo; the fader to +5 % (away) leaves it; through it to +2 %:
    exactly +2.00 %;
  * player 2 asks for master: we yield (our handoff field names it), it asserts, we are free at exactly +2.00 % (SYNC off), the toast;
  * a mixer's sync control: 0x10 SYNC on; 0x01 a request and then master at exactly the matched tempo (no correction of that moment is
    kept), SYNC lit; 0x20 SYNC off while master (the button state only);
  * MASTER released, SYNC: player 2 asked again, locked by 25800 ms; player 2 falls silent while master: 7 s on we still follow it, by
    8.5 s we are master by a handover (the log says why, two handover toasts in the session);
  * our beat packets (what the beat thread would send): at least 50, each beat number once per pass, the beat in the bar counting
    1-2-3-4, the spacing while we are master (a steady tempo: +6 %, +4 %, +2 %, the matched one) 60 s / (122 x the pitch in the packet)
    within 1.5 ms, "next beat" the grid's 491-492 ms at +0 %; our status decodes to itself every time (no "OUR STATUS DID NOT DECODE");
  * every beat goes out (the sim's stand-in for the beat thread logs each posted beat whose time came without it being cancelled or
    replaced): while the deck plays, the beats sent are consecutive — a beat number skipped is a beat a follower never got, allowed only
    across a PLAY or a LOAD (a pause, PLAY in phase, a new track). The second review found a posted beat cancelled or replaced in the
    last millisecond before it was due when the clock's estimate had moved past it (4 of 73 in this session).
usage: sync_check.py TRACE.txt"""
import re, sys

LINE = re.compile(r"sim: ev (\d+) (\S+) (-?\d+) (-?\d+) -> pos \d+ playing (\d) .* pitch (-?\d+) sync (\d) master (\d) key (-?\d+) bpm (\d+) err (-?\d+) locked (\d) "
                  r"num (\d+) mh (-?\d+) req (\d+) want (\d) peer_master (\d) peer_mh (-?\d+)")
STARTED = re.compile(r"sync: PLAY in phase with .*: (?:moved ([-+]\d+\.\d+) beat|waits (\d+) ms for its beat)")
SKIPPED = re.compile(r"sync: on the beat of .*: skipped ([-+]\d+\.\d+) beat")
BEAT = re.compile(r"sim: beat (-?\d+) \((\d)/4\) due (-?\d+) us, next (\d+) ms, bpm (\d+)\.(\d+), pitch ([-+]\d+\.\d+)%")
SENT = re.compile(r"sim: beat (-?\d+) sent \(due (-?\d+) us\)")
TARGET_Q16 = (12800 << 16) // 12200          # the matched tempo, as the sync computes it (Q16)


def main():
    ev = []; started = []; skipped = []; toasts = []; logs = []; beats = []; sent = []
    for ln in open(sys.argv[1], encoding="utf-8", errors="replace"):
        logs.append(ln.rstrip("\n"))
        if ln.startswith("toast: "):
            toasts.append(ln.strip()[7:])
        m = LINE.search(ln)
        if m:
            t, name, a1, a2, playing, pitch, sync, master, key, bpm, err, locked, num, mh, req, want, pm, pmh = m.groups()
            ev.append(dict(t=int(t), name=name, a1=int(a1), playing=int(playing), pq=int(pitch), pitch=int(pitch) / 65536.0, sync=int(sync),
                           master=int(master), key=int(key), err=int(err) / 65536.0, locked=int(locked), num=int(num), mh=int(mh),
                           req=int(req), want=int(want), pm=int(pm), pmh=int(pmh)))
        st = STARTED.search(ln)
        if st:
            started.append(f"waited {st.group(2)} ms" if st.group(2) else f"moved {st.group(1)} beat")
            if st.group(1) and not 0 <= float(st.group(1)) <= 0.501 or st.group(2) and int(st.group(2)) > 235:
                started[-1] += " (WRONG)"
        sk = SKIPPED.search(ln)
        if sk:
            skipped.append((ev[-1]["t"] if ev else 0, float(sk.group(1))))
        b = BEAT.search(ln)
        if b:
            idx, bb, due, nxt, b1, b2, p = b.groups()
            beats.append(dict(idx=int(idx), bb=int(bb), due=int(due), next=int(nxt), bpm=int(b1) + int(b2) / 100.0, pitch=1 + float(p) / 100))
        sb = SENT.search(ln)
        if sb:
            sent.append(dict(idx=int(sb.group(1)), due=int(sb.group(2))))
    fails = []

    def at(t, name):
        for e in ev:
            if e["t"] == t and e["name"] == name:
                return e
        fails.append(f"no trace line for {name} at {t} ms")
        return None

    def has(pat):
        return any(re.search(pat, ln) for ln in logs)

    target = 12800 / 12200
    sync_on = at(1000, "SYNC")
    if sync_on and not sync_on["sync"]:
        fails.append("SYNC at 1000 ms did not switch sync on")
    synced = [e for e in ev if 1000 < e["t"] < 8100]
    late = [e for e in synced if not 5000 <= e["t"] < 5800 and not 7200 <= e["t"] < 7850]   # (paused, waiting, or just started: the trace's err is from before)
    if len(late) < 10 or any(abs(e["err"]) >= 0.01 or not e["locked"] for e in late):
        bad = [(e["t"], round(e["err"], 4), e["locked"]) for e in late if abs(e["err"]) >= 0.01 or not e["locked"]][:3]
        fails.append(f"not locked from the first trace after SYNC on (t, err beat, locked): {bad}")
    if any(abs(e["pitch"] / target - 1) > 0.016 for e in synced):
        fails.append("from SYNC on, the pitch left the 1.5 % hold band around 128/122")
    at_sync = [by for t, by in skipped if t == 1000]
    if len(at_sync) != 1 or not 0.01 < abs(at_sync[0]) <= 0.501:
        fails.append(f"SYNC while playing did not skip onto the beat, once, half a beat at most: {at_sync}")
    resume = at(5850, "TRACE")
    if resume and (not resume["playing"] or not resume["locked"] or abs(resume["err"]) >= 0.01):
        fails.append(f"PLAY after the pause did not start in phase: playing {resume['playing']} locked {resume['locked']} err {resume['err']:.4f}")
    if len(started) != 2 or any("WRONG" in s for s in started):
        fails.append(f"'PLAY in phase' lines: {started}, expected 2, each waiting half a beat at most or moved on by it at most: the start on the beat did not run")
    resume2 = at(7900, "TRACE")
    if resume2 and (not resume2["playing"] or not resume2["locked"] or abs(resume2["err"]) >= 0.01 or resume2["key"] != 4):
        fails.append(f"PLAY after the pause with the key shift on did not start in phase: playing {resume2['playing']} locked {resume2['locked']} err {resume2['err']:.4f} key {resume2['key']}")
    ks = at(6100, "KEYSYNC")
    if ks and ks["key"] != 4:
        fails.append(f"KEY SYNC: key shift {ks['key']}, expected +4 (Fm -> Am)")
    kf = at(8900, "TRACE")
    if not kf or kf["key"] != -1:
        fails.append(f"KEY SYNC does not follow player 2's next track: key shift {kf and kf['key']}, expected -1 (Fm -> Em, the relative of G)")
    p3 = at(8000, "PITCH")
    if p3 and (abs(p3["pitch"] / target - 1) > 0.016 or not p3["sync"]):
        fails.append(f"the fader at +3 % moved a synced deck: pitch {p3['pitch']:.4f}")
    off = at(8100, "SYNC")
    if off and (off["sync"] or abs(off["pitch"] / target - 1) > 0.016):
        fails.append(f"SYNC off: sync {off['sync']}, pitch {off['pitch']:.4f} (expected the synced pitch kept)")
    p6 = at(8200, "PITCH")
    if p6 and abs(p6["pitch"] - 1.06) > 0.0002:
        fails.append(f"the fader at +6 % did not take over: pitch {p6['pitch']:.4f}")
    ask, ma = at(9000, "MASTER"), at(9300, "TRACE")
    if ask and (ask["master"] or ask["req"] != 2):
        fails.append(f"MASTER while player 2 has it: master {ask['master']} request to {ask['req']} (expected a request to player 2 first)")
    if ma and (not ma["master"] or ma["sync"] or ma["pm"] or abs(ma["pitch"] - 1.06) > 0.0002):
        fails.append(f"MASTER by request: master {ma['master']} sync {ma['sync']} player 2 still master {ma['pm']} pitch {ma['pitch']:.4f} (expected ours, at the fader's +6.00 %)")
    if not (has(r"sync: MASTER: asking player 2 .* to hand it over") and has(r"sim: peer: asked for master: yields it") and has(r"sync: master taken \(handoff with player 2\)")):
        fails.append("the takeover by request is not in the log (asking / yields / taken)")
    k0 = at(10000, "KEYSYNC")
    if k0 and k0["key"] != 0:
        fails.append(f"KEY SYNC off left key {k0['key']}")
    km = at(10100, "KEYSHIFT")
    if km and km["key"] != -3:
        fails.append(f"KEYSHIFT -3 gave {km['key']}")
    rel = at(10200, "MASTER")
    if rel and (rel["master"] or rel["sync"]):
        fails.append(f"MASTER pressed again: master {rel['master']} sync {rel['sync']} (expected released, SYNC off as it was)")
    s2 = at(10300, "SYNC")
    if s2 and not s2["sync"]:
        fails.append("SYNC at 10300 ms did not switch sync on")
    if not has(r"sync: SYNC ON \(1 player heard, asking one to be master\)"):
        fails.append("SYNC with no master did not ask player 2 to be master")
    again = at(15700, "TRACE")
    if again and (not again["sync"] or not again["locked"] or abs(again["err"]) >= 0.01 or abs(again["pitch"] / target - 1) > 0.016):
        fails.append(f"SYNC with player 2 asked to be master: not locked by 15700 ms (sync {again['sync']} locked {again['locked']} err {again['err']:.4f} pitch {again['pitch']:.4f})")
    ho = at(16100, "SHOT")
    if ho and (not ho["master"] or ho["sync"] or not ho["want"] or ho["pq"] != TARGET_Q16):
        fails.append(f"the handover: master {ho['master']} sync {ho['sync']} SYNC lit {ho['want']} pitch {ho['pitch']:.5f} (expected master at exactly 128/122 = {TARGET_Q16 / 65536:.5f}, not the fader's 1.0600)")
    p7 = at(16200, "PITCH")
    if ho and p7 and p7["pq"] != ho["pq"]:
        fails.append(f"after the handover the fader to +7 % moved the tempo: {ho['pitch']:.4f} -> {p7['pitch']:.4f}")
    p4 = at(16300, "PITCH")
    if p4 and abs(p4["pitch"] - 1.04) > 0.0002:
        fails.append(f"the fader through the kept tempo to +4 % did not take over: pitch {p4['pitch']:.4f}")
    r2 = at(16600, "MASTER")
    if r2 and (r2["master"] or not r2["sync"]):
        fails.append(f"MASTER released with the SYNC button on: master {r2['master']} sync {r2['sync']} (expected SYNC on at once)")
    if sum(1 for ln in logs if "sim: peer: asked to become master: it is" in ln) < 3:
        fails.append("player 2 was not asked to be master each time our SYNC had no master (10300, 16600, 22700)")
    f2 = at(17900, "TRACE")
    if f2 and (not f2["sync"] or not f2["locked"] or abs(f2["err"]) >= 0.01):
        fails.append(f"following player 2 again: not locked by 17900 ms (locked {f2['locked']} err {f2['err']:.4f})")
    slide = [e for e in ev if 18400 <= e["t"] <= 20000 and e["name"] == "TRACE"]
    even = 0.5 * 60000 / 128 / 2000              # half a beat of 128 BPM in 2.0 s
    if len(slide) != 5 or any(abs(abs(e["pitch"] / target - 1) - even) > 0.004 for e in slide) or max(e["pq"] for e in slide) != min(e["pq"] for e in slide):
        fails.append(f"the master's half-beat jump: no even slide of {even * 100:.1f} % after it: {[(e['t'], round(e['pitch'] / target - 1, 4)) for e in slide]}")
    if slide and max(abs(e["err"]) for e in slide) < 0.3:
        fails.append("the master's jump was not half a beat: the slide check proves nothing")
    after = [e for e in ev if e["t"] in (20400, 20800) and e["name"] == "TRACE"]
    if len(after) != 2 or any(not e["locked"] or abs(e["err"]) >= 0.01 or abs(e["pitch"] / target - 1) > 0.016 for e in after):
        fails.append(f"... not in 2.0 s after it: {[(e['t'], e['locked'], round(e['err'], 4)) for e in after]}")
    off2, ask2, ma2 = at(21000, "SYNC"), at(21100, "MASTER"), at(21200, "SHOT")
    if off2 and ask2 and ma2 and (off2["sync"] or ask2["req"] != 2 or not ma2["master"] or ma2["pq"] != off2["pq"] or abs(off2["pitch"] - 1.04) < 0.002):
        fails.append(f"SYNC off then MASTER: sync {off2['sync']} request {ask2['req']} master {ma2['master']} pitch {off2['pitch']:.4f} -> {ma2['pitch']:.4f} (expected the parked tempo kept exactly, away from the fader's 1.0400)")
    p5 = at(21300, "PITCH")
    if ma2 and p5 and p5["pq"] != ma2["pq"]:
        fails.append(f"the fader to +5 % (away from the parked tempo) moved it: {ma2['pitch']:.4f} -> {p5['pitch']:.4f}")
    p9 = at(21400, "PITCH")
    if p9 and abs(p9["pitch"] - 1.02) > 0.0002:
        fails.append(f"the fader moved through the parked tempo to +2 % did not take over: pitch {p9['pitch']:.4f}")
    req, lost = at(21500, "PEERREQ"), at(21600, "TRACE")
    if req and req["mh"] != 2:
        fails.append(f"player 2 asked for master: our handoff field is {req['mh']}, expected 2")
    if p9 and lost and (lost["master"] or lost["sync"] or not lost["pm"] or lost["pq"] != p9["pq"]):
        fails.append(f"master handed to player 2: master {lost['master']} sync {lost['sync']} player 2 master {lost['pm']} pitch {p9['pitch']:.4f} -> {lost['pitch']:.4f} (expected free at the same tempo)")
    if "MASTER MOVED TO ANOTHER PLAYER" not in toasts:
        fails.append("no 'MASTER MOVED TO ANOTHER PLAYER' toast when player 2 took master")
    c10, c01, cm, c20 = at(21700, "PEERCTL"), at(22200, "PEERCTL"), at(22400, "TRACE"), at(22500, "PEERCTL")
    if c10 and not c10["sync"]:
        fails.append("sync control 0x10 did not switch SYNC on")
    if c01 and (c01["master"] or c01["req"] != 2):
        fails.append(f"sync control 0x01: master {c01['master']} request {c01['req']} (expected a request to player 2)")
    if cm and (not cm["master"] or not cm["want"] or cm["pq"] != TARGET_Q16):
        fails.append(f"master by the mixer's 0x01: master {cm['master']} SYNC lit {cm['want']} pitch {cm['pitch']:.5f} (expected the matched {TARGET_Q16 / 65536:.5f})")
    if c20 and (not c20["master"] or c20["want"]):
        fails.append(f"sync control 0x20 while master: master {c20['master']} SYNC lit {c20['want']} (expected master, SYNC off)")
    r3, s3, l3 = at(22600, "MASTER"), at(22700, "SYNC"), at(25800, "TRACE")
    if r3 and (r3["master"] or r3["sync"]):
        fails.append(f"MASTER released at 22600: master {r3['master']} sync {r3['sync']}")
    if s3 and not s3["sync"]:
        fails.append("SYNC at 22700 did not switch it on")
    if l3 and (not l3["locked"] or abs(l3["err"]) >= 0.01):
        fails.append(f"not locked to player 2 by 25800 ms (locked {l3['locked']} err {l3['err']:.4f})")
    still, gone = at(33000, "TRACE"), at(34500, "TRACE")
    if not still or still["master"] or not still["sync"]:
        fails.append(f"player 2 silent for 7 s while master: we are master {still and still['master']} sync {still and still['sync']} (expected still following it: no takeover inside 8 s)")
    if not gone or not gone["master"] or gone["sync"]:
        fails.append(f"player 2 silent for 8.5 s while master: we are master {gone and gone['master']} sync {gone and gone['sync']} (expected master by a handover)")
    if not has(r"sync: master taken in a handover \(the master fell silent\)"):
        fails.append("no 'master taken in a handover (the master fell silent)' line")
    if toasts.count("MASTER (HANDOVER)") != 2:
        fails.append(f"{toasts.count('MASTER (HANDOVER)')} 'MASTER (HANDOVER)' toast(s), expected 2 (the track end, the silence)")
    if has(r"OUR STATUS DID NOT DECODE"):
        fails.append("our status did not decode to itself")
    # our beat packets
    if len(beats) < 50:
        fails.append(f"{len(beats)} beat packet(s) posted, expected at least 50 over 29 s of playing")
    seen = {}; bar_bad = 0; spacing = []; nxt_bad = 0
    master_spans = [(9100000, 10150000), (16050000, 16550000), (21150000, 21450000), (22250000, 22550000), (34200000, 35500000)]   # (us) master at a steady tempo
    for i, b in enumerate(beats):
        if i and b["idx"] == beats[i - 1]["idx"] + 1 and (b["bb"] - beats[i - 1]["bb"]) % 4 != 1:
            bar_bad += 1
        if i and b["idx"] == beats[i - 1]["idx"] + 1 and b["pitch"] == beats[i - 1]["pitch"] and any(lo <= beats[i - 1]["due"] and b["due"] <= hi for lo, hi in master_spans):
            exp = 60000.0 / (122.0 * b["pitch"]); spacing.append(((b["due"] - beats[i - 1]["due"]) / 1000.0, exp))
        if not 490 <= b["next"] <= 493:
            nxt_bad += 1
        seen.setdefault(b["idx"], []).append(b["due"])
    twice = [k for k, d in seen.items() if len(d) > 1 and max(d) - min(d) > 400000]   # the same beat sent again a beat or more later: only after a jump back (none in this session)
    if twice:
        fails.append(f"beats posted twice: {twice[:5]}")
    if bar_bad:
        fails.append(f"{bar_bad} beat(s) whose beat in the bar does not follow the one before")
    if len(spacing) < 3 or any(abs(g - e) > 1.5 for g, e in spacing):
        fails.append(f"our beats while master: (spacing, expected) {[(round(g, 2), round(e, 2)) for g, e in spacing]} ms, each within 1.5 ms, at least 3")
    if nxt_bad:
        fails.append(f"{nxt_bad} beat packet(s) with a 'next beat' other than the grid's 491-492 ms")
    # every beat goes out: consecutive beat numbers among the beats sent, except across a PLAY, a LOAD or a moment not playing
    unsent = []
    for p, b in zip(sent, sent[1:]):
        if b["idx"] != p["idx"] + 1 and not any(p["due"] // 1000 <= e["t"] <= b["due"] // 1000 and (e["name"] in ("PLAY", "LOAD") or not e["playing"]) for e in ev):
            unsent.append((p["idx"], b["idx"], p["due"] // 1000, b["due"] // 1000))
    if len(sent) < 50 or len(sent) < len(beats) * 0.9:
        fails.append(f"{len(sent)} beat(s) sent of {len(beats)} posted")
    if unsent:
        fails.append(f"beats never sent while playing (sent before, sent after, at ms): {unsent[:6]}")
    if fails:
        print("SYNC CHECK FAILED:")
        for f in fails:
            print("  " + f)
        return 1
    lk = [e for e in late if e["t"] < 8100]
    print(f"sync check: SYNC while playing: skipped {at_sync[0]:+.3f} beat, locked at the next trace (phase within 0.01 beat); PLAY after a pause started in "
          f"phase ({started[0]}; with the key shift on {started[1]}, err {resume2['err']:+.4f} after); then |err| <= "
          f"{max(abs(e['err']) for e in lk):.4f} beat at {min(e['pitch'] for e in lk):.4f}..{max(e['pitch'] for e in lk):.4f}x (128/122 = {target:.4f}); "
          f"key sync +4; fader parked, taken over at +6.00 %; MASTER by request (player 2 yielded, let go); key shift -3; master released, SYNC "
          f"asked player 2 to be master; the handover at its track's end kept exactly {ho['pitch']:.5f}x (not the fader's +6 %), the fader took "
          f"over at +4.00 %; the master's half-beat jump ({max(abs(e['err']) for e in slide):.2f} beat): the follower slid after it at "
          f"{max(abs(e['pitch'] / target - 1) for e in slide) * 100:.2f} % for 2.0 s; MASTER after SYNC off kept {ma2['pitch']:.4f}x, the fader took over "
          f"at +2.00 %; yielded to player 2 free at {lost['pitch']:.4f}x; the mixer's 10/01/20 (master at the matched {cm['pitch']:.5f}x); player 2 "
          f"silent: master by a handover; {len(beats)} beat packets, {len(spacing)} pairs while master within {max(abs(g - e) for g, e in spacing):.2f} ms of "
          f"60 s / (122 x pitch); {len(sent)} sent, none lost while playing")
    return 0


if __name__ == "__main__":
    sys.exit(main())
