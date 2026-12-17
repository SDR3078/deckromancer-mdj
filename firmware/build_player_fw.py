#!/usr/bin/env python3
"""
build_player_fw.py — the firmware image WITH the replacement player: Gemini's stock 6.10 with these initramfs members
appended (inodes 0x9200+i; a later member of a path replaces the earlier one when the kernel unpacks):
  usr/bin/mdj_player              the player (ARMv5 musl static, cross-built from player/src)
  usr/bin/mdj_checker.sh          player/boot/mdj_checker.sh: stock boot parity, the MDJ_STOCK hatch, the player
                                  candidates, the watchdog, the give-up chain down to the stock app (Addendum 42)
  usr/bin/cdmp_next_checker.sh    REPLACED by player/boot/checker_wrapper.sh (inittab runs it once): runs the checker;
                                  should that ever end, stops any player and runs the stock keep-alive loop
  etc/mdj_build.txt               build id: the sha256 of every member (no timestamp: the image is reproducible)
  usr/bin/mdj_input_test, usr/bin/mdj_output_test, usr/bin/mdj_netd   bring-up tools (player/onbox)
Kernel, cdmp_next, the driver and everything else stay byte-identical. The initramfs is packed as the add-on's is
(build_addon_fw.ZOPFLI_OPTS, zopfli's blocksplittingmax 60: DECISIONS Q90; for this image since Q240), so the room this
test image leaves is measured with the add-on's packing; the unpacked files are the same with any packing.

NOT CLEARED FOR FLASHING (docs/SAFETY.md §4, docs/RELEASES.md): the first player image must be the opt-in build
(Addendum 43 H, not written yet) and comes only after the instrumentation-v2 gate. Until then this builder runs only
with --test-only (what verify.sh does), and it refuses output names the unit's updater would offer
("cdmpnext_update..."), so a test build can't be flashed by accident.

usage: build_player_fw.py STOCK.gci -o OUT.gci --test-only --player P --input-test I --output-test O --netd N
"""
import sys, os, argparse, hashlib
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, HERE)
import initramfs_rebuild as IR
from build_addon_fw import ZOPFLI_OPTS   # the add-on builder's packing, the one definition (DECISIONS Q90, Q240)

CHECKER = os.path.join(ROOT, "player", "boot", "mdj_checker.sh")
WRAPPER = os.path.join(ROOT, "player", "boot", "checker_wrapper.sh")
INO_BASE = 0x9200

def arm_elf(b, what):
    if b[:4] != b"\x7fELF" or b[0x12:0x14] != b"\x28\x00": raise SystemExit(f"{what} must be an ARM ELF")
    return b

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("stock"); ap.add_argument("-o", "--out", required=True)
    ap.add_argument("--test-only", action="store_true", required=True,
                    help="required: no player image is cleared for flashing yet (docs/RELEASES.md)")
    for t in ("player", "input-test", "output-test", "netd"): ap.add_argument("--" + t, required=True)
    a = ap.parse_args()
    IR.output_guard(a.stock, a.out)                 # the stock file, an updater name, a stale .partial: refused
    stock = IR.open_stock(open(a.stock, "rb").read())
    pl = arm_elf(open(a.player, "rb").read(), "--player"); ck = open(CHECKER, "rb").read(); wr = open(WRAPPER, "rb").read()
    if not (ck.startswith(b"#!/bin/sh") and wr.startswith(b"#!/bin/sh")): raise SystemExit("checker and wrapper must be /bin/sh scripts")
    if not (b"/usr/bin/mdj_checker.sh" in wr and b"cdmp_next &" in wr):
        raise SystemExit("the wrapper must run /usr/bin/mdj_checker.sh and end in the stock loop")
    tools = [("usr/bin/mdj_input_test", arm_elf(open(a.input_test, "rb").read(), "--input-test")),
             ("usr/bin/mdj_output_test", arm_elf(open(a.output_test, "rb").read(), "--output-test")),
             ("usr/bin/mdj_netd", arm_elf(open(a.netd, "rb").read(), "--netd"))]
    h16 = lambda b: hashlib.sha256(b).hexdigest()[:16]
    build_id = ("mdj player test build (NOT CLEARED FOR FLASHING): player %s checker %s wrapper %s input_test %s "
                "output_test %s netd %s\n" % (h16(pl), h16(ck), h16(wr), *(h16(d) for _, d in tools))).encode()
    members = [("usr/bin/mdj_player", pl, 0o100755), ("usr/bin/mdj_checker.sh", ck, 0o100755),
               ("usr/bin/cdmp_next_checker.sh", wr, 0o100755), ("etc/mdj_build.txt", build_id, 0o100644)] + \
              [(n, d, 0o100755) for n, d in tools]
    img = IR.append_and_pack(stock, members, INO_BASE, zopfli_opts=ZOPFLI_OPTS)
    if not IR.write_verified(a.stock, a.out, img, members):
        print("RESULT: FAILED (nothing written)"); sys.exit(1)
    print(f"[*] wrote {a.out} ({len(img)} B) sha256 {hashlib.sha256(img).hexdigest()}  -- TEST BUILD, NOT FOR FLASHING")
    print("RESULT: OK")

if __name__ == "__main__":
    main()
