#!/usr/bin/env python3
"""devstart_test.py HOST_MDJ_PLAYER — the device path's start, in order, on stand-ins (Addendum 58 review F9, F29, F30, G1,
G4). A takeover may kill the stock app with its outputs live, and the stick is untrusted input. So the player opens
/dev/keyb, installs its crash handler and mutes before it reads the stick (F9), and it disarms the console's 600 s blank
before that too (F29). The pan to fb0 (INIT-5) leaves modexample's flip state stale for a stock app started after it (G1),
so it waits for the start hand-over check: a run that hands the unit back at its start, or crashes while it reads the
stick, leaves the panel as the stock app left it. tests/devstart_shim.c (LD_PRELOAD) gives the real device path regular
files for /dev/keyb and fb0, the test's pty for tty0, and logs, in order, each open, ioctl and write that reaches them:
  [1] a crash while the stick is parsed (the shim crashes the fopen of export.pdb): the mute was sent before it, the crash
      handler sends it again, and the player dies of SIGSEGV; exactly ESC[?25l ESC[9] reached the pty before it, and no
      pan did; /dev/keyb was opened once
  [2] MDJ_STOCK on the stick at start (a stick node that exists only in the shim; its mount is pretended): exit 42, the
      hand-over note written, the mute and the console's escapes sent before the stick was looked at, no pan, and nothing
      drawn on the screen (it stays the stock app's)
  [3] memory devices on the command line (G4): --keyb /dev/null, --vfd /dev/zero, --tty0 /dev/null, --pcm /dev/null, --jog
      /dev/full and MDJ_HANDOVER=/dev/null are each refused by number, and no write or ioctl reaches any of them: exit 43
  [4] a start that gets past the stick (it mounts, with no library and no MDJ_STOCK): the console's escapes before the
      mount, then exactly one pan to page 0 after it; exit 43 (no PCM here)
  [5] the sim's audio output (G4): --sim /dev/zero is refused by number before anything opens it (exit 2); --sim /dev/null,
      the gate's sink, which keeps nothing, still runs
  [6] the sim's screenshots (G4): with --shots /dev, SHOT zero is refused by number before anything opens /dev/zero and the
      session runs on; a SHOT into a folder still writes its PPM
  [7] the screen's way round (FINDINGS Addendum 60): MDJ_DIAG on a stick without PIONEER/ draws its refusal screen, held 5 s,
      before the exit 43 — on unit type 0x01 fb0 holds it as drawn, on 0x0d (the MDJ-900, whose panel scans fb0 turned) the same
      frame turned 180 degrees: its pixels in reverse order; the player draws off screen (one page) and says so
  [8] the two buffers (FINDINGS Addendum 74, SAFETY D8), with the shim standing in for the panel driver's node (MDJ_FAKE_FBUF: the
      player's fixed path /dev/fbuf gets a file; char 252:0, fb0 char 29:0): an MDJ_STOCK start and a crash while the stick is
      parsed never open the node; a start past the stick opens it once (O_RDWR|O_CLOEXEC), after the stick's hand-over check, flips
      once, waits at least 100 ms, maps it once (0x3FC00 B, read-write, shared, offset 0), never pans fb0; the refusal screen MDJ_DIAG
      draws goes into the driver's buffer, drawn turned on 0x0d — the very bytes [7]'s copy put in fb0 — and is flipped; at the exit
      43 (app_shutdown, the one exit path: the clean stop and the hand-overs too) that frame is copied into fb0 and flipped once more,
      so fb0 is on show, then the node is unmapped and closed; a node with another number (char 252:1) is refused unflipped and
      unmapped, the copy and its one pan as before, and the log says why; without /dev/keyb the node is never opened. Since test
      player 5 (FINDINGS Addendum 76 §15; Sander's decision of 2026-11-21, DECISIONS Q130) the start also measures the panel's refresh:
      the shim answers FBIO_WAITFORVSYNC on fb0 as the stock kernel does (a VSYNC edge every 19,116 us, the first wait at once): the
      only fb ioctls are then exactly 12 such waits, each with a pointer to 0, all after the mapping and before the first frame's flip,
      none at an MDJ_STOCK start, a crash in the stick's parse, a node refused or the copy ([4]); the log's line says what was measured
      and, since test player 5.1 (FINDINGS Addendum 77), judges it by Sander's rule of 2026-11-22 (DECISIONS Q136: taken when the ten
      refreshes after the second wait are at most 2 ms apart and all within 15-25 ms, the boot stream's 19.12 ms only a sanity check):
      taken, every 19.1x ms, at most 2 ms apart and within 15-25 ms, the boot stream's figure beside it, drawn again 21.1 ms after each
      flip; on a host too busy to keep the waits within 2 ms of each other, not taken, which the line then says. The real player again
      with the shim's edges every 18,680 us (the first unit's measured refresh, which the rule refused until test player 5.1: taken, drawn
      again 20.6-20.7 ms after each flip, the measurement 2.x % faster than the boot stream's figure) and every 31,860 us (a refresh the
      boot stream's divider 5 gave, which the rule took until test player 5.1: not taken, not within 15-25 ms), each with 12 waits; with
      every wait timing out, exactly one wait, the line says so, and the frames go on as before
The host's own disks are never looked at (MDJ_SYSBLOCK); no mount or umount is done (the shim refuses them).
exit code = failures"""
import os, resource, subprocess, sys, tempfile, tty

