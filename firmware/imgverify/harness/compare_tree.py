#!/usr/bin/env python3
"""
compare_tree.py — L1 cross-check: the tree the real kernel unpacker wrote into the
sandbox vs. an independent Python reading of the same cpio, member by member.

The Python side parses the newc cpio (same framing initramfs_rebuild.cpio_members
uses) and applies the kernel's "later member with the same path wins" rule, so the
two views should be identical: path set, file type, permission bits, regular-file
size and sha256, and symlink targets. Any divergence is a finding. Also reports the
total unpacked rootfs size and flags every path that appears more than once (the
replacement members) with confirmation that the final content equals the LAST one.

zlib/hashlib stdlib only. Usage:
  compare_tree.py BLOB.gz SANDBOX_DIR
Exit 0 if the trees match (and duplicates resolved to the last member); else 1.
"""
import sys, os, zlib, hashlib, stat, struct

def gunzip(p):
    d = zlib.decompressobj(16 + zlib.MAX_WBITS)
    raw = open(p, 'rb').read()
    return d.decompress(raw) + d.flush()

def parse_cpio(buf):
    """Yield members in archive order: dict(name, mode, nlink, rdev, ino, major,
    minor, data) for the newc format."""
    off = 0
    while off + 110 <= len(buf):
        if buf[off:off+6] != b'070701':
            break
        f = [int(buf[off+6+i*8:off+6+i*8+8], 16) for i in range(13)]
        ino, mode, uid, gid, nlink, mtime, fsize, maj, minr, rmaj, rminr, nsize, chk = f
        name = buf[off+110:off+110+nsize-1]
        hdr_end = (off + 110 + nsize + 3) & ~3
        data = buf[hdr_end:hdr_end+fsize]
        data_end = (hdr_end + fsize + 3) & ~3
        yield dict(name=name, mode=mode, nlink=nlink, uid=uid, gid=gid,
                   rmaj=rmaj, rminr=rminr, ino=ino, maj=maj, minr=minr, data=data)
        if name == b'TRAILER!!!':
            break
        off = data_end

def py_tree(cpio):
    """Effective tree after last-writer-wins. Returns {name: record} and the list
    of names that occurred more than once."""
    order = []
    tree = {}
    counts = {}
    for m in parse_cpio(cpio):
        nm = m['name']
        if nm == b'TRAILER!!!':
            continue
        counts[nm] = counts.get(nm, 0) + 1
        typ = m['mode'] & 0o170000
        rec = dict(type=typ, perm=m['mode'] & 0o7777, nlink=m['nlink'])
        if typ == 0o100000:   # regular
            rec['size'] = len(m['data']); rec['sha256'] = hashlib.sha256(m['data']).hexdigest()
        elif typ == 0o120000: # symlink
            rec['target'] = m['data'].rstrip(b'\x00')
        tree[nm] = rec   # later wins
        order.append(nm)
    dups = sorted({n for n, c in counts.items() if c > 1})
    return tree, dups, counts

def kernel_tree(root):
    """Walk the sandbox the kernel wrote. Keys are rootfs-relative byte paths
    (directories included)."""
    tree = {}
    rb = os.fsencode(root.rstrip('/'))
    for dirpath, dirnames, filenames in os.walk(rb):
        for nm in dirnames + filenames:
            full = os.path.join(dirpath, nm)
            rel = full[len(rb)+1:]
            st = os.lstat(full)
            typ = stat.S_IFMT(st.st_mode)
            rec = dict(type=typ, perm=stat.S_IMODE(st.st_mode), nlink=st.st_nlink)
            if typ == stat.S_IFREG:
                rec['size'] = st.st_size
                with open(full, 'rb') as fh:
                    rec['sha256'] = hashlib.sha256(fh.read()).hexdigest()
            elif typ == stat.S_IFLNK:
                rec['target'] = os.readlink(full)
            tree[rel] = rec
    return tree

# map cpio S_IFMT octal to python stat S_IF* for comparison
_CPIO2STAT = {0o100000: stat.S_IFREG, 0o040000: stat.S_IFDIR, 0o120000: stat.S_IFLNK,
              0o020000: stat.S_IFCHR, 0o060000: stat.S_IFBLK, 0o010000: stat.S_IFIFO,
              0o140000: stat.S_IFSOCK}

