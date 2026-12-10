#!/usr/bin/env python3
"""probe_tick_test.py — onbox/mdj_probe.c's ring_barrier under a model of the unit's scheduler and the probe's watchdog
line (the unit's first report, 2026-11-07); a torn buffer (Sander's decision, 2026-11-08) and the malloc_2mb line (the
record's own plan: Addendum 44 §1, Addendum 45 §6); the ring's 500 rounds, the player's atomic helpers in the probe,
the probe as an ARM926 and what its sched_fifo line says (Sander's decisions, 2026-11-13); the ring's handoff through the
player's own acquire loads and release stores, and the ring's time on its line (Sander's decisions at the ninth review's
triage, 2026-11-13).

On the unit (an MDJ-900 on the stock 6.10 kernel) the probe printed uname, clock_monotonic and nanosleep OK and then
nothing until its own 30 s watchdog stopped it; the next check, ring_barrier, waited with sched_yield() then.
tests/probe_tick_shim.c gives the model of why (not measured on the unit) and makes a PC behave so: loaded with
LD_PRELOAD, sched_yield() spends 10 ms of the caller's CPU time, one of the unit's ticks; this test runs every probe on
ONE CPU, as the unit's ARM926 is a uniprocessor. The probe is built as verify.sh's host leg builds it.
  [1] the probe finishes: every check OK (sched_fifo may WARN: no privilege here), 'done: 0 fail', no watchdog; and it
      never calls sched_yield (the model logs each call: none), its waits doing without it (Sander's decision,
      2026-11-07), which at 500 rounds no timing shows: a ring whose waits yield finishes under the watchdog too ([2]);
      and its ring_barrier line gives the ring's time, 'OK 500 lockstep acquire/release handshakes, no torn buffer, in
      N ms', N at least 250 ms (half the 500 rounds' naps of 1 ms: elapsed time, not CPU time) and at most the run's
      own time (the same clock);
  [2] a copy of it with the ring the unit ran, 2000 rounds whose two waits call sched_yield(), runs into the 30 s
      watchdog, whose line names ring_barrier and the rounds done, 1 to 1999 of 2000: the model bites. The same
      yielding waits at the probe's own 500 rounds (RING_ROUNDS 2000 -> 500: Sander's decision, 2026-11-13) finish
      under the watchdog: every check OK (sched_fifo may WARN), 'done: 0 fail', no watchdog, exit 0, after at least
      999 calls of the model's sched_yield, each a whole 10 ms tick of CPU, two a round but the first, as a tick-bound
      wake-up would cost on the unit (about 11 s; at 2000 rounds about 40 s): the decision's margin. 999 is the floor:
      main posts round 1 before the ring's thread first runs, so the producer never waits in round 1 (the check wanted
      1000 until Sander's decision of 2026-11-14 allowed lowering it to 999). Its ring_barrier line's time covers those
      yields, at least 9 ms a yield (each spends 10 ms of CPU inside the ring, on one CPU; 9 leaves room for the rates
      of the shim's CPU clock and the probe's CLOCK_MONOTONIC) and at most the run's own time: the line measures that
      margin.
  [3] a hang in uname, in pthread_create and in socket (the shim's MDJ_TICK_STALL, with a shorter alarm) each gives
      the watchdog's line naming that check: uname; ring_barrier with 0 of 500 rounds done; sockets.
  [4] a torn buffer (Sander's decision, 2026-11-08): a copy whose producer tears round 50 (one slot keeps round 49's
      value, as a handoff that failed would show it) prints 'PROBE ring_barrier FAIL torn buffer in round 50 of 500'
      once and then finishes as usual: every other check OK (sched_fifo may WARN), 'done: 1 fail', no watchdog, exit
      0. The probe before it broke out of the ring and waited in pthread_join for a producer that waited for a request,
      until the watchdog. A second copy without the release of the producer (one that never returns) still prints the
      torn line, at once, before the watchdog's line (alarm cut to 4 s), which names ring_barrier and 49 of 500 rounds done.
  [5] the allocation is real (Addendum 44 §1; the line was malloc_12mb, which the ARM build printed OK without
      allocating): the probe, without the shim, under the smallest address-space limit it runs under (RLIMIT_AS, i.e.
      ulimit -v; 256 KiB steps): the malloc_2mb line FAILs, 'malloc(2097152) failed', and the probe still ends with its
      summary, exit 0; with 3 MiB more (room for the 2 MiB, none for the ring's 8 MiB thread stack, whose check FAILs in
      both runs) it says OK.
Every watchdog line keeps what tools/mdj_report_check.py's G5 reads: it starts with 'PROBE watchdog', says FAIL, the
next line is '== mdj_probe done: watchdog ==', and no 'mdj_probe done: N fail, M warn' line follows (G5 fails); the
probe's exit code stays 0 (the logger records it and goes on).
With --arm, the ARM probe (the one the image carries, built as release/build_images.sh builds it) runs under
qemu-arm-static on one CPU instead: every check OK (sched_fifo OK or WARN; on ARM a WARN on any kernel: below), and
no watchdog, and its ring_barrier line gives the ring's time as in [1]; then once more, sent SIGALRM 0.25 s after it
printed its nanosleep line, the check before the ring (whose 500 rounds each sleep at least 1 ms, so the ring cannot be
over in under 0.5 s), which must give the watchdog's line naming ring_barrier and 1 to 499 of 500 rounds done (its own
handler, as compiled for the unit). qemu-user's sched_yield() is the host's, so the model applies to the host build
only. Then once more with no mapping of 2 MiB to be had: no ulimit can bound a qemu-arm guest's memory (qemu reserves
the guest's whole 4 GiB up front, and -R cannot leave out ARM's kuser page at the top), so a seccomp filter on qemu
(x86-64 hosts) refuses each writable MAP_FIXED mmap of 2 MiB or more with ENOMEM, how qemu maps a guest's anonymous
memory into that reserve, and -s 1M keeps qemu's map of the guest's stack under 2 MiB: the malloc_2mb line FAILs,
'malloc(2097152) failed', and every other check is as in the clean run, 'done: 1 fail', exit 0 (the ARM probe before it
printed 'malloc_12mb OK' there, allocating nothing). Then once more with qemu's log of every block the probe runs in the
kernel's helper page (0xffff0f00-0xffff0fff; -d exec,nochain, -dfilter) and its -strace, in one log: the probe links the
player's __sync helpers, src/atomics_mt.c (Sander's decision, 2026-11-13), and with qemu's default CPU, which has the
TLS register, musl's own code never calls the page, so every call there is atomics_mt.c's. The ring's handoff is the
player's own acquire loads and release stores (Sander's decision at the ninth review's triage, 2026-11-13): each release
store, atomics_mt.c's exchange, loops on the kernel's compare-and-swap helper (0xffff0fc0), where an acquire load, its
compare-and-swap of 0 with 0, calls it only when the word reads 0. So two threads (qemu's vCPUs, one a thread) call the
compare-and-swap at least 500 times each, once a round, the barrier helper (0xffff0fa0) never runs, as the player calls
none, and the run ends 'done: 0 fail'; and the first helper-page call after the probe's last writable mmap2 of 2 MiB or
more (malloc_2mb's) is the compare-and-swap: zig's allocator. The probe as found then, whose ring's handoff was
__sync_synchronize, called the barrier helper 2000 times, 1000 in each thread, and the compare-and-swap once, the
allocator's; linked with atomics.c, a probe calls neither.
Then twice more with a seccomp filter on qemu (x86-64 hosts) that answers each sched_setscheduler without running it,
as a kernel that grants SCHED_FIFO prio 50 and as one that refuses it, privilege or not here (Sander's decision,
2026-11-13: the sched_fifo line says what the probe knows, where it put its failed readback on qemu; zig's C library,
musl, makes sched_getscheduler a stub that fails without a syscall, so the ARM probe cannot read the policy back and
its line WARNs on any kernel, the unit's too). Granted, under qemu's -strace (to a log, -D), its one sched_fifo line is
'WARN kernel accepted SCHED_FIFO prio 50; policy can't be read back (sched_getscheduler=-1: a stub in the C library)',
the log has the request (policy 1, SCHED_FIFO) answered 0 and no sched_getscheduler call, and it ends
'done: 0 fail, 1 warn', exit 0; refused (EPERM), its one sched_fifo line is
'WARN denied (errno 1): the audio thread would run SCHED_OTHER — xruns possible under load', and it ends
'done: 0 fail, 1 warn', exit 0.
With --arm926, the ARM probe runs under qemu-arm-static as an ARM926 (QEMU_CPU=arm926; Sander's decision, 2026-11-13),
on one CPU: the unit's CPU, which has no TLS register, so musl reads the thread pointer through the kernel's helper
(0xffff0fe0) and takes its own compare-and-swap and barrier from the helper page too, the path it takes on the unit
(with qemu's default CPU it uses the TLS register and ARMv7's own instructions instead): every check OK (sched_fifo may
WARN), 'done: 0 fail', no watchdog, exit 0; and once more with qemu's log of the helper page, whose uname line names an
ARMv5 machine (armv5tel; the unit's armv5tejl), in which the thread-pointer helper ran, and in which two threads call
the compare-and-swap at least 500 times each, once a round, the ring's release stores (musl's own locks call it too on
this CPU, a few times a thread), the run ending 'done: 0 fail'.
Not pinned (measured): that the ring's waits block, beyond doing without sched_yield (a copy whose waits are empty spins
passes every check, --arm's and --arm926's too: [1] counts calls of libc's sched_yield(), the symbol the shim replaces:
not sleeps, and not a yield through thrd_yield() or syscall(SYS_sched_yield) (a copy whose producer's wait uses either
passes every check, --arm's and --arm926's too), and in the host build only: ARM builds with one yielding wait pass
--arm and --arm926); that the ring's loads are the player's acquire loads (atomics_mt.c's compare-and-swap of 0 with 0
calls the kernel's helper only when the word reads 0, so the helper-page counts see the release stores: a copy whose
RING_ACQ is a plain load passes every check, --arm's and --arm926's too; the host build's copies want RING_ACQ in both
waits, a spelling); the volatile of malloc_2mb; [5] cannot see a compiler removing the allocation (gcc never did), so
only --arm guards the shipped binary's, by its filter run (on an x86-64 host) and its helper-page run (the call right
after its 2 MiB mmap2 is the allocator's compare-and-swap); the torn path on ARM (run by hand only: Sander decided on
2026-11-13 against an ARM torn-buffer leg); which elapsed clock the ring's line reads (a copy timing the ring on
CLOCK_REALTIME passes every check, --arm's too). By --arm926: qemu's
ARM926 has VFP and the kernel helper page's version 5, where the unit has no VFP and 2.6.31's page is version 3, so VFP
code or a call of a helper newer than version 3 (cmpxchg64 at 0xffff0f60) passes it; and the probe from before the ninth
review's triage passes its first three checks too (coverage), its fourth, the compare-and-swap count, failing it.
usage: probe_tick_test.py PROBE.c WORKDIR        (exit code = failed checks; 2 = usage)
       probe_tick_test.py --arm PROBE.armv5
       probe_tick_test.py --arm926 PROBE.armv5"""
