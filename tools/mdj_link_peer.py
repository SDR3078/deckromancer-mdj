#!/usr/bin/env python3
"""mdj_link_peer.py — a laptop on the LINK cable plays "the other MDJ" for the LINK port's own traffic (Addendum 53; beacon version 2 since
Addendum 55), for the first week when only one unit runs our player (BRINGUP §6a: unit A stays stock until unit B has passed every stage).
Tempo, phase and MASTER travel over Pro DJ Link since Addendum 55: tools/mdj_prolink_peer.py plays a CDJ for those.

  listen  [--seconds S]                    print every MDJ heard on the LINK port: name, Pro DJ Link player number, whether it serves its
                                           stick, its track's key and key shift (and answer its pings, so it measures its delay to us)
  stat    HOST PATH                        size and mtime of a file on HOST's stick (the read-only file service, TCP 7011)
  get     HOST PATH OUT                    copy a file from HOST's stick to OUT (e.g. PIONEER/rekordbox/export.pdb)
  --decode HEX                             decode one 72-byte beacon given as hex (the gate cross-checks this codec against mdj_link.h)

Options: --port 7010 (beacons), --tport 7011 (files), --bcast 169.254.255.255 (a direct cable is link-local: give the laptop a
169.254.x.y address, which every OS does by itself when no DHCP answers), --bind 0.0.0.0. The wire format is mdj_link.h's (version 2):
"MDJB" 2, flags (1 serves its stick, 2 has a track), the Pro DJ Link player number, key index, then little-endian id, key shift (one
signed byte, 3 pad), track id, zeros to 44, the name (15) at 44, zeros to 72.
Read-only towards the unit: the file service cannot write, and this tool never asks it to."""
import argparse, os, random, socket, struct, sys, time

FMT = "<4sBBBbIb3xI24x15s13x"              # 72 bytes, mdj_link.h's mdj_link_beacon_encode (version 2)
assert struct.calcsize(FMT) == 72
KEYS = ["Abm", "B", "Ebm", "Gb", "Bbm", "Db", "Fm", "Ab", "Cm", "Eb", "Gm", "Bb", "Dm", "F", "Am", "C",
        "Em", "G", "Bm", "D", "F#m", "A", "C#m", "E"]   # mdj_keyname.h's index order (classic names)


def encode(b):
    flags = (1 if b["serving"] else 0) | (2 if b["has_track"] else 0)
    return struct.pack(FMT, b"MDJB", 2, flags, b["num"], b["key"], b["id"], b["key_shift"], b["track_id"], b["name"].encode()[:15])


def decode(p):
    if len(p) < 72 or p[:4] != b"MDJB" or p[4] != 2:
        return None
    m, ver, flags, num, key, id_, ks, track, name = struct.unpack(FMT, p[:72])
    return dict(id=id_, num=num, serving=bool(flags & 1), has_track=bool(flags & 2), key=key, key_shift=ks, track_id=track,
                name=name.split(b"\0")[0].decode("utf-8", "replace"))


def key_name(k):
    return KEYS[k] if 0 <= k < 24 else "--"


def udp(args):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.bind((args.bind, args.port))
    s.settimeout(0.02)
    return s


def describe(b):
    ks = f"{b['key_shift']:+d}" if b["key_shift"] else ""
    return (f"{b['name'] or hex(b['id'])}: player {b['num'] or '-'} on Pro DJ Link, {'serves its stick' if b['serving'] else 'no stick served'}, "
            f"{'track ' + str(b['track_id']) if b['has_track'] else 'no track'}, key {key_name(b['key'])}{ks}")


def cmd_listen(args):
    s = udp(args); end = time.time() + args.seconds; last = {}; me = random.getrandbits(31) | 1
    while time.time() < end:
        try:
            p, (ip, _) = s.recvfrom(256)
        except socket.timeout:
            continue
        if p[:4] == b"MDJP" and len(p) >= 16:                           # a player measures its delay to us: answer at once
            s.sendto(b"MDJQ" + struct.pack("<I", me) + p[8:16] + struct.pack("<I", 0), (ip, args.port)); continue
        b = decode(p)
        if not b:
            continue
        t = time.time()
        if t - last.get(b["id"], 0) >= 1.0:
            last[b["id"]] = t
            print(f"{time.strftime('%H:%M:%S')} {ip} " + describe(b), flush=True)
    return 0


def tcp_request(host, port, line):
    c = socket.create_connection((host, port), timeout=5)
    c.sendall((line + "\n").encode())
    f = c.makefile("rb")
    return c, f, f.readline().decode().strip()


def cmd_stat(args):
    c, f, r = tcp_request(args.host, args.tport, "STAT " + args.path); c.close()
    print(r); return 0 if r.startswith("OK ") else 1


def cmd_get(args):
    c, f, r = tcp_request(args.host, args.tport, "OPEN " + args.path)
    if not r.startswith("OK "):
        print(r); c.close(); return 1
    size = int(r.split()[1]); got = 0; t = time.monotonic()
    with open(args.out, "wb") as o:
        while got < size:
            n = min(256 * 1024, size - got)
            c.sendall(f"READ {got} {n}\n".encode())
            h = f.readline().decode().strip()
            if not h.startswith("DATA "):
                print("error:", h); c.close(); return 1
            k = int(h.split()[1])
            if k <= 0:
                break
            o.write(f.read(k)); got += k
    c.close(); dt = max(time.monotonic() - t, 1e-6)
    print(f"{args.path}: {got} of {size} bytes in {dt:.2f} s ({got / dt / 1e6:.1f} MB/s)")
    return 0 if got == size else 1


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--port", type=int, default=7010); a.add_argument("--tport", type=int, default=7011)
    a.add_argument("--bcast", default="169.254.255.255"); a.add_argument("--bind", default="0.0.0.0")
    a.add_argument("--decode", metavar="HEX")
    sub = a.add_subparsers(dest="cmd")
    p = sub.add_parser("listen"); p.add_argument("--seconds", type=float, default=1e9)
    p = sub.add_parser("stat"); p.add_argument("host"); p.add_argument("path")
    p = sub.add_parser("get"); p.add_argument("host"); p.add_argument("path"); p.add_argument("out")
    args = a.parse_args()
    if args.decode:
        b = decode(bytes.fromhex(args.decode))
        if not b:
            print("not a beacon"); return 1
        print(" ".join(f"{k}={b[k]}" for k in ("id", "num", "serving", "has_track", "key", "key_shift", "track_id", "name")))
        assert decode(encode(b)) == b, "re-encode"
        return 0
    return {"listen": cmd_listen, "stat": cmd_stat, "get": cmd_get}.get(args.cmd, lambda _: (a.print_help(), 2)[1])(args)


if __name__ == "__main__":
    sys.exit(main())
