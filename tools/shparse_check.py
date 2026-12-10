#!/usr/bin/env python3
"""shparse_check.py — every shell script in the project parses with the gate machine's shells (DECISIONS Q68 (1), Sander's
decision of 2026-11-15; FINDINGS Addendum 82 §16). Release A58's finish script never parsed under the gate machine's bash 5.2
(an apostrophe in one message opened a quote) and nothing noticed for weeks: this check runs before a release needs them.

  shparse_check.py ROOT [--busybox STOCK_ROOT]
  shparse_check.py --selftest [--busybox STOCK_ROOT]

A shell script: a file named *.sh, or one whose first line is #! naming sh, bash, dash or ash (through env too), anywhere
under ROOT but .git and __pycache__. Each is parsed, never run:
  - a script whose first line names bash (#!/bin/bash, #!/usr/bin/env bash): `bash -n`;
  - every other one (#!/bin/sh, and the two rc.local blocks, firmware/addon/mdj_addon.sh and firmware/instrument/mdj_logger.sh,
    which have no first line of their own: the stock rc.local's shell runs them): `dash -n`, the gate machine's /bin/sh
    (Ubuntu 24.04's dash; called by name, so another machine's /bin/sh cannot stand in);
  - with --busybox, the boot path's four scripts (BOOT below) also under the stock BusyBox 1.15 ash the gate already uses
    (STOCK_ROOT: the stock rootfs verify.sh unpacks, or CK_BUSYBOX_ROOT), as `busybox sh -n`, run by qemu-arm-static with the
    rootfs as its library prefix. That ash refuses what dash takes, $(( )) among them (it was built without arithmetic).
Each of BOOT must be found and parse; a script that does not parse, or a boot script not found, fails the check.
Exit 0 and a last line "SHELL PARSE PASSED: N scripts (B under bash -n, D under dash -n[; ...])" when every script parses; 1 with
"SHELL PARSE FAILED: ..." otherwise; 2: usage. verify.sh pins that whole line, so its counts too (35 scripts, 24 under bash -n and
11 under dash -n, at release A59; Fable's second opinion on A59, its F4): a walk that stopped finding scripts fails, and a
script added or taken away moves the pin with it. Since release A60 (FINDINGS Addendum 87 §8) the public copy, told by
release/check_pins.py's marks (no HANDOVER.md, docs/DECISIONS.md or maint/; a docs/DEVELOPING.md), is held to its own count,
31 (20 and 11): it leaves out maint/'s four bash scripts; every other tree to 35. This script itself is unchanged by that.
Not seen (F4): a file not named *.sh whose first line names its shell another way (`#!/usr/bin/env -S bash -e`: env's first
word is an option; `#!/bin/busybox sh`: the program is busybox), or a shell this list leaves out (ksh, zsh, mksh); a link (it
is skipped); a here-document left open (`bash -n` warns and `dash -n` says nothing: both exit 0) — none of these is in the tree
at release A59; and shell code inside a string that runs later, which parses here as a string only: verify.sh's leg commands
(chk evals them when the run reaches them), a `bash -c` or `sh -c` argument, a Python subprocess's command line.

The selftest plants scripts in a temporary folder and runs the same walk on it: each broken plant must be refused by the
shell its rule names, and nothing else (PLANTS: the A58 apostrophe under bash; an array, process substitution and a
`function` under dash; a shebang-less .sh block and a script found by its first line alone, each with an `if` left open; a
boot script whose $(( )) dash takes and the box's ash refuses, with --busybox), and each clean plant must pass (CLEAN: a bash
script with arrays, which dash would refuse, so the shell is chosen by the first line; a #!/usr/bin/env sh script; a block
without a first line). It prints "SHELL PARSE SELFTEST PASSED (N plants, M clean)": 7 and 3 with --busybox, 6 and 3
without; verify.sh pins the first. This check and its selftest are among the gate's own checkers (HANDOVER.md §7).
"""
import os, re, shutil, subprocess, sys, tempfile

