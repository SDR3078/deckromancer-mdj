#!/usr/bin/env python3
"""mdj_prolink_peer.py — a laptop on the LINK cable (or a test namespace) plays a CDJ on Pro DJ Link (Addendum 55): for bring-up while only one
unit runs our player, and for tests/prolink_interop.py, which runs it against the player in a pair of network namespaces.

  listen [--seconds S]                 join as player --number (default 4: out of the way of the MDJ's 1-3) and print every device heard:
                                       its number, name, address, tempo, pitch, play state, MASTER/SYNC flags, beats
  player --bpm 128 [--master] [--key C] [--seconds S] [--request-at T] [--ctl-at T:N:CMD ...]
                                       be a playing CDJ: claim the number, keep-alives, a status every 200 ms to every device, a beat packet at
                                       each of its beats (a steady clock), MASTER if --master; answer a takeover request with a yield (the
                                       handoff field names the asker, who then takes it; we drop when it asserts), take master when a master
                                       names us, obey sync control (01: ask the master for it). --request-at T: our MASTER button at T s (a
                                       request to whoever is master). --ctl-at T:N:CMD: a mixer's touch screen: sync control CMD (0x10 on,
                                       0x20 off, 0x01 master) to player N at T s. Once a second, for every player: its state and where its
                                       beat packets land against our beat clock (ms; kernel receive time) — what a CDJ following us would hear.
  --decode-status HEX / --decode-beat HEX   decode one of our player's packets (the gate checks this codec against mdj_prolink.h's)

Options: --iface eth0 (address, broadcast and MAC from it; else --ip/--bcast/--mac), --number N (1-4), --name "CDJ-2000nexus",
--json FILE (one JSON object per line: events and the per-second report). Read-only towards the unit: it only sends what a CDJ sends.
The wire format is mdj_prolink.h's description of the protocol (Deep Symmetry's analysis, checked against real captures there), written
again here in Python."""
import argparse, fcntl, json, os, socket, struct, sys, threading, time

MAGIC = b"Qspt1WmJOL"
P_ANN, P_BEAT, P_STATUS = 50000, 50001, 50002
SO_TIMESTAMPNS = 35
KEYS = ["Abm", "B", "Ebm", "Gb", "Bbm", "Db", "Fm", "Ab", "Cm", "Eb", "Gm", "Bb", "Dm", "F", "Am", "C",
        "Em", "G", "Bm", "D", "F#m", "A", "C#m", "E"]   # mdj_keyname.h's index order (classic names)


def name20(s):
    return s.encode("ascii", "replace")[:20].ljust(20, b"\0")


def hdr_ann(kind, name, structure, length):
    return bytearray(MAGIC + bytes([kind, 0]) + name20(name) + bytes([1, structure]) + struct.pack(">H", length)).ljust(length, b"\0")


def hdr_st(kind, name, subtype, dev, length):
    return bytearray(MAGIC + bytes([kind]) + name20(name) + bytes([1, subtype, dev]) + struct.pack(">H", length - 0x24)).ljust(length, b"\0")


def enc_hello(name):
    o = hdr_ann(0x0a, name, 4, 0x26); o[0x24] = 1; o[0x25] = 0x40; return bytes(o)


def enc_claim1(name, n, mac):
    o = hdr_ann(0x00, name, 3, 0x2c); o[0x24] = n; o[0x25] = 1; o[0x26:0x2c] = mac; return bytes(o)


def enc_claim2(name, ip, mac, dev, n):
    o = hdr_ann(0x02, name, 3, 0x32); o[0x24:0x28] = socket.inet_aton(ip); o[0x28:0x2e] = mac; o[0x2e] = dev; o[0x2f] = n; o[0x30] = 1; o[0x31] = 2
    return bytes(o)


def enc_claim3(name, dev, n):
    o = hdr_ann(0x04, name, 3, 0x26); o[0x24] = dev; o[0x25] = n; return bytes(o)


def enc_keepalive(name, dev, mac, ip, peers):
    o = hdr_ann(0x06, name, 2, 0x36); o[0x24] = dev; o[0x25] = 1; o[0x26:0x2c] = mac; o[0x2c:0x30] = socket.inet_aton(ip); o[0x30] = peers; o[0x34] = 1; o[0x35] = 0x64
    return bytes(o)


