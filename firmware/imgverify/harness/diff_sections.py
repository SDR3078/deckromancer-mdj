#!/usr/bin/env python3
"""
diff_sections.py — L0 byte-level diff of two DECRYPTED SB v2 boot sections.

Input sections come from sbsecdump (vendored-tomcrypt decryptor), so this script
does no crypto and never imports the project's packer/unpacker. It only parses
the i.MX23 boot instruction stream (opcodes per Rockbox sb.h) and compares bytes.

For each image it locates the LOAD@<kernel-addr> payload (the uncompressed
vmlinux), finds the embedded gzip initramfs by magic (independently — it does not
trust a hard-coded offset, but prints the offset it found so you can check it),
and classifies every run of differing bytes vs stock as one of:

  INITRAMFS  gzip'd initramfs region inside the kernel LOAD payload  (expected)
  LOAD_CRC   the 4-byte CRC field of that LOAD instruction           (expected)
  LOAD_CHK   the 1-byte instruction-checksum of that LOAD            (expected slot)
  OTHER      anything else                                           (FINDING)

It also recomputes, for every instruction, the i.MX23/Rockbox instruction
checksum (seed 0x5a) and the SB LOAD CRC-32, and reports mismatches — these are
the ROM-acceptance invariants, checked here per instruction against stock.

Usage: diff_sections.py STOCK.secbin IMAGE.secbin [KERNEL_LOAD_ADDR_hex]
Exit 0 if the only differences are INITRAMFS/LOAD_CRC/LOAD_CHK and every stock
instruction is self-consistent; nonzero otherwise.
"""
import sys, struct, zlib

KERNEL_ADDR = 0x40008000

# ---- SB LOAD CRC (Rockbox crc.c: poly 0x04C11DB7, MSB-first, init 0xffffffff) ----
_T = [0]*256
for _n in range(256):
    _c = _n << 24
    for _ in range(8):
        _c = ((_c << 1) ^ 0x04C11DB7) & 0xffffffff if (_c & 0x80000000) else (_c << 1) & 0xffffffff
    _T[_n] = _c
def sb_crc(data):
    c = 0xffffffff
    for b in data:
        c = (_T[(b ^ (c >> 24)) & 0xff] ^ ((c << 8) & 0xffffffff)) & 0xffffffff
    return c

def instr_chk(blk16):
    """i.MX23 / Rockbox instruction_checksum: 0x5a + sum(bytes[1..15]) (mod 256)."""
    return (0x5a + sum(blk16[1:16])) & 0xff

def walk(sec):
    """Parse the instruction stream; return list of dicts with per-instruction facts."""
    out = []; off = 0
    while off + 16 <= len(sec):
        blk = sec[off:off+16]
        op = blk[1]
        stored = blk[0]; want = instr_chk(blk)
        rec = dict(off=off, op=op, chk_stored=stored, chk_want=want)
        if op == 2:  # LOAD
            addr, ln, crc = struct.unpack_from('<III', sec, off+4)
            pad = (-ln) % 16
            calc = sb_crc(sec[off+16:off+16+ln+pad])
            rec.update(addr=addr, len=ln, crc_stored=crc, crc_calc=calc,
                       payload=off+16, payload_end=off+16+ln)
            out.append(rec)
            off += 16 + ((ln + 15) & ~15)
        elif op in (0, 1, 3, 4, 5, 6):
            out.append(rec); off += 16
        else:
            rec['op'] = op; rec['stop'] = True; out.append(rec); break
    return out

def find_gzip(sec, p0, p1):
    """Find the gzip initramfs inside [p0,p1): return (abs_start, gz_len, cpio)."""
    i = p0
    while True:
        i = sec.find(b'\x1f\x8b\x08', i, p1)
        if i < 0:
            return None
        try:
            dobj = zlib.decompressobj(16 + zlib.MAX_WBITS)
            cpio = dobj.decompress(sec[i:p1]) + dobj.flush()
        except Exception:
            i += 1; continue
        if cpio[:6] == b'070701':   # cpio newc
            gz_len = (p1 - i) - len(dobj.unused_data)
            return (i, gz_len, cpio)
        i += 1

def diff_runs(a, b):
    """Yield (start, end) half-open runs where a[start:end] != b[start:end]."""
    n = min(len(a), len(b)); i = 0
    while i < n:
        if a[i] != b[i]:
            j = i
            while j < n and a[j] != b[j]:
                j += 1
            yield (i, j); i = j
        else:
            i += 1
    if len(a) != len(b):
        yield (n, max(len(a), len(b)))

