#!/usr/bin/env python3
"""soak_run.py — the long diagnostic run (FINDINGS Addendum 33): builds the host player, generates the
sessions with soak.py and judges them.
  1. track soak, 60 min, one real track, MDJ_SIM_REF self-check (every block at 1.0 outside loops/jog
     must equal the sequential decode), cue write-back on copies, screenshots every 5 min
  2. library soak, 60 min, stick layout: LOADs among the three tracks, browser traffic, My Settings
  3. determinism: the same 10-min session twice -> identical audio
  4. ASan/UBSan + LeakSanitizer, 10 min
  5. ARMv5 under qemu-arm, 10 min, self-check against the ARM decode
  6. peak RSS of the 10-min vs the 60-min run (growth = leak)
  7. the ANLZ copies the cue write-back touched still parse (anlz_read)
usage: soak_run.py --real DIR [--pdb export.pdb] [--minutes 60] [--out DIR]
DIR is verify.sh's MDJ_REAL (player/tests/real_dir.py's layout, a stick/ included); its track A (the export's row 134) is found by
tests/real_tracks.py through --pdb, by default the stick's own export: no track is named here (DECISIONS Q85). Exit code = failures."""
import argparse, os, re, resource, shutil, subprocess, sys, tempfile, time
sys.dont_write_bytecode = True                  # (python3 -I ignores PYTHONDONTWRITEBYTECODE: no cache in the tree)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import real_tracks

ap = argparse.ArgumentParser()
ap.add_argument("--real", required=True); ap.add_argument("--pdb", default=None)
ap.add_argument("--minutes", type=float, default=60); ap.add_argument("--out", default=None)
ap.add_argument("--skip-arm", action="store_true"); ap.add_argument("--skip-asan", action="store_true")
ap.add_argument("--short", type=float, default=10, help="minutes for the determinism / ASan / ARM legs")
a = ap.parse_args()
HERE = os.path.dirname(os.path.abspath(__file__)); os.chdir(HERE)
OUT = a.out or tempfile.mkdtemp(prefix="soak_"); os.makedirs(OUT, exist_ok=True)
MAD = [f"../src/{f}" for f in "mp3/bit.c mp3/fixed.c mp3/frame.c mp3/huffman.c mp3/layer12.c mp3/layer3.c mp3/stream.c mp3/synth.c mp3/timer.c mp3/version.c".split()]
fails = 0
def ok(cond, msg):
    global fails
    print(("  ok   " if cond else "  FAIL ") + msg); fails += 0 if cond else 1
def sh(cmd, env=None, timeout=3600):
    """run a command; returns (rc, output, seconds, peak RSS in KB of THAT child via wait4)"""
    e = dict(os.environ); e.update(env or {})
    t0 = time.time(); p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=e)
    out = p.stdout.read(); _, status, ru = os.wait4(p.pid, 0); p.returncode = os.waitstatus_to_exitcode(status)
    # the sim reports its own VmHWM in the summary line ("peak N kB"); wait4's ru_maxrss is only the fallback, because the kernel
    # records the forked copy of THIS process's RSS at exec time into the child's maxrss (a big parent inflates it)
    m = re.findall(r"\(peak (\d+) kB\)", out or ""); rss = int(m[-1]) if m and "qemu" not in cmd else ru.ru_maxrss   # the last one: the summary line
    return p.returncode, out, time.time() - t0, rss
def field(log, pat, default=None):
    m = re.search(pat, log); return m.group(1) if m else default

