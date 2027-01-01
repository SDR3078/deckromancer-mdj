#!/usr/bin/env python3
"""syscall_audit.py — every syscall the ARM binaries issue must exist on the box's Linux 2.6.31, OR be one
musl 1.2.5 falls back from on -ENOSYS (FINDINGS Addendum 41). Traces mdj_player (sim), mdj_probe and mdj_netd
under qemu-arm with QEMU_STRACE, takes the union of syscall names, and checks each against the 2.6.31 ARM EABI
table, less the slots Gemini's own kernel leaves empty (NI_STOCK, from its sys_call_table: FINDINGS Addendum 75, where
ppoll, empty there, made the third test player's beat thread spin on the unit while this audit and qemu passed it). The box runs a 2009 kernel; our static binaries are built with a 2020s musl that is 64-bit-time — the
point of this audit is that the only thing it reaches for that 2.6.31 lacks is clock_gettime64, which musl
retries as the legacy clock_gettime (ARM 263, present since 2.6.12). Exit code = count of unexpected syscalls and forbidden calls, or
of the --extra traces refused (below); 2 for a usage error.
It also reads every traced call with its arguments for what SAFETY C1-C4 and D3 forbid (FINDINGS Addendum 49: the
shim checks only the host build): no reboot, module, swap, kexec, pivot_root or acct call; no sync or syncfs (the review
of Addendum 58: on 2.6.31 a sync commits every mounted UBIFS, the stock app's settings among them; brick_audit.py R8 is
the static rule); no open of an MTD, UBI or memory device; no write-open under /proc or /sys; no open of the kernel's
fuse interface at all; no mknod of an MTD major (31, 90); no mount of a NAND filesystem. Its parser is self-tested on
planted calls first.
Addendum 53 adds two traces: the player's LINK session (the other player's stick served and read over loopback TCP, the file
service thread, the UDP socket) and link_test (beacons, ping/pong, the file service), so the LINK port's calls are in the union.
Addendum 55 adds plnet_test (the Pro DJ Link sockets with receive times, the beat thread's pipe and timed waits) and, with --extra, the
strace of the player's Pro DJ Link session on a real network (tests/prolink_interop.py --arm: two namespaces, qemu-arm -strace -D FILE).
An --extra trace that adds nothing to the audit (missing or unreadable, empty, or with no traced call in it: qemu's own error line) fails
it, each with its own message, before any session is traced (Addendum 58 seventh review gate-9: an empty one passed silently, a missing
one failed with a traceback). --selftest (no qemu, no binary) checks the parser's plants, runs the audit itself on planted --extra traces,
gives it four malformed command lines (the exit 2 above), and holds the table to the stock kernel's empty slots, the list pinned whole
since Addendum 75 §17, with planted lists it must refuse. What its summary line pins, and what it does not, is in selftest()'s
docstring; the check's text in docs/gate-checks.md says the same, and no more than its fix round and fix-up round measured.
usage: syscall_audit.py PLAYER.armv5 PROBE.armv5 NETD.armv5 REAL_DIR [LINK_TEST.armv5 [PLNET_TEST.armv5]] [--extra NAME=STRACE_FILE ...] [--pdb EXPORT.pdb]
       syscall_audit.py --selftest"""
import os, re, shutil, subprocess, sys, tempfile, time, signal

