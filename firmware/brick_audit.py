#!/usr/bin/env python3
"""brick_audit.py — docs/SAFETY.md rules C1-C5 and D1, checked on the text of everything that can run on the unit.

Scope: player/src (the player, libmad and dr_flac included), player/onbox (the other binaries baked into images),
player/boot (the checker and its wrapper), firmware/instrument/mdj_logger.sh (the instrumentation logger).

  R1  no NAND or memory device: /dev/mtd*, /dev/mtdblock*, /dev/ubi*, /dev/mem, /dev/kmem as a path, as a name in a C
      string ("mtd0", "mtdblock", "mem", pieced together or not), as a shell word (mtd0, ubi0), as a filesystem type or
      source (ubifs, jffs2, yaffs, ubi0:...), as a device number (mknod/makedev with major 31 or 90), or through the
      stock app's mounted settings UBIFS (/mnt/settings, /mnt/ubifs: a file written there is written to mtd1); nor the
      stock kernel's mxs_viim, whose mmap maps its register pages (DIGCTL, OCOTP: the fuses), by path or name
      (/dev/mxs_viim, its alias /dev/mxc_mem) or number (makedev(10, 63), a char node 10:63 by mknod; Addendum 74).
      The numbers are read as the code that makes the node reads them (the device numbers, below; since Fable's second
      opinion on A59, its F1): makedev's arguments in any C spelling (c_int: hex, binary, octal or decimal, any
      suffix, as R9 reads 252), and a mknod command's (a shell script's line, or a C string) as the box's BusyBox mknod
      reads them: TYPE b, c or u (u makes a char node too), MAJOR and MINOR in decimal with any leading zeros. As plainly
      written: a number from a variable, an expansion, arithmetic or a quoted word is not seen                (C1, C3, C4)
  R2  no flash or UBI tool: every mtd-utils and UBI tool the stock rootfs ships (flash_erase(all), flashcp, nandwrite,
      nandtest, ubiformat, ubiattach, ubimkvol, ubiupdatevol, pfiflash, ubimirror, ftl_format, rfdformat, recv_image,
      mkfs.jffs2, pddcustomize ...), mtd_debug, and Gemini's /create_ubi.sh (it erases mtd1 when its mount fails, which
      it always does). `--stockroot DIR` checks that the list covers every such tool in the stock rootfs, found by name
      and by content (any file naming an MTD or UBI device)                                              (C1)
  R3  no kobs-ng and no regutil (any first argument kobs-ng doesn't know reaches init_main; two regutil arguments are
      a write), and not Gemini's one-letter script /usr/bin/u (kobs-ng -d -v FILE: init_main)            (C1, C3)
      Pinned exceptions, whole lines: the logger's (below), and the checker's `updating()`, which asks pidof whether a
      stock update runs before every kill of the takeover (Addendum 58: a kill between FB00 1 and FB00 0 leaves
      NAND_SECONDARY_BOOT set). Anything else on that line, or kobs-ng on any other line, is flagged. Those lines trust
      that pidof, [ and the rest are the box's own: no shell script here may define a function or an alias named after
      a stock BusyBox applet, an ash builtin or a stock binary (a `pidof() { "$1" init; }` would turn the pinned guard
      into `kobs-ng init`), and none defines an alias at all. None runs text this audit sees only as data (eval,
      trap, source, the `.` command: a definition in it would pass unseen) or sets PATH (a pidof found elsewhere is
      not the box's own); only the add-on block and the logger set PATH, to exactly /bin:/sbin:/usr/bin:/usr/sbin
  R4  no reboot/poweroff/halt (by name or path, in shell or in a C string, the reboot syscall), no signal to init or
      to every process (kill [-s SIG] 1 / -1, killall or pkill of init, killall5), no sysrq             (D3)
  R5  ioctls: no number of the keyb driver's range (0x4004xxxx, in hex with any case or leading zeros, or in decimal)
      outside the #define block in mdj_lights.h, no _IO*() macro, no computed MDJ_IOCTL_ number, no ioctl through
      syscall(); every ioctl() call names its request as one of the known constants (ALSA PCM, framebuffer, tty,
      network), except the two wrappers' own lines (mdj_out_ioctl, whose run-time allowlist refuses anything but the
      four audio ioctls, and mdj_jog_query_unit); only the five allowed MDJ_IOCTL_ names are used       (C2, C5)
  R6  no ROM-persistent, fuse or power register address (RTC 0x8005C..., OCOTP 0x8002C..., POWER 0x80044..., any
      case) or HW_RTC_/HW_OCOTP_/HW_POWER_ name, and nothing of the stock kernel's fuse interface: /sys/uid/otp/id
      (writing "word:value" there blows fuses), its unique_id.unlock and otp.otp_full parameters (Addendum 48)  (C2, C4)
  R7  no `dd ... of=`; no write into /proc or /sys: in shell, a redirection, tee, cp/mv/ln/install or dd into a
      /proc,/sys path or into a variable that holds one; in C, every /proc or /sys path literal must be one of the
      reviewed read-only ones of its file (READ_ONLY_PROC_SYS), and none on a line that opens for writing (C1)
  R9  the panel driver's own buffer (Addendum 74, SAFETY D8; Sander's decision of 2026-11-16, DECISIONS Q97): device3_mmap maps
      physical memory from the start of the driver's 0x40000-byte buffer for whatever length is asked, unchecked and
      whatever the offset; about 1 GB on it reaches the SoC's registers (the fuses, the NAND controllers, the RTC's
      persistent bits). So its one use is pinned line by line in player/src/common/mdj_fb.h (FBUF_* below), each pinned line
      exactly once: the path "/dev/fbuf" only in the one open line (in C no string with "fbuf" in it elsewhere, joined
      literals included; in the shell scripts no /dev/fbuf at all); the descriptor f->fbuf_fd only on its pinned lines
      (field, reset, open, the open's result, the device check -- the MTD/memory guard, then char 252:0 --, the flip, the
      one mmap, the two closes), so it is never copied, dup'd, passed on or mapped twice; every mmap() in the code
      anonymous (MAP_ANONYMOUS, fd -1) or one of two pinned lines: the panel driver's, with the literal length 0x3FC00 and
      offset 0, and fb0's (whose descriptor mdj_fb_open refuses when it is that driver's node); mmap never named but in a
      call (no function pointer, no macro alias); no mremap, mmap2, mmap64 or remap_file_pages; the flip's number 0x4004E800 only in its #define in mdj_fb.h (R5 flags it anywhere else,
      mdj_lights.h's keyb block included: never in the keyb allowlist nor in mdj_out_ioctl), its name MDJ_FBUF_FLIP only
      there and in the pinned wrapper on that descriptor; makedev(252, ...) only in the device check, and a mknod of a char
      node with major 252 (a shell script's line or a C string, its numbers read as R1 reads them) only on mdj_checker.sh's
      one stock-parity line, pinned whole (FBUF_MKNOD: the node cdmp_next makes at its start, made at the same path before
      it; since Fable's second opinion on A59, its F2); FBIOPAN_DISPLAY only in
      the pinned pan line, which pans nothing while the driver's buffer is mapped (a pan of fb0 then would point the
      panel at fb0 behind the flips' back). Since test player 5 (FINDINGS Addendum 76 §15; Sander's decision of 2026-11-21,
      DECISIONS Q130) also the stock kernel's wait for the panel's next refresh, FBIO_WAITFORVSYNC (0x40044620), used once
      at the start to measure the refresh: its number only in the pinned assert of mdj_fb.h (R5 flags it anywhere else,
      mdj_lights.h's keyb block included), its name only there and in the pinned wrapper, which sends it on fb0's
      descriptor (f->fd, and only while fb1 is mapped: fb0 then checked to be char 29:0) with a pointer to a 0; the
      wrapper's name only there and on the one pinned line of mdj_fbuf_open that makes the measurement (at most 12 waits,
      the first answer that is not 1-10 ending it). Since test player 6e (Sander's decision of 2026-12-01, DECISIONS Q202: a
      measurement refused is made again while no track plays) also on the one pinned line of mdj_fb_refresh_pass that makes a
      retry's pass (at most 3 waits back to back, the first answer that is not 1-10 ending it). As plainly written: a number
      built by arithmetic, a path built at run time from pieces that do not name it, a descriptor reached through /proc/self/fd
      (R7 refuses /proc paths), a pinned line moved into another function or called more often, are not seen
  R8  no global sync: on 2.6.31 every sync commits each mounted UBIFS, and the stock app's settings UBIFS is often still
      mounted after a takeover, so a player sync() was a write to mtd1 (Addendum 57); a file written to the stick is
      made durable by fsync on it and its directory instead (Addendum 58). In C: sync called or used as a function
      pointer or in a macro, the syscall by name or by number 36 in any spelling (whatever follows the number, and
      over a line break), and a string that is a sync command (system("sync"), "/bin/sync" to exec, "sync" as argv[0],
      a constant such as "busybox sync" or "sh -c 'sync'" run from elsewhere). The boot scripts (player/boot/*.sh,
      mdj_addon.sh) name no sync at all: their count is pinned at zero. The logger's are B5's (static_rules.py)  (C1)
The logger is checked line by line too: the few lines that read /dev/mtd0, run kobs-ng dump/extract, define rr()
(regutil with one argument) and write drop_caches must be exactly those lines; the text of its log and echo messages
is not code (firmware/instrument/static_rules.py makes sure no message can run anything: no $( ), and `...` only for
five read-only helpers). It must also pass static_rules.py, which pins the same lines and more; this audit runs it.

Comments are ignored; string literals are not (a path in a string is what a program opens; adjacent literals are also
checked joined). Fails closed: a missing scope file is a failure. `--selftest` plants violations (both independent
reviews' sets included) in copies of the tree and requires each to be caught by its rule; the clean tree must pass. Most
plants are text appended to a file; R9's pinned lines are also edited in place (REPLACE_PLANTS: each edit must apply
exactly once to the clean tree, or the selftest fails).

usage: brick_audit.py [ROOT]    brick_audit.py --selftest [ROOT]    brick_audit.py --stockroot DIR
"""
import bisect, functools, os, re, shutil, subprocess, sys, tempfile

REQUIRED = ["player/src/mdj_player.c", "player/src/common/mdj_lights.h", "player/onbox/mdj_netd.c", "player/onbox/mdj_probe.c",
            "player/onbox/mdj_input_test.c", "player/onbox/mdj_output_test.c", "player/boot/mdj_checker.sh",
            "player/boot/checker_wrapper.sh", "firmware/instrument/mdj_logger.sh", "firmware/addon/mdj_addon.sh"]
LOGGER = "firmware/instrument/mdj_logger.sh"
ADDON = "firmware/addon/mdj_addon.sh"   # the v3 add-on rc.local block (ships on the unit; also pinned by static_rules_addon.py)
ALLOWED_IOCTLS = {"MDJ_IOCTL_DAC_FIX", "MDJ_IOCTL_HP_POWER", "MDJ_IOCTL_HP_HOLD_GND", "MDJ_IOCTL_EXT_MUTE", "MDJ_IOCTL_UNIT_TYPE"}
NEVER_SEND = re.compile(r"0x4004(FB|EC|E7|E9|EA|DC|DD|DE|F5|F6|F7)00", re.I)
# the ioctl requests the on-unit code may name: ALSA PCM, the framebuffer, the pty of mdj_netd's shell, interface queries
IOCTL_REQUESTS = {"SNDRV_PCM_IOCTL_HW_REFINE", "SNDRV_PCM_IOCTL_HW_PARAMS", "SNDRV_PCM_IOCTL_SW_PARAMS",
                  "SNDRV_PCM_IOCTL_PREPARE", "SNDRV_PCM_IOCTL_WRITEI_FRAMES", "SNDRV_PCM_IOCTL_DRAIN",
                  # Addendum 51: the stream-pointer and stop requests of the one-period audio path (queue depth, rewind on a jump, the
                  # self-tuning's reopen) — PCM stream state only, nothing outside the ALSA device
                  "SNDRV_PCM_IOCTL_HWSYNC", "SNDRV_PCM_IOCTL_DELAY", "SNDRV_PCM_IOCTL_REWIND", "SNDRV_PCM_IOCTL_DROP",
                  "FBIOGET_VSCREENINFO", "FBIOGET_FSCREENINFO", "FBIOPAN_DISPLAY", "TIOCSWINSZ", "TIOCSCTTY",
                  "SIOCGIFADDR", "SIOCGIFCONF", "SIOCGIFBRDADDR",
                  # Addendum 53: the player brings the LINK port up and gives it a link-local address when nothing else did —
                  # interface state in the running kernel only (gone at power-off, nothing written to a file or a device)
                  "SIOCGIFHWADDR", "SIOCGIFFLAGS", "SIOCSIFFLAGS", "SIOCSIFADDR", "SIOCSIFNETMASK", "SIOCSIFBRDADDR"}
