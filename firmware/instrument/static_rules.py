#!/usr/bin/env python3
"""static_rules.py — rules the v2 logger block must obey on the box, checked on the text of the shipped rc.local.

  - the stock rc.local is an unchanged prefix;
  - no $(( )) (this BusyBox ash has no arithmetic: a parse error would end the job);
  - no redirection on a special built-in (: . eval exec exit export readonly return set shift trap unset): one that
    fails ends a non-interactive ash (checked on the box's own ash: Addendum 42);
  - every command is an ash builtin, a function of the block, a stock BusyBox applet, or one of the three stock/v1
    binaries (/usr/bin/regutil, /usr/bin/kobs-ng, /usr/bin/mdj_probe); none of the applets that change anything
    (dd mount umount mknod rm rmdir mv ln insmod rmmod modprobe kill killall reboot halt poweroff ...);
  - regutil: only through rr(), which passes exactly ONE quoted argument [regutil]; every rr call a name and one literal
    8-hex address, no word after it [regutil-form]; the addresses read are the allowlist, each register once
    [regutil-allowlist] (one argument = read; two = write: regutil main @0x8768; rr() passes only its address, so a
    second word is refused as a form, not as a write). Three rule ids, each with plants of its own: while the form and
    the allowlist compare shared one, the two-argument plants (whose address the logger also reads) were caught by
    whichever was intact, so either could be loosened with the selftest still passing (the ninth review's gate-3);
    not pinned (the narrow review's boot-2): the rr form's literal 8-hex address clause, which no plant tests alone (a
    form rule that takes any word, or lower-case hex, passes the selftest, the allowlist rule then catching the
    address), and the name's form, a label only (a name rule that takes any word passes it too); and the allowlist
    compared as a list, not a count (a count-only compare passes the selftest, and a register swapped for another is
    then caught only by test_logger.sh's argument check, leg 118);
  - kobs-ng: exactly `dump -v`, `extract -v -1 "$D/fw_copy1.sb"`, `extract -v -0 "$D/fw_copy0.sb"` (any other first
    argument reaches init_main, which installs boot structures: kobs-ng main @0xa1b8);
  - /dev/mtd0 only ever read; every redirection writes into "$D/..." (the report folder) or /dev/null, plus exactly one
    `echo 1 > /proc/sys/vm/drop_caches`; the block runs only for "start" (or no argument), backgrounded, stdio detached;
  - nothing runs from inside quoted text: no $( ) at all, and every `...` runs only up, memfree, avail, cat or pidof
    (a command substitution inside a log message is a command like any other: the review of Addendum 45);
  - no special built-in but exit, break, continue, return (eval, exec, . and trap run arbitrary text); no env or time
    (they run the word after them); every nice is `nice -n 19` + kobs-ng, cat or md5sum; sh only as `sh -n` of the
    two dry-run files and `sh` of the dry-run checker; mkdir only into "$S/MDJ_DEBUG/"; at most 5 `sync` (B5).
Every problem carries a rule id; `--selftest` plants 37 mutations (leg 73 of verify.sh pins the count) and requires each
to be caught by the rule it breaks.
The dynamic test (test_logger.sh) checks the same things on what actually runs; this guards the text.
"""
import re, sys

REGS = ["8005C010", "8005C060", "8005C070", "8005C080", "8005C090", "8005C0A0", "8005C0B0",
        "8002C1A0", "8002C1B0", "8002C1C0", "8002C220", "800440C0", "8001C310",
        # the clock: HW_CLKCTRL_PLLCTRL0, CPU, HBUS, EMI, FRAC, CLKSEQ (IMX23RM ch. 4; the round's choice, on Sander's
        # decision of 2026-11-12 that the report reads the CPU clock)
        "80040000", "80040020", "80040030", "800400A0", "800400F0", "80040110"]
APPLETS = set("ash cat chroot cp date dd df dmesg echo egrep env fdisk fgrep free getty grep halt ifconfig init insmod ip "
              "kill killall klogd ln ls lsmod md5sum mkdir mkfifo mknod modprobe mount mv nice pidof ping poweroff ps pwd "
              "reboot renice rm rmdir rmmod route rx sh sleep stty sync sysctl syslogd time top tty udhcpc umount uptime vi "
              "which zcip".split())
FORBIDDEN = set("dd mount umount mknod rm rmdir mv ln insmod rmmod modprobe kill killall reboot halt poweroff chroot "
                "fdisk ifconfig ip route udhcpc zcip renice sysctl vi rx getty init syslogd klogd mkfifo env time".split())
