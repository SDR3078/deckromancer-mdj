#!/usr/bin/env python3
"""
make_selftest_cpio.py — emit a tiny gzip'd newc cpio that exercises the kernel
unpacker paths the three firmware images do NOT contain, so the harness can be
validated with a known answer:
  - a hardlink pair (two regular members, nlink=2, colliding dev/ino; GNU-cpio
    convention: the earlier link carries no data, the last carries it) -> the
    kernel's maybe_link()/find_link() must sys_link the second to the first;
  - a directory, a symlink, and a replaced path (two members, last wins).
Writes BLOB.gz. The runner unpacks it and checks the result.
"""
import sys, zlib, struct

def member(name, data=b'', mode=0o100644, ino=1, nlink=1, rmaj=0, rminr=0):
    name_b = name.encode() if isinstance(name, str) else name
    fields = [ino, mode, 0, 0, nlink, 0, len(data), 0, 0, rmaj, rminr, len(name_b)+1, 0]
    hdr = b'070701' + b''.join(b'%08X' % (x & 0xffffffff) for x in fields)
    blob = hdr + name_b + b'\x00'
    blob += b'\x00' * ((-len(blob)) % 4)
    blob += data
    blob += b'\x00' * ((-len(blob)) % 4)
    return blob

def main():
    out = sys.argv[1]
    members = b''
    members += member('.', mode=0o040755, ino=10, nlink=2)
    members += member('dir', mode=0o040755, ino=11, nlink=2)
    members += member('dir/file', b'HELLO\n', mode=0o100644, ino=12)
    # replaced path: last member wins (content "SECOND", mode 0755)
    members += member('dup', b'FIRST\n', mode=0o100644, ino=13)
    members += member('dup', b'SECOND\n', mode=0o100755, ino=14)
    # hardlink pair: same dev(maj/min=0/0) + ino=99, nlink=2; first is the data-less
    # stub, last carries the bytes (GNU cpio newc convention)
    members += member('hl_a', b'', mode=0o100644, ino=99, nlink=2)
    members += member('hl_b', b'LINKED\n', mode=0o100644, ino=99, nlink=2)
    # symlink
    members += member('lnk', b'dir/file', mode=0o120777, ino=15)
    members += member('TRAILER!!!', b'', mode=0, ino=0, nlink=1)
    gz = zlib.compress(members, 9)
    # wrap as gzip (zlib.compress is zlib-wrapped; build a proper gzip container)
    import gzip, io
    bio = io.BytesIO()
    with gzip.GzipFile(fileobj=bio, mode='wb', mtime=0) as g:
        g.write(members)
    open(out, 'wb').write(bio.getvalue())
    print(f"wrote {out} ({len(bio.getvalue())} B gzip, {len(members)} B cpio)")

if __name__ == '__main__':
    main()
