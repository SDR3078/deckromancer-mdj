#!/usr/bin/env python3
"""boot_soak.py — randomised boots of mdj_checker.sh in the boot emulator, checked against an independent model of its
policy (FINDINGS Addendum 42). Every boot draws a world: no stick / a stick that shows up early, during the wait, too
late or too slowly; FAT, NTFS, a superfloppy or an unreadable exFAT; the hatch written as people write it or a decoy;
MDJ_NET; a stick override and/or a deployed override that is a working player, a script, or answers --ping wrongly or
never; the control driver at a foreign major; no baked player; and a sequence of player behaviours (healthy, early and
slow crashes, clean exits, hangs that stop the heartbeat, old builds without one, rc 42, rc 43, and hand-overs whose
shutdown then exits 42, crashes or hangs — the hand-over note must win every time), plus a stale note from before the
boot and a stick player over the RAM limit. The real checker runs
under the box's real BusyBox (CK_BUSYBOX_ROOT) or dash; the outcome — which candidates started, in which order, and
whether the boot ends in the stock app or a running player — must equal the model's, with no shell error, the checker
never exiting by itself, and nothing of ours mounted when the stock app starts.

usage: boot_soak.py [--boots N] [--seed S] [--jobs J]      (exit code = failed boots)
"""
import argparse, os, random, re, shutil, signal, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__)); CK = os.path.normpath(os.path.join(HERE, "..", "boot", "mdj_checker.sh"))
EARLY, WIN, WAIT_NONE, WAIT_MAX = 3, 60, 2, 6                 # the emulator's settings (as checker_test.sh)
ACTS = {   # kind: (mock line, early?, abnormal?, seconds it takes)
    "forever":   ("0 3600 hb", None, None, None),
    "segv_early": ("segv 0.3 hb", True, True, 0.3),
    "segv_slow":  ("segv 4.5 hb", False, True, 4.5),
    "clean":      ("0 5 hb", False, False, 5.0),
    "hang":       ("0 60 hb2", False, True, 8.0),                 # heartbeat stops at 2 s: killed at ~6-7 s (rc 137)
    "oldbuild":   ("0 7 nohb", False, False, 7.0),                # never made a heartbeat: never killed
    "rc42":       ("42 0.3 hb", None, None, 0.3),
    "rc43":       ("43 0.3 hb", None, None, 0.3),
    "ho42":       ("ho42 0.3 hb", None, None, 0.3),               # the hand-over note, then exit 42
    "ho_segv":    ("hosegv 0.3 hb", None, None, 0.3),             # the note, then a crash in the shutdown
    "ho_hang":    ("hohang 0.5 hb", None, None, 8.0),             # the note, then stuck (heartbeat stops): watchdog kill
}
HATCH_NAMES = ["MDJ_STOCK", "mdj_stock.txt", "MDJ_STOCK.rtf", "Mdj_Stock.TXT", "MDJ_STOCK (1).txt"]
DECOYS = ["._MDJ_STOCK", "MDJ_STOC", "MY_MDJ_STOCK", "stock.txt"]

def harness(T):
    """build the bin dir + mock via boot_harness.sh; returns (B, CKSH)"""
    sh = (f'HERE="{HERE}"; CK="{CK}"; T="{T}"; pass(){{ :; }}; fail(){{ :; }}; . "$HERE/boot_harness.sh" >/dev/null; '
          f'echo "B=$B"; echo "CKSH=$CKSH"')
    out = subprocess.run(["bash", "-c", sh], capture_output=True, text=True, env=os.environ).stdout
    kv = dict(l.split("=", 1) for l in out.splitlines() if "=" in l)
    return kv["B"], kv["CKSH"]