sys.dont_write_bytecode = True
# the boot path's shell scripts (AGENTS.md, HANDOVER §3 rule 4); the builders and the packer are Python
BOOT = ("firmware/addon/mdj_addon.sh", "firmware/instrument/mdj_logger.sh", "player/boot/mdj_checker.sh",
        "player/boot/checker_wrapper.sh")
SHEBANG = re.compile(rb"^#!\s*(\S+)(?:\s+(\S+))?")
SHELLS = {"sh", "bash", "dash", "ash"}

def interpreter(first):
    """the shell a first line names (the program, or env's argument), or None"""
    m = SHEBANG.match(first)
    if not m: return None
    prog = os.path.basename(m.group(1).decode("latin1"))
    if prog == "env" and m.group(2): prog = os.path.basename(m.group(2).decode("latin1"))
    return prog if prog in SHELLS else None

def scripts(root):
    """(relative path, shell to parse it with) for every shell script under root, in sorted order"""
    out = []
    for dp, dn, fn in os.walk(root):
        dn[:] = sorted(d for d in dn if d not in (".git", "__pycache__"))
        for f in sorted(fn):
            p = os.path.join(dp, f)
            if os.path.islink(p) or not os.path.isfile(p): continue
            with open(p, "rb") as fh: first = fh.readline(256)
            sh = interpreter(first)
            if sh is None and not f.endswith(".sh"): continue
            out.append((os.path.relpath(p, root), "bash" if sh == "bash" else "dash"))
    return out