print(f"== soak: {a.minutes:g} min sessions, output in {OUT}")
# --- builds ---
rc, log, _, _ = sh(f"gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -I../src/mp3 -o {OUT}/mdj_player ../src/mdj_player.c {' '.join(MAD)} ../src/atomics.c -lpthread -lm")
ok(rc == 0, "host player builds")
dump = f"{OUT}/mp3dump.c"
open(dump, "w").write('#include "dj/mdj_mp3.h"\nint main(int c,char**v){(void)c; mdj_mp3_t m; if(mdj_mp3_open(&m,v[1],0))return 1; FILE*o=fopen(v[2],"wb"); int16_t b[4096*2]; for(;;){uint32_t n=mdj_mp3_decode(&m,b,4096); if(!n)break; fwrite(b,4,n,o);} fclose(o); return 0;}\n')
rc, log, _, _ = sh(f"gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -I../src -I../src/mp3 -o {OUT}/mp3dump {dump} {' '.join(MAD)}"); ok(rc == 0, "mp3dump builds")
rc, log, _, _ = sh(f"gcc -O2 -std=gnu11 -o {OUT}/anlz_read anlz_read.c"); ok(rc == 0, "anlz_read builds")
R = os.path.abspath(a.real); PDB = a.pdb or f"{R}/stick/PIONEER/rekordbox/export.pdb"
TA = real_tracks.tracks(R, PDB)["A"]; mp3 = TA + ".mp3"; TA_STICK = os.path.join("stick", real_tracks.rows(PDB)[real_tracks.ROWS["A"]][0].lstrip("/"))
rc, log, _, _ = sh(f"{OUT}/mp3dump {mp3} {OUT}/ta.ref.raw"); ok(rc == 0, "reference decode of track A's .mp3")

# lossless copies of the same audio (Addendum 36): a FLAC and a WAV made from the reference decode, if ffmpeg is here
flac_file = f"{OUT}/ta.flac"; wav_file = f"{OUT}/ta.wav"
if shutil.which("ffmpeg"):
    sh(f"ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i {OUT}/ta.ref.raw -c:a flac {flac_file}"); sh(f"ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i {OUT}/ta.ref.raw -c:a pcm_s16le {wav_file}")
have_flac = os.path.exists(flac_file) and os.path.getsize(flac_file) > 1000000

def track_run(name, minutes, seed, binary=f"{OUT}/mdj_player", env=None, shots=False, ref=True, track=None):
    script = f"{OUT}/{name}.txt"
    subprocess.run(f"python3 -I soak.py --minutes {minutes} --seed {seed} --mode track --shot-every {300 if shots else 0} > {script}", shell=True, check=True)
    head = open(script).readline().strip()
    shutil.copy(TA + ".DAT", f"{OUT}/{name}.DAT"); shutil.copy(TA + ".EXT", f"{OUT}/{name}.EXT")
    e = {"MDJ_SIM_TRACE": "1"}; e.update(env or {})
    if ref: e["MDJ_SIM_REF"] = f"{OUT}/ta.ref.raw"
    rc, log, dt, rss = sh(f"{binary} --sim {OUT}/{name}.raw {script} --track {track or mp3} {OUT}/{name}.DAT {OUT}/{name}.EXT --settings {OUT}/{name}.set --save-cues --shots {OUT}", env=e)
    open(f"{OUT}/{name}.log", "w").write(log)
    return head, rc, log, dt, rss

def judge(name, head, rc, log, dt, rss, ref=True, extra_jumps=0):
    seeks = int(field(head, r"(\d+) SEEKs", "0")); under = int(field(log, r"(\d+) window underruns", "-1"))
    extra_jumps += 2 * int(field(head, r"(\d+) USB pulls", "0"))           # a pull may drain the window: the deck pauses itself (two misses in that block)
    under -= int(field(log, r"window underruns \((\d+) while the USB was out\)", "0"))   # scratching/seeking into undecoded audio with no stick to decode from is not a decoder miss
    held = int(field(log, r"(\d+) held by the silent stop", "-1"))         # (test player 6f2, DECISIONS Q215: playing backwards into the window's edge is silent
    held -= int(field(log, r"held by the silent stop \((\d+) while the USB was out\)", "0"))   # too, counted with the underruns but for the USB's)
    under = under + held if under >= 0 and held >= 0 else -1
    selfok = "self-check ok" in log; failed = "SELF-CHECK FAILED" in log
    errs = int(field(log, r"(\d+) error\(s\)", "0")); frames = field(log, r"sim: (\d+) frames", "0")
    print(f"        {name}: {head}")
    print(f"        {name}: {int(frames)/44100/60:.1f} min rendered in {dt:.0f} s, {under} underruns ({seeks} far SEEKs), rc {rc}, peak RSS {rss/1024:.0f} MB")
    ok(rc == 0 and int(frames) > 0, f"{name}: the session ran to END (rc {rc})")
    if ref: ok(selfok and not failed, f"{name}: every block at 1.0 outside loops/jog equals the sequential decode")
    ok(under >= 0 and under <= seeks + extra_jumps, f"{name}: underruns and silent stops ({under}) <= far jumps ({seeks + extra_jumps}): one period of silence at most per needle jump, none anywhere else")
    ok(errs == 0, f"{name}: 0 cue write errors")
    return under, seeks

