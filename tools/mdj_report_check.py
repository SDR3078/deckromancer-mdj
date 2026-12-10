#!/usr/bin/env python3
"""mdj_report_check.py — read an instrumentation-v2 report (MDJ_DEBUG/<n>/ from the stick) and answer the gate of
docs/SAFETY.md §4 step 3, item by item (every item must PASS; UNKNOWN and NO DATA count as FAIL):

  boot bits  HW_RTC_PERSISTENT1 is 0: any set bit (FORCE_RECOVERY, NAND_SECONDARY_BOOT, NAND_SDK_BLOCK_REWRITE ...)
      stops the gate
  G1  firmware copy #1 is a valid boot stream, as far as a report can show it (FINDINGS Addendum 49): both copies of
      NCB, LDLB and DBBT found, and kobs-ng warns of no difference; kobs_dump.txt free of these, which one kobs-ng
      dump -v never prints (lines as kobs-ng words them, copy numbers in 0-9): a "Valid" line for a structure copy but
      0 and 1, a structure copy's "Valid" line or a firmware copy's line twice, a structure copy with both a "Valid"
      and a "not found" line, a firmware line for a copy but #0 and #1, a decimal digit other than 0-9 right after NCB,
      LDLB, DBBT or "Firmware: image #" or after their 0-9 digits; the copies' extents sane (inside mtd0, no overlap,
      equal available sizes); the unit's kobs-ng didn't refuse it; every file used intact (md5.txt); the unit's extract
      and the cut out of mtd0_boot.bin (bad blocks skipped as kobs-ng extract does) both valid by the ROM's stream
      rules and identical, or the cut alone when the report logs why the extract was skipped. Unequal available sizes
      pass in one layout only: exactly the factory layout of the first MDJ-900 (Sander's decision, 2026-11-07;
      FACTORY_* below). That is copy #0 @0x300000 and copy #1 @0x1580000, kobs-ng's places for a 40 MiB boot area,
      copy #1 ending inside it; NCB, LDLB and DBBT each found once, on chip 0, @0x0/0x80000, 0x100000/0x180000,
      0x200000/0x280000; mtd0 of exactly 100 MiB (0x6400000), that unit's, and no other (Sander's decision,
      2026-11-13); both available sizes the ones kobs-ng derives from those places. Every other rule above holds there
      too. It does NOT show that the ROM's secondary boot (second LDLB/DBBT, the chip's key) would load copy #1, or
      what copy #1 does once loaded: that is step G's own procedure.
  G2  USB recovery not disabled by fuse: OCOTP ROM0..2 decoded (IMX23RM Rev. 1 ch. 35 and ch. 7, FINDINGS Addendum 48).
      PASS only when the five registers it rests on are each read once, well formed and plausible, DISABLE_RECOVERY_MODE
      (ROM0 bit 2) is clear and no bit the RM reserves or leaves undefined is blown; FAIL when bit 2 is blown; UNKNOWN
      otherwise (also when regs.txt is missing). UNKNOWN counts as FAIL.
  G3  no unexpected bad blocks in the boot area (UNKNOWN when the dump failed or another kobs-ng ran meanwhile); each
      listed block is placed in a copy's area, which in G1's factory layout ends for copy #1 at the 40 MiB it was
      laid out in, not at the end of mtd0 where kobs-ng's "available" runs
  G4  memory headroom with the stock app running (numbers)
  G5  probe and checker dry run clean
  plus: which unit (PERSISTENT3), the persistent boot bits (PERSISTENT1), copy #0 == the stock 6.10 file?,
  transfer integrity (md5.txt), kernel messages our NAND reads caused.
  and, as information only (no gate item, never a verdict): the CPU, AHB and EMI clocks derived from the six CLKCTRL
  registers in regs.txt (IMX23RM Rev. 1 ch. 4; CLK_REGS below), and kparams.txt's settings (cpufreq, memory
  write-back, scheduler, and whether high-resolution timers are active); "not in this report" when a report has none.

usage: mdj_report_check.py REPORT_DIR [--stock cdmpnext_update_6.10.gci]
"""
import hashlib, os, re, struct, sys, zlib
from fractions import Fraction
sys.dont_write_bytecode = True   # no __pycache__ in the tree (python3 -I ignores PYTHONDONTWRITEBYTECODE)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "firmware"))
import sbv2_pack as P
import initramfs_rebuild as IR

UNIT = {0x01: ("MDJ_1000_VFD", "MDJ-1000"), 0x05: ("MDJ_750_VFD", "MDJ-900"), 0x09: ("MDJ_1000_LED", "MDJ-1000"),
        0x0D: ("MDJ_750_LED", "MDJ-900"), 0x11: ("MDJ_500", "MDJ-600"), 0x15: ("MDJ_250", "MDJ-500")}

# ---- the fuse words (FINDINGS Addendum 48). Source: IMX23RM Rev. 1, 11/2009 — ch. 35 (the boot ROM): Tables 35-3..35-6,
# 35.9.3, 35.9.4; ch. 7 (the OCOTP registers): Tables 7-54, 7-56, 7-58, 7-70; ch. 6 Table 6-71 (CHIPID). The two chapters
# disagree on ROM0 bit 2: ch. 35 names it DISABLE_RECOVERY_MODE, ch. 7 calls it RSRVD2 ("do not blow"). No other source
# places the bit. So a PASS needs bit 2 clear AND every bit either chapter leaves unexplained clear: if ch. 35 put the
# bit in the wrong place within ROM0-1, it is one of those. What a PASS still assumes (Addendum 48 §2): the fuse is in
# ROM0-1 as ch. 35 says (the logger doesn't read ROM3-7); the words, shadow copies loaded from the fuses at reset, were
# not rewritten since (§4); and regs.txt arrived intact (no checksum covers it: a malformed line is caught below, a
# valid-looking corruption isn't, hence a second report before step G).
BADA = 0xBADABADA                    # what the controller returns for a read it refuses (7.2.1); its bit 2 is clear
OCOTP_VERSION_RM = 0x01040000        # Table 7-70: MAJOR 0x01, MINOR 0x04, STEP 0
CHIP_REV = {0: "TA1", 1: "TA2", 2: "TA3", 3: "TA4", 4: "TA5"}   # Table 6-71 (TA1-TA4); TA5 = 0x4: errata IMX23CE Rev. 3
ROM0_RECOVERY = 1 << 2               # DISABLE_RECOVERY_MODE (Table 35-4; 35.9.4: "USB boot mode is disabled completely")
# (name, high bit, low bit); the names of ch. 7 (Table 7-54), ch. 35's where it differs in the comment
ROM0_FIELDS = [("BOOT_MODE", 31, 24),                  # ch. 35: 31:29 undefined, 28 TBM0, 27:24 BM3:BM0
               ("ENABLE_PJTAG_12MA_DRIVE", 23, 23), ("USE_PARALLEL_JTAG", 22, 22),
               ("SD_POWER_GATE_GPIO", 21, 20), ("SD_POWER_UP_DELAY", 19, 14), ("SD_BUS_WIDTH", 13, 12),
               ("SSP_SCK_INDEX", 11, 8), ("DISABLE_SPI_NOR_FAST_READ", 6, 6), ("ENABLE_USB_BOOT_SERIAL_NUM", 5, 5),
               ("ENABLE_UNENCRYPTED_BOOT", 4, 4), ("SD_MBR_BOOT", 3, 3)]
