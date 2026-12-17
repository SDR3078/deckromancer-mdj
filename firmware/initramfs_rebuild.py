#!/usr/bin/env python3
"""
initramfs_rebuild.py — the one way this project turns Gemini's stock 6.10 image into another image (a library; the
builders build_instrument_fw.py, build_player_fw.py and build_addon_fw.py are the only callers).

Why it works the way it does:
  The LOAD @0x40008000 payload is an *uncompressed vmlinux* with the initramfs gzip embedded at __initramfs_start
  (0x16AC0). The rest of the kernel follows at fixed link-time addresses, so the gzip CANNOT be resized without
  relinking the kernel. We therefore keep the gzip at EXACTLY its original byte length (zopfli to get headroom, then
  zero-pad to the cap). The vmlinux stays byte-identical except inside the initramfs region, so no kernel relink and no
  section resize are needed.

Pipeline (append_and_pack): stock only (sha256) -> section -> vmlinux (LOAD@0x40008000) -> gunzip the initramfs cpio
  -> our members appended before the stock TRAILER!!! (the kernel unpacks in order: a later member of a path replaces
  the earlier one) -> zopfli (<= cap, gzip flags 0) -> zero-pad -> that LOAD's CRC, then its command checksum ->
  sbv2_pack.pack (re-encrypts, refuses anything that breaks a boot-ROM rule).
verify() then re-reads the result against stock: every byte outside the initramfs region and that LOAD's CRC and
checksum identical (docs/SAFETY.md A1), every boot-ROM rule, a gzip with flags 0 followed by zeros only, and a cpio that
is stock's records byte for byte, then exactly the expected members (plain regular files), then stock's TRAILER!!!.
write_verified() is the builders' one way to write an image: OUT.partial is created new, verified, and only then
renamed to OUT; output_guard() refuses the stock file as the output and names the unit's updater lists.
"""
import sys, os, struct, zlib, hashlib
import zopfli.gzip
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sbv2_pack as P

GZOFF = 0x16AC0          # __initramfs_start within the vmlinux payload
LOAD_ADDR = 0x40008000
STOCK_SHA256 = "d0983e3f34da41b7f80fc0355935639f7144dc7366fe0973eec08c24844ab630"   # Gemini's 6.10, 11,672,096 B
INITRAMFS_CAP = 7342846  # the gzip region __initramfs_start..end in the stock vmlinux: fixed, the kernel can't move

sb_crc = P.sb_crc        # the SB LOAD CRC + command checksum: ONE implementation, in sbv2_pack (Addendum 42)

def find_zload(sec):
    """offset, length and CRC of the LOAD@0x40008000 in a decrypted section"""
    off=0
    while off+16<=len(sec):
        op=sec[off+1]
        if op==2:
            addr,ln,crc=struct.unpack_from('<III',sec,off+4)
            if addr==LOAD_ADDR: return off,ln,crc
            off+=16+((ln+15)&~15)
        elif op in (0,1,3,4,5,6): off+=16
        else: break
    raise RuntimeError("LOAD@0x40008000 not found")

def cpio_members(buf):
    """the members of ONE newc archive, up to and including its TRAILER!!! (where the builders insert)"""
    out=[]; off=0
    while off+110<=len(buf):
        if buf[off:off+6]!=b'070701': break
        f=[int(buf[off+6+i*8:off+6+i*8+8],16) for i in range(13)]
        namesize=f[11]; filesize=f[6]
        name_off=off+110
        name=buf[name_off:name_off+namesize-1]
        hdr_end=(name_off+namesize+3)&~3             # pad name to 4
        data_off=hdr_end
        data_end=(data_off+filesize+3)&~3            # pad data to 4
        out.append(dict(off=off,name=name,filesize=filesize,data_off=data_off,end=data_end,fields=f))
        if name==b'TRAILER!!!': break
        off=data_end
    return out

def cpio_entries_like_kernel(buf):
    """every member the 2.6.31 unpacker would act on, in order: it does not stop at TRAILER!!! (that only resets its
    hard-link table), skips NUL padding between archives, and resolves "./x" and "/x" to the same path as "x".
    Anything else after the archives is reported: the kernel would reject it ("junk in compressed archive")."""
    out=[]; off=0; n=len(buf)
    while off<n:
        if buf[off]==0: off+=1; continue
        if buf[off:off+6]!=b'070701' or off&3 or off+110>n:
            raise RuntimeError(f"bytes after the cpio archives at {off:#x}: the kernel would reject this initramfs")
        f=[int(buf[off+6+i*8:off+6+i*8+8],16) for i in range(13)]
        name=buf[off+110:off+110+f[11]-1]; data_off=(off+110+f[11]+3)&~3; end=(data_off+f[6]+3)&~3
        if name!=b'TRAILER!!!':
            while name.startswith(b'./'): name=name[2:]
            out.append(dict(name=name.lstrip(b'/'), data=buf[data_off:data_off+f[6]], mode=f[1]))
        off=end
    return out