# --- 1. track soak ---
print("[1] track soak")
head, rc, log, dt, rss60 = track_run("track60", a.minutes, 1, shots=True)
judge("track60", head, rc, log, dt, rss60)
cues = int(field(log, r"(\d+) cue write\(s\)", "0")); print(f"        track60: {cues} cue write-backs to the ANLZ copies")
rc2, log2, _, _ = sh(f"{OUT}/anlz_read {OUT}/track60.cross.xml {OUT}/track60.DAT {OUT}/track60.EXT")
ok(rc2 == 0 and os.path.getsize(f"{OUT}/track60.cross.xml") > 100, "track60: the rewritten ANLZ copies still parse (anlz_read -> cross.xml)")
# --- 1b. the same session on the FLAC copy: lossless sources go through the same window/deck, bit-exact against the same reference ---
if have_flac:
    print("[1b] track soak on the FLAC copy (dr_flac, probe-table seeks)")
    h, rc, log, dt, _ = track_run("flac60", min(a.minutes, 20), 1, track=flac_file)
    judge("flac60", h, rc, log, dt, 0)
else:
    print("[1b] (no ffmpeg: FLAC leg skipped)")
# --- 2. library soak ---
print("[2] library soak (stick layout, LOADs, browser, My Settings)")
stick = f"{OUT}/stick"; shutil.rmtree(stick, ignore_errors=True); shutil.copytree(f"{R}/stick", stick, symlinks=True)
if have_flac:   # track A on the stick copy (its row's file path) becomes the FLAC under its .mp3 name: the library path, sniffed by content (Addendum 36)
    dst = os.path.join(OUT, TA_STICK)
    if os.path.islink(dst): os.remove(dst)            # the stick copy keeps symlinks to the real files: never write through one
    shutil.copy(flac_file, dst); print("        track A's file on the stick copy <- FLAC")
