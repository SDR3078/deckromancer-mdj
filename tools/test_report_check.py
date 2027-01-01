#!/usr/bin/env python3
"""test_report_check.py — mdj_report_check.py on synthetic MDJ_DEBUG reports shaped like the v2 logger and the stock
kobs-ng write them (kobs-ng numbers the two copies of NCB/LDLB/DBBT 0 and 1; the layout is kobs-ng's own for a 50 MiB
mtd0: copy #0 at 0x300000, copy #1 at 0x1A80000, equal available sizes):
  A. copy #0 = the stock image, copy #1 = IMAGE written across a bad block in copy #1's area (as the ROM and kobs-ng
     skip it), and NO fw_copy1.sb (the low-RAM path, logged): G1 must PASS from the copy the checker cuts out of
     mtd0_boot.bin, byte-identical to IMAGE — the bad-block skip is what makes it so;
  A2. the same with the unit's own extract present (fw_copy1.sb + its "valid" line): G1 PASS from both;
  B. the same with copy #1 erased and kobs-ng's extract refusing it: G1 must FAIL;
  C. RTC_PERSISTENT1 with any bit set (NAND_SECONDARY_BOOT, NAND_SDK_BLOCK_REWRITE, an undocumented one): boot bits ALERT;
  D. the fuse decode (G2, FINDINGS Addendum 48): every single bit of ROM0, ROM1 and ROM2 set alone gives the verdict
     the RM's two chapters allow (bit 2 FAIL; a bit either chapter reserves, omits or leaves undefined UNKNOWN; the rest
     PASS), and so do the read errors (0xBADABADA, another chip, a wrong OCOTP_VERSION, a word missing) and every
     damaged spelling of regs.txt (read strictly: no checksum covers it); and the CLI prints it;
  E. the gate's other fail-safe rules (FINDINGS Addendum 49): G1 is never PASS when the second LDLB or DBBT is missing
     or kobs-ng says the copies differ, when the unit refused copy #1 but the cut looks valid, when a file it rests on
     isn't the unit's (md5), when only the cut exists and the report gives no reason, when copy #1's extent overlaps
     copy #0's, or when another kobs-ng ran during the report; G3 is not PASS when the dump failed; G5 FAILs when the
     checker doesn't parse even though the wrapper does. With copy #1 valid (the unit's extract), G1 is UNKNOWN, never
     PASS, when kobs_dump.txt lists the six structures but no firmware line for either copy, none for copy #1 (in the
     factory layout: F's "a dump that lists copy #0 only", through the command line) or none for copy #0: kobs-ng
     dump -v prints those two lines last, so a dump cut short lacks one or both, and without them the copies' extents
     can't be checked (the checker before this rule: PASS on the extract alone).
  F. the first MDJ-900's factory layout, G1's one exception to equal available sizes (Sander's decision, 2026-11-07):
     copy #0 at 0x300000 and copy #1 at 0x1580000, kobs-ng's places for a 40 MiB boot area, in the unit's 100 MiB
     mtd0, and in an mtd0 of exactly that size only (Sander's decision, 2026-11-13), so kobs-ng gives the copies 18944
     and 80384 KiB. G1 must PASS from copy #1 cut out of a 100 MiB mtd0_boot.bin across a bad block with both extracts
     skipped (the checker before the exception said UNKNOWN), from the extract alone, and from both when they agree;
     stay UNKNOWN when the extract and the cut differ, on the cut alone with no logged reason, with copy #1 or copy #0
     one block on, copy #1 at the 50 MiB layout's place, or LDLB1 one block on in its search area; UNKNOWN too with the
     factory places in a 41, 64 or 127 MiB mtd0 (the checker before the decision of 2026-11-13: PASS), the layout line
     naming mtd0's size, while in a 40 MiB mtd0 those places are kobs-ng's own layout, with equal available sizes,
     which G1 passes without the exception; not PASS with any structure's second copy missing (the layout line then
     says why it is not the factory layout: that copy "not found") or with a "!=" warning (a dump kobs-ng can print,
     whose layout line still says the factory layout G1 accepts); FAIL with copy #1 damaged in the dump or refused by
     the unit; not PASS with neither dump nor extract (the unit's first report). G3 ends copy #1's area at 40 MiB in
     that layout, and only there: not in another layout with unequal sizes (copy #1 at the 50 MiB layout's place in a
     100 MiB mtd0, the factory places in a 64 MiB one), nor in A-E's, whose sizes are equal (a bad block at 40 MiB stays
     in copy #1's area). In process, factory_misses() on each condition alone: 56 layouts that differ from the factory
     one in one respect (either copy's place moved by a page, a block or a search area, or to another layout's; each
     structure one block on, on chip 1, missing or found twice; mtd0 unknown, or of any size but the first unit's
     100 MiB: 0 B, 39 MiB, one block under 40 MiB, 40, 41, 64 and 127 MiB, one block either side of 100 MiB; either
     available size a page off, or copy #1's equal to copy #0's; copy #1 a byte past the 40 MiB; a dump listing one
     copy) each refused for that respect, and the 2 that are the factory layout (the first unit's 100 MiB mtd0; copy #1
     ending at 40 MiB) accepted.
  G. a kobs_dump.txt that lists a firmware copy's line, or a structure copy's Valid line, more than once, as one
     kobs-ng dump -v never does (the checker keeps a copy's last line): with copy #1 valid, G1 is UNKNOWN for that
     reason, never PASS. In the factory layout: a 100 MiB layout's firmware lines before the factory ones (the
     checker before this rule said PASS and "exactly the factory layout"), the factory pair twice, copy #0's line
     twice, LDLB1's or DBBT1's Valid line twice, and the layout line of none of these five says "exactly the factory
     layout G1 accepts"; in A-E's 50 MiB layout: the pair twice, copy #1's line at the 100 MiB layout's place before
     its own, NCB0's Valid line twice. The "found NCB0 candidate" lines dump -v prints before each Valid NCB line are
     not a second listing: that factory report still PASSes.
  H. more of what one kobs-ng dump -v never prints (it numbers each structure's copies 0 and 1 and the firmware's
     #0 and #1, in the digits 0-9, and says of each structure copy either that it was found or that it was not), each
     with copy #1 valid: G1 UNKNOWN for that reason, never PASS. A copy numbered with another digit: the 100 MiB
     layout's firmware lines numbered with an Arabic-Indic 0 and a fullwidth 1, before the factory pair (the checker
     before this rule read them as #0 and #1: PASS) and after it; LDLB1's Valid line and then one numbered with a
     fullwidth 1 (a checker that read 0-9 only and doubted nothing else would PASS it); in A-E's layout NCB1's Valid
     line replaced by NCB0's numbered with a fullwidth 0 (also NCB: 1 of its 2 copies found), and DBBT1's Valid line
     and then one numbered 1 and a fullwidth 1. A structure's copies other than exactly 0 and 1: NCB0 and NCB2 in A-E's
     layout (the checker before: PASS), DBBT0, 1 and 2 in the factory layout, NCB0, 1 and 10 in the factory layout and
     DBBT0, 1 and 01 in A-E's (the checker before these two-digit numbers were read: PASS). Structure copies with both a
     Valid and a "not found" line: LDLB1 in the factory layout, NCB0 and DBBT0 in A-E's. Firmware lines for copies #2,
     #12, #01 and #00 in the factory layout (numbers compared as written: a checker that compared them as numbers would
     pass #01 and #00). On the seven in the factory layout the layout line names the places the checker read, copy #1
     @0x1580000 even when the last firmware lines, numbered with other digits, put it elsewhere, and says G1 accepts no
     layout from such a dump.
  I. the clocks and kernel settings, information only (never a gate item or a verdict). Through the CLI: a report with
     neither the CLKCTRL registers nor kparams.txt (as the unit's first) gets one line for them, "not in this report";
     the same report with the RM's 454.74 MHz state in regs.txt and a kparams.txt gets the section, and every other line
     of its output, every verdict among them, is the one the report gives without them; with only one of the two, the
     section says the other is not in this report. In process (clock_tests): the RM's operating states (Tables 2-12 and
     2-13: 454.74 MHz from the PLL through the fractional divider, 480 x 18/19; 392.73, 360.00, 261.82, 64.00, and 24.00
     from the crystal) come out at the RM's own figures with their AHB and EMI clocks; a bypassed clock divides the
     crystal by its own DIV_XTAL; HBUS's fractional mode gives the RM's 8:3; 29 edge cases (each divider at 0 and at its
     widest, a PFD at 18 and 35 and outside them, a gated PFD or crystal divider, the PLL off or at DIV_SEL 1, a
     fractional crystal divider, CPU bit 10, synchronous EMI mode, auto-slow) each give a value or the reason for none;
     a register with no line is "not in this report" and in 7 damaged forms "unreadable", and so are the clocks that
     need it; kparams.txt as written ("missing" kept; no line names cpuinfo_cur_freq or dirty_writeback_centisecs, which
     the logger no longer reads: Sander's decisions of 2026-11-13) and with 18 changes (lines not there, a damaged, empty
     or doubled value, a negative value, low-resolution timers, a handler with no symbol, no timer_list or one with no
     line, one the logger could not read, an empty file; and the timer rule, active only when every .resolution is
     1 nsecs and every event_handler hrtimer_interrupt, not active only when neither is in any line: each list mixed in
     turn, one value between two of the other kind so that neither its first nor its last line decides, the other list
     all of the active kind and then all of the other, and hrtimer_interrupt with ticks' .resolution only, each
     "unclear"; a .resolution or an event_handler line in another form, "unreadable").
  In all 123 checks (A 7, A2 1, B 1, C 4, D 13, E 16, F 44, G 10, H 13, I 14). The last line gives the count when every
  check passes, "REPORT CHECK TESTS PASSED (123 checks)", and verify.sh's report.check pins that line; each list of cases
  that one check runs is pinned by its length: D's 96 bits, 18 read cases and 12 regs.txt texts; F's 56 refused and 2
  accepted layouts and its 3 "!=" dumps; G's 8 dumps and H's 12, 5 and 7 of them in the factory layout; I's 6 operating
  points from the PLL (454.74 MHz twice, with two EMI clocks; the 24 MHz state is a check of its own), 29 edge cases,
  4 registers left out, 7 damaged forms and 18 kparams.txt changes. Not pinned (the ninth review's fix round's check and
  the narrow review's gate-5): which cases and which expected lines each check holds (a case replaced by another, or an
  expected line dropped inside a check, keeps every count).
usage: test_report_check.py STOCK.gci IMAGE.gci"""
import hashlib, os, subprocess, sys, tempfile
sys.dont_write_bytecode = True       # importing the checker below must not leave __pycache__ in the tree

HERE = os.path.dirname(os.path.abspath(__file__))
# I: the six CLKCTRL registers the logger reads into regs.txt for the clocks (IMX23RM Rev. 1 Table B-1)
CLK_ADDR = {"CLKCTRL_PLLCTRL0": 0x80040000, "CLKCTRL_CPU": 0x80040020, "CLKCTRL_HBUS": 0x80040030,
            "CLKCTRL_EMI": 0x800400A0, "CLKCTRL_FRAC": 0x800400F0, "CLKCTRL_CLKSEQ": 0x80040110}