def cpio_make_member(name, data, ino=0x9000, mode=0o100644):
    name_b=name.encode() if isinstance(name,str) else name
    fields=[ino,mode,0,0,1,0,len(data),0,0,0,0,len(name_b)+1,0]
    hdr=b'070701'+b''.join(b'%08X'%(x&0xffffffff) for x in fields)
    blob=hdr+name_b+b'\x00'
    blob+=b'\x00'*((-len(blob))%4)
    blob+=data
    blob+=b'\x00'*((-len(blob))%4)
    return blob

def open_stock(d):
    """The stock 6.10 image and nothing else: every rule in docs/SAFETY.md was established on that file."""
    if hashlib.sha256(d).hexdigest() != STOCK_SHA256:
        raise SystemExit("not Gemini's stock 6.10 image (sha256 %s): refusing to build on it" % hashlib.sha256(d).hexdigest())
    return d

def read_initramfs(d):
    """-> (decrypted section, LOAD offset, LOAD length, cpio bytes, gzip length) of an image's kernel LOAD."""
    h = P.parse(d); sec, _ = P.decrypt_section(d, h); sec = bytearray(sec)
    zoff, zlen, _ = find_zload(sec)
    vm = bytes(sec[zoff+16:zoff+16+zlen])
    dj = zlib.decompressobj(16+zlib.MAX_WBITS); cpio = dj.decompress(vm[GZOFF:]) + dj.flush()
    cap = (len(vm)-GZOFF) - len(dj.unused_data)
    return sec, zoff, zlen, cpio, cap

def last_members(d):
    """What the kernel leaves in the rootfs: the LAST member of each path -> (data, mode)."""
    _, _, _, cpio, _ = read_initramfs(d)
    last = {}
    for m in cpio_entries_like_kernel(cpio):
        last[m["name"].decode(errors="replace")] = (m["data"], m["mode"])
    return last

def member_problems(stock_cpio, members):
    """What may be appended: plain regular files (no setuid/setgid/sticky), each path once, plain components only,
    every parent a directory in the stock rootfs (not a symlink), and a path that stock has only if it is a regular
    file there. Then the last member of each of our paths is exactly what the kernel leaves (no link, type or
    directory semantics to model). -> a list of problems (empty: fine)"""
    tree = {}
    for m in cpio_entries_like_kernel(stock_cpio): tree[m["name"].decode(errors="replace")] = m["mode"]
    seen = set(); out = []
    for path, mode in members:
        parts = path.split("/")
        if not path or any(p in ("", ".", "..") for p in parts) or not all(0x21 <= ord(c) < 0x7f for c in path):
            out.append(f"bad archive path {path!r}: plain components only"); continue
        if path in seen: out.append(f"/{path} appended twice")
        seen.add(path)
        if mode & 0o170000 != 0o100000 or mode & 0o7000:
            out.append(f"/{path}: mode {mode:o} is not a plain regular file")
        for i in range(1, len(parts)):
            parent = "/".join(parts[:i])
            if tree.get(parent, 0) & 0o170000 != 0o040000:
                out.append(f"/{path}: /{parent} is not a directory in the stock rootfs"); break
        if path in tree and tree[path] & 0o170000 != 0o100000:
            out.append(f"/{path} exists in the stock rootfs and is not a regular file")
    return out

def check_members(cpio, members):
    """append_and_pack's member check: any problem of member_problems() is fatal"""
    probs = member_problems(cpio, [(path, mode) for path, data, mode in members])
    if probs: raise SystemExit(probs[0])

