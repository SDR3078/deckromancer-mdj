#!/usr/bin/env python3
"""static_rules_addon.py — the rules the v3 add-on rc.local block (firmware/addon/mdj_addon.sh) must obey, checked on
the text of the shipped rc.local (= the stock rc.local + the add-on block). The add-on block is deliberately tiny: it
may ONLY background /usr/bin/mdj_checker.sh in add-on mode. All the real work (and all the risk) lives in the checker,
which is covered by player/tests/checker_test.sh (the box's own ash) and firmware/brick_audit.py. So this checker is
strict and almost entirely structural:

  - the stock rc.local is an unchanged prefix (SAFETY A1);
  - no arithmetic expansion $(( )) (this BusyBox ash has none: a parse error would end the job);
  - after comments and blank lines are removed, the block is EXACTLY the canonical seven lines below — a start-only
    guard, a backgrounded subshell with stdio detached, and inside it only `cd /`, a fixed PATH, and the one line that
    runs the checker with MDJ_FROM_RCLOCAL=1. Nothing else may appear;
  - the block's BYTES are plain ASCII with \n line ends: a CR, \v, \f or non-ASCII byte is a word character to the
    box's ash and would leave the block unparsed (inert: fail-safe, but nothing to ship; the review of Addendum 50);
  - defence in depth: the block contains none of kobs-ng, regutil, a flash/NAND/UBI tool, a NAND or memory device, a
    mount/mknod/dd, a kill/killall/reboot, a register address, or a redirection to anything but /dev/null.
`--selftest` plants mutations and requires each to be caught. The dynamic test (firmware/addon/test_addon.sh) checks
what actually runs on the box.
"""
import re, sys

# the canonical block, comment- and blank-stripped, each line left-stripped
CANON = [
    'if [ "x$1" = "xstart" ] || [ "x$1" = "x" ]; then',
    '(',
    'cd /',
    'PATH=/bin:/sbin:/usr/bin:/usr/sbin',
    'MDJ_FROM_RCLOCAL=1 /bin/sh /usr/bin/mdj_checker.sh',
    ') < /dev/null > /dev/null 2>&1 &',
    'fi',
]
# substrings that must never appear in the block (defence in depth; /dev/null is allowed and handled separately)
# substrings that never belong in the block, matched anywhere (paths and unique names) ...
FORBIDDEN = ["kobs-ng", "regutil", "/dev/mtd", "/dev/mem", "/dev/kmem", "/dev/ubi", "mtdblock", "ubiformat",
             "flash_erase", "nandwrite", "mtd_debug", "/mnt/settings", "/sys/uid", "unique_id", "otp_full",
             "HW_RTC", "HW_OCOTP", "HW_POWER"]
# ... and short bare words, matched as whole words (a line-initial `mount` is preceded by a newline, not a space)
FORBIDDEN_WORDS = ["reboot", "poweroff", "mount", "umount", "mknod", "dd", "kill", "killall"]
FORB_RE = re.compile(r"(?<![\w-])(" + "|".join(re.escape(t) for t in FORBIDDEN_WORDS) + r")(?![\w-])")
REG = re.compile(r"0x800(5C|2C|44)[0-9A-F]{3}", re.I)

def strip_block(blk):
    """the block's code lines: comments and blank lines dropped, each line left-stripped (an unquoted ' #' after
    whitespace starts a comment; this block has no '#' inside words)"""
    out = []
    for l in blk.split("\n"):
        s = l.strip()
        if not s or s.startswith("#"):
            continue
        # drop a trailing ' #...' comment (no quoting games in this block)
        m = re.search(r"\s#", s)
        if m:
            s = s[:m.start()].rstrip()
        if s:
            out.append(s)
    return out

def check(txt, stock, raw=None):
    """txt/stock: the texts; raw: the shipped rc.local's BYTES (when given, the block's bytes are checked too)"""
    probs = []
    def broken(rule, msg): probs.append((rule, msg))
    if not txt.startswith(stock):
        broken("prefix", "the stock rc.local is not an unchanged prefix")
    blk = txt[len(stock):]
    if raw is not None:
        # the box's ash takes \r, \v, \f and any non-ASCII byte as part of a word: a CRLF-saved block would not parse
        # (an inert add-on: fail-safe, but nothing to ship). Python's text mode hides \r\n, so look at the bytes.
        rawblk = raw[len(stock.encode()):] if raw.startswith(stock.encode()) else raw
        bad = sorted({b for b in rawblk if b in (0x0d, 0x0b, 0x0c) or b >= 0x80 or (b < 0x20 and b not in (0x09, 0x0a))})
        if bad:
            broken("bytes", "the block holds bytes the box's ash takes as word characters: %s (CR? a Windows editor?)" % ", ".join("0x%02x" % b for b in bad))
    if "$((" in blk:
        broken("arith", "arithmetic expansion $(( ))")
    lines = strip_block(blk)
    if lines != CANON:
        broken("canon", "the block is not the canonical add-on dispatcher. got: %r" % lines)
    # all remaining scans run on the comment-stripped CODE (comments are prose: they mention kobs-ng, "-> stops", ...)
    code = "\n".join(lines)
    for tok in FORBIDDEN:
        if tok in code:
            broken("forbidden", "the block contains %r" % tok)
    for m in FORB_RE.finditer(code):
        broken("forbidden", "the block contains the command word %r" % m.group(1))
    if REG.search(code):
        broken("register", "a RTC/OCOTP/POWER register address appears in the block")
    # every redirection target in the code must be /dev/null (the detach line) — no writes anywhere
    for m in re.finditer(r"[0-9]?>>?\s*(\S+)", code):
        t = m.group(1)
        if t not in ("/dev/null",) and not t.startswith("&"):
            broken("write", "a redirection to %r (only /dev/null is allowed)" % t)
    # the checker is run exactly once, as /bin/sh /usr/bin/mdj_checker.sh with MDJ_FROM_RCLOCAL=1
    runs = re.findall(r"MDJ_FROM_RCLOCAL=1 /bin/sh /usr/bin/mdj_checker\.sh", code)
    if len(runs) != 1:
        broken("checker", "the block must run the checker exactly once in add-on mode (found %d)" % len(runs))
    return probs