ROM0_RESERVED_CH7 = (1 << 7) | (1 << 2) | (1 << 1) | (1 << 0)     # RSRVD3..RSRVD0, "Reserved - do not blow this bit"
ROM0_UNDEFINED_CH35 = 0b111 << 29                                  # Table 35-4 "Undefined"; ch. 35 omits bits 7, 1, 0
ROM0_UNSURE = (ROM0_RESERVED_CH7 | ROM0_UNDEFINED_CH35) & ~ROM0_RECOVERY
ROM1_FIELDS = [("USE_ALT_GPMI_RDY3", 29, 28), ("USE_ALT_GPMI_CE3", 27, 26), ("USE_ALT_GPMI_RDY2", 25, 25),
               ("USE_ALT_GPMI_CE2", 24, 24), ("ENABLE_NAND3_CE_RDY_PULLUP", 23, 23), ("ENABLE_NAND2_CE_RDY_PULLUP", 22, 22),
               ("ENABLE_NAND1_CE_RDY_PULLUP", 21, 21), ("ENABLE_NAND0_CE_RDY_PULLUP", 20, 20),
               ("UNTOUCH_INTERNAL_SSP_PULLUP", 19, 19), ("SSP2_EXT_PULLUP", 18, 18), ("SSP1_EXT_PULLUP", 17, 17),
               ("SD_INCREASE_INIT_SEQ_TIME", 16, 16), ("SD_INIT_SEQ_2_ENABLE", 15, 15), ("SD_CMD0_DISABLE", 14, 14),
               ("SD_INIT_SEQ_1_DISABLE", 13, 13),     # 16:13 are in ch. 7 only (Table 7-56)
               ("USE_ALT_SSP1_DATA4_7", 12, 12), ("BOOT_SEARCH_COUNT", 11, 8), ("NUMBER_OF_NANDS", 2, 0)]
ROM1_RESERVED_CH7 = (0b11 << 30) | (0b11111 << 3)                  # RSRVD1 31:30, RSRVD0 7:3 (Table 7-56)
ROM1_ABSENT_CH35 = 0b1111 << 13                                    # 16:13 are named in ch. 7 only; Table 35-5 omits them
ROM1_UNSURE = ROM1_RESERVED_CH7 | ROM1_ABSENT_CH35
BOOT_MODES = {0x0: "USB", 0x1: "I2C master", 0x2: "SPI flash on SSP1", 0x3: "SPI flash on SSP2", 0x4: "NAND",
              0x6: "JTAG wait", 0x8: "SPI EEPROM on SSP2", 0x9: "SD/MMC on SSP1", 0xA: "SD/MMC on SSP2"}   # Table 35-3
RECOVERY_ID = "066f:3780"            # what i.MX23 parts enumerate as: Linux hid-ids.h (STMP3780), Rockbox sbloader (i.MX233)
# HW_RTC_PERSISTENT1 bits the ROM reads (Table 35-7); every set bit stops the gate ("boot bits")
PERSIST1 = {0: "FORCE_RECOVERY (the ROM boots in recovery mode and clears it)",
            1: "NAND_SECONDARY_BOOT (the ROM boots copy #1; only an updater clears it)",
            2: "NAND_SDK_BLOCK_REWRITE (the ROM saw ECC errors near the limit in the boot image)",
            3: "SD_SPEED_ENABLE"}
# the five registers G2 rests on, with the addresses the logger reads them at (mdj_logger.sh step 2)
G2_REGS = {"OCOTP_ROM0": "8002C1A0", "OCOTP_ROM1": "8002C1B0", "OCOTP_ROM2": "8002C1C0", "OCOTP_VERSION": "8002C220",
           "DIGCTL_CHIPID": "8001C310"}
# G1's one exception to "equal available sizes" (Sander's decision, 2026-11-07, on the first MDJ-900's report): the
# layout that unit's report shows, exactly. kobs-ng init (v0_rom_mtd_init @0xdc04 in the stock binary) puts copy #0
# after the six search areas of NCB, LDLB and DBBT (0x80000 each: a block of 64 pages of 2048 B, << search exponent 2)
# and copy #1 half of the rest of the partition further on, so 0x1580000 is copy #1's place in a 40 MiB boot area. The
# unit's 6.10 kernel makes mtd0 100 MiB, and the exception holds in an mtd0 of exactly that size and no other (Sander's
# decision, 2026-11-13: FACTORY_MTD0). 6.10's updater, the only one analysed, rewrites copy #0 and the LDLB only
# (kobs-ng update -0: FINDINGS Addendum 43); 6.6's, which flashed that unit's 6.10, never was, so who put copy #1 at
# 0x1580000 is not established (the record takes it for the factory: FINDINGS Addendum 58 §18). kobs-ng dump
# (mtd_dump_structure @0xc4bc) prints copy #0's "available" as the distance to copy #1 and copy #1's as mtd0's size
# minus its place: 18944 and 80384 KiB there.
FACTORY_AREA = 40 << 20                                # the boot area kobs-ng's two places are laid out for
FACTORY_MTD0 = 100 << 20                               # the first unit's mtd0, 0x6400000: the exception holds in no other
FACTORY_AT = (0x300000, 0x1580000)                     # copy #0, copy #1
FACTORY_BCB = (("NCB0", 0x0), ("NCB1", 0x80000), ("LDLB0", 0x100000), ("LDLB1", 0x180000), ("DBBT0", 0x200000),
               ("DBBT1", 0x280000))                    # each on chip 0: kobs-ng dump -v gives the place as @chip:offset

def factory_misses(kd, fw, mtd0_size):
    """What keeps a report's layout from being exactly the factory layout above; an empty list when it is that layout.
    kd: kobs_dump.txt; fw: {copy: (at, size, available)} from its "Firmware: image" lines; mtd0_size: from mtd.txt
    (None when it has no mtd0 line). Each structure must be found once, on chip 0, at its place, and mtd0 must be the
    first unit's 100 MiB; nothing else passes."""
    miss, found = [], {}
    for st, n, chip, at in re.findall(r"Valid (NCB|LDLB|DBBT)([0-9]) (?:version \d+ )?found @(\d+):0x([0-9a-f]+)", kd):
        found.setdefault(st + n, set()).add((int(chip), int(at, 16)))
    for name, at in FACTORY_BCB:
        if found.get(name) != {(0, at)}:
            miss.append("%s %s, not @0:0x%x" % (name, ", ".join("@%d:0x%x" % p for p in sorted(found.get(name, ())))
                                                 or "not found", at))
    if 0 not in fw or 1 not in fw:
        return miss + ["the dump does not list both firmware copies"]
    (a0, s0, v0), (a1, s1, v1) = fw[0], fw[1]
    for c, a, want in ((0, a0, FACTORY_AT[0]), (1, a1, FACTORY_AT[1])):
        if a != want: miss.append("copy #%d @0x%x, not 0x%x" % (c, a, want))
    if a1 + s1 > FACTORY_AREA:
        miss.append("copy #1 ends at 0x%x, past the 40 MiB boot area its place is laid out for" % (a1 + s1))
    if v0 != a1 - a0: miss.append("copy #0's available 0x%x is not the distance to copy #1 (0x%x)" % (v0, a1 - a0))
    if mtd0_size is None: miss.append("mtd0's size unknown (no mtd0 line in mtd.txt)")
    elif mtd0_size != FACTORY_MTD0: miss.append("mtd0 is 0x%x (%d KiB), not the first unit's 0x%x (%d MiB)" % (
        mtd0_size, mtd0_size >> 10, FACTORY_MTD0, FACTORY_MTD0 >> 20))
    elif v1 != mtd0_size - a1: miss.append("copy #1's available 0x%x is not mtd0's size minus its place (0x%x)" % (v1, mtd0_size - a1))
    return miss

def field(v, hi, lo):
    return (v >> lo) & ((1 << (hi - lo + 1)) - 1)