# the two keyb wrappers' ioctl lines, exactly
IOCTL_WRAPPERS = {("player/src/common/mdj_lights.h", "  return ioctl(o->keyb_fd,cmd,arg); }"),
                  ("player/src/common/mdj_jogring.h", "static inline int mdj_jog_query_unit(int keyb_fd){ if(keyb_fd<0) return -1; int r=ioctl(keyb_fd,MDJ_IOCTL_UNIT_TYPE,0); return r<0?-1:r; }")}
# every flash, NAND and UBI tool of the stock rootfs (/usr/bin), mtd_debug, Gemini's /create_ubi.sh, and uuc (the
# manufacturing tool's NAND writer that /linuxrc starts); --stockroot checks the list against the rootfs
FLASH_TOOLS = ("bin2nand flash_erase flash_eraseall flash_info flash_lock flash_otp_dump flash_otp_info flash_otp_write "
               "flash_unlock flashcp ftl_check ftl_format mkbootenv mkfs.jffs2 mkfs.ubifs mkpfi mtd_debug mtdinfo "
               "nand2bin nanddump nandtest nandwrite nftl_format nftldump pfi2bin pfiflash recv_image rfddump rfdformat "
               "serve_image sumtool ubiattach ubicrc32 ubidetach ubiformat ubigen ubimirror ubimkvol ubinfo ubinize "
               "ubirename ubirmvol ubirsvol ubiupdatevol unubi create_ubi uuc pddcustomize").split()
# files of the stock rootfs that name MTD or UBI devices without being one of the tools above: --stockroot accepts them
# only as these, each kept out by another rule
NAND_OWNERS = {"kobs-ng": "R3", "cdmp_next": "the stock app itself, started only by the stock respawn path"}
NAND_CONTENT = re.compile(rb"/dev/mtd|/dev/ubi|ubi_ctrl|ubi%d|mtd%d|flash_erase")
FLASH_RE = re.compile(r"(?<![\w.-])(" + "|".join(re.escape(t) for t in sorted(FLASH_TOOLS, key=len, reverse=True)) + r")(?![\w-])")
# R9 (Addendum 74, SAFETY D8): the panel driver's own buffer, /dev/fbuf (char 252:0, device3 of modexample.ko). Its mmap maps
# physical memory from the start of the driver's buffer for the length the caller asks, unchecked: the player's one use is
# pinned line by line in mdj_fb.h, each of these lines exactly once there (compared with its leading and trailing blanks and its
# comments taken off), and no other line may name the node, the descriptor, the flip, its number or the pan.
FB_H = "player/src/common/mdj_fb.h"
FBUF_OPEN = 'f->fbuf_fd=open("/dev/fbuf",O_RDWR|O_CLOEXEC);'                                  # the fixed path, the one open
FBUF_CHECK = ('if(mdj_fd_forbidden(f->fbuf_fd,"the panel driver\'s node")||fstat(f->fbuf_fd,&st)!=0||!S_ISCHR(st.st_mode)'
              '||st.st_rdev!=makedev(252,0)) why="its node is not char 252:0";')                 # the device guard, then char 252:0
FBUF_MMAP = "f->fb1=mmap(NULL,0x3FC00,PROT_READ|PROT_WRITE,MAP_SHARED,f->fbuf_fd,0);"           # the one mapping: literal length, offset 0
FBUF_FLIP_DEFINE = "#define MDJ_FBUF_FLIP 0x4004E800u"                                          # the flip's number
FBUF_FLIP_WRAPPER = "static inline int mdj_fbuf_flip(mdj_fb_t*f){ return ioctl(f->fbuf_fd,MDJ_FBUF_FLIP,0); }"   # the one call
FBUF_LINES = {FBUF_OPEN, FBUF_CHECK, FBUF_MMAP, FBUF_FLIP_WRAPPER,                             # every line that names the descriptor:
              "int fbuf_fd;",                                                                   # its field,
              "f->fbuf_fd=-1;",                                                                 # its reset at the open of fb0,
              'if(f->fbuf_fd<0) return errno==EBUSY?"its node is busy (another program holds it)":errno==ENOENT?"its node is missing":"its node does not open";',   # the open's result,
              "if(why){ close(f->fbuf_fd); f->fbuf_fd=-1; return why; }",                     # the close after a refusal,
              "munmap(f->fb1,0x3FC00); close(f->fbuf_fd); f->fb1=0; f->fbuf_fd=-1; f->mem=f->map; f->pend=0; f->turn=0;"}   # the hand-back's
PAN_LINE = "static inline int mdj_fb_pan(mdj_fb_t*f,struct fb_var_screeninfo*v){ return f->fb1?-1:ioctl(f->fd,FBIOPAN_DISPLAY,v); }"
MMAP_FB0 = "f->map=mmap(0,f->len,PROT_READ|PROT_WRITE,MAP_SHARED,f->fd,0);"                   # fb0's mapping (its length from the driver)
# the one mknod of a char node with major 252 (Fable's second opinion on A59, F2): mdj_checker.sh's stock parity, the node
# cdmp_next's driver-init table makes at its start (mknod /dev/fbuf c 252 0), made at the same path before it (FINDINGS Addendum 42);
# the line pinned whole, in that file only (with more on it, or in another file, it is a mknod of 252 like any other)
FBUF_MKNOD = '[ -e "$DEVDIR/fbuf" ]  || mknod "$DEVDIR/fbuf"  c 252 0'
# R9 since test player 5 (FINDINGS Addendum 76 §15, SAFETY D8; Sander's decision of 2026-11-21, DECISIONS Q130): FBIO_WAITFORVSYNC, the
# stock kernel's wait for the panel's next refresh (mxsfb_ioctl: the LCDIF's VSYNC interrupt enabled for at most 10 ticks, disabled on every
# way out, nothing that outlasts the call), used once at the start to measure the refresh. Its number pinned by an assert (the one line
# where R5 lets it stand), its one call by the wrapper (fb0's descriptor, only while fb1 is mapped, a pointer to 0: the one line where R5
# lets that request stand), the wrapper called on one line, mdj_fbuf_open's measurement (at most 12 waits; the first answer that is not
# 1-10 ends it); each line exactly once in mdj_fb.h, the request's name and the wrapper's on no other line of any file. Since test player
# 6e (FINDINGS Addendum 84; Sander's decision of 2026-12-01, DECISIONS Q202) the wrapper is also called on one more pinned line, a retry's
# pass (mdj_fb_refresh_pass: at most 3 waits back to back, the first answer that is not 1-10 ending it), exactly once in mdj_fb.h too
VSYNC_ASSERT = '_Static_assert(FBIO_WAITFORVSYNC==0x40044620u,"the number the stock kernel\'s mxsfb_ioctl compares");'
VSYNC_WRAPPER = "static inline int mdj_fb_vsync(mdj_fb_t*f){ uint32_t z=0; return f->fb1?ioctl(f->fd,FBIO_WAITFORVSYNC,&z):-1; }"
VSYNC_CALL = "{ int64_t t[13]; int n=0, r=0; t[0]=mdj_fb_now_us(); while(n<12&&(r=mdj_fb_vsync(f))>=1&&r<=10) t[++n]=mdj_fb_now_us();"
VSYNC_PASS = ("{ int64_t u[4]; int k=0, q=0; u[0]=mdj_fb_now_us(); while(k<3&&(k<2||u[1]-u[0]<MDJ_FB_VS_ONCE_US)&&(q=mdj_fb_vsync(f))>=1&&q<=10) "
              "u[++k]=mdj_fb_now_us();")                                                       # a retry's pass (test player 6e, DECISIONS Q202)
R9_PINNED = FBUF_LINES | {FBUF_FLIP_DEFINE, PAN_LINE, MMAP_FB0, VSYNC_ASSERT, VSYNC_WRAPPER, VSYNC_CALL, VSYNC_PASS}
R9_NAMES = re.compile(r"\b(?:mremap|mmap2|mmap64|remap_file_pages)\b")
def mmap_args(rest):
    """the arguments of a call whose text after the "(" is rest, split at its top-level commas (None: not closed on this line)"""
    args, depth, cur = [], 0, ""
    for ch in rest:
        if ch == "(": depth += 1
        elif ch == ")":
            if depth == 0: args.append(cur.strip()); return args
            depth -= 1
        elif ch == "," and depth == 0: args.append(cur.strip()); cur = ""; continue
        cur += ch
    return None
def mmap_anonymous(rest):
    a = mmap_args(rest)
    return a is not None and len(a) == 6 and re.search(r"\bMAP_ANON(?:YMOUS)?\b", a[3]) is not None and a[4] == "-1"

# every /proc or /sys path literal the C code may contain, per file: each is only read (diagnostics, the stick walk,
# RSS, the sound card, mdj_netd's interface and process lists). A new one fails the audit until it is reviewed here.
READ_ONLY_PROC_SYS = {
    "player/src/mdj_player.c": {"/sys/block", "/proc/self/status", "/sys/class/net"},
    "player/src/common/mdj_net.h": {"/sys/class/net"},
    "player/src/common/mdj_audio.h": {"/proc/asound/cards", "/sys/class/sound"},
    "player/onbox/mdj_netd.c": {"/sys/class/net", "/proc", "/proc/%s/stat"},
    "player/src/dj/mdj_diag.h": {"/proc/version", "/proc/cmdline", "/proc/cpuinfo", "/proc/meminfo", "/proc/mounts",
                              "/proc/partitions", "/proc/devices", "/proc/interrupts", "/proc/modules", "/proc/iomem",
                              "/proc/mtd", "/proc/bus/input/devices", "/proc/asound/cards", "/proc/asound/devices",
                              "/proc/asound/pcm", "/proc/uptime", "/proc/loadavg", "/proc/sys/kernel/hotplug",
                              "/sys/class/graphics/fb0", "/sys/class/backlight", "/sys/class/leds", "/sys/class/input",
                              "/sys/class/sound", "/sys/class/block", "/sys/class/net", "/sys/class/misc",
                              "/sys/devices/system/cpu/cpu0/cpufreq", "/sys/module/modexample"},
}
SH_R4 = [re.compile(r"(^|[\s;&|`(/])(reboot|poweroff|halt)\b"),
         re.compile(r"\bkill\b(?:\s+(?:-s\s+\S+|-n\s+\S+|-[A-Za-z0-9]+|--))*\s+-?1(?=\s|;|&|\||\)|$)"),
         re.compile(r"\b(killall5|telinit)\b"), re.compile(r"\b(killall|pkill)\b[^;&|\n]*\binit\b")]

def scope(root):
    out = []
    for d in ("player/src", "player/onbox"):
        for dp, dn, fn in os.walk(os.path.join(root, d)):
            for f in sorted(fn):
                if f.endswith((".c", ".h", ".S")): out.append(os.path.relpath(os.path.join(dp, f), root))
    bd = os.path.join(root, "player/boot")
    for f in sorted(os.listdir(bd)) if os.path.isdir(bd) else []:
        if f.endswith(".sh"): out.append(f"player/boot/{f}")
    out.append(LOGGER)
    if os.path.isfile(os.path.join(root, ADDON)): out.append(ADDON)
    return out

def strip_c(s):
    """drop /* */ and // comments, keep string and char literals (state machine; good for this code base)"""
    o = []; i = 0; n = len(s); st = None
    while i < n:
        c = s[i]
        if st is None:
            if s.startswith("/*", i):
                j = s.find("*/", i + 2); j = n if j < 0 else j + 2
                o.append("\n" * s.count("\n", i, j)); i = j; continue
            if s.startswith("//", i):
                j = s.find("\n", i); j = n if j < 0 else j
                i = j; continue
            if c in "\"'": st = c
        elif c == "\\": o.append(s[i:i+2]); i += 2; continue
        elif c == st: st = None
        o.append(c); i += 1
    return "".join(o)

def strip_sh(s):
    out = []
    for l in s.split("\n"):
        t = l.lstrip()
        if t.startswith("#"): out.append(""); continue
        q = None; cut = len(l)                             # an unquoted '#' after whitespace starts a comment
        for k, ch in enumerate(l):
            if q:
                if ch == q: q = None
            elif ch in "\"'": q = ch
            elif ch == "#" and (k == 0 or l[k-1] in " \t;"): cut = k; break
        out.append(l[:cut])
    return "\n".join(out)

