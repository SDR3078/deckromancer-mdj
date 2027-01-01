#!/usr/bin/env python3
"""soak_seeds.py — soak BREADTH (FINDINGS Addendum 41): the canonical soak (soak_run.py) runs one random DJ
hour per mode (seed 1 track, seed 2 library); the engine gaps of Addendum 37 came from a *different random
walk* through the same code. This sweeps many independent seeds — every one an hour of random DJ traffic from
soak.py — judged with soak_run.py's exact criteria:
  track (MP3)  : rc 0, every block at 1.0 outside loops/jog bit-equal to the sequential decode, underruns (and since
                 test player 6f2 the silent stop's held periods) <= far jumps, 0 cue write errors
  track (FLAC) : the same on a lossless copy (dr_flac + probe-table seeks)
  library      : rc 0, underruns and silent stops (but while the USB is out) <= far jumps + 2*USB pulls + loads, every
                 LOAD ok, every USB pull reopens,
                 My Settings loaded, settings persisted
  ASan/UBSan/LSan: full-length track + library hours on the sanitizer build, no report
Sessions run two at a time (the box this runs on has 2 cores).
usage: soak_seeds.py --real DIR [--seeds 3-18] [--flac-seeds 3-6] [--asan-seeds 3-4] [--minutes 60] [--out DIR]
DIR is verify.sh's MDJ_REAL; its track A (the export's row 134) is found by tests/real_tracks.py through the stick's own export: no
track is named here (DECISIONS Q85). Exit code = failures."""
import argparse, os, re, shutil, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True                  # (python3 -I ignores PYTHONDONTWRITEBYTECODE: no cache in the tree)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import real_tracks

ap = argparse.ArgumentParser()
ap.add_argument("--real", required=True); ap.add_argument("--minutes", type=float, default=60)
ap.add_argument("--seeds", default="3-18"); ap.add_argument("--flac-seeds", default="3-6"); ap.add_argument("--asan-seeds", default="3-4")
ap.add_argument("--out", default=None); ap.add_argument("--jobs", type=int, default=2)
a = ap.parse_args()
def rng(s):   # "3-18", "3,7,11", "3-6,11" or "" (none)
    out = []
    for part in filter(None, s.split(",")):
        lo, _, hi = part.partition("-"); out += list(range(int(lo), int(hi or lo) + 1))
    return out
HERE = os.path.dirname(os.path.abspath(__file__)); os.chdir(HERE)
OUT = a.out or tempfile.mkdtemp(prefix="soakseeds_"); os.makedirs(OUT, exist_ok=True)
R = os.path.abspath(a.real); PDB = f"{R}/stick/PIONEER/rekordbox/export.pdb"
TA = real_tracks.tracks(R, PDB)["A"]; MP3 = TA + ".mp3"; TA_STICK = real_tracks.rows(PDB)[real_tracks.ROWS["A"]][0].lstrip("/")
MAD = [f"../src/{f}" for f in "mp3/bit.c mp3/fixed.c mp3/frame.c mp3/huffman.c mp3/layer12.c mp3/layer3.c mp3/stream.c mp3/synth.c mp3/timer.c mp3/version.c".split()]
results = []   # (name, ok, message)

def sh(cmd, env=None):
    e = dict(os.environ); e.update(env or {})
    t0 = time.time(); p = subprocess.run(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=e)
    return p.returncode, p.stdout, time.time() - t0
def field(log, pat, default=None):
    m = re.search(pat, log); return m.group(1) if m else default

# ---- builds (once) ----
print(f"== soak breadth: {a.minutes:g}-min sessions, track seeds {a.seeds}, FLAC seeds {a.flac_seeds}, library seeds {a.seeds}, ASan seeds {a.asan_seeds}; out {OUT}")
rc, log, _ = sh(f"gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -I../src/mp3 -o {OUT}/mdj_player ../src/mdj_player.c {' '.join(MAD)} ../src/atomics.c -lpthread -lm")
if rc: print(log); sys.exit("host player build failed")
open(f"{OUT}/mp3dump.c", "w").write('#include "dj/mdj_mp3.h"\nint main(int c,char**v){(void)c; mdj_mp3_t m; if(mdj_mp3_open(&m,v[1],0))return 1; FILE*o=fopen(v[2],"wb"); int16_t b[4096*2]; for(;;){uint32_t n=mdj_mp3_decode(&m,b,4096); if(!n)break; fwrite(b,4,n,o);} fclose(o); return 0;}\n')
rc, log, _ = sh(f"gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -I../src -I../src/mp3 -o {OUT}/mp3dump {OUT}/mp3dump.c {' '.join(MAD)}")
rc, log, _ = sh(f"{OUT}/mp3dump {MP3} {OUT}/ta.ref.raw"); assert rc == 0, "reference decode"
flac = f"{OUT}/ta.flac"; have_flac = False
if shutil.which("ffmpeg"):
    sh(f"ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i {OUT}/ta.ref.raw -c:a flac {flac}"); have_flac = os.path.exists(flac)
