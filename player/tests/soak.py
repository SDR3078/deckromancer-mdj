#!/usr/bin/env python3
"""soak.py — a long random session for the sim (mdj_player --sim ...): N minutes of playback with the
events a DJ produces, in a reproducible order (--seed). Two modes:
  --mode track    one track given with --track (no LOADs): MDJ_SIM_REF can self-check every block
                  rendered at 1.0 outside loops against the sequential decode
  --mode library  the stick layout (--stick): LOADs among the three real tracks, browser traffic,
                  SORT, playlists, rekordbox My Settings loads, cue write-back on the copies
usage: soak.py --minutes 60 --seed 1 --mode track [--track-ms 417000] > script.txt
soak.sh runs the whole thing and judges the results (FINDINGS Addendum 33)."""
import argparse, random

ap = argparse.ArgumentParser()
ap.add_argument("--minutes", type=float, default=60)
ap.add_argument("--seed", type=int, default=1)
ap.add_argument("--mode", choices=["track", "library"], default="track")
ap.add_argument("--track-ms", type=int, default=417000, help="track length for SEEK targets (track A, row 134: 417.8 s)")
ap.add_argument("--shot-every", type=int, default=300, help="seconds between screenshots (0 = none)")
a = ap.parse_args()
rnd = random.Random(a.seed)
end_ms = int(a.minutes * 60000)
ev = []                                     # (ms, text)
def at(ms, text): ev.append((int(ms), text))

# --- state the generator tracks so the session stays plausible ---
playing = False; slip = 0; quant = 1; mt = 0; rev = 0; loop_on = False; track_ms = a.track_ms
lib_tracks = {522: 151500, 134: 417000, 78: 240000}          # id -> length ms (row 78, track C: ~4 min)
cur_id = 134
WEIGHTS = [
    ("play", 8), ("cue", 6), ("hot", 10), ("loop", 6), ("slip", 3), ("quant", 2), ("mt", 3), ("pitch", 6),
    ("nudge", 4), ("scratch", 5), ("call", 3), ("seek", 4), ("rev", 2), ("jump", 4), ("beatloop", 2),
    ("loopsize", 2), ("mem", 2), ("memdel", 1), ("zoom", 2), ("wave", 2), ("time", 1), ("range", 1),
    ("load", 3 if a.mode == "library" else 0), ("browse", 2 if a.mode == "library" else 0),
    ("myset", 1 if a.mode == "library" else 0),
    ("usb", 1 if a.mode == "library" else 0),       # the stick pulled for 2-45 s and put back (Addendum 35)
]
names = [w[0] for w in WEIGHTS]; weights = [w[1] for w in WEIGHTS]
seeks = 0; loads = 0; hots = 0; usbs = 0; usb_back_ms = 0          # usb_back_ms: no LOAD/browse/My Settings until the stick is back

t = 0
# CDJ behaviours under test too (Addendum 35): a vinyl brake/start time on half the sessions, load lock and play mode at random
if rnd.random() < 0.5: at(0, f"BRAKE {rnd.randint(100, 800)} {rnd.randint(50, 400)}")
if rnd.random() < 0.3: at(0, "LOADLOCK 1")
at(0, f"PLAYMODE {rnd.randint(0, 1)}")
if a.mode == "library":
    at(0, f"LOAD {cur_id}"); t = 500