def draw(rng):
    w = {"sticks": [], "override": None, "majors_bad": rng.random() < 0.05, "no_baked": rng.random() < 0.04, "ping": None,
         "stale_ho": rng.random() < 0.1}
    if rng.random() < 0.7:
        nst = 2 if rng.random() < 0.1 else 1
        for k in range(nst):
            disk = "sda" if k == 0 else "sdb"
            fs = rng.choices(["vfat", "ntfs", "exfat", "whole"], [70, 15, 10, 5])[0]
            tc = rng.choices(["early", "phase2", "late_usb", "too_slow"], [55, 25, 12, 8])[0]
            if k == 1: tc, usb, blk = w["sticks"][0]["tc"], w["sticks"][0]["usb"], w["sticks"][0]["blk"]   # together: the peek examines what is there at its first good pass
            elif tc == "early":    usb = round(rng.uniform(0.1, 0.5), 2); blk = round(rng.uniform(usb + 0.1, 1.0), 2)
            elif tc == "phase2": usb = round(rng.uniform(0.1, 0.9), 2); blk = round(rng.uniform(2.8, 4.4), 2)
            elif tc == "late_usb": usb = round(rng.uniform(3.4, 4.2), 2); blk = round(usb + rng.uniform(0.2, 0.8), 2)
            else:                usb = round(rng.uniform(0.1, 0.9), 2); blk = round(usb + rng.uniform(9, 11), 2)
            files = []
            r = rng.random()
            if r < 0.30: files.append(rng.choice(HATCH_NAMES))
            elif r < 0.40: files.append(rng.choice(DECOYS))
            if rng.random() < 0.15: files.append("mdj_net")
            st = {"disk": disk, "fs": fs, "tc": tc, "usb": usb, "blk": blk, "files": files, "hatch_dir": rng.random() < 0.2,
                  "mdj_dir": rng.random() < 0.5, "stick_player": None}
            if k == 0 and rng.random() < 0.15: st["stick_player"] = rng.choice(["mock", "mock", "script", "big"]); st["mdj_dir"] = True
            w["sticks"].append(st)
    if rng.random() < 0.12: w["override"] = rng.choice(["mock", "mock", "script"])
    if (w["override"] == "mock" or any(s["stick_player"] == "mock" for s in w["sticks"])) and rng.random() < 0.25:
        w["ping"] = rng.choice(["ping_bad", "ping_hang"])
    # actions: up to 6, ending in a terminal one; total abnormal span kept well inside WIN
    acts = []
    for _ in range(rng.randint(1, 6)):
        a_ = rng.choices(["segv_early", "segv_slow", "clean", "hang", "oldbuild", "rc42", "rc43", "ho42", "ho_segv", "ho_hang"],
                         [30, 14, 10, 8, 5, 5, 6, 2, 2, 2])[0]
        if a_ in ("hang", "ho_hang") and acts.count("hang") + acts.count("ho_hang") >= 2: a_ = "segv_early"   # keep every abnormal exit well inside WIN
        acts.append(a_)
    acts.append("forever")
    w["acts"] = acts
    return w

def visible(st):
    if st["fs"] == "exfat": return False
    return st["tc"] in ("early", "phase2")

def model(w):
    """the checker's policy, written independently: returns (end, starts) with end 'stock' or 'running:<cand>'"""
    vis = [s for s in w["sticks"] if visible(s)]
    def hatched(s): return s["hatch_dir"] or any(f.lower().startswith("mdj_stock") for f in s["files"])
    if any(hatched(s) for s in vis): return "stock", []
    if w["majors_bad"]: return "stock", []
    ping_ok = w["ping"] is None
    chain = []
    if w["override"] == "mock" and ping_ok: chain.append("override")
    sp = [s for s in vis if s["stick_player"]]
    if sp and sp[0]["stick_player"] == "mock" and ping_ok: chain.append("ramplayer")
    if not w["no_baked"]: chain.append("player")
    starts, idx, ef, wf = [], 0, 0, 0
    if not chain: return "stock", starts
    for a in w["acts"]:
        cand = chain[idx]; starts.append(cand)
        if a in ("rc42", "ho42", "ho_segv", "ho_hang"): return "stock", starts     # the note counts whatever the exit code
        if a == "forever": return f"running:{cand}", starts
        if a == "rc43":
            idx += 1; ef = wf = 0
            if idx == len(chain): return "stock", starts
            continue
        _, early, abnormal, _ = ACTS[a]
        ef = ef + 1 if early else 0
        if abnormal: wf += 1
        if ef == 3 or wf == 5:
            idx += 1; ef = wf = 0
            if idx == len(chain): return "stock", starts
    return f"running:{chain[idx]}", starts