SPECIAL = set(": . eval exec exit export readonly return set shift trap unset times break continue".split())
SPECIAL_OK = set("exit return break continue".split())          # the others run text (eval, exec, ., trap) or are unused
BUILTINS = set("cd echo printf read test [ true false local wait".split()) | SPECIAL_OK
BQ_OK = set("up memfree avail cat pidof".split())                # what a `...` may run
SH_OK = [["-n", "/usr/bin/mdj_dryrun_checker.sh"], ["-n", "/usr/bin/mdj_dryrun_wrapper.sh"], ["/usr/bin/mdj_dryrun_checker.sh"]]
NICE_OK = {"/usr/bin/kobs-ng", "cat", "md5sum"}
MAX_SYNC = 5
KEYWORDS = set("if then else elif fi for in do done while until case esac { } !".split())
BINARIES = {"/usr/bin/regutil", "/usr/bin/kobs-ng", "/usr/bin/mdj_probe"}

def strip_comments(code):
    out = []
    for l in code.split("\n"):
        s = l.lstrip()
        if s.startswith("#"):
            out.append(""); continue
        # an unquoted ' #' starts a comment (good enough for this block: no '#' inside unquoted words but ${x#...})
        q = None; res = ""
        i = 0
        while i < len(l):
            c = l[i]
            if q:
                res += c
                if c == q: q = None
            elif c in "'\"":
                q = c; res += c
            elif c == "#" and (i == 0 or l[i - 1] in " \t") :
                break
            else:
                res += c
            i += 1
        out.append(res)
    return "\n".join(out)

def split_backticks(code):
    """returns (code with `...` replaced by a placeholder word, [inner snippets])"""
    inner = re.findall(r"`([^`]*)`", code)
    return re.sub(r"`[^`]*`", " BQ ", code), inner

def blank_quotes(code):
    out = []; q = None
    for c in code:
        if q:
            if c == q: q = None; out.append(c)
            else: out.append("x" if c != "\n" else "\n")
        elif c in "'\"":
            q = c; out.append(c)
        else:
            out.append(c)
    return "".join(out)

def commands(code):
    """words at command position (first word of each simple command), quotes blanked, case patterns removed"""
    code = blank_quotes(code)
    code = re.sub(r"\$\{[^}]*\}", "VAR", code)
    # case items: "in PATTERN)" / ";; PATTERN)" -> drop the pattern
    prev = None
    while prev != code:
        prev = code
        code = re.sub(r"(\bin\b|;;)(\s*)([^\s;()][^;()\n]*?)\)", r"\1\2 ", code)
    toks = re.findall(r"[0-9]*>&[0-9]+|[0-9]*>>|[0-9]*>|<|;;|&&|\|\||[;&|(){}\n]|[^\s;&|(){}<>]+", code)
    cmds = []; at_cmd = True; in_for = False; skip_next = False
    for t in toks:
        if skip_next:                                           # the target of a redirection
            skip_next = False; continue
        if re.match(r"^[0-9]*(>>|>|<)$", t):
            skip_next = True; continue
        if re.match(r"^[0-9]*>&[0-9]+$", t):
            continue
        if t in (";", "&", "|", "&&", "||", "(", ")", "{", "}", "\n", ";;"):
            at_cmd = True; in_for = False; continue
        if not at_cmd:
            continue
        if t in ("then", "else", "do", "!", "if", "elif", "while", "until"):
            continue
        if t in ("fi", "done", "esac"):
            at_cmd = False; continue
        if t == "for":
            in_for = True; at_cmd = False; continue
        if t == "case":
            at_cmd = False; continue
        if re.match(r"^[A-Za-z_][A-Za-z_0-9]*=", t):          # VAR=value [cmd]
            continue
        if re.match(r"^[0-9]*[<>]", t):                       # a leading redirection
            continue
        cmds.append(t); at_cmd = False
    return cmds

def special_redirections(code):
    bad = []
    c = blank_quotes(code)
    for line in c.split("\n"):
        for seg in re.split(r";;|&&|\|\||[;&|(){}]|\bthen\b|\bdo\b|\belse\b", line):
            w = seg.split()
            while w and re.match(r"^[A-Za-z_][A-Za-z_0-9]*=", w[0]):
                w = w[1:]
            if w and w[0] in SPECIAL and re.search(r"[<>]", seg):
                bad.append(seg.strip())
    return bad