def main():
    blob, root = sys.argv[1], sys.argv[2]
    cpio = gunzip(blob)
    pt, dups, counts = py_tree(cpio)
    kt = kernel_tree(root)

    # normalize py keys (strip any leading slash — kernel put absolute members at rootfs-relative)
    ptn = {}
    for nm, rec in pt.items():
        key = nm.lstrip(b'/')
        ptn[key] = rec
    rc = 0

    pset, kset = set(ptn), set(kt)
    only_py = pset - kset
    only_k  = kset - pset
    # device nodes may be emulated as placeholder regular files if mknod was denied;
    # account for that rather than flag it.
    print(f"  cpio members (effective, last-wins): {len(ptn)};  kernel tree entries: {len(kt)}")
    if only_py:
        # A member whose PARENT directory is itself absent from the archive cannot be
        # created by the real kernel either (mkdir/open returns -ENOENT and the kernel
        # ignores it): benign, not a defect. Everything else is a real finding.
        benign, real = [], []
        for nm in only_py:
            parent = nm.rsplit(b'/', 1)[0] if b'/' in nm else b''
            (benign if (parent and parent not in ptn) else real).append(nm)
        if benign:
            print(f"  note: {len(benign)} uncreatable cpio member(s) (parent dir not in archive; "
                  f"the real kernel skips them too):")
            for nm in sorted(benign)[:12]:
                print(f"      {nm.decode('latin1')}  ({oct(ptn[nm]['type'])})")
        if real:
            print(f"  [FINDING] {len(real)} path(s) in cpio but not in kernel tree, e.g.:")
            for nm in sorted(real)[:12]:
                print(f"      {nm.decode('latin1')}  ({oct(ptn[nm]['type'])})")
            rc = 1
    if only_k:
        print(f"  [FINDING] {len(only_k)} path(s) in kernel tree but not in cpio, e.g.:")
        for nm in sorted(only_k)[:12]:
            print(f"      {nm.decode('latin1')}")
        rc = 1

    mism_type = mism_perm = mism_size = mism_sha = mism_link = 0
    node_emulated = 0
    examples = []
    for nm in sorted(pset & kset):
        p = ptn[nm]; k = kt[nm]
        pstat_type = _CPIO2STAT.get(p['type'])
        if pstat_type != k['type']:
            # device/fifo/sock emulated as placeholder regular file when mknod denied
            if p['type'] in (0o020000, 0o060000, 0o010000, 0o140000) and k['type'] == stat.S_IFREG:
                node_emulated += 1
                continue
            mism_type += 1
            if len(examples) < 12: examples.append(f"type {nm.decode('latin1')}: cpio={oct(p['type'])} kernel={oct(k['type'])}")
            continue
        if p['perm'] != k['perm']:
            mism_perm += 1
            if len(examples) < 12: examples.append(f"perm {nm.decode('latin1')}: cpio={oct(p['perm'])} kernel={oct(k['perm'])}")
        if p['type'] == 0o100000:
            if p['size'] != k.get('size'):
                mism_size += 1
                if len(examples) < 12: examples.append(f"size {nm.decode('latin1')}: cpio={p['size']} kernel={k.get('size')}")
            elif p['sha256'] != k.get('sha256'):
                mism_sha += 1
                if len(examples) < 12: examples.append(f"sha {nm.decode('latin1')}: cpio={p['sha256'][:12]} kernel={k.get('sha256','')[:12]}")
        if p['type'] == 0o120000 and p.get('target') != (os.fsencode(k['target']) if isinstance(k.get('target'), str) else k.get('target')):
            mism_link += 1
            if len(examples) < 12: examples.append(f"link {nm.decode('latin1')}: cpio={p.get('target')} kernel={k.get('target')}")

    print(f"  mismatches: type={mism_type} perm={mism_perm} size={mism_size} sha256={mism_sha} symlink_target={mism_link}")
    if node_emulated:
        print(f"  note: {node_emulated} device/fifo node(s) emulated as placeholder files in the sandbox (mknod unprivileged) — content not compared")
    for e in examples:
        print(f"      [FINDING] {e}")
    if mism_type or mism_perm or mism_size or mism_sha or mism_link:
        rc = 1

    # last-writer-wins confirmation for duplicate paths
    print(f"  duplicate paths (appear >1 in cpio): {len(dups)}")
    for nm in dups:
        # recompute LAST member bytes and compare to kernel file
        last = None
        for m in parse_cpio(cpio):
            if m['name'] == nm:
                last = m
        key = nm.lstrip(b'/')
        k = kt.get(key)
        if last is None or k is None:
            print(f"      [FINDING] dup {nm.decode('latin1')} missing in tree"); rc = 1; continue
        if (last['mode'] & 0o170000) == 0o100000:
            lsha = hashlib.sha256(last['data']).hexdigest()
            ok = (k.get('sha256') == lsha) and (k['perm'] == (last['mode'] & 0o7777))
            print(f"      {nm.decode('latin1')}: x{counts[nm]}; kernel==LAST member: {'OK' if ok else 'FINDING'} "
                  f"(size {len(last['data'])}, mode {oct(last['mode'] & 0o7777)})")
            if not ok: rc = 1
        else:
            print(f"      {nm.decode('latin1')}: x{counts[nm]} (non-regular)")

    # total unpacked size (regular file bytes = dominant RAM cost of the ramfs)
    total = sum(r.get('size', 0) for r in kt.values() if r['type'] == stat.S_IFREG)
    nfiles = sum(1 for r in kt.values() if r['type'] == stat.S_IFREG)
    ndirs  = sum(1 for r in kt.values() if r['type'] == stat.S_IFDIR)
    nlinks = sum(1 for r in kt.values() if r['type'] == stat.S_IFLNK)
    nnodes = sum(1 for r in kt.values() if r['type'] in (stat.S_IFCHR, stat.S_IFBLK, stat.S_IFIFO, stat.S_IFSOCK))
    print(f"  UNPACKED rootfs: {nfiles} files, {ndirs} dirs, {nlinks} symlinks, {nnodes} nodes; "
          f"regular-file bytes = {total} ({total/1024/1024:.1f} MiB)")
    print("  RESULT:", "OK (kernel tree == cpio, last-wins holds)" if rc == 0 else "FINDINGS ABOVE")
    return rc

if __name__ == '__main__':
    sys.exit(main())
