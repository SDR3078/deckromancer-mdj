#!/usr/bin/env python3
"""vm_quiet_check.py — on the gate VM, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165).

The gate VM also hosts the CDJ-2000NXS2 emulator (tools/gatevm/README.md). The gate's timed and RAM legs need the
machine to themselves. What is enforced:
  - one lock, /var/lib/mdj-vm/lock (flock), held by each side for the whole of its run: by verify.sh from its first
    lines to its end (the descriptor `vm-exclusive gate` hands down, else its own), by the emulator's four entry
    scripts through `vm-exclusive cdj` (ENTRY_LINE below, which tools/gatevm/patch_emulator.sh puts in them), its build
    and its decks as their children as long as nothing between closes descriptor 9. An entry script that another starts
    through a program that does close it (the emulator's Python launcher, its subprocess) goes on when a process it
    descends from holds the lock as cdj (--ancestor-holds, which `vm-exclusive --holds cdj` runs): the lock stays that
    ancestor's, and lasts as long as it does. Whichever side comes second is refused;
  - this check, which verify.sh runs right after taking the lock (exit 75: refused, no leg run) and again as its last
    leg (a FAIL). It refuses
      - where the lock file exists, unless this run holds the lock as the gate: VM_EXCLUSIVE_HELD=gate and one of its
        descriptors is the lock file and holds its flock (the variable alone exempts nothing). The check never takes
        the lock: a run that let it go does not hold it at its end;
      - where /usr/local/lib/mdj-vm exists (the lock is installed) but the lock file does not: misconfigured;
      - when MDJ_VM_EXTRA_LOCK names a lock another holds, or one that cannot be opened. That extra lock is for the leg
        that runs verify.sh itself: it can only add a refusal, never replace or skip the real lock;
      - where the emulator's clone, cdj/cdj-nxs2 in any home folder (/home/* or /root), exists and one of its four entry
        scripts (setup.sh, build.sh, start.sh, scripts/run/rig.sh) does not carry ENTRY_LINE as its line 2, right after
        a shebang, or another of its lines names vm-exclusive, or it is not a regular file (a symbolic link is not
        followed: the check runs as root). That is the test patch_emulator.sh --check runs. A script without the line
        starts the emulator without the lock (a git pull can take it out);
      - while a process of the emulator or its build runs: its program (/proc/PID/exe) or its working folder lies in
        one of the emulator's folders, cdj, qemu-build*, c14gen, build/c6x or .local/share/CDJ-Emulator, in any home
        folder (/home/* or /root). A command that only names them (grep, a pager's or an editor's argument) does not
        count. An idle shell, editor or terminal whose working folder is in one of them does: the emulator's own
        scripts are shells too, so telling them apart by program would let a build through. Leave those folders
        before a gate run and stay out of them during one (the refusal gives their number and names the first four:
        pid, program, folder).
What is only procedure, seen by nothing or only by chance: a program of the emulator started without its entry scripts
(so without the lock) during a gate run, seen only if it still runs at the run's end and its program or working folder
lies in those folders (one run by the emulator's own Python, which is /usr/bin/python3.12, from another folder, or a
system tool started outside them, is never seen); one copied out of the emulator's folders and started from elsewhere,
never seen; a clone of the emulator anywhere but cdj/cdj-nxs2 of a home folder (its entry scripts are not checked);
an entry script started under an ancestor's lock that outlives that ancestor (it runs on unlocked, seen, if at all,
only by the scan for the emulator's programs and folders at a run's start and end); taking an entry script's line
out and putting it back during one gate run (what it started meanwhile is seen only as above);
VM_EXCLUSIVE_HELD set by hand inside the other side's session (never do it: the lock handed down there is then taken for
this side's). A check run by another user than root cannot read the programs and folders of other users' processes, nor
their clones; the gate runs as root.
  usage: vm_quiet_check.py                     the gate's check: exit 0 quiet, 75 refused (the reason on stderr)
         vm_quiet_check.py --processes emulator|gate
                                               vm-exclusive's look at the other side: exit 0 none, 75 some (gate: a
                                               shell, bash, sh or dash, one of whose arguments is verify.sh or
                                               release_run.sh)
         vm_quiet_check.py --entry-line        prints ENTRY_LINE, the line patch_emulator.sh puts (kept only here)
         vm_quiet_check.py --entry-check DIR   patch_emulator.sh --check: a line for each entry script of the clone DIR;
                                               exit 0 when all four carry the line, 1 when not
         vm_quiet_check.py --ancestor-holds cdj
                                               vm-exclusive --holds cdj: exit 0 when VM_EXCLUSIVE_HELD=cdj and the
                                               nearest ancestor holding the lock (its flock, exclusive, through an
                                               open file of its own, as /proc/PID/fdinfo shows it) was started with
                                               VM_EXCLUSIVE_HELD=cdj; else 1
         vm_quiet_check.py --selftest          exit 0 when every case comes out right
         anything else: exit 64
its selftest: 254 cases, counted as they run (253 when not root): the matching of programs and folders, on every
program-and-folder pair the emulator's build started on the gate VM (2026-11-26), its two decks and its run-time
folders, each in /home/* and in /root, and on folders and programs that are not the emulator's; the gate side's
matching; the reading of /proc, on a fake one (a process whose program cannot be read seen by its folder, one whose
folder cannot be read by its program, one with neither, this process's own, and an entry that is not a process left
out); planted processes in a private footprint that no real check sees (one in each folder of that build, the two decks
by their program, the DSP library's, the JIT cache's and the data folders, another user's deck when root, a command that
only names them, a gate run, also with an option before its script); the emulator's entry scripts, on private clones
(passed with all four carrying the line; refused, naming the script: the line missing, on line 3, with a trailing space
or CRLF line ends, the first form left in beside it, plain or with the comment the gate VM's copy had, that commented
form alone, another line naming vm-exclusive, no shebang, a script missing, a directory or a fifo (refused unread, at
once), a symbolic link (to a device, to a patched script: not followed), one over 1 MiB; root's clone, another home's,
the second clone of two, a clone that is a dangling link; also through main()); the lock: held only through a descriptor
that holds it and VM_EXCLUSIVE_HELD=gate (refused: the variable alone, the other side's label, a descriptor of another
file or of the lock another holds, a descriptor of the lock let go, which the check does not take again, a lock that is
a dangling link or cannot be opened; never released), not installed, misconfigured, the extra lock (held, missing, never
instead of the real one), MDJ_VM_LOCK ignored, a development run's environment (MDJ_DEV=1, MDJ_CLEAR, MDJ_REAL) still
looked at; the ancestor test of vm-exclusive --holds cdj, on a fake /proc (the nearest ancestor holding the lock file's
flock exclusive through an open file of its own and started with VM_EXCLUSIVE_HELD=cdj: seen two up, past one that
cannot be read, past names that hold ') S 1 ('; not taken for one: without the caller's label cdj or a lock file, a
shared flock, a POSIX lock, the lock file open but not held, another file's flock, a holder started as the gate, without
the label or with gate first, a gate holder below a cdj one) and live through a Python hop that closes descriptor 9 (a
launcher holding the lock: seen; one with it open while another holds it: not); main()'s exit codes in every mode
(--ancestor-holds cdj 1 with no ancestor holding), also through the command line (a refusal there for the extra lock, or
on the gate VM for its own lock first); verify.sh's own lock block and its reading of the check, on a private lock
(taken exclusive for the whole run and recorded, reused from vm-exclusive gate; refused when held, when handed down by
the other side, when the check refuses or fails); verify.sh's last leg (once in §10, before its verdict: this check, a
FAIL when it refuses) and its leg for the installed copies (a pass when not installed or equal, a FAIL when a copy
differs or is missing), each run through verify.sh's own chk; nothing left running. Not pinned: the real paths,
/var/lib/mdj-vm and /usr/local/lib/mdj-vm, beyond verify.sh naming the same lock (only the gate VM has them;
tools/gatevm/test_gatevm.py, which install.sh and a §0 leg run, holds vm-exclusive.sh and this check to them); the
messages' wording, but for the reasons some cases name; the device in the lock's identity (no file of another device
with the lock's inode number is planted); the ancestor test's limit of 64 ancestors; vm-exclusive.sh, install.sh and
patch_emulator.sh (test_gatevm.py again); as a user, the check seeing other users' processes (no process of another user
can be planted).
Writes nothing (the selftest only in its own temporary folder). Locks: the check never takes the gate VM's lock, and
never lets go of the run's: it opens a fresh descriptor of it, which takes it for an instant only when it is free (the
run then does not hold it). A free extra lock is taken for an instant too."""
import contextlib, errno, fcntl, fnmatch, io, os, posixpath, select, shutil, signal, socket, stat, subprocess, sys
import tempfile, threading

