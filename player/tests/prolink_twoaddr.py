#!/usr/bin/env python3
"""prolink_twoaddr.py — the player on Pro DJ Link when its interface has more than one address (FINDINGS Addendum 60: the first unit had
its DHCP lease and, from zcip, a link-local 169.254/16 address; it announced on the first, then on the second, and logged its number
"gone (another device claims it)" with no other device on the network).

Two network namespaces joined by a cable (tests/netns_pair.py, mdj2A and mdj2B with this process's number, a pair of its own): the player's eth0 on
192.168.77.1/24 (as from DHCP), tools/mdj_prolink_peer.py listening as player 4 on 192.168.77.2/24 (a CDJ on the DHCP network). The sim
(--net, tests/testdata/sim_twoaddr.txt) plays track A (row 134) for 22 s. At 6 s the test gives the player's eth0 two more addresses: 169.254.77.1/16
with scope link, as the stock /zcip.script adds one (`ip address add ... scope link`: the kernel lists it first, and SIOCGIFADDR, the
first address, moved to it), and 192.168.78.1/24; at 9, 10 and 11 s it sends from 192.168.78.1 the player's own keep-alive (its name, its
MAC, its number 1, that address in it) — a datagram of the player's own from another of its addresses. Checks, each of which the player
before this fix failed:
  - one claim: one "announcing" line, at 192.168.77.1, "we are player 1", and no "our player number ... is" line (the second address
    restarted the claim, and the player's keep-alive from its other address was a device holding its number, given up 1.5 s later);
  - player 4 hears the MDJ as player 1 at 192.168.77.1 throughout: no other address, never gone (on the link-local address the
    player's broadcasts went to 169.254.255.255, which a device on 192.168.77.0/24 drops);
  - the three keep-alives were dropped as the player's own: its statistics say 3 datagrams of ours from another of our addresses.
usage: prolink_twoaddr.py [--arm|--tsan] PLAYER STICK WORKDIR   (root: namespaces; STICK: a stick layout with track 134)
       prolink_twoaddr.py --check WORKDIR   (no root: the checks again on a session already run: WORKDIR's net.out and peer.jsonl)
  --arm: PLAYER is the ARMv5 build, run under qemu-arm-static; --tsan: a ThreadSanitizer build (no ThreadSanitizer report allowed).
Exit code: the number of failed checks; 77 when this machine cannot make namespaces (not root, no unshare/nsenter)."""
import json, os, re, shutil, socket, subprocess, sys, time, fcntl, struct

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)                                             # (python3 -I leaves the script's folder off the path)
sys.dont_write_bytecode = True                                       # (and ignores PYTHONDONTWRITEBYTECODE: no __pycache__ in the tree, which the gate checks)
import netns_pair                                                    # noqa: E402
NA, NB = netns_pair.own_names("mdj2A", "mdj2B")
DHCP, PEER, LL, OTHER = "192.168.77.1", "192.168.77.2", "169.254.77.1", "192.168.78.1"
OWN = re.compile(r"(\d+) datagrams of ours from another of our addresses")


def keepalive(name, dev, mac, ip, peers):
    """a keep-alive as mdj_prolink.h encodes it (mdj_pl_enc_keepalive)"""
    o = bytearray(b"Qspt1WmJOL" + bytes([0x06, 0]) + name.encode()[:20].ljust(20, b"\0") + bytes([1, 2]) + struct.pack(">H", 0x36)).ljust(0x36, b"\0")
    o[0x24] = dev; o[0x25] = 1; o[0x26:0x2c] = mac; o[0x2c:0x30] = socket.inet_aton(ip); o[0x30] = peers; o[0x34] = 1; o[0x35] = 0x64
    return bytes(o)


def in_ns(n, fn):
    """fn() in a child that has entered namespace n; its exit status"""
    pid = os.fork()
    if pid == 0:
        try:
            fd = os.open(netns_pair.ns_path(n), os.O_RDONLY); os.setns(fd, os.CLONE_NEWNET); os.close(fd)
            fn(); os._exit(0)
        except Exception as e:
            print(f"{n}: {e}", file=sys.stderr); os._exit(1)
    return os.waitpid(pid, 0)[1]


def own_keepalives(t0):
    """at 9, 10 and 11 s after t0: the player's own keep-alive from OTHER (in the player's namespace); the child's exit status"""
    def go():
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        mac = fcntl.ioctl(s.fileno(), 0x8927, struct.pack("256s", b"eth0"))[18:24]                        # SIOCGIFHWADDR: the player's MAC
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1); s.bind((OTHER, 0))
        for at in (9.0, 10.0, 11.0):
            time.sleep(max(0.0, t0 + at - time.time()))
            s.sendto(keepalive("MDJ", 1, mac, OTHER, 2), ("192.168.78.255", 50000))
    return in_ns(NA, go)