here = os.path.dirname(os.path.abspath(__file__)); player = os.path.abspath(sys.argv[1])
T = tempfile.mkdtemp(prefix="devstart.")
fails = 0
def check(c, msg):
    global fails
    print(("  ok   " if c else "  FAIL ") + msg)
    if not c: fails += 1

so = f"{T}/devstart_shim.so"
if subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-o", so, f"{here}/devstart_shim.c", "-ldl"]).returncode:
    print("cannot build the shim"); sys.exit(1)
keyb, vfd, fb = f"{T}/keyb", f"{T}/vfd", f"{T}/fb0"
for p in (keyb, vfd): open(p, "wb").close()
with open(fb, "wb") as f: f.truncate(0x3fc00)

def run(name, args, stick, env_extra=None):
    """the player's device path with the shim; returns (exit code, log lines, the bytes the pty got, the player's output)"""
    m, s = os.openpty(); tty.setraw(s); slave = os.ttyname(s)
    log, out = f"{T}/{name}.log", f"{T}/{name}.out"
    env = dict(os.environ, LD_PRELOAD=so, MDJ_SHIM_LOG=log, MDJ_FAKE_KEYB=keyb, MDJ_FAKE_FB=fb, MDJ_SHIM_TTY0=slave,
               MDJ_SYSBLOCK=f"{T}/sys_{name}", MDJ_NODEDIR=f"{T}/nodes_{name}", MDJ_HEARTBEAT=f"{T}/{name}.hb", MDJ_HANDOVER=f"{T}/{name}.ho")
    os.makedirs(env["MDJ_SYSBLOCK"], exist_ok=True)
    env.update(env_extra or {})
    cmd = [player, "--stick", stick] + [a.replace("TTY0", slave) for a in args]
    with open(out, "wb") as fo:   # [1] crashes the player: no core file, and its working directory is T, not the tree
        try: rc = subprocess.run(cmd, stdout=fo, stderr=subprocess.STDOUT, env=env, timeout=30, cwd=T,
                                 preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE, (0, 0))).returncode
        except subprocess.TimeoutExpired: rc = "timeout"
    os.set_blocking(m, False)
    try: got = os.read(m, 4096)
    except OSError: got = b""
    os.close(m); os.close(s)
    lines = open(log).read().splitlines() if os.path.exists(log) else []
    return rc, lines, got, open(out, errors="replace").read()

