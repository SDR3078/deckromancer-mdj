#!/usr/bin/env python3
"""pcap_extract.py — the Pro DJ Link datagrams of packet captures, one per line, for tests/prolink_test.c and tests/sync_test.c
(Addendum 55). Reads pcap and pcapng (Ethernet / Linux-cooked / raw IPv4, UDP only); never executes anything from the file.

    pcap_extract.py CAPTURE... > packets.txt
    line: <seconds since the capture's first packet> <source ip> <destination ip> <udp destination port> <payload hex>

Only datagrams that start with the DJ Link magic ("Qspt1WmJOL") on ports 50000-50004 are written. The captures the gate uses
are Deep Symmetry's hardware captures from the dysentery project (EPL-1.0), kept OUTSIDE this tree, under MDJ_REAL/prolink/
(docs/FINDINGS.md Addendum 55): this project ships no capture data."""
import struct, sys
MAGIC = b'Qspt1WmJOL'
def _ipv4_udp(ip):
    if len(ip) < 20 or ip[0] >> 4 != 4 or ip[9] != 17: return None
    ihl = (ip[0] & 15) * 4
    if len(ip) < ihl + 8: return None
    sp, dp, ln = struct.unpack('>HHH', ip[ihl:ihl + 6])
    if ln < 8: return None
    return '.'.join(map(str, ip[12:16])), '.'.join(map(str, ip[16:20])), dp, bytes(ip[ihl + 8:ihl + ln])
def _frame(fr, linktype):
    if linktype == 1:
        if len(fr) < 14: return None
        et = struct.unpack('>H', fr[12:14])[0]; off = 14
        if et == 0x8100 and len(fr) >= 18: et = struct.unpack('>H', fr[16:18])[0]; off = 18
        return _ipv4_udp(fr[off:]) if et == 0x0800 else None
    if linktype == 113:
        return _ipv4_udp(fr[16:]) if len(fr) >= 16 and struct.unpack('>H', fr[14:16])[0] == 0x0800 else None
    if linktype in (12, 14, 101): return _ipv4_udp(fr)
    return None
def packets(path):
    d = open(path, 'rb').read()
    m = d[:4]
    if m in (b'\xd4\xc3\xb2\xa1', b'\xa1\xb2\xc3\xd4', b'\x4d\x3c\xb2\xa1', b'\xa1\xb2\x3c\x4d'):
        e = '<' if m in (b'\xd4\xc3\xb2\xa1', b'\x4d\x3c\xb2\xa1') else '>'; nano = m in (b'\x4d\x3c\xb2\xa1', b'\xa1\xb2\x3c\x4d')
        lt = struct.unpack(e + 'I', d[20:24])[0]; p = 24
        while p + 16 <= len(d):
            ts, tf, cl, _ = struct.unpack(e + 'IIII', d[p:p + 16]); p += 16; fr = d[p:p + cl]; p += cl
            r = _frame(fr, lt)
            if r: yield (ts + tf / (1e9 if nano else 1e6),) + r
        return
    if m != b'\x0a\x0d\x0d\x0a': raise SystemExit('pcap_extract: not a pcap or pcapng file: ' + path)
    p = 0; e = '<'; links = []; res = []
    while p + 12 <= len(d):
        bt = struct.unpack(e + 'I', d[p:p + 4])[0]
        if bt == 0x0a0d0d0a: e = '<' if d[p + 8:p + 12] == b'\x4d\x3c\x2b\x1a' else '>'
        bl = struct.unpack(e + 'I', d[p + 4:p + 8])[0]
        if bl < 12 or p + bl > len(d): break
        body = d[p + 8:p + bl - 4]
        if bt == 1 and len(body) >= 8:
            links.append(struct.unpack(e + 'H', body[:2])[0]); r = 1e-6; o = 8
            while o + 4 <= len(body):
                oc, ol = struct.unpack(e + 'HH', body[o:o + 4])
                if oc == 0: break
                if oc == 9 and ol >= 1: v = body[o + 4]; r = 2.0 ** -(v & 0x7f) if v & 0x80 else 10.0 ** -v
                o += 4 + ((ol + 3) & ~3)
            res.append(r)
        elif bt == 6 and len(body) >= 20:
            iface, th, tl, cl, _ = struct.unpack(e + 'IIIII', body[:20])
            if iface < len(links):
                r = _frame(body[20:20 + cl], links[iface])
                if r: yield (((th << 32) | tl) * res[iface],) + r
        p += bl
if __name__ == '__main__':
    for path in sys.argv[1:]:
        t0 = None
        for ts, src, dst, dp, pl in packets(path):
            if pl[:10] != MAGIC or not 50000 <= dp <= 50004: continue
            if t0 is None: t0 = ts
            print('%.6f %s %s %d %s' % (ts - t0, src, dst, dp, pl.hex()))