LOCK = "/var/lib/mdj-vm/lock"          # the VM's one lock (tools/gatevm/install.sh)
LIBDIR = "/usr/local/lib/mdj-vm"       # exists where the lock is installed
BASE = "/"                             # the folder the home folders are in (the selftest uses a temporary one)
FOOTPRINT = ("cdj", "qemu-build*", "c14gen", "build/c6x", ".local/share/CDJ-Emulator")   # in /home/* and /root
GATE_SCRIPTS = ("verify.sh", "release_run.sh")
SHELLS = ("bash", "sh", "dash")
# the emulator's side of the lock: the line tools/gatevm/patch_emulator.sh puts in each of the clone's entry scripts as
# line 2 (the patcher takes it from here, --entry-line: this is its one copy). Changing a byte of it means patching the
# clone on the gate VM again. Its closing comment names the patcher's place when the line was made (maint/gatevm/, before
# release A60 moved the lock's tools to tools/gatevm/): kept byte for byte, as the gate VM's patched scripts carry it
ENTRY_LINE = ('/usr/local/bin/vm-exclusive --holds cdj 2>/dev/null || exec /usr/local/bin/vm-exclusive cdj bash "$0" "$@"   '
              '# the gate VM lock: mdj maint/gatevm/patch_emulator.sh')
ENTRY_SCRIPTS = ("setup.sh", "build.sh", "start.sh", "scripts/run/rig.sh")
CLONE = "cdj/cdj-nxs2"                 # the emulator's clone, in /home/* and /root
ENTRY_MAX = 1 << 20                    # an entry script larger than this is refused unread


def in_footprint(path, base=BASE):
    """True when path (absolute, as /proc gives it) is one of FOOTPRINT's folders, or lies below one, in a home folder
    (/home/* or /root) under base. A path /proc marks ' (deleted)' counts as the path."""
    if not path or not path.startswith("/"): return False
    if path.endswith(" (deleted)"): path = path[:-len(" (deleted)")]
    parts = [p for p in posixpath.normpath(path).split("/") if p]
    top = [p for p in posixpath.normpath(base).split("/") if p]
    if parts[:len(top)] != top: return False
    parts = parts[len(top):]
    if parts[:1] == ["root"]: rest = parts[1:]
    elif parts[:1] == ["home"] and len(parts) > 2: rest = parts[2:]
    else: return False
    for folder in FOOTPRINT:
        want = folder.split("/")
        if len(rest) >= len(want) and all(fnmatch.fnmatchcase(r, w) for r, w in zip(rest, want)): return True
    return False


def emulator_process(exe, cwd, base=BASE):
    """True when a process belongs to the emulator or its build: its program or its working folder in the footprint"""
    return in_footprint(exe, base) or in_footprint(cwd, base)


def gate_process(argv, scripts=GATE_SCRIPTS):
    """True when a process is a gate run: a shell (bash, sh or dash, by argv[0]) one of whose arguments is verify.sh or
    release_run.sh, in any folder. A program that only names one (a pager, an editor, grep) is not."""
    return bool(argv) and posixpath.basename(argv[0]) in SHELLS and any(posixpath.basename(a) in scripts for a in argv[1:])


def _link(path):
    try: return os.readlink(path)
    except OSError: return None


def processes(proc="/proc"):
    """(pid, program, working folder, argv) of every process; the program and folder are None where they cannot be
    read (another user's process for a check that is not root, a kernel thread, a process that has just ended): such
    a process is still looked at by what can be read. proc: /proc (the selftest reads a fake one)"""
    for name in os.listdir(proc):
        if not name.isdigit(): continue
        try:
            with open("%s/%s/cmdline" % (proc, name), "rb") as f: argv = [a.decode("utf-8", "replace") for a in f.read().split(b"\0") if a]
        except OSError: argv = []
        yield int(name), _link("%s/%s/exe" % (proc, name)), _link("%s/%s/cwd" % (proc, name)), argv


def scan(side, base=BASE, scripts=GATE_SCRIPTS, proc="/proc"):
    """the processes of one side, 'emulator' or 'gate': one line each, starting with the pid"""
    out = []
    for pid, exe, cwd, argv in processes(proc):
        if emulator_process(exe, cwd, base) if side == "emulator" else gate_process(argv, scripts):
            out.append("%d %s in %s: %s" % (pid, exe or "?", cwd or "?", " ".join(argv)[:100]))
    return out


def entry_problem(path, line=ENTRY_LINE):
    """None when the entry script at path carries the line as its line 2, right after a shebang, and none of its other
    lines names vm-exclusive; else why not. Reads a regular file only, at most ENTRY_MAX bytes, and never waits: a fifo
    or a device is refused unread, and so is a symbolic link (the check runs as root, in a folder its user owns: opening
    a device can do something, as /dev/watchdog's does, and a user cannot make one but can link to one)"""
    try: fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOCTTY | os.O_NOFOLLOW)
    except OSError as e:
        return "a symbolic link (not followed)" if e.errno == errno.ELOOP else "missing or unreadable (%s)" % e.strerror
    try:
        if not stat.S_ISREG(os.fstat(fd).st_mode): return "not a regular file"
        data = b""
        while len(data) <= ENTRY_MAX:
            chunk = os.read(fd, 1 << 16)
            if not chunk: break
            data += chunk
    except OSError as e: return "unreadable (%s)" % e.strerror
    finally: os.close(fd)
    if len(data) > ENTRY_MAX: return "larger than %d bytes" % ENTRY_MAX
    lines = data.split(b"\n")
    if not lines[0].startswith(b"#!"): return "line 1 is not a shebang"
    if len(lines) < 2 or lines[1] != line.encode(): return "line 2 is not the line of tools/gatevm/patch_emulator.sh"
    more = [str(i + 1) for i, l in enumerate(lines) if i != 1 and b"vm-exclusive" in l]
    if more: return "line(s) %s name vm-exclusive too" % ", ".join(more)
    return None


def clones(base=BASE):
    """the emulator's clones: cdj/cdj-nxs2 of /root and of each /home/* under base, wherever anything of that name
    exists (a dangling link included: its scripts are then missing)"""
    homes = [posixpath.join(base, "root")]
    try: homes += [posixpath.join(base, "home", h) for h in sorted(os.listdir(posixpath.join(base, "home")))]
    except OSError: pass
    return [c for c in (posixpath.join(h, CLONE) for h in homes) if os.path.lexists(c)]


def entry_scripts(clone):
    """[(path, None or why it is not patched)] for the four entry scripts of a clone"""
    return [(p, entry_problem(p)) for p in (posixpath.join(clone, s) for s in ENTRY_SCRIPTS)]


def _ppid(pid, proc="/proc"):
    """the parent of pid (proc/PID/stat's field after the command, read past its last ')'), or None"""
    try:
        with open("%s/%d/stat" % (proc, pid)) as f: return int(f.read().rsplit(")", 1)[1].split()[1])
    except (OSError, ValueError, IndexError): return None


def _flock_holder(pid, want, proc="/proc"):
    """True when one of pid's descriptors is the file want (an os.stat result: the same device and inode) and its open
    file holds that file's flock exclusive: proc/PID/fdinfo/N shows a lock taken through that open file only, as a line
    'lock: 1: FLOCK  ADVISORY  WRITE ...' (READ: shared; POSIX: another kind; none: it is open, not held). False when
    none does, None when its descriptors cannot be read (another user's process)"""
    try: fds = os.listdir("%s/%d/fd" % (proc, pid))
    except OSError: return None
    for n in fds:
        try:
            st = os.stat("%s/%d/fd/%s" % (proc, pid, n))
            if (st.st_dev, st.st_ino) != (want.st_dev, want.st_ino): continue
            with open("%s/%d/fdinfo/%s" % (proc, pid, n)) as f: info = f.read().split("\n")
        except OSError: continue
        for l in info:
            w = l.split()
            if len(w) >= 5 and w[0] == "lock:" and w[2] == "FLOCK" and w[4] == "WRITE": return True
    return False


def _started_with(pid, name, value, proc="/proc"):
    """True when pid was started with name=value: the first entry of proc/PID/environ that sets name says so"""
    try:
        with open("%s/%d/environ" % (proc, pid), "rb") as f: entries = f.read().split(b"\0")
    except OSError: return False
    for e in entries:
        if e.startswith(name.encode() + b"="): return e == ("%s=%s" % (name, value)).encode()
    return False


