#!/usr/bin/env python3
"""
build_instrument_fw.py — the instrumentation image: Gemini's stock 6.10 with a background logger appended to
/etc/rc.d/rc.local, plus the player's pre-flight files under NON-boot names. Kernel, bootlets, inittab, rcS,
cdmp_next and BusyBox stay byte-identical, so the unit boots iff stock boots; reflashing stock removes it.

  members appended to the initramfs (inodes 0x9100+i, mode 0755, in this order):
    etc/rc.d/rc.local                = the stock rc.local (taken from the stock image itself) + firmware/instrument/mdj_logger.sh
    usr/bin/mdj_probe                = player/onbox/mdj_probe.c, cross-built (--probe)
    usr/bin/mdj_dryrun_checker.sh    = player/boot/mdj_checker.sh   (run only as MDJ_DRYRUN=1: decides, touches nothing)
    usr/bin/mdj_dryrun_wrapper.sh    = player/boot/checker_wrapper.sh (only `sh -n`)
  What the logger does and why it is safe: docs/FINDINGS.md Addendum 44; the rules it obeys: docs/SAFETY.md B, C.

Fails closed: the stock image must be Gemini's 6.10 file (sha256 d0983e3f...), the logger must pass
firmware/instrument/static_rules.py, and the result must pass every boot-ROM rule and re-unpack to exactly these members.

Writes OUT only once every check passed (through a temporary file next to it); refuses to write over the stock file
and refuses an output name the unit's updater lists ("cdmpnext_update..."): rename the copy ON THE STICK only.

usage: build_instrument_fw.py STOCK.gci -o OUT.gci --probe mdj_probe.armv5
"""
import sys, os, argparse, hashlib, subprocess, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, HERE)
import initramfs_rebuild as IR

LOGGER = os.path.join(HERE, "instrument", "mdj_logger.sh")
CHECKER = os.path.join(ROOT, "player", "boot", "mdj_checker.sh")
WRAPPER = os.path.join(ROOT, "player", "boot", "checker_wrapper.sh")
INO_BASE = 0x9100

def members_for(stock, probe):
    rc = IR.last_members(stock)["etc/rc.d/rc.local"][0]
    return [("etc/rc.d/rc.local", rc + open(LOGGER, "rb").read(), 0o100755),
            ("usr/bin/mdj_probe", open(probe, "rb").read(), 0o100755),
            ("usr/bin/mdj_dryrun_checker.sh", open(CHECKER, "rb").read(), 0o100755),
            ("usr/bin/mdj_dryrun_wrapper.sh", open(WRAPPER, "rb").read(), 0o100755)]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("stock"); ap.add_argument("-o", "--out", required=True)
    ap.add_argument("--probe", required=True, help="the ARM probe binary (cross-built from player/onbox/mdj_probe.c)")
    a = ap.parse_args()
    IR.output_guard(a.stock, a.out)
    stock = IR.open_stock(open(a.stock, "rb").read())
    pb = open(a.probe, "rb").read()
    if pb[:4] != b"\x7fELF" or pb[0x12:0x14] != b"\x28\x00": raise SystemExit("--probe must be an ARM ELF")
    members = members_for(stock, a.probe)
    with tempfile.TemporaryDirectory() as t:                     # the logger's text rules, before anything is built
        open(f"{t}/rc.local", "wb").write(members[0][1])
        open(f"{t}/rc.local.stock", "wb").write(IR.last_members(stock)["etc/rc.d/rc.local"][0])
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "instrument", "static_rules.py"),
                            f"{t}/rc.local", f"{t}/rc.local.stock"], capture_output=True, text=True)
    if r.returncode != 0:
        sys.stdout.write(r.stdout + r.stderr)
        raise SystemExit("the logger breaks a static rule: refusing to build")
    print("[rules] the rc.local passes firmware/instrument/static_rules.py")
    img = IR.append_and_pack(stock, members, INO_BASE)
    if not IR.write_verified(a.stock, a.out, img, members):
        print("RESULT: FAILED (nothing written)"); sys.exit(1)
    print(f"[*] wrote {a.out} ({len(img)} B) sha256 {hashlib.sha256(img).hexdigest()}")
    print("RESULT: ALL OK")

if __name__ == "__main__":
    main()