import collections, ctypes, os, platform, re, resource, shutil, signal, struct, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
CHECKS = ["uname", "clock_monotonic", "nanosleep", "ring_barrier", "sched_fifo", "mmap", "sockets", "malloc_2mb"]
LINE = re.compile(r"^PROBE (\S+) +(OK|FAIL|WARN) ")
G5 = re.compile(r"mdj_probe done: (\d+) fail, (\d+) warn")         # tools/mdj_report_check.py's G5 summary match
ROUNDS = 500                                                        # RING_ROUNDS (Sander's decision, 2026-11-13; 2000 before)
UNIT_ROUNDS = 2000                                                  # [2]: the ring the unit ran in its first report
WATCHDOG = re.compile(r"^PROBE watchdog +FAIL +the probe took longer than 30 s \(a hang\) in "
                      r"(?P<check>[a-z_0-9]+)(?:, (?P<rounds>\d+) of (?P<total>\d+) rounds done)? — stopped$")
TORN = 50                                                           # [4]: the round the copies' producer tears
TORN_LINE = re.compile(rf"^PROBE ring_barrier +FAIL +torn buffer in round {TORN} of {ROUNDS}$")
RING_OK = re.compile(rf"(?m)^PROBE ring_barrier +OK +{ROUNDS} lockstep acquire/release handshakes, no torn buffer, in (\d+) ms$")
TRACE = re.compile(r"Trace (\d+): \S+ \[[0-9a-f]+/([0-9a-f]+)/")   # qemu's -d exec line: the thread (its vCPU) and the block's guest address
BIG_MMAP = re.compile(r"^\d+ mmap2\([^,]*,(\d+),PROT_READ\|PROT_WRITE,")   # qemu's -strace: a writable mmap2, its length
KUSER_MB, KUSER_CMPXCHG, KUSER_GET_TLS = 0xffff0fa0, 0xffff0fc0, 0xffff0fe0   # the kernel's helpers (ARM kuser page)
ARMV5 = re.compile(r"(?m)^PROBE uname +OK +\S+ \S+ (armv5\S*)$")
NOMEM = re.compile(r"(?m)^PROBE malloc_2mb +FAIL +malloc\(2097152\) failed$")
MALLOC_OK = re.compile(r"(?m)^PROBE malloc_2mb +OK +allocated 2 MiB, a byte in each of its 512 pages written and read back \(sum 512\)$")
FIFO_GRANTED = re.compile(r"^PROBE sched_fifo +WARN +kernel accepted SCHED_FIFO prio 50; policy can't be read back "
                          r"\(sched_getscheduler=-1: a stub in the C library\)$")   # the sixth round's words; that the line states what the probe knows is Sander's decision, 2026-11-13