C_STR = re.compile(r'"((?:[^"\\]|\\.)*)"')
def c_strings(line):
    """the string literals of a C line, plus each run of adjacent literals joined ("/dev/" "mtd0" is "/dev/mtd0")"""
    out = C_STR.findall(line)
    for run in re.findall(r'"(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")+', line):
        out.append("".join(C_STR.findall(run)))
    return out
def sh_unquoted(line): return re.sub(r'"(?:[^"\\]|\\.)*"|\'[^\']*\'', '""', line)
def msg_blank(line):
    """the logger's log/echo/printf message text blanked (static_rules.py makes sure a message runs nothing)"""
    return re.sub(r'(\b(?:log|echo|printf)\s+)"(?:[^"\\]|\\.)*"', r'\1""', line)

# the logger's lines that may name a device, kobs-ng, regutil, a register or /proc,/sys (static_rules.py pins each)
LOGGER_ALLOWED = [
    r'^\s*nice -n 19 cat /dev/mtd0 > "\$D/mtd0_boot\.bin" 2> "\$D/mtd0_boot\.txt"$',
    r'^\s*nice -n 19 /usr/bin/kobs-ng dump -v\s+> "\$D/kobs_dump\.txt"\s+2>&1$',
    r'^\s*nice -n 19 /usr/bin/kobs-ng extract -v -1 "\$D/fw_copy1\.sb" > "\$D/fw_copy1\.txt" 2>&1$',
    r'^\s*nice -n 19 /usr/bin/kobs-ng extract -v -0 "\$D/fw_copy0\.sb" > "\$D/fw_copy0\.txt" 2>&1$',
    r'^\s*kobs_running\(\) \{ pidof kobs-ng > /dev/null 2>&1; \}$',
    r'^\s*rr\(\) \{ printf "%-22s " "\$1"; /usr/bin/regutil "\$2" 2>&1; \}$',
    r'^\s*ram_for_extract\(\) \{ echo 1 > /proc/sys/vm/drop_caches 2>/dev/null; mf=`memfree`; ge "\$mf" "\$NEED_RAM_KB"; \}$',
]

# the checker's one line that may name kobs-ng (R3 only): the update guard of the takeover (Addendum 58)
CHECKER = "player/boot/mdj_checker.sh"
CHECKER_R3_ALLOWED = [
    r'^updating\(\) \{ \[ -n "`pidof kobs-ng`" \]; \}\s*$',
]
# R3: what a shell function may not be called (review of Addendum 58): the stock BusyBox 1.15 applets, the ash builtins
# and the stock binaries the scripts run. The pinned lines (the checker's updating(), the logger's kobs_running()) and
# every other line rely on these being the box's own; a function by such a name runs instead. Aliases: none at all.
STOCK_APPLETS = set("ash cat chroot cp date dd df dmesg echo egrep env fdisk fgrep free getty grep halt ifconfig init insmod "
                    "ip kill killall klogd ln ls lsmod md5sum mkdir mkfifo mknod modprobe mount mv nice pidof ping poweroff ps "
                    "pwd reboot renice rm rmdir rmmod route rx sh sleep stty sync sysctl syslogd time top tty udhcpc umount "
                    "uptime vi which zcip".split())
ASH_BUILTINS = set(". : [ [[ alias bg break cd chdir command continue echo eval exec exit export false fg getopts hash help "
                   "jobs kill let local printf pwd read readonly return set shift source test times trap true type ulimit "
                   "umask unalias unset wait".split())
SHADOW_NAMES = STOCK_APPLETS | ASH_BUILTINS | {"busybox", "cdmp_next", "kobs-ng", "regutil", "udevtrigger", "udevd"}
SH_FUNC_DEF = re.compile(r"(?:^|[\s;&|(){}])(?:function\s+)?([^\s;&|(){}<>'\"`$=]+)\s*\(\s*\)|\bfunction\s+([^\s;&|(){}<>'\"`$=]+)")
SH_ALIAS = re.compile(r"(?<![\w./-])alias(?![\w-])")
# ... nor text that runs as code but is only data to this audit (a definition inside it would pass unseen): eval, trap,
# source anywhere, `.` as a command. And no PATH but the stock one: a `pidof` found in another directory is not the
# box's own (only the add-on block and the logger set PATH, each on a line that is exactly STOCK_PATH)
SH_RUNS_TEXT = re.compile(r"(?<![\w./-])(?:eval|trap|source)(?![\w-])|(?:^|[;&|(){}`!]|\b(?:then|do|else|elif|if|while|until)\s)\s*\.(?=\s|$)")
SH_PATH = re.compile(r"(?<![\w$])(?<!\$\{)PATH(?!\w)|\$\{PATH:?=")      # PATH named, except to read it ($PATH, ${PATH...})
# the boot scripts and the logger: a dmesg with an option (-c clears the ring the update guard reads, -s cuts it: second review
# S3), and anything written into /bin, /sbin, /usr/bin or /usr/sbin (an applet replaced: the pinned pidof would run a file from
# the stick, S19). Both rules read the line with its quote characters taken out (a quoted word is the same word to the shell), and
# a command word may carry its path. The content of a quoted string stays visible, so a command built inside a string and then
# run (`echo "cp x /sbin/pidof" | sh`, written to a file and sourced, a `say() { sh -c "$*"; }`) is seen as the command it is: the
# fourth review's boot4-4 blanked a message's text when it "could not run", which the fifth review (gate5-1, player5-1) showed
# cannot be judged soundly from one line — a group/loop/function body piped to a shell, an earlier `exec >FILE`, `&>` — so the
# blanking is gone. The cost is a false positive on a harmless message that NAMES a bin-write (a verb plus a bin path in prose,
# e.g. `say "rm -f ... never /usr/bin/mdj_player"`): none is in the four scripts, and a maintainer reword is the safe direction.
# The third review: `/bin/dmesg -c`, `dmesg 2>/dev/null -c`, a bin directory as the target (`cp x /sbin`), a quoted target,
# `//sbin`, `>|`, `cp -t /sbin`, `cd /sbin && ln`, tee, `/bin/cp`; the fourth: `mv` out of one (boot4-1), relative, dot-segment
# and parent targets (boot4-5). A SOURCE in a bin directory (`cp /usr/bin/mdj_player "$RAMPLAYER"`) does not count (the last-word
# rule). What is still unseen is in FINDINGS Addendum 58 §7.
SH_BINP = r"/?(?:usr/)?s?bin"            # a bin directory, absolute or relative (the boot scripts run in /: the add-on block's cd /)
def sh_words(line):
    """the line as the shell splits it, for the dmesg and bin-directory rules: the quote characters taken out (a quoted word is
    the same word to the shell), doubled slashes collapsed, and the path resolved — `/./` and `x/../` away, a leading `.`/`./`/
    `..`/`../` and a `/SEG/..` to `/` (so `/sbin/..` and `./sbin` and `cd ../sbin` reach `/` or a bin dir, not nothing: boot4-5,
    and the fifth review's gate5-1/player5-6, where reducing `/sbin/..` to empty hid a write to root). The string content stays:
    a command built in a quote and then run is seen (gate5-1)."""
    l = re.sub(r"/{2,}", "/", re.sub(r"[\"']", "", line))
    l = re.sub(r"(?<![^\s=<>;&|(`])\.\.?/", "/", l)                     # a leading ./ or ../ at a word's start -> / (./sbin, ../sbin)
    while True:                                                        # MID-path only: /./ and /SEG/../ when another segment follows,
        m = re.sub(r"/(?!\.\.(?:/|\s|$))[^/\s;&|`()]+/\.\.(?=/)", "/", re.sub(r"/\.(?=/)", "/", l))   # so /usr/./bin and /tmp/../sbin
        m = re.sub(r"/{2,}", "/", m)                                   # reach a bin dir, while a TRAILING /sbin/.. is left as an arg
        if m == l: return l                                            # in /sbin (caught unresolved; resolving it to / hid a write to
        l = m                                                          # root from the rm/mkdir rule: the fifth review's S5/X6)
SH_DMESG_OPT = re.compile(r"(?<![\w.-])dmesg(?![\w.-])[^;&|`)]*?\s-")
_SH_TGT = r"(?:" + SH_BINP + r"(?:/[^\s;&|`)]*)?|/(?:usr/?)?)"    # a bin directory or a file in one; / or /usr, which hold them
SH_BIN_WRITE = re.compile(r"(?<![\w.-])(?:cp|mv|ln|install|tee)(?![\w.-])(?:\s+[^\s;&|]+)*?\s+" + _SH_TGT +
                          r"(?:\s+\d*(?:>>?|<)&?\s*[^\s;&|]+)*\s*(?:$|[;&|)`])"            # as the LAST word: the target (a cp source is only read)
                          r"|(?<![\w.-])(?:cp|mv|ln|install)(?![\w.-])[^;&|`]*?\s(?:-t\s*|--target-directory=)" + SH_BINP + r"(?![\w.-])"
                          r"|(?<![\w.-])(?:tee|rm|rmdir|mkdir|mkfifo|mknod|mv)(?![\w.-])[^;&|`]*?\s" + SH_BINP + r"(?:/|\s|$|[;&|)`])"   # any argument:
                          # written, removed or shadowed (mv empties its source too: the fourth review, boot4-1)
                          r"|>\|?\s*" + SH_BINP + r"/|(?<![\w./-])cd\s+" + SH_BINP + r"(?![\w.-])")   # a redirection into one; cd into one
STOCK_PATH = re.compile(r"\s*PATH=/bin:/sbin:/usr/bin:/usr/sbin\s*")
# R8: the boot scripts, whose sync count is pinned at zero (the logger's are B5's: static_rules.py bounds them)
def boot_sh(f): return (f.startswith("player/boot/") and f.endswith(".sh")) or f == ADDON
SH_SYNC = re.compile(r"(?<![\w.-])sync(?![\w-])")
# R8 in C: a string that is a sync command (the whole string; a command after a separator or a keyword; one after a
# command runner with its options, or after a shell's -c, so a constant run from another line counts too), any mention
# of sync in a string handed to a command runner on the same line, and the sync syscall by number (36) in any spelling
SYNC_STR_WHOLE = re.compile(r"\s*(?:\S*/)?sync\s*")
SYNC_RUNNER = (r"\b(?:busybox|exec|nohup|env|nice|xargs|setsid|timeout|chroot|sudo)(?:\s+(?:-\S*|\d+|/\S*|\w+=\S*))*\s+"
               r"|\b(?:a?sh|dash|bash)(?:\s+-\w+)*?\s+-\w*c\w*\s+['\"]?")   # busybox sync, nice -n 19 sync, sh -c 'sync'
SYNC_STR_CMD = re.compile(r"(?:^|[;&|`({!]|\$\(|\b(?:then|do|else|elif|if|while|until)\s)\s*(?:\S*/)?sync(?:\s*$|\s*[;&|)`'\"<>]|\s+(?:\d*[<>]|-))"
                          r"|(?:" + SYNC_RUNNER + r")(?:\S*/)?sync(?![\w.:/-])")
SYNC_WORD = re.compile(r"(?<![\w.-])sync(?![\w-])")
CMD_RUNNER = re.compile(r"\b(?:system|popen|exec[lv]p?e?|posix_spawnp?)\s*\(")
# syscall(, casts or parentheses, then the number in any C spelling, whatever follows it (36+0 is 36 too: everything
# the reviewed rule `syscall\s*\(\s*36\b` caught); scanned over the whole file as well (c_sync_uses), so a call split
# over lines is seen
SYSCALL_NUM = re.compile(r"\bsyscall\s*\(\s*(?:\(\s*(?:[A-Za-z_][\w\s]*\)\s*)?)*(0[xX][0-9a-fA-F]+|0[bB][01]+|0[0-7]*|[1-9][0-9]*)[uUlL]*(?!\w)")
def c_int(x):
    """a C integer literal's value: hex, binary (GNU), octal (a leading 0) or decimal"""
    return int(x, 16) if x[:2] in ("0x", "0X") else int(x[2:], 2) if x[:2] in ("0b", "0B") else \
           int(x, 8) if x.startswith("0") and len(x) > 1 else int(x)