# 2.6.31 ARM EABI syscall names (through perf_event_open, the last added in 2.6.31):
P = set("""restart_syscall exit fork read write open close creat link unlink execve chdir mknod chmod lchown lseek
getpid mount umount setuid getuid ptrace alarm pause utime access nice sync kill rename mkdir rmdir dup pipe times
brk setgid getgid signal geteuid getegid acct umount2 ioctl fcntl setpgid umask chroot ustat dup2 getppid getpgrp
setsid sigaction setreuid setregid sigsuspend sigpending sethostname setrlimit getrlimit getrusage gettimeofday
settimeofday getgroups setgroups select symlink readlink uselib swapon reboot munmap truncate ftruncate fchmod
fchown getpriority setpriority statfs fstatfs syslog setitimer getitimer stat lstat fstat vhangup wait4 swapoff
sysinfo fsync sigreturn clone setdomainname uname adjtimex mprotect sigprocmask init_module delete_module quotactl
getpgid fchdir bdflush sysfs personality setfsuid setfsgid _llseek getdents _newselect flock msync readv writev
getsid fdatasync _sysctl mlock munlock mlockall munlockall sched_setparam sched_getparam sched_setscheduler
sched_getscheduler sched_yield sched_get_priority_max sched_get_priority_min sched_rr_get_interval nanosleep mremap
setresuid getresuid poll nfsservctl setresgid getresgid prctl rt_sigreturn rt_sigaction rt_sigprocmask rt_sigpending
rt_sigtimedwait rt_sigqueueinfo rt_sigsuspend pread64 pwrite64 chown getcwd capget capset sigaltstack sendfile vfork
ugetrlimit mmap2 truncate64 ftruncate64 stat64 lstat64 fstat64 lchown32 getuid32 getgid32 geteuid32 getegid32
setreuid32 setregid32 getgroups32 setgroups32 fchown32 setresuid32 getresuid32 setresgid32 getresgid32 chown32
setuid32 setgid32 setfsuid32 setfsgid32 getdents64 pivot_root mincore madvise fcntl64 gettid readahead setxattr
lsetxattr fsetxattr getxattr lgetxattr fgetxattr listxattr llistxattr flistxattr removexattr lremovexattr
fremovexattr tkill sendfile64 futex sched_setaffinity sched_getaffinity io_setup io_destroy io_getevents io_submit
io_cancel exit_group lookup_dcookie epoll_create epoll_ctl epoll_wait remap_file_pages set_tid_address timer_create
timer_settime timer_gettime timer_getoverrun timer_delete clock_settime clock_gettime clock_getres clock_nanosleep
statfs64 fstatfs64 tgkill utimes arm_fadvise64_64 pciconfig_iobase pciconfig_read pciconfig_write mq_open mq_unlink
mq_timedsend mq_timedreceive mq_notify mq_getsetattr waitid socket bind connect listen accept getsockname getpeername
socketpair send sendto recv recvfrom shutdown setsockopt getsockopt sendmsg recvmsg semop semget semctl msgsnd msgrcv
msgget msgctl shmat shmdt shmget shmctl add_key request_key keyctl semtimedop vserver ioprio_set ioprio_get
inotify_init inotify_add_watch inotify_rm_watch mbind get_mempolicy set_mempolicy openat mkdirat mknodat fchownat
futimesat fstatat64 unlinkat renameat linkat symlinkat readlinkat fchmodat faccessat pselect6 ppoll unshare
set_robust_list get_robust_list splice sync_file_range tee vmsplice move_pages getcpu epoll_pwait kexec_load
utimensat signalfd timerfd_create eventfd fallocate timerfd_settime timerfd_gettime signalfd4 eventfd2 epoll_create1
dup3 pipe2 inotify_init1 preadv pwritev rt_tgsigqueueinfo perf_event_open""".split())
# ... less the ones Gemini's own kernel leaves empty (FINDINGS Addendum 75). Its sys_call_table, read from the stock vmlinux through
# its kallsyms (the firmware review of Addendum 58: re_work/stock/kernel/syscall_table.txt, 368 slots), sends these EABI numbers to
# sys_ni_syscall (-ENOSYS): ppoll, pselect6 and epoll_pwait, which ARM wired only in 2.6.32; the calls only the old ABI had (alarm,
# utime, signal, the old umount, getrlimit and select); and those of options its configuration leaves out (process accounting, swap,
# quotas, oprofile, PCI, POSIX message queues, NUMA, kexec, perf). The table above lists 2.6.31's names by number, and had them all: the
# third test player's beat thread waited in ppoll, which failed at once on the unit and never slept (~60 % of the CPU, the sound
# stuttering), while this audit passed it, and so did qemu-user, which implements ppoll on the build machine's kernel.
NI_STOCK = {"alarm": 27, "utime": 30, "signal": 48, "acct": 51, "umount": 22, "getrlimit": 76, "select": 82, "swapon": 87, "swapoff": 115,
            "quotactl": 131, "lookup_dcookie": 249, "pciconfig_iobase": 271, "pciconfig_read": 272, "pciconfig_write": 273, "mq_open": 274,
            "mq_unlink": 275, "mq_timedsend": 276, "mq_timedreceive": 277, "mq_notify": 278, "mq_getsetattr": 279, "vserver": 313,
            "mbind": 319, "get_mempolicy": 320, "set_mempolicy": 321, "pselect6": 335, "ppoll": 336, "move_pages": 344, "epoll_pwait": 346,
            "kexec_load": 347, "perf_event_open": 364}