def build(w, SIM, mock):
    for d in ("drv", "sys/block", "sys/usb", "vol", "dev", "nodes", "mnt0", "peek", "syssnd/pcmC1D0p", "mock"):
        os.makedirs(os.path.join(SIM, d), exist_ok=True)
    for f in ("trace", "loaded", "mock/trace", "log"): open(os.path.join(SIM, f), "w").close()
    for k in ("smscusbnet", "smsc9500", "modexample"): open(f"{SIM}/drv/{k}.ko", "w").close()
    open(f"{SIM}/syssnd/pcmC1D0p/dev", "w").write("116:48\n")
    dev = "  1 mem\n254 ubi0\n253 cdmp_drv\n" if w["majors_bad"] else "  1 mem\n250 cdmp_drv\n251 cdmp_drv\n252 cdmp_drv\n253 cdmp_drv\n254 cdmp_drv\n"
    open(f"{SIM}/devices", "w").write(dev)
    def script(path, body): open(path, "w").write("#!/bin/sh\n" + body); os.chmod(path, 0o755)
    script(f"{SIM}/udevtrigger", 'echo udevtrigger >> "$SIM/trace"\n')
    script(f"{SIM}/cdmp_next", 'echo "stock start" >> "$SIM/trace"; sleep 2\n')
    script(f"{SIM}/netd", 'echo "netd start $*" >> "$SIM/trace"\n')
    if not w["no_baked"]: shutil.copy(mock, f"{SIM}/player")
    if w["override"] == "mock": shutil.copy(mock, f"{SIM}/override")
    elif w["override"] == "script": script(f"{SIM}/override", 'echo "override script ran" >> "$SIM/trace"\n')
    if w["ping"]: open(f"{SIM}/mock/{w['ping']}", "w").close()
    hp = ["#!/bin/sh"]
    for st in w["sticks"]:
        disk = st["disk"]; mn = 0 if disk == "sda" else 16; whole = st["fs"] == "whole"; fs = "vfat" if whole else st["fs"]
        devn = disk if whole else disk + "1"; vol = f"{SIM}/vol/{devn}"; os.makedirs(vol)
        open(f"{vol}.fstype", "w").write(fs + "\n")
        for f in st["files"]: open(os.path.join(vol, f), "w").close()
        # a world can draw the hatch as a folder AND as a file of the same name ("MDJ_STOCK"), which no volume can hold:
        # the file stays (both mean "hatched" to the checker and to the model); seed 2026, boot 138 drew it
        if st["hatch_dir"] and not os.path.lexists(os.path.join(vol, "MDJ_STOCK")): os.makedirs(os.path.join(vol, "MDJ_STOCK"))
        if st["mdj_dir"]: os.makedirs(os.path.join(vol, "MDJ"), exist_ok=True)
        if st["stick_player"] in ("mock", "big"): shutil.copy(mock, os.path.join(vol, "MDJ", "mdj_player"))   # "big": over the limit set below
        elif st["stick_player"] == "script": script(os.path.join(vol, "MDJ", "mdj_player"), 'echo "stick script ran" >> "$SIM/trace"\n')
        hp.append(f"( sleep {st['usb']}; mkdir -p '{SIM}/sys/usb/1-{mn}:1.0'; echo 08 > '{SIM}/sys/usb/1-{mn}:1.0/bInterfaceClass' ) &")
        part = "" if whole else f"; mkdir -p '{SIM}/sys/block/{disk}/{disk}1'; echo '8:{mn+1}' > '{SIM}/sys/block/{disk}/{disk}1/dev'"
        hp.append(f"( sleep {st['blk']}; mkdir -p '{SIM}/sys/block/{disk}'; echo '8:{mn}' > '{SIM}/sys/block/{disk}/dev'{part} ) &")
    script(f"{SIM}/hotplug.sh", "\n".join(hp[1:]) + "\n")
    open(f"{SIM}/mock/actions", "w").write("\n".join(ACTS[a][0] for a in w["acts"]) + "\n")
    if w["stale_ho"]: open(f"{SIM}/ho", "w").write("a note from an earlier run\n")

