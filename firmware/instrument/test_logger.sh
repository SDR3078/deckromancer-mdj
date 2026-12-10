#!/bin/bash
# test_logger.sh — the instrumentation logger (v2, firmware/instrument/mdj_logger.sh), run as the box runs it: the stock rootfs in a chroot, the box's own
# BusyBox 1.15 ash (ARM, through qemu-user + binfmt_misc), `rc.local start` exactly as rcS calls it. Fake /proc,
# /sys and /dev/mtd0; kobs-ng and regutil replaced by stubs that record their exact argv and cwd. Scenarios cover every
# reason NOT to write (the v1 trap above all: /tmp/0 and /tmp/1 present as plain RAM directories), the full report
# (with the unit's 100 MiB boot partition), a pulled and a swapped stick mid-report, the stock updater running, a stick
# given up on and replaced, low RAM, the largest boot partition still dumped (one block under 128 MiB) and a big one
# refused (128 MiB and over), a small stick, shutdown. Every run is in its own PID namespace (a stray `kill 1` or `reboot`
# would reach a stand-in init, not this machine's), every tool the logger must never run is replaced by a stub that
# records the call (reboot, poweroff, halt, killall, Gemini's u and /create_ubi.sh, every flash/NAND/UBI tool), and
# sync is counted; the last check reads every call of every scenario.
#   usage: test_logger.sh STOCK_ROOT MEMBERS_DIR WORKDIR
#     STOCK_ROOT: firmware/extract_rootfs.sh of the stock image; MEMBERS_DIR: the image's added members
#     (firmware/gci_members.py IMAGE --extract DIR ...): etc/rc.d/rc.local and usr/bin/*. verify.sh section 4.
set -u
STOCK_ROOT=$(readlink -f "$1"); MEM=$(readlink -f "$2"); W=$(readlink -f "$3")
HERE=$(dirname "$(readlink -f "$0")")
mkdir -p "$W"
PASS=0; FAIL=0
ok()   { echo "  ok   $*"; PASS=$((PASS+1)); }
bad()  { echo "  FAIL $*"; FAIL=$((FAIL+1)); }
check(){ if eval "$1"; then ok "$2"; else bad "$2"; fi; }

STICKLINE='/dev/sda1 /tmp/0 vfat rw,relatime,fmask=0022,dmask=0022,codepage=cp437,iocharset=iso8859-1,shortname=winnt,utf8 0 0'
BASEMOUNTS='rootfs / rootfs rw 0 0
proc /proc proc rw 0 0
sysfs /sys sysfs rw 0 0
tmpfs /dev tmpfs rw,mode=755 0 0
shm /dev/shm tmpfs rw 0 0
rwfs /mnt/rwfs tmpfs rw,size=512k 0 0'

