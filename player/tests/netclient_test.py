#!/usr/bin/env python3
"""netclient_test.py — the PC client (tools/mdj_net.py) end to end against a real mdj_netd on loopback
(FINDINGS Addendum 41). netd_test.py drives the daemon's wire protocol directly; this drives the CLIENT the
way Sander will: as a subprocess, each subcommand, checking what it prints and does. find / ls / get / put /
deploy+restart / shot (PNG or PPM; --rot 180 turns an MDJ-900's picture upright, the test player's part B) / dmesg / diag.
Pass the mdj_netd binary as argv[1]. Exit code = failures."""
import ctypes, errno, os, re, shutil, signal, socket, struct, subprocess, sys, tempfile, time

NETD = sys.argv[1] if len(sys.argv) > 1 else "mdj_netd"
HERE = os.path.dirname(os.path.abspath(__file__)); CLIENT = os.path.normpath(os.path.join(HERE, "..", "..", "tools", "mdj_net.py"))
BASE = 17700
fails = 0

def may_read_kernel_log():
    """whether the kernel gives its log to this user, asked as the daemon asks (klogctl): root always, others not under dmesg_restrict"""
    return ctypes.CDLL(None).klogctl(3, ctypes.create_string_buffer(256), 256) >= 0

def ok(c, m):
    global fails
    print(("  ok   " if c else "  FAIL ") + m); fails += 0 if c else 1
SECRET = "client-t0ken"   # the daemon fails closed without a token (Addendum 50): every call carries it
def client(*args, timeout=30):
    return subprocess.run([sys.executable, "-I", CLIENT, "--base", str(BASE), "--token", SECRET] + list(args),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)

T = tempfile.mkdtemp(prefix="netclient.", dir="/tmp")   # under /tmp: PUT is confined to /tmp/
log = f"{T}/checker.log"; plog = f"{T}/player.log"; slog = f"{T}/syslog.log"; override = f"{T}/player.override"
fb = f"{T}/fb"; build = f"{T}/build.txt"; netdir = f"{T}/net"; os.mkdir(netdir)
open(log, "w").write("checker up\n"); open(plog, "w").write("player up\n"); open(slog, "w").write("kernel up\n")
static = f"{T}/static.txt"; open(static, "wb").write(b"byte-exact payload\n" * 100)
open(build, "w").write("mdj 6.10+net client test\n")
W, H, STRIDE = 480, 272, 960
buf = bytearray(STRIDE * H)
for y in range(H):
    for x in range(W):
        struct.pack_into("<H", buf, y * STRIDE + x * 2, (((x >> 4) & 31) << 11) | (((y >> 3) & 63) << 5) | ((x >> 4) & 31))
open(fb, "wb").write(buf)
fake_player = f"{T}/mdj_player"; shutil.copy(shutil.which("sleep"), fake_player)
victim = subprocess.Popen([fake_player, "120"]); time.sleep(0.2)

daemon = subprocess.Popen([NETD, "--base", str(BASE), "--no-net", "--beacon-addr", "127.0.0.1",
                           "--log", log, "--plog", plog, "--syslog", slog, "--override", override,
                           "--fb", fb, "--netdir", netdir, "--build", build, "--unit", "0x15",
                           "--shell", shutil.which("sh"), "--token-str", SECRET])