FIFO_REFUSED = re.compile(r"^PROBE sched_fifo +WARN +denied \(errno 1\): the audio thread would run SCHED_OTHER — xruns possible under load$")
STRACE_FIFO = re.compile(r"(?m)^\d+ sched_setscheduler\(\d+,1,[^\n]*\) = 0$")    # qemu's -strace: a SCHED_FIFO (1) request answered 0
STRACE_READBACK = re.compile(r"(?m)^\d+ sched_getscheduler\(")                   # ... a readback that reached the kernel
fails = 0; checks = 0

def report(ok, what, detail=""):
    global fails, checks
    checks += 1
    if not ok: fails += 1
    print(f"  {'ok  ' if ok else 'FAIL'} {what}" + (f"   ({detail})" if detail else ""))

def one_cpu():
    """the unit's ARM926 is a uniprocessor: this process and every probe it starts run on one CPU"""
    cpu = min(os.sched_getaffinity(0)); os.sched_setaffinity(0, {cpu}); return cpu

def run(cmd, env=None, timeout=90, preexec=None):
    t0 = time.monotonic()
    try:
        p = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout, preexec_fn=preexec)
        out, rc = p.stdout.decode("utf-8", "replace"), p.returncode
    except subprocess.TimeoutExpired as e:
        out, rc = (e.stdout or b"").decode("utf-8", "replace"), None
    return out, rc, time.monotonic() - t0

def finished_clean(out, rc, label, warn_ok=("sched_fifo",), failed=()):
    """every check printed once, OK (those in warn_ok may WARN, those in failed must FAIL), the summary G5 reads with
    that many fails (0: G5 accepts it), exit 0, no watchdog"""
    got = {}
    for l in out.split("\n"):
        m = LINE.match(l)
        if m: got.setdefault(m.group(1), []).append(m.group(2))
    bad = [c for c in CHECKS if got.get(c) not in ((["FAIL"],) if c in failed else (["OK"],) + ((["WARN"],) if c in warn_ok else ()))]
    s = G5.search(out)
    report(rc == 0 and not bad and "watchdog" not in out and s is not None and s.group(1) == str(len(failed)),
           f"{label}: " + (f"{', '.join(failed)} FAIL, every other check OK" if failed else "every check OK")
           + (f" ({', '.join(warn_ok)} may WARN)" if warn_ok else "") + f", 'done: {len(failed)} fail', no watchdog, exit 0",
           f"exit {rc}; " + ("; ".join(f"{c}: {got.get(c, 'missing')}" for c in bad) if bad else
                             (s.group(0) if s else "no summary line") + ("; WATCHDOG" if "watchdog" in out else "")))