def segments(code):
    """the simple commands of the code as word lists: quotes blanked, assignments, keywords and redirections dropped"""
    out = []
    for seg in re.split(r";;|&&|\|\||(?<![<>])&|[;|(){}\n]", blank_quotes(code)):     # not the & of 2>&1
        w = re.sub(r"[0-9]*>&[0-9]+|[0-9]*>>?\s*\S+|<\s*\S+", " ", seg).split()
        while w and (re.match(r"^[A-Za-z_][A-Za-z_0-9]*=", w[0]) or w[0] in ("if", "then", "else", "elif", "do", "while", "until", "!")):
            w = w[1:]
        if w: out.append(w)
    return out

def msg_blank(line):
    """a line with the message text of log/echo/printf blanked: the words a log line prints are not code (what a
    message could run, $( ) or `...`, is checked on its own)"""
    return re.sub(r'(\b(?:log|echo|printf)\s+)"(?:[^"\\]|\\.)*"', r'\1""', line)

def check(txt, stock):
    """[(rule id, problem)] for an rc.local = stock + the logger block"""
    probs = []
    def broken(rule, msg): probs.append((rule, msg))
    if not txt.startswith(stock):
        broken("prefix", "the stock rc.local is not an unchanged prefix")
    blk = txt[len(stock):]
    code = strip_comments(blk)
    if "$((" in code:
        broken("arith", "arithmetic expansion $(( ))")
    if "$(" in code.replace("$((", ""):
        broken("cmdsubst", "command substitution $( ): the block uses none (inside quotes it would run too)")
    if "\\`" in code:
        broken("backtick", "an escaped backtick: the pairing of `...` would differ from what is checked")
    outer, inners = split_backticks(code)
    funcs = set(re.findall(r"^\s*([a-z_]+)\(\)\s*\{", code, re.M))
    used = []
    for snippet in [outer] + inners:
        used += commands(snippet)
        for b in special_redirections(snippet):
            broken("special-redir", "redirection on a special built-in: %r" % b)
    for snippet in inners:
        for c in commands(snippet):
            if c not in BQ_OK:
                broken("backtick", "`...` runs %r: only %s may run there" % (c, ", ".join(sorted(BQ_OK))))
    for u in sorted(set(used)):
        base = u.rsplit("/", 1)[-1]
        if u in BUILTINS or u in funcs or u == "BQ" or u in BINARIES:
            continue
        if u in SPECIAL:
            broken("special-builtin", "special built-in %r (only %s)" % (u, ", ".join(sorted(SPECIAL_OK))))
        elif base in FORBIDDEN:
            broken("forbidden", "forbidden command %r" % u)
        elif u not in APPLETS:
            broken("applet", "not a builtin, function, stock applet or allowed binary: %r" % u)
    for w in segments(code):
        if w[0] == "nice" and not (len(w) >= 4 and w[1:3] == ["-n", "19"] and w[3] in NICE_OK):
            broken("nice", "nice must be `nice -n 19` + %s: %r" % (" / ".join(sorted(NICE_OK)), " ".join(w)))
        if w[0].rsplit("/", 1)[-1] in ("sh", "ash") and w[1:] not in SH_OK:
            broken("sh", "sh only as `sh -n` of the two dry-run files or `sh` of the dry-run checker: %r" % " ".join(w))
    if used.count("sync") > MAX_SYNC:
        broken("sync", "%d sync commands (at most %d: each one commits the settings UBIFS, SAFETY B5)" % (used.count("sync"), MAX_SYNC))
    for m in re.finditer(r"\bmkdir\b[^\n;&|]*", code):
        if not re.fullmatch(r'mkdir "\$S/MDJ_DEBUG/\$n"(\s+2>/dev/null)?\s*', m.group(0)):
            broken("mkdir", "mkdir only of \"$S/MDJ_DEBUG/$n\": %r" % m.group(0))
    # regutil
    reg_lines = [l for l in code.split("\n") if "regutil" in l]
    if len(reg_lines) != 1 or 'rr() { printf "%-22s " "$1"; /usr/bin/regutil "$2" 2>&1; }' not in reg_lines[0]:
        broken("regutil", "regutil must appear exactly once, inside rr(), with one quoted argument: %r" % reg_lines)
    addrs = []
    for c in re.findall(r"^\s*rr\s+(.*)$", code, re.M):
        m = re.match(r"^([A-Z0-9_]+)\s+([0-9A-F]{8})\s*$", c)
        if not m:
            broken("regutil-form", "rr call not NAME + one literal 8-hex address: %r" % c)
        else:
            addrs.append(m.group(2))
    if sorted(addrs) != sorted(REGS):
        broken("regutil-allowlist", "register reads %r != allowlist (each register once)" % sorted(addrs))
    # kobs-ng: every line that names it outside message text is one of the three, or the pidof test
    k = [l.strip() for l in code.split("\n") if "kobs-ng" in msg_blank(l) and not re.fullmatch(
         r"\s*kobs_running\(\) \{ pidof kobs-ng > /dev/null 2>&1; \}\s*", l)]
    want = ['nice -n 19 /usr/bin/kobs-ng dump -v            > "$D/kobs_dump.txt"   2>&1',
            'nice -n 19 /usr/bin/kobs-ng extract -v -1 "$D/fw_copy1.sb" > "$D/fw_copy1.txt" 2>&1',
            'nice -n 19 /usr/bin/kobs-ng extract -v -0 "$D/fw_copy0.sb" > "$D/fw_copy0.txt" 2>&1']
    if k != want:
        broken("kobs", "kobs-ng lines differ from the three allowed ones: %r" % k)
    if len(re.findall(r"/dev/mtd", code)) != 1 or "nice -n 19 cat /dev/mtd0 > \"$D/mtd0_boot.bin\"" not in code \
            or re.search(r"[0-9]?>\s*/dev/mtd", code) or re.search(r"\bof=", code):
        broken("mtd", "the boot partition must only be read, by the one line cat /dev/mtd0 > \"$D/...\": no other /dev/mtd* anywhere")
    if re.search(r"/dev/(mem|kmem|ubi|mtdblock)", code):
        broken("devmem", "a memory or UBI device is named: %r" % re.findall(r"/dev/(?:mem|kmem|ubi|mtdblock)\S*", code))
    if re.search(r"(^|[/\s\"])\.\.(/|\"|\s|$)", code, re.M):
        broken("dotdot", "a '..' path component (a write target must stay inside the report folder)")
    for m in re.finditer(r"\bcp\s+(\"[^\"]*\"|\S+)\s+(\"[^\"]*\"|\S+)", code):
        if not m.group(2).startswith('"$D/'):
            broken("cp", "cp writes outside the report folder: %r" % m.group(0))
    # every file a redirection writes: inside the report folder ("$D/..."), /dev/null, or drop_caches (once)
    targets = re.findall(r'(?<![<>&0-9])[0-9]?>>?(?!&)\s*("[^"]*"|[^\s;&|)]+)', code)
    targets = [t if t.startswith('"') else t.rstrip('`"') for t in targets]     # 2>/dev/null` inside "...`...`"
    outside = [t for t in targets if not (t.startswith('"$D/') or t == "/dev/null")]
    if outside != ["/proc/sys/vm/drop_caches"]:
        broken("write", "writes outside the report folder: %r (only /proc/sys/vm/drop_caches, once, is allowed)" % outside)
    if not re.search(r'^if \[ "x\$1" = "xstart" \] \|\| \[ "x\$1" = "x" \]; then$', blk, re.M) or \
       not re.search(r"^\) < /dev/null > /dev/null 2>&1 &$", blk, re.M):
        broken("guard", "the job must run only for start, backgrounded, stdio detached")
    return probs, used