def bits(mask):
    return [b for b in range(31, -1, -1) if mask >> b & 1]

def fuse_regs(text):
    """(values, doubts): G2's five registers read strictly from regs.txt. Each must be on exactly one line, in the exact
    form the logger and the stock regutil write it: NAME, spaces, 'REG 0x' + its own address + ' VAL: 0x' + 8 upper-case
    hex digits, nothing after. Anything else (a lower-case or damaged digit, a digit too many, a second line, another
    address, no line) is a doubt, and the register is left out."""
    vals, doubts = {}, []
    lines = [l.rstrip("\r") for l in (text or "").split("\n")]
    for name, addr in G2_REGS.items():
        mine = [l for l in lines if re.match(r"%s\b" % name, l)]
        if not mine:
            doubts.append("%s not read" % name)
        elif len(mine) > 1:
            doubts.append("%s on %d lines" % (name, len(mine)))
        else:
            m = re.fullmatch(r"%s +REG 0x%s VAL: 0x([0-9A-F]{8})" % (name, addr), mine[0])
            if m: vals[name] = int(m.group(1), 16)
            else: doubts.append("%s line malformed: %r" % (name, mine[0][:64]))
    return vals, doubts

def fuse_decode(regs, doubts=()):
    """(lines, verdict) for gate item G2: verdict is 'PASS', 'FAIL: ...' or 'UNKNOWN: ... (counts as FAIL: step F)'.
    regs: register name -> value (fuse_regs() gives them from regs.txt); doubts: what is already wrong with the read.
    Fails safe: anything but a plausible read with bit 2 and every unexplained bit clear is not a PASS."""
    out, doubt = [], list(doubts)
    for n in G2_REGS:
        if n not in regs and not any(d.startswith(n + " ") for d in doubt): doubt.append("%s not read" % n)
    chip, ver = regs.get("DIGCTL_CHIPID"), regs.get("OCOTP_VERSION")
    if chip is not None:
        if chip >> 16 == 0x3780 and (chip >> 8) & 0xFF == 0 and chip & 0xFF in CHIP_REV:
            out.append("  chip            DIGCTL_CHIPID 0x%08x = i.MX23 %s" % (chip, CHIP_REV[chip & 0xFF]))
        else:
            out.append("  chip            DIGCTL_CHIPID 0x%08x: NOT an i.MX23 as the RM describes it (0x3780 00 0..4)" % chip)
            doubt.append("DIGCTL_CHIPID 0x%08x is not an i.MX23's" % chip)
    if ver is not None:
        out.append("  OCOTP_VERSION   0x%08x%s" % (ver, " (as the RM gives it)" if ver == OCOTP_VERSION_RM else
                                                   ": the RM gives 0x%08x, so these reads can't be trusted" % OCOTP_VERSION_RM))
        if ver != OCOTP_VERSION_RM: doubt.append("OCOTP_VERSION 0x%08x, not 0x%08x" % (ver, OCOTP_VERSION_RM))
    r0, r1, r2 = regs.get("OCOTP_ROM0"), regs.get("OCOTP_ROM1"), regs.get("OCOTP_ROM2")
    for n, v in (("OCOTP_ROM0", r0), ("OCOTP_ROM1", r1), ("OCOTP_ROM2", r2)):
        if v == BADA: doubt.append("%s reads 0xBADABADA (the controller refused the read)" % n)
    # ROM0
    if r0 is not None:
        out.append("  OCOTP_ROM0      0x%08x" % r0)
        out.append("    DISABLE_RECOVERY_MODE (bit 2)    %d  %s" % (r0 >> 2 & 1, "BLOWN: the ROM powers the chip down on every way "
                   "into USB recovery (35.9.4)" if r0 & ROM0_RECOVERY else "not blown: the ROM allows USB recovery mode (35.9.4)"))
        out.append("    ENABLE_UNENCRYPTED_BOOT (bit 4)  %d  %s" % (r0 >> 4 & 1, "unencrypted SB images boot too" if r0 & 0x10 else
                   "only encrypted SB images boot, in recovery mode too (the stock image is one; ours keep its two key slots)"))
        bm = field(r0, 31, 24)
        out.append("    BOOT_MODE (31:24)                0x%02x  BM3:0 %s = %s, TBM0 %d (used only when LCD_RS is pulled down, "
                   "35.1.1)" % (bm, format(bm & 0xF, "04b"), BOOT_MODES.get(bm & 0xF, "reserved"), bm >> 4 & 1))
        other = ["%s=%d" % (n, field(r0, hi, lo)) for n, hi, lo in ROM0_FIELDS
                 if n not in ("BOOT_MODE", "ENABLE_UNENCRYPTED_BOOT") and field(r0, hi, lo)]
        out.append("    other fields                     %s" % (", ".join(other) if other else "none set"))
        out.append("    reserved or undefined bits       %s" % ("BLOWN: bit %s" % ", ".join(map(str, bits(r0 & ROM0_UNSURE)))
                   if r0 & ROM0_UNSURE else "none blown (bits 0, 1, 7, 29-31)"))
    # ROM1
    if r1 is not None:
        set1 = ["%s=%d" % (n, field(r1, hi, lo)) for n, hi, lo in ROM1_FIELDS if field(r1, hi, lo)]
        out.append("  OCOTP_ROM1      0x%08x: %s; reserved bits %s" % (r1, ", ".join(set1) if set1 else "no field set",
                   "BLOWN: bit %s" % ", ".join(map(str, bits(r1 & ROM1_UNSURE))) if r1 & ROM1_UNSURE else "none blown (3-7, 13-16, 30-31)"))
    # ROM2: the IDs the ROM enumerates with in recovery mode
    if r2 is not None:
        vid, pid = r2 >> 16, r2 & 0xFFFF
        if r2 == 0:
            ids = "the ROM's default IDs, %s (Linux, Rockbox; the RM's 35.9.3 says 066f:3700)" % RECOVERY_ID
        elif vid:
            ids = "%04x:%04x (35.9.3: a blown ROM2 bit makes the ROM report this word)" % (vid, pid)
        else:
            ids = "0000:%04x by 35.9.3, or 066f:%04x by Table 35-6 (a VID field of 0 means the default VID): look for both" % (pid, pid)
        out.append("  OCOTP_ROM2      0x%08x: recovery mode enumerates as %s%s" % (r2, ids,
                   "; with a serial number (ROM0 bit 5)" if (r0 or 0) & 0x20 else ""))
    for d in doubt:
        out.append("  doubt: %s" % d)
    out.append("  (shadow copies, loaded from the fuses at reset; nothing found in the stock image rewrites them, and our code "
               "writes no register: Addendum 48)")
    if r0 is not None and r0 != BADA and r0 & ROM0_RECOVERY:
        verdict = "FAIL: DISABLE_RECOVERY_MODE (ROM0 bit 2) is blown: no USB recovery; step F is required"
    elif doubt:
        verdict = "UNKNOWN: " + "; ".join(doubt)
    elif (r0 or 0) & ROM0_UNSURE or (r1 or 0) & ROM1_UNSURE:      # (a missing word is a doubt already)
        verdict = "UNKNOWN: a fuse bit the RM reserves or leaves undefined is blown (%s)" % ", ".join(
            ["ROM0 bit %d" % b for b in bits((r0 or 0) & ROM0_UNSURE)] + ["ROM1 bit %d" % b for b in bits((r1 or 0) & ROM1_UNSURE)])
    else:
        verdict = "PASS"
    if verdict.startswith("UNKNOWN"): verdict += " (counts as FAIL: step F)"
    return out, verdict