def ancestor_holds(label, env, lock=LOCK, proc="/proc", pid=None):
    """True when VM_EXCLUSIVE_HELD names label and a process this one descends from holds the VM's lock as label: the
    nearest ancestor (its parent, grandparent and so on, at most 64, pid 1 not one) one of whose descriptors is the lock
    file and holds its flock exclusive (_flock_holder), and which was itself started with VM_EXCLUSIVE_HELD=label. An
    ancestor whose descriptors cannot be read is passed over; the nearest holder decides. For one of the emulator's
    entry scripts started by another through a program that closes descriptor 9 (its Python launcher's subprocess):
    the lock stays the ancestor's, and lasts as long as the ancestor and whatever shares its descriptor. Never opens
    the lock file. pid: this process (the selftest gives a fake /proc and a pid in it)"""
    if env.get("VM_EXCLUSIVE_HELD") != label: return False
    try: want = os.stat(lock)
    except OSError: return False
    p = os.getpid() if pid is None else pid
    for _ in range(64):
        p = _ppid(p, proc)
        if p is None or p <= 1: return False
        held = _flock_holder(p, want, proc)
        if held: return _started_with(p, "VM_EXCLUSIVE_HELD", label, proc)
    return False


def holds(label, env, lock=LOCK, fds=None):
    """True when this process holds the VM's lock as `label` (gate or cdj): VM_EXCLUSIVE_HELD says so, and one of its
    descriptors (fds; by default every one it has, as handed down by vm-exclusive or verify.sh) is the lock file and
    holds its flock. The variable alone is not enough. Never takes the lock and never lets it go: a fresh descriptor
    tests it first, and takes it for an instant only when it is free (none of the run's descriptors holds it then);
    when it is held, flock succeeds only on the descriptor that holds it, and changes nothing there. (Should its holder
    let it go between the two, the run's descriptor takes it.)"""
    if env.get("VM_EXCLUSIVE_HELD") != label: return False
    try: want = os.stat(lock)
    except OSError: return False
    try: fresh = os.open(lock, os.O_RDONLY)
    except OSError: return False
    try: fcntl.flock(fresh, fcntl.LOCK_EX | fcntl.LOCK_NB); free = True
    except OSError: free = False
    finally: os.close(fresh)
    if free: return False
    for fd in sorted(int(f) for f in os.listdir("/proc/self/fd")) if fds is None else fds:
        try:
            st = os.fstat(fd)
            if (st.st_dev, st.st_ino) != (want.st_dev, want.st_ino): continue
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return True
        except OSError: continue
    return False


def lock_busy(path):
    """True when another holds the flock of path, or path cannot be opened; when it is free, takes it for an instant"""
    try: fd = os.open(path, os.O_RDONLY)
    except OSError: return True
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return False
    except OSError: return True
    finally: os.close(fd)


def check(env, lock=LOCK, libdir=LIBDIR, base=BASE):
    """None when a gate run may go on, else why not"""
    if os.path.lexists(lock):
        if not holds("gate", env, lock):
            who = ""
            try:
                with open(posixpath.join(posixpath.dirname(lock), "who")) as f: who = f.read().strip()
            except OSError: pass
            return ("this run does not hold the gate VM's lock %s (last taken by: %s): verify.sh takes it itself, and "
                    "refuses while another side holds it or hands it down" % (lock, who or "nobody recorded"))
    elif os.path.lexists(libdir):
        return ("%s exists but %s does not: the lock is installed and its file is missing (misconfigured: run "
                "tools/gatevm/install.sh again)" % (libdir, lock))
    extra = env.get("MDJ_VM_EXTRA_LOCK")
    if extra and lock_busy(extra):
        return "the extra lock %s (MDJ_VM_EXTRA_LOCK) is held by another, or cannot be opened" % extra
    for clone in clones(base):
        bad = ["%s: %s" % (p, why) for p, why in entry_scripts(clone) if why]
        if bad:
            return ("the CDJ emulator's clone %s: %d of its entry scripts would start it without the lock (as their "
                    "owner: sh tools/gatevm/patch_emulator.sh %s, then --check):\n  %s" % (clone, len(bad), clone,
                                                                                         "\n  ".join(bad)))
    busy = scan("emulator", base)
    if busy:
        return ("%d process(es) of the CDJ emulator or its build (program or working folder in its folders):\n  %s"
                % (len(busy), "\n  ".join(busy[:4])))
    return None


def main(args, env, lock=LOCK, libdir=LIBDIR, base=BASE, scripts=GATE_SCRIPTS):
    if args == ["--selftest"]: return selftest()
    if len(args) == 2 and args[0] == "--processes" and args[1] in ("emulator", "gate"):
        busy = scan(args[1], base, scripts)
        if not busy: return 0
        print("vm_quiet_check: the %s side is running:\n  %s" % (args[1], "\n  ".join(busy[:4])), file=sys.stderr)
        return 75
    if args == ["--entry-line"]:
        print(ENTRY_LINE)
        return 0
    if len(args) == 2 and args[0] == "--entry-check":
        found = entry_scripts(args[1])
        for p, why in found: print("NOT patched: %s: %s" % (p, why) if why else "patched: " + p)
        return 1 if any(why for p, why in found) else 0
    if args == ["--ancestor-holds", "cdj"]:
        return 0 if ancestor_holds("cdj", env, lock) else 1
    if args:
        print("usage: vm_quiet_check.py [--processes emulator|gate | --entry-line | --entry-check DIR | "
              "--ancestor-holds cdj | --selftest]", file=sys.stderr)
        return 64
    why = check(env, lock, libdir, base)
    if why is None: return 0
    print("vm_quiet_check: REFUSED (DECISIONS Q165): " + why, file=sys.stderr)
    return 75