def first(lines, pred, after=-1):
    for i, l in enumerate(lines):
        if i > after and pred(l): return i
    return None
MUTE = "ioctl keyb 0x4004e600 1"
DEV = ["--keyb", keyb, "--vfd", vfd, "--fb", fb, "--tty0", "TTY0", "--pcm", f"{T}/nopcm"]

print("[1] a crash while the stick is parsed, after a takeover: muted first")
st1 = f"{T}/stick1"; os.makedirs(f"{st1}/PIONEER/rekordbox"); open(f"{st1}/PIONEER/rekordbox/export.pdb", "wb").write(b"\0" * 4096)
rc, L, got, out = run("crash", DEV, st1, {"MDJ_SHIM_CRASH": "/PIONEER/rekordbox/export.pdb"})
crash = first(L, lambda l: l.startswith("crash at fopen") and l.endswith("/PIONEER/rekordbox/export.pdb"))
kopen = first(L, lambda l: l.startswith("open keyb "))
mute1 = first(L, lambda l: l == MUTE)
fbio = first(L, lambda l: l.startswith("ioctl fb "))                       # a pan, or any fb ioctl but the two GETs
ttyw = first(L, lambda l: l.startswith("write tty0 ") and l.endswith(" 10"))
mute2 = first(L, lambda l: l == MUTE, crash if crash is not None else len(L))
check(crash is not None and rc == -11, f"the fopen of export.pdb crashed the player, which died of SIGSEGV (exit {rc})")
check(kopen is not None and mute1 is not None and crash is not None and kopen < mute1 < crash,
      "the outputs were muted (E600 1 on /dev/keyb) before anything read the stick")
check(mute2 is not None, "the crash handler, installed before the stick was read, muted again before the process died")
check(ttyw is not None and crash is not None and ttyw < crash, "the console's two escapes (INIT-6) before the stick was read (F29)")
check(fbio is None, "no pan (no fb ioctl but the two GETs) before the crash: the panel and modexample's flip state stay as the stock app left them (G1)")
check(got == b"\x1b[?25l\x1b[9]", f"tty0 (the pty) got exactly ESC[?25l ESC[9] ({got!r})")
check(sum(1 for l in L if l.startswith("open keyb ")) == 1, "/dev/keyb opened once (single-open: the crash releases it)")