def ring_time(out, dt, label, least=ROUNDS // 2, why=f"{ROUNDS // 2} ms (half the {ROUNDS} rounds' naps of 1 ms: elapsed time, not CPU time)"):
    """the ring_barrier line gives the test's time (Sander's decision at the ninth review's triage, 2026-11-13): 'OK 500
    lockstep acquire/release handshakes, no torn buffer, in N ms', N at least `least` (`why` says what that is) and at most
    the run's own time (dt, on the same clock: the probe's CLOCK_MONOTONIC, the test's time.monotonic)"""
    m = RING_OK.search(out)
    ms = int(m.group(1)) if m else None
    report(ms is not None and least <= ms <= dt * 1000,
           f"{label}: its ring_barrier line gives the ring's time, 'OK {ROUNDS} lockstep acquire/release handshakes, no torn "
           f"buffer, in N ms', N at least {why} and at most the run's own time",
           f"N {ms}, at least {least}, the run {dt * 1000:.0f} ms; " + (" | ".join(l for l in out.split("\n") if l.startswith("PROBE ring_barrier")) or "no ring_barrier line"))

def watchdog(out, rc, label, check, rounds, total=ROUNDS):
    """the watchdog fired in `check`: its line says so (and the rounds done, for ring_barrier, within `rounds`, of
    `total`), keeps what mdj_report_check.py's G5 reads, the probe exits 0; returns the rounds done or None"""
    lines = out.split("\n")
    i = next((k for k, l in enumerate(lines) if l.startswith("PROBE watchdog")), None)
    m = WATCHDOG.match(lines[i]) if i is not None else None
    n = int(m.group("rounds")) if m and m.group("rounds") is not None else None
    ok = (m is not None and m.group("check") == check and (n in rounds and m.group("total") == str(total) if rounds else n is None)
          and i + 1 < len(lines) and lines[i + 1] == "== mdj_probe done: watchdog ==" and G5.search(out) is None
          and "FAIL" in lines[i] and rc == 0)
    report(ok, f"{label}: the watchdog's line names {check}" + (f" and the rounds done ({rounds.start} to {rounds.stop - 1} of {total})" if rounds else "")
           + "; '== mdj_probe done: watchdog ==' follows, no G5 summary line, exit 0",
           f"exit {rc}; " + (lines[i] if i is not None else "no 'PROBE watchdog' line; the output ends: " + " | ".join(lines[-4:])))
    return n

def limited(cmd, res, lim):
    """cmd under the limit lim (soft and hard) on res, and an 8 MiB stack limit: glibc's thread stack size, so the ring's
    thread needs 8 MiB, which no run here has to spare"""
    def pre():
        hard = resource.getrlimit(resource.RLIMIT_STACK)[1]
        resource.setrlimit(resource.RLIMIT_STACK, (8 << 20 if hard == resource.RLIM_INFINITY else min(8 << 20, hard), hard))
        resource.setrlimit(res, (lim, lim))
    return run(cmd, timeout=60, preexec=pre)

def edge(cmd, res, step=256 << 10):
    """the smallest limit on res, a multiple of step, under which cmd (a probe) runs to its summary line: doubled from
    step until it does, then halved back between the last two; None if not under 4 GiB"""
    lo, hi = 0, step
    while not G5.search(limited(cmd, res, hi)[0]):
        lo, hi = hi, hi * 2
        if hi > 1 << 32: return None
    while hi - lo > step:
        mid = (lo + hi) // 2 // step * step
        if G5.search(limited(cmd, res, mid)[0]): hi = mid
        else: lo = mid
    return hi

def no_big_maps():
    """preexec_fn for qemu-arm-static on an x86-64 host: a seccomp filter under which every mmap that is MAP_FIXED,
    writable and at least 2 MiB long (the length's low 32 bits) fails with ENOMEM. qemu-user maps a guest's anonymous
    memory so, into the guest space it reserved; its own large maps are not fixed, and a guest's thread stack is mapped
    PROT_NONE and then made writable with mprotect, which the filter leaves alone."""
    LD, JEQ, JGE, JSET, RET = 0x20, 0x15, 0x35, 0x45, 0x06     # BPF_LD|BPF_W|BPF_ABS; BPF_JMP|BPF_JEQ|JGE|JSET|BPF_K; BPF_RET|BPF_K
    ALLOW, ENOMEM = 0x7fff0000, 0x00050000 | 12                # SECCOMP_RET_ALLOW; SECCOMP_RET_ERRNO with ENOMEM
    prog = [(LD, 0, 0, 4), (JEQ, 0, 9, 0xC000003E),            # seccomp_data.arch == AUDIT_ARCH_X86_64, else allow
            (LD, 0, 0, 0), (JEQ, 0, 7, 9),                     # .nr == __NR_mmap (x86-64), else allow
            (LD, 0, 0, 40), (JSET, 0, 5, 0x10),                # .args[3] (flags) & MAP_FIXED, else allow
            (LD, 0, 0, 32), (JSET, 0, 3, 0x2),                 # .args[2] (prot) & PROT_WRITE, else allow
            (LD, 0, 0, 24), (JGE, 0, 1, 2 << 20),              # .args[1] (length) >= 2 MiB, else allow
            (RET, 0, 0, ENOMEM), (RET, 0, 0, ALLOW)]
    code = ctypes.create_string_buffer(b"".join(struct.pack("<HBBI", *f) for f in prog))   # struct sock_filter
    class Fprog(ctypes.Structure): _fields_ = [("len", ctypes.c_ushort), ("filter", ctypes.c_void_p)]   # struct sock_fprog
    fprog = Fprog(len(prog), ctypes.cast(code, ctypes.c_void_p))
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(38, 1, 0, 0, 0) or libc.prctl(22, 2, ctypes.byref(fprog), 0, 0):   # PR_SET_NO_NEW_PRIVS; PR_SET_SECCOMP, FILTER
        os._exit(126)

def answer_fifo(err):
    """a preexec_fn for qemu-arm-static on an x86-64 host: a seccomp filter under which every sched_setscheduler returns
    -err without running (0: the request granted, as by a kernel that grants SCHED_FIFO prio 50; EPERM: refused).
    qemu-user makes a guest's sched_setscheduler the host's, so the probe sees that answer, with or without privilege."""
    def pre():
        LD, JEQ, RET = 0x20, 0x15, 0x06                            # BPF_LD|BPF_W|BPF_ABS; BPF_JMP|BPF_JEQ|BPF_K; BPF_RET|BPF_K
        ALLOW, ERRNO = 0x7fff0000, 0x00050000                      # SECCOMP_RET_ALLOW; SECCOMP_RET_ERRNO (errno 0: returns 0)
        prog = [(LD, 0, 0, 4), (JEQ, 0, 3, 0xC000003E),            # seccomp_data.arch == AUDIT_ARCH_X86_64, else allow
                (LD, 0, 0, 0), (JEQ, 0, 1, 144),                   # .nr == __NR_sched_setscheduler (x86-64), else allow
                (RET, 0, 0, ERRNO | err), (RET, 0, 0, ALLOW)]
        code = ctypes.create_string_buffer(b"".join(struct.pack("<HBBI", *f) for f in prog))   # struct sock_filter
        class Fprog(ctypes.Structure): _fields_ = [("len", ctypes.c_ushort), ("filter", ctypes.c_void_p)]   # struct sock_fprog
        fprog = Fprog(len(prog), ctypes.cast(code, ctypes.c_void_p))
        libc = ctypes.CDLL(None, use_errno=True)
        if libc.prctl(38, 1, 0, 0, 0) or libc.prctl(22, 2, ctypes.byref(fprog), 0, 0):   # PR_SET_NO_NEW_PRIVS; PR_SET_SECCOMP, FILTER
            os._exit(126)
    return pre

def host(src, work):
    os.makedirs(work, exist_ok=True)
    so, probe, mut = f"{work}/probe_tick.so", f"{work}/mdj_probe_tick", f"{work}/mdj_probe_yield"
    unit = f"{work}/mdj_probe_unit"
    b = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-o", so, f"{HERE}/probe_tick_shim.c", "-ldl"],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    report(b.returncode == 0, "the shim builds warning-free", b.stdout.decode()[-300:])
    b = subprocess.run(["gcc", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-o", probe, src, "-lpthread"],   # verify.sh's host leg
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    report(b.returncode == 0, "the probe builds as verify.sh's host leg builds it (warning-free)", b.stdout.decode()[-300:])
    # [2]'s copies: each of the ring's two wait loops waits with sched_yield(), as the probe that ran on the unit did; the
    # first keeps the probe's rounds, the second has the unit's 2000
    text = open(src, encoding="utf-8").read()
    text, n1 = re.subn(r"(while \(RING_ACQ\(g_req\) == r\) )[^;]*;", r"\1sched_yield();", text)
    text, n2 = re.subn(r"(while \(RING_ACQ\(g_ack\) != r\) )[^;]*;", r"\1sched_yield();", text)
    unit_c, n3 = re.subn(r"(?m)^#define RING_ROUNDS \d+$", f"#define RING_ROUNDS {UNIT_ROUNDS}", text)
    built = []
    for exe, c in ((mut, text), (unit, unit_c)):
        open(f"{exe}.c", "w", encoding="utf-8").write(c)
        built.append(subprocess.run(["gcc", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-o", exe, f"{exe}.c", "-lpthread"],   # its unused wait may warn
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT).returncode == 0)
    report((n1, n2, n3) == (1, 1, 1) and all(built), f"a copy whose two ring waits yield is made and builds, and one of it with the unit's {UNIT_ROUNDS} rounds",
           f"producer's wait {n1}, consumer's wait {n2}, RING_ROUNDS {n3} found (1 each); builds {built}")
    if fails: return
    cpu = one_cpu()
    def env(log, **kw):
        if os.path.exists(log): os.remove(log)            # the shim appends: each run's log starts empty, in any WORKDIR
        e = dict(os.environ, LD_PRELOAD=so, MDJ_TICK_LOG=log); e.pop("MDJ_TICK_STALL", None); e.pop("MDJ_TICK_ALARM", None)
        e.update(kw); return e
    def model(log):
        t = open(log, errors="replace").read() if os.path.exists(log) else ""
        return t.startswith("tick model loaded:") and " 1 CPU(s) to run on" in t.split("\n")[0], t.count("sched_yield:")

    print(f"[1] the probe under the unit's sched_yield (one CPU, CPU {cpu}; a yield costs 10 ms of CPU)")
    out, rc, dt = run([probe], env(f"{work}/t1.log"))
    loaded, ny = model(f"{work}/t1.log")
    report(loaded and ny == 0, "the model is loaded, the probe runs on one CPU, and it never calls sched_yield (Sander's decision, 2026-11-07: its waits do without it)",
           f"{ny} sched_yield call(s), {dt:.1f} s")
    finished_clean(out, rc, "the probe")
    ring_time(out, dt, "the probe")
    print("      " + "\n      ".join(l for l in out.split("\n") if l.startswith(("PROBE", "=="))))

    print(f"[2] the same probe with the unit's ring: {UNIT_ROUNDS} rounds, its waits put back to sched_yield()")
    out, rc, dt = run([unit], env(f"{work}/t2.log"))
    loaded, ny = model(f"{work}/t2.log")
    n = watchdog(out, rc, "the yielding copy with the unit's rounds", "ring_barrier", range(1, UNIT_ROUNDS), UNIT_ROUNDS)
    report(loaded and ny > 0 and dt >= 29, "it ran on one CPU, its waits went through the model, and the watchdog took the probe's own 30 s",
           f"{ny} sched_yield call(s), {dt:.1f} s, {n} rounds done: about {1000 * dt / n:.0f} ms a round" if n else f"{ny} call(s), {dt:.1f} s")
    # Sander's decision of 2026-11-13: RING_ROUNDS 500, so that even tick-bound wake-ups finish under the 30 s watchdog
    print(f"[2] ... and the same yielding waits at the probe's own rounds ({ROUNDS}: each handoff a whole tick, under the 30 s watchdog)")
    out, rc, dt = run([mut], env(f"{work}/t2b.log"))
    loaded, ny = model(f"{work}/t2b.log")
    finished_clean(out, rc, f"the yielding copy with the probe's {ROUNDS} rounds")
    # 2 * ROUNDS - 1, the floor: main posts round 1 before the ring's thread first runs, so the producer never waits in
    # round 1 and a run can log exactly 999 (1000 until Sander's decision of 2026-11-14 allowed lowering it to 999)
    report(loaded and ny >= 2 * ROUNDS - 1 and dt < 30,
           f"it ran on one CPU and its waits went through the model, at least {2 * ROUNDS - 1} sched_yield calls (two a round but the first), in under 30 s",
           f"{ny} sched_yield call(s), {dt:.1f} s" + (f": about {1000 * dt / ROUNDS:.0f} ms a round" if G5.search(out) else ", no summary line"))
    # the line gives the ring's time (Sander's decision at the ninth review's triage, 2026-11-13), so it measures that
    # margin; this bound is the test's: each of the model's yields spends 10 ms of CPU inside the ring, on one CPU, so the
    # ring's time is at least that (9 ms a yield: room for the rates of the two clocks, the shim's CPU time and the probe's
    # CLOCK_MONOTONIC)
    ring_time(out, dt, "... and the line's time covers those yields", least=max(1, 9 * ny), why="9 ms a yield")

    print("[3] a hang in one check: the watchdog's line names it (MDJ_TICK_STALL, a shorter alarm)")
    for stall, alarm, check, rounds in (("uname", "2", "uname", None), ("pthread_create", "2", "ring_barrier", range(0, 1)),
                                        ("socket", "12", "sockets", None)):   # 12 s: the ring before it takes about 1 s
        out, rc, dt = run([probe], env(f"{work}/t3_{stall}.log", MDJ_TICK_STALL=stall, MDJ_TICK_ALARM=alarm))
        stalled = f"stall: {stall}" in (open(f"{work}/t3_{stall}.log", errors="replace").read() if os.path.exists(f"{work}/t3_{stall}.log") else "")
        report(stalled, f"{stall}: the shim held the call", f"{dt:.1f} s")
        watchdog(out, rc, f"a hang in {stall}", check, rounds)
        if stall == "socket":
            report(all(re.search(rf"(?m)^PROBE {c} +(OK|WARN) ", out) for c in CHECKS[:CHECKS.index("sockets")]),
                   "the checks before sockets ran and printed their lines first")

    print(f"[4] a torn buffer: copies whose producer tears round {TORN} (one slot keeps round {TORN - 1}'s value)")
    text = open(src, encoding="utf-8").read()
    torn_c, n1 = re.subn(r"(for \(int i = 0; i < 256; i\+\+\) g_buf\[i\] = r;)", rf"\1\n    if (r == {TORN}) g_buf[100] = r - 1;", text)
    stuck_c, n2 = re.subn(r"RING_REL\(g_req, RING_ROUNDS\);", "", torn_c)   # the release of the producer
    torn, stuck = f"{work}/mdj_probe_torn", f"{work}/mdj_probe_torn_stuck"
    built = []
    for exe, c in ((torn, torn_c), (stuck, stuck_c)):
        open(f"{exe}.c", "w", encoding="utf-8").write(c)
        built.append(subprocess.run(["gcc", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-o", exe, f"{exe}.c", "-lpthread"],
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT).returncode == 0)
    report((n1, n2) == (1, 1) and all(built), "the two copies are made and build, the second without the probe's release of the producer",
           f"the producer's fill {n1}, the release {n2} found (1 each); builds {built}")
    out, rc, dt = run([torn], env(f"{work}/t4.log")) if (n1, built[0]) == (1, True) else ("", None, 0)
    rb = [l for l in out.split("\n") if l.startswith("PROBE ring_barrier ")]
    report(len(rb) == 1 and TORN_LINE.match(rb[0]) is not None,
           f"the torn copy: its one ring_barrier line is 'FAIL   torn buffer in round {TORN} of {ROUNDS}'", " | ".join(rb) or "no ring_barrier line")
    finished_clean(out, rc, f"... and it then finishes as usual ({dt:.1f} s, the watchdog's alarm 30 s)", failed=("ring_barrier",))
    print("      " + "\n      ".join(l for l in out.split("\n") if l.startswith(("PROBE", "=="))))
    out, rc, dt = run([stuck], env(f"{work}/t4b.log", MDJ_TICK_ALARM="4")) if (n1, n2) == (1, 1) and all(built) else ("", None, 0)
    lines = out.split("\n")
    i = next((k for k, l in enumerate(lines) if TORN_LINE.match(l)), None)
    j = next((k for k, l in enumerate(lines) if l.startswith("PROBE watchdog")), None)
    m = WATCHDOG.match(lines[j]) if j is not None else None
    report(i is not None and m is not None and i < j and m.group("check") == "ring_barrier" and m.group("rounds") == str(TORN - 1)
           and m.group("total") == str(ROUNDS) and lines[j + 1:j + 2] == ["== mdj_probe done: watchdog =="] and rc == 0,
           f"without the release (its producer never returns): the torn line at once, then the watchdog's naming ring_barrier and {TORN - 1} of {ROUNDS} rounds done, exit 0",
           f"exit {rc}, {dt:.1f} s; " + (" | ".join(l for l in lines if l.startswith(("PROBE ring_barrier", "PROBE watchdog"))) or "not run: no copy"))

    print("[5] the allocation is real: the plain probe under the smallest address-space limit it runs under (RLIMIT_AS)")
    lim = edge([probe], resource.RLIMIT_AS)
    out, rc, dt = limited([probe], resource.RLIMIT_AS, lim) if lim else ("", None, 0)
    report(lim is not None and NOMEM.search(out) is not None and G5.search(out) is not None and "watchdog" not in out and rc == 0,
           "no room for 2 MiB more: 'PROBE malloc_2mb FAIL   malloc(2097152) failed', then the summary, exit 0",
           f"limit {lim} B, exit {rc}; " + " | ".join(l for l in out.split("\n") if l.startswith(("PROBE ring", "PROBE malloc", "== mdj_probe done"))))
    out, rc, dt = limited([probe], resource.RLIMIT_AS, lim + (3 << 20)) if lim else ("", None, 0)
    report(lim is not None and MALLOC_OK.search(out) is not None and G5.search(out) is not None and rc == 0,
           "3 MiB more (room for the 2 MiB, not for the ring's 8 MiB thread stack): 'PROBE malloc_2mb OK'",
           f"exit {rc}; " + " | ".join(l for l in out.split("\n") if l.startswith(("PROBE ring", "PROBE malloc", "== mdj_probe done"))))

def helper_page_calls(cmd, env=None, strace=False):
    """cmd (qemu-arm-static, then the guest) run once with qemu's log of every block the guest runs in the kernel's helper
    page, 0xffff0f00-0xffff0fff (-d exec,nochain: each block logged each time it runs, a helper's call being one block;
    -dfilter: no other block), and with strace its -strace in the same log; returns the runs per guest address, the runs
    per thread (qemu's vCPU index: 0 the main thread, then each thread as it starts) and guest address, the call (thread,
    address) that came first after the guest's last writable mmap2 of 2 MiB or more (None: no such mmap, or no call after
    it), and the run's output, exit code and time. qemu writes a block's line whole, but with -strace it can follow the
    start of another thread's syscall line on the same line, so it is searched for anywhere in a line."""
    with tempfile.TemporaryDirectory(prefix="ptick_kuser.") as t:
        log = f"{t}/exec.log"
        out, rc, dt = run([cmd[0]] + (["-strace"] if strace else []) + ["-d", "exec,nochain", "-dfilter", "0xffff0f00+0x100", "-D", log]
                          + cmd[1:], env=env)
        calls, per, seq, big = collections.Counter(), collections.Counter(), [], None
        if os.path.exists(log):
            for l in open(log, errors="replace"):
                b = BIG_MMAP.match(l)
                if b and int(b.group(1)) >= 2 << 20: big = len(seq)
                m = TRACE.search(l)
                if m:
                    k = (int(m.group(1)), int(m.group(2), 16)); calls[k[1]] += 1; per[k] += 1; seq.append(k)
    return calls, per, (seq[big] if big is not None and big < len(seq) else None), out, rc, dt

def two_threads_cas(per):
    """the two threads with the most calls of the kernel's compare-and-swap helper, and their counts (fewer if fewer called it)"""
    return sorted(((n, th) for (th, a), n in per.items() if a == KUSER_CMPXCHG), reverse=True)[:2]

def arm(binary):
    q = shutil.which("qemu-arm-static")
    report(q is not None, "qemu-arm-static is on PATH")
    if not q: return
    cpu = one_cpu()
    print(f"[arm] {binary} under qemu-arm-static on one CPU (CPU {cpu})")
    out, rc, dt = run([q, binary])
    finished_clean(out, rc, "the ARM probe")
    ring_time(out, dt, "the ARM probe")
    print("      " + "\n      ".join(l for l in out.split("\n") if l.startswith(("PROBE", "=="))) + f"\n      ({dt:.1f} s)")
    # its own watchdog path, as compiled for the unit: SIGALRM lands in ring_barrier, sent 0.25 s after the nanosleep line,
    # the check before the ring (its 500 rounds each sleep at least 1 ms, so the ring cannot be over in under 0.5 s)
    print("[arm] the same, sent SIGALRM 0.25 s after its nanosleep line (what its alarm(30) sends)")
    p = subprocess.Popen([q, binary], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    head = b""
    for line in iter(p.stdout.readline, b""):          # its stdout is unbuffered: each line as it is printed
        head += line
        if line.startswith(b"PROBE nanosleep "): time.sleep(0.25); p.send_signal(signal.SIGALRM); break
    try: o, _ = p.communicate(timeout=60); rc = p.returncode
    except subprocess.TimeoutExpired: p.kill(); o, _ = p.communicate(); rc = None
    watchdog((head + o).decode("utf-8", "replace"), rc, "the ARM probe", "ring_barrier", range(1, ROUNDS))
    # the allocation is real in the build that ships (clang removed the old 12 MB one): no mapping of 2 MiB to be had
    print("[arm] the same with no guest mapping of 2 MiB or more to be had (a seccomp filter on qemu; -s 1M)")
    if platform.machine() != "x86_64":
        report(False, "the filter is written for an x86-64 host", platform.machine()); return
    out, rc, dt = run([q, "-s", "1M", binary], preexec=no_big_maps)
    report(NOMEM.search(out) is not None, "the ARM probe's malloc_2mb line: 'FAIL   malloc(2097152) failed'",
           " | ".join(l for l in out.split("\n") if l.startswith(("PROBE malloc", "qemu", "mmap"))) or f"exit {rc}: " + out[-200:])
    finished_clean(out, rc, f"... and it finishes as in the clean run ({dt:.1f} s)", failed=("malloc_2mb",))
    # the player's own atomic helpers in the probe (Sander's decision, 2026-11-13): with qemu's default CPU musl's own code
    # never calls the helper page (that CPU has the TLS register and ARMv7's atomics), so every call there is atomics_mt.c's;
    # the ring's handoff is the player's acquire loads and release stores (Sander's decision at the ninth review's triage,
    # 2026-11-13): each release store, atomics_mt.c's exchange, loops on the compare-and-swap helper, once a round in each
    # thread, where an acquire load, its compare-and-swap of 0 with 0, calls it only when the word reads 0
    print("[arm] the same with qemu's log of the blocks it runs in the kernel's helper page and its -strace (qemu's default CPU)")
    calls, per, first, out, rc, dt = helper_page_calls([q, binary], strace=True)
    s, two = G5.search(out), two_threads_cas(per)
    report(len(two) == 2 and two[1][0] >= ROUNDS and calls[KUSER_MB] == 0 and rc == 0 and s is not None and s.group(1) == "0",
           f"two threads call the kernel's compare-and-swap helper ({KUSER_CMPXCHG:#x}) at least {ROUNDS} times each, once a "
           f"round (the ring's release stores, src/atomics_mt.c's exchange), and its barrier helper ({KUSER_MB:#x}) never "
           "(the player calls none); 'done: 0 fail'",
           f"exit {rc}, {dt:.1f} s; " + (", ".join(f"thread {th} {a:#x}: {n}" for (th, a), n in sorted(per.items())) or "no block in the helper page ran")
           + "; " + (s.group(0) if s else "no summary line"))
    report(first is not None and first[1] == KUSER_CMPXCHG,
           "the first helper-page call after its last writable mmap2 of 2 MiB or more (malloc_2mb's) is the compare-and-swap: "
           "zig's allocator",
           (f"thread {first[0]} {first[1]:#x}" if first else "no such mmap2 in qemu's -strace, or no helper-page call after it"))
    # the sched_fifo line says what the probe knows (Sander's decision, 2026-11-13): the kernel's answer to its request
    # for SCHED_FIFO prio 50 (pthread_setschedparam's return), and, granted, that the policy cannot be read back: zig's
    # musl makes sched_getscheduler a stub that fails without a syscall, on any kernel (the line put that on qemu). The
    # filter answers the request as a kernel that grants it and as one that refuses it, privilege or not here.
    print("[arm] the same with its SCHED_FIFO request granted (the filter answers sched_setscheduler 0), under qemu's -strace")
    with tempfile.TemporaryDirectory(prefix="ptick_fifo.") as t:
        log = f"{t}/strace.log"
        out, rc, dt = run([q, "-strace", "-D", log, binary], preexec=answer_fifo(0))
        st = open(log, errors="replace").read() if os.path.exists(log) else ""
    fl, s = [l for l in out.split("\n") if l.startswith("PROBE sched_fifo ")], G5.search(out)
    asked, read = STRACE_FIFO.search(st) is not None, STRACE_READBACK.search(st) is not None
    report(len(fl) == 1 and FIFO_GRANTED.match(fl[0]) is not None and "qemu" not in fl[0] and asked and not read
           and rc == 0 and s is not None and s.group(1, 2) == ("0", "1"),
           "its one sched_fifo line: 'WARN kernel accepted SCHED_FIFO prio 50; policy can't be read back (sched_getscheduler=-1: "
           "a stub in the C library)'; qemu's log: the request answered 0, no sched_getscheduler call; 'done: 0 fail, 1 warn', exit 0",
           f"exit {rc}, {dt:.1f} s; " + (" | ".join(fl) or "no sched_fifo line") + f"; the request answered 0 in the log: {asked}; "
           f"a sched_getscheduler call in it: {read}; " + (s.group(0) if s else "no summary line"))
    print("[arm] the same with its SCHED_FIFO request refused (the filter answers sched_setscheduler EPERM)")
    out, rc, dt = run([q, binary], preexec=answer_fifo(1))                # 1: EPERM
    fl, s = [l for l in out.split("\n") if l.startswith("PROBE sched_fifo ")], G5.search(out)
    report(len(fl) == 1 and FIFO_REFUSED.match(fl[0]) is not None and rc == 0 and s is not None and s.group(1, 2) == ("0", "1"),
           "its one sched_fifo line: 'WARN denied (errno 1): the audio thread would run SCHED_OTHER — xruns possible under load'; 'done: 0 fail, 1 warn', exit 0",
           f"exit {rc}, {dt:.1f} s; " + (" | ".join(fl) or "no sched_fifo line") + "; " + (s.group(0) if s else "no summary line"))

def arm926(binary):
    q = shutil.which("qemu-arm-static")
    report(q is not None, "qemu-arm-static is on PATH")
    if not q: return
    cpu = one_cpu()
    env = dict(os.environ, QEMU_CPU="arm926")
    print(f"[arm926] {binary} under qemu-arm-static as an ARM926 (QEMU_CPU=arm926) on one CPU (CPU {cpu})")
    out, rc, dt = run([q, binary], env)
    finished_clean(out, rc, "the ARM probe as an ARM926")
    print("      " + "\n      ".join(l for l in out.split("\n") if l.startswith(("PROBE", "=="))) + f"\n      ({dt:.1f} s)")
    # the path the unit takes: no TLS register, so musl reads the thread pointer through the kernel's helper
    print("[arm926] the same with qemu's log of the blocks it runs in the kernel's helper page")
    calls, per, first, out, rc, dt = helper_page_calls([q, binary], env)
    m = ARMV5.search(out)
    uname = m.group(1) if m else "not armv5: " + (" | ".join(l for l in out.split("\n") if l.startswith("PROBE uname")) or "no uname line")
    report(m is not None and calls[KUSER_GET_TLS] >= 1,
           f"qemu ran it as an ARMv5 core (its uname line names an armv5 machine) and musl read the thread pointer through "
           f"the kernel's helper ({KUSER_GET_TLS:#x}), as on the unit",
           f"exit {rc}, {dt:.1f} s; machine {uname}; "
           + (", ".join(f"{a:#x}: {n}" for a, n in sorted(calls.items())) or "no block in the helper page ran"))
    # the ring's handoff, the player's acquire loads and release stores (Sander's decision at the ninth review's triage,
    # 2026-11-13), on the unit's path: its release stores call the compare-and-swap helper once a round in each thread
    # (musl's own locks call it too on this CPU, a few times: not 500 in a thread)
    s, two = G5.search(out), two_threads_cas(per)
    report(len(two) == 2 and two[1][0] >= ROUNDS and rc == 0 and s is not None and s.group(1) == "0",
           f"in that run two threads call the kernel's compare-and-swap helper ({KUSER_CMPXCHG:#x}) at least {ROUNDS} times "
           "each, once a round (the ring's release stores, src/atomics_mt.c's exchange); 'done: 0 fail'",
           f"exit {rc}, {dt:.1f} s; " + (", ".join(f"thread {th} {a:#x}: {n}" for (th, a), n in sorted(per.items())) or "no block in the helper page ran")
           + "; " + (s.group(0) if s else "no summary line"))

if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == "--arm": arm(os.path.abspath(a[1]))
    elif len(a) == 2 and a[0] == "--arm926": arm926(os.path.abspath(a[1]))
    elif len(a) == 2 and not a[0].startswith("-"): host(os.path.abspath(a[0]), os.path.abspath(a[1]))
    else: print("usage: " + __doc__.split("usage: ", 1)[1]); sys.exit(2)
    print(f"PROBE TICK TEST {'PASSED' if not fails else 'FAILED'}: {checks - fails} of {checks} checks" + (f" ({a[0]})" if a[0] in ("--arm", "--arm926") else ""))
    sys.exit(fails)
