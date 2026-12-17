#!/usr/bin/env python3
"""test_firmware.py — the image tooling must fail closed (docs/SAFETY.md A1–A6). Negative tests, and (8) the packing
each builder asks for; none of them needs a zopfli build (seconds, not minutes):
  1. append_and_pack refuses an input that is not Gemini's stock file (one byte off);
  2. verify() catches a change outside the initramfs: in another LOAD's data, in the kernel bytes after the
     initramfs, in the header — each packed into a ROM-valid image, so only the stock comparison can catch it;
  3. the kernel-like cpio reader: members after a TRAILER!!! and NUL padding still count, "./x" and "x" are one path,
     the last writer wins, junk after the archives is an error;
  4. gci_members.changes: an added, a changed (content or mode) and a removed path are all reported;
  5. a builder whose verification fails writes nothing (no output, no .partial) and exits nonzero; the builders
     refuse to write over the stock file, also when it is named OUT.partial (the re-review of Addendum 45);
  6. verify() refuses a reference that is not stock, the stock file compared with itself, and a gzip header with
     flags; the cpio check refuses a changed stock record, an appended symlink, setuid file or '..' name, and junk;
  7. check_members (what append_and_pack accepts) refuses a symlink, a setuid file, a '..', '.', '//' or leading-'/'
     path, a path whose parent is not a directory in stock (a symlink, a file), a path that is a directory or symlink
     in stock, and a path appended twice.
  8. the packing each builder hands append_and_pack (run up to that call, which records it and stops: nothing packed
     or written): the add-on builder its ZOPFLI_OPTS, zopfli's blocksplittingmax 60 (DECISIONS Q90); the player test
     builder the same options (Q240: the test image packed as the add-on, its room the add-on packing's); the
     instrumentation builder none, the module's defaults (its image is pinned, v2).
usage: test_firmware.py STOCK.gci"""
import hashlib, io, os, struct, subprocess, sys, tempfile, contextlib
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import sbv2_pack as P, initramfs_rebuild as IR, gci_members as G

fails = 0; checks = 0
def ok(cond, msg):
    global fails, checks; print(("  ok   " if cond else "  FAIL ") + msg); fails += not cond; checks += 1

def repack_with(stock, edit):
    """decrypt stock, let edit(section) change it, fix every LOAD it touched, pack: a ROM-valid image"""
    h = P.parse(stock); sec, _ = P.decrypt_section(stock, h); sec = bytearray(sec)
    for off in edit(sec): P.fix_load(sec, off)
    return P.pack(stock, bytes(sec))