def append_and_pack(d_stock, members, ino_base, verbose=True, zopfli_opts=None):
    """Append (path, data, mode) members just before the stock TRAILER!!!, zopfli the cpio, zero-pad to the stock gzip
    length, fix that LOAD's CRC and command checksum, re-encrypt, re-trailer. Fails closed: stock input only, members
    as check_members() allows, gzip flags 0, at most the cap, an exact round trip; pack() refuses an image that breaks
    a ROM rule. zopfli_opts: zopfli.gzip.compress options (None: the module's defaults, as the instrumentation image
    uses; the add-on passes its own, build_addon_fw.ZOPFLI_OPTS, and so does the player test image since DECISIONS
    Q240). Returns the image bytes."""
    open_stock(d_stock)
    sec, zoff, zlen, cpio, cap = read_initramfs(d_stock)
    if cap != INITRAMFS_CAP:
        raise SystemExit(f"stock gzip region is {cap} B, expected {INITRAMFS_CAP}")
    vm = bytes(sec[zoff+16:zoff+16+zlen]); tail = vm[GZOFF+cap:]
    check_members(cpio, members)
    tr = [m for m in cpio_members(cpio) if m["name"] == b"TRAILER!!!"][0]
    blob = b"".join(cpio_make_member(n, data, ino=ino_base+i, mode=mode) for i, (n, data, mode) in enumerate(members))
    cpio = cpio[:tr["off"]] + blob + cpio[tr["off"]:]
    if verbose:
        for n, data, mode in members: print(f"[cpio] + /{n} ({len(data)} B, {mode:o})")
    gz = zopfli.gzip.compress(bytes(cpio), **(zopfli_opts or {}))
    if verbose: print(f"[zopfli] {len(gz)} B vs cap {cap} B (headroom {cap-len(gz)})")
    if gz[3] != 0: raise SystemExit(f"gzip header flags {gz[3]:#x}: the 2.6.31 gunzip skips only FNAME")
    if len(gz) > cap: raise SystemExit("recompressed initramfs exceeds the cap")
    if zlib.decompress(gz, 31) != cpio: raise SystemExit("gzip round trip failed")
    new_vm = vm[:GZOFF] + gz + b"\x00"*(cap-len(gz)) + tail
    if len(new_vm) != len(vm): raise SystemExit("vmlinux length changed")
    sec[zoff+16:zoff+16+zlen] = new_vm
    crc = P.fix_load(sec, zoff)          # CRC, then the 0x5a-seeded command checksum (Addendum 42)
    if verbose: print(f"[crc] LOAD@0x40008000 -> {crc:#010x}")
    return P.pack(d_stock, bytes(sec))   # re-validates: header SHA-1, DEK, every checksum and CRC, the trailer

def appended_records(buf):
    """newc records with no trailer, exactly filling buf -> [(name, mode, nlink, data)]; raises on anything else"""
    out = []; off = 0
    while off < len(buf):
        if buf[off:off+6] != b'070701' or off + 110 > len(buf): raise RuntimeError(f"not a newc record at {off:#x}")
        f = [int(buf[off+6+i*8:off+6+i*8+8], 16) for i in range(13)]
        name = buf[off+110:off+110+f[11]-1]; data_off = (off+110+f[11]+3) & ~3; end = (data_off+f[6]+3) & ~3
        if end > len(buf) or buf[off+110+f[11]-1] != 0: raise RuntimeError(f"a record runs past the end at {off:#x}")
        out.append((name.decode(errors="replace"), f[1], f[4], buf[data_off:data_off+f[6]])); off = end
    return out

def verify(orig_gci, new_gci, expect_files=None):
    """The image against stock: SAFETY A1 (nothing moved outside the initramfs region and that LOAD's CRC/checksum),
    every boot-ROM rule, the gzip and the cpio exactly as the builders make them (stock's records, then exactly the
    expected members as plain regular files, then stock's trailer). Prints one line per check; True if all hold."""
    ok=True
    def rep(good, what):
        nonlocal ok; print(f"  {what}: {'OK' if good else 'FAIL'}"); ok &= bool(good)
    if os.path.samefile(orig_gci, new_gci):
        rep(False, "the image is not the stock file itself"); return False
    d0=open(orig_gci,'rb').read(); d1=open(new_gci,'rb').read()
    rep(hashlib.sha256(d0).hexdigest()==STOCK_SHA256, "the reference is Gemini's stock 6.10 file")
    if not ok: return False
    rep(len(d1)==len(d0), "same size as stock")
    h0=P.parse(d0); s0,i0=P.decrypt_section(d0,h0)
    try:
        h1=P.parse(d1); s1,i1=P.decrypt_section(d1,h1)
    except Exception as e:                       # no STMP header, or the zero key no longer unwraps the DEK
        rep(False, f"the image parses and decrypts with the zero key ({type(e).__name__}: {e})"); return False
    a,b=i0['sec_start'], i0['sec_start']+i0['sec_bytes']
    rep((i1['sec_start'],i1['sec_bytes'])==(i0['sec_start'],i0['sec_bytes']) and d1[:a]==d0[:a] and d1[b:-32]==d0[b:-32],
        "header, section table, key dictionary, boot TAG and every byte outside the section identical to stock")
    zoff,zlen,_=find_zload(s1); z0,zl0,_=find_zload(s0)
    vm=bytes(s1[zoff+16:zoff+16+zlen]); vm0=bytes(s0[z0+16:z0+16+zl0])
    dj=zlib.decompressobj(16+zlib.MAX_WBITS); c0=dj.decompress(vm0[GZOFF:])+dj.flush(); cap=(len(vm0)-GZOFF)-len(dj.unused_data)
    region=(zoff+16+GZOFF, zoff+16+GZOFF+cap); ldfields={zoff}|set(range(zoff+12,zoff+16))
    diff=[i for i in range(len(s0)) if s0[i]!=s1[i]] if len(s0)==len(s1) else [-1]
    rep(z0==zoff and zl0==zlen and all(region[0]<=i<region[1] or i in ldfields for i in diff),
        f"decrypted section: only the initramfs region and that LOAD's checksum/CRC differ from stock ({len(diff)} bytes)")
    rep(vm[GZOFF+cap:]==vm0[GZOFF+cap:] and vm[:GZOFF]==vm0[:GZOFF], "kernel bytes before and after the initramfs identical")
    for n, good, det in P.validate(d1):
        rep(good, f"boot-ROM rule: {n}" + (f" [{det}]" if det and not good else ''))
    rep(vm[GZOFF:GZOFF+4]==b'\x1f\x8b\x08\x00', "gzip header: deflate, flags 0 (the 2.6.31 gunzip skips only FNAME)")
    try:
        dobj=zlib.decompressobj(16+zlib.MAX_WBITS); c1=dobj.decompress(vm[GZOFF:GZOFF+cap])+dobj.flush()
    except zlib.error as e:
        rep(False, f"the initramfs gunzips ({e})"); return False
    rep(dobj.eof and not any(dobj.unused_data), "inside the initramfs region the gzip is followed by zeros only (what the kernel's gunzip is handed)")
    return check_cpio(c0, c1, expect_files, rep) and ok