ERASE, MTD0, SA = 0x20000, 50 << 20, 0x80000
AT0, AT1 = 6 * SA, 6 * SA + (MTD0 - 6 * SA) // 2      # 0x300000, 0x1A80000: kobs-ng's own layout for a 50 MiB mtd0
BAD = AT1 + 3 * ERASE                                  # a bad block inside copy #1
# F: the first MDJ-900's factory layout, copy #1 at kobs-ng's place for a 40 MiB boot area, in a 100 MiB mtd0
FMTD0, FAT1 = 100 << 20, 6 * SA + ((40 << 20) - 6 * SA) // 2     # 0x6400000, 0x1580000
FAC = dict(mtd0=FMTD0, at1=FAT1, bad=FAT1 + 3 * ERASE)

def dump_text(stock, img, at1=AT1, missing=(), differ=(), firmware=True, at0=AT0, mtd0=MTD0, bad=BAD, where=()):
    l = ["mtd: 'gpmi-nfc-0-boot' bad block @ 0x%x (MTD)" % bad] if bad is not None else []
    for i, (st, at) in enumerate((("NCB", 0), ("NCB", SA), ("LDLB", 2 * SA), ("LDLB", 3 * SA), ("DBBT", 4 * SA), ("DBBT", 5 * SA))):
        n = i % 2
        at = dict(where).get((st, n), at)              # where: a structure kobs-ng found somewhere else
        if (st, n) in missing: l.append("mtd: %s%d not found" % (st, n))
        else: l.append("mtd: Valid %s%d %sfound @0:0x%x" % (st, n, "version 3 " if st == "NCB" else "", at))
        if n == 1 and st in differ: l.append("mtd: warning %s1 != %s2, using %s2" % (st, st, "NCB" if st == "NCB" else st))
    if firmware:       # kobs-ng's "available": copy #0's is the distance to copy #1, copy #1's runs to mtd0's end
        l.append("Firmware: image #0 @ 0x%x size 0x%x - available 0x%x" % (at0, len(stock), at1 - at0 if at1 > at0 else AT1 - AT0))
        l.append("Firmware: image #1 @ 0x%x size 0x%x - available 0x%x" % (at1, len(img), mtd0 - at1 if at1 > at0 else AT1 - AT0))
    return "\n".join(l) + "\n"

def report(d, stock, img, copy1_ok=True, p1=0, extract1=True, fuses=None, with_dump=True, dump=None, refused_but_cut=False,
           md5_wrong=(), rep_extra="", syn=None, log_skip=True, mtd0=MTD0, at0=AT0, at1=AT1, bad=BAD, extract0=True,
           in_dump=None, clk=None, kparams=None):
    """mtd0, at0, at1, bad: the layout (mtd.txt, kobs_dump.txt, mtd0_boot.bin); extract0=False: extract #0 skipped
    (low RAM, logged); in_dump: what mtd0_boot.bin holds as copy #1 instead of IMAGE (with copy1_ok); clk: CLKCTRL
    registers ({name: value}) added to regs.txt; kparams: kparams.txt's text"""
    os.makedirs(d)
    w = lambda f, s: open(os.path.join(d, f), "w").write(s)
    regs = {"RTC_STAT": (0x8005C010, 0), "RTC_PERSISTENT0": (0x8005C060, 0x2000), "RTC_PERSISTENT1": (0x8005C070, p1),
            "RTC_PERSISTENT3": (0x8005C090, 0x15), "OCOTP_ROM0": (0x8002C1A0, 0), "OCOTP_ROM1": (0x8002C1B0, 0),
            "OCOTP_ROM2": (0x8002C1C0, 0), "OCOTP_VERSION": (0x8002C220, 0x01040000), "POWER_STS": (0x800440C0, 0),
            "DIGCTL_CHIPID": (0x8001C310, 0x37800003)}
    for n, v in (fuses or {}).items():
        if v is None: del regs[n]                 # a register the logger could not read
        else: regs[n] = (regs[n][0], v)
    regs.update((n, (CLK_ADDR[n], v)) for n, v in (clk or {}).items())
    w("regs.txt", "".join("%-22s REG 0x%08X VAL: 0x%08X\n" % (n, a, v) for n, (a, v) in regs.items()))
    if kparams is not None: w("kparams.txt", kparams)
    w("dmesg.txt", "modexample: unit_type = MDJ_250\n"); w("dmesg_end.txt", "modexample: unit_type = MDJ_250\n")
    w("mtd.txt", 'dev:    size   erasesize  name\n' + ('mtd0: %08x %08x "gpmi-nfc-0-boot"\n' % (mtd0, ERASE) if mtd0 is not None else ""))
    w("kobs_dump.txt", dump if dump is not None else dump_text(stock, img, at1=at1, at0=at0, mtd0=mtd0, bad=bad))
    if with_dump:
        mtd = bytearray(b"\xff" * mtd0)
        mtd[at0:at0 + len(stock)] = stock
        if copy1_ok or refused_but_cut:            # copy #1 written across the bad block, as the writer skips it
            c1 = img if in_dump is None else in_dump
            off, i = at1, 0
            while i < len(c1):
                if off // ERASE * ERASE == bad: off += ERASE; continue
                n = min(ERASE - off % ERASE, len(c1) - i); mtd[off:off + n] = c1[i:i + n]; off += n; i += n
        open(os.path.join(d, "mtd0_boot.bin"), "wb").write(mtd)
    log = "[42.0] 1 system info\n"
    if copy1_ok and extract1:
        open(os.path.join(d, "fw_copy1.sb"), "wb").write(img)
        w("fw_copy1.txt", "%s: is a valid bootstream for key '00000000000000000000000000000000'\n" % "fw_copy1.sb")
    elif copy1_ok:                                 # the logger skipped extract #1 (low RAM): only mtd0_boot.bin has it
        if log_skip: log += "[60.0] 6 extract #1 skipped: MemFree 9000 kB (clean cache dropped) < 20480 kB: its /tmp copy of the stream would not fit safely\n"
    else:
        w("fw_copy1.txt", "SHA1 hashes mismatch, invalid bootstream\nERROR: bootstream 'fw_copy1.sb' is invalid\n")
    if extract0:
        open(os.path.join(d, "fw_copy0.sb"), "wb").write(stock)
        w("fw_copy0.txt", "%s: is a valid bootstream for key '00000000000000000000000000000000'\n" % "fw_copy0.sb")
    elif log_skip:                                 # extract #0 skipped too, as on the MDJ-900's first report
        log += "[61.0] 7 extract #0 skipped: MemFree 9000 kB (clean cache dropped) < 20480 kB: its /tmp copy of the stream would not fit safely\n"
    md5 = lambda b: hashlib.md5(b).hexdigest()
    w("md5.txt", "".join("%s  %s\n" % ("0" * 32 if f in md5_wrong else md5(open(os.path.join(d, f), "rb").read()), f)
                         for f in ("fw_copy0.sb", "fw_copy1.sb", "mtd0_boot.bin") if os.path.exists(os.path.join(d, f))))
    w("mem.txt", "MemTotal:          59880 kB\nMemFree:           30000 kB\nCached:            21000 kB\nVmRSS:\t   20000 kB\n")
    w("probe.txt", "PROBE uname OK\nmdj_probe done: 0 fail, 0 warn\n")
    w("checker_syntax.txt", syn if syn is not None else
      "SYNTAX OK (the box's own /bin/sh parses it)\nWRAPPER SYNTAX OK (cdmp_next_checker.sh of the player image)\n")
    w("checker_dryrun.txt", "254 is cdmp_drv\napplets: every command the scripts use is on PATH\nDRY RUN end (rc 0)\n")
    w("report.txt", log + rep_extra + "[99.0] 9 finished\n"); w("DONE.txt", "done\n")

def run(d, stock_path):
    return subprocess.run([sys.executable, "-I", os.path.join(HERE, "mdj_report_check.py"), d, "--stock", stock_path],
                          capture_output=True, text=True).stdout

