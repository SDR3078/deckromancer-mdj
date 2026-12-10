#!/usr/bin/env python3
"""
sbv2_pack.py — rebuild a flashable Freescale SB v2 (.gci) after modifying the
decrypted boot section. Inverse of sbv2_unpack.py; mirrors Rockbox sb.c crypto.

Design (the only supported path: same size):
  The key-dictionary CBC-MAC covers only the header + section-header table, NOT
  the section payload, and the wrapped DEK depends only on DEK+KEK+IV. So a
  same-SIZE change to the section data leaves the whole header, the section-header
  table, and BOTH key-dictionary slots valid *verbatim* (including the original's
  secret slot). We therefore reuse the original DEK, copy everything, re-encrypt
  the (modified) section, and recompute the file's final SHA-1 trailer. Result for
  an unmodified section == the original file, byte for byte.

  A size change is REFUSED: the SB v2 IV is the first 16 bytes of the header
  SHA-1, so any header change (sizes) changes the IV, which would require
  re-encrypting everything and re-MACing the key dictionary — impossible for the
  original's secret (non-zero-key) slot. The builders keep the section size
  identical (the initramfs is zero-padded to its original compressed length).

The ROM rules every output is checked against before pack() returns (fail closed):
  * header SHA-1      = SHA1(file[0x14 : header_sz*16]) stored at file[0:20]
  * DEK               = unwraps with the zero KEK (CBC-MAC over header+section headers)
  * every boot command's byte 0 = (0x5a + sum(bytes 1..15)) & 0xff   <- Freescale elftosb
      BootCommand::calculateChecksum seeds the sum with 0x5a; Rockbox sb.c does the same;
      all 91 commands of the stock 6.10 image follow it. (Before Addendum 42 the builders
      used a plain sum on the rewritten LOAD — the ROM would have refused the image.)
  * every LOAD's CRC  = CRC-32/MPEG-2 over its data rounded up to 16 bytes, as stored
  * final trailer     = AES-CBC(DEK, IV=header[0:16]) of SHA1(file[:-32]) + 12 pad bytes
      (before Addendum 42 the stock trailer was copied verbatim — stale after any edit)

Usage:
  sbv2_pack.py ORIG.gci --selftest
  sbv2_pack.py ORIG.gci --check IMAGE.gci [IMAGE.gci ...]
Images are built only by build_instrument_fw.py / build_player_fw.py (through initramfs_rebuild.append_and_pack), which
add the checks pack() alone can't make (stock input, nothing but the initramfs changed): there is no command line here
that writes an image.
"""
import sys, struct, hashlib, argparse
from Crypto.Cipher import AES

BLK = 16
OPS = {0: 'NOP', 1: 'TAG', 2: 'LOAD', 3: 'FILL', 4: 'JUMP', 5: 'CALL', 6: 'MODE'}

def u16(b,o): return struct.unpack_from('<H',b,o)[0]
def u32(b,o): return struct.unpack_from('<I',b,o)[0]

def parse(d):
    h = dict(
        image_blocks=u32(d,0x1c), boot_tag_off=u32(d,0x20),
        nr_keys=u16(d,0x28), key_dict_off=u16(d,0x2a),
        header_sz=u16(d,0x2c), nr_sec=u16(d,0x2e), sec_hdr_sz=u16(d,0x30))
    h['IV']=d[:16]
    assert d[0x14:0x18]==b'STMP', "not an SB image"
    return h

def unwrap_dek(d,h,kek=bytes(16)):
    mac = AES.new(kek,AES.MODE_CBC,bytes(16)).encrypt(d[:(h['header_sz']+h['nr_sec'])*BLK])[-16:]
    for i in range(h['nr_keys']):
        o=h['key_dict_off']*BLK+i*32
        if d[o:o+16]==mac:
            return AES.new(kek,AES.MODE_CBC,h['IV']).decrypt(d[o+16:o+32]), i
    return None, None

def section_region(d,h):
    """Return (start, size_bytes) of the single bootable section's data."""
    off=h['boot_tag_off']*BLK
    IV=h['IV']
    # decrypt BTAG with the DEK to read its length
    dek,_=unwrap_dek(d,h)
    tag=AES.new(dek,AES.MODE_CBC,IV).decrypt(d[off:off+BLK])
    assert tag[1]==1, "first boot tag is not a TAG opcode"
    ident,ln,flags=struct.unpack_from('<III',tag,4)
    sec_start=off+BLK
    return sec_start, ln*BLK, dek, off, ln, ident, flags

def decrypt_section(d,h):
    sec_start,sec_bytes,dek,tag_off,ln,ident,flags = section_region(d,h)
    pt = AES.new(dek,AES.MODE_CBC,h['IV']).decrypt(d[sec_start:sec_start+sec_bytes])
    return pt, dict(sec_start=sec_start,sec_bytes=sec_bytes,dek=dek,tag_off=tag_off,
                    ln=ln,ident=ident,flags=flags)