os.makedirs(f"{stick}/PIONEER", exist_ok=True)
for f in os.listdir("testdata/mysetting/PIONEER"): shutil.copy(f"testdata/mysetting/PIONEER/{f}", f"{stick}/PIONEER/{f}")
shutil.rmtree(f"{stick}/MDJ", ignore_errors=True)
script = f"{OUT}/lib60.txt"
subprocess.run(f"python3 -I soak.py --minutes {a.minutes} --seed 2 --mode library --shot-every 300 > {script}", shell=True, check=True)
head = open(script).readline().strip()
rc, log, dt, rssl = sh(f"{OUT}/mdj_player --sim {OUT}/lib60.raw {script} --stick {stick} --shots {OUT}", env={"MDJ_SIM_TRACE": "1"})
open(f"{OUT}/lib60.log", "w").write(log)
loads = len(re.findall(r"sim: LOAD \d+ -> .*: ok", log)); loadfail = len(re.findall(r"sim: LOAD .*FAILED|no such track", log))
myset = len(re.findall(r"my settings: loaded", log))
judge("lib60", head, rc, log, dt, rssl, ref=False, extra_jumps=loads)
ok(loads > 0 and loadfail == 0, f"lib60: {loads} track loads through the library, {loadfail} failed")
usbs = int(field(head, r"(\d+) USB pulls", "0")); reopened = len(re.findall(r"usb: track reopened", log)); paused = len(re.findall(r"USB REMOVED: PAUSED", log))
ok(usbs == 0 or reopened == usbs, f"lib60: {usbs} USB pulls, the track reopened after each ({reopened}); the deck paused itself {paused} time(s) when the window ran dry")
ok(myset >= 1, f"lib60: rekordbox My Settings loaded {myset} time(s)")
ok(os.path.exists(f"{stick}/MDJ/mdj_settings.txt"), "lib60: settings persisted on the stick copy")
# --- 3. determinism ---
print("[3] determinism")
SH = min(a.short, a.minutes)
h1, rc1, l1, _, rss10 = track_run("det_a", SH, 7); h2, rc2, l2, _, _ = track_run("det_b", SH, 7)
same = rc1 == 0 and rc2 == 0 and open(f"{OUT}/det_a.raw", "rb").read() == open(f"{OUT}/det_b.raw", "rb").read()
ok(same, f"the same {SH:g}-min session twice renders byte-identical audio")
# --- 4. ASan ---
if not a.skip_asan:
    print(f"[4] ASan/UBSan + LeakSanitizer, {SH:g} min")
    objs = []
    for f in MAD:
        o = f"{OUT}/{os.path.basename(f)[:-2]}.o"; rc, log, _, _ = sh(f"gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -I../src/mp3 -fwrapv -fsanitize=address -c {f} -o {o}"); objs.append(o)
    rc, log, _, _ = sh(f"gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -I../src/mp3 -fwrapv -fsanitize=address,undefined -fno-sanitize-recover=undefined -o {OUT}/mdj_player_asan ../src/mdj_player.c {' '.join(objs)} ../src/atomics.c -lpthread -lm")
    ok(rc == 0, "ASan build")
    if rc == 0:
        h, rc, log, dt, _ = track_run("asan10", SH, 3, binary=f"{OUT}/mdj_player_asan", env={"ASAN_OPTIONS": "detect_leaks=1", "UBSAN_OPTIONS": "print_stacktrace=1"})
        bad = re.search(r"ERROR: (Address|Leak)Sanitizer|runtime error:", log)
        ok(rc == 0 and not bad, f"asan10: no ASan/UBSan/LeakSanitizer report in {SH:g} min ({dt:.0f} s)" + ("" if not bad else ": " + bad.group(0)))
        judge("asan10", h, rc, log, dt, 0)
# --- 5. ARM ---
if not a.skip_arm and shutil.which("qemu-arm-static"):
    print(f"[5] ARMv5 under qemu-arm, {SH:g} min")
    ARM = "python3 -m ziglang cc -target arm-linux-musleabi -mcpu=arm926ej_s -Os -static -std=gnu11"
    rc, log, _, _ = sh(f"{ARM} -fwrapv -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -DHAVE_CONFIG_H -I../src/mp3 -o {OUT}/mdj_player.armv5 ../src/mdj_player.c {' '.join(MAD)} ../src/atomics_mt.c -lpthread && {ARM} -fwrapv -DHAVE_CONFIG_H -I../src -I../src/mp3 -o {OUT}/mp3dump.armv5 {dump} {' '.join(MAD)} ../src/atomics_mt.c")   # as the image's player (verify.sh, Addendum 55)
    ok(rc == 0, "ARM builds")
    if rc == 0:
        rc, log, _, _ = sh(f"qemu-arm-static {OUT}/mp3dump.armv5 {mp3} {OUT}/ta.arm.ref.raw"); ok(rc == 0, "ARM reference decode")
        h, rc, log, dt, _ = track_run("arm10", SH, 5, binary=f"qemu-arm-static {OUT}/mdj_player.armv5", env={"MDJ_SIM_REF": f"{OUT}/ta.arm.ref.raw"}, ref=False)
        judge("arm10", h, rc, log, dt, 0, ref=True)