# ... pinned whole (Addendum 75 §17: the verifier of test player 4 renamed alarm to vhangup above, a 2.6.31 call nothing traced makes, and
# the selftest, the table's leg and its count of 296 all still passed while the audit allowed alarm again): the sorted name/number pairs
# of the list as it was built from the stock kernel's sys_call_table, checked against re_work/stock/kernel/syscall_table.txt with the ARM
# numbers of the kernel's own unistd headers (EABI and old ABI; signal, in neither, at 48, its number in i386's table, which ARM's low
# numbers follow): each of these slots is sys_ni_syscall there, and no other name of the table above has an empty slot. The selftest
# holds NI_STOCK to it, runs its planted lists through the same check, and prints NI_STOCK's own pairs on the table's line, which a gate
# leg pins word for word.
NI_STOCK_PINNED = ("acct 51, alarm 27, epoll_pwait 346, get_mempolicy 320, getrlimit 76, kexec_load 347, lookup_dcookie 249, mbind 319, "
                   "move_pages 344, mq_getsetattr 279, mq_notify 278, mq_open 274, mq_timedreceive 277, mq_timedsend 276, mq_unlink 275, "
                   "pciconfig_iobase 271, pciconfig_read 272, pciconfig_write 273, perf_event_open 364, ppoll 336, pselect6 335, quotactl 131, "
                   "select 82, set_mempolicy 321, signal 48, swapoff 115, swapon 87, umount 22, utime 30, vserver 313")
P2631 = frozenset(P)                                   # the 2.6.31 table as written above, before the empty slots come out (the planted lists start from it)
P -= set(NI_STOCK)
# musl 1.2.5 issues these on a time64 build and retries the legacy call on -ENOSYS (verified in its source); each with that legacy call,
# which must be one the box has (Addendum 75: pselect6_time64, ppoll_time64, mq_timedsend_time64 and mq_timedreceive_time64 were here,
# though the calls they fall back to are empty on the box, and recvmmsg_time64 and io_pgetevents_time64, whose are not in 2.6.31 at all):
LEGACY = {"clock_gettime64": "clock_gettime", "clock_settime64": "clock_settime", "clock_getres_time64": "clock_getres",
          "clock_nanosleep_time64": "clock_nanosleep", "timer_gettime64": "timer_gettime", "timer_settime64": "timer_settime",
          "timerfd_gettime64": "timerfd_gettime", "timerfd_settime64": "timerfd_settime", "utimensat_time64": "utimensat",
          "futex_time64": "futex", "sched_rr_get_interval_time64": "sched_rr_get_interval", "semtimedop_time64": "semtimedop",
          "rt_sigtimedwait_time64": "rt_sigtimedwait",
          # stat(): src/stat/fstatat.c tries statx (ARM 397, Linux 4.11) when the kernel's stat struct has 32-bit times (ARM),
          # and on -ENOSYS takes fstatat_kstat -> SYS_fstatat = fstatat64 (ARM 327, Linux 2.6.16; src/internal/syscall.h maps it).
          # First traced in Addendum 53 (the LINK file service stats what it serves); the device path stat()s at start-up anyway.
          "statx": "fstatat64"}
FALLBACK = set(LEGACY)
PINNED_NAMES = frozenset(x.split()[0] for x in NI_STOCK_PINNED.split(", "))
# the planted lists the table check must refuse (Addendum 75 §17), each NI_STOCK with alarm changed: the verifier's rename, a misspelling
# (a name that is no 2.6.31 call: only the table's count of 296 caught it before) and a renumbering (the pairs are pinned, not the names alone)
TABLE_PLANTS = (("alarm renamed vhangup", "vhangup", 27), ("alarm misspelt alarmx", "alarmx", 27), ("alarm renumbered 28", "alarm", 28))


def ni_pairs(ni):
    """a list of empty slots as its sorted name/number pairs, the way NI_STOCK_PINNED and the table's line write them"""
    return ", ".join(f"{n} {k}" for n, k in sorted(ni.items()))


def table_wrong(ni, legacy):
    """what is wrong with a list of the stock kernel's empty slots and a set of musl fallbacks, the audit's table being the 2.6.31 one less
    the list, as the module makes it with NI_STOCK (Addendum 75): [] when nothing is. Since its §17 its first rule is that the list be the
    one pinned, pair for pair (the planted lists are caught by that comparison alone)"""
    p = P2631 - set(ni)
    bad = []
    if ni_pairs(ni) != NI_STOCK_PINNED:
        got, want, back = set(ni_pairs(ni).split(", ")), set(NI_STOCK_PINNED.split(", ")), sorted(PINNED_NAMES - set(ni))
        bad.append(f"not the stock kernel's empty slots as pinned: {', '.join(sorted(want - got))} pinned, {', '.join(sorted(got - want))} instead"
                   + (f" (the audit would allow {', '.join(back)} again)" if back else ""))
    bad += sorted(f"{f}->{l}" for f, l in legacy.items() if l not in p)
    bad += [n for n in ("ppoll", "pselect6", "epoll_pwait", "ppoll_time64", "pselect6_time64") if n in p or n in legacy]
    if len(ni) != 30 or len(legacy) != 14:
        bad.append(f"{len(ni)} empty slots, {len(legacy)} fallbacks")
    return bad