def main(rc_local, stock_rc_local):
    probs, used = check(open(rc_local).read(), open(stock_rc_local).read())
    for rule, p in probs:
        print("  RULE BROKEN [%s]: %s" % (rule, p))
    cmdlist = " ".join(sorted(set(u for u in used if u != "BQ")))
    print("static rules: %s; commands used: %s" % ("OK" if not probs else "%d BROKEN" % len(probs), cmdlist))
    return 1 if probs else 0

MUTATIONS = [   # (rule it must break, what, the line planted before the block's last line) — --selftest
    ("arith", "arithmetic", 'x=$((1+1))'),
    ("special-redir", "special built-in redirection", ': > "$D/x"'),
    ("applet", "an applet the box lacks", 'chmod 755 "$D/x"'),
    ("forbidden", "a forbidden applet", 'rm -f "$D/x"'),
    ("regutil-form", "an rr call in regutil's two-argument write form (refused as a form: rr() passes only the address)", 'rr RTC_PERSISTENT1 8005C070 00000002'),
    ("regutil", "regutil outside rr()", '/usr/bin/regutil 8005C070 2'),
    ("regutil-allowlist", "a register outside the allowlist", 'rr OCOTP_CTRL 8002C000'),
    ("kobs", "kobs-ng init", 'nice -n 19 /usr/bin/kobs-ng init -v > "$D/x.txt" 2>&1'),
    ("kobs", "kobs-ng init after a log call on the same line", 'log "x"; nice -n 19 /usr/bin/kobs-ng init -v > "$D/x.txt" 2>&1'),
    ("mtd", "a write to mtd0", 'cat "$D/x" > /dev/mtd0'),
    ("write", "a write outside the report folder", 'echo 1 > /proc/sys/vm/overcommit_memory'),
    ("forbidden", "dd of=", 'dd if="$D/x" of=/dev/mtd1'),
    ("mtd", "cp onto a NAND device", 'cp "$D/fw_copy1.sb" /dev/mtd1'),
    ("devmem", "/dev/mem read", 'cat /dev/mem > "$D/mem.bin"'),
    ("mtd", "'..' to a NAND device", 'echo x > "$D/../../../dev/mtd1"'),
    ("dotdot", "'..' out of the report folder into the settings UBIFS", 'echo x > "$D/../../../mnt/settings/x"'),
    ("cp", "cp outside the report folder", 'cp "$D/x" /tmp/x'),
    ("backtick", "kobs-ng in backticks inside a log message", 'log "x `/usr/bin/kobs-ng --version 2>&1`"'),
    ("cmdsubst", "kobs-ng init in $( ) inside a log message", 'log "x $(/usr/bin/kobs-ng init -v 2>&1)"'),
    ("cmdsubst", "reboot in $( ) inside a log message", 'log "x $(reboot)"'),
    ("cmdsubst", "kill 1 in $( ) inside a log message", 'log "x $(kill -TERM 1)"'),
    ("cmdsubst", "rm of the stock settings in $( )", 'log "x $(rm -f /mnt/settings/settings)"'),
    ("backtick", "umount of the settings UBIFS in backticks", 'log "x `umount /mnt/settings`"'),
    ("special-builtin", "eval of a string", 'eval "reboot"'),
    ("forbidden", "env running another command", 'env reboot'),
    ("forbidden", "time running another command", 'time reboot'),
    ("nice", "nice running another command", 'nice reboot'),
    ("sh", "sh -c of a string", 'sh -c "reboot"'),
    ("mkdir", "mkdir outside the report folder", 'mkdir /mnt/settings/x'),
    ("sync", "a sync too many (each commits the settings UBIFS)", 'sync'),
    # the clock registers and kparams.txt's reads (the round's, on Sander's decision of 2026-11-12 that the report reads
    # the CPU clock and the kernel's write-back and scheduler settings): read only, like the rest
    ("regutil-form", "a clock register's rr call in the two-argument form", 'rr CLKCTRL_CPU 80040020 00000001'),
    ("regutil-allowlist", "the clock register next to the six, outside the allowlist (HW_CLKCTRL_RESET)", 'rr CLKCTRL_RESET 80040120'),
    ("write", "a write to a scheduler setting kparams.txt reads", 'echo 1 > /proc/sys/kernel/sched_compat_yield'),
    ("write", "a cpufreq write (the userspace governor's speed)", 'echo 454736 > /sys/devices/system/cpu/cpu0/cpufreq/scaling_setspeed'),
    ("write", "kparams.txt's loop turned into a write through its variable", 'for f in /proc/sys/vm/dirty_ratio; do echo 0 > "$f"; done'),
    # the ninth review's gate-3: a register read twice, which only the allowlist compare catches (it is a multiset)
    ("regutil-allowlist", "a register read twice", 'rr CLKCTRL_CPU 80040020'),
]