# --- 6. memory ---
print("[6] memory")
# the self-check loads the whole reference decode (417.8 s x 44100 x 4 B = 70 MiB) into the sim: that is test scaffolding, not the
# player. The player's own footprint is the no-reference run below; the 32-bit static musl build (what the box runs) measures ~1 MB
# less than this 64-bit glibc one. Device budget (FINDINGS Addendum 34): 64 MiB - ~4.5 MiB kernel - 19.4 MiB rootfs-in-RAM ~= 40 MiB.
h, rc, log, dt, rss_plain = track_run("mem_noref", SH, 1, ref=False)
print(f"        peak RSS: {SH:g} min {rss10/1024:.0f} MB, {a.minutes:g} min {rss60/1024:.0f} MB (both include the 70 MiB reference decode the self-check loads)")
print(f"        peak RSS of the player alone (64-bit glibc host build): track session {rss_plain/1024:.0f} MB, library session {rssl/1024:.0f} MB")
if SH < a.minutes:
    ok(rss60 <= rss10 * 1.05 + 2048, f"peak RSS of the {a.minutes:g}-min run within 5 % of the {SH:g}-min run (no growth)")
else:   # two runs of the same length can't show growth (Addendum 47: --short 60 with --minutes 60 compared 60 with 60)
    print(f"  skip memory growth not measured: the short run ({SH:g} min) is as long as the full one; give --short below --minutes")
# glibc keeps freed 10 MB windows inside its heap once its mmap threshold has adapted (a one-time +8-10 MB step after a few
# LOADs on the host); musl, which the box runs, unmaps them. So the number that counts is the 32-bit static musl build's:
rc32, log32, _, _ = sh(f"python3 -m ziglang cc -target x86-linux-musl -O2 -std=gnu11 -DHAVE_CONFIG_H -I../src/mp3 -o {OUT}/mdj_player32 ../src/mdj_player.c {' '.join(MAD)} ../src/atomics.c")
if rc32 == 0:
    shutil.rmtree(f"{stick}/MDJ", ignore_errors=True)
    rc32, log32, dt32, rss32 = sh(f"{OUT}/mdj_player32 --sim {OUT}/lib60_32.raw {script} --stick {stick} --shots {OUT}", env={"MDJ_SIM_TRACE": "1"})
    print(f"        peak RSS of the player alone (32-bit static musl, the box's allocator): library session {rss32/1024:.0f} MB")
    ok(rc32 == 0 and rss32 <= 24 * 1024, f"32-bit musl player peaks under 24 MB ({rss32/1024:.0f} MB) over the {a.minutes:g}-min library session, on the 64 MB box's ~40 MB of free RAM (Addendum 34)")
else:
    ok(rc == 0 and rss_plain <= 40 * 1024 and rssl <= 40 * 1024, f"player alone peaks under 40 MB ({max(rss_plain, rssl)/1024:.0f} MB, glibc build; zig not available for the musl figure)")
# --- 7. screenshots -> contact sheet ---
shots = sorted(f for f in os.listdir(OUT) if f.startswith("soak_") and f.endswith(".ppm"))
try:
    from PIL import Image, ImageDraw
    if shots:
        W, H = 480, 272; cols = 3; rows = (len(shots) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * (W + 8) + 8, rows * (H + 24) + 8), (24, 24, 28)); d = ImageDraw.Draw(sheet)
        for i, f in enumerate(shots):
            im = Image.open(f"{OUT}/{f}").convert("RGB"); r, c = divmod(i, cols); x = 8 + c * (W + 8); y = 8 + r * (H + 24)
            sheet.paste(im, (x, y)); d.text((x + 4, y + H + 4), f, fill=(220, 220, 230))
        sheet.save(f"{OUT}/soak_sheet.png"); print(f"        {len(shots)} screenshots -> {OUT}/soak_sheet.png")
except ImportError: print("        (no Pillow: screenshots left as .ppm)")
print(f"{'PASSED' if fails == 0 else 'FAILED'}: {fails} failure(s)  (details in {OUT})"); sys.exit(fails)