DENY = {"reboot", "init_module", "finit_module", "delete_module", "kexec_load", "swapon", "swapoff", "pivot_root", "acct",
        "sync", "syncfs"}
def brick_violations(lines):
    v = []
    for ln in lines:
        m = re.match(r"\d+ ([a-z_][a-z0-9_]*)\((.*)", ln)
        if not m: continue
        name, args = m.groups()
        if name in DENY: v.append(ln); continue
        if name in ("open", "openat", "creat"):
            pm = re.search(r'"([^"]*)"', args)
            if not pm: continue
            path = re.sub(r"/(\./)+", "/", re.sub(r"/{2,}", "/", pm.group(1)))
            if re.match(r"/dev/(mtd|ubi)|/dev/k?mem$|/dev/port$", path): v.append(ln)
            elif re.match(r"/sys/uid(/|$)|/sys/module/(otp|unique_id)(/|$)", path): v.append(ln)
            elif re.match(r"/(proc|sys)/", path) and (name == "creat" or re.search(r"O_WRONLY|O_RDWR|O_CREAT|O_TRUNC|O_APPEND", args)):
                v.append(ln)
        elif name in ("mknod", "mknodat") and re.search(r"makedev\((31|90),", args): v.append(ln)
        elif name == "mount" and re.search(r"ubi|mtd|jffs2|yaffs", args): v.append(ln)
    return v

PLANTED = ['1 reboot(0xfee1dead,0x28121969,0x1234567,0) = 0', '1 open("/dev/mtd0",O_RDONLY) = 3',
           '1 openat(AT_FDCWD,"/dev//mem",O_RDWR|O_LARGEFILE) = 3', '1 open("/proc/sys/vm/drop_caches",O_WRONLY) = 3',
           '1 mknod("/tmp/n",S_IFBLK|0600,makedev(31,0)) = 0', '1 mount("ubi0:settings","/tmp/s","ubifs",0,0) = 0',
           '1 open("/sys/uid/./otp/id",O_RDONLY) = 3', '1 init_module(0x1000,4096,"") = 0',
           '1 sync(0,0,0,0,0,0) = 0', '1 syncfs(3) = 0',
           # one for every other name of DENY and every other alternative of the path, device, major and filesystem tests
           # (Addendum 58 eighth review, the fix round's sweep: 7 of DENY's 11 names and 10 of the alternatives had no plant)
           '1 finit_module(3,"",0) = 0', '1 delete_module("mdj",0) = 0', '1 kexec_load(0,0,0,0) = 0',
           '1 swapon("/dev/sda2",0) = 0', '1 swapoff("/dev/sda2") = 0', '1 pivot_root("/new","/old") = 0',
           '1 acct("/tmp/acct") = 0', '1 creat("/proc/sysrq-trigger",0644) = 3', '1 open("/dev/ubi0",O_RDONLY) = 3',
           '1 open("/dev/kmem",O_RDWR) = 3', '1 open("/dev/port",O_RDONLY) = 3',
           '1 open("/sys/module/otp/parameters/x",O_RDONLY) = 3', '1 open("/sys/module/unique_id",O_RDONLY) = 3',
           '1 mknod("/tmp/n2",S_IFBLK|0600,makedev(90,0)) = 0', '1 mount("/dev/mtdblock3","/tmp/s","vfat",0,0) = 0',
           '1 open("/sys/class/leds/mdj/brightness",O_WRONLY) = 3', '1 open("/dev/./mtd1",O_RDONLY) = 3',
           '1 mount("/dev/sda3","/tmp/s","jffs2",0,0) = 0', '1 mount("/dev/sda3","/tmp/s","yaffs2",0,0) = 0',
           # the five alternatives the sweep above still left without a plant (the eighth review's fix-up round, G-chk1-2:
           # only O_WRONLY of the write-open test's five flags, and only mknod() of the two mknod names, had one)
           '1 open("/proc/sys/kernel/panic",O_RDWR) = 3', '1 open("/proc/mdj/new",O_CREAT,0644) = 3',
           '1 open("/sys/kernel/mdj",O_TRUNC) = 3', '1 open("/sys/kernel/mdj_log",O_APPEND) = 3',
           '1 mknodat(AT_FDCWD,"/tmp/n3",S_IFBLK|0600,makedev(31,0)) = 0']