def enc_conflict(name, dev, ip):
    o = hdr_ann(0x08, name, 2, 0x29); o[0x24] = dev; o[0x25:0x29] = socket.inet_aton(ip); return bytes(o)


def enc_master_req(name, dev):
    o = hdr_st(0x26, name, 0, dev, 0x28); o[0x27] = dev; return bytes(o)


def enc_master_resp(name, dev, yield_):
    o = hdr_st(0x27, name, 0, dev, 0x2c); o[0x27] = dev; o[0x2b] = 1 if yield_ else 0; return bytes(o)


def enc_sync_ctl(name, dev, cmd):
    o = hdr_st(0x2a, name, 0, dev, 0x2c); o[0x27] = dev; o[0x2b] = cmd; return bytes(o)


def enc_beat(name, dev, beat_ms, bb, pitch_raw, bpm100):
    """beat_ms: one beat at +0 % in ms; bb: the beat in the bar (1..4)"""
    o = hdr_st(0x28, name, 0, dev, 0x60); kbar = 5 - bb
    for off, k in ((0x24, 1), (0x28, 2), (0x2c, kbar), (0x30, 4), (0x34, kbar + 4), (0x38, 8)):
        o[off:off + 4] = struct.pack(">I", int(round(k * beat_ms)))
    o[0x3c:0x54] = b"\xff" * 0x18; o[0x54:0x58] = struct.pack(">I", pitch_raw); o[0x5a:0x5c] = struct.pack(">H", bpm100); o[0x5c] = bb; o[0x5f] = dev
    return bytes(o)


def enc_status(name, st):
    """the CDJ-2000nexus status layout (0x11c bytes) with st's values"""
    o = hdr_st(0x0a, name, 4, st["dev"], 0x11c); o[0x24] = st["dev"]; o[0x27] = 0   # A: always 0 in the 0x11c status
    if st["has_track"]:
        o[0x28] = st["dev"]; o[0x29] = 3; o[0x2a] = 1; o[0x2c:0x30] = struct.pack(">I", st["track_id"])
    o[0x68] = 1; o[0x6a] = 4; o[0x6b] = 4; o[0x6f] = 4; o[0x73] = 4
    o[0x7b] = (3 if st["playing"] else 5) if st["has_track"] else 0; o[0x7c:0x80] = b"1.00"
    o[0x84:0x88] = struct.pack(">I", st["sync_n"])
    o[0x89] = 0x84 | (0x40 if st["playing"] else 0) | (0x20 if st["master"] else 0) | (0x10 if st["sync"] else 0)
    o[0x8a] = 0xff; o[0x8b] = 0xfa if st["playing"] else 0xfe   # P2 of the 0x11c status (0x7a/0x7e: the 0xd4 one)
    pr = struct.pack(">I", st["pitch_raw"]); o[0x8c:0x90] = pr; o[0x90:0x92] = struct.pack(">H", 0x8000 if st["has_track"] else 0x7fff)
    o[0x92:0x94] = struct.pack(">H", st["bpm100"] if st["has_track"] else 0xffff); o[0x94:0x98] = b"\x7f\xff\xff\xff"
    o[0x98:0x9c] = pr if st["playing"] else b"\0\0\0\0"; o[0x9d] = (9 if st["playing"] else 1) if st["has_track"] else 0
    o[0x9e] = 1 if st["master"] else 0; o[0x9f] = st["mh"]; o[0xa0:0xa4] = struct.pack(">I", st["beat"]); o[0xa4:0xa6] = b"\x01\xff"; o[0xa6] = st["bb"]
    o[0xb6] = 1; o[0xc0:0xc4] = pr; o[0xc4:0xc8] = pr if st["playing"] else b"\0\0\0\0"; o[0xc8:0xcc] = struct.pack(">I", st["packet"])
    o[0xcc] = 0x0f; o[0xcd] = 0x01; o[0xd0:0xde] = bytes([0x12, 0x34, 0x56, 0x78, 0, 0, 0, 1, 1, 1, 1, 1, 2, 1]); o[0x113] = 5
    return bytes(o)