def check(w, tsan, rc):
    out = open(os.path.join(w, "net.out"), encoding="utf-8", errors="replace").read().splitlines()
    pj = [json.loads(l) for l in open(os.path.join(w, "peer.jsonl"))]
    fails = []
    need = lambda c, m: c or fails.append(m)
    need(rc == 0, f"the sim exited {rc}")
    need(not tsan or not any("ThreadSanitizer" in l for l in out), "ThreadSanitizer reported a race")
    ann = [l for l in out if re.match(r"^prolink: \S+: announcing ", l)]
    need(len(ann) == 1 and ann[0].startswith(f"prolink: {DHCP}: announcing "), f"the player announced {len(ann)} time(s), not once at {DHCP}: {ann[:3]}")
    need(any(l.startswith("prolink: we are player 1 ") for l in out), "the player did not claim number 1")
    lost = [l for l in out if l.startswith("prolink: our player number ")]
    need(not lost, f"the player lost its number: {lost[:3]}")
    m = next((OWN.search(l) for l in out if l.startswith("sim: beat thread: ") and OWN.search(l)), None)   # (the session's figure, at its end)
    need(m is not None and int(m.group(1)) == 3, f"datagrams of ours from another of our addresses: {m.group(1) if m else 'not in the log'} (3 sent)")
    dev = [r for r in pj if r["ev"] == "device" and r.get("number") == 1]
    need(dev and all(r.get("ip") == DHCP for r in dev), f"player 4 heard player 1 at {[r.get('ip') for r in dev]}, not at {DHCP} alone")
    gone = [r for r in pj if r["ev"] == "device_gone" and r.get("number") == 1]
    need(not gone, f"player 4 lost player 1 at {[r['t'] for r in gone]} s")
    if fails:
        print(f"PRO DJ LINK TWO ADDRESSES FAILED ({netns_pair.IN_REAL_TIME}):")
        for f in fails:
            print("  " + f)
        return len(fails)
    print(f"prolink two addresses: player 1 claimed once, at {DHCP}; zcip's {LL} (scope link, listed first) and {OTHER} added at 6 s changed nothing; "
          f"its own keep-alive from {OTHER}, 3 times: dropped as ours ({m.group(1)}); player 4 heard player 1 at {DHCP} throughout, never gone")
    return 0


def main():
    args = sys.argv[1:]
    if args[:1] == ["--check"]:
        return check(args[1], False, 0) if len(args) == 2 else (print(__doc__) or 2)
    arm = args[:1] == ["--arm"]; tsan = args[:1] == ["--tsan"]
    if arm or tsan:
        args = args[1:]
    if len(args) != 3:
        print(__doc__); return 2
    player, stick, w = args
    if os.geteuid() != 0 or not shutil.which("unshare") or not shutil.which("nsenter"):
        print("prolink_twoaddr: needs root, unshare and nsenter (network namespaces): skipped"); return 77
    shutil.rmtree(w, ignore_errors=True); os.makedirs(os.path.join(w, "sysnet", "eth0")); os.makedirs(os.path.join(w, "shots"))
    shutil.copytree(stick, os.path.join(w, "stick"), symlinks=True)
    netns_pair.up(NA, NB, ((DHCP, 24, "192.168.77.255"), (PEER, 24, "192.168.77.255")))
    peer = sim = None; steps = []; rc = None
    try:
        with open(os.path.join(w, "peer.out"), "w") as po, open(os.path.join(w, "net.out"), "w") as so:
            peer = subprocess.Popen(["nsenter", f"--net={netns_pair.ns_path(NB)}", sys.executable, "-I", os.path.join(ROOT, "tools", "mdj_prolink_peer.py"), "--iface", "eth0",
                                     "--number", "4", "--json", os.path.join(w, "peer.jsonl"), "listen", "--seconds", "25"], stdout=po, stderr=subprocess.STDOUT)
            time.sleep(0.3)
            t0 = time.time()
            sim = subprocess.Popen(["nsenter", f"--net={netns_pair.ns_path(NA)}"] + (["qemu-arm-static"] if arm else []) + [player, "--sim", os.path.join(w, "net.raw"),
                                    os.path.join(HERE, "testdata", "sim_twoaddr.txt"), "--stick", os.path.join(w, "stick"), "--shots", os.path.join(w, "shots"),
                                    "--net", os.path.join(w, "sysnet")], stdout=so, stderr=subprocess.STDOUT, cwd=os.path.dirname(HERE))
            time.sleep(max(0.0, t0 + 6.0 - time.time()))                 # 6 s (the claim done at ~4 s): zcip's address, listed first, and one more
            netns_pair.add_addr(NA, LL, 16, "169.254.255.255", 253); netns_pair.add_addr(NA, OTHER, 24, "192.168.78.255"); steps.append("addresses")
            if own_keepalives(t0) == 0: steps.append("keep-alives")    # 9, 10, 11 s: the player's own keep-alive from 192.168.78.1
            rc = sim.wait(timeout=120); peer.wait(timeout=60)
    finally:
        for p in (sim, peer):
            if p is not None and p.poll() is None:                       # (a failed step or a hang: nothing outlives the run)
                p.kill(); p.wait()
        netns_pair.down(NA, NB)
    if steps != ["addresses", "keep-alives"]:
        print(f"PRO DJ LINK TWO ADDRESSES FAILED:\n  the test's own steps done: {steps}"); return 1
    return check(w, tsan, rc)


if __name__ == "__main__":
    sys.exit(main())