# ---- information only (no gate item, never a verdict): the clocks and the kernel's settings --------------------------
# The six CLKCTRL registers the logger reads into regs.txt (rr: one regutil read each), read as strictly as G2's words.
# Addresses: IMX23RM Rev. 1 Table B-1. Fields: its ch. 4 (PLLCTRL0 Table 4-3, CPU 4-7, HBUS 4-9, EMI 4-23, FRAC 4-31,
# CLKSEQ 4-35; 4.2.3, 4.3), each read the same way by a second source: Linux 2.6.31 (mach-stmp378x regs-clkctrl.h,
# plat-stmp3xxx/clock.c), mainline drivers/clk/mxs/clk-imx23.c, Rockbox's imx233 clkctrl code and headers, or the
# stock 6.10 kernel's own clock code. The RM's operating states (Tables 2-12, 2-13: 454.74, 392.73, 360.00, 261.82,
# 64.00 and 24.00 MHz) come out of:
#   clk_p   = ref_cpu / DIV_CPU, ref_cpu = PLL 480 MHz x 18 / CPUFRAC; bypassed (CLKSEQ BYPASS_CPU 1): 24 MHz / DIV_XTAL
#   clk_h   = clk_p / DIV, or clk_p x DIV / 32 with DIV_FRAC_EN (4.2.3.1); HBUS sets it only while EMI SYNC_MODE_EN is 0
#   clk_emi = ref_emi / DIV_EMI, ref_emi = PLL x 18 / EMIFRAC; bypassed (BYPASS_EMI 1): 24 MHz / EMI's DIV_XTAL
# A clock is not derived, and its line says why, where the RM leaves the value undefined or no second source settles
# it: a divider of 0 ("Do NOT divide by 0"), a PFD outside 18-35 (Table 2-14; a PFD only lowers the PLL), a gated PFD or
# crystal divider, the PLL off or at a DIV_SEL the RM calls unsupported, CPU bit 10 set (the RM: program it to 0), a
# fractional crystal divider for clk_p, synchronous EMI mode (4.2.3.2: the EMI dividers then set clk_h too).
CLK_REGS = {"CLKCTRL_PLLCTRL0": "80040000", "CLKCTRL_CPU": "80040020", "CLKCTRL_HBUS": "80040030",
            "CLKCTRL_EMI": "800400A0", "CLKCTRL_FRAC": "800400F0", "CLKCTRL_CLKSEQ": "80040110"}
NOT_HERE = "not in this report"
PLL_MHZ, XTAL_MHZ = 480, 24

def clock_regs(text):
    """{name: value, or why there is none}: CLK_REGS read from regs.txt as fuse_regs() reads G2's words: one line
    each, NAME, spaces, 'REG 0x' + its own address + ' VAL: 0x' + 8 upper-case hex digits, nothing after. No line:
    'not in this report'; a second line or any other form: 'unreadable'."""
    lines = [l.rstrip("\r") for l in (text or "").split("\n")]
    got = {}
    for name, addr in CLK_REGS.items():
        mine = [l for l in lines if re.match(r"%s\b" % name, l)]
        m = re.fullmatch(r"%s +REG 0x%s VAL: 0x([0-9A-F]{8})" % (name, addr), mine[0]) if len(mine) == 1 else None
        got[name] = (int(m.group(1), 16) if m else NOT_HERE if not mine else
                     "unreadable (on %d lines)" % len(mine) if len(mine) > 1 else "unreadable (%r)" % mine[0][:64])
    return got

def mhz(f):
    return "%.2f MHz" % f

def clock_lines(regs):
    """the section's lines for the clocks: clk_p, clk_h and clk_emi in MHz with how each was derived, or why it was
    not, then each register with the fields used. regs: clock_regs()'s dict."""
    val = lambda n: regs["CLKCTRL_" + n] if isinstance(regs.get("CLKCTRL_" + n), int) else None
    def lack(*ns):                   # the first of these registers the report cannot give, as a reason
        for n in ns:
            if val(n) is None: return "CLKCTRL_%s %s" % (n, regs.get("CLKCTRL_" + n, NOT_HERE))
    def pfd(name, lo, gate):         # ref_cpu (CPUFRAC 5:0, CLKGATECPU 7) or ref_emi (EMIFRAC 13:8, CLKGATEEMI 15)
        why = lack("PLLCTRL0", "FRAC")
        if why: return None, why
        p, f = val("PLLCTRL0"), val("FRAC")
        n = field(f, lo + 5, lo)
        if not p >> 16 & 1: return None, "the PLL is off (PLLCTRL0 POWER 0)"
        ds = field(p, 21, 20)
        if ds: return None, "PLLCTRL0 DIV_SEL %d, a test mode the RM says is not supported" % ds
        if f >> gate & 1: return None, "its fractional divider is gated off (FRAC CLKGATE%s 1)" % name[:3]
        if not 18 <= n <= 35: return None, "%s %d, outside the RM's 18-35 (Table 2-14)" % (name, n)
        return (Fraction(PLL_MHZ * 18, n), "PLL %d MHz x 18/%d (%s)" % (PLL_MHZ, n, name)), None
    cpu = hb = em = None
    why = lack("CLKSEQ", "CPU")                                       # clk_p
    if not why:
        c = val("CPU")
        if val("CLKSEQ") >> 7 & 1:
            dx = field(c, 25, 16)
            if c >> 26 & 1: why = "DIV_XTAL_FRAC_EN 1, a fractional crystal divider whose scale no two sources settle"
            elif not dx: why = "DIV_XTAL 0 (the RM: never divide by 0)"
            else: cpu = (Fraction(XTAL_MHZ, dx), "crystal %d MHz / %d (DIV_XTAL; BYPASS_CPU 1)" % (XTAL_MHZ, dx))
        else:
            ref, why = pfd("CPUFRAC", 0, 7)
            if ref:
                dc = field(c, 5, 0)
                if c >> 10 & 1: why = "CPU bit 10 is set (the RM: program it to 0)"
                elif not dc: why = "DIV_CPU 0 (the RM: never divide by 0)"
                else: cpu = (ref[0] / dc, "%s / %d (DIV_CPU)" % (ref[1], dc))
    out = ["  CPU (clk_p)      %s" % ("%s = %s" % (mhz(cpu[0]), cpu[1]) if cpu else "not derived: " + why)]
    why = "clk_p is not derived" if not cpu else lack("EMI", "HBUS")   # clk_h
    if why and why.startswith("CLKCTRL_EMI"): why += " (its SYNC_MODE_EN decides whether HBUS sets clk_h)"
    if not why:
        e, h = val("EMI"), val("HBUS")
        d, sd = field(h, 4, 0), field(h, 18, 16)
        if e >> 30 & 1: why = "EMI SYNC_MODE_EN 1: in synchronous mode the EMI dividers set clk_h (RM 4.2.3.2)"
        elif not d: why = "HBUS DIV 0 (the RM: never divide by 0)"
        elif h >> 5 & 1: hb = (cpu[0] * d / 32, "clk_p x %d/32 (HBUS DIV, DIV_FRAC_EN 1: fractional)" % d)
        else: hb = (cpu[0] / d, "clk_p / %d (HBUS DIV)" % d)
        if hb and h >> 20 & 1:
            hb = (hb[0], hb[1] + ("; AUTO_SLOW_MODE 1: down to %s (/%d, SLOW_DIV %d) until a fast-mode event"
                                  % (mhz(hb[0] / 2 ** sd), 2 ** sd, sd) if sd <= 5 else
                                  "; AUTO_SLOW_MODE 1, SLOW_DIV %d: undefined by the RM" % sd))
    out.append("  AHB (clk_h)      %s" % ("%s = %s" % (mhz(hb[0]), hb[1]) if hb else "not derived: " + why))
    why = lack("EMI", "CLKSEQ")                                       # clk_emi
    if not why:
        e = val("EMI")
        if e >> 30 & 1: why = "SYNC_MODE_EN 1: synchronous mode, whose EMI clock this checker does not derive"
        elif val("CLKSEQ") >> 6 & 1:
            dx = field(e, 11, 8)
            if e >> 31 & 1: why = "its crystal divider is gated off (EMI CLKGATE 1)"
            elif not dx: why = "EMI DIV_XTAL 0 (the RM: never divide by 0)"
            else: em = (Fraction(XTAL_MHZ, dx), "crystal %d MHz / %d (EMI DIV_XTAL; BYPASS_EMI 1)" % (XTAL_MHZ, dx))
        else:
            ref, why = pfd("EMIFRAC", 8, 15)
            if ref:
                de = field(e, 5, 0)
                if not de: why = "DIV_EMI 0 (the RM: never divide by 0)"
                else: em = (ref[0] / de, "%s / %d (DIV_EMI)" % (ref[1], de))
    out.append("  EMI (clk_emi)    %s" % ("%s = %s" % (mhz(em[0]), em[1]) if em else "not derived: " + why))
    for n, f in (("PLLCTRL0", lambda v: "POWER %d, DIV_SEL %d" % (v >> 16 & 1, field(v, 21, 20))),
                 ("CLKSEQ", lambda v: "BYPASS_CPU %d, BYPASS_EMI %d" % (v >> 7 & 1, v >> 6 & 1)),
                 ("FRAC", lambda v: "CPUFRAC %d, CLKGATECPU %d; EMIFRAC %d, CLKGATEEMI %d" % (
                     field(v, 5, 0), v >> 7 & 1, field(v, 13, 8), v >> 15 & 1)),
                 ("CPU", lambda v: "DIV_CPU %d, bit 10 %d; DIV_XTAL %d, DIV_XTAL_FRAC_EN %d" % (
                     field(v, 5, 0), v >> 10 & 1, field(v, 25, 16), v >> 26 & 1)),
                 ("HBUS", lambda v: "DIV %d, DIV_FRAC_EN %d; AUTO_SLOW_MODE %d, SLOW_DIV %d" % (
                     field(v, 4, 0), v >> 5 & 1, v >> 20 & 1, field(v, 18, 16))),
                 ("EMI", lambda v: "DIV_EMI %d; DIV_XTAL %d, CLKGATE %d; SYNC_MODE_EN %d" % (
                     field(v, 5, 0), field(v, 11, 8), v >> 31 & 1, v >> 30 & 1))):
        v = val(n)
        out.append("  %-16s %s" % ("CLKCTRL_" + n, "0x%08x: %s" % (v, f(v)) if v is not None else regs["CLKCTRL_" + n]))
    return out