# ---- the ROM's per-command and per-LOAD rules -------------------------------------------------
def cmd_checksum(h16):
    """Byte 0 of every 16-byte SB boot command: 0x5a + sum of bytes 1..15 (elftosb, Rockbox, stock)."""
    return (0x5a + sum(bytes(h16[1:16]))) & 0xff

_CRC_T = []
for _i in range(256):
    _c = _i << 24
    for _ in range(8): _c = ((_c << 1) ^ 0x04C11DB7) & 0xffffffff if _c & 0x80000000 else (_c << 1) & 0xffffffff
    _CRC_T.append(_c)
def sb_crc(data):
    """SB LOAD CRC (Rockbox crc.c): poly 0x04C11DB7, MSB-first, init 0xffffffff, no reflect/xorout."""
    c = 0xffffffff
    for b in bytes(data): c = ((c << 8) & 0xffffffff) ^ _CRC_T[((c >> 24) ^ b) & 0xff]
    return c

def walk_commands(pt):
    """Yield (offset, opcode, header16) for every command in a decrypted section; LOAD data is skipped."""
    o = 0
    while o + BLK <= len(pt):
        hdr = pt[o:o+BLK]; op = hdr[1]
        yield o, op, hdr
        if op == 2: o += BLK + ((u32(hdr, 8) + BLK - 1) // BLK) * BLK
        elif op in OPS: o += BLK
        else: return

def fix_load(sec, off):
    """After editing the data of the LOAD command at `off` in a decrypted section (bytearray): recompute its
    CRC over the stored, block-padded data, then its command checksum (in that order: the checksum covers the
    CRC field). The single place the builders do this."""
    ln = u32(sec, off+8)
    data = bytes(sec[off+BLK : off+BLK+((ln+BLK-1)//BLK)*BLK])
    struct.pack_into('<I', sec, off+12, sb_crc(data))
    sec[off] = cmd_checksum(sec[off:off+BLK])
    return u32(sec, off+12)

def trailer_plain(d, dek, IV):
    return AES.new(dek, AES.MODE_CBC, IV).decrypt(bytes(d[-32:]))

def validate(d):
    """Check an SB v2 image against every rule the boot ROM applies. Returns a list of (name, ok, detail)."""
    res = []
    try: h = parse(d)
    except AssertionError as e: return [('parse', False, str(e))]
    sha_ok = hashlib.sha1(bytes(d[0x14:h['header_sz']*BLK])).digest() == bytes(d[0:20])
    res.append(('header SHA-1', sha_ok, ''))
    dek, slot = unwrap_dek(d, h)
    res.append(('zero-KEK unwraps the DEK', dek is not None, f'slot {slot}'))
    if dek is None: return res
    off = h['boot_tag_off']*BLK
    tag = AES.new(dek, AES.MODE_CBC, h['IV']).decrypt(bytes(d[off:off+BLK]))
    pt, info = decrypt_section(d, h)
    n = bad = 0; first_bad = ''
    for name, hdr in [('BTAG', tag)] + [(OPS.get(op, f'op{op}'), hdr) for _, op, hdr in walk_commands(pt)]:
        n += 1
        if hdr[0] != cmd_checksum(hdr):
            bad += 1; first_bad = first_bad or f'{name}: stored {hdr[0]:#04x}, want {cmd_checksum(hdr):#04x}'
    res.append((f'boot-command checksums (0x5a seed), {n} commands', bad == 0, first_bad))
    nl = lbad = 0; first_lbad = ''
    known = True
    for o, op, hdr in walk_commands(pt):
        if op not in OPS: known = False
        if op != 2: continue
        nl += 1; ln = u32(hdr, 8); data = pt[o+BLK : o+BLK+((ln+BLK-1)//BLK)*BLK]
        if sb_crc(data) != u32(hdr, 12):
            lbad += 1; first_lbad = first_lbad or f'LOAD@{u32(hdr,4):#010x}'
    res.append(('all opcodes known', known, ''))
    res.append((f'LOAD CRCs over the stored, block-padded data ({nl} LOADs)', lbad == 0, first_lbad))
    tp = trailer_plain(d, dek, h['IV'])
    res.append(('final trailer = SHA-1 of the file', tp[:20] == hashlib.sha1(bytes(d[:-32])).digest(), ''))
    res.append(('image size field matches the file', h['image_blocks']*BLK == len(d), f"{h['image_blocks']*BLK} vs {len(d)}"))
    return res

def pack(d_orig, new_section=None, dek=None):
    h=parse(d_orig)
    pt, info = decrypt_section(d_orig, h)
    dek = dek or info['dek']
    IV = h['IV']
    out = bytearray(d_orig)   # start from original; we overwrite only what must change

    if new_section is None:
        new_section = pt
    if len(new_section) != len(pt):
        raise ValueError(f"section size changed ({len(pt)} -> {len(new_section)} bytes): refused. The SB v2 IV is "
                         "the header SHA-1, so a size change re-keys the whole image and the original's secret "
                         "key slot cannot be re-MACed. Keep the section the same size.")

    # ---- re-encrypt the section in place, everything else verbatim ----
    ct = AES.new(dek,AES.MODE_CBC,IV).encrypt(bytes(new_section))
    out[info['sec_start']:info['sec_start']+len(ct)] = ct

    # ---- header SHA-1 (header fields are untouched on the same-size path; recomputed as a guard)
    out[0:20] = hashlib.sha1(bytes(out[0x14:h['header_sz']*BLK])).digest()
    assert bytes(out[:16]) == IV, "header changed: the IV would change too"
    # ---- the final trailer: SHA-1 of the whole file before it, encrypted with the DEK. Keep the
    #      original's 12 pad bytes so an unmodified repack stays byte-identical.
    pad12 = trailer_plain(d_orig, dek, IV)[20:32]
    out[-32:] = AES.new(dek, AES.MODE_CBC, IV).encrypt(hashlib.sha1(bytes(out[:-32])).digest() + pad12)

    # ---- fail closed: never hand back an image the ROM would refuse
    bad = [f"{n} ({d})" if d else n for n, ok, d in validate(out) if not ok]
    if bad: raise RuntimeError("repacked image violates SB v2 boot-ROM rules: " + "; ".join(bad))
    return bytes(out)

def report(path, d):
    ok = True
    for n, good, det in validate(d):
        print(f"  {'OK  ' if good else 'FAIL'} {n}" + (f"  [{det}]" if det and not good else ''))
        ok &= good
    return ok

def selftest(path):
    d=open(path,'rb').read()
    print(f"[selftest] {path}  {len(d)} bytes")
    print("  (0) the original satisfies every boot-ROM rule:")
    ok0 = report(path, d)
    # 1) unmodified repack must be byte-identical
    out = pack(d)
    same = out==d
    print(f"  (1) unmodified repack byte-identical: {'OK' if same else 'FAIL'}")
    if not same:
        diff=[i for i in range(min(len(out),len(d))) if out[i]!=d[i]]
        print(f"      {len(diff)} differing bytes, first at {diff[0]:#x}, last at {diff[-1]:#x}")
    # 2) same-size section edit, done the way the builders do it (edit LOAD data -> fix_load), must appear;
    #    only the section and the trailer may move
    pt,info = decrypt_section(d, parse(d))
    edit = bytearray(pt); mid = info['sec_bytes']//2
    lo = max(o for o, op, _ in walk_commands(pt) if op == 2 and o < mid)   # the LOAD whose data holds `mid`
    edit[mid] ^= 0xFF; fix_load(edit, lo)
    out2 = pack(d, bytes(edit))
    h2=parse(out2); pt2,_=decrypt_section(out2,h2)
    ok_edit = (pt2==bytes(edit))
    cdiff=[i for i in range(len(d)) if out2[i]!=d[i]]
    blk = info['sec_bytes']//2
    cblk = info['sec_start'] + (min(lo, blk) - min(lo, blk)%BLK)    # the LOAD header (CRC + checksum) changed too
    sec_end = info['sec_start'] + info['sec_bytes']
    trailer_start = len(d) - 32
    confined = all((cblk <= i < sec_end) or i >= trailer_start for i in cdiff)
    print(f"  (2) edited section round-trips through unpack: {'OK' if ok_edit else 'FAIL'}; ciphertext delta {len(cdiff)} B "
          f"confined to [edited block .. section end] + the 32-byte SHA-1 trailer: {'OK' if confined else 'FAIL'}")
    # 3) the pack() guard must REFUSE images that break the ROM rules (negative tests): a plain-sum
    #    command checksum (the pre-Addendum-42 bug) and a stale trailer must both be caught.
    neg = bytearray(edit); neg[lo] = sum(neg[lo+1:lo+16]) & 0xff       # the old builders' plain sum
    try: pack(d, bytes(neg)); caught_ck = False
    except RuntimeError as e: caught_ck = 'checksum' in str(e)
    stale = bytearray(out2); stale[-32:] = d[-32:]                       # the old packer's copied trailer
    caught_tr = any(n.startswith('final trailer') and not ok for n, ok, _ in validate(stale))
    print(f"  (3) negative tests: a plain-sum command checksum is refused: {'OK' if caught_ck else 'FAIL'}; "
          f"a stale SHA-1 trailer is detected: {'OK' if caught_tr else 'FAIL'}")
    print("  (4) the edited image satisfies every boot-ROM rule:")
    ok4 = report(path, out2)
    return ok0 and same and ok_edit and confined and caught_ck and caught_tr and ok4

if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('--selftest',action='store_true'); ap.add_argument('--check', nargs='+')
    a=ap.parse_args()
    d=open(a.orig,'rb').read()
    if a.selftest:
        ok=selftest(a.orig); sys.exit(0 if ok else 1)
    if a.check:
        allok = True
        for p in a.check:
            print(f"[check] {p}"); allok &= report(p, open(p,'rb').read())
        print("SB CHECK PASSED" if allok else "SB CHECK FAILED"); sys.exit(0 if allok else 1)
    ap.print_help(); sys.exit(2)