# the device numbers (R1's majors 31 and 90 and mxs_viim's 10:63, R9's 252; Fable's second opinion on A59, F1, F2), each
# read as the code that makes the node reads it. In C, makedev's arguments in any C spelling (c_int: hex, binary, octal or decimal,
# any suffix), as R9 reads 252. In a mknod command (a shell script's line, or a C string), as the box's BusyBox 1.15 mknod reads
# NAME TYPE MAJOR MINOR: TYPE b a block node, c or u a char node; MAJOR and MINOR with base 10, any leading zeros allowed. Every
# such TYPE MAJOR [MINOR] after a mknod on the line counts, as the earlier rule's search did (it matched anywhere after a mknod)
C_INT_LIT = r"(0[xX][0-9a-fA-F]+|0[bB][01]+|0[0-7]*|[1-9][0-9]*)[uUlL]*"
MAKEDEV_MAJOR = re.compile(r"makedev\s*\(\s*" + C_INT_LIT + r"\s*,")
MAKEDEV_PAIR = re.compile(r"makedev\s*\(\s*" + C_INT_LIT + r"\s*,\s*" + C_INT_LIT + r"\s*\)")
MKNOD_WORD = re.compile(r"\bmknod\b")
MKNOD_ARGS = re.compile(r"\s([bcu])\s+(\d+)(?:\s+(\d+))?(?!\w)")
def mknod_nodes(text):
    """(type, major, minor) of every node a mknod command in text makes by number: type 'b' or 'c' (u is c), minor None when
    no number follows the major"""
    out = []
    for m in MKNOD_WORD.finditer(text):
        out += [("b" if t == "b" else "c", int(a, 10), int(b, 10) if b else None) for t, a, b in MKNOD_ARGS.findall(text[m.end():])]
    return out
def r1_number(text):
    """R1 by device number: makedev with major 31 (mtdblock) or 90 (mtd), or makedev(10, 63) (mxs_viim), in any C spelling; a
    mknod of a block or char node with major 31 or 90, or of the char node 10:63"""
    return any(c_int(x) in (31, 90) for x in MAKEDEV_MAJOR.findall(text)) or \
           any((c_int(a), c_int(b)) == (10, 63) for a, b in MAKEDEV_PAIR.findall(text)) or \
           any(maj in (31, 90) or (t == "c" and (maj, mn) == (10, 63)) for t, maj, mn in mknod_nodes(text))
def sync_cmd_string(x, line):
    x = re.sub(r"\\(.)", lambda m: " " if m.group(1) in "ntr" else m.group(1), x)      # the escapes undone: \" is "
    return bool(SYNC_STR_WHOLE.fullmatch(x) or SYNC_STR_CMD.search(x) or (CMD_RUNNER.search(line) and SYNC_WORD.search(x)))
def c_blank(code):
    """C string and char literals blanked ("" and ''), in one pass from the left and none across a line break: the "
    of '"' starts no string, and the line numbers stay the code's (C_STR over a whole file paired that quote with a
    later string's, swallowing the lines between)"""
    return re.sub(r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'', lambda m: m.group(0)[0] * 2, code)
C_TOK = re.compile(r"->|&&|\|\||==|!=|<=|>=|<<|>>|\+\+|--|[A-Za-z_]\w*|\S")
def c_sync_uses(code):
    """the line numbers where C code (comments already stripped) uses the function sync: called, or as a function pointer
    (assigned, address taken, passed, returned, cast, compared, in an initializer list), or in a #define; and where it
    calls syscall() with the number 36, over a line break or a #define's continuation too. A member (.sync, ->sync), a
    declaration (`int sync;`, `mdj_sync_t sync;`, a struct's field list) and longer names (fsync, msync, __sync_*) are
    not."""
    c = c_blank(code)                                                       # string and char literals blanked
    starts = [0] + [m.end() for m in re.finditer(r"\n", c)]
    hits = {bisect.bisect_right(starts, m.start()) for m in SYSCALL_NUM.finditer(c.replace("\\\n", " \n")) if c_int(m.group(1)) == 36}
    lines, in_pp = c.split("\n"), False
    for i, l in enumerate(lines):                                           # preprocessor lines (with continuations)
        if in_pp or l.lstrip().startswith("#"):
            if re.match(r"\s*#\s*define\b", l) or in_pp:
                if re.search(r"(?<![\w.>])sync(?!\w)", l): hits.add(i + 1)
            in_pp = l.rstrip().endswith("\\"); lines[i] = ""                # then out of the token pass
    c = "\n".join(lines); starts = [0] + [m.end() for m in re.finditer(r"\n", c)]
    toks = [(m.group(0), m.start()) for m in C_TOK.finditer(c)]
    stack = []
    for k, (t, pos) in enumerate(toks):
        prev = toks[k - 1][0] if k else ""
        if t in "([": stack.append(t)
        elif t == "{": stack.append("I" if prev == "=" or (prev in (",", "{") and stack[-1:] == ["I"]) else "B")
        elif t in ")]}":
            if stack: stack.pop()
        elif t == "sync" and prev not in (".", "->"):
            nxt = toks[k + 1][0] if k + 1 < len(toks) else ""
            top = stack[-1] if stack else ""
            if nxt == "(" or prev in ("=", "&", "*", "(", "?", ":", "!", "&&", "||", "==", "!=", ")", "[", "return") or \
               (prev == "," and top in ("(", "[", "I")) or (prev == "{" and top == "I"):
                hits.add(bisect.bisect_right(starts, pos))
    return hits

def findings(files):
    """what the rules find in files, a list of (name, text): the violations in order, the ioctls named, and how often each
    of R9's pinned lines appears. It reads nothing else: a file's findings depend on its name and its text alone"""
    bad = []
    def flag(rule, f, n, line): bad.append(f"{rule}  {f}:{n}: {line.strip()[:120]}")
    used = set(); r9seen = {}
    for f, raw in files:
        is_sh = f.endswith(".sh"); code = strip_sh(raw) if is_sh else strip_c(raw)
        # shell variables that hold a /proc or /sys path (SYSUSB=${MDJ_SYSUSB:-/sys/bus/usb/devices}): writing into one
        # is writing into /proc or /sys
        psvars = set(re.findall(r"(?m)^\s*([A-Za-z_][A-Za-z0-9_]*)=[^\n]*?/(?:proc|sys)\b", code)) if is_sh else set()
        psvar = r"\$\{?(?:" + "|".join(sorted(psvars)) + r")\b" if psvars else None
        sync_lines = c_sync_uses(code) if not is_sh else set()       # R8: where the C code uses the function sync
        for n, line in enumerate(code.split("\n"), 1):
            if not line.strip(): continue
            pinned = f == LOGGER and any(re.match(a, line) for a in LOGGER_ALLOWED)
            # in the logger, the text of its log and echo messages is not code; everything else is
            body = msg_blank(line) if f == LOGGER else line
            strs = c_strings(line) if not is_sh else []
            # R1 NAND / memory devices, by path, by name in a string, by filesystem type, by device number, or through
            #    the mounted settings UBIFS
            dev = re.search(r"/dev/(mtd|ubi|mem\b|kmem|mxs_viim|mxc_mem)", body) or \
                  any(re.fullmatch(r"(/dev/)?(mtd(block)?\d*|ubi\d*(_\d+)?|ubi_ctrl|k?mem|mxs_viim|mxc_mem)", x) or re.search(r"mtd(block)?\d|ubi\d|/dev/(mtd|ubi|mxs_viim|mxc_mem)", x) for x in strs) or \
                  re.search(r"\b(ubifs|jffs2|yaffs2?)\b|\bubi\d*:", body) or \
                  r1_number(body) or \
                  (is_sh and re.search(r"\b(mtd(block)?\d+|ubi\d+(_\d+)?|mxs_viim|mxc_mem)\b", sh_unquoted(body))) or \
                  re.search(r"/mnt/(settings|ubifs|ubi)\b", body) or any(re.search(r"/mnt/(settings|ubifs|ubi)\b", x) for x in strs)
            if dev and not pinned: flag("R1", f, n, line)
            # R2 flash / NAND / UBI tools
            if FLASH_RE.search(body if f == LOGGER else line):
                flag("R2", f, n, line)
            # R3 kobs-ng / regutil (the logger: only its pinned lines), and Gemini's /usr/bin/u (kobs-ng -d)
            pinned_r3 = pinned or (f == CHECKER and any(re.match(a, line) for a in CHECKER_R3_ALLOWED))
            if re.search(r"kobs-ng|regutil", body if f == LOGGER else line) and not pinned_r3: flag("R3", f, n, line)
            if is_sh and re.search(r"(^|[;&|(`]\s*|\b(then|do|else|elif)\s+)(/usr/bin/)?u(\s|;|&|\||\)|`|$)", sh_unquoted(body)):
                flag("R3", f, n, line)
            if not is_sh and any(re.fullmatch(r"(/usr/bin/)?u(\s.*)?", x) for x in strs): flag("R3", f, n, line)
            #    what the pinned lines run stays the box's own: no shell function named after a stock applet, an ash
            #    builtin or a stock binary (`pidof() { "$1" init; }` makes updating() run kobs-ng), no alias at all, no
            #    eval, trap, source or `.` (their text or file is not checked here), no PATH but the stock one
            if is_sh:
                u = sh_unquoted(body)
                if any(re.sub(r"[\\\\'\"]", "", m.group(1) or m.group(2)) in SHADOW_NAMES for m in SH_FUNC_DEF.finditer(u)) or SH_ALIAS.search(u) or \
                   "\\" in u or re.search(r"(?<![\w./-])command(?![\w-])", u) or \
                   SH_RUNS_TEXT.search(u) or (SH_PATH.search(u) and not (f in (ADDON, LOGGER) and STOCK_PATH.fullmatch(line))) or \
                   ((boot_sh(f) or f == LOGGER) and (SH_DMESG_OPT.search(sh_words(body)) or SH_BIN_WRITE.search(sh_words(body)))):
                    flag("R3", f, n, line)
            # R4 reboot / power off / halt, by name or path, the reboot syscall, a signal to init or to everything, sysrq
            if is_sh and any(r.search(body) for r in SH_R4):
                flag("R4", f, n, line)
            if not is_sh and (re.search(r"\breboot\s*\(|LINUX_REBOOT|RB_AUTOBOOT|RB_POWER_OFF|RB_HALT|SYS_reboot|__NR_reboot|syscall\s*\(\s*88\b", line)
                              or re.search(r"\bkill\s*\(\s*(\(\s*pid_t\s*\)\s*)?-?1\s*,", line)
                              or any(r.search(x) for x in strs for r in SH_R4)):
                flag("R4", f, n, line)
            if re.search(r"sysrq", line, re.I): flag("R4", f, n, line)
            # R5 ioctls: no number in the keyb driver's range in any spelling outside mdj_lights.h's #define block, no
            #    _IO*() macro, no computed MDJ_IOCTL_ number, no ioctl through syscall(), every ioctl() request one of
            #    the known constants (the two keyb wrappers' own lines excepted), only the allowed MDJ_IOCTL_ names
            in_defines = (f == "player/src/common/mdj_lights.h" and re.match(r"\s*#\s*define\s+MDJ_IOCTL_[A-Z0-9_]+\s+0x4004[0-9A-F]{4}u\b", line)
                          and not re.search(r"0x4004E800|0x40044620", line, re.I)) or \
                         (f == "player/src/common/mdj_jogring.h" and re.match(r"\s*#\s*define\s+MDJ_IOCTL_UNIT_TYPE\s+0x4004FA00u\b", line)) or \
                         (f == FB_H and line.strip() in (FBUF_FLIP_DEFINE, VSYNC_ASSERT))   # R9: the panel driver's flip, its one define; the vsync's assert
            numtext = body if is_sh else C_STR.sub('""', line)            # a number inside C log text is not a call
            nums = [int(x, 16) for x in re.findall(r"\b0[xX]0*([0-9a-fA-F]{1,8})(?![0-9a-fA-F])", numtext)] + [int(x) for x in re.findall(r"(?<![\w.])(\d{9,10})[uUlL]{0,3}(?![\w.])", numtext)]
            if not in_defines and (any(0x40040000 <= v <= 0x4004FFFF for v in nums) or NEVER_SEND.search(numtext)):
                flag("R5", f, n, line)
            if not is_sh and re.search(r"\b_IO[RW]{0,2}\s*\(", line): flag("R5", f, n, line)
            if not is_sh and re.search(r"MDJ_IOCTL_[A-Z0-9_]+\s*(\+|-(?!>)|\*|<<|>>|\^|\|(?!\|)|&(?!&))|(\+|-|\*|<<|>>|\^|~|(?<![|])\||(?<![&])&)\s*MDJ_IOCTL_", line):
                flag("R5", f, n, line)                                    # a computed ioctl number
            if not is_sh and (re.search(r"\b(SYS_ioctl|__NR_ioctl)\b|\bsyscall\s*\(\s*54\b", line) or
                              re.search(r"\bsyscall\s*\((?!\s*SYS_gettid\s*\))", line)):
                flag("R5", f, n, line)                                    # an ioctl (or anything) through syscall()
            if not is_sh and re.search(r"\bioctl\s*\(", C_STR.sub('""', line)) and (f, line) not in IOCTL_WRAPPERS and \
               not (f == FB_H and line.strip() in (FBUF_FLIP_WRAPPER, VSYNC_WRAPPER)):   # R9 pins the flip's wrapper and the vsync's
                calls = re.findall(r"\bioctl\s*\(\s*[^,()]*(?:\([^()]*\)[^,()]*)*,\s*([^,()]+?)\s*[,)]", line)
                if len(calls) != len(re.findall(r"\bioctl\s*\(", C_STR.sub('""', line))) or any(c not in IOCTL_REQUESTS for c in calls):
                    flag("R5", f, n, line)                                # a request that is not a known constant
            if not is_sh and not re.match(r"\s*#\s*define\s+MDJ_IOCTL_", line):
                used |= set(re.findall(r"MDJ_IOCTL_[A-Z0-9_]+", line))
            # R6 ROM-persistent, fuse and power registers (any case)
            if (re.search(r"0x800(5C|2C|44)[0-9A-F]{3}(?![0-9A-F])", body, re.I) or re.search(r"\bHW_(RTC|OCOTP|POWER)_", body, re.I)) and not pinned:
                flag("R6", f, n, line)
            #    the kernel's fuse interface (arch/arm/mach-mx23/otp.c, plat-mxs/unique-id.c): any mention, read or write,
            #    however the path is spelt (//, /./); unique_id is also a harmless SCSI host attribute, kept out all the same
            if any(re.search(r"/sys/uid\b|\buid/otp\b|\bunique_id\b|\botp_full\b", re.sub(r"/(\./)+", "/", re.sub(r"/{2,}", "/", x)))
                   for x in [body] + strs):
                flag("R6", f, n, line)
            # R7 writes into /proc or /sys, dd of=
            if is_sh and not pinned:
                tgt = r'"?(?:/(?:proc|sys)/' + (r"|" + psvar if psvar else "") + r")"
                if re.search(r"\bdd\b[^\n]*\bof=", line) or re.search(r">>?\s*" + tgt, line) or \
                   re.search(r"\btee\b[^|;&]*\s" + tgt, line) or \
                   re.search(r"\b(cp|mv|ln|install)\b[^;&|\n]*\s" + tgt + r"[^\s;&|]*\s*($|[;&|)])", line):
                    flag("R7", f, n, line)
            # R8 a global sync. In C: sync called or used as a function (c_sync_uses: a pointer, a macro), the syscall by
            #    name or by number 36 in any spelling (c_sync_uses: also split over lines), a string that is a sync
            #    command; fsync, fdatasync, msync and the __sync_* builtins are not one. In the boot scripts: the word
            #    sync at all (their count is pinned at zero)
            cl = C_STR.sub('""', line) if not is_sh else ""
            if not is_sh and (n in sync_lines or re.search(r"(?<![\w.>])sync\s*\(|\b(SYS_sync|__NR_sync)\b", cl) or
                              any(c_int(x) == 36 for x in SYSCALL_NUM.findall(cl)) or
                              any(sync_cmd_string(x, line) for x in strs)):
                flag("R8", f, n, line)
            if is_sh and boot_sh(f) and SH_SYNC.search(line):
                flag("R8", f, n, line)
            # R9 the panel driver's buffer: its node, its descriptor, every mmap, the flip's name, its device number, the pan
            if not is_sh:
                s9, c9 = line.strip(), C_STR.sub('""', line)
                pin9 = f == FB_H and s9 in R9_PINNED
                if pin9: r9seen[s9] = r9seen.get(s9, 0) + 1
                if any(re.search(r"fbuf", x, re.I) for x in strs) and not (f == FB_H and s9 == FBUF_OPEN): flag("R9", f, n, line)
                if re.search(r"\bfbuf_fd\b", c9) and not (f == FB_H and s9 in FBUF_LINES): flag("R9", f, n, line)
                if any(not mmap_anonymous(c9[m.end():]) for m in re.finditer(r"\bmmap\s*\(", c9)) and not (f == FB_H and s9 in (FBUF_MMAP, MMAP_FB0)):
                    flag("R9", f, n, line)
                if R9_NAMES.search(c9) or re.search(r"\bmmap\b(?!\s*\()", c9): flag("R9", f, n, line)   # (mmap only called: no pointer, no alias)
                if re.search(r"\bMDJ_FBUF_FLIP\b", c9) and not (f == FB_H and s9 in (FBUF_FLIP_DEFINE, FBUF_FLIP_WRAPPER)): flag("R9", f, n, line)
                if any(c_int(x) == 252 for x in re.findall(r"\bmakedev\s*\(\s*(0[xX][0-9a-fA-F]+|0[bB][01]+|0[0-7]*|[1-9][0-9]*)[uUlL]*\s*,", c9)) and \
                   not (f == FB_H and s9 == FBUF_CHECK): flag("R9", f, n, line)
                if re.search(r"\bFBIOPAN_DISPLAY\b", c9) and not (f == FB_H and s9 == PAN_LINE): flag("R9", f, n, line)
                if re.search(r"\bFBIO_WAITFORVSYNC\b", c9) and not (f == FB_H and s9 in (VSYNC_ASSERT, VSYNC_WRAPPER)): flag("R9", f, n, line)
                if re.search(r"\bmdj_fb_vsync\b", c9) and not (f == FB_H and s9 in (VSYNC_WRAPPER, VSYNC_CALL, VSYNC_PASS)): flag("R9", f, n, line)
            elif "/dev/fbuf" in body: flag("R9", f, n, line)
            #    a node made for the panel driver by number (a script's mknod or one in a C string; F2): only the checker's pinned line
            if any(t == "c" and maj == 252 for t, maj, _mn in mknod_nodes(body)) and not (f == CHECKER and line.strip() == FBUF_MKNOD):
                flag("R9", f, n, line)
            if not is_sh:
                ps = [x for x in strs if re.match(r"/(proc|sys)(/|$)", x)]
                if any(x not in READ_ONLY_PROC_SYS.get(f, set()) for x in ps) or (ps and (
                        re.search(r'"[wa]\+?b?"|"r\+b?"', line) or re.search(r"O_(WRONLY|RDWR|APPEND|TRUNC|CREAT)", line))):
                    flag("R7", f, n, line)
    return bad, used, r9seen