# each boot in its own PID namespace when the host allows it: the checker's stock loop asks `pidof cdmp_next`, and with
# boots running side by side it would otherwise see ANOTHER boot's stock app and wait for ever (it did: boot 115 of
# seed 4242, once the emulator's pidof could see processes at all)
_UNSHARE = shutil.which("unshare")          # absolute: the boot's own PATH is the box's applet set
# the namespace's PID 1 is a small host sh, not the checker: when PID 1 exits the kernel kills the whole namespace, and
# the checker DOES exit right after starting the stock app in these tests (MDJ_TEST_ONESHOT) — which killed the stock
# stand-in before it could log its start. The sh records the checker's exit status (ck_exit) and lingers 3 s.
NS = ([_UNSHARE, "-p", "-f", "--mount-proc", "/bin/sh", "-c", '"$@"; echo $? > "$SIM/ck_exit"; sleep 3', "nsinit"]
      if _UNSHARE and subprocess.run([_UNSHARE, "-p", "-f", "--mount-proc", "true"], capture_output=True).returncode == 0 else [])

def run_boot(i, w, T, B, CKSH, mock):
    SIM = f"{T}/b{i:04d}"; build(w, SIM, mock)
    end, starts = model(w)
    env = dict(os.environ, SIM=SIM, MOCK_DIR=f"{SIM}/mock", MDJ_TEST_ONESHOT="1", MDJ_PLAYER_BIN=f"{SIM}/player", MDJ_STOCK_BIN=f"{SIM}/cdmp_next",
               MDJ_LOG=f"{SIM}/log", MDJ_PLOG=f"{SIM}/plog", MDJ_OVERRIDE=f"{SIM}/override", MDJ_RAMPLAYER=f"{SIM}/ramplayer", MDJ_NETD=f"{SIM}/netd",
               MDJ_MNT=f"{SIM}/mnt0", MDJ_PEEK=f"{SIM}/peek", MDJ_NODEDIR=f"{SIM}/nodes", MDJ_SYSBLOCK=f"{SIM}/sys/block", MDJ_SYSUSB=f"{SIM}/sys/usb",
               MDJ_SYSSND=f"{SIM}/syssnd", MDJ_PROCDEVICES=f"{SIM}/devices", MDJ_DEVDIR=f"{SIM}/dev", MDJ_DRIVER=f"{SIM}/drv/modexample.ko",
               MDJ_DRVDIR=f"{SIM}/drv", MDJ_UDEVTRIGGER=f"{SIM}/udevtrigger", MDJ_HB=f"{SIM}/hb", MDJ_HB_GRACE="2", MDJ_HB_PERIOD="1",
               MDJ_EARLY_SECS=str(EARLY), MDJ_WIN_SECS=str(WIN), MDJ_STICK_WAIT_NONE=str(WAIT_NONE), MDJ_STICK_WAIT_MAX=str(WAIT_MAX),
               MDJ_PINGOUT=f"{SIM}/ping.out", MDJ_ELF_EM=">", MDJ_HANDOVER_FILE=f"{SIM}/ho", MDJ_STICK_SETTLE="2",
               MDJ_STICK_PLAYER_MAX="4096" if any(s["stick_player"] == "big" for s in w["sticks"]) else "4194304", PATH=B)
    budget = 30 + sum((ACTS[a][3] or 0) + 2 for a in w["acts"]) + (12 if w["ping"] == "ping_hang" else 0)
    t0 = time.time()
    p = subprocess.Popen(NS + CKSH.split() + [CK], cwd=SIM, env=env, stdout=open(f"{SIM}/out", "w"), stderr=open(f"{SIM}/err", "w"), start_new_session=True)
    want_starts = len(starts); alive_at_end = True
    def mock_starts(): return [os.path.basename(l.split()[4]) for l in open(f"{SIM}/mock/trace") if l.startswith("start ")]
    def ck_alive(): return p.poll() is None and not os.path.exists(f"{SIM}/ck_exit")
    while True:
        if not ck_alive(): alive_at_end = False; time.sleep(0.5); break
        trace = open(f"{SIM}/trace").read()
        if end == "stock" and "stock start" in trace: time.sleep(0.5); alive_at_end = ck_alive(); break
        if end.startswith("running") and len(mock_starts()) >= want_starts: time.sleep(2.5); alive_at_end = ck_alive(); break
        if "stock start" in trace and end != "stock": time.sleep(0.3); break
        if time.time() - t0 > budget: break
        time.sleep(0.2)
    try: os.killpg(p.pid, signal.SIGKILL)
    except ProcessLookupError: pass
    p.wait()
    got_starts = mock_starts(); trace = open(f"{SIM}/trace").read()
    got_end = "stock" if "stock start" in trace else (f"running:{got_starts[-1]}" if got_starts else "nothing")
    probs = []
    if got_end != end: probs.append(f"ended {got_end}, model says {end}")
    if got_starts != starts: probs.append(f"starts {got_starts}, model says {starts}")
    err = open(f"{SIM}/err").read()
    if re.search(r"not found|syntax error|Illegal|bad number|unexpected|closing paren|can't", err): probs.append("shell error: " + err.strip().splitlines()[-1][:120])
    if got_end.startswith("running") and not alive_at_end: probs.append("the checker exited by itself")
    if got_end == "stock":
        lines = trace.splitlines(); si = next(i for i, l in enumerate(lines) if l == "stock start")
        if not any(l == f"umount -l {SIM}/mnt0" for l in lines[:si]): probs.append("stock started without the stick mount point cleared")
    if "script ran" in trace: probs.append("a non-player script was executed")
    return i, w, end, got_end, starts, got_starts, probs, time.time() - t0

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--boots", type=int, default=200); ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--jobs", type=int, default=2); ap.add_argument("--keep", action="store_true", help="its folder stays, as it does after a failure")
    ap.add_argument("--only", type=int, action="append", help="run only these boot numbers of the seed's sequence (to replay a failure); implies --keep")
    a = ap.parse_args()
    if a.only: a.keep = True
    T = tempfile.mkdtemp(prefix="bootsoak."); B, CKSH = harness(T); mock = f"{T}/mock"
    mode = "real BusyBox 1.15 ash (qemu-arm)" if os.environ.get("CK_BUSYBOX_ROOT") else "dash"
    if not NS and a.jobs > 1: print("   (no PID namespaces here: running one boot at a time, so no boot can see another's processes)"); a.jobs = 1
    print(f"== boot soak: {a.boots} randomised boots, seed {a.seed}, {mode}, {a.jobs} at a time{', each in its own PID namespace' if NS else ''}")
    rng = random.Random(a.seed); worlds = [draw(rng) for _ in range(a.boots)]
    sel = list(enumerate(worlds)) if not a.only else [(i, worlds[i]) for i in a.only]
    fails = 0; ends = {}; t0 = time.time()
    with ThreadPoolExecutor(max_workers=a.jobs) as ex:
        for i, w, end, got_end, starts, got, probs, dt in ex.map(lambda iw: run_boot(iw[0], iw[1], T, B, CKSH, mock), sel):
            key = end.split(":")[0] + (":" + end.split(":")[1] if ":" in end else ""); ends[key] = ends.get(key, 0) + 1
            if probs:
                fails += 1
                print(f"  FAIL boot {i}: {'; '.join(probs)}\n       world: sticks={[(s['fs'], s['tc'], s['files'], s['hatch_dir'], s['stick_player']) for s in w['sticks']]} "
                      f"override={w['override']} ping={w['ping']} majors_bad={w['majors_bad']} no_baked={w['no_baked']} acts={w['acts']}")
            elif os.environ.get("BOOT_SOAK_VERBOSE"): print(f"  ok   boot {i}: {end} after {len(starts)} start(s) ({dt:.1f} s)")
    print(f"   outcomes: " + ", ".join(f"{k} {v}" for k, v in sorted(ends.items())))
    print(f"{'BOOT SOAK PASSED' if not fails else 'BOOT SOAK FAILED'}: {len(sel) - fails}/{len(sel)} boots matched the model in {time.time()-t0:.0f} s, {fails} failure(s)")
    if not a.keep and not fails: shutil.rmtree(T, ignore_errors=True)
    else: print(f"   kept: {T}")
    sys.exit(fails)

if __name__ == "__main__":
    main()
