#!/usr/bin/env python3
"""mdj_net.py — the PC side of mdj_netd, the MDJ's LAN debug daemon (FINDINGS Addendum 39). Standard library only
(PIL optional, for PNG screenshots).

  mdj_net.py find [--timeout 5]                 listen for the box's beacon (UDP 7001) and print its address
  mdj_net.py shell  BOX                          root shell (raw mode; `telnet BOX 7000` works just as well)
  mdj_net.py log    BOX                          follow the checker log, the player log and the syslog (kernel)
  mdj_net.py ls     BOX /path                    list a directory on the box
  mdj_net.py get    BOX /path [out]              pull a file (/proc files too; '-' = stdout)
  mdj_net.py put    BOX file /path               push a file (atomic: written to .tmp, then renamed)
  mdj_net.py deploy BOX mdj_player.armv5         push a new player as the override and restart the player (no reflash)
  mdj_net.py restart BOX | kill BOX              restart the running player (the override, if armed, takes over) / plain kill
  mdj_net.py shot   BOX out.png [--rot 180]      screenshot of the visible framebuffer page (PNG with PIL, else .ppm); --rot 180 turns
                                                 it upright on an MDJ-900 (unit types 0x05/0x0d), whose fb0 holds the frame turned
                                                 180 degrees as the panel scans it, the stock app's and the player's alike (FINDINGS
                                                 Addendum 60); 0, the default, saves fb0 as it is
  mdj_net.py dmesg  BOX                          the kernel ring buffer
  mdj_net.py diag   BOX outdir [--rot 180]       pull the standard bring-up set (logs, dmesg, /proc, cards, screenshot, turned as shot's)

The daemon only runs when a file MDJ_NET sits in the root of the stick at boot. BASE port: --base N (default 7000):
shell = BASE, beacon = BASE+1 (UDP), log = BASE+2, files = BASE+3.

Token (Addendum 50): the first line of the MDJ_NET stick file is the shared secret (surrounding whitespace ignored,
at most 255 bytes). Give it here with --token S or --token-file F; shell/log/files then send `AUTH <token>` first.
WITHOUT a token on the stick the daemon fails closed: the shell and the files service (so also deploy/put/restart)
refuse, and only `find` (the beacon) and `log` work. A plain `telnet BOX 7000` works with a token too: type
`AUTH <token>` as the first line.
"""
import argparse, os, socket, struct, sys, time

TOKEN = None   # set in main() from --token / --token-file; when set, shell/log/files send `AUTH <token>\n` first

def _auth(s):
    if TOKEN:
        s.sendall(b"AUTH " + TOKEN.encode() + b"\n")

def _recv_line(s):
    b = b""
    while not b.endswith(b"\n"):
        c = s.recv(1)
        if not c: break
        b += c
    return b.decode("utf-8", "replace").rstrip("\r\n")

def _connect(host, port, timeout=10):
    s = socket.create_connection((host, port), timeout=timeout)
    s.settimeout(None)
    return s

def cmd_find(a):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try: s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    except (AttributeError, OSError): pass
    s.bind(("", a.base + 1)); s.settimeout(0.5)
    seen = {}; t0 = time.time()
    while time.time() - t0 < a.timeout:
        try: data, (ip, _) = s.recvfrom(1024)
        except socket.timeout: continue
        txt = data.decode("utf-8", "replace").strip()
        if not txt.startswith("MDJ-NETD"): continue
        if ip not in seen: print(f"{ip:15s}  {txt}")
        seen[ip] = txt
    if not seen:
        print("no beacon heard. Is MDJ_NET on the stick, is the box on this network (cable + LINK port or an AX88772 dongle), "
              "does the PC's firewall pass UDP %d?" % (a.base + 1)); return 1
    return 0

def cmd_shell(a):
    s = _connect(a.host, a.base)
    if os.name != "posix":
        print("raw terminal mode is Unix-only here; use: telnet %s %d" % (a.host, a.base)); return 2
    import select, termios, tty
    _auth(s)
    fd = sys.stdin.fileno(); old = termios.tcgetattr(fd)
    print(f"connected to {a.host}:{a.base} — Ctrl-] to leave", file=sys.stderr)
    try:
        tty.setraw(fd)
        while True:
            r, _, _ = select.select([s, fd], [], [])
            if s in r:
                d = s.recv(4096)
                if not d: break
                os.write(sys.stdout.fileno(), d)
            if fd in r:
                d = os.read(fd, 1024)
                if not d or b"\x1d" in d: break
                s.sendall(d)
    finally:
        termios.tcsetattr(fd, termios.TCSADRAIN, old); print()
    return 0