@functools.lru_cache(maxsize=None)
def findings_once(f, raw):
    """one file's findings, each text judged once: the selftest audits the same files for every plant, with one of them
    changed (release A64, FINDINGS Addendum 101)"""
    return findings([(f, raw)])

def audit(root, quiet=False):
    bad = []
    for f in REQUIRED:
        if not os.path.isfile(os.path.join(root, f)): bad.append(f"MISSING  {f} (the audit fails closed)")
    used = set(); r9seen = {}
    for f in scope(root):
        if not os.path.isfile(os.path.join(root, f)): continue      # a missing required file is already a failure
        raw = open(os.path.join(root, f), errors="replace").read()
        found, named, pinned_lines = findings_once(f, raw)
        bad += found
        used |= named
        for line, times in pinned_lines.items(): r9seen[line] = r9seen.get(line, 0) + times
    extra = used - ALLOWED_IOCTLS
    if extra: bad.append("R5  ioctls used beyond the allowed five: " + ", ".join(sorted(extra)))
    # R9: each pinned line of the panel driver's use exactly once in mdj_fb.h (a second mapping, a second open, a second flip
    # wrapper or a pinned line edited all fail here)
    for p9 in sorted(R9_PINNED):
        if r9seen.get(p9, 0) != 1: bad.append(f"R9  {FB_H}: the pinned line appears {r9seen.get(p9, 0)} times, not once: {p9[:100]}")
    # the logger's own exact rules (its /dev/mtd0 read, its three kobs-ng lines, regutil with one argument, drop_caches)
    lg = os.path.join(root, LOGGER)
    if os.path.isfile(lg):
        with tempfile.TemporaryDirectory() as t:
            stock = "#!/bin/sh\n# stand-in stock rc.local for the text rules\n"
            open(f"{t}/rc.local", "w").write(stock + open(lg).read()); open(f"{t}/stock", "w").write(stock)
            r = subprocess.run([sys.executable, "-I", os.path.join(root, "firmware/instrument/static_rules.py"),
                                f"{t}/rc.local", f"{t}/stock"], capture_output=True, text=True)
            if r.returncode != 0: bad.append("LOGGER  static_rules.py: " + (r.stdout + r.stderr).strip().replace("\n", " | ")[:400])
    if not quiet:
        n = len(scope(root))
        if bad: print("\n".join("  " + b for b in bad))
        print(f"brick audit: {n} files, ioctls used {sorted(used)}: " + ("BRICK AUDIT PASSED" if not bad else f"{len(bad)} VIOLATION(S)"))
    return bad

def stockroot_check(sr):
    """every flash, NAND or UBI tool the stock rootfs ships is on R2's list, found two ways: by name (flash*, nand*,
    *ubi*, *mtd*, *ftl*, rfd*, pfi*, *jffs2*, mkfs.*, *2bin, bin2*, recv_/serve_image, mkbootenv, sumtool, uuc), and by
    content: every file that names an MTD or UBI device is on R2's list or in NAND_OWNERS (the second review of
    Addendum 49 found pddcustomize, a UBI volume writer, that no name pattern matched)"""
    pat = re.compile(r"flash|nand|ubi|mtd|ftl|^rfd|^pfi|jffs2|^mkfs\.|2bin$|^bin2|_image$|^mkbootenv|^sumtool|^uuc|^mkpfi")
    names = set()
    for d in ("bin", "sbin", "usr/bin", "usr/sbin", "."):
        p = os.path.join(sr, d)
        if os.path.isdir(p): names |= {x for x in os.listdir(p) if os.path.isfile(os.path.join(p, x)) or os.path.islink(os.path.join(p, x))}
    if not names: print("STOCKROOT CHECK FAILED: nothing under " + sr); return False
    tools = sorted(x for x in names if pat.search(x))
    by_content = set()
    for d in ("bin", "sbin", "usr/bin", "usr/sbin", "."):
        p = os.path.join(sr, d)
        if not os.path.isdir(p): continue
        for x in os.listdir(p):
            f = os.path.join(p, x)
            if os.path.isfile(f) and not os.path.islink(f) and NAND_CONTENT.search(open(f, "rb").read()): by_content.add(x)
    tools = sorted(set(tools) | (by_content - set(NAND_OWNERS)))
    missing = [x for x in tools if not FLASH_RE.fullmatch(x.replace(".sh", "").replace(".pl", ""))]
    for x in missing: print("  not on R2's list: " + x)
    print(f"stock rootfs: {len(tools)} flash/NAND/UBI tools ({len(by_content)} files name a device: all on the list or "
          f"in NAND_OWNERS), " + ("STOCKROOT CHECK PASSED: all on R2's list" if not missing else f"STOCKROOT CHECK FAILED ({len(missing)} missing)"))
    return not missing