# kparams.txt: '<path> <value>' or '<path> missing' a line for these, then '== /proc/timer_list' and that file's
# .resolution and event_handler lines. The cpufreq values are in kHz (2.6.31's Documentation/cpu-freq/user-guide.txt).
# Not cpuinfo_cur_freq: on 2.6.31 its read runs the kernel's rate check (Sander dropped it on 2026-11-13). Nor
# dirty_writeback_centisecs: on 2.6.31 each read of it re-arms the kernel's periodic write-back timer (Sander dropped it
# on 2026-11-13, at the ninth review's triage).
KPARAMS = (("cpufreq", "/sys/devices/system/cpu/cpu0/cpufreq/",
            ("scaling_cur_freq", "scaling_governor", "scaling_available_frequencies")),
           ("write-back", "/proc/sys/vm/", ("dirty_ratio", "dirty_background_ratio", "dirty_expire_centisecs")),
           ("scheduler", "/proc/sys/kernel/",
            ("sched_latency_ns", "sched_min_granularity_ns", "sched_wakeup_granularity_ns", "sched_compat_yield",
             "sched_child_runs_first", "sched_rt_runtime_us", "sched_rt_period_us")))
KP_FORM = {"scaling_governor": r"[A-Za-z0-9_]+", "scaling_available_frequencies": r"[0-9]+(?: [0-9]+)*"}
KP_KHZ = ("scaling_cur_freq", "scaling_available_frequencies")

def kparams_lines(text):
    """the section's lines for kparams.txt: each setting as the unit gave it ('missing': the logger could not read it
    there; 'not in this report': no line for it; 'unreadable': a second line or a value in another form), and whether
    high-resolution timers are active. In 2.6.31, hrtimer_switch_to_hres() sets every clock base's .resolution to
    1 nsecs and the tick device's event_handler to hrtimer_interrupt; without it .resolution is a tick (10000000 nsecs
    at HZ=100). Both of those in every line: active; neither in any: not active; anything else: unclear."""
    lines = [l.rstrip() for l in text.split("\n")]
    cut = lines.index("== /proc/timer_list") if "== /proc/timer_list" in lines else None
    head, tl = (lines, None) if cut is None else (lines[:cut], lines[cut + 1:])
    def value(n, mine):
        if not mine: return NOT_HERE
        if len(mine) > 1: return "unreadable (on %d lines)" % len(mine)
        if mine[0] == "missing": return "missing"
        if re.fullmatch(KP_FORM.get(n, r"-?[0-9]+"), mine[0]): return mine[0] + (" kHz" if n in KP_KHZ else "")
        return "unreadable (%r)" % mine[0][:40]
    out = []
    for group, base, names in KPARAMS:
        out.append("  %-16s %s" % (group, ", ".join("%s %s" % (n, value(n, [l[len(base + n):].strip() for l in head
                   if l == base + n or l.startswith(base + n + " ")])) for n in names)))
    if "/proc/timer_list missing" in lines:
        t = "/proc/timer_list missing"
    elif tl is None:
        t = NOT_HERE + " (no '== /proc/timer_list' line)"
    else:
        res = [re.fullmatch(r"\s*\.resolution:\s*([0-9]+) nsecs", l) for l in tl if ".resolution:" in l]
        evh = [re.fullmatch(r"\s*event_handler:\s*(\S+)", l) for l in tl if "event_handler:" in l]
        if not res or not evh: t = "unreadable (no .resolution or no event_handler line after '== /proc/timer_list')"
        elif not all(res + evh): t = "unreadable (a .resolution or event_handler line in another form)"
        else:
            r, h = [int(m.group(1)) for m in res], [m.group(1) for m in evh]
            t = ("high-resolution timers active" if set(r) == {1} and set(h) == {"hrtimer_interrupt"} else
                 "high-resolution timers not active" if 1 not in r and "hrtimer_interrupt" not in h else "unclear") + \
                " (.resolution %s nsecs; event_handler %s)" % (", ".join(map(str, r)), ", ".join(h))
    out.append("  %-16s %s" % ("timers", t))
    return out

def rd(d, f):
    p = os.path.join(d, f)
    return open(p, errors="replace").read() if os.path.exists(p) else None

def md5(p):
    h = hashlib.md5()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
    return h.hexdigest()

