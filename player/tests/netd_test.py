#!/usr/bin/env python3
"""netd_test.py — exercises mdj_netd end to end over loopback: the file service (PING/PUT/GET/LS),
the log stream, the beacon, a framebuffer screenshot against a known buffer, the shell on a pty, and
RESTART (which SIGTERMs a process whose comm is mdj_player and arms the override); then (Addendum 50) the
token: every AUTH edge case on files, log and shell, telnet's leading negotiation, PUT confined to /tmp and
never through a symlink planted at its temp file's name (the case pinned here: O_NOFOLLOW covers only that last
component, and a symlinked folder under /tmp is followed, Addendum 58's sixth review, input-1); and the daemon
failing closed with no token (shell and files refuse, beacon and log serve). Exit code = failures.
The stock kernel's /proc (DECISIONS Q96; FINDINGS Addendum 82 §18): Linux 2.6.31 has no /proc/PID/comm (2.6.33 added it),
which RESTART and the beacon's player= read, so on the unit they found no player. --nocomm SHIM runs the host (or
ASan+UBSan) build under tests/nocomm_shim.c (LD_PRELOAD: an open of /proc/.../comm fails ENOENT, as there): the beacon must
name the player's pid and RESTART SIGTERM it. A static build (32-bit musl, ARMv5) takes no LD_PRELOAD, so --nocomm-trace
QEMU BIN runs it under qemu-user's -strace instead: the beacon and RESTART find the player, and the trace must show the
process list read through /proc/PID/stat, the player's among them, and no /proc/PID/comm opened at all.

  netd_test.py /path/to/mdj_netd           (host build; also runs the ARM build under qemu if given --arm BIN)
  netd_test.py /path/to/mdj_netd --nocomm nocomm_shim.so           (and the suite under the shim)
  netd_test.py /path/to/mdj_netd --nocomm-only nocomm_shim.so      (only the suite under the shim: the ASan+UBSan leg)
  netd_test.py --nocomm-trace qemu-arm-static BIN                  (only the traced suite: a static build)
"""
import os, re, socket, struct, subprocess, sys, tempfile, time, shutil, signal

NETD = sys.argv[1] if len(sys.argv) > 1 else "mdj_netd"
BASE = 17000
SECRET = "s3cr3t-token"
TOKEN = None            # the token the helpers send as `AUTH <token>` first (None: send nothing)
fails = 0
def auth_line(): return (b"AUTH " + TOKEN.encode() + b"\n") if TOKEN else b""
def ok(c, msg):
    global fails
    print(("  ok   " if c else "  FAIL ") + msg)
    if not c: fails += 1

T = tempfile.mkdtemp(dir="/tmp")   # under /tmp: PUT is confined to /tmp/ (Addendum 50)
log = os.path.join(T, "checker.log"); plog = os.path.join(T, "player.log"); slog = os.path.join(T, "syslog.log")
override = os.path.join(T, "player.override"); build = os.path.join(T, "build.txt")
fb = os.path.join(T, "fb"); netdir = os.path.join(T, "net")
open(log, "w").write("checker line 1\n"); open(plog, "w").write("player line 1\n"); open(slog, "w").write("kernel line 1\n")
open(build, "w").write("mdj 6.10+net test\n"); os.makedirs(netdir)
# a known 480x272 RGB565 framebuffer: a horizontal gradient
W, H, STRIDE = 480, 272, 960
buf = bytearray(STRIDE * H)
for y in range(H):
    for x in range(W):
        px = ((x >> 4) & 0x1F) << 11 | ((y >> 3) & 0x3F) << 5 | ((x >> 4) & 0x1F)
        struct.pack_into("<H", buf, y * STRIDE + x * 2, px)
open(fb, "wb").write(buf)

def recv_line(s):
    b = b""
    while not b.endswith(b"\n"):
        c = s.recv(1)
        if not c: break
        b += c
    return b.decode("utf-8", "replace").rstrip("\r\n")