def parse(p, port):
    """a datagram -> dict, or None"""
    if len(p) < 0x24 or p[:10] != MAGIC:
        return None
    kind = p[0x0a]
    if port == P_ANN:
        d = dict(port=port, kind=kind, name=p[0x0c:0x20].split(b"\0")[0].decode("ascii", "replace"))
        if kind == 0x06 and len(p) >= 0x35:
            d.update(dev=p[0x24], mac=p[0x26:0x2c], ip=socket.inet_ntoa(p[0x2c:0x30]), devtype=p[0x34])
        elif kind in (0x02,) and len(p) >= 0x32:
            d.update(dev=p[0x2e], n=p[0x2f])
        elif kind in (0x04, 0x05, 0x08) and len(p) >= 0x26:
            d.update(dev=p[0x24])
        return d
    d = dict(port=port, kind=kind, name=p[0x0b:0x1f].split(b"\0")[0].decode("ascii", "replace"), sub=p[0x20], dev=p[0x21])
    if port == P_BEAT:
        if kind == 0x28 and len(p) >= 0x60:
            d.update(next_beat=struct.unpack(">I", p[0x24:0x28])[0], second_beat=struct.unpack(">I", p[0x28:0x2c])[0], next_bar=struct.unpack(">I", p[0x2c:0x30])[0],
                     fourth_beat=struct.unpack(">I", p[0x30:0x34])[0], second_bar=struct.unpack(">I", p[0x34:0x38])[0], eighth_beat=struct.unpack(">I", p[0x38:0x3c])[0],
                     pitch=struct.unpack(">I", p[0x54:0x58])[0], bpm100=struct.unpack(">H", p[0x5a:0x5c])[0], bb=p[0x5c])
        elif kind in (0x26, 0x27, 0x2a) and len(p) >= 0x28:
            d.update(who=p[0x27] or p[0x21])
            if kind in (0x27, 0x2a) and len(p) >= 0x2c:
                d.update(arg=p[0x2b])
        return d
    if port == P_STATUS and kind == 0x0a and len(p) >= 0xcc:
        d.update(track_dev=p[0x28], slot=p[0x29], ttype=p[0x2a], track_id=struct.unpack(">I", p[0x2c:0x30])[0], p1=p[0x7b], fw=p[0x7c:0x80].decode("ascii", "replace"),
                 sync_n=struct.unpack(">I", p[0x84:0x88])[0], flags=p[0x89], p2=p[0x8b], pitch1=struct.unpack(">I", p[0x8c:0x90])[0], mv=struct.unpack(">H", p[0x90:0x92])[0],
                 bpm100=struct.unpack(">H", p[0x92:0x94])[0], pitch2=struct.unpack(">I", p[0x98:0x9c])[0], p3=p[0x9d], mm=p[0x9e], mh=p[0x9f],
                 beat=struct.unpack(">I", p[0xa0:0xa4])[0], cue=struct.unpack(">H", p[0xa4:0xa6])[0], bb=p[0xa6], pitch3=struct.unpack(">I", p[0xc0:0xc4])[0],
                 pitch4=struct.unpack(">I", p[0xc4:0xc8])[0], packet=struct.unpack(">I", p[0xc8:0xcc])[0], length=len(p))
        return d
    if port == P_STATUS and kind == 0x29 and len(p) >= 0x38:
        d.update(mixer=True, flags=p[0x27], pitch1=struct.unpack(">I", p[0x28:0x2c])[0], bpm100=struct.unpack(">H", p[0x2e:0x30])[0], mh=p[0x36], bb=p[0x37])
        return d
    return d


def iface_info(ifname):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        req = struct.pack("256s", ifname.encode()[:15])
        ip = socket.inet_ntoa(fcntl.ioctl(s.fileno(), 0x8915, req)[20:24])        # SIOCGIFADDR
        bc = socket.inet_ntoa(fcntl.ioctl(s.fileno(), 0x8919, req)[20:24])        # SIOCGIFBRDADDR
        mac = fcntl.ioctl(s.fileno(), 0x8927, req)[18:24]                         # SIOCGIFHWADDR
        return ip, bc, mac
    finally:
        s.close()