def parse(cmd, path):
    r = subprocess.run(cmd + [path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    return r.returncode, r.stdout.decode("utf-8", "replace").strip().splitlines()[-1:] if r.returncode else []

def check(root, busybox, boot=BOOT, quiet=False):
    """parse every script under root; returns (failures, lines)"""
    found = scripts(root); lines = []; bad = []
    names = {p for p, _ in found}
    for b in boot:
        if b not in names: bad.append(f"{b}: a boot-path script, not found"); lines.append(f"  FAIL  {b}: not found")
    for p, sh in found:
        rc, err = parse([sh, "-n"], os.path.join(root, p))
        if rc: bad.append(f"{p}: {sh} -n exit {rc}: {err[0] if err else ''}")
        lines.append(f"  {'ok  ' if rc == 0 else 'FAIL'}  {sh} -n {p}" + (f": {err[0] if err else rc}" if rc else ""))
        if busybox and p in boot:
            bb = os.path.join(busybox, "bin", "busybox")
            rc, err = parse(["qemu-arm-static", "-L", busybox, bb, "sh", "-n"], os.path.join(root, p))
            if rc: bad.append(f"{p}: the box's BusyBox ash -n exit {rc}: {err[0] if err else ''}")
            lines.append(f"  {'ok  ' if rc == 0 else 'FAIL'}  the box's BusyBox ash -n {p}" + (f": {err[0] if err else rc}" if rc else ""))
    nb = sum(1 for _, s in found if s == "bash")
    summary = (f"{len(found)} scripts ({nb} under bash -n, {len(found) - nb} under dash -n"
               + (f"; the boot path's {len(boot)} also under the box's BusyBox ash)" if busybox else ")"))
    return bad, lines, summary

PLANTS = [  # (path, content, the shell that must refuse it: "bash", "dash" or "ash"), each broken
    ("rel/finish.sh", "#!/usr/bin/env bash\n"
     "LOG=\"${5:?LOG_NAME: verify_addon.txt for a release's clearing run, its own name for any other}\"\necho \"$LOG\"\n", "bash"),
    ("t/array.sh", "#!/bin/sh\na=(1 2)\necho \"$a\"\n", "dash"),
    ("t/procsub.sh", "#!/bin/sh\ndiff <(echo a) <(echo b)\n", "dash"),
    ("t/function.sh", "#!/bin/sh\nfunction f() { :; }\nf\n", "dash"),
    ("t/block.sh", "case \"$1\" in\n  start) if [ -x /bin/true ]; then echo go;;\nesac\n", "dash"),
    ("t/stubs/noext", "#!/bin/sh\nif true; then\n  echo x\n", "dash"),
    ("boot/arith.sh", "#!/bin/sh\nn=0\nn=$((n + 1))\necho \"$n\"\n", "ash"),
]
CLEAN = [
    ("t/arrays.sh", "#!/usr/bin/env bash\na=(1 2)\necho \"${a[@]}\" <(echo b)\n"),
    ("t/envsh", "#!/usr/bin/env sh\nset -u\nfor x in a b; do echo \"$x\"; done\n"),
    ("t/plainblock.sh", "case \"$1\" in\n  start) [ -x /bin/true ] && echo go ;;\n  stop) : ;;\nesac\n"),
]

def selftest(busybox):
    fails = 0; n_pl = 0
    with tempfile.TemporaryDirectory(prefix="shparse_") as tmp:
        for path, text, shell in PLANTS:
            if shell == "ash" and not busybox: continue
            d = os.path.join(tmp, f"p{n_pl}"); os.makedirs(os.path.dirname(os.path.join(d, path)))
            with open(os.path.join(d, path), "w") as f: f.write(text)
            boot = (path,) if shell == "ash" else ()
            bad, lines, _ = check(d, busybox if shell == "ash" else None, boot=boot)
            want = {"bash": "bash -n", "dash": "dash -n", "ash": "BusyBox ash -n"}[shell]
            hit = len(bad) == 1 and want in bad[0] and path in bad[0]
            # a boot plant must also pass dash: only the box's ash refuses it
            if shell == "ash": hit = hit and not any("dash -n" in b for b in bad)
            print(f"  {'ok  ' if hit else 'FAIL'}  plant {path}: refused by {want}" + ("" if hit else f" (got: {bad})"))
            fails += not hit; n_pl += 1
        d = os.path.join(tmp, "clean")
        for path, text in CLEAN:
            os.makedirs(os.path.dirname(os.path.join(d, path)), exist_ok=True)
            with open(os.path.join(d, path), "w") as f: f.write(text)
        bad, lines, summary = check(d, None, boot=())
        okc = not bad and summary.startswith(f"{len(CLEAN)} scripts (1 under bash -n, {len(CLEAN) - 1} under dash -n")
        print(f"  {'ok  ' if okc else 'FAIL'}  the {len(CLEAN)} clean scripts pass, each under the shell its first line names ({summary}; {bad})")
        fails += not okc
    if fails: print(f"SHELL PARSE SELFTEST FAILED ({fails})"); return 1
    print(f"SHELL PARSE SELFTEST PASSED ({n_pl} plants, {len(CLEAN)} clean)"); return 0

def main(a):
    busybox = None
    if "--busybox" in a:
        i = a.index("--busybox")
        if i + 1 >= len(a): print(__doc__); return 2
        busybox = os.path.abspath(a[i + 1]); del a[i:i + 2]
        if not os.path.isfile(os.path.join(busybox, "bin", "busybox")) or not shutil.which("qemu-arm-static"):
            print(f"SHELL PARSE FAILED: no bin/busybox under {busybox}, or no qemu-arm-static"); return 1
    for need in ("bash", "dash"):
        if not shutil.which(need): print(f"SHELL PARSE FAILED: {need} is not installed (setup.sh installs dash)"); return 1
    if a == ["--selftest"]: return selftest(busybox)
    if len(a) != 1 or not os.path.isdir(a[0]): print(__doc__); return 2
    bad, lines, summary = check(os.path.abspath(a[0]), busybox)
    print("\n".join(lines))
    if bad:
        print(f"SHELL PARSE FAILED: {len(bad)} of {summary}:"); print("\n".join("  " + b for b in bad)); return 1
    print(f"SHELL PARSE PASSED: {summary}"); return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