try:
    time.sleep(0.6)
    r = client("find", "--timeout", "4")
    ok(r.returncode == 0 and "MDJ-NETD" in r.stdout and "127.0.0.1" in r.stdout, "find: discovers the box via the UDP beacon")

    r = client("ls", "127.0.0.1", T)
    ok(r.returncode == 0 and "checker.log" in r.stdout and "mdj_player" in r.stdout, "ls: lists a directory with modes/sizes")

    out = f"{T}/got.bin"; r = client("get", "127.0.0.1", static, out)
    ok(r.returncode == 0 and os.path.exists(out) and open(out, "rb").read() == open(static, "rb").read(), "get: pulls a file byte-exact")

    r = client("get", "127.0.0.1", f"{T}/does_not_exist", "-")
    ok(r.returncode != 0 and "ERR" in r.stdout, "get: a missing file is a clean error, nonzero exit")

    src = f"{T}/to_push.bin"; open(src, "wb").write(os.urandom(4096)); dst = f"{T}/pushed.bin"
    r = client("put", "127.0.0.1", src, dst)
    ok(r.returncode == 0 and os.path.exists(dst) and open(dst, "rb").read() == open(src, "rb").read() and (os.stat(dst).st_mode & 0o111), "put: uploads byte-exact and executable")

    # deploy: push a new 'player' as the override and restart -> the running fake player is SIGTERMed, override armed
    newbin = f"{T}/newplayer"; shutil.copy(shutil.which("sleep"), newbin)
    r = client("deploy", "127.0.0.1", newbin, "--override", override)
    time.sleep(0.5)
    ok(r.returncode == 0 and "OK" in r.stdout and os.path.exists(override) and (os.stat(override).st_mode & 0o111), "deploy: override uploaded + armed (executable)")
    ok(victim.poll() is not None, "deploy: the running player was SIGTERMed (the checker would respawn the override)")

    out = f"{T}/screen.png"; r = client("shot", "127.0.0.1", out)
    made = out if os.path.exists(out) else (os.path.splitext(out)[0] + ".ppm")
    good = os.path.exists(made) and os.path.getsize(made) > 1000
    if made.endswith(".ppm"):
        hdr = open(made, "rb").read(32)
        good = good and hdr.startswith(b"P6\n480 272")
    ok(r.returncode == 0 and good, f"shot: wrote {os.path.basename(made)} ({os.path.getsize(made) if os.path.exists(made) else 0} B)")

    # shot --rot 180 (the test player's part B): an MDJ-900's fb0 holds the frame turned 180 degrees, as its panel scans it (FINDINGS
    # Addendum 60); the picture turned back is the plain one's pixels in reverse order, and differs from it (the test frame is not
    # symmetric). PPM by name: PIL writes it, and so does the fallback without PIL
    def ppm(path):                       # (P6, width, height, the pixels): one whitespace byte after the 255, then the data
        d = open(path, "rb").read(); m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", d)
        return (b"P6", int(m.group(1)), int(m.group(2)), d[m.end():]) if m else None
    p0, p1 = f"{T}/plain.ppm", f"{T}/turned.ppm"
    r0 = client("shot", "127.0.0.1", p0); r1 = client("shot", "127.0.0.1", p1, "--rot", "180")
    a0 = ppm(p0) if os.path.exists(p0) else None; a1 = ppm(p1) if os.path.exists(p1) else None
    px = lambda b: [b[i:i + 3] for i in range(0, len(b), 3)]
    ok(r0.returncode == 0 and r1.returncode == 0 and a0 and a1 and a0[1:3] == a1[1:3] == (W, H) and len(a0[3]) == W * H * 3
       and px(a1[3]) == px(a0[3])[::-1] and a1[3] != a0[3] and "turned 180 degrees" in r1.stdout,
       "shot --rot 180: the picture turned upright, the plain one's pixels in reverse order (an MDJ-900's fb0 holds it turned 180 degrees)")
    r2 = client("shot", "127.0.0.1", f"{T}/x.ppm", "--rot", "90")
    ok(r2.returncode != 0 and not os.path.exists(f"{T}/x.ppm"), "shot --rot 90: refused, nothing written (0 and 180 only)")

    r = client("dmesg", "127.0.0.1")
    if may_read_kernel_log(): ok(r.returncode == 0, "dmesg: the kernel's log")
    else: ok(r.returncode == 1 and r.stdout.strip() == "ERR " + os.strerror(errno.EPERM), "dmesg: a clean refusal (dmesg_restrict: this user may not read the kernel's log)")

    dd = f"{T}/diag"; r = client("diag", "127.0.0.1", dd, timeout=60)
    pulled = sorted(os.listdir(dd)) if os.path.isdir(dd) else []
    got = os.path.isdir(dd) and os.path.exists(f"{dd}/proc_cpuinfo") and os.path.exists(f"{dd}/proc_meminfo") and os.path.exists(f"{dd}/screen.png")
    ok(r.returncode == 0 and got, f"diag: pulled the bring-up set ({len(pulled)} files incl. proc_cpuinfo, proc_meminfo, screen.png)")
finally:
    daemon.send_signal(signal.SIGTERM)
    try: daemon.wait(timeout=3)
    except subprocess.TimeoutExpired: daemon.kill()
    if victim.poll() is None: victim.kill()
    shutil.rmtree(T, ignore_errors=True)
print(f"\n{'ALL NET CLIENT TESTS PASSED' if not fails else 'SOME NET CLIENT TESTS FAILED'} ({fails} failure(s))")
sys.exit(1 if fails else 0)