mkroot() {   # $1 root, $2 MemFree kB, $3 mtd0 size (8 hex digits), $4 fake mtd0 MiB
  local R=$1
  rm -rf "$R"; cp -a "$STOCK_ROOT" "$R"
  cp -p "$MEM/etc/rc.d/rc.local" "$R/etc/rc.d/rc.local"
  cp -p "$MEM"/usr/bin/* "$R/usr/bin/"
  install -m 755 "$HERE/stubs/kobs-ng" "$R/usr/bin/kobs-ng"
  install -m 755 "$HERE/stubs/regutil" "$R/usr/bin/regutil"
  rm -f "$R/bin/sync"; install -m 755 "$HERE/stubs/sync" "$R/bin/sync"     # the box's ash runs applets through PATH
  local t; for t in sbin/reboot sbin/poweroff sbin/halt usr/bin/killall usr/bin/u create_ubi.sh \
      $(cd "$R/usr/bin" && ls | grep -E '^(flash|nand|ubi|mtd|ftl|nftl|rfd|pfi|bin2nand|mkbootenv|mkfs\.|mkpfi|recv_image|serve_image|sumtool|unubi)' | sed 's|^|usr/bin/|'); do
    if [ -e "$R/$t" ] || [ -L "$R/$t" ]; then rm -f "$R/$t"; install -m 755 "$HERE/stubs/forbidden" "$R/$t"; fi
  done
  mkdir -p "$R/proc/sys/vm" "$R/proc/asound" "$R/proc/1234" "$R/sys/class/mtd/mtd0" "$R/sys/class/net/lo" "$R/dev" "$R/tmp/0" "$R/tmp/1"
  rm -f "$R/dev/null"; mknod -m 666 "$R/dev/null" c 1 3      # the udev init script makes it on the box (mknod /dev/null c 1 3)
  printf '%s\n' "$BASEMOUNTS" > "$R/proc/mounts"
  printf 'MemTotal:          59880 kB\nMemFree:           %s kB\nBuffers:               0 kB\nCached:            21000 kB\n' "$2" > "$R/proc/meminfo"
  echo "42.17 30.00" > "$R/proc/uptime"
  printf 'dev:    size   erasesize  name\nmtd0: %s 00020000 "gpmi-nfc-0-boot"\nmtd1: 06c00000 00020000 "gpmi-nfc-general-use"\n' "$3" > "$R/proc/mtd"
  echo "Linux version 2.6.31-626-g602af1c (fake for the test)" > "$R/proc/version"
  echo "console=ttySP1,115200 (fake)" > "$R/proc/cmdline"
  printf 'Processor\t: ARM926EJ-S rev 5 (v5l)\nHardware\t: Freescale MX23 (fake)\n' > "$R/proc/cpuinfo"
  echo " 16: 12345 MXS-ICOLL fake" > "$R/proc/interrupts"
  echo "major minor  #blocks  name" > "$R/proc/partitions"
  printf 'Character devices:\n  1 mem\n 90 mtd\n254 cdmp_drv\n' > "$R/proc/devices"
  echo "modexample 40000 0 - Live 0xbf000000" > "$R/proc/modules"
  echo " 0 [mxsadc         ]: fake" > "$R/proc/asound/cards"; echo "00-00: fake" > "$R/proc/asound/pcm"
  echo 1024 > "$R/proc/sys/vm/min_free_kbytes"; echo 0 > "$R/proc/sys/vm/overcommit_memory"; : > "$R/proc/sys/vm/drop_caches"
  echo "1234 (cdmp_next) S 1 1234 1234 0 -1 4202752 100 0 0 0 50 20 0 0 20 0 5 0 300 31457280 5000 4294967295 32768 2900000 3203334512 3203333000 1074000000 0 0 0 0 4294967295 0 0 17 0 0 0 0 0 0" > "$R/proc/1234/stat"
  printf '/usr/bin/cdmp_next\0' > "$R/proc/1234/cmdline"
  printf 'Name:\tcdmp_next\nState:\tS (sleeping)\nPid:\t1234\nVmPeak:\t   61000 kB\nVmSize:\t   60000 kB\nVmRSS:\t   20000 kB\n' > "$R/proc/1234/status"
  echo "00008000-002c4000 r-xp 00000000 00:01 100 /usr/bin/cdmp_next (fake smaps)" > "$R/proc/1234/smaps"
  echo "gpmi-nfc-0-boot" > "$R/sys/class/mtd/mtd0/name"; echo 52428800 > "$R/sys/class/mtd/mtd0/size"
  # kparams.txt's sources as the stock 2.6.31 kernel has them: cpufreq (the three files the logger reads, a value of its
  # own in each; not cpuinfo_cur_freq, whose read runs the kernel's rate check: dropped by Sander's decision of
  # 2026-11-13), write-back (the three files the logger reads; not dirty_writeback_centisecs, whose every read re-arms
  # the kernel's write-back timer: dropped by Sander's decision of 2026-11-13 too), the scheduler's three files that
  # exist without CONFIG_SCHED_DEBUG (the other four do not), and /proc/timer_list. Regular files, which any read gets
  # whole (a real /proc/sys file ends at any read past its start): the full report binds one real /proc/sys file over
  # its fake
  local c="$R/sys/devices/system/cpu/cpu0/cpufreq"; mkdir -p "$c" "$R/proc/sys/kernel"
  echo 360000 > "$c/scaling_cur_freq"; echo userspace > "$c/scaling_governor"
  echo "454736 392727 360000 261818 " > "$c/scaling_available_frequencies"        # the kernel's trailing blank
  echo 20 > "$R/proc/sys/vm/dirty_ratio"; echo 10 > "$R/proc/sys/vm/dirty_background_ratio"
  echo 3000 > "$R/proc/sys/vm/dirty_expire_centisecs"
  echo 0 > "$R/proc/sys/kernel/sched_compat_yield"; echo 950000 > "$R/proc/sys/kernel/sched_rt_runtime_us"; echo 1000000 > "$R/proc/sys/kernel/sched_rt_period_us"
  printf 'Timer List Version: v0.4\nHRTIMER_MAX_CLOCK_BASES: 2\nnow at 42170000000 nsecs\n\ncpu: 0\n clock 0:\n  .base:       c0ae7ba0\n  .index:      0\n  .resolution: 1 nsecs\n  .get_time:   ktime_get_real\n  .offset:     0 nsecs\nactive timers:\n clock 1:\n  .base:       c0ae7bcc\n  .index:      1\n  .resolution: 1 nsecs\n  .get_time:   ktime_get\n  .offset:     0 nsecs\nactive timers:\n #0: <c0ae7f20>, tick_sched_timer, S:01\n # expires at 42180000000-42180000000 nsecs [in 10000000 to 10000000 nsecs]\n  .expires_next   : 42180000000 nsecs\n  .hres_active    : 1\n  .nr_events      : 4217\n\nTick Device: mode:     1\nPer CPU device: 0\nClock Event Device: mxs tick\n max_delta_ns:   2147483647\n mode:           3\n set_next_event: mxs_set_next_event\n set_mode:       mxs_set_mode\n event_handler:  hrtimer_interrupt\n\n' > "$R/proc/timer_list"
  head -c "${4:-3}M" /dev/urandom > "$R/dev/mtd0"             # the boot partition (the logger reads its size from /proc/mtd)
  : > "$R/stub_calls.log"; : > "$R/stub_all.log"
}
fake_kobs_running() { mkdir -p "$1/proc/999"; echo "999 (kobs-ng) R 1 999 999 0 -1 4202752 0 0 0 0 0 0 0 0 20 0 1 0 500 1000000 200 4294967295 32768 40000 0 0 0 0 0 0 0 4294967295 0 0 17 0 0 0 0 0 0" > "$1/proc/999/stat"; printf 'kobs-ng\0update\0' > "$1/proc/999/cmdline"; }
snapshot() { (cd "$1" && find . -path ./tmp/0/MDJ_DEBUG -prune -o -path ./stub_calls.log -prune -o -path ./stub_all.log -prune -o -path ./proc/sys/vm/drop_caches -prune -o -print0 | sort -z | xargs -0 stat -c '%n %s %Y %a' 2>/dev/null | md5sum | cut -c1-32); }
chroot_pids() { local R=$1 p; for p in /proc/[0-9]*; do [ "$(readlink "$p/root" 2>/dev/null)" = "$R" ] && echo "${p#/proc/}"; done; }
killroot() { local p; for p in $(chroot_pids "$1"); do kill -9 "$p" 2>/dev/null; done
  if [ -f "$1.holders" ]; then for p in $(cat "$1.holders"); do kill -9 "$p" 2>/dev/null; done; rm -f "$1.holders"; fi; sleep 0.5; }
trap 'for h in "$W"/*.holders; do [ -f "$h" ] && kill -9 $(cat "$h") 2>/dev/null; done' EXIT
run_rclocal() {   # $1 root, $2 mode [, $3 a /proc/sys file of this machine] -> RCL_RC, RCL_SECS (how long rc.local itself took: what rcS waits for)
  # in a new PID namespace whose PID 1 is a sleeping holder: a stray `kill 1` or `reboot` there ends that namespace,
  # never this machine's init; killroot ends the holder and with it everything left in the namespace. In a mount
  # namespace of its own too: $3, the real file, is bound READ-ONLY over the fake one at the same path in the root for
  # this run alone (the whole-root snapshot, taken outside, sees only the fake; nothing stays mounted)
  local t0=$(date +%s.%N) i=0
  rm -f "$1.rcl.rc"
  unshare -m -p -f --kill-child bash -c '[ -z "$3" ] || mount --bind -o ro "$3" "$1$3" || { echo bind-failed > "$1.rcl.rc"; exit 1; }
    chroot "$1" /etc/rc.d/rc.local "$2" > "$1.rclocal.out" 2>&1; echo $? > "$1.rcl.rc"; exec sleep 100000' _ "$1" "$2" "${3:-}" &
  echo $! >> "$1.holders"; disown $!                 # killroot ends it: no job notice from this shell
  while [ ! -s "$1.rcl.rc" ] && [ $i -lt 1200 ]; do sleep 0.05; i=$((i+1)); done
  RCL_RC=$(cat "$1.rcl.rc" 2>/dev/null || echo none); RCL_SECS=$(echo "$(date +%s.%N) - $t0" | bc)
}
wait_done() {   # $1 report dir, $2 timeout s
  local i=0; while [ $i -lt "$2" ]; do [ -f "$1/DONE.txt" ] && { sleep 2; return 0; }; sleep 1; i=$((i+1)); done; return 1; }
wait_line() {   # $1 file, $2 pattern, $3 timeout s
  local i=0; while [ $i -lt "$3" ]; do grep -q "$2" "$1" 2>/dev/null && return 0; sleep 0.5; i=$((i+1)); done; return 1; }
wait_gone() { local i=0; while [ $i -lt "$2" ]; do [ -z "$(chroot_pids "$1")" ] && return 0; sleep 1; i=$((i+1)); done; return 1; }
calls() { grep -c "^CALL $2" "$1/stub_calls.log" 2>/dev/null; }

REGS_OK="8005C010 8005C060 8005C070 8005C080 8005C090 8005C0A0 8005C0B0 8002C1A0 8002C1B0 8002C1C0 8002C220 800440C0 8001C310 80040000 80040020 80040030 800400A0 800400F0 80040110"
check_stub_argv() {   # $1 root, $2 expected report dir (inside the chroot), $3 expected extracts ("1 0", "1", ""), $4 dump expected (1/0)
  python3 - "$1/stub_calls.log" "$2" "$3" "$REGS_OK" "${4:-1}" <<'PY'
import sys
log, D, ex, regs, dump = sys.argv[1], sys.argv[2], sys.argv[3].split(), sys.argv[4].split(), sys.argv[5] == "1"
calls = []; cur = None
for ln in open(log, errors="replace").read().split("\n"):
    if ln.startswith("CALL "): cur = {"tool": ln[5:], "args": [], "cwd": None}
    elif ln.startswith("CWD ") and cur is not None: cur["cwd"] = ln[4:]
    elif ln.startswith("ARG<") and cur is not None: cur["args"].append(ln[4:-1])
    elif ln == "END" and cur is not None: calls.append(cur); cur = None
bad = []
regcalls = [c for c in calls if c["tool"] == "regutil"]
for c in regcalls:
    if len(c["args"]) != 1: bad.append("regutil with %d arguments %r (2 = a WRITE)" % (len(c["args"]), c["args"]))
    elif c["args"][0] not in regs: bad.append("regutil address %r not in the allowlist" % c["args"][0])
if sorted(c["args"][0] for c in regcalls if c["args"]) != sorted(regs): bad.append("regutil reads %r != allowlist" % [c["args"] for c in regcalls])
k = [c for c in calls if c["tool"] == "kobs-ng"]
want = ([["dump", "-v"]] if dump else []) + [["extract", "-v", "-%s" % n, "%s/fw_copy%s.sb" % (D, n)] for n in ex]
got = [c["args"] for c in k]
if got != want: bad.append("kobs-ng argv %r != %r" % (got, want))
for c in k:
    if c["cwd"] != "/": bad.append("kobs-ng ran in %r, not / (a .kobs file there would be read)" % c["cwd"])
print("STUBS-OK" if not bad else "STUBS-BAD: " + " | ".join(bad))
PY
}

echo "== static rules on the logger block (the shipped rc.local)"
RL="$MEM/etc/rc.d/rc.local"
python3 "$HERE/static_rules.py" "$RL" "$STOCK_ROOT/etc/rc.d/rc.local" > "$W/static.out"; SR=$?
cat "$W/static.out" | sed 's/^/     /'
check '[ "$SR" = 0 ]' 'static rules (no $(( )), no redirection on special built-ins, stock applets only, regutil/kobs-ng/mtd0 exactly as allowed, writes only into "$D/" + drop_caches)'
R=$W/syn; rm -rf "$R"; cp -a "$STOCK_ROOT" "$R"; cp -p "$RL" "$R/etc/rc.d/rc.local"
check 'chroot "$R" /bin/sh -n /etc/rc.d/rc.local' 'the whole rc.local parses under the box'"'"'s own ash (sh -n)'

scenario_negative() {   # $1 name, $2 extra mount line ("" = none), $3 setup cmd (run in the root), $4 description
  local R=$W/$1; mkroot "$R" 30000 03200000 3
  [ -n "$2" ] && printf '%s\n' "$2" >> "$R/proc/mounts"
  (cd "$R" && eval "$3")
  local s0=$(snapshot "$R")
  run_rclocal "$R" start
  sleep 10                        # >= 3 polls
  local alive=$(chroot_pids "$R" | wc -l)
  killroot "$R"
  local s1=$(snapshot "$R"); local new=$(find "$R/tmp" -newer "$R/stub_calls.log" -type f 2>/dev/null | wc -l)
  check '[ "$s0" = "$s1" ] && [ "$new" = 0 ] && [ ! -d "$R/tmp/0/MDJ_DEBUG/1" ] && [ "$(calls "$R" "")" = 0 ] && [ ! -s "$R/proc/sys/vm/drop_caches" ]' "$4: nothing written, no tool run (logger still polling: $alive process(es))"
}

echo "== where it must NOT write"
scenario_negative v1trap "" "true" "v1 trap: /tmp/0 and /tmp/1 exist as RAM dirs, no stick in /proc/mounts"
scenario_negative v1trap2 "" "mkdir -p tmp/0/MDJ_DEBUG tmp/1/MDJ_DEBUG" "even with MDJ_DEBUG inside the RAM dirs, but no mount"
scenario_negative nofolder "$STICKLINE" "true" "a stick mounted rw but without MDJ_DEBUG"
scenario_negative rostick "/dev/sda1 /tmp/0 ntfs ro,relatime,nls=utf8 0 0" "mkdir -p tmp/0/MDJ_DEBUG" "a stick with MDJ_DEBUG mounted read-only (NTFS on this kernel)"
scenario_negative notsd "/dev/mmcblk0p1 /tmp/0 vfat rw,relatime 0 0" "mkdir -p tmp/0/MDJ_DEBUG" "an MDJ_DEBUG volume that is not a /dev/sd* device"
scenario_negative tmpfsdir "tmpfs /tmp/0 tmpfs rw 0 0" "mkdir -p tmp/0/MDJ_DEBUG" "a tmpfs mounted on /tmp/0 with MDJ_DEBUG"

echo "== shutdown: rcS runs \"rc.local stop\""
R=$W/stop; mkroot "$R" 30000 03200000 3; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"; mkdir -p "$R/tmp/0/MDJ_DEBUG"
run_rclocal "$R" stop; sleep 4
check '[ "$(chroot_pids "$R" | wc -l)" = 0 ] && [ ! -d "$R/tmp/0/MDJ_DEBUG/1" ]' 'rc.local stop starts no logger and writes nothing'
killroot "$R"

echo "== the full report (a 100 MiB boot partition, mtd0 06400000 in /proc/mtd: what the unit's stock 6.10 kernel reports)"
R=$W/full; mkroot "$R" 30000 06400000 100; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
# one REAL /proc/sys file for kparams.txt: this machine's dirty_expire_centisecs, bound read-only over the fake one for
# the run (a real one ends at any read past its start, as on the box); the fake under it says 7, never in the report
KP=/proc/sys/vm/dirty_expire_centisecs; KV=$(cat $KP); echo 7 > "$R$KP"
s0=$(snapshot "$R"); touch "$W/full.t0"          # nothing under the fake /proc and /sys is newer than this but drop_caches
run_rclocal "$R" start $KP
check '[ "$RCL_RC" = 0 ] && [ "$(echo "$RCL_SECS < 3" | bc)" = 1 ]' "rc.local start returns at once (${RCL_SECS}s, rc $RCL_RC): the boot never waits for the logger"
D=$R/tmp/0/MDJ_DEBUG/1
check 'wait_done "$D" 180' 'the report completes (DONE.txt) in MDJ_DEBUG/1'
s1=$(snapshot "$R")
check '[ "$s0" = "$s1" ]' 'nothing written anywhere but MDJ_DEBUG/1 (whole-root snapshot, /tmp/1 included) ...'
check '[ "$(cat "$R/proc/sys/vm/drop_caches")" = 1 ]' '... and "1" into /proc/sys/vm/drop_caches (before each extract)'
check '[ -z "$(ls -A "$R/tmp/1")" ]' '/tmp/1 (the stock app'"'"'s RAM dir) stays empty'
miss=""; for f in report.id report.txt dmesg.txt version.txt sysinfo.txt mounts.txt mtd.txt mtd_sysfs.txt ps.txt dev.txt kparams.txt regs.txt kobs_dump.txt mem.txt probe.txt checker_syntax.txt checker_dryrun.txt fw_copy1.sb fw_copy1.txt fw_copy0.sb fw_copy0.txt mtd0_boot.bin mtd0_boot.txt md5.txt mem_end.txt dmesg_end.txt DONE.txt; do
  [ -e "$D/$f" ] || miss="$miss $f"
done; check '[ -z "$miss" ]' "all report files present${miss:+ (missing:$miss)}"
check 'cmp -s "$D/mtd0_boot.bin" "$R/dev/mtd0"' 'mtd0_boot.bin is the boot partition, byte for byte (100 MiB)'
check '[ -z "$(find "$D" -type f -newer "$D/DONE.txt" ! -name DONE.txt)" ]' 'DONE.txt is the last file written'
check 'head -n 1 "$D/report.txt" | grep -qx "\[[0-9.]*\] mdj_instrument v2 (FINDINGS Addendum 58)" && head -n 1 "$D/DONE.txt" | grep -qx "mdj_instrument v2 (FINDINGS Addendum 58)"' 'report.txt and DONE.txt open with the logger'"'"'s stamp, "mdj_instrument v2 (FINDINGS Addendum 58)"'
check 'grep -n "" "$D/report.txt" | grep -q "3 kobs-ng dump" && [ "$(grep -n "extract #1 (fw_copy1" "$D/report.txt" | cut -d: -f1)" -lt "$(grep -n "8 boot partition read" "$D/report.txt" | cut -d: -f1)" ]' 'order: copy #1 is extracted before the 100 MiB boot-partition read'
check 'grep -q "\] 6 extract #1 (fw_copy1.sb): rc 0" "$D/report.txt" && grep -q "\] 7 extract #0 (fw_copy0.sb): rc 0" "$D/report.txt" && grep -q "\] 8 boot partition read" "$D/report.txt" && grep -q "\] 9 finished" "$D/report.txt"' 'report.txt: steps 6 (copy #1), 7 (copy #0), 8 (boot partition), 9 (finished)'
check 'grep -q "cdmp_next pid 1234" "$D/mem.txt" && grep -q "VmRSS" "$D/mem.txt" && [ -f "$D/smaps_cdmp_next_1234.txt" ]' 'the stock app'"'"'s memory (status + smaps) is in the report'
check 'grep -q "^PROBE malloc_2mb  *OK  *allocated 2 MiB, a byte in each of its 512 pages written and read back (sum 512)$" "$D/probe.txt" && ! grep -q "^NOTE" "$D/probe.txt" && grep -q "mdj_probe done: 0 fail" "$D/probe.txt"' 'the probe ran (under qemu here): its malloc_2mb line says OK, and no note follows it (the old one called the malloc line vacuous)'
check 'grep -q "^SYNTAX OK (" "$D/checker_syntax.txt" && grep -q "^WRAPPER SYNTAX OK (" "$D/checker_syntax.txt" && grep -q "DRY RUN end (rc 0)" "$D/checker_dryrun.txt"' 'checker + wrapper parse (each its own line: "WRAPPER SYNTAX OK" contains "SYNTAX OK"), the dry run decides'
check 'grep -q "REG 0x8005C070" "$D/regs.txt" && [ "$(grep -c "^RTC\|^OCOTP\|^POWER\|^DIGCTL\|^CLKCTRL" "$D/regs.txt")" = 19 ] && [ "$(grep "^CLKCTRL" "$D/regs.txt")" = "$(printf "%-22s REG 0x%s VAL: 0x00000015\n" CLKCTRL_PLLCTRL0 80040000 CLKCTRL_CPU 80040020 CLKCTRL_HBUS 80040030 CLKCTRL_EMI 800400A0 CLKCTRL_FRAC 800400F0 CLKCTRL_CLKSEQ 80040110)" ]' 'regs.txt: 19 registers; the six clock ones (CLKCTRL PLLCTRL0, CPU, HBUS, EMI, FRAC, CLKSEQ) in this order, each named with its own address'
CPUF=/sys/devices/system/cpu/cpu0/cpufreq; KS=/proc/sys/kernel/sched
printf '%s\n' "$CPUF/scaling_cur_freq 360000" "$CPUF/scaling_governor userspace" \
  "$CPUF/scaling_available_frequencies 454736 392727 360000 261818" "/proc/sys/vm/dirty_ratio 20" "/proc/sys/vm/dirty_background_ratio 10" \
  "$KP $KV" "${KS}_latency_ns missing" \
  "${KS}_min_granularity_ns missing" "${KS}_wakeup_granularity_ns missing" "${KS}_compat_yield 0" "${KS}_child_runs_first missing" \
  "${KS}_rt_runtime_us 950000" "${KS}_rt_period_us 1000000" "== /proc/timer_list" "  .resolution: 1 nsecs" "  .resolution: 1 nsecs" \
  " event_handler:  hrtimer_interrupt" > "$W/kparams.want"
check 'cmp -s "$W/kparams.want" "$D/kparams.txt" && [ -z "$(find "$R/proc" "$R/sys" -newer "$W/full.t0" ! -name drop_caches)" ]' 'kparams.txt line for line: "<path> <value>" for the 9 cpufreq, write-back and scheduler settings the fake kernel has (each its own file'"'"'s value, the trailing blank dropped), "<path> missing" for the 4 it lacks (no SCHED_DEBUG, as the stock kernel), then "== /proc/timer_list" and only its .resolution and event_handler lines; nothing under /proc and /sys written but drop_caches'
check 'grep -qxF "$KP $KV" "$D/kparams.txt" && [ ${#KV} -ge 2 ] && [ "$(cat "$R$KP")" = 7 ]' "kparams.txt has a real /proc/sys value whole: this machine's own $KP, bound read-only over the fake one for the run, gives \"$KP $KV\", not the fake's 7 (a real /proc/sys file ends at any read past its start: read a byte at a time, as ash's read builtin does, it gives only its first digit)"
SA=$(check_stub_argv "$R" /tmp/0/MDJ_DEBUG/1 "1 0")
check '[ "$SA" = STUBS-OK ]' "exact argv: regutil ADDR (one argument, allowlisted) x19, the six CLKCTRL reads included; kobs-ng dump -v; extract -v -1 .../fw_copy1.sb; extract -v -0 .../fw_copy0.sb; cwd / ${SA#STUBS-OK}"
check 'grep -q "fw_copy1.sb" "$D/md5.txt" && grep -q "fw_copy0.sb" "$D/md5.txt" && grep -q "mtd0_boot.bin" "$D/md5.txt"' 'md5.txt covers the three images'
check '[ "$(chroot_pids "$R" | wc -l)" = 0 ]' 'the job has ended after its one report (once per boot)'
NS=$(grep -c '^CALL sync' "$R/stub_all.log")
check '[ "$NS" -ge 1 ] && [ "$NS" -le 6 ]' "sync ran $NS times for the whole report (at most 6: each one commits the settings UBIFS, SAFETY B5)"

echo "== the next boot: a second report goes to MDJ_DEBUG/2, the first is kept"
h1=$(cd "$D" && find . -type f -print0 | sort -z | xargs -0 md5sum | md5sum)
: > "$R/stub_calls.log"; rm -f "$R/dev/mtd0"; head -c 3M /dev/urandom > "$R/dev/mtd0"; run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/2" 150' 'second report in MDJ_DEBUG/2'
h2=$(cd "$D" && find . -type f -print0 | sort -z | xargs -0 md5sum | md5sum)
check '[ "$h1" = "$h2" ]' 'MDJ_DEBUG/1 untouched'
killroot "$R"

echo "== the stick is pulled mid-report"
R=$W/pulled; mkroot "$R" 30000 03200000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start
wait_line "$R/tmp/0/MDJ_DEBUG/1/report.txt" "3 kobs-ng dump" 60
printf '%s\n' "$BASEMOUNTS" > "$R/proc/mounts"; rm -rf "$R/tmp/0/MDJ_DEBUG"; : > "$R/stub_calls.log"   # the stick is gone; /tmp/0 is RAM again
check 'wait_gone "$R" 40' 'the job ends by itself (report.id gone)'
check '[ -z "$(ls -A "$R/tmp/0")" ] && [ "$(calls "$R" "")" = 0 ] && [ ! -s "$R/proc/sys/vm/drop_caches" ]' 'nothing written into the RAM /tmp/0 after the pull; no further tool run'
killroot "$R"

echo "== the stick is swapped mid-report for one that already has MDJ_DEBUG/1"
R=$W/swapped; mkroot "$R" 30000 03200000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start
wait_line "$R/tmp/0/MDJ_DEBUG/1/report.txt" "3 kobs-ng dump" 60
rm -rf "$R/tmp/0/MDJ_DEBUG/1"; mkdir -p "$R/tmp/0/MDJ_DEBUG/1"; echo "someone else's report" > "$R/tmp/0/MDJ_DEBUG/1/report.id"; echo keep > "$R/tmp/0/MDJ_DEBUG/1/DONE.txt"
hs=$(cd "$R/tmp/0/MDJ_DEBUG/1" && md5sum * | md5sum)
check 'wait_gone "$R" 40' 'the job ends by itself (report.id is not its own)'
check '[ "$hs" = "$(cd "$R/tmp/0/MDJ_DEBUG/1" && md5sum * | md5sum)" ] && [ "$(ls "$R/tmp/0/MDJ_DEBUG/1" | wc -l)" = 2 ]' 'the other stick'"'"'s MDJ_DEBUG/1 is left exactly as it was'
killroot "$R"

echo "== the stock updater (kobs-ng update) is running"
R=$W/updater; mkroot "$R" 30000 03200000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"; fake_kobs_running "$R"
run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 200' 'report completes'
check 'grep -q "NAND steps skipped" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && grep -q "extract #1 skipped: another kobs-ng" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && grep -q "boot partition dump skipped: another kobs-ng" "$R/tmp/0/MDJ_DEBUG/1/report.txt"' 'every NAND step skipped, with the reason'
check '[ "$(calls "$R" kobs-ng)" = 0 ] && [ ! -e "$R/tmp/0/MDJ_DEBUG/1/mtd0_boot.bin" ] && [ -f "$R/tmp/0/MDJ_DEBUG/1/regs.txt" ] && [ -f "$R/tmp/0/MDJ_DEBUG/1/probe.txt" ]' 'no kobs-ng and no NAND read of ours; the rest done'
killroot "$R"

echo "== a stick given up on (30 reports already) is replaced by a fresh one on the same mount point"
R=$W/retry; mkroot "$R" 30000 03200000 3; for n in $(seq 1 30); do mkdir -p "$R/tmp/0/MDJ_DEBUG/$n"; done; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start; sleep 8
check '[ "$(calls "$R" "")" = 0 ] && [ ! -e "$R/tmp/0/MDJ_DEBUG/more" ]' 'the full stick is left alone'
printf '%s\n' "$BASEMOUNTS" > "$R/proc/mounts"; sleep 5                      # pulled ...
rm -rf "$R/tmp/0/MDJ_DEBUG"; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"   # ... a fresh stick
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 150' 'the fresh stick gets the report'
killroot "$R"

echo "== the stick arrives late (inserted after boot)"
R=$W/late; mkroot "$R" 30000 03200000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"
run_rclocal "$R" start; sleep 7
check '[ ! -d "$R/tmp/0/MDJ_DEBUG/1" ]' 'nothing before the mount appears'
printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 150' 'report once the mount appears'
killroot "$R"

echo "== not enough free RAM for kobs-ng extract"
R=$W/lowram; mkroot "$R" 15000 03200000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 150' 'report completes'
check 'grep -q "extract #1 skipped: MemFree 15000 kB" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && grep -q "extract #0 skipped" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && [ ! -e "$R/tmp/0/MDJ_DEBUG/1/fw_copy1.sb" ]' 'both extracts skipped, with the reason (measured after drop_caches)'
check '[ "$(check_stub_argv "$R" /tmp/0/MDJ_DEBUG/1 "")" = STUBS-OK ] && cmp -s "$R/tmp/0/MDJ_DEBUG/1/mtd0_boot.bin" "$R/dev/mtd0"' 'dump -v and the read of a smaller boot partition (50 MiB, mtd0 03200000) still done; no extract call'
killroot "$R"

echo "== the largest boot partition still dumped: one erase block under 128 MiB (mtd0 07fe0000)"
R=$W/undermtd; mkroot "$R" 30000 07fe0000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 150 && grep -q "\] 8 boot partition read (mtd0_boot.bin): rc 0" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && cmp -s "$R/tmp/0/MDJ_DEBUG/1/mtd0_boot.bin" "$R/dev/mtd0"' 'dumped, byte for byte (3 MiB stand in for it: the logger goes by the size in /proc/mtd)'
killroot "$R"

echo "== boot partition too big to dump (mtd0 >= 128 MiB, the chip's size: 08000000, then 10000000 on the next boot)"
R=$W/bigmtd; mkroot "$R" 30000 08000000 3; mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 150 && grep -q "boot partition dump skipped: mtd0 size .08000000" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && [ ! -e "$R/tmp/0/MDJ_DEBUG/1/mtd0_boot.bin" ]' 'dump skipped with the reason; the rest done'
sed -i 's/^mtd0: 08000000 /mtd0: 10000000 /' "$R/proc/mtd"; run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/2" 150 && grep -q "boot partition dump skipped: mtd0 size .10000000" "$R/tmp/0/MDJ_DEBUG/2/report.txt" && [ ! -e "$R/tmp/0/MDJ_DEBUG/2/mtd0_boot.bin" ]' 'the next boot, mtd0 256 MiB: dump skipped with the reason too'
killroot "$R"

echo "== a small stick (100 MiB free): no 256 MiB for the dump, room for the extracts"
R=$W/small; mkroot "$R" 30000 03200000 3; mount -t tmpfs -o size=100m tmpfs "$R/tmp/0" && mkdir -p "$R/tmp/0/MDJ_DEBUG"; printf '%s\n' "$STICKLINE" >> "$R/proc/mounts"
run_rclocal "$R" start
check 'wait_done "$R/tmp/0/MDJ_DEBUG/1" 150 && grep -q "boot partition dump skipped: stick free" "$R/tmp/0/MDJ_DEBUG/1/report.txt" && [ -e "$R/tmp/0/MDJ_DEBUG/1/fw_copy1.sb" ]' 'dump skipped (space), extracts done'
killroot "$R"; umount "$R/tmp/0" 2>/dev/null

echo "== every tool call of every scenario (stub_all.log, never truncated)"
ALL=$(python3 - "$W" "$REGS_OK" <<'PY'
import glob, os, re, sys
W, regs = sys.argv[1], set(sys.argv[2].split())
bad = []; n = {"kobs-ng": 0, "regutil": 0, "sync": 0}; scen = 0
for f in sorted(glob.glob(os.path.join(W, "*", "stub_all.log"))):
    sc = os.path.basename(os.path.dirname(f)); cur = None; scen += 1
    for ln in open(f, errors="replace").read().split("\n"):
        if ln.startswith("CALL "): cur = {"tool": ln[5:], "args": [], "cwd": None}
        elif ln.startswith("CWD ") and cur is not None: cur["cwd"] = ln[4:]
        elif ln.startswith("ARG<") and cur is not None: cur["args"].append(ln[4:-1])
        elif ln == "END" and cur is not None:
            t, a = cur["tool"], cur["args"]
            if t in n: n[t] += 1
            if t.startswith("FORBIDDEN"): bad.append(f"{sc}: {t} {a}")
            elif t == "regutil" and (len(a) != 1 or a[0] not in regs): bad.append(f"{sc}: regutil {a}")
            elif t == "kobs-ng" and not ((a == ["dump", "-v"] or (len(a) == 4 and a[:2] == ["extract", "-v"] and a[2] in ("-1", "-0")
                    and re.fullmatch(r"/tmp/0/MDJ_DEBUG/\d+/fw_copy%s\.sb" % a[2][1], a[3]))) and cur["cwd"] == "/"):
                bad.append(f"{sc}: kobs-ng {a} in {cur['cwd']}")
            elif t not in ("regutil", "kobs-ng", "sync") and not t.startswith("FORBIDDEN"): bad.append(f"{sc}: unknown call {t}")
            cur = None
print(("ALL-OK" if not bad and scen >= 10 and n["kobs-ng"] > 0 else "BAD") + f" {scen} scenarios, {n['kobs-ng']} kobs-ng, {n['regutil']} regutil, {n['sync']} sync calls" + ("" if not bad else ": " + " | ".join(bad[:4])))
PY
)
check '[ "${ALL%% *}" = ALL-OK ]' "every kobs-ng call one of dump -v / extract -v -1|-0 MDJ_DEBUG/N/fw_copyN.sb, in /; every regutil call one allowlisted address; no forbidden tool ever ran (${ALL#* })"

echo
echo "$PASS passed, $FAIL failed"
[ "$FAIL" = 0 ]