at(t, "PLAY"); playing = True; t += 2000
next_shot = a.shot_every * 1000 if a.shot_every else None; shot_n = 0
while t < end_ms - 3000:
    if next_shot and t >= next_shot:
        shot_n += 1; at(t, f"SHOT soak_{shot_n:02d}.ppm"); next_shot += a.shot_every * 1000
    kind = rnd.choices(names, weights)[0]
    if t < usb_back_ms and kind in ("load", "browse", "myset", "usb"): kind = "play"
    if kind == "play":
        at(t, "PLAY"); playing = not playing; t += rnd.randint(300, 6000)
    elif kind == "cue":
        at(t, "CUE_DOWN"); hold = rnd.randint(100, 1500); at(t + hold, "CUE_UP"); t += hold + rnd.randint(200, 3000)
    elif kind == "hot":
        n = rnd.randint(0, 7); hots += 1; at(t, f"HOT {n} 0")
        if rnd.random() < 0.3: at(t + rnd.randint(100, 800), f"HOT_UP {n}")
        t += rnd.randint(300, 5000)
    elif kind == "loop":
        at(t, f"LOOP {rnd.choice([1, 2, 4, 8, 16])}"); loop_on = True; t += rnd.randint(800, 9000)
        if rnd.random() < 0.8: at(t, "LOOP_EXIT"); loop_on = False; t += rnd.randint(200, 2000)
    elif kind == "slip":
        slip ^= 1; at(t, f"SLIP {slip}"); t += rnd.randint(200, 3000)
    elif kind == "quant":
        quant ^= 1; at(t, f"QUANT {quant}"); t += rnd.randint(200, 2000)
    elif kind == "mt":
        mt ^= 1; at(t, f"MT {mt}"); t += rnd.randint(500, 8000)
    elif kind == "pitch":
        at(t, f"PITCH {rnd.choice([0, 0, rnd.randint(-16, 16)])}"); t += rnd.randint(500, 8000)
    elif kind == "nudge":                      # the platter rim pushed: a few extra ticks per 2 ms poll for 100-400 ms
        d = rnd.choice([-1, 1]) * rnd.randint(1, 4)
        for k in range(rnd.randint(50, 200)): at(t + k * 2, f"JOG {d} 0")
        t += rnd.randint(500, 3000)
    elif kind == "scratch":                    # hand on the platter: 2 ms polls, 1..12 ticks each (nominal is 2.3), direction changes, 0.2-1.5 s
        at(t, "TOUCH 1"); tt = t + 2; dirn = rnd.choice([-1, 1])
        for k in range(rnd.randint(100, 750)):
            if rnd.random() < 0.02: dirn = -dirn
            at(tt, f"JOG {dirn * rnd.randint(1, 12)} 1"); tt += 2
        at(tt + 2, "TOUCH 0"); t = tt + rnd.randint(300, 3000)
    elif kind == "call":
        at(t, f"CALL {rnd.randint(0, 3)}"); t += rnd.randint(300, 4000)
    elif kind == "seek":
        seeks += 1; at(t, f"SEEK {rnd.randint(0, track_ms - 5000)}"); t += rnd.randint(500, 6000)
    elif kind == "rev":
        at(t, "REV 1"); t += rnd.randint(500, 4000); at(t, "REV 0"); t += rnd.randint(300, 2000)
    elif kind == "jump":
        at(t, f"JUMP {rnd.choice([-32, -16, -8, -4, 4, 8, 16, 32])}"); t += rnd.randint(300, 4000)
    elif kind == "beatloop":
        at(t, "BEATLOOP"); t += rnd.randint(1000, 8000); at(t, "LOOP_EXIT"); t += rnd.randint(200, 2000)
    elif kind == "loopsize":
        at(t, f"LOOPSIZE {rnd.choice([-1, 1])}"); t += rnd.randint(200, 2000)
    elif kind == "mem":
        at(t, "MEM"); t += rnd.randint(300, 3000)
    elif kind == "memdel":
        at(t, "MEMDEL"); t += rnd.randint(300, 3000)
    elif kind == "zoom":
        at(t, "ZOOM"); t += rnd.randint(200, 2000)
    elif kind == "wave":
        at(t, "WAVE"); t += rnd.randint(200, 2000)
    elif kind == "time":
        at(t, "TIME"); t += rnd.randint(200, 2000)
    elif kind == "range":
        at(t, f"PITCHRANGE {rnd.randint(0, 3)}"); t += rnd.randint(200, 2000)
    elif kind == "load":
        cur_id = rnd.choice(list(lib_tracks)); track_ms = lib_tracks[cur_id]; loads += 1
        at(t, f"LOAD {cur_id}"); t += 300; at(t, "PLAY"); playing = True; t += rnd.randint(1000, 8000)
    elif kind == "browse":
        at(t, "SCREEN browse"); tt = t + 100
        for k in range(rnd.randint(1, 8)): at(tt, f"ROTARY {rnd.choice([-1, 1]) * rnd.randint(1, 20)} {1 if rnd.random() < 0.2 else 0}"); tt += rnd.randint(50, 400)
        if rnd.random() < 0.3: at(tt, "SORT"); tt += 200
        if rnd.random() < 0.3: at(tt, "PLAYLISTS"); tt += 200; at(tt, "OPEN"); tt += 200; at(tt, "ROTARY 3 0"); tt += 200
        at(tt, "SCREEN deck"); t = tt + rnd.randint(300, 3000)
    elif kind == "myset":
        at(t, "MYSETTINGS"); t += rnd.randint(500, 5000)
    elif kind == "usb":
        usbs += 1; at(t, "USB 0"); gap = rnd.randint(2000, 45000); at(t + gap, "USB 1"); usb_back_ms = t + gap + 1500; t += rnd.randint(300, 3000)
at(end_ms, "END")
ev.sort(key=lambda e: e[0])
print(f"# soak: {a.minutes:g} min, seed {a.seed}, mode {a.mode}, {len(ev)} events, {seeks} SEEKs, {hots} hot cue presses, {loads} LOADs, {usbs} USB pulls")
for ms, text in ev: print(f"{ms} {text}")
