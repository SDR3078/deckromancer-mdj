#!/usr/bin/env python3
"""gci_members.py — what a firmware image will actually put in the rootfs (FINDINGS Addendum 42).

The kernel unpacks the initramfs cpio in order and a later member with the same path replaces an earlier one, so the
file the box runs is the LAST member of that name. This prints, for each NAME, the sha256, size and mode of that last
member; with --expect NAME=FILE pairs it compares each against a local file instead and exits nonzero on any
difference (verify.sh: an image carries exactly the current sources, reviewer finding A1); with --extract DIR it
writes the last members of the given NAMEs under DIR with their modes (what the tests then run).

usage: gci_members.py IMAGE.gci NAME [NAME...]
       gci_members.py IMAGE.gci --expect usr/bin/mdj_player=build/mdj_player.armv5 [...]
       gci_members.py IMAGE.gci --extract DIR NAME [NAME...]
       gci_members.py IMAGE.gci --changed-vs STOCK.gci NAME [NAME...]   (exactly these paths differ from stock)
"""
import hashlib, os, sys
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import initramfs_rebuild as IR

def changes(stock_last, img_last):
    """(paths added or changed, paths removed) of an image's rootfs against stock's: last member of each path, by
    content and mode"""
    changed = {n for n in img_last if n not in stock_last or img_last[n] != stock_last[n]}
    return changed, set(stock_last) - set(img_last)

def main():
    if len(sys.argv) < 3: print(__doc__); sys.exit(2)
    img = sys.argv[1]; args = sys.argv[2:]; last = IR.last_members(open(img, "rb").read()); bad = 0
    if args[0] == "--expect":
        for pair in args[1:]:
            name, path = pair.split("=", 1)
            if name not in last: print(f"  MISSING /{name}"); bad += 1; continue
            data, mode = last[name]; want = open(path, "rb").read()
            ok = data == want
            print(f"  {'same' if ok else 'DIFFERENT'}  /{name}  {hashlib.sha256(data).hexdigest()[:16]}  vs {path} {hashlib.sha256(want).hexdigest()[:16]}  mode {mode & 0o7777:o}")
            bad += not ok
        print(f"{os.path.basename(img)}: {'ALL MEMBERS CURRENT' if not bad else f'{bad} STALE OR MISSING'}")
    elif args[0] == "--changed-vs":
        # A5 of docs/SAFETY.md: compared with the stock image, exactly these paths may be added or changed, nothing removed
        stock = IR.last_members(open(args[1], "rb").read()); want = set(args[2:])
        changed, removed = changes(stock, last)
        for n in sorted(changed): print(f"  {'added  ' if n not in stock else 'changed'}  /{n}")
        for n in sorted(removed): print(f"  REMOVED  /{n}")
        bad = (changed != want) + bool(removed)
        print(f"{os.path.basename(img)}: " + ("changes vs stock are exactly the expected members" if not bad else
              f"UNEXPECTED: changed {sorted(changed - want)}, missing {sorted(want - changed)}, removed {sorted(removed)}"))
    elif args[0] == "--extract":
        out = args[1]
        for name in args[2:]:
            if name not in last: print(f"MISSING /{name}"); bad += 1; continue
            data, mode = last[name]; p = os.path.join(out, name)
            os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(data); os.chmod(p, mode & 0o7777)
            print(f"{hashlib.sha256(data).hexdigest()}  {len(data):8d}  {mode & 0o7777:o}  {p}")
    else:
        for name in args:
            if name not in last: print(f"MISSING /{name}"); bad += 1; continue
            data, mode = last[name]
            print(f"{hashlib.sha256(data).hexdigest()}  {len(data):8d}  {mode & 0o7777:o}  /{name}")
    sys.exit(1 if bad else 0)

if __name__ == "__main__":
    main()