def sb_verdict(buf):
    """(ok, text) by the ROM's rules on an SB image that may carry trailing bytes"""
    if len(buf) < 0x60 or buf[20:24] != b"STMP":
        return False, "no SB header (no 'STMP')"
    size = struct.unpack_from("<I", buf, 0x1C)[0] * 16          # image_size in blocks @0x1C
    if size > len(buf):
        return False, "header says %d B, only %d B present" % (size, len(buf))
    try:
        p = ["%s%s" % (n, " [%s]" % det if det else "") for n, ok, det in P.validate(bytes(buf[:size])) if not ok]
    except Exception as e:
        return False, "unreadable: %s" % e
    ts = struct.unpack_from("<Q", buf, 0x38)[0]                 # microseconds since 2000-01-01 @0x38
    import datetime
    when = datetime.datetime(2000, 1, 1) + datetime.timedelta(microseconds=ts)
    return (not p), ("valid by the ROM's rules" if not p else "INVALID: %s" % "; ".join(p)) + \
        " (%d B, header timestamp %s, sha256 %s)" % (size, when.strftime("%Y-%m-%d %H:%M:%S"), hashlib.sha256(buf[:size]).hexdigest()[:16])

def sb_image(buf):
    """the SB image's own bytes (image_size blocks), without whatever follows it in a partition read"""
    if len(buf) < 0x20 or buf[20:24] != b"STMP": return bytes(buf)
    return bytes(buf[:struct.unpack_from("<I", buf, 0x1C)[0] * 16])

def fw_version(buf):
    """best effort: the version string the stock app shows ('Current version: %s'), from the image's own cdmp_next"""
    try:
        size = struct.unpack_from("<I", buf, 0x1C)[0] * 16
        d_ = bytes(buf[:size]); body, _ = P.decrypt_section(d_, P.parse(d_))
        zoff, zlen, _ = IR.find_zload(bytearray(body))
        pay = body[zoff + 16:zoff + 16 + zlen]
        i = pay.find(b"\x1f\x8b\x08")
        while i >= 0:
            try:
                d = zlib.decompressobj(31); cpio = d.decompress(pay[i:i + 9000000]); break
            except Exception:
                i = pay.find(b"\x1f\x8b\x08", i + 1)
        if i < 0: return None
        j = cpio.find(b"usr/bin/cdmp_next\0")
        if j < 0: return None
        hdr = cpio[j - 110:j]; size_ = int(hdr[54:62], 16); nlen = int(hdr[94:102], 16)
        start = (j - 110 + 110 + nlen + 3) & ~3
        app = cpio[start:start + size_]
        k = app.find(b"Current version: %s")
        cands = [c for c in re.findall(rb"\x00([1-9]\d?\.\d{2})\x00", app)]       # "6.10"; not "0.08"-style strings
        return cands[0].decode() if len(cands) == 1 else (",".join(c.decode() for c in cands[:4]) if cands else None)
    except Exception:
        return None