class Peer:
    def __init__(self, a):
        self.a = a; self.name = a.name; self.num = a.number
        if a.iface:
            self.ip, self.bcast, self.mac = iface_info(a.iface)
        else:
            self.ip, self.bcast = a.ip, a.bcast; self.mac = bytes.fromhex(a.mac.replace(":", ""))
        self.socks = {}
        for port in (P_ANN, P_BEAT, P_STATUS):
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)          # (no SO_REUSEADDR: a second program on the port would take our unicast)
            s.setsockopt(socket.SOL_SOCKET, SO_TIMESTAMPNS, 1); s.bind(("0.0.0.0", port)); s.setblocking(False)
            self.socks[port] = s
        self.lock = threading.Lock(); self.run = True
        self.devices = {}        # num -> dict(name, ip, seen)
        self.players = {}        # num -> last status dict (+ seen)
        self.offsets = {}        # num -> [(t, offset_ms)] of its beat packets against our clock
        self.beat_times = {}     # num -> [arrival times]
        self.master = False; self.sync = False; self.mh = 0xff; self.sync_n = 0; self.packet = 0; self.claimed = False
        self.playing = True; self.has_track = True; self.bpm = a.bpm if hasattr(a, "bpm") else 120.0
        self.t0 = time.monotonic() + 0.5; self.events = []; self.status_now = False
        self.jf = open(a.json, "w") if a.json else None
        self.req_out = None

    def log(self, what, _quiet=False, **kw):
        rec = dict(t=round(time.monotonic() - self.start, 3), ev=what, **kw)
        if self.jf:
            self.jf.write(json.dumps(rec) + "\n"); self.jf.flush()
        if not _quiet:
            print(f"{rec['t']:8.3f} {what} " + " ".join(f"{k}={v}" for k, v in kw.items()), flush=True)

    def send(self, port, ip, data):
        try:
            self.socks[port].sendto(data, (ip, port))
        except OSError as e:
            self.log("send_error", port=port, ip=ip, err=str(e))

    def claim(self):
        """the three-stage claim of our number, 300 ms apart, as a CDJ does"""
        for i in range(3):
            self.send(P_ANN, self.bcast, enc_hello(self.name)); time.sleep(0.3)
        for i in range(3):
            self.send(P_ANN, self.bcast, enc_claim1(self.name, i + 1, self.mac)); time.sleep(0.3)
        for i in range(3):
            self.send(P_ANN, self.bcast, enc_claim2(self.name, self.ip, self.mac, self.num, i + 1)); time.sleep(0.3)
        for i in range(3):
            self.send(P_ANN, self.bcast, enc_claim3(self.name, self.num, i + 1)); time.sleep(0.3)
        self.claimed = True; self.log("claimed", number=self.num, ip=self.ip)

    def beat_len(self):
        return 60.0 / self.bpm

    def beat_index(self, t):
        return int((t - self.t0) // self.beat_len())

    def status(self):
        now = time.monotonic(); k = self.beat_index(now)
        return dict(dev=self.num, playing=self.playing, has_track=self.has_track, master=self.master, sync=self.sync, mh=self.mh, sync_n=self.sync_n,
                    pitch_raw=0x100000, bpm100=int(round(self.bpm * 100)), beat=max(k + 1, 0), bb=(k % 4) + 1 if k >= 0 else 0, track_id=1, packet=self.packet)

    def rx_loop(self):
        import select
        while self.run:
            r, _, _ = select.select(list(self.socks.values()), [], [], 0.05)
            for s in r:
                port = s.getsockname()[1]
                try:
                    data, anc, flags, addr = s.recvmsg(1024, socket.CMSG_SPACE(16))
                except BlockingIOError:
                    continue
                mono = time.monotonic(); t = mono
                for lvl, typ, cd in anc:
                    if lvl == socket.SOL_SOCKET and typ == SO_TIMESTAMPNS and len(cd) >= 16:
                        sec, ns = struct.unpack("=qq", cd[:16]); t = sec + ns / 1e9 + (mono - time.time())   # the kernel's receive time on our monotonic clock
                if addr[0] == self.ip:
                    continue
                m = parse(data, port)
                if m:
                    with self.lock:
                        self.handle(m, addr[0], t)

    def handle(self, m, ip, t):
        if m["port"] == P_ANN:
            if m["kind"] == 0x06 and "dev" in m:
                new = m["dev"] not in self.devices
                self.devices[m["dev"]] = dict(name=m["name"], ip=m.get("ip", ip), seen=t)
                if new:
                    self.log("device", number=m["dev"], name=m["name"], ip=m.get("ip", ip), devtype=m.get("devtype"))
                if m["dev"] == self.num and self.claimed:
                    self.log("conflict", number=m["dev"], ip=ip)
            elif m["kind"] in (0x02, 0x04) and m.get("dev") == self.num and self.claimed:
                self.send(P_ANN, ip, enc_conflict(self.name, self.num, self.ip)); self.log("defended", number=self.num, against=ip)   # our number: a conflict back
            return
        if m["port"] == P_STATUS:
            if "flags" not in m or m["dev"] == self.num:
                return
            prev = self.players.get(m["dev"])
            m["seen"] = t; m["ip"] = ip; self.players[m["dev"]] = m
            pm = bool(m["flags"] & 0x20) or (not m.get("mixer") and m.get("mm", 0) > 0)
            if prev is None or bool(prev["flags"] & 0x20) != bool(m["flags"] & 0x20) or bool(prev["flags"] & 0x10) != bool(m["flags"] & 0x10) or prev.get("mh") != m.get("mh"):
                self.log("status", number=m["dev"], name=m["name"], master=int(pm), sync=int(bool(m["flags"] & 0x10)), playing=int(bool(m["flags"] & 0x40)),
                         mh=m.get("mh"), sync_n=m.get("sync_n"), bpm=m.get("bpm100", 0) / 100, pitch=round((m.get("pitch1", 0x100000) / 0x100000 - 1) * 100, 3),
                         p1=m.get("p1"), beat=m.get("beat"), length=m.get("length"))
            # the handoff
            if pm and m.get("mh") == self.num and not self.master:
                self.master = True; self.mh = 0xff; self.req_out = None; self.status_now = True; self.log("master_taken", named_by=m["dev"])
            elif self.master and self.mh == m["dev"] and pm and m.get("mh") != self.num:
                self.master = False; self.mh = 0xff; self.sync_n = max([p.get("sync_n", 0) for p in self.players.values()] + [self.sync_n]) + 1
                self.status_now = True; self.log("master_dropped", to=m["dev"])
            return
        if m["port"] == P_BEAT:
            k = m["kind"]
            if k == 0x28 and "bb" in m:
                L = self.beat_len(); off = ((t - self.t0) % L); off = off - L if off > L / 2 else off
                self.offsets.setdefault(m["dev"], []).append((t, off * 1000.0)); self.beat_times.setdefault(m["dev"], []).append((t, m))
                self.log("rx_beat", _quiet=True, frm=m["dev"], at=round(t - self.start, 4), next_ms=m.get("next_beat"), bb=m.get("bb"))   # (--json only: every beat, for gaps)
            elif k == 0x26:
                self.log("rx_request", frm=m["who"])
                if self.master and m["who"] != self.num:
                    self.mh = m["who"]; self.send(P_BEAT, ip, enc_master_resp(self.name, self.num, True)); self.status_now = True; self.log("tx_yield", to=m["who"])
            elif k == 0x27:
                self.log("rx_response", frm=m["who"], yield_=m.get("arg"))
            elif k == 0x2a:
                cmd = m.get("arg"); self.log("rx_sync_control", frm=m["who"], cmd=cmd)
                if cmd == 0x10:
                    self.sync = True
                elif cmd == 0x20:
                    self.sync = False
                elif cmd == 0x01:
                    self.press_master()
                self.status_now = True

    def master_peer(self):
        for n, p in self.players.items():
            if p["flags"] & 0x20 and time.monotonic() - p["seen"] < 3:
                return n
        return None

    def press_master(self):
        if self.master:
            return
        m = self.master_peer()
        if m is None:
            self.master = True; self.mh = 0xff; self.status_now = True; self.log("master_taken", named_by=0)
        else:
            self.req_out = m; self.send(P_BEAT, self.players[m]["ip"], enc_master_req(self.name, self.num)); self.log("tx_request", to=m)

    def beat_thread(self):
        while self.run:
            k = self.beat_index(time.monotonic()) + 1; due = self.t0 + k * self.beat_len()
            while self.run:
                left = due - time.monotonic()
                if left <= 0:
                    break
                time.sleep(left - 0.002 if left > 0.003 else 0)
            if not self.run:
                break
            if self.playing and self.claimed:
                self.send(P_BEAT, self.bcast, enc_beat(self.name, self.num, 60000.0 / self.bpm, (k % 4) + 1, 0x100000, int(round(self.bpm * 100))))

    def report(self):
        rep = {}
        for n, p in sorted(self.players.items()):
            offs = [o for (t, o) in self.offsets.get(n, []) if time.monotonic() - t < 1.0]
            bts = [t for (t, m) in self.beat_times.get(n, []) if time.monotonic() - t < 3.0]
            iv = [(b - a) * 1000 for a, b in zip(bts, bts[1:])]
            rep[n] = dict(name=p["name"], master=int(bool(p["flags"] & 0x20)), sync=int(bool(p["flags"] & 0x10)), playing=int(bool(p["flags"] & 0x40)),
                          eff_bpm=round(p.get("bpm100", 0) * p.get("pitch1", 0x100000) / 0x100000 / 100, 3) if p.get("bpm100", 0xffff) != 0xffff else 0,
                          mh=p.get("mh"), offsets_ms=[round(o, 2) for o in offs], beat_iv_ms=[round(x, 2) for x in iv[-4:]])
        self.log("report", me=dict(master=int(self.master), mh=self.mh, sync_n=self.sync_n), players=rep)


def cmd_player(a, listen=False):
    p = Peer(a); p.start = time.monotonic()
    if listen:
        p.playing = False; p.has_track = False
    p.master = bool(getattr(a, "master", False)); p.log("start", number=p.num, ip=p.ip, bcast=p.bcast, bpm=p.bpm, master=int(p.master))
    threading.Thread(target=p.rx_loop, daemon=True).start()
    p.claim()
    threading.Thread(target=p.beat_thread, daemon=True).start()
    end = time.monotonic() + a.seconds; next_ka = 0; next_st = 0; next_rep = time.monotonic() + 1
    todo = []
    if getattr(a, "request_at", None) is not None:
        todo.append((p.start + a.request_at, "request", None))
    for c in getattr(a, "ctl_at", None) or []:
        t, n, cmd = c.split(":"); todo.append((p.start + float(t), "ctl", (int(n), int(cmd, 0))))
    while time.monotonic() < end:
        now = time.monotonic()
        with p.lock:
            for item in [x for x in todo if x[0] <= now]:
                todo.remove(item)
                if item[1] == "request":
                    p.press_master()
                elif item[1] == "ctl":
                    n, cmd = item[2]
                    if n in p.players:
                        p.send(P_BEAT, p.players[n]["ip"], enc_sync_ctl(p.name, p.num, cmd)); p.log("tx_sync_control", to=n, cmd=cmd)
            if now >= next_ka:
                next_ka = now + 2.0; p.send(P_ANN, p.bcast, enc_keepalive(p.name, p.num, p.mac, p.ip, len(p.devices) + 1))
                for n in [n for n, d in p.devices.items() if now - d["seen"] > 8]:
                    p.log("device_gone", number=n); del p.devices[n]
            if not listen and (now >= next_st or p.status_now):
                next_st = now + 0.2; p.status_now = False; p.packet += 1; st = enc_status(p.name, p.status())
                for n, d in p.devices.items():
                    p.send(P_STATUS, d["ip"], st)
            if p.req_out is not None and p.master_peer() is None and not p.master:
                p.req_out = None
            if now >= next_rep:
                next_rep += 1.0; p.report()
        time.sleep(0.005)
    p.run = False; time.sleep(0.1); p.log("end")
    return 0


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--iface"); a.add_argument("--ip", default="169.254.1.1"); a.add_argument("--bcast", default="169.254.255.255")
    a.add_argument("--mac", default="02:00:00:00:00:01"); a.add_argument("--number", type=int, default=4); a.add_argument("--name", default="CDJ-2000nexus")
    a.add_argument("--json"); a.add_argument("--decode-status", metavar="HEX"); a.add_argument("--decode-beat", metavar="HEX")
    sub = a.add_subparsers(dest="cmd")
    p = sub.add_parser("listen"); p.add_argument("--seconds", type=float, default=1e9)
    p = sub.add_parser("player"); p.add_argument("--bpm", type=float, default=128.0); p.add_argument("--master", action="store_true"); p.add_argument("--key", default="")
    p.add_argument("--seconds", type=float, default=1e9); p.add_argument("--request-at", type=float); p.add_argument("--ctl-at", action="append")
    args = a.parse_args()
    if args.decode_status or args.decode_beat:
        m = parse(bytes.fromhex(args.decode_status or args.decode_beat), P_STATUS if args.decode_status else P_BEAT)
        if not m:
            print("not a Pro DJ Link packet"); return 1
        print(" ".join(f"{k}={m[k]}" for k in sorted(m)))
        return 0
    if args.cmd not in ("listen", "player"):
        a.print_help(); return 2
    if not 1 <= args.number <= 4:
        print("--number must be 1..4"); return 2
    return cmd_player(args, listen=args.cmd == "listen")


if __name__ == "__main__":
    sys.exit(main())