def fuse_tests(ok):
    """D, in process: fuse_decode() on every single bit and on the read errors. The expected sets are the RM's (Tables
    7-54/7-56 reserve ROM0 bits 7, 2, 1, 0 and ROM1 bits 31:30, 7:3; Table 35-4 leaves ROM0 31:29 undefined and names
    bit 2 DISABLE_RECOVERY_MODE; Table 35-5 omits ROM1 16:13), and match the rule an independent reviewer derived
    (Addendum 48 §3; ROM1 16:13 added after the review of Addendum 49)."""
    sys.path.insert(0, HERE)
    import mdj_report_check as R
    GOOD = {"OCOTP_ROM0": 0, "OCOTP_ROM1": 0, "OCOTP_ROM2": 0, "OCOTP_VERSION": 0x01040000, "DIGCTL_CHIPID": 0x37800003}
    def dec(**kw):
        r = dict(GOOD)
        for k, v in kw.items():
            if v is None: r.pop(k, None)
            else: r[k] = v
        return R.fuse_decode(r)
    mask = lambda hi, lo: ((1 << (hi - lo + 1)) - 1) << lo
    for name, fields, other in (("ROM0", R.ROM0_FIELDS, R.ROM0_RESERVED_CH7), ("ROM1", R.ROM1_FIELDS, R.ROM1_RESERVED_CH7)):
        ms = [mask(hi, lo) for _, hi, lo in fields] + [other]
        tiled = sum(ms) == 0xFFFFFFFF and all(a & b == 0 for i, a in enumerate(ms) for b in ms[i + 1:])
        ok(tiled, "D: %s: the transcribed fields and reserved bits of ch. 7 cover the 32 bits exactly once" % name)
    ok(R.ROM0_RECOVERY == 0x4 and R.ROM0_UNSURE == 0xE0000083 and R.ROM1_UNSURE == 0xC001E0F8,
       "D: bit 2 is the recovery fuse; the bits that can't be vouched for are ROM0 0xE0000083 and ROM1 0xC001E0F8")
    want0 = lambda b: "FAIL" if b == 2 else "UNKNOWN" if b in (0, 1, 7, 29, 30, 31) else "PASS"
    want1 = lambda b: "UNKNOWN" if b in (3, 4, 5, 6, 7, 13, 14, 15, 16, 30, 31) else "PASS"
    seen = [("ROM0", b, v, v.startswith(want0(b))) for b in range(32) for v in [dec(OCOTP_ROM0=1 << b)[1]]] + \
           [("ROM1", b, v, v.startswith(want1(b))) for b in range(32) for v in [dec(OCOTP_ROM1=1 << b)[1]]] + \
           [("ROM2", b, v, v == "PASS") for b in range(32) for v in [dec(OCOTP_ROM2=1 << b)[1]]]     # every bit tested
    bad = [(r, b, v) for r, b, v, right in seen if not right]
    npass = sum(want0(b) == "PASS" for b in range(32)) + sum(want1(b) == "PASS" for b in range(32)) + 32
    ok(not bad and len(seen) == 96 and npass == 78, "D: each of the %d bits of ROM0-2 alone: ROM0 bit 2 FAIL; ROM0 0, 1, 7, "
       "29-31 and ROM1 3-7, 13-16, 30-31 UNKNOWN; the other %d PASS%s" % (len(seen), npass, "" if not bad else ": %s" % bad[:4]))
    cases = [("all three words zero", {}, "PASS", ""),
             ("TA5 silicon (CHIPID revision 4)", {"DIGCTL_CHIPID": 0x37800004}, "PASS", ""),
             ("a NAND-boot unit: BOOT_MODE 0x04, unencrypted images allowed", {"OCOTP_ROM0": 0x04000010}, "PASS", ""),
             ("every bit blown", {"OCOTP_ROM0": 0xFFFFFFFF}, "FAIL", "DISABLE_RECOVERY_MODE"),
             ("bit 2 blown and an implausible OCOTP_VERSION", {"OCOTP_ROM0": 0x4, "OCOTP_VERSION": 0}, "FAIL", "DISABLE_RECOVERY_MODE"),
             ("ROM0 reads 0xBADABADA (bit 2 of it is clear)", {"OCOTP_ROM0": 0xBADABADA}, "UNKNOWN", "OCOTP_ROM0 reads 0xBADABADA"),
             ("ROM1 reads 0xBADABADA", {"OCOTP_ROM1": 0xBADABADA}, "UNKNOWN", "OCOTP_ROM1 reads 0xBADABADA"),
             ("ROM2 reads 0xBADABADA", {"OCOTP_ROM2": 0xBADABADA}, "UNKNOWN", "OCOTP_ROM2 reads 0xBADABADA"),
             ("OCOTP_VERSION 0", {"OCOTP_VERSION": 0}, "UNKNOWN", "OCOTP_VERSION 0x00000000, not"),
             ("OCOTP_VERSION 0xBADABADA", {"OCOTP_VERSION": 0xBADABADA}, "UNKNOWN", "OCOTP_VERSION 0xbadabada, not"),
             ("an i.MX28 (CHIPID 0x28000001)", {"DIGCTL_CHIPID": 0x28000001}, "UNKNOWN", "not an i.MX23's"),
             ("an unknown i.MX23 revision (CHIPID 0x37800005)", {"DIGCTL_CHIPID": 0x37800005}, "UNKNOWN", "not an i.MX23's"),
             ("CHIPID reserved byte set (0x37800103)", {"DIGCTL_CHIPID": 0x37800103}, "UNKNOWN", "not an i.MX23's"),
             ("CHIPID not read", {"DIGCTL_CHIPID": None}, "UNKNOWN", "DIGCTL_CHIPID not read"),
             ("OCOTP_VERSION not read", {"OCOTP_VERSION": None}, "UNKNOWN", "OCOTP_VERSION not read"),
             ("ROM1 not read", {"OCOTP_ROM1": None}, "UNKNOWN", "OCOTP_ROM1 not read"),
             ("ROM2 not read", {"OCOTP_ROM2": None}, "UNKNOWN", "OCOTP_ROM2 not read"),
             ("ROM0 not read", {"OCOTP_ROM0": None}, "UNKNOWN", "OCOTP_ROM0 not read")]
    bad = [(what, v) for what, kw, want, why in cases for v in [dec(**kw)[1]] if not (v.startswith(want) and why in v)]
    ok(not bad and len(cases) == 18, "D: %d read cases: plausible reads PASS, bit 2 FAIL even with a bad read, every refused, missing or "
       "implausible read UNKNOWN for its own reason, never PASS%s" % (len(cases), "" if not bad else ": %s" % bad[:4]))
    ok(all(dec(**kw)[1].endswith("(counts as FAIL: step F)") for what, kw, want, why in cases if want == "UNKNOWN"),
       "D: every UNKNOWN says it counts as FAIL")
    # regs.txt itself (no checksum covers it, the second review of Addendum 48): only the exact lines the logger and
    # regutil write count; with ROM0's true value 0x4 (bit 2 blown), no damaged spelling of it may give a PASS
    line = lambda n, a, v: "%-22s REG 0x%s VAL: 0x%s" % (n, a, v)
    base = [line(n, a, "%08X" % v) for (n, a), v in zip(R.G2_REGS.items(), (0, 0, 0, 0x01040000, 0x37800003))]
    good = "# comment line\n" + line("RTC_PERSISTENT1", "8005C070", "00000000") + "\n" + "\n".join(base) + "\n"
    texts = [("the logger's own lines", good, "PASS", ""),
             ("the same with CRLF line ends", good.replace("\n", "\r\n"), "PASS", ""),
             ("a lower-case digit (0x0000000c)", good.replace(base[0], line("OCOTP_ROM0", "8002C1A0", "0000000c")), "UNKNOWN", "OCOTP_ROM0 line malformed"),
             ("a damaged digit (0x0000000?)", good.replace(base[0], line("OCOTP_ROM0", "8002C1A0", "0000000?")), "UNKNOWN", "OCOTP_ROM0 line malformed"),
             ("a digit too many (0x000000040)", good.replace(base[0], line("OCOTP_ROM0", "8002C1A0", "000000040")), "UNKNOWN", "OCOTP_ROM0 line malformed"),
             ("something after the value", good.replace(base[0], line("OCOTP_ROM0", "8002C1A0", "00000000") + " x"), "UNKNOWN", "OCOTP_ROM0 line malformed"),
             ("ROM0 on two lines (0x4, then 0x0)", good.replace(base[0], line("OCOTP_ROM0", "8002C1A0", "00000004") + "\n" + base[0]), "UNKNOWN", "OCOTP_ROM0 on 2 lines"),
             ("ROM0's name on ROM1's address", good.replace(base[0], line("OCOTP_ROM0", "8002C1B0", "00000000")), "UNKNOWN", "OCOTP_ROM0 line malformed"),
             ("no ROM0 line", good.replace(base[0] + "\n", ""), "UNKNOWN", "OCOTP_ROM0 not read"),
             ("a regutil error instead of the value", good.replace(base[0], "%-22s regutil: cannot open /dev/mem" % "OCOTP_ROM0"), "UNKNOWN", "OCOTP_ROM0 line malformed"),
             ("no regs.txt at all", None, "UNKNOWN", "OCOTP_ROM0 not read"),
             ("bit 2 blown, read cleanly", good.replace(base[0], line("OCOTP_ROM0", "8002C1A0", "00000004")), "FAIL", "DISABLE_RECOVERY_MODE")]
    bad = [(what, v) for what, t, want, why in texts for v in [R.fuse_decode(*R.fuse_regs(t))[1]] if not (v.startswith(want) and why in v)]
    ok(not bad and len(texts) == 12, "D: regs.txt read strictly, %d cases: only the logger's exact lines count; a damaged digit, a digit too "
       "many, a second line, another address, a missing line or file give UNKNOWN, never PASS%s" % (len(texts), "" if not bad else ": %s" % bad[:3]))
    l = "\n".join(dec(OCOTP_ROM0=0x04000010)[0])
    ok("BM3:0 0100 = NAND" in l and "ENABLE_UNENCRYPTED_BOOT (bit 4)  1  unencrypted SB images boot too" in l,
       "D: the boot-mode bits and ENABLE_UNENCRYPTED_BOOT are decoded")
    ok("15a2:004f" in "\n".join(dec(OCOTP_ROM2=0x15A2004F)[0]) and
       all(x in "\n".join(dec(OCOTP_ROM2=0x00001234)[0]) for x in ("0000:1234", "066f:1234")) and
       "066f:3780" in "\n".join(dec()[0]), "D: the recovery-mode USB IDs: the default, a programmed VID:PID, and both "
       "readings of a VID field of 0")

def factory_tests(ok, stock, img):
    """F, in process: factory_misses() on each condition of the factory layout alone. Every layout that differs from it
    in one respect must be refused, and for that respect; the ones that are the factory layout must be accepted."""
    sys.path.insert(0, HERE)
    import mdj_report_check as R
    fm = getattr(R, "factory_misses", None)
    ok(fm is not None, "F: the checker has factory_misses(), G1's one exception to equal available sizes")
    if fm is None: return
    def fw(at0=AT0, at1=FAT1, mtd0=FMTD0, v0=None, v1=None, sz1=None):     # kobs-ng's arithmetic unless v0/v1 say otherwise
        return {0: (at0, len(stock), at1 - at0 if v0 is None else v0),
                1: (at1, len(img) if sz1 is None else sz1, mtd0 - at1 if v1 is None else v1)}
    kd = dump_text(stock, img, firmware=False, bad=None)                 # the six structures, at kobs-ng's places
    line = lambda st, n, at, chip=0: "mtd: Valid %s%d %sfound @%d:0x%x" % (st, n, "version 3 " if st == "NCB" else "", chip, at)
    F40, V0, V1 = 40 << 20, FAT1 - AT0, FMTD0 - FAT1                    # 0x2800000, 0x1280000, 0x4e80000
    refused = []                                                        # (what, kobs_dump, fw, mtd0 size, the reason it must give)
    for a in (FAT1 - 0x800, FAT1 + 0x800, FAT1 - ERASE, FAT1 + ERASE, FAT1 - SA, FAT1 + SA, AT1, 0x3380000, F40):
        refused.append(("copy #1 @0x%x" % a, kd, fw(at1=a), FMTD0, "copy #1 @0x%x, not 0x1580000" % a))
    for a in (AT0 - 0x800, AT0 + 0x800, AT0 - ERASE, AT0 + ERASE, AT0 + SA, 0):
        refused.append(("copy #0 @0x%x" % a, kd, fw(at0=a), FMTD0, "copy #0 @0x%x, not 0x300000" % a))
    for i, (st, at) in enumerate((("NCB", 0), ("NCB", SA), ("LDLB", 2 * SA), ("LDLB", 3 * SA), ("DBBT", 4 * SA), ("DBBT", 5 * SA))):
        n = i % 2; nm = "%s%d" % (st, n)
        refused += [("%s one block on" % nm, kd.replace(line(st, n, at), line(st, n, at + ERASE)), fw(), FMTD0,
                     "%s @0:0x%x, not @0:0x%x" % (nm, at + ERASE, at)),
                    ("%s on chip 1" % nm, kd.replace(line(st, n, at), line(st, n, at, 1)), fw(), FMTD0, "%s @1:0x%x, not" % (nm, at)),
                    ("%s not found" % nm, kd.replace(line(st, n, at), "mtd: %s not found" % nm), fw(), FMTD0, "%s not found, not" % nm),
                    ("%s found twice" % nm, kd + line(st, n, at + ERASE) + "\n", fw(), FMTD0,
                     "%s @0:0x%x, @0:0x%x, not" % (nm, at, at + ERASE))]
    # mtd0: the first unit's 100 MiB and no other size (Sander's decision, 2026-11-13; before it, 40 MiB or more)
    NOT100 = lambda m: "mtd0 is 0x%x (%d KiB), not the first unit's 0x6400000 (100 MiB)" % (m, m >> 10)
    refused += [("mtd0's size unknown (no mtd0 line)", kd, fw(), None, "mtd0's size unknown"),
                ("mtd0 of 0 B", kd, fw(), 0, NOT100(0)),
                ("mtd0 of 39 MiB", kd, fw(mtd0=39 << 20), 39 << 20, NOT100(39 << 20)),
                ("mtd0 one block under 40 MiB", kd, fw(mtd0=F40 - ERASE), F40 - ERASE, NOT100(F40 - ERASE))]
    refused += [("mtd0 of %s" % what, kd, fw(mtd0=m), m, NOT100(m)) for what, m in (
        ("40 MiB", F40), ("41 MiB", 41 << 20), ("64 MiB", 64 << 20), ("127 MiB", 127 << 20),
        ("one block under 100 MiB", FMTD0 - ERASE), ("one block over 100 MiB", FMTD0 + ERASE))]
    refused += [("copy #0's available a page over", kd, fw(v0=V0 + 0x800), FMTD0, "copy #0's available 0x1280800 is not"),
                ("copy #0's available a page under", kd, fw(v0=V0 - 0x800), FMTD0, "copy #0's available 0x127f800 is not"),
                ("copy #1's available a page over", kd, fw(v1=V1 + 0x800), FMTD0, "copy #1's available 0x4e80800 is not"),
                ("copy #1's available a page under", kd, fw(v1=V1 - 0x800), FMTD0, "copy #1's available 0x4e7f800 is not"),
                ("copy #1's available copy #0's (as in a 40 MiB mtd0)", kd, fw(v1=V0), FMTD0, "copy #1's available 0x1280000 is not"),
                ("copy #1 one byte past 40 MiB", kd, fw(sz1=F40 - FAT1 + 1), FMTD0, "copy #1 ends at 0x2800001, past the 40 MiB"),
                ("a dump that lists copy #0 only", kd, {0: fw()[0]}, FMTD0, "the dump does not list both firmware copies")]
    bad = [(what, got) for what, k, f, m, why in refused for got in [fm(k, f, m)] if not any(why in x for x in got)]
    ok(not bad and len(refused) == 56, "F: factory_misses() refuses each of %d layouts that differ from the factory one in one "
       "respect, each for that respect (the places of both copies and all six structures, chip 0, each found once, mtd0 "
       "known and exactly the first unit's 100 MiB, not 40, 41, 64 or 127 MiB nor a block either side of 100 MiB, both "
       "available sizes as kobs-ng derives them, copy #1 inside the 40 MiB, both copies listed)%s" % (
           len(refused), "" if not bad else ": %s" % bad[:3]))
    accepted = [("the MDJ-900's: 100 MiB", fw(), FMTD0), ("copy #1 ending at 40 MiB exactly", fw(sz1=F40 - FAT1), FMTD0)]
    bad = [(what, got) for what, f, m in accepted for got in [fm(kd, f, m)] if got]
    ok(not bad and len(accepted) == 2, "F: ... and accepts the %d that are the factory layout (the first unit's 100 MiB "
       "mtd0; copy #1 ending at 40 MiB exactly)%s" % (len(accepted), "" if not bad else ": %s" % bad[:3]))