def recv_all(s):
    out = bytearray()
    while True:
        d = s.recv(65536)
        if not d: break
        out += d
    return bytes(out)
def files(line, base=BASE, timeout=5):
    s = socket.create_connection(("127.0.0.1", base + 3), timeout=timeout)
    s.sendall(auth_line() + (line + "\n").encode()); return s

def run_suite(netd_cmd, base, label, with_shell):
    global fails, TOKEN
    print(f"[{label}] {' '.join(netd_cmd)} --token-str {SECRET}")
    env = dict(os.environ); TOKEN = SECRET
    proc = subprocess.Popen(netd_cmd + ["--base", str(base), "--no-net", "--log", log, "--plog", plog,
        "--syslog", slog, "--override", override, "--fb", fb, "--netdir", netdir, "--build", build,
        "--unit", "0x15", "--beacon-addr", "127.0.0.1", "--token-str", SECRET], env=env,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        # wait for the files port to answer PING
        up = False
        for _ in range(100):
            try:
                s = files("PING", base); up = recv_line(s).startswith("OK"); s.close()
                if up: break
            except OSError: time.sleep(0.05)
        ok(up, "daemon came up and answers PING on the files port")

        # PUT then GET round-trip
        src = os.path.join(T, "src.bin"); dst = os.path.join(T, "dst.bin")
        payload = os.urandom(5000); open(src, "wb").write(payload)
        s = files(f"PUT {dst} {len(payload)}", base); go = recv_line(s)
        if go == "GO":
            s.sendall(payload); res = recv_line(s); s.close()
            ok(res.startswith("OK") and open(dst, "rb").read() == payload, "PUT writes the file byte-exactly (atomic rename)")
        else:
            ok(False, f"PUT handshake: {go}"); s.close()
        s = files(f"GET {dst}", base); st = recv_line(s)
        got = recv_all(s) if st.startswith("OK") else b""
        ok(st.startswith("OK") and got == payload, "GET reads it back byte-exactly")
        s = files(f"GET {os.path.join(T,'nope')}", base); ok(recv_line(s).startswith("ERR"), "GET of a missing file: ERR"); s.close()

        # LS
        s = files(f"LS {T}", base); st = recv_line(s); listing = recv_all(s).decode() if st.startswith("OK") else ""
        ok(st.startswith("OK") and "src.bin" in listing and "checker.log" in listing, "LS lists the directory with modes and sizes")

        # log stream: backlog then live
        s = socket.create_connection(("127.0.0.1", base + 2), timeout=5); s.sendall(auth_line())
        time.sleep(0.3); open(plog, "a").write("player line 2 LIVE\n"); time.sleep(0.6)
        s.setblocking(False); data = b""
        try:
            while True:
                d = s.recv(65536)
                if not d: break
                data += d
        except (BlockingIOError, socket.error): pass
        s.close(); txt = data.decode("utf-8", "replace")
        ok("checker line 1" in txt and "player line 1" in txt and "kernel line 1" in txt, "log stream sends the backlog of all three logs")
        ok("player line 2 LIVE" in txt, "log stream follows a live append")

        # beacon
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try: u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
        except (AttributeError, OSError): pass
        u.bind(("127.0.0.1", base + 1)); u.settimeout(4); beacon = ""
        try: beacon = u.recvfrom(1024)[0].decode("utf-8", "replace")
        except socket.timeout: pass
        u.close()
        ok(beacon.startswith("MDJ-NETD") and "unit=0x15" in beacon and "build=mdj 6.10+net test" in beacon and f"base={base}" in beacon,
           f"beacon carries unit, build and base ({beacon.strip() or 'none'})")

        # SHOT against the known framebuffer
        s = files("SHOT", base); st = recv_line(s); img = recv_all(s)
        hdr_ok = st == f"OK {W} {H} 16 {STRIDE}"
        ok(hdr_ok and img == bytes(buf), "SHOT returns the framebuffer header and the exact pixels")

        # DMESG (may be empty/denied in a container, but must answer OK or ERR cleanly)
        s = files("DMESG", base); st = recv_line(s); _ = recv_all(s)
        ok(st.startswith("OK") or st.startswith("ERR"), "DMESG answers (OK + ring buffer, or a clean ERR)")

        # RESTART: a victim process whose comm is mdj_player, and the override gets armed
        victim_bin = os.path.join(T, "mdj_player"); shutil.copy(shutil.which("sleep"), victim_bin)
        open(override, "w").write("#!/bin/sh\n"); os.chmod(override, 0o644)
        victim = subprocess.Popen([victim_bin, "30"])
        time.sleep(0.4)
        s = files("RESTART", base); res = recv_line(s)
        try: victim.wait(timeout=4); died = True
        except subprocess.TimeoutExpired: died = False; victim.kill()
        ok(res.startswith("OK killed") and died, "RESTART SIGTERMs the mdj_player process")
        ok(os.access(override, os.X_OK), "RESTART arms the override (chmod +x)")

        if with_shell:
            s = socket.create_connection(("127.0.0.1", base), timeout=5); s.sendall(auth_line())
            time.sleep(0.4)  # let it decide raw vs telnet (no IAC -> raw) and spawn the shell
            s.sendall(b"echo NETD_$((6*7))\n")
            s.settimeout(3); seen = b""
            try:
                t0 = time.time()
                while b"NETD_42" not in seen and time.time() - t0 < 3:
                    seen += s.recv(4096)
            except socket.timeout: pass
            s.sendall(b"exit\n"); s.close()
            ok(b"NETD_42" in seen, "shell service runs a command on a pty and returns its output")
    finally:
        TOKEN = None
        proc.send_signal(signal.SIGTERM)
        try: proc.wait(timeout=3)
        except subprocess.TimeoutExpired: proc.kill()

def start_daemon(netd_cmd, base, extra):
    return subprocess.Popen(netd_cmd + ["--base", str(base), "--no-net", "--log", log, "--plog", plog,
        "--syslog", slog, "--override", override, "--fb", fb, "--netdir", netdir, "--build", build,
        "--beacon-addr", "127.0.0.1"] + extra, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def stop_daemon(proc):
    proc.send_signal(signal.SIGTERM)
    try: proc.wait(timeout=3)
    except subprocess.TimeoutExpired: proc.kill()
def conn(port): return socket.create_connection(("127.0.0.1", port), timeout=5)
def wait_up(base, first_line):
    for _ in range(100):
        try:
            s = conn(base + 3); s.sendall(first_line + b"PING\n"); r = recv_line(s); s.close()
            if r.startswith("OK") or r.startswith("ERR"): return True
        except OSError: time.sleep(0.05)
    return False
def hear_beacon(base):
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try: u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    except (AttributeError, OSError): pass
    u.bind(("127.0.0.1", base + 1)); u.settimeout(4); beacon = ""
    try: beacon = u.recvfrom(1024)[0].decode("utf-8", "replace")
    except socket.timeout: pass
    u.close(); return beacon
def shell_echo(base, first, marker, wait=3):
    """open the shell, send `first` (auth line or nothing), then echo a marker; return what came back"""
    s = conn(base); s.sendall(first); time.sleep(0.4); s.sendall(b"echo " + marker + b"\n"); s.settimeout(wait); seen = b""
    try:
        t0 = time.time()
        while marker not in seen and time.time() - t0 < wait:
            d = s.recv(4096)
            if not d: break
            seen += d
    except socket.timeout: pass
    try: s.sendall(b"exit\n")
    except OSError: pass
    s.close(); return seen

def run_auth_suite(netd_cmd, base, label):
    """with a token: the edge cases of AUTH on files, log and shell; the beacon open; PUT confined to /tmp"""
    global fails
    print(f"[{label}] auth edge cases, --token-str {SECRET}")
    proc = start_daemon(netd_cmd, base, ["--token-str", SECRET]); A = b"AUTH " + SECRET.encode() + b"\n"
    try:
        ok(wait_up(base, A), "daemon up; files PING works with the correct AUTH line")
        s = conn(base + 3); s.sendall(b"PING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR auth"), "files: a request with no AUTH line is refused (ERR auth)")
        s = conn(base + 3); s.sendall(b"AUTH wrong-token\nPING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR auth"), "files: a wrong token is refused")
        s = conn(base + 3); s.sendall(b"AUTH \nPING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR auth"), "files: an empty token value is refused")
        s = conn(base + 3); s.sendall(b"AUTH " + SECRET.encode() + b"x\nPING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR auth"), "files: the token plus a trailing character is refused (full compare, no prefix match)")
        s = conn(base + 3); s.sendall(b"AUTH " + b"a" * 2000 + b"\nPING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR auth") or r == "", "files: an overlong AUTH line is refused, the daemon survives")
        ok(wait_up(base, A), "... and still answers afterwards")
        s = conn(base + 2); s.sendall(b"hello\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR auth"), "log: requires AUTH too")
        s = conn(base + 2); s.sendall(A); time.sleep(0.3); s.setblocking(False); data = b""
        try:
            while True:
                d = s.recv(65536)
                if not d: break
                data += d
        except (BlockingIOError, socket.error): pass
        s.close()
        ok(b"checker line 1" in data, "log: streams after a correct AUTH")
        ok(hear_beacon(base).startswith("MDJ-NETD"), "beacon is open with a token set (it carries no secret)")
        ok(b"TOK_OK" in shell_echo(base, A, b"TOK_OK"), "shell: a correct AUTH line opens the pty")
        seen = shell_echo(base, b"AUTH nope\n", b"SHOULD_NOT", wait=2)
        ok(b"SHOULD_NOT" not in seen and (not seen or seen.startswith(b"ERR")), "shell: a wrong token opens no shell")
        # a telnet client: option-negotiation triplets arrive before the typed AUTH line
        telnet_first = b"\xff\xfb\x18\xff\xfb\x1f\xff\xfd\x01" + A
        ok(b"TEL_OK" in shell_echo(base, telnet_first, b"TEL_OK"), "shell: telnet's leading IAC negotiation before the AUTH line is skipped")
        # PUT confinement
        payload = b"x" * 100
        s = conn(base + 3); s.sendall(A + f"PUT /etc/evil {len(payload)}\n".encode()); r = recv_line(s); s.close()
        ok(r.startswith("ERR PUT is allowed under /tmp/ only"), "PUT outside /tmp/ is refused")
        s = conn(base + 3); s.sendall(A + f"PUT /tmp/../etc/evil {len(payload)}\n".encode()); r = recv_line(s); s.close()
        ok(r.startswith("ERR PUT"), "PUT through a '..' component is refused")
        trap = os.path.join(T, "trap.bin"); victim = os.path.join(T, "victim.bin"); open(victim, "wb").write(b"KEEP")
        try: os.unlink(trap + ".tmp")
        except FileNotFoundError: pass
        os.symlink(victim, trap + ".tmp")                     # a planted symlink where the temp file would be
        s = conn(base + 3); s.sendall(A + f"PUT {trap} {len(payload)}\n".encode()); go = recv_line(s)
        if go == "GO": s.sendall(payload); recv_line(s)
        s.close()
        ok(open(victim, "rb").read() == b"KEEP", "PUT never writes through a planted symlink at the temp path")
    finally:
        stop_daemon(proc)

