#!/usr/bin/env python3
"""
build_addon_fw.py — the ADD-ON image (FINDINGS Addendum 50): Gemini's stock 6.10 with a background dispatcher appended
to /etc/rc.d/rc.local and the player bring-up set baked under NON-boot names. The ONLY boot-path change is rc.local
(exactly like the instrument image): inittab, rcS, the stock keep-alive usr/bin/cdmp_next_checker.sh, cdmp_next, the
kernel and BusyBox stay byte-identical, so the unit boots iff stock boots and a power-cycle with no stick is a stock
unit. What the dispatcher does and why it is recoverable: docs/SAFETY.md §E/§4 and FINDINGS Addendum 50.

  members appended to the initramfs (inodes 0x9300+i, mode 0755 unless noted):
    etc/rc.d/rc.local      = the stock rc.local (from the stock image itself) + firmware/addon/mdj_addon.sh
    usr/bin/mdj_checker.sh = player/boot/mdj_checker.sh (run in add-on mode: MDJ_FROM_RCLOCAL=1; opt-in via MDJ_PLAYER)
    usr/bin/mdj_report     = "#!/bin/sh\n" + firmware/instrument/mdj_logger.sh (the v2 read-only report, verbatim bytes),
                             run only in observe mode as `mdj_report start`
    usr/bin/mdj_player     = the player (ARMv5 musl static)
    usr/bin/mdj_netd, usr/bin/mdj_input_test, usr/bin/mdj_output_test  = bring-up tools (player/onbox)
    etc/mdj_build.txt      = the sha256 of every member (reproducible: no timestamp)

The rc.local block must pass firmware/addon/static_rules_addon.py (it may only background the checker; its bytes must be
plain ASCII), no member but rc.local may replace a stock file (refused here, and verify.sh §3 proves it on the result
with gci_members --changed-vs), the result must satisfy every boot-ROM rule and re-unpack to exactly these members, and
the output name is guarded as elsewhere.

usage: build_addon_fw.py STOCK.gci -o OUT.gci --player P --netd N --input-test I --output-test O
"""
import sys, os, argparse, hashlib, subprocess, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, HERE)
import initramfs_rebuild as IR

ADDON = os.path.join(HERE, "addon", "mdj_addon.sh")
CHECKER = os.path.join(ROOT, "player", "boot", "mdj_checker.sh")
LOGGER = os.path.join(HERE, "instrument", "mdj_logger.sh")   # becomes /usr/bin/mdj_report (observe mode's read-only report)
RULES = os.path.join(HERE, "addon", "static_rules_addon.py")
INO_BASE = 0x9300
# zopfli 0.4.3 options for the add-on's initramfs: up to 60 deflate blocks per 1,000,000 B master block (the module's
# default is 15). Same cpio, same checks; a smaller gzip, and a slower build.
ZOPFLI_OPTS = {"blocksplittingmax": 60}

def arm_elf(b, what):
    if b[:4] != b"\x7fELF" or b[0x12:0x14] != b"\x28\x00": raise SystemExit(f"{what} must be an ARM ELF")
    return b

def report_bytes():
    """the read-only report = the v2 logger bytes with a shebang, so it runs standalone as `mdj_report start`"""
    body = open(LOGGER, "rb").read()
    return b"#!/bin/sh\n" + body

def members_for(stock, player, netd, itest, otest):
    rc = IR.last_members(stock)["etc/rc.d/rc.local"][0]
    ck = open(CHECKER, "rb").read()
    if not ck.startswith(b"#!/bin/sh"): raise SystemExit("the checker must be a /bin/sh script")
    pl = arm_elf(open(player, "rb").read(), "--player")
    nd = arm_elf(open(netd, "rb").read(), "--netd")
    it = arm_elf(open(itest, "rb").read(), "--input-test")
    ot = arm_elf(open(otest, "rb").read(), "--output-test")
    rep = report_bytes()
    h16 = lambda b: hashlib.sha256(b).hexdigest()[:16]
    build_id = ("mdj add-on image (Addendum 50): rc.local+addon %s checker %s report %s player %s netd %s "
                "input_test %s output_test %s\n" % (h16(open(ADDON, "rb").read()), h16(ck), h16(rep), h16(pl),
                h16(nd), h16(it), h16(ot))).encode()
    return [("etc/rc.d/rc.local", rc + open(ADDON, "rb").read(), 0o100755),
            ("usr/bin/mdj_checker.sh", ck, 0o100755),
            ("usr/bin/mdj_report", rep, 0o100755),
            ("usr/bin/mdj_player", pl, 0o100755),
            ("usr/bin/mdj_netd", nd, 0o100755),
            ("usr/bin/mdj_input_test", it, 0o100755),
            ("usr/bin/mdj_output_test", ot, 0o100755),
            ("etc/mdj_build.txt", build_id, 0o100644)]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("stock"); ap.add_argument("-o", "--out", required=True)
    for t in ("player", "netd", "input-test", "output-test"): ap.add_argument("--" + t, required=True)
    a = ap.parse_args()
    IR.output_guard(a.stock, a.out)
    stock = IR.open_stock(open(a.stock, "rb").read())
    members = members_for(stock, a.player, a.netd, a.input_test, a.output_test)
    # the add-on's one boot-path change is rc.local: refuse here, not only in verify.sh, any member that would replace
    # another stock file (cdmp_next_checker.sh above all; the review of Addendum 50)
    replaced = [n for n, _, _ in members if n in IR.last_members(stock)]
    if replaced != ["etc/rc.d/rc.local"]:
        raise SystemExit("the add-on may replace only etc/rc.d/rc.local; these members would replace stock files: %r" % replaced)
    print("[members] the only stock file replaced is etc/rc.d/rc.local; the rest are new names")
    with tempfile.TemporaryDirectory() as t:                     # the rc.local block's text rules, before building
        open(f"{t}/rc.local", "wb").write(members[0][1])
        open(f"{t}/rc.local.stock", "wb").write(IR.last_members(stock)["etc/rc.d/rc.local"][0])
        r = subprocess.run([sys.executable, "-I", RULES, f"{t}/rc.local", f"{t}/rc.local.stock"],
                           capture_output=True, text=True)
    if r.returncode != 0:
        sys.stdout.write(r.stdout + r.stderr)
        raise SystemExit("the rc.local add-on block breaks a static rule: refusing to build")
    print("[rules] the rc.local passes firmware/addon/static_rules_addon.py")
    img = IR.append_and_pack(stock, members, INO_BASE, zopfli_opts=ZOPFLI_OPTS)
    if not IR.write_verified(a.stock, a.out, img, members):
        print("RESULT: FAILED (nothing written)"); sys.exit(1)
    print(f"[*] wrote {a.out} ({len(img)} B) sha256 {hashlib.sha256(img).hexdigest()}")
    print("RESULT: ALL OK")

if __name__ == "__main__":
    main()
