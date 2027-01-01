#!/usr/bin/env python3
"""test_gatevm.py — tests of the gate VM's lock tools (README.md here), each on a temporary copy whose paths are moved
into a temporary folder, so that nothing real is touched or looked at: vm-exclusive.sh (with a copy of
tools/vm_quiet_check.py moved the same way), verify.sh's lock end to end, patch_emulator.sh and, as root, install.sh.
  python3 -I tools/gatevm/test_gatevm.py      exit 0 when every case comes out right; install.sh and a verify.sh leg
                                              run it
its cases: 76, counted as they run and pinned (70 when not root): vm-exclusive: usage 64 (6); not installed 69 (the
lock, for both modes; the check); the command's exit code passes through (7 and 0); the command holds the lock
(descriptor 9, VM_EXCLUSIVE_HELD); who names it; the second side is refused 75 and named, the same side too, and taken
once free; a background child keeps the lock after the command ends, and frees it when it ends; --holds: 0 inside its
own side (cdj, and gate), 1 inside the other, outside, for the variable alone, for a descriptor of the lock another
holds and for another file on 9, and the lock still held after it; the other side's processes refused 75 (a gate run, an
emulator build); a check that fails gives 69; as root, another user's emulator refused while root's gate run holds the
lock. verify.sh end to end (a copy under a private name), its stock file a fifo that keeps it in its first leg: on its
own it takes the lock, holds it while it runs (the emulator refused 75, who naming it) and frees it when it ends; inside
vm-exclusive gate it goes on holding the lock handed down (who still vm-exclusive's); beside the emulator it refuses
(75, its refusal line last, naming the holder); with the emulator's clone in its footprint, an entry script without the
line, and one with the gate VM's commented first form left in, are refused (75, its refusal line last, the script named,
no section begun). patch_emulator.sh, the line taken from tools/vm_quiet_check.py: --check fails before; the patch puts
the line second, takes the first form out, keeps bodies and modes; --check passes after; a second patch changes nothing;
a script that lost its line, one that still carries the first form alone, and a stray earlier line, are found by --check
and patched; a missing script and one without a shebang give 66, nothing patched; usage 64; the scripts as the gate VM
had them (their first three lines as recorded there, the commented first form on line 2), as its failed patch left them
(that line on line 3), and a comment naming vm-exclusive: found by --check, and every other line naming vm-exclusive
taken out; a patcher without the check, or given a line that does not name vm-exclusive, gives 69 in both modes, nothing
changed; the line at work: the script re-runs itself holding the lock as cdj, is refused while the gate holds it (also
with VM_EXCLUSIVE_HELD=cdj alone), runs as it is inside the emulator's own lock, is refused when started inside a gate
run, and keeps its arguments across the re-run (one with a space, an empty one, a glob, an option); through a Python
launcher's subprocess, which closes descriptor 9, an entry script started by another runs as cdj, holding the lock
through the process it descends from (arguments kept), while a gate run is refused 75 naming the outer script, and ends
0 with the lock free after it; refused 75 instead: VM_EXCLUSIVE_HELD=cdj set after a Python hop inside a gate run, and
an ancestor with the lock open but not holding it while the gate holds it; through a Python hop --holds gate gives 1
under the gate's lock and under the emulator's, --holds cdj 1 when the hop drops the variable and 0 under the emulator's
lock. install.sh (as root): a fresh install (owners 0:0, modes, the copies); an earlier install moved (the folder and
the lock file the user's, who a link): the lock file kept, the link replaced, its target untouched; refused 75 while the
lock is held, nothing changed; nothing installed when the tests fail; refused when not root. Nothing left running. Not
pinned: the real paths themselves (only the gate VM has them; each copy is made by replacing them, and a script that no
longer names one fails here); the gate VM's scripts beyond their first three lines (their bodies here stand in for the
rest); as a user, install.sh and another user's emulator."""
import ctypes, fcntl, os, select, shutil, signal, stat, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TREE = os.path.normpath(os.path.join(HERE, os.pardir, os.pardir))
ROOT = os.getuid() == 0
PINNED = 76 if ROOT else 70
CHECK = os.path.join(TREE, "tools", "vm_quiet_check.py")
# the line patch_emulator.sh puts: kept in one place, the check (ENTRY_LINE), which prints it
LINE = subprocess.run([sys.executable, "-I", CHECK, "--entry-line"], stdout=subprocess.PIPE,
                      text=True).stdout.rstrip("\n")
