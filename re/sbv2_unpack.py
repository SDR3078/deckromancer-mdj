#!/usr/bin/env python3
"""
sbv2_unpack.py — decrypt & unpack a Freescale/SigmaTel SB v2 BootStream (.sb/.gci).
Mirrors Rockbox utils/imxtools/sbtools/sb.c (sb_read_memory) crypto exactly.

Oracles (so we never trust a wrong key):
  1. header SHA-1   : SHA1(buf[0x14:0x60]) == buf[0:20]      (no key needed)
  2. key CBC-MAC    : AES-CBC-MAC(buf[0:(header_size+nr_sections)*16], KEK, IV=0)
                      == key_dictionary[i].hdr_cbc_mac        (validates the KEK)

Usage: sbv2_unpack.py firmware.gci [outdir]
"""
import sys, os, struct, hashlib
from Crypto.Cipher import AES

BLOCK = 16
SECTION_BOOTABLE  = 0x01
SECTION_CLEARTEXT = 0x02

def aes_cbc_dec(key, iv, data):
    return AES.new(key, AES.MODE_CBC, iv).decrypt(data)

def aes_cbc_mac(key, data):
    # CBC-MAC = last ciphertext block of AES-CBC-encrypt with IV=0
    assert len(data) % BLOCK == 0
    ct = AES.new(key, AES.MODE_CBC, b"\x00"*16).encrypt(data)
    return ct[-16:]

def main():
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(1)
    path = sys.argv[1]
    outdir = sys.argv[2] if len(sys.argv) > 2 else "sb_out"
    os.makedirs(outdir, exist_ok=True)
    buf = open(path, "rb").read()

    # ---- header ----
    sha1_hdr = buf[0:20]
    sig      = buf[0x14:0x18]
    maj, minr = buf[0x18], buf[0x19]
    flags    = struct.unpack_from("<H", buf, 0x1a)[0]
    image_sz = struct.unpack_from("<I", buf, 0x1c)[0]        # blocks
    boot_tag_off = struct.unpack_from("<I", buf, 0x20)[0]    # blocks
    first_boot_sec = struct.unpack_from("<I", buf, 0x24)[0]
    nr_keys  = struct.unpack_from("<H", buf, 0x28)[0]
    key_dict_off = struct.unpack_from("<H", buf, 0x2a)[0]    # blocks
    header_sz = struct.unpack_from("<H", buf, 0x2c)[0]       # blocks
    nr_sec   = struct.unpack_from("<H", buf, 0x2e)[0]
    sec_hdr_sz = struct.unpack_from("<H", buf, 0x30)[0]      # blocks
    ts       = struct.unpack_from("<Q", buf, 0x38)[0]

    assert sig == b"STMP", f"bad signature {sig!r}"
    print(f"[hdr] SB {maj}.{minr}  flags=0x{flags:04x}  image={image_sz} blk ({image_sz*BLOCK} B, file={len(buf)} B)")
    print(f"[hdr] nr_keys={nr_keys} key_dict_off={key_dict_off} header_sz={header_sz} nr_sec={nr_sec} sec_hdr_sz={sec_hdr_sz}")
    print(f"[hdr] boot_tag_off={boot_tag_off} first_boot_sec=0x{first_boot_sec:08x}")

    # oracle 1: header SHA-1 over bytes [0x14 .. sizeof(header)=header_sz*16]
    hdr_len = header_sz*BLOCK
    calc = hashlib.sha1(buf[0x14:hdr_len]).digest()
    print(f"[sha1] header {'OK' if calc==sha1_hdr else 'FAIL'}  stored={sha1_hdr.hex()} calc={calc.hex()}")
    if calc != sha1_hdr:
        print("       (header SHA-1 mismatch — parse/offsets wrong or file corrupt)")

    # ---- section headers ----
    secs = []
    for i in range(nr_sec):
        off = header_sz*BLOCK + i*16
        ident, s_off, s_size, s_flags = struct.unpack_from("<IIII", buf, off)
        name = ident.to_bytes(4, "little")
        secs.append((ident, s_off, s_size, s_flags, name))
        enc = (not (s_flags & SECTION_CLEARTEXT)) and nr_keys > 0
        boot = bool(s_flags & SECTION_BOOTABLE)
        print(f"[sec] '{name.decode('latin1')}' id=0x{ident:08x} pos={s_off*BLOCK:#x} size={s_size*BLOCK:#x} flags=0x{s_flags:08x} "
              f"{'boot' if boot else 'data'}{' enc' if enc else ' clear'}")

    # ---- key dictionary ----
    dict_base = header_sz*BLOCK + nr_sec*16   # == key_dict_off*16
    entries = []
    for i in range(nr_keys):
        o = dict_base + i*32
        mac = buf[o:o+16]; wk = buf[o+16:o+32]
        entries.append((mac, wk))

    # ---- find KEK ----
    IV = buf[0:16]
    mac_region = buf[0:(header_sz + nr_sec)*BLOCK]     # header + section headers
    candidate_keks = {
        "zero"       : bytes(16),
        "0xFF"       : b"\xff"*16,
        "aa55"       : b"\xaa\x55"*8,
    }
    real_key = None; used = None; matched_slot = None
    for kname, kek in candidate_keks.items():
        mac = aes_cbc_mac(kek, mac_region)
        for i,(emac, wk) in enumerate(entries):
            if mac == emac:
                real_key = aes_cbc_dec(kek, IV, wk)
                used = (kname, kek); matched_slot = i
                break
        if real_key: break

    print()
    if not real_key:
        print("[key] NO candidate KEK matched the CBC-MAC.")
        print("      CBC-MACs computed vs stored:")
        for kname,kek in candidate_keks.items():
            print(f"        KEK {kname}: {aes_cbc_mac(kek, mac_region).hex()}")
        for i,(emac,wk) in enumerate(entries):
            print(f"        dict[{i}].hdr_cbc_mac: {emac.hex()}")
        print("      => The firmware is sealed with a device-specific OTP key; see notes.")
        # still dump the encrypted sections for offline work
        for i,(ident,s_off,s_size,s_flags,name) in enumerate(secs):
            blob = buf[s_off*BLOCK : (s_off+s_size)*BLOCK]
            fn = os.path.join(outdir, f"section_{i}_{name.decode('latin1').strip(chr(0))or i}.enc.bin")
            open(fn,"wb").write(blob); print(f"      wrote {fn} ({len(blob)} B, still encrypted)")
        sys.exit(2)

    print(f"[key] KEK = {used[0]} ({used[1].hex()})  matched dict slot {matched_slot}")
    print(f"[key] DEK = {real_key.hex()}")
    print(f"[key] IV  = {IV.hex()}")

    # ---- decrypt sections ----
    print()
    for i,(ident,s_off,s_size,s_flags,name) in enumerate(secs):
        pos = s_off*BLOCK; size = s_size*BLOCK
        blob = buf[pos:pos+size]
        enc = (not (s_flags & SECTION_CLEARTEXT)) and nr_keys > 0
        if enc:
            blob = aes_cbc_dec(real_key, IV, blob)   # IV reset to buf[0:16] per section
        nm = name.decode('latin1').strip('\x00') or str(i)
        fn = os.path.join(outdir, f"section_{i}_{nm}.bin")
        open(fn,"wb").write(blob)
        print(f"[out] {fn}  ({len(blob)} B){'  [decrypted]' if enc else '  [cleartext]'}")

    # also concatenate the whole decrypted image payload (post-header..image end) for carving
    print("\n[done] sections written to", outdir)

if __name__ == "__main__":
    main()