def run_notoken_suite(netd_cmd, base, label):
    """no token: the daemon fails closed -- shell and files refuse; beacon and log still serve"""
    global fails
    print(f"[{label}] NO token: fail closed")
    proc = start_daemon(netd_cmd, base, [])
    try:
        ok(wait_up(base, b""), "daemon up")
        s = conn(base + 3); s.sendall(b"PING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR no token configured"), "files: refused without a token configured (ERR no token)")
        s = conn(base + 3); s.sendall(b"AUTH anything\nPING\n"); r = recv_line(s); s.close()
        ok(r.startswith("ERR no token configured"), "files: refused even with an AUTH line when no token is configured")
        seen = shell_echo(base, b"", b"NO_SHELL", wait=2)
        ok(b"NO_SHELL" not in seen and seen.startswith(b"ERR no token"), "shell: refused with ERR no token, no pty")
        s = conn(base + 2); time.sleep(0.3); s.setblocking(False); data = b""
        try:
            while True:
                d = s.recv(65536)
                if not d: break
                data += d
        except (BlockingIOError, socket.error): pass
        s.close()
        ok(b"checker line 1" in data, "log: still streams without a token (so the box can say why)")
        ok(hear_beacon(base).startswith("MDJ-NETD"), "beacon: still open without a token (how the box is found)")
    finally:
        stop_daemon(proc)