print("[2] MDJ_STOCK on the stick at start: muted, then exit 42")
st2 = f"{T}/stick2"; os.makedirs(st2); open(f"{st2}/MDJ_STOCK", "wb").close()
sysb = f"{T}/sys_stock"; os.makedirs(f"{sysb}/sdzz/sdzz1"); open(f"{sysb}/sdzz/sdzz1/dev", "w").write("8:17\n")
fb_before = open(fb, "rb").read()
rc, L, got, out = run("stock", DEV, st2, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1"})
mnt = first(L, lambda l: l.startswith("mount /dev/sdzz1 on ") and l.endswith(": pretended"))
mute1 = first(L, lambda l: l == MUTE)
ttyw = first(L, lambda l: l.startswith("write tty0 ") and l.endswith(" 10"))
check(rc == 42 and "exit 42: MDJ_STOCK on the stick" in out, f"exit 42, MDJ_STOCK on the stick (exit {rc})")
check(os.path.exists(f"{T}/stock.ho") and open(f"{T}/stock.ho").read() == "MDJ_STOCK on the stick\n", "the hand-over note written for the checker")
check(mute1 is not None and mnt is not None and mute1 < mnt, "the outputs were muted before the stick was mounted and looked at")
check(mnt is not None and first(L, lambda l: l == MUTE, mnt) is not None, "app_shutdown's own mute: E600 1 again after the mount, before the exit 42 (second review S11: deleting it passed the gate)")
check(ttyw is not None and mnt is not None and ttyw < mnt, "the console's two escapes before the stick was mounted (F29)")
check(not any(l.startswith("ioctl fb ") for l in L), "no pan (no fb ioctl but the two GETs): NEXT_BUF and modexample's flip state are left to the stock app (G1)")
check(open(fb, "rb").read() == fb_before, "nothing drawn: the screen is left to the stock app")
check(not any(l.startswith("mount ") and l.endswith(": refused") for l in L), "no other mount was tried")

print("[3] G4: memory devices on the command line are refused by number")
st3 = f"{T}/stick3"; os.makedirs(st3)
w = "/dev/null:/dev/zero:/dev/full"
rc, L, got, out = run("g4", ["--keyb", "/dev/null", "--vfd", "/dev/zero", "--fb", fb, "--tty0", "/dev/null", "--pcm", "/dev/null", "--jog", "/dev/full", "0x01"],
                      st3, {"MDJ_SHIM_WATCH": w, "MDJ_HANDOVER": "/dev/null"})
opened = [l for l in L if l.startswith("open watched ")]
reached = [l for l in L if l.startswith(("write watched ", "ioctl watched "))]
check(rc == 43 and "exit 43: cannot drive this hardware: no control/input device (/dev/null: Permission denied) no audio device" in out,
      f"exit 43: no control device and no audio device, each refused (exit {rc})")
for what, line in (("--keyb, --tty0 and --pcm /dev/null", "/dev/null: char device 1:3, a memory device: refused, nothing written to it"),
                   ("--vfd /dev/zero", "/dev/zero: char device 1:5, a memory device: refused, nothing written to it"),
                   ("--jog /dev/full", "/dev/full: char device 1:7, a memory device: refused, nothing written to it"),
                   ("MDJ_HANDOVER=/dev/null", "MDJ_HANDOVER=/dev/null: an MTD or memory device: no hand-over note")):
    n = out.count(line); want = 3 if what.startswith("--keyb") else 1
    check(n == want, f"{what}: refused and logged ({n} of {want})")
check("console: tty0 not written" in out, "the console line says tty0 was not written")
check(len(opened) >= 5 and not reached, f"{len(opened)} opens of those devices, and no write or ioctl reached one ({len(reached)})")

print("[4] a start that gets past the stick: the escapes before it, then one pan to fb0 after the start hand-over check")
st4 = f"{T}/stick4"; os.makedirs(st4)
sysb = f"{T}/sys_past"; os.makedirs(f"{sysb}/sdzz/sdzz1"); open(f"{sysb}/sdzz/sdzz1/dev", "w").write("8:17\n")
rc, L, got, out = run("past", DEV, st4, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1"})
mnt = first(L, lambda l: l.startswith("mount /dev/sdzz1 on ") and l.endswith(": pretended"))
ttyw = first(L, lambda l: l.startswith("write tty0 ") and l.endswith(" 10"))
fbio = [i for i, l in enumerate(L) if l.startswith("ioctl fb ")]
check(rc == 43 and "exit 43: cannot drive this hardware: no audio device" in out, f"exit 43: the stick looked at, no PCM here (exit {rc})")
check(ttyw is not None and mnt is not None and ttyw < mnt, "the console's two escapes before the stick was mounted (F29)")
check(len(fbio) == 1 and mnt is not None and fbio[0] > mnt and L[fbio[0]] == "ioctl fb pan xoffset=0 yoffset=0",
      f"exactly one pan, to page 0, after the stick was mounted and checked for MDJ_STOCK, and no other fb ioctl but the two GETs (INIT-5, G1; {len(fbio)} fb ioctl(s))")
check(got == b"\x1b[?25l\x1b[9]", f"tty0 (the pty) got exactly ESC[?25l ESC[9] ({got!r})")
check(fbio and first(L, lambda l: l == MUTE, fbio[0]) is not None, "app_shutdown's own mute: E600 1 after the pan, before the exit 43 (second review S11)")

print("[5] G4: the sim's audio output is refused by number too; /dev/null, the gate's sink, still runs")
st5 = f"{T}/stick5"; os.makedirs(st5); scr = f"{T}/end.txt"; open(scr, "w").write("0 END\n")
rc, L, got, out = run("simzero", ["--sim", "/dev/zero", scr], st5, {"MDJ_SHIM_WATCH": "/dev/zero"})
check(rc == 2 and "--sim /dev/zero: char device 1:5, an MTD or memory device: refused, nothing written to it" in out,
      f"--sim /dev/zero: refused and logged (exit {rc})")
check(not any(l.startswith(("open watched ", "fopen watched ")) for l in L), "--sim /dev/zero: never opened")
rc, L, got, out = run("simnull", ["--sim", "/dev/null", scr], st5, {"MDJ_SHIM_WATCH": "/dev/null"})
check(rc == 0 and any(l == "fopen watched /dev/null wb" for l in L), f"--sim /dev/null: the sim ran and wrote its audio there (exit {rc})")

print("[6] G4: a sim screenshot goes to a file, never to a device: SHOT zero under --shots /dev is refused unopened")
scr6 = f"{T}/shot.txt"; open(scr6, "w").write("0 SHOT zero\n0 END\n")
rc, L, got, out = run("shotzero", ["--sim", "/dev/null", scr6, "--shots", "/dev"], st5, {"MDJ_SHIM_WATCH": "/dev/zero"})
check(rc == 0 and "/dev/zero: an MTD or memory device: refused, nothing written to it" in out,
      f"SHOT zero with --shots /dev: refused and logged, the session ran on (exit {rc})")
check(not any(l.startswith(("open watched ", "fopen watched ")) for l in L), "SHOT zero with --shots /dev: /dev/zero never opened")
shots = f"{T}/shots"; os.makedirs(shots); scr6b = f"{T}/shot_ok.txt"; open(scr6b, "w").write("0 SHOT ok.ppm\n0 END\n")
rc, L, got, out = run("shotok", ["--sim", "/dev/null", scr6b, "--shots", shots], st5)
ppm = f"{shots}/ok.ppm"
check(rc == 0 and os.path.exists(ppm) and open(ppm, "rb").read(15) == b"P6\n480 272\n255\n" and os.path.getsize(ppm) == 15 + 480 * 272 * 3,
      f"SHOT ok.ppm into a folder: the 480x272 PPM is written (exit {rc})")

print("[7] the screen's way round: the frame copied to fb0 as drawn on unit type 0x01, turned 180 degrees on 0x0d (the MDJ-900)")
st7 = f"{T}/stick7"; os.makedirs(st7); open(f"{st7}/MDJ_DIAG", "wb").close()
sysb = f"{T}/sys_rot"; os.makedirs(f"{sysb}/sdzz/sdzz1"); open(f"{sysb}/sdzz/sdzz1/dev", "w").write("8:17\n")
frames = {}
for unit in ("0x01", "0x0d"):
    with open(fb, "wb") as f: f.truncate(0x3fc00)
    rc, L, got, out = run("rot" + unit, DEV, st7, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": sysb, "MDJ_SHIM_UNIT": unit})
    frames[unit] = open(fb, "rb").read()
    way = "turned 180 degrees" if unit == "0x0d" else "as drawn"
    check(rc == 43 and "diag: no PIONEER/ on the stick" in out and f"fb: frames go to the panel {way} (the unit type's default)" in out
          and "pages=1 mem=261120 (mxs): drawn off screen, copied to the panel" in out,
          f"unit type {unit}: the refusal screen drawn off screen and copied to fb0 {way}, as the log says (exit {rc})")
a, b = frames["0x01"], frames["0x0d"]
px = lambda f: [f[i:i + 2] for i in range(0, len(f), 2)]
lit = sum(1 for p in px(a) if p != b"\0\0")
check(lit > 1000 and px(b) == px(a)[::-1] and a != b, f"fb0 on 0x0d is fb0 on 0x01 turned 180 degrees: its {len(a) // 2} pixels in reverse order ({lit} lit)")
top = sum(1 for p in px(a)[:len(a) // 4] if p != b"\0\0")
check(top * 2 > lit, f"... and on 0x01 the screen's text is where it is drawn, at the top ({top} of {lit} lit pixels in the top half)")

print("[8] the two buffers: the panel driver's node (a stand-in) opened after the start hand-over check, normalized, mapped once; fb0 on show at the exit")
fbuf = f"{T}/fbuf"
def fresh():
    with open(fb, "wb") as f: f.truncate(0x3fc00)
    with open(fbuf, "wb") as f: f.truncate(0x40000)
st8 = f"{T}/stick8"; os.makedirs(st8); open(f"{st8}/MDJ_STOCK", "wb").close()
fresh(); rc, L, got, out = run("fbuf_stock", DEV, st8, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": f"{T}/sys_stock", "MDJ_FAKE_FBUF": fbuf})
check(rc == 42 and not any(l.startswith(("open fbuf", "ioctl fbuf", "mmap fbuf", "ioctl fb ")) for l in L),
      f"MDJ_STOCK at start: exit 42, the node never opened, no flip, no mapping, no pan (the panel and the driver's record left to the stock app; exit {rc})")
fresh(); rc, L, got, out = run("fbuf_crash", DEV, st1, {"MDJ_SHIM_CRASH": "/PIONEER/rekordbox/export.pdb", "MDJ_FAKE_FBUF": fbuf})
check(rc == -11 and not any(l.startswith(("open fbuf", "ioctl fbuf", "mmap fbuf")) for l in L), f"a crash while the stick is parsed: the node never opened (exit {rc})")
fresh(); rc, L, got, out = run("fbuf_nokeyb", ["--keyb", "/dev/null"] + DEV[2:], st4, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": f"{T}/sys_past", "MDJ_FAKE_FBUF": fbuf})
check(rc == 43 and not any(l.startswith(("open fbuf", "ioctl fbuf", "mmap fbuf")) for l in L) and "the panel driver's buffer is not used: /dev/keyb is not this player's" in out,
      f"/dev/keyb not this player's (here refused as a memory device; on the unit: the stock app still holding it): the node never opened, the log says why (exit {rc})")
for unit in ("0x01", "0x0d"):
    fresh()
    rc, L, got, out = run("fbuf" + unit, DEV, st7, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": f"{T}/sys_rot", "MDJ_SHIM_UNIT": unit, "MDJ_FAKE_FBUF": fbuf})
    mnt = first(L, lambda l: l.startswith("mount /dev/sdzz1 on ") and l.endswith(": pretended"))
    opn = [i for i, l in enumerate(L) if l.startswith("open fbuf ")]
    flips = [i for i, l in enumerate(L) if l.startswith("ioctl fbuf ")]
    maps = [i for i, l in enumerate(L) if l.startswith("mmap fbuf ")]
    unm = [i for i, l in enumerate(L) if l.startswith("munmap fbuf ")]
    cls = [i for i, l in enumerate(L) if l.startswith("close fbuf ")]
    t = lambda i: int(L[i].rsplit("t=", 1)[1])
    check(rc == 43 and "fb: two buffers: fb0 and the panel driver's own (char 252:0)" in out and "the panel driver's buffer is not used" not in out,
          f"unit type {unit}: the player says it uses the two buffers (exit {rc}: no PCM here)")
    check(len(opn) == 1 and mnt is not None and opn[0] > mnt and L[opn[0]] == "open fbuf /dev/fbuf flags=0x%x -> fd %s" % (os.O_RDWR | os.O_CLOEXEC, L[opn[0]].rsplit(" ", 1)[1]),
          "the node opened once, by its fixed path, O_RDWR|O_CLOEXEC, after the stick was mounted and checked for MDJ_STOCK")
    check(len(flips) == 3 and all(L[i].startswith("ioctl fbuf 0x4004e800 ") for i in flips) and len(maps) == 1 and flips[0] < maps[0] < flips[1] < flips[2]
          and t(maps[0]) - t(flips[0]) >= 100000 and L[maps[0]].startswith("mmap fbuf len=0x3fc00 prot=3 flags=0x1 off=0 "),
          f"one flip, at least 100 ms ({(t(maps[0]) - t(flips[0])) // 1000 if flips and maps else '-'} ms), the one mapping (0x3FC00, read-write, shared, offset 0); then the refusal screen's flip and the exit's: 0x4004E800 only, nothing else asked of the node")
    vs = [i for i, l in enumerate(L) if l.startswith("ioctl fb vsync ")]
    check(not any(l.startswith("ioctl fb ") and not l.startswith("ioctl fb vsync ") for l in L),
          "no pan of fb0, and no fb ioctl but the two GETs and the refresh's waits (the two buffers: fb0 is never panned)")
    check(len(vs) == 12 and all(L[i].startswith("ioctl fb vsync arg=0 t=") for i in vs) and maps and len(flips) > 1 and maps[0] < vs[0] and vs[-1] < flips[1],
          f"the panel's refresh measured once (DECISIONS Q130): exactly 12 FBIO_WAITFORVSYNC on fb0 ({len(vs)}), each with a pointer to 0, all after the mapping and before the first frame's flip")
    took = [l for l in out.splitlines() if l.startswith("fb: the panel refreshes every ")]
    left = [l for l in out.splitlines() if l.startswith("fb: the refresh not taken (10 refreshes measured ")]
    check((len(took) == 1 and "every 19.1" in took[0] and ", at most 2 ms apart and all within 15-25 ms; the first wait " in took[0]
           and "; a sanity check, not a condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured " in took[0]
           and "drawn again 21.1 ms after the flip that hid it, a frame at most every 33.3 ms" in took[0] and not left)
          or (len(left) == 1 and ": more than 2 ms apart; the first wait " in left[0] and not took),
          f"the log's line, judged by Sander's rule (DECISIONS Q136; taken, or on a busy host more than 2 ms apart): {(took or left or ['(none)'])[0][:200]}")
    check(len(unm) == 1 and len(cls) == 1 and flips[2] < unm[0] < cls[0] and L[unm[0]].startswith("munmap fbuf len=0x3fc00 "),
          "at the exit 43, after the last flip: fb1 unmapped (0x3FC00) and the node closed")
    b1, b0 = open(fbuf, "rb").read()[:0x3fc00], open(fb, "rb").read()
    check(b1 == frames[unit] and b0 == frames[unit] and sum(1 for i in range(0, len(b1), 2) if b1[i:i + 2] != b"\0\0") > 1000,
          f"unit type {unit}: the refusal screen drawn into the driver's buffer {'turned 180 degrees as it was drawn' if unit == '0x0d' else 'as drawn'}, the very bytes [7]'s copy put in fb0; at the exit copied into fb0 (on show after the last flip)")
fresh(); rc, L, got, out = run("fbuf_vstimeout", DEV, st7, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": f"{T}/sys_rot", "MDJ_SHIM_UNIT": "0x0d", "MDJ_FAKE_FBUF": fbuf, "MDJ_SHIM_VSYNC": "timeout"})
vs = [l for l in L if l.startswith("ioctl fb vsync ")]
flips = [l for l in L if l.startswith("ioctl fbuf ")]
check(rc == 43 and len(vs) == 1 and vs[0].startswith("ioctl fb vsync arg=0 ") and vs[0].endswith(" timed out") and len(flips) == 3
      and "fb: the refresh not measured (FBIO_WAITFORVSYNC, wait 1 of 12: timed out, no VSYNC interrupt within 0.1 s): a buffer is drawn again 40.0 ms after the flip that hid it, a frame at most every 40 ms, as before" in out
      and open(fbuf, "rb").read()[:0x3fc00] == frames["0x0d"],
      f"every wait timing out (the interrupt never comes): exactly one wait ({len(vs)}), the log says so, and the frames go on as before with 40 ms (3 flips, the refusal screen drawn turned; exit {rc})")
# since test player 5.1 (FINDINGS Addendum 77; DECISIONS Q136): the real player on the first unit's measured refresh, 18.68 ms, which the
# rule refused until then (2.3 % off the boot stream's 19.116 ms), and on 31.86 ms, which it took (the boot stream's frame over 5)
for per in (18680, 31860):
    fresh(); rc, L, got, out = run(f"fbuf_vs{per}", DEV, st7, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": f"{T}/sys_rot", "MDJ_SHIM_UNIT": "0x0d", "MDJ_FAKE_FBUF": fbuf, "MDJ_SHIM_VSYNC_US": str(per)})
    vs = [l for l in L if l.startswith("ioctl fb vsync ")]
    line = [l for l in out.splitlines() if l.startswith(("fb: the panel refreshes every ", "fb: the refresh not "))]
    busy = (len(line) == 1 and line[0].startswith("fb: the refresh not taken (10 refreshes measured ") and ": more than 2 ms apart; the first wait " in line[0]
            and "a buffer is drawn again 40.0 ms after the flip that hid it, a frame at most every 40 ms, as before" in line[0])
    if per == 18680:
        good = (len(line) == 1 and line[0].startswith(("fb: the panel refreshes every 18.6", "fb: the panel refreshes every 18.7")) and ", at most 2 ms apart and all within 15-25 ms; " in line[0]
                and "the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured 2." in line[0] and " % faster): a buffer is drawn again 20." in line[0]
                and any(f"drawn again {x} ms after the flip that hid it, a frame at most every 33.3 ms" in line[0] for x in ("20.6", "20.7")))
        what = "the first unit's measured 18.68 ms: taken, drawn again its refresh + 2 ms after each flip, the boot stream's 19.12 ms beside it (2.x % faster)"
    else:
        good = (len(line) == 1 and line[0].startswith("fb: the refresh not taken (10 refreshes measured 31.") and ": not all within 15-25 ms; the first wait " in line[0]
                and "a buffer is drawn again 40.0 ms after the flip that hid it, a frame at most every 40 ms, as before" in line[0])
        what = "a 31.86 ms panel (taken until test player 5.1): not taken, not within 15-25 ms, 40 ms as before"
    check(rc == 43 and len(vs) == 12 and all(l.startswith("ioctl fb vsync arg=0 t=") for l in vs) and (good or busy),
          f"the shim's edges every {per} us, {what} (or, on a busy host, more than 2 ms apart): 12 waits ({len(vs)}), exit {rc}; {(line or ['(no line)'])[0][:200]}")
fresh(); rc, L, got, out = run("fbuf_252_1", DEV, st4, {"MDJ_SHIM_STICKDEV": "/dev/sdzz1", "MDJ_SYSBLOCK": f"{T}/sys_past", "MDJ_FAKE_FBUF": fbuf, "MDJ_SHIM_FBUF_RDEV": "252:1"})
fbio = [l for l in L if l.startswith("ioctl fb ")]
check(rc == 43 and "fb: one buffer, copied to fb0 (the fallback): the panel driver's buffer is not used: its node is not char 252:0" in out
      and sum(1 for l in L if l.startswith("open fbuf ")) == 1 and not any(l.startswith(("ioctl fbuf", "mmap fbuf")) for l in L)
      and sum(1 for l in L if l.startswith("close fbuf ")) == 1 and fbio == ["ioctl fb pan xoffset=0 yoffset=0"],
      f"a node that is char 252:1: refused before any flip or mapping and closed, the log says why; the copy and its one pan as before (exit {rc})")

if fails: print(f"  its files stay in {T}")
else: subprocess.run(["rm", "-rf", T])
print(f"{'DEVICE START TEST PASSED' if not fails else 'DEVICE START TEST FAILED'}: {fails} failure(s)")
sys.exit(fails)