HARMLESS = ['1 open("/proc/self/status",O_RDONLY) = 3', '1 open("/tmp/0/x",O_WRONLY|O_CREAT|O_TRUNC,0644) = 3',
            '1 mknod("/tmp/mdj_dev/sda",S_IFBLK|0600,makedev(8,0)) = 0', '1 mount("/dev/sda1","/tmp/0","vfat",0,0) = 0',
            # an open whose path qemu rendered as a pointer, not a string: skipped, not condemned, or the audit would fail
            # the gate on a line it cannot read (the eighth review's fix-up round, G-chk1-2's sweep: that guard had no plant)
            '1 openat(AT_FDCWD,0x4a2b10,O_RDONLY|O_LARGEFILE) = 3']
assert all(brick_violations([l]) for l in PLANTED) and not any(brick_violations([l]) for l in HARMLESS), "parser self-test"
CALL = re.compile(rb"\d+ ([a-z_][a-z0-9_]*)\(")


def read_trace(name, f):
    """an --extra strace file's syscall names and call lines, and why it adds nothing to the audit, or None: missing or unreadable, empty,
    or no traced call in it (Addendum 58 seventh review gate-9)"""
    try:
        with open(f, "rb") as fh:
            data = fh.read()
    except OSError as e:
        return set(), [], f"{name}: {f} cannot be read ({e.strerror or e}): that session was not traced, so none of its calls is audited"
    names, lines = set(), []
    for ln in data.split(b"\n"):
        m = CALL.match(ln)
        if m: names.add(m.group(1).decode()); lines.append(ln.decode("latin-1"))
    if not data.strip():
        return names, lines, f"{name}: {f} is empty: none of that session's calls is audited"
    if not lines:
        first = data.lstrip().split(b"\n", 1)[0][:100].decode("latin-1")
        return names, lines, f"{name}: {f} has no traced call in its {len(data)} bytes (it begins {first!r}): none of that session's calls is audited"
    return names, lines, None