OLD = '[ "${VM_EXCLUSIVE_HELD:-}" = cdj ] || exec vm-exclusive cdj bash "$0" "$@"'    # the first form (2026-11-26)
ON_VM = OLD + "   # gate VM: never beside a gate run (mdj DECISIONS Q165)"         # the gate VM's own copy of it
SCRIPTS = ("setup.sh", "build.sh", "start.sh", "scripts/run/rig.sh")
REFUSED = ("== refused (DECISIONS Q165): the gate VM is busy, this run does not hold its lock, or the entry scripts of "
           "the CDJ emulator are not patched (tools/vm_quiet_check.py, above): no leg ran ==")


def moved(src, dst, pairs, mode=0o755):
    """copy src to dst with each (old, new) replaced; every old must occur (else the copy would touch real paths)"""
    text = open(src).read()
    for old, new in pairs:
        if old not in text: raise RuntimeError("%s: %r not found: cannot move its paths" % (src, old))
        text = text.replace(old, new)
    with open(dst, "w") as f: f.write(text)
    os.chmod(dst, mode)


def children():
    """the pids of this process's children, the orphans it adopted as their subreaper included"""
    out, me = [], os.getpid()
    for name in os.listdir("/proc"):
        if not name.isdigit(): continue
        try:
            with open("/proc/%s/stat" % name) as f: ppid = int(f.read().rsplit(")", 1)[1].split()[1])
        except (OSError, ValueError, IndexError): continue
        if ppid == me: out.append(int(name))
    return out


def main():
    try: ctypes.CDLL(None, use_errno=True).prctl(36, 1, 0, 0, 0)   # PR_SET_CHILD_SUBREAPER: orphans come back here
    except (OSError, AttributeError): pass
    n, wrong, procs = [0], [], []
    def case(ok, what):
        n[0] += 1
        if not ok: wrong.append(what)
    t = os.path.realpath(tempfile.mkdtemp(prefix="vmx-"))
    try:
        os.chmod(t, 0o755)
        cases(t, case, procs)
    except Exception as e:
        wrong.append("the test stopped: %r" % e)
    finally:
        for p in procs:
            try: os.killpg(p.pid, signal.SIGKILL)
            except OSError: pass
            p.wait()
            for f in (p.stdin, p.stdout, p.stderr):
                if f: f.close()
        left = children()                             # this process is their subreaper: every orphan comes back
        for pid in left:
            try: os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)
            except OSError: pass
        shutil.rmtree(t, ignore_errors=True)
    case(not left, "processes left running: %s" % left)
    for w in wrong: print("test_gatevm: WRONG: " + w)
    if n[0] != PINNED: print("test_gatevm: WRONG: %d cases ran, %d pinned" % (n[0], PINNED))
    if wrong or n[0] != PINNED:
        print("test_gatevm: %d of %d cases wrong" % (len(wrong), n[0])); return 1
    print("test_gatevm: %d cases right%s" % (n[0], "" if ROOT else " (not root: install.sh and another user's run not tested)"))
    return 0