def main():
    kaddr = int(sys.argv[3], 16) if len(sys.argv) > 3 else KERNEL_ADDR
    stock = open(sys.argv[1], 'rb').read()
    img   = open(sys.argv[2], 'rb').read()

    rc = 0
    if len(stock) != len(img):
        print(f"  SECTION_LEN differ: stock={len(stock)} image={len(img)}  [FINDING]")
        rc = 1

    si = walk(stock); ii = walk(img)
    # stock self-consistency (the ground truth every image is judged against)
    s_chk_bad = [r for r in si if r['chk_stored'] != r['chk_want']]
    s_crc_bad = [r for r in si if r['op'] == 2 and r['crc_stored'] != r['crc_calc']]
    print(f"  stock: {len(si)} instrs, {sum(1 for r in si if r['op']==2)} LOADs; "
          f"instr-checksum bad={len(s_chk_bad)}; LOAD-CRC bad={len(s_crc_bad)}")
    if s_chk_bad or s_crc_bad:
        print("    [FINDING] stock itself is inconsistent — calibration broken"); rc = 1

    # locate the kernel LOAD and its gzip in both
    def kload(insts, sec):
        ld = [r for r in insts if r['op'] == 2 and r.get('addr') == kaddr]
        if not ld: return None
        r = ld[0]
        gz = find_gzip(sec, r['payload'], r['payload_end'])
        return r, gz
    sres = kload(si, stock); ires = kload(ii, img)
    if not sres or not sres[1]:
        print(f"  [FINDING] no gzip initramfs under LOAD@{kaddr:#x} in stock"); return 1
    sload, (sgz, sgzlen, scpio) = sres
    print(f"  LOAD@{kaddr:#x}: instr@sec+{sload['off']:#x}, payload@sec+{sload['payload']:#x} "
          f"len={sload['len']:#x}; gzip@sec+{sgz:#x} (payload+{sgz-sload['payload']:#x}) gzlen={sgzlen}")

    # image per-instruction invariants vs its own content
    i_chk_bad = [r for r in ii if r['chk_stored'] != r['chk_want']]
    i_crc_bad = [r for r in ii if r['op'] == 2 and r['crc_stored'] != r['crc_calc']]
    for r in i_chk_bad:
        print(f"    [FINDING] instruction checksum wrong @sec+{r['off']:#x} op={r['op']} "
              f"stored=0x{r['chk_stored']:02x} want=0x{r['chk_want']:02x} "
              f"(off by 0x{(r['chk_stored']-r['chk_want'])&0xff:02x}; the ROM uses seed 0x5a)")
    for r in i_crc_bad:
        print(f"    [FINDING] LOAD CRC wrong @sec+{r['off']:#x} addr={r.get('addr'):#x} "
              f"stored={r['crc_stored']:#010x} calc={r['crc_calc']:#010x}")
    if i_chk_bad or i_crc_bad:
        rc = 1

    # classify byte-diff runs
    gz0, gz1 = sgz, sgz + sgzlen
    chk_off = sload['off']            # instruction checksum byte (offset 0 of the LOAD header)
    crc0, crc1 = sload['off']+12, sload['off']+16
    buckets = {'INITRAMFS':0, 'LOAD_CRC':0, 'LOAD_CHK':0, 'OTHER':0}
    other_runs = []
    for (a, z) in diff_runs(stock, img):
        # split the run across region boundaries for clean attribution
        k = a
        while k < z:
            if gz0 <= k < gz1:
                end = min(z, gz1); buckets['INITRAMFS'] += end-k; k = end
            elif crc0 <= k < crc1:
                end = min(z, crc1); buckets['LOAD_CRC'] += end-k; k = end
            elif k == chk_off:
                buckets['LOAD_CHK'] += 1; k += 1
            else:
                # extend OTHER until the next known region boundary
                nxt = z
                for b in (gz0, crc0, chk_off):
                    if k < b < nxt: nxt = b
                end = min(z, nxt); buckets['OTHER'] += end-k
                other_runs.append((k, end)); k = end

    total = sum(buckets.values())
    print(f"  byte diff vs stock: {total} bytes  "
          f"INITRAMFS={buckets['INITRAMFS']} LOAD_CRC={buckets['LOAD_CRC']} "
          f"LOAD_CHK={buckets['LOAD_CHK']} OTHER={buckets['OTHER']}")
    # show that the initramfs-diff is confined exactly to [gz0,gz1)
    print(f"    expected region: initramfs gzip sec+[{gz0:#x},{gz1:#x}), "
          f"LOAD crc sec+[{crc0:#x},{crc1:#x}), LOAD chk sec+{chk_off:#x}")
    for (a, z) in other_runs[:20]:
        print(f"    [FINDING] unexpected diff sec+[{a:#x},{z:#x}) ({z-a} bytes): "
              f"stock={stock[a:min(z,a+8)].hex()} image={img[a:min(z,a+8)].hex()}")
    if buckets['OTHER']:
        rc = 1

    # also: everything OUTSIDE the kernel-LOAD payload must be identical except the
    # LOAD header's crc+chk fields (already bucketed). Confirm head/tail of vmlinux match.
    head_ok = stock[sload['payload']:gz0] == img[sload['payload']:gz0]
    tail_ok = stock[gz1:sload['payload_end']] == img[gz1:sload['payload_end']]
    print(f"    vmlinux head (payload..gzip) identical: {'OK' if head_ok else 'FINDING'}")
    print(f"    kernel tail  (gzip..payload-end) identical: {'OK' if tail_ok else 'FINDING'}")
    if not head_ok or not tail_ok: rc = 1

    print("  RESULT:", "OK (only expected regions differ)" if rc == 0 else "FINDINGS ABOVE")
    return rc

if __name__ == '__main__':
    sys.exit(main())