def main():
    a = sys.argv[1:]
    if not a: print(__doc__); return 2
    d = a[0]; stock = None
    if "--stock" in a: stock = open(a[a.index("--stock") + 1], "rb").read()
    out = []; gates = {}
    def say(s=""): out.append(s)
    say("report: %s" % d)
    if stock is not None and hashlib.sha256(stock).hexdigest() != IR.STOCK_SHA256:
        say("  WARNING: --stock is not Gemini's 6.10 file (sha256 %s): the '== stock' comparisons below mean nothing" % hashlib.sha256(stock).hexdigest()[:16])
    rep = rd(d, "report.txt") or ""
    say("  %s" % ("DONE.txt present: the report ran to the end" if rd(d, "DONE.txt") else "NO DONE.txt: the report was cut short (stick pulled, EJECT pressed, power off too early?)"))
    for l in rep.strip().split("\n"):
        if re.search(r"\] \d .*(skipped|rc [1-9])", l): say("  note: " + l.split("] ", 1)[-1])

    # integrity
    m5 = rd(d, "md5.txt") or ""
    for h, f in re.findall(r"^([0-9a-f]{32})\s+(\S+)$", m5, re.M):
        p = os.path.join(d, f)
        say("  md5 %-14s %s" % (f, "matches the unit's" if os.path.exists(p) and md5(p) == h else "DIFFERS from the unit's (stick transfer damaged?)"))
    clk, kp = clock_regs(rd(d, "regs.txt")), rd(d, "kparams.txt")       # information only (its section is before GATE)
    no_info = kp is None and all(v == NOT_HERE for v in clk.values())
    if no_info:                         # one line, so a report from before them reads as it did
        say("  clocks and kernel settings (information only, no gate item): %s (no CLKCTRL register in regs.txt, no "
            "kparams.txt)" % NOT_HERE)

    # registers
    regs = dict((n, int(v, 16)) for n, v in re.findall(r"^(\w+)\s+REG 0x[0-9A-F]+ VAL: 0x([0-9A-F]+)", rd(d, "regs.txt") or "", re.M))
    say(); say("unit and boot bits")
    if "RTC_PERSISTENT3" in regs:
        t = regs["RTC_PERSISTENT3"] & 0x1F
        nm = UNIT.get(t, ("?", "unknown"))
        say("  unit type 0x%02x = %s (driver) = %s" % (t, nm[0], nm[1]))
    dm = rd(d, "dmesg.txt") or ""
    m = re.search(r"unit_type = (\w+)", dm)
    if m: say("  dmesg: unit_type = %s" % m.group(1))
    if "RTC_PERSISTENT1" in regs:
        v = regs["RTC_PERSISTENT1"]
        say("  RTC_PERSISTENT1 = 0x%08x: %s" % (v, "no bit set (normal: copy #0 boots)" if not v else
            "; ".join("bit %d %s" % (b, PERSIST1.get(b, "undocumented for the i.MX23 ROM")) for b in bits(v)[::-1])))
        if v & 3: say("  <-- the ROM is set to boot copy #1 or recovery mode: look into this before anything else")
        gates["boot bits"] = "PASS" if not v else "ALERT: PERSISTENT1 = 0x%08x (any set bit stops the gate)" % v
    else:
        gates["boot bits"] = "NO DATA"
    for r in ("POWER_STS", "RTC_PERSISTENT0"):
        if r in regs: say("  %-15s 0x%08x" % (r, regs[r]))
    say(); say("fuses (OCOTP, decoded by IMX23RM Rev. 1 ch. 35 Tables 35-4..35-6 and ch. 7 Tables 7-54..7-58)")
    flines, gates["G2 recovery not fused off"] = fuse_decode(*fuse_regs(rd(d, "regs.txt")))
    for l in flines: say(l)

    # boot structures (kobs-ng dump -v). kobs-ng numbers the two copies of each structure 0 and 1 ("Valid LDLB0/1"),
    # but its warnings say 1 and 2. With NAND_SECONDARY_BOOT set the ROM reads the second LDLB and DBBT (RM Fig. 35-3,
    # 35-9), which kobs-ng's own reads don't use: so G1 wants both copies of each found and no warning that they differ.
    kd = rd(d, "kobs_dump.txt") or ""
    say(); say("boot structures (kobs-ng dump -v)")
    for l in kd.split("\n"):
        if re.search(r"Valid (NCB|LDLB|DBBT)|not found|neither|differ|!=|ERROR|multichip|Firmware: image", l): say("  " + l.strip())
    fw = {int(n): (int(at, 16), int(sz, 16), int(av, 16)) for n, at, sz, av in
          re.findall(r"Firmware: image #([0-9]) @ 0x([0-9a-f]+) size 0x([0-9a-f]+) - available 0x([0-9a-f]+)", kd)}
    bad = sorted(set(int(x, 16) for x in re.findall(r"bad block @ 0x([0-9a-f]+)", kd)))
    mtdt = rd(d, "mtd.txt") or ""
    m = re.search(r"^mtd0:\s+([0-9a-f]+)\s+([0-9a-f]+)\s+(.*)$", mtdt, re.M)
    erase = int(m.group(2), 16) if m else 0x20000
    mtd0_size = int(m.group(1), 16) if m else None
    if m: say("  mtd0: %d MiB, erase block %d KiB, %s" % (mtd0_size >> 20, erase >> 10, m.group(3)))
    # unequal available sizes: what keeps the layout from being G1's factory one ([] when it is). G3 needs it too: in
    # that layout copy #1's area ends at the 40 MiB it was laid out in, not where kobs-ng's "available" runs out
    miss = factory_misses(kd, fw, mtd0_size) if 0 in fw and 1 in fw and fw[0][2] != fw[1][2] else None
    def region(b):
        for c, (at, sz, av) in sorted(fw.items()):
            if at <= b < (FACTORY_AREA if c == 1 and miss == [] else at + av): return "copy #%d's area" % c
        return "outside both copies"
    say("  bad blocks in mtd0: %s" % (", ".join("0x%x (%s)" % (b, region(b)) for b in bad) if bad else "none listed"))
    foreign = re.search(r"another kobs-ng", rep)        # the logger saw a kobs-ng that wasn't its own: an update ran
    if foreign: say("  the report logged a kobs-ng that wasn't the logger's (the stock updater?): its NAND reads are suspect")
    struct, odd = [], []                 # odd: what one kobs-ng dump -v never prints (G1 doubts too)
    for st in ("NCB", "LDLB", "DBBT"):   # kobs-ng's copies of each are 0 and 1, and no other
        got = set(re.findall(r"Valid %s([0-9]+)\b" % st, kd))
        if got < {"0", "1"}: struct.append("%s: %d of its 2 copies found" % (st, len(got)))
        elif got != {"0", "1"}: odd.append("%s: copies %s found: kobs-ng numbers them 0 and 1" % (st, ", ".join(sorted(got))))
    struct += ["kobs-ng warns: %s" % w for w in re.findall(r"warning (\w+ != \w+)", kd)]
    if re.search(r"ERROR", kd): struct.append("kobs-ng printed an ERROR")
    # one kobs-ng dump -v (mtd_load_all_boot_structures @0xe174, mtd_dump_structure @0xc4bc) says of each structure copy
    # once that it was found ("Valid") or that it was not, and lists firmware copies #0 and #1 once each, every copy
    # number in 0-9 (%d, or the literal "#0" and "#1"), so copy numbers are read in 0-9 only; fw keeps a copy's last line
    seen = re.findall(r"Valid (?:NCB|LDLB|DBBT)[0-9]\b|Firmware: image #[0-9]\b", kd)
    again = ['"%s" %d times' % (x, seen.count(x)) for x in sorted(set(seen)) if seen.count(x) > 1]
    if again: odd.append("kobs_dump.txt lists %s: one kobs-ng dump -v lists each once" % ", ".join(again))
    both = sorted(set(re.findall(r"Valid ((?:NCB|LDLB|DBBT)[0-9])\b", kd)) &
                  set(re.findall(r"((?:NCB|LDLB|DBBT)[0-9]) not found", kd)))
    if both: odd.append('kobs_dump.txt has both a "Valid" and a "not found" line for %s: one kobs-ng dump -v prints one or '
                        'the other' % ", ".join(both))
    other = sorted(set(re.findall(r"Firmware: image #([0-9]+)\b", kd)) - {"0", "1"}, key=int)
    if other: odd.append("kobs_dump.txt lists firmware copy %s: one kobs-ng dump -v lists #0 and #1 only" %
                         ", ".join("#" + n for n in other))
    alien = sorted(set(re.findall(r"(?:NCB|LDLB|DBBT|Firmware: image #)[0-9]*(?![0-9])\d", kd)))
    if alien: odd.append("kobs_dump.txt numbers a copy with a digit other than 0-9 (%s): kobs-ng prints only 0-9" %
                         ", ".join(map(ascii, alien)))
    struct += odd
    if not kd:
        gates["G3 no unexpected bad blocks in the boot area"] = "NO DATA"
    elif 0 not in fw or 1 not in fw:
        gates["G3 no unexpected bad blocks in the boot area"] = "UNKNOWN: the dump lists no firmware copies (did kobs-ng dump fail?) (counts as FAIL)"
    elif foreign:
        gates["G3 no unexpected bad blocks in the boot area"] = "UNKNOWN: another kobs-ng ran during the report: take a new one (counts as FAIL)"
    else:
        gates["G3 no unexpected bad blocks in the boot area"] = "PASS" if not bad else "CHECK: %d listed (%s)" % (
            len(bad), ", ".join(sorted(set(region(b) for b in bad))))

    # firmware copies, and G1: copy #1, as far as a report can show it
    say(); say("firmware copies")
    md5s = {f: h for h, f in re.findall(r"^([0-9a-f]{32})\s+(\S+)$", m5, re.M)}
    def intact(f):
        p = os.path.join(d, f)
        return f in md5s and os.path.exists(p) and md5(p) == md5s[f]
    ev = {}                                              # copy -> {"extract"|"cut": (valid, sb bytes)}
    refused = {}
    for c in (1, 0):
        t = rd(d, "fw_copy%d.txt" % c) or ""
        unit_ok = "is a valid bootstream" in t
        ue = re.search(r"^(ERROR.*|Unable.*|mtd: .*ERROR.*|.*invalid bootstream.*)$", t, re.M)
        if ue and not unit_ok: refused[c] = ue.group(1)
        p = os.path.join(d, "fw_copy%d.sb" % c)
        if os.path.exists(p):
            buf = open(p, "rb").read(); ok, txt = sb_verdict(buf)
            ver = fw_version(buf) if ok else None
            same = stock is not None and buf[:len(stock)] == stock
            say("  copy #%d (kobs-ng extract): unit says %s; here: %s%s%s%s" % (c, "VALID" if unit_ok else "NOT valid", txt,
                ", version %s" % ver if ver else "", ", == the stock 6.10 file" if same else "",
                "" if intact("fw_copy%d.sb" % c) else "; md5 missing or not the unit's: not used"))
            if intact("fw_copy%d.sb" % c): ev.setdefault(c, {})["extract"] = (ok and unit_ok, sb_image(buf))
        elif t or re.search(r"extract #%d skipped" % c, rep):
            mm = re.search(r"extract #%d skipped: (.*)" % c, rep)
            say("  copy #%d (kobs-ng extract): not extracted%s%s" % (c, ": " + mm.group(1) if mm else "",
                "; the unit's kobs-ng said: " + refused[c] if c in refused else ""))
    dump = os.path.join(d, "mtd0_boot.bin")
    if os.path.exists(dump) and fw:
        raw = open(dump, "rb").read()
        whole = intact("mtd0_boot.bin")
        for c in (1, 0):
            if c not in fw: continue
            at, sz, avail = fw[c]
            out_ = bytearray(); off = at; left = sz
            while left > 0 and off < len(raw):
                if (off // erase) * erase in bad:
                    off = (off // erase + 1) * erase; continue          # kobs-ng extract skips a bad block like this
                n = min(512, left); out_ += raw[off:off + n]; off += n; left -= n
            ok, txt = sb_verdict(bytes(out_))
            ver = fw_version(bytes(out_)) if ok else None
            same = stock is not None and bytes(out_[:len(stock)]) == stock
            say("  copy #%d (cut from mtd0_boot.bin @0x%x, %d KiB, %d KiB available): %s%s%s%s" % (
                c, at, sz >> 10, avail >> 10, txt, ", version %s" % ver if ver else "", ", == the stock 6.10 file" if same else "",
                "" if whole else "; mtd0_boot.bin's md5 missing or not the unit's: not used"))
            if whole: ev.setdefault(c, {})["cut"] = (ok, sb_image(bytes(out_)))
    doubt = list(struct)
    if foreign: doubt.append("another kobs-ng ran during the report")
    if 0 in fw and 1 in fw:
        (a0, s0, v0), (a1, s1, v1) = fw[0], fw[1]
        if a1 < a0 + s0 and a0 < a1 + s1: doubt.append("copies #0 and #1 overlap: there is no second copy")
        if mtd0_size and a1 + s1 > mtd0_size: doubt.append("copy #1 runs past the end of mtd0")
        if v0 != v1:
            if miss:
                say("  layout: not the factory layout G1 accepts with unequal available sizes: %s" % "; ".join(miss))
                doubt.append("the two copies' available sizes differ (%d, %d KiB): copy #1 was laid out for another partition size" % (v0 >> 10, v1 >> 10))
            elif odd:
                say("  layout: none G1 accepts: one kobs-ng dump -v never prints this kobs_dump.txt (G1 says why), though "
                    "copy #0 @0x%x and copy #1 @0x%x, as read, are the factory layout's places" % (a0, a1))
            else:
                say("  layout: exactly the factory layout G1 accepts with unequal available sizes (Sander's decision, "
                    "2026-11-07): copy #0 @0x%x and copy #1 @0x%x, kobs-ng's places for a 40 MiB boot area; NCB, LDLB and "
                    "DBBT @0x0/0x80000, 0x100000/0x180000, 0x200000/0x280000. The sizes differ (%d, %d KiB) because kobs-ng "
                    "counts copy #1's to the end of this %d MiB mtd0, while copy #1 sits at its place for a 40 MiB "
                    "boot area: 6.10's updater, the only one analysed, rewrites copy #0 and the LDLB only (kobs-ng "
                    "update -0); 6.6's, which flashed the first unit, never was" % (a0, a1, v0 >> 10, v1 >> 10, mtd0_size >> 20))
    else:   # kobs-ng dump -v prints the two firmware lines last, so a dump cut short lacks them: no extent above was checked
        doubt.append("the dump lists no firmware copy %s: the copies' extents can't be checked" % " or ".join(
            "#%d" % c for c in (0, 1) if c not in fw))
    e1, c1 = ev.get(1, {}).get("extract"), ev.get(1, {}).get("cut")
    if os.path.exists(os.path.join(d, "fw_copy1.sb")) and not e1: doubt.append("fw_copy1.sb can't be used (md5)")
    if os.path.exists(dump) and fw and not c1: doubt.append("mtd0_boot.bin can't be used (md5)")
    if e1 and c1 and e1[1] != c1[1]: doubt.append("the unit's extract and the cut from mtd0_boot.bin differ")
    if c1 and not e1 and not re.search(r"extract #1 skipped", rep): doubt.append("no usable fw_copy1.sb, and the report logs no reason")
    if 1 in refused or (e1 and not e1[0]) or (c1 and not c1[0]):
        g1 = "FAIL" + (": the unit's kobs-ng refused copy #1" if 1 in refused else ": copy #1 breaks the ROM's rules")
    elif not (e1 or c1):
        g1 = "UNKNOWN: " + "; ".join(doubt) if doubt else "NO DATA"
    elif doubt:
        g1 = "UNKNOWN: " + "; ".join(doubt)
    else:
        g1 = "PASS"
    if g1.startswith("UNKNOWN"): g1 += " (counts as FAIL)"
    gates["G1 copy #1 is a valid boot stream"] = g1
    if g1 == "PASS":
        same1 = stock is not None and (e1 or c1)[1][:len(stock)] == stock and len((e1 or c1)[1]) == len(stock)
        say("  copy #1 %s" % ("is the stock 6.10 file, which this chip has booted as copy #0: its key slot matches the chip"
            if same1 else "is not the stock 6.10 file: it was checked with the zero key only; whether it opens with this "
            "chip's key, and what it does when it boots, are for step G's own procedure (SAFETY §4)"))

    # memory
    say(); say("memory")
    mem = rd(d, "mem.txt") or ""
    mi = dict((k, int(v)) for k, v in re.findall(r"^(\w+(?:\(\w+\))?):\s+(\d+) kB", mem, re.M))
    for k in ("MemTotal", "MemFree", "Buffers", "Cached", "Active(file)", "Inactive(file)", "Unevictable", "Mapped", "Slab"):
        if k in mi: say("  %-15s %7d kB" % (k, mi[k]))
    for k in ("VmPeak", "VmSize", "VmHWM", "VmRSS", "VmData"):
        m = re.search(r"^%s:\s+(\d+) kB" % k, mem, re.M)
        if m: say("  cdmp_next %-6s %7s kB" % (k, m.group(1)))
    gates["G4 memory headroom measured"] = "SEE NUMBERS" if mi else "NO DATA"

    # probe + checker
    say(); say("pre-flight")
    pr = rd(d, "probe.txt") or ""
    m = re.search(r"mdj_probe done: (\d+) fail, (\d+) warn", pr)
    for l in pr.split("\n"):
        if l.startswith("PROBE") and ("FAIL" in l or "WARN" in l): say("  " + l.strip())
    syn = rd(d, "checker_syntax.txt") or ""; dr = rd(d, "checker_dryrun.txt") or ""
    syn_ok = re.search(r"(?m)^SYNTAX OK \(", syn) is not None             # anchored: "WRAPPER SYNTAX OK" contains it
    wsyn_ok = re.search(r"(?m)^WRAPPER SYNTAX OK \(", syn) is not None
    ok5 = bool(m) and m.group(1) == "0" and syn_ok and wsyn_ok and "DRY RUN end (rc 0)" in dr \
        and "254 is cdmp_drv" in dr and "applets: every command" in dr
    say("  probe: %s; checker: %s; wrapper: %s; dry run: %s; 254 cdmp_drv: %s; applets: %s" % (
        "%s fail, %s warn" % m.groups() if m else "NO OUTPUT", "OK" if syn_ok else "FAIL", "OK" if wsyn_ok else "FAIL",
        "ends rc 0" if "DRY RUN end (rc 0)" in dr else "DID NOT END", "yes" if "254 is cdmp_drv" in dr else "NO", "all on PATH" if "applets: every command" in dr else "MISSING"))
    say("  (\"player (baked): MISSING\" in the dry run is expected on the instrument image: it carries no player)")
    gates["G5 probe and dry run clean"] = "PASS" if ok5 else "FAIL" if (pr or dr) else "NO DATA"

    # kernel messages our reads caused
    d0, d1 = rd(d, "dmesg.txt") or "", rd(d, "dmesg_end.txt") or ""
    new = [l for l in d1.split("\n") if l and l not in set(d0.split("\n"))]
    if new:
        say(); say("kernel messages during the report: %d new lines (ECC on the raw-written NCB pages is expected), e.g.:" % len(new))
        for l in new[:8]: say("  " + l)

    # the clocks and the kernel's settings: information only, after every gate item's section and never part of one
    if not no_info:
        say(); say("clocks and kernel settings (information only: no gate item, never a verdict)")
        for l in clock_lines(clk) if any(v != NOT_HERE for v in clk.values()) else \
                ["  %-16s %s (no CLKCTRL register in regs.txt)" % ("clocks", NOT_HERE)]: say(l)
        for l in kparams_lines(kp) if kp is not None else ["  %-16s %s" % ("kparams.txt", NOT_HERE)]: say(l)

    say(); say("GATE (SAFETY §4 step 3: every item must PASS; G4 is numbers to read)")
    for k in sorted(gates, key=lambda k: (k != "boot bits", k)): say("  %-46s %s" % (k, gates[k]))
    print("\n".join(out))
    return 0

if __name__ == "__main__":
    sys.exit(main())