asan = None
if rng(a.asan_seeds):
    objs = []
    for f in MAD:
        o = f"{OUT}/{os.path.basename(f)[:-2]}.o"; sh(f"gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -I../src/mp3 -fwrapv -fsanitize=address -c {f} -o {o}"); objs.append(o)
    rc, log, _ = sh(f"gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -I../src/mp3 -fwrapv -fsanitize=address,undefined -fno-sanitize-recover=undefined -o {OUT}/mdj_player_asan ../src/mdj_player.c {' '.join(objs)} ../src/atomics.c -lpthread -lm")
    asan = f"{OUT}/mdj_player_asan" if rc == 0 else None
    if not asan: print(log)

def stick_copy(name):
    st = f"{OUT}/{name}.stick"; shutil.rmtree(st, ignore_errors=True); shutil.copytree(f"{R}/stick", st, symlinks=True)
    if have_flac:   # track A on the stick copy (its row's file path) becomes the FLAC under its .mp3 name (content sniffing), never through a symlink
        d = os.path.join(st, TA_STICK)
        if os.path.islink(d): os.remove(d)
        shutil.copy(flac, d)
    os.makedirs(f"{st}/PIONEER", exist_ok=True)
    for f in os.listdir("testdata/mysetting/PIONEER"): shutil.copy(f"testdata/mysetting/PIONEER/{f}", f"{st}/PIONEER/{f}")
    shutil.rmtree(f"{st}/MDJ", ignore_errors=True)
    return st

def run_track(seed, kind):   # kind: mp3 | flac | asan
    name = f"{kind}{seed}"; script = f"{OUT}/{name}.txt"
    subprocess.run(f"python3 -I soak.py --minutes {a.minutes} --seed {seed} --mode track --shot-every 0 > {script}", shell=True, check=True)
    head = open(script).readline().strip()
    shutil.copy(TA + ".DAT", f"{OUT}/{name}.DAT"); shutil.copy(TA + ".EXT", f"{OUT}/{name}.EXT")
    binary = asan if kind == "asan" else f"{OUT}/mdj_player"
    env = {"MDJ_SIM_TRACE": "1", "MDJ_SIM_REF": f"{OUT}/ta.ref.raw"}
    if kind == "asan": env.update({"ASAN_OPTIONS": "detect_leaks=1", "UBSAN_OPTIONS": "print_stacktrace=1"})
    rc, log, dt = sh(f"{binary} --sim {OUT}/{name}.raw {script} --track {flac if kind == 'flac' else MP3} {OUT}/{name}.DAT {OUT}/{name}.EXT --settings {OUT}/{name}.set --save-cues --shots {OUT}", env=env)
    open(f"{OUT}/{name}.log", "w").write(log)
    try: os.remove(f"{OUT}/{name}.raw")        # an hour of PCM is 635 MB: keep the logs, not the audio
    except OSError: pass
    seeks = int(field(head, r"(\d+) SEEKs", "0")); under = int(field(log, r"(\d+) window underruns", "-1"))
    held = int(field(log, r"(\d+) held by the silent stop", "-1")); under = under + held if under >= 0 and held >= 0 else -1   # (test player 6f2: the silent stop's hold is silence too)
    errs = int(field(log, r"(\d+) error\(s\)", "0")); frames = int(field(log, r"sim: (\d+) frames", "0"))
    bad = re.search(r"ERROR: (Address|Leak)Sanitizer|runtime error:", log)
    probs = []
    if rc != 0 or frames == 0: probs.append(f"rc {rc}")
    if "self-check ok" not in log or "SELF-CHECK FAILED" in log: probs.append("self-check failed")
    if not (0 <= under <= seeks): probs.append(f"underruns and silent stops {under} > far jumps {seeks}")
    if errs: probs.append(f"{errs} cue write errors")
    if bad: probs.append(bad.group(0))
    return name, not probs, f"{frames/44100/60:.0f} min in {dt:.0f} s, {under} underruns / {seeks} far jumps" + ("" if not probs else " — " + "; ".join(probs))