def cases(t, case, procs):
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin")}
    var, lib, bindir = os.path.join(t, "var", "lib", "mdj-vm"), os.path.join(t, "lib", "mdj-vm"), os.path.join(t, "bin")
    for p in (var, lib, bindir): os.makedirs(p)
    lock, who, other = os.path.join(var, "lock"), os.path.join(var, "who"), os.path.join(t, "other")
    open(other, "w").close()
    vmx, chk = os.path.join(bindir, "vm-exclusive"), os.path.join(lib, "vm_quiet_check.py")
    gate_tag = os.path.basename(t) + "-verify.sh"
    moved(os.path.join(HERE, "vm-exclusive.sh"), vmx, [("D=/var/lib/mdj-vm LIBDIR=/usr/local/lib/mdj-vm",
                                                        "D=%s LIBDIR=%s" % (var, lib))])
    def put_check():
        moved(os.path.join(TREE, "tools", "vm_quiet_check.py"), chk, [
            ('LOCK = "/var/lib/mdj-vm/lock"', 'LOCK = "%s"' % lock), ('LIBDIR = "/usr/local/lib/mdj-vm"', 'LIBDIR = "%s"' % lib),
            ('BASE = "/"', 'BASE = "%s"' % t), ('GATE_SCRIPTS = ("verify.sh", "release_run.sh")', 'GATE_SCRIPTS = ("%s",)' % gate_tag)],
            0o644)
    def run(args, extra_env=None, user=None, timeout=30):
        kw = {"user": user, "group": user, "extra_groups": []} if user is not None else {}
        return subprocess.run([vmx] + args, env=dict(env, **(extra_env or {})), stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True, timeout=timeout, **kw)
    def start(argv, cwd=t, pass_fds=(), stdin=True):
        p = subprocess.Popen(argv, env=env, cwd=cwd, stdin=subprocess.PIPE if stdin else subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, pass_fds=pass_fds,
                             start_new_session=True)
        procs.append(p); return p
    def first_line(p):
        return p.stdout.readline().strip() if select.select([p.stdout], [], [], 30)[0] else "(nothing in 30 s)"
    def holder(side):
        """a run of `vm-exclusive side` that holds the lock until its stdin closes"""
        p = start([vmx, side, "sh", "-c", "echo ready; read x; exit 0"])
        return p if first_line(p) == "ready" else None
    def release(p):
        p.stdin.close(); return p.wait(30)

    # vm-exclusive
    for args in ([], ["gate"], ["foo", "true"], ["--holds"], ["--holds", "foo"], ["--holds", "gate", "x"]):
        case(run(args).returncode == 64, "vm-exclusive %s: not 64" % args)
    case(run(["gate", "true"]).returncode == 69, "no lock file: not 69")
    case(run(["--holds", "cdj"]).returncode == 69, "no lock file, --holds: not 69")
    for f in (lock, who): open(f, "w").close(); os.chmod(f, 0o666)
    case(run(["cdj", "true"]).returncode == 69, "no check: not 69")
    put_check()
    case(run(["gate", "sh", "-c", "exit 7"]).returncode == 7, "the command's exit code 7 did not pass through")
    case(run(["gate", "true"]).returncode == 0, "the command's exit code 0 did not pass through")
    r = run(["cdj", "sh", "-c", 'echo "$VM_EXCLUSIVE_HELD"; [ /proc/self/fd/9 -ef %s ] && echo fd9' % lock])
    case(r.stdout == "cdj\nfd9\n", "the command does not hold the lock as cdj: %r" % r.stdout)
    run(["gate", "true"])
    case(open(who).read().startswith("gate: true (pid "), "who does not name the last taker: %r" % open(who).read())
    h = holder("gate")
    r = run(["cdj", "true"])
    case(h is not None and r.returncode == 75 and "last taken by: gate: sh -c" in r.stderr,
         "the second side: not refused 75, or the holder not named: %s %r" % (r.returncode, r.stderr))
    case(run(["gate", "true"]).returncode == 75, "the same side twice: not refused")
    if h: release(h)
    case(run(["cdj", "true"]).returncode == 0, "the lock free again: refused")
    rfd, wfd = os.pipe()
    r = subprocess.run([vmx, "cdj", "sh", "-c", "(read x <&%d) >/dev/null 2>&1 & echo $!" % rfd], env=env, stdout=subprocess.PIPE,
                       text=True, pass_fds=(rfd,), timeout=30)
    os.close(rfd)
    case(r.returncode == 0, "a command that leaves a child behind: not 0")
    case(run(["gate", "true"]).returncode == 75, "the background child does not keep the lock")
    os.close(wfd)
    try: os.waitpid(int(r.stdout.strip()), 0)
    except (ValueError, ChildProcessError): pass
    case(run(["gate", "true"]).returncode == 0, "the lock still held after the background child ended")
    case(run(["cdj", "sh", "-c", "%s --holds cdj" % vmx]).returncode == 0, "--holds inside its own side: not 0")
    case(run(["cdj", "sh", "-c", "%s --holds gate" % vmx]).returncode == 1, "--holds inside the other side: not 1")
    case(run(["gate", "sh", "-c", "%s --holds gate" % vmx]).returncode == 0, "--holds inside the gate's own side: not 0")
    case(run(["--holds", "cdj"]).returncode == 1, "--holds outside: not 1")
    case(run(["--holds", "cdj"], {"VM_EXCLUSIVE_HELD": "cdj"}).returncode == 1, "--holds for the variable alone: not 1")
    h = holder("gate")
    r = subprocess.run(["sh", "-c", "exec 9<%s; VM_EXCLUSIVE_HELD=cdj %s --holds cdj" % (lock, vmx)], env=env, timeout=30)
    case(h is not None and r.returncode == 1, "--holds for a descriptor of the lock another holds: not 1")
    if h: release(h)
    r = subprocess.run(["sh", "-c", "exec 9<%s; VM_EXCLUSIVE_HELD=cdj %s --holds cdj" % (other, vmx)], env=env, timeout=30)
    case(r.returncode == 1, "--holds for another file on 9: not 1")
    r = run(["cdj", "sh", "-c", "%s --holds cdj; flock -n %s true || echo still-held" % (vmx, lock)])
    case(r.stdout == "still-held\n", "--holds released the lock: %r" % r.stdout)
    script = os.path.join(t, gate_tag)
    with open(script, "w") as f: f.write("read x\nexit 0\n")
    p = start(["sh", script])
    r = run(["cdj", "true"])
    case(r.returncode == 75 and "the gate side runs without the lock" in r.stderr, "a gate run without the lock: %s" % r.returncode)
    release(p)
    build = os.path.join(t, "home", "dj", "cdj", "cdj-nxs2"); os.makedirs(build)
    p = start(["sh", "-c", "read x; exit 0"], cwd=build)
    r = run(["gate", "true"])
    case(r.returncode == 75 and "the emulator side runs without the lock" in r.stderr, "an emulator build without the lock: %s" % r.returncode)
    release(p)
    def clone_script(s, text):
        """the emulator's clone that the moved check looks at (in the temporary folder's own home folder, a made-up user's
        cdj/cdj-nxs2): its script s becomes text"""
        f = os.path.join(build, s); os.makedirs(os.path.dirname(f), exist_ok=True)
        with open(f, "w") as fh: fh.write(text)
    for s in SCRIPTS: clone_script(s, "#!/usr/bin/env bash\n" + LINE + "\necho body\n")   # patched, as on the gate VM
    with open(chk, "w") as f: f.write("import sys; sys.exit(3)\n")
    case(run(["gate", "true"]).returncode == 69, "a check that fails: not 69")
    put_check()
    if ROOT:
        h = holder("gate")
        r = run(["cdj", "true"], user=65534)
        case(h is not None and r.returncode == 75, "another user's emulator while root's gate holds the lock: %s %r" % (r.returncode, r.stderr))
        if h: release(h)

    # verify.sh end to end: a copy naming the temporary lock, beside the moved check, under a private name (a real check's
    # gate side looks for verify.sh: it never sees this one). Its stock file is a fifo with no writer: the run waits in
    # its first leg, opening it, until a writer opens and closes it (that writer waits for it in turn: no race), then
    # stops there (exit 1)
    gtree = os.path.join(t, "gtree"); os.makedirs(os.path.join(gtree, "tools"))
    moved(os.path.join(TREE, "verify.sh"), os.path.join(gtree, gate_tag),
          [("VM_LOCK=/var/lib/mdj-vm/lock VM_WHO=/var/lib/mdj-vm/who", "VM_LOCK=%s VM_WHO=%s" % (lock, who)),
           ("-lt $ROOM_NEEDED ]", "-lt 0 ]")])         # (it stops at its first check: it needs no room for a whole run)
    shutil.copy2(chk, os.path.join(gtree, "tools", "vm_quiet_check.py"))
    fifo = os.path.join(t, "stock.fifo"); os.mkfifo(fifo)
    def gate_run(prefix=()):
        """(its first line, the emulator's vm-exclusive tried while it waits, its exit code, its last line)"""
        p = start(list(prefix) + ["bash", gate_tag, fifo, "none", "none", "none"], cwd=gtree, stdin=False)
        line = first_line(p)
        r = run(["cdj", "true"])
        try: subprocess.run(["sh", "-c", 'true > "$1"', "sh", fifo], env=env, timeout=30)   # lets the run go on
        except subprocess.TimeoutExpired: pass
        try: code = p.wait(30)
        except subprocess.TimeoutExpired: code = None
        return line, r, code, (p.stdout.read().strip().split("\n") or [""])[-1] if code is not None else ""
    stopped = "is not Gemini's stock 6.10 file: stopping here"
    line, r, code, last = gate_run()
    case(line == "== 0. toolchain and inputs ==" and r.returncode == 75 and "last taken by: gate: verify.sh in %s (pid " % gtree
         in r.stderr, "verify.sh on its own: the lock not held while it runs, or who not naming it: %r %s %r" % (line, r.returncode, r.stderr))
    case(code == 1 and stopped in last, "verify.sh on its own: not gone on to its first leg: %s %r" % (code, last))
    case(run(["cdj", "true"]).returncode == 0, "verify.sh ended: the lock still held")
    line, r, code, last = gate_run([vmx, "gate"])
    case(line == "== 0. toolchain and inputs ==" and r.returncode == 75 and "last taken by: gate: bash %s %s none" % (gate_tag, fifo)
         in r.stderr, "verify.sh in vm-exclusive gate: the handed-down lock not held while it runs, or taken anew: %r %r" % (line, r.stderr))
    case(code == 1 and stopped in last, "verify.sh in vm-exclusive gate: not gone on to its first leg: %s %r" % (code, last))
    h = holder("cdj")
    r = subprocess.run(["bash", gate_tag, "none", "none", "none", "none"], cwd=gtree, env=env, stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL, text=True, timeout=60)
    case(h is not None and r.returncode == 75 and r.stdout.strip().split("\n")[-1].startswith(
         "== refused (DECISIONS Q165): the gate VM's lock is held by another (last taken by: cdj: sh -c echo ready"),
         "verify.sh beside the emulator: not refused 75 naming it: %s %r" % (r.returncode, r.stdout[-300:]))
    if h: release(h)
    for s, text, what in (("start.sh", "#!/usr/bin/env bash\necho body\n", "an entry script without the line"),
                          ("build.sh", "#!/usr/bin/env bash\n" + LINE + "\n" + ON_VM + "\necho body\n",
                           "the gate VM's commented first form left in")):
        clone_script(s, text)
        r = subprocess.run(["bash", gate_tag, "none", "none", "none", "none"], cwd=gtree, env=env, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, timeout=60)
        case(r.returncode == 75 and r.stdout.strip().split("\n")[-1] == REFUSED and "%s: " % os.path.join(build, s) in r.stdout
             and "== 0." not in r.stdout, "verify.sh, the emulator's clone with %s: not refused 75 naming it: %s %r"
             % (what, r.returncode, r.stdout[-300:]))
        clone_script(s, "#!/usr/bin/env bash\n" + LINE + "\necho body\n")

    # patch_emulator.sh
    emu, patch = os.path.join(t, "emu"), os.path.join(HERE, "patch_emulator.sh")
    def pe(*args): return subprocess.run(["sh", patch] + list(args), env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30)
    def write(s, text, mode=0o755):
        f = os.path.join(emu, s); os.makedirs(os.path.dirname(f), exist_ok=True)
        with open(f, "w") as fh: fh.write(text)
        os.chmod(f, mode)
    def body(s): return 'echo "body %s ${VM_EXCLUSIVE_HELD:-}"; [ /proc/self/fd/9 -ef %s ] && echo held\n' % (s, lock)
    for s in SCRIPTS: write(s, "#!/bin/bash\n" + (OLD + "\n" if s == "build.sh" else "") + body(s), 0o750 if "/" in s else 0o755)
    case(pe("--check", emu).returncode == 1, "--check before the patch: not 1")
    r = pe(emu)
    texts = {s: open(os.path.join(emu, s)).read() for s in SCRIPTS}
    case(r.returncode == 0 and all(texts[s] == "#!/bin/bash\n" + LINE + "\n" + body(s) for s in SCRIPTS) and
         stat.S_IMODE(os.stat(os.path.join(emu, "scripts/run/rig.sh")).st_mode) == 0o750,
         "the patch: the line not second, the first form kept, a body or a mode changed: %s" % r.stderr)
    case(pe("--check", emu).returncode == 0, "--check after the patch: not 0")
    r = pe(emu)
    case(r.returncode == 0 and all(open(os.path.join(emu, s)).read() == texts[s] for s in SCRIPTS), "a second patch changed a script")
    write("start.sh", "#!/bin/bash\n" + body("start.sh"))
    case(pe("--check", emu).returncode == 1 and pe(emu).returncode == 0 and pe("--check", emu).returncode == 0,
         "a script that lost its line: not found, or not patched")
    write("build.sh", "#!/bin/bash\n" + OLD + "\n" + body("build.sh"))
    case(pe("--check", emu).returncode == 1 and pe(emu).returncode == 0 and open(os.path.join(emu, "build.sh")).read() == texts["build.sh"],
         "a script with the first form of the line alone: not found, or not patched")
    write("setup.sh", texts["setup.sh"] + OLD + "\n")
    case(pe("--check", emu).returncode == 1 and pe(emu).returncode == 0 and open(os.path.join(emu, "setup.sh")).read() == texts["setup.sh"],
         "a stray earlier line: not found, or not taken out")
    os.rename(os.path.join(emu, "scripts/run/rig.sh"), os.path.join(t, "rig.away"))
    write("start.sh", "#!/bin/bash\n" + body("start.sh"))
    case(pe(emu).returncode == 66 and open(os.path.join(emu, "start.sh")).read() == "#!/bin/bash\n" + body("start.sh"),
         "a missing script: not 66, or another script patched")
    os.rename(os.path.join(t, "rig.away"), os.path.join(emu, "scripts/run/rig.sh"))
    write("build.sh", body("build.sh"))
    case(pe(emu).returncode == 66 and open(os.path.join(emu, "start.sh")).read() == "#!/bin/bash\n" + body("start.sh"),
         "a script without a shebang: not 66, or another script patched")
    write("build.sh", "#!/bin/bash\n" + body("build.sh"))
    case(pe().returncode == 64 and pe("--check").returncode == 64 and pe(os.path.join(t, "absent")).returncode == 64,
         "patch_emulator.sh usage: not 64")
    # the scripts as the gate VM had them on 2026-11-26: their first three lines as recorded there (the shebang, the
    # hand-made first form ending in its comment, the licence line), then a body of each one's own for the rest
    vm_head, spdx = "#!/usr/bin/env bash\n", "# SPDX-License-Identifier: GPL-2.0-or-later\n"
    def vm_body(s): return '#\n# %s: the rest of the emulator\'s script\nset -eu\necho "%s: $# argument(s)"\n' % (s, s)
    def now(s): return open(os.path.join(emu, s)).read()
    for s in SCRIPTS: write(s, vm_head + ON_VM + "\n" + spdx + vm_body(s))
    case(pe("--check", emu).returncode == 1, "--check, the scripts as the gate VM had them: not 1")
    r = pe(emu)
    case(r.returncode == 0 and all(now(s) == vm_head + LINE + "\n" + spdx + vm_body(s) for s in SCRIPTS) and
         pe("--check", emu).returncode == 0, "the scripts as the gate VM had them: the commented first form kept, or not "
         "patched: %r" % r.stdout)
    for s in SCRIPTS: write(s, vm_head + LINE + "\n" + ON_VM + "\n" + spdx + vm_body(s))
    case(pe("--check", emu).returncode == 1 and pe(emu).returncode == 0 and pe("--check", emu).returncode == 0 and
         all(now(s) == vm_head + LINE + "\n" + spdx + vm_body(s) for s in SCRIPTS),
         "the scripts as the gate VM's failed patch left them (the commented first form on line 3): not found, or kept")
    write("start.sh", vm_head + LINE + "\n" + spdx + "# (the gate VM's lock: vm-exclusive)\n" + vm_body("start.sh"))
    case(pe("--check", emu).returncode == 1 and pe(emu).returncode == 0 and
         now("start.sh") == vm_head + LINE + "\n" + spdx + vm_body("start.sh"), "a comment naming vm-exclusive: kept")
    # the line comes from the tree's check: a patcher without it, or given a line that does not name vm-exclusive,
    # changes nothing (69), in both modes
    for s in SCRIPTS: write(s, "#!/bin/bash\n" + body(s))
    for name, fake in (("ptree1", None), ("ptree2", "print('echo hi')\n")):
        os.makedirs(os.path.join(t, name, "tools")); pdir = os.path.join(t, name, "tools", "gatevm"); os.makedirs(pdir)
        shutil.copy2(patch, pdir)
        if fake:
            with open(os.path.join(t, name, "tools", "vm_quiet_check.py"), "w") as f: f.write(fake)
        rs = [subprocess.run(["sh", os.path.join(pdir, "patch_emulator.sh")] + a, env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True, timeout=30) for a in ([emu], ["--check", emu])]
        case([r.returncode for r in rs] == [69, 69] and all(now(s) == "#!/bin/bash\n" + body(s) for s in SCRIPTS),
             "a patcher %s: not 69, or a script changed" % ("given a line without vm-exclusive" if fake else "without the check"))
    pe(emu)
    work = os.path.join(t, "run"); os.makedirs(work)
    moved(os.path.join(emu, "start.sh"), os.path.join(work, "start.sh"), [("/usr/local/bin/vm-exclusive", vmx)])
    def start_sh(prefix=(), extra_env=None):
        return subprocess.run(list(prefix) + ["bash", "start.sh"], cwd=work, env=dict(env, **(extra_env or {})),
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30)
    r = start_sh()
    case(r.returncode == 0 and r.stdout == "body start.sh cdj\nheld\n" and open(who).read().startswith("cdj: bash start.sh"),
         "the patched script did not re-run itself holding the lock as cdj: %r %r" % (r.stdout, r.stderr))
    h = holder("gate")
    r = start_sh()
    case(h is not None and r.returncode == 75 and r.stdout == "", "the patched script ran while the gate held the lock: %r" % r.stdout)
    r = start_sh(extra_env={"VM_EXCLUSIVE_HELD": "cdj"})
    case(h is not None and r.returncode == 75 and r.stdout == "", "the patched script, VM_EXCLUSIVE_HELD=cdj alone, ran beside the gate")
    if h: release(h)
    r = start_sh([vmx, "cdj"])
    case(r.returncode == 0 and r.stdout == "body start.sh cdj\nheld\n", "inside the emulator's lock: not run as it is: %r" % r.stderr)
    r = start_sh([vmx, "gate"])
    case(r.returncode == 75 and r.stdout == "", "started inside a gate run: not refused: %r" % r.stdout)
    with open(os.path.join(work, "args.sh"), "w") as f:
        f.write("#!/bin/bash\n" + LINE.replace("/usr/local/bin/vm-exclusive", vmx) + "\nprintf 'arg:%s\\n' \"$#\" \"$@\"\n")
    r = subprocess.run(["bash", "args.sh", "a b", "", "*", "-x"], cwd=work, env=env, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True, timeout=30)
    case(r.returncode == 0 and r.stdout == "arg:4\narg:a b\narg:\narg:*\narg:-x\n",
         "the patched script's arguments not kept across its re-run: %r %r" % (r.stdout, r.stderr))

    # the line at work through the emulator's Python launcher, which starts its children with subprocess (closing
    # descriptor 9): an entry script started that way by another goes on, holding the lock through the process it
    # descends from, while the gate stays refused; nothing else counts as that ancestor: a label set after the hop
    # inside a gate run, a descriptor of the lock that does not hold it, and --holds gate
    vline = LINE.replace("/usr/local/bin/vm-exclusive", vmx)
    hop = "import os, subprocess, sys; sys.exit(subprocess.run(sys.argv[1:]%s).returncode)"
    for name, body in (("outer.sh", 'python3 -I -c "$HOP" bash inner.sh "$@"\nexit $?\n'),
                       ("inner.sh", 'echo "inner: ${VM_EXCLUSIVE_HELD:-} fd9=$([ -e /proc/self/fd/9 ] && echo yes || '
                                    'echo no) $*"; read x; exit 0\n')):
        with open(os.path.join(work, name), "w") as f: f.write("#!/bin/bash\n" + vline + "\n" + body)
    def hop_run(argv, extra_env=None):
        return subprocess.run(argv, cwd=work, env=dict(env, **(extra_env or {})), stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30)
    p = subprocess.Popen(["bash", "outer.sh", "a b", "-x"], cwd=work, env=dict(env, HOP=hop % ""), stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, start_new_session=True)
    procs.append(p)
    line = first_line(p)
    r = run(["gate", "true"])
    case(line == "inner: cdj fd9=no a b -x", "an entry script started by another through Python's subprocess: not run "
         "as cdj holding the lock through its ancestor, or its arguments lost: %r" % line)
    case(r.returncode == 75 and "last taken by: cdj: bash outer.sh" in r.stderr, "a gate run while that script runs: "
         "not refused 75, or the outer script not named: %s %r" % (r.returncode, r.stderr))
    code = release(p)
    case(code == 0 and run(["gate", "true"]).returncode == 0, "the nested run: not exit 0, or the lock still held after "
         "it: %s" % code)
    r = hop_run([vmx, "gate", "python3", "-I", "-c", hop % ", env=dict(os.environ, VM_EXCLUSIVE_HELD='cdj')", "bash",
                 "inner.sh"])
    case(r.returncode == 75 and "inner:" not in r.stdout, "VM_EXCLUSIVE_HELD=cdj set after a Python hop inside a gate "
         "run: the gate's ancestor taken for the emulator's: %s %r" % (r.returncode, r.stdout))
    h = holder("gate")
    r = hop_run(["sh", "-c", 'exec 9<"$0" && exec python3 -I -c "$1" bash inner.sh', lock, hop % ""],
                {"VM_EXCLUSIVE_HELD": "cdj"})
    case(h is not None and r.returncode == 75 and "inner:" not in r.stdout, "an ancestor with the lock open but not "
         "holding it, while the gate holds it: taken for the holder: %s %r" % (r.returncode, r.stdout))
    if h: release(h)
    for side, label, what in (("gate", "gate", "--holds gate under the gate's lock"),
                              ("cdj", "gate", "--holds gate under the emulator's lock")):
        r = hop_run([vmx, side, "python3", "-I", "-c", hop % "", vmx, "--holds", label])
        case(r.returncode == 1, "%s, through a Python hop: not 1 (the ancestor test is the emulator's only)" % what)
    r = hop_run([vmx, "cdj", "python3", "-I", "-c", hop % ", env={'PATH': os.environ['PATH']}", vmx, "--holds", "cdj"])
    case(r.returncode == 1, "--holds cdj through a Python hop that drops VM_EXCLUSIVE_HELD: not 1")
    r = hop_run([vmx, "cdj", "python3", "-I", "-c", hop % "", vmx, "--holds", "cdj"])
    case(r.returncode == 0, "--holds cdj through a Python hop under the emulator's lock: not 0: %r" % r.stderr)

    # install.sh, as root (it sets owners)
    if not ROOT: return
    def tree_copy(name, test_line):
        top = os.path.join(t, name)
        for p in ("tree/tools", "tree/tools/gatevm", "usr/local/bin"): os.makedirs(os.path.join(top, p))
        shutil.copy2(os.path.join(TREE, "tools", "vm_quiet_check.py"), os.path.join(top, "tree/tools"))
        shutil.copy2(os.path.join(HERE, "vm-exclusive.sh"), os.path.join(top, "tree/tools/gatevm"))
        moved(os.path.join(HERE, "install.sh"), os.path.join(top, "tree/tools/gatevm/install.sh"), [
            ("/var/lib/mdj-vm", top + "/var/lib/mdj-vm"), ("/usr/local/lib/mdj-vm", top + "/usr/local/lib/mdj-vm"),
            ("/usr/local/bin/vm-exclusive", top + "/usr/local/bin/vm-exclusive"),
            ('python3 -I "$tree/tools/vm_quiet_check.py" --selftest && python3 -I "$here/test_gatevm.py"', test_line)])
        return top
    def install(top, user=None):
        kw = {"user": user, "group": user, "extra_groups": []} if user is not None else {}
        return subprocess.run(["sh", os.path.join(top, "tree/tools/gatevm/install.sh")], env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True, timeout=120, **kw)
    def owned(p, mode, regular=True):
        st = os.lstat(p)
        return (st.st_uid, st.st_gid, stat.S_IMODE(st.st_mode)) == (0, 0, mode) and (stat.S_ISREG(st.st_mode) if regular else True)
    top = tree_copy("inst", "true")
    v, ul = os.path.join(top, "var/lib/mdj-vm"), os.path.join(top, "usr/local")
    def same(a, b): return open(a, "rb").read() == open(b, "rb").read()
    r = install(top)
    case(r.returncode == 0 and owned(v, 0o755, False) and owned(v + "/lock", 0o666) and owned(v + "/who", 0o666) and
         owned(ul + "/lib/mdj-vm/vm_quiet_check.py", 0o644) and owned(ul + "/bin/vm-exclusive", 0o755) and
         same(ul + "/lib/mdj-vm/vm_quiet_check.py", os.path.join(TREE, "tools", "vm_quiet_check.py")) and
         same(ul + "/bin/vm-exclusive", os.path.join(HERE, "vm-exclusive.sh")), "a fresh install: %s %r" % (r.returncode, r.stderr))
    target = os.path.join(t, "users_file")
    with open(target, "w") as f: f.write("mine\n")
    os.chown(v, 1000, 1000); os.chown(v + "/lock", 1000, 1000); os.chmod(v + "/lock", 0o644)
    with open(v + "/lock", "w") as f: f.write("x\n")
    ino = os.stat(v + "/lock").st_ino
    os.remove(v + "/who"); os.symlink(target, v + "/who")
    r = install(top)
    case(r.returncode == 0 and owned(v, 0o755, False) and owned(v + "/lock", 0o666) and os.stat(v + "/lock").st_ino == ino and
         open(v + "/lock").read() == "x\n" and owned(v + "/who", 0o666) and open(target).read() == "mine\n",
         "an earlier install not moved to root's: %s %r" % (r.returncode, r.stderr))
    os.chown(v, 1000, 1000)
    with open(ul + "/lib/mdj-vm/vm_quiet_check.py", "a") as f: f.write("# marker\n")
    a = os.open(v + "/lock", os.O_RDONLY); fcntl.flock(a, fcntl.LOCK_EX | fcntl.LOCK_NB)
    r = install(top)
    os.close(a)
    case(r.returncode == 75 and os.stat(v).st_uid == 1000 and open(ul + "/lib/mdj-vm/vm_quiet_check.py").read().endswith("# marker\n"),
         "install while the lock is held: %s, or something changed" % r.returncode)
    top2 = tree_copy("inst2", "false")
    r = install(top2)
    case(r.returncode == 1 and not os.path.exists(os.path.join(top2, "var/lib/mdj-vm")), "the tests failed and something was installed")
    r = install(top2, user=65534)
    case(r.returncode == 1 and "run it with sudo" in r.stderr, "install.sh as another user than root: not refused")


if __name__ == "__main__": sys.exit(main())
