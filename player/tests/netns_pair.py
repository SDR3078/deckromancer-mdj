#!/usr/bin/env python3
"""netns_pair.py up|down [A B] — two network namespaces joined by a cable, for the Pro DJ Link interop test (Addendum 55): a veth pair whose
ends are both called eth0 (what the player looks for), 169.254.10.1/16 in A and 169.254.10.2/16 in B (the link-local net a direct cable
between two players ends up on), broadcast 169.254.255.255, both up, and lo up. Root only (namespaces, netlink); Python's standard library
only (raw rtnetlink: no iproute2 on the build machine). The namespaces live at /run/netns/A and /run/netns/B (default mdjA, mdjB): run a
program in one with `nsenter --net=/run/netns/mdjA PROGRAM`. Nothing outside the two namespaces is touched; `down` removes them, and the
pair with them; an `up` that fails partway takes down what it made.
The names are the machine's, and `up` begins with a `down`: so each run takes names of its own (own_names), or two at once would take down each
other's cable. What a run has left that was killed goes with the next `up`.
As a module (tests/prolink_twoaddr.py, FINDINGS Addendum 60): up(a, b, ends) gives the two ends other addresses ((address, prefix,
broadcast) each; the default is the pair above), and add_addr(n, address, prefix, broadcast, scope) gives n's eth0 one more — scope 253
(link) as the stock /zcip.script adds its 169.254/16 address (`ip address add ... scope link`), which the kernel then lists first."""
import os, re, socket, struct, subprocess, sys

NETLINK_ROUTE = 0
RTM_NEWLINK, RTM_NEWADDR = 16, 20
NLM_F_REQUEST, NLM_F_ACK, NLM_F_EXCL, NLM_F_CREATE = 1, 4, 0x200, 0x400
IFLA_IFNAME, IFLA_LINKINFO, IFLA_NET_NS_FD = 3, 18, 28
IFLA_INFO_KIND, IFLA_INFO_DATA, VETH_INFO_PEER = 1, 2, 1
IFA_ADDRESS, IFA_LOCAL, IFA_BROADCAST = 1, 2, 4
IFF_UP = 1
NSDIR = "/run/netns"
# a session through that cable runs by the clock, and so its failure says
IN_REAL_TIME = "about time itself, half a minute between two programs: a busy machine is enough to fail it, ask it again by itself"
ENDS = (("169.254.10.1", 16, "169.254.255.255"), ("169.254.10.2", 16, "169.254.255.255"))


def rta(t, data):
    n = 4 + len(data)
    return struct.pack("=HH", n, t) + data + b"\0" * ((4 - n % 4) % 4)


def ifinfo(index=0, flags=0, change=0):
    return struct.pack("=BxHiII", socket.AF_UNSPEC, 0, index, flags, change)


def request(msgtype, flags, payload):
    s = socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_ROUTE)
    try:
        s.bind((0, 0))
        msg = struct.pack("=IHHII", 16 + len(payload), msgtype, flags | NLM_F_REQUEST | NLM_F_ACK, 1, 0) + payload
        s.send(msg)
        r = s.recv(65536)
        n, t = struct.unpack("=IH", r[:6])
        if t == 2:                                                       # NLMSG_ERROR: 0 is the ACK
            err = struct.unpack("=i", r[16:20])[0]
            if err:
                raise OSError(-err, os.strerror(-err))
    finally:
        s.close()


def ns_path(name):
    return os.path.join(NSDIR, name)


def own_names(*names):
    """the same names, this process's own"""
    return [f"{n}.{os.getpid()}" for n in names]


def left_behind():
    """the own names of processes that are gone"""
    return [n for n in (os.listdir(NSDIR) if os.path.isdir(NSDIR) else []) if (m := re.fullmatch(r"mdj2?[AB]\.(\d+)", n)) and not os.path.exists(f"/proc/{m[1]}")]