def cmd_log(a):
    s = _connect(a.host, a.base + 2)
    _auth(s)
    try:
        while True:
            d = s.recv(4096)
            if not d: break
            sys.stdout.buffer.write(d); sys.stdout.flush()
    except KeyboardInterrupt: pass
    return 0

def _files(host, base, line, timeout=30):
    s = _connect(host, base + 3, timeout)
    _auth(s)
    s.sendall((line + "\n").encode())
    return s

def _read_all(s):
    out = bytearray()
    while True:
        d = s.recv(65536)
        if not d: break
        out += d
    return bytes(out)

def cmd_ls(a):
    s = _files(a.host, a.base, f"LS {a.path}"); st = _recv_line(s)
    if not st.startswith("OK"): print(st); return 1
    sys.stdout.write(_read_all(s).decode("utf-8", "replace")); return 0

def cmd_get(a):
    s = _files(a.host, a.base, f"GET {a.path}"); st = _recv_line(s)
    if not st.startswith("OK"): print(st); return 1
    data = _read_all(s)
    out = a.out or os.path.basename(a.path.rstrip("/")) or "out"
    if out == "-": sys.stdout.buffer.write(data)
    else:
        with open(out, "wb") as f: f.write(data)
        print(f"{len(data)} bytes -> {out}")
    return 0

def _put(host, base, local, remote):
    data = open(local, "rb").read()
    s = _files(host, base, f"PUT {remote} {len(data)}"); st = _recv_line(s)
    if st != "GO": print(st); return None
    s.sendall(data); st = _recv_line(s); s.close()
    print(st); return st.startswith("OK")

def cmd_put(a): return 0 if _put(a.host, a.base, a.file, a.path) else 1

def cmd_restart(a):
    s = _files(a.host, a.base, "RESTART" if a.cmd == "restart" else "KILL"); print(_recv_line(s)); return 0

def cmd_deploy(a):
    if not _put(a.host, a.base, a.file, a.override): return 1
    s = _files(a.host, a.base, "RESTART"); print(_recv_line(s))
    print("the checker respawns the player with the override within ~1 s; `mdj_net.py log` shows it starting. "
          "Three early crashes drop the override and go back to the baked player.")
    return 0

def cmd_shot(a):
    s = _files(a.host, a.base, "SHOT"); st = _recv_line(s)
    if not st.startswith("OK"): print(st); return 1
    _, w, h, bpp, stride = st.split(); w, h, bpp, stride = int(w), int(h), int(bpp), int(stride)
    raw = _read_all(s)
    if bpp != 16: print(f"{bpp} bpp not handled, raw saved"); open(a.out, "wb").write(raw); return 1
    rgb = bytearray(w * h * 3)
    turn = getattr(a, "rot", 0) == 180          # an MDJ-900's fb0: the frame turned 180 degrees, as its panel scans it
    for y in range(h):
        row = raw[y * stride:y * stride + w * 2]
        px = struct.unpack("<%dH" % w, row)
        for x, p in enumerate(px):
            o = ((h - 1 - y) * w + (w - 1 - x)) * 3 if turn else (y * w + x) * 3
            rgb[o] = ((p >> 11) & 31) * 255 // 31; rgb[o + 1] = ((p >> 5) & 63) * 255 // 63; rgb[o + 2] = (p & 31) * 255 // 31
    try:
        from PIL import Image
        Image.frombytes("RGB", (w, h), bytes(rgb)).save(a.out); print(f"{w}x{h} -> {a.out}{' (turned 180 degrees)' if turn else ''}")
    except ImportError:
        out = os.path.splitext(a.out)[0] + ".ppm"
        with open(out, "wb") as f: f.write(b"P6\n%d %d\n255\n" % (w, h)); f.write(rgb)
        print(f"{w}x{h} -> {out} (no PIL for PNG){' (turned 180 degrees)' if turn else ''}")
    return 0