def check_cpio(c0, c1, expect_files, rep):
    """the image's cpio c1 against stock's c0: stock's records byte for byte, then appended records that are plain
    regular files (exactly expect_files, in order, when given), then stock's TRAILER!!! and padding, nothing else"""
    ok = True
    def r(good, what):
        nonlocal ok; rep(good, what); ok &= bool(good)
    t=[m for m in cpio_members(c0) if m["name"]==b"TRAILER!!!"][0]["off"]; tail0=c0[t:]
    same=len(c1)>=len(c0) and c1[:t]==c0[:t] and c1.endswith(tail0)
    r(same, "the cpio: stock's records byte for byte, the appended records, then stock's TRAILER!!! and padding")
    if not same: return False
    try:
        recs=appended_records(c1[t:len(c1)-len(tail0)])
    except RuntimeError as e:
        r(False, f"the appended records parse ({e})"); return False
    probs=member_problems(c0, [(name, mode) for name, mode, _, _ in recs]) + [f"/{name}: nlink {nl}" for name, _, nl, _ in recs if nl != 1]
    r(not probs, f"the {len(recs)} appended records are plain regular files (nlink 1) under plain paths whose parents are stock directories, replacing only stock regular files" + (f" [{probs[0]}]" if probs else ""))
    if expect_files is not None:
        r([name for name, _, _, _ in recs]==list(expect_files), "the appended records are exactly: " + " ".join("/"+n for n in expect_files))
    try: cpio_entries_like_kernel(c1)
    except RuntimeError as e: r(False, str(e))
    return ok

UPDATER_NAME = "cdmpnext_update"

def output_guard(stock_path, out_path):
    """Before a build: never write over the stock file (by any name or link), never a name the unit's updater lists,
    never over a .partial file someone else left."""
    if os.path.exists(out_path) and os.path.samefile(stock_path, out_path):
        raise SystemExit("refusing to write over the stock image")
    if os.path.lexists(out_path) and not os.path.isfile(out_path):
        raise SystemExit(f"{out_path} exists and is not a regular file")
    if UPDATER_NAME in os.path.basename(out_path).lower():
        raise SystemExit("refusing an output name the unit's updater lists: build under another name, rename the copy on the stick")
    if os.path.lexists(out_path + ".partial"):
        raise SystemExit(f"{out_path}.partial exists: remove it first (a builder writes only files it creates)")

def write_verified(stock_path, out_path, img, members):
    """The one way a builder writes an image: OUT.partial is created new (never an existing file), verified against
    stock and the members (each last member is its source, with its mode), and only then renamed to OUT. On any
    failure the .partial is removed and False is returned: nothing is left behind."""
    tmp = out_path + ".partial"
    with open(tmp, "xb") as f: f.write(img)
    try:
        print("[verify]")
        ok = verify(stock_path, tmp, expect_files=[n for n, _, _ in members])
        last = last_members(open(tmp, "rb").read())
        for n, data, mode in members:
            got, gmode = last.get(n, (None, 0))
            same = got == data and gmode == mode
            print(f"  last /{n} member == its source, mode {mode:o}: {'OK' if same else 'FAIL'}"); ok &= same
        if ok: os.replace(tmp, out_path)
    except BaseException:
        os.remove(tmp); raise
    if not ok:
        os.remove(tmp); return False
    return True

if __name__=='__main__':
    print(__doc__); sys.exit(2)