def selftest():
    """--selftest: the parser's plants, then read_trace() on four planted --extra traces, the audit itself run on them as verify.sh runs
    it but with no binary to trace (the three that add nothing each refused with its own message, the audit failing on them (exit 3)
    before it traces anything; the traced one read), and four malformed command lines.
    Measured by the eighth review's fix round and its fix-up round, which dropped each rule of brick_violations() and each
    alternative of its path, device, flag, major and filesystem tests in turn, removed each name of DENY, dropped read_trace()'s
    three refusals and its result, and loosened the audit's refusal flow and its argument guard (73 edits): 69 fail the selftest,
    49 of them through the module-level assert on PLANTED, which raises an AssertionError rather than printing a FAIL line (the
    count check below prints one when the assert itself is gone).
      - each of these has a plant only it catches, so dropping it fails the selftest: each of DENY's 11 names; /dev/mtd, /dev/ubi,
        /dev/mem, /dev/kmem and /dev/port; /sys/uid, /sys/module/otp and /sys/module/unique_id; a write-open under /proc and one
        under /sys, creat() counted as a write, and each of O_WRONLY, O_RDWR, O_CREAT, O_TRUNC and O_APPEND in that test; open(),
        openat() and creat() as path calls; both normalisations (// and /./); mknod(), mknodat() and both MTD majors; ubi, mtd,
        jffs2 and yaffs in the mount test; and, among the harmless lines, the guard that skips a call whose path qemu rendered as a
        pointer instead of a string, which must not be condemned. (The last five flag and name alternatives and that guard are the
        adversarial checker's G-chk1-2: the claim here used to say "every rule and every alternative" while those six had no plant.)
      - read_trace()'s three refusals (missing or unreadable, empty, no traced call) and its names-and-lines result; the audit's
        refusal of an --extra trace that adds nothing, its exit 3, and that it refuses before it traces or makes its work folder.
      - the argument guard's four arms and the exit 2 the module docstring names: --extra last, --extra without an =, fewer than four
        paths, and no argument at all (the eighth review's critic-3).
    Since Addendum 75 it also checks the 2.6.31 table P and the musl FALLBACK set against the stock kernel's empty slots, on a line of
    its own (a gate leg of its own pins it): none of NI_STOCK's 30 names in P, each of LEGACY's 14 fallbacks to a call in P, and
    ppoll, pselect6, epoll_pwait and their time64 forms in neither. Since its §17 NI_STOCK is pinned whole (the verifier of test
    player 4 renamed alarm to vhangup in it, and the count, the table's size and those three names all still passed while the audit
    allowed alarm again): its sorted name/number pairs must be NI_STOCK_PINNED's, the line prints NI_STOCK's own pairs, and the leg
    pins them word for word; and three planted lists, alarm renamed vhangup, alarm misspelt alarmx and alarm renumbered 28, must each
    be refused by that same check (table_wrong(), which also applies the rules above to the 2.6.31 table as written, P2631, less the
    list), their count on that line and on the summary line: the count of those refused, not of those planted (since release A59,
    FINDINGS Addendum 82 §2: the summary printed how many were planted, so with the count's own guard dropped a plant the check let
    through left that line as it was). Each planted list is caught by the comparison with the pin alone: with it dropped none is. A
    failure there also fails the summary line. NI_STOCK's own check against the pin shows on the table line only, by the pairs it
    prints: the table's leg alone pins it (with NI_STOCK correct, dropping that check changes no line).
    Not pinned, and nothing else is claimed: the rest of the 2.6.31 table, its names beyond those 30 (only how many there are, 296, is
    on the line; the 30 are the slots the stock kernel's sys_call_table sends to sys_ni_syscall, re_work/stock/kernel/syscall_table.txt),
    and the unexpected-syscall count -- the selftest
    has no binary to trace, so it never reaches them (the ARM-gated audit leg does); and the two guards on the
    parser's plants (the module-level assert and the count check below), which are the only 4 of the 73 edits the summary line does
    not see: either one can be dropped while the other still catches a parser regression, so neither alone is pinned, and with both
    dropped a parser regression is unseen as well -- measured, both guards dropped and /dev/port removed from the device test still
    prints the line above (G-chk1-3, which found this paragraph claiming that dropping both was pinned)."""
    fails = 0
    # the table against the stock kernel's empty slots (Addendum 75): none of them in P, each fallback's legacy call in P, the three
    # 2.6.32 calls named, and a trace of each refused by the check the audit makes (unexpected = not in P and not in FALLBACK); since
    # its §17 the list pinned whole (table_wrong), and the planted lists refused by that same check
    tbad = sorted(n for n in NI_STOCK if n in P) + sorted(f"{f}->{l}" for f, l in LEGACY.items() if l not in P)
    tbad += [n for n in ("ppoll", "pselect6", "epoll_pwait", "ppoll_time64", "pselect6_time64") if n in P or n in FALLBACK]
    tbad += table_wrong(NI_STOCK, LEGACY)
    tcaught = [what for what, name, num in TABLE_PLANTS
               if table_wrong({**{n: k for n, k in NI_STOCK.items() if n != "alarm"}, name: num}, LEGACY)]
    if tbad or len(NI_STOCK) != 30 or len(LEGACY) != 14 or len(tcaught) != len(TABLE_PLANTS):
        fails += 1; print(f"  FAIL the 2.6.31 table: {len(NI_STOCK)} empty slots of the stock kernel, {len(LEGACY)} fallbacks; wrong: {tbad}; "
                          f"planted lists refused: {len(tcaught)} of {len(TABLE_PLANTS)} ({', '.join(tcaught)})")
    else:
        print(f"syscall_audit table: none of the stock kernel's {len(NI_STOCK)} empty slots, pinned whole ({ni_pairs(NI_STOCK)}), is in "
              f"the 2.6.31 table of {len(P)} calls; each of the {len(LEGACY)} musl time64 calls allowed falls back to a call in it; "
              f"{len(tcaught)} planted lists refused ({', '.join(tcaught)})")
    caught = sum(bool(brick_violations([l])) for l in PLANTED); passed = sum(not brick_violations([l]) for l in HARMLESS)
    if caught != len(PLANTED) or passed != len(HARMLESS):
        fails += 1; print(f"  FAIL the parser: {caught} of {len(PLANTED)} planted calls caught, {passed} of {len(HARMLESS)} harmless ones passed")
    with tempfile.TemporaryDirectory(prefix="scaudit_self.") as d:
        tr = {n: os.path.join(d, n + ".strace") for n in ("missing", "empty", "nocall", "traced")}    # (missing: never written)
        with open(tr["empty"], "wb"):
            pass
        with open(tr["nocall"], "wb") as fh:
            fh.write(b"qemu-arm-static: Could not open '/w/arm/mdj_player.armv5': No such file or directory\n")
        with open(tr["traced"], "wb") as fh:
            fh.write(b'4242 openat(AT_FDCWD,"/w/stickDA/MDJ/diag",O_RDONLY|O_LARGEFILE|O_DIRECTORY) = 3\n4242 fsync(3) = 0\n4242 exit_group(0)\n')
        want = {"missing": "cannot be read", "empty": "is empty", "nocall": "has no traced call", "traced": None}
        for n, f in tr.items():
            names, lines, why = read_trace(n, f)
            if (why is None) != (want[n] is None) or (why is not None and want[n] not in why):
                fails += 1; print(f"  FAIL read_trace, the {n} trace: {why!r}")
        names, lines, _ = read_trace("traced", tr["traced"])
        if names != {"openat", "fsync", "exit_group"} or len(lines) != 3:
            fails += 1; print(f"  FAIL read_trace, the traced one: {sorted(names)}, {len(lines)} call(s)")
        none = os.path.join(d, "none")                                  # (no binary, no REAL_DIR: the audit must stop before it needs one)
        r = subprocess.run([sys.executable, "-I", "-B", os.path.abspath(__file__), none, none, none, none]
                           + [a for n, f in tr.items() for a in ("--extra", f"{n}={f}")],
                           capture_output=True, text=True, timeout=120, env=dict(os.environ, TMPDIR=d))
        out = r.stdout.splitlines()
        if r.returncode != 3 or out[-1:] != ["SYSCALL AUDIT FAILED"] or r.stderr:
            fails += 1; print(f"  FAIL the audit on the planted traces: exit {r.returncode}, last line {out[-1:]}, stderr {r.stderr[-300:]!r}")
        for n in ("missing", "empty", "nocall"):
            if sum(l.startswith(f"  --extra {n}: ") and want[n] in l for l in out) != 1:
                fails += 1; print(f"  FAIL the audit on the planted traces does not refuse the {n} one with its own message: {out}")
        if any(l.startswith("  --extra traced: ") for l in out):
            fails += 1; print("  FAIL the audit refused the traced one")
        # the argument guard and the exit code the docstring names (Addendum 58 eighth review critic-3: neither was pinned, and
        # without the guard a malformed --extra failed with the traceback gate-9 set out to remove)
        for extra_args, what in (([], "no argument"), ([none] * 3, "three paths"), ([none] * 4 + ["--extra"], "--extra last"),
                                 ([none] * 4 + ["--extra", "name"], "--extra without a value")):
            u = subprocess.run([sys.executable, "-I", "-B", os.path.abspath(__file__)] + extra_args,
                               capture_output=True, text=True, timeout=120, env=dict(os.environ, TMPDIR=d))
            if u.returncode != 2 or not u.stdout.startswith("usage: ") or u.stderr:
                fails += 1; print(f"  FAIL a usage error ({what}) is not refused with the usage line and exit 2: exit {u.returncode}, "
                                  f"first line {u.stdout.splitlines()[:1]}, stderr {u.stderr[-200:]!r}")
        if any(l.startswith(("brick safety:", "syscall audit:")) for l in out) or any(x.startswith("scaudit.") for x in os.listdir(d)):
            fails += 1; print(f"  FAIL the audit went on past the refused traces (it traced, or made its work folder): {out}")
    print("syscall_audit selftest: " + (f"passed ({len(PLANTED)} planted calls caught, {len(HARMLESS)} harmless passed; {len(tcaught)} planted "
                                        "empty-slot lists refused; 3 --extra traces that add nothing "
                                        "refused (missing, empty, no call), each with its own message, the audit stopping on them with exit 3 "
                                        "before it traced anything; 1 traced one read; 4 usage errors refused with the usage line and exit 2: "
                                        "no argument, three paths, --extra last, --extra without a value)" if not fails else f"{fails} failure(s)"))
    return 1 if fails else 0