# I: a kparams.txt as the logger writes it (crafted values), on a kernel like the stock 6.10 one, which lacks the four
# sysctls 2.6.31 builds only with CONFIG_SCHED_DEBUG: the logger writes 'missing' for those. No cpuinfo_cur_freq or
# dirty_writeback_centisecs line: the logger reads neither (Sander's decisions of 2026-11-13, the second at the ninth
# review's triage)
KP = "".join(l + "\n" for l in (
    "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 454736",
    "/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor userspace",
    "/sys/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies 64000 261818 360000 392727 454736 ",
    "/proc/sys/vm/dirty_ratio 20", "/proc/sys/vm/dirty_background_ratio 10", "/proc/sys/vm/dirty_expire_centisecs 3000",
    "/proc/sys/kernel/sched_latency_ns missing",
    "/proc/sys/kernel/sched_min_granularity_ns missing", "/proc/sys/kernel/sched_wakeup_granularity_ns missing",
    "/proc/sys/kernel/sched_compat_yield 0", "/proc/sys/kernel/sched_child_runs_first missing",
    "/proc/sys/kernel/sched_rt_runtime_us 950000", "/proc/sys/kernel/sched_rt_period_us 1000000",
    "== /proc/timer_list", "  .resolution: 1 nsecs", "  .resolution: 1 nsecs", " event_handler:  hrtimer_interrupt"))
# the RM's 454.74 MHz operating state (Table 2-13, DDR): PLL on; CLKSEQ with BYPASS_ETM, BYPASS_IR and BYPASS_PIX set
# but BYPASS_CPU and BYPASS_EMI clear; FRAC with CPUFRAC 19 and EMIFRAC 33 (and IOFRAC 30, PIXFRAC 18 gated); CPU with
# DIV_CPU 1, DIV_XTAL 1 and INTERRUPT_WAIT; HBUS with DIV 3 and six auto-slow monitors on but AUTO_SLOW_MODE off; EMI
# with DIV_EMI 2, DIV_XTAL 1 and the crystal divider gated (CLKGATE: it gates that divider only, Table 4-23)
CLK454 = {"CLKCTRL_PLLCTRL0": 0x00010000, "CLKCTRL_CLKSEQ": 0x0000010A, "CLKCTRL_FRAC": 0x1E922113,
          "CLKCTRL_CPU": 0x00011001, "CLKCTRL_HBUS": 0x07E00003, "CLKCTRL_EMI": 0x80000102}
L_CPU, L_AHB, L_EMI = "  CPU (clk_p)      ", "  AHB (clk_h)      ", "  EMI (clk_emi)    "