def victim_up():
    """a process named mdj_player (a copy of sleep), as the player's comm reads on the unit"""
    victim_bin = os.path.join(T, "mdj_player"); shutil.copy(shutil.which("sleep"), victim_bin)
    v = subprocess.Popen([victim_bin, "30"]); time.sleep(0.3); return v

def nocomm_checks(base, victim, label):
    """the beacon names the player's pid, RESTART SIGTERMs it and names it, and arms the override"""
    b = hear_beacon(base).strip(); named = 0
    for w in b.split():
        if w.startswith("player=") and w[7:].isdigit(): named = int(w[7:])
    try: name_ok = named == victim.pid or open(f"/proc/{named}/stat").read().split(" ", 2)[1].startswith("(mdj_player")
    except OSError: name_ok = False
    ok(named > 0 and name_ok, f"{label}: the beacon names a player's pid, {named} (the one started here: {victim.pid}; {b or 'no beacon'})")
    s = files("RESTART", base); res = recv_line(s); s.close()
    try: victim.wait(timeout=4); died = True
    except subprocess.TimeoutExpired: died = False; victim.kill(); victim.wait()
    m = re.match(r"OK killed (\d+)", res)   # the last one killed: a machine may hold another (a zombie counts)
    ok(m and int(m.group(1)) > 0 and died, f"{label}: RESTART SIGTERMs the player and says it killed one ({res})")
    ok(os.access(override, os.X_OK), f"{label}: RESTART arms the override (chmod +x)")