if sys.argv[1:] == ["--selftest"]:
    sys.exit(selftest())
argv = [a for a in sys.argv[1:]]; extra = []
while "--extra" in argv:
    i = argv.index("--extra")
    if i + 1 >= len(argv) or "=" not in argv[i + 1]:
        print("usage: " + __doc__.split("usage: ", 1)[1]); sys.exit(2)
    extra.append(argv[i + 1].split("=", 1)); del argv[i:i + 2]
pdb = None
if "--pdb" in argv:   # REAL_DIR's tracks found through this export (tests/real_tracks.py; DECISIONS Q85), by default its stick's own
    i = argv.index("--pdb")
    if i + 1 >= len(argv): print("usage: " + __doc__.split("usage: ", 1)[1]); sys.exit(2)
    pdb = argv[i + 1]; del argv[i:i + 2]
if len(argv) < 4:
    print("usage: " + __doc__.split("usage: ", 1)[1]); sys.exit(2)
player, probe, netd, real = argv[0], argv[1], argv[2], argv[3]
link_test = argv[4] if len(argv) > 4 else None
plnet_test = argv[5] if len(argv) > 5 else None
# the --extra traces first, before the minutes the traces below take (Addendum 58 seventh review gate-9): one that adds nothing fails the audit
extras, refused = [], []
for name, f in extra:
    names, lines, why = read_trace(name, f)
    if why: refused.append(why)
    else: extras.append((name, f, names, lines))