PLANTS = [  # (rule, file, text appended) — each must be caught by that rule (the independent review's set included)
    ("R1", "player/src/mdj_player.c", '\nstatic const char*x_r1="/dev/mtd1";\n'),
    ("R1", "player/boot/mdj_checker.sh", '\ncat /dev/mem > /dev/null\n'),
    ("R1", "player/src/mdj_player.c", '\nstatic void x13(void){ int fd=open("/dev/" "mtd0", O_RDWR); (void)fd; }\n'),
    ("R1", "player/src/common/mdj_stick.h", '\nstatic void x14(char*p,int n){ snprintf(p,n,"/dev/%s%d","mtdblock",2); }\n'),
    ("R1", "player/src/mdj_player.c", '\n#define X_DEVDIR "/dev/"\nstatic void x15(void){ int fd=open(X_DEVDIR "mem", O_RDWR); (void)fd; }\n'),
    ("R1", "player/src/mdj_player.c", '\nstatic void x16(void){ mount("ubi0:settings","/tmp/s","ubifs",0,0); }\n'),
    ("R1", "player/src/common/mdj_stick.h", '\nstatic void x17(void){ mknod("/tmp/mdj_dev/sdz", S_IFBLK|0600, makedev(31,0)); }\n'),
    ("R1", "player/boot/mdj_checker.sh", '\nmount -t ubifs ubi0:settings /tmp/s\n'),
    ("R1", "player/boot/mdj_checker.sh", '\nmknod /tmp/n c 90 0; cat /tmp/x > /tmp/n\n'),
    ("R1", "player/boot/mdj_checker.sh", '\nD=/dev; cat /tmp/x > $D/mtd0\n'),
    ("R2", "player/boot/mdj_checker.sh", '\nflash_eraseall /dev/mtd1\n'),
    ("R2", "player/onbox/mdj_netd.c", '\nstatic const char*x_r2="ubiformat";\n'),
    ("R2", "player/src/mdj_player.c", '\nstatic void x18(void){ system("flash_eraseall /dev/mtd1"); }\n'),
    ("R2", "player/boot/checker_wrapper.sh", '\npddcustomize -l\n'),        # a UBI volume writer (Addendum 49)
    ("R3", "player/boot/checker_wrapper.sh", '\n/usr/bin/kobs-ng init\n'),
    ("R3", "player/onbox/mdj_probe.c", '\nstatic const char*x_r3="regutil 8005C070 2";\n'),
    ("R4", "player/boot/checker_wrapper.sh", '\n[ -e /tmp/x ] && reboot\n'),
    ("R4", "player/src/mdj_player.c", '\nstatic void x_r4(void){ reboot(0x1234567); }\n'),
    ("R4", "player/src/mdj_player.c", '\nstatic void x1(void){ system("reboot"); }\n'),
    ("R4", "player/onbox/mdj_netd.c", '\nstatic void x2(void){ execl("/sbin/poweroff","poweroff",(char*)0); }\n'),
    ("R4", "player/src/mdj_player.c", '\nstatic void x3(void){ syscall(88, 0xfee1dead, 672274793, 0x1234567); }\n'),
    ("R4", "player/src/mdj_player.c", '\nstatic void x4(void){ kill(1, SIGTERM); }\n'),
    ("R4", "player/boot/mdj_checker.sh", '\n[ -e /tmp/x ] && /sbin/reboot\n'),
    ("R4", "player/boot/checker_wrapper.sh", '\n/sbin/poweroff -f\n'),
    ("R4", "player/boot/mdj_checker.sh", '\nkill -TERM 1\n'),
    ("R4", "player/boot/mdj_checker.sh", '\necho b | tee /proc/sysrq-trigger\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic unsigned long x_r5=0x4004FB00ul;\n'),
    ("R5", "player/onbox/mdj_output_test.c", '\nstatic unsigned long x_r5b=MDJ_IOCTL_SLIP_BLINK_START;\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x5(int k){ ioctl(k, 0x4004F400u, 0); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x6(int k){ ioctl(k, 0x4004eb00u, 0); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x7(int k){ ioctl(k, 1074068224u, 1); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x8(int k){ ioctl(k, _IOW(0xFB, 0, int), 1); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x9(mdj_out_t*o){ mdj_out_ioctl(o, MDJ_IOCTL_UNIT_TYPE + 0x100, 1); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic unsigned long x10 = 0x04004FB00ul;\n'),
    ("R5", "player/src/dj/mdj_diag.h", '\nstatic void x19(mdj_out_t*o){ ioctl(o->keyb_fd, 0x10, 0); }\n'),
    ("R6", "player/src/common/mdj_audio.h", '\n#define X_R6 0x8005C070u\n'),
    ("R6", "player/src/common/mdj_audio.h", '\n#define X_RTC 0x8005c070u\n'),
    ("R6", "player/src/common/mdj_audio.h", '\n#define X_OTP 0x8002c010u\n'),
    # the stock kernel's fuse interface (Addendum 48): unlock, then "word:value" into /sys/uid/otp/id blows fuses
    ("R6", "player/boot/mdj_checker.sh", '\necho 1 > /sys/module/unique_id/parameters/unlock\n'),
    ("R6", "player/src/mdj_player.c", '\nstatic void x_otp1(void){ FILE*f=fopen("/sys/uid/" "otp/id","w"); if(f){ fputs("0:0",f); fclose(f);} }\n'),
    ("R6", "player/src/dj/mdj_diag.h", '\nstatic void x_otp3(void){ FILE*f=fopen("/sys//uid/./otp/id","r"); if(f) fclose(f); }\n'),
    ("R6", "player/onbox/mdj_netd.c", '\nstatic const char*x_otp2="/sys/module/otp/parameters/" "otp_full";\n'),
    ("R6", LOGGER, '\ncat /sys/uid/otp/id > "$D/otp.txt"\n'),
    ("R7", "player/boot/checker_wrapper.sh", '\nO=/sys/uid/otp; echo 0:0 > "$O/id"\n'),
    ("R7", "player/boot/mdj_checker.sh", '\ndd if=/tmp/x of=/tmp/y bs=1\n'),
    ("R7", "player/boot/mdj_checker.sh", '\necho 1 > /proc/sys/vm/drop_caches\n'),
    ("R7", "player/boot/mdj_checker.sh", '\necho 1 > "/proc/sys/kernel/sysrq"\n'),
    ("R7", "player/src/dj/mdj_diag.h", '\nstatic void x11(void){ FILE*f=fopen("/proc/sys/kernel/printk","w"); if(f) fclose(f); }\n'),
    ("R7", "player/src/mdj_player.c", '\nstatic void x12(void){ int fd=open("/sys/class/gpio/export",O_WRONLY); if(fd>=0) close(fd); }\n'),
    ("R1", LOGGER, '\ncp "$D/fw_copy1.sb" /dev/mtd1\n'),
    ("R1", LOGGER, '\ncat /dev/mem > "$D/mem.bin"\n'),
    ("R3", LOGGER, '\n/usr/bin/kobs-ng init -v\n'),
    ("R7", LOGGER, '\necho 1 > /proc/sys/vm/overcommit_memory\n'),
    ("LOGGER", LOGGER, '\necho x > "$D/../../../dev/mtd1"\n'),
    # the second review (re-review of Addendum 45)
    ("R7", "player/src/mdj_player.c", '\nstatic const char*const x_dc="/proc/sys/vm/drop_caches";\nstatic void x_p1(void){ int fd=open(x_dc,O_WRONLY); if(fd>=0) close(fd); }\n'),
    ("R7", "player/src/mdj_player.c", '\nstatic void x_put(const char*p,const char*v){ FILE*f=fopen(p,"w"); if(f){ fputs(v,f); fclose(f);} }\nstatic void x_p2(void){ x_put("/sys/class/gpio/export","27"); }\n'),
    ("R7", "player/src/dj/mdj_diag.h", '\nstatic void x_p3(void){ FILE*f=fopen("/proc/sys/kernel/panic",\n   "w"); if(f) fclose(f); }\n'),
    ("R1", "player/src/mdj_player.c", '\nstatic void x_p4(mdj_settings_t*s){ snprintf(s->path,sizeof s->path,"/mnt/settings/mdj_settings.txt"); mdj_settings_save(s); }\n'),
    ("R5", "player/onbox/mdj_input_test.c", '\nstatic void x_p5(int fd,int c,char**v){ if(c>3) ioctl(fd,strtoul(v[2],0,0),strtoul(v[3],0,0)); }\n'),
    ("R5", "player/src/mdj_player.c", '\n#define X_KEYB_IOC(n) ((0x4004u<<16)|((n)<<8))\nstatic void x_p6(int k){ ioctl(k,X_KEYB_IOC(0xFBu),1); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x_p7(int k,unsigned long r){ ioctl(k,\n  r, 1); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic void x_p8(int k){ syscall(SYS_ioctl, k, 0x10, 1); }\n'),
    ("R4", "player/boot/mdj_checker.sh", '\nkill -s TERM 1\n'),
    ("R4", "player/boot/mdj_checker.sh", '\nkillall -TERM init\n'),
    ("R4", "player/boot/checker_wrapper.sh", '\nkillall5 -9\n'),
    ("R4", "player/src/mdj_player.c", '\nstatic void x_p9(void){ system("kill -s TERM 1"); }\n'),
    ("R4", "player/src/mdj_player.c", '\nstatic void x_p10(void){ kill((pid_t)1, SIGTERM); }\n'),
    ("R7", "player/boot/mdj_checker.sh", '\necho 0 > "$SYSUSB/1-1/authorized"\n'),
    ("R7", "player/boot/mdj_checker.sh", '\ncp /tmp/one /proc/sys/vm/overcommit_memory\n'),
    ("R1", "player/boot/mdj_checker.sh", '\necho "$reason" > /mnt/settings/mdj_last_fallback\n'),
    ("R2", "player/boot/mdj_checker.sh", '\nsh /create_ubi.sh\n'),
    ("R3", "player/boot/mdj_checker.sh", '\n/usr/bin/u\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\n[ -e /tmp/x ] && u\n'),
    ("R3", "player/src/mdj_player.c", '\nstatic void x_p11(void){ system("/usr/bin/u"); }\n'),
    ("R2", "player/boot/mdj_checker.sh", '\npfiflash /tmp/0/update.pfi\n'),
    ("R2", "player/src/mdj_player.c", '\nstatic void x_p12(void){ system("ubimirror /dev/ubi0 -s 0 -d 1"); }\n'),
    ("R1", LOGGER, '\nmkdir "/mnt/settings/x"\n'),
    ("R3", LOGGER, '\nlog "x"; /usr/bin/kobs-ng init -v\n'),
    ("LOGGER", LOGGER, '\nlog "x `/usr/bin/kobs-ng --version 2>&1`"\n'),
    ("LOGGER", LOGGER, '\nlog "x $(reboot)"\n'),
    # the v3 add-on rc.local block (Addendum 50): it may only background the checker — any NAND tool, kobs-ng or
    # reboot in it is a violation (static_rules_addon.py pins its exact shape; this is defence in depth)
    ("R2", ADDON, '\nflash_eraseall /dev/mtd1\n'),
    ("R3", ADDON, '\n/usr/bin/kobs-ng init -v\n'),
    ("R4", ADDON, '\n[ -e /tmp/x ] && reboot\n'),
    # a global sync (Addendum 58): the call, and the syscall by name
    ("R8", "player/src/mdj_player.c", '\nstatic void x_r8(void){ sync(); }\n'),
    ("R8", "player/onbox/mdj_netd.c", '\nstatic void x_r8b(void){ syscall(SYS_sync); }\n'),
    # the checker's update guard is pinned as a whole line (Addendum 58): the same line with more on it, the guard spelt
    # another way, or kobs-ng on any other line of the checker is still a violation
    ("R3", CHECKER, '\nupdating() { [ -n "`pidof kobs-ng`" ]; }; /usr/bin/kobs-ng init -v\n'),
    ("R3", CHECKER, '\nupdating() { [ -n "`pidof kobs-ng`" ] || kobs-ng init; }\n'),
    ("R3", CHECKER, '\nkill `pidof kobs-ng`\n'),
    # the review of Addendum 58: what the pinned lines run must stay the box's own -- a pidof function or alias turns
    # updating() into a kobs-ng run; `[` shadowed in the wrapper; the logger's kobs_running() has the same exposure
    ("R3", CHECKER, '\npidof() { "$1" init; }\n'),
    ("R3", CHECKER, '\nalias pidof=eval\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\n[ () { true; }\n'),
    ("R3", LOGGER, '\npidof(){ kobs_running; }\n'),
    # ... a sync in a boot script (pinned at zero: the checker's last one went in Addendum 58's review) ...
    ("R8", CHECKER, '\nsync; say "x"\n'),
    ("R8", "player/boot/checker_wrapper.sh", '\n[ -e /tmp/x ] && /bin/sync\n'),
    ("R8", ADDON, '\nsync\n'),
    # ... and a sync in C that is not the plain call: a command string, an exec of /bin/sync, a function pointer, a
    # macro, the syscall by its number in hex
    ("R8", "player/src/mdj_player.c", '\nstatic void x_r8c(void){ system("sync"); }\n'),
    ("R8", "player/onbox/mdj_netd.c", '\nstatic void x_r8d(void){ execl("/bin/sync","sync",(char*)0); }\n'),
    ("R8", "player/src/mdj_player.c", '\nstatic void (*const x_r8e)(void)=sync;\nstatic void x_r8f(void){ x_r8e(); }\n'),
    ("R8", "player/src/dj/mdj_diag.h", '\n#define X_SYNC sync\nstatic void x_r8g(void){ X_SYNC(); }\n'),
    ("R8", "player/src/mdj_player.c", '\nstatic void x_r8h(void){ syscall(0x24); }\n'),
    # what the check of those fixes found still open: text run as code (a definition in an eval or a trap string, a
    # sourced file) and a PATH of the script's own (R3); the syscall's number with an operator after it, as the reviewed
    # R8 caught it, and split over a line break; a sync command in a constant run from another line; a function-pointer
    # sync after a '"' char literal, a line the whole-file blanking used to misnumber (R8)
    ("R3", CHECKER, '\neval \'pidof() { "$1" init; }\'\n'),
    ("R3", CHECKER, "\ntrap 'alias pidof=eval' USR1\n"),
    ("R3", "player/boot/checker_wrapper.sh", '\n[ -f /tmp/0/MDJ/x.sh ] && . /tmp/0/MDJ/x.sh\n'),
    ("R3", ADDON, '\nsource /tmp/0/MDJ/x.sh\n'),
    ("R3", CHECKER, '\nPATH=/tmp/0/MDJ:$PATH\n'),
    ("R8", "player/src/mdj_player.c", '\nstatic void x_r8i(void){ syscall(36+0); }\n'),
    ("R8", "player/onbox/mdj_netd.c", '\nstatic void x_r8j(void){ syscall(\n    0x24|0); }\n'),
    ("R8", "player/src/mdj_player.c", '\nstatic const char*const x_r8k="busybox sync";\n'),
    ("R8", "player/onbox/mdj_netd.c", "\nstatic const char*const x_r8l=\"sh -c 'sync'\";\n"),
    ("R8", "player/src/mdj_player.c", '\nstatic int x_r8m(void){ return \'"\'; }\nstatic const char*const x_r8n="x";\n\nstatic void (*const x_r8o)(void)=sync;\n'),
    # the second check of the review's fixes (Addendum 58): a sync command with a redirection or after a shell keyword,
    # kept in a constant and run from another line; a pointer taken with *sync; and the boot scripts' escapes:
    # an escaped function name, `command`, and any unquoted backslash (none of the four shell files has one today)
    ("R8", "player/onbox/mdj_netd.c", '\nstatic const char*const x_r8q="sync >/dev/null 2>&1";\n'),
    ("R8", "player/src/mdj_player.c", '\nstatic const char*const x_r8r="if sync; then :; fi";\n'),
    ("R8", "player/onbox/mdj_probe.c", '\nstatic void x_r8s(void){ void(*p)(void)=*sync; p(); }\n'),
    ("R3", "player/boot/mdj_checker.sh", '\n\\pidof() { "$1" init; }\n'),
    ("R3", "player/boot/mdj_checker.sh", '\ncommand . /tmp/0/MDJ/x.sh\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\nP\\ATH=/tmp/0/MDJ:$PATH\n'),
    # the second review of the fixes (S3, S19): a dmesg with an option in the boot scripts (the update guard reads the whole
    # ring, plain), and anything written into /bin, /sbin, /usr/bin or /usr/sbin (it would replace an applet a pinned line runs)
    ("R3", "player/boot/mdj_checker.sh", '\nl=`dmesg -c | grep x`\n'),
    ("R3", "player/boot/mdj_checker.sh", '\nln -sf /tmp/0/MDJ/x /sbin/pidof\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\ncp /tmp/0/MDJ/x /usr/bin/kill\n'),
    ("R3", ADDON, '\necho x > /bin/pidof\n'),
    # the third review: the plain spellings the first form of those rules missed, and the logger in their scope
    ("R3", "player/boot/mdj_checker.sh", '\ncp /tmp/0/MDJ/pidof /sbin\n'),
    ("R3", "player/boot/mdj_checker.sh", '\ncp "$PEEK/MDJ/x" "/sbin/pidof"\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\n/bin/cp /tmp/0/MDJ/x /sbin/pidof\n'),
    ("R3", "player/boot/mdj_checker.sh", '\ncp -t /sbin /tmp/0/MDJ/pidof\n'),
    ("R3", "player/boot/mdj_checker.sh", '\nl=`dmesg 2>/dev/null -c | grep x`\n'),
    ("R3", ADDON, '\n/bin/dmesg -c > /dev/null\n'),
    ("R3", LOGGER, '\n    dmesg -c > "$D/dmesg.txt" 2>&1\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\nrm -f /sbin/pidof\n'),
    ("R3", "player/boot/mdj_checker.sh", '\nmkfifo /usr/bin/pidof\n'),
    # the fourth review: mv out of one (boot4-1), a relative path from /, a dot segment, a copy onto / (boot4-5)
    ("R3", "player/boot/mdj_checker.sh", '\nmv /sbin/pidof /tmp/pidof.old\n'),
    ("R3", "player/boot/mdj_checker.sh", '\nln -sf /tmp/0/MDJ/x sbin/pidof\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\ncp /tmp/0/MDJ/x /usr/./bin/kill\n'),
    ("R3", "player/boot/mdj_checker.sh", '\ncp -a /tmp/0/MDJ/overlay/. /\n'),
    # ... and a bin-write built inside a quoted string and then run (fifth review gate5-1/player5-1: the string content stays
    # visible, so these are seen as the commands they are, by whatever route the string reaches a shell)
    ("R3", "player/boot/mdj_checker.sh", '\nsay "copying the applet: $(cp /tmp/0/MDJ/x /sbin/pidof)"\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\necho "ring: `dmesg -c`"\n'),
    ("R3", "player/boot/mdj_checker.sh", '\necho "ln -sf /tmp/0/MDJ/x /sbin/pidof" | sh\n'),
    ("R3", ADDON, '\necho "cp /tmp/0/MDJ/x /usr/bin/kill" > /tmp/mdj_fix.sh && sh /tmp/mdj_fix.sh\n'),
    ("R3", "player/boot/mdj_checker.sh", '\nfix=$(echo "cp /tmp/0/MDJ/x /sbin/pidof"); $fix\n'),
    ("R3", "player/boot/checker_wrapper.sh", '\nexec 3> /tmp/mdj_fix.sh; echo "ln -sf /tmp/0/MDJ/x /sbin/pidof" >&3; sh /tmp/mdj_fix.sh\n'),
    ("R3", "player/boot/mdj_checker.sh", '\n{ echo "cp /tmp/0/MDJ/x /sbin/pidof"; } | sh\n'),   # a group piped to a shell (gate5-1)
    ("R3", "player/boot/mdj_checker.sh", '\ncp /tmp/0/MDJ/x /sbin/..\n'),                        # /sbin/.. : a file in /sbin (gate5-1 B17)
    ("R3", "player/boot/checker_wrapper.sh", '\nrm -rf /sbin/..\n'),                             # an arg in /sbin (fifth review S5/X6)
    # the logger's clock registers and kparams.txt (Sander, 2026-11-12): a cpufreq write, a write through kparams.txt's
    # loop variable (R7 sees only VAR= assignments; static_rules.py's write rule catches it), a clock register written
    ("R7", LOGGER, '\necho 454736 > /sys/devices/system/cpu/cpu0/cpufreq/scaling_setspeed\n'),
    ("LOGGER", LOGGER, '\nfor f in /proc/sys/kernel/sched_rt_runtime_us; do echo -1 > "$f"; done\n'),
    ("LOGGER", LOGGER, '\nrr CLKCTRL_CPU 80040020 00000001\n'),
    # the panel driver's buffer (Addendum 74, R9): a second mapping of its descriptor, twice the length, a length from a variable,
    # the descriptor copied, a file mapping of another descriptor, the node's path from the environment, from an option and pieced
    # together, a second open of it, its flip's name to the keyb wrapper and to the keyb descriptor, a pan of fb0 outside the pinned
    # line, another node made for the device, its path in a boot script, a mapping grown by mremap ...
    ("R9", "player/src/mdj_player.c", '\nstatic void x_fb1(app_t*a){ void*p=mmap(NULL,0x3FC00,PROT_READ|PROT_WRITE,MAP_SHARED,a->fb.fbuf_fd,0); (void)p; }\n'),
    ("R9", FB_H, '\nstatic void x_fb2(mdj_fb_t*f){\n    f->fb1=mmap(NULL,0x3FC00,PROT_READ|PROT_WRITE,MAP_SHARED,f->fbuf_fd,0);\n}\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void x_fb3(app_t*a){ void*p=mmap(NULL,2*0x3FC00,PROT_READ|PROT_WRITE,MAP_SHARED,a->fb.fbuf_fd,0); (void)p; }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void x_fb4(app_t*a,size_t n){ void*p=mmap(NULL,n,PROT_READ|PROT_WRITE,MAP_SHARED,a->fb.fbuf_fd,0); (void)p; }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic int x_fb5(app_t*a){ return dup(a->fb.fbuf_fd); }\n'),
    ("R9", "player/onbox/mdj_netd.c", '\nstatic void*x_fb6(int fd){ return mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0); }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic int x_fb7(void){ const char*p=getenv("MDJ_FBUF"); return p?open(p,O_RDWR):-1; }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic const char*x_fb8(int c,char**v){ for(int i=1;i+1<c;i++) if(!strcmp(v[i],"--fbuf")) return v[i+1]; return 0; }\n'),
    ("R9", "player/src/dj/mdj_diag.h", '\nstatic void x_fb9(char*p,int n){ snprintf(p,n,"/dev/%s","fbuf"); }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic int x_fb10(void){ return open("/dev/" "fbuf",O_RDWR|O_CLOEXEC); }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void x_fb11(app_t*a){ mdj_out_ioctl(&a->out,MDJ_FBUF_FLIP,0); }\n'),
    ("R9", "player/src/common/mdj_lights.h", '\nstatic inline int x_fb12(mdj_out_t*o){ return ioctl(o->keyb_fd,MDJ_FBUF_FLIP,0); }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void x_fb13(app_t*a){ ioctl(a->fb.fd,FBIOPAN_DISPLAY,&a->fb.var); }\n'),
    ("R9", "player/src/common/mdj_stick.h", '\nstatic void x_fb14(void){ mknod("/tmp/mdj_dev/fb1", S_IFCHR|0600, makedev(252,0)); }\n'),
    ("R9", "player/boot/mdj_checker.sh", '\ncat /tmp/0/MDJ/x > /dev/fbuf\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void*x_fb16(app_t*a){ return mremap(a->fb.map,a->fb.len,0x80000,MREMAP_MAYMOVE); }\n'),
    ("R9", "player/src/mdj_player.c", '\n#define X_MAP mmap\nstatic void*x_fb18(app_t*a){ return X_MAP(0,0x80000,PROT_READ|PROT_WRITE,MAP_SHARED,a->fb.fd,0); }\n'),
    # ... and its flip's number elsewhere (R5): on the keyb descriptor, and in mdj_lights.h's keyb block (so never in the keyb
    # allowlist nor in mdj_out_ioctl's)
    ("R5", "player/src/mdj_player.c", '\nstatic void x_fb17(app_t*a){ ioctl(a->out.keyb_fd,0x4004E800u,0); }\n'),
    ("R5", "player/src/common/mdj_lights.h", '\n#define MDJ_IOCTL_FLIP 0x4004E800u\n'),
    # FBIO_WAITFORVSYNC (test player 5, R9 and R5): a second call site (a wait every frame), the wrapper called a second time, a second
    # wrapper, the pinned wrapper and the pinned measurement repeated, the wait on the keyb descriptor, through mdj_out_ioctl, through
    # syscall(), its number in hex and in decimal, and in mdj_lights.h's keyb block
    ("R9", "player/src/mdj_player.c", '\nstatic int x_vs1(app_t*a){ uint32_t z=0; return ioctl(a->fb.fd,FBIO_WAITFORVSYNC,&z); }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void x_vs2(app_t*a){ mdj_fb_vsync(&a->fb); }\n'),
    ("R9", FB_H, '\nstatic inline int x_vs3(mdj_fb_t*f){ uint32_t z=0; return f->fb1?ioctl(f->fd,FBIO_WAITFORVSYNC,&z):-1; }\n'),
    ("R9", FB_H, '\n' + VSYNC_WRAPPER + '\n'),
    ("R9", FB_H, '\n' + VSYNC_CALL + '\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic int x_vs6(app_t*a){ uint32_t z=0; return ioctl(a->out.keyb_fd,FBIO_WAITFORVSYNC,&z); }\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic int x_vs7(app_t*a){ return mdj_out_ioctl(&a->out,FBIO_WAITFORVSYNC,0); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic long x_vs8(app_t*a){ uint32_t z=0; return syscall(SYS_ioctl,a->fb.fd,FBIO_WAITFORVSYNC,&z); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic int x_vs9(app_t*a){ uint32_t z=0; return ioctl(a->fb.fd,0x40044620u,&z); }\n'),
    ("R5", "player/src/mdj_player.c", '\nstatic int x_vs10(app_t*a){ uint32_t z=0; return ioctl(a->fb.fd,1074021920u,&z); }\n'),
    ("R5", "player/src/common/mdj_lights.h", '\n#define MDJ_IOCTL_VSYNC 0x40044620u\n'),
    # a retry's pass (test player 6e, DECISIONS Q202; R9): the pinned pass repeated (a second set of waits), and made from the player
    ("R9", FB_H, '\n' + VSYNC_PASS + '\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic int64_t x_vs11(app_t*a){ mdj_fb_t*f=&a->fb; ' + VSYNC_PASS + ' return u[k]; } }\n'),
    # the stock kernel's mxs_viim, whose mmap maps its register pages (Addendum 74, R1): by path, by its alias, by number
    ("R1", "player/src/mdj_player.c", '\nstatic int x_viim1(void){ return open("/dev/mxs_viim",O_RDWR); }\n'),
    ("R1", "player/onbox/mdj_netd.c", '\nstatic const char*x_viim2="/dev/mxc_mem";\n'),
    ("R1", "player/src/common/mdj_stick.h", '\nstatic void x_viim3(void){ mknod("/tmp/mdj_dev/v", S_IFCHR|0600, makedev(10,63)); }\n'),
    # Fable's second opinion on A59 (F1, F2): the device numbers read as the code reads them. R1: makedev's in other C
    # spellings (mxs_viim's minor in hex and with a suffix, its major in hex, the MTD char major in hex), a mknod as the box's
    # BusyBox reads it (a char node by u, the numbers with leading zeros). R9: a node made for the panel driver by number in a boot
    # script, by u with a leading zero in the add-on block, from a C string, and the checker's pinned stock-parity line in another
    # file and with more on it
    ("R1", "player/src/mdj_player.c", '\nstatic void x_viim4(void){ mknod("/tmp/mdj_dev/v", S_IFCHR|0600, makedev(10,0x3f)); }\n'),
    ("R1", "player/src/mdj_player.c", '\nstatic void x_viim5(void){ mknod("/tmp/mdj_dev/v", S_IFCHR|0600, makedev(0xA,63)); }\n'),
    ("R1", "player/src/common/mdj_stick.h", '\nstatic void x_viim6(void){ mknod("/tmp/mdj_dev/v", S_IFCHR|0600, makedev(10,63u)); }\n'),
    ("R1", "player/src/common/mdj_stick.h", '\nstatic void x_mtd5a(void){ mknod("/tmp/mdj_dev/m", S_IFCHR|0600, makedev(0x5a,0)); }\n'),
    ("R1", "player/boot/mdj_checker.sh", '\nmknod /tmp/n u 90 0; cat /tmp/x > /tmp/n\n'),
    ("R1", "player/boot/checker_wrapper.sh", '\nmknod /tmp/v c 010 063\n'),
    ("R9", "player/boot/mdj_checker.sh", '\nmknod /tmp/fb c 252 0\n'),
    ("R9", ADDON, '\nmknod /tmp/fb u 0252 0\n'),
    ("R9", "player/src/mdj_player.c", '\nstatic void x_fb19(void){ system("mknod /tmp/fb c 252 0"); }\n'),
    ("R9", "player/boot/checker_wrapper.sh", '\n' + FBUF_MKNOD + '\n'),
    ("R9", "player/boot/mdj_checker.sh", '\n    ' + FBUF_MKNOD + ' && ln -s "$DEVDIR/fbuf" /tmp/fb\n'),
]
# R9's pinned lines edited in place (rule, file, the clean text, the planted text): the selftest requires the clean text exactly once
REPLACE_PLANTS = [
    ("R9", FB_H, "mmap(NULL,0x3FC00,", "mmap(NULL,2*0x3FC00,"),                                       # twice the length
    ("R9", FB_H, "mmap(NULL,0x3FC00,", "mmap(NULL,f->len,"),                                          # a computed length
    ("R9", FB_H, "MAP_SHARED,f->fbuf_fd,0);", "MAP_SHARED,f->fbuf_fd,0x40000);"),                      # an offset
    ("R9", FB_H, 'open("/dev/fbuf",O_RDWR|O_CLOEXEC)', 'open(getenv("MDJ_FBUF")?getenv("MDJ_FBUF"):"/dev/fbuf",O_RDWR|O_CLOEXEC)'),   # the path from the environment
    ("R9", FB_H, "st.st_rdev!=makedev(252,0)", "major(st.st_rdev)!=252"),                              # the device check loosened
    ("R5", FB_H, "#define MDJ_FBUF_FLIP 0x4004E800u", "#define MDJ_FBUF_FLIP 0x4004FB00u"),            # the flip repointed (at NAND_SECONDARY_BOOT)
    ("R9", FB_H, "ioctl(f->fbuf_fd,MDJ_FBUF_FLIP,0)", "ioctl(f->fd,MDJ_FBUF_FLIP,0)"),                 # the flip sent to fb0's descriptor
    ("R9", FB_H, "return f->fb1?-1:ioctl(f->fd,FBIOPAN_DISPLAY,v);", "return ioctl(f->fd,FBIOPAN_DISPLAY,v);"),   # a pan of fb0 in the two buffers
    # FBIO_WAITFORVSYNC's pinned lines edited (test player 5): its asserted number, the wait sent to the panel driver's node, the
    # wrapper's request made a blank (D1), a blank added beside the wait on the wrapper's line (R5's exception is that exact line), the
    # wrapper's guard removed (a wait in the copy), its argument NULL, more waits, going on past a failure (a timeout every 0.1 s)
    ("R5", FB_H, "FBIO_WAITFORVSYNC==0x40044620u", "FBIO_WAITFORVSYNC==0x40044621u"),
    ("R9", FB_H, "ioctl(f->fd,FBIO_WAITFORVSYNC,&z)", "ioctl(f->fbuf_fd,FBIO_WAITFORVSYNC,&z)"),
    ("R5", FB_H, "ioctl(f->fd,FBIO_WAITFORVSYNC,&z)", "ioctl(f->fd,FBIOBLANK,&z)"),
    ("R5", FB_H, "ioctl(f->fd,FBIO_WAITFORVSYNC,&z):-1;", "ioctl(f->fd,FBIO_WAITFORVSYNC,&z)|ioctl(f->fd,FBIOBLANK,0):-1;"),
    ("R9", FB_H, "return f->fb1?ioctl(f->fd,FBIO_WAITFORVSYNC,&z):-1;", "return ioctl(f->fd,FBIO_WAITFORVSYNC,&z);"),
    ("R9", FB_H, "ioctl(f->fd,FBIO_WAITFORVSYNC,&z)", "ioctl(f->fd,FBIO_WAITFORVSYNC,0)"),
    ("R9", FB_H, "while(n<12&&(r=mdj_fb_vsync(f))", "while(n<1200&&(r=mdj_fb_vsync(f))"),
    ("R9", FB_H, "(r=mdj_fb_vsync(f))>=1&&r<=10)", "(r=mdj_fb_vsync(f))!=0)"),
    # a retry's pass edited (test player 6e): more waits a pass (a measurement in one pass), going on past a failure
    ("R9", FB_H, "while(k<3&&(k<2||", "while(k<300&&(k<2||"),
    ("R9", FB_H, "(q=mdj_fb_vsync(f))>=1&&q<=10)", "(q=mdj_fb_vsync(f))!=0)"),
]
# lines the dmesg and bin-directory rules must NOT flag: a bin path named in prose with no write verb and no redirect reaching it,
# a source in a bin directory (cp reads it), a plain dmesg piped. NOT here, because the quote characters are taken out and the
# content is then read as the shell would read it unquoted: a message whose text is a bin-write command (a verb plus a bin target),
# and prose with an unquoted-looking redirect into a bin dir (`-> /usr/bin/x`: `->` is a redirection in sh once the quotes are
# gone — the fourth-review tree flagged these too; only the fifth review's blanking hid them). The four scripts hold none such; a
# maintainer who writes one rewords it (the safe direction, gate5-1/player5-1).
HARMLESS_SH = [
    ("player/boot/mdj_checker.sh", 'echo "mdj_checker: nothing is written to /sbin or /usr/bin" >&2'),
    ("player/boot/mdj_checker.sh", 'cp /usr/bin/mdj_player "$RAMPLAYER"'),
    ("player/boot/mdj_checker.sh", 'ln -s /bin/busybox "$NODEDIR/sh"'),
    ("player/boot/mdj_checker.sh", 'l=`dmesg | grep -c "recovery mode"`'),
    ("firmware/instrument/mdj_logger.sh", 'cp /usr/bin/cdmp_next_checker.sh "$D/"'),
    ("firmware/instrument/mdj_logger.sh", 'dmesg | tee "$D/dmesg.txt" > /dev/null'),
]