def main():
    stock_path = sys.argv[1]; stock = open(stock_path, "rb").read()
    with tempfile.TemporaryDirectory() as t:
        # 1
        bad = bytearray(stock); bad[-1] ^= 1
        try: IR.append_and_pack(bytes(bad), [("etc/x", b"x", 0o100644)], 0x9100, verbose=False); refused = False
        except SystemExit: refused = True
        ok(refused, "append_and_pack refuses a file that is not Gemini's stock 6.10 (one byte off)")
        # 2
        sec0, zoff, zlen, _, cap = IR.read_initramfs(stock)
        loads = [o for o, op, _ in P.walk_commands(sec0) if op == 2]
        other = [o for o in loads if o != zoff][0]
        def in_other(sec): sec[other + 16] ^= 0x55; return [other]
        def in_kernel_tail(sec): sec[zoff + 16 + IR.GZOFF + cap + 100] ^= 0x55; return [zoff]
        def in_kernel_head(sec): sec[zoff + 16 + 100] ^= 0x55; return [zoff]
        for name, edit in (("another LOAD's data (the bootlets)", in_other), ("the kernel after the initramfs", in_kernel_tail),
                           ("the kernel before the initramfs", in_kernel_head)):
            img = repack_with(stock, edit); p = f"{t}/x.gci"; open(p, "wb").write(img)
            rom_ok = all(g for _, g, _ in P.validate(img))
            with contextlib.redirect_stdout(io.StringIO()): v = IR.verify(stock_path, p)
            ok(rom_ok and not v, f"verify() refuses a ROM-valid image changed in {name}")
        hdr = bytearray(stock); hdr[0x38] ^= 1                      # the header timestamp: the header SHA-1 breaks
        p = f"{t}/h.gci"; open(p, "wb").write(hdr)
        with contextlib.redirect_stdout(io.StringIO()): v = IR.verify(stock_path, p)
        ok(not v, "verify() refuses a changed header")
        # 3
        m = lambda n, d, mode=0o100644, ino=1: IR.cpio_make_member(n, d, ino=ino, mode=mode)
        tr = m("TRAILER!!!", b"", mode=0)
        arc = m("x", b"first") + tr + b"\0" * 64 + m("./x", b"second", 0o100755) + m("/y", b"why") + tr + b"\0" * 7
        ents = IR.cpio_entries_like_kernel(arc); last = {e["name"]: e["data"] for e in ents}
        ok(last.get(b"x") == b"second" and last.get(b"y") == b"why" and len(ents) == 3,
           "members after a TRAILER!!! and NUL padding count; './x' and '/y' resolve like the kernel; the last writer wins")
        try: IR.cpio_entries_like_kernel(arc + b"junk"); raised = False
        except RuntimeError: raised = True
        ok(raised, "junk after the archives is an error (the kernel would reject the initramfs)")
        # 4
        st = {"a": (b"1", 0o100644), "b": (b"2", 0o100755), "c": (b"3", 0o100644)}
        im = {"a": (b"1", 0o100644), "b": (b"2", 0o100644), "d": (b"4", 0o100755)}
        ch, rm = G.changes(st, im)
        ok(ch == {"b", "d"} and rm == {"c"}, "changes(): a mode change, an added path and a removed path are reported")
        # 5
        probe = f"{t}/probe"; open(probe, "wb").write(b"\x7fELF" + b"\0" * 14 + b"\x28\x00" + b"\0" * 100)
        code = f"""
import sys; sys.dont_write_bytecode = True; sys.path.insert(0, {HERE!r}); sys.argv = ["b", {stock_path!r}, "-o", {t + "/out.gci"!r}, "--probe", {probe!r}]
import initramfs_rebuild as IR, build_instrument_fw as B
IR.append_and_pack = lambda d, members, ino, verbose=True: d     # 'built' = stock itself: the members are missing
B.main()
"""
        r = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True)
        ok(r.returncode != 0 and not os.path.exists(f"{t}/out.gci") and not os.path.exists(f"{t}/out.gci.partial"),
           "a builder whose verification fails exits nonzero and leaves neither the output nor a .partial file")
        cp = f"{t}/stockcopy.gci"; open(cp, "wb").write(stock)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "build_instrument_fw.py"), cp, "-o", cp, "--probe", probe],
                           capture_output=True, text=True)
        ok(r.returncode != 0 and hashlib.sha256(open(cp, "rb").read()).hexdigest() == IR.STOCK_SHA256,
           "the instrument builder refuses to write over the stock file (it stays Gemini's)")
        part = f"{t}/o.gci.partial"; open(part, "wb").write(stock)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "build_instrument_fw.py"), part, "-o", f"{t}/o.gci", "--probe", probe],
                           capture_output=True, text=True)
        ok(r.returncode != 0 and hashlib.sha256(open(part, "rb").read()).hexdigest() == IR.STOCK_SHA256 and not os.path.exists(f"{t}/o.gci"),
           "a builder refuses when OUT.partial exists, even when that file is the stock file itself (it stays Gemini's)")
        os.mkdir(f"{t}/adir")
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "build_instrument_fw.py"), stock_path, "-o", f"{t}/adir", "--probe", probe],
                           capture_output=True, text=True)
        ok(r.returncode != 0 and not os.path.lexists(f"{t}/adir.partial"), "a builder refuses a directory as the output, before building (no .partial left)")
        # 6
        notstock = f"{t}/notstock.gci"; open(notstock, "wb").write(bytes(bad))
        with contextlib.redirect_stdout(io.StringIO()) as o: v = IR.verify(notstock, stock_path)
        ok(not v and "the reference is Gemini's stock 6.10 file: FAIL" in o.getvalue(), "verify() refuses a reference that is not the stock file")
        with contextlib.redirect_stdout(io.StringIO()) as o: v = IR.verify(stock_path, stock_path)
        ok(not v, "verify() refuses the stock file compared with itself")
        def gz_flags(sec): sec[zoff + 16 + IR.GZOFF + 3] = 0x10; return [zoff]     # FCOMMENT
        img = repack_with(stock, gz_flags); p = f"{t}/g.gci"; open(p, "wb").write(img)
        with contextlib.redirect_stdout(io.StringIO()) as o: v = IR.verify(stock_path, p)
        ok(all(g for _, g, _ in P.validate(img)) and not v and "gzip header: deflate, flags 0 (the 2.6.31 gunzip skips only FNAME): FAIL" in o.getvalue(),
           "verify() refuses a ROM-valid image whose gzip header has flags (only append_and_pack checked them before)")
        _, _, _, c0, _ = IR.read_initramfs(stock)
        tpos = [x for x in IR.cpio_members(c0) if x["name"] == b"TRAILER!!!"][0]["off"]
        def cpio_ok(c1, expect):
            out = []
            return IR.check_cpio(c0, c1, expect, lambda g, w: out.append(g)) and all(out)
        good = c0[:tpos] + m("usr/bin/x", b"x", 0o100755) + c0[tpos:]
        ok(cpio_ok(good, ["usr/bin/x"]), "the cpio check accepts stock + one plain member (control)")
        changed = bytearray(good); changed[200] ^= 1
        ok(not cpio_ok(bytes(changed), ["usr/bin/x"]), "the cpio check refuses a changed stock record")
        for what, rec in (("symlink", m("usr/bin/x", b"/dev/mem", 0o120777)), ("setuid file", m("usr/bin/x", b"x", 0o104755)),
                          ("'..' name", m("usr/../x", b"x", 0o100755))):
            ok(not cpio_ok(c0[:tpos] + rec + c0[tpos:], None), f"the cpio check refuses an appended {what}")
        ok(not cpio_ok(good + b"junk", ["usr/bin/x"]), "the cpio check refuses junk after the archive")
        tree0 = {}
        for e in IR.cpio_entries_like_kernel(c0): tree0[e["name"].decode()] = e["mode"]
        lnk = next(n for n, md in sorted(tree0.items()) if md & 0o170000 == 0o120000)
        dr = next(n for n, md in sorted(tree0.items()) if md & 0o170000 == 0o040000 and "/" in n)
        for what, rec in ((f"a file under the stock symlink /{lnk}", m(lnk + "/x", b"x", 0o100755)),
                          (f"a file over the stock directory /{dr}", m(dr, b"x", 0o100755))):
            ok(not cpio_ok(c0[:tpos] + rec + c0[tpos:], None), f"the cpio check refuses {what} (what append_and_pack refuses, re-checked on the image)")
        ok(not cpio_ok(good, ["usr/bin/y"]), "the cpio check refuses members other than the expected ones")
        # 7
        tree = {}
        for e in IR.cpio_entries_like_kernel(c0): tree[e["name"].decode()] = e["mode"]
        symlink = next(n for n, md in sorted(tree.items()) if md & 0o170000 == 0o120000)
        sdir = next(n for n, md in sorted(tree.items()) if md & 0o170000 == 0o040000 and "/" in n)
        sfile = next(n for n, md in sorted(tree.items()) if md & 0o170000 == 0o100000 and "/" in n)
        for what, mem in (("a symlink", [("usr/bin/x", b"x", 0o120777)]), ("a setuid file", [("usr/bin/x", b"x", 0o104755)]),
                          ("a '..' path", [("usr/../x", b"x", 0o100755)]), ("a './' path", [("./usr/bin/x", b"x", 0o100755)]),
                          ("a '//' path", [("usr//bin/x", b"x", 0o100755)]), ("a leading '/'", [("/usr/bin/x", b"x", 0o100755)]),
                          (f"a path under the stock symlink /{symlink}", [(symlink + "/x", b"x", 0o100755)]),
                          (f"a path under the stock file /{sfile}", [(sfile + "/x", b"x", 0o100755)]),
                          (f"the stock directory /{sdir} as a file", [(sdir, b"x", 0o100755)]),
                          (f"the stock symlink /{symlink} as a file", [(symlink, b"x", 0o100755)]),
                          ("a path twice", [("usr/bin/x", b"x", 0o100755), ("usr/bin/x", b"y", 0o100755)])):
            try: IR.check_members(c0, mem); refused = False
            except SystemExit: refused = True
            ok(refused, f"append_and_pack refuses {what}")
        try: IR.check_members(c0, [("usr/bin/x", b"x", 0o100755), ("etc/rc.d/rc.local", b"x", 0o100755)]); accepted = True
        except SystemExit: accepted = False
        ok(accepted, "append_and_pack accepts a new file and a replaced stock file (control)")
        # 8
        def packing(builder, args):
            """run BUILDER's main() up to append_and_pack, which prints the zopfli_opts it is handed and exits 7"""
            code = f"""
import sys; sys.dont_write_bytecode = True; sys.path.insert(0, {HERE!r}); sys.argv = ["b", {stock_path!r}] + {args!r}
import initramfs_rebuild as IR, {builder} as B
def record(d, members, ino, verbose=True, zopfli_opts=None): print("PACKING", repr(zopfli_opts)); raise SystemExit(7)
IR.append_and_pack = record
B.main()
"""
            r = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True)
            got = [l[len("PACKING "):] for l in r.stdout.splitlines() if l.startswith("PACKING ")]
            return got[0] if r.returncode == 7 and len(got) == 1 else f"(no call recorded: exit {r.returncode}) {r.stderr[-300:]}"
        import build_addon_fw as A
        tools = ["--input-test", probe, "--output-test", probe, "--netd", probe]
        addon = packing("build_addon_fw", ["-o", f"{t}/a.gci", "--player", probe] + tools)
        player = packing("build_player_fw", ["-o", f"{t}/p.gci", "--test-only", "--player", probe] + tools)
        instr = packing("build_instrument_fw", ["-o", f"{t}/i.gci", "--probe", probe])
        ok(A.ZOPFLI_OPTS == {"blocksplittingmax": 60} and addon == repr(A.ZOPFLI_OPTS),
           f"the add-on builder packs with its ZOPFLI_OPTS, zopfli's blocksplittingmax 60 (DECISIONS Q90): {addon}")
        ok(player == repr(A.ZOPFLI_OPTS),
           f"the player test builder packs as the add-on builder does (DECISIONS Q240: the test image's room is the add-on packing's): {player}")
        ok(instr == "None", f"the instrumentation builder packs with the module's defaults (its image is pinned, v2): {instr}")
        ok(not any(os.path.lexists(f"{t}/{n}") for n in ("a.gci", "a.gci.partial", "p.gci", "p.gci.partial", "i.gci", "i.gci.partial")),
           "those three runs, stopped at the packer, wrote no image and no .partial file")
    print(f"FIRMWARE TOOLING TESTS PASSED ({checks} checks)" if not fails else f"FIRMWARE TOOLING TESTS FAILED ({fails} of {checks})")
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