if refused:
    for why in refused: print("  --extra " + why)
    print("SYSCALL AUDIT FAILED"); sys.exit(len(refused))
T = tempfile.mkdtemp(prefix="scaudit.")                                   # about 84 MB: deleted at a pass, left for a look at a failure
LINES = []

def trace(name, cmd, kill_after=None):
    f = f"{T}/{name}.strace"; env = dict(os.environ); env["QEMU_STRACE"] = "1"
    fh = open(f, "wb")
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=fh, env=env)
    if kill_after:
        time.sleep(kill_after); p.send_signal(signal.SIGTERM)
    try: p.wait(timeout=180)
    except subprocess.TimeoutExpired: p.kill()
    fh.close()
    names = set()
    for ln in open(f, "rb").read().split(b"\n"):
        m = re.match(rb"\d+ ([a-z_][a-z0-9_]*)\(", ln)
        if m: names.add(m.group(1).decode()); LINES.append(ln.decode("latin-1"))
    return names

Q = "qemu-arm-static"
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import real_tracks   # (no cache in the tree)
TR = real_tracks.tracks(real, pdb or f"{real}/stick/PIONEER/rekordbox/export.pdb")   # track A (row 134) and B (row 522), by what they are
ref = f"{T}/ref.raw"
subprocess.run(f"{Q} {os.path.dirname(player)}/mp3dump.armv5 '{TR['A']}.mp3' {ref}", shell=True,
               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
used = set()
used |= trace("player", [Q, player, "--shots", T, "--sim", f"{T}/o.raw", os.path.join(os.path.dirname(os.path.abspath(__file__)), "testdata", "sim_real.txt"), "--track",
                         TR["B"] + ".mp3", TR["B"] + ".DAT", TR["B"] + ".EXT"])
used |= trace("probe", [Q, probe])
used |= trace("netd", [Q, netd, "--base", "17880", "--no-net", "--once"], kill_after=2)
if os.path.isfile(f"{real}/stick/PIONEER/rekordbox/export.pdb"):          # LINK (Addendum 53): the stick served on loopback, browsed and played from
    os.makedirs(f"{T}/empty", exist_ok=True)
    used |= trace("player_link", [Q, player, "--shots", T, "--sim", f"{T}/l.raw", os.path.join(os.path.dirname(os.path.abspath(__file__)), "testdata", "sim_link.txt"),
                                  "--stick", f"{T}/empty", "--link-serve", f"{real}/stick", "27311", "--link-peer", "27311"])
if link_test:
    os.makedirs(f"{T}/lt", exist_ok=True)
    used |= trace("link_test", [Q, link_test, f"{T}/lt"])
if plnet_test:                                                           # Pro DJ Link (Addendum 55): the sockets, receive times, the beat thread
    used |= trace("plnet_test", [Q, plnet_test, "--no-timing"])
for name, f, names, lines in extras:                                     # a session traced elsewhere (qemu-arm -strace -D FILE), read above
    n0 = len(used); used |= names; LINES.extend(lines)
    print(f"  (with {name}: {f}: {len(lines)} calls, {len(used) - n0} syscall(s) the traces before it did not make)")
used.discard("error")

bad = brick_violations(LINES)
print(f"brick safety: parser self-test caught {len(PLANTED)} planted calls and passed {len(HARMLESS)} harmless ones; "
      f"{len(LINES)} traced calls read with their arguments: " + ("none forbidden" if not bad else f"{len(bad)} FORBIDDEN"))
for ln in bad[:20]: print("    " + ln[:160])
unexpected = sorted(s for s in used if s not in P and s not in FALLBACK)
fb = sorted(s for s in used if s in FALLBACK)
print(f"syscall audit: {len(used)} distinct syscalls across player/probe/netd{'/link_test' if link_test else ''}{'/plnet_test' if plnet_test else ''}{''.join('/' + n for n, f in extra)} under qemu-arm")
if fb: print("  musl time64 calls (retried as the legacy syscall on 2.6.31's -ENOSYS): " + ", ".join(fb))
if unexpected:
    print("  NOT in Linux 2.6.31 and not a known musl fallback:")
    for s in unexpected: print(f"    {s}")
if unexpected or bad:
    print(f"  the traces stay in {T}")
    print("SYSCALL AUDIT FAILED"); sys.exit(len(unexpected) + len(bad))
shutil.rmtree(T, ignore_errors=True)
print(f"  all {len(used)} are in 2.6.31 (or a musl time64 call with a legacy fallback)")
print("SYSCALL AUDIT PASSED"); sys.exit(0)