def selftest(rc_local, stock_rc_local):
    txt = open(rc_local).read(); stock = open(stock_rc_local).read(); ok = True
    clean = not check(txt, stock)[0]; ok &= clean
    print(f"  the shipped rc.local passes: {'ok' if clean else 'FAIL'}")
    last = "\n) < /dev/null > /dev/null 2>&1 &\n"
    if txt.count(last) != 1: print("  FAIL cannot find the block's last line"); return 1
    def plant(rule, what, body):
        got = {r for r, _ in check(body, stock)[0]}
        hit = rule in got
        print(f"  plant {what}: {'caught by ' + rule if hit else 'MISSED by ' + rule + (' (only ' + ', '.join(sorted(got)) + ')' if got else '')}")
        return hit
    for rule, what, line in MUTATIONS:
        ok &= plant(rule, what, txt.replace(last, "\n  " + line + last))
    guard = 'if [ "x$1" = "xstart" ] || [ "x$1" = "x" ]; then'
    ok &= plant("guard", "the start-only guard removed", txt.replace(guard, "if true; then"))
    print(f"STATIC RULES SELFTEST {'PASSED' if ok else 'FAILED'} ({len(MUTATIONS) + 1} mutations)")
    return 0 if ok else 1

if __name__ == "__main__":
    if sys.argv[1] == "--selftest":
        sys.exit(selftest(sys.argv[2], sys.argv[3]))
    sys.exit(main(sys.argv[1], sys.argv[2]))