def cmd_dmesg(a):
    s = _files(a.host, a.base, "DMESG"); st = _recv_line(s)
    if not st.startswith("OK"): print(st); return 1
    sys.stdout.write(_read_all(s).decode("utf-8", "replace")); return 0

def cmd_diag(a):
    os.makedirs(a.outdir, exist_ok=True)
    files = ["/tmp/mdj_checker.log", "/tmp/mdj_player.log", "/syslog.log", "/proc/cpuinfo", "/proc/meminfo", "/proc/asound/cards",
             "/proc/asound/pcm", "/proc/devices", "/proc/interrupts", "/proc/modules", "/proc/mounts", "/proc/partitions", "/proc/uptime",
             "/proc/loadavg", "/proc/version", "/proc/cmdline", "/proc/net/dev", "/etc/mdj_build.txt"]
    for p in files:
        s = _files(a.host, a.base, f"GET {p}"); st = _recv_line(s)
        name = p.strip("/").replace("/", "_")
        if st.startswith("OK"):
            d = _read_all(s); open(os.path.join(a.outdir, name), "wb").write(d); print(f"  {p}: {len(d)} bytes")
        else: print(f"  {p}: {st}")
    s = _files(a.host, a.base, "DMESG"); st = _recv_line(s)
    if st.startswith("OK"): open(os.path.join(a.outdir, "dmesg.txt"), "wb").write(_read_all(s)); print("  dmesg: ok")
    for d in ("/dev", "/dev/snd", "/sys/class/net", "/sys/class/sound", "/sys/bus/usb/devices"):
        s = _files(a.host, a.base, f"LS {d}"); st = _recv_line(s)
        if st.startswith("OK"): open(os.path.join(a.outdir, "ls_" + d.strip("/").replace("/", "_") + ".txt"), "wb").write(_read_all(s))
    class A: pass
    sa = A(); sa.host = a.host; sa.base = a.base; sa.out = os.path.join(a.outdir, "screen.png"); sa.rot = a.rot
    try: cmd_shot(sa)
    except Exception as e: print("  screenshot:", e)
    print(f"-> {a.outdir}")
    return 0

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", type=int, default=7000)
    ap.add_argument("--token", help="the shared secret (the contents of the MDJ_NET stick file); sent as AUTH to shell/log/files")
    ap.add_argument("--token-file", dest="token_file", help="read the token from the first line of this file")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("find"); p.add_argument("--timeout", type=float, default=5)
    for c in ("shell", "log", "dmesg"): sub.add_parser(c).add_argument("host")
    p = sub.add_parser("ls"); p.add_argument("host"); p.add_argument("path")
    p = sub.add_parser("get"); p.add_argument("host"); p.add_argument("path"); p.add_argument("out", nargs="?")
    p = sub.add_parser("put"); p.add_argument("host"); p.add_argument("file"); p.add_argument("path")
    p = sub.add_parser("deploy"); p.add_argument("host"); p.add_argument("file"); p.add_argument("--override", default="/tmp/mdj_player.override")
    for c in ("restart", "kill"): sub.add_parser(c).add_argument("host")
    rot = dict(type=int, choices=(0, 180), default=0, help="180: turn the picture upright on an MDJ-900 (its fb0 holds the frame turned 180 degrees)")
    p = sub.add_parser("shot"); p.add_argument("host"); p.add_argument("out", nargs="?", default="screen.png"); p.add_argument("--rot", **rot)
    p = sub.add_parser("diag"); p.add_argument("host"); p.add_argument("outdir", nargs="?", default="mdj_diag"); p.add_argument("--rot", **rot)
    a = ap.parse_args()
    global TOKEN
    if getattr(a, "token", None):
        TOKEN = a.token.strip()
    elif getattr(a, "token_file", None):
        with open(a.token_file) as tf:
            TOKEN = tf.readline().strip()          # the first line, surrounding whitespace trimmed, as the daemon does
    f = {"find": cmd_find, "shell": cmd_shell, "log": cmd_log, "ls": cmd_ls, "get": cmd_get, "put": cmd_put, "deploy": cmd_deploy,
         "restart": cmd_restart, "kill": cmd_restart, "shot": cmd_shot, "dmesg": cmd_dmesg, "diag": cmd_diag}[a.cmd]
    sys.exit(f(a))

if __name__ == "__main__":
    main()