def clock_tests(ok):
    """I, in process: clock_regs(), clock_lines() and kparams_lines(), the information-only section, on crafted values.
    The clocks: the RM's six operating states (IMX23RM Rev. 1 Tables 2-12/2-13) come out at the RM's own MHz figures;
    a bypassed clock divides the 24 MHz crystal by its own DIV_XTAL (not DIV_CPU or DIV_EMI); each divider at its edges
    (a divider of 0, a PFD at 18 and 35 and outside them, the widest divider, HBUS's fractional mode) gives a value or
    says why it gives none; and so do a gated PFD or crystal divider, the PLL off or at a DIV_SEL the RM calls
    unsupported, a fractional crystal divider, CPU bit 10, synchronous EMI mode and auto-slow; a register missing or
    in a damaged form (read as strictly as G2's) is 'not in this report' or 'unreadable', and so are the clocks that
    need it. kparams.txt: each setting as written ('missing' kept), a line not there, a damaged or doubled one, and
    whether high-resolution timers are active (yes, no, unclear, not in this report, unreadable, missing)."""
    sys.path.insert(0, HERE)
    import mdj_report_check as R
    have = all(hasattr(R, n) for n in ("clock_regs", "clock_lines", "kparams_lines"))
    ok(have, "I: the checker decodes the CLKCTRL registers and kparams.txt (clock_regs, clock_lines, kparams_lines)")
    if not have: return
    ok(R.CLK_REGS == {n: "%08X" % a for n, a in CLK_ADDR.items()}, "I: the six registers at the RM's addresses (Table B-1)")
    line = lambda n, v: "%-22s REG 0x%08X VAL: 0x%08X" % (n, CLK_ADDR[n], v)
    def clocks(text=None, **kw):     # the decoded lines for CLK454 changed by kw ({short name: value}; None: no line)
        r = dict((n[8:], v) for n, v in CLK454.items()); r.update(kw)
        return R.clock_lines(R.clock_regs(text if text is not None else
                                          "".join(line("CLKCTRL_" + n, v) + "\n" for n, v in r.items() if v is not None)))
    has = lambda ls, *want: all(any(l.startswith(w) for l in ls) for w in want)
    # the RM's recommended operating states: CPUFRAC, DIV_CPU, HBUS DIV, EMIFRAC, DIV_EMI and the MHz the RM gives
    rm = [(19, 1, 3, 33, 2, "454.74", "151.58", "130.91"), (19, 1, 3, 19, 3, "454.74", "151.58", "151.58"),
          (22, 1, 2, 33, 2, "392.73", "196.36", "130.91"), (24, 1, 3, 24, 3, "360.00", "120.00", "120.00"),
          (33, 1, 2, 33, 2, "261.82", "130.91", "130.91"), (27, 5, 1, 27, 5, "64.00", "64.00", "64.00")]
    bad = [(cf, dc, dh, ef, de) for cf, dc, dh, ef, de, c, h, e in rm
           if not has(clocks(FRAC=0x1E920000 | ef << 8 | cf, CPU=0x00011000 | dc, HBUS=0x07E00000 | dh, EMI=0x80000100 | de),
                      L_CPU + "%s MHz = PLL 480 MHz x 18/%d (CPUFRAC) / %d (DIV_CPU)" % (c, cf, dc),
                      L_AHB + "%s MHz = clk_p / %d (HBUS DIV)" % (h, dh),
                      L_EMI + "%s MHz = PLL 480 MHz x 18/%d (EMIFRAC) / %d (DIV_EMI)" % (e, ef, de))]
    xt = clocks(CLKSEQ=0x000001CA, EMI=0x00000101, HBUS=0x07E00001)      # the RM's 24 MHz state: both bypassed
    ok(not bad and len(rm) == 6 and has(xt, L_CPU + "24.00 MHz = crystal 24 MHz / 1 (DIV_XTAL; BYPASS_CPU 1)", L_AHB + "24.00 MHz",
                       L_EMI + "24.00 MHz = crystal 24 MHz / 1 (EMI DIV_XTAL; BYPASS_EMI 1)"),
       "I: the RM's operating states (Tables 2-12/2-13) come out at its own figures: 454.74 MHz from the PLL through "
       "the fractional divider (480 x 18/19), 392.73, 360.00, 261.82 and 64.00 MHz, and 24.00 MHz from the crystal, "
       "each with its AHB and EMI clock%s" % ("" if not bad else ": %s" % bad[:3]))
    ok(has(clocks(CLKSEQ=0x000001CA, CPU=0x00021001, HBUS=0x07E00002, EMI=0x00000301),
           L_CPU + "12.00 MHz = crystal 24 MHz / 2 (DIV_XTAL", L_AHB + "6.00 MHz = clk_p / 2",
           L_EMI + "8.00 MHz = crystal 24 MHz / 3 (EMI DIV_XTAL"),
       "I: a bypassed clock divides the crystal by its own DIV_XTAL (CPU's 2, EMI's 3), not by DIV_CPU or DIV_EMI (1)")
    ok(has(clocks(HBUS=0x07E0002C), L_AHB + "170.53 MHz = clk_p x 12/32 (HBUS DIV, DIV_FRAC_EN 1"),
       "I: HBUS's fractional mode: DIV 12 is clk_p x 12/32, the RM's 8:3 example (4.2.3.1)")
    edge = [  # (what, registers changed, the lines it must give)
        ("DIV_CPU 0", dict(CPU=0x00011000), (L_CPU + "not derived: DIV_CPU 0", L_AHB + "not derived: clk_p is not derived")),
        ("DIV_CPU 63, CPUFRAC 18", dict(CPU=0x0001103F, FRAC=0x1E922112), (L_CPU + "7.62 MHz = PLL 480 MHz x 18/18",)),
        ("CPUFRAC 18", dict(FRAC=0x1E922112), (L_CPU + "480.00 MHz",)),
        ("CPUFRAC 35", dict(FRAC=0x1E922123), (L_CPU + "246.86 MHz",)),
        ("CPUFRAC 17", dict(FRAC=0x1E922111), (L_CPU + "not derived: CPUFRAC 17, outside the RM's 18-35",)),
        ("CPUFRAC 36", dict(FRAC=0x1E922124), (L_CPU + "not derived: CPUFRAC 36, outside the RM's 18-35",)),
        ("CPUFRAC 0", dict(FRAC=0x1E922100), (L_CPU + "not derived: CPUFRAC 0, outside the RM's 18-35",)),
        ("HBUS DIV 0", dict(HBUS=0x07E00000), (L_AHB + "not derived: HBUS DIV 0",)),
        ("HBUS DIV 0, fractional", dict(HBUS=0x07E00020), (L_AHB + "not derived: HBUS DIV 0",)),
        ("HBUS DIV 31", dict(HBUS=0x07E0001F), (L_AHB + "14.67 MHz = clk_p / 31",)),
        ("EMIFRAC 17", dict(FRAC=0x1E921113), (L_EMI + "not derived: EMIFRAC 17, outside the RM's 18-35",)),
        ("EMIFRAC 36", dict(FRAC=0x1E922413), (L_EMI + "not derived: EMIFRAC 36, outside the RM's 18-35",)),
        ("DIV_EMI 0", dict(EMI=0x80000100), (L_EMI + "not derived: DIV_EMI 0",)),
        ("CPU's DIV_XTAL 0, bypassed", dict(CLKSEQ=0x0000018A, CPU=0x00001001), (L_CPU + "not derived: DIV_XTAL 0",)),
        ("CPU's DIV_XTAL 1023, bypassed", dict(CLKSEQ=0x0000018A, CPU=0x03FF1001), (L_CPU + "0.02 MHz = crystal 24 MHz / 1023",)),
        ("EMI's DIV_XTAL 0, bypassed", dict(CLKSEQ=0x0000014A, EMI=0x00000002), (L_EMI + "not derived: EMI DIV_XTAL 0",)),
        ("EMI's DIV_XTAL 15, bypassed", dict(CLKSEQ=0x0000014A, EMI=0x00000F02), (L_EMI + "1.60 MHz = crystal 24 MHz / 15",)),
        ("CLKGATECPU", dict(FRAC=0x1E922193), (L_CPU + "not derived: its fractional divider is gated off (FRAC CLKGATECPU 1)",)),
        ("CLKGATEEMI", dict(FRAC=0x1E92A113), (L_EMI + "not derived: its fractional divider is gated off (FRAC CLKGATEEMI 1)",)),
        ("EMI bypassed, its crystal divider gated", dict(CLKSEQ=0x0000014A), (L_EMI + "not derived: its crystal divider is gated off",)),
        ("the PLL off", dict(PLLCTRL0=0), (L_CPU + "not derived: the PLL is off", L_EMI + "not derived: the PLL is off")),
        ("the PLL off, both bypassed", dict(PLLCTRL0=0, CLKSEQ=0x000001CA, EMI=0x00000102),
         (L_CPU + "24.00 MHz", L_EMI + "24.00 MHz")),
        ("PLLCTRL0 DIV_SEL 1", dict(PLLCTRL0=0x00110000), (L_CPU + "not derived: PLLCTRL0 DIV_SEL 1, a test mode",)),
        ("DIV_XTAL_FRAC_EN, bypassed", dict(CLKSEQ=0x0000018A, CPU=0x04011001), (L_CPU + "not derived: DIV_XTAL_FRAC_EN 1",)),
        ("DIV_XTAL_FRAC_EN, from the PLL", dict(CPU=0x04011001), (L_CPU + "454.74 MHz",)),
        ("CPU bit 10", dict(CPU=0x00011401), (L_CPU + "not derived: CPU bit 10 is set",)),
        ("SYNC_MODE_EN", dict(EMI=0xC0000102), (L_CPU + "454.74 MHz", L_AHB + "not derived: EMI SYNC_MODE_EN 1",
                                                L_EMI + "not derived: SYNC_MODE_EN 1")),
        ("AUTO_SLOW_MODE, SLOW_DIV 2", dict(HBUS=0x07F20003),
         (L_AHB + "151.58 MHz = clk_p / 3 (HBUS DIV); AUTO_SLOW_MODE 1: down to 37.89 MHz (/4, SLOW_DIV 2)",)),
        ("AUTO_SLOW_MODE, SLOW_DIV 6", dict(HBUS=0x07F60003), (L_AHB + "151.58 MHz = clk_p / 3 (HBUS DIV); AUTO_SLOW_MODE 1, "
                                                                "SLOW_DIV 6: undefined",))]
    bad = [what for what, kw, want in edge if not has(clocks(**kw), *want)]
    ok(not bad and len(edge) == 29, "I: %d edge cases of the dividers, gates, PLL, bypass and modes each give the value or "
       "the reason the RM's fields allow%s" % (len(edge), "" if not bad else ": %s" % bad[:4]))
    gone = [  # (what, registers left out, the lines it must give)
        ("FRAC", dict(FRAC=None), (L_CPU + "not derived: CLKCTRL_FRAC not in this report", L_AHB + "not derived: clk_p is "
                                   "not derived", L_EMI + "not derived: CLKCTRL_FRAC not in this report",
                                   "  CLKCTRL_FRAC     not in this report")),
        ("CLKSEQ", dict(CLKSEQ=None), (L_CPU + "not derived: CLKCTRL_CLKSEQ not in this report",
                                       L_EMI + "not derived: CLKCTRL_CLKSEQ not in this report")),
        ("EMI", dict(EMI=None), (L_CPU + "454.74 MHz", L_AHB + "not derived: CLKCTRL_EMI not in this report (its "
                                 "SYNC_MODE_EN decides", L_EMI + "not derived: CLKCTRL_EMI not in this report")),
        ("PLLCTRL0, both bypassed", dict(PLLCTRL0=None, CLKSEQ=0x000001CA, EMI=0x00000102),
         (L_CPU + "24.00 MHz", L_EMI + "24.00 MHz", "  CLKCTRL_PLLCTRL0 not in this report"))]
    bad = [what for what, kw, want in gone if not has(clocks(**kw), *want)]
    ok(not bad and len(gone) == 4 and set(R.clock_regs("").values()) == {"not in this report"} and
       set(R.clock_regs(None).values()) == {"not in this report"}, "I: a register with no line is 'not in this report', "
       "and so is every clock that needs it (FRAC, CLKSEQ, EMI); one the clock does not need (PLLCTRL0 when bypassed) "
       "stops nothing%s" % ("" if not bad else ": %s" % bad))
    good = "".join(line(n, v) + "\n" for n, v in CLK454.items())
    fl = line("CLKCTRL_FRAC", CLK454["CLKCTRL_FRAC"])
    damaged = [("a lower-case digit", good.replace(fl, fl.replace("1E922113", "1e922113")), "unreadable ("),
               ("a damaged digit", good.replace(fl, fl.replace("1E922113", "1E92211?")), "unreadable ("),
               ("a digit too many", good.replace(fl, fl + "0"), "unreadable ("),
               ("something after the value", good.replace(fl, fl + " x"), "unreadable ("),
               ("two lines", good.replace(fl, fl + "\n" + fl.replace("1E922113", "00000000")), "unreadable (on 2 lines)"),
               ("CPU's address", good.replace(fl, fl.replace("REG 0x800400F0", "REG 0x80040020")), "unreadable ("),
               ("a regutil error", good.replace(fl, "%-22s regutil: cannot open /dev/mem" % "CLKCTRL_FRAC"), "unreadable (")]
    bad = [what for what, t, why in damaged if not has(clocks(t), L_CPU + "not derived: CLKCTRL_FRAC " + why,
                                                       L_EMI + "not derived: CLKCTRL_FRAC " + why, "  CLKCTRL_FRAC     " + why)]
    ok(not bad and len(damaged) == 7 and has(clocks(good), L_CPU + "454.74 MHz") and
       has(clocks(good.replace("\n", "\r\n")), L_CPU + "454.74 MHz"),
       "I: regs.txt read as strictly as G2's: the logger's exact line (LF or CRLF) counts; a lower-case or damaged digit, "
       "a digit too many, text after the value, a second line, another address or a regutil error is 'unreadable', and "
       "the clocks that need it are not derived%s" % ("" if not bad else ": %s" % bad))
    kp = lambda t: R.kparams_lines(t)
    full = kp(KP)
    ok(not any("cpuinfo_cur_freq" in l or "dirty_writeback_centisecs" in l for l in full) and
       has(full, "  cpufreq          scaling_cur_freq 454736 kHz, scaling_governor userspace, "
           "scaling_available_frequencies 64000 261818 360000 392727 454736 kHz",
           "  write-back       dirty_ratio 20, dirty_background_ratio 10, dirty_expire_centisecs 3000",
           "  scheduler        sched_latency_ns missing, sched_min_granularity_ns missing, sched_wakeup_granularity_ns "
           "missing, sched_compat_yield 0, sched_child_runs_first missing, sched_rt_runtime_us 950000, sched_rt_period_us 1000000",
           "  timers           high-resolution timers active (.resolution 1, 1 nsecs; event_handler hrtimer_interrupt)"),
       "I: kparams.txt: every setting as written (the four 'missing' kept), the cpufreq ones in kHz (three: none of the "
       "output names cpuinfo_cur_freq, dropped by Sander's decision of 2026-11-13), the write-back ones three (none names "
       "dirty_writeback_centisecs, which he dropped at the ninth review's triage, 2026-11-13), and high-resolution timers "
       "active (every .resolution 1 nsecs, event_handler hrtimer_interrupt)")
    drop = lambda t, *ls: "".join(l + "\n" for l in t.split("\n")[:-1] if not any(l.startswith(x) for x in ls))
    # the timer rule (kparams_lines()): active only when every .resolution is 1 nsecs and every event_handler is
    # hrtimer_interrupt, not active only when neither is in any line, anything else unclear. KP's two .resolution lines
    # are alike and it has one event_handler, so the last seven changes mix each list in turn, one value between two of
    # the other kind (neither the first line nor the last decides), the other list all of one kind and then of the other;
    # give hrtimer_interrupt with ticks only; and put a line in another form
    tl = lambda res, evh: KP[:KP.index("== /proc/timer_list\n")] + "== /proc/timer_list\n" + "".join(
        "  .resolution: %d nsecs\n" % r for r in res) + "".join(" event_handler:  %s\n" % h for h in evh)
    cases = [("two lines not there", drop(KP, "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "/proc/sys/vm/dirty_ratio"),
              ("scaling_cur_freq not in this report", "dirty_ratio not in this report", "dirty_background_ratio 10")),
             ("a damaged value", KP.replace("dirty_ratio 20", "dirty_ratio 2O"), ("dirty_ratio unreadable ('2O')",)),
             ("an empty value (the logger's read of an empty file)", KP.replace("dirty_ratio 20", "dirty_ratio "),
              ("dirty_ratio unreadable ('')",)),
             ("a line twice", KP.replace("== ", "/proc/sys/kernel/sched_compat_yield 1\n== "),
              ("sched_compat_yield unreadable (on 2 lines)",)),
             ("a negative sched_rt_runtime_us (no limit)", KP.replace("runtime_us 950000", "runtime_us -1"),
              ("sched_rt_runtime_us -1,",)),
             ("low-resolution timers", KP.replace(".resolution: 1 nsecs", ".resolution: 10000000 nsecs").replace(
                 "hrtimer_interrupt", "tick_handle_periodic"), ("high-resolution timers not active (.resolution 10000000, "
                                                                "10000000 nsecs; event_handler tick_handle_periodic)",)),
             ("1 nsecs but no symbol for the handler", KP.replace("hrtimer_interrupt", "<c0123456>"), ("unclear (",)),
             ("no timer_list", drop(KP, "== ", "  .resolution", " event_handler"),
              ("not in this report (no '== /proc/timer_list' line)",)),
             ("timer_list with no line", drop(KP, "  .resolution", " event_handler"), ("unreadable (no .resolution",)),
             ("timer_list missing", drop(KP, "  .resolution", " event_handler") + "/proc/timer_list missing\n",
              ("/proc/timer_list missing",)),
             ("an empty kparams.txt", "", ("scaling_cur_freq not in this report", "sched_rt_period_us not in this report",
                                           "not in this report (no '== /proc/timer_list' line)")),
             ("a tick's .resolution between two of 1 nsecs, hrtimer_interrupt", tl((1, 10000000, 1), ("hrtimer_interrupt",)),
              ("unclear (.resolution 1, 10000000, 1 nsecs; event_handler hrtimer_interrupt)",)),
             ("tick_handle_periodic between two hrtimer_interrupt, 1 nsecs", tl((1, 1), ("hrtimer_interrupt",
              "tick_handle_periodic", "hrtimer_interrupt")), ("unclear (.resolution 1, 1 nsecs; event_handler "
                                                              "hrtimer_interrupt, tick_handle_periodic, hrtimer_interrupt)",)),
             ("hrtimer_interrupt with ticks' .resolution only", tl((10000000, 10000000), ("hrtimer_interrupt",)),
              ("unclear (.resolution 10000000, 10000000 nsecs; event_handler hrtimer_interrupt)",)),
             ("a 1 nsecs .resolution between two ticks', tick_handle_periodic", tl((10000000, 1, 10000000),
              ("tick_handle_periodic",)), ("unclear (.resolution 10000000, 1, 10000000 nsecs; event_handler "
                                           "tick_handle_periodic)",)),
             ("hrtimer_interrupt between two tick_handle_periodic, ticks' .resolution", tl((10000000, 10000000),
              ("tick_handle_periodic", "hrtimer_interrupt", "tick_handle_periodic")), ("unclear (.resolution 10000000, "
              "10000000 nsecs; event_handler tick_handle_periodic, hrtimer_interrupt, tick_handle_periodic)",)),
             ("a .resolution line in another form (1nsecs)", KP.replace(".resolution: 1 nsecs", ".resolution: 1nsecs", 1),
              ("unreadable (a .resolution or event_handler line in another form)",)),
             ("an event_handler line with no handler", KP.replace("event_handler:  hrtimer_interrupt", "event_handler:"),
              ("unreadable (a .resolution or event_handler line in another form)",))]
    bad = [what for what, t, want in cases if not all(any(w in l for l in kp(t)) for w in want)]
    ok(not bad and len(cases) == 18, "I: kparams.txt with %d changes: lines not there ('not in this report'), a damaged "
       "or empty value or a line twice ('unreadable'), a negative value, low-resolution timers, a handler with no symbol "
       "('unclear'), no timer_list, an empty one, one the logger could not read; and the timer rule, active only with "
       "every .resolution 1 nsecs and every event_handler hrtimer_interrupt, not active only with neither in any line: "
       "either list mixed, neither its first nor its last line deciding, and hrtimer_interrupt with ticks' .resolution "
       "only 'unclear', a .resolution or event_handler line in another form 'unreadable'%s" % (
           len(cases), "" if not bad else ": %s" % bad))

def main():
    stock_path, img_path = sys.argv[1], sys.argv[2]
    stock, img = open(stock_path, "rb").read(), open(img_path, "rb").read()
    fails = checks = 0
    def ok(cond, msg):
        nonlocal fails, checks; print(("  ok   " if cond else "  FAIL ") + msg); fails += not cond; checks += 1
    with tempfile.TemporaryDirectory() as t:
        h16 = hashlib.sha256(img).hexdigest()[:16]
        report(f"{t}/a", stock, img, extract1=False); out = run(f"{t}/a", stock_path)
        cut = [l for l in out.split("\n") if "copy #1 (cut from mtd0_boot.bin @0x%x" % AT1 in l]
        ok(len(cut) == 1 and "valid by the ROM's rules" in cut[0] and "sha256 %s" % h16 in cut[0],
           "A: copy #1 cut out of mtd0_boot.bin across the bad block is valid and byte-identical to the image written")
        ok("G1 copy #1 is a valid boot stream              PASS" in out and "copy #1 (kobs-ng extract): not extracted: MemFree" in out,
           "A: G1 PASS from the cut alone (no fw_copy1.sb: the low-RAM path, logged and shown)")
        report(f"{t}/a2", stock, img); out = run(f"{t}/a2", stock_path)
        ok("G1 copy #1 is a valid boot stream              PASS" in out and "copy #1 (kobs-ng extract): unit says VALID" in out,
           "A2: with the unit's extract present, G1 PASS from both")
        ok("== the stock 6.10 file" in out, "A: copy #0 recognised as the stock 6.10 file")
        ok("boot bits                                      PASS" in out, "A: boot bits PASS (PERSISTENT1 = 0)")
        ok("G5 probe and dry run clean                     PASS" in out, "A: G5 PASS")
        ok("unit type 0x15 = MDJ_250 (driver) = MDJ-500" in out, "A: unit type decoded (MDJ-500)")
        ok("CHECK: 1 listed (copy #1's area)" in out, "A: the listed bad block is reported, in copy #1's area")
        report(f"{t}/b", stock, img, copy1_ok=False); out = run(f"{t}/b", stock_path)
        ok("G1 copy #1 is a valid boot stream              FAIL" in out, "B: copy #1 erased and refused -> G1 FAIL")
        for p1 in (2, 4, 0x80000000):
            report(f"{t}/c{p1:x}", stock, img, p1=p1, with_dump=False); out = run(f"{t}/c{p1:x}", stock_path)
            ok("boot bits                                      ALERT: PERSISTENT1 = 0x%08x" % p1 in out,
               "C: PERSISTENT1 = 0x%08x -> boot bits ALERT" % p1)
        report(f"{t}/c0", stock, img, fuses={"RTC_PERSISTENT1": None}, with_dump=False); out = run(f"{t}/c0", stock_path)
        ok("boot bits                                      NO DATA" in out, "C: PERSISTENT1 not read -> boot bits NO DATA")
        # D. the fuse decode through the command line: the clean report of A, bit 2 blown, a refused read
        out = run(f"{t}/a", stock_path)
        ok("G2 recovery not fused off                      PASS" in out and "DISABLE_RECOVERY_MODE (bit 2)    0  not blown" in out
           and "066f:3780" in out, "D: no fuse blown -> G2 PASS, bit 2 shown clear, the default recovery IDs named")
        report(f"{t}/d1", stock, img, fuses={"OCOTP_ROM0": 0x00000004}); out = run(f"{t}/d1", stock_path)
        ok("G2 recovery not fused off                      FAIL: DISABLE_RECOVERY_MODE (ROM0 bit 2) is blown" in out,
           "D: ROM0 bit 2 blown -> G2 FAIL")
        rt = os.path.join(t, "d1", "regs.txt"); txt = open(rt).read()
        open(rt, "w").write(txt.replace("VAL: 0x00000004", "VAL: 0x0000000c")); out = run(f"{t}/d1", stock_path)
        ok("G2 recovery not fused off                      UNKNOWN: OCOTP_ROM0 line malformed" in out,
           "D: the same report with ROM0's last digit damaged to lower case -> G2 UNKNOWN (read leniently it was a PASS)")
        report(f"{t}/d2", stock, img, fuses={"OCOTP_ROM0": 0xBADABADA}); out = run(f"{t}/d2", stock_path)
        ok("G2 recovery not fused off                      UNKNOWN: OCOTP_ROM0 reads 0xBADABADA" in out and "counts as FAIL" in out,
           "D: a refused read (0xBADABADA, whose bit 2 is clear) -> G2 UNKNOWN, not PASS")
        # E. the gate's other fail-safe rules (FINDINGS Addendum 49)
        G1 = "G1 copy #1 is a valid boot stream              "
        def e(name, want, msg, tag="E", **kw):
            report(f"{t}/{name}", stock, img, **kw); o = run(f"{t}/{name}", stock_path)
            ok(any(l.startswith("  " + want) for l in o.split("\n")), "%s: %s" % (tag, msg))
            return o
        e("e1", G1 + "UNKNOWN: LDLB: 1 of its 2 copies found", "the second LDLB missing -> G1 UNKNOWN (the ROM's secondary boot reads it)",
          dump=dump_text(stock, img, missing=(("LDLB", 1),)), with_dump=False)
        e("e2", G1 + "UNKNOWN: kobs-ng warns: LDLB1 != LDLB2", "kobs-ng says the LDLBs differ -> G1 UNKNOWN",
          dump=dump_text(stock, img, differ=("LDLB",)), with_dump=False)
        e("e3", G1 + "UNKNOWN: DBBT: 1 of its 2 copies found", "the second DBBT missing -> G1 UNKNOWN",
          dump=dump_text(stock, img, missing=(("DBBT", 1),)), with_dump=False)
        e("e4", G1 + "FAIL: the unit's kobs-ng refused copy #1", "the unit refused copy #1 while the cut looks valid -> G1 FAIL",
          copy1_ok=False, refused_but_cut=True)
        e("e5", G1 + "UNKNOWN: mtd0_boot.bin can't be used (md5)", "only the cut, and mtd0_boot.bin isn't the unit's (md5) -> G1 UNKNOWN",
          extract1=False, md5_wrong=("mtd0_boot.bin",))
        e("e6", G1 + "UNKNOWN: no usable fw_copy1.sb, and the report logs no reason", "only the cut, no logged reason -> G1 UNKNOWN",
          extract1=False, log_skip=False)
        e("e7", G1 + "UNKNOWN: copies #0 and #1 overlap", "copy #1's pointer is copy #0's: no second copy -> G1 UNKNOWN",
          dump=dump_text(stock, img, at1=AT0), with_dump=False)
        o = e("e8", G1 + "UNKNOWN: another kobs-ng ran during the report", "another kobs-ng ran meanwhile -> G1 UNKNOWN",
              rep_extra="[70.0] 7 extract #0 skipped: another kobs-ng (the stock updater?) is running\n", with_dump=False)
        ok("G3 no unexpected bad blocks in the boot area   UNKNOWN: another kobs-ng ran" in o, "E: ... and G3 UNKNOWN")
        o = e("e9", "G3 no unexpected bad blocks in the boot area   UNKNOWN: the dump lists no firmware copies",
              "the dump failed (no firmware lines) -> G3 UNKNOWN",
              dump="mtd: device /dev/mtd0; unsupported geometry (2048/0)\nUnable to open mtd device(s)\n", with_dump=False)
        e("e10", "G5 probe and dry run clean                     FAIL", "the checker fails to parse, the wrapper parses -> G5 FAIL",
          syn="SYNTAX FAIL rc=2\nWRAPPER SYNTAX OK (cdmp_next_checker.sh of the player image)\n", with_dump=False)
        o = e("e11", G1 + "PASS", "the clean report through the extract alone (no mtd0_boot.bin) -> G1 PASS", with_dump=False)
        ok("is not the stock 6.10 file: it was checked with the zero key only" in o or stock == img,
           "E: a copy #1 that isn't the stock file is said to be checked with the zero key only")
        # a dump with no firmware line for a copy: kobs-ng dump -v prints the two last, so a dump cut short lacks them, and
        # without them G1 checks no extent (the checker before this rule: PASS on the extract alone)
        NOFW = G1 + "UNKNOWN: the dump lists no firmware copy "
        nofw = lambda kd, c: "".join(l + "\n" for l in kd.split("\n")[:-1] if not l.startswith("Firmware: image #%d " % c))
        e("e12", NOFW + "#0 or #1: the copies' extents can't be checked", "kobs_dump.txt cut short after the six "
          "structures (no firmware line), copy #1 valid (the unit's extract) -> G1 UNKNOWN, not PASS",
          dump=dump_text(stock, img, firmware=False), with_dump=False)
        e("e13", NOFW + "#1: the copies' extents can't be checked", "the factory layout's kobs_dump.txt cut short after "
          "copy #0's firmware line (F's \"a dump that lists copy #0 only\", through the command line), copy #1 valid -> G1 "
          "UNKNOWN, not PASS", dump=nofw(dump_text(stock, img, **FAC), 1), with_dump=False, extract0=False, **FAC)
        e("e14", NOFW + "#0: the copies' extents can't be checked", "a kobs_dump.txt with copy #1's firmware line but none "
          "for copy #0, copy #1 valid -> G1 UNKNOWN, not PASS", dump=nofw(dump_text(stock, img), 0), with_dump=False)
        # F. the first MDJ-900's factory layout: G1's one exception to equal available sizes (Sander, 2026-11-07)
        def f(name, want, msg, **kw):          # in the factory layout unless kw says otherwise; a 100 MiB dump is removed once read
            a = dict(FAC, extract0=False)      # extract #0 skipped (logged), as on the unit: G1 never uses it, and
            a.update(kw)                       # each stream checked costs seconds (sbv2_pack's CRC)
            o = e(name, want, msg, tag="F", **a)
            if os.path.exists(f"{t}/{name}/mtd0_boot.bin"): os.remove(f"{t}/{name}/mtd0_boot.bin")
            return o
        LAY_OK, LAY_NO = "  layout: exactly the factory layout G1 accepts", "  layout: not the factory layout G1 accepts"
        o = f("f1", G1 + "PASS", "the factory layout (copy #1 @0x1580000 in a 100 MiB mtd0: 18944 and 80384 KiB available), "
              "copy #1 cut out of a 100 MiB mtd0_boot.bin across a bad block, both extracts skipped -> G1 PASS (the checker "
              "before the exception: UNKNOWN)", extract1=False, extract0=False)
        cut = [l for l in o.split("\n") if "copy #1 (cut from mtd0_boot.bin @0x%x, " % FAT1 in l]
        ok(len(cut) == 1 and "valid by the ROM's rules" in cut[0] and "sha256 %s" % h16 in cut[0] and "80384 KiB available" in cut[0],
           "F: ... the cut is valid and byte-identical to the image written, with kobs-ng's 80384 KiB available")
        ok(LAY_OK + " with unequal available sizes (Sander's decision, 2026-11-07): copy #0 @0x300000 and copy #1 @0x1580000" in o
           and "The sizes differ (18944, 80384 KiB) because kobs-ng counts copy #1's to the end of this 100 MiB mtd0" in o,
           "F: ... and the layout is named, with why it is accepted")
        ok("CHECK: 1 listed (copy #1's area)" in o, "F: ... and G3 puts the bad block in copy #1's area")
        f("f1b", G1 + "PASS", "the factory layout through the unit's extract alone (no mtd0_boot.bin) -> G1 PASS", with_dump=False)
        f("f1c", G1 + "PASS", "the factory layout with the unit's extract and the cut both present and identical -> G1 PASS")
        f("f1d", G1 + ("UNKNOWN: the unit's extract and the cut from mtd0_boot.bin differ" if stock != img else "PASS"),
          "the factory layout with the extract and the cut both valid but different (the stock file in mtd0_boot.bin) -> "
          "G1 UNKNOWN", in_dump=stock)
        f("f1e", G1 + "UNKNOWN: no usable fw_copy1.sb, and the report logs no reason", "the factory layout with the cut "
          "alone and no logged reason -> G1 UNKNOWN", extract1=False, log_skip=False)
        UNEQ = G1 + "UNKNOWN: the two copies' available sizes differ"
        for name, msg, why, kw in (
                ("f2a", "copy #1 at the 50 MiB layout's place (0x1a80000)", "copy #1 @0x1a80000, not 0x1580000",
                 dict(at1=AT1, bad=AT1 + 3 * ERASE, extract1=False, extract0=False)),
                ("f2b", "copy #0 one block on (0x320000)", "copy #0 @0x320000, not 0x300000", dict(at0=AT0 + ERASE, extract1=False, extract0=False)),
                ("f2c", "copy #1 one block on (0x15a0000), through the extract", "copy #1 @0x15a0000, not 0x1580000",
                 dict(at1=FAT1 + ERASE, bad=FAT1 + 4 * ERASE, with_dump=False)),
                ("f2d", "LDLB1 one block on in its search area (0x1a0000), through the extract", "LDLB1 @0:0x1a0000, not @0:0x180000",
                 dict(dump=dump_text(stock, img, where=((("LDLB", 1), 3 * SA + ERASE),), **FAC), with_dump=False))):
            o = f(name, UNEQ, "%s, copy #1 valid -> G1 UNKNOWN" % msg, **kw)
            ok(LAY_NO + " with unequal available sizes: " in o and why in o and LAY_OK not in o,
               "F: ... and the layout line says why: %s" % why)
        # the factory places in an mtd0 other than the first unit's 100 MiB: the exception holds in that mtd0 only
        # (Sander's decision, 2026-11-13; the checker before it said PASS and "exactly the factory layout" in a 41, 64 and
        # 127 MiB one), and G3 keeps kobs-ng's areas there. In a 40 MiB mtd0 those places are kobs-ng's own layout, with
        # equal available sizes, which G1's rule for equal sizes passes, as before, without the exception
        for m in (41, 64, 127):
            kw = dict(dump="mtd: 'gpmi-nfc-0-boot' bad block @ 0x2800000 (MTD)\n" + dump_text(stock, img, **dict(
                FAC, mtd0=m << 20, bad=0x27e0000))) if m == 64 else {}
            o = f("f7m%d" % m, UNEQ, "the factory places in a %d MiB mtd0 (available 18944 and %d KiB), copy #1 valid, "
                  "through the extract -> G1 UNKNOWN (the checker before Sander's decision of 2026-11-13: PASS)" % (
                      m, ((m << 20) - FAT1) >> 10), mtd0=m << 20, with_dump=False, **kw)
            ok([l for l in o.split("\n") if l.startswith("  layout:")] == [LAY_NO + " with unequal available sizes: mtd0 "
               "is 0x%x (%d KiB), not the first unit's 0x6400000 (100 MiB)" % (m << 20, m << 10)],
               "F: ... and the layout line gives that one reason: mtd0 is 0x%x, not the first unit's 0x6400000" % (m << 20))
            if m == 64:
                ok("bad blocks in mtd0: 0x27e0000 (copy #1's area), 0x2800000 (copy #1's area)" in o and
                   "G3 no unexpected bad blocks in the boot area   CHECK: 2 listed (copy #1's area)" in o,
                   "F: ... and G3 keeps kobs-ng's area for copy #1 there, to 64 MiB: the block at 0x2800000 is copy #1's "
                   "(the checker before the decision: outside both copies)")
        f("f7m40", G1 + "PASS", "the factory places in a 40 MiB mtd0, kobs-ng's own layout for it (18944 KiB available "
          "each), through the extract -> G1 PASS by the rule for equal sizes, as before (no exception needed)",
          mtd0=40 << 20, with_dump=False)
        f3d = []
        for st in ("NCB", "LDLB", "DBBT"):
            f("f3m" + st, G1 + "UNKNOWN: %s: 1 of its 2 copies found" % st, "the factory layout with %s1 missing -> G1 UNKNOWN" % st,
              dump=dump_text(stock, img, missing=((st, 1),), **FAC), with_dump=False)
            f3d.append(f("f3d" + st, G1 + "UNKNOWN: kobs-ng warns: %s1 != %s2" % (st, st), "the factory layout with kobs-ng's %s1 != %s2 -> G1 UNKNOWN" % (st, st),
              dump=dump_text(stock, img, differ=(st,), **FAC), with_dump=False))
        ok(len(f3d) == 3 and all(LAY_OK in o for o in f3d), "F: ... and on those three, dumps kobs-ng can print, the layout line still says "
           "exactly the factory layout G1 accepts: G1 doubts the warning, not the layout")
        dmg = bytearray(img); dmg[len(img) // 2] ^= 1
        f("f4a", G1 + "FAIL: copy #1 breaks the ROM's rules", "the factory layout with copy #1 damaged in mtd0_boot.bin (one bit), "
          "both extracts skipped -> G1 FAIL", extract1=False, extract0=False, in_dump=bytes(dmg))
        f("f4b", G1 + "FAIL: the unit's kobs-ng refused copy #1", "the factory layout with copy #1 refused by the unit -> G1 FAIL",
          copy1_ok=False, with_dump=False)
        report(f"{t}/f5", stock, img, with_dump=False, extract1=False, extract0=False, rep_extra="[75.0] 8 boot partition dump "
               "skipped: mtd0 size '06400000' \"gpmi-nfc-0-boot\" (not under 64 MiB, or no /proc/mtd)\n", **dict(FAC, bad=None))
        o = run(f"{t}/f5", stock_path); g1 = [l for l in o.split("\n") if l.startswith("  " + G1)]
        ok(len(g1) == 1 and g1[0][len("  " + G1):].startswith(("NO DATA", "UNKNOWN")), "F: the unit's first report (the factory "
           "layout, no bad block, both extracts skipped, no mtd0_boot.bin: the v2 logger dumped mtd0 only under 64 MiB) -> G1 "
           "NO DATA or UNKNOWN, never PASS: there are no copy #1 bytes to check")
        ok(LAY_OK in o and "G3 no unexpected bad blocks in the boot area   PASS" in o,
           "F: ... and its layout is recognised as the factory one (G3 PASS: no bad block listed)")
        # G3 in the factory layout: copy #1's area ends at the 40 MiB it was laid out in, not where kobs-ng's "available" runs
        o = f("f6", G1 + "PASS", "the factory layout with bad blocks at 0x27e0000 and 0x2800000, through the extract -> G1 PASS",
              dump="mtd: 'gpmi-nfc-0-boot' bad block @ 0x2800000 (MTD)\n" + dump_text(stock, img, **dict(FAC, bad=0x27e0000)),
              with_dump=False)
        ok("bad blocks in mtd0: 0x27e0000 (copy #1's area), 0x2800000 (outside both copies)" in o and
           "G3 no unexpected bad blocks in the boot area   CHECK: 2 listed (copy #1's area, outside both copies)" in o,
           "F: ... and G3 ends copy #1's area at 40 MiB: the last block before it is copy #1's, the first past it is outside "
           "both copies (kobs-ng's 80384 KiB available would put it in copy #1's)")
        o = f("f6b", UNEQ, "copy #1 at the 50 MiB layout's place in a 100 MiB mtd0, a bad block at 0x2800000, through the "
              "extract -> G1 UNKNOWN", at1=AT1, bad=0x2800000, with_dump=False)
        ok("G3 no unexpected bad blocks in the boot area   CHECK: 1 listed (copy #1's area)" in o,
           "F: ... and G3 keeps kobs-ng's areas outside the factory layout: the block at 0x2800000 is in copy #1's")
        o = f("f6c", G1 + "PASS", "A-E's 50 MiB layout (equal available sizes) with a bad block at 0x2800000, through the "
              "extract -> G1 PASS", mtd0=MTD0, at1=AT1, bad=0x2800000, with_dump=False)
        ok("bad blocks in mtd0: 0x2800000 (copy #1's area)" in o and
           "G3 no unexpected bad blocks in the boot area   CHECK: 1 listed (copy #1's area)" in o,
           "F: ... and G3 keeps kobs-ng's area in an equal-size layout too: the block at 0x2800000 is in copy #1's")
        # G. a kobs_dump.txt that lists a copy more than once (one dump -v never does; fw keeps a copy's last line)
        fwl = lambda **kw: "".join(l + "\n" for l in dump_text(stock, img, bad=None, **kw).split("\n") if l.startswith("Firmware"))
        KF, K50 = dump_text(stock, img, **FAC), dump_text(stock, img)          # the factory layout's dump, A-E's
        PF, P50, P100 = fwl(at1=FAT1, mtd0=FMTD0), fwl(), fwl(at1=0x3380000, mtd0=FMTD0)   # their firmware lines; a 100 MiB layout's
        LDLB1, DBBT1 = "mtd: Valid LDLB1 found @0:0x180000\n", "mtd: Valid DBBT1 found @0:0x280000\n"
        NCB0, BOTH = "mtd: Valid NCB0 version 3 found @0:0x0\n", '"Firmware: image #0" 2 times, "Firmware: image #1" 2 times:'
        LAY_ODD = ("  layout: none G1 accepts: one kobs-ng dump -v never prints this kobs_dump.txt (G1 says why), though "
                   "copy #0 @0x300000 and copy #1 @0x1580000, as read, are the factory layout's places")
        go, GC = {}, (
                ("g1", "a 100 MiB layout's firmware lines before the factory layout's own (the checker before this rule: "
                 "PASS, \"exactly the factory layout\")", KF.replace(PF, P100 + PF), FAC, BOTH),
                ("g2", "the factory layout's firmware lines twice", KF.replace(PF, PF * 2), FAC, BOTH),
                ("g3", "the factory layout with copy #0's line twice", KF.replace(PF, PF.split("\n")[0] + "\n" + PF), FAC,
                 '"Firmware: image #0" 2 times:'),
                ("g4", "the factory layout with LDLB1's Valid line twice", KF.replace(LDLB1, LDLB1 * 2), FAC, '"Valid LDLB1" 2 times:'),
                ("g5", "the factory layout with DBBT1's Valid line twice", KF.replace(DBBT1, DBBT1 * 2), FAC, '"Valid DBBT1" 2 times:'),
                ("g6", "A-E's 50 MiB layout with its firmware lines twice", K50.replace(P50, P50 * 2), {}, BOTH),
                ("g7", "A-E's 50 MiB layout with copy #1's line at the 100 MiB layout's place (0x3380000) before its own",
                 K50.replace(P50, P100.split("\n")[1] + "\n" + P50), {}, '"Firmware: image #1" 2 times:'),
                ("g8", "A-E's 50 MiB layout with NCB0's Valid line twice", K50.replace(NCB0, NCB0 * 2), {}, '"Valid NCB0" 2 times:'))
        for name, msg, kd, lay, what in GC:
            go[name] = e(name, G1 + "UNKNOWN: kobs_dump.txt lists " + what, "%s, copy #1 valid (the unit's extract) -> G1 "
                         "UNKNOWN, not PASS" % msg, tag="G", dump=kd, with_dump=False, extract0=False, **lay)
        GF = [c[0] for c in GC if c[3] is FAC]                 # the five in the factory layout, g1-g5
        ok(len(GC) == 8 and len(GF) == 5 and all(LAY_ODD in go[n] and LAY_OK not in go[n] for n in GF), "G: ... and on g1-g5, in "
           "the factory layout, the layout line says G1 accepts no layout from such a dump, not \"exactly the factory layout "
           "G1 accepts\" (the checker before said that on all five)")
        cand = KF
        for n, at in ((0, 0), (1, SA)):
            cand = cand.replace("mtd: Valid NCB%d" % n, "mtd: found NCB%d candidate version 3 @0:0x%x\nmtd: Valid NCB%d" % (n, at, n))
        e("g9", G1 + "PASS", "the factory layout with the \"found NCB0/NCB1 candidate\" lines dump -v prints before each "
          "Valid NCB line -> G1 PASS (no second listing)", tag="G", dump=cand, with_dump=False, extract0=False, **FAC)
        # H. more of what one kobs-ng dump -v never prints: a copy numbered with a digit other than 0-9, a structure's
        # copies other than exactly 0 and 1, a structure copy both found and not found, a firmware copy but #0 and #1
        NCB1, DIG = "mtd: Valid NCB1 version 3 found @0:0x80000\n", "kobs_dump.txt numbers a copy with a digit other than 0-9"
        PX = P100.replace("#0", "#\u0660").replace("#1", "#\uff11")     # an Arabic-Indic 0 and a fullwidth 1 after the '#'
        NF = 'kobs_dump.txt has both a "Valid" and a "not found" line for '
        ho, HC = {}, (
                ("h1", "a 100 MiB layout's firmware lines numbered #\\u0660 and #\\uff11 before the factory pair (the checker "
                 "before this rule read them as #0 and #1: PASS)", KF.replace(PF, PX + PF), FAC, DIG),
                ("h2", "the factory pair, then those two lines", KF.replace(PF, PF + PX), FAC, DIG),
                ("h3", "the factory layout with LDLB1's Valid line and then one for LDLB\\uff11", KF.replace(LDLB1, LDLB1 +
                 LDLB1.replace("LDLB1", "LDLB\uff11")), FAC, DIG),
                ("h4", "A-E's 50 MiB layout with NCB1's Valid line replaced by NCB0's, numbered NCB\\uff10 (the checker before "
                 "this rule: PASS)", K50.replace(NCB1, NCB0.replace("NCB0", "NCB\uff10")), {}, "NCB: 1 of its 2 copies found; " + DIG),
                ("h5", "A-E's 50 MiB layout with NCB1's Valid line replaced by one for NCB2 (the checker before this rule: PASS)",
                 K50.replace(NCB1, NCB1.replace("NCB1", "NCB2")), {}, "NCB: copies 0, 2 found:"),
                ("h6", "the factory layout with a Valid line for DBBT2 as well", KF.replace(DBBT1, DBBT1 + DBBT1.replace("DBBT1",
                 "DBBT2")), FAC, "DBBT: copies 0, 1, 2 found:"),
                ("h7", "the factory layout with \"mtd: LDLB1 not found\" as well as LDLB1's Valid line", "mtd: LDLB1 not found\n"
                 + KF, FAC, NF + "LDLB1:"),
                ("h8", "A-E's 50 MiB layout with \"mtd: NCB0 not found\" and \"mtd: DBBT0 not found\" as well as their Valid "
                 "lines", "mtd: NCB0 not found\nmtd: DBBT0 not found\n" + K50, {}, NF + "DBBT0, NCB0:"),
                ("h9", "the factory layout with firmware lines for copies #2, #12, #01 and #00 (a checker that compared them as "
                 "numbers would pass #01 and #00)", KF.replace(PF, PF + "".join(P100.split("\n")[1].replace("#1", "#" + c) + "\n"
                 for c in ("2", "12", "01", "00"))), FAC, "kobs_dump.txt lists firmware copy #00, #01, #2, #12:"),
                ("h10", "A-E's 50 MiB layout with DBBT1's Valid line and then one for DBBT1\\uff11 (the checker before this rule: "
                 "PASS)", K50.replace(DBBT1, DBBT1 + DBBT1.replace("DBBT1", "DBBT1\uff11")), {}, DIG),
                ("h11", "the factory layout with a Valid line for NCB10 as well (the checker before this rule: PASS)",
                 KF.replace(NCB1, NCB1 + NCB1.replace("NCB1", "NCB10")), FAC, "NCB: copies 0, 1, 10 found:"),
                ("h12", "A-E's 50 MiB layout with a Valid line for DBBT01 as well (the checker before this rule: PASS)",
                 K50.replace(DBBT1, DBBT1 + DBBT1.replace("DBBT1", "DBBT01")), {}, "DBBT: copies 0, 01, 1 found:"))
        for name, msg, kd, lay, what in HC:
            ho[name] = e(name, G1 + "UNKNOWN: " + what, "%s, copy #1 valid (the unit's extract) -> G1 UNKNOWN, not PASS" % msg,
                         tag="H", dump=kd, with_dump=False, extract0=False, **lay)
        HF = [c[0] for c in HC if c[3] is FAC]                 # the seven in the factory layout
        ok(len(HC) == 12 and len(HF) == 7 and all(LAY_ODD in ho[n] and LAY_OK not in ho[n] for n in HF), "H: ... and on the seven "
           "in the factory layout the layout line says G1 accepts no layout from such a dump, with the places the checker "
           "read: copy #1 @0x1580000 in h2 too, whose last firmware lines, numbered with other digits, say 0x3380000")
        # I. the clocks and kernel settings: information only, never a gate item (each report through the extract alone)
        sec = "clocks and kernel settings (information only"
        report(f"{t}/i0", stock, img, with_dump=False, extract0=False); o0 = run(f"{t}/i0", stock_path)
        report(f"{t}/i1", stock, img, with_dump=False, extract0=False, clk=CLK454, kparams=KP); o1 = run(f"{t}/i1", stock_path)
        one = [l for l in o0.split("\n") if sec in l]
        ok(len(one) == 1 and one[0] == "  " + sec + ", no gate item): not in this report (no CLKCTRL register in regs.txt, "
           "no kparams.txt)" and L_CPU not in o0, "I: a report with neither the CLKCTRL registers nor kparams.txt (as the "
           "unit's first) gets one line for them, 'not in this report', and nothing else")
        ok(o1.count(sec) == 1 and all(x in o1 for x in (L_CPU + "454.74 MHz = PLL 480 MHz x 18/19 (CPUFRAC) / 1 (DIV_CPU)",
           L_AHB + "151.58 MHz = clk_p / 3 (HBUS DIV)", L_EMI + "130.91 MHz = PLL 480 MHz x 18/33 (EMIFRAC) / 2 (DIV_EMI)",
           "  timers           high-resolution timers active")), "I: the same report with the RM's 454.74 MHz state in "
           "regs.txt and a kparams.txt: the CLI prints the section, the CPU, AHB and EMI clocks and the settings")
        H, GT = sec + ": no gate item, never a verdict)", "GATE (SAFETY §4 step 3: every item must PASS; G4 is numbers to read)"
        L1, L0 = o1.split("\n")[1:], [l for l in o0.split("\n")[1:] if sec not in l]      # line 1 names the folder
        ok(H in L1 and GT in L1 and L1[:L1.index(H) - 1] + L1[L1.index(GT) - 1:] == L0 and "  " + G1 + "PASS" in o1,
           "I: ... and every other line of its output, every verdict among them (G1 PASS), is the report's without them")
        report(f"{t}/i2", stock, img, with_dump=False, extract1=False, extract0=False, clk=CLK454); o2 = run(f"{t}/i2", stock_path)
        report(f"{t}/i3", stock, img, with_dump=False, extract1=False, extract0=False, kparams=KP); o3 = run(f"{t}/i3", stock_path)
        ok(L_CPU + "454.74 MHz" in o2 and "  kparams.txt      not in this report" in o2 and
           "  clocks           not in this report (no CLKCTRL register in regs.txt)" in o3 and "  timers           high" in o3,
           "I: with only the registers, kparams.txt is 'not in this report' in the section; with only kparams.txt, the clocks")
    fuse_tests(ok)
    factory_tests(ok, stock, img)
    clock_tests(ok)
    print("REPORT CHECK TESTS PASSED (%d checks)" % checks if not fails else "REPORT CHECK TESTS FAILED (%d)" % fails)
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