def run_library(seed, kind):   # kind: lib | asanlib
    name = f"{kind}{seed}"; script = f"{OUT}/{name}.txt"; st = stick_copy(name)
    subprocess.run(f"python3 -I soak.py --minutes {a.minutes} --seed {seed} --mode library --shot-every 0 > {script}", shell=True, check=True)
    head = open(script).readline().strip()
    binary = asan if kind == "asanlib" else f"{OUT}/mdj_player"
    env = {"MDJ_SIM_TRACE": "1"}
    if kind == "asanlib": env.update({"ASAN_OPTIONS": "detect_leaks=1", "UBSAN_OPTIONS": "print_stacktrace=1"})
    rc, log, dt = sh(f"{binary} --sim {OUT}/{name}.raw {script} --stick {st} --shots {OUT}", env=env)
    open(f"{OUT}/{name}.log", "w").write(log)
    try: os.remove(f"{OUT}/{name}.raw")
    except OSError: pass
    seeks = int(field(head, r"(\d+) SEEKs", "0")); usbs = int(field(head, r"(\d+) USB pulls", "0"))
    under = int(field(log, r"(\d+) window underruns", "-1")) - int(field(log, r"window underruns \((\d+) while the USB was out\)", "0"))
    held = int(field(log, r"(\d+) held by the silent stop", "-1")) - int(field(log, r"held by the silent stop \((\d+) while the USB was out\)", "0"))   # (test player 6f2: the silent
    under = under + held if under >= 0 and held >= 0 else -1                                                                                                  # stop's hold is silence too)
    loads = len(re.findall(r"sim: LOAD \d+ -> .*: ok", log)); loadfail = len(re.findall(r"sim: LOAD .*FAILED|no such track", log))
    reopened = len(re.findall(r"usb: track reopened", log)); myset = len(re.findall(r"my settings: loaded", log))
    errs = int(field(log, r"(\d+) error\(s\)", "0")); frames = int(field(log, r"sim: (\d+) frames", "0"))
    bad = re.search(r"ERROR: (Address|Leak)Sanitizer|runtime error:", log)
    # a random hour can END between a pull and its scheduled reinsert (soak.py emits USB 0 then USB 1 up to 45 s
    # later): the last reinsert is trimmed, so the session ends with the stick OUT. The deck then correctly does
    # not reopen an absent stick, and settings cannot be written to one. Detect that and relax those two checks.
    ended_removed = bool(re.search(r"USB 0 -> removed", log.rsplit("stick back", 1)[-1]))
    probs = []
    if rc != 0 or frames == 0: probs.append(f"rc {rc}")
    if not (0 <= under <= seeks + 2 * usbs + loads): probs.append(f"underruns and silent stops {under} > jumps {seeks + 2*usbs + loads}")
    if loads == 0 or loadfail: probs.append(f"loads ok {loads}, failed {loadfail}")
    need_reopen = usbs - (1 if ended_removed else 0)
    if usbs and reopened < need_reopen: probs.append(f"USB pulls {usbs}, reopened {reopened} (need {need_reopen})")
    if myset == 0: probs.append("My Settings never loaded")
    if not os.path.exists(f"{st}/MDJ/mdj_settings.txt") and not ended_removed: probs.append("settings not persisted")
    if errs: probs.append(f"{errs} cue write errors")
    if bad: probs.append(bad.group(0))
    shutil.rmtree(st, ignore_errors=True)
    return name, not probs, f"{frames/44100/60:.0f} min in {dt:.0f} s, {loads} loads, {usbs} USB pulls, {under} underruns" + ("" if not probs else " — " + "; ".join(probs))

jobs = [(run_track, s, "mp3") for s in rng(a.seeds)] + [(run_library, s, "lib") for s in rng(a.seeds)]
if have_flac: jobs += [(run_track, s, "flac") for s in rng(a.flac_seeds)]
if asan: jobs += [(run_track, s, "asan") for s in rng(a.asan_seeds)] + [(run_library, s, "asanlib") for s in rng(a.asan_seeds)]
t0 = time.time()
with ThreadPoolExecutor(max_workers=a.jobs) as ex:
    for name, good, msg in ex.map(lambda j: j[0](j[1], j[2]), jobs):
        print(("  ok   " if good else "  FAIL ") + f"{name}: {msg}", flush=True); results.append((name, good, msg))
fails = sum(1 for _, g, _ in results if not g)
hours = len(results) * a.minutes / 60
print(f"\n{'PASSED' if not fails else 'FAILED'}: {len(results)} sessions ({hours:.0f} simulated hours of DJing) in {time.time()-t0:.0f} s, {fails} failure(s)  (logs in {OUT})")
sys.exit(fails)