# ---------------------------------------------------------------------------------------------------------------------
# The selftest's tables. ~ is a home folder: each row is checked with ~ as a user's folder in /home and as /root.
# (program, working folder, the emulator's?). First every pair of program and working folder the emulator's build
# started on the gate VM (2026-11-26, recorded once a second; None: could not be read, as for a process that had ended);
# the two in ~ itself are the recording loop and its sleep.
BUILD = [
    (None, None, False),
    (None, "~/qemu-build-eb", True),
    ("/usr/bin/bash", "~", False),
    ("/usr/bin/bash", "~/cdj/cdj-nxs2", True),
    ("/usr/bin/bash", "~/qemu-build", True),
    ("/usr/bin/bash", "~/qemu-build-eb", True),
    ("/usr/bin/dash", "~/qemu-build", True),
    ("/usr/bin/dash", "~/qemu-build-eb", True),
    ("/usr/bin/git", "~/cdj/cdj-nxs2", True),
    ("/usr/bin/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/berkeley-softfloat-3", True),
    ("/usr/bin/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/berkeley-testfloat-3", True),
    ("/usr/bin/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/dtc", True),
    ("/usr/bin/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/keycodemapdb", True),
    ("/usr/bin/make", "~/cdj/cdj-nxs2/hw/cdj/c6x", True),
    ("/usr/bin/ninja", "~/qemu-build", True),
    ("/usr/bin/ninja", "~/qemu-build-eb", True),
    ("/usr/bin/python3.12", "~/cdj/cdj-nxs2/qemu-src/python", True),
    ("/usr/bin/python3.12", "~/qemu-build", True),
    ("/usr/bin/python3.12", "~/qemu-build-eb", True),
    ("/usr/bin/sleep", "~", False),
    ("/usr/bin/x86_64-linux-gnu-ar", "~/qemu-build-eb", True),
    ("/usr/bin/x86_64-linux-gnu-as", "~/qemu-build", True),
    ("/usr/bin/x86_64-linux-gnu-as", "~/qemu-build-eb", True),
    ("/usr/bin/x86_64-linux-gnu-g++-13", "~/qemu-build-eb/meson-private/tmpwgcm1bjd", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/cdj/cdj-nxs2/hw/cdj/c6x", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build-eb", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build-eb/meson-private/tmpmqh9vwsz", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build-eb/meson-private/tmpraipk6jp", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build-eb/meson-private/tmpz57dwn_i", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build/meson-private/tmp50nomdaz", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build/meson-private/tmpew1ijrv4", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build/meson-private/tmphrnmkcd7", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/qemu-build/meson-private/tmpkwjahhmx", True),
    ("/usr/bin/x86_64-linux-gnu-ld.bfd", "~/qemu-build-eb/meson-private/tmpraipk6jp", True),
    ("/usr/bin/x86_64-linux-gnu-ld.bfd", "~/qemu-build-eb/meson-private/tmpz57dwn_i", True),
    ("/usr/bin/x86_64-linux-gnu-ld.bfd", "~/qemu-build/meson-private/tmphrnmkcd7", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/cdj/cdj-nxs2/hw/cdj/c6x", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/qemu-build", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/qemu-build-eb", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/qemu-build-eb/meson-private/tmpmqh9vwsz", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/qemu-build/meson-private/tmp50nomdaz", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/qemu-build/meson-private/tmpkwjahhmx", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/collect2", "~/qemu-build-eb/meson-private/tmpraipk6jp", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/collect2", "~/qemu-build-eb/meson-private/tmpz57dwn_i", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/collect2", "~/qemu-build/meson-private/tmphrnmkcd7", True),
    ("/usr/lib/git-core/git", "~/cdj/cdj-nxs2", True),
    ("/usr/lib/git-core/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/berkeley-softfloat-3", True),
    ("/usr/lib/git-core/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/berkeley-testfloat-3", True),
    ("/usr/lib/git-core/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/dtc", True),
    ("/usr/lib/git-core/git", "~/cdj/cdj-nxs2/qemu-src/subprojects/keycodemapdb", True),
    ("/usr/lib/git-core/git-remote-http", "~/cdj/cdj-nxs2", True),
    ("/usr/lib/git-core/git-remote-http", "~/cdj/cdj-nxs2/qemu-src/subprojects/berkeley-softfloat-3", True),
    ("/usr/lib/git-core/git-remote-http", "~/cdj/cdj-nxs2/qemu-src/subprojects/berkeley-testfloat-3", True),
    ("/usr/lib/git-core/git-remote-http", "~/cdj/cdj-nxs2/qemu-src/subprojects/dtc", True),
    ("/usr/lib/git-core/git-remote-http", "~/cdj/cdj-nxs2/qemu-src/subprojects/keycodemapdb", True),
]
# its run (not recorded yet: the firmware is not given): the two decks by their program, wherever they run, a deck
# rebuilt under it, the folders it runs in, and folders and programs that are not the emulator's
RUN = [
    ("~/qemu-build/qemu-system-sh4", "/", True),
    ("~/qemu-build-eb/qemu-system-sh4eb", "/", True),
    ("~/qemu-build/qemu-system-sh4", "~/cdj/cdj-nxs2", True),
    ("~/qemu-build-eb/qemu-system-sh4eb (deleted)", "/tmp", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/c14gen", True),
    ("/usr/libexec/gcc/x86_64-linux-gnu/13/cc1", "~/c14gen/sub", True),
    ("/usr/bin/x86_64-linux-gnu-gcc-13", "~/build/c6x", True),
    ("/usr/bin/make", "~/build/c6x/obj", True),
    ("/usr/bin/bash", "~/cdj", True),
    ("/usr/bin/bash", "~/cdj (deleted)", True),
    ("/usr/bin/bash", "~/cdj/firmware", True),
    ("/usr/bin/bash", "~/cdj/cdj-nxs2/data", True),
    ("/usr/bin/bash", "~/cdj/cdj-nxs2/scripts/run", True),
    ("/usr/bin/bash", "~/.local/share/CDJ-Emulator", True),
    ("/usr/bin/vim.basic", "~/cdj/cdj-nxs2", True),              # an editor working there counts (the docstring)
    ("/usr/bin/vim.basic", "~/mdj-firmware/mdj", False),
    ("/usr/bin/less", "~", False),
    ("/usr/bin/qemu-system-sh4", "/", False),                    # a distribution's qemu: not the emulator's build
    ("/usr/bin/bash", "~/cdjx", False),
    ("/usr/bin/bash", "~/Cdj", False),
    ("/usr/bin/bash", "~/x/cdj", False),
    ("/usr/bin/bash", "~/c14genx", False),
    ("/usr/bin/bash", "~/qemu", False),
    ("/usr/bin/bash", "~/qemu-buil", False),
    ("/usr/bin/bash", "~/build", False),
    ("/usr/bin/bash", "~/build/c6", False),
    ("/usr/bin/bash", "~/build/arm", False),
    ("/usr/bin/bash", "~/.local/share", False),
    ("/usr/bin/bash", "~/.local/share/CDJ-Emulator2", False),
    ("/usr/bin/bash", "/tmp/cdj", False),
    ("/usr/bin/bash", "/srv/qemu-build", False),
    ("/usr/bin/bash", "/opt/cdj/cdj-nxs2", False),
    ("/usr/bin/bash", "/home", False),
    ("/usr/bin/bash", posixpath.join("/home", "cdj"), False),    # a home folder named cdj is not ~/cdj
    ("/usr/bin/bash", posixpath.join("/home", "root", "cdj"), True),   # a home folder named root is a home folder
    ("/usr/bin/bash", "cdj/cdj-nxs2", False),                    # not absolute
    ("", "", False),
]
# (path, base, in the footprint?): a private base sees only its own folders, and the real base never sees them
BASES = [
    (posixpath.join("/tmp/vmq-x", "home", "dj", "cdj"), "/tmp/vmq-x", True),
    ("/tmp/vmq-x/root/c14gen", "/tmp/vmq-x", True),
    (posixpath.join("/tmp/vmq-xy", "home", "dj", "cdj"), "/tmp/vmq-x", False),
    (posixpath.join("/tmp/vmq-x", "home", "dj", "cdj"), "/", False),
    (posixpath.join("/home", "dj", "cdj"), "/tmp/vmq-x", False),
]
# (argv, a gate run?)
GATE = [
    (["bash", "./verify.sh", "STOCK.gci", "export.pdb", "ANLZ.EXT", "ANLZ.DAT"], True),
    (["/usr/bin/bash", "/srv/mdj/verify.sh"], True),
    (["bash", "-x", "./verify.sh"], True),
    (["bash", "-o", "pipefail", "verify.sh"], True),
    (["/bin/sh", "release/release_run.sh", "16", "/w"], True),
    (["bash", "/x/release/release_run.sh", "17"], True),
    (["dash", "verify.sh"], True),
    (["sh", "/usr/local/bin/vm-exclusive", "gate", "release/release_run.sh", "17"], True),
    (["sh", "/usr/local/bin/vm-exclusive", "cdj", "bash", "start.sh"], False),
    (["less", "release/release_run.sh"], False),
    (["vim", "verify.sh"], False),
    (["grep", "-n", "flock", "verify.sh"], False),
    (["python3", "-I", "tools/vm_quiet_check.py"], False),
    (["sudo", "release/release_run.sh", "16"], False),
    (["bash", "-c", "cd /x && ./verify.sh a b c d > LOG 2>&1"], False),
    (["bash", "./verify.sh.orig"], False),
    (["bash", "./myverify.sh"], False),
    (["-bash"], False),
    (["bash"], False),
    ([], False),
]


def _stop(p):
    try: os.killpg(p.pid, signal.SIGKILL)
    except OSError: pass
    p.wait()
    for f in (p.stdin, p.stdout):
        if f: f.close()


def selftest():
    """the cases the docstring lists, counted as they run; prints each one that came out wrong, then the count"""
    n, wrong, plants = [0], [], []
    def case(ok, what):
        n[0] += 1
        if not ok: wrong.append(what)
    here = os.path.dirname(os.path.abspath(__file__))
    def own_folder():                           # the gate checks that a run leaves its tree as it found it (CHECK3)
        out = []
        for sub in ("", "__pycache__"):
            f = os.path.join(here, sub)
            if os.path.isdir(f): out += [(sub, e, os.stat(os.path.join(f, e)).st_mtime_ns) for e in sorted(os.listdir(f))]
        return out
    before = own_folder()
    d = os.path.realpath(tempfile.mkdtemp(prefix="vmq-"))
    try:
        os.chmod(d, 0o755)                      # another user's planted deck runs from here
        with contextlib.redirect_stderr(io.StringIO()): _cases(d, case, plants)   # main()'s own messages
    except Exception as e:                      # the count then falls short as well
        wrong.append("the selftest stopped: %r" % e)
    finally:
        for p in plants: _stop(p)
        left = scan("emulator", d) + scan("gate", d, (os.path.basename(d) + "-verify.sh",))
        shutil.rmtree(d, ignore_errors=True)
    case(not left, "planted processes left running: %s" % left)
    if own_folder() != before:                  # not a counted case: a WRONG line fails the leg's whole-output comparison
        wrong.append("the selftest changed its own folder %s (bytecode written into the gate's tree?)" % here)
    for w in wrong: print("vm_quiet_check selftest: WRONG: " + w)
    if wrong:
        print("vm_quiet_check selftest: %d of %d cases wrong" % (len(wrong), n[0]))
        return 1
    print("vm_quiet_check selftest: %d cases right%s" % (n[0], "" if os.getuid() == 0 else
          " (not root: no process of another user can be planted)"))
    return 0


def _timed(fn, secs=10):
    """fn(), or '(still waiting after N s)' when it does not return in time (it then goes on in a daemon thread)"""
    box = []
    t = threading.Thread(target=lambda: box.append(fn()), daemon=True)
    t.start(); t.join(secs)
    return box[0] if box else "(still waiting after %d s)" % secs


def _cases(d, case, plants):
    homes = (posixpath.join("/home", "dj"), "/root")
    def tilde(p, h): return p if not p or not p.startswith("~") else h + p[1:]
    sleep, tag, absent = shutil.which("sleep"), os.path.basename(d) + "-verify.sh", os.path.join(d, "absent")

    # 1. the matching, pure: a table of real paths
    for exe, cwd, want in BUILD + RUN:
        got = [emulator_process(tilde(exe, h), tilde(cwd, h)) for h in homes]
        case(got == [want, want], "program %s in %s: %s, not %s" % (exe, cwd, got, want))
    for path, base, want in BASES:
        case(in_footprint(path, base) == want, "%s under %s: not %s" % (path, base, want))
    for argv, want in GATE:
        case(gate_process(argv) == want, "argv %s: not %s" % (argv, want))

    # 2. the reading of /proc, on a fake one under d: what cannot be read is None, and the rest is still looked at
    fake = os.path.join(d, "fakeproc")
    def proc_entry(pid, argv=None, exe=None, cwd=None):
        p = os.path.join(fake, pid); os.makedirs(p)
        if argv is not None:
            with open(os.path.join(p, "cmdline"), "wb") as f: f.write(b"".join(a.encode() + b"\0" for a in argv))
        if exe: os.symlink(exe, os.path.join(p, "exe"))
        if cwd: os.symlink(cwd, os.path.join(p, "cwd"))
    eb, qb = os.path.join(d, "home", "dj", "qemu-build-eb"), os.path.join(d, "home", "dj", "qemu-build")
    proc_entry("101", ["cc1", "-quiet"], None, eb)                    # its program unreadable: seen by its folder
    proc_entry("102", ["qemu-system-sh4"], qb + "/qemu-system-sh4")   # its folder unreadable: seen by its program
    proc_entry("103")                                                 # nothing readable
    proc_entry("104", ["bash", "-x", "./" + tag])                     # a gate run, by its arguments alone
    proc_entry("105", ["bash"], "/usr/bin/bash", "/tmp")
    proc_entry("self", ["bash"], qb + "/qemu-system-sh4", eb)         # not a process
    me_pid = os.getpid()
    proc_entry(str(me_pid), ["python3"], "/usr/bin/python3", eb)       # no pid is passed over, this process's own neither
    got = sorted(processes(fake))
    case(got == sorted([(101, None, eb, ["cc1", "-quiet"]), (102, qb + "/qemu-system-sh4", None, ["qemu-system-sh4"]),
                        (103, None, None, []), (104, None, None, ["bash", "-x", "./" + tag]),
                        (105, "/usr/bin/bash", "/tmp", ["bash"]), (me_pid, "/usr/bin/python3", eb, ["python3"])]),
         "a fake /proc read wrongly: %s" % got)
    got = sorted(scan("emulator", d, (tag,), fake))
    case(got == sorted(["101 ? in %s: cc1 -quiet" % eb, "102 %s/qemu-system-sh4 in ?: qemu-system-sh4" % qb,
                        "%d /usr/bin/python3 in %s: python3" % (me_pid, eb)]),
         "a fake /proc, the emulator's side (a program or a folder that cannot be read, this process's own pid): %s" % got)
    case(scan("gate", d, (tag,), fake) == ["104 ? in ?: bash -x ./" + tag], "a fake /proc, the gate side")

    # 3. planted processes, in a private footprint under d (no real check looks there) and under a private gate script
    def mk(*p):
        path = os.path.join(d, *p); os.makedirs(path, exist_ok=True); return path
    def plant(argv, cwd=d, user=None, stdin=False):
        kw = dict(cwd=cwd, stdin=subprocess.PIPE if stdin else subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                  stderr=subprocess.DEVNULL, start_new_session=True)
        if user is not None: kw.update(user=user, group=user, extra_groups=[])
        p = subprocess.Popen(argv, **kw); plants.append(p); return p
    def seen(side, p, base=d, scripts=None):
        return any(l.startswith("%d " % p.pid) for l in scan(side, base, scripts or (tag,)))
    decks = []
    for name, home in (("qemu-system-sh4", ("home", "dj", "qemu-build")), ("qemu-system-sh4eb", ("root", "qemu-build-eb"))):
        decks.append(os.path.join(mk(*home), name)); shutil.copy2(sleep, decks[-1])
    case(scan("emulator", d) == [] and scan("gate", d, (tag,)) == [], "the quiet machine: something seen")
    for deck in decks:
        p = plant([deck, "60"])
        case(seen("emulator", p), "the deck %s was not seen by its program" % deck)
        case(not seen("emulator", p, "/"), "a real check saw the selftest's deck %s" % deck)
        _stop(p)
    folders = sorted({c for e, c, w in BUILD if c} | {"~/c14gen", "~/build/c6x", "~/cdj/firmware", "~/cdj/cdj-nxs2/data",
                                                     "~/.local/share/CDJ-Emulator"})
    ps = [(c, plant([sleep, "60"], cwd=mk(*tilde(c, "home/dj").split("/")))) for c in folders]
    ps.append(("root's ~/c14gen", plant([sleep, "60"], cwd=mk("root", "c14gen"))))
    busy = scan("emulator", d)
    for c, p in ps:
        case(any(l.startswith("%d " % p.pid) for l in busy) == (c != "~"), "a process working in %s: wrong" % c)
        _stop(p)
    p = plant([sys.executable, "-c", "import sys; sys.stdin.read()", mk("home", "dj", "cdj", "cdj-nxs2"),
               decks[0], "qemu-system-sh4", os.path.join(d, tag)], stdin=True)
    case(not seen("emulator", p) and not seen("gate", p), "a command that only names the emulator or a gate run was seen")
    _stop(p)
    if os.getuid() == 0:
        p = plant([decks[0], "60"], user=65534)
        case(seen("emulator", p), "another user's deck was not seen")
        _stop(p)
    script = os.path.join(d, tag)
    with open(script, "w") as f: f.write("read x\n")
    for argv in (["sh", script], ["bash", "-x", script]):
        p = plant(argv, stdin=True)
        case(seen("gate", p) and not seen("gate", p, scripts=GATE_SCRIPTS), "the gate run %s: not seen, or seen by a "
             "real check" % argv)
        _stop(p)

    # 4. the emulator's entry scripts, on private clones under d (no real check looks there; the one above, made by the
    # plants, gets its four scripts here and keeps them patched for the cases after): each refusal names the script
    clone = mk("home", "dj", "cdj", "cdj-nxs2")
    head, rest = "#!/usr/bin/env bash\n", "# SPDX-License-Identifier: GPL-2.0-or-later\necho body\n"
    first = '[ "${VM_EXCLUSIVE_HELD:-}" = cdj ] || exec vm-exclusive cdj bash "$0" "$@"'
    on_vm = first + "   # gate VM: never beside a gate run (mdj DECISIONS Q165)"    # the gate VM's own hand-made copy
    def put(c, s, text=None):
        """replace the script s of the clone c by text (None: take it away)"""
        p = os.path.join(c, s)
        if os.path.isdir(p) and not os.path.islink(p): os.rmdir(p)
        elif os.path.lexists(p): os.remove(p)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        if text is not None:
            with open(p, "w", newline="") as f: f.write(text)
        return p
    def patch_all(c):
        for s in ENTRY_SCRIPTS: put(c, s, head + ENTRY_LINE + "\n" + rest)
    def entry_why(): return check({}, absent, absent, d) or ""
    def refused_for(p, reason):
        why = entry_why()
        return why.startswith("the CDJ emulator's clone ") and "\n  %s: %s" % (p, reason) in why
    patch_all(clone)
    case(check({}, absent, absent, d) is None, "a clone whose four entry scripts carry the line: refused")
    not_line, also = "line 2 is not the line of tools/gatevm/patch_emulator.sh", "name vm-exclusive too"
    for s, text, what, reason in (
            ("start.sh", head + rest, "the line missing (as a git pull leaves it)", not_line),
            ("start.sh", head + "\n" + ENTRY_LINE + "\n" + rest, "the line on line 3", not_line),
            ("build.sh", head + ENTRY_LINE + " \n" + rest, "the line with a trailing space", not_line),
            ("build.sh", (head + ENTRY_LINE + "\n" + rest).replace("\n", "\r\n"), "CRLF line ends", not_line),
            ("setup.sh", head + ENTRY_LINE + "\n" + first + "\n" + rest, "the first form left in beside the line",
             "line(s) 3 " + also),
            ("scripts/run/rig.sh", head + ENTRY_LINE + "\n" + on_vm + "\n" + rest,
             "the gate VM's commented first form left in beside the line (as its failed patch left it)", "line(s) 3 " + also),
            ("scripts/run/rig.sh", head + on_vm + "\n" + rest, "the gate VM's commented first form alone", not_line),
            ("setup.sh", head + ENTRY_LINE + "\n" + rest + "# see vm-exclusive\n", "another line naming vm-exclusive",
             "line(s) 5 " + also),
            ("start.sh", "echo first\n" + ENTRY_LINE + "\n" + rest, "no shebang", "line 1 is not a shebang"),
            ("build.sh", None, "a script missing", "missing or unreadable"),
            ("start.sh", head + ENTRY_LINE + "\n" + "#" * (1 << 20) + "\n", "a script over 1 MiB", "larger than")):
        patch_all(clone)
        p = put(clone, s, text)
        case(refused_for(p, reason), "an entry script, %s: not refused for it, or not named: %s" % (what, entry_why()))
    for s, make, what, reason in (("build.sh", os.mkdir, "a directory", "not a regular file"),
                                  ("start.sh", os.mkfifo, "a fifo", "not a regular file"),
                                  ("setup.sh", lambda p: os.symlink("/dev/null", p), "a link to a device", "a symbolic link"),
                                  ("setup.sh", lambda p: os.symlink(os.path.join(clone, "build.sh"), p),
                                   "a link to a patched script", "a symbolic link")):
        patch_all(clone)
        p = put(clone, s)
        make(p)
        got = _timed(entry_why)
        case("\n  %s: %s" % (p, reason) in got, "an entry script that is %s: not refused unread at once: %s" % (what, got))
    patch_all(clone)
    rootc = mk("root", "cdj", "cdj-nxs2"); patch_all(rootc); put(rootc, "start.sh", head + rest)
    case(refused_for(os.path.join(rootc, "start.sh"), not_line), "root's clone, start.sh without the line: not refused")
    patch_all(rootc); put(clone, "start.sh", head + rest)
    case(refused_for(os.path.join(clone, "start.sh"), not_line), "root's clone patched, the home's start.sh without the "
         "line: not refused (only the first clone looked at)")
    patch_all(clone)
    shutil.rmtree(os.path.join(d, "root", "cdj"))
    mk("home", "ann", "cdj", "cdj-nxs2")
    case(refused_for(os.path.join(d, "home", "ann", "cdj", "cdj-nxs2", "setup.sh"), "missing"),
         "another home's clone, its scripts missing: not refused")
    shutil.rmtree(os.path.join(d, "home", "ann"))
    os.symlink(absent, os.path.join(mk("home", "bob", "cdj"), "cdj-nxs2"))
    case(refused_for(os.path.join(d, "home", "bob", "cdj", "cdj-nxs2", "build.sh"), "missing"),
         "a clone that is a dangling link: not refused")
    shutil.rmtree(os.path.join(d, "home", "bob"))
    put(clone, "start.sh", head + rest)
    case(main([], {}, absent, absent, d) == 75, "main, an entry script without the line: not 75")
    patch_all(clone)
    case(check({}, absent, absent, d) is None, "the clone patched again: refused")

    # 5. the lock, on a private lock file; each refusal for its own reason
    var, lib = mk("var"), os.path.join(d, "lib")
    lock, who, other = os.path.join(var, "lock"), os.path.join(var, "who"), os.path.join(d, "other")
    gate, cdj = {"VM_EXCLUSIVE_HELD": "gate"}, {"VM_EXCLUSIVE_HELD": "cdj"}
    def why(env, lk=lock, lb=lib): return check(env, lk, lb, d) or ""
    held, extra = "does not hold the gate VM's lock", "(MDJ_VM_EXTRA_LOCK) is held by another"
    case(check({}, lock, lib, d) is None, "not installed: refused")
    os.mkdir(lib)
    case("misconfigured" in why({}), "installed, the lock file missing: not refused")
    for f, text in ((lock, ""), (who, "cdj: start.sh (pid 1)\n"), (other, "")):
        with open(f, "w") as fh: fh.write(text)
    case(held in why({}) and "cdj: start.sh" in why({}), "the lock not held by this run: not refused, or no holder")
    open(who, "w").close()                      # who empty: the lock is still tested
    case(held in why(gate), "VM_EXCLUSIVE_HELD=gate alone: not refused")
    dangling = os.path.join(var, "dangling"); os.symlink(absent, dangling)
    case(held in why(gate, dangling), "a lock that is a dangling link: not refused")
    sk = socket.socket(socket.AF_UNIX); sk.bind(os.path.join(var, "sock"))
    case(held in why(gate, os.path.join(var, "sock")), "a lock that cannot be opened (a socket): not refused")
    sk.close()
    a = os.open(lock, os.O_RDONLY); fcntl.flock(a, fcntl.LOCK_EX | fcntl.LOCK_NB)
    case(holds("gate", gate, lock, [a]) and check(gate, lock, lib, d) is None, "held through a descriptor as gate: refused")
    case(not holds("gate", cdj, lock, [a]) and held in why(cdj), "held as cdj: taken for the gate's")
    case(lock_busy(lock), "the check released the run's lock")
    p = plant([decks[0], "60"])
    case("process(es) of the CDJ emulator" in why(gate), "held as gate, a deck running: not refused (the lock skipped the scan)")
    dev = dict(gate, MDJ_DEV="1", MDJ_CLEAR="player", MDJ_REAL=d)
    case("process(es) of the CDJ emulator" in why(dev) and main([], dev, lock, lib, d) == 75,
         "a development run's environment (MDJ_DEV=1, MDJ_CLEAR, MDJ_REAL), a deck running: not refused")
    _stop(p)
    b = os.open(lock, os.O_RDONLY)
    case(not holds("gate", gate, lock, [b]), "a descriptor of the lock that another holds: taken for held")
    c = os.open(other, os.O_RDONLY)             # the lock held (by a), this run's descriptor another file's
    case(not holds("gate", gate, lock, [c]), "a descriptor of another file: taken for the lock")
    os.close(a); os.close(b); os.close(c)
    e = os.open(lock, os.O_RDONLY)              # the run's descriptor of a lock it let go (flock -u): free now
    case(not holds("gate", gate, lock, [e]) and held in why(gate) and not lock_busy(lock),
         "a descriptor of the lock let go: taken for held, or the lock taken again by the check")
    os.close(e)
    xlock = os.path.join(d, "xlock")
    with open(xlock, "w"): pass
    x = os.open(xlock, os.O_RDONLY); fcntl.flock(x, fcntl.LOCK_EX | fcntl.LOCK_NB)
    case(extra in why({"MDJ_VM_EXTRA_LOCK": xlock}, absent, absent), "the extra lock held: not refused")
    case(extra in why({"MDJ_VM_EXTRA_LOCK": absent}, absent, absent), "the extra lock missing: not refused")
    case(check({"MDJ_VM_LOCK": xlock}, absent, absent, d) is None, "MDJ_VM_LOCK redirected the lock test")
    os.close(x)
    case(check({"MDJ_VM_EXTRA_LOCK": xlock}, absent, absent, d) is None, "the extra lock free: refused")
    case(held in why(dict(gate, MDJ_VM_EXTRA_LOCK=xlock)), "the extra lock replaced the real one")

    # 6. the ancestor test (vm-exclusive --holds cdj in an entry script that a program closing descriptor 9 started), on
    # a fake /proc whose descriptors point at the private lock or another file, then live through a real Python hop
    W = "lock:\t1: FLOCK  ADVISORY  WRITE 0 fc:13:5 0 EOF\n"
    def fake(pid, ppid, fds=(), env=None, comm="sh"):
        """a process of the fake /proc: fds (None: unreadable) are (n, what it points at, its fdinfo's lock line)"""
        p = mk("fakeproc2", str(pid))
        with open(os.path.join(p, "stat"), "w") as f: f.write("%d (%s) S %d 1 1 0 -1\n" % (pid, comm, ppid))
        if fds is not None:
            for sub in ("fd", "fdinfo"): os.mkdir(os.path.join(p, sub))
            for n, target, info in fds:
                os.symlink(target, os.path.join(p, "fd", str(n)))
                with open(os.path.join(p, "fdinfo", str(n)), "w") as f: f.write("pos:\t0\nflags:\t0100000\n" + info)
        if env is not None:
            with open(os.path.join(p, "environ"), "wb") as f: f.write(b"".join(e.encode() + b"\0" for e in env))
    fp, as_cdj = os.path.join(d, "fakeproc2"), ["PATH=/usr/bin", "VM_EXCLUSIVE_HELD=cdj"]
    def anc(start, env=cdj, lk=lock): return ancestor_holds("cdj", env, lk, fp, start)
    fake(100, 101); fake(101, 102, fds=[(0, "/dev/null", "")]); fake(102, 1, fds=[(3, other, ""), (9, lock, W)], env=as_cdj)
    case(anc(100), "an ancestor two up holding the lock, started as cdj: not seen")
    case(not anc(100, gate) and not anc(100, {}), "the ancestor test without the caller's label cdj: taken for held")
    case(not anc(100, lk=absent), "the ancestor test without a lock file: taken for held")
    for k, info, env, what in ((200, W.replace("WRITE", "READ "), as_cdj, "a shared flock"),
                               (300, W.replace("FLOCK ", "POSIX "), as_cdj, "a POSIX lock"),
                               (400, "", as_cdj, "the lock file open, not holding it"),
                               (500, W, ["VM_EXCLUSIVE_HELD=gate"], "the lock, started as the gate"),
                               (600, W, ["PATH=/usr/bin"], "the lock, started without the label"),
                               (700, W, ["VM_EXCLUSIVE_HELD=gate", "VM_EXCLUSIVE_HELD=cdj"], "the lock, started with gate first")):
        fake(k, k + 1); fake(k + 1, 1, fds=[(9, lock, info)], env=env)
        case(not anc(k), "an ancestor with %s: taken for the holder" % what)
    fake(800, 801); fake(801, 1, fds=[(9, other, W)], env=as_cdj)
    case(not anc(800), "an ancestor holding another file's flock: taken for the lock's")
    fake(900, 901, comm="x) S 1 (y"); fake(901, 902, comm="a b) R 1"); fake(902, 1, fds=[(9, lock, W)], env=as_cdj)
    case(anc(900), "ancestors whose names hold ') S 1 (': their parents misread")
    fake(1000, 1001); fake(1001, 1002, fds=None); fake(1002, 1, fds=[(9, lock, W)], env=as_cdj)
    case(anc(1000), "an ancestor whose descriptors cannot be read: the holder above it not seen")
    fake(1100, 1101); fake(1101, 1102, fds=[(9, lock, W)], env=["VM_EXCLUSIVE_HELD=gate"])
    fake(1102, 1, fds=[(9, lock, W)], env=as_cdj)
    case(not anc(1100), "a holder started as the gate below one started as cdj: the higher one decided")
    ask = ("import importlib.util, os, sys; s = importlib.util.spec_from_file_location('vmq', sys.argv[1]); "
           "m = importlib.util.module_from_spec(s); s.loader.exec_module(m); "
           "print(m.ancestor_holds('cdj', os.environ, sys.argv[2]))")
    hop = "import subprocess, sys; sys.exit(subprocess.run(sys.argv[1:]).returncode)"   # closes descriptor 9
    def live(take):
        """a shell started with VM_EXCLUSIVE_HELD=cdj opens the private lock on 9 (and takes it), then becomes a Python
        launcher whose subprocess asks: its answer"""
        r = subprocess.run(["sh", "-c", 'exec 9<"$0" && %s exec "$@"' % ("flock -n 9 &&" if take else ""), lock,
                            sys.executable, "-I", "-B", "-c", hop, sys.executable, "-I", "-B", "-c", ask, os.path.abspath(__file__),
                            lock], env=dict(PATH=os.environ.get("PATH", "/usr/bin:/bin"), VM_EXCLUSIVE_HELD="cdj"),
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
        return r.stdout.strip()
    got = live(True)
    case(got == "True", "live: a launcher holding the lock as cdj, through a Python hop: %s" % got)
    p = subprocess.Popen(["sh", "-c", 'exec 9<"$0" && flock -n 9 && echo ready && exec sleep 60', lock], cwd=d,
                         stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                         start_new_session=True)
    plants.append(p)
    ready = select.select([p.stdout], [], [], 30)[0] and p.stdout.readline().strip() == "ready"
    got = live(False)
    case(ready and lock_busy(lock) and got == "False", "live: a launcher with the lock open while another holds it: %s"
         % got)
    _stop(p)

    # 7. main()'s exit codes in every mode, and through the command line
    case(main([], {}, absent, absent, d) == 0, "main: quiet, not 0")
    case(main([], {"MDJ_VM_EXTRA_LOCK": absent}, absent, absent, d) == 75, "main: refused, not 75")
    for side, argv in (("emulator", [decks[1], "60"]), ("gate", ["sh", script])):
        case(main(["--processes", side], {}, absent, absent, d, (tag,)) == 0, "main --processes %s: none, not 0" % side)
        p = plant(argv, stdin=True)
        case(main(["--processes", side], {}, absent, absent, d, (tag,)) == 75, "main --processes %s: some, not 75" % side)
        _stop(p)
    def printed(args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out): rc = main(args, {}, absent, absent, d)
        return rc, out.getvalue()
    case(printed(["--entry-line"]) == (0, ENTRY_LINE + "\n"), "main --entry-line: not the line, or not 0")
    case(main(["--ancestor-holds", "cdj"], cdj, lock, lib, d) == 1, "main --ancestor-holds cdj, no ancestor holding: not 1")
    lines4 = ["patched: " + os.path.join(clone, s) for s in ENTRY_SCRIPTS]
    case(printed(["--entry-check", clone]) == (0, "\n".join(lines4) + "\n"), "main --entry-check, the clone patched: not 0")
    put(clone, "start.sh", head + rest)
    lines4[2] = "NOT patched: %s: %s" % (os.path.join(clone, "start.sh"), not_line)
    case(printed(["--entry-check", clone]) == (1, "\n".join(lines4) + "\n"), "main --entry-check, start.sh without the "
         "line: not 1, or not named")
    patch_all(clone)
    for args in (["--processes"], ["--processes", "cdj"], ["--processes", "gate", "x"], ["--bogus"], ["--selftest", "x"],
                 ["--entry-line", "x"], ["--entry-check"], ["--entry-check", clone, "x"], ["--ancestor-holds"],
                 ["--ancestor-holds", "gate"], ["--ancestor-holds", "cdj", "x"]):
        case(main(args, {}, absent, absent, d) == 64, "main %s: not 64" % args)
    me, env = os.path.abspath(__file__), {"PATH": os.environ.get("PATH", "/usr/bin:/bin")}
    case(subprocess.run([sys.executable, "-I", me, "--bogus"], stderr=subprocess.DEVNULL).returncode == 64,
         "the command line: usage, not 64")
    x = os.open(xlock, os.O_RDONLY); fcntl.flock(x, fcntl.LOCK_EX | fcntl.LOCK_NB)
    r = subprocess.run([sys.executable, "-I", me], env=dict(env, MDJ_VM_EXTRA_LOCK=xlock), stderr=subprocess.PIPE, text=True)
    case(r.returncode == 75 and ("MDJ_VM_EXTRA_LOCK" in r.stderr or held in r.stderr),
         "the command line: refused, not 75 (or not for the extra lock, or on the gate VM its own lock): %r" % r.stderr[-200:])
    os.close(x)
    r = subprocess.run([sys.executable, "-I", me, "--entry-line"], stdout=subprocess.PIPE, text=True)
    case(r.returncode == 0 and r.stdout == ENTRY_LINE + "\n", "the command line, --entry-line: not the line")
    put(clone, "build.sh", head + rest)
    r = subprocess.run([sys.executable, "-I", me, "--entry-check", clone], stdout=subprocess.PIPE, text=True)
    case(r.returncode == 1 and "NOT patched: %s: " % os.path.join(clone, "build.sh") in r.stdout,
         "the command line, --entry-check, build.sh without the line: not 1, or not named")
    patch_all(clone)

    # 7. verify.sh's own lock block and its call of this check, on the private lock (its paths moved under d), the
    # check replaced by one that exits as told (0 but where a case says otherwise)
    lines = open(os.path.join(os.path.dirname(me), os.pardir, "verify.sh")).read().split("\n")
    vdir = posixpath.dirname(LOCK)              # verify.sh names the same lock as this check, or its block is not found
    at = [i for i, l in enumerate(lines) if l == "VM_LOCK=%s VM_WHO=%s" % (LOCK, posixpath.join(vdir, "who"))]
    end = [i for i, l in enumerate(lines) if at and i > at[0] and l.startswith("elif [ $vmq != 0 ]")]
    block = "\n".join(lines[at[0]:end[0] + 1]) if len(at) == 1 and end else ""
    block = block.replace(vdir + "/", var + "/") if block.count(vdir + "/") == 2 else "exit 3"
    with open(os.path.join(mk("fake", "tools"), "vm_quiet_check.py"), "w") as f:
        f.write("import os, sys\nsys.exit(int(os.environ.get('VMQ_FAKE_RC', '0')))\n")
    def exclusive(path):
        """True when the flock of path is held exclusive: a fresh descriptor can take it neither exclusive nor shared"""
        try: fd = os.open(path, os.O_RDONLY)
        except OSError: return False
        try:
            for how in (fcntl.LOCK_EX, fcntl.LOCK_SH):
                try: fcntl.flock(fd, how | fcntl.LOCK_NB); return False
                except OSError: pass
            return True
        finally: os.close(fd)
    def run_block(label, fd9=None, rc=0):
        """run the block, then end it: (its first line, its exit code, whether the lock was held exclusive while it
        waited after going on, what who said then). Never waits on it longer than 30 s"""
        script = ("" if fd9 is None else "exec 9<&%d %d<&-\n" % (fd9, fd9)) + "set -u; ROOT=%s\n%s\n" % (d, block) + \
                 'echo "past: ${VM_EXCLUSIVE_HELD:-}"; read x; exit 0\n'
        p = subprocess.Popen(["bash", "-c", script], cwd=os.path.join(d, "fake"), stdin=subprocess.PIPE,
                             env=dict(env, VMQ_FAKE_RC=str(rc), **({"VM_EXCLUSIVE_HELD": label} if label else {})),
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             pass_fds=() if fd9 is None else (fd9,), start_new_session=True)
        plants.append(p)
        if not select.select([p.stdout], [], [], 30)[0]:
            _stop(p); return "(nothing in 30 s)", None, None, ""
        line = p.stdout.readline().strip()
        holding = exclusive(lock) if line.startswith("past") else None
        with open(who) as f: said = f.read()
        p.stdin.close()
        try: code = p.wait(30)
        except subprocess.TimeoutExpired: _stop(p); code = None
        return line, code, holding, said
    def refused(label, fd9=None):
        line, code, _, _ = run_block(label, fd9)
        return line.startswith("== refused (DECISIONS Q165): the gate VM's lock is held") and code == 75
    os.rename(lock, lock + ".away")
    line, code, _, _ = run_block(None)
    case(line == "past:" and code == 0 and not os.path.exists(lock), "verify.sh, no lock installed: %s" % line)
    line, code, _, _ = run_block(None, rc=75)
    case(line == "== refused (DECISIONS Q165): the gate VM is busy, this run does not hold its lock, or the entry "
         "scripts of the CDJ emulator are not patched (tools/vm_quiet_check.py, above): no leg ran ==" and code == 75,
         "verify.sh, the check refusing: %s" % line)
    line, code, _, _ = run_block(None, rc=3)
    case(line.startswith("== refused (DECISIONS Q165): tools/vm_quiet_check.py failed (exit 3") and code == 75,
         "verify.sh, the check failing: %s" % line)
    os.rename(lock + ".away", lock)
    line, code, holding, said = run_block(None)
    case(line == "past: gate" and holding and said.startswith("gate: verify.sh") and code == 0 and not lock_busy(lock),
         "verify.sh, the lock free: not taken for the whole run, or not recorded: %s" % line)
    a = os.open(lock, os.O_RDONLY); fcntl.flock(a, fcntl.LOCK_EX | fcntl.LOCK_NB)
    with open(who, "w") as f: f.write("cdj: start.sh (pid 1)\n")
    line, code, _, _ = run_block(None)
    case(line.startswith("== refused (DECISIONS Q165): the gate VM's lock is held") and "cdj: start.sh" in line and
         code == 75, "verify.sh, the lock held by another: %s" % line)
    line, code, _, _ = run_block("gate", a)
    case(line == "past: gate" and code == 0, "verify.sh in vm-exclusive gate: the handed-down lock not reused: %s" % line)
    case(refused("cdj", a), "verify.sh in vm-exclusive cdj: not refused")
    case(refused("gate"), "verify.sh with VM_EXCLUSIVE_HELD=gate alone, the lock held by another: not refused")
    b = os.open(lock, os.O_RDONLY)
    case(refused("gate", b), "verify.sh handed a descriptor of the lock that another holds: not refused")
    os.close(a); os.close(b)
    c = os.open(other, os.O_RDONLY)
    line, code, holding, _ = run_block("gate", c)
    case(line == "past: gate" and holding and code == 0, "verify.sh handed another file as 9: the lock not taken: %s" % line)
    os.close(c)

    # 8. two checks of verify.sh, each run as verify.sh runs it (with its own functions of a check) in the fake tree:
    # vm_check.at_end, the last one, and gate_vm.installed, for the installed copies (their paths moved under d)
    text = "\n".join(lines)
    begin, end = text.find("# --- the functions of a check"), text.find("# --- what several checks use")
    functions = text[begin:end] if 0 <= begin < end else "exit 3"
    def as_it_stands(name):
        """the one check of this name as it stands in verify.sh: its first line and the indented ones below it"""
        at = [i for i, l in enumerate(lines) if l.startswith("chk %s " % name)]
        if len(at) != 1: return "exit 3"
        below = at[0] + 1
        while below < len(lines) and lines[below].startswith("  "): below += 1
        return "\n".join(lines[at[0]:below])
    def leg(name, moves=(), rc=0):
        """(the first line it prints, the run's failure count) of that check"""
        line = as_it_stands(name)
        if not all(o in line for o, n in moves): line = "exit 3"
        for old, new in moves: line = line.replace(old, new)
        r = subprocess.run(["bash", "-c", "\n".join([functions, "W=%s; ROOT=%s; PDB=" % (mk("w"), d), line, 'echo "fails=$fails"'])],
                           cwd=os.path.join(d, "fake"), env=dict(env, VMQ_FAKE_RC=str(rc)), stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, timeout=60)
        out = r.stdout.split("\n")
        return out[0], [l[6:] for l in out if l.startswith("fails=")]
    end_leg = "vm_check.at_end"
    at = [i for i, l in enumerate(lines) if l.startswith(("chk %s " % end_leg, 'section "10.', "# --- the end ---"))]
    case(len(at) == 3 and lines[at[0]].startswith('section "10.') and lines[at[1]].startswith("chk ") and
         as_it_stands(end_leg).endswith('  "python3 -I tools/vm_quiet_check.py"'), "verify.sh's last check: not once in section 10 before "
         "its verdict, or not this check")
    for rc, want in ((75, ("  FAIL  %s: " % end_leg, ["1"])), (0, ("  PASS  %s: " % end_leg, ["0"]))):
        first, fails = leg(end_leg, rc=rc)
        case(first.startswith(want[0]) and fails == want[1], "verify.sh's last check, the check exiting %d: %s" % (rc, first))
    inst, tree_x = os.path.join(d, "inst"), os.path.join(mk("fake", "tools", "gatevm"), "vm-exclusive.sh")
    with open(tree_x, "w") as f: f.write("vm-exclusive\n")
    copy_leg = "gate_vm.installed"
    moves = (("/usr/local/lib/mdj-vm", os.path.join(inst, "lib")), ("/usr/local/bin/vm-exclusive", os.path.join(inst, "vmx")))
    def installed(want, what):
        first, fails = leg(copy_leg, moves)
        case(first.startswith("  %s  %s: " % (want, copy_leg)) and fails == [str(int(want == "FAIL"))],
             "verify.sh's leg for the installed copies, %s: %s" % (what, first))
    installed("PASS", "not installed")
    shutil.copy2(os.path.join(d, "fake", "tools", "vm_quiet_check.py"), mk("inst", "lib"))
    shutil.copy2(tree_x, os.path.join(inst, "vmx"))
    installed("PASS", "both copies equal")
    with open(os.path.join(inst, "vmx"), "a") as f: f.write("# changed\n")
    installed("FAIL", "vm-exclusive's copy differing")
    shutil.copy2(tree_x, os.path.join(inst, "vmx"))
    with open(os.path.join(inst, "lib", "vm_quiet_check.py"), "a") as f: f.write("# changed\n")
    installed("FAIL", "the check's copy differing")
    os.remove(os.path.join(inst, "lib", "vm_quiet_check.py"))
    installed("FAIL", "the check's copy missing")

if __name__ == "__main__": sys.exit(main(sys.argv[1:], os.environ))