def down(*names):
    for n in names:
        p = ns_path(n)
        if os.path.exists(p):
            subprocess.run(["umount", p], stderr=subprocess.DEVNULL)
            os.unlink(p)


def up(a, b, ends=ENDS):
    down(a, b, *left_behind())
    try:
        _up(a, b, ends)
    except BaseException:                                                # anything half made is taken down again (review note)
        down(a, b)
        raise


def newaddr(eth, addr, prefix, bcast, scope=0):
    """eth's address addr/prefix with broadcast bcast and that scope (0 global, 253 link): in the namespace the caller is in"""
    request(RTM_NEWADDR, NLM_F_CREATE | NLM_F_EXCL, struct.pack("=BBBBI", socket.AF_INET, prefix, 0, scope, eth) + rta(IFA_LOCAL, socket.inet_aton(addr))
            + rta(IFA_ADDRESS, socket.inet_aton(addr)) + rta(IFA_BROADCAST, socket.inet_aton(bcast)))


def add_addr(n, addr, prefix, bcast, scope=0):
    """one more address on namespace n's eth0 (a child enters the namespace)"""
    pid = os.fork()
    if pid == 0:
        try:
            fd = os.open(ns_path(n), os.O_RDONLY); os.setns(fd, os.CLONE_NEWNET); os.close(fd)
            newaddr(socket.if_nametoindex("eth0"), addr, prefix, bcast, scope)
            os._exit(0)
        except Exception as e:
            print(f"{n}: {e}", file=sys.stderr); os._exit(1)
    _, st = os.waitpid(pid, 0)
    if st:
        raise SystemExit(f"adding {addr} in {n} failed")


def _up(a, b, ends=ENDS):
    os.makedirs(NSDIR, exist_ok=True)
    for n in (a, b):
        open(ns_path(n), "w").close()
        subprocess.run(["unshare", "--net=" + ns_path(n), "true"], check=True)
    fa, fb = os.open(ns_path(a), os.O_RDONLY), os.open(ns_path(b), os.O_RDONLY)
    try:                                                                 # the pair, created straight into the two namespaces
        peer = ifinfo() + rta(IFLA_IFNAME, b"eth0\0") + rta(IFLA_NET_NS_FD, struct.pack("=I", fb))
        info = rta(IFLA_INFO_KIND, b"veth") + rta(IFLA_INFO_DATA, rta(VETH_INFO_PEER, peer))
        request(RTM_NEWLINK, NLM_F_CREATE | NLM_F_EXCL, ifinfo() + rta(IFLA_IFNAME, b"eth0\0") + rta(IFLA_NET_NS_FD, struct.pack("=I", fa)) + rta(IFLA_LINKINFO, info))
    finally:
        os.close(fa); os.close(fb)
    for n, (addr, prefix, bcast) in ((a, ends[0]), (b, ends[1])):      # inside each: the address, eth0 and lo up (a child per namespace)
        pid = os.fork()
        if pid == 0:
            try:
                fd = os.open(ns_path(n), os.O_RDONLY); os.setns(fd, os.CLONE_NEWNET); os.close(fd)
                eth, lo = socket.if_nametoindex("eth0"), socket.if_nametoindex("lo")
                newaddr(eth, addr, prefix, bcast)
                for i in (eth, lo):
                    request(RTM_NEWLINK, 0, ifinfo(i, IFF_UP, IFF_UP))
                os._exit(0)
            except Exception as e:
                print(f"{n}: {e}", file=sys.stderr); os._exit(1)
        _, st = os.waitpid(pid, 0)
        if st:
            raise SystemExit(f"setting up {n} failed")
    print(f"up: {a} eth0 {ends[0][0]} <-> {b} eth0 {ends[1][0]}")


if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1] not in ("up", "down"):
        print(__doc__); sys.exit(2)
    a, b = (sys.argv[2], sys.argv[3]) if len(sys.argv) >= 4 else ("mdjA", "mdjB")
    (up if sys.argv[1] == "up" else down)(a, b)