def main(rc_local, stock_rc_local):
    probs = check(open(rc_local).read(), open(stock_rc_local).read(), raw=open(rc_local, "rb").read())
    for rule, p in probs:
        print("  RULE BROKEN [%s]: %s" % (rule, p))
    print("static rules (add-on): " + ("OK" if not probs else "%d BROKEN" % len(probs)))
    return 1 if probs else 0

MUTATIONS = [   # (rule it must break, what, the line planted just before the closing `fi`). The block is pinned to
                # CANON, so any extra line is caught by `canon`; the FORBIDDEN/register/write scans are defence in depth.
    ("arith", "arithmetic", 'x=$((1+1))'),
    ("canon", "an extra command in the subshell", '  /usr/bin/mdj_report start'),
    ("canon", "a mount", '  mount -t ubifs ubi0:settings /tmp/s'),
    ("forbidden", "a kobs-ng call", '  /usr/bin/kobs-ng init -v'),
    ("forbidden", "a NAND write", '  cat /tmp/x > /dev/mtd0'),
    ("forbidden", "a reboot", '  reboot'),
    ("forbidden", "a regutil poke", '  regutil 8005C070 2'),
    ("register", "a 0x-prefixed register constant", '  x=0x8005C070'),
    ("write", "a write to the settings UBIFS", '  echo x > /mnt/settings/y'),
]

def selftest(rc_local, stock_rc_local):
    txt = open(rc_local).read(); stock = open(stock_rc_local).read(); ok = True
    clean = not check(txt, stock, raw=open(rc_local, "rb").read()); ok &= clean
    print(f"  the shipped rc.local passes: {'ok' if clean else 'FAIL'}")
    marker = "\nfi\n"
    if txt.count(marker) < 1:
        print("  FAIL cannot find the block's closing fi"); return 1
    def plant(rule, what, body):
        got = {r for r, _ in check(body, stock)}
        hit = rule in got
        print(f"  plant {what}: {'caught by ' + rule if hit else 'MISSED by ' + rule + (' (only ' + ', '.join(sorted(got)) + ')' if got else '')}")
        return hit
    # insert each mutation just before the final `fi`
    cut = txt.rfind("\nfi\n")
    for rule, what, line in MUTATIONS:
        mutated = txt[:cut] + "\n" + line + txt[cut:]
        ok &= plant(rule, what, mutated)
    # dropping the start-only guard
    ok &= plant("canon", "the start-only guard removed", txt.replace('if [ "x$1" = "xstart" ] || [ "x$1" = "x" ]; then', "if true; then"))
    # dropping the stdio detach
    ok &= plant("canon", "the stdio detach removed", txt.replace(") < /dev/null > /dev/null 2>&1 &", ")"))
    # changing the exec target
    ok &= plant("canon", "a different exec target", txt.replace("/usr/bin/mdj_checker.sh", "/usr/bin/mdj_other.sh"))
    # the block re-saved with CRLF line ends (a Windows editor): inert on the box, must not build (review, Addendum 50)
    crlf = (stock + txt[len(stock):].replace("\n", "\r\n")).encode()
    got = {r for r, _ in check(crlf.decode().replace("\r\n", "\n"), stock, raw=crlf)}
    print(f"  plant the block saved with CRLF line ends: {'caught by bytes' if 'bytes' in got else 'MISSED by bytes'}")
    ok &= "bytes" in got
    print(f"STATIC RULES (ADD-ON) SELFTEST {'PASSED' if ok else 'FAILED'} ({len(MUTATIONS) + 4} mutations)")
    return 0 if ok else 1

if __name__ == "__main__":
    if sys.argv[1] == "--selftest":
        sys.exit(selftest(sys.argv[2], sys.argv[3]))
    sys.exit(main(sys.argv[1], sys.argv[2]))