def run_nocomm_suite(netd_cmd, base, label, shim):
    """the stock kernel's /proc for a dynamic build: under the shim an open of /proc/.../comm fails ENOENT"""
    global fails, TOKEN
    print(f"[{label}] /proc without PID/comm, as the stock kernel's ({os.path.basename(shim)}, LD_PRELOAD)")
    env = dict(os.environ, LD_PRELOAD=shim)
    env["ASAN_OPTIONS"] = (env.get("ASAN_OPTIONS", "") + ":verify_asan_link_order=0").lstrip(":")   # the shim before ASan's runtime
    hid = subprocess.run(["cat", "/proc/self/comm"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0
    ok(hid and subprocess.run(["cat", "/proc/self/stat"], env=env, stdout=subprocess.DEVNULL).returncode == 0,
       "the shim hides /proc/PID/comm and nothing else (cat of /proc/self/comm fails under it, of /proc/self/stat does not)")
    victim = victim_up()
    open(override, "w").write("#!/bin/sh\n"); os.chmod(override, 0o644)
    TOKEN = SECRET
    proc = subprocess.Popen(netd_cmd + ["--base", str(base), "--no-net", "--log", log, "--plog", plog, "--syslog", slog,
        "--override", override, "--fb", fb, "--netdir", netdir, "--build", build, "--beacon-addr", "127.0.0.1",
        "--token-str", SECRET], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        ok(wait_up(base, auth_line()), "daemon up under the shim")
        nocomm_checks(base, victim, label)
    finally:
        TOKEN = None
        if victim.poll() is None: victim.kill(); victim.wait()
        stop_daemon(proc)

def run_nocomm_trace_suite(qemu, binary, base, label):
    """a static build under qemu-user's -strace: the process list read through /proc/PID/stat, never /proc/PID/comm"""
    global fails, TOKEN
    tr = os.path.join(T, "netd.strace")
    print(f"[{label}] {qemu} -strace {os.path.basename(binary)}: the process list as the stock kernel offers it")
    victim = victim_up()
    open(override, "w").write("#!/bin/sh\n"); os.chmod(override, 0o644)
    TOKEN = SECRET
    proc = subprocess.Popen([qemu, "-strace", "-D", tr, binary, "--base", str(base), "--no-net", "--log", log, "--plog", plog,
        "--syslog", slog, "--override", override, "--fb", fb, "--netdir", netdir, "--build", build, "--beacon-addr", "127.0.0.1",
        "--token-str", SECRET], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        ok(wait_up(base, auth_line()), "daemon up under qemu's -strace")
        nocomm_checks(base, victim, label)
    finally:
        TOKEN = None
        if victim.poll() is None: victim.kill(); victim.wait()
        stop_daemon(proc)
    try: lines = open(tr, errors="replace").read().splitlines()
    except OSError: lines = []
    opens = [l for l in lines if re.search(r'^\d+ (open|openat)\(', l)]
    comm = [l for l in opens if re.search(r'"/proc/\d+/comm"', l)]
    stat_victim = [l for l in opens if f'"/proc/{victim.pid}/stat"' in l]
    stat_any = [l for l in opens if re.search(r'"/proc/\d+/stat"', l)]
    ok(len(opens) > 0, f"{label}: the trace holds the daemon's opens ({len(opens)})")
    ok(not comm, f"{label}: no /proc/PID/comm opened, a file the stock kernel does not have ({len(comm)} opens; {comm[0][:90] if comm else ''})")
    ok(stat_victim and len(stat_any) > len(stat_victim),
       f"{label}: the process list read through /proc/PID/stat, the player's among them ({len(stat_any)} opens, {len(stat_victim)} of the player's)")

argv = sys.argv[1:]
shim = None; only = False; trace = None
for i, a in enumerate(argv):
    if a in ("--nocomm", "--nocomm-only") and i + 1 < len(argv): shim = argv[i + 1]; only = a == "--nocomm-only"
    if a == "--nocomm-trace" and i + 2 < len(argv): trace = (argv[i + 1], argv[i + 2])
if trace:
    run_nocomm_trace_suite(trace[0], trace[1], BASE + 110, "static/no-comm")
elif only:
    run_nocomm_suite([NETD], BASE + 90, "host/no-comm", shim)
else:
    run_suite([NETD], BASE, "host", with_shell=True)
    run_auth_suite([NETD], BASE + 50, "host/auth")
    run_notoken_suite([NETD], BASE + 70, "host/no-token")
    if shim: run_nocomm_suite([NETD], BASE + 90, "host/no-comm", shim)

# optional ARM-under-qemu leg: file/beacon/shot only (a pty shell under user-mode qemu is flaky)
arm = None
for i, a in enumerate(sys.argv):
    if a == "--arm" and i + 1 < len(sys.argv): arm = sys.argv[i + 1]
if arm and (trace or only): arm = None
if arm and shutil.which("qemu-arm-static"):
    run_suite(["qemu-arm-static", arm], BASE + 100, "arm/qemu", with_shell=False)
elif arm:
    print("  skip  qemu-arm-static not present")

shutil.rmtree(T, ignore_errors=True)
print(f"\n{'ALL NETD TESTS PASSED' if fails == 0 else 'SOME NETD TESTS FAILED'} ({fails} failure(s))")
sys.exit(1 if fails else 0)