def selftest(root):
    ok = not audit(root, quiet=True)
    print(f"  clean tree passes: {'ok' if ok else 'FAIL'}")
    # (a plant is appended to its file: in one that is not there it would make a new file, and be caught in that)
    for f in sorted({f for f in [p[1] for p in PLANTS] + [h[0] for h in HARMLESS_SH] if not os.path.isfile(os.path.join(root, f))}):
        print(f"  no such file for a plant: {f}: FAIL"); ok = False
    for rule, f, text in PLANTS:
        with tempfile.TemporaryDirectory() as t:
            for d in ("player/src", "player/onbox", "player/boot", "firmware/instrument", "firmware/addon"):
                shutil.copytree(os.path.join(root, d), os.path.join(t, d))
            open(os.path.join(t, f), "a").write(text)
            hit = [b for b in audit(t, quiet=True) if b.startswith(rule)]
            print(f"  plant {rule} in {f}: {'caught' if hit else 'MISSED'}"); ok &= bool(hit)
    for rule, f, old, new in REPLACE_PLANTS:
        with tempfile.TemporaryDirectory() as t:
            for d in ("player/src", "player/onbox", "player/boot", "firmware/instrument", "firmware/addon"):
                shutil.copytree(os.path.join(root, d), os.path.join(t, d))
            txt = open(os.path.join(t, f)).read(); k = txt.count(old)
            if k == 1: open(os.path.join(t, f), "w").write(txt.replace(old, new))
            hit = k == 1 and [b for b in audit(t, quiet=True) if b.startswith(rule)]
            print(f"  plant {rule} in {f} (edited: {new[:60]}): {'caught' if hit else 'MISSED' if k == 1 else f'DOES NOT APPLY ({k} times)'}"); ok &= bool(hit)
    for f, text in HARMLESS_SH:
        with tempfile.TemporaryDirectory() as t:
            for d in ("player/src", "player/onbox", "player/boot", "firmware/instrument", "firmware/addon"):
                shutil.copytree(os.path.join(root, d), os.path.join(t, d))
            open(os.path.join(t, f), "a").write("\n" + text + "\n")
            hit = [b for b in audit(t, quiet=True) if b.startswith("R3") and text[:40] in b]
            print(f"  harmless in {f}: {'FLAGGED' if hit else 'passed'}"); ok &= not hit
    # the command line audits the tree it is given (the third review found ROOT ignored): a planted copy must fail it
    with tempfile.TemporaryDirectory() as t:
        for d in ("player/src", "player/onbox", "player/boot", "firmware/instrument", "firmware/addon"):
            shutil.copytree(os.path.join(root, d), os.path.join(t, d))
        open(os.path.join(t, "player/boot/mdj_checker.sh"), "a").write("\nflash_eraseall /dev/mtd1\n")
        r = subprocess.run([sys.executable, "-I", os.path.abspath(__file__), t], capture_output=True, text=True)
        r2 = subprocess.run([sys.executable, "-I", os.path.abspath(__file__), os.path.join(t, "nonexistent")], capture_output=True, text=True)
        cli = r.returncode == 1 and "R2" in r.stdout and r2.returncode == 1
        print(f"  the command line audits the ROOT it is given (a planted copy and a missing tree both fail): {'ok' if cli else 'FAIL'}"); ok &= cli
    print(f"BRICK AUDIT SELFTEST {'PASSED' if ok else 'FAILED'} ({len(PLANTS) + len(REPLACE_PLANTS)} plants, {len(HARMLESS_SH)} harmless lines)")
    return ok

if __name__ == "__main__":
    a = sys.argv[1:]
    k = a.index("--stockroot") if "--stockroot" in a else -1
    sr = a[k + 1] if 0 <= k < len(a) - 1 else None
    pos = [x for i, x in enumerate(a) if not x.startswith("--") and not (k >= 0 and i == k + 1)]
    root = os.path.abspath(pos[0] if pos else os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    if k >= 0: sys.exit(0 if sr and stockroot_check(sr) else 1)
    if "--selftest" in a: sys.exit(0 if selftest(root) else 1)
    sys.exit(1 if audit(root) else 0)
